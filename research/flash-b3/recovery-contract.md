# File Manager recovery contract

[SmallROM setup](bootstrap-installer.md) installs one permanent gate and
the first Dwn4 loader. [The assembly locator](downward-family.S) accepts a
committed, checksummed [descriptor](../../applets/FileManager/Dwn4.h) only
at one of its recorded offsets. Multiple valid copies must agree. No active
descriptor means ordinary vendor startup. A conflicting descriptor, bad
binding or unavailable worker stops the boot path before the vendor scanner.

[The RAM worker](../../applets/FileManager/DwnWorker.c) handles both
[compaction](compaction-publication.md) and [activation](applet-installation.md).
The worker and the 208-byte erased reservation are part of the applet image.
The first slot does not pin a particular applet release. The installation
receipt and the hardware binding contain no per-operation state.

This is experimental. The [tests](../../applets/FileManager/tests/recovery/README.md)
exercise disposable NOR, including interrupted recovery. No automatic repair
is promised for an interrupted initial vendor hook, arbitrary flash corruption,
an incompatible firmware replacement or loss of retained RAM.
