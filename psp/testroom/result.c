/* The Mission Clear results' counters and grading (result.h; docs/GAME_FLOW.md "Mission Clear"). The table is the
 * game's, read from the executable by tools/prepare_menu.py (menu_runtime.h result_grades: 0x599730). */
#include <string.h>

#include "result.h"
#include "menu_runtime.h"

ResultStats result_stats;
static float play_carry;

void result_mission_start(void) {
    memset(&result_stats, 0, sizeof result_stats);
    play_carry = 0.0f;
}

void result_room_enter(void) {
    result_stats.room_sum = result_stats.style_sum;
    result_stats.room_weight = result_stats.style_weight;
}

void result_room_continue(void) {
    result_stats.style_sum = result_stats.room_sum;
    result_stats.style_weight = result_stats.room_weight;
}

void result_play_time(float seconds) {
    /* The session's frame count, at the game's 60 a second. */
    play_carry += seconds * 60.0f;
    if (play_carry >= 1.0f) {
        unsigned int whole = (unsigned int)play_carry;
        play_carry -= (float)whole;
        result_stats.frames += whole;
    }
}

void result_damage(float hp_before, float hp_after) {
    if (hp_before > hp_after) result_stats.damage += (int)(hp_before - hp_after);
}

void result_orbs(int count) { if (count > 0) result_stats.orbs += count; }

void result_item(int cost) { result_stats.items += cost; }

void result_style_blow(float damage, int scored, int rank_after) {
    if (scored) result_stats.style_sum += damage * (float)(10 + 10 * rank_after);
    result_stats.style_weight += damage;
}

/* FUN_003656d0: frames at 60 to h*10000 + m*100 + s, the hours held at 99. */
static int clock_value(unsigned int frames) {
    unsigned int seconds = frames / 60u, minutes = seconds / 60u, hours = (minutes / 60u) % 100u;
    if (hours > 99u) hours = 99u;
    return (int)(seconds % 60u + hours * 10000u + (minutes % 60u) * 100u);
}

/* FUN_00366030: the row's rank against its four thresholds, S first: time, damage and items under them, orbs and
 * style over. */
static int row_rank(int row, int value, const int t[4]) {
    int k;
    for (k = 0; k < 4; ++k)
        if (row == RESULT_ORBS || row == RESULT_STYLE ? value > t[k] : value < t[k]) return 4 - k;
    return 0;
}

int result_vergil;   /* Vergil mode (main.c) */
void result_grade(int mission, int difficulty, ResultSheet *out) {
    const ResultGrade *g;
    float average = 0.0f;
    int r, all_s = 1;
    memset(out, 0, sizeof *out);
    if (mission < 1 || mission > 20) mission = 1;
    if (difficulty < 0 || difficulty > 4) difficulty = 0;
    g = &result_grades[result_vergil != 0][mission - 1][difficulty];   /* Vergil mode: his table (+0x3910) */
    out->value[RESULT_TIME] = clock_value(result_stats.frames);
    out->value[RESULT_ORBS] = result_stats.orbs;
    out->value[RESULT_STYLE] = result_stats.style_weight != 0.0f ? (int)(result_stats.style_sum / result_stats.style_weight * 100.0f) : 0;
    out->value[RESULT_DAMAGE] = result_stats.damage;
    out->value[RESULT_ITEMS] = result_stats.items;
    for (r = 0; r < RESULT_ROWS; ++r) {
        out->rank[r] = (unsigned char)row_rank(r, out->value[r], g->row[r]);
        average += (float)(out->rank[r] + 1);
        if (out->rank[r] != 4) all_s = 0;
    }
    /* FUN_00365340: the rows' (rank + 1) averaged, against four floats. */
    average /= 5.0f;
    out->overall = average > g->average[0] ? 4 : average > g->average[1] ? 3 : average > g->average[2] ? 2 : average > g->average[3] ? 1 : 0;
    out->stored = out->overall == 4 && all_s ? 5 : out->overall;
    out->bonus = g->bonus[4 - out->overall];   /* FUN_003655a0: +0x70 for S .. +0x80 for D */
    out->has_boss_bonus = result_boss_flag[mission - 1] != 0;
    out->boss_bonus = out->has_boss_bonus ? g->boss_bonus : 0;   /* FUN_00365670 */
}
