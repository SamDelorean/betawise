# 2005 Neo SmallROM with System 3.15

The 2 MiB AMD Neo boots the original 2005 SmallROM and all three US
System 3.15 segments in MAME. The firmware selects ISP1161 (041A = 2).
The native applet pool is 470000..5F0000, end exclusive. With a blank tail
the Dwn4 workspace occupies 5E0000..5F0000. The last sector is reserved.

[Discovery](../../applets/FileManager/FirmwareDiscovery.c) preserves the
original 40132A operand's destination, 5FFF98, in the recovery binding.
The third descriptor must cover the final KiB and terminate the table.
The ten-byte entry must match 46FF98 and jump to a verified warm start
in main firmware. Both entries lead to 410082. Corrupt copies, a changed
descriptor and an applet pool overlapping the final sector fail discovery.

## Reproduction

Use a sibling MAME build with the ISP1161 and the pinned BetaWise toolchain.
The [fixture](../../applets/FileManager/tests/flash-engine/NativeFixture.py)
checks the private 2005 SmallROM from the 3000 SmartApplets directory and
System 3.15 from the Neo directory. The installed USB screen suite also
uses the normal Neo package pair. Run from BetaWise with local loopback
available for the USB tests.

```sh
python3 research/flash-b3/check-mixed-neo.py
cd applets/FileManager
python3 tests/installer/run.py --model neo1
python3 tests/installer/check-slots.py --model neo1
python3 tests/compaction/run.py --model neo1 --all-cuts
python3 tests/applet-install/run.py --model neo1 --all-cuts
python3 tests/applet-install/check-usb.py --model neo1
python3 tests/check-usb-neo.py --neo1
```

The cold boot reached the native scanner and applet callback. MAME rejected
a mounted applet crossing the pool end by two bytes. Setup, retry, slot
replacement, USB self-upgrade and append passed. Compaction recovered at
descriptor, commit, scratch write, target erase and target write cuts.
Whole-image comparisons include the reserved sector. Unplug before Esc
so the stock firmware cannot claim the cable on return.

These tests exercise disposable MAME images. Physical USB, power loss
during a physical erase and a torn initial vendor hook remain unqualified.
See [installation limits](bootstrap-installer.md).
