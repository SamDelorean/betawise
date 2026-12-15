/* Host-only provider fixtures; none are linked into packaged applets. */
#include "WordGames.h"
#include <string.h>
unsigned test_word_provider;
static const char* const fixture_groups[][5] = {
    {"happy", "glad", "joyful", "merry", "cheerful"},
    {"cold", "chilly", "icy", "frosty", "freezing"},
    {"quick", "fast", "rapid", "swift", "speedy"},
    {"large", "big", "huge", "enormous", "gigantic"},
    {"quiet", "silent", "hushed", "noiseless", "soundless"},
    {"brave", "bold", "daring", "fearless", "courageous"}};
unsigned bw_thesaurus_count(void) {
    return test_word_provider ? (test_word_provider == 5 ? 1 : 6) : 0;
}
bool bw_thesaurus_heading(unsigned index, char* out) {
    strcpy(out, fixture_groups[index % 6][0]);
    return true;
}
bool bw_thesaurus_group(unsigned index, char* out, unsigned capacity, int16_t* count) {
    *count = 0;
    if(test_word_provider != 1 && test_word_provider != 4 && test_word_provider != 5) return false;
    unsigned groups = test_word_provider == 5 ? 6 : 1, used = 0;
    for(unsigned group = 0; group < groups; ++group)
        for(unsigned word = 0; word < 5; ++word) {
            const char* text = fixture_groups[(index + group) % 6][word];
            unsigned bytes = strlen(text) + 1;
            if(used + bytes > capacity) return false;
            memcpy(out + used, text, bytes);
            used += bytes;
            ++*count;
        }
    return true;
}
int bw_thesaurus_match(const char* query, const char* candidate) {
    if(test_word_provider == 4) return -1;
    for(unsigned group = 0; group < 6; ++group) {
        bool found_query = false, found_candidate = false;
        for(unsigned word = 0; word < 5; ++word) {
            found_query |= !strcmp(query, fixture_groups[group][word]);
            found_candidate |= !strcmp(candidate, fixture_groups[group][word]);
        }
        if(found_query && found_candidate) return 1;
    }
    return 0;
}
