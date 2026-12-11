#!/usr/bin/env python3
"""Room set models the port draws itself, and the combo statues' effects, from the player's disc.

Crystals (CStageSetCrystal): the beam puzzle's parts from the room's own models, in the order relay, start, end, cover
(as prepare_mission13.py's for room 233): room 203 has them at models 9-11 (no cover), Secret Mission 10's 609 at 0-3.

Combo statues (CStageSetCombo, "# SET n COMBO": model, rank, weapon, pos, rot, item): their model is baked into the stage
(gimmicks.DRAWN). The parser (FUN_00465d00 and on) reads rank sss..c as 7..2 and weapon sword, nunchaku, 2sword, guitar,
fight as 0-4. Their effects (FUN_00467500): V0x1e5 on joint 0, and G0x10e on as many of joints 5, 6, 4, 7, 3, 2, 8 as the
rank (the last `rank` of them), tinted by the weapon's colour (FUN_002fd1c0). A joint k is the model's object k, its node
k + 1 [inferred], at its rest place (the SCM's node_world).

    python tools/prepare_set_models.py <iso> --output build/testroom/generated

writes set_models_runtime.h. Everything it reads and writes stays local.
"""
import argparse
from pathlib import Path

import gen_rooms
import gimmicks
from dmc3_image import AfsArchive, Iso9660
from prepare_skinned_model import array_lines, c_float, decode_textures, indexed_texture, pac_list

CRYSTAL_MODELS = {203: (9, 10, 11, None), 609: (0, 1, 2, 3)}   # relay, start, end, cover: the room's model numbers
RANKS = {"sss": 7, "ss": 6, "s": 5, "a": 4, "b": 3, "c": 2}
WEAPONS = {"sword": 0, "nunchaku": 1, "2sword": 2, "guitar": 3, "fight": 4}
COLOURS = {0: (0x80, 0, 0), 1: (0x60, 0x80, 0x90), 2: (0xa0, 0x40, 0x10), 3: (0x70, 0x40, 0xa0), 4: (0x80, 0x80, 0x80),
           14: (0x20, 0x40, 0x80)}
FLAME_JOINTS = (5, 6, 4, 7, 3, 2, 8)   # FUN_00467500's cascade, first to last; rank r lights the last r


HANG_MODELS = {146: 0, 109: 1, 105: 3}   # CStageSetHang / Hang2's EFM (the set's "model"); 105 is Mission 7's SET 200 HANG
HANG_LINK_STEP = 150.0           # the rest pose's links, 150 apart


def efm_objects(data):
    """[(object index, [(tri, texture)])] of an EFM in its rest pose, by object (gimmicks.model_triangles' EFM path)."""
    import struct
    from mod_ps2 import parse_mod
    from mod_skeleton import strip_faces
    raw = b"MOD " + data[4:]
    objects, _ = parse_mod(raw, split_submeshes=True)
    out = []
    for obj in objects:
        words = struct.unpack_from("<%dH" % obj["vertex_count"], raw, obj["weight_offset"])
        tris = []
        for face in strip_faces([bool(w & 0x8000) for w in words]):
            if any((words[i] & 0x7fff) == 0 for i in face):
                continue
            tri = []
            for i in face:
                shade = 112.0 + 32.0 * max(0.0, obj["normals"][i][1])
                tri.append(tuple(obj["positions"][i]) + tuple(obj["uvs"][i]) + (shade, shade, shade))
            tris.append((tuple(tri), obj["header_count"]))
        out.append((obj["index"], tris))
    return out


def hang_parts(data):
    """The hanging sphere's EFM split as the game poses it (FUN_00396970 / FUN_00395ac0): a chain link (object 0, about
    its own middle), and the ball as worn to stage s = 0-4 (object 10 + s, shown one at a time) with the link that
    holds it (object 9), about the ball's middle. Returns (link tris, [stage tris] x 5, the ball's top above its middle)."""
    objs = efm_objects(data)
    def centred(tris, c):
        return [(tuple((v[0] - c[0], v[1] - c[1], v[2] - c[2]) + tuple(v[3:]) for v in tri), t) for tri, t in tris]
    def bounds(tris):
        vs = [v for tri, _ in tris for v in tri]
        return [(min(v[k] for v in vs) + max(v[k] for v in vs)) / 2 for k in range(3)], max(v[1] for v in vs)
    link = [tt for i, tris in objs if i == 0 for tt in tris]
    link_c, _ = bounds(link)
    ball0 = [tt for i, tris in objs if i == 10 for tt in tris]
    ball_c, _ = bounds(ball0)
    top = max(v[1] for tri, _ in ball0 for v in tri) - ball_c[1]
    holder = [tt for i, tris in objs if i == 9 for tt in tris]
    stages = [centred(holder + [tt for i, tris in objs if i == 10 + s for tt in tris], ball_c) for s in range(5)]
    return centred(link, link_c), stages, top


def batches_of(tris, texture_of):
    """[(texture, [vertex])] by texture; a vertex (u, v, colour, x, y, z) as SetmVertex, its shade doubled (the SCM path)."""
    out = []
    for tex in sorted({t for _, t in tris}):
        vs = []
        for tri, t in tris:
            if t == tex:
                for x, y, z, u, v, r, g, b in tri:
                    vs.append((u, v, 0xff000000 | sum(min(255, int(max(0, c) * 2)) << (8 * k) for k, c in enumerate((r, g, b))), x, y, z))
        out.append((texture_of(tex), vs))
    return out


def hang_blob(meshes, top):
    """SETM_HANG_<room>.BIN: "HNG1", top, the mesh count (6: the link, the ball at wear 0-4), then per mesh its batch
    count and per batch {texture, vertex count, offset}; the vertices (SetmVertex, 24 bytes) 16-aligned after."""
    import struct
    head = struct.pack("<4sfI", b"HNG1", top, len(meshes))
    table_size = len(head) + sum(4 + 12 * len(m) for m in meshes)
    at = (table_size + 15) & ~15
    table, body, placed = b"", b"", {}
    for m in meshes:
        table += struct.pack("<I", len(m))
        for tex, vs in m:
            key = id(vs)
            if key not in placed:   # a mesh used twice (109's wear) is stored once
                placed[key] = at + len(body)
                body += b"".join(struct.pack("<ffIfff", *v) for v in vs)
                body += b"\0" * (-len(body) & 15)
            table += struct.pack("<III", tex, len(vs), placed[key])
    blob = head + table
    return blob + b"\0" * (at - len(blob)) + body


def combo_fields(game):
    """[(model, rank, weapon, pos, rot, set number, item)] for the room's COMBO sets, from the raw text (comments
    dropped). item: the Blue Orb Fragment it holds (kind 9, FUN_002f2f00), -1 none."""
    out = []
    for block in game.split("# SET")[1:]:
        lines = [l.split(";")[0].split() for l in block.split("\n")]
        if not lines[0] or len(lines[0]) < 2 or lines[0][1] != "COMBO":
            continue
        f = {}
        for words in lines[1:]:
            if words:
                f[words[0]] = " ".join(words[1:])
        if "model" not in f:   # 209's is commented out
            continue
        nums = lambda k: tuple(float(x) for x in f.get(k, "0, 0, 0").replace(",", " ").split())
        out.append((int(f["model"]), RANKS.get(f.get("rank", ""), 0), WEAPONS.get(f.get("weapon", ""), 0), nums("pos"), nums("rot"),
                    int(lines[0][0]), int(f["item"].split()[0]) if "item" in f else -1))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("iso", type=Path)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--bins", type=Path, help="where SETM_HANG_<room>.BIN go (beside the EBOOT)")
    args = ap.parse_args()
    lines = ["/* Generated by tools/prepare_set_models.py from the player's disc. */", "#pragma once",
             "typedef struct { float u, v; unsigned int color; float x, y, z; } SetmVertex;",
             "typedef struct { const SetmVertex *vertices; int count, texture; } SetmBatch;",
             "typedef struct { const SetmBatch *batches; int count; } SetmMesh;"]
    textures, crystal_rows, combos, hangs = [], [], [], []
    with Iso9660(args.iso) as iso:
        afs = AfsArchive(iso, "GDATA.AFS")
        read = lambda k: iso.read_file("GDATA.AFS", afs.entries[k]["offset"], afs.entries[k]["size"])
        for room, slot in sorted(gen_rooms.SLOTS.items()):
            try:
                stage = pac_list(read(slot))
            except Exception:
                continue
            if len(stage) < 6:
                continue
            game = next((c for c in stage if c[:6] == b"# GAME"), b"").decode("latin1").replace("\r", "")
            props = pac_list(stage[5])
            room_tex = None
            tex_index = {}

            def texture_of(t):
                nonlocal room_tex
                if room_tex is None:
                    room_tex = decode_textures(stage[1])
                if t not in tex_index:   # the same picture in two rooms is kept once
                    pic = room_tex[t]
                    same = next((i for i, o in enumerate(textures) if (o['width'], o['height'], o['rgba']) == (pic['width'], pic['height'], pic['rgba'])), None)
                    if same is None:
                        same = len(textures)
                        textures.append(pic)
                    tex_index[t] = same
                return tex_index[t]

            def mesh(name, data, tris=None):
                if tris is None:
                    tris = gimmicks.model_triangles(data)
                batches = []
                for tex in sorted({t for _, t in tris}):
                    vs = []
                    for tri, t in tris:
                        if t != tex:
                            continue
                        for x, y, z, u, v, r, g, b in tri:
                            colour = 0xff000000 | sum(min(255, int(max(0, c) * 2)) << (8 * k) for k, c in enumerate((r, g, b)))
                            vs.append("{%s,%s,0x%08xu,%s,%s,%s}" % (c_float(u), c_float(v), colour, c_float(x), c_float(y), c_float(z)))
                    lines.extend([f"static const SetmVertex {name}_{tex}[] = {{", array_lines(vs, str, 2), "};"])
                    batches.append("{%s_%d,%d,%d}" % (name, tex, len(vs), texture_of(tex)))
                lines.append(f"static const SetmBatch {name}_batches[] = {{" + ",".join(batches) + "};")
                return f"{{{name}_batches,{len(batches)}}}"

            number = int(room)
            if number in CRYSTAL_MODELS:
                row = []
                for k, m in enumerate(CRYSTAL_MODELS[number]):
                    row.append(mesh(f"setm_crystal_{number}_{k}", props[10 * m]) if m is not None else "{0,0}")
                crystal_rows.append((number, row))
            if number in HANG_MODELS:
                link, stages, top = hang_parts(props[10 * HANG_MODELS[number]])
                # only 146's and 105's balls wear (CStageSetHang); Hang2's stay whole, the one mesh stored once
                balls = [batches_of(t, texture_of) for t in stages] if number in (146, 105) else [batches_of(stages[0], texture_of)] * 5
                hangs.append((number, [batches_of(link, texture_of)] + balls, top))
            for model, rank, weapon, pos, rot, set_number, item in combo_fields(game):
                data = props[10 * model] if 10 * model < len(props) else b""
                if data[:4] != b"SCM ":
                    continue
                nodes = gimmicks.parse_scm(data, True)["node_world"]
                joints = [nodes[k + 1] if k + 1 < len(nodes) else (0.0, 0.0, 0.0) for k in range(9)]
                combos.append((number, pos, rot[1] if len(rot) > 1 else 0.0, rank, COLOURS[weapon], joints, weapon, set_number, item))
    if args.bins:
        args.bins.mkdir(parents=True, exist_ok=True)
        for number, meshes, top in hangs:
            (args.bins / f"SETM_HANG_{number}.BIN").write_bytes(hang_blob(meshes, top))
    lines.append("typedef struct { int room; SetmMesh parts[4]; } SetmCrystals;   /* relay, start, end, cover */")
    lines.append(f"#define SETM_CRYSTAL_ROOMS {len(crystal_rows)}")
    lines.append("static const SetmCrystals setm_crystals[SETM_CRYSTAL_ROOMS] = {" +
                 ",".join(f"{{{n},{{{','.join(row)}}}}}" for n, row in crystal_rows) + "};")
    for i, t in enumerate(textures):
        pix, pal = indexed_texture(t)
        lines += [f"static const unsigned char setm_tex_{i}[] = {{", array_lines(pix, str, 24), "};",
                  f"static const unsigned int setm_pal_{i}[256] __attribute__((aligned(16))) = {{",
                  array_lines(pal, lambda c: f"0x{c:08x}u", 8), "};"]
    lines += [f"#define SETM_TEXTURE_COUNT {len(textures)}",
              "typedef struct { int width, height; const unsigned char *pixels; const unsigned int *palette; } SetmTexture;",
              "static const SetmTexture setm_textures[] = {" +
              ",".join(f"{{{t['width']},{t['height']},setm_tex_{i},setm_pal_{i}}}" for i, t in enumerate(textures)) + "};"]
    lines.append("typedef struct { int room; float pos[3], yaw_deg; int rank; unsigned char rgb[3]; float joints[9][3]; int weapon, set, item; } SetmCombo;   /* weapon: sword, nunchaku, 2sword, guitar, fight = 0-4 (the melee weapons' order) */")
    lines.append(f"#define SETM_COMBO_COUNT {len(combos)}")
    lines.append(f"static const unsigned char setm_flame_joints[7] = {{{','.join(map(str, FLAME_JOINTS))}}};")
    rows = []
    for number, pos, yaw, rank, rgb, joints, weapon, set_number, item in combos:
        js = ",".join("{%s,%s,%s}" % tuple(c_float(v) for v in j) for j in joints)
        rows.append("{%d,{%s,%s,%s},%s,%d,{%d,%d,%d},{%s},%d,%d,%d}" % (number, *(c_float(v) for v in pos), c_float(yaw), rank, *rgb, js, weapon, set_number, item))
    lines.append("static const SetmCombo setm_combos[SETM_COMBO_COUNT > 0 ? SETM_COMBO_COUNT : 1] = {" + (",".join(rows) or "{0}") + "};")
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output / "set_models_runtime.h").write_text("\n".join(lines) + "\n", encoding="ascii")
    print(f"set models: crystals in {len(crystal_rows)} rooms, {len(combos)} combo statues, {len(hangs)} hanging spheres, {len(textures)} textures")


if __name__ == "__main__":
    main()
