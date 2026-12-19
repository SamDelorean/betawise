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
python3 applets/FileManager/tests/compaction/run.py --stationary --all-cuts
python3 applets/FileManager/tests/applet-install/run.py --all-cuts
```

The first command needs no private firmware. It checks both native loader
layouts, relocations, worker size, stack frames, the erased reservation and
streamed reconstruction against independently constructed packed images.
It also runs `check-loader.py` with the pinned assembler, m68k-linux-gnu-gcc
and qemu-m68k. That test executes `downward-family.S` with `DWN4_AUTO` for
both families against independently authored records: source retries,
conflicting and duplicate records, every site index, both worker parts,
maximum combined size, malformed lengths and offsets, and minimum spans.
Flash guard pages and RAM canaries check reads and writes; invalid bounds
must be refused with the entire flash mapping inaccessible. This assembly
execution supplements the C search differential checks and static layout
checks; it does not execute the supervisor entry or gate under Linux.
The second command needs qemu-m68k and m68k-linux-gnu-gcc. It runs the
production worker against a simulated flash device, interrupting each flash
call halfway and repeating erase cuts with an apparently blank sector.
For each resulting image it interrupts every flash call on the recovery
path in turn, then boots again. It checks worker availability, final applet
bytes and that a suspect sector gets a real erase before programming.
Two layouts reclaim only a torn gzip length or a partial upload crossing
a sector boundary. A torn last scratch erase can still require confirmed
workspace cleanup.

The remaining tests need private ROMs. Emulator tests use disposable state.
The slot suite tests low supply before installation and activation, retry,
each replacement slot, downgrade refusal and exhaustion. The compaction
suite compares the complete NOR including bytes outside the applet chain.
The `gzip-size` and `gzip-data` cases interrupt a target erase during
reclamation and reboot through SmallROM.

Command-boundary cuts model emulator behavior. They do not certify analog
brownout behavior, the battery threshold, interrupted physical erases or
automatic recovery from a torn initial vendor hook.

The regular firmware-free checks also build the family-specific images,
check the selected gate and slot symbols, compare loader bytes at three
link addresses, test CRC continuation and guard the end of each QEMU
scan range. The worker cut test now runs in this suite. The private
emulator suite includes the installer service-key and Neo boot tests.
The five guard-page ranges are standalone loader inputs, not synthetic
native discovery claims. In particular, shortening a native Neo pool to
`0x5f0000` can admit two handoffs; native discovery must keep rejecting that
ambiguity. Discovery and scratch selection are checked separately.

Use `python3 applets/FileManager/tests/compaction/run.py --all-cuts --case retry`
to interrupt descriptor publication twice before commitment. Add
`--model neo1` for the 2 MiB Neo. The test checks that the descriptor
remains unpublished, verifies no collateral flash changes and completes
the move on the next attempt. It exercises compatible prefixes of the
same plan. It cannot establish recovery from arbitrary bit corruption.

The `recycle` cases exercise incompatible interrupted publications.
Run from the BetaWise root with disposable emulator state.

```sh
python3 applets/FileManager/tests/compaction/run.py --all-cuts --case recycle --case recycle-cut
python3 applets/FileManager/tests/applet-install/run.py --case grow --all-cuts --cut recycle
```

The first changes the archive after a publication cut and interrupts
scratch staging. The second abandons activation and cuts staging with
an orphan at the tail. Both require compaction to finish in the same
handoff as repair and compare the entire flash image. The additional
`recycle-cut` case interrupts the original sector erase, corrupts the
pending RAM plan and verifies that only the stale slot was cleared before
retrying. The worker model also cuts each repair flash call and subsequent
recovery calls across five layouts and tests the combined handoff with
both retained and lost plans.
