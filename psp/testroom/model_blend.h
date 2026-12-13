#ifndef DMC3_MODEL_BLEND_H
#define DMC3_MODEL_BLEND_H
/* A model object's draw state (Dmc3ModelObject.blend; tools/prepare_skinned_model.py object_blend, from its record's
 * word at +8, which the game turns into the object's GS registers: FUN_00199c40 / 0019c130, FUN_00199380). Bits 0-3:
 * 0 opaque, 1 alpha blend (ALPHA table 0x58ddf0 entries 1 and 4), 2 additive (Cs*As + Cd: eye glows, Cerberus's ice),
 * 3 subtractive (Cd - Cs*As: Arkham's veins, the Abyss's overlay). A blended object writes depth only with
 * MODEL_BLEND_DEPTH (the word's bit 20); an opaque one always does. MODEL_BLEND_UNLIT: drawn without lighting at its
 * colour (the word's 0x20 or bit 17); MODEL_BLEND_NO_FOG: not fogged (bit 16); MODEL_BLEND_VERTEX_ALPHA: its vertices'
 * own alpha (0x10; the demos' effect models). The alpha test stays the draw site's (docs/StandIns.md).
 * model_object_blend(0, was) puts back normal alpha blending, on only if it was on before (was). */
#include <pspgu.h>

#define MODEL_BLEND_MODE 0x0fu
#define MODEL_BLEND_DEPTH 0x10u
#define MODEL_BLEND_UNLIT 0x20u
#define MODEL_BLEND_VERTEX_ALPHA 0x40u
#define MODEL_BLEND_NO_FOG 0x80u

extern int model_blend_off;   /* test "noblend 1": every object drawn normal, for before / after pictures (enemy.c) */

static inline void model_object_blend(unsigned int blend, int was) {
    unsigned int mode = blend & MODEL_BLEND_MODE;
    if (mode >= 1 && mode <= 3 && !model_blend_off) {
        sceGuEnable(GU_BLEND);
        if (mode == 2) sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xffffffffu);
        else if (mode == 3) sceGuBlendFunc(GU_REVERSE_SUBTRACT, GU_SRC_ALPHA, GU_FIX, 0, 0xffffffffu);
        else sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
        sceGuDepthMask((blend & MODEL_BLEND_DEPTH) ? GU_FALSE : GU_TRUE);
        return;
    }
    sceGuDepthMask(GU_FALSE);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    if (!was) sceGuDisable(GU_BLEND);
}

/* Lighting and fog for an object (blend) after the one before (prev), restored with blend 0: lit and fog say
 * whether the draw had them on. Unlit leaves the colour the draw set (sceGuColor: its fades and shading). */
static inline void model_object_flags(unsigned int blend, unsigned int prev, int lit, int fog) {
    if (model_blend_off) return;
    if (lit && ((blend ^ prev) & MODEL_BLEND_UNLIT)) {
        if (blend & MODEL_BLEND_UNLIT) sceGuDisable(GU_LIGHTING); else sceGuEnable(GU_LIGHTING);
    }
    if (fog && ((blend ^ prev) & MODEL_BLEND_NO_FOG)) {
        if (blend & MODEL_BLEND_NO_FOG) sceGuDisable(GU_FOG); else sceGuEnable(GU_FOG);
    }
}

#endif
