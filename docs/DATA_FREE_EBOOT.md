# A data-free EBOOT

Goal: an EBOOT with none of the game's data in it, so it can be published, with an installer building everything else
from the player's own ISO. Today the data files beside the EBOOT (STAGE.BIN, MENU.BIN, ROOM_*, DEMO_*, MOVIES, ...)
are already built from the ISO; this is what is still compiled in, and the plan to move it out.

## Status (2026-12-14): done

- Every generated header's tables are in a pack (81 `DP_*.BIN`, 33.4 MB) beside the EBOOT, read at start-up; the
  EBOOT went from 34,676,939 to 1,475,275 bytes (1,307,496 with `-Publish`). See Measurements for boot and heap.
- Only two generated headers stay compiled in, both our own work: combat_moves.h and combat_moves_table.h (Dante's
  phases from tools/moveset_phases.py). Their velocities, which are the game's, are in DP_COMBAT_DATA.BIN.
- Every generator the build runs reads only the ISO (and the repository's tools); nothing reads analysis/.
- `tools/check_data_free.py` runs in every build and fails it on game data left in.
- An installer runs the same generators on the player's ISO, then `tools/header2bin.py` without `--verify` (that
  check needs psp-gcc; the installer needs only Python), and copies the packs beside the EBOOT. If a pack is missing
  or doesn't match, the EBOOT names it on screen and stops.

## What is compiled in before (the inventory) (2026-12-13, master 4b617aa)

Every header the build generates into `build/testroom/generated` (and `combat_data.h` beside the sources), with its
text size (the compiled data is smaller: about a quarter for byte arrays, more for tables), its generator, and what
the generator needs besides the ISO. 81 headers, 153.3 MB of text.

| Header | Text bytes | Generator | Needs |
| --- | ---: | --- | --- |
| `motion_runtime.h` | 59,390,644 | `tools/prepare_skinned_model.py` | ISO only |
| `native_fx_runtime.h` | 16,801,547 | `tools/native_fx.py` | ISO only |
| `enemy_runtime.h` | 14,691,869 | `tools/prepare_skinned_model.py` | ISO only |
| `boss_vergil_runtime.h` | 4,874,899 | `tools/prepare_vergil.py` | ISO only |
| `vanguard_motions.h` | 4,454,667 | `tools/prepare_vanguard.py` | ISO only |
| `boss_cerberus_motions.h` | 3,871,648 | `tools/prepare_cerberus.py` | ISO only |
| `mission8_runtime.h` | 3,853,577 | `tools/prepare_mission8.py` | ISO only |
| `boss_leviathan_runtime.h` | 3,778,135 | `tools/prepare_leviathan.py` | ISO only |
| `boss_nausika_runtime.h` | 3,704,603 | `tools/prepare_nausika.py` | ISO only |
| `hud_runtime.h` | 3,365,579 | `tools/prepare_hud.py` | ISO only |
| `set_models_runtime.h` | 2,745,651 | `tools/prepare_set_models.py` | ISO only |
| `devil_runtime.h` | 2,419,097 | `tools/prepare_skinned_model.py` | ISO only |
| `boss_vergil_motions.h` | 2,312,523 | `tools/prepare_vergil.py` | ISO only |
| `boss_vergilpl_motions.h` | 2,289,305 | `tools/prepare_vergil_player.py` | ISO only |
| `boss_geryon_runtime.h` | 2,236,146 | `tools/prepare_geryon.py` | ISO only |
| `boss_cerberus_runtime.h` | 2,169,995 | `tools/prepare_cerberus.py` | ISO only |
| `boss_geryon_motions.h` | 2,167,076 | `tools/prepare_geryon.py` | ISO only |
| `boss_arkham_motions.h` | 2,052,270 | `tools/prepare_arkham.py` | ISO only |
| `mission13_runtime.h` | 1,661,929 | `tools/prepare_mission13.py` | ISO only |
| `boss_arkham_runtime.h` | 1,585,069 | `tools/prepare_arkham.py` | ISO only |
| `boss_doppel_motions.h` | 1,532,927 | `tools/prepare_doppelganger.py` | ISO only |
| `gigapede_runtime.h` | 1,511,720 | `tools/prepare_gigapede.py` | ISO only |
| `vanguard_runtime.h` | 1,385,145 | `tools/prepare_vanguard.py` | ISO only |
| `model_runtime.h` | 1,137,456 | `tools/prepare_arkham.py` | ISO only |
| `boss_doppel_runtime.h` | 814,204 | `tools/prepare_doppelganger.py` | ISO only |
| `camera_runtime.h` | 679,248 | `tools/camera_check.py` | ISO only |
| `rooms_runtime.h` | 549,548 | `tools/enemy_audit.py` | ISO only |
| `jester_props_runtime.h` | 527,353 | `tools/prepare_jester_props.py` | ISO only |
| `fx_runtime.h` | 370,010 | `tools/gen_sfx.py` | ISO only |
| `vanguard_fx_runtime.h` | 341,833 | `tools/vanguard_fx.py` | ISO only |
| `boss_leviathan_motions.h` | 246,985 | `tools/prepare_leviathan.py` | ISO only |
| `beowulf_runtime.h` | 239,884 | `tools/prepare_skinned_model.py` | ISO only |
| `messages_runtime.h` | 212,276 | `tools/gen_messages.py` | ISO only |
| `kalina_runtime.h` | 203,102 | `tools/prepare_skinned_model.py` | ISO only |
| `lady_wire_runtime.h` | 173,677 | `tools/prepare_lady_wire.py` | ISO only |
| `agni_runtime.h` | 173,007 | `tools/prepare_skinned_model.py` | ISO only |
| `artemis_runtime.h` | 169,156 | `tools/prepare_skinned_model.py` | ISO only |
| `seal_hand_runtime.h` | 168,513 | `tools/prepare_seal_hand.py` | ISO only |
| `shotgun_runtime.h` | 163,961 | `tools/prepare_skinned_model.py` | ISO only |
| `spiral_runtime.h` | 162,897 | `tools/prepare_skinned_model.py` | ISO only |
| `blocks_runtime.h` | 154,688 | `tools/gen_rooms.py` | ISO only |
| `hourglass_runtime.h` | 151,011 | `tools/gen_rooms.py` | ISO only |
| `ebony_runtime.h` | 140,921 | `tools/prepare_skinned_model.py` | ISO only |
| `ivory_runtime.h` | 140,478 | `tools/prepare_skinned_model.py` | ISO only |
| `cerberus_runtime.h` | 131,239 | `tools/prepare_skinned_model.py` | ISO only |
| `coat_runtime.h` | 128,246 | `tools/prepare_costumes.py` | ISO only |
| `enemy_shadow_runtime.h` | 122,603 | `tools/gen_enemy_shadows.py` | ISO only |
| `new_vergil_data.h` | 118,945 | `tools/prepare_new_vergil.py` | ISO only |
| `boss_nausika_motions.h` | 111,123 | `tools/prepare_nausika.py` | ISO only |
| `nevan_runtime.h` | 88,417 | `tools/prepare_skinned_model.py` | ISO only |
| `rebellion_runtime.h` | 78,318 | `tools/prepare_skinned_model.py` | ISO only |
| `sfx_runtime.h` | 76,306 | `tools/gen_sfx.py` | ISO only |
| `bloody_palace_runtime.h` | 60,716 | `tools/gen_rooms.py` | ISO only |
| `menu_runtime.h` | 52,836 | `tools/prepare_menu.py` | ISO only |
| `vergil_player_data.h` | 52,407 | `tools/prepare_new_vergil.py` | ISO only |
| `enemy_ai_runtime.h` | 40,407 | `tools/prepare_agni_rudra.py` | ISO only |
| `file_runtime.h` | 40,188 | `tools/prepare_file.py` | ISO only |
| `map_runtime.h` | 29,193 | `tools/prepare_map.py` | ISO only |
| `dante_caps_runtime.h` | 25,294 | `tools/gen_dante_caps.py` | ISO only |
| `trail_runtime.h` | 18,312 | `tools/native_fx.py` | ISO only |
| `dante_shadow_runtime.h` | 14,321 | `tools/gen_dante_caps.py` | ISO only |
| `chess_runtime.h` | 13,435 | `tools/prepare_chess.py` | ISO only |
| `beowulf_groups.h` | 12,714 | `tools/prepare_skinned_model.py` | ISO only |
| `agni_rudra_scripts.h` | 11,927 | `tools/prepare_agni_rudra.py` | ISO only |
| `boss_cerberus_scripts.h` | 11,204 | `tools/prepare_cerberus.py` | ISO only |
| `boss_vergil_scripts.h` | 10,749 | `tools/prepare_vergil.py` | ISO only |
| `beowulf_scripts.h` | 7,328 | `tools/prepare_beowulf.py` | ISO only |
| `music_runtime.h` | 6,964 | `tools/gen_music.py` | reads analysis/disc/SLUS_213.61 (an extracted copy of the ISO's executable) |
| `vanguard_ai.h` | 6,459 | `tools/prepare_vanguard.py` | ISO only |
| `arachne_scripts.h` | 4,646 | `tools/prepare_arachne.py` | ISO only |
| `room_fx_runtime.h` | 3,033 | `tools/prepare_room_fx.py` | ISO only |
| `soul_eater_scripts.h` | 2,231 | `tools/prepare_soul_eater.py` | ISO only |
| `crystal_runtime.h` | 2,160 | `tools/gen_rooms.py` | ISO only |
| `unlock_runtime.h` | 1,792 | `tools/gen_unlocks.py` | ISO only |
| `gallery_runtime.h` | 1,379 | `tools/prepare_gallery.py` | ISO only |
| `secret_orbs_runtime.h` | 1,349 | `tools/gen_rooms.py` | ISO only |
| `chess_knight_runtime.h` | 1,248 | `tools/prepare_chess.py` | ISO only |
| `boss_arkham_attacks.h` | 706 | `tools/prepare_arkham.py` | ISO only |
| `boss_doppel_regions.h` | 335 | `tools/prepare_doppelganger.py` | ISO only |
| `boss_geryon_windows.h` | 201 | `tools/prepare_geryon.py` | ISO only |
| `psp/testroom/combat_data.h` | 278,959 | `tools/gen_combat_data.py` | reads analysis/moveset (motion_scripts.json, command_table.csv, motion_calls.csv from the decompilation), analysis/assets/gdata chunk 11 and analysis/disc/SLUS_213.61 |

Two generators need more than the ISO: `gen_music.py` (it opens the extracted executable under analysis/disc) and
`gen_combat_data.py` (it reads the moveset notes under analysis/moveset, some from the Ghidra decompilation). Every
other generator reads only the ISO (and the repository's own tools).

## The plan

1. Each header in turn becomes a `.BIN` written by its generator beside the EBOOT and loaded at start-up (or when
   needed), as STAGE.BIN, MENU.BIN and the DEMO files are; built and tested in PPSSPP after each, committed separately.
2. `gen_music.py` and `gen_combat_data.py` read the same facts from the ISO (`SLUS_213.61` and the disc's files); a fact
   only in our notes becomes a small table in the generator's own code.
3. `tools/check_data_free.py` scans the built EBOOT and the generated sources for game data left in, in the build.

## The ISO alone (step 3)

- `gen_music.py` reads `SLUS_213.61` from the ISO (it used the extracted copy under analysis/disc).
- `gen_combat_data.py` takes `--iso`: pl000's scripts come from GDATA 0's chunk 5 (`motion_scripts.scripts_of`), the
  command table from the disc's executable (`command_table.rows_of`), chunks 9 and 11 from the same pack, and the
  executable's tables from the disc. The scripts' opening blends, which our notes had read from the decompiled
  handlers (motion_calls.csv), are a table in the generator's own code (`START_BLENDS`, 360 entries: our reading of
  the code's call arguments, not the game's data). Its header now goes to build/testroom/generated like the others
  (it was psp/testroom/combat_data.h, local), and it is byte for byte what the notes gave.

No generator the build runs reads analysis/ now. (One was missed: `demo_unpack.py`, which `prepare_demo.py` imports,
read analysis/disc/SLUS_213.61; it reads the ISO's since the installer, docs/INSTALLER.md.)

## The check (step 4)

`tools/check_data_free.py` runs at the end of every build (after the EBOOT is packed) and fails it when:

1. a header in build/testroom/generated is neither on `$DataPacks` nor one of our own (`OWN_HEADERS`: combat_moves.h
   and combat_moves_table.h, Dante's generated phases from tools/moveset_phases.py; their velocities, which are the
   game's weapon config, went into DP_COMBAT_DATA.BIN as `gen_move_air`, applied by combat_init);
2. a stub or loader in build/testroom/generated_stub holds a table;
3. the linked executable holds any listed pack's data (up to 24 windows of 48 varied bytes from each pack, pointer words
   skipped) or the disc's file signatures (TIM2, PNST, MOT); eleven tiny packs (a few hundred bytes of small numbers:
   unlock bits, script windows) have nothing telling enough to look for, and rest on check 1;
4. a hand-written source has a run of over 200 numbers (a pasted table).

Tried against an executable with 4 KB of DP_SFX.BIN appended: it fails, naming the pack.

The PBP's other parts: `-Publish` packs the EBOOT without ICON0.PNG / PIC1.PNG, which tools/prepare_xmb.py makes from
the player's files (the disc's logo, the player's own background); the installer can add them.

## Measurements

| | EBOOT bytes | Boot (in-app, main to ready) | Heap free after boot |
| --- | ---: | ---: | ---: |
| Before (4b617aa) | 34,676,939 | 788 ms | 5,952 KB |
| After (a915a22), everything in 81 packs | 1,475,275 | 1,948 ms | 5,824 KB |
| After, `-Publish` (no XMB pictures) | 1,307,496 | | |

Boot is MEMORY.TXT's `boot_ms` on PPSSPP 2.0 (the street, `ppsspp_scene.py --street`), three runs each time, all three
the same. From the emulator's launch to that report being written: 1.69 s before, 2.81 s after (the same code built
both ways, measured the same day).

- **Size.** The EBOOT is 4% of what it was. The packs beside it come to 33,356,224 bytes; their data matches the old
  `.rodata` (33,279,376 bytes against 33,303,152).
- **Boot.** 1.16 s more in PPSSPP: before, the 34 MB of tables came in with the EBOOT, which the emulator loads on the
  host before the game starts; now the game reads 33 MB of packs through sceIoRead, which PPSSPP times like a memory
  stick. Each pack is one read, so the loader can't do much better. On a PSP the system also reads the EBOOT from the
  stick, so the two should be closer there; that isn't measured (no hardware tests yet). Loading a mission's packs
  only when it needs them would cut this, but changes every place the tables are used.
- **Heap.** 128 KB less after boot (heap_probe counts in 64 KB steps): the 7,000 table pointers (28 KB of .bss), their
  slot table (28 KB) and the allocator's rounding. The first version lost 320 KB; reading each pack's offsets into
  its own block's tail and handing it back in place, and loaders that are a table instead of code per pointer (.text
  was 127 KB bigger, now 6 KB), won most of that back.

## Progress

How each move is tested: stills of the scenes it touches against a build without it (identical below the CPU / GE
readout), and the test report's lines. Tests now run the real-time parts (the enemies' animation, the HUD's fades, the
cutscenes) on a fixed clock (`game_clock.h`) so a build's speed in the emulator doesn't move them. One limit remains:
Mission 2's enemies can arrive a few frames apart between builds that change its loading (the sound pack does), so
there the check is the report (sounds played, none missing) and the pack's byte-for-byte match with psp-gcc.
A mission whose start runs an event (Mission 5's) can also start its enemies a few frames apart between builds (the
AI's first random draw comes at a different frame: its timing follows the sound threads). For the enemies' own data the
check is the street with every kind lined up (`lineup 1`), which is identical.

How a header moves out: `tools/header2bin.py` reads it (its typedefs, #defines and tables; the types from every
header in the folder), lays the tables out as psp-gcc would and writes `DP_<NAME>.BIN` (the data, with a list of the
words that are pointers into it), a stub header with no data (the typedefs, the counts, and each table as a pointer)
and its loader `dp_<name>.c`. `psp/testroom/dpack.c` reads a pack and relocates its pointers; main.c loads every pack
at start-up (`dp_load_all`, generated from the build's `$DataPacks` list). Our builds check each pack against
psp-gcc's own layout of the original header (`--verify`: every table's bytes, the pointers aside); the installer needs
only Python.

| Header | Pack | Tested |
| --- | --- | --- |
| `unlock_runtime.h` | DP_UNLOCK.BIN (1 KB) | Mission 1 cleared with every Normal clear: the same unlock bits (0300da03 / 00001004) and notices |
| `music_runtime.h` | DP_MUSIC.BIN (2 KB) | Mission 2: the same room tracks with and without it (-1, 104: the report's new "music track" line) |
| `model_runtime.h` | DP_MODEL.BIN, 230 KB | the street: Dante drawn as before |
| `coat_runtime.h` | DP_COAT.BIN, 36 KB | the street: the same frame, coat and all |
| `rebellion_runtime.h` | DP_REBELLION.BIN, 16 KB | the street: Rebellion on his back |
| `cerberus_runtime.h` | DP_CERBERUS.BIN, 29 KB | the street with Cerberus equipped: drawn |
| `agni_runtime.h` | DP_AGNI.BIN, 42 KB | the street with Agni & Rudra equipped: drawn |
| `nevan_runtime.h` | DP_NEVAN.BIN, 18 KB | the street with Nevan equipped: drawn |
| `beowulf_runtime.h` | DP_BEOWULF.BIN, 55 KB | the street with Beowulf equipped: drawn |
| `ebony_runtime.h` | DP_EBONY.BIN, 26 KB | the street: Ebony drawn |
| `ivory_runtime.h` | DP_IVORY.BIN, 26 KB | the street: Ivory drawn |
| `shotgun_runtime.h` | DP_SHOTGUN.BIN, 32 KB | the street with the shotgun equipped: drawn |
| `artemis_runtime.h` | DP_ARTEMIS.BIN, 34 KB | the street with Artemis equipped: drawn |
| `spiral_runtime.h` | DP_SPIRAL.BIN, 32 KB | the street with Spiral equipped: the same pixels as without the pack |
| `kalina_runtime.h` | DP_KALINA.BIN, 46 KB | the street with Kalina Ann equipped: the same pixels as without the pack |
| `trail_runtime.h` | DP_TRAIL.BIN, 4 KB | Rebellion's combo in the street: the sword trail's stills identical with and without the pack |
| `dante_shadow_runtime.h` | DP_DANTE_SHADOW.BIN, 6 KB | the street and Mission 2: identical stills (his shadow drawn) |
| `dante_caps_runtime.h` | DP_DANTE_CAPS.BIN, 12 KB | Rebellion's combo and Mission 2: identical stills with and without the pack |
| `sfx_runtime.h` | DP_SFX.BIN, 29 KB | Mission 2: enemy and Dante sounds play, none missing; the pack matches psp-gcc's layout byte for byte (the scene's enemies arrive a few frames apart between builds, see above) |
| `chess_knight_runtime.h` | DP_CHESS_KNIGHT.BIN, 1 KB | Mission 18's chessboard (room 401): identical stills with and without the pack |
| `agni_rudra_scripts.h` | DP_AGNI_RUDRA_SCRIPTS.BIN, 7 KB | Agni & Rudra's fight (Mission 5, room 121): identical stills with and without the pack |
| `boss_cerberus_scripts.h` | DP_BOSS_CERBERUS_SCRIPTS.BIN, 6 KB | Cerberus in his arena (Mission 3, start room 6, placed at 2500, 2200): identical stills at frames 260 and 500 with and without the pack |
| `boss_cerberus_runtime.h` | DP_BOSS_CERBERUS.BIN, 595 KB | Cerberus in his arena: identical stills at frames 260 and 500 |
| `boss_cerberus_motions.h` | DP_BOSS_CERBERUS_MOTIONS.BIN, 860 KB | Cerberus in his arena: identical stills at frames 260 and 500 |
| `boss_arkham_attacks.h` | DP_BOSS_ARKHAM_ATTACKS.BIN, under 1 KB | Arkham's room (Mission 19, 421): identical stills; the boss's data byte-checked |
| `boss_arkham_runtime.h` | DP_BOSS_ARKHAM.BIN, 412 KB | Arkham's room: identical stills; the boss's data byte-checked |
| `boss_arkham_motions.h` | DP_BOSS_ARKHAM_MOTIONS.BIN, 458 KB | Arkham's room: identical stills; the boss's data byte-checked |
| `boss_geryon_windows.h` | DP_BOSS_GERYON_WINDOWS.BIN, under 1 KB | Geryon's bridge (Mission 12, 228): identical stills; the data byte-checked |
| `boss_geryon_runtime.h` | DP_BOSS_GERYON.BIN, 587 KB | Geryon's bridge: identical stills; the data byte-checked |
| `boss_geryon_motions.h` | DP_BOSS_GERYON_MOTIONS.BIN, 520 KB | Geryon's bridge: identical stills; the data byte-checked |
| `boss_vergil_scripts.h` | DP_BOSS_VERGIL_SCRIPTS.BIN, 5 KB | Vergil mode (his model is the boss's) and Mission 13: identical stills |
| `boss_vergil_runtime.h` | DP_BOSS_VERGIL.BIN, 1.3 MB | Vergil mode (his model is the boss's) and Mission 13: identical stills |
| `boss_vergil_motions.h` | DP_BOSS_VERGIL_MOTIONS.BIN, 560 KB | Vergil mode and Mission 13: identical stills |
| `boss_vergilpl_motions.h` | DP_BOSS_VERGILPL_MOTIONS.BIN, 560 KB | Vergil mode and Mission 13: identical stills |
| `vergil_player_data.h` | DP_VERGIL_PLAYER_DATA.BIN, 25 KB | Vergil mode and Mission 13: identical stills |
| `new_vergil_data.h` | DP_NEW_VERGIL_DATA.BIN, 55 KB | Vergil mode (his slash) and Mission 13: identical stills |
| `boss_doppel_regions.h` | DP_BOSS_DOPPEL_REGIONS.BIN, under 1 KB | the street and Mission 2: identical stills; the boss's data byte-checked |
| `boss_doppel_runtime.h` | DP_BOSS_DOPPEL.BIN, 231 KB | the street and Mission 2: identical stills; the boss's data byte-checked |
| `boss_doppel_motions.h` | DP_BOSS_DOPPEL_MOTIONS.BIN, 380 KB | the street and Mission 2: identical stills; the boss's data byte-checked |
| `boss_leviathan_runtime.h` | DP_BOSS_LEVIATHAN.BIN, 919 KB | Missions 8 and 13: identical stills |
| `boss_leviathan_motions.h` | DP_BOSS_LEVIATHAN_MOTIONS.BIN, 60 KB | Missions 8 and 13: identical stills |
| `boss_nausika_runtime.h` | DP_BOSS_NAUSIKA.BIN, 887 KB | Missions 8 and 13: identical stills |
| `boss_nausika_motions.h` | DP_BOSS_NAUSIKA_MOTIONS.BIN, 27 KB | Missions 8 and 13: identical stills |
| `mission8_runtime.h` | DP_MISSION8.BIN, 0.9 MB | Missions 8 and 13: identical stills |
| `mission13_runtime.h` | DP_MISSION13.BIN, 400 KB | Missions 8 and 13: identical stills |
| `menu_runtime.h` | DP_MENU.BIN, 24 KB | the title, Mission Select, the Gallery and the pause menu's File: identical stills |
| `gallery_runtime.h` | DP_GALLERY.BIN, under 1 KB | the Gallery's list and a picture: identical stills |
| `file_runtime.h` | DP_FILE.BIN, 18 KB | the pause menu's File section and an entry's page: identical stills |
| `map_runtime.h` | DP_MAP.BIN, 13 KB | the menus and the pause menu: identical stills |
| `enemy_ai_runtime.h` | DP_ENEMY_AI.BIN, 35 KB | Missions 2 and 5: identical stills |
| `enemy_shadow_runtime.h` | DP_ENEMY_SHADOW.BIN, 60 KB | Missions 2 and 5: identical stills |
| `enemy_runtime.h` | DP_ENEMY.BIN, 3.0 MB | the street with every enemy kind spawned (lineup): identical stills; Mission 2 identical; Mission 5's start runs apart between builds (see above) |
| `gigapede_runtime.h` | DP_GIGAPEDE.BIN, 380 KB | the enemy lineup and Mission 2: identical stills; the boss's data byte-checked |
| `jester_props_runtime.h` | DP_JESTER_PROPS.BIN, 143 KB | the enemy lineup and Mission 2: identical stills |
| `lady_wire_runtime.h` | DP_LADY_WIRE.BIN, 45 KB | the enemy lineup and Mission 2: identical stills |
| `arachne_scripts.h` | DP_ARACHNE_SCRIPTS.BIN, 2 KB | the enemy lineup and Mission 2: identical stills |
| `soul_eater_scripts.h` | DP_SOUL_EATER_SCRIPTS.BIN, 1 KB | the enemy lineup and Mission 2: identical stills |
| `beowulf_scripts.h` | DP_BEOWULF_SCRIPTS.BIN, 3 KB | the enemy lineup and Mission 2: identical stills |
| `beowulf_groups.h` | DP_BEOWULF_GROUPS.BIN, 5 KB | the enemy lineup and Mission 2: identical stills |
| `devil_runtime.h` | DP_DEVIL.BIN, 568 KB | the enemy lineup and Mission 2: identical stills; the data byte-checked |
| `vanguard_ai.h` | DP_VANGUARD_AI.BIN, 2 KB | the enemy lineup and Mission 2: identical stills |
| `vanguard_runtime.h` | DP_VANGUARD.BIN, 378 KB | the enemy lineup and Mission 2: identical stills |
| `vanguard_motions.h` | DP_VANGUARD_MOTIONS.BIN, 1.1 MB | the enemy lineup and Mission 2: identical stills |
| `vanguard_fx_runtime.h` | DP_VANGUARD_FX.BIN, 80 KB | the enemy lineup and Mission 2: identical stills |
| `rooms_runtime.h` | DP_ROOMS.BIN, 350 KB | the street, Mission 13 and the chessboard: identical stills |
| `camera_runtime.h` | DP_CAMERA.BIN, 267 KB | the street, Mission 13 and the chessboard: identical stills |
| `room_fx_runtime.h` | DP_ROOM_FX.BIN, 1 KB | identical stills |
| `set_models_runtime.h` | DP_SET_MODELS.BIN, 705 KB | identical stills |
| `blocks_runtime.h` | DP_BLOCKS.BIN, 30 KB | identical stills; the data byte-checked |
| `hourglass_runtime.h` | DP_HOURGLASS.BIN, 30 KB | identical stills; the data byte-checked |
| `crystal_runtime.h` | DP_CRYSTAL.BIN, under 1 KB | identical stills (Mission 13); the data byte-checked |
| `secret_orbs_runtime.h` | DP_SECRET_ORBS.BIN, under 1 KB | identical stills; the data byte-checked |
| `chess_runtime.h` | DP_CHESS.BIN, 3 KB | the chessboard: identical stills |
| `seal_hand_runtime.h` | DP_SEAL_HAND.BIN, 34 KB | identical stills; the data byte-checked |
| `messages_runtime.h` | DP_MESSAGES.BIN, 60 KB | identical stills |
| `bloody_palace_runtime.h` | DP_BLOODY_PALACE.BIN, 25 KB | identical stills; the data byte-checked |
| `hud_runtime.h` | DP_HUD.BIN, 1.3 MB | the street, Dante's attacks and Mission 2: identical stills |
| `native_fx_runtime.h` | DP_NATIVE_FX.BIN, 4.4 MB | the street, Dante's attacks and Mission 2: identical stills |
| `fx_runtime.h` | DP_FX.BIN, 170 KB | the street, Dante's attacks and Mission 2: identical stills |
| `motion_runtime.h` | DP_MOTION.BIN, 9.0 MB | the street, Dante's attacks and Mission 2: identical stills |
| `combat_data.h` | DP_COMBAT_DATA.BIN, 79 KB | the street, Dante's attacks and the enemy lineup: identical stills; the data byte-checked; Mission 2's start runs apart between builds (see above) |
