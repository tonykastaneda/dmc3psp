/* Secret Mission 12's blocks (st611, "Final Ascension"), and Mission 17's God-cubes in 128 (the same sets): the room's STAY and DUMMY sets with a hit box, models
 * 0-32. Each moving one plays its own looping motion from the room's model pack (PNST slot 10N+1: a MOT of 1200
 * frames on one bone; decoded by tools/gimmicks.py set_motion, written by tools/gen_rooms.py write_blocks into a
 * local generated header): lifts, slides, spins and blocks swinging round the tower's middle. prepare_stage.py
 * bakes them into ROOM_611.BIN tagged 160 + their set number, and this poses those batches each frame.
 *
 * Their sides are the game's solid hit box, turned with the block whole (blocks_push_out). What's the port's: their
 * tops are floors (the hit box's top, turned with the block's yaw only; a block spinning about x or z keeps a flat
 * top 150 above its middle) and the one he stands on carries him. The motion runs one game frame a frame from 0
 * when he comes in; whether the game keeps the
 * clock running between visits isn't known. The sets' own code (CStageSetStay / CStageSetDummy) isn't decoded:
 * the motions are the data's. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "blocks.h"
#include "stage.h"
#include "blocks_runtime.h"

#define LOOP_FRAMES 1200.0f
static int on, room_on = -1;   /* the room whose blocks run (611, or Mission 17's 128) */
static float clock_;
static float now_c[BLOCK_SET_COUNT][3], yaw_now[BLOCK_SET_COUNT];   /* each box's middle and yaw this frame */
static float move_now[BLOCK_SET_COUNT][3], turn_now[BLOCK_SET_COUNT][3];
static int riding = -1, rides;

static float channel_at(const BlockChannel *c, float t) {
    const BlockKey *k = &block_keys[c->first];
    int i;
    if (t <= k[0].frame) return k[0].value;
    for (i = 1; i < c->count; ++i)
        if (t <= k[i].frame) {
            float span = (float)(k[i].frame - k[i - 1].frame);
            return k[i - 1].value + (k[i].value - k[i - 1].value) * (span > 0.0f ? (t - k[i - 1].frame) / span : 1.0f);
        }
    return k[c->count - 1].value;
}

/* p turned by (rx, ry, rz) as Rz * Ry * Rx. */
static void turn_point(const float r[3], const float p[3], float out[3]) {
    float cx = cosf(r[0]), sx = sinf(r[0]), cy = cosf(r[1]), sy = sinf(r[1]), cz = cosf(r[2]), sz = sinf(r[2]);
    float x1 = p[0], y1 = cx * p[1] - sx * p[2], z1 = sx * p[1] + cx * p[2];      /* Rx */
    float x2 = cy * x1 + sy * z1, y2 = y1, z2 = -sy * x1 + cy * z1;               /* Ry */
    out[0] = cz * x2 - sz * y2; out[1] = sz * x2 + cz * y2; out[2] = z2;          /* Rz */
}

static void pose_all(void) {
    int i, k;
    float t = fmodf(clock_, LOOP_FRAMES);
    for (i = 0; i < BLOCK_SET_COUNT; ++i) {
        const BlockSet *b = &block_sets[i];
        float rel[3], turned[3];
        if (b->room != room_on) continue;
        memset(move_now[i], 0, sizeof move_now[i]); memset(turn_now[i], 0, sizeof turn_now[i]);
        for (k = 0; k < b->count; ++k) {
            const BlockChannel *c = &block_channels[b->first + k];
            float v = channel_at(c, t);
            if (c->axis < 3) move_now[i][c->axis] = v; else turn_now[i][c->axis - 3] = v;
        }
        for (k = 0; k < 3; ++k) rel[k] = b->centre[k] - b->pivot[k];
        turn_point(turn_now[i], rel, turned);
        for (k = 0; k < 3; ++k) now_c[i][k] = b->pivot[k] + move_now[i][k] + turned[k];
        yaw_now[i] = turn_now[i][1];
        if (b->tag) stage_set_group_motion(b->tag, b->pivot, move_now[i], turn_now[i]);
    }
}

void blocks_enter(int room) {
    int i;
    on = 0; room_on = room;
    for (i = 0; i < BLOCK_SET_COUNT; ++i) if (block_sets[i].room == room) on = 1;
    clock_ = 0.0f;
    riding = -1;
    if (on) pose_all();
}

int blocks_active(void) { return on; }

static int block_top_at(int i, float x, float z, float *top) {
    const BlockSet *b = &block_sets[i];
    if (b->room != room_on) return 0;
    float dx = x - now_c[i][0], dz = z - now_c[i][2], c = cosf(yaw_now[i]), s = sinf(yaw_now[i]);
    float lx = c * dx - s * dz, lz = s * dx + c * dz;
    if (fabsf(lx) > b->half[0] || fabsf(lz) > b->half[2]) return 0;
    *top = now_c[i][1] + b->half[1];
    return 1;
}

void blocks_update(float dt, float *x, float *y, float *z, int on_ground) {
    float before[3], yaw_before = 0.0f;
    float support_y = -1.0e30f;
    int k;
    if (!on) return;
    /* Resolve support against the same pose the player's movement used this frame. */
    riding = -1;
    for (k = 0; on_ground && k < BLOCK_SET_COUNT; ++k) {
        float top;
        if (!block_top_at(k, *x, *z, &top) || fabsf(*y - top) >= 40.0f || top <= support_y) continue;
        support_y = top;
        riding = k;
    }
    if (riding >= 0) {
        memcpy(before, now_c[riding], sizeof before);
        yaw_before = yaw_now[riding];
    }
    clock_ += dt * 60.0f;
    pose_all();
    if (riding >= 0) {
        /* Carried: his place relative to the block, moved and turned (about y) with it. */
        float dx = *x - before[0], dz = *z - before[2], a = yaw_now[riding] - yaw_before, c = cosf(a), s = sinf(a);
        *x = now_c[riding][0] + c * dx + s * dz;
        *z = now_c[riding][2] - s * dx + c * dz;
        *y += now_c[riding][1] - before[1];
        ++rides;
    }
}

/* p turned back by (rx, ry, rz): the inverse of turn_point (Rx^-1 * Ry^-1 * Rz^-1). */
static void unturn_point(const float r[3], const float p[3], float out[3]) {
    float cx = cosf(r[0]), sx = sinf(r[0]), cy = cosf(r[1]), sy = sinf(r[1]), cz = cosf(r[2]), sz = sinf(r[2]);
    float x1 = cz * p[0] + sz * p[1], y1 = -sz * p[0] + cz * p[1], z1 = p[2];   /* Rz^-1 */
    float x2 = cy * x1 - sy * z1, y2 = y1, z2 = sy * x1 + cy * z1;              /* Ry^-1 */
    out[0] = x2; out[1] = cx * y2 + sx * z2; out[2] = -sx * y2 + cx * z2;      /* Rx^-1 */
}

/* The sides. In the game each set's hit record (hit box 0,0,0 150,150,150; hit_jnt 1; hit_ride on, read by
 * FUN_002ff7d0) becomes a collider at the set's +0x320 (FUN_002ed690: FUN_002942e0 kind 4), bound to joint 1's matrix
 * (FUN_00294370) and moved with it every frame (FUN_002ee160 -> FUN_002946a0); hit_ride sets its ride flag (+4). So
 * the box is solid and turns with the block whole. Dante is taken as three spheres of his radius up his body (feet,
 * middle, head [port's shape]) and pushed out sideways; contacts on the top or underside are the floor's
 * (blocks_floor / blocks_update), so a push that's mostly up or down is left alone. */
void blocks_push_out(float *x, float *z, float y, float radius) {
    static const float heights[3] = {0.0f, 50.0f, 100.0f};   /* sphere centres above y + radius */
    int i, h, k;
    if (!on) return;
    for (i = 0; i < BLOCK_SET_COUNT; ++i) {
        const BlockSet *b = &block_sets[i];
        if (b->room != room_on) continue;
        for (h = 0; h < 3; ++h) {
            float p[3] = {*x - now_c[i][0], y + radius + heights[h] - now_c[i][1], *z - now_c[i][2]};
            float l[3], c[3], d[3], push[3], dl, depth;
            unturn_point(turn_now[i], p, l);
            for (k = 0; k < 3; ++k) c[k] = l[k] < -b->half[k] ? -b->half[k] : l[k] > b->half[k] ? b->half[k] : l[k];
            for (k = 0; k < 3; ++k) d[k] = l[k] - c[k];
            dl = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (dl >= radius) continue;
            if (dl > 1.0e-3f) {
                depth = radius - dl;
                for (k = 0; k < 3; ++k) d[k] *= depth / dl;
            } else {
                /* the centre inside the box: out through the nearest face */
                int best = 0;
                float pen = 1.0e30f;
                for (k = 0; k < 3; ++k) {
                    float pk = b->half[k] - fabsf(l[k]);
                    if (pk < pen) { pen = pk; best = k; }
                }
                d[0] = d[1] = d[2] = 0.0f;
                d[best] = (l[best] < 0.0f ? -1.0f : 1.0f) * (pen + radius);
            }
            turn_point(turn_now[i], d, push);
            if (push[0] * push[0] + push[2] * push[2] <= push[1] * push[1]) continue;   /* the top or underside */
            *x += push[0];
            *z += push[2];
        }
    }
}

int blocks_floor(float x, float y, float z, float step, float *out) {
    int i, found = 0;
    float best = -1.0e30f;
    if (!on) return 0;
    for (i = 0; i < BLOCK_SET_COUNT; ++i) {
        float top;
        if (!block_top_at(i, x, z, &top)) continue;
        if (top > y + step + 60.0f || top <= best) continue;
        best = top; found = 1;
    }
    if (found) *out = best;
    return found;
}

void blocks_status(char *out, int size) {
    snprintf(out, size, "blocks on=%d frame=%.0f riding=%d rides=%d", on, fmodf(clock_, LOOP_FRAMES), riding,
             rides);
}
