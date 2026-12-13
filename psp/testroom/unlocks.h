#ifndef DMC3PSP_TESTROOM_UNLOCKS_H
#define DMC3PSP_TESTROOM_UNLOCKS_H

/* The difficulty being played and the game's unlocks (tools/gen_unlocks.py has the tables; docs/GAME_FLOW.md
 * "Difficulties and unlocks").
 *
 * A mode is a row of Mission Select's (FUN_004a1090): 0 Easy, 1 Normal, 2 Hard, 3 Very Hard, 4 Dante Must Die,
 * 5 Heaven or Hell. The game keeps a difficulty byte (0x1d0d73c: the mode, Heaven or Hell being Hard's 2) and a
 * Heaven or Hell byte (0x1d0d73d; FUN_002ae940 / 002ae9e0 turn one into the other). */
enum { MODE_EASY, MODE_NORMAL, MODE_HARD, MODE_VERY_HARD, MODE_DMD, MODE_HOH, MODE_COUNT };

extern int unlocks_mode;                 /* the mode in play */
static inline int game_difficulty(void) { return unlocks_mode == MODE_HOH ? MODE_HARD : unlocks_mode; }
static inline int game_heaven_or_hell(void) { return unlocks_mode == MODE_HOH; }

/* FUN_002f17a0's factors on a blow: an enemy's on Dante (Easy 0.5, Hard 1.25, Very Hard 2, DMD 4) and Dante's on an
 * enemy (Easy 2, Hard 0.9, Very Hard 0.7, DMD 0.5); Normal and Heaven or Hell 1 (in Heaven or Hell a blow kills). */
float difficulty_taken(void);
float difficulty_dealt(void);
/* Dante's blow of `damage` on an enemy as it lands: by the factor, or past any health in Heaven or Hell (FUN_002f17a0 sets
 * the victim's health to -1). */
static inline float difficulty_blow(float damage) { return game_heaven_or_hell() ? 1.0e7f : damage * difficulty_dealt(); }

int unlocks_has(int bit);                /* 0x1d0de20's bit (savegame.unlock) */
int unlocks_mode_open(int mode);         /* Mission Select's row for the mode */
/* After a results screen (FUN_0051e770 / 0051ee20): the conditions newly met, their unlocks set. Returns the
 * unlock bits newly set, up to max, into bits; their count. bp_9999: the Palace's level reached 9999. */
int unlocks_after_clear(int character, int bp_9999, int *bits, int max);
/* A Game Over (FUN_0023bd80 counts them, 0x1d0de14): 1 if Easy should be offered now (FUN_005140d0: three or more
 * and Easy not open). unlocks_take_easy sets it (bit 0, condition 0x100000). */
int unlocks_game_over(void);
void unlocks_take_easy(void);
/* What an unlock notice says, for the port's line [stand-in: the game shows a picture per condition, files 3800-3831,
 * not read]; 0 if the bit has none. */
const char *unlocks_notice(int bit);

#endif
