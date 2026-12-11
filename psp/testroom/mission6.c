/* Mission 6, "Family ties", from its event script (EventTbl06, GDATA 244; docs/GAME_FLOW.md has the decoded rooms).
 *
 * 122 Mute Goddess' Chamber: the statue (gimmick 300) takes the Essences by O in its area 0, one at a time
 *     (counter 5). The second blasts the rubble (STAY 100 and its walls) off the door to 127; the third reveals
 *     Artemis (item 30): a glow on the stand that gives the gun when taken (main.c, player.c).
 * 123 Chamber of 3 Trials: nothing scripted.
 * 126 Trial of Wisdom: through the doorways in the order 3, 1, 2 (counters 0 and 1); each one leads back into the
 *     room. A wrong one locks all four doors and starts group 0; once it's beaten only door 0 (to 123) opens. Right
 *     three times, the Essence of Intelligence (item 42) shows on the pedestal and doors 1-3 lead out to 123.
 * 125 Trial of Skill: area 0 sets the spike trap (gimmick 100, CStageSetNeedle) going, area 1 stops it. Its
 *     Essence (item 41) at the far end; once it's taken, group 0 on the way back.
 * 124 Trial of the Warrior: group 0 under a barrier (op 0x41) while crest switches 100 and 101 aren't both lit.
 *     Lit, a switch stays so for its time (op 0x35: 2400 frames on Easy and Normal, 1800 Hard, 1200 above) and
 *     then goes out. All beaten: the barrier's gone and the Essence of Fighting (item 40) is there.
 * 127 The Dark Corridor: its area 0 plays demo 15, which clears the mission.
 *
 * The Essences lie as the game's key-item glint (V160, gimmick_models.c); the switches are their own models.
 * Stand-ins: the barrier is a purple mist on each enemy and makes them take no damage (the walkthrough: "lighting the two
 * structures removes the barriers"; what the barrier does in the game, through each enemy's vfunc +0x114, isn't
 * decoded). The cameras, messages and the demo aren't in. */
#include <math.h>
#include <string.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspctrl.h>

#include "mission6.h"
#include "enemy.h"
#include "fx.h"
#include "stage.h"
#include "gimmick_models.h"

#define STORY_TAG 128            /* tools/gimmicks.py: STAY set n >= 100 is stage tag 128 + n - 100 */
#define RUBBLE_TAG (STORY_TAG + 0)
#define ITEM_RANGE 160.0f        /* O this close to a key item (Mission 4's, main.c) */
#define WALL_TAG 250             /* 124's fight walls: stage box tags no stage batch uses */

enum { ESS_FIGHTING, ESS_TECHNIQUE, ESS_INTELLIGENCE };   /* items 40, 41, 42 */
static const char *const essence_names[3] = {"ESSENCE OF FIGHTING", "ESSENCE OF TECHNIQUE", "ESSENCE OF INTELLIGENCE"};
/* Where each lies (its room's ITM chunk). */
static const struct { short room; float x, y, z; } essence_at[3] = {
    {124, 3393.0f, 127.0f, 2501.0f}, {125, 418.0f, 281.0f, 2502.0f}, {126, 2499.0f, 187.0f, 2497.0f}};

static int difficulty, room_now;
static unsigned int got, placed;   /* essences held (bits), essences given to the statue (counter 5) */
static int wisdom_step, wisdom_door = -1, wisdom_from_self;   /* counters 0 and 1, the doorway just taken */
static int skill_taken;                                      /* 125's fight released */
static int warrior_done;
static float caption_time;
static const char *caption;
static float spin;

/* ---- 124's pillars (STAY 110, 111: model 4) and stair (STAY 112: model 5, four steps), from EventTbl06 block 1:
 * gimmick_cmd2c [110, 1] as the fight starts, then (a camera and 60 frames on) [111, 1] and [112, 1]; cleared,
 * [110 / 111 / 112, 2]. Motion 1 raises a pillar 300 over frames 2-120 and the steps 425 / 500 / 600 / 750 over
 * 20-140 / 50-170 / 69-200 / 90-235; motion 2 lowers them (1-120; 30-148 / 70-190 / 100-230 / 130-275). The keys
 * are Hermite: the port eases each with a smoothstep. The switches ride on the pillars (their joint 1). The camera's
 * length before 111 rises isn't read (60 frames here [estimate]). */
#define PILLAR_TAG(n) (128 + (n) - 100)   /* tools/gimmicks.py story_tag */
#define STEP_TAG 300                       /* tools/gimmicks.py BONE_TAG: 112's steps, bones 1-4 */
static float rise_clock = -1.0f, lower_clock = -1.0f;
static float ease(float t, float t0, float t1) {
    float u = t <= t0 ? 0.0f : t >= t1 ? 1.0f : (t - t0) / (t1 - t0);
    return u * u * (3.0f - 2.0f * u);
}
/* How high pillar p (0: 110, 1: 111) is now, 0-300. */
static float pillar_rise(int p) {
    float up, t;
    if (rise_clock < 0.0f) return 0.0f;
    t = rise_clock - (p ? 120.0f : 0.0f);
    up = 300.0f * ease(t, 2.0f, 120.0f);
    if (lower_clock >= 0.0f) up *= 1.0f - ease(lower_clock, 1.0f, 120.0f);
    return up;
}
static float step_rise(int b) {
    static const float top[4] = {425, 500, 600, 750}, up0[4] = {20, 50, 69, 90}, up1[4] = {140, 170, 200, 235};
    static const float dn0[4] = {30, 70, 100, 130}, dn1[4] = {148, 190, 230, 275};
    float h;
    if (rise_clock < 0.0f) return 0.0f;
    h = top[b] * ease(rise_clock - 120.0f, up0[b], up1[b]);
    if (lower_clock >= 0.0f) h *= 1.0f - ease(lower_clock, dn0[b], dn1[b]);
    return h;
}
static void pillars_pose(void) {
    static const float pivot[3] = {0.0f, 0.0f, 0.0f}, still[3] = {0.0f, 0.0f, 0.0f};
    int k;
    for (k = 0; k < 2; ++k) {
        float move[3] = {0.0f, pillar_rise(k), 0.0f};
        stage_set_group_motion(PILLAR_TAG(110 + k), pivot, move, still);
    }
    for (k = 0; k < 4; ++k) {
        float m[12] = {1, 0, 0, 0, 0, 1, 0, step_rise(k), 0, 0, 1, 0};
        stage_set_group_matrix(STEP_TAG + k, m);
    }
}

/* ---- 124's crest switches (CStageSetSwitch, docs/BAR_CRANK_SPEC.md section 3). Attached to pillars 110 (3400, 0,
 * 2500) and 111 (1400, 0, 2500, turned 180), at their joint 1 (-112, -160, 0) facing the room's middle. The joint's
 * height isn't read: 140 above the floor, as room 3's switch. */
#define SW_CHARGE 300.0f
#define SW_FLAMES 560.0f
#define SW_PER_FLAME 70.0f
#define SW_WINDOW 120.0f
#define SW_DRAIN 2.0f
#define SW_RADIUS 60.0f
typedef struct { float x, y, z, yaw; float charge, wing, flames, window, spin, spin2, lit_left; int lit; GimSwitchSound sound; GimSwitchFx fx; } Switch;
static Switch sw[2];
static const float sw_place[2][4] = {{3288.0f, 140.0f, 2500.0f, -90.0f}, {1512.0f, 140.0f, 2500.0f, 90.0f}};
static int barrier_on;

/* ---- 125's spike trap: needles.c (shared with Mission 17's 131 and Secret Mission 11's 610). */

static float lit_time(void) { return difficulty <= 1 ? 2400.0f : difficulty == 2 ? 1800.0f : 1200.0f; }

static void say(const char *text) { caption = text; caption_time = 3.0f; }

void m6_reset(int d) {
    difficulty = d;
    room_now = -1;
    got = placed = 0;
    wisdom_step = 0; wisdom_door = -1; wisdom_from_self = 0;
    skill_taken = 0;
    warrior_done = 0;
    caption = 0; caption_time = 0.0f;
    barrier_on = 0;
    memset(sw, 0, sizeof sw);
}

static void barrier(int on) {
    barrier_on = on;
    enemy_set_mortal(!on);
}

int m6_enter(int room) {
    int restart = 0, i;
    room_now = room;
    barrier(0);
    if (room == 122 && placed >= 2) stage_hide_group(RUBBLE_TAG);
    if (room == 126) {
        /* Counter 1 from the doorway taken (only when coming from 126 itself), then counter 0 = counter 1. */
        int next = 0;
        if (wisdom_from_self && !(got >> ESS_INTELLIGENCE & 1)) {
            if (wisdom_step == 0) next = wisdom_door == 3 ? 1 : 4;
            else if (wisdom_step == 1) next = wisdom_door == 1 ? 2 : 4;
            else if (wisdom_step == 2) next = wisdom_door == 2 ? 3 : 4;
            else next = wisdom_step == 3 ? 3 : 4;
        }
        wisdom_step = next;
        restart = next == 4;
    }
    wisdom_from_self = 0;
    if (room == 124) { rise_clock = warrior_done ? -1.0f : 0.0f; lower_clock = -1.0f; }   /* block 1 starts as he comes in */
    if (room == 124 && !warrior_done) {
        /* Block 1: the switches go dark (thread 2 clears flags 32-34), the barrier goes up, group 0 comes. */
        for (i = 0; i < 2; ++i) {
            memset(&sw[i], 0, sizeof sw[i]);
            sw[i].x = sw_place[i][0]; sw[i].y = sw_place[i][1]; sw[i].z = sw_place[i][2]; sw[i].yaw = sw_place[i][3];
        }
        barrier(1);
        /* COLLISION 113 on pillar 111 (box -60, 0, 0 half 100, 1100, 1000, the pillar turned 180): it shuts the
         * corridor from the door off while the fight is on (its joint isn't read: here it stands on the corridor's
         * side of the pillar, behind the switch). And the switches' hubs are solid. */
        stage_add_box(1300.0f, 0.0f, 2500.0f, 100.0f, 1100.0f, 1000.0f, 0.0f, WALL_TAG);
        for (i = 0; i < 2; ++i) stage_add_box(sw[i].x + (i ? -40.0f : 40.0f), sw[i].y, sw[i].z, 50.0f, 250.0f, 80.0f, 0.0f, WALL_TAG);
    }
    return restart;
}

int m6_door_route(int room, int door, int *next_room, int *start) {
    if (room != 126 || door < 1 || door > 3) return 0;
    if ((got >> ESS_INTELLIGENCE & 1) || wisdom_step == 3) {
        *next_room = 123; *start = 3;   /* door_retarget [n, 0, 123, 3] */
        return 1;
    }
    wisdom_door = door;
    wisdom_from_self = 1;
    return 0;
}

int m6_door_shut(int room, int door) {
    if (room == 122 && door == 2) return placed < 2;          /* the rubble (STAY 100's walls) */
    if (room == 126 && wisdom_step == 4) return door != 0;     /* door_unlock [0, 1] only */
    return 0;
}

int m6_script_held(int room) {
    if (room == 126) return wisdom_step != 4;
    if (room == 125) return !skill_taken;
    return 0;
}

static int near_item(int e, float x, float y, float z) {
    float dx = x - essence_at[e].x, dz = z - essence_at[e].z;
    return dx * dx + dz * dz < ITEM_RANGE * ITEM_RANGE && fabsf(y - essence_at[e].y) < 300.0f;
}

static int item_shown(int e) {
    if (got >> e & 1) return 0;
    if (e == ESS_FIGHTING) return warrior_done;
    if (e == ESS_INTELLIGENCE) return wisdom_step == 3;
    return 1;
}

/* 125's trap may run again until its Essence is taken (block 1: flag 32 is clear). main.c passes this to needles.c. */
int m6_skill_rearm(void) { return !(got >> ESS_TECHNIQUE & 1); }

static void switches_update(float frames) {
    int i;
    for (i = 0; i < 2; ++i) {
        Switch *s = &sw[i];
        if (!s->lit) {
            if (s->window > 0.0f) s->window -= frames;
            else {
                float drain = SW_DRAIN * frames;
                s->charge = fmaxf(s->charge - drain, 0.0f);
                s->wing = fmaxf(s->wing - drain, 0.0f);
                if (s->charge <= 100.0f) s->flames = fmaxf(s->flames - drain, 0.0f);
            }
            gim_switch_sounds(&s->sound, s->charge, s->window, 0, frames);
            if (s->charge >= SW_CHARGE && s->flames >= SW_FLAMES) { s->lit = 1; s->lit_left = lit_time(); }
        } else {
            /* FUN_003055c0: the lit timer; at its end the flag is cleared and the switch resets (FUN_00305fd0). */
            s->lit_left -= frames;
            if (s->lit_left <= 0.0f) { s->lit = 0; s->charge = s->wing = s->flames = s->window = 0.0f; }
        }
        s->spin += 60.0f * s->charge / SW_CHARGE * frames;
        s->spin2 += 20.0f * s->wing / 200.0f * frames;
    }
}

int m6_update(float dt, unsigned int pressed, float x, float y, float z, int on_ground, int fight_on, int *prompt) {
    int e;
    float frames = dt * 60.0f;
    spin += frames;
    if (room_now == 124) {
        if (rise_clock >= 0.0f) rise_clock += frames;
        if (lower_clock >= 0.0f) lower_clock += frames;
        if (warrior_done && rise_clock >= 0.0f && lower_clock < 0.0f) lower_clock = 0.0f;   /* cleared: motion 2 */
        for (e = 0; e < 2; ++e) sw[e].y = sw_place[e][1] - 300.0f + pillar_rise(e);
    }
    if (caption_time > 0.0f) caption_time -= dt;
    for (e = 0; e < 3; ++e) {
        if (essence_at[e].room != room_now || !item_shown(e) || fight_on || !near_item(e, x, y, z)) continue;
        *prompt = 1;
        if (pressed & PSP_CTRL_CIRCLE) {
            got |= 1u << e;
            say(essence_names[e]);
            if (e == ESS_TECHNIQUE) skill_taken = 1;   /* once-per-mission block 0: group 0 on the way back */
        }
    }
    if (room_now == 122) {
        /* The statue's area 0 (2426-2676, 2405-2605, from y 300 up 300): O gives it the next Essence held. */
        if (x > 2426.0f && x < 2676.0f && z > 2405.0f && z < 2605.0f && y > 200.0f && y < 600.0f && (got & ~placed)) {
            *prompt = 1;
            if (pressed & PSP_CTRL_CIRCLE) {
                for (e = 0; e < 3; ++e) if ((got & ~placed) >> e & 1) { placed |= 1u << e; break; }
                {
                    int n = (placed & 1) + (placed >> 1 & 1) + (placed >> 2 & 1);
                    if (n == 2) {
                        /* Thread 1: effects 436-438 at gimmick 200, the rubble goes. */
                        float at[3] = {4100.0f, 700.0f, 2500.0f};
                        stage_hide_group(RUBBLE_TAG);
                        fx_explosion(at);
                        say("THE WAY IS OPEN");
                    }   /* n == 3: Artemis shows on the stand (main.c's key items take it, player.c gives it) */
                }
            }
        }
    }
    if (room_now == 124 && !warrior_done) {
        int both;
        switches_update(frames);
        both = sw[0].lit && sw[1].lit;
        if (both == barrier_on) barrier(!both);   /* block 2: flag 34 follows flags 32 and 33 */
        if (!fight_on) {
            /* Block 3: all beaten. */
            warrior_done = 1;
            barrier(0);
            stage_hide_group(WALL_TAG);
        }
    }
    if (room_now == 127 && x > 2695.0f && x < 3495.0f && z > 2184.0f && z < 2484.0f && y > -100.0f && y < 2900.0f)
        return 1;   /* area 0: demo 15, then mission_clear */
    return 0;
}

void m6_hit(float x, float y, float z, float yaw, float reach, int heavy, float damage) {
    int i;
    if (room_now != 124 || warrior_done) return;
    for (i = 0; i < 2; ++i) {
        Switch *s = &sw[i];
        float dx = s->x - x, dz = s->z - z, dy = s->y - y, d = sqrtf(dx * dx + dz * dz), amount;
        if (s->lit) continue;
        if (d > reach + SW_RADIUS || dy < -SW_RADIUS || dy > SW_RADIUS + 200.0f) continue;
        if (d > 1.0f && (dx * sinf(yaw) + dz * cosf(yaw)) / d < 0.2f) continue;
        amount = damage;   /* the blow's own damage (main.c blow_damage) */
        if (s->charge < SW_CHARGE) {
            s->charge = fminf(s->charge + amount, SW_CHARGE + 1.0f);
            if (s->charge > 100.0f) s->wing = fminf(s->wing + amount, 201.0f);
        } else s->flames = fminf(s->flames + amount, SW_FLAMES + 1.0f);
        s->window = SW_WINDOW;
        gim_switch_hit_sound(&s->sound);
        {
            float at[3] = {s->x, s->y, s->z};
            fx_hit_spark(at);
        }
    }
}

typedef struct { unsigned int color; float x, y, z; } M6Vertex;
#define M6_VTYPE (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D)
static void box(float x, float y0, float y1, float z, float hx, float hz, float yaw, unsigned int top, unsigned int side) {
    float a = yaw * 0.0174533f, c = cosf(a), s = sinf(a), px[4], pz[4];
    static const float cx[4] = {-1, 1, 1, -1}, cz[4] = {-1, -1, 1, 1};
    static const int q[6] = {0, 1, 2, 0, 2, 3};
    int i, n = 0;
    M6Vertex *o = (M6Vertex *)sceGuGetMemory(sizeof(M6Vertex) * 30);
    for (i = 0; i < 4; ++i) {
        float lx = cx[i] * hx, lz = cz[i] * hz;
        px[i] = x + lx * c + lz * s;
        pz[i] = z - lx * s + lz * c;
    }
    for (i = 0; i < 6; ++i) o[n++] = (M6Vertex){top, px[q[i]], y1, pz[q[i]]};
    for (i = 0; i < 4; ++i) {
        int j = (i + 1) % 4;
        o[n++] = (M6Vertex){side, px[i], y1, pz[i]};
        o[n++] = (M6Vertex){side, px[j], y1, pz[j]};
        o[n++] = (M6Vertex){side, px[j], y0, pz[j]};
        o[n++] = (M6Vertex){side, px[i], y1, pz[i]};
        o[n++] = (M6Vertex){side, px[j], y0, pz[j]};
        o[n++] = (M6Vertex){side, px[i], y0, pz[i]};
    }
    sceGumDrawArray(GU_TRIANGLES, M6_VTYPE, n, 0, o);
}

/* main.c's seal_draw stand-in for a switch: a hub, 8 blades turning with the charge, 8 flames on a 108 cm circle. */
static void switch_draw(Switch *s, int number) {
    float a = s->yaw * 0.0174533f, ux = sinf(a), uz = cosf(a);
    float sx = uz, sz = -ux, px = s->x + ux * 8.0f, py = s->y, pz = s->z + uz * 8.0f;
    int i;
    if (gim_has_switch(number)) {
        /* Its own model (gimmick_models.c) on the pillar's joint (the joint's place is the port's, above), and its
         * effects, the game's (gim_switch_effects). */
        float push[8], at[4] = {s->x, s->y, s->z, s->yaw};
        for (i = 0; i < 8; ++i) push[i] = s->lit || s->flames >= SW_PER_FLAME * (i + 1) ? 23.0f : 0.0f;
        gim_switch_pose(number, s->spin, s->spin2, push, at);
        gim_switch_effects(&s->fx, at, push, s->lit, 0);
        return;
    }
    box(s->x, py - 22.0f, py + 22.0f, s->z, 22.0f, 22.0f, s->yaw, 0xff505860u, 0xff30363cu);
    for (i = 0; i < 8; ++i) {
        float b = (s->spin + 45.0f * i) * 0.0174533f, r = 50.0f;
        box(px + sx * sinf(b) * r, py + cosf(b) * r - 8.0f, py + cosf(b) * r + 8.0f, pz + sz * sinf(b) * r, 8.0f, 8.0f,
            s->yaw, 0xff8090a0u, 0xff506070u);
    }
    for (i = 0; i < 8; ++i) {
        float b = 45.0f * i * 0.0174533f, r = 108.0f;
        int lit = s->lit || s->flames >= SW_PER_FLAME * (i + 1);
        box(px + sx * sinf(b) * r, py + cosf(b) * r - 9.0f, py + cosf(b) * r + 9.0f, pz + sz * sinf(b) * r, 9.0f, 9.0f,
            s->yaw, lit ? 0xff3050ffu : 0xff202028u, lit ? 0xff2030c0u : 0xff101018u);
    }
}

void m6_draw(void) {
    if (room_now == 124) pillars_pose();
    int e, i;
    for (e = 0; e < 3; ++e) {
        /* A key item (CItemKey): its effect V160; the port's glow (a soft core and sparks) only if that can't start. */
        float core[3], still[3] = {0.0f, 0.0f, 0.0f};
        if (essence_at[e].room != room_now || !item_shown(e)) continue;
        core[0] = essence_at[e].x; core[1] = essence_at[e].y; core[2] = essence_at[e].z;
        if (gim_key_item(core)) continue;   /* CItemKey's V160 */
        core[1] += 70.0f;
        fx_mote(core, still, 70.0f + 12.0f * sinf(spin * 0.15f), 60.0f, 0.05f, 0xffa0f0ffu);
        if (((int)spin % 4) == 0) {
            unsigned int r = fx_random_u32();
            float at[3] = {core[0] + (float)((int)(r & 63) - 32), core[1] - 20.0f, core[2] + (float)((int)(r >> 8 & 63) - 32)};
            float up[3] = {0.0f, 50.0f + (float)(r >> 16 & 31), 0.0f};
            fx_mote(at, up, 24.0f, 4.0f, 0.9f, (r >> 24 & 1) ? 0xffffffffu : 0xff60d0ffu);
        }
    }
    if (room_now == 124 && warrior_done) {
        /* Done: the switches stay on their pillars, gone down with them (still, as baked unlit). */
        for (i = 0; i < 2; ++i) { Switch still = sw[i]; still.x = sw_place[i][0]; still.y = sw_place[i][1] - 300.0f + pillar_rise(i); still.z = sw_place[i][2]; still.yaw = sw_place[i][3]; switch_draw(&still, 100 + i); sw[i].fx = still.fx; }
    }
    if (room_now == 124 && !warrior_done) {
        float feet[16][3];
        int n = enemy_alive_positions(feet, 16);
        for (i = 0; i < 2; ++i) switch_draw(&sw[i], 100 + i);
        if (barrier_on && ((int)spin % 3) == 0) {
            /* The barrier: a purple mist rising off each one. */
            for (i = 0; i < n; ++i) {
                unsigned int r = fx_random_u32();
                float at[3] = {feet[i][0] + (float)((int)(r & 127) - 64), feet[i][1] + 40.0f + (float)(r >> 8 & 127),
                               feet[i][2] + (float)((int)(r >> 16 & 127) - 64)};
                float up[3] = {0.0f, 60.0f, 0.0f};
                fx_mote(at, up, 50.0f, 90.0f, 0.8f, 0x90c040a0u);
            }
        }
    }
}

#include <stdio.h>
void m6_status(char *out, int size) {
    snprintf(out, size, "room=%d got=%u placed=%u wisdom=%d/%d skill=%d warrior=%d barrier=%d sw0=%.0f/%.0f/%d/%.0f sw1=%.0f/%.0f/%d/%.0f",
             room_now, got, placed, wisdom_step, wisdom_door, skill_taken, warrior_done, barrier_on,
             sw[0].charge, sw[0].flames, sw[0].lit, sw[0].lit_left, sw[1].charge, sw[1].flames, sw[1].lit, sw[1].lit_left);
}

void m6_test_got(unsigned int bits) { got = bits & 7u; }
void m6_test_light(void) {   /* tests: both of 124's switches charged and burning, so they light */
    int i;
    if (room_now != 124) return;
    for (i = 0; i < 2; ++i) {
        sw[i].charge = SW_CHARGE; sw[i].wing = 201.0f; sw[i].flames = SW_FLAMES;
        sw[i].lit = 1; sw[i].lit_left = lit_time();
    }
}

int m6_artemis_shown(void) { return room_now == 122 && placed == 7u; }

const char *m6_caption(float *alpha) {
    if (!caption || caption_time <= 0.0f) return 0;
    *alpha = caption_time > 0.5f ? 1.0f : caption_time * 2.0f;
    return caption;
}
