#include "unlocks.h"
#include "arkham_boss.h"

#include "enemy.h"
#include "fx.h"
#include "cloth.h"
#include "motion.h"
#include "swizzle.h"

#include <pspgu.h>
#include <pspgum.h>
#include <pspkernel.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#pragma GCC diagnostic ignored "-Wunused-const-variable"
#include "model_runtime.h"
#include "model_blend.h"
#include "boss_arkham_runtime.h"
#include "boss_arkham_attacks.h"

/* Arkham, class 35 (vtable 0x60a9a0, update 3d1390, alive 3d2220). Frames and distances keep the original 60 Hz /
 * centimetre units; the PS2's 65536-to-a-turn angles are converted where quoted. See docs/ARKHAM_SPEC.md. */
#define PI 3.14159265358979323846f
#define UNITS (2.0f * PI / 65536.0f)
#define MAX_HEALTH 18000.0f           /* DAT_005c1e6c, his health at +0x1c24 */
#define ROUND_TWO 9000.0f             /* group 0 ends here (demo 53); group 1 starts at 0x460ca000 = 9000 */
#define ZONE_RANGE 700.0f             /* FUN_00359b40(700, ...) */
#define BODY_RADIUS 220.0f            /* [estimate] the body's width (mesh x -179..222) */
#define DANTE_RADIUS 40.0f
#define LEGIONS 40                    /* FUN_003d4ca0 counts 0x28 */
#define LEGION_RADIUS 40.0f           /* 3ed200 builds a type-2 sphere with radius40 at +e20. */
#define VTYPE (GU_TEXTURE_32BITF | GU_NORMAL_32BITF | GU_VERTEX_32BITF | GU_INDEX_16BIT | GU_TRANSFORM_3D)

extern unsigned int enemy_ai_random(void);
extern int testroom_frame;

enum { PART_BODY, PART_SHELL, PART_LEGION };
/* The states (+0x1424); state n plays script n, its motions slot n of [3] (the body) and [4] (the shell). */
enum {
    S_IDLE = 0, S_WALK = 1, S_TURN = 2, S_RECOVER = 6, S_RECOVER2 = 7, S_HURT = 10, S_SUMMON = 0x0b, S_ROAR = 0x0c,
    S_RIGHT = 0x0d, S_RIGHT2 = 0x0e, S_FRONT = 0x0f, S_LEFT = 0x10, S_LEFT2 = 0x11, S_GREEN = 0x12, S_GREEN2 = 0x13,
    S_WIDE = 0x14, S_MISSILES_IN = 0x15, S_MISSILES = 0x16, S_ROUND = 0x30, S_DEATH = 0x31
};
static const signed char state_motion[0x19] = {
    0, 1, 1, 2, 3, 4, 20, 21, 0, 0, 0, 30, 10, 34, 35, 31, 32, 33, 36, 36, 38, 39, 40, 39, 40
};

typedef struct { float m[3][3], p[3]; } Transform;
typedef struct { float u, v, nx, ny, nz, x, y, z; } Vertex;
/* A Legion (CEm033, update FUN_003e9cd0): state +0xefd and its step +5 (+6 in 4), clock +0xec4, speed +0xedc, fall +0xee0,
 * its heading's unit vector +0x60, the bob's angle +0xefa, which lunge (+0xf01), its contact used this state. */
typedef struct { int on, state, step, step2, high, touched; float pos[3], yaw, life, clock, speed, fall, dir[3], bob; } Legion;
typedef struct { int on; float pos[3], vel[3], life; } Missile;

static struct {
    int active, dying, state, step, phase, round, hit_done, landed, landed_heavy, tick;
    float pos[3], yaw, hp, timer, frame, shell_frame, floor_y, dante[3];
    float zone[5];                    /* +0x1cbc front, +0x1cc0 back, +0x1cc4 left, +0x1cc8 right, +0x1ccc away */
    float summon_clock, hurt_since, landed_x, landed_z, landed_damage;
    int body_motion, shell_motion, landed_kind, holding, hold_new, hold_end;
    float hold_grace, hold_drain, hold_total;
    Legion legions[LEGIONS];
    Missile missiles[8];
} ak;

static int body_ids[51], shell_ids[51];
static Vertex *vertices[ARKHAM_PART_COUNT];
static unsigned short *indices[ARKHAM_PART_COUNT];
static void *textures[ARKHAM_TEXTURE_COUNT];
static Transform body_pose[40], shell_pose[12], legion_pose[8];
static char trace_path[320];
static int trace_on, boss_difficulty = 1;
static int (*floor_fn)(float x, float y, float z, float *out);

void arkham_boss_set_difficulty(int difficulty) { boss_difficulty = difficulty; }
void arkham_boss_set_floor(int (*fn)(float x, float y, float z, float *out)) { floor_fn = fn; }

static float wrap_angle(float a) { while (a > PI) a -= 2.0f * PI; while (a < -PI) a += 2.0f * PI; return a; }
static float unit_random(void) { return (float)enemy_ai_random() * 2.3283064e-10f; }
static float flat(const float a[3], const float b[3]) { float dx = a[0] - b[0], dz = a[2] - b[2]; return sqrtf(dx * dx + dz * dz); }
static float angle_to(const float at[3]) { return atan2f(at[0] - ak.pos[0], at[2] - ak.pos[2]); }
static int legion_count(void) { int i, n = 0; for (i = 0; i < LEGIONS; ++i) n += ak.legions[i].on; return n; }
static void trace(const char *event) {
    FILE *f;
    if (!trace_on) return;
    f = fopen(trace_path, "a");
    if (!f) return;
    fprintf(f, "t=%d f=%d %s state=%#x phase=%d round=%d frame=%.1f hp=%.0f zones=%.0f,%.0f,%.0f,%.0f,%.0f d=%.0f legions=%d damage=%.0f kind=%d held=%d drained=%.0f\n",
            ak.tick, testroom_frame, event, ak.state, ak.phase, ak.round, ak.frame, ak.hp, ak.zone[0], ak.zone[1],
            ak.zone[2], ak.zone[3], ak.zone[4], flat(ak.pos, ak.dante), legion_count(),ak.landed_damage,ak.landed_kind,ak.holding,ak.hold_total);
    fclose(f);
}
void arkham_boss_trace(const char *path) {
    trace_on = path && *path;
    if (trace_on) snprintf(trace_path, sizeof(trace_path), "%s", path);
}

/* ---- The decision (FUN_003d3ae0 and FUN_003d7930), rank by difficulty 0 ---------------------------------- */
/* DAT_005c22d0 [phase] for variant 0: front 40 30 20, back 50 40 30, left 50 40 30, right 50 40 30, away 200 150 120 */
static const float zone_limit[5][3] = {{40, 30, 20}, {50, 40, 30}, {50, 40, 30}, {50, 40, 30}, {200, 150, 120}};
static const float chance_green[3] = {0, 30, 50};       /* 0x5c25c0: -> 0x12 */
static const float chance_missiles[3] = {0, 5, 8};      /* 0x5c2620: -> 0x15 */
static const float chance_roar[3] = {20, 30, 40};       /* 0x5c25f0: away -> 0xc */
static const float chance_far_missiles[3] = {0, 15, 20}; /* 0x5c2650: away -> 0x15 */
static const float summon_damage[3] = {2000, 1800, 1600}; /* 0x5c2270: damage since the last summon -> 0xb */
/* +0x15e4, the Legions' clock, reloaded by FUN_003d7dc0 from 0x5c2390 [variant 0, by phase]: 3000 / 2700 / 2400 */
static const float summon_clock[3] = {3000.0f, 2700.0f, 2400.0f};

/* Which of his four sides (FUN_00359b40: within 700, a sector) Dante is on: 0 front (40 deg), 1 back (100 deg),
 * 2 left (110 deg about +75), 3 right (110 deg about -75), or 4 none. */
static int dante_zone(void) {
    float d = flat(ak.pos, ak.dante), a;
    if (d > ZONE_RANGE) return 4;
    a = wrap_angle(angle_to(ak.dante) - ak.yaw);
    if (fabsf(a) <= 0x1c72 * UNITS * 0.5f) return 0;
    if (fabsf(wrap_angle(a - PI)) <= 0x471c * UNITS * 0.5f) return 1;
    if (fabsf(wrap_angle(a - 0x3555 * UNITS)) <= 0x4e39 * UNITS * 0.5f) return 2;
    if (fabsf(wrap_angle(a + 0x3554 * UNITS)) <= 0x4e39 * UNITS * 0.5f) return 3;
    return 4;
}
static void set_state(int state);
static void mouth_point(float out[3]);
static void start_grab(void) {
    ak.holding=1;ak.hold_new=1;ak.hold_grace=60;set_state(S_GREEN2);trace("grab_start");
}
static void release_grab(void) {
    if(ak.holding){ak.holding=0;ak.hold_end=1;trace("grab_release");}
}
static void decide(float f) {
    int z = dante_zone(), i, p = ak.phase;
    /* The timers fill while Dante is on that side, and empty when he isn't */
    for (i = 0; i < 4; ++i) {
        if (i == z) { if (ak.zone[i] < 1000.0f) ak.zone[i] += f; }
        else if (ak.zone[i] > 0.0f) ak.zone[i] = fmaxf(0.0f, ak.zone[i] - f);
    }
    if (z == 4) { if (ak.zone[4] < 1000.0f) ak.zone[4] += f; }
    else ak.zone[4] = fmaxf(0.0f, ak.zone[4] - f);
    /* Legions: their clock (+0x15e4), or the damage taken since the last call (+0x1cb4 - +0x1c24) */
    ak.summon_clock -= f;
    if (ak.summon_clock < 0.0f || ak.hurt_since > summon_damage[p]) { set_state(S_SUMMON); return; }
    if (z != 4) {
        int pick = -1;
        if (ak.zone[0] > zone_limit[0][p]) { pick = S_FRONT; ak.zone[0] = 0.0f; }
        else if (ak.zone[3] > zone_limit[3][p]) { pick = p ? S_RIGHT2 : S_RIGHT; ak.zone[3] = 0.0f; }
        else if (ak.zone[2] > zone_limit[2][p]) { pick = p ? S_LEFT2 : S_LEFT; ak.zone[2] = 0.0f; }
        else if (ak.zone[1] > zone_limit[1][p]) { pick = S_TURN; ak.zone[1] = 0.0f; }
        if (pick < 0) return;
        if (unit_random() * 100.0f < chance_green[p]) pick = S_GREEN;
        if (unit_random() * 100.0f < chance_missiles[p]) pick = S_MISSILES_IN;
        set_state(pick);
    } else if (ak.zone[4] > zone_limit[4][p]) {
        int pick = -1;
        if (unit_random() * 100.0f < chance_roar[p]) pick = S_ROAR;
        if (unit_random() * 100.0f < chance_far_missiles[p]) pick = S_MISSILES_IN;
        ak.zone[4] = 0.0f;
        if (pick >= 0) set_state(pick);
    }
}

/* ---- Motions ---------------------------------------------------------------------------------------------- */
static int motion_end(int id) { const Motion *m = motion_get(id); return m ? (int)m->end_frame : 0; }
static void set_state(int state) {
    int slot = state >= 0 && state < 0x19 ? state_motion[state] : 0;
    if(ak.holding && state!=S_GREEN2)release_grab();
    ak.state = state;
    ak.step = 0;
    ak.timer = 0.0f;
    ak.frame = ak.shell_frame = 0.0f;
    ak.hit_done = 0;
    if (state == S_DEATH) slot = 11;
    if (body_ids[slot] >= 0) ak.body_motion = body_ids[slot];
    ak.shell_motion = shell_ids[slot] >= 0 ? shell_ids[slot] : shell_ids[0];
    trace("state");
}
static int done(void) {
    int end = motion_end(ak.shell_motion);
    return ak.shell_frame >= (float)end;
}
/* FUN_003d7cc0: what follows each state when its script ends */
static void next_state(void) {
    switch (ak.state) {
    case S_RECOVER: set_state(S_RECOVER2); break;
    case S_RECOVER2: set_state(S_IDLE); break;
    case S_GREEN: set_state(S_IDLE); break;
    case S_GREEN2: set_state(S_WIDE); break;
    case S_MISSILES_IN: set_state(S_MISSILES); break;
    case S_MISSILES: set_state(S_RECOVER); break;
    default: set_state(S_IDLE); break;
    }
}

/* ---- His blows -------------------------------------------------------------------------------------------- */
static void land(const ArkhamAttack *attack) {
    if (ak.landed) return;
    ak.landed = 1;
    ak.landed_x = ak.pos[0]; ak.landed_z = ak.pos[2];
    ak.landed_damage = attack->damage;
    ak.landed_kind = attack->kind;
    ak.landed_heavy = attack->kind!=0 || attack->reaction>=500;
    trace("landed");
}
/* The 700-unit side test remains a collision stand-in. Native handlers 3d6710/6830/6950
 * consume shell window values4/5/6 and select records2/3/4; scripts do not need op6. */
static void sweep(int zone, float at, int record) {
    if (ak.hit_done || ak.frame < at) return;
    ak.hit_done = 1;
    if (dante_zone() == zone) land(&arkham_attacks[record]);
}
static void fire_missiles(void) {
    int i, n = 0;
    for (i = 0; i < 8 && n < 3; ++i) if (!ak.missiles[i].on) {
        Missile *m = &ak.missiles[i];
        float a = ak.yaw + (n - 1) * 0.7f;
        m->on = 1; m->life = 300.0f;
        m->pos[0] = ak.pos[0] + sinf(a) * 200.0f; m->pos[1] = ak.pos[1] + 300.0f; m->pos[2] = ak.pos[2] + cosf(a) * 200.0f;
        m->vel[0] = sinf(a) * 6.0f; m->vel[1] = 8.0f; m->vel[2] = cosf(a) * 6.0f;
        ++n;
    }
}
/* ---- The Legions' AI (FUN_003e9cd0 and its eleven handlers, 3ebad0-3ece50). Their height is 110 over the floor;
 * the arena's bounds 500-4500 in x and z (a step out sets +0xf0b: 9, back up from below). Each frame: +0xee4 the
 * distance to Dante (3ea460: over 500 in 0 / 2 sets +0xf0c: 3, the dash); an interrupt flag picks its state
 * (3ea6f0), else a state done (+0xf05) picks the next (3ea900 -> 3ea9c0: a third each 0, 2, or 4 while fewer than
 * 0x5c2200's attackers for the phase, else 2). Not kept: Arkham's formation (state 1 / 5, his +0x1ce1 / +0x1ce2
 * commands, 3ea4f0), the walls' test 3ea3f0, and the hits' knock-backs 6-8 (a blow kills: 10). */
#define LEGION_Y 110.0f
static const unsigned char legion_attackers[9] = {5, 7, 10, 5, 10, 12, 10, 15, 17};   /* 0x5c2200 by phase x 3 */
static float approach(float v, float to, float rate) { return v < to ? fminf(to, v + rate) : fmaxf(to, v - rate); }   /* FUN_0035a4a0 */
static float legion_facing(const Legion *l) { return atan2f(ak.dante[0] - l->pos[0], ak.dante[2] - l->pos[2]); }
static void legion_dir(Legion *l, float yaw, float pitch) {   /* (0, 0, 1) turned by pitch about X, then yaw */
    l->dir[0] = sinf(yaw) * cosf(pitch); l->dir[1] = -sinf(pitch); l->dir[2] = cosf(yaw) * cosf(pitch);
}
static int legion_attacking(void) { int i, n = 0; for (i = 0; i < LEGIONS; ++i) n += ak.legions[i].on && ak.legions[i].state == 4; return n; }
static void legion_set(Legion *l, int state, float clock) { l->state = state; l->step = l->step2 = 0; l->clock = clock; l->touched = 0; }
static void legion_attack(Legion *l) {   /* 3eade0 -> 3eb060: a lunge, 30 frames to wind up */
    float yaw = legion_facing(l) + ((float)(int)(unit_random() * 10.0f) - 5.0f) * PI / 180.0f;
    legion_set(l, 4, 30.0f);
    l->high = unit_random() < 0.5f;   /* +0xf01: which lunge [the condition isn't read: a coin] */
    legion_dir(l, yaw, l->high ? -0.873f : -0.349f);   /* 50 or 20 degrees up */
    l->speed = l->high ? 5.0f : 3.0f;
    l->fall = 0.0f;
    l->yaw = yaw;
}
static void legion_next(Legion *l) {   /* 3ea900 / 3ea9c0 */
    int pick = (int)(unit_random() * 3.0f);
    if (pick == 0) legion_set(l, 0, 60.0f);
    else if (pick == 1 || legion_attacking() >= legion_attackers[(ak.phase >= 0 && ak.phase < 3 ? ak.phase : 0) * 3]   /* variant 0 */) legion_set(l, 2, 120.0f);
    else legion_attack(l);
}
static void legion_emerge(Legion *l, int near_dante) {   /* 3eb730: from below the floor, 60 frames up */
    legion_set(l, 9, unit_random() * 60.0f);
    if (near_dante) { l->pos[0] = ak.dante[0] + unit_random() * 600.0f - 300.0f; l->pos[2] = ak.dante[2] + unit_random() * 600.0f - 300.0f; }
    l->pos[1] = ak.floor_y - 200.0f;
}
static void summon(int count) {
    int i, n = 0;
    for (i = 0; i < LEGIONS && n < count; ++i) if (!ak.legions[i].on) {
        Legion *l = &ak.legions[i];
        float a = unit_random() * 2.0f * PI;
        memset(l, 0, sizeof *l);
        l->on = 1;
        l->pos[0] = ak.pos[0] + sinf(a) * 300.0f; l->pos[2] = ak.pos[2] + cosf(a) * 300.0f;
        l->yaw = a;
        legion_emerge(l, 0);   /* [inferred: the summon's own object, 4e9bd0, isn't read] */
        ++n;
    }
}
static int legion_move(Legion *l, float dx, float dz) {   /* a step inside 500-4500, else 1 (+0xf0b) */
    float x = l->pos[0] + dx, z = l->pos[2] + dz;
    int out = 0;
    if (x <= 500.0f || x >= 4500.0f) out = 1; else l->pos[0] = x;
    if (z <= 500.0f || z >= 4500.0f) out = 1; else l->pos[2] = z;
    return out;
}
static void legion_update(Legion *l, float f) {
    float d = flat(l->pos, ak.dante), y = l->pos[1] - ak.floor_y;
    int done = 0, out = 0;
    l->life += f;
    if ((l->state == 0 || l->state == 2) && d > 500.0f) {   /* +0xf0c: the dash, 3eabf0 (15 a frame, 40 frames, +-5 degrees) */
        float yaw = legion_facing(l) + ((float)(int)(unit_random() * 10.0f) - 5.0f) * PI / 180.0f;
        legion_set(l, 3, 40.0f);
        l->yaw = yaw; legion_dir(l, yaw, 0.0f); l->speed = 15.0f;
    }
    switch (l->state) {
    case 0:   /* 3ebad0: hover facing him, 60 frames */
        y = LEGION_Y; l->yaw = legion_facing(l);
        if ((l->clock -= f) < 0.0f) done = 1;
        break;
    case 2:   /* 3ebf50: sideways at 3 a frame, 120 frames */
        y = LEGION_Y; l->yaw = legion_facing(l) + PI * 0.5f;
        out = legion_move(l, sinf(l->yaw) * 3.0f * f, cosf(l->yaw) * 3.0f * f);
        if (!out && (l->clock -= f) < 0.0f) done = 1;
        break;
    case 3:   /* 3ec230: the dash, until within 200 */
        y = LEGION_Y;
        out = legion_move(l, l->dir[0] * l->speed * f, l->dir[2] * l->speed * f);
        if (!out && ((l->clock -= f) < 0.0f || d < 200.0f)) done = 1;
        break;
    case 4:   /* 3ec460: wind up, then the lunge: speed to 15 (or 18), falling 0.5 (0.4) a frame more, done back at 110 */
        if (l->step == 0) { if ((l->clock -= f) < 0.0f) { l->step = 1; l->clock = 25.0f; l->step2 = 0; } }
        else {
            float s;
            l->speed = approach(l->speed, l->high ? 18.0f : 15.0f, f * (l->high ? 5.0f : 3.0f));
            s = fminf(l->speed * l->speed, l->high ? 18.0f : 15.0f);
            y += f * (l->dir[1] * s + l->fall);
            l->fall -= f * (l->high ? 0.4f : 0.5f);
            out = legion_move(l, l->dir[0] * s * f, l->dir[2] * s * f);
            if (!out) {
                if (l->step2 == 1) { if (y <= LEGION_Y) done = 1; }
                else if ((l->clock -= f) < 0.0f) l->step2 = 1;
            }
        }
        break;
    case 9:   /* 3ece50: wait, then up 5.17 a frame for 60 frames */
        if (l->step == 0) { if ((l->clock -= f) < 0.0f) { l->step = 1; l->clock = 60.0f; } }
        else {
            y += 5.1666665f * f;
            if ((l->clock -= f) < 0.0f) done = 1;
        }
        break;
    case 10:   /* 3ecca0: a few frames, its burst (V0x397), gone 5 frames later */
        if ((l->clock -= f) < 0.0f) {
            if (l->step == 0) { l->step = 1; l->clock = 5.0f; fx_explosion(l->pos); }
            else { l->on = 0; return; }
        }
        break;
    }
    if (l->state != 0 && l->state != 2) l->bob = 0.0f;
    else l->bob += 5.625f * PI / 180.0f * f;   /* +0xefa: y = base + 30 sin while in 0 / 2 */
    l->pos[1] = ak.floor_y + y;
    if (out) legion_emerge(l, 1);
    else if (done) legion_next(l);
    if (l->state == 4 && l->step) l->yaw = atan2f(l->dir[0], l->dir[2]);
    /* Its collision set (3ed200): record 0 of 0x5db9d0 (300, reaction 100, light) on a 40 sphere, always on but in
     * 10; here it lands once a state [inferred: the collider's repeat]. */
    if (l->state != 10 && !l->touched && l->pos[1] > ak.floor_y &&
        d < LEGION_RADIUS + DANTE_RADIUS && fabsf(ak.dante[1] + 100.0f - (l->pos[1] + 30.0f * sinf(l->bob))) < 150.0f) {
        l->touched = 1;
        land(&arkham_legion_attack);
    }
}static void shells_update(float f) {
    int i;
    for (i = 0; i < 8; ++i) {
        Missile *m = &ak.missiles[i];
        float to[3], d;
        if (!m->on) continue;
        if ((m->life -= f) <= 0.0f) { m->on = 0; continue; }
        to[0] = ak.dante[0] - m->pos[0]; to[1] = ak.dante[1] + 100.0f - m->pos[1]; to[2] = ak.dante[2] - m->pos[2];
        d = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
        if (d > 1.0f && m->life < 270.0f) {
            int k;
            for (k = 0; k < 3; ++k) m->vel[k] += (to[k] / d * 14.0f - m->vel[k]) * fminf(1.0f, 0.05f * f);
        }
        m->pos[0] += m->vel[0] * f; m->pos[1] += m->vel[1] * f; m->pos[2] += m->vel[2] * f;
        if (d < 60.0f + DANTE_RADIUS) { fx_explosion(m->pos); land(&arkham_attacks[5]); m->on = 0; }   /* record 5: 1500, reaction 1000 */
    }
    for (i = 0; i < LEGIONS; ++i) if (ak.legions[i].on) legion_update(&ak.legions[i], f);
}
void arkham_boss_strike(float x, float y, float z, float yaw, float reach) {
    int i;
    for (i = 0; i < LEGIONS; ++i) {
        Legion *l = &ak.legions[i];
        float dx = l->pos[0] - x, dz = l->pos[2] - z, d = sqrtf(dx * dx + dz * dz), dy = l->pos[1] - y;
        if (!l->on || l->state == 10 || d > reach + LEGION_RADIUS || dy < -150.0f || dy > 300.0f) continue;
        if (d > 1.0f && (dx * sinf(yaw) + dz * cosf(yaw)) / d < 0.2f) continue;
        fx_hit_spark(l->pos);
        legion_set(l, 10, (float)(int)(unit_random() * 5.0f));   /* +0xf07 -> 10 (3eb5f0) */
        trace("legion down");
    }
}

static void ai_step(float f) {
    ak.timer += f;
    switch (ak.state) {
    case S_IDLE: case S_WALK:
        decide(f);
        break;
    case S_TURN:
        /* 2: round to face Dante (0x42f00000: 120 frames) [the turn rate is an estimate] */
        { float d = wrap_angle(angle_to(ak.dante) - ak.yaw), r = 0x200 * UNITS * f; ak.yaw = wrap_angle(ak.yaw + fmaxf(-r, fminf(r, d))); }
        if (ak.timer > 120.0f) set_state(S_IDLE);
        break;
    case S_FRONT: sweep(0, arkham_side_events[0], 2); if (done()) next_state(); break;     /* 0xf: script 0:15, motion 31 */
    case S_RIGHT: sweep(3, 105.0f, 0); if (done()) next_state(); break;    /* 0xd: 0:13, motion 34, record 0 */
    case S_RIGHT2: sweep(3, 40.0f, 1); if (done()) next_state(); break;    /* 0xe: 0:14, motion 35, record 1 */
    case S_LEFT: sweep(2, arkham_side_events[1], 3); if (done()) next_state(); break;     /* 0x10: 0:16, motion 32 */
    case S_LEFT2: sweep(2, arkham_side_events[2], 4); if (done()) next_state(); break;     /* 0x11: 0:17, motion 33 */
    case S_GREEN: { /* 3d6a70: grab near shell bone9 until event(0,0)=7, motion frame40. */
        float mouth[3],dx,dy,dz;
        mouth_point(mouth);dx=ak.dante[0]-mouth[0];dy=ak.dante[1]-mouth[1];dz=ak.dante[2]-mouth[2];
        if(ak.frame<arkham_side_events[3] && sqrtf(dx*dx+dy*dy+dz*dz)<arkham_hold_range[ak.phase])start_grab();
        else if(done())next_state();
        break;
    }
    case S_GREEN2: /* 3d6c70: sixty-frame hold, then continuous phase-dependent HP drain. */
        if(!ak.holding){set_state(S_WIDE);break;}
        if(ak.step==0){ak.hold_grace=60;ak.step=1;}
        if(ak.step==1){if((ak.hold_grace-=f)<0)ak.step=2;}
        else {float drain=arkham_hold_drain[ak.phase]*f;ak.hold_drain+=drain;ak.hold_total+=drain;}
        break;
    case S_WIDE: /* 3d7090: release animation; no separate 700-damage burst. */
        if(done())next_state();
        break;
    case S_MISSILES:
        /* 0x16 (0:22, motion 40): attack record 5 at 25 and 95: the homing red missiles */
        if (ak.step == 0 && ak.frame >= 25.0f) { fire_missiles(); ak.step = 1; }
        if (ak.step == 1 && ak.frame >= 95.0f) { fire_missiles(); ak.step = 2; }
        if (done()) next_state();
        break;
    case S_SUMMON:
        /* 0xb (0:11, motion 30): the Legions at 90 and 165, FUN_004e9b50's count from 0x5c23b8 [variant 0, by phase]:
         * 4, 5, 5 */
        if (ak.step == 0 && ak.frame >= 90.0f) { summon(ak.phase ? 5 : 4); ak.step = 1; }
        if (ak.step == 1 && ak.frame >= 165.0f) { summon(ak.phase ? 5 : 4); ak.step = 2; }
        if (done()) { ak.summon_clock = summon_clock[ak.phase]; ak.hurt_since = 0.0f; next_state(); }
        break;
    case S_ROUND:
        /* Group 0 down: demo 53, Vergil joins, and group 1 is Arkham again at 9000 (not played: a pause) */
        if (ak.timer > 120.0f) { ak.round = 2; set_state(S_IDLE); }
        break;
    case S_DEATH:
        break;
    default:
        if (done()) next_state();
        break;
    }
}

/* ---- Drawing ---------------------------------------------------------------------------------------------- */
static void identity(Transform *t) { memset(t, 0, sizeof(*t)); t->m[0][0] = t->m[1][1] = t->m[2][2] = 1.0f; }
static void multiply(Transform *out, const Transform *a, const Transform *b) {
    Transform t;
    int i, j;
    for (i = 0; i < 3; ++i) {
        t.p[i] = a->p[i];
        for (j = 0; j < 3; ++j) {
            t.m[i][j] = a->m[i][0] * b->m[0][j] + a->m[i][1] * b->m[1][j] + a->m[i][2] * b->m[2][j];
            t.p[i] += a->m[i][j] * b->p[j];
        }
    }
    *out = t;
}
static void euler(Transform *t, float x, float y, float z) {
    float cx = cosf(x), sx = sinf(x), cy = cosf(y), sy = sinf(y), cz = cosf(z), sz = sinf(z);
    identity(t);
    t->m[0][0] = cz * cy; t->m[0][1] = cz * sy * sx - sz * cx; t->m[0][2] = cz * sy * cx + sz * sx;
    t->m[1][0] = sz * cy; t->m[1][1] = sz * sy * sx + cz * cx; t->m[1][2] = sz * sy * cx - cz * sx;
    t->m[2][0] = -sy;     t->m[2][1] = cy * sx;              t->m[2][2] = cy * cx;
}
static void build(const ArkhamMesh *mesh, int motion, float frame, Transform *out) {
    static MotionSample s;
    int i, k, have = motion >= 0;
    if (have) motion_sample(motion_get(motion), frame, &s);
    for (i = 0; i < mesh->bone_count; ++i) {
        float r[3] = {0.0f, 0.0f, 0.0f}, p[3] = {mesh->local[i].x, mesh->local[i].y, mesh->local[i].z};
        Transform local;
        for (k = 0; k < 3 && have; ++k) {
            if (s.has_rot[i][k]) r[k] = s.rot[i][k];
            if (s.has_trans[i][k]) p[k] = s.trans[i][k];
        }
        if (i == 0) { p[0] = 0.0f; p[2] = 0.0f; }
        euler(&local, r[0], r[1], r[2]);
        memcpy(local.p, p, sizeof(p));
        if (mesh->parents[i] < 0) out[i] = local;
        else multiply(&out[i], &out[mesh->parents[i]], &local);
    }
}
/* Shell bone pointers start at +64c, so +670 is bone9. 3d6f00 holds Dante at its world point. */
static void mouth_point(float out[3]) {
    float x,z,c=cosf(ak.yaw),s=sinf(ak.yaw);
    build(&arkham_parts[PART_SHELL],ak.shell_motion,ak.shell_frame,shell_pose);
    x=shell_pose[9].p[0];z=shell_pose[9].p[2];
    out[0]=ak.pos[0]+c*x+s*z;out[1]=ak.pos[1]+shell_pose[9].p[1];out[2]=ak.pos[2]-s*x+c*z;
}
int arkham_boss_held_position(float out[3],float *yaw) {
    float c=cosf(ak.yaw),s=sinf(ak.yaw);
    if(!ak.holding)return 0;
    mouth_point(out);out[0]+=c*100-s*110;out[1]-=80;out[2]+=-s*100-c*110;
    *yaw=ak.yaw+PI;return 1;
}
static void skin_part(int part, const Transform *bones) {
    const ArkhamMesh *m = &arkham_parts[part];
    int i, j, k;
    for (i = 0; i < m->vertices; ++i) {
        Vertex *v = &vertices[part][i];
        float p[3] = {0.0f, 0.0f, 0.0f}, n[3] = {0.0f, 0.0f, 0.0f};
        for (j = 0; j < 3; ++j) {
            int b = m->bones[i][j], w = m->weights[i][j];
            const Transform *t;
            float src[3], ns[3], weight;
            if (!w) continue;
            if (b >= m->bone_count) b = 0;
            t = &bones[b];
            weight = (float)w / 31.0f;
            src[0] = m->positions[i].x - m->rest[b].x; src[1] = m->positions[i].y - m->rest[b].y; src[2] = m->positions[i].z - m->rest[b].z;
            ns[0] = m->normals[i].x; ns[1] = m->normals[i].y; ns[2] = m->normals[i].z;
            for (k = 0; k < 3; ++k) {
                p[k] += (t->p[k] + t->m[k][0] * src[0] + t->m[k][1] * src[1] + t->m[k][2] * src[2]) * weight;
                n[k] += (t->m[k][0] * ns[0] + t->m[k][1] * ns[1] + t->m[k][2] * ns[2]) * weight;
            }
        }
        v->x = p[0]; v->y = p[1]; v->z = p[2]; v->nx = n[0]; v->ny = n[1]; v->nz = n[2];
    }
    sceKernelDcacheWritebackRange(vertices[part], sizeof(Vertex) * m->vertices);
}
static void draw_part(int part) {
    const ArkhamMesh *m = &arkham_parts[part];
    int i, bound = -1, pass, was = sceGuGetStatus(GU_BLEND);
    int lit = sceGuGetStatus(GU_LIGHTING), fog = sceGuGetStatus(GU_FOG);
    unsigned int flags = 0;   /* the last object's (model_object_flags) */
    /* Opaque objects first, then the ones that blend (their MOD byte 8: the body's glowing seams are additive). */
    for (pass = 0; pass < 2; ++pass) {
        for (i = 0; i < m->objects_count; ++i) {
            const Dmc3ModelObject *o = &m->objects[i];
            if (((o->blend & MODEL_BLEND_MODE) != 0) != pass) continue;
            if ((int)o->texture != bound) {
                const Dmc3Texture *t;
                bound = (int)o->texture;
                if (bound >= ARKHAM_TEXTURE_COUNT) bound = 0;
                t = &arkham_textures[bound];
                sceGuClutLoad(32, arkham_palettes[bound]);
                sceGuTexImage(0, t->width, t->height, t->width, textures[bound]);
                sceGuTexFlush();
            }
            if (pass) model_object_blend(o->blend, was);
            model_object_flags(o->blend, flags, lit, fog);
            flags = o->blend;
            sceGumDrawArray(GU_TRIANGLES, VTYPE, (int)o->index_count, indices[part] + o->index_start, vertices[part]);
        }
    }
    model_object_flags(0, flags, lit, fog);
    model_object_blend(0, was);
}
static void place(const float at[3], float yaw) {
    ScePspFVector3 p = {at[0], at[1], at[2]};
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumTranslate(&p);
    sceGumRotateY(yaw);
}
void arkham_boss_draw(void) {
    int i;
    if (!ak.active) return;
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_LIGHTING);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuColor(ak.state == S_GREEN || ak.state == S_GREEN2 || ak.state == S_WIDE ? 0xff80ff80u : 0xffffffffu);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
    sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
    sceGuTexMode(GU_PSM_T8, 0, 0, 1);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
    if (!(ak.dying && ak.timer > 240.0f)) {
        build(&arkham_parts[PART_BODY], ak.body_motion, ak.frame, body_pose);
        build(&arkham_parts[PART_SHELL], ak.shell_motion, ak.shell_frame, shell_pose);
        skin_part(PART_BODY, body_pose);
        skin_part(PART_SHELL, shell_pose);
        if (trace_on && (ak.tick % 120) == 1) {
            char line[200];
            snprintf(line, sizeof(line), "draw b0=%.0f,%.0f,%.0f b900=%.0f,%.0f,%.0f s0=%.0f,%.0f,%.0f motions=%d,%d pos=%.0f,%.0f,%.0f",
                     vertices[0][0].x, vertices[0][0].y, vertices[0][0].z, vertices[0][900].x, vertices[0][900].y, vertices[0][900].z,
                     vertices[1][0].x, vertices[1][0].y, vertices[1][0].z, ak.body_motion, ak.shell_motion, ak.pos[0], ak.pos[1], ak.pos[2]);
            trace(line);
        }
        place(ak.pos, ak.yaw);
        draw_part(PART_BODY);
        draw_part(PART_SHELL);
    }
    sceGuColor(0xffffffffu);
    for (i = 0; i < LEGIONS; ++i) if (ak.legions[i].on) {
        float at[3] = {ak.legions[i].pos[0], ak.legions[i].pos[1] + 30.0f * sinf(ak.legions[i].bob), ak.legions[i].pos[2]};
        place(at, ak.legions[i].yaw);
        draw_part(PART_LEGION);
    }
    for (i = 0; i < 8; ++i) if (ak.missiles[i].on && (ak.tick & 1)) fx_hit_spark(ak.missiles[i].pos);
    sceGuDisable(GU_ALPHA_TEST);
}

/* ---- Being hit ------------------------------------------------------------------------------------------ */
int arkham_boss_attack_landed(float *from_x, float *from_z, int *heavy, float *damage) {
    if (!ak.landed) return 0;
    ak.landed = 0;
    *from_x = ak.landed_x; *from_z = ak.landed_z; *heavy = ak.landed_heavy; *damage = ak.landed_damage;
    return 1;
}
int arkham_boss_hit(int kind, float from_x, float from_z, int mortal) {
    float at[3], damage;
    (void)from_x; (void)from_z;
    if (!ak.active || ak.dying || ak.state == S_ROUND) return 0;
    arkham_boss_target_position(at);
    fx_hit_spark(at);
    damage = kind == HIT_PISTOL ? difficulty_blow(2.0f) : enemy_blow_damage(kind) * 1.1f;   /* by the difficulty (unlocks.h) */
    damage = enemy_scale_gun_hit(damage);
    if (!mortal) damage = 0.0f;
    ak.hp = fmaxf(0.0f, ak.hp - damage);
    ak.hurt_since += damage;
    /* The native hold ends on a cap contact flag or loss of the player's held actor.
     * A damaging rescue hit supplies the contact signal until full cap flags are wired. */
    if(ak.holding && damage>0){release_grab();set_state(S_WIDE);}
    /* FUN_003d4540: the phase byte follows his health */
    ak.phase = ak.hp > 9000.0f ? 0 : ak.hp > 3000.0f ? 1 : 2;
    trace("hit");
    if (ak.round == 1 && ak.hp <= ROUND_TWO) {
        ak.hp = ROUND_TWO;
        memset(ak.legions, 0, sizeof(ak.legions));
        set_state(S_ROUND);
        return 0;
    }
    if (ak.hp <= 0.0f) {
        ak.dying = 1;
        memset(ak.legions, 0, sizeof(ak.legions));
        memset(ak.missiles, 0, sizeof(ak.missiles));
        set_state(S_DEATH);
        return 1;
    }
    return 0;
}

/* ---- Frame -------------------------------------------------------------------------------------------- */
void arkham_boss_update(float frames, float px, float py, float pz, int attacks) {
    const Motion *m;
    if (!ak.active) return;
    ++ak.tick;
    ak.dante[0] = px; ak.dante[1] = py; ak.dante[2] = pz;
    if (!ak.dying && attacks) ai_step(frames);
    else if (ak.dying) ak.timer += frames;
    ak.frame += frames;
    ak.shell_frame += frames;
    if ((m = motion_get(ak.body_motion)) && ak.frame >= m->end_frame)
        ak.frame = m->looping || ak.state <= S_WALK ? motion_wrap(m, ak.frame) : m->end_frame;
    if ((m = motion_get(ak.shell_motion)) && ak.shell_frame >= m->end_frame && (m->looping || ak.state <= S_WALK))
        ak.shell_frame = motion_wrap(m, ak.shell_frame);
    if(ak.state==S_GREEN2 && ak.holding) {
        if((m=motion_get(ak.shell_motion)) && m->end_frame>m->loop_start)
            while(ak.shell_frame>m->end_frame)ak.shell_frame-=m->end_frame-m->loop_start;
    }
    if (!ak.dying) shells_update(frames);
    if (trace_on && (ak.tick % 60) == 0) trace("tick");
}
static int load_data(void);   /* the model's buffers, made at the first spawn (below) */
void arkham_boss_spawn(float x, float y, float z) {
    if (!load_data()) return;   /* its model's buffers, first time (load_data) */
    memset(&ak, 0, sizeof(ak));
    ak.active = 1;
    ak.round = 1;
    /* His model hangs from its origin (y -730 to 663): the origin rides that far over the floor [inferred] */
    ak.pos[0] = x; ak.floor_y = y; ak.pos[1] = y + 730.0f; ak.pos[2] = z;
    ak.yaw = 0.0f;
    ak.hp = MAX_HEALTH;
    ak.summon_clock = summon_clock[ak.phase];
    ak.body_motion = ak.shell_motion = -1;
    set_state(S_IDLE);
    trace("spawn");
}
/* Holy Water (FUN_002f22c0): x column 7 of 0x5c1e40, 30%. */
void arkham_boss_holy_water(float damage) { if (ak.active && !ak.dying) ak.hp = fmaxf(0.0f, ak.hp - damage * 0.30f); }
void arkham_boss_kill(void) { if (ak.active && !ak.dying) { ak.hp = 0.0f; ak.dying = 1; set_state(S_DEATH); } }
int arkham_boss_dying(void) { return ak.dying; }
int arkham_boss_hidden(void) { return 0; }
float arkham_boss_health(void) { return ak.hp; }
float arkham_boss_max_health(void) { return MAX_HEALTH; }
void arkham_boss_position(float out[3]) { memcpy(out, ak.pos, sizeof(ak.pos)); }
void arkham_boss_target_position(float out[3]) {
    /* His near side, at Dante's height: the body is about 4 m across */
    float d = flat(ak.pos, ak.dante), k = d > BODY_RADIUS ? (d - BODY_RADIUS * 0.8f) / d : 0.0f;
    out[0] = ak.pos[0] + (ak.dante[0] - ak.pos[0]) * (1.0f - k);
    out[2] = ak.pos[2] + (ak.dante[2] - ak.pos[2]) * (1.0f - k);
    out[1] = ak.dante[1] + 100.0f;
}
void arkham_boss_push_out(float *x, float *z, float y, float r) {
    float dx, dz, d, min = BODY_RADIUS + r;
    (void)y;
    if (!ak.active || ak.dying) return;
    dx = *x - ak.pos[0]; dz = *z - ak.pos[2];
    d = sqrtf(dx * dx + dz * dz);
    if (d >= min) return;
    if (d < 0.01f) { dx = 0.0f; dz = 1.0f; d = 1.0f; }
    *x = ak.pos[0] + dx / d * min;
    *z = ak.pos[2] + dz / d * min;
}
/* Its model's buffers (skinned vertices, indices, swizzled textures) are made at its first spawn, not at boot, and
 * freed by arkham_boss_data_release when a room is left without it (docs/MEMORY.md): bosses held about 2.7 MB in every mission. */
static int data_ready;
static void free_data(void) {
    int i;
    for (i = 0; i < ARKHAM_PART_COUNT; ++i) { free(vertices[i]); free(indices[i]); vertices[i] = 0; indices[i] = 0; }
    for (i = 0; i < ARKHAM_TEXTURE_COUNT; ++i) { free(textures[i]); textures[i] = 0; }
    data_ready = 0;
}
void arkham_boss_data_release(void) { if (!ak.active) free_data(); }
/* His pack is going (lazy.c): gone from the room, his buffers freed (made again from the pack next load). */
void arkham_boss_drop(void) { ak.active = 0; free_data(); }
static int load_data(void) {
    int i, j;
    if (data_ready) return 1;
    for (i = 0; i < ARKHAM_PART_COUNT; ++i) {
        const ArkhamMesh *m = &arkham_parts[i];
        vertices[i] = memalign(16, sizeof(Vertex) * m->vertices);
        indices[i] = memalign(16, sizeof(unsigned short) * m->indices_count);
        if (!vertices[i] || !indices[i]) { free_data(); return 0; }
        memcpy(indices[i], m->indices, sizeof(unsigned short) * m->indices_count);
        for (j = 0; j < m->vertices; ++j) { vertices[i][j].u = m->uvs[j].u; vertices[i][j].v = m->uvs[j].v; }
    }
    /* The Legion has no motions; its tail (bones 2-6) is a chain (CEm033's +0x9e0, em033_00.clt: gravity -0.08, spring
     * 0.02, max speed 50, stiffness 0.45, axis Z) that rides the root each frame (FUN_00230150), so in every Legion it
     * settles the same way under gravity. Settle it once here and draw them all in that pose. Not shown: the settling
     * as one appears, and the bone FUN_003ed840 pulls (-70 y, -20 z) in its states 4 and 5. */
    build(&arkham_parts[PART_LEGION], -1, 0.0f, legion_pose);
    {
        const ArkhamMesh *m = &arkham_parts[PART_LEGION];
        static ClothJoint joint[8];
        ClothParams params = {-0.08f, 0.02f, 50.0f, 0.45f, 2, 1, 1};
        int step, b;
        for (step = 0; step <= 600; ++step) {
            for (b = 2; b <= 6 && b < m->bone_count; ++b) {
                int p = m->parents[b];
                float rest[3] = {m->local[b].x, m->local[b].y, m->local[b].z};
                const float *pp = p >= 2 ? joint[p].pos : legion_pose[p].p;
                const ClothM3 *pr = p >= 2 ? &joint[p].rot : (const ClothM3 *)legion_pose[p].m;
                if (step == 0) cloth_rest(&joint[b], pp, pr, rest);
                else cloth_step(&joint[b], pp, pr, rest, &params, 0, 0);
            }
        }
        for (b = 2; b <= 6 && b < m->bone_count; ++b) {
            memcpy(legion_pose[b].p, joint[b].pos, sizeof(legion_pose[b].p));
            memcpy(legion_pose[b].m, joint[b].rot.m, sizeof(legion_pose[b].m));
        }
    }
    skin_part(PART_LEGION, legion_pose);
    for (i = 0; i < ARKHAM_TEXTURE_COUNT; ++i) {
        const Dmc3Texture *t = &arkham_textures[i];
        size_t bytes = (size_t)t->width * t->height;
        textures[i] = memalign(16, bytes);
        if (!textures[i]) { free_data(); return 0; }
        memcpy(textures[i], t->rgba, bytes);
        if (!swizzle_texture8(textures[i], t->width, t->height)) { free_data(); return 0; }
    }
    sceKernelDcacheWritebackAll();
    data_ready = 1;
    return 1;
}
int arkham_boss_init(void) {
    int i;
    for (i = 0; i < 51; ++i) {
        char name[8];
        snprintf(name, sizeof(name), "ak%02d", i); body_ids[i] = motion_find(name);
        snprintf(name, sizeof(name), "as%02d", i); shell_ids[i] = motion_find(name);
    }
    if (body_ids[0] < 0 || shell_ids[0] < 0) return 0;
    return 1;
}
int arkham_boss_data_load(void) { return load_data(); }   /* the room load makes it ahead of the spawn (enemy_preload_class) */

int arkham_boss_attack_kind(void){return ak.landed_kind;}
int arkham_boss_take_hold(void){int value=ak.hold_new;ak.hold_new=0;return value;}
float arkham_boss_take_drain(void){float value=ak.hold_drain;ak.hold_drain=0;return value;}
int arkham_boss_take_release(void){int value=ak.hold_end;ak.hold_end=0;return value;}
int arkham_boss_test_state(int state){
    if(!ak.active || state<0 || state>0x18)return 0;
    if(state==S_GREEN2)start_grab();else set_state(state);
    return 1;
}
