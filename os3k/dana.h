#ifndef _OS3K_DANA_H_
#define _OS3K_DANA_H_

#include <stdbool.h>
#include <stdint.h>

/*
 * OS3K Dana hardware services (SD card, display) for SmartApplets.
 *
 * This is NOT a reconstructed System 3 interface. The AlphaSmart Dana has
 * hardware that the AlphaSmart 3000 / NEO / NEO2 do not (SD slots, touch
 * screen, Wi-Fi on the Wireless model). OS3K Dana (System 3 adapted to the
 * Dana) exposes it through `trap #8`, outside the System 3 A-line table, so
 * the reconstructed A-line ABI is left untouched.
 *
 * Like the System 3 calls, each service has a raw entry (`_Dana_*`, the bare
 * trap) and a public wrapper. The public wrappers first verify the OS3K Dana
 * signature next to the trap #8 handler; on any other machine nothing is
 * called and they return DANA_E_NOT_DANA. Applets should only use the public
 * wrappers.
 *
 * Status: DEFINED (OS3K Dana extension, interface version 3:
 * version 1 = SD read services, version 2 adds the SD write services,
 * version 3 adds the display services).
 * See docs/dana-sd-services.md.
 */

/* Errors (negative return values). */
#define DANA_E_NOT_DANA     (-1)    /* not OS3K Dana, or unknown service */
#define DANA_E_NOT_MOUNTED  (-2)    /* DanaSdMount() has not succeeded */
#define DANA_E_NOT_FOUND    (-3)    /* folder not found */
#define DANA_E_ARG          (-4)    /* invalid argument */
#define DANA_E_SD           (-5)    /* no card, no FAT file system, or I/O error */
#define DANA_E_FULL         (-7)    /* card full, or no free 8.3 alias for the name */
#define DANA_E_BUSY         (-8)    /* another file is already open for writing */

#define DANA_ATTR_DIR       0x10    /* FAT directory attribute */

/* One directory entry (76 bytes). `name` is the long file name when the card
 * has one (ASCII; other characters become '_'), otherwise "NAME.EXT". */
typedef struct _DanaFileInfo_t {
    char name[64];
    uint32_t size;
    uint32_t cluster;               /* opaque: identifies the file for DanaSdRead */
    uint8_t attr;                   /* FAT attributes (DANA_ATTR_DIR for folders) */
    uint8_t reserved[3];
} DanaFileInfo_t;

/* Raw services: the bare trap. Undefined behavior when DanaIsPresent() is
 * false. */
int32_t _Dana_ApiVersion(void);
int32_t _Dana_SdMount(void);
int32_t _Dana_SdUnmount(void);
int32_t _Dana_SdList(const char *folder, DanaFileInfo_t *entries, uint32_t max);
int32_t _Dana_SdRead(const DanaFileInfo_t *file, uint32_t offset, void *buffer, uint32_t len);
int32_t _Dana_SdMakeDir(const char *name);
int32_t _Dana_SdDelete(const char *folder, const char *name);
int32_t _Dana_SdCreate(const char *folder, const char *name);
int32_t _Dana_SdWrite(int32_t handle, const void *buffer, uint32_t len);
int32_t _Dana_SdClose(int32_t handle);
int32_t _Dana_LcdSize(void);
int32_t _Dana_LcdScroll(int32_t rows);
int32_t _Dana_LcdInvert(uint32_t on);

/* true only on OS3K Dana. Reads the trap #8 vector; calls nothing. */
bool DanaIsPresent(void);

/* Interface version (>= 1), or DANA_E_NOT_DANA. */
int32_t DanaApiVersion(void);

/* Powers and mounts the card in the SD slot (FAT16/FAT32). The card stays
 * powered until DanaSdUnmount(): unmount as soon as possible to save battery.
 * Returns 0 or a negative error. */
int32_t DanaSdMount(void);
int32_t DanaSdUnmount(void);

/* Lists a folder of the card root: "" or "/" is the root itself; otherwise one
 * level, case-insensitive, long or 8.3 name. Fills up to `max` entries and
 * returns how many it filled, or a negative error. */
int32_t DanaSdList(const char *folder, DanaFileInfo_t *entries, uint16_t max);

/* Reads up to `len` bytes from `offset` of a file listed by DanaSdList.
 * Returns the bytes read (0 at end of file) or a negative error. */
int32_t DanaSdRead(const DanaFileInfo_t *file, uint32_t offset, void *buffer, uint32_t len);

/* ---- Interface version 2: writing ---- */

/* Creates a folder in the card root; does nothing if it already exists.
 * Returns 0 or a negative error. */
int32_t DanaSdMakeDir(const char *name);

/* Deletes a file (never a folder) from a root folder ("" = root). */
int32_t DanaSdDelete(const char *folder, const char *name);

/* Starts writing a file in a root folder. One file at a time. An existing
 * file with that name is replaced. Long names are kept (with an 8.3 alias).
 * Returns a handle (> 0) or a negative error. The file appears on the card
 * only after DanaSdClose(); DanaSdUnmount() before closing discards it. */
int32_t DanaSdCreate(const char *folder, const char *name);

/* Appends `len` bytes. Returns `len` or a negative error (the file is then
 * discarded). */
int32_t DanaSdWrite(int32_t handle, const void *buffer, uint32_t len);

/* Finishes the file and writes its directory entry. */
int32_t DanaSdClose(int32_t handle);

/* ---- Interface version 3: display ----
 *
 * The Dana panel is driven by the VZ LCD controller from a frame buffer; it
 * has no NEO ST7565 controllers (LCD_CMD_REG_LEFT/RIGHT), so applets must not
 * write those registers there. System 3 drawing calls (DrawBitmap, RasterOp,
 * ...) work on the whole logical screen these services describe. */

/* Logical screen size in pixels (560x160 on OS3K Dana). Returns 0 or a
 * negative error. */
int32_t DanaLcdGetSize(uint16_t *width, uint16_t *height);

/* Moves the screen contents up (`rows` > 0) or down (`rows` < 0) by that many
 * pixel rows; the rows left free are cleared. This replaces the NEO start-line
 * roll. Returns 0 or a negative error. */
int32_t DanaLcdScroll(int16_t rows);

/* Shows the screen inverted (true) or normal (false). The frame buffer is not
 * changed. Used for the visual bell. */
int32_t DanaLcdInvert(bool on);

#endif
