/* Mission 16's hanging spheres: CStageSetHang (146, set 150 HANG) and CStageSetHang2 (109, set 150 HANG2, two
 * balls), decoded from the SE executable (FUN_00394920 the set's parser, FUN_00395ac0 its frame, FUN_00396970 the
 * swing, FUN_00397120 a hit; Hang2's FUN_004ede50, FUN_004ef250, FUN_004f0130, FUN_004f09d0):
 *
 *   The ball hangs on a chain of `length` from an anchor at the set's pos, raised `distance` while it's up. Each
 *   frame it moves by its velocity, the velocity takes its acceleration, and if it's further from the anchor than
 *   the chain it's put back on it (at 1.01 times the length) and loses 1.2 times its outward speed; then the
 *   velocity is kept at 0.998.
 *   States (the set's byte +5): 2 up, hanging still (velocity x and z at 0.95 a frame, y less 1, x and z drawn 5%
 *   a frame under the anchor); its trigger flag set (the crest switch, through the event script) lowers it: 3, the
 *   anchor comes down 20 a frame, then one push of 3 in x and z (sound 0xa3), and it stays down `time` frames; then
 *   1, the anchor goes back up 10 a frame, and at the top the trigger flag is cleared (the switch must be struck
 *   again) and the shell is whole again (1200, FUN_00396360); 4, broken: it rises 10 a frame and is gone at the top
 *   (FUN_003968f0).
 *   A blow on a lowered ball (FUN_00397120) pushes it along the line from the blow by its damage / `math` (its mass;
 *   y halved), with sound 0x3d and effect V0x91; a shot only sparks (V6, sound 0x95). 146's ball has a shell of
 *   1200 that the blow's damage wears: its model shows object 10 + its stage (0 at 1000 and over, then 800, 600,
 *   400; FUN_00395ac0), each new stage shedding pieces (V0x1ad, V0x39), and below 0 it's broken (state 4): its done
 *   flag is set (EventTbl16: flag 35, which opens gates 300 and 301 to the Onyx Moonshard).
 *   109's two balls aren't worn: when both are down and touch, both are done (FUN_004eff40), which frees the Golden
 *   Sun.
 *
 * The port's: the balls and their chains are the sets' own EFM models (set_models.c), the chain straight; the switches
 * are struck once (the crest switch's charge isn't run on them) and are found by their place; a lowered ball falls
 * at 1 cm a frame squared (the game's acceleration +0xd90 is never set: its drawn ball hangs from FUN_002eb830's
 * rope, not decoded) [estimate]; 109's balls count as touching within 430 cm [estimate]; the mass isn't raised on
 * the harder settings (x1.5 over 1.1, DAT_006194c0) nor the time cut by DAT_005b6234's table. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <pspgu.h>
#include <pspgum.h>

#include "spheres.h"
#include "stage.h"
#include "set_models.h"
#include "sfx.h"
#include "nfx.h"
#include "fx.h"

#define BALL_RADIUS 194.0f   /* the balls' EFM meshes span x and z +-194 */
#define PAIR_CONTACT 430.0f
#define SHELL 1200.0f        /* DAT_005b62b8 */
enum { ST_RISING = 1, ST_UP = 2, ST_DOWN = 3, ST_DONE = 4 };
typedef struct {
    float anchor[3], base_y, pos[3], vel[3];
    float length, distance, mass, time, timer, shell;
    int state, kicked, stage, gone;
    float sw[3];   /* its switch */
} Ball;
static Ball balls[2];
static int count, room_on = -1, worn, solved146, solved109, hits;
static float closest, carry;

static void open_reward(void) {
    stage_hide_group(224);
    if (room_on == 146) stage_hide_group(225);
}

static void ball_init(Ball *b, float x, float y, float z, float length, float distance, float mass, float time,
                      float sx, float sy, float sz, int done) {
    memset(b, 0, sizeof *b);
    b->anchor[0] = x; b->anchor[2] = z; b->base_y = y;
    b->length = length; b->distance = distance; b->mass = mass; b->time = time;
    b->sw[0] = sx; b->sw[1] = sy; b->sw[2] = sz;
    b->shell = SHELL;
    b->state = done ? ST_DONE : ST_UP;
    b->gone = done && worn;   /* 146's broken ball is gone; 109's two stay up */
    b->anchor[1] = y + distance;   /* up */
    b->pos[0] = x; b->pos[1] = b->anchor[1] - length; b->pos[2] = z;
}

void spheres_reset(void) { solved146 = solved109 = 0; }

void spheres_enter(int room) {
    room_on = room; count = 0; worn = 0;
    closest = 1.0e9f;
    carry = 0.0f;
    hits = 0;
    if (room == 146) {
        /* SET 150 HANG: pos 2400, 2800, 2900; length 2500, distance 500, math 10, time 1500. Switch 100 at
         * (2500, 145, 3775). */
        worn = 1;
        ball_init(&balls[0], 2400.0f, 2800.0f, 2900.0f, 2500.0f, 500.0f, 10.0f, 1500.0f, 2500.0f, 145.0f, 3775.0f, solved146);
        count = 1;
    } else if (room == 109) {
        /* SET 150 HANG2: pos 2500, 1400, 3050 and pos2 2500, 1400, 4050; length 1100, distance 600, math 7, time
         * 3000. Switches 100 (3050, 200, 3100) and 101 (3050, 200, 3900). */
        ball_init(&balls[0], 2500.0f, 1400.0f, 3050.0f, 1100.0f, 600.0f, 7.0f, 3000.0f, 3050.0f, 200.0f, 3100.0f, solved109);
        ball_init(&balls[1], 2500.0f, 1400.0f, 4050.0f, 1100.0f, 600.0f, 7.0f, 3000.0f, 3050.0f, 200.0f, 3900.0f, solved109);
        count = 2;
    }
    if ((room == 109 && solved109) || (room == 146 && solved146)) open_reward();
}

int spheres_solved(int room) { return room == 146 ? solved146 : room == 109 ? solved109 : 1; }

static void finish(Ball *b) { b->state = ST_DONE; }

/* An effect from the room's pack, else the shared one (the game's kind-3 search). */
static void effect(int v, const float at[3]) {
    if (!nfx_spawn(NFX_ROOM, v, at, 0.0f, 0)) nfx_spawn(NFX_STATIC, v, at, 0.0f, 0);
}

/* FUN_00395ac0: the shell's look, 0 at 1000 and over, then 800, 600, 400, else 4. */
static int wear_stage(float shell) {
    return shell >= 1000.0f ? 0 : shell > 800.0f ? 1 : shell > 600.0f ? 2 : shell > 400.0f ? 3 : 4;
}

static void step(Ball *b) {
    float d[3], len, out;
    int k;
    switch (b->state) {
    case ST_UP:
        b->vel[0] *= 0.95f; b->vel[1] -= 1.0f; b->vel[2] *= 0.95f;
        b->pos[0] = b->anchor[0] * 0.05f + b->pos[0] * 0.95f;
        b->pos[2] = b->anchor[2] * 0.05f + b->pos[2] * 0.95f;
        break;
    case ST_DOWN:
        if (b->anchor[1] > b->base_y) b->anchor[1] -= 20.0f;
        else {
            b->anchor[1] = b->base_y;
            if (!b->kicked) {
                b->vel[0] += 3.0f; b->vel[2] += 3.0f; b->kicked = 1;
                sfx_play_room(0xa3, 0x21, 0.0f, 1.0f);
            }
        }
        if ((b->timer -= 1.0f) < 0.0f) { b->kicked = 0; b->state = ST_RISING; }
        break;
    case ST_RISING:
        if (b->anchor[1] < b->base_y + b->distance) b->anchor[1] += 10.0f;
        else { b->anchor[1] = b->base_y + b->distance; b->state = ST_UP; b->shell = SHELL; }   /* whole again */
        break;
    case ST_DONE:
        if (b->anchor[1] < b->base_y + b->distance) b->anchor[1] += 10.0f;
        else if (worn) b->gone = 1;   /* FUN_003968f0: the set goes */
        break;
    }
    for (k = 0; k < 3; ++k) b->pos[k] += b->vel[k];
    if (b->state != ST_UP) b->vel[1] -= 1.0f;   /* a lowered ball's fall [estimate] (the up state's own pull above) */
    for (k = 0; k < 3; ++k) d[k] = b->pos[k] - b->anchor[k];
    len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len > b->length && len > 0.0f) {
        for (k = 0; k < 3; ++k) { d[k] /= len; b->pos[k] = b->anchor[k] + d[k] * b->length * 1.01f; }
        out = b->vel[0] * d[0] + b->vel[1] * d[1] + b->vel[2] * d[2];
        for (k = 0; k < 3; ++k) b->vel[k] -= d[k] * out * 1.2f;
    }
    for (k = 0; k < 3; ++k) b->vel[k] *= 0.998f;
    if (worn) {
        int s = wear_stage(b->shell);
        if (s != b->stage && b->shell > 0.0f) { effect(0x1ad, b->pos); effect(0x39, b->pos); }
        b->stage = s;
    }
}

void spheres_update(float dt) {
    int i;
    if (!count) return;
    carry += dt * 60.0f;
    if (carry > 4.0f) carry = 4.0f;
    while (carry >= 1.0f) {
        carry -= 1.0f;
        for (i = 0; i < count; ++i) step(&balls[i]);
        if (count == 2 && balls[0].state == ST_DOWN && balls[1].state == ST_DOWN) {
            float dx = balls[0].pos[0] - balls[1].pos[0], dy = balls[0].pos[1] - balls[1].pos[1], dz = balls[0].pos[2] - balls[1].pos[2];
            float distance = sqrtf(dx * dx + dy * dy + dz * dz);
            if (distance < closest) closest = distance;
            if (distance < PAIR_CONTACT) {
                finish(&balls[0]); finish(&balls[1]); solved109 = 1;   /* knocked together */
                open_reward();
            }
        }
    }
}

void spheres_hit(float x, float y, float z, float yaw, float reach, float damage, int projectile) {
    int i;
    float fx = sinf(yaw), fz = cosf(yaw);
    for (i = 0; i < count; ++i) {
        Ball *b = &balls[i];
        float hit[3] = {x, y + 100.0f, z};
        float d[3] = {b->pos[0] - hit[0], b->pos[1] - hit[1], b->pos[2] - hit[2]}, len, sx, sz, sd;
        /* its switch: struck while it's up, it comes down */
        sx = b->sw[0] - x; sz = b->sw[2] - z; sd = sqrtf(sx * sx + sz * sz);
        if (!projectile && b->state == ST_UP && sd < reach + 100.0f && fabsf(b->sw[1] - y) < 300.0f && (sd < 1.0f || (sx * fx + sz * fz) / sd > 0.2f)) {
            float at[3] = {b->sw[0], b->sw[1] + 100.0f, b->sw[2]};
            b->state = ST_DOWN; b->timer = b->time; b->kicked = 0;
            b->vel[0] = b->vel[1] = b->vel[2] = 0.0f;   /* FUN_00396600 */
            fx_hit_spark(at);
            ++hits;
            continue;
        }
        if (b->state != ST_DOWN) continue;
        /* within his reach across the floor, and the ball's height within his swing's (feet to 2.5 m) */
        len = sqrtf(d[0] * d[0] + d[2] * d[2]);
        if (len > reach + BALL_RADIUS || b->pos[1] - BALL_RADIUS > y + 250.0f || b->pos[1] + BALL_RADIUS < y) continue;
        if (len > 1.0f && (d[0] * fx + d[2] * fz) / len < 0.0f) continue;   /* in front of him */
        len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (len < 1.0f) continue;
        {
            float at[3] = {b->pos[0] - d[0] / len * BALL_RADIUS, b->pos[1] - d[1] / len * BALL_RADIUS, b->pos[2] - d[2] / len * BALL_RADIUS};
            if (projectile) {   /* a shot: a spark, no push */
                effect(6, at);
                sfx_play_room(0x95, 0x21, 0.0f, 1.0f);
                continue;
            }
            b->vel[0] += damage * d[0] / len / b->mass;
            b->vel[1] += damage * d[1] / len / b->mass * 0.5f;
            b->vel[2] += damage * d[2] / len / b->mass;
            sfx_play_room(0x3d, 0x21, 0.0f, 1.0f);
            effect(0x91, at);
        }
        ++hits;
        if (worn && (b->shell -= damage) < 0.0f) {
            finish(b);
            solved146 = 1;
            open_reward();
        }
    }
}

void spheres_status(char *out, int size) {
    snprintf(out, size, "spheres room=%d n=%d st=%d,%d y=%.0f,%.0f z=%.0f,%.0f closest=%.0f shell=%.0f wear=%d solved=%d,%d hits=%d", room_on, count,
             count ? balls[0].state : 0, count > 1 ? balls[1].state : 0, count ? balls[0].pos[1] : 0.0f,
             count > 1 ? balls[1].pos[1] : 0.0f, count ? balls[0].pos[2] : 0.0f, count > 1 ? balls[1].pos[2] : 0.0f, closest,
             count ? balls[0].shell : 0.0f, count ? balls[0].stage : 0, solved146, solved109, hits);
}

void spheres_draw(void) {
    int i;
    for (i = 0; i < count; ++i) {
        const Ball *b = &balls[i];
        if (b->gone) continue;
        setm_hang_draw(worn ? b->stage : 0, b->anchor, b->pos);
    }
}
