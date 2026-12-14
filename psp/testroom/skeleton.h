#ifndef DMC3PSP_TESTROOM_SKELETON_H
#define DMC3PSP_TESTROOM_SKELETON_H

#include "player.h"
#include "combat.h"

/* Dante's 24-bone skeleton (record indices from the MOD skeleton block). */
enum {
    BONE_ROOT = 0, BONE_HIPS = 1, BONE_SPINE0 = 2, BONE_SPINE1 = 3, BONE_CHEST = 4, BONE_NECK = 5,
    BONE_L_CLAVICLE = 6, BONE_L_UPPERARM = 7, BONE_L_FOREARM = 8, BONE_L_HAND = 9,
    BONE_R_CLAVICLE = 10, BONE_R_UPPERARM = 11, BONE_R_FOREARM = 12, BONE_R_HAND = 13,
    BONE_PELVIS = 14,
    BONE_L_THIGH = 15, BONE_L_SHIN = 16, BONE_L_FOOT = 17, BONE_L_TOE = 18,
    BONE_R_THIGH = 19, BONE_R_SHIN = 20, BONE_R_FOOT = 21, BONE_R_TOE = 22,
    BONE_HEAD = 23
};
/* Note: "left" is the bone on Dante's -X side; Dante faces +Z, so it is his
 * right-hand side anatomically. The names follow the data, not anatomy. */

typedef struct { float m[3][3]; } Mat3;

typedef struct {
    Mat3 local[32];        /* local rotation per bone (identity = rest pose) */
    float local_t[32][3];  /* offset from the parent (rest offset unless a motion overrides it) */
    Mat3 world_rot[32];    /* model-space rotation */
    float world_pos[32][3];/* model-space joint position */
    float root_offset[3];  /* extra translation of the hips (bob) */
} Pose;

void pose_identity(Pose *pose);
void pose_evaluate(Pose *pose);
/* Procedural placeholder pose (used while airborne until jump motions are mapped). */
void pose_procedural(Pose *pose, const Player *player, float time);

/* Motion-driven animation: idle/run blend on the ground, viewer mode for
 * browsing every MOT. */
typedef struct {
    float idle_frame, walk_frame, run_frame;
    float idle_root_step[2];   /* the battle idle's root step this frame (x, z in his facing; FUN_002e2d70) */
    float battle_frame;        /* the battle idle's own frame (wrapped at its length) */
    float stance_hold;         /* frames left before the idle sways again after the gun stance */
    float move_blend;      /* 0 = idle, 1 = moving */
    float run_blend;       /* 0 = walk, 1 = run */
    int was_running;
    int viewer;            /* motion viewer active */
    int viewer_motion;
    float viewer_frame;
    float idle_time;       /* frames stood still in the plain idle (FUN_002217a0's +0x2874, from 600) */
    int long_idle;         /* 2-03 playing */
    float long_frame;
} AnimState;

/* The melee weapon whose ready idle he stands in while a fight is on (FUN_0021d280: 3+w:0), or -1 out of one (the
 * plain 0:0). Set by main every frame. */
extern int anim_battle_weapon;
void anim_reset(AnimState *anim);
void anim_update(AnimState *anim, const Player *player, float dt);
void anim_pose(const AnimState *anim, const Player *player, const Combat *combat, Pose *pose, float time);
/* Mission 19's partner (CPlVergil): set while his anim_update / anim_pose run, they play his own motions. */
extern int anim_vergil;
extern int anim_vergil_weapon;
void anim_pose_motion(const AnimState *anim, Pose *pose, int m, float frame, int fade_m, float fade_frame, float w);

#endif
