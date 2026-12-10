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
    if (combo_gone >= 0.0f) {
        /* Beaten: its motion 1 isn't ported; it goes at once (FUN_00466ca0 ends in FUN_001ad290) [stand-in]. */
        return 0;
    }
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
        float at[3];
        joint_at(c, 1, at);
        combo_gone = 0.0f;
        if (c->item > 0 && c->item < 32) combo_beaten |= 1u << c->item;
        nfx_kill(combo_glow);
        combo_glow = 0;
        stage_hide_group(COMBO_TAG);
        fx_explosion(at);   /* the statue's own motion and exit aren't ported [stand-in] */
        return c->item > 0 ? c->item : -1;
    }
    return 0;
}
