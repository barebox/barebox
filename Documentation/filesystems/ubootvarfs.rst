.. index:: ubootvarfs (filesystem)

.. _filesystems_ubootvarfs:

U-Boot environment filesystem
=============================

barebox supports accessing U-Boot environment contents as a regular
filesystem in both read and write modes.  U-Boot environment data
(ubootvar) device supports automount, so no explicit mount command
should be necessary and accessing the environment should be as easy
as:

.. code-block:: console

  barebox:/ ls -l /mnt/ubootvar0

Each variable is a file in the root directory. Variables whose name
cannot be a file name, because it contains a ``/`` or is ``.`` or
``..``, are not listed. Such records, records without ``=`` and
unterminated data would be written back without a file to remove them
through, so an environment holding any of them is mounted read-only.

However the filesystem can be explicitly mounted with the following
command:

.. code-block:: console

  barebox:/ mount -t ubootvarfs /dev/ubootvar0 /mnt/path

Only U-Boot environment data devices can be mounted this way.

**NOTE** Current implementation of the filesystem driver uses lazy
synchronization, any changes made to the environment will not be
written to the medium until the filesystem is unmounted (will happen
automatically on barebox shutdown).
