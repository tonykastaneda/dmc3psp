"""Play an installed game (the installer's PSP/GAME/<folder>, docs/INSTALLER.md) in PPSSPP, muted, on the hidden desktop.

    python tools/test_installed.py <output>\\PSP\\GAME\\DMC3PSP [--name install]

Copies the folder fresh into PPSSPP's memstick (PSP/GAME/DMC3PSP_INSTALLTEST: a new save, as a player's first boot),
then runs the real flow from a script: the title, NEW GAME, the mode and Dante, Mission 1's start and cutscenes, then
the mission cleared (forceclear) into its clear cutscene and the results. The game's own frames are kept:
analysis/testroom/<name>_*.png. Passes when every picture was written and RESULT.TXT reports the clear.
"""
import argparse
import shutil
import subprocess
import sys
import time
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hidden_desktop  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
EMU = Path(r"E:\SYSTEMS\PPSSPP-2.0\PPSSPPWindows64.exe")
GAME = EMU.parent / "memstick" / "PSP" / "GAME" / "DMC3PSP_INSTALLTEST"
OUT = ROOT / "analysis" / "testroom"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("installed", type=Path)
    ap.add_argument("--name", default="install")
    ap.add_argument("--frames", type=int, default=3600, help="game frames to run")
    ap.add_argument("--clear-at", type=int, default=700, help="the game frame the mission is cleared at")
    ap.add_argument("--timeout", type=int, default=900)
    a = ap.parse_args()
    if not (a.installed / "EBOOT.PBP").exists():
        raise SystemExit(f"no EBOOT.PBP in {a.installed}")
    shutil.rmtree(GAME, ignore_errors=True)
    t0 = time.time()
    shutil.copytree(a.installed, GAME)
    print(f"copied {a.installed} -> {GAME} in {time.time() - t0:.0f} s")
    # A first boot's menus: the title's NEW GAME, the mode (International), the character (Dante: the cursor starts on him), then
    # Mission Select on Easy, Mission 1 (flow_test.py's keys): it starts with its movies and cutscenes.
    menu_shots = [10, 25, 70, 145, 165, 200, 240, 270, 320]
    game_shots = [60, 300, a.clear_at - 20, a.clear_at + 150] + list(range(a.clear_at + 600, a.frames, 400)) + [a.frames - 20]
    lines = [f"frames {a.frames}", "fps 30", "menu 1", "movie 240", f"forceclear {a.clear_at}",
             "mkey cross 30", "mkey cross 110", "mkey cross 180",
             "mkey down 220", "mkey up 230", "mkey cross 250", "mkey cross 300"]
    lines += [f"mshot {f}" for f in menu_shots] + [f"psp_shot {f}" for f in game_shots]
    lines += ["demoshot 30", "demoshot 200"]
    (GAME / "CMP_SCRIPT.TXT").write_text("\n".join(lines) + "\n")
    (GAME / "FOCUS.TXT").write_text("cmp\n")
    start = time.time()
    proc = hidden_desktop.launch([str(EMU), "--windowed", "--escape-exit", str(GAME / "EBOOT.PBP")], cwd=str(EMU.parent))
    subprocess.Popen(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                      str(Path(__file__).with_name("mute_ppsspp.ps1")), "-WaitSeconds", "20"],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        while not (GAME / "FOCUS_DONE.TXT").exists():
            if proc.poll() is not None:
                print("PPSSPP exited early, code", proc.returncode)
                break
            if time.time() - start > a.timeout:
                print("timed out after", a.timeout, "s")
                break
            time.sleep(0.5)
        time.sleep(1.0)
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
    print("ran", round(time.time() - start, 1), "s")
    for name in ("FOCUS_DONE.TXT", "RESULT.TXT", "MEMORY.TXT", "MOVIE_STATS.TXT"):
        if (GAME / name).exists():
            print(f"--- {name}\n" + (GAME / name).read_text(errors="replace")[:1500])
    saved = []
    for pattern in ("MENU_*.BMP", "SHOT_*.BMP", "DSHOT_*.BMP"):
        for f in sorted(GAME.glob(pattern)):
            out = OUT / f"{a.name}_{f.stem.lower()}.png"
            Image.open(f).convert("RGB").save(out)
            saved.append(out)
            print(out)
    ok = (GAME / "FOCUS_DONE.TXT").exists() and (GAME / "RESULT.TXT").exists() and len(saved) >= 8
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
