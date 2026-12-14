#!/usr/bin/env python3
"""Check that the EBOOT carries none of the game's data (docs/DATA_FREE_EBOOT.md). Run by the build after linking.

  1. Every header the generators write (build/testroom/generated) is on the build's pack list ($DataPacks), so none is
     compiled in, except OWN_HEADERS below (our own work, not the game's data).
  2. The stubs and loaders the build compiles (build/testroom/generated_stub) hold no tables: only typedefs, #defines,
     pointers and loader code.
  3. The linked executable holds none of the packs' data: windows of every DP_*.BIN's data (those with enough variety
     to be telling) are looked for in it, and the disc's own file signatures (MOT / TIM2 / PAC / PNST headers) too.
  4. The hand-written sources hold no long runs of numbers (a pasted table).

    python tools/check_data_free.py --build build/testroom --elf build/testroom/testroom_strip.elf --sources psp/testroom \
        --packs tools/build_testroom.ps1
Exits 1 with what it found.

The installer (docs/INSTALLER.md) is checked with --scan instead: every file of its unpacked bundle is looked through
for the packs' data and the disc's file signatures (checks 3), and none may be a pack or a generated header. The
owner's own art (--owner-art: the Portable logo and the XMB background, the owner's work, not the disc's) is left out.

    python tools/check_data_free.py --build build/testroom --packs tools/build_testroom.ps1 \
        --scan build/installer/unpacked --owner-art dmc3_portable.png --owner-art PIC1_source.jpg
"""
import argparse
import re
import sys
from pathlib import Path

WINDOW = 48          # bytes of a pack's data looked for at a time
WINDOWS_PER_PACK = 24
# Generated headers that hold only our own work, and so stay compiled in: Dante's generated phases (MOVE_G_n ids and
# rows from tools/moveset_phases.py, our reading of his handlers; their velocities, the game's, are in DP_COMBAT_DATA).
OWN_HEADERS = {"combat_moves", "combat_moves_table"}
SIGNATURES = (b"TIM2\x04\x00", b"PNST", b"\x00\x00\x00\x00MOT ", b"MOT \x00\x00")
SOURCE_TEXT = {".py", ".pyc", ".h", ".txt", ".json"}   # --scan: our sources (and their bytecode) name the formats


def pack_list(build_script):
    text = Path(build_script).read_text(encoding="utf-8", errors="replace")
    m = re.search(r"\$DataPacks = @\(([^)]*)\)", text)
    return [x.strip().strip('"') for x in m.group(1).split(",") if x.strip()] if m else []


def varied(chunk):
    """Telling enough to look for: many distinct bytes, not a run of one value or a ramp of small numbers."""
    return len(set(chunk)) >= WINDOW // 3 and chunk.count(0) < WINDOW // 2


def pack_windows(path):
    blob = path.read_bytes()
    if blob[:4] != b"DPK1":
        return []
    import struct
    nsym, nrel, size = struct.unpack_from("<III", blob, 4)
    data = blob[(16 + 4 * (nsym + nrel) + 15) & ~15:]
    relocs = set(struct.unpack_from(f"<{nrel}I", blob, 16 + 4 * nsym))
    out, step = [], max(WINDOW, len(data) // (WINDOWS_PER_PACK * 4) or WINDOW)
    for at in range(0, max(0, len(data) - WINDOW), step):
        if any(at <= r < at + WINDOW for r in relocs):   # a pointer word differs once linked: skip those windows
            continue
        chunk = data[at:at + WINDOW]
        if varied(chunk):
            out.append((at, chunk))
        if len(out) >= WINDOWS_PER_PACK:
            break
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--build", type=Path, required=True)
    ap.add_argument("--elf", type=Path)
    ap.add_argument("--sources", type=Path)
    ap.add_argument("--packs", type=Path, required=True, help="the build script with $DataPacks")
    ap.add_argument("--scan", type=Path, action="append", default=[], help="a file or folder to look through (the installer)")
    ap.add_argument("--owner-art", action="append", default=[], help="a file name of the owner's own art, not scanned")
    a = ap.parse_args()
    if a.scan:
        return scan(a)
    if not a.elf or not a.sources:
        ap.error("--elf and --sources (or --scan)")
    problems = []

    packs = set(pack_list(a.packs))
    for h in sorted((a.build / "generated").glob("*.h")):
        if h.stem not in packs and h.stem not in OWN_HEADERS:
            problems.append(f"{h.name}: compiled in (not on $DataPacks)")

    for f in sorted((a.build / "generated_stub").glob("*")):
        text = f.read_text(encoding="latin1")
        if re.search(r"=\s*\{\s*[-0-9.\"{]", text):
            problems.append(f"{f.name}: a table in a stub or loader")

    elf = a.elf.read_bytes()
    for sig in SIGNATURES:
        at = elf.find(sig)
        if at >= 0:
            problems.append(f"{a.elf.name}: the disc's file signature {sig!r} at {at:#x}")
    found = 0
    pack_files = [a.build / ("DP_" + re.sub(r"_runtime$", "", p).upper() + ".BIN") for p in sorted(packs)]
    for p in pack_files:
        if not p.exists():
            problems.append(f"{p.name}: missing (run the build's pack step)")
    for pack in [p for p in pack_files if p.exists()]:
        for at, chunk in pack_windows(pack):
            if elf.find(chunk) >= 0:
                problems.append(f"{a.elf.name}: holds {pack.name}'s data (offset {at:#x})")
                found += 1
                break

    for src in sorted(list(a.sources.glob("*.c")) + list(a.sources.glob("*.h")) + list(a.sources.glob("*.inc"))):
        text = src.read_text(encoding="latin1")
        for m in re.finditer(r"\{(?:\s*-?(?:0x[0-9a-fA-F]+|\d+(?:\.\d*)?f?)\s*,){200,}", text):
            line = text.count("\n", 0, m.start()) + 1
            problems.append(f"{src.name}:{line}: a run of over 200 numbers (a table?)")
            break

    if problems:
        print("check_data_free: game data left in:")
        for p in problems:
            print("  " + p)
        return 1
    print(f"check_data_free: ok ({len(packs)} packs checked against {a.elf.name}; {len(OWN_HEADERS)} headers of our own compiled in)")
    return 0


def scan(a):
    """--scan: no pack's data, no disc signature, no pack file or generated header in any file given."""
    packs = pack_list(a.packs)
    pack_files = [a.build / ("DP_" + re.sub(r"_runtime$", "", p).upper() + ".BIN") for p in sorted(packs)]
    windows = [(p.name, at, chunk) for p in pack_files if p.exists() for at, chunk in pack_windows(p)]
    if len(windows) < 100:
        print("check_data_free: the build's packs are missing (build first)")
        return 1
    generated = {h.name for h in (a.build / "generated").glob("*.h")}
    own = {h + ".h" for h in OWN_HEADERS}
    files = []
    for root in a.scan:
        files += [root] if root.is_file() else sorted(f for f in root.rglob("*") if f.is_file())
    problems, skipped, total = [], [], 0
    for f in files:
        if f.name in a.owner_art:
            skipped.append(f.name)
            continue
        if re.match(r"DP_.*\.BIN$", f.name) or (f.name in generated and f.name not in own):
            problems.append(f"{f}: a pack or generated header")
            continue
        blob = f.read_bytes()
        total += len(blob)
        for sig in SIGNATURES if f.suffix.lower() not in SOURCE_TEXT else ():   # sources name the formats they read
            at = blob.find(sig)
            if at >= 0:
                problems.append(f"{f}: the disc's file signature {sig!r} at {at:#x}")
        for name, at, chunk in windows:
            if blob.find(chunk) >= 0:
                problems.append(f"{f}: holds {name}'s data (offset {at:#x})")
                break
    if problems:
        print("check_data_free: game data in the scanned files:")
        for p in problems:
            print("  " + p)
        return 1
    print(f"check_data_free: ok ({len(files) - len(skipped)} files, {total:,} bytes scanned against {len(windows)} "
          f"windows of {len(pack_files)} packs; the owner's art left out: {', '.join(skipped) or 'none'})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
