# The Fallen (CEm011): Mission 15's new enemy

All addresses are in the PS2 SE executable (`SLUS_213.61`). Object offsets are byte offsets from the object base.
**Decoded** means read from code or tables; **inferred** means interpretation; **approximation** means the port
does something simpler. A line that doesn't say is decoded. Values are quoted at **AI rank 0**.

## 1. Class and pack

- EST spawn id **29** → class **11** (byte table `0x599690`) → pack 6 → **GDATA 122, em011.pac**. The factory
  `2acf40` case 0xb calls `341890`: a pool of 6 (`0x6a2530`), objects of 0x13c0 bytes built by `3414f0`
  (vtable `0x606db0`).
- Update `349670` (vtable +0xc): 0 set-up `342630`, 1 alive `342770`, 2 gone. The alive frame runs the AI
  (`vfunc+0x2ec` = `342ea0`) and the action (`vfunc+0x300` = `3449a0`).
- em011.pac: [0] 4 textures; [1] the body, 43 bones; [2] its cloth (`em011_000.clt`: the two wings, bones 24-26 and
  28-42); [3]-[6] motions (PACs; script ids 0xx-3xx); [7] the motion scripts (the player format: 4 banks);
  [8] effects. No weapon model: the spear is an effect.

## 2. The AI (state `+0x139a`, sub-step `+0x139b`; `342ea0`)

The mode byte `+0x4d4`: **0** in the air, **1** down on the ground (set by action 0x1a), **2** rising (action 0xe;
after 120 frames it's 0 again). `342da0` puts Dante's distance in a band `+0x134c`: 300, 500, 700, 800, 900.

| State | Action (`+0x1394`) | Script | What it is |
| --- | --- | --- | --- |
| 0xe | 0x1e (EST variant 0) | 2:0, motion 200 | Appearing (the set-up's first state) |
| 0x16 | | | Think: 0x17 in the air, 0x1a on the ground |
| 0x17 | 0 | 0:0, motion 1 | The hover |
| 0x1a | 3 | 0:0 | On the ground |
| 0x18, 0x19, 0x1b-0x1d | 0x17-0x1b | 1:1-1:4 | Reactions (101-104) |
| 0x1e | 0x1a | 1:5, motion 104 | Down to the ground: mode 1, effect 0x33f |
| 0x1f | 0xe | 0:5, motion 304 | Rising: mode 2, then 0 |
| 0x20 | 0xf | 3:1, motion 301 | Turns 0x71c, attack record 0 on frame 33 (caps 8 frames): the spear thrust |
| 0x22 / 0x23 | 0x11 / 0x12 | 3:2, motion 303 | Records 2, 2, 5 on frames 25, 60, 90 (caps 34, 29 and 20 frames) |
| 0x24 | 8 → 0x13 | 3:2 | The same, after action 8 |
| 0x27 | 0x15 | 3:4, motion 308 | 13 frames turning 0x100 a frame, then a dash from 20 a frame slowing by 1; record 4 on frame 35 |
| 0x21 (rank 1) | 0x10 | 3:3, motion 307 | The dive (`346ca0`): at the end of the motion playing, from 50 a frame slowing by 2 toward 100 above Dante's feet (or forward and down if he's over 60° off); record 1 from frame 0 (caps 10-13, 10 frames) |
| 0x28 (rank 1) | 0xc → 0x16 | | Up 200 from where he is (`346710`), then the spear throw |
| 0x29 (rank 1) | 0xb → 0x16 | | To 200 over Dante (`3465d0`), then the spear throw |
| 0x14, 0x15 | 0x1f | 2:1, motion 202 | Death |

**The hover** (action 0, `344cc0`): a point 320 from Dante, 0x3000 + rand(0x1000) (67.5-90°) off his facing,
alternating sides; he moves a 30th of the way a frame (capped at 10), rises a 30th and sinks a 1000th of the height
difference (the PS2's y points down), pauses 5 frames at the point, and turns 0x400 a frame toward Dante. A bob:
+0x1348 turns 256 units a frame and y moves sin × 2 a frame.

**The attack scheduler** (sub-object `+0x130`, the class Vergil's uses; config `0x5c3280`):
- Lists by mode and distance band (`0x5c31f0`: 300, 400, 600, 800, 900, 1200). Rank 0: in the air (list 0,
  `0x5c2f90`...): **0x27 80, 0x20 20** (75/25 from 800, 70/30 from 900, 60/40 from 1200); on the ground
  (list 1, `0x5c30b0`...): **0x22 57, 0x23 21, 0x24 22**. Rank 1 (an AI value of 400 or more, `0x619a38`; the
  config `0x5c3280` holds per mode {rank 0, rank 1} at `0x619a20` / `0x619a28` / `0x619a30`): in the air **0x21 50,
  0x20 50** (`0x5c3020`), on the ground **0x28 33, 0x29 33, 0x23 33, 0x24 34** (`0x5c31b0`), in every band.
  `FUN_0032b7b0` adds the weights until they pass rand × 99, so the ground list's 0x24 is never picked.
- The gauge (`+0x18`, `0x5c3230`): {300, 15, 15}, {700, 30, 10}, {1500, 1, 0.5}; full at 100 (`0x5c32a0`).
- `3442c0`: when the gauge is full, the enemy manager (`+0x840` of the scene) has to grant the turn, and rests 3.0
  after.

## 3. In the port (`psp/testroom/fallen.c`, its glue at the end of `enemy.c`)

Sections 1-2 at rank 0, with the model and motions from em011 (`tools/prepare_skinned_model.py`, "faBNN" = script
id B*100+NN). Approximations:
The hover point follows Dante's yaw. The gauge uses the distance columns only: 15 a frame within 300, 10 within
700, 0.5 within 1500, else 0.167. The Fallen reserve an attack slot from the same manager as the Hells (`003442c0`).
- **Damage taken** (the class's damage handler isn't decoded): in the air, hits from the front land on the closed
  wings and do nothing; 8 of them (a heavy counts 2) bring him down (state 0x1e). On the ground, or from behind, he
  takes the hit. After 600 frames on the ground he rises (0x1f). The health parameter is 1300 (`0x5c32a0+0x2c`).
- **His attacks:** the thrust, lunge and slashes use four radius-40 spheres at 80, 160, 240 and 320 along bone 9
  (caps 10–13, `0x5af870` / `0x5af8b0`), with their script windows and damage records (`0x5c2dd0`, 0x40 each: damage
  +4, kind +0x18, reaction +0x1c; 500 and up is heavy): 0 900, 1 1200 (kind 2, 500), 2 500, 3 300 (kind 1, 200),
  4 700 (kind 2), 5 800 (kind 3), 6 1500 (kind 5, 1000).
- **His rank** (2026-12-11): his AI value is the port's CDifficult value (kept in `chess.c` since the chessmen, from
  the same table) as he spawns; 400 or more is rank 1, with the dive and the spear throw below.

### The spear throw (action 0x16, `00347610`; ported 2026-12-11)

- Who throws: states 0x28 and 0x29, from the rank-1 ground list. First action 0xc (200 straight up) or 0xb (200 over
  Dante, his place taken as it starts): a 30th of the way a frame, turning 0x400 a frame, until within 100. Neither
  plays a script, so the motion he had (on the ground, 002) goes on. Then action 0x16; when it ends, think.
- Step 0: a 112-frame wait (+0x1368 = 112; `FUN_00348950(this, 1)` first), turning 0x400 a frame toward Dante
  (`FUN_003441f0`). Then script 3:6 (motion 311, looped; 312 after it).
- Step 2 (the next frame): the spear (CEm011Shl00, `FUN_0045a1c0`) starts 100 in front of him along his facing and
  250 up, and flies at 50 a frame toward a point 10 further along his facing and lower by a value from Dante's
  ground distance (`+0x150`): under 100, 20; under 300, 16; under 500, 12; under 700, 8; else 4. So it's thrown
  down along his facing, steeper the closer Dante is.
- Step 3: 1 frame; step 4: 54 frames; then script 3:7 (312) and effect 0x3bf (`FUN_00208590(3, 0x3bf)`) on the
  frame at +0x684 (mode 3), and after 8 more frames and the script's end, vfunc +0x304 with 0x20.
- When: only the rank-1 lists (an AI value of 400 or more, `0x619a38`) hold it. The AI value is `FUN_0032b370`: +0x14,
  plus (when +0x8c is set) the count at +0x90 times a rate, clamped to 1199. +0x14 is CDifficult's value as he's made
  (ENEMY_AI.md "The rank"): Mission 15 starts at 320 on Normal (cap 470, 0.0008 a frame, so it reaches 400 after
  100,000 frames at the slowest), 460 on Hard; on Easy (0.0004) it can pass 400 too, slowly.
- **The spear** (CEm011Shl00, vtable `0x60eec0`, update `0045a330`; set up by `0045a1c0`: its start, its way × 50):
  - Collider (`FUN_002942e0`): caps `0x5cc3b0` = (kind 4, shape 0), (kind 1, shape 0), (kind 1, shape 1); shapes
    `0x5cc3c0`: 0 a sphere of radius 30, 1 radius 300; records the Fallen's (`0x5c2dd0`). Step 0 turns on caps 0 and 1
    with **record 3 (300, kind 1, reaction 200)**; the burst turns on cap 2 with **record 6 (1500, kind 5, reaction
    1000)**.
  - Step 0: faces its way; V400 on its frame (built from its way and (0, 1, 0), `FUN_00133890`), mode 3.
  - Step 1: flies at 50 a frame until it's 2000 from where it started or its collider touches something (+0x20c +8
    & 0x30000); then V0x368 where it is and sound 0x24 (the Fallen's bank: `FUN_00359da0`'s third argument is the EST
    id, 0x1d = 29), 30 frames.
  - Step 2: 30 frames; its collider off. Step 3: V0x367 where it is, 32 frames; then cap 2 on, sound 0x27, 20 frames
    (V400 and V0x368 are killed 30 frames into step 3). Step 4: gone.
- **In the port** (`fallen.c` states 0x21 / 0x28 / 0x29, `enemy.c` `fallen_spears_update`): all of the above. Approximations:
  the stage stop is a ray along each frame's flight (cap 0 against the room's walls), and the hit on Dante a sphere
  of 30 (300 for the burst) against his capsule; V0x3bf is placed at bone 9 (the matrix at +0x684 isn't traced); the
  spear's frame takes its way as its z axis [inferred]. The dive's "end of the motion playing" is the port's
  motion-done flag, which a looping motion keeps once it has looped. The AI value's count (+0x90) isn't traced, so it
  adds nothing.
- Checked in PPSSPP (2026-12-11, Mission 15 room 222 on Normal, `aivalue 450`, `fallenfall 900`): in the air the
  Fallen dive (0x21) and thrust; grounded, one rose (0x28) and threw, the spear's effects played round Dante and its
  burst took 1500. At the mission's own 320 they keep to 0x20, 0x22 and 0x27.
- **Walls:** he doesn't pass through them; the appearing motion plays where the EST puts him.
- The cloth wings are rigid.

## 4. Checked in PPSSPP (2026-11-14)

Room 222, Mission 15: the two Fallen appear at 521 and 1794 frames, hover round Dante, lunge and throw (both land),
take turns; struck from the front they drop to the ground after 8 hits, take damage there and rise again. Not
compared with the PS2 yet.
