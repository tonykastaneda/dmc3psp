"""The installer's sources: what the player brings (docs/INSTALLER.md).

A source is one thing the player picks (a disc image, later a game folder): its picker, its check, and the steps that
convert it. The installer shows one picker per entry of SOURCES and runs every chosen source's steps, so another source
(DMC4 SE's Steam folder, say) is a new class here and a line in SOURCES; nothing else changes.
"""
from __future__ import annotations

import hashlib
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path

from engine import TOOLS, Step

if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))


@dataclass
class Check:
    ok: bool
    message: str                       # one line for the window: what it is, or what's wrong
    details: list = field(default_factory=list)   # more lines for the log
    fingerprint: str = ""              # filled in by fingerprint(): what a rerun compares


class Source:
    """One thing the player picks. Subclasses fill in the class attributes and check / fingerprint / steps."""
    id = ""
    title = ""            # the picker's label
    hint = ""             # under the label: what to pick
    kind = "file"         # "file" or "folder"
    filetypes = (("All files", "*.*"),)
    required = True

    def check(self, path: Path) -> Check:
        raise NotImplementedError

    def fingerprint(self, path: Path, progress=None) -> str:
        """A key for this exact input: files made from another input are made again."""
        raise NotImplementedError

    def steps(self, path: Path, manifest: dict) -> list:
        raise NotImplementedError


def sha1_of(path: Path, progress=None) -> str:
    h = hashlib.sha1()
    size = path.stat().st_size or 1
    done = 0
    with path.open("rb") as f:
        while chunk := f.read(16 << 20):
            h.update(chunk)
            done += len(chunk)
            if progress:
                progress(done / size)
    return h.hexdigest()


class Dmc3Iso(Source):
    """Devil May Cry 3: Special Edition, the US PS2 disc (SLUS_213.61), as an .iso."""
    id = "dmc3_iso"
    title = "Devil May Cry 3: Special Edition (PS2, USA) disc image"
    hint = "The .iso of your own disc (SLUS_213.61)."
    filetypes = (("PS2 disc image", "*.iso"), ("All files", "*.*"))

    EXE = "SLUS_213.61"
    EXE_SHA256 = "a538ac05f313f193fbf86d44aa6cf97764456ce1994a896cc6ef5aff17b11a2b"
    ISO_SHA1 = "bfcd207493fbd6f66bb07644d8c8880d7b7b5be6"   # "(USA) (En,Ja) (Special Edition)": the dump the port is built from
    NEEDED = ("GDATA.AFS", "SDATA.AFS", "MDATA1.AFS", "MDATA2.AFS", "SYSTEM.CNF")
    OTHER_DISCS = {   # boot files of discs that aren't this one
        "SLUS_209.64": "Devil May Cry 3: Dante's Awakening (USA), the original release, not the Special Edition",
        "SLES_541.86": "Devil May Cry 3: Special Edition (Europe), not the US disc",
        "SLES_535.35": "Devil May Cry 3 (Europe), the original release",
        "SLPM_661.95": "Devil May Cry 3: Special Edition (Japan), not the US disc",
        "SLPM_655.85": "Devil May Cry 3 (Japan), the original release",
        "SLUS_200.71": "Devil May Cry (USA)",
        "SLUS_204.84": "Devil May Cry 2 (USA)",
    }
    NOT_ISO = {".chd": "a CHD", ".cso": "a CSO", ".zso": "a ZSO", ".7z": "a 7-Zip archive", ".zip": "a ZIP archive",
               ".rar": "a RAR archive", ".bin": "a BIN/CUE image", ".cue": "a CUE sheet", ".mdf": "an MDF image",
               ".nrg": "an NRG image", ".gz": "a compressed file"}

    def check(self, path: Path) -> Check:
        path = Path(path)
        if not path.is_file():
            return Check(False, "No file there. Pick your disc image (.iso).")
        what = self.NOT_ISO.get(path.suffix.lower())
        size = path.stat().st_size
        if what and path.suffix.lower() != ".bin":
            return Check(False, f"This is {what}, not an .iso. Unpack or convert it to a plain .iso first.")
        from dmc3_image import Iso9660
        try:
            iso = Iso9660(path)
        except Exception as e:   # noqa: BLE001: any failure to read it means it isn't a usable ISO
            hint = f" It looks like {what}: convert it to a plain .iso." if what else ""
            return Check(False, f"This isn't a PS2 disc image (no ISO 9660 file system).{hint}", [repr(e)])
        with iso:
            files = iso.files
            end = max((e["offset"] + e["size"] for e in files.values()), default=0)
            if end > size:
                return Check(False, f"This disc image is cut short ({size:,} bytes; its files run to {end:,}). "
                                    "Dump the disc again.")
            boot = ""
            if "SYSTEM.CNF" in files:
                cnf = iso.read_file("SYSTEM.CNF").decode("latin1", "replace")
                m = re.search(r"BOOT2\s*=\s*cdrom0:\\?([A-Z]{4}_\d{3}\.\d{2})", cnf, re.I)
                boot = m.group(1).upper() if m else ""
            if self.EXE not in files:
                if boot in self.OTHER_DISCS:
                    return Check(False, f"This is {self.OTHER_DISCS[boot]} ({boot}). The port needs the US Special "
                                        f"Edition, {self.EXE}.")
                if boot:
                    return Check(False, f"This is another PS2 disc ({boot}), not Devil May Cry 3: Special Edition "
                                        f"(USA, {self.EXE}).")
                return Check(False, f"This disc image has no {self.EXE}: it isn't Devil May Cry 3: Special Edition (USA).")
            exe = iso.read_file(self.EXE)
            if hashlib.sha256(exe).hexdigest() != self.EXE_SHA256:
                return Check(False, f"This disc's {self.EXE} has been changed (a patched or modded disc). The port "
                                    "needs the unmodified US disc.", [f"{self.EXE} sha256 {hashlib.sha256(exe).hexdigest()}"])
            missing = [n for n in self.NEEDED if n not in files]
            if missing:
                return Check(False, f"This disc image is missing {', '.join(missing)}: it's incomplete or trimmed.")
        return Check(True, f"Devil May Cry 3: Special Edition (USA), {self.EXE}: the right disc.",
                     [f"{path} ({size:,} bytes)", f"{self.EXE} sha256 {self.EXE_SHA256} (matches)"])

    def fingerprint(self, path: Path, progress=None) -> str:
        return sha1_of(Path(path), progress)

    def verified_dump(self, fingerprint: str) -> bool:
        return fingerprint == self.ISO_SHA1

    def steps(self, path: Path, manifest: dict) -> list:
        """The build's generators (tools/build_testroom.ps1), in the same order of needs."""
        import gen_rooms
        import prepare_movies
        S = []

        def add(id_, name, script, args, weight=4.0, after=(), group="", tools_cwd=False):
            S.append(Step(id=id_, name=name, script=script, args=list(args), weight=weight, after=tuple(after),
                          group=group or "gen", tools_cwd=tools_cwd))

        iso = "{iso}"
        # Stages first: the rooms (gen_rooms builds any it's missing, one at a time; here they run side by side).
        add("stage", "Stage: the street", "prepare_stage.py", [iso, "--output", "{out}/STAGE.BIN"], 4)
        add("stage_m1", "Stage: Mission 1", "prepare_stage.py", [iso, "--output", "{out}/STAGE_M1.BIN", "--slot", "272"], 4)
        for name, slot in gen_rooms.SLOTS.items():
            add(f"room_{name}", f"Room {name}", "prepare_stage.py",
                [iso, "--output", f"{{out}}/ROOM_{name}.BIN", "--slot", str(slot)], 3.5, group="rooms")
        add("rooms", "Rooms and doors", "gen_rooms.py", [iso, "--output", "{game}", "--header", "{gen}/rooms_runtime.h"],
            20, after=["group:rooms"])
        add("skinned_model", "Dante, the enemies and the weapons", "prepare_skinned_model.py", [iso, "--output", "{gen}"], 60)
        add("combat_data", "Dante's moves", "gen_combat_data.py", ["--iso", iso, "--out", "{gen}/combat_data.h"], 10, tools_cwd=True)
        add("dante_caps", "Dante's hit shapes", "gen_dante_caps.py", [iso, "--out", "{gen}/dante_caps_runtime.h"], 4)
        add("sfx", "Sound effects", "gen_sfx.py", [iso, "--output", "{out}", "--header", "{gen}/sfx_runtime.h"], 40)
        add("room_fx", "The rooms' effects", "prepare_room_fx.py", [iso, "--output", "{out}", "--header", "{gen}/room_fx_runtime.h"], 30)
        add("unlocks", "Unlocks", "gen_unlocks.py", [iso, "--header", "{gen}/unlock_runtime.h"], 3)
        add("gallery", "The Gallery", "prepare_gallery.py", [iso, "--output", "{out}/GALLERY.BIN", "--header", "{gen}/gallery_runtime.h"], 10)
        add("costumes", "Costumes", "prepare_costumes.py", [iso, "--output", "{out}"], 20, tools_cwd=True)
        add("set_models", "Crystals and statues", "prepare_set_models.py", [iso, "--output", "{gen}", "--bins", "{out}"], 10)
        add("enemy_shadows", "Enemy shadows", "gen_enemy_shadows.py", [iso, "--header", "{gen}/enemy_shadow_runtime.h"], 5)
        add("seal_hand", "The seals' hand", "prepare_seal_hand.py", [iso, "--output", "{gen}"], 4)
        add("jester_props", "The Jester's props", "prepare_jester_props.py", [iso, "--output", "{gen}"], 4)
        add("lady_wire", "Lady's grapple", "prepare_lady_wire.py", [iso, "--output", "{gen}"], 4)
        add("music", "Music", "gen_music.py", [iso, "--output", "{out}", "--header", "{gen}/music_runtime.h"], 60)
        for demo in manifest["demos"]:
            # After the rooms: a cutscene set in a room takes that room's ROOM_nnn.BIN as its DSTG_nnn.BIN, and writes
            # none if it isn't built yet (it then plays on whatever stage is loaded).
            add(f"demo_{demo:03d}", f"Cutscene {demo}", "prepare_demo.py", [iso, str(demo), "--output", "{out}", "--rooms", "{game}"], 15,
                after=["rooms"], group="demos")
        for boss, script in (("gigapede", None), ("cerberus", "prepare_cerberus.py"), ("agni_rudra", "prepare_agni_rudra.py"),
                             ("beowulf", "prepare_beowulf.py"), ("arachne", "prepare_arachne.py"),
                             ("soul_eater", "prepare_soul_eater.py"), ("vergil", "prepare_vergil.py"),
                             ("vergil_player", "prepare_vergil_player.py"), ("arkham", "prepare_arkham.py"),
                             ("doppelganger", "prepare_doppelganger.py"), ("geryon", "prepare_geryon.py"),
                             ("leviathan", "prepare_leviathan.py"), ("nausika", "prepare_nausika.py"),
                             ("mission13", "prepare_mission13.py"), ("mission8", "prepare_mission8.py"),
                             ("hud", "prepare_hud.py"), ("fx", "prepare_fx.py"), ("native_fx", "native_fx.py"),
                             ("vanguard", "prepare_vanguard.py")):
            label = {"hud": "The HUD", "fx": "Effects", "native_fx": "The game's effects", "vanguard": "Hell Vanguard",
                     "mission13": "Mission 13", "mission8": "Mission 8", "vergil_player": "Vergil (partner)",
                     "agni_rudra": "Agni & Rudra", "soul_eater": "Soul Eater", "doppelganger": "Doppelganger"}.get(
                boss, boss.replace("_", " ").title())
            if script is None:
                add(boss, label, "prepare_gigapede.py", [iso, "--output", "{gen}/gigapede_runtime.h"], 10)
            else:
                add(boss, label, script, [iso, "--output", "{gen}"], 30 if boss in ("native_fx", "hud", "vanguard") else 12)
        add("new_vergil", "Vergil mode", "prepare_new_vergil.py",
            [iso, "--output", "{out}", "--header", "{gen}/new_vergil_data.h"], 15, tools_cwd=True)
        add("xmb", "The XMB's icon and background", "prepare_xmb.py",
            [iso, "--output", "{out}", "--logo", "{art}/branding/dmc3_portable.png",
             "--background", "{art}/xmb/PIC1_source.jpg", "--focus", "0.6", "--top", "0.02", "--disc-background"], 3)
        # The title screen's logo (IMG_TITLE) is the bundled Portable logo too (portable_branding.title_logo).
        add("menu", "Menus", "prepare_menu.py", [iso, "--output", "{out}/MENU.BIN", "--header", "{gen}/menu_runtime.h",
                                                 "--logo", "{art}/branding/dmc3_portable.png"], 15)
        add("map", "The map", "prepare_map.py", [iso, "--output", "{out}/MAP.BIN", "--header", "{gen}/map_runtime.h"], 5)
        add("file", "The File pages and their films", "prepare_file.py",
            [iso, "--output", "{out}/FILE.BIN", "--header", "{gen}/file_runtime.h", "--pages", "{out}/FILEPAGE.BIN",
             "--movies", "{out}/MOVIES"], 150, tools_cwd=True)
        add("cameras", "Cameras", "gen_cameras.py", [iso, "--header", "{gen}/camera_runtime.h"], 8)
        add("messages", "Messages", "gen_messages.py", [iso, "--header", "{gen}/messages_runtime.h"], 4)
        add("staffroll", "The staff roll", "prepare_staffroll.py", [iso, "--output", "{out}"], 5)
        add("chess", "The chessboard", "prepare_chess.py", [iso, "--output", "{gen}/chess_runtime.h"], 4)
        for movie in prepare_movies.MOVIES:
            add(f"movie_{movie.lower()}", f"Movie {movie}", "prepare_movies.py", [iso, "--output", "{out}/MOVIES", movie],
                40, group="movies")
        # Then the tables: every header into its pack (header2bin without --verify: that needs psp-gcc).
        for pack in manifest["data_packs"]:
            add(f"pack_{pack}", f"Pack {pack_file(pack)}", "header2bin.py",
                ["{work}/generated/" + pack + ".h", "--types", "{work}/generated", "--more-types", "{src}",
                 "--out", "{out}", "--stub", "{work}/stub"], 3, after=["group:gen"], group="packs")
        return S


def pack_file(pack: str) -> str:
    return "DP_" + re.sub(r"_runtime$", "", pack).upper() + ".BIN"


SOURCES = [Dmc3Iso()]
