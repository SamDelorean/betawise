#ifndef BRAINWISE_WORD_GAMES_H
#define BRAINWISE_WORD_GAMES_H
#include "MathDefense.h"
#define BW_WORD_LENGTH 10
#define BW_WORD_POOL 24
#define BW_WORD_CELLS 9
#define BW_WORD_LANES (BW_AS3000 ? 4 : 3)
#define BW_WORD_HUNT_COLS (BW_AS3000 ? 2 : 3)
#define BW_WORD_HUNT_ROWS (BW_AS3000 ? 4 : 3)
#define BW_WORD_HUNT_CELLS (BW_WORD_HUNT_COLS * BW_WORD_HUNT_ROWS)
#define BW_WORD_COLUMNS (BW_AS3000 ? 27 : 34)
#define BW_WORD_ORIGIN 60
#define BW_WORD_PRACTICES 7
typedef struct {
    uint8_t word, column, active;
} BWWordEnemy;
typedef struct {
    char pool[BW_WORD_POOL][BW_WORD_LENGTH + 1], input[BW_WORD_LENGTH + 1];
    BWWordEnemy enemies[BW_WORD_LANES];
    uint8_t count, related, source, length, error, cursor, round;
    uint8_t cells[BW_WORD_CELLS];
    uint16_t matches, eaten;
    uint32_t revision;
    uint16_t explosion_ms[BW_WORD_LANES];
    uint32_t used_words; /* Spawn history for this wave; impacts also spend words. */
    uint16_t group_index;
    char group_name[41];
    uint8_t boss_words_total, boss_words_left;
} BWWordGame;
void bw_words_start(BWWordGame* words, BWGame* game);
void bw_words_tick(BWWordGame* words, BWGame* game, uint32_t milliseconds);
void bw_words_char(BWWordGame* words, BWGame* game, char character);
void bw_words_move(BWWordGame* words, const BWGame* game, int column_delta, int row_delta);
unsigned bw_words_period(const BWGame* game);
unsigned bw_words_spawn_period(const BWGame* game);
unsigned bw_words_effect_deadline(const BWWordGame* words, const BWGame* game);
void bw_words_render(const BWWordGame* words, const BWGame* game, BWCanvas* canvas);
void bw_words_rows(const BWWordGame* words, const BWGame* game, char rows[4][40]);
bool bw_words_add(BWWordGame* words, const char* word, unsigned length);
unsigned bw_thesaurus_count(void);
bool bw_thesaurus_group(unsigned index, char* out, unsigned capacity, int16_t* count);
int bw_thesaurus_match(const char* query, const char* candidate);
bool bw_thesaurus_heading(unsigned index, char* out);
unsigned bw_words_prefix(const BWWordGame* words, const char* word);
#endif
