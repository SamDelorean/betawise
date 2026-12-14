#ifndef _OS3K_DANA_H_
#define _OS3K_DANA_H_

/** @file os3k_dana.h
 * @brief AlphaSmart Dana hardware services (SD card, display) under OS3K Dana.
 *
 * OS3K Dana is System 3 adapted to the AlphaSmart Dana, which has hardware
 * that the AS3000, Neo and Neo2 do not: SD slots, a 560x160 panel driven by
 * the MC68VZ328 LCD controller, a touch screen and, on the Wireless model,
 * Wi-Fi. These services are not part of any System 3 syscall table. OS3K
 * Dana provides them through `trap #8`, so the A-line tables stay untouched.
 *
 * Each service has a raw entry (`_Dana_*`, the bare trap) and a public
 * wrapper. The wrappers first check the OS3K Dana signature stored next to
 * the trap #8 handler; on any other machine they call nothing and return
 * #DANA_E_NOT_DANA. Applets should use only the wrappers.
 *
 * Interface versions: 1 = SD read, 2 adds SD write, 3 adds display.
 */
#include <stdbool.h>
#include <stdint.h>

/** @brief Not OS3K Dana, interface too old for the service, or unknown service. */
#define DANA_E_NOT_DANA     (-1)
/** @brief DanaSdMount() has not succeeded. */
#define DANA_E_NOT_MOUNTED  (-2)
/** @brief Folder not found. */
#define DANA_E_NOT_FOUND    (-3)
/** @brief Invalid argument. */
#define DANA_E_ARG          (-4)
/** @brief No card, no FAT file system, or I/O error. */
#define DANA_E_SD           (-5)
/** @brief Card full, or no free 8.3 alias for the name. */
#define DANA_E_FULL         (-7)
/** @brief Another file is already open for writing. */
#define DANA_E_BUSY         (-8)

/** @brief FAT directory attribute in DanaFileInfo_t::attr. */
#define DANA_ATTR_DIR       0x10

/** @brief One directory entry (76 bytes). */
typedef struct _DanaFileInfo_t {
    char name[64]; /**< Long name (ASCII; others become '_') or "NAME.EXT", NUL-terminated. */
    uint32_t size; /**< File size in bytes. */
    uint32_t cluster; /**< Opaque: identifies the file for DanaSdRead(). */
    uint8_t attr; /**< FAT attributes (#DANA_ATTR_DIR for folders). */
    uint8_t reserved[3];
} DanaFileInfo_t;

/* Raw services: the bare trap. Undefined behavior when DanaIsPresent() is false. */
int32_t _Dana_ApiVersion(void);
int32_t _Dana_SdMount(void);
int32_t _Dana_SdUnmount(void);
int32_t _Dana_SdList(const char* folder, DanaFileInfo_t* entries, uint32_t max);
int32_t _Dana_SdRead(const DanaFileInfo_t* file, uint32_t offset, void* buffer, uint32_t len);
int32_t _Dana_SdMakeDir(const char* name);
int32_t _Dana_SdDelete(const char* folder, const char* name);
int32_t _Dana_SdCreate(const char* folder, const char* name);
int32_t _Dana_SdWrite(int32_t handle, const void* buffer, uint32_t len);
int32_t _Dana_SdClose(int32_t handle);
int32_t _Dana_LcdSize(void);
int32_t _Dana_LcdScroll(int32_t rows);
int32_t _Dana_LcdInvert(uint32_t on);

/** @brief Report whether this is OS3K Dana.
 *
 * Reads the trap #8 vector and the signature before its handler; calls nothing.
 * @return True only on OS3K Dana.
 */
bool DanaIsPresent(void);

/** @brief Get the interface version.
 * @return Version (>= 1), or #DANA_E_NOT_DANA.
 */
int32_t DanaApiVersion(void);

/** @brief Power and mount the card in the SD slot (FAT16/FAT32).
 *
 * The card stays powered until DanaSdUnmount(); unmount as soon as possible.
 * @return 0 or a negative error.
 */
int32_t DanaSdMount(void);

/** @brief Power the card off. @return 0 or a negative error. */
int32_t DanaSdUnmount(void);

/** @brief List the card root or one root folder.
 *
 * "" or "/" is the root; otherwise one level, case-insensitive, long or 8.3 name.
 * @return Number of entries filled (up to @p max), or a negative error.
 */
int32_t DanaSdList(const char* folder, DanaFileInfo_t* entries, uint16_t max);

/** @brief Read from a file listed by DanaSdList().
 * @return Bytes read (0 at end of file), or a negative error.
 */
int32_t DanaSdRead(const DanaFileInfo_t* file, uint32_t offset, void* buffer, uint32_t len);

/** @brief Create a root folder; does nothing if it exists (version 2).
 * @return 0 or a negative error.
 */
int32_t DanaSdMakeDir(const char* name);

/** @brief Delete a file (never a folder) from a root folder; "" is the root (version 2). */
int32_t DanaSdDelete(const char* folder, const char* name);

/** @brief Start writing a file in a root folder (version 2).
 *
 * One file at a time; an existing file with the name is replaced. Long names
 * are kept with an 8.3 alias. The file appears only after DanaSdClose();
 * DanaSdUnmount() before closing discards it.
 * @return Handle (> 0) or a negative error.
 */
int32_t DanaSdCreate(const char* folder, const char* name);

/** @brief Append to the file being written (version 2).
 * @return @p len, or a negative error (the file is then discarded).
 */
int32_t DanaSdWrite(int32_t handle, const void* buffer, uint32_t len);

/** @brief Finish the file and write its directory entry (version 2). */
int32_t DanaSdClose(int32_t handle);

/** @brief Get the logical screen size in pixels (version 3).
 *
 * 560x160 on OS3K Dana. System 3 drawing calls work on the whole logical
 * screen. The Dana has no ST7565 controllers: never write the Neo LCD
 * registers of os3k_display.h there.
 * @return 0 or a negative error.
 */
int32_t DanaLcdGetSize(uint16_t* width, uint16_t* height);

/** @brief Move the screen contents by whole pixel rows (version 3).
 *
 * Positive @p rows move the contents up, negative down; the rows left free
 * are cleared. This replaces the Neo start-line roll.
 * @return 0, or #DANA_E_ARG for 0 or a full screen.
 */
int32_t DanaLcdScroll(int16_t rows);

/** @brief Show the screen inverted or normal without changing it (version 3). */
int32_t DanaLcdInvert(bool on);

#endif
