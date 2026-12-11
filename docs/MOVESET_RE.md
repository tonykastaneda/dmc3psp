# Dante moveset reverse engineering (Phase 0)

Goal: an authoritative motion -> move map for Dante's whole arsenal, taken from
the game's own code and data instead of reading moves off root motion and poses
by eye. This document records what is known so far and what is next.

## Ground movement

Implemented in `psp/testroom/player.c` (`locomotion_step`).

- **Stick reference** (`FUN_00254670`): `player+0x28e4` is recomputed from the
  camera (target - eye) every frame, so the stick always means its on-screen
  direction. The latched case (`player+0x28e8`, set by `FUN_00254990`) is only
  armed from `FUN_0021f500` on area entry; it releases at neutral or when the
  stick moves more than 0xaab (15 degrees).
- **Tilt** (`FUN_002e2f20`, `player+0x4a3a`): under 53 neutral, 53-112 walk,
  113 and up run. The test room assumes a 0-127 tilt scale; the scale itself
  wasn't confirmed from the pad code.
- **Table** (`player+0x2830`, Dante at `0x5a85c0`, per 60 fps frame): walk 3.5,
  run 8.5, turn 0x800 angle units, start turn 8 frames, run acceleration 6
  frames, full tilt held 4 frames before running. The second row (`player+0x28a7`)
  raises run to 11.0755. Devil Trigger sets `+0x28a7` (read on the PS2 in PCSX2: 0 running normally and after a
  swing, 1 in Devil Trigger, where he runs 12.18 cm a frame, 11.0755 x 1.1); the port runs row 1's speed in Devil
  Trigger (`PLAYER_DT_RUN_SPEED`). `tools/ref_compare.py` scripts `run`, `swingrun`, `dtrun`.
- **States**: `FUN_00221ba0` start (walk toward the direction held on entry,
  turning evenly over 8 frames, motion 2-01), `FUN_00221d20` move (motion 2-01,
  then 2-02 or 2-51 if `player+0x28a0`), `FUN_002217a0` idle (2-00, long idle 2-03).
- **Lock-on**: these handlers don't read R1, but `FUN_002436e0` (every frame, from
  `FUN_00240830`) does: with R1 held it calls `FUN_00243a60`, which picks the current
  gun or Ebony & Ivory (`+0x3ba1`), and sets `+0x28a6`. Back in neutral `FUN_0021d280`
  then enters the gun stance (`FUN_0021dba0`, states 10, 12, 13) instead of the
  states above. See "Gun stance" below.
- **Lean** (`FUN_00221d20`): `player+0x28ec`, copied to the model's rotation Z (`+0x88`) every frame by
  `FUN_0021fe30`: 10 degrees into the turn still to make once it's 5 or more (scaled under that, none under 1),
  moving 0.25 degrees a frame; any state change clears it. Ported (`Player.lean`, `sceGumRotateZ`).
- **Edges** (`FUN_0021fe30` -> `FUN_0021f470`): on the ground he's pushed 10 cm down each frame and
  `FUN_00242200(-20)` looks for floor; none within 30 cm below and he falls (`FUN_0021df00` column 4: state 9,
  no speed, 1.5 cm/frame^2, motion 2:0x24). The port decides it after the frame's wall pushes (`player_settle`).
- **Landing** (`FUN_00242200`, before the step in every air state): falling, and y + vy within 10 cm of the
  floor, he's put on it without that frame's carry.
- **Jump press**: the press frame only sets state 4 up; the turn to the stick (5 frames, `FUN_002e3010`) and the
  crouch follow, and the rise starts 8 frames after the press (PCSX2, every jump capture).
- **Comparison lag**: on the PS2 a press changes the state the frame after the key nearly always (now and then
  two, from PCSX2's keyboard path); `PS2_INPUT_LAG=1 tools/ref_compare.py` compares from the press. At that lag
  the run, stop, turnaround, jumps, Air Hike and air drift match to the centimetre; combat's scripted moves start a
  frame late (the dash moves 10 frames after the press, 9 on the PS2).
- **Blends** (`FUN_00221ba0`, `FUN_00221d20`): the start goes into 2-01 over 3 frames, walk to run into 2-02 over 5.
  The stop's caller wasn't found (FUN_0021d280 is entered with 0, 5, 9 or 10 elsewhere); the port blends 10.
- **Idle** (`FUN_0021d280`, `FUN_002217a0`): in a fight (the stage's battle object, +0x20) the equipped melee
  weapon's ready idle, script 3+w:0; out of one, 0:0, and after 600 frames of it the long idle 2-03. The run's hold
  before running is 4 frames in both rows of the table (the word after each row).
- **Landing** (`FUN_0021ddb0`): 0:31 (2-04 from 52) after a takeoff with the stick at rest, else 0:32 (2-05 from 52).
- **Bank-0 scripts**: indices past 0x1d replay base motions from a frame: the falls 0:36 / 0:37 (2-04 / 2-05 from
  50), Air Hike's rise 0:38 / 0:39 (2-04 / 2-05 from 7), the wall kick 0:40 (2-09 from 7), Enemy Step 0:33 (2-17).
- **Not ported**: 2-51, Nevan's ready idle (s26-00 isn't packed), Swordmaster's 13:6. The
  stop transition and its blend length weren't traced; the test room stops at
  once and blends over 10 frames. Its camera follow (rate and angle limit) is
  its own tuning, not taken from the game's camera code.

## Measured on the real game

`tools/pcsx2_ref.py` drives a private PCSX2 with PINE memory access; `tools/ref_compare.py`
runs one input script on it and on the port. Real-game addresses: player 0x17E0A40 (+0x50
position, +0x84 yaw, +0x2AD4 health, +0x3C6C style, +0x3C74 style level, +0x24C6 motion,
+0x2848 state); camera eye 0xEC6F60, aim 0xEC6F70. Numbers per 60 fps frame:

- **Jump, Air Hike, Enemy Step**: real states, from the table at 0x5a85c0 (row * 0xb4 +
  column * 0x24): see "HD Collection" below. A tapped jump is 7 frames grounded, then 35.5
  cm losing 2.5 a frame for 10 frames, then 3.0 losing 1.5; peak 247 cm.
- **Lock-on + cross**: forward is the running jump's motion (0:5), back the backflip (0:9), both
  on the jump's arc; left and right are the rolls (0:7, 0:8). These are relative to his facing.
- **Camera**: eye 255 cm above him on a slack 470 cm leash (240 to 565 seen), never swinging
  behind him by itself. Aim 140 cm up, leading by 14 frames of travel (120 cm at a run).
- **Matches already**: run 8.5, walk start 3.5, turn 0x800, melee root motion, strafe 3.5, dash
  21.33 then 3.64, roll speeds.
- **Effect look**: a spiked flash and lingering smoke per shot with no visible bullet, a pale
  fan behind the blade, a streak behind a dash, no landing dust.

## The PS2 as the reference (2026-11-05)

The PS2 itself is now the reference: the harness PCSX2 (`build/refemu`) runs a 100% US save on card slot 2
(`memcards/full100.ps2`). `tools/ps2_style_state.py` makes one savestate per style, melee weapon and gun through
the game's own Customize screens (writing the style byte doesn't switch the moveset). The save's previous owner
had swapped the buttons (Triangle/Circle, Cross/Square): every state has the default table written at
`0x6C37DA`. `tools/ref_compare.py` holds the street's enemies by their class vtables (`tools/ps2_enemies.py`):
one stands where the port puts its dummy, the rest far away (an enemy overhead still turns a jump into an Enemy
Step). Dante's facing is the u16 at `+0x90`. The PS2's zone camera can't be moved, so scripts run where it
looks the right way ("open" and, for R1, "behind"; the port copies it with spot / faceyaw / camyaw / camlock).
`tools/ps2_score.py` compares every script: **98 of 146** match frame for frame (05:00); **138 of 162** on 2026-11-14 18:40 with PS2_INPUT_LAG=1, the standing port dummy and the scorer's dip fix. The rest: the Beowulf saves' drift, the street runs (ramp, trace sampling), Air Trick's rise (the parked enemy's lock point), a jump pressed with the stick on the same frame (the PS2 drops it: `w_aa`), `melee_hit` (the PS2 enemy hits back), Royalguard's strafe between blocks. Re-captured 19:10: ``w_d``, ``fxdash``, ``d_l`` pass (bad old captures); ``w_r`` / ``w_l`` repeat: the port runs 27 degrees off the PS2's heading (yaw -2.58 against -2.11 in ``w_r``): the PS2's zone camera turns during the run and the port's test camera is locked (``camlock 1``), so the stick maps differently and he meets a different wall; not a collision difference.

**Momentum check (2026-11-15)**: `tools/momentum.py` runs every move from every situation he can start it in,
on both games, and scores the motion frame by frame, not only where he ends up. The 46 moves are each melee
weapon tapped and mashed, each gun tapped and held, the Trickster dash, Royalguard, and the Swordmaster and
Gunslinger moves per weapon. The 9 situations are standing, running, run then let go, a run's first frames,
standing jump, running jump, running jump with the stick let go, steering sideways, and on landing. On top of
those there are 40 stick-only scripts (taps of 2 to 30 frames, reversals, sidesteps, jump drift). Each script
is scored on:
- speed, vertical speed and position along the path;
- facing;
- the frame movement starts, the frame he stops and the frames in the air;
- the combat motions in order.

Scoring filters out the PS2's 10 cm ground dips and its zone camera. Recordings where the PS2's run-up went
wrong are marked "suspect" so they aren't counted against the port. **229 of 418** were within the limits
first; **305 of 418** after the fixes:
- a move whose motion ends in the air falls with the PS2's `FUN_0021df00` (0:36, no drift, landing stop);
- Helm Breaker plays its motion to the end on the ground;
- Shotgun Gunslinger's 19:0 / 19:1 test their input pattern from 60 frames on, and 19:1 ends 50 cm over the floor
  only while falling;
- the Swordmaster air moves (16:7/8, 15:x, 17:6, 4:11) fall at -1.5 with their stop speeds;
- Artemis's held charge stays in its stance;
- Royalguard's air block landing goes on into a ground block while R1 is held;
- a held Square skips the tap of a charge move.

What's still off:
- steering and sidesteps: the PS2's zone camera turns while he runs;
- running jumps into air moves (vy and travel);
- Swordmaster Cerberus's first 27 cm step;
- the Trickster dash chain, by about 3 frames (within the input lag).

The worst are listed first in `analysis/ref/momentum/report.md`.

Taken from the PS2's code since (the guesses they replaced in brackets):
- Trickster's dash script by style level, table 0x5911d0 (dash count); no pending press while the dash's gate
  only buffers; left and right lock-on dashes (swapped).
- Scripts start counting the frame after a move begins, and their waits and the motion's end are seen a frame after the
  frame they name (measured with PS2_INPUT_LAG=1: root motion from the next frame, gates and ends a frame later).
- Helm Breaker, `FUN_00264b90`: vy and gravity from the config (`pl000` chunk 11, `player+0x2844`) +0x60.. (a
  1800 cm/s slam). Aerial Rave `FUN_00268270..`, Agni & Rudra 5:17 `FUN_002737d0`, Nevan 6:15/6:34
  `FUN_00276ac0` (6:34 hovers until its flag), Rain Storm `FUN_0026b8b0`, Beowulf's dive kick `FUN_00267d20`
  (45 deg at 45, aimed 40-75 deg at a target), Air Trick's lock point (145 over the target's feet).
- Royalguard's air block keeps the jump's arc. A tapped charge swing plays whole, then its own follow-on.
- Twosome Time by the R1 sector (`FUN_0026b0d0`, table 0x595550) and back to the stance at 13 frames.

Differences that are the test, not the port: Air Hike's peak in `a_hike` (a frame of keyboard jitter on the
steepest part of the fall; at other timings it matches within 2-11 cm), the combo's sideways 29 cm on the PS2
(a push by an object), `run` ending on a ramp (the PS2's camera is a degree or two off 122).
Still open: the Aerial Rave mash takes a 4th hit, Gunslinger's 18:x travel (84 against 73), Cerberus 4:3 with
lock back (the PS2 doesn't move; blocked?), jump pressed with the stick on the same frame (the PS2 drops it).

## HD Collection (a maxed save)

The Steam `dmc3.exe` with the user's save (`tools/hd_ref.py`, `hd_trace.py`, `hd_video.py`). It
runs **Turbo**: speeds 1.2x, accelerations 1.44x. All numbers here are normalised. Its state ids
are the PS2's dispatch numbers (`FUN_002213e0`).

- **Jump** (state 5, then 6, `FUN_002224a0`): CROSS still held at takeoff uses row 1 (54.75,
  losing 4.75; peak about 400 cm), and a release in its first 5 frames adds a -10 frame. Below 18.5
  cm/frame the loss is 1.5; 14 frames later it's the row's late value and the carry fades by 0.95.
- **Air Hike** (state 7, `FUN_00222700`): one per airtime, hangs 7 frames, then row 2 (28) or
  row 3 (34) if still held. The stick picks its direction. Rebellion, Agni & Rudra and Beowulf
  have it. Nevan doesn't (measured); Cerberus doesn't by the code, not measured.
- **Enemy Step** (state 33, `FUN_00228950`): any jump press with an enemy in reach comes first and
  refills everything. Rows 6, 7. Its reach and cooldown (config +0x2dc) are estimates in the port.
- **Sky Star** (state 23): one per airtime. Root motion to the script's flag, then 10 cm/frame
  losing 0.38 and falling from rest at 0.95. Air Hike can cancel it from gate 8 (frame 24) on; Air Hike
  can be cancelled into Sky Star at once.
- **Air Trick**: after the warp, state 9: 4 forward losing 0.07, 8 up losing 1.
- **Wall Hike** (state 31): stick into the wall. Ends with row 10 away from the wall.
- **Rebellion**: Stinger (FUN_00264fe0) dashes 3:15 for config +0x1c / +0x28 frames (8 / 16) over +0x20 / +0x2c cm (200 /
  560), stopping within +0x34 = 130 cm of the target, then 3:16 (level 1) or 3:42 (level 2); PCSX2-checked. Held High
  Time goes to 3:13, 30 up losing 1.35. Shredder runs a fixed 60 frames.
- **Aerial Rave**: sinks at 1.17 + 0.14 a frame, restarted by each strike.
- **Guns**: Ebony & Ivory in the air 8:32, 11 up, losing 1.25, and each press after 13 frames 5.5 up
  more. Shotgun in the air 9:39, 13 up. Artemis fires on release: 4 frames of 10:3, then 10:4. Spiral
  11:7 / 11:8, Kalina Ann 12:7 / 12:8 and 22:2 for 139 frames.
- **Royalguard**: 24:0 for 70 frames, 24:30 while held, 24:31 on release. Air 24:5.
- **Devil Trigger** runs him 1.1x as fast.
- **Turbo**: one step every 60th of a second with a delta of 1.2. The air states step the same way in the port, so arcs match frame for frame at either speed and at 30 or 60 FPS (`tools/hd_score.py`).
- **Wall Hike** checks four rays at +100 to +250 cm within a 25 degree limit. On the ground it stays a dash at every real wall tried, despite a ground branch in the code (+0xe0, 30 degrees); why is unknown.
  In the air FUN_0024b510 case 2 tries that straight one first (+0xe8, 25 degrees), then the run along the wall
  (`FUN_0024c280`, +0xec 75 degrees, read over PINE; then `FUN_0024c570`'s four rays 75-300 cm along it): he turns
  along the wall the side the stick leans (+0x3c6d 0 / 1, 23:7 / 23:9 on their root), `FUN_0024c880` checks the wall
  beside him each frame, then 23:8 / 23:10 and 12 frames in row 10 straight away from the wall (PCSX2 at the street's
  wall: the climb identical frame for frame, the kick on the same frame). Straight up, the same check ahead ends the
  climb at the wall's top. Each kick spawns E235 (`FUN_002fd0c0`). Bank 0's motions past 0x13 (2-36 to 2-40 among
  them) aren't packed; 2-16 stands in.
- **Port**: START opens a debug menu: game speed (Turbo is the default in play; test scenes run at normal
  speed), dummies 0 to 4, stand or attack, animation viewer. Attacking dummies are a stand-in, not the real AI,
  with one coming in at a time. Dante's reactions follow FUN_002e8d20 by the attack record's kind: flinches (1:0 / 1:15 / 1:1,
  heavy 1:2 / 1:3) with their cancel gates, knockdown (1:4 / 1:5, getting up 1:7 / 1:9, quick recovery 1:6), the pop
  (1:13 / 1:14), the hang (kind 7), and death in real play (docs/MOVESET.md). Low health changes none of his moves: the
  locomotion handlers (FUN_002217a0, FUN_00221d20, FUN_00221ba0) don't read +0x2ad4. Not ported: hit stop (Dante's
  attack hit records, chunk 7, aren't decoded; the enemy's comes from the record's +0x2c). Measured: Dante's time step
  (+0x10) stays 1.0 through a Stinger that thrusts into the enemy (PCSX2, `PS2_EXTRA=0x10,4`), so the stop is the enemy's
  alone (if the thrust hit: the trace doesn't show the enemy), which the port already matches.
- **Keyboard**: K cross, L circle, J square, I triangle, WASD stick, Space R1, E melee, Q gun, N Devil
  Trigger, M Start, Right Shift taunt. The pause menu holds Save Data; never send it blind keys.

- **Quicksilver**: R1 + CIR toggles it; turning on plays 25:0 for about 50 frames, turning off nothing. The
  world goes to a pale negative with Dante dark, and enemies all but stop. **Doppelganger**: R1 + CIR too,
  turning on plays 0:58. **Devil Trigger**: L3 (key N), turning on plays 0:50.

**Not matched yet**: the gauges those use, and what the Doppelganger's shadow does; ground Ebony & Ivory's length (real 17 frames unlocked,
13 locked; the port is always 13); the shotgun's 10 frame draw 9:4; recoil of Spiral (68 cm, port 29) and
Kalina Ann; Gunslinger's 18:0 / 18:4 pick; Cerberus 4:26's travel (86 cm, port 31); Beowulf's air kick
7:12 runs longer than the real 24 frames; the Royalguard back move 24:10 / 24:11; Nevan's third strum 6:8. Air Hike's seal is red with Rebellion, orange with
Agni & Rudra, white with Beowulf; Sky Star's is always red.

## Weapon motions

Each weapon pack has a PAC of MOTs (headers 0x30 / 0x40 for few bones). A placement record's
first byte picks the motion. The grip bone carries all six channels the other way round from
Dante's: 3-5 position in his model space in cm, 6-8 rotation; bones with only 3-5 rotate as
usual. They run on Dante's timeline, hanging from his bone 0. Agni & Rudra's two swords are
bones 1 and 2 of one model with records at +0 and +0x30 of the entry, like Ebony & Ivory.

## Devil Trigger

**Air Raid** (Nevan's Devil Trigger flight) is player states 0x25-0x28: `FUN_0022a840` take-off, `FUN_0022a890`
hovering (motions 6:53 still, 6:57 moving), `FUN_0022adf0` lock-on flight (6:54-56 by direction), `FUN_0022af70` the
end (6:59, then the fall), entered from `FUN_0021d280` with 6:52 when `+0x28ae` and `+0x28a9` are both 1. No
gravity and no climb: the height he took off at, kept at least 5 cm above the floor below (`+0x2924`, from
`FUN_00242410`), rising 1 cm a frame where it comes up under him. The stick moves him from the movement table, as on
the ground (`FUN_0022aae0`). Command rows 82 / 83 (condition 9, "flying") give its attacks, actions 95 and 96
(`FUN_00277d70`, `FUN_00278100`). What sets `+0x28a9` wasn't found; the port starts it with a jump in the air
(Nevan, in Devil Trigger) and ends it with another jump or Devil Trigger ending. Its attacks aren't ported.

pl005-009 are bodies on Dante's 24-bone skeleton, one per melee weapon (order inferred from
the names, and not compared with the real game: it isn't unlocked in Mission 2).
`player+0x28A0` is the flag. Their extra MODs (wings) aren't used yet.

## Coat (CCnsChain, FUN_0022f270)

`psp/testroom/coat.c` ports the update, once per 60 fps frame, parents first: predict
position + velocity; aim the bone's Y at the parent; blend with the authored pose by
Stiffness (0.25 toward the pose); push out of six body capsules (list 0x5949d0, shapes
0x5948b0), which stops sideways velocity; add gravity; hold the length (LimitLength,
on by default) while the spring (0.02) acts on the stretch; clamp to MaxSpeed; damp by
0.99 (`FUN_0022f1d0`). Wind is zero in pl000_02.clt and not ported. The root's parent
hangs from bone 3 (the upper spine, y=135). That wasn't traced in the code: it comes from the geometry and reference images of the game. The coat's back then meets the jacket hem at 136 and its hem stops at the ankle. On the pelvis (y=116) it sits 19 cm too low, leaving his waist bare and dragging the hem to the floor.

## Gun stance (lock-on)

R1 held, or `+0x3c60` frames after a shot, keeps `+0x28a6` set. Movement is state 12
`FUN_00223c30` (start) and 13 `FUN_002243e0`: the movement table's walk speed (3.5
cm/frame) along `+0x28dc`, which turns at most 0x800 a frame toward the stick, while
the facing turns to the target at config +0xc0 (24 degrees a frame). No target: the
aim is the current facing. `FUN_00223e80` picks the row, travel against the aim, and
`FUN_00222e00` plays it from the tables (0x594420 E&I, 0x5944d0 shotgun, 0x594580
Artemis, 0x594630 Spiral, 0x5946e0 Kalina Ann): column 6 is the idle, 2 the level aim,
3 the level shot, 1 / 5 aiming up / down (blended by `+0x2430`, not ported). Legs
blend over 10 frames on a new row.

`+0x299f` counts shots in a row: odd ones play the shot from frame 0 and end at 13,
even ones from 15 and end at 28 (the two guns). The first shot at a target waits for
the turn, at least 10 frames from outside the stance. A press fires again 7 frames
after a shot. A neutral-stick shot without R1 finds a target and holds the stance 50
frames (`FUN_00246d40`).

## All weapons in the test room

`tools/moveset_phases.py` turns the action handlers into phase lists: play a
script, wait for a trigger (motion end, `player+0x24d5` flag, floor, mash, charge
release, timer), go on. `tools/gen_combat_data.py` generates the moves from it and
`psp/testroom/combat.c` runs them. The autotest's self-tests run every generated
action to its end and feed every neutral command's button through the walker.

Known to differ from the game (each one is still to do):

- **Weapon models**: all drawn from the placement tables. Cerberus's second MOD isn't.
- **Guns**: the player has separate upper and lower body states (`player+0x2848` /
  `+0x284a`). `FUN_0021e620` with param_4 = 1 changes only the upper one, so Ebony &
  Ivory and the shotgun fire over walking legs: shot tables 0x594420 / 0x5944d0,
  row = travel against the aim (`FUN_00223e80`), column 6 without lock-on and 3 with
  it, script layer 1 the arms and layer 0 the legs. Spiral, Kalina Ann and Artemis
  request whole-body motions. E&I's shell lives one frame: an instant hit toward the
  lock-on point, or 2000 cm ahead (shotgun 1000, Spiral 1500). Not in: aim pitch
  columns, the gun-stance walk after a shot (`player+0x3c60`), charged shot types,
  damage, and Artemis' and Kalina Ann's real shells (their speeds are estimates).
  The Shotgun's shell (`FUN_002ee930`) throws 6 / 8 / 10 pellets by level (0x5a2348): one straight to 2000 cm
  along the aim, the rest on a ring round that point (a random start angle, evenly spaced, each 250-500 cm out
  across the aim, 500-1000 for shell type 2); the port fires level 0's. Air and
  Gunslinger fire counts are approximate.
- **Hit detection and damage**: his attack caps are GDATA 0's chunk 6 (252 caps of 4 bytes: kind, bone, u16 shape)
  and chunk 7 (the shapes, 0x50 bytes: u32 type, place at +0x10 in the bone's frame, radius at +0x20, or +0x30 for
  type 4), handed to his collider by `FUN_0024fff0` -> `FUN_002942e0`. The scripts' ops 0x10-0x1F (read before as
  "attach effects") switch caps on: n = op - 0xF caps, a u16 duration (0xffff: the script's length), then the caps,
  a u16 each; ops 6 / 7 pick the attack record (the player's table at `0x593af0`). Kind 1 caps (193) are attacks:
  Rebellion's run along a hand bone (9 or 13) 20 / 60 / 100 cm out, radius 30-40. The port tests the caps on each
  frame against the ordinary enemies (`combat.c` caps_update); the attack records aren't applied yet (the light /
  heavy hit stays the port's).
- **Royalguard**: release ignores the gauge (`player+0x3c86` picks among 13
  scripts), and block plays the state's first script without its logic.
- **Nevan**: actions 81 and 82 are simplified (the handler forks on state not
  ported); the charge tiers in action 121 / 122 are a best reading.
- **Agni & Rudra 58-60 and other rows sharing an input**: the first table row wins;
  rows may really be gated by style level or weapon upgrades.
- **Taunt** is SELECT on the real game: 2:0 at D-C, 2:1 at B-A, 2:2 at S-SS, 2:3 at SSS (`FUN_0027e930`, by
  player+0x3d90); 500 style points at its flag if it began within 900 cm of an enemy. Timing of 2:0 matches. Its turn of the facing
  isn't ported.
- **Quicksilver and Doppelganger** (L + up / down, then CIR) are stand-ins, not compared with
  the real game: they're locked in Mission 2. Quicksilver runs the enemy at quarter speed under
  a tint. The shadow is his current pose half a second behind him. Neither uses a gauge.
- **Beowulf 120**, action 96 and sounds are not in. Effects are hand-built from the game's sheets (`psp/testroom/fx.c`), not its scripts. Air-move velocities pair a config offset
  with the next float, which fits the values read but wasn't traced per move.
- **Controls**: the PSP has no L2 / R2, so L cycles melee weapons and L + square
  guns. This mapping is the test room's own.

## Executable (SLUS_213.61, DMC3 Special Edition)

- Analysed with the repo-local Ghidra project (`tools/run_ghidra.ps1
  -Addresses 'hex',...` decompiles functions into
  `analysis/ghidra/export/decompiled/`). Quote addresses in PowerShell:
  `2e3150` unquoted is parsed as a number (Infinity).
- `tools/se_vtables.py` finds RTTI type_info and vtables. GCC 2.9x layout:
  type_info = {name ptr, base type_info}; vtable = [type_info][this-offset]
  [methods...]; three vtables per class (offsets 0, -64, -160).

### Classes found (SE addresses)

| Class | Weapon | type_info | first vtable |
|---|---|---|---|
| CPlDante | Dante's action logic | 0x5f34f8 | 0x602650 |
| CPlWpSword | Rebellion | 0x5f3910 | 0x603460 |
| CPlWpNunchaku | Cerberus | 0x5f5e70 | 0x606380 |
| CPlWp2Sword | Agni & Rudra | 0x5f39f0 | 0x603720 |
| CPlWpGuitar | Nevan | 0x5f5b10 | 0x605e80 |
| CPlWpFight | Beowulf | 0x5f89f0 | 0x608fa0 |
| CPlWpGun | Ebony & Ivory | 0x5f3950 | 0x6035c0 |
| CPlWpShotGun | Shotgun | 0x5f3ef0 | 0x603d80 |
| CPlWpLaser | Artemis | 0x5f9fe0 | 0x60afe0 |
| CPlWpRifle | Spiral | 0x5f9f80 | 0x60ae80 |
| CPlWpLadyGun | Kalina Ann | 0x5f3a30 | 0x603880 |

`CPl000Shl00..10` (decomp names) are *shells* (projectiles), not move handlers.

### Idle root motion (ported 2026-11-14: skeleton.c / main.c)

The idle state (`FUN_002217a0`) moves Dante by the idle motion's root step every frame (`FUN_002e2d70(p, 3)`: XZ against
his facing). Rebellion's idle has none; Beowulf's sways him along his facing (PS2: 12.6 cm forward before a press, then
forward or back after a move), the port's idle applies no root. That is the 9 Beowulf scorecard fails (`beo_*`): their
moves match once the sway is taken off.

### Motion blending (ported 2026-11-14)

`FUN_002500d0`'s last two arguments are the blend mode and frames for the script's first motion (`FUN_00254e80` stores
them at +0x4e / +0x50; `FUN_00255420` falls back to the script's op-1 bytes 2 / 3 when they're 0xff, and mode 0 forces 0
frames). Of Dante's requests (0x246000-0x2ea700) 443 pass (0, 0): a hard cut; hit reactions pass mode 1 with 0 frames, also
a cut. Blends: Combo I 3:3 from `FUN_002645b0` 5 frames, High Time 3:11 3, Prop 13:19 3, Shredder 13:12 / 13:13 3, Nevan's
strums 6:5-6:10 / 6:33 10, Kalina Ann 21:0 10, taunts 2:0-2:3 5, Cerberus 14:2-14:6 5, Beowulf 7:x 3 or by charge phase,
1:14 3. The port fades every move start over 6 frames (`FADE_SECONDS`). Several scripts get different blends by the
handler's branch (Beowulf 7:24 / 7:25 / 7:27-7:29, 17:0 / 17:1 / 17:8 / 17:9, 19:0, 20:3, 6:4, 6:23, 3:32), so porting it
means following each handler, not a table by script.
### Motion request

`FUN_002500d0(float blend, this, bank, index, p5, p6, p7)`:
stores the motion id as `bank << 8 | index` at `this+0x24c4/0x24c6`, starts
it on both motion layers (`FUN_00254e80` on `this + 0x4170/0x4240 +
layer*0x1a0`), and copies a per-motion property word from
`0x593af0[character(this+0x46)][bank][index]` to `this+0x48b4`.
`FUN_002506b0(this)` is its stop/blend-out counterpart.

`tools/extract_motion_calls.py` lists every call:
`analysis/moveset/motion_calls.csv` -- 614 requests in 223 functions, 586 with
constant (bank, index). Callers by region: 0x21d000-0x22c000 generic player
(94), 0x246000-0x2ea700 Dante (282), 0x323000-0x325000 (16),
0x52a000-0x532000 SE-added code, likely Vergil (67).

### Motion slots are script driven

`FUN_0024fb90` sets up the two motion layers per weapon slot with
`FUN_00254d60(slot, script_file, layer, mode 0, motion_list, ...)`, where
`script_file = FUN_001aef10(0x6c3810, 0, character, 5)` -- **chunk 5 of the
character archive** -- and layer is 1 for `+0x4240`, 0 for `+0x4170`.

Script file (`tools/motion_scripts.py` disassembles it;
output in `analysis/moveset/motion_scripts.{csv,json}` and
`motion_files.csv`):

- Header `u16[3]` = offsets of the *script* part (0x6), the *motion
  definition* part (0xd740) and an unused third (0xffff). Each part starts
  `u16 4, u16 0xffff`, then a table of 34 u16 bank offsets (ends at 0xffff,
  counted by `FUN_002557f0`).
- `FUN_002557b0`: script = `t + t[bank]` then `+ sub[index]` -- the
  `(bank, index)` passed to `FUN_002500d0` addresses a script, not a motion.
  Dante has 769 scripts in 34 banks; unused entries share one dummy script.
- Interpreter `FUN_00254f10` runs a *segment* up to op 0, which is a
  **wait**: `00 xx u16 frame u8 flags xx` (`FUN_00255790`). The per-frame
  update `FUN_00255160` resumes the script once the motion passes `frame`
  (0x7fff = motion end); flags bit 0 = hold. So a script is a frame
  timeline (Combo I-1 has 12 segments). Op sizes:
  `01` play motion def, 8 bytes `01 loop b2 b3 grp sub s16 start_frame`
  (0x7fff = take from motion); `02 xx s16` jump back (loop);
  `03/04` +5 bytes copied to slot+0x5d / +0x62 (window 0 / window 1, see
  below); `05 xx` clears them; `06/07 n`,
  `08 xx` effect-manager calls; `10..1f layer xx u16 id + n*u16` attach
  `n = op-0xf` effects; `20 layer mask xx`, `24 layer s16` kill effects;
  `21 xx`, `22` (6 bytes), `23 xx`. All 769 scripts decode with no unknown
  opcode.
- Motion definition (`FUN_002558a0`, table part 2 indexed by `grp, sub`):
  `u8 n, pad, n x {u8 layer, u8 loop, u8 rootflag, u8 ?, u16 motion_id}`
  then `u8 n_events, pad` and timed events (`30-33`: 6 bytes, `34-39`:
  8 bytes, u16 frame at +4) -- sounds (`FUN_0033e820/ed90/ee10/ef00`) and
  effects, fired by `FUN_00255d30` when the frame is reached.
- `motion_id = file * 100 + index` into the 34-entry motion PAC table at
  `player+0x243c` (bounds checked; out of range plays nothing).

### Bank -> motion file -> GDATA (solved)

Filled by `FUN_00280110` / `FUN_0025bb00` with
`FUN_001aefc0(0x6c3810, 1, character * 0x22 + file)`; for Dante file *f*
is **GDATA slot 20 + f** (motion counts match for every file). Script bank
*b* plays motions from file *b* (bank 32 also uses file 1):

| file / bank | GDATA | contents |
|---|---|---|
| 0-2 | 20-22 (= archive chunks 2-4) | base movement |
| 3+w | 23-32 | weapon *w* moveset: 0 Rebellion, 1 Cerberus, 2 Agni & Rudra, 3 Nevan, 4 Beowulf, 5 Ebony & Ivory, 6 Shotgun, 7 Artemis, 8 Spiral, 9 Kalina Ann |
| 13-17 | 33-37 | Swordmaster extras, melee weapons 0-4 (loaded when style 0) |
| 18-22 | 38-42 | Gunslinger extras, guns 5-9 (style 1) |
| 23-26 | 43-46 | Trickster, Royalguard, Quicksilver, Doppelganger |
| 27-33 | 47-53 | other (27-31 single motions; 32/33 not yet identified) |

Weapon ids come from the five equipped bytes at `player+0x3d4f`; style is
`player+0x3c6c`. Bank 0 indices 30-42 (the earlier "empty" mystery) are
scripts that reuse base motions (e.g. 0:30 plays base motion 12).
Shotgun scripts reference file 9 indices 40-47, but GDATA 29 holds only 40
motions -- dead references in the shipped data.

### Script windows -> attack state and cancel gates (solved)

`FUN_00250a00` copies the layer-1 windows into the player every time the
script changes them (read with `FUN_00255af0(slot, window, i)`):

- Window 0 byte 0 -> `+0x24d1` (bit 0 read by `FUN_00274c70`; 0x80 / 0x40
  toggle through each attack). Byte 1 -> `+0x24d2` (low 6 bits: weapon
  placement state, read by the weapon objects, e.g. `FUN_002954b0`) and
  `+0x24ed` (bit 0x80: **attack active** -- Combo I-1 sets it frames 10-17,
  matching the hand-tuned hit at 12). Byte 2 -> `+0x24d3` (0x20: call
  `FUN_002e21a0(n)`, 0x10: `FUN_001acdf0(n)`, 0x40 -> `+0x24f1`; layer 0's
  0x80 -> `+0x24ce`). Byte 3 -> `+0x24d4`, byte 4 -> `+0x24d5` (one-shot;
  read by ~94 action handlers, values 1/2 select move variants).
- Window 1 = five commands for the 16 **cancel gates** at `+0x24dd[n]`:
  `0x3n` -> 1 (buffer), `0x2n` -> 0 (closed), `0x1n` -> 2 (open).

### Command table (solved: format; input bytes still open)

`FUN_002458f0` walks `player+0x2838`, which `FUN_0025bb00` sets to
**0x5a8e90** for Dante in game (142 commands; 0x5aa4f0 is a one-entry stub
set by `FUN_00280110`). `tools/command_table.py` dumps it to
`analysis/moveset/command_table.csv`. A command fires when its posture
(`[0x10]`: ground / air / both) matches, the weapon (`[0xb]`) and style
(`[0xd]`, for type 3) are current, and its conditions pass
(`FUN_0024bc40`: `0x80000000|n` = gate *n* open, bit 0x800000 = optional;
`0x40000000|id` = current action is *id*, i.e. a follow-up). On success
`player+0x2998` = action id `[2]` and `FUN_0021e620(player, 0x11, ...)`
enters the attack state. Types: 0 melee (gate 0), 1 gun (gate 10),
2 directional melee (gate 4), 3 style move (gate 4 / 7). Flags 0x100 =
usable from neutral, 0x200 = usable as a cancel.

So Dante's combo/cancel logic is data: scripts open gates on frames, and
commands name the gate and preceding action they need.

### Inputs (solved)

`FUN_002532d0` runs every frame: it tests the 58 input patterns at
**0x5950e0** (`{s16 steps, s16 precondition, s16 reset, s16 0, u32
steps}`) against per-pattern history at `player+0x3e9c` and sets bit *i*
of `player+0x4a40` on a match. Preconditions (`FUN_00254080`): 1 = R1
(lock-on) held, 2 = not in state 0x18, 3 = Artemis equipped. Steps are 10
bytes `{u16 kind, u16 button, u16 a, u16 b, u16 timeout}`
(`FUN_00253650`): kind 1 = button pressed / released / held (0x8000 /
0x4000 / 0x2000); kind 2 = stick sector `a & 0xf0` relative to facing
(0x10 forward, 0x40 back) or to the target (0x80 / 0x20, 0x90 / 0x30
need a target); kind 4 = hold *b* frames (charge, 0x4000 = on release);
kind 8 = more than *b* presses with gaps of at most *a* frames (mash).
Buttons are PS2 pad bits (0x10 TRI, 0x20 CIR, 0x40 X, 0x80 SQ, 0x08 R1)
remapped through the button config (`FUN_001ae900(0x6c37d0, bit)`).
The forward/back orientation is fixed by data: the Stinger scripts
(three phases) belong to the 0x10 command.

A command's `[8]` picks its input (`FUN_0024b1d0`): bit 0 = pattern
`[9]`, bit 1 = pattern from `0x594bc8[character][9][player+0x3d90]`
(mash variants). With no pattern, types 0 / 1 / 3 fire on a plain TRI /
SQ / CIR press (`FUN_00245f10`). `tools/command_table.py` writes the
decoded text to `command_table.csv` and `input_patterns.csv`.

### Action -> handler -> scripts (solved for 135 of 142 commands)

`FUN_002625d0` is a compare chain on `player+0x2998` that `jal`s one
handler per action; Ghidra does not decompile it, so
`tools/action_dispatch.py` emulates it (146 actions ->
`analysis/moveset/action_dispatch.json`). Each handler requests its
scripts with constant `(bank, index)` (`motion_calls.csv`).
`tools/moveset.py` joins everything into **docs/MOVESET.md**. Trickster
actions 180-183 are not dispatched there: `FUN_00245f10` sends them to
dedicated player states (0x17 / 0x18 / ...). Gun actions 134, 160, 170
request their motions indirectly.

## Trickster (actions 180-183)

`FUN_00245f10` turns the style rows (game style 2) into player states, not
actions; each state clears the current action (player+0x2998 = 0), so the
next command needs only its cancel flag (0x200) and gates. Dashes in a row
are counted at player+0x3c75 (< 1 / 2 / 3 by style level, cleared by
`FUN_0021f500` in neutral).

| action | state | handler | scripts |
|---|---|---|---|
| 180 dash (CIR, ground) | 0x16 | `FUN_00225c90` | table 0x5911d0 `{0,1,2,3, 24,25,26,27}`: fwd / back / left / right; the second dash on uses 24-27, and a fwd dash right after a fwd dash uses 23:17 |
| 181 Sky Star (CIR, air) | 0x17 | `FUN_002261b0` | 23:11 (580 cm); aims at the target within 10 deg |
| 182 Air Trick (R1 + fwd(target) + CIR) | 0x18 | `FUN_00226550` | 23:15 ground / 23:16 air, then a 10-frame warp to the lock-on point (stops 120 cm short, at most 500 cm across / up / down; config +0x290..0x29c), then a fall (0:4 / 0:5 / 0:9) |
| 183 Wall Hike (CIR into a wall; extra check 2) | via `FUN_0021e360` | `FUN_00227fb0` | wall ahead (player+0x3c6d = 2): 23:5 (462 cm up) -> 23:6; wall at the side (0 / 1): 23:7 / 23:9 -> 23:8 / 23:10 |

Dash direction (`FUN_00254180`): neutral or R1 released -> fwd, facing the
stick; with R1 held the stick picks a 45 deg sector against the facing.
Root motion: 23:0 +Z, 23:1 -Z, 23:2 +X, 23:3 -X, all 400 cm.

## Royalguard

Release is in the command table (190-197: R1 + fwd + CIR, scripts 24:15-17
ground, 24:18-20 air). The block itself is a player state: handlers
`FUN_00224850` (24:0, 24:1, 24:10, 24:11, 24:30, 24:31), `FUN_00224db0`
(24:2, 24:3, 24:6-8, 24:11, 24:12, 24:31-35) and `FUN_00225a00` (24:4,
24:9, 24:14). Not decoded yet.

## Open questions (next steps, in order)

1. **Gate meanings.** Gates 0 (melee), 1 (Combo II pause: opens at frame
   29 of Combo I-1), 4 (directional / style), 7 (mash follow-ups), 8
   (Trickster), 10 (guns) are clear from the commands that need them;
   5, 6, 9, 15 still need naming (15 looks like "free to move").
2. Royalguard block states (above), Air Hike, and the indirect gun handlers.
3. Chunk 6 / 7 are his caps (above); the attack records (`0x593af0`) aren't read.
4. Identify motion files 27-33 (likely Devil Trigger / special states).
5. The Air Trick lock-on point (player+0x3c40) and side Wall Hike (needs
   the wall's side, player+0x3c6d).

## Corrections already known

- Rebellion, Swordmaster-Rebellion and Trickster in the test room now come
  from the data above (psp/testroom/combat.c, generated
  psp/testroom/combat_data.h). Royalguard block and Air Hike still play
  stand-in motions.
- Rebellion assignments the old test room had wrong: rb-10 is Helm Breaker
  (air TRI, action 6), not High Time; High Time (R1 + back + TRI, action
  10) is rb-11; rb-17/18/19 are Round Trip (charge TRI, action 13), not
  Prop / Dance Macabre; rb-29 is action 12. Swordmaster Rebellion moves
  live in GDATA 33 (s33-): Prop 13:19 -> Shredder 13:12/13, Aerial Rave
  13:7-10. Real Trickster / Royalguard motions are GDATA 43 / 44.

## The gp register and the defence profiles

The executable's `.reginfo` section (the last of its 8 sections) gives **gp = 0x620170**, so Ghidra's `iGpffffXXXX`
globals are at 0x620170 + (0xXXXX - 0x10000): gp-0x7580 (`iGpffff8a80`) holds 0x5a5a30, the shell (bullet) records;
gp-0x757c (`iGpffff8a84`) 0x5a6bb0, the player's defence profiles (0x54 bytes each, copied to +0x2a7c by
`FUN_002e8af0`): eight percentages (100), then two values (+0x20 / +0x24) that change by profile: 33 the normal one
(1), 25 / 20 / 16 a block at style levels 0-2 (6-8), 16 / 13 / 11 the lighter one (9-11, Release's counter), 3 / 2
Devil Trigger's (12-16), 33 the guard break's (17); then max health 6000 and 60 / 60. The damage: player+0x2a20 is
`CDamage` (vtable 0x6056d0, +0xc `FUN_002f0580`), which hands the blow to the damage component at player+0x2a64
(vtable 0x605730, +0x14 `FUN_002f17a0`, +0x18 `FUN_002f22c0`): **damage = the record's +4 x profile[record +1] / 100 x
profile[8 + record +2] / 100 x the attacker's power (+0x68) x the difficulty's factor** (`*0x1d0d73c`: enemy on player
0.5 / 1 / 1.25 / 2 / 4 for difficulties 0-4; player on enemy 2 / 1 / 0.9 / 0.7 / 0.5), taken from HP (+0x2ad0 +4). So
Dante takes 33% of a record's damage normally (profile 1). `FUN_004421f0` (t0: 4 the lighter set; t1: 1 a guard break)
picks the profile for a block (6-8 by style level), the lighter one (9-11), Devil Trigger's by melee weapon (0x61a448:
12-16), a break 0x11 (0x12 in Devil Trigger). The port takes records whole, so its blocks scale by profile / 33
(`combat.c` chip_share). **The port's ordinary hits take records whole too: 3x the PS2's at difficulty 1 (not changed
here).**

## The guarded attacker

When a guard or Release's counter holds, `FUN_002e7f10` / `FUN_00441270` call the attacker's hit sub-object (+0x40)
+0x20 with a code: 0 / 1 a block (on the ground / in the air), 2 / 3 a just block or the counter's clean result, 4 type
5. `FUN_00259dd0` passes it to the object at +0x114's +0x28. The Hells set +0x114 to their shared AI at +0x2bc0
(CComEm000, vtable 0x607b20): `FUN_003681a0` on codes 2 / 3 takes their own blocked record as a hit (`FUN_00368bd0` ->
+0x68), a flinch. Beowulf (CEm030) sets it to his +0x130: `FUN_002df7b0` on codes 2 / 3 while his action is 2-4 takes the
hit, action 8 (`FUN_002df6d0`). Nevan (CEm028, `FUN_003bb540`) calls her +0x13c object's +0x10 [not read]; Lady, the
Enigma and Cerberus's (`0x32a3a0`) do nothing. The rest, by class (the +0x130 sub-object's +0x28 unless noted):
- Agni & Rudra (CEm027), Lady (CEm034), the Enigma (CEm013), Cerberus (CEm025), CEm026 / 031 / 035: `0x32a3a0`, nothing.
- The Fallen (CEm011, `FUN_003493c0`) and CEm012 (`FUN_003d02b0`): codes 2 / 3, unless dying, `FUN_00259f10` -> their
  +0x114 object's +0x3c [not read].
- Blood-goyles (CEm014, `FUN_0039d960`), Soul Eaters (CEm016, `FUN_0049c9a0`), CEm017 / 021 (`FUN_00407bc0`): codes 2 / 3 / 4
  call their +0x358, which only stores the record's +0x2c (+0x438 / +0x468 / +0x3c8); what their AI does with it isn't read.
- Arachnes (CEm010, `FUN_003f5fa0`): drop their web effects; codes 2 / 4 call +0x2f0 (`FUN_003f7690`: +0x3a4d = 1, +0x3430 =
  0) and set +0x3a4e [the state those start isn't read].
- CEm032 (`FUN_003d4800`) calls its +0x13c object's +0x10, as Nevan.
- The Gigapede (CEm023, `FUN_0038da60`) and CEm029 (`FUN_00384d00`): nothing. Also: the guard timer +0x3c8c restarts on every press of the guard (0x243de8) and is 99 while it's up.
