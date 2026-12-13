#ifndef DMC3PSP_TESTROOM_STYLE_H
#define DMC3PSP_TESTROOM_STYLE_H

/* Dante's style meter (player +0x3d90; FUN_003409a0 reset, FUN_003409c0 per frame, FUN_00340b70 / FUN_00340dc0 points,
 * FUN_00340f50 a hit taken). Rank 0 is none, 1-7 are D, C, B, A, S, SS, SSS. The gauge runs 300 to 700 within a rank:
 * past 700 the rank goes up (the rest carried over, 300 + it), below 0 it comes down (to 300). It drains each frame
 * by the rank's rate. A blow scores its attack record's points unless the same record scored within its window. */

void style_reset(void);
/* Each frame of play: the drain and the windows' clocks, `frames` at 60 a second. */
void style_update(float frames);
/* A blow landed: its record `id` (any number unique to the record), points and repeat window in frames
 * (FUN_00340b70: counted once per move, pending until the move ends), and its record's damage (+4), which the
 * results' style figure weighs it by (FUN_00340fd0, result.h). */
void style_blow(int id, float points, float window, float damage);
/* A move ended or another started: its blows' windows start (FUN_00341470). */
void style_move_done(void);
/* A one-off action's points (FUN_00340dc0: a taunt, an evade), its window starting now. */
void style_action(int id, float points, float window);
/* Dante took a hit (FUN_00340f50, its table 0x5f73a0): D and C to none, B to D, A to C, S and up to B; gauge 300. */
void style_hit_taken(void);
int style_rank(void);
/* 0 to 1 through the current rank's gauge. */
float style_gauge(void);   /* the meter's +4, 0-700: what the rank display's bar shows (FUN_003406d0) */
/* Tests: set the rank (gauge at its start). */
void style_test_set(int rank);

#endif
