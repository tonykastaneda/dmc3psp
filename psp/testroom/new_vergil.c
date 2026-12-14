/* Vergil mode's Vergil: the SE's playable CPlNewVergil (FUN_00204210(3), vtable 0x615e70), on his own data
 * (tools/prepare_new_vergil.py: pl019's scripts, caps and config, his command table 0x5e24c0, his records 0x593af0[3];
 * his motions NVERGIL.BIN). The engine is vergil_player.c's (the scripts' events, caps, blows, turns, root motion, the
 * command walker FUN_002458f0); the handlers are FUN_0052a010's: each action's turn (config +0x2844 offset) and its
 * scripts in the order its steps play them (docs/VERGIL_MODE.md), with Rapid Slash's dash (FUN_0052b540), the
 * launcher's flight (FUN_0052bae0) and Judgement Cut's strike at the target (FUN_0052c4c0). */
#include "new_vergil.h"
#include "unlocks.h"

#include <math.h>
#include <string.h>

#include "combat.h"
#include "enemy.h"
#include "motion.h"
#include "nfx.h"
#include "skeleton.h"
#include "fx.h"

#pragma GCC diagnostic ignored "-Wunused-const-variable"
#pragma GCC diagnostic ignored "-Wunused-function"
typedef enum { EV_ACTIVE, EV_HIT, EV_GATE, EV_FLAG, EV_PLACE, EV_CAP, EV_ATTACK } NvEventKind;
#include "new_vergil_data.h"

#define PI 3.14159265f
#define DEG (PI / 180.0f)
#define SCRIPT_LAG 1.0f
#define STARTUP_FRAMES 1.0f
#define TURN_STEP (0xe39 / 65536.0f * 2.0f * PI)
#define BLOW_REACH 260.0f
#define CFG(off) nv_cfg[(off) / 4]
#define CFG9(off) nv_cfg9[(off) / 4]

static int script_of(int bank, int index) {
    int i;
    for (i = 0; i < NV_SCRIPT_COUNT; ++i)
        if (nv_scripts[i].bank == bank && nv_scripts[i].index == index) return i;
    return -1;
}

static int motions_ok;
int new_vergil_init(void) {
    motions_ok = motion_find("nv3-03") >= 0 && motion_find("nv0-00") >= 0;
    return motions_ok;
}

static float wrap_pi(float a) {
    while (a > PI) a -= 2.0f * PI;
    while (a < -PI) a += 2.0f * PI;
    return a;
}

/* The game's Mersenne draws (0x1e560b0) stand as a small generator of his own. */
static unsigned int draw(VergilPlayer *v) {
    v->rng = v->rng * 1103515245u + 12345u;
    return v->rng >> 1;
}

void new_vergil_reset(VergilPlayer *v) {
    unsigned int seed = v->rng ? v->rng : 0x13579bdu;
    int i;
    for (i = 0; i < VP_FX; ++i) if (v->fx[i]) nfx_kill(v->fx[i]);
    memset(v, 0, sizeof(*v));
    v->rng = seed;
    v->script = v->motion = v->fade_motion = v->place_motion = -1;
    v->place = 1;
}

/* ---- Effects (CEfcPub, FUN_002fbec0 -> FUN_00332240): ids 0x4b-0x51 start V0x2ff, 0x32e, -, 0x2fc, 0x2fd, 0x2fe,
 * 0x300 on the frame they're given; the handlers end them by setting the id's bit (0x1e58e30). bone: a body bone, or
 * -1 Yamato's frame (FUN_002e1e40(p, 0xe, 1)). */
static void bone_frame(const Pose *pose, const Player *p, int bone, float m[3][3], float at[3]) {
    float c = cosf(p->yaw), s = sinf(p->yaw), place[3] = {0.0f, 0.0f, 0.0f}, lp[3];
    int i, j, b = bone;
    if (bone < 0) { b = 9; place[0] = -7.5f; place[1] = -2.0f; }   /* nv_places[2]: drawn, on bone 9 */
    for (i = 0; i < 3; ++i) {
        lp[i] = pose->world_pos[b][i];
        for (j = 0; j < 3; ++j) lp[i] += pose->world_rot[b].m[i][j] * place[j];
    }
    for (j = 0; j < 3; ++j) {   /* turned by his yaw, as combat.c's caps are */
        float x = pose->world_rot[b].m[0][j], y = pose->world_rot[b].m[1][j], z = pose->world_rot[b].m[2][j];
        m[0][j] = c * x + s * z; m[1][j] = y; m[2][j] = -s * x + c * z;
    }
    at[0] = p->x + c * lp[0] + s * lp[2]; at[1] = p->y + lp[1]; at[2] = p->z - s * lp[0] + c * lp[2];
}

static int fx_v(int id) {
    switch (id) {
    case 0x4b: return 0x2ff;
    case 0x4c: return 0x32e;
    case 0x4e: return 0x2fc;
    case 0x4f: return 0x2fd;
    case 0x50: return 0x2fe;
    case 0x51: return 0x300;
    default: return 0;   /* 0x4d has no case */
    }
}

static void fx_start(VergilPlayer *v, const Player *p, const Pose *pose, int id, int bone) {
    float m[3][3], at[3];
    int i, vid = fx_v(id);
    if (!vid || !pose) return;
    for (i = 0; i < VP_FX && v->fx[i]; ++i) {}
    if (i == VP_FX) return;
    bone_frame(pose, p, bone, m, at);
    v->fx[i] = nfx_spawn(NFX_VERGIL, vid, at, p->yaw, 1);
    v->fx_id[i] = id;
    v->fx_bone[i] = bone;
    if (v->fx[i]) nfx_move_frame(v->fx[i], m, at);
}

static void fx_stop(VergilPlayer *v, int id) {
    int i;
    for (i = 0; i < VP_FX; ++i)
        if (v->fx[i] && v->fx_id[i] == id) { nfx_kill(v->fx[i]); v->fx[i] = 0; }
}

static void fx_follow(VergilPlayer *v, const Player *p, const Pose *pose) {
    int i;
    for (i = 0; i < VP_FX; ++i) {
        float m[3][3], at[3];
        if (!v->fx[i]) continue;
        if (!nfx_alive(v->fx[i])) { v->fx[i] = 0; continue; }
        if (!pose) continue;
        bone_frame(pose, p, v->fx_bone[i], m, at);
        nfx_move_frame(v->fx[i], m, at);
    }
}

/* V0x338 (bank 3, FUN_00208590) on the body's second bone, as he goes (turned half round as he comes back). */
static void fx_teleport(const Player *p, const Pose *pose, int back) {
    float m[3][3], at[3];
    int fx, i;
    if (!pose) return;
    bone_frame(pose, p, 1, m, at);
    if (back) for (i = 0; i < 3; ++i) { m[i][0] = -m[i][0]; m[i][2] = -m[i][2]; }   /* FUN_00105760(PI) first */
    fx = nfx_spawn(NFX_VERGIL, 0x338, at, back ? wrap_pi(p->yaw + PI) : p->yaw, 0);
    if (fx) nfx_move_frame(fx, m, at);
}

/* ---- Scripts (FUN_002500d0 / FUN_002506b0) ------------------------------------------------------------------- */
static void caps_clear(VergilPlayer *v) { v->cap_count = 0; v->record = 0; }

static void play(VergilPlayer *v, int bank, int index, float blend) {
    int s = script_of(bank, index), m = s >= 0 ? motion_find(nv_scripts[s].motion) : -1;
    const Motion *mo;
    if (m < 0) return;
    v->fade_motion = v->motion;   /* -1: from locomotion */
    v->fade_frame = v->frame;
    v->fade_frames = blend;
    v->fade_weight = blend > 0.0f ? 1.0f : 0.0f;
    v->script = s;
    v->motion = m;
    mo = motion_get(m);
    enemy_test_note("nv_play", bank * 100 + index, (float)v->action);
    v->frame = nv_scripts[s].start >= 0 ? (float)nv_scripts[s].start : mo->loop_start;
    v->age = 0.0f;
    v->next_event = 0;
    v->pending = 0;
    v->flag = 0;
    memset(v->gates, 0, sizeof(v->gates));
    caps_clear(v);
    motion_root(mo, v->frame, v->last_root);
}

static void cap_on(VergilPlayer *v, int cap, int frames) {
    int i;
    if (cap >= NV_CAP_COUNT || nv_caps[cap].kind != 1) return;
    for (i = 0; i < v->cap_count && v->cap_on[i] != cap; ++i) {}
    if (i == v->cap_count) { if (v->cap_count >= 8) return; ++v->cap_count; }
    v->cap_on[i] = (unsigned char)cap;
    v->cap_left[i] = frames >= 255 ? -1.0f : (float)frames;
    ++v->blows;   /* a new activation hits again */
}

/* How far in front his caps on now reach (combat.c caps_reach), 0 if none. */
static float caps_reach(const VergilPlayer *v, const Pose *pose) {
    float best = 0.0f;
    int i;
    for (i = 0; pose && i < v->cap_count; ++i) {
        const NvCap *k = &nv_caps[v->cap_on[i]];
        float m[3], d;
        int j;
        for (j = 0; j < 3; ++j)
            m[j] = pose->world_rot[k->bone].m[j][0] * k->x + pose->world_rot[k->bone].m[j][1] * k->y +
                   pose->world_rot[k->bone].m[j][2] * k->z + pose->world_pos[k->bone][j];
        d = sqrtf(m[0] * m[0] + m[2] * m[2]) + k->radius;
        if (d > best) best = d;
    }
    return best;
}

/* A cap activation is a blow: each enemy in front within the reach takes the script's record (ops 6 / 7 of bank 31,
 * 0x593af0[1]'s table), as Dante's blows reach the enemies without hurt caps; his Legions through arkham_boss_strike
 * (main.c's breakable_hit, combat_hit_fn). */
static void blow(VergilPlayer *v, const Player *p, const Pose *pose) {
    int bank = v->script >= 0 ? nv_scripts[v->script].bank : -1, i;
    float reach = caps_reach(v, pose);
    const NvRecord *r = NULL;
    HitKind kind = p->on_ground ? HIT_LIGHT : HIT_AIR;
    if (bank >= 0 && bank < 34 && v->record >= 0 && v->record < nv_record_banks[bank][1])
        r = &nv_records[nv_record_banks[bank][0] + v->record];
    if (reach < BLOW_REACH) reach = BLOW_REACH;
    if (combat_hit_fn) combat_hit_fn(p, reach, kind);
    enemy_set_hit_weapon(0);
    for (i = 0; i < ENEMY_MAX; ++i) {
        float e[3], dx, dz, dist, facing, dy;
        enemy_select(i);
        if (!enemy_active()) continue;
        enemy_position(e);
        dx = e[0] - p->x; dz = e[2] - p->z;
        dist = sqrtf(dx * dx + dz * dz);
        facing = dist > 1.0f ? (dx * sinf(p->yaw) + dz * cosf(p->yaw)) / dist : 1.0f;
        dy = e[1] - p->y;
        if (!(dist < reach && facing > 0.2f && dy > -150.0f && dy < 200.0f)) continue;
        if (r) {
            enemy_melee_damage = difficulty_blow(r->damage);
            enemy_melee_critical = r->critical;
            enemy_melee_element = r->element;
            enemy_melee_projectile = r->projectile;
        }
        enemy_hit(kind, p->x, p->z);
        enemy_melee_damage = -1.0f;
        enemy_test_note("nv_blow", v->record, r ? r->damage : -1.0f);
    }
}

/* FUN_002506b0: the scripts one frame on; 4 when the motion has played out (its last wait is the motion's end). */
static int step(VergilPlayer *v, const Player *p, const Pose *pose, float frames) {
    const NvScript *sd;
    const Motion *m;
    int i, k, blows = v->blows;
    if (v->script < 0 || v->motion < 0) return 4;
    sd = &nv_scripts[v->script];
    m = motion_get(v->motion);
    if (v->age >= STARTUP_FRAMES) v->frame += frames;
    v->age += frames;
    v->flag = 0;
    while (v->next_event < sd->count && sd->events[v->next_event].frame + SCRIPT_LAG <= v->frame) {
        const NvEvent *e = &sd->events[v->next_event++];
        if (e->kind == EV_GATE) v->gates[e->a & 0x0F] = e->b;
        else if (e->kind == EV_FLAG) v->flag = e->a;
        else if (e->kind == EV_PLACE) v->place = e->a;
        else if (e->kind == EV_CAP) cap_on(v, e->a, e->b);
        else if (e->kind == EV_ATTACK) v->record = e->a;
    }
    if (v->blows != blows) blow(v, p, pose);
    for (k = 0, i = 0; i < v->cap_count; ++i) {
        if (v->cap_left[i] >= 0.0f && (v->cap_left[i] -= frames) <= 0.0f) continue;
        v->cap_on[k] = v->cap_on[i]; v->cap_left[k] = v->cap_left[i]; ++k;
    }
    v->cap_count = k;
    if (v->frame >= m->end_frame) { v->frame = m->end_frame; return 4; }
    return 0;
}

/* FUN_002e2d70(p, 3): the motion's root step this frame, in his facing. */
static void root_step(VergilPlayer *v, Player *p) {
    float r[3], dx, dz, s = sinf(p->yaw), c = cosf(p->yaw);
    if (v->motion < 0) return;
    motion_root(motion_get(v->motion), v->frame, r);
    dx = r[0] - v->last_root[0]; dz = r[2] - v->last_root[2];
    memcpy(v->last_root, r, sizeof(r));
    if (dx * dx + dz * dz > 400.0f * 400.0f) return;   /* a loop back */
    p->x += c * dx + s * dz;
    p->z += -s * dx + c * dz;
}

/* FUN_002e3150(frames, p, 0xe39, 0, 0): the way to turn as a move starts. Locked on: toward the target (but not with
 * the stick at rest and the target beyond chunk 9's +0xdc, 500); else the stick's way, or with it at rest toward the
 * target (+0x3ba2). */
static void turn_start(VergilPlayer *v, const Player *p, const PlayerInput *in, float frames) {
    float sx = in->stick_x, sy = in->stick_y, to = p->yaw;
    int pushed = sx * sx + sy * sy > 0.25f;
    float tx = p->target_x - p->x, tz = p->target_z - p->z;
    if (p->locked_on && p->has_target) {
        if (pushed || tx * tx + tz * tz <= 500.0f * 500.0f) to = atan2f(tx, tz);
    } else if (pushed) {
        float fx = sinf(p->camera_yaw), fz = cosf(p->camera_yaw), rx = -cosf(p->camera_yaw), rz = sinf(p->camera_yaw);
        to = atan2f(fx * sy + rx * sx, fz * sy + rz * sx);
    } else if (p->has_target) {
        to = atan2f(tx, tz);
    }
    v->turn_to = to;
    v->turn_left = frames;
}

/* FUN_002e34a0: while the turn's frames last, 20 degrees a frame at most toward it. */
static void turn_step(VergilPlayer *v, Player *p, float frames) {
    float d, lim = TURN_STEP * frames;
    v->turn_left -= frames;
    if (v->turn_left < 0.0f) { v->turn_left = 0.0f; return; }
    d = wrap_pi(v->turn_to - p->yaw);
    p->yaw = wrap_pi(p->yaw + (d > lim ? lim : d < -lim ? -lim : d));
}

/* FUN_0021d280: back to the base states (idle, or the fall in the air). */
static void finish(VergilPlayer *v) {
    if (v->action) enemy_test_note("nv_end", v->action, v->frame);
    v->fade_motion = v->motion;
    v->fade_frame = v->frame;
    v->fade_frames = 10.0f;   /* back to locomotion: player.c's blends (combat.c's FADE_SECONDS, 6 frames) */
    v->fade_weight = 1.0f;
    v->action = 0;
    v->phase = 0;
    v->script = v->motion = -1;
    v->pending = 0;
    v->hidden = 0;
    v->place = 1;
    memset(v->gates, 0, sizeof(v->gates));
    caps_clear(v);
}

/* FUN_00242200: falling, and this step brings him within 10 cm of the floor: he's on it. */
static int landed(Player *p, float vy) {
    float floor_y = 0.0f;
    if (vy >= 0.0f) return 0;
    if (player_floor_fn && !player_floor_fn(p->x, p->y, p->z, 0.0f, &floor_y)) return 0;
    if (p->y + vy <= floor_y + 10.0f) { p->y = floor_y; return 1; }
    return 0;
}

static void start(VergilPlayer *v, Player *p, const PlayerInput *in, int action) {
    enemy_test_note("nv_action", action, p->yaw);
    v->action = action;
    v->phase = 0;
    v->pending = 0;
    (void)p; (void)in;
}

/* ---- The summoned swords (Square, actions 50-52 by level: FUN_00531e10): one sword (FUN_00546400, its model pl019 [25])
 * at the target, then the cooldown +0x7d24 = config +0xc4 / +0xc8 / +0xcc frames. The sword's flight and its record
 * aren't decoded: here it flies straight at 60 a frame for a second and lands a light blow of 30 [stand-ins]. */
#define SWORDS 6
int new_vergil_test_sword;   /* tests: "nvsword frame" */
typedef struct { int on; float pos[3], dir[3], life; } NvSword;
static NvSword swords[SWORDS];
static float sword_cooldown;
static void swords_fire(const Player *p) {
    int i;
    float from[3] = {p->x, p->y + 150.0f, p->z}, d[3], len;
    for (i = 0; i < SWORDS && swords[i].on; ++i) {}
    if (i == SWORDS) return;
    if (p->has_target) { d[0] = p->target_x - from[0]; d[1] = p->target_y + 90.0f - from[1]; d[2] = p->target_z - from[2]; }
    else { d[0] = sinf(p->yaw); d[1] = 0.0f; d[2] = cosf(p->yaw); }
    len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len < 1e-3f) return;
    swords[i].on = 1; swords[i].life = 60.0f;
    memcpy(swords[i].pos, from, sizeof from);
    swords[i].dir[0] = d[0] / len; swords[i].dir[1] = d[1] / len; swords[i].dir[2] = d[2] / len;
    sword_cooldown = CFG(0xc4);   /* level 1's (+0xc8 / +0xcc at 2 / 3) */
}
static void swords_update(const Player *p, float f) {
    int i, e;
    if (sword_cooldown > 0.0f) sword_cooldown -= f;
    for (i = 0; i < SWORDS; ++i) {
        NvSword *w = &swords[i];
        float tail[3];
        if (!w->on) continue;
        memcpy(tail, w->pos, sizeof tail);
        for (e = 0; e < 3; ++e) w->pos[e] += w->dir[e] * 60.0f * f;
        fx_projectile(tail, w->pos, 0xffffc080u);
        for (e = 0; e < ENEMY_MAX && w->on; ++e) {
            float at[3], dx, dy, dz;
            enemy_select(e);
            if (!enemy_active()) continue;
            enemy_position(at);
            dx = at[0] - w->pos[0]; dy = at[1] + 90.0f - w->pos[1]; dz = at[2] - w->pos[2];
            if (dx * dx + dy * dy + dz * dz < 90.0f * 90.0f) {
                enemy_melee_damage = difficulty_blow(30.0f);
                enemy_hit(HIT_LIGHT, p->x, p->z);
                enemy_melee_damage = -1.0f;
                fx_hit_spark(w->pos);
                w->on = 0;
            }
        }
        if ((w->life -= f) <= 0.0f) w->on = 0;
    }
}

/* FUN_0052a010's handlers as their scripts: the turn's config offset (-1 none), whether it's in the air (it holds
 * its height while it plays, the base fall after), and the scripts, played one after another as each ends. */
typedef struct { unsigned char action; short turn; unsigned char air; signed char chain[3][2]; } NvMove;
static const NvMove nv_moves[] = {
    {1, 0x0, 0, {{3, 3}, {-1, 0}}}, {2, 0x4, 0, {{3, 4}, {-1, 0}}}, {3, 0x8, 0, {{3, 5}, {3, 16}, {-1, 0}}},
    {7, 0x34, 0, {{3, 11}, {3, 16}, {-1, 0}}}, {8, 0x38, 0, {{3, 12}, {3, 16}, {-1, 0}}},
    {11, 0x40, 1, {{3, 6}, {-1, 0}}}, {12, -1, 1, {{3, 7}, {-1, 0}}},
    {20, 0x44, 0, {{4, 3}, {-1, 0}}}, {21, 0x48, 0, {{4, 4}, {-1, 0}}}, {22, 0x4c, 0, {{4, 5}, {-1, 0}}},
    {23, 0x50, 1, {{4, 20}, {4, 7}, {-1, 0}}}, {24, 0x50, 1, {{4, 6}, {4, 7}, {-1, 0}}}, {25, 0x68, 0, {{4, 11}, {-1, 0}}},
    {26, 0x6c, 0, {{4, 21}, {4, 22}, {4, 23}}}, {27, 0x6c, 0, {{4, 8}, {4, 9}, {4, 10}}},
    {30, 0x0, 0, {{5, 14}, {-1, 0}}}, {31, 0x0, 0, {{5, 3}, {-1, 0}}}, {32, 0x0, 0, {{5, 4}, {-1, 0}}}, {33, 0x0, 0, {{5, 5}, {-1, 0}}},
    {34, 0x78, 1, {{5, 20}, {-1, 0}}}, {35, 0x78, 1, {{5, 6}, {-1, 0}}}, {36, 0x198, 0, {{5, 7}, {-1, 0}}}, {37, -1, 1, {{5, 8}, {-1, 0}}},
    {38, 0x8c, 0, {{5, 9}, {5, 10}, {5, 11}}}, {39, 0x8c, 0, {{5, 9}, {5, 10}, {5, 11}}}, {40, 0xa8, 0, {{5, 12}, {-1, 0}}},
    {41, 0xc0, 0, {{5, 13}, {-1, 0}}},
    {70, 0x0, 0, {{7, 3}, {-1, 0}}}, {71, 0x0, 0, {{7, 4}, {-1, 0}}}, {72, 0x0, 0, {{7, 5}, {-1, 0}}}, {73, 0x78, 1, {{7, 6}, {-1, 0}}},
    {74, 0x1d8, 0, {{7, 7}, {-1, 0}}}, {75, -1, 1, {{7, 8}, {-1, 0}}}, {76, 0x0, 0, {{7, 9}, {-1, 0}}}, {77, 0x20c, 0, {{7, 10}, {7, 11}, {-1, 0}}},
    {90, 0x1e0, 0, {{8, 3}, {-1, 0}}}, {91, 0x1e4, 0, {{8, 4}, {-1, 0}}}, {92, 0x1e8, 0, {{8, 5}, {-1, 0}}}, {93, 0x1ec, 1, {{8, 6}, {8, 7}, {-1, 0}}},
    {94, 0x204, 0, {{8, 8}, {-1, 0}}}, {95, 0x208, 0, {{8, 9}, {-1, 0}}}, {96, 0x20c, 0, {{8, 10}, {8, 11}, {-1, 0}}},
};
static const NvMove *move_of(int action) {
    unsigned int i;
    for (i = 0; i < sizeof nv_moves / sizeof nv_moves[0]; ++i) if (nv_moves[i].action == action) return &nv_moves[i];
    return 0;
}

/* The blow Judgement Cut lands at the target, or ahead of him (the cut's own area, FUN_005596c0) [inferred: its
 * reach as the scripts' caps; its own collision isn't read]. */
static void strike_at(VergilPlayer *v, const Player *p, float x, float z) {
    Player at = *p;
    at.x = x - sinf(p->yaw) * 100.0f; at.z = z - cosf(p->yaw) * 100.0f;
    ++v->blows;
    blow(v, &at, NULL);
}

static void run_action(VergilPlayer *v, Player *p, const PlayerInput *in, const float self[4], const Pose *pose, float f) {
    int a = v->action;
    const NvMove *mv = move_of(a);
    (void)self;
    if (a == 100) {   /* the taunt (FUN_005316e0): 2:0 or 2:1 */
        if (v->phase == 0) { play(v, 2, (draw(v) & 1) ? 1 : 0, 5.0f); v->phase = 1; }
        else if (step(v, p, pose, f) == 4) finish(v); else root_step(v, p);
        return;
    }
    if (a == 101) {   /* Devil Trigger on: the base code's 0:50 */
        if (v->phase == 0) { play(v, 0, 50, 0.0f); v->phase = 1; }
        else if (step(v, p, pose, f) == 4) finish(v);
        return;
    }
    if (a == 4 || a == 5) {   /* Rapid Slash (FUN_0052b540): 3:8, the dash 3:9 (270 in 10 frames / 330 in 5), 3:10 */
        if (v->phase == 0) { turn_start(v, p, in, CFG(0xc)); play(v, 3, 8, 0.0f); v->phase = 1; }
        else if (v->phase == 1) {
            turn_step(v, p, f);
            if (step(v, p, pose, f) == 4) {
                play(v, 3, 9, 0.0f);
                v->tp_clock = a == 4 ? CFG(0x10) : CFG(0x1c);
                v->speed = (a == 4 ? CFG(0x14) : CFG(0x20)) / (v->tp_clock > 0.0f ? v->tp_clock : 1.0f);
                v->phase = 2;
            } else root_step(v, p);
        } else if (v->phase == 2) {
            step(v, p, pose, f);
            p->x += sinf(p->yaw) * v->speed * f; p->z += cosf(p->yaw) * v->speed * f;
            if ((v->tp_clock -= f) < 0.0f) { play(v, 3, 10, 0.0f); v->phase = 3; }
        } else if (step(v, p, pose, f) == 4) finish(v); else root_step(v, p);
        return;
    }
    if (a == 6) {   /* the launcher (FUN_0052bae0): 0:14 up at +0x2c (gravity +0x30), forward +0x28; on the floor 0:35 */
        if (v->phase == 0) {
            play(v, 0, 14, 0.0f);
            v->speed = CFG(0x28) * 0.25f; v->vy = CFG(0x2c); v->travel_yaw = p->yaw;
            p->on_ground = 0;
            v->phase = 1;
        } else if (v->phase == 1) {
            step(v, p, pose, f);
            if (v->vy < 0.0f && landed(p, v->vy * f)) { p->on_ground = 1; p->vy = 0.0f; play(v, 0, 35, 0.0f); v->phase = 2; }
            else {
                p->x += sinf(v->travel_yaw) * v->speed * f; p->z += cosf(v->travel_yaw) * v->speed * f;
                p->y += v->vy * f; v->vy += CFG(0x30) * f;
            }
        } else if (step(v, p, pose, f) == 4) finish(v); else root_step(v, p);
        return;
    }
    if (a == 9 || a == 10) {   /* Judgement Cut (FUN_0052c4c0): 3:13, 3:14 (its cut at the target), 3:15 */
        if (v->phase == 0) { turn_start(v, p, in, CFG(0x3c)); play(v, 3, 13, 0.0f); v->phase = 1; }
        else if (v->phase == 1) {
            turn_step(v, p, f);
            if (step(v, p, pose, f) == 4) { play(v, 3, 14, 0.0f); v->phase = 2; }
        } else if (v->phase == 2) {
            if (step(v, p, pose, f) == 4) {
                float x = p->has_target ? p->target_x : p->x + sinf(p->yaw) * 500.0f;
                float z = p->has_target ? p->target_z : p->z + cosf(p->yaw) * 500.0f;
                strike_at(v, p, x, z);
                nfx_spawn(NFX_VERGIL, 0x2fc, (float[3]){x, p->has_target ? p->target_y + 80.0f : p->y + 80.0f, z}, p->yaw, 0);
                play(v, 3, 15, 0.0f);
                v->phase = 3;
            }
        } else if (step(v, p, pose, f) == 4) finish(v);
        return;
    }
    if (a >= 60 && a <= 62) {   /* Dark Slayer (states 0x1b-0x1d, FUN_00226f80): 60 Air Trick, 61 Trick Up, 62 Trick Down */
        if (v->phase == 0) {
            float tx = p->target_x - p->x, tz = p->target_z - p->z, dist = sqrtf(tx * tx + tz * tz), horiz, vert, time;
            int target = p->locked_on && p->has_target;
            if (a == 60) {   /* to the target: its distance less +0x308 (at most +0x304), its height plus +0x310 (at most +0x30c) */
                horiz = target ? dist - CFG9(0x308) : 1.0f;
                if (horiz > CFG9(0x304)) horiz = CFG9(0x304);
                vert = target ? CFG9(0x310) + (p->target_y - p->y) : 0.0f;
                if (fabsf(vert) > CFG9(0x30c)) vert = vert > 0.0f ? CFG9(0x30c) : -CFG9(0x30c);
                time = CFG9(0x300);
                if (target) p->yaw = atan2f(tx, tz);
            } else if (a == 61) {   /* up: +0x31c, toward the target by +0x318 (no further than it) */
                horiz = target ? (dist < CFG9(0x318) ? dist : CFG9(0x318)) : 0.0f;
                vert = CFG9(0x31c); time = CFG9(0x314);
                if (target) p->yaw = atan2f(tx, tz);
            } else {   /* down: +0x324 along his way, +0x328 */
                horiz = CFG9(0x324); vert = CFG9(0x328); time = CFG9(0x320);
            }
            if (time < 1.0f) time = 1.0f;
            v->speed = horiz / time; v->vy = vert / time; v->tp_clock = time; v->travel_yaw = p->yaw;
            play(v, 6, p->on_ground ? 0 : 1, 0.0f);
            v->phase = 1;
        } else if (v->phase == 1) {
            if (step(v, p, pose, f) == 4) { v->hidden = 1; p->on_ground = 0; v->phase = 2; }
        } else if (v->phase == 2) {   /* unseen, his way at the speeds; at the time's end he shows again */
            float floor_y, before = p->y;
            p->x += sinf(v->travel_yaw) * v->speed * f; p->z += cosf(v->travel_yaw) * v->speed * f; p->y += v->vy * f;
            if (player_floor_fn && player_floor_fn(p->x, before + 100.0f, p->z, 0.0f, &floor_y) && p->y < floor_y) {
                p->y = floor_y;   /* the floor stops him (FUN_00242200); Trick Down ends there */
                if (a == 62) v->tp_clock = 0.0f;
            }
            p->vy = 0.0f;
            if ((v->tp_clock -= f) <= 0.0f) {
                v->hidden = 0;
                if (player_floor_fn && player_floor_fn(p->x, p->y + 100.0f, p->z, 0.0f, &floor_y) && p->y <= floor_y + 10.0f) {
                    p->y = floor_y; p->on_ground = 1; play(v, 0, 0x34, 0.0f); v->phase = 3;
                } else finish(v);   /* the air state: the base fall */
            }
        } else if (step(v, p, pose, f) == 4) finish(v);
        return;
    }
    if (!mv) { finish(v); return; }
    if (v->phase == 0) {
        if (mv->turn >= 0) turn_start(v, p, in, CFG(mv->turn));
        play(v, mv->chain[0][0], mv->chain[0][1], 0.0f);
        v->phase = 1;
        return;
    }
    turn_step(v, p, f);
    if (mv->air) p->vy = 0.0f;   /* his air moves hold him while they play (the base fall after) */
    if (step(v, p, pose, f) == 4) {
        int next = v->phase;   /* the chain's next script */
        if (next < 3 && mv->chain[next][0] >= 0) { play(v, mv->chain[next][0], mv->chain[next][1], 0.0f); v->phase = next + 1; }
        else finish(v);
    } else root_step(v, p);
}

/* ---- The command walker (FUN_002458f0 over 0x5b7160; combat.c walk_commands) -------------------------------- */
static const NvCommand *command_for(int action) {
    int i;
    for (i = 0; i < NV_COMMAND_COUNT; ++i) if (nv_commands[i].action == action) return &nv_commands[i];
    return NULL;
}

static int conditions(const VergilPlayer *v, const NvCommand *cmd) {
    int need = 0, have = 0, buffered = 0, i, afters = 0, after_ok = 0;
    for (i = 0; i < 5; ++i) {
        int g = cmd->gates[i], state;
        if (g == 0xFF) continue;
        state = v->gates[g & 0x0F];
        if (!(g & 0x80)) ++need;
        if (state) { have = (g & 0x80) ? 99 : have + 1; if (state == 1) buffered = 1; }
    }
    for (i = 0; i < 3; ++i) if (cmd->after[i]) { ++afters; if (cmd->after[i] == v->action) after_ok = 1; }
    if (have < need || (afters && !after_ok)) return 0;
    return buffered ? 1 : 2;
}

static int charged_tri;   /* Triangle held 90 frames and let go (the charge commands) */
static unsigned int read_inputs(const Player *p, const PlayerInput *in) {
    unsigned int bits = 0;
    int dir = 0;
    float len = sqrtf(in->stick_x * in->stick_x + in->stick_y * in->stick_y);
    if (p->locked_on && len >= 0.5f) {   /* forward / back against the target (the patterns' target sectors) */
        float fx = sinf(p->camera_yaw), fz = cosf(p->camera_yaw), rx = -cosf(p->camera_yaw), rz = sinf(p->camera_yaw);
        float mx = fx * in->stick_y + rx * in->stick_x, mz = fz * in->stick_y + rz * in->stick_x, ref = p->yaw, dot;
        if (p->has_target) ref = atan2f(p->target_x - p->x, p->target_z - p->z);
        dot = (mx * sinf(ref) + mz * cosf(ref)) / len;
        dir = dot > 0.6f ? 1 : dot < -0.6f ? -1 : 0;
    }
    if (in->melee) bits |= 1u << NI_TRI;
    if (in->gun) bits |= 1u << NI_SQ;
    if (in->style_action) bits |= 1u << NI_CIR;
    if (in->melee && in->lock_on && dir > 0) bits |= 1u << NI_LOCK_FWD_TRI;
    if (in->melee && in->lock_on && dir < 0) bits |= 1u << NI_LOCK_BACK_TRI;
    if (in->gun && in->lock_on && dir > 0) bits |= 1u << NI_LOCK_FWD_SQ;
    if (in->gun && in->lock_on && dir < 0) bits |= 1u << NI_LOCK_BACK_SQ;
    if (in->style_action && in->lock_on && dir > 0) bits |= 1u << NI_LOCK_FWD_CIR;
    if (in->style_action && in->lock_on && dir < 0) bits |= 1u << NI_LOCK_BACK_CIR;
    if (charged_tri) bits |= 1u << NI_CHARGE_TRI;
    return bits;
}

static int walk_commands(VergilPlayer *v, const Player *p, unsigned int bits) {
    const NvCommand *cur = v->action ? command_for(v->action) : NULL;
    int posture = p->on_ground ? 1 : 2, i;
    for (i = 0; i < NV_COMMAND_COUNT; ++i) {
        const NvCommand *cmd = &nv_commands[i];
        int pressed = (bits >> cmd->input) & 1u, ok;
        if (!(cmd->posture & posture)) continue;
        if (cmd->style != 0xFF && cmd->style != 2) continue;     /* Dark Slayer */
        if (cmd->weapon != 0xFF && cmd->weapon != v->weapon) continue;   /* his weapon's (the record's +0xb) */
        /* byte 1 (FUN_002458f0): the Devil Trigger form's moves (70-96) in Devil Trigger with +0x28b2 (his costumes 3
         * and 4), which then replace the usual ones; actions 50-62 (the swords, the tricks) run outside FUN_0052a010 */
        if (cmd->action >= 70 && cmd->action < 100 ? !(p->devil && v->dt_form) : (p->devil && v->dt_form && cmd->action < 50)) continue;
        if (cmd->action >= 50 && cmd->action < 60) continue;   /* the swords [not yet] */
        if (!pressed && v->pending != cmd->action) continue;
        if (!v->action) { if (cmd->flags & 0x100) return cmd->action; continue; }
        if (!cur) {   /* the taunt: no action of its own (+0x2998 = 0); its gates and the cancel flag */
            if ((cmd->flags & 0x200) && conditions(v, cmd) == 2) return cmd->action;
            continue;
        }
        if (!(cmd->flags & 0x200) || cmd->action == v->action) continue;
        if (!(cur->type == 2 || cur->type != cmd->type || cur->category < cmd->category ||
              ((cmd->flags & 0x100) && cur->category == 9))) continue;
        ok = conditions(v, cmd);
        if (ok == 2) return cmd->action;
        if (ok == 1 && !v->pending) v->pending = cmd->action;
    }
    return 0;
}

void new_vergil_force(VergilPlayer *v, Player *p, int action) {
    (void)p;
    finish(v);
    v->fade_weight = 0.0f;
    v->action = action;
    v->phase = 0;
    enemy_test_note("nv_force", action, 0.0f);
}

void new_vergil_update(VergilPlayer *v, Player *p, const PlayerInput *in, const float dante[4], const Pose *bones,
                          float dt) {
    float f = dt * MOTION_FPS;
    int act;
    if (!motions_ok) { p->attacking = 0; return; }
    if (in->next_melee) v->weapon = (v->weapon + 1) % 3;   /* L1: Yamato, Beowulf, Force Edge */
    if ((in->gun || new_vergil_test_sword) && sword_cooldown <= 0.0f && !v->hidden) swords_fire(p);
    new_vergil_test_sword = 0;   /* Square: a sword, whatever he's doing */
    swords_update(p, f);
    anim_vergil_weapon = v->weapon;
    charged_tri = 0;
    if (in->melee_held) v->hold_tri += f;
    else { if (v->hold_tri >= 90.0f) charged_tri = 1; v->hold_tri = 0.0f; }
    if (v->fade_weight > 0.0f) v->fade_weight -= v->fade_frames > 0.0f ? f / v->fade_frames : 1.0f;
    if (v->fade_weight < 0.0f) v->fade_weight = 0.0f;
    /* The base attack state's free cancels: gate 15 hands him back to the stick, gate 8 to a jump. */
    if (v->action && v->script >= 0) {
        int stick = in->stick_x * in->stick_x + in->stick_y * in->stick_y > 0.25f;
        if ((v->gates[15] == 2 && (stick || (in->jump && p->on_ground))) || (v->gates[8] == 2 && in->jump && p->on_ground)) {
            int i;
            for (i = 0; i < VP_FX; ++i) if (v->fx[i]) { nfx_kill(v->fx[i]); v->fx[i] = 0; }
            finish(v);
        }
    }
    act = walk_commands(v, p, read_inputs(p, in));
    if (act) {
        int i;
        for (i = 0; i < VP_FX; ++i) if (v->fx[i]) { nfx_kill(v->fx[i]); v->fx[i] = 0; }   /* the stop bits a new action sets */
        start(v, p, in, act);
    } else if (!v->action && in->taunt && p->on_ground && p->jump_motion < 0) {
        start(v, p, in, 100);
    } else if (!v->action && in->devil && !p->devil && p->dt_energy >= 3.0f && p->on_ground) {
        start(v, p, in, 101);
    }
    if (v->action) run_action(v, p, in, dante, bones, f);
    fx_follow(v, p, bones);
    p->attacking = v->action != 0;
    v->devil = p->devil;
    /* Yamato's own motion runs from each change of place (FUN_003d9580: +0x24ee against +0x24d2). */
    {
        int st = v->place >= 0 && v->place < 56 ? v->place : 1, mode = nv_places[st].mode;
        static const char *const names[] = {"vw-05", "vw-06", "vw-07", "vw-21", "vw-50"};
        int want = -1;
        if (mode == 6) want = 0; else if (mode == 7) want = 1; else if (mode == 8) want = 2;
        else if (mode == 22) want = 3; else if (mode == 51) want = 4;
        want = want >= 0 ? motion_find(names[want]) : -1;
        if (want != v->place_motion) { v->place_motion = want; v->place_frame = 0.0f; }
        else if (want >= 0 && v->place_frame < motion_get(want)->end_frame) v->place_frame += f;
    }
}

int new_vergil_hidden(const VergilPlayer *v) { return v->hidden; }

void new_vergil_pose(const VergilPlayer *v, const AnimState *anim, const Player *p, Pose *pose, float time) {
    anim_vergil = 2;
    if (v->action && v->motion >= 0)
        anim_pose_motion(anim, pose, v->motion, v->frame, v->fade_weight > 0.0f ? v->fade_motion : -1, v->fade_frame,
                         v->fade_weight);
    else if (v->fade_weight > 0.0f && v->fade_motion >= 0 && p->on_ground && p->jump_motion < 0)
        anim_pose_motion(anim, pose, -1, 0.0f, v->fade_motion, v->fade_frame, v->fade_weight);
    else
        anim_pose(anim, p, NULL, pose, time);
    anim_vergil = 0;
}

void new_vergil_sword(const VergilPlayer *v, VergilSwordPlace *out) {
    int st = v->place >= 0 && v->place < 56 ? v->place : 1;
    const NvPlace *pl = &nv_places[st];
    memset(out, 0, sizeof(*out));
    out->hidden = pl->mode == 255;
    out->devil = v->devil;
    out->bone = pl->bone;
    memcpy(out->pos, pl->pos, sizeof(out->pos));
    memcpy(out->rot, pl->rot, sizeof(out->rot));
    out->motion = v->place_motion;
    out->frame = v->place_frame;
    out->sheath_bone = pl->sheath_bone;
    memcpy(out->sheath_pos, pl->sheath_pos, sizeof(out->sheath_pos));
    memcpy(out->sheath_rot, pl->sheath_rot, sizeof(out->sheath_rot));
}
