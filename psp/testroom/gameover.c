/* The Game Over prompt and menu (gameover.h). Layout and timing are measured off PCSX2's screen (Mission 2's street,
 * the 100% save, three Yellow Orbs): the orb's face at the screen's middle, a fifth of its height, "REBIRTH YES NO"
 * under it, the orbs held at the bottom right; the menu's three rows left of the middle. The art, its lettering and
 * its places are the game's own: CUIDGoldOrb (vtable 0x6156b0) loads id293 (FUN_001afd50 -> FUN_004392b0's table
 * 0x5c6f70: slot 1708, 1709 in Gold Orb mode), menu.c's GROUP_GAMEOVER_*. The Game Over object the game's task
 * factory makes (FUN_0023ef80 case 9: vtable 0x6078d0, update FUN_00359120 -> FUN_003591b0 / FUN_00359380) plays
 * GameOver.sfd (the movie table 0x58e1f0, entry 3; 4-7 the other languages; MDATA1 entry 2), START skipping it:
 * main.c plays it (MOVIES/GAMEOVER.MOV) as End is taken. */
#include <pspctrl.h>
#include <stdio.h>
#include <string.h>

#include "gameover.h"
#include "menu.h"

enum { GO_OFF, GO_FALL, GO_EASY, GO_REBIRTH, GO_MENU };
enum { ROW_CONTINUE, ROW_RESTART, ROW_END, ROWS };

static int phase, cursor, confirm, yes, orbs, easy_offer, gold, first_row;
static float clock;

#define FALL_FRAMES 90.0f   /* the darkening and the orb's rise, before the prompt (PCSX2: about 1.5 s) */
#define BRIGHT 0xffffffffu
#define DIM 0xff707070u

void gameover_reset(void) { phase = GO_OFF; }
int gameover_active(void) { return phase != GO_OFF; }

void gameover_start(int orbs_held, int offer_easy, int gold_mode) {
    phase = GO_FALL;
    easy_offer = offer_easy;
    gold = gold_mode;
    clock = 0.0f;
    orbs = orbs_held;
    /* Yellow Orb mode (FUN_00514840): no rebirth, Continue costs an orb, without one only Restart and End. Gold Orb
     * mode (FUN_005140d0): Rebirth spends a Gold Orb, Continue is free. */
    first_row = !gold && orbs <= 0 ? ROW_RESTART : ROW_CONTINUE;
    cursor = first_row;
    menu_gameover_gold(gold);
    confirm = 0;
    yes = 0;
}

GameOverAction gameover_update(unsigned int pressed, float dt) {
    if (phase == GO_OFF) return GAMEOVER_NONE;
    clock += dt * 60.0f;
    if (phase == GO_FALL) {
        if (clock >= FALL_FRAMES) { phase = easy_offer ? GO_EASY : gold && orbs > 0 ? GO_REBIRTH : GO_MENU; yes = 0; }
        return GAMEOVER_NONE;
    }
    if (phase == GO_EASY) {   /* FUN_005140d0's first step: message 12601 until X, then Easy is open */
        if (pressed & PSP_CTRL_CROSS) { phase = gold && orbs > 0 ? GO_REBIRTH : GO_MENU; return GAMEOVER_TOOK_EASY; }
        return GAMEOVER_NONE;
    }
    if (phase == GO_REBIRTH) {
        if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) yes = !yes;
        if (pressed & PSP_CTRL_CROSS) {
            if (yes) { phase = GO_OFF; return GAMEOVER_REBIRTH; }
            phase = GO_MENU; confirm = 0; yes = 0;
        }
        return GAMEOVER_NONE;
    }
    if (confirm) {
        if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) yes = !yes;
        if (pressed & PSP_CTRL_CIRCLE) confirm = 0;
        else if (pressed & PSP_CTRL_CROSS) {
            confirm = 0;
            if (yes) {
                phase = GO_OFF;
                return cursor == ROW_CONTINUE ? GAMEOVER_CONTINUE : cursor == ROW_RESTART ? GAMEOVER_RESTART : GAMEOVER_END;
            }
        }
        return GAMEOVER_NONE;
    }
    if (pressed & PSP_CTRL_UP) cursor = cursor > first_row ? cursor - 1 : ROWS - 1;
    if (pressed & PSP_CTRL_DOWN) cursor = cursor < ROWS - 1 ? cursor + 1 : first_row;
    if (pressed & PSP_CTRL_CROSS) { confirm = 1; yes = 0; }
    return GAMEOVER_NONE;
}

void gameover_draw(void) {
    float k;
    if (phase == GO_OFF) return;
    k = phase == GO_FALL ? clock / FALL_FRAMES : 1.0f;
    if (k > 1.0f) k = 1.0f;
    menu_draw_wash((unsigned int)(k * 215.0f) << 24);   /* the scene stays faintly there (PCSX2: about 85% dark) */
    if (phase == GO_FALL) {
        /* The orb rises from the top into the middle, growing. */
        float t = k * k * (3.0f - 2.0f * k);
        menu_draw_yellow_orb(230.0f + 10.0f * t, 30.0f + 92.0f * t, 20.0f + 36.0f * t, BRIGHT);
        return;
    }
    if (phase == GO_EASY) {
        static const char *line = "Easy mode is now selectable.";   /* message 12601 */
        menu_font_draw((480.0f - menu_font_width(18.0f, line)) * 0.5f, 126.0f, 18.0f, line, BRIGHT);
        return;
    }
    if (phase == GO_REBIRTH) {
        /* The disc's layout (slot 1708): the face, REBIRTH with its YES / NO under it, the small orb and the two
         * digits of the orbs held at the bottom right. */
        int n = orbs > 99 ? 99 : orbs;
        menu_draw_gameover(1, 0, BRIGHT, -1);
        menu_draw_gameover(2, 0, BRIGHT, -1);
        menu_draw_gameover(2, 4, yes ? BRIGHT : DIM, -1);
        menu_draw_gameover(2, 5, yes ? DIM : BRIGHT, -1);
        menu_draw_gameover(1, 2, BRIGHT, -1);
        menu_draw_gameover(0, 1, BRIGHT, n / 10);
        menu_draw_gameover(0, 2, BRIGHT, n % 10);
        return;
    }
    {
        int i;
        for (i = first_row; i < ROWS; ++i) {
            menu_draw_gameover(2, 1 + i, i == cursor ? BRIGHT : DIM, -1);
            if (confirm && i == cursor) {
                menu_draw_gameover(2, 6 + 2 * i, yes ? BRIGHT : DIM, -1);
                menu_draw_gameover(2, 7 + 2 * i, yes ? DIM : BRIGHT, -1);
            }
        }
    }
}
