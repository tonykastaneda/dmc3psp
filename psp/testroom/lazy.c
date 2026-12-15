#include "lazy.h"

#include <malloc.h>
#include <string.h>

#include "dpack.h"
#include "motion.h"
#include "cerberus_boss.h"
#include "vergil_boss.h"
#include "geryon_boss.h"
#include "doppelganger_boss.h"
#include "arkham_boss.h"
#include "leviathan_boss.h"
#include "vergil_player.h"

int dp_load_boss_cerberus_scripts(void); int dp_load_boss_cerberus_runtime(void); int dp_load_boss_cerberus_motions(void);
int dp_load_boss_vergil_scripts(void); int dp_load_boss_vergil_runtime(void); int dp_load_boss_vergil_motions(void);
int dp_load_boss_leviathan_runtime(void); int dp_load_boss_leviathan_motions(void);
int dp_load_boss_nausika_runtime(void); int dp_load_boss_nausika_motions(void);
int dp_load_mission8_runtime(void);
int dp_load_boss_geryon_windows(void); int dp_load_boss_geryon_runtime(void); int dp_load_boss_geryon_motions(void);
int dp_load_boss_doppel_regions(void); int dp_load_boss_doppel_runtime(void); int dp_load_boss_doppel_motions(void);
int dp_load_boss_arkham_attacks(void); int dp_load_boss_arkham_runtime(void); int dp_load_boss_arkham_motions(void);
int dp_load_boss_vergilpl_motions(void);
int dp_load_mission13_runtime(void);

#define MAX_PACKS 3
typedef struct {
    const char *name;
    int (*load[MAX_PACKS])(void);
    int motion_set;            /* -1: none */
    int (*init)(void);         /* after the motions: the boss's motion ids */
    void (*drop)(void);        /* before it goes */
} Group;

static void leviathan_drop(void) { leviathan_boss_kill(); }
static const Group groups[LAZY_GROUPS] = {
    [LAZY_CERBERUS] = {"cerberus", {dp_load_boss_cerberus_scripts, dp_load_boss_cerberus_runtime, dp_load_boss_cerberus_motions},
                       MOTION_SET_CERBERUS, cerberus_boss_init, cerberus_boss_drop},
    [LAZY_VERGIL] = {"vergil", {dp_load_boss_vergil_scripts, dp_load_boss_vergil_runtime, dp_load_boss_vergil_motions},
                     MOTION_SET_VERGIL, vergil_boss_init, vergil_boss_drop},
    [LAZY_LEVIATHAN] = {"leviathan", {dp_load_boss_leviathan_runtime, dp_load_boss_leviathan_motions}, MOTION_SET_LEVIATHAN, 0, leviathan_drop},
    [LAZY_NAUSIKA] = {"nausika", {dp_load_boss_nausika_runtime, dp_load_boss_nausika_motions}, MOTION_SET_NAUSIKA, 0, 0},
    [LAZY_MISSION8] = {"mission8", {dp_load_mission8_runtime}, -1, 0, 0},
    [LAZY_GERYON] = {"geryon", {dp_load_boss_geryon_windows, dp_load_boss_geryon_runtime, dp_load_boss_geryon_motions},
                     MOTION_SET_GERYON, geryon_boss_init, geryon_boss_drop},
    [LAZY_DOPPEL] = {"doppel", {dp_load_boss_doppel_regions, dp_load_boss_doppel_runtime, dp_load_boss_doppel_motions},
                     MOTION_SET_DOPPEL, doppelganger_boss_init, doppelganger_boss_drop},
    [LAZY_ARKHAM] = {"arkham", {dp_load_boss_arkham_attacks, dp_load_boss_arkham_runtime, dp_load_boss_arkham_motions},
                     MOTION_SET_ARKHAM, arkham_boss_init, arkham_boss_drop},
    [LAZY_VERGILPL] = {"vergilpl", {dp_load_boss_vergilpl_motions}, MOTION_SET_VERGILPL, vergil_player_init, 0},
    [LAZY_MISSION13] = {"mission13", {dp_load_mission13_runtime}, -1, 0, 0},
};

/* The arena: a bump from `base`; past its end, blocks come from the heap (kept on their group's list to free). */
static unsigned char *base;
static unsigned int arena_size, top;
static unsigned int loaded;
static int loading = -1;   /* the group dp_alloc's blocks belong to */
#define MAX_SLOTS 8
static struct { void *const *slots; unsigned int symbols; } slots[LAZY_GROUPS][MAX_SLOTS];
static int slot_count[LAZY_GROUPS];
#define MAX_HEAP 8
static void *heap_blocks[LAZY_GROUPS][MAX_HEAP];
static int heap_count[LAZY_GROUPS];
static int heap_ok;   /* lazy_need: may go past the arena */

static void *arena_alloc(unsigned int size) {
    unsigned int at = (top + 63u) & ~63u;
    void *p;
    if (at + size <= arena_size) { top = at + size; return base + at; }
    if (!heap_ok || loading < 0 || heap_count[loading] >= MAX_HEAP) return 0;
    p = memalign(64, size);
    if (p) heap_blocks[loading][heap_count[loading]++] = p;
    return p;
}
static void arena_trim(void *block, unsigned int keep) {
    unsigned char *b = block;
    if (b >= base && b < base + arena_size) {
        if ((unsigned int)(b - base) + ((keep + 15u) & ~15u) <= top) top = (unsigned int)(b - base) + ((keep + 15u) & ~15u);
    } else if (loading >= 0 && keep) {
        void *same = realloc(block, keep);   /* newlib shrinks in place */
        (void)same;
    } else if (loading >= 0 && heap_count[loading] && heap_blocks[loading][heap_count[loading] - 1] == block) {
        free(block);
        --heap_count[loading];
    }
}
static void note_slots(void *const *s, unsigned int symbols) {
    if (loading >= 0 && slot_count[loading] < MAX_SLOTS) {
        slots[loading][slot_count[loading]].slots = s;
        slots[loading][slot_count[loading]].symbols = symbols;
        ++slot_count[loading];
    }
}

int lazy_init(unsigned int arena_kb) {
    arena_size = arena_kb << 10;
    base = memalign(64, arena_size);
    if (!base) arena_size = 0;
    boot_log("lazy packs: arena %u KB %s", arena_kb, base ? "taken" : "FAILED");
    return base != 0;
}

static void unload(int g) {
    int k;
    unsigned int i;
    if (!(loaded & LAZY_BIT(g))) return;
    if (groups[g].drop) groups[g].drop();
    if (groups[g].motion_set >= 0) motion_set_unload(groups[g].motion_set);
    for (k = 0; k < slot_count[g]; ++k)
        for (i = 0; i < slots[g][k].symbols; ++i) *(void **)slots[g][k].slots[i] = 0;
    slot_count[g] = 0;
    for (k = 0; k < heap_count[g]; ++k) free(heap_blocks[g][k]);
    heap_count[g] = 0;
    loaded &= ~LAZY_BIT(g);
}

static int load(int g) {
    int k, ok = 1;
    unsigned int before = top;
    if (loaded & LAZY_BIT(g)) return 1;
    dp_alloc = arena_alloc; dp_trim = arena_trim; dp_loaded = note_slots;
    loading = g;
    for (k = 0; k < MAX_PACKS && ok; ++k) if (groups[g].load[k]) ok = groups[g].load[k]();
    if (ok && groups[g].motion_set >= 0) ok = motion_set_load(groups[g].motion_set, arena_alloc);
    dp_alloc = 0; dp_trim = 0; dp_loaded = 0;
    loading = -1;
    loaded |= LAZY_BIT(g);   /* (so unload clears what did load) */
    if (ok && groups[g].init && !groups[g].init()) ok = 0;
    boot_log("lazy %s: %s, arena %u KB more (%u of %u KB), %d heap blocks", groups[g].name, ok ? "loaded" : "FAILED",
             (top - before) >> 10, top >> 10, arena_size >> 10, heap_count[g]);
    if (!ok) unload(g);
    return ok;
}

int lazy_room(unsigned int mask) {
    int g, ok = 1;
    unsigned int missing = mask & ~loaded, top_before = top, loaded_before = loaded;
    if (!missing) return 1;
    heap_ok = 0;   /* first: added on top of what's there, in the arena only */
    for (g = 0; g < LAZY_GROUPS; ++g)
        if ((missing & LAZY_BIT(g)) && !load(g)) { ok = 0; break; }
    if (ok) return 1;
    (void)top_before; (void)loaded_before;
    for (g = 0; g < LAZY_GROUPS; ++g) unload(g);   /* else just these, from the arena's start */
    top = 0;
    heap_ok = 1;
    for (g = 0; g < LAZY_GROUPS; ++g)
        if ((mask & LAZY_BIT(g)) && !load(g)) ok = 0;
    heap_ok = 0;
    return ok;
}

int lazy_need(int group) {
    int ok;
    if (group < 0 || group >= LAZY_GROUPS) return 0;
    if (loaded & LAZY_BIT(group)) return 1;
    heap_ok = 1;
    ok = load(group);
    heap_ok = 0;
    return ok;
}

int lazy_loaded(int group) { return group >= 0 && group < LAZY_GROUPS && (loaded & LAZY_BIT(group)) != 0; }
unsigned int lazy_mask(void) { return loaded; }
const char *lazy_name(int group) { return group >= 0 && group < LAZY_GROUPS ? groups[group].name : "?"; }
