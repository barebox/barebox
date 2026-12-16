# SPDX-License-Identifier: GPL-2.0-or-later

from .helper import (
    get_of_machine_compatible,
    get_root_compatibles,
    set_of_machine_compatible,
)


def test_of_machine_compatible_depth(barebox):
    root_compat = get_root_compatibles(barebox)

    set_of_machine_compatible(barebox, "0")
    assert get_of_machine_compatible(barebox) == []

    set_of_machine_compatible(barebox, "1")
    assert get_of_machine_compatible(barebox) == root_compat[:1]

    set_of_machine_compatible(barebox, "2")
    assert get_of_machine_compatible(barebox) == root_compat[:2]


def test_of_machine_compatible_custom(barebox, barebox_config):
    root_compat = get_root_compatibles(barebox)

    custom = "barebox,test-one barebox,test-two"
    set_of_machine_compatible(barebox, custom)
    assert get_of_machine_compatible(barebox) == custom.split()

    # switching back to a numeric value rebuilds the list from the root DT
    set_of_machine_compatible(barebox, "1")
    assert get_of_machine_compatible(barebox) == root_compat[:1]

    # reject reserved <num>: pattern
    keep_me = "barebox,keep-me"
    set_of_machine_compatible(barebox, keep_me)
    assert barebox.run('global.bootm.of_machine_compatible="42:reserved"')[2] == 1
    assert get_of_machine_compatible(barebox) == [keep_me]

    # accept numbers at the start of a compatible
    set_of_machine_compatible(barebox, "420board")
    assert get_of_machine_compatible(barebox) == ["420board"]
