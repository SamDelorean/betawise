# Direct applet installation acceptance

Run from the BetaWise root with the pinned toolchain, reviewed private ROMs
and workspace USB-capable MAME. Fixtures use the [pinned firmware hashes](../flash-engine/NativeFixture.py), disposable NVRAM and emulator working directories with `-noreadconfig`.
No test opens a physical USB device or writes a saved session.

```
python3 applets/FileManager/tests/check-usb.py
FILE_MANAGER_PACKET_SIZE=64 python3 applets/FileManager/tests/check-usb.py
python3 applets/FileManager/tests/applet-install/run.py
python3 applets/FileManager/tests/applet-install/run.py --model as3000 --case append --all-cuts
python3 applets/FileManager/tests/applet-install/run.py --model neo --case grow --all-cuts
python3 applets/FileManager/tests/applet-install/check-usb.py
```

The first two commands are part of `make check`. They exercise the actual MTP
parser, installer, walker and sector planner with a synthetic native allocator
and independent activation interpreter. Refusals cover bad size, ID, version,
initial-file requests, alignment, callback/resource/footer, RAM/slot/full limits,
missing self-upgrade contract, partial uploads and failed flash writes. Further
writes after failure are rejected. Split magic across two sectors, three-sector
replacement, alternate footer and payloads larger than free RAM are covered.

`run.py` uses real native firmware file operations, the RAM flash worker,
production journal publisher, installed immutable bootstrap and replaceable
capsule. Append/grow/shrink/boundary cases run on AS3000 and Neo 3.15. Append
images are 240 KiB / 1 MiB, larger than available file RAM. A newly added SDK
applet must receive ordinary INIT with a separate, valid A5 allocation. Checks
also cover the repaired file/A5 boundary, changed RAM requests, native current
files/passwords/positions, old archive versions, bound clipboard cleanup and
whole-NOR equality outside explicitly owned writes. The added SDK child must
create/write a file in its own native folder without damaging existing files.

`--all-cuts` stops on executed flash commands at receipt body/magic, image
header/body/footer, plan body/capsule/commit, scratch erase/data, prepared,
target erase/data, applied, done, handoff and final retirement. Uncommitted
uploads must remain invisible and boot without further NOR writes. Committed
plans must resume to the same complete NOR as an uninterrupted activation.
A cut after image verification may already have snapshotted current lengths;
partial uploads must retain the earlier saved extents. Select cases with
`--model`, `--case`, and repeatable `--cut` filters; `--output` explicitly retains disposable diagnostics.

`check-usb.py` needs permission for local sockets. It drives actual native
foreground keys and D11/ISP1763 packets through the production FileManager,
including cancel with live whole-NOR comparison, setup, hidden/visible volumes,
self-upgrade, a new applet, complete success response consumption, native restart,
plan retirement, callback/controller reacquisition and exact installed readback.
Neo notices use independently authored native-font bitmaps, stable controller
RAM and explicit cursor-state checks; no screenshot inference is used.

Supplement with the recovery boot/vendor-service, compaction, archive UI and
existing six USB regression cases. Full workspace validation remains
`make clean`, `make all`, `make check-all` before committing.

The shared archive stack audit also bounds installer frames (584-byte admission,
1,088-byte publication, 64-byte finish, 376-byte focus recovery), forbids heap
allocation and limits retained installer state to 768 bytes. Input-image size
does not change those budgets.
