/* Mission 14, "Drive!", from EventTbl14 (GDATA 252).
 *
 * 237 Lair of Judgement Ruins: door 0 (to 235) is disabled until flag 32, which COMBO set 200 (a combat adjudicator,
 *     weapon "fight", rank C) sets when it's beaten; COLLISION 201 walls the door off behind it. The adjudicator is the
 *     game's own (set_models.c): Beowulf's blows and style rank C beat it.
 * 008 13th Avenue: its area 0 (x 602-5202, z 1686-2286) plays demo 326, which clears the mission. */
#include <math.h>
#include <stdio.h>
#include <pspgu.h>
#include <pspgum.h>
#include "mission14.h"
#include "fx.h"
#include "messages.h"
#include "stage.h"
#include "set_models.h"

#define ADJ_TAG (128 + 201 - 100)   /* COLLISION 201, tools/gen_rooms.py STORY_WALLS */
static int room_now = -1;

#define FIRST_PANEL 101
#define LAST_PANEL 118
#define PANEL_COUNT (LAST_PANEL - FIRST_PANEL + 1)
#define PANEL_TAG(n) (128 + (n) - 100)
#define PANEL_BIT(n) (1u << ((n) - FIRST_PANEL))
#define PANEL_HEIGHT 569.0f

static unsigned int raised, area_used;
static int maze_wave;
static float panel_height[PANEL_COUNT];

void m14_reset(void) { room_now = -1; }

void m14_enter(int room, int cleared) {
    int i;
    room_now = room;
    if (room == 237 && setm_combo_room_beaten(237)) stage_hide_group(ADJ_TAG);
    if (room != 236) return;
    raised = cleared ? (1u << PANEL_COUNT) - 1u : 0;
    maze_wave = cleared ? 6 : 1;
    area_used = 0;
    for (i = 0; i < PANEL_COUNT; ++i) {
        panel_height[i] = cleared ? PANEL_HEIGHT : 0.0f;
        stage_raise_group(PANEL_TAG(FIRST_PANEL + i), panel_height[i]);
    }
}

/* EventTbl14 opens these panels once each chess group has been cleared. */
void m14_maze_clear(int group) {
    static const unsigned int opened[] = {
        PANEL_BIT(110) | PANEL_BIT(114) | PANEL_BIT(108),
        PANEL_BIT(111) | PANEL_BIT(112) | PANEL_BIT(115) | PANEL_BIT(113),
        PANEL_BIT(117) | PANEL_BIT(113),
        PANEL_BIT(106) | PANEL_BIT(105) | PANEL_BIT(107) | PANEL_BIT(109) | PANEL_BIT(108) | PANEL_BIT(111),
        PANEL_BIT(102) | PANEL_BIT(101) | PANEL_BIT(103) | PANEL_BIT(104),
    };
    if (group < 2 || group > 6) return;
    maze_wave = group;
    raised |= opened[group - 2];
}

int m14_door_shut(int room, int door) { return room == 237 && door == 0 && !setm_combo_room_beaten(237); }

int m14_update(float dt, float x, float y, float z) {
    if (room_now == 236) {
        /* Area blocks 0–15 raise and lower the panels between encounters. */
        static const struct { unsigned char open, close; } areas[] = {
            {118, 0}, {116, 118}, {0, 116}, {114, 0}, {110, 114}, {0, 110},
            {115, 0}, {112, 115}, {0, 112}, {117, 113}, {0, 117}, {0, 111},
            {0, 108}, {104, 0}, {103, 104}, {0, 103},
        };
        float step = PANEL_HEIGHT * dt;
        int i;
        for (i = 0; maze_wave < 6 && i < (int)(sizeof areas / sizeof areas[0]); ++i) {
            unsigned int bit = 1u << i;
            if ((area_used & bit) || (i == 11 && maze_wave < 2) || !msg_in_area(i, x, y, z)) continue;
            area_used |= bit;
            if (areas[i].open) raised |= PANEL_BIT(areas[i].open);
            if (areas[i].close) raised &= ~PANEL_BIT(areas[i].close);
        }
        for (i = 0; i < PANEL_COUNT; ++i) {
            float height = panel_height[i];
            float target = raised & (1u << i) ? PANEL_HEIGHT : 0.0f;
            if (height == target) continue;
            panel_height[i] = height < target ? fminf(height + step, target) : fmaxf(height - step, target);
            stage_raise_group(PANEL_TAG(FIRST_PANEL + i), panel_height[i]);
        }
    }
    return room_now == 8 && x > 602.0f && x < 5202.0f && z > 1686.0f && z < 2286.0f && y > 400.0f && y < 5500.0f;
}

/* The adjudicator takes its blows in set_models.c (setm_combo_hit); once it's beaten, its wall goes too. */
void m14_hit(float x, float y, float z, float yaw, float reach, int heavy) {
    (void)x; (void)y; (void)z; (void)yaw; (void)reach; (void)heavy;
    if (room_now == 237 && setm_combo_room_beaten(237)) stage_hide_group(ADJ_TAG);
}

void m14_draw(void) {
    if (room_now == 237 && setm_combo_room_beaten(237)) stage_hide_group(ADJ_TAG);
}

void m14_status(char *out, int size) {
    snprintf(out, size, "adj=%d maze_wave=%d panels=%05x areas=%04x", setm_combo_room_beaten(237),
             maze_wave, raised, area_used);
}
