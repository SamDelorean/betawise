# Dwn4 acceptance

Run from the BetaWise root with the pinned toolchain.

```sh
python3 applets/FileManager/tests/recovery/check.py
python3 applets/FileManager/tests/recovery/check-cuts.py
python3 applets/FileManager/tests/installer/check-discovery.py --roms
python3 applets/FileManager/tests/installer/run.py
python3 applets/FileManager/tests/installer/check-slots.py
python3 applets/FileManager/tests/installer/vendor.py
python3 applets/FileManager/tests/compaction/run.py --all-cuts
python3 applets/FileManager/tests/applet-install/run.py --all-cuts
```

The first command needs no private firmware. It checks both native loader
layouts, relocations, worker size, stack frames, the erased reservation and
streamed reconstruction against independently constructed packed images.
The second command needs qemu-m68k and m68k-linux-gnu-gcc. It runs the
production worker against a simulated flash device, interrupting each flash
call halfway and cutting again during recovery. It verifies the descriptor,
worker availability and final applet bytes. The remaining tests need private ROMs. Emulator tests use disposable state.
The slot suite tests low supply before installation and activation, retry,
each replacement slot, downgrade refusal and exhaustion. The compaction
suite compares the complete NOR including bytes outside the applet chain.

Command-boundary cuts model emulator behavior. They do not certify analog
brownout behavior, the battery threshold, interrupted physical erases or
automatic recovery from a torn initial vendor hook.
