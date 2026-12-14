#!/usr/bin/env python3
"""Export Mission 19's partner Vergil (CPlVergil, pl001) as a player: his motions, motion scripts, command table,
caps, attack records, config and sword places (docs/VERGIL_PLAYER.md).

The source is the player's own SLUS_213.61 disc. CPlVergil is the player factory's kind 1 (FUN_00204210, constructor
FUN_002058c0, character +0x46 = 1); EventTbl19's op 0x7e makes him beside Dante (FUN_0025e540) and loads Dante's
session into him with Yamato alone and the style 2 (FUN_00321850). His character file is GDATA 6 (pl001.pac):
  chunk 5   the motion scripts (the player format, tools/motion_scripts.py),
  chunk 6/7 the caps and their shapes (as Dante's, tools/gen_dante_caps.py),
  chunk 11  the weapons' config (+0x2844; the turn times, the air slash's angles and speed).
His motion files are GDATA 52 + f (pl001_00_f, FUN_001aefc0(.., 1, 0x22 + f)): 0 the base moves, 1 the reactions,
2 the taunts, 7 Beowulf's, 31 Yamato's (FUN_00321be0: the weapons' table 0x5943c8 by 0xe -> 31).
The executable gives his command table (+0x2838 = 0x5b7160, FUN_00321be0), his attack records (the characters'
bank table 0x593af0 [1] = 0x5a7500, by script bank), the teleport's ring (gp-0x710c, 0x619064) and Yamato's places
by state (CPlWpVergilSword, FUN_003d9580: +0xe4 = 0x598930, two models a record as Ivory's).

    python tools/prepare_vergil_player.py <iso> --output build/testroom/generated
"""
import argparse
import struct
from pathlib import Path

from command_table import input_text, patterns, reader
from dmc3_image import AfsArchive, Iso9660
from gen_dante_caps import caps
from mot_ps2 import parse_mot
from motion_scripts import disasm, motion_def, table
from prepare_skinned_model import array_lines, pac_list
from prepare_stage import pac_entries

CHARACTER_SLOT = 6           # pl001.pac
SWORD_SLOT = 111             # plwp_vergilsword.pac: [1] Yamato (em035 [25]), [4] the scabbard ([28]), [8] Yamato's motions
MOTION_SLOT = 52             # pl001_00_0; file f is GDATA 52 + f
MOTION_FILES = (0, 1, 2, 7, 31)
SCRIPT_BANKS = (0, 2, 7, 31)  # the base moves (0:50 Devil Trigger; the rest by name, skeleton.c), the taunts, Beowulf, Yamato
COMMANDS = 0x5B7160
RECORD_TABLE = 0x5A7500      # 0x593af0[1]: a pointer per script bank, 0x40-byte records
RECORD_BANKS = 32
PLACES = 0x598930
TELEPORT_RING = 0x619064     # gp-0x710c: -200, the offset FUN_00324d50 turns about Dante for a partner (+0xd4)
EXE_BASE = 0xFFF80
CONFIG_FLOATS = {"combo_turn": 0x0, "air_turn": 0xBC, "beowulf_turn": 0x234, "beowulf2_turn": 0x238,
                 "dive_angle": 0x554, "dive_speed": 0x558, "dive_min": 0x55C, "dive_max": 0x560}
INPUTS = {"press TRI": "VI_TRI", "press SQ": "VI_SQ", "press CIR": "VI_CIR",
          "[R1 held] fwd + press TRI": "VI_LOCK_FWD_TRI", "[R1 held] back + press TRI": "VI_LOCK_BACK_TRI",
          "[R1 held] fwd + press SQ": "VI_LOCK_FWD_SQ", "[R1 held] back + press SQ": "VI_LOCK_BACK_SQ"}
POSTURE = {1: "1", 2: "2", 3: "3"}


def motion_name(f, i):
    return f"vp{f}-{i:02d}"


def script_events(d, mbase, ops):
    """Flat events in motion frames, as tools/gen_combat_data.py's events() reads Dante's (window 0: attack active,
    placement, the one-shot flag, re-arm; window 1: the gates; ops 6/7 the record; 0x10-0x1f the caps)."""
    frame, out, motion, start = 0, [], None, -1
    for op in ops:
        raw = bytes.fromhex(op.get("raw", "") or "")
        if op["op"] == 0:
            if op["wait"] == 0x7FFF:
                break
            frame = op["wait"]
        elif op["op"] == 1 and motion is None:
            md = motion_def(d, mbase, op["grp"], op["sub"])
            lay = [l for l in md["layers"] if l["layer"] == 0]
            motion = motion_name(lay[0]["file"], lay[0]["index"])
            start = -1 if op["frame"] == 0x7FFF else op["frame"]
        elif op["op"] == 3:
            out.append((frame, "EV_ACTIVE", 1 if raw[2] & 0x80 else 0, (raw[1] & 1) | (raw[2] & 0x40)))
            out.append((frame, "EV_PLACE", raw[2] & 0x3F, 0))
            if raw[5]:
                out.append((frame, "EV_FLAG", raw[5], 0))
            if raw[3] & 0xF0 == 0x20:
                out.append((frame, "EV_HIT", raw[3] & 0xF, 0))
        elif op["op"] in (6, 7) and len(raw) > 1:
            out.append((frame, "EV_ATTACK", raw[1], 0))
        elif 0x10 <= op["op"] <= 0x1F and len(raw) >= 4:
            duration = struct.unpack_from("<H", raw, 2)[0]
            for i in range(op["op"] - 0xF):
                if 4 + i * 2 < len(raw):
                    out.append((frame, "EV_CAP", raw[4 + i * 2], 255 if duration > 254 else duration))
        elif op["op"] == 4:
            for b in raw[1:6]:
                state = {1: 2, 2: 0, 3: 1}.get(b >> 4)
                if state is not None:
                    out.append((frame, "EV_GATE", b & 0xF, state))
    return motion, start, out


def write_motions(iso, gdata, output):
    lines = ["/* pl001's own motions (GDATA 52 + file), named vpF-II, by tools/prepare_vergil_player.py; motion.c. */",
             "#pragma once"]
    table_rows = []
    for f in MOTION_FILES:
        e = gdata.entries[MOTION_SLOT + f]
        for index, raw in enumerate(pac_list(iso.read_file("GDATA.AFS", e["offset"], e["size"]))):
            if not raw:
                continue
            data = raw[:parse_mot(raw)["bytes_used"]]
            n = len(table_rows)
            lines += [f"static const unsigned char vp_motion_{n}[] __attribute__((aligned(4))) = {{",
                      array_lines(list(data), str, 24), "};"]
            table_rows.append(f'{{"{motion_name(f, index)}",vp_motion_{n},{len(data)}}}')
    # Yamato's own motions (plwp_vergilsword.pac, GDATA 111 chunk 8; a place's mode m plays motion m - 1 on its two
    # bones, FUN_003d9580 -> the model's +0xb4), named vw-II.
    e = gdata.entries[SWORD_SLOT]
    for index, raw in enumerate(pac_list(pac_entries(iso.read_file("GDATA.AFS", e["offset"], e["size"]))[8])):
        if not raw:
            continue
        data = raw[:parse_mot(raw)["bytes_used"]]
        n = len(table_rows)
        lines += [f"static const unsigned char vp_motion_{n}[] __attribute__((aligned(4))) = {{",
                  array_lines(list(data), str, 24), "};"]
        table_rows.append(f'{{"vw-{index:02d}",vp_motion_{n},{len(data)}}}')
    lines += [f"#define VERGILPL_MOTION_COUNT {len(table_rows)}",
              "static const Dmc3MotionBlob vergilpl_motion_blobs[] = {" + ",".join(table_rows) + "};"]
    (output / "boss_vergilpl_motions.h").write_text("\n".join(lines) + "\n", encoding="ascii")
    return len(table_rows)


def write_data(pac, exe, rd, output):
    d = pac[5]
    off_s, off_m = struct.unpack_from("<2H", d, 0)
    sbase, nbanks = table(d, off_s)
    mbase, _ = table(d, off_m)
    starts = sorted(sbase + struct.unpack_from("<H", d, sbase + b * 2)[0] for b in range(nbanks))
    L = ["/* Generated by tools/prepare_vergil_player.py from the player's disc: CPlVergil's (pl001) data. */",
         "#pragma once",
         "#ifndef DMC3_EV_KINDS",
         "#define DMC3_EV_KINDS",
         "typedef enum { EV_ACTIVE, EV_HIT, EV_GATE, EV_FLAG, EV_PLACE, EV_CAP, EV_ATTACK } VpEventKind;",
         "#endif",
         "typedef struct { unsigned short frame; unsigned char kind, a, b; } VpEvent;",
         "typedef struct { short bank, index; const char *motion; short start, count; const VpEvent *events; } VpScript;"]
    rows, n = [], 0
    for bank in SCRIPT_BANKS:
        t = sbase + struct.unpack_from("<H", d, sbase + bank * 2)[0]
        later = [x for x in starts if x > t]
        count = struct.unpack_from("<H", d, t)[0] // 2
        if later:
            count = min(count, (later[0] - t) // 2)
        for idx in range(count):
            rel = struct.unpack_from("<H", d, t + idx * 2)[0]
            if rel == 0xFFFF or t + rel >= len(d):
                continue
            motion, start, ev = script_events(d, mbase, disasm(d, t + rel))
            if motion is None:
                continue
            L.append(f"static const VpEvent vp_events_{n}[] = {{" +
                     (",".join(f"{{{f},{k},{a},{b}}}" for f, k, a, b in ev) or "{0,EV_ACTIVE,0,0}") + "};")
            rows.append(f'{{{bank},{idx},"{motion}",{start},{max(1, len(ev))},vp_events_{n}}}')
            n += 1
    L += [f"#define VP_SCRIPT_COUNT {n}", "static const VpScript vp_scripts[] = {" + ",".join(rows) + "};"]

    # The command table (FUN_002458f0 walks +0x2838), in its order.
    pats = patterns(rd)
    cmds = []
    for i in range(64):
        r = rd(COMMANDS + i * 0x28, 0x28)
        if r[0] == 5:
            break
        flags, posture = struct.unpack_from("<I", r, 4)[0], struct.unpack_from("<I", r, 0x10)[0]
        text = input_text(rd, pats, r)
        if text not in INPUTS:
            raise ValueError(f"command {i}: input {text!r}")
        gates, after = [], []
        for c in struct.unpack_from("<5I", r, 0x14):
            if c >> 24 == 0x80:
                gates.append((c & 0xFF) | (0x80 if c & 0x800000 else 0))
            elif c >> 24 == 0x40:
                after.append(c & 0xFF)
        gates += [0xFF] * (5 - len(gates))
        after += [0] * (3 - len(after))
        cmds.append(f"{{{r[2]},{r[0]},{r[3]},{r[0xD] if r[0] == 3 else 0xFF},{r[0xB]},{flags:#x},{POSTURE[posture & 3]},"
                    f"{INPUTS[text]},{{{','.join(f'{g:#x}' for g in gates)}}},{{{','.join(map(str, after))}}}}}")
    L += ["typedef enum { VI_TRI, VI_SQ, VI_CIR, VI_LOCK_FWD_TRI, VI_LOCK_BACK_TRI, VI_LOCK_FWD_SQ, VI_LOCK_BACK_SQ } VpInput;",
          "/* action, type, category, style (0xff any), weapon (0xff any), flags, posture (1 ground 2 air 3 both), input,",
          " * gates (n, | 0x80 optional, 0xff none), after (action ids). */",
          "typedef struct { unsigned char action, type, category, style, weapon; unsigned short flags; unsigned char posture, input,"
          " gates[5], after[3]; } VpCommand;",
          f"#define VP_COMMAND_COUNT {len(cmds)}", "static const VpCommand vp_commands[] = {" + ",".join(cmds) + "};"]

    rows_c = caps(pac)
    L += ["typedef struct { unsigned char kind, bone; float x, y, z, radius; } VpCap;",
          f"#define VP_CAP_COUNT {len(rows_c)}",
          "static const VpCap vp_caps[] = {" + ",".join(f"{{{k},{b},{x:.2f}f,{y:.2f}f,{z:.2f}f,{r:.2f}f}}"
                                                       for k, b, x, y, z, r in rows_c) + "};"]

    u32 = lambda a: struct.unpack_from("<I", exe, a - EXE_BASE)[0]
    fl = lambda a: struct.unpack_from("<f", exe, a - EXE_BASE)[0]
    ptrs = [u32(RECORD_TABLE + 4 * b) for b in range(RECORD_BANKS)]
    starts_r = sorted(set(p for p in ptrs if 0x500000 < p < 0x700000))
    flat, first = [], []
    for p in ptrs:
        if not 0x500000 < p < 0x700000:
            first.append((len(flat), 0))
            continue
        nxt = min([q for q in starts_r if q > p] + [p + 0x40 * 64])
        k = min(64, (nxt - p) // 0x40)
        first.append((len(flat), k))
        for j in range(k):
            at = p + 0x40 * j
            flat.append((fl(at + 4), fl(at + 8), exe[at + 1 - EXE_BASE], exe[at + 2 - EXE_BASE],
                         fl(at + 0x24), fl(at + 0x28), u32(at + 0x18)))
    L += ["typedef struct { float damage, critical; unsigned char element, projectile; float style, style_window; int kind; } VpRecord;",
          f"static const short vp_record_banks[{RECORD_BANKS}][2] = {{" + ",".join(f"{{{a},{k}}}" for a, k in first) + "};",
          "static const VpRecord vp_records[] = {" + ",".join(
              f"{{{dm:.3f}f,{cr:.3f}f,{el},{pr},{st:.1f}f,{sw:.1f}f,{kd}}}" for dm, cr, el, pr, st, sw, kd in flat) + "};"]

    cfg = pac[11]
    L += [f"#define VP_CFG_{k.upper()} {struct.unpack_from('<f', cfg, off)[0]:.4f}f" for k, off in CONFIG_FLOATS.items()]
    L.append(f"#define VP_TELEPORT_RING {fl(TELEPORT_RING):.4f}f")

    places = []
    for state in range(56):
        p = u32(PLACES + state * 4)
        if not (0x590000 <= p < 0x5B0000):
            places.append("{255,0,{0,0,0},{0,0,0},0,{0,0,0},{0,0,0}}")
            continue
        b = exe[p - EXE_BASE:p - EXE_BASE + 0x60]
        pa, ra = struct.unpack_from("<3f", b, 0x10), struct.unpack_from("<3f", b, 0x20)
        pb, rb = struct.unpack_from("<3f", b, 0x40), struct.unpack_from("<3f", b, 0x50)
        v = lambda t: "{" + ",".join(f"{x:.4f}f" for x in t) + "}"
        places.append(f"{{{b[0]},{b[3]},{v(pa)},{v(ra)},{b[0x31]},{v(pb)},{v(rb)}}}")
    L += ["/* Yamato's (mode: 0 on the bone, 255 hidden, else its own motion; bone; place; turn) and the scabbard's by",
          " * placement state (+0x24d2). */",
          "typedef struct { unsigned char mode, bone; float pos[3], rot[3]; unsigned char sheath_bone; float sheath_pos[3], sheath_rot[3]; } VpPlace;",
          "static const VpPlace vp_places[56] = {" + ",".join(places) + "};"]
    (output / "vergil_player_data.h").write_text("\n".join(L) + "\n", encoding="ascii")
    return n, len(cmds), len(rows_c), len(flat)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("iso", type=Path)
    ap.add_argument("--output", type=Path, required=True)
    a = ap.parse_args()
    a.output.mkdir(parents=True, exist_ok=True)
    with Iso9660(a.iso) as iso:
        gdata = AfsArchive(iso, "GDATA.AFS")
        e = gdata.entries[CHARACTER_SLOT]
        pac = pac_list(iso.read_file("GDATA.AFS", e["offset"], e["size"]))
        exe = iso.read_file("SLUS_213.61")
        motions = write_motions(iso, gdata, a.output)
    elf = a.output / "_vp_elf.bin"
    elf.write_bytes(exe)
    try:
        counts = write_data(pac, exe, reader(elf), a.output)
    finally:
        elf.unlink()
    print(f"Vergil (pl001): {motions} motions, {counts[0]} scripts, {counts[1]} commands, {counts[2]} caps, "
          f"{counts[3]} records -> {a.output}")


if __name__ == "__main__":
    main()
