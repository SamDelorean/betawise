# Bootstrap installer prototype tests

See [installer qualification](../../../../research/flash-b3/bootstrap-installer.md)
for commands, prerequisites, layout and limitations. `check-catalog.py` and
`check-discovery.py` are firmware-free; `check-discovery.py --roms` checks the
three hash-qualified originals. `run.py` executes installer/reopen/warm boot and
partial-publication/refusal cases on disposable AS3000 and Neo NOR.

These tests never open physical USB devices or program real flash. Activation
cuts differ from archive recovery: an intermediate hook operand may require
manual vendor service. The existing recovery vendor suite checks that separate
path; do not label it automatic installer recovery.

`python3 applets/FileManager/tests/installer/vendor.py` exercises the native
Right Shift + Comma + Period + Slash chord and ERNIE password against all
64 AS3000 and 16 Neo monotonic hook-operand patterns, including both endpoints.
It asserts arrival in the vendor updater, unchanged NOR, and no execution of
the patched normal-handoff JSR. The execution assertion observes its stack
write: the JSR follows the password routine and can be prefetched without
being executed. AS3000 observation starts with the fixture's key-latching
reset. These are disposable emulator checks, not physical brownout tests.

## Neo 3.15 boot selection

Run `python3 applets/FileManager/tests/installer/check-neo-boot.py` with
the private Neo packages and MAME drivers. It watches the return-address
write of each JSR and reads the native applet ceiling from RAM. The 2 MiB
updated fixture replaces only the SmallROM region in a disposable copy.
Two negative controls change one byte in the expected primary name or
the supplied secondary name to isolate the two validation decisions.

| SmallROM | Capacity | Input | JSR | Target | Exclusive end |
| --- | ---: | --- | --- | --- | --- |
| 2005 | 2 MiB | Normal | 401328 | 5FFF98 | 5F0000 |
| Updated | 2 MiB | Normal | 40143E | 46FF98 | 600000 |
| Updated | 4 MiB | Normal | 40143E | 46FF98 | 800000 |
| Updated | 2 MiB | Q+A+Z or primary name mismatch | 401486 | 5FFF98 | 600000 |
| Updated | 2 MiB | Q+A+Z, secondary name mismatch | 40143E | 46FF98 | 600000 |

Addresses are hexadecimal. System 3.15 probes capacity at 417094 and
writes the end to E8E. Above 2 MiB it adds 400000. At or below 2 MiB it
tests byte 400414, adding 3F0000 for zero and 400000 otherwise. The two
SmallROM images have 00 and 01 respectively.

The newer SmallROM checks the primary identity at 40126E. If that fails,
or the three matrix codes 3C, 2C and 6C are held, it checks the legacy
identity at 4012AC. A successful legacy check selects D6 = 2. Otherwise
the primary selection survives if valid. With neither valid it calls
the updater. The dispatch at 4012C8 branches on D6. The 2005 SmallROM
has only the legacy call.

The installer patches the normal path. Holding Q+A+Z with a valid
compatibility segment can bypass the installed hook on the newer ROM.
Use normal startup for recovery. Do not reclaim the legacy trailer on
the basis of the RAM limit alone. With that trailer present, both 2 MiB
fixtures select scratch at 5E0000 and leave 5F0000..600000 untouched.
The private discovery suite also checks refusal when those RAM limits
are exchanged. The wrong limit can admit both calls or expose the only
legacy call target to writes.
