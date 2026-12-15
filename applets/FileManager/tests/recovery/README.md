# Private recovery acceptance

All fixtures use disposable emulator state and pinned private firmware hashes
from [NativeFixture.py](../flash-engine/NativeFixture.py). No script opens physical USB devices or
modifies an existing session. Neo assertions use CPU/RAM/NOR, not screenshots.

From the repository root:

```
python3 applets/FileManager/tests/recovery/check.py
python3 applets/FileManager/tests/recovery/run.py
python3 applets/FileManager/tests/recovery/boot.py
python3 applets/FileManager/tests/recovery/vendor.py
```

`check.py` is part of `make check`: independent CRC-32 vectors, wire sizes,
mutable-field exclusions, inner/envelope separation, capsule/bootstrap helper
and relocation audits, and linked stack-frame bounds. The other commands need
the private ROMs and workspace MAME. `boot.py --model neo --case complete` selects
cases; default runs all. `run.py` executes resume, handoff and peer retirement
against each native flash device. `boot.py` exercises actual SmallROM entry,
sector copies/erases, interrupted durable boundaries, scratch reuse and rollover,
whole-image comparisons, and native firmware restart. A 128 KiB file is created
and verified through real file syscalls. Refusal cases compare its qualified
metadata and full logical payload without calling OS services before startup.
Those services may not have usable vectors yet.

The harness keeps temporary observation data below the capsule in reserved
hardware-stack RAM. Its native file helper runs above the file arena too. Warm
INIT is observed through executed callback writes, and checks cleared A5 and
rebuilt ROM pointers against independently saved context addresses. Fully lost
SRAM uses the board model's fresh-SRAM/reset-vector initializer and asserts
successful cold initialization, not preservation of nonexistent RAM files.

`vendor.py` tests all 64 AS3000 and 16 Neo monotonic hook-operand bit patterns via
actual native service keys/password. For USB acceptance build the isolated
controller-adapter executable, then run:

```
python3 applets/FileManager/tests/recovery/build-updater-emulator.py /tmp/fm-updater
python3 applets/FileManager/tests/recovery/vendor.py --usb --mame /tmp/fm-updater/mame
```

Local sockets need sandbox permission. The intact-hook case enumerates the
original updater, exchanges protocol/version and buffer data, erases/programs/
reads back owned disposable flash, clears it again, then boots normally. The
broken-trampoline case still enumerates/exchanges data but deliberately does not
try to boot the broken normal path. Whole-NOR comparisons reject collateral
writes. Original vendor paths remain unmodified.

The isolated adapters model D11 bus-reset function enable; Neo even-byte MMIO
lanes, cable VBUS, device-enable retention, TX validation and RX release. Neo
PF1/PG7/PK1 board-input taps follow the test peer's attached cable state. These
are explicitly modeled assumptions, not physical-device qualification. See the
adapter source and [the recovery contract](../../../../research/flash-b3/recovery-contract.md) for limitations.
