/* Room set models the port draws itself, and the combo statues' effects (set_models.h). */
#include <pspgu.h>
#include <pspgum.h>
#include <pspkernel.h>
#include <malloc.h>
#include <string.h>
#include <math.h>

#include "set_models.h"
#include "nfx.h"
#include "swizzle.h"
#include "set_models_runtime.h"
#include "style.h"
#include "messages.h"
#include "sfx.h"
#include "fx.h"
#include "stage.h"

/* The textures, swizzled into their own memory the first time a crystal is drawn. */
static unsigned char *swizzled[SETM_TEXTURE_COUNT > 0 ? SETM_TEXTURE_COUNT : 1];
static int ready = -1;

static int init(void) {
    int i;
    if (ready >= 0) return ready;
    ready = 0;
    for (i = 0; i < SETM_TEXTURE_COUNT; ++i) {
        const SetmTexture *t = &setm_textures[i];
        int bytes = t->width * t->height;
        swizzled[i] = memalign(16, (size_t)bytes);
        if (!swizzled[i]) return 0;
        memcpy(swizzled[i], t->pixels, (size_t)bytes);
        if (!swizzle_texture8(swizzled[i], t->width, t->height)) return 0;
    }
    sceKernelDcacheWritebackAll();
    ready = 1;
    return 1;
}

/* One mesh at a frame: axes[world][local] (columns the model's x, y, z in the world), at pos. */
static void draw_mesh_frame(const SetmMesh *m, const float axes[3][3], const float pos[3]) {
    ScePspFMatrix4 f;
    int i;
    f.x.x = axes[0][0]; f.x.y = axes[1][0]; f.x.z = axes[2][0]; f.x.w = 0.0f;
    f.y.x = axes[0][1]; f.y.y = axes[1][1]; f.y.z = axes[2][1]; f.y.w = 0.0f;
    f.z.x = axes[0][2]; f.z.y = axes[1][2]; f.z.z = axes[2][2]; f.z.w = 0.0f;
    f.w.x = pos[0]; f.w.y = pos[1]; f.w.z = pos[2]; f.w.w = 1.0f;
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadMatrix(&f);
    for (i = 0; i < m->count; ++i) {
        const SetmBatch *b = &m->batches[i];
        const SetmTexture *t = &setm_textures[b->texture];
        sceGuClutLoad(32, t->palette);
        sceGuTexImage(0, t->width, t->height, t->width, swizzled[b->texture]);
        sceGuTexFlush();
        sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, b->count, 0, b->vertices);
    }
}

static void textured_state(void) {
    sceGuEnable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuColor(0xffffffffu);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexMode(GU_PSM_T8, 0, 0, 1);
    sceGuClutMode(GU_PSM_8888, 0, 255, 0);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
}

/* A frame whose y runs along up (unit), x and z square to it. */
static void frame_along(float axes[3][3], const float up[3]) {
    float side[3] = {up[1], -up[0], 0.0f}, l, fwd[3];
    if (fabsf(up[0]) < 0.01f && fabsf(up[1]) > 0.99f) { side[0] = 1.0f; side[1] = 0.0f; side[2] = 0.0f; }
    l = sqrtf(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]);
    side[0] /= l; side[1] /= l; side[2] /= l;
    fwd[0] = side[1] * up[2] - side[2] * up[1]; fwd[1] = side[2] * up[0] - side[0] * up[2]; fwd[2] = side[0] * up[1] - side[1] * up[0];
    if (up[1] < 0.0f) { side[0] = -side[0]; side[1] = -side[1]; side[2] = -side[2]; fwd[0] = -fwd[0]; fwd[1] = -fwd[1]; fwd[2] = -fwd[2]; }
    { int k; for (k = 0; k < 3; ++k) { axes[k][0] = side[k]; axes[k][1] = up[k]; axes[k][2] = fwd[k]; } }
}

/* The hanging sphere's meshes (SETM_HANG_<room>.BIN, tools/prepare_set_models.py hang_blob), read by main as Mission
 * 16's 146 or 109 is entered: the link, then the ball worn 0-4. */
#define HANG_BATCHES 8
typedef struct { SetmMesh link, ball[5]; float top; } HangMeshes;
static HangMeshes hang;
static SetmBatch hang_batches[6][HANG_BATCHES];
static const void *hang_blob;

int setm_hang_load(const unsigned char *blob, int size) {
    const unsigned int *w = (const unsigned int *)blob;
    int m, b, at = 12;
    hang_blob = 0;
    if (!blob || size < 12 || memcmp(blob, "HNG1", 4) || w[2] != 6) return 0;
    memcpy(&hang.top, blob + 4, 4);
    for (m = 0; m < 6; ++m) {
        SetmMesh *mesh = m ? &hang.ball[m - 1] : &hang.link;
        int n = (int)*(const unsigned int *)(blob + at);
        at += 4;
        if (n > HANG_BATCHES) return 0;
        for (b = 0; b < n; ++b, at += 12) {
            const unsigned int *e = (const unsigned int *)(blob + at);
            if ((int)(e[2] + e[1] * sizeof(SetmVertex)) > size || e[0] >= SETM_TEXTURE_COUNT) return 0;
            hang_batches[m][b].vertices = (const SetmVertex *)(blob + e[2]);
            hang_batches[m][b].count = (int)e[1];
            hang_batches[m][b].texture = (int)e[0];
        }
        mesh->batches = hang_batches[m];
        mesh->count = n;
    }
    hang_blob = blob;
    return 1;
}

int setm_hang_draw(int stage, const float anchor[3], const float ball[3]) {
    const HangMeshes *h = &hang;
    float d[3], len, up[3], axes[3][3], top[3], at[3];
    int i, links;
    if (!hang_blob || stage < 0 || stage > 4 || !init()) return 0;
    d[0] = anchor[0] - ball[0]; d[1] = anchor[1] - ball[1]; d[2] = anchor[2] - ball[2];
    len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len < 1.0f) { up[0] = 0.0f; up[1] = 1.0f; up[2] = 0.0f; } else { up[0] = d[0] / len; up[1] = d[1] / len; up[2] = d[2] / len; }
    frame_along(axes, up);
    textured_state();
    /* The ball, its model's y along the chain (FUN_00396970's +0xcf0); worn to `stage` (object 10 + stage, FUN_00395ac0). */
    draw_mesh_frame(&h->ball[stage], axes, ball);
    /* The chain from the ball's top to the anchor, a link every 150 cm as in the rest pose (the game's rope of 11
     * segments, FUN_002eb830, isn't run: the links are straight) [inferred]. */
    top[0] = ball[0] + up[0] * h->top; top[1] = ball[1] + up[1] * h->top; top[2] = ball[2] + up[2] * h->top;
    links = (int)((len - h->top) / 150.0f);
    for (i = 0; i < links && i < 40; ++i) {
        at[0] = top[0] + up[0] * (75.0f + 150.0f * i); at[1] = top[1] + up[1] * (75.0f + 150.0f * i); at[2] = top[2] + up[2] * (75.0f + 150.0f * i);
        draw_mesh_frame(&h->link, axes, at);
    }
    sceGumLoadIdentity();
    return 1;
}

int setm_crystal_draw(int room, int type, const float at[3], float yaw) {
    static const int part_of[4] = {1, 2, 0, 3};   /* type 0 start, 1 end, 2 relay, 3 cover -> relay, start, end, cover */
    const SetmMesh *m = 0;
    ScePspFVector3 p = {at[0], at[1], at[2]};
    int i;
    for (i = 0; i < SETM_CRYSTAL_ROOMS; ++i) if (setm_crystals[i].room == room) m = &setm_crystals[i].parts[part_of[type & 3]];
    if (!m || !m->count || !init()) return 0;
    sceGuEnable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuColor(0xffffffffu);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexMode(GU_PSM_T8, 0, 0, 1);
    sceGuClutMode(GU_PSM_8888, 0, 255, 0);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumTranslate(&p);
    sceGumRotateY(yaw);
    for (i = 0; i < m->count; ++i) {
        const SetmBatch *b = &m->batches[i];
        const SetmTexture *t = &setm_textures[b->texture];
        sceGuClutLoad(32, t->palette);
        sceGuTexImage(0, t->width, t->height, t->width, swizzled[b->texture]);
        sceGuTexFlush();
        sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, b->count, 0, b->vertices);
    }
    sceGumLoadIdentity();
    return 1;
}

/* The combat adjudicators (CStageSetCombo, docs/NATIVE_FX.md and GAME_FLOW.md "Combat adjudicators"). */
#define COMBO_TAG 250   /* tools/prepare_stage.py COMBO_TAG: the statue baked into the stage */
static unsigned int combo_beaten;   /* by item: bit n, fragment n taken (the save keeps it) */
static int combo_room = -1, combo_now = -1, combo_glow, combo_hinted;
static float combo_gone;            /* frames since it was beaten (its exit) */

static void joint_at(const SetmCombo *c, int k, float out[3]) {
    float a = c->yaw_deg * 0.0174533f, cs = cosf(a), sn = sinf(a);
    const float *j = c->joints[k];
    out[0] = c->pos[0] + cs * j[0] + sn * j[2];
    out[1] = c->pos[1] + j[1];
    out[2] = c->pos[2] - sn * j[0] + cs * j[2];
}

static int is_beaten(const SetmCombo *c) { return c->item > 0 && c->item < 32 && (combo_beaten >> c->item & 1); }

void setm_combo_set_beaten(unsigned int bits) { combo_beaten = bits; }
unsigned int setm_combo_beaten_bits(void) { return combo_beaten; }

void setm_combo_enter(int room) {
    int i;
    combo_room = room;
    combo_now = -1;
    combo_glow = 0;
    combo_hinted = 0;
    combo_gone = -1.0f;
    for (i = 0; i < SETM_COMBO_COUNT; ++i) {
        if (setm_combos[i].room != room) continue;
        /* The parser makes no set for one already in the beaten list (FUN_00465bf8): the statue isn't there. */
        if (is_beaten(&setm_combos[i])) stage_hide_group(COMBO_TAG);
        else combo_now = i;
    }
}

int setm_combo_room_beaten(int room) {
    int i;
    for (i = 0; i < SETM_COMBO_COUNT; ++i) if (setm_combos[i].room == room) return is_beaten(&setm_combos[i]);
    return 0;
}

/* A hit effect from whichever pack holds it (the game's kind-3 search of the loaded packs), else the port's spark. */
static void spark(int v, const float at[3]) {
    if (!nfx_spawn(NFX_DANTE, v, at, 0.0f, 0) && !nfx_spawn(NFX_STATIC, v, at, 0.0f, 0)) fx_hit_spark(at);
}

int setm_combo_hit(float x, float y, float z, float yaw, float reach, int weapon) {
    const SetmCombo *c;
    float dx, dz, d, at[3];
    if (combo_now < 0 || combo_gone >= 0.0f) return 0;
    c = &setm_combos[combo_now];
    dx = c->pos[0] - x; dz = c->pos[2] - z; d = sqrtf(dx * dx + dz * dz);
    if (d > reach + 100.0f || fabsf(c->pos[1] - y) > 300.0f) return 0;
    if (d > 1.0f && (dx * sinf(yaw) + dz * cosf(yaw)) / d < 0.2f) return 0;
    at[0] = c->pos[0] - dx / (d > 1.0f ? d : 1.0f) * 60.0f; at[1] = y + 120.0f; at[2] = c->pos[2] - dz / (d > 1.0f ? d : 1.0f) * 60.0f;
    /* FUN_00467040: his weapon must be the statue's (FUN_00467350, Dante's +0x3d4c); FUN_00468380's V0x1c or V0x06,
     * sound 0x41 or 0x42 (bank 0x22). A wrong one: his blow turned back (vtable +0x34, not ported) and the hint,
     * message 31000 + the weapon (FUN_00466a60). */
    if (weapon == c->weapon) {
        spark(0x1c, at);
        sfx_play_room(0x41, 0x22, 0.0f, 1.0f);
        return 1;
    }
    spark(0x06, at);
    sfx_play_room(0x42, 0x22, 0.0f, 1.0f);
    /* Once a visit: the port's box waits for a button, the game's window doesn't [stand-in]. */
    if (!combo_hinted && msg_show(31000 + c->weapon)) combo_hinted = 1;
    return 2;
}

/* Spawn one flame: G0x10e (the ember) or G0x10f (lit), in the weapon's colour (+0x9c..+0x9e, FUN_002fd1c0). */
static void flame(const SetmCombo *c, int k, int lit) {
    float at[3];
    int h;
    joint_at(c, setm_flame_joints[k], at);
    h = nfx_spawn(NFX_ROOM, (lit ? 0x10f : 0x10e) | 0x8000, at, c->yaw_deg * 0.0174533f, 0);
    if (h) nfx_tint(h, c->rgb[0], c->rgb[1], c->rgb[2]);
}

int setm_combo_update(float frames) {
    const SetmCombo *c;
    int k, level;
    if (combo_now < 0) return 0;
    c = &setm_combos[combo_now];
    if (combo_gone >= 0.0f) return 0;   /* beaten: its model hidden, its effects playing out on their own */
    if (!combo_glow || !nfx_alive(combo_glow)) {   /* V0x1e5 on joint 0 (FUN_00467500) */
        float at[3];
        joint_at(c, 0, at);
        combo_glow = nfx_spawn(NFX_ROOM, 0x1e5, at, c->yaw_deg * 0.0174533f, 1);
        if (combo_glow) nfx_tint(combo_glow, c->rgb[0], c->rgb[1], c->rgb[2]);
    }
    /* FUN_00467f10 / FUN_00467a90: one flame for each rank Dante holds, up to the statue's, from the cascade's end;
     * each frame its ember turns into a lit flame (a new G0x10f a frame: a stream). */
    level = style_rank();
    if (level > c->rank) level = c->rank;
    for (k = 7 - level; k < 7; ++k) if (k >= 0) flame(c, k, 1);
    (void)frames;
    /* FUN_004673e0: his rank at the statue's: beaten (FUN_00466f70). */
    if (style_rank() >= c->rank) {
        /* FUN_00466ca0, state 0: FUN_004679a0 frees the glow (+0x694), plays sound 0x45 (bank 0x22) and starts
         * V0x230 in the weapon's colour and V0x22f on joint 0's frame (FUN_002086e0, bank 3: the room's pack, as
         * every adjudicator room's has them); then motion 1 is set on the statue's model and FUN_001a20e0 clears
         * its +0xa0 bit 0, which its draw tests (0x1a6338): the statue is no longer drawn. The model is freed once
         * the motion has run and its fragment is gone (states 2-3). */
        float at[3], yaw = c->yaw_deg * 0.0174533f;
        int h;
        joint_at(c, 0, at);
        combo_gone = 0.0f;
        if (c->item > 0 && c->item < 32) combo_beaten |= 1u << c->item;
        nfx_kill(combo_glow);
        combo_glow = 0;
        sfx_play_room(0x45, 0x22, 0.0f, 1.0f);
        h = nfx_spawn(NFX_ROOM, 0x230, at, yaw, 0);
        if (h) nfx_tint(h, c->rgb[0], c->rgb[1], c->rgb[2]);
        nfx_spawn(NFX_ROOM, 0x22f, at, yaw, 0);
        stage_hide_group(COMBO_TAG);
        return c->item > 0 ? c->item : -1;
    }
    return 0;
}
