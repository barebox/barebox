Release v2026.12.0
==================

Asynchronous aborts are unmasked on ARM
---------------------------------------

barebox now unmasks asynchronous aborts (SError on ARM64) as soon as its
exception vectors are installed in the PBL and in barebox proper. They used
to stay masked until Linux unmasked them, which then warned about a pending
abort on ARM32 (``Hit pending asynchronous external abort``) and usually
panicked on ARM64.

An asynchronous abort caused by barebox or left pending by an earlier boot
stage now stops barebox with an exception instead, also on boards that
booted with that warning so far. The access that triggers it, e.g. to
unclocked or powered down hardware, needs to be fixed.

Boot related globalvars are reverted after booting
--------------------------------------------------

``global.bootm.*``, ``global.linux.*``, ``global.of.*`` and
``global.boot.watchdog_timeout`` are now snapshotted before each boot
entry and each bootm and restored afterwards, so changes made while
booting no longer leak into subsequent boot attempts.

Boot entries therefore no longer need to put Kernel command line options
into ``global.linux.bootargs.dyn.*``. The boot scripts shipped with the
default environment have dropped the ``.dyn`` infix.

``global.linux.bootargs.dyn.*`` variables are no longer cleared after a
boot entry returns, but restored to their previous values. Values set
in this namespace before calling ``boot`` are thus kept and passed to
all boot entries instead of only the first one. Settings meant for all
boot entries should be put into a different variable, e.g.
``global.linux.bootargs.base``, as ``.dyn`` no longer has a special
meaning.

Clock mux rate selection
------------------------

The default rate selection for mux clocks has been aligned with Linux.
Previously, barebox mux clocks selected the parent whose rate was closest
to the requested rate. Now, the default behavior is to select the highest
parent rate that does not exceed the requested rate (round-down).

Drivers that need the old closest-rate behavior should set the
``CLK_MUX_ROUND_CLOSEST`` flag on the mux clock.

Round-down can also fail where the old code could not: when every parent
runs faster than the requested rate there is no candidate left, and
``clk_round_rate()`` and ``clk_set_rate()`` return ``-EINVAL`` instead of
settling on the closest parent.

clk_ops::round_rate removed
---------------------------

``struct clk_ops`` no longer has a ``round_rate`` callback; clock drivers
now implement ``determine_rate`` instead, as in Linux. A ``round_rate``
implementation translates mechanically::

  -static long foo_round_rate(struct clk_hw *hw, unsigned long rate,
  -                           unsigned long *prate)
  +static int foo_determine_rate(struct clk_hw *hw,
  +                              struct clk_rate_request *req)
   {
  -        return compute(rate, *prate);
  +        req->rate = compute(req->rate, req->best_parent_rate);
  +        return 0;
   }

Where ``round_rate`` wrote back a new parent rate through ``*prate``,
``determine_rate`` assigns ``req->best_parent_rate``; the framework
propagates that to the parent when ``CLK_SET_RATE_PARENT`` is set. A
``determine_rate`` can additionally pick a different parent by setting
``req->best_parent_hw``, which ``round_rate`` had no way to express.

``clk_set_rate()`` on a clock that cannot change its rate at all -- no
``set_rate``, no ``determine_rate`` and no ``CLK_SET_RATE_PARENT`` --
now returns 0 and leaves the rate alone, where it used to return
``-ENOSYS``. This matches Linux' ``clk_core_set_rate_nolock()``, which
bails out with 0 once the rounded rate equals the current one. Use
``clk_round_rate()`` to find out which rate a clock will settle on.

devboot is now an option of the boot command
---------------------------------------------

devboot is implemented in C as the ``-D`` option of the ``boot`` command,
which needs ``CONFIG_BOOT_DEVBOOT``. The ``devboot`` command remains as a
shorthand for ``boot -D``, so ``devboot mmc`` keeps working as before.

The ``devboot`` boot target has been removed. Configurations booting with
devboot by default through it, like::

  nv boot.default=devboot@system0

now fail with ``Nothing bootable found on 'devboot@system0'``. Set the
boot target directly and enable devboot separately instead::

  nv boot.default=system0
  nv boot.devboot=1

Kernel command line fragments set by the devboot script no longer need the
``global.linux.bootargs.devboot.`` namespace: all changes the script makes
to the boot related globalvars are reverted once the ``boot`` command
returns.

EFI applications booted via bootm no longer return to barebox
-------------------------------------------------------------

When barebox runs as EFI payload, :ref:`command_bootm` now shuts down
barebox before starting any EFI application, not only EFI-stubbed Linux
kernels. If the application returns, barebox exits to the firmware instead
of returning to the shell or trying the next boot entry.

EFI applications that are expected to return, like an EFI shell, should be
executed directly from the shell instead.

EFI-stubbed kernels started from the shell get no Linux bootargs
----------------------------------------------------------------

When barebox runs as EFI payload, an EFI-stubbed Linux kernel executed
directly from the shell, e.g. ``/boot/bzImage``, used to get the
``global.linux.bootargs.*`` variables as its load options and thus as
kernel command line. Now it only gets the arguments following its path on
the command line, usually none, so the kernel starts without ``console=``
and the other options configured in barebox.

Boot the kernel with :ref:`command_bootm` instead, which keeps passing the
Linux bootargs (see :ref:`efi_load_options`).

Legacy bootargs variable ignored with CONFIG_FLEXIBLE_BOOTARGS
--------------------------------------------------------------

With ``CONFIG_FLEXIBLE_BOOTARGS`` enabled, the kernel command line used to
fall back to the legacy ``bootargs`` environment variable whenever the
concatenation of all ``global.linux.bootargs.*`` variables came out empty.
This fallback is gone, only the global variables are used now.

The fallback was already mostly unreachable: once a boot entry had run,
``global.linux.bootargs.dyn.ip`` and ``global.linux.bootargs.dyn.root`` were
registered and the separator between the two empty variables made the
concatenation non-empty.

Set ``global.linux.bootargs.base`` instead of ``bootargs``, or disable
``CONFIG_FLEXIBLE_BOOTARGS`` to keep using the legacy variable.

``global.linux.mtdparts.*`` and ``global.linux.blkdevparts.*`` are now
passed to the kernel even if no ``global.linux.bootargs.*`` variable has a
value. Previously, they were dropped along with taking the fallback.

Absolute symlinks are resolved from the root directory
------------------------------------------------------

The target of an absolute symbolic link is now looked up from barebox' root
directory, like in Linux. It used to be looked up relative to the directory
containing the link, so that a link ``/tmp/b`` to ``/tmp/a`` resolved to
``/tmp/tmp/a``.

Relative links are not affected. This includes the links generated by
Debian and Ubuntu (``/vmlinuz`` and ``/initrd.img`` pointing to
``boot/...``), by OpenEmbedded (``/boot/Image`` pointing to
``Image-<version>``) and the merged-/usr links like ``/lib`` pointing to
``usr/lib``.

The old lookup only found the intended file for absolute links in the top
directory of a mounted root file system. None of the generators above
creates these, so only hand-made links are affected, e.g. ``/Image``
pointing to ``/boot/Image-6.12`` on a root file system mounted at
``/mnt/mmc0.1``. ``bootm /mnt/mmc0.1/Image`` now looks for
``/boot/Image-6.12`` in barebox' root directory and fails. Make the link
relative (``boot/Image-6.12``), or pass the path of the link target
directly.

Orion NAND flash is now called nand0
------------------------------------

The NAND controller driver of the Marvell Orion and Kirkwood SoCs now
registers its flash as ``nand0`` like all other raw NAND drivers, so
``/dev/orion_nand0`` and its partitions, e.g. ``/dev/orion_nand0.barebox``,
become ``/dev/nand0`` and ``/dev/nand0.barebox``. Board code and
environments using the old names need to be adapted.

As the driver failed to probe in releases since v2024.05.0, this mainly
concerns setups updated from older releases.
