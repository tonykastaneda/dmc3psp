/* Dante's style meter, as the game's (style.h). */
#include "style.h"
#include "result.h"

#define GAUGE_START 300.0f   /* 0x43960000 */
#define GAUGE_TOP 700.0f     /* 0x442f0000: past it, the next rank */
#define GAUGE_CAP 699.0f     /* 0x442ec000: SSS holds here */
#define SLOTS 20             /* FUN_00341220's records: state, id, clock */

static const float drain[8] = {1.0f, 1.3f, 1.7f, 2.0f, 2.4f, 3.0f, 3.5f, 4.0f};   /* 0x594a20, a frame */
static const unsigned char after_hit[8] = {0, 0, 0, 1, 2, 3, 3, 3};               /* 0x5f73a0's jumps */

/* A slot: 0 free, 1 scored in the current move (its window not started), 2 its window running. */
static struct { unsigned char state; int id; float clock; } slot[SLOTS];
static int rank;
static float gauge = GAUGE_START, mult = 1.0f;

void style_reset(void) {
    int i;
    rank = 0;
    gauge = GAUGE_START;
    mult = 1.0f;
    for (i = 0; i < SLOTS; ++i) { slot[i].state = 0; slot[i].id = -1; slot[i].clock = 0.0f; }
}

void style_update(float frames) {
    int i;
    if (rank == 0) {
        if (gauge > GAUGE_START) gauge -= drain[0] * frames;
    } else if (gauge >= 0.0f) {
        gauge -= drain[rank] * frames;
    }
    if (gauge < 0.0f) {
        if (rank > 0) --rank;
        gauge = GAUGE_START;
    }
    for (i = 0; i < SLOTS; ++i) {   /* FUN_00341330 */
        if (slot[i].state != 2) continue;
        slot[i].clock -= frames;
        if (slot[i].clock <= 0.0f) { slot[i].state = 0; slot[i].id = -1; slot[i].clock = 0.0f; }
    }
}

/* FUN_003413c0: 0 while this id's window runs. */
static int may_score(int id) {
    int i;
    for (i = 0; i < SLOTS; ++i) if (slot[i].state == 2 && slot[i].id == id) return 0;
    return 1;
}

/* FUN_00341220: note the id (kept as it is if already there and `keep`), in a free slot or the one nearest its end. */
static void note(int id, int state, float window, int keep) {
    int i, found = -1, free_slot = -1, soonest = 0;
    float least = 1000.0f;
    for (i = 0; i < SLOTS; ++i) {
        if (free_slot < 0 && slot[i].state == 0) free_slot = i;
        if (slot[i].clock < least) { least = slot[i].clock; soonest = i; }
        if (slot[i].id == id) found = i;
    }
    if (found >= 0) {
        if (keep) return;
        i = found;
    } else {
        i = free_slot >= 0 ? free_slot : soonest;
    }
    slot[i].state = (unsigned char)state;
    slot[i].id = id;
    slot[i].clock = window;
}

static void add(float points) {
    gauge += (float)(int)points;
    while (gauge > GAUGE_TOP) {
        if (rank < 7) {
            gauge = GAUGE_START + (float)(int)(gauge - GAUGE_TOP);
            ++rank;
        } else {
            gauge = GAUGE_CAP;
        }
    }
}

void style_blow(int id, float points, float window, float damage) {
    /* FUN_00340b70 via FUN_002e8aa0: points x 1 (x 2 when the caller asks: not for his blows) x the multiplier. Then,
     * scored or not, FUN_00340fd0 keeps the results' figure: weight += damage, and a scored blow's damage x (10 + 10
     * x the rank it left) on the sum (measured on the PS2: Rebellion's 100 / 80 / 130 add their damage as weight,
     * a repeat inside its window adds no sum). */
    int scored = may_score(id);
    if (scored) {
        add(points * mult);
        note(id, 1, window, 1);
    }
    result_style_blow(damage, scored, rank);
}

void style_move_done(void) {
    int i;
    for (i = 0; i < SLOTS; ++i) if (slot[i].state == 1) slot[i].state = 2;
}

void style_action(int id, float points, float window) {
    if (may_score(id)) add(points);
    note(id, 2, window, 1);
}

void style_hit_taken(void) {
    rank = after_hit[rank & 7];
    gauge = GAUGE_START;
}

int style_rank(void) { return rank; }

float style_fill(void) {
    /* A rank lives from 0 (down) to 700 (up), entered at 300 [the display's mapping inferred]. */
    float f = gauge / GAUGE_TOP;
    return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
}

void style_test_set(int r) {
    rank = r < 0 ? 0 : r > 7 ? 7 : r;
    gauge = GAUGE_START;
}
