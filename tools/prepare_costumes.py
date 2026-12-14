#!/usr/bin/env python3
"""Dante's and Vergil's costume packs as COSTUME_<slot>.BIN for the test room.

The game loads the player's character pack by costume (FUN_00203640 through FUN_001af690, whose table 0x58e510
lists the packs): Dante's costume c is GDATA c for 0-5, 6 shares 2's pack and 7 shares 5's; Vergil's (character 3)
are GDATA 8 (costumes 0 and 1), 10 (3 and 4) and, by the same table, 9. All of them share pl000's layout: textures
[0], body [1] on the 24-bone skeleton, the coat's MOD [12] on its own rig and its cloth script [13]. Each file holds
those as the test room's arrays (the same export as model_runtime.h / coat_runtime.h, prepare_skinned_model.py), read
by costume.c. Pack 0 is Dante's own model, already in the EBOOT, so it isn't written.

Layout, little-endian: 'CST1', then u32 counts: body vertices, indices, objects, textures, coat vertices, indices,
objects, bones, strands, strand width; four floats (gravity, spring, max speed, stiffness); then the arrays, each
padded to 16 bytes: body rest[24] (vec3), positions, normals, uvs, bones[3], weights[3], indices (u16), objects
(4 u32 each); per texture u16 width, height, then its 1024-byte palette and pixels; the coat's parents (s8), rest,
strands (s8 x width), positions, normals, uvs, bones, weights, indices, objects.
"""
from __future__ import annotations

import argparse
import struct
from pathlib import Path

from dmc3_image import AfsArchive, Iso9660
from dmc3_pac import PacReader
from mod_skeleton import parse_skeleton
from tim2 import decode_picture
from decimate import slim_mesh
from prepare_skinned_model import build_mesh, parse_cloth, psp_texture

PACKS = (1, 2, 3, 4, 5, 8, 9, 10)


def pad(blob: bytearray) -> None:
    while len(blob) % 16:
        blob.append(0)


def coat_parts(coat_data: bytes, cloth_data: bytes):
    skel = parse_skeleton(coat_data)
    coat = build_mesh(coat_data, skel["count"])
    cloth = parse_cloth(cloth_data.replace(b"\0", b"").decode("ascii", "replace"))
    count = skel["count"]
    strands = []
    for anchor in (b for b in range(count) if skel["parents"][b] == 0):
        chain, current = [anchor], anchor
        while True:
            children = [b for b in range(count) if skel["parents"][b] == current]
            if len(children) != 1:
                break
            current = children[0]
            chain.append(current)
        strands.append(chain)
    return skel, coat, cloth, strands


def pack_file(chunks) -> bytes:
    texture_data, model_data = chunks[0], chunks[1]
    skel = parse_skeleton(model_data)
    mesh = slim_mesh(build_mesh(model_data, skel["count"]), 0.8)
    count = struct.unpack_from("<I", texture_data, 0)[0]
    sectors = struct.unpack_from(f"<{count}I", texture_data, 4)
    textures, offset = [], 0x800
    for n in sectors:
        image = texture_data[offset:offset + n * 0x800]
        _, rgba, picture = decode_picture(image, 0x80 if image[5] == 1 else 0x10)
        textures.append(psp_texture({"width": picture["width"], "height": picture["height"], "rgba": rgba}))
        offset += n * 0x800
    cskel, coat, cloth, strands = coat_parts(chunks[12], chunks[13])
    # Some packs (1, 4, 9, 10) lay their coat's rig in the body's space, its root at bone 3's place (135 up); pl000's is
    # at its own origin. The port hangs the root from bone 3, so a rig in the body's space moves to the root's origin.
    root = list(cskel["world"][0])
    if any(abs(v) > 1e-3 for v in root):
        cskel["world"] = [[w[i] - root[i] for i in range(3)] for w in cskel["world"]]
        coat["positions"] = [[q[i] - root[i] for i in range(3)] for q in coat["positions"]]
    width = max(len(c) for c in strands)
    blob = bytearray(b"CST1")
    blob += struct.pack("<10I", len(mesh["positions"]), len(mesh["indices"]), len(mesh["objects"]), len(textures),
                        len(coat["positions"]), len(coat["indices"]), len(coat["objects"]), cskel["count"],
                        len(strands), width)
    blob += struct.pack("<4f", cloth.get("Gravity", [0, -0.01, 0])[1], cloth.get("SpringForce", [0.02])[0],
                        cloth.get("MaxSpeed", [50.0])[0], cloth.get("Stiffness", [0.25])[0])
    pad(blob)

    def vec3s(values):
        for v in values:
            blob.extend(struct.pack("<3f", *v[:3]))
        pad(blob)

    def uvs(values):
        for v in values:
            blob.extend(struct.pack("<2f", *v[:2]))
        pad(blob)

    def triples(values):
        for v in values:
            blob.extend(bytes(v[:3]))
        pad(blob)

    def shorts(values):
        blob.extend(struct.pack(f"<{len(values)}H", *values))
        pad(blob)

    def objects(values):
        for o in values:
            blob.extend(struct.pack("<4I", o["index_start"], o["index_count"], o["texture"], o.get("mode", 0)))
        pad(blob)

    if skel["count"] != 24:
        raise ValueError(f"body has {skel['count']} bones")
    vec3s(skel["world"])
    vec3s(mesh["positions"]); vec3s(mesh["normals"]); uvs(mesh["uvs"])
    triples(mesh["bones"]); triples(mesh["weights"]); shorts(mesh["indices"]); objects(mesh["objects"])
    for t in textures:
        blob += struct.pack("<2H", t["width"], t["height"])
        blob += bytes(t["rgba"])
        pad(blob)
    blob += struct.pack(f"<{cskel['count']}b", *cskel["parents"]); pad(blob)
    vec3s(cskel["world"])
    for chain in strands:
        blob += struct.pack(f"<{width}b", *(chain + [-1] * (width - len(chain))))
    pad(blob)
    vec3s(coat["positions"]); vec3s(coat["normals"]); uvs(coat["uvs"])
    triples(coat["bones"]); triples(coat["weights"]); shorts(coat["indices"]); objects(coat["objects"])
    print(f"  body {len(mesh['positions'])} vertices {len(mesh['indices']) // 3} triangles, {len(textures)} textures, "
          f"coat {len(coat['positions'])} vertices {cskel['count']} bones {len(strands)} strands x {width}")
    return bytes(blob)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    with Iso9660(args.iso) as iso:
        gdata = AfsArchive(iso, "GDATA.AFS")
        for slot in PACKS:
            member = gdata.entries[slot]
            read_at = lambda offset, size, m=member: iso.read_file("GDATA.AFS", m["offset"] + offset, size)
            pac = PacReader(read_at, member["size"])
            chunks = {i: read_at(pac.entries[i]["offset"], pac.entries[i]["size"]) for i in (0, 1, 12, 13)}
            print(f"COSTUME_{slot}.BIN")
            (args.output / f"COSTUME_{slot}.BIN").write_bytes(pack_file(chunks))


if __name__ == "__main__":
    main()
