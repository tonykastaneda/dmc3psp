/* Crest switches (CStageSetSwitch) and seals (CStageSetSeal) drawn from the room's own models.
 *
 * tools/gimmicks.py switches_and_seals bakes them into the stage under their own tags (256 and up): a seal's board
 * as one tag, a switch's parts as eleven. This file poses the switch parts the way FUN_00306160 does and draws the
 * seal boards tinted and faded (FUN_0031d270's colours). The missions keep their own switch and seal logic and call
 * in here to show it. */
#include <math.h>
#include <string.h>

#include "gimmick_models.h"
#include "stage.h"

#define GIM_MAX 24
/* hand: a seal's hand texture (the room's, -1 none); shown: the board's alpha as last drawn; hand_frame: its motion's
 * frame while it's out (0 in); hand_rest: frames before it can come out again. */
typedef struct {
    short kind, number, tag, attached, door, hand, colour;
    float o[3], r[9];
    float shown, hand_frame, hand_rest;
} Gim;
static Gim gims[GIM_MAX];
static int gim_count;

void gim_clear(void) { gim_count = 0; }

void gim_add(int kind, int number, int tag, int attached, int door, int hand, const float o[3], const float r[9]) {
    Gim *g;
    int p;
    if (gim_count >= GIM_MAX) return;
    g = &gims[gim_count++];
    memset(g, 0, sizeof *g);
    g->kind = (short)kind; g->number = (short)number; g->tag = (short)tag; g->attached = (short)attached; g->door = (short)door;
    g->hand = (short)hand;
    memcpy(g->o, o, sizeof g->o);
    memcpy(g->r, r, sizeof g->r);
    if (kind == GIM_SEAL) stage_set_group_mode(tag, 3);   /* drawn by gim_seal_draw only */
    else if (attached) for (p = 0; p < GIM_SWITCH_PARTS; ++p) stage_set_group_mode(tag + p, 2);   /* until placed */
}

static Gim *find(int kind, int number) {
    int i;
    for (i = 0; i < gim_count; ++i) if (gims[i].kind == kind && gims[i].number == number) return &gims[i];
    return 0;
}
int gim_has_switch(int number) { return find(GIM_SWITCH, number) != 0; }
int gim_has_seal(int number) { return find(GIM_SEAL, number) != 0; }
int gim_switch_number(int k) {
    int i;
    for (i = 0; i < gim_count; ++i) if (gims[i].kind == GIM_SWITCH && k-- == 0) return gims[i].number;
    return -1;
}
int gim_seal_at_door(int door) {
    int i;
    for (i = 0; i < gim_count; ++i) if (gims[i].kind == GIM_SEAL && gims[i].door == door) return gims[i].number;
    return -1;
}

/* 3 x 4 row-major matrices: a = b * c. */
static void mul(float *a, const float *b, const float *c) {
    float t[12];
    int i, k;
    for (i = 0; i < 3; ++i) {
        for (k = 0; k < 3; ++k) t[i * 4 + k] = b[i * 4] * c[k] + b[i * 4 + 1] * c[4 + k] + b[i * 4 + 2] * c[8 + k];
        t[i * 4 + 3] = b[i * 4] * c[3] + b[i * 4 + 1] * c[7] + b[i * 4 + 2] * c[11] + b[i * 4 + 3];
    }
    memcpy(a, t, sizeof t);
}
static void place(float *m, const float o[3], const float r[9]) {
    int i;
    for (i = 0; i < 3; ++i) { m[i * 4] = r[i * 3]; m[i * 4 + 1] = r[i * 3 + 1]; m[i * 4 + 2] = r[i * 3 + 2]; m[i * 4 + 3] = o[i]; }
}
/* The inverse of a turn-and-move. */
static void unplace(float *m, const float o[3], const float r[9]) {
    int i;
    for (i = 0; i < 3; ++i) {
        m[i * 4] = r[i]; m[i * 4 + 1] = r[3 + i]; m[i * 4 + 2] = r[6 + i];
        m[i * 4 + 3] = -(r[i] * o[0] + r[3 + i] * o[1] + r[6 + i] * o[2]);
    }
}
static void turn(float *m, int axis, float deg) {
    float a = deg * 0.0174532925f, c = cosf(a), s = sinf(a);
    memset(m, 0, sizeof(float) * 12);
    m[0] = m[5] = m[10] = 1.0f;
    if (axis == 1) { m[0] = c; m[2] = s; m[8] = -s; m[10] = c; }
    else if (axis == 2) { m[0] = c; m[1] = -s; m[4] = s; m[5] = c; }
}

void gim_switch_pose(int number, float spin, float wing, const float push[8], const float *at) {
    const Gim *g = find(GIM_SWITCH, number);
    float now[12], back[12], local[12], m[12];
    int p;
    if (!g) return;
    /* now: where it stands this frame (at: x y z yaw for one on a joint); back: from where it was baked. */
    if (at) {
        float a = at[3] * 0.0174532925f, r[9] = {cosf(a), 0.0f, sinf(a), 0.0f, 1.0f, 0.0f, -sinf(a), 0.0f, cosf(a)};
        place(now, at, r);
    } else place(now, g->o, g->r);
    if (g->attached) { memset(back, 0, sizeof back); back[0] = back[5] = back[10] = 1.0f; }
    else unplace(back, g->o, g->r);
    for (p = 0; p < GIM_SWITCH_PARTS; ++p) {
        if (p == 0) turn(local, 1, spin);          /* record 1, the hub cube: about its y by +0x850 */
        else if (p == 1) turn(local, 2, wing);     /* record 2, the disc: about z by +0x854 */
        else if (p <= 9) {
            /* blade i, baked at Rz(-45 i): out along its own y by +0x858[i] */
            float a = -45.0f * (float)(p - 2) * 0.0174532925f, d = push ? push[p - 2] : 0.0f;
            turn(local, 0, 0.0f);
            local[3] = -sinf(a) * d; local[7] = cosf(a) * d;
        } else turn(local, 0, 0.0f);
        mul(m, now, local);
        mul(m, m, back);
        stage_set_group_matrix(g->tag + p, m);
    }
}

void gim_switch_hide(int number, int hidden) {
    const Gim *g = find(GIM_SWITCH, number);
    int p;
    if (!g) return;
    for (p = 0; p < GIM_SWITCH_PARTS; ++p) stage_set_group_mode(g->tag + p, hidden ? 2 : 0);
}

/* FUN_0031d270: the board's colour, alpha up to 0x40 (half, the PS2's 0x80 being whole). Its random shimmer
 * (FUN_0031c390) is the caller's. */
/* FUN_0031d270 (SLUS_209.64 func_00313930): the colour's tint, R G B, for the board and its hand. */
static const unsigned char board_tint[3][3] = {{0x80, 0x02, 0x10}, {0x30, 0x40, 0x80}, {0x80, 0x00, 0x80}};
static const unsigned char hand_tint[3][3] = {{0x60, 0x02, 0x10}, {0x30, 0x40, 0x80}, {0x80, 0x00, 0x80}};
/* The blend the game's alpha up to 0x40 gives: src * tint * alpha + dst * (1 - alpha / 2), as fixed colours. */
static void seal_blend(const unsigned char t[3], float alpha, unsigned int *src, unsigned int *dst) {
    unsigned int k, c[3], d;
    for (k = 0; k < 3; ++k) {
        unsigned int v = (unsigned int)((float)t[k] * alpha);
        c[k] = v > 255 ? 255 : v;
    }
    d = (unsigned int)(255.0f * (1.0f - 0.5f * alpha));
    *src = c[2] << 16 | c[1] << 8 | c[0];
    *dst = d << 16 | d << 8 | d;
}

void gim_seal_draw(int number, int colour, float alpha) {
    Gim *g = find(GIM_SEAL, number);
    unsigned int src, dst;
    if (!g || alpha <= 0.004f) return;
    if (alpha > 1.0f) alpha = 1.0f;
    g->shown = alpha;
    g->colour = (short)(colour >= 0 && colour <= 2 ? colour : 0);
    seal_blend(board_tint[g->colour], alpha, &src, &dst);
    stage_draw_group(g->tag, src, dst);
}

/* ---- A seal's hand (its bmodel: tools/prepare_seal_hand.py). It comes out of the board when Dante is within 250 of
 * the seal while it's up (FUN_0031d4b0 / SLUS_209.64 func_00313b70: hand motion 0 from its start), plays the motion
 * once (frames 1-100) and goes, and can come again 30 frames later (func_003136b0). The 75-frame timer func_00313b70
 * sets and the hand's own fades are inferred: it fades in over its first 10 frames and out over its last 10. It's drawn
 * as the board is, tinted (red 0x40100260) and blended, with the board's texture, skinned on its 18-bone rig. */
#include <pspgu.h>
#include <pspgum.h>
#include <pspkernel.h>
#include "motion.h"
#include "seal_hand_runtime.h"
#ifndef DP_COUNT_seal_hand_motion
#define DP_COUNT_seal_hand_motion (sizeof seal_hand_motion / sizeof seal_hand_motion[0])   /* compiled in: its own length */
#endif
#define HAND_REACH 250.0f
#define HAND_REST 30.0f
static Motion hand_motion;
static int hand_ready = -1;

void gim_seals_update(const float at[3], float frames) {
    int i;
    if (hand_ready < 0) hand_ready = motion_parse_blob("seal-hand", seal_hand_motion, DP_COUNT_seal_hand_motion, &hand_motion, 0);
    for (i = 0; i < gim_count; ++i) {
        Gim *g = &gims[i];
        float dx, dy, dz;
        if (g->kind != GIM_SEAL || g->hand < 0) continue;
        if (g->hand_frame > 0.0f) {
            g->hand_frame += frames;
            if (g->hand_frame > hand_motion.end_frame || g->shown <= 0.0f) { g->hand_frame = 0.0f; g->hand_rest = HAND_REST; }
        } else if (g->hand_rest > 0.0f) g->hand_rest -= frames;
        else if (hand_ready > 0 && g->shown >= 0.6f) {   /* faded in (the shimmer takes the board to 0.7-1) */
            dx = at[0] - g->o[0]; dy = at[1] - g->o[1]; dz = at[2] - g->o[2];
            /* Across the floor [inferred]: the board's middle stands 120-200 above it, so a 3-D 250 would want him in
             * the door. */
            if (dx * dx + dz * dz < HAND_REACH * HAND_REACH && fabsf(dy) < 400.0f) g->hand_frame = hand_motion.loop_start > 0.0f ? hand_motion.loop_start : 1.0f;
        }
        g->shown = 0.0f;   /* gim_seal_draw sets it again while the board is up */
    }
}

typedef struct { float m[3][3]; } HandM3;
static void hand_euler(HandM3 *o, float x, float y, float z) {   /* R = Rz * Ry * Rx (motion.h) */
    float cx = cosf(x), sx = sinf(x), cy = cosf(y), sy = sinf(y), cz = cosf(z), sz = sinf(z);
    o->m[0][0] = cz * cy; o->m[0][1] = cz * sy * sx - sz * cx; o->m[0][2] = cz * sy * cx + sz * sx;
    o->m[1][0] = sz * cy; o->m[1][1] = sz * sy * sx + cz * cx; o->m[1][2] = sz * sy * cx - cz * sx;
    o->m[2][0] = -sy;     o->m[2][1] = cy * sx;                o->m[2][2] = cy * cx;
}
static void hand_mul(HandM3 *o, const HandM3 *a, const HandM3 *b) {
    int i, j;
    for (i = 0; i < 3; ++i)
        for (j = 0; j < 3; ++j) o->m[i][j] = a->m[i][0] * b->m[0][j] + a->m[i][1] * b->m[1][j] + a->m[i][2] * b->m[2][j];
}

/* The hand skinned at one motion frame, kept until the frame changes (it moves on each logic tick, every other frame
 * drawn), so its 1114 vertices are skinned at most once a tick. */
typedef struct { float u, v, x, y, z; } HandVertex;
static HandVertex hand_skinned[SEAL_HAND_VERTICES] __attribute__((aligned(16)));
static float hand_skinned_frame = -1.0f;

static void hand_skin(float f, HandVertex *out) {
    static MotionSample sample;
    HandM3 rot[SEAL_HAND_BONES], local;
    float pos[SEAL_HAND_BONES][3];
    int i, j, k;
    motion_sample(&hand_motion, fminf(f, hand_motion.end_frame), &sample);
    for (i = 0; i < SEAL_HAND_BONES; ++i) {
        float r[3], t[3];
        int parent = seal_hand_parent[i];
        for (k = 0; k < 3; ++k) {
            r[k] = sample.has_rot[i][k] ? sample.rot[i][k] : 0.0f;
            t[k] = sample.has_trans[i][k] ? sample.trans[i][k] : seal_hand_local[i][k];
        }
        hand_euler(&local, r[0], r[1], r[2]);
        if (parent < 0 || parent >= i) { rot[i] = local; memcpy(pos[i], t, sizeof t); }
        else {
            hand_mul(&rot[i], &rot[parent], &local);
            for (k = 0; k < 3; ++k)
                pos[i][k] = pos[parent][k] + rot[parent].m[k][0] * t[0] + rot[parent].m[k][1] * t[1] + rot[parent].m[k][2] * t[2];
        }
    }
    for (i = 0; i < SEAL_HAND_VERTICES; ++i) {
        const float *v = seal_hand_vertex[i];
        float res[3] = {0.0f, 0.0f, 0.0f};
        for (j = 0; j < 3; ++j) {
            int b = seal_hand_skin[i][j], w = seal_hand_skin[i][j + 3];
            float d[3];
            if (!w || b >= SEAL_HAND_BONES) continue;
            d[0] = v[2] - seal_hand_world[b][0]; d[1] = v[3] - seal_hand_world[b][1]; d[2] = v[4] - seal_hand_world[b][2];
            for (k = 0; k < 3; ++k)
                res[k] += (float)w * (1.0f / 31.0f) * (pos[b][k] + rot[b].m[k][0] * d[0] + rot[b].m[k][1] * d[1] + rot[b].m[k][2] * d[2]);
        }
        out[i].u = v[0]; out[i].v = v[1]; out[i].x = res[0]; out[i].y = res[1]; out[i].z = res[2];
    }
    sceKernelDcacheWritebackRange(out, sizeof(HandVertex) * SEAL_HAND_VERTICES);
}

/* first: the first hand drawn this frame (it may use the cache; a second at another frame skins into the list). */
static void hand_draw(const Gim *g, int first) {
    float f = g->hand_frame, alpha, m[12];
    ScePspFMatrix4 world;
    unsigned int src, dst;
    const HandVertex *verts = hand_skinned;
    alpha = fminf(1.0f, fminf((f - 1.0f) / 10.0f, (hand_motion.end_frame - f) / 10.0f));
    alpha = fmaxf(0.0f, alpha) * g->shown;
    if (alpha <= 0.004f || !stage_bind_texture(g->hand)) return;
    if (first && f != hand_skinned_frame) { hand_skin(f, hand_skinned); hand_skinned_frame = f; }
    else if (!first && f != hand_skinned_frame) {
        HandVertex *v = (HandVertex *)sceGuGetMemory(sizeof(HandVertex) * SEAL_HAND_VERTICES);
        hand_skin(f, v);
        verts = v;
    }
    place(m, g->o, g->r);
    memset(&world, 0, sizeof world);
    world.x.x = m[0]; world.y.x = m[1]; world.z.x = m[2];  world.w.x = m[3];
    world.x.y = m[4]; world.y.y = m[5]; world.z.y = m[6];  world.w.y = m[7];
    world.x.z = m[8]; world.y.z = m[9]; world.z.z = m[10]; world.w.z = m[11];
    world.w.w = 1.0f;
    seal_blend(hand_tint[g->colour], alpha, &src, &dst);
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadMatrix(&world);
    sceGuDisable(GU_LIGHTING);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthMask(GU_TRUE);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
    sceGuColor(0xffffffffu);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, src, dst);
    sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_INDEX_16BIT | GU_TRANSFORM_3D,
                    SEAL_HAND_INDICES, seal_hand_index, verts);
    sceGumLoadIdentity();
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuDisable(GU_BLEND);
    sceGuDepthMask(GU_FALSE);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuDisable(GU_TEXTURE_2D);
}

void gim_seal_hands_draw(void) {
    int i, first = 1;
    if (hand_ready <= 0) return;
    for (i = 0; i < gim_count; ++i)
        if (gims[i].kind == GIM_SEAL && gims[i].hand >= 0 && gims[i].hand_frame > 0.0f) { hand_draw(&gims[i], first); first = 0; }
}

/* ---- Key items (CItemKey): the game's V160 from static_effect.pac, looping at the item (FUN_00428600). A caller
 * names each item lying this frame; gim_items_end_frame stops those not named (taken, or the room left). */
#include "nfx.h"
#define KEY_FX_MAX 8
static struct { float at[3]; int handle, seen; } key_fx[KEY_FX_MAX];

int gim_key_item(const float at[3]) { return gim_key_item_fx(at, 0xa0); }
/* The same, with another effect of static_effect.pac (a weapon stand's own "eff G 100": 100 | 0x8000). */
int gim_key_item_fx(const float at[3], int v) {
    int i, free_slot = -1;
    for (i = 0; i < KEY_FX_MAX; ++i) {
        if (key_fx[i].handle && !nfx_alive(key_fx[i].handle)) key_fx[i].handle = 0;
        if (key_fx[i].handle && fabsf(key_fx[i].at[0] - at[0]) < 1.0f && fabsf(key_fx[i].at[1] - at[1]) < 1.0f
            && fabsf(key_fx[i].at[2] - at[2]) < 1.0f) { key_fx[i].seen = 1; return 1; }
        if (!key_fx[i].handle && free_slot < 0) free_slot = i;
    }
    if (free_slot < 0) return 0;
    key_fx[free_slot].handle = nfx_spawn(NFX_STATIC, v, at, 0.0f, 1);
    if (!key_fx[free_slot].handle) return 0;
    memcpy(key_fx[free_slot].at, at, sizeof key_fx[free_slot].at);
    key_fx[free_slot].seen = 1;
    return 1;
}

void gim_items_end_frame(void) {
    int i;
    for (i = 0; i < KEY_FX_MAX; ++i) {
        if (key_fx[i].handle && !key_fx[i].seen) { nfx_kill(key_fx[i].handle); key_fx[i].handle = 0; }
        key_fx[i].seen = 0;
    }
}

void gim_items_reset(void) { memset(key_fx, 0, sizeof key_fx); }

/* ---- A crest switch's sounds (CStageSetSwitch; the room's bank, type 8, played with bank 0x20). A hit plays 0x14 and
 * re-arms the run-down (+0x823); when the 120-frame window runs out, 0x1a once. While not lit it hums by its charge
 * (timer +0x840): none at 0, up to 100 0x17 every 25 frames, up to 200 0x18 every 15, above 0x19 every 5. */
#include "sfx.h"
void gim_switch_hit_sound(GimSwitchSound *s) {
    sfx_play_room(0x14, 0x20, 0.0f, 1.0f);
    s->down_armed = 1;
}
void gim_switch_sounds(GimSwitchSound *s, float charge, float window, int lit, float frames) {
    if (lit) return;
    if (window <= 0.0f && s->down_armed) { sfx_play_room(0x1a, 0x20, 0.0f, 1.0f); s->down_armed = 0; }
    s->hum -= frames;
    if (charge <= 0.0f || s->hum > 0.0f) return;
    if (charge <= 100.0f) { sfx_play_room(0x17, 0x20, 0.0f, 1.0f); s->hum = 25.0f; }
    else if (charge <= 200.0f) { sfx_play_room(0x18, 0x20, 0.0f, 1.0f); s->hum = 15.0f; }
    else { sfx_play_room(0x19, 0x20, 0.0f, 1.0f); s->hum = 5.0f; }
}

/* ---- Turning props (gimmicks.spin_parts: 205's and 207's bladed pillars): each part turned about y through its
 * set's place at its motion's rate, the motion's frame advancing a frame a frame (a loop of 240). */
#define SPIN_MAX 48
static struct { short tag; float x, z, rate; } spins[SPIN_MAX];
static int spin_count;
static float spin_frame;
void gim_spins_clear(void) { spin_count = 0; spin_frame = 0.0f; }
void gim_spin_add(int tag, float x, float z, float rate) {
    if (spin_count >= SPIN_MAX) return;
    spins[spin_count].tag = (short)tag; spins[spin_count].x = x; spins[spin_count].z = z; spins[spin_count].rate = rate;
    ++spin_count;
}
void gim_spins_update(float frames) {
    int i;
    spin_frame = fmodf(spin_frame + frames, 240.0f);
    for (i = 0; i < spin_count; ++i) {
        float a = spins[i].rate * spin_frame, c = cosf(a), s = sinf(a), x = spins[i].x, z = spins[i].z;
        /* Ry as gimmicks._rotation: (c 0 s; 0 1 0; -s 0 c), about (x, z). */
        float m[12] = {c, 0.0f, s, x - c * x - s * z, 0.0f, 1.0f, 0.0f, 0.0f, -s, 0.0f, c, z + s * x - c * z};
        stage_set_group_matrix(spins[i].tag, m);
    }
}

/* CStageSetSwitch's effects, from the room's own pack (the game's bank 3: NFX_ROOM). A lit flame i is V0x181 (FUN_00306870): looping, x0.3, at
 * Rz(-45 i) (0, 85 + push, 8) on the switch and following it, red (0x80, 0x30, 0x30) or blue (0x30, 0x30, 0x80) in rooms
 * 202, 212, 226 and 227 (the room at 0x1d0d738, read as the flame is made: its colour bytes +0x9c-0x9e are written
 * nowhere else, so a flame never changes colour, and Mission 6's 124 is red). Lit (FUN_003065a0): E0xf4 once at
 * (0, -6, 0), and E0x10b staying on it. */
void gim_switch_effects(GimSwitchFx *fx, const float at[4], const float push[8], int lit, int blue) {
    float a = at[3] * 0.0174533f, ux = sinf(a), uz = cosf(a), sx = uz, sz = -ux;
    int i;
    for (i = 0; i < 8; ++i) {
        float t = -45.0f * i * 0.0174533f, c = cosf(t), s = sinf(t), y = 85.0f + push[i];
        /* The switch's axes: x its side, y up, z its face's normal; the flame's turned by Rz(t). */
        float m[3][3] = {{sx * c, -sx * s, ux}, {s, c, 0.0f}, {sz * c, -sz * s, uz}};
        float p[3] = {at[0] + ux * 8.0f - sx * s * y, at[1] + c * y, at[2] + uz * 8.0f - sz * s * y};
        if (push[i] > 0.0f) {
            if (!nfx_alive(fx->flame[i])) {
                fx->flame[i] = nfx_spawn(NFX_ROOM, 0x181, p, 0.0f, 1);
                nfx_scale(fx->flame[i], 0.3f);
                if (blue) nfx_tint(fx->flame[i], 0x30, 0x30, 0x80);
                else nfx_tint(fx->flame[i], 0x80, 0x30, 0x30);
            }
            nfx_move_frame(fx->flame[i], m, p);
        } else if (fx->flame[i]) { nfx_kill(fx->flame[i]); fx->flame[i] = 0; }
    }
    {
        float m[3][3] = {{sx, 0.0f, ux}, {0.0f, 1.0f, 0.0f}, {sz, 0.0f, uz}};
        float p[3] = {at[0], at[1] - 6.0f, at[2]}, o[3] = {at[0], at[1], at[2]};
        if (lit && fx->seen && !fx->was_lit) {
            int h = nfx_spawn_e(NFX_ROOM, 0xf4, p, 0.0f, 0);
            nfx_move_frame(h, m, p);
        }
        if (lit) {
            if (!nfx_alive(fx->lit)) fx->lit = nfx_spawn_e(NFX_ROOM, 0x10b, o, 0.0f, 1);
            nfx_move_frame(fx->lit, m, o);
        } else if (fx->lit) { nfx_kill(fx->lit); fx->lit = 0; }
        fx->was_lit = lit;
        fx->seen = 1;
    }
}
