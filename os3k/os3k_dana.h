#ifndef _OS3K_DANA_H_
#define _OS3K_DANA_H_

/** @file os3k_dana.h
 * @brief AlphaSmart Dana hardware services under OS3K Dana.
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
 * Interface versions: 1 = SD read, 2 adds SD write, 3 adds display, 4 adds
 * the touch screen, the Dana settings stored in flash and the clock, 5 adds the
 * backlight and folder paths, 6 adds the standard screens.
 *
 * Bold and inverse text are not Dana services: see os3k_styled_text.h. Ready
 * made menus and messages are in os3k_dana_screen.h.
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
/** @brief No card, or I/O error. */
#define DANA_E_SD           (-5)
/** @brief Card full, or no free 8.3 alias for the name. */
#define DANA_E_FULL         (-7)
/** @brief Another file is already open for writing. */
#define DANA_E_BUSY         (-8)
/** @brief The pen is turned off in the Dana settings, or the Dana has no digitizer (version 4). */
#define DANA_E_NO_PEN       (-9)
/** @brief DanaSdMount(): the card answers but has no FAT or exFAT volume.
 *
 * Shares its value with #DANA_E_NO_PEN, which only the pen calls return. Layers
 * without exFAT support return #DANA_E_SD instead.
 */
#define DANA_E_FORMAT       (-9)
/** @brief DanaClockGet(): the clock was not set since the last cold start (version 4). */
#define DANA_E_NO_TIME      (-1)

/** @brief DanaSettings_t::flags: the pen is off (no digitizer, or the user turned it off). */
#define DANA_SET_PEN_OFF    0x0001

/** @brief FAT directory attribute in DanaFileInfo_t::attr. */
#define DANA_ATTR_DIR       0x10

/** @brief Requests for DanaBacklight(). */
typedef enum _DanaBacklight_e {
    DANA_BACKLIGHT_OFF = 0, /**< Turn it off. */
    DANA_BACKLIGHT_ON = 1, /**< Turn it on. */
    DANA_BACKLIGHT_TOGGLE = 2, /**< Change it. */
    DANA_BACKLIGHT_QUERY = 3 /**< Only report it. */
} DanaBacklight_e;

/** @brief Requests for DanaScreenSet(). */
typedef enum _DanaScreenMode_e {
    DANA_SCREEN_PLAIN = 0, /**< Show the drawn pixels as they are, as every applet screen starts. */
    DANA_SCREEN_STANDARD = 1, /**< Lay this screen out in the OS3K Dana standard. */
    DANA_SCREEN_SHOW = 2, /**< Lay it out now instead of at the next wait for a key. */
    DANA_SCREEN_OWN_PEN = 3 /**< The same, and leave the pen to the applet on this screen. */
} DanaScreenMode_e;

/** @brief One directory entry (76 bytes). */
typedef struct _DanaFileInfo_t {
    char name[64]; /**< Long name (ASCII; others become '_') or "NAME.EXT", NUL-terminated. */
    uint32_t size; /**< File size in bytes. */
    uint32_t cluster; /**< Opaque: identifies the file for DanaSdRead(). */
    uint8_t attr; /**< FAT attributes (#DANA_ATTR_DIR for folders). */
    uint8_t reserved[3];
} DanaFileInfo_t;

/** @brief One pen sample (6 bytes, version 4). */
typedef struct _DanaTouch_t {
    int16_t x; /**< Pixels 0..559 (DanaTouchRead) or raw digitizer units (DanaTouchReadRaw). */
    int16_t y; /**< Pixels 0..159, or raw digitizer units. */
    uint8_t down; /**< 1 while the pen touches the screen. */
    uint8_t calibrated; /**< 1 if a stored calibration is used; 0 = provisional mapping. */
} DanaTouch_t;

/** @brief Dana settings stored in flash (20 bytes, version 4).
 *
 * The calibration maps a raw sample to pixels with two reference points per
 * axis, in either direction:
 * x = scr[0] + (raw_x - raw[0]) * (scr[2] - scr[0]) / (raw[2] - raw[0]),
 * and the same for y with indexes 1 and 3.
 */
typedef struct _DanaSettings_t {
    uint16_t flags; /**< DANA_SET_* bits. */
    uint8_t calibrated; /**< 1 if raw[] and scr[] hold a calibration. */
    uint8_t reserved; /**< Write zero. */
    int16_t raw[4]; /**< Raw samples of two points: X0, Y0, X1, Y1. */
    int16_t scr[4]; /**< Their pixels: X0, Y0, X1, Y1. */
} DanaSettings_t;

/** @brief Date and time (8 bytes, version 4). Years 2000 to 2099. */
typedef struct _DanaDateTime_t {
    uint16_t year; /**< 2000..2099. */
    uint8_t month; /**< 1..12. */
    uint8_t day; /**< 1..31. */
    uint8_t hour; /**< 0..23. */
    uint8_t minute; /**< 0..59. */
    uint8_t second; /**< 0..59. */
    uint8_t weekday; /**< 0 = Sunday; set by DanaClockGet(), ignored by DanaClockSet(). */
} DanaDateTime_t;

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
int32_t _Dana_TouchRead(DanaTouch_t* touch);
int32_t _Dana_ClockGet(DanaDateTime_t* time);
int32_t _Dana_ClockSet(const DanaDateTime_t* time);
int32_t _Dana_TouchReadRaw(DanaTouch_t* touch);
int32_t _Dana_SettingsGet(DanaSettings_t* settings);
int32_t _Dana_SettingsSet(const DanaSettings_t* settings);
int32_t _Dana_Backlight(uint32_t request);
int32_t _Dana_Screen(uint32_t mode);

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

/** @brief Power and mount the card in the SD slot (FAT12, FAT16, FAT32 or exFAT).
 *
 * The card stays powered until DanaSdUnmount(); unmount as soon as possible.
 * @return 0 or a negative error.
 */
int32_t DanaSdMount(void);

/** @brief Power the card off. @return 0 or a negative error. */
int32_t DanaSdUnmount(void);

/** @brief List a folder of the card.
 *
 * "" or "/" is the root. Otherwise a path from the root such as "a/b", with
 * case-insensitive long or 8.3 names; before version 5, one root folder only.
 * The same holds for the folder argument of the other calls.
 * @return Number of entries filled (up to @p max), or a negative error.
 */
int32_t DanaSdList(const char* folder, DanaFileInfo_t* entries, uint16_t max);

/** @brief Read from a file listed by DanaSdList().
 * @return Bytes read (0 at end of file), or a negative error.
 */
int32_t DanaSdRead(const DanaFileInfo_t* file, uint32_t offset, void* buffer, uint32_t len);

/** @brief Create a folder; does nothing if it exists (version 2).
 *
 * The folder that contains it must exist.
 * @return 0 or a negative error.
 */
int32_t DanaSdMakeDir(const char* name);

/** @brief Delete a file (never a folder) from a folder; "" is the root (version 2). */
int32_t DanaSdDelete(const char* folder, const char* name);

/** @brief Start writing a file in a folder (version 2).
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

/** @brief Read the pen in pixels (version 4).
 *
 * OS3K Dana sends no pen messages: poll this between key checks. Applets on
 * the Dana must stay usable with the keyboard alone (pen off, no digitizer).
 * @return 1 with the pen down, 0 with the pen up, #DANA_E_NO_PEN if the pen
 *         is off, or another negative error.
 */
int32_t DanaTouchRead(DanaTouch_t* touch);

/** @brief Read the digitizer without calibration (version 4).
 *
 * Works even with the pen turned off; meant for calibration tools.
 * @return 1 with the pen down, 0 with the pen up, or a negative error.
 */
int32_t DanaTouchReadRaw(DanaTouch_t* touch);

/** @brief Get the Dana settings in use (version 4). Defaults: pen on, not calibrated. */
int32_t DanaSettingsGet(DanaSettings_t* settings);

/** @brief Store the Dana settings (version 4).
 *
 * The installed OS3K Dana keeps them in flash, safe from power loss; under
 * DanaRun they last until the next reset.
 * @return 0 when stored in flash, 1 when kept only in RAM, or a negative error
 *         (#DANA_E_ARG for a calibration with equal reference samples).
 */
int32_t DanaSettingsSet(const DanaSettings_t* settings);

/** @brief Get the date and time (version 4).
 * @return 0, or #DANA_E_NO_TIME if it was not set since the last cold start.
 */
int32_t DanaClockGet(DanaDateTime_t* time);

/** @brief Set the date and time (version 4).
 *
 * Does not change the System 3 uptime counter (the VZ RTC), so timers and
 * automatic power off keep working. Survives sleep and a warm restart.
 * @return 0, or #DANA_E_ARG for an invalid date or time.
 */
int32_t DanaClockSet(const DanaDateTime_t* time);

/** @brief Control the screen backlight (version 5).
 * @return Resulting state, 1 = on and 0 = off, or a negative error.
 */
int32_t DanaBacklight(DanaBacklight_e request);

/** @brief Choose how OS3K Dana shows the current screen (version 6).
 *
 * After #DANA_SCREEN_STANDARD, called right after ClearScreen(), the applet
 * keeps drawing plain rows of text and OS3K Dana shows them in its screen
 * standard, with pen support, whenever the applet waits for a key. The next
 * ClearScreen() returns to a plain screen. The logical screen, the text grid and
 * the results of capture operations do not change. os3k_dana_screen.h builds
 * complete screens on this.
 * @return 0, or a negative error (#DANA_E_NOT_DANA also when the screen is not a
 * standard one for #DANA_SCREEN_SHOW and #DANA_SCREEN_OWN_PEN).
 */
int32_t DanaScreenSet(DanaScreenMode_e mode);

#endif
