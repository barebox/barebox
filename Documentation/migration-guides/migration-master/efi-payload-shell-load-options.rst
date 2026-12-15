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
