#ifndef DMC3PSP_TESTROOM_LAZY_H
#define DMC3PSP_TESTROOM_LAZY_H

/* The bosses' and two missions' packs (docs/DATA_FREE_EBOOT.md), loaded when a room needs them instead of at boot: a
 * PSP with plugins has megabytes less than the 52 MB the game can have, and these are 9.6 MB nobody needs at once. */
enum { LAZY_CERBERUS, LAZY_VERGIL, LAZY_LEVIATHAN, LAZY_NAUSIKA, LAZY_MISSION8, LAZY_GERYON, LAZY_DOPPEL, LAZY_ARKHAM,
       LAZY_VERGILPL, LAZY_MISSION13, LAZY_GROUPS };
#define LAZY_BIT(g) (1u << (g))

/* The arena, taken once at boot (before the menus and the stage, so it never splits the heap): KB. */
int lazy_init(unsigned int arena_kb);
/* A room's needs, at its load (its bosses aren't up yet): what's missing is added to the arena, or, if it won't fit,
 * the arena is emptied and just these loaded. 1 if they all loaded. */
int lazy_room(unsigned int mask);
/* One group, from anywhere (a spawn the room's list didn't name): added, past the arena into the heap if need be. */
int lazy_need(int group);
int lazy_loaded(int group);
unsigned int lazy_mask(void);
const char *lazy_name(int group);

#endif
