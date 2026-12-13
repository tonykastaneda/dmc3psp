#!/usr/bin/env python3
"""Mission Select's Gallery, from the player's disc into build/testroom/GALLERY.BIN and gallery_runtime.h (never
committed).

    python tools/prepare_gallery.py <iso> --output build/testroom/GALLERY.BIN --header build/testroom/generated/gallery_runtime.h

CUIDGallery (vtable 0x615b60: FUN_00520310) lists ten categories (0x5e14b0, 16 bytes each: {s32 picture table or -1,
s16 unlock bit (a video's), s8 pad, s8 its name's row on the list's lettering, u32 its description (message), u32 a
video's movie table entry (0x58e1f0)}). A picture table (0x5e1560 + table x 0x168: 30 of {s16 unlock bit, s16 0, u32
file id, u32 caption}; 0x5e1550 the counts) names each picture's file: ids 7140-7195 are GDATA 3805 on, one each
(FUN_004392b0's words); the notice pictures 3800-3831 its own list (NOTICE_SLOTS). A picture file is a MOD (one quad)
and a 512 x 512 texture. GALLERY.BIN: 'GAL1', u32 count, then per picture {u32 width, height, palette, pixels; f32 u0,
v0, u1, v1, x0, y0, x1, y1} (offsets from the file's start), then the palettes and T8 pixels.
"""
import argparse
import struct
from pathlib import Path

from dmc3_image import AfsArchive, Iso9660
from gen_enemy_ai import Elf
from prepare_menu import split_pac, textures, is_textures, mod_quads, t8

CATEGORIES, TABLES, COUNTS = 0x5E14B0, 0x5E1560, 0x5E1550
# The notice pictures' files (ids 3800 + 2k by FUN_004392b0's words, English): GDATA slots.
NOTICE_SLOTS = {3800: 3034, 3802: 3042, 3804: 3050, 3806: 3058, 3808: 3066, 3810: 3074, 3812: 3082, 3814: 3090,
                3816: 3098, 3818: 3106, 3820: 3114, 3823: 3123, 3825: 3125, 3827: 3127, 3829: 3129, 3831: 3131}
# The videos' movie table entries -> MDATA1.AFS entries (the archive's own names: Omake0-3, dmc3_jump, LoopDemo).
MOVIE_FILES = {1: "GALLERY_LOOPDEMO", 12: "GALLERY_OMAKE0", 13: "GALLERY_OMAKE1", 14: "GALLERY_OMAKE2", 15: "GALLERY_OMAKE3",
               16: "GALLERY_JUMP"}


def slot_of(file_id):
    if 7140 <= file_id <= 7195:
        return 3805 + file_id - 7140
    return NOTICE_SLOTS[file_id]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("iso", type=Path)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--header", type=Path, required=True)
    a = ap.parse_args()
    with Iso9660(a.iso) as iso:
        elf = Elf(iso.read_file("SLUS_213.61", 0, iso.files["SLUS_213.61"]["size"]))
        afs = AfsArchive(iso, "GDATA.AFS")
        read = lambda slot: iso.read_file("GDATA.AFS", afs.entries[slot]["offset"], afs.entries[slot]["size"])
        signed = lambda v, bits: v - (1 << bits) if v & (1 << (bits - 1)) else v
        cats = []
        for k in range(10):
            w = [elf.word(CATEGORIES + 16 * k + 4 * i) for i in range(4)]
            cats.append((signed(w[0], 32), signed(w[1] & 0xFFFF, 16), (w[1] >> 24) & 0xFF, w[2], w[3]))
        tables, pictures = [], []
        for t in range(4):
            count = elf.word(COUNTS + 4 * t)
            items = []
            for i in range(count):
                bit = signed(elf.word(TABLES + t * 0x168 + 12 * i) & 0xFFFF, 16)
                file_id = elf.word(TABLES + t * 0x168 + 12 * i + 4)
                parts = split_pac(read(slot_of(file_id)))
                quad = mod_quads(parts[0])[0]
                w_, h_, rgba = textures(next(p for p in parts if is_textures(p)))[0]
                items.append((bit, len(pictures)))
                pictures.append((w_, h_, rgba, quad[1:]))
            tables.append(items)
    blob = bytearray(b"GAL1" + struct.pack("<I", len(pictures)))
    table_at = len(blob)
    blob += bytes(48 * len(pictures))
    for k, (w, h, rgba, quad) in enumerate(pictures):
        palette, pixels = t8(w, h, rgba)
        pal_at = len(blob); blob += palette
        pix_at = len(blob); blob += pixels
        struct.pack_into("<4I8f", blob, table_at + 48 * k, w, h, pal_at, pix_at, *quad)
    a.output.write_bytes(blob)
    lines = ["/* Generated from the disc by tools/prepare_gallery.py (the Gallery's tables, SLUS_213.61) */", "#pragma once",
             "typedef struct { signed char table; short bit; unsigned char row; unsigned short text; const char *movie; } GalleryCategory;",
             "typedef struct { short bit; unsigned char picture; } GalleryItem;",
             "static const GalleryCategory gallery_categories[10] = {" + ",".join(
                 '{%d,%d,%d,%d,%s}' % (t, b, r, txt, f'"MOVIES/{MOVIE_FILES[m]}.MOV"' if t < 0 and m in MOVIE_FILES else "0")
                 for t, b, r, txt, m in cats) + "};",
             "static const unsigned char gallery_counts[4] = {" + ",".join(str(len(t)) for t in tables) + "};",
             "static const GalleryItem gallery_items[4][30] = {" + ",".join(
                 "{" + ",".join("{%d,%d}" % it for it in t) + "}" for t in tables) + "};"]
    a.header.write_text("\n".join(lines) + "\n")
    print(f"GALLERY.BIN: {len(blob):,} bytes, {len(pictures)} pictures")


if __name__ == "__main__":
    main()
