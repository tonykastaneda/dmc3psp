#ifndef DMC3PSP_TESTROOM_NEW_VERGIL_H
#define DMC3PSP_TESTROOM_NEW_VERGIL_H

/* Vergil mode's Vergil: CPlNewVergil (new_vergil.c), on vergil_player.h's state and sword types. */
#include "vergil_player.h"

int new_vergil_init(void);   /* after NVERGIL.BIN's motions are in (motion_load_file); 0 if they're missing */
void new_vergil_reset(VergilPlayer *v);
void new_vergil_update(VergilPlayer *v, Player *p, const PlayerInput *in, const float self[4], const Pose *bones, float dt);
void new_vergil_pose(const VergilPlayer *v, const AnimState *anim, const Player *p, Pose *pose, float time);
void new_vergil_sword(const VergilPlayer *v, VergilSwordPlace *out);
int new_vergil_hidden(const VergilPlayer *v);
extern int new_vergil_test_sword;   /* tests: a sword this frame */
void new_vergil_force(VergilPlayer *v, Player *p, int action);

#endif
