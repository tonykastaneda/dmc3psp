/* The game's sound effects (docs/MUSIC.md, Sound effects): banks resolved by tools/gen_sfx.py (SFX_SYS.BIN, the
 * system bank; SFX_DANTE.BIN, his own: per id a sample, volume, pan, playback step and the id it chains to), played by
 * a mixer of its own on one hardware channel, and his motions' sound events (sfx_runtime.h) as their frames pass.
 * Samples are the SPU's ADPCM (16-byte frames of 28 nibbles: a shift and one of five filters), decoded as they play;
 * they're read from the memory stick when first wanted and kept in a small cache (rooms leave little memory). */
#include "sfx.h"
#include "options.h"
#include "motion.h"
#include "sfx_runtime.h"
#ifndef DP_COUNT_sfx_enemy_events   /* compiled in (not a pack): the arrays' own lengths */
#define DP_COUNT_sfx_enemy_events (sizeof sfx_enemy_events / sizeof *sfx_enemy_events)
#define DP_COUNT_sfx_enemy_clips (sizeof sfx_enemy_clips / sizeof *sfx_enemy_clips)
#endif

#include <malloc.h>
#include <math.h>
#include <pspaudio.h>
#include <pspkernel.h>
#include <stdio.h>
#include <string.h>

#define CHUNK 512
#define VOICES 8
#define CACHE_BYTES (192 * 1024)
#define SAMPLE_SHIFT 16
#define FRAME_PHASE (28u << SAMPLE_SHIFT)
#define MASTER_ONE 4096

typedef struct { unsigned short sample; unsigned char volume, pan; float step; short next; unsigned char curve, pad; } SfxId;
typedef struct { unsigned int offset, size; } SfxSample;
typedef struct {
    int active, bank;
    const unsigned char *data;
    unsigned int size, frame;     /* bytes; the frame (16 bytes) being played */
    unsigned int phase, step;     /* 16.16 sample position within the frame */
    int s1, s2, decoded[28], have;
    int left, right;              /* 0-0x8000 */
} Voice;

typedef struct {
    SfxId *ids;
    SfxSample *samples;
    int id_count, sample_count, *cached_at;   /* cached_at: per sample, its place in the pool (-1 not there) */
    unsigned int body_at;
    char path[160];          /* opened when a sample is read (bank_fd): the Memory Stick allows only a few open files */
    unsigned char map[64];   /* SFX2 (a room's bank): program offset p's block of ROOM_IDS ids, 255 none */
    int mapped;
} Bank;
#define ROOM_IDS 180
static const char *const bank_files[SFX_BANKS] = {"SFX_SYS.BIN", "SFX_DANTE.BIN", "SFX_W0.BIN", "SFX_W1.BIN",
    "SFX_W2.BIN", "SFX_W3.BIN", "SFX_W4.BIN", "SFX_W5.BIN", "SFX_W6.BIN", "SFX_W7.BIN", "SFX_W8.BIN", "SFX_W9.BIN", "SFX_RESULT.BIN"};
enum { BANK_ROOM = SFX_BANKS, BANK_ENEMY, BANK_COUNT = BANK_ENEMY + SFX_ENEMY_BANKS };
static Bank banks[BANK_COUNT];
static signed char enemy_bank_state[SFX_ENEMY_BANKS];   /* 0 unopened, 1 ready, -1 unavailable */
static int enemy_loaded, enemy_played, enemy_missing, enemy_quiet;
static float enemy_volume_sum;
#define STEP_EVENT 255             /* gen_sfx.py STEP_BANK: an event that's a footstep, its id the foot's kind */
static char sfx_dir[256];
static int floor_material, room_open = -1;
static int ready;
static SceUID thread, lock;
/* The motion events, by motion index (sfx_runtime.h's names resolved at start). */
static short *event_motion;
static int channel = -1;
static Voice voices[VOICES];
static volatile int running;
static int master = MASTER_ONE;
static short __attribute__((aligned(64))) pcm[2][CHUNK * 2];

/* The cache: samples by index, packed into one pool; full, it starts over (the voices using it stop). */
static unsigned char *pool;
static unsigned int pool_used;

static const int coef[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};

/* At most OPEN_BANKS bank files open, the ones last read from (least recently used closed first). Held open, all
 * 13 boot banks plus music took the Memory Stick's open files: run from ms0 (not PSPLINK's host0), MENU.BIN, the
 * boot log and the rooms then failed to open. Four cover a fight (Dante, his weapon, a gun, the enemy) without
 * reopening one per sound; the music's two, a movie's and the game's own reads stay well under the stick's limit. */
#define OPEN_BANKS 4
static struct { SceUID fd; const Bank *bank; unsigned int used; } open_bank[OPEN_BANKS];
static unsigned int open_clock;
static void bank_fd_close(const Bank *b) {
    int k;
    for (k = 0; k < OPEN_BANKS; ++k)
        if (open_bank[k].bank == b) { sceIoClose(open_bank[k].fd); open_bank[k].bank = 0; open_bank[k].fd = -1; }
}
static SceUID bank_fd(const Bank *b) {
    int k, slot = 0;
    for (k = 0; k < OPEN_BANKS; ++k)
        if (open_bank[k].bank == b) { open_bank[k].used = ++open_clock; return open_bank[k].fd; }
    for (k = 1; k < OPEN_BANKS; ++k)   /* a free slot, else the least recently used */
        if (!open_bank[slot].bank) break;
        else if (!open_bank[k].bank || open_bank[k].used < open_bank[slot].used) slot = k;
    if (open_bank[slot].bank) { sceIoClose(open_bank[slot].fd); open_bank[slot].bank = 0; }
    open_bank[slot].fd = sceIoOpen(b->path, PSP_O_RDONLY, 0);
    if (open_bank[slot].fd < 0) return open_bank[slot].fd;
    open_bank[slot].bank = b;
    open_bank[slot].used = ++open_clock;
    return open_bank[slot].fd;
}

static const unsigned char *sample_data(Bank *b, int s) {
    unsigned int size;
    int k, j;
    SceUID fd;
    if (s < 0 || s >= b->sample_count) return 0;
    if (b->cached_at[s] >= 0) return pool + b->cached_at[s];
    size = (b->samples[s].size + 15u) & ~15u;
    if (size > CACHE_BYTES) return 0;
    if (pool_used + size > CACHE_BYTES) {
        for (k = 0; k < VOICES; ++k) voices[k].active = 0;
        for (j = 0; j < BANK_COUNT; ++j) for (k = 0; k < banks[j].sample_count; ++k) banks[j].cached_at[k] = -1;
        pool_used = 0;
    }
    if ((fd = bank_fd(b)) < 0) return 0;
    sceIoLseek(fd, b->body_at + b->samples[s].offset, PSP_SEEK_SET);
    if (sceIoRead(fd, pool + pool_used, b->samples[s].size) != (int)b->samples[s].size) return 0;
    b->cached_at[s] = (int)pool_used;
    pool_used += size;
    return pool + b->cached_at[s];
}

static int decode_frame(Voice *v) {
    const unsigned char *f;
    int shift, filter, k;
    if (v->frame * 16 + 16 > v->size) return 0;
    f = v->data + v->frame * 16;
    if (v->frame > 0 && (f[1] & 1) && (f[1] & 2) == 0 && f[0] == 0 && f[2] == 0) return 0;   /* an end with nothing in it */
    shift = f[0] & 15; filter = f[0] >> 4;
    if (filter > 4) filter = 0;
    for (k = 0; k < 28; ++k) {
        int nib = (f[2 + k / 2] >> ((k & 1) * 4)) & 15, s = nib >= 8 ? nib - 16 : nib;
        int value = ((s << 12) >> shift) + ((v->s1 * coef[filter][0] + v->s2 * coef[filter][1]) >> 6);
        if (value > 32767) value = 32767;
        if (value < -32768) value = -32768;
        v->s2 = v->s1; v->s1 = value;
        v->decoded[k] = value;
    }
    v->have = 1;
    return 1;
}

static int mixer_main(SceSize args, void *argp) {
    int which = 0;
    (void)args; (void)argp;
    while (running) {
        static int mix[CHUNK * 2];
        short *out = pcm[which];
        int i, k;
        which = !which;
        memset(mix, 0, sizeof mix);
        sceKernelWaitSema(lock, 1, 0);
        for (k = 0; k < VOICES; ++k) {
            Voice *v = &voices[k];
            if (!v->active) continue;
            for (i = 0; i < CHUNK; ++i) {
                int s;
                while (!v->have || v->phase >= FRAME_PHASE) {
                    if (v->have) { v->phase -= FRAME_PHASE; ++v->frame; v->have = 0; }
                    if (!decode_frame(v)) { v->active = 0; break; }
                    /* The frame's end flag without loop: the last frame. */
                    if ((v->data[v->frame * 16 + 1] & 1) && !(v->data[v->frame * 16 + 1] & 2)) v->size = v->frame * 16 + 16;
                }
                if (!v->active) break;
                s = v->decoded[v->phase >> SAMPLE_SHIFT];
                mix[i * 2] += (s * v->left) >> 15;
                mix[i * 2 + 1] += (s * v->right) >> 15;
                v->phase += v->step;
            }
        }
        sceKernelSignalSema(lock, 1);
        for (i = 0; i < CHUNK * 2; ++i) {
            int s = mix[i] * master / MASTER_ONE;
            out[i] = (short)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
        }
        if (sceAudioOutputBlocking(channel, options_mix_volume(PSP_AUDIO_VOLUME_MAX), out) < 0) sceKernelDelayThread(10000);
    }
    return 0;
}

static void bank_close(Bank *b) {
    bank_fd_close(b);
    free(b->ids); free(b->samples); free(b->cached_at);
    memset(b, 0, sizeof *b);
}

static int bank_open(Bank *b, const char *game_dir, const char *file) {
    struct { char magic[4]; unsigned int ids, samples, body; } h;
    int k;
    SceUID fd;
    if ((unsigned int)snprintf(b->path, sizeof b->path, "%s%s", game_dir, file) >= sizeof b->path) return 0;
    if ((fd = bank_fd(b)) < 0) return 0;   /* the header read through the one bank file kept open */
    sceIoLseek(fd, 0, PSP_SEEK_SET);
    if (sceIoRead(fd, &h, sizeof h) != (int)sizeof h) goto fail;
    if (memcmp(h.magic, "SFX2", 4) == 0) {
        if (sceIoRead(fd, b->map, sizeof b->map) != (int)sizeof b->map) goto fail;
        b->mapped = 1;
    } else if (memcmp(h.magic, "SFX1", 4) != 0) goto fail;
    b->id_count = (int)h.ids; b->sample_count = (int)h.samples; b->body_at = h.body;
    b->ids = malloc(sizeof(SfxId) * b->id_count);
    b->samples = malloc(sizeof(SfxSample) * b->sample_count);
    b->cached_at = malloc(sizeof(int) * b->sample_count);
    if (!b->ids || !b->samples || !b->cached_at) goto fail;
    if (sceIoRead(fd, b->ids, sizeof(SfxId) * b->id_count) != (int)(sizeof(SfxId) * b->id_count)) goto fail;
    if (sceIoRead(fd, b->samples, sizeof(SfxSample) * b->sample_count) != (int)(sizeof(SfxSample) * b->sample_count))
        goto fail;
    for (k = 0; k < b->sample_count; ++k) b->cached_at[k] = -1;
    return 1;
fail:
    bank_close(b);
    return 0;
}

int sfx_init(const char *game_dir) {
    int k;
    if (ready) return 1;
    snprintf(sfx_dir, sizeof sfx_dir, "%s", game_dir);
    pool = memalign(64, CACHE_BYTES);
    if (!pool) return 0;
    for (k = 0; k < SFX_BANKS; ++k)
        if (!bank_open(&banks[k], game_dir, bank_files[k]) && !k) goto fail;
    channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, CHUNK, PSP_AUDIO_FORMAT_STEREO);
    if (channel < 0) goto fail;
    lock = sceKernelCreateSema("sfx", 0, 1, 1, NULL);
    running = 1;
    thread = sceKernelCreateThread("sfx", mixer_main, 0x12, 0x4000, PSP_THREAD_ATTR_USER, NULL);
    if (thread < 0) goto fail;
    sceKernelStartThread(thread, 0, NULL);
    ready = 1;
    return 1;
fail:
    return 0;
}

/* One id of a bank and those it chains to. pan: -1 left to 1 right, added to its own. */
static int play_bank(int bank, int id, float pan, float volume) {
    int guard, played = 0;
    Bank *b;
    if (!ready || bank < 0 || bank >= BANK_COUNT) return 0;
    b = &banks[bank];
    sceKernelWaitSema(lock, 1, 0);
    for (guard = 0; guard < 4 && id >= 0 && id < b->id_count; ++guard) {
        const SfxId *e = &b->ids[id];
        if (e->sample != 0xffff && e->step > 0.0f) {
            const unsigned char *data = sample_data(b, e->sample);
            int k, best = 0;
            for (k = 0; k < VOICES; ++k) if (!voices[k].active) { best = k; break; }
            if (data) {
                Voice *v = &voices[best];
                float p = (float)(e->pan - 64) / 64.0f + pan, gain = volume * (float)e->volume / 127.0f;
                if (p < -1.0f) p = -1.0f;
                if (p > 1.0f) p = 1.0f;
                memset(v, 0, sizeof *v);
                v->data = data;
                v->size = b->samples[e->sample].size & ~15u;
                v->step = (unsigned int)(e->step * (1u << SAMPLE_SHIFT) + 0.5f);
                v->left = (int)(gain * (p > 0.0f ? 1.0f - p : 1.0f) * 32768.0f);
                v->right = (int)(gain * (p < 0.0f ? 1.0f + p : 1.0f) * 32768.0f);
                v->active = 1;
                v->bank = bank;
                played = 1;
            }
        }
        if (e->next < 0 || e->next == id) break;
        id = e->next;
    }
    sceKernelSignalSema(lock, 1);
    return played;
}

void sfx_play_bank(int bank, int id, float pan, float volume) { play_bank(bank, id, pan, volume); }

void sfx_play(int id, float pan, float volume) { sfx_play_bank(SFX_BANK_SYS, id, pan, volume); }

/* The room's footstep bank (type 8, FUN_001b0ab0; tools/gen_sfx.py room_footsteps): ids material x 10 + step. */
void sfx_room(int room) {
    Bank *b = &banks[BANK_ROOM];
    char file[32];
    int k;
    if (!ready || room == room_open) return;
    sceKernelWaitSema(lock, 1, 0);
    for (k = 0; k < VOICES; ++k) if (voices[k].bank == BANK_ROOM) voices[k].active = 0;
    bank_close(b);
    room_open = room;
    if (room >= 0) {
        snprintf(file, sizeof file, "SFX_ST%03d.BIN", room);
        bank_open(b, sfx_dir, file);
    }
    sceKernelSignalSema(lock, 1);
}
void sfx_floor(int material) { floor_material = material; }

/* Type 7 banks are kept from first use until a new mission starts. Only their index is resident. */
void sfx_enemy_prepare(int bank) {
    char file[32];
    if (!ready || bank < 0 || bank >= SFX_ENEMY_BANKS || enemy_bank_state[bank]) return;
    snprintf(file, sizeof file, "SFX_EN%02d.BIN", bank);
    sceKernelWaitSema(lock, 1, 0);
    if (bank_open(&banks[BANK_ENEMY + bank], sfx_dir, file)) {
        enemy_bank_state[bank] = 1;
        ++enemy_loaded;
    } else enemy_bank_state[bank] = -1;
    sceKernelSignalSema(lock, 1);
}

void sfx_enemy_mission(void) {
    int i;
    if (!ready) return;
    sceKernelWaitSema(lock, 1, 0);
    for (i = 0; i < VOICES; ++i) if (voices[i].bank >= BANK_ENEMY) voices[i].active = 0;
    for (i = BANK_ENEMY; i < BANK_COUNT; ++i) bank_close(&banks[i]);
    memset(enemy_bank_state, 0, sizeof enemy_bank_state);
    enemy_loaded = enemy_played = enemy_missing = enemy_quiet = 0;
    enemy_volume_sum = 0.0f;
    sceKernelSignalSema(lock, 1);
}

/* Where the listener is (the camera's eye) and which way it looks, and where the enemy sounding now is. */
static float listen_at[3], listen_right[3], listen_forward[3], emit_at[3];
static int listening, emitting;
void sfx_listener(const float eye[3], const float target[3]) {
    float f[3] = {target[0] - eye[0], 0.0f, target[2] - eye[2]}, l = sqrtf(f[0] * f[0] + f[2] * f[2]);
    if (l < 1e-3f) return;
    f[0] /= l; f[2] /= l;
    memcpy(listen_at, eye, sizeof listen_at);
    listen_forward[0] = f[0]; listen_forward[1] = 0.0f; listen_forward[2] = f[2];
    listen_right[0] = -f[2]; listen_right[1] = 0.0f; listen_right[2] = f[0];   /* forward x up, as the view's */
    listening = 1;
}
void sfx_emitter(const float at[3]) {
    if (at) { memcpy(emit_at, at, sizeof emit_at); emitting = 1; }
    else emitting = 0;
}

/* FUN_0033d8d0: the curve's volume (of 100) at a distance, straight between its eight points. */
static float curve_volume(int curve, float d) {
    const unsigned short *c;
    int k;
    if (curve < 0 || curve >= SFX_CURVES) return 100.0f;
    c = sfx_curves[curve];
    if (d <= c[0]) return c[1];
    if (d >= c[14]) return c[15];
    for (k = 0; k < 7; ++k)
        if (c[2 * k] < d && d < c[2 * k + 2])
            return c[2 * k + 1] - (d - c[2 * k]) / (float)(c[2 * k + 2] - c[2 * k]) * ((float)c[2 * k + 1] - (float)c[2 * k + 3]);
    return 0.0f;
}

/* The call at 0033eaec (SLUS_213.61): a positioned sound's volume is its record's curve (+0x1c) at the emitter's
 * distance from the listener, and it isn't played under 1 of 100; its pan is the emitter's bearing from where the
 * listener looks, at most 64 off the record's centre at 90 degrees either side, the same behind as in front. */
static int placed(int bank, int id, float *pan, float *volume) {
    const Bank *b = &banks[bank];
    float d[3], dist, x, z, angle, v;
    *pan = 0.0f; *volume = 1.0f;
    if (!listening || !emitting || id < 0 || id >= b->id_count) return 1;
    d[0] = emit_at[0] - listen_at[0]; d[1] = emit_at[1] - listen_at[1]; d[2] = emit_at[2] - listen_at[2];
    dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    v = curve_volume(b->ids[id].curve, dist);
    if (v < 1.0f) return 0;
    *volume = v / 100.0f;
    x = d[0] * listen_right[0] + d[2] * listen_right[2];
    z = d[0] * listen_forward[0] + d[2] * listen_forward[2];
    angle = atan2f(fabsf(x), z) * (180.0f / 3.14159265f);   /* 0 ahead to 180 behind */
    if (angle > 90.0f) angle = 180.0f - angle;
    *pan = (x < 0.0f ? -angle : angle) / 90.0f;
    return 1;
}

void sfx_enemy(int bank, int id) {
    float pan, volume;
    if (!ready || bank < 0 || bank >= SFX_ENEMY_BANKS) return;
    sfx_enemy_prepare(bank);
    if (id >= 20) id += sfx_enemy_base[bank] - 20;   /* FUN_0033ee10 */
    if (!placed(BANK_ENEMY + bank, id, &pan, &volume)) { ++enemy_quiet; return; }
    if (play_bank(BANK_ENEMY + bank, id, pan, volume)) { ++enemy_played; enemy_volume_sum += volume; }
    else ++enemy_missing;
}

static void enemy_events_between(unsigned key, float from, float to) {
    unsigned lo = 0, hi = DP_COUNT_sfx_enemy_events;
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        if (sfx_enemy_events[mid].key < key) lo = mid + 1;
        else hi = mid;
    }
    for (; lo < DP_COUNT_sfx_enemy_events; ++lo) {
        const SfxEnemyEvent *ev = &sfx_enemy_events[lo];
        if (ev->key != key || ev->frame > to) break;
        if (ev->frame > from) sfx_enemy(ev->bank, ev->id);
    }
}

void sfx_enemy_motion(int track, int motion, float from, float to) {
    if (!ready || track < 0 || track >= SFX_ENEMY_BANKS || motion < 0 || motion >= SFX_ENEMY_MOTION_SLOTS) return;
    enemy_events_between((unsigned)track * SFX_ENEMY_MOTION_SLOTS + (unsigned)motion, from, to);
}

void sfx_enemy_clip(const Motion *clip, float from, float to) {
    unsigned lo = 0, hi = DP_COUNT_sfx_enemy_clips;
    if (!ready || !clip) return;
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        int cmp = strcmp(clip->name, sfx_enemy_clips[mid]);
        if (cmp < 0) hi = mid;
        else if (cmp > 0) lo = mid + 1;
        else {
            enemy_events_between(SFX_ENEMY_BANKS * SFX_ENEMY_MOTION_SLOTS + mid, from, to);
            return;
        }
    }
}

void sfx_enemy_stats(int out[5]) {
    out[0] = enemy_loaded;
    out[1] = enemy_played;
    out[2] = enemy_missing;
    out[3] = enemy_quiet;
    out[4] = enemy_played ? (int)(enemy_volume_sum * 100.0f / (float)enemy_played) : 0;
}

/* FUN_0033ef00: a step of kind 0-3 plays rand(2) + 2 kind, kinds 4 and 5 ids 8 and 9, on the program of the floor's
 * material (none on material 0). */
static int steps_played, steps_missing, step_material;
static int room_played, room_missing;
void sfx_step_stats(int out[5]) {
    out[0] = steps_played; out[1] = step_material; out[2] = steps_missing; out[3] = room_played; out[4] = room_missing;
}
/* The room bank's index for the table's id played with a bank (program offset), -1 if it has none. */
static int room_index(int id, int program) {
    const Bank *b = &banks[BANK_ROOM];
    int at;
    if (!b->mapped || program < 0 || program >= 64 || b->map[program] == 255 || id < 0 || id >= ROOM_IDS) return -1;
    at = b->map[program] * ROOM_IDS + id;
    return at < b->id_count && b->ids[at].sample != 0xffff ? at : -1;
}
/* FUN_0033e630 / 0033e820 with type 8: the room's bank. */
void sfx_play_room(int id, int bank, float pan, float volume) {
    int at = room_index(id, bank);
    if (at >= 0) { ++room_played; sfx_play_bank(BANK_ROOM, at, pan, volume); } else ++room_missing;
}
static void footstep(int kind) {
    int at;
    if (floor_material <= 0 || kind < 0 || kind > 5) { ++steps_missing; return; }
    ++steps_played; step_material = floor_material;   /* tests: missing below counts those the bank can't play */
    at = room_index(kind < 4 ? (int)(sceKernelGetSystemTimeLow() >> 4 & 1) + 2 * kind : kind + 4, floor_material);
    if (at < 0) { ++steps_missing; return; }
    sfx_play_bank(BANK_ROOM, at, 0.0f, 1.0f);
}

void sfx_volume(float v) { master = (int)(v * MASTER_ONE + 0.5f); }

/* A motion's sound events whose frames it passed this frame (after from, up to to; from < 0: it just began, so
 * those at to and before it too). */
void sfx_motion(int motion, float from, float to) {
    int k;
    if (!ready || motion < 0) return;
    if (!event_motion) {
        event_motion = malloc(sizeof(short) * SFX_EVENT_COUNT);
        if (!event_motion) return;
        for (k = 0; k < SFX_EVENT_COUNT; ++k) event_motion[k] = (short)motion_find(sfx_events[k].motion);
    }
    if (to < from) return;   /* it went back (a loop): nothing this time */
    for (k = 0; k < SFX_EVENT_COUNT; ++k) {
        float f = (float)sfx_events[k].frame;
        if (event_motion[k] == motion && f <= to && (from < 0.0f ? 1 : f > from)) {
            if (sfx_events[k].bank == STEP_EVENT) footstep(sfx_events[k].id);
            else sfx_play_bank(sfx_events[k].bank, sfx_events[k].id, 0.0f, 1.0f);
        }
    }
}
