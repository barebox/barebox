Orion NAND flash is now called nand0
------------------------------------

The NAND controller driver of the Marvell Orion and Kirkwood SoCs now
registers its flash as ``nand0`` like all other raw NAND drivers, so
``/dev/orion_nand0`` and its partitions, e.g. ``/dev/orion_nand0.barebox``,
become ``/dev/nand0`` and ``/dev/nand0.barebox``. Board code and
environments using the old names need to be adapted.

As the driver failed to probe in releases since v2024.05.0, this mainly
concerns setups updated from older releases.
