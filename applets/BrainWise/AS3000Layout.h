#ifndef BRAINWISE_AS3000_LAYOUT_H
#define BRAINWISE_AS3000_LAYOUT_H
#include <stdbool.h>
#include <stdint.h>
#define BW_AS_ROWS 4
#define BW_AS_COLUMNS 40
#define BW_AS_SIDEBAR 10
#define BW_AS_ORIGIN 11U
#define BW_AS_FIELD 29U
void bw_as_text(char rows[4][40], unsigned row, unsigned column, const char* text);
void bw_as_math_text(char rows[4][40], unsigned row, unsigned column, const char* expression);
void bw_as_math_actor(char rows[4][40], unsigned row, unsigned column, const char* expression,
                      unsigned active, unsigned explosion_ms, bool beam);
void bw_as_number(char rows[4][40], unsigned row, unsigned column, uint32_t value);
void bw_as_sidebar(char rows[4][40], unsigned lives, uint32_t score, unsigned wave,
                   const char* label, const char* value);
void bw_as_actor(char rows[4][40], unsigned row, unsigned column, const char* text, unsigned active,
                 unsigned explosion_ms, bool beam);
void bw_as_overlay(char rows[4][40], bool game_over);
#endif
