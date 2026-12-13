#!/usr/bin/env python3
"""The game's unlocks, from the player's disc (SLUS_213.61) into a local generated header (never committed).

    python tools/gen_unlocks.py <iso> --header build/testroom/generated/unlock_runtime.h

After a results screen (CSceneResult's FUN_0051e270), FUN_0051e770 sets the conditions met (21 bits, kept in
0x1d0de30 once shown): per mode 0-4 (Easy .. Dante Must Die), all 20 missions cleared as Dante (bit 2k) or Vergil
(2k + 1); all at S or better (0x1000 << (k - 1), k >= 1); all with every row S (0x10000 << (k - 1)); the Bloody
Palace's level 9999 (0x400 Dante, 0x800 Vergil). Game Over's Easy offer adds 0x100000 (FUN_005140d0). FUN_0051ee20
then sets each unlock bit (0x1d0de20[4], 128 bits) whose entry in the table at 0x5e1040 ({u32 conditions, s16 bit},
128 of them) has one of the new conditions. Mission Select reads the bits (FUN_004a1090): rows 0 Easy (bit 0), 2 Hard
(1), 3 Very Hard (2), 4 Dante Must Die (3), 5 Heaven or Hell (4), 6 Bloody Palace (11), 9 Gallery (9); Dante's
costumes 1-6 bits 14-19, Vergil's 1-4 bits 20-23 (by 0x5db320, the costume numbers). The rows' modes are 0x5db2d0.
"""
import argparse
import struct
from pathlib import Path

from dmc3_image import Iso9660
from gen_enemy_ai import Elf

TABLE = 0x5e1040
NOTICE_FILES = 0x5e1440   # each condition's notice picture (a file id, FUN_0051ef40)
COSTUMES = 0x5db320       # the costume numbers of Mission Select's costume list: Dante 7, Vergil 5


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("iso", type=Path)
    ap.add_argument("--header", type=Path, required=True)
    a = ap.parse_args()
    with Iso9660(a.iso) as iso:
        elf = Elf(iso.read_file("SLUS_213.61", 0, iso.files["SLUS_213.61"]["size"]))
    entries = []
    for i in range(128):
        mask = elf.word(TABLE + 8 * i)
        bit = elf.word(TABLE + 8 * i + 4) & 0xFFFF
        entries.append((mask, bit - 0x10000 if bit & 0x8000 else bit))
    costumes = [elf.word(COSTUMES + (i & ~3)) >> (8 * (i & 3)) & 0xFF for i in range(12)]
    notices = [elf.word(NOTICE_FILES + 4 * i) for i in range(21)]
    lines = ["/* Generated from the disc by tools/gen_unlocks.py (SLUS_213.61's unlock table) */", "#pragma once",
             "typedef struct { unsigned int conditions; short bit; } UnlockEntry;",
             "static const UnlockEntry unlock_table[128] = {" + ",".join("{0x%x,%d}" % e for e in entries) + "};",
             "/* Mission Select's costume lists (0x5db320): Dante's 7, then Vergil's 5 (costume numbers). */",
             "static const unsigned char unlock_costumes[12] = {" + ",".join(str(c) for c in costumes) + "};",
             "static const unsigned short unlock_notice_files[21] = {" + ",".join(str(n) for n in notices) + "};"]
    a.header.write_text("\n".join(lines) + "\n")
    print(f"{sum(1 for m, _ in entries if m)} unlocks -> {a.header}")


if __name__ == "__main__":
    main()
