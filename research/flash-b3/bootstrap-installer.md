# Private bootstrap installer qualification

This is a FileManager-private prototype. It programs only disposable emulator
NOR in acceptance tests; the browser does not install it automatically. Hardware
SmallROM programming is not qualified by emulator execution.

## Discovery and physical geometry

`FlashCatalog` probes CFI from a stack-copied worker and obtains stable JEDEC IDs.
Both command families are reset before returning to ROM, even after an
unsuccessful family/address probe. CFI region sizes, interface, byte lanes and
capacity are validated. AMD/ST top-boot descriptors need orientation from PRI;
if PRI is absent, a known ID must independently establish the sector map.
Unknown ambiguous geometries fail closed. Probe results grant no write range.

The fallback catalog follows the manufacturer datasheets collected in
[the device table](updater-chip-geometries.md), not the packed updater constants.
The older Intel/Micron 1 MiB map and the later Intel B3 map are different.
Word-mode and byte-mode device IDs must not be confused. CFI paired-byte parts
scale both capacity and sector sizes; their table lanes must agree. Tested
legacy fixtures include 512 KiB, 1 MiB, 2 MiB and 4 MiB parts. Only the native
AS3000 Micron and Neo ST model paths have device-level emulator acceptance.

`FirmwareDiscovery` gets the directory from the native `AppletFindById`
adapter, validates System membership, then locates its enclosing firmware
package through the header offset and first update descriptor. System's size
is package usage, not an extent beginning at the interior System header.
The reviewed native append/validator instruction bodies establish the applet
region. RAM bounds must agree with System usage and the hardware stack reserve.
Startup instruction relationships locate the init, progress and startup words.
No version/address table is used in the implementation.

The second firmware descriptor establishes the allocated end of SmallROM.
The normal handoff must be `JSR absolute; RTS`, targeting the native
`ANDI SR; JMP warm-start` trampoline. The warm-start stack, zero A6 and jump are
cross-checked. Candidate jumps must be reachable using only one-to-zero bit
changes and fit the bootstrap, trampoline and identification trailer entirely
inside the unused tail. Unknown occupied code bytes are refused.

Private-image qualification derives the following addresses (results, not an
implementation lookup table):

| Firmware | Hook operand | Original target | Candidate | Bootstrap entry |
| --- | --- | --- | --- | --- |
| AS3000 3.01 | 400BDA | 4FFF98 | 403F98 | 403A96 |
| Neo 3.01 | 40132A | 5FFF98 | 405F98 | 405A96 |
| Neo 3.15 | 401440 | 46FF98 | 405F98 | 405A96 |
| [Neo 2005 SmallROM and 3.15](mixed-neo.md) | 40132A | 5FFF98 | 405F98 | 405A96 |

All values are hexadecimal. Each candidate satisfies
`(original & candidate) == candidate`. AS3000 and Neo 3.15 also execute the
locator through the actual SDK adapter in MAME. Neo 3.01 has read-only private
image qualification; it is not an additional device-level acceptance claim.

## Publication and recognition

The immutable template is 1,352 bytes, with its six-byte jump hole at offset
502 hex. A separate 32-byte `FMBT` identification trailer occupies the end of
SmallROM: ABI version, template extent, entry/config/trampoline addresses,
code CRC and trailer CRC. This identifies the installed ABI across ordinary
FileManager upgrades without requiring the current compiler's code bytes to
match the installed implementation. The immutable ABI's fixed extent remains
part of that contract.

Provisioning requires three complete, equal-size main sectors near the tail inside the
native applet region: two journal banks and one scratch sector. It refuses
existing applet overlap and any non-FF workspace byte. The installed config
fixes those addresses. This costs 384 KiB on the tested AS3000 geometry and
192 KiB on the tested Neo. A top-boot device also reserves its smaller tail
sectors; these cannot serve as scratch for a larger main sector. It is not free space that another installer may use.
External Manager/erase-all operations remain incompatible unless coordinated.

The installer preflights every desired code and trailer bit before issuing a
pulse. It writes/verifies the identification trailer first, then writes/verifies
the entire configured bootstrap and trampoline. Only then does it program the
hook operand. No SmallROM erase command exists in this installer. A torn
trailer is retried only while the code window remains erased; a valid trailer
allows resuming an incomplete matching body. Conflicting bits are refused.
A valid installed ABI is reused rather than rewritten during an applet upgrade.

Hook activation itself is **not electrically atomic**. An intermediate operand
can prevent ordinary boot. The independent vendor service-key/password route
precedes this hook; step-two acceptance tested every monotonic hook-bit pattern
on both native models and exercised its USB protocol with the documented
isolated controller adapters. This is a manual recovery route, not automatic
completion of a torn activation and not proof that the vendor updater can
rewrite its own executing SmallROM safely. Do not claim either behavior.
Later archive/compaction cuts use the already installed bootstrap and journal;
they have a different recovery contract from this one-time activation risk.

## Reproducible acceptance

Run from `betawise/`, with the pinned toolchain built separately:

```
python3 applets/FileManager/tests/installer/check-catalog.py
python3 applets/FileManager/tests/installer/check-discovery.py
python3 applets/FileManager/tests/installer/check-discovery.py --roms
python3 applets/FileManager/tests/flash-engine/run.py
python3 applets/FileManager/tests/installer/run.py
python3 applets/FileManager/tests/installer/vendor.py
```

The vendor test uses bytes programmed by the actual installer, including its
identification trailer, for all hook-bit service-key patterns. It also accepts
`--usb --mame /tmp/fm-updater/mame` for the isolated adapter USB cases described
in the recovery test README. These require local socket permission.

The first two are firmware-free checks. Private checks verify original hashes.
Native tests use disposable NOR/RAM, RAM-resident workers, masked command
cycles and complete NOR comparisons. The flash test includes a low-stack
refusal before allocating its worker. The installer matrix covers torn
identification prefixes, partial code/configuration, incompatible bytes and
occupied workspace. Successful retries must produce the exact uninterrupted
image, reopen through discovery, then execute the installed hook and actual
vendor warm path. Refusals must leave NOR unchanged.

Neo's vendor warm path emits CFI/autoselect cycles and four idempotent FFFF
programs at 400418..40041E in this fixture. These are vendor operations, not
writes by the idle bootstrap; the test permits only their observed targets and
data, forbids erase commands, and still requires exact whole-NOR equality.
Their purpose and physical-device values are not inferred from this fixture.

See the [recovery contract](recovery-contract.md) for journal ordering and
the [installer tests](../../applets/FileManager/tests/installer/README.md) for prerequisites.
