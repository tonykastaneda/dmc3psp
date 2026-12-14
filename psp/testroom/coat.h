#ifndef DMC3PSP_TESTROOM_COAT_H
#define DMC3PSP_TESTROOM_COAT_H

/* Dante's coat tails (pl000_02): a 33-bone rig of six strands hanging from
 * the pelvis, driven by a Verlet cloth simulation in world space, then
 * skinned into Dante's model space so it draws with his model matrix. */

#include "player.h"
#include "skeleton.h"

typedef struct { float u, v; float nx, ny, nz; float x, y, z; } CoatVertex;

int coat_init(void);  /* allocates buffers; 0 on failure */
/* A costume's coat (costume.c): its counts, arrays and cloth values; coat_use(0) puts Dante's own back. */
typedef struct {
    int vertex_count, index_count, object_count, bone_count, strand_count, width;
    float gravity, spring, max_speed, stiffness;
    const signed char *parent, *strands;
    const float (*rest)[3], (*positions)[3], (*normals)[3], (*uvs)[2];
    const unsigned char (*bones)[3], (*weights)[3];
    const unsigned short *indices;
    const unsigned int (*objects)[4];
} CoatData;
int coat_use(const CoatData *d);   /* 0 on failure */
void coat_reset(void);
/* Steps the cloth (fixed 60 Hz substeps) against the current pose. */
void coat_update(const Pose *pose, const Player *player, float dt);
/* Skins the coat into model space; returns the vertex buffer (dcache flushed). */
const CoatVertex *coat_skin(const Player *player);
const unsigned short *coat_indices(void);
int coat_object_count(void);
void coat_object(int index, unsigned int *index_start, unsigned int *index_count, unsigned int *texture);
/* Strand joint positions in model space, for the debug overlay. */
int coat_joint_count(void);
void coat_joint(int index, float out[3], int *parent_index);

/* A coat bone in Dante's model space, for what hangs from it (Ebony & Ivory's holsters). */
void coat_bone_matrix(int bone, float r[3][3], float t[3]);
/* The coat's bones' rest positions (its own model space), for what's laid out in it (its SHW hulls: shadow.c). */
const float (*coat_bone_rest(void))[3];

#endif
