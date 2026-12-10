"""Check Mission Select, Continue, and memory-stick saves in a private PPSSPP install."""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import hidden_desktop


ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build" / "testroom"
DEFAULT_EMULATOR = Path(r"E:\SYSTEMS\PPSSPP-2.0\PPSSPPWindows64.exe")
COMMON = "fps 30\nturbo 0\nmenu 1\ncampaign 1\nautosave 1\nnodemo\n"
LOAD_AND_SAVE = """mkey right 30
mkey cross 50
mkey cross 110
mkey cross 160
mkey cross 220
mkey down 265
mkey down 275
mkey down 285
mkey cross 302
mkey up 323
mkey up 333
mkey up 343
mkey cross 365
mkey cross 415
"""
FRESH = """frames 1100
death 1
hitme 30 0 22000
killevery 200
killuntil 1001
fastwaves 1
gkey cross 155
gkey left 165
gkey cross 175
psp_shot 125
psp_shot 260
mkey cross 30
mkey right 75
mkey cross 100
mkey cross 145
mkey cross 200
mkey down 245
mkey down 255
mkey down 265
mkey cross 280
mkey up 300
mkey up 310
mkey up 320
mkey cross 340
mkey cross 390
"""
THREE = """frames 1230
death 1
gotoroom 65 3
gotoroom 100 4
place 125 1800 0 1950 -90
place 665 2168 183 1624 180
circle 670 673
hitme 710 0 22000
gkey cross 845
gkey left 855
gkey cross 865
gotoroom 920 4
gotoroom 960 5
gotoroom 1010 6
gotoroom 1110 100
circle 1118 1200 8
gotoroom 1160 100
"""
PAUSE_SAVE = """frames 260
mkey right 30
mkey cross 50
mkey cross 110
mkey cross 160
mkey cross 220
gkey start 150
gkey down 170
gkey cross 185
psp_shot 175
psp_shot 240
"""
REPLAY = """frames 120
mkey right 30
mkey cross 50
mkey left 98
mkey left 106
mkey left 114
mkey cross 132
mkey cross 182
lgun 25 27
lmelee 42 44
"""


def prepare(emulator, portable):
    stick = portable / "memstick"
    game = stick / "PSP" / "GAME" / "DMC3CAMPAIGN"
    game.mkdir(parents=True)
    shutil.copy2(emulator, portable)
    shutil.copytree(emulator.parent / "assets", portable / "assets")
    dll = emulator.parent / "d3dcompiler_47.dll"
    if dll.exists():
        shutil.copy2(dll, portable)
    (portable / "memstick_dir.txt").write_text(f"{stick}\n", encoding="utf-8")
    system = stick / "PSP" / "SYSTEM"
    system.mkdir()
    (system / "ppsspp.ini").write_text("[Graphics]\nGraphicsBackend = 0\n", encoding="ascii")
    files = [BUILD / "EBOOT.PBP", BUILD / "MENU.BIN", BUILD / "STAGE.BIN"]
    for prefix in ("ROOM_", "DEMO_", "DSTG_", "DAUD_", "BGM_", "SFX_", "STAFF_", "FXRM_", "SETM_"):
        files.extend(BUILD.glob(f"{prefix}*.BIN"))
    for src in files:
        dst = game / src.name
        try:
            os.link(src, dst)
        except OSError:
            shutil.copy2(src, dst)
    return game, stick / "PSP" / "SAVEDATA" / "DMC3PORTABLE0000" / "DATA.BIN"


def run_phase(executable, game, out, script):
    out.mkdir()
    report = game / "FOCUS_DONE.TXT"
    report.unlink(missing_ok=True)
    (game / "FOCUS.TXT").write_text("cmp\n", encoding="ascii")
    (game / "CMP_SCRIPT.TXT").write_text(COMMON + script, encoding="ascii")
    # On a hidden desktop, so the run never shows a window or takes focus (tools/hidden_desktop.py).
    proc = hidden_desktop.launch([str(executable), "--windowed", "--escape-exit", str(game / "EBOOT.PBP")],
                                 cwd=executable.parent)
    # Muted in the Windows volume mixer as its audio starts (tools/mute_ppsspp.ps1), in the background.
    subprocess.Popen(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                      str(Path(__file__).resolve().parents[1] / "mute_ppsspp.ps1"), "-WaitSeconds", "20"],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    deadline = time.monotonic() + 95
    try:
        while proc.poll() is None and not report.exists() and time.monotonic() < deadline:
            time.sleep(0.25)
        if report.exists() and proc.poll() is None:
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                pass  # Some PPSSPP builds keep the window open after the game exits.
    finally:
        if proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=10)
        for label in ("CMP_OUT.TXT", "FOCUS_DONE.TXT", "SEAL_LOG.TXT", "VANGUARD_LOG.TXT"):
            data = game / label
            if data.exists():
                data.replace(out / label)
        for pattern in ("MENU_*.BMP", "SHOT_*.BMP"):
            for shot in game.glob(pattern):
                shot.replace(out / shot.name)
    if not (out / report.name).is_file():
        raise RuntimeError(f"No completion marker for {out.name}. Evidence is in {out}.")
    return (out / report.name).read_text(encoding="ascii")


def require_report(report, mission, cleared, available, equipment, continues):
    expected = (f"campaign mission={mission} difficulty=1 cleared=00000/{cleared:05x} "
                f"available=00001/{available:05x} got={equipment:04x}")
    line = next((line for line in report.splitlines() if line.startswith("campaign ")), "")
    if not line.startswith(expected) or not line.endswith(f"continues={continues}"):
        raise RuntimeError(f"Expected {expected}, continues={continues}. Got {line!r}.")


def rooms_visited(out):
    rooms = [int(line.split()[-6]) for line in (out / "CMP_OUT.TXT").read_text().splitlines()]
    return [room for i, room in enumerate(rooms) if i == 0 or room != rooms[i - 1]]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--emulator", type=Path, default=DEFAULT_EMULATOR)
    args = parser.parse_args()
    output_root = ROOT / "build" / "tests"
    output_root.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="campaign-flow-", dir=output_root))
    print(f"Evidence: {output}", flush=True)
    emulator = args.emulator.resolve()
    portable = output / "PPSSPP"
    game, savedata = prepare(emulator, portable)
    executable = portable / emulator.name

    fresh = output / "01-new-game"
    require_report(run_phase(executable, game, fresh, FRESH), 2, 1, 3, 0x3C21, 1)
    if rooms_visited(fresh) != [0, 1] or not savedata.is_file():
        raise RuntimeError("Fresh New Game did not progress from Mission 1 to Mission 2 and save.")
    print("New Game, Continue, Mission 1 clear, and memory-stick Save passed.", flush=True)

    two = output / "02-reload-mission-two"
    script = "frames 560\nfastwaves 1\nkillevery 45\nkilluntil 360\n" + LOAD_AND_SAVE
    require_report(run_phase(executable, game, two, script), 3, 3, 7, 0x3C21, 0)
    if rooms_visited(two) != [1, 2]:
        raise RuntimeError("Load Game did not start the saved Mission 2 and advance to Mission 3.")

    three = output / "03-earn-equipment"
    swings = "".join(f"triangle {f} {f + 2}\n" for f in range(137, 650, 12))
    require_report(run_phase(executable, game, three, THREE + swings + LOAD_AND_SAVE), 4, 7, 15, 0x3C63, 1)
    if rooms_visited(three) != [2, 3, 4, 5, 6, 100]:
        raise RuntimeError("Mission 3 did not go through the Bullseye seal and the Cerberus exit to Mission 4.")
    print("Load Game, Missions 2 and 3, the Bullseye seal, and equipment awards passed.", flush=True)

    replay = output / "04-reload-and-equip"
    result = run_phase(executable, game, replay, REPLAY)
    require_report(result, 1, 7, 15, 0x3C63, 0)
    if not re.search(r"^own=0x3c63 melee=1 gun=6 ", result, re.MULTILINE):
        raise RuntimeError("The reloaded campaign could not equip Cerberus and the Shotgun in the Mission 1 replay.")
    print("Saved progress and both earned weapons survived a new emulator process.")

    # Load, start the saved Mission 4, then pause and use Save Data mid-mission.
    paused = output / "05-pause-save"
    before = savedata.stat().st_mtime_ns
    result = run_phase(executable, game, paused, PAUSE_SAVE)
    require_report(result, 4, 7, 15, 0x3C63, 0)
    if "savedata start=0x00000000 result=0x00000000" not in result or savedata.stat().st_mtime_ns == before:
        raise RuntimeError(f"The pause menu's Save Data did not write the save. Evidence is in {paused}.")
    print("The pause menu's Save Data saved mid-mission.")


if __name__ == "__main__":
    main()
