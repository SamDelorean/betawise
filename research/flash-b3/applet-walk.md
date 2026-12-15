# Read-only applet walk and ROM discovery

The [walker](../../applets/FileManager/AppletWalk.c) reads the applet chain
without writing flash or changing the firmware directory.

## System lookup

A23C / AppletFindById searches from directory slot zero. System has ID zero
in all three pinned ROMs. Its successful index result is zero, which is also
returned on failure; testing D0 alone cannot resolve System. A0 is the matched
header on success and may be a stale entry/last header on failure. A1 retains
the directory base in the reviewed lookup bodies.

The private SDK adapter `_OS3K_AppletLookupById` captures D0/A0/A1 immediately.
It checks the index range, pointer alignment, A0 membership at the returned
index, signature and ID before returning success plus optional header/index
outputs. Failed calls clear the outputs. A0 is not dereferenced merely because
it is nonzero. The existing ID getter retains its zero-ID exclusion; enumeration
uses resolved indices from the ID adapter. See [the metadata audit](../syscalls/applet/font-access.md).

System's header is inside its firmware payload, not at its beginning. Its
romUsage is not a safe substitute for the main firmware's contiguous extent:
for example AS3000's System header at 4E8380 declares 44000 bytes. Do not add
that size to the header address to derive a partition boundary.

## Locate existing read-only services

The locator scans an already mapped, qualified main-ROM range for the complete
append-scanner instruction shape, resolves its PC-relative validator call, and
checks the entire validator shape. Variable operands must agree: RAM base,
RAM limits, region capacity/end, and (on newer firmware) the runtime bounds
pointers. Multiple matches, changed instructions, inconsistent operands or bad
bounds reject discovery. Short magic signatures alone are insufficient.

| Firmware | Append routine | Validator | Applet bounds |
| --- | --- | --- | --- |
| AS3000 3.01 | 4C2FEE | 4C3248 | 408000..4C0000 |
| Neo 3.01 | 5C2E3A | 5C3094 | 408000..5C0000 |
| Neo 3.15 | 41307A | 41330C | Runtime begin/end, normally 470000..800000 on 4 MiB |

This recognizes two reviewed instruction shapes across three ROMs. It is not
an arbitrary-firmware locator. FileManager still requires its existing ROM
qualification before probing the mapped main range; locating these services
does not expand USB/backend compatibility. Neo 3.01 discovery is audited,
but FileManager USB remains qualified for AS3000 3.01 and Neo 3.15.

## Walker and native validation

FileManager's walker uses the located native validator for each image. This is
a read-only validator, not the boot initializer (which changes directories,
allocates RAM and can query/program flash). It receives the candidate address,
RAM budget and a zero live-only selector. Header fields and live/deleted state
are exposed to callers without buffering all images.

Native validation checks the C0FFEEAD signature, declared size against the
region capacity/end, footer, RAM request against both the managed arena and
supplied budget, and nonzero callback offset no greater than region capacity.
It accepts CAFEFEED at either declared end minus four or declared end minus
six. The latter permits two bytes after the marker; their value is not checked.
The original reason for the alternate form is unestablished. In either case
the next image begins at the full declared end, without a 512-byte or four-byte
rounding step. An even address is sufficient for the inspected 68000 accesses.

The two modes deliberately reproduce different native callers:

* Tail mode uses a fixed RAM budget, includes deleted images, and returns a
  zero append address when the candidate reaches end minus 88h.
* Startup mode decrements the budget only for live images. Images whose flags'
  high byte is not FF are skipped for registration but still occupy the chain.
  The outer structural check also applies to deleted images. Walking stops at
  the first invalid image; there is no forward signature search.

The walker additionally rejects zero/too-small lengths, odd lengths, overflowing
or out-of-range extents, and truncated headers before calling the ROM. These
are explicit safety differences: do not reproduce a native infinite loop,
address error or out-of-allocation read. Unsafe metadata makes capacity unknown.
The validator's callback test does not prove the callback lies inside its own
image; do not mistake native acceptance for complete installation validation.

The space dialog now obtains System through the adapter, discovers the routines
and bounds, then uses tail-mode walking instead of a fixed-address append call.
The append routine remains available as a comparison oracle for acceptance.
Neither mode is a compaction engine or permission to erase reported extents.

## Interrupted appends

The scanner stops at an incomplete tail. Earlier applets remain reachable,
but bytes beyond the last valid footer may already be programmed. A scanner
result alone therefore cannot authorize a write. Publishing a missing footer
could expose a partial live image. Keep the signature erased until the image
is verified and account for the interrupted allocation before reuse.

## Reproduce

From `betawise/`:

```
python3 tests/qemu/applet-flags.py
python3 applets/FileManager/tests/check-applet-walk.py
python3 applets/FileManager/tests/check-applet-walk.py --roms
python3 research/syscalls/applet/audit-font-access.py --mame --output /tmp/header-audit
python3 applets/FileManager/tests/check-usb-applet.py
python3 applets/FileManager/tests/check-usb-neo.py
```

The firmware-free walker checks cover both shapes and RAM models, duplicate and
altered code rejection, both footer positions, two-byte-aligned image steps,
live/deleted accounting, different RAM-budget modes, invalid callbacks, full
tails and unsafe extents that must never enter the ROM. `--roms` hash-checks
all three original images and asserts discovery results against reviewed
addresses. The SDK QEMU fixture covers System, installed indices, failed/empty
lookups and poisoned pointers; the original-ROM Neo probe also executes the
compiled System adapter. FileManager acceptance executes the real validator
and compares space against independently traversed flash metadata.

Results: `make check`, SDK QEMU checks, original-ROM discovery for all three
images, the ten-case original Neo adapter probe, and all three FileManager
USB/UI cases on each platform passed. Both platform suites now include an
unregistered removed image with two trailing FF bytes after its footer and
live applets after it; native boot and the new capacity walk reach those later
applets. Neo compares the complete information-screen bitmap independently.
No physical-device flash operation was attempted. These initial measurements
preceded the archive implementation; its commit repeats the required complete
clean/build/check-all sequence.
