# Enemy AI: the Seven Hells (the Hell Pride, CEm000 / CComEm000)

## Collision audit (2026-11-14)

`enemyaudit 1` in a scene writes `ENEMY_AUDIT.CSV` beside its EBOOT. Each
violation records mission, room, scene frame, enemy slot/kind, other slot,
category, depth in centimetres and feet position. The footer records checked
frames, active bodies and violations. Sampling runs after Dante's existing body
and wall pass. It is observational: it never corrects an actor. The 0.5 cm
tolerance excludes floating-point contact noise.

Run from a built worktree with its slot set:

```
$env:DMC3_SLOT='pM'
python tools/enemy_audit.py --label baseline
python tools/enemy_audit.py --label stress --stress
```

The runner discovers Normal encounter rooms from the generated mission scripts,
including secret-room encounters once, and preserves CSVs, scene logs, screenshots
and `results.json` under `analysis/testroom/enemy_audit_<label>/`. `--mission`,
`--room`, `--frames` and `--resume` narrow or resume a run. Missing files, truncated
captures and mismatched row counts fail. `EMPTY` explicitly means no enemy was
observed; it does not certify a fight. Scenes accelerate timed spawn waits, but
retain live-count gates. `enemystress 45` cycles heavy knockback, launch, juggle
and slam hits through every active enemy every 45 frames, using normal hit handling.

Wall checks query the loaded stage on a copy of the actor. Floor checks use the
mission floor callback (including platforms). Bounds are the stage's XZ bounds;
missing floor is checked separately. Airborne reactions, authored leaps and
flying kinds may be above the floor. Ordinary body checks retain the port's
measured 48 cm radius and 170 cm vertical overlap interval; these are not newly
decoded per-kind native shapes. Special bosses use their own existing push
queries against Dante and ordinary enemies. The Gigapede intentionally crosses
arena walls on its authored path; offstage segments and hidden teleport phases
are excluded. This checks the port's collision proxies, not rendered mesh overlap.

Initial measurements before changing movement:

| Mission / room | Frames | Violations | Maximum depth / finding |
| --- | ---: | ---: | --- |
| 1 / 000 | 600 + initial frame | 16 | Enemy 62.035 cm; Dante 16.413 cm |
| 3 / 002 | 600 + initial frame | 0 | 2,995 body samples |
| 3 / 004 | 600 + initial frame | 1,707 | Enemy 77.649 cm; outside bounds 513.081 cm; 866 missing-floor samples |

These are baseline results, not a claim of zero clipping or complete mission
coverage. Full regression results follow as fixes are verified.

Reference check, 16:29-16:30: loaded the shared PCSX2 save in Mission 2 and
sampled the five `CEm000` actor roots through PINE 120 times at roughly 10 Hz.
The smallest grounded enemy-enemy distance was **95.807 cm**; a preceding
object census showed a Pride **88 cm** from Dante. Local evidence is
`analysis/testroom/enemy_ps2_spacing.json`, `enemy_ps2_loaded.png` and
`enemy_ps2_spacing.png`. The exclusive PCSX2 lock was released immediately.
The disc's Seven Hells pack also gives its root kind-6 sphere as radius 50 at
local y=50 (descriptor 0 in chunks 39/40). Kind-6 descriptors are hurt shapes;
they do not establish the native terrain or push radius. This audit retains
the measured 48 cm body separation radius rather than treating hurt data as
a newly decoded contact shape.

First correction: Sloth warps retain their original radius and first random
heading, then try 31 other headings with floor, storey and wall clearance;
failure keeps the previous position. Ordinary enemies now sweep both horizontal
travel and height in steps of at most 15 cm, retain support at open arena edges,
and update floor height after wall correction. Invalid spawns search locally for
supported placement instead of inventing floor at y=0. A final symmetric body
solve runs after Dante's existing body/wall pass and handles airborne and exactly
coincident enemies. Every correction to an enemy also meets the stage walls.
These constraints adapt the port's collision engine; they are not a translation
of the PS2's complete contact solver. No Dante movement code was changed.

| Mission / room | Before | After | Samples | Evidence (`analysis/testroom/`) |
| --- | ---: | ---: | ---: | --- |
| 1 / 000 | 16 | 0 | 601 | `enemy_collision_v1_m01_r000_599.png` |
| 3 / 002 | 0 | 0 | 601 | `enemy_collision_v1_m03_r002_599.png` |
| 3 / 004 | 1,707 | 0 | 601 | `enemy_collision_v1_m03_r004_599.png` |
| 3 / 006 | 0 | 0 | 601 | `enemy_collision_v1_m03_r006_599.png` |

Pawn hops use `PW_RISE`/`PW_FALL`, not the common airborne flag; the audit now
recognizes those native hop states. Gigapede visibility likewise comes from
its segment renderer rather than the skinned actor's hidden flag. Direct-room
tests can use `enemyaudit 2` / `--force-encounters` to bypass item/puzzle holds;
normal play and `enemyaudit 1` keep those gates. `--eboot` pins a scene or batch
to a saved executable for reproducible before/after captures.

The corner correction also tries nearby supported points around a pinned body,
accepting a reduction in total penetration and sweeping every candidate against
the room. Contact projection, escape searches and the final separation pass have
separate per-frame sweep budgets. A pinned actor resumes its search on later
frames, with the first actor rotated so several bodies can share the budget.
Airborne enemies retain their ground-level wall footprint, preventing
a launch from clearing a doorway barrier and landing in a sealed pocket. This
is a conservative port constraint, not a decoded native pathfinding rule.
With the corrected grids, M6 / 126 changed from 58 contacts to **zero** over
601 samples (`enemy_footprint_v4_batch_002_599.png`); M1 remained zero.
M3 / 009, M7 / 136 and M18 / 401 also passed the corner suite. The audit now
uses native collision bounds rather than visible-scenery bounds, and never
checks a Gigapede segment against its own rideable back as floor. Clearing a
room removes the old Gigapede's dynamic floor as well as its actor slots.

`tools/enemy_audit_sweep.py --label <name>` batches direct-room captures using
fixed simulation steps. It records each room's frame/body/violation counters,
CSV, screenshot, command and executable hash, including zero-contact rooms;
incomplete batches fail. `--stress` adds reactions, and `--kill-every` can retire
waves after they have been exercised. Lift cases activate and ride the platform;
M8's Heart test seeds its normal Ignis-Fatuus-use prerequisite. Audit-only
`auditfast 1` omits the vblank wait; it is not a performance benchmark.

### Native collision grid coverage

The stage grids formerly used only rendered floor bounds. In room 304 this
made 752 of 905 native collision triangles unreachable by the runtime grids:
the grid was 7 x 9 cells around (7600,4400), while the EST enemy spawns lie
around x=3359..6325, z=1700..2600. Native floor exists at those spawn points
(for example 291.379 at 4142,1739), but the lookup returned no floor.

`prepare_stage.py` now sizes all three grids from rendered floor **and native
walls/floors**, with wall-query clearance. If rendered floor is absent, native
floor is retained before considering a synthetic deck. The build runs
`tools/audit_stage_grids.py --repair` to regenerate truncated cached stages
from the player's ISO. This repaired **74 / 143** local stages; all **143 / 143**
now contain every native collision vertex. The generated assets remain local.

PPSSPP room 304 changed from **1,520 missing-floor reports to zero** across
600-frame captures; the new run checked 2,990 active-body samples. M1 stayed at
zero (1,800 samples). Evidence: `enemy_grids_v3_batch_000_599.png`,
`enemy_grids_v3_batch_000_1199.png`, and `enemy_stage_grids_before/after.json`
under `analysis/testroom/`. Four stage-grid/edge tests pass. This also restores
floor lookup for Dante in the tunnel; no `player.c` change was needed.

### Posed bodies and independent boss actors

Root distance alone missed the visible M1 overlap: a Pride's torso could lean
into Dante while its feet remained 88 cm away. The posed bone-3 body centre
now supplements the root cylinder, using the measured 48 cm body radius;
the solver retains the 88 cm minimum root spacing. Both torso/Dante and
torso/enemy intersections are logged and constrained. The M1 probe recorded
108 torso reports (maximum **36.435 cm**) before this correction and **zero**
after it, across 601 frames / 1,803 active-body samples. Inspected captures:
`enemy_m1_torso_after_500.png` and `enemy_m1_torso_after_599.png`.

- **Vanguards:** each enemy slot now owns its position, health, animation clock
  and posed vertex storage. The shared global state had placed both Secret
  Mission 8 Vanguards at exactly the same point and advanced one clock twice.
  Their pair had **825 full-depth overlap reports** in the before fixture;
  the after fixture has **zero** over 901 frames. Static textures and mesh
  indices remain shared. The existing Vanguard body policy uses radius 50.
- **Bishop:** a motionless idle skins the bind pose even in a reused slot.
  Previously its missing `bishop-rest` motion could sample a null pointer
  when that slot retained a different pose frame. The Goyle-to-Bishop batch
  now completes; a new actor also receives a valid first pose.
- **Geryon:** ground movement sweeps the existing horse/cart footprint against
  the room, including neighbouring grid cells for its larger radii. A charge
  or turn retains its previous clear pose if it would crush Dante against a
  bridge end; the hurt reaction still runs. M18 / 417 changed from 28 wall
  reports to zero; M12 / 228 changed from 15 Dante reports to zero. These
  adapt the port's existing footprint, not the full native collision solver.
- **Pride attack records:** OP6's value is an index, not a heavy-hit flag.
  `*0x618c28 = 0x5a7600`: records 0 and 1 have damage 700/800, kind 0 and
  reaction 350/400. Both now deliver kind 0 to Dante; the former index-1
  heavy inference was incorrect. This was checked against the executable.

Corpses retain wall/floor checks but are excluded from live body contacts.
The test-only minion-clear command retires actors rather than leaving a
brain alive behind a death flag. Leviathan's fixed organ hurt anchors are
checked against scene bounds, since the wall-mounted organs extend beyond
the walkable-floor envelope.

Gigapede entry/exit contacts on its authored carapace path are retained as
`expected_wall` / `expected_below_floor` records, with separate counters.
Segment adjacency, native mesh bounds and their cross-sections identify a
scripted boundary crossing; other in-room
contacts still fail. These records are not silently discarded or counted as
zero mesh intersections. The collision audit continues to test proxy bodies,
not weapons, cloth or exact triangle-to-triangle character meshes.

The merged-build observation sweep covered all 93 scripted encounter cases:
55,819 frames and 194,491 body samples, with no empty or incomplete captures.
Its remaining ordinary-body case was M18 / 420: nine contacts during a landing
against a doorway shoulder. Extending the wall-swept escape search from four
to eight rings clears that exact 419-to-420 replay, with zero reports across
601 room frames (`enemy_m18_corner_final_1115.png`, also frame 1119).
Direct-room audit mode retains completed rooms until their requested sampling
time ends, avoiding the blocking Mission Clear menu during wave-retirement tests.

Pawns killed during a hop previously froze above the floor throughout their
30-frame death interval. Their remaining body now follows the existing pawn
fall acceleration while fading. Stress reports fell from 36 / 12 floating
samples in M7 / 115 / 135 to zero in both rooms over 1,200 frames each.
This is a port death-motion correction, not a newly decoded native death state.

After merging master `218b7c6`, the six-case stress probe (M1 / 000, M4 / 111,
M7 / 115 and 135, M18 / 413 and 420) records zero unintended contacts over
7,202 frames. All six scripts reached their ends. The two Gigapede captures
each retain 41 expected wall and 16 expected floor crossings. Evidence:
`enemy_audit_merged218_core/`, screenshot `enemy_merged218_core_batch_003_3599.png`.

Room summaries now include `script_at` / `script_total`. `--complete-waves`
requires `--kill-every`, budgets enough intervals through the script's live-count
gates, and rejects unfinished scripts even if no contacts occurred. For example,
M20's ending needs substantially longer than a fixed 1,200-frame sample.
Use `--stress --kill-every 225 --complete-waves --frames 900` for the extended
corpus; lift rooms receive at least 1,800 frames. These direct-room tests bypass
item puzzles; they do not claim an end-to-end mission walkthrough.

Ported from the PS2 executable (`SLUS_213.61`) and the enemy's own data. The code is in
`psp/testroom/enemy.c`. `tools/gen_enemy_ai.py` reads the data off the player's disc at build time, so
none of it is in the repo.

The class is confirmed by its RTTI: `FUN_002b6450` is `CEm000`'s set-up, and its AI table is `0x5a8300`.
Five more classes share the same code with their own tables: `2bdd20` (`CEm001`), `2c49b0`, `34c5a0`,
`3534c0`, `42a7c0` (`CEm007`).

## Three layers

| Layer | Game | What it does |
| --- | --- | --- |
| Plan | byte at `+0xb4`, updated by `FUN_00367670` | What it means to do. Most run one action, and go back to deciding when it ends. |
| Action | byte at `+0xcc`, enter `FUN_0036bff0`, update `FUN_0036b940` | A state with its own turning, jumps and reactions. Action 14 does nothing. |
| Script | chunk 38 of the pack, run by `FUN_00254f10` | Which motions play, from where, and when attacks are live. |

`A[n]` in the decompiled code is the same object through its second vtable (`this + 0xa0`):
`A[0xc]` reads the action, `A[0x28]` sets it.

## How it decides

Plan 24 walks and watches. Each frame it adds to a gauge from the first zone Dante is in:

| Within | Of its facing | Gauge per frame |
| --- | --- | --- |
| 250 cm | 45 degrees | 10 |
| 1500 cm | 1 degree | 0.5 |

Past the threshold (100 at rank 0) it resets the gauge and picks from a weighted list
(`FUN_0032b7b0`). The list depends on whether it got the attack token, the row on Dante being under
300 cm, and the column on the rank. At rank 0:

| | Under 300 cm | 300 cm or more |
| --- | --- | --- |
| With the token | swing (27) | leap 70, taunt A 15, taunt B 15 |
| Without | leap 70, taunt A 15, taunt B 15 | the same |

Higher ranks add the wide swing (28) and side steps (33, 34).

**The rank: the AI value (CDifficult, traced 2026-12-11).** Every enemy's base class reads its rank value through
`FUN_0032b370` (a virtual in all the enemy vtables): its own +0x14, plus (once +0x8c is set) the count +0x90 times a
rate from its parameter block, held to 0..1199. +0x14 is taken as it's made (`FUN_0032a290`) from the mission
record's (0x1d0d710) +0x10, the scene's embedded **CDifficult** (RTTI `CDifficult` / `IDifficult`, vtable
`0x60d750`, at scene +0xd54): its value +4 (`FUN_004256d0`, vfunc +0x1c). CDifficult:
- Set at a mission's start (+0x14, `FUN_004255f0`, from 0x2311e0) from the table at `0x599730` + mission × 0x298 +
  difficulty (0x1d0d73c) × 0x84 + 4 (+0x3910 when 0x1d0d741 is 3): {start, cap, rate a frame}; its floor is the start
  less 100 (not below 0). Easy / Normal, start-cap-rate: M1 100-200-0.0028 / 0.0056, M2 120-220, M5 140-290,
  M9 230-380, M12 280-430, M16 340-490 0.0004 / 0.0008, M19 390-540, M20 600 flat; the Bloody Palace 300-1000.
- Each frame (+0x10, `FUN_00425490`): + rate × the frame step, ×1.5 / ×3 / ×5 at tiers 2 / 3 / 4 of
  `FUN_003410b0` (on Dante +0x3d90, the style meter). That tier isn't the style letter: it puts the meter's +0xfc
  against four ints at the mission row's +0x30..+0x3c, each ÷ 100 (M15 Normal: 3000 / 2500 / 2000 / 1500, so tier 4
  from 30, 3 from 25, 2 from 20; which of the mission's figures that column is isn't traced). +0xfc is a weighted average kept by
  `FUN_00340fd0` (from each scored blow, `FUN_00340b70`): +0x100 += w × (10 + 10 × the rank byte) × v, +0x104 += w,
  +0xfc = +0x100 / +0x104; w and v come down from the weapons' hit virtuals (0x6054a8 / 0x6055e8) and aren't
  traced. The port leaves the tier at 0 (×1). In the Palace (0x1d0d748 = 1) it's set to floor × 700 / 9000 + 300 instead;
  held to the cap.
- +0x18 (`FUN_00425690`): the start drops 20 (not below the floor) and the value goes back to it. +0x20
  (`FUN_00425640`, from `FUN_00239760` when the scene's type is 0xc): start 100, rate 0.001, cap 110.
- Per enemy, `FUN_0032b9f0` / `FUN_0032bc50` add the count: each time +0x84 passes +0x88 it counts one more (what
  feeds +0x84 isn't traced).
Rank thresholds are per class (the Fallen's lists turn at 400, `0x619a38`; `FUN_0032b7b0` steps past each threshold
the value reaches). The port keeps the value (`chess_difficulty_*` in `chess.c`: start, cap and rate from this table
for Easy and Normal, the Palace's formula; the floor and the tier multiplier aren't kept). The chessmen and the
Fallen read it; the other enemies still run at rank 0 (the specs that say so).

**The attack token.** `00369180` reserves the first free slot on the manager at enemy-manager +0x840
  and selects list 0 on success, list 1 otherwise. Its setter (`004257f0`) caps the budget at ten.
  Each occupied slot loses the simulation frame step divided by 60 from its timer and frees when it goes
  below zero (`00425850`). The Hells request 3.0 seconds. Bloody Palace supplies the floor's budget.

## What each plan does

| Plan | Action | Script | Motion | Notes |
| --- | --- | --- | --- | --- |
| 24 walk | 15 | 1, 2 or 3 | `hl-01`, `02`, `03` | Root moves it 1.8 to 2 cm a frame. Turns at most 0x100 a frame. |
| 27 swing | 16 | 47 | `hl-47` | **Sphere live at frame 63 for 4 frames.** Turns 4 degrees a frame over frames 15 to 30. |
| 28 wide swing | 17 | 48 | `hl-48` | **Live at frame 65 for 8 frames**, on the scythe hand. |
| 32 leap | 21 | 55, 56, 57 | `hl-05`, three pieces | One of two arcs at random: up 44, forward 4, gravity -2, or up 33, forward 8, gravity -1.5. |
| 33, 34 step | 22, 23 | 8, 9 | `hl-08`, `hl-09` | About 200 cm sideways. |
| 51, 52 taunt | 58, 59 | 85, 86 | `hl-65`, `hl-66` | |

The swing's frame 63 was also measured on the HD Collection before the script was decoded.

Measured against the HD Collection in Turbo: the swing lasts 143 to 144 frames and hits at 63 to 64, the
taunts last 233 and 223, and a leap lasts about 64 and peaks at 458 or 343 cm. All match the port.

## Being hit

| Reaction | Action | Motions (scripts) | Notes |
| --- | --- | --- | --- |
| Flinch from the front | 0 | `hl-16` or `hl-17` | Turns at most 0x200 a frame. |
| Flinch from behind | 1 | `hl-17` or `hl-18` | |
| Thrown | 2 | `hl-18` from frame 0, then from 22, `hl-56`, then `hl-20` to get up | Gravity -0.54. Slides on landing, then lies for 45 to 90 frames. |
| Hit in the air | 12 | script 33, then `hl-23`, `hl-29`, `hl-55`, `hl-21` | Hangs for 10 frames, then falls. |

## Measured, or a guess

Things that are still not the game's:

- **The rank.** The game takes it from a mission object not read yet. The port fixes it at 0, which
  gives what Mission 2 on Easy shows on the HD Collection: plans 27, 32, 51 and 52.
- **How hard Dante's moves throw it.** The game reads an angle and speed from each move's hit record, and
  Dante's moves don't carry those yet. Measured so far: a combo's throw is flat at speed 20, and High Time
  uses action 7, rising to 302 cm in Turbo. `SLAM_SPEED` is still a guess, and which moves throw at all is
  based on few samples, since a maxed Dante kills too quickly to measure much.
- **Being pushed into a leap** (`M[0x34]` in plan 24). The port does it when another enemy shoves one more
  than 1 cm a frame. On the HD Collection 44% of leaps start within 8 frames against about 19% of taunts, at
  all distances from Dante, which is what suggests this. With it the port's leap share is 81% against 83%.
- **Bodies.** Enemies stop 96 cm apart and 88 cm from Dante, measured. How much Dante gives when pushed
  (`ENEMY_YIELDS`) is an estimate.
- **Dante's hurt shape.** The port uses a vertical capsule, `DANTE_*`, not the game's.
- **Knock-back on Dante.** `OP6` selects an attack record. Pride's records 0 and 1
  both specify light kind 0; the wide swing increases damage to 800 rather than
  changing that kind. See the executable check above.

Not ported yet:

- Guarding (plan 15, slot `0x24`): can't fire at rank 0, where its list only holds "don't".
- Rage (plan 41, `FUN_0032bc90`): only fires when another enemy dies, and these don't.
- The spawn-in (plan 14, action 13). They start already walking.
- Hits while lying down, and hitting walls.
- Effects and sounds (`M[0x48]`), and DMD's Devil Trigger on enemies.

## Testing it

```
python tools/ai_trace.py 1 1800                        # one enemy, Dante standing still
python tools/ai_trace.py 8 1500                        # eight
python tools/ai_trace.py 1 900 "attack 0" "hit 30 2"   # a standing one, launched on frame 30
python tools/psp_bench.py ramp ai100                   # 100 on the PSP, logic only
python tools/psp_bench.py ramp draw100                 # 100 on the PSP, drawn
```

Hit kinds: 0 light, 1 heavy, 2 launch, 3 air, 4 slam.

## The other kinds (2026-11-04)

From the class set-ups and the factory table, decoded in `docs/ENEMY_SPECS.md`:

- **Every Seven Hell** shares this code, the scripts (chunk 38) and the `hl-NN` motions. Each has its own body
  (em000.pac [1] Pride, [5] Gluttony, [8] Lust, [13] Sloth, [18] Wrath, [19] Greed) and decision table.
  `tools/gen_enemy_ai.py` reads the Pride's, Gluttony's (`0x5ab9d0`) and Sloth's (`0x5b0e60`) tables.
- **Hell Greed:** CComEm005 has its own plan dispatcher (`003dc9f0`). Both lists at
  `0x5b0330` select plan 27. Actions 6 and 5 play group 1 scripts 2, 3 and 4 using em000 [37].
  Script 3 drives the coffin's melee windows. Once it ends, action 6 releases coffins after 60
  and 180 frames. Only rank buckets 3–5 release a third coffin at 120 (`003de480`).
  EST op 8 index 2 sets the coffin's summon mode. `00358a20` selects Pride, Lust or Sloth for 0–2;
  modes 3–5 choose evenly between Pride and Gluttony, Lust or Sloth, respectively. Modes 6 and 7
  use weights 25/25/25/25 and 15/15/35/35 for Pride, Gluttony, Lust and Sloth.
  EST command 13 sets the room's population limit (default 100). The coffin can summon only if
  adding one enemy stays within that limit; ordinary room enemies and earlier summons both count.
  The coffin starts at pitch −14563 in units of 65536 per turn, advances through four 40-frame
  stages and then flies down until 100 cm below the floor (`00484ec0`). Its starting point and
  airborne spawn use the port's approximation of the companion matrix and floor placement.
  The additive coffin mesh and texture are em000 [23] and [32]. Bone motion and UV scrolling
  are pending. V0x1b7 (em000 [41], the port's bank 31) is made on its first frame and rides it
  (+0xbb0) until it's freed. Landed (summon made), it makes no burst: it flies on at 3 a frame for
  60 frames while FUN_001a28d0 changes its model's colour (mode 10, its colour a value in memory, not
  on the disc), then it's freed. A hit doesn't break it: its hit method is the base one (0x259cc0),
  which only passes the hit to +0x118, never set for a coffin.
  Bank 0 plays 0x4d before release, 0x4e when the first coffin is made and 0x4f every 70 frames
  for that coffin. The latter cue's record has zero volume on the disc.
- **Hell Wrath:** plan 26 runs script 53 and turns toward Dante. A full gauge picks list 0 or 1 at
  `0x5b1460`. With a slot inside 350 cm it ignites (plan 39, script 54). Script completion
  (`00373d80`) and lethal hits (`00372950`) both send event 9. Its shell (`0037c830`) delays seven
  frames, then enables a 450 cm sphere for three frames with record 7 (`0x5b1070`, 1500 damage).
  Event 9 also plays V0x54 from em000 [41] and bank 0 cue 0x1b. The port places the hit sphere
  at the actor origin while the original uses a saved attachment matrix.
- **Hell Lust:** EST 8–11 start plan 25 (`003692e0`). Action 39 circles or turns before it picks from
  `0x5acc10` at 350 and 550 cm. Plan 36 plays scripts 75 and 7. Plan 50 (`00378120`) runs scripts 77–79,
  jumps back at 20 cm/frame with initial lift 18 and gravity −1.5, then lunges with script 50. Its initial
  forward speed is 30 and decays by a tenth each frame. Script 50 enables its scythe caps at frame 16.
- **Hell Sloth:** plans 46 to 49. Warps (actions 41, 42, 43) hide it from frame 44 to 54 of `hl-46` and put it
  900, 600 or 300 cm from Dante at a random angle. The warp strike (57) reappears 300 cm away into the Pride's
  swing from its frame 25.
- **Hell Gluttony:** plan 45 winds up (action 56) and spews (31): at frame 129 of `hl-52`, a burst of three
  spheres of radius 100 reaching 400 cm ahead, a heavy hit.
- **Enigma** (CEm013, em013.pac): turns in place. Its three pairs of bow arms each have a cooldown (rank 0
  tables). Each volley takes the same 3-second token and is one arrow or a fan of three. An arrow homes when
  Dante is within 1000 cm (35 a frame, up to 65, 240 frames), and is lobbed onto his feet otherwise.
  The arms' motions play over their own bones only. Hops, ledge falls and statue spawns aren't in.
- **Gigapede** (CEm023, em023.pac): see `docs/ENEMY_SPECS.md` section C ("In the port"). Head and 7
  segments, each an enemy slot, following the routes of its 18 baked paths: homing and rolling orbs, belly
  beams, shells, the roll and the shake-off when Dante stands on it.
- **Health** in light hits is the Pride's 6 scaled by the parameter blocks' (inferred) health: Gluttony 700,
  Sloth 1200, Enigma 600, Gigapede 2800, against the Pride's 250.

Tested on the PSP with `CMP_SCRIPT.TXT` options `kind n` (the dummies' kind), `lineup 1` (one of each) and
`aitrace 1`. In a run on the PSP the Enigma let go 5 arrows in 23 seconds, all landing on a standing Dante. The
Sloth chose plans 46 to 49, and the Gluttony 45.
