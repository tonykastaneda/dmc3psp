#!/usr/bin/env python3
"""Export the SE's playable Vergil (CPlNewVergil, character 3) for Vergil mode: his motions as NVERGIL.BIN, his
scripts, command table, caps, attack records and config as new_vergil_data.h (docs/VERGIL_MODE.md).

The source is the player's own SLUS_213.61 disc. FUN_00204210(3) makes CPlNewVergil (vtable 0x615e70; set-up
FUN_00525e00, action dispatch FUN_0052a010). His character pack is by costume (FUN_00203640 / table 0x58e528):
GDATA 8 (pl019), 9 or 10, all laid out as pl001: chunk 5 the motion scripts, 6 / 7 the caps, 11 the config (+0x2844).
His motion files f are FUN_001af820(.., 3, f): the table 0x58e6d0[3] = 0x58e690 gives GDATA 84 + f for files 0-9 and
109 / 110 for 32 / 33 (scripts' banks 0-9, 32, 33). The command table is +0x2838 = 0x5e24c0 (FUN_00525e00); the
attack records 0x593af0[3]; byte 1 of a command (FUN_002458f0): 7 the usual moves, 6 the Devil Trigger form's
(+0x28a8 with +0x28a7, the costumes with +0x28b2: banks 7 / 8).

NVERGIL.BIN: 'NVM1', u32 count, then per motion {char name[12], u32 offset, size}, then the MOT data (each 16-aligned).

    python tools/prepare_new_vergil.py <iso> --output build/testroom --header build/testroom/generated/new_vergil_data.h
"""
import argparse
import re
import struct
from pathlib import Path

import prepare_vergil_player as pvp
from dmc3_image import AfsArchive, Iso9660
from mot_ps2 import parse_mot
from prepare_skinned_model import pac_list

CHARACTER_SLOT = 8
MOTION_SLOTS = {0: 84, 1: 85, 2: 86, 3: 87, 4: 88, 5: 89, 6: 90, 7: 91, 8: 92, 9: 93, 32: 109, 33: 110}
SCRIPT_BANKS = (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 32, 33)
COMMANDS = 0x5E24C0
CHARACTER_RECORDS = 0x593AF0 + 4 * 3   # the characters' bank table, character 3


def motion_name(f, i):
    return f"nv{f}-{i:02d}"


def write_motions(iso, gdata, path):
    rows, blobs = [], []
    for f, slot in MOTION_SLOTS.items():
        e = gdata.entries[slot]
        for index, raw in enumerate(pac_list(iso.read_file("GDATA.AFS", e["offset"], e["size"]))):
            if not raw or raw[4:7] != b"MOT":
                continue
            rows.append(motion_name(f, index))
            blobs.append(raw[:parse_mot(raw)["bytes_used"]])
    out = bytearray(b"NVM1" + struct.pack("<I", len(rows)))
    table = len(out)
    out += bytes(20 * len(rows))
    for k, (name, data) in enumerate(zip(rows, blobs)):
        while len(out) % 16:
            out.append(0)
        struct.pack_into("<12sII", out, table + 20 * k, name.encode(), len(out), len(data))
        out += data
    path.write_bytes(out)
    return len(rows)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("iso", type=Path)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--header", type=Path, required=True)
    a = ap.parse_args()
    with Iso9660(a.iso) as iso:
        gdata = AfsArchive(iso, "GDATA.AFS")
        e = gdata.entries[CHARACTER_SLOT]
        pac = pac_list(iso.read_file("GDATA.AFS", e["offset"], e["size"]))
        exe = iso.read_file("SLUS_213.61")
        motions = write_motions(iso, gdata, a.output / "NVERGIL.BIN")
    rec_table = struct.unpack_from("<I", exe, CHARACTER_RECORDS - pvp.EXE_BASE)[0]
    # The partner's export, at his constants; its names renamed to nv_ / Nv / NV_.
    pvp.motion_name = motion_name
    pvp.CONFIG_FLOATS = {"combo_turn": 0x0, "air_turn": 0xBC, "turn_234": 0x234, "turn_238": 0x238}   # chunk 11 is 0x2a0 here
    pvp.SCRIPT_BANKS, pvp.COMMANDS, pvp.RECORD_TABLE, pvp.RECORD_BANKS = SCRIPT_BANKS, COMMANDS, rec_table, 34
    pvp.INPUTS.update({"[R1 held] fwd(target) + press SQ": "VI_LOCK_FWD_SQ", "[R1 held] back(target) + press SQ": "VI_LOCK_BACK_SQ",
                       "[R1 held] fwd(locked) + press CIR": "VI_LOCK_FWD_CIR", "[R1 held] back(locked) + press CIR": "VI_LOCK_BACK_CIR",
                       "press TRI + charge TRI 90f release": "VI_CHARGE_TRI", "press SQ + charge SQ 90f": "VI_CHARGE_SQ"})
    tmp = a.header.parent / "_nv"
    tmp.mkdir(parents=True, exist_ok=True)
    elf = tmp / "_elf.bin"
    elf.write_bytes(exe)
    try:
        counts = write_data(pac, exe, elf, tmp)
    finally:
        elf.unlink()
    text = (tmp / "vergil_player_data.h").read_text(encoding="ascii")
    (tmp / "vergil_player_data.h").unlink()
    tmp.rmdir()
    text = re.sub(r"\bnanf\b", "0.0f", text)   # a record's unused style weights
    text = re.sub(r"\bvp_", "nv_", text)
    text = re.sub(r"\bVp", "Nv", text)
    text = re.sub(r"\bVP_", "NV_", text)
    text = re.sub(r"\bVI_", "NI_", text)
    text = text.replace("typedef enum { NI_TRI, NI_SQ, NI_CIR, NI_LOCK_FWD_TRI, NI_LOCK_BACK_TRI, NI_LOCK_FWD_SQ, NI_LOCK_BACK_SQ } NvInput;",
                        "typedef enum { NI_TRI, NI_SQ, NI_CIR, NI_LOCK_FWD_TRI, NI_LOCK_BACK_TRI, NI_LOCK_FWD_SQ, NI_LOCK_BACK_SQ, "
                        "NI_LOCK_FWD_CIR, NI_LOCK_BACK_CIR, NI_CHARGE_TRI, NI_CHARGE_SQ } NvInput;")
    text = text.replace("Generated by tools/prepare_vergil_player.py from the player's disc: CPlVergil's (pl001) data.",
                        "Generated by tools/prepare_new_vergil.py from the player's disc: CPlNewVergil's (pl019) data.")
    c9 = pac[9]   # the moves' config (+0x283c, chunk 9): Dark Slayer's tricks read +0x300-0x344 (FUN_00226f80)
    text += f"static const float nv_cfg9[{len(c9) // 4}] = {{" + ",".join((f"{v:.6f}f" if v == v else "0.0f") for v in struct.unpack_from(f"<{len(c9) // 4}f", c9)) + "};\n"
    cfg = pac[11]   # the weapons' config (+0x2844), read by the handlers at byte offsets: nv_cfg[offset / 4]
    text += f"static const float nv_cfg[{len(cfg) // 4}] = {{" + ",".join((f"{v:.6f}f" if v == v else "0.0f") for v in struct.unpack_from(f"<{len(cfg) // 4}f", cfg)) + "};\n"
    a.header.write_text(text, encoding="ascii")
    print(f"Vergil (CPlNewVergil): {motions} motions -> NVERGIL.BIN, {counts[0]} scripts, {counts[1]} commands, "
          f"{counts[2]} caps, {counts[3]} records -> {a.header}")


def write_data(pac, exe, elf, out):
    from command_table import reader
    return pvp.write_data(pac, exe, reader(elf), out)


if __name__ == "__main__":
    main()
