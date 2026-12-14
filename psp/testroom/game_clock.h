#ifndef DMC3PSP_TESTROOM_GAME_CLOCK_H
#define DMC3PSP_TESTROOM_GAME_CLOCK_H

/* The clock the real-time parts read (enemies' animation, the HUD's fades, the cutscenes): the PSP's own in play; in
 * a test on a fixed step, a clock main.c advances by that step each frame, so a run doesn't depend on how fast the
 * emulator ran its code (a different build's timing would otherwise move the enemies). */
#include <psputils.h>
#include <pspthreadman.h>

extern int game_clock_fixed;            /* tests: on */
extern unsigned int game_clock_us_now;  /* tests: the clock, microseconds */
static inline unsigned int game_clock_us(void) { return game_clock_fixed ? game_clock_us_now : sceKernelGetSystemTimeLow(); }

#endif
