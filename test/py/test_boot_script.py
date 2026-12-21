# SPDX-License-Identifier: GPL-2.0-or-later

from .helper import skip_disabled


def test_boot_script_exit_status(barebox, barebox_config):
    skip_disabled(barebox_config, "CONFIG_CMD_BOOT", "CONFIG_CMD_ECHO")

    barebox.run_check("echo -o /env/boot/exit3 '#!/bin/sh'")
    barebox.run_check("echo -a /env/boot/exit3 'exit 3'")

    stdout, _, ret = barebox.run("boot exit3")
    assert ret != 0
    assert "ERROR: Booting entry 'exit3' failed: exit status 3" in stdout
    assert not any("Running script" in line for line in stdout)

    barebox.run_check("rm /env/boot/exit3")


def test_boot_menu_exit_status(barebox, barebox_config):
    skip_disabled(barebox_config, "CONFIG_CMD_BOOT", "CONFIG_CMD_ECHO",
                  "CONFIG_CMD_MKDIR", "CONFIG_MENU")

    barebox.run_check("mkdir -p /tmp/menu")
    for name in ["a", "b"]:
        barebox.run_check(f"echo -o /tmp/menu/{name} '#!/bin/sh'")

    # entry 3 is "back", so the menu returns without booting anything
    _, _, ret = barebox.run("boot -M 3 -t 0 /tmp/menu")
    assert ret != 0

    barebox.run_check("rm -r /tmp/menu")
