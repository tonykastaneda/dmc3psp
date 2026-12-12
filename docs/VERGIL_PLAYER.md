# Vergil as a player (CPlVergil, pl001): Mission 19's partner

All addresses are in the PS2 SE executable (`SLUS_213.61`). Object offsets are byte offsets from the player object.
**Decoded** means read from code or tables; **inferred** means interpretation. A line that doesn't say is decoded.
The port is `psp/testroom/vergil_player.c` (with `skeleton.c`'s `anim_vergil` and `vergil_boss_draw_partner`), its
data `tools/prepare_vergil_player.py` (generated headers, local).

## 1. The class and how Mission 19 makes him

- `CPlVergil`: vtable `0x6066b0` (four tables: `0x6066b0`, `0x6066d4`, `0x606754`, `0x6067e8`), constructor `2058c0`,
  character byte `+0x46` = 1. The player factory `FUN_00204210` makes him for kind 1. `CPlNewVergil` (kind 3) is the
  SE's playable Vergil, a different class; the boss is `CEm035` (VERGIL_SPEC.md).
- EventTbl19's op 0x7e (`FUN_0025e540`) makes him with `FUN_00204210(1, 1, 1)` (`+0xd4` = `+0xd5` = 1: a partner,
  `FUN_00226f70`), loads Dante's session into him (`FUN_00205b30` -> vfunc +0x160 = `FUN_00321850`) and marks both
  partners (`+0x3c7b`). `FUN_00321850` keeps Dante's health and gauges but sets **Yamato alone** (`+0x3d4f` = 0xe, the
  other four slots 0xff), **style 2** (`+0x3c6c`) at level 0, melee slot 0 and gun slot 2 (as a partner).
- With no second pad he replays Dante's input a frame late (ARKHAM_SPEC.md 1).
- His own code is small (16 functions, about 8 KB, `0x321850`-`0x324fa0`): the set-up `FUN_00321be0` (vfunc +0x164),
  the action dispatch `FUN_00323410` (+0x180), the taunt `FUN_00324bd0` (+0x15c), the models' and chains' updates
  (`FUN_00322cb0`, `FUN_00322ea0`, `FUN_003231e0`), the session copies (`FUN_00321850` / `00321b10`). Everything else
  (walking, running, jumping, the command walker, the attack state, Devil Trigger) is the base `CPlayer` code he shares
  with Dante, run on his data.

## 2. His data (pl001.pac, GDATA 6)

| Chunk | Content |
| --- | --- |
| [1] | Body, 24 bones (Dante's layout); byte-identical to em035 [1] |
| [2]-[4] | Motion files 0-2 (also GDATA 52-54) |
| [5] | Motion scripts (the player format, `tools/motion_scripts.py`): 34 banks |
| [6] / [7] | Caps (208) and their shapes (as Dante's, `gen_dante_caps.py`): kind 1 at 191-206, on bone 0 |
| [11] | The weapons' config (`+0x2844`): +0 9 (the combo's turn frames), +0xbc 10, +0x234 / +0x238 9, +0x554 45, +0x558 45, +0x55c 40, +0x560 75 |
| [12] / [13] | The coat (em035 [3]) and its chains `pl001_02.clt` |

- **Motion files** (`+0x243c`, `FUN_001aefc0(.., 1, 0x22 * 1 + f)` = GDATA 52 + f): 0 the base moves, 1 the reactions,
  2 the taunts, 7 Beowulf's, 31 Yamato's (the weapons' table `0x5943c8`[0xe] = 31). The others are empty. Banks 3-33 of
  his scripts all play file 31, so his "battle idle" (bank 3+w's 0) is file 31's 0 whatever the weapon. In the port
  they're named `vpF-II`; skeleton.c plays them for the base code's requests (Dante's `2-NN` -> his `vp0-NN`).
- **Yamato** (`CPlWpVergilSword`, vtable `0x60ad10`, update `FUN_003d9580`; plwp_vergilsword.pac, GDATA 111: [1] Yamato
  = em035 [25], [4] the scabbard = em035 [28], [8] Yamato's motions 5, 6, 7, 21, 50). Its place by the scripts'
  placement state (`+0x24d2`) is the table at `+0xe4` = **`0x598930`** (two models a record, as Ivory's): 0 / 1
  sheathed on bone 13 (19, -0.5, 11; turned 3.84 about y), 2 in the hand on bone 9 (-7.5, -2, 0), 3 bone 9 playing its
  motion 50, 4-6 its motions 5-7 (4 / 5 on bone 13, 6 on bone 9), 7 / 8 / 10 hidden, 9 bone 13 playing 21; the
  scabbard stays on bone 13. A state's motion starts when the state changes (`+0x24ee` against `+0x24d2`).
- **Attack records**: the characters' table `0x593af0`[1] = `0x5a7500`, a pointer a script bank; bank 31's
  (`0x5a72c0`) records 0-6 are 50, 70, 150, 100, 150, 250, 150.
- **The teleport's ring**: `gp-0x710c` (`0x619064`) = -200; `gp-0x7110` = 50 is the non-partner's.

## 3. His commands (`+0x2838` = `0x5b7160`, walked by `FUN_002458f0`)

| Row | Action | Input | Posture | Gates | Flags |
| --- | --- | --- | --- | --- | --- |
| 0 / 7 | 6 | R1 + toward the target + TRI / SQ | ground | 4 | 0x300 |
| 1 / 8 | 7 | R1 + away from the target + TRI / SQ | ground | 4 | 0x300 |
| 2 / 9 | 1 / 10 | TRI / SQ | ground | 0, 15? | 0x300 |
| 3 / 10 | 2 / 11 | TRI / SQ (category 1) | ground | 0 | 0x200 |
| 4 / 11 | 3 / 12 | TRI / SQ (category 9) | ground | 0 | 0x200 |
| 5 / 12 | 8 | TRI / SQ | air | 0, 15? | 0x300 |
| 6 | 9 | CIR (style 2) | both | 8, 15? | 0x300 |
| 13 / 14 | 13 / 14 | TRI with Beowulf (weapon 4) | ground | 0 | 0x300 / 0x200 |

Beowulf is never his (`FUN_00321850`), so rows 13 / 14 never fire; actions 4 and 5 have no command.

## 4. His actions (`FUN_00323410` on `+0x2998`; each a step counter `+0x284c`)

Every handler starts with `FUN_002e3150(frames, p, 0xe39, 0, 0)`: the way he'll turn (locked on: toward the target,
unless the stick is at rest and the target beyond chunk 9's +0xdc, 500; else the stick's way, or at rest the target's)
over the config's frames, at most 20 degrees a frame (`FUN_002e34a0`). Script requests are `FUN_002500d0(-1, p, bank,
index, -1, mode, frames)`; mode 0 is a cut. `FUN_002506b0` runs the scripts and returns 4 at the motion's end; between
times the handlers move him by the motion's root (`FUN_002e2d70(p, 3)`, or `FUN_002e3c80` by its length). The end is
`FUN_0021d280(p, n)`, back to the base states.

| Action | Handler | Scripts | Effects (CEfcPub id -> V, `FUN_00332240`) |
| --- | --- | --- | --- |
| 1, 10 | `3236b0` | 31:3 | |
| 2, 11 | `323790` | 31:4 | |
| 3, 12 | `323870` | 31:5, at its end 31:8 | 0x4e V0x2fc on bone 0; 0x4b V0x2ff on Yamato with 31:8 (0x4e stopped) |
| 4 | `323a30` | 31:6, then 31:8 | 0x4f V0x2fd, then 0x4b |
| 5 | `323bf0` | 31:7, then 31:8 | 0x50 V0x2fe, then 0x4b |
| 6 | `323db0` | 31:19, 31:20, 31:21 | 0x51 V0x300 on bone 0 and 0x4c V0x32e on Yamato with 31:21 |
| 7 | `323fe0` | 31:6; at its flag (`+0x24d5` = 1) 31:7; at its end 31:8 | 0x4f, 0x50, 0x4b, each stopping the last |
| 8 | `324240` | 31:44 (turn 10 frames); at its flag the flight; landed (`FUN_00242200`) 31:45 | 0x4d (no case: none) |
| 9 | `3245f0` | 31:30; unseen to the ring; 31:30 again facing Dante's way | V0x338 (bank 3) on bone 1 going and, turned half round, arriving |
| 13, 14 | `324930` / `324a80` | 7:3 (blend 3) / 7:4 | |
| the taunt | `324bd0` | 2:0 or 2:1 (a draw), blend 5; its end `FUN_0021d280(p, 10)` | |

- **The air slash (8)**: at 31:44's flag he flies 45 degrees down (+0x554) at 45 a frame (+0x558), or locked on at the
  target from his bone 2, the pitch (`FUN_00131b50` makes the height a distance) held to 40-75 (+0x55c / +0x560):
  `FUN_002e3f50` / `002e3ef0` / `002e3f30` set the speed along his facing (kept in `+0x28de`) and the fall with no
  gravity; `FUN_002e2560` moves him until `FUN_00242200` puts him on the floor.
- **The teleport (9)**: at 31:30's end, a clock of 60 frames (`+0x7e40`) and a direction drawn from 0-360 degrees
  (`+0x7e44`); `FUN_00324d50(50)` takes him at 50 a frame to (-200, 0, 0) turned by Dante's facing plus that direction
  and set at Dante's place (a ring 200 about Dante), hidden (`+0xd6` = 0); there within 50, or the clock out, he faces
  Dante's way and 31:30 plays again.
- The effects' stop bits (`0x1e58e30`) are set as the next part starts or the action ends.
- **Devil Trigger**: the base code's, on his data: 0:50 (his file 0's 50); `+0x28a0` set, his models are the DT
  pack's (`FUN_00321be0` loads them by the weapon; `FUN_00322ea0` / `003231e0` draw and run them). The port draws
  pl014's body ([1], byte-identical to em035 [45], textures [44]).

## 5. In the port

`vergil_player.c` is all of the above at his own data: the command walker (combat.c's, on his 15 rows; style 2,
Yamato), the handlers step by step, his scripts' events (gates, the flag, the placement, the caps and records), the
turn, root motion, the effects (nfx bank 27, em035's pack, whose V ids are these), the teleport and the air slash,
Devil Trigger and the taunt. The base code (`player.c`) walks, runs and jumps him; `skeleton.c` with `anim_vergil`
plays his own motions for it. `vergil_boss_draw_partner` draws his body (or the DT body), the coat and its chains,
and Yamato and the scabbard by the place table, Yamato playing its own motions.

Stand-ins:
- A cap activation is a blow: each enemy in front within the caps' reach (at least 260, combat.c's) takes the script's
  record, as Dante's blows reach the enemies without hurt caps; the blow's kind is light (air in the air) [inferred:
  the records' kinds aren't read for the player's side]. His blows don't score Dante's style.
- His effects come from em035's pack (nfx bank 27): bank 3's V0x2fc-0x300, 0x32e, 0x338 by id. On Yamato's frame they
  ride his right hand at the drawn place.
- No enemy aims at him (he's untouchable); his reactions (file 1) aren't played.
- The DT body's second piece (pl014 [2], its chains pl014_01.clt) isn't drawn.

Checked in PPSSPP (2026-12-12, room 421, `vpact` / scripted pads): the combo 1-2-3 into 31:8, the Square combo, R1
moves 6 and 7, the teleport, the air slash and its landing, the taunt and Devil Trigger play; blows land on Arkham
with records 0-2 (50 / 70 / 150) and 5 (250).
