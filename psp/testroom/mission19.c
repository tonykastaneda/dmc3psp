#include "mission19.h"

/* EventTbl19 enables the Samsara mirror on pickup and disables all nine boss doors in Lost Souls Nirvana. */
int m19_door_shut(int room, int destination, int press, int has_samsara) {
    if (room == 404) return press || !has_samsara;
    if (room == 403) return destination != 406;
    if (room == 406) return press;
    return 0;
}

/* 404's hourglass, run by EventTbl19's own blocks for room 404 (messages.c hands this file the ops it doesn't run
 * itself: m19_script_op, m19_timer_out):
 *   entering with flag 2 clear (the Samsara not yet taken): op 7f [5400, 1] and op 81 start the timer of the HUD
 *     counter (evt+0x790): mode 1 counts up from 0 to 5400 frames (FUN_00313880, run by FUN_003134c0). It isn't
 *     shown: its model (+0x3cc0) is drawn only with +0x557a set (FUN_00314150), which only op 80 [1] sets
 *     (0x20d920; 0x30e73c and 0x30e994 clear it), and no mission's script has op 80. The sand is the only clock.
 *     With flag 2 set the frame and the sand hold still (cmd2c [100/101, 1, 1]); set 102 starts hidden.
 *   a block waits on switch 22 (FUN_00313920: running and at 5400). Then an event (skippable): op 42 removes every
 *     enemy (FUN_002fb000: each of the enemy manager's tasks to state 3), the frame holds still and the sphere rolls
 *     back (motion 2 of sets 100 and 103, 300 frames), the draining sand (101) goes and the turned glass's sand
 *     (102) fills over 120 frames (its motion 2), group 1 (3 Abyss) is spawned and effect V0x3a5 (the room's pack)
 *     starts; cameras 3 and 4; then a fade out to white (op 74) at once overwritten by a fade in from it (op 73,
 *     60 frames: the fade class 0x6039e0 keeps one fade, 0x2989c0 / 0x298940), so a white flash clears as op 42
 *     removes group 1, the sets go back to motion 0 (101 shown, 102 hidden) and group 0 (5 Abyss) is spawned;
 *     camera 5, a one-frame white (op 73 [white, 1]), the event's end, and the timer starts again.
 *     Skipped (START), the game replays the gimmick ops and op 42 and, for op 53 [2], removes every enemy and
 *     spawns group 2 (group 0's five at the same places) in place of the event's groups (FUN_0020f880,
 *     FUN_0020b8d0's state 13).
 *   once the room's enemies are cleared: op 82 stops the timer, cmd2c [100, 1, 1] and [101, 1, 1] hold them still
 *     and the path (set 200) is raised.
 * The parts' motions are the room's own (PNST 10N+1, tools/gen_rooms.py write_hourglass): in motion 0 the frame and
 * sand spin with bone 1 (155 radians over 10800 frames), the sphere rolls with its bone 1 (12.57 over 4320), and the
 * sand drains with bone 2 over 5400 frames (the upper sand shrinks to nothing and drops, the lower pile grows six
 * times, the falling stream thins out at the end). The port's: each part turns as one piece (the frame's rings and
 * the sphere's inner hoops have their own bones, not played), a set's motion starts at once (no blend between
 * motions), and op 52 [78] (a wait on evt+0x78c's object, FUN_0032dd50) isn't run. */
#include <math.h>
#include <stdio.h>
#include "stage.h"
#include "hourglass_runtime.h"
#include "enemy.h"
#include "fx.h"
#include "nfx.h"

#define HG_SETS 4   /* SETs 100-103 */
static int hg_on, hg_stopped, hg_turning, hg_turns;
static int hg_motion[HG_SETS], hg_shown[HG_SETS];
static float hg_clock[HG_SETS];
/* The HUD counter's timer (FUN_00313880): counting down or up to the limit, and whether it runs (+0x557c). */
static int tm_running, tm_down;
static float tm_value, tm_limit;
/* The screen fade (0x6039e0's one fade): from colour to colour over frames, PS2 0xAABBGGRR (alpha 0x80 full). */
static unsigned int fd_from, fd_to;
static float fd_t, fd_frames;

static float hg_channel(const HourglassChannel *c, float t) {
    const HourglassKey *k = &hourglass_keys[c->first];
    int i;
    if (t <= k[0].frame) return k[0].value;
    for (i = 1; i < c->count; ++i)
        if (t <= k[i].frame) {
            float span = (float)(k[i].frame - k[i - 1].frame);
            return k[i - 1].value + (k[i].value - k[i - 1].value) * (span > 0.0f ? (t - k[i - 1].frame) / span : 1.0f);
        }
    return k[c->count - 1].value;
}

/* Each part as its set stands: hidden, or its motion at the set's clock (motion 0 loops, the others hold their
 * last frame). A part without that motion stays as bound. */
static void hg_pose(void) {
    int i, j;
    for (i = 0; i < HOURGLASS_PART_COUNT; ++i) {
        const HourglassPart *p = &hourglass_parts[i];
        int s = p->set - 100, m = hg_motion[s], ref = m >= 0 && m < HOURGLASS_MOTION_KINDS ? p->motion[m] : -1;
        float move[3] = {0, 0, 0}, turn[3] = {0, 0, 0}, scale[3] = {1, 1, 1};
        if (!hg_shown[s]) scale[0] = scale[1] = scale[2] = 0.0f;
        else if (ref >= 0) {
            const HourglassMotion *mo = &hourglass_motions[ref];
            float t = hg_clock[s];
            if (m == 0) t = fmodf(t, (float)mo->end);
            else if (t > mo->end) t = (float)mo->end;
            for (j = 0; j < mo->count; ++j) {
                const HourglassChannel *c = &hourglass_channels[mo->first + j];
                float v = hg_channel(c, t);
                if (c->axis >= 3 && c->axis <= 5) turn[c->axis - 3] = v;
                else if (c->axis < 3) move[c->axis] = v;
                else scale[c->axis - 6] = v;
            }
        }
        stage_set_group_motion_scaled(p->tag, p->pivot, move, turn, p->pivot2, scale);
    }
}

/* 405's mirror set (SET 444 MIRROR: CStageSetMirror, vtable 0x60f530; FUN_004621f0 its start, FUN_004624b0 its round,
 * FUN_00462890 a hit, FUN_00462bd0 a break). Eight mirrors (0x5ccfe0: place and turn; STAY sets 445-452, 0x5cd090);
 * one at a time is lit green (175, 255, 223), another unbroken one every 420 frames (+0x110), at random. Only the lit
 * one takes blows: a box 300 wide, 650 high, 200 deep, 60 before it (0x5cd060), 1000 health each (+0xf0). Each blow
 * throws every enemy in the room (FUN_0035a610); a broken one shatters (effect 0x1ea), its STAY goes, and the others'
 * health is whole again; with two broken the set is done and the Abyss bound to it die (FUN_0035a720, each frame).
 * Coming back (flag 1, gimmick_cmd10 444 1), they're all broken. */
static const float mirror_at[8][4] = {{1679, 0, 2784, 112.5f}, {1679, 0, 2137, 67.5f}, {2136, 0, 1679, 22.5f},
    {2783, 0, 1679, -22.5f}, {3241, 0, 2136, -67.5f}, {3241, 0, 2783, -112.5f}, {2784, 0, 3241, -157.5f},
    {2137, 0, 3241, 157.5f}};
static int mr_on, mr_state, mr_lit, mr_broken[8], mr_breaks, mr_blows, mr_struck;
static float mr_health[8], mr_clock, mr_from[2];
static unsigned int mr_seed = 0x2545f491u;
static int mr_rand(int n) { mr_seed ^= mr_seed << 13; mr_seed ^= mr_seed >> 17; mr_seed ^= mr_seed << 5; return (int)(mr_seed % (unsigned int)n); }

static void mr_pick(void) {
    int open[8], n = 0, i;
    for (i = 0; i < 8; ++i) if (!mr_broken[i] && i != mr_lit) open[n++] = i;
    if (n) mr_lit = open[mr_rand(n)];
    mr_clock = 420.0f;
}

static void mr_enter(int room, int done) {
    int i;
    mr_on = room == 405;
    mr_struck = 0;
    if (!mr_on) return;
    for (i = 0; i < 8; ++i) { mr_broken[i] = done; mr_health[i] = 1000.0f; if (done) stage_set_group_mode(304 + i, 2); }   /* STAY 445 + i: tools/prepare_stage.py tags 304-311 */
    mr_breaks = done ? 2 : 0;
    mr_state = done ? 2 : 1;
    mr_lit = mr_rand(8);
    mr_clock = 420.0f;
}

void m19_test_mirror(int k) {   /* tests: "mirrorlit frame k" lights mirror k; k + 8 breaks it */
    if (mr_on && k >= 8 && k < 16 && !mr_broken[k - 8]) { mr_lit = k - 8; mr_health[mr_lit] = -1.0f; return; }
    if (mr_on && k >= 0 && k < 8 && !mr_broken[k]) { mr_lit = k; mr_clock = 1e9f; }
}

void m19_mirror_hit(float x, float y, float z, float yaw, float reach, int heavy, float damage) {
    const float *m;
    float a, s, c, lx, lz, ly, dx, dz, nx, nz;
    if (!mr_on || mr_state != 1 || mr_broken[mr_lit]) return;
    m = mirror_at[mr_lit];
    a = m[3] * 3.14159265f / 180.0f; s = sinf(a); c = cosf(a);
    /* Dante in the mirror's frame: its box spans x -150..150, y 0..650, z -40..160. */
    dx = x - m[0]; dz = z - m[2];
    lx = dx * c - dz * s; lz = dx * s + dz * c; ly = y - m[1];
    nx = lx < -150.0f ? -150.0f - lx : lx > 150.0f ? lx - 150.0f : 0.0f;
    nz = lz < -40.0f ? -40.0f - lz : lz > 160.0f ? lz - 160.0f : 0.0f;
    if (nx * nx + nz * nz > reach * reach || ly + 250.0f < 0.0f || ly > 650.0f) return;
    {
        /* facing it */
        float cx = m[0] + s * 60.0f - x, cz = m[2] + c * 60.0f - z, l = sqrtf(cx * cx + cz * cz);
        if (l > 1.0f && (cx * sinf(yaw) + cz * cosf(yaw)) / l < 0.0f) return;
    }
    mr_health[mr_lit] -= damage;   /* the blow's own damage (main.c blow_damage) */
    ++mr_blows;
    mr_struck = 1; mr_from[0] = x; mr_from[1] = z;
}

static void mr_update(float f) {
    int i;
    if (!mr_on) return;
    if (mr_state == 2) { enemy_mirror_kill(); return; }
    if (mr_struck) { mr_struck = 0; enemy_mirror_blow(mr_from[0], mr_from[1]); }
    if (mr_health[mr_lit] < 0.0f && !mr_broken[mr_lit]) {
        float at[3] = {mirror_at[mr_lit][0], 325.0f, mirror_at[mr_lit][2]};
        mr_broken[mr_lit] = 1;
        stage_set_group_mode(304 + mr_lit, 2);   /* its STAY (445 + k), tag 304 + k */
        nfx_spawn(NFX_MIRROR, 0x1ea, at, mirror_at[mr_lit][3] * 0.0174533f, 0);   /* the shatter (FUN_00462f90), P113 */
        if (++mr_breaks > 1) { mr_state = 2; enemy_mirror_kill(); return; }
        for (i = 0; i < 8; ++i) if (!mr_broken[i]) mr_health[i] = 1000.0f;
        mr_pick();
    }
    if ((mr_clock -= f) < 0.0f) mr_pick();
    {
        /* The lit mirror's glow: its effect is E0x2e0 (FUN_004621f0), a model (M155) whose texture is a 1-byte
         * reference the port doesn't decode, so a green glow stands in. */
        float at[3] = {mirror_at[mr_lit][0], 325.0f, mirror_at[mr_lit][2]}, v[3] = {0.0f, 0.0f, 0.0f};
        fx_mote(at, v, 260.0f, 240.0f, 0.05f, 0xa0dfffafu);
    }
}
void m19_enter(int room, int stopped) {
    int s;
    mr_enter(room, stopped);
    hg_on = room == 404;
    hg_stopped = stopped;
    hg_turning = 0;
    tm_running = 0; tm_down = 0; tm_value = 0.0f; tm_limit = 0.0f;   /* the room's on-enter block starts it */
    fd_t = fd_frames = 0.0f;
    for (s = 0; s < HG_SETS; ++s) {
        /* The sets as the room builds them, motion 0 from its start; the on-enter block hides 102 and, with the
         * Samsara taken, holds 100 and 101 still. A fight already over here holds them too (the port doesn't run
         * the room's fight again). */
        hg_motion[s] = stopped && s <= 1 ? 1 : 0;
        hg_clock[s] = 0.0f;
        hg_shown[s] = s != 2;
    }
    if (hg_on) hg_pose();
}

void m19_update(float dt) {
    int s;
    float f = dt * 60.0f;
    mr_update(f);
    if (fd_frames > 0.0f && fd_t < fd_frames) fd_t += f;
    if (!hg_on) return;
    if (tm_running) {   /* FUN_003134c0 */
        tm_value += tm_down ? -f : f;
        if (tm_value < 0.0f) tm_value = 0.0f;
        if (!tm_down && tm_value > tm_limit) tm_value = tm_limit;
    }
    for (s = 0; s < HG_SETS; ++s) hg_clock[s] += f;
    hg_pose();
}

/* Op 22 (FUN_00313920): the timer runs and has come to its end. The block it gates starts the turn. */
int m19_timer_out(void) {
    int out = hg_on && tm_running && (tm_down ? tm_value <= 0.0f : tm_value >= tm_limit);
    if (out && !hg_turning) { hg_turning = 1; ++hg_turns; }
    return out;
}

int m19_script_op(int op, int a, int b, int c, int d, int skipping) {
    int s = a - 100;
    if (!hg_on) return 0;
    switch (op) {
    case 0x36: case 0x37: case 0x38:   /* gimmick_cmd10 (hide), cmd0c (show), cmd2c [set, motion, ...] */
        if (s < 0 || s >= HG_SETS) return 0;
        if (op == 0x36) hg_shown[s] = 0;
        else if (op == 0x37) hg_shown[s] = 1;
        else { hg_motion[s] = b; hg_clock[s] = 0.0f; }
        return 0;
    case 0x7f:   /* the timer [frames, mode] (FUN_00313880): modes 3 and 2 count down from it, 1 and 0 up to it */
        if (skipping) return 0;
        tm_down = b >= 2; tm_limit = (float)(unsigned short)a; tm_value = tm_down ? tm_limit : 0.0f; tm_running = 0;
        return 0;
    case 0x81:   /* run it (FUN_003138d0): the turn is over */
        if (skipping) return 0;
        hg_turning = 0;
        if (!hg_stopped) tm_running = 1;
        return 0;
    case 0x82: if (!skipping) tm_running = 0; return 0;   /* stop it (FUN_003138e0) */
    case 0x83: if (!skipping) tm_value = tm_down ? tm_limit : 0.0f; return 0;   /* back to its start (FUN_003138f0) */
    case 0x42: return hg_turning ? M19_REMOVE : 0;
    case 0x3e: return hg_turning && !skipping ? M19_SPAWN | (a & 0xff) << 8 : 0;
    case 0x53: return hg_turning && skipping ? M19_REMOVE | M19_SPAWN | (a & 0xff) << 8 : 0;
    case 0x6a:   /* effect [bank, id, x, y, z] (FUN_00208590): bank 3, the room's pack; its z isn't kept (0 here) */
        if (hg_turning && !skipping && a == 3) {
            float at[3] = {(float)c, (float)d, 0.0f};
            nfx_spawn(NFX_ROOM, b, at, 0.0f, 0);
        }
        return 0;
    case 0x73: case 0x74: {   /* fade in from / out to a colour [colour, frames] (0x298940 / 0x2989c0) */
        unsigned int colour = (unsigned int)(unsigned short)a | (unsigned int)(unsigned short)c << 16;
        if (skipping) return 0;
        fd_from = op == 0x73 ? colour : colour & 0xffffffu;
        fd_to = op == 0x73 ? colour & 0xffffffu : colour;
        fd_frames = b > 0 ? (float)b : 1.0f;
        fd_t = 0.0f;
        return 0;
    }
    default: return 0;
    }
}

unsigned int m19_fade(void) {
    float k, alpha;
    unsigned int a0, a1;
    if (fd_frames <= 0.0f) return 0;
    k = fd_t >= fd_frames ? 1.0f : fd_t / fd_frames;
    a0 = fd_from >> 24; a1 = fd_to >> 24;
    alpha = ((float)a0 + ((float)a1 - (float)a0) * k) * 2.0f;   /* the PS2's 0x80 is opaque */
    if (alpha < 1.0f) return 0;
    if (alpha > 255.0f) alpha = 255.0f;
    return (unsigned int)alpha << 24 | (fd_to & 0xffffffu);
}

void m19_test_sand(int frames) {   /* tests: the timer (and the sand) on to this frame */
    int s;
    if (!hg_on || !tm_running) return;
    tm_value = tm_down ? tm_limit - (float)frames : (float)frames;
    for (s = 0; s < HG_SETS; ++s) if (hg_motion[s] == 0) hg_clock[s] = (float)frames;
}

void m19_status(char *out, int size) {
    snprintf(out, size, "hourglass on=%d timer=%.0f/%.0f running=%d turning=%d turns=%d shown=%d%d%d%d motions=%d%d%d%d mirrors on=%d state=%d lit=%d breaks=%d blows=%d hp=%.0f",
             hg_on, tm_value, tm_limit, tm_running, hg_turning, hg_turns, hg_shown[0], hg_shown[1], hg_shown[2], hg_shown[3],
             hg_motion[0], hg_motion[1], hg_motion[2], hg_motion[3],
             mr_on, mr_state, mr_lit, mr_breaks, mr_blows, mr_on ? mr_health[mr_lit] : 0.0f);
}
