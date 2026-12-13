/* The cutscenes' ScrEfc focus blur and glow on the GE (post_fx.h), from the game's own passes: FUN_001c8980 (FCS),
 * FUN_001d0fd0 (SGA), FUN_001d3840 (BGA), the tables FUN_001eb060 / FUN_001eae70. The game works at 640 x 224 (a
 * field; its vertical offsets are halved for that), here at 480 x 272: its half-size buffers are 240 x 136, its
 * quarter-size ones 120 x 68, and its offsets go across as 640 -> 480 and 448 -> 272 lines. Everything is GE work. */
#include "post_fx.h"

#include <math.h>
#include <pspge.h>
#include <pspgu.h>

#define SCR_W 480
#define SCR_H 272
#define FB_STRIDE 512
#define H_W 240
#define H_H 136
#define H_STRIDE 256
#define Q_W 120
#define Q_H 68
#define Q_STRIDE 128
/* Past the two 512 x 272 8888 frame buffers and the 16-bit depth buffer (main.c: 0x154000 in all), to 0x1be000. A
 * buffer has a few spare rows, so a bilinear tap at its last row doesn't read the next one's. */
#define H_A ((void *)0x154000)   /* 256 x 140 */
#define H_B ((void *)0x177000)
#define Q_0 ((void *)0x19a000)   /* 128 x 72 */
#define Q_1 ((void *)0x1a3000)
#define Q_2 ((void *)0x1ac000)
#define Q_3 ((void *)0x1b5000)

/* One PS2 quarter pixel across (4 of its 640) in this quarter buffer's pixels, and one quarter row (4 field lines, 8
 * of its 448) down. */
#define PS2_QX (3.0f / 4.0f)
#define PS2_QY (8.0f * 272.0f / 448.0f / 4.0f)

typedef struct { float u, v, x, y, z; } PostVertex;
#define POST_VTYPE (GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D)
typedef struct { float x, y, z; } FlatVertex;
#define FLAT_VTYPE (GU_VERTEX_32BITF | GU_TRANSFORM_2D)

int post_fx_ids_on;

static void *abs_vram(void *rel) { return (void *)((unsigned int)sceGeEdramGetAddr() + (unsigned int)rel); }

static void sprite(float u0, float v0, float u1, float v1, float x0, float y0, float x1, float y1, float z) {
    PostVertex *v = (PostVertex *)sceGuGetMemory(2 * sizeof(PostVertex));
    v[0].u = u0; v[0].v = v0; v[0].x = x0; v[0].y = y0; v[0].z = z;
    v[1].u = u1; v[1].v = v1; v[1].x = x1; v[1].y = y1; v[1].z = z;
    sceGuDrawArray(GU_SPRITES, POST_VTYPE, 2, 0, v);
}

static void flat(float z) {
    FlatVertex *v = (FlatVertex *)sceGuGetMemory(2 * sizeof(FlatVertex));
    v[0].x = 0; v[0].y = 0; v[0].z = z;
    v[1].x = SCR_W; v[1].y = SCR_H; v[1].z = z;
    sceGuDrawArray(GU_SPRITES, FLAT_VTYPE, 2, 0, v);
}

static void target(void *rel, int stride, int w, int h) {
    sceGuDrawBufferList(GU_PSM_8888, rel, stride);
    sceGuOffset(2048 - (w / 2), 2048 - (h / 2));
    sceGuViewport(2048, 2048, w, h);
    sceGuScissor(0, 0, w, h);
}

/* A buffer as an 8888 texture; size the power of two it's declared as. */
static void source(void *rel, int size, int stride, int linear) {
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, size, size, stride, abs_vram(rel));
    sceGuTexFilter(linear ? GU_LINEAR : GU_NEAREST, linear ? GU_LINEAR : GU_NEAREST);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFlush();
}

/* A buffer read as 32-bit indices into a 256-entry 8888 table, the index one byte of each pixel (shift 8: green;
 * 24: alpha, the stencil), as the game reads its buffers through a CLUT (PSMT8H, its channel shuffles). */
static void source_indexed(void *rel, int size, int stride, int shift, const unsigned int *table) {
    sceGuClutMode(GU_PSM_8888, shift, 0xff, 0);
    sceGuClutLoad(256 / 8, table);
    sceGuTexMode(GU_PSM_T32, 0, 0, 0);
    sceGuTexImage(0, size, size, stride, abs_vram(rel));
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFlush();
}

static unsigned int *new_table(void) {
    unsigned int at = (unsigned int)sceGuGetMemory(256 * 4 + 64);
    return (unsigned int *)((at + 63) & ~63u);
}

/* The colour as a texture tint where 0x80 = 1 (the PS2's): with the fragment doubled, the byte as it is. */
static void tint(unsigned int abgr) {
    sceGuEnable(GU_FRAGMENT_2X);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGB);
    sceGuColor(abgr | 0xff000000u);
}

static void untinted(void) {
    sceGuDisable(GU_FRAGMENT_2X);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuColor(0xffffffffu);
}

static unsigned int fix_of(float k) {   /* a blend factor 0-1 as a GU_FIX colour */
    unsigned int b = k <= 0.0f ? 0u : k >= 1.0f ? 255u : (unsigned int)(k * 255.0f + 0.5f);
    return b | b << 8 | b << 16;
}

/* The frame at half size (FUN_001e9350's copy): one bilinear sample at the corner of each 2 x 2. */
static void shrink_half(void *frame, void *to) {
    target(to, H_STRIDE, H_W, H_H);
    source(frame, 512, FB_STRIDE, 1);
    untinted();
    sceGuDisable(GU_BLEND);
    sprite(0, 0, SCR_W, SCR_H, 0, 0, H_W, H_H, 0);
}

/* FCS's blur pass (FUN_001c8980): copied across with the texture a texel's half off, then back the other way, the
 * bilinear filter averaging each 2 x 2: a [1 2 1] / 4 each way. */
static void blur_half(void) {
    untinted();
    sceGuDisable(GU_BLEND);
    target(H_B, H_STRIDE, H_W, H_H);
    source(H_A, 256, H_STRIDE, 1);
    sprite(0.5f, 0.5f, H_W + 0.5f, H_H + 0.5f, 0, 0, H_W, H_H, 0);
    target(H_A, H_STRIDE, H_W, H_H);
    source(H_B, 256, H_STRIDE, 1);
    sprite(-0.5f, -0.5f, H_W - 0.5f, H_H - 0.5f, 0, 0, H_W, H_H, 0);
}

/* The depth buffer's value for a view distance d (main.c: sceGuDepthRange(65535, 0), sceGumPerspective). */
static float depth_at(float d, float n, float f) {
    float ndc;
    if (d < n) d = n;
    ndc = (f + n) / (f - n) - 2.0f * f * n / ((f - n) * d);
    return 32767.5f - 32767.5f * ndc;
}

/* FCS's alpha at a view distance (FUN_001ca4c0's table): 0-1. */
static float focus_alpha(const PostFx *fx, float d) {
    float rel = d - fx->focus_d, a, span;
    if (rel < 0.0f) { span = fx->in1 - fx->in0; a = span != 0.0f ? (-rel - fx->in0) / span : (-rel >= fx->in0 ? 1.0f : 0.0f); }
    else { span = fx->out1 - fx->out0; a = span != 0.0f ? (rel - fx->out0) / span : (rel >= fx->out0 ? 1.0f : 0.0f); }
    return a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
}

static unsigned int stencil_of(float a) { return (unsigned int)(a * (127.0f / 128.0f) * 255.0f + 0.5f); }

/* The focus: the blurred half-size copy over the frame by FCS's alpha. The alpha goes into the frame's stencil in
 * steps (a depth-tested sprite per step, from near to far, each setting the alpha from its distance on), three steps
 * across each slope, then one pass blends by it. */
static void focus(void *frame, const PostFx *fx) {
    float marks[16], cut[40];
    int n = 0, i, k, cuts = 0;
    float bp[5] = {fx->focus_d - fx->in1, fx->focus_d - fx->in0, fx->focus_d, fx->focus_d + fx->out0, fx->focus_d + fx->out1};
    shrink_half(frame, H_A);
    for (i = 0; i < fx->passes && i < 16; ++i) blur_half();

    /* The distances where the alpha bends, in order, within the view. */
    marks[n++] = fx->near;
    for (i = 0; i < 5; ++i) if (bp[i] > fx->near && bp[i] < fx->far) marks[n++] = bp[i];
    marks[n++] = fx->far;
    for (i = 1; i < n; ++i) for (k = i; k > 0 && marks[k] < marks[k - 1]; --k) { float t = marks[k]; marks[k] = marks[k - 1]; marks[k - 1] = t; }
    for (i = 0; i + 1 < n; ++i) {
        int steps = fabsf(focus_alpha(fx, marks[i] + 0.01f) - focus_alpha(fx, marks[i + 1] - 0.01f)) > 0.01f ? 3 : 1;
        for (k = 0; k < steps; ++k) cut[cuts++] = marks[i] + (marks[i + 1] - marks[i]) * (float)k / (float)steps;
    }
    cut[cuts] = fx->far;

    target(frame, FB_STRIDE, SCR_W, SCR_H);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_STENCIL_TEST);
    sceGuStencilOp(GU_KEEP, GU_KEEP, GU_REPLACE);
    sceGuPixelMask(0x00ffffffu);   /* the stencil only */
    sceGuDepthMask(GU_TRUE);
    {
        unsigned int last = 0xffffffffu;
        for (i = 0; i < cuts; ++i) {
            /* Each step: the alpha at its middle, for everything at least as far as its start. */
            unsigned int s = stencil_of(focus_alpha(fx, (cut[i] + cut[i + 1]) * 0.5f));
            if (s == last) continue;
            last = s;
            if (i == 0) sceGuDisable(GU_DEPTH_TEST);
            else { sceGuEnable(GU_DEPTH_TEST); sceGuDepthFunc(GU_GEQUAL); }
            sceGuStencilFunc(GU_ALWAYS, (int)s, 0xff);
            flat(i == 0 ? 0.0f : depth_at(cut[i], fx->near, fx->far));
        }
    }
    sceGuPixelMask(0);
    sceGuDisable(GU_STENCIL_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    /* The blurred copy in Color, by the frame's alpha: (Cs - Cd) * Ad + Cd, as the game's ALPHA 0x44. */
    source(H_A, 256, H_STRIDE, 1);
    tint(fx->focus_color);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_DST_ALPHA, GU_ONE_MINUS_DST_ALPHA, 0, 0);
    sceGuPixelMask(0xff000000u);
    sprite(0, 0, H_W, H_H, 0, 0, SCR_W, SCR_H, 0);
    sceGuPixelMask(0);
}

/* The glow's source in Q_0: the frame at half size, times its green through the curve (FUN_001eb060: 0 at 0, Alpha at
 * 255, as the game's Cd * As / 0x80), times each pixel's object weight (FUN_001eae70: an alpha up to 0x80 the list's
 * first, 0x81 + k its entry k + 1; the game's mask pass), then shrunk to a quarter. Both products are a doubled
 * multiply (src * dst + dst * src), the PS2's 0x80 = 1. */
static void glow_source(void *frame, const PostGlow *g) {
    unsigned int *curve = new_table(), *mask = new_table();
    int i;
    for (i = 0; i < 256; ++i) {
        int frac = (i * 0x80) / 255, v = (frac * (int)g->alpha) >> 7;
        int w = g->ids ? g->ids[i <= 0x80 ? 0 : i - 0x80] : 0;
        curve[i] = (unsigned int)v * 0x01010101u;
        mask[i] = (unsigned int)w * 0x01010101u;
    }
    shrink_half(frame, H_A);
    target(H_B, H_STRIDE, H_W, H_H);
    source(H_A, 256, H_STRIDE, 0);
    sprite(0, 0, H_W, H_H, 0, 0, H_W, H_H, 0);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_DST_COLOR, GU_SRC_COLOR, 0, 0);
    source_indexed(H_A, 256, H_STRIDE, 8, curve);
    sprite(0, 0, H_W, H_H, 0, 0, H_W, H_H, 0);
    source_indexed(frame, 512, FB_STRIDE, 24, mask);
    sprite(0, 0, SCR_W, SCR_H, 0, 0, H_W, H_H, 0);
    sceGuDisable(GU_BLEND);
    target(Q_0, Q_STRIDE, Q_W, Q_H);
    source(H_B, 256, H_STRIDE, 1);
    sprite(0, 0, H_W, H_H, 0, 0, Q_W, Q_H, 0);
}

/* A quarter buffer drawn into the current target moved by (dx, dy) of its pixels. */
static void moved(float dx, float dy) { sprite(0, 0, Q_W, Q_H, dx, dy, Q_W + dx, Q_H + dy, 0); }

/* SGA (FUN_001d0fd0): per direction, Feedback passes from the source, each a copy in Color plus the copy moved by
 * step * (Scale cos, Scale sin) / 16 quarter pixels (step 1, 2, 4...) at Attenuate ^ step; each direction's streak
 * added into Q_3. Returns Q_3. */
static void *glow_streaks(const PostGlow *g) {
    int dirs = (int)g->dir_num, d, f;
    float angle = g->dir_offset * 3.1415925f * 2.0f / 360.0f;
    target(Q_3, Q_STRIDE, Q_W, Q_H);
    sceGuClearColor(0);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    for (d = 0; d < dirs && d < 16; ++d) {
        void *from = Q_0, *to = Q_1;
        int ix = (int)(g->scale * cosf(angle)), iy = (int)(g->scale * sinf(angle));
        if (!g->detail) iy >>= 1;   /* the field's rows: half the offset in the game's quarter buffer */
        for (f = 0; f < g->feedback && f < 12; ++f) {
            int step = 1 << f;
            float dx = (float)(ix * step) / 16.0f * PS2_QX;
            float dy = (float)(iy * step) / 16.0f * (g->detail ? PS2_QY * 0.5f : PS2_QY);
            target(to, Q_STRIDE, Q_W, Q_H);
            source(from, 128, Q_STRIDE, 1);
            tint(g->color);
            sceGuDisable(GU_BLEND);
            moved(0, 0);
            sceGuEnable(GU_BLEND);
            sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, fix_of(powf(g->attenuate, (float)step)), 0xffffff);
            moved(dx, dy);
            from = to;
            to = to == Q_1 ? Q_2 : Q_1;
        }
        target(Q_3, Q_STRIDE, Q_W, Q_H);
        source(from, 128, Q_STRIDE, 1);
        untinted();
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0xffffff, 0xffffff);
        moved(0, 0);
        angle += 6.283185f / (float)dirs;
    }
    return Q_3;
}

/* BGA (FUN_001d3840): Feedback passes, each the sum of four diagonal taps in Color, (k + 1) / 2 quarter pixels across
 * and (k + 1) / 4 quarter rows down on pass k. Returns the last. */
static void *glow_blur(const PostGlow *g) {
    void *from = Q_0, *to = Q_1;
    float ux = g->detail ? PS2_QX * 0.5f : PS2_QX, uy = g->detail ? PS2_QY * 0.5f : PS2_QY;
    int k, t;
    for (k = 0; k < g->feedback && k < 12; ++k) {
        float dx = (float)(8 + 8 * k) / 16.0f * ux, dy = (float)(4 + 4 * k) / 16.0f * uy;
        static const float sx[4] = {-1, 1, -1, 1}, sy[4] = {-1, -1, 1, 1};
        target(to, Q_STRIDE, Q_W, Q_H);
        source(from, 128, Q_STRIDE, 1);
        tint(g->color);
        for (t = 0; t < 4; ++t) {
            if (t == 0) sceGuDisable(GU_BLEND);
            else { sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0xffffff, 0xffffff); }
            moved(sx[t] * dx, sy[t] * dy);
        }
        from = to;
        to = to == Q_1 ? Q_2 : Q_1;
    }
    return from;
}

static void glow(void *frame, const PostGlow *g) {
    void *result;
    glow_source(frame, g);
    result = g->kind == 3 ? glow_streaks(g) : glow_blur(g);
    /* Added to the frame at Color's alpha (ALPHA 0x68 with FIX = Color >> 24), the stencil left alone. */
    target(frame, FB_STRIDE, SCR_W, SCR_H);
    source(result, 128, Q_STRIDE, 1);
    untinted();
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, fix_of((float)(g->color >> 24) / 128.0f), 0xffffff);
    sceGuPixelMask(0xff000000u);
    sprite(0, 0, Q_W, Q_H, 0, 0, SCR_W, SCR_H, 0);
    sceGuPixelMask(0);
}

void post_fx_draw(void *draw_buffer, const PostFx *fx) {
    int i;
    if (!fx || (!fx->focus && !fx->glow_count)) return;
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_STENCIL_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuDepthMask(GU_TRUE);
    /* The glows first: they read the object ids that the focus's alpha then overwrites (the game draws its effects in
     * the order its clips took their slots; a cut's SGA / BGA come before its FCS in every set file). */
    for (i = 0; i < fx->glow_count && i < POST_GLOW_MAX; ++i) glow(draw_buffer, &fx->glow[i]);
    if (fx->focus) focus(draw_buffer, fx);
    /* As the frame had it for the 2D after. */
    target(draw_buffer, FB_STRIDE, SCR_W, SCR_H);
    untinted();
    sceGuDisable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuDepthMask(GU_FALSE);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);   /* a CLUT texture after reads its index from bit 0 again */
}

void post_fx_ids_begin(void) {
    post_fx_ids_on = 1;
    sceGuEnable(GU_STENCIL_TEST);
    sceGuStencilFunc(GU_ALWAYS, 0x80, 0xff);
    sceGuStencilOp(GU_KEEP, GU_KEEP, GU_REPLACE);
}

void post_fx_id(unsigned int id) {
    if (post_fx_ids_on) sceGuStencilFunc(GU_ALWAYS, (int)(id ? id : 0x80u), 0xff);
}

void post_fx_ids_end(void) {
    if (!post_fx_ids_on) return;
    post_fx_ids_on = 0;
    sceGuDisable(GU_STENCIL_TEST);
}
