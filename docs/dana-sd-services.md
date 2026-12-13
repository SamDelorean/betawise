# OS3K Dana SD services — trap #8 extension

## Status

**DEFINED — OS3K Dana extension, interface version 1.** This is not a
reconstructed System 3 interface: it was designed for OS3K Dana (System 3
adapted to the AlphaSmart Dana), so the reconstruction confidence levels used
elsewhere in `docs/` do not apply. The contract below is the specification;
the OS3K Dana hardware layer implements it.

Public declarations: `os3k/dana.h`. Library code: `os3k/dana.c`.
Regression probe: `tests/applets/DanaSdProbe/`.

## Why `trap #8` and not new A-line numbers

The A-line table belongs to System 3. Its unused and unpopulated slots are
documented in this repository as null vectors or blocked entries, and future
firmware evidence may still give them meaning. Defining Dana services there
would mix designed behavior into reconstructed evidence. `trap #8`
(vector `0xA0`) is not installed by System 3 or by the NEO / Dana Small ROMs,
so OS3K Dana claims it for its own services and leaves the A-line ABI
untouched.

## Hardware guard

OS3K Dana places two long words immediately before its trap #8 handler:

| Offset from handler | Value |
| ---: | --- |
| `-8` | `0x44414E41` (`'DANA'`) |
| `-4` | interface version (`1`) |

`DanaIsPresent()` reads vector `0xA0`, rejects odd addresses and addresses
below `0x400`, and checks both words. It calls nothing. Every public wrapper
checks it first and returns `DANA_E_NOT_DANA` (`-1`) when it is false, so a
Dana-only applet that runs on an AlphaSmart 3000, NEO or NEO2 never executes
`trap #8` (whose default handler there is an exception).

## Calling convention

Same two layers as the System 3 calls (`_OS3K_ClearScreen` / `ClearScreen`):

- raw entries `_Dana_*` are `moveq #n,d0; trap #8; rts`, one section each;
- public wrappers `Dana*` add the hardware guard.

Arguments stay on the stack as for any C call (32-bit slots); the handler
reads up to four of them after its own return frame. The result is returned
in `d0`. Registers follow the usual C rules (`d0-d1/a0-a1` scratch).

| `d0` | Raw entry | Public wrapper |
| ---: | --- | --- |
| 0 | `_Dana_ApiVersion` | `int32_t DanaApiVersion(void)` |
| 1 | `_Dana_SdMount` | `int32_t DanaSdMount(void)` |
| 2 | `_Dana_SdUnmount` | `int32_t DanaSdUnmount(void)` |
| 3 | `_Dana_SdList` | `int32_t DanaSdList(const char *folder, DanaFileInfo_t *entries, uint16_t max)` |
| 4 | `_Dana_SdRead` | `int32_t DanaSdRead(const DanaFileInfo_t *file, uint32_t offset, void *buffer, uint32_t len)` |

Numbers from 5 upwards are reserved for OS3K Dana system tools and are not
part of the public SDK. An unknown number returns `-1`.

## Errors

| Value | Name | Meaning |
| ---: | --- | --- |
| `-1` | `DANA_E_NOT_DANA` | not OS3K Dana, or unknown service |
| `-2` | `DANA_E_NOT_MOUNTED` | `DanaSdMount()` has not succeeded |
| `-3` | `DANA_E_NOT_FOUND` | folder not found |
| `-4` | `DANA_E_ARG` | invalid argument (NULL pointer, `max == 0`) |
| `-5` | `DANA_E_SD` | no card, no FAT16/FAT32 file system, or I/O error |

## Services

**`DanaSdMount`** powers the card in the SD slot, initializes it in SPI mode
and mounts its first FAT16/FAT32 partition. Returns `0` or `-5`; on failure the
card is powered off again.

**`DanaSdUnmount`** powers the card off. The card draws current only between
mount and unmount; applets should unmount as soon as they are done (battery
life is meant to match the NEO).

**`DanaSdList`** lists the root (`""` or `"/"`) or one folder of the root,
matched case-insensitively against its long or 8.3 name. Volume labels, deleted
entries and `.`/`..` are skipped. It fills at most `max` entries of
`DanaFileInfo_t` and returns the number filled.

```c
typedef struct _DanaFileInfo_t {
    char name[64];       /* long name (ASCII, others -> '_') or "NAME.EXT", NUL-terminated */
    uint32_t size;       /* bytes */
    uint32_t cluster;    /* opaque: identifies the file for DanaSdRead */
    uint8_t attr;        /* FAT attributes; DANA_ATTR_DIR (0x10) for folders */
    uint8_t reserved[3];
} DanaFileInfo_t;        /* 76 bytes */
```

**`DanaSdRead`** reads up to `len` bytes starting at `offset` of a file
returned by `DanaSdList`, and returns the number of bytes read (`0` at end of
file). It is read-only; there is no write service in version 1.

## Validation status

| Case | Environment | Status |
| --- | --- | --- |
| Library and probe build | `make -C os3k clean all`, `DanaSdProbe` | see commit |
| Mount, list, read on OS3K Dana | DANA-emu | pending |
| Guard on NEO (`Not OS3K Dana`, no trap) | NEO emulator | pending |
| Physical Dana | — | not run (no hardware yet) |

## Not covered yet

Second SD slot, writing files, touch screen, Wi-Fi (Dana Wireless). Each will
get its own service numbers and documentation when it is designed.
