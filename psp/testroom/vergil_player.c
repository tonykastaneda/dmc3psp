/* Mission 19's partner Vergil, CPlVergil (pl001): docs/VERGIL_PLAYER.md.
 *
 * The game makes him with the player factory (FUN_00204210 kind 1, constructor FUN_002058c0) when EventTbl19's op
 * 0x7e runs (FUN_0025e540), gives him Dante's session with Yamato alone and the style 2 (FUN_00321850), and replays
 * Dante's input into him a frame late. What he does with it is the base player code's (the command walker
 * FUN_002458f0 over his table at +0x2838 = 0x5b7160, the attack state, walking, running, jumping) and his own action
 * handlers, dispatched by +0x2998 (FUN_00323410):
 *   1 / 10  31:3                           (FUN_003236b0)    2 / 11  31:4                   (FUN_00323790)
 *   3 / 12  31:5 -> 31:8 at its end        (FUN_00323870)    4       31:6 -> 31:8           (FUN_00323a30)
 *   5       31:7 -> 31:8                   (FUN_00323bf0)    6       31:19 -> 31:20 -> 31:21 (FUN_00323db0)
 *   7       31:6 -> 31:7 at its flag -> 31:8 (FUN_00323fe0)  8       31:44, the flight, 31:45 (FUN_00324240)
 *   9       31:30, unseen to the ring about Dante, 31:30     (FUN_003245f0)
 *   13 / 14 7:3 / 7:4 (Beowulf: never equipped by FUN_00321850; FUN_00324930 / 00324a80)
 *   the taunt 2:0 or 2:1 (vfunc +0x15c, FUN_00324bd0).
 * Each turns toward the stick or the target as it starts (FUN_002e3150: the config's frames, 20 degrees a frame;
 * FUN_002e34a0), moves by its motion's root (FUN_002e2d70), and its scripts run as Dante's do (window 0: the placement
 * and the one-shot flag; window 1: the gates; ops 6 / 7 the record; 0x10-0x1f the caps). */
#include "unlocks.h"
#include "vergil_player.h"

#include <math.h>
#include <string.h>

#include "arkham_boss.h"
#include "combat.h"
#include "enemy.h"
#include "motion.h"
#include "nfx.h"

typedef enum { EV_ACTIVE, EV_HIT, EV_GATE, EV_FLAG, EV_PLACE, EV_CAP, EV_ATTACK } VpEventKind;
#include "vergil_player_data.h"

#define PI 3.14159265f
#define DEG (PI / 180.0f)
#define SCRIPT_LAG 1.0f        /* as combat.c: an event is seen the frame after the one it names */
#define STARTUP_FRAMES 1.0f    /* and a new script counts from the frame after its request */
#define TURN_STEP (0xe39 / 65536.0f * 2.0f * PI)   /* FUN_002e3150's 0xe39: 20 degrees a frame */
#define BLOW_REACH 260.0f      /* the enemies without hurt caps of their own take a blow in front within this (combat.c) */

static int script_of(int bank, int index) {
    int i;
    for (i = 0; i < VP_SCRIPT_COUNT; ++i)
        if (vp_scripts[i].bank == bank && vp_scripts[i].index == index) return i;
    return -1;
}

static int motions_ok;
int vergil_player_init(void) {
    motions_ok = motion_find("vp31-03") >= 0 && motion_find("vp0-00") >= 0;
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

void vergil_player_reset(VergilPlayer *v) {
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
    if (bone < 0) { b = 9; place[0] = -7.5f; place[1] = -2.0f; }   /* vp_places[2]: drawn, on bone 9 */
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
    int s = script_of(bank, index), m = s >= 0 ? motion_find(vp_scripts[s].motion) : -1;
    const Motion *mo;
    if (m < 0) return;
    v->fade_motion = v->motion;   /* -1: from locomotion */
    v->fade_frame = v->frame;
    v->fade_frames = blend;
    v->fade_weight = blend > 0.0f ? 1.0f : 0.0f;
    v->script = s;
    v->motion = m;
    mo = motion_get(m);
    enemy_test_note("vp_play", bank * 100 + index, (float)v->action);
    v->frame = vp_scripts[s].start >= 0 ? (float)vp_scripts[s].start : mo->loop_start;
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
    if (cap >= VP_CAP_COUNT || vp_caps[cap].kind != 1) return;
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
        const VpCap *k = &vp_caps[v->cap_on[i]];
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
    int bank = v->script >= 0 ? vp_scripts[v->script].bank : -1, i;
    float reach = caps_reach(v, pose);
    const VpRecord *r = NULL;
    HitKind kind = p->on_ground ? HIT_LIGHT : HIT_AIR;
    if (bank >= 0 && bank < 32 && v->record >= 0 && v->record < vp_record_banks[bank][1])
        r = &vp_records[vp_record_banks[bank][0] + v->record];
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
        enemy_test_note("vp_blow", v->record, r ? r->damage : -1.0f);
    }
}

/* FUN_002506b0: the scripts one frame on; 4 when the motion has played out (its last wait is the motion's end). */
static int step(VergilPlayer *v, const Player *p, const Pose *pose, float frames) {
    const VpScript *sd;
    const Motion *m;
    int i, k, blows = v->blows;
    if (v->script < 0 || v->motion < 0) return 4;
    sd = &vp_scripts[v->script];
    m = motion_get(v->motion);
    if (v->age >= STARTUP_FRAMES) v->frame += frames;
    v->age += frames;
    v->flag = 0;
    while (v->next_event < sd->count && sd->events[v->next_event].frame + SCRIPT_LAG <= v->frame) {
        const VpEvent *e = &sd->events[v->next_event++];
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
    if (v->action) enemy_test_note("vp_end", v->action, v->frame);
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
    enemy_test_note("vp_action", action, p->yaw);
    v->action = action;
    v->phase = 0;
    v->pending = 0;
    (void)p; (void)in;
}

/* The handlers, one frame (FUN_00323410 -> FUN_003236b0 ...). */
static void run_action(VergilPlayer *v, Player *p, const PlayerInput *in, const float dante[4], const Pose *pose, float f) {
    int a = v->action;
    switch (a) {
    case 1: case 10: case 2: case 11:
        if (v->phase == 0) {
            turn_start(v, p, in, VP_CFG_COMBO_TURN);
            play(v, 31, a == 1 || a == 10 ? 3 : 4, 0.0f);
            v->phase = 1;
        } else if (v->phase == 1) {
            turn_step(v, p, f);
            if (step(v, p, pose, f) == 4) finish(v);
            else root_step(v, p);
        }
        break;
    case 3: case 12: case 4: case 5: {
        /* 3: 31:5 with 0x4e; 4: 31:6 with 0x4f; 5: 31:7 with 0x50; then 31:8 with 0x4b, each stopping the last. */
        int idx = a == 4 ? 6 : a == 5 ? 7 : 5, id = a == 4 ? 0x4f : a == 5 ? 0x50 : 0x4e;
        if (v->phase == 0) {
            turn_start(v, p, in, VP_CFG_COMBO_TURN);
            play(v, 31, idx, 0.0f);
            fx_start(v, p, pose, id, 0);
            v->phase = 1;
        } else if (v->phase == 1) {
            turn_step(v, p, f);
            if (step(v, p, pose, f) == 4) {
                play(v, 31, 8, 0.0f);
                fx_stop(v, id);
                fx_start(v, p, pose, 0x4b, -1);
                v->phase = 2;
            } else root_step(v, p);
        } else {
            if (step(v, p, pose, f) == 4) { fx_stop(v, 0x4b); finish(v); }
            else root_step(v, p);
        }
        break;
    }
    case 6:
        if (v->phase == 0) {
            turn_start(v, p, in, VP_CFG_COMBO_TURN);
            play(v, 31, 0x13, 0.0f);
            v->phase = 1;
        } else if (v->phase == 1) {
            turn_step(v, p, f);
            if (step(v, p, pose, f) == 4) { play(v, 31, 0x14, 0.0f); v->phase = 2; }
            else root_step(v, p);
        } else if (v->phase == 2) {
            if (step(v, p, pose, f) == 4) {
                play(v, 31, 0x15, 0.0f);
                fx_start(v, p, pose, 0x51, 0);
                fx_start(v, p, pose, 0x4c, -1);
                v->phase = 3;
            } else root_step(v, p);
        } else {
            if (step(v, p, pose, f) == 4) { fx_stop(v, 0x4c); fx_stop(v, 0x51); finish(v); }
            else root_step(v, p);
        }
        break;
    case 7:
        if (v->phase == 0) {
            turn_start(v, p, in, VP_CFG_COMBO_TURN);
            play(v, 31, 6, 0.0f);
            fx_start(v, p, pose, 0x4f, 0);
            v->phase = 1;
        } else if (v->phase == 1) {
            turn_step(v, p, f);
            step(v, p, pose, f);
            if (v->flag == 1) {
                play(v, 31, 7, 0.0f);
                fx_stop(v, 0x4f);
                fx_start(v, p, pose, 0x50, 0);
                v->phase = 2;
            } else root_step(v, p);
        } else if (v->phase == 2) {
            if (step(v, p, pose, f) == 4) {
                play(v, 31, 8, 0.0f);
                fx_stop(v, 0x50);
                fx_start(v, p, pose, 0x4b, -1);
                v->phase = 3;
            } else root_step(v, p);
        } else {
            if (step(v, p, pose, f) == 4) { fx_stop(v, 0x4b); finish(v); }
            else root_step(v, p);
        }
        break;
    case 8:
        if (v->phase == 0) {
            turn_start(v, p, in, VP_CFG_AIR_TURN);
            play(v, 31, 0x2c, 0.0f);
            v->phase = 1;
        } else if (v->phase == 1) {
            turn_step(v, p, f);
            step(v, p, pose, f);
            if (v->flag == 1) {
                /* 45 degrees down at 45 a frame (+0x554 / +0x558); locked on, at the target from his bone 2, the pitch
                 * held to 40-75 (+0x55c / +0x560; FUN_00131b50 makes the height a distance). */
                float pitch = VP_CFG_DIVE_ANGLE * DEG;
                if (p->locked_on && p->has_target && pose) {
                    float by = p->y + pose->world_pos[2][1], dx = p->target_x - p->x, dz = p->target_z - p->z;
                    pitch = atan2f(fabsf(p->target_y - by), sqrtf(dx * dx + dz * dz));
                    if (pitch < VP_CFG_DIVE_MIN * DEG) pitch = VP_CFG_DIVE_MIN * DEG;
                    else if (pitch > VP_CFG_DIVE_MAX * DEG) pitch = VP_CFG_DIVE_MAX * DEG;
                }
                v->speed = VP_CFG_DIVE_SPEED * cosf(pitch);
                v->vy = -VP_CFG_DIVE_SPEED * sinf(pitch);
                v->travel_yaw = p->yaw;
                v->phase = 2;   /* 0x4d: CEfcPub has no case for it */
            }
        } else if (v->phase == 2) {
            if (!landed(p, v->vy * f)) {   /* FUN_002e2560 */
                p->x += sinf(v->travel_yaw) * v->speed * f;
                p->z += cosf(v->travel_yaw) * v->speed * f;
                p->y += v->vy * f;
                step(v, p, pose, f);
            } else {
                p->on_ground = 1;
                p->vy = 0.0f;
                play(v, 31, 0x2d, 0.0f);
                v->phase = 3;
            }
        } else {
            if (step(v, p, pose, f) == 4) finish(v);
            else root_step(v, p);
        }
        break;
    case 9:
        if (v->phase == 0) {
            turn_start(v, p, in, VP_CFG_COMBO_TURN);
            play(v, 31, 0x1e, 0.0f);
            v->phase = 1;
        } else if (v->phase == 1) {
            if (step(v, p, pose, f) == 4) {
                v->phase = 2;
                v->tp_clock = 60.0f;
                fx_teleport(p, pose, 0);
                v->tp_dir = (float)(draw(v) % 3600u) * 0.1f * DEG;
            }
        } else if (v->phase == 2) {
            /* FUN_00324d50(50): to the ring about Dante (a partner's: (-200, 0, 0) turned by his facing and the draw),
             * 50 a frame, unseen; there within 50, or 60 frames on. */
            float a = dante[3] + v->tp_dir, to[3], d[3], len;
            to[0] = dante[0] + VP_TELEPORT_RING * cosf(a);
            to[1] = dante[1];
            to[2] = dante[2] - VP_TELEPORT_RING * sinf(a);
            d[0] = to[0] - p->x; d[1] = to[1] - p->y; d[2] = to[2] - p->z;
            len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            v->hidden = 1;
            if (len > 1e-3f) {
                float k = 50.0f * f / len;
                if (k > 1.0f) k = 1.0f;
                p->x += d[0] * k; p->y += d[1] * k; p->z += d[2] * k;
            }
            len = sqrtf((to[0] - p->x) * (to[0] - p->x) + (to[1] - p->y) * (to[1] - p->y) + (to[2] - p->z) * (to[2] - p->z));
            if (len < 50.0f || (v->tp_clock -= f) < 0.0f) {
                v->hidden = 0;
                p->yaw = dante[3];
                v->phase = 3;
                fx_teleport(p, pose, 1);
            }
        } else if (v->phase == 3) {
            v->phase = 4;
            play(v, 31, 0x1e, 0.0f);
            p->yaw = dante[3];
        } else {
            if (step(v, p, pose, f) == 4) finish(v);
            else root_step(v, p);
        }
        break;
    case 13: case 14:
        if (v->phase == 0) {
            turn_start(v, p, in, a == 13 ? VP_CFG_BEOWULF_TURN : VP_CFG_BEOWULF2_TURN);
            play(v, 7, a == 13 ? 3 : 4, a == 13 ? 3.0f : 0.0f);
            v->phase = 1;
        } else {
            turn_step(v, p, f);
            if (step(v, p, pose, f) == 4) finish(v);
            else root_step(v, p);
        }
        break;
    case 101:   /* Devil Trigger on: the base code's 0:50 (his file 0's 50, vp0-50), as Dante's (combat.c MOVE_DEVIL_ON) */
        if (v->phase == 0) { play(v, 0, 50, 0.0f); v->phase = 1; }
        else if (step(v, p, pose, f) == 4) finish(v);
        break;
    case 100:   /* the taunt (FUN_00324bd0): 2:0 or 2:1, a 5-frame blend */
        if (v->phase == 0) {
            play(v, 2, (draw(v) & 1) ? 1 : 0, 5.0f);
            v->phase = 1;
        } else {
            if (step(v, p, pose, f) == 4) finish(v);
            else root_step(v, p);
        }
        break;
    default:
        finish(v);
    }
}

/* ---- The command walker (FUN_002458f0 over 0x5b7160; combat.c walk_commands) -------------------------------- */
static const VpCommand *command_for(int action) {
    int i;
    for (i = 0; i < VP_COMMAND_COUNT; ++i) if (vp_commands[i].action == action) return &vp_commands[i];
    return NULL;
}

static int conditions(const VergilPlayer *v, const VpCommand *cmd) {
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
    if (in->melee) bits |= 1u << VI_TRI;
    if (in->gun) bits |= 1u << VI_SQ;
    if (in->style_action) bits |= 1u << VI_CIR;
    if (in->melee && in->lock_on && dir > 0) bits |= 1u << VI_LOCK_FWD_TRI;
    if (in->melee && in->lock_on && dir < 0) bits |= 1u << VI_LOCK_BACK_TRI;
    if (in->gun && in->lock_on && dir > 0) bits |= 1u << VI_LOCK_FWD_SQ;
    if (in->gun && in->lock_on && dir < 0) bits |= 1u << VI_LOCK_BACK_SQ;
    return bits;
}

static int walk_commands(VergilPlayer *v, const Player *p, unsigned int bits) {
    const VpCommand *cur = v->action ? command_for(v->action) : NULL;
    int posture = p->on_ground ? 1 : 2, i;
    for (i = 0; i < VP_COMMAND_COUNT; ++i) {
        const VpCommand *cmd = &vp_commands[i];
        int pressed = (bits >> cmd->input) & 1u, ok;
        if (!(cmd->posture & posture)) continue;
        if (cmd->style != 0xFF && cmd->style != 2) continue;     /* his style (+0x3c6c = 2, FUN_00321850) */
        if (cmd->weapon != 0xFF && cmd->weapon != 14) continue;  /* Yamato alone (+0x3d4f = 0xe) */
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

void vergil_player_force(VergilPlayer *v, Player *p, int action) {
    (void)p;
    finish(v);
    v->fade_weight = 0.0f;
    v->action = action;
    v->phase = 0;
    enemy_test_note("vp_force", action, 0.0f);
}

void vergil_player_update(VergilPlayer *v, Player *p, const PlayerInput *in, const float dante[4], const Pose *bones,
                          float dt) {
    float f = dt * MOTION_FPS;
    int act;
    if (!motions_ok) { p->attacking = 0; return; }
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
        int st = v->place >= 0 && v->place < 56 ? v->place : 1, mode = vp_places[st].mode;
        static const char *const names[] = {"vw-05", "vw-06", "vw-07", "vw-21", "vw-50"};
        int want = -1;
        if (mode == 6) want = 0; else if (mode == 7) want = 1; else if (mode == 8) want = 2;
        else if (mode == 22) want = 3; else if (mode == 51) want = 4;
        want = want >= 0 ? motion_find(names[want]) : -1;
        if (want != v->place_motion) { v->place_motion = want; v->place_frame = 0.0f; }
        else if (want >= 0 && v->place_frame < motion_get(want)->end_frame) v->place_frame += f;
    }
}

int vergil_player_hidden(const VergilPlayer *v) { return v->hidden; }

void vergil_player_pose(const VergilPlayer *v, const AnimState *anim, const Player *p, Pose *pose, float time) {
    anim_vergil = 1;
    if (v->action && v->motion >= 0)
        anim_pose_motion(anim, pose, v->motion, v->frame, v->fade_weight > 0.0f ? v->fade_motion : -1, v->fade_frame,
                         v->fade_weight);
    else if (v->fade_weight > 0.0f && v->fade_motion >= 0 && p->on_ground && p->jump_motion < 0)
        anim_pose_motion(anim, pose, -1, 0.0f, v->fade_motion, v->fade_frame, v->fade_weight);
    else
        anim_pose(anim, p, NULL, pose, time);
    anim_vergil = 0;
}

void vergil_player_sword(const VergilPlayer *v, VergilSwordPlace *out) {
    int st = v->place >= 0 && v->place < 56 ? v->place : 1;
    const VpPlace *pl = &vp_places[st];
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
