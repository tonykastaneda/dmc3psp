"""Generate combat_data.h (Dante's scripts and commands) from the player's ISO.

Inputs, all from the disc: pl000's motion scripts (GDATA 0 chunk 5: tools/motion_scripts.py's scripts_of), Dante's
command table (SLUS_213.61 0x5a8e90: tools/command_table.py's rows_of), his weapons' config (chunk 11) and the
executable's tables. START_BLENDS below is our own table: each script's opening blend as the game's handlers request it
(their FUN_002500d0 calls' mode / frames, read from the code; docs/MOVESET_RE.md).

Emits, for the scripts the test room plays:
  - the runtime motion name and an event list in motion frames:
      EV_ACTIVE  a=1/0   window 0 byte 1 bit 0x80 (attack active, +0x24ed); b: byte 0 bit 0 (+0x24d1)
                         | byte 1 bit 0x40 (the second blade active)
      EV_HIT     a=n     window 0 byte 2 0x2n (FUN_002e21a0: discrete hit,
                         e.g. each stab of Million Stab)
      EV_GATE    a=n, b=state   window 1: 0x3n -> 1 buffer, 0x2n -> 0
                         closed, 0x1n -> 2 open (player+0x24dd[n])
      EV_CAP     a=cap, b=frames (255: held)   ops 0x10-0x1F: a cap of his on (gen_dante_caps.py)
      EV_ATTACK  a=record   ops 6 / 7: the attack record his caps hit with
  - the Rebellion / Swordmaster-Rebellion / Trickster commands in table order (the
    order the game walks them in FUN_002458f0).
"""
import argparse
import csv
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from moveset_phases import ACTIONS, WEAPON_NAMES

SCRIPTS = ["18:4", "18:5", "18:6", "18:7",
           # Release by the gauge's level (FUN_0027d9f0 / 0027e130, combat.c release_script)
           "24:37", "24:38", "24:39", "24:41", "24:42", "24:43", "24:45", "24:47",
           "24:49", "24:50", "24:51", "24:53", "24:54", "24:55", "24:57", "24:59",
           # Dante hit: flinches 1:0 / 1:15 / 1:1, heavy 1:2 / 1:3, getting up 1:7 / 1:9, recovery 1:6, landing 1:14
           "1:0", "1:15", "1:1", "1:2", "1:3", "1:7", "1:9", "1:6", "1:14",   # Twosome Time's other set (+0x3c6d = 1, table 0x595564)
           "3:3", "3:4", "3:5", "3:6", "3:7", "3:8", "3:9", "3:10", "3:11",
           "3:14", "3:15", "3:16", "3:17", "3:19",
           "13:0", "13:19", "13:13", "13:12", "13:17",
           "3:46", "3:47", "3:48", "3:49", "3:50", "3:51", "3:52", "3:53",
           "13:18", "13:20", "13:7", "13:8", "13:9", "13:10",
           # Trickster (GDATA 43): dash fwd/back/left/right, the same from the
           # second chained dash on, fwd after fwd, Sky Star, Air Trick
           # (ground / air), Wall Hike and its flip off the wall.
           "23:0", "23:1", "23:2", "23:3", "23:24", "23:25", "23:26", "23:27", "23:17",
           "23:11", "23:15", "23:16", "23:5", "23:6",
           # Royalguard block states' first scripts (FUN_00224850, FUN_00225a00).
           "24:0", "24:4", "2:0", "2:1", "2:2", "2:3", "25:0", "26:0", "3:13", "3:42", "24:5", "24:30", "24:31"]

INPUTS = {  # command_table.csv input_text -> C enum
    "press TRI": "IN_TRI", "press CIR": "IN_CIR",
    "[R1 held] fwd + press TRI": "IN_LOCK_FWD_TRI", "[R1 held] back + press TRI": "IN_LOCK_BACK_TRI",
    "[R1 held] fwd + press CIR": "IN_LOCK_FWD_CIR", "[R1 held] back + press CIR": "IN_LOCK_BACK_CIR",
    "press TRI + charge TRI 90f release": "IN_CHARGE_TRI",
    "mash TRI >6x (gap<=13f)": "IN_MASH_TRI", "mash CIR >6x (gap<=13f)": "IN_MASH_CIR",
    "[R1 held] fwd(target) + press CIR": "IN_LOCK_TARGET_CIR",
    "press SQ": "IN_SQ", "press SQ + charge SQ 90f release": "IN_CHARGE_SQ",
    "mash SQ >6x (gap<=13f)": "IN_MASH_SQ", "mash CIR >2x (gap<=9f)": "IN_MASH_CIR_SHORT",
    "[Artemis equipped] hold SQ + charge SQ 0f release": "IN_RELEASE_SQ",
    "[Artemis equipped] hold CIR + charge CIR 0f release": "IN_RELEASE_CIR",
}
GAME_STYLES = {"2", "3"}  # weapon-independent style rows emitted: Trickster, Royalguard
ADV = {"end": 0, "flag1": 2, "flag2": 3, "land": 4, "mash": 5, "charge": 6, "timer": 7, "stance": 8, "shot": 9, "pattern": 10}
BTN = {"TRI": "BTN_TRI", "CIR": "BTN_CIR", "SQ": "BTN_SQ"}
POSTURE = {"ground": "POSTURE_GROUND", "air": "POSTURE_AIR", "both": "POSTURE_BOTH"}


def runtime_name(f, i):
    if f <= 2:
        return f"{f + 2}-{i:02d}"
    if f == 3:
        return f"rb-{i:02d}"
    return f"s{20 + f}-{i:02d}"


def events(script):
    frame, out, motion, start = 0, [], None, -1
    for op in script["ops"]:
        raw = bytes.fromhex(op.get("raw", "") or "")
        if op["op"] == 0:
            if op["wait"] == 0x7FFF:
                break
            frame = op["wait"]
        elif op["op"] == 1 and motion is None:
            lay = [l for l in op["def"]["layers"] if l["layer"] == 0]
            motion = runtime_name(lay[0]["file"], lay[0]["index"])
            start = -1 if op["frame"] == 0x7FFF else op["frame"]
        elif op["op"] == 3:
            # b: window 0 byte 0 bit 0 (+0x24d1, the Nevan swings' effect cue) | byte 1 bit 0x40 (+0x24ed, the
            # second blade's, Rudra's: FUN_00296ae0)
            out.append((frame, "EV_ACTIVE", 1 if raw[2] & 0x80 else 0, (raw[1] & 1) | (raw[2] & 0x40)))
            out.append((frame, "EV_PLACE", raw[2] & 0x3F, 0))  # weapon placement state, +0x24d2
            if raw[5]:   # window 0 byte 4 -> player+0x24d5 (one-shot; handlers branch on it)
                out.append((frame, "EV_FLAG", raw[5], 0))
            if raw[3] & 0xF0 == 0x20:
                out.append((frame, "EV_HIT", raw[3] & 0xF, 0))
        elif op["op"] in (6, 7) and len(raw) > 1:
            out.append((frame, "EV_ATTACK", raw[1], 0))   # the attack record its caps hit with (player's table)
        elif 0x10 <= op["op"] <= 0x1F and len(raw) >= 4:
            # caps on (FUN_00255790's op 0x10 + n - 1: n caps, a u16 duration, the caps; tools/gen_dante_caps.py)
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


# Each script's opening blend, in frames (START_BLENDS): the PS2's requests (FUN_002500d0 -> FUN_00254e80 -> FUN_00255420)
# as read from Dante's handlers (0x21d000-0x2ea700): the call's mode / frames, or the script's first op 1 when the call
# leaves them; mode 0 is 0 frames. Trickster's dashes take 3 (FUN_00225c90). See start_blends() for how it was read.
START_BLENDS = {
    "0:0": 10, "0:1": 5, "0:2": 5, "0:3": 0, "0:4": 0, "0:5": 0, "0:6": 0, "0:9": 0, "0:10": 0, "0:11": 5,
    "0:12": 0, "0:13": 0, "0:14": 0, "0:17": 0, "0:18": 0, "0:19": 0, "0:30": 5, "0:31": 0, "0:32": 0, "0:33": 0,
    "0:34": 0, "0:35": 0, "0:36": 5, "0:38": 3, "0:39": 3, "0:40": 5, "0:42": 0, "0:50": 0, "0:51": 5, "0:52": 0,
    "0:58": 0, "1:0": 0, "1:1": 0, "1:2": 0, "1:3": 0, "1:4": 0, "1:5": 0, "1:6": 0, "1:7": 0, "1:9": 0,
    "1:11": 0, "1:13": 0, "1:14": 3, "1:15": 0, "1:16": 0, "1:26": 0, "1:27": 0, "1:30": 0, "1:31": 0, "2:0": 5,
    "2:1": 5, "2:2": 5, "2:3": 5, "3:1": 0, "3:3": 5, "3:4": 0, "3:5": 0, "3:6": 0, "3:7": 0, "3:8": 0,
    "3:9": 0, "3:10": 0, "3:11": 3, "3:13": 0, "3:14": 0, "3:15": 0, "3:16": 0, "3:17": 0, "3:18": 0, "3:19": 0,
    "3:29": 0, "3:31": 0, "3:32": 5, "3:40": 0, "3:41": 0, "3:42": 0, "3:46": 0, "3:47": 0, "3:48": 0, "3:49": 0,
    "3:50": 0, "3:51": 0, "3:52": 0, "3:53": 0, "4:1": 0, "4:3": 0, "4:4": 0, "4:5": 0, "4:6": 0, "4:7": 0,
    "4:8": 0, "4:10": 0, "4:11": 0, "4:19": 0, "4:22": 0, "4:23": 0, "4:24": 0, "4:25": 0, "4:26": 0, "4:27": 0,
    "4:29": 0, "4:30": 0, "4:31": 0, "5:1": 0, "5:3": 0, "5:4": 0, "5:5": 0, "5:6": 0, "5:7": 0, "5:8": 0,
    "5:9": 0, "5:10": 0, "5:11": 0, "5:17": 0, "5:18": 0, "5:19": 0, "5:20": 0, "5:21": 0, "5:22": 0, "5:23": 0,
    "5:25": 0, "5:26": 0, "5:30": 0, "6:0": 5, "6:1": 5, "6:3": 0, "6:4": 10, "6:5": 10, "6:6": 10, "6:7": 10,
    "6:8": 10, "6:9": 10, "6:10": 10, "6:11": 0, "6:12": 0, "6:14": 0, "6:15": 0, "6:16": 5, "6:17": 0, "6:19": 0,
    "6:20": 0, "6:21": 5, "6:23": 5, "6:24": 5, "6:25": 0, "6:26": 0, "6:27": 0, "6:30": 0, "6:33": 10, "6:34": 0,
    "6:35": 0, "6:36": 0, "6:40": 0, "6:41": 0, "6:42": 0, "6:43": 0, "6:53": 10, "6:57": 10, "6:59": 5, "7:1": 0,
    "7:3": 3, "7:4": 0, "7:5": 0, "7:7": 0, "7:8": 0, "7:9": 0, "7:10": 0, "7:11": 0, "7:12": 0, "7:13": 0,
    "7:14": 3, "7:15": 0, "7:16": 0, "7:17": 0, "7:24": 3, "7:25": 3, "7:27": 3, "7:28": 3, "7:29": 3, "7:30": 0,
    "7:31": 0, "7:32": 0, "7:33": 0, "7:34": 3, "7:40": 0, "7:45": 0, "7:46": 0, "7:47": 0, "7:48": 0, "7:49": 0,
    "7:50": 0, "7:51": 0, "7:52": 0, "7:53": 0, "7:54": 0, "7:55": 0, "7:56": 0, "7:57": 0, "7:58": 0, "7:59": 0,
    "7:60": 0, "8:0": 0, "8:1": 0, "8:33": 0, "8:34": 0, "8:39": 0, "8:55": 0, "9:0": 10, "10:3": 0, "10:4": 0,
    "10:13": 0, "13:0": 1, "13:4": 0, "13:5": 0, "13:7": 0, "13:8": 0, "13:9": 0, "13:10": 0, "13:11": 3, "13:12": 3,
    "13:13": 3, "13:15": 5, "13:17": 0, "13:18": 0, "13:19": 3, "13:20": 0, "13:21": 0, "14:0": 3, "14:1": 0, "14:2": 5,
    "14:3": 0, "14:4": 5, "14:5": 5, "14:6": 5, "14:7": 0, "14:8": 0, "14:10": 0, "14:11": 0, "15:0": 0, "15:1": 0,
    "15:2": 0, "15:3": 0, "15:4": 0, "15:5": 0, "15:6": 0, "15:7": 0, "15:8": 0, "15:9": 0, "15:10": 0, "16:0": 0,
    "16:1": 0, "16:3": 0, "16:4": 0, "16:5": 0, "16:7": 0, "16:8": 0, "16:9": 0, "16:10": 0, "16:20": 0, "16:21": 0,
    "16:22": 0, "17:0": 5, "17:1": 3, "17:2": 0, "17:3": 0, "17:4": 0, "17:5": 0, "17:6": 5, "17:7": 0, "17:8": 3,
    "17:9": 3, "17:10": 0, "17:11": 0, "18:15": 0, "18:16": 0, "18:17": 0, "18:18": 0, "19:0": 5, "19:1": 0, "19:2": 0,
    "19:3": 0, "19:4": 0, "19:5": 0, "20:2": 0, "20:3": 5, "20:4": 0, "21:0": 10, "21:1": 0, "22:0": 0, "22:1": 0,
    "22:2": 0, "22:3": 0, "23:0": 3, "23:1": 3, "23:2": 3, "23:3": 3, "23:5": 5, "23:6": 0, "23:7": 5, "23:8": 0,
    "23:9": 5, "23:10": 0, "23:11": 3, "23:15": 5, "23:16": 5, "23:17": 3, "23:24": 3, "23:25": 3, "23:26": 3, "23:27": 3,
    "24:0": 0, "24:1": 0, "24:2": 0, "24:3": 0, "24:4": 0, "24:6": 0, "24:7": 0, "24:8": 0, "24:9": 0, "24:10": 5,
    "24:11": 0, "24:12": 0, "24:14": 0, "24:15": 0, "24:16": 0, "24:17": 0, "24:18": 0, "24:19": 0, "24:20": 0, "24:30": 0,
    "24:31": 0, "24:32": 0, "24:33": 0, "24:34": 0, "24:35": 0, "24:37": 0, "24:38": 0, "24:39": 0, "24:40": 0, "24:41": 0,
    "24:42": 0, "24:43": 0, "24:45": 0, "24:46": 0, "24:47": 0, "24:49": 0, "24:50": 0, "24:51": 0, "24:52": 0, "24:53": 0,
    "24:54": 0, "24:55": 0, "24:57": 0, "24:58": 0, "24:59": 0, "25:0": 5, "25:1": 5, "26:1": 0, "26:2": 5, "32:1": 8,
}


def start_blends(moveset, scripts):
    """Blend frames each script starts with, from the PS2's requests (FUN_002500d0 -> FUN_00254e80 -> FUN_00255420):
    the call's mode / frames (p6 / p7), or the script's first op 1 bytes 2 / 3 when the call leaves them (0xff);
    mode 0 forces 0 frames, and mode 1 passes 0 frames in every Dante call. Dante's handlers only
    (0x21d000-0x2ea700). A script requested with different blends by different branches takes the blend
    (an approximation: those branches aren't followed)."""
    import csv as _csv
    def op1_bytes(key):
        for o in scripts[key]["ops"]:
            if o["op"] == 1:
                raw = bytes.fromhex(o["raw"])
                return raw[2], raw[3]
        return 0, 0
    found = {}
    for c in _csv.DictReader((moveset / "motion_calls.csv").open()):
        f = int(c["function"], 16)
        if not (0x21D000 <= f < 0x2EA700) or not c["bank"].isdigit() or not c["index"].isdigit():
            continue
        key = f"{c['bank']}:{c['index']}"
        if key not in scripts:
            continue
        p6, p7 = c["p6"].strip(), c["p7"].strip()
        mode, frames = op1_bytes(key)
        if p6.isdigit():
            mode = int(p6)
            if p7.lstrip("-").isdigit():
                frames = int(p7)
            elif mode == 2:
                continue   # frames from a variable: not resolved
        elif p6:
            continue
        found.setdefault(key, set()).add(0 if mode == 0 else frames)
    out = {k: max(v) for k, v in found.items()}
    # Trickster's dashes (FUN_00225c90): Ghidra drops the 7th argument of three of its four requests (mode 2);
    # the fourth passes 3 frames, taken for all.
    for i in (0, 1, 2, 3, 17, 24, 25, 26, 27):
        out.setdefault(f"23:{i}", 3)
    return out


def air_values(spec, cfg):
    """(speed, speed accel, vy, gravity) per frame from a moveset_phases air spec."""
    if spec is None:
        return None
    rd = lambda off: struct.unpack_from("<f", cfg, off)[0]
    if spec[0] == "cfg":
        return (rd(spec[1]), rd(spec[2]), rd(spec[3]), rd(spec[4]))
    if spec[0] == "vy":
        return (0.0, 0.0, rd(spec[1]), rd(spec[2]))
    return tuple(spec[1:5])


def weapon_of(rows, action):
    for c in rows:
        if c["action"] == str(action) and c["weapon"] not in ("-1", "128"):
            return int(c["weapon"])
    return -1


def build_moves(rows, weapon_cfg):
    """Flatten ACTIONS into MOVE_G_n phases; loops and charge tiers get their own."""
    moves, first = [], {}

    def add(p, name, is_gun, next_ref):
        i = len(moves)
        moves.append(dict(p=p, name=name, gun=is_gun, next=next_ref, loop=-1, lock=-1, moving=-1, tiers=[-1, -1, -1], tier_start=[-1.0] * 3))
        return i

    for action, phases in sorted(ACTIONS.items()):
        w = weapon_of(rows, action) if action < 250 else 5   # 250-252: Twosome Time's ways (Ebony & Ivory)
        name = WEAPON_NAMES.get(w, "ROYALGUARD" if action >= 190 else "MOVE")
        is_gun = w >= 5
        ids = []
        for p in phases:
            ids.append(add(p, name, is_gun, None))
        for k, i in enumerate(ids):
            moves[i]["next"] = ids[k + 1] if k + 1 < len(ids) else None
        for k, i in enumerate(ids):
            p = moves[i]["p"]
            if p.loop:
                from moveset_phases import P
                lp = P(p.loop, adv="mash", start=p.loop_start, loop=p.loop, loop_start=p.loop_start, btn=p.btn, auto=p.auto, shot=p.shot)
                j = add(lp, name, is_gun, moves[i]["next"])
                moves[j]["loop"] = j
                moves[i]["loop"] = j
            if p.lock:
                from moveset_phases import P
                j = add(P(p.lock, adv=p.adv, frames=p.frames, refire=p.refire, shot=p.shot, layered=p.layered), name, is_gun, moves[i]["next"])
                moves[i]["lock"] = j
            if p.moving:
                from moveset_phases import P
                after = moves[moves[i]["next"]]["next"] if moves[i]["next"] is not None else None
                j = add(P(p.moving[0], speed=p.moving[1]), name, is_gun, after)
                moves[i]["moving"] = j
            for t, (script, start) in enumerate(p.tiers):
                from moveset_phases import P
                j = add(P(script, start=start), name, is_gun, moves[i]["next"])
                moves[i]["tiers"][t] = j
                moves[i]["tier_start"][t] = start
        first[action] = ids[0]
    return moves, first, weapon_cfg


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", type=Path, required=True, help="the player's own disc image")
    ap.add_argument("--out", type=Path, required=True)
    a = ap.parse_args()
    import tempfile
    import motion_scripts, command_table
    from dmc3_image import AfsArchive, Iso9660
    from dmc3_pac import PacReader
    with Iso9660(a.iso) as iso:
        m = AfsArchive(iso, "GDATA.AFS").entries[0]   # pl000.pac
        read_at = lambda o, n: iso.read_file("GDATA.AFS", m["offset"] + o, n)
        pac = PacReader(read_at, m["size"])
        scripts = motion_scripts.scripts_of(read_at(pac.entries[5]["offset"], pac.entries[5]["size"]))
        weapon_cfg = read_at(pac.entries[11]["offset"], pac.entries[11]["size"])
        moves_cfg = read_at(pac.entries[9]["offset"], pac.entries[9]["size"])
        elf = iso.read_file("SLUS_213.61")
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / "elf").write_bytes(elf)
        rows = command_table.rows_of(command_table.reader(Path(tmp) / "elf"))
    gen_moves, gen_first, _ = build_moves(rows, weapon_cfg)
    all_scripts = list(SCRIPTS)
    for m in gen_moves:
        if m["p"].script not in all_scripts:
            all_scripts.append(m["p"].script)
    L = ["/* Generated by tools/gen_combat_data.py from the DMC3 SE motion scripts",
         " * and command table -- do not edit. See docs/MOVESET_RE.md. */",
         "#ifndef DMC3PSP_TESTROOM_COMBAT_DATA_H", "#define DMC3PSP_TESTROOM_COMBAT_DATA_H", "",
         "typedef enum { EV_ACTIVE, EV_HIT, EV_GATE, EV_FLAG, EV_PLACE, EV_CAP, EV_ATTACK } ScriptEventKind;",
         "typedef struct { unsigned short frame; unsigned char kind, a, b; } ScriptEvent;",
         "typedef struct { const char *key, *motion; short start; short count; const ScriptEvent *events; short blend; } ScriptData;",
         ""]
    blends = START_BLENDS
    script_rows = []
    for i, key in enumerate(all_scripts):
        motion, start, ev = events(scripts[key])
        L.append(f"static const ScriptEvent script_events_{i}[] = {{ /* {key} */")
        L += [f"    {{{f}, {k}, {x}, {y}}}," for f, k, x, y in ev] or ["    {0, EV_ACTIVE, 0, 0},"]
        L.append("};")
        script_rows.append(f'    {{"{key}", "{motion}", {start}, {max(len(ev), 1)}, script_events_{i}, {blends.get(key, -1)}}},')
    L += ["", f"#define SCRIPT_DATA_COUNT {len(all_scripts)}", "static const ScriptData script_data[] = {"] + script_rows + ["};", ""]

    # Gun stance tables (FUN_00222e00): row = direction of travel against the aim
    # (FUN_00223e80: 0 fwd, 1 / 4 sides, 2 / 3 back, 5 still). Column 6 is the idle
    # with no target, 2 the level aim, 3 the level shot. FUN_00223fe0 picks 0 / 1
    # (target above) or 4 / 5 (below) by the pitch to the target and FUN_00222e00
    # plays it on the main track (+0x24c6 shows it) with column 2 on a second
    # track, blended by +0x2430: near 0 at a level target, so the pose is column 2.
    # (The up / down blend isn't ported.) A script's layer 1 is the upper body,
    # layer 0 the legs.
    phoff = struct.unpack_from("<I", elf, 0x1C)[0]
    _, seg_off, seg_va = struct.unpack_from("<III", elf, phoff)
    def script_motions(key):
        layers = [o for o in scripts[key]["ops"] if o["op"] == 1][0]["def"]["layers"]
        by = {l["layer"]: runtime_name(l["file"], l["index"]) for l in layers}
        return by.get(1, by[0]), by[0]
    L += ["/* [gun 0-4: E&I, shotgun, Artemis, Spiral, Kalina Ann][row]. */",
          "typedef struct { const char *idle, *aim, *shot, *legs, *aim_legs; } GunStanceRow;",
          "static const GunStanceRow gun_stance_rows[5][6] = {"]
    for bank, table in ((8, 0x594420), (9, 0x5944D0), (10, 0x594580), (11, 0x594630), (12, 0x5946E0)):
        L.append("    {")
        for r in range(6):
            cols = struct.unpack_from("<7I", elf, seg_off + table + r * 0x1C - seg_va)
            idle, legs = script_motions(f"{bank}:{cols[6]}")
            aim, aim_legs = script_motions(f"{bank}:{cols[2]}")
            shot, _ = script_motions(f"{bank}:{cols[3]}")
            L.append(f'        {{"{idle}", "{aim}", "{shot}", "{legs}", "{aim_legs}"}},')
        L.append("    },")
    L += ["};", ""]
    # Weapon placement (FUN_00293910): each weapon's table of records by state.
    # mode: 0 fixed to a bone, 255 hidden, else a weapon motion plays. owner: 0 Dante's
    # skeleton, nonzero the coat model's (player+0x6d10, FUN_00296190). Tables from each
    # class's setup (+0xe4). Guns with two models keep the second's at +0x30 (FUN_00293a20).
    u32 = lambda p: struct.unpack_from("<I", elf, seg_off + p - seg_va)[0]
    L += ["#define WEAPON_PLACE_STATES 56",
          "/* 0-4 melee, 5-9 guns. */",
          "static const WeaponPlace weapon_places[10][WEAPON_PLACE_STATES] = {"]
    for table in (0x596200, 0x5970C0, 0x596930, 0x597A70, 0, 0x597C60, 0x597E90, 0x5980B0, 0x5981B0, 0x598340):
        L.append("    {")
        for state in range(56):
            p = u32(table + state * 4) if table else 0
            if not (0x590000 <= p < 0x5B0000):
                L.append("        {255,0,0,{0,0,0},{0,0,0}},")
                continue
            b = elf[seg_off + p - seg_va:seg_off + p - seg_va + 0x30]
            pos = struct.unpack_from("<3f", b, 0x10)
            rot = struct.unpack_from("<3f", b, 0x20)
            L.append(f"        {{{b[0]},{b[2]},{b[3]},{{{pos[0]:.4f}f,{pos[1]:.4f}f,{pos[2]:.4f}f}},{{{rot[0]:.4f}f,{rot[1]:.4f}f,{rot[2]:.4f}f}}}},")
        L.append("    },")
    L += ["};", ""]
    # Two-model weapons keep the second's record at +0x30 of the same entry.
    for name, table in (("ivory_places", 0x597C60), ("rudra_places", 0x596930)):
        L += [f"static const WeaponPlace {name}[WEAPON_PLACE_STATES] = {{"]
        for state in range(56):
            p = u32(table + state * 4)
            if not (0x590000 <= p < 0x5B0000):
                L.append("    {255,0,0,{0,0,0},{0,0,0}},")
                continue
            b = elf[seg_off + p - seg_va:][:0x60]
            pos = struct.unpack_from("<3f", b, 0x40)
            rot = struct.unpack_from("<3f", b, 0x50)
            L.append(f"    {{{b[0]},{b[0x30]},{b[0x31]},{{{pos[0]:.4f}f,{pos[1]:.4f}f,{pos[2]:.4f}f}},{{{rot[0]:.4f}f,{rot[1]:.4f}f,{rot[2]:.4f}f}}}},")
        L += ["};", ""]
    L += ["typedef enum { IN_TRI, IN_CIR, IN_LOCK_FWD_TRI, IN_LOCK_BACK_TRI, IN_LOCK_FWD_CIR,",
          "               IN_LOCK_BACK_CIR, IN_CHARGE_TRI, IN_MASH_TRI, IN_MASH_CIR,",
          "               IN_LOCK_TARGET_CIR, IN_SQ, IN_CHARGE_SQ, IN_MASH_SQ, IN_MASH_CIR_SHORT,",
          "               IN_RELEASE_SQ, IN_RELEASE_CIR } CommandInput;",
          "typedef enum { POSTURE_GROUND = 1, POSTURE_AIR = 2, POSTURE_BOTH = 3 } Posture;",
          "/* gates: n, | 0x80 = optional, 0xff = none. after: action ids, 0 = none. */",
          "typedef struct {",
          "    unsigned char action, type, category, style; /* game style (0 SM, 1 GS, 2 TR, 3 RG); 0xff = any */",
          "    unsigned char weapon;  /* 0-4 melee, 5-9 guns, 0xff = any */",
          "    unsigned short flags;  /* 0x100 from neutral, 0x200 as a cancel, 0x400 extra check */",
          "    unsigned char posture, input;",
          "    unsigned char check;   /* [0xe]: FUN_0024b510 extra check when flags & 0x400 */",
          "    unsigned char gates[5], after[3];",
          "} CommandData;", "", "static const CommandData command_data[] = {"]
    n = 0
    for c in rows:
        style_row = c["type"] == "3" and c["weapon"] == "-1" and c["style"] in GAME_STYLES
        if (c["weapon"] == "-1" and not style_row) or c["weapon"] == "128" or c["input_text"] not in INPUTS:
            continue
        if c["posture"] not in POSTURE:
            continue
        gates, after = [], []
        for tok in c["conditions"].split():
            if tok.startswith("gate"):
                g = int(tok[4:].rstrip("?"))
                gates.append(g | (0x80 if tok.endswith("?") else 0))
            elif tok.startswith("after"):
                after.append(int(tok[5:]))
        gates += [0xFF] * (5 - len(gates))
        after += [0] * (3 - len(after))
        # FUN_00245f10 checks the style [0xd] for style moves and for any row with flag 0x800 (the charged
        # shots, Gunslinger's).
        style = c["style"] if c["type"] == "3" or int(c["flags"], 16) & 0x800 else "0xff"
        weapon = "0xff" if c["weapon"] == "-1" else c["weapon"]
        L.append(f"    {{{c['action']}, {c['type']}, {c['category']}, {style}, {weapon}, {c['flags']}, "
                 f"{POSTURE[c['posture']]}, {INPUTS[c['input_text']]}, {c['b_e']}, "
                 f"{{{', '.join(f'{x:#x}' for x in gates)}}}, {{{', '.join(map(str, after))}}}}}, /* row {c['row']} */")
        n += 1
    L += ["};", f"#define COMMAND_DATA_COUNT {n}", ""]
    # FUN_0024b510 cases 5/6/7/0xb: minimum height above the floor, from the
    # player config (archive chunk 9 at player+0x283c).
    cfg = moves_cfg   # chunk 9 (+0x283c), read from the disc above
    h = {k: struct.unpack_from("<f", cfg, off)[0] for k, off in ((5, 0x2F8), (6, 0x2FC), (7, 0x114), (11, 0x32C))}
    L += ["/* Extra check -> minimum height above the floor (cm), or <0 = not a height check (combat.c's command_min_height). */",
          "static const float command_min_heights[12] = {" + ", ".join(f"{h.get(k, -1.0):.1f}f" for k in range(12)) + "};", ""]
    # The generated phases' velocities, from the weapons' config (chunk 11): applied to the moves at start-up
    # (combat.c's combat_apply_air), so combat_moves_table.h holds only our own phase notes.
    L += ["typedef struct { short move, flag; float v[4]; } GenMoveAir;   /* move: MOVE_G_n's n; flag: 0 air_v, 1 flag_v */",
          "static const GenMoveAir gen_move_air[] = {"]
    for i, m in enumerate(gen_moves):
        for flag, spec in ((0, m["p"].air), (1, m["p"].flag_air)):
            v = air_values(spec, weapon_cfg)
            if v:
                L.append(f"    {{{i}, {flag}, {{{', '.join(f'{float(x):.4f}f' for x in v)}}}}},")
    L += ["};", "", "#endif", ""]
    a.out.write_text("\n".join(L), encoding="ascii")

    # Generated phases: combat_moves.h is the id list (combat.h), combat_moves_table.h
    # the MoveDef rows and action map (combat.c).
    ids = ", ".join(f"MOVE_G_{i}" for i in range(len(gen_moves)))
    (a.out.parent / "combat_moves.h").write_text(
        "/* Generated by tools/gen_combat_data.py from tools/moveset_phases.py. */\n"
        f"#define GEN_MOVE_IDS {ids},\n", encoding="ascii")
    ref = lambda i: "MOVE_NONE" if i is None or i < 0 else f"MOVE_G_{i}"
    fl = lambda v: f"{float(v):.4f}f"
    T = ["/* Generated by tools/gen_combat_data.py from tools/moveset_phases.py. */", "#ifdef GEN_MOVE_TABLE"]
    for i, m in enumerate(gen_moves):
        p = m["p"]
        air = air_values(p.air, weapon_cfg)
        flag_air = air_values(p.flag_air, weapon_cfg)
        f = [f'.script = "{p.script}"', f'.name = "{m["name"]}"', f".next = {ref(m['next'])}",
             f".next_on = {ADV[p.adv]}", f".start = {fl(p.start)}",
             f".reach = {0.0 if m['gun'] else 260.0:.1f}f", f".hit_kind = {'-1' if m['gun'] else 'HIT_LIGHT'}", f".gun = {int(m['gun'])}"]
        if m["lock"] >= 0:
            f.append(f".lock_move = {ref(m['lock'])}")
        if p.shot:
            f.append(f".shot = {p.shot}")
        if p.layered:
            f.append(".layered = 1")
        if p.flag_g:
            f.append(f".flag_g = {fl(p.flag_g)}")
        if p.stop_below:
            f.append(f".stop_below = {fl(p.stop_below)}")
        if p.hover:
            f.append(".hover = 1")
        if p.auto:
            f.append(f".auto_fire = {fl(p.auto)}")
        if p.auto_first:
            f.append(f".auto_first = {fl(p.auto_first)}")
        if p.auto_keep:
            f.append(".auto_keep = 1")
        if p.keep:
            f.append(f".keep_min = {fl(p.keep[0])}, .keep_speed = {fl(p.keep[1])}")
        if p.until_h:
            f.append(f".until_height = {fl(p.until_h)}")
            if p.until_falling:
                f.append(".until_falling = 1")
        if p.pattern_from:
            f.append(f".pattern_from = {fl(p.pattern_from)}")
        if p.mash:
            f.append(f".mash_gap = {fl(p.mash[0])}, .mash_presses = {p.mash[1]}")
        if m["moving"] >= 0:
            f.append(f".moving_move = {ref(m['moving'])}")
        if p.speed >= 0.0:
            f.append(f".set_speed = {fl(p.speed)}")
        if p.refire:
            f.append(f".refire = {fl(p.refire)}")
        if p.adv in ("mash", "charge", "pattern"):
            f.append(f".btn = {BTN[p.btn]}")
        if m["loop"] >= 0:
            f.append(f".loop_move = {ref(m['loop'])}")
        if p.frames:
            f.append(f".frames = {fl(p.frames)}")
        if p.tiers:
            f.append(".tiers = {" + ", ".join(ref(t) for t in m["tiers"]) + "}")
        if air:
            f.append(".air = 1")        # the velocities: gen_move_air in combat_data.h
        if flag_air:
            f.append(".flag_air = 1")
        T.append(f"    [MOVE_G_{i}] = {{{', '.join(f)}}},")
    T += ["#else", "static MoveId gen_action_move(int action) {", "    switch (action) {"]
    T += [f"    case {act}: return MOVE_G_{first};" for act, first in sorted(gen_first.items())]
    T += ["    default: return MOVE_NONE;", "    }", "}"]
    T += [f"static const unsigned char gen_actions[] = {{{', '.join(str(x) for x in sorted(gen_first))}}};", "#endif", ""]
    (a.out.parent / "combat_moves_table.h").write_text("\n".join(T), encoding="ascii")
    print(f"{len(all_scripts)} scripts, {n} commands, {len(gen_moves)} generated phases for {len(gen_first)} actions -> {a.out}")


if __name__ == "__main__":
    main()
