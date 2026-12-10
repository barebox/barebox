# SPDX-License-Identifier: GPL-2.0-or-later

import os
import shutil
import subprocess
from pathlib import Path

import pytest

from .helper import (
    of_get_property,
    set_of_machine_compatible,
    skip_disabled,
)

OVERLAY = """/dts-v1/;
/plugin/;

&{{/chosen}} {{
	barebox,blspec-overlay{n} = <0x1>;
	barebox,blspec-overlay-last = <{n}>;
}};
"""

ENTRY = """title blspec overlay test
version 1
linux /barebox-dt-2nd.img
devicetree-overlay /overlay1.dtbo /overlay2.dtbo
devicetree-overlay /overlay3.dtbo
"""


def dtc_binary():
    builddir = Path(os.environ['LG_BUILDDIR'])
    dtc = builddir / "scripts" / "dtc" / "dtc"
    return str(dtc) if dtc.exists() else "dtc"


def run_dtc(out, dts):
    subprocess.run([dtc_binary(), "-I", "dts", "-O", "dtb", "-o", str(out)],
                   input=dts.encode(), check=True)


@pytest.fixture(scope="module")
def blspec_entry(barebox_config, testfs):
    skip_disabled(barebox_config, "CONFIG_BLSPEC", "CONFIG_OF_OVERLAY")

    builddir = Path(os.environ['LG_BUILDDIR'])
    rootdir = Path(testfs) / "blspec"
    entries = rootdir / "loader" / "entries"
    entries.mkdir(parents=True, exist_ok=True)

    try:
        shutil.copy(builddir / "images" / "barebox-dt-2nd.img", rootdir)

        for n in range(1, 4):
            run_dtc(rootdir / f"overlay{n}.dtbo", OVERLAY.format(n=n))
    except FileNotFoundError as e:
        pytest.skip(f"Skip blspec tests due to missing dependency: {e}")

    (entries / "overlays.conf").write_text(ENTRY)

    return "/mnt/9p/testfs/blspec/loader/entries/overlays.conf"


def test_blspec_overlays(barebox, strategy, blspec_entry):
    _, _, returncode = barebox.run(f"ls {blspec_entry}")
    if returncode != 0:
        pytest.xfail("skipping test due to missing blspec entry")

    with strategy.boot_barebox(blspec_entry) as barebox:
        for n in range(1, 4):
            assert of_get_property(barebox, f"/chosen/barebox,blspec-overlay{n}") == 0x1, \
                   f"overlay{n}.dtbo listed in the blspec entry was not applied"

        assert of_get_property(barebox, "/chosen/barebox,blspec-overlay-last") == 3, \
               "overlays were not applied in the order they are listed"


OF_MACHINE_COMPATIBLE_DTS = """/dts-v1/;

/ {{
	compatible = "{compatible}";
}};
"""


@pytest.fixture(scope="function")
def blspec_compat(barebox_config, testfs):
    skip_disabled(
        barebox_config,
        "CONFIG_BLSPEC",
    )

    rootdir = Path(testfs) / "bootm-compat-blpec"
    shutil.rmtree(rootdir, ignore_errors=True)
    entries_dir = rootdir / "loader" / "entries"
    entries_dir.mkdir(parents=True, exist_ok=True)

    def write_entry(name, compatible, title):
        run_dtc(rootdir / f"{name}.dtb", OF_MACHINE_COMPATIBLE_DTS.format(compatible=compatible))

        conf = entries_dir / f"{name}.conf"
        conf.write_text(
            f"title {title}\nversion 1\nlinux /does/not/exist\ndevicetree {name}.dtb\n"
        )
        return f"/mnt/9p/testfs/bootm-compat-blpec/loader/entries/{name}.conf"

    try:
        entries = {
            "first": write_entry("first", "barebox,first", "first compat entry"),
            "second": write_entry("second", "barebox,second", "second compat entry"),
        }
    except FileNotFoundError as e:
        shutil.rmtree(rootdir, ignore_errors=True)
        pytest.skip(f"Skip blspec tests due to missing dependency: {e}")

    yield entries

    shutil.rmtree(rootdir, ignore_errors=True)


def check_blspec_entry(barebox, entry, title, listed):
    stdout, _, _ = barebox.run(f"boot -l {entry}")
    assert any(title in line for line in stdout) == listed, stdout
    ignored = any(
        "ignoring entry with incompatible devicetree" in line for line in stdout
    )
    assert ignored == (not listed), stdout


def check_blspec_compat(barebox, entries, compatibles, expected):
    set_of_machine_compatible(barebox, compatibles)
    for name, listed in expected.items():
        check_blspec_entry(barebox, entries[name], f"{name} compat entry", listed)


@pytest.mark.parametrize(
    "compatibles,expected",
    [
        ("1", {"first": False, "second": False}),
        ("0", {"first": True, "second": True}),
        ("barebox,first", {"first": True, "second": False}),
        ("barebox,missing barebox,second", {"first": False, "second": True}),
        (
            "barebox,missing barebox,second barebox,first",
            {"first": True, "second": True},
        ),
    ],
    ids=["root-default", "empty-list", "single-match", "match-second", "match-all"],
)
def test_blspec_machine_compatibles(barebox, blspec_compat, compatibles, expected):
    check_blspec_compat(barebox, blspec_compat, compatibles, expected)
