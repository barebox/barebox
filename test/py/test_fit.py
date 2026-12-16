# SPDX-License-Identifier: GPL-2.0-or-later

import hashlib
import os
import re
import shutil
import subprocess
from pathlib import Path

import pytest

from .helper import (
    filter_errors,
    of_get_property,
    set_of_machine_compatible,  # noqa: F401
    skip_disabled,
)
from .testfs import mkcpio


def generate_bootscript(barebox, image, name="test"):
    barebox.run_check(f"echo -o /env/boot/{name} '#!/bin/sh'")
    barebox.run_check(f"echo -a /env/boot/{name}  bootm {image}")
    return name


def run(cmd, **kwargs):
    subprocess.run(cmd, check=True, **kwargs)


@pytest.fixture(scope="module")
def fit_testdata(barebox_config, testfs):
    its_name = f"{barebox_config['CONFIG_NAME']}-gzipped.its"
    its_location = Path("test/testdata")
    builddir = Path(os.environ['LG_BUILDDIR'])
    outdir = Path(testfs)
    outfile = outdir / "barebox-gzipped.fit"

    if not os.path.isfile(its_location / its_name):
        pytest.skip(f"no fitimage testdata found at {its_location}")

    shutil.copy(its_location / its_name, builddir)

    try:
        run(["gzip", "-n", "-f", "-9"],
            input=(builddir / "images" / "barebox-dt-2nd.img").read_bytes(),
            stdout=open(builddir / "barebox-dt-2nd.img.gz", "wb"))

        mkcpio("COPYING", outdir / "ramdisk1.cpio.gz")
        mkcpio("LICENSES/exceptions/", outdir / "ramdisk2.cpio")
        mkcpio("LICENSES/preferred/", outdir / "ramdisk3.cpio.gz")

        run(["mkimage", "-G", "crypto/snakeoil-4096-development.pem",
             "-r", "-f", str(builddir / its_name), str(outfile)])
    except FileNotFoundError as e:
        pytest.skip(f"Skip dm tests due to missing dependency: {e}")


@pytest.fixture(scope="function")
def fitimage(barebox, testfs, fit_testdata):
    path = f"/mnt/9p/testfs/barebox-gzipped.fit"
    _, _, returncode = barebox.run(f"ls {path}")
    if returncode != 0:
        pytest.xfail("skipping test due to missing FIT image")

    return path


def test_fit_dryrun(barebox, strategy, fitimage):
    # Sanity check, this is only fixed up on first boot
    assert of_get_property(barebox, "/chosen/barebox-version") is False
    [ver] = barebox.run_check("echo barebox-$global.version")
    assert ver.startswith('barebox-2')

    barebox.run_check("global dryrun_attempts=5")
    barebox.run_check('[ "$global.dryrun_attempts" = 5 ]')

    [efi] = barebox.run_check("echo ${global.bootm.efi}")

    try:
        if efi:
            barebox.run_check("global.bootm.efi=disabled")

        for i in range(5):
            stdout, _, returncode = barebox.run(f"bootm -d -v {fitimage}")
            # bootm reports its own failures without a log level prefix,
            # so filter_errors() alone would not notice them
            assert returncode == 0, "\n".join(stdout)
            errors = filter_errors(stdout)
            assert errors == [], errors
    finally:
        if efi:
            barebox.run_check(f"global.bootm.efi={efi}")

    # If we actually did boot, this variable would be undefined
    barebox.run_check('[ "$global.dryrun_attempts" = 5 ]')

    # Apply fixups and check the FIT's cmdline did not outlive bootm -d
    stdout = barebox.run_check("of_dump -F -p /chosen")
    for line in stdout:
        if line.startswith("bootargs"):
            assert "fit.param" not in line, \
                   f"FIT cmdline survived bootm dry run: {line}"


def padded_ramdisks(testfs):
    # bootm pads every ramdisk to a 4-byte boundary before the next one
    data = b""
    for name in ["ramdisk1.cpio.gz", "ramdisk2.cpio", "ramdisk3.cpio.gz"]:
        data += bytes(-len(data) % 4)
        data += (Path(testfs) / name).read_bytes()
    return data


def test_fit(barebox, strategy, testfs, fitimage):
    # Sanity check, this is only fixed up on first boot
    assert of_get_property(barebox, "/chosen/barebox-version") is False
    [ver] = barebox.run_check("echo barebox-$global.version")
    assert ver.startswith('barebox-2')

    barebox.run_check("of_property -s /chosen barebox,boot-count '<0x0>'")
    assert of_get_property(barebox, "/chosen/barebox,boot-count") == 0x0

    barebox.run_check("of_property -fs /chosen barebox,boot-count '<0x1>'")
    assert of_get_property(barebox, "/chosen/barebox,boot-count") == 0x0

    barebox.run_check("global linux.bootargs.testarg=barebox.chainloaded")

    ramdisks = padded_ramdisks(testfs)

    boottarget = generate_bootscript(barebox, fitimage)
    barebox.run_check("global linux.bootargs.dyn.bootentries=entry.param")

    with strategy.boot_barebox(boottarget) as barebox:
        assert of_get_property(barebox, "/chosen/barebox-version") == ver, \
               "/chosen/barebox-version suggests we did not chainload"

        assert of_get_property(barebox, "/chosen/barebox,boot-count") == 0x1, \
               "/chosen/barebox,boot-count suggests we got bultin DT"

        # Check that command line arguments were fixed up
        bootargs = of_get_property(barebox, "/chosen/bootargs")
        assert "barebox.chainloaded" in bootargs
        assert "fit.param" in bootargs

        # The FIT's cmdline comes first, so everything else can override it
        assert bootargs.index("fit.param") < bootargs.index("barebox.chainloaded"), \
               "fit.param found later than bootargs set by scripts"
        assert bootargs.index("fit.param") < bootargs.index("entry.param"), \
               "fit.param found later than bootargs set by boot entries"

        initrd_start = of_get_property(barebox, "/chosen/linux,initrd-start", ncells=0)
        initrd_end = of_get_property(barebox, "/chosen/linux,initrd-end", ncells=0)
        initrd_size = initrd_end - initrd_start

        assert initrd_size == len(ramdisks), \
            f"Initrd size mismatch: DT says {initrd_size}, expected {len(ramdisks)}"

        [hashsum] = barebox.run_check(f"md5sum {initrd_start}+{initrd_size}")

        hashsum = re.split("/dev/mem", hashsum, maxsplit=1)[0].strip()

        assert hashsum == hashlib.md5(ramdisks).hexdigest()


OF_MACHINE_COMPATIBLE_ITS = """/dts-v1/;

/ {
	description = "bootm.of_machine_comptabile test";
	#address-cells = <1>;

	images {
		kernel {
			data = /incbin/("kernel.bin");
			type = "kernel";
			arch = "arm64";
			os = "linux";
			compression = "none";
			hash-1 {
				algo = "sha256";
			};
		};
	};

	configurations {
		default = "conf-default";

		conf-first {
			description = "first";
			kernel = "kernel";
			compatible = "barebox,first", "barebox,common";
		};

		conf-second {
			description = "second";
			kernel = "kernel";
			compatible = "barebox,second", "barebox,common";
		};

		conf-default {
			description = "default";
			kernel = "kernel";
			compatible = "barebox,default";
		};
	};
};
"""


@pytest.fixture(scope="module")
def compat_fit(testfs):
    path = Path(testfs) / "bootm-of-machine-compatible-fit"
    shutil.rmtree(path, ignore_errors=True)
    path.mkdir(parents=True)
    # bootm refuses images smaller than PAGE_SIZE
    (path / "kernel.bin").write_bytes(b"not a kernel" * 1024)
    (path / "of-machine-compatible.its").write_text(OF_MACHINE_COMPATIBLE_ITS)

    try:
        run(
            ["mkimage", "-f", "of-machine-compatible.its", "of-machine-compatible.fit"],
            cwd=path,
            stdout=subprocess.DEVNULL,
        )
    except FileNotFoundError as e:
        shutil.rmtree(path, ignore_errors=True)
        pytest.skip(f"missing dependency: {e}")

    yield "/mnt/9p/testfs/bootm-of-machine-compatible-fit/of-machine-compatible.fit"

    shutil.rmtree(path, ignore_errors=True)


def check_fit_config(barebox, fitimage, compatibles, expected):
    set_of_machine_compatible(barebox, compatibles)
    stdout, _, _ = barebox.run(f"bootm -d -v {fitimage}")

    if expected == "conf-default":
        assert any("No match found. Trying default." in line for line in stdout), stdout
    else:
        assert any(f"matching unit '{expected}' found" in line for line in stdout), stdout

    assert any(f"configuration '{expected}'" in line for line in stdout), stdout


@pytest.mark.parametrize(
    "compatibles,expected",
    [
        ("barebox,first barebox,second", "conf-first"),
        ("barebox,second barebox,first", "conf-second"),
        ("barebox,missing barebox,second", "conf-second"),
        ("barebox,missing barebox,common", "conf-first"),
        ("1", "conf-default"),
        ("0", "conf-default"),
        ("barebox,missing", "conf-default"),
    ],
    ids=[
        "first-wins",
        "second-wins",
        "skip-missing",
        "common-compatible",
        "root-default",
        "empty-list",
        "no-match",
    ],
)
def test_fit_machine_compatibles(
    barebox, barebox_config, compat_fit, compatibles, expected
):
    skip_disabled(barebox_config, "CONFIG_BOOTM_FITIMAGE", "CONFIG_CMD_BOOTM")
    check_fit_config(barebox, compat_fit, compatibles, expected)
