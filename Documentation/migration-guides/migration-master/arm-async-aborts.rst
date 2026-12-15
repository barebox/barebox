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
