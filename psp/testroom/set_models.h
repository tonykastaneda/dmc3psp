#ifndef DMC3PSP_TESTROOM_SET_MODELS_H
#define DMC3PSP_TESTROOM_SET_MODELS_H

/* Room set models the port draws itself, and the combo statues' effects (tools/prepare_set_models.py). */

/* A beam-puzzle crystal from room `room`'s own models: type 0 start, 1 end, 2 relay, 3 cover (secret_missions.c's),
 * at `at` facing yaw (radians). 0 if the room has no model for it (the caller's glow stands in). */
int setm_crystal_draw(int room, int type, const float at[3], float yaw);

/* The combo statues' effects in room `room` (CStageSetCombo FUN_00467500): V0x1e5 on joint 0 and the rank's flames,
 * G0x10e, tinted by the weapon's colour, from the room's pack. Call every frame the room is shown; started once,
 * again after nfx_reset. */
void setm_combo_fx(int room);

#endif
