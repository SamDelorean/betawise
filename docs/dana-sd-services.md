# OS3K Dana SD services — trap #8 extension

## Status

**DEFINED — OS3K Dana extension, interface version 3** (1 = SD read, 2 adds SD writing, 3 adds the display services). This is not a
reconstructed System 3 interface: it was designed for OS3K Dana (System 3
adapted to the AlphaSmart Dana), so the reconstruction confidence levels used
elsewhere in `docs/` do not apply. The contract below is the specification;
the OS3K Dana hardware layer implements it.

Public declarations: `os3k/dana.h`. Library code: `os3k/dana.c`.
Regression probes: `tests/applets/DanaSdProbe/` (SD), `tests/applets/DanaTerminalProbe/` (display, terminal).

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
| `-4` | interface version (`3`) |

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
| 5 | `_Dana_SdMakeDir` | `int32_t DanaSdMakeDir(const char *name)` (v2) |
| 6 | `_Dana_SdDelete` | `int32_t DanaSdDelete(const char *folder, const char *name)` (v2) |
| 7 | `_Dana_SdCreate` | `int32_t DanaSdCreate(const char *folder, const char *name)` (v2) |
| 8 | `_Dana_SdWrite` | `int32_t DanaSdWrite(int32_t handle, const void *buffer, uint32_t len)` (v2) |
| 9 | `_Dana_SdClose` | `int32_t DanaSdClose(int32_t handle)` (v2) |
| 10 | `_Dana_LcdSize` | `int32_t DanaLcdGetSize(uint16_t *width, uint16_t *height)` (v3) |
| 11 | `_Dana_LcdScroll` | `int32_t DanaLcdScroll(int16_t rows)` (v3) |
| 12 | `_Dana_LcdInvert` | `int32_t DanaLcdInvert(bool on)` (v3) |

Numbers `0x40` and up are reserved for OS3K Dana system tools and are not
part of the public SDK. Any other unknown number returns `-1`. Version 2
wrappers check that the layer reports version 2 or later before trapping.

## Errors

| Value | Name | Meaning |
| ---: | --- | --- |
| `-1` | `DANA_E_NOT_DANA` | not OS3K Dana, or unknown service |
| `-2` | `DANA_E_NOT_MOUNTED` | `DanaSdMount()` has not succeeded |
| `-3` | `DANA_E_NOT_FOUND` | folder not found |
| `-4` | `DANA_E_ARG` | invalid argument (NULL pointer, `max == 0`) |
| `-5` | `DANA_E_SD` | no card, no FAT16/FAT32 file system, or I/O error |
| `-7` | `DANA_E_FULL` | card full, or no free 8.3 alias for the name |
| `-8` | `DANA_E_BUSY` | another file is already open for writing |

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
file).

**`DanaSdMakeDir`** (v2) creates a folder in the root, or does nothing if it
exists.

**`DanaSdDelete`** (v2) deletes a file of a root folder: its long-name
entries, its 8.3 entry and its cluster chain. Folders are never deleted.

**`DanaSdCreate` / `DanaSdWrite` / `DanaSdClose`** (v2) write one file at a
time, in pieces of any size. An existing file with the same name is replaced
when `DanaSdCreate` is called. Names longer than 8.3, or with lowercase
letters, are stored as a long name plus an alias `BASIS~N.EXT`. Clusters are
linked as they fill; the directory entry is written by `DanaSdClose`, so an
interrupted write never leaves a half-written entry. A failed write, or
`DanaSdUnmount` before closing, frees what was allocated.

### Display (v3)

The Dana panel is driven by the MC68VZ328 LCD controller from a frame buffer.
It has none of the NEO's two ST7565 controllers, so the registers in `os3k.h`
(`LCD_CMD_REG_LEFT/RIGHT`, `LCD_DATA_REG_LEFT/RIGHT`) must not be written
there. System 3's drawing calls work on the whole logical screen.

**`DanaLcdGetSize`** returns the logical screen size: 560×160 on OS3K Dana.
The raw entry returns `width << 16 | height`.

**`DanaLcdScroll`** moves the screen contents up (`rows` > 0) or down
(`rows` < 0) by that many pixel rows and clears the rows left free. It takes
the place of the NEO start-line roll; returns `-4` for `0` or a full screen.

**`DanaLcdInvert`** shows the screen inverted or normal without touching the
frame buffer (LCD controller pixel polarity).

The library's extended-font terminal (`putchar`/`puts` on `stdout`, see
`os3k.c`) uses these services on OS3K Dana: it takes the size from
`DanaLcdGetSize` (93×10 cells with the 6×16 system font), scrolls with
`DanaLcdScroll` instead of the start-line roll, and the bell (`\a`) flashes
the screen with `DanaLcdInvert`. Below interface 3 it leaves text output to
System 3.

## Validation status

| Case | Environment | Status |
| --- | --- | --- |
| Library and probe build | `make -C os3k clean all`, `DanaSdProbe` | see commit |
| Mount, list, read on OS3K Dana | DANA-emu | pending |
| Write/replace/delete (FAT12/16/32) | host build of the OS3K Dana FAT code + `fsck.fat`/mtools | pass (layer side) |
| Write services on OS3K Dana | DANA-emu | pending |
| Guard on NEO (`Not OS3K Dana`, no trap) | NEO emulator | pending |
| Physical Dana | — | not run (no hardware yet) |

## Not covered yet

Second SD slot, subfolders below the root, touch screen, Wi-Fi (Dana Wireless). Each will
get its own service numbers and documentation when it is designed.
