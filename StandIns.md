# Stand-ins to circle back to

Everything the port does that isn't the game's own code or data yet: stand-ins (the port's own behaviour in place of
the game's), estimates (numbers not read from the game) and inferences (read, but how it's used is a reasoned guess).
Grouped by area, each with where it lives. Keep this list current: when one is fixed, delete its line; when a new
one goes in, add it here as well as in the code. Collected 2026-11-17 from every `stand-in`, `[estimate]`,
`[inferred]` and `[approximation]` in psp/testroom, tools and docs, plus each mission's "Stand-ins and estimates".

## Systems that touch everything

- **Dante held** (his action 0x2e, `combat_hold_named`): his side of each hold is the game's: Nevan's [3] 20 and 21
  (broken free) and her throw (FUN_0022b9b0: turned about, then his own knockdown, no damage); the Soul Eater's lift,
  10, 11, the held loop and 14 as it lets go, turned toward it (FUN_0049dac0); the Arachne's [15] 0, 1 and 2 as he
  struggles (FUN_003f8080). Stand-ins: the Arachne's index 4 (its web's end) and the Soul Eater's let-go root motion
  aren't played, and a blow while he's held takes its damage without moving him [inferred]. `combat.c` held_update.
- **Real-time cutscenes** (docs/CUTSCENES.md) play at missions' openings and clears and at the bosses' entrances and
  defeats that stay in their room, with English subtitles (at the PS2's x, the font scaled so the widest line spans the PS2's width), fades and their own sound (voices and music), but: cloth steps in world space (ClothSim1D's ropes run as decoded, the floor factor taken as 0; ClothMode 1 rides the hips, because bone 0 stays at the origin; a coat gets Dante's own capsules (bones 0-22 match) though whether cutscenes apply capsules isn't read; a chain that never sets the key trails the pose); a CnsPos piece's root on its parent bone [inferred]; demos between rooms play as Dante arrives in the
  next; demo stages are coarser than rooms (subdivision) to fit memory. PortJobs. Their Light track lights the cast
  (`demo.c` demo_lights) as the VU1 microcode does it (read: strength, colour / 128 up to 2.0 via colour doubling, ambient 32 / 128 from FUN_00215280); an IsMinus light takes half its colour off the ambient [estimate: the PSP has no negative light]; Program No 6 taken as the same ambient [inferred]. The stage is the baked SCM colour: no stage clip sets Light, so it keeps
  flag 2 and ValidType 3 stays idle, and the class-2 lights are not multiplied onto the bake (demos 3, 5 and 59;
  docs/CUTSCENES.md).
- **Cutscene framing and colour** (`demo.c`): the letterbox's 0.712 [measured]; the Program track's No 5 / No 6 as
  colour scale and ambient [inferred from values]. (The cutscene field of view is no longer a stand-in: channel 12's
  raw angle, as `FUN_001ac750` builds it, matches the PS2 once its frames are matched by picture, not by drifting time.)
  Cutscene fog is the ScrEfc GFG track through sceGuFog (`demo_fog`): MinAlpha/128 at StartZ to MaxAlpha/128 at
  EndZ, colour MaxColor. The far distance is extended so the factor at EndZ equals that fraction, because hardware
  fog reaches full colour at its far [inferred]. The sky dome is left unfogged. FCS / SGA / BGA are the game's own passes on the
  GE (post_fx.c; docs/CUTSCENES.md "ScrEfc blur and glow"). Left as the port's: FCS's alpha is written in steps (three
  across each slope) where the game's table has 128 levels; DOF (the game's Power bands, FUN_001c7bf0) is an FCS at
  distance 0; the glows are drawn before the focus [inferred from the slot order]; buffers are 240 x 136 and 120 x 68
  for the game's 320 x 112 and 160 x 56; not compared with PCSX2. Demo 3's over-the-shoulder shot shows holes where the near plane cuts Dante.
- **Difficulties and unlocks** (`unlocks.c`; docs/GAME_FLOW.md "Difficulties and unlocks"): the game's rows, unlock
  table, conditions, factors and Easy offer. Left as the port's: the notices after a clear are a line of text (the game
  shows a picture per condition, files 3800-3831, not read); bit 12 taken as Vergil's [inferred]; the Hells' Devil
  Trigger plays its sounds but not its model's program (5000 / 5001 through +0xa8's vfunc 0x48, not read), and its AI
  doesn't move to the row past its rank (the port's Hells play rank 0 only); the Enigma's and other classes' own
  triggers aren't wired; Heaven or Hell's kill on the bosses' pistol hits goes through the same blow (their own
  handlers aren't each read); a death's bonus to the others' gauges is taken to come at the death (the call into
  FUN_0032bc90 isn't traced).
- **Vergil mode** (`main.c` vergil_mode; GAME_FLOW.md "Vergil mode"): the choice, the skipped scenes, his grading and
  pictures are the game's. Stand-in: his moveset is the Mission 19 partner's (`CPlVergil`, 8 KB) rather than the SE's
  playable `CPlNewVergil` (0x525870-0x540000, about 100 KB: Beowulf and Force Edge, Dark Slayer's tricks, Rapid Slash,
  Judgement Cut and the rest aren't ported); the teleport's ring is about himself; his model is pl001 (the partner's),
  so his costumes' packs (8-10, exported) aren't worn; the shop, the HUD's weapons and the results' picture are
  Dante's; his missions' progress is shared with Dante's; his reactions to blows aren't played; a Vergil boss fight
  hides him (the boss's buffers are the same).
- **Costumes** (`main.c` costume_use_pack, `coat.c` coat_use; GAME_FLOW.md "Costumes"): each costume's own body,
  textures, coat and cloth from its pack, the select, the pictures, the unlocks and the Super costumes' Devil Trigger.
  Left as the port's: the motions and bones are Dante's own (each pack's body is skinned against its own rest pose);
  Devil Trigger keeps pl000's devil bodies (the packs' own, pl010 / pl014 / pl017 / pl025 in GDATA 11-19, aren't
  exported); the costume-dependent effects (`+0x28b1`: V0x26b / V0x8f / V0x215, the 0x161 / 0xdd / 0x3bb sparks) and
  the weapons' other variants (`FUN_001af990` with 1 or 2 for costumes 2-5 and 7) stay the default's; the picture
  changes at once (the game fades it, `FUN_004a2ec0` 2 a frame); the shadow's hulls are Dante's.
- **Boot notice** (`menu.c` menu_boot_notice; GAME_FLOW.md's scene table): the game's dialog style (centred text over
  a 0x404040 box) and order (then Dolby.sfd). Its wording is the port's: the PS2 checks its memory cards here (slot
  228's messages), with nothing for a Memory Stick. The PS2's system-data autoload isn't done (the port's save is one
  file, loaded from the title).
- **Gallery** (`menu.c` gallery_run; docs/GAME_FLOW.md "Gallery"): the game's categories, rules, art and pictures.
  Left as the port's: the heading's cursor bars (model 0's quads 1-3) aren't drawn (their places per row aren't read);
  the description and the viewer's lines are in the port's font, the L / R hints as letters (messages 0x3101 / 0x3102's
  glyphs); a locked picture shows dark.
- **Demo Digest** (`menu.c` digest_run; docs/GAME_FLOW.md "Demo Digest"): the game's entries, rules and art. Left as
  the port's: the title drawn from the font between the arrows (the game's font isn't used), and the bottom line's
  buttons as "X : Confirm  O : Exit" (message 12550's glyphs).
- **Total Ranking** (`menu.c` draw_ranking; docs/GAME_FLOW.md "Total Ranking"): the game's models, rules and offsets.
  Left as the port's: the background stretched across the 16:9 screen and the rest kept as one 4:3 block; its bottom
  line's button (message 12552's glyph) drawn as "O"; Mission Select's Debug Room moved to SELECT so the game's rows
  keep their places.
- **Mission Clear results** (`result.c`, `menu.c` menu_result; docs/GAME_FLOW.md "Mission Clear"): the game's
  counters, table, bonus and screen. Left as the port's: the best rank is kept per difficulty (the game's session holds
  the played mission's; the port's Mission Select has a row per difficulty); in Turbo the clock counts real seconds
  (the PS2's counter in Turbo isn't measured); a blow without an attack record (the port's estimated reach hits) adds
  no style weight; the 4:3 layout's halves are moved apart for the wide screen.
- **Model blends** (`model_blend.h`, traced; docs/CUTSCENES.md): an object's record word at +8 is its draw state, as
  `FUN_00199380` builds its GS registers (ALPHA from the table at 0x58ddf0, the depth write, fog, unlit 0x20 / bit 17,
  vertex alpha 0x10). Left as the port's: the alpha test stays each draw site's threshold, where the game tests an
  opaque object at alpha 1 and a blended one above 0 (16 with bit 20), because the port fades models through their
  material alpha where the game switches them to a blended index (`FUN_001a23d0`), so the opaque test would erase a
  fading model; index 4 (the game's alpha test LEQUAL 0 hides it) and 5-8 draw as alpha blends, on no drawn model;
  the stage keeps its texture-based translucency for index 1 (the SCM's 0x20 / bit 17 are moot: the stage is unlit).
- **Sound**: movies, cutscenes, the missions' music (two stream channels per room from the event scripts; the battle
  track held until a fight and the stage channel dipping under it [inferred]; tracks loop at their ADX loop points) and
  the system bank's effects (menus, orbs; that it's the game's type 0 is inferred). Dante's own bank and his ten weapons' play from his moves'
  events, his footsteps and the crest switches' and seals' sounds the room's own bank (type 8); the event scripts'
  se / se_3d play in the blocks messages.c runs when they're the room's (kind 0), the system's (1) or Dante's (4)
  bank. Enemy type-7 banks play their motion and code events; some calls and track definitions remain pending.
  Enemy sounds are placed as the game's are (the call at 0033eaec): each record's distance curve (+0x1c, the 34 curves
  of FUN_0033d8d0) sets the volume, none under 1 of 100, and the bearing from the view pans it. The listener is the
  camera's eye [inferred: the game's vector at 0x5af840]; the emitter is the enemy's position at the start of its
  update. Sounds played outside an enemy's update (the Gigapede's own paths, Holy Water) stay centred at full volume.
  Not ported: its +30 id shift for ids 20-49 under one game-state flag, and the -0x4b0 it passes for types 7 / 8
  under another.
  Pending sound work includes event-script types 2 and 7, blocks messages.c doesn't keep, other gimmicks,
  sound positioning and distance falloff (FUN_0033d8d0). MUSIC.md. GAME_FLOW.md.
- **Saves** (`savegame.c`, GAME_FLOW.md "Saves"): the PSP's own save screens, by design (a native PSP game uses them in place of the PS2's memory card screen). Stand-in: a mid-mission save loads into that mission's start [inferred]. Progress is written only when the player saves.
- **Status** (pause menu, `menu.c` status_*, GAME_FLOW.md "Pause"): the game's Status index (slot 2637) and its Item
  page on the item shop's screen, with the game's messages and item effects (FUN_00427450 / FUN_00427660 in
  SLUS_213.61). Stand-ins: the list is the held items without the game's paging
  or its own name places (the names sit where the shop's price digits are); Blue and Purple Orbs say "This item is
  used automatically." because the port already counts them when bought; the item-use count the game keeps (+200 /
  +400, likely for the ranking) isn't kept. **Holy Water** is the game's (Dec 2026): FUN_00427660 case 3 calls
  FUN_0021f080(Dante, 0): +0x28b4 = 1, a 40-frame clock at +0x28cc, and on the ground state 0x2b (in the air
  FUN_0021df00 instead). State 0x2b has no action of its own (the action dispatch is keyed by +0x2998): its handler
  FUN_00240d20 only checks the cancels (jump, move, ...), so Dante stands and can act at once; the port leaves him
  as he is. The clock ticks each frame (FUN_002e0930); while it runs the pause menu won't open (FUN_0023cdd0 via
  FUN_002e0c70). At 0: FUN_002e09b0 calls every live enemy's damage handler (vfunc +0xcc) with Dante's attack record
  0x5a6a70 + difficulty × 0x40 (10000 Easy and Normal, 7500, 5000, 2500), and player effect 0x52 (FUN_00331f90 ->
  FUN_00332240) plays V0x36e on his bone 0. Nearly every class's +0xcc hands the record to its damage component
  (FUN_00259d40 -> +0x118; the Doppelganger, Agni & Rudra and the chessmen through their own forwarders), whose
  vfunc +0x18 (FUN_002f22c0) takes damage x the class's parameter block column 7 / 100: Hells and Abyss 25, Enigma 50,
  Blood-goyle 15, Dullahan 20, Arachne 18, Fallen 16, Soul Eater 30, Pawn / Knight / Bishop / Rook 7, Queen / King 4.5,
  Gigapede 12, Jester 20, Agni & Rudra 30, Nevan 20, Beowulf 25, Geryon 20, Vergil 20 / 18 / 10, Doppelganger 25,
  Arkham 30, Vanguard 25, Lady 4, Leviathan 25; at 0 the owner dies, else it gets its hit reaction. Cerberus's +0xcc is
  his own (FUN_002abac0: his table's 25%, the body's pool first, then a third on each head). The port does all of that
  (enemy.c enemy_holy_water and each boss's *_holy_water). Stand-ins: the reaction is the kind's own heavy-hit one (the
  game's picks one of three callbacks by the component's mode); Envy's block isn't identified (25 assumed: anything
  from 15 kills its 400); the stun gauges' share (+8 / +0xc) isn't taken. V0x36e is placed 100 up from his feet and plays its own
  length once (the game holds it until bit 0x52 of 0x1e58e30 ends it, not traced). **Equip** is ported (menu.c status_draw_equip): CUIDStatusWeapon (vtable 0x612910: update 0x4c3bd0, a side's
  set-up 0x4c4870, its names 0x4c4fe0, the EXP text 0x4c5990) loads id6000 (slot 3387) and per side id6003 / id6002
  (3403 guns, 3395 devil arms); it's a view: side 0 the guns, 1 the devil arms (it opens on 0), L1 / R1 change side,
  cross or triangle leave. Shown as the game shows and hides its quads: the rings, R1 DEVIL ARMS / GUNS L1, the style
  (0x5db540) with its level and its EXP bar (colour 0x5db590, filled EXP / 0x594850's 30000 or 99999) and numbers, the
  rows and names of the weapons held. Stand-ins: the game carries two devil arms and two guns and highlights both, the
  port carries all it holds and highlights the one in hand; the port has no gun levels, so the guns show Lv1; the
  constructor's two further MOD objects (+0x30c0) aren't identified and aren't drawn. **Map** and **File** are ported (menu.c map_* / file_*, tools/prepare_map.py / prepare_file.py, MAP.BIN / FILE.BIN). Traced (Dec 2026):
  - The Status manager (FUN_0041b910) loads each page's file by id; FUN_004392b0's table gives the slot (English is
    column 1, the word's high half; gp-relative words at gp 0x620170): index id818 = 2637 with id820 = 2647; Item
    id830 = 2671; Equip id6000 = 3387 (Vergil id6200 = 3422); Map id1908 = 2982 (its frame, the area names 21000+);
    File id870 = 2719 with 2647.
  - Map (CUIDStatusMap, vtable 0x610de0: update 0x489c90, draw 0x48a000; set-up FUN_0048a610), as the port does it:
    the mission's area list 0x5d7970 (four by the mission: 1, 2, 3-13, the rest; FUN_004953b0), an area listed once a
    room of it is visited (its visit word non-zero, FUN_00495040). State 3 (FUN_0048a9f0) picks an area (up / down,
    cross to its rooms), state 4 (FUN_0048aee0) its visited rooms, six shown (FUN_0048bcd0; right / left a page), cross
    toggling the zoom on the room (FUN_004956a0's record from 0x5d7b90: x, y, scale), the stick moving the view 4 a
    frame within 256 (zoomed 320) of the area's centre. The view is scale then the place (map units, from 0x5d79f0).
    An area's rooms are 0x5d7560 (20 each, FUN_00495510), each with a record in 0x5d8d10 (room, visit word, bit, the
    map file's part: MOD 2n with textures 2n + 1; FUN_004955f0); a room is visited when its bit is set in its word
    (FUN_00494fa0; the word is the area), and a room's number is 0x5dac90[room] (name 30000 + number in GDATA 221,
    picture id number + 1000 = GDATA 2840 on). Pieces: the backdrop id 1901 + 0x5d8940[area] (dimmed to 0x404040 while
    the rooms are listed, FUN_0048bf90), the frame (2982), the map file's part 0 (hidden in areas 0, 1, 24 and 25,
    FUN_001a2020), a visited room's MOD in its colour (FUN_0048cb60: Dante's room 0x8040a0c0, selected it pulses
    0x804000c0 + n x 0x100; others 0x80606060, selected 0x80 + n x 0x10101; n = 128 + 32 sin(8 x frames)), the doors'
    markers (part 1: all hidden, then each marker's partner shown and coloured by its bits, FUN_00495950 /
    FUN_004957a0 over 0x5d9c50's doors: 1 0x306060, 2 green, 4 blue, 8 red, 0x10 0x4088a0), the selected room's picture
    (FUN_0048d8a0), the texts (FUN_0048bb00 / FUN_0048bcd0, the game's 640 x 448 frame) and the help (12550 / 12556).
    Stand-ins: the visits are kept for the session (the game's +0x9784 object isn't traced to the save) and only in
    Missions 1-20; FUN_00495de0's alternates by the game's flags (+0x76c bits 0x4000 / 0x10) and area 13's flooded
    door swaps aren't kept, and maps 2200 / 2222 show their first variant (the second in Mission 11); a marker's bit 2
    ("passed", FUN_004950f0) is both rooms visited, bits 4 (shut by enemies) and 0x10 (the door he came in by) aren't
    kept; the map is clipped to the frame's window; the lists are 1.5 times the game's 12-line pitch to be readable,
    and "more" is a "v" (21020 is a glyph); the fades are the game's steps without the backdrop's cross-fade; L2 / R2
    to the other pages aren't ported.
  - File (CUIDStatusFile, 0x60ddf0: update 0x42d6b0) is a section index: six rows (items, enemies, devil arms, guns,
    styles, library; 2719's labels, bars and box), each described by 0x5c1840 (20000-20005). A section is
    CUIDStatusFileSec (0x60ed50: update 0x452ac0) on Dante's file id880 = GDATA 2760 (its screen and its texts): its
    categories (0x5cbbd0[mode][section]; L1 / R1, FUN_00455e80's carousel of three) each with entries of 16 bytes
    (FUN_00456390: name texture and row in the category's name file 0x5c9a20, 256 x 32 strips; icon texture and cell in
    its icon file 0x5c9ab0, 4 x 5 cells of 64 x 51.2; the description id; the page id; the rule), the category's text
    0x5c9990. An entry shows when its rule holds (FUN_00456e90): 0 always; 1 an enemy seen (FUN_00457580: 0x5c9910's
    64 pairs by class, the port's spawns and boss rooms); 0x80nn the session's item bit nn (the port's item states;
    the devil arms' and guns' by the weapons owned); 0x1000 a style's level. The port shows them five a row, three
    rows, the chosen one's name strip and description. Stand-ins: rules 0x40nn (moves bought), 0x2000 (library flags)
    and 2-7 (counts, clears) aren't kept, so those entries show; the seen enemies are kept for the session; the
    carousel is the category's text with "L1 n / m R1"; the icons' grid places and the panel's large icon are the
    port's. Cross on an entry opens its page (+8): a picture (the enemies' 7070-7107, the library's 7119-7132, the
    covers 6027-6037: a MOD and its texture, FILEPAGE.BIN by prepare_file.py) at its MOD's place, over black [the screen
    behind it isn't read]; a move's IPU film (5500-5902, GDATA 3275 on, CUIDStatusFileIpu 0x615740: converted to
    MOVIES/F<id>.MOV) played full screen [the game's panel and its controls aren't read]. The items' pages (500-557, MOT
    model files) aren't ported. Vergil's files (mode 1, ids 6800+) aren't used.
- **Game Over** (`gameover.c`, GAME_FLOW.md "Game Over"): the game's flow, measured on PCSX2, with the game's own art, lettering and places (slot 1708, CUIDGoldOrb's id293), and GameOver.sfd played as End is taken. Stand-ins: the orb's rise (its path and size over the 90 frames) is the port's; whether the game plays the movie a second time (FUN_00359380, by a global at gp-0x54cc) isn't decoded, the port plays it once. Rebirth's burst of light rays is the port's explosion. Gold and Yellow Orb modes are the game's two flows; left as the port's: the mode labels' places on New Game's screen (side by side, centred) and the Yellow Orb row's name in the shop drawn from the font (the row's lettering isn't read).
- **Event mode** (EVENT_SCRIPTS.md "What event mode stops"): Dante's input is off and no blow lands, as in the game; the enemies keep moving. The game also stops its attack shells (task category 4, and 5 when the event's first argument is 1). The port's projectiles aren't held, and category 5 isn't identified.
  `main.c` ~4296, EVENT_SCRIPTS.md.
- **Style meter display** (hud.c draw_rank; docs/HUD.md): the game's own (FUN_0033fee0 / 003406d0): each rank posed by
  id100.pac entry 17's motion, the flash, the fade, and the gauge's bar. Left as the port's: the motion's frame 10 is
  caught as the frame crosses it (the game tests it exactly, which a Turbo step can skip); the display keeps the PS2
  screen's upper-right place at the HUD's scale.
- **Style meter** (style.c, the game's FUN_00340930-FUN_003414e0): ranks, gauge, drain, repetition windows and the drop on a hit are the game's; blows score their attack records' points (+0x24 / +0x28). Stand-ins: a blow with no record (bosses' reach hits) scores 150 / 200 over 300 frames [estimate]; the taunts and evades score the game's (FUN_00340dc0's callers, pl000
  chunk 9 / 11): the taunt 500 at its flag if it began within 900 cm of an enemy, rolls 300 within 300 cm, dashes and
  Sky Star 180 within 300 cm, Wall Hike 180 within 500 cm, Enemy Step 150, and the taunt is 2:0-2:3 by rank; the
  enemy measured is the nearest, not the one FUN_002fbcf0 picks [inferred]; state 34's 500 (0:10, id 0x14e) has no
  move here; their Devil Trigger gains (FUN_002e8a90) aren't given; the HUD's rank sits at its meshes' own place with the sword cut to the gauge [inferred], without the game's pop-in; the mission-end style average (FUN_00340fd0) isn't kept.
- **Enemy health and Dante's damage**: a sword blow does its attack record's damage (`enemy_blow_damage`; 42 light / 84 heavy only
  where it has none) (×1.1, Easy ×2, guns 20%) for every boss [inferred], a bullet its record's 10 (Ebony & Ivory's, 0x5a5a30 +4) against every enemy, kept in fractions of a unit by the Hells and the like; health is each kind's own (its parameter block's +0x2c,
  read as health [inferred]), kept in sixths of the Pride's 250. `enemy.c`, `vergil_boss.c`, `geryon_boss.c`.
- **Hit detection on Dante's moves**: his moves hit with their own attack caps (GDATA 0 chunks 6 / 7, switched on by
  the scripts' ops 0x10-0x1F), against the enemies' own hurt caps where the port has their cap tables (the Pride, Envy,
  the Abyss, the Soul Eater, the Knight, Agni & Rudra, Beowulf, the Arachne: `enemy_hurt_touch`; flag bit 1 read as
  "can be hit" and every one taken as always on [inferred]); the other Hells (on the Pride's scripts but their own
  bones), the Enigma, the Blood-goyle, the Pawn, the Dullahan and the Fallen keep a 48 cm cylinder; the rest of the
  bosses take the move's reach; the attack records' damage (ops 6 / 7, the bank's
  records at 0x5a7240) reaches the ordinary enemies that count health (his attack power, +0x2a18, taken as 1), but
  not the bosses or the enemies with their own health code, and the records' other fields (reaction kind, hit stop)
  aren't applied. Quicksilver and Doppelganger styles aren't compared with the game; the Shotgun's pellets are its
  shell's (FUN_002ee930) at level 0 only (the gun's level isn't carried), with no tracers. MOVESET_RE.md, `combat.c`.
- **The held guard** loops from 24:30's start (frame 10), as the guard state replaying the script would [inferred:
  FUN_00224850 isn't decoded]. `combat.c`.
- **Shadows**: the Jester, Agni & Rudra, the Arachne, Beowulf and Lady cast their own SHW hulls (`gen_enemy_shadows.py`),
  dropped straight down as Dante's are (the light's direction and the volume draw are estimates). Kinds without SHW
  data in their files keep the round shadow, sized by eye [estimates]; props have none. `enemy.c` shadow_radius.
- **Effects**: many particle programs and model effects are motes, glows or `fx_explosion` (Geryon's missiles: their own
  G0x215 / V0xea / V0x36f / V0xfc are decoded, elements and textures read, but their blend needs a PS2 capture, GERYON_SPEC.md; Cerberus's
  are the game's P records now, through pfx.c). NATIVE_FX.md, VANGUARD_EFFECTS.md, CERBERUS_SPEC.md.
- **P effects** (particle programs, `pfx.c`, NATIVE_FX.md "P effects"): fake sprite layers face the camera; the
  sheet's top taken as a sprite's top. Line02 (lines along a C record's curve: the just block's V0x265 rays) is the
  game's now, as are the 0x41 blend (two passes) and the camera's own up; Vergil's deflect effects (V0x32d, and
  V0x377's Line02 in state 0x41) aren't played.
- **The Devil Arms' effects** (`update_arm_fx`, NATIVE_FX.md "Dante's effects"): on their bones' positions, turned by
  the ones the PS2 hangs on a bone (+0x90) ride that bone's whole frame (`arm_frame`, `nfx_move_frame`); those it only
  places keep Dante's yaw; A&R's on the weapon placement's bone, not the weapon object's own frames;
  Nevan's V0x2c1 / V0x38e start on any 6:14 / 6:40 / 6:9 / 6:10 / 6:33 as the window bit turns on, not only in
  action 81 / 82's phases. Nevan's V0x38e dome reads whiter and more solid than the PS2's (analysis/ref/pfx/nevan_ab.png).
  The dome is E1135, a model element with +0x56 set, which the port adds as a glow. In the game, +0x56 calls the model's
  +100 / +0x68 with E+0x1dc / +0x1e0 (3.0, 3.0), apparently a texture scroll, not a blend (`FUN_001f1760`; E2, the white
  18 m sphere, has it too). The model elements' blend is still the port's inference. The reference image isn't in
  this checkout.
- **Royalguard's judgement** (`combat_player_hit_kind`, NATIVE_FX.md): the blow's guard class (+0x3e) is taken
  from its hit kind (knockdown kinds class 1, others 0) [estimate]; the style level is 2; grade 5 (+0x3c82) is unreachable in the
  game's own code (set only after a type-5 block, which needs it); the guarded attacker's reaction (`enemy_guarded`) is ported for the Hells and Beowulf only: Nevan's (+0x13c
  object's +0x10) and the other classes' +0x114 handlers aren't read (Lady's and the Enigma's do nothing); and Release's damage from the gauge (+0x2a1c) aren't carried (the port's blows are in
  units of health).
- **Blade trails** (`fx.c` mtrails): the game's trail models bent through the last 11 weapon frames, type 0 added and types 1 / 2
  alpha-blended (the glow's +0x68 parameters 5 / 5 aren't read); the frames between samples are FUN_00133ab0's (y and z
  blended, the frame rebuilt round z by FUN_00133890). NATIVE_FX.md "Blade trails".
- **Devil Trigger** (`update_devil_fx`): the game's V0xdc / E0x140 / V0x3c, and V0xe9 as it ends, on his hips' frame
  (V0xdc's start by his yaw).
- **Gimmick models**: crest switches and seal boards are their own models (`gimmick_models.c`), and fights seal and
  lock the doors their event scripts do (`room_fight_doors`), and a seal's hand is its own model and motion
  (`prepare_seal_hand.py`). A switch's flames (V0x181) and lit effects (E0xf4, E0x10b) are the game's, from the room's own effect pack (`prepare_room_fx.py`, NFX_ROOM), red, or blue in rooms 202, 212, 226 and 227 (FUN_00306870 picks it by the room as each flame is made, and nothing changes it after: Mission 6's 124 stays red). Inferred for the hand: it
  comes out when Dante is within 250 across the floor, fades in and out over 10 frames, and rests 30 frames between
  reaches. The boards' random shimmer (a wandering texture offset, SLUS_209.64 func_00312a50) is a sine on their
  alpha. Secret Missions and the Bloody Palace hold every door shut in a fight. `main.c`, `gimmicks.py`, `mission6.c`.
- **Hit shapes** (types 2 / 3 / 4 / 6) are read by their use [inferred]. ENEMY_SPECS.md G.

## Enemies

- **Seven Hells**: the Wrath's native V0x54 blast uses the actor origin. The hit volume tests Dante at its feet; friendly fire and the attachment matrix remain pending. ENEMY_AI.md, GAME_FLOW.md.
- **Damned Chessmen**: the shared chess master is ported (docs/CHESS.md), with a live base difficulty clock. Knight 36, Bishop 37
  and Rook 38 use native moves / attacks (docs/CHESS.md); effect attachment matrices, the Bishop's
  global attack gate / wall bounds, the Rook's summon materialization (V1ee and a normal spawn), and some fixed
  rank-zero movement parameters remain approximations. The difficulty clock uses the base rate and omits retries. `enemy.c`, GAME_FLOW.md (Missions 14, 18).
- **The Damned Queen and King** (EST 39 / 40, `queen.c`, `king.c`, `royal.c`, `royal.inc`; docs/CHESS_ROYALS_SPEC.md):
  their logic is the decode's, on chess.c's master (commands 20 / 30, the King-death cascade), but: rooms built before the collision flags were exported use the old floor probe for the charge's wall stop; extended stun shakes and some motion and attack sounds are pending; the King's +0x3c4 is taken as the HP before the hit [inferred];
  the port's launch is native kind 3 (light knock) and its heavy / slam kinds 4 / 7 (heavy knock) [inferred]; their
  death uses the default burst pitch and drops orbs at entry. Incoming melee and E&I use their records and receiver profiles; hits without an exported packet use the port's fallback damage.
- **Hell Greeds**: coffins follow their original flight and floor trigger from an estimated release height, with their own V0x1b7; landed, they fly on 60 frames and go (the game's 60-frame model colour change, mode 10, whose colour is a value in memory, is a fade out), with no burst, and a hit doesn't break one (as in the game). The EFM uses its rest pose, and V0x1b7 follows the coffin's place and heading, not its pitch. `greed.inc`.
- **Blood-goyle**: sword damage scaling, projectile hit volume and the simplified bullet emitter. ENEMY_SPECS.md D.
- **Arachne**: its class is ported (ENEMY_SPECS H); stand-ins: the second rig's attack bone is mirrored from the first rig, the wall's normal (the ray back, flattened) and its pose there (turned 90 degrees), 0x6d's
  web-line swing (a leap), 0x6f's speed (8), the web's struggle count (35 [inferred]), its fall when struck on a wall,
  and its web's held effect sits at Dante's middle, not his bone; spiderlings (0x76) and the charge (0x78) never chosen at rank 0.
  `enemy.c` The Arachne, PortJobs.
- **Fallen**: its damage handler, 3 cm per frame ground approach (the height, a 60th of the way to Dante's a frame, is
  FUN_00345d30's; its circle 580 round him isn't ported), and front-hit wing guard are approximations. Rank 1 (his AI
  value 400 or more as he spawns: CDifficult, ENEMY_AI.md "The rank") is ported: the dive (0x21) and the spear throw
  (0x28 / 0x29 → action 0x16) with the spear shell (FALLEN_SPEC.md "The spear throw"). Left: the AI value's per-enemy
  count (+0x90, not traced, so 0) and CDifficult's tier multiplier (its +0xfc inputs come down from the weapons' hit
  virtuals, not traced, so ×1); the spear's stage stop is a ray, V0x3bf sits on bone 9, its frame's axes are
  inferred. `fallen.c`, `enemy.c` (the Fallen glue, `fallen_spears_update`).
- **Dullahan**: the attack choice and shield collision volume are approximations. `dullahan.c`, MISSION10_SPEC.md.
- **Soul Eater**: dodge action 16 uses the port's gun move classification for Dante's state 0x11. DT drain conversion
  (1000 units per rune) is inferred.
  `enemy.c` soul_*.
- **Jester**: all three encounters and his second set run. His throws are taken to end on the floor (+0x4818) [inferred], the second set's room flag is absent, and the bomb stays rigid with estimated tumbling. The hand trap plays its native motion and opacity envelope, the cross and bomb play the game's effects (the bomb's with its P particles); the trap has none of its own, as in the game. Ordinary E&I stun uses the native raw 10 x 1.75. G0x1c8 belongs to a separate player-weapon actor, not his hand (ENEMY_SPECS E). `enemy.c` The Jester, `jester.c`, PortJobs.
- **Agni & Rudra**: the opening (state 64) is ported; Rudra's 60-frame delay reads +0x2ee0 as his place in the pair
  (inference); they wait as statues (ar71 / ar72) where the game starts them in state 1 at y 100 (the cutscene's) and
  wake within 900, when struck or after 600 frames [estimate]. The pedestal climb, the guard and the hops are the game's; stand-ins: a blow's "Dante's +5 is 0-2" (a
  guarded blade counts 2) is taken as always, and its "+5 is 3, +6 his id" (counts 2 in a swing) as never [inferred];
  Dante's recoil from a guarded blow (the hit's +0x34) isn't modelled; a wall's push for the leap (vtable +0x1c0) is
  read as the walls pass moving him over 1 cm since his own move [inferred]; the survivor's moves below each health
  mark (57 / 58) aren't picked (their shots aren't decoded);
  the slam hurting within 300 as record 12 [estimate], its effects at
  the hand's floor point [estimate]. `agni_rudra.c`, `enemy.c` Agni & Rudra, PortJobs.
- **Nevan**: 23's swarm leaves from her formation slots (FUN_003b9c40's wide table, turned toward Dante; the table choice flag +0x1b2 taken as 0 [inferred]) and homes as decoded, its vectors taken in her frame [inferred]; breaking free of the kiss doesn't play her [3] 21 (above); 29 / 38's event 5
  (FUN_003ba660) charges the bats about her (+0x1b7: record 7, 500, not 0's 300, on their next swarm, till
  they come home), as the port now does; Shl03-05's shapes beyond their numbers; the teleport's darkening is a draw colour
  toward black [inferred: the material words' GS meaning], its G0xe / G0x93 100 up from her [estimate: her bone +0x724];
  her speed
  carried between moves isn't confirmed. `nevan_boss.c`.
- **Beowulf**: which of Dante's blows are his kind-4 records (the port's heavy, slam, launch [inferred]); a feather heads
  out from his centre 200 up [inferred]; it is his pack's V0xbe and bursts as V0x142 with sound 0x19 on a touch (em030 [13], bank 33), the floor taken as a touch [inferred: its contact flags 0x30400], its V0xbe following its place and heading, not its pitch. The charge's wall probe uses the port's stage ray. `enemy.c` Beowulf, PortJobs.
- **Lady**: her grapple (0x1d), native hook/skinned cable and its direction (0044b780), and ledge mode (0x1e) are ported;
  her ledges now use the room's authored box collision; FUN_00449120 taken as the ledge nearest Dante; the hop's landing 0x0e plays 0x61's (its slot is
  empty); 0x8f fires one pistol shot [inferred];  what 0x1b / 0x1c fire (a rocket, a
  grenade each [inferred]); 0x5c's motion (its slot is empty: the gun's draw); the room
  clamp (1500 about the middle, for its walls); shots per burst (3; the second gun 1); which record each weapon uses
  [inferred]; her flinches and knock-back gauge. `lady_boss.c`, PortJobs.
- **Cerberus**: the breath's generators and the punch's P58 / P59 take the body's turn, not their bone's (the places are the
  bones') [approximation]. NATIVE_FX.md, CERBERUS_SPEC.md.
- **Vergil**: his effects (0x338, the slashes) play from his pack but follow his bones by position only (no bone
  rotation) [approximation]; air movement now consumes vertical root motion and uses the decoded fixed downward dive/floor pull (VERGIL_SPEC.md); his hit reaction
  is decoded (gauges, flinch windows, the brace), but Dante's blows take estimated amounts from his gauges (Dante's
  attack records aren't decoded); his coat and cord swing as their .clt chains, with Dante's body capsules [inferred];
  his long reaction (motion 111) where the demo takes over. `vergil_boss.c`.
- **Geryon**: gallop count now consumes 40 decoded script windows (GERYON_SPEC.md); its high-contact box is the native record (the contact test inferred); his death's motion (gh19) [inferred]; the missiles' path, timing and height (his own Y, 4bdaf0) are decoded, their hit is attack record 5 (1000, heavy; a 170 sphere 150 over the missile); their effects aren't drawn (the model elements' blend needs a PS2 capture); the shockwave comes from his gauges as decoded, Dante's blows' amounts [estimates]; his caps' record [inferred]; the cart's bone layout [inferred]. `geryon_boss.c`, GERYON_SPEC.md.
- **Doppelganger**: the seven-disc region selector is decoded (550 middle / 600 outer, reverse priority), and so is where he rises when lit (3c4c40); the underground travel is a jump; his coat's
  chain (em031_01.clt) gets Dante's body capsules [inferred]; the crests' lighting is a glow.
  `doppelganger_boss.c`, DOPPELGANGER_SPEC.md.
- **Arkham**: one fight runs both rounds; Vergil joins the second as Dante's partner (Dante's input a frame late, as the
  game) with his own moveset (CPlVergil, pl001: docs/VERGIL_PLAYER.md, `vergil_player.c`); stand-ins there: no enemy
  aims at him (untouchable, no reactions), his blows reach as Dante's do the enemies without hurt caps (a cap activation,
  260 in front) with a light kind, his effects from em035's pack, the DT body's second piece (pl014 [2]) not drawn; Arkham stays where the EST puts him; his body radius 220 [estimate]; Legions drawn
  in their tail chain's settled pose (its settling and 3ed840's states 4 / 5 not shown). The Legions' AI is the game's
  (FUN_003e9cd0, Dec 2026; arkham_boss.c legion_*): 0 hover facing Dante 60 frames (3ebad0), 2 sideways at 3 a frame
  120 frames (3ebf50), 3 the dash at 15 a frame 40 frames or to within 200 (3eabf0 / 3ec230, when over 500 away in 0
  / 2), 4 the lunge (3eb060 / 3ec460: 30 frames, then 20 or 50 degrees up at speed to 15 / 18, falling 0.5 / 0.4 a
  frame more, done back at 110), 9 back up from 200 under the floor at 5.17 a frame (3eb730 / 3ece50, near Dante,
  when a step leaves 500-4500), 10 its death (3ecca0); the next state a third each 0, 2 or 4 (3ea9c0; 4 while fewer
  than 0x5c2200's attackers, else 2); y 110 with the bob +0xefa (5.625 degrees a frame, 30 high) in 0 / 2. Stand-ins:
  Arkham's formation (states 1 / 5, his +0x1ce1 / +0x1ce2 commands, 3ea4f0 / 3d4f60) and the walls' test 3ea3f0 aren't
  ported; a blow kills a Legion (10) where the game's hits knock it back (6-8 by the hit's flags); which lunge
  (+0xf01) is a coin; the attackers are those lunging now (the game counts +0x1cf6); the summon starts each one
  rising from under its place (4e9bd0's own object isn't read); its contact (record 0) lands once a state. side-hit geometry still uses zones instead of moving caps, and capture release uses a damaging rescue hit instead of the native cap flags/held handle. Damage records, Legion radius/count/clock and mouth hold/drain are decoded (ARKHAM_SPEC.md). `arkham_boss.c`, ARKHAM_SPEC.md, PortJobs.
- **Hell Vanguard**: the model's fade out and in round P312 (the game hides and shows it). VANGUARD_EFFECTS.md.

## Missions and rooms

- **Mission 6**: the spike traps' level (125, 131, 610; `needles.c`) by the difficulty, not the value the game reads
  (game +4, +0x10, vfunc +0x1c); the barrier's effect (vfunc +0x114: "no damage" by the walkthrough); 124's switches'
  and wall's places; the pillars' and stair's rise eased (their Hermite keys aren't sampled) and the camera's length
  before 111 rises [estimate]; messages, cameras and demos 15 / 321.
- **Mission 7**: 114's jump pads' arc; 105's hanging ball (CStageSetHang decoded: its drop, 1320-frame clock, 1200 HP and five shell stages, drawn from its own EFM
  model and chain, SET 200's model 3, as Mission 16's 146; stand-ins: its swing a damped pendulum, the switch lit again to restart it [inferred]); 127's door
  into 114 lands on the ground floor; the rooms' STE effects are read only for 144's rain.
- **Mission 9**: 203's light beam runs CStageSetCrystal's layout 0 (crystals drawn from the room's own models, set_models.c; the beam is the game's V0x17d / V0x17e); 205's / 207's bladed
  pillars' 700 damage [estimate] (their blades turn by their models' own motion);
  206's rifle is its stand's own model (STAY 500) with its own glint (static G 100), hidden once Spiral is his; the combat adjudicators (CStageSetCombo, 005, 112, 127, 128, 137, 206, 232, 237, 239) run the game's challenge (set_models.c: the weapon, the style rank, the flames, the hint, the fragment): beaten, the statue goes and V0x230 / V0x22f and sound 0x45 play as FUN_004679a0 starts them; stand-ins are those effects held at joint 0's place (the game puts them on its frame, which motion 1 moves on the hidden model), the wrong weapon's recoil on Dante (not ported), the hint in the port's box once a visit (the game's window doesn't wait for a button), the fragment taken at once (no pickup), and the joints taken as the model's objects [inferred]; 204 / 205 / 207 run group 0 by the walkthrough [inferred].
- **Mission 11**: the wagon ride's camera moves (ops 0x7c / 0x7d), clock and lights, the truck's enemy part, and the track's chaining (three baked copies) are the port's (GAME_FLOW); 214's slide blocks (CStageSetSlide decoded: damage x zure a hit at 10 cm a frame; a blow's damage its record's,
  stone boxes, don't stop Dante). `wagon.c`,
  `mission11.c`.
- **Mission 12**: Mission Clear handling of start 1 [approximation]. `mission12.c`.
- **Mission 13**: 216's wagon is a flat deck the size of its set's box (10 × 5 m) while the track turns past it; the ride ends on 239's wagon, standing at the station with a deck of its own, at start 2 (the script's start 3 is out on the line; its arrival isn't run); 201's bridge
  turns as Mission 10's (item 50 from 217, EVE area 2; area 3 toggles it; the same 45-degree rigid turn and deck);
  Quicksilver is given 30 frames after Geryon, as the script does, without demo 34.
- **Mission 14**: the adjudicator is the game's (Beowulf and style rank C; the stand-ins above). Hell's
  Highway uses its original trigger areas and panel boxes. Panel travel is linear, and panels that open after the
  same fight rise together.
- **Mission 15**: 212's portal is struck from the walkway and takes 120 frames to rearm [estimate]. The Devilsprout
  Lift uses the room's platform and door heights with the port's elevator speed. `mission15.c`.
- **Mission 16**: the hanging spheres are the sets' own EFM models and take the blow's own damage, push, sounds and
  effects (spheres.c); stand-ins: the chain is straight (the game's rope, FUN_002eb830, isn't run), a lowered ball
  falls at 1 cm a frame squared [estimate], 109's balls touch within 430 cm [estimate], a switch takes one strike (not
  the crest switch's charge), and the mass and down time aren't changed by difficulty. The High-fly Zone uses the port's jump-pad arcs
  with a wider airborne trigger at the first pod. Lady (above).
- **Mission 17**: 128's God-cubes move by their models' motions and carry Dante as Secret Mission 12's blocks do
  (`blocks.c`): their top collision stays flat as they tilt; their sides are the game's solid hit box (turned with
  the block whole), Dante taken as three spheres of his radius [port's shape].
- **Mission 18**: the gates (GATE sets) are their own models, the shut ones showing only their dark backing and the open ones the view of where they lead; they're entered as doors (a box 400 across, 800 high), their lens is baked on the front (the model has it behind its backing) [inferred] and its `uv` animation and CStageSetGate's code aren't decoded. The bingo board's rule is CStageSetBingo's and its model is drawn lit (objects 2-10 the cells' lights, 11-22 the links', shown as FUN_004ed560 / 004ed490 show them); stand-ins: they light at once, without the board's 30- and 60-frame steps and sound 0x8d, and the cells' lights sit behind the gems' faces, not seen against a PS2 capture; all of 401's chessmen (EST 35-40) have their own logic.
- **Mission 19**: 405's mirrors run (mission19.c) with a green glow for their effect (E0x2e0's model texture isn't decoded) and tint, a blow's own damage (its record's) and the port's heavy hit for the throw. The return mirrors use trigger boxes and glows. The hourglass runs from EventTbl19's own blocks (its timer has no HUD in the game; the turn, groups 1 then 0, op 42's removals, the white flash and the skip's group 2 as the game plays them); left: each part turns as one piece (the frame's rings and the sphere's inner hoops have their own bones), a set's motion starts without a blend, op 52 [78] (a wait on evt+0x78c's object) isn't run, and V0x3a5 is started at the script's (0, 0) with z 0 (not seen in the shots). `mission19.c`, PortJobs.
- **Mission 20**: see MISSION20_SPEC.md.
- **Mission 20's ending street** (`credits_fight.c`, docs/CREDITS_FIGHT.md): the kill counter's place on the PSP screen is matched to the PCSX2 capture, not converted from the PS2's screen units; every death in the street counts once (the PS2 counted 121 for 100 spawns, not decoded). Lady the ally (`lady_boss.c` ally modes 0x2f-0x33): her shots fly at her target and only it takes them (the game's bullet hits any enemy on team 1), their damage from her attack records (80 a bullet, 0x5cbc40; 1500 the rocket) given as that many of Dante's hits; her target is the nearest enemy (FUN_0044c8b0's cone test isn't ported); her rocket counter (+0x4838) fills 5 a bullet up to 100 and the rocket takes 50 (FUN_004497f0 / 0044cc40), every shot taken as in her sight (FUN_00359b40, which picks 5 or 1, isn't ported) [inferred]; 0x85's three shots and the rocket's frame are estimates; enemies don't attack her (the Seven Hells' AI targets the player, game+0xc, and nothing in it refers to her) and she isn't counted by the spawn script's alive gates [inferred]. The staff roll: a page's full alpha 0x40 is drawn as opaque [inferred: the model's alpha doubled]; the pages are the disc's pictures cut to 256 colours (tools/prepare_staffroll.py) and drawn 4:3 in the middle of the screen as the PCSX2 capture shows them; each loads from the memory stick when its slot frees (a short read on the PSP). The ending: op 7e [3] / [4] are taken as stopping and resuming Dante's and the enemies' updates [inferred]; EST ops 10 / 11 and what sets the ending flag (game+10) aren't decoded (the port's flag is Mission 20's room 012); the music is the room's BGM table's (the credits' track isn't checked: the capture has no sound). The look: the fog's colour is LIG2's (checked in PCSX2), but its near 0 / far 4100 is fitted to PCSX2's measured fog [estimate]; the stage is drawn 3.5x the port's usual brightness, measured against PCSX2 at the same camera (why the PS2 draws it brighter isn't decoded) [estimate].
- **Secret Missions**: 600's goal [inferred]; 605's 60 s limit [estimate]; 608's wagons (CStageSetTruckEnemy's in-stop-out run and sounds
  decoded; the event op's arguments for 608 aren't found: eight wagons, 2.5 m/s, a 10 s stop [estimates]; shots stop
  at the walls shots don't pass, as the game's stage test sorts them (the cart's cage lets them through); in a
  PPSSPP run (Dec 2026) no riders were seen on the stopped wagon and the cart's shots didn't reach them: not looked
  into);
  611's blocks' start when he enters is the port's. `secret_missions.c`, GAME_FLOW.md.
- **Bloody Palace** (`bloody_palace.c`, docs/BLOODY_PALACE.md): ordinary EST encounters use the Normal column;
  Palace's native attack-slot budget = floor/1000+1 is applied to the shared scheduler; separate boss AI retains its own scheduling. Portals use the original V965/V967/V964
    water/lightning/fire effects through the existing partial native-effect runtime. The portal legend is debug-only. Startup
  smoke now expires rather than looping and uses alpha blending; sprite tiles use inset clamped linear sampling
  (remaining GS blend/particle rendering differences are approximate). Arrival
  green/white orbs use their decoded positions and recovery values, but mote visuals, simplified falling and
  collection within 120 cm; Lady's extra defeat pickups are omitted. The transient Level label uses a widened substitute serif font; native position, fade and slide timing are restored. Arena camera
  initialization starts its collision sweep at Dante's head: the default safe point lies beneath the raised arena.
  The boss rooms' entrance, trigger and defeat cameras are EventTbl21's (messages.c); the trigger bits are set where
  the bosses' code sets them (the Gigapede's death, the brothers' climb, the Jester's 0x79 rise), but the Jester's
  bits 1 / 2 (FUN_005371a0, a hit during his moves 0x14 / 0x15) aren't: the port's Jester doesn't have the game's
  moves, so 448's / 449's trigger 1 / 2 cameras (and Missions 12 / 17's) don't play. Boss behaviors retain their
  documented story-mode stand-ins.
  Boss exits 433 / 436 / 448 / 449 show their warp (set 200: V487 and its sounds); the others (seals) keep the item
  glow; unmapped EST enemy classes retain
  the shared enemy mapper's fallback (including some rare ordinary-floor sets and the unported chess pieces).
  Best floor uses the port's BP_BEST.TXT sidecar and a selected-row menu label, not the PS2 memory-card/ranking UI.
  The task's requested kill-time countdown is omitted: EventTbl21 and PCSX2 show no survival timer in this PS2 mode.
- **Rooms data**: 137's floor heights from doors and starts [inferred]; gimmicks not converted simply appear in the
  script's order [inferred]; a box over 102's platform for the ride up. `gen_rooms.py`.

## Models and motions picked by reading, not by code

- Which motion is which for the Arachne (anCNN), Beowulf (bwNN), Lady (ldCNN), the Blood-goyle, the Jester: read from
  their root paths and lengths [inferred] where their scripts don't name them. `prepare_skinned_model.py`.
- Arkham's origin height over the floor [inferred]; the Legion in its rest pose. `arkham_boss.c`.
- Item 6 is the Yellow Orb; style slot 2 Dark Slayer; some shop bits set in code [inferred]. SHOP.md.
