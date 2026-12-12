#include "menu.h"

#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspiofilemgr.h>
#include <psppower.h>
#include <psputils.h>

#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include "menu_runtime.h"
#include "sfx.h"
#include "bloody_palace.h"

#define SCR_W 480
#define SCR_H 272
/* The art fills +-256 x +-192 in the game's screen units, at 4:3. Here heights fit the screen and the
 * layout spreads to its width: an item's centre moves out, but the item keeps its true proportions. */
#define UNIT ((float)MENU_ART_H / 384.0f)
#define SPREAD (((float)SCR_W / UNIT / 2.0f) / 256.0f)
#define ART_LEFT 0
#define FADE_FRAMES 15
#define DIM 0xff707070
#define BRIGHT 0xffffffff
#define LOCKED 0x60ffffff
#define MENU_MISSIONS 20
static unsigned int mission_masks[2] = {1u, 1u};
void menu_set_mission_masks(unsigned int easy, unsigned int normal) {
    mission_masks[0] = easy | 1u;
    mission_masks[1] = normal | 1u;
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
enum { ROWS_SHOWN = 2 };
/* What the cursor visits on Mission Select: Easy, Normal and the Debug Room. The game's other rows are shown greyed out. */
enum { ROW_EASY, ROW_NORMAL, ROW_DEBUG, ROW_PALACE, ROW_SAVE, ROW_LOAD, SELECT_ROWS };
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
    texture_w = (float)a->width;
    texture_h = (float)a->height;
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuClutLoad(256 / 8, at(a->palette));
    sceGuTexMode(GU_PSM_T8, 0, 0, 0);
    sceGuTexImage(0, (int)a->width, (int)a->height, (int)a->width, at(a->pixels));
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

static void fade_overlay(float amount) {
    if (amount <= 0.0f) return;
    sceGuDisable(GU_TEXTURE_2D);
    sprite(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, SCR_W, SCR_H, (unsigned int)(amount * 255.0f) << 24);
    sceGuEnable(GU_TEXTURE_2D);
}

typedef enum { SCREEN_TITLE, SCREEN_MISSIONS, SCREEN_BRIEFING, SCREEN_DONE } Screen;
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
static int row_mission[2];

static void sync_mission_rows(const MenuChoice *choice) {
    int difficulty;
    for (difficulty = 0; difficulty < 2; ++difficulty)
        if (!mission_available(row_mission[difficulty], difficulty))
            row_mission[difficulty] = mission_available(choice->mission, difficulty) ? choice->mission : 1;
    difficulty = choice->difficulty & 1;
    row_mission[difficulty] = mission_available(choice->mission, difficulty) ? choice->mission : 1;
}

/* Easy and Normal only, for now. Row 0's arrows and digit sit one row-height above row 1's. */
static void draw_missions(const MenuChoice *c, int row) {
    /* The HD Collection's Mission Select, every row where the disc lays it out (bar, label): Easy and Normal
     * work; the others are greyed out until they're in. Gallery's row is the port's Debug Room. */
    /* The port's order: the difficulties, two empty rows, Bloody Palace and the Debug Room (in Total Ranking's
     * and Gallery's places), then Save and Load. Demo Digest and Total Ranking are left out for now. */
    static const signed char bars[] = {0, 1, 2, 8, 3, 4, 5, 6, 7, 7};
    static const signed char labels[] = {LABEL_EASY, LABEL_NORMAL, 2, 13, 3, 4, 5, 6, 7, 8};
    const float row_height = 26.7f, block_middle = -106.5f;   /* the containers' middle, in screen units */
    int i;
    draw_image(IMG_MISSION);
    /* One block, as on the HD Collection: where the containers' middle would spread to. */
    layout_spread = 1.0f;
    layout_dx = block_middle * (SPREAD - 1.0f);
    for (i = 0; i < (int)sizeof(bars); ++i) {
        int working = i < ROWS_SHOWN;
        unsigned int color = !working ? LOCKED : i == row ? BRIGHT : DIM;
        if (i == 6) {
            draw_quad(GROUP_MISSION_ROWS, bars[i], BRIGHT);
            draw_quad_left(GROUP_MISSION_LABELS, labels[i], row == ROW_PALACE ? BRIGHT : DIM);
            continue;
        }
        if (labels[i] == LABEL_GALLERY) {
            /* The Debug Room, in Gallery's place (its label is drawn from the font: tools/prepare_menu.py). */
            draw_quad(GROUP_MISSION_ROWS, bars[i], BRIGHT);
            draw_quad_left(GROUP_MISSION_LABELS, LABEL_GALLERY, row == ROW_DEBUG ? BRIGHT : DIM);
            continue;
        }
        if (i == 0 || bars[i] != bars[i - 1]) draw_quad(GROUP_MISSION_ROWS, bars[i], working ? BRIGHT : 0xa0ffffff);
        /* Everything but Save and Load lines up on the difficulties' left edge. */
        if (i < 7) draw_quad_left(GROUP_MISSION_LABELS, labels[i], color);
        else {
            /* Save and Load: the PSP's save utility (savegame.c, through main's hooks). */
            int r = i == 8 ? ROW_SAVE : ROW_LOAD;
            draw_quad(GROUP_MISSION_LABELS, labels[i], !(r == ROW_SAVE ? menu_save_hook : menu_load_hook) ? LOCKED : row == r ? BRIGHT : DIM);
        }
        if (!working) continue;
        if (i == row) {
            draw_quad_offset(GROUP_MISSION_ARROWS, i * 2, BRIGHT, 0.0f, 0.0f, 0);
            draw_quad_offset(GROUP_MISSION_ARROWS, i * 2 + 1, BRIGHT, 0.0f, 0.0f, 1);
        }
        draw_quad_offset(GROUP_MISSION_NUMBERS, (i < 2 ? row_mission[i] : c->mission) - 1, color, 0.0f, -row_height * (float)i, 0);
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

static void draw_briefing(const MenuChoice *c, int cursor) {
    draw_image(IMG_BANNER_1 + c->mission - 1);
    draw_briefing_piece(BRIEFING_BAR, BRIGHT);
    draw_quad(GROUP_BRIEFING_TEXT, 0, cursor == 0 ? BRIGHT : DIM);   /* from the font: tools/prepare_menu.py */
    draw_quad(GROUP_BRIEFING_TEXT, 1, !menu_shop ? LOCKED : cursor == 1 ? BRIGHT : DIM);
}

static void flow(MenuChoice *c, Screen screen, MenuPad pad, MenuAfterFrame after_frame) {
    static SceCtrlData data;
    unsigned int held = 0xffffffffu;   /* a button down when this starts isn't a press */
    int frame = 0, title_cursor = TITLE_NEW, row = c->difficulty & 1, fade = FADE_FRAMES, leaving = 0, briefing_cursor = 0;
    Screen next = screen;
    if (!mission_available(c->mission, row)) c->mission = 1;
    sync_mission_rows(c);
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
                        c->mission = row_mission[0] = row_mission[1] = 1;
                        if (menu_new_hook) menu_new_hook(c);
                        row = c->difficulty & 1;
                        next = SCREEN_MISSIONS;
                        leaving = 1;
                    } else if (!menu_load_hook || menu_load_hook(c)) {
                        sync_mission_rows(c);
                        row = c->difficulty & 1;
                        next = SCREEN_MISSIONS;
                        leaving = 1;
                    }
                    held = 0xffffffffu;
                }
                break;
            case SCREEN_MISSIONS:
                {
                    /* Down the screen: Easy, Normal, Bloody Palace, the Debug Room, Save, Load. */
                    static const int order[] = {ROW_EASY, ROW_NORMAL, ROW_PALACE, ROW_DEBUG, ROW_SAVE, ROW_LOAD};
                    int k = 0, n = menu_save_hook ? 6 : 4;
                    while (k < n && order[k] != row) ++k;
                    if (pressed & PSP_CTRL_UP) row = order[(k + n - 1) % n];
                    if (pressed & PSP_CTRL_DOWN) row = order[(k + 1) % n];
                }
                if ((pressed & PSP_CTRL_CROSS) && (row == ROW_SAVE || row == ROW_LOAD)) {
                    MenuSaveHook hook = row == ROW_SAVE ? menu_save_hook : menu_load_hook;
                    if (hook && hook(c) && row == ROW_LOAD) {
                        sync_mission_rows(c);
                        row = c->difficulty & 1;
                    }
                    held = 0xffffffffu;
                    break;
                }
                if ((pressed & PSP_CTRL_CROSS) && row == ROW_DEBUG) { c->mission = MENU_DEBUG_ROOM; next = SCREEN_DONE; leaving = 1; break; }
                if ((pressed & PSP_CTRL_CROSS) && row == ROW_PALACE) { c->mission = MENU_BLOODY_PALACE; c->difficulty = 1; next = SCREEN_DONE; leaving = 1; break; }
                if (row < 2 && (pressed & PSP_CTRL_LEFT)) row_mission[row] = next_mission(row_mission[row], -1, row);
                if (row < 2 && (pressed & PSP_CTRL_RIGHT)) row_mission[row] = next_mission(row_mission[row], 1, row);
                if (pressed & PSP_CTRL_SQUARE) c->turbo = !c->turbo;
                if (pressed & PSP_CTRL_CROSS) { c->difficulty = row; c->mission = row_mission[row]; next = SCREEN_BRIEFING; leaving = 1; }
                if (pressed & PSP_CTRL_CIRCLE) { next = SCREEN_TITLE; leaving = 1; }
                break;
            case SCREEN_BRIEFING:
                if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) briefing_cursor = !briefing_cursor;
                if ((pressed & PSP_CTRL_CROSS) && briefing_cursor == 1 && menu_shop) {
                    frame = shop_run(menu_shop, pad, after_frame, frame);
                    held = 0xffffffffu;
                    break;
                }
                if (pressed & PSP_CTRL_CROSS) { next = SCREEN_DONE; leaving = 1; }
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

void menu_mission_clear(MenuPad pad, MenuAfterFrame after_frame) {
    static SceCtrlData data;
    unsigned int held = 0xffffffffu;
    int frame = 0, fade = FADE_FRAMES, leaving = 0;
    for (;;) {
        unsigned int now, pressed;
        if (pad) now = pad(frame);
        else { sceCtrlReadBufferPositive(&data, 1); now = data.Buttons; }
        pressed = now & ~held;
        held = now;
        if (!leaving && fade == 0 && (pressed & PSP_CTRL_CROSS)) { leaving = 1; sfx_play(3, 0.0f, 1.0f); }
        if (leaving) { if (++fade >= FADE_FRAMES) break; }
        else if (fade > 0) --fade;
        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xff000000);
        sceGuClear(GU_COLOR_BUFFER_BIT);
        begin_2d();
        draw_image(IMG_CLEAR);
        draw_quad(GROUP_CLEAR_TEXT, 0, BRIGHT);
        draw_quad(GROUP_CLEAR_TEXT, 1, BRIGHT);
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
void menu_draw_yellow_orb(float cx, float cy, float h, unsigned int color) {
    const Quad *q;
    float w;
    if (!header) return;
    q = group_quad(GROUP_GAMEOVER_ORB, 0);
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
    static const int groups[3] = {GROUP_GAMEOVER_COUNT, GROUP_GAMEOVER_ORB, GROUP_GAMEOVER_WORDS};
    const Quad *q;
    float du = 0.0f, dv = 0.0f, spread = layout_spread;
    if (!header || part < 0 || part > 2) return;
    q = group_quad(groups[part], index);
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
enum { SHOP_INDEX, SHOP_ITEM, SHOP_STATIC };
enum { ROW_STYLE, ROW_EQUIP, ROW_ITEM, ROW_ACTION, ROW_GUNS, ROW_EXIT, INDEX_ROWS };
#define ITEM_ROWS 7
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
            case ROW_ACTION: shop_screen = SHOP_STATIC; shop_image = IMG_ACTION_SHOP; break;
            default: shop_screen = SHOP_STATIC; shop_image = IMG_GUN_SHOP; break;
            }
        }
        break;
    case SHOP_ITEM:
        if (shop_confirm) {
            if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) shop_yes = !shop_yes;
            if (pressed & PSP_CTRL_CIRCLE) shop_confirm = 0;
            if (pressed & PSP_CTRL_CROSS) {
                int item = shop_cursor, price = (int)shop_item_prices[item][shop->bought[item] < 7 ? shop->bought[item] : 7];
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
            int buys = shop_item_max_buys[shop_cursor];
            if (shop->owned[shop_cursor] >= shop_item_max_held[shop_cursor] || (buys > 0 && shop->bought[shop_cursor] >= buys)) shop_note = 20103;
            else { shop_confirm = 1; shop_yes = 1; shop_note = 0; }
        }
        break;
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
        if (index_cursor != ROW_ITEM && index_cursor != ROW_EXIT) text_lines(x, y + 26, "(not working yet)", 0xff8080ff);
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
        int price = (int)shop_item_prices[i][shop->bought[i] < 7 ? shop->bought[i] : 7];
        draw_quad(GROUP_ITEM_ROWS, i, color);
        draw_quad(GROUP_ITEM_ICONS, i, BRIGHT);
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
        snprintf(text, sizeof(text), "%02d/%02d", shop->owned[shop_cursor], shop_item_max_held[shop_cursor]);
        font_in_quads(GROUP_ITEM_COUNT, 0, 4, text, 0, BRIGHT);
    }
    {
        char orbs[32];
        snprintf(orbs, sizeof(orbs), "RED ORBS %d", shop->red_orbs);
        text_lines(SCR_W - 10 - (int)menu_font_width(18.0f, orbs), 8, orbs, 0xff4040ff);
    }
    {
        static const short names[ITEM_ROWS] = {20003, 20004, 20005, 20006, 20000, 20001, 20002};
        const char *text = shop_confirm ? shop_message(1, 20101) : shop_note ? shop_message(1, shop_note) : shop_message(1, 20100);
        int x = SCR_W / 2 + 40;
        text_lines(x, 60, shop_message(1, names[shop_cursor]), 0xff60e0ff);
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
            if (status_cursor == SROW_ITEM) {
                status_page = STATUS_ITEM; status_item_cursor = 0; status_note = 0; status_confirm = 0;
                status_fill_list();
            }
        }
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
        int working = i == SROW_ITEM || i == SROW_EQUIP || i == SROW_EXIT;
        draw_quad(GROUP_STATUS_LABELS, 1 + i, i == status_cursor ? BRIGHT : working ? DIM : LOCKED);
    }
    draw_quad(GROUP_STATUS_BOX, 0, 0xe0ffffff);
    {
        const Quad *b = group_quad(GROUP_STATUS_BOX, 0);
        float centre = (b->x0 + b->x1) * 0.5f * SPREAD, half = (b->x1 - b->x0) * 0.5f;
        int x = (int)(SCR_W / 2.0f + (centre - half) * UNIT) + 12, y = (int)(SCR_H / 2.0f - b->y1 * UNIT) + 10;
        text_lines(x, y, shop_message(STATUS_TEXT, 20000 + status_cursor), 0xffffffff);
        if (status_cursor == SROW_MAP || status_cursor == SROW_FILE) text_lines(x, y + 26, "(not working yet)", 0xff8080ff);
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
    else status_draw_index();
    end_2d();
    sceGuEnable(GU_DEPTH_TEST);
}
