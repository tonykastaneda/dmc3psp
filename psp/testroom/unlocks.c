/* The difficulty and the game's unlocks (unlocks.h). */
#include "unlocks.h"
#include "savegame.h"
#include "unlock_runtime.h"

int unlocks_mode = MODE_NORMAL;

float difficulty_taken(void) {
    static const float taken[5] = {0.5f, 1.0f, 1.25f, 2.0f, 4.0f};
    return game_heaven_or_hell() ? 1.0f : taken[game_difficulty()];
}

float difficulty_dealt(void) {
    static const float dealt[5] = {2.0f, 1.0f, 0.9f, 0.7f, 0.5f};
    return game_heaven_or_hell() ? 1.0f : dealt[game_difficulty()];
}

int unlocks_has(int bit) { return bit >= 0 && bit < 128 && (savegame.unlock[bit >> 5] >> (bit & 31) & 1u); }
static void unlock_set(int bit) { if (bit >= 0 && bit < 128) savegame.unlock[bit >> 5] |= 1u << (bit & 31); }

int unlocks_mode_open(int mode) {
    static const signed char bit[MODE_COUNT] = {0, -1, 1, 2, 3, 4};
    if (mode < 0 || mode >= MODE_COUNT) return 0;
    return bit[mode] < 0 || unlocks_has(bit[mode]);
}

/* FUN_0051efc0 for a mode: every mission cleared, every one at S or better, every one with every row S. */
static void mode_ranks(int mode, int *cleared, int *all_s, int *all_rows) {
    int m;
    *cleared = *all_s = *all_rows = 1;
    for (m = 1; m <= SAVEGAME_STORY_MISSIONS; ++m) {
        int r = savegame_best_rank(m, mode);
        if (r < 0 && (savegame_cleared(mode) >> (m - 1) & 1u)) r = 0;   /* cleared before saves kept ranks */
        if (r < 0) { *cleared = *all_s = *all_rows = 0; return; }
        if (r < 4) *all_s = *all_rows = 0;
        else if (r == 4) *all_rows = 0;
    }
}

static int apply_conditions(unsigned int met, int *bits, int max) {
    unsigned int fresh = met & ~savegame.achieved;
    int i, n = 0;
    if (!fresh) return 0;
    savegame.achieved |= fresh;
    for (i = 0; i < 128; ++i) {
        int bit = unlock_table[i].bit;
        if (!(unlock_table[i].conditions & fresh) || unlocks_has(bit)) continue;
        unlock_set(bit);
        if (bits && n < max && unlocks_notice(bit)) bits[n++] = bit;
    }
    return n;
}

int unlocks_after_clear(int character, int bp_9999, int *bits, int max) {
    unsigned int met = 0;
    int k;
    if (bp_9999) met |= character ? 0x800u : 0x400u;
    for (k = 0; k < 5; ++k) {
        int cleared, all_s, all_rows;
        mode_ranks(k, &cleared, &all_s, &all_rows);
        if (cleared) met |= 1u << (2 * k + (character ? 1 : 0));
        if (k >= 1 && all_s) met |= 0x1000u << (k - 1);
        if (k >= 1 && all_rows) met |= 0x10000u << (k - 1);
    }
    return apply_conditions(met, bits, max);
}

int unlocks_game_over(void) {
    if (savegame.game_overs != 0xffffffffu) ++savegame.game_overs;
    return savegame.game_overs >= 3 && !(savegame.achieved & 0x100000u) && !unlocks_has(0);
}

void unlocks_take_easy(void) { apply_conditions(0x100000u, 0, 0); }

const char *unlocks_notice(int bit) {
    switch (bit) {
    case 0: return "Easy mode is now selectable.";   /* the game's own line for it (message 12601) */
    case 1: return "Hard mode is now selectable.";
    case 2: return "Very Hard mode is now selectable.";
    case 3: return "Dante Must Die mode is now selectable.";
    case 4: return "Heaven or Hell mode is now selectable.";
    case 9: return "Gallery is now selectable.";
    case 11: return "Bloody Palace is now selectable.";
    case 12: return "Vergil is now selectable.";
    default: return bit >= 14 && bit <= 23 ? "A new costume is now selectable." : 0;
    }
}
