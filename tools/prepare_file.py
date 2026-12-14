#!/usr/bin/env python3
"""Status > File, read from the player's disc into build/testroom/FILE.BIN and file_runtime.h.

The game's CUIDStatusFile (vtable 0x60ddf0: update FUN_0042d6b0) is the index: six rows (0 items, 1 enemies, 2 devil
arms, 3 guns, 4 styles, 5 library), each described by 0x5c1840[row] (20000-20005 in id870 = GDATA 2719). A row opens
CUIDStatusFileSec (0x60ed50: update FUN_00452ac0) on that section: its categories (0x5cbbd0[mode][section] of them,
mode 0 Dante) each with entries of 16 bytes (FUN_00456390, by section and category):
  +0 the name's texture and row in the category's name file (id 0x5c9a20[mode][section][category]: 256 x 32 strips),
  +2 the icon's texture and cell in its icon file (id 0x5c9ab0[...]: 32 x 32 cells, 8 a row),
  +4 the description (a message of id880 = GDATA 2760), +8 what cross opens (a page file, 5500-5999 and 6900-6999
  a move's IPU film), +0xc the rule that unlocks it (FUN_00456e90).
The category's own text is 0x5c9990[section][category]. FILE.BIN holds the name and icon files' textures:
  'FIL1', u32 count, then {u32 offset, size} a file; a file: u32 texture count, {u32 width, height, palette, pixels}
  (offsets from the file's start), then the palettes and pixels (T8).
"""
import argparse
import re
import struct
import unicodedata
from pathlib import Path

from dmc3_image import AfsArchive, Iso9660
from prepare_map import Exe, align
from prepare_menu import split_pac, textures, is_textures, t8

GP = 0x620170
SECTIONS = 6
SEC_FILE = 2760   # id880 for Dante in English (0x5c8650[0][1])
# The name and icon files' ids to GDATA (FUN_004392b0; 885 is by the mode, 0x5c86d0[0][1]).
FILE_SLOTS = {885: 2779, 887: 2786, 888: 2792, 829: 2664, 828: 2663, 890: 2799, 848: 2706, 850: 2707, 851: 2708,
              826: 2658, 892: 2812, 837: 2698, 839: 2699, 891: 2806, 896: 2813, 861: 2709, 863: 2711, 865: 2713,
              846: 2704, 866: 2714, 867: 2715, 842: 2702, 845: 2703, 868: 2716}


def c_string(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


def entry_tables(exe):
    """FUN_00456390 for mode 0: (count of a category, its first record)."""
    return {
        0: (lambda c: exe.s32(0x5c9b40 + 4 * c), lambda c: 0x5c9b50 + c * 11 * 0x20),
        1: (lambda c: exe.s32(GP - 0x5cb0 + 4 * c), lambda c: 0x5c9f70 + c * 3 * 0x80),
        2: (lambda c: exe.s32(0x5ca270 + 4 * c), lambda c: 0x5ca2a0 + c * 7 * 0x20),
        3: (lambda c: exe.s32(0x5ca880 + 4 * c), lambda c: 0x5ca8b0 + c * 0x20),
        4: (lambda c: exe.s32(0x5ca9a0 + 4 * c), lambda c: 0x5ca9d0 + c * 5 * 0x50),
        5: (lambda c: exe.s32(0x5cb370 + 4 * c), lambda c: 0x5cb390 + c * 0x150),
    }


def messages(data):
    out = {}
    buttons = {"0": "SQUARE", "1": "TRIANGLE", "2": "SQUARE", "3": "X", "4": "R1", "5": "L1", "16": "X", "17": "O"}
    for m in re.finditer(rb"# Msg (\d+)\s*\n(.*?)# End", data, re.S):
        text = "".join(re.findall(r'"(.*?)"', m.group(2).decode("cp932", "replace"), re.S))
        text = text.replace("<HBR>", "").replace("<BR>", "\n")
        text = re.sub(r"<BTN (\d+)>", lambda b: buttons.get(b.group(1), "?"), text)
        text = re.sub(r"<[^>]*>", "", unicodedata.normalize("NFKC", text))
        out[int(m.group(1))] = text.encode("ascii", "replace").decode("ascii")
    return out


def pack_textures(data):
    sets = []
    for part in split_pac(data):
        if is_textures(part):
            sets += textures(part)
    blob = bytearray(struct.pack("<I", len(sets)))
    table = len(blob)
    blob += bytes(16 * len(sets))
    for i, (w, h, rgba) in enumerate(sets):
        palette, pixels = t8(w, h, rgba)
        pal_at = align(blob)
        blob += palette
        pix_at = align(blob)
        blob += pixels
        struct.pack_into("<4I", blob, table + 16 * i, w, h, pal_at, pix_at)
    align(blob)
    return bytes(blob)


def page_slot(page, films):
    """An entry's page file (+8) as GDATA (FUN_004392b0's words, English): the films (5500-5999, 6900-6999: IPU)
    are 3275 on in id order; the pictures' runs below. The items' (500-557, MOT models) have none here."""
    if page in films:
        return 3275 + films.index(page)
    for lo, hi, slot in ((6027, 6031, 3410), (6033, 6037, 3415), (6801, 6801, 3450), (7070, 7107, 3753), (7119, 7132, 3791)):
        if lo <= page <= hi:
            return slot + page - lo
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("iso", type=Path)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--header", type=Path, required=True)
    ap.add_argument("--pages", type=Path, help="the entries' picture pages (FILEPAGE.BIN, the Gallery's GAL1 layout)")
    ap.add_argument("--movies", type=Path, help="where the entries' films go (F<id>.MOV)")
    args = ap.parse_args()
    with Iso9660(args.iso) as iso:
        afs = AfsArchive(iso, "GDATA.AFS")
        read = lambda slot: iso.read_file("GDATA.AFS", afs.entries[slot]["offset"], afs.entries[slot]["size"])
        exe = Exe(iso.read_file("SLUS_213.61", 0, iso.files["SLUS_213.61"]["size"]))
        text = messages(read(SEC_FILE))
        files = sorted(set(FILE_SLOTS.values()))
        index = {slot: n for n, slot in enumerate(files)}
        blob = bytearray(struct.pack("<4sI", b"FIL1", len(files)))
        table = len(blob)
        blob += bytes(8 * len(files))
        for n, slot in enumerate(files):
            at = align(blob)
            chunk = pack_textures(read(slot))
            blob += chunk
            struct.pack_into("<2I", blob, table + 8 * n, at, len(chunk))
    args.output.write_bytes(blob)

    tables = entry_tables(exe)
    categories, entries, used = [], [], set()
    for s in range(SECTIONS):
        count, first = tables[s]
        for c in range(exe.s32(0x5cbbd0 + 4 * s)):
            names = FILE_SLOTS.get(exe.s16(0x5c9a20 + 2 * c + 0xc * s))
            icons = FILE_SLOTS.get(exe.s16(0x5c9ab0 + 2 * c + 0xc * s))
            text_id = exe.word(0x5c9990 + 4 * c + 0x18 * s)
            categories.append("{%d,%d,%d,%d,%d,%s}" % (s, len(entries), count(c), index.get(names, -1), index.get(icons, -1),
                                                       c_string(text.get(text_id, ""))))
            for k in range(count(c)):
                p = first(c) + 16 * k
                b = [exe.elf.byte(p + i) for i in range(4)]
                desc, page, rule = exe.word(p + 4), exe.s32(p + 8), exe.word(p + 12) & 0xffff
                used.add(desc)
                entries.append("{%d,%d,%d,%d,%d,0x%x,%d}" % (b[0], b[1], b[2], b[3], page, rule, desc))
    # The enemies' files by the class seen (FUN_00457580: 0x5c9910, 64 pairs of category and entry).
    seen = []
    for k in range(64):
        seen.append("{%d,%d}" % (exe.s8(0x5c9910 + 2 * k), exe.s8(0x5c9911 + 2 * k)))
    lines = ["/* Generated from the disc by tools/prepare_file.py (Status > File's tables, SLUS_213.61) */", "#pragma once",
             f"#define FILE_FILES {len(files)}", f"#define FILE_CATEGORIES {len(categories)}", f"#define FILE_ENTRIES {len(entries)}",
             "/* A category: section, first entry, entries, its name file and icon file in FILE.BIN, its text. */",
             "typedef struct { signed char section; short first, count; signed char names, icons; const char *text; } FileCategory;",
             "static const FileCategory file_categories[FILE_CATEGORIES] = {" + ",".join(categories) + "};",
             "/* An entry: name texture and row, icon texture and cell, its page's id, the rule (FUN_00456e90), its text id. */",
             "typedef struct { unsigned char name_tex, name_row, icon_tex, icon_cell; int page; unsigned short rule; unsigned short text; } FileEntry;",
             "static const FileEntry file_entries[FILE_ENTRIES] = {" + ",".join(entries) + "};",
             "static const signed char file_seen[64][2] = {" + ",".join(seen) + "};",
             "typedef struct { unsigned short id; const char *text; } FileText;",
             "static const FileText file_texts[] = {" + ",".join("{%d,%s}" % (i, c_string(text[i])) for i in sorted(used) if i in text) + "};",
             f"#define FILE_TEXTS {len([i for i in used if i in text])}"]
    # The entries' own pages (cross on one, CUIDStatusFileSec): a picture (a MOD and its texture, as the Gallery's)
    # or a move's IPU film (CUIDStatusFileIpu 0x615740).
    pages = sorted({int(e.split(",")[4]) for e in entries} - {0})
    films = [p for p in pages if 5500 <= p <= 5999 or 6900 <= p <= 6999]
    pictures, page_rows = [], []
    if args.pages or args.movies:
        from prepare_menu import mod_quads, t8 as t8_
        import prepare_movies
        with Iso9660(args.iso) as iso:
            afs = AfsArchive(iso, "GDATA.AFS")
            read = lambda slot: iso.read_file("GDATA.AFS", afs.entries[slot]["offset"], afs.entries[slot]["size"])
            for p in pages:
                slot = page_slot(p, films)
                if slot is None:
                    continue
                parts = split_pac(read(slot))
                if p in films:
                    if args.movies:
                        out = args.movies / f"F{p}.MOV"
                        if not out.exists():
                            args.movies.mkdir(parents=True, exist_ok=True)
                            prepare_movies.convert(f"F{p}", parts[0], out, fmt="ipu", silent=True)
                        page_rows.append("{%d,-1}" % p)
                elif args.pages and parts[0][:4] == b"MOD ":
                    quad = mod_quads(parts[0])[0]
                    w_, h_, rgba = textures(next(q for q in parts if is_textures(q)))[0]
                    page_rows.append("{%d,%d}" % (p, len(pictures)))
                    pictures.append((w_, h_, rgba, quad[1:]))
        if args.pages:
            pblob = bytearray(b"GAL1" + struct.pack("<I", len(pictures)))
            at0 = len(pblob)
            pblob += bytes(48 * len(pictures))
            for k, (w_, h_, rgba, quad) in enumerate(pictures):
                palette, pixels = t8_(w_, h_, rgba)
                pal_at = len(pblob); pblob += palette
                pix_at = len(pblob); pblob += pixels
                struct.pack_into("<4I8f", pblob, at0 + 48 * k, w_, h_, pal_at, pix_at, *quad)
            args.pages.write_bytes(pblob)
            print(f"FILEPAGE.BIN: {len(pblob):,} bytes, {len(pictures)} pictures, {len(films)} films")
    lines += ["/* The entries' pages: id, its picture in FILEPAGE.BIN (-1: a film, MOVIES/F<id>.MOV). */",
              "typedef struct { short id, picture; } FilePage;",
              f"#define FILE_PAGES {max(1, len(page_rows))}",
              "static const FilePage file_pages[FILE_PAGES] = {" + (",".join(page_rows) or "{0,-2}") + "};"]
    args.header.write_text("\n".join(lines) + "\n")
    print(f"FILE.BIN: {len(blob):,} bytes, {len(files)} files, {len(categories)} categories, {len(entries)} entries")


if __name__ == "__main__":
    main()
