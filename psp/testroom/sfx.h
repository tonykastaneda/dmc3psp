#ifndef DMC3PSP_TESTROOM_SFX_H
#define DMC3PSP_TESTROOM_SFX_H
#include "motion.h"

/* The game's sound effects (sfx.c, docs/MUSIC.md). Ids are the system bank's (the game's type 0). */
/* SFX_BANK_RESULT: the Mission Clear results' own (GDATA 219, the game's type 7 there: tick 0x1f, stamp 0x20, 0x21, 0x24). */
enum { SFX_BANK_SYS, SFX_BANK_DANTE, SFX_BANK_WEAPON0, SFX_BANK_RESULT = SFX_BANK_WEAPON0 + 10, SFX_BANKS };
int sfx_init(const char *game_dir);
void sfx_play(int id, float pan, float volume);   /* pan -1 left .. 1 right, added to its own */
void sfx_volume(float v);
void sfx_play_bank(int bank, int id, float pan, float volume);
/* Dante's motion sound events passed this frame: from < 0 when the motion just began. */
void sfx_motion(int motion, float from, float to);
/* The room's footstep bank (by room number, -1 none) and the material of the floor under Dante (0: no steps). */
void sfx_room(int room);
void sfx_floor(int material);
/* The room's bank (the game's type 8): the table's id, played with a bank (its program offset; the crest switch's 0x20). */
void sfx_play_room(int id, int bank, float pan, float volume);
/* Type 7: per-enemy program offsets and logical IDs shared by script and code events. */
void sfx_enemy_prepare(int bank);
void sfx_enemy_mission(void);
void sfx_enemy(int bank, int id);
/* Enemy sounds are placed as the game's are: the listener is the camera (each frame), the emitter the enemy whose
 * update is running (NULL: none, played centred at full volume). */
void sfx_listener(const float eye[3], const float target[3]);
void sfx_emitter(const float at[3]);
void sfx_enemy_motion(int track, int motion, float from, float to);
void sfx_enemy_clip(const Motion *clip, float from, float to);
void sfx_enemy_stats(int out[5]);   /* banks, played, missing, too far to hear, mean volume % */
void sfx_step_stats(int out[5]);   /* tests: steps played, the last one's material, steps unplayable, room sounds played, unplayable */
#endif
