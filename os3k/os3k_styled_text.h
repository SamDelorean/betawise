#ifndef OS3K_STYLED_TEXT_H
#define OS3K_STYLED_TEXT_H

/** @file os3k_styled_text.h
 * @brief Bold and inverse text drawn from the ordinary system bitmap fonts.
 *
 * System 3 has no bold face, and its own selection highlight works on the
 * 40-column text shadow. These calls draw directly at pixel coordinates with
 * DrawBitmap(), on any display that has bitmap fonts. They keep no state,
 * allocate nothing, and leave the text cursor and the text shadow unchanged.
 */
#include <stdint.h>
#include "os3k_display.h"

/** @brief Style bits for DrawStyledText(); combine with bitwise OR. */
typedef enum _TextStyle_e {
    TEXT_STYLE_PLAIN = 0, /**< The font as it is. */
    TEXT_STYLE_BOLD = 1, /**< Thicken each stroke by one pixel; each cell is one pixel wider. */
    TEXT_STYLE_INVERSE = 2 /**< White on black, as for selected text. */
} TextStyle_e;

/** @brief Measure a string in pixels.
 * @param font Font to use, or NULL for the system font.
 * @param text NUL-terminated text, or NULL.
 * @param style Combination of TextStyle_e bits.
 * @return Width in pixels; zero when no bitmap font is available.
 */
uint16_t StyledTextWidth(const FontHeader_t* font, const char* text, uint8_t style);

/** @brief Draw a string at a pixel position, replacing what is under its cells.
 *
 * Only complete characters are drawn: drawing stops before the first one that
 * would pass @p limit. The caller keeps the font height within the display and
 * @p limit within its width. An AS3000 has no bitmap fonts, so nothing is
 * drawn there.
 * @param font Font to use, or NULL for the system font. Glyphs may be up to 32
 * pixels wide; drawing stops at a wider one.
 * @param x Left pixel coordinate.
 * @param y Top pixel coordinate.
 * @param limit Exclusive right pixel boundary.
 * @param text NUL-terminated text, or NULL.
 * @param style Combination of TextStyle_e bits.
 * @return X coordinate just past the last character drawn; @p x if none was.
 */
uint16_t DrawStyledText(const FontHeader_t* font, uint16_t x, uint16_t y,
                        uint16_t limit, const char* text, uint8_t style);

#endif
