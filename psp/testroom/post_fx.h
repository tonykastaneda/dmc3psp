#ifndef DMC3PSP_TESTROOM_POST_FX_H
#define DMC3PSP_TESTROOM_POST_FX_H

/* The cutscenes' full-screen ScrEfc passes on the GE, as the game's FUN_001c8980 (FCS), FUN_001d0fd0 (SGA) and
 * FUN_001d3840 (BGA) build them (docs/CUTSCENES.md "ScrEfc blur and glow").
 *
 * Focus (FCS, DOF): a half-size copy of the frame blurred Power times, laid back over the frame by how far each pixel
 * is from the focus: FCS's alpha is (rel - OutStartZ) / (OutEndZ - OutStartZ) behind the focus distance (rel = depth -
 * Distance) and (-rel - InStartZ) / (InEndZ - InStartZ) in front of it, clamped to 0-1. The game writes that alpha into
 * the frame from its depth buffer through a 256-entry table; here depth-tested sprites write it into the stencil (the
 * frame's alpha) in steps, and one pass blends by it.
 *
 * Glow (SGA, BGA): the frame's colour times its green (a curve up to Alpha) times a weight per object id (the
 * ObjectId list, read from the frame's alpha: each opaque object writes its id there), shrunk to a quarter. SGA smears
 * it in DirNum directions (DirOffset + k * 360 / DirNum degrees), Feedback passes each, each pass adding a copy moved
 * by Scale / 16 quarter pixels times 1, 2, 4... at Attenuate to that power; BGA blurs it Feedback times with four
 * diagonal taps. Added to the frame at Color's alpha. */

typedef struct {
    int kind;                       /* 3 SGA, 4 BGA */
    unsigned int color;             /* ABGR, 0x80 = 1: each pass's tint; its alpha the final strength */
    unsigned char alpha;            /* the green curve's top (FUN_001eb060) */
    unsigned char feedback, detail;
    float scale, dir_num, dir_offset, attenuate;   /* SGA */
    const unsigned char *ids;       /* 128 weights by object id (0x80 = 1), 0: none glow */
} PostGlow;

#define POST_GLOW_MAX 4

typedef struct {
    int focus;                      /* 1 FCS, 2 DOF (its StartZ / EndZ as an FCS at distance 0) */
    float focus_d, out0, out1, in0, in1;   /* view distances, cm */
    int passes;                     /* Power */
    unsigned int focus_color;       /* ABGR, 0x80 = 1: the blurred copy's tint */
    int glow_count;
    PostGlow glow[POST_GLOW_MAX];   /* in their clips' order */
    float near, far;                /* the frame's projection */
} PostFx;

/* draw_buffer: the frame being drawn (relative VRAM address, as sceGuSwapBuffers returns). Call after the 3D scene,
 * before the 2D (bars, fades, subtitles). */
void post_fx_draw(void *draw_buffer, const PostFx *fx);

/* The glow's object ids: between begin and end (the 3D scene), every draw writes its id into the frame's alpha (the
 * stencil): 0x80 unless post_fx_id sets another. The frame's clear sets 0x80 (main.c). */
extern int post_fx_ids_on;
void post_fx_ids_begin(void);
void post_fx_id(unsigned int id);
void post_fx_ids_end(void);

#endif
