/* The event scripts' room blocks: their messages (ops 6e and 6f) and their in-engine events with the event
 * camera (49 .. 4c, the cuts 4d / 4e / 4f, the zones 75, the follow camera 76 / 77, Dante's warps 59 / 5b).
 *
 * tools/gen_messages.py keeps every BLOCK of a ROOM section that shows a message or moves the camera, op for op,
 * with the text from the disc's msg_eng.pac (a local generated header, never in the repo). This runs those
 * blocks the way the game's interpreter does (docs/EVENT_SCRIPTS.md): each frame a block that isn't done runs
 * from its start; its switches pick a case, `end_block 0` stops it for this frame, `end_block 1` or its end
 * finishes it (type 0 once a mission, type 1 once a visit, the room's first block once as it loads). `message`
 * opens the text box, `message_wait` holds the block until it's closed, `wait n` holds it n frames, a cut's
 * wait holds it until the cut has played.
 *
 * What it can answer: the room's areas (EVE quads), examine (O pressed and not taken by something else), items
 * got (item_state 1), a fight over, the room, the room before and the mission, and a flag op 32 bound to a gimmick
 * while the mission says the gimmick has it set (MsgEnv gimmick_on: a lit switch). Other flags and counters are its own,
 * set only by these blocks' own set_flag / counter ops: those the rest of the port keeps in C (a seal lit, a
 * trial done) aren't seen here, so a block gated on one of those reads them as clear. Op 22 (the HUD timer run
 * out) asks the mission (MsgEnv timer_out). Everything else in a block (enemy groups, doors, effects, gimmicks,
 * items given or taken, the timer, fades) is handed to the mission's code (MsgEnv script_op), which runs the few
 * it plays this way (Mission 19's hourglass) and leaves the rest to its own code. Its sounds (se / se_3d) play
 * when they're the room's, the system's or Dante's bank's. */
#include <stdio.h>
#include <string.h>

#include "camera.h"
#include "messages.h"
#include "messages_runtime.h"
#include "sfx.h"

#define FLAG_MAX 256
#define COUNTER_MAX 32
#define KIND_ON_ENTER 3
static unsigned char flags[FLAG_MAX], event_flags[FLAG_MAX];
static int counters[COUNTER_MAX];
/* This room's op 32 bindings: gimmick -> the flag it sets (CStageSet's event interface +0x28, e.g. FUN_00304fe0). */
#define BOUND_MAX 8
static short bound_gimmick[BOUND_MAX], bound_flag[BOUND_MAX];
static int bound_count;
static unsigned char done[MSG_BLOCK_COUNT];
static short pcs[MSG_BLOCK_COUNT];
static float waits[MSG_BLOCK_COUNT];
static int mission, room, running = -1, entered;
static const char *text;          /* the open message, or 0 */
static int page, shown_frames, shown_id;
static int shown_total;
/* The event (FUN_0023e450 .. FUN_0023e6e0): on, may be skipped (+0x9b), which block runs it. */
static int ev_active, ev_skip, ev_block = -1, ev_total, cuts_total;

static const MsgArea *area_of(int r, int a) {
    int i;
    for (i = 0; i < MSG_AREA_COUNT; ++i) if (msg_areas[i].room == r && msg_areas[i].area == a) return &msg_areas[i];
    return 0;
}
static int inside(int a, float x, float y, float z) {
    const MsgArea *q = area_of(room, a);
    int k, pos = 0, neg = 0;
    if (!q || y < q->y - 100.0f || y > q->y + q->height) return 0;
    for (k = 0; k < 4; ++k) {
        const float *p = q->xz[k], *n = q->xz[(k + 1) & 3];
        float c = (n[0] - p[0]) * (z - p[1]) - (n[1] - p[1]) * (x - p[0]);
        if (c > 0.0f) pos = 1; else if (c < 0.0f) neg = 1;
    }
    return !(pos && neg);
}
int msg_in_area(int a, float x, float y, float z) { return inside(a, x, y, z); }   /* op 0x0f, this room's */
static const char *text_of(int id) {
    int i;
    for (i = 0; i < MSG_TEXT_COUNT; ++i) if (msg_texts[i].id == id) return msg_texts[i].text;
    return 0;
}

int msg_show(int id) {
    const char *t = text_of(id);
    if (!t || text) return 0;
    text = t; page = 0; shown_frames = 0; shown_id = id; ++shown_total;
    return 1;
}

static void event_end(const MsgEnv *env) {
    if (env && env->player) camera_event_end(env->player);
    ev_active = 0; ev_skip = 0; ev_block = -1;
}

/* The trigger byte (evt+0x5c): bits the bosses' own code sets (the Gigapede's death FUN_00389a10 bit 0; Agni's /
 * Rudra's climb onto his statue FUN_003aad50 bit 0 / 1; the Jester FUN_00539540 bit 0, FUN_005371a0 bit 1 / 2), each
 * cleared when a block tests it (op 0x13). Cleared with the flags at a mission's start (FUN_0020b730). */
static unsigned char triggers;
void msg_trigger(int bit) { if (bit >= 0 && bit < 8) triggers |= (unsigned char)(1u << bit); }

void msg_reset(void) {
    triggers = 0;
    memset(flags, 0, sizeof flags); memset(event_flags, 0, sizeof event_flags);
    memset(counters, 0, sizeof counters); memset(done, 0, sizeof done);
    text = 0; running = -1; shown_total = 0;
    ev_active = 0; ev_block = -1; ev_total = cuts_total = 0;
}

void msg_enter(int m, int r) {
    int i;
    mission = m; room = r; running = -1; text = 0; entered = 1;
    bound_count = 0;
    ev_active = 0; ev_skip = 0; ev_block = -1;   /* camera_room has dropped the cut */
    for (i = 0; i < MSG_BLOCK_COUNT; ++i) {
        pcs[i] = 0; waits[i] = 0.0f;
        if (msg_blocks[i].kind == 1 || msg_blocks[i].kind == KIND_ON_ENTER) done[i] = 0;   /* once a visit */
    }
}

/* A flag a bound gimmick keeps: set while the mission says the gimmick has it on. */
static int gimmick_flag(int n, const MsgEnv *env) {
    int i;
    for (i = 0; i < bound_count; ++i)
        if (bound_flag[i] == n && env->gimmick_on && env->gimmick_on(bound_gimmick[i])) return 1;
    return 0;
}
static int switch_value(const MsgOp *o, const MsgEnv *env) {
    switch (o->op) {
    case 0x0f: return inside(o->a, env->x, env->y, env->z);
    case 0x10: return o->a >= 0 && o->a < FLAG_MAX ? flags[o->a] || gimmick_flag(o->a, env) : 0;
    case 0x11: return o->a >= 0 && o->a < COUNTER_MAX ? counters[o->a] : 0;
    case 0x12: return o->a >= 0 && o->a < FLAG_MAX ? event_flags[o->a] : 0;
    case 0x13:   /* the trigger bit, then cleared (FUN_0020e510) */
        if (o->a < 0 || o->a >= 8 || !(triggers & (1u << o->a))) return 0;
        triggers &= (unsigned char)~(1u << o->a);
        return 1;
    case 0x14: case 0x15: return env->item_got ? env->item_got(o->a) : 0;
    case 0x17: case 0x18: return env->cleared;
    case 0x19: return env->enemies_left;
    case 0x1c: return env->examine;
    case 0x1e: return env->prev_room;
    case 0x1f: return room;
    case 0x20: return mission;
    case 0x22: return env->timer_out ? env->timer_out() : 0;
    default: return 0;
    }
}
static int is_switch(int op) { return op >= 0x0f && op <= 0x2b; }
static int is_case(int op) { return op >= 0x2c && op <= 0x30; }
/* From just after a switch (or inside one of its cases), the index of its end_switch. */
static int end_of_switch(const MsgOp *ops, int at, int count) {
    int depth = 0;
    for (; at < count; ++at) {
        if (is_switch(ops[at].op)) ++depth;
        else if (ops[at].op == 0x31) { if (depth-- == 0) return at; }
    }
    return count;
}
static int pick_case(const MsgOp *ops, int at, int count, int value) {
    int depth = 0;
    for (; at < count; ++at) {
        int op = ops[at].op, v = ops[at].a;
        if (is_switch(op)) ++depth;
        else if (op == 0x31) { if (depth-- == 0) return at + 1; }
        else if (depth == 0 && is_case(op) &&
                 (op == 0x30 || (op == 0x2c && value == v) || (op == 0x2d && value != v) || (op == 0x2e && value >= v) || (op == 0x2f && value <= v)))
            return at + 1;
    }
    return count;
}

/* The ops that change the blocks' own state: run in play and on a skip alike. */
static void state_op(const MsgOp *o) {
    switch (o->op) {
    case 0x32:   /* gimmick_bind_flag [gimmick, flag] */
        if (bound_count < BOUND_MAX) { bound_gimmick[bound_count] = o->a; bound_flag[bound_count] = o->b; ++bound_count; }
        break;
    case 0x65: if (o->a >= 0 && o->a < FLAG_MAX) flags[o->a] = (unsigned char)(o->b != 0); break;
    case 0x66: if (o->a >= 0 && o->a < COUNTER_MAX) counters[o->a] = o->b; break;
    case 0x67: if (o->a >= 0 && o->a < COUNTER_MAX) ++counters[o->a]; break;
    case 0x68: if (o->a >= 0 && o->a < COUNTER_MAX) --counters[o->a]; break;
    case 0x69: if (o->a >= 0 && o->a < FLAG_MAX) event_flags[o->a] = (unsigned char)(o->b != 0); break;
    case 0x75: camera_zone_enable(o->a, o->b); break;
    default: break;
    }
}

/* Run block b from its pc until it stops, waits or ends. Returns 1 while it's holding (a message, a wait, a cut). */
static int run(int b, const MsgEnv *env) {
    const MsgBlock *blk = &msg_blocks[b];
    const MsgOp *ops = &msg_ops[blk->first];
    int pc = pcs[b], steps = 0;
    while (pc < blk->count && steps++ < 512) {
        const MsgOp *o = &ops[pc];
        if (is_switch(o->op)) { pc = pick_case(ops, pc + 1, blk->count, switch_value(o, env)); continue; }
        if (is_case(o->op)) { pc = end_of_switch(ops, pc + 1, blk->count) + 1; continue; }   /* the end of the case taken */
        switch (o->op) {
        case 0x3d:   /* end_block: 1 finishes it, 0 stops it for now */
            pcs[b] = 0;
            if (o->a) done[b] = 1;
            if (ev_active && ev_block == b) event_end(env);   /* never leave an event open behind a stopped block */
            return 0;
        case 0x6e: {
            const char *t = text_of(o->a);
            if (t) { text = t; page = 0; shown_frames = 0; shown_id = o->a; ++shown_total; }
            ++pc; continue;
        }
        case 0x6f:
            if (text) { pcs[b] = (short)pc; return 1; }
            ++pc; continue;
        case 0x58: case 0x8c:
            if (waits[b] <= 0.0f && o->a > 0) { waits[b] = (float)o->a / 60.0f; pcs[b] = (short)pc; return 1; }
            if (waits[b] > 0.0f) { pcs[b] = (short)pc; return 1; }
            ++pc; continue;
        case 0x49:   /* begin the event: Dante's input off; b = 1 lets START skip it */
            ev_active = 1; ev_skip = o->b != 0; ev_block = b; ++ev_total;
            break;
        case 0x4a:   /* event flags: 0x100 skip on, 0x200 off (the HUD bits aren't kept) */
            if (o->a & 0x100) ev_skip = 1;
            if (o->a & 0x200) ev_skip = 0;
            break;
        case 0x4c: event_end(env); break;
        case 0x4d: case 0x4e: if (camera_event_cut(o->a, o->op == 0x4e)) ++cuts_total; break;
        case 0x4f:
            if (!camera_event_done()) { pcs[b] = (short)pc; return 1; }
            break;
        case 0x59: if (env->warp_pos) env->warp_pos(o->a); break;
        case 0x5b: if (env->warp) env->warp((float)o->a, (float)o->b, (float)o->c, (float)o->d); break;
        case 0x76: if (env->player) camera_follow_turn(env->player, (float)o->a); break;
        case 0x77: camera_follow_set((float)o->a, (float)o->b, (float)o->c, (float)o->d); break;
        case 0x71: case 0x72:
            /* se_3d / se [kind, id, bank, ...] (FUN_0020be20): kind 0 the room's bank (type 8, the bank its program
             * offset), 1 the system bank, 4 Dante's; 2 (type 7) and 3 (type 2) aren't in the port. Not placed. */
            if (o->a == 0) sfx_play_room(o->b, o->c, 0.0f, 1.0f);
            else if (o->a == 1) sfx_play(o->b, 0.0f, 1.0f);
            else if (o->a == 4) sfx_play_bank(SFX_BANK_DANTE, o->b, 0.0f, 1.0f);
            break;
        default:
            state_op(o);
            if (env->script_op) env->script_op(o->op, o->a, o->b, o->c, o->d, 0);
            break;
        }
        ++pc;
    }
    pcs[b] = 0;
    done[b] = 1;   /* ran to its end */
    if (ev_active && ev_block == b) event_end(env);
    return 0;
}

int msg_update(float dt, unsigned int pressed, const MsgEnv *env) {
    int i, first = entered;
    entered = 0;
    if (text) {
        /* The box: O or X turns the page; the last one closes it. Not on the frame it opened. */
        if (++shown_frames > 1 && (pressed & (MSG_BUTTON_NEXT))) {
            const char *p = text;
            int k;
            for (k = 0; k <= page && p; ++k) p = strchr(p, '\f') ? strchr(p, '\f') + 1 : 0;
            if (p) ++page; else text = 0;
        }
        if (text) return 1;
    }
    if (running >= 0) {
        if (waits[running] > 0.0f && (waits[running] -= dt) <= 0.0f) { waits[running] = 0.0f; ++pcs[running]; }
        if (waits[running] > 0.0f) return 0;
        if (!run(running, env)) running = -1;
        return text != 0;
    }
    for (i = 0; i < MSG_BLOCK_COUNT; ++i) {
        const MsgBlock *blk = &msg_blocks[i];
        if (done[i] || blk->mission != mission || blk->room != room) continue;
        if (blk->kind == KIND_ON_ENTER) {
            /* FUN_0020b7a0: the on-enter block runs once, as the room loads, and is never scanned again. */
            if (!first) { done[i] = 1; continue; }
            if (run(i, env)) { done[i] = 1; running = i; break; }
            done[i] = 1;
            if (text) break;
            continue;
        }
        if (run(i, env)) { running = i; break; }
        if (text) break;
    }
    return text != 0;
}

int msg_busy(void) { return text != 0; }
int msg_event_on(void) { return ev_active; }
int msg_event_skippable(void) { return ev_active && ev_skip; }

/* The ops FUN_0020f880 still runs as it skips an event to its 4c (besides the flags, zones and warps above). */
static int replayed_on_skip(int op) {
    return op == 0x33 || (op >= 0x36 && op <= 0x3c) || (op >= 0x40 && op <= 0x42) || (op >= 0x44 && op <= 0x48) ||
           op == 0x4b || (op >= 0x53 && op <= 0x56) || op == 0x5e;
}

void msg_event_skip(const MsgEnv *env, int force) {
    const MsgBlock *blk;
    const MsgOp *ops;
    int pc;
    if (!ev_active || (!ev_skip && !force) || ev_block < 0) return;
    blk = &msg_blocks[ev_block];
    ops = &msg_ops[blk->first];
    /* On to the event's end, keeping the ops that change state (the zones, flags and counters; the warps,
     * so Dante stands where the event leaves him). */
    for (pc = pcs[ev_block]; pc < blk->count && ops[pc].op != 0x4c; ++pc) {
        const MsgOp *o = &ops[pc];
        if (o->op == 0x59 && env->warp_pos) env->warp_pos(o->a);
        else if (o->op == 0x5b && env->warp) env->warp((float)o->a, (float)o->b, (float)o->c, (float)o->d);
        else {
            state_op(o);
            if (env->script_op && replayed_on_skip(o->op)) env->script_op(o->op, o->a, o->b, o->c, o->d, 1);
        }
    }
    text = 0;
    waits[ev_block] = 0.0f;
    pcs[ev_block] = (short)pc;   /* the 4c, run next frame */
    running = ev_block;
    event_end(env);
}

int msg_page(char lines[MSG_LINES][MSG_LINE_CHARS]) {
    const char *p = text;
    int k, n = 0;
    if (!p) return 0;
    for (k = 0; k < page && p; ++k) p = strchr(p, '\f') ? strchr(p, '\f') + 1 : 0;
    if (!p) return 0;
    while (*p && *p != '\f' && n < MSG_LINES) {
        int c = 0;
        while (*p && *p != '\f' && *p != '\n') {
            if (c < MSG_LINE_CHARS - 1) lines[n][c++] = *p;
            ++p;
        }
        lines[n++][c] = 0;
        if (*p == '\n') ++p;
    }
    return n;
}

void msg_status(char *out, int size) {
    int i, left = 0;
    for (i = 0; i < MSG_BLOCK_COUNT; ++i) left += msg_blocks[i].mission == mission && msg_blocks[i].room == room && !done[i];
    snprintf(out, size, "msg mission=%d room=%d blocks_left=%d open=%d id=%d page=%d shown=%d event=%d events=%d cuts=%d cam=%d",
             mission, room, left, text != 0, shown_id, page, shown_total, ev_active, ev_total, cuts_total, camera_event_on());
}
