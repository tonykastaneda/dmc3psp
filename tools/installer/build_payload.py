"""The installer's payload and bundle list (tools/build_installer.ps1; docs/INSTALLER.md).

    python tools/installer/build_payload.py --eboot <published EBOOT.PBP> --ffmpeg <ffmpeg.exe> --out build/installer

Writes build/installer/payload/ (EBOOT.PBP, ffmpeg.exe, manifest.json) and build/installer/bundle.json: the files
PyInstaller adds (src -> folder in the bundle) and the modules the generators import (hidden imports: the generators
are run from their .py files, so PyInstaller doesn't see them).
"""
import argparse
import ast
import hashlib
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools"
BUILD_SCRIPT = TOOLS / "build_testroom.ps1"
GAME_FOLDER = "DMC3PSP"
# The owner's own branding (made by the owner, cleared to ship): the Portable logo for ICON0 and the title screen, and
# the XMB background. Not the disc's: check_data_free --scan leaves them out (OWNER_ART there).
OWNER_ART = [(".tools/branding/dmc3_portable.png", ".tools/branding"), (".tools/xmb/PIC1_source.jpg", ".tools/xmb")]
FONTS = [(".tools/fonts/menu-font.ttf", ".tools/fonts"), (".tools/fonts/OFL.txt", ".tools/fonts")]


def generators():
    """Every tools/*.py the steps run (tools/installer/sources.py), by its script name."""
    text = (TOOLS / "installer" / "sources.py").read_text(encoding="utf-8")
    return sorted(set(re.findall(r'"([a-z0-9_]+\.py)"', text)))


def closure(roots):
    seen, external, todo = set(), set(), [r[:-3] for r in roots]
    while todo:
        m = todo.pop()
        if m in seen:
            continue
        seen.add(m)
        tree = ast.parse((TOOLS / f"{m}.py").read_text(encoding="utf-8"))
        for n in ast.walk(tree):
            names = []
            if isinstance(n, ast.Import):
                names = [a.name for a in n.names]
            elif isinstance(n, ast.ImportFrom) and n.module and n.level == 0:
                names = [n.module] + [f"{n.module}.{a.name}" for a in n.names]
            for x in names:
                top = x.split(".")[0]
                if (TOOLS / f"{top}.py").exists():
                    todo.append(top)
                else:
                    external.add(x)
    return sorted(seen), sorted(external)


def is_module(name):
    import importlib.util
    try:
        return importlib.util.find_spec(name) is not None
    except (ImportError, ValueError, AttributeError):
        return False


def build_lists():
    text = BUILD_SCRIPT.read_text(encoding="utf-8")
    packs = [x.strip().strip('"') for x in re.search(r"\$DataPacks = @\(([^)]*)\)", text).group(1).split(",") if x.strip()]
    demos = [int(x) for x in re.search(r"foreach \(\$DemoId in @\(([^)]*)\)\)", text).group(1).split(",")]
    return packs, demos


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--eboot", type=Path, required=True)
    ap.add_argument("--ffmpeg", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    a = ap.parse_args()
    payload = a.out / "payload"
    payload.mkdir(parents=True, exist_ok=True)
    shutil.copy2(a.eboot, payload / "EBOOT.PBP")
    if not (payload / "ffmpeg.exe").exists() or (payload / "ffmpeg.exe").stat().st_size != a.ffmpeg.stat().st_size:
        shutil.copy2(a.ffmpeg, payload / "ffmpeg.exe")
    modules, external = closure(generators())
    tools_files = [TOOLS / f"{m}.py" for m in modules]
    # The hand-written headers (header2bin's --more-types): only those in Git, so nothing local slips in.
    tracked = set(subprocess.run(["git", "ls-files", "psp/testroom"], cwd=ROOT, capture_output=True, text=True,
                                 check=True).stdout.split())
    headers = sorted(f for f in (ROOT / "psp" / "testroom").glob("*.h") if f"psp/testroom/{f.name}" in tracked)
    data = [(str(f), "tools") for f in tools_files]
    data += [(str(f), "psp/testroom") for f in headers]
    data += [(str(ROOT / s), d) for s, d in FONTS + OWNER_ART if (ROOT / s).exists()]
    data += [(str(payload / n), "payload") for n in ("EBOOT.PBP", "ffmpeg.exe", "manifest.json")]
    packs, demos = build_lists()
    h = hashlib.sha256()
    for f in tools_files + headers + [payload / "EBOOT.PBP"] + sorted((TOOLS / "installer").glob("*.py")):
        h.update(f.name.encode() + b"\0" + f.read_bytes())
    for s, _ in OWNER_ART:
        if (ROOT / s).exists():
            h.update((ROOT / s).read_bytes())
    manifest = {"version": h.hexdigest(), "game_folder": GAME_FOLDER, "data_packs": packs, "demos": demos,
                "tools": [f.name for f in tools_files]}
    (payload / "manifest.json").write_text(json.dumps(manifest, indent=1), encoding="utf-8")
    stdlib = set(sys.stdlib_module_names)
    hidden = sorted({x for x in external if (x.split(".")[0] in stdlib or x.split(".")[0] in ("PIL", "numpy"))
                     and is_module(x)}
                    | {"tkinter", "tkinter.ttk", "tkinter.filedialog", "runpy", "concurrent.futures"})
    missing_art = [s for s, _ in OWNER_ART if not (ROOT / s).exists()]
    (a.out / "bundle.json").write_text(json.dumps({"data": data, "hidden": hidden, "art": [s for s, _ in OWNER_ART]},
                                                  indent=1), encoding="utf-8")
    print(f"payload: {len(tools_files)} tools, {len(headers)} headers, {len(packs)} packs, {len(demos)} demos, "
          f"version {manifest['version'][:12]}" + (f"; NO owner art: {missing_art} (the disc's art is the fallback)"
                                                    if missing_art else "; the owner's art bundled"))


if __name__ == "__main__":
    main()
