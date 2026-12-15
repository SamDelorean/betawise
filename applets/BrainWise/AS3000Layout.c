#include "AS3000Layout.h"
#include "Pixels.h"
#include <string.h>

static void bounded_text(char* row, unsigned column, unsigned end, const char* text) {
    while(*text && column < end)
        row[column++] = *text++;
}

void bw_as_text(char rows[4][40], unsigned row, unsigned column, const char* text) {
    if(row < BW_AS_ROWS) bounded_text(rows[row], column, BW_AS_COLUMNS, text);
}

void bw_as_math_text(char rows[4][40], unsigned row, unsigned column, const char* expression) {
    if(row >= BW_AS_ROWS) return;
    while(*expression && column < BW_AS_COLUMNS) {
        char character = *expression++;
        /* The AS3000 ROM maps input 0x9d to the LCD divide glyph (0xfd).
         * Its built-in x is the centered five-pixel multiplication cross. */
        rows[row][column++] = character == '*' ? 'x' : character == '/' ? (char)0x9d : character;
    }
}

void bw_as_number(char rows[4][40], unsigned row, unsigned column, uint32_t value) {
    char text[12];
    bw_uint(text, value);
    bw_as_text(rows, row, column, text);
}

void bw_as_sidebar(char rows[4][40], unsigned lives, uint32_t score, unsigned wave,
                   const char* label, const char* value) {
    char text[12];
    for(unsigned row = 0; row < BW_AS_ROWS; ++row)
        rows[row][BW_AS_SIDEBAR] = '|';
    bounded_text(rows[0], 0, BW_AS_SIDEBAR, "HP:");
    bw_uint(text, lives);
    bounded_text(rows[0], 3, BW_AS_SIDEBAR, text);
    bounded_text(rows[0], 5, BW_AS_SIDEBAR, "W");
    bw_uint(text, wave);
    bounded_text(rows[0], 6, BW_AS_SIDEBAR, text);
    bounded_text(rows[1], 0, BW_AS_SIDEBAR, "P:");
    bw_uint(text, score);
    bounded_text(rows[1], 2, BW_AS_SIDEBAR, text);
    bounded_text(rows[2], 0, BW_AS_SIDEBAR, label);
    bounded_text(rows[3], 0, BW_AS_SIDEBAR, value);
}

static void draw_actor(char rows[4][40], unsigned row, unsigned column, const char* text,
                       unsigned active, unsigned explosion_ms, bool beam, bool math_expression) {
    if(row >= BW_AS_ROWS || !active) return;
    if(active == 2 && explosion_ms <= 240) {
        unsigned phase = (320 - explosion_ms) / 80;
        unsigned visible = column < BW_AS_COLUMNS ? BW_AS_COLUMNS - column : 0;
        if(visible > strlen(text)) visible = strlen(text);
        if(visible)
            bw_as_text(rows, row, column + visible / 2, phase == 1 ? "*" : phase == 2 ? "+" : ".");
    } else if(math_expression)
        bw_as_math_text(rows, row, column, text);
    else
        bw_as_text(rows, row, column, text);
    if(beam)
        for(unsigned x = BW_AS_ORIGIN + 1; x < column && x < BW_AS_COLUMNS; ++x)
            rows[row][x] = '-';
}

void bw_as_actor(char rows[4][40], unsigned row, unsigned column, const char* text, unsigned active,
                 unsigned explosion_ms, bool beam) {
    draw_actor(rows, row, column, text, active, explosion_ms, beam, false);
}

void bw_as_math_actor(char rows[4][40], unsigned row, unsigned column, const char* expression,
                      unsigned active, unsigned explosion_ms, bool beam) {
    draw_actor(rows, row, column, expression, active, explosion_ms, beam, true);
}

void bw_as_overlay(char rows[4][40], bool game_over) {
    for(unsigned row = 0; row < BW_AS_ROWS; ++row)
        memset(rows[row] + BW_AS_ORIGIN, ' ', BW_AS_FIELD);
    bw_as_text(rows, 0, BW_AS_ORIGIN, game_over ? "Game over" : "Paused");
    bw_as_text(rows, 1, BW_AS_ORIGIN, game_over ? "Enter: retry" : "Space: resume");
    bw_as_text(rows, 2, BW_AS_ORIGIN, "Esc: practice menu");
}
