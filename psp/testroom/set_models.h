#ifndef DMC3PSP_TESTROOM_SET_MODELS_H
#define DMC3PSP_TESTROOM_SET_MODELS_H

/* Room set models the port draws itself, and the combo statues' effects (tools/prepare_set_models.py). */

/* A beam-puzzle crystal from room `room`'s own models: type 0 start, 1 end, 2 relay, 3 cover (secret_missions.c's),
 * at `at` facing yaw (radians). 0 if the room has no model for it (the caller's glow stands in). */
int setm_crystal_draw(int room, int type, const float at[3], float yaw);

/* Mission 16's hanging sphere (CStageSetHang / Hang2's EFM): its meshes from SETM_HANG_<room>.BIN (blob kept by the
 * caller; 0 forgets them), then its ball worn to stage 0-4 at ball, its chain up to anchor. 0 if none are loaded. */
int setm_hang_load(const unsigned char *blob, int size);
int setm_hang_draw(int stage, const float anchor[3], const float ball[3]);

/* The combat adjudicators (CStageSetCombo): a statue that wants one Devil Arm and a style rank. Hit with that weapon
 * it takes the blow (the blow's style points are the caller's to give); with another it turns the blow and gives its
 * hint. Its flames burn one a rank Dante holds; at its rank it's beaten and gives up its Blue Orb Fragment. */
void setm_combo_enter(int room);   /* after the stage loads and nfx_reset */
/* Each frame of play: its glow and flames; returns the fragment (item) won this frame, -1 beaten with none, 0. */
int setm_combo_update(float frames);
/* One of Dante's blows (combat_hit_fn) with his melee weapon (0-4): 0 missed, 1 taken, 2 the wrong weapon. */
int setm_combo_hit(float x, float y, float z, float yaw, float reach, int weapon);
int setm_combo_room_beaten(int room);   /* Mission 14: 237's opens door 0 */
void setm_combo_set_beaten(unsigned int bits);   /* the save's, by item */
unsigned int setm_combo_beaten_bits(void);

#endif
