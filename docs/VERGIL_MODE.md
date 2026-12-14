# Vergil mode: the SE's playable Vergil (CPlNewVergil)

All addresses are in the PS2 SE executable (`SLUS_213.61`). The port is `psp/testroom/new_vergil.c` (on
`vergil_player.c`'s engine), its data `tools/prepare_new_vergil.py` (NVERGIL.BIN and `new_vergil_data.h`, local).

## The class

- `FUN_00204210(3)` makes `CPlNewVergil` (vtable 0x615e70) when the session's character (0x1d0d741) is 3
  (`FUN_0023c2c0` / `00239b60`). Against the partner's `CPlVergil` (0x6066b0) his own slots are the set-up +0x164
  `FUN_00525e00`, the action dispatch +0x190 `FUN_0052a010`, the taunt +0x194 `FUN_005316e0`; walking, jumping, the
  command walker (`FUN_002458f0`) and the attack state are the base `CPlayer` code.
- **Data.** His pack is by costume (`FUN_00203640`, table 0x58e528): GDATA 8 (pl019), 9 or 10, laid out as pl001: [5]
  the motion scripts (34 banks), [6] / [7] the caps, [9] the moves' config (+0x283c), [11] the weapons' config (+0x2844).
  His motion files f are `FUN_001af820(.., 3, f)` through 0x58e6d0[3] = 0x58e690: GDATA 84 + f for 0-9, 109 / 110 for
  32 / 33. Banks 3 / 4 / 5 are Yamato, Beowulf and Force Edge (files 3-5), 6 Dark Slayer's (file 6), 7 / 8 the Devil
  Trigger form's Yamato and Beowulf (files 7 / 8).
- **Commands** (+0x2838 = 0x5e24c0, 56 rows): Triangle per weapon (the record's +0xb: 0 Yamato, 1 Beowulf, 2 Force
  Edge) with R1 forward / back and a 90-frame charge; Square the summoned swords (50-56); Circle Dark Slayer (60-62).
  Byte 1 picks the set (`FUN_002458f0`): 7 the usual moves; 6 (actions 70-96) the Devil Trigger form's, used in Devil
  Trigger when +0x28b2 is set (his costumes 3 and 4), which then replace the usual ones.
- **Records**: 0x593af0[3], a pointer per script bank.

## The moves

- **Melee** (`FUN_0052a010`, 40 handlers): each starts with `FUN_002e3150` (the turn, a config +0x2844 offset) and a
  script, and plays the next script as each ends (`FUN_002506b0` returning 4), back to the base states at the last
  (`FUN_0021d280`). The port's table (`nv_moves`) is that chain, read from each handler. Rapid Slash (4 / 5,
  `FUN_0052b540`): 3:8, the dash 3:9 (config +0x14 over +0x10 frames, 270 in 10; +0x20 over +0x1c, 330 in 5), 3:10.
  The launcher (6, `FUN_0052bae0`): 0:14 up at +0x2c with gravity +0x30, forward +0x28, 0:35 on the floor.
  Judgement Cut (9 / 10, `FUN_0052c4c0`): 3:13, 3:14, the cut at the target, 3:15.
- **Dark Slayer** (Circle: `FUN_00245f10` makes states 0x1b / 0x1c / 0x1d of 60 / 61 / 62; one handler,
  `FUN_00226f80`, by the state table at 0x5f2620): 6:0 on the ground or 6:1 in the air; then unseen (+0xd6) over the
  config's frames: Air Trick to the target (its distance less +0x308, at most +0x304; its height plus +0x310, at most
  +0x30c; +0x300 frames), Trick Up (+0x31c up, toward the target by +0x318; +0x314 frames), Trick Down (+0x324 along,
  +0x328 down; +0x320 frames, ending on the floor); then the air state, or 0:0x34 on the floor.
- **Summoned swords** (Square, `FUN_00531e10` for 50-52): a sword (`FUN_00546400`, model pl019 [25]) at the target,
  then the cooldown +0x7d24 = config +0xc4 / +0xc8 / +0xcc by level. 53 (`FUN_00531f10`, 2000 of Devil Trigger)
  circles 4-6 about him; 54-56 (`FUN_00532060`) send them.
- **Results**: his picture by costume (`FUN_003620d0`: 0x113, 0x117, 0x112, 0x123, 0x122 = GDATA 1694, 1698, 1693, 1706,
  1705); his grading table at +0x3910.

## Stand-ins

In StandIns.md "Vergil mode".
