#include "os3k.h"

#define GLYPH_WIDTH_MAX 32

static const FontHeader_t* ResolveFont(const FontHeader_t* font) {
    FontHeader_t* system_font = NULL;
    if(!font && CallSysInt(0, SYS_INT_GET_SYSTEM_FONT_PTR, &system_font)) font = system_font;
    return font && font->bitmap_data ? font : NULL;
}

static unsigned GlyphWidth(const FontHeader_t* font, uint8_t c) {
    return font->width_table ? font->width_table[c] : font->max_width;
}

/* Bitmaps are columns of eight pixels, one band of columns after another.
 * Bold adds the pixel to the right of each stroke, except where that would
 * close a one-pixel gap, as inside "m" and "w". */
static void DrawGlyph(const uint8_t* bitmap, unsigned width, unsigned height,
                      uint16_t x, uint16_t y, uint8_t style) {
    uint8_t cell[GLYPH_WIDTH_MAX + 1];
    unsigned bold = style & TEXT_STYLE_BOLD ? 1 : 0;
    uint8_t invert = style & TEXT_STYLE_INVERSE ? 0xFF : 0;

    while(height) {
        unsigned rows = height < 8 ? height : 8;
        for(unsigned i = 0; i < width + bold; ++i) {
            uint8_t pixels = i < width ? bitmap[i] : 0;
            if(bold && i) pixels |= bitmap[i - 1] & ~(i + 1 < width ? bitmap[i + 1] : 0);
            cell[i] = pixels ^ invert;
        }
        DrawBitmap(x, y, width + bold, rows, cell);
        bitmap += width;
        y += rows;
        height -= rows;
    }
}

uint16_t StyledTextWidth(const FontHeader_t* font, const char* text, uint8_t style) {
    uint16_t width = 0;
    font = ResolveFont(font);
    if(!font || !text) return 0;
    while(*text) width += GlyphWidth(font, *text++) + (style & TEXT_STYLE_BOLD ? 1 : 0);
    return width;
}

uint16_t DrawStyledText(const FontHeader_t* font, uint16_t x, uint16_t y,
                        uint16_t limit, const char* text, uint8_t style) {
    font = ResolveFont(font);
    if(!font || !text) return x;
    while(*text) {
        uint8_t c = *text++;
        unsigned width = GlyphWidth(font, c);
        unsigned advance = width + (style & TEXT_STYLE_BOLD ? 1 : 0);
        unsigned offset = font->offset_table ? font->offset_table[c] : c * font->max_bytes;
        if(width > GLYPH_WIDTH_MAX || x + advance > limit) break;
        DrawGlyph(font->bitmap_data + offset, width, font->height, x, y, style);
        x += advance;
    }
    return x;
}
