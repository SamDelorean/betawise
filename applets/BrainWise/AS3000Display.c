#include "os3k.h"
#include "AS3000Display.h"
#include "AS3000Layout.h"
#include "PracticeMenu.h"
#include <string.h>

/* Activity data uses the first 576 bytes. Working and cached rows follow it. */
static uint8_t* foreground_storage;
_Static_assert(BW_HUNT_CELLS * sizeof(BWHuntCell) <= 576,
               "activity data must not overlap text rows");
void bw_as_bind(uint8_t* storage) {
    foreground_storage = storage;
    if(storage) memset(storage + 736, 0xff, 160);
}

char (*bw_as_buffer(void))[40] {
    return (char(*)[40])(foreground_storage + 576);
}

static void write_row_text(char* row, unsigned column, const char* text) {
    while(*text && column < BW_AS_COLUMNS)
        row[column++] = *text++;
}

void bw_as_draw(const BWGame* game, const BWHunt* hunt) {
    char(*rows)[40] = bw_as_buffer();
    char value[12];
    memset(rows, ' ', 160);
    if(game->mode == BW_MENU) {
        write_row_text(rows[1], 0, game->menu_row == BW_MENU_GAME ? ">Game: " : " Game: ");
        write_row_text(rows[1], 7, bw_activity_name(game->activity));
        write_row_text(rows[2], 0,
                       game->activity >= BW_ACTIVITY_WORD_DEFENSE
                           ? (game->menu_row == BW_MENU_TOPIC ? ">Words: " : " Words: ")
                           : (game->menu_row == BW_MENU_TOPIC ? ">Practice: " : " Practice: "));
        write_row_text(rows[2], 11, bw_practice_name(game));
        write_row_text(rows[3], 0, game->menu_row == BW_MENU_LEVEL ? ">Level: " : " Level: ");
        write_row_text(rows[3], 8,
                       game->difficulty == 0   ? "Starter"
                       : game->difficulty == 1 ? "Standard"
                                               : "Challenge");
        memset(rows[0], ' ', BW_AS_COLUMNS);
        write_row_text(rows[0], 14, " BrainWise ");
    } else if(game->boss == 4) {
        bw_as_text(rows, 0, 0, game->mode == BW_PAUSE ? "Paused" : "Wave complete");
        bw_as_text(rows, 1, 0, "Next wave ");
        bw_as_number(rows, 1, 10, game->round);
        bw_as_text(rows, 2, 0, "Group: ");
        bw_as_text(rows, 2, 7, bw_topics[game->topic]);
        bw_as_text(rows, 3, 0, game->mode == BW_PAUSE ? "Space: resume" : "Next wave starting...");
    } else {
        bw_uint(value, hunt && game->activity == BW_ACTIVITY_HUNT ? hunt->target : 0);
        bw_as_sidebar(rows, game->lives, game->score,
                      game->activity == BW_ACTIVITY_HUNT ? hunt->round : game->round,
                      game->activity == BW_ACTIVITY_HUNT ? "Find:" : "Answer:",
                      game->activity == BW_ACTIVITY_HUNT ? value
                      : game->lock                       ? "WAIT"
                      : game->input[0]                   ? game->input
                                                         : "_");
        if(game->activity == BW_ACTIVITY_HUNT) {
            for(unsigned index = 0; index < BW_HUNT_CELLS; ++index) {
                unsigned row = index / BW_HUNT_COLS,
                         column = BW_AS_ORIGIN + index % BW_HUNT_COLS * 10;
                rows[row][column] = index == hunt->cursor ? '[' : ' ';
                unsigned cell_width = BW_AS_COLUMNS - column < 10 ? BW_AS_COLUMNS - column : 10;
                rows[row][column + cell_width - 1] = index == hunt->cursor ? ']' : ' ';
                if(!(hunt->eaten & (1UL << index)))
                    bw_as_math_text(rows, row, column + 1, hunt->cells[index].expression);
                if(hunt->chomp_ms && hunt->chomp_cell == index && (hunt->eaten & (1UL << index)))
                    rows[row][column + 4] = ((240 - hunt->chomp_ms) / 60) & 1 ? 'C' : 'o';
            }
        } else if(game->boss) {
            bw_as_text(rows, 0, BW_AS_ORIGIN + 1,
                       game->boss == 1   ? "SHIELDS"
                       : game->boss == 2 ? "BONUS"
                                         : "REWARD");
            bw_as_text(rows, 0, 32, "[o_o]");
            if(game->boss == 3)
                bw_as_number(rows, 3, BW_AS_ORIGIN + 2, bw_boss_bonus(game));
            else {
                bw_as_number(rows, 3, BW_AS_ORIGIN + 2, (game->boss_ms + 999) / 1000);
                bw_as_text(rows, 3, BW_AS_ORIGIN + 5, "seconds");
                if(game->boss == 2) bw_as_text(rows, 3, 28, "Enter: skip");
            }
            for(unsigned lane = 0; lane < game->lanes; ++lane) {
                const BWEnemy* enemy = &game->enemies[lane];
                unsigned row = lane + 1, column = BW_AS_ORIGIN + 3;
                rows[row][BW_AS_ORIGIN] = '>';
                bw_as_math_actor(rows, row, column, enemy->expression, enemy->active,
                                 enemy->explosion_ms, game->beam_ms && game->beam_lane == lane);
            }
        } else {
            for(unsigned lane = 0; lane < game->lanes; ++lane) {
                const BWEnemy* enemy = &game->enemies[lane];
                unsigned column = BW_AS_ORIGIN + 2 +
                                  (enemy->x > 60 ? enemy->x - 60 : 0) * (BW_AS_FIELD - 3) /
                                      (BW_DEFENDER_ENTRY_X - 60);
                rows[lane][BW_AS_ORIGIN] = '>';
                bw_as_math_actor(rows, lane, column, enemy->expression, enemy->active,
                                 enemy->explosion_ms, game->beam_ms && game->beam_lane == lane);
            }
        }
        if(game->mode == BW_PAUSE || game->mode == BW_OVER)
            bw_as_overlay(rows, game->mode == BW_OVER);
    }
    bw_as_rows(rows);
    if(game->mode == BW_MENU) {
        const TextPosition_t first = {1, 1}, left_end = {1, 14};
        const TextPosition_t right_start = {1, 26}, last = {1, 40}, cursor = {4, 40};
        DrawTextSpan(TEXT_SPAN_HIGHLIGHT, &first, &left_end, &cursor);
        DrawTextSpan(TEXT_SPAN_HIGHLIGHT, &right_start, &last, &cursor);
        SetCursor(4, 40, CURSOR_MODE_HIDE);
    }
}

void bw_as_rows(char rows[4][40]) {
    char* previous_rows = foreground_storage ? (char*)foreground_storage + 736 : 0;
    for(unsigned row = 0; row < BW_AS_ROWS; ++row)
        if(!previous_rows || memcmp(previous_rows + 40 * row, rows[row], 40)) {
            ClearRowCols(row + 1, 1, 40);
            SetCursor(row + 1, 1, CURSOR_MODE_HIDE);
            for(unsigned column = 0; column < BW_AS_COLUMNS; ++column)
                PutChar(rows[row][column]);
            SetCursor(row + 1, BW_AS_COLUMNS, CURSOR_MODE_HIDE);
            if(previous_rows) memcpy(previous_rows + 40 * row, rows[row], 40);
        }
    SetCursorMode(CURSOR_MODE_HIDE);
}
