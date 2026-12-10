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

/* Each statue's handles: V0x1e5 and up to seven flames. */
static int combo_fx[SETM_COMBO_COUNT > 0 ? SETM_COMBO_COUNT : 1][8];

static void joint_at(const SetmCombo *c, int k, float out[3]) {
    float a = c->yaw_deg * 0.0174533f, cs = cosf(a), sn = sinf(a);
    const float *j = c->joints[k];
    out[0] = c->pos[0] + cs * j[0] + sn * j[2];
    out[1] = c->pos[1] + j[1];
    out[2] = c->pos[2] - sn * j[0] + cs * j[2];
}

void setm_combo_fx(int room) {
    int i, k;
    for (i = 0; i < SETM_COMBO_COUNT; ++i) {
        const SetmCombo *c = &setm_combos[i];
        float yaw = c->yaw_deg * 0.0174533f, at[3];
        if (c->room != room) continue;
        if (!nfx_alive(combo_fx[i][0])) {
            joint_at(c, 0, at);
            combo_fx[i][0] = nfx_spawn(NFX_ROOM, 0x1e5, at, yaw, 1);
            nfx_tint(combo_fx[i][0], c->rgb[0], c->rgb[1], c->rgb[2]);
        }
        /* Rank r lights the last r of the cascade's seven joints. */
        for (k = 7 - c->rank; k < 7; ++k) {
            int *h = &combo_fx[i][1 + k];
            if (k < 0 || nfx_alive(*h)) continue;
            joint_at(c, setm_flame_joints[k], at);
            *h = nfx_spawn(NFX_ROOM, 0x10e | 0x8000, at, yaw, 1);
            nfx_tint(*h, c->rgb[0], c->rgb[1], c->rgb[2]);
        }
    }
}
