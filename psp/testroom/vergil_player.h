#ifndef DMC3PSP_TESTROOM_VERGIL_PLAYER_H
#define DMC3PSP_TESTROOM_VERGIL_PLAYER_H

/* Mission 19's partner Vergil as the game has him: CPlVergil, the player factory's kind 1 (pl001), driven by Dante's
 * input a frame late. His own command table, action handlers, motion scripts, caps and attack records
 * (docs/VERGIL_PLAYER.md, tools/prepare_vergil_player.py); the base player code (player.c, skeleton.c with
 * anim_vergil) walks, runs and jumps him on his own motions. */

#include "player.h"
#include "skeleton.h"

#define VP_FX 4

typedef struct {
    int action, phase;            /* +0x2998, the handler's step +0x284c */
    int script, motion;           /* vp_scripts index, motion table index (-1 none) */
    float frame, age, last_root[3];
    int next_event, flag, place, pending;
    unsigned char gates[16];
    float turn_left, turn_to;     /* FUN_002e3150: +0x29d4 frames, +0x3ba4 */
    float speed, vy, travel_yaw;  /* the air slash's flight (+0x170, +0x64, +0x28de) */
    float tp_clock, tp_dir;       /* the teleport's +0x7e40 and +0x7e44 */
    int hidden;                   /* travelling unseen (+0xd6) */
    int fade_motion;
    float fade_frame, fade_weight, fade_frames;
    unsigned char cap_on[8];
    float cap_left[8];
    int cap_count, record, blows;
    int fx[VP_FX], fx_id[VP_FX], fx_bone[VP_FX];
    int place_motion;             /* Yamato's own motion for the place (vw-NN), -1 none */
    float place_frame;
    unsigned int rng;
    int devil;                    /* in Devil Trigger (+0x28a0: the DT pack's body, FUN_00322ea0) */
    int weapon, dt_form;          /* Vergil mode (new_vergil.c): his weapon (0-2); his costume's DT moves (+0x28b2) */
    float hold_tri;               /* Triangle held, frames (the charge commands) */
} VergilPlayer;

/* Where Yamato and its scabbard are (VpPlace, by the current placement state): bones, places, turns. */
typedef struct {
    int hidden, devil, bone, motion;   /* devil: his Devil Trigger body (pl014) */
    float frame, pos[3], rot[3];
    int sheath_bone;
    float sheath_pos[3], sheath_rot[3];
} VergilSwordPlace;

int vergil_player_init(void);   /* resolves his motions; 0 if they're missing */
void vergil_player_reset(VergilPlayer *v);
/* One frame: commands, the current action, its scripts, caps and effects. dante: Dante's x, y, z, yaw (the teleport's
 * ring is about him). bones: his pose last frame (model space), for the caps and effects. Sets p->attacking. */
void vergil_player_update(VergilPlayer *v, Player *p, const PlayerInput *in, const float dante[4], const Pose *bones,
                          float dt);
void vergil_player_pose(const VergilPlayer *v, const AnimState *anim, const Player *p, Pose *pose, float time);
void vergil_player_sword(const VergilPlayer *v, VergilSwordPlace *out);
int vergil_player_hidden(const VergilPlayer *v);
/* Tests: start an action now (1-14), whatever the input. */
void vergil_player_force(VergilPlayer *v, Player *p, int action);

#endif
