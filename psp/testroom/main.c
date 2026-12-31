/* DMC3 PSP test room: hardware-rendered (sceGu) skinned Dante on a grey floor
 * with a white grid. Controls are listed in player.h; HOME quits.
 *
 * Dev flags (files next to the EBOOT):
 *   AUTOEXIT.TXT  scripted autotest: screenshots + TESTROOM_OK.TXT / _FAIL.TXT
 *   RECORD.TXT    scripted demo, every other frame saved as REC####.BMP;
 *                 if it contains "motions", a tour of every MOT instead
 *   BONES.TXT     draw the skeleton overlay
 */

#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspdebug.h>
#include <psputils.h>
#include <psppower.h>

#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "model_runtime.h"
#include "player.h"
#include "camera.h"
#include "skeleton.h"
#include "motion.h"
#include "coat.h"
#include "menu.h"
#include "options.h"
#include "movie.h"
#include "rooms_runtime.h"
#ifndef DP_COUNT_rooms
#define DP_COUNT_rooms (sizeof rooms / sizeof rooms[0])   /* compiled in: its own length */
#endif
#include "room_fx_runtime.h"
#include "set_models.h"
#include "style.h"
#include "combat.h"
#include "stage.h"
#include "swizzle.h"
#include "enemy.h"
#include "chess.h"
#include "vanguard.h"
/* The scene frame, for boss traces to line up with SHOT_n captures. */
int testroom_frame;
#include "cerberus_boss.h"
#include "vergil_boss.h"
#include "new_vergil.h"
#include "lazy.h"
/* The lazy packs' arena (lazy.c): the most any room needs at once. */
#define LAZY_ARENA_KB 3600u
#include "dpack.h"
#include "game_clock.h"
int game_clock_fixed;
unsigned int game_clock_us_now;
#include "geryon_boss.h"
#include "mission12.h"
#include "mission15.h"
#include "mission17.h"
#include "doppelganger_boss.h"
#include "arkham_boss.h"
#include "mission19.h"
#include "wagon.h"
#include "demo.h"
#include "unlocks.h"
#include "near_clip.h"
#include "music.h"
#include "sfx.h"
#include "mission7.h"
#include "leviathan_boss.h"
#include "mission8.h"
#include "mission10.h"
#include "mission13.h"
#include "nausika.h"
#include "bullets.h"
#include "fx.h"
#include "nfx.h"
#include "pfx.h"
#include "hud.h"
#include "credits_fight.h"
#include "heapstat.h"
#include "bloody_palace.h"
#include "orbs.h"
#include "rebellion_runtime.h"
#include "ebony_runtime.h"
#include "ivory_runtime.h"
#include "shotgun_runtime.h"
#include "artemis_runtime.h"
#include "spiral_runtime.h"
#include "kalina_runtime.h"
#include "cerberus_runtime.h"
#include "agni_runtime.h"
#include "nevan_runtime.h"
#include "beowulf_runtime.h"
#include "beowulf_groups.h"
#include "devil_runtime.h"
#include "mission6.h"
#include "needles.h"
#include "gimmick_models.h"
#include "messages.h"
#include "blocks.h"
#include "spheres.h"
#include "mission11.h"
#include "mission14.h"
#include "mission18.h"
#include "secret_missions.h"
#include "shadow.h"
#include "gameover.h"
#include "savegame.h"
#include "result.h"
#include "credit.h"   /* DO NOT REMOVE: the owner's credit on the Options screen */

PSP_MODULE_INFO("DMC3TestRoom", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-1024);

#define BUF_WIDTH 512
#define SCR_WIDTH 480
#define SCR_HEIGHT 272
#define FRAMEBUFFER_BYTES (BUF_WIDTH * SCR_HEIGHT * 4)

/* Verified in PPSSPP screenshots and by the skeleton (toes at z=+9.9): the
 * MOD front is +Z, so no extra rotation is needed. */
#define MODEL_YAW_OFFSET 0.0f
/* The frame being drawn (relative VRAM) and a cutscene's near plane, for post_fx.c's pass in the draw. */
static void *frame_draw_buffer;
static float demo_view_near = 25.0f;

/* HUD font: the PSPSDK debug font (8x8, MSB = leftmost pixel) baked into a
 * 128x128 RGBA texture, 16x16 glyphs. Drawn through the GU, not by CPU writes
 * into VRAM, so it works under PPSSPP's hardware renderer too. */
#define FONT_TEX_SIZE 128
extern u8 msx[];

#define ROOM_TILE 100.0f
#define ROOM_TILES 20
#define FLOOR_COLOR 0xff6e6e6eu
#define GRID_COLOR 0xffffffffu
#define CLEAR_COLOR 0xff2a2420u
#define BONE_COLOR 0xff00e0ffu  /* yellow (ABGR) */
#define COAT_BONE_COLOR 0xffff8040u  /* light blue */

typedef struct { float u, v; float nx, ny, nz; float x, y, z; } ModelVertex;
typedef struct { unsigned int color; float x, y, z; } ColorVertex;
typedef struct { float u, v; float x, y, z; } TextVertex;

#define MODEL_VTYPE (GU_TEXTURE_32BITF | GU_NORMAL_32BITF | GU_VERTEX_32BITF | GU_INDEX_16BIT | GU_TRANSFORM_3D)
#define COLOR_VTYPE (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D)

#define FLOOR_VERTEX_COUNT (ROOM_TILES * ROOM_TILES * 6)
#define GRID_VERTEX_COUNT ((ROOM_TILES + 1) * ROOM_TILES * 2 * 2)

static unsigned int __attribute__((aligned(16))) display_list[65536];
static ColorVertex __attribute__((aligned(16))) floor_vertices[FLOOR_VERTEX_COUNT];
static ColorVertex __attribute__((aligned(16))) grid_vertices[GRID_VERTEX_COUNT];
static ModelVertex *model_vertices;   /* skinned every frame */
static unsigned short *model_indices;
static int t8_load(void **out, const unsigned char *source, int width, int height);
static void t8_bind(int width, int height, const void *texture);
#define BODY_TEXTURES_MAX 8
static void *model_textures[BODY_TEXTURES_MAX];
/* The body in use: Dante's own (model_runtime.h) or a costume's pack (costume_apply: COSTUME_<pack>.BIN). */
static int body_vertex_count = DMC3_MODEL_VERTEX_COUNT, body_index_count = DMC3_MODEL_INDEX_COUNT;
static int body_object_count = DMC3_MODEL_OBJECT_COUNT, body_texture_count = DMC3_MODEL_TEXTURE_COUNT;
static const Dmc3Vec3 *body_positions, *body_normals, *body_rest;   /* body_defaults: the tables (DP_MODEL.BIN) */
static const Dmc3Uv *body_uvs;
static const unsigned char (*body_bones)[3], (*body_weights)[3];
static const unsigned short *body_indices;
static const Dmc3ModelObject *body_objects;
static const Dmc3Texture *body_textures;
static void body_defaults(void) {   /* Dante's own body (model_runtime.h's tables) */
    body_vertex_count = DMC3_MODEL_VERTEX_COUNT; body_index_count = DMC3_MODEL_INDEX_COUNT;
    body_object_count = DMC3_MODEL_OBJECT_COUNT; body_texture_count = DMC3_MODEL_TEXTURE_COUNT;
    body_positions = dmc3_model_positions; body_normals = dmc3_model_normals; body_rest = dmc3_bone_rest;
    body_uvs = dmc3_model_uvs; body_bones = dmc3_model_bones; body_weights = dmc3_model_weights;
    body_indices = dmc3_model_indices; body_objects = dmc3_model_objects; body_textures = dmc3_model_textures;
}
static unsigned int __attribute__((aligned(16))) font_texture[FONT_TEX_SIZE * FONT_TEX_SIZE];
static unsigned int *capture_buffer;

/* ---- On-device timing log (PERF.TXT) -------------------------------------
 * One line per second of normal play: frames shown, frames that missed a
 * vblank (gap > 20 ms), and average / worst microseconds for each part of
 * the frame. Written every 10 s of play, up to 60 s (each write may hitch once). */
#define PERF_SECONDS 60
typedef struct {
    unsigned int frames, missed, gap_max;
    unsigned int update_sum, update_max, skin_sum, skin_max;
    unsigned int draw_sum, draw_max, gpu_sum, gpu_max, chunks_sum, stage_sum;
} PerfSecond;
static PerfSecond perf_log[PERF_SECONDS];
static int perf_count;
static unsigned int perf_gpu_us;   /* sceGuSync wait in the last render_scene */
static unsigned int perf_draw_us;  /* display list build in the last render_scene */
static unsigned int perf_stage_us; /* of which stage_draw (culling and the stage's draws) */

/* Tests: the frame's update by section (0 mission_update, 1 combat, 2 player, 3 enemies, 4 nfx, 5 fx, 6 orbs, 7 music,
 * 8 a room script's spawn, 9 the credits street): total, worst and frames over 4 ms, in the FOCUS log's "upd" line.
 * In a focus run, mission_update's 12 ms every 30 frames is the test log (M6_LOG.TXT), not the game. */
static unsigned int prof_t, prof_acc[20], prof_max[20], prof_slow[20], prof_last_end, prof_gap;   /* 10+: the gaps between them, in order */
#define PROF_ADD(i, t0_) do { unsigned int d_ = sceKernelGetSystemTimeLow() - (t0_); prof_acc[i] += d_; if (d_ > prof_max[i]) prof_max[i] = d_; if (d_ > 4000u) ++prof_slow[i]; } while (0)
static void prof_slot(int i, unsigned int d_) { if (i > 19) i = 19; prof_acc[i] += d_; if (d_ > prof_max[i]) prof_max[i] = d_; if (d_ > 4000u) ++prof_slow[i]; }
#define PROF_MARK() do { prof_t = sceKernelGetSystemTimeLow(); prof_slot(10 + (int)prof_gap++, prof_t - prof_last_end); } while (0)
#define PROF_END(i) do { prof_last_end = sceKernelGetSystemTimeLow(); prof_slot(i, prof_last_end - prof_t); } while (0)
static void perf_add(unsigned int gap, unsigned int update, unsigned int skin) {
    PerfSecond *p;
    if (perf_count >= PERF_SECONDS) return;
    p = &perf_log[perf_count];
    ++p->frames;
    if (gap > 20000u) ++p->missed;
    if (gap > p->gap_max) p->gap_max = gap;
    p->update_sum += update; if (update > p->update_max) p->update_max = update;
    p->skin_sum += skin; if (skin > p->skin_max) p->skin_max = skin;
    p->draw_sum += perf_draw_us; if (perf_draw_us > p->draw_max) p->draw_max = perf_draw_us;
    p->gpu_sum += perf_gpu_us; if (perf_gpu_us > p->gpu_max) p->gpu_max = perf_gpu_us;
    if (stage_loaded()) p->chunks_sum += (unsigned int)stage_last_chunks_drawn();
    p->stage_sum += perf_stage_us;
}
static Pose pose;
static int blob_shadow;
static int cmp_style_at, cmp_style_rank;   /* tests: "stylerank F R" sets the style rank at frame F */   /* tests: "blobshadow 1" draws his round shadow, not the hulls (shadow.c) */
static AnimState anim;
/* Mission 19's partner, Vergil (EventTbl19 op 0x7e after demo 53: FUN_0025e540 makes a second player, CPlVergil;
 * docs/ARKHAM_SPEC.md 1). With no second pad he replays Dante's input a frame late (FUN_0021fe30 in mode 3:
 * FUN_00489590 / FUN_00489670, delay 0x594bd8[level], 1 frame at level 0), through his own moveset (vergil_player.c,
 * docs/VERGIL_PLAYER.md). Stand-in: no enemy aims at him (untouchable). */
static int partner_on;
static Player partner;
static AnimState partner_anim;
static Pose partner_pose;
static PlayerInput partner_input;   /* Dante's input a frame back */
static VergilPlayer partner_vp;     /* his own moveset (CPlVergil, vergil_player.c) */
/* Vergil mode (the session's character 3, 0x1d0d741): the player is Vergil, on CPlVergil's moveset (vergil_player.c),
 * his motions (anim_vergil) and his model (vergil_boss_draw_partner). */
static int vergil_mode;
static VergilPlayer main_vp;
static Combat combat;

/* Rebellion is drawn in Dante's right hand (data bone 9: the -X side, which
 * is anatomically his right because he faces +Z) for rb-* motions, and on
 * his back otherwise. */
#define WEAPON_HAND_BONE BONE_L_HAND
#define WEAPON_BACK_BONE BONE_CHEST

static volatile int running = 1;
static char game_dir[256] = "ms0:/PSP/GAME/DMC3TESTROOM/";

/* ---- HOME button exit --------------------------------------------------- */

/* HOME > Quit Game. Exit from here, as the SDK's samples do: the menus, movies, loads and the save dialog run their
 * own loops that never look at `running`, so a real PSP sat on "Please wait..." when HOME came during one of them
 * (PPSSPP closes the game regardless). */
static int exit_callback(int arg1, int arg2, void *common) {
    (void)arg1; (void)arg2; (void)common;
    running = 0;
    sceKernelExitGame();
    return 0;
}

static int callback_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    int cbid = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}

static void setup_callbacks(void) {
    int thid = sceKernelCreateThread("update_thread", callback_thread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0) sceKernelStartThread(thid, 0, 0);
}

/* ---- Files -------------------------------------------------------------- */

static void path_in_game_dir(char *out, size_t size, const char *name) {
    snprintf(out, size, "%s%s", game_dir, name);
}

static int game_file_exists(const char *name) {
    char path[320];
    SceUID fd;
    path_in_game_dir(path, sizeof(path), name);
    fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    sceIoClose(fd);
    return 1;
}

static void save_bmp(const char *name, const unsigned int *pixels) {
    char path[320];
    unsigned char header[54];
    static unsigned char image[SCR_WIDTH * 3 * SCR_HEIGHT];
    unsigned int data_size = SCR_WIDTH * 3 * SCR_HEIGHT;
    unsigned int file_size = 54 + data_size;
    int w = SCR_WIDTH, h = SCR_HEIGHT;
    FILE *file;
    int y;

    path_in_game_dir(path, sizeof(path), name);
    file = fopen(path, "wb");
    if (!file) return;
    memset(header, 0, sizeof(header));
    header[0] = 'B'; header[1] = 'M';
    memcpy(&header[2], &file_size, 4);
    header[10] = 54;
    header[14] = 40;
    memcpy(&header[18], &w, 4);
    memcpy(&header[22], &h, 4);
    header[26] = 1;
    header[28] = 24;
    memcpy(&header[34], &data_size, 4);
    fwrite(header, 1, sizeof(header), file);
    for (y = SCR_HEIGHT - 1; y >= 0; --y) {
        unsigned char *row = image + (SCR_HEIGHT - 1 - y) * SCR_WIDTH * 3;
        const unsigned int *source = pixels + y * BUF_WIDTH;
        int x;
        for (x = 0; x < SCR_WIDTH; ++x) {
            unsigned int pixel = source[x];
            row[x * 3 + 0] = (unsigned char)(pixel >> 16); /* B */
            row[x * 3 + 1] = (unsigned char)(pixel >> 8);  /* G */
            row[x * 3 + 2] = (unsigned char)pixel;         /* R */
        }
    }
    fwrite(image, 1, sizeof(image), file);
    fclose(file);
}

/* ---- Scene data --------------------------------------------------------- */

static int init_model(void) {
    int i;
    if (!body_positions) body_defaults();
    free(model_vertices);
    free(model_indices);
    model_vertices = memalign(16, sizeof(ModelVertex) * body_vertex_count);
    model_indices = memalign(16, sizeof(unsigned short) * body_index_count);
    if (!model_vertices || !model_indices) return 0;
    for (i = 0; i < body_vertex_count; ++i) {
        model_vertices[i].u = body_uvs[i].u;
        model_vertices[i].v = body_uvs[i].v;
    }
    memcpy(model_indices, body_indices, sizeof(unsigned short) * body_index_count);
    sceKernelDcacheWritebackRange(model_indices, sizeof(unsigned short) * body_index_count);
    for (i = 0; i < BODY_TEXTURES_MAX; ++i) { free(model_textures[i]); model_textures[i] = 0; }
    for (i = 0; i < body_texture_count; ++i) {
        const Dmc3Texture *t = &body_textures[i];
        if (!t8_load(&model_textures[i], t->rgba, t->width, t->height)) return 0;
    }
    return 1;
}

/* The player's costume (the game's FUN_00203640 / FUN_001af690, table 0x58e510): Dante's costume c loads pack c for
 * 0-5, 6 shares 2's and 7 shares 5's; Vergil's (character 3) 8 for 0, 9 for 1, 10 for 3 and 4. Pack 0 is the
 * EBOOT's model; the others are tools/prepare_costumes.py's COSTUME_<pack>.BIN (body, textures, coat, cloth). */
static int body_pack;
static void *costume_blob;
static Dmc3Texture costume_textures[BODY_TEXTURES_MAX];
int costume_pack(int character, int costume) {
    if (character == 3) return costume == 1 ? 9 : costume == 3 || costume == 4 ? 10 : 8;
    if (costume == 6) return 2;
    if (costume == 7) return 5;
    return costume >= 0 && costume <= 5 ? costume : 0;
}
static const unsigned char *cst_take(const unsigned char **at, size_t bytes) {
    const unsigned char *p = *at;
    *at += (bytes + 15) & ~(size_t)15;
    return p;
}
static void costume_use_pack(int pack) {
    static CoatData coat;
    char path[320], name[32];
    unsigned int n[10];
    float cloth[4];
    const unsigned char *at;
    void *blob = 0;
    int fd, size, i, ok = 0;
    if (pack == body_pack) return;
    if (pack != 0) {
        snprintf(name, sizeof(name), "COSTUME_%d.BIN", pack);
        path_in_game_dir(path, sizeof(path), name);
        fd = sceIoOpen(path, PSP_O_RDONLY, 0);
        if (fd >= 0) {
            size = (int)sceIoLseek(fd, 0, PSP_SEEK_END);
            sceIoLseek(fd, 0, PSP_SEEK_SET);
            blob = size > 64 ? memalign(16, (size_t)size) : 0;
            ok = blob && sceIoRead(fd, blob, size) == size && memcmp(blob, "CST1", 4) == 0;
            sceIoClose(fd);
        }
        if (ok) {
            at = (const unsigned char *)blob + 4;
            memcpy(n, at, sizeof(n));
            memcpy(cloth, at + sizeof(n), sizeof(cloth));
            at = (const unsigned char *)blob + 64;
            ok = n[3] <= BODY_TEXTURES_MAX;
        }
        if (!ok) { free(blob); return; }   /* no file: the costume's body stays Dante's own */
        body_vertex_count = (int)n[0]; body_index_count = (int)n[1]; body_object_count = (int)n[2]; body_texture_count = (int)n[3];
        body_rest = (const Dmc3Vec3 *)cst_take(&at, 12 * DMC3_BONE_COUNT);
        body_positions = (const Dmc3Vec3 *)cst_take(&at, 12 * n[0]);
        body_normals = (const Dmc3Vec3 *)cst_take(&at, 12 * n[0]);
        body_uvs = (const Dmc3Uv *)cst_take(&at, 8 * n[0]);
        body_bones = (const unsigned char (*)[3])cst_take(&at, 3 * n[0]);
        body_weights = (const unsigned char (*)[3])cst_take(&at, 3 * n[0]);
        body_indices = (const unsigned short *)cst_take(&at, 2 * n[1]);
        body_objects = (const Dmc3ModelObject *)cst_take(&at, 16 * n[2]);
        for (i = 0; i < (int)n[3]; ++i) {
            unsigned short wh[2];
            memcpy(wh, at, 4);
            costume_textures[i].width = wh[0];
            costume_textures[i].height = wh[1];
            costume_textures[i].rgba = at + 4;
            cst_take(&at, 4 + 1024 + (size_t)wh[0] * wh[1]);
        }
        body_textures = costume_textures;
        coat.vertex_count = (int)n[4]; coat.index_count = (int)n[5]; coat.object_count = (int)n[6];
        coat.bone_count = (int)n[7]; coat.strand_count = (int)n[8]; coat.width = (int)n[9];
        coat.gravity = cloth[0]; coat.spring = cloth[1]; coat.max_speed = cloth[2]; coat.stiffness = cloth[3];
        coat.parent = (const signed char *)cst_take(&at, n[7]);
        coat.rest = (const float (*)[3])cst_take(&at, 12 * n[7]);
        coat.strands = (const signed char *)cst_take(&at, n[8] * n[9]);
        coat.positions = (const float (*)[3])cst_take(&at, 12 * n[4]);
        coat.normals = (const float (*)[3])cst_take(&at, 12 * n[4]);
        coat.uvs = (const float (*)[2])cst_take(&at, 8 * n[4]);
        coat.bones = (const unsigned char (*)[3])cst_take(&at, 3 * n[4]);
        coat.weights = (const unsigned char (*)[3])cst_take(&at, 3 * n[4]);
        coat.indices = (const unsigned short *)cst_take(&at, 2 * n[5]);
        coat.objects = (const unsigned int (*)[4])cst_take(&at, 16 * n[6]);
    } else body_defaults();
    sceGuSync(0, 0);   /* nothing still drawing from the old arrays */
    init_model();
    coat_use(pack ? &coat : 0);
    free(costume_blob);
    costume_blob = blob;
    body_pack = pack;
}

/* Linear blend skinning: v' = sum_k w_k * (R_k (v - rest_k) + P_k). The rest
 * pose has identity rotations, so the inverse bind matrix is a translation. */
/* Character textures are 8-bit: 1024 bytes of palette, then the pixels, swizzled once loaded. */
#define T8_PALETTE_BYTES 1024
static int t8_load(void **out, const unsigned char *source, int width, int height) {
    size_t bytes = T8_PALETTE_BYTES + (size_t)width * height;
    *out = memalign(16, bytes);
    if (!*out) return 0;
    memcpy(*out, source, bytes);
    if (!swizzle_texture8((unsigned char *)*out + T8_PALETTE_BYTES, width, height)) return 0;
    sceKernelDcacheWritebackRange(*out, bytes);
    return 1;
}
static void t8_bind(int width, int height, const void *texture) {
    sceGuClutLoad(256 / 8, texture);
    sceGuTexImage(0, width, height, width, (const unsigned char *)texture + T8_PALETTE_BYTES);
}

static void skin_mesh(const Pose *p, const Dmc3Vec3 *positions, const Dmc3Vec3 *normals, const Dmc3Vec3 *rest,
                      const unsigned char (*bones)[3], const unsigned char (*weights)[3], int count, ModelVertex *out) {
    int i, k;
    for (i = 0; i < count; ++i) {
        const Dmc3Vec3 *src = &positions[i];
        const Dmc3Vec3 *nrm = &normals[i];
        float px = 0.0f, py = 0.0f, pz = 0.0f, nx = 0.0f, ny = 0.0f, nz = 0.0f;
        ModelVertex *dst = &out[i];
        for (k = 0; k < 3; ++k) {
            int weight = weights[i][k];
            int bone;
            float w, dx, dy, dz;
            const float (*r)[3];
            if (!weight) continue;
            bone = bones[i][k];
            w = (float)weight * (1.0f / 31.0f);
            r = p->world_rot[bone].m;
            dx = src->x - rest[bone].x;
            dy = src->y - rest[bone].y;
            dz = src->z - rest[bone].z;
            px += w * (r[0][0] * dx + r[0][1] * dy + r[0][2] * dz + p->world_pos[bone][0]);
            py += w * (r[1][0] * dx + r[1][1] * dy + r[1][2] * dz + p->world_pos[bone][1]);
            pz += w * (r[2][0] * dx + r[2][1] * dy + r[2][2] * dz + p->world_pos[bone][2]);
            nx += w * (r[0][0] * nrm->x + r[0][1] * nrm->y + r[0][2] * nrm->z);
            ny += w * (r[1][0] * nrm->x + r[1][1] * nrm->y + r[1][2] * nrm->z);
            nz += w * (r[2][0] * nrm->x + r[2][1] * nrm->y + r[2][2] * nrm->z);
        }
        dst->x = px; dst->y = py; dst->z = pz;
        dst->nx = nx; dst->ny = ny; dst->nz = nz;
    }
    sceKernelDcacheWritebackRange(out, sizeof(ModelVertex) * count);
}

static void skin_model(const Pose *p) {
    skin_mesh(p, body_positions, body_normals, body_rest, body_bones, body_weights, body_vertex_count, model_vertices);
}

/* Devil Trigger bodies, set up the first time each is used. */
typedef struct { ModelVertex *vertices; unsigned short *indices; void *textures[8]; } DevilRuntime;
static DevilRuntime devil_runtime[DMC3_DEVIL_COUNT];

static const DevilRuntime *devil_ready(int weapon) {
    const DevilModel *m = &dmc3_devils[weapon];
    DevilRuntime *r = &devil_runtime[weapon];
    int i;
    if (r->vertices) return r;
    r->vertices = memalign(16, sizeof(ModelVertex) * m->vertex_count);
    r->indices = memalign(16, sizeof(unsigned short) * m->index_count);
    if (!r->vertices || !r->indices) return NULL;
    for (i = 0; i < m->vertex_count; ++i) { r->vertices[i].u = m->uvs[i].u; r->vertices[i].v = m->uvs[i].v; }
    memcpy(r->indices, m->indices, sizeof(unsigned short) * m->index_count);
    for (i = 0; i < m->texture_count && i < 8; ++i) {
        if (!t8_load(&r->textures[i], m->textures[i].rgba, m->textures[i].width, m->textures[i].height)) return NULL;
    }
    return r;
}

/* Skins the rest pose and returns the largest deviation from the source
 * vertices in micro-units; proves the skeleton and weights are consistent. */
static unsigned int rest_pose_error_um(void) {
    float worst = 0.0f;
    int i;
    pose_identity(&pose);
    pose_evaluate(&pose);
    skin_model(&pose);
    for (i = 0; i < body_vertex_count; ++i) {
        float dx = model_vertices[i].x - body_positions[i].x;
        float dy = model_vertices[i].y - body_positions[i].y;
        float dz = model_vertices[i].z - body_positions[i].z;
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d > worst) worst = d;
    }
    return (unsigned int)(worst * 1000000.0f);
}

/* The guns: each drawn in a hand while it's in use. */
typedef struct {
    const Dmc3Vec3 *positions, *normals;
    const Dmc3Uv *uvs;
    const unsigned short *source_indices;
    const unsigned char *rgba;
    int vertex_count, index_count, width, height;
    ModelVertex *vertices;
    unsigned short *indices;
    void *texture;
    const char *motion_prefix;    /* its motions, or NULL */
    const WeaponGroup *groups;
    int group_count, bone_count;
    const short *parents;
    const float (*rest)[3];
    /* What's playing: chosen by the placement record's mode. */
    const WeaponPlace *place;
    int motion;
    float frame;
} GunModel;

#define GUN_MODEL(n, N, prefix) (GunModel){dmc3_##n##_positions, dmc3_##n##_normals, dmc3_##n##_uvs, dmc3_##n##_indices, dmc3_##n##_texture, \
                          DMC3_##N##_VERTEX_COUNT, DMC3_##N##_INDEX_COUNT, DMC3_##N##_TEXTURE_WIDTH, DMC3_##N##_TEXTURE_HEIGHT, 0, 0, 0, \
                          prefix, dmc3_##n##_groups, DMC3_##N##_GROUP_COUNT, DMC3_##N##_BONE_COUNT, dmc3_##n##_parents, dmc3_##n##_rest, 0, -1, 0.0f}
enum { GUN_REBELLION, GUN_CERBERUS, GUN_AGNI, GUN_NEVAN, GUN_BEOWULF,
       GUN_EBONY, GUN_SHOTGUN, GUN_ARTEMIS, GUN_SPIRAL, GUN_KALINA, GUN_IVORY, GUN_MODEL_COUNT };
static GunModel gun_models[GUN_MODEL_COUNT];   /* init_guns: from the weapons' tables (their packs) */

static int init_guns(void) {
    int g, i;
    gun_models[GUN_REBELLION] = GUN_MODEL(rebellion, REBELLION, "w0-"); gun_models[GUN_CERBERUS] = GUN_MODEL(cerberus, CERBERUS, "w1-");
    gun_models[GUN_AGNI] = GUN_MODEL(agni, AGNI, "w2-"); gun_models[GUN_NEVAN] = GUN_MODEL(nevan, NEVAN, "w3-");
    gun_models[GUN_BEOWULF] = GUN_MODEL(beowulf, BEOWULF, NULL); gun_models[GUN_EBONY] = GUN_MODEL(ebony, EBONY, NULL);
    gun_models[GUN_SHOTGUN] = GUN_MODEL(shotgun, SHOTGUN, "w6-"); gun_models[GUN_ARTEMIS] = GUN_MODEL(artemis, ARTEMIS, "w7-");
    gun_models[GUN_SPIRAL] = GUN_MODEL(spiral, SPIRAL, NULL); gun_models[GUN_KALINA] = GUN_MODEL(kalina, KALINA, NULL);
    gun_models[GUN_IVORY] = GUN_MODEL(ivory, IVORY, NULL);
    for (g = 0; g < GUN_MODEL_COUNT; ++g) {
        GunModel *m = &gun_models[g];
        m->vertices = memalign(16, sizeof(ModelVertex) * m->vertex_count);
        m->indices = memalign(16, sizeof(unsigned short) * m->index_count);
        if (!m->vertices || !m->indices) return 0;
        for (i = 0; i < m->vertex_count; ++i) {
            ModelVertex *v = &m->vertices[i];
            v->u = m->uvs[i].u; v->v = m->uvs[i].v;
            v->nx = m->normals[i].x; v->ny = m->normals[i].y; v->nz = m->normals[i].z;
            v->x = m->positions[i].x; v->y = m->positions[i].y; v->z = m->positions[i].z;
        }
        memcpy(m->indices, m->source_indices, sizeof(unsigned short) * m->index_count);
        if (!t8_load(&m->texture, m->rgba, m->width, m->height)) return 0;
    }
    return 1;
}

/* GU matrix from a rotation and translation (v' = R v + t). pspgum is
 * column-major: x/y/z hold the images of the basis axes (R's columns), as in
 * sceGumRotateY, and w holds the translation. */
static void to_gu_matrix(ScePspFMatrix4 *out, const float r[3][3], const float t[3]) {
    out->x.x = r[0][0]; out->x.y = r[1][0]; out->x.z = r[2][0]; out->x.w = 0.0f;
    out->y.x = r[0][1]; out->y.y = r[1][1]; out->y.z = r[2][1]; out->y.w = 0.0f;
    out->z.x = r[0][2]; out->z.y = r[1][2]; out->z.z = r[2][2]; out->z.w = 0.0f;
    out->w.x = t[0]; out->w.y = t[1]; out->w.z = t[2]; out->w.w = 1.0f;
}

static void init_room(void) {
    int i, j, n = 0;
    float start = -ROOM_HALF_SIZE;
    for (i = 0; i < ROOM_TILES; ++i) {
        for (j = 0; j < ROOM_TILES; ++j) {
            float x0 = start + i * ROOM_TILE, x1 = x0 + ROOM_TILE;
            float z0 = start + j * ROOM_TILE, z1 = z0 + ROOM_TILE;
            ColorVertex quad[6] = {
                {FLOOR_COLOR, x0, 0.0f, z0}, {FLOOR_COLOR, x1, 0.0f, z0}, {FLOOR_COLOR, x1, 0.0f, z1},
                {FLOOR_COLOR, x0, 0.0f, z0}, {FLOOR_COLOR, x1, 0.0f, z1}, {FLOOR_COLOR, x0, 0.0f, z1},
            };
            memcpy(&floor_vertices[n], quad, sizeof(quad));
            n += 6;
        }
    }
    /* Grid lines are split per tile so no single primitive spans the room;
     * the GE drops primitives that leave its guard band. */
    n = 0;
    for (i = 0; i <= ROOM_TILES; ++i) {
        float c = start + i * ROOM_TILE;
        for (j = 0; j < ROOM_TILES; ++j) {
            float a = start + j * ROOM_TILE, b = a + ROOM_TILE;
            grid_vertices[n++] = (ColorVertex){GRID_COLOR, c, 0.0f, a};
            grid_vertices[n++] = (ColorVertex){GRID_COLOR, c, 0.0f, b};
            grid_vertices[n++] = (ColorVertex){GRID_COLOR, a, 0.0f, c};
            grid_vertices[n++] = (ColorVertex){GRID_COLOR, b, 0.0f, c};
        }
    }
}

static void init_font(void) {
    int c, row, col;
    memset(font_texture, 0, sizeof(font_texture));
    for (c = 0; c < 256; ++c) {
        int ox = (c % 16) * 8, oy = (c / 16) * 8;
        for (row = 0; row < 8; ++row) {
            u8 bits = msx[c * 8 + row];
            for (col = 0; col < 8; ++col) {
                if (bits & (0x80 >> col)) {
                    font_texture[(oy + row) * FONT_TEX_SIZE + ox + col] = 0xffffffffu;
                }
            }
        }
    }
}

/* ---- Rendering ---------------------------------------------------------- */

static void init_gu(void) {
    sceGuInit();
    sceGuStart(GU_DIRECT, display_list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, (void *)FRAMEBUFFER_BYTES, BUF_WIDTH);
    sceGuDepthBuffer((void *)(FRAMEBUFFER_BYTES * 2), BUF_WIDTH);
    sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuShadeModel(GU_SMOOTH);
    sceGuDisable(GU_CULL_FACE); /* MOD winding is not confirmed yet */
    sceGuEnable(GU_CLIP_PLANES);
    sceGuAlphaFunc(GU_GREATER, 0x7f, 0xff);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
    {
        /* Key light plus a weaker opposite fill: some MOD normals face inward
         * (the software renderer lit with |n.z|), so one-sided lighting alone
         * leaves those faces black. */
        ScePspFVector3 key_dir = {0.45f, 0.8f, 0.4f};
        ScePspFVector3 fill_dir = {-0.45f, -0.3f, -0.4f};
        sceGuLight(0, GU_DIRECTIONAL, GU_DIFFUSE, &key_dir);
        sceGuLightColor(0, GU_DIFFUSE, 0xffa0a0a0);
        sceGuLight(1, GU_DIRECTIONAL, GU_DIFFUSE, &fill_dir);
        sceGuLightColor(1, GU_DIFFUSE, 0xff505050);
        sceGuAmbient(0xff909090);
        sceGuModelColor(0, 0xffffffff, 0xffffffff, 0);
        sceGuEnable(GU_LIGHT0);
        sceGuEnable(GU_LIGHT1);
    }
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
}

/* Call inside a display list with the font texture bound. */
static void draw_text(int x, int y, const char *text) {
    int count = (int)strlen(text);
    TextVertex *v;
    int i;
    if (count <= 0) return;
    /* Its own texture mode: the menus' font (menu.c, drawn first for the Red Orb count) leaves 8-bit swizzled set,
     * which read this 32-bit font as nothing (the Options screen's and the weapon wheel's text didn't show). */
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    v = sceGuGetMemory(sizeof(TextVertex) * 2 * count);
    for (i = 0; i < count; ++i) {
        unsigned char c = (unsigned char)text[i];
        float u = (float)((c % 16) * 8), t = (float)((c / 16) * 8);
        float px = (float)(x + i * 8);
        v[i * 2 + 0] = (TextVertex){u, t, px, (float)y, 0.0f};
        v[i * 2 + 1] = (TextVertex){u + 8.0f, t + 8.0f, px + 8.0f, (float)y + 8.0f, 0.0f};
    }
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, count * 2, 0, v);
}

/* The menus' text (menu.h's MenuText): this font, in 2D, then what the menus expect back. */
static void menu_text_hook(int x, int y, const char *text, unsigned int color) {
    sceGuDisable(GU_DEPTH_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexImage(0, FONT_TEX_SIZE, FONT_TEX_SIZE, FONT_TEX_SIZE, font_texture);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    sceGuColor(0xc0000000u);
    draw_text(x + 1, y + 1, text);
    sceGuColor(color);
    draw_text(x, y, text);
    sceGuColor(0xffffffffu);
}

/* START: the debug menu. The game stops while it's open. Turbo is the real game's mode:
 * everything runs 1.2x as fast. It's the default in play; test scenes run at normal speed. */
#define TURBO_SPEED 1.2f
enum { DEBUG_SPEED, DEBUG_DUMMIES, DEBUG_KIND, DEBUG_ACTION, DEBUG_ANIM, DEBUG_ORBS, DEBUG_QUIT, DEBUG_VIEWER, DEBUG_LOOK, DEBUG_FPS,
       DEBUG_CHEATS, DEBUG_RESUME, DEBUG_ITEMS };
typedef enum { PAGE_DEBUG, PAGE_OPTIONS, PAGE_GAME, PAGE_CONTROL, PAGE_CHEATS, PAGE_VALUE } OptionsPage;
enum { OPT_GAME, OPT_LANGUAGE, OPT_SUBTITLES, OPT_VOLUME, OPT_CONTROL, OPT_DEFAULT, OPT_DEBUG, OPT_EXIT, OPT_ROWS };
enum { GAME_TURBO, GAME_RETICLE, GAME_EXIT, GAME_ROWS };
enum { CONTROL_DEFAULT = OPTIONS_BINDINGS, CONTROL_EXIT, CONTROL_ROWS };
enum { CHEAT_HEALTH, CHEAT_FUNDS, CHEAT_ORBS, CHEAT_XP, CHEAT_STYLE, CHEAT_GUN, CHEAT_EXIT, CHEAT_ROWS };
static const char *const option_labels[] = {"GAME OPTIONS", "LANGUAGE", "SUBTITLES", "VOLUME", "CONTROL", "DEFAULT", "DEBUG", "EXIT"};
static const char *const game_labels[] = {"TURBO", "LOCK-ON DISPLAY", "EXIT"};
static const char *const cheat_labels[] = {
    "Infinite Health", "Infinite Orbs", "Edit Orbs", "Add Style XP", "Edit Style Level", "Edit Gun Level", "Exit",
};
#define ORB_EDIT_MAX 999999999
static OptionsPage options_page;
static int options_row, options_from_pause, debug_from_options, options_changed;
static int cheat_style, cheat_gun, cheat_row, edit_value, edit_digit;
static char options_path[320];
static int dummy_anim_auto = 1;
static void mission_gimmicks_draw(void);
static ShopState shop_state;   /* the Red Orbs and what's been bought, for this session */
static int keep_session;   /* tests ("keepsession 1"): New Game keeps the script's orbs, to save them */
static int mission_mode;
static Style style_earning_xp;
/* Each kind's max health, from the class parameter blocks (docs/ENEMY_SPECS.md, docs/SHOP.md): what its red
 * orbs are worked out from. Lust, Wrath and Greed are inferred. */
static int kind_max_health(int kind) {
    switch (kind) {
    case ENEMY_PRIDE: return 250;
    case ENEMY_GLUTTONY: return 700;
    case ENEMY_LUST: return 750;
    case ENEMY_SLOTH: return 1200;
    case ENEMY_WRATH: return 500;
    case ENEMY_GREED: return 1000;
    case ENEMY_ENIGMA: return 600;
    case ENEMY_GOYLE: return 300;
    case ENEMY_JESTER: return 1500;
    case ENEMY_AGNI: case ENEMY_RUDRA: return 2000;
    case ENEMY_GIGAPEDE: return 2800;
    case ENEMY_CERBERUS: return 7200;
    case ENEMY_GERYON: return 9000;
    case ENEMY_DOPPELGANGER: return 10000;
    case ENEMY_ARKHAM: return 18000;
    case ENEMY_ENVY: return 400;
    case ENEMY_ABYSS: return 1500;
    case ENEMY_LEVIATHAN: return 6500;
    case ENEMY_VANGUARD: return (int)vanguard_max_health();
    default: return 250;
    }
}
static int mission_difficulty(void);
static void enemy_died(int kind, float x, float y, float z) {
    /* Style EXP rewards for the enemy classes that report a defeat here. */
    static const unsigned short experience[] = {
        [ENEMY_PRIDE] = 70, [ENEMY_GLUTTONY] = 112, [ENEMY_LUST] = 140, [ENEMY_SLOTH] = 168,
        [ENEMY_WRATH] = 70, [ENEMY_GREED] = 210, [ENEMY_ENIGMA] = 98, [ENEMY_GOYLE] = 140,
        [ENEMY_JESTER] = 5000, [ENEMY_VANGUARD] = 1260, [ENEMY_AGNI] = 3500, [ENEMY_RUDRA] = 3500,
        [ENEMY_ENVY] = 70, [ENEMY_ARACHNE] = 420, [ENEMY_NEVAN] = 7000, [ENEMY_PAWN] = 112,
        [ENEMY_DULLAHAN] = 140, [ENEMY_BEOWULF] = 7000, [ENEMY_FALLEN] = 840, [ENEMY_LADY] = 7000,
        [ENEMY_BISHOP] = 168, [ENEMY_ABYSS] = 280, [ENEMY_SOUL] = 140, [ENEMY_KNIGHT] = 210,
        [ENEMY_QUEEN] = 2100, [ENEMY_KING] = 2800, [ENEMY_ROOK] = 280, [ENEMY_CERBERUS] = 7000,
        [ENEMY_GIGAPEDE] = 7000, [ENEMY_GERYON] = 7000, [ENEMY_DOPPELGANGER] = 7000,
    };
    /* FUN_00366f10: from the body's root + 70, with the floor at the root - 100: 170 cm over his feet. */
    if (mission_mode && (unsigned int)kind < sizeof(experience) / sizeof(experience[0]))
        player_add_style_xp(style_earning_xp, experience[kind]);
    orbs_burst(x, y + 170.0f, z, orbs_for_enemy(kind_max_health(kind), mission_difficulty()));
    credits_fight_kill(kind);   /* M20's ending street counts them (credits_fight.c) */
}
static int debug_open, debug_cursor, game_turbo = 1;
static int pause_active;
/* Holy Water's clock (Dante +0x28b4 / +0x28cc, FUN_0021f080: 40 frames): at 0 its blow and V0x36e (FUN_002e0930). */
static float holy_water_clock;
static int holy_water_fx;
static int holy_water_kills = -1;           /* tests: what the last one killed, and the boss bar either side of it */
static float holy_water_bar[2];
static int dummy_count = 1, dummy_attacks, dummy_kind;
static const char *const kind_names[] = {"PRIDE", "GLUTTONY", "LUST", "SLOTH", "WRATH", "GREED", "ENIGMA", "BLOOD-GOYLE", "JESTER", "AGNI", "RUDRA", "ENVY", "ARACHNE", "NEVAN", "PAWN", "DULLAHAN", "BEOWULF", "FALLEN", "LADY", "BISHOP", "ABYSS", "SOUL", "KNIGHT", "QUEEN", "KING", "ROOK"};
static unsigned int debug_pressed;   /* buttons pressed this frame */
static int debug_quit;               /* the debug menu's Quit to menu was chosen */
static unsigned int debug_held;      /* buttons down this frame */
static int fps_counter_on = 1;       /* the FPS line (and its frame time): the debug menu's FPS Counter */
#define DEBUG_COMBO (PSP_CTRL_START | PSP_CTRL_SELECT)

static void open_options_page(OptionsPage page, int row) {
    debug_open = 1;
    options_page = page;
    options_row = row;
}

static void close_options(int return_to_pause) {
    if (return_to_pause && options_from_pause) pause_active = 1;
    debug_open = 0;
    options_from_pause = debug_from_options = 0;
    if (options_changed && options_save(options_path, game_turbo)) options_changed = 0;
}

static int value_minimum(void) { return cheat_row == CHEAT_STYLE || cheat_row == CHEAT_GUN ? 1 : 0; }
static int value_maximum(void) {
    if (cheat_row == CHEAT_ORBS) return ORB_EDIT_MAX;
    if (cheat_row == CHEAT_XP) return STYLE_XP_MAX;
    return 3;
}

static void edit_cheat_value(unsigned int pressed) {
    static const int powers[] = {1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000};
    int minimum = value_minimum(), maximum = value_maximum();
    if ((pressed & PSP_CTRL_LEFT) && edit_digit < 8 && powers[edit_digit + 1] <= maximum) ++edit_digit;
    if ((pressed & PSP_CTRL_RIGHT) && edit_digit > 0) --edit_digit;
    if (pressed & PSP_CTRL_UP) edit_value += powers[edit_digit];
    if (pressed & PSP_CTRL_DOWN) edit_value -= powers[edit_digit];
    if (edit_value < minimum) edit_value = minimum;
    if (edit_value > maximum) edit_value = maximum;
    if (pressed & PSP_CTRL_CROSS) {
        switch (cheat_row) {
        case CHEAT_ORBS: shop_state.red_orbs = edit_value; break;
        case CHEAT_XP: player_add_style_xp((Style)cheat_style, (unsigned int)edit_value); break;
        case CHEAT_STYLE:
            player_set_style_level((Style)cheat_style, edit_value);
            if (cheat_style == STYLE_ROYALGUARD && combat.rg_gauge > 3000.0f * edit_value)
                combat.rg_gauge = 3000.0f * edit_value;
            break;
        case CHEAT_GUN: bullets_set_level(cheat_gun, edit_value); break;
        }
        open_options_page(PAGE_CHEATS, cheat_row);
    }
}

static void update_options_page(unsigned int pressed) {
    int back = (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_START)) != 0;
    int select = (pressed & PSP_CTRL_CROSS) != 0;
    int direction = (pressed & PSP_CTRL_RIGHT ? 1 : 0) - (pressed & PSP_CTRL_LEFT ? 1 : 0);
    int rows = 0;
    switch (options_page) {
    case PAGE_OPTIONS: rows = OPT_ROWS; break;
    case PAGE_GAME: rows = GAME_ROWS; break;
    case PAGE_CONTROL: rows = CONTROL_ROWS; break;
    case PAGE_CHEATS: rows = CHEAT_ROWS; break;
    case PAGE_VALUE:
        if (back) open_options_page(PAGE_CHEATS, cheat_row);
        else edit_cheat_value(pressed);
        return;
    default: return;
    }
    if (!back) {
        if (pressed & PSP_CTRL_UP) options_row = (options_row + rows - 1) % rows;
        if (pressed & PSP_CTRL_DOWN) options_row = (options_row + 1) % rows;
    }
    switch (options_page) {
    case PAGE_OPTIONS:
        if (back || (select && options_row == OPT_EXIT)) { close_options(1); break; }
        switch (options_row) {
        case OPT_GAME: if (select) open_options_page(PAGE_GAME, 0); break;
        case OPT_SUBTITLES:
            if (select || direction) { options_subtitles = !options_subtitles; options_changed = 1; }
            break;
        case OPT_VOLUME:
            if (direction && options_volume + direction >= 0 && options_volume + direction <= OPTIONS_VOLUME_MAX) {
                options_volume += direction;
                options_changed = 1;
            }
            break;
        case OPT_CONTROL: if (select) open_options_page(PAGE_CONTROL, 0); break;
        case OPT_DEFAULT:
            if (select) { options_reset(); game_turbo = 1; options_changed = 1; }
            break;
        case OPT_DEBUG:
            if (select) { debug_from_options = 1; debug_cursor = 0; open_options_page(PAGE_DEBUG, 0); }
            break;
        }
        break;
    case PAGE_GAME:
        if (back || (select && options_row == GAME_EXIT)) open_options_page(PAGE_OPTIONS, OPT_GAME);
        else if (select || direction) {
            if (options_row == GAME_TURBO) { game_turbo = !game_turbo; options_changed = 1; }
            if (options_row == GAME_RETICLE) { options_lock_on_display = !options_lock_on_display; options_changed = 1; }
        }
        break;
    case PAGE_CONTROL:
        if (back || (select && options_row == CONTROL_EXIT)) open_options_page(PAGE_OPTIONS, OPT_CONTROL);
        else if (options_row < OPTIONS_BINDINGS && direction) {
            options_cycle_button(options_row, direction);
            options_changed = 1;
        } else if (select && options_row == CONTROL_DEFAULT) {
            options_reset_buttons();
            options_changed = 1;
        }
        break;
    case PAGE_CHEATS:
        if (back || (select && options_row == CHEAT_EXIT)) { open_options_page(PAGE_DEBUG, 0); break; }
        if (options_row == CHEAT_XP || options_row == CHEAT_STYLE)
            cheat_style = (cheat_style + direction + STYLE_PROGRESS_COUNT) % STYLE_PROGRESS_COUNT;
        if (options_row == CHEAT_GUN) cheat_gun = (cheat_gun + direction + BULLET_KIND_COUNT) % BULLET_KIND_COUNT;
        if (!select) break;
        if (options_row == CHEAT_HEALTH) player_infinite_health = !player_infinite_health;
        if (options_row == CHEAT_FUNDS) shop_state.infinite_orbs = !shop_state.infinite_orbs;
        if (options_row >= CHEAT_ORBS && options_row <= CHEAT_GUN) {
            cheat_row = options_row;
            edit_digit = 0;
            switch (cheat_row) {
            case CHEAT_ORBS: edit_value = shop_state.red_orbs; break;
            case CHEAT_XP: edit_value = 0; break;
            case CHEAT_STYLE: edit_value = player_style_level((Style)cheat_style); break;
            case CHEAT_GUN: edit_value = bullets_level(cheat_gun); break;
            }
            if (edit_value < 0) edit_value = 0;
            if (edit_value > value_maximum()) edit_value = value_maximum();
            open_options_page(PAGE_VALUE, 0);
        }
        break;
    default: break;
    }
}

/* Returns 1 when the animation viewer should toggle. */
static int debug_menu_update(unsigned int pressed) {
    int toggle_viewer = 0;
    if (!debug_open) {
        if (pressed & PSP_CTRL_START) { open_options_page(PAGE_DEBUG, 0); debug_cursor = 0; }
        return 0;
    }
    if (options_page != PAGE_DEBUG) { update_options_page(pressed); return 0; }
    if (pressed & (PSP_CTRL_START | PSP_CTRL_CIRCLE)) {
        if (debug_from_options && !(pressed & PSP_CTRL_START)) open_options_page(PAGE_OPTIONS, OPT_DEBUG);
        else close_options(0);
        return 0;
    }
    if (pressed & PSP_CTRL_UP) debug_cursor = (debug_cursor + DEBUG_ITEMS - 1) % DEBUG_ITEMS;
    if (pressed & PSP_CTRL_DOWN) debug_cursor = (debug_cursor + 1) % DEBUG_ITEMS;
    if (debug_cursor == DEBUG_SPEED && (pressed & (PSP_CTRL_CROSS | PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) {
        game_turbo = !game_turbo;
        options_changed = 1;
    }
    if (debug_cursor == DEBUG_DUMMIES) {
        if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_RIGHT)) dummy_count = (dummy_count + 1) % (ENEMY_MAX + 1);
        if (pressed & PSP_CTRL_LEFT) dummy_count = (dummy_count + ENEMY_MAX) % (ENEMY_MAX + 1);
    }
    if (debug_cursor == DEBUG_KIND && (pressed & (PSP_CTRL_CROSS | PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) {
        /* A new kind: the dummies there are go, and come back as that kind. */
        dummy_kind = (dummy_kind + ((pressed & PSP_CTRL_LEFT) ? ENEMY_KIND_TOTAL - 1 : 1)) % ENEMY_KIND_TOTAL;
        enemy_set_dummy_kind(dummy_kind);
        if (!mission_mode) { enemy_set_count(0, 0.0f, 0.0f); }
    }
    if (debug_cursor == DEBUG_ACTION && (pressed & (PSP_CTRL_CROSS | PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) dummy_attacks = !dummy_attacks;
    if (debug_cursor == DEBUG_ORBS && (pressed & (PSP_CTRL_CROSS | PSP_CTRL_RIGHT)) && shop_state.red_orbs <= ORB_EDIT_MAX - 10000)
        shop_state.red_orbs += 10000;   /* for testing the shop */
    if (debug_cursor == DEBUG_ORBS && (pressed & PSP_CTRL_LEFT)) shop_state.red_orbs = 0;
    if (debug_cursor == DEBUG_ANIM && (pressed & (PSP_CTRL_CROSS | PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) dummy_anim_auto = !dummy_anim_auto;
    if (debug_cursor == DEBUG_VIEWER && (pressed & PSP_CTRL_CROSS)) toggle_viewer = 1;
    /* The cutscenes' ScrEfc focus blur and glow (post_fx.c), the "nopost" test line's switch: flip it mid-cutscene. */
    if (debug_cursor == DEBUG_LOOK && (pressed & (PSP_CTRL_CROSS | PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) demo_no_post = !demo_no_post;
    if (debug_cursor == DEBUG_FPS && (pressed & (PSP_CTRL_CROSS | PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) fps_counter_on = !fps_counter_on;
    if (debug_cursor == DEBUG_CHEATS && (pressed & PSP_CTRL_CROSS)) open_options_page(PAGE_CHEATS, 0);
    if (debug_cursor == DEBUG_RESUME && (pressed & PSP_CTRL_CROSS)) close_options(0);
    if (debug_cursor == DEBUG_QUIT && (pressed & PSP_CTRL_CROSS)) { close_options(0); debug_quit = 1; }
    return toggle_viewer;
}

#define HUD_LINES 4
static char fps_line[40];   /* top right: the frame time (CPU, GE) and the FPS; the debug menu's FPS Counter */
static unsigned int frame_begin_us;            /* this frame's start (the main loop's frame_start) */
static unsigned int frame_cpu_us, frame_ge_us; /* the last render_scene: start to sceGuFinish, sceGuFinish to sceGuSync */
static void draw_fps_line(int pass) {
    if (fps_counter_on) draw_text(SCR_WIDTH - 6 - (int)strlen(fps_line) * 8 + (pass ? 0 : 1), 6 + (pass ? 0 : 1), fps_line);
}
/* The FPS line on its own (a cutscene's frame has no HUD), shadow then text. */
static void draw_fps(void) {
    int pass;
    if (!fps_counter_on) return;
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexImage(0, FONT_TEX_SIZE, FONT_TEX_SIZE, FONT_TEX_SIZE, font_texture);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    for (pass = 0; pass < 2; ++pass) {
        sceGuColor(pass ? 0xffffffff : 0xff000000);
        draw_fps_line(pass);
    }
}
static void draw_hud(const char *lines[HUD_LINES]) {
    static const int ys[HUD_LINES] = {8, 18, SCR_HEIGHT - 26, SCR_HEIGHT - 16};
    int pass, i;
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_LIGHTING);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuTexImage(0, FONT_TEX_SIZE, FONT_TEX_SIZE, FONT_TEX_SIZE, font_texture);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    /* Shadow, then text. sceGuColor is the unlit material color. */
    for (pass = 0; pass < 2; ++pass) {
        sceGuColor(pass ? 0xffffffff : 0xff000000);
        for (i = 0; i < HUD_LINES; ++i) {
            if (lines[i]) draw_text(8 + (pass ? 0 : 1), ys[i] + (pass ? 0 : 1), lines[i]);
        }
        draw_fps_line(pass);
    }
}

/* ---- Weapon wheel ---------------------------------------------------------
 * Hold L: the outer ring is the melee weapons (the stick picks one), the inner
 * ring the guns (square cycles them). Sector 0 is at the top, going clockwise. */
#define WHEEL_SLOTS 5
#define WHEEL_ARC_STEPS 8
#define WHEEL_CX 240.0f
#define WHEEL_CY 132.0f
#define WHEEL_OUTER 74.0f
#define WHEEL_OUTER_IN 44.0f
#define WHEEL_INNER 38.0f
#define WHEEL_INNER_IN 20.0f
#define WHEEL_LABEL_RADIUS 84.0f
#define WHEEL_SLOT_COLOR 0xb0302828u   /* ABGR */
#define WHEEL_MELEE_COLOR 0xf02828d0u  /* red */
#define WHEEL_GUN_COLOR 0xf0d08828u    /* blue */

typedef struct { unsigned int color; float x, y, z; } WheelVertex;

static int wheel_add_wedge(WheelVertex *v, float slot, float r0, float r1, unsigned int color) {
    const float span = 6.2831853f / WHEEL_SLOTS, gap = 0.05f;
    float a0 = (slot - 0.5f) * span + gap, a1 = (slot + 0.5f) * span - gap;
    int i, n = 0;
    for (i = 0; i < WHEEL_ARC_STEPS; ++i) {
        float t0 = a0 + (a1 - a0) * (float)i / WHEEL_ARC_STEPS, t1 = a0 + (a1 - a0) * (float)(i + 1) / WHEEL_ARC_STEPS;
        float sa = sinf(t0), ca = cosf(t0), sb = sinf(t1), cb = cosf(t1);
        WheelVertex q[4] = {
            {color, WHEEL_CX + sa * r0, WHEEL_CY - ca * r0, 0.0f}, {color, WHEEL_CX + sa * r1, WHEEL_CY - ca * r1, 0.0f},
            {color, WHEEL_CX + sb * r1, WHEEL_CY - cb * r1, 0.0f}, {color, WHEEL_CX + sb * r0, WHEEL_CY - cb * r0, 0.0f},
        };
        v[n++] = q[0]; v[n++] = q[1]; v[n++] = q[2];
        v[n++] = q[0]; v[n++] = q[2]; v[n++] = q[3];
    }
    return n;
}

/* Call after draw_hud, inside the display list. */
static void draw_weapon_wheel(const Player *player) {
    WheelVertex *v = sceGuGetMemory(sizeof(WheelVertex) * WHEEL_SLOTS * 2 * WHEEL_ARC_STEPS * 6);
    int i, n = 0, pass;
    for (i = 0; i < WHEEL_SLOTS; ++i) {
        n += wheel_add_wedge(v + n, (float)i, WHEEL_OUTER_IN, WHEEL_OUTER,
                             i == player->melee_weapon ? WHEEL_MELEE_COLOR : WHEEL_SLOT_COLOR);
        n += wheel_add_wedge(v + n, (float)i, WHEEL_INNER_IN, WHEEL_INNER,
                             i == player->gun_weapon - 5 ? WHEEL_GUN_COLOR : WHEEL_SLOT_COLOR);
    }
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuShadeModel(GU_FLAT);
    sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, n, 0, v);
    sceGuShadeModel(GU_SMOOTH);
    sceGuDisable(GU_BLEND);
    /* Labels: names around the ring, the current gun below it. */
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuTexImage(0, FONT_TEX_SIZE, FONT_TEX_SIZE, FONT_TEX_SIZE, font_texture);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    for (pass = 0; pass < 2; ++pass) {
        int shadow = pass ? 0 : 1;
        for (i = 0; i < WHEEL_SLOTS; ++i) {
            const char *name = player_weapon_name(i);
            float a = (float)i * 6.2831853f / WHEEL_SLOTS, s = sinf(a), c = cosf(a);
            float w = (float)strlen(name) * 8.0f;
            /* Grow outward from the ring: left of it on the left, right on the right. */
            float x = WHEEL_CX + s * WHEEL_LABEL_RADIUS + (s > 0.3f ? 0.0f : s < -0.3f ? -w : -w * 0.5f);
            float y = WHEEL_CY - c * WHEEL_LABEL_RADIUS - 4.0f - (c > 0.8f ? 6.0f : 0.0f);
            sceGuColor(pass ? (i == player->melee_weapon ? 0xff60a0ffu : player_owns_weapon(i) ? 0xffffffffu : 0xff505050u) : 0xff000000u);
            draw_text((int)x + shadow, (int)y + shadow, player_owns_weapon(i) ? name : "---");
        }
        {
            const char *gun = player_weapon_name(player->gun_weapon);
            sceGuColor(pass ? 0xffffc080u : 0xff000000u);
            draw_text((int)(WHEEL_CX - (float)strlen(gun) * 4.0f) + shadow, (int)(WHEEL_CY + WHEEL_LABEL_RADIUS + 14.0f) + shadow, gun);
            sceGuColor(pass ? 0xffc0c0c0u : 0xff000000u);
            draw_text((int)WHEEL_CX - 76 + shadow, (int)(WHEEL_CY + WHEEL_LABEL_RADIUS + 26.0f) + shadow, "stick melee  [] gun");
        }
    }
}

/* While the wheel is open the stick picks a melee weapon and nothing else acts. */
static void apply_weapon_wheel(PlayerInput *input, Player *player) {
    if (!input->weapon_wheel) return;
    if (input->stick_x * input->stick_x + input->stick_y * input->stick_y > 0.25f) {
        float span = 6.2831853f / WHEEL_SLOTS;
        int slot = (int)floorf(atan2f(input->stick_x, input->stick_y) / span + 0.5f);
        slot = (slot + WHEEL_SLOTS) % WHEEL_SLOTS;
        if (player_owns_weapon(slot)) player->melee_weapon = slot;   /* one he hasn't got can't be picked */
    }
    input->stick_x = input->stick_y = 0.0f;
    input->melee = input->melee_held = input->style_action = input->style_held = 0;
    input->gun = input->gun_held = input->jump = input->lock_on = 0;
    input->style = -1;
}

/* Skeleton overlay: a line from each bone to its parent, drawn over Dante. */
static void draw_bones(void) {
    ColorVertex *v = sceGuGetMemory(sizeof(ColorVertex) * 2 * (DMC3_BONE_COUNT + coat_joint_count()));
    int n = 0, i;
    for (i = 0; i < DMC3_BONE_COUNT; ++i) {
        int parent = dmc3_bone_parent[i];
        if (parent < 0) continue;
        v[n++] = (ColorVertex){BONE_COLOR, pose.world_pos[parent][0], pose.world_pos[parent][1], pose.world_pos[parent][2]};
        v[n++] = (ColorVertex){BONE_COLOR, pose.world_pos[i][0], pose.world_pos[i][1], pose.world_pos[i][2]};
    }
    for (i = 0; i < coat_joint_count(); ++i) {
        float a[3], b[3];
        int parent, unused;
        coat_joint(i, b, &parent);
        if (parent < 0) continue;
        coat_joint(parent, a, &unused);
        v[n++] = (ColorVertex){COAT_BONE_COLOR, a[0], a[1], a[2]};
        v[n++] = (ColorVertex){COAT_BONE_COLOR, b[0], b[1], b[2]};
    }
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_ALPHA_TEST);
    sceGumDrawArray(GU_LINES, COLOR_VTYPE, n, 0, v);
}

static void to_gu_matrix(ScePspFMatrix4 *out, const float r[3][3], const float t[3]);

static void place_rotation(const float e[3], float r[3][3]);
/* Call with Dante's model matrix current. */
static void draw_weapon_at(const GunModel *m, const float pr[3][3], const float pt[3], const float pos[3], const float rot[3]) {
    ScePspFMatrix4 matrix;
    float local[3][3], r[3][3], t[3];
    int a, b;
    place_rotation(rot, local);
    for (a = 0; a < 3; ++a) {
        for (b = 0; b < 3; ++b) r[a][b] = pr[a][0] * local[0][b] + pr[a][1] * local[1][b] + pr[a][2] * local[2][b];
        t[a] = pt[a] + pr[a][0] * pos[0] + pr[a][1] * pos[1] + pr[a][2] * pos[2];
    }
    to_gu_matrix(&matrix, r, t);
    sceGumPushMatrix();
    sceGumMultMatrix(&matrix);
    t8_bind(m->width, m->height, m->texture);
    sceGuTexFlush();
    sceGumDrawArray(GU_TRIANGLES, MODEL_VTYPE, m->index_count, m->indices, m->vertices);
    sceGumPopMatrix();
}

/* Starts the motion a new placement asks for, and runs it. */
static void weapon_motion_update(GunModel *m, const WeaponPlace *place, const Combat *c, float dt) {
    if (place != m->place) {
        m->place = place;
        m->motion = -1;
        if (m->motion_prefix && place->mode != 0 && place->mode != 255) {
            char name[16];
            snprintf(name, sizeof(name), "%s%02d", m->motion_prefix, place->mode);
            m->motion = motion_find(name);
            if (m->motion >= 0) m->frame = motion_get(m->motion)->loop_start;
        }
        return;
    }
    if (m->motion >= 0) {
        /* Authored against Dante's motion: on his bone 0, on his timeline. */
        if (c->move != MOVE_NONE && place->bone == 0) m->frame = motion_wrap(motion_get(m->motion), c->frame);
        else m->frame = motion_wrap(motion_get(m->motion), m->frame + dt * MOTION_FPS);
    }
}

/* The weapon's bones in its own space under the motion, each group drawn on its bone. */
static void draw_weapon_animated(const GunModel *m, const float base_r[3][3], const float base_t[3]) {
    static MotionSample sample;
    static float world_r[MOTION_MAX_BONES][3][3], world_t[MOTION_MAX_BONES][3];
    int bone, g, a, b, k;
    motion_sample(motion_get(m->motion), m->frame, &sample);
    for (bone = 0; bone < m->bone_count && bone < MOTION_MAX_BONES; ++bone) {
        int parent = m->parents[bone];
        float e[3], local[3][3], offset[3];
        /* A weapon's grip bone carries all six channels the other way round from Dante's:
         * 3-5 hold its position in his model space (cm), 6-8 its rotation. Bones with only
         * 3-5 (a pump, the sticks) rotate as usual. */
        int swapped = sample.has_rot[bone][0] && sample.has_rot[bone][1] && sample.has_rot[bone][2] &&
                      sample.has_trans[bone][0] && sample.has_trans[bone][1] && sample.has_trans[bone][2];
        for (k = 0; k < 3; ++k) {
            offset[k] = m->rest[bone][k] - (parent >= 0 ? m->rest[parent][k] : 0.0f);
            if (swapped) {
                e[k] = sample.trans[bone][k];
                offset[k] = sample.rot[bone][k];
            } else {
                e[k] = sample.has_rot[bone][k] ? sample.rot[bone][k] : 0.0f;
                /* The root's travel is Dante's own root motion, already in his position. */
                if (sample.has_trans[bone][k] && parent >= 0) offset[k] = sample.trans[bone][k];
            }
        }
        place_rotation(e, local);
        if (parent < 0) {
            memcpy(world_r[bone], local, sizeof(local));
            memcpy(world_t[bone], offset, sizeof(offset));
        } else {
            for (a = 0; a < 3; ++a) {
                for (b = 0; b < 3; ++b)
                    world_r[bone][a][b] = world_r[parent][a][0] * local[0][b] + world_r[parent][a][1] * local[1][b] + world_r[parent][a][2] * local[2][b];
                world_t[bone][a] = world_t[parent][a] + world_r[parent][a][0] * offset[0] + world_r[parent][a][1] * offset[1] + world_r[parent][a][2] * offset[2];
            }
        }
    }
    t8_bind(m->width, m->height, m->texture);
    sceGuTexFlush();
    for (g = 0; g < m->group_count; ++g) {
        const WeaponGroup *group = &m->groups[g];
        ScePspFMatrix4 matrix;
        float r[3][3], t[3], local_t[3];
        bone = group->bone;
        /* v' = base (W (v - rest) + P) */
        for (a = 0; a < 3; ++a)
            local_t[a] = world_t[bone][a] - (world_r[bone][a][0] * m->rest[bone][0] + world_r[bone][a][1] * m->rest[bone][1] + world_r[bone][a][2] * m->rest[bone][2]);
        for (a = 0; a < 3; ++a) {
            for (b = 0; b < 3; ++b)
                r[a][b] = base_r[a][0] * world_r[bone][0][b] + base_r[a][1] * world_r[bone][1][b] + base_r[a][2] * world_r[bone][2][b];
            t[a] = base_t[a] + base_r[a][0] * local_t[0] + base_r[a][1] * local_t[1] + base_r[a][2] * local_t[2];
        }
        to_gu_matrix(&matrix, r, t);
        sceGumPushMatrix();
        sceGumMultMatrix(&matrix);
        sceGumDrawArray(GU_TRIANGLES, MODEL_VTYPE, (int)group->count, m->indices + group->start, m->vertices);
        sceGumPopMatrix();
    }
}

/* The bone a record hangs from, in Dante's model space. */
static void place_parent(const GunModel *m, const WeaponPlace *place, float pr[3][3], float pt[3]) {
    int a, b, bone = place->bone;
    if (place->owner) {
        coat_bone_matrix(bone, pr, pt);   /* the holsters hang off the coat */
    } else {
        /* No motion to drive it: rest pose in the hand. */
        if (bone >= DMC3_BONE_COUNT || (place->mode && bone == 0 && m->motion < 0)) bone = BONE_L_HAND;
        for (a = 0; a < 3; ++a) {
            for (b = 0; b < 3; ++b) pr[a][b] = pose.world_rot[bone].m[a][b];
            pt[a] = pose.world_pos[bone][a];
        }
    }
}

/* Agni & Rudra: each sword is a bone of one model, with its own record. */
static void draw_two_swords(const GunModel *m, const WeaponPlace *first, const WeaponPlace *second) {
    int g, a, b;
    t8_bind(m->width, m->height, m->texture);
    sceGuTexFlush();
    for (g = 0; g < m->group_count; ++g) {
        const WeaponGroup *group = &m->groups[g];
        const WeaponPlace *place = group->bone == 2 ? second : first;
        const float *rest = m->rest[group->bone];
        ScePspFMatrix4 matrix;
        float pr[3][3], pt[3], local[3][3], r[3][3], t[3];
        if (place->mode == 255) continue;
        place_parent(m, place, pr, pt);
        place_rotation(place->rot, local);
        for (a = 0; a < 3; ++a) {
            for (b = 0; b < 3; ++b) r[a][b] = pr[a][0] * local[0][b] + pr[a][1] * local[1][b] + pr[a][2] * local[2][b];
            t[a] = pt[a] + pr[a][0] * place->pos[0] + pr[a][1] * place->pos[1] + pr[a][2] * place->pos[2];
        }
        for (a = 0; a < 3; ++a) t[a] -= r[a][0] * rest[0] + r[a][1] * rest[1] + r[a][2] * rest[2];
        to_gu_matrix(&matrix, r, t);
        sceGumPushMatrix();
        sceGumMultMatrix(&matrix);
        sceGumDrawArray(GU_TRIANGLES, MODEL_VTYPE, (int)group->count, m->indices + group->start, m->vertices);
        sceGumPopMatrix();
    }
}

static void draw_placed(const GunModel *m, const WeaponPlace *place) {
    float pr[3][3], pt[3];
    int a, b;
    if (place->mode == 255) return;
    place_parent(m, place, pr, pt);
    if (m->motion >= 0) {
        float local[3][3], r[3][3], t[3];
        place_rotation(place->rot, local);
        for (a = 0; a < 3; ++a) {
            for (b = 0; b < 3; ++b) r[a][b] = pr[a][0] * local[0][b] + pr[a][1] * local[1][b] + pr[a][2] * local[2][b];
            t[a] = pt[a] + pr[a][0] * place->pos[0] + pr[a][1] * place->pos[1] + pr[a][2] * place->pos[2];
        }
        draw_weapon_animated(m, r, t);
        return;
    }
    draw_weapon_at(m, pr, pt, place->pos, place->rot);
}

/* Beowulf is worn: its rest pose is Dante's, so each group follows its limb. */
static void draw_beowulf(void) {
    const GunModel *m = &gun_models[GUN_BEOWULF];
    int g;
    t8_bind(m->width, m->height, m->texture);
    sceGuTexFlush();
    for (g = 0; g < DMC3_BEOWULF_GROUP_COUNT; ++g) {
        const WeaponGroup *group = &dmc3_beowulf_limb_groups[g];
        const Dmc3Vec3 *rest = &dmc3_bone_rest[group->bone];
        const Mat3 *rot = &pose.world_rot[group->bone];
        ScePspFMatrix4 matrix;
        float t[3];
        int k;
        for (k = 0; k < 3; ++k)
            t[k] = pose.world_pos[group->bone][k] - (rot->m[k][0] * rest->x + rot->m[k][1] * rest->y + rot->m[k][2] * rest->z);
        to_gu_matrix(&matrix, rot->m, t);
        sceGumPushMatrix();
        sceGumMultMatrix(&matrix);
        sceGumDrawArray(GU_TRIANGLES, MODEL_VTYPE, (int)group->count, dmc3_beowulf_limb_indices + group->start, m->vertices);
        sceGumPopMatrix();
    }
}

/* The equipped melee weapon and gun, each where its placement state says. */
static void draw_weapons(const Player *player) {
    int melee = player->melee_weapon, gun = player->gun_weapon;
    if (melee == 4) draw_beowulf();
    else if (melee == 2 && gun_models[2].motion < 0)
        draw_two_swords(&gun_models[2], combat_weapon_place(&combat, player, 2, 0), combat_weapon_place(&combat, player, 2, 1));
    else draw_placed(&gun_models[melee], combat_weapon_place(&combat, player, melee, 0));
    draw_placed(&gun_models[gun], combat_weapon_place(&combat, player, gun, 0));
    if (gun == 5) draw_placed(&gun_models[GUN_IVORY], combat_weapon_place(&combat, player, gun, 1));
}

static unsigned int perf_render_start;
static unsigned int perf_second_us;
static void path_in_game_dir(char *out, size_t size, const char *name);
static void perf_write(void) {
    char path[320];
    FILE *f;
    int i;
    path_in_game_dir(path, sizeof(path), "PERF.TXT");
    f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "sec frames missed gap_max | update avg/max | skin avg/max | draw avg/max | gpu avg/max (us) | chunks | stage us / chunks tested\n");
    for (i = 0; i < perf_count; ++i) {
        const PerfSecond *p = &perf_log[i];
        unsigned int n = p->frames ? p->frames : 1;
        fprintf(f, "%3d %3u %3u %6u | %5u %6u | %5u %6u | %5u %6u | %5u %6u | %4u | %5u %5d\n", i + 1, p->frames, p->missed,
                p->gap_max, p->update_sum / n, p->update_max, p->skin_sum / n, p->skin_max,
                p->draw_sum / n, p->draw_max, p->gpu_sum / n, p->gpu_max, p->chunks_sum / n, p->stage_sum / n,
                stage_chunk_total());
    }
    fclose(f);
}
/* CUIDLockOnCursor (FUN_0035af50, FUN_0035b610): at the target's screen position
 * while R is held and there is one. Projected as sceGumLookAt + sceGumPerspective(60). */
#define RETICLE_AIM_HEIGHT 100.0f   /* the target's lock-on point isn't decoded for the dummy */
static void draw_lock_on_reticle(const Player *p, const FollowCamera *c) {
    float t[3] = {p->target_x, p->target_y + RETICLE_AIM_HEIGHT, p->target_z};
    float f[3] = {c->tx - c->x, c->ty - c->y, c->tz - c->z};
    float d[3] = {t[0] - c->x, t[1] - c->y, t[2] - c->z};
    float r[3], u[3], len, depth, dist, focal;
    if (!p->locked_on || !p->has_target) return;
    len = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (len < 0.001f) return;
    f[0] /= len; f[1] /= len; f[2] /= len;
    /* right = forward x up, up = right x forward (up is +Y). */
    r[0] = -f[2]; r[1] = 0.0f; r[2] = f[0];
    len = sqrtf(r[0] * r[0] + r[2] * r[2]);
    if (len < 0.001f) return;
    r[0] /= len; r[2] /= len;
    u[0] = r[1] * f[2] - r[2] * f[1];
    u[1] = r[2] * f[0] - r[0] * f[2];
    u[2] = r[0] * f[1] - r[1] * f[0];
    depth = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
    if (depth < 1.0f) return;
    dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    focal = (SCR_HEIGHT * 0.5f) / tanf(30.0f * 3.14159265f / 180.0f);
    hud_draw_reticle(SCR_WIDTH * 0.5f + (d[0] * r[0] + d[1] * r[1] + d[2] * r[2]) / depth * focal,
                     SCR_HEIGHT * 0.5f - (d[0] * u[0] + d[1] * u[1] + d[2] * u[2]) / depth * focal,
                     hud_reticle_scale(dist));
}

#define DOPPEL_FRAMES 16
static float doppel_trail[DOPPEL_FRAMES][4];
static int doppel_head;

static int bench_no_stage, bench_no_texture, bench_no_lighting, bench_ring = 320;
static int cmp_test_camera;
static float cmp_test_eye[3], cmp_test_target[3];   /* testcam: fixed evidence view; simulation camera unchanged */
static float door_prompt_time;
/* Standing at a door that wants a button. */
static void door_prompt_draw(void) {
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_LIGHTING);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexImage(0, FONT_TEX_SIZE, FONT_TEX_SIZE, FONT_TEX_SIZE, font_texture);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    if (menu_loaded()) {
        /* The menus' font. */
        menu_font_draw(SCR_WIDTH / 2 - menu_font_width(20.0f, "O  ENTER") * 0.5f, SCR_HEIGHT - 46, 20.0f, "O  ENTER", 0xffffffffu);
        sceGuDisable(GU_BLEND);
        return;
    }
    sceGuColor(0xff000000u);
    draw_text(SCR_WIDTH / 2 - 27, SCR_HEIGHT - 39, "O  ENTER");
    sceGuColor(0xffffffffu);
    draw_text(SCR_WIDTH / 2 - 28, SCR_HEIGHT - 40, "O  ENTER");
}

/* The event scripts' message box (messages.c): a dark band across the bottom of the screen, as the game's
 * <PS 35 416> on its 640x448 picture, the text in the menus' font; coloured words where the text colours them. */
static void msg_box_draw(void) {
    char lines[MSG_LINES][MSG_LINE_CHARS];
    int n = msg_page(lines), i;
    float height = 15.0f, widest = 0.0f, top;
    typedef struct { unsigned int color; float x, y, z; } BoxVertex;
    BoxVertex *v;
    if (n <= 0) return;
    for (i = 0; i < n; ++i) {
        char plain[MSG_LINE_CHARS];
        int a = 0, b = 0;
        while (lines[i][a]) { if (lines[i][a] == 1 && lines[i][a + 1] && lines[i][a + 2] && lines[i][a + 3]) a += 4; else if (lines[i][a] == 1) ++a; else if (lines[i][a] == 2) ++a; else plain[b++] = lines[i][a++]; }
        plain[b] = 0;
        if (menu_font_width(height, plain) > widest) widest = menu_font_width(height, plain);
    }
    if (widest > 440.0f) height *= 440.0f / widest;
    top = SCR_HEIGHT - 16.0f - (float)n * (height + 5.0f) - 12.0f;
    v = sceGuGetMemory(sizeof(BoxVertex) * 2);
    v[0] = (BoxVertex){0xb0000000u, 12.0f, top, 0.0f};
    v[1] = (BoxVertex){0xb0000000u, SCR_WIDTH - 12.0f, SCR_HEIGHT - 10.0f, 0.0f};
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_ALPHA_TEST);
    for (i = 0; i < n; ++i) {
        /* Each run of one colour on its own. */
        const char *p = lines[i];
        float x = 26.0f, y = top + 8.0f + (float)i * (height + 5.0f);
        unsigned int color = 0xffffffffu;
        while (*p) {
            char run[MSG_LINE_CHARS];
            int k = 0;
            if (*p == 1 && p[1] && p[2] && p[3]) {
                unsigned int r = (unsigned int)(p[1] - 1) * 2u, g = (unsigned int)(p[2] - 1) * 2u, b = (unsigned int)(p[3] - 1) * 2u;
                r = r > 255u ? 255u : r; g = g > 255u ? 255u : g; b = b > 255u ? 255u : b;
                color = 0xff000000u | b << 16 | g << 8 | r;
                p += 4; continue;
            }
            if (*p == 2) { color = 0xffffffffu; ++p; continue; }
            if (*p == 1) { ++p; continue; }   /* a cut-off colour code */
            while (*p && *p != 1 && *p != 2) run[k++] = *p++;
            run[k] = 0;
            menu_font_draw(x, y, height, run, color);
            x += menu_font_width(height, run);
        }
    }
    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_DEPTH_TEST);
}

/* A weapon or style just picked up: its name, for a few seconds (as Mission 6's Essences). */
static const char *pickup_caption;
static float pickup_caption_time;
/* A line of text (an item's name), in the middle of the screen. */
static void caption_draw(void) {
    float alpha;
    const char *text = sm_caption(&alpha);
    if (!text) text = m6_caption(&alpha);
    if (!text && pickup_caption && pickup_caption_time > 0.0f) {
        text = pickup_caption;
        alpha = pickup_caption_time > 0.5f ? 1.0f : pickup_caption_time * 2.0f;
    }
    unsigned int a = (unsigned int)(alpha * 255.0f) << 24;
    char clock[32];
    int urgent = 0;
    if (!menu_loaded()) return;
    if (sm_clock_text(clock, sizeof clock, &urgent)) {
        /* A Secret Mission's countdown, under the cockpit at the top of the screen, red in its last 10 seconds. */
        sceGuDisable(GU_DEPTH_TEST);
        sceGuDisable(GU_LIGHTING);
        sceGuEnable(GU_ALPHA_TEST);
        sceGuEnable(GU_TEXTURE_2D);
        menu_font_draw(SCR_WIDTH / 2 - menu_font_width(22.0f, clock) * 0.5f, 10, 22.0f, clock, urgent ? 0xff3030ffu : 0xffffffffu);
        sceGuDisable(GU_BLEND);
    }
    msg_box_draw();
    if (!text) return;
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_LIGHTING);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    menu_font_draw(SCR_WIDTH / 2 - menu_font_width(20.0f, text) * 0.5f, SCR_HEIGHT / 2 - 60, 20.0f, text, a | 0x00ffffffu);
    sceGuDisable(GU_BLEND);
}

static void draw_debug_menu(int viewer);
/* Title and shop menus give the overlay its own display frames. */
static int options_modal_run(MenuPad get_buttons, MenuAfterFrame after_frame, int frame) {
    unsigned int previous = 0xffffffffu;
    while (debug_open) {
        SceCtrlData pad;
        unsigned int buttons, pressed;
        if (get_buttons) buttons = get_buttons(frame);
        else { sceCtrlPeekBufferPositive(&pad, 1); buttons = pad.Buttons; }
        pressed = buttons & ~previous;
        previous = buttons;
        debug_menu_update(pressed);
        if (debug_quit) debug_quit = 0;   /* already in the menus */
        if (!debug_open) break;
        sceGuStart(GU_DIRECT, display_list);
        sceGuClearColor(0xff000000u);
        sceGuClear(GU_COLOR_BUFFER_BIT);
        draw_debug_menu(0);
        sceGuFinish();
        sceGuSync(0, 0);
        if (after_frame) after_frame(frame);
        sceDisplayWaitVblankStart();
        menu_draw_buffer = sceGuSwapBuffers();
        ++frame;
    }
    return frame;
}

static void debug_modal(void) {
    debug_cursor = 0;
    open_options_page(PAGE_DEBUG, 0);
    options_modal_run(NULL, NULL, 0);
}

static int title_options(MenuChoice *choice, MenuPad get_buttons, MenuAfterFrame after_frame, int frame) {
    game_turbo = choice->turbo;
    open_options_page(PAGE_OPTIONS, 0);
    frame = options_modal_run(get_buttons, after_frame, frame);
    choice->turbo = game_turbo;
    return frame;
}

static const char *on_off(int on) { return on ? "ON" : "OFF"; }

static void draw_volume_bar(int y) {
    typedef struct { unsigned int color; float x, y, z; } VolumeVertex;
    VolumeVertex *vertices = sceGuGetMemory(2 * OPTIONS_VOLUME_MAX * sizeof(*vertices));
    int i;
    for (i = 0; i < OPTIONS_VOLUME_MAX; ++i) {
        float x = 256.0f + 13.0f * i;
        unsigned int color = i < options_volume ? 0xff60c8ffu : 0xff49413du;
        vertices[i * 2] = (VolumeVertex){color, x, y + 1.0f, 0.0f};
        vertices[i * 2 + 1] = (VolumeVertex){color, x + 10.0f, y + 9.0f, 0.0f};
    }
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                   2 * OPTIONS_VOLUME_MAX, NULL, vertices);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuEnable(GU_TEXTURE_2D);
}

static void draw_options_page(int styled) {
    static const char *const titles[] = {"DEBUG", "OPTIONS", "GAME OPTIONS", "CONTROL", "CHEATS", "CHEATS"};
    MenuOptionsRow lines[CONTROL_ROWS] = {0};
    MenuOptionsLayout layout = MENU_OPTIONS_ROOT;
    const char *hint = "X Select     O Back";
    int i, rows = 0, step = 20, selected = options_row;
    switch (options_page) {
    case PAGE_OPTIONS:
        rows = OPT_ROWS;
        if (options_row == OPT_LANGUAGE)
            hint = options_from_pause ? "Language is set outside a mission." : "English is available in this build.";
        if (options_row == OPT_VOLUME) hint = "Left / Right  Game volume    O Back";
        if (options_row == OPT_SUBTITLES) hint = "Left / Right  Subtitle language    O Back";
        break;
    case PAGE_GAME:
        rows = GAME_ROWS;
        layout = MENU_OPTIONS_GAME;
        if (options_row != GAME_EXIT) hint = "Left / Right  Change     O Back";
        break;
    case PAGE_CONTROL:
        rows = CONTROL_ROWS;
        layout = MENU_OPTIONS_CONTROL;
        step = 13;
        hint = "Left / Right  Swap buttons    X Select    O Back";
        break;
    case PAGE_CHEATS:
        rows = CHEAT_ROWS;
        if (options_row >= CHEAT_XP && options_row <= CHEAT_GUN)
            hint = "Left / Right  Choose    X Edit    O Back";
        break;
    case PAGE_VALUE: {
        char value[16];
        int digits = cheat_row == CHEAT_ORBS ? 9 : cheat_row == CHEAT_XP ? 6 : 1;
        const char *target = cheat_row == CHEAT_GUN ? player_weapon_name(cheat_gun + 5) :
                             cheat_row == CHEAT_ORBS ? "Red Orbs" : player_style_name((Style)cheat_style);
        snprintf(value, sizeof(value), "%0*d", digits, edit_value);
        hint = digits == 1 ? "Up / Down  Level    X Apply    O Cancel" :
                            "Left / Right  Digit    Up / Down  Change    X Apply    O Cancel";
        lines[0] = (MenuOptionsRow){.label = cheat_labels[cheat_row], .volume = -1};
        lines[1] = (MenuOptionsRow){.label = target, .volume = -1};
        lines[2] = (MenuOptionsRow){.label = value, .volume = -1};
        if (styled) {
            menu_draw_options(MENU_OPTIONS_EDIT, titles[options_page], lines, 3, 2, hint, edit_digit);
        } else {
            sceGuColor(0xff60c8ffu);
            draw_text(32, 28, titles[options_page]);
            sceGuColor(0xffffffffu);
            draw_text(32, 63, lines[0].label);
            draw_text(32, 84, lines[1].label);
            draw_text(32, 116, value);
            sceGuColor(0xff60c8ffu);
            draw_text(32 + (digits - edit_digit - 1) * 8, 127, "^");
            sceGuColor(0xffbbbbbb);
            if (digits != 1) draw_text(32, 199, "X Apply    O Cancel");
            draw_text(32, 227, digits == 1 ? hint : "Left / Right  Digit    Up / Down  Change");
        }
        return;
    }
    default: return;
    }
    for (i = 0; i < rows; ++i) {
        char *value = lines[i].value;
        size_t size = sizeof(lines[i].value);
        const char *label = NULL;
        lines[i].volume = -1;
        switch (options_page) {
        case PAGE_OPTIONS:
            label = option_labels[i];
            if (i == OPT_LANGUAGE) snprintf(value, size, "English");
            if (i == OPT_SUBTITLES) snprintf(value, size, "%s", options_subtitles ? "English" : "Off");
            if (i == OPT_VOLUME) lines[i].volume = options_volume;
            break;
        case PAGE_GAME:
            label = game_labels[i];
            if (i == GAME_TURBO) snprintf(value, size, "%s", on_off(game_turbo));
            if (i == GAME_RETICLE) snprintf(value, size, "%s", on_off(options_lock_on_display));
            break;
        case PAGE_CONTROL:
            label = i == CONTROL_DEFAULT ? "Default Controls" : i == CONTROL_EXIT ? "Exit" : options_action_names[i];
            if (i < OPTIONS_BINDINGS) snprintf(value, size, "%s", options_button_name(i));
            break;
        case PAGE_CHEATS:
            label = cheat_labels[i];
            if (i == CHEAT_HEALTH) snprintf(value, size, "%s", on_off(player_infinite_health));
            if (i == CHEAT_FUNDS) snprintf(value, size, "%s", on_off(shop_state.infinite_orbs));
            if (i == CHEAT_ORBS) snprintf(value, size, "%d", shop_state.red_orbs);
            if (i == CHEAT_XP) snprintf(value, size, "%s  %u", player_style_name((Style)cheat_style), player_style_xp[cheat_style]);
            if (i == CHEAT_STYLE) snprintf(value, size, "%s  Lv %d", player_style_name((Style)cheat_style), player_style_level((Style)cheat_style));
            if (i == CHEAT_GUN) snprintf(value, size, "%s  Lv %d", player_weapon_name(cheat_gun + 5), bullets_level(cheat_gun));
            break;
        default: break;
        }
        lines[i].label = label;
    }
    if (styled) {
        menu_draw_options(layout, titles[options_page], lines, rows, selected, hint, 0);
        return;
    }
    sceGuColor(0xff60c8ffu);
    draw_text(32, 28, titles[options_page]);
    for (i = 0; i < rows; ++i) {
        int y = 55 + step * i;
        sceGuColor(i == selected ? 0xff60c8ffu : 0xffedededu);
        if (i == selected) draw_text(16, y, ">");
        draw_text(32, y, lines[i].label);
        if (lines[i].volume >= 0) draw_volume_bar(y);
        else draw_text(256, y, lines[i].value);
    }
    sceGuColor(0xffbbbbbb);
    draw_text(32, 227, hint);
}

static void draw_debug_menu(int viewer) {
    char lines[DEBUG_ITEMS][32];
    int styled_options = options_page != PAGE_DEBUG && menu_options_art_loaded();
    /* Its rows and help line stay above the credit (SCR_HEIGHT - 26), which doesn't move. */
    int i, x = SCR_WIDTH / 2 - 88, y = SCR_HEIGHT / 2 - 46 - 12 * (DEBUG_ITEMS - 10);
    snprintf(lines[DEBUG_SPEED], sizeof(lines[0]), "Game speed     %s", game_turbo ? "TURBO" : "NORMAL");
    snprintf(lines[DEBUG_DUMMIES], sizeof(lines[0]), "Dummies        %d", dummy_count);
    snprintf(lines[DEBUG_KIND], sizeof(lines[0]), "Dummy kind     %s", kind_names[dummy_kind % ENEMY_KIND_TOTAL]);
    snprintf(lines[DEBUG_ORBS], sizeof(lines[0]), "Red orbs +10k  %d", shop_state.red_orbs);
    snprintf(lines[DEBUG_QUIT], sizeof(lines[0]), "Quit to menu");
    snprintf(lines[DEBUG_ACTION], sizeof(lines[0]), "Dummy action   %s", dummy_attacks ? "ATTACK" : "STAND");
    if (dummy_anim_auto) snprintf(lines[DEBUG_ANIM], sizeof(lines[0]), "Dummy anim     AUTO %d", enemy_anim_rate());
    else snprintf(lines[DEBUG_ANIM], sizeof(lines[0]), "Dummy anim     FULL");
    snprintf(lines[DEBUG_VIEWER], sizeof(lines[0]), "Anim viewer    %s", viewer ? "ON" : "OFF");
    snprintf(lines[DEBUG_LOOK], sizeof(lines[0]), "Cutscene Look  %s", demo_no_post ? "OFF" : "ON");
    snprintf(lines[DEBUG_FPS], sizeof(lines[0]), "FPS Counter    %s", fps_counter_on ? "ON" : "OFF");
    snprintf(lines[DEBUG_CHEATS], sizeof(lines[0]), "Cheats");
    snprintf(lines[DEBUG_RESUME], sizeof(lines[0]), "Resume");
    if (styled_options) draw_options_page(1);
    else fx_screen_tint(options_page == PAGE_DEBUG ? 0xa0000000u : 0xcb000000u);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_LIGHTING);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuDisable(GU_BLEND);
    sceGuTexImage(0, FONT_TEX_SIZE, FONT_TEX_SIZE, FONT_TEX_SIZE, font_texture);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    if (options_page == PAGE_DEBUG) {
        sceGuColor(0xffffffffu);
        draw_text(x, y, "DEBUG");
        if (bp_active()) draw_text(8, 8, "PALACE PORTALS +1 / +10 / +100");
        for (i = 0; i < DEBUG_ITEMS; ++i) {
            sceGuColor(i == debug_cursor ? 0xff40e0ffu : 0xffffffffu);
            if (i == debug_cursor) draw_text(x - 12, y + 16 + i * 12, ">");
            draw_text(x, y + 16 + i * 12, lines[i]);
        }
        sceGuColor(0xffa0a0a0u);
        draw_text(x, y + 16 + DEBUG_ITEMS * 12 + 8, "X change  O close");
    } else if (!styled_options) {
        draw_options_page(0);
    }
    /* DO NOT REMOVE, EDIT OR MOVE: the owner's credit (psp/testroom/credit.h, CLAUDE.md / AGENTS.md). */
    sceGuColor(0xff909090u);
    draw_text(8, SCR_HEIGHT - 26, CREDIT_LINE_1);
    draw_text(8, SCR_HEIGHT - 14, CREDIT_LINE_2);
    /* End of the protected credit. */
    sceGuColor(0xffffffffu);
}

static int cmp_camat_on; static float cmp_camat[6];   /* tests: a fixed view ("camat") */
static void render_scene(const Player *player, const FollowCamera *camera_state,
                         const char *hud[HUD_LINES], int show_bones) {
    FollowCamera camera_copy = *camera_state;
    const FollowCamera *camera = &camera_copy;
    int player_near = 0;   /* the near plane reaches Dante: near_clip_draw after each of his draws */
    if (cmp_test_camera) {
        camera_copy.x = cmp_test_eye[0]; camera_copy.y = cmp_test_eye[1]; camera_copy.z = cmp_test_eye[2];
        camera_copy.tx = cmp_test_target[0]; camera_copy.ty = cmp_test_target[1]; camera_copy.tz = cmp_test_target[2];
        camera_copy.fov = 0.785398163f; camera_copy.roll = 0.0f;
    }
    perf_render_start = sceKernelGetSystemTimeLow();
    int i;
    {
        /* The Gigapede's hall is far bigger than the follow camera's view, and the game shows it with wide
         * fixed cameras (its CAM zones aren't read). Here the view turns partway toward the parts of it in
         * the room, and pulls back and up, easing in and out. */
        static float look[3], pull;
        float focus[3], want[3] = {0.0f, 0.0f, 0.0f}, want_pull = 0.0f, bx, bz;
        int k;
        if (mission_mode && enemy_giga_focus(focus)) {
            float h;
            want[0] = (focus[0] - camera_copy.tx) * 0.3f;
            want[1] = (focus[1] - camera_copy.ty) * 0.3f;
            want[2] = (focus[2] - camera_copy.tz) * 0.3f;
            /* Dante stays in the picture: only so far toward it. */
            h = sqrtf(want[0] * want[0] + want[2] * want[2]);
            if (h > 200.0f) { want[0] *= 200.0f / h; want[2] *= 200.0f / h; }
            if (want[1] > 200.0f) want[1] = 200.0f;
            if (want[1] < -100.0f) want[1] = -100.0f;
            want_pull = 1.0f;
        }
        for (k = 0; k < 3; ++k) look[k] += (want[k] - look[k]) * 0.05f;
        pull += (want_pull - pull) * 0.04f;
        bx = camera_copy.x - camera_copy.tx; bz = camera_copy.z - camera_copy.tz;
        camera_copy.tx += look[0]; camera_copy.ty += look[1]; camera_copy.tz += look[2];
        if (pull > 0.01f) {
            /* Pulled back only as far as the room allows: a wall between him and the new eye stops it. */
            float from[3] = {player->x, player->y + 140.0f, player->z};
            float to[3] = {camera_copy.x + bx * 0.45f * pull, camera_copy.y + 160.0f * pull, camera_copy.z + bz * 0.45f * pull}, t;
            if (stage_loaded() && stage_raycast(from, to, &t) && t < 1.0f) {
                float k = t * 0.9f;
                to[0] = from[0] + (to[0] - from[0]) * k; to[1] = from[1] + (to[1] - from[1]) * k; to[2] = from[2] + (to[2] - from[2]) * k;
            }
            camera_copy.x = to[0]; camera_copy.y = to[1]; camera_copy.z = to[2];
        }
    }
    int bound_texture = -1;

    sceGuStart(GU_DIRECT, display_list);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuColor(0xffffffff);
    /* Material alpha: without this the lit vertex alpha is 0 and the alpha
     * test discards every Dante pixel. */
    sceGuAmbientColor(0xffffffff);
    {
        /* Past the edge of a room: dark, not grey-blue. Mission 20's ending street: its fog colour, with fog on
         * for the 3D pass (credits_fight.c) and the stage's colours doubled (stage_set_double). */
        unsigned int clear = mission_mode ? 0xff000000u : CLEAR_COLOR;
        int fog = credits_fight_fog(&clear);
        int haze = !fog && demo_fog();   /* a cutscene's GFG; the credits fog keeps its own colour and clear */
        if (fog || haze) sceGuEnable(GU_FOG); else sceGuDisable(GU_FOG);
        stage_set_double(fog);
        stage_set_sky_unfog(haze);
        sceGuClearColor(clear);
    }
    sceGuClearDepth(0);
    if (demo_active() && demo_object_ids()) {
        /* A cutscene's glow weighs object ids: the frame's alpha (the stencil) starts at 0x80, no id, and every draw
         * of the 3D writes its own (post_fx.h; the game's opaque objects write theirs as their alpha). */
        sceGuClearStencil(0x80);
        sceGuClear(GU_COLOR_BUFFER_BIT | GU_STENCIL_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
        post_fx_ids_begin();
    } else sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    /* Near/far chosen for 16-bit depth precision: on the stage the near
     * plane sits at 25 cm (camera is 3 m back) and far covers the backdrop. */
    {
        /* The game's vertical FOV for this camera (camera.c; 55 degrees on the follow camera by default). */
        float fov = camera->fov > 0.05f ? camera->fov * 57.29578f : 60.0f;
        if (demo_active()) {
            /* A demo's stage is city-sized, but its close-ups put the eye 20-40 cm from a face (demo 1's cm027:
             * 41 cm, fov 15): a fixed 50 cm near plane cut the face away and showed the inside of the head. The
             * near plane follows the eye's distance to its target, a third of it, 4-25 cm: demo 3's frame 1240 puts
             * the eye in front of Dante's chest while it looks at enemies metres away, and a 50 cm cap cut his whole
             * front off (the PS2 shows his chest and mouth there). What still crosses is clipped (near_clip.h).
             * Channel 12 is a vertical angle (the PS2's FUN_001ac750: Y scale 1/tan of half the angle, and the
             * screen height cancels). Drawn raw across these 272 lines the picture is wider than the PS2 stills,
             * so a cut uses the 326-line fit (demo_screen_fov) [stand-in]. Test line "rawfov 1" passes the decoded
             * angle. The 16:9 screen keeps that vertical angle and shows more to the sides. The cinema bars are
             * drawn later. */
            float dx = camera->tx - camera->x, dy = camera->ty - camera->y, dz = camera->tz - camera->z;
            float near = sqrtf(dx * dx + dy * dy + dz * dz) * 0.33f;
            float use = demo_raw_fov ? fov : demo_screen_fov(fov);
            if (near < 4.0f) near = 4.0f;
            if (near > 25.0f) near = 25.0f;
            demo_view_near = near;   /* post_fx's depth bands */
            sceGumPerspective(use, (float)SCR_WIDTH / (float)SCR_HEIGHT, near, 60000.0f);
        }
        else if (stage_loaded()) sceGumPerspective(fov, (float)SCR_WIDTH / (float)SCR_HEIGHT, 25.0f, 16000.0f);
        else sceGumPerspective(fov, (float)SCR_WIDTH / (float)SCR_HEIGHT, 10.0f, 6000.0f);
    }
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    {
        ScePspFVector3 eye = {camera->x, camera->y, camera->z};
        ScePspFVector3 target = {camera->tx, camera->ty, camera->tz};
        ScePspFVector3 up = {0.0f, 1.0f, 0.0f};
        if (cmp_camat_on) {   /* tests: "camat x y z tx ty tz", a fixed view */
            eye.x = cmp_camat[0]; eye.y = cmp_camat[1]; eye.z = cmp_camat[2];
            target.x = cmp_camat[3]; target.y = cmp_camat[4]; target.z = cmp_camat[5];
        }
        /* The game's camera roll (rail points, pan cameras: FUN_00131990 turns the view about its axis). */
        if (camera->roll != 0.0f) sceGumRotateZ(camera->roll);
        sceGumLookAt(&eye, &target, &up);
        {   /* The listener for placed sounds (sfx.c): the eye [inferred: the game's is the vector at 0x5af840]. */
            float at[3] = {eye.x, eye.y, eye.z}, to[3] = {target.x, target.y, target.z};
            sfx_listener(at, to);
        }
        {
            /* The camera's own up in the world (the view is Rz(roll) x LookAt: sin(roll) right + cos(roll) up), for
             * the P effects that face it (pfx.c, FUN_001b2dc0 builds them from the camera's eye, target and up). */
            float f[3] = {target.x - eye.x, target.y - eye.y, target.z - eye.z}, r[3], u[3], l;
            l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
            if (l > 1e-3f) {
                int k;
                for (k = 0; k < 3; ++k) f[k] /= l;
                r[0] = -f[2]; r[1] = 0.0f; r[2] = f[0];   /* f x (0, 1, 0) */
                l = sqrtf(r[0] * r[0] + r[2] * r[2]);
                if (l > 1e-4f) {
                    float cs = cosf(camera->roll), sn = sinf(camera->roll), cu[3];
                    r[0] /= l; r[2] /= l;
                    u[0] = r[1] * f[2] - r[2] * f[1]; u[1] = r[2] * f[0] - r[0] * f[2]; u[2] = r[0] * f[1] - r[1] * f[0];
                    for (k = 0; k < 3; ++k) cu[k] = sn * r[k] + cs * u[k];
                    pfx_set_camera_up(cu);
                }
            }
        }
    }
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    if (demo_active()) {   /* a cutscene: its stage and its own cast only (demo.c) */
        sceGuDisable(GU_TEXTURE_2D);
        sceGuDisable(GU_LIGHTING);
        sceGuDisable(GU_ALPHA_TEST);
        { extern int near_cull_on; stage_set_near_cull(near_cull_on); }   /* the PS2 drops stage triangles reaching behind the near plane (near_clip.h) */
        if (stage_loaded()) stage_draw();
        stage_set_near_cull(0);
        demo_draw();
        {
            float eye[3] = {camera->x, camera->y, camera->z};
            nfx_draw(eye);   /* the cutscene's effects (demo.c) */
        }
        goto scene_done;
    }

    /* Floor and grid don't write depth: no z-fighting between them, and
     * Dante (drawn after) always wins over the floor plane. */
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_ALPHA_TEST);
    if (stage_loaded()) {
        unsigned int stage_t0 = sceKernelGetSystemTimeLow();
        if (!bench_no_stage) stage_draw();
        perf_stage_us = sceKernelGetSystemTimeLow() - stage_t0;
        mission_gimmicks_draw();
    {
        /* The real game's soft shadow: on the floor under him, fading as he rises. */
        float floor_y;
        if (stage_loaded() && stage_floor(player->x, player->y + 60.0f, player->z, 0.0f, &floor_y)) {
            float h = player->y - floor_y, k = 1.0f - h / 500.0f;
            float shown;
            if (stage_shown_floor(player->x, floor_y, player->z, &shown)) floor_y = shown;   /* on what's drawn */
            /* The game's own hulls (shadow.c), his round one without them or with "blobshadow 1" (tests). */
            if (k > 0.0f && (blob_shadow || !dante_shadow_draw(player, &pose, (const float (*)[3])dmc3_bone_rest, floor_y, (unsigned int)(128.0f * k))))
                fx_draw_shadow(player->x, floor_y, player->z, 42.0f, (unsigned int)(170.0f * k));
        }
    }
        enemy_draw_shadows();   /* every enemy and boss gets the same soft shadow */
        sceGuDisable(GU_TEXTURE_2D);
    } else {
        sceGuDepthMask(GU_TRUE);
        sceGumDrawArray(GU_TRIANGLES, COLOR_VTYPE, FLOOR_VERTEX_COUNT, 0, floor_vertices);
        sceGumDrawArray(GU_LINES, COLOR_VTYPE, GRID_VERTEX_COUNT, 0, grid_vertices);
        sceGuDepthMask(GU_FALSE);
    }

    sceGumLoadIdentity();
    {
        ScePspFVector3 position = {player->x, player->y, player->z};
        sceGumTranslate(&position);
        sceGumRotateY(player->yaw + MODEL_YAW_OFFSET);
        if (player->lean != 0.0f) sceGumRotateZ(player->lean);   /* the run's lean into a turn (player+0x88) */
    }
    {
        /* A camera close to Dante (against a wall, a cutscene's over-the-shoulder): the near plane's crossing
         * triangles are redrawn clipped (near_clip.h). His bounds: 1.2 m around his middle, in his own space. */
        static const float centre[3] = {0.0f, 95.0f, 0.0f};
        near_clip_begin();
        player_near = near_clip_sphere(centre, 120.0f);
    }
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_LIGHTING);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuTexMode(GU_PSM_T8, 0, 0, 1);     /* character textures are 8-bit, swizzled at load */
    if (player->quicksilver) {
        /* Dante stays dark against the pale negative of everything else. */
        sceGumPushMatrix();
        enemy_draw();
        sceGumPopMatrix();
        fx_screen_negative();
        sceGuDisable(GU_LIGHTING);
        sceGuColor(0xff282830u);
    }
    if (vergil_mode && (player->devil || new_vergil_hidden(&main_vp))) {
        /* Vergil mode in Devil Trigger: the partner's DT body, after the enemies (below) */
    } else if (player->devil && !vergil_mode && player->melee_weapon < DMC3_DEVIL_COUNT && devil_ready(player->melee_weapon)) {
        const DevilModel *m = &dmc3_devils[player->melee_weapon];
        const DevilRuntime *r = devil_ready(player->melee_weapon);
        if (player_near) player_near = near_clip_prepare(r->vertices, m->vertex_count);
        for (i = 0; i < m->object_count; ++i) {
            const Dmc3ModelObject *object = &m->objects[i];
            if ((int)object->texture != bound_texture) {
                const Dmc3Texture *t = &m->textures[object->texture];
                bound_texture = (int)object->texture;
                t8_bind(t->width, t->height, r->textures[bound_texture]);
                sceGuTexFlush();
            }
            sceGumDrawArray(GU_TRIANGLES, MODEL_VTYPE, (int)object->index_count, r->indices + object->index_start, r->vertices);
            if (player_near) near_clip_draw(r->vertices, r->indices + object->index_start, (int)object->index_count, MODEL_VTYPE & ~GU_INDEX_16BIT);
        }
    } else {
    int near_model = player_near && near_clip_prepare(model_vertices, body_vertex_count);
    for (i = 0; i < body_object_count; ++i) {
        const Dmc3ModelObject *object = &body_objects[i];
        if ((int)object->texture != bound_texture) {
            const Dmc3Texture *t = &body_textures[object->texture];
            bound_texture = (int)object->texture;
            t8_bind(t->width, t->height, model_textures[bound_texture]);
            sceGuTexFlush();
        }
        sceGumDrawArray(GU_TRIANGLES, MODEL_VTYPE, (int)object->index_count,
                        model_indices + object->index_start, model_vertices);
        if (near_model) near_clip_draw(model_vertices, model_indices + object->index_start, (int)object->index_count, MODEL_VTYPE & ~GU_INDEX_16BIT);
    }
    {
        const CoatVertex *coat = coat_skin(player);
        const unsigned short *coat_idx = coat_indices();
        int near_coat = player_near;   /* the coat (small) isn't cached: near_clip_draw takes its depths itself */
        for (i = 0; i < coat_object_count(); ++i) {
            unsigned int start, count, texture;
            coat_object(i, &start, &count, &texture);
            if ((int)texture != bound_texture) {
                const Dmc3Texture *t = &body_textures[texture];
                bound_texture = (int)texture;
                t8_bind(t->width, t->height, model_textures[bound_texture]);
                sceGuTexFlush();
            }
            sceGumDrawArray(GU_TRIANGLES, MODEL_VTYPE, (int)count, coat_idx + start, coat);
            if (near_coat) near_clip_draw(coat, coat_idx + start, (int)count, MODEL_VTYPE & ~GU_INDEX_16BIT);
        }
    }
    }
    bound_texture = -1;
    if (player->doppelganger && !player->devil && !vergil_mode) {
        /* His shadow: the same skinned body half a second behind him, dark and see-through.
         * It costs no CPU; it doesn't play its own delayed moves as the real one does. */
        ScePspFVector3 at = {doppel_trail[doppel_head][0], doppel_trail[doppel_head][1], doppel_trail[doppel_head][2]};
        sceGumPushMatrix();
        sceGumLoadIdentity();
        sceGumTranslate(&at);
        sceGumRotateY(doppel_trail[doppel_head][3] + MODEL_YAW_OFFSET);
        sceGuDisable(GU_LIGHTING);
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0x90909090u, 0x70707070u);
        sceGuColor(0xff301818u);
        sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGB);
        t8_bind(body_textures[0].width, body_textures[0].height, model_textures[0]);
        sceGuTexFlush();
        sceGumDrawArray(GU_TRIANGLES, MODEL_VTYPE, body_index_count, model_indices, model_vertices);
        sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
        sceGuDisable(GU_BLEND);
        sceGuEnable(GU_LIGHTING);
        sceGuColor(0xffffffffu);
        sceGumPopMatrix();
    }
    if (!vergil_mode) draw_weapons(player);
    bound_texture = -1;
    if (player->quicksilver) {
        sceGuEnable(GU_LIGHTING);
        sceGuColor(0xffffffffu);
    } else {
        enemy_draw();
    }
    if (vergil_mode && !new_vergil_hidden(&main_vp)) {   /* his body above (his pack); Yamato and its scabbard here */
        VergilSwordPlace sword;
        new_vergil_sword(&main_vp, &sword);
        vergil_partner_sword_only = !sword.devil;
        vergil_partner_weapon = main_vp.weapon;
        vergil_partner_attacking = main_vp.action != 0;
        vergil_boss_draw_partner((const float (*)[3][3])pose.world_rot, (const float (*)[3])pose.world_pos,
                                 player->x, player->y, player->z, player->yaw + MODEL_YAW_OFFSET, &sword);
    }
    vergil_partner_weapon = 0;
    if (partner_on && !vergil_player_hidden(&partner_vp)) {
        VergilSwordPlace sword;
        vergil_player_sword(&partner_vp, &sword);
        vergil_boss_draw_partner((const float (*)[3][3])partner_pose.world_rot, (const float (*)[3])partner_pose.world_pos,
                                 partner.x, partner.y, partner.z, partner.yaw + MODEL_YAW_OFFSET, &sword);
    }
    {
        float eye[3] = {camera->x, camera->y, camera->z};
        nfx_draw(eye);   /* the PS2's own effects: orbs, Cerberus's ice */
        fx_draw(eye);
    }
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);   /* HUD font and floor are linear */
    if (show_bones) draw_bones();

    sceGuDisable(GU_FOG);   /* the 2D pass isn't fogged */
    if (!anim.viewer && !(mission_mode && camera_event_on())) {   /* a cut is up: no HUD (FUN_00195cf0's elements off) */
        if (credits_fight_active()) credits_fight_draw();   /* the ending flag: the counter in place of the cockpit */
        else hud_draw(player);
        if (!debug_open && !pause_active) bp_draw();
        if (!credits_fight_active()) {
            float hp, maximum;
            if (enemy_boss_health(&hp, &maximum)) hud_draw_boss(enemy_boss_name(), hp, maximum);
            else hud_draw_boss(NULL, 0, 0);
        }
        if (mission_mode && menu_loaded() && !credits_fight_active()) {
            /* The Red Orbs held, top right: brighter for a moment when one's collected. */
            char text[24];
            float since = orbs_since_collected(), k = since < 2.0f ? 1.0f : since < 3.0f ? 3.0f - since : 0.0f;
            unsigned int alpha = (unsigned int)(150.0f + 105.0f * k);
            snprintf(text, sizeof(text), "%d", shop_state.red_orbs);
            menu_font_draw(SCR_WIDTH - 10 - menu_font_width(20.0f, text), 24.0f, 20.0f, text, alpha << 24 | 0x3c3cffu);
            sceGuDisable(GU_BLEND);
        }
        if (options_lock_on_display) draw_lock_on_reticle(player, camera);
    }
scene_done:
    if (!demo_active()) {
        draw_hud(hud);
        if (mission_mode) {   /* an event script's screen fade (404's hourglass, mission19.c) */
            unsigned int fade = m19_fade();
            if (fade) fx_screen_tint(fade);
        }
    } else {
        sceGuDisable(GU_FOG);   /* bars, fade and subtitles are 2D; the demo path skips the disable above */
        /* The cutscene's subtitle: its height from the PS2's 448 lines, centred (the PS2's x was set for its own font). */
        int sx, sy, size;
        const char *line = options_subtitles ? demo_subtitle(&sx, &sy, &size) : NULL;
        unsigned int fade = demo_fade();
        post_fx_ids_end();
        {   /* ScrEfc blur and glow over the 3D (post_fx.c) */
            PostFx fx;
            if (demo_post_fx(&fx, demo_view_near, 60000.0f)) post_fx_draw(frame_draw_buffer, &fx);
        }
        demo_letterbox();                 /* the cinema bars, under the fade and the subtitles */
        if (fade) fx_screen_tint(fade);   /* the Fade track */
        if (line) {
            float h = (float)size * (float)SCR_HEIGHT / 448.0f * 1.5f, y = (float)sy * (float)SCR_HEIGHT / 448.0f - h * 0.3f;
            char row[112];
            const char *p = line;
            float widest = 0.0f, x0, bottom;
            int lines = 0;
            /* As the PS2 lays it out: the block centred on its widest line (its x is (640 - that width) / 2 in the
             * PS2's font), every line starting at that x. Measured in this font, so the block keeps its shape. */
            while (*p) {
                int n = 0;
                float w;
                while (p[n] && p[n] != '\n' && n < 111) { row[n] = p[n]; ++n; }
                row[n] = 0;
                w = menu_font_width(h, row);
                if (w > widest) widest = w;
                ++lines;
                p += n;
                if (*p == '\n') ++p;
            }
            /* The PS2's widest line spans 640 - 2x. Size this font so it spans the same, then start at x. */
            x0 = (float)sx * (float)SCR_WIDTH / 640.0f;
            if (widest > 0.0f && sx > 0 && sx < 320) {
                float scale = ((float)SCR_WIDTH - 2.0f * x0) / widest;
                if (scale > 2.0f) scale = 2.0f;
                if (scale < 0.75f) scale = 0.75f;
                h *= scale;
                widest *= scale;
            }
            x0 = (SCR_WIDTH - widest) * 0.5f;
            /* The larger font grows down from the PS2's y: keep its last line on the screen. */
            bottom = y + (float)(lines - 1) * h * 1.15f + h * 0.85f;
            if (bottom > (float)SCR_HEIGHT - 3.0f) y -= bottom - ((float)SCR_HEIGHT - 3.0f);
            p = line;
            while (*p) {
                int n = 0;
                while (p[n] && p[n] != '\n' && n < 111) { row[n] = p[n]; ++n; }
                row[n] = 0;
                menu_font_draw(x0 + 1.0f, y + 1.0f, h, row, 0xc0000000u);
                menu_font_draw(x0, y, h, row, 0xffffffffu);
                y += h * 1.15f;
                p += n;
                if (*p == '\n') ++p;
            }
            sceGuDisable(GU_BLEND);
        }
        draw_fps();   /* over the bars: a cutscene's cost shows too */
    }
    if (player->weapon_wheel) draw_weapon_wheel(player);
    if (gameover_active()) gameover_draw();
    if (debug_open) draw_debug_menu(anim.viewer);
    if (pause_active) pause_draw();
    if (door_prompt_time > 0.0f && !pause_active && !debug_open) door_prompt_draw();
    if (mission_mode && !pause_active && !debug_open && !gameover_active()) caption_draw();
    sceGuFinish();
    {
        unsigned int t = sceKernelGetSystemTimeLow();
        perf_draw_us = t - perf_render_start;
        sceGuSync(0, 0);
        perf_gpu_us = sceKernelGetSystemTimeLow() - t;
        /* The FPS line's frame time: the CPU's (the frame's update and its display list, to sceGuFinish) and the
         * GE's (from the finished list to sceGuSync returning). */
        frame_cpu_us = t - frame_begin_us;
        frame_ge_us = perf_gpu_us;
        {   /* BOOT_LOG.TXT: a frame that took over 100 ms (from the last one's end), and the cutscenes' CPU / GE share */
            /* One line a second at most, summing that second's slow frames: written per frame, the log's own write to
             * the Memory Stick (an open, an append and a close) made the next frame slow too. Each line has the file
             * calls' time over that second, the game's thread's and the others' (dpack.c io_frame_take). */
            static unsigned int last_end, logged, since, slow, worst, worst_cpu, worst_ge, frames_seen;
            unsigned int now = sceKernelGetSystemTimeLow(), wall = last_end ? now - last_end : 0;
            if (!since) since = now;
            ++frames_seen;
            if (wall > 100000u) {
                ++slow;
                if (wall > worst) { worst = wall; worst_cpu = frame_cpu_us; worst_ge = frame_ge_us; }
            }
            if (now - since >= 1000000u) {
                unsigned int io_main_us, io_other_us, opens, reads;
                io_frame_take(&io_main_us, &io_other_us, &opens, &reads);
                if (slow && logged < 300u) {
                    ++logged;
                    boot_log("slow frames: %u of %u in %u ms, worst %u ms (cpu %u, ge %u); files: game %u ms, others %u ms, "
                             "%u opens, %u reads/seeks%s", slow, frames_seen, (now - since) / 1000u, worst / 1000u,
                             worst_cpu / 1000u, worst_ge / 1000u, io_main_us / 1000u, io_other_us / 1000u, opens, reads,
                             demo_active() ? " in a cutscene" : "");
                }
                since = now; slow = worst = frames_seen = 0;
            }
            if (demo_active()) demo_perf_add(frame_cpu_us, frame_ge_us);
            last_end = now;
        }
    }
}

/* Copies the finished draw buffer into RAM with a GE block transfer (PPSSPP
 * reads the real GPU framebuffer back for this; plain CPU reads of VRAM see
 * stale memory under its hardware renderer) and saves it as a BMP. */
static void capture_frame(void *draw_buffer, const char *name) {
    const unsigned int bytes = FRAMEBUFFER_BYTES;
    if (!capture_buffer) return;
    sceKernelDcacheWritebackInvalidateRange(capture_buffer, bytes);
    sceGuStart(GU_DIRECT, display_list);
    sceGuCopyImage(GU_PSM_8888, 0, 0, SCR_WIDTH, SCR_HEIGHT, BUF_WIDTH,
                   (void *)((unsigned int)sceGeEdramGetAddr() + (unsigned int)draw_buffer),
                   0, 0, BUF_WIDTH, capture_buffer);
    sceGuTexSync();
    sceGuFinish();
    sceGuSync(0, 0);
    sceKernelDcacheInvalidateRange(capture_buffer, bytes);
    save_bmp(name, capture_buffer);
}

/* ---- Input -------------------------------------------------------------- */

static float stick_axis(unsigned char raw) {
    float value = ((float)raw - 128.0f) / STICK_TILT_SCALE;
    return value > 1.0f ? 1.0f : (value < -1.0f ? -1.0f : value);
}

static void read_pad(PlayerInput *input, unsigned int *previous_buttons, int *previous_l) {
    SceCtrlData pad;
    unsigned int pressed;
    sceCtrlPeekBufferPositive(&pad, 1);
    {   /* tests: with PAD_LOG.TXT in the game's folder, the pad each play frame (ms since the first, buttons, stick),
         * so a real player's run can be played again on the port and the PS2 (tools/ref_compare.py) */
        static FILE *pad_log;
        static int pad_log_state, pad_log_lines;
        static unsigned int pad_log_t0;
        if (!pad_log_state) {
            char path[320];
            pad_log_state = 2;
            if (game_file_exists("PAD_LOG.TXT")) {
                path_in_game_dir(path, sizeof path, "PAD_LOG.TXT");
                if ((pad_log = fopen(path, "w"))) { pad_log_state = 1; pad_log_t0 = sceKernelGetSystemTimeLow(); fprintf(pad_log, "ms buttons lx ly\n"); }
            }
        }
        if (pad_log_state == 1) {
            fprintf(pad_log, "%u %08x %u %u\n", (sceKernelGetSystemTimeLow() - pad_log_t0) / 1000u, pad.Buttons, pad.Lx, pad.Ly);
            if (++pad_log_lines % 120 == 0) fflush(pad_log);
        }
    }
    pressed = pad.Buttons & ~*previous_buttons;
    *previous_buttons = pad.Buttons;
    debug_pressed = pressed;
    debug_held = pad.Buttons;
    pressed = options_gameplay_buttons(pressed);
    pad.Buttons = options_gameplay_buttons(pad.Buttons);
    memset(input, 0, sizeof(*input));
    input->stick_x = stick_axis(pad.Lx);
    input->stick_y = -stick_axis(pad.Ly);
    /* Radial dead zone at the game's own neutral threshold, unscaled above it,
     * so tilt stays in the units of the walk / run thresholds. */
    if (sqrtf(input->stick_x * input->stick_x + input->stick_y * input->stick_y) * STICK_TILT_SCALE < STICK_TILT_NEUTRAL)
        input->stick_x = input->stick_y = 0.0f;
    input->style = -1;
    if (pressed & PSP_CTRL_UP) input->style = (pad.Buttons & PSP_CTRL_LTRIGGER) ? STYLE_QUICKSILVER : STYLE_TRICKSTER;
    if (pressed & PSP_CTRL_DOWN) input->style = (pad.Buttons & PSP_CTRL_LTRIGGER) ? STYLE_DOPPELGANGER : STYLE_ROYALGUARD;
    if (pressed & PSP_CTRL_LEFT) input->style = STYLE_SWORDMASTER;
    if (pressed & PSP_CTRL_RIGHT) input->style = STYLE_GUNSLINGER;
    input->lock_on = (pad.Buttons & PSP_CTRL_RTRIGGER) != 0;
    input->weapon_wheel = (pad.Buttons & PSP_CTRL_LTRIGGER) != 0;
    input->melee = (pressed & PSP_CTRL_TRIANGLE) != 0;
    input->gun = (pressed & PSP_CTRL_SQUARE) != 0;
    input->gun_held = (pad.Buttons & PSP_CTRL_SQUARE) != 0;
    /* L tap cycles melee weapons; L + square cycles guns instead of firing. */
    {
        static int l_used;
        if (pad.Buttons & PSP_CTRL_LTRIGGER) {
            if (input->gun) { input->next_gun = 1; input->gun = 0; l_used = 1; }
            /* L + R together: Devil Trigger. */
            if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER) && (pad.Buttons & PSP_CTRL_RTRIGGER)) { input->devil = 1; l_used = 1; }
            input->gun_held = 0;
            if (input->stick_x != 0.0f || input->stick_y != 0.0f) l_used = 1;  /* picked on the wheel */
        } else if (*previous_l) {
            if (!l_used) input->next_melee = 1;
            l_used = 0;
        }
        *previous_l = (pad.Buttons & PSP_CTRL_LTRIGGER) != 0;
    }
    input->style_action = (pressed & PSP_CTRL_CIRCLE) != 0;
    input->style_held = (pad.Buttons & PSP_CTRL_CIRCLE) != 0;
    input->melee_held = (pad.Buttons & PSP_CTRL_TRIANGLE) != 0;
    input->jump = (pressed & PSP_CTRL_CROSS) != 0;
    input->jump_held = (pad.Buttons & PSP_CTRL_CROSS) != 0;
    input->taunt = (pressed & PSP_CTRL_SELECT) != 0;
}

/* Scripted input for the automated test (240 frames). */
#define AUTOTEST_FRAMES 2960
#define MOVE_TEST_START 2210
static void scripted_pad(int frame, PlayerInput *input) {
    memset(input, 0, sizeof(*input));
    input->style = -1;
    if (frame >= 30 && frame < 120) input->stick_y = 1.0f;          /* run away */
    else if (frame >= 120 && frame < 200) input->stick_x = 1.0f;    /* run right */
    else if (frame >= 200 && frame < 240) input->stick_y = 1.0f;
    if (frame == 50) input->style = STYLE_GUNSLINGER;
    if (frame == 180) input->snap_camera = 1;                       /* SELECT */
    if (frame == 205) input->jump = 1;
    /* Movement check, in the open street: run sideways so the camera swings,
     * pull straight back and back-left without passing through neutral (the
     * stick has to keep meaning its on-screen direction), then partial tilt
     * (walk), full tilt (run), and lock-on with the stick held sideways. */
    if (frame >= MOVE_TEST_START && frame < 2300) input->stick_x = 1.0f;
    else if (frame >= 2300 && frame < 2380) input->stick_y = -1.0f;
    else if (frame >= 2380 && frame < 2440) { input->stick_x = -0.7f; input->stick_y = -0.7f; }
    else if (frame >= 2460 && frame < 2500) input->stick_y = 0.6f;
    else if (frame >= 2500 && frame < 2540) input->stick_y = 1.0f;
    else if (frame >= 2550 && frame < 2610) { input->stick_x = 1.0f; input->lock_on = 1; }
    /* Weapon wheel: open it and push the stick right, which is Cerberus' slot. */
    if (frame >= 2615 && frame < 2645) input->weapon_wheel = 1;
    if (frame >= 2620 && frame < 2640) input->stick_x = 1.0f;
    if (frame == 2630) input->next_gun = 1;
    /* Guns: two quick Ebony & Ivory shots at the dummy, then the shotgun with
     * lock-on, then Kalina Ann's flying rocket. */
    if (frame == 2665 || frame == 2674) input->gun = 1;
    if (frame >= 2700 && frame < 2705) input->lock_on = 1;
    if (frame == 2702) input->gun = 1;
    if (frame == 2860) input->gun = 1;
    /* Ebony & Ivory while walking forward, with no lock-on. */
    if (frame >= 2920 && frame < 2950) input->stick_y = 1.0f;
    if (frame == 2925 || frame == 2934 || frame == 2943) input->gun = 1;
}

/* Combat autotest: combo I by tapping (262-470), then SELECT so "forward"
 * matches Dante's facing, then Stinger (R + forward + triangle). */
static void scripted_combat(int frame, PlayerInput *input) {
    if (frame == 250) input->reset = 1;                                  /* back to the room centre */
    if (frame == 262 || frame == 272 || frame == 300) input->melee = 1;   /* triangle x3 */
    if (frame == 480) input->snap_camera = 1;
    if (frame >= 515 && frame < 560) input->lock_on = 1;
    if (frame >= 515 && frame < 520) input->stick_y = 1.0f;
    if (frame == 517) input->melee = 1;
    /* Swordmaster: switch style (d-pad left), Prop -> Shredder by mashing
     * circle, then R + back + circle (Dance Macabre). */
    if (frame == 610) input->style = STYLE_SWORDMASTER;
    /* (Stinger ends at ~640.) */
    if (frame >= 660 && frame < 780 && (frame - 660) % 8 == 0) input->style_action = 1;
    if (frame >= 900 && frame < 940) input->lock_on = 1;
    if (frame >= 900 && frame < 906) input->stick_y = -1.0f;
    if (frame == 903) input->style_action = 1;
    /* Trickster (d-pad up): Dash, then jump + Air Hike. Royalguard (d-pad
     * down): hold circle to block. */
    if (frame == 1025) input->reset = 1;                 /* (Dance Macabre is over by then) */
    if (frame == 1028) input->style = STYLE_TRICKSTER;
    if (frame == 1032) input->style_action = 1;
    if (frame == 1100) input->jump = 1;
    if (frame == 1125) input->jump = 1;
    if (frame == 1220) input->style = STYLE_ROYALGUARD;
    if (frame == 1230) input->style_action = 1;
    if (frame >= 1230 && frame < 1330) input->style_held = 1;
    /* Training dummy (placed 180 cm ahead at 1340): lock on, combo I, High
     * Time, then a roll. */
    if (frame >= 1345 && frame < 1790) input->lock_on = 1;
    if (frame == 1350 || frame == 1360 || frame == 1388) input->melee = 1;   /* (combo I ends ~1560) */
    if (frame >= 1590 && frame < 1596) input->stick_y = -1.0f;
    if (frame == 1593) input->melee = 1;                    /* High Time */
    if (frame >= 1730 && frame < 1736) input->stick_x = 1.0f;
    if (frame == 1733) input->jump = 1;                     /* roll */
    /* Trickster (real GDATA 43 data): three chained dashes (a fourth is
     * refused), Sky Star off a jump, then Air Trick onto the dummy (the stick
     * is aimed at it in main). */
    if (frame == 1805) input->style = STYLE_TRICKSTER;
    if (frame == 1810 || frame == 1840 || frame == 1870 || frame == 1900) input->style_action = 1;
    if (frame == 1990) input->jump = 1;
    if (frame == 2005) input->style_action = 1;
    if (frame >= 2080 && frame < 2150) input->lock_on = 1;
    if (frame == 2093) input->style_action = 1;
}

/* Demo for RECORD.TXT: run, then the Rebellion set -- Combo I, Combo II
 * into a mashed Million Stab and the finisher, Stinger, High Time, and a
 * jump into Aerial Rave. Camera starts at a three-quarter angle. */
#define RECORD_FRAMES 1450
static void record_pad(int frame, PlayerInput *input) {
    memset(input, 0, sizeof(*input));
    input->style = -1;
    if (frame >= 20 && frame < 80) input->stick_y = 1.0f;
    if (frame == 95 || frame == 105 || frame == 133) input->melee = 1;        /* Combo I */
    if (frame == 320 || frame == 355) input->melee = 1;   /* Combo II: tap, pause (gate 1 opens at frame 29), tap */
    if (frame >= 420 && frame < 640 && (frame - 420) % 6 == 0) input->melee = 1; /* mash: Million Stab */
    if (frame >= 1000 && frame < 1050) input->lock_on = 1;                   /* Stinger */
    if (frame >= 1000 && frame < 1006) input->stick_y = 1.0f;
    if (frame == 1003) input->melee = 1;
    if (frame >= 1150 && frame < 1200) input->lock_on = 1;                   /* High Time */
    if (frame >= 1150 && frame < 1156) input->stick_y = -1.0f;
    if (frame == 1153) input->melee = 1;
    if (frame == 1260) input->jump = 1;                                      /* Helm Breaker (TRI in the air) */
    if (frame == 1275) input->melee = 1;
}

/* Motion tour for RECORD.TXT "motions": every MOT played once in the viewer
 * (capped at 150 frames each, 20-frame minimum). Returns 0 when done. */
#define TOUR_MAX_FRAMES 150
static int tour_motion = 0, tour_frame = 0;
static int tour_step(void) {
    const Motion *m = motion_get(tour_motion);
    int length = (int)(m->end_frame + 1.0f);
    if (length > TOUR_MAX_FRAMES) length = TOUR_MAX_FRAMES;
    if (length < 20) length = 20;
    if (++tour_frame >= length) {
        tour_frame = 0;
        if (++tour_motion >= motion_count()) return 0;
        anim.viewer_motion = tour_motion;
        anim.viewer_frame = 0.0f;
    }
    return 1;
}

/* Scripted lock-on directions: +1 toward the target (or Dante's facing with
 * none), -1 away. Lock-on commands read the stick relative to the target, so
 * demos set pad_aim instead of a fixed camera-relative stick. */
static int pad_aim;
static void aim_stick(PlayerInput *input, const Player *player, int sign) {
    float dir = player->has_target ? atan2f(player->target_x - player->x, player->target_z - player->z) : player->yaw;
    float wx = sinf(dir) * (float)sign, wz = cosf(dir) * (float)sign;
    float cy = player->camera_yaw;
    input->stick_y = wx * sinf(cy) + wz * cosf(cy);      /* camera forward */
    input->stick_x = wx * -cosf(cy) + wz * sinf(cy);     /* camera right */
}

/* Swordmaster demo for RECORD.TXT "swordmaster". */
#define SM_RECORD_FRAMES 1100
static void sm_record_pad(int frame, PlayerInput *input) {
    memset(input, 0, sizeof(*input));
    input->style = frame == 5 ? STYLE_SWORDMASTER : -1;
    if (frame >= 30 && frame < 150 && (frame - 30) % 8 == 0) input->style_action = 1;  /* Prop -> Shredder */
    if (frame >= 255 && frame < 300) input->lock_on = 1;                                /* Dance Macabre: */
    if (frame >= 255 && frame < 261) pad_aim = -1;                                       /* R + back + CIR */
    if (frame == 258) input->style_action = 1;
    if (frame >= 300 && frame < 600 && (frame - 300) % 10 == 0) input->style_action = 1; /* steps, stabs -> Crazy Dance */
    if (frame >= 700 && frame < 740) input->lock_on = 1;                                /* Sword Pierce: */
    if (frame >= 700 && frame < 706) pad_aim = 1;                                        /* R + fwd + CIR */
    if (frame == 703) input->style_action = 1;
    if (frame == 790) input->jump = 1;                                                  /* Aerial Rave: */
    if (frame == 805 || frame == 825 || frame == 845 || frame == 865) input->style_action = 1; /* CIR x4 */
    if (frame == 930) input->jump = 1;                                                  /* Helm Breaker */
    if (frame == 945) input->melee = 1;
}

/* Trickster / Royalguard demo for RECORD.TXT "styles" (on the st001 street). */
#define STYLES_RECORD_FRAMES 900
static void styles_record_pad(int frame, PlayerInput *input) {
    memset(input, 0, sizeof(*input));
    input->style = frame == 5 ? STYLE_TRICKSTER : frame == 560 ? STYLE_ROYALGUARD : -1;
    if (frame >= 28 && frame < 34) input->stick_y = 1.0f;
    if (frame == 30) input->style_action = 1;                     /* Dash */
    if (frame == 130 || frame == 152) input->jump = 1;            /* jump, Air Hike */
    if (frame >= 170 && frame < 176) input->stick_y = 1.0f;
    if (frame == 172) input->style_action = 1;                    /* Sky Star */
    if (frame >= 300 && frame < 440) input->stick_y = 1.0f;       /* run into the rubble */
    if (frame == 430) input->style_action = 1;                    /* Wall Hike */
    if (frame >= 590 && frame < 700) input->style_held = 1;       /* Royal Block */
    if (frame == 590) input->style_action = 1;
    if (frame == 760) input->jump = 1;
    if (frame == 785) input->style_action = 1;                    /* Air Royal Block */
    if (frame >= 785 && frame < 850) input->style_held = 1;
}

/* Jump demo for RECORD.TXT "jumps": standing jump, running jump, jump + Air Hike. */
#define JUMPS_RECORD_FRAMES 520
static void jumps_record_pad(int frame, PlayerInput *input) {
    memset(input, 0, sizeof(*input));
    input->style = -1;
    if (frame == 30) input->jump = 1;                              /* standing jump */
    if (frame >= 150 && frame < 260) input->stick_y = 1.0f;        /* run ... */
    if (frame == 185) input->jump = 1;                             /* ... running jump */
    if (frame == 330) input->jump = 1;                             /* jump ... */
    if (frame == 352) input->jump = 1;                             /* ... Air Hike (Trickster) */
}

/* Training-dummy demo for RECORD.TXT "dummy" (Dante starts 2 m from it). */
#define DUMMY_RECORD_FRAMES 1300
static void dummy_record_pad(int frame, PlayerInput *input) {
    memset(input, 0, sizeof(*input));
    input->style = -1;
    input->lock_on = frame >= 10 && frame < 1250;
    if (frame == 20 || frame == 30 || frame == 58) input->melee = 1;          /* Combo I */
    if (frame >= 247 && frame < 253) input->stick_y = -1.0f;
    if (frame == 250) input->melee = 1;                                       /* High Time */
    if (frame == 274) input->jump = 1;                                        /* jump-cancel, follow it up */
    if (frame == 290 || frame == 308 || frame == 326) input->melee = 1;       /* Aerial Rave juggle */
    if (frame >= 467 && frame < 473) input->stick_y = 1.0f;
    if (frame == 470) input->melee = 1;                                       /* Stinger */
    if (frame >= 597 && frame < 603) input->stick_x = 1.0f;
    if (frame == 600) input->jump = 1;                                        /* roll right */
    if (frame >= 677 && frame < 683) input->stick_x = -1.0f;
    if (frame == 680) input->jump = 1;                                        /* roll left */
    if (frame >= 757 && frame < 763) input->stick_y = -1.0f;
    if (frame == 760) input->jump = 1;                                        /* backflip */
    if (frame == 880 || frame == 905 || frame == 935) input->melee = 1;       /* Combo II */
    if (frame >= 980 && frame < 1110 && (frame - 980) % 6 == 0) input->melee = 1; /* Million Stab */
}

/* MEMORY.TXT, written at every boot: what the real hardware has left once
 * everything is loaded, for sizing the rest of the moveset. The largest block
 * is found by allocating (and touching) it, not computed. */
static void heap_probe(size_t *total_out, size_t *largest_out) {
    size_t step = 16u * 1024u * 1024u, total = 0, largest = 0;
    void *blocks[64];
    int count = 0, i;
    while (step >= 64u * 1024u && count < 64) {
        void *p = malloc(step);
        if (p) {
            memset(p, 0, 4096);
            memset((char *)p + step - 4096, 0, 4096);
            blocks[count++] = p;
            total += step;
            if (step > largest) largest = step;
        } else {
            step /= 2u;
        }
    }
    for (i = 0; i < count; ++i) free(blocks[i]);
    *total_out = total; *largest_out = largest;
}
static void write_memory_report(unsigned int boot_us, int motions_loaded) {
    char path[320];
    FILE *f;
    size_t total, largest;
    heap_probe(&total, &largest);
    path_in_game_dir(path, sizeof(path), "HEAPSTAT.TXT");
    remove(path);
    heapstat_dump(path, "boot");
    path_in_game_dir(path, sizeof(path), "MEMORY.TXT");
    f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "heap_free_kb=%u\nlargest_block_kb=%u\nmotions_loaded=%d\nboot_ms=%u\nstage_loaded=%d\n",
            (unsigned int)(total / 1024u), (unsigned int)(largest / 1024u), motions_loaded, boot_us / 1000u, stage_loaded());
    fclose(f);
}

/* Bullets leave from the gun hand, so they wait until this frame's pose is known.
 * Ebony & Ivory alternate hands; the other guns use the weapon hand. */
#define GUN_MUZZLE_FORWARD 30.0f   /* hand to muzzle: estimate until guns are drawn */
#define TARGET_AIM_HEIGHT 100.0f   /* the lock-on point (player+0x3c40) isn't decoded for the dummy */
/* R = Rz * Ry * Rx, applied X first (FUN_00131760). */
static void place_rotation(const float e[3], float r[3][3]) {
    float cx = cosf(e[0]), sx = sinf(e[0]), cy = cosf(e[1]), sy = sinf(e[1]), cz = cosf(e[2]), sz = sinf(e[2]);
    r[0][0] = cz * cy; r[0][1] = cz * sy * sx - sz * cx; r[0][2] = cz * sy * cx + sz * sx;
    r[1][0] = sz * cy; r[1][1] = sz * sy * sx + cz * cx; r[1][2] = sz * sy * cx - cz * sx;
    r[2][0] = -sy;     r[2][1] = cy * sx;                r[2][2] = cy * cx;
}

/* Dante's model space to the world, as his model matrix does. */
static void model_to_world(const Player *p, const float m[3], float out[3]) {
    float s = sinf(p->yaw), co = cosf(p->yaw);
    out[0] = p->x + co * m[0] + s * m[2];
    out[1] = p->y + m[1];
    out[2] = p->z - s * m[0] + co * m[2];
}

/* Effects tied to the moves and to the player's state, once a frame. */
/* Air Hike's seal takes the melee weapon's colour; only these three weapons have the move.
 * 0xAABBGGRR, from the HD Collection. Sky Star's is always red. */
static unsigned int weapon_fx_color(const Player *p) {
    return p->melee_weapon == 2 ? 0xff2090ffu : p->melee_weapon == 4 ? 0xffffffffu : 0xff2020ffu;
}

/* The PS2's effect colour for a melee weapon (FUN_002fd1c0: Air Hike's ring, the Devil Trigger's aura), 0x80 = 1. */
static void weapon_fx_tint(int weapon, unsigned char rgb[3]) {
    static const unsigned char tint[5][3] = {{0x80, 0, 0}, {0x60, 0x80, 0x90}, {0xa0, 0x40, 0x10}, {0x70, 0x40, 0xa0}, {0x80, 0x80, 0x80}};
    memcpy(rgb, tint[weapon >= 0 && weapon < 5 ? weapon : 0], 3);
}

/* Where an effect hangs on Dante: bone b (< 24, the PS2's player +0x1380[b], the model's bone list), or the melee
 * weapon (ARM_AGNI / ARM_RUDRA: the A&R weapon object's +0x108 / +0x104 frames, taken as its placement's origin on
 * its bone). */
#define ARM_AGNI 100
#define ARM_RUDRA 101
static void arm_point(const Combat *c, const Player *p, int at, float out[3]) {
    float l[3];
    int k;
    const WeaponPlace *place = at >= ARM_AGNI ? combat_weapon_place(c, p, p->melee_weapon, at == ARM_RUDRA) : 0;
    if (place && place->bone < DMC3_BONE_COUNT && !place->owner && place->mode != 255) {
        const float *bp = pose.world_pos[place->bone];
        const Mat3 *br = &pose.world_rot[place->bone];
        for (k = 0; k < 3; ++k) l[k] = bp[k] + br->m[k][0] * place->pos[0] + br->m[k][1] * place->pos[1] + br->m[k][2] * place->pos[2];
    } else {
        memcpy(l, pose.world_pos[at < DMC3_BONE_COUNT ? at : BONE_R_HAND], sizeof(l));
    }
    model_to_world(p, l, out);
}

/* arm_point's place with its frame: the bone's (or the weapon placement's bone's) model-space rotation turned by his
 * yaw (coat.c's bone_point), for the effects the PS2 hangs on a bone's matrix (+0x90). */
static void arm_frame(const Combat *c, const Player *p, int at, float m[3][3], float out[3]) {
    const WeaponPlace *place = at >= ARM_AGNI ? combat_weapon_place(c, p, p->melee_weapon, at == ARM_RUDRA) : 0;
    int bone = place && place->bone < DMC3_BONE_COUNT && !place->owner && place->mode != 255 ? place->bone
             : at < DMC3_BONE_COUNT ? at : BONE_R_HAND;
    const Mat3 *br = &pose.world_rot[bone];
    float s = sinf(p->yaw), co = cosf(p->yaw);
    int j;
    arm_point(c, p, at, out);
    for (j = 0; j < 3; ++j) {
        m[0][j] = co * br->m[0][j] + s * br->m[2][j];
        m[1][j] = br->m[1][j];
        m[2][j] = -s * br->m[0][j] + co * br->m[2][j];
    }
}

/* The Devil Arms' own effects, from their action handlers (docs/NATIVE_FX.md, "Dante's effects"). when: 0 as the
 * script starts, n > 0 n frames into it, -1 / -0x40 / -0x80 as window 0 byte 0 bit 0 / byte 1 bit 0x40 / 0x80
 * turns on, -2 / -3 on its flag 1 / 2 (+0x24d5). at: arm_point's. follow: the PS2 gives it the frame (+0x90 / +0x94)
 * rather than a place. */
typedef struct { const char *script; short when; unsigned char bank, at, follow; unsigned short id; } ArmFx;
static const ArmFx arm_fx[] = {
    {"3:8", 0, NFX_STATIC, BONE_HIPS, 1, 0x90},          /* Rebellion action 14, Million Stab (FUN_00266220): its start */
    {"14:3", 0, NFX_STATIC, BONE_HIPS, 1, 0x90},         /* Cerberus action 45 (FUN_00272210): its start */
    {"14:4", 40, NFX_ARM_CERBERUS, BONE_ROOT, 1, 0x252}, /* and 40 frames into its spin */
    {"5:25", 0, NFX_ARM_AGNI, BONE_HIPS, 1, 0x288},      /* Agni & Rudra action 57 (FUN_00272c70) */
    {"5:23", 0, NFX_ARM_AGNI, BONE_HIPS, 1, 0x285},      /* actions 58-60's last swing (FUN_00273150) */
    {"5:9", -0x80, NFX_ARM_AGNI, ARM_AGNI, 1, 0x37e},    /* action 56: each blade's swing (FUN_00296ae0) */
    {"5:9", -0x40, NFX_ARM_AGNI, ARM_RUDRA, 1, 0x37d},
    {"5:30", -0x80, NFX_ARM_AGNI, ARM_AGNI, 1, 0x1cc | 0x8000},   /* action 64 (G0x1cc on Agni, V0x302 on Rudra) */
    {"5:30", -0x40, NFX_ARM_AGNI, ARM_RUDRA, 1, 0x302},
    {"5:26", -0x80, NFX_ARM_AGNI, ARM_AGNI, 1, 0x1cc | 0x8000},
    {"5:26", -0x40, NFX_ARM_AGNI, ARM_RUDRA, 1, 0x302},
    {"5:11", -0x80, NFX_ARM_AGNI, ARM_AGNI, 1, 0x1cc | 0x8000},
    {"5:11", -0x40, NFX_ARM_AGNI, ARM_RUDRA, 1, 0x302},
    {"15:8", -0x80, NFX_ARM_AGNI, ARM_AGNI, 1, 0x1cc | 0x8000},   /* action 71, Swordmaster's */
    {"15:8", -0x40, NFX_ARM_AGNI, ARM_RUDRA, 1, 0x302},
    {"15:9", -0x80, NFX_ARM_AGNI, ARM_AGNI, 1, 0x1cc | 0x8000},
    {"15:9", -0x40, NFX_ARM_AGNI, ARM_RUDRA, 1, 0x302},
    {"15:10", -0x80, NFX_ARM_AGNI, ARM_AGNI, 1, 0x1cc | 0x8000},
    {"15:10", -0x40, NFX_ARM_AGNI, ARM_RUDRA, 1, 0x302},
    {"6:33", -1, NFX_ARM_NEVAN, BONE_SPINE0, 1, 0x38e},  /* Nevan action 81/82 (FUN_00274c70): the finishers */
    {"6:9", -1, NFX_ARM_NEVAN, BONE_SPINE0, 1, 0x38e},
    {"6:10", -1, NFX_ARM_NEVAN, BONE_SPINE0, 1, 0x38e},
    {"6:14", -1, NFX_ARM_NEVAN, BONE_SPINE0, 1, 0x2c1},  /* and its other swing */
    {"6:40", -1, NFX_ARM_NEVAN, BONE_SPINE0, 1, 0x2c1},
    {"6:34", -1, NFX_ARM_NEVAN, BONE_SPINE0, 1, 0x38e},  /* action 88 (FUN_00276ac0) */
    {"16:4", -2, NFX_ARM_NEVAN, BONE_SPINE0, 1, 0x38e},  /* action 92 (FUN_00277350), Swordmaster's */
    {"7:10", 0, NFX_STATIC, BONE_HIPS, 1, 0x90},         /* Beowulf action 115 (FUN_0027abf0): its charge */
    {"7:11", 17, NFX_ARM_BEOWULF, BONE_HIPS, 0, 0x382},  /* and 17 frames into the blow, where his hips are then */
    /* CEfcPub (FUN_002fbec0 -> FUN_00332240) ids the handlers start with a motion, on the bone they name. */
    /* Trickster's dash (state 0x16, FUN_00225c90, id 0x1c) and Sky Star (0x17, FUN_002261b0, id 0x2e): V0xc0 (the
     * default costume's, +0x28b1), Sky Star V0x295 too. */
    {"23:0", 0, NFX_STATIC, BONE_HIPS, 1, 0xc0},
    {"23:1", 0, NFX_STATIC, BONE_HIPS, 1, 0xc0},
    {"23:2", 0, NFX_STATIC, BONE_HIPS, 1, 0xc0},
    {"23:3", 0, NFX_STATIC, BONE_HIPS, 1, 0xc0},
    {"23:24", 0, NFX_STATIC, BONE_HIPS, 1, 0xc0},
    {"23:25", 0, NFX_STATIC, BONE_HIPS, 1, 0xc0},
    {"23:26", 0, NFX_STATIC, BONE_HIPS, 1, 0xc0},
    {"23:27", 0, NFX_STATIC, BONE_HIPS, 1, 0xc0},
    {"23:17", 0, NFX_STATIC, BONE_HIPS, 1, 0xc0},
    {"23:11", 0, NFX_STATIC, BONE_HIPS, 1, 0xc0},
    {"23:11", 0, NFX_STATIC, BONE_HIPS, 1, 0x295},
    /* Air Trick (state 0x18, FUN_00226550) as it starts: V0x26a through FUN_002086e0 (the default costume's; +0x28b1
     * picks V0x26b / 0x8f / 0x215 for others). */
    {"23:15", 0, NFX_STATIC, BONE_HIPS, 1, 0x26a},
    {"23:16", 0, NFX_STATIC, BONE_HIPS, 1, 0x26a},
    /* Stinger's dash (actions 7/8, FUN_00264fe0, id 0xb): G0x5f, V0x29, V0x7b, as Beowulf's 7:31. High Time (action
     * 10, FUN_002656a0, id 0xc): V0xa1 + V0xf3; action 11's 3:13 (FUN_00265950, id 0xd): V0xb0 + V0xf5. */
    {"3:15", 0, NFX_STATIC, BONE_HIPS, 1, 0x5f | 0x8000},
    {"3:15", 0, NFX_STATIC, BONE_HIPS, 1, 0x29},
    {"3:15", 0, NFX_STATIC, BONE_HIPS, 1, 0x7b},
    /* The same set starts Dance Macabre's 13:17 (action 200, FUN_00266b90, id 0x25) and the Shotgun's 19:3 (action 146,
     * FUN_0026de00, id 0x3e). The Shotgun's 19:0 / 19:1 (actions 144 / 145, FUN_0026d6b0 / 0026da00, id 0x1b): G0xb2. */
    {"13:17", 0, NFX_STATIC, BONE_HIPS, 1, 0x5f | 0x8000},
    {"13:17", 0, NFX_STATIC, BONE_HIPS, 1, 0x29},
    {"13:17", 0, NFX_STATIC, BONE_HIPS, 1, 0x7b},
    {"19:3", 0, NFX_STATIC, BONE_HIPS, 1, 0x5f | 0x8000},
    {"19:3", 0, NFX_STATIC, BONE_HIPS, 1, 0x29},
    {"19:3", 0, NFX_STATIC, BONE_HIPS, 1, 0x7b},
    {"19:0", 0, NFX_GUN_SHOTGUN, BONE_HIPS, 1, 0xb2 | 0x8000},
    {"19:1", 0, NFX_GUN_SHOTGUN, BONE_HIPS, 1, 0xb2 | 0x8000},
    /* Beowulf actions 124 / 125 (FUN_0027cb00 / 0027cf70, id 0x12): V0x189 on the right hand 35 / 6 frames in [the
     * handlers repeat it every 7 / 6 frames after; not ported]. */
    {"17:1", 35, NFX_ARM_BEOWULF, BONE_R_HAND, 1, 0x189},
    /* Artemis action 154 (FUN_0026ebf0, id 0x53): V0x2f4 2 frames into 20:2, on the gun (FUN_002e1d90: weapon 7's
     * frame; the port's guns are in the left hand). */
    {"20:2", 2, NFX_GUN_ARTEMIS, BONE_L_HAND, 1, 0x2f4},
    /* Royalguard's Release (actions 190-197, FUN_0027d9f0 / 0027e130, id 0xf): V0x29 (the default costume's) as the
     * action starts, whichever motion it opens on; V0x2a6 too when +0x3c86 is set [not told apart]. */
    {"#190", 0, NFX_STATIC, BONE_HIPS, 1, 0x29},
    {"#191", 0, NFX_STATIC, BONE_HIPS, 1, 0x29},
    {"#192", 0, NFX_STATIC, BONE_HIPS, 1, 0x29},
    {"#193", 0, NFX_STATIC, BONE_HIPS, 1, 0x29},
    {"#194", 0, NFX_STATIC, BONE_HIPS, 1, 0x29},
    {"#195", 0, NFX_STATIC, BONE_HIPS, 1, 0x29},
    {"#196", 0, NFX_STATIC, BONE_HIPS, 1, 0x29},
    {"#197", 0, NFX_STATIC, BONE_HIPS, 1, 0x29},
    {"17:2", 6, NFX_ARM_BEOWULF, BONE_R_HAND, 1, 0x189},
    {"3:11", 0, NFX_DANTE, BONE_HIPS, 1, 0xa1},
    {"3:11", 0, NFX_DANTE, BONE_HIPS, 1, 0xf3},
    {"3:13", 0, NFX_DANTE, BONE_HIPS, 1, 0xb0},
    {"3:13", 0, NFX_DANTE, BONE_HIPS, 1, 0xf5},
    {"3:8", 10, NFX_DANTE, BONE_HIPS, 1, 0x44 | 0x8000}, /* Million Stab, 10 frames in (FUN_00266220, id 0xa) */
    {"3:8", 10, NFX_DANTE, BONE_HIPS, 1, 0x7d | 0x8000},
    {"13:11", 0, NFX_DANTE, BONE_HIPS, 1, 0xc7},         /* action 18 (FUN_00268150, id 0x11) */
    {"14:5", 0, NFX_ARM_CERBERUS, BONE_SPINE1, 1, 0x262},/* action 46 (FUN_00272470, id 0x29) */
    {"5:26", 0, NFX_ARM_AGNI, BONE_HIPS, 1, 0x287},      /* action 64 (FUN_00272e20, id 0x5a) */
    {"5:18", 0, NFX_ARM_AGNI, BONE_HIPS, 1, 0x28a},      /* action 62 (FUN_00273970, id 0x49) */
    {"15:0", 0, NFX_ARM_AGNI, BONE_HIPS, 1, 0x284},      /* actions 65-67, 70 (FUN_00273d40 .. 002744c0) */
    {"15:1", 0, NFX_ARM_AGNI, BONE_HIPS, 1, 0x27e},
    {"15:2", 0, NFX_ARM_AGNI, BONE_HIPS, 1, 0x25c},
    {"15:7", 0, NFX_ARM_AGNI, BONE_HIPS, 1, 0x286},
    {"6:16", 0, NFX_ARM_NEVAN, BONE_HIPS, 1, 0x2b7},     /* actions 84/85 (FUN_00276150, id 0x36) */
    {"6:17", 0, NFX_ARM_NEVAN, BONE_HIPS, 1, 0x2b8},     /* its 6:17 (id 0x37) */
    {"6:19", 0, NFX_ARM_NEVAN, BONE_HIPS, 1, 0x2a7},     /* actions 86/87 (FUN_00276640, id 0x35): 87's 6:19, 86's 6:35 */
    {"6:35", 0, NFX_ARM_NEVAN, BONE_HIPS, 1, 0x2a7},
    {"6:11", 0, NFX_STATIC, BONE_HIPS, 1, 0x90},         /* action 83 (FUN_00275410): V0x90 and id 0x55 on the root */
    {"6:11", 0, NFX_ARM_NEVAN, BONE_ROOT, 1, 0x234 | 0x8000},
    {"15:8", 0, NFX_STATIC, BONE_HIPS, 1, 0x90},         /* A&R action 71 (FUN_002746d0): V0x90 and id 0x54 */
    {"15:8", 0, NFX_ARM_AGNI, BONE_HIPS, 1, 0x273},
    {"7:16", 0, NFX_ARM_BEOWULF, BONE_HIPS, 1, 0x2ba},   /* Beowulf action 120 (FUN_0027b9e0, id 0x3c; 7:58 without +0x299b) */
    {"7:58", 0, NFX_ARM_BEOWULF, BONE_HIPS, 1, 0x2ba},
    /* actions 121/122 (FUN_0027bd20, id 0x58) as 7:31 starts: G0x5f, then V0x29 (by +0x28b1, the costume: 0) and V0x7b (by
     * +0x2928: 0-10) on this+0x40, its copy of the hips' frame. */
    {"7:31", 0, NFX_STATIC, BONE_HIPS, 1, 0x5f | 0x8000},
    {"7:31", 0, NFX_STATIC, BONE_HIPS, 1, 0x29},
    {"7:31", 0, NFX_STATIC, BONE_HIPS, 1, 0x7b},
    {"16:5", 0, NFX_STATIC, BONE_HIPS, 1, 0x90},         /* action 93 (FUN_00277550): V0x90 as it starts, V0x38e on */
    {"16:5", -2, NFX_ARM_NEVAN, BONE_SPINE0, 1, 0x38e},  /* flag 1, id 0x10 (G0x179 on the root) on flag 2 */
    {"16:5", -3, NFX_ARM_NEVAN, BONE_ROOT, 1, 0x179 | 0x8000},
    {"16:9", 0, NFX_ARM_NEVAN, BONE_HIPS, 1, 0x260},     /* action 94 (FUN_00277730, id 0x3a) */
    {"6:26", 0, NFX_ARM_NEVAN, BONE_HIPS, 1, 0x187},     /* action 95 (FUN_00277d70, id 0x31) */
    /* action 113 (FUN_0027a1f0, id 0x33): 76 frames into 7:7 uncharged, else as the release after 7:27 starts (7:7 /
     * 7:47 / 7:48); actions 117/118 (FUN_0027af70, id 0x2f): 23 frames into 7:14, else as the release after 7:29 starts
     * (7:14 / 7:51 / 7:52). */
    {"7:7", 76, NFX_ARM_BEOWULF, BONE_HIPS, 1, 0x2a8},
    {"7:47", 0, NFX_ARM_BEOWULF, BONE_HIPS, 1, 0x2a8},
    {"7:48", 0, NFX_ARM_BEOWULF, BONE_HIPS, 1, 0x2a8},
    {"7:14", 23, NFX_ARM_BEOWULF, BONE_HIPS, 1, 0x299},
    {"7:51", 0, NFX_ARM_BEOWULF, BONE_HIPS, 1, 0x299},
    {"7:52", 0, NFX_ARM_BEOWULF, BONE_HIPS, 1, 0x299},
    {"7:15", 0, NFX_ARM_BEOWULF, BONE_HIPS, 1, 0x29a},   /* action 119 (FUN_0027b6c0, id 0x30) */
    {"17:0", 0, NFX_ARM_BEOWULF, BONE_R_HAND, 1, 0x18a}, /* action 123 (FUN_0027c740, id 0x32, +0x13b4: bone 13) */
    {"17:4", 0, NFX_STATIC, BONE_HIPS, 1, 0x90},         /* action 126 (FUN_0027d280): V0x90, then id 0x39 */
    {"17:4", 0, NFX_ARM_BEOWULF, BONE_HIPS, 1, 0x27d},
    {"17:3", 0, NFX_ARM_BEOWULF, BONE_HIPS, 1, 0x27b},   /* action 128 (FUN_0027d6d0, id 0x2b) */
};
/* The Devil Trigger's look (CEfcPub ids 0x20-0x24 / 0x42-0x46, FUN_002298f0 -> FUN_00332240): as it starts, V0xdc
 * on his hips tinted the melee weapon's colour; while it lasts, E0x140 (tinted) and V0x3c looping there. A change of
 * weapon in it ends those and starts them again in the new colour without V0xdc; its end ends them. Returns 0 if
 * they couldn't start (the port's glow stands in). */
static int devil_fx_aura[2], devil_fx_weapon = -1;
static int update_devil_fx(const Player *p) {   /* after the pose, before update_move_fx */
    float at[3];
    unsigned char t[3];
    int k;
    static int end_fx;
    float hips[3][3];
    arm_frame(0, p, BONE_HIPS, hips, at);   /* the hips' whole frame: the CEfcPub's +0x40 matrix (FUN_002e20c0) */
    if (end_fx) { if (nfx_alive(end_fx)) nfx_move_frame(end_fx, hips, at); else end_fx = 0; }
    weapon_fx_tint(p->melee_weapon, t);
    if (!p->devil || p->melee_weapon != devil_fx_weapon) {
        for (k = 0; k < 2; ++k) { if (devil_fx_aura[k]) nfx_kill(devil_fx_aura[k]); devil_fx_aura[k] = 0; }
        if (!p->devil) {
            /* Its end (FUN_002298f0(2) sets the CEfcPub's end bit, 0x1e58e30): the CEfcPub (FUN_00335500, ids 0x20-0x24)
             * ends its effects and starts V0xe9, the lattice burst, in the weapon's colour, riding his hips until done. */
            if (devil_fx_weapon >= 0) {
                if (end_fx) nfx_kill(end_fx);
                end_fx = nfx_spawn(NFX_STATIC, 0xe9, at, p->yaw, 0);
                if (end_fx) { nfx_tint(end_fx, t[0], t[1], t[2]); nfx_move_frame(end_fx, hips, at); }
            }
            devil_fx_weapon = -1;
            return 1;
        }
    }
    if (devil_fx_weapon < 0) {
        int h = nfx_spawn(NFX_STATIC, 0xdc, at, p->yaw, 0);
        if (h) nfx_tint(h, t[0], t[1], t[2]);
    }
    if (p->melee_weapon != devil_fx_weapon) {
        devil_fx_aura[0] = nfx_spawn_e(NFX_STATIC, 0x140, at, p->yaw, 1);
        devil_fx_aura[1] = nfx_spawn(NFX_STATIC, 0x3c, at, p->yaw, 1);
        if (devil_fx_aura[0]) nfx_tint(devil_fx_aura[0], t[0], t[1], t[2]);
        devil_fx_weapon = p->melee_weapon;
    }
    for (k = 0; k < 2; ++k) if (devil_fx_aura[k]) nfx_move_frame(devil_fx_aura[k], hips, at);
    return devil_fx_aura[0] || devil_fx_aura[1];
}

#define ARM_FOLLOW 12
static char arm_fx_log[256];   /* tests: "script:id frame" of each started, in FOCUS_DONE.TXT */
static void update_arm_fx(const Combat *c, const Player *p) {
    static int last_script = -1, last_bits, last_move = -1, last_action;
    static float last_frame, since;
    static struct { int handle, at; } follow[ARM_FOLLOW];
    const char *key = combat_script_key(c->script);
    int restarted = c->script != last_script || c->frame < last_frame, rise, i;
    float prev = since;
    if (restarted) { since = 0.0f; last_bits = 0; prev = -1.0f; }
    else since += c->frame - last_frame;
    rise = (c->window_bits | (c->active ? 0x80 : 0)) & ~last_bits;
    for (i = 0; c->script >= 0 && i < (int)(sizeof(arm_fx) / sizeof(arm_fx[0])); ++i) {   /* "#n" entries too */
        const ArmFx *a = &arm_fx[i];
        int go;
        if (a->script[0] == '#') {   /* "#n": as action n starts, whatever its motion */
            if (atoi(a->script + 1) != c->action || c->action == last_action) continue;
            go = 1;
        } else if (strcmp(a->script, key) != 0) continue;
        else go = a->when > 0 ? prev < a->when && since >= a->when
           : a->when == 0 ? c->script != last_script || c->move != last_move   /* not a held move's loop */
           : a->when == -2 ? c->flag == 1
           : a->when == -3 ? c->flag == 2
           : (rise & (a->when == -1 ? 1 : -a->when)) != 0;
        if (go) {
            float at[3];
            int h, k;
            arm_point(c, p, a->at, at);
            h = nfx_spawn(a->bank, a->id, at, p->yaw, 0);
            if (h && a->follow) { float m[3][3]; arm_frame(c, p, a->at, m, at); nfx_move_frame(h, m, at); }
            if (strlen(arm_fx_log) < sizeof(arm_fx_log) - 24)
                sprintf(arm_fx_log + strlen(arm_fx_log), "%s:%x%s@%d ", a->script, a->id & 0x7fff, h ? "" : "!", (int)since);
            for (k = 0; h && a->follow && k < ARM_FOLLOW; ++k)
                if (!nfx_alive(follow[k].handle)) { follow[k].handle = h; follow[k].at = a->at; break; }
        }
    }
    /* Release with gauge in it (+0x3c86 != 0) also starts CEfcPub 0x3d: V0x2a6 (FUN_0027d9f0 / 0027e130). */
    if (c->action >= 190 && c->action <= 197 && c->action != last_action && c->rg_release_level > 0) {
        float at[3];
        arm_point(c, p, BONE_HIPS, at);
        nfx_spawn(NFX_STATIC, 0x2a6, at, p->yaw, 0);
        if (strlen(arm_fx_log) < sizeof(arm_fx_log) - 24) sprintf(arm_fx_log + strlen(arm_fx_log), "release%d:2a6 ", c->rg_release_level);
    }
    for (i = 0; i < ARM_FOLLOW; ++i)
        if (follow[i].handle && nfx_alive(follow[i].handle)) {
            float at[3], m[3][3];
            arm_frame(c, p, follow[i].at, m, at);   /* the bone's whole frame, as the PS2's +0x90 matrix */
            nfx_move_frame(follow[i].handle, m, at);
        } else follow[i].handle = 0;
    last_script = c->script;
    last_move = c->move;
    last_action = c->action;
    last_frame = c->frame;
    last_bits = c->window_bits | (c->active ? 0x80 : 0);
}

static void update_move_fx(const Combat *c, Player *p, float dt) {
    if (p->melee_weapon != 4) weapon_motion_update(&gun_models[p->melee_weapon], combat_weapon_place(c, p, p->melee_weapon, 0), c, dt);
    weapon_motion_update(&gun_models[p->gun_weapon], combat_weapon_place(c, p, p->gun_weapon, 0), c, dt);
    static MoveId last_move = MOVE_NONE;
    static int was_on_ground = 1;
    static float last_vy;
    float feet[3] = {p->x, p->y, p->z};
    if (c->move != last_move) {
        switch (c->move) {
        default: break;
        }
        last_move = c->move;
    }
    if (p->hike_fx) {
        /* Air Hike: V0x83 at his feet, tinted the melee weapon's colour (FUN_00222700, FUN_002fd1c0: +0x9b mode 2);
         * Enemy Step: V0x14d there (FUN_00228950). The port's seal / burst only if they can't start. */
        int h = nfx_spawn(NFX_STATIC, p->hike_fx == 1 ? 0x83 : 0x14d, feet, p->yaw, 0);
        if (h && p->hike_fx == 1) {
            unsigned char t[3];
            weapon_fx_tint(p->melee_weapon, t);
            nfx_tint(h, t[0], t[1], t[2]);
        }
        if (!h) { if (p->hike_fx == 1) fx_hike_seal(feet, weapon_fx_color(p)); else fx_jump_burst(feet); }
        p->hike_fx = 0;
    }
    update_arm_fx(c, p);
    was_on_ground = p->on_ground;
    last_vy = p->vy;
    (void)was_on_ground; (void)last_vy;

    /* The blade's sweep (docs/NATIVE_FX.md "Blade trails"): the game's weapon trail (FUN_00309030), sampling the weapon's
     * frame every frame and fed while the attack window is open (FUN_0030bce0). The shared weapon object (FUN_002953c0 /
     * 002954b0) has type 0, model M34 (Dante's pack), fed while +0x24ed is set; Agni & Rudra's (FUN_00296ae0) types 1 /
     * 2: M30 on Agni while bit 0x80, M31 on Rudra while bit 0x40 (A&R's pack). */
    {
        int slot;
        for (slot = 0; slot < 2; ++slot) {
            int ar = p->melee_weapon == 2, on;
            const WeaponPlace *place;
            /* Only Rebellion's class (CPlWpSword, vtable 0x60346c: type 0 in its first update 0x295380) and A&R's
             * (CPlWp2Sword) make trails: Nevan's CPlWpGuitar, Cerberus's CPlWpNunchaku and Beowulf's CPlWpFight
             * make none (no FUN_00309030 call). */
            if ((p->melee_weapon != 0 && !ar) || (slot && !ar)) continue;
            on = !combat_move_is_gun(c->move) && (ar ? (slot ? (c->window_bits & 0x40) != 0 : c->active) : (c->active || (c->window_bits & 0x40)));
            place = combat_weapon_place(c, p, p->melee_weapon, slot);
            if (place->mode == 0 && !place->owner && place->bone < DMC3_BONE_COUNT) {
                /* The weapon's frame: his yaw, the bone's rotation, the placement's (Rz Ry Rx), at the placement. */
                const float *e = place->rot;
                float cx = cosf(e[0]), sx = sinf(e[0]), cy = cosf(e[1]), sy = sinf(e[1]), cz = cosf(e[2]), sz = sinf(e[2]);
                float r[3][3] = {{cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx},
                                 {sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx},
                                 {-sy, cy * sx, cy * cx}};
                float sw = sinf(p->yaw), cw = cosf(p->yaw), br[3][3], wr[3][3], o[3], wo[3];
                const float *bp = pose.world_pos[place->bone];
                const Mat3 *bm = &pose.world_rot[place->bone];
                int a, b, k;
                for (a = 0; a < 3; ++a) for (b = 0; b < 3; ++b)
                    br[a][b] = bm->m[a][0] * r[0][b] + bm->m[a][1] * r[1][b] + bm->m[a][2] * r[2][b];
                for (b = 0; b < 3; ++b) {
                    wr[0][b] = cw * br[0][b] + sw * br[2][b];
                    wr[1][b] = br[1][b];
                    wr[2][b] = -sw * br[0][b] + cw * br[2][b];
                }
                for (k = 0; k < 3; ++k) o[k] = bp[k] + bm->m[k][0] * place->pos[0] + bm->m[k][1] * place->pos[1] + bm->m[k][2] * place->pos[2];
                model_to_world(p, o, wo);
                fx_trail_sample(slot, ar ? (slot ? 31 : 30) : 34, wr, wo, on);
            }
        }
    }
}

/* Ebony & Ivory's charge state (FUN_002688c0, actions 130-133; FUN_002698d0; the reset at 0x260cc8), Gunslinger
 * level 2 (the full moveset), config chunk 11: each shot counts (+0x7db1, up to 50) and restarts a 25-frame timer
 * (+0x2cc) that runs down only while he isn't in action 130 / 131, clearing the count and the burst at 0. A shot from
 * an action other than 130 with no burst left starts one: kind 5, the charge shot, for it and the next 7 (+0x678;
 * levels 0 / 1: 3 / 5). Else Gunslinger's ordinary shots are kind 1, and from the 4th of a run (+0x2d8; 8 / 6) kind 9
 * (levels 0 / 1: 7 / 8); other styles' kind 0. */
static int focus_cmp;
static int ei_count, ei_burst;
static float ei_timer;
static int ei_shot_kind(const Combat *c, const Player *p) {
    static const int burst[] = {3, 5, 7}, rapid[] = {8, 6, 4};
    int level = player_style_level(STYLE_GUNSLINGER) - 1;
    int kind;
    if (ei_burst == 0) {
        if (c->action != 130) { kind = 5; ei_burst = burst[level]; }
        else kind = p->style == STYLE_GUNSLINGER ? 1 : 0;
    } else kind = 5;
    if (ei_burst) --ei_burst;
    if (ei_count < 50) ++ei_count;
    ei_timer = 25.0f;
    if (kind == 1 && ei_count >= rapid[level]) kind = 7 + level;
    return kind;
}

static void fire_pending_shots(Combat *c, const Player *p, float dt) {
    int shots = combat_take_shots(c);
    bullets_update(dt);
    if (c->action != 130 && c->action != 131 && ei_timer > 0.0f) {
        ei_timer -= dt * 60.0f;
        if (ei_timer <= 0.0f) ei_count = ei_burst = 0;
    }
    while (shots-- > 0) {
        if (p->gun_weapon == 5) {
            int kind = ei_shot_kind(c, p);
            bullets_set_shot_kind(kind);
            if (focus_cmp && strlen(arm_fx_log) < sizeof(arm_fx_log) - 8) sprintf(arm_fx_log + strlen(arm_fx_log), "ei%d ", kind);
        }
        int bone = BONE_L_HAND;
        float s = sinf(p->yaw), co = cosf(p->yaw), hx, hz, muzzle[3], target[3];
        if (p->gun_weapon == 5 && (c->shot_hand++ & 1)) bone = BONE_R_HAND;
        hx = pose.world_pos[bone][0];
        hz = pose.world_pos[bone][2];
        muzzle[0] = p->x + co * hx + s * hz + s * GUN_MUZZLE_FORWARD;
        muzzle[1] = p->y + pose.world_pos[bone][1];
        muzzle[2] = p->z - s * hx + co * hz + co * GUN_MUZZLE_FORWARD;
        target[0] = p->target_x;
        target[1] = p->target_y + TARGET_AIM_HEIGHT;
        target[2] = p->target_z;
        bullets_fire(p->gun_weapon - 5, muzzle, p->yaw, c->aim_target && p->has_target, target);
    }
}

/* FOCUS.TXT: one short scene for what's being worked on (tools/test_focus.ps1).
 * "strafe": locked on to a dummy with Ebony & Ivory, firing while walking right,
 * left, back and forward; reports how far each row carried Dante. */
#define FOCUS_FRAMES 270
#define FOCUS_LEG 50
static const float focus_stick[4][2] = {{1.0f, 0.0f}, {-1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f}};
#define FOCUS_FIRE_START 225
/* "coat": close-ups of Dante standing from four sides, running, and stopping. */
#define COAT_FRAMES 345
static int focus_coat;
static int focus_hud;   /* "hud": the cockpit, then locked on to a dummy, in the street */
/* "cmp": CMP_SCRIPT.TXT's inputs ("button first last" a line), Dante's position each frame
 * to CMP_OUT.TXT, to line up with the same script on the real game (tools/ref_compare.py). */
static int focus_cmp;
static int cmp_death;
static int cmp_hit_frame = -1, cmp_hit_kind, cmp_hit_damage = 500;   /* "hitme f kind damage": hit Dante from 1 m ahead */
static int cmp_hitme[8][3], cmp_hitme_count;   /* up to 8 "hitme" lines */
static int cmp_hold_at = -1, cmp_hold_kind, cmp_hold_need = 9999, cmp_letgo_at = -1, cmp_letgo_how = 1;
#define CMP_MAX_EVENTS 64
#define CMP_MAX_FRAMES 18000
static struct { char button[12]; int first, last, every; } cmp_events[CMP_MAX_EVENTS];   /* every: pressed again each n frames (mashing) */
/* "walkto x z first last": over those frames the stick points at (x, z) from wherever he is, through the camera,
 * as a player steers; it lets go within 25 cm. Real walking: no teleports. */
#define CMP_MAX_WALKS 64
static struct { float x, z; int first, last; } cmp_walks[CMP_MAX_WALKS];
static int cmp_walk_count;
/* "spin degrees first last": the stick at full tilt, its direction turning that much a frame (wall probes). */
static float cmp_spin_rate; static int cmp_spin_from, cmp_spin_to;
static float cmp_px, cmp_pz, cmp_cam_yaw;   /* where he is and the camera's yaw, for walkto */
static int cmp_event_count, cmp_frames;
static int cmp_game_shots[256];   /* saved by the game itself: works on the PSP and sees only its own picture */
static int cmp_video_first = -1, cmp_video_last = -1;
static int cmp_shots[32], cmp_shot_count, cmp_enemy_distance = 3000, cmp_camera_yaw, cmp_turbo, cmp_fps = 60, cmp_face_yaw = 9999, cmp_spot_x = 2750, cmp_spot_z = 2450;   /* "spot x z": where Dante starts */   /* "faceyaw deg": Dante's facing at the start */

/* The dummy ramp (tools/psp_bench.py): one more dummy every step until the frame rate has clearly
 * gone, measuring the second half of each step, on the real PSP. Options in CMP_SCRIPT.TXT. */
#define BENCH_MIN_FPS 25.0f
#define BENCH_LOW_STEPS 2
typedef struct {
    int dummies;
    unsigned int frames, late, gap_max, elapsed, update, skin, draw, gpu, ai;
} BenchStep;
static BenchStep bench_steps[ENEMY_MAX + 1];
static int bench_step_frames, bench_count, bench_fire, bench_quicksilver, bench_devil, bench_attack = 1, bench_anim = 1, bench_start = 1, bench_max = ENEMY_MAX;
static int cmp_fire_from;
static int cmp_swing,cmp_swing_from,cmp_swing_to;
static int cmp_lv_auto_from=-1,cmp_lv_auto_target=-1;
static int cmp_vr_auto_from=-1,cmp_stop_on_clear;
static int bench_low_steps, bench_done, bench_ai_only, bench_trace;
static int cmp_enemy_audit, cmp_enemy_stress;
static int cmp_audit_fast, cmp_audit_room_count;
static struct { int frame, mission, room, start; } cmp_audit_rooms[128];
static int cmp_hits[16][2], cmp_hit_count;  /* "hit frame kind": the first dummy takes this hit */
static struct { int frame, part; float amount; } cmp_lv_charge[8];
static int cmp_lv_charge_count; /* "lvcharge frame part amount": deterministic boss attack capture */
static unsigned int bench_ai_us;
static int bench_measuring;
static unsigned int bench_began;

static void bench_add(unsigned int gap, unsigned int update, unsigned int skin) {
    BenchStep *b;
    if (!bench_measuring || bench_count >= ENEMY_MAX + 1) return;
    b = &bench_steps[bench_count];
    ++b->frames;
    if (gap > 34000u) ++b->late;
    if (gap > b->gap_max) b->gap_max = gap;
    b->update += update;
    b->ai += bench_ai_us;
    b->skin += skin;
    b->draw += perf_draw_us;
    b->gpu += perf_gpu_us;
}
static int cmp_melee = -1, cmp_gun = -1, cmp_lineup, cmp_ownall, cmp_m6_got;
static int cmp_debug_at = -1;   /* "debugat N" */
static int cmp_all_cleared = -1;   /* "allcleared R" */
static int cmp_boot_notice;   /* "bootnotice 1" */
static int cmp_costume = -1;   /* "costume C" */
static int cmp_character = -1;   /* "character 3" */
static int cmp_nvsword;   /* "nvsword frame" */
static int cmp_nvweapon = -1;   /* "nvweapon w" */
static void costume_wear(int character, int costume);
static int cmp_gold_orbs = -2;   /* "goldorb N" */
static int cmp_demo_shots[32], cmp_demo_shot_count;   /* "demoshot N": a still at the cutscene's own frame N */
/* "mkey button frame" and "mshot frame" drive and picture the menus, for tests. */
#define MENU_SCRIPT_MAX 32
static struct { unsigned int button; int frame; } menu_keys[MENU_SCRIPT_MAX];
static int menu_key_count, menu_shots[MENU_SCRIPT_MAX], menu_shot_count, cmp_menu, cmp_movie, cmp_kill_at, cmp_kill_until, cmp_breakall_at;
static int cmp_royal_at[8][2], cmp_royal_count;   /* "royalcmd frame command": the Queen and King get it (tests) */
static int cmp_fxtest[16][4], cmp_fxtest_count;   /* "fxtest frame bank kind id": tests, a V (kind 0), P (1), looping P (2) or E (3) 2 m before Dante */
static int cmp_progression;
static int cmp_no_trace, cmp_heap_leave, cmp_fastwaves, cmp_clear_minions, cmp_events_play, cmp_credits_at, cmp_credits_kills;
static int cmp_bp_floor, cmp_bp_visits, cmp_bp_boss=-1, cmp_bp_group=-1;
static int cmp_bp_warp[32][2], cmp_bp_warps;
static int cmp_vpact[16][2], cmp_vpact_count;   /* "vpact frame action": the partner Vergil starts his action then */
static int cmp_dact[16][2], cmp_dact_count;   /* "dact frame action": Dante starts that command-table action's move then */
static int cmp_boss_hits[8][2], cmp_boss_hit_count;   /* "bosshits frame n": every enemy alive then takes n heavy hits */
static float cmp_hurt;
static int cmp_own[SHOP_ITEMS] = {-1, -1, -1, -1, -1, -1, -1, -1};
static int cmp_hurt_frame = -1, cmp_sw_frame = -1;
static float cmp_sw_charge, cmp_sw_flames;
static struct { unsigned int button; int frame; } game_keys[MENU_SCRIPT_MAX];   /* "gkey button frame": menus in game */
static int game_key_count;
static int cmp_goto[16][2], cmp_goto_count;
static int cmp_onboss_from = -1, cmp_onboss_part = 3, cmp_orb_at[8], cmp_orb_count;   /* "onboss frame part": from that frame, Dante onto that Gigapede segment once it's low and upright */
#define CMP_MAX_PLACES 32
static int cmp_place_frame[CMP_MAX_PLACES], cmp_place_count; static float cmp_place[CMP_MAX_PLACES][5];
static int cmp_campaign, cmp_campaign_menu_time, cmp_continues;
static unsigned int menu_button(const char *name) {
    static const struct { const char *name; unsigned int button; } names[] = {
        {"cross", PSP_CTRL_CROSS}, {"circle", PSP_CTRL_CIRCLE}, {"square", PSP_CTRL_SQUARE}, {"up", PSP_CTRL_UP},
        {"down", PSP_CTRL_DOWN}, {"left", PSP_CTRL_LEFT}, {"right", PSP_CTRL_RIGHT}, {"start", PSP_CTRL_START}, {"select", PSP_CTRL_SELECT},
        {"l", PSP_CTRL_LTRIGGER}, {"r", PSP_CTRL_RTRIGGER}, {"triangle", PSP_CTRL_TRIANGLE}};
    unsigned int i;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) if (!strcmp(names[i].name, name)) return names[i].button;
    return 0;
}
static unsigned int menu_script_pad(int frame) {
    unsigned int held = 0;
    int i;
    if (cmp_campaign) frame = cmp_campaign_menu_time++;
    for (i = 0; i < menu_key_count; ++i) if (frame >= menu_keys[i].frame && frame < menu_keys[i].frame + 3) held |= menu_keys[i].button;
    return held;
}
static struct { float x, y, z, yaw, dt, floor, cframe, pen; short move, script, ground, room, cross, outside; } cmp_log[CMP_MAX_FRAMES];
static int cmp_realdt;   /* "realdt 1": the real clock, as in play, not a fixed step */
static int cmp_start_room = -1, cmp_start_pos;   /* "startroom number start": for a test, the mission begins in that room */
static int cmp_cleared[8], cmp_cleared_count;   /* "cleared number": for a test, that room's fight is already over */
static int cmp_mirror_at, cmp_mirror_k, cmp_sand_at, cmp_sand_to, cmp_m6_lit_at, cmp_beam_at, cmp_bw_volley_at, cmp_ger_missiles_at;
static int cmp_fallen_fall_at, cmp_holy_water_at;   /* "holywater frame": tests, Holy Water used then (as Status > Item does) */   /* "fallenfall frame": tests, every Fallen drops to the ground (his wings broken) */
static int cmp_demo = -1;   /* tests: a demo to play at frame 2 */
static int pending_room_demo = -1;   /* a demo a mission's own code asks for (12's bridge, 33), played as play goes on */
static int cmp_force_clear;   /* tests: "forceclear n", the mission cleared at frame n */
static int cmp_all_movies;    /* tests: "allmovies n", every movie in MOVIES/ played at frame n, mid-mission */
static int cmp_no_demo;   /* "nodemo": a test skips the cutscenes */
static float cmp_ai_value = -1.0f;   /* "aivalue v": tests, the dynamic difficulty (CDifficult) from the mission's start */
static int cmp_item[8][2], cmp_item_count, cmp_trim_at, cmp_trim_keep, cmp_force_at, cmp_force_state;      /* "item id state": for a test, a key item starts got (1) or used (2) */
static void cmp_load(void) {
    char path[320], line[64];
    FILE *f;
    path_in_game_dir(path, sizeof(path), "CMP_SCRIPT.TXT");
    f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof(line), f) && cmp_event_count < CMP_MAX_EVENTS) {
        if (strncmp(line, "frames ", 7) == 0) cmp_frames = atoi(line + 7);
        else if (strncmp(line, "shot ", 5) == 0) { if (cmp_shot_count < 32) cmp_shots[cmp_shot_count++] = atoi(line + 5); }
        else if (strncmp(line, "enemy ", 6) == 0) cmp_enemy_distance = atoi(line + 6);
        else if (strncmp(line, "capacity ", 9) == 0) {
            int blue=0, purple=0;
            if(sscanf(line+9,"%d %d",&blue,&purple)==2) {
                shop_state.bought[4]=(unsigned char)(blue<0?0:blue>10?10:blue);
                shop_state.bought[5]=(unsigned char)(purple<0?0:purple>7?7:purple);
            }
        }
        else if (strncmp(line, "nocaps ", 7) == 0) { extern int combat_no_caps; combat_no_caps = atoi(line + 7); }
        else if (strncmp(line, "holdme ", 7) == 0) sscanf(line + 7, "%d %d %d", &cmp_hold_at, &cmp_hold_kind, &cmp_hold_need);   /* tests: "holdme frame kind need" (0 Nevan, 1 Soul Eater, 2 Arachne) */
        else if (strncmp(line, "letgo ", 6) == 0) sscanf(line + 6, "%d %d", &cmp_letgo_at, &cmp_letgo_how);   /* tests: "letgo frame how" (1 let go, 2 thrown) */
        else if (strncmp(line, "hitme ", 6) == 0 && cmp_hitme_count < 8) {
            cmp_hitme[cmp_hitme_count][2] = 500;
            if (sscanf(line + 6, "%d %d %d", &cmp_hitme[cmp_hitme_count][0], &cmp_hitme[cmp_hitme_count][1], &cmp_hitme[cmp_hitme_count][2]) >= 2) ++cmp_hitme_count;
        }
        else if (strncmp(line, "death ", 6) == 0) cmp_death = atoi(line + 6);   /* "death 1": Dante can die in this scene */
        else if (strncmp(line, "keepsession ", 12) == 0) keep_session = atoi(line + 12);
        else if (strncmp(line, "autosave ", 9) == 0) savegame_auto = atoi(line + 9);   /* tests: saves without the dialog */
        else if (strncmp(line, "campaign ", 9) == 0) cmp_campaign = atoi(line + 9);
        else if (strncmp(line, "yelloworbs ", 11) == 0) shop_state.owned[7] = (unsigned char)atoi(line + 11);   /* tests: Yellow Orbs held */
        else if (strncmp(line, "own ", 4) == 0) {   /* "own item count": tests, the shop's items held (0 Vital Star S...) */
            int k, n;
            if (sscanf(line + 4, "%d %d", &k, &n) == 2 && k >= 0 && k < SHOP_ITEMS) cmp_own[k] = n;   /* at frame 1, past any load */
        }
        else if (strncmp(line, "swset ", 6) == 0) sscanf(line + 6, "%f %f %d", &cmp_sw_charge, &cmp_sw_flames, &cmp_sw_frame);   /* "swset charge flames frame": the crest switch */
        else if (strncmp(line, "hurt ", 5) == 0) sscanf(line + 5, "%f %d", &cmp_hurt, &cmp_hurt_frame);   /* "hurt hp frame" */
        else if (strncmp(line, "camyaw ", 7) == 0) cmp_camera_yaw = atoi(line + 7);
        else if (strncmp(line, "testcam ", 8) == 0)
            cmp_test_camera = sscanf(line + 8, "%f %f %f %f %f %f", &cmp_test_eye[0], &cmp_test_eye[1], &cmp_test_eye[2],
                                      &cmp_test_target[0], &cmp_test_target[1], &cmp_test_target[2]) == 6;
        else if (strncmp(line, "faceyaw ", 8) == 0) cmp_face_yaw = atoi(line + 8);
        else if (strncmp(line, "spot ", 5) == 0) sscanf(line + 5, "%d %d", &cmp_spot_x, &cmp_spot_z);
        else if (strncmp(line, "camlock ", 8) == 0) player_stick_yaw_lock = atoi(line + 8) ? (float)cmp_camera_yaw * 0.0174533f : 1000.0f;
        else if (strncmp(line, "turbo ", 6) == 0) cmp_turbo = atoi(line + 6);
        else if (strncmp(line, "ramp ", 5) == 0) bench_step_frames = atoi(line + 5);
        else if (strncmp(line, "rampfrom ", 9) == 0) bench_start = atoi(line + 9);
        else if (strncmp(line, "rampto ", 7) == 0) bench_max = atoi(line + 7);
        else if (strncmp(line, "attack ", 7) == 0) bench_attack = atoi(line + 7);
        else if (strncmp(line, "anim ", 5) == 0) bench_anim = atoi(line + 5);
        else if (strncmp(line, "fire ", 5) == 0) bench_fire = atoi(line + 5);
        else if (strncmp(line,"firefrom ",9)==0)cmp_fire_from=atoi(line+9);
        else if(strncmp(line,"stoponclear ",12)==0)cmp_stop_on_clear=atoi(line+12);
        else if(strncmp(line,"onvergil ",9)==0)cmp_vr_auto_from=atoi(line+9);
        else if (strncmp(line,"onleviathan ",12)==0)cmp_lv_auto_from=atoi(line+12);
        else if (strncmp(line,"swing ",6)==0)sscanf(line+6,"%d %d %d",&cmp_swing,&cmp_swing_from,&cmp_swing_to);
        else if (strncmp(line, "qs ", 3) == 0) bench_quicksilver = atoi(line + 3);
        else if (strncmp(line, "nostage ", 8) == 0) bench_no_stage = atoi(line + 8);
        else if (strncmp(line, "psp_shot ", 9) == 0) { if (cmp_shot_count < 256) cmp_game_shots[cmp_shot_count++] = atoi(line + 9); }
        else if (strncmp(line, "psp_video ", 10) == 0) sscanf(line + 10, "%d %d", &cmp_video_first, &cmp_video_last);
        else if (strncmp(line, "notex ", 6) == 0) bench_no_texture = atoi(line + 6);
        else if (strncmp(line, "nolight ", 8) == 0) bench_no_lighting = atoi(line + 8);
        else if (strncmp(line, "ring ", 5) == 0) bench_ring = atoi(line + 5);
        else if (strncmp(line, "devil ", 6) == 0) bench_devil = atoi(line + 6);
        else if (strncmp(line, "fps ", 4) == 0) cmp_fps = atoi(line + 4);
        else if (strncmp(line, "aionly ", 7) == 0) bench_ai_only = atoi(line + 7);
        else if (strncmp(line, "menu ", 5) == 0) cmp_menu = atoi(line + 5);
        else if (strncmp(line, "movie ", 6) == 0) cmp_movie = atoi(line + 6);
        else if (strncmp(line, "killevery ", 10) == 0) cmp_kill_at = atoi(line + 10);
        else if (strncmp(line, "blobshadow ", 11) == 0) blob_shadow = atoi(line + 11);
        else if (strncmp(line, "enemyblob ", 10) == 0) enemy_blob_shadows(atoi(line + 10));
        else if (strncmp(line, "stylerank ", 10) == 0) sscanf(line + 10, "%d %d", &cmp_style_at, &cmp_style_rank);   /* frame, rank */
        else if (strncmp(line, "dummies ", 8) == 0) { dummy_count = atoi(line + 8); if (dummy_count < 0 || dummy_count > ENEMY_MAX) dummy_count = 1; }
        else if (strncmp(line, "killuntil ", 10) == 0) cmp_kill_until = atoi(line + 10);   /* killevery stops at this frame */
        else if (strncmp(line, "royalcmd ", 9) == 0) { if (cmp_royal_count < 8 && sscanf(line + 9, "%d %d", &cmp_royal_at[cmp_royal_count][0], &cmp_royal_at[cmp_royal_count][1]) == 2) ++cmp_royal_count; }
        else if (strncmp(line, "cylinder ", 9) == 0) { extern int combat_test_cylinder; combat_test_cylinder = atoi(line + 9); }
        else if (strncmp(line, "m18beaten ", 10) == 0) m18_test_beaten((unsigned int)strtoul(line + 10, 0, 16));   /* tests: 403's bosses beaten (hex bits) */
        else if (strncmp(line, "smlayout ", 9) == 0) sm_test_layout(atoi(line + 9));   /* tests: Secret Mission 10's crystals */
        else if (strncmp(line, "breakall ", 9) == 0) cmp_breakall_at = atoi(line + 9);   /* tests: every prop in the room breaks */
        else if (strncmp(line, "nopfx ", 6) == 0) pfx_enable(!atoi(line + 6));   /* tests: no P effects, for comparisons */
        else if (strncmp(line, "fxtest ", 7) == 0) {
            if (cmp_fxtest_count < 16 && sscanf(line + 7, "%d %d %d %d", &cmp_fxtest[cmp_fxtest_count][0], &cmp_fxtest[cmp_fxtest_count][1],
                                              &cmp_fxtest[cmp_fxtest_count][2], &cmp_fxtest[cmp_fxtest_count][3]) == 4) ++cmp_fxtest_count;
        }
        else if (strncmp(line, "vpact ", 6) == 0) {
            if (cmp_vpact_count < 16 && sscanf(line + 6, "%d %d", &cmp_vpact[cmp_vpact_count][0], &cmp_vpact[cmp_vpact_count][1]) == 2) ++cmp_vpact_count;
        }
        else if (strncmp(line, "dact ", 5) == 0) {
            if (cmp_dact_count < 16 && sscanf(line + 5, "%d %d", &cmp_dact[cmp_dact_count][0], &cmp_dact[cmp_dact_count][1]) == 2) ++cmp_dact_count;
        }
        else if (strncmp(line, "bosshits ", 9) == 0) {
            if (cmp_boss_hit_count < 8 && sscanf(line + 9, "%d %d", &cmp_boss_hits[cmp_boss_hit_count][0], &cmp_boss_hits[cmp_boss_hit_count][1]) == 2) ++cmp_boss_hit_count;
        }
        else if (strncmp(line, "mirrorlit ", 10) == 0) sscanf(line + 10, "%d %d", &cmp_mirror_at, &cmp_mirror_k);   /* "mirrorlit frame k": 405's mirror k lit */
        else if (strncmp(line, "germissiles ", 12) == 0) cmp_ger_missiles_at = atoi(line + 12);   /* "germissiles frame": Geryon's 0xb */
        else if (strncmp(line, "bwvolley ", 9) == 0) cmp_bw_volley_at = atoi(line + 9);   /* "bwvolley frame": Beowulf's feathers */
        else if (strncmp(line, "fallenfall ", 11) == 0) cmp_fallen_fall_at = atoi(line + 11);
        else if (strncmp(line, "holywater ", 10) == 0) cmp_holy_water_at = atoi(line + 10);
        else if (strncmp(line, "beamsolve ", 10) == 0) cmp_beam_at = atoi(line + 10);   /* "beamsolve frame": the beam at its end */
        else if (strncmp(line, "m6lit ", 6) == 0) cmp_m6_lit_at = atoi(line + 6);   /* "m6lit frame": 124's switches lit */
        else if (strncmp(line, "sandat ", 7) == 0) sscanf(line + 7, "%d %d", &cmp_sand_at, &cmp_sand_to);   /* "sandat frame n": 404's timer and sand on to n */
        else if (strncmp(line, "demo ", 5) == 0) cmp_demo = atoi(line + 5);
        else if (strncmp(line, "forceclear ", 11) == 0) cmp_force_clear = atoi(line + 11);
        else if (strncmp(line, "allmovies ", 10) == 0) cmp_all_movies = atoi(line + 10);   /* "demo n": play demo n from the start (demo.c) */
        else if (strncmp(line, "nodemo", 6) == 0) cmp_no_demo = 1;
        else if (strncmp(line, "aivalue ", 8) == 0) cmp_ai_value = (float)atof(line + 8);
        else if (strncmp(line, "arforce ", 8) == 0) sscanf(line + 8, "%d %d", &cmp_force_at, &cmp_force_state);   /* "arforce frame state" */
        else if (strncmp(line, "camat ", 6) == 0) cmp_camat_on = sscanf(line + 6, "%f %f %f %f %f %f", &cmp_camat[0], &cmp_camat[1], &cmp_camat[2], &cmp_camat[3], &cmp_camat[4], &cmp_camat[5]) == 6;
        else if (strncmp(line, "trim ", 5) == 0) sscanf(line + 5, "%d %d", &cmp_trim_at, &cmp_trim_keep);   /* "trim frame n": keep n enemies */
        else if (strncmp(line, "fastwaves ", 10) == 0) cmp_fastwaves = atoi(line + 10);
        else if (strncmp(line, "creditsat ", 10) == 0) cmp_credits_at = atoi(line + 10);   /* tests: M20's street from this frame */
        else if (strncmp(line, "bpstart ", 8) == 0) sscanf(line+8,"%d %d %d %d",&cmp_bp_floor,&cmp_bp_visits,&cmp_bp_boss,&cmp_bp_group);
        else if (strncmp(line, "bpwarp ", 7) == 0 && cmp_bp_warps<32) {
            if (sscanf(line+7,"%d %d",&cmp_bp_warp[cmp_bp_warps][0],&cmp_bp_warp[cmp_bp_warps][1])==2) ++cmp_bp_warps;
        }
        else if (strncmp(line, "creditskills ", 13) == 0) cmp_credits_kills = atoi(line + 13);   /* tests: ... with these kills */
        else if (strncmp(line, "events ", 7) == 0) cmp_events_play = atoi(line + 7);   /* 1: play the scripts' events */
        else if (strncmp(line, "clearminions ", 13) == 0) cmp_clear_minions = atoi(line + 13);
        else if (strncmp(line, "nosky ", 6) == 0) stage_test_sky_off(atoi(line + 6));
        else if (strncmp(line, "notrace ", 8) == 0) cmp_no_trace = atoi(line + 8);
        else if (strncmp(line, "heapleave ", 10) == 0) cmp_heap_leave = atoi(line + 10);   /* tests: from frame 2, hold all but this many KB of the heap */
        else if (strncmp(line, "mshot ", 6) == 0) { if (menu_shot_count < MENU_SCRIPT_MAX) menu_shots[menu_shot_count++] = atoi(line + 6); }
        else if (strncmp(line, "gigaorb ", 8) == 0) { if (cmp_orb_count < 8) cmp_orb_at[cmp_orb_count++] = atoi(line + 8); }
        else if (strncmp(line, "onboss ", 7) == 0) sscanf(line + 7, "%d %d", &cmp_onboss_from, &cmp_onboss_part);
        else if (strncmp(line, "place ", 6) == 0) {
            if (cmp_place_count < CMP_MAX_PLACES && sscanf(line + 6, "%d %f %f %f %f %f", &cmp_place_frame[cmp_place_count], &cmp_place[cmp_place_count][0], &cmp_place[cmp_place_count][1],
                                               &cmp_place[cmp_place_count][2], &cmp_place[cmp_place_count][3], &cmp_place[cmp_place_count][4]) >= 5) ++cmp_place_count;
        }
        else if (strncmp(line, "gotoroom ", 9) == 0) {
            if (cmp_goto_count < 16 && sscanf(line + 9, "%d %d", &cmp_goto[cmp_goto_count][0], &cmp_goto[cmp_goto_count][1]) == 2) ++cmp_goto_count;
        }
        else if (strncmp(line, "gkey ", 5) == 0) {
            char name[12];
            if (game_key_count < MENU_SCRIPT_MAX && sscanf(line + 5, "%11s %d", name, &game_keys[game_key_count].frame) == 2) {
                game_keys[game_key_count].button = menu_button(name);
                ++game_key_count;
            }
        }
        else if (strncmp(line, "mkey ", 5) == 0) {
            char name[12];
            if (menu_key_count < MENU_SCRIPT_MAX && sscanf(line + 5, "%11s %d", name, &menu_keys[menu_key_count].frame) == 2) {
                menu_keys[menu_key_count].button = menu_button(name);
                ++menu_key_count;
            }
        }
        else if (strncmp(line, "hit ", 4) == 0) {
            if (cmp_hit_count < 16 && sscanf(line + 4, "%d %d", &cmp_hits[cmp_hit_count][0], &cmp_hits[cmp_hit_count][1]) == 2) ++cmp_hit_count;
        }
        else if (strncmp(line,"lvcharge ",9)==0 && cmp_lv_charge_count<8) {
            int n=cmp_lv_charge_count;
            if(sscanf(line+9,"%d %d %f",&cmp_lv_charge[n].frame,&cmp_lv_charge[n].part,&cmp_lv_charge[n].amount)==3)++cmp_lv_charge_count;
        }
        else if (strncmp(line, "aitrace ", 8) == 0) bench_trace = atoi(line + 8);
        else if (strncmp(line, "enemyaudit ", 11) == 0) cmp_enemy_audit = atoi(line + 11);
        else if (strncmp(line, "enemystress ", 12) == 0) cmp_enemy_stress = atoi(line + 12);
        else if (strncmp(line, "auditfast ", 10) == 0) cmp_audit_fast = atoi(line + 10);
        else if (strncmp(line, "auditroom ", 10) == 0 && cmp_audit_room_count < 128) {
            int n = cmp_audit_room_count;
            if (sscanf(line+10,"%d %d %d %d",&cmp_audit_rooms[n].frame,&cmp_audit_rooms[n].mission,
                       &cmp_audit_rooms[n].room,&cmp_audit_rooms[n].start) == 4 &&
                cmp_audit_rooms[n].mission >= 1 && cmp_audit_rooms[n].mission <= MISSION_COUNT) ++cmp_audit_room_count;
        }
        else if (strncmp(line, "melee ", 6) == 0) cmp_melee = atoi(line + 6);
        else if (strncmp(line, "ownall ", 7) == 0) cmp_ownall = atoi(line + 7);
        else if (strncmp(line, "progression ", 12) == 0) cmp_progression = atoi(line + 12);   /* tests: the save's Dante */
        else if (strncmp(line, "m6got ", 6) == 0) cmp_m6_got = atoi(line + 6);
        else if (strncmp(line, "lineup ", 7) == 0) cmp_lineup = atoi(line + 7);
        else if (strncmp(line, "noblend ", 8) == 0) { extern int model_blend_off; model_blend_off = atoi(line + 8); }
        else if (strncmp(line, "demoshot ", 9) == 0) { if (cmp_demo_shot_count < 32) cmp_demo_shots[cmp_demo_shot_count++] = atoi(line + 9); }
        else if (strncmp(line, "demohide ", 9) == 0) { extern int demo_hide_slot; demo_hide_slot = atoi(line + 9); }
        else if (strncmp(line, "nearcull ", 9) == 0) { extern int near_cull_on; near_cull_on = atoi(line + 9); }
        else if (strncmp(line, "nearclip ", 9) == 0) { extern int near_clip_off; near_clip_off = !atoi(line + 9); }
        else if (strncmp(line, "rawfov ", 7) == 0) demo_raw_fov = atoi(line + 7);   /* tests: 1 passes channel 12 raw */
        else if (strncmp(line, "nofog ", 6) == 0) demo_no_fog = atoi(line + 6);     /* tests: 1 leaves GFG off */
        else if (strncmp(line, "nopost ", 7) == 0) demo_no_post = atoi(line + 7);   /* tests: 1 no ScrEfc blur / glow */
        else if (strncmp(line, "allcleared ", 11) == 0) cmp_all_cleared = atoi(line + 11);   /* tests: every mission cleared at rank N on the mode */
        else if (strncmp(line, "goldorb ", 8) == 0) cmp_gold_orbs = atoi(line + 8);   /* tests: Gold Orb mode with N Gold Orbs (-1 Yellow) */
        else if (strncmp(line, "nvweapon ", 9) == 0) cmp_nvweapon = atoi(line + 9);   /* tests: Vergil mode's weapon */
        else if (strncmp(line, "nvsword ", 8) == 0) cmp_nvsword = atoi(line + 8);   /* tests: Vergil mode's summoned sword */
        else if (strncmp(line, "character ", 10) == 0) cmp_character = atoi(line + 10);   /* tests: 3 Vergil mode */
        else if (strncmp(line, "costume ", 8) == 0) cmp_costume = atoi(line + 8);   /* tests: the costume (0x1d0d7c6) */
        else if (strncmp(line, "bootnotice ", 11) == 0) cmp_boot_notice = atoi(line + 11);   /* tests: the boot's notice and Dolby */
        else if (strncmp(line, "devilgauge ", 11) == 0) { extern float enemy_devil_test; enemy_devil_test = (float)atof(line + 11); }   /* tests: every gauge set to N at a spawn */
        else if (strncmp(line, "glowall ", 8) == 0) demo_glow_all = atoi(line + 8);   /* tests: SGA / BGA on every pixel */
        else if (strncmp(line, "debugat ", 8) == 0) cmp_debug_at = atoi(line + 8);   /* tests: the debug menu opens at frame N */
        else if (strncmp(line, "realdt ", 7) == 0) cmp_realdt = atoi(line + 7);
        else if (strncmp(line, "spin ", 5) == 0) sscanf(line + 5, "%f %d %d", &cmp_spin_rate, &cmp_spin_from, &cmp_spin_to);
        else if (strncmp(line, "walkto ", 7) == 0 && cmp_walk_count < CMP_MAX_WALKS) {
            if (sscanf(line + 7, "%f %f %d %d", &cmp_walks[cmp_walk_count].x, &cmp_walks[cmp_walk_count].z,
                       &cmp_walks[cmp_walk_count].first, &cmp_walks[cmp_walk_count].last) == 4) ++cmp_walk_count;
        }
        else if (strncmp(line, "startroom ", 10) == 0) sscanf(line + 10, "%d %d", &cmp_start_room, &cmp_start_pos);
        else if (strncmp(line, "cleared ", 8) == 0) { if (cmp_cleared_count < 8) cmp_cleared[cmp_cleared_count++] = atoi(line + 8); }
        else if (strncmp(line, "item ", 5) == 0) { if (cmp_item_count < 8 && sscanf(line + 5, "%d %d", &cmp_item[cmp_item_count][0], &cmp_item[cmp_item_count][1]) == 2) ++cmp_item_count; }
        else if (strncmp(line, "orbs ", 5) == 0) shop_state.red_orbs = atoi(line + 5);
        else if (strncmp(line, "kind ", 5) == 0) { int kind=atoi(line+5);dummy_kind=kind==ENEMY_VANGUARD||kind==ENEMY_VERGIL||kind==ENEMY_GERYON||kind==ENEMY_DOPPELGANGER||kind==ENEMY_ARKHAM||kind==ENEMY_LEVIATHAN?kind:kind%ENEMY_KIND_TOTAL;enemy_set_dummy_kind(dummy_kind); }
        else if (strncmp(line, "gun ", 4) == 0) cmp_gun = atoi(line + 4);
        else if ((cmp_events[cmp_event_count].every = 0, sscanf(line, "%11s %d %d %d", cmp_events[cmp_event_count].button, &cmp_events[cmp_event_count].first, &cmp_events[cmp_event_count].last, &cmp_events[cmp_event_count].every)) >= 3) ++cmp_event_count;
    }
    fclose(f);
    /* Runs may go past the per-frame log (CMP_MAX_FRAMES): it keeps their first frames (Mission 20 whole needs ~30000). */
    if (cmp_frames > 4 * CMP_MAX_FRAMES) cmp_frames = 4 * CMP_MAX_FRAMES;
}
static int cmp_seen_frame = -1;   /* the last frame cmp_pad ran */
static void cmp_pad(int frame, PlayerInput *input) {
    int i;
    if(cmp_swing>0 && frame>=cmp_swing_from && frame<=cmp_swing_to && frame%cmp_swing==0) {input->melee=1;input->melee_held=1;}
    if (bench_fire && frame>=cmp_fire_from && frame % bench_fire == 0) { input->gun = 1; input->gun_held = 1; }
    if (cmp_spin_rate != 0.0f && frame >= cmp_spin_from && frame <= cmp_spin_to) {
        float a = (float)(frame - cmp_spin_from) * cmp_spin_rate * 0.0174533f;
        input->stick_x = sinf(a); input->stick_y = cosf(a);
    }
    for (i = 0; i < cmp_walk_count; ++i) {
        float wx = cmp_walks[i].x - cmp_px, wz = cmp_walks[i].z - cmp_pz, l = sqrtf(wx * wx + wz * wz);
        float s = sinf(cmp_cam_yaw), c = cosf(cmp_cam_yaw);
        if (frame < cmp_walks[i].first || frame > cmp_walks[i].last || l < 25.0f) continue;
        wx /= l; wz /= l;
        /* player.c's stick_world, turned back into the stick */
        input->stick_y = s * wx + c * wz;
        input->stick_x = -c * wx + s * wz;
    }
    for (i = 0; i < cmp_event_count; ++i) {
        const char *b = cmp_events[i].button;
        /* A press whose frame a slow frame stepped over still lands, on the next one. */
        int pressed = cmp_events[i].first <= frame && cmp_events[i].first > cmp_seen_frame;
        if (cmp_events[i].every > 0 && frame >= cmp_events[i].first && frame <= cmp_events[i].last) {
            /* "button first last every": a press each n frames, released between (a mash). */
            int k = (frame - cmp_events[i].first) / cmp_events[i].every, seen = (cmp_seen_frame - cmp_events[i].first) / cmp_events[i].every;
            pressed = cmp_seen_frame < cmp_events[i].first || k != seen;
            if (!pressed) continue;
        }
        int held = pressed || (frame >= cmp_events[i].first && frame <= cmp_events[i].last);
        if (!held) continue;
        if (!strcmp(b, "lup")) input->stick_y = 1.0f;
        else if (!strcmp(b, "ldown")) input->stick_y = -1.0f;
        else if (!strcmp(b, "lleft")) input->stick_x = -1.0f;
        else if (!strcmp(b, "lright")) input->stick_x = 1.0f;
        else if (!strcmp(b, "r1")) input->lock_on = 1;
        else if (!strcmp(b, "devil") || !strcmp(b, "l3")) input->devil = pressed;
        else if (!strcmp(b, "menu_start") && pressed) debug_pressed |= PSP_CTRL_START;
        else if (!strcmp(b, "menu_cross") && pressed) debug_pressed |= PSP_CTRL_CROSS;
        else if (!strcmp(b, "menu_down") && pressed) debug_pressed |= PSP_CTRL_DOWN;
        else if (!strcmp(b, "menu_right") && pressed) debug_pressed |= PSP_CTRL_RIGHT;
        else if (!strcmp(b, "menu_r") && pressed) debug_pressed |= PSP_CTRL_RTRIGGER;
        else if (!strcmp(b, "menu_up") && pressed) debug_pressed |= PSP_CTRL_UP;         /* tests: the menus' other keys (Status > Map) */
        else if (!strcmp(b, "menu_left") && pressed) debug_pressed |= PSP_CTRL_LEFT;
        else if (!strcmp(b, "menu_circle") && pressed) debug_pressed |= PSP_CTRL_CIRCLE;   /* tests: R in the menus (Status > Equip's side) */
        else if (!strcmp(b, "select")) input->taunt = pressed;
        else if (!strcmp(b, "lmelee")) input->next_melee = pressed;   /* L tapped: the next melee weapon */
        else if (!strcmp(b, "lgun")) input->next_gun = pressed;       /* L + square: the next gun */
        else if (!strcmp(b, "wheel")) input->weapon_wheel = 1;        /* L held */
        else if (!strcmp(b, "cross")) { input->jump = pressed; input->jump_held = 1; }
        else if (!strcmp(b, "triangle")) { input->melee = pressed; input->melee_held = 1; }
        else if (!strcmp(b, "square")) { input->gun = pressed; input->gun_held = 1; }
        else if (!strcmp(b, "circle")) { input->style_action = pressed; input->style_held = 1; }
        else if (!strncmp(b, "style", 5) && pressed) input->style = atoi(b + 5);
        /* As on the real pad, a face button's press also reaches what reads the pad itself: doors, the
         * statue's prompt. */
        if (pressed) {
            if (!strcmp(b, "circle")) debug_pressed |= PSP_CTRL_CIRCLE;
            else if (!strcmp(b, "cross")) debug_pressed |= PSP_CTRL_CROSS;
            else if (!strcmp(b, "triangle")) debug_pressed |= PSP_CTRL_TRIANGLE;
            else if (!strcmp(b, "square")) debug_pressed |= PSP_CTRL_SQUARE;
        }
    }
    cmp_seen_frame = frame;
} int focus_weapons;  /* "weapons": each melee weapon and gun, sheathed, then swung / drawn */
#define WEAPONS_STEP 100
#define WEAPONS_FRAMES (WEAPONS_STEP * 5 + 10)
/* "plink": locked on and standing, single shots with gaps; reports the biggest
 * per-frame jump of any bone, overall and around the shots. */
static int focus_plink;
static float plink_prev[DMC3_BONE_COUNT][3], plink_max_jump;
static int plink_max_frame, plink_max_bone;
static void plink_measure(const Pose *p, int frame) {
    int b, k;
    if (frame > 30) {
        for (b = 0; b < DMC3_BONE_COUNT; ++b) {
            float d = 0.0f;
            for (k = 0; k < 3; ++k) {
                float e = p->world_pos[b][k] - plink_prev[b][k];
                d += e * e;
            }
            d = sqrtf(d);
            if (d > plink_max_jump) { plink_max_jump = d; plink_max_frame = frame; plink_max_bone = b; }
        }
    }
    memcpy(plink_prev, p->world_pos, sizeof(plink_prev));
}
/* yaw relative to Dante's facing (0 = behind him), camera distance, and heights. */
static const struct { int frame; float yaw, dist, eye, look; const char *name; } coat_shots[] = {
    {60, 0.0f, 190.0f, 110.0f, 85.0f, "FOCUS_COAT_BACK.BMP"}, {70, 3.1416f, 190.0f, 110.0f, 85.0f, "FOCUS_COAT_FRONT.BMP"},
    {80, 1.5708f, 190.0f, 110.0f, 85.0f, "FOCUS_COAT_SIDE.BMP"}, {90, -1.5708f, 190.0f, 110.0f, 85.0f, "FOCUS_COAT_SIDE2.BMP"},
    /* Close-ups: the frame is only 480x272, so get near what's being judged. */
    {100, 3.1416f, 75.0f, 40.0f, 35.0f, "FOCUS_COAT_HEMFRONT.BMP"}, {110, 0.0f, 75.0f, 40.0f, 35.0f, "FOCUS_COAT_HEMBACK.BMP"},
    {120, 1.5708f, 75.0f, 40.0f, 35.0f, "FOCUS_COAT_HEMSIDE.BMP"}, {130, 0.0f, 70.0f, 125.0f, 120.0f, "FOCUS_COAT_WAISTBACK.BMP"},
    {140, 3.1416f, 70.0f, 125.0f, 120.0f, "FOCUS_COAT_WAISTFRONT.BMP"},
    {225, 1.5708f, 190.0f, 110.0f, 85.0f, "FOCUS_COAT_RUN.BMP"}, {240, 0.0f, 190.0f, 110.0f, 85.0f, "FOCUS_COAT_RUNBACK.BMP"},
    {262, 1.5708f, 75.0f, 40.0f, 35.0f, "FOCUS_COAT_RUNHEM.BMP"}, {290, 1.5708f, 190.0f, 110.0f, 85.0f, "FOCUS_COAT_STOP.BMP"},
    {340, 0.0f, 190.0f, 110.0f, 85.0f, "FOCUS_COAT_SETTLED.BMP"},
};
static void focus_coat_camera(const Player *p, FollowCamera *c, int frame) {
    /* A tripod near Dante, at an angle relative to his facing. */
    float yaw = p->yaw, dist = 190.0f, eye = 110.0f, look = 85.0f;
    unsigned int i;
    for (i = 0; i < sizeof(coat_shots) / sizeof(coat_shots[0]); ++i) {
        if (frame <= coat_shots[i].frame) {
            yaw += coat_shots[i].yaw;
            dist = coat_shots[i].dist;
            eye = coat_shots[i].eye;
            look = coat_shots[i].look;
            break;
        }
    }
    c->x = p->x - sinf(yaw) * dist;
    c->y = p->y + eye;
    c->z = p->z - cosf(yaw) * dist;
    c->tx = p->x;
    c->ty = p->y + look;
    c->tz = p->z;
}

static void focus_pad(int frame, PlayerInput *input) {
    int leg = (frame - 20) / FOCUS_LEG;
    memset(input, 0, sizeof(*input));
    input->style = -1;
    if (focus_coat) {
        if (frame >= 145 && frame < 265) input->stick_y = 1.0f;
        return;
    }
    if (focus_hud) {
        input->lock_on = frame >= 40;
        return;
    }
    if (focus_cmp) {
        cmp_pad(frame, input);
        return;
    }
    if (focus_weapons) {
        /* Each step: sheathed at frame 10, a melee press at 25, drawn gun from 45. */
        int t = frame % WEAPONS_STEP;
        if (t == 25) input->melee = 1;
        if (t >= 75) input->lock_on = 1;
        if (t == 5 && frame > WEAPONS_STEP) { input->next_melee = 1; input->next_gun = 1; }
        return;
    }
    if (focus_plink) {
        input->lock_on = frame >= 10;
        if (frame == 60 || frame == 120 || frame == 180) input->gun = 1;
        return;
    }
    if (frame < 10) return;
    input->lock_on = 1;
    /* R alone: strafe with no shots. Then standing shots, alternating guns. */
    if (frame >= FOCUS_FIRE_START && (frame - FOCUS_FIRE_START) % 8 == 0) input->gun = 1;
    if (frame < 20 || leg > 3) return;
    input->stick_x = focus_stick[leg][0];
    input->stick_y = focus_stick[leg][1];
}

/* Focus scenes: hold on this frame until tools/test_focus.ps1 has captured the
 * emulator's window (the renderer's full resolution, not the PSP's 480x272). */
static const char *focus_pending;
static void focus_hold(const char *name) {
    char path[320];
    FILE *f;
    int wait;
    sceDisplayWaitVblankStart();
    path_in_game_dir(path, sizeof(path), "FOCUS_SHOT.TXT");
    f = fopen(path, "w");
    if (!f) return;
    fputs(name, f);
    fclose(f);
    for (wait = 0; wait < 400 && game_file_exists("FOCUS_SHOT.TXT"); ++wait) sceKernelDelayThread(25000);
}

/* ---- Main --------------------------------------------------------------- */

/* Leave the menus for a mission: its stage, with Dante at its start and enemies around him. */
/* Starting camera: behind Dante if that's clear, otherwise the clearest nearby angle
 * (st001 spawns in the office doorway, where "behind" is inside the building). */
static void start_camera(const Player *player, FollowCamera *camera) {
    float best_yaw = camera->yaw, best_score = -1.0f, offset;
    if (!stage_loaded()) return;
    /* The game's start-up placement for the room (camera.c). */
    camera_start(player, camera);
    if (camera->fov > 0.0f) return;
    for (offset = 0.0f; offset < 6.28f; offset += 0.3927f) {
        int side;
        for (side = -1; side <= 1; side += 2) {
            float yaw = player->yaw + offset * (float)side, t = 1.0f, score;
            float a[3] = {player->x, player->y + CAMERA_TARGET_HEIGHT, player->z};
            float b[3] = {player->x - sinf(yaw) * CAMERA_DISTANCE, player->y + CAMERA_HEIGHT,
                          player->z - cosf(yaw) * CAMERA_DISTANCE};
            if (!stage_raycast(a, b, &t)) t = 1.0f;
            score = t - offset * 0.04f;  /* prefer angles near "behind" */
            /* Past a doorway there's a wall the collision doesn't see, and no floor. */
            {
                float gy;
                if (!stage_floor(b[0], player->y + 150.0f, b[2], 0.0f, &gy) || fabsf(gy - player->y) > 200.0f) score -= 1.0f;
            }
            if (score > best_score) { best_score = score; best_yaw = yaw; }
        }
    }
    camera->yaw = camera->target_yaw = best_yaw;
    camera->x = player->x - sinf(best_yaw) * CAMERA_DISTANCE;
    camera->z = player->z - cosf(best_yaw) * CAMERA_DISTANCE;
    camera->y = player->y + CAMERA_HEIGHT;
    /* A room change or scripted placement must discard the previous room's camera leash. */
    camera->free_x = camera->x;
    camera->free_z = camera->z;
    camera->clip = 1.0f;
    camera->tx = camera->last_x = player->x;
    camera->tz = camera->last_z = player->z;
    camera->ty = player->y + CAMERA_TARGET_HEIGHT;
    camera->lead_x = camera->lead_z = 0.0f;
}

/* The game's encounter scripts run here. Classes without their own port spawn as Prides; the ported
 * enemies and bosses (Cerberus, Gigapede, Vanguard, ...) are listed in docs/GAME_FLOW.md. */
static int mission_room = ROOM_NONE, script_at;
static const RoomScript *active_room_script;
static int m8_boss_started;
static float m20_ending_frames;
static int m20_boss_defeated;
static int m8_clears_seen;
static float script_wait;
static int script_waiting_alive, doors_armed;
static int bp_portal_fx[3];
/* The Palace's boss exits that warp (433, 436, 448, 449): their set 200, a STAY with V487 (one in every such room's
 * pack: native bank 29) and two SE sets, the room bank's 83 once and 82 every 90 frames (bank 40), switched on by the
 * clear's gimmick_cmd0c [200, 0] (EventTbl21). */
static int bp_warp_fx;
static float bp_warp_sound;
static int bp_warp_at(int room, float at[3]) {
    switch (room) {
    case 433: at[0] = 2500.0f; at[1] = 2.0f; at[2] = 2500.0f; return 1;
    case 436: at[0] = 2500.0f; at[1] = 105.0f; at[2] = 2500.0f; return 1;
    case 448: case 449: at[0] = 3502.0f; at[1] = 500.0f; at[2] = 3513.0f; return 1;
    }
    return 0;
}
#define ROOMS_MAX 256
static unsigned char rooms_cleared[ROOMS_MAX / 8];   /* this mission: a room's fight doesn't come back */
static int room_is_cleared(int r) { return r >= 0 && r < ROOMS_MAX && (rooms_cleared[r >> 3] >> (r & 7) & 1); }
static void room_set_cleared(int r) { if (r >= 0 && r < ROOMS_MAX) rooms_cleared[r >> 3] |= (unsigned char)(1 << (r & 7)); }
static float mission_clear_wait;
static int mission_stage;
static MenuChoice mission_choice;
static int mission_difficulty(void) { return game_difficulty(); }   /* the game's byte (0x1d0d73c): 0-4 */
static void menu_test_shot(int frame) {
    int i;
    for (i = 0; i < menu_shot_count; ++i) {
        if (menu_shots[i] == frame) {
            char name[32];
            snprintf(name, sizeof(name), "MENU_%d.BMP", frame);
            capture_frame(menu_draw_buffer, name);
        }
    }
}
static void movie_test_shot(int frame) {
    static int count;
    if (frame == cmp_movie - 5) {
        char name[32];
        snprintf(name, sizeof(name), "MENU_MOVIE%d.BMP", count++);
        capture_frame(menu_draw_buffer, name);
    }
}

/* A cutscene, if it's been converted (tools/prepare_movies.py); tests cut them short with "movie n". */
static void play_movie(const char *name) {
    char path[320];
    int shown, late, decode_max, played;
    unsigned int elapsed_ms, audio_ms;
    FILE *report;
    if (cmp_menu && !cmp_movie) return;
    path_in_game_dir(path, sizeof(path), name);
    music_mute(1);
    boot_log("movie %s: start", name);
    played = movie_play(path, &menu_draw_buffer, cmp_movie, cmp_menu ? movie_test_shot : NULL);
    boot_log("movie %s: done (%d)", name, played);
    if (!played && movie_last_error() == 0xa110c) {
        /* No room on the heap: once a room has loaded, the stage buffer holds nearly all of it (stage.c takes it whole,
         * so later rooms don't break it up). The movie plays in that buffer, and the stage is read back after. */
        unsigned int lent_size;
        void *lent = stage_borrow(&lent_size);
        if (lent) {
            movie_use_memory(lent, lent_size);
            played = movie_play(path, &menu_draw_buffer, cmp_movie, cmp_menu ? movie_test_shot : NULL);
            stage_restore();
        }
    }
    if (!played) {
        music_mute(0);
        path_in_game_dir(path, sizeof(path), "MOVIE_STATS.TXT");
        report = fopen(path, "a");
        if (report) {
            size_t free_bytes, largest;
            heap_probe(&free_bytes, &largest);   /* 0xa110c is an allocation that failed: what the heap had */
            fprintf(report, "%s failed error=%08x heap free_kb=%u largest_kb=%u\n", name, (unsigned int)movie_last_error(),
                    (unsigned)(free_bytes / 1024u), (unsigned)(largest / 1024u));
            fclose(report);
        }
        return;
    }
    music_mute(0);
    movie_stats(&shown, &late, &decode_max);
    movie_timing(&elapsed_ms, &audio_ms);
    path_in_game_dir(path, sizeof(path), "MOVIE_STATS.TXT");
    report = fopen(path, "a");
    if (report) { fprintf(report, "%s shown=%d late=%d decode_max_us=%d error=%08x elapsed=%ums audio=%ums\n", name, shown, late, decode_max, (unsigned int)movie_last_error(), elapsed_ms, audio_ms); fclose(report); }
}

/* Tests ("allmovies n"): every movie in MOVIES/ in turn, as the game opens them (play_movie), from where it stands. */
static void play_every_movie(void) {
    char dir[320];
    SceIoDirent entry;
    SceUID d;
    path_in_game_dir(dir, sizeof dir, "MOVIES");
    d = sceIoDopen(dir);
    if (d < 0) return;
    memset(&entry, 0, sizeof entry);
    while (sceIoDread(d, &entry) > 0) {
        size_t n = strlen(entry.d_name);
        if (n > 4 && n < 24 && !strcmp(entry.d_name + n - 4, ".MOV")) {
            char name[40];
            snprintf(name, sizeof name, "MOVIES/%s", entry.d_name);
            play_movie(name);
        }
        memset(&entry, 0, sizeof entry);
    }
    sceIoDclose(d);
}

/* ---- A room's gimmicks in a mission: its lift, the mission's goal item, doors held shut by the event
 * script's flags. See tools/gen_rooms.py. */
static int lift_index = -1, lift_on;   /* this room's lift, and whether its switch has been struck */
static int lift_dir, lift_rearm;       /* an elevator: which way it goes next, and stepped off since */
static float elevator_left[16];         /* where each elevator was left this mission (0: not yet) */
/* A catapult's flight: from one super jump pad to the next (or the top level), horizontal speed per second. */
static int pad_flight;
static float pad_vx, pad_vz;
static struct { float from[3], to[3], elapsed, duration, up; } highfly_hop;
static float lift_y;
/* Where a start point has no floor under it (110's, at the top of 103's lift shaft, stands on a gimmick
 * that isn't in the stage's collision): a pad there, at the start's height. */
static int pad_on;
static float pad[3];
#define PAD_RADIUS 220.0f
/* CStageSetLift (update FUN_003e43c0, by the set's type): type 2 (103) rises and falls 5 cm a frame
 * (FUN_003e45b0 states 3 and 4); types 4 and 5 (113, 603, the riding lifts; FUN_003e4e40 state 3) climb 2.5, 2.3,
 * 2.1, 1.9, 1.5 or 1.0 cm a frame by how many enemies are on it (FUN_003e5d30; six or more stop it) and drop back
 * 8 cm a frame once Dante has fallen off (state 4). */
#define LIFT_SPEED (5.0f * 60.0f)
#define RIDING_FALL_SPEED (8.0f * 60.0f)
static float riding_lift_speed(int aboard) {
    static const float per_frame[6] = {2.5f, 2.3f, 2.1f, 1.9f, 1.5f, 1.0f};
    return aboard >= 6 ? 0.0f : per_frame[aboard] * 60.0f;
}
#define LIFT_STEP 60.0f
static const RoomLift *room_lift(void) { return lift_index >= 0 ? &room_lifts[lift_index] : 0; }
/* Is (x, z) over the lift's top? */
static int over_lift(const RoomLift *l, float x, float z) {
    float a = -l->yaw * 0.0174533f, dx = x - l->x, dz = z - l->z;
    float lx = dx * cosf(a) - dz * sinf(a), lz = dx * sinf(a) + dz * cosf(a);
    return fabsf(lx) < l->half_x && fabsf(lz) < l->half_z;
}
static int room_number(int r) { return r >= 0 ? atoi(rooms[r].file + 5) : -1; }   /* "ROOM_122.BIN" is 122 */
static int room_named(const char *file) {
    int i;
    for (i = 0; i < (int)DP_COUNT_rooms; ++i) if (!strcmp(rooms[i].file, file)) return i;
    return -1;
}
/* Key items (CItemKey) this mission: 0 not got, 1 got, 2 used. Where they lie, where they're used, and what waits
 * on them come from the event script (tools/gen_rooms.py KEY_ITEMS, ITEM_USES, ITEM_HOLDS, ITEM_GATES). */
#define ITEM_ID_MAX 64
static unsigned char item_state[ITEM_ID_MAX];
static void items_reset(int mission) {
    int i;
    memset(item_state, 0, sizeof item_state);
    for (i = 0; i < START_ITEM_COUNT; ++i) if (start_items[i][0] == mission) item_state[start_items[i][1]] = 1;
    for (i = 0; i < cmp_item_count; ++i) if (cmp_item[i][0] >= 0 && cmp_item[i][0] < ITEM_ID_MAX) item_state[cmp_item[i][0]] = (unsigned char)cmp_item[i][1];
}
static int item_is(int id, int state) { return id >= 0 && id < ITEM_ID_MAX && item_state[id] == state; }
static int msg_item_got(int id) { return item_is(id, 1); }   /* messages.c asks */
/* The event blocks' side (messages.c): the room he came from, whether a fight was on in this visit, and the
 * warps an event makes (59: to a POS record; 5b: to a spot). */
static int msg_prev_room = -1, msg_room_fought;
static Player *msg_player;
static void msg_place(float x, float y, float z, float yaw_deg) {
    float g;
    if (!msg_player) return;
    msg_player->x = x; msg_player->z = z;
    msg_player->y = stage_floor(x, y + 50.0f, z, 0.0f, &g) && fabsf(g - y) < 200.0f ? g : y;
    msg_player->yaw = yaw_deg * 0.0174532925f;
    msg_player->vy = 0.0f;
    msg_player->on_ground = 1;
    combat_reset(&combat);
}
static void msg_warp_pos(int pos) {
    if (mission_room == ROOM_NONE || pos < 0 || pos >= camera_start_count()) return;
    msg_place(rooms[mission_room].starts[pos][0], rooms[mission_room].starts[pos][1], rooms[mission_room].starts[pos][2],
              rooms[mission_room].starts[pos][3]);
}
/* EventTbl blocks' ops that messages.c hands on: Mission 19's 404 runs its hourglass from them (mission19.c), and
 * its spawn_group / op 42 / op 53 start a group of the room's EST or remove every enemy. A group started this way
 * replaces the room's script (as a spawn_group replaces the group running: FUN_002fae40). */
static int script_restarted;
static void seal_script_op(int op, int a, int b);
static int seal_gimmick_on(int gimmick);
static void msg_script_op(int op, int a, int b, int c, int d, int skipping) {
    int r;
    if (!mission_mode) return;
    seal_script_op(op, a, b);   /* a switch's seal: its door (op 33), unlocked (op 45) */
    if (mission_choice.mission != 19) return;
    r = m19_script_op(op, a, b, c, d, skipping);
    if (r & M19_REMOVE) enemy_trim(0);
    if ((r & M19_SPAWN) && (r >> 8) < 3) {
        active_room_script = &m19_404_groups[r >> 8][game_difficulty()];
        script_at = 0; script_wait = 0.0f; script_waiting_alive = -1;
        script_restarted = 1;
    }
}
static int msg_timer_out(void) { return mission_mode && mission_choice.mission == 19 && m19_timer_out(); }
static void msg_fill_env(MsgEnv *env, Player *player, int examine, int fight_done) {
    memset(env, 0, sizeof *env);
    env->timer_out = msg_timer_out;
    env->script_op = msg_script_op;
    env->gimmick_on = seal_gimmick_on;
    env->x = player->x; env->y = player->y; env->z = player->z;
    env->examine = examine;
    env->enemies_left = enemy_alive_count();
    env->item_got = msg_item_got;
    /* Op 17 (FUN_0020e510): no enemy left and the group's count killed, and only once a group has been
     * started (enemy manager +0x1b); the port's own waves stand for the groups. */
    env->cleared = msg_room_fought && fight_done && env->enemies_left == 0;
    env->prev_room = msg_prev_room;
    env->player = player;
    env->warp_pos = msg_warp_pos;
    env->warp = msg_place;
}
/* Inside an EVE area: its four corners (either winding), and from its floor up its height (FUN_001c1510). */
static int item_area_inside(const RoomItemUse *u, float x, float y, float z) {
    int k, pos = 0, neg = 0;
    if (y < u->y - 100.0f || y > u->y + u->height) return 0;
    for (k = 0; k < 4; ++k) {
        const float *a = u->xz[k], *b = u->xz[(k + 1) & 3];
        float c = (b[0] - a[0]) * (z - a[1]) - (b[1] - a[1]) * (x - a[0]);
        if (c > 0.0f) pos = 1; else if (c < 0.0f) neg = 1;
    }
    return !(pos && neg);
}
/* The key items lying in this room that can be taken now. */
static int key_item_shown(const RoomKeyItem *k) {
    if(k->mission==13 && k->item==51 && !mission13_open())return 0;
    if (k->item == 31 && player_owns_weapon(8)) return 0;   /* Spiral can be picked up in Mission 9 or 10. */
    if (k->mission == 16 && k->room == mission_room && !spheres_solved(room_number(mission_room))) return 0;
    return k->mission == mission_choice.mission && k->room == mission_room && item_is(k->item, 0)
        && (k->mission != 7 || m7_item_shown(k->item))
        && (k->mission != 6 || m6_artemis_shown())
        && (k->after < 0 || item_is(k->after, 2));
}
/* A room whose fight waits for an item to be taken (102's, for the Soul of Steel). */
static int room_entrance_waiting(void);
static int room_held(void) {
    int i;
    if (room_entrance_waiting()) return 1;   /* the boss waits for his entrance demo (Dante in its area) */
    if(mission_choice.mission==10 && mission10_hold())return 1;
    if(mission_choice.mission==13 && mission13_returning())return 1;
    if(mission_choice.mission==8 && mission_room>=0 && atoi(rooms[mission_room].file+5)==302 && !item_is(46,2))return 1;
    for (i = 0; i < ROOM_ITEM_HOLD_COUNT; ++i)
        if (room_item_holds[i].mission == mission_choice.mission && room_item_holds[i].room == mission_room
            && item_is(room_item_holds[i].item, 0)) return 1;
    return 0;
}
/* What used items have taken away in this room (102's cage, once the Vajura's set). */
static void item_opens_apply(void) {
    int i;
    for (i = 0; i < ROOM_ITEM_OPEN_COUNT; ++i)
        if (room_item_opens[i].mission == mission_choice.mission && room_item_opens[i].room == mission_room
            && item_is(room_item_opens[i].item, 2)) stage_hide_group(room_item_opens[i].tag);
}
/* Mission 5's bridge over 112's pit, once the Soul of Steel is set there (see mission_floor). */
static int bridge_up(void) {
    static int room_112 = -2;
    if (room_112 == -2) room_112 = room_named("ROOM_112.BIN");
    return mission_mode && mission_choice.mission == 5 && mission_room == room_112 && item_is(39, 2);
}
/* On it: the pit's edge walls (prepare_stage.py puts walls on open floor edges) don't stop him there. */
static int on_bridge(float x, float z, float y);
/* Everything with a body that shoves Dante (the enemies, and the missions' own pillars and eyes). */
static void push_from_bodies(float *x, float *z, float y);
/* The frame's last word on where he stands: bodies push him, then the walls push him back, and the walls won, so
 * wedged between a wall and an enemy that can't give way (M6 room 126: a Pride pinned in the north doorway's pocket)
 * he stood up to 4.6 cm inside it. Bodies and walls take turns until neither moves him; if a body or a wall still
 * overlaps him he keeps the last spot that was clear of both, as solid bodies would leave him. */
static float settle_clear_x, settle_clear_z, settle_clear_y = -1.0e9f;
static void settle_bodies_and_walls(Player *player) {
    int k;
    float tx, tz;
    for (k = 0; k < 4; ++k) {
        float ox = player->x, oz = player->z;
        push_from_bodies(&player->x, &player->z, player->y);
        if (stage_loaded() && (player->x != ox || player->z != oz) && !on_bridge(player->x, player->z, player->y)) {
            float mx = player->x - ox, mz = player->z - oz, cx = ox, cz = oz;
            int steps = (int)(sqrtf(mx * mx + mz * mz) / 15.0f) + 1, s;
            for (s = 1; s <= steps; ++s) {
                cx += mx / (float)steps; cz += mz / (float)steps;
                if (stage_collide(&cx, &cz, player->y, PLAYER_RADIUS)) player->wall_contact = 1;
            }
            player->x = cx; player->z = cz;
        }
        if (fabsf(player->x - ox) + fabsf(player->z - oz) < 0.01f) break;
    }
    tx = player->x; tz = player->z;
    push_from_bodies(&tx, &tz, player->y);
    /* A notch narrower than he is (between the ribs of M16 room 106's pillars, a corner of M14 room 237) has no spot
     * clear of both its faces either: the passes swap between them and leave him 4-5 cm in one. Same answer. */
    if (stage_loaded() && !on_bridge(player->x, player->z, player->y) && fabsf(tx - player->x) + fabsf(tz - player->z) <= 0.5f)
        stage_collide(&tx, &tz, player->y, PLAYER_RADIUS - 1.0f);
    if (fabsf(tx - player->x) + fabsf(tz - player->z) > 0.5f) {
        /* Still inside a body or a notch: back to the last clear spot, when it's this room's and near (not a warp). */
        float dx = player->x - settle_clear_x, dz = player->z - settle_clear_z;
        if (dx * dx + dz * dz < 150.0f * 150.0f && fabsf(player->y - settle_clear_y) < 100.0f) {
            player->x = settle_clear_x; player->z = settle_clear_z;
        }
    } else {
        settle_clear_x = player->x; settle_clear_z = player->z; settle_clear_y = player->y;
    }
}

static int on_bridge(float x, float z, float y) {
    /* Riding one of Mission 7's elevators down its shaft: the floors' edge walls round the shaft don't push him off. */
    if (lift_index >= 0 && room_lifts[lift_index].mission && lift_on && over_lift(&room_lifts[lift_index], x, z)) return 1;
    if(mission_mode && (mission_choice.mission==10 || mission_choice.mission==12) && mission10_bridge(x,y,z))return 1;
    return bridge_up() && x > 2150.0f && x < 2850.0f && z > 2450.0f && z < 4450.0f && y > 2950.0f;
}
/* Platforms that finish a lift's ride: STAY set 100 of 110 and 120 (hit_ride on), which fills the shaft Dante arrives
 * in from 103's and 113's lifts and carries him up to the floor by its own motion (the event scripts' gimmick_cmd2c
 * [100, 1, 0]); on any other arrival it's already up ([100, 1, 1]). Its top, from and to, and the motion's frames are
 * the disc's: 110's rises evenly, 120's eases in and out. The stage's collision has only the shaft, so without it he
 * was shut in at the bottom. */
#define SHAFT_TAG 128   /* tools/gimmicks.py story_tag: STAY 100 */
static const struct { short room, start; float x, z, yaw, half_x, half_z, low, high, frames; int eased; } shafts[] = {
    {110, 2, 3694.6f, 1548.1f, -0.7853982f, 400.0f, 300.0f, -14.0f, 286.0f, 180.0f, 0},
    {120, 1, 2313.5f, 2420.0f, 0.0f, 434.0f, 434.0f, -140.0f, 145.0f, 120.0f, 1},
};
static int shaft_index = -1;
static float shaft_frame, shaft_y;
static int over_shaft(float x, float z) {
    float c, s, dx, dz;
    if (shaft_index < 0) return 0;
    c = cosf(shafts[shaft_index].yaw); s = sinf(shafts[shaft_index].yaw);
    dx = x - shafts[shaft_index].x; dz = z - shafts[shaft_index].z;
    return fabsf(c * dx - s * dz) <= shafts[shaft_index].half_x && fabsf(s * dx + c * dz) <= shafts[shaft_index].half_z;
}
static void shaft_pose(void) {
    float f = shaft_frame / shafts[shaft_index].frames;
    if (shafts[shaft_index].eased) f = f * f * (3.0f - 2.0f * f);
    shaft_y = shafts[shaft_index].low + (shafts[shaft_index].high - shafts[shaft_index].low) * f;
    stage_raise_group(SHAFT_TAG, shaft_y - shafts[shaft_index].low);
}
/* Up: part of the floor, for the enemies too (a box with a walkable top), and nothing stands round it. */
static void shaft_up(void) {
    shaft_frame = shafts[shaft_index].frames;
    shaft_pose();
    stage_open_edge(shafts[shaft_index].x, shafts[shaft_index].z, shafts[shaft_index].yaw, shafts[shaft_index].half_x,
                    shafts[shaft_index].half_z, shafts[shaft_index].high);
    stage_add_box(shafts[shaft_index].x, shafts[shaft_index].high - 43.0f, shafts[shaft_index].z, shafts[shaft_index].half_x,
                  43.0f, shafts[shaft_index].half_z, shafts[shaft_index].yaw, -1);
}
/* After the room's stage and boxes are in. Returns whether he arrives on it. */
static int shaft_enter(int number, int start) {
    int i;
    shaft_index = -1;
    for (i = 0; i < (int)(sizeof shafts / sizeof shafts[0]); ++i) if (shafts[i].room == number) shaft_index = i;
    if (shaft_index < 0) return 0;
    if (start != shafts[shaft_index].start) { shaft_up(); return 0; }
    shaft_frame = 0.0f;
    shaft_pose();
    return 1;
}
static void shaft_update(float dt, Player *player) {
    int on;
    if (shaft_index < 0 || shaft_frame >= shafts[shaft_index].frames) return;
    on = over_shaft(player->x, player->z) && player->on_ground && fabsf(player->y - shaft_y) < 40.0f;
    shaft_frame += dt * 60.0f;
    if (shaft_frame >= shafts[shaft_index].frames) shaft_up();
    else shaft_pose();
    if (on || (over_shaft(player->x, player->z) && player->y < shaft_y)) { player->y = shaft_y; player->vy = 0.0f; }
}
/* The stage's floor, or the lift's top when that's higher and under the feet. */
static int mission_floor(float x, float y, float z, float step, float *out) {
    const RoomLift *l = room_lift();
    int found = stage_floor(x, y, z, step, out);
    if(mission_mode && (mission_choice.mission==10 || mission_choice.mission==12)) {   /* 201's bridge, in both */
        float h;if(mission10_floor(x,y,z,step,&h)&&(!found || h>*out)){*out=h;found=1;}
    }
    {
        float h;   /* Secret Mission 12's blocks (blocks.c) */
        if (blocks_floor(x, y, z, step, &h) && (!found || h > *out)) { *out = h; found = 1; }
    }
    if (l && over_lift(l, x, z) && lift_y <= y + step + LIFT_STEP && (!found || lift_y > *out)) { *out = lift_y; found = 1; }
    if (over_shaft(x, z) && shaft_y <= y + step + LIFT_STEP && (!found || shaft_y > *out)) { *out = shaft_y; found = 1; }
    if (pad_on && (x - pad[0]) * (x - pad[0]) + (z - pad[2]) * (z - pad[2]) < PAD_RADIUS * PAD_RADIUS && pad[1] <= y + step + LIFT_STEP
        && (!found || pad[1] > *out)) { *out = pad[1]; found = 1; }
    {
        /* Mission 5: with the Soul of Steel set, a bridge (drawn in mission_gimmicks_draw) where 112's stairs fell: from
         * the floor at 3000 (z 2650) up to the one at 3500 (z 4350), over the pit to 104 (the stage's own
         * floors, from its collision). The game's invisible platform gimmick isn't read. */
        if (bridge_up() && x > 2150.0f && x < 2850.0f && z > 2600.0f && z < 4400.0f) {
            float k = (z - 2650.0f) / (4350.0f - 2650.0f), b;
            if (k < 0.0f) k = 0.0f;
            if (k > 1.0f) k = 1.0f;
            b = 3000.0f + 500.0f * k;
            if (b <= y + step + LIFT_STEP && (!found || b > *out)) { *out = b; found = 1; }
        }
    }
    {
        float g;   /* the Gigapede's back */
        if (enemy_giga_floor(x, y, z, step, &g) && (!found || g > *out)) { *out = g; found = 1; }
    }
    return found;
}
/* A crest switch and the seal it takes down (CStageSetSwitch, CStageSetSeal; docs/BAR_CRANK_SPEC.md). Sword
 * damage spins the switch up (300), then lights its 8 flames (70 each); 2 s without a hit and it runs down.
 * Lit, it sets the flag the room's script bound it to (op 32), and the script's event unlocks the seal's door
 * (op 45, door_unlock [door, 1]: FUN_00209830 -> FUN_0031d420): the seal fades, its wall gone at once. Once open it
 * stays open this mission (the event script's counter 1 = 2). */
#define SEAL_TAG 255                /* a stage box tag no stage batch uses */
static int seal_index = -1, sw_lit, seal_open, seal_door = -1;
static GimSwitchFx sw_fx;
static int sw_log_state = -1;
static float sw_log_at;
static float sw_charge, sw_wing, sw_flames, sw_window, sw_spin, sw_spin2, seal_alpha, seal_time;
static GimSwitchSound sw_sound;
static unsigned int seal_open_bits;
static const RoomSwitchSeal *room_seal(void) { return seal_index >= 0 ? &room_switch_seals[seal_index] : 0; }
static void seal_enter(int room) {
    const RoomSwitchSeal *w;
    int i, open;
    seal_index = -1;
    for (i = 0; i < ROOM_SWITCH_SEAL_COUNT; ++i)
        if (room_switch_seals[i].mission == mission_choice.mission && room_switch_seals[i].room == room) seal_index = i;
    w = room_seal();
    if (!w) return;
    sw_log_state = -1;
    sw_log_at = 0.0f;
    memset(&sw_fx, 0, sizeof sw_fx);
    seal_time = sw_spin = sw_spin2 = 0.0f;
    open = seal_open_bits >> seal_index & 1u;
    sw_lit = open;
    seal_open = open;
    seal_door = -1;   /* the room's op 33 names it */
    sw_charge = open ? SWITCH_CHARGE : 0.0f;
    sw_wing = open ? 200.0f : 0.0f;
    sw_flames = open ? SWITCH_FLAMES : 0.0f;
    sw_window = 0.0f;
    memset(&sw_sound, 0, sizeof sw_sound);
    seal_alpha = open ? 0.0f : 1.0f;
    if (!open) stage_add_box(w->box[0], w->box[1], w->box[2], w->box[3], w->box[4], w->box[5], w->box[6], SEAL_TAG);
}
/* door_unlock on the seal's door (op 45): the seal opens for good this mission. */
static void seal_unlock(void) {
    if (!room_seal() || seal_open) return;
    seal_open = 1;
    seal_open_bits |= 1u << seal_index;
    stage_hide_group(SEAL_TAG);   /* FUN_0031d420: the wall goes as the fade starts */
    sfx_play(6, 0.0f, 1.0f);      /* FUN_0031c8b0: the fade out's sound (system bank) */
}
/* The room script's ops on the seal (messages.c): door_attach_seal [seal, door, lock flag, colour] names its door;
 * door_unlock [door, anim] on that door opens it. */
static void seal_script_op(int op, int a, int b) {
    const RoomSwitchSeal *w = room_seal();
    if (!w) return;
    if (op == 0x33 && a == w->seal_number) seal_door = b;
    else if (op == 0x45 && seal_door >= 0 && a == seal_door) seal_unlock();
}
/* Op 32's gimmicks, by the room's set numbers: the switch (lit), and 203's end crystal (102: flag 34, the beam at
 * its end). */
static int seal_gimmick_on(int gimmick) {
    const RoomSwitchSeal *w = room_seal();
    if (!mission_mode || !w) return 0;
    if (gimmick == w->sw_number) return sw_lit;
    if (mission_choice.mission == 9 && room_number(mission_room) == 203 && gimmick == 102) return sm_crystal_solved(203);
    return 0;
}
/* FUN_00306000: a melee hit adds its damage (the port's 42 a light hit, 84 a heavy one: Dante's real damage
 * isn't read), to the charge until it's spun up, then to the flames. */
/* A blow's damage: its attack record's (combat.c), or the port's 42 / 84 where it has none. */
static float blow_damage(int kind) {
    float d = combat_blow_damage(&combat, 0);
    return d >= 0.0f ? d : (kind == HIT_LIGHT || kind == HIT_AIR ? 42.0f : 84.0f);
}

static void switch_hit(const Player *player, float reach, int kind) {
    const RoomSwitchSeal *w = room_seal();
    float dx, dz, dy, d, amount;
    if (!w || sw_lit) return;
    if (mission_choice.mission == 9 && room_number(mission_room) == 203) return;   /* the beam's reset panel (sm_hit) */
    dx = w->hit[0] - player->x; dz = w->hit[2] - player->z; dy = w->hit[1] - player->y;
    d = sqrtf(dx * dx + dz * dz);
    if (d > reach + w->hit[3] || dy < -w->hit[3] || dy > w->hit[3] + 200.0f) return;
    if (d > 1.0f && (dx * sinf(player->yaw) + dz * cosf(player->yaw)) / d < 0.2f) return;
    amount = blow_damage(kind);
    if (sw_charge < SWITCH_CHARGE) {
        sw_charge = fminf(sw_charge + amount, SWITCH_CHARGE + 1.0f);
        if (sw_charge > 100.0f) sw_wing = fminf(sw_wing + amount, 201.0f);
    } else {
        sw_flames = fminf(sw_flames + amount, SWITCH_FLAMES + 1.0f);
    }
    sw_window = SWITCH_WINDOW;
    gim_switch_hit_sound(&sw_sound);
    {
        float at[3] = {w->hit[0], w->hit[1], w->hit[2]};
        fx_hit_spark(at);
    }
}
/* FUN_00305820 each frame (frames = game frames this step). */
static void seal_update(float frames) {
    const RoomSwitchSeal *w = room_seal();
    if (!w) return;
    seal_time += frames;
    if (!sw_lit) {
        if (sw_window > 0.0f) sw_window -= frames;
        else {
            float drain = SWITCH_DRAIN * frames;
            sw_charge = fmaxf(sw_charge - drain, 0.0f);
            sw_wing = fmaxf(sw_wing - drain, 0.0f);
            if (sw_charge <= 100.0f) sw_flames = fmaxf(sw_flames - drain, 0.0f);
        }
        gim_switch_sounds(&sw_sound, sw_charge, sw_window, sw_lit, frames);
        if (mission_choice.mission == 9 && room_number(mission_room) == 203 && sm_crystal_solved(203)) {
            sw_charge = SWITCH_CHARGE; sw_flames = SWITCH_FLAMES;   /* flag 34: the beam reached its end */
        }
        if (sw_charge >= SWITCH_CHARGE && sw_flames >= SWITCH_FLAMES) sw_lit = 1;   /* its flag: the unlock event's cue */
    }
    if (focus_cmp) {
        /* Tests: flame transitions plus periodic samples, including after the gauges reach zero. */
        int now = sw_lit ? 99 : (int)(sw_flames / SWITCH_PER_FLAME) + ((int)(sw_charge / 100.0f) << 4);
        if (now != sw_log_state || seal_time >= sw_log_at) {
            char path[320];
            FILE *f;
            path_in_game_dir(path, sizeof(path), "SEAL_LOG.TXT");
            f = fopen(path, "a");
            if (f) { fprintf(f, "room=%d t=%.0f charge=%.0f flames=%.0f lit=%d open=%d\n", mission_room, seal_time, sw_charge, sw_flames, sw_lit, seal_open); fclose(f); }
            sw_log_state = now;
            sw_log_at = seal_time + 60.0f;
        }
    }
    sw_spin += 60.0f * sw_charge / SWITCH_CHARGE * frames;
    sw_spin2 += 20.0f * sw_wing / 200.0f * frames;
    if (seal_open && seal_alpha > 0.0f) seal_alpha = fmaxf(seal_alpha - frames / 32.0f, 0.0f);
}
static int m8_goo_door(const RoomDoor *d);
static int door_gated(const RoomDoor *d) {
    int i;
    if(mission_choice.mission==20)return 1;
    if (mission_choice.mission == 16 && room_number(mission_room) == 119) return 1;
    if (mission_choice.mission == 19 && m19_door_shut(room_number(mission_room), d->number, d->press, !item_is(57, 0))) return 1;
    if(mission_choice.mission==13 && (mission13_busy() || (room_number(mission_room)==228 && d->number==218)))return 1;
    if(mission_choice.mission==8 && mission_room>=0) {
        int number=atoi(rooms[mission_room].file+5);
        if(number==300 && !mission8_stomach_open())return 1;
        if(number==305 && item_is(46,0))return 1;
        if(number==302 && item_is(46,2) && !leviathan_boss_dying())return 1;
        /* EventTbl08 closes these rear passages on entry. */
        if((number==303 && d->number==302) || (number==304 && d->number==303) ||
           (number==307 && d->number==306))return 1;
        if(m8_goo_door(d))return 1;
    }
    {
        const RoomSwitchSeal *w = room_seal();
        if (w && !seal_open && d->number == w->next_number) return 1;   /* the seal's door: flag 33 */
    }
    if (mission_choice.mission == 6 && m6_door_shut(room_number(mission_room), (int)(d - rooms[mission_room].doors))) return 1;
    if (mission_choice.mission == 18 && m18_door_shut(room_number(mission_room), (int)(d - rooms[mission_room].doors))) return 1;
    if (mission_choice.mission == 14 && m14_door_shut(room_number(mission_room), (int)(d - rooms[mission_room].doors))) return 1;
    if (mission_choice.mission == 11 && m11_door_shut(room_number(mission_room), (int)(d - rooms[mission_room].doors))) return 1;
    for (i = 0; i < DOOR_GATE_COUNT; ++i) {
        const DoorGate *g = &door_gates[i];
        if (g->mission != mission_choice.mission || g->room != mission_room || g->next_number != d->number) continue;
        if (!room_is_cleared(g->needs_room)) return 1;
    }
    for (i = 0; i < ROOM_ITEM_GATE_COUNT; ++i) {
        const RoomItemGate *g = &room_item_gates[i];
        if (g->mission == mission_choice.mission && g->room == mission_room && g->next_number == d->number && !item_is(g->item, 2)) return 1;
    }
    return 0;
}
static void draw_box(float x, float y0, float y1, float z, float hx, float hz, float yaw, unsigned int top, unsigned int side) {
    float a = yaw * 0.0174533f, c = cosf(a), s = sinf(a), px[4], pz[4];
    static const float cx[4] = {-1, 1, 1, -1}, cz[4] = {-1, -1, 1, 1};
    int i, n = 0;
    ColorVertex *o = (ColorVertex *)sceGuGetMemory(sizeof(ColorVertex) * 30);
    for (i = 0; i < 4; ++i) {
        float lx = cx[i] * hx, lz = cz[i] * hz;
        px[i] = x + lx * c + lz * s;
        pz[i] = z - lx * s + lz * c;
    }
    {
        int q[6] = {0, 1, 2, 0, 2, 3};
        for (i = 0; i < 6; ++i) o[n++] = (ColorVertex){top, px[q[i]], y1, pz[q[i]]};
    }
    for (i = 0; i < 4; ++i) {
        int j = (i + 1) % 4;
        o[n++] = (ColorVertex){side, px[i], y1, pz[i]};
        o[n++] = (ColorVertex){side, px[j], y1, pz[j]};
        o[n++] = (ColorVertex){side, px[j], y0, pz[j]};
        o[n++] = (ColorVertex){side, px[i], y1, pz[i]};
        o[n++] = (ColorVertex){side, px[j], y0, pz[j]};
        o[n++] = (ColorVertex){side, px[i], y0, pz[i]};
    }
    sceGumDrawArray(GU_TRIANGLES, COLOR_VTYPE, n, 0, o);
}
/* Stand-ins for their models, which aren't converted yet: the lift as a stone block, its switch as a
 * red glow until struck, the goal item as a turning gold block. */
static float goal_spin;
/* Breakable props (rooms_runtime.h's room_breakables): hits left each, and broken ones stay broken this mission. */
static short breakable_hits[ROOM_BREAKABLE_COUNT > 0 ? ROOM_BREAKABLE_COUNT : 1];
/* Red orb crystals (CStageSetORBreak: hit FUN_00366f10, update FUN_00366d50): the first hit starts a 720-frame
 * clock; each hit adds its damage to a total, and at most every 30 frames a hit pays total x 0.1 x the table at
 * 0x5b1800 (1, 1.5, 2, 3, 5, 5, 8 by total / 750) in red orbs; it cracks at 100-400 frames and shatters at 720.
 * The damage is the port's (42 a light hit, 84 heavy): Dante's real attack power isn't read. */
static float crystal_clock[ROOM_BREAKABLE_COUNT > 0 ? ROOM_BREAKABLE_COUNT : 1];
static float crystal_total[ROOM_BREAKABLE_COUNT > 0 ? ROOM_BREAKABLE_COUNT : 1];
static float crystal_cool[ROOM_BREAKABLE_COUNT > 0 ? ROOM_BREAKABLE_COUNT : 1];

static unsigned char breakable_broken[ROOM_BREAKABLE_COUNT > 0 ? ROOM_BREAKABLE_COUNT : 1];
static void breakables_reset(void) {
    int i;
    for (i = 0; i < ROOM_BREAKABLE_COUNT; ++i) { breakable_hits[i] = room_breakables[i].hits; breakable_broken[i] = 0; crystal_clock[i] = -1.0f; crystal_total[i] = 0.0f; crystal_cool[i] = 0.0f; }
}
static int m8_goo_door(const RoomDoor *d) {
    int i;
    for(i=0;i<ROOM_BREAKABLE_COUNT;++i) {
        const RoomBreakable *b=&room_breakables[i];
        float dx=b->x-d->box[0],dz=b->z-d->box[2];
        if(b->room==mission_room && !breakable_broken[i] && !b->crystal && dx*dx+dz*dz<300*300)return 1;
    }
    return 0;
}
static void breakables_enter(int room) {
    int i;
    for (i = 0; i < ROOM_BREAKABLE_COUNT; ++i)
        if (room_breakables[i].room == room && breakable_broken[i]) stage_hide_group(room_breakables[i].number);
    /* The room's solid boxes: its invisible walls and breakable props (tools/gimmicks.py collision_boxes). */
    stage_clear_boxes();
    for (i = 0; i < ROOM_BOX_COUNT; ++i)
        if (room_boxes[i].room == room)
            stage_add_box(room_boxes[i].x, room_boxes[i].y, room_boxes[i].z, room_boxes[i].hx, room_boxes[i].hy,
                          room_boxes[i].hz, room_boxes[i].yaw, room_boxes[i].tag);
    /* Story pieces, as the room's event script sets them for where the story is: 006 from Mission 4 is the
     * room after Cerberus is beaten (tools/gen_rooms.py STORY). */
    for (i = 0; i < ROOM_STORY_COUNT; ++i)
        if (room_story[i].room == room && mission_choice.mission >= room_story[i].first && mission_choice.mission <= room_story[i].last)
            stage_hide_group(room_story[i].tag);
}
/* The room's crest switches and seals drawn from their models (gimmick_models.c). */
static void gimmicks_enter(int room) {
    int i;
    gim_clear();
    gim_spins_clear();
    for (i = 0; i < ROOM_SPIN_COUNT; ++i)
        if (room_spins[i].room == room) gim_spin_add(room_spins[i].tag, room_spins[i].x, room_spins[i].z, room_spins[i].rate);
    for (i = 0; i < ROOM_GIMMICK_COUNT; ++i)
        if (room_gimmicks[i].room == room)
            gim_add(room_gimmicks[i].kind, room_gimmicks[i].number, room_gimmicks[i].tag, room_gimmicks[i].attached,
                    room_gimmicks[i].door, room_gimmicks[i].hand, room_gimmicks[i].o, room_gimmicks[i].r);
}
static void crystals_update(float dt) {
    int i;
    for (i = 0; i < ROOM_BREAKABLE_COUNT; ++i) {
        if (!room_breakables[i].crystal || breakable_broken[i] || crystal_clock[i] < 0.0f) continue;
        crystal_clock[i] += dt * 60.0f;
        if (crystal_cool[i] > 0.0f) crystal_cool[i] -= dt * 60.0f;
        if (crystal_clock[i] >= 720.0f) { breakable_broken[i] = 1; stage_hide_group(room_breakables[i].number); }
    }
}
static void breakable_hit(const Player *player, float reach, int kind) {
    int i, k;
    float fx = sinf(player->yaw), fz = cosf(player->yaw);
    if (!mission_mode || mission_room == ROOM_NONE) return;
    if(mission_choice.mission==8){mission8_hit(player->x,player->y,player->z,player->yaw,reach,kind);nausika_hit(player->x,player->y,player->z,player->yaw,reach,kind);}
    if(mission_choice.mission==13)mission13_hit(player->x,player->y,player->z,player->yaw,reach,kind);
    switch_hit(player, reach, kind);
    if (setm_combo_hit(player->x, player->y, player->z, player->yaw, reach, player->melee_weapon) == 1) combat_style_score(&combat);
    sm_hit(player->x, player->y, player->z, player->yaw, reach);
    if (mission_choice.mission == 16) {   /* the blow's own damage (its record's +4); none: 100 / 150 [estimate] */
        int shot;
        float damage = combat_blow_damage(&combat, &shot);
        if (damage < 0.0f) damage = kind == HIT_LIGHT || kind == HIT_AIR ? 100.0f : 150.0f;
        spheres_hit(player->x, player->y, player->z, player->yaw, reach, damage, shot);
    }
    if (mission_choice.mission == 14) m14_hit(player->x, player->y, player->z, player->yaw, reach, !(kind == HIT_LIGHT || kind == HIT_AIR));
    if (mission_choice.mission == 11) m11_hit(player->x, player->y, player->z, player->yaw, reach, !(kind == HIT_LIGHT || kind == HIT_AIR), blow_damage(kind));
    if (mission_choice.mission == 6) m6_hit(player->x, player->y, player->z, player->yaw, reach, !(kind == HIT_LIGHT || kind == HIT_AIR), blow_damage(kind));
    if (mission_choice.mission == 7) m7_hit(player->x, player->y, player->z, player->yaw, reach, !(kind == HIT_LIGHT || kind == HIT_AIR), blow_damage(kind));
    if (mission_choice.mission == 15) m15_hit(player->x, player->y, player->z, player->yaw, reach);   /* mission15.c: the portals */
    if (mission_choice.mission == 17 || bp_active()) doppelganger_boss_strike(player->x, player->y, player->z, player->yaw, reach);   /* 139/439's crests */
    if (mission_choice.mission == 19 || bp_active()) arkham_boss_strike(player->x, player->y, player->z, player->yaw, reach);   /* his Legions */
    if (mission_choice.mission == 19) m19_mirror_hit(player->x, player->y, player->z, player->yaw, reach, !(kind == HIT_LIGHT || kind == HIT_AIR), blow_damage(kind));   /* 405's mirrors */
    for (i = 0; i < ROOM_BREAKABLE_COUNT; ++i) {
        const RoomBreakable *b = &room_breakables[i];
        float dx = b->x - player->x, dz = b->z - player->z, d = sqrtf(dx * dx + dz * dz), dy = b->y - player->y;
        if (b->room != mission_room || breakable_broken[i]) continue;
        if (d > reach + b->radius || dy < -200.0f || dy > b->height + 100.0f) continue;
        if (d > 1.0f && (dx * fx + dz * fz) / d < 0.2f) continue;    /* in front of him, as for enemies */
        {
            float at[3] = {b->x, b->y + b->height * 0.5f, b->z};
            fx_hit_spark(at);
        }
        if (b->crystal) {
            static const float pay[7] = {1.0f, 1.5f, 2.0f, 3.0f, 5.0f, 5.0f, 8.0f};
            int band;
            if (crystal_clock[i] < 0.0f) crystal_clock[i] = 0.0f;
            crystal_total[i] += blow_damage(kind);
            band = (int)(crystal_total[i] / 750.0f);
            if (band > 6) band = 6;
            if (crystal_cool[i] <= 0.0f) {
                int n = (int)(crystal_total[i] * 0.1f * pay[band]);
                if (n > 0) orbs_burst(b->x, b->y + b->height * 0.5f, b->z, n);
                crystal_cool[i] = 30.0f;
            }
            continue;   /* it shatters on its clock (crystals_update) */
        }
        breakable_hits[i] -= kind == HIT_LIGHT || kind == HIT_AIR ? 1 : 2;
        if (breakable_hits[i] > 0) continue;
        breakable_broken[i] = 1;
        stage_hide_group(b->number);
        if (!b->crystal)
            for (k = 0; k < 2; ++k)
                if (b->orbs[k] > 0 && rand() % 100 < b->chance[k]) orbs_burst(b->x, b->y, b->z, b->orbs[k]);
    }
}
static int shop_closed;   /* the shop had its own frames: the game's clock starts again */
/* Stand-ins until model 20 and the seal's board are drawn: the switch's hub, 8 blades turning with the charge
 * and its 8 flames on a 108 cm circle (red once lit, FUN_00305dd0); the seal as a blue, shimmering board. */
/* Seals on a room's doors while its fight is on: the doors the mission's event script door_locks there, each with the
 * board door_attach_seal gave it (room_fight_doors), fading in over half a second and out once it's over. Drawn as
 * Mission 3's seal is. A door the script only door_disables is shut with nothing drawn; the rest stay usable. */
static float fight_seal_alpha;
static int fight_seal_on;
static int door_seal(int i);
/* Whether the fight holds door i shut, and the seal set (-1 none) and colour it shows. The story missions follow their
 * scripts; the Secret Missions and the Bloody Palace hold every door shut, with the board standing in it, if any. */
static int fight_door_shut(int i, int *seal, int *colour) {
    int k, m = mission_choice.mission;
    *seal = -1; *colour = 0;
    if (m < 1 || m > 20 || sm_active() || bp_active()) { *seal = door_seal(i); return 1; }
    for (k = 0; k < ROOM_FIGHT_DOOR_COUNT; ++k) {
        const RoomFightDoor *f = &room_fight_doors[k];
        if (f->mission == m && f->room == mission_room && f->door == i) { *seal = f->seal; *colour = f->colour; return 1; }
    }
    return 0;
}
/* The SEAL set standing in door i (or in another door record with the same box: the later missions' copies). */
static int door_seal(int i) {
    const RoomDoor *d = &rooms[mission_room].doors[i];
    int j, n = gim_seal_at_door(i);
    for (j = 0; n < 0 && j < rooms[mission_room].door_count; ++j) {
        const RoomDoor *e = &rooms[mission_room].doors[j];
        if (e->box[0] == d->box[0] && e->box[1] == d->box[1] && e->box[2] == d->box[2]) n = gim_seal_at_door(j);
    }
    return n;
}
static void fight_seals_draw(void) {
    int i, seal, colour;
    float shimmer = 0.85f + 0.15f * sinf(seal_time * 0.21f);
    if (fight_seal_alpha <= 0.01f || mission_room == ROOM_NONE) return;
    for (i = 0; i < rooms[mission_room].door_count; ++i) {
        const RoomDoor *d = &rooms[mission_room].doors[i];
        if (mission_choice.mission < d->low || mission_choice.mission > d->high) continue;
        if (fight_door_shut(i, &seal, &colour) && seal >= 0) gim_seal_draw(seal, colour, fight_seal_alpha * shimmer);
    }
}

static void seal_draw(void) {
    const RoomSwitchSeal *w = room_seal();
    int i;
    if (!w) return;
    if (gim_has_switch(w->sw_number)) {
        /* The switch's own model, posed as FUN_00306160 does, and its effects (gim_switch_effects). */
        float push[8];
        int room = room_number(mission_room), blue = room == 202 || room == 212 || room == 226 || room == 227;
        for (i = 0; i < 8; ++i) push[i] = sw_flames >= SWITCH_PER_FLAME * (i + 1) ? 23.0f : 0.0f;
        gim_switch_pose(w->sw_number, sw_spin, sw_spin2, push, 0);
        gim_switch_effects(&sw_fx, w->disc, push, sw_lit, blue);
    } else {
        float a = w->disc[3] * 0.0174533f, ux = sinf(a), uz = cosf(a);   /* the disc's normal; its plane is (side, up) */
        float sx = uz, sz = -ux, px = w->disc[0] + ux * 8.0f, py = w->disc[1], pz = w->disc[2] + uz * 8.0f;
        draw_box(w->disc[0], py - 22.0f, py + 22.0f, w->disc[2], 22.0f, 22.0f, w->disc[3], 0xff505860u, 0xff30363cu);
        for (i = 0; i < 8; ++i) {
            float b = (sw_spin + 45.0f * i) * 0.0174533f, r = 50.0f;
            draw_box(px + sx * sinf(b) * r, py + cosf(b) * r - 8.0f, py + cosf(b) * r + 8.0f, pz + sz * sinf(b) * r, 8.0f, 8.0f,
                     w->disc[3], 0xff8090a0u, 0xff506070u);
        }
        for (i = 0; i < 8; ++i) {
            float b = 45.0f * i * 0.0174533f, r = 108.0f;
            int lit = sw_flames >= SWITCH_PER_FLAME * (i + 1);
            draw_box(px + sx * sinf(b) * r, py + cosf(b) * r - 9.0f, py + cosf(b) * r + 9.0f, pz + sz * sinf(b) * r, 9.0f, 9.0f,
                     w->disc[3], lit ? 0xff3050ffu : 0xff202028u, lit ? 0xff2030c0u : 0xff101018u);
        }
    }
    if (seal_alpha > 0.0f && gim_has_seal(w->seal_number)) {
        /* CStageSetSeal: its own board, tinted by the colour (1 blue), alpha up to 0x40, shimmering [the shimmer's
         * the port's: FUN_0031c390's random walk isn't ported]. */
        gim_seal_draw(w->seal_number, w->colour, seal_alpha * (0.85f + 0.15f * sinf(seal_time * 0.21f)));
    } else if (seal_alpha > 0.0f) {
        /* CStageSetSeal: the board tinted by the colour (1 blue: RGB 0x30 0x40 0x80), alpha up to 0x40, shimmering. */
        float c = cosf(w->board[6]), sn = sinf(w->board[6]), hw = w->board[3], y0 = w->board[4], y1 = w->board[5];
        float x0 = w->board[0] - c * hw, z0 = w->board[2] + sn * hw, x1 = w->board[0] + c * hw, z1 = w->board[2] - sn * hw;
        float shimmer = 0.85f + 0.15f * sinf(seal_time * 0.21f);
        unsigned int alpha = (unsigned int)(150.0f * seal_alpha * shimmer), edge = (unsigned int)(230.0f * seal_alpha);
        unsigned int fill = w->colour == 0 ? 0x003040ffu : w->colour == 2 ? 0x00ff3080u : 0x00ff6030u;
        unsigned int col = alpha << 24 | fill, rim = edge << 24 | (fill | 0x00404040u);
        ColorVertex *o = (ColorVertex *)sceGuGetMemory(sizeof(ColorVertex) * 12);
        ColorVertex *e = (ColorVertex *)sceGuGetMemory(sizeof(ColorVertex) * 8);
        o[0] = (ColorVertex){col, x0, y0, z0}; o[1] = (ColorVertex){col, x1, y0, z1}; o[2] = (ColorVertex){col, x1, y1, z1};
        o[3] = (ColorVertex){col, x0, y0, z0}; o[4] = (ColorVertex){col, x1, y1, z1}; o[5] = (ColorVertex){col, x0, y1, z0};
        for (i = 0; i < 6; ++i) o[6 + i] = o[5 - i];   /* both faces */
        e[0] = (ColorVertex){rim, x0, y0, z0}; e[1] = (ColorVertex){rim, x1, y0, z1};
        e[2] = (ColorVertex){rim, x1, y0, z1}; e[3] = (ColorVertex){rim, x1, y1, z1};
        e[4] = (ColorVertex){rim, x1, y1, z1}; e[5] = (ColorVertex){rim, x0, y1, z0};
        e[6] = (ColorVertex){rim, x0, y1, z0}; e[7] = (ColorVertex){rim, x0, y0, z0};
        sceGuDepthMask(GU_TRUE);
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
        sceGumDrawArray(GU_TRIANGLES, COLOR_VTYPE, 12, 0, o);
        sceGumDrawArray(GU_LINES, COLOR_VTYPE, 8, 0, e);
        sceGuDisable(GU_BLEND);
        sceGuDepthMask(GU_FALSE);
    }
}
/* The port's glow (a key item's if its effect can't start, the Bloody Palace's portals): a soft core and sparks
 * rising off it. */
static void key_glow(const float *p) {
    float core[3] = {p[0], p[1] + 70.0f, p[2]}, still[3] = {0.0f, 0.0f, 0.0f};
    fx_mote(core, still, 70.0f + 12.0f * sinf(goal_spin * 0.15f), 60.0f, 0.05f, 0xffa0f0ffu);
    if (((int)goal_spin % 4) == 0) {
        unsigned int r = fx_random_u32();
        float at[3] = {core[0] + (float)((int)(r & 63) - 32), core[1] - 20.0f, core[2] + (float)((int)(r >> 8 & 63) - 32)};
        float up[3] = {0.0f, 50.0f + (float)(r >> 16 & 31), 0.0f};
        fx_mote(at, up, 24.0f, 4.0f, 0.9f, (r >> 24 & 1) ? 0xffffffffu : 0xff60d0ffu);
    }
}
/* A key item (CItemKey) lies as the game's effect V160 (gimmick_models.c). */
static void key_item_draw(const float *p) { if (!gim_key_item(p)) key_glow(p); }
static void mission_gimmicks_draw(void) {
    const RoomLift *l;
    const MissionInfo *info;
    if (!mission_mode || mission_room == ROOM_NONE) return;
    if (bp_active()) {
        int i;
        for (i=0;i<rooms[mission_room].door_count;++i) if (bp_portal_ready(i)) {
            const RoomDoor *d=&rooms[mission_room].doors[i];
            if ((i>=3 || !bp_portal_fx[i]) && !bp_warp_fx) key_glow(d->box);
        }
        {
            float at[3],up[3]={0,12,0};
            int kind=bp_pickup_position(at);
            if (kind) fx_mote(at,up,18,8,0.3f,kind==12?0xff60ff60u:0xffffffffu);
        }
    }
    if(mission_choice.mission==8) {mission8_draw();nausika_draw();leviathan_boss_draw_preview();}
    if(mission_choice.mission==13)mission13_draw();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    l = room_lift();
    if (l) {
        /* The lift and its switch are the room's own models (baked into the stage, the lift raised there). */
        stage_set_lift(lift_y - l->low);
        /* Its switch, from its own model: flames out and spinning once struck [the port's lit state, not the
         * switch's charge: the lift's switch takes one hit here]. */
        {
            static float lift_sw_spin;
            float push[8];
            int k, n;
            if (lift_on) lift_sw_spin += 1.0f;
            for (k = 0; k < 8; ++k) push[k] = lift_on ? 23.0f : 0.0f;
            for (k = 0; (n = gim_switch_number(k)) >= 0; ++k)
                gim_switch_pose(n, fmodf(lift_sw_spin * 60.0f, 180.0f), fmodf(lift_sw_spin * 20.0f, 180.0f), push, 0);
        }
    }
    gim_spins_update(1.0f);   /* a draw a frame */
    seal_draw();
    fight_seals_draw();
    if (mission_choice.mission == 6) m6_draw();
    gim_seal_hands_draw();   /* after every board drawn this frame (mission6.c's too) */
    needles_draw();   /* 125, 131 and 610's spike traps */
    spheres_draw();   /* Mission 16's hanging spheres */
    if (mission_choice.mission == 7) m7_draw();
    if (mission_choice.mission == 11) m11_draw();
    if (mission_choice.mission == 14) m14_draw();
    if (mission_choice.mission == 18) m18_draw();
    if (mission_choice.mission == 19 && (room_number(mission_room) != 406 || room_is_cleared(mission_room))) {
        const Room *r = &rooms[mission_room];
        int i, number = room_number(mission_room);
        for (i = 0; i < r->door_count; ++i) {
            const RoomDoor *d = &r->doors[i];
            if (!d->press && d->low == 19 && !m19_door_shut(number, d->number, d->press, !item_is(57, 0))) {
                const float at[3] = {d->box[0], d->box[1] + 160.0f, d->box[2]};
                const float still[3] = {0.0f, 0.0f, 0.0f};
                fx_mote(at, still, 210.0f, 170.0f, 0.05f, 0xc0ffd0a0u);
            }
        }
    }
    sm_draw();
    if (bridge_up()) {
        /* 112's bridge (mission_floor's ramp, 3000 at z 2650 to 3500 at z 4350): drawn as 20 stone steps,
         * alternating shades, each a box down to the step below. A stand-in: the game's own platform gimmick
         * isn't converted. */
        int s;
        for (s = 0; s < 20; ++s) {
            float za = 2650.0f + 85.0f * s, y1 = 3000.0f + 25.0f * (s + 1);
            draw_box(2500.0f, y1 - 60.0f, y1, za + 42.5f, 330.0f, 42.5f, 0.0f,
                     (s & 1) ? 0xff2c3238u : 0xff353c43u, 0xff1c2024u);
        }
    }
    info = &missions[mission_choice.mission - 1];
    goal_spin += 1.0f;
    if (info->goal_room == mission_room && room_is_cleared(info->goal_after)) key_item_draw(info->goal);
    {
        int i;
        for (i = 0; i < ROOM_KEY_ITEM_COUNT; ++i) {
            const RoomKeyItem *k = &room_key_items[i];
            if (k->item == 31 && k->mission == mission_choice.mission && k->room == mission_room) {
                /* 206's rifle stand (EventTbl09 / 10: STAY 500, the rifle's own model, tag 243 in prepare_stage.py):
                 * its own "eff G 100" (static_effect.pac) while it stands; Spiral given, gimmick_cmd10 [500] hides
                 * it (also on entering once he has it). */
                if (key_item_shown(k)) gim_key_item_fx(&k->x, 100 | 0x8000);
                else stage_hide_group(243);
                continue;
            }
            if (key_item_shown(k)) key_item_draw(&k->x);
        }
    }
    gim_items_end_frame();
    sceGuEnable(GU_TEXTURE_2D);
}

#define DOOR_MARGIN 40.0f      /* Dante stops at a wall about this far short of a door's box */
#define DOOR_BELOW 100.0f

/* One step of this room's script: spawns, waits. Returns 1 once it has finished. */
static int script_run(float dt, const Player *player) {
    const RoomScript *script = active_room_script;
    PalaceOp palace_op;
    while (bp_active() ? bp_op(script_at,&palace_op) : script_at < script->count) {
        RoomOp copied;
        const RoomOp *op;
        if (bp_active()) {
            copied=(RoomOp){palace_op.op,palace_op.a,palace_op.b,palace_op.c,palace_op.d};
            op=&copied;
        } else op=&script->ops[script_at];
        if (script_wait > 0.0f) {
            if (script_waiting_alive >= 0 && enemy_alive_count() > script_waiting_alive) return 0;
            script_waiting_alive = -1;
            script_wait -= focus_cmp && cmp_fastwaves ? script_wait : dt * 60.0f;
            if (script_wait > 0.0f) return 0;
        }
        switch (op->op) {
        case ROOM_OP_SPAWN:
            /* M20's EST 55 is Lady; the record's op 8 [0, 1] that follows makes her the ally (enemy_set_spawn_param). */
            if(mission_choice.mission==2 && op->a==26) {
                /* The pre-boss waves are over. Their still-drawing death actors
                 * do not belong in Vanguard's solo encounter. */
                if(enemy_alive_count())return 0;
                enemy_remove_defeated();
            }
            {
                /* From the script's own height: Enigmas stand on ledges and walls. On a riding lift (113's, Surge of
                 * Fortunas), each wave waits for the lift to come within 1200 of its height and drops onto it, its
                 * spread kept (from the groups' origin, 2100, 2350) but held on the platform. */
                const RoomLift *l = room_lift();
                float sx = (float)op->b, sz = (float)op->d, sy = fmaxf((float)op->c, player->y);
                if (l && l->high - l->low > 3000.0f) {
                    if (!lift_on || lift_y < (float)op->c - 1200.0f) return 0;
                    sx = l->x + fmaxf(-250.0f, fminf(250.0f, sx - 2100.0f));
                    sz = l->z + fmaxf(-120.0f, fminf(120.0f, sz - 2350.0f));
                    sy = lift_y + 50.0f;
                }
                enemy_spawn_height(sy);
                {
                    unsigned int t0_ = sceKernelGetSystemTimeLow();
                    int alive_before = enemy_alive_count(), took = enemy_add_class(op->a, sx, sz);
                    credits_fight_spawned(took);   /* tests: the street's spawns (credits_fight.c) */
                    PROF_ADD(8, t0_);
                    /* BOOT_LOG.TXT: each spawn of the room's script, and whether it took (a wave that never comes) */
                    boot_log("room %d script op %d: spawn class %d at %d,%d: %s (alive %d -> %d)", room_number(mission_room),
                             script_at, op->a, op->b, op->d, took ? "ok" : "NO FREE SLOT", alive_before, enemy_alive_count());
                }
            }
            if(mission_choice.mission==2 && op->a==26 && focus_cmp)
                vanguard_note("encounter_enemies",(float)enemy_count());
            break;
        case ROOM_OP_WAIT:
            script_wait = (float)op->a;
            break;
        case ROOM_OP_PARAM:
            enemy_set_spawn_param(op->a, op->b);
            break;
        case ROOM_OP_SUMMON_LIMIT:
            enemy_set_summon_limit(op->a);
            break;
        case ROOM_OP_WAIT_AREA:
            if (!(focus_cmp && cmp_enemy_audit > 1) && !msg_in_area(op->a, player->x, player->y, player->z)) return 0;
            break;
        case ROOM_OP_MAZE_CLEAR:
            m14_maze_clear(op->a);
            break;
        default:
            script_wait = (float)op->b + 0.01f;
            script_waiting_alive = op->a;
            break;
        }
        ++script_at;
        if (script_wait > 0.0f) return 0;
    }
    return script_wait <= 0.0f;
}

/* Into another room: its stage, Dante at the start the door names, and the room's script from the top. */
static int room_entry_start, room_entry_previous;
/* The room's own effect pack, the game's effect bank 3 (tools/prepare_room_fx.py): read whole as it's entered, after
 * nfx_reset, and kept until the next room. */
static unsigned char *room_fx_blob;
static int room_fx_slot = -1;
static void room_fx_load(int number) {
    int i, slot = -1;
    for (i = 0; i < ROOM_FX_COUNT; ++i) if (room_fx_packs[i][0] == number) slot = room_fx_packs[i][1];
    if (slot == room_fx_slot) return;
    nfx_set_room_bank(0, 0);
    free(room_fx_blob);
    room_fx_blob = 0;
    room_fx_slot = -1;
    if (slot >= 0) {
        char name[32], path[320];
        SceUID fd;
        snprintf(name, sizeof name, "FXRM_%d.BIN", slot);
        path_in_game_dir(path, sizeof path, name);
        fd = sceIoOpen(path, PSP_O_RDONLY, 0);
        if (fd >= 0) {
            int size = (int)sceIoLseek(fd, 0, PSP_SEEK_END);
            sceIoLseek(fd, 0, PSP_SEEK_SET);
            room_fx_blob = size > 16 ? memalign(16, (size_t)size) : 0;
            if (room_fx_blob && sceIoRead(fd, room_fx_blob, (unsigned int)size) == size && !memcmp(room_fx_blob, "FXR1", 4)) {
                nfx_set_room_bank(room_fx_blob, *(const unsigned int *)(room_fx_blob + 4));
                room_fx_slot = slot;
            } else { free(room_fx_blob); room_fx_blob = 0; }
            sceIoClose(fd);
        }
    }
}

static void enter_room_at(int room, int start, int previous, Player *player, FollowCamera *camera) {
    result_room_enter();   /* the session's copy of the style sums (FUN_0025b740) */
    room_entry_start = start;
    room_entry_previous = previous;
    gameover_reset();
    char path[320];
    
    float palace_start[4];
    const float *s = rooms[room].starts[start];
    if (bp_active() && room_number(room)==433) {
        /* EventTbl21 +0x481c: op 5a [2500,0,1700,-201,0], keeping the entry yaw. */
        memcpy(palace_start,s,sizeof palace_start);
        palace_start[0]=2500;palace_start[1]=0;palace_start[2]=1700;s=palace_start;
    }
    boot_log("room %s: entering", rooms[room].file);
    menu_show_loading();
    enemy_set_count(0, player->x, player->z);
    orbs_clear();
    nfx_reset();
    room_fx_load(room_number(room));
    gim_items_reset();
    path_in_game_dir(path, sizeof(path), rooms[room].file);
    stage_load(path);
    breakables_enter(room);
    gimmicks_enter(room);
    setm_combo_enter(room_number(room));   /* its combat adjudicator, gone if beaten (set_models.c) */
    sfx_room(room_number(room));   /* its footsteps */
    seal_enter(room);
    if (room_number(room) == 144) {
        /* The room's STE record (its data's STE chunk: type 2, id 0x71, at its place): G113 of its own pack, the rain. */
        static const float rain_at[3] = {3555.0f, 4300.0f, 3545.0f};
        nfx_spawn(NFX_ROOM144, 113 | 0x8000, rain_at, 0.0f, 1);
    }
    if (mission_choice.mission == 9 && room_number(room) == 203) {
        /* 203's light beam: CRYSTAL 102 ("no 0", at its set's place), struck back by crest switch 100 (secret_missions.c's
         * CStageSetCrystal); its end crystal lit is flag 34, seal 101's (seal_update). */
        static const float origin[3] = {2050.0f, 375.0f, 5677.0f}, reset[3] = {2451.0f, 345.0f, 7185.0f};
        sm_crystal_room(203, origin, reset, 0);
    }
    msg_prev_room = previous;   /* op 1e */
    music_room(mission_choice.mission, atoi(rooms[room].file + 5));   /* its on-enter BGM (event op 0x70) */
    msg_room_fought = 0;
    mission_room = room;
    if (mission_mode && mission_choice.mission == 15) m15_enter(room_number(room), previous);
    {
        int difficulty = game_difficulty();   /* the EST's column: Heaven or Hell plays Hard's */
        active_room_script = (mission_choice.mission == 15 && m15_return_ambush()) ? &m15_return_202[difficulty]
            : &missions[mission_choice.mission - 1].scripts[difficulty][room];
    }
    bp_enter(room_number(room));
    enemy_set_attack_slot_limit(bp_attack_slot_limit());
    {   /* The packs this room needs (lazy.c): its script's bosses, the mission's own, Vergil's model when he's played. */
        const RoomScript *rs = active_room_script;
        PalaceOp po;
        unsigned int need = 0;
        int k, g;
        for (k = 0; bp_active() ? bp_op(k, &po) : k < rs->count; ++k) {
            int spawn = bp_active() ? (po.op == ROOM_OP_SPAWN ? po.a : -1) : (rs->ops[k].op == ROOM_OP_SPAWN ? rs->ops[k].a : -1);
            if (spawn >= 0 && (g = enemy_class_lazy_group(spawn)) >= 0) need |= LAZY_BIT(g);
        }
        if (mission_mode && mission_choice.mission == 8) need |= LAZY_BIT(LAZY_MISSION8) | LAZY_BIT(LAZY_NAUSIKA) | LAZY_BIT(LAZY_LEVIATHAN);
        if (mission_mode && mission_choice.mission == 13) need |= LAZY_BIT(LAZY_MISSION13);
        if (mission_mode && mission_choice.mission == 19) need |= LAZY_BIT(LAZY_VERGIL) | LAZY_BIT(LAZY_VERGILPL);
        if (vergil_mode) need |= LAZY_BIT(LAZY_VERGIL);
        lazy_room(need);
    }
    {   /* Bosses this room's script spawns get their model's buffers now, behind the loading screen (enemy.c). */
        const RoomScript *rs = active_room_script;
        PalaceOp po;
        int k;
        for (k = 0; bp_active() ? bp_op(k, &po) : k < rs->count; ++k) {
            if (bp_active()) { if (po.op == ROOM_OP_SPAWN) enemy_preload_class(po.a); }
            else if (rs->ops[k].op == ROOM_OP_SPAWN) enemy_preload_class(rs->ops[k].a);
        }
    }
    memset(bp_portal_fx,0,sizeof bp_portal_fx);
    bp_warp_fx = 0; bp_warp_sound = 0.0f;
    if (bp_active()) {
        int number=room_number(room);
        vergil_boss_set_variant(number==444?2:number==443?1:0);
        geryon_boss_start_on_ground(number==438);
    }
    if(mission_choice.mission==8) {
        int number=atoi(rooms[room].file+5);
        mission8_enter(number);nausika_enter(number);
        leviathan_boss_kill();
        if(number==302 && !m8_boss_started)leviathan_boss_preview();
    }
    boot_log("room %s: entered", rooms[room].file);
    item_opens_apply();
    doors_armed = 0;
    fight_seal_alpha = 0.0f;
    {
        int i;
        lift_index = -1;
        lift_on = 0;
        for (i = 0; i < ROOM_LIFT_COUNT; ++i) if (room_lifts[i].room == room && room_lifts[i].high > room_lifts[i].low &&
            (!room_lifts[i].mission || room_lifts[i].mission == mission_choice.mission)) lift_index = i;
        if (lift_index >= 0) lift_y = room_lifts[lift_index].low;
        pad_flight = 0;
        if (lift_index >= 0 && room_lifts[lift_index].mission) {
            /* An elevator: it waits at the top unless Dante arrives standing on it, when it carries him on. */
            const RoomLift *l = &room_lifts[lift_index];
            lift_y = lift_index < 16 && elevator_left[lift_index] != 0.0f ? elevator_left[lift_index] : l->high;
            if (l->mission == 15) lift_y = previous == 106 ? l->high : l->low;
            lift_dir = -1;
            lift_rearm = l->mission == 15;
            if ((l->mission != 15 || previous == 106)
                && over_lift(l, s[0], s[2]) && s[1] > l->low - 300.0f && s[1] < l->high + 300.0f) {
                lift_y = fmaxf(l->low, fminf(l->high, s[1]));
                lift_dir = l->high - lift_y > lift_y - l->low ? 1 : -1;
                lift_on = 1;
            }
        }
    }
    {
        float g;
        pad_on = 0;
        if (!stage_floor(s[0], s[1] + 50.0f, s[2], 0.0f, &g) || g < s[1] - 100.0f) {
            pad_on = 1; pad[0] = s[0]; pad[1] = s[1]; pad[2] = s[2];
        }
        if (lift_index >= 0 && room_lifts[lift_index].mission && lift_on) pad_on = 0;   /* he arrived on the elevator */
    }
    if (shaft_enter(room_number(room), start)) pad_on = 0;   /* he arrives on its platform */
    /* Doors can face the wrong way for the camera, and nothing else stops him walking through a shut one. */
    script_at = room_is_cleared(room) ? active_room_script->count : 0;
    if (mission_choice.mission == 15 && m15_return_ambush()) script_at = 0;
    if (bp_active()) script_at=0;
    if (mission_mode && mission_choice.mission == 6 && m6_enter(room_number(room))) script_at = 0;   /* mission6.c */
    /* The spike traps (needles.c): Mission 6's 125 until its Essence is taken, Mission 17's 131 once a mission (its
     * flag 1), Secret Mission 11's 610 each time it's entered. */
    msg_enter(mission_mode ? mission_choice.mission : 0, room_number(room));
    blocks_enter(mission_mode ? room_number(room) : -1);   /* 611's moving blocks */
    spheres_enter(mission_mode && mission_choice.mission == 16 ? room_number(room) : -1);   /* 109's and 146's spheres */
    {   /* their models (SETM_HANG_<room>.BIN, tools/prepare_set_models.py), only while in one of those rooms */
        static unsigned char *hang_file;
        int n = room_number(room);
        setm_hang_load(0, 0);
        free(hang_file);
        hang_file = 0;
        if (mission_mode && ((mission_choice.mission == 16 && (n == 146 || n == 109)) || (mission_choice.mission == 7 && n == 105))) {
            char name[32], path[320];
            SceUID fd;
            snprintf(name, sizeof name, "SETM_HANG_%d.BIN", n);
            path_in_game_dir(path, sizeof path, name);
            fd = sceIoOpen(path, PSP_O_RDONLY, 0);
            if (fd >= 0) {
                int size = (int)sceIoLseek(fd, 0, PSP_SEEK_END);
                sceIoLseek(fd, 0, PSP_SEEK_SET);
                hang_file = size > 16 ? memalign(16, (size_t)size) : 0;
                if (!hang_file || sceIoRead(fd, hang_file, (unsigned int)size) != size || !setm_hang_load(hang_file, size)) { free(hang_file); hang_file = 0; }
                sceIoClose(fd);
            }
        }
    }
    m19_enter(mission_mode && mission_choice.mission == 19 ? room_number(room) : -1, room_is_cleared(room) || item_state[57] != 0);   /* 404's hourglass */
    wagon_enter(mission_mode ? room_number(room) : -1, previous == 240);   /* 216's ride (wagon.c): backward from 240 */
    if (bp_active()) chess_difficulty_step(0.0f, bp_floor());
    enemy_set_room(mission_mode ? room_number(room) : -1);   /* Agni & Rudra's room places (enemy.c) */
    if (mission_mode) pause_map_room(mission_choice.mission, room_number(room));   /* Status > Map's visits */
    needles_set_level(mission_difficulty());   /* [inferred] stands in for the value the game picks the level by */
    needles_enter(mission_mode ? room_number(room) : -1,
                  mission_choice.mission == 6 ? m6_skill_rearm() : room_number(room) == 610);
    if (mission_mode && mission_choice.mission == 7) m7_enter(room_number(room), item_state[45] != 0, s[1]);   /* mission7.c */
    if (mission_mode && mission_choice.mission == 11) m11_enter(room_number(room));
    if (mission_mode && mission_choice.mission == 14) m14_enter(room_number(room), room_is_cleared(room));
    if (mission_mode && mission_choice.mission == 18) m18_enter(room_number(room));
    script_wait = 0.0f;
    script_waiting_alive = -1;
    player_spawn[0] = s[0];
    player_spawn[1] = s[1];
    player_spawn[2] = s[2];
    player_spawn[3] = s[3];
    if(mission_choice.mission==10 || mission_choice.mission==12)mission10_enter(room_number(room),previous);
    if(mission_choice.mission==13)mission13_enter(room_number(room),previous);
    combat_reset(&combat);
    player->x = s[0];
    player->y = s[1];
    player->z = s[2];
    player->yaw = s[3] * 0.0174533f;
    player->on_ground = 1;
    coat_reset();
    camera_room(rooms[room].file, start);
    start_camera(player, camera);

}

static void enter_room(int room, int start, Player *player, FollowCamera *camera) {
    int previous = mission_room != ROOM_NONE ? room_number(mission_room) : -1;
    enter_room_at(room, start, previous, player, camera);
}

/* Parts of the room that hurt on touch (room_hazards: 205's and 207's bladed pillars). Touching one hurts once
 * per its interval (60 frames), as an enemy's hit, from its middle, for its kind's attack record's damage
 * (CStageSetCollision, FUN_00399c70: the record at 0x5b63d0 + kind * 0x40; kind 0, both rooms' pillars, is 900). */
static float hazard_wait;
static void hazards_update(float dt, Player *player) {
    int i;
    if (hazard_wait > 0.0f) { hazard_wait -= dt * 60.0f; return; }
    for (i = 0; i < ROOM_HAZARD_COUNT; ++i) {
        const RoomHazard *h = &room_hazards[i];
        float dx = player->x - h->x, dz = player->z - h->z, r = h->radius + PLAYER_RADIUS;
        if (h->room != mission_room || dx * dx + dz * dz > r * r) continue;
        if (player->y + 170.0f < h->y || player->y > h->y + h->height) continue;
        {
            float chest[3] = {player->x, player->y + 110.0f, player->z};
            if (combat_player_hit_damage(&combat, player, h->x, h->z, 0, h->damage)) fx_hit_spark(chest);
        }
        hazard_wait = h->interval;
        return;
    }
}

/* After the boss: EventTbl09 clears Mission 9 at 210's door 1 (demo 24), EventTbl11 Mission 11 as Dante crosses 217's
 * area 0 again (demo 30). The demos play at the clear (mission_clear_demos). */
static int boss_exit_reached(int mission, const Player *player) {
    if (enemy_alive_count() > 0) return 0;
    if (mission == 9) return fabsf(player->x - 744.0f) < 160.0f && fabsf(player->z - 3390.0f) < 120.0f;   /* door 1's box */
    return player->x > 1911.0f && player->x < 4011.0f && player->z > 1629.0f && player->z < 1729.0f;    /* area 0 */
}
/* Each frame in a mission. Returns 1 when it's cleared. Doors stay shut while there's a fight on. */
static int mission_update(float dt, unsigned int pressed, Player *player, FollowCamera *camera) {
    const MissionInfo *info = &missions[mission_choice.mission - 1];
    if(mission_choice.mission==13)mission13_update(dt*60);
    if(mission_choice.mission==10 || mission_choice.mission==12) {
        /* 201's bridge: Mission 10's Neo-Generator (item 49, EVE area 1; the switch area 0), Mission 13's item 50
         * (EventTbl12: area 2; the switch area 3), the same blocks of script. */
        int m10=mission_choice.mission==10, gen=m10?49:50;
        mission10_update(dt*60,m10 && item_is(48,2),item_is(gen,2));
        if(pressed & PSP_CTRL_CIRCLE)mission10_control(player->x,player->y,player->z,m10?0:3);
        /* The generator reacts by itself as he crosses its area: back to start 0, the bridge turns. */
        if(!m10 && room_number(mission_room)==217 && item_is(50,0))item_state[50]=1;   /* EventTbl12 217: give_item [50, 1] */
        if(room_number(mission_room)==201 && item_is(gen,1)) {
            int u;for(u=0;u<ROOM_ITEM_USE_COUNT;++u)if(room_item_uses[u].mission==mission_choice.mission && room_item_uses[u].item==gen && item_area_inside(&room_item_uses[u],player->x,player->y,player->z)) {
                const float *start=rooms[mission_room].starts[0];item_state[gen]=2;
                player->x=start[0];player->y=start[1];player->z=start[2];player->yaw=start[3]*.0174532925f;player->on_ground=1;player->vy=0;
                combat_reset(&combat);start_camera(player,camera);
            }
        }
    }
    if(mission_choice.mission==8) {
        int number=atoi(rooms[mission_room].file+5);
        float acid=mission8_acid(dt*60,player->x,player->y,player->z,player->on_ground);
        player_take_damage(player, acid, 1.0f);
        if(number==305 && !item_is(46,0))stage_hide_group(228); /* native set 200 mouth */
        if(number==302 && item_is(46,2) && !m8_boss_started) {
            enemy_add_kind(ENEMY_LEVIATHAN,4978,2651);m8_boss_started=1;
        }
        if(m8_boss_started && leviathan_boss_dying())enemy_clear_minions();
    }
    int m6 = mission_choice.mission == 6, held = room_held() || (m6 && m6_script_held(room_number(mission_room)))
        || (mission_choice.mission == 11 && m11_script_held(room_number(mission_room)));
    if (focus_cmp && cmp_enemy_audit > 1) held = 0; /* Audit rooms directly without solving their item puzzles. */
    int done = held || script_run(dt, player), i, in_a_box = 0, fighting = 0;
    bp_update(dt*60.0f,done && enemy_alive_count()==0);
    if (bp_active()) {
        float at[3],floor_y;int kind;
        if (bp_pickup_position(at)) {
            if (!stage_floor(at[0],at[1]+50,at[2],0,&floor_y)) floor_y=player->y;
            bp_pickup_fall(dt*60.0f,floor_y);
            kind=bp_pickup_collect(player->x,player->y,player->z);
            /* 0x2f3750: type 12 -> +10000 HP (or 300 red orbs at full HP),
             * type 15 -> +5000 raw DT = five runes. Tables 0x5aa560/570/580. */
            if (kind==12) {
                if (player->health>=player->health_max) shop_state.red_orbs+=300;
                else player->health=fminf(player->health_max,player->health+10000.0f);
            } else if (kind==15) player->dt_energy=fminf(player->dt_max,player->dt_energy+5.0f);
        }
    }
    if (bp_active() && room_number(mission_room)>=423 && room_number(mission_room)<=432) {
        static const int portal_v[3]={965,967,964};
        for (i=0;i<3 && i<rooms[mission_room].door_count;++i) if (bp_portal_ready(i) && !bp_portal_fx[i]) {
            const RoomDoor *d=&rooms[mission_room].doors[i];
            float at[3]={d->box[0],d->box[1]+17.0f,d->box[2]};
            bp_portal_fx[i]=nfx_spawn(NFX_PALACE,portal_v[i],at,0,1);
        }
    }
    if (bp_active()) {
        float at[3];
        int ready = 0;
        for (i = 0; i < rooms[mission_room].door_count; ++i) ready |= bp_portal_ready(i);
        if (ready && bp_warp_at(room_number(mission_room), at)) {
            if (!bp_warp_fx) { bp_warp_fx = nfx_spawn(NFX_BP_WARP, 487, at, 0.0f, 1); sfx_play_room(83, 40, 0.0f, 1.0f); bp_warp_sound = 0.0f; }
            if ((bp_warp_sound += dt * 60.0f) >= 90.0f) { bp_warp_sound = 0.0f; sfx_play_room(82, 40, 0.0f, 1.0f); }
        }
    }
    if(mission_choice.mission==20 && room_number(mission_room)==12){
        /* EventTbl20's room 12 script: credits_fight.c. */
        if(!credits_fight_active()){credits_fight_begin();if(focus_cmp && cmp_credits_at)credits_fight_skip((float)cmp_credits_at);if(focus_cmp && cmp_credits_kills)credits_fight_test_kills(cmp_credits_kills);}
        m20_ending_frames+=dt*60;
        { unsigned int t0_ = sceKernelGetSystemTimeLow(); int end_ = credits_fight_update(dt*60); PROF_ADD(9, t0_); if(end_ && !(focus_cmp && cmp_enemy_audit==2)){enemy_kill_all();return 1;} }
    }
    if (mission_choice.mission == 7 && m7_fight_on()) done = 0;   /* 136's return ambush (mission7.c) */
    {
        int was = fight_seal_on;
        fight_seal_on = !done || enemy_alive_count() > 0 || (mission_choice.mission==13 && mission13_busy());
        /* FUN_0031d270 / 0031c8b0: a seal fading in plays the system bank's 5, fading out 6 (once for the room's). */
        if (fight_seal_on != was) {
            int k, any = 0, seal, colour;
            for (k = 0; k < rooms[mission_room].door_count; ++k) any |= fight_door_shut(k, &seal, &colour) && seal >= 0;
            if (any) sfx_play(fight_seal_on ? 5 : 6, 0.0f, 1.0f);
        }
    }
    fight_seal_alpha += ((fight_seal_on ? 1.0f : 0.0f) - fight_seal_alpha) * fminf(1.0f, dt * 4.0f);
    const RoomLift *lift = room_lift();
    door_prompt_time = 0.0f;
    seal_update(dt * 60.0f);
    {
        float at[3] = {player->x, player->y, player->z};
        gim_seals_update(at, dt * 60.0f);
    }
    hazards_update(dt, player);
    crystals_update(dt);
    if (mission_choice.mission == 7) {
        static int m7_tick;
        m7_update(dt);
        if (focus_cmp && (m7_tick++ % 30) == 0) {
            char line[160];
            m7_status(line, sizeof(line));
            snprintf(line + strlen(line), sizeof(line) - strlen(line), " items=%d%d%d lift=%.0f", item_state[43], item_state[44], item_state[45], lift_y);
            vergil_boss_note(line, player->x, player->y, player->z, (float)enemy_alive_count());
        }
    }
    if (mission_choice.mission == 11) m11_update(dt);
    if (mission_choice.mission == 17) {
        int next = 0, start = 0;
        doppelganger_boss_dante(player->yaw);
        if (m17_move(room_number(mission_room), player->x, player->y, player->z, room_is_cleared(room_named("ROOM_139.BIN")), &next, &start)) {
            char want[16];
            snprintf(want, sizeof(want), "ROOM_%03d.BIN", next);
            if (room_named(want) >= 0) { enter_room(room_named(want), start, player, camera); return 0; }
        }
    }
    if (bp_active()) doppelganger_boss_dante(player->yaw);
    if (mission_choice.mission == 15) {
        static int m15_tick;
        m15_update(dt);
        if (focus_cmp && (m15_tick++ % 30) == 0) {
            char line[160];
            m15_status(line, sizeof(line));
            snprintf(line + strlen(line), sizeof(line) - strlen(line), " items=%d%d%d", item_state[52], item_state[53], item_state[54]);
            vergil_boss_note(line, player->x, player->y, player->z, (float)enemy_alive_count());
        }
    }
    if (mission_choice.mission == 12) {
        static float give_wait;
        float to[4];
        /* EventTbl12 228, after Geryon (demo 34): wait 30, give_item [34, 1], no pickup to walk to. Mission Clear
         * waits for it below. */
        if (room_number(mission_room) == 228 && done && enemy_alive_count() == 0 && item_is(34, 0)) {
            give_wait += dt * 60.0f;
            if (give_wait >= 30.0f) {
                const char *name = player_own_item(34);
                item_state[34] = 1;
                if (name) { pickup_caption = name; pickup_caption_time = 3.0f; }
            }
        } else give_wait = 0.0f;
        if (m12_warp(room_number(mission_room), to)) {   /* mission12.c: the bridge falls */
            pending_room_demo = 33;   /* its demo (Geryon off the bridge, it falls), then on at start 2 */
            player->x = to[0]; player->y = to[1]; player->z = to[2];
            player->yaw = to[3] * 0.0174533f;
            player->vy = 0.0f;
            player->on_ground = 1;
            combat_reset(&combat);
            start_camera(player, camera);
        }
    }
    if (mission_choice.mission == 14 && m14_update(dt, player->x, player->y, player->z)) return 1;
    if (mission_choice.mission == 18 && m18_update(player->x, player->y, player->z, done)) return 1;   /* 403's mirror: demo 50 */
    {
        /* The Secret Missions (secret_missions.c): their entries in this mission's rooms, and the one being played. */
        SmView v;
        int prompt = 0, go_room = 0, go_start = 0, k;
        float go_place[4];
        const RoomLift *l = room_lift();
        v.room = room_number(mission_room); v.x = player->x; v.y = player->y; v.z = player->z;
        v.on_ground = player->on_ground; v.health = player->health; v.alive = enemy_alive_count(); v.fight_done = done;
        v.breakables_left = 0;
        for (k = 0; k < ROOM_BREAKABLE_COUNT; ++k) v.breakables_left += room_breakables[k].room == mission_room && !breakable_broken[k];
        v.lift_top = l && lift_y >= l->high - 1.0f;
        v.pressed = pressed;
        if (sm_update(dt, &v, &prompt, &go_room, &go_start, go_place)) {
            char want[16];
            snprintf(want, sizeof(want), "ROOM_%03d.BIN", go_room);
            if (room_named(want) >= 0) {
                enter_room(room_named(want), go_start, player, camera);
                if (go_place[3] != 0.0f) {
                    /* Back at the red structure, when there's floor under it (else at the room's start). */
                    float g;
                    if (mission_floor(go_place[0], go_place[1] + 50.0f, go_place[2], 0.0f, &g) && g > go_place[1] - 150.0f) {
                        player->x = go_place[0]; player->y = g; player->z = go_place[2];
                        start_camera(player, camera);
                    }
                }
            }
            return 0;
        }
        if (prompt) door_prompt_time = 1.0f;
    }   /* 008's area 0: demo 326 */
    needles_update(dt, player->x, player->y, player->z, player->on_ground);
    blocks_update(dt, &player->x, &player->y, &player->z, player->on_ground);
    spheres_update(dt);
    if (mission_mode) wagon_update(dt);
    if (mission_mode && mission_choice.mission == 19) m19_update(dt);   /* 405's mirrors, 404's hourglass */
    if (m6) {
        int prompt = 0;
        if (m6_update(dt, pressed, player->x, player->y, player->z, player->on_ground, !done || enemy_alive_count() > 0, &prompt)) return 1;
        if (prompt) door_prompt_time = 1.0f;
    }
    {
        /* Tests: where he is, every 30 frames (and Mission 6's own state). */
        static int m_tick;
        if (focus_cmp && !cmp_no_trace && (m_tick++ % 30) == 0) {   /* "notrace 1": off, to time a run as played */
            char path[320], line[256] = "";
            FILE *f;
            path_in_game_dir(path, sizeof(path), "M6_LOG.TXT");
            if (m6) m6_status(line, sizeof(line));
            if (mission_choice.mission == 11) m11_status(line, sizeof(line));
            if (mission_choice.mission == 14) m14_status(line, sizeof(line));
            if (mission_choice.mission == 18) m18_status(line, sizeof(line));
            if (mission_choice.mission == 19) m19_status(line, sizeof(line));
            if (!line[0] || sm_active()) sm_status(line, sizeof(line));
            float ep[3] = {0, 0, 0};
            if (enemy_active()) enemy_position(ep);
            if ((f = fopen(path, "a"))) { fprintf(f, "%d orbs=%d ak=%d dv=%d mw=%d att=%d jm=%d og=%d room=%d pos=%.0f,%.0f,%.0f alive=%d hp=%.0f items=%d%d%d e=%.0f,%.0f,%.0f %s\n", m_tick, shop_state.red_orbs, player->air_kind, player->devil, player->melee_weapon, player->attacking, player->jump_motion, player->on_ground, room_number(mission_room), player->x, player->y, player->z, enemy_alive_count(), player->health, item_state[47], item_state[46], item_state[45], ep[0], ep[1], ep[2], line); fclose(f); }
        }
    }
    shaft_update(dt, player);
    if (focus_cmp && lift && (testroom_frame % 30) == 0) vergil_boss_note("lift", player->x, player->y, player->z, lift_y);
    if (lift && lift->mission) {
        /* Mission 7's elevators (137 and 100): powered (its item used), standing on it carries Dante to its
         * other end, where a door takes him on; stepping off and on again turns it round. */
        int on = over_lift(lift, player->x, player->z) && fabsf(player->y - lift_y) < 40.0f;
        int powered = lift->need_item < 0 || item_is(lift->need_item, 2);
        if (lift->mission == 15) powered = item_is(52, 2) && item_is(53, 2) && item_is(54, 2);
        if (!on) lift_rearm = 1;
        if (on && powered && lift_rearm && (lift_y <= lift->low || lift_y >= lift->high)) {
            lift_dir = lift_y >= lift->high ? -1 : 1;
            lift_on = 1;
            lift_rearm = 0;
        }
        if (lift->mission == 15 && lift_on && !on && player->y < lift_y - 80.0f) lift_dir = -1;
        if (lift_on && (on || (lift->mission == 15 && lift_dir < 0))) {
            /* CStageSetLift types 9 (137, FUN_003e5ed0) and 10 (100, FUN_003e6410): down 8 cm a frame; up 5 (137) or
             * 10 (100). */
            float speed = lift_dir < 0 ? 8.0f : room_number(mission_room) == 137 ? 5.0f : 10.0f;
            lift_y += lift_dir * speed * 60.0f * dt;
            if (lift_y <= lift->low) { lift_y = lift->low; lift_on = 0; }
            if (lift_y >= lift->high) { lift_y = lift->high; lift_on = 0; }
            if (on) {
                player->y = lift_y;
                player->vy = 0.0f;
            }
            if (!lift_on && on) {
                /* At the end of its run: the door it serves takes him on (100's into 137 is a thin box beside it). */
                int k;
                for (k = 0; k < rooms[mission_room].door_count; ++k) {
                    const RoomDoor *d = &rooms[mission_room].doors[k];
                    float dx = d->box[0] - lift->x, dz = d->box[2] - lift->z;
                    if (dx * dx + dz * dz > 300.0f * 300.0f || fabsf(d->box[1] - lift_y) > 300.0f || d->next == ROOM_NONE) continue;
                    if (lift_index < 16) elevator_left[lift_index] = lift_y == 0.0f ? 0.01f : lift_y;
                    enter_room(d->next, d->start, player, camera);
                    return 0;
                }
            }
        }
        if (lift_index < 16) elevator_left[lift_index] = lift_y == 0.0f ? 0.01f : lift_y;
        stage_set_lift(lift_y - lift->switch_pos[1]);   /* its model rests where its top is in the stage */
    } else if (lift) {
        /* The switch: strike it or press O by it. Then the lift carries him up while he stands on it, and
         * comes back down when he's off it. */
        float sx = player->x - lift->switch_pos[0], sz = player->z - lift->switch_pos[2];
        int on = over_lift(lift, player->x, player->z) && fabsf(player->y - lift_y) < 40.0f;
        if (!lift_on && sx * sx + sz * sz < 220.0f * 220.0f && fabsf(player->y - lift->switch_pos[1]) < 250.0f) {
            door_prompt_time = 1.0f;
            if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_SQUARE | PSP_CTRL_TRIANGLE)) lift_on = 1;
        }
        /* A riding lift slows with each enemy on it (the room's living ones stand in for FUN_003e5d30's count). */
        int riding = lift->high - lift->low > 3000.0f;
        if (riding && lift_on && lift_y > lift->low + 1500.0f) enemy_drop_below(lift_y - 1500.0f);   /* fell off the lift */
        if (lift_on && on && lift_y < lift->high && (!riding || riding_lift_speed(enemy_alive_count()) > 0.0f)) {
            lift_y += (riding ? riding_lift_speed(enemy_alive_count()) : LIFT_SPEED) * dt;
            if (lift_y > lift->high) lift_y = lift->high;
            player->y = lift_y;
        } else if (lift_on && !on && lift_y > lift->low) {
            lift_y -= (riding ? RIDING_FALL_SPEED : LIFT_SPEED) * dt;
            if (lift_y < lift->low) lift_y = lift->low;
        }
        stage_set_lift(lift_y - lift->low);
    }
    if (pad_flight && room_number(mission_room) == 119) {
        /* The scripted arc guides him across the shaft to the next pod's landing point. */
        float t = fminf(highfly_hop.elapsed + dt, highfly_hop.duration);
        float f = t / highfly_hop.duration;
        float travel = f * f * (3.0f - 2.0f * f);
        highfly_hop.elapsed = t;
        player->x = highfly_hop.from[0] + (highfly_hop.to[0] - highfly_hop.from[0]) * travel;
        player->y = highfly_hop.from[1] + t * (highfly_hop.up - 0.5f * PLAYER_GRAVITY * t);
        player->z = highfly_hop.from[2] + (highfly_hop.to[2] - highfly_hop.from[2]) * travel;
        player->vy = highfly_hop.up - PLAYER_GRAVITY * t;
        player->on_ground = t >= highfly_hop.duration;
        if (player->on_ground) {
            player->y = highfly_hop.to[1];
            player->vy = 0.0f;
            player->free_fall = 0;
            pad_flight = 0;
        }
    }
    for (i = 0; i < ROOM_CATAPULT_COUNT; ++i) {
        /* A super jump pad (CStageSetCatapult): landing on it throws Dante up to the next pad, 3000 above, or from
         * the last one to the top level's door [approximation: the game throws him straight up beside the side
         * passages; the arc and its height aren't decoded]. */
        const RoomCatapult *c = &room_catapults[i];
        float tx, ty, tz, rise, up, fall, t, dx = player->x - c->x, dz = player->z - c->z;
        int k, next_pad = 0, first_pod_jump;
        if (c->room != mission_room) continue;
        /* The first High-fly pod sits behind a lip. Accept a jump into its near edge so the lip's collision
         * cannot stop Dante just before he reaches the pad's floor. */
        first_pod_jump = room_number(mission_room) == 119 && c->y < 500.0f
            && !player->on_ground && (player->air_kind == AIR_JUMP || player->air_kind == AIR_HIKE)
            && player->y >= c->y - 250.0f && player->y <= c->y + 40.0f && dx * dx + dz * dz < 175.0f * 175.0f;
        if (!first_pod_jump && (!player->on_ground || fabsf(player->y - c->y) > 40.0f
            || fabsf(dx) > c->half || fabsf(dz) > c->half)) continue;
        tx = c->x; ty = c->y + 3000.0f; tz = c->z;
        for (k = 0; k < ROOM_CATAPULT_COUNT; ++k)
            if (room_catapults[k].room == c->room && room_catapults[k].y > c->y + 1000.0f && room_catapults[k].y < c->y + 4000.0f) {
                tx = room_catapults[k].x; ty = room_catapults[k].y; tz = room_catapults[k].z;
                next_pad = 1;
            }
        if (!next_pad && room_number(mission_room) == 119) {
            const float *landing = rooms[mission_room].starts[1];
            tx = landing[0]; ty = landing[1]; tz = landing[2];
        } else if (!next_pad) {
            /* The last pad: to the top level, where the room's highest door is. */
            const Room *r = &rooms[mission_room];
            for (k = 0; k < r->door_count; ++k) if (r->doors[k].box[1] > c->y + 1000.0f) {
                tx = r->doors[k].box[0] + 150.0f; ty = r->doors[k].box[1] + 10.0f; tz = r->doors[k].box[2] + 150.0f;
            }
        }
        rise = ty - player->y;
        up = sqrtf(2.0f * PLAYER_GRAVITY * (rise + 300.0f));
        fall = sqrtf(2.0f * PLAYER_GRAVITY * 300.0f);
        t = (up + fall) / PLAYER_GRAVITY;
        if (room_number(mission_room) == 119) {
            highfly_hop.from[0] = player->x; highfly_hop.from[1] = player->y; highfly_hop.from[2] = player->z;
            highfly_hop.to[0] = tx; highfly_hop.to[1] = ty; highfly_hop.to[2] = tz;
            highfly_hop.elapsed = 0.0f;
            highfly_hop.duration = t;
            highfly_hop.up = up;
        }
        pad_vx = (tx - player->x) / t;
        pad_vz = (tz - player->z) / t;
        player->vy = up;
        player->on_ground = 0;
        player->jump_motion = -1;
        player->air_kind = AIR_NONE;   /* a free fall: not the jump's own arc */
        player->free_fall = 1;
        player->y += 1.0f;
        pad_flight = 1;
        break;
    }
    if (pad_flight && room_number(mission_room) != 119) {
        if (player->on_ground) { pad_flight = 0; player->free_fall = 0; }
        else { player->x += pad_vx * dt; player->z += pad_vz * dt; }
    }
    for (i = 0; i < ROOM_SHOP_COUNT; ++i) {
        /* A Divinity Statue: O by it opens the shop, when there's no fight on. */
        const RoomShop *s = &room_shops[i];
        float sx = player->x - s->x, sz = player->z - s->z;
        if (s->room != mission_room || !done || enemy_alive_count() > 0) continue;
        if (sx * sx + sz * sz > 260.0f * 260.0f || fabsf(player->y - s->y) > 300.0f) continue;
        {
            /* A door's box takes the press first: 123's statue stands 245 cm from its door to 122. */
            int k, at_door = 0;
            for (k = 0; k < rooms[mission_room].door_count; ++k) {
                const RoomDoor *d = &rooms[mission_room].doors[k];
                if (fabsf(player->x - d->box[0]) < d->box[3] * 0.5f + DOOR_MARGIN && fabsf(player->z - d->box[2]) < d->box[5] * 0.5f + DOOR_MARGIN
                    && player->y > d->box[1] - DOOR_BELOW && player->y < d->box[1] + d->box[4]) at_door = 1;
            }
            if (at_door) continue;
        }
        door_prompt_time = 1.0f;
        if (pressed & PSP_CTRL_CIRCLE) {
            shop_run(&shop_state, cmp_menu ? menu_script_pad : NULL, cmp_menu ? menu_test_shot : NULL, 100000);
            shop_closed = 1;
            return 0;
        }
    }
    if (pickup_caption_time > 0.0f) pickup_caption_time -= dt;
    for (i = 0; done && enemy_alive_count() == 0 && i < ROOM_KEY_ITEM_COUNT; ++i) {
        /* A key item: O by it (CItemKey's 200 cm) takes it. */
        const RoomKeyItem *k = &room_key_items[i];
        float kx = player->x - k->x, kz = player->z - k->z;
        if (!key_item_shown(k) || kx * kx + kz * kz > 200.0f * 200.0f || fabsf(player->y - k->y) > 300.0f) continue;
        door_prompt_time = 1.0f;
        if (pressed & PSP_CTRL_CIRCLE) {
            float at[3] = {k->x, k->y, k->z};
            const char *name = player_own_item(k->item);   /* a weapon or a style: his from now on */
            item_state[k->item] = 1; fx_hit_spark(at); pressed &= ~PSP_CTRL_CIRCLE;
            if (name) { pickup_caption = name; pickup_caption_time = 3.0f; }
        }
    }
    {
        /* Where one's used: examine inside its area while holding it. One examine uses every item held for that
         * spot, as EventTbl15's does with 219's three Orihalcon Fragments. */
        unsigned int examine = pressed & PSP_CTRL_CIRCLE;
        for (i = 0; done && enemy_alive_count() == 0 && i < ROOM_ITEM_USE_COUNT; ++i) {
            const RoomItemUse *u = &room_item_uses[i];
            if (u->mission != mission_choice.mission || u->room != mission_room || !item_is(u->item, 1)) continue;
            if (!item_area_inside(u, player->x, player->y, player->z)) continue;
            door_prompt_time = 1.0f;
            if (examine) { float at[3] = {player->x, player->y + 100.0f, player->z}; item_state[u->item] = 2; item_opens_apply(); fx_hit_spark(at); pressed &= ~PSP_CTRL_CIRCLE; }
        }
    }
    {
        /* The event scripts' messages (messages.c): examine texts and the like, in their text box. */
        MsgEnv env;
        if (enemy_alive_count() > 0) msg_room_fought = 1;
        msg_player = player;
        msg_fill_env(&env, player, (pressed & PSP_CTRL_CIRCLE) != 0, done);
        if (msg_update(dt, pressed, &env)) pressed &= ~(PSP_CTRL_CIRCLE | PSP_CTRL_CROSS);
        /* Test runs don't wait for the events (their inputs are timed): each is skipped as START would, unless
         * the scene asks to see them (events=1). */
        if (focus_cmp && !cmp_events_play && msg_event_on()) { msg_event_skip(&env, 1); msg_update(0.0f, 0, &env); }
        /* A group a block just started (404's hourglass): this frame's "done" was worked out before it. */
        if (script_restarted) { script_restarted = 0; done = 0; }
    }
    if (info->goal_room == mission_room && room_is_cleared(info->goal_after) && done && enemy_alive_count() == 0) {
        /* The mission's item: walk up to it and press O. */
        float gx = player->x - info->goal[0], gz = player->z - info->goal[2];
        if (gx * gx + gz * gz < 160.0f * 160.0f && fabsf(player->y - info->goal[1]) < 300.0f) {
            door_prompt_time = 1.0f;
            if (pressed & PSP_CTRL_CIRCLE) return 1;
        }
    }
    if (!done || enemy_alive_count() > 0) {
        int seal, colour;
        /* The fight's doors are shut until it's over: push him back out of their boxes. */
        for (i = 0; doors_armed && i < rooms[mission_room].door_count; ++i) {
            const RoomDoor *d = &rooms[mission_room].doors[i];
            float dx = player->x - d->box[0], dz = player->z - d->box[2];
            float hx = d->box[3] * 0.5f + DOOR_MARGIN, hz = d->box[5] * 0.5f + DOOR_MARGIN;
            if (!fight_door_shut(i, &seal, &colour)) continue;
            if (fabsf(dx) >= hx || fabsf(dz) >= hz) continue;
            if (player->y < d->box[1] - DOOR_BELOW || player->y > d->box[1] + d->box[4]) continue;
            if (hx - fabsf(dx) < hz - fabsf(dz)) player->x = d->box[0] + (dx < 0.0f ? -hx : hx);
            else player->z = d->box[2] + (dz < 0.0f ? -hz : hz);
        }
        if (!doors_armed) {
            int inside = 0;
            for (i = 0; i < rooms[mission_room].door_count; ++i) {
                const RoomDoor *d = &rooms[mission_room].doors[i];
                if (fabsf(player->x - d->box[0]) < d->box[3] * 0.5f + DOOR_MARGIN && fabsf(player->z - d->box[2]) < d->box[5] * 0.5f + DOOR_MARGIN
                && player->y > d->box[1] - 400.0f && player->y < d->box[1] + d->box[4]) inside = 1;
            }
            if (!inside) doors_armed = 1;
        }
        /* The doors the script leaves alone stay usable mid-fight, as in the game (story missions only). */
        if (mission_choice.mission >= 1 && mission_choice.mission <= 20 && !sm_active() && !bp_active()) {
            fighting = 1;
            goto walk_doors;
        }
        return 0;
    }
    if (!held) room_set_cleared(mission_room);
    if (!held && mission_choice.mission == 15) m15_ambush_cleared();
    if (!held && mission_choice.mission == 18) m18_cleared(room_number(mission_room));
    /* A direct-room audit must finish its requested samples after the last
     * wave dies, without entering the blocking Mission Clear menu or taking
     * a scripted exit. Ordinary audit mode still exercises normal routes. */
    if (focus_cmp && cmp_enemy_audit == 2) return 0;
    if (bp_active()) {
        int near=0;
        if (bp_finished()) return 1;
        for (i=0;i<rooms[mission_room].door_count;++i) {
            const RoomDoor *d=&rooms[mission_room].doors[i];
            if (fabsf(player->x-d->box[0])>d->box[3]*0.5f+60.0f ||
                fabsf(player->z-d->box[2])>d->box[5]*0.5f+60.0f ||
                player->y<d->box[1]-100.0f || player->y>d->box[1]+d->box[4]+100.0f) continue;
            near=1;
            if (doors_armed && bp_portal_ready(i)) {
                int next,start; char name[24];
                door_prompt_time=1.0f;
                if (d->press && !(pressed & PSP_CTRL_CIRCLE)) continue;
                if (bp_route(i,&next,&start)) {
                    snprintf(name,sizeof name,"ROOM_%03d.BIN",next);
                    enter_room(room_named(name),start,player,camera); return 0;
                }
            }
        }
        if (!near) doors_armed=1;
        return 0;
    }
    if (mission_choice.mission == 12 || mission_choice.mission == 11) {
        int next = 0, start = 0;
        if (mission_choice.mission == 12 ? m12_room_done(room_number(mission_room), &next, &start)
                                         : m11_room_done(room_number(mission_room), &next, &start)) {   /* mission12.c: the ride's end */
            char want[16];
            snprintf(want, sizeof(want), "ROOM_%03d.BIN", next);
            if (room_named(want) >= 0) { enter_room(room_named(want), start, player, camera); return 0; }
        }
    }
    if(mission_choice.mission==20){
        if(room_number(mission_room)==411 && vergil_boss_dying()){
            m20_boss_defeated=1;m20_ending_frames=0;
            enter_room(room_named("ROOM_012.BIN"),0,player,camera);
        }
        return 0; /* The timed ending, not the arena's dummy exit, clears M20. */
    }
    if (mission_choice.mission == 16 && !held && room_number(mission_room) == 115) {
        player_own_item(33);   /* Kalina Ann, awarded on arrival in the High-fly Zone. */
        enter_room(room_named("ROOM_119.BIN"), 0, player, camera);
        return 0;
    }
    if (mission_choice.mission == 16 && room_number(mission_room) == 119
        && msg_in_area(1, player->x, player->y, player->z)) {
        door_prompt_time = 1.0f;
        if (pressed & PSP_CTRL_CIRCLE) return 1;
    }
    if (info->clear_room == mission_room && (mission_choice.mission != 12 || !item_is(34, 0)) && (mission_choice.mission!=10 || mission10_clear_area(player->x,player->y,player->z)) && ((mission_choice.mission != 9 && mission_choice.mission != 11) || mission_clear_wait > 0.0f || boss_exit_reached(mission_choice.mission, player)) && (mission_choice.mission!=8 || (m8_boss_started && leviathan_boss_dying()))) {
        /* This mission ends with this room's boss. */
        mission_clear_wait += dt;
        return mission_clear_wait > 2.0f;
    }
    if (!m6 && mission_choice.mission != 14 && mission_choice.mission != 16 && mission_choice.mission != 18 && !sm_active() && info->end_room == ROOM_NONE && info->goal_room == ROOM_NONE && info->clear_room == ROOM_NONE) {
        mission_clear_wait += dt;
        return mission_clear_wait > 2.0f;
    }
walk_doors:
    for (i = 0; i < rooms[mission_room].door_count; ++i) {
        const RoomDoor *d = &rooms[mission_room].doors[i];
        float mx = d->box[3] * 0.5f + DOOR_MARGIN, mz = d->box[5] * 0.5f + DOOR_MARGIN;
        if (mission_choice.mission < d->low || mission_choice.mission > d->high) continue;
        if (door_gated(d)) continue;
        if (fighting) {   /* mid-fight: not its shut doors, nor the mission's way out */
            int seal, colour;
            if (fight_door_shut(i, &seal, &colour) || d->number == info->end_room) continue;
        }
        if (player->y < d->box[1] - 400.0f || player->y > d->box[1] + d->box[4]) continue;   /* a door on another floor */
        if (player->x < d->box[0] - mx || player->x > d->box[0] + mx || player->z < d->box[2] - mz || player->z > d->box[2] + mz) continue;
        /* Dante often arrives standing in the door he came through: it waits until he's stepped out
         * sideways, since he can land and bounce through its height. */
        in_a_box = 1;
        if (!doors_armed) continue;
        /* A tower has doors at many heights. The temporary end of a mission can be above the floor. */
        if (d->number != info->end_room && (player->y < d->box[1] - DOOR_BELOW || player->y > d->box[1] + d->box[4])) continue;
        if (d->press) {
            door_prompt_time = 1.0f;
            if (!(pressed & PSP_CTRL_CIRCLE)) continue;
        }
        if (d->number == info->end_room) return 1;   /* the way out of the mission */
        if (m6) {
            int next = 0, start = 0;
            if (m6_door_route(room_number(mission_room), i, &next, &start)) {
                char want[16];
                snprintf(want, sizeof(want), "ROOM_%03d.BIN", next);
                if (room_named(want) >= 0) { enter_room(room_named(want), start, player, camera); return 0; }
            }
        }
        if (mission_choice.mission == 15) {
            int next = 0, start = 0;
            if (m15_door_route(room_number(mission_room), i, &next, &start)) {   /* the coloured doors */
                char want[16];
                snprintf(want, sizeof(want), "ROOM_%03d.BIN", next);
                if (room_named(want) >= 0) { enter_room(room_named(want), start, player, camera); return 0; }
            }
        }
        if (mission_choice.mission == 7) {
            int next = 0, start = 0;
            if (m7_door_route(room_number(mission_room), i, &next, &start)) {
                char want[16];
                snprintf(want, sizeof(want), "ROOM_%03d.BIN", next);
                if (room_named(want) >= 0) { enter_room(room_named(want), start, player, camera); return 0; }
            }
        }
        if (d->next == ROOM_NONE) continue;           /* a room that isn't built */
        enter_room(d->next, d->start, player, camera);
        return 0;
    }
    if (!in_a_box) doors_armed = 1;
    return 0;
}

static void menu_clear_shot(int frame) {
    /* The results screen as it goes: tests' MENU_RESULT_<frame>.BMP. */
    static const int at[] = {60, 300, 700, 1000, 1400};
    unsigned int k;
    for (k = 0; k < sizeof at / sizeof at[0]; ++k)
        if (frame == at[k]) { char name[40]; snprintf(name, sizeof name, "MENU_RESULT_%d.BMP", frame); capture_frame(menu_draw_buffer, name); }
}

/* Real-time cutscenes waiting to play (demo.c); the main loop plays them in turn, then starts the mission afresh. */
static int demo_queue[8], demo_queue_len, demo_queue_at;
/* What follows the queue: 0 the mission starts afresh (its opening), 1 its clear screen (demo_clear_due), 2 play goes on
 * in the room (its stage read back, Dante at demo_resume_start). */
static int demo_queue_then, demo_clear_due, demo_clear_played, demo_resume_start = -1;

/* Demos inside the missions, from the event scripts' ROOM blocks: a boss's entrance (counter 0 still 0 and Dante in the
 * room's EVE area, sw_in_area [area]: until then the room's script, and so the boss, waits) and its defeat (the counter
 * at its step and the room's enemies cleared: sw_enemies_cleared), each then putting Dante at a start of the room
 * (AFTER_DEMO's goto_room). Only those that stay in the room are here. */
typedef struct { unsigned char mission; short room, demo; unsigned char cleared; signed char start, area; } RoomDemo;
static const RoomDemo room_demos[] = {
    {3, 6, 6, 0, 2, 0}, {3, 6, 7, 1, 2, -1},          /* Cerberus appears / beaten */
    {5, 121, 12, 0, 3, 1}, {5, 121, 13, 1, 2, -1},    /* the Jester's room */
    {9, 210, 22, 0, 2, 0}, {9, 210, 23, 1, 3, -1},    /* Nevan */
    {11, 217, 28, 0, 2, 0}, {11, 217, 29, 1, 3, -1},  /* Beowulf */
    {12, 228, 32, 0, 0, 0}, {12, 228, 34, 1, 2, -1},  /* Geryon: his entrance; 33 (the bridge falls) is mission12.c's; his defeat */
    {16, 115, 44, 0, 2, 1},                           /* Lady */
    {17, 139, 48, 1, 1, -1},                          /* the Doppelganger beaten */
};
/* Demos between rooms: the script plays them in one room and its AFTER_DEMO goes to the next, which the port's own flow
 * reaches by a door or a defeat: played as Dante arrives. 7: 142's area 0 (17) to 144; 17: 143's area 0 (47) to 139;
 * 19: 408 (52) to 421; 20: Vergil beaten in 411 (57, 58) to 012; 13: 232's door 1 to Vergil's arena, which its script
 * retargets to 37 (door_retarget 1, 1, 37, 0; 37's AFTER_DEMO, filed after 233, goes to 234 start 0), to 234. */
typedef struct { unsigned char mission; short from, to, demo[2]; } TransitDemo;
static const TransitDemo transit_demos[] = {
    {7, 142, 144, {17, -1}}, {17, 143, 139, {47, -1}}, {19, 408, 421, {52, -1}}, {20, 411, 12, {57, 58}},
    {13, 232, 234, {37, -1}},
    {16, 115, 119, {45, -1}},
};
#define TRANSIT_DEMOS (int)(sizeof(transit_demos) / sizeof(transit_demos[0]))
static unsigned char transit_demo_played[TRANSIT_DEMOS];
#define ROOM_DEMOS (int)(sizeof(room_demos) / sizeof(room_demos[0]))
static unsigned char room_demo_played[ROOM_DEMOS];
static int room_demo_last_room = -1;

static void queue_demo(int id);
/* A room demo due now (kind 0 on entering, 1 once cleared), queued to resume play; 1 if one was. */
static int queue_room_demo(int mission, int room, int cleared, const Player *p) {
    int k;
    for (k = 0; k < ROOM_DEMOS; ++k) {
        const RoomDemo *r = &room_demos[k];
        if (r->mission != mission || r->room != room || r->cleared != cleared || room_demo_played[k]) continue;
        if (r->area >= 0 && !msg_in_area(r->area, p->x, p->y, p->z)) continue;   /* not yet in its area */
        room_demo_played[k] = 1;
        queue_demo(r->demo);
        demo_resume_start = r->start;
        return 1;
    }
    return 0;
}
/* This room's boss entrance still to play (its script waits for it, room_held). */
static int room_entrance_waiting(void) {
    int k, room;
    if (cmp_no_demo || mission_room == ROOM_NONE) return 0;
    room = room_number(mission_room);
    for (k = 0; k < ROOM_DEMOS; ++k)
        if (room_demos[k].mission == mission_choice.mission && room_demos[k].room == room && !room_demos[k].cleared
            && room_demos[k].area >= 0 && !room_demo_played[k]) return 1;
    return 0;
}
/* "nodemo": a test skips the cutscenes (cmp_no_demo) */
/* Vergil mode plays none of the story's scenes but 220 and 329 (FUN_0020be20: op 5 skipped for character 3; FUN_0020a210). */
static void queue_demo(int id) { if (!cmp_no_demo && demo_queue_len < 8 && (!vergil_mode || id == 220 || id == 329)) demo_queue[demo_queue_len++] = id; }

/* Demo Digest's list (menu.c), played one at a time through the queue (then 3), a movie (318 on: the demo record's
 * 0xffff, MDATA2.AFS entry id - 318) played as it comes up. */
static short digest_ids[66];
static int digest_count, digest_at;
static void play_movie(const char *path);
static int digest_next(void) {
    static const char *const named[4] = {"MOVIES/OPENING.MOV", "MOVIES/M1_INTRO.MOV", "MOVIES/M3_INTRO_A.MOV", "MOVIES/M3_INTRO_B.MOV"};
    while (digest_at < digest_count) {
        int id = digest_ids[digest_at++];
        if (id >= 318) {
            char path[32];
            if (id < 322) play_movie(named[id - 318]);
            else { snprintf(path, sizeof path, "MOVIES/D%03d.MOV", id); play_movie(path); }
            continue;
        }
        demo_queue_len = demo_queue_at = 0;
        demo_queue[demo_queue_len++] = id;
        demo_queue_then = 3;
        return 1;
    }
    return 0;
}

/* Each mission's opening, from its event script's first op and the AFTER_DEMO sections it chains through to the
 * mission-start screen (tools/event_dump.py; docs/CUTSCENES.md): the real-time demos among them. Movies (ids 318
 * on, MDATA2's rows in order) are played as before. */
static const short mission_opening_demos[21][3] = {
    {-1}, {-1}, {3, -1}, {5, 123, -1}, {9, -1}, {11, -1}, {-1}, {16, -1}, {-1}, {-1}, {25, -1}, {27, -1}, {31, -1},
    {36, -1}, {39, -1}, {41, -1}, {43, -1}, {46, -1}, {49, -1}, {51, -1}, {55, 56, -1},
};

/* The real-time demos before each mission's clear (the AFTER_DEMO sections that end in mission_clear, and the demos
 * chained into them): 1: 2; 3: 8; 4: 10; 6: 15; 8: 20; 9: 24; 10: 26; 11: 30; 12: 35; 15: 42; 18: 50; 20: 59, 60. The others end
 * on a movie or no demo. 2: 114 (after movie 320) and 14: 326 are one scene, its city stage baked unsubdivided. */
static const short mission_clear_demos[21][3] = {
    {-1}, {2, -1}, {114, -1}, {8, -1}, {10, -1}, {-1}, {15, -1}, {-1}, {20, -1}, {24, -1}, {26, -1}, {30, -1}, {35, -1},
    {-1}, {326, -1}, {42, -1}, {-1}, {-1}, {50, -1}, {-1}, {59, 60, -1},
};

static void play_intro(int mission) {
    int k;
    if (mission == 1) play_movie("MOVIES/M1_INTRO.MOV");
    /* Mission 6 opens with movie 321 (MDATA2 row 3, m06_s00: Lady); the file keeps its old name. Mission 3's opening is
     * demos 5 and 123 (below); the tower rising (row 2, m02_c00, movie 320) ends Mission 2. */
    if (mission == 6) play_movie("MOVIES/M3_INTRO_B.MOV");
    /* The other openings that are movies (demo ids 318 on: tools/prepare_movies.py). */
    if (mission == 8) play_movie("MOVIES/D323.MOV");
    if (mission == 9) play_movie("MOVIES/D324.MOV");
    if (mission == 14) play_movie("MOVIES/D327.MOV");   /* then demo 39 */
    demo_queue_len = demo_queue_at = 0;
    demo_queue_then = 0;
    demo_clear_played = 0;
    memset(room_demo_played, 0, sizeof room_demo_played);
    memset(transit_demo_played, 0, sizeof transit_demo_played);
    room_demo_last_room = -1;
    if (mission >= 1 && mission <= 20)
        for (k = 0; k < 3 && mission_opening_demos[mission][k] >= 0; ++k) queue_demo(mission_opening_demos[mission][k]);
}

/* Mission Select's Debug Room: the Mission 2 street (STAGE.BIN), empty, with the debug menu's dummies. */
static int from_menu;   /* the Debug Room was chosen from the menu: the debug menu can go back to it */
static void start_debug_room(const MenuChoice *choice, Player *player, FollowCamera *camera) {
    char path[320];
    game_turbo = choice->turbo;
    mission_mode = 0;
    mission_room = ROOM_NONE;
    player_owned = OWN_EVERYTHING;   /* the Debug Room keeps everything */
    player_full_power = 1;
    lift_index = -1;
    shaft_index = -1;
    pad_on = 0;
    from_menu = 1;
    menu_show_loading();
    enemy_set_count(0, player->x, player->z);
    path_in_game_dir(path, sizeof(path), "STAGE.BIN");
    if (stage_load(path)) {
        const StageInfo *si = stage_info();
        player_spawn[0] = si->spawn[0];
        player_spawn[1] = si->spawn[1];
        player_spawn[2] = si->spawn[2];
        player_spawn[3] = si->spawn_yaw;
    }
    player_floor_fn = stage_floor;
    camera_auto_follow = 1;
    camera_room("ROOM_001.BIN", 0);   /* STAGE.BIN is st001 */
    combat_reset(&combat);
    if (cmp_costume >= 0) costume_wear(0, cmp_costume);   /* tests: "costume C" */
    player_reset(player, camera);
    enemy_set_mortal(0);
    enemy_set_attacks(dummy_attacks);
    enemy_set_anim_auto(dummy_anim_auto);
    coat_reset();
    start_camera(player, camera);
    
}

/* ---- Saves (savegame.c): what's kept, from and back into the session. */
static int campaign_progression = 1;

/* Mission Select's rows (FUN_004a1090): each mode's missions (the next after the last cleared there), and which modes
 * are open (unlocks.c). Tests without the campaign have everything open. */
static void sync_mission_unlocks(void) {
    unsigned int masks[MODE_COUNT];
    int k, open = 0;
    for (k = 0; k < MODE_COUNT; ++k) {
        masks[k] = MISSION_PRESENT_MASK;
        if (campaign_progression) masks[k] &= savegame_available_missions(k);
        if (!campaign_progression || unlocks_mode_open(k)) open |= 1 << k;
    }
    if (!campaign_progression || unlocks_has(11)) open |= 1 << 6;   /* Bloody Palace: row 6, unlock bit 11 */
    if (!campaign_progression || unlocks_has(9)) open |= 1 << 9;    /* Gallery: row 9, unlock bit 9 */
    for (k = 0; k < 3; ++k) menu_unlock_more[k] = campaign_progression ? savegame.unlock[k + 1] : 0xffffffffu;
    menu_movie_hook = play_movie;
    {   /* Total Ranking's: each mode's best ranks, the Secret Missions, the unlocks (FUN_004e8650) */
        signed char ranks[MODE_COUNT][20];
        int m;
        for (k = 0; k < MODE_COUNT; ++k) for (m = 0; m < 20; ++m) {
            ranks[k][m] = (signed char)savegame_best_rank(m + 1, k);   /* a clear from before saves kept ranks: none */
        }
        menu_set_ranking(ranks, sm_cleared(), campaign_progression ? savegame.unlock[0] : 0xffffffffu, mission_choice.character == 3);
    }
    menu_set_mission_masks(masks, open);
}

static void savegame_capture(const MenuChoice *c) {
    int i;
    savegame.red_orbs = shop_state.red_orbs;
    memcpy(savegame.owned, shop_state.owned, sizeof savegame.owned);
    memcpy(savegame.bought, shop_state.bought, sizeof savegame.bought);
    savegame.blue_fragments = shop_state.blue_fragments;
    savegame.adjudicators[0] = (unsigned char)setm_combo_beaten_bits();
    savegame.adjudicators[1] = (unsigned char)(setm_combo_beaten_bits() >> 8);
    memcpy(savegame.style_xp, player_style_xp, sizeof savegame.style_xp);
    memcpy(savegame.skills, shop_state.skills, sizeof savegame.skills);
    savegame.devil_trigger = shop_state.devil_trigger;
    {   /* the upgrades bought, not a full-power run's level 3 */
        int full = player_full_power;
        player_full_power = 0;
        for (i = 0; i < BULLET_KIND_COUNT; ++i) savegame.gun_upgrades[i] = (unsigned char)(bullets_level(i) - 1);
        player_full_power = full;
    }
    savegame.has_progress = 1;
    if (c->mission >= 1 && c->mission <= SAVEGAME_STORY_MISSIONS) {
        savegame.last_mission = (unsigned char)c->mission;
        savegame.last_difficulty = (unsigned char)(c->difficulty & 1);
        savegame.last_mode = (unsigned char)c->difficulty;
    }
    savegame.turbo = (unsigned char)(c->turbo != 0);
    if (bp_best_floor() > savegame.bp_best) savegame.bp_best = bp_best_floor();
}
static int save_hook(MenuChoice *c) { savegame_capture(c); return savegame_save_dialog(); }
static int load_hook(MenuChoice *c) {
    int i;
    if (!savegame_load_dialog()) return 0;
    shop_state.red_orbs = savegame.red_orbs;
    memcpy(shop_state.owned, savegame.owned, sizeof shop_state.owned);
    memcpy(shop_state.bought, savegame.bought, sizeof shop_state.bought);
    shop_state.blue_fragments = savegame.blue_fragments;
    memcpy(shop_state.skills, savegame.skills, sizeof shop_state.skills);
    /* Devil Trigger: the save's, or (a save from before it was kept) Mission 7 cleared on any mode, where the story
     * gives it [inferred: what sets the PS2's +0xbb isn't decoded]. */
    shop_state.devil_trigger = savegame.devil_trigger || (savegame_cleared(0) | savegame_cleared(1) | savegame_cleared(2) |
                                                          savegame_cleared(3) | savegame_cleared(4) | savegame_cleared(5)) >> 6 & 1;
    setm_combo_set_beaten(savegame.adjudicators[0] | (unsigned int)savegame.adjudicators[1] << 8);
    for (i = 0; i < STYLE_PROGRESS_COUNT; ++i) {
        unsigned int xp = savegame.has_progress == 1 ? savegame.style_xp[i] : 0;   /* (a save from before progress: level 1) */
        player_style_xp[i] = xp <= STYLE_XP_MAX ? xp : STYLE_XP_MAX;
    }
    for (i = 0; i < BULLET_KIND_COUNT; ++i) {
        int upgrade = savegame.has_progress == 1 ? savegame.gun_upgrades[i] : 0;
        bullets_set_level(i, upgrade <= 2 ? upgrade + 1 : 1);
    }
    c->difficulty = savegame.last_mode < MODE_COUNT ? savegame.last_mode : savegame.last_difficulty & 1;
    if (campaign_progression && !unlocks_mode_open(c->difficulty)) c->difficulty = MODE_NORMAL;
    if (savegame.version >= 3u && !savegame.achieved) unlocks_after_clear(0, savegame.bp_best >= 9999, 0, 0);   /* an older save's unlocks, from its clears */
    c->mission = savegame.last_mission >= 1 && savegame.last_mission <= SAVEGAME_STORY_MISSIONS ? savegame.last_mission : 1;
    if (campaign_progression && !(savegame_available_missions(c->difficulty) & (1u << (c->mission - 1)))) c->mission = 1;
    c->turbo = savegame.turbo;
    c->costume = savegame.costume;
    c->character = savegame.character == 3 ? 3 : 0;
    bp_set_best(savegame.bp_best);
    menu_gold_orb = savegame.gold_orb;
    sync_mission_unlocks();
    return 1;
}
static int new_hook(MenuChoice *c) {
    int i;
    savegame_clear();
    savegame.gold_orb = (unsigned char)(c->gold_orb != 0);   /* New Game's orb mode (0x1d0d740) */
    savegame.character = (unsigned char)(c->character == 3 ? 3 : 0);   /* New Game's character (0x1d0d741) */
    if (focus_cmp && cmp_all_cleared >= 0) {   /* tests: "allcleared R" on Normal and Hard, for the menus */
        int m;
        for (m = 1; m <= SAVEGAME_STORY_MISSIONS; ++m) { savegame_record_clear(m, 1, 0); savegame_record_rank(m, 1, cmp_all_cleared); savegame_record_rank(m, 2, (m * 7) % 6); }
    }
    menu_gold_orb = savegame.gold_orb;
    if (campaign_progression) c->difficulty = savegame.last_difficulty;
    if (!keep_session) {
        memset(&shop_state, 0, sizeof shop_state);
        setm_combo_set_beaten(0);
        player_infinite_health = 0;
        for (i = 0; i < BULLET_KIND_COUNT; ++i) bullets_set_level(i, 1);
        for (i = 0; i < STYLE_PROGRESS_COUNT; ++i) player_set_style_level((Style)i, focus_cmp ? 3 : 1);
    }
    sync_mission_unlocks();
    return 1;
}

/* The session's costume on the player (FUN_00203640's pack, the Super costumes' Devil Trigger, the results' picture). */
/* Vergil mode's CPlNewVergil: his motions (NVERGIL.BIN, prepare_new_vergil.py), read the first time he's played. */
static void vergil_motions_need(void) {
    char nv[320];
    int added;
    if (motion_find("nv0-00") >= 0) return;
    path_in_game_dir(nv, sizeof nv, "NVERGIL.BIN");
    added = motion_load_file(nv);
    boot_log("NVERGIL.BIN: %d motions, %s", added, new_vergil_init() ? "ok" : "FAILED");
}
static void costume_wear(int character, int costume) {
    vergil_mode = character == 3;
    if (vergil_mode) vergil_motions_need();
    result_vergil = vergil_mode;
    if (vergil_mode) new_vergil_reset(&main_vp);
    costume_use_pack(costume_pack(character, costume));   /* Vergil mode: his own pack (8-10, FUN_00203640) */
    player_costume = costume;
    player_character = character;
    menu_result_pack = costume_pack(character, costume);
    menu_result_vergil = character == 3 ? costume : -1;
}

static void start_mission(const MenuChoice *choice, Player *player, FollowCamera *camera) {
    if (choice->mission == MENU_DEMO_DIGEST) {   /* not a mission: Demo Digest's list (digest_next) */
        digest_count = menu_digest_list(digest_ids);
        digest_at = 0;
        mission_choice.mission = savegame.last_mission >= 1 && savegame.last_mission <= SAVEGAME_STORY_MISSIONS ? savegame.last_mission : 1;
        if (!digest_next()) {   /* movies only: they've played; back to the menus */
            menu_run_from_mission_select(&mission_choice, cmp_menu ? menu_script_pad : NULL, cmp_menu ? menu_test_shot : NULL);
            start_mission(&mission_choice, player, camera);
        }
        return;
    }
    if (cmp_costume >= 0) ((MenuChoice *)choice)->costume = cmp_costume;
    if (cmp_character >= 0) ((MenuChoice *)choice)->character = cmp_character;
    savegame.costume = (unsigned char)choice->costume;
    costume_wear(choice->character == 3 ? 3 : 0, choice->costume);
    gameover_reset();
    result_mission_start();   /* the results' counters from zero */
    holy_water_clock = 0.0f; holy_water_fx = 0;
    bp_reset(choice->mission==BLOODY_PALACE_MISSION);
    enemy_set_attack_slot_limit(1);   /* Includes the Debug Room path, which skips enter_room. */
    if (focus_cmp) bp_test_start(cmp_bp_floor,cmp_bp_visits,cmp_bp_boss,cmp_bp_group);
    music_stop();   /* the rooms' music from here (music_room) */
    sfx_enemy_mission();
    unlocks_mode = choice->difficulty >= 0 && choice->difficulty < MODE_COUNT ? choice->difficulty : MODE_NORMAL;
    if (focus_cmp && cmp_gold_orbs >= -1) { savegame.gold_orb = cmp_gold_orbs >= 0; if (cmp_gold_orbs >= 0) shop_state.owned[6] = (unsigned char)cmp_gold_orbs; }
    menu_gold_orb = savegame.gold_orb;   /* the shop's orb row and the Game Over flow (0x1d0d740) */
    if (focus_cmp && cmp_all_cleared >= 0) {   /* tests: "allcleared R" */
        int m;
        for (m = 1; m <= SAVEGAME_STORY_MISSIONS; ++m) { savegame_record_clear(m, unlocks_mode, 0); savegame_record_rank(m, unlocks_mode, cmp_all_cleared); }
    }
    chess_difficulty_start(choice->mission, game_difficulty());
    if (focus_cmp && cmp_ai_value >= 0.0f) chess_difficulty_test_set(cmp_ai_value);
    vanguard_set_difficulty(game_difficulty());
    cerberus_boss_set_difficulty(game_difficulty());
    vergil_boss_set_difficulty(game_difficulty());
    vergil_boss_set_variant(choice->mission==20?2:choice->mission==13?1:0);
    geryon_boss_set_difficulty(game_difficulty());
    doppelganger_boss_set_difficulty(game_difficulty());
    arkham_boss_set_difficulty(game_difficulty());
    leviathan_boss_set_difficulty(game_difficulty());
    leviathan_boss_kill();m8_boss_started=0;
    if(choice->mission==8)mission8_reset();
    if (choice->mission == MENU_DEBUG_ROOM) { start_debug_room(choice, player, camera); return; }
    mission_mode = 1;
    game_turbo = choice->turbo;
    player_floor_fn = mission_floor;
    combat_reset(&combat);
    /* What he'd own by this mission in the real game. A test can add to it: "ownall 1", an "item" that's a weapon
     * or a style, or the weapon it starts with ("melee", "gun"). */
    player_own_mission(choice->mission, !campaign_progression || bp_active());
    player_owned |= savegame.got;   /* what a loaded save had got in play */
    /* Start Mission: the save's progression (skills bought, style levels, gun levels, health, Devil Trigger once
     * got). With L held: full power for this run, the save left as it is. Tests keep full power unless they ask for
     * the save's ("progression 1"), as their scripts were written for the whole moveset. */
    player_full_power = choice->full_power || (focus_cmp && !cmp_progression);
    player_devil_unlocked = shop_state.devil_trigger;
    if (player_full_power) player_owned = OWN_EVERYTHING;
    boot_log("mission %d: %s", choice->mission, player_full_power ? "full power (L + Start Mission, or a test)" : "the save's progression");
    if (cmp_ownall) player_owned = OWN_EVERYTHING;
    {
        int c;
        for (c = 0; c < cmp_item_count; ++c) if (cmp_item[c][1] >= 1) player_own_item(cmp_item[c][0]);
        if (focus_cmp && cmp_melee >= 0 && cmp_melee < 5) player_owned |= 1u << cmp_melee;
        if (focus_cmp && cmp_gun >= 5 && cmp_gun < 10) player_owned |= 1u << cmp_gun;
    }
    player_reset(player, camera);
    dummy_attacks = 1;
    if(focus_cmp) {
        if(cmp_melee>=0)player->melee_weapon=cmp_melee;
        if(cmp_gun>=0)player->gun_weapon=cmp_gun;
    }
    enemy_set_attacks(1);
    enemy_set_anim_auto(dummy_anim_auto);
    enemy_set_mortal(1);
    mission_clear_wait = 0.0f;
    memset(rooms_cleared, 0, sizeof rooms_cleared);
    {
        int c;
        for (c = 0; c < cmp_cleared_count; ++c) {
            char want[16];
            snprintf(want, sizeof(want), "ROOM_%03d.BIN", cmp_cleared[c]);
            room_set_cleared(room_named(want));
        }
    }
    items_reset(choice->mission);
    pickup_caption_time = 0.0f;
    mission10_reset();
    mission13_reset(game_difficulty());
    m20_ending_frames=0;m20_boss_defeated=0;credits_fight_reset();
    seal_open_bits = 0;
    seal_index = -1;
    breakables_reset();
    if (choice->mission == 6) { m6_reset(game_difficulty()); if (cmp_m6_got) m6_test_got((unsigned)cmp_m6_got); }
    if (choice->mission == 7) m7_reset();
    if (choice->mission == 15) m15_reset();
    if (choice->mission == 17) m17_reset();
    memset(elevator_left, 0, sizeof(elevator_left));
    if (choice->mission == 11) m11_reset();
    if (choice->mission == 14) m14_reset();
    geryon_boss_start_on_ground(0);   /* Mission 18 turns it on in 417 only */
    if (choice->mission == 18) m18_reset();
    sm_reset();
    needles_enter(-1, 1);   /* every spike trap may run again */
    msg_reset();            /* and every message block */
    spheres_reset();
    {
        /* A test can begin the mission in another room ("startroom"); play always starts where the game does. */
        int first = missions[choice->mission - 1].first_room, start = missions[choice->mission - 1].first_start, i;
        if (bp_active()) {
            char name[24]; snprintf(name,sizeof name,"ROOM_%03d.BIN",bp_floor()==9999?444:423+bp_floor()/1000);
            first=room_named(name);
        }
        for (i = 0; cmp_start_room >= 0 && i < (int)DP_COUNT_rooms; ++i) {
            char want[16];
            snprintf(want, sizeof(want), "ROOM_%03d.BIN", cmp_start_room);
            if (!strcmp(rooms[i].file, want)) { first = i; start = cmp_start_pos; }
        }
        enter_room_at(first, start, -1, player, camera);
    }
}

static void push_from_bodies(float *x, float *z, float y) {
    enemy_push_out(x, z, y, PLAYER_RADIUS);
    if (mission_mode && mission_choice.mission == 7) m7_push_out(x, z, y, PLAYER_RADIUS);
    if (mission_mode && mission_choice.mission == 13) mission13_push_out(x, z, y, PLAYER_RADIUS);
    if (mission_mode && mission_choice.mission == 8) mission8_push_out(x, z, y, PLAYER_RADIUS);
    blocks_push_out(x, z, y, PLAYER_RADIUS);   /* 611's blocks and 128's God-cubes: their boxes' sides */
}

int main(int argc, char *argv[]) {
    Player player = {.melee_weapon = 0, .gun_weapon = 5};   /* player_reset keeps the weapons */
    FollowCamera camera;
    PlayerInput input;
    void *draw_buffer = (void *)0;
    frame_draw_buffer = draw_buffer;
    unsigned int last_time, previous_buttons = 0, boot_start;
    int previous_l = 0, moves_total = 0, moves_finished = 0, moves_failed = -1, moves_fallbacks = 0;
    int inputs_total = 0, inputs_ok = 0, inputs_failed = -1, focus = 0;
    unsigned int frame_us_total = 0, frame_us_max = 0, last_frame_us = 0, skin_us_max = 0;
    unsigned int rest_error;
    int frames = 0;
    int dummy_ready = 0, dummy_hits_combo = 0, roll_seen = 0;
    float dummy_max_height = 0.0f, roll_travel = 0.0f, roll_x = 0.0f, roll_z = 0.0f;
    int autotest, recording, show_bones, tour = 0, sm_demo = 0, styles_demo = 0, jumps_demo = 0, dummy_demo = 0, tour_done = 0, motions_loaded, combat_ready = 0;
    int dash_seen = 0, hike_seen = 0, block_frames = 0;
    int tr_dashes = 0, sky_seen = 0, trick_seen = 0;
    float sky_x = 0.0f, sky_z = 0.0f, sky_travel = 0.0f, trick_start_dist = 0.0f, trick_end_dist = 0.0f;
    float dash_x = 0.0f, dash_z = 0.0f, dash_travel = 0.0f, hike_height = 0.0f;
    int combo_moves_seen = 0, stinger_seen = 0, style_before_reset = -1, prop_frames = 0, dance_seen = 0;
    float moved_before_reset = 0.0f;
    float attack_start_x = 0.0f, attack_start_z = 0.0f, attack_travel = 0.0f;
    int style_switched = 0, snapped = 0;
    int dir_frames = 0, lock_turned = 0, wheel_ok = 0, wheel_stayed = 0;
    int shots_start = 0, hits_start = 0, ei_shots = 0, ei_hits = 0, shotgun_hits = 0, rocket_hits = 0;
    int rocket_start_shots = 0, rocket_start_hits = 0, rocket_shots = 0, walk_shots = 0;
    float walk_x = 0.0f, walk_z = 0.0f, walk_travel = 0.0f;
    float dir_error = 0.0f, walk_speed = 0.0f, run_speed = 0.0f, prev_x = 0.0f, prev_z = 0.0f;
    float start_x, start_z, max_height = 0.0f, time = 0.0f;

    if (argc > 0 && argv[0]) {
        const char *slash = strrchr(argv[0], '/');
        if (slash && (size_t)(slash - argv[0] + 1) < sizeof(game_dir)) {
            memcpy(game_dir, argv[0], (size_t)(slash - argv[0] + 1));
            game_dir[slash - argv[0] + 1] = '\0';
        }
    }

    path_in_game_dir(options_path, sizeof(options_path), "OPTIONS.BIN");
    game_turbo = options_load(options_path, game_turbo);
    boot_start = sceKernelGetSystemTimeLow();
    setup_callbacks();
    dp_set_folder(game_dir);   /* the game's tables, from the DP_*.BIN packs beside the EBOOT (docs/DATA_FREE_EBOOT.md) */
    {   /* BOOT_LOG.TXT beside the EBOOT: what this boot did (dpack.c), for runs on a PSP */
        unsigned int hf, hl;
        boot_log_start();
        boot_log("argv0 %s", argc > 0 && argv[0] ? argv[0] : "(none)");
        boot_log("game_dir %s", game_dir);
        boot_log("kernel user memory free %u KB, largest %u KB", (unsigned)(sceKernelTotalFreeMemSize() >> 10), (unsigned)(sceKernelMaxFreeMemSize() >> 10));
        if (game_file_exists("BALLAST_KB.TXT")) {   /* tests: hold this much of the heap, as a PSP with plugins has less */
            char p[320]; FILE *f; int kb = 0; static void *volatile ballast;
            path_in_game_dir(p, sizeof p, "BALLAST_KB.TXT");
            if ((f = fopen(p, "r"))) { if (fscanf(f, "%d", &kb) != 1) kb = 0; fclose(f); }
            if (kb > 0) ballast = malloc((size_t)kb << 10);
            boot_log("test ballast %d KB: %s", kb, ballast ? "held" : "FAILED");
        }
        if (game_file_exists("IO_OPEN_CAP.TXT") || game_file_exists("IO_READ_DELAY_US.TXT")) {
            /* tests: the Memory Stick's limits where there are none (PSPLINK's host0, PPSSPP): at most this many files
             * open at once, and a wait before every read (dpack.c) */
            char p[320]; FILE *f; int cap = 0, delay = 0;
            path_in_game_dir(p, sizeof p, "IO_OPEN_CAP.TXT");
            if ((f = fopen(p, "r"))) { if (fscanf(f, "%d", &cap) != 1) cap = 0; fclose(f); }
            path_in_game_dir(p, sizeof p, "IO_READ_DELAY_US.TXT");
            if ((f = fopen(p, "r"))) { if (fscanf(f, "%d", &delay) != 1) delay = 0; fclose(f); }
            io_test_limits(cap, delay);
        }
        boot_heap(&hf, &hl);
        boot_log("heap at start: free %u KB, largest %u KB", hf, hl);
    }
    if (!dp_load_all()) {
        boot_log("packs FAILED at %s", dp_failed());
        pspDebugScreenInit();
        pspDebugScreenPrintf("%s is missing or doesn't match this EBOOT: run the installer on your ISO.\n", dp_failed());
        sceKernelSleepThread();
    }
    dp_release();
    { unsigned int hf, hl; boot_heap(&hf, &hl); boot_log("packs loaded; heap free %u KB, largest %u KB", hf, hl); }
    lazy_init(LAZY_ARENA_KB);   /* the bosses' packs, by room (lazy.c): taken now, before anything can split the heap */
    scePowerSetClockFrequency(333, 333, 166);  /* full speed (homebrew starts at 222 MHz) */
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    if (!init_model() || !coat_init() || !init_guns()) {
        boot_log("Dante's model: OUT OF MEMORY");
        pspDebugScreenInit();
        pspDebugScreenPrintf("Out of memory loading the Dante model.\n");
        sceKernelSleepThread();
    }
    boot_mark("model, coat, guns");
    init_room();
    boot_mark("init_room");
    init_font();
    boot_mark("init_font");
    sceKernelDcacheWritebackAll();
    init_gu();
    boot_mark("init_gu");
    rest_error = rest_pose_error_um();
    music_init(game_dir);
    boot_mark("music_init");
    sfx_init(game_dir);
    boot_mark("sfx_init");
    credits_fight_init(game_dir);
    boot_mark("credits_fight_init");
    bp_init(game_dir);
    boot_mark("bp_init");
    savegame_init(game_dir);
    boot_mark("savegame_init");
    menu_save_hook = save_hook; menu_load_hook = load_hook; menu_new_hook = new_hook;
    motions_loaded = motion_init();
    boot_mark("motion_init");
    anim_reset(&anim);
    combat_reset(&combat);
    combat_ready = motions_loaded > 0 && combat_init();
    boot_mark("combat_init");
    if (motions_loaded > 0) vergil_player_init();   /* Mission 19's partner's motions (vergil_player.c) */
    boot_mark("vergil_player_init");
    /* Vergil mode's motions (NVERGIL.BIN, 1.2 MB): when he's first played (vergil_motions_need). */
    boot_mark("new_vergil");
    dummy_ready = motions_loaded > 0 && enemy_init();
    boot_mark("enemy_init");
    if (combat_ready && game_file_exists("AUTOEXIT.TXT")) {   /* autotest only: it slows the boot */
        moves_finished = combat_selftest(&moves_total, &moves_failed, &moves_fallbacks);
        inputs_ok = combat_selftest_inputs(&inputs_total, &inputs_failed);
    }
    combat_reset(&combat);

    autotest = game_file_exists("AUTOEXIT.TXT");
    focus = game_file_exists("FOCUS.TXT");
    if (focus) {
        char path[320], text[16] = {0};
        FILE *f;
        path_in_game_dir(path, sizeof(path), "FOCUS.TXT");
        f = fopen(path, "r");
        if (f) { fread(text, 1, sizeof(text) - 1, f); fclose(f); }
        focus_coat = strncmp(text, "coat", 4) == 0;
        focus_plink = strncmp(text, "plink", 5) == 0;
        focus_hud = strncmp(text, "hud", 3) == 0;
        focus_weapons = strncmp(text, "weapons", 7) == 0;
        focus_cmp = strncmp(text, "cmp", 3) == 0;
        if (focus_cmp) {
            cmp_load();
            if (bench_trace) enemy_trace_start(); /* mission-scene actor traces too */
            if (cmp_enemy_audit) {
                path_in_game_dir(path, sizeof(path), "ENEMY_AUDIT.CSV");
                enemy_audit_start(path);
            }
            if (!cmp_no_trace) {   /* "notrace 1": the bosses' logs off, to time them as a player would run them */
            path_in_game_dir(path,sizeof(path),"VANGUARD_LOG.TXT");
            vanguard_trace(path);
            path_in_game_dir(path,sizeof(path),"CERBERUS_LOG.TXT");
            cerberus_boss_trace(path);
            path_in_game_dir(path,sizeof(path),"VERGIL_LOG.TXT");
            remove(path);
            vergil_boss_trace(path);
            path_in_game_dir(path,sizeof(path),"GERYON_LOG.TXT");
            remove(path);
            geryon_boss_trace(path);
            path_in_game_dir(path,sizeof(path),"DOPPEL_LOG.TXT");
            remove(path);
            doppelganger_boss_trace(path);
            path_in_game_dir(path,sizeof(path),"ARKHAM_LOG.TXT");
            remove(path);
            arkham_boss_trace(path);
            }
            vanguard_render_test(bench_no_texture,bench_no_lighting);
        }
    }
    campaign_progression = !focus || cmp_campaign;
    recording = game_file_exists("RECORD.TXT");
    show_bones = game_file_exists("BONES.TXT");
    if (recording) {
        char path[320], text[16] = {0};
        FILE *f;
        path_in_game_dir(path, sizeof(path), "RECORD.TXT");
        f = fopen(path, "r");
        if (f) { fread(text, 1, sizeof(text) - 1, f); fclose(f); }
        sm_demo = strncmp(text, "swordmaster", 11) == 0;
        styles_demo = strncmp(text, "styles", 6) == 0;
        jumps_demo = strncmp(text, "jumps", 5) == 0;
        dummy_demo = strncmp(text, "dummy", 5) == 0;
        tour = (strncmp(text, "motions", 7) == 0 || strncmp(text, "rebellion", 9) == 0 ||
                strncmp(text, "study", 5) == 0) && motions_loaded > 0;
        if (tour) {
            const char *prefix = text[0] == 'r' ? "rb-" : text[0] == 's' ? "s3" : 0;
            tour_motion = 0;
            if (prefix) {  /* start at the first motion of that set */
                while (tour_motion < motion_count() && strncmp(motion_get(tour_motion)->name, prefix, strlen(prefix)) != 0) ++tour_motion;
            }
            anim.viewer = 1; anim.viewer_motion = tour_motion; anim.viewer_frame = 0.0f;
        }
    }
    if (recording) autotest = 0;
    {
        char path[320];
        path_in_game_dir(path, sizeof path, "MAP.BIN");
        pause_set_map_path(path);   /* Status > Map's files (read when it's open) */
        path_in_game_dir(path, sizeof path, "FILE.BIN");
        pause_set_file_path(path);  /* Status > File's */
        menu_movie_hook = play_movie;   /* the Gallery's videos, the File pages' films */
        /* Allocate the large menu before stage reserves/capture buffers.
         * Menu runs load their selected room below; street tests need only the street. */
        if ((!focus && !autotest && !recording && !tour) || cmp_menu) {
            path_in_game_dir(path,sizeof path,"MENU.BIN");
            {
                unsigned int hf, hl;
                boot_heap(&hf, &hl);
                boot_log("before the menus: heap free %u KB, largest %u KB", hf, hl);
                if (!menu_load(path)) {
                    /* Never on into an empty room: the menus are the game's way in. */
                    boot_log("MENU.BIN FAILED: needs %u KB in one piece; the heap has %u KB free, largest %u KB",
                             menu_load_need() >> 10, hf, hl);
                    pspDebugScreenInit();
                    if (!menu_load_need())   /* it asked for no memory: the file itself couldn't be opened or read */
                        pspDebugScreenPrintf("Couldn't read MENU.BIN in\n%s\n\nCheck the game's files are all there "
                                             "(reinstall it). BOOT_LOG.TXT in the game's folder has the details.\n", game_dir);
                    else
                    pspDebugScreenPrintf("Not enough memory for the menus (MENU.BIN).\n\nNeeds %u KB in one piece; %u KB free, "
                                         "largest block %u KB.\n\nTry without plugins. BOOT_LOG.TXT in the game's folder has the details.\n",
                                         menu_load_need() >> 10, hf, hl);
                    sceKernelSleepThread();
                }
                boot_heap(&hf, &hl);
                boot_log("menus loaded (%u KB); heap free %u KB, largest %u KB", menu_load_need() >> 10, hf, hl);
            }
            /* The stage's walls and floors bound Dante, not the grid room's +-960 (player.c's default). Boot set these
             * with STAGE.BIN before the mode-first order; without them every mission clamped him to +-960 when he
             * moved, and the wall sweep walked him back across the room (the street's 4-10 ms frames). */
            player_room_limit=1.0e9f;player_floor_fn=stage_floor;camera_auto_follow=1;
        } else {
            path_in_game_dir(path,sizeof path,"STAGE.BIN");
            if (stage_load(path)) {
                const StageInfo *si=stage_info();
                player_spawn[0]=si->spawn[0];player_spawn[1]=si->spawn[1];player_spawn[2]=si->spawn[2];player_spawn[3]=si->spawn_yaw;
                player_room_limit=1.0e9f;player_floor_fn=stage_floor;camera_auto_follow=1;
            }
        }
    }
    if (autotest || recording || focus) capture_buffer = memalign(64, FRAMEBUFFER_BYTES);
    player_reset(&player, &camera);
    /* Training dummy in the middle of the street (or ahead of Dante in the grid room). */
    if (dummy_ready) {
        if (stage_loaded()) enemy_spawn(2750.0f, 2450.0f);
        else enemy_spawn(0.0f, 200.0f);
    }
    if (stage_loaded()) {
        /* Starting camera: behind Dante if that's clear, otherwise the
         * clearest nearby angle (st001 spawns in the office doorway, where
         * "behind" is inside the building). */
        float best_yaw = camera.yaw, best_score = -1.0f, offset;
        for (offset = 0.0f; offset < 6.28f; offset += 0.3927f) {
            int side;
            for (side = -1; side <= 1; side += 2) {
                float yaw = player.yaw + offset * (float)side, t = 1.0f, score;
                float a[3] = {player.x, player.y + CAMERA_TARGET_HEIGHT, player.z};
                float b[3] = {player.x - sinf(yaw) * CAMERA_DISTANCE, player.y + CAMERA_HEIGHT,
                              player.z - cosf(yaw) * CAMERA_DISTANCE};
                if (!stage_raycast(a, b, &t)) t = 1.0f;
                score = t - offset * 0.04f;  /* prefer angles near "behind" */
                if (score > best_score) { best_score = score; best_yaw = yaw; }
            }
        }
        camera.yaw = camera.target_yaw = best_yaw;
        camera.x = player.x - sinf(best_yaw) * CAMERA_DISTANCE;
        camera.y = player.y + CAMERA_HEIGHT;
        camera.z = player.z - cosf(best_yaw) * CAMERA_DISTANCE;
    }
    if (dummy_demo && dummy_ready) {
        /* Start 2 m from the dummy, facing it, camera at a three-quarter angle. */
        float e[3];
        enemy_position(e);
        player.x = e[0] + 150.0f; player.z = e[2] + 140.0f;
        player.yaw = atan2f(e[0] - player.x, e[2] - player.z);
        {
            float gy;
            if (stage_floor(player.x, 2000.0f, player.z, 0.0f, &gy)) player.y = gy;
        }
        camera.yaw = camera.target_yaw = player.yaw - 0.6f;
        camera.x = player.x - sinf(camera.yaw) * CAMERA_DISTANCE;
        camera.y = player.y + CAMERA_HEIGHT;
        camera.z = player.z - cosf(camera.yaw) * CAMERA_DISTANCE;
        camera.tx = player.x; camera.ty = player.y + CAMERA_TARGET_HEIGHT; camera.tz = player.z;
    }
    if (tour) camera.yaw = 2.5f;  /* front three-quarter view of Dante for the tour */
    else if (recording && !stage_loaded()) {
        /* Start in a corner facing the far one: the combos travel ~5 m. */
        player.x = player.z = -750.0f;
        player.yaw = camera.yaw = 0.785f;
        camera.x = player.x - sinf(camera.yaw) * CAMERA_DISTANCE;
        camera.z = player.z - cosf(camera.yaw) * CAMERA_DISTANCE;
        camera.tx = player.x;
        camera.tz = player.z;
    }
    start_x = player.x;
    start_z = player.z;
    write_memory_report(sceKernelGetSystemTimeLow() - boot_start, motions_loaded);
    /* The real flow, unless a test is running; tests can ask for it with "menu 1". */
    {
        char path[320];
        path_in_game_dir(path, sizeof(path), "MENU.BIN");
        menu_text = menu_text_hook;
        menu_debug = debug_modal;
        menu_options = title_options;
        orbs_set_counter(&shop_state.red_orbs);
        enemy_died_fn = enemy_died;
        combat_hit_fn = breakable_hit;
        menu_shop = &shop_state;
        player_skill_bits = shop_state.skills;   /* the skills bought (player.h player_skill) */
        sync_mission_unlocks();
        if (menu_loaded() && ((!focus && !autotest && !recording && !tour) || cmp_menu)) {
            mission_mode = 1;
            mission_stage = 2;   /* what's loaded */
            mission_choice.mission = 1;
            mission_choice.turbo = game_turbo;
            menu_draw_buffer = draw_buffer;
            {
                /* BOOT_MISSION.TXT next to the EBOOT ("3", or "3 1" for Normal, "3 1 1" full power): straight into that
                 * mission. For testing. */
                char boot[320];
                FILE *bf;
                int boot_mission = 0, boot_difficulty = 0, boot_full = 0;
                path_in_game_dir(boot, sizeof(boot), "BOOT_MISSION.TXT");
                bf = fopen(boot, "r");
                if (bf) { if (fscanf(bf, "%d %d %d", &boot_mission, &boot_difficulty, &boot_full) < 1) boot_mission = 0; fclose(bf); }
                if ((boot_mission >= 1 && boot_mission <= MISSION_COUNT && (MISSION_PRESENT_MASK & (1u << (boot_mission-1)))) || boot_mission == MENU_DEBUG_ROOM) {
                    mission_choice.mission = boot_mission;
                    mission_choice.difficulty = boot_difficulty >= 0 && boot_difficulty < MODE_COUNT ? boot_difficulty : 1;
                    mission_choice.full_power = boot_full != 0;
                } else {
                    /* CSceneBoot: Dolby.sfd (FUN_002317d0). Its saving-icon notice is left out by design: the PSP's own save
                     * screens give their notices. Tests only with "bootnotice 1". */
                    if (!focus || cmp_boot_notice) play_movie("MOVIES/DOLBY.MOV");
                    play_movie("MOVIES/OPENING.MOV");
                    music_menu(129);   /* Option.adx: the game's menus (0x81) */
                    menu_run(&mission_choice, cmp_menu ? menu_script_pad : NULL, cmp_menu ? menu_test_shot : NULL);
                    play_intro(mission_choice.mission);
                }
            }
            start_mission(&mission_choice, &player, &camera);
            draw_buffer = menu_draw_buffer;
        }
        if (!mission_mode && !stage_loaded()) {
            path_in_game_dir(path,sizeof path,"STAGE.BIN");
            stage_load(path);
        }
    }
    last_time = sceKernelGetSystemTimeLow();

    /* Scenes that measure things compare with normalised numbers. */
    if (focus_cmp) game_turbo = cmp_turbo != 0;
    else if ((focus || autotest || recording || tour) && !cmp_menu) game_turbo = 0;
    while (running) {
        unsigned int frame_start = sceKernelGetSystemTimeLow();
    prof_last_end = frame_start; prof_gap = 0;
        frame_begin_us = frame_start;
        unsigned int frame_us, skin_start, skin_us, gap = frame_start - last_time;
        float dt;
        char line0[64], line1[64];
        const char *hud[HUD_LINES];
        int bones_now = show_bones || (autotest && frames == 26);

        debug_pressed = 0;
        debug_held = 0;
        /* Keep the PSP awake and the screen on during long unattended runs. */
        if (frames % 300 == 0) scePowerTick(PSP_POWER_TICK_ALL);
        if (tour) {
            dt = 1.0f / 60.0f;
            memset(&input, 0, sizeof(input));
            input.style = -1;
        } else if (recording) {
            dt = 1.0f / 60.0f;
            if (dummy_demo) dummy_record_pad(frames, &input);
            else if (jumps_demo) jumps_record_pad(frames, &input);
            else if (styles_demo) styles_record_pad(frames, &input);
            else if (sm_demo) sm_record_pad(frames, &input);
            else record_pad(frames, &input);
            if (pad_aim) aim_stick(&input, &player, pad_aim);
            pad_aim = 0;
        } else if (focus) {
            dt = focus_cmp ? 1.0f / (float)cmp_fps : 1.0f / 60.0f;
            if (cmp_realdt) {
                dt = (float)(frame_start - last_time) / 1000000.0f;
                if (dt > 1.0f / 15.0f) dt = 1.0f / 15.0f;
            }
            if (!cmp_realdt) { game_clock_fixed = 1; game_clock_us_now += (unsigned int)(dt * 1000000.0f); }   /* game_clock.h */
            cmp_px = player.x; cmp_pz = player.z; cmp_cam_yaw = camera.yaw;
            focus_pad(frames, &input);
        } else if (autotest) {
            dt = 1.0f / 60.0f;
            scripted_pad(frames, &input);
            if (frames >= 2090 && frames < 2096) aim_stick(&input, &player, 1);  /* R + fwd(target) + CIR */
            scripted_combat(frames, &input);
        } else {
            dt = (float)(frame_start - last_time) / 1000000.0f;
            if (dt > 1.0f / 15.0f) dt = 1.0f / 15.0f;
            read_pad(&input, &previous_buttons, &previous_l);
        }
        music_mute(demo_active() || demo_queue_at < demo_queue_len);
        PROF_MARK();
        music_update(mission_mode && enemy_alive_count() > 0);
        PROF_END(7);
        if (demo_active() || demo_queue_at < demo_queue_len) {
            /* A cutscene has the frame: nothing else runs. START skips it. SELECT held and START: the debug menu over
             * it while it plays on (its Cutscene Look row flips the ScrEfc passes), START or O closing it again. */
            static unsigned int demo_prev_buttons;
            SceCtrlData pad;
            unsigned int now;
            int skip;
            sceCtrlPeekBufferPositive(&pad, 1);
            if (frames == cmp_debug_at) pad.Buttons |= DEBUG_COMBO;   /* tests: "debugat N" */
            now = pad.Buttons & ~demo_prev_buttons;
            skip = (now & PSP_CTRL_START) && !(pad.Buttons & PSP_CTRL_SELECT) && !debug_open;
            if (!debug_open && (pad.Buttons & DEBUG_COMBO) == DEBUG_COMBO && (now & DEBUG_COMBO)) {
                debug_from_options = 0;
                open_options_page(PAGE_DEBUG, 0);
                debug_cursor = 0;
            } else if (debug_open) (void)debug_menu_update(now);
            demo_prev_buttons = pad.Buttons;
            last_time = frame_start;
            if (!demo_active()) {
                char dir[256];
                path_in_game_dir(dir, sizeof dir, "");
                if (dir[0] && dir[strlen(dir) - 1] == '/') dir[strlen(dir) - 1] = 0;
                enemy_test_note("demo start", demo_start(demo_queue[demo_queue_at], dir), (float)demo_queue[demo_queue_at]);
                ++demo_queue_at;
            }
            if (skip) demo_stop();
            {
                FollowCamera shown = camera;
                if (demo_active() && demo_update(dt, &shown)) {
                    const char *none[HUD_LINES] = {0};
                    render_scene(&player, &shown, none, 0);
                    goto frame_drawn;
                }
            }
            demo_stop();
            if (demo_queue_at >= demo_queue_len) {
                demo_queue_len = demo_queue_at = 0;
                if (demo_queue_then == 1) { demo_queue_then = 0; demo_clear_due = 1; }   /* on to the clear screen */
                else if (demo_queue_then == 3) {   /* Demo Digest: its next, or back to Mission Select */
                    demo_queue_then = 0;
                    if (!digest_next()) {
                        menu_draw_buffer = draw_buffer;
                        music_menu(129);
                        menu_run_from_mission_select(&mission_choice, cmp_menu ? menu_script_pad : NULL, cmp_menu ? menu_test_shot : NULL);
                        play_intro(mission_choice.mission);
                        start_mission(&mission_choice, &player, &camera);
                        draw_buffer = menu_draw_buffer;
                    }
                }
                else if (demo_queue_then == 2) {
                    /* Back to the room: its stage read back, Dante at the script's start. */
                    char stage_path[320];
                    demo_queue_then = 0;
                    path_in_game_dir(stage_path, sizeof stage_path, rooms[mission_room].file);
                    stage_load(stage_path);
                    if (demo_resume_start >= 0 && demo_resume_start < 8) {
                        const float *s = rooms[mission_room].starts[demo_resume_start];
                        msg_player = &player;
                        msg_place(s[0], s[1], s[2], s[3]);
                    }
                    demo_resume_start = -1;
                }
                else if (mission_mode) start_mission(&mission_choice, &player, &camera);   /* the room, as it was before the demos */
                else {   /* the test street: its stage back */
                    char stage_path[320];
                    path_in_game_dir(stage_path, sizeof stage_path, "STAGE.BIN");
                    stage_load(stage_path);
                }
                last_time = sceKernelGetSystemTimeLow();
            }
            render_scene(&player, &camera, hud, 0);
            goto frame_drawn;
        }
        if (mission_mode && mission_room != ROOM_NONE && !demo_active() && demo_queue_at >= demo_queue_len) {
            /* The room's own demos: on entering it, and once its fight is over. */
            int room = room_number(mission_room), k, transit = 0;
            int entered = room != room_demo_last_room;
            if (entered)
                for (k = 0; k < TRANSIT_DEMOS; ++k) {
                    const TransitDemo *d = &transit_demos[k];
                    if (d->mission != mission_choice.mission || d->from != room_demo_last_room || d->to != room ||
                        transit_demo_played[k]) continue;
                    transit_demo_played[k] = 1;
                    queue_demo(d->demo[0]);
                    if (d->demo[1] >= 0) queue_demo(d->demo[1]);
                    demo_resume_start = -1;   /* where the port put him */
                    transit = 1;
                }
            room_demo_last_room = room;
            if (pending_room_demo >= 0) { queue_demo(pending_room_demo); pending_room_demo = -1; demo_resume_start = -1; transit = 1; }
            if (transit) demo_queue_then = 2;
            else if (queue_room_demo(mission_choice.mission, room, 0, &player) ||
                (msg_room_fought && enemy_alive_count() == 0 && queue_room_demo(mission_choice.mission, room, 1, &player)))
                demo_queue_then = 2;
        }
        if (focus_cmp && cmp_enemy_audit && cmp_audit_room_count) {
            int a;
            for (a = 0; a < cmp_audit_room_count; ++a) if (cmp_audit_rooms[a].frame == frames) {
                mission_choice.mission = cmp_audit_rooms[a].mission;
                cmp_start_room = cmp_audit_rooms[a].room; cmp_start_pos = cmp_audit_rooms[a].start;
                start_mission(&mission_choice,&player,&camera);
            }
        }
        last_time = frame_start;
        {
            int was_open = debug_open || pause_active;
            {
                int k;
                for (k = 0; k < game_key_count; ++k) if (game_keys[k].frame == frames) { debug_pressed |= game_keys[k].button; debug_held |= game_keys[k].button; }
                if (frames == 1) for (k = 0; k < SHOP_ITEMS; ++k) if (cmp_own[k] >= 0) shop_state.owned[k] = (unsigned char)cmp_own[k];
                if (frames == cmp_sw_frame) { sw_charge = cmp_sw_charge; sw_flames = cmp_sw_flames; sw_window = 1e6f; }
                if (frames == cmp_hurt_frame) player.health = fmaxf(1.0f, player.health - cmp_hurt);
            }
            int toggle_viewer = 0;
            if ((debug_held & DEBUG_COMBO) == DEBUG_COMBO && (debug_pressed & DEBUG_COMBO) &&
                (!debug_open || options_page == PAGE_OPTIONS || options_page == PAGE_GAME || options_page == PAGE_CONTROL)) {
                /* START and SELECT together: the debug menu, whatever's open. */
                debug_from_options = debug_open;
                pause_active = 0;
                open_options_page(PAGE_DEBUG, 0);
                debug_cursor = 0;
            } else if (pause_active) {
                PauseAction action;
                pause_set_gauges(player.health >= player.health_max, player.dt_energy >= player.dt_max);
                {   /* the style in the game's numbering, its level and EXP within it (0x594850: 30000, then 99999 a level) */
                    static const int game_style[STYLE_COUNT] = {2, 0, 1, 3, 4, 5};
                    int s = (int)player.style, level = s < STYLE_PROGRESS_COUNT ? player_style_level(player.style) - 1 : 0;
                    unsigned int xp = s < STYLE_PROGRESS_COUNT ? player_style_xp[s] : 0, base = level == 0 ? 0u : level == 1 ? 30000u : 129999u;
                    pause_set_equip(player_owned, player.melee_weapon, player.gun_weapon, game_style[s], level, xp - base, level == 0 ? 30000u : 99999u);
                }
                pause_set_stick(input.stick_x, input.stick_y);   /* Status > Map's view */
                {   /* Status > File's rules: the styles' levels (0-2) in the game's order (0 Swordmaster, 1 Gunslinger, 2 Trickster, 3 Royalguard) */
                    static const int port_style[4] = {1, 2, 0, 3};
                    int levels[4], k;
                    for (k = 0; k < 4; ++k) levels[k] = player_style_level((Style)port_style[k]) - 1;   /* 0-2, as the game's +0xc9 */
                    pause_set_file_state(item_state, ITEM_ID_MAX, player_owned, levels);
                }
                action = pause_update(debug_pressed);
                if (action == PAUSE_RESUME) pause_active = 0;
                else if (action == PAUSE_USE_ITEM) {
                    /* Status > Item (FUN_00427660 in SLUS_213.61): Vital Star S 3000 HP, L all of it, Devil Star 10000 of
                     * Devil Trigger (ten runes: all of it), Holy Water Dante's blast, back in the game. */
                    int item = pause_used_item();
                    static const short item_cost[4] = {200, 400, 200, 400};   /* the session's +0x98 (FUN_00427660) */
                    if (shop_state.owned[item]) --shop_state.owned[item];
                    if (item >= 0 && item < 4) result_item(item_cost[item]);
                    if (item == 0) player.health = fminf(player.health_max, player.health + 3000.0f);
                    else if (item == 1) player.health = player.health_max;
                    else if (item == 2) player.dt_energy = fminf(player.dt_max, player.dt_energy + 10.0f);
                    else if (item == 3) {
                        /* FUN_0021f080(Dante, 0): +0x28b4 = 1 and +0x28cc = 40 frames; on the ground state 0x2b, a stand
                         * that any input cancels (FUN_00240d20), so he plays no move of his own. Back in the game. */
                        holy_water_clock = 40.0f;
                        pause_active = 0;
                    }
                }
                else if (action == PAUSE_OPTIONS) {
                    pause_active = 0;
                    options_from_pause = 1;
                    open_options_page(PAGE_OPTIONS, 0);
                }
                else if (action == PAUSE_SAVE_DATA) {
                    /* Save Data mid-mission: the orbs, items and arms he has now, and this mission as the one to
                     * load into (from its start). The pause menu stays up after the dialog. */
                    savegame_capture(&mission_choice);
                    if (player_owned != OWN_EVERYTHING) savegame.got |= player_owned;   /* not a test's ownall */
                    savegame_save_dialog();
                    if (savegame_draw_buffer) { draw_buffer = savegame_draw_buffer; frame_draw_buffer = draw_buffer; }
                    last_time = sceKernelGetSystemTimeLow();
                }
                else if (action == PAUSE_RESTART) { pause_active = 0; start_mission(&mission_choice, &player, &camera); }
                else if (action == PAUSE_QUIT) {
                    pause_active = 0;
                    menu_draw_buffer = draw_buffer;
                    music_menu(129);
                    menu_run_from_mission_select(&mission_choice, NULL, NULL);
                    play_intro(mission_choice.mission);
                    start_mission(&mission_choice, &player, &camera);
                    draw_buffer = menu_draw_buffer;
                    last_time = sceKernelGetSystemTimeLow();
                }
            } else if (mission_mode && !debug_open && (debug_pressed & PSP_CTRL_START) && msg_event_skippable()) {
                /* START skips an event the script lets him skip (FUN_0020b8d0 -> FUN_0020f880). */
                MsgEnv env;
                msg_fill_env(&env, &player, 0, 0);
                msg_event_skip(&env, 0);
                debug_pressed &= ~PSP_CTRL_START;
            } else if (gameover_active()) {
                /* Dante is dead (gameover.c): the world holds while the prompt and the menu are up. */
                GameOverAction action = gameover_update(debug_pressed, dt);
                if (action == GAMEOVER_TOOK_EASY) unlocks_take_easy();
                if (action == GAMEOVER_REBIRTH) {
                    float chest[3] = {player.x, player.y + 100.0f, player.z};
                    /* Gold Orb mode's rebirth spends a Gold Orb (item 6, save +0x25): +500 on the items row (FUN_00513c10) */
                    if (shop_state.owned[6]) --shop_state.owned[6];
                    result_item(500);
                    combat_revive(&combat, &player);
                    fx_explosion(chest);   /* the game's burst of light rays [stand-in] */
                } else if (action == GAMEOVER_CONTINUE && mission_room != ROOM_NONE) {
                    /* Yellow Orb mode's Continue spends a Yellow Orb (item 7, +0x26): +500 on the items row (FUN_00513c10);
                     * Gold Orb mode's is free */
                    if (!savegame.gold_orb) { if (shop_state.owned[7]) --shop_state.owned[7]; result_item(500); }
                    result_room_continue();   /* the style sums as the room was entered (FUN_0025b420) */
                    enter_room_at(mission_room, room_entry_start, room_entry_previous, &player, &camera);
                    combat_revive(&combat, &player);
                    if (cmp_campaign) ++cmp_continues;
                } else if (action == GAMEOVER_RESTART) start_mission(&mission_choice, &player, &camera);
                else if (action == GAMEOVER_END) {
                    menu_draw_buffer = draw_buffer;
                    /* The Game Over object (FUN_00359120 -> FUN_003591b0) plays GameOver.sfd, START skipping it. */
                    play_movie("MOVIES/GAMEOVER.MOV");
                    music_menu(129);
                    menu_run_from_mission_select(&mission_choice, NULL, NULL);
                    play_intro(mission_choice.mission);
                    start_mission(&mission_choice, &player, &camera);
                    draw_buffer = menu_draw_buffer;
                    last_time = sceKernelGetSystemTimeLow();
                }
                was_open = 1;
            } else if (mission_mode && !debug_open && (debug_pressed & PSP_CTRL_START) && holy_water_clock <= 0.0f) {
                /* FUN_0023cdd0: not while Holy Water's clock runs (FUN_002e0c70). */
                pause_open();
                pause_active = 1;
            } else {
                toggle_viewer = debug_menu_update(debug_pressed);
            }
            if (was_open || debug_open || pause_active) {
                /* Nothing reaches the game, including the press that closes the menu. */
                memset(&input, 0, sizeof(input));
                input.style = -1;
                input.toggle_viewer = toggle_viewer;
                mission_choice.turbo = game_turbo;
                dt = 0.0f;
            } else if (game_turbo) {
                dt *= TURBO_SPEED;
            }
            if (mission_mode && dt > 0.0f) savegame_play_tick(game_turbo ? dt / TURBO_SPEED : dt);   /* real seconds */
            /* The results' clock (the session's +0x8c): play frames, not a cutscene's (PS2: 0 through Mission 2's opening). */
            if (mission_mode && dt > 0.0f && !demo_active()) result_play_time(game_turbo ? dt / TURBO_SPEED : dt);
            player_step_scale = game_turbo ? TURBO_SPEED : 1.0f;
        }
        time += dt;

        if (input.toggle_viewer && motions_loaded > 0) {
            anim.viewer = !anim.viewer;
            anim.viewer_frame = 0.0f;
            coat_reset();
        }
        if (anim.viewer) {
            /* Viewer: d-pad left/right steps through motions; Dante stands still. */
            if (input.style == STYLE_SWORDMASTER || input.style == STYLE_GUNSLINGER) {
                int n = motion_count();
                anim.viewer_motion = (anim.viewer_motion + (input.style == STYLE_GUNSLINGER ? 1 : n - 1)) % n;
                anim.viewer_frame = 0.0f;
            }
            input.stick_x = input.stick_y = 0.0f;
            input.style = -1;
            input.jump = 0;
        }
        if (debug_quit) {
            /* The debug menu's Quit to menu: back to Mission Select. */
            debug_quit = 0;
            menu_draw_buffer = draw_buffer;
            music_menu(129);
            menu_run_from_mission_select(&mission_choice, NULL, NULL);
            play_intro(mission_choice.mission);
            start_mission(&mission_choice, &player, &camera);
            draw_buffer = menu_draw_buffer;
            last_time = sceKernelGetSystemTimeLow();
        }
        if (dummy_ready && !mission_mode) enemy_spawn_height(player.y);
        if (mission_mode && dummy_ready && !pause_active && !debug_open) {
            if (cmp_kill_at && (frames % cmp_kill_at) == cmp_kill_at - 1 && (!cmp_kill_until || frames < cmp_kill_until)) enemy_kill_all();
            { int k; for (k = 0; k < cmp_royal_count; ++k) if (frames == cmp_royal_at[k][0]) enemy_royal_command(cmp_royal_at[k][1]); }
            {
                int k;
                for (k = 0; k < cmp_fxtest_count; ++k) if (frames == cmp_fxtest[k][0]) {
                    float at[3] = {player.x + sinf(player.yaw) * 200.0f, player.y, player.z + cosf(player.yaw) * 200.0f};
                    if (cmp_fxtest[k][2] == 3) nfx_spawn_e(cmp_fxtest[k][1], cmp_fxtest[k][3], at, player.yaw, 0);
                    else if (cmp_fxtest[k][2]) nfx_spawn_p(cmp_fxtest[k][1], cmp_fxtest[k][3], at, player.yaw, cmp_fxtest[k][2] == 2);
                    else nfx_spawn(cmp_fxtest[k][1], cmp_fxtest[k][3], at, player.yaw, 0);
                }
            }
                if (cmp_breakall_at && frames == cmp_breakall_at) {
                    int k;
                    for (k = 0; k < ROOM_BREAKABLE_COUNT; ++k)
                        if (room_breakables[k].room == mission_room && !breakable_broken[k]) { breakable_broken[k] = 1; stage_hide_group(room_breakables[k].number); }
                }
            if (cmp_trim_at && frames == cmp_trim_at) enemy_trim(cmp_trim_keep);
            if (focus_cmp && cmp_enemy_stress > 0 && frames > 0 && frames % cmp_enemy_stress == 0) {
                int k;
                static const HitKind reactions[] = {HIT_HEAVY, HIT_LAUNCH, HIT_AIR, HIT_SLAM};
                for (k = 0; k < ENEMY_MAX; ++k) {
                    enemy_select(k);
                    if (enemy_active()) enemy_hit(reactions[(frames / cmp_enemy_stress - 1) % 4], player.x, player.z);
                }
            }
            {
                int h, k, n;
                for (h = 0; h < cmp_boss_hit_count; ++h) if (cmp_boss_hits[h][0] == frames)
                    for (k = 0; k < ENEMY_MAX; ++k) {
                        enemy_select(k);
                        if (!enemy_active()) continue;
                        for (n = 0; n < cmp_boss_hits[h][1]; ++n) enemy_hit(HIT_HEAVY, player.x, player.z);
                    }
            }
            if (cmp_force_at && frames == cmp_force_at) enemy_ar_force(cmp_force_state);
    if (cmp_mirror_at && frames == cmp_mirror_at) m19_test_mirror(cmp_mirror_k);
    if (cmp_sand_at && frames == cmp_sand_at) m19_test_sand(cmp_sand_to);
    if (cmp_m6_lit_at && frames == cmp_m6_lit_at) m6_test_light();
    if (cmp_beam_at && frames == cmp_beam_at) sm_test_solve();
    if (cmp_bw_volley_at && frames == cmp_bw_volley_at) enemy_test_beowulf_volley();
    if (cmp_fallen_fall_at && frames == cmp_fallen_fall_at) { extern void enemy_test_fallen_fall(void); enemy_test_fallen_fall(); }
    if (cmp_holy_water_at && frames == cmp_holy_water_at) holy_water_clock = 40.0f;
    if (cmp_ger_missiles_at && frames == cmp_ger_missiles_at) geryon_boss_test_missiles();
            if (focus_cmp && cmp_clear_minions && frames%cmp_clear_minions==0) enemy_clear_minions();
            if (focus_cmp && cmp_all_movies > 0 && frames >= cmp_all_movies) {
                cmp_all_movies = 0;
                menu_draw_buffer = draw_buffer;
                play_every_movie();
                draw_buffer = menu_draw_buffer;
                last_time = sceKernelGetSystemTimeLow();
            }
            if (focus_cmp && cmp_heap_leave > 0 && frames >= 2) { static void *volatile held; size_t t, lg; heap_probe(&t, &lg); while (t > (size_t)cmp_heap_leave * 1024u + 65536u && (held = malloc(65536)) != 0) t -= 65536; cmp_heap_leave = 0; }
            {
                int g, k;
                for (g = 0; g < cmp_place_count; ++g) {
                    if (frames != cmp_place_frame[g]) continue;
                    player.x = cmp_place[g][0]; player.y = cmp_place[g][1]; player.z = cmp_place[g][2]; player.yaw = cmp_place[g][3] * 0.0174533f;
                    if (cmp_place[g][4] > 0.5f) debug_pressed |= PSP_CTRL_CIRCLE;
                    start_camera(&player, &camera);
                }
                for (g = 0; g < cmp_orb_count; ++g) if (cmp_orb_at[g] == frames) enemy_test_orb(player.x, player.y, player.z, player.yaw);
                if (cmp_onboss_from >= 0 && frames >= cmp_onboss_from) {
                    float top[3];
                    if (enemy_giga_top_point(cmp_onboss_part, top) && top[1] < player.y + 700.0f) {
                        player.x = top[0]; player.y = top[1]; player.z = top[2];
                        player.on_ground = 1;
                        cmp_onboss_from = -1;
                        if (focus_cmp) vanguard_note("onboss", (float)frames);
                    }
                }
                /* Position-only automation: all damage still passes through gun
                 * traces or normal melee windows and native shield states. */
                if(cmp_vr_auto_from>=0 && frames>=cmp_vr_auto_from && frames%45==0 && !vergil_boss_dying() && mission_mode && (mission_choice.mission==7 || mission_choice.mission==13 || (mission_choice.mission==20 && room_number(mission_room)==411))) {
                    float p[3],cx=(mission_choice.mission==13 || mission_choice.mission==20)?2500:3500,cz=mission_choice.mission==20?3750:cx,dx,dz,d,h;
                    vergil_boss_position(p);dx=cx-p[0];dz=cz-p[2];d=sqrtf(dx*dx+dz*dz);
                    if(d<1){dx=0;dz=1;d=1;}player.x=p[0]+dx/d*350;player.z=p[2]+dz/d*350;player.y=p[1];
                    if(player_floor_fn && player_floor_fn(player.x,p[1]+150,player.z,0,&h))player.y=h;
                    player.yaw=atan2f(p[0]-player.x,p[2]-player.z);player.vy=0;player.on_ground=1;start_camera(&player,&camera);
                }
                if(cmp_lv_auto_from>=0 && frames>=cmp_lv_auto_from && leviathan_boss_active()) {
                    int core=leviathan_boss_open();
                    if(core!=cmp_lv_auto_target || (cmp_swing>0 && frames%120==0)) {
                        player.x=core?4978:5700;player.y=core?-70:75;player.z=core?3100:3400;
                        player.yaw=3.14159265f;player.vy=0;player.on_ground=1;
                        cmp_lv_auto_target=core;combat_reset(&combat);start_camera(&player,&camera);
                    }
                }
                for (g=0;bp_active() && g<cmp_bp_warps;++g) {
                    int portal=cmp_bp_warp[g][1];
                    if (cmp_bp_warp[g][0]==frames && portal>=0 && portal<rooms[mission_room].door_count) {
                        const RoomDoor *d=&rooms[mission_room].doors[portal];
                        player.x=d->box[0];player.y=d->box[1]+10;player.z=d->box[2];
                        doors_armed=1;debug_pressed|=PSP_CTRL_CIRCLE;
                    }
                }
                for (g = 0; g < cmp_goto_count; ++g) {
                    if (cmp_goto[g][0] != frames) continue;
                    script_at = active_room_script->count;
                    script_wait = 0.0f;
                    enemy_kill_all();
                    enemy_set_count(0, player.x, player.z);
                    if (cmp_goto[g][1] < 0) {
                        /* "gotoroom frame -1": to the mission's goal item, and press O. */
                        const MissionInfo *gi = &missions[mission_choice.mission - 1];
                        room_set_cleared(mission_room);
                        /* Only where the mission has a goal item in this room: elsewhere (M6's 127, M14's 008 end on
                         * an area) it used to drop Dante at the origin, out of the level. */
                        if (gi->goal_room == mission_room) {
                            player.x = gi->goal[0]; player.y = gi->goal[1] + 10.0f; player.z = gi->goal[2];
                            debug_pressed |= PSP_CTRL_CIRCLE;
                        }
                    }
                    for (k = 0; k < rooms[mission_room].door_count; ++k) {
                        const RoomDoor *d = &rooms[mission_room].doors[k];
                        if (d->number == cmp_goto[g][1]) {
                            player.x = d->box[0];
                            player.y = d->box[1] + 10.0f;
                            player.z = d->box[2];
                            doors_armed = 1;
                            debug_pressed |= PSP_CTRL_CIRCLE;
                        }
                    }
                }
            }
            if (shop_closed) { shop_closed = 0; last_time = sceKernelGetSystemTimeLow(); }
            {
                PROF_MARK();
                int cleared = demo_clear_due || mission_update(dt, options_gameplay_buttons(debug_pressed), &player, &camera) ||
                              (cmp_force_clear && frames >= cmp_force_clear && (cmp_force_clear = 0, 1));   /* once, the first play frame at or past it */
                PROF_END(0);
                int m = mission_choice.mission;
                demo_clear_due = 0;
                if (cleared && !demo_clear_played && m >= 1 && m <= 20 && mission_clear_demos[m][0] >= 0) {
                    /* Its clear cutscenes first, then this again (demo_clear_due). */
                    int k;
                    demo_clear_played = 1;
                    demo_queue_len = demo_queue_at = 0;
                    if (mission_room != ROOM_NONE) queue_room_demo(m, room_number(mission_room), 1, &player);   /* its defeat first */
                    for (k = 0; k < 3 && mission_clear_demos[m][k] >= 0; ++k) queue_demo(mission_clear_demos[m][k]);
                    demo_queue_then = 1;
                    if (!demo_queue_len) demo_clear_due = 1;   /* nothing to play (a test's "nodemo"): the clear screen next */
                    cleared = 0;
                }
                if (cleared) demo_clear_played = 0;
            if (cleared) {
                if(mission_choice.mission==8) {
                    ++m8_clears_seen;
                    if(focus_cmp) {
                        char path[320];FILE *report;
                        path_in_game_dir(path,sizeof(path),"M8_CLEAR.TXT");report=fopen(path,"w");
                        if(report){fprintf(report,"mission=8 clears=%d ignis=%d eyes=%u\n%s",m8_clears_seen,item_state[46],mission8_eye_bits(),leviathan_boss_log());fclose(report);}
                    }
                }
                if(focus_cmp && mission_choice.mission==10) {
                    char path[320];FILE *report;path_in_game_dir(path,sizeof(path),"M10_CLEAR.TXT");report=fopen(path,"w");
                    if(report){fprintf(report,"mission=10 mask=%d generator=%d room=%d\n",item_state[48],item_state[49],room_number(mission_room));fclose(report);}
                }
                if(focus_cmp && mission_choice.mission==13){
                    char path[320];FILE*r;path_in_game_dir(path,sizeof(path),"M13_CLEAR.TXT");r=fopen(path,"w");
                    if(r){fprintf(r,"mission=13 room=%d key=%d puzzle=%d broken=%u vergil_variant=%d hp=%.0f\n",room_number(mission_room),item_state[51],mission13_open(),mission13_broken(),vergil_boss_variant(),vergil_boss_health());fclose(r);}
                }
                if(focus_cmp && mission_choice.mission==20){
                    char path[320];FILE *r;path_in_game_dir(path,sizeof(path),"M20_CLEAR.TXT");r=fopen(path,"w");
                    if(r){fprintf(r,"mission=20 room=%d boss_defeated=%d ending_frames=%.0f variant=%d hp=%.0f\n",room_number(mission_room),m20_boss_defeated,m20_ending_frames,vergil_boss_variant(),vergil_boss_health());fclose(r);}
                }
                if(focus_cmp)vanguard_note("mission_clear",player.health);
                menu_draw_buffer = draw_buffer;
                if (mission_choice.mission == 2) play_movie("MOVIES/M3_INTRO_A.MOV");   /* movie 320, m02_c00: the tower rises */
                if (mission_choice.mission == 7) play_movie("MOVIES/D322.MOV");    /* the clears that are movies */
                if (mission_choice.mission == 13) play_movie("MOVIES/D325.MOV");
                if (mission_choice.mission == 19) play_movie("MOVIES/D328.MOV");
                music_menu(130);   /* Result.adx: the results (0x82) */
                {
                    /* The results (CSceneResult / CUIDResult, result.c and menu.c menu_result): graded by the game's
                     * table for the mission and difficulty, the best rank kept, the bonus onto the orbs (FUN_00307f80
                     * state 6, before the choices), then Save / Mission Select / Next. */
                    ResultSheet sheet;
                    int choice = 2, flags = 0, graded = m >= 1 && m <= SAVEGAME_STORY_MISSIONS, notices = 0, notice_bits[16];
                    if (graded) {
                        result_grade(m, game_difficulty(), &sheet);   /* the table's column: the difficulty byte */
                        if (m == 20 && savegame_best_rank(20, mission_choice.difficulty) < 0) flags |= MENU_RESULT_ONLY_NEXT;
                        shop_state.red_orbs += sheet.bonus + sheet.boss_bonus;
                        result_orbs(sheet.bonus + sheet.boss_bonus);
                        if(focus_cmp){char path[320];FILE*f;path_in_game_dir(path,sizeof(path),"RESULT.TXT");if((f=fopen(path,"w"))){fprintf(f,"result m=%d d=%d frames %u values %d %d %d %d %d ranks %d %d %d %d %d overall %d stored %d bonus %d boss %d sum %.0f weight %.0f\n",m,mission_choice.difficulty,result_stats.frames,sheet.value[0],sheet.value[1],sheet.value[2],sheet.value[3],sheet.value[4],sheet.rank[0],sheet.rank[1],sheet.rank[2],sheet.rank[3],sheet.rank[4],sheet.overall,sheet.stored,sheet.bonus,sheet.boss_bonus,result_stats.style_sum,result_stats.style_weight);fclose(f);}}
                    }
                    if (graded && campaign_progression) {
                        player_award_mission_clear(m);
                        if (m >= 7) shop_state.devil_trigger = 1;   /* Mission 7's story gives it [inferred, main.c load_hook] */
                        savegame_record_clear(m, mission_choice.difficulty, player_owned);
                        savegame_record_rank(m, mission_choice.difficulty, sheet.stored);
                        /* What the clear unlocks (FUN_0051e770 / 0051ee20), shown after the results (FUN_0051e2e0) */
                        notices = unlocks_after_clear(0, 0, notice_bits, 16);
                        sync_mission_unlocks();
                        mission_choice.mission = savegame.last_mission;
                    }
                    while (graded && !(focus_cmp && cmp_stop_on_clear)) {   /* a test stopping on the clear: its files only */
                        choice = menu_result(&sheet, flags, cmp_menu ? menu_script_pad : NULL, cmp_menu ? menu_clear_shot : NULL);
                        if (choice != 1) break;
                        savegame_capture(&mission_choice);   /* Save: the dialog, then back to the choices (FUN_003087a0) */
                        savegame_save_dialog();
                        flags |= MENU_RESULT_RESUME;
                    }
                    if (notices) {
                        const char *lines[16];
                        int k;
                        for (k = 0; k < notices; ++k) lines[k] = unlocks_notice(notice_bits[k]);
                        if (focus_cmp) { char path[320]; FILE *f; path_in_game_dir(path, sizeof path, "UNLOCKS.TXT"); if ((f = fopen(path, "w"))) { for (k = 0; k < notices; ++k) fprintf(f, "unlock %d %s\n", notice_bits[k], lines[k]); fclose(f); } }
                        if (!(focus_cmp && cmp_stop_on_clear)) menu_notice(lines, notices, cmp_menu ? menu_script_pad : NULL, NULL);
                    }
                    if(focus_cmp && cmp_stop_on_clear)cmp_frames=frames;
                    else {
                        music_menu(129);
                        if (choice == 3 && graded && m < SAVEGAME_STORY_MISSIONS)   /* Next: the next mission's briefing */
                            menu_run_from_briefing(&mission_choice, cmp_menu ? menu_script_pad : NULL, cmp_menu ? menu_test_shot : NULL);
                        else
                            menu_run_from_mission_select(&mission_choice, cmp_menu ? menu_script_pad : NULL, cmp_menu ? menu_test_shot : NULL);
                        play_intro(mission_choice.mission);
                        start_mission(&mission_choice, &player, &camera);
                    }
                }
                draw_buffer = menu_draw_buffer;
                last_time = sceKernelGetSystemTimeLow();
            }
            }
        }
        if (dummy_ready && debug_open && options_page == PAGE_DEBUG && !pause_active) {
            if (!mission_mode) enemy_set_count(dummy_count, player.x, player.z);
            enemy_set_attacks(dummy_attacks);
            enemy_set_anim_auto(dummy_anim_auto);
        }
        /* Lock-on target: the nearest enemy within 25 m when R goes down, then that one for as long as R is held, as
         * DMC3 does: only if it dies or is gone does the nearest take over. (Every frame's nearest before: the lock
         * jumped to whichever came closer mid-fight, the owner in PPSSPP.) Without R, the nearest, for the aim. */
        player.has_target = 0;
        if (dummy_ready) {
            static int held_target = -1;
            if (input.lock_on && held_target >= 0) {
                enemy_select(held_target);
                if (!enemy_active()) held_target = -1;
            }
            if (!input.lock_on || held_target < 0) {
                enemy_select_nearest(player.x, player.z);
                held_target = input.lock_on && enemy_active() ? enemy_selected() : -1;
            }
        }
        if (dummy_ready && enemy_active()) {
            float e[3], dx, dz;
            enemy_position(e);
            dx = e[0] - player.x; dz = e[2] - player.z;
            if (dx * dx + dz * dz < 2500.0f * 2500.0f) {
                player.has_target = 1;
                player.target_x = e[0];
                player.target_y = e[1];
                player.target_z = e[2];
            }
            /* Enemy Step's reach: the real test is against the enemy's collision spheres. */
            player.enemy_close = dx * dx + dz * dz < 170.0f * 170.0f && fabsf(e[1] + 100.0f - player.y) < 250.0f;
        } else {
            player.enemy_close = 0;
        }
        {   /* BOOT_LOG.TXT: each R press, what lock-on has (attacks only turn to a target it has) */
            static int was_locked;
            if (input.lock_on && !was_locked)
                boot_log("lock-on pressed: %s target (%.0f, %.0f), Dante at (%.0f, %.0f) facing %.0f deg; dummy_ready %d, "
                         "%d alive, mission %d", player.has_target ? "a" : "NO", player.target_x, player.target_z, player.x,
                         player.z, player.yaw * 57.2958f, dummy_ready, enemy_alive_count(),
                         mission_mode ? mission_choice.mission : 0);
            was_locked = input.lock_on;
        }
        if (player_full_power) player_set_capacity(&player, PLAYER_BLUE_ORBS_MAX, 7);   /* full power: the most of both */
        else player_set_capacity(&player, shop_state.bought[4] + shop_state.blue_fragments / 4, shop_state.bought[5]);
        {
            static int last_melee_hits, last_gun_hits;
            int melee_hits = combat.hits_dealt, gun_hits = bullets_hits();
            if (melee_hits > last_melee_hits) player_gain_dt(&player, (melee_hits - last_melee_hits) * 0.18f);
            if (gun_hits > last_gun_hits) player_gain_dt(&player, (gun_hits - last_gun_hits) * 0.025f);
            last_melee_hits = melee_hits; last_gun_hits = gun_hits;
        }
        apply_weapon_wheel(&input, &player);
        /* Where he was before anything moved him this frame: combat (Trickster's dash, Stinger) and the
         * stick both move him, and the walls are swept from here. */
        float sweep_x = player.x, sweep_z = player.z;
        if (combat_ready && !anim.viewer) {
            MoveId before = combat.move;
            /* Devil Trigger runs him 1.1x as fast (HD Collection traces). */
            PROF_MARK();
            { int k; for (k = 0; k < cmp_dact_count; ++k) if (cmp_dact[k][0] == frames) combat_force_action(&combat, cmp_dact[k][1]); }
            if (vergil_mode) {   /* Vergil mode: CPlVergil's commands and actions on the player (the teleport's ring about himself) */
                float self_at[4] = {player.x, player.y, player.z, player.yaw};
                { int k; for (k = 0; k < cmp_vpact_count; ++k) if (cmp_vpact[k][0] == frames) new_vergil_force(&main_vp, &player, cmp_vpact[k][1]); }
                if (cmp_nvsword && (frames == cmp_nvsword || frames == cmp_nvsword + 40)) new_vergil_test_sword = 1;
                if (cmp_nvweapon >= 0) main_vp.weapon = cmp_nvweapon;
                if (!credits_fight_frozen()) new_vergil_update(&main_vp, &player, &input, self_at, &pose, player.devil ? dt * 1.1f : dt);
                player.gun_stance = 0;
            } else if (!credits_fight_frozen()) combat_update(&combat, &player, &input, player.devil ? dt * 1.1f : dt);   /* op 7e [3] stops him */
            style_update(dt * 60.0f);   /* the style meter's drain and repeat windows (style.c) */
            hud_update(dt * 60.0f);     /* its display: the rank's motion, flash and fade (hud.c) */
            if (cmp_style_at && frames >= cmp_style_at && frames < cmp_style_at + 2) style_test_set(cmp_style_rank);
            if (mission_mode && mission_room != ROOM_NONE) {   /* the room's combat adjudicator (set_models.c) */
                int won = setm_combo_update(dt * 60.0f);
                if (won > 0 && shop_state.blue_fragments < 255) ++shop_state.blue_fragments;   /* its Blue Orb Fragment, taken at once [stand-in: no pickup] */
            }
            PROF_END(1);
            {   /* His moves' sound events (gen_sfx.py: the motion definitions' 0x30 / 0x34) as their frames pass. */
                static int sfx_m = -1; static float sfx_f, sfx_t;
                int m = combat.action ? combat.motion : -1;
                if (m >= 0) sfx_motion(m, m != sfx_m || combat.phase_time < sfx_t ? combat.frame - 0.5f : sfx_f, combat.frame);
                sfx_m = m; sfx_f = combat.frame; sfx_t = combat.phase_time;
            }
            {   /* And his jumps' and landings' (the base motions the air pose plays, skeleton.c). */
                static int sfx_j = -1; static float sfx_jf;
                int j = player.jump_motion;
                if (j >= 0) sfx_motion(j, j != sfx_j || player.jump_frame < sfx_jf ? player.jump_frame - 0.5f : sfx_jf, player.jump_frame);
                sfx_j = j; sfx_jf = player.jump_frame;
            }
            {
                /* A new move of Dante's: bosses that guard see it start (Agni & Rudra, FUN_003aeec0). */
                static int last_action;
                if (combat.action != last_action) enemy_dante_attack(combat.action, combat.shots_pending > 0);
                enemy_dante_yaw(player.yaw);
                last_action = combat.action;
            }
            if ((autotest || recording) && (combat.move != before || input.melee || input.style_action)) {
                /* COMBAT_TRACE.TXT: every move change, to check gate timings. */
                static FILE *trace;
                if (!trace) {
                    char path[320];
                    path_in_game_dir(path, sizeof(path), "COMBAT_TRACE.TXT");
                    trace = fopen(path, "w");
                }
                if (trace) {
                    fprintf(trace, "%d %s action=%d frame=%d hits=%d lock=%d dir=%d yaw=%d cam=%d\n", frames,
                            combat.move == MOVE_NONE ? "-" : combat_move_name(combat.move), combat.action,
                            (int)combat.frame, combat.hits_dealt, player.locked_on, combat.last_dir,
                            (int)(player.yaw * 57.3f), (int)(player.camera_yaw * 57.3f));
                    fflush(trace);
                }
            }
            if (combat.move != before && combat.move != MOVE_NONE) {
                if (combat.move <= MOVE_COMBO1_3) ++combo_moves_seen;
                if (combat.move == MOVE_STINGER_DASH) {
                    stinger_seen = 1;
                    attack_start_x = player.x;
                    attack_start_z = player.z;
                }
            }
            if (combat.move >= MOVE_STINGER_DASH && combat.move <= MOVE_STINGER_THRUST) {
                float ax = player.x - attack_start_x, az = player.z - attack_start_z;
                attack_travel = sqrtf(ax * ax + az * az);
            }
        }
        prev_x = player.x;
        prev_z = player.z;
        {
            float was_x = sweep_x, was_z = sweep_z;
            /* The rooms' flight zones (CAM header [6]): Air Raid, Nevan's Devil Trigger flight (player +0x28ae and
             * +0x28a9, docs/MOVESET_RE.md). */
            camera_battle = player.air_kind == AIR_RAID;
            {   /* The boss's own camera (camera.c): Cerberus's in 006 (id 3); others not ported yet (-1). */
                float bh, bm, at[1][3];
                const char *f = mission_room >= 0 ? rooms[mission_room].file : "";
                camera_boss = mission_mode && enemy_boss_health(&bh, &bm) && bh > 0.0f
                    ? (!strcmp(f, "ROOM_006.BIN") ? 3 : !strcmp(f, "ROOM_144.BIN") ? 9 : -1) : 0;
                if (camera_boss > 0 && enemy_alive_positions(at, 1) > 0) {
                    camera_boss_at[0] = at[0][0]; camera_boss_at[1] = at[0][1]; camera_boss_at[2] = at[0][2];
                }
            }
            /* Reading a message, or an event on (FUN_0021fd50(player, 1)): no input reaches him. */
            if (mission_mode && (msg_busy() || msg_event_on())) { memset(&input, 0, sizeof(input)); input.style = -1; }
            PROF_MARK();
            if (!credits_fight_frozen()) player_update(&player, &camera, &input, player.devil ? dt * 1.1f : dt);
            PROF_END(2);
            /* Walls along the whole way he moved this frame, not just where he ended: a dash or a long frame
             * covers more than his radius, and pushing out from the end alone lets him through a wall (Mission
             * 3's bar, its east wall at x 3000, during Trickster's dash). Steps of at most 15 cm, from where
             * he was before combat moved him. */
            player.wall_contact = 0;
            if (stage_loaded()) {
                unsigned int wt0_ = sceKernelGetSystemTimeLow();
                float mx = player.x - was_x, mz = player.z - was_z, cx = was_x, cz = was_z;
                int steps = (int)(sqrtf(mx * mx + mz * mz) / 15.0f) + 1, s;
                for (s = 1; s <= steps; ++s) {
                    cx += mx / (float)steps; cz += mz / (float)steps;
                    if (!on_bridge(cx, cz, player.y) && stage_collide(&cx, &cz, player.y, PLAYER_RADIUS)) player.wall_contact = 1;
                }
                player.x = cx; player.z = cz;
                PROF_ADD(19, wt0_);   /* tests: the wall sweep */
            }
        }
        if(mission_mode && mission_choice.mission==8) {
            float damage=nausika_update(dt*60,player.x,player.y,player.z);
            if(damage>0)combat_player_hit_damage(&combat,&player,player.x,player.z-100,1,damage);
        }
        if (dummy_ready) {
            float from_x, from_z;
            int heavy;
            {
                unsigned int ai_start = sceKernelGetSystemTimeLow();
                vergil_boss_dante(combat.action, player.yaw);
                /* The game's event mode (op 49, FUN_0023e450) doesn't stop the enemies: their task category runs on.
                 * What it stops is below (no blow lands while an event is on). */
                enemy_set_dante_view(player.yaw, atan2f(camera.tx - camera.x, camera.tz - camera.z),
                                     combat_move_is_gun(combat.move));
            PROF_MARK();
            if (!credits_fight_frozen()) {
                chess_difficulty_step(dt * 60.0f, bp_active() ? bp_floor() : 0);
                if (holy_water_clock > 0.0f && (holy_water_clock -= dt * 60.0f) <= 0.0f) {
                    /* FUN_002e0930: the blow on every enemy (FUN_002e09b0), and V0x36e (player effect 0x52, FUN_00331f90 ->
                     * FUN_00332240) on his bone 0 (+0x1384[0x5f47d8[+0x28a0]]) [taken 100 up from his feet]; the game holds
                     * it until a flag bit (0x1e58e30, bit 0x52) ends it, which isn't traced: here it plays its own length once. */
                    float root[3] = {player.x, player.y + 100.0f, player.z};
                    holy_water_clock = 0.0f;
                    {   /* record 0x5a6a70 + difficulty x 0x40, +4: Easy, Normal, Hard, Very Hard, Dante Must Die */
                        static const float damage[5] = {10000.0f, 10000.0f, 7500.0f, 5000.0f, 2500.0f};
                        float bar_max;
                        if (!enemy_boss_health(&holy_water_bar[0], &bar_max)) holy_water_bar[0] = -1.0f;
                        holy_water_kills = enemy_holy_water(damage[game_difficulty()]);
                        if (!enemy_boss_health(&holy_water_bar[1], &bar_max)) holy_water_bar[1] = -1.0f;
                    }
                    holy_water_fx = nfx_spawn(NFX_STATIC, 0x36e, root, player.yaw, 0);
                    if (!holy_water_fx) fx_explosion(root);
                }
                if (holy_water_fx && nfx_alive(holy_water_fx)) { float root[3] = {player.x, player.y + 100.0f, player.z}; nfx_move(holy_water_fx, root, player.yaw); }
                enemy_update(player.quicksilver ? dt * 0.1f : dt, player.x, player.y, player.z);
            }
            PROF_END(3);
            {
                float drained = enemy_take_dt_drain() / 1000.0f;   /* runes [1000 a rune inferred] */
                if (drained > 0.0f && !player.devil && !player_dt_free(0)) { player.dt_energy -= drained; if (player.dt_energy < 0.0f) player.dt_energy = 0.0f; }
            }
            {
                /* A hold on Dante (Nevan's kiss): taken, his health drained, his struggle, let go or thrown. */
                int need, end;
                float hx, hz, drained = enemy_take_hold_drain();
                if (enemy_hold_take(&need)) combat_hold_named(&combat, &player, need, enemy_hold_motion());
                if (focus_cmp && frames == cmp_hold_at) {
                    static const char *const names[3] = {"nvh-20", "seh-12", "arh-00"};
                    combat_hold_named(&combat, &player, cmp_hold_need, names[cmp_hold_kind % 3]);
                }
                if (focus_cmp && frames == cmp_letgo_at) combat_release_how(&combat, &player, cmp_letgo_how);
                if (enemy_hold_reset_take()) combat_hold_reset(&combat);   /* FUN_00254a10 as the Soul Eater's hold starts */
                {
                    float holder_yaw;
                    if (combat_held(&combat) && enemy_hold_yaw(&holder_yaw)) combat_hold_face(&combat, &player, holder_yaw);
                }
                if (combat_held(&combat) && drained > 0.0f)
                    player_take_damage(&player, drained, combat_dante_can_die ? 0.0f : 1.0f);
                if(combat_held(&combat)) {
                    float held[3],yaw;
                    if(arkham_boss_held_position(held,&yaw)) {
                        player.x=held[0];player.y=held[1];player.z=held[2];player.yaw=yaw;
                        player.on_ground=0;player.vy=0;
                    }
                }
                if (combat_hold_broken(&combat, &player)) enemy_hold_broken();
                end = enemy_hold_end(&hx, &hz);
                if (end && combat_held(&combat)) combat_release_how(&combat, &player, end);   /* let go, or thrown (FUN_0022b9b0) */
                (void)hx; (void)hz;
            }
                if(leviathan_boss_drain_trigger(dt*60,player.devil))player.devil=0;
                orbs_set_sink(leviathan_boss_orb_sink,leviathan_boss_collect_orbs);
                enemy_clamp_player(&player.z);
                enemy_giga_ride(&player.x, &player.y, &player.z, player.on_ground);
                PROF_MARK();
                orbs_update(dt, player.x, player.y, player.z);
                PROF_END(6);
                bench_ai_us = sceKernelGetSystemTimeLow() - ai_start;
            }
            if (mission_mode && needles_hazard(&from_x, &from_z)) {
                float chest[3] = {player.x, player.y + 110.0f, player.z};
                if (combat_player_hit_damage(&combat, &player, from_x, from_z, 0, 1000.0f)) fx_hit_spark(chest);   /* 125's spikes: record 0 of 0x5bbb80 (1000, light) */
            }
            /* Death only in real play (and scenes that ask for it): test scenes rely on him lasting. After he has
             * lain dead 150 frames the mission starts again (an approximation of the Game Over / Continue screen). */
            combat_dante_can_die = mission_mode && ((!focus && !autotest) || cmp_death);
            /* A second after he lies dead, the Game Over (gameover.c), with the Yellow Orbs he holds. */
            if (combat_dead_frames(&combat) > 60.0f && !gameover_active()) gameover_start(shop_state.owned[savegame.gold_orb ? 6 : 7], !bp_active() && unlocks_game_over(), savegame.gold_orb);
            {
            int landed = enemy_attack_landed(&from_x, &from_z, &heavy), blow_kind = 0;
            /* While a script's event is on the game sets ctx+8, and its hit manager resolves nothing (FUN_002fa1f0 /
             * FUN_002fa380 / FUN_002f9c50 return no record): no blow lands on Dante. Its attack shells (task category
             * 4) stop too; the port's projectiles aren't held [not ported]. */
            if (mission_mode && msg_event_on()) landed = 0;
            float blow_damage = 0.0f;
            if (landed) { blow_kind = enemy_attack_kind(heavy); blow_damage = enemy_attack_damage(); }
            { int h; for (h = 0; h < cmp_hitme_count; ++h) if (cmp_hitme[h][0] == frames) { cmp_hit_frame = frames; cmp_hit_kind = cmp_hitme[h][1]; cmp_hit_damage = cmp_hitme[h][2]; } }
            if (focus_cmp && frames == cmp_hit_frame) {   /* "hitme": a blow from 1 m ahead, through the same path */
                landed = 1; blow_kind = cmp_hit_kind; blow_damage = (float)cmp_hit_damage;
                from_x = player.x + sinf(player.yaw) * 100.0f; from_z = player.z + cosf(player.yaw) * 100.0f;
            }
            if (landed) {
                float chest[3] = {player.x, player.y + 110.0f, player.z};
                if (combat_player_hit_kind(&combat, &player, from_x, from_z, blow_kind, blow_damage)) {
                    fx_hit_spark(chest);
                    if (combat.guard_type == 2) {
                        /* A guard break (FUN_004416f0): V0x269 on his left forearm (+0x13a0), within 25 cm at random. */
                        float at[3], l[3];
                        int k;
                        for (k = 0; k < 3; ++k) l[k] = pose.world_pos[BONE_L_FOREARM][k] + ((float)(rand() % 51) - 25.0f);
                        model_to_world(&player, l, at);
                        nfx_spawn(NFX_STATIC, 0x269, at, player.yaw, 0);
                    }
                    if (focus_cmp && strlen(arm_fx_log) < sizeof(arm_fx_log) - 12)
                        sprintf(arm_fx_log + strlen(arm_fx_log), "guard%d@%d/%d ", combat.guard_type, frames, (int)combat.guard_frames);
                    if(focus_cmp)vanguard_note("player_hurt",player.health);
                } else {
                    /* A Royalguard block (FUN_00224db0): V6 (guard types 0-2), V0x265 (3), V0x264 (4) near the attacker's
                     * bone, facing Dante: taken 50 cm toward the blow; V0x267 (5) on his hips. */
                    float dx = from_x - player.x, dz = from_z - player.z, dl = sqrtf(dx * dx + dz * dz);
                    float at[3] = {chest[0] + (dl > 1.0f ? dx / dl * 50.0f : 0.0f), chest[1], chest[2] + (dl > 1.0f ? dz / dl * 50.0f : 0.0f)};
                    int gt = combat.guard_type, v = gt == 3 ? 0x265 : gt == 4 ? 0x264 : gt == 5 ? 0x267 : 6;
                    if (gt < 0 || gt >= 10) v = -1;   /* a just block's 10 frames, or Release's counter: nothing shows */
                    if (gt == 5) arm_point(0, &player, BONE_HIPS, at);
                    if (focus_cmp && strlen(arm_fx_log) < sizeof(arm_fx_log) - 12)
                        sprintf(arm_fx_log + strlen(arm_fx_log), "guard%d@%d/%d ", gt, frames, (int)combat.guard_frames);
                    if (v >= 0 && !nfx_spawn(NFX_STATIC, v, at, atan2f(-dx, -dz), 0)) fx_guard_flash(chest);
                    if(focus_cmp)vanguard_note("player_guard",player.health);
                }
                /* The attacker hears how it was guarded (enemy_guarded): just block / Release's clean counter 2 (3 in
                 * the air), a block 0 / 1. */
                {
                    int gt = combat.guard_type, code = -1;
                    if (gt == 3 || gt == 10) code = player.on_ground ? 2 : 3;
                    else if (gt == 0 || gt == 1 || gt == 4 || gt == 11 || gt == 12) code = player.on_ground ? 0 : 1;
                    enemy_guarded(code);
                }
            }
            }
            {
                /* Bodies shove him after his own wall pass, so the shove has to meet the walls too: an enemy
                 * walking him into a corner, or Cerberus's paws, must not carry him into the scenery. */
                float was_x = player.x, was_z = player.z;
                enemy_push_out(&player.x, &player.z, player.y, PLAYER_RADIUS);
                if (mission_mode && mission_choice.mission == 7) m7_push_out(&player.x, &player.z, player.y, PLAYER_RADIUS);
                if(mission_mode && mission_choice.mission==13)mission13_push_out(&player.x,&player.z,player.y,PLAYER_RADIUS);
                if(mission_mode && mission_choice.mission==8)mission8_push_out(&player.x,&player.z,player.y,PLAYER_RADIUS);
                if (stage_loaded() && (player.x != was_x || player.z != was_z)) {
                    float mx = player.x - was_x, mz = player.z - was_z, cx = was_x, cz = was_z;
                    int steps = (int)(sqrtf(mx * mx + mz * mz) / 15.0f) + 1, s;
                    for (s = 1; s <= steps; ++s) {
                        cx += mx / (float)steps; cz += mz / (float)steps;
                        if (!on_bridge(cx, cz, player.y) && stage_collide(&cx, &cz, player.y, PLAYER_RADIUS)) player.wall_contact = 1;
                    }
                    player.x = cx; player.z = cz;
                }
            }
        }
        player_settle(&player, stage_loaded() && !on_bridge(player.x, player.z, player.y));
        if (dummy_ready) settle_bodies_and_walls(&player);
        if (dummy_ready) enemy_finish_collisions(player.x, player.y, player.z);
        if (focus_cmp && cmp_enemy_audit) {
            enemy_audit_frame(mission_choice.mission,
                mission_mode && mission_room != ROOM_NONE ? room_number(mission_room) : -1,
                frames, player.x, player.y, player.z);
            if(mission_mode && mission_room != ROOM_NONE)
                enemy_audit_script(script_at,active_room_script->count);
        }
        if (input.style >= 0) style_switched = 1;
        if (autotest && frames >= MOVE_TEST_START && frames < 2440 && !player.wall_contact && player.on_ground) {
            /* Dante's actual travel against the stick's on-screen direction. */
            float mx = player.x - prev_x, mz = player.z - prev_z;
            if (mx * mx + mz * mz > 0.25f) {
                float sf = sinf(camera.yaw), cf = cosf(camera.yaw);
                float wx = sf * input.stick_y - cf * input.stick_x, wz = cf * input.stick_y + sf * input.stick_x;
                float e = fabsf(atan2f(mx * wz - mz * wx, mx * wx + mz * wz));
                if (e > dir_error) dir_error = e;
                ++dir_frames;
            }
        }
        if (autotest && frames == 2495) walk_speed = player.speed;
        if (autotest && frames == 2535) run_speed = player.speed;
        if (autotest && frames == 2605) {
            /* Lock-on with the stick right: Dante faces the way he travels
             * (screen right is yaw - 90 degrees in this convention). */
            float e = player.yaw - (camera.yaw - 1.5708f);
            lock_turned = fabsf(atan2f(sinf(e), cosf(e))) < 0.2f;
        }
        if (player.y > max_height) max_height = player.y;

        skin_start = sceKernelGetSystemTimeLow();
        if (motions_loaded > 0) {
            anim_battle_weapon = dummy_ready && enemy_alive_count() > 0 ? player.melee_weapon : -1;
            anim_vergil = vergil_mode ? 2 : 0;   /* Vergil mode: his own motions for the base moves (nv0-NN) */
            anim_update(&anim, &player, dt);
            anim_vergil = 0;
            {   /* Footsteps of his walk and run (their motions' 0x33 events, gen_sfx.py) on the floor's material. */
                static int loco_m = -1;
                static float loco_f;
                int m = -1;
                float f = 0.0f;
                sfx_floor(player.on_ground ? stage_floor_material(player.x, player.y, player.z, 30.0f) : 0);
                if (player.on_ground && !combat.action && anim.move_blend > 0.5f) {
                    m = anim.run_blend > 0.5f ? MOTION_RUN : MOTION_WALK;
                    f = m == MOTION_RUN ? anim.run_frame : anim.walk_frame;
                }
                if (m >= 0) {
                    if (m != loco_m) sfx_motion(m, f - 0.5f, f);
                    else if (f >= loco_f) sfx_motion(m, loco_f, f);
                    else { sfx_motion(m, loco_f, 1.0e6f); sfx_motion(m, -1.0f, f); }   /* it looped */
                }
                loco_m = m; loco_f = f;
            }
            {   /* the idle's root step (FUN_002e2d70), in his facing */
                float s = sinf(player.yaw), c = cosf(player.yaw);
                player.x += c * anim.idle_root_step[0] + s * anim.idle_root_step[1];
                player.z += -s * anim.idle_root_step[0] + c * anim.idle_root_step[1];
            }
            if (vergil_mode) new_vergil_pose(&main_vp, &anim, &player, &pose, time);
            else anim_pose(&anim, &player, &combat, &pose, time);
            combat_set_bones((const float (*)[3])pose.world_pos, (const float (*)[3][3])pose.world_rot, 32);   /* his attack caps */
        } else {
            pose_procedural(&pose, &player, time);
        }
        pose_evaluate(&pose);
        if (mission_mode && mission_choice.mission == 19 && room_number(mission_room) == 421 && motions_loaded > 0) {
            /* The partner joins as Arkham's second round begins (his health at 9000, demo 53 not played). */
            if (!partner_on && arkham_boss_health() > 0.0f && arkham_boss_health() <= 9000.0f && !arkham_boss_dying()) {
                partner = player;
                partner.x += cosf(player.yaw) * 200.0f; partner.z -= sinf(player.yaw) * 200.0f;
                partner.attacking = partner.gun_stance = partner.free_fall = 0;
                vergil_player_reset(&partner_vp);
                partner_anim = anim;
                memset(&partner_input, 0, sizeof partner_input);
                partner_on = 1;
                vergil_boss_partner_reset();
                enemy_test_note("partner joins", 0, arkham_boss_health());
                if (!demo_active() && demo_queue_at >= demo_queue_len) {   /* demo 53 (Vergil joins), then 421 start 0 */
                    demo_queue_len = demo_queue_at = 0;
                    queue_demo(53);
                    demo_resume_start = 0;
                    demo_queue_then = 2;
                }
            }
            if (partner_on) {
                FollowCamera beside = camera;   /* his stick read as Dante's was; Dante's camera untouched */
                float dante_at[4] = {player.x, player.y, player.z, player.yaw};
                partner_input.reset = partner_input.toggle_viewer = 0;
                { int k; for (k = 0; k < cmp_vpact_count; ++k) if (cmp_vpact[k][0] == frames) vergil_player_force(&partner_vp, &partner, cmp_vpact[k][1]); }
                /* His moveset (CPlVergil's commands and actions), then the base player code (walking, jumping) and his
                 * own motions on it (skeleton.c anim_vergil). Devil Trigger runs his clock 1.1 times (main.c's Dante). */
                vergil_player_update(&partner_vp, &partner, &partner_input, dante_at, &partner_pose, partner.devil ? dt * 1.1f : dt);
                partner.gun_stance = 0;
                player_update(&partner, &beside, &partner_input, dt);
                anim_vergil = 1;
                anim_update(&partner_anim, &partner, dt);
                anim_vergil = 0;
                vergil_player_pose(&partner_vp, &partner_anim, &partner, &partner_pose, time);
                pose_evaluate(&partner_pose);
                partner_input = input;
            }
        } else partner_on = 0;
        if (focus && focus_plink) plink_measure(&pose, frames);
        PROF_MARK();
        fx_update(dt);
        PROF_END(5);
        PROF_MARK();
        nfx_update(player.quicksilver ? dt * 6.0f : dt * 60.0f);
        PROF_END(4);
        style_earning_xp = player.style;
        fire_pending_shots(&combat, &player, dt);
        if (player.devil && player.melee_weapon < DMC3_DEVIL_COUNT && devil_ready(player.melee_weapon)) {
            const DevilModel *dm = &dmc3_devils[player.melee_weapon];
            skin_mesh(&pose, dm->positions, dm->normals, dm->rest, dm->bones, dm->weights, dm->vertex_count, devil_ready(player.melee_weapon)->vertices);
        } else {
            skin_model(&pose);
        }
        if ((cmp_costume >= 0 && player_costume != cmp_costume) || (cmp_character == 3 && !vergil_mode)) {   /* tests: "costume C", "character 3" */
            costume_wear(cmp_character == 3 ? 3 : 0, cmp_costume >= 0 ? cmp_costume : 0);
            coat_reset();
        }
        coat_update(&pose, &player, dt);
        {
            float chest[3] = {player.x, player.y + 110.0f, player.z};
            /* The port's own glow only if the game's (update_devil_fx) couldn't start. */
            update_devil_fx(&player);
            if (input.devil && player.devil && !devil_fx_aura[0] && !devil_fx_aura[1]) fx_devil_burst(chest);
            if (player.devil && !devil_fx_aura[0] && !devil_fx_aura[1]) fx_devil_aura(chest);
        }
        update_move_fx(&combat, &player, dt);
        doppel_trail[doppel_head][0] = player.x; doppel_trail[doppel_head][1] = player.y;
        doppel_trail[doppel_head][2] = player.z; doppel_trail[doppel_head][3] = player.yaw;
        doppel_head = (doppel_head + 1) % DOPPEL_FRAMES;
        skin_us = sceKernelGetSystemTimeLow() - skin_start;
        if (skin_us > skin_us_max) skin_us_max = skin_us;

        snprintf(line0, sizeof(line0), "%-11s  frame %2u.%u ms  pos %5d %5d",
                 player_style_name(player.style), last_frame_us / 1000, (last_frame_us % 1000) / 100,
                 (int)player.x, (int)player.z);
        if (anim.viewer) {
            const Motion *m = motion_get(anim.viewer_motion);
            snprintf(line0, sizeof(line0), "MOTION VIEWER  #%-2d  %s   frame %3d / %d",
                     anim.viewer_motion, m->name, (int)anim.viewer_frame, (int)m->end_frame);
        }
        snprintf(line1, sizeof(line1), "%s%s%s%s%s",
                 combat.move != MOVE_NONE ? combat_move_name(combat.move) : "",
                 combat.move != MOVE_NONE && player.action_timer > 0.0f ? "  " : "",
                 player.locked_on ? (player.has_target ? " [LOCK-ON: DUMMY] " : " [LOCK-ON: no target] ") : "",
                 "",
                 player.action_timer > 0.0f ? player_action_name(player.last_action) : "");
        hud[0] = anim.viewer ? line0 : NULL;
        hud[1] = NULL;
        hud[2] = anim.viewer ? "dpad left/right: previous/next motion" : NULL;
        hud[3] = anim.viewer ? "START: back to play" : NULL;
        if (player.weapon_wheel) hud[2] = hud[3] = NULL;  /* the wheel uses that space */
        if (focus && focus_weapons) {
            /* A tripod three-quarters behind him, close: back mounts and hands both show. */
            int t = frames % WEAPONS_STEP;
            float yaw = player.yaw + (t >= 25 && t < 60 ? 1.8f : t >= 75 ? 2.4f : 0.7f);
            camera.x = player.x - sinf(yaw) * 170.0f;
            camera.y = player.y + 130.0f;
            camera.z = player.z - cosf(yaw) * 170.0f;
            camera.tx = player.x; camera.ty = player.y + 95.0f; camera.tz = player.z;
        }
        if (focus && focus_coat) {
            /* The dummy would only get in the way; a clean view of the coat. */
            if (frames == 1) enemy_spawn(player.x + 3000.0f, player.z);
            focus_coat_camera(&player, &camera, frames);
            hud[0] = hud[1] = hud[2] = hud[3] = NULL;
        }
        if (cmp_demo >= 0 && frames == 2) { demo_queue_len = demo_queue_at = 0; queue_demo(cmp_demo); }   /* tests: "demo n" */
        render_scene(&player, &camera, hud, bones_now);
        frame_drawn:

        frame_us = sceKernelGetSystemTimeLow() - frame_start;
        last_frame_us = frame_us;
        if (!autotest && !recording && !tour && frames > 60) {
            prof_slot(10 + (int)prof_gap, skin_start - prof_last_end);
            perf_add(gap, skin_start - frame_start, skin_us);
            bench_add(gap, skin_start - frame_start, skin_us);
            perf_second_us += gap;
            if (perf_second_us >= 1000000u && perf_count < PERF_SECONDS) {
                perf_second_us = 0;
                ++perf_count;
            }
        }
        frame_us_total += frame_us;
        if (frame_us > frame_us_max) frame_us_max = frame_us;
        {
            /* Frames actually shown, counted over half a second. */
            static unsigned int fps_start, cpu_sum, ge_sum;
            static int fps_frames;
            unsigned int elapsed = frame_start - fps_start;
            ++fps_frames;
            cpu_sum += frame_cpu_us;
            ge_sum += frame_ge_us;
            if (elapsed >= 500000u) {
                /* With the frame time, averaged over the same half second, in ms: CPU and GE. */
                unsigned int cpu = (cpu_sum + (unsigned int)fps_frames * 50u) / ((unsigned int)fps_frames * 100u);
                unsigned int ge = (ge_sum + (unsigned int)fps_frames * 50u) / ((unsigned int)fps_frames * 100u);
                snprintf(fps_line, sizeof(fps_line), "CPU %u.%u GE %u.%u ms %d FPS", cpu / 10, cpu % 10, ge / 10, ge % 10,
                         (int)(((unsigned long long)fps_frames * 1000000u + elapsed / 2) / elapsed));
                fps_start = frame_start;
                fps_frames = 0;
                cpu_sum = ge_sum = 0;
            }
        }

        if (tour && !tour_step()) tour_done = 1;
        if (recording) {
            /* Every other frame -> 30 fps video. */
            if ((frames & 1) == 0) {
                char name[32];
                snprintf(name, sizeof(name), "REC%04d.BMP", frames / 2);
                capture_frame(draw_buffer, name);
            }
            if ((!tour && frames + 1 >= (dummy_demo ? DUMMY_RECORD_FRAMES : jumps_demo ? JUMPS_RECORD_FRAMES : styles_demo ? STYLES_RECORD_FRAMES : sm_demo ? SM_RECORD_FRAMES : RECORD_FRAMES)) || tour_done) {
                char path[320];
                FILE *done;
                path_in_game_dir(path, sizeof(path), "RECORD_DONE.TXT");
                done = fopen(path, "w");
                if (done) { fprintf(done, "frames=%d\n", frames / 2); fclose(done); }
                running = 0;
            }
        }
        if (focus && focus_cmp) {
            int lv;
            for(lv=0;lv<cmp_lv_charge_count;++lv)
                if(frames==cmp_lv_charge[lv].frame)leviathan_boss_absorb(cmp_lv_charge[lv].part,cmp_lv_charge[lv].amount);
            if (frames == 1 && !cmp_menu) { float gy; player.x = (float)cmp_spot_x; player.z = (float)cmp_spot_z; if (stage_floor(player.x, 2000.0f, player.z, 0.0f, &gy)) player.y = gy; player.yaw = cmp_face_yaw != 9999 ? (float)cmp_face_yaw * 0.0174533f : -1.985f; coat_reset();
                /* The HD Collection test spot (tools/hd_ref.py), so the same stick goes the same way. */
                camera.x = player.x - sinf((float)cmp_camera_yaw * 0.0174533f) * 470.0f; camera.z = player.z - cosf((float)cmp_camera_yaw * 0.0174533f) * 470.0f; camera.y = player.y + 255.0f;
                camera.tx = player.x; camera.ty = player.y + 140.0f; camera.tz = player.z; camera.last_x = player.x; camera.last_z = player.z; camera.lead_x = camera.lead_z = 0.0f;
                enemy_spawn_height(player.y); enemy_spawn(player.x + sinf(player.yaw) * (float)cmp_enemy_distance, player.z + cosf(player.yaw) * (float)cmp_enemy_distance);
                if (bench_trace) enemy_trace_start();
                enemy_set_attacks(bench_attack);
                if (cmp_lineup) {
                    /* One of each kind in a row across the view, for pictures of the models. */
                    int k;
                    float fx = sinf(player.yaw), fz = cosf(player.yaw), d = (float)cmp_enemy_distance;
                    enemy_set_count(0, 0.0f, 0.0f);
                    for (k = 0; k < ENEMY_KIND_TOTAL; ++k) {
                        float side = ((float)k - (ENEMY_KIND_TOTAL - 1) * 0.5f) * 150.0f;
                        enemy_add_kind(k, player.x + fx * d + fz * side, player.z + fz * d - fx * side);
                    }
                }
                if (cmp_melee >= 0) player.melee_weapon = cmp_melee; if (cmp_gun >= 0) player.gun_weapon = cmp_gun; }
            {
                static char cmp_name[32];
                int shot;
                if (frames >= cmp_video_first && frames <= cmp_video_last) {
                    snprintf(cmp_name, sizeof(cmp_name), "SHOT_%d.BMP", frames);
                    capture_frame(draw_buffer, cmp_name);
                }
                for (shot = 0; shot < cmp_demo_shot_count; ++shot)
                    if (cmp_demo_shots[shot] >= 0 && demo_active() && demo_frame() >= (float)cmp_demo_shots[shot]) {
                        /* "demoshot N": at the cutscene's own frame N (its timeline's numbers), not the game's */
                        snprintf(cmp_name, sizeof(cmp_name), "DSHOT_%d.BMP", cmp_demo_shots[shot]);
                        capture_frame(draw_buffer, cmp_name);
                        cmp_demo_shots[shot] = -1;
                    }
                for (shot = 0; shot < cmp_shot_count; ++shot)
                    if (frames == cmp_game_shots[shot]) { snprintf(cmp_name, sizeof(cmp_name), "SHOT_%d.BMP", frames); capture_frame(draw_buffer, cmp_name); }
                    else if (shot < 32 && frames == cmp_shots[shot]) { snprintf(cmp_name, sizeof(cmp_name), "FOCUS_C%d.BMP", frames); focus_pending = cmp_name; }
            }
            if (bench_step_frames > 0 && !bench_done) {
                int into = (frames - 2) % bench_step_frames;
                if (frames == 2) {
                    enemy_set_count(0, player.x, player.z);
                    enemy_set_attacks(bench_attack);
                    enemy_set_anim_auto(bench_anim);
                    enemy_set_test(bench_no_texture, bench_no_lighting, (float)bench_ring);
                    enemy_set_ai_only(bench_ai_only);
                    if (bench_trace) enemy_trace_start();
                    bench_steps[0].dummies = bench_start;
                    enemy_set_count(bench_start, player.x, player.z);
                }
                {
                    int h;
                    for (h = 0; h < cmp_hit_count; ++h) {
                        if (cmp_hits[h][0] == frames) { enemy_select(0); enemy_hit((HitKind)cmp_hits[h][1], player.x, player.z); }
                    }
                }
                if (bench_quicksilver) player.quicksilver = 1;
                if (bench_devil) player.devil = 1;
                if (frames >= 2 && into == bench_step_frames / 2) {
                    bench_measuring = 1;
                    bench_began = sceKernelGetSystemTimeLow();
                } else if (frames > 2 && into == 0) {
                    BenchStep *b = &bench_steps[bench_count];
                    float fps;
                    bench_measuring = 0;
                    b->elapsed = sceKernelGetSystemTimeLow() - bench_began;
                    fps = b->elapsed ? (float)b->frames * 1000000.0f / (float)b->elapsed : 0.0f;
                    bench_low_steps = fps < BENCH_MIN_FPS ? bench_low_steps + 1 : 0;
                    ++bench_count;
                    if (bench_low_steps >= BENCH_LOW_STEPS || b->dummies >= bench_max || bench_count > ENEMY_MAX) {
                        bench_done = 1;
                    } else {
                        bench_steps[bench_count].dummies = b->dummies + 1;
                        enemy_set_count(b->dummies + 1, player.x, player.z);
                        /* Out of memory for another one: that's the limit. */
                        if (enemy_count() < b->dummies + 1) bench_done = 1;
                    }
                }
                cmp_frames = bench_done ? frames : frames + 1;
            }
            if (frames < CMP_MAX_FRAMES) {
                cmp_log[frames].x = player.x; cmp_log[frames].y = player.y; cmp_log[frames].z = player.z;
                cmp_log[frames].yaw = player.yaw; cmp_log[frames].move = (short)combat.move; cmp_log[frames].script = (short)combat.script;
                cmp_log[frames].dt = dt; cmp_log[frames].ground = (short)player.on_ground; cmp_log[frames].cframe = combat.frame;
                {
                    float g = -99999.0f;
                    if (!player_floor_fn || !player_floor_fn(player.x, player.y + 45.0f, player.z, 0.0f, &g)) g = -99999.0f;
                    cmp_log[frames].floor = g;
                }
                cmp_log[frames].room = (short)(mission_mode && mission_room != ROOM_NONE ? atoi(rooms[mission_room].file + 5) : -1);
                /* Wall probes: how far into a wall he still is after every push this frame, whether the way from
                 * last frame's spot went through a wall (waist and chest height), and whether he's off the
                 * collision's floor grid. */
                cmp_log[frames].pen = 0.0f; cmp_log[frames].cross = 0; cmp_log[frames].outside = 0;
                if (stage_loaded()) {
                    float px = player.x, pz = player.z;
                    if (stage_collide(&px, &pz, player.y, PLAYER_RADIUS - 2.0f)) cmp_log[frames].pen = sqrtf((px - player.x) * (px - player.x) + (pz - player.z) * (pz - player.z));
                    if (frames > 0 && cmp_log[frames - 1].room == cmp_log[frames].room) {
                        int h;
                        for (h = 0; h < 2; ++h) {
                            float lift = h ? 150.0f : 70.0f, t;
                            float a[3] = {cmp_log[frames - 1].x, cmp_log[frames - 1].y + lift, cmp_log[frames - 1].z};
                            float b[3] = {player.x, player.y + lift, player.z};
                            if ((a[0] - b[0]) * (a[0] - b[0]) + (a[2] - b[2]) * (a[2] - b[2]) > 0.01f && stage_raycast(a, b, &t)) cmp_log[frames].cross |= 1 << h;
                        }
                    }
                    cmp_log[frames].outside = (short)!stage_walkable_below(player.x, player.z);
                }
            }
            if (frames >= cmp_frames) {
                char path[320];
                FILE *report;
                int i;
                if (bench_step_frames > 0) {
                    path_in_game_dir(path, sizeof(path), "BENCH_OUT.TXT");
                    report = fopen(path, "w");
                    if (report) {
                        for (i = 0; i < bench_count; ++i) {
                            const BenchStep *b = &bench_steps[i];
                            unsigned int n = b->frames ? b->frames : 1;
                            fprintf(report, "%d %u %u %u %u %u %u %u %u %u %u\n", b->dummies, b->frames, b->late, b->gap_max, b->elapsed,
                                    b->update / n, b->skin / n, b->draw / n, b->gpu / n, (unsigned int)enemy_poses_done(), b->ai / n);
                        }
                        fclose(report);
                    }
                }
                if (bench_trace) {
                    path_in_game_dir(path, sizeof(path), "AI_TRACE.TXT");
                    enemy_trace_write(path);
                }
                path_in_game_dir(path, sizeof(path), "CMP_OUT.TXT");
                enemy_audit_finish();
                report = fopen(path, "w");
                if (report) {
                    for (i = 0; i < cmp_frames && i < CMP_MAX_FRAMES; ++i)
                        fprintf(report, "%d %.3f %.3f %.3f %.4f %s %s %.4f %d %d %.1f %.1f %.2f %d %d\n", i, cmp_log[i].x, cmp_log[i].y, cmp_log[i].z, cmp_log[i].yaw, combat_script_key(cmp_log[i].script),
                                cmp_log[i].move != MOVE_NONE ? combat_move_name(cmp_log[i].move) : "-", cmp_log[i].dt, cmp_log[i].ground, cmp_log[i].room, cmp_log[i].floor, cmp_log[i].cframe,
                                cmp_log[i].pen, cmp_log[i].cross, cmp_log[i].outside);
                    fclose(report);
                }
                path_in_game_dir(path, sizeof(path), "FOCUS_DONE.TXT");
                report = fopen(path, "w");
                if (report) {
                    fprintf(report, "hull_shadows=%d\n", enemy_hull_shadows());
        fprintf(report, "cmp done, frames=%d enemy_poses=%d pfx_started=%d pfx_dropped=%d pfx_peak=%d nfx_seqs=%d nfx_elements=%d\narm_fx %s\n", cmp_frames, enemy_poses_done(), pfx_started(), pfx_dropped(), pfx_peak(), nfx_live_seqs(), nfx_live_elements(), arm_fx_log);
                    { int sx[5]; sfx_enemy_stats(sx); fprintf(report, "enemy_audio banks=%d played=%d missing=%d quiet=%d volume=%d%%\n", sx[0], sx[1], sx[2], sx[3], sx[4]); }
                    fputs(enemy_giga_log(), report);
                    fprintf(report, "music track=%d,%d\n", music_wanted(0), music_wanted(1));
                    { extern int player_blows_taken; extern int enemy_devil_count(void); fprintf(report,"difficulty mode=%d game=%d hoh=%d taken=%.2f dealt=%.2f blows_taken=%d hp_lost=%d devil_on=%d unlock=%08x achieved=%08x\n",unlocks_mode,game_difficulty(),game_heaven_or_hell(),difficulty_taken(),difficulty_dealt(),player_blows_taken,result_stats.damage,enemy_devil_count(),savegame.unlock[0],savegame.achieved); }
                    { extern int combat_hurt_cap_hits, combat_hurt_cap_misses; fprintf(report,"hud hp=%.0f/%.0f dt=%.3f/%.0f active=%d melee_hits=%d gun_hits=%d hurtcaps=%d/%d rank=%d gauge=%.0f\n",player.health,player.health_max,player.dt_energy,player.dt_max,player.devil,combat.hits_dealt,bullets_hits(),combat_hurt_cap_hits,combat_hurt_cap_misses,style_rank(),style_gauge()); }
                    { extern int enemy_test_fallen_spears(int landed); fprintf(report, "fallen_spears thrown=%d landed=%d aivalue=%.0f\n", enemy_test_fallen_spears(0), enemy_test_fallen_spears(1), chess_difficulty_value()); }
                    fprintf(report, "holy_water kills=%d bar=%.0f->%.0f\n", holy_water_kills, holy_water_bar[0], holy_water_bar[1]);
                    { float se[3]; bullets_last_end(se); fprintf(report, "shot_end=%.0f,%.0f,%.0f\n", se[0], se[1], se[2]); }
                    fprintf(report,"own=0x%04x melee=%d gun=%d style=%d room=%d pos=%.0f,%.0f,%.0f alive=%d item34=%d\n",player_owned,player.melee_weapon,player.gun_weapon,(int)player.style,room_number(mission_room),player.x,player.y,player.z,enemy_alive_count(),item_state[34]);
                    if (cmp_campaign) fprintf(report,"campaign mission=%d difficulty=%d cleared=%05x/%05x available=%05x/%05x got=%04x previous=%d start=%d continues=%d\n",
                              mission_choice.mission, mission_choice.difficulty, savegame.cleared[0], savegame.cleared[1],
                              savegame_available_missions(0), savegame_available_missions(1), savegame.got, room_entry_previous, room_entry_start, cmp_continues);
                    if (cmp_campaign) fprintf(report, "savedata start=0x%08x result=0x%08x\n", (unsigned int)savegame_last_start, (unsigned int)savegame_last_result);
                    { char nl[160]; needles_status(nl, sizeof nl); fprintf(report, "%s\n", nl); if (mission_choice.mission == 7) { m7_status(nl, sizeof nl); fprintf(report, "%s\n", nl); } if (mission_choice.mission == 11) { m11_status(nl, sizeof nl); fprintf(report, "%s\n", nl); } }
                    { char ml[128]; msg_status(ml, sizeof ml); fprintf(report, "%s\n", ml); }
                    { char bl[96]; blocks_status(bl, sizeof bl); fprintf(report, "%s\n", bl); }
                    { char hl[224]; m19_status(hl, sizeof hl); fprintf(report, "%s\n", hl); }
                    { char pl[128]; spheres_status(pl, sizeof pl); fprintf(report, "%s\n", pl); }
                    { char cl[320]; credits_fight_status(cl, sizeof cl); fprintf(report, "%s\n", cl); }
                    { size_t t, l; char hp[320], hl[48]; heap_probe(&t, &l); fprintf(report, "heap free_kb=%u largest_kb=%u\n", (unsigned)(t / 1024u), (unsigned)(l / 1024u)); { int st[5]; sfx_step_stats(st); fprintf(report, "footsteps played=%d material=%d missing=%d room_sounds=%d room_missing=%d\n", st[0], st[1], st[2], st[3], st[4]); }
                    { static int holds_seen; (void)holds_seen; fprintf(report, "held now=%d kind=%d step=%d leaving=%d mash=%d/%d y=%.0f\n", combat.held, combat.held_kind, combat.held_step, combat.held_leaving, combat.held_mash, combat.held_need, player.y); }
                      path_in_game_dir(hp, sizeof hp, "HEAPSTAT.TXT"); snprintf(hl, sizeof hl, "room %d free_kb %u", mission_mode ? room_number(mission_room) : -1, (unsigned)(t / 1024u)); heapstat_dump(hp, hl); }
                    { char bp[160]; bp_status(bp,sizeof bp); fprintf(report,"%s\n",bp); }
                    { char bm_[200]; enemy_big_moves(bm_, sizeof bm_); fprintf(report, "%s\n", bm_); }
                    { int s_; fprintf(report, "upd sum/max/slow(us):"); for (s_ = 0; s_ < 20; ++s_) fprintf(report, " %u/%u/%u", prof_acc[s_], prof_max[s_], prof_slow[s_]); fprintf(report, "\n"); }
                    { char bt[200]; enemy_spawn_timing(bt, sizeof bt); fprintf(report, "%s\n", bt); }
                    if(mission_choice.mission==13)fprintf(report,"m13 room=%d key=%d puzzle=%d broken=%u variant=%d hp=%.0f dt=%d\n",room_number(mission_room),item_state[51],mission13_open(),mission13_broken(),vergil_boss_variant(),vergil_boss_health(),vergil_boss_devil());
                    if(mission_choice.mission==8)fprintf(report,"m8 room=%d ignis=%d eyes=%u boss_started=%d clears=%d\n%s",atoi(rooms[mission_room].file+5),item_state[46],mission8_eye_bits(),m8_boss_started,m8_clears_seen,leviathan_boss_log());
                    fclose(report);
                }
                running = 0;
            }
        } else
        if (focus && focus_weapons) {
            static char shot_name[32];
            static const char *views[3] = {"SHEATH", "SWING", "GUN"};
            int step = frames / WEAPONS_STEP, t = frames % WEAPONS_STEP;
            int view = t == 18 ? 0 : t == 38 ? 1 : t == 95 ? 2 : -1;
            if (frames == 2) { float gy; player.x = 2750.0f; player.z = 2450.0f; if (stage_floor(player.x, 2000.0f, player.z, 0.0f, &gy)) player.y = gy; coat_reset(); enemy_spawn(player.x + sinf(player.yaw) * 500.0f, player.z + cosf(player.yaw) * 500.0f); }
            if (view >= 0) { snprintf(shot_name, sizeof(shot_name), "FOCUS_W%d_%s.BMP", step, views[view]); focus_pending = shot_name; }
            if (frames == WEAPONS_FRAMES) {
                char path[320];
                FILE *report;
                path_in_game_dir(path, sizeof(path), "FOCUS_DONE.TXT");
                report = fopen(path, "w");
                if (report) { fprintf(report, "weapons scene done, max_frame_us=%u\n", frame_us_max); fclose(report); }
                running = 0;
            }
        } else
        if (focus && focus_coat) {
            unsigned int shot;
            for (shot = 0; shot < sizeof(coat_shots) / sizeof(coat_shots[0]); ++shot)
                if (frames == coat_shots[shot].frame) focus_pending = coat_shots[shot].name;
            if (frames == 2) {
                /* The open street. */
                float gy;
                player.x = 2750.0f; player.z = 2450.0f;
                if (stage_floor(player.x, 2000.0f, player.z, 0.0f, &gy)) player.y = gy;
                coat_reset();   /* a teleport would fling the coat */
            }
            if (frames == COAT_FRAMES) {
                char path[320];
                FILE *report;
                path_in_game_dir(path, sizeof(path), "FOCUS_DONE.TXT");
                report = fopen(path, "w");
                if (report) { fprintf(report, "coat scene done, max_frame_us=%u\n", frame_us_max); fclose(report); }
                running = 0;
            }
        } else if (focus) {
            static float leg_x, leg_z, leg_dist[4], leg_side[4], leg_fwd[4];
            static int leg_rows[4];
            if (frames == 2 && dummy_ready) {
                /* The open street, the dummy 4 m ahead. */
                float gy;
                player.x = 2750.0f; player.z = 2450.0f;
                if (stage_floor(player.x, 2000.0f, player.z, 0.0f, &gy)) player.y = gy;
                enemy_spawn(player.x + sinf(player.yaw) * 400.0f, player.z + cosf(player.yaw) * 400.0f);
                camera.yaw = camera.target_yaw = player.yaw;
                camera.x = player.x - sinf(camera.yaw) * CAMERA_DISTANCE;
                camera.y = player.y + CAMERA_HEIGHT;
                camera.z = player.z - cosf(camera.yaw) * CAMERA_DISTANCE;
                camera.tx = player.x; camera.ty = player.y + CAMERA_TARGET_HEIGHT; camera.tz = player.z;
                player.gun_weapon = 5;
            }
            if (focus_hud) {
                if (frames == 30) focus_pending = "FOCUS_HUD_PLAIN.BMP";
                if (frames == 70) focus_pending = "FOCUS_HUD_LOCK.BMP";
                if (frames == 90) {
                    char path[320];
                    FILE *report;
                    path_in_game_dir(path, sizeof(path), "FOCUS_DONE.TXT");
                    report = fopen(path, "w");
                    if (report) { fprintf(report, "hud scene done, max_frame_us=%u\n", frame_us_max); fclose(report); }
                    running = 0;
                }
            } else
            if (frames >= 20 && (frames - 20) % FOCUS_LEG == 0 && (frames - 20) / FOCUS_LEG <= 4) {
                int leg = (frames - 20) / FOCUS_LEG - 1;
                if (leg >= 0) {
                    /* Travel in the frame of the line to the dummy: + side = Dante's right. */
                    float mx = player.x - leg_x, mz = player.z - leg_z, s = sinf(player.yaw), co = cosf(player.yaw);
                    leg_dist[leg] = sqrtf(mx * mx + mz * mz);
                    leg_fwd[leg] = mx * s + mz * co;
                    leg_side[leg] = mx * -co + mz * s;
                }
                leg_x = player.x; leg_z = player.z;
            }
            if (!focus_hud && frames >= 20 && (frames - 20) / FOCUS_LEG < 4 && (frames - 20) % FOCUS_LEG == 30) {
                static const char *shots[4] = {"FOCUS_RIGHT.BMP", "FOCUS_LEFT.BMP", "FOCUS_BACK.BMP", "FOCUS_FWD.BMP"};
                leg_rows[(frames - 20) / FOCUS_LEG] = combat.lower_motion;
                focus_pending = shots[(frames - 20) / FOCUS_LEG];
            }
            if (frames == FOCUS_FRAMES - 1) {
                char path[320];
                FILE *report;
                int i;
                static const char *names[4] = {"right", "left", "back", "forward"};
                path_in_game_dir(path, sizeof(path), "FOCUS_DONE.TXT");
                report = fopen(path, "w");
                if (report) {
                    for (i = 0; i < 4; ++i)
                        fprintf(report, "%-8s legs=%s travel=%d side=%d forward=%d\n", names[i],
                                leg_rows[i] >= 0 ? motion_get(leg_rows[i])->name : "(none)", (int)leg_dist[i], (int)leg_side[i], (int)leg_fwd[i]);
                    fprintf(report, "shots=%d hits=%d stance=%d shot_count=%d max_frame_us=%u\n", bullets_shots(), bullets_hits(),
                            combat.stance_active, combat.shot_count, frame_us_max);
                    if (focus_plink)
                        fprintf(report, "biggest bone jump: %.1f cm at frame %d (bone %d)\n", plink_max_jump, plink_max_frame, plink_max_bone);
                    fclose(report);
                }
                running = 0;
            }
        }
        if (autotest && frames == 25) capture_frame(draw_buffer, "SHOT_IDLE.BMP");
        if (autotest && frames == 26) capture_frame(draw_buffer, "SHOT_BONES.BMP");
        if (autotest && frames == 100) capture_frame(draw_buffer, "SHOT_RUN.BMP");
        if (autotest && frames == 150) capture_frame(draw_buffer, "SHOT_SIDE.BMP");
        /* The SELECT snap (frame 180) must land on its target; auto follow may
         * keep turning the camera afterwards, so record the landing itself. */
        if (autotest && frames > 180 && frames <= 240 && !camera.snapping &&
            fabsf(camera.yaw - camera.target_yaw) < 0.02f) snapped = 1;
        if (autotest && frames == 227) capture_frame(draw_buffer, "SHOT_JUMP.BMP");
        /* Locomotion checks are taken before the combat section resets Dante.
         * Distance travelled, not displacement: the camera turning under a held
         * stick curves his path, and the script can bring him back near the start. */
        if (autotest && frames <= 249) {
            float bx = player.x - prev_x, bz = player.z - prev_z;
            moved_before_reset += sqrtf(bx * bx + bz * bz);
            if (frames == 249) style_before_reset = player.style;
        }
        if (autotest && frames == 285) capture_frame(draw_buffer, "SHOT_COMBO.BMP");
        if (autotest && frames == 535) capture_frame(draw_buffer, "SHOT_STINGER.BMP");
        if (autotest && combat.move >= MOVE_SM_PROP && combat.move <= MOVE_SM_SHREDDER_END) prop_frames++;
        if (autotest && combat.move == MOVE_SM_DANCE_START) dance_seen = 1;
        if (autotest && frames == 700) capture_frame(draw_buffer, "SHOT_PROP.BMP");
        if (autotest && frames < 1800 && combat.move == MOVE_TR_DASH) {
            if (!dash_seen) { dash_x = player.x; dash_z = player.z; }
            dash_seen = 1;
            dash_travel = sqrtf((player.x - dash_x) * (player.x - dash_x) + (player.z - dash_z) * (player.z - dash_z));
        }
        if (autotest && frames >= 1100 && frames < 1220 && player.y - player_spawn[1] > hike_height) hike_height = player.y - player_spawn[1];
        if (autotest && player.air_kind == AIR_HIKE) hike_seen = 1;
        if (autotest && combat.move == MOVE_RG_BLOCK) block_frames++;
        if (autotest && frames == 1290) capture_frame(draw_buffer, "SHOT_BLOCK.BMP");
        if (autotest && frames == 1338) { input.reset = 1; player_reset(&player, &camera); }
        if (autotest && frames == 1340 && dummy_ready)
            enemy_spawn(player.x + sinf(player.yaw) * 180.0f, player.z + cosf(player.yaw) * 180.0f);
        if (autotest && frames == 1585) dummy_hits_combo = enemy_hits_taken();
        if (autotest && frames > 1593 && frames < 1730 && enemy_height() > dummy_max_height) dummy_max_height = enemy_height();
        if (autotest && frames == 1375) capture_frame(draw_buffer, "SHOT_DUMMY_HIT.BMP");
        if (autotest && frames == 1640) capture_frame(draw_buffer, "SHOT_DUMMY_AIR.BMP");
        if (autotest && (combat.move == MOVE_ROLL_LEFT || combat.move == MOVE_ROLL_RIGHT)) {
            if (!roll_seen) { roll_x = player.x; roll_z = player.z; }
            roll_seen = 1;
            roll_travel = sqrtf((player.x - roll_x) * (player.x - roll_x) + (player.z - roll_z) * (player.z - roll_z));
        }
        if (autotest && combat.dashes > tr_dashes) tr_dashes = combat.dashes;
        if (autotest && combat.move == MOVE_TR_SKY_STAR) {
            if (!sky_seen) { sky_x = player.x; sky_z = player.z; }
            sky_seen = 1;
            sky_travel = sqrtf((player.x - sky_x) * (player.x - sky_x) + (player.z - sky_z) * (player.z - sky_z));
        }
        if (autotest && (combat.move == MOVE_TR_AIR_TRICK || combat.move == MOVE_TR_AIR_TRICK_AIR)) {
            float tdx = player.x - player.target_x, tdz = player.z - player.target_z;
            if (!trick_seen) trick_start_dist = sqrtf(tdx * tdx + tdz * tdz);
            trick_seen = 1;
            trick_end_dist = sqrtf(tdx * tdx + tdz * tdz);
        }
        if (autotest && frames == MOVE_TEST_START - 8) {
            input.reset = 1;
            player_reset(&player, &camera);
            if (stage_loaded()) {
                /* The dummy was moved next to the spawn at 1340; the street is clear. */
                float gy;
                player.x = 2750.0f; player.z = 2450.0f;
                if (stage_floor(player.x, 2000.0f, player.z, 0.0f, &gy)) player.y = gy;
                camera.x = player.x - sinf(camera.yaw) * CAMERA_DISTANCE;
                camera.y = player.y + CAMERA_HEIGHT;
                camera.z = player.z - cosf(camera.yaw) * CAMERA_DISTANCE;
                camera.tx = player.x; camera.ty = player.y + CAMERA_TARGET_HEIGHT; camera.tz = player.z;
            }
        }
        if (autotest && frames == 2635) capture_frame(draw_buffer, "SHOT_WHEEL.BMP");
        if (autotest && frames == 2640) wheel_stayed = fabsf(player.speed) < 1.0f;
        if (autotest && frames == 2650) {
            /* The dummy 3 m ahead of Dante, in the open street; start with Ebony & Ivory. */
            enemy_spawn(player.x + sinf(player.yaw) * 300.0f, player.z + cosf(player.yaw) * 300.0f);
            player.gun_weapon = 5;
            shots_start = bullets_shots();
            hits_start = bullets_hits();
        }
        if (autotest && frames == 2667) capture_frame(draw_buffer, "SHOT_GUN.BMP");
        if (autotest && frames == 2690) { ei_shots = bullets_shots() - shots_start; ei_hits = bullets_hits() - hits_start; player.gun_weapon = 6; }
        if (autotest && frames == 2725) shotgun_hits = bullets_hits() - hits_start - ei_hits;
        if (autotest && frames == 2850) {
            /* The shotgun's motion is over; a standing dummy again, and Kalina Ann. */
            enemy_spawn(player.x + sinf(player.yaw) * 300.0f, player.z + cosf(player.yaw) * 300.0f);
            player.gun_weapon = 9;
            rocket_start_shots = bullets_shots();
            rocket_start_hits = bullets_hits();
        }
        if (autotest && frames == 2868) capture_frame(draw_buffer, "SHOT_ROCKET.BMP");
        if (autotest && frames == 2910) player.gun_weapon = 5;
        if (autotest && frames == 2924) { walk_x = player.x; walk_z = player.z; walk_shots = bullets_shots(); }
        if (autotest && frames == 2938) capture_frame(draw_buffer, "SHOT_WALKFIRE.BMP");
        if (autotest && frames == 2950) {
            float wx = player.x - walk_x, wz = player.z - walk_z;
            walk_travel = sqrtf(wx * wx + wz * wz);
            walk_shots = bullets_shots() - walk_shots;
        }
        if (autotest && frames == 2895) {
            rocket_shots = bullets_shots() - rocket_start_shots;
            rocket_hits = bullets_hits() - rocket_start_hits;
        }
        if (autotest && frames == 2645) wheel_ok = wheel_stayed && player.melee_weapon == 1 && player.gun_weapon == 6;
        if (autotest && frames == 1050) capture_frame(draw_buffer, "SHOT_DASH.BMP");
        if (autotest && frames == 2010) capture_frame(draw_buffer, "SHOT_SKY_STAR.BMP");
        if (autotest && frames == AUTOTEST_FRAMES - 1) {
            char path[320];
            FILE *report;
            float moved = moved_before_reset;
            int ok = motions_loaded == motion_count() && combat_ready && combo_moves_seen >= 3 &&
                     stinger_seen && attack_travel > 150.0f && prop_frames > 85 && dance_seen && moved > 500.0f &&
                     dash_seen && dash_travel > 150.0f && hike_seen && hike_height > 300.0f && block_frames > 90 &&
                     dummy_ready && dummy_hits_combo >= 3 && dummy_max_height > 150.0f && roll_seen && roll_travel > 150.0f && frame_us_max < 33333u && rest_error < 1000u &&
                     max_height > 200.0f && style_switched && style_before_reset == STYLE_GUNSLINGER && snapped &&
                     tr_dashes == 3 && sky_seen && sky_travel > 300.0f && trick_seen &&
                     (trick_start_dist <= 200.0f || trick_end_dist < trick_start_dist - 100.0f) &&
                     dir_frames > 120 && dir_error < 0.15f && lock_turned &&
                     moves_total > 0 && moves_finished == moves_total && inputs_total > 0 && inputs_ok == inputs_total && wheel_ok &&
                     ei_shots == 2 && ei_hits == 2 && shotgun_hits == 1 && rocket_shots == 1 && rocket_hits == 1 && walk_shots == 3 && walk_travel > 30.0f &&
                     fabsf(walk_speed - PLAYER_WALK_SPEED) < 1.0f && fabsf(run_speed - PLAYER_RUN_SPEED) < 1.0f;
            path_in_game_dir(path, sizeof(path), ok ? "TESTROOM_OK.TXT" : "TESTROOM_FAIL.TXT");
            report = fopen(path, "w");
            if (report) {
                fprintf(report,
                        "%s\nframes=%d\nmoved=%d\nstart=%d,%d\nend=%d,%d\nyaw_mdeg=%d\ncamera_yaw_mdeg=%d\n"
                        "camera_snapped=%d\njump_max_height=%d\nstyle=%s\nrest_pose_error_um=%u\n"
                        "avg_frame_us=%u\nmax_frame_us=%u\nmax_skin_us=%u\nmotions_loaded=%d\n"
                        "combat_ready=%d\ncombo_moves=%d\nstinger=%d\nstinger_travel=%d\n"
                        "prop_frames=%d\ndance=%d\ndash_travel=%d\nair_hike=%d\nhike_height=%d\nblock_frames=%d\n"
                        "dummy=%d\ndummy_combo_hits=%d\ndummy_launch_height=%d\nroll_travel=%d\n"
                        "trickster_dashes=%d\nsky_star_travel=%d\nair_trick=%d\nair_trick_dist=%d,%d\n"
                        "stick_dir_frames=%d\nstick_dir_error_mdeg=%d\nwalk_speed=%d\nrun_speed=%d\nlock_turned=%d\n"
                        "selftest_actions=%d/%d\nselftest_first_failure=%d\nselftest_flag_fallbacks=%d\n"
                        "selftest_inputs=%d/%d\nselftest_input_first_failure=%d\nweapon_wheel=%d\n"
                        "ei_shots=%d\nei_hits=%d\nshotgun_hits=%d\nrocket_shots=%d\nrocket_hits=%d\nwalk_fire_shots=%d\nwalk_fire_travel=%d\n",
                        ok ? "DMC3PSP_TESTROOM_OK" : "DMC3PSP_TESTROOM_FAIL", frames + 1, (int)moved,
                        (int)start_x, (int)start_z, (int)player.x, (int)player.z,
                        (int)(player.yaw * 57295.78f), (int)(camera.yaw * 57295.78f), snapped,
                        (int)max_height, player_style_name((Style)style_before_reset), rest_error,
                        frame_us_total / (unsigned int)(frames + 1), frame_us_max, skin_us_max, motions_loaded,
                        combat_ready, combo_moves_seen, stinger_seen, (int)attack_travel, prop_frames, dance_seen,
                        (int)dash_travel, hike_seen, (int)hike_height, block_frames,
                        dummy_ready, dummy_hits_combo, (int)dummy_max_height, (int)roll_travel,
                        tr_dashes, (int)sky_travel, trick_seen, (int)trick_start_dist, (int)trick_end_dist,
                        dir_frames, (int)(dir_error * 57295.78f), (int)walk_speed, (int)run_speed, lock_turned,
                        moves_finished, moves_total, moves_failed, moves_fallbacks, inputs_ok, inputs_total, inputs_failed, wheel_ok, ei_shots, ei_hits, shotgun_hits, rocket_shots, rocket_hits, walk_shots, (int)walk_travel);
                fclose(report);
            }
            running = 0;
        }

        ++frames;
        testroom_frame = frames;
        if (!(focus_cmp && cmp_enemy_audit && cmp_audit_fast)) sceDisplayWaitVblankStart();
        draw_buffer = sceGuSwapBuffers();
        frame_draw_buffer = draw_buffer;
        if (focus_pending) { focus_hold(focus_pending); focus_pending = NULL; }
    }

    /* Only on the way out: a memory stick write mid-game costs frames. */
    perf_write();
    sceGuTerm();
    sceKernelExitGame();
    return 0;
}

