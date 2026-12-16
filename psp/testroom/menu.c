#include "menu.h"

#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspiofilemgr.h>
#include <psppower.h>
#include <psputils.h>

#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "dpack.h"
#include "menu_runtime.h"
#include "gallery_runtime.h"
#include "result.h"
#include "sfx.h"
#include "bloody_palace.h"
#include "options.h"

#define SCR_W 480
#define SCR_H 272
/* The art fills +-256 x +-192 in the game's screen units, at 4:3. Here heights fit the screen and the
 * layout spreads to its width: an item's centre moves out, but the item keeps its true proportions. */
#define UNIT ((float)MENU_ART_H / 384.0f)
#define SPREAD (((float)SCR_W / UNIT / 2.0f) / 256.0f)
#define EDGE_UNITS ((float)SCR_W / UNIT / 2.0f - 256.0f)   /* how far a +-256 layer moves to the screen's edge */
#define ART_LEFT 0
#define FADE_FRAMES 15
#define DIM 0xff707070
#define BRIGHT 0xffffffff
#define LOCKED 0x60ffffff
#define MENU_MISSIONS 20
#define MENU_MODES 6
static unsigned int mission_masks[MENU_MODES] = {1u, 1u, 1u, 1u, 1u, 1u};
static int modes_open = 1 << 1;   /* Mission Select's mode rows that are open (FUN_004a1090's row mask) */
void menu_set_mission_masks(const unsigned int masks[6], int open_modes) {
    int k;
    for (k = 0; k < MENU_MODES; ++k) mission_masks[k] = masks[k] | 1u;
    modes_open = open_modes | 1 << 1;   /* Normal always; bit 6 Bloody Palace */
}
static int mission_available(int mission, int difficulty) {
    return mission >= 1 && mission <= MENU_MISSIONS && (mission_masks[difficulty] & (1u << (mission - 1)));
}
static int next_mission(int current, int step, int difficulty) {
    do { current += step; if(current<1)current=MENU_MISSIONS; if(current>MENU_MISSIONS)current=1; }
    while (!mission_available(current, difficulty));
    return current;
}

typedef struct {
    char magic[4];
    unsigned int images, atlases, groups, quads;
    unsigned int image_table, atlas_table, group_table, quad_table;
} Header;
typedef struct { unsigned int width, height, palette, pixels; } Atlas;
typedef struct { unsigned int first, count; } Group;
typedef struct { unsigned int atlas; float u0, v0, u1, v1, x0, y0, x1, y1; } Quad;
typedef struct { float u, v; unsigned int color; float x, y, z; } Vertex;

/* Quads by position in their group, from the disc's layout (--dump in prepare_menu.py). */
enum { TITLE_NEW, TITLE_LOAD, TITLE_OPTIONS, TITLE_ITEMS };
enum { LABEL_NORMAL = 1, LABEL_EASY = 12 };
enum { TAG_TURBO = 0 };
/* Mission Select's rows down the screen, as the game's (0x5db2d0): the six modes (Easy, Normal, Hard, Very Hard, Dante
 * Must Die, Heaven or Hell; the cursor skips one not open), Bloody Palace, Demo Digest, Total Ranking, Gallery, Save,
 * Load. The port's Debug Room is SELECT there. */
enum { ROW_EASY, ROW_NORMAL, ROW_HARD, ROW_VERY_HARD, ROW_DMD, ROW_HOH, ROW_PALACE, ROW_DIGEST, ROW_RANKING, ROW_GALLERY,
       ROW_SAVE, ROW_LOAD, SELECT_ROWS };
MenuSaveHook menu_save_hook, menu_load_hook, menu_new_hook;
enum { LABEL_GALLERY = 6 };
/* The briefing strip holds the bar and both labels on one texture and one quad; the labels' places
 * are read off the HD Collection. */
static const float BRIEFING_BAR[8] = {0.0f, 0.0f, 1.0f, 0.494f, -269.0f, -203.0f, 265.0f, -117.0f};
static const float BRIEFING_START[8] = {0.02f, 0.58f, 0.75f, 0.76f, -16.0f, -170.0f, 120.0f, -136.0f};
static const float BRIEFING_CUSTOMIZE[8] = {0.02f, 0.78f, 0.56f, 0.94f, 133.0f, -170.0f, 233.0f, -136.0f};
enum { PAUSE_BACK_LEFT, PAUSE_BACK_RIGHT, PAUSE_STATUS, PAUSE_SAVE, PAUSE_QUIT_ITEM, PAUSE_RESTART_ITEM, PAUSE_EXIT, PAUSE_OPTIONS_ITEM, PAUSE_YES, PAUSE_NO };
static const int pause_order[] = {PAUSE_STATUS, PAUSE_SAVE, PAUSE_QUIT_ITEM, PAUSE_RESTART_ITEM, PAUSE_OPTIONS_ITEM, PAUSE_EXIT};
#define PAUSE_ROWS 6

static unsigned char *blob;
static const Header *header;
static unsigned int __attribute__((aligned(16))) list[32768];
static int pause_cursor, pause_confirm, pause_yes;
void *menu_draw_buffer;
void *menu_draw_buffer;

int menu_loaded(void) { return header != 0; }

/* The full-screen pictures (29 of 512 x 272 at 16 bits, 7.9 MB) stay in MENU.BIN: they're read one at a time into
 * `image` when the picture on screen changes (one is drawn a frame). The rest (tables, atlases, 2.6 MB) is loaded,
 * the pictures' span cut out: an offset past it is moved down by its length (at()). */
#define IMAGE_BYTES (MENU_IMAGE_W * MENU_ART_H * 2)
static char menu_path[256];
static unsigned int gap_start, gap_len;
static unsigned char *image;
static int image_loaded = -1;
static unsigned int image_offset[64];
static unsigned char *at(unsigned int offset) { return blob + (offset >= gap_start + gap_len ? offset - gap_len : offset); }

static unsigned int load_need;
unsigned int menu_load_need(void) { return load_need; }

/* The atlases (58, 5.4 MB) stay in MENU.BIN too: one is read into the cache when it's bound and isn't there. One the
 * GE may still draw from (bound since the last finished frame: sceGuSync, counted below) is never replaced; the
 * least recently used of the rest goes. A frame's atlases must fit the cache together (the peak: BOOT_LOG.TXT). */
#define ATLAS_CACHE_BYTES (2048u << 10)
#define MAX_ATLASES 64
static int atlas_stream;
static unsigned char *acache;
static struct { int atlas; unsigned int at, size, used; } aslot[MAX_ATLASES];
static int acache_count;
static unsigned int gu_syncs = 1, frame_seen, frame_bytes, frame_peak;
int __real_sceGuSync(int mode, int what);
int __wrap_sceGuSync(int mode, int what) {   /* (the link wraps every sceGuSync: tools/build_testroom.ps1) */
    int r = __real_sceGuSync(mode, what);
    if (mode == 0 && what == 0) ++gu_syncs;   /* every list drawn: nothing bound before this is still read */
    return r;
}
static unsigned int atlas_lo(const Atlas *a) { return a->palette < a->pixels ? a->palette : a->pixels; }
static unsigned int atlas_span(const Atlas *a) {
    unsigned int end = a->pixels + a->width * a->height, pal_end = a->palette + 1024u;
    return (end > pal_end ? end : pal_end) - atlas_lo(a);
}
/* Atlas `index`'s bytes from its first (palette or pixels) in the cache; 0 if it can't be had this frame. */
static unsigned char *atlas_get(unsigned int index, const Atlas *a) {
    unsigned int size = atlas_span(a), at = 0;
    int k, fit, victim;
    SceUID fd;
    if (frame_seen != gu_syncs) { frame_seen = gu_syncs; frame_bytes = 0; }
    for (k = 0; k < acache_count; ++k)
        if (aslot[k].atlas == (int)index) {
            if (aslot[k].used != gu_syncs) frame_bytes += aslot[k].size;
            aslot[k].used = gu_syncs;
            goto have;
        }
    for (;;) {   /* first fit between the cached ones (kept in address order), else the oldest free one goes */
        unsigned int end = 0;
        fit = -1;
        for (k = 0; k <= acache_count; ++k) {
            unsigned int next = k < acache_count ? aslot[k].at : ATLAS_CACHE_BYTES;
            if (next >= end && next - end >= size) { fit = k; at = end; break; }
            if (k < acache_count) end = (aslot[k].at + aslot[k].size + 63u) & ~63u;
        }
        if (fit >= 0) break;
        victim = -1;
        for (k = 0; k < acache_count; ++k)
            if (aslot[k].used != gu_syncs && (victim < 0 || aslot[k].used < aslot[victim].used)) victim = k;
        if (victim < 0) {
            static unsigned int logged;
            if (logged != gu_syncs) { logged = gu_syncs; boot_log("menu atlas %u: no room in the cache this frame (%u KB in use)", index, frame_bytes >> 10); }
            return 0;
        }
        memmove(&aslot[victim], &aslot[victim + 1], (size_t)(acache_count - victim - 1) * sizeof aslot[0]);
        --acache_count;
    }
    sceKernelDcacheWritebackInvalidateRange(acache + at, size);
    if ((fd = sceIoOpen(menu_path, PSP_O_RDONLY, 0)) < 0) return 0;
    sceIoLseek(fd, atlas_lo(a), PSP_SEEK_SET);
    k = sceIoRead(fd, acache + at, size) == (int)size;
    sceIoClose(fd);
    if (!k) return 0;
    boot_log("menu atlas %u read (%u KB)", index, size >> 10);
    sceKernelDcacheWritebackRange(acache + at, size);
    memmove(&aslot[fit + 1], &aslot[fit], (size_t)(acache_count - fit) * sizeof aslot[0]);
    aslot[fit].atlas = (int)index; aslot[fit].at = at; aslot[fit].size = size; aslot[fit].used = gu_syncs;
    ++acache_count;
    frame_bytes += size;
    k = fit;
have:
    if (frame_bytes > frame_peak + (64u << 10)) { frame_peak = frame_bytes; boot_log("menu atlases: a frame's peak %u KB of %u", frame_peak >> 10, ATLAS_CACHE_BYTES >> 10); }
    return acache + aslot[k].at;
}
int menu_load(const char *path) {
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    Header h;
    unsigned int size, i, lo = 0xffffffffu, hi = 0;
    int ok;
    if (fd < 0) return 0;
    size = (unsigned int)sceIoLseek(fd, 0, PSP_SEEK_END);
    sceIoLseek(fd, 0, PSP_SEEK_SET);
    ok = sceIoRead(fd, &h, sizeof h) == (int)sizeof h && memcmp(h.magic, "MNU1", 4) == 0 && h.images <= 64;
    if (ok) {
        sceIoLseek(fd, h.image_table, PSP_SEEK_SET);
        ok = sceIoRead(fd, image_offset, h.images * 4) == (int)(h.images * 4);
    }
    for (i = 0; ok && i < h.images; ++i) {
        if (image_offset[i] < lo) lo = image_offset[i];
        if (image_offset[i] + IMAGE_BYTES > hi) hi = image_offset[i] + IMAGE_BYTES;
    }
    /* Only if the tables are all before the pictures (prepare_menu.py's layout); else the whole file. */
    if (ok && h.images && hi <= size && h.image_table + h.images * 4 <= lo && h.atlas_table < lo && h.group_table < lo && h.quad_table < lo) {
        gap_start = lo; gap_len = hi - lo;
    } else {
        gap_start = size; gap_len = 0;
    }
    atlas_stream = 0;
    if (ok && gap_len && h.atlases <= MAX_ATLASES) {   /* the atlases, all past the pictures: read as they're drawn too */
        Atlas t[MAX_ATLASES];
        sceIoLseek(fd, h.atlas_table, PSP_SEEK_SET);
        if (sceIoRead(fd, t, h.atlases * sizeof t[0]) == (int)(h.atlases * sizeof t[0])) {
            for (i = 0, atlas_stream = 1; i < h.atlases; ++i)
                if (t[i].palette < hi || t[i].pixels < hi || t[i].pixels + t[i].width * t[i].height > size ||
                    atlas_span(&t[i]) > ATLAS_CACHE_BYTES / 4) atlas_stream = 0;
        }
        if (atlas_stream) gap_len = size - gap_start;   /* nothing past the tables stays */
        if (atlas_stream && !acache && !(acache = memalign(64, ATLAS_CACHE_BYTES))) atlas_stream = 0, gap_len = hi - lo;
        acache_count = 0;
    }
    load_need = ok ? size - gap_len : 0;
    blob = ok ? memalign(16, size - gap_len) : 0;
    if (blob) {
        sceIoLseek(fd, 0, PSP_SEEK_SET);
        ok = sceIoRead(fd, blob, gap_start) == (int)gap_start;
        if (ok && gap_len) {
            sceIoLseek(fd, gap_start + gap_len, PSP_SEEK_SET);
            ok = sceIoRead(fd, blob + gap_start, size - gap_start - gap_len) == (int)(size - gap_start - gap_len);
        }
    }
    sceIoClose(fd);
    if (!blob || !ok) {
        free(blob);
        blob = 0;
        return 0;
    }
    snprintf(menu_path, sizeof menu_path, "%s", path);
    sceKernelDcacheWritebackRange(blob, size - gap_len);
    if (gap_len && !image) image = memalign(16, IMAGE_BYTES);   /* the streamed pictures' buffer, held from the start */
    header = (const Header *)blob;
    return 1;
}

/* A picture into `image`, from MENU.BIN, when it isn't the one there already. */
static const unsigned char *image_get(int index) {
    SceUID fd;
    if (!gap_len) return blob + image_offset[index];
    if (index == image_loaded) return image;
    if (!image && !(image = memalign(16, IMAGE_BYTES))) return 0;
    image_loaded = -1;
    if ((fd = sceIoOpen(menu_path, PSP_O_RDONLY, 0)) < 0) return 0;
    sceIoLseek(fd, image_offset[index], PSP_SEEK_SET);
    if (sceIoRead(fd, image, IMAGE_BYTES) == IMAGE_BYTES) image_loaded = index;
    sceIoClose(fd);
    if (image_loaded < 0) return 0;
    sceKernelDcacheWritebackRange(image, IMAGE_BYTES);
    return image;
}

static const Quad *group_quad(int group, int index) {
    const Group *g = (const Group *)at(header->group_table) + group;
    return (const Quad *)at(header->quad_table) + g->first + index;
}

/* 2D drawing takes texture coordinates in pixels. */
static float texture_w = 1.0f, texture_h = 1.0f;

static void bind_atlas(unsigned int index) {
    const Atlas *a = (const Atlas *)at(header->atlas_table) + index;
    const unsigned char *palette = 0, *pixels = 0;
    texture_w = (float)a->width;
    texture_h = (float)a->height;
    if (!atlas_stream) { palette = at(a->palette); pixels = at(a->pixels); }
    else {
        unsigned char *b = atlas_get(index, a);
        if (b) { palette = b + (a->palette - atlas_lo(a)); pixels = b + (a->pixels - atlas_lo(a)); }
    }
    if (!palette) {   /* not to be had: a clear texture, so nothing wrong is drawn */
        static unsigned int __attribute__((aligned(16))) clear_palette[256];
        static unsigned char __attribute__((aligned(16))) clear_pixels[16 * 16];
        palette = (const unsigned char *)clear_palette; pixels = clear_pixels;
        a = 0;
    }
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuClutLoad(256 / 8, palette);
    sceGuTexMode(GU_PSM_T8, 0, 0, 0);
    if (a) sceGuTexImage(0, (int)a->width, (int)a->height, (int)a->width, pixels);
    else sceGuTexImage(0, 16, 16, 16, pixels);
    sceGuTexFlush();
}

static void sprite(float u0, float v0, float u1, float v1, float x0, float y0, float x1, float y1, unsigned int color) {
    Vertex *v = sceGuGetMemory(sizeof(Vertex) * 2);
    v[0].u = u0 * texture_w; v[0].v = v0 * texture_h; v[0].color = color; v[0].x = x0; v[0].y = y0; v[0].z = 0.0f;
    v[1].u = u1 * texture_w; v[1].v = v1 * texture_h; v[1].color = color; v[1].x = x1; v[1].y = y1; v[1].z = 0.0f;
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
}

/* How the 4:3 layout spreads to the screen's width: each piece's centre moves out by SPREAD. A screen whose
 * pieces must stay together (Mission Select's rows, labels and containers) is drawn as one block instead:
 * spread 1, moved by an offset. */
static float layout_spread = SPREAD, layout_dx;

/* Game screen units (Y up, origin at the centre) to PSP pixels. flip mirrors the texture. */
static void unit_quad(float u0, float v0, float u1, float v1, float x0, float y0, float x1, float y1, unsigned int color, int flip) {
    float centre = (x0 + x1) * 0.5f * layout_spread + layout_dx, half = (x1 - x0) * 0.5f;
    sprite(flip ? u1 : u0, v0, flip ? u0 : u1, v1,
           SCR_W / 2.0f + (centre - half) * UNIT, SCR_H / 2.0f - y1 * UNIT,
           SCR_W / 2.0f + (centre + half) * UNIT, SCR_H / 2.0f - y0 * UNIT, color);
}

/* For bands and backdrops: right across the screen. */
static void span_quad(float u0, float v0, float u1, float v1, float y0, float y1, unsigned int color) {
    sprite(u0, v0, u1, v1, 0.0f, SCR_H / 2.0f - y1 * UNIT, (float)SCR_W, SCR_H / 2.0f - y0 * UNIT, color);
}

static void draw_quad_offset(int group, int index, unsigned int color, float dx, float dy, int flip) {
    const Quad *q = group_quad(group, index);
    bind_atlas(q->atlas);
    unit_quad(q->u0, q->v0, q->u1, q->v1, q->x0 + dx, q->y0 + dy, q->x1 + dx, q->y1 + dy, color, flip);
}

static void draw_quad(int group, int index, unsigned int color) { draw_quad_offset(group, index, color, 0.0f, 0.0f, 0); }

/* ---- Text from the menus' font: one sprite a glyph, scaled from the sheet's size. */
float menu_font_width(float height, const char *text) {
    float w = 0.0f, k = height / (float)MENU_GLYPH_CELL;
    if (MENU_GLYPH_ATLAS < 0) return 8.0f * (float)strlen(text);
    for (; *text; ++text) {
        int c = (unsigned char)*text - 32;
        if (c < 0 || c >= 95) c = '?' - 32;
        w += menu_glyphs[c].advance * k;
    }
    return w;
}

float menu_font_draw_scaled(float x, float y, float height, float width_scale, const char *text, unsigned int color) {
    float k = height / (float)MENU_GLYPH_CELL, start = x;
    if (!header || MENU_GLYPH_ATLAS < 0) return 0.0f;
    sceGuDisable(GU_DEPTH_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    bind_atlas(MENU_GLYPH_ATLAS);
    for (; *text; ++text) {
        int c = (unsigned char)*text - 32;
        const MenuGlyph *g;
        if (c < 0 || c >= 95) c = '?' - 32;
        g = &menu_glyphs[c];
        if (c) sprite((float)g->u0 / texture_w, (float)g->v0 / texture_h, (float)g->u1 / texture_w, (float)g->v1 / texture_h,
                      x - g->left * k * width_scale, y, x - g->left * k * width_scale + (float)(g->u1 - g->u0) * k * width_scale, y + height, color);
        x += g->advance * k * width_scale;
    }
    return x - start;
}

float menu_font_draw(float x, float y, float height, const char *text, unsigned int color) {
    return menu_font_draw_scaled(x,y,height,1.0f,text,color);
}

/* A screen-unit box's corners in PSP pixels, spread as unit_quad does. */
static void unit_box(float x0, float y0, float x1, float y1, float *l, float *t, float *r, float *b) {
    float centre = (x0 + x1) * 0.5f * layout_spread + layout_dx, half = (x1 - x0) * 0.5f;
    *l = SCR_W / 2.0f + (centre - half) * UNIT; *r = SCR_W / 2.0f + (centre + half) * UNIT;
    *t = SCR_H / 2.0f - y1 * UNIT; *b = SCR_H / 2.0f - y0 * UNIT;
}

/* Text right-aligned (align 1), centred (0) or left (-1) in the box of these quads, as tall as it. */
static void font_in_quads(int group, int first, int last, const char *text, int align, unsigned int color) {
    const Quad *a = group_quad(group, first), *z = group_quad(group, last);
    float l, t, r, b, h, w;
    unit_box(a->x0, a->y0, z->x1, z->y1, &l, &t, &r, &b);
    h = (b - t) * 1.15f;
    w = menu_font_width(h, text);
    menu_font_draw(align > 0 ? r - w : align == 0 ? (l + r - w) * 0.5f : l, t - (h - (b - t)) * 0.5f, h, text, color);
}

/* For a column of labels: the left edge spreads, not the centre, so labels of different widths that share
 * a left edge on the disc still share one. */
static void draw_quad_left(int group, int index, unsigned int color) {
    const Quad *q = group_quad(group, index);
    float left = SCR_W / 2.0f + (q->x0 * layout_spread + layout_dx) * UNIT;
    bind_atlas(q->atlas);
    sprite(q->u0, q->v0, q->u1, q->v1, left, SCR_H / 2.0f - q->y1 * UNIT, left + (q->x1 - q->x0) * UNIT, SCR_H / 2.0f - q->y0 * UNIT, color);
}

/* The briefing strip's pieces are all on one atlas: the quad gives which. */
static void draw_briefing_piece(const float *p, unsigned int color) {
    bind_atlas(group_quad(GROUP_BRIEFING, 0)->atlas);
    if (p == BRIEFING_BAR) span_quad(p[0], p[1], p[2], p[3], p[5], p[7], color);
    else unit_quad(p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], color, 0);
}

static void draw_image(int index) {
    const unsigned char *pixels = image_get(index);
    if (!pixels) return;
    sceGuTexMode(GU_PSM_5650, 0, 0, 0);
    sceGuTexImage(0, 512, 512, MENU_IMAGE_W, pixels);
    sceGuTexFlush();
    texture_w = texture_h = 1.0f;
    sprite(0.0f, 0.0f, (float)MENU_ART_W, (float)MENU_ART_H,
           (float)ART_LEFT, 0.0f, (float)(ART_LEFT + MENU_ART_W), (float)MENU_ART_H, BRIGHT);
}

static void begin_2d(void) {
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
}

/* Back to what the game's own drawing assumes. */
static void end_2d(void) {
    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_LIGHTING);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuTexMode(GU_PSM_T8, 0, 0, 1);
}

int menu_options_art_loaded(void) {
    return header && header->images > IMG_OPTIONS && header->groups > GROUP_CONTROL_RIGHT &&
           MENU_GLYPH_ATLAS >= 0 && image_get(IMG_OPTIONS);
}

/* English Options' MOD has more settings than the port. Use its first eight row positions in screen order. */
static const int options_slots[] = {26, 19, 2, 1, 21, 3, 4, 5};
static const int game_options_slots[] = {1, 6, 11};

static void options_cursor(float left, float top, float right, float bottom) {
    const Quad *bar = group_quad(GROUP_STATUS_BARS, 1);
    const Quad *arrow = group_quad(GROUP_OPTIONS_WIDGETS, 1);
    float y = (top + bottom) * 0.5f;
    bind_atlas(bar->atlas);
    sprite(bar->u0, bar->v0, bar->u1, bar->v1, left - 7.0f, bottom - 8.0f,
           right, bottom + 4.0f, BRIGHT);
    bind_atlas(arrow->atlas);
    sprite(arrow->u0, arrow->v0, arrow->u1, arrow->v1, left - 16.0f, y - 6.0f,
           left - 3.0f, y + 6.0f, BRIGHT);
}

static void options_volume_draw(float row_y, int level) {
    /* The disc's eight segments, moved together to the port's Volume row. */
    const Quad *segment = group_quad(GROUP_OPTIONS_WIDGETS, 8);
    float dy = row_y - (segment->y0 + segment->y1) * 0.5f;
    int i;
    for (i = 0; i < OPTIONS_VOLUME_MAX; ++i)
        draw_quad_offset(GROUP_OPTIONS_WIDGETS, 8 + i, i < level ? BRIGHT : 0xff383838u, 0.0f, dy, 0);
}

void menu_draw_options(MenuOptionsLayout layout, const char *title, const MenuOptionsRow *rows,
                       int count, int selected, const char *hint, int edit_digit) {
    const Quad *first = group_quad(GROUP_OPTIONS_LABELS, options_slots[0]);
    float saved_spread = layout_spread, saved_dx = layout_dx, hint_x, hint_y, unused_r, unused_b;
    int i;
    begin_2d();
    draw_image(IMG_OPTIONS);
    if (layout == MENU_OPTIONS_CONTROL) {
        menu_draw_wash(0x78000000u);
        begin_2d();
    }
    layout_spread = 1.0f;
    layout_dx = -EDGE_UNITS;
    unit_box(first->x0, first->y0, first->x1, first->y1, &hint_x, &hint_y, &unused_r, &unused_b);
    font_in_quads(layout == MENU_OPTIONS_GAME ? GROUP_GAME_OPTIONS : GROUP_OPTIONS_LABELS,
                  0, 0, title, -1, BRIGHT);

    for (i = 0; i < count; ++i) {
        const Quad *q;
        float l, t, r, b, h, y, value_x, width, available;
        unsigned int color = i == selected ? BRIGHT : 0xffd5cbd0u;
        if (layout == MENU_OPTIONS_CONTROL) {
            int right = i >= 7;
            layout_dx = right ? EDGE_UNITS * 0.4f : -EDGE_UNITS;
            q = group_quad(right ? GROUP_CONTROL_RIGHT : GROUP_CONTROL_LEFT, right ? i - 7 : i);
        } else if (layout == MENU_OPTIONS_GAME) {
            q = group_quad(GROUP_GAME_OPTIONS, game_options_slots[i]);
        } else {
            q = group_quad(GROUP_OPTIONS_LABELS, options_slots[i]);
        }
        unit_box(q->x0, q->y0, q->x1, q->y1, &l, &t, &r, &b);
        h = (b - t) * 1.06f;
        y = (t + b - h) * 0.5f;
        if (i == selected) options_cursor(l, t, r, b);

        width = menu_font_width(h, rows[i].label);
        value_x = layout == MENU_OPTIONS_CONTROL ?
            r + 50.0f - menu_font_width(h, rows[i].value) :
            SCR_W / 2.0f + (layout_dx + 27.0f) * UNIT - menu_font_width(h, rows[i].value) * 0.5f;
        available = rows[i].value[0] ? value_x - 9.0f - l : r - l;
        if (width > 0.0f) menu_font_draw_scaled(l, y, h, fminf(1.0f, available / width), rows[i].label, color);
        if (rows[i].volume >= 0) {
            options_volume_draw((q->y0 + q->y1) * 0.5f, rows[i].volume);
        } else if (rows[i].value[0]) {
            menu_font_draw(value_x, y, h, rows[i].value, color);
        }
        if (layout == MENU_OPTIONS_EDIT && i == selected) {
            int digit = (int)strlen(rows[i].label) - edit_digit - 1;
            char prefix[16];
            snprintf(prefix, sizeof prefix, "%.*s", digit, rows[i].label);
            menu_font_draw(l + menu_font_width(h, prefix), y + h * 0.62f, h, "^", BRIGHT);
        }
    }
    menu_font_draw(hint_x, 221.0f, 20.0f, hint, BRIGHT);
    layout_spread = saved_spread;
    layout_dx = saved_dx;
    end_2d();
}

static void fade_overlay(float amount) {
    if (amount <= 0.0f) return;
    sceGuDisable(GU_TEXTURE_2D);
    sprite(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, SCR_W, SCR_H, (unsigned int)(amount * 255.0f) << 24);
    sceGuEnable(GU_TEXTURE_2D);
}

typedef enum { SCREEN_TITLE, SCREEN_ORB_MODE, SCREEN_CHARACTER, SCREEN_MISSIONS, SCREEN_BRIEFING, SCREEN_DONE } Screen;
ShopState *menu_shop;   /* the briefing's Customize: set by main */
/* The menus' sounds, as the game's menu code plays them from the system bank (00415290): 2 as the cursor moves, 3
 * on a choice, 4 going back. */
static void menu_sounds(unsigned int pressed) {
    if (pressed & (PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) sfx_play(2, 0.0f, 1.0f);
    if (pressed & PSP_CTRL_CROSS) sfx_play(3, 0.0f, 1.0f);
    if (pressed & PSP_CTRL_CIRCLE) sfx_play(4, 0.0f, 1.0f);
}

static int debug_combo(unsigned int now, unsigned int pressed);
int shop_run(ShopState *state, MenuPad pad, MenuAfterFrame after_frame, int frame);

/* New Game's orb mode (FUN_003300e0 state 5): the title with its two labels (the start menu's model objects 5 and 6,
 * GROUP_TITLE_DIFFICULTY 5 / 6), the chosen one bright (0xa0a0a0) and the other dim (0x404040); left or right flips
 * 0x1d0d740 (0 Yellow Orb, 1 Gold Orb), X or START goes on. The two sit side by side, centred [the game's places
 * for them aren't read]. */
static void draw_orb_mode(int gold) {
    int i;
    float total = 0.0f, x, gap = 26.0f;
    draw_image(IMG_TITLE);
    for (i = 0; i < 2; ++i) {
        const Quad *q = group_quad(GROUP_TITLE_DIFFICULTY, 5 + i);
        total += (q->x1 - q->x0) * UNIT + (i ? gap * UNIT : 0.0f);
    }
    x = (SCR_W - total) * 0.5f;
    for (i = 0; i < 2; ++i) {
        const Quad *q = group_quad(GROUP_TITLE_DIFFICULTY, 5 + i);
        float w = (q->x1 - q->x0) * UNIT;
        int lit = (i == 0) == !gold;
        bind_atlas(q->atlas);
        sprite(q->u0, q->v0, q->u1, q->v1, x, SCR_H / 2.0f - q->y1 * UNIT, x + w, SCR_H / 2.0f - q->y0 * UNIT,
               lit ? BRIGHT : DIM);
        x += w + gap * UNIT;
    }
}

/* New Game's character (the title's chunk 15, quads 3 Dante and 2 Vergil, 0x1d0d741), once Vergil is open (unlock bit 12
 * [inferred]). */
static void draw_character(int vergil) {
    draw_image(IMG_TITLE);
    draw_quad(GROUP_TITLE_CHARACTER, 3, vergil ? DIM : BRIGHT);
    draw_quad(GROUP_TITLE_CHARACTER, 2, vergil ? BRIGHT : DIM);
}

static void draw_title(int cursor) {
    int i;
    float total = 0.0f, x, gap = 26.0f;   /* screen units between options */
    /* White, with the logo and the grey band (tools/prepare_menu.py), the options spaced evenly, centred. */
    draw_image(IMG_TITLE);
    for (i = 0; i < TITLE_ITEMS; ++i) {
        const Quad *q = group_quad(GROUP_TITLE_OPTIONS, i);
        total += (q->x1 - q->x0) * UNIT + (i ? gap * UNIT : 0.0f);
    }
    x = (SCR_W - total) * 0.5f;
    for (i = 0; i < TITLE_ITEMS; ++i) {
        const Quad *q = group_quad(GROUP_TITLE_OPTIONS, i);
        float w = (q->x1 - q->x0) * UNIT;
        bind_atlas(q->atlas);
        sprite(q->u0, q->v0, q->u1, q->v1, x, SCR_H / 2.0f - q->y1 * UNIT, x + w, SCR_H / 2.0f - q->y0 * UNIT,
               i == TITLE_OPTIONS && !menu_options ? LOCKED : i == cursor ? BRIGHT : DIM);
        x += w + gap * UNIT;
    }
}

/* Each difficulty keeps its own mission number, as on the HD Collection: the arrows change only the row the
 * cursor is on. Kept across visits to the menu. */
static int row_mission[MENU_MODES];

static void sync_mission_rows(const MenuChoice *choice) {
    int difficulty;
    for (difficulty = 0; difficulty < MENU_MODES; ++difficulty)
        if (!mission_available(row_mission[difficulty], difficulty))
            row_mission[difficulty] = mission_available(choice->mission, difficulty) ? choice->mission : 1;
    difficulty = choice->difficulty >= 0 && choice->difficulty < MENU_MODES ? choice->difficulty : 1;
    row_mission[difficulty] = mission_available(choice->mission, difficulty) ? choice->mission : 1;
}

/* Mission Select, every row where the disc lays it out (its bar, its label), in the game's order (0x5db2d0): the six
 * modes, Bloody Palace, Demo Digest, Total Ranking, Gallery, Save and Load (sharing a bar). A row not open is dim and
 * the cursor skips it. The modes' arrows and digits are the disc's, each mode's row a row-height under the last. */
/* While the port's in development, Mission Select's Demo Digest row is the Debug Room (its bar, "DEBUG ROOM" over
 * its label's place, always open). 0 puts Demo Digest back: its code is all still here (digest_run). */
#define DIGEST_ROW_IS_DEBUG_ROOM 1
static int row_open(int r) {
    if (r <= ROW_PALACE) return modes_open >> r & 1;
    if (r == ROW_RANKING || r == ROW_DIGEST) return 1;
    if (r == ROW_GALLERY) return modes_open >> 9 & 1;   /* unlock bit 9 */
    if (r == ROW_SAVE) return menu_save_hook != 0;
    if (r == ROW_LOAD) return menu_load_hook != 0;
    return 0;
}
/* The costumes (FUN_004a1090 / 004a2800): Mission Select's rows of them, Dante's seven or Vergil's five, each open by
 * its unlock bit (Dante's 14-19 for rows 1-6, Vergil's 20-23 for rows 1-4; row 0 always), and the costume each row
 * gives (0x5db320). L1 / R1 step through the open ones; the screen shows the row's picture (IMG_COSTUME_k, 0x5db360). */
static unsigned int ranking_unlocks;   /* (menu_set_ranking) */
int menu_result_pack, menu_result_vergil = -1;   /* the costume's pack (main.c costume_pack), for the results' picture */
static const signed char costume_of_row[2][7] = {{0, 1, 3, 4, 6, 5, 7}, {0, 1, 2, 3, 4, -1, -1}};
static int costume_row;
static int costume_open(const MenuChoice *c, int r) {
    int vergil = c->character == 3, rows = vergil ? 5 : 7;
    if (r <= 0) return r == 0;
    if (r >= rows) return 0;
    return ranking_unlocks >> ((vergil ? 19 : 13) + r) & 1;
}
static int costume_rows_open(const MenuChoice *c) { int r, n = 0; for (r = 0; r < 7; ++r) n += costume_open(c, r); return n; }
static void costume_sync(MenuChoice *c) {
    int r, vergil = c->character == 3;
    costume_row = 0;
    for (r = 0; r < 7; ++r) if (costume_open(c, r) && costume_of_row[vergil][r] == c->costume) costume_row = r;
    c->costume = costume_of_row[vergil][costume_row];
}
static void costume_step(MenuChoice *c, int step) {
    int n = 7;
    do costume_row = (costume_row + step + 7) % 7; while (!costume_open(c, costume_row) && --n);
    if (!costume_open(c, costume_row)) costume_row = 0;
    c->costume = costume_of_row[c->character == 3][costume_row];
}

static void draw_missions(const MenuChoice *c, int row) {
    static const signed char bars[SELECT_ROWS] = {0, 1, 2, 8, 3, 4, 9, 10, 5, 6, 7, 7};
    static const signed char labels[SELECT_ROWS] = {LABEL_EASY, LABEL_NORMAL, 2, 13, 3, 4, 14, 15, 5, 6, 7, 8};
    static const signed char arrows[MENU_MODES] = {0, 2, 4, 14, 6, 8};
    const float row_height = 26.7f, block_middle = -106.5f;   /* the containers' middle, in screen units */
    int i;
    /* With more than the one costume open, its picture (with only the first, the background alone, as asked before) */
    draw_image(costume_rows_open(c) > 1 ? IMG_COSTUME_0 + costume_row + (c->character == 3 ? 7 : 0) : IMG_MISSION);
    /* One block, as on the HD Collection: where the containers' middle would spread to. */
    layout_spread = 1.0f;
    layout_dx = block_middle * (SPREAD - 1.0f);
    for (i = 0; i < SELECT_ROWS; ++i) {
        int open = row_open(i);
        unsigned int color = !open ? LOCKED : i == row ? BRIGHT : DIM;
        if (i != ROW_LOAD) draw_quad(GROUP_MISSION_ROWS, bars[i], open || i >= ROW_SAVE ? BRIGHT : 0xa0ffffff);
        if (DIGEST_ROW_IS_DEBUG_ROOM && i == ROW_DIGEST) {
            const Quad *q = group_quad(GROUP_MISSION_LABELS, labels[i]), *p = group_quad(GROUP_MISSION_LABELS, labels[ROW_PALACE]);
            float h = (p->y1 - p->y0) * UNIT * 1.45f, mid = SCR_H / 2.0f - (q->y0 + q->y1) * 0.5f * UNIT;   /* Bloody Palace's letters' height */
            menu_font_draw(SCR_W / 2.0f + (p->x0 * layout_spread + layout_dx) * UNIT, mid - h * 0.5f, h, "DEBUG ROOM", color);
        } else if (i < ROW_SAVE) draw_quad_left(GROUP_MISSION_LABELS, labels[i], color);
        else draw_quad(GROUP_MISSION_LABELS, labels[i], color);   /* Save and Load: the PSP's save utility */
        if (i >= MENU_MODES || !open) continue;
        if (i == row) {
            draw_quad_offset(GROUP_MISSION_ARROWS, arrows[i], BRIGHT, 0.0f, 0.0f, 0);
            draw_quad_offset(GROUP_MISSION_ARROWS, arrows[i] + 1, BRIGHT, 0.0f, 0.0f, 1);
        }
        draw_quad_offset(GROUP_MISSION_NUMBERS, row_mission[i] - 1, color, 0.0f, -row_height * (float)i, 0);
    }
    layout_spread = SPREAD;
    layout_dx = 0.0f;
    draw_quad(GROUP_MISSION_HEADING, 0, BRIGHT);
    if (row==ROW_PALACE) {
        char best[16]; float width;
        snprintf(best,sizeof best,"%d",bp_best_floor());
        width=menu_font_width(18,"BEST LEVEL");
        menu_font_draw(352-width*0.5f,190,18,"BEST LEVEL",BRIGHT);
        width=menu_font_width(26,best);
        menu_font_draw(352-width*0.5f,210,26,best,BRIGHT);
    }
    /* Turbo sits in the bottom right corner, as on the HD Collection: against the screen's edge. */
    if (c->turbo) {
        const Quad *q = group_quad(GROUP_MISSION_TAGS, TAG_TURBO);
        float w = (q->x1 - q->x0) * UNIT;
        bind_atlas(q->atlas);
        sprite(q->u0, q->v0, q->u1, q->v1, SCR_W - 10.0f - w, SCR_H / 2.0f - q->y1 * UNIT, SCR_W - 10.0f, SCR_H / 2.0f - q->y0 * UNIT, BRIGHT);
    }
}

/* ---- Total Ranking (CUIDTotalRanking, vtable 0x6138a0: FUN_004e8650 / 004e9220 / 004e8a20; art GDATA 3132, id 4000):
 * its 15 models (GROUP_RANK_k), each mode's best rank per mission as a letter (the S cell offset by 0x5dfb00's pixels by
 * rank), the columns and their lines shown as the modes are open, the missions' numbers up to the furthest cleared,
 * the Secret Missions' panel once one is cleared. */
static signed char ranking_ranks[MENU_MODES][20];   /* -1 none, 0 D .. 4 S, 5 every row S (main.c: the save) */
static unsigned int ranking_secret, ranking_unlocks;
static int ranking_vergil;
void menu_set_ranking(const signed char ranks[6][20], unsigned int secret_missions, unsigned int unlock_bits, int vergil) {
    memcpy(ranking_ranks, ranks, sizeof ranking_ranks);
    ranking_secret = secret_missions;
    ranking_unlocks = unlock_bits;
    ranking_vergil = vergil;
}
static int ranking_last(int mode) {   /* the furthest mission with a rank (FUN_004e8650: +0x5ac1 + mode) */
    int m, last = 0;
    for (m = 1; m <= 20; ++m) if (ranking_ranks[mode][m - 1] >= 0) last = m;
    return last;
}
static void rank_quad(int k, int index, unsigned int color, float du, float dv) {
    const Group *g = (const Group *)at(header->group_table) + GROUP_RANK_0 + k;
    const Quad *q;
    if (index < 0 || (unsigned int)index >= g->count) return;
    q = group_quad(GROUP_RANK_0 + k, index);
    bind_atlas(q->atlas);
    unit_quad(q->u0 + du / texture_w, q->v0 + dv / texture_h, q->u1 + du / texture_w, q->v1 + dv / texture_h,
              q->x0, q->y0, q->x1, q->y1, color, 0);
}
static void rank_model(int k, unsigned int hidden_mask_lo, unsigned int hidden_mask_hi) {
    const Group *g = (const Group *)at(header->group_table) + GROUP_RANK_0 + k;
    unsigned int i;
    for (i = 0; i < g->count; ++i) {
        unsigned int hidden = i < 32 ? hidden_mask_lo >> i & 1u : hidden_mask_hi >> (i - 32) & 1u;
        if (!hidden) rank_quad(k, (int)i, BRIGHT, 0.0f, 0.0f);
    }
}
static void draw_ranking(void) {
    static const short letter_uv[6][2] = {{0, 96}, {48, 48}, {0, 48}, {48, 0}, {0, 0}, {48, 96}};   /* 0x5dfb00 */
    static const signed char column_model[5] = {9, 10, 11, 12, 14};   /* Easy, Normal, Hard, Very Hard, DMD */
    int easy = ranking_unlocks & 1, hard = ranking_unlocks >> 1 & 1, vhard = ranking_unlocks >> 2 & 1, dmd = ranking_unlocks >> 3 & 1;
    int page2 = ranking_last(0) >= 11 || ranking_last(1) >= 11 || ranking_last(2) >= 11 || ranking_last(4) >= 11;
    int secret = ranking_secret != 0, mode, i, furthest = 0;
    unsigned int lines_hidden = (hard ? 0u : 1u << 14) | (vhard ? 0u : 1u << 15) | (dmd ? 0u : 1u << 16);
    unsigned int numbers_hidden = 0, headers_hidden = 0;
    const Quad *bg = group_quad(GROUP_RANK_0 + (ranking_vergil ? 1 : 0), 0);
    for (mode = 0; mode < 5; ++mode) if (mode != 3 && ranking_last(mode) > furthest) furthest = ranking_last(mode);
    for (i = 0; i < 10; ++i) {
        if (furthest < i + 1) numbers_hidden |= 1u << i;
        if (furthest < i + 11) numbers_hidden |= 1u << (i + 10);
    }
    if (!page2) headers_hidden |= 1u << 5 | 1u << 4 | 1u << 6 | 1u << 7 | 1u << 9;
    if (!easy) headers_hidden |= 1u << 0 | 1u << 4;
    if (!hard) headers_hidden |= 1u << 2 | 1u << 6;
    if (!vhard) headers_hidden |= 1u << 3 | 1u << 7;
    if (!dmd) headers_hidden |= 1u << 8 | 1u << 9;
    /* the background (Dante's model 0, Vergil's 1), across the screen */
    bind_atlas(bg->atlas);
    span_quad(bg->u0, bg->v0, bg->u1, bg->v1, bg->y0, bg->y1, BRIGHT);
    layout_spread = 1.0f;
    layout_dx = 0.0f;
    rank_model(2, secret ? 0u : 1u << 1, 0);
    rank_model(3, lines_hidden, 0);
    if (page2) rank_model(4, lines_hidden, 0);
    if (secret) { rank_model(5, 0, 0); rank_model(7, 0, 0); }
    rank_model(6, numbers_hidden, 0);
    rank_model(8, headers_hidden, 0);
    for (mode = 0; mode < 5; ++mode) {
        int k = column_model[mode], m;
        if ((mode == 0 && !easy) || (mode == 2 && !hard) || (mode == 3 && !vhard) || (mode == 4 && !dmd)) continue;
        for (m = 0; m < 20; ++m) {
            int r = ranking_ranks[mode][m];
            if (r >= 0 && r <= 5) rank_quad(k, m, BRIGHT, (float)letter_uv[r][0], (float)letter_uv[r][1]);
        }
    }
    if (secret) rank_model(13, ~ranking_secret & 0xfffu, 0);
    layout_spread = SPREAD;
    menu_font_draw(16.0f, SCR_H - 22.0f, 16.0f, "O : Exit", BRIGHT);   /* message 12552 (its button glyph the port's) */
}
static int ranking_run(MenuPad pad, MenuAfterFrame after_frame, int frame) {
    static SceCtrlData data;
    unsigned int held = 0xffffffffu;
    for (;;) {
        unsigned int now, pressed;
        if (pad) now = pad(frame);
        else { sceCtrlReadBufferPositive(&data, 1); now = data.Buttons; }
        pressed = now & ~held;
        held = now;
        if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS | PSP_CTRL_TRIANGLE)) { sfx_play(3, 0.0f, 1.0f); break; }   /* FUN_004e8650: 0x50 */
        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xff000000);
        sceGuClear(GU_COLOR_BUFFER_BIT);
        begin_2d();
        draw_ranking();
        end_2d();
        sceGuFinish();
        sceGuSync(0, 0);
        if (after_frame) after_frame(frame);
        sceDisplayWaitVblankStart();
        menu_draw_buffer = sceGuSwapBuffers();
        ++frame;
    }
    return frame;
}

/* ---- Demo Digest (CUIDDemoDigest, vtable 0x6164f0: FUN_00541010 / 00541500 / 00541ae0; art GDATA 3225, id 0x139c):
 * its 66 entries (digest_need / digest_demo) open as FUN_00541010 has it: need 0 always, n once the furthest mission
 * cleared on any mode is n or more, 0x15 once that's 20, 0x16 with the extended ending (unlock bit 31), 0x17 never for
 * Dante (Vergil has only the last two). Two modes, up / down: all of them in order (0), or one, left / right moving to
 * the next open one (1); the arrows show while there's one that way, bright for 8 frames after a move; the chosen
 * entry's title (20000 + entry) at (50, 91) of the 640 x 448 screen. X plays (main.c, digest_begin), O / triangle
 * leaves. */
static int digest_open[66], digest_entry, digest_mode, digest_lit[2];
static short digest_list[66];
static int digest_list_count;
int menu_digest_list(short *out) { memcpy(out, digest_list, sizeof digest_list); return digest_list_count; }
static void digest_unlock(void) {
    int k, furthest = 0, mode;
    for (mode = 0; mode < MENU_MODES; ++mode) if (ranking_last(mode) > furthest) furthest = ranking_last(mode);
    for (k = 0; k < 66; ++k) {
        int need = digest_need[k];
        if (ranking_vergil) digest_open[k] = k >= 64;
        else digest_open[k] = need == 0 || (need == 0x16 ? (ranking_unlocks >> 31 & 1u) : need == 0x15 ? furthest == 20 :
                                            need == 0x17 ? 0 : need <= furthest);
    }
    if (!digest_open[digest_entry]) for (digest_entry = 0; digest_entry < 65 && !digest_open[digest_entry]; ++digest_entry) {}
}
static void draw_digest(void) {
    const Quad *bg = group_quad(GROUP_DIGEST_0 + (ranking_vergil ? 1 : 0), 0);
    int k, before = 0, after = 0;
    for (k = 0; k < 66; ++k) if (k != digest_entry && digest_open[k]) { if (k < digest_entry) ++before; else ++after; }
    bind_atlas(bg->atlas);
    span_quad(bg->u0, bg->v0, bg->u1, bg->v1, bg->y0, bg->y1, BRIGHT);
    layout_spread = 1.0f;   /* one 4:3 block, so the title sits between its arrows */
    layout_dx = 0.0f;
    draw_quad(GROUP_DIGEST_2, 0, BRIGHT);
    draw_quad(GROUP_DIGEST_3, 0, BRIGHT);
    draw_quad(GROUP_DIGEST_3, 1, BRIGHT);
    draw_quad(GROUP_DIGEST_5, 0, digest_mode == 0 ? BRIGHT : DIM);
    draw_quad(GROUP_DIGEST_5, 1, digest_mode == 1 ? BRIGHT : DIM);
    if (after) draw_quad(GROUP_DIGEST_4, 0, digest_lit[0] ? BRIGHT : DIM);
    if (before) draw_quad(GROUP_DIGEST_4, 1, digest_lit[1] ? BRIGHT : DIM);
    /* the title between the arrows (model 4: x -223 and -13, y 20-38): the game's x 50 is -206 in these units */
    menu_font_draw(SCR_W / 2.0f - 200.0f * UNIT, SCR_H / 2.0f - 37.0f * UNIT, 18.0f * UNIT * 1.4f, digest_title[digest_entry],
                   digest_mode == 1 ? BRIGHT : DIM);
    layout_spread = SPREAD;
    menu_font_draw(SCR_W - 16.0f - menu_font_width(16.0f, "X : Confirm   O : Exit"), SCR_H - 22.0f, 16.0f, "X : Confirm   O : Exit", BRIGHT);
}
/* 1 if X chose (the list in digest_list), 0 if left. */
static int digest_run(MenuPad pad, MenuAfterFrame after_frame, int *frame) {
    static SceCtrlData data;
    unsigned int held = 0xffffffffu;
    int chose = 0, k;
    digest_unlock();
    for (;;) {
        unsigned int now, pressed;
        if (pad) now = pad(*frame);
        else { sceCtrlReadBufferPositive(&data, 1); now = data.Buttons; }
        pressed = now & ~held;
        held = now;
        if (digest_lit[0]) --digest_lit[0];
        if (digest_lit[1]) --digest_lit[1];
        if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE)) { sfx_play(3, 0.0f, 1.0f); break; }
        if (pressed & PSP_CTRL_CROSS) {
            sfx_play(4, 0.0f, 1.0f);
            digest_list_count = 0;
            if (digest_mode == 0) { for (k = 0; k < 66; ++k) if (digest_open[k]) digest_list[digest_list_count++] = (short)digest_demo[k]; }
            else digest_list[digest_list_count++] = (short)digest_demo[digest_entry];
            chose = 1;
            break;
        }
        if ((pressed & PSP_CTRL_UP) && digest_mode > 0) { --digest_mode; sfx_play(2, 0.0f, 1.0f); }
        if ((pressed & PSP_CTRL_DOWN) && digest_mode < 1) { ++digest_mode; sfx_play(2, 0.0f, 1.0f); }
        if (digest_mode == 1 && (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) {
            int step = (pressed & PSP_CTRL_RIGHT) ? 1 : -1, e = digest_entry;
            do { e += step; } while (e >= 0 && e < 66 && !digest_open[e]);
            if (e >= 0 && e < 66) { digest_entry = e; digest_lit[step > 0 ? 0 : 1] = 8; sfx_play(2, 0.0f, 1.0f); }
        }
        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xff000000);
        sceGuClear(GU_COLOR_BUFFER_BIT);
        begin_2d();
        draw_digest();
        end_2d();
        sceGuFinish();
        sceGuSync(0, 0);
        if (after_frame) after_frame(*frame);
        sceDisplayWaitVblankStart();
        menu_draw_buffer = sceGuSwapBuffers();
        ++*frame;
    }
    return chose;
}

/* ---- The Gallery (CUIDGallery, vtable 0x615b60: FUN_00520310 / 00520bd0 / 00520e40 / 00521780; art GDATA 2681, id
 * 0x33f; tools/prepare_gallery.py): ten categories, five rows shown (25 units apart, the cursor's row bright), each
 * its name on the list's lettering (its row byte, 32 pixels a row) or, locked, the locked row (FUN_00522030: a
 * picture set open once any of its pictures' unlock bits is, a video by its own); its description under them
 * (message 20100 + category, 20001 while locked). X: a picture set opens the viewer, a video plays (its movie table
 * entry), a locked one buzzes; O / triangle leaves. The viewer: L / R through the set's pictures (an unlocked one's
 * picture from GALLERY.BIN, a locked one dark), "No. n/count" at (408, 42), the L / R hints while there's one that
 * way; O / triangle back to the list. */
void (*menu_movie_hook)(const char *path);
unsigned int menu_unlock_more[3];   /* 0x1d0de20 words 1-3 (main.c) */
static int gallery_cursor, gallery_scroll;
static int gallery_item_open(int table, int i) {
    int bit = gallery_items[table][i].bit;
    return bit >= 0 && bit < 128 && (bit >> 5 < 1 ? ranking_unlocks >> bit & 1u : menu_unlock_more[(bit >> 5) - 1] >> (bit & 31) & 1u);
}
static int gallery_open(int k) {
    const GalleryCategory *c = &gallery_categories[k];
    int i;
    if (c->table < 0) return c->bit >= 0 && (ranking_unlocks >> c->bit & 1u);
    for (i = 0; i < gallery_counts[c->table]; ++i) if (gallery_item_open(c->table, i)) return 1;
    return 0;
}
static void draw_gallery_list(void) {
    int i;
    const Quad *bg = group_quad(GROUP_GALLERY_2, 0);
    bind_atlas(bg->atlas);
    span_quad(bg->u0, bg->v0, bg->u1, bg->v1, bg->y0, bg->y1, BRIGHT);
    layout_spread = 1.0f;
    layout_dx = 0.0f;
    draw_quad(GROUP_GALLERY_0, 0, BRIGHT);   /* GALLERY (its bars, 1-3, are the cursor row's: their places aren't read) */
    draw_quad(GROUP_GALLERY_1, 0, BRIGHT);
    draw_quad(GROUP_GALLERY_1, 3, BRIGHT);
    if (gallery_cursor - gallery_scroll > 0) draw_quad(GROUP_GALLERY_1, 1, BRIGHT);
    if (gallery_cursor - gallery_scroll + 4 < 9) draw_quad(GROUP_GALLERY_1, 2, BRIGHT);
    for (i = 0; i < 5; ++i) {
        int k = gallery_cursor - gallery_scroll + i;
        unsigned int color = i == gallery_scroll ? BRIGHT : DIM;
        const Quad *q;
        float dy = -25.0f * (float)i, dv;
        if (k < 0 || k > 9) continue;
        if (!gallery_open(k)) { draw_quad_offset(GROUP_GALLERY_3, 1, color, 0.0f, dy, 0); continue; }
        q = group_quad(GROUP_GALLERY_3, k < 8 ? 0 : 2);
        bind_atlas(q->atlas);
        dv = (float)gallery_categories[k].row * 32.0f / texture_h;
        unit_quad(q->u0, q->v0 + dv, q->u1, q->v1 + dv, q->x0, q->y0 + dy, q->x1, q->y1 + dy, color, 0);
    }
    layout_spread = SPREAD;
    {
        const char *text = gallery_open(gallery_cursor) ? gallery_text[2 + gallery_cursor] : gallery_text[1];
        float y = SCR_H / 2.0f + 75.0f * UNIT;
        char line[96];
        while (*text) {
            int n = 0;
            while (text[n] && text[n] != '\n' && n < 95) { line[n] = text[n]; ++n; }
            line[n] = 0;
            menu_font_draw(SCR_W / 2.0f - 190.0f * UNIT, y, 16.0f, line, BRIGHT);
            y += 18.0f;
            text += n;
            if (*text == '\n') ++text;
        }
    }
    menu_font_draw(SCR_W - 16.0f - menu_font_width(16.0f, "X : Confirm   O : Exit"), SCR_H - 22.0f, 16.0f, "X : Confirm   O : Exit", BRIGHT);
}
/* One picture of GALLERY.BIN, read as it's shown (each 512 x 512 T8, a quarter of a megabyte). */
typedef struct { unsigned int width, height, palette, pixels; float u0, v0, u1, v1, x0, y0, x1, y1; } GalleryPicture;
static unsigned char *gallery_pixels, *gallery_palette;
static GalleryPicture gallery_shown;
static int gallery_loaded = -1;
static const char *gallery_file = "GALLERY.BIN";   /* or FILEPAGE.BIN: Status > File's pictures, the same layout */
static int gallery_load(int index) {
    char path[300];
    char *slash;
    SceUID fd;
    int ok = 0;
    int key = index + (gallery_file[0] == 'F' ? 1000 : 0);
    if (key == gallery_loaded) return gallery_pixels != 0;
    snprintf(path, sizeof path, "%s", menu_path);
    slash = strrchr(path, '/');
    snprintf(slash ? slash + 1 : path, sizeof path - (size_t)(slash ? slash + 1 - path : 0), "%s", gallery_file);
    fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    sceIoLseek(fd, 8 + 48 * index, PSP_SEEK_SET);
    if (sceIoRead(fd, &gallery_shown, sizeof gallery_shown) == (int)sizeof gallery_shown && gallery_shown.width <= 512 && gallery_shown.height <= 512) {
        unsigned int bytes = gallery_shown.width * gallery_shown.height;
        if (!gallery_pixels) gallery_pixels = memalign(16, 512 * 512);
        if (!gallery_palette) gallery_palette = memalign(16, 1024);
        ok = gallery_pixels && gallery_palette;
        ok = ok && sceIoLseek(fd, gallery_shown.palette, PSP_SEEK_SET) >= 0 && sceIoRead(fd, gallery_palette, 1024) == 1024;
        ok = ok && sceIoLseek(fd, gallery_shown.pixels, PSP_SEEK_SET) >= 0 && sceIoRead(fd, gallery_pixels, bytes) == (int)bytes;
        if (ok) { sceKernelDcacheWritebackRange(gallery_pixels, bytes); sceKernelDcacheWritebackRange(gallery_palette, 1024); }
    }
    sceIoClose(fd);
    gallery_loaded = ok ? key : -1;
    return ok;
}
static void draw_gallery_picture(int table, int i) {
    char text[32];
    if (gallery_item_open(table, i) && gallery_load(gallery_items[table][i].picture)) {
        GalleryPicture *p = &gallery_shown;
        texture_w = (float)p->width; texture_h = (float)p->height;
        sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
        sceGuClutLoad(256 / 8, gallery_palette);
        sceGuTexMode(GU_PSM_T8, 0, 0, 0);
        sceGuTexImage(0, (int)p->width, (int)p->height, (int)p->width, gallery_pixels);
        sceGuTexFlush();
        layout_spread = 1.0f;
        layout_dx = 0.0f;
        unit_quad(p->u0, p->v0, p->u1, p->v1, p->x0, p->y0, p->x1, p->y1, BRIGHT, 0);
        layout_spread = SPREAD;
    }
    snprintf(text, sizeof text, gallery_text[0], i + 1, gallery_counts[table]);
    menu_font_draw(408.0f * SCR_W / 640.0f, 42.0f * SCR_H / 448.0f, 16.0f, text, BRIGHT);
    if (i > 0) menu_font_draw(24.0f * SCR_W / 640.0f, 32.0f * SCR_H / 448.0f, 16.0f, "L", BRIGHT);   /* messages 0x3101 / 0x3102 */
    if (i < gallery_counts[table] - 1) menu_font_draw(448.0f * SCR_W / 640.0f, 32.0f * SCR_H / 448.0f, 16.0f, "R", BRIGHT);
}
static int gallery_run(MenuPad pad, MenuAfterFrame after_frame, int frame) {
    gallery_file = "GALLERY.BIN";
    static SceCtrlData data;
    unsigned int held = 0xffffffffu;
    int viewing = -1, picture = 0;
    for (;;) {
        unsigned int now, pressed;
        if (pad) now = pad(frame);
        else { sceCtrlReadBufferPositive(&data, 1); now = data.Buttons; }
        pressed = now & ~held;
        held = now;
        if (viewing >= 0) {
            int t = gallery_categories[viewing].table;
            if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE)) { sfx_play(3, 0.0f, 1.0f); viewing = -1; }
            else if ((pressed & PSP_CTRL_RTRIGGER) && picture < gallery_counts[t] - 1) { ++picture; sfx_play(2, 0.0f, 1.0f); }
            else if ((pressed & PSP_CTRL_LTRIGGER) && picture > 0) { --picture; sfx_play(2, 0.0f, 1.0f); }
        } else {
            if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE)) { sfx_play(3, 0.0f, 1.0f); break; }
            if ((pressed & PSP_CTRL_DOWN) && gallery_cursor < 9) { ++gallery_cursor; if (gallery_scroll < 4) ++gallery_scroll; sfx_play(2, 0.0f, 1.0f); }
            if ((pressed & PSP_CTRL_UP) && gallery_cursor > 0) { --gallery_cursor; if (gallery_scroll > 0) --gallery_scroll; sfx_play(2, 0.0f, 1.0f); }
            if (pressed & PSP_CTRL_CROSS) {
                if (!gallery_open(gallery_cursor)) sfx_play(0x13, 0.0f, 1.0f);
                else if (gallery_categories[gallery_cursor].table < 0) {
                    sfx_play(4, 0.0f, 1.0f);
                    if (menu_movie_hook && gallery_categories[gallery_cursor].movie) menu_movie_hook(gallery_categories[gallery_cursor].movie);
                    held = 0xffffffffu;
                } else { sfx_play(4, 0.0f, 1.0f); viewing = gallery_cursor; picture = 0; }
            }
        }
        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xff000000);
        sceGuClear(GU_COLOR_BUFFER_BIT);
        begin_2d();
        if (viewing >= 0) draw_gallery_picture(gallery_categories[viewing].table, picture);
        else draw_gallery_list();
        end_2d();
        sceGuFinish();
        sceGuSync(0, 0);
        if (after_frame) after_frame(frame);
        sceDisplayWaitVblankStart();
        menu_draw_buffer = sceGuSwapBuffers();
        ++frame;
    }
    if (gallery_pixels) { free(gallery_pixels); gallery_pixels = 0; }
    if (gallery_palette) { free(gallery_palette); gallery_palette = 0; }
    gallery_loaded = -1;
    return frame;
}

static void draw_briefing(const MenuChoice *c, int cursor) {
    draw_image(IMG_BANNER_1 + c->mission - 1);
    draw_briefing_piece(BRIEFING_BAR, BRIGHT);
    draw_quad(GROUP_BRIEFING_TEXT, 0, cursor == 0 ? BRIGHT : DIM);   /* from the font: tools/prepare_menu.py */
    draw_quad(GROUP_BRIEFING_TEXT, 1, !menu_shop ? LOCKED : cursor == 1 ? BRIGHT : DIM);
}

static void flow(MenuChoice *c, Screen screen, MenuPad pad, MenuAfterFrame after_frame) {
    static SceCtrlData data;
    unsigned int held = 0xffffffffu;   /* a button down when this starts isn't a press */
    int frame = 0, title_cursor = TITLE_NEW, row = c->difficulty >= 0 && c->difficulty < MENU_MODES ? c->difficulty : 1, fade = FADE_FRAMES, leaving = 0, briefing_cursor = 0;
    Screen next = screen;
    if (!mission_available(c->mission, row)) c->mission = 1;
    sync_mission_rows(c);
    costume_sync(c);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    while (screen != SCREEN_DONE) {
        unsigned int now, pressed;
        if (pad) {
            now = pad(frame);
        } else {
            sceCtrlReadBufferPositive(&data, 1);
            now = data.Buttons;
        }
        pressed = now & ~held;
        held = now;
        if (debug_combo(now, pressed)) { held = 0xffffffffu; pressed = 0; }
        menu_sounds(pressed);
        if (frame % 300 == 0) scePowerTick(PSP_POWER_TICK_ALL);
        if (!leaving && fade == 0) {
            switch (screen) {
            case SCREEN_TITLE:
                {
                    int items = menu_options ? TITLE_ITEMS : TITLE_OPTIONS;
                    if (pressed & PSP_CTRL_LEFT) title_cursor = (title_cursor + items - 1) % items;
                    if (pressed & PSP_CTRL_RIGHT) title_cursor = (title_cursor + 1) % items;
                }
                if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_START)) {
                    /* New Game starts at the first mission; Load Game opens the save utility (savegame.c) and goes on
                     * only with a save read. */
                    if (title_cursor == TITLE_OPTIONS) {
                        frame = menu_options(c, pad, after_frame, frame);
                    } else if (title_cursor == TITLE_NEW) {
                        int k;
                        c->mission = 1;
                        for (k = 0; k < MENU_MODES; ++k) row_mission[k] = 1;
                        c->gold_orb = 0;   /* FUN_003300e0: Yellow first */
                        row = c->difficulty >= 0 && c->difficulty < MENU_MODES ? c->difficulty : 1;
                        next = SCREEN_ORB_MODE;
                        leaving = 1;
                    } else if (!menu_load_hook || menu_load_hook(c)) {
                        sync_mission_rows(c);
                        costume_sync(c);
                        row = c->difficulty >= 0 && c->difficulty < MENU_MODES ? c->difficulty : 1;
                        next = SCREEN_MISSIONS;
                        leaving = 1;
                    }
                    held = 0xffffffffu;
                }
                break;
            case SCREEN_ORB_MODE:
                if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) c->gold_orb = !c->gold_orb;
                if ((pressed & (PSP_CTRL_CROSS | PSP_CTRL_START)) && (ranking_unlocks >> 12 & 1)) {   /* Vergil open: his choice next */
                    c->character = 0;
                    next = SCREEN_CHARACTER;
                    leaving = 1;
                    break;
                }
                if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_START)) {
                    c->character = 0;
                    if (menu_new_hook) menu_new_hook(c);   /* a new save, in the mode chosen */
                    row = c->difficulty >= 0 && c->difficulty < MENU_MODES ? c->difficulty : 1;
                    next = SCREEN_MISSIONS;
                    leaving = 1;
                }
                if (pressed & PSP_CTRL_CIRCLE) { next = SCREEN_TITLE; leaving = 1; }
                break;
            case SCREEN_CHARACTER:
                if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) c->character = c->character == 3 ? 0 : 3;
                if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_START)) {
                    if (menu_new_hook) menu_new_hook(c);
                    c->costume = 0;
                    costume_sync(c);
                    row = c->difficulty >= 0 && c->difficulty < MENU_MODES ? c->difficulty : 1;
                    next = SCREEN_MISSIONS;
                    leaving = 1;
                }
                if (pressed & PSP_CTRL_CIRCLE) { next = SCREEN_ORB_MODE; leaving = 1; }
                break;
            case SCREEN_MISSIONS:
                {
                    /* Down the screen, skipping the rows not open (FUN_004a1090: its row mask) */
                    int step = (pressed & PSP_CTRL_UP) ? -1 : (pressed & PSP_CTRL_DOWN) ? 1 : 0;
                    if (step) do row = (row + step + SELECT_ROWS) % SELECT_ROWS; while (!row_open(row));
                }
                if ((pressed & PSP_CTRL_CROSS) && (row == ROW_SAVE || row == ROW_LOAD)) {
                    MenuSaveHook hook = row == ROW_SAVE ? menu_save_hook : menu_load_hook;
                    if (hook && hook(c) && row == ROW_LOAD) {
                        sync_mission_rows(c);
                        costume_sync(c);
                        row = c->difficulty >= 0 && c->difficulty < MENU_MODES ? c->difficulty : 1;
                    }
                    held = 0xffffffffu;
                    break;
                }
                if (pressed & PSP_CTRL_SELECT) { c->mission = MENU_DEBUG_ROOM; next = SCREEN_DONE; leaving = 1; break; }   /* the port's */
                if ((pressed & PSP_CTRL_CROSS) && row == ROW_GALLERY) { frame = gallery_run(pad, after_frame, frame); held = 0xffffffffu; break; }
                if ((pressed & PSP_CTRL_CROSS) && row == ROW_RANKING) { frame = ranking_run(pad, after_frame, frame); held = 0xffffffffu; break; }
                if ((pressed & PSP_CTRL_CROSS) && row == ROW_DIGEST && DIGEST_ROW_IS_DEBUG_ROOM) {
                    c->mission = MENU_DEBUG_ROOM; next = SCREEN_DONE; leaving = 1; break;
                }
                if ((pressed & PSP_CTRL_CROSS) && row == ROW_DIGEST) {
                    held = 0xffffffffu;
                    if (digest_run(pad, after_frame, &frame)) { c->mission = MENU_DEMO_DIGEST; next = SCREEN_DONE; leaving = 1; }
                    break;
                }
                if ((pressed & PSP_CTRL_CROSS) && row == ROW_PALACE) { c->mission = MENU_BLOODY_PALACE; c->difficulty = 1; next = SCREEN_DONE; leaving = 1; break; }
                if (row < MENU_MODES && (pressed & PSP_CTRL_LEFT)) row_mission[row] = next_mission(row_mission[row], -1, row);
                if (row < MENU_MODES && (pressed & PSP_CTRL_RIGHT)) row_mission[row] = next_mission(row_mission[row], 1, row);
                if (pressed & PSP_CTRL_SQUARE) c->turbo = !c->turbo;
                if (pressed & PSP_CTRL_LTRIGGER) costume_step(c, -1);   /* FUN_004a2800: L1 / R1 */
                if (pressed & PSP_CTRL_RTRIGGER) costume_step(c, 1);
                if ((pressed & PSP_CTRL_CROSS) && row < MENU_MODES) { c->difficulty = row; c->mission = row_mission[row]; next = SCREEN_BRIEFING; leaving = 1; }
                if (pressed & PSP_CTRL_CIRCLE) { next = SCREEN_TITLE; leaving = 1; }
                break;
            case SCREEN_BRIEFING:
                if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) briefing_cursor = !briefing_cursor;
                if ((pressed & PSP_CTRL_CROSS) && briefing_cursor == 1 && menu_shop) {
                    frame = shop_run(menu_shop, pad, after_frame, frame);
                    held = 0xffffffffu;
                    break;
                }
                /* Start Mission; with L held, a fully powered Dante for this run (the save as it is) */
                if (pressed & PSP_CTRL_CROSS) { c->full_power = (now & PSP_CTRL_LTRIGGER) != 0; next = SCREEN_DONE; leaving = 1; }
                if (pressed & PSP_CTRL_CIRCLE) { next = SCREEN_MISSIONS; leaving = 1; }
                break;
            default:
                break;
            }
        }
        if (leaving) {
            if (++fade >= FADE_FRAMES) { screen = next; leaving = 0; }
        } else if (fade > 0) {
            --fade;
        }
        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xff000000);
        sceGuClear(GU_COLOR_BUFFER_BIT);
        begin_2d();
        switch (screen) {
        case SCREEN_TITLE: draw_title(title_cursor); break;
        case SCREEN_ORB_MODE: draw_orb_mode(c->gold_orb); break;
        case SCREEN_CHARACTER: draw_character(c->character == 3); break;
        case SCREEN_MISSIONS: draw_missions(c, row); break;
        case SCREEN_BRIEFING: draw_briefing(c, briefing_cursor); break;
        default: break;
        }
        fade_overlay((float)fade / (float)FADE_FRAMES);
        end_2d();
        sceGuFinish();
        sceGuSync(0, 0);
        if (after_frame) after_frame(frame);
        sceDisplayWaitVblankStart();
        menu_draw_buffer = sceGuSwapBuffers();
        ++frame;
    }
}

void menu_run(MenuChoice *choice, MenuPad pad, MenuAfterFrame after_frame) { flow(choice, SCREEN_TITLE, pad, after_frame); }

void menu_run_from_mission_select(MenuChoice *choice, MenuPad pad, MenuAfterFrame after_frame) { flow(choice, SCREEN_MISSIONS, pad, after_frame); }
void menu_run_from_briefing(MenuChoice *choice, MenuPad pad, MenuAfterFrame after_frame) { flow(choice, SCREEN_BRIEFING, pad, after_frame); }

/* ---- The Mission Clear results (CUIDResult, docs/GAME_FLOW.md "Mission Clear"): GDATA 1665's 14 models over Dante's
 * picture (IMG_RESULT), stepped as FUN_00361fd0's phases do. Colours are the PS2's (0x80 the texture as it is). */
#define RM_MODELS 14
#define RM_OBJECTS 8
typedef struct { int target, n, digit[7]; } RCounter;   /* FUN_00365b70's: n digits, most significant first, -1 blank */
typedef struct { int cur, tick, pos, mode; } RCount;      /* FUN_00365790 / 003657e0's state (+0x5d38 .. +0x5d34) */
static struct {
    unsigned char shown[RM_MODELS][RM_OBJECTS];
    short color[RM_MODELS][RM_OBJECTS];      /* PS2 levels: 0x80 normal */
    float du[RM_MODELS][RM_OBJECTS], dv[RM_MODELS][RM_OBJECTS];
    float scale13, dx13, dy13;
    int alpha13, band;
} rs;

/* FUN_00365b70 (places -1: every significant one) and FUN_00365b80 (only the `places` lowest). */
static void rcounter_set(RCounter *c, int value, int five, int places) {
    int i, len, p;
    if (value > 9999999) value = 9999999;
    c->n = five ? 5 : 7;
    c->target = value;
    for (i = 0; i < 7; ++i) c->digit[i] = -1;
    c->digit[c->n - 1] = value % 10;
    for (len = 1, p = 10; len < 7 && value >= p; ++len) p *= 10;
    if (places >= 0) len = places;
    for (i = 1, p = 10; i < len && i < c->n; ++i, p *= 10) c->digit[c->n - 1 - i] = value % (p * 10) / p;
}
static void rcount_start(RCount *k, const RCounter *c) { k->cur = 0; k->tick = 0; k->pos = c->n; k->mode = 0; }
/* FUN_003657e0: from the units up, each place spins 0-9 and back, then counts to its digit; 1 when done. */
static int rcount_step(RCount *k, const RCounter *c) {
    int place = 1, i;
    if (!c->target || k->pos < 1 || c->digit[k->pos - 1] == -1) return 1;
    for (i = 0; i < c->n - k->pos; ++i) place *= 10;
    if (!k->mode) {
        if (k->tick < 9) { ++k->tick; k->cur += place; }
        else { k->mode = 1; k->tick = 0; k->cur -= 9 * place; }
        return 0;
    }
    if (k->tick < c->digit[k->pos - 1]) { ++k->tick; k->cur += place; }
    else { k->tick = 0; --k->pos; k->mode = 0; }
    if (k->cur >= c->target) { k->cur = c->target; return 1; }
    return 0;
}
/* FUN_00364f10 / 00364fe0: a counter's digits onto a model's objects (a blank one hidden). */
static void rdigits(int model, const RCounter *c) {
    int i;
    for (i = 0; i < c->n; ++i) {
        rs.shown[model][i] = c->digit[i] >= 0;
        if (c->digit[i] >= 0) { rs.du[model][i] = result_digit_uv[c->digit[i]][0]; rs.dv[model][i] = result_digit_uv[c->digit[i]][1]; }
    }
}
/* FUN_00365a90: the time's six digits are the counter's last six, a blank one showing 0. */
static void rtime(const RCounter *c) {
    int i;
    for (i = 0; i < 6; ++i) {
        int d = c->digit[i + 1] < 0 ? 0 : c->digit[i + 1];
        rs.du[1][i] = result_digit_uv[d][0]; rs.dv[1][i] = result_digit_uv[d][1];
    }
}
static void rshow_all(int model, int on) { int i; for (i = 0; i < RM_OBJECTS; ++i) rs.shown[model][i] = (unsigned char)on; }

static void rquad(int model, int object, float dx, float dy, float scale, int alpha) {
    const Quad *q = group_quad(GROUP_RESULT_0 + model, object);
    int c = rs.color[model][object], level = c * 2 > 255 ? 255 : c * 2;
    float cx = (q->x0 + q->x1) * 0.5f + dx, cy = (q->y0 + q->y1) * 0.5f + dy, hw = (q->x1 - q->x0) * 0.5f * scale, hh = (q->y1 - q->y0) * 0.5f * scale;
    float u = rs.du[model][object], v = rs.dv[model][object];
    unsigned int a = (unsigned int)(alpha * 2 > 255 ? 255 : alpha * 2) << 24;
    bind_atlas(q->atlas);
    unit_quad(q->u0 + u, q->v0 + v, q->u1 + u, q->v1 + v, cx - hw, cy - hh, cx + hw, cy + hh, a | (unsigned int)level * 0x10101u, 0);
    if (c > 0x80) {   /* past the texture's own colour (the PS2 doubles it): the rest added */
        unsigned int extra = (unsigned int)((c - 0x80) * 2 > 255 ? 255 : (c - 0x80) * 2);
        sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xffffffffu);
        unit_quad(q->u0 + u, q->v0 + v, q->u1 + u, q->v1 + v, cx - hw, cy - hh, cx + hw, cy + hh, (extra * (alpha * 2 > 255 ? 255u : (unsigned int)alpha * 2u) / 255u) << 24 | 0xffffffu, 0);
        sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    }
}

static void result_draw(float fade) {
    /* The 4:3 layout on the wide screen: the rows keep to the picture's left (it's anchored there), the rank and
     * bonuses move right as far, the band spans, the choices stay in the middle. */
    static const signed char side[RM_MODELS] = {-1, -1, -1, -1, -1, -1, -1, 1, 1, 1, 1, 0, 0, 1};
    const float edge = (float)SCR_W / UNIT / 2.0f - 256.0f;
    float spread = layout_spread, dx = layout_dx;
    int m, o;
    sceGuStart(GU_DIRECT, list);
    sceGuClearColor(0xff000000);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    begin_2d();
    if (menu_result_vergil >= 0) draw_image(IMG_RESULT_V0 + (menu_result_vergil < 5 ? menu_result_vergil : 0));   /* Vergil: by costume */
    else draw_image(menu_result_pack >= 1 && menu_result_pack <= 5 ? IMG_RESULT_1 + menu_result_pack - 1 : IMG_RESULT);   /* by costume pack (FUN_003620d0) */
    layout_spread = 1.0f;
    for (m = 0; m < RM_MODELS; ++m) {
        const Group *g = (const Group *)at(header->group_table) + GROUP_RESULT_0 + m;
        layout_dx = side[m] * edge;
        for (o = 0; o < (int)g->count && o < RM_OBJECTS; ++o) {
            if (!rs.shown[m][o]) continue;
            if (m == 11) {   /* the band, across the screen, fading up from black */
                const Quad *q = group_quad(GROUP_RESULT_0 + 11, 0);
                int level = rs.band * 2 > 255 ? 255 : rs.band * 2;
                bind_atlas(q->atlas);
                span_quad(q->u0, q->v0, q->u1, q->v1, q->y0, q->y1, 0xff000000u | (unsigned int)level * 0x10101u);
            } else if (m == 13) rquad(m, o, rs.dx13, rs.dy13, rs.scale13, rs.alpha13);
            else rquad(m, o, 0.0f, 0.0f, 1.0f, 0x80);
        }
    }
    layout_spread = spread;
    layout_dx = dx;
    fade_overlay(fade);
    end_2d();
    sceGuFinish();
    sceGuSync(0, 0);
}

int menu_result(const ResultSheet *sheet, int flags, MenuPad pad, MenuAfterFrame after_frame) {
    static SceCtrlData data;
    RCounter row[RESULT_ROWS], bonus, boss, show;
    RCount count;
    unsigned int held = 0xffffffffu;
    int frame = 0, fade = FADE_FRAMES, phase = 1, sub = 0, step = 0, choice = 2, out = -1, r;
    int letter = 4 - sheet->overall, color = 0x80, only_next = flags & MENU_RESULT_ONLY_NEXT;
    float wait = 60.0f, pulse = 0.0f;   /* FUN_00362880: 60 frames once the screen is up */
    memset(&rs, 0, sizeof rs);
    for (r = 0; r < RM_MODELS * RM_OBJECTS; ++r) rs.color[r / RM_OBJECTS][r % RM_OBJECTS] = 0x80;
    rs.scale13 = 1.0f;
    rshow_all(0, 1);   /* FUN_003620d0: the heading and the rows' names */
    for (r = 0; r < RESULT_ROWS; ++r) {
        rcounter_set(&row[r], sheet->value[r], 0, -1);
        rs.du[6][r] = result_rank_uv[sheet->rank[r]][0]; rs.dv[6][r] = result_rank_uv[sheet->rank[r]][1];
    }
    rcounter_set(&bonus, sheet->bonus, 1, -1);
    rcounter_set(&boss, sheet->boss_bonus, 1, -1);
    memset(&count, 0, sizeof count);
    if (flags & MENU_RESULT_RESUME) {   /* back from Save (FUN_003087a0): all of it up, at the choices */
        rtime(&row[0]);
        rshow_all(1, 1);
        for (r = 1; r < RESULT_ROWS; ++r) rdigits(r + 1, &row[r]);
        for (r = 0; r < RESULT_ROWS; ++r) rs.shown[6][r] = 1;
        rshow_all(7, 1);
        if (!sheet->has_boss_bonus) rs.shown[7][3] = rs.shown[7][4] = 0;
        rs.shown[10][letter] = 1;
        rdigits(8, &bonus);
        if (sheet->has_boss_bonus) rdigits(9, &boss);
        rs.shown[11][0] = 1; rs.band = 0x80;
        if (only_next) rs.shown[12][2] = 1; else rshow_all(12, 1);
        phase = 7;
    }
    for (;;) {
        unsigned int now, pressed;
        int skip;
        if (pad) now = pad(frame);
        else { sceCtrlReadBufferPositive(&data, 1); now = data.Buttons; }
        pressed = now & ~held;
        held = now;
        skip = (pressed & PSP_CTRL_CROSS) != 0 && fade == 0;
        if (out >= 0) { if (++fade >= 30) break; }   /* the choice made: 30 frames out (FUN_003649e0) */
        else if (fade > 0) --fade;
        if (out < 0 && fade == 0) switch (phase) {
        case 1:
            if ((wait -= 1.0f) < 0.0f) { phase = 2; sub = 1; step = 0; }
            break;
        case 2:   /* FUN_003628f0: each row counts up, then its rank lands */
            if (skip && sub < 6) sub = 6;
            if (sub >= 1 && sub <= 5) {
                RCounter *c = &row[sub - 1];
                int model = sub;
                if (step == 0) {
                    step = 1;
                    if (sub == 1) rshow_all(1, 1);
                    rcount_start(&count, c);
                    rcounter_set(&show, 0, 0, -1);
                    if (sub == 1) rtime(&show); else rdigits(model, &show);
                } else if (step == 1) {
                    if (!rcount_step(&count, c)) {
                        if (sub == 1) { rcounter_set(&show, count.cur, 0, -1); rtime(&show); }
                        else { rcounter_set(&show, count.cur, 0, c->n - count.pos + 1); rdigits(model, &show); }
                    } else {
                        if (sub == 1) rtime(c); else rdigits(model, c);
                        step = 2; wait = 30.0f;
                    }
                    if (frame & 1) sfx_play_bank(SFX_BANK_RESULT, 0x1f, 0.0f, 1.0f);
                } else if (step == 2) {
                    if ((wait -= 1.0f) < 0.0f) {
                        step = 3; wait = 20.0f; color = 0xff;
                        rs.shown[6][sub - 1] = 1; rs.color[6][sub - 1] = (short)color;
                        sfx_play_bank(SFX_BANK_RESULT, 0x20, 0.0f, 1.0f);
                    }
                } else if (step == 3) {
                    if ((wait -= 1.0f) < 0.0f) {
                        if (color < 0x81) step = 4;
                        else color = color - 8 < 0x80 ? 0x80 : color - 8;
                    }
                    rs.color[6][sub - 1] = (short)color;
                } else { ++sub; step = 0; }
            } else if (sub == 6) {   /* everything at once */
                rtime(&row[0]);
                rshow_all(1, 1);
                for (r = 1; r < RESULT_ROWS; ++r) rdigits(r + 1, &row[r]);
                for (r = 0; r < RESULT_ROWS; ++r) { rs.shown[6][r] = 1; rs.color[6][r] = 0x80; }
                if (skip) sfx_play_bank(SFX_BANK_RESULT, 0x20, 0.0f, 1.0f);
                sub = 7; wait = 20.0f;
            } else if ((wait -= 1.0f) < 0.0f || skip) { phase = 3; sub = 0; }
            break;
        case 3:   /* FUN_00363860: Devil Hunter Rank, its letter dropping in */
            if (skip) { phase = 5; break; }
            if (sub == 0) { rs.shown[7][0] = 1; sfx_play_bank(SFX_BANK_RESULT, 0x21, 0.0f, 1.0f); wait = 60.0f; sub = 1; }
            else if (sub == 1) { if ((wait -= 1.0f) < 0.0f) sub = 2; }
            else if (sub == 2 || sub == 3) {
                if (sub == 2) {
                    rs.shown[13][letter] = 1; rs.scale13 = 10.0f; rs.alpha13 = 0; color = 0xff;
                    wait = 30.0f; sub = 3;
                }
                if ((wait -= 1.0f) < 0.0f) {
                    if (color < 0x81) { color = 0x80; rs.scale13 = 1.0f; rs.alpha13 = 0x80; sub = 4; }
                    else {
                        color = color - 4 < 0x80 ? 0x80 : color - 4;
                        rs.scale13 = rs.scale13 - 1.0f / 3.0f < 1.0f ? 1.0f : rs.scale13 - 1.0f / 3.0f;
                        rs.alpha13 = rs.alpha13 + 4 > 0x80 ? 0x80 : rs.alpha13 + 4;
                    }
                }
                rs.color[13][letter] = (short)color;
            } else if (sub == 4) {
                rs.shown[10][letter] = 1; rs.color[10][letter] = 0x80; rs.color[13][letter] = 0x80;
                sfx_play_bank(SFX_BANK_RESULT, 0x24, 0.0f, 1.0f);
                wait = 10.0f; sub = 5;
            } else if (sub == 5) {   /* a shake of -5..4 units for 10 frames */
                if ((wait -= 1.0f) < 0.0f) { rs.dx13 = rs.dy13 = 0.0f; sub = 6; }
                else { rs.dx13 = (float)(rand() % 10) - 5.0f; rs.dy13 = (float)(rand() % 10) - 5.0f; }
            } else { phase = 4; sub = 0; }
            break;
        case 4:   /* FUN_00364040: the bonuses count up */
            if (skip) { phase = 5; break; }
            if (sub == 0) { rs.shown[7][1] = rs.shown[7][2] = 1; sfx_play_bank(SFX_BANK_RESULT, 0x21, 0.0f, 1.0f); wait = 20.0f; sub = 1; }
            else if (sub == 1 || sub == 3) {
                if ((wait -= 1.0f) < 0.0f) {
                    RCounter *c = sub == 1 ? &bonus : &boss;
                    rcount_start(&count, c);
                    rcounter_set(&show, 0, 1, -1);
                    rdigits(sub == 1 ? 8 : 9, &show);
                    ++sub;
                }
            } else if (sub == 2 || sub == 4) {
                RCounter *c = sub == 2 ? &bonus : &boss;
                int model = sub == 2 ? 8 : 9;
                if (!rcount_step(&count, c)) { rcounter_set(&show, count.cur, 1, c->n - count.pos + 1); rdigits(model, &show); }
                else {
                    rdigits(model, c);
                    if (sub == 4 || !sheet->has_boss_bonus) sub = 5;
                    else { rs.shown[7][3] = rs.shown[7][4] = 1; sfx_play_bank(SFX_BANK_RESULT, 0x21, 0.0f, 1.0f); wait = 20.0f; sub = 3; }
                }
                if (frame & 1) sfx_play_bank(SFX_BANK_RESULT, 0x1f, 0.0f, 1.0f);
            } else { phase = 6; sub = 0; }
            break;
        case 5:   /* FUN_00364440: all of it, as it ends */
            rshow_all(7, 1);
            if (!sheet->has_boss_bonus) rs.shown[7][3] = rs.shown[7][4] = 0;
            rshow_all(13, 0);
            rs.shown[10][letter] = 1; rs.color[10][letter] = 0x80;
            sfx_play_bank(SFX_BANK_RESULT, 0x24, 0.0f, 1.0f);
            rdigits(8, &bonus);
            if (sheet->has_boss_bonus) rdigits(9, &boss);
            sfx_play_bank(SFX_BANK_RESULT, 0x21, 0.0f, 1.0f);
            phase = 6; sub = 0;
            break;
        case 6:   /* FUN_003646d0: the band fades up, then the choices */
            if (sub == 0) { rs.shown[11][0] = 1; rs.band = 0; wait = 60.0f; sub = 1; }
            if (sub == 1) {
                int up = rs.band >= 0x80;
                if (!up) rs.band = rs.band + 8 > 0x80 ? 0x80 : rs.band + 8;
                if ((wait -= 1.0f) < 0.0f && up) { sub = 2; wait = 60.0f; }
            } else if (sub == 2) {
                if (only_next) { rs.shown[12][2] = 1; } else rshow_all(12, 1);
                rs.color[12][0] = rs.color[12][1] = 0x40; rs.color[12][2] = 0x80;
                if ((wait -= 1.0f) < 0.0f || skip) { phase = 7; pulse = 0.0f; }
            }
            break;
        case 7: {   /* FUN_003649e0: Save / Mission Select / Next, the chosen one pulsing */
            int b, i;
            if (!only_next) {
                if (pressed & PSP_CTRL_RIGHT) { choice = choice < 2 ? choice + 1 : 0; sfx_play(2, 0.0f, 1.0f); pulse = 90.0f; }
                if (pressed & PSP_CTRL_LEFT) { choice = choice < 1 ? 2 : choice - 1; sfx_play(2, 0.0f, 1.0f); pulse = 90.0f; }
            }
            if ((pulse += 3.0f) > 360.0f) pulse = 0.0f;
            b = (int)((sinf(pulse / 360.0f * 6.283185f) + 1.0f) / 2.0f * 160.0f + 96.0f);
            for (i = 0; i < 3; ++i) rs.color[12][i] = (short)(i == choice ? (b > 255 ? 255 : b) : 0x40);
            if (pressed & PSP_CTRL_CROSS) { out = choice; sfx_play(4, 0.0f, 1.0f); }
            break;
        }
        default: break;
        }
        result_draw(out >= 0 ? (float)fade / 30.0f : (float)fade / (float)FADE_FRAMES);
        if (after_frame) after_frame(frame);
        sceDisplayWaitVblankStart();
        menu_draw_buffer = sceGuSwapBuffers();
        ++frame;
    }
    return out + 1;   /* FUN_003650a0: 1 Save, 2 Mission Select, 3 Next */
}

/* An unlock's notice after the results (FUN_0051e2e0's steps: each shown until X), one line each, on black. The
 * game shows a picture per condition (files 3800-3831, not read): the lines are the port's [stand-in]. */
void menu_notice(const char *const *lines, int count, MenuPad pad, MenuAfterFrame after_frame) {
    static SceCtrlData data;
    unsigned int held = 0xffffffffu;
    int frame = 0, k = 0;
    while (k < count) {
        unsigned int now, pressed;
        if (pad) now = pad(frame);
        else { sceCtrlReadBufferPositive(&data, 1); now = data.Buttons; }
        pressed = now & ~held;
        held = now;
        if ((pressed & PSP_CTRL_CROSS) && frame > 20) { sfx_play(4, 0.0f, 1.0f); ++k; frame = 0; if (k >= count) break; }
        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xff000000);
        sceGuClear(GU_COLOR_BUFFER_BIT);
        begin_2d();
        menu_font_draw((SCR_W - menu_font_width(20.0f, lines[k])) * 0.5f, SCR_H * 0.5f - 12.0f, 20.0f, lines[k], BRIGHT);
        menu_font_draw((SCR_W - menu_font_width(16.0f, "OK")) * 0.5f, SCR_H * 0.5f + 30.0f, 16.0f, "OK", DIM);
        end_2d();
        sceGuFinish();
        sceGuSync(0, 0);
        if (after_frame) after_frame(frame);
        sceDisplayWaitVblankStart();
        menu_draw_buffer = sceGuSwapBuffers();
        ++frame;
    }
}

void menu_show_loading(void) {
    const Atlas *a = (const Atlas *)at(header->atlas_table) + ATLAS_NOW_LOADING;
    sceGuStart(GU_DIRECT, list);
    sceGuClearColor(0xff000000);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    begin_2d();
    (void)a;
    menu_font_draw(SCR_W - 16.0f - menu_font_width(26.0f, "NOW LOADING"), SCR_H - 46.0f, 26.0f, "NOW LOADING", BRIGHT);
    end_2d();
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    menu_draw_buffer = sceGuSwapBuffers();
}

/* Status, below with the shop it shares its art with. */
static int status_page;
static void status_open(void);
static PauseAction status_update(unsigned int pressed);
static void status_draw(void);

void pause_open(void) {
    pause_cursor = 0;
    pause_confirm = 0;
    pause_yes = 0;
    status_page = 0;
}

static int pause_selectable(int row) { (void)row; return 1; }

PauseAction pause_update(unsigned int pressed) {
    menu_sounds(pressed);
    if (status_page) return status_update(pressed);
    if (pause_confirm) {
        if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) pause_yes = !pause_yes;
        if (pressed & PSP_CTRL_CIRCLE) pause_confirm = 0;
        if (pressed & PSP_CTRL_CROSS) {
            int item = pause_order[pause_cursor];
            pause_confirm = 0;
            if (pause_yes) return item == PAUSE_QUIT_ITEM ? PAUSE_QUIT : PAUSE_RESTART;
        }
        return PAUSE_NONE;
    }
    if (pressed & (PSP_CTRL_START | PSP_CTRL_CIRCLE)) return PAUSE_RESUME;
    if (pressed & PSP_CTRL_UP) pause_cursor = (pause_cursor + PAUSE_ROWS - 1) % PAUSE_ROWS;
    if (pressed & PSP_CTRL_DOWN) pause_cursor = (pause_cursor + 1) % PAUSE_ROWS;
    if ((pressed & PSP_CTRL_CROSS) && pause_selectable(pause_cursor)) {
        switch (pause_order[pause_cursor]) {
        case PAUSE_QUIT_ITEM:
        case PAUSE_RESTART_ITEM:
            pause_confirm = 1;
            pause_yes = 0;
            break;
        case PAUSE_OPTIONS_ITEM: return PAUSE_OPTIONS;
        case PAUSE_SAVE: return PAUSE_SAVE_DATA;
        case PAUSE_STATUS: status_open(); break;
        default: return PAUSE_RESUME;
        }
    }
    return PAUSE_NONE;
}

/* The Yellow Orb's face (the Game Over screen's own, GROUP_GAMEOVER_ORB quad 0) and a dark wash over the screen, for
 * the Game Over's rising orb (gameover.c): centred at cx, cy in PSP pixels, h tall, its aspect kept. */
static int gameover_gold;   /* Gold Orb mode: slot 1709's art (GROUP_GOLDOVER_*), else 1708's */
void menu_gameover_gold(int gold) { gameover_gold = gold != 0; }
void menu_draw_yellow_orb(float cx, float cy, float h, unsigned int color) {
    const Quad *q;
    float w;
    if (!header) return;
    q = group_quad(gameover_gold ? GROUP_GOLDOVER_ORB : GROUP_GAMEOVER_ORB, 0);
    w = h * (q->x1 - q->x0) / (q->y1 - q->y0);
    begin_2d();
    bind_atlas(q->atlas);
    sprite(q->u0, q->v0, q->u1, q->v1, cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f, color);
    end_2d();
}
/* The Game Over screen's own pieces (slot 1708, GROUP_GAMEOVER_*): part 0 the count, 1 the orb, 2 the words; drawn
 * at their places on the disc, the 4:3 layout kept whole in the middle. A count quad with digit >= 0 shows that
 * digit: the sheet's 0-4 on its first row and 5-9 on its second, a cell the quad's own size. */
void menu_draw_gameover(int part, int index, unsigned int color, int digit) {
    static const int groups[2][3] = {{GROUP_GAMEOVER_COUNT, GROUP_GAMEOVER_ORB, GROUP_GAMEOVER_WORDS},
                                     {GROUP_GOLDOVER_COUNT, GROUP_GOLDOVER_ORB, GROUP_GOLDOVER_WORDS}};
    const Quad *q;
    float du = 0.0f, dv = 0.0f, spread = layout_spread;
    if (!header || part < 0 || part > 2) return;
    q = group_quad(groups[gameover_gold][part], index);
    if (digit >= 0) { du = (float)(digit % 5) * (q->u1 - q->u0); dv = (float)(digit / 5) * (q->v1 - q->v0); }
    begin_2d();
    bind_atlas(q->atlas);
    layout_spread = 1.0f;
    unit_quad(q->u0 + du, q->v0 + dv, q->u1 + du, q->v1 + dv, q->x0, q->y0, q->x1, q->y1, color, 0);
    layout_spread = spread;
    end_2d();
}
void menu_draw_wash(unsigned int color) {
    begin_2d();
    sceGuDisable(GU_TEXTURE_2D);
    sprite(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, SCR_W, SCR_H, color);
    sceGuEnable(GU_TEXTURE_2D);
    end_2d();
}

void pause_draw(void) {
    int i;
    if (!header) return;
    if (status_page) { status_draw(); return; }
    begin_2d();
    sceGuDisable(GU_TEXTURE_2D);
    sprite(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, SCR_W, SCR_H, 0xa0000000);
    sceGuEnable(GU_TEXTURE_2D);
    {
        /* The two halves of the backdrop, meeting in the middle of the screen. */
        const Quad *l = group_quad(GROUP_PAUSE, PAUSE_BACK_LEFT), *r = group_quad(GROUP_PAUSE, PAUSE_BACK_RIGHT);
        bind_atlas(l->atlas);
        sprite(l->u0, l->v0, l->u1, l->v1, 0.0f, SCR_H / 2.0f - l->y1 * UNIT, SCR_W / 2.0f, SCR_H / 2.0f - l->y0 * UNIT, 0xc0ffffff);
        sprite(r->u0, r->v0, r->u1, r->v1, SCR_W / 2.0f, SCR_H / 2.0f - r->y1 * UNIT, (float)SCR_W, SCR_H / 2.0f - r->y0 * UNIT, 0xc0ffffff);
    }
    if (pause_confirm) {
        draw_quad(GROUP_PAUSE, pause_order[pause_cursor], BRIGHT);
        draw_quad_offset(GROUP_PAUSE, PAUSE_YES, pause_yes ? BRIGHT : DIM, 0.0f, -pause_confirm * 40.0f, 0);
        draw_quad_offset(GROUP_PAUSE, PAUSE_NO, pause_yes ? DIM : BRIGHT, 40.0f, -pause_confirm * 40.0f, 0);
    } else {
        for (i = 0; i < PAUSE_ROWS; ++i)
            draw_quad(GROUP_PAUSE, pause_order[i], i == pause_cursor ? BRIGHT : pause_selectable(i) ? DIM : LOCKED);
    }
    end_2d();
    sceGuEnable(GU_DEPTH_TEST);
}

/* ---- The Divinity Statue's shop (build/hdref/shop/shop_ui.md). Its index and Item screen work; Style,
 * Equip, Action and Guns show their art from the disc, not working yet. Prices are the game's
 * (shop_item_prices, from SLUS_213.61), rising with each one bought. */
enum { SHOP_INDEX, SHOP_ITEM, SHOP_STATIC, SHOP_SKILLS, SHOP_GUNS };
enum { ROW_STYLE, ROW_EQUIP, ROW_ITEM, ROW_ACTION, ROW_GUNS, ROW_EXIT, INDEX_ROWS };
#define ITEM_ROWS 7
/* The Item screen's rows (0x5db628 by 0x1d0d740): Vital Star S .. Purple Orb, then the mode's orb, the Yellow Orb (item
 * 7) in Yellow Orb mode, the Gold Orb (6) in Gold Orb mode. */
int menu_gold_orb;
static int row_item(int row) { return row < 6 ? row : menu_gold_orb ? 6 : 7; }
MenuText menu_text;
MenuDebug menu_debug;
MenuOptions menu_options;
#define DEBUG_COMBO (PSP_CTRL_START | PSP_CTRL_SELECT)
/* Both held, one of them just now: the debug menu, then the screen goes on. Returns 1 if it ran. */
static int debug_combo(unsigned int now, unsigned int pressed) {
    if (!menu_debug || (now & DEBUG_COMBO) != DEBUG_COMBO || !(pressed & DEBUG_COMBO)) return 0;
    menu_debug();
    return 1;
}
static ShopState *shop;
static int shop_screen, shop_cursor, index_cursor, shop_image, shop_confirm, shop_yes, shop_note;
/* The index's descriptions, by row (2294's messages). */
static const short index_text[INDEX_ROWS] = {20004, 20003, 20000, 20001, 20002, 20005};

static const char *shop_message(int screen, int id) {
    int i;
    for (i = 0; i < SHOP_TEXT_COUNT; ++i) if (shop_text[i].screen == screen && shop_text[i].id == id) return shop_text[i].text;
    return "";
}

/* Lines of text from a point, in PSP pixels. */
static void text_lines(int x, int y, const char *text, unsigned int color) {
    char line[64];
    int n = 0;
    if (!menu_text && MENU_GLYPH_ATLAS < 0) return;
    for (;; ++text) {
        if (*text == '\n' || !*text || n == 63) {
            line[n] = 0;
            if (MENU_GLYPH_ATLAS >= 0) menu_font_draw((float)x, (float)y - 3.0f, 18.0f, line, color);
            else menu_text(x, y, line, color);
            y += 16;
            n = 0;
            if (!*text) break;
            continue;
        }
        line[n++] = *text;
    }
    begin_2d();
}

/* A digit of the item screen's font over a digit quad: glyph g is at ((g % 5) x 32, (g / 5) x 48) of 256. */
static void shop_glyph(int group, int index, int g, float dx, float dy, unsigned int color) {
    const Quad *q = group_quad(group, index);
    float du = (float)(g % 5) * 0.125f, dv = (float)(g / 5) * 0.1875f;
    bind_atlas(q->atlas);
    unit_quad(q->u0 + du, q->v0 + dv, q->u1 + du, q->v1 + dv, q->x0 + dx, q->y0 + dy, q->x1 + dx, q->y1 + dy, color, 0);
}

/* The small font (24x40 of 256): glyph g at ((g % 5) x 24, (g / 5) x 40). */
static void small_glyph(int group, int index, int g) {
    const Quad *q = group_quad(group, index);
    float du = (float)(g % 5) * 0.09375f, dv = (float)(g / 5) * 0.15625f;
    bind_atlas(q->atlas);
    unit_quad(q->u0 + du, q->v0 + dv, q->u1 + du, q->v1 + dv, q->x0, q->y0, q->x1, q->y1, BRIGHT, 0);
}

/* A number right-aligned across a row's six digit places. */
static void shop_number(int row, int value, float dy, unsigned int color) {
    char text[16];
    (void)dy;
    snprintf(text, sizeof(text), "%d", value);
    font_in_quads(GROUP_ITEM_DIGITS, row * 6, row * 6 + 5, text, 1, color);
}

/* ---- Action (skills) and Guns: the game's tables (shop_skills, shop_gun_prices, from SLUS_213.61), listed in the
 * menu font over the screens' art [the game's own row art isn't laid out yet]. A skill's row only shows once its
 * weapon is his (Rebellion always) [inferred]; a Lv2 needs its Lv1 (the prerequisite entry). */
#include "savegame.h"
int bullets_level(int kind);
void bullets_set_level(int kind, int level);
extern int player_full_power;
static const char *const skill_weapon[5] = {"REBELLION", "CERBERUS", "AGNI & RUDRA", "NEVAN", "BEOWULF"};
static const char *const gun_names[5] = {"EBONY & IVORY", "SHOTGUN", "ARTEMIS", "SPIRAL", "KALINA ANN"};
static const char *skill_name(int bit) {
    switch (bit) {
    case 7: return "STINGER LV1"; case 8: return "STINGER LV2"; case 13: return "DRIVE";
    case 210: case 211: case 212: return "AIR HIKE";
    case 39: return "REVOLVER LV2"; case 37: return "WINDMILL";
    case 59: return "JET-STREAM LV2"; case 60: return "JET-STREAM LV3"; case 62: return "WHIRLWIND";
    case 86: return "REVERB SHOCK LV1"; case 87: return "REVERB SHOCK LV2"; case 85: return "BAT RIFT LV2";
    case 98: return "AIR RAID"; case 97: return "VOLUME UP";
    case 122: return "STRAIGHT LV2"; case 117: return "BEAST UPPERCUT"; case 118: return "RISING DRAGON";
    default: return "SKILL";
    }
}
int menu_skill_sold(int action) {
    int r, e;
    for (r = 0; r < 5; ++r) for (e = 0; e < 5; ++e) if (shop_skills[r][e][0] == action) return 1;
    return 0;
}
static unsigned int shop_weapons(void) { return 1u | 1u << 5 | savegame.got; }   /* Rebellion, Ebony & Ivory, and what play gave */
static int skill_owned(int bit) { return bit >= 0 && (shop->skills[bit >> 3] >> (bit & 7) & 1); }
static int skill_rows[25][2], skill_row_count;
static void skill_list(void) {
    int r, e;
    skill_row_count = 0;
    for (r = 0; r < 5; ++r)
        if (shop_weapons() >> r & 1)
            for (e = 0; e < 5; ++e)
                if (shop_skills[r][e][0] >= 0) { skill_rows[skill_row_count][0] = r; skill_rows[skill_row_count][1] = e; ++skill_row_count; }
}
static int gun_rows[5], gun_row_count;
static void gun_list(void) {
    int g;
    gun_row_count = 0;
    for (g = 0; g < 5; ++g) if (shop_weapons() >> (5 + g) & 1) gun_rows[gun_row_count++] = g;
}
static const char *shop_say;   /* the screens' line under the list */

/* X on a skill: bought already, its Lv1 first, too few orbs, or the confirm. */
static void skills_update(unsigned int pressed) {
    const int *s;
    if (!skill_row_count) { if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS)) shop_screen = SHOP_INDEX; return; }
    s = shop_skills[skill_rows[shop_cursor][0]][skill_rows[shop_cursor][1]];
    if (shop_confirm) {
        if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) shop_yes = !shop_yes;
        if (pressed & PSP_CTRL_CIRCLE) shop_confirm = 0;
        if (pressed & PSP_CTRL_CROSS) {
            shop_confirm = 0;
            if (shop_yes) {
                if (!shop->infinite_orbs) shop->red_orbs -= s[1];
                shop->skills[s[0] >> 3] |= (unsigned char)(1u << (s[0] & 7));
                shop_say = "BOUGHT";
            }
        }
        return;
    }
    if (pressed & PSP_CTRL_UP) { shop_cursor = (shop_cursor + skill_row_count - 1) % skill_row_count; shop_say = 0; }
    if (pressed & PSP_CTRL_DOWN) { shop_cursor = (shop_cursor + 1) % skill_row_count; shop_say = 0; }
    if (pressed & PSP_CTRL_CIRCLE) { shop_screen = SHOP_INDEX; return; }
    if (pressed & PSP_CTRL_CROSS) {
        int pre = s[2] >= 0 ? shop_skills[skill_rows[shop_cursor][0]][s[2]][0] : -1;
        if (skill_owned(s[0])) shop_say = "ALREADY LEARNED";
        else if (pre >= 0 && !skill_owned(pre)) shop_say = "LEARN THE LEVEL BEFORE IT FIRST";
        else if (!shop->infinite_orbs && shop->red_orbs < s[1]) shop_say = "NOT ENOUGH RED ORBS";
        else { shop_confirm = 1; shop_yes = 1; shop_say = 0; }
    }
}

static void guns_update(unsigned int pressed) {
    int g, level, price, full = player_full_power;
    if (!gun_row_count) { if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS)) shop_screen = SHOP_INDEX; return; }
    g = gun_rows[shop_cursor];
    player_full_power = 0;   /* the levels bought, not a full-power run's */
    level = bullets_level(g);
    player_full_power = full;
    price = level < 3 ? shop_gun_prices[g][level - 1] : -1;
    if (shop_confirm) {
        if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) shop_yes = !shop_yes;
        if (pressed & PSP_CTRL_CIRCLE) shop_confirm = 0;
        if (pressed & PSP_CTRL_CROSS) {
            shop_confirm = 0;
            if (shop_yes) {
                if (!shop->infinite_orbs) shop->red_orbs -= price;
                bullets_set_level(g, level + 1);
                shop_say = "UPGRADED";
            }
        }
        return;
    }
    if (pressed & PSP_CTRL_UP) { shop_cursor = (shop_cursor + gun_row_count - 1) % gun_row_count; shop_say = 0; }
    if (pressed & PSP_CTRL_DOWN) { shop_cursor = (shop_cursor + 1) % gun_row_count; shop_say = 0; }
    if (pressed & PSP_CTRL_CIRCLE) { shop_screen = SHOP_INDEX; return; }
    if (pressed & PSP_CTRL_CROSS) {
        if (price < 0) shop_say = "AT ITS HIGHEST LEVEL";
        else if (!shop->infinite_orbs && shop->red_orbs < price) shop_say = "NOT ENOUGH RED ORBS";
        else { shop_confirm = 1; shop_yes = 1; shop_say = 0; }
    }
}

static void shop_list_footer(void) {
    char orbs[32];
    snprintf(orbs, sizeof(orbs), "RED ORBS %d", shop->red_orbs);
    text_lines(SCR_W - 10 - (int)menu_font_width(18.0f, orbs), 8, orbs, 0xff4040ff);
    if (shop_confirm) text_lines(40, SCR_H - 40, shop_yes ? "BUY IT?   > YES     NO" : "BUY IT?     YES   > NO", 0xffffffff);
    else if (shop_say) text_lines(40, SCR_H - 40, shop_say, 0xff80c0ff);
    text_lines(40, SCR_H - 22, "X BUY   O BACK", 0xffb0b0b0);
}

static void skills_draw(void) {
    int i, first = shop_cursor > 9 ? shop_cursor - 9 : 0;
    draw_image(IMG_ACTION_SHOP);
    text_lines(40, 12, "ACTION", 0xffffffff);
    if (!skill_row_count) text_lines(40, 40, "NOTHING TO LEARN", 0xffb0b0b0);
    for (i = first; i < skill_row_count && i < first + 10; ++i) {
        const int *s = shop_skills[skill_rows[i][0]][skill_rows[i][1]];
        char line[64], price[16];
        unsigned int color = i == shop_cursor ? 0xffffffff : 0xff909090;
        snprintf(line, sizeof line, "%s  %s", skill_weapon[skill_rows[i][0]], skill_name(s[0]));
        if (skill_owned(s[0])) snprintf(price, sizeof price, "LEARNED");
        else snprintf(price, sizeof price, "%d", s[1]);
        text_lines(40, 36 + (i - first) * 18, line, color);
        text_lines(330, 36 + (i - first) * 18, price, skill_owned(s[0]) ? 0xff80ff80 : color);
    }
    shop_list_footer();
}

static void guns_draw(void) {
    int i, full = player_full_power;
    draw_image(IMG_GUN_SHOP);
    text_lines(40, 12, "GUNS", 0xffffffff);
    player_full_power = 0;
    for (i = 0; i < gun_row_count; ++i) {
        int g = gun_rows[i], level = bullets_level(g);
        char line[64], price[16];
        unsigned int color = i == shop_cursor ? 0xffffffff : 0xff909090;
        snprintf(line, sizeof line, "%s  LV%d", gun_names[g], level);
        if (level >= 3) snprintf(price, sizeof price, "MAX");
        else snprintf(price, sizeof price, "%d", shop_gun_prices[g][level - 1]);
        text_lines(40, 36 + i * 18, line, color);
        text_lines(330, 36 + i * 18, price, level >= 3 ? 0xff80ff80 : color);
    }
    player_full_power = full;
    shop_list_footer();
}

void shop_open(ShopState *state) {
    shop = state;
    shop_screen = SHOP_INDEX;
    index_cursor = ROW_ITEM;
    shop_cursor = 0;
    shop_confirm = 0;
    shop_note = 0;
}

int shop_update(unsigned int pressed) {
    if (!shop) return 1;
    switch (shop_screen) {
    case SHOP_INDEX:
        if (pressed & PSP_CTRL_UP) index_cursor = (index_cursor + INDEX_ROWS - 1) % INDEX_ROWS;
        if (pressed & PSP_CTRL_DOWN) index_cursor = (index_cursor + 1) % INDEX_ROWS;
        if (pressed & PSP_CTRL_CIRCLE) return 1;
        if (pressed & PSP_CTRL_CROSS) {
            switch (index_cursor) {
            case ROW_EXIT: return 1;
            case ROW_ITEM: shop_screen = SHOP_ITEM; shop_cursor = 0; shop_note = 0; break;
            case ROW_STYLE: shop_screen = SHOP_STATIC; shop_image = IMG_STYLE_SHOP; break;
            case ROW_EQUIP: shop_screen = SHOP_STATIC; shop_image = IMG_EQUIP_SHOP; break;
            case ROW_ACTION: shop_screen = SHOP_SKILLS; skill_list(); shop_cursor = 0; shop_confirm = 0; shop_say = 0; break;
            case ROW_GUNS: shop_screen = SHOP_GUNS; gun_list(); shop_cursor = 0; shop_confirm = 0; shop_say = 0; break;
            default: shop_screen = SHOP_STATIC; shop_image = IMG_GUN_SHOP; break;
            }
        }
        break;
    case SHOP_ITEM:
        if (shop_confirm) {
            if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) shop_yes = !shop_yes;
            if (pressed & PSP_CTRL_CIRCLE) shop_confirm = 0;
            if (pressed & PSP_CTRL_CROSS) {
                int item = row_item(shop_cursor), price = (int)shop_item_prices[item][shop->bought[item] < 7 ? shop->bought[item] : 7];
                shop_confirm = 0;
                if (shop_yes) {
                    if (!shop->infinite_orbs && shop->red_orbs < price) shop_note = 20102;
                    else {
                        if (!shop->infinite_orbs) shop->red_orbs -= price;
                        ++shop->owned[item];
                        if (shop->bought[item] < 255) ++shop->bought[item];
                        shop_note = 0;
                    }
                }
            }
            break;
        }
        if (pressed & PSP_CTRL_UP) { shop_cursor = (shop_cursor + ITEM_ROWS - 1) % ITEM_ROWS; shop_note = 0; }
        if (pressed & PSP_CTRL_DOWN) { shop_cursor = (shop_cursor + 1) % ITEM_ROWS; shop_note = 0; }
        if (pressed & PSP_CTRL_CIRCLE) { shop_screen = SHOP_INDEX; break; }
        if (pressed & PSP_CTRL_CROSS) {
            int item = row_item(shop_cursor), buys = shop_item_max_buys[item];
            if (shop->owned[item] >= shop_item_max_held[item] || (buys > 0 && shop->bought[item] >= buys)) shop_note = 20103;
            else { shop_confirm = 1; shop_yes = 1; shop_note = 0; }
        }
        break;
    case SHOP_SKILLS: skills_update(pressed); break;
    case SHOP_GUNS: guns_update(pressed); break;
    default:
        if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS)) shop_screen = SHOP_INDEX;
        break;
    }
    return 0;
}

static void shop_draw_index(void) {
    int i;
    draw_image(IMG_CUSTOMIZE);
    draw_quad(GROUP_CUSTOM_BARS, index_cursor, BRIGHT);
    draw_quad(GROUP_CUSTOM_LABELS, 0, BRIGHT);   /* CUSTOMIZE */
    for (i = 0; i < INDEX_ROWS; ++i) draw_quad(GROUP_CUSTOM_LABELS, 1 + i, i == index_cursor ? BRIGHT : DIM);
    draw_quad(GROUP_CUSTOM_BOX, 0, 0xe0ffffff);
    {
        /* The box's top left, in pixels: the same spread as the quads. */
        const Quad *b = group_quad(GROUP_CUSTOM_BOX, 0);
        float centre = (b->x0 + b->x1) * 0.5f * SPREAD, half = (b->x1 - b->x0) * 0.5f;
        int x = (int)(SCR_W / 2.0f + (centre - half) * UNIT) + 12, y = (int)(SCR_H / 2.0f - b->y1 * UNIT) + 10;
        text_lines(x, y, shop_message(0, index_text[index_cursor]), 0xffffffff);
        if (index_cursor == ROW_STYLE || index_cursor == ROW_EQUIP) text_lines(x, y + 26, "(not working yet)", 0xff8080ff);
    }
    {
        char orbs[32];
        snprintf(orbs, sizeof(orbs), "RED ORBS %d", shop->red_orbs);
        text_lines(SCR_W - 10 - (int)menu_font_width(18.0f, orbs), 8, orbs, 0xff4040ff);
    }
}

static void shop_draw_items(void) {
    int i;
    draw_image(IMG_ITEM_SHOP);
    for (i = 0; i < ITEM_ROWS; ++i) {
        unsigned int color = i == shop_cursor ? BRIGHT : DIM;
        int item = row_item(i), price = (int)shop_item_prices[item][shop->bought[item] < 7 ? shop->bought[item] : 7];
        if (item == 7) {   /* the Yellow Orb's row: its name in the font in the Gold Orb's place [the row's own lettering isn't read] */
            font_in_quads(GROUP_ITEM_ROWS, i, 0, "YELLOW ORB", -1, color);
        } else {
            draw_quad(GROUP_ITEM_ROWS, i, color);
            draw_quad(GROUP_ITEM_ICONS, i, BRIGHT);
        }
        shop_number(i, price, 0.0f, color);
    }
    /* The bottom bar: Yellow Orbs held, and Blue Orb fragments of 4, in the small font. */
    draw_quad(GROUP_ITEM_ROWS, ITEM_ROWS, BRIGHT);
    draw_quad(GROUP_ITEM_YELLOW, 2, BRIGHT);
    {
        char text[16];
        snprintf(text, sizeof(text), "%02d", shop->owned[7]);
        font_in_quads(GROUP_ITEM_YELLOW, 1, 0, text, -1, BRIGHT);
        draw_quad(GROUP_ITEM_FRAGMENT, 3, BRIGHT);
        snprintf(text, sizeof(text), "%d/4", shop->blue_fragments % 4);
        font_in_quads(GROUP_ITEM_FRAGMENT, 2, 0, text, -1, BRIGHT);
    }
    /* How many of the chosen one are held, of how many. */
    {
        char text[16];
        snprintf(text, sizeof(text), "%02d/%02d", shop->owned[row_item(shop_cursor)], shop_item_max_held[row_item(shop_cursor)]);
        font_in_quads(GROUP_ITEM_COUNT, 0, 4, text, 0, BRIGHT);
    }
    {
        char orbs[32];
        snprintf(orbs, sizeof(orbs), "RED ORBS %d", shop->red_orbs);
        text_lines(SCR_W - 10 - (int)menu_font_width(18.0f, orbs), 8, orbs, 0xff4040ff);
    }
    {
        static const short names[8] = {20003, 20004, 20005, 20006, 20000, 20001, 20002, 20028};   /* 0x5db640 by item */
        const char *text = shop_confirm ? shop_message(1, 20101) : shop_note ? shop_message(1, shop_note) : shop_message(1, 20100);
        int x = SCR_W / 2 + 40;
        text_lines(x, 60, shop_message(1, names[row_item(shop_cursor)]), 0xff60e0ff);
        text_lines(x, 80, text, 0xffffffff);
        if (shop_confirm) text_lines(x, 112, shop_yes ? "> YES     NO" : "  YES   > NO", 0xffffffff);
        text_lines(x, SCR_H - 22, "X BUY   O BACK", 0xffb0b0b0);
    }
}

void shop_draw(void) {
    if (!header || !shop) return;
    begin_2d();
    switch (shop_screen) {
    case SHOP_INDEX: shop_draw_index(); break;
    case SHOP_ITEM: shop_draw_items(); break;
    case SHOP_SKILLS: skills_draw(); break;
    case SHOP_GUNS: guns_draw(); break;
    default:
        draw_image(shop_image);
        text_lines(SCR_W / 2 - 100, SCR_H - 22, "NOT WORKING YET   O BACK", 0xffb0b0b0);
        break;
    }
    end_2d();
}

int shop_run(ShopState *state, MenuPad pad, MenuAfterFrame after_frame, int frame) {
    static SceCtrlData data;
    unsigned int held = 0xffffffffu;
    shop_open(state);
    for (;;) {
        unsigned int now, pressed;
        if (pad) now = pad(frame);
        else { sceCtrlReadBufferPositive(&data, 1); now = data.Buttons; }
        pressed = now & ~held;
        held = now;
        if (debug_combo(now, pressed)) { held = 0xffffffffu; pressed = 0; }
        menu_sounds(pressed);
        if (shop_update(pressed)) break;
        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xff000000);
        sceGuClear(GU_COLOR_BUFFER_BIT);
        shop_draw();
        sceGuFinish();
        sceGuSync(0, 0);
        if (after_frame) after_frame(frame);
        sceDisplayWaitVblankStart();
        menu_draw_buffer = sceGuSwapBuffers();
        ++frame;
    }
    return frame;
}

/* ---- The pause menu's Status (CUIDStatusIndex, slot 2637): laid out like Customize. Item (CUIDStatusItem) works;
 * Equip, Map and File aren't in yet. Item uses the item shop's screen (slot 2649), as the game's does, listing what
 * he holds with its name, and uses one as FUN_00427660 in SLUS_213.61 does (main.c's PAUSE_USE_ITEM). */
enum { STATUS_INDEX = 1, STATUS_ITEM, STATUS_EQUIP, STATUS_MAP, STATUS_FILE };
enum { SROW_ITEM, SROW_EQUIP, SROW_MAP, SROW_FILE, SROW_EXIT, STATUS_ROWS };
#define STATUS_TEXT 4        /* shop_text's screen for 2637's messages */
#define STATUS_LIST 7        /* the item screen's rows: Vital Star S to the Gold Orb (the Yellow Orb is on its bar) */
static int status_cursor, status_item_cursor, status_confirm, status_yes, status_note, status_used;
static int status_hp_full, status_dt_full;
static int status_list[STATUS_LIST], status_count;
static const short status_item_names[STATUS_LIST] = {20003, 20004, 20005, 20006, 20000, 20001, 20002};

void pause_set_gauges(int hp_full, int dt_full) { status_hp_full = hp_full; status_dt_full = dt_full; }
/* ---- Status > Equip (CUIDStatusWeapon: vtable 0x612910, update FUN_004c3bd0, set-up of a side FUN_004c4870, its
 * weapon names FUN_004c4fe0, the EXP text FUN_004c5990). A view: side 0 the guns, side 1 the devil arms (it opens on
 * 0, +0x3de5); L1 / R1 change side (sound 0xc), cross or triangle leave (sound 3). The game carries two of each and
 * highlights both; the port carries every weapon it holds, so the one in hand is highlighted [stand-in]. */
static struct { unsigned int owned; int melee, gun, style, level; unsigned int exp, next; } status_equip;
static int equip_side;
void pause_set_equip(unsigned int owned, int melee, int gun, int style, int level, unsigned int exp, unsigned int next) {
    status_equip.owned = owned; status_equip.melee = melee; status_equip.gun = gun; status_equip.style = style;
    status_equip.level = level; status_equip.exp = exp; status_equip.next = next;
}
/* A PS2 vertex colour (R, G, B, A in memory, 0x80 = 1.0) as the PSP's. */
static unsigned int ps2_color(unsigned int c) {
    unsigned int r = (c & 0xff) * 2, g = (c >> 8 & 0xff) * 2, b = (c >> 16 & 0xff) * 2;
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return 0xff000000u | b << 16 | g << 8 | r;
}
/* A quad drawn from its left edge to frac of its width (the EXP bar's fill, its +0x184 scale). */
static void draw_quad_fill(int group, int index, unsigned int color, float frac) {
    const Quad *q = group_quad(group, index);
    if (frac <= 0.0f) return;
    if (frac > 1.0f) frac = 1.0f;
    bind_atlas(q->atlas);
    unit_quad(q->u0, q->v0, q->u0 + (q->u1 - q->u0) * frac, q->v1, q->x0, q->y0, q->x0 + (q->x1 - q->x0) * frac, q->y1, color, 0);
}
/* The game's text places are in its 640 x 448 frame. */
static int equip_text_x(int x) { return (int)(SCR_W / 2.0f + ((float)x * 0.8f - 256.0f) * SPREAD * UNIT); }
static int equip_text_y(int y) { return (int)(SCR_H / 2.0f - (224.0f - (float)y) * UNIT); }

static void status_draw_equip(void) {
    /* 0x5db540: the style's quad in part 8 by the game's style (0 Swordmaster, 1 Gunslinger, 2 Trickster, 3 Royalguard,
     * 4 Quicksilver, 5 Doppelganger) and side; 0x5db590: its bar's colour. */
    static const unsigned char style_quad[6][2] = {{2, 12}, {3, 13}, {1, 11}, {4, 14}, {5, 15}, {6, 16}};
    static const unsigned int bar_color[6] = {0x803142b0u, 0x807c3d2fu, 0x801e4a58u, 0x80419a40u, 0x80c040c0u, 0x802060e0u};
    int side = equip_side, k, style = status_equip.style, levelled = style != 4 && style != 5;
    char text[32];
    draw_image(IMG_STATUS_EQUIP);
    draw_quad(GROUP_EQUIP_RINGS, side ? 2 : 0, BRIGHT);
    draw_quad(GROUP_EQUIP_RINGS, side ? 3 : 1, BRIGHT);
    draw_quad(GROUP_EQUIP_LABELS, side ? 2 : 0, BRIGHT);   /* R1 DEVIL ARMS on the guns' side, GUNS L1 on the other */
    draw_quad(GROUP_EQUIP_LABELS, side ? 3 : 1, BRIGHT);
    draw_quad(GROUP_EQUIP_LABELS, side ? 7 : 8, BRIGHT);
    /* The two guns' levels (+0x55 by slot): the port has no gun levels, so Lv1 [stand-in]. */
    if (!side) { draw_quad(GROUP_EQUIP_LABELS, 9, BRIGHT); draw_quad(GROUP_EQUIP_LABELS, 4, BRIGHT); }
    if (style >= 0 && style < 6) {
        draw_quad(GROUP_EQUIP_STYLE, style_quad[style][side], BRIGHT);
        draw_quad(GROUP_EQUIP_STYLE, side ? 10 : 0, BRIGHT);   /* STYLE */
        if (levelled) {
            draw_quad(GROUP_EQUIP_STYLE, status_equip.level + (side ? 0x11 : 7), BRIGHT);
            draw_quad(GROUP_EQUIP_BAR, side ? 2 : 0, BRIGHT);
            draw_quad_fill(GROUP_EQUIP_BAR, side ? 3 : 1, ps2_color(bar_color[style]),
                           status_equip.next ? (float)status_equip.exp / (float)status_equip.next : 0.0f);
            /* 0x30fc <N00> (EXP), 0x30fe "/", 0x30fd <N01> (the level's EXP); the game puts them at (400 or 0xb0, 0xb2) in
             * FUN_00319660's frame, which isn't read: here under the bar [stand-in]. */
            {
                const Quad *q = group_quad(GROUP_EQUIP_BAR, side ? 2 : 0);
                snprintf(text, sizeof(text), "%u/%u", status_equip.exp, status_equip.next);
                text_lines((int)(SCR_W / 2.0f + q->x0 * SPREAD * UNIT), (int)(SCR_H / 2.0f - q->y0 * UNIT) + 2, text, 0xffffffff);
            }
        }
    }
    for (k = 0; k < 10; ++k) {   /* the rows: the weapons in hand of this side (FUN_00417110: row k is weapon k) */
        int held = side ? k == status_equip.melee : k == status_equip.gun;
        if (held && (side ? k < 5 : k >= 5)) draw_quad(GROUP_EQUIP_ROWS, k, BRIGHT);
    }
    for (k = 0; k < 5; ++k) {   /* id6003 / id6002's names: shown if held (FUN_004c44a0's masks), tinted if in hand */
        int weapon = side ? k : 5 + k;
        int in_hand = side ? weapon == status_equip.melee : weapon == status_equip.gun;
        if (status_equip.owned >> weapon & 1)
            draw_quad(side ? GROUP_EQUIP_ARM_NAMES : GROUP_EQUIP_GUN_NAMES, k, ps2_color(in_hand ? 0x8040c0c0u : 0x80808080u));
    }
    draw_quad(GROUP_EQUIP_BOX, side ? 1 : 0, BRIGHT);
    text_lines(equip_text_x(0xaf), SCR_H - 22, "L/R CHANGE   O EXIT", 0xffb0b0b0);   /* 0x3108: <BTN 17> Exit */
}
/* ---- Status > Map (CUIDStatusMap: vtable 0x610de0, update FUN_00489c90, draw FUN_0048a000, set-up FUN_0048a610).
 * State 3 (FUN_0048a9f0) picks an area from the mission's list (FUN_004953b0: an area once a room of it is visited),
 * state 4 (FUN_0048aee0) its visited rooms, six shown (FUN_0048bcd0), cross toggling the zoom on the room (its record,
 * FUN_004956a0) and the stick moving the view within 256 (zoomed 320) of the area's centre. The pieces: the area's
 * backdrop (id 1901 + map, dimmed to 0x40 while the rooms are listed, FUN_0048bf90), the frame (id1908 = 2982), the
 * map file's frame (part 0, hidden in areas 0, 1, 24 and 25, FUN_0048d120), a room's MOD each visited room (its
 * colour by FUN_0048cb60: Dante's room orange, the selected one pulsing), the doors' markers (part 1, FUN_00495950),
 * and the selected room's picture (id number + 1000, FUN_0048d8a0). The tables are map_runtime.h (prepare_map.py);
 * the files MAP.BIN, read when the area's map changes. */
#include "map_runtime.h"
typedef struct { unsigned int width, height, palette, pixels; } MapTexture;
typedef struct { unsigned int first, count; } MapPart;
typedef struct { unsigned int texture, first, count; } MapMesh;
typedef struct { float u, v, x, y; } MapVertex;
static char map_path[256];
static unsigned char *map_file, *map_picture;
static int map_file_loaded = -1, map_picture_loaded = -1;
static const MapTexture *map_textures;
static const MapPart *map_parts;
static const MapMesh *map_meshes;
static const MapVertex *map_vertices;
static unsigned int map_part_count, map_mesh_count;
static unsigned int map_visits[MAP_AREAS];          /* the 0x9784 object's words: an area's rooms seen, a bit each */
static int map_mission, map_room = -1, map_area = -1;   /* +0xd4, +0xd0, +0xd2 */
static int map_state, map_area_cursor, map_room_cursor, map_room_top, map_zoom, map_frames;
static signed char map_areas[16];
static short map_rooms[20];
static float map_view_x, map_view_y, map_view_scale, map_stick_x, map_stick_y;
static int map_room_fade, map_picture_fade;

void pause_set_map_path(const char *path) { snprintf(map_path, sizeof map_path, "%s", path); }
void pause_set_stick(float x, float y) { map_stick_x = x; map_stick_y = y; }

static int map_room_index(int number) {
    int r;
    for (r = 0; r < MAP_ROOMS; ++r) if (map_room_number[r] == number) return r;
    return -1;
}
static const MapRoomRecord *map_record(int area, int room) {
    int k;
    for (k = 0; k < 25 && map_area_records[area][k].room != -1; ++k)
        if (map_area_records[area][k].room == room) return &map_area_records[area][k];
    return 0;
}
static int map_visited(int area, int room) {   /* FUN_00494fa0 */
    const MapRoomRecord *r = map_record(area, room);
    return r && (map_visits[(int)r->word] >> r->bit & 1u);
}
static int map_list_of(int mission) { return mission == 1 ? 0 : mission == 2 ? 1 : mission <= 13 ? 2 : 3; }

/* A room entered in a mission (main.c): the game's visit bits (every area's record of the room), its room and area. */
void pause_map_room(int mission, int number) {
    int room = map_room_index(number), a, k, list;
    map_mission = mission;
    map_room = room;
    if (room < 0 || mission < 1 || mission > 20) { map_area = -1; return; }
    for (a = 0; a < MAP_AREAS; ++a) {
        const MapRoomRecord *r = map_record(a, room);
        if (r) map_visits[(int)r->word] |= 1u << r->bit;
    }
    list = map_list_of(mission);
    map_area = -1;
    for (k = 0; k < 16 && map_area < 0; ++k) {
        a = map_area_list[list][k];
        if (a >= 0 && map_record(a, room)) map_area = a;
    }
}
void pause_map_reset(void) { memset(map_visits, 0, sizeof map_visits); map_room = map_area = -1; }

/* FUN_00495de0: the room a list shows in a slot, by the room Dante is in (the rooms' alternates); the ones by the
 * game's flags (+0x76c bit 0x4000 / 0x10) aren't kept [stand-in]. */
static int map_room_shown(int area, int room) {
    static const short alternate[][2] = {{0x29, 0x92}, {0x4c, 0x91}, {0x17, 0x90}, {0x72, 0x8f}, {0x34, 0x8e}, {0x3a, 0x8d},
        {0x59, 0x8c}, {0x56, 0x8b}, {0x47, 0x8a}, {0x41, 0x89}, {0x44, 0x88}, {0x62, 0x87}, {0x27, 0x86}, {0x19, 0x85},
        {5, 0x84}, {0x70, 0x79}, {0x36, 0x38}};
    int k;
    for (k = 0; k < (int)(sizeof alternate / sizeof alternate[0]); ++k)
        if (room == alternate[k][0] && map_room == alternate[k][1]) return map_room;
    if (room == 0x73 && map_room >= 0x7a && map_room <= 0x82) return map_room;
    if (room == 2 && map_visited(area, 0xb)) return 0xb;
    if (room == 9 && map_visited(area, 10)) return 10;
    return room;
}
static void map_fill_rooms(int area) {   /* FUN_0048a7a0 / FUN_00495510 */
    int k, n = 0;
    for (k = 0; k < 20; ++k) map_rooms[k] = -1;
    for (k = 0; k < 20; ++k) {
        int room = map_area_rooms[area][k];
        if (room < 0) continue;
        room = map_room_shown(area, room);
        if (map_visited(area, room) && map_room_number[room] >= 0) map_rooms[n++] = (short)room;
    }
}
static void map_fill_areas(void) {   /* FUN_0048a610 / FUN_004953b0 */
    int k, n = 0, list = map_list_of(map_mission);
    for (k = 0; k < 16; ++k) map_areas[k] = -1;
    for (k = 0; k < 16; ++k) {
        int a = map_area_list[list][k];
        if (a >= 0 && map_visits[a]) map_areas[n++] = (signed char)a;
    }
}
static int map_area_selected(void) { return map_areas[map_area_cursor]; }
static int map_file_of(int area) {   /* 2200 / 2222's variants by the game's state: the first [stand-in] */
    return area >= 0 ? map_area_file[area][map_mission == 11 && map_area_file[area][1] >= 0 ? 1 : 0] : -1;
}

static unsigned char *map_read(int entry, unsigned int *size) {
    unsigned int at[2];
    unsigned char *data = 0;
    SceUID fd = map_path[0] ? sceIoOpen(map_path, PSP_O_RDONLY, 0) : -1;
    if (fd < 0) return 0;
    sceIoLseek(fd, 16 + 8 * entry, PSP_SEEK_SET);
    if (sceIoRead(fd, at, 8) == 8 && at[1] && (data = memalign(16, at[1])) != 0) {
        sceIoLseek(fd, at[0], PSP_SEEK_SET);
        if (sceIoRead(fd, data, at[1]) != (int)at[1]) { free(data); data = 0; }
    }
    sceIoClose(fd);
    if (data) { sceKernelDcacheWritebackRange(data, at[1]); *size = at[1]; }
    return data;
}
static void map_load_file(int index) {
    unsigned int size, textures;
    const unsigned int *w;
    if (index == map_file_loaded) return;
    free(map_file);
    map_file = 0;
    map_file_loaded = index;
    map_room_fade = 0;
    if (index < 0 || !(map_file = map_read(index, &size))) return;
    w = (const unsigned int *)map_file;
    map_part_count = w[0];
    textures = w[1];
    map_textures = (const MapTexture *)(w + 2);
    map_parts = (const MapPart *)(map_textures + textures);
    w = (const unsigned int *)(map_parts + map_part_count);
    map_mesh_count = w[0];
    map_meshes = (const MapMesh *)(w + 1);
    w = (const unsigned int *)(map_meshes + map_mesh_count);
    map_vertices = (const MapVertex *)(w + 1);
}
static void map_load_picture(int room) {
    unsigned int size;
    if (room == map_picture_loaded) return;
    free(map_picture);
    map_picture = 0;
    map_picture_loaded = room;
    map_picture_fade = 0;
    if (room >= 0) map_picture = map_read(MAP_FILES + room, &size);
}
static void map_free(void) {
    free(map_file); free(map_picture);
    map_file = map_picture = 0;
    map_file_loaded = map_picture_loaded = -1;
}

/* The view (+0x9840 / +0x9844 / +0x984c): the area's, or zoomed the room's record. */
static void map_view_area(int area) {
    map_view_x = map_area_view[area][0]; map_view_y = map_area_view[area][1]; map_view_scale = map_area_view[area][3];
}
static void map_view_room(int area, int room) {
    int k;
    for (k = 0; k < MAP_VIEWS; ++k)
        if (map_room_views[k].room == room && map_room_views[k].area == area) {
            map_view_x = map_room_views[k].x; map_view_y = map_room_views[k].y; map_view_scale = map_room_views[k].scale;
            return;
        }
}

static void map_open(void) {
    int k;
    map_fill_areas();
    map_state = 3;
    map_area_cursor = 0;
    for (k = 0; k < 16 && map_areas[k] >= 0; ++k) if (map_areas[k] == map_area) map_area_cursor = k;
    map_zoom = 0;
    if (map_areas[0] >= 0) { map_view_area(map_area_selected()); map_fill_rooms(map_area_selected()); }
}

static void map_update(unsigned int pressed) {
    int area = map_area_selected();
    if (area < 0) { if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS | PSP_CTRL_TRIANGLE)) { map_free(); status_page = STATUS_INDEX; } return; }
    if (map_state == 3) {   /* FUN_0048a9f0: up / down through the areas, cross to the rooms, back to the index */
        int before = map_area_cursor;
        if (pressed & PSP_CTRL_DOWN) do { map_area_cursor = (map_area_cursor + 1) % 16; } while (map_areas[map_area_cursor] < 0);
        if (pressed & PSP_CTRL_UP) do { map_area_cursor = (map_area_cursor + 15) % 16; } while (map_areas[map_area_cursor] < 0);
        if (before != map_area_cursor) { area = map_area_selected(); map_view_area(area); map_fill_rooms(area); }
        if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE)) { map_free(); status_page = STATUS_INDEX; return; }
        if (pressed & PSP_CTRL_CROSS) {   /* FUN_0048aee0 state 0: the rooms, on Dante's own if it's this area */
            int k;
            map_state = 4;
            map_zoom = 0;
            map_fill_rooms(area);
            map_view_area(area);
            map_room_cursor = map_room_top = 0;
            if (area == map_area)
                for (k = 0; k < 20 && map_rooms[k] >= 0; ++k) if (map_rooms[k] == map_room) map_room_cursor = k;
            map_room_top = map_room_cursor < 6 ? map_room_cursor : 5;
        }
        return;
    }
    {   /* state 4: up / down one, right / left a page of five, cross the zoom, circle back to the areas */
        int before = map_room_cursor, step;
        if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE)) { map_state = 3; map_zoom = 0; map_view_area(area); return; }
        for (step = 0; step < ((pressed & PSP_CTRL_RIGHT) ? 5 : (pressed & PSP_CTRL_DOWN) ? 1 : 0); ++step)
            if (map_room_cursor < 19 && map_rooms[map_room_cursor + 1] >= 0) { ++map_room_cursor; if (map_room_top < 5) ++map_room_top; }
        for (step = 0; step < ((pressed & PSP_CTRL_LEFT) ? 6 : (pressed & PSP_CTRL_UP) ? 1 : 0); ++step)
            if (map_room_cursor > 0) { --map_room_cursor; if (map_room_top > 0) --map_room_top; }
        if (pressed & PSP_CTRL_CROSS) {
            map_zoom = !map_zoom;
            if (map_zoom) map_view_room(area, map_rooms[map_room_cursor]); else map_view_area(area);
        }
        if (before != map_room_cursor && map_zoom) map_view_room(area, map_rooms[map_room_cursor]);
    }
    /* The stick moves the view 4 a frame (its tilt over 0x40 of 0x80), kept within 256 (zoomed 320) of the area's. */
    if (map_stick_x * map_stick_x + map_stick_y * map_stick_y > 0.25f) {
        float len = sqrtf(map_stick_x * map_stick_x + map_stick_y * map_stick_y), limit = map_zoom ? 320.0f : 256.0f, dx, dy, d;
        map_view_x -= map_stick_x / len * 4.0f;
        map_view_y -= map_stick_y / len * 4.0f;
        dx = map_view_x - map_area_view[area][0]; dy = map_view_y - map_area_view[area][1];
        d = sqrtf(dx * dx + dy * dy);
        if (d > limit) { map_view_x = map_area_view[area][0] + dx / d * limit; map_view_y = map_area_view[area][1] + dy / d * limit; }
    }
}

/* The map's pieces sit in the frame (2982), which the wide screen moves right by its centre's spread. */
#define MAP_FRAME_CENTRE 102.3f
static float map_dx(void) { return MAP_FRAME_CENTRE * (SPREAD - 1.0f); }
static void map_bind(unsigned int texture) {
    const MapTexture *t = &map_textures[texture];
    texture_w = (float)t->width; texture_h = (float)t->height;
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuClutLoad(256 / 8, map_file + t->palette);
    sceGuTexMode(GU_PSM_T8, 0, 0, 0);
    sceGuTexImage(0, (int)t->width, (int)t->height, (int)t->width, map_file + t->pixels);
    sceGuTexFlush();
}
/* A mesh of a part: in map units through the view (scale, then the view's place) or, unviewed, as laid out. */
static void map_draw_mesh(unsigned int mesh, int viewed, unsigned int color) {
    const MapMesh *m = &map_meshes[mesh];
    Vertex *v;
    unsigned int k;
    float s = viewed ? map_view_scale : 1.0f, tx = viewed ? map_view_x : 0.0f, ty = viewed ? map_view_y : 0.0f, dx = map_dx();
    if (!m->count) return;
    map_bind(m->texture);
    v = sceGuGetMemory(sizeof(Vertex) * m->count);
    for (k = 0; k < m->count; ++k) {
        const MapVertex *p = &map_vertices[m->first + k];
        v[k].u = p->u * texture_w; v[k].v = p->v * texture_h; v[k].color = color;
        v[k].x = SCR_W / 2.0f + (p->x * s + tx + dx) * UNIT;
        v[k].y = SCR_H / 2.0f - (p->y * s + ty) * UNIT;
        v[k].z = 0.0f;
    }
    sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, (int)m->count, 0, v);
}
static void map_draw_part(unsigned int part, int viewed, unsigned int color) {
    unsigned int k;
    if (part >= map_part_count) return;
    for (k = 0; k < map_parts[part].count; ++k) map_draw_mesh(map_parts[part].first + k, viewed, color);
}
static unsigned int map_alpha(unsigned int color, int fade, int full) { return (color & 0xffffff) | (unsigned int)(fade * 255 / full) << 24; }

/* FUN_00495950's bits for a door marker (its low nibble, the mesh's own side): 1 known, 2 passed, 8 Dante's room's.
 * "Passed" is FUN_004950f0's record, which isn't kept: both rooms visited stands in; bits 4 (a door shut by its
 * enemies, 0x1c's list) and 0x10 (the door he came in by, +0xff / +0xfe) aren't kept [stand-in]. */
static unsigned int map_door_bits(int area, int mesh) {
    unsigned int bits = 0;
    int k;
    for (k = 0; k < 20; ++k) {
        const MapDoor *d = &map_doors[area][k];
        int a, b;
        if (d->mesh < 0) break;
        if (d->mesh != mesh) continue;
        a = map_visited(area, d->room_a); b = map_visited(area, d->room_b);
        switch (d->type) {
        case 0: bits |= 1; break;
        case 1: case 4: case 5: if (a || b) bits |= a && b ? 3 : 1; break;
        case 2: if (a || b) bits |= 3; break;
        case 3:
            if (a || b) bits |= a && b ? 3 : 1;
            if (area == map_area && (map_room == d->room_a || map_room == d->room_b)) bits |= 8;
            break;
        }
    }
    return bits;
}
static int map_door_partner(int area, int mesh) {   /* FUN_004957a0 (without area 13's flooded swaps) */
    int k, out = -1;
    for (k = 0; k < 20 && map_doors[area][k].mesh >= 0; ++k) {
        if (map_doors[area][k].mesh == mesh) out = map_doors[area][k].partner;
        if (map_doors[area][k].partner == mesh) out = map_doors[area][k].mesh;
    }
    return out;
}

/* The game's text places are in its 640 x 448 frame (x scaled by 0.8 to the 512 of the art). Lists here are 1.5 times
 * the game's 12-line pitch, which is too small to read on the PSP [port's]. */
static float map_text_units_x(int x) { return (float)x * 0.8f - 256.0f; }
static float map_text_px_y(float y) { return SCR_H / 2.0f - (192.0f - y * 384.0f / 448.0f) * UNIT; }
static void map_text(float units_x, float shift, float y448, const char *text, unsigned int color) {
    menu_font_draw(SCR_W / 2.0f + (units_x + shift) * UNIT, map_text_px_y(y448) - 6.0f, 12.0f, text, color);
}
static void map_line(float units_x0, float units_x1, float shift, float y448, unsigned int color) {
    float y = map_text_px_y(y448);
    sceGuDisable(GU_TEXTURE_2D);
    sprite(0.0f, 0.0f, 0.0f, 0.0f, SCR_W / 2.0f + (units_x0 + shift) * UNIT, y, SCR_W / 2.0f + (units_x1 + shift) * UNIT, y + 1.0f, color);
    sceGuEnable(GU_TEXTURE_2D);
}

static void map_draw(void) {
    int area = map_area_selected(), k, list_mode = map_state == 4;
    float wave = sinf((float)((map_frames * 8) % 360) / 360.0f * 6.283185f), left = -EDGE_UNITS;
    unsigned int pulse = (unsigned int)(wave * 32.0f + 128.0f) & 0xff;
    ++map_frames;
    if (area < 0) {
        draw_image(IMG_STATUS);
        text_lines(SCR_W / 2 - 60, SCR_H / 2, "No map yet.", 0xffffffff);
        return;
    }
    /* The backdrop, dimmed while the rooms are listed (+0x978a bit 0x10: 0x404040), and the frame. */
    {
        const unsigned char *pixels = image_get(IMG_MAP_0 + map_area_backdrop[area]);
        if (pixels) {
            sceGuTexMode(GU_PSM_5650, 0, 0, 0);
            sceGuTexImage(0, 512, 512, MENU_IMAGE_W, pixels);
            sceGuTexFlush();
            texture_w = texture_h = 1.0f;
            sprite(0.0f, 0.0f, (float)MENU_ART_W, (float)MENU_ART_H, 0.0f, 0.0f, (float)MENU_ART_W, (float)MENU_ART_H, list_mode ? 0xff808080 : BRIGHT);
        }
    }
    draw_quad(GROUP_MAP_FRAME, 0, BRIGHT);
    map_load_file(map_file_of(area));
    if (list_mode && map_rooms[map_room_cursor] >= 0) map_load_picture(map_rooms[map_room_cursor]);
    if (map_file) {
        const MapRoomRecord *r;
        const Quad *f = group_quad(GROUP_MAP_FRAME, 0);
        float l, t, rr, b;
        if (map_room_fade < 32) ++map_room_fade;
        /* The selected room's picture (priority 4, fading in by 0x10 a frame). */
        if (list_mode && map_picture) {
            const float *q = (const float *)(map_picture + 8);
            unsigned int w = ((const unsigned int *)map_picture)[0], h = ((const unsigned int *)map_picture)[1];
            if (map_picture_fade < 4) ++map_picture_fade;
            texture_w = (float)w; texture_h = (float)h;
            sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
            sceGuClutLoad(256 / 8, map_picture + 32);
            sceGuTexMode(GU_PSM_T8, 0, 0, 0);
            sceGuTexImage(0, (int)w, (int)h, (int)w, map_picture + 32 + 1024);
            sceGuTexFlush();
            sprite(0.0f, 0.0f, q[0], q[1], SCR_W / 2.0f + (q[2] + map_dx()) * UNIT, SCR_H / 2.0f - q[5] * UNIT,
                   SCR_W / 2.0f + (q[4] + map_dx()) * UNIT, SCR_H / 2.0f - q[3] * UNIT, map_alpha(0xffffff, map_picture_fade, 4));
        }
        /* The map, kept in the frame's window [port's: the game doesn't clip it]. */
        unit_box(f->x0, f->y0, f->x1, f->y1, &l, &t, &rr, &b);
        sceGuScissor((int)l, (int)t, (int)rr, (int)b);
        sceGuEnable(GU_SCISSOR_TEST);
        if (area != 0 && area != 1 && area != 24 && area != 25) map_draw_part(0, 0, map_alpha(0xffffff, map_room_fade, 32));
        for (k = 0; k < 20; ++k) {   /* FUN_0048cb60 case 4: the rooms' colours */
            int room = map_rooms[k], selected = list_mode && k == map_room_cursor;
            unsigned int c;
            if (room < 0 || !(r = map_record(area, room)) || r->part < 2) continue;
            if (area == map_area && room == map_room) c = selected ? 0x804000c0u + pulse * 0x100u : 0x8040a0c0u;
            else c = selected ? 0x80000000u + pulse * 0x10101u : 0x80606060u;
            map_draw_part((unsigned int)r->part, 1, map_alpha(ps2_color(c), map_room_fade, 32));
        }
        if (map_part_count > 1) {   /* FUN_0048d120: the markers, all hidden, then each shown by its partner's bits */
            for (k = 0; k < (int)map_parts[1].count; ++k) {
                unsigned int bits = map_door_bits(area, k), c = 0;
                int partner = map_door_partner(area, k);
                if (!bits || partner < 0 || partner >= (int)map_parts[1].count) continue;
                if (bits & 1) c = 0x80306060u;
                if (bits & 2) c = 0x8040e040u;
                if (bits & 4) c = 0x80e04040u;
                if (bits & 8) c = 0x804040e0u;
                map_draw_mesh(map_parts[1].first + (unsigned int)partner, 1, map_alpha(ps2_color(c), map_room_fade, 32));
            }
        }
        sceGuDisable(GU_SCISSOR_TEST);
        sceGuScissor(0, 0, SCR_W, SCR_H);
    }
    /* FUN_0048bb00: the areas at (0x100, 0x18 + 12n), the chosen 0xc0c0c0, the rest 0x303030; listing the rooms, the
     * area alone at (0x20, 0x20) in 0x40c0c0 over a line. FUN_0048bcd0: six rooms from (0x20, 0x30), and below them
     * 21020 (more) or a line. */
    if (!list_mode) {
        float frame_left = (group_quad(GROUP_MAP_FRAME, 0)->x0 + group_quad(GROUP_MAP_FRAME, 0)->x1) * 0.5f * SPREAD -
                           (group_quad(GROUP_MAP_FRAME, 0)->x1 - group_quad(GROUP_MAP_FRAME, 0)->x0) * 0.5f;
        for (k = 0; k < 16; ++k)
            if (map_areas[k] >= 0)
                map_text(frame_left + 4.0f, 0.0f, 24.0f + 18.0f * (float)k, map_area_name[(int)map_areas[k]],
                         ps2_color(k == map_area_cursor ? 0x80c0c0c0u : 0x80303030u) | 0xff000000u);
        map_text(map_text_units_x(0x1d8) - 140.0f, map_dx(), 420.0f, map_help_areas, 0xffb0b0b0);
    } else {
        map_text(map_text_units_x(0x20), left, 32.0f, map_area_name[area], ps2_color(0x8040c0c0u));
        map_line(map_text_units_x(0x20), map_text_units_x(0xc0), left, 50.0f, 0x80ffffff);
        for (k = 0; k < 6; ++k) {
            int at = map_room_cursor - map_room_top + k, room = at < 20 ? map_rooms[at] : -1;
            if (room >= 0)
                map_text(map_text_units_x(0x20), left, 56.0f + 18.0f * (float)k, map_room_name[room],
                         ps2_color(at == map_room_cursor ? 0x80c0c0c0u : 0x80303030u) | 0xff000000u);
        }
        k = map_room_cursor - map_room_top + 6;
        if (k < 20 && map_rooms[k] >= 0) map_text(map_text_units_x(0x66), left, 56.0f + 18.0f * 6.0f, "v", ps2_color(0x80808080u));
        else map_line(map_text_units_x(0x20), map_text_units_x(0xc0), left, 56.0f + 18.0f * 6.0f + 4.0f, 0x80ffffff);
        map_text(map_text_units_x(0x1d8) - 170.0f, map_dx(), 420.0f, map_help_rooms, 0xffb0b0b0);
    }
}

/* ---- Status > File (CUIDStatusFile: vtable 0x60ddf0, update FUN_0042d6b0; a section is CUIDStatusFileSec: 0x60ed50,
 * update FUN_00452ac0). The index's six rows (up / down, cross opens one) are described by 2719's 20000-20005; a section
 * shows a category at a time (L1 / R1 change it, FUN_00455e80's carousel), its entries' icons five a row (the cursor
 * +0xa925, three rows shown, FUN_00452ac0 states 6-8), the chosen entry's name strip and its description (2760). An
 * entry is shown when its rule holds (FUN_00456e90); the others are hidden. The tables are file_runtime.h
 * (prepare_file.py); the name and icon textures are FILE.BIN, read when the category changes. */
#include "file_runtime.h"
#define FILE_TEXT_SCREEN 5   /* shop_text's screen for 2719's messages */
static char file_path[256];
static unsigned char *file_names, *file_icons;
static int file_names_loaded = -1, file_icons_loaded = -1;
static int file_state, file_row, file_category, file_entry;
static unsigned int file_seen_bits[2], file_owned;
static const unsigned char *file_items;
static int file_items_count, file_style_levels[4];

void pause_set_file_path(const char *path) { snprintf(file_path, sizeof file_path, "%s", path); }
void pause_file_seen(int spawn_class) { if (spawn_class >= 0 && spawn_class < 64) file_seen_bits[spawn_class >> 5] |= 1u << (spawn_class & 31); }
void pause_set_file_state(const unsigned char *items, int count, unsigned int owned, const int *style_levels) {
    int k;
    file_items = items; file_items_count = count; file_owned = owned;
    for (k = 0; k < 4; ++k) file_style_levels[k] = style_levels ? style_levels[k] : 0;
}

/* FUN_00456e90's rule. 0: shown. 1: an enemy seen (FUN_00457580: any class whose 0x5c9910 pair is this one). 0x80nn:
 * the session's item bit nn (+0x770): the port's item states, and its weapons for the devil arms' and guns' ids. 0x1000:
 * a style's level (+0xc9). The rest (0x40nn the moves bought, 0x2000 the library's flags, 2-7 the counts and the clears)
 * aren't kept by the port: shown [stand-in]. */
static int file_rule_holds(int section, int category, int entry, unsigned int rule) {
    int k;
    if (rule == 0) return 1;
    if (rule == 1) {
        int c = category, e = entry;
        if (c == 1 && e == 1) e = 2;
        if (c == 1 && e == 12) e = 11;
        for (k = 0; k < 64; ++k)
            if (file_seen[k][0] == c && file_seen[k][1] == e && (file_seen_bits[k >> 5] >> (k & 31) & 1u)) return 1;
        return 0;
    }
    if (rule & 0x8000) {
        int item = rule & 0xff;
        if (section == 2) return file_owned >> category & 1u;        /* Cerberus 0x17 ... Beowulf 0x1b */
        if (section == 3) return file_owned >> (5 + category) & 1u;  /* the guns 0x1d ... 0x21 */
        return file_items && item < file_items_count && file_items[item] != 0;
    }
    if (rule & 0x1000) {
        int style = rule >> 8 & 0xf;
        return style < 4 && file_style_levels[style] >= (int)(rule >> 4 & 0xf);
    }
    return 1;
}
static int file_category_first(int section);
static int file_entry_shown(int category, int k) {
    const FileCategory *c = &file_categories[category];
    return file_rule_holds(c->section, category - file_category_first(c->section), k, file_entries[c->first + k].rule);
}
static const char *file_text(int id) {
    int k;
    for (k = 0; k < FILE_TEXTS; ++k) if (file_texts[k].id == id) return file_texts[k].text;
    return "";
}

static unsigned char *file_read(int entry) {
    unsigned int at[2];
    unsigned char *data = 0;
    SceUID fd = file_path[0] && entry >= 0 ? sceIoOpen(file_path, PSP_O_RDONLY, 0) : -1;
    if (fd < 0) return 0;
    sceIoLseek(fd, 8 + 8 * entry, PSP_SEEK_SET);
    if (sceIoRead(fd, at, 8) == 8 && at[1] && (data = memalign(16, at[1])) != 0) {
        sceIoLseek(fd, at[0], PSP_SEEK_SET);
        if (sceIoRead(fd, data, at[1]) != (int)at[1]) { free(data); data = 0; }
        else sceKernelDcacheWritebackRange(data, at[1]);
    }
    sceIoClose(fd);
    return data;
}
static void file_load(unsigned char **data, int *loaded, int entry) {
    if (entry == *loaded) return;
    free(*data);
    *loaded = entry;
    *data = file_read(entry);
}
static void file_free(void) {
    free(file_names); free(file_icons);
    file_names = file_icons = 0;
    file_names_loaded = file_icons_loaded = -1;
}
/* A texture of a FILE.BIN file, bound; 0 if it hasn't it. */
static int file_bind(const unsigned char *data, int texture) {
    const unsigned int *t;
    if (!data || texture < 0 || texture >= (int)((const unsigned int *)data)[0]) return 0;
    t = (const unsigned int *)data + 1 + 4 * texture;
    texture_w = (float)t[0]; texture_h = (float)t[1];
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuClutLoad(256 / 8, data + t[2]);
    sceGuTexMode(GU_PSM_T8, 0, 0, 0);
    sceGuTexImage(0, (int)t[0], (int)t[1], (int)t[0], data + t[3]);
    sceGuTexFlush();
    return 1;
}

static int file_category_first(int section) {
    int k;
    for (k = 0; k < FILE_CATEGORIES; ++k) if (file_categories[k].section == section) return k;
    return 0;
}
static int file_category_count(int section) {
    int k, n = 0;
    for (k = 0; k < FILE_CATEGORIES; ++k) n += file_categories[k].section == section;
    return n;
}
static void file_first_entry(void) {
    int k, n = file_categories[file_category].count;
    file_entry = -1;
    for (k = 0; k < n && file_entry < 0; ++k) if (file_entry_shown(file_category, k)) file_entry = k;
}

static void file_open(void) { file_state = 1; file_row = 0; }

/* An entry's own page (cross on it, CUIDStatusFileSec): its picture (FILEPAGE.BIN) until O / X / triangle, or its film
 * (a move's IPU film, CUIDStatusFileIpu 0x615740: MOVIES/F<id>.MOV) played through. */
static int file_page_picture = -1;
static void file_update(unsigned int pressed) {
    if (file_state == 3) {
        if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE | PSP_CTRL_CROSS)) file_state = 2;
        return;
    }
    if (file_state == 1) {   /* FUN_0042d6b0: up / down through the six, cross opens, circle back */
        if (pressed & PSP_CTRL_UP) file_row = (file_row + 5) % 6;
        if (pressed & PSP_CTRL_DOWN) file_row = (file_row + 1) % 6;
        if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE)) { file_free(); status_page = STATUS_INDEX; }
        if (pressed & PSP_CTRL_CROSS) { file_state = 2; file_category = file_category_first(file_row); file_first_entry(); }
        return;
    }
    {
        int first = file_category_first(file_row), count = file_category_count(file_row), n = file_categories[file_category].count;
        int step = 0, k;
        if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE)) { file_state = 1; return; }
        if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {   /* L1 / R1: the category (+0xa924) */
            file_category = first + (file_category - first + ((pressed & PSP_CTRL_RTRIGGER) ? 1 : count - 1)) % count;
            file_first_entry();
            return;
        }
        if (file_entry < 0) return;
        if (pressed & PSP_CTRL_CROSS) {
            int page = file_entries[file_categories[file_category].first + file_entry].page;
            for (k = 0; k < FILE_PAGES; ++k) if (file_pages[k].id == page && page) {
                if (file_pages[k].picture >= 0) { file_page_picture = file_pages[k].picture; file_state = 3; }
                else if (menu_movie_hook) { char path[32]; snprintf(path, sizeof path, "MOVIES/F%d.MOV", page); menu_movie_hook(path); }
                break;
            }
            return;
        }
        if (pressed & PSP_CTRL_RIGHT) step = 1;
        if (pressed & PSP_CTRL_LEFT) step = -1;
        if (pressed & PSP_CTRL_DOWN) step = 5;
        if (pressed & PSP_CTRL_UP) step = -5;
        if (step) {   /* to the next shown entry that way */
            for (k = file_entry + step; k >= 0 && k < n; k += step > 0 ? 1 : -1)
                if (file_entry_shown(file_category, k) && (step == 1 || step == -1 || k % 5 == file_entry % 5 || (step > 0 ? k >= file_entry + 5 : k <= file_entry - 5))) { file_entry = k; break; }
        }
    }
}

static void file_draw(void) {
    int k;
    if (file_state == 3) {   /* the page's picture, as the Gallery shows one */
        sceGuDisable(GU_TEXTURE_2D);
        sprite(0, 0, 0, 0, 0.0f, 0.0f, SCR_W, SCR_H, 0xff000000u);
        sceGuEnable(GU_TEXTURE_2D);
        gallery_file = "FILEPAGE.BIN";
        if (gallery_load(file_page_picture)) {
            GalleryPicture *p = &gallery_shown;
            texture_w = (float)p->width; texture_h = (float)p->height;
            sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
            sceGuClutLoad(256 / 8, gallery_palette);
            sceGuTexMode(GU_PSM_T8, 0, 0, 0);
            sceGuTexImage(0, (int)p->width, (int)p->height, (int)p->width, gallery_pixels);
            sceGuTexFlush();
            layout_spread = 1.0f;
            layout_dx = 0.0f;
            unit_quad(p->u0, p->v0, p->u1, p->v1, p->x0, p->y0, p->x1, p->y1, BRIGHT, 0);
            layout_spread = SPREAD;
        }
        gallery_file = "GALLERY.BIN";
        return;
    }
    if (file_state == 1) {
        draw_image(IMG_FILE);
        draw_quad(GROUP_FILE_LABELS, 0, BRIGHT);   /* FILE */
        draw_quad(GROUP_FILE_BARS, file_row, BRIGHT);
        draw_quad(GROUP_FILE_BOX, 0, BRIGHT);
        for (k = 0; k < 6; ++k) draw_quad(GROUP_FILE_LABELS, 1 + k, k == file_row ? BRIGHT : DIM);
        {   /* 0x5c1840's description at the box (FUN_0042ded0) */
            const Quad *b = group_quad(GROUP_FILE_BOX, 0);
            float l, t, r, bb;
            unit_box(b->x0, b->y0, b->x1, b->y1, &l, &t, &r, &bb);
            text_lines((int)l + 10, (int)t + 10, shop_message(FILE_TEXT_SCREEN, 20000 + file_row), 0xffffffff);
        }
        text_lines(SCR_W - 150, SCR_H - 22, "X CONFIRM   O EXIT", 0xffb0b0b0);
        return;
    }
    {
        const FileCategory *c = &file_categories[file_category];
        int first = file_category_first(file_row), count = file_category_count(file_row), top;
        char text[48];
        draw_image(IMG_FILE_SECTION);
        file_load(&file_names, &file_names_loaded, c->names);
        file_load(&file_icons, &file_icons_loaded, c->icons);
        /* The band: the category's own text, and which of the section's it is. */
        {
            float l, t, r, b;
            unit_box(-256.0f, 95.0f, 256.0f, 130.0f, &l, &t, &r, &b);
            snprintf(text, sizeof text, "L1  %d / %d  R1", file_category - first + 1, count);
            menu_font_draw(r - menu_font_width(14.0f, text) - 10.0f, t + 4.0f, 14.0f, text, 0xffffffff);
            {
                char line[48];
                int n = 0;
                const char *s = c->text;
                while (*s && n < 47) { line[n++] = *s == '\n' ? ' ' : *s; ++s; }
                line[n] = 0;
                menu_font_draw(l + 12.0f, t + 4.0f, 14.0f, line, 0xffffffff);
            }
        }
        /* The icons, five a row, three rows from the chosen one's (FUN_00452ac0 state 8: +0xa928). */
        top = file_entry >= 0 ? (file_entry / 5 > 1 ? file_entry / 5 - 1 : 0) : 0;
        for (k = top * 5; k < c->count && k < (top + 3) * 5; ++k) {
            const FileEntry *e = &file_entries[c->first + k];
            float x0 = -230.0f + (float)(k % 5) * 40.0f, y1 = 50.0f - (float)(k / 5 - top) * 34.0f;
            int shown = file_entry_shown(file_category, k);
            if (shown && file_bind(file_icons, e->icon_tex)) {
                float cw = 0.25f, ch = 0.2f;   /* 20 cells a texture: 4 x 5 of 64 x 51.2 */
                float u0 = (float)(e->icon_cell % 4) * cw, v0 = (float)(e->icon_cell / 4) * ch;
                unit_quad(u0, v0 + 0.002f, u0 + cw, v0 + ch - 0.006f, x0, y1 - 30.0f, x0 + 37.5f, y1, k == file_entry ? BRIGHT : DIM, 0);
            }
            if (k == file_entry) {
                float l, t, r, b;
                unit_box(x0 - 2.0f, y1 - 32.0f, x0 + 39.5f, y1 + 2.0f, &l, &t, &r, &b);
                sceGuDisable(GU_TEXTURE_2D);
                sprite(0, 0, 0, 0, l, t, r, t + 1.0f, 0xffffffff); sprite(0, 0, 0, 0, l, b - 1.0f, r, b, 0xffffffff);
                sprite(0, 0, 0, 0, l, t, l + 1.0f, b, 0xffffffff); sprite(0, 0, 0, 0, r - 1.0f, t, r, b, 0xffffffff);
                sceGuEnable(GU_TEXTURE_2D);
            }
        }
        if (file_entry >= 0) {
            const FileEntry *e = &file_entries[c->first + file_entry];
            /* Its name strip (256 x 32, by texture and row) over the panel, and its icon large in the panel [port's]. */
            if (file_bind(file_names, e->name_tex)) {
                float v0 = (float)e->name_row * 32.0f / texture_h;
                unit_quad(0.0f, v0, 1.0f, v0 + 32.0f / texture_h, -30.0f, 80.0f, 195.0f, 108.0f, BRIGHT, 0);
            }
            if (file_bind(file_icons, e->icon_tex)) {
                float cw = 0.25f, ch = 0.2f;
                float u0 = (float)(e->icon_cell % 4) * cw, v0 = (float)(e->icon_cell / 4) * ch;
                unit_quad(u0, v0 + 0.002f, u0 + cw, v0 + ch - 0.006f, 17.0f, -100.0f, 167.0f, 20.0f, BRIGHT, 0);
            }
            {
                float l, t, r, b;
                unit_box(-240.0f, -183.0f, -34.0f, -60.0f, &l, &t, &r, &b);
                text_lines((int)l + 8, (int)t + 6, file_text(e->text), 0xffffffff);
            }
        } else text_lines(SCR_W / 2 - 80, SCR_H / 2, "No files yet.", 0xffffffff);
        text_lines(SCR_W - 170, SCR_H - 22, "L1/R1 CHANGE   O EXIT", 0xffb0b0b0);
    }
}

int pause_used_item(void) { return status_used; }

static void status_fill_list(void) {
    int k;
    status_count = 0;
    if (!menu_shop) return;
    for (k = 0; k < STATUS_LIST; ++k) if (menu_shop->owned[k]) status_list[status_count++] = k;
    if (status_item_cursor >= status_count) status_item_cursor = status_count ? status_count - 1 : 0;
}

static void status_open(void) {
    status_page = STATUS_INDEX;
    status_cursor = SROW_ITEM;
    status_confirm = 0;
    status_note = 0;
}

/* The message an item gets when chosen (FUN_00427450): 20051 "Use this item?", 20052 "You can't use this item now.",
 * 20053 "This item is used automatically." The Blue and Purple Orbs can be used in the game; here what's bought
 * of them already counts (player_set_capacity), so they say 20053 [stand-in]. */
static int status_item_message(int k) {
    switch (k) {
    case 0: case 1: return status_hp_full ? 20052 : 20051;
    case 2: return status_dt_full ? 20052 : 20051;
    case 3: return 20051;
    default: return 20053;
    }
}

static PauseAction status_update(unsigned int pressed) {
    if (status_page == STATUS_INDEX) {
        if (pressed & PSP_CTRL_UP) status_cursor = (status_cursor + STATUS_ROWS - 1) % STATUS_ROWS;
        if (pressed & PSP_CTRL_DOWN) status_cursor = (status_cursor + 1) % STATUS_ROWS;
        if (pressed & PSP_CTRL_CIRCLE) { status_page = 0; return PAUSE_NONE; }
        if (pressed & PSP_CTRL_START) { status_page = 0; return PAUSE_RESUME; }
        if (pressed & PSP_CTRL_CROSS) {
            if (status_cursor == SROW_EXIT) { status_page = 0; return PAUSE_RESUME; }   /* 20004 "Return to game." */
            if (status_cursor == SROW_EQUIP) { status_page = STATUS_EQUIP; equip_side = 0; return PAUSE_NONE; }
            if (status_cursor == SROW_MAP) { status_page = STATUS_MAP; map_open(); return PAUSE_NONE; }
            if (status_cursor == SROW_FILE) { status_page = STATUS_FILE; file_open(); return PAUSE_NONE; }
            if (status_cursor == SROW_ITEM) {
                status_page = STATUS_ITEM; status_item_cursor = 0; status_note = 0; status_confirm = 0;
                status_fill_list();
            }
        }
        return PAUSE_NONE;
    }
    if (status_page == STATUS_FILE) {
        if (pressed & PSP_CTRL_START) { file_free(); status_page = 0; return PAUSE_RESUME; }
        file_update(pressed);
        return PAUSE_NONE;
    }
    if (status_page == STATUS_MAP) {
        if (pressed & PSP_CTRL_START) { map_free(); status_page = 0; return PAUSE_RESUME; }
        map_update(pressed);
        return PAUSE_NONE;
    }
    if (status_page == STATUS_EQUIP) {
        /* FUN_004c3bd0 state 2: L1 to side 0, R1 to side 1; cross or triangle back (circle here, as the port's menus). */
        if (pressed & PSP_CTRL_LTRIGGER) equip_side = 0;
        if (pressed & PSP_CTRL_RTRIGGER) equip_side = 1;
        if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS | PSP_CTRL_TRIANGLE)) status_page = STATUS_INDEX;
        if (pressed & PSP_CTRL_START) { status_page = 0; return PAUSE_RESUME; }
        return PAUSE_NONE;
    }
    status_fill_list();
    if (status_confirm) {
        if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) status_yes = !status_yes;
        if (pressed & PSP_CTRL_CIRCLE) status_confirm = 0;
        if (pressed & PSP_CTRL_CROSS) {
            status_confirm = 0;
            if (status_yes && status_count) {
                status_used = status_list[status_item_cursor];
                if (status_used == 3) status_page = 0;   /* Holy Water: back to the game (0x32f4 = 1) */
                return PAUSE_USE_ITEM;
            }
        }
        return PAUSE_NONE;
    }
    if (pressed & PSP_CTRL_CIRCLE) { status_page = STATUS_INDEX; return PAUSE_NONE; }
    if (pressed & PSP_CTRL_START) { status_page = 0; return PAUSE_RESUME; }
    if (!status_count) return PAUSE_NONE;
    if (pressed & PSP_CTRL_UP) { status_item_cursor = (status_item_cursor + status_count - 1) % status_count; status_note = 0; }
    if (pressed & PSP_CTRL_DOWN) { status_item_cursor = (status_item_cursor + 1) % status_count; status_note = 0; }
    if (pressed & PSP_CTRL_CROSS) {
        int message = status_item_message(status_list[status_item_cursor]);
        if (message == 20051) { status_confirm = 1; status_yes = 1; status_note = 0; }
        else status_note = message;
    }
    return PAUSE_NONE;
}

static void status_draw_index(void) {
    int i;
    draw_image(IMG_STATUS);
    draw_quad(GROUP_STATUS_BARS, 1 + status_cursor, BRIGHT);
    draw_quad(GROUP_STATUS_LABELS, 0, BRIGHT);   /* STATUS */
    for (i = 0; i < STATUS_ROWS; ++i) {
        int working = 1;
        draw_quad(GROUP_STATUS_LABELS, 1 + i, i == status_cursor ? BRIGHT : working ? DIM : LOCKED);
    }
    draw_quad(GROUP_STATUS_BOX, 0, 0xe0ffffff);
    {
        const Quad *b = group_quad(GROUP_STATUS_BOX, 0);
        float centre = (b->x0 + b->x1) * 0.5f * SPREAD, half = (b->x1 - b->x0) * 0.5f;
        int x = (int)(SCR_W / 2.0f + (centre - half) * UNIT) + 12, y = (int)(SCR_H / 2.0f - b->y1 * UNIT) + 10;
        text_lines(x, y, shop_message(STATUS_TEXT, 20000 + status_cursor), 0xffffffff);
    }
}

static void status_draw_items(void) {
    int r;
    char text[16];
    draw_image(IMG_ITEM_SHOP);
    for (r = 0; r < STATUS_LIST; ++r) {
        unsigned int color = r == status_item_cursor ? BRIGHT : DIM;
        draw_quad(GROUP_ITEM_ROWS, r, r < status_count ? color : LOCKED);
        if (r < status_count) {
            int k = status_list[r];
            float dy = group_quad(GROUP_ITEM_ICONS, r)->y0 - group_quad(GROUP_ITEM_ICONS, k)->y0;
            draw_quad_offset(GROUP_ITEM_ICONS, k, BRIGHT, 0.0f, dy, 0);
            font_in_quads(GROUP_ITEM_DIGITS, r * 6, r * 6 + 5, shop_message(1, status_item_names[k]), -1, color);
        }
    }
    draw_quad(GROUP_ITEM_ROWS, ITEM_ROWS, BRIGHT);
    draw_quad(GROUP_ITEM_YELLOW, 2, BRIGHT);
    snprintf(text, sizeof(text), "%02d", menu_shop->owned[7]);
    font_in_quads(GROUP_ITEM_YELLOW, 1, 0, text, -1, BRIGHT);
    draw_quad(GROUP_ITEM_FRAGMENT, 3, BRIGHT);
    snprintf(text, sizeof(text), "%d/4", menu_shop->blue_fragments % 4);
    font_in_quads(GROUP_ITEM_FRAGMENT, 2, 0, text, -1, BRIGHT);
    {
        int x = SCR_W / 2 + 40;
        if (status_count) {
            int k = status_list[status_item_cursor];
            snprintf(text, sizeof(text), "%02d/%02d", menu_shop->owned[k], shop_item_max_held[k]);
            font_in_quads(GROUP_ITEM_COUNT, 0, 4, text, 0, BRIGHT);
            text_lines(x, 60, shop_message(1, status_item_names[k]), 0xff60e0ff);
        }
        text_lines(x, 80, shop_message(1, status_confirm ? 20051 : status_note ? status_note : 20050), 0xffffffff);
        if (status_confirm) text_lines(x, 112, status_yes ? "> YES     NO" : "  YES   > NO", 0xffffffff);
        text_lines(x, SCR_H - 22, "X USE   O BACK", 0xffb0b0b0);
    }
}

static void status_draw(void) {
    begin_2d();
    if (status_page == STATUS_ITEM && menu_shop) status_draw_items();
    else if (status_page == STATUS_EQUIP) status_draw_equip();
    else if (status_page == STATUS_MAP) map_draw();
    else if (status_page == STATUS_FILE) file_draw();
    else status_draw_index();
    end_2d();
    sceGuEnable(GU_DEPTH_TEST);
}
