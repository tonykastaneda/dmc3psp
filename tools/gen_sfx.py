#!/usr/bin/env python3
"""The game's sound effects (docs/MUSIC.md, Sound effects): a sound bank resolved for psp/testroom/sfx.c.

A bank is three files: a table "dbsT" (u32 count at +12, then 32-byte records from +16, one per sound id), a "Head"
(chunks Prog, Smpl, Vagi at the offsets in its +0x14 / +0x18 / +0x1c) and its samples (SPU ADPCM). The game's EE sound
code reads them (FUN_00304110 plays an id: the table set per type by FUN_00304010, read by FUN_00304030):
  - a record: +0 its command (1 plays a note), +6 the program, +7 the note, +12 volume, +13 pan (0x40 centre),
    +14 i16 pitch in cents, +22 i16 the next id it chains to (-1 none);
  - Prog: u32 count - 1 at +8, offsets from +16; a program is a byte tone count, 7 more bytes, then 14-byte tones
    (+2 / +3 the key range, +8 volume, +9 pan, u16 +12 its Smpl);
  - Smpl: 12-byte records (+5 the root key, +6 volume, +7 pan, u16 +10 its Vagi);
  - Vagi: 16-byte records (u32 offset into the samples, size, flags, sample rate).
The system bank, type 0 (menus, orbs and the like [inferred from the ids its callers pass]), is GDATA 170 (dbsT),
169 (Head) and 171 (samples). Dante's own, type 1, is a PAC (its entries 0, 1, 2): the file FUN_001aff20 names from the
table at 0x58e840 by character, GDATA 173 for him.

His weapons' (type 2, FUN_001b01f0): the table is the file at 0x58e8d0 by character (GDATA 209 for him), weapon w's
ids at 40 (w + 1) (0x5af3c0); each equipped weapon's head and samples are the file at 0x58e850[w] (GDATA 179 + w),
merged into one head (FUN_001b06b0) in which the play's bank offsets the program (FUN_00302230's pair 0): weapon w's
file has w + 1 programs, its own at w. Each weapon is resolved into a bank of its own here (SFX_W0 .. SFX_W9).

Dante's motion definitions (GDATA 0, PAC entry 5; tools/motion_scripts.py) carry timed sound events
(FUN_00255d30): 0x30 {op, layer, type, id, u16 frame} and 0x34 (the same on a bone) play a type; 0x31 / 0x35 a weapon
bank's id (byte 2 the weapon). Those of types 0 and 1 and the weapons' are exported by the motion they go with (its
layer-0 motion, named as the runtime names them).

    python tools/gen_sfx.py <iso> --output build/testroom --header build/testroom/generated/sfx_runtime.h

writes SFX_SYS.BIN and SFX_DANTE.BIN, each: "SFX1", u32 id count, u32 sample count, u32 samples' offset; per id {u16 sample (0xffff none),
u8 volume, u8 pan, f32 its playback step at 44.1 kHz, i16 next id, 2 pad}; per sample {u32 offset, u32 size}; then the
samples as they are (sfx.c decodes them as it plays). Everything it reads and writes stays local.
"""
import argparse
import struct
from pathlib import Path

from dmc3_image import AfsArchive, Iso9660
from prepare_skinned_model import pac_list
import motion_scripts

OUT_RATE = 44100
# name: (dbsT, Head, samples) GDATA entries, or a PAC's entry (its 0, 1, 2). Their order is sfx.c's bank numbers.
BANKS = (("SYS", (170, 169, 171)), ("DANTE", 173)) + tuple((f"W{w}", ("weapon", w)) for w in range(10)) + (
    ("RESULT", 219),)   # the results screen's own (CSceneResult installs GDATA 219 as type 7: FUN_00307f80, 0x61832c)
EVENT_TYPES = {0: 0, 1: 1}   # the game's sound type -> the port's bank
WEAPON_TABLE, WEAPON_FILE, WEAPON_BANK = 209, 179, 2   # the port's bank of weapon w: WEAPON_BANK + w
ENEMY_BASE_TABLE = 0x5AF430
# A sound's volume by its distance from the listener (FUN_0033d8d0): per curve 8 points of u16 distance (cm),
# u16 volume (of 100), the record's +0x1c picking the curve.
CURVES, CURVE_COUNT = 0x5AE910, 34
# The populated program slots in each enemy audio PAC. Chess royals use the same minor-piece slots as pack 151.
ENEMY_PACKS = {
    141: (0, 1, 2, 3, 4), 142: (6,), 143: (7,), 144: (8,),
    145: (10,), 146: (11,), 147: (12,), 148: (13,), 149: (14,),
    150: (16,), 151: (17, 18, 19, 20), 152: (21, 22),
    153: (23,), 154: (25,), 155: (26,), 157: (28,), 158: (29,),
    159: (30,), 160: (31,), 161: (32,), 162: (34,), 163: (35,), 164: (37,),
}
ENEMY_BANK_COUNT = 38
ENEMY_MOTION_COUNT = 8192  # 32 motion definition groups of up to 256 entries
ENEMY_MOTIONS = {
    0: (117, 38), 6: (118, 38), 7: (119, 38), 8: (120, 21), 10: (121, 16), 16: (126, 6),
    17: (127, 4), 18: (127, 9), 19: (127, 14), 20: (127, 19),
    21: (128, 4), 22: (128, 9), 25: (130, 25), 26: (131, 12), 27: (131, 13),  # Rudra shares Agni's audio bank
    30: (135, 8),
}
# For the hand-driven animators, map file groups to the runtime clip names in prepare_skinned_model.py.
ENEMY_CLIPS = {
    (122, 7): ("fa0", "fa1", "fa2", "fa3"),
    (123, 10): ("du6", "du7", "du8", "du9"),
    (124, 3): ("ea", "eb", None, "ec"),
    (125, 6): ("gb",),
    (133, 10): ("nv2",),
    (138, 12): ("ld2", "ld3", "ld4", "ld5", "ld6"),
}
# The Jester's groups 0-3 are concatenated into the jsNN clips (PAC chunks 3-6).
JESTER_CLIPS = (0, 3, 21, 30)
STEP_BANK = 255   # an event that's a footstep (sfx.c picks the room bank's id by the floor's material)


def runtime_name(f, i):
    """As tools/gen_combat_data.py names Dante's motions."""
    if f <= 2:
        return f"{f + 2}-{i:02d}"
    if f == 3:
        return f"rb-{i:02d}"
    return f"s{20 + f}-{i:02d}"


def motion_events(script):
    """{(motion name, frame, bank, id)} from every motion definition's 0x30 / 0x34 events of the exported types."""
    off_m = motion_scripts.u16(script, 2)
    mbase, groups = motion_scripts.table(script, off_m)
    out = set()
    for grp in range(groups):
        t = mbase + motion_scripts.u16(script, mbase + grp * 2)
        for sub in range(motion_scripts.u16(script, t) // 2):
            try:
                md = motion_scripts.motion_def(script, mbase, grp, sub)
            except Exception:
                continue
            lay = [l for l in md["layers"] if l["layer"] == 0]
            if not lay:
                continue
            name = runtime_name(lay[0]["file"], lay[0]["index"])
            for ev in md["events"]:
                raw = bytes.fromhex(ev["raw"])
                if ev["op"] in (0x30, 0x34) and raw[2] in EVENT_TYPES:
                    out.add((name, ev["frame"], EVENT_TYPES[raw[2]], raw[3]))
                elif ev["op"] in (0x31, 0x35) and raw[2] < 10 and raw[3] < 40:
                    out.add((name, ev["frame"], WEAPON_BANK + raw[2], raw[3]))
                elif ev["op"] == 0x33 and raw[2] <= 5:     # a footstep: its kind (byte 2; 0x37, on a bone, byte 3)
                    out.add((name, ev["frame"], STEP_BANK, raw[2]))
                elif ev["op"] == 0x37 and len(raw) > 3 and raw[3] <= 5:
                    out.add((name, ev["frame"], STEP_BANK, raw[3]))
    return sorted(out)


def enemy_motion_events(script, by_clip=False):
    """Sound events (0x32 and 0x36) keyed by definition or the clip used by a hand-driven animator."""
    base = motion_scripts.u16(script, 2)
    out = set()
    for g in range(motion_scripts.u16(script, base) // 2):
        offset = motion_scripts.u16(script, base + 2 * g)
        if offset == 0xFFFF:
            continue
        group = base + offset
        first = motion_scripts.u16(script, group)
        if first == 0xFFFF:   # an empty group can point at a single terminator (Beowulf group 2)
            continue
        for n in range(first // 2):
            if motion_scripts.u16(script, group + 2 * n) == 0xFFFF:
                continue
            md = motion_scripts.motion_def(script, base, g, n)
            key = g * 256 + n
            if by_clip:
                layer = next((l for l in md["layers"] if l["layer"] == 0), None)
                if layer is None:
                    continue
                key = layer["motion"]
            for ev in md["events"]:
                if ev["op"] in (0x32, 0x36):
                    raw = bytes.fromhex(ev["raw"])
                    out.add((key, ev["frame"], raw[2], raw[3]))
    return sorted(out)


def enemy_clip_events(read):
    out = set()
    for (slot, chunk), prefixes in ENEMY_CLIPS.items():
        for motion, frame, bank, sound in enemy_motion_events(pac_list(read(slot))[chunk], by_clip=True):
            group, index = divmod(motion, 100)
            if group < len(prefixes) and prefixes[group] is not None:
                out.add((f"{prefixes[group]}{index:02d}", frame, bank, sound))
    for motion, frame, bank, sound in enemy_motion_events(pac_list(read(140))[11], by_clip=True):
        group, index = divmod(motion, 100)
        if group < len(JESTER_CLIPS):
            out.add((f"js{JESTER_CLIPS[group] + index:02d}", frame, bank, sound))
    names = sorted({name for name, *_ in out})
    key = {name: ENEMY_BANK_COUNT * ENEMY_MOTION_COUNT + k for k, name in enumerate(names)}
    return names, [(key[name], f, b, i) for name, f, b, i in sorted(out)]


def parse_head(head):
    prog_at, smpl_at, vagi_at = struct.unpack_from("<3I", head, 0x14)
    n = struct.unpack_from("<I", head, vagi_at + 8)[0] + 1
    vagi = [struct.unpack_from("<4I", head, vagi_at + 16 + 16 * k) for k in range(n)]
    n = struct.unpack_from("<I", head, smpl_at + 8)[0] + 1
    smpl = [head[smpl_at + 16 + 12 * k: smpl_at + 28 + 12 * k] for k in range(n)]
    n = struct.unpack_from("<I", head, prog_at + 8)[0] + 1
    offsets = struct.unpack_from("<%dI" % n, head, prog_at + 16)
    programs = []
    for off in offsets:
        at = prog_at + off
        if at >= len(head):   # a placeholder (a weapon's file keeps empty slots before its own program)
            programs.append([])
            continue
        tones = [head[at + 8 + 14 * t: at + 22 + 14 * t] for t in range(head[at])]
        programs.append(tones)
    return programs, smpl, vagi


def resolve(table, programs, smpl, vagi, first=0, count=None, program_offset=0):
    """Per id: (vagi index or None, volume, pan, step, next, distance curve). first / count: a run of the table's ids (renumbered from
    0, their chains too); program_offset: added to each record's program."""
    total = struct.unpack_from("<I", table, 12)[0]
    count = total - first if count is None else min(count, total - first)
    out = []
    for k in range(first, first + count):
        r = table[16 + 32 * k: 48 + 32 * k]
        nxt = struct.unpack_from("<h", r, 22)[0]
        nxt = nxt - first if first <= nxt < first + count else -1
        curve = struct.unpack_from("<H", r, 0x1C)[0]   # its distance curve (FUN_0033d8d0)
        entry = (None, 0, 0x40, 0.0, nxt, curve)
        program = r[6] + program_offset
        if r[0] == 1 and program < len(programs):
            note, cents = r[7], struct.unpack_from("<h", r, 14)[0]
            for tone in programs[program]:
                if tone[2] <= note <= tone[3]:
                    s = struct.unpack_from("<H", tone, 12)[0]
                    if s >= len(smpl):
                        break
                    root, v = smpl[s][5], struct.unpack_from("<H", smpl[s], 10)[0]
                    if v >= len(vagi):
                        break
                    rate = vagi[v][3] or 22050
                    step = rate * 2.0 ** ((note - root) / 12.0 + cents / 1200.0) / OUT_RATE
                    volume = r[12] * tone[8] * smpl[s][6] // (127 * 127)
                    entry = (v, max(0, min(127, volume)), r[13], step, nxt, curve)
                    break
        out.append(entry)
    return out


# The room's bank (type 8; FUN_001b0ab0 installs it per room): its footsteps and its gimmicks' sounds (the crest
# switch plays ids 0x14 and 0x17-0x1a with bank 0x20, FUN_00306000 / 00305820). Footsteps: the table is the first of GDATA 172's two (the first file of
# kind 6, its entry 0: 180 ids, ids 0-9 the footsteps on program 0), the head and samples the room's own file (entries
# 1 and 2): the fourth of the room's four files in its record (the executable's table at 0x5921d0: by room / 100, a
# list by room % 100 of records of u32 GDATA index << 16). A step (FUN_0033ef00, Dante's motion event 0x33) plays id
# rand(2) + 2 kind (kinds 0-3) or 8 / 9 (kinds 4, 5) with the program offset by the floor's material (HITS byte 0).
STEP_TABLE, ROOM_PROGRAMS = 172, 64   # the room's type-8 table; program offsets kept (a call's bank)
ROOM_TABLE = 0x5921D0
EXE_BASE = 0xFFF80


def room_footsteps(iso, read, output):
    """Writes SFX_ST<room>.BIN per room ("SFX2": the SFX1 layout with a u8 map[64] after the header: program offset
    p's block, 255 none; block b holds the table's 180 ids at ids b x 180). Only the samples it uses."""
    import gen_rooms
    exe = iso.read_file("SLUS_213.61")
    u32 = lambda a: struct.unpack_from("<I", exe, a - EXE_BASE)[0]
    table = pac_list(read(STEP_TABLE))[0]
    count = struct.unpack_from("<I", table, 12)[0]
    done = {}
    for name in sorted(gen_rooms.SLOTS):
        room = int(name)
        top = u32(ROOM_TABLE + 4 * (room // 100))
        rec = u32(top + 4 * (room % 100)) if 0x500000 < top < 0x700000 else 0
        if not 0x500000 < rec < 0x700000:
            continue
        slot = u32(rec + 12) >> 16
        if slot not in done:
            try:
                head, body = pac_list(read(slot))[1:3]
            except Exception:
                continue
            if head[:4] != b"Head":
                continue
            programs, smpl, vagi = parse_head(head)
            ids, mapping = [], [255] * ROOM_PROGRAMS
            for p in range(min(len(programs), ROOM_PROGRAMS)):
                block = resolve(table, programs, smpl, vagi, 0, count, p)
                if not any(v is not None for v, *_ in block):
                    continue
                mapping[p] = len(ids) // count
                ids += block
            used = sorted({v for v, *_ in ids if v is not None})
            remap = {v: k for k, v in enumerate(used)}
            samples, blob = [], b""
            for v in used:
                off, size = vagi[v][0], vagi[v][1]
                samples.append((len(blob), size))
                blob += body[off:off + size] + bytes((-size) % 16)
            id_rows = b"".join(struct.pack("<HBBfhBx", 0xFFFF if v is None else remap[v], vol, pan, step, nxt, curve)
                               for v, vol, pan, step, nxt, curve in ids)
            sample_rows = b"".join(struct.pack("<2I", off, size) for off, size in samples)
            at = 16 + ROOM_PROGRAMS + len(id_rows) + len(sample_rows)
            done[slot] = (struct.pack("<4s3I", b"SFX2", len(ids), len(samples), at) + bytes(mapping) + id_rows
                          + sample_rows + blob)
        (output / f"SFX_ST{room:03d}.BIN").write_bytes(done[slot])
    print(f"room banks: {len(gen_rooms.SLOTS)} rooms, {len(done)} banks")
    return done


def write_bank(path, ids, vagi, body):
    id_rows = b"".join(struct.pack("<HBBfhBx", 0xFFFF if v is None else v, vol, pan, step, nxt, curve)
                       for v, vol, pan, step, nxt, curve in ids)
    sample_rows = b"".join(struct.pack("<2I", off, size) for off, size, _, _ in vagi)
    at = 16 + len(id_rows) + len(sample_rows)
    header = struct.pack("<4s3I", b"SFX1", len(ids), len(vagi), at)
    path.write_bytes(header + id_rows + sample_rows + body)
    used = sum(1 for v, *_ in ids if v is not None)
    print(f"{path.name}: {len(ids)} ids ({used} playable), {len(vagi)} samples, {len(body)} bytes")


def extend_hell_bank(ids, vagi, body, table, extra_head, extra_body):
    """Fill the Greed program from GDATA 165, keeping the shared and Wrath samples in GDATA 141."""
    programs, smpl, extra_vagi = parse_head(extra_head)
    extra = resolve(table, programs, smpl, extra_vagi)
    data = bytearray(body)
    samples = list(vagi)
    remap = {}
    for i, (sample, *params) in enumerate(extra):
        if sample is None or ids[i][0] is not None:
            continue
        if sample not in remap:
            offset, size, flags, rate = extra_vagi[sample]
            remap[sample] = len(samples)
            samples.append((len(data), size, flags, rate))
            data.extend(extra_body[offset:offset + size])
        ids[i] = (remap[sample], *params)
    return samples, bytes(data)


def enemy_banks(exe, read, output):
    """Resolve type-7 program offsets using a PAC's local dbsT, or common GDATA 172 entry 1."""
    common = pac_list(read(STEP_TABLE))[1]
    for slot, banks in ENEMY_PACKS.items():
        local, head, body = pac_list(read(slot))[:3]
        table = local if local[:4] == b"dbsT" else common
        programs, smpl, vagi = parse_head(head)
        for bank in banks:
            ids = resolve(table, programs, smpl, vagi, program_offset=bank)
            samples, data = vagi, body
            if bank == 0:
                _, greed_head, greed_body = pac_list(read(165))[:3]
                samples, data = extend_hell_bank(ids, vagi, body, table, greed_head, greed_body)
            write_bank(output / f"SFX_EN{bank:02d}.BIN", ids, samples, data)
    return struct.unpack_from(f"<{ENEMY_BANK_COUNT}I", exe, ENEMY_BASE_TABLE - EXE_BASE)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("iso", type=Path)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--header", type=Path, required=True)
    args = ap.parse_args()
    with Iso9660(args.iso) as iso:
        afs = AfsArchive(iso, "GDATA.AFS")
        read = lambda k: iso.read_file("GDATA.AFS", afs.entries[k]["offset"], afs.entries[k]["size"])
        events = motion_events(pac_list(read(0))[5])
        for name, source in BANKS:
            first, count, offset = 0, None, 0
            if isinstance(source, tuple) and source[0] == "weapon":
                w = source[1]
                table = pac_list(read(WEAPON_TABLE))[0]
                head, body = pac_list(read(WEAPON_FILE + w))[1:3]
                first, count, offset = 40 * (w + 1), 40, w
            elif isinstance(source, tuple):
                table, head, body = (read(k) for k in source)
            else:
                table, head, body = pac_list(read(source))[:3]
            programs, smpl, vagi = parse_head(head)
            ids = resolve(table, programs, smpl, vagi, first, count, offset)
            write_bank(args.output / f"SFX_{name}.BIN", ids, vagi, body)
        exe = iso.read_file("SLUS_213.61")
        curves = [struct.unpack_from("<16H", exe, CURVES - EXE_BASE + 32 * k) for k in range(CURVE_COUNT)]
        enemy_ids = enemy_banks(exe, read, args.output)
        enemy_events = [(track * ENEMY_MOTION_COUNT + m, f, b, i)
                        for track, (slot, chunk) in sorted(ENEMY_MOTIONS.items())
                        for m, f, b, i in enemy_motion_events(pac_list(read(slot))[chunk])]
        clip_names, clip_events = enemy_clip_events(read)
        enemy_events.extend(clip_events)
        room_footsteps(iso, read, args.output)
    lines = ["/* Generated by tools/gen_sfx.py: Dante's motion sound events (FUN_00255d30 ops 0x30 / 0x34). */",
             "#pragma once",
             "typedef struct { const char *motion; unsigned short frame; unsigned char bank, id; } SfxEvent;",
             f"#define SFX_EVENT_COUNT {len(events)}",
             "static const SfxEvent sfx_events[SFX_EVENT_COUNT] = {"]
    lines += [f'    {{"{m}", {f}, {b}, {i}}},' for m, f, b, i in events]
    lines += ["};",
              f"#define SFX_ENEMY_BANKS {ENEMY_BANK_COUNT}",
              f"#define SFX_ENEMY_MOTION_SLOTS {ENEMY_MOTION_COUNT}",
              "static const unsigned short sfx_enemy_base[SFX_ENEMY_BANKS] = {" +
              ", ".join(map(str, enemy_ids)) + "};",
              "typedef struct { unsigned int key; unsigned short frame; unsigned char bank, id; } SfxEnemyEvent;",
              "static const SfxEnemyEvent sfx_enemy_events[] = {"]
    lines += [f"    {{{m}, {f}, {b}, {i}}}," for m, f, b, i in enemy_events]
    lines += ["};", "static const char *const sfx_enemy_clips[] = {"]
    lines += [f'    "{name}",' for name in clip_names]
    lines.append("};")
    lines += [f"#define SFX_CURVES {CURVE_COUNT}",
              "static const unsigned short sfx_curves[SFX_CURVES][16] = {"]
    lines += ["    {" + ", ".join(map(str, c)) + "}," for c in curves]
    lines.append("};")
    args.header.parent.mkdir(parents=True, exist_ok=True)
    args.header.write_text("\n".join(lines) + "\n", encoding="ascii")
    print(f"{args.header}: {len(events)} events")


if __name__ == "__main__":
    main()
