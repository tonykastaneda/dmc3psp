#include "unlocks.h"
#include "geryon_boss.h"

#include "enemy.h"
#include "fx.h"
#include "motion.h"
#include "stage.h"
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
#include "boss_geryon_runtime.h"
#include "boss_geryon_windows.h"

/* CEm029 at AI rank 0. Frames and distances keep the original 60 Hz / centimetre units; angles in the PS2's
 * 65536-to-a-turn units are converted where they're quoted. Addresses are SLUS_213.61's; see
 * docs/GERYON_SPEC.md. */
#define PI 3.14159265358979323846f
#define UNITS (2.0f * PI / 65536.0f)
#define MAX_HEALTH 9000.0f            /* DAT_005d6c1c */
#define LEAVE_HEALTH 7200.0f          /* phase 0 leaves the bridge at 80% (carried in DAT_006193ac) */
#define DANTE_RADIUS 40.0f
#define DANTE_LOW 20.0f
#define DANTE_HIGH 160.0f
#define RUN_SPEED 25.0f               /* 4c0fd0 and the gallops: 25 a frame */
#define CHARGE_TIME 65.0f             /* 4c0fd0: 65 frames (30 with flag 0x800, 10 with 0x100) */
#define GALLOP_FAR 1800.0f            /* the gallop's ring (00385530's 0x10 / 0x11) */
#define GALLOP_NEAR 1700.0f
#define GALLOP_WIDE 1900.0f
#define GALLOP_WINDOWS 40             /* +0x973; 4c2d90/4c2fe0 consume and clear window(0,0) */
#define SPHERE_RANGE 800.0f           /* 4c0c50: beyond this from the centre and facing it, the spheres */
#define HIDE_TIME 120.0f              /* 4c1560: hidden this long after the spheres */
#define VTYPE (GU_TEXTURE_32BITF | GU_NORMAL_32BITF | GU_VERTEX_32BITF | GU_INDEX_16BIT | GU_TRANSFORM_3D)

extern unsigned int enemy_ai_random(void);
static float unit_random(void) { return (float)enemy_ai_random() * 2.3283064e-10f; }
extern int testroom_frame;

enum { PART_HORSE, PART_CART, PART_MISSILE, PART_SPHERE, PART_SMALL };
/* Actions (+5): their scripts ([12] horse, [16] cart, bank 0 by action) play motion n for action n, 1-18; 0 plays
 * 0 then 1, 19 (0x13) motion 9 for a frame and 20 (0x14) motion 15. A_DEATH (0x13) is the port's: it plays gh19. */
enum {
    A_IDLE = 0, A_WALK = 1, A_THINK = 3, A_CHARGE = 4, A_TURN_L = 5, A_TURN_R = 6, A_TURN_BACK = 7,
    A_SPHERES = 8, A_HIDE = 9, A_MISSILES = 0x0b, A_SHOCK = 0x0e, A_GALLOP_L = 0x10, A_GALLOP_R = 0x11,
    A_CAST = 0x12, A_DEATH = 0x13, A_SHOCK_START = 0x0d, A_FLINCH = 0x14
};
#define STUN_FULL 800.0f     /* param block 0x5d6bf0 +0x30 */
#define FLINCH_FULL 500.0f   /* +0x34 */
/* What the port's states are doing (the PS2 keeps this in the action and its sub-step +6). */
enum { S_IDLE, S_CHARGE, S_TURN_BACK, S_SPHERES, S_HIDDEN, S_MISSILES, S_SHOCK, S_GALLOP, S_TURN, S_LEAVE, S_SWITCH, S_DEATH, S_FLINCH,
       S_ABOUT, S_BACK };

typedef struct { float m[3][3], p[3]; } Transform;
typedef struct { float u, v, nx, ny, nz, x, y, z; } Vertex;
typedef struct { int motion, previous; float frame, previous_frame, fade; int loop, loops, done; } Player;
typedef struct { int on, kind; float pos[3], vel[3], life, rise, wait; } Shell;   /* kind: PART_MISSILE / PART_SPHERE */

#define SHELLS 12
static struct {
    int active, dying, hidden, phase, state, action, think_count, laps, side, warp_ready, rank;
    float pos[3], yaw, hp, timer, floor_y, axis_dir, leave_yaw;
    float stun_gauge, flinch_gauge, since_blow;   /* the damage component's gauges (+0x30 / +0x34 full) */
    int flinches;                                 /* +0x978: flinch codes since the last shockwave */
    int next_gallop;                              /* +0x97a: 2 the gallop 0x10, 1 0x11, 0 a coin */
    int short_run, after_spheres;                 /* +0x8fc 0x800 (after a turn) / 0x100 (after the spheres) */
    int fired[2];                                 /* 0xb's two launches */
    float run_len;
    float dante[3], centre[3];
    Player horse, cart;
    Shell shells[SHELLS];
    float contact_wait, shock_at;
    int landed, landed_heavy;
    float landed_x, landed_z, landed_damage;
    int tick, gallop_clip;
    unsigned int high_history;
    float window_time, history_time;
} gb;

static int motion_ids[2][21];
static Vertex *vertices[GERYON_PART_COUNT];
static unsigned short *indices[GERYON_PART_COUNT];
static void *textures[GERYON_TEXTURE_COUNT];
static Transform horse_pose[40], cart_pose[24], identity_pose[2];
static char trace_path[320];
static int trace_on, boss_difficulty = 1;
static int (*floor_fn)(float x, float y, float z, float *out);

/* 228's bridge (phase 0, 003853c0): he starts at its middle and runs along it. */
static const float bridge_a[3] = {400.0f, 7016.0f, 400.0f}, bridge_b[3] = {5600.0f, 7016.0f, 5600.0f};
static const float bridge_start[3] = {2950.0f, 7016.0f, 2950.0f};
/* Phase 1: placed here; the gallop rings the centre 0x5b60c0. */
static const float ground_start[3] = {2500.0f, 0.0f, 2500.0f};
/* 228's start 2, where the event script puts Dante after the bridge falls (demo 33). */
static const float dante_below[4] = {1437.8f, -0.1f, 2004.2f, 60.0f};
static int start_on_ground;   /* geryon_boss_start_on_ground: Mission 18's 417 */
void geryon_boss_start_on_ground(int on) { start_on_ground = on; }

void geryon_boss_set_difficulty(int difficulty) { boss_difficulty = difficulty; }
void geryon_boss_set_floor(int (*fn)(float x, float y, float z, float *out)) { floor_fn = fn; }

static float wrap_angle(float a) {
    while (a > PI) a -= 2.0f * PI;
    while (a < -PI) a += 2.0f * PI;
    return a;
}
static float flat_distance(const float a[3], const float b[3]) {
    float dx = a[0] - b[0], dz = a[2] - b[2];
    return sqrtf(dx * dx + dz * dz);
}
static float angle_to(const float at[3]) { return atan2f(at[0] - gb.pos[0], at[2] - gb.pos[2]); }
static void turn_toward(float yaw, float rate) {
    float d = wrap_angle(yaw - gb.yaw);
    gb.yaw = wrap_angle(gb.yaw + fmaxf(-rate, fminf(rate, d)));
}

static void trace(const char *event) {
    FILE *f;
    if (!trace_on) return;
    f = fopen(trace_path, "a");
    if (!f) return;
    fprintf(f, "t=%d f=%d %s phase=%d state=%d action=%#x frame=%.1f hp=%.0f d=%.0f pos=%.0f,%.0f,%.0f dante=%.0f,%.0f,%.0f windows=%d high=%#x\n",
            gb.tick, testroom_frame, event, gb.phase, gb.state, gb.action, gb.horse.frame, gb.hp,
            flat_distance(gb.pos, gb.dante), gb.pos[0], gb.pos[1], gb.pos[2], gb.dante[0], gb.dante[1], gb.dante[2],gb.laps,gb.high_history);
    fclose(f);
}
void geryon_boss_trace(const char *path) {
    trace_on = path && *path;
    if (trace_on) snprintf(trace_path, sizeof(trace_path), "%s", path);
}

/* ---- Transforms --------------------------------------------------------------------------------------- */
static void identity(Transform *t) {
    memset(t, 0, sizeof(*t));
    t->m[0][0] = t->m[1][1] = t->m[2][2] = 1.0f;
}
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
/* Model space (x right, z forward) to the world. */
static void local_to_world(float x, float y, float z, float out[3]) {
    float c = cosf(gb.yaw), s = sinf(gb.yaw);
    out[0] = gb.pos[0] + c * x + s * z;
    out[1] = gb.pos[1] + y;
    out[2] = gb.pos[2] - s * x + c * z;
}

/* ---- Motions: action n plays gh n on the horse and gc n on the carriage -------------------------------- */
static void play(Player *p, int motion, int loop) {
    if (p->motion == motion && p->loop == loop && !p->done) return;
    p->previous = p->motion;
    p->previous_frame = p->frame;
    p->fade = p->motion >= 0 ? 1.0f : 0.0f;
    p->motion = motion;
    p->frame = 0.0f;
    p->loop = loop;
    p->loops = 0;
    p->done = motion < 0;
}
static void tick(Player *p, float frames) {
    const Motion *m = motion_get(p->motion);
    p->fade = fmaxf(0.0f, p->fade - frames / 8.0f);
    if (!m || p->done) return;
    p->frame += frames;
    if (p->frame >= m->end_frame) {
        if (p->loop) { p->frame = motion_wrap(m, p->frame); ++p->loops; }
        else { p->frame = m->end_frame; p->done = 1; }
    }
}
static void set_action(int action, int loop) {
    /* Script 20 (0x14) plays motion 15; the port's death (its 0x13) plays gh19. */
    int motion = action == A_FLINCH ? 15 : action;
    gb.action = action;
    play(&gb.horse, motion < 21 ? motion_ids[0][motion] : -1, loop);
    play(&gb.cart, motion < 21 ? motion_ids[1][motion] : -1, loop);
}
static void set_state(int state) {
    gb.state = state;
    gb.timer = 0.0f;
    trace("state");
}

/* ---- Shells ---------------------------------------------------------------------------------------------- */
static Shell *shell_add(int kind, const float at[3], const float vel[3], float life) {
    int i;
    for (i = 0; i < SHELLS; ++i) if (!gb.shells[i].on) {
        Shell *s = &gb.shells[i];
        s->on = 1; s->kind = kind; s->life = life; s->rise = 0.0f; s->wait = 0.0f;
        memcpy(s->pos, at, sizeof(s->pos));
        memcpy(s->vel, vel, sizeof(s->vel));
        return s;
    }
    return 0;
}
static void land(float x, float z, float damage, int heavy) {
    if (gb.landed) return;
    gb.landed = 1;
    gb.landed_x = x; gb.landed_z = z;
    gb.landed_damage = damage;
    gb.landed_heavy = heavy;
    trace("landed");
}
static void shells_update(float frames) {
    int i;
    for (i = 0; i < SHELLS; ++i) {
        Shell *s = &gb.shells[i];
        float to[3], d, k, speed;
        if (!s->on) continue;
        if (s->wait > 0.0f) { s->wait -= frames; continue; }   /* still in its launcher's 30 frames */
        s->life -= frames;
        if (s->life <= 0.0f) { s->on = 0; continue; }
        to[0] = gb.dante[0] - s->pos[0]; to[1] = gb.dante[1] + 100.0f - s->pos[1]; to[2] = gb.dante[2] - s->pos[2];
        d = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
        (void)k; (void)speed;
        if (s->kind == PART_MISSILE) {
            /* The cart's missiles (CEm029 shells 0x81, FUN_004bee60): straight on at their speed; they steer
             * (+0x4e0, 182 units a frame) only from AI rank 2. */
        } else if (d > 1.0f) {
            /* The red spheres (4cbdb0) drift at him. */
            for (int j = 0; j < 3; ++j) s->vel[j] = to[j] / d * 7.0f;
        }
        for (int j = 0; j < 3; ++j) s->pos[j] += s->vel[j] * frames;
        if (s->kind == PART_MISSILE) {
            /* Its collider (FUN_004bd9d0 type 0x81 -> FUN_004bdc30): Geryon's attack record 5 (table 0x5d69b0:
             * 1000, kind 2 (+0x18: a knockdown), reaction 500: heavy) on a sphere of radius 170 (+0x3f0),
             * offset 150 along its frame's second axis (+0x3e4): the frame only turns about Y (4bddf0 / 4be160 set
             * (0, facing, 0)), so that axis is up and the sphere is 150 over the missile, Dante's middle at its height. */
            float cy = s->pos[1] + 150.0f - (gb.dante[1] + 100.0f);
            float dm = sqrtf((gb.dante[0] - s->pos[0]) * (gb.dante[0] - s->pos[0]) + cy * cy + (gb.dante[2] - s->pos[2]) * (gb.dante[2] - s->pos[2]));
            if (dm < 170.0f + DANTE_RADIUS) {
                fx_hit_spark(s->pos);
                land(s->pos[0], s->pos[2], 1000.0f, 1);
                s->on = 0;
            }
        } else if (d < 90.0f + DANTE_RADIUS) {
            fx_hit_spark(s->pos);
            land(s->pos[0], s->pos[2], 150.0f, 0);
            s->on = 0;
        }
    }
}
/* 0xb's launches (4c0410 on the bridge, 4c1fc0 on the ground): a launcher shell at a cart bone (vfunc +0x134; 15
 * at motion frame 107, 11 at 226) that after 30 frames lets out its missiles (FUN_004bd7d0's types): on the bridge
 * (type 0, 4bddf0) two, 100 to each side, 20 a frame along his facing, for 180 frames; on the ground (type 1,
 * 4be160) three at rank 0 (five above), at -90, 0 and +90 degrees from his facing (45 apart above), from 200 out,
 * 30 a frame, for 90 frames. Their hit is attack record 5 (shells_update). Their height is his own: the launcher keeps
 * its owner's +0x54 at +0x4d0 (FUN_004bdaf0) and 4bddf0 / 4be160 put each missile's y there, so they skim his floor. */
static void fire_missiles(int bone) {
    float at[3], local[3];
    int i, n;
    if (bone >= 0 && bone < geryon_parts[PART_CART].bone_count) {
        memcpy(local, cart_pose[bone].p, sizeof(local));
        local_to_world(local[0], local[1], local[2], at);
    } else local_to_world(0.0f, 450.0f, -500.0f, at);
    n = gb.phase == 0 ? 2 : gb.rank ? 5 : 3;
    trace(bone == 15 ? "missiles_15" : "missiles_11");
    for (i = 0; i < n; ++i) {
        float a, p[3], v[3];
        if (gb.phase == 0) {
            float side = i ? 100.0f : -100.0f;
            a = gb.yaw;
            p[0] = at[0] + cosf(a) * side; p[1] = gb.pos[1]; p[2] = at[2] - sinf(a) * side;
            v[0] = sinf(a) * 20.0f; v[1] = 0.0f; v[2] = cosf(a) * 20.0f;
        } else {
            a = gb.yaw - PI * 0.5f + (float)i * (gb.rank ? PI * 0.25f : PI * 0.5f);
            p[0] = at[0] + sinf(a) * 200.0f; p[1] = gb.pos[1]; p[2] = at[2] + cosf(a) * 200.0f;
            v[0] = sinf(a) * 30.0f; v[1] = 0.0f; v[2] = cosf(a) * 30.0f;
        }
        {
            Shell *s = shell_add(PART_MISSILE, p, v, gb.phase == 0 ? 180.0f : 90.0f);
            if (s) s->wait = 30.0f;
        }
    }
}
static void cast_spheres(int count) {
    int i;
    for (i = 0; i < count; ++i) {
        float a = gb.yaw + (float)(i - (count - 1) * 0.5f) * 0.6f, at[3], zero[3] = {0.0f, 0.0f, 0.0f};
        at[0] = gb.pos[0] + sinf(a) * 450.0f; at[1] = gb.pos[1] + 250.0f; at[2] = gb.pos[2] + cosf(a) * 450.0f;
        shell_add(PART_SPHERE, at, zero, 360.0f);
    }
}

/* ---- The AI ---------------------------------------------------------------------------------------------- */
static float bridge_t(const float at[3]) {
    float ax = bridge_b[0] - bridge_a[0], az = bridge_b[2] - bridge_a[2];
    return ((at[0] - bridge_a[0]) * ax + (at[2] - bridge_a[2]) * az) / (ax * ax + az * az);
}
static void bridge_clamp(void) {
    float t = fmaxf(0.0f, fminf(1.0f, bridge_t(gb.pos)));
    gb.pos[0] = bridge_a[0] + (bridge_b[0] - bridge_a[0]) * t;
    gb.pos[2] = bridge_a[2] + (bridge_b[2] - bridge_a[2]) * t;
}
/* Think is action 3 (4bfb20 / 4c0c50): its script plays motion 3 to its end (144 frames; root motion only, no turn,
 * 42e580) and the pick comes then. On the ground, a horse beyond 800 from the centre and facing it within 0x2000
 * (45 degrees) goes straight to the spheres (8) as think starts. */
static void go_think(void) {
    if (gb.phase == 1 && flat_distance(gb.pos, gb.centre) > SPHERE_RANGE &&
        fabsf(wrap_angle(angle_to(gb.centre) - gb.yaw)) < PI / 4.0f) {
        set_action(A_SPHERES, 0);
        set_state(S_SPHERES);
        return;
    }
    set_action(A_THINK, 0);
    set_state(S_IDLE);
}
static void start_charge(void) {
    if (gb.phase == 0) {
        /* Along the bridge toward Dante's side of it. */
        float axis = atan2f(bridge_b[0] - bridge_a[0], bridge_b[2] - bridge_a[2]);
        gb.axis_dir = bridge_t(gb.dante) >= bridge_t(gb.pos) ? 1.0f : -1.0f;
        gb.yaw = gb.axis_dir > 0.0f ? axis : wrap_angle(axis + PI);
    }
    /* 4c0fd0 on the ground: 65 frames, 30 after a turn (0x800), 10 after the spheres (0x100); +0x97a cleared. */
    gb.run_len = gb.after_spheres ? 10.0f : gb.short_run ? 30.0f : CHARGE_TIME;
    if (gb.phase == 1) gb.next_gallop = 0;
    set_action(A_CHARGE, 1);
    set_state(S_CHARGE);
}
/* Phase 0's think (4bfb20): at rank 0 every third pick (+0x975 % 3 == 0) is the charge, else 0x12, the cast
 * that leads to 8. A Dante who stays close gets the shockwave (0xe, effect 0x322) [inferred trigger]. */
static void think_bridge(void) {
    if ((gb.think_count++ % 3) == 0) start_charge();
    else { set_action(A_CAST, 0); set_state(S_SPHERES); }
}
/* Phase 1's think (4c0c50), once its script is over (the spheres' check came as it started, go_think): the gallop
 * round the centre. */
static void think_ground(void) {
    /* +0x97a: 2 the gallop 0x10, 1 0x11; 0 (a run cleared it) a coin, remembered. */
    if (gb.next_gallop == 0) gb.next_gallop = unit_random() < 0.5f ? 1 : 2;
    gb.side = gb.next_gallop == 1;
    gb.laps = GALLOP_WINDOWS; gb.gallop_clip=0; gb.window_time=0;
    set_action(gb.side ? A_GALLOP_R : A_GALLOP_L, 1);
    set_state(S_GALLOP);
}
static void move_forward(float speed, float frames) {
    gb.pos[0] += sinf(gb.yaw) * speed * frames;
    gb.pos[2] += cosf(gb.yaw) * speed * frames;
}
static void contact(float frames) {
    /* Running into Dante: the horse and its carriage hit him. The attack records are 0x40 each from 0x5d69b0 (the
     * pointer +0x3c54, set at 382ee0); the only record any of his scripts names is 0 (em029 [12] 0:9 and [16]
     * 0:10, op 6 0), so his body's caps hit with record 0: 1500, reaction 750, heavy [inferred]. */
    float c = cosf(gb.yaw), s = sinf(gb.yaw), dx, dz, along, across;
    gb.contact_wait = fmaxf(0.0f, gb.contact_wait - frames);
    if (gb.contact_wait > 0.0f || gb.dante[1] > gb.pos[1] + 300.0f || gb.dante[1] + 150.0f < gb.pos[1]) return;
    dx = gb.dante[0] - gb.pos[0]; dz = gb.dante[2] - gb.pos[2];
    along = s * dx + c * dz;
    across = c * dx - s * dz;
    if (along > -950.0f-DANTE_RADIUS && along < 380.0f+DANTE_RADIUS && fabsf(across) < (along > -200.0f ? 110.0f : 330.0f) + DANTE_RADIUS) {
        land(gb.pos[0], gb.pos[2], 1500.0f, 1);
        gb.contact_wait = 60.0f;
    }
}
static void ai_step(float f) {
    float d = flat_distance(gb.pos, gb.dante);
    gb.timer += f;
    /* FUN_002f1750: 180 frames without a blow refill both gauges. */
    if ((gb.since_blow += f) > 180.0f) { gb.stun_gauge = STUN_FULL; gb.flinch_gauge = FLINCH_FULL; }
    switch (gb.state) {
    case S_IDLE:
        if (!gb.horse.done) break;   /* 255b70: action 3's script is over */
        if (gb.phase == 0) think_bridge(); else think_ground();
        break;
    case S_CHARGE:
        move_forward(RUN_SPEED, f);
        contact(f);
        if (gb.phase == 0) {
            /* 4bfc40: on to 1000 past Dante, or the bridge's end; then he turns round (7). */
            float t = bridge_t(gb.pos), past = (t - bridge_t(gb.dante)) * gb.axis_dir * 7354.0f;
            bridge_clamp();
            if (past > 1000.0f || t <= 0.0f || t >= 1.0f) { set_action(A_TURN_BACK, 0); set_state(S_TURN_BACK); }
        } else if (gb.timer >= gb.run_len) {
            /* 4c0fd0's end: after the spheres a gallop by a coin (+0x97a set), after a turn action 10 (then the
             * missiles), else the spheres (8). It runs straight: no turning. */
            if (gb.after_spheres) {
                gb.after_spheres = 0;
                gb.next_gallop = unit_random() < 0.5f ? 1 : 2;
                gb.side = gb.next_gallop == 1;
                gb.laps = GALLOP_WINDOWS; gb.gallop_clip = 0; gb.window_time = 0;
                set_action(gb.side ? A_GALLOP_R : A_GALLOP_L, 1);
                set_state(S_GALLOP);
            } else if (gb.short_run) {
                gb.short_run = 0;
                set_action(10, 0);
                set_state(S_ABOUT);
            } else { set_action(A_SPHERES, 0); set_state(S_SPHERES); }
        }
        break;
    case S_ABOUT:   /* 10 (4c1e10): its script, then turned half round, the missiles (0xb) */
        if (gb.horse.done) {
            gb.yaw = wrap_angle(gb.yaw + PI);
            set_action(A_MISSILES, 0);
            set_state(S_MISSILES);
            gb.fired[0] = gb.fired[1] = 0;
            /* 4c1fc0 on the ground first lets out 3 red spheres (4cbdb0, 5 above rank 0, while fewer than 40). */
            if (gb.phase == 1) cast_spheres(gb.rank ? 5 : 3);
        }
        break;
    case S_BACK:    /* 9 (4c1af0, with 0x200 set): its script, then 0x12 (the spheres again) or the short run */
        if (gb.horse.done) {
            if (unit_random() < 0.5f) { set_action(A_CAST, 0); set_state(S_SPHERES); }
            else { gb.after_spheres = 1; start_charge(); }
        }
        break;
    case S_TURN_BACK:
        if (gb.horse.done) { gb.yaw = wrap_angle(gb.yaw + PI); go_think(); }
        break;
    case S_SPHERES:
        /* 0x12 / 8: the red spheres (4cbdb0), 3 at rank 0 (5 above). Phase 1 then hides 120 frames and
         * reappears (9). */
        if (gb.timer >= 20.0f && gb.timer - f < 20.0f) cast_spheres(gb.rank ? 5 : 3);
        if (gb.horse.done) {
            if (gb.phase == 1) { gb.hidden = 1; set_action(A_HIDE, 1); set_state(S_HIDDEN); }
            else start_charge();   /* 9: then the charge */
        }
        break;
    case S_HIDDEN:
        if (gb.timer >= HIDE_TIME) {
            /* Back on the ring, behind Dante, facing the centre; then the missiles (10 -> 0xb). */
            float a = atan2f(gb.dante[0] - gb.centre[0], gb.dante[2] - gb.centre[2]) + PI * 0.5f;
            gb.pos[0] = gb.centre[0] + sinf(a) * GALLOP_NEAR;
            gb.pos[2] = gb.centre[2] + cosf(a) * GALLOP_NEAR;
            gb.yaw = angle_to(gb.dante);
            gb.hidden = 0;
            set_action(A_HIDE, 0);   /* 9 */
            set_state(S_BACK);
        }
        break;
    case S_MISSILES:
        if (gb.horse.frame >= 107.0f && !gb.fired[0]) { gb.fired[0] = 1; fire_missiles(15); }
        if (gb.horse.frame >= 226.0f && !gb.fired[1]) { gb.fired[1] = 1; fire_missiles(11); }
        if (gb.horse.done || gb.timer > 360.0f) go_think();
        break;
    case S_FLINCH:   /* 0x14 (4c0a20): its script to its end, then think */
        if (gb.horse.done) go_think();
        break;
    case S_SHOCK:
        /* 0xd (4c0690) to its script's end, then 0xe: effect 0x322 at 600 around him [the frame is inferred: 30]. */
        if (gb.action == A_SHOCK_START) {
            if (gb.horse.done) { set_action(A_SHOCK, 0); gb.timer = 0.0f; }
            break;
        }
        if (gb.timer >= 30.0f && gb.timer - f < 30.0f) {
            float at[3] = {gb.pos[0], gb.pos[1] + 50.0f, gb.pos[2]};
            fx_hit_spark(at);
            if (d < 600.0f + DANTE_RADIUS && fabsf(gb.dante[1] - gb.pos[1]) < 250.0f) land(gb.pos[0], gb.pos[2], 500.0f, 1);
        }
        if (gb.horse.done) go_think();
        break;
    case S_GALLOP: {
        /* 0x10 / 0x11: 25 a frame round the centre; steer to a heading 0xbd29 off the centre beyond 1800,
         * 0xc16d inside 1700; 728 units a frame beyond 1900, else 182. */
        float r = flat_distance(gb.pos, gb.centre), to_centre = angle_to(gb.centre), want = gb.yaw;
        float sign = gb.side ? -1.0f : 1.0f;
        /* The offsets are from the outward direction (centre to him): -94 deg leans in, -88 deg out. */
        if (r > GALLOP_FAR) want = to_centre + PI + sign * ((float)0xbd29 * UNITS - 2.0f * PI);
        else if (r < GALLOP_NEAR) want = to_centre + PI + sign * ((float)0xc16d * UNITS - 2.0f * PI);
        else want = to_centre + sign * PI * 0.5f;
        turn_toward(wrap_angle(want), (r > GALLOP_WIDE ? 728.0f : 182.0f) * UNITS * f);
        move_forward(RUN_SPEED, f);
        contact(f);
        gb.window_time+=f;
        while (gb.window_time>=geryon_gallop_windows[gb.side][gb.gallop_clip]) {
            gb.window_time-=geryon_gallop_windows[gb.side][gb.gallop_clip];
            gb.gallop_clip=1;   /* First play blends eight frames; the second play repeats without a blend. */
            if (gb.high_history && gb.laps>5) gb.laps-=2;
            --gb.laps;
            trace("gallop_window");
            if (gb.laps<=0) {
                set_action(gb.side?A_TURN_R:A_TURN_L,0);
                set_state(S_TURN);
                break;
            }
        }
        break;
    }
    case S_TURN:
        /* 5 / 6 (4c1250 / 4c1380): 60 frames turning 382 units a frame (5 one way, 6 the other) at 25 a frame;
         * +0x97a 2 / 1 and flag 0x800, then the straight run (4: 30 frames, then 10 and the missiles). */
        gb.yaw = wrap_angle(gb.yaw + (gb.action == A_TURN_L ? -382.0f : 382.0f) * UNITS * f);
        move_forward(RUN_SPEED, f);
        if (gb.timer >= 60.0f) {
            gb.next_gallop = gb.action == A_TURN_L ? 2 : 1;
            gb.short_run = 1;
            start_charge();
        }
        break;
    case S_LEAVE:
        /* Phase 0 at 80%: off the bridge's far end, and the bridge falls (demo 33). */
        gb.pos[0]+=sinf(gb.leave_yaw)*RUN_SPEED*f;
        gb.pos[2]+=cosf(gb.leave_yaw)*RUN_SPEED*f;
        {
            float yaw=gb.yaw,x=gb.dante[0],z=gb.dante[2];
            gb.yaw=gb.leave_yaw;
            geryon_boss_push_out(&x,&z,gb.dante[1],DANTE_RADIUS);
            /* The port flips the whole carriage instantly, rather than
             * animating its turn. At the bridge end that sweeps it over
             * Dante. Keep the previous facing until the exit travel clears
             * him; the authored exit direction and timing remain intact. */
            if(hypotf(x-gb.dante[0],z-gb.dante[2])>.1f)gb.yaw=yaw;
        }
        if (gb.timer > 90.0f) {
            gb.hidden = 1;
            set_state(S_SWITCH);
        }
        break;
    case S_SWITCH:
        if (gb.timer > 30.0f) {
            gb.phase = 1;
            memcpy(gb.pos, ground_start, sizeof(gb.pos));
            gb.floor_y = ground_start[1];
            memcpy(gb.centre, ground_start, sizeof(gb.centre));
            gb.yaw = angle_to(dante_below);
            gb.hidden = 0;
            gb.warp_ready = 1;
            memset(gb.shells, 0, sizeof(gb.shells));
            go_think();
        }
        break;
    default:
        break;
    }
}

/* ---- Skeletal animation and drawing ------------------------------------------------------------------- */
static void build_skeleton(const GeryonMesh *mesh, const Player *p, Transform *out, int cart) {
    static MotionSample current, previous;
    int i, k, fading = p->fade > 0.0f && p->previous >= 0;
    if (p->motion >= 0) motion_sample(motion_get(p->motion), p->frame, &current);
    else memset(&current, 0, sizeof(current));
    if (fading) motion_sample(motion_get(p->previous), p->previous_frame, &previous);
    for (i = 0; i < mesh->bone_count; ++i) {
        float r[3] = {0.0f, 0.0f, 0.0f};
        float pos[3] = {mesh->local[i].x, mesh->local[i].y, mesh->local[i].z};
        Transform local;
        for (k = 0; k < 3; ++k) {
            if (current.has_rot[i][k]) r[k] = current.rot[i][k];
            if (current.has_trans[i][k]) pos[k] = current.trans[i][k];
            if (fading) {
                float old_r = previous.has_rot[i][k] ? previous.rot[i][k] : r[k];
                float old_p = previous.has_trans[i][k] ? previous.trans[i][k] : pos[k];
                r[k] += wrap_angle(old_r - r[k]) * p->fade;
                pos[k] += (old_p - pos[k]) * p->fade;
            }
        }
        if (cart && i <= 2 && current.has_rot[i][0] && current.has_trans[i][0]) {
            /* The carriage's bones 1 and 2 carry both triples the other way round: channels 3-5 are where the
             * bone is (bone 1: about (0, 0, -612), its body trailing the hitch), 6-8 its turn [inferred from the
             * values]. Bone 1 is turned to face the hitch. */
            float t[3] = {pos[0], pos[1], pos[2]};
            for (k = 0; k < 3; ++k) { pos[k] = r[k]; r[k] = t[k]; }
            if (i == 1) r[1] += atan2f(-pos[0], -pos[2]);
        }
        if (i == 0) { pos[0] = 0.0f; pos[2] = 0.0f; }   /* the AI moves him; the root's x/z don't */
        euler(&local, r[0], r[1], r[2]);
        memcpy(local.p, pos, sizeof(pos));
        if (mesh->parents[i] < 0) out[i] = local;
        else multiply(&out[i], &out[mesh->parents[i]], &local);
    }
}
static void skin_part(int part, const Transform *bones) {
    const GeryonMesh *m = &geryon_parts[part];
    int i, j, k;
    for (i = 0; i < m->vertices; ++i) {
        Vertex *v = &vertices[part][i];
        float p[3] = {0.0f, 0.0f, 0.0f}, n[3] = {0.0f, 0.0f, 0.0f};
        for (j = 0; j < 3; ++j) {
            int b = m->bones[i][j], w = m->weights[i][j];
            const Transform *t;
            float src[3], ns[3], weight;
            if (!w) continue;
            t = &bones[b < m->bone_count ? b : 0];
            weight = (float)w / 31.0f;
            src[0] = m->positions[i].x - m->rest[b].x;
            src[1] = m->positions[i].y - m->rest[b].y;
            src[2] = m->positions[i].z - m->rest[b].z;
            ns[0] = m->normals[i].x; ns[1] = m->normals[i].y; ns[2] = m->normals[i].z;
            for (k = 0; k < 3; ++k) {
                p[k] += (t->p[k] + t->m[k][0] * src[0] + t->m[k][1] * src[1] + t->m[k][2] * src[2]) * weight;
                n[k] += (t->m[k][0] * ns[0] + t->m[k][1] * ns[1] + t->m[k][2] * ns[2]) * weight;
            }
        }
        v->x = p[0]; v->y = p[1]; v->z = p[2];
        v->nx = n[0]; v->ny = n[1]; v->nz = n[2];
    }
    sceKernelDcacheWritebackRange(vertices[part], sizeof(Vertex) * m->vertices);
}
static void draw_part(int part) {
    const GeryonMesh *m = &geryon_parts[part];
    int i, bound = -1;
    for (i = 0; i < m->objects_count; ++i) {
        const Dmc3ModelObject *o = &m->objects[i];
        if ((int)o->texture != bound) {
            const Dmc3Texture *t;
            bound = (int)o->texture;
            if (bound >= GERYON_TEXTURE_COUNT) bound = 0;
            t = &geryon_textures[bound];
            sceGuClutLoad(32, geryon_palettes[bound]);
            sceGuTexImage(0, t->width, t->height, t->width, textures[bound]);
            sceGuTexFlush();
        }
        sceGumDrawArray(GU_TRIANGLES, VTYPE, (int)o->index_count, indices[part] + o->index_start, vertices[part]);
    }
}
static void place(const float at[3], float yaw) {
    ScePspFVector3 p = {at[0], at[1], at[2]};
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumTranslate(&p);
    sceGumRotateY(yaw);
}
void geryon_boss_draw(void) {
    int i;
    if (!gb.active) return;
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_LIGHTING);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuColor(0xffffffffu);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
    sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
    sceGuTexMode(GU_PSM_T8, 0, 0, 1);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
    if (!gb.hidden) {
        build_skeleton(&geryon_parts[PART_HORSE], &gb.horse, horse_pose, 0);
        build_skeleton(&geryon_parts[PART_CART], &gb.cart, cart_pose, 1);
        skin_part(PART_HORSE, horse_pose);
        skin_part(PART_CART, cart_pose);
        place(gb.pos, gb.yaw);
        if (trace_on && (gb.tick % 120) == 1) {
            char line[200];
            const Vertex *v = vertices[PART_HORSE];
            snprintf(line, sizeof(line), "draw v0=%.0f,%.0f,%.0f v100=%.0f,%.0f,%.0f c0=%.0f,%.0f,%.0f",
                     v[0].x, v[0].y, v[0].z, v[100].x, v[100].y, v[100].z,
                     vertices[PART_CART][0].x, vertices[PART_CART][0].y, vertices[PART_CART][0].z);
            trace(line);
        }
        draw_part(PART_HORSE);
        draw_part(PART_CART);
    }
    for (i = 0; i < SHELLS; ++i) {
        const Shell *s = &gb.shells[i];
        if (!s->on || s->wait > 0.0f) continue;
        place(s->pos, atan2f(s->vel[0], s->vel[2]));
        draw_part(s->kind);
    }
    sceGuDisable(GU_ALPHA_TEST);
}

/* ---- Hits from Dante --------------------------------------------------------------------------------------- */
int geryon_boss_attack_landed(float *from_x, float *from_z, int *heavy, float *damage) {
    if (!gb.landed) return 0;
    gb.landed = 0;
    *from_x = gb.landed_x;
    *from_z = gb.landed_z;
    *heavy = gb.landed_heavy;
    *damage = gb.landed_damage;
    return 1;
}
int geryon_boss_hit(int kind, float from_x, float from_z, int mortal) {
    float at[3], damage;
    (void)from_x; (void)from_z;
    if (!gb.active || gb.dying || gb.hidden || gb.state == S_LEAVE || gb.state == S_SWITCH) return 0;
    geryon_boss_target_position(at);
    fx_hit_spark(at);
    /* As Cerberus's and Vergil's: a light hit 42, a heavy one 84, x1.1; Easy x2; guns 20% [inferred]. */
    damage = kind == HIT_PISTOL ? difficulty_blow(2.0f) : enemy_blow_damage(kind) * 1.1f;   /* by the difficulty (unlocks.h) */
    damage = enemy_scale_gun_hit(damage);
    if (!mortal) damage = 0.0f;
    gb.hp = fmaxf(0.0f, gb.hp - damage);
    trace("hit");
    if (gb.phase == 0 && gb.hp <= LEAVE_HEALTH) {
        /* He leaves the bridge for its far end, whichever is further from Dante. */
        float axis = atan2f(bridge_b[0] - bridge_a[0], bridge_b[2] - bridge_a[2]);
        gb.leave_yaw = bridge_t(gb.dante) < 0.5f ? axis : wrap_angle(axis + PI);
        set_action(A_CHARGE, 1);
        set_state(S_LEAVE);
        return 0;
    }
    if (gb.hp <= 0.0f) {
        gb.dying = 1;
        memset(gb.shells, 0, sizeof(gb.shells));
        set_action(A_DEATH, 0);
        set_state(S_DEATH);
        return 1;
    }
    {
        /* The damage component (FUN_002f17a0) on his gauges: stun 800, flinch 500, the weapon's share (guns 20).
         * Dante's records aren't decoded: a light blow takes 20 / 30, a heavy one 60 / 60 [estimates, as Vergil's].
         * FUN_00385130 on the reaction codes: a stun (2-5, 7) starts 0xd, the shockwave, at once; a flinch (0, 1,
         * ...) plays 0x14 the first time and the shockwave the second (+0x978). */
        int heavy = kind == HIT_HEAVY || kind == HIT_LAUNCH || kind == HIT_SLAM;
        float share = kind == HIT_PISTOL ? 0.2f : 1.0f;
        int code = 0;
        gb.since_blow = 0.0f;
        gb.stun_gauge -= (heavy ? 60.0f : 20.0f) * share;
        gb.flinch_gauge -= (heavy ? 60.0f : 30.0f) * share;
        if (gb.stun_gauge <= 0.0f) { gb.stun_gauge = STUN_FULL; gb.flinch_gauge = FLINCH_FULL; code = 2; }
        else if (gb.flinch_gauge <= 0.0f) { gb.flinch_gauge = FLINCH_FULL; code = 1; }
        if (code == 1 && ++gb.flinches < 2) { set_action(A_FLINCH, 0); set_state(S_FLINCH); trace("flinch"); }
        else if (code) { gb.flinches = 0; set_action(A_SHOCK_START, 0); set_state(S_SHOCK); trace("shockwave"); }
    }
    return 0;
}

/* ---- Frame ------------------------------------------------------------------------------------------------ */
/* Constrain the same horse/carriage footprint used by push_out. The bridge
 * has its own authored axis; only the ground phase uses room collision. */
static int ground_project(void) {
    static const float along[] = {250, 0, -330, -650, -900};
    static const float radius[] = {90, 90, 330, 330, 250};
    float s=sinf(gb.yaw),c=cosf(gb.yaw);
    int pass,k;
    for(pass=0;pass<8;++pass) {
        float moved=0;
        for(k=0;k<5;++k) {
            float x=gb.pos[0]+s*along[k],z=gb.pos[2]+c*along[k],ox=x,oz=z;
            stage_collide(&x,&z,gb.pos[1],radius[k]);
            gb.pos[0]+=x-ox;gb.pos[2]+=z-oz;
            moved+=fabsf(x-ox)+fabsf(z-oz);
        }
        if(moved<.01f)break;
    }
    for(k=0;k<5;++k) {
        float x=gb.pos[0]+s*along[k],z=gb.pos[2]+c*along[k],ox=x,oz=z,y;
        stage_collide(&x,&z,gb.pos[1],radius[k]);
        if(hypotf(x-ox,z-oz)>.1f)return 0;
        if(floor_fn && !floor_fn(ox,gb.pos[1]+100,oz,&y))return 0;
    }
    return 1;
}

void geryon_boss_update(float frames, float px, float py, float pz, int attacks) {
    float previous[3],previous_yaw=gb.yaw;int old_phase=gb.phase,was_hidden=gb.hidden;
    if (!gb.active) return;
    memcpy(previous,gb.pos,sizeof(previous));
    ++gb.tick;
    gb.dante[0] = px; gb.dante[1] = py; gb.dante[2] = pz;
    if (!gb.dying && (attacks || gb.state == S_LEAVE || gb.state == S_SWITCH)) ai_step(frames);
    tick(&gb.horse, frames);
    tick(&gb.cart, frames);
    if(gb.state==S_GALLOP) {
        const Motion *m=motion_get(gb.horse.motion),*cart=motion_get(gb.cart.motion);
        if(m)gb.horse.frame=m->loop_start+gb.window_time;
        if(cart)gb.cart.frame=cart->loop_start+gb.window_time;
    }
    if(gb.phase && !gb.hidden && stage_loaded()) {
        float target[3],dx,dz;
        int k,steps;
        memcpy(target,gb.pos,sizeof(target));dx=target[0]-previous[0];dz=target[2]-previous[2];
        steps=(int)(hypotf(dx,dz)/15)+1;
        if(!old_phase || steps>40) {
            if(!ground_project()){gb.pos[0]=gb.centre[0];gb.pos[2]=gb.centre[2];ground_project();}
        } else {
            memcpy(gb.pos,previous,sizeof(previous));
            for(k=0;k<steps;++k) {
                float safe[3];memcpy(safe,gb.pos,sizeof(safe));
                gb.pos[0]+=dx/steps;gb.pos[2]+=dz/steps;
                if(!ground_project()){memcpy(gb.pos,safe,sizeof(safe));break;}
            }
        }
    }
    if (!gb.dying) shells_update(frames);
    if (gb.phase == 0) gb.pos[1] = bridge_start[1];
    else if (floor_fn) {
        float y;
        if (floor_fn(gb.pos[0], gb.pos[1] + 100.0f, gb.pos[2], &y)) gb.floor_y = y;
        gb.pos[1] = gb.floor_y;
    }
    if(!gb.hidden && !gb.dying && !was_hidden && old_phase==gb.phase) {
        float x=px,z=pz;
        geryon_boss_push_out(&x,&z,py,DANTE_RADIUS);
        if(hypotf(x-px,z-pz)>.1f) {
            float target[3],yaw=gb.yaw;
            memcpy(target,gb.pos,sizeof(target));
            memcpy(gb.pos,previous,sizeof(previous));gb.yaw=previous_yaw;
            x=px;z=pz;geryon_boss_push_out(&x,&z,py,DANTE_RADIUS);
            if(hypotf(x-px,z-pz)>.1f){memcpy(gb.pos,target,sizeof(target));gb.yaw=yaw;}
            /* Keep a clear previous pose if a charge/turn would crush Dante
             * against the bridge end. His normal hurt reaction still runs. */
        }
    }
    {   /* 384160: eight-update history of high body contact: record +35fc's contact flag 1000 and Dante more
         * than 300 above. That record is the body +3580 that 382470 builds: one box (kind 3) on the main model's
         * bone 2 (+0xa60, the third of +0xa58's bone table), centre (0, -120, 40), half sizes (80, 150, 160).
         * Contact: Dante's middle (90 up) inside it, widened by his radius [inferred: the collision manager's
         * box test isn't read]. */
        static const float centre[3] = {0.0f, -120.0f, 40.0f}, half[3] = {80.0f, 150.0f, 160.0f};
        const Transform *b = &horse_pose[2];
        float c = cosf(gb.yaw), s = sinf(gb.yaw), w[3], m[3], d[3];
        int high, k, inside = 1;
        w[0] = px - gb.pos[0]; w[1] = py + 90.0f - gb.pos[1]; w[2] = pz - gb.pos[2];
        m[0] = c * w[0] - s * w[2]; m[1] = w[1]; m[2] = s * w[0] + c * w[2];   /* world to model space */
        for (k = 0; k < 3; ++k) d[k] = m[k] - b->p[k];
        for (k = 0; k < 3; ++k) {   /* into the bone's frame (its rotation's transpose) */
            float v = b->m[0][k] * d[0] + b->m[1][k] * d[1] + b->m[2][k] * d[2];
            if (fabsf(v - centre[k]) > half[k] + DANTE_RADIUS) inside = 0;
        }
        high = inside && py > gb.pos[1] + 300;
        gb.history_time+=frames;
        while(gb.history_time>=1){gb.history_time-=1;gb.high_history=((gb.high_history<<1)|high)&255u;}
    }
    if (trace_on && (gb.tick % 30) == 0) trace("tick");
}
void geryon_boss_test_missiles(void) {   /* tests: his missiles (0xb) now, as S_ABOUT starts them */
    if (!gb.active || gb.dying) return;
    set_action(A_MISSILES, 0);
    set_state(S_MISSILES);
    gb.fired[0] = gb.fired[1] = 0;
}
int geryon_boss_take_warp(float out[4]) {
    if (!gb.warp_ready) return 0;
    gb.warp_ready = 0;
    memcpy(out, dante_below, sizeof(dante_below));
    return 1;
}
static int load_data(void);   /* the model's buffers, made at the first spawn (below) */
void geryon_boss_spawn(float x, float y, float z) {
    if (!load_data()) return;   /* its model's buffers, first time (load_data) */
    (void)x; (void)y; (void)z;
    memset(&gb, 0, sizeof(gb));
    gb.active = 1;
    memcpy(gb.pos, bridge_start, sizeof(gb.pos));
    gb.floor_y = bridge_start[1];
    /* Facing back down the bridge, toward Dante's end (the yaw from (400, 400) to (5600, 5600), turned). */
    gb.yaw = wrap_angle(atan2f(bridge_b[0] - bridge_a[0], bridge_b[2] - bridge_a[2]) + PI);
    gb.hp = MAX_HEALTH;
    gb.stun_gauge = STUN_FULL; gb.flinch_gauge = FLINCH_FULL;
    gb.horse.motion = gb.horse.previous = gb.cart.motion = gb.cart.previous = -1;
    if (start_on_ground) {
        /* As S_SWITCH leaves him, without the bridge or Dante's warp. */
        gb.phase = 1;
        memcpy(gb.pos, ground_start, sizeof(gb.pos));
        gb.floor_y = ground_start[1];
        memcpy(gb.centre, ground_start, sizeof(gb.centre));
        gb.yaw = angle_to(dante_below);
    }
    go_think();
    trace("spawn");
}
/* Holy Water (FUN_002e09b0 -> the damage component, FUN_002f22c0): the record's damage x his block 0x5d6bf0's column 7,
 * 20%. The caller then gives him the hit's reaction (geryon_boss_hit, mortal off), which runs his thresholds. */
void geryon_boss_holy_water(float damage) { if (gb.active && !gb.dying) gb.hp = fmaxf(0.0f, gb.hp - damage * 0.20f); }
void geryon_boss_kill(void) { if (gb.active && !gb.dying) { gb.hp = 0.0f; gb.dying = 1; set_action(A_DEATH, 0); set_state(S_DEATH); } }
int geryon_boss_dying(void) { return gb.dying; }
int geryon_boss_hidden(void) { return gb.hidden; }
float geryon_boss_health(void) { return gb.hp; }
float geryon_boss_max_health(void) { return MAX_HEALTH; }
void geryon_boss_position(float out[3]) { memcpy(out, gb.pos, sizeof(gb.pos)); }
void geryon_boss_target_position(float out[3]) {
    /* The nearest point on his spine (horse's head 330 to the carriage's back -950) to Dante, brought out to
     * the body's side toward him. */
    float c = cosf(gb.yaw), s = sinf(gb.yaw), dx = gb.dante[0] - gb.pos[0], dz = gb.dante[2] - gb.pos[2];
    float along = fmaxf(-950.0f, fminf(330.0f, s * dx + c * dz)), across = c * dx - s * dz;
    float half = along > -200.0f ? 90.0f : 300.0f;
    across = fmaxf(-half, fminf(half, across));
    local_to_world(across, 150.0f, along, out);
}
void geryon_boss_push_out(float *x, float *z, float y, float r) {
    float c, s, dx, dz, along, across, half;
    if (!gb.active || gb.hidden || gb.dying) return;
    if (y > gb.pos[1] + 450.0f || y + 180.0f < gb.pos[1]) return;
    c = cosf(gb.yaw); s = sinf(gb.yaw);
    dx = *x - gb.pos[0]; dz = *z - gb.pos[2];
    along = s * dx + c * dz;
    across = c * dx - s * dz;
    if (along < -1000.0f - r || along > 380.0f + r) return;
    half = (along > -200.0f ? 90.0f : 330.0f) + r;
    if (fabsf(across) >= half) return;
    across = across < 0.0f ? -half : half;   /* out to the nearer side */
    *x = gb.pos[0] + c * across + s * along;
    *z = gb.pos[2] - s * across + c * along;
}
/* Its model's buffers (skinned vertices, indices, swizzled textures) are made at its first spawn, not at boot, and
 * freed by geryon_boss_data_release when a room is left without it (docs/MEMORY.md): bosses held about 2.7 MB in every mission. */
static int data_ready;
static void free_data(void) {
    int i;
    for (i = 0; i < GERYON_PART_COUNT; ++i) { free(vertices[i]); free(indices[i]); vertices[i] = 0; indices[i] = 0; }
    for (i = 0; i < GERYON_TEXTURE_COUNT; ++i) { free(textures[i]); textures[i] = 0; }
    data_ready = 0;
}
void geryon_boss_data_release(void) { if (!gb.active) free_data(); }
/* His pack is going (lazy.c): gone from the room, his buffers freed (made again from the pack next load). */
void geryon_boss_drop(void) { gb.active = 0; free_data(); }
static int load_data(void) {
    int i, j;
    if (data_ready) return 1;
    for (i = 0; i < GERYON_PART_COUNT; ++i) {
        const GeryonMesh *m = &geryon_parts[i];
        vertices[i] = memalign(16, sizeof(Vertex) * m->vertices);
        indices[i] = memalign(16, sizeof(unsigned short) * m->indices_count);
        if (!vertices[i] || !indices[i]) { free_data(); return 0; }
        memcpy(indices[i], m->indices, sizeof(unsigned short) * m->indices_count);
        for (j = 0; j < m->vertices; ++j) {
            vertices[i][j].u = m->uvs[j].u;
            vertices[i][j].v = m->uvs[j].v;
        }
    }
    /* The shells are rigid: posed once at rest. */
    identity(&identity_pose[0]);
    identity(&identity_pose[1]);
    for (i = PART_MISSILE; i < GERYON_PART_COUNT; ++i) {
        const GeryonMesh *m = &geryon_parts[i];
        for (j = 0; j < m->vertices; ++j) {
            vertices[i][j].x = m->positions[j].x; vertices[i][j].y = m->positions[j].y; vertices[i][j].z = m->positions[j].z;
            vertices[i][j].nx = m->normals[j].x; vertices[i][j].ny = m->normals[j].y; vertices[i][j].nz = m->normals[j].z;
        }
    }
    for (i = 0; i < GERYON_TEXTURE_COUNT; ++i) {
        const Dmc3Texture *t = &geryon_textures[i];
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
int geryon_boss_init(void) {
    int body, i;
    for (body = 0; body < 2; ++body)
        for (i = 0; i < 21; ++i) {
            char name[8];
            snprintf(name, sizeof(name), "%s%02d", body ? "gc" : "gh", i);
            motion_ids[body][i] = motion_find(name);
        }
    if (motion_ids[0][0] < 0 || motion_ids[1][0] < 0) return 0;
    return 1;
}
int geryon_boss_data_load(void) { return load_data(); }   /* the room load makes it ahead of the spawn (enemy_preload_class) */
