#!/usr/bin/env python3
"""Status > Map, read from the player's disc into build/testroom/MAP.BIN and map_runtime.h.

The game's CUIDStatusMap (vtable 0x610de0; docs in StandIns.md "Status"):
  - the areas a mission lists: 0x5d7970, four lists of 16 (by the mission: 1, 2, 3-13, 14 on; FUN_004953b0), an area
    shown once a room of it has been visited (FUN_00495040);
  - an area's name: message 0x5d6430[area] (21000.., in the frame's file id1908 = GDATA 2982), its map
    0x5d8940[area] (the backdrop id 1901 + map, GDATA 2974-2980), its map file id 0x5d64d0[area] (2000.. = GDATA
    2989..; 2200 and 2222 have variants, FUN_0048c410), its view 0x5d79f0[area] (x, y, -, scale);
  - an area's rooms 0x5d7560[area] (20 room indices, FUN_00495510), each with a record in 0x5d8d10[area] (room, visit
    word, visit bit, the map file's part; FUN_004955f0), a zoomed view in 0x5d7b90 (room, area, x, y, scale;
    FUN_004956a0) and a number 0x5dac90[room] (its name 30000 + number in GDATA 221, its picture id number + 1000);
  - the doors' markers: the map file's part 1, its meshes coloured by 0x5d9c50[area] (20 doors of 8 bytes: mesh,
    type, partner mesh, -, room, room; FUN_00495950 / FUN_004957a0).
A map file is a PAC: part 0 the frame, 1 the markers, then a room's MOD a part (MOD 2n, its textures 2n + 1).

MAP.BIN, little-endian, 16-byte aligned:
  'MAP1', u32 map count, u32 picture count, u32 0, then {u32 offset, size} a map, then {u32 offset, size} a picture
  map: u32 part count, u32 texture count, then {u32 width, height, palette, pixels} a texture (offsets from the map's
       start), then {u32 first mesh, mesh count} a part, then u32 mesh count and {u32 texture, first vertex, vertex count}
       a mesh, then u32 vertex count and {float u, v, x, y} a vertex (triangles, in the map's units, Y up)
  picture: u32 width, height, then floats u1, v1, x0, y0, x1, y1, then the 256-colour palette and the pixels
"""
import argparse
import re
import struct
import unicodedata
from pathlib import Path

from dmc3_image import AfsArchive, Iso9660
from gen_enemy_ai import Elf
from mod_ps2 import parse_mod
from mod_skeleton import parse_skeleton, parse_skin, strip_faces
from prepare_menu import split_pac, textures, is_textures, t8, mod_quads

GP = 0x620170
AREAS = 26
ROOMS = 147
FRAME_SLOT, ROOM_NAMES_SLOT = 2982, 221   # id1908 (the frame, area names) and the English global messages
BACKDROPS = list(range(2974, 2981))         # id 1901 + map (7)
# Map file ids to GDATA (FUN_004392b0's words, the high half); 2200 and 2222 by their variant tables 0x619dd8 /
# 0x5c8800 (FUN_0048c410): those are slots already.
MAP_SLOTS = {2000: 2989, 2007: 2990, 2100: 2991, 2106: 2992, 2110: 2993, 2116: 2994, 2120: 2995, 2128: 2996,
             2129: 2997, 2134: 2998, 2140: 2999, 2142: 3000, 2143: 3001, 2151: 3002, 2225: 3008, 2228: 3009,
             2232: 3010, 2237: 3011, 2238: 3012, 2300: 3013, 2400: 3014}
VARIANTS = {2200: 0x619dd8, 2222: 0x5c8800}


def signed(value, bits):
    return value - (1 << bits) if value >= 1 << (bits - 1) else value


class Exe:
    def __init__(self, data):
        self.elf = Elf(data)

    def word(self, a):
        return self.elf.word(a)

    def s32(self, a):
        return signed(self.elf.word(a), 32)

    def s16(self, a):
        return signed(self.elf.word(a & ~3) >> (16 if a & 2 else 0) & 0xffff, 16)

    def s8(self, a):
        return signed(self.elf.byte(a), 8)

    def real(self, a):
        return self.elf.real(a)


def message_texts(data):
    out = {}
    buttons = {"16": "X", "17": "O", "22": "Stick"}
    for m in re.finditer(rb"# Msg (\d+)\s*\n(.*?)# End", data, re.S):
        text = "".join(re.findall(r'"(.*?)"', m.group(2).decode("cp932", "replace"), re.S))
        text = text.replace("<HBR>", "").replace("<BR>", "\n")
        text = re.sub(r"<BTN (\d+)>", lambda b: buttons.get(b.group(1), "?"), text)
        text = unicodedata.normalize("NFKC", text)
        out[int(m.group(1))] = text.encode("ascii", "replace").decode("ascii")
    return out


def mod_triangles(mod):
    """Each mesh of a flat MOD: (texture, [(u, v, x, y)] in triangles)."""
    skeleton = parse_skeleton(mod)
    objects, _ = parse_mod(mod, split_submeshes=True)
    meshes = []
    for obj in objects:
        try:
            _, _, adc = parse_skin(mod, obj["bone_offset"], obj["weight_offset"], obj["vertex_count"], skeleton["bone_count"])
            faces = strip_faces(adc)
        except (ValueError, KeyError):
            faces = obj["faces"]
        texture = struct.unpack_from("<H", mod, obj["mesh_offset"] + 2)[0] if "mesh_offset" in obj else 0
        verts = []
        for face in faces:
            for v in face[:3]:
                verts.append((obj["uvs"][v][0], obj["uvs"][v][1], obj["positions"][v][0], obj["positions"][v][1]))
        meshes.append((texture, verts))
    return meshes


def align(blob):
    while len(blob) % 16:
        blob.append(0)
    return len(blob)


def pack_map(data):
    parts = split_pac(data)
    pairs = [(parts[k], parts[k + 1]) for k in range(0, len(parts) - 1, 2)
             if parts[k] is not None and parts[k][:4] == b"MOD " and is_textures(parts[k + 1])]
    tex_list, part_meshes = [], []
    for mod, tex in pairs:
        sets = textures(tex)
        base = len(tex_list)
        tex_list += sets
        part_meshes.append([(base + min(t, len(sets) - 1), verts) for t, verts in mod_triangles(mod)])
    blob = bytearray(struct.pack("<2I", len(part_meshes), len(tex_list)))
    tex_table = len(blob)
    blob += bytes(16 * len(tex_list))
    mesh_count = sum(len(m) for m in part_meshes)
    first = 0
    for meshes in part_meshes:
        blob += struct.pack("<2I", first, len(meshes))
        first += len(meshes)
    blob += struct.pack("<I", mesh_count)
    vertex = 0
    for meshes in part_meshes:
        for t, verts in meshes:
            blob += struct.pack("<3I", t, vertex, len(verts))
            vertex += len(verts)
    blob += struct.pack("<I", vertex)
    for meshes in part_meshes:
        for t, verts in meshes:
            for u, v, x, y in verts:
                blob += struct.pack("<4f", u, v, x, y)
    for i, (w, h, rgba) in enumerate(tex_list):
        palette, pixels = t8(w, h, rgba)
        pal_at = align(blob)
        blob += palette
        pix_at = align(blob)
        blob += pixels
        struct.pack_into("<4I", blob, tex_table + 16 * i, w, h, pal_at, pix_at)
    align(blob)
    return bytes(blob)


def pack_picture(data):
    parts = split_pac(data)
    (w, h, rgba), = textures(parts[1])[:1]
    _, u0, v0, u1, v1, x0, y0, x1, y1 = mod_quads(parts[0])[0]
    palette, pixels = t8(w, h, rgba)
    blob = bytearray(struct.pack("<2I6f", w, h, u1, v1, x0, y0, x1, y1))
    align(blob)
    blob += palette + pixels
    align(blob)
    return bytes(blob)


def c_string(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", " ") + '"'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("iso", type=Path)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--header", type=Path, required=True)
    args = ap.parse_args()
    with Iso9660(args.iso) as iso:
        afs = AfsArchive(iso, "GDATA.AFS")
        read = lambda slot: iso.read_file("GDATA.AFS", afs.entries[slot]["offset"], afs.entries[slot]["size"])
        exe = Exe(iso.read_file("SLUS_213.61", 0, iso.files["SLUS_213.61"]["size"]))
        frame_text = message_texts(read(FRAME_SLOT))
        names = message_texts(read(ROOM_NAMES_SLOT))

        # The map files, in the order of their slots, with the variants after.
        map_ids = [exe.s32(0x5d64d0 + 4 * a) for a in range(AREAS)]
        map_slots = sorted(set(MAP_SLOTS.values()))
        variant_slots = {fid: [exe.word(table + 4 * k) >> 16 for k in range(4)] for fid, table in VARIANTS.items()}
        for fid in variant_slots:
            variant_slots[fid] = [s for s in variant_slots[fid] if s]
            map_slots += [s for s in variant_slots[fid] if s not in map_slots]
        map_index = {slot: n for n, slot in enumerate(map_slots)}
        numbers = [exe.s16(0x5dac90 + 2 * r) for r in range(ROOMS)]
        blob = bytearray(struct.pack("<4s3I", b"MAP1", len(map_slots), ROOMS, 0))
        table = len(blob)
        blob += bytes(8 * (len(map_slots) + ROOMS))
        align(blob)
        for n, slot in enumerate(map_slots):
            at = align(blob)
            chunk = pack_map(read(slot))
            blob += chunk
            struct.pack_into("<2I", blob, table + 8 * n, at, len(chunk))
        pictures = {}
        for r, number in enumerate(numbers):
            # Picture id number + 1000: GDATA 2840 + n for 0-12, 2853 + (n - 100) for 1xx ... (FUN_004392b0); found by
            # the room names' order in the id table: read the id's word.
            slot = picture_slot(exe, number + 1000)
            if slot is None:
                continue
            at = align(blob)
            chunk = pack_picture(read(slot))
            blob += chunk
            struct.pack_into("<2I", blob, table + 8 * (len(map_slots) + r), at, len(chunk))
            pictures[r] = slot
    args.output.write_bytes(blob)

    lines = ["/* Generated from the disc by tools/prepare_map.py (Status > Map's tables, SLUS_213.61) */", "#pragma once",
             f"#define MAP_AREAS {AREAS}", f"#define MAP_ROOMS {ROOMS}", f"#define MAP_FILES {len(map_slots)}"]
    area_map = []
    for a in range(AREAS):
        fid = map_ids[a]
        if fid == -1:
            area_map.append("{-1,-1,-1}")
        elif fid in variant_slots:
            v = [map_index[s] for s in variant_slots[fid]] + [-1, -1, -1]
            area_map.append("{%d,%d,%d}" % tuple(v[:3]))
        else:
            area_map.append("{%d,-1,-1}" % map_index[MAP_SLOTS[fid]])
    lines.append("/* An area's map file in MAP.BIN (variants by the game's state, FUN_0048c410), backdrop (0-6), name. */")
    lines.append("static const signed char map_area_file[MAP_AREAS][3] = {" + ",".join(area_map) + "};")
    lines.append("static const signed char map_area_backdrop[MAP_AREAS] = {" + ",".join(str(exe.s8(0x5d8940 + a)) for a in range(AREAS)) + "};")
    lines.append("static const char *const map_area_name[MAP_AREAS] = {" + ",".join(
        c_string(frame_text.get(exe.word(0x5d6430 + 4 * a), "")) for a in range(AREAS)) + "};")
    lines.append("static const float map_area_view[MAP_AREAS][4] = {" + ",".join(
        "{" + ",".join(f"{exe.real(0x5d79f0 + 16 * a + 4 * k):.4f}f" for k in range(4)) + "}" for a in range(AREAS)) + "};")
    lines.append("/* The area lists by the mission (FUN_004953b0): 0 Mission 1, 1 Mission 2, 2 Missions 3-13, 3 the rest. */")
    lines.append("static const signed char map_area_list[4][16] = {" + ",".join(
        "{" + ",".join(str(exe.s8(0x5d7970 + m * 0x20 + 2 * i)) for i in range(16)) + "}" for m in range(4)) + "};")
    lines.append("static const short map_area_rooms[MAP_AREAS][20] = {" + ",".join(
        "{" + ",".join(str(exe.s16(0x5d7560 + a * 0x28 + 2 * i)) for i in range(20)) + "}" for a in range(AREAS)) + "};")
    recs = []
    for a in range(AREAS):
        row = []
        for k in range(25):
            p = 0x5d8d10 + a * 0x96 + k * 6
            room = exe.s16(p)
            if room == -1:
                break
            row.append("{%d,%d,%d,%d}" % (room, exe.s8(p + 2), exe.s8(p + 3), exe.s8(p + 4)))
        row += ["{-1,0,0,0}"] * (25 - len(row))
        recs.append("{" + ",".join(row) + "}")
    lines.append("/* An area's rooms (FUN_004955f0): room, visit word, visit bit, the map file's part. */")
    lines.append("typedef struct { short room; signed char word, bit, part; } MapRoomRecord;")
    lines.append("static const MapRoomRecord map_area_records[MAP_AREAS][25] = {" + ",".join(recs) + "};")
    views, p = [], 0x5d7b90
    while exe.s16(p) != -1:
        views.append("{%d,%d,%.3ff,%.3ff,%.3ff}" % (exe.s16(p), exe.s8(p + 2), exe.real(p + 4), exe.real(p + 8), exe.real(p + 12)))
        p += 16
    lines.append("/* A room's zoomed view (FUN_004956a0): room, area, x, y, scale. */")
    lines.append("typedef struct { short room, area; float x, y, scale; } MapRoomView;")
    lines.append(f"#define MAP_VIEWS {len(views)}")
    lines.append("static const MapRoomView map_room_views[MAP_VIEWS] = {" + ",".join(views) + "};")
    doors = []
    for a in range(AREAS):
        row = []
        for k in range(20):
            p = 0x5d9c50 + a * 0xa0 + k * 8
            row.append("{%d,%d,%d,%d,%d}" % (exe.s8(p), exe.s8(p + 1), exe.s8(p + 2), exe.s16(p + 4), exe.s16(p + 6)))
        doors.append("{" + ",".join(row) + "}")
    lines.append("/* The doors' markers (FUN_00495950): mesh, type, partner mesh, room, room (a mesh < 0 ends the list). */")
    lines.append("typedef struct { signed char mesh, type, partner; short room_a, room_b; } MapDoor;")
    lines.append("static const MapDoor map_doors[MAP_AREAS][20] = {" + ",".join(doors) + "};")
    lines.append("static const short map_room_number[MAP_ROOMS] = {" + ",".join(str(n) for n in numbers) + "};")

    def room_name(number):
        key = number if number < 600 else exe.s32(0x5d5b40 + 4 * number)
        return names.get(30000 + key, "")
    lines.append("static const char *const map_room_name[MAP_ROOMS] = {" + ",".join(c_string(room_name(n)) for n in numbers) + "};")
    lines.append("static const char map_help_areas[] = " + c_string(names.get(12550, "")) + ";")
    lines.append("static const char map_help_rooms[] = " + c_string(names.get(12556, "")) + ";")
    args.header.write_text("\n".join(lines) + "\n")
    print(f"MAP.BIN: {len(blob):,} bytes, {len(map_slots)} maps, {len(pictures)} pictures")


# The room pictures (id number + 1000, FUN_004392b0's gp-relative words): GDATA 2840 on, one a room in the order of
# their numbers; the Secret Missions' and three other rooms reuse another room's picture.
PICTURE_ROOMS = (list(range(0, 13)) + list(range(100, 147)) + [n for n in range(200, 242) if n not in (215, 220, 223)]
                 + list(range(300, 314)) + [n for n in range(400, 422) if n != 407])
PICTURE_ALIASES = {422: 111, 448: 218, 449: 129, 600: 5, 601: 113, 602: 127, 603: 300, 604: 209, 605: 206, 606: 212,
                   607: 230, 608: 233, 609: 146, 610: 140, 611: 402}


def picture_slot(exe, file_id):
    number = PICTURE_ALIASES.get(file_id - 1000, file_id - 1000)
    return 2840 + PICTURE_ROOMS.index(number) if number in PICTURE_ROOMS else None

if __name__ == "__main__":
    main()
