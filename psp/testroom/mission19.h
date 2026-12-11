#ifndef DMC3PSP_TESTROOM_MISSION19_H
#define DMC3PSP_TESTROOM_MISSION19_H
/* Mission 19, "Forces collide": what EventTbl19 adds to the rooms main.c runs (docs/GAME_FLOW.md). Rooms by number. */

int m19_door_shut(int room, int destination, int press, int has_samsara);

/* 404's hourglass (mission19.c): stopped = the room's fight is over or the Samsara is taken. */
void m19_enter(int room, int stopped);
void m19_update(float dt);   /* each frame in Mission 19 */
/* EventTbl19's blocks, through messages.c (MsgEnv timer_out, script_op): op 22, and the ops it hands on. The
 * return asks main.c to remove every enemy (M19_REMOVE) and / or start group (r >> 8) of 404's EST (M19_SPAWN). */
#define M19_REMOVE 1
#define M19_SPAWN 2
int m19_timer_out(void);
int m19_script_op(int op, int a, int b, int c, int d, int skipping);
unsigned int m19_fade(void);   /* the screen fade's colour now (0xAABBGGRR), 0 for none */
void m19_test_sand(int frames);   /* tests: the running timer and the sand on to this frame */
void m19_status(char *out, int size);
/* 405's mirrors: one of Dante's blows (mission19.c). */
void m19_test_mirror(int k);   /* tests: light mirror k and hold it */
void m19_mirror_hit(float x, float y, float z, float yaw, float reach, int heavy, float damage);

#endif
