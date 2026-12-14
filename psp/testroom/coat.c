#include "coat.h"

#include <malloc.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

#include <psputils.h>

#pragma GCC diagnostic ignored "-Wunused-const-variable"
#include "model_runtime.h"
#include "coat_runtime.h"

/* The coat hangs from Dante's upper spine (bone 3, y=135: its back meets the jacket hem and its hem stops at the ankle; the rest
 * pose; the coat rig's root sits at its origin). */
#define ATTACH_BONE BONE_SPINE1

/* The game's chain update (CCnsChain, FUN_0022f270), run once per 60 fps frame with
 * the coat's cloth script (pl000_02.clt: gravity, spring, max speed, stiffness). What
 * the script doesn't set keeps the constructor's value (FUN_0022f1d0). */
#define SIM_HZ 60.0f
#define SIM_DAMPING 0.99f     /* +0x54 */
/* Body capsules (FUN_00230130: list 0x5949d0, shapes 0x5948b0): both ends in the
 * bone's space, then the radius. A point inside is pushed to the surface, and
 * its sideways velocity stops. */
typedef struct { int bone; float a[3], b[3], radius; } CoatCapsule;
static const CoatCapsule capsules[6] = {
    {BONE_SPINE1, {0.0f, 20.0f, 10.0f}, {0.0f, -40.0f, 10.0f}, 15.0f},
    {BONE_SPINE0, {0.0f, -5.0f, 0.0f}, {0.0f, -15.0f, 0.0f}, 18.0f},
    {BONE_L_THIGH, {0.0f, 0.0f, 0.0f}, {0.0f, -50.0f, 0.0f}, 10.0f},
    {BONE_L_SHIN, {0.0f, 0.0f, 0.0f}, {0.0f, -50.0f, 0.0f}, 10.0f},
    {BONE_R_THIGH, {0.0f, 0.0f, 0.0f}, {0.0f, -50.0f, 0.0f}, 10.0f},
    {BONE_R_SHIN, {0.0f, 0.0f, 0.0f}, {0.0f, -50.0f, 0.0f}, 10.0f},
};

typedef struct { float m[3][3]; } M3;

/* The coat in use: Dante's own (coat_runtime.h) or a costume's (coat_use, costume.c). */
#define STRANDS_MAX 8
#define WIDTH_MAX 8
#define BONES_MAX 48
static int c_vertex_count = DMC3_COAT_VERTEX_COUNT, c_index_count = DMC3_COAT_INDEX_COUNT, c_object_count = DMC3_COAT_OBJECT_COUNT;
static int c_bone_count = DMC3_COAT_BONE_COUNT, c_strand_count = DMC3_COAT_STRAND_COUNT, c_width = DMC3_COAT_STRAND_MAX;
static float c_gravity = DMC3_COAT_GRAVITY, c_spring = DMC3_COAT_SPRING, c_max_speed = DMC3_COAT_MAX_SPEED, c_stiffness = DMC3_COAT_STIFFNESS;
static const signed char *c_parent = dmc3_coat_bone_parent;
static const Dmc3Vec3 *c_rest = dmc3_coat_bone_rest;
static const signed char *c_strands = &dmc3_coat_strands[0][0];
static const Dmc3Vec3 *c_positions = dmc3_coat_positions, *c_normals = dmc3_coat_normals;
static const Dmc3Uv *c_uvs = dmc3_coat_uvs;
static const unsigned char (*c_bones)[3] = dmc3_coat_bones, (*c_weights)[3] = dmc3_coat_weights;
static const unsigned short *c_indices = dmc3_coat_indices;
static const Dmc3ModelObject *c_objects = dmc3_coat_objects;
#define STRAND(s, i) c_strands[(s) * c_width + (i)]

static CoatVertex *vertices;
static unsigned short *indices;
static float joints[STRANDS_MAX][WIDTH_MAX][3];   /* world space */
static float velocity[STRANDS_MAX][WIDTH_MAX][3];
static M3 joint_rot[STRANDS_MAX][WIDTH_MAX];
static float rest_length[STRANDS_MAX][WIDTH_MAX];
static int strand_length[STRANDS_MAX];
static float accumulator;
static int initialised;
/* Last pose-derived transforms (world space). */
static M3 attach_rot;
static float attach_pos[3];
static M3 bone_rot[BONES_MAX];   /* world */
static float bone_pos[BONES_MAX][3];
static float player_yaw, player_pos[3];

static void m_mul(M3 *o, const M3 *a, const M3 *b) {
    M3 r;
    int i, j;
    for (i = 0; i < 3; ++i)
        for (j = 0; j < 3; ++j)
            r.m[i][j] = a->m[i][0] * b->m[0][j] + a->m[i][1] * b->m[1][j] + a->m[i][2] * b->m[2][j];
    *o = r;
}

static void m_apply(const M3 *m, const float v[3], float out[3]) {
    float x = v[0], y = v[1], z = v[2];
    out[0] = m->m[0][0] * x + m->m[0][1] * y + m->m[0][2] * z;
    out[1] = m->m[1][0] * x + m->m[1][1] * y + m->m[1][2] * z;
    out[2] = m->m[2][0] * x + m->m[2][1] * y + m->m[2][2] * z;
}

static void m_yaw(M3 *m, float yaw) {
    float c = cosf(yaw), s = sinf(yaw);
    memset(m, 0, sizeof(*m));
    m->m[0][0] = c; m->m[0][2] = s; m->m[1][1] = 1.0f; m->m[2][0] = -s; m->m[2][2] = c;
}

/* Rotation taking unit vector a onto unit vector b (Rodrigues). */
static void m_align(M3 *m, const float a[3], const float b[3]) {
    float v[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    float c = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    float k;
    int i, j;
    if (c < -0.9999f) { /* opposite: 180 degrees about X (strands are near-vertical) */
        memset(m, 0, sizeof(*m));
        m->m[0][0] = 1.0f; m->m[1][1] = -1.0f; m->m[2][2] = -1.0f;
        return;
    }
    k = 1.0f / (1.0f + c);
    {
        float vx[3][3] = {{0, -v[2], v[1]}, {v[2], 0, -v[0]}, {-v[1], v[0], 0}};
        for (i = 0; i < 3; ++i)
            for (j = 0; j < 3; ++j) {
                float vx2 = vx[i][0] * vx[0][j] + vx[i][1] * vx[1][j] + vx[i][2] * vx[2][j];
                m->m[i][j] = (i == j ? 1.0f : 0.0f) + vx[i][j] + vx2 * k;
            }
    }
}

static void normalize(float v[3]) {
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 1e-6f) { v[0] /= l; v[1] /= l; v[2] /= l; }
}

int coat_init(void) {
    int s, i;
    free(vertices);
    free(indices);
    vertices = memalign(16, sizeof(CoatVertex) * c_vertex_count);
    indices = memalign(16, sizeof(unsigned short) * c_index_count);
    if (!vertices || !indices) return 0;
    initialised = 0;
    memcpy(indices, c_indices, sizeof(unsigned short) * c_index_count);
    for (i = 0; i < c_vertex_count; ++i) {
        vertices[i].u = c_uvs[i].u;
        vertices[i].v = c_uvs[i].v;
    }
    sceKernelDcacheWritebackRange(indices, sizeof(unsigned short) * c_index_count);
    for (s = 0; s < c_strand_count; ++s) {
        strand_length[s] = 0;
        for (i = 0; i < c_width && STRAND(s, i) >= 0; ++i) {
            strand_length[s] = i + 1;
            if (i > 0) {
                const Dmc3Vec3 *a = &c_rest[STRAND(s, i - 1)];
                const Dmc3Vec3 *b = &c_rest[STRAND(s, i)];
                float dx = b->x - a->x, dy = b->y - a->y, dz = b->z - a->z;
                rest_length[s][i] = sqrtf(dx * dx + dy * dy + dz * dz);
            }
        }
    }
    return 1;
}

void coat_reset(void) { initialised = 0; }

/* A costume's coat (costume.c): its arrays and its cloth script's values; 0 puts Dante's own back. */
int coat_use(const CoatData *d) {
    if (!d) {
        c_vertex_count = DMC3_COAT_VERTEX_COUNT; c_index_count = DMC3_COAT_INDEX_COUNT; c_object_count = DMC3_COAT_OBJECT_COUNT;
        c_bone_count = DMC3_COAT_BONE_COUNT; c_strand_count = DMC3_COAT_STRAND_COUNT; c_width = DMC3_COAT_STRAND_MAX;
        c_gravity = DMC3_COAT_GRAVITY; c_spring = DMC3_COAT_SPRING; c_max_speed = DMC3_COAT_MAX_SPEED; c_stiffness = DMC3_COAT_STIFFNESS;
        c_parent = dmc3_coat_bone_parent; c_rest = dmc3_coat_bone_rest; c_strands = &dmc3_coat_strands[0][0];
        c_positions = dmc3_coat_positions; c_normals = dmc3_coat_normals; c_uvs = dmc3_coat_uvs;
        c_bones = dmc3_coat_bones; c_weights = dmc3_coat_weights; c_indices = dmc3_coat_indices; c_objects = dmc3_coat_objects;
        return coat_init();
    }
    if (d->bone_count > BONES_MAX || d->strand_count > STRANDS_MAX || d->width > WIDTH_MAX) return 0;
    c_vertex_count = d->vertex_count; c_index_count = d->index_count; c_object_count = d->object_count;
    c_bone_count = d->bone_count; c_strand_count = d->strand_count; c_width = d->width;
    c_gravity = d->gravity; c_spring = d->spring; c_max_speed = d->max_speed; c_stiffness = d->stiffness;
    c_parent = d->parent; c_rest = (const Dmc3Vec3 *)d->rest; c_strands = d->strands;
    c_positions = (const Dmc3Vec3 *)d->positions; c_normals = (const Dmc3Vec3 *)d->normals; c_uvs = (const Dmc3Uv *)d->uvs;
    c_bones = d->bones; c_weights = d->weights; c_indices = d->indices; c_objects = (const Dmc3ModelObject *)d->objects;
    return coat_init();
}

/* Rigid (unsimulated) world position of a coat bone under the attachment. */
static void rigid(int bone, float out[3]) {
    float rest[3] = {c_rest[bone].x, c_rest[bone].y, c_rest[bone].z};
    m_apply(&attach_rot, rest, out);
    out[0] += attach_pos[0]; out[1] += attach_pos[1]; out[2] += attach_pos[2];
}

/* Push p out of the capsule a-b of radius r (FUN_001be780). */
static int push_capsule(float p[3], const float a[3], const float b[3], float r) {
    float ab[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    float ap[3] = {p[0] - a[0], p[1] - a[1], p[2] - a[2]};
    float len2 = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
    float t = len2 > 0.0f ? (ap[0] * ab[0] + ap[1] * ab[1] + ap[2] * ab[2]) / len2 : 0.0f;
    float c[3], d[3], dist;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    c[0] = a[0] + ab[0] * t; c[1] = a[1] + ab[1] * t; c[2] = a[2] + ab[2] * t;
    d[0] = p[0] - c[0]; d[1] = p[1] - c[1]; d[2] = p[2] - c[2];
    dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (dist < r && dist > 1e-4f) {
        float k = r / dist;
        p[0] = c[0] + d[0] * k; p[1] = c[1] + d[1] * k; p[2] = c[2] + d[2] * k;
        return 1;
    }
    return 0;
}

static void bone_point(const Pose *pose, int bone, const float local[3], float out[3]) {
    M3 yaw, world;
    float v[3];
    m_yaw(&yaw, player_yaw);
    m_mul(&world, &yaw, (const M3 *)&pose->world_rot[bone]);
    m_apply(&world, local, v);
    m_apply(&yaw, pose->world_pos[bone], out);
    out[0] += v[0] + player_pos[0];
    out[1] += v[1] + player_pos[1];
    out[2] += v[2] + player_pos[2];
}

/* One frame of FUN_0022f270 for every free bone, parents first. */
static void step(const Pose *pose) {
    const float stiffness = c_stiffness, keep = 1.0f - c_stiffness;
    float capsule_a[6][3], capsule_b[6][3];
    int s, i, k, c;
    for (c = 0; c < 6; ++c) {
        bone_point(pose, capsules[c].bone, capsules[c].a, capsule_a[c]);
        bone_point(pose, capsules[c].bone, capsules[c].b, capsule_b[c]);
    }
    for (s = 0; s < c_strand_count; ++s) {
        int n = strand_length[s];
        /* The anchors ride on the root. */
        rigid(STRAND(s, 0), joints[s][0]);
        joint_rot[s][0] = attach_rot;
        for (i = 1; i < n; ++i) {
            const Dmc3Vec3 *rest_a = &c_rest[STRAND(s, i - 1)];
            const Dmc3Vec3 *rest_b = &c_rest[STRAND(s, i)];
            const float up[3] = {0.0f, 1.0f, 0.0f};
            const float local[3] = {rest_b->x - rest_a->x, rest_b->y - rest_a->y, rest_b->z - rest_a->z};
            float *parent = joints[s][i - 1], *p = joints[s][i], *v = velocity[s][i];
            float rest_pos[3], rest_up[3], predicted[3], sim_up[3], blended[3], d[3], len, speed;
            float limit = rest_length[s][i];
            M3 align;
            int hit = 0;
            /* Where the parent wants it, and where its velocity takes it. */
            m_apply(&joint_rot[s][i - 1], local, rest_pos);
            m_apply(&joint_rot[s][i - 1], up, rest_up);
            for (k = 0; k < 3; ++k) {
                rest_pos[k] += parent[k];
                predicted[k] = p[k] + v[k];
                sim_up[k] = parent[k] - predicted[k];   /* Y axis at the parent ('Y' in the script) */
            }
            normalize(sim_up);
            /* Stiffness blends the authored pose back in (FUN_00133ab0). */
            for (k = 0; k < 3; ++k) {
                p[k] = rest_pos[k] * stiffness + predicted[k] * keep;
                blended[k] = rest_up[k] * stiffness + sim_up[k] * keep;
            }
            normalize(blended);
            m_align(&align, rest_up, blended);
            m_mul(&joint_rot[s][i], &align, &joint_rot[s][i - 1]);
            for (c = 0; c < 6; ++c) hit |= push_capsule(p, capsule_a[c], capsule_b[c], capsules[c].radius);
            if (hit) v[0] = v[2] = 0.0f;
            v[1] += c_gravity;
            /* LimitLength (on by default) holds the length; the spring still sees the stretch. */
            for (k = 0; k < 3; ++k) d[k] = p[k] - parent[k];
            len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (len > 0.0f && limit > 0.0f) {
                float stretch = len - limit;
                for (k = 0; k < 3; ++k) {
                    float dir = d[k] / len;
                    p[k] = parent[k] + dir * limit;
                    v[k] -= c_spring * dir * stretch;
                }
            }
            speed = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (speed > c_max_speed) for (k = 0; k < 3; ++k) v[k] *= c_max_speed / speed;
            for (k = 0; k < 3; ++k) v[k] *= SIM_DAMPING;
        }
    }
}

/* Dante can snap round in one frame (being hit, say). Physically that would whip the coat out like
 * wings, so a turn this sudden takes the cloth with him, as if it had happened over time. */
#define SNAP_TURN 0.5f

static void turn_with_snap(float delta) {
    M3 turn;
    int s, i, k;
    m_yaw(&turn, delta);
    for (s = 0; s < c_strand_count; ++s)
        for (i = 0; i < strand_length[s]; ++i) {
            float d[3], out[3];
            for (k = 0; k < 3; ++k) d[k] = joints[s][i][k] - player_pos[k];
            m_apply(&turn, d, out);
            for (k = 0; k < 3; ++k) joints[s][i][k] = player_pos[k] + out[k];
            m_apply(&turn, velocity[s][i], out);
            memcpy(velocity[s][i], out, sizeof(out));
            m_mul(&joint_rot[s][i], &turn, &joint_rot[s][i]);
        }
}

void coat_update(const Pose *pose, const Player *player, float dt) {
    M3 yaw;
    float local_attach[3], turned;
    int s, i;
    turned = player->yaw - player_yaw;
    while (turned > 3.1415927f) turned -= 6.2831853f;
    while (turned < -3.1415927f) turned += 6.2831853f;
    if (initialised && fabsf(turned) > SNAP_TURN) turn_with_snap(turned);
    player_yaw = player->yaw;
    player_pos[0] = player->x; player_pos[1] = player->y; player_pos[2] = player->z;
    m_yaw(&yaw, player_yaw);
    m_mul(&attach_rot, &yaw, (const M3 *)&pose->world_rot[ATTACH_BONE]);
    memcpy(local_attach, pose->world_pos[ATTACH_BONE], sizeof(local_attach));
    m_apply(&yaw, local_attach, attach_pos);
    attach_pos[0] += player_pos[0]; attach_pos[1] += player_pos[1]; attach_pos[2] += player_pos[2];

    if (!initialised) {
        for (s = 0; s < c_strand_count; ++s)
            for (i = 0; i < strand_length[s]; ++i) {
                rigid(STRAND(s, i), joints[s][i]);
                memset(velocity[s][i], 0, sizeof(velocity[s][i]));
                joint_rot[s][i] = attach_rot;
            }
        accumulator = 0.0f;
        initialised = 1;
    }
    accumulator += dt;
    if (accumulator > 4.0f / SIM_HZ) accumulator = 4.0f / SIM_HZ;
    while (accumulator >= 1.0f / SIM_HZ) {
        step(pose);
        accumulator -= 1.0f / SIM_HZ;
    }

    for (i = 1; i < c_bone_count; ++i) { rigid(i, bone_pos[i]); bone_rot[i] = attach_rot; }   /* bones no strand moves (a costume's rig) ride on the root */
    bone_rot[0] = attach_rot;
    memcpy(bone_pos[0], attach_pos, sizeof(attach_pos));
    for (s = 0; s < c_strand_count; ++s) {
        for (i = 0; i < strand_length[s]; ++i) {
            int bone = STRAND(s, i);
            memcpy(bone_pos[bone], joints[s][i], sizeof(joints[s][i]));
            bone_rot[bone] = joint_rot[s][i];
        }
    }
}

const CoatVertex *coat_skin(const Player *player) {
    M3 inv_yaw, rot[BONES_MAX];
    float pos[BONES_MAX][3];
    int b, i, k;
    (void)player;
    /* World -> Dante model space (the renderer applies the model matrix). */
    m_yaw(&inv_yaw, -player_yaw);
    for (b = 0; b < c_bone_count; ++b) {
        float d[3] = {bone_pos[b][0] - player_pos[0], bone_pos[b][1] - player_pos[1], bone_pos[b][2] - player_pos[2]};
        m_mul(&rot[b], &inv_yaw, &bone_rot[b]);
        m_apply(&inv_yaw, d, pos[b]);
    }
    for (i = 0; i < c_vertex_count; ++i) {
        const Dmc3Vec3 *src = &c_positions[i], *nrm = &c_normals[i];
        float p[3] = {0, 0, 0}, n[3] = {0, 0, 0};
        for (k = 0; k < 3; ++k) {
            int weight = c_weights[i][k], bone;
            float w, d[3], r[3], rn[3], nv[3] = {nrm->x, nrm->y, nrm->z};
            if (!weight) continue;
            bone = c_bones[i][k];
            w = (float)weight * (1.0f / 31.0f);
            d[0] = src->x - c_rest[bone].x;
            d[1] = src->y - c_rest[bone].y;
            d[2] = src->z - c_rest[bone].z;
            m_apply(&rot[bone], d, r);
            m_apply(&rot[bone], nv, rn);
            p[0] += w * (r[0] + pos[bone][0]); p[1] += w * (r[1] + pos[bone][1]); p[2] += w * (r[2] + pos[bone][2]);
            n[0] += w * rn[0]; n[1] += w * rn[1]; n[2] += w * rn[2];
        }
        vertices[i].x = p[0]; vertices[i].y = p[1]; vertices[i].z = p[2];
        vertices[i].nx = n[0]; vertices[i].ny = n[1]; vertices[i].nz = n[2];
    }
    sceKernelDcacheWritebackRange(vertices, sizeof(CoatVertex) * c_vertex_count);
    return vertices;
}

const unsigned short *coat_indices(void) { return indices; }
int coat_object_count(void) { return c_object_count; }

void coat_object(int index, unsigned int *index_start, unsigned int *index_count, unsigned int *texture) {
    *index_start = c_objects[index].index_start;
    *index_count = c_objects[index].index_count;
    *texture = c_objects[index].texture;
}

int coat_joint_count(void) { return c_bone_count; }

void coat_joint(int index, float out[3], int *parent_index) {
    M3 inv_yaw;
    float d[3] = {bone_pos[index][0] - player_pos[0], bone_pos[index][1] - player_pos[1], bone_pos[index][2] - player_pos[2]};
    m_yaw(&inv_yaw, -player_yaw);
    m_apply(&inv_yaw, d, out);
    *parent_index = c_parent[index];
}

const float (*coat_bone_rest(void))[3] { return (const float (*)[3])c_rest; }

void coat_bone_matrix(int bone, float r[3][3], float t[3]) {
    M3 inv_yaw, rot;
    float d[3];
    int a, b;
    if (bone < 0 || bone >= c_bone_count) bone = 0;
    d[0] = bone_pos[bone][0] - player_pos[0];
    d[1] = bone_pos[bone][1] - player_pos[1];
    d[2] = bone_pos[bone][2] - player_pos[2];
    m_yaw(&inv_yaw, -player_yaw);
    m_mul(&rot, &inv_yaw, &bone_rot[bone]);
    m_apply(&inv_yaw, d, t);
    for (a = 0; a < 3; ++a)
        for (b = 0; b < 3; ++b) r[a][b] = rot.m[a][b];
}
