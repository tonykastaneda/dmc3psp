# The installer

Goal: one .exe a player double-clicks that turns their own Devil May Cry 3: Special Edition disc into the PSP game,
now that the EBOOT carries none of the game's data (docs/DATA_FREE_EBOOT.md). It needs nothing installed (Python is
inside it) and carries none of the game's data itself.

## Status (2026-12-14): works end to end

- `tools/build_installer.ps1` builds `build/installer/dmc3psp-installer.exe` (73.7 MB, one file).
- Against the US ISO into a fresh folder: **524 s** (8 steps at a time on a 12-thread machine), **976 files,
  2,224,630,543 bytes (2.07 GB)** in `PSP\GAME\DMC3PSP\`. Every pack (81 `DP_*.BIN`), room, stage, sound, music track,
  costume, menu file and staff-roll page is byte for byte what the build makes. The cutscenes are byte for byte what
  the current `prepare_demo.py` makes (eight in build/testroom were older, made before its last change). The movies
  differ (the installer's ffmpeg is another version), and it also makes MOVIES/GAMEOVER.MOV, which build/testroom
  didn't have.
- Rerun on a finished folder: 5 s (only the XMB pictures and the EBOOT are redone). Killed after 150 s and rerun:
  the second run skipped the 61 steps already done and finished in 452 s, with the same files as the clean run.
- Played from the installed folder in PPSSPP 2.0, muted, on the hidden desktop (`tools/test_installed.py`), from a
  fresh save: boot (1,955 ms to ready), the opening movie, the title (with the Portable logo), NEW GAME, the mode
  and character screens, Mission Select, Mission 1's start screen and movie, gameplay, a real-time cutscene, Mission
  Clear and its results (`result m=1 d=0 ... overall 2`, rank B). Stills: analysis/testroom/install_*.png. Mission 2
  from the same files (an earlier run, started straight into it): gameplay and its clear cutscene (demo 114, with
  subtitles).
- `tools/check_data_free.py --scan` passes over the unpacked installer: 797 files, 192 MB, against 1,383 windows of
  the 81 packs, the owner's art left out.

A movie bug the test found, fixed (not the installer's): once a room had loaded, a movie could fail to open
(`error=000a110c`: its buffers couldn't be allocated). Seen as Mission 1's movie failing when the mission was started
again after its clear. The stage buffer takes nearly the whole heap at the first room (stage.c, so that later rooms
don't break it up), leaving nothing for a movie's 660 KB. Now a movie that doesn't fit is played in the stage buffer
itself (`stage_borrow`), and the stage's file is read back into the same place after (`stage_restore`), so the room
is as it was. Tested in PPSSPP: Mission 1 cleared and started again (its movie plays both times), and every movie in
MOVIES/ (130) played mid-mission in Mission 2's first room (test line `allmovies n`), each without an error, the room
drawn the same before and after.

## Using it

Double-click `dmc3psp-installer.exe`:

1. **The disc.** Pick the .iso of your Devil May Cry 3: Special Edition (PS2, USA) disc. It's checked as soon as it's
   picked (below), with a green tick or a red line saying what's wrong.
2. **Where to put the game.** Your Desktop unless you choose another folder. The game goes in
   `<folder>\PSP\GAME\DMC3PSP\`; about 5 GB must be free while it works (2.1 GB stays).
3. **Install.** A progress bar, the step running now and the others alongside it, and a Cancel button. About nine
   minutes on a recent PC.
4. **Done.** The last screen says where the game is and what to do with it: copy the `PSP` folder to the root of the
   memory stick (it merges with the one there), or into PPSSPP's `memstick` folder the same way, or open the
   EBOOT.PBP with PPSSPP's File > Load.

If a step fails, the window names it, shows the end of its output and points at the log. Running it again with the
same disc and folder carries on where it stopped.

From the command line (scripts, tests; no window):

    dmc3psp-installer.exe --iso "D:\DMC3SE.iso" --output D:\out [--jobs 8] [--keep-work]

It prints its progress (when started from a console), and exits 0 when done, 1 when a step failed, 2 when it couldn't
start (wrong disc, no space), 3 when cancelled. `--window` opens the window with the fields filled in. From the
repository, `python tools/installer/dmc3_installer.py` does the same (after `build_installer.ps1` has made the
payload; it uses build/installer/venv's Python for the generators).

What it leaves in the output folder: `PSP\GAME\DMC3PSP\` (the game), `DMC3PSP-install.log` (every step's command and
output, with times) and `DMC3PSP-install-state.json` (what's been made from which disc, for a rerun). While it works,
`DMC3PSP-install-work\` holds the generated headers, each step's staging folder and the cutscenes' unpacked files;
it's removed when the install is done (`--keep-work` keeps it).

## The disc check

`Dmc3Iso.check` (tools/installer/sources.py), in order, each with its own message:

- not a file; a .chd / .cso / .zip / .7z / .rar / .mdf / .nrg / .cue ("convert it to a plain .iso first");
- no ISO 9660 file system ("isn't a PS2 disc image");
- its directory says its files run past its end ("cut short; dump the disc again");
- no `SLUS_213.61`: another disc, named from SYSTEM.CNF's boot file when it's one we know (the original Dante's
  Awakening SLUS_209.64, the European or Japanese releases, DMC 1 and 2), or just its id;
- `SLUS_213.61`'s SHA-256 isn't `a538ac05...b11a2b` ("changed: a patched or modded disc");
- GDATA.AFS, SDATA.AFS, MDATA1.AFS, MDATA2.AFS or SYSTEM.CNF missing ("incomplete or trimmed").

When the install starts it also takes the whole ISO's SHA-1 (a few seconds; the work's fingerprint, below). The dump
the port is made from is `bfcd2074...b5be6` ("(USA) (En,Ja) (Special Edition)"); another with the right executable is
let through, with a line in the log.

## How it works

### Sources

`SOURCES` in tools/installer/sources.py is a list; each entry is a `Source`: its title and hint, file or folder,
the picker's file types, whether it's required, `check(path)`, `fingerprint(path)` and `steps(path, manifest)`. The
window shows one picker per source (optional ones say so) and the engine runs every chosen source's steps; the steps'
arguments name the source's input by placeholder (`{iso}` for this one). Another source, DMC4 SE's Steam folder for
instance, is a new class (`kind = "folder"`) and a line in `SOURCES`. Today there is one: `Dmc3Iso`.

### Steps

`Dmc3Iso.steps` is tools/build_testroom.ps1's generators on the ISO, 368 steps:

| Steps | Generator | Makes |
| --- | --- | --- |
| 167 rooms, 2 stages | `prepare_stage.py` | ROOM_*.BIN (one step per room, side by side), STAGE.BIN, STAGE_M1.BIN |
| rooms and doors | `gen_rooms.py` (after the rooms) | rooms, bloody palace, crystals, secret orbs, blocks and hourglass headers |
| 55 cutscenes | `prepare_demo.py` | DEMO_, DSTG_, DAUD_*.BIN (the list is the build's `$DemoId` list) |
| 19 movies | `prepare_movies.py` | MOVIES/*.MOV, one step each (the build doesn't run it; its movies were made by hand) |
| the File pages | `prepare_file.py` | FILE.BIN, FILEPAGE.BIN and the 111 MOVIES/F*.MOV films |
| menus | `prepare_menu.py` | MENU.BIN with the PS2 Options backdrop, layout and volume art converted from the player's ISO |
| 39 more | the build's other generators | the other headers and BIN files, the XMB pictures |
| 81 packs | `header2bin.py` without `--verify` (after every header) | DP_*.BIN (the list is the build's `$DataPacks`) |
| the EBOOT | the installer itself | EBOOT.PBP |

The two lists come from tools/build_testroom.ps1 when the installer is built (`build_payload.py` writes them into
`payload/manifest.json`), so a cutscene or pack added to the build is in the next installer. A generator added to the
build needs a line in `Dmc3Iso.steps`.

`audit_stage_grids.py --repair` isn't run: it repairs stale cached stages, and the installer's are all new. The build's
separate Mission 8 and 10 rooms (300-313, 201, 206) are rooms gen_rooms.SLOTS already has, with the same slots.

### The engine

tools/installer/engine.py. Each step runs its generator in its own process (in the frozen installer, the installer
itself runs the script: `dmc3psp-installer.exe tools\prepare_stage.py ...`; that's also what a generator's own
`subprocess.run([sys.executable, ...])` reaches, and those children get no console window). Steps start as soon as
what they wait for is done, the longest first, eight at a time by default (cores - 1, at most 8; `--jobs`).

A step writes into its own staging folder: `{out}` for files beside the EBOOT, `{gen}` for headers. When it exits 0
its files move into the game folder and its headers into the work folder's `generated\`, and the state file records
them under the key (the installer's version and the ISO's SHA-1). A step that fails stops the others; the window and
the command line name it and show its output's last lines; the whole output is in the log.

Resuming: a rerun with the same key skips every step whose recorded files are all there. A step that made only
headers is run again only if a pack still has to be made (header2bin reads the types of every header). A new
installer version or another disc makes everything again.

### The EBOOT and the XMB pictures

The installer carries the EBOOT built with `build_testroom.ps1 -Publish`: our code only, no ICON0 / PIC1. The `xmb`
step runs `tools/prepare_xmb.py` as the build does (`--focus 0.6 --top 0.02`) with the installer's copies of the
owner's art, and the EBOOT step puts its ICON0.PNG and PIC1.PNG into the PBP (tools/installer/pbp.py) as
`<game>\EBOOT.PBP`. The pictures are the build's own, byte for byte.

**Where the art comes from.** The owner's branding: `.tools/branding/dmc3_portable.png` (the Portable logo) and
`.tools/xmb/PIC1_source.jpg` (the XMB background), local files the owner supplied and cleared to ship; they aren't
read from the disc. The installer bundles both (`OWNER_ART` in tools/installer/build_payload.py) and uses them:

- ICON0: the Portable logo on black (prepare_xmb);
- PIC1: the background, cropped, with the Portable logo over its left side (prepare_xmb);
- the title screen: `prepare_menu.py --logo <bundled dmc3_portable.png>`, so IMG_TITLE in MENU.BIN gets the
  Portable logo (`portable_branding.title_logo`), not the disc's. Seen in the PPSSPP test.

If the installer is built without them (they're not in Git), it falls back to the disc's art: ICON0 from the disc's
title logo and PIC1 from the title screen's Dante and Vergil (`prepare_xmb.py --disc-background`), and the disc's
logo on the title screen. `build_payload.py` says which when the installer is built.

## What's in the installer

`build_installer.ps1`:

1. a venv in build/installer/venv with pinned PyInstaller 6.22.3, Pillow 13.0.0, NumPy 2.5.4 and imageio-ffmpeg 0.8.2;
2. `build_testroom.ps1 -Publish`, its EBOOT kept as build/installer/EBOOT_publish.PBP, then `build_testroom.ps1`
   again so build/testroom keeps its usual EBOOT (`-SkipEboot` reuses the last one); both run the credit and
   data-free checks;
3. `tools/installer/build_payload.py`: the payload (the EBOOT, ffmpeg, manifest.json) and the bundle's list;
4. PyInstaller, one file, windowed;
5. `tools/installer/unpack_bundle.py` unpacks the .exe's archive (every file and every module of its PYZ) into
   build/installer/unpacked, and `tools/check_data_free.py --scan` looks through it (below). The build fails if it
   finds anything.

The bundle: Python with tkinter, Pillow and NumPy; the installer's own modules; the 65 tools/*.py the steps import
(found by following their imports from the scripts `sources.py` names); psp/testroom's 83 hand-written headers (Git's
only: header2bin's `--more-types`); the menu font (.tools/fonts/menu-font.ttf, our bold instance of Cormorant
Garamond, SIL Open Font License, OFL.txt beside it); the owner's art; the published EBOOT; and ffmpeg.

**ffmpeg** (the movies, the music, the cutscenes' sound) is imageio-ffmpeg's build of FFmpeg 9.0.2 (gyan.dev's
"essentials", GPL v3). It's run as a separate program, unchanged; shipping it means shipping its licence and pointing
at its source (ffmpeg.org, gyan.dev) with the release. The generators find it through `DMC3_FFMPEG`
(prepare_movies.py's `FFMPEG`, which the build leaves at C:\ffmpeg).

### The data-free check over the installer

`check_data_free.py --scan <folder> --owner-art <name>...`: every file is looked through for up to 24 windows of 48
varied bytes from each of the build's 81 packs (1,383 windows), and binaries for the disc's file signatures (TIM2, PNST,
MOT; our .py / .pyc / .h / .json sources name those formats, so they're looked through for the windows only). No file
may be a pack or a generated header. The owner's art files are left out by name: they're the owner's, not the disc's.

## Changes it needed elsewhere

- `demo_unpack.py` read the disc's executable from analysis/disc/SLUS_213.61 (docs/DATA_FREE_EBOOT.md missed it: it's
  `prepare_demo.py`'s import); it now reads it from the ISO (`exe_bytes`). Cutscenes byte-identical.
- `prepare_movies.FFMPEG` comes from `DMC3_FFMPEG` when it's set.
- `prepare_xmb.py --disc-background`: the fallback above.
- `check_data_free.py --scan` and `--owner-art`.
- `tools/test_installed.py`: plays an installed folder in PPSSPP (it copies it to `PSP\GAME\DMC3PSP_INSTALLTEST`,
  which leaves the other test folders alone).

## Not done

- No release: nothing published or pushed.
- Windows only for now. The installer is Python and tkinter throughout; on another system it needs a PyInstaller
  build there and that system's ffmpeg, and `CREATE_NO_WINDOW` / `taskkill` in engine.py have plain fallbacks.
- A new installer version makes everything again from scratch (its tools may have changed). Keying each step by its
  own generator's hash would let an update redo only what changed.
- Not tried on a PSP (no hardware tests yet).
