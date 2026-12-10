#ifndef DMC3PSP_TESTROOM_SPHERES_H
#define DMC3PSP_TESTROOM_SPHERES_H

/* Mission 16's hanging spheres (spheres.c): 146's shelled ball, 109's pair. */
void spheres_reset(void);              /* a new mission: unsolved */
void spheres_enter(int room);          /* -1: none */
void spheres_update(float dt);
/* A blow of Dante's: its record damage (the game's units), projectile: a shot. */
void spheres_hit(float x, float y, float z, float yaw, float reach, float damage, int projectile);
int spheres_solved(int room);          /* 146: the shell broken; 109: the two knocked together */
void spheres_draw(void);
void spheres_status(char *out, int size);

#endif
