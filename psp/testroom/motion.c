#include "motion.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "motion_runtime.h"
#include "vanguard_motions.h"
#include "boss_cerberus_motions.h"
#include "boss_vergil_motions.h"
#include "boss_leviathan_motions.h"
#include "boss_nausika_motions.h"
#include "boss_geryon_motions.h"
#include "boss_doppel_motions.h"
#include "boss_arkham_motions.h"
#include "boss_vergilpl_motions.h"

#define TOTAL_MOTIONS (DMC3_MOTION_COUNT + VANGUARD_MOTION_COUNT + CERBERUS_MOTION_COUNT + LEVIATHAN_MOTION_COUNT + VERGIL_MOTION_COUNT + NAUSIKA_MOTION_COUNT + GERYON_MOTION_COUNT + DOPPEL_MOTION_COUNT + ARKHAM_MOTION_COUNT + VERGILPL_MOTION_COUNT)
#define EXTRA_MOTIONS 256   /* motions read from a file (motion_load_file: Vergil mode's NVERGIL.BIN) */
static Motion motions[TOTAL_MOTIONS + EXTRA_MOTIONS];
static int extra_count;
static void *(*channel_alloc)(unsigned int size);   /* a lazy set's channels (motion_set_load), else malloc */

static unsigned int rd16(const unsigned char *p) { return (unsigned int)p[0] | ((unsigned int)p[1] << 8); }
static unsigned int rd32(const unsigned char *p) { return rd16(p) | (rd16(p + 2) << 16); }
static float rdf(const unsigned char *p) { unsigned int u = rd32(p); float f; memcpy(&f, &u, 4); return f; }

/* translation_first: a bone with both rotation (bits 3-5) and translation (6-8) stores its translation records
 * first, then rotation, then scale (cutscene motions: docs/CUTSCENES.md; their hips' first records hold world\n * positions, a face bone's (0x1ff) run offsets, angles, 1.0s). */
static int parse_ordered(const Dmc3MotionBlob *blob, Motion *m, int translation_first);
static int parse(const Dmc3MotionBlob *blob, Motion *m) { return parse_ordered(blob, m, 0); }
static int parse_ordered(const Dmc3MotionBlob *blob, Motion *m, int translation_first) {
    const unsigned char *d = blob->data;
    unsigned int header, offset, bone, bit, declared;
    int skipped = 0;
    int bones;
    if (blob->size < 0x34 || memcmp(d + 4, "MOT", 4) != 0) return 0;
    header = rd32(d);   /* 0x30 / 0x40 for weapons' few bones, 0x50, or 0x60 for more than 24 */
    if (header < 0x30 || header > 0x80 || (header & 0xf) || blob->size < header + 4) return 0;   /* 0x80: the Enigma's 42 bones */
    declared = rd32(d + header);
    offset = header + 4;
    m->name = blob->name;
    m->loop_start = rdf(d + 0x08);
    m->end_frame = rdf(d + 0x0C);
    m->loop_from = rdf(d + 0x10);
    m->loop_to = rdf(d + 0x14);
    m->looping = (d[0x18] | (d[0x19] << 8)) == 1;
    bones = (int)rd16(d + 0x1C);
    if (bones <= 0 || bones > MOTION_MAX_BONES) return 0;
    m->channel_count = 0;
    m->channels = channel_alloc ? channel_alloc(declared * sizeof(MotionChannel)) : malloc(declared * sizeof(MotionChannel));
    if (!m->channels) return 0;
    for (bone = 0; bone < (unsigned)bones; ++bone) {
        unsigned int mask = rd16(d + 0x1E + bone * 2), step;
        int swap = translation_first;
        for (step = 0; step < 16; ++step) {
            MotionChannel *c;
            unsigned int size, count, k;
            /* Record order: bits ascending, or with swap translation (6-8), rotation (3-5), scale (0-2), then the rest. */
            static const unsigned char swapped[16] = {6, 7, 8, 3, 4, 5, 0, 1, 2, 9, 10, 11, 12, 13, 14, 15};
            bit = swap ? swapped[step] : step;
            if (!(mask >> bit & 1)) continue;
            if (offset + 16 > blob->size) return 0;
            unsigned int kind, record, stride;
            size = rd16(d + offset);
            count = rd16(d + offset + 2);
            kind = rd16(d + offset + 4);  /* the u16 after it is usually 0; see tools/mot_ps2.py */
            if (kind == 3) { record = 32; stride = 8; }
            else if (kind == 2) { record = 16; stride = 4; }  /* quantized linear (enemy motions) */
            else if (kind == 1) { record = 8; stride = 16; } /* direct Hermite (Cerberus) */
            else if (kind == 0) { record = 8; stride = 8; }   /* direct linear (Cerberus) */
            else return 0;
            if (size != record + count * stride || offset + size > blob->size || !count) return 0;
            if (bit > 8) {
                /* Past bit 8: not a channel the port reads; skip the record. (Bits 0-2, scale, are kept: the style
                 * rank's motions scale its letters, motion_sample_scale; the bodies' samplers leave them out.) */
                ++skipped;
                offset += size;
                continue;
            }
            if ((unsigned)(m->channel_count + skipped) >= declared) return 0;
            c = &m->channels[m->channel_count++];
            c->bone = (unsigned short)bone;
            c->channel = (unsigned short)bit;
            c->key_count = (unsigned short)count;
            c->kind = (unsigned short)kind;
            for (k = 0; k < 6; ++k) c->params[k] = k < (kind == 3 ? 6u : 2u) ? rdf(d + offset + 8 + k * 4) : 0.0f;
            c->keys = kind >= 2 ? (const unsigned short *)(d + offset + record) : 0; /* blob is 4-byte aligned */
            c->direct_keys = kind < 2 ? d + offset + record : 0;
            offset += size;
        }
    }
    return m->channel_count + skipped == (int)declared;
}

/* A MOT loaded at run time (a cutscene's, demo.c): the same parser; channels are malloc'd (free m->channels). */
int motion_parse_blob(const char *name, const unsigned char *data, unsigned int size, Motion *m, int translation_first) {
    Dmc3MotionBlob blob;
    blob.name = name; blob.data = data; blob.size = size;
    m->channels = 0;
    if (parse_ordered(&blob, m, translation_first)) return 1;
    free(m->channels); m->channels = 0;
    return 0;
}

/* The motion sets after Dante's and the Vanguard's: a boss's (or Mission 19's partner's) motions come with his pack
 * (lazy.c), parsed when it's loaded, emptied when it goes (names "", no channels); their places never move. */
static const Dmc3MotionBlob *set_blobs(int set) {
    switch (set) {
    case MOTION_SET_CERBERUS: return cerberus_motion_blobs;
    case MOTION_SET_LEVIATHAN: return leviathan_motion_blobs;
    case MOTION_SET_VERGIL: return vergil_motion_blobs;
    case MOTION_SET_NAUSIKA: return nausika_motion_blobs;
    case MOTION_SET_GERYON: return geryon_motion_blobs;
    case MOTION_SET_DOPPEL: return doppel_motion_blobs;
    case MOTION_SET_ARKHAM: return arkham_motion_blobs;
    default: return vergilpl_motion_blobs;
    }
}
static const int set_count[MOTION_SETS] = {CERBERUS_MOTION_COUNT, LEVIATHAN_MOTION_COUNT, VERGIL_MOTION_COUNT, NAUSIKA_MOTION_COUNT,
                                           GERYON_MOTION_COUNT, DOPPEL_MOTION_COUNT, ARKHAM_MOTION_COUNT, VERGILPL_MOTION_COUNT};
static int set_first(int set) {
    int at = DMC3_MOTION_COUNT + VANGUARD_MOTION_COUNT, k;
    for (k = 0; k < set; ++k) at += set_count[k];
    return at;
}
static void set_empty(int set) {
    int i, first = set_first(set);
    for (i = 0; i < set_count[set]; ++i) {
        memset(&motions[first + i], 0, sizeof motions[0]);
        motions[first + i].name = "";
    }
}
int motion_set_load(int set, void *(*alloc)(unsigned int size)) {
    int i, first = set_first(set);
    const Dmc3MotionBlob *blobs = set_blobs(set);
    if (set < 0 || set >= MOTION_SETS || !blobs) return 0;
    channel_alloc = alloc;
    for (i = 0; i < set_count[set]; ++i)
        if (!parse(&blobs[i], &motions[first + i])) { channel_alloc = 0; set_empty(set); return 0; }
    channel_alloc = 0;
    return 1;
}
void motion_set_unload(int set) { if (set >= 0 && set < MOTION_SETS) set_empty(set); }

int motion_init(void) {
    int i, k;
    for (i = 0; i < DMC3_MOTION_COUNT; ++i) {
        if (!parse(&dmc3_motions[i], &motions[i])) return -(i + 1);
    }
    for (i = 0; i < VANGUARD_MOTION_COUNT; ++i)
        if (!parse(&vg_motion_blobs[i], &motions[DMC3_MOTION_COUNT + i])) return -(DMC3_MOTION_COUNT + i + 1);
    for (k = 0; k < MOTION_SETS; ++k) set_empty(k);
    return TOTAL_MOTIONS;
}

int motion_count(void) { return TOTAL_MOTIONS + extra_count; }

/* A file of named MOTs ('NVM1', count, {name[12], offset, size} each, then the data), appended after the built-in
 * ones; the data stays in memory. Returns how many were added (0 if the file isn't there). */
int motion_load_file(const char *path) {
    FILE *f = fopen(path, "rb");
    unsigned char *data;
    long size;
    unsigned int count, k, added = 0;
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = size > 8 ? malloc((size_t)size) : 0;
    if (!data || fread(data, 1, (size_t)size, f) != (size_t)size || memcmp(data, "NVM1", 4) != 0) { fclose(f); free(data); return 0; }
    fclose(f);
    count = rd32(data + 4);
    for (k = 0; k < count && extra_count < EXTRA_MOTIONS && 8 + 20 * (k + 1) <= (unsigned long)size; ++k) {
        const unsigned char *row = data + 8 + 20 * k;
        Dmc3MotionBlob *blob = malloc(sizeof *blob);
        unsigned int at = rd32(row + 12), len = rd32(row + 16);
        if (!blob || at + len > (unsigned long)size) { free(blob); break; }
        blob->name = (const char *)row;   /* 12 bytes, NUL-padded */
        blob->data = data + at;
        blob->size = len;
        if (parse(blob, &motions[TOTAL_MOTIONS + extra_count])) { ++extra_count; ++added; }
    }
    return (int)added;
}

int motion_find(const char *name) {
    int i;
    for (i = 0; i < TOTAL_MOTIONS + extra_count; ++i)
        if (strcmp(motions[i].name, name) == 0) return i;
    return -1;
}

const Motion *motion_get(int index) {
    if (index < 0 || index >= TOTAL_MOTIONS + extra_count) return 0;
    return &motions[index];
}

float motion_wrap(const Motion *m, float frame) {
    float span = m->end_frame - m->loop_start;
    if (frame <= m->end_frame) return frame < 0.0f ? 0.0f : frame;
    if (span <= 0.0f) return m->end_frame;
    while (frame > m->end_frame) frame -= span;
    return frame;
}

#define KEY_STRIDE(c) ((c)->kind == 3 ? 4 : 2)
#define DIRECT_STRIDE(c) ((c)->kind == 1 ? 16 : 8)
#define KEY_FRAME(c, k) ((c)->kind < 2 ? (float)(rd16((c)->direct_keys + (k) * DIRECT_STRIDE(c)) & 0x7FFF) : \
                         (float)((c)->keys[(k) * KEY_STRIDE(c)] & 0x7FFF))
#define KEY_Q(c, k, n) ((float)(c)->keys[(k) * KEY_STRIDE(c) + (n)] * (1.0f / 65535.0f))

/* n = 1 value, 2 incoming tangent, 3 outgoing tangent. Types 0/1 store all
 * three directly; types 2/3 quantize them around a base and scale. */
static float key_value(const MotionChannel *c, int k, int n) {
    if (c->kind < 2) return rdf(c->direct_keys + k * DIRECT_STRIDE(c) + n * 4);
    if (n == 1) return c->params[0] + c->params[1] * KEY_Q(c, k, 1);
    if (n == 2) return c->params[2] + c->params[3] * KEY_Q(c, k, 2);
    return c->params[4] + c->params[5] * KEY_Q(c, k, 3);
}

/* Hermite: value/tangent, tangents per frame. */
static float evaluate(const MotionChannel *c, float frame) {
    int k;
    if (frame <= KEY_FRAME(c, 0) || c->key_count == 1) return key_value(c, 0, 1);
    for (k = 1; k < c->key_count; ++k) {
        float f1 = KEY_FRAME(c, k);
        if (frame <= f1) {
            float f0 = KEY_FRAME(c, k - 1);
            float span = f1 - f0;
            float t = (frame - f0) / span, t2 = t * t, t3 = t2 * t;
            float v0 = key_value(c, k - 1, 1);
            float v1 = key_value(c, k, 1);
            float out0, in1;
            if (c->kind == 0 || c->kind == 2) return v0 + (v1 - v0) * t;  /* linear */
            out0 = key_value(c, k - 1, 3);
            in1 = key_value(c, k, 2);
            return (2.0f * t3 - 3.0f * t2 + 1.0f) * v0 + (t3 - 2.0f * t2 + t) * span * out0 +
                   (-2.0f * t3 + 3.0f * t2) * v1 + (t3 - t2) * span * in1;
        }
    }
    return key_value(c, c->key_count - 1, 1);
}

void motion_sample(const Motion *m, float frame, MotionSample *out) {
    int i;
    memset(out, 0, sizeof(*out));
    for (i = 0; i < m->channel_count; ++i) {
        const MotionChannel *c = &m->channels[i];
        float v;
        if (c->channel < 3) continue;   /* scale: motion_sample_scale */
        v = evaluate(c, frame);
        if (c->channel <= 5) { out->rot[c->bone][c->channel - 3] = v; out->has_rot[c->bone][c->channel - 3] = 1; }
        else { out->trans[c->bone][c->channel - 6] = v; out->has_trans[c->bone][c->channel - 6] = 1; }
    }
}

void motion_sample_scale(const Motion *m, float frame, float scale[][3], unsigned char has[][3]) {
    int i;
    for (i = 0; i < m->channel_count; ++i) {
        const MotionChannel *c = &m->channels[i];
        if (c->channel >= 3) continue;
        scale[c->bone][c->channel] = evaluate(c, frame);
        has[c->bone][c->channel] = 1;
    }
}

void motion_root(const Motion *m, float frame, float out[3]) {
    int i;
    out[0] = out[1] = out[2] = 0.0f;
    for (i = 0; i < m->channel_count; ++i) {
        const MotionChannel *c = &m->channels[i];
        if (c->bone > 0) break;  /* in bone order */
        if (c->channel >= 6) out[c->channel - 6] = evaluate(c, frame);
    }
}
