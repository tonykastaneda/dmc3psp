#include "hud.h"
#include "menu.h"
#include <string.h>

#include <pspgu.h>
#include <pspkernel.h>

#include "hud_runtime.h"
#include "style.h"
#include "motion.h"
#include <math.h>

#define SCR_W 480.0f
#define SCR_H 272.0f
/* Reticle geometry retains the PS2 scale. Cockpit parts are anchored directly
 * in PSP pixels so the 16:9 side margins are usable. */
#define HUD_SCALE (SCR_H / 448.0f)

/* Laid out from the PS2's own cockpit (PCSX2, 16:9 output mapped 1:1 onto 480x272), moved into the corner:
 * the style emblem is the big ring at the far left, the gauge and the DT runes run out of it to the right. */
#define EMBLEM_SIZE 44.0f
#define EMBLEM_X 3.0f
#define EMBLEM_Y (-4.0f)
#define BAR_LEFT 56.0f
#define BAR_FILL_LEFT (BAR_LEFT - 8.0f) /* the frame's left ornament ends here: the fill starts flush against it */
#define BAR_TOP 9.0f
#define RUNE_TOP (BAR_TOP + 11.0f) /* the DT runes tuck right under the frame */
#define RUNE_SIZE 13.0f
#define RUNE_PITCH 14.0f
#define BAR_WIDTH 150.0f
#define BAR_HEIGHT 7.0f
#define WEAPON_SIZE 40.0f
#define WEAPON_SHOW_SECONDS 2.0f
#define WEAPON_FADE_SECONDS 0.5f

typedef struct { float u, v, x, y, z; } HudDrawVertex;

static void draw_mesh(int mesh, float cx, float cy, float scale) {
    const HudMesh *m = &hud_meshes[mesh];
    const HudTexture *t = &hud_textures[m->texture];
    HudDrawVertex *v = sceGuGetMemory(sizeof(HudDrawVertex) * m->vert_count);
    unsigned int i;
    for (i = 0; i < m->vert_count; ++i) {
        const HudVertex *s = &m->verts[i];
        /* 2D (through) mode takes texture coordinates in texels. */
        v[i].u = s->u * (float)t->width;
        v[i].v = s->v * (float)t->height;
        v[i].x = cx + s->x * scale;
        v[i].y = cy - s->y * scale;
        v[i].z = 0.0f;
    }
    sceGuTexImage(0, t->width, t->height, t->width, t->rgba);
    sceGuTexFlush();
    sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, (int)m->vert_count, 0, v);
}

static void rect(float x0, float y0, float x1, float y1, unsigned int top, unsigned int bottom);

/* The style rank's display (the object FUN_0033f9b0 makes, vtable 0x606d80, its update FUN_0033fee0, its draw
 * FUN_003406d0): id100.pac's entries 10-16 (D .. SSS), each posed by entry 17's motion r - 1 (a letter flies in from
 * the right shrinking from twice its size, then the word, then the sword slides under them), at the meshes' own place
 * in the PS2's screen units (upper right). As the rank comes up (or its gauge rises while it isn't up) its motion
 * starts; at the motion's frame 10 it flashes (its colour 0xff, down 6 a frame to 0x80); past frame 20 the gauge's bar
 * shows. A drop fades it out over 30 frames, alpha down 4 a frame; from SS or SSS to S or better it changes at once,
 * the old one's motion at its end. The bar: (520, 47) in the 640 x 448 screen, gauge / 700 x 64 wide, 2 high, red with
 * a pulsing green (phase 6 degrees a frame: (sin + 1) / 2 x 80, or x 65 + 190 from 45% up, with blue 0x32). */
static struct {
    Motion clip[HUD_RANK_MOTIONS];
    int parsed, state, shown, prev_rank, flash, bar;   /* +0x2e96 state, +0x2e94 shown, +0x2e95, +0x2ea4, +0x2eb0 */
    float prev_gauge, alpha, timer, phase, frame[7];   /* +0x2e98, +0x2e9c, +0x2ea0, +0x2ea8, each model's motion */
    int pulse;                                         /* +0x2eac */
} rk;

static void rank_play(int r) { rk.frame[r - 1] = 0.0f; rk.bar = 0; }   /* vfunc 0xb4: motion r - 1 from its start */

void hud_update(float frames) {
    int r = style_rank(), k;
    float g = style_gauge(), *fr;
    if (!rk.parsed) {
        rk.parsed = 1;
        for (k = 0; k < HUD_RANK_MOTIONS; ++k)
            if (!motion_parse_blob("hud-rank", hud_rank_motions[k].data, hud_rank_motions[k].size, &rk.clip[k], 1)) rk.clip[k].channel_count = 0;
    }
    if (r > rk.prev_rank) {
        rk.shown = r;
        if (r) rank_play(r);
        rk.state = 1;
    } else if (r == rk.prev_rank && g > rk.prev_gauge) {
        if (rk.state != 1 || rk.shown != r) { rk.shown = r; if (r) rank_play(r); }
        rk.state = 1;
    }
    rk.prev_rank = r;
    rk.prev_gauge = g;
    if (rk.state == 2) {
        rk.flash = 0; rk.bar = 0;
        rk.timer -= frames;
        if ((rk.alpha -= frames * 4.0f) < 0.0f) rk.alpha = 0.0f;
        if (rk.timer < 0.0f) rk.state = 0;
    } else if (rk.state == 1) {
        rk.alpha = 128.0f;
        if (rk.shown) {
            float f = rk.frame[rk.shown - 1];
            if (f >= 10.0f && f - frames < 10.0f) rk.flash = 0xff;   /* frame 10 (the game tests it exactly) */
            if (f > 20.0f) rk.bar = 1;
        }
        if (r < rk.shown) {
            rk.flash = 0;
            if (r < 4 || rk.shown < 6) { rk.state = 2; rk.alpha = 128.0f; rk.timer = 30.0f; }
            else { rk.frame[rk.shown - 1] = rk.clip[rk.shown - 1].end_frame; rk.shown = r; }
        }
    } else {
        rk.shown = r; rk.flash = 0; rk.bar = 0;
    }
    if (rk.shown >= 1 && rk.shown <= 7) {   /* vfunc 0xbc: its motion on, held at its end */
        const Motion *m = &rk.clip[rk.shown - 1];
        fr = &rk.frame[rk.shown - 1];
        *fr += frames;
        if (*fr > m->end_frame) *fr = m->looping ? motion_wrap(m, *fr) : m->end_frame;
        if (rk.flash > 0x80) rk.flash -= 6;
    }
    if ((rk.phase += frames * 6.0f) > 360.0f) rk.phase = 0.0f;
    rk.pulse = (int)(g / 700.0f < 0.45f ? (sinf(rk.phase / 360.0f * 6.283185f) + 1.0f) / 2.0f * 80.0f
                                        : (sinf(rk.phase / 360.0f * 6.283185f) + 1.0f) / 2.0f * 65.0f + 190.0f) & 0xff;
}

/* One rank model posed by its motion: v' = translation + R (S (v - rest)), each part on its bone. */
static void draw_rank_model(int r, float cx, float cy, float scale, unsigned int color) {
    static const int meshes[7] = {HUD_RANK_D, HUD_RANK_C, HUD_RANK_B, HUD_RANK_A, HUD_RANK_S, HUD_RANK_SS, HUD_RANK_SSS};
    const HudMesh *m = &hud_meshes[meshes[r - 1]];
    const HudTexture *t = &hud_textures[m->texture];
    const HudRig *rig = &hud_rank_rigs[r - 1];
    const Motion *clip = &rk.clip[r - 1];
    static MotionSample s;
    static float sc[MOTION_MAX_BONES][3];
    static unsigned char has_sc[MOTION_MAX_BONES][3];
    unsigned int p, i;
    memset(sc, 0, sizeof sc); memset(has_sc, 0, sizeof has_sc);
    if (clip->channel_count) { motion_sample(clip, rk.frame[r - 1], &s); motion_sample_scale(clip, rk.frame[r - 1], sc, has_sc); }
    else memset(&s, 0, sizeof s);
    sceGuColor(color);
    sceGuTexImage(0, t->width, t->height, t->width, t->rgba);
    sceGuTexFlush();
    for (p = 0; p < m->part_count; ++p) {
        const HudPart *part = &m->parts[p];
        int b = rig->part_bone[p], a;
        float tr[3], sx[3], cr[3], sn[3], R[3][3];
        HudDrawVertex *v = sceGuGetMemory(sizeof(HudDrawVertex) * part->count);
        if (b >= rig->bone_count || b >= MOTION_MAX_BONES) b = 0;
        for (a = 0; a < 3; ++a) {
            tr[a] = s.has_trans[b][a] ? s.trans[b][a] : rig->rest[b][a];
            sx[a] = has_sc[b][a] ? sc[b][a] : 1.0f;
            cr[a] = cosf(s.has_rot[b][a] ? s.rot[b][a] : 0.0f);
            sn[a] = sinf(s.has_rot[b][a] ? s.rot[b][a] : 0.0f);
        }
        /* R = Rz Ry Rx (motion.h) */
        R[0][0] = cr[2] * cr[1]; R[0][1] = cr[2] * sn[1] * sn[0] - sn[2] * cr[0]; R[0][2] = cr[2] * sn[1] * cr[0] + sn[2] * sn[0];
        R[1][0] = sn[2] * cr[1]; R[1][1] = sn[2] * sn[1] * sn[0] + cr[2] * cr[0]; R[1][2] = sn[2] * sn[1] * cr[0] - cr[2] * sn[0];
        R[2][0] = -sn[1]; R[2][1] = cr[1] * sn[0]; R[2][2] = cr[1] * cr[0];
        for (i = 0; i < part->count; ++i) {
            const HudVertex *q = &m->verts[part->first + i];
            float lx = (q->x - rig->rest[b][0]) * sx[0], ly = (q->y - rig->rest[b][1]) * sx[1];
            float x = tr[0] + R[0][0] * lx + R[0][1] * ly, y = tr[1] + R[1][0] * lx + R[1][1] * ly;
            v[i].u = q->u * (float)t->width;
            v[i].v = q->v * (float)t->height;
            v[i].x = cx + x * scale;
            v[i].y = cy - y * scale;
            v[i].z = 0.0f;
        }
        sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, (int)part->count, 0, v);
    }
}

static void draw_rank(void) {
    const float cx = SCR_W * 0.5f, cy = SCR_H * 0.5f, scale = HUD_SCALE;
    if (rk.state == 0 || rk.shown < 1 || rk.shown > 7) return;
    {
        /* Its alpha (PS2 0x80 opaque) and colour (0x80 the texture's own; a flash above it adds the rest). */
        unsigned int a = (unsigned int)(rk.alpha * 2.0f > 255.0f ? 255.0f : rk.alpha * 2.0f);
        draw_rank_model(rk.shown, cx, cy, scale, a << 24 | 0x00ffffffu);
        if (rk.flash > 0x80) {
            unsigned int extra = (unsigned int)((rk.flash - 0x80) * 2 > 255 ? 255 : (rk.flash - 0x80) * 2);
            sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xffffffffu);
            draw_rank_model(rk.shown, cx, cy, scale, (extra * a / 255u) << 24 | 0x00ffffffu);
            sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
        }
        sceGuColor(0xffffffffu);
    }
    if (rk.state == 1 && rk.bar) {
        float w = (float)(int)(rk.prev_gauge / 700.0f * 64.0f), x0 = cx + (520.0f - 320.0f) * scale, y0 = cy - (224.0f - 47.0f) * scale;
        unsigned int c = 0xff0000ffu | (unsigned int)rk.pulse << 8 | (rk.prev_gauge / 700.0f < 0.45f ? 0u : 0x32u << 16);
        sceGuDisable(GU_TEXTURE_2D);
        rect(x0, y0, x0 + w * scale, y0 + 2.0f * scale, c, c);
        sceGuEnable(GU_TEXTURE_2D);
    }
}

/* A mesh from the game's cockpit, scaled to sit in a box of the small screen. */
static void draw_fitted(int mesh, float x, float y, float size) {
    const HudMesh *m = &hud_meshes[mesh];
    float x0 = 1.0e9f, x1 = -1.0e9f, y0 = 1.0e9f, y1 = -1.0e9f, scale;
    unsigned int i;
    for (i = 0; i < m->vert_count; ++i) {
        const HudVertex *s = &m->verts[i];
        if (s->x < x0) x0 = s->x;
        if (s->x > x1) x1 = s->x;
        if (s->y < y0) y0 = s->y;
        if (s->y > y1) y1 = s->y;
    }
    scale = size / (x1 - x0 > y1 - y0 ? x1 - x0 : y1 - y0);
    draw_mesh(mesh, x + size * 0.5f - (x0 + x1) * 0.5f * scale, y + size * 0.5f + (y0 + y1) * 0.5f * scale, scale);
}

/* Remap a cockpit part into PSP pixels. GU memory is the frame's display-list
 * arena, never a heap allocation. The frame and runes retain the disc UVs. */
static void art_box(int mesh, int part, float x, float y, float w, float h) {
    const HudMesh *m = &hud_meshes[mesh];
    const HudTexture *t = &hud_textures[m->texture];
    unsigned int first = part < 0 ? 0 : m->parts[part].first;
    unsigned int count = part < 0 ? m->vert_count : m->parts[part].count;
    float x0=1e9f, x1=-1e9f, y0=1e9f, y1=-1e9f;
    unsigned int i;
    HudDrawVertex *v = sceGuGetMemory(sizeof(*v)*count);
    for(i=first;i<first+count;++i) {
        const HudVertex *a=&m->verts[i];
        if(a->x<x0)x0=a->x;
        if(a->x>x1)x1=a->x;
        if(a->y<y0)y0=a->y;
        if(a->y>y1)y1=a->y;
    }
    for(i=0;i<count;++i) {
        const HudVertex *a=&m->verts[first+i];
        v[i].u=a->u*t->width; v[i].v=a->v*t->height;
        if(mesh==HUD_BAR_FRAME) {
            float q=a->x-x0, span=x1-x0;
            /* Keep the two end ornaments at 22px as the middle grows. */
            if(q<50.771f) v[i].x=x+q/50.771f*22;
            else if(q>span-56.533f) v[i].x=x+w-22+(q-span+56.533f)/56.533f*22;
            else v[i].x=x+22+(q-50.771f)/(span-107.304f)*(w-44);
        } else v[i].x=x+(a->x-x0)/(x1-x0)*w;
        v[i].y=y+(y1-a->y)/(y1-y0)*h; v[i].z=0;
    }
    sceGuTexImage(0,t->width,t->height,t->width,t->rgba);
    sceGuDrawArray(GU_TRIANGLES,GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_2D,count,0,v);
}

static float fraction(float hp, float maximum) {
    float f=maximum>0 ? hp/maximum : 0;
    return f<0?0:f>1?1:f;
}

typedef struct { float value, previous, hold; } DamageTrail;
static float trail_step(DamageTrail *t, float hp, float dt) {
    if(hp<t->previous) t->hold=0.35f;
    if(hp>t->value) t->value=hp;
    if(t->hold>0) t->hold-=dt;
    else if(t->value>hp) { t->value-=dt*0.65f; if(t->value<hp)t->value=hp; }
    t->previous=hp;
    return t->value;
}

typedef struct { float u,v; unsigned int color; float x,y,z; } RuneVertex;

/* One textured draw for the entire rune row, including partial fill. Each
 * source part is a textured quad; cache its four UV bounds once. */
static void draw_runes(const Player *p) {
    static float uv[10][4];
    static int ready;
    const HudMesh *m=&hud_meshes[HUD_GEMS];
    const HudTexture *t=&hud_textures[m->texture];
    RuneVertex *v=sceGuGetMemory(sizeof(*v)*120);
    int k, n=0, count=(int)p->dt_max;
    if(count<0)count=0;
    if(count>10)count=10;
    if(!ready) {
        for(k=0;k<10;++k) {
            unsigned int j;
            uv[k][0]=uv[k][2]=1e9f; uv[k][1]=uv[k][3]=-1e9f;
            for(j=0;j<m->parts[k+1].count;++j) {
                const HudVertex *a=&m->verts[m->parts[k+1].first+j];
                if(a->u<uv[k][0])uv[k][0]=a->u;
                if(a->u>uv[k][1])uv[k][1]=a->u;
                if(a->v<uv[k][2])uv[k][2]=a->v;
                if(a->v>uv[k][3])uv[k][3]=a->v;
            }
        }
        ready=1;
    }
    for(k=0;k<count;++k) {
        float fill=fraction(p->dt_energy-k,1), x=BAR_FILL_LEFT+2+k*RUNE_PITCH;
        int half;
        for(half=0;half<2;++half) {
            float left=half?fill:0, right=half?1:fill;
            unsigned int color=half?0xff403840u:p->devil?0xffffb8ffu:0xffff70d0u;
            static const int corner[6][2]={{0,0},{1,0},{0,1},{0,1},{1,0},{1,1}};
            int j;
            if(right<=left)continue;
            for(j=0;j<6;++j) {
                float q=corner[j][0]?right:left;
                v[n].u=(uv[k][0]+(uv[k][1]-uv[k][0])*q)*t->width;
                v[n].v=uv[k][corner[j][1]?3:2]*t->height;
                v[n].color=color; v[n].x=x+q*RUNE_SIZE;
                v[n].y=RUNE_TOP+corner[j][1]*RUNE_SIZE; v[n].z=0; ++n;
            }
        }
    }
    sceGuTexImage(0,t->width,t->height,t->width,t->rgba);
    sceGuDrawArray(GU_TRIANGLES,GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_2D,n,0,v);
}

typedef struct { unsigned int color; float x, y, z; } BarVertex;

/* A flat rectangle, or with two colours a vertical gradient (top, bottom). */
static void rect(float x0, float y0, float x1, float y1, unsigned int top, unsigned int bottom) {
    BarVertex *v = sceGuGetMemory(sizeof(BarVertex) * 6);
    v[0].color = top; v[0].x = x0; v[0].y = y0;
    v[1].color = top; v[1].x = x1; v[1].y = y0;
    v[2].color = bottom; v[2].x = x1; v[2].y = y1;
    v[3].color = top; v[3].x = x0; v[3].y = y0;
    v[4].color = bottom; v[4].x = x1; v[4].y = y1;
    v[5].color = bottom; v[5].x = x0; v[5].y = y1;
    v[0].z = v[1].z = v[2].z = v[3].z = v[4].z = v[5].z = 0.0f;
    sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 6, 0, v);
}

static void begin(void) {
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuColor(0xffffffffu);
}

static void end(void) {
    sceGuDisable(GU_BLEND);
}

void hud_draw(const Player *player) {
    /* By colour: the styles' order in the pack isn't confirmed from the code. */
    static const int emblems[STYLE_COUNT] = {
        [STYLE_TRICKSTER] = HUD_STYLE_GOLD, [STYLE_SWORDMASTER] = HUD_STYLE_RED,
        [STYLE_GUNSLINGER] = HUD_STYLE_BLUE, [STYLE_ROYALGUARD] = HUD_STYLE_GREEN,
        /* Their own emblems aren't picked out of the pack yet. */
        [STYLE_QUICKSILVER] = HUD_STYLE_BLUE, [STYLE_DOPPELGANGER] = HUD_STYLE_RED,
    };
    static const int melee[5] = {HUD_MELEE_REBELLION, HUD_MELEE_CERBERUS, HUD_MELEE_AGNI, HUD_MELEE_NEVAN, HUD_MELEE_BEOWULF};
    static const int guns[5] = {HUD_GUN_EBONY_IVORY, HUD_GUN_SHOTGUN, HUD_GUN_ARTEMIS, HUD_GUN_SPIRAL, HUD_GUN_KALINA};
    /* Weapon icons show when switched, then fade. */
    static int last_melee = -1, last_gun = -1;
    static float melee_time, gun_time;
    static DamageTrail trail = {1,1,0};
    static unsigned int last_us;
    unsigned int now = sceKernelGetSystemTimeLow();
    float dt = (float)(now - last_us) / 1000000.0f, health = fraction(player->health, player->health_max), width = BAR_WIDTH * player->health_max / PLAYER_HEALTH_MAX, tail;
    last_us = now;
    if (dt > 0.1f) dt = 0.1f;
    if (health < 0.0f) health = 0.0f;
    if (player->melee_weapon != last_melee) {
        if (last_melee >= 0) melee_time = WEAPON_SHOW_SECONDS;
        last_melee = player->melee_weapon;
    }
    if (player->gun_weapon != last_gun) {
        if (last_gun >= 0) gun_time = WEAPON_SHOW_SECONDS;
        last_gun = player->gun_weapon;
    }
    tail = trail_step(&trail, health, dt);

    begin();
    sceGuDisable(GU_TEXTURE_2D);
    {
        /* Vitality is green and anchored at the style emblem on the left: it empties toward the emblem, and
         * what he has lost shows dark red behind it (as on the PS2). The damage just taken lingers brighter. */
        float x0 = BAR_FILL_LEFT, span = BAR_LEFT + width - BAR_FILL_LEFT;
        rect(x0, BAR_TOP, x0+span, BAR_TOP+BAR_HEIGHT, 0xff141470u, 0xff080834u);
        rect(x0, BAR_TOP, x0+span*tail, BAR_TOP+BAR_HEIGHT, 0xff3838d8u, 0xff181870u);
        rect(x0, BAR_TOP, x0+span*health, BAR_TOP+BAR_HEIGHT, 0xff60f078u, 0xff107018u);
    }
    sceGuEnable(GU_TEXTURE_2D);
    art_box(HUD_BAR_FRAME,-1,BAR_LEFT-22,BAR_TOP-5,width+44,18);
    /* The current style's emblem sits in the frame's left ornament, part of the gauge. */
    draw_fitted(emblems[player->style], EMBLEM_X, EMBLEM_Y, EMBLEM_SIZE);
    draw_runes(player);
    sceGuEnable(GU_TEXTURE_2D);
    draw_rank();
    if (gun_time > 0.0f) {
        float a = gun_time < WEAPON_FADE_SECONDS ? gun_time / WEAPON_FADE_SECONDS : 1.0f;
        sceGuColor(((unsigned int)(a * 255.0f) << 24) | 0x00ffffffu);
        draw_fitted(guns[player->gun_weapon - 5], 8.0f, SCR_H - WEAPON_SIZE - 6.0f, WEAPON_SIZE);
        gun_time -= dt;
    }
    if (melee_time > 0.0f) {
        float a = melee_time < WEAPON_FADE_SECONDS ? melee_time / WEAPON_FADE_SECONDS : 1.0f;
        sceGuColor(((unsigned int)(a * 255.0f) << 24) | 0x00ffffffu);
        draw_fitted(melee[player->melee_weapon], SCR_W - WEAPON_SIZE - 8.0f, SCR_H - WEAPON_SIZE - 6.0f, WEAPON_SIZE);
        melee_time -= dt;
    }
    sceGuColor(0xffffffffu);
    end();
}

/* The counter (FUN_00313a40): id100.pac's ORBS mesh, parts 3-5 (the ones at part 3, rightmost), each a 24x40 texel
 * cell of its texture moved to the digit's corner from 0x5f5b50 (FUN_001a3ab0); unused places hidden (FUN_001a2090).
 * Placed by the PCSX2 capture of the ending street (analysis/ref/credits): the ones' right edge at 409 of 480, the
 * glyphs 7-21 high. */
void hud_draw_kills(int count) {
    static const unsigned char corner[10][2] = {{0,0},{24,0},{48,0},{72,0},{96,0},{0,40},{24,40},{48,40},{72,40},{96,40}};
    const HudTexture *t = &hud_textures[hud_meshes[HUD_ORBS].texture];
    const float w = 9.5f, h = 16.0f, right = 409.5f, top = 6.0f;
    int places = count < 10 ? 1 : count < 100 ? 2 : 3, i;
    if (count > 999) count = 999;
    if (count < 0) count = 0;
    begin();
    sceGuTexImage(0, t->width, t->height, t->width, t->rgba);
    sceGuTexFlush();
    for (i = 0; i < places; ++i, count /= 10) {
        HudDrawVertex *v = sceGuGetMemory(sizeof(HudDrawVertex) * 2);
        int d = count % 10;
        v[0].u = corner[d][0]; v[0].v = corner[d][1];
        v[0].x = right - (i + 1) * w; v[0].y = top; v[0].z = 0.0f;
        v[1].u = corner[d][0] + 24.0f; v[1].v = corner[d][1] + 40.0f;
        v[1].x = right - i * w; v[1].y = top + h; v[1].z = 0.0f;
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
    }
    end();
}

void hud_draw_boss(const char *name, float health, float maximum) {
    static char last_name[64];
    static DamageTrail trail;
    static unsigned int last_us;
    unsigned int now=sceKernelGetSystemTimeLow();
    float dt=(float)(now-last_us)/1000000.0f, hp=fraction(health,maximum), tail;
    last_us=now;
    if(!name || health<=0 || maximum<=0) { last_name[0]=0; return; }
    if(dt>0.1f)dt=0.1f;
    if(strcmp(last_name,name)) {
        strncpy(last_name,name,sizeof(last_name)-1); last_name[sizeof(last_name)-1]=0;
        trail.value=trail.previous=hp; trail.hold=0;
    }
    tail=trail_step(&trail,hp,dt);
    begin();
    sceGuDisable(GU_TEXTURE_2D);
    rect(69,253,411,260,0xff201018u,0xff100810u);
    /* Orange, emptying toward the left end; the damage just dealt lingers as a dim chunk. */
    rect(69,253,69+342*tail,260,0xff2c5888u,0xff102438u);
    rect(69,253,69+342*hp,260,0xff30b0ffu,0xff0850c8u);
    sceGuEnable(GU_TEXTURE_2D);
    art_box(HUD_BAR_FRAME,-1,47,248,386,19);
    if(menu_loaded()) {
        float size=14, width=menu_font_width(size,name);
        if(width>340)size*=340/width;
        menu_font_draw((SCR_W-menu_font_width(size,name))*0.5f+1,233, size,name,0xff000000u);
        menu_font_draw((SCR_W-menu_font_width(size,name))*0.5f,232, size,name,0xffddddeeu);
    }
    end();
}

float hud_reticle_scale(float distance) {
    if (distance < 300.0f) return 1.0f;
    if (distance > 1000.0f) return 0.5f;
    return ((700.0f - (distance - 300.0f)) / 700.0f + 1.0f) * 0.5f;
}

void hud_draw_reticle(float x, float y, float scale) {
    begin();
    draw_mesh(HUD_RETICLE, x, y, HUD_SCALE * scale);
    end();
}
