# Game flow: menus, cutscenes and Missions 1 and 2

The port follows the scenes named in the executable's RTTI. Only Easy and Normal are offered for now.

| Scene | Real game | Port |
| --- | --- | --- |
| `CSceneBoot` | Saving-icon notice, needs OK, then Dolby.sfd | Dolby.sfd (`FUN_002317d0`), then the opening. The notice is left out by design: the port saves through the PSP's own save screens, which give their own notices |
| `CSceneOpening` | Warning, logos, opening movie, then the title. Left alone, the title goes back round after about 30 s | Opening movie, then the title |
| `CSceneStartMenu` | New Game, Load Game, Options | All three. New Game asks Yellow Orb or Gold Orb mode first (the game's two labels), then Mission Select; Load Game (the PSP's save dialog) goes to Mission Select; Options is the port's retail-style Options screen |
| `CSceneMisSelect` | A row per difficulty, Bloody Palace, Demo Digest, Total Ranking, Gallery, Save, Load | The six modes' rows (Easy, Normal, Hard, Very Hard, Dante Must Die, Heaven or Hell) as the game opens them, each mission 1-20 as it's unlocked by clearing the one before on that mode; Bloody Palace once opened; Total Ranking ("Total Ranking" below); Save and Load, in the game's row order. SQUARE toggles the Turbo tag; L1 / R1 choose the costume ("Costumes" below); SELECT is the port's Debug Room. Demo Digest and Gallery (below) are in ("Difficulties and unlocks" below) |
| `CSceneMisStart` | Banner, Mission Start, Customize | Banner, Mission Start, Customize (the Divinity Statue's screens, docs/SHOP.md) |
| `CSceneGameMain` | The mission | The mission, see below |
| `CSceneResult` | Mission Clear with ranks and results | The game's own results: the five rows graded, the Devil Hunter Rank, the bonuses, Save / Mission Select / Next ("Mission Clear" below) |

Things measured on the HD Collection that shaped this:

- Choosing Mission 1 plays the opening movie and the Mission 1 intro, 326 s in all, and they can't be skipped. Only then comes the briefing, with Customize highlighted. The port lets you skip.
- Mission 2 opens with about a minute of "you guys wrecked my shop", then Now Loading. No movie on the disc shows it, so it's taken to be a real-time scripted event (GDATA has 22 `EVT` entries, not read yet). The port has no intro for Mission 2 until those run.
- The pause menu is Status, Save Data, Quit the Mission, Restart the Mission, Options, Exit. Restart goes back to the briefing on the real game. In the port it restarts straight away, without the movie. Status opens the game's Status index (ITEM, EQUIP, MAP, FILE, EXIT; slot 2637). Item lists what's held on the item shop's screen and uses it as the game does (FUN_00427660 in SLUS_213.61): Vital Star S +3000 HP, Vital Star L all of it, Devil Star +10000 of Devil Trigger (all ten runes), Holy Water back to the game: 40 frames later (FUN_0021f080 / FUN_002e0930; the pause menu stays shut meanwhile, FUN_0023cdd0) every enemy takes Dante's attack record 0x5a6a70 for the difficulty (10000 on Easy and Normal) times its class's Holy Water column (Cerberus 25%, Vergil 20%, Lady 4%, a Pawn 7%, a Hell 25% ...: StandIns.md) and V0x36e plays on him. The Vital Stars wait on HP not being full and the Devil Star on the gauge (FUN_00427450: "You can't use this item now."). Equip shows the weapons and style (CUIDStatusWeapon); Map the mission's areas and the rooms visited, with the zoom and the doors' markers (CUIDStatusMap, MAP.BIN); File the item, enemy, devil arm, gun, style and library files unlocked so far (CUIDStatusFile / CUIDStatusFileSec, FILE.BIN), with an entry's own page on X: its picture or its film (StandIns.md). Save Data opens the save dialog mid-mission (orbs, items and arms held now; loading starts this mission from its beginning) and the pause menu stays up after it. The debug toggles live under Options.
- The debug menu (START and SELECT together, or Options > Debug; `main.c` draw_debug_menu) is the port's own: Game speed, Dummies, Dummy kind, Dummy action, Dummy anim, Red orbs, Quit to menu, Anim viewer, Cutscene Look, FPS Counter, Cheats, Resume. Its rows sit 24 lines higher than before so the help line clears the credit, which stays where it is. **Cutscene Look** (ON by default) is the cutscenes' ScrEfc focus blur and glow (`post_fx.c`), the same switch as the `nopost` test line (`demo_no_post`). The menu opens over a playing cutscene too (hold SELECT, press START; START alone still skips it, and START or O closes the menu), and the cutscene plays on, so the look can be flipped mid-scene on a PSP. **FPS Counter** (ON by default) shows or hides the top-right line, which now reads `CPU c GE g ms n FPS`: c is the frame's CPU time (its start to sceGuFinish: the update and the display list), g the GE's (from the finished list to sceGuSync returning), both averaged over the same half second as the FPS. It shows in cutscenes as well. In PPSSPP the GE figure is near 0, because the emulator doesn't time the GE.

## Difficulties and unlocks

Mission Select's update (`CUIDMisSelect`, vtable 0x611c10: `FUN_004a1090`) lays out rows from 0x5db2d0 ({mode, item}
pairs): rows 0-5 are the six modes, Easy, Normal, Hard, Very Hard, Dante Must Die and Heaven or Hell; rows 6-11 are
Bloody Palace, Demo Digest, Total Ranking, Gallery, Save and Load (row 12 a gap the cursor skips). A row is open when
its bit of the unlock set (0x1d0de20, 128 bits) is: Easy bit 0, Hard 1, Very Hard 2, Dante Must Die 3, Heaven or
Hell 4, Gallery 9, Bloody Palace 11; Normal, Demo Digest, Total Ranking, Save and Load always. Each mode keeps its
own best ranks (0x1d0d730 + 0x644 + mode x 21 + mission), and its missions are the ones up to the last cleared + 1.
Choosing a mode sets the difficulty byte 0x1d0d73c and the Heaven or Hell byte 0x1d0d73d (`FUN_002ae9e0` /
`FUN_002ae940`): the mode itself, but Heaven or Hell is Hard's 2 with the byte set. The port keeps the mode
(`unlocks.c`, `game_difficulty()` / `game_heaven_or_hell()`).

- **Unlocks** (`FUN_0051e770` / `FUN_0051ee20`, after a results screen): the conditions met go into 0x1d0de30 (each
  once): per mode 0-4 every mission cleared as Dante (bit 2k) or Vergil (2k + 1), every one at S or better (0x1000
  << (k - 1)), every one with every row S (0x10000 << (k - 1)); the Palace's level 9999 (0x400, 0x800). The table at
  0x5e1040 (`tools/gen_unlocks.py`) sets the unlock bits each new condition opens: a Normal clear opens Easy, Hard,
  Bloody Palace, Gallery, bit 12 [inferred: Vergil, which the title tests], Dante's costumes 1-2 and more; a Hard clear
  Very Hard, Dante Must Die and costumes 3 and 5; Very Hard costume 4; Dante Must Die Heaven or Hell and costume 6
  (Super Dante); Vergil's own the same way (bits 20-23). After the results each new one gets a notice (the port's
  line, `menu_notice` [stand-in: the game shows a picture per condition, files 3800-3831]).
- **Easy's offer** (`FUN_005140d0`): every Game Over counts (0x1d0de14, `FUN_0023bd80`); from the third, with Easy not
  open, the Game Over screen first says "Easy mode is now selectable." (message 12601) and, on X, opens it (condition
  0x100000).
- **The difficulty in play** (`FUN_002f17a0`, every blow): an enemy's on Dante x0.5 on Easy, x1.25 Hard, x2 Very Hard,
  x4 Dante Must Die; Dante's on an enemy x2, x0.9, x0.7, x0.5 (`unlocks.h` difficulty_taken / difficulty_blow). In
  Heaven or Hell any blow kills, his or theirs, unless its record says it can't (+0x30: then it leaves 1). Orbs:
  x0.5, 1, 1.2, 1.5, 2, and 0.1 in Heaven or Hell (`FUN_002578c0`). The rooms' encounters use the mode's EST column
  (Heaven or Hell: Hard's), the bosses and CDifficult (the AI value's start, cap and growth, 0x5999cc + mission x
  0x298 + difficulty x 0x84) their difficulty's, and the results grade on the difficulty's row of the table.
- **Dante Must Die's Devil Trigger** (`FUN_0032b9f0` / `FUN_0032bad0`: the enemy's +0x130 component): a gauge moving
  each frame by its class's rate for the difficulty (the AI table's +0x1c: the Pride's -0.167, -0.333, -0.4, -0.5 and
  +0.014 on DMD); each death adds the class's bonus to the others' (100 for a Pride, 130 a Gluttony, 150 a Sloth);
  past the threshold (200, 300, 300) on Dante Must Die it triggers: sound 0x5a (0x5c as it ends); the Envy keeps
  V0xdc on it in purple. The Palace triggers its own from level 9000 (classes under 0x17) [not ported: the Palace's
  floors run on CDifficult]. Triggered, the game's AI picks from the row past its rank (`FUN_0032b7b0`).
- Checked in PPSSPP (Mission 2, Dante standing, 1000 frames; the test lines `devilgauge`, `allcleared`): Easy took
  2800 HP in 8 blows, Normal 6300 in 9, Dante Must Die and Heaven or Hell emptied it; on Dante Must Die all five
  enemies triggered; every mission at S on Normal opened Easy, Hard, Gallery, Bloody Palace, bit 12, costumes 1 and 2
  (unlock 0x0300da03, conditions 0x1004); Mission Select shows the six rows.

## Costumes

Mission Select keeps a row of costumes (`FUN_004a1090` / `FUN_004a2800`): Dante's seven, Vergil's five, row 0 always
open and the others by unlock bits 14-19 (Dante's rows 1-6) and 20-23 (Vergil's rows 1-4), which the unlock table
sets after the clears (above). L1 / R1 step through the open ones; each row gives a costume (0x5db320: Dante's rows
0, 1, 3, 4, 6, 5, 7, Vergil's 0-4), kept in 0x1d0d7c6 and the save, and the screen shows the row's picture over the
background (`FUN_004a2ec0`, table 0x5db360: GDATA 3191, 3196, 3201, 3206, 3211, 3216, 3273; Vergil's 3221-3223, 3270,
3274), shown in the port once more than the first costume is open (with only the first, the background alone, as
asked before). The player's pack is by costume (`FUN_00203640` through `FUN_001af690`, table 0x58e510): Dante's
costume c is GDATA c for 0-5, 6 uses 2's and 7 uses 5's; Vergil's 8, 9 (costume 1) or 10 (3 and 4). Each pack has
pl000's layout (textures [0], body [1], the coat's MOD [12] on its own rig, its cloth [13]):
`tools/prepare_costumes.py` writes them as COSTUME_<pack>.BIN, which the port swaps in for Dante's body and coat
(`main.c` costume_use_pack, `coat.c` coat_use). The results' picture is by pack (`FUN_003620d0`: ids 0xf5, 0xf6,
0xf0, 0xf7, 0xf8, 0xf9 = GDATA 1683, 1684, 1682, 1685, 1686, 1687). The Super costumes' Devil Trigger doesn't run
down (`FUN_0021eae0`, by its caller's kind: 0 Devil Trigger, 2 Quicksilver and Doppelganger): Dante's costume 6 for
Devil Trigger, his 7 for both; Vergil's 2 for both, his 4 for all. Stills `analysis/testroom/cos_sheet.png`,
`cs_models.png`.

## Vergil mode

With Vergil open (unlock bit 12 [inferred]) New Game asks for the character after the orb mode (the title's chunk 15,
quads 3 Dante and 2 Vergil), kept as 0x1d0d741 = 3 and in the save. In his mode the game makes the player with
`FUN_00204210(3)` (`FUN_0023c2c0` / `00239b60`: `CPlNewVergil`, vtable 0x615e70), plays none of the story's scenes
(`FUN_0020be20`: an event's op 5 skipped for character 3) but 220 and 329 (`FUN_0020a210`), grades by his own table
(0x599730 + 0x3910, `FUN_003620d0` / `002311c0`) and shows his costumes (Mission Select's second row set,
"Costumes" above). The port: the player is CPlNewVergil (`new_vergil.c`, docs/VERGIL_MODE.md): his commands, his melee
handlers, Dark Slayer's tricks, the summoned swords, Yamato / Beowulf / Force Edge on L1, his costumes' packs; scenes
but 220 / 329 aren't queued; the results show his picture and grade by his table. Stills
`analysis/testroom/nv_sheet.png`, `nvw_sheet.png`, `vflow_sheet.png`.

## Demo Digest

Mission Select's row 7 opens `CUIDDemoDigest` (vtable 0x6164f0; made by `FUN_00540ea0`, its art id 0x139c: GDATA 3225 in
English, 3224 Japanese). `FUN_00541010` opens its 66 entries (0x5e5510: {the mission that opens it, its title's number})
against the furthest mission cleared on any mode: 0 always, n at n or further, 0x15 at 20, 0x16 with the extended ending
(0x1d0de20 bit 31, set by the credits fight's 100 kills, `FUN_0020be20`), 0x17 never; Vergil's game opens only entries
64 and 65. `FUN_00541500`: up / down picks the mode, all of them in order (0) or one (1); left / right moves to the next
open entry, its arrow lit for 8 frames (`FUN_00541ae0`, the arrows hidden with nothing that way); X plays, O / triangle
leaves. The title is message 20000 + entry from chunk 12 ("Prologue -Dante-" .. "Welcome Chaos"). What an entry plays
is 0x5e5400's id (`FUN_00540e60`): a real-time cutscene, or from 318 a movie (its record 0xffff: MDATA2.AFS entry id -
318). The port: `menu.c` digest_run (GROUP_DIGEST_0..5), main.c `digest_next` through the demo queue (movies played as
they come), then Mission Select; demo 220 and movie 329 are now built. Stills `analysis/testroom/dd_sheet.png`,
`dd2_sheet.png` (demo 2 playing from its entry).

## Gallery

Mission Select's row 9 (open with unlock bit 9: an Easy or Normal clear, or the Palace's 9999) opens `CUIDGallery`
(vtable 0x615b60; `FUN_005201e0`, art id 0x33f: GDATA 2681 in English). Ten categories (0x5e14b0): four picture sets
(0x5e1560 + set x 0x168, their counts 0x5e1550: concept art 30, Kaneko's illustrations 16, the clear bonus art 15,
hi-res CG 10; each picture's own unlock bit, 32-105, set by the unlock table) and six videos (their own bits 24-29;
the movie table's Omake0-3, dmc3_jump and LoopDemo, MDATA1 entries 13-17 and 11). A set opens once any of its pictures
has (`FUN_00522030`). The list (`FUN_00520bd0` / `FUN_00521780`): five rows 25 units apart, each a name off the
list's lettering by its row byte or the locked row, the cursor's bright; the description (message 20100 + category,
20001 while locked) under them; X opens a set, plays a video, or buzzes on a locked one; O / triangle leaves. The
viewer (`FUN_00520e40` / `FUN_00522380`): L / R through the set, "No. n/count" (message 20000) and the hints. The
pictures (GDATA 3805-3860, the notice pictures 3034-3131; a MOD and a 512 x 512 texture each) are
`tools/prepare_gallery.py`'s GALLERY.BIN, read one at a time. Stills `analysis/testroom/gal_sheet.png`.

## Total Ranking

Mission Select's row 8 opens `CUIDTotalRanking` (vtable 0x6138a0; made by `FUN_004e8530`, its art id 4000: GDATA 3132
in English, `FUN_004392b0`'s 0x5c8a30). Its update (`FUN_004e8650`) reads each mode's best rank per mission (the
session's for the mode being played, else 0x1d0d730 + 0x644 + mode x 21), the furthest mission with one per mode, the
twelve Secret Missions' flags (0x1d0d828) and the unlock bits 0-3. `FUN_004e9220` then sets its 15 models: model 0 the
background (1 for Vergil), 3 / 4 the two blocks' lines (4 only once Easy, Normal, Hard or Dante Must Die has passed
Mission 10; the Hard, Very Hard and Dante Must Die columns' lines with those modes), 6 the missions' numbers up to the
furthest (of Easy, Normal, Hard, Dante Must Die), 8 the columns' heads (E N H V D, each with its mode), 9-12 and 14 the
Easy, Normal, Hard, Very Hard and Dante Must Die letters (a mission's letter the S cell moved by 0x5dfb00's pixels by
rank: D (0, 96), C (48, 48), B (0, 48), A (48, 0), S (0, 0), every row S (48, 96)), 5 / 7 / 13 the Secret Missions'
panel, names and marks once one is cleared (`FUN_004e8a20` draws only those wanted). Heaven or Hell has no column.
X or triangle leaves (0x50). The port: `menu.c` draw_ranking (GROUP_RANK_0..14), its data from the save (main.c
`menu_set_ranking`; the Secret Missions now kept in it); test lines `allcleared R` with `--menu`:
`analysis/testroom/rank_sheet.png`.

## Mission Clear

`CSceneResult` (vtable `0x605e00`; its update `FUN_00307800`: `FUN_00307f80` a mission's, `FUN_00307850` the
Palace's) loads the result screen, `CUIDResult` (vtable `0x607988`, made by `FUN_003618a0`), and its sound bank, GDATA
219, as type 7. The port: `result.c` (the counters and the grading) and `menu.c` `menu_result` (the screen).

**What the game counts**, in the session (`*0x1d0d710`, zeroed for a mission), measured on the PS2 (PCSX2 from the
100% save, PINE reads on the hidden desktop) and found in the code:

| Row | Session | Counted |
| --- | --- | --- |
| Time | +0x8c | play frames at 60 a second: still through the opening cutscene (0 until Dante is on the street) and while paused |
| Red Orbs | +0x94 | each Red Orb taken (`FUN_002f3750`, `FUN_0020be20`: +0x1c held and +0x94), and the bonus after the screen |
| Stylish PTS. | +0x14c / +0x150 | the style meter's `+0x100 / +0x104` (Dante +0x3d90, `FUN_00340fd0`): every blow adds its attack record's damage to +0x104, a scored one (not a repeat inside its window) damage x (10 + 10 x the rank it leaves) to +0x100 (PS2: Rebellion's 100 / 80 / 130 added that weight, a repeat 0 to the sum). Copied to the session at a room's exit (`FUN_0025b740`) and back on the next (`FUN_0025b420`), so a Continue starts from the room's entry; the row is sum / weight x 100 |
| Damage | +0x90 | HP lost, each hit's before less after (`FUN_002e7f10`) |
| Item Used | +0x98 | Vital Star S 200, Vital Star L 400, Devil Star 200, Holy Water 400 (`FUN_00427660`), a Gold or Yellow Orb's rebirth 500 (`FUN_00513c10`) |

**The grading** (`FUN_003620d0`), from one table at `0x599730`: mission x 0x298 + difficulty x 0x84 (+0x3910 for
Vergil). Each row has four thresholds S, A, B, C (`FUN_00366030`): time (as h x 10000 + m x 100 + s, `FUN_003656d0`),
damage and items must be under them, orbs and style over (Mission 20's orb thresholds are negative: always S). The
overall rank (`FUN_00365340`) is the rows' (rank + 1) averaged against four floats (4.5, 3.5, 2.5, 1.5 everywhere); the
rank kept is 5 when that and every row are S (`FUN_003654f0`), stored in the session's +0x75 + mission only if higher.
The bonus by the overall rank (`FUN_003655a0`: 5000 / 3000 / 2000 / 1000 / 500) and, where the mission's first byte is
set, the boss bonus (`FUN_00365670`); both go onto the Red Orbs held and the mission's count before the choices.
`tools/prepare_menu.py` writes the table into `menu_runtime.h` (`result_grades`, `result_boss_flag`).

**The screen**: id 0xdd is GDATA 1665 in English (`FUN_004392b0`), a PAC of 14 flat MODs, `CUIDResult`'s models: 0 the
heading and the rows' names, 1 the time's digits, 2-5 the other rows', 6 each row's rank letter, 7 Devil Hunter Rank /
Rank Bonus / Boss Bonus, 8 and 9 the bonuses, 10 and 13 the overall letter (settled and landing), 11 the band, 12 Save /
Mission Select / Next; behind them Dante's picture, id 0xf5 (GDATA 1683, his first costume; 1682-1687 by costume). A
digit or a letter is the quad's texture moved (`FUN_001a3c60`) by the tables at `0x5f7d90` / `0x5f7de0`. The phases
(`FUN_00361fd0`): 60 frames, then each row counts up digit by digit from the units (`FUN_003657e0`: each place spins
0-9 and back, then counts to its digit; tick 0x1f every other frame), 30 frames, its letter lands bright (0x20) and
dims to normal in steps of 8 after 20; then Devil Hunter Rank (0x21), 60 frames, the letter falls in from 10 times its
size, fading up (the settled one with 0x24, a 10-frame shake); the bonuses count up (0x21 for each label); the band
fades up and the choices come, Next first, the chosen one pulsing (`FUN_003649e0`). Cross skips a phase to its end.
Save opens the save dialog and comes back to the choices (`FUN_003087a0`); Next goes to the next mission's briefing;
Mission 20's first clear offers Next alone.

## Purpose-built for 16:9

The originals are 4:3. `tools/prepare_menu.py` recomposes each screen from its layers instead of stretching:

- **Title:** Vergil anchors left, Dante right, the logo stays centred, and the white and the band span the screen.
- **Mission Select:** the list stays at the left, and the background's lettering keeps its proportions while its plain part extends. The costume portrait is left out on request.
- **Options:** Dante's disc backdrop anchors to the right while the left side extends to fill 480×272. Options fits the PSP settings into the first eight row positions from the disc's MOD. Game Options uses its own MOD, and Control uses the disc's two-column layout for PSP bindings. The labels and values use the title menu's Cormorant Garamond, the selected row uses Status's red brush strip, and Volume uses the disc's eight segments. The artwork is shaded behind the text and the owner's credit.
- **Banners:** zoomed to fill the width, losing some of the top and bottom.
- **Text:** an item's centre spreads out with the screen, but the item keeps its true shape.
- **Movies:** filled to the width and cropped top and bottom, as the HD Collection does.

The HUD (`psp/testroom/hud.c`) isn't the PS2 cockpit. It's a slim health bar and Devil Trigger segments in the corner, after Monster Hunter's. Weapon icons show for 2 s when switched, then fade. The style emblem still comes from the game's art.

## Assets

Everything comes off the player's disc when building:

| What | Where |
| --- | --- |
| Menu art and layout | GDATA slots, flat MODs with TIM2 sets. Some pair a MOD with the set before it, others after: title 2820, Mission Select 3183, banners 1506 (M1) and 1514 (M2) in English, strip 1673, Now Loading 2831, pause 2075, Mission Clear 1665, Options 2084, Game Options 2091, Control layout 2093 |
| Other menus, not used yet | Language 2116, load/save 3528, costumes 3191-3223, styles from 1723 |
| Mission 1's stage | `st000`, slot 272, with its data in 273 |
| Mission 2's stage | `st001`, slot 276, with its data in 277 |
| Movies | MDATA1.AFS and MDATA2.AFS: MPEG-2 at 512x320, ADX sound, about 45 minutes and 2.2 GB |

Which movie is which, so far: MDATA2 0 the opening, 1 the Mission 1 intro, 2 Temen-ni-gru rising, 3 Lady. Later story scenes are the rest of MDATA2. MDATA1 11 to 17 include trailers and making-of footage.

Movies are converted for the PSP's hardware JPEG decoder (`tools/prepare_movies.py`, `psp/testroom/movie.c`): 480x272 JPEG frames at 30 FPS with IMA ADPCM sound, about 200 to 300 KB/s, playing at a true 30 FPS on the PSP. The two in use come to 88 MB. Conversion runs at install time, so it needs ffmpeg on the player's PC.

## Enemies in each mission

Measured on the HD Collection with Dante's health held up. Classes come from the executable's RTTI.

| Class | What it is |
| --- | --- |
| `CEm000` | Hell Pride. Earlier notes called it the Sloth, which was wrong: Sloths come about midway through the game |
| `CEm002` | Seen in Missions 1 and 2. Not identified by name yet |
| `CEm004` | Seen in Mission 2. Not identified by name yet |
| `CEm008` | Hell Vanguard, Mission 2's boss, with a boss health bar |

- **Mission 1, Easy:** 3 Prides at the start. Later waves weren't measured, because Dante stood still.
- **Mission 1, Normal:** Prides, with `CEm002` from about 49 s.
- **Mission 2, Normal:** Prides and `CEm002`, `CEm004` from about 74 s, then with the street clear, the Hell Vanguard at about 138 s.
- **Mission 2, Easy:** 4 Prides were seen at the start in an earlier run. No census with fighting yet.

## Rooms and doors

Each stage's data slot has its doors as text (box, next room, which player start, press or walk through, and
mission conditions), `POS` for the player starts, and `EST`, the encounter scripts. `tools/gen_rooms.py` reads them.

`EST` ends in a table of n groups x 5 difficulties (Easy, Normal, Hard, Very Hard, DMD), each an offset into the
ops: `2[class, ?]` then `3[x, y, z]` spawns, `9[1, n]` waits n frames, `9[0, n, f]` waits until n or fewer are
alive. Easy and Normal each get their own column. Which groups a room runs in a mission comes from that
mission's event script (`EventTbl0N.bin`, GDATA 238 + N), decoded in `docs/EVENT_SCRIPTS.md`: op `3e g` starts
group g. Spawn classes are decoded from the game's factory table (`docs/ENEMY_SPECS.md`): 0-3 Pride, 4-7
Gluttony, 8-11 Lust, 12-15 Sloth, 16-19 Wrath, 20-23 Greed, 26 Hell Vanguard, 31 Enigma, 41 Gigapede, 43 Cerberus.

A stage's `# GAME` text holds its gimmicks (`SET n LIFT`, `SWITCH`, `SEAL`, `COLLISION`, `STAY` models).
`gen_rooms.py` reads the LIFT and SWITCH of room 103.

The areas' names and what happens in them are from a walkthrough (`MISSIONwalkthrough.md` in the repo's root);
the room numbers are matched to them through the event scripts.

### Mission 3: "The Devils' tower"

| Room | Area (event script and walkthrough) | What runs |
| --- | --- | --- |
| 002 | 66 Slum Avenue | Groups 2 (2 Enigmas on the ledges), 1, 0, then 3 (Prides, a Lust and a Wrath) |
| 009 | (off the street) | Group 2 |
| 003 | Bullseye | No fight. Sword hits charge the crest switch behind the dart machines and open the blue seal to Love Planet. The Shotgun (item 29, blocks 4 and 5: give_item 29, gimmick 300 off) lies as a glow at STAY 300's place (2168, 183, 1624), by the seal; O takes it, its name shows and it's in the gun ring from then on |
| 004 | Love Planet | Doors sealed; groups 1 then 0: Hell Sloths and Prides |
| 005 | 13th Avenue | No fight |
| 006 | Ice Guardian's Chamber | Cerberus (EST 43, class 25 = `CEm025`, `psp/testroom/cerberus_boss.c`, `docs/CERBERUS_SPEC.md`), with a boss bar. His death opens the door to 100, which ends the mission |

The Enigmas' spawn points and timing match the HD Collection's census of 002 (2150, 2330 and 2750, 2200,
2.5 s apart). Love Planet couldn't be checked there: the teleporting route can't pass Bullseye's blue seal.

### Mission 4: "Find the key to the stars"

From its event script: 100 Chamber of Echoes -> 101 Entranceway -> 102 Living Statue Room -> 103 Silence
Statuary -> (its lift) -> 110 Incandescent Space -> 100 2nd floor -> 112 Endless Infernum, falling into
104 Chamber of Sins -> back to 112 -> 111 Giantwalker Chamber (Gigapede) -> 110, where the Astronomical Board
(item 36, at the spot in 110's `ITM` chunk) ends it.

| Room | What runs |
| --- | --- |
| 101 | Group 0 (6 Prides). The script has no section for 101, so this group is a guess |
| 102 | Group 1: 6 Enigmas, and Prides (Easy) or Lusts (Normal) |
| 103 | The lift. Strike its switch (or press O by it), then stand on it: it carries Dante up to the door into 110 |
| 110 | Group 0: 6 Gluttonies, 2 Sloths. After the Gigapede, the Astronomical Board: O by it ends the mission |
| 104 | Group 0: Sloths, Lusts and Wraths. The walkthrough says Gluttony; the decoded classes say otherwise |
| 111 | The Gigapede: its routes, attacks, shells and shake-off (`docs/ENEMY_SPECS.md` section C), with a boss bar. Its death opens the door back to 110 |

Doors held shut as the script's flags do (`GATES` in `gen_rooms.py`): 100's way to 112 opens after 110, 112's
to 111 after 104, 110's to 111 never (it's entered from 112), and 112's to 113 isn't in this mission.

The lift and its switch are the room's own models (`tools/gimmicks.py` bakes a lift room's LIFT and SWITCH
sets into its stage; the lift's batches are tagged 254 and drawn raised to its height). The
Astronomical Board lies as the game's own glint: key items (`CItemKey`, vtable `0x60d820`) are an effect, V160 from
static_effect.pac (FUN_00428600: `FUN_00208580(3, 0xa0)`, looping; a 4-frame white flash and a flat streak growing
over 30 frames), with a pick-up range of 200 cm (FUN_004289d0), not a model. Lift speed is an estimate. Where a start point has no floor under it (a gimmick that isn't
in the stage collision), the room gets a pad at that height. Where 103's and 113's lifts arrive (110 start 2, 120
start 1) the floor is a ridden platform, STAY set 100 (`hit_ride on`): it lifts Dante out of the shaft by its own
motion (110's top -14 to 286 in 180 frames, 120's -140 to 145 in 120, eased) and is part of the floor from then on;
on any other arrival it's already up (`shafts` in `main.c`). 112's stairs don't collapse: the pit is open,
and falling in is what takes Dante to 104.

Stage geometry: some stages' scene nodes are relative to their root, others (002, 009, 011) absolute, with the root
elsewhere. `choose_scm` in `prepare_stage.py` picks by comparing with the collision. Scenery far outside the
collision's bounds (backdrops tens of km across, as in 110) is cut into pieces as long as 0.3 of its distance from
the play area instead of 500 cm, and stays out of the floor grid. That took room 110 from 29 MB to 3.9 MB, and
it holds 30 FPS on the PSP with its fight on (it was 20).

Cameras are the port's follow camera, not the game's. Its `CAM` zones aren't read. In tight rooms it can start
inside scenery, as at Mission 3's start, where the first view is poor.

### Mission 5: "Of devils and swords"

From its event script (EventTbl05, GDATA 243; `build/hdref/evt_m5.txt` locally). It starts in 111 at start 2.

| Room | What runs |
| --- | --- |
| 111 | 7 Blood-goyles (group 1, EST 32 = CEm014, `docs/ENEMY_SPECS.md` D). The door to 422 opens when they're gone |
| 422 | The Jester (EST 62 = class 44, `CEm044`, SE only), on his own model (em037, GDATA 140) with a simplified fight (`docs/ENEMY_SPECS.md` E). Arena st422, GDATA 824 |
| 100 | Chamber of Echoes. At the top, O at the tablet (EVE area 3) sets the Astronomical Board; the Vajura then shows on its ledge above the door to 101 (100's ITM record) |
| 102 | O at the stand (EVE area 0) with the Vajura opens the cage round the Soul of Steel. Taking it starts group 3: Enigmas and Gluttonies |
| 113 | Surge of Fortunas: strike the switch (or O by it) and ride the lift. Each of groups 0-3 (Prides, set at 2000-5000 high) drops onto it as it comes within 1200 of their height, and it slows while they're aboard; any that fall 1500 below it are gone. It climbs as CStageSetLift type 4 does (FUN_003e4e40): 2.5 cm a frame with nobody on it, slowing to 1.0 with five aboard, stopped by six, and back down 8 cm a frame if Dante falls off, to the door to 120 |
| 120 | Azure Garden. The Divinity Statue (in its stage): O by it opens the shop. Its place is the room's EVE area of type 5, which opens the shop on examine (FUN_00209c00) |
| 121 | Agni & Rudra (EST 45, class 27), on their own model (em026, GDATA 131) with a simplified fight (`docs/ENEMY_SPECS.md` F). Both down clears the mission |

Load, against what's been measured on the PSP: 111's seven Blood-goyles skin about 3,900 vertices (Mission 2's
street, at 30 FPS on hardware, skins about 7,700 for its six Prides); Agni & Rudra are 2 x 1,142 vertices, the
Jester 1,387, and the Gigapede about 2,100 rigid triangles (parts in the walls skipped). None of Mission 5 has
been run on hardware yet: PPSSPP only.

Gates: 111's doors to 112 and 110 wait for 422. 112's door to 113 waits for the Soul of Steel, set at 112's EVE area 1
(by the pit), which also raises a bridge over the pit (from its floor at 3000 to the one at 3500). The bridge is
drawn as 20 plain stone steps (the game's platform gimmick, sets 105-107, isn't converted).

Key items (gen_rooms.py KEY_ITEMS, ITEM_USES, ITEM_HOLDS, ITEM_GATES, ITEM_OPENS): the mission starts with the
Astronomical Board (36, from Mission 4). Each lies as a glow at its ITM record and is taken with O within 200; each
is used with O inside the EVE area the script checks. Approximations: the script's reveals (100's wall 201 and the
Vajura's stand 400, 102's cage 100-104) aren't animated. The cage is hidden once the Vajura's set, and the Vajura's
model stays after it's taken. There are no messages or event cameras.

### Missions 6 to 9: what their event scripts run

Decoded from EventTbl06-09 (GDATA 244-247) the way Mission 3-5's were. The decoded listings and a group census
are kept locally (`orchestration/evt/evt_m6..m9.txt`, `groups_m6_m9.txt`), not in the repo. Stage slots: room
1xx is GDATA 324 + 4 x (n - 100), 2xx is 512 + 4 x (n - 200), 3xx is 680 + 4 x (n - 300); each room's data is
the next slot. Enemies are EST spawn ids, then the class from the table at `0x599690`. Classes named from
the walkthrough where it names a new enemy in that room: 5 Greed, 7 Envy, 10 Arachne, 17 Damned Pawn (EST
35-38 and 56 all share its pack, so the chessmen), 31 Nevan, 40 Vergil. Room names are matched by door links
and the walkthrough's order. Easy and Normal are listed; where they're the same, once.

### Mission 6: "Family ties"

After demo 321 and the start screen, it starts in 122 at start 0. Only 122, 124, 125, 126 and 127 have script
sections; 120, 121 and 123 run nothing.

| Room | Area | What runs |
| --- | --- | --- |
| 122 | Mute Goddess' Chamber | The statue (gimmick 300) takes the three Essences (items 40-42) by O in area 0, one at a time, counter 5 counting them. The second blasts the rubble off the front door (gimmick 200, effects 436-438) and closes area 1; the third reveals Artemis (item 30, given if Dante hasn't got it). No fight |
| 123 | Chamber of 3 Trials | No section: the pedestals' messages and the Divinity Statue only |
| 126 | Trial of Wisdom | Counter 0 steps 0 -> 1 -> 2 -> 3 only through the right doorway in turn: door 3, then 1, then 2 (the walkthrough's 4, 2, 3 lights: right, left, centre); a wrong one sets 4, locks all four doors and starts group 0 until it's cleared. At 3 the doors retarget to 123 start 3 and the Essence of Intelligence (item 42) is open. Group 0: Easy 5 Prides + 2 Blood-goyles, Normal 3 Prides, 2 Lusts, 2 Blood-goyles |
| 125 | Trial of Skill | Area 0 starts the spikes (gimmick 100); area 1 stops them. The Essence of Technique is item 41. Once it's taken, group 0 on the way back: 4 Gluttonies, 2 Blood-goyles |
| 124 | Trial of the Warrior | Area 0 starts it: group 0 (5 Prides, 3 Gluttonies, 2 Lusts, 2 Sloths, 1 Wrath) under a barrier (enemy_mgr_19 1). Crest switches 100 and 101 (flags 32, 33) both lit drop the barrier; they run down after 2400 frames (Easy, Normal), 1800 (Hard), 1200 (Very Hard, DMD), and the barrier comes back. All dead: the Essence of Fighting (item 40). Group 1 is the cutscene-skip copy of group 0 |
| 127 | The Dark Corridor | Area 0 plays demo 15, which clears the mission |

In the port (`psp/testroom/mission6.c`, hooked from `main.c`; room 127 is GDATA 432): the whole route plays
from 122's start to Mission Clear in PPSSPP. 126's doorway order, its lock and fight, and the retargeted
doors are the script's. 124's switches work as Mission 3's (damage charges them), and stay lit for the
script's time. The barrier is drawn as a purple mist and makes the enemies take no damage while it's up, and
a wall shuts the corridor during the fight. 122's rubble (STAY 100) and its walls go when the second Essence
is placed (`STORY_WALLS` in `gen_rooms.py`). Stand-ins and estimates:

- **125's spike trap** (`CStageSetNeedle`, vtable 0x60b420, update FUN_003df400) runs as the game's code does
  (`psp/testroom/needles.c`, shared with Mission 17's 131 and Secret Mission 11): rows of three spiked panels (the
  set's own model) thrust from the ceiling, the floor or a wall (type 0 one row of a random kind; types 1 and 2 a
  ceiling-or-floor row with a wall row), each panel drawing back, thrusting (sound 0xf), holding and pulling in, then
  the row steps 600 cm down the corridor; a row starts every 70-150 frames by the level. Its hit is a box on each
  panel, live while it thrusts and holds (attack 0 of 0x5bbb80, 1000). The level is taken from the difficulty
  [inferred]: the game picks it by a value it reads through game +4 that isn't decoded.
- **The barrier's effect** (each enemy's vfunc +0x114, through a sub-object) isn't decoded: "no damage" is the walkthrough's
  reading. Where 124's switches and corridor wall stand depends on the pillars' joint 1, which isn't read.
  The pillars don't rise.
- **Essences** are glows, picked up with O (as Mission 4's board), with their name shown. **Artemis** (item 30)
  shows as a glow on the statue's stand (STAY 200, "the laser and its stand", at the middle of its area 0) once the
  third Essence is set; O takes it and it's a working gun from then on (see "What Dante owns"). Messages, cameras
  and demos 15/321 aren't in.

### Mission 7: "A chance meeting"

Starts in 127 at start 2 after demo 16. 127 -> 114 Heavenrise Chamber -> 115 Divine Library (group 1: 6
Damned Pawns; the Orihalcon Fragment, item 43) -> 114 -> 134 Pitch-Black Void -> 135 Skull Spire (group 0: Easy
6, Normal 8 Pawns) -> 136 Tranquil Souls Room (groups 0, 1: Easy 3, Normal 4 Greeds; group 2: 2 Greeds and a
Hell Vanguard; item 45, Siren's Shriek) -> 137 Lift Room (item 43 restores the lift) -> 100 -> 101 Entranceway
(group 1: Gluttony and 3 Lusts; group 2: 4 Lusts, a Wrath) -> 105 Cursed Skull Chamber (groups 0, 2: Easy 3,
Normal 4 Lusts and 3 Greeds) -> back up -> 138 Moonlight Mile -> 142 (demo 17) -> 144 Peak of Darkness: Vergil
(group 0, EST 58, class 40). Demo 322 after him clears the mission. Its script also carries Mission 6's rooms
(122-126) and 111-113 for backtracking; 111's group 4 is 2 Enigmas and 5 Blood-goyles.

**In the port** (`tools/gen_rooms.py` Mission 7, `psp/testroom/mission7.c`): the route above, start to Mission Clear.
- Fights: 115 (6 Damned Pawns), 135 (Pawns), 136 (Greeds), 101 (groups 1 and 2), 105 (once the Crystal Skull's taken),
  144 (Vergil, `docs/VERGIL_SPEC.md`); 136's return ambush (group 2) runs when Dante comes back with the Skull.
- Items: the Orihalcon Fragment (43) in 115 opens 137's lift; the Siren's Shriek (44) in 136 opens 100's doors to
  101; the Crystal Skull (45) in 105 opens 135's door to 138. (Item ids by the event script: 44 is used in 100, 45
  taken in 105.)
- 114's six super jump pads (CATAPULT) throw Dante to the next pad, the last to the top door [approximation: the arc].
  137's and 100's lifts run as one elevator, both ways, and take their door at the end of the run.
- 105: the crest switch brings the ball down (CStageSetHang, HANG 200: 20 cm a frame to 1200 below its root, then
  1320 frames before it rises at 10 a frame and the switch must be struck again); its shell takes 1200 of damage in
  five stages and breaks below 0, and the Skull shows. Stand-ins: the ball's EFM model drawn as blocks, its swing a
  plain pendulum, a blow's own damage (`psp/testroom/mission7.c`).
- 142's area 0 (demo 17) leads to 144. 144's rain is its STE record (its data's STE chunk: type 2, id 0x71, at
  (3555, 4300, 3545)): G113 of the room's own effect pack (GDATA 502, native bank 28) with its particles P201 / P202.
  Other rooms' STE effects aren't read.
- Approximation: 127's door into 114 lands on the ground floor (start 0), not the 9000 balcony Dante drops from.
- Damned Pawns (`pawn.inc`): their hops and strike as decoded; turns now use the shared chess master (`chess.c`, docs/CHESS.md), at the port's fixed rank0.
  Hell Greeds (`greed.inc`): coffins follow the decoded flight phases with their V0x1b7, and summon on the floor
  trigger within the room's EST population limit, then fly on 60 frames fading out (no burst; a hit doesn't break
  one in the game either). The launch point and summon placement are approximated.

### Mission 8: "Leviathan"

Starts in 300 (Leviathan's Stomach, the eyeballs and tusks) after demo 323. Hell Envies (EST 25, class 7) in
302 (Easy 4, Normal 6), 304 (8), 305 (10), 308 (10) and 312 (10), each group 0. The Heart of Leviathan in 302
isn't an EST enemy: it's gimmicks 1000-1002 (flag 32), woken by using the Ignis Fatuus (item 46) at area 0. Its fall plays demo 20, which clears the mission.

The port now registers M8 and all st300-st313 assets. Main route: 300 -> 301 -> 302 -> 303 -> 304 -> 305,
then 306 -> 307 -> 308 -> 309 -> 302. Room 305 gives Ignis Fatuus at its native ITM position after its
Envy wave; O in 302's native EVE area 0 uses it and wakes the Heart/lungs plus the native Envy group.
The three organs use their native models and skeletal motions (`LEVIATHAN_SPEC.md`). The protected core,
side-organ collapse/recovery, charged laser/projectiles, and orb absorption are implemented.

Five native eye meshes at 300's BREAK sets 120/130/140/150/160 gate its exit. They currently take three
light hits, persist through room visits, and remove the complete fang mesh once all five are broken;
the original's progressive fang poses and blinking are not reproduced yet. Goo doors use the room's
BREAK meshes and must be struck before their nearby exit works. Their default durability is approximate.

Acid uses the authored HITS triangles whose material byte is 13. PCSX2 Normal observation at
(469,-131,3061) confirmed 25 HP losses about every seven frames, while the flesh sample caused none.
The port applies that amount while grounded on those triangles. Rooms 303/307 now have the native
Nausika model/motions following its authored chase path, bite attacks, and melee damage/stagger.
Path steering and attack attachment interpolation remain approximate; liquid UV animation and
real-time story cameras are not implemented. PPSSPP checks cover the full Ignis route and a
full-health Heart defeat through normal shotgun damage, reaching Mission Clear.


### Mission 9: "Faded memories"

Starts in 201 (The Rotating Bridge) after demo 324. 202 Provisions Storeroom: group 0, 4 Arachnes (EST 28,
class 10; group 4 the skip copy). 206 Subterranean Lake gives item 31. 208: groups 0, 1, 5 Arachnes each
(item 47). 209 Limestone Cavern: 6 Prides and 5 Gluttonies. 210 Sunken Opera House: Nevan (group 0, EST 49,
class 31), with demos 22 and 23 around the fight; the script's AFTER_DEMO 24 clears the mission. 210 also gives item 26.

In the port (rooms 201-210 are GDATA 516-552): the route plays from 201 to Mission Clear in PPSSPP. 202's ambush,
208's fight as the Ambrosia (47) is taken, 209's relief taking it to open door 1, and Nevan in 210 come from the
script and the generic key-item tables in `gen_rooms.py`. 204, 205 and 207 run their group 0, a guess from the walkthrough
(the script has no section for them). Stand-ins and estimates:

- **203's light beam** (CRYSTAL 102, "no 0") runs Secret Mission 10's CStageSetCrystal code with layout 0 laid out
  from the set's place (2050, 375, 5677): smash relays (two: those at (2850, 6477) and (2450, 6077)) until the beam
  reaches the end crystal, which takes down seal 101 on the door to 204 (flag 34); a hit on crest switch 100 puts the
  crystals back (all but a cover). The crystals are the room's own models (set_models.c) and the beam the game's own effects (secret_missions.c crystal_beam_fx).
- **205's and 207's bladed pillars** hurt on touch from their COLLISION cylinders (`atk`, `platk`; `parse_hazards`),
  once a second; the 700 damage is an estimate. Their blades turn as the pillar model's own looping motion has them
  (four rings, two and four turns either way every 240 frames; `gimmicks.spin_parts`, `gimmick_models.c`).
- With Nevan beaten, Mission Clear (and demo 24) comes at 210's door 1 (`boss_exit_reached` in main.c). 206's item 31 isn't in.
- **Arachnes** (em010, GDATA 121, pack 5 in the table at 0x58e740) have their own model, motions and class (`enemy.c` The Arachne, ENEMY_SPECS H):
  they run at Dante, lunge and leap. Which motion is which is read from their root paths; their class's decision
  tables, the web shot and the spiderlings aren't in. Health is an estimate.
- **Nevan** (em028, GDATA 133, pack 19) runs her class's code (`nevan_boss.c`, `docs/ENEMY_SPECS.md` G): her patterns,
  movement, teleports, bats, lightning attacks, hair and dress; what's left is in `StandIns.md`.
- 210's STAY 150 (a white sheet over the stage) is hidden in Mission 9 on, as the script's gimmick_cmd10 [150, 0] does.

### Mission 10: "The job"

Decoded from EventTbl10 (GDATA 248, PS2 SE); local listings and the stage/EST census are in
`build/mission10_re/evt_m10.txt`, `evt_m10.json`, and `rooms.json`. Demo 25 leads to room 209,
start position 2. Entering area 0 of room 211 plays demo 26, whose AFTER_DEMO section clears the mission.
There is no boss encounter in this script.

Main route: 209 Limestone Cavern → 206 Subterranean Lake → 205 Rounded Pathway → 204 Subground Water Vein
→ 203 Forbidden Land: Front → 202 Provisions Storeroom → 201 The Rotating Bridge → 211 Marble Throughway.
Item 48 (Stone Mask) lies at 209's ITM position (3574.4,2109,826.6). Examine 206 area 0 to use it;
the bridge gimmick 100 moves and barrier 101 disappears. Item 49 (Neo-Generator) is at the lake's ITM
position (10790,3140.5,7390.5). In 201, entering area 1 while carrying it consumes it and enables
bridge pieces 1/2/3 and control area 0. Subsequent examinations of area 0 toggle the bridge's direction.
Room 206 also permits an optional item-31 pickup in area 1 if it was not obtained in M9.

Encounters (Easy and Normal lists are identical unless noted):

| Room | Event group | Enemies / trigger |
|---|---|---|
| 209 | 2 | 6 Hell Prides + 5 Hell Gluttonies on returning from 206. |
| 209 | 1 | 5 Prides + 2 Gluttonies + 2 Sloths, conditional return from 210; no initial spawn from start 2. |
| 207 | 1 | 1 Gluttony + 4 Greeds after entering area 0; optional side trip. |
| 205 | 0 | 3 Dullahans (EST id 30, runtime class 12); group 2 is the cutscene-skip copy. |
| 202 | 1 | 5 Arachnes (EST id 28, runtime class 10) after entering area 0. |

Room-local seal flags 0/1/2 suppress repeated fights in 207/205/202 once cleared during this mission.
The rooms 201/203/204/206/211 have no event-script enemy spawn. Room 211's EST group 0 belongs to
other missions and must not run for M10. The bridge and lake cutscene choreography is a separate
implementation concern from the decoded route and item gates above.

### Mission 11: "Revenge"

From EventTbl11 (GDATA 249; `orchestration/evt/evt_m11.txt` locally). After demo 27 it starts in 212 at start 1.
Rooms 212-217 are GDATA 560-580, 239 and 240 are 668 and 672. Classes: EST 31 Enigma, EST 34 class 16 (em016,
pack 11: the Soul Eater, from the walkthrough), EST 26 Hell Vanguard, EST 51 class 33 (em030, pack 21: Beowulf).

| Room | Area | What runs |
| --- | --- | --- |
| 212 | Gears of Madness | Group 0: 2 Enigmas. Door 1 (to 211) disabled; door 0 leads on |
| 213 | Altar of Evil Pathway | Area 0 (x 3200-3300) locks both doors and starts group 1: 5 Soul Eaters |
| 214 | Altar of Evil | Two SLIDE blocks (300, 301) bound to flags 32 and 33: pushed by melee into their holes, each counts (counter 5). With both, gimmick 200 opens the hidden passage, door 1 (to 239) is enabled and sealed, and group 2 runs: a Hell Vanguard and Soul Eaters (Easy 3, Normal 2). Cleared, the doors open |
| 239 | Temperance Wagon | No section. Area 0 boards the wagon (door 1, an event door, to 216) |
| 216 | (the wagon ride) | A TRUCK set on rails, a 36000-frame clock; as it runs, object waves and groups 0 (5 Prides) and 1 (3 Prides, a Wrath), then on to 240 start 3 (or 239 start 3, riding back) |
| 240 | (the far platform) | Arriving from 216, a camera; area 0 rides back. Door 1 (up the stairs) to 217 |
| 217 | Torture Chamber | Area 0 plays demo 28, then group 0: Beowulf. Beaten, demo 29; area 0 again plays demo 30, which clears the mission |

In the port: the route plays from 212 to Mission Clear in PPSSPP. Stand-ins and estimates:

- **214's slide blocks** (`mission11.c`): melee from behind pushes a block along -z (300 x its zure a hit), and within
  100 cm of its hole it drops in. They're drawn as stone boxes and don't stop Dante. With both in, STAY 200 is hidden
  for the passage, door 1 opens and group 2 runs; until then doors 0 and 1 are held, as block 1 does.
- **The wagon ride (216)** (`psp/testroom/wagon.c`, `tools/prepare_stage.py`): its TRUCK set (`CStageSetTruck`, vtable
  `0x610b30`) turns the track past the still wagon: model 0, a 90-degree arc of rock wall and rail, about the base
  (10000, 0, 0) at speed / radius a frame (40 / 12350; parsed by `00485c60` / `00485ff0`, run by `004865e0` /
  `004867b0`), the way set by gimmick 0c 100 (0 from 239, 1 from 240). 239's area 0 now boards it; groups 0, then 1 once 0
  is down (EventTbl11's counter 5), then 240's start 3. Stand-ins: three copies of the arc baked 90 degrees apart and
  turned within a part (the game chains parts as each passes), not subdivided (memory); the script's camera moves (ops
  0x7c / 0x7d), its 36000-frame clock and op 0x23's waits aren't read; the 60 frames before 240 aren't waited; its
  point lights (LIGHT 150 / 151) and the truck's own enemy part (`em_model` 2 5 6, `CStageSetTruckEnemy`) aren't in.
- **Beowulf** (em030, GDATA 135, pack 21) has his own model and motions (`beowulf_boss.c`): the three punches, a
  charge on all fours, a leaping rush, a stomp that sends a pillar rolling at Dante, and a volley of light feathers
  after his body flashes; super armour, a gauge staggers him. Which motion is which is read from their root paths;
  timings, health and damage are estimates, and the pillars are glows that can't be broken.
- **Soul Eaters** (class 16, em016) are their own port (ENEMY_SOUL). With Beowulf beaten, Mission Clear (and demo
  30) comes as Dante crosses 217's area 0 again.

### Mission 13: "Chaos' warm welcome"

EventTbl13 (GDATA 251) is decoded locally to `build/mission13_re/evt_m13.txt` / `.json` under the hdref lock;
the same directory contains the room/EST census. Demo 36 leads to room 229, start 0. Main route:
229 → 230 → 241 → 233 (crystal-light puzzle and item 51) → 241 → 232 (use item 51 in area 0)
→ demo 37 → 234. Defeating 234's group 0 plays demo 325 and clears the mission.

| Room | Group / condition | Easy and Normal enemies |
|---|---|---|
| 229 | 0, first visit (flag 0 seals both doors) | 8 Damned Pawns (EST 35) + 3 Damned Bishops (EST 37) |
| 241 | 0, arriving from 230 | 6 Pawns + 2 Bishops |
| 241 | 1, arriving from 233 or itself | 4 Pawns + 3 Bishops |
| 234 | 0 | Vergil (EST 58, class 40), EST op 8 [0,1] selects variant 1, Beowulf/Yamato |

230, 232, 233 and 236 have no event-script enemy spawn. 236's chess groups and 228's Beowulf groups belong
to other missions and must not run merely because those rooms have EST data. Room 228 is a disabled rear
passage here. Room 232's door 1 is initially disabled and retargeted to demo 37; item 51 enables it after
the seal-opening event. Item 51 is at 233's native ITM position (3885.3,189.6,131.8).

In room 233, crest switch 100 is bound to flag 32 and timer 120; CRYSTAL set 102 supplies completion flag 34.
Its start/end/relay/cover/no values are 1/2/0/3/1, at (1700,164,299). Flag 34 opens door piece 101 and
sets persistent puzzle flag 1. The port implements this light grid, its reset switch, key gate and return encounter, plus the additive
Beowulf/Devil Trigger Vergil variant. Details and fidelity limits are in `docs/MISSION13_SPEC.md`.
### Mission 12: "Hunting the Hunter"

Decoded from EventTbl12 (GDATA 250; `tools/event_dump.py <iso> 12 --out <dir>` writes the listing locally).
Demo 31 leads to 217 Torture Chamber at start 1 (item 50 is given here; the soul timer it runs isn't ported).
217 door 0 -> 240 -> the Temperance Wagon ride, 216 (groups 2, 3, 4: 18 Seven Hells; then goto_room 239, start 3)
-> 239 door 0 -> 214 (group 1: Prides and Lusts) -> 213 (group 0: 7 Blood-goyles) -> 212 (group 2: 6
Blood-goyles) -> 211 (group 0: a Hell Vanguard (EST 26) and Prides) -> 201 The Rotating Bridge (start 2; item 50
turns it) -> door 3 -> 218 -> door 1 -> 228. 218's door 4 is the side trip to 448, the Jester's second encounter
(group 1: 6500 health, his spawn record's op 8 (0, 1)); flag 4 (him beaten) disables it. In 228, demo 32 and Geryon on the bridge (group 0, EST 50, class 32);
at 80% he leaves, the bridge falls (demo 33) and the fight goes on at start 2 below; after him demo 34, the
Quicksilver (item 34), door 1 and demo 35, Mission Clear.

**In the port** (`tools/gen_rooms.py` Mission 12, `psp/testroom/mission12.c`, `docs/GERYON_SPEC.md`): the route
above, start to Mission Clear.
- 216 has no floor of its own (the wagon is a gimmick over a backdrop): `prepare_stage.py` gives it a deck the size
  of STAY 4's box (10 x 5 m) at its start, while the track turns past (`wagon.c`). Its waves cleared, Dante goes on to
  239 at **start 2**, on the wagon at the station (STAY 100, given a 10 x 4 m deck at 1525 by `prepare_stage.py`); the
  script's start 3 is out on the line where the wagon comes in, and that arrival isn't run [approximation].
- 240's wagon is a box door into 216 (EXTRA_DOORS).
- 448: the Jester, his second encounter (room script op ROOM_OP_PARAM carries the encounter to him); his second
  set of moves below 2500 isn't ported (docs/ENEMY_SPECS.md E).
- 201's bridge: item 50 (given on entering 217, EventTbl12 give_item [50, 1]) at EVE area 2 sends Dante to start 0
  and turns the bridge, area 3 toggles it: Mission 10's blocks with item 50 (`mission10.c`).
- 228: Geryon both phases; at 80% Dante is put at start 2. No cutscenes. The script gives Quicksilver (item 34) by
  itself after demo 34 (wait 30, give_item); so does the port, 30 frames after the fight, then Mission Clear. Taken, the style is his (L + up).

### Mission 14: "Drive!"

From EventTbl14 (GDATA 252; `orchestration/evt/evt_m14.txt` locally). After demos 327 and 39 it starts in 237 at
start 1. The script has sections only for 237, 214, 236 and 008; the route between them is the walkthrough's,
matched by door links (doors open from Mission 14 on). No boss. Chessmen: EST 35 the Damned Pawn, 36 and 37 the
Knight and Bishop (`docs/CHESS.md`).

| Room | Area | What runs |
| --- | --- | --- |
| 237 | Lair of Judgement Ruins | Item 27 (Beowulf) at area 0. Door 0 (to 235) is enabled by flag 32, bound to COMBO set 200, a combat adjudicator (weapon "fight", rank C); COLLISION 201 walls the door |
| 235, 225, 231, 233 | Underwater Elevator, Subterranean Lake, Top Obsidian Path, Vestibule | No section |
| 214 | Altar of Evil | Doors 2 and 3 locked, group 0 (5 of EST 30, class 12) until cleared |
| 239, 240 | Temperance Wagon | No section (the wagon, as in Mission 11) |
| 236 | Hell's Highway | 21 areas raise and lower the panels 101-118 as Dante walks the maze; areas 16-20 start groups 2-6 (chessmen: 7 Pawns; 3 of EST 36; 3 + 3; 2 + 1 of EST 37; 4 + 2), each opening more panels when beaten. Flag 1 at the end |
| 221, 204, 007 | Subterranean Garden, Subground Water Vein (its blue light, door 0, takes him to 007), Love Planet | No section |
| 008 | 13th Avenue: Aftermath | Door 0 disabled; area 0 plays demo 326, which clears the mission |

In the port (`psp/testroom/mission14.c`): the route plays from 237 to Mission Clear in PPSSPP. The
adjudicator is the game's (`set_models.c`, see "Combat adjudicators" below) and takes COLLISION 201 with it (`STORY_WALLS`). Hell's Highway uses its EVE areas to move panels 101–118 and start groups
2–6. Defeating each group raises the corresponding panels, whose collision follows their movement. EST36 uses the
Knight and EST37 uses the Bishop. The wagon is a direct door from 239 to 240.

### Combat adjudicators

The statues of CStageSetCombo (`# SET n COMBO`: model, rank, weapon, pos, rot, item), one in each of rooms 005, 112,
127, 128, 137, 206, 232, 237 and 239 (209's is commented out), from the code (FUN_00465d00 parses, FUN_00466810 sets
up, FUN_00466a60 runs it):

- **Weapon**: only a blow with its Devil Arm counts (FUN_00467040 / FUN_00467350: sword, nunchaku, 2sword, guitar,
  fight = Rebellion, Cerberus, Agni & Rudra, Nevan, Beowulf). That blow lands (V0x1c, sound 0x41, the blow's style
  points); another is turned back (V0x06, sound 0x42) and the statue speaks message 31000 + its weapon ("I am the
  combat adjudicator. Only a technique ... can move me.").
- **Rank**: sss..c = 7..2 (the parser). Each frame, one flame burns for each style rank Dante holds, up to the statue's
  (FUN_00467f10's embers G0x10e, FUN_00467a90's lit G0x10f in the weapon's colour, FUN_002fd1c0), from joint 8 back
  along 2, 3, 7, 4, 6, 5. Its glow V0x1e5 sits on joint 0.
- **Beaten** (FUN_004673e0): his rank reaches the statue's. FUN_00466ca0's state 0: FUN_004679a0 frees the glow,
  plays sound 0x45 (bank 0x22) and starts V0x230 (in the weapon's colour) and V0x22f on joint 0 (bank 3, every
  adjudicator room's pack has them): a cloud of dust where the statue stood. The statue's model is set to motion 1
  and hidden (FUN_001a20e0 clears its +0xa0 bit 0, which the draw at 0x1a6338 tests). It puts its room in the
  save's list of beaten sets (room | 0x200, so it isn't made again) and frees the item it holds: a **Blue Orb
  Fragment** (kind 9) numbered by `item` (FUN_002f2f00, unless already taken); the statue is freed once motion 1
  has run and the fragment is gone. (128's and 206's statue models have no motion 1 in their packs.) Set 200 in
  237 sets flag 32, which opens door 0 (Mission 14). Shots: `analysis/testroom/m9combo.mp4` (206).

In the port (`set_models.c`, the style meter in `style.c`): all of the above, with the stand-ins in StandIns.md.

### Mission 15: "The gatecrasher"

Decoded from EventTbl15 (GDATA 253; `tools/event_dump.py <iso> 15 --out <dir>` writes the listing locally). Demo 41
leads to 222 Upper Subterran Garden at start 1. Rooms: 222 (Fallen, EST 29), 202 Provisions Storeroom (Arachnes),
219 Devilsprout Lift, 200 Forbidden Land: Front, 212 Gears of Madness (Blood-goyles), 213 Altar of Evil Pathway
(Dullahans), 227, 208, 226 and 224 (Soul Eaters), 211, then 106 Sun & Moon Chamber, where demo 42 clears it.

| Room | What runs |
| --- | --- |
| 222 | Area 0 (by the door) seals it and starts group 0: 2 Fallen (after 521 and 1273 more frames). Cleared, flag 0 |
| 202 | From 222, group 2: 3 Arachnes. From 226 (flag 1 clear), group 3: 6 Arachnes, doors 2 and 3 locked till they're down. Switch 200 (the flame portal) is bound to flag 32 once 200's portal has set flag 2 (else STAY 300 stands there) |
| 219 | Area 0, the control: examined, each Orihalcon Fragment held (52, 53, 54) is set in; with three, the lift (gimmick 100, area 1) runs up to door 4, into 106 |
| 200 | Its portal (switch 100, flag 32) sets flag 2 |
| 212 | Group 3: 3 Blood-goyles. Its portal (switch 200) turns the counter |
| 213 | Group 2: 4 Dullahans. The Orihalcon Fragment 52 lies at its far end (ITM) |
| 224 | Group 0: 2 Soul Eaters (EST 34). Fragment 54 (ITM) |
| 208 | (no section) Fragment 53 on its altar (ITM) |
| 106 | Area 0 plays demo 42: Mission Clear |

**The coloured doors.** Counter 4 (0, 1, 2) picks where each coloured door (a STAY 600 frame) leads; 202's and 212's
script sections `door_retarget` theirs, and the same frames stand by doors in 211, 226 and 227 (no script section;
their portals, switch 100 + STAY 650, are the rooms' own). Read together, each value pairs the six rooms:
0: 222-202, 212-211, 226-227; 1: 222-227, 202-212, 211-226; 2: 222-211, 202-226, 212-227. Striking a portal moves
the counter on one.

**In the port** (`tools/gen_rooms.py` Mission 15, `psp/testroom/mission15.c`, `fallen.c`, `docs/FALLEN_SPEC.md`):
the route 222 -> 202 -> 219 -> 200 (portal) -> 219 -> 202 (portal: 1) -> 212 -> 213 (52) -> 212 (portal: 2) -> 227
-> 208 (53) -> 227 (portal: 0) -> 226 -> 224 (54) -> 226 (portal: 1) -> 211 -> 219 -> the lift -> 106, Mission Clear.
- The Fallen are their own port (`fallen.c`); Soul Eaters (class 16) are their own port (ENEMY_SOUL).
- One examine at 219's control sets every fragment held (the port's item use now does that for any spot).
- 219's lift carries Dante to room 106's door after all three fragments are set. It returns to the bottom if he
  falls off during the ride. Arrival in 106 starts the mission's clear sequence.
- 212's portal hangs under its 850 walkway, over a floor the port's collision doesn't have: it can be struck from
  the walkway [approximation].
- 222's group starts on entry. Returning from 226 starts 202's group 3 once and holds the exits until it is cleared.
- No cutscenes or camera events; the portals flash, the doors don't change colour.
### Mission 16: "Win or lose"

From EventTbl16 (GDATA 254; `orchestration/evt/evt_m16.txt` locally). After demo 43 it starts in 106 at start 0.
The script has sections for 106, 105, 109, 102, 146, 116, 115 and 119; the route between them is by door links.
Classes: EST 29 class 11 (The Fallen, `fallen.c`), EST 36 and 38 (chessmen, pack 12; the walkthrough's Damned Rooks),
EST 31 Enigma, EST 32 Blood-goyle, EST 55 class 37 (em034, pack 25: Lady).

| Room | Area | What runs |
| --- | --- | --- |
| 106 | Sun & Moon Chamber | Area 1, examined holding them, takes the Golden Sun (56) and the Onyx Moonshard (55) one at a time (counter 5); with both, gimmicks 200/210/211 open and door 0 (to 107) is enabled. A lift (set 100) by area 2 |
| 108 | Entranceway | No section |
| 109 | Waking Sun Chamber | Crest switches 100 and 101 (flags 32, 33) and the hanging sphere 150 (flags 36-38) open gimmick 300; the Golden Sun lies there (set_d4 56). Taking it locks door 0 and starts group 1: 2 Fallen |
| 105 | Cursed Skull Chamber | Group 1 (Prides, Greeds, a Sloth on Easy, Lusts on Normal), door 1 locked until it's cleared |
| 102 | Living Statue Room | Doors 2 and 3 locked, group 2: 2 Enigmas, 4 Blood-goyles |
| 146 | Chamber of Sins | Switch 100 (flag 32) and the swinging sphere 150 (flags 33, 35) open 300/301; the Onyx Moonshard (set_d4 55). Taking it starts group 0: 4 of EST 38, 1 of EST 36 |
| 107, 118, 117, 111, 116 | Ice Guardian's Chamber up to Incandescent Space | No section (116 resets counter 0) |
| 115 | The Divine Library | Area 1 plays demo 44; group 0: Lady. Beaten, demo 45 sends Dante to 119 start 0 |
| 119 | High-fly Zone | Item 33 (Kalina Ann) given; area 1, at the top (y 8961), examined, clears the mission |

In the port: the route plays from 106 to Mission Clear in PPSSPP. Stand-ins and estimates:

- The Golden Sun and the Onyx Moonshard appear when their sphere puzzles are solved. Taking either item starts
  its room's fight. Both items are used in the Sun & Moon Chamber to open the route to Lady.
- **The hanging spheres** (`psp/testroom/spheres.c`), decoded from the SE executable: CStageSetHang (146, set 150:
  one ball, chain 2500, raised 500 when up, mass 10, down for 1500 frames) and CStageSetHang2 (109, set 150: two
  balls 1000 apart, chain 1100, raised 600, mass 7, down 3000 frames). Each swings on its chain (moved by its
  velocity, held to the chain's length with 1.2 times its outward speed taken off, kept at 0.998 a frame); striking
  its switch lowers it (anchor down 20 a frame, then a push of 3), and when its time's up it rises (10 a frame) and
  the switch must be struck again. A sword hit pushes a lowered ball away by damage / mass. 146's ball has a shell
  of 1200 that wears in steps at 1000, 800, 600, 400 and 200 and breaks below 0 (EventTbl16's flag 35, opening the
  gates to the Onyx Moonshard); 109's two are done when both are down and touch. Rising again, the shell is whole
  (FUN_00396360); broken, the ball rises and is gone (FUN_003968f0). A blow's push is its damage / mass along the line
  from the blow (y halved), with sound 0x3d and effect V0x91; a shot only sparks (V6, sound 0x95); the shell shows its
  wear as the model's objects 10-14 (at 1000, 800, 600, 400), each step shedding V0x1ad / V0x39. The model is one EFM:
  nine links, the link that holds the ball, and the five balls. In the port (`spheres.c`, the models in
  `SETM_HANG_<room>.BIN` from `tools/prepare_set_models.py`, read only in those rooms): all of that, with the stand-ins in
  StandIns.md. Played in PPSSPP: 146's shell broke in 18 Rebellion blows, and 109's balls met.
- **Lady** (em034, GDATA 138, pack 25) has her own model and motions (`lady_boss.c`): she keeps her distance, strafes
  and shoots, lobs grenades that beep and burst, fires Kalina Ann's rocket, and escapes backwards with her repel
  gun when Dante's close. Motions are read from their root paths; timings, damage and health are estimates; her
  guns and shots aren't models.
- Defeating Lady leads to demo 45 and room 119. Dante gets Kalina Ann there and climbs the shaft using the three
  jump pods. Examining the door at the top clears the mission.

### Mission 17: "Inner-demons"

Decoded from EventTbl17 (GDATA 255; `tools/event_dump.py <iso> 17 --out <dir>`). Demo 46 leads to 133 at start 1.
The route (the walkthrough's names): 133 -> 128 God-cube Chamber (its cubes up to door 2) -> 129 Tri-sealed
Antechamber -> 132 Trial of Wisdom -> 131 Trial of Skill (spikes; its red pod, a CATAPULT, to door 1) -> 140
Pitch-Black Void -> 141 Skull Spire -> 138 Moonlight Mile -> 143 Dark-pact Chamber -> 139 Apparition Incarnate -> 143.

| Room | What runs |
| --- | --- |
| 132 | Doors 0 and 1 locked, group 0: 3 Dullahans; cleared, flag 0 |
| 131 | Areas 0-2 drive the spikes (gimmick 100): area 0, by the door from 132, starts them (gimmick_cmd0c, with a camera); area 1 runs gimmick_cmd10 100 1 and sets flag 1; area 2 turns them off, as entering the room does |
| 141 | Doors locked, group 0: 4 Abyss (EST 24, class 6, em006); cleared, flag 3 |
| 143 | Counter 0 is 0: area 0 plays demo 47 -> 139 start 0. Counter 0 is 1: area 1 -> Mission Clear |
| 139 | Counter 0: group 0, the Doppelganger (EST 52); beaten, demo 48 -> 139 start 1, counter 0 to 1, item 35 (the Doppelganger style) unless Vergil; door 0 (the middle) back to 143 start 2 |
| 130 | (side) Trial of the Warrior: group 0, Gluttonies, a Sloth and a Hell Vanguard, its seals' times by difficulty |
| 121 | (side) Firestorm Chamber: group 1, 4 Enigmas and a Hell Vanguard |
| 449 | (side) the Jester's third encounter: group 2 (10000 health, op 8 (0, 2)); flag 5 shuts 129's door 2. In the port it runs (the second set below 4500 doesn't) |

**In the port** (`tools/gen_rooms.py` Mission 17, `psp/testroom/mission17.c`, `docs/DOPPELGANGER_SPEC.md`): the
route above, start to Mission Clear.
- The door from 133 enters the God-cube Chamber at its lower start. The cubes use their original motion data and
  carry Dante through the climb to door 2.
- `tools/tests/mission17_cubes.scene` enters from 133 and exits into 129 using movement, jumps and door inputs.
  Run it with `tools/ppsspp_scene.py` using `--mission 17 --room 133 --frames 1860`.
- 131's red pod throws Dante to its door (the Mission 7 catapults' code).
- 143's area 0 takes Dante to 139; area 1 is the goal (walk up the slope to it and press O) once 139 is cleared.
- The Abyss are their own port (ENEMY_ABYSS, its own decision table).
- 131's spikes (NEEDLE 100, type 1) run as 125's (`psp/testroom/needles.c`), rows in pairs. The rows start at
  area 0 (x 185-1160, and its doorway) and stop at area 1 (x 8348-8648), once a mission (flag 1); they come down the
  corridor toward Dante as he walks toward the red pod, 1,000 damage a hit.
- No cutscenes; demo 48's item 35 isn't given in the mission itself: Doppelganger is owned from Mission 18 on.

### Mission 18: "Invading hell"

From EventTbl18 (GDATA 256; `orchestration/evt/evt_m18.txt` locally). After demo 49 it starts in 400 at start 0.
Rooms 4xx are GDATA 736 + 4 x (n - 400). The Netherworld's rooms are joined by GATE sets (mirrors: a place and the
next room and start), not doors.

| Room | Area | What runs |
| --- | --- | --- |
| 400 | Unsacred Hellgate | Rocks (set 200, flag 11) rise into a path to the mirror (GATE 555, to 401) |
| 401 | Damned Chess Board | Group 0: 8 Pawns, 2 each of EST 36, 37, 38 and one each of 39 and 40 (the Queen and King). Cleared (flag 13), GATE 500 opens to 402 |
| 402 | Road to Despair | Group 0: 2 Fallen; GATE 555 to 403 |
| 403 | Lost Souls Nirvana | The hub: doors 0-8 lead to 412-420. Coming back from 412 + k lights cell k + 1 of the bingo board (BINGO 888, flags 1-9) and disables door k. A line of lit cells opens GATE 501, the mirror, to 406 and demo 50, Mission Clear. Two green orbs (pickup 9) |
| 412 | | Cerberus (EST 43) |
| 413 | | Gigapede (EST 41) |
| 414 | | Agni & Rudra (EST 45) |
| 415 | | Nevan (EST 49) |
| 416 | | Beowulf (EST 51) |
| 417 | | Geryon (EST 50), on 228's ground |
| 418 | | Doppelganger (EST 52) |
| 419 | | Envies (EST 25: Easy 4, Normal 6) about Leviathan's heart, a gimmick as in 302 |
| 420 | | Two Hell Vanguards (EST 26) and 21 Seven Hells |

Each boss room's door 0 (back to 403) is disabled until its fight is over (door_enable).

In the port (`psp/testroom/mission18.c`): the route plays from 400 to Mission Clear in PPSSPP, and each boss room
runs its boss from its existing file. Stand-ins and estimates:

- The gates are entered as doors (`EXTRA_DOORS`, Mission 18 only): a box 400 across and 800 high round each GATE's place.
  They're drawn from their own four models (`tools/gimmicks.py` `gate_parts`: frame, lens, lens, backing): a shut gate
  (401's GATE 500 until its fight is won, 403's GATE 501 until a line is lit) shows its dark backing, an open one its lens,
  a picture of where it leads (GATE_TAG + k, `mission18.c`). The lens is put on the front [inferred].
- **The bingo board's rule** is CStageSetBingo's (vtable 0x613d90, FUN_004ed320 / 004ed8b0): cell c lights with flag c
  (door c - 1's boss beaten); twelve links each join two cells (0x5dfd00) and light when both are; any of seven
  patterns of links (0x5dfdc0) all lit opens the mirror: cells {3 4 5 6}, {1 3 5}, {1 2 3 8 9}, {1 2 4 5 7},
  {2 3 4 6 7 8 9}, {1 2 3 4 6 7} or {2 3 4 5 7 8 9}, so three bosses (doors 0, 2 and 4) are the fewest. Stepping into the
  open mirror ends the mission.
- 419's heart is spawned as Mission 8 does it (`enemy_add_kind(ENEMY_LEVIATHAN, ...)`); in 417 Geryon starts in his
  ground phase (`geryon_boss_start_on_ground`, added for this). The bosses' arenas are their missions' rooms again, so
  their code runs unchanged.
- 401's chessmen all run their own logic: Knight 36, Bishop 37 and Rook 38 (`docs/CHESS.md`), the Queen and King 39 / 40
  (`docs/CHESS_ROYALS_SPEC.md`), on the shared chess master; 400's rocks are the stage's own
  floor, climbed with jumps.
### Mission 20: "Screaming souls"

EventTbl20 (GDATA 258), decoded under the hdref lock to local `build/mission20_re/evt_m20.*`,
plays demo 55, the start screen and demo 56 before entering room 411, start 0.
Room 411 group 0 is one Vergil (EST 58, class 40), with EST op 8 [0,2] selecting variant 2.
All five difficulty records use that variant; native HP is 10000. Dante starts at
(2500.9,-208.1,4000.6), Vergil at (2500,-208,2400). Native arena centre is (2500,-200,3750).

After his defeat: demos 57 and 58, then room 012 start 0, group 0. Easy/Normal's ending group
contains Lady (EST 55, variant 1, an ally), 95 Prides (0), 2 Lusts (8), a Greed (12), a Gluttony (4)
and a Vanguard (26). This is a timed ending sequence: op 8c [13620], op 7e [2], op 7e [3],
wait 300, op 7e [4], then demos 59 and 60 and Mission Clear. The exact 8c/7e side effects remain
undecoded; the numeric delay is recorded rather than assigning an unverified opcode name.

In the port: room 411 runs variant 2, then automatically enters 012. Its native ending waves run
with Lady as the ally, the kill counter and the staff roll; 13620 frames on the fade, the 100-kill card
and the freeze, 300 more, then demos 59 and 60 and Mission Clear (docs/CREDITS_FIGHT.md 8). See `docs/MISSION20_SPEC.md` for verification
and the boss/ending approximations.
### Mission 19: "Forces collide"

Decoded from EventTbl19 (GDATA 257; `tools/event_dump.py <iso> 19 --out <dir>`). Demo 51 leads to 406 at start 0.
Rooms 4xx are GDATA 736 + 4 x (n - 400).

| Room | What runs |
| --- | --- |
| 406 Room of Fallen Ones | Group 0: 5 Abyss (EST 24); gimmick 500 (the mirror on to 405) once they're down |
| 405 Nirvana of Illusions | Group 0: Abyss, who only die as the green-tinted mirrors are struck (the walkthrough). Area 0, the golden statue: with the Samsara (item 57) the window (gimmick 500, door 1) opens to 408 |
| 404 Infinity Nirvana | Group 0; as the hourglass runs out, group 1 then group 0 again (group 2 if that event is skipped); the Samsara (item 57) by the hourglass; taken, its large mirror |
| 403 Lost Soul Nirvana | The boss rerun doors (to 412-420) all disabled |
| 408 End of the Line | Its door is retargeted to demo 52, then 421 |
| 421 Forbidden Nirvana | Counter 0: group 0, Arkham (EST 53). Cleared: demo 53 (Vergil), counter 1, group 1: Arkham again. Cleared: demo 328, Mission Clear |

**In the port** (`tools/gen_rooms.py` Mission 19, `psp/testroom/mission19.c`, `docs/ARKHAM_SPEC.md`): 406 -> 405 ->
404 (take the Samsara) -> 403 -> 406 -> 405 (set it at the statue, area 0) -> 408 -> 421, Arkham, to Mission Clear.
- The Samsara opens the mirror at the far end of 404. Return through 403's mirror with its boss doors shut, then
  use 406's mirror to get back to the statue room.
- 405's mirrors (SET 444, `CStageSetMirror`; `psp/testroom/mission19.c`): eight (SETs 445-452), one lit green at a time,
  another every 420 frames; only the lit one takes blows (1000 health), each throwing every enemy; two broken and the
  set kills the Abyss, whose spawn records' op 8 (1, 1) bind them to it (no other blow kills them). Stand-ins: the
  mirrors' effect (0x2e0) and the lit tint are a green glow, the shatter is the port's burst, the blows' damage is the
  blow's own damage (its record's), and the throw is the port's heavy hit.
- 404's hourglass (`psp/testroom/mission19.c`), run from EventTbl19's own blocks (`messages.c` hands it op 22 and
  the ops it doesn't run itself): a 5400-frame timer (op 7f [5400, 1], counting up, 90 s) starts as he comes in
  before the Samsara is taken. The game doesn't show it: the HUD counter's timer model is drawn only once op 80 [1]
  has set its +0x557a, and no mission's script has op 80. When it runs out (switch 22) an event: every enemy is
  removed (op 42, `FUN_002fb000`), the frame holds still and the sphere rolls back (motion 2 of sets 100 and 103),
  the draining sand (set 101) goes and the turned glass's (102) fills, group 1 (3 Abyss) comes in, effect V0x3a5;
  cameras 3 and 4; a white flash clears over 60 frames (op 74 overwritten by op 73: the fade class keeps one fade)
  as group 1 is removed, the sets go back to motion 0 and group 0 (5) is spawned; camera 5, and the timer starts
  again. Skipped, the game removes everyone and spawns group 2 (group 0's five) instead (op 53 [2]). Clearing the
  room stops it (op 82) and holds the frame and sand still (motion 1). The parts' motions are the room's model
  pack's (`tools/gen_rooms.py` `write_hourglass`). The port's: each part turns as one piece (the rings' and the
  sphere's inner hoops' own bones aren't played) and a set's motion starts without a blend. Shots:
  `analysis/testroom/m19hg_ev_*.png` and `m19hg_ev.mp4` (the turn played), `m19hg_skip_*` (skipped),
  `m19hg_clear_*` (the fight over).
- 421 runs one Arkham through both rounds (`arkham_boss.c`); Vergil doesn't join.
- No cutscenes.

### What Dante owns

`psp/testroom/player.c` (`player_own_mission`, `player_own_item`): a melee weapon, gun or style he doesn't own is
skipped by L and L + square, can't be picked on the weapon wheel (its name shows as `---`), and its d-pad press
does nothing. The campaign starts with Dante's starter equipment and carries forward the equipment earned by the
player. Pickups and boss rewards follow the event scripts (`give_item` in `tools/event_dump.py`). Direct mission
test scenes and Bloody Palace start with the equipment available by that point. The Debug Room and test street have everything.

| Item | What | Where it's given | Owned from |
| --- | --- | --- | --- |
| - | Rebellion, Ebony & Ivory; Trickster, Swordmaster, Gunslinger, Royalguard | Dante's from the start: no script gives them, and the four basic styles are chosen at the briefing or a Divinity Statue | Mission 1 |
| 29 | Shotgun | Mission 3, 003 Bullseye | picked up in Mission 3 |
| 23 | Cerberus | Mission 3, 006, as he falls | clearing Mission 3 |
| 24 | Agni & Rudra | Mission 5, 121, as they fall | clearing Mission 5 |
| 30 | Artemis | Mission 6, 122, the third Essence | picked up in Mission 6 |
| 31 | Spiral | Mission 9 or 10, 206 Subterranean Lake | picked up at the rifle stand: STAY 500 (the rifle, with its "eff G 100" glint from static_effect.pac), area 1 + O gives it and hides the set (EventTbl09 / 10) |
| 26 | Nevan | Mission 9, 210, as she falls | clearing Mission 9 |
| 34 | Quicksilver | Mission 12, 228, after Geryon | picked up in Mission 12 |
| 27 | Beowulf | Mission 14, 237, where the mission starts | Mission 14 (given on arrival) |
| 33 | Kalina Ann | Mission 16, 119, from Lady | given on arrival in the High-fly Zone after Lady |
| 35 | Doppelganger | Mission 17, 139, after him | clearing Mission 17 |

Beowulf is beaten in Mission 11, but EventTbl11 gives nothing; EventTbl14 gives item 27 in 237. A test scene can add
to what's owned: `ownall 1`, an `item n 1` that's one of these, or its `melee`/`gun`.

### Secret Missions

No event script runs them (EventTbl21, GDATA 259, is Bloody Palace's: rooms 422-449). What the game's data gives:

- **Where each is entered:** the main missions' rooms carry an EVE area of kind 7 whose id is the Secret Mission's
  number: 005 (1), 113 (2), 127 (3), 300 (4), 209 (5), 206 (6), 212 (7), 230 (8), 233 (9), 146 (10), 140 (11), 402 (12).
- **Where each is played:** st600-st611 (GDATA 932 + 2 x (n - 600), stage then data): Secret Mission n is room 599 + n,
  matched by what each holds (603 a lift, 604 55 props, 605 orbs, 608 the wagon's TRUCK, 609 a CRYSTAL, 610 a
  NEEDLE). st612 is a twelfth room no entry leads to.
- **What each asks** isn't in any table found: the rules are the game's own (as its mission screen states them),
  checked by the port.

In the port (`psp/testroom/secret_missions.c`): a red glow marks each entry; O there takes Dante in, a clear or
a failure shows its line and puts him back where he entered (at the room's start if that spot has no floor in the
port). The award, a Blue Orb Fragment, is only named.

| # | Room | Rule | In the port |
| --- | --- | --- | --- |
| 1 | 600 | Not known (it isn't in the guide used) | Beat every enemy (group 0: Prides, Lusts, Sloths) [inferred] |
| 2 | 601 | Beat every enemy without being hurt | 4 Enigmas; any hit fails it |
| 3 | 602 | Stay in the air for 20 seconds | His time off the ground, added up |
| 4 | 603 | Ride the elevator to the top | 113's riding lift (`LIFT_TOPS`: to 4225); its four waves hold it |
| 5 | 604 | Break every prop within 40 seconds | The room's breakables. The 40 s is the mission screen's: a countdown at the top of the screen (red under 10 s), and at 0 the mission fails |
| 6 | 605 | Collect every red orb in time | The room's 45 item records (`tools/gen_rooms.py` `write_secret_orbs`), taken within 300 cm of his feet, where CItemOrb starts one homing to him (FUN_002f2fa0). Reached with Air Raid (`psp/testroom/player.c`): fly the upper ring from the start, drop to the ledge on the left wall, take off again from it and fly the lower line to the ship. **60 s, an estimate**: the mission screen gives no number, and no limit was found in the executable (no per-mission table; none of the 40/30/20 s constants of Secret Missions 3, 5 and 7, as seconds, frames or floats, sits by a candidate) or in st605's data. A countdown at the top of the screen, and at 0 the mission fails |
| 7 | 606 | Reach the Blue Orb Fragment within 30 seconds | Its area 1. About 160 m: round the corner at (6118, 5668), then down the ramp. Run in Devil Trigger (turned on before entering) at the movement table's second row, as on the PS2 (12.18 cm a frame, measured), it clears in about 28.6 s. Riding an enemy (the guide's tip) isn't in |
| 8 | 607 | Beat every enemy | 5 Arachnes, 2 Hell Vanguards |
| 9 | 608 | Let no enemy escape the wagons | Dante's cart and the enemies' track from the room's TRUCK set (100: em_base 10000, 1325, 11625; its hit box). The timetable is CStageSetTruck's code, not decoded: the port runs the walkthrough's eight wagons (Wraths, with a Pride or a Lust on some), one at a time, 35 m ahead to 35 m behind at 2.5 m a second [estimate]. Any rider left when its wagon leaves fails it; all eight emptied clears it. The cart's cage (walls 0x18260001) stops Dante, not his shots: the game's stage test (FUN_001fffc0, from FUN_0022cdc0) skips a triangle whose HITS flags' high half shares a bit with the body's group mask (shots 2, Dante 0x40, enemies 0x10 / 0x20); the cage's 0x1826 has bit 2, the sloped wall behind the track (0x1800) hasn't. The port's shots test so in every room (`stage_raycast_group`). Wagons are glows |
| 10 | 609 | Solve the crystal puzzle | CStageSetCrystal, decoded: one of layouts 2-7 at random (the set's "no 2"), read from the game's executable at build time (`tools/gen_rooms.py` `write_crystals`). The beam leaves the start crystal on its heading, cell by cell on a 20 x 20 grid of 2 m cells; relays turn it, the cover stops it, the end crystal clears the mission. Melee smashes relays and the cover (sounds 0x32 / 0x35, bank 0x24; 0x34 when the beam reaches the end); striking crest switch 100 puts every crystal back but the cover (FUN_0041f9e0). The start is the layout's last start record (layouts 4 and 5 hold two; the first points off the grid). Every layout is solvable, layout 5 in seven smashes. Played through in PPSSPP (layout 3). The crystals are the room's models; the beam is the game's V0x17d / V0x17e |
| 11 | 610 | Avoid the spikes and reach the Blue Orb | Its area 2. The spikes (NEEDLE 100, type 2, level 4) run as 131's, the same room (`psp/testroom/needles.c`): no script runs them, so they start as Dante comes in and stop at area 1; restarted each time the mission's entered |
| 12 | 611 | Reach the Blue Orb Fragment | Its area 0. The blocks (`psp/testroom/blocks.c`): the room's 32 STAY and DUMMY sets with hit boxes, 24 of them moving by their own 1200-frame motions from the room's model pack (PNST 10N+1, decoded by `tools/gimmicks.py` `set_motion`: lifts, slides, spins, blocks swinging round the tower's middle), drawn from the room's own models and posed each frame. Their tops are floors and carry Dante, and a block spinning about x or z keeps a flat top [port]. Their sides stop him: each set's `hit box 0,0,0 150,150,150` / `hit_jnt 1` / `hit_ride on` (read by FUN_002ff7d0) is a solid collider riding joint 1's whole frame (FUN_002ed690 → FUN_002942e0 / FUN_00294370, moved each frame by FUN_002946a0); `blocks_push_out`. The motion starts at 0 as he comes in. The sets' motion code isn't decoded |

## Regression sweep (2026-11-14, master 98e84b6 with Missions 1-20)

Each mission run in PPSSPP (`tools/ppsspp_scene.py`, Normal) from the room and with the scene shown; **Pass** means
the Mission Clear screen came up. `killevery n` kills the room's enemies every n frames; `gotoroom` goes through the
room's door to that room. Rooms are entered at start 0 unless the scene places Dante.

| Mission | Run | Result |
| --- | --- | --- |
| 1 | from the start, `killevery 60` | Pass |
| 2 | from the start, `killevery 60` (groups 0, 1, the Hell Vanguard) | Pass |
| 3 | 006, Cerberus with `killevery 100`, then its door to 100 | Pass |
| 4 | 111, the Gigapede with `killevery 100` (all down); 110 with 111 cleared, `gotoroom -1` (the Astronomical Board) | Pass |
| 5 | 121, Agni & Rudra, `killevery 60` | Pass |
| 6 | 127, area 0 (demo 15) | Pass |
| 7 | 144, Vergil, `killevery 100` | Pass |
| 8 | `mission8_route.scene` from the start (300 to 309, the Heart of Leviathan in 302) | Pass |
| 9 | 210, Nevan, `killevery 100` | Pass |
| 10 | `mission10_route.scene` from the start (209 to 211) | Pass |
| 11 | 217, Beowulf, `killevery 100` | Pass |
| 12 | 228, `mission12_geryon.scene` (both phases) | Pass |
| 13 | 234, `mission13_boss.scene` | Pass |
| 14 | 008, area 0 (demo 326) | Pass |
| 15 | 219, `mission15_lift.scene` (the fragments, the lift to 106) | Pass |
| 16 | 115, `killevery 100` | Pass |
| 17 | 143, `mission17_end.scene` (area 0, the Doppelganger in 139, back to area 1) | Pass |
| 18 | 412, `mission18_bingo.scene` (Cerberus, Gigapede, Agni & Rudra: the board's top row, then 403's mirror) | Pass |
| 19 | 421, `mission19_arkham.scene` (both rounds) | Pass |
| 20 | `mission20_clear.scene` from the start (411, then 012) | Pass |

No regressions were found. These are boss-room and route checks: whole missions weren't walked end to end here.

## What the missions do now, and what's a stand-in

Working: the stage, spawn points from the measurements above, waves, enemies dying, Mission Clear, and back to Mission Select.

Stand-ins and estimates:

- **Enemies:** each of the six Seven Hells has its own model. The Pride, Sloth and Gluttony use their own
  decision tables, the Sloth warps and the Gluttony spews (`docs/ENEMY_AI.md`). The Lust circles and leaps into its scythe strike. The Wrath charges and explodes, including on death. The Greed swings its coffin and releases its summons. The Enigma has its own logic, and the Gigapede is a full boss fight. Classes
  not ported spawn as Prides. Cerberus is his own boss fight (`docs/CERBERUS_SPEC.md`). Mission 2 now runs groups 0 and 1,
  then the Hell Vanguard in group 3; his health bar, teleport attacks and death lead into Mission Clear
  (`docs/VANGUARD_SPEC.md`).
- **Encounters run from the game's scripts**, with Easy and Normal each using their own column.
- **Enemy health** is the Pride's 6 light hits (chosen by eye), and the others in proportion to their parameter
  blocks' health. Vanguard uses his decoded 3000 base health. Dante's real damage isn't read.
- **Dante dies** in real play: at 0 health he's knocked down and stays down, then the Game Over (below). Test scenes keep
  him at 1 unless their script says `death 1`.

### Game Over

Measured on PCSX2 (Mission 2's street, the 100% US save with three Yellow Orbs, Dante's health written to 0):
1. He goes down, the screen darkens over him and a Yellow Orb rises into the middle.
2. About 3 s after the blow: the orb's face, **REBIRTH  YES  NO** under it, the orbs held at the bottom right ("03"). The cursor starts on NO.
3. YES spends an orb: he's back on his feet there, with full health, in a burst of light rays.
4. NO brings **CONTINUE / RESTART THE MISSION / END** over the same dark, still scene. Each asks YES / NO beside its row, again starting on NO.
5. Continue YES fades to black and loads the room again from where he came in (its name caption shows), with full health. The room's fight starts over.
6. The game's code:
   - Its task factory (`FUN_0023ef80`) makes the Game Over object as case 9 (vtable `0x6078d0`).
   - Its update `FUN_00359120` plays GameOver.sfd (`FUN_003591b0`: the movie table `0x58e1f0`, entry 3, 4-7 the French / German / Italian / Spanish ones), skippable with START.
   - It then loops the movie (`FUN_00359380`) until told to quit (result -1) or continue (1).
7. The port (`gameover.c`):
   - A second after he lies dead, 90 frames of darkening while the orb rises. The rebirth prompt comes only if he holds a Yellow Orb, else the menu.
   - The world holds while it's up.
   - Continue restores full health and restarts the room from Dante's original entrance with his current mission items and equipment. Restart begins the mission again. End returns to Mission Select.
   - Tests: `yelloworbs N`, plus `death 1` and `hitme`. Stills: `analysis/testroom/go_rebirth_*.png`, `go_menu_*.png`.
   - The art is the game's: CUIDGoldOrb (vtable `0x6156b0`) loads id293 through `FUN_001afd50` → `FUN_004392b0`
     (table `0x5c6f70`: slot 1708, 1709 in Gold Orb mode) and id820 (slot 2647, a grey haze). 1708's MODs: 0 the
     wash and the count's two digits, 2 the orb's face, its name and the small orb, 4 REBIRTH / CONTINUE / RESTART THE
     MISSION / END and each one's YES / NO (`prepare_menu.py` GROUP_GAMEOVER_*).
   - End plays GameOver.sfd (MDATA1 entry 2, "REST IN PEACE", 9 s; `prepare_movies.py` GAMEOVER), START skipping it,
     then Mission Select. Stills: `analysis/testroom/go_art_330.png` (rebirth), `_420` (menu), `_462` (End's
     YES / NO), `go_art_menu_movie0.png` (the movie).
   - **Gold Orb and Yellow Orb modes** (`0x1d0d740`): New Game first asks which (`FUN_003300e0` state 5: the title
     with its two labels, GROUP_TITLE_DIFFICULTY 5 / 6, left or right to flip, Yellow first); the save keeps it. The
     Game Over object (`FUN_00513c10`) runs one of two flows: Gold Orb mode (`FUN_005140d0`) the REBIRTH YES / NO
     prompt while he holds a Gold Orb (item 6, save +0x25; YES spends one: result 1, revived on the spot by
     `FUN_0021f080`), then CONTINUE / RESTART THE MISSION / END, Continue free; Yellow Orb mode (`FUN_00514840`) no
     rebirth: CONTINUE / RESTART / END, Continue spending a Yellow Orb (item 7, +0x26), and with none only RESTART /
     END. Either orb spent adds 500 to the results' items row. `FUN_0023bd80` acts on the result: 1 back on his feet,
     2 the room again (`FUN_0025b020`), 3 the mission again, 4 GameOver.sfd and the menus; the Palace skips the
     screen. The art is slot 1709 in Gold Orb mode (`FUN_004392b0` by `0x1d0d740`; its textures are 1708's). The
     Divinity Statue sells the mode's orb in the Item screen's last row (0x5db628: items 0-5 then 7 or 6; at most 99
     Yellow, 3 Gold). The PCSX2 run above (three orbs, REBIRTH first) was a Gold Orb save. Test lines `goldorb N`
     (Gold Orb mode with N; -1 Yellow) with `death 1`: `analysis/testroom/goldorb_sheet.png`.
- **Doors** during a fight follow the mission's event script (`gen_rooms.fight_doors` -> `room_fight_doors`): in a room
  that spawns, the doors it `door_lock`s are shut and show the seal board `door_attach_seal` gave them (its SEAL set's
  own model, tinted by the colour, fading in and out with the fight; 37 rooms across the 20 missions), the doors it
  only `door_disable`s are shut with nothing drawn (boss arenas, Mission 18's rematch rooms), and every other door
  stays usable mid-fight, as in the game; leaving restarts the room's fight on return. The mission's own exit stays
  shut until the fight's over. Secret Missions and the Bloody Palace still hold every door shut.
- **Real-time cutscenes** aren't in, Mission 2's intro among them.
- **Sound** is only in movies. There's no music or effects in menus or the game.
- **Saves** (`savegame.c`): Mission Select's Save and Load rows, the pause menu's Save Data, and the title's Load Game, open the PSP's save utility. It asks for a plain save (secure version 1): with the default 0 and no key, real PSPs and PPSSPP 2.0 refuse it with 0x80110388.
  - It's the PSP's own Save / Load screens, as retail PSP games use them (they cover the screen with their own background). Each save carries the EBOOT's ICON0 and PIC1, so the slot list and the XMB's Saved Data Utility show the game's art, plus "Devil May Cry 3 Portable", "Mission N Easy/Normal" and four detail lines: missions cleared of 20, play time (counted while a mission runs unpaused), Red Orbs and the Palace level. The list's "New Saved Data" entry has the game's icon. Up to eight slots in `PSP/SAVEDATA/DMC3PORTABLE000n`.
  - PPSSPP 2.0 draws its own version of these screens even with firmware installed (its firmware-dialog option covers only the message dialog and keyboard), so it doesn't show PIC1 behind the list; a real PSP does.
  - The save keeps cleared missions by difficulty, Red Orbs, shop purchases and inventory, Blue Orb fragments, earned weapons and styles, Bloody Palace best, selected mission, difficulty and Turbo.
  - New Game starts with Mission 1 on each difficulty. Mission Clear unlocks and selects the next mission on the current difficulty. Cleared missions stay available for replay, including clears from existing saves. Progress is written to the memory stick when the player uses Save.
  - Tests: `autosave 1` (the utility's AUTOSAVE / AUTOLOAD on slot 0000, no dialog) and `keepsession 1`.
  - Run `python tools/tests/run_campaign_flow.py` after building to check Missions 1–3, death and Continue, and persistence across PPSSPP restarts. The test uses scripted inputs and its own memory stick.
  - PPSSPP: a save of 12345 Red Orbs, read back in a fresh run, showed 12345 on the HUD. The dialog is `analysis/testroom/save_dialog.png`.

## Next steps, in order

1. The Greed's coffin flight and summon variants.
2. The seal boards' random shimmer (FUN_0031c390: a texture offset wandering on a 5-15 circle, SLUS_209.64
   func_00312a50; its units aren't known yet). The hands are in (`prepare_seal_hand.py`, `gimmick_models.c`).
3. Boss fidelity improvements, listed in CERBERUS_SPEC.md and VANGUARD_SPEC.md.
4. Enemy health and Dante's damage from the game, then dying and Game Over.
5. Result screen values and ranks.
6. Customize, Options, Load and Save.
7. Music and sound effects.

## Testing it

```
python tools/flow_test.py                 # the flow on the PSP, screenshots in analysis/testroom
python tools/flow_test.py --mission 2
python tools/autolink.py status           # the recovery plugin
```

In `CMP_SCRIPT.TXT`: `menu 1` runs the real flow, `movie n` plays n frames of each movie, `mkey button frame` and `gkey button frame` press buttons in menus and in game, `mshot frame` saves a menu picture, and `killevery n` kills everything every n frames.

