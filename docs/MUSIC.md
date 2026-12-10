# Music

The game streams its music from SDATA.AFS (154 `.adx` files: battle, boss, stage and ambience tracks, the cutscenes'
own tracks, menus). The port plays the missions' music, the cutscenes' sound and the system bank's sound effects.

## In the missions

- **Event op 0x70** `bgm t0, t1, c0, c1` (`FUN_0020be20` -> `FUN_0032cef0`) sets two stream channels, a track and a
  command each. A track is an index into the word table at `0x5b14b0`, whose value is an SDATA index: 1 -> 2
  (Battle_01), 36 -> 135 (Stage_01), 48 -> 33 (Kaze_01, wind), 86 -> 31 (Jester), 18 -> 147 (T_boss).
- **Commands** (`FUN_0032cef0`): 1 / 2 stop or pause; 3-6 fade out (0xb4 or 5 frames); 7 / 8 load and play (8 with a
  0xb4 fade); 9-11 play if it isn't the track already on (crossfading); 12-16 only set a deferred state (5, 6, 8, 9)
  that the sound manager acts on later (not read).
- **The scripts' pattern** (each room's first bgm op, 159 rooms): channel 0 holds the room's battle track with command
  12, channel 1 plays its stage music or ambience (15 / 16); boss rooms fade channel 0 (3) and play the boss track on
  channel 1 (10).
- **Set from code** (`FUN_00210bd0`, as a room starts, when its +0xf0 is 0): Mission 20's 411, Vergil's last fight,
  `bgm(0x3c, 0x3c, 7, 1)`: Versil_03 (SDATA 152) on channel 0, channel 1 stopped. EventTbl20 has no bgm op, so it's
  `gen_music.py`'s `CODE_BGM`. The same function sets Mission 2's room 1 and Mission 5's 111 (under a condition,
  `FUN_00210b80`); those rooms keep their scripts' settings in the port.

## In the port

`tools/gen_music.py` writes `music_runtime.h` (mission, room, SDATA track and command per channel) and converts each
track used (40, 200 MB) to `BGM_nnn.BIN`: `BGM2`, rate, sample pairs, the loop's start and end, the IMA coder's
state at the loop's start, then the movies' IMA ADPCM, a byte per stereo pair. The loop is the ADX header's (version 4:
flag +0x24, start +0x28, end +0x30, in 48 kHz samples; Option.adx plays a 35 s opening once, then loops from there); a
track without one (Result.adx) loops whole. `psp/testroom/music.c` plays two hardware channels, a streaming thread
each, to the loop's end and back to its start:

- command 0 nothing, 1 / 2 stop, 3-6 fade out, 12 hold the track and fade it in while enemies are alive in the room
  (out again once it's clear) [inferred: state 5's handling isn't read], the rest play (7 / 8 at once, others fading in
  over 1.5 s, a track already on kept).
- The other channel dips to 15% under battle music [inferred]. Cutscenes and movies silence it.

Checked in PPSSPP: Mission 3's room 2, Kaze_01 on channel 1 and Battle_01 coming in on channel 0 when the fight starts,
streaming at 44.1 kHz.

## Menus

The menus play Option.adx (SDATA 129; the game's menu code loads track 0x81) and the mission-clear screen Result.adx
(130; 0x82 in the results screen's code), at full volume on channel 0 (`music_menu`); a mission's start stops them.

## Sound effects

The effects are banks of SPU ADPCM samples that the game's own EE code plays (the IOP only drives the SPU):

- **A bank** is three files: a table `dbsT` (u32 count at +12, then 32-byte records from +16, one per sound id), a
  `Head` (chunks `Prog`, `Smpl`, `Vagi` at its +0x14 / +0x18 / +0x1c) and the samples. As a PAC (GDATA 141-205
  and on) they're its entries 0, 1 and 2; `FUN_0033dff0(manager, type, pac)` installs one for a type (the table through
  `FUN_00304010`, the head through `FUN_00302c80`, the samples uploaded by `FUN_00302560`).
- **Playing an id** (`FUN_00304110`, its record from `FUN_00304030`: the type's table at `0x1e58180[type]`): +0 the
  command (1 a note), +6 the program, +7 the note, +12 volume, +13 pan (0x40 the centre), +14 i16 pitch in cents, +22
  i16 the id it chains to (-1 none). The note picks a tone of the program (14 bytes: +2 / +3 its key range, +8 volume,
  +9 pan, u16 +12 its Smpl); the Smpl (12 bytes) gives the root key (+5), volume (+6) and its Vagi (u16 +10); the Vagi
  (16 bytes) the sample's offset, size and rate. The pitch is 2^((note - root) / 12) of the sample's rate.
- **Callers**: `FUN_0033e630(manager, type, id, pan, bank)` plays one where it is, `FUN_0033e820` at a place;
  types 3-6 become 2 with the bank's base from `0x5af3c0`, 2 with `0x5af400`; the event scripts' `se` op uses the
  former. Type 0 is the **system bank**: GDATA 170 (dbsT, 100 ids), 169 (Head) and 171 (samples) [inferred: the ids its
  callers pass are its filled records]. The menus play 2 as the cursor moves, 3 on a choice and 4 going back
  (`00415290`); an orb plays 0 (sizes below 3) or 1 as it's taken (`FUN_002f3750`).

**Sound types and room loading**

- Dante's weapon and footstep sounds come from his motion definitions' timed events (`FUN_00255d30`; `tools/motion_scripts.py`
  decodes them): 0x30 plays type byte 2 with id byte 3 at his position (his are type 1: ids 0, 2, 5, 36, 44 ...); 0x31
  plays a weapon bank's id (`FUN_0033ed90`: bank byte 2, 0-9, to its slot through `FUN_0033e5e0`, the manager's
  +0x114 bytes giving slots 3-6, which `FUN_0033e820` folds into type 2 with the bank's base from `0x5af3c0`: 40,
  80 ... 400); 0x33 a footstep (`FUN_0033ef00`: type 8, ids 0-9 by the foot's kind and the floor's material).
- A call's bank also offsets the program (`FUN_00302230`'s pairs: index 0 adds to the record's +6): `FUN_0033e820`
  folds a weapon slot into type 2 and passes the bank there, so type 2's head holds the equipped weapons' programs.
  The weapon table is in GDATA 209 and the program packs start at 179.
- GDATA 172 holds the common room and enemy tables (180 and 470 ids respectively). `FUN_0028f490` installs sound
  type 7 from the room's kind-6 files. It uses the enemy PAC's own table if present and GDATA 172 entry 1 otherwise.
In the port, `tools/gen_sfx.py` resolves the system bank into `SFX_SYS.BIN` (per id: the sample, volume, pan, its
playback step at 44.1 kHz and the id it chains to; then the samples as they are), and `psp/testroom/sfx.c` mixes up to
eight voices on a hardware channel of its own, decoding the ADPCM as it plays (16-byte frames: a shift, one of five
filters, 28 nibbles; the end flag stops it) from a 192 KB cache it fills from the memory stick. Hooked: the menus'
cursor, choice and back (title, Mission Select, the shop, the pause menu) and the orbs. Checked in PPSSPP: the bank
loads, a sound's whole sample is decoded and mixed (125 of 126 frames to its end flag).

Dante's own bank (type 1) is GDATA 173: the file `FUN_001aff20` takes from the table at `0x58e840` by character (for
the room loader `FUN_00230c30`), resolved into `SFX_DANTE.BIN`. His motion definitions' 0x30 / 0x34 events of types 0
and 1 with his weapons' 0x31 / 0x35 events (631 in all, keyed by their layer-0 motion's runtime name in `sfx_runtime.h`) fire as his move's frame passes them
(`sfx_motion`, from main.c after `combat_update`: his move's motion, and his jump's and landing's base motions). Checked in PPSSPP: 115 of the 128 resolve to his motions, and
Rebellion's combo plays his sound 37 on its second hit and its weapon bank's 0, 8, 7 and 20, and a jump plays 0 then 5 at its take-off and landing.
**Footsteps** (type 8) are the room's own: `FUN_001b0ab0` installs them as a room loads, the table from GDATA 172's first
dbsT (the first file of kind 6, its entry 0: ids 0-9 are the steps, on program 0, notes 60-69) and the head and samples
from the fourth file of the room's record (the executable's table at `0x5921d0`: by room / 100, then room % 100,
records of four u32 `GDATA index << 16`: the stage, its data, its effects, its sounds; GDATA 275 for room 000). A
motion's 0x33 event (0x37 on a bone) plays a step through `FUN_0033ef00(manager, kind, material, place)`: kinds 0-3
play id `rand(2) + 2 kind` (`FUN_0033f280` is a random pick), 4 and 5 ids 8 and 9, and the call's bank is the byte
under the character (`**(this + 0xc0)`): the floor's material, which offsets the program (none for material 0). The
material is the collision triangle's byte 0 (HITS, 56-byte records): room 000's floors are 9 and 10, and its head's
programs 1, 9 and 10 hold steps. The same type-8 bank carries the room's gimmick sounds,
played with a bank that offsets the program: the crest switch plays 0x14 as it's struck (`FUN_00306000`), hums 0x17 /
0x18 / 0x19 by its charge and 0x1a as its window runs out (`FUN_00305820`), all with bank 0x20; the seals' fades play
the system bank's 5 and 6 (`FUN_0031d270`, `FUN_0031c8b0`). In the port, `tools/gen_sfx.py` writes each room's
`SFX_ST<room>.BIN` ("SFX2": a map from a call's bank, 0-63, to a block of the table's 180 ids resolved with that
program offset, then the SFX1 layout; 155 banks for 167 rooms, 30 MB in all), `prepare_stage.py` keeps each collision triangle's
material, and `sfx.c` plays Dante's steps from his motions' events (his moves', his walk's and run's) on the
material under him (`stage_floor_material`). Checked in PPSSPP: running in rooms 000, 100 and 201 plays a step at each
event on materials 9, 1 and 3, none missing, and charging Mission 3's switch plays its hit, hum and run-down (88 sounds,
none missing). Enemies' steps aren't hooked (their motions' events aren't read), nor the other gimmicks' sounds.

**Enemy banks** use type 7 and a program offset for the enemy family. `FUN_00359da0` maps an EST to its bank for
calls from enemy code. `FUN_0033ee10` looks up IDs below 20 directly and translates the rest using the bank's
base in the executable (0x5af430). Motion events 0x32 and 0x36 supply the same bank and ID. The Hells use bank 0
from GDATA 141 with the Greed's program 5 from GDATA 165. Both packs share the same waves for
their overlapping IDs; GDATA 141 supplies the Wrath's program. The Abyss and Envy use 6 and 7
from 142 and 143, and the chessmen use 17–22 from 151 and 152.

At build time, `gen_sfx.py` resolves `SFX_EN<bank>.BIN` from the enemy PACs and exports motion events. A mission
opens just the bank indices needed as its rooms queue spawns. On-demand spawns can open a bank at their first
sound. A mission restart releases the indices. Enemy samples share the mixer's existing 192 KiB cache with
Dante, his weapons and room sounds. The Hells, Abyss, Envy, Hell Vanguard, Arachne, Soul Eater, Knight,
Agni, Rudra and Beowulf play audio from the motion definition their script selects, including across a loop. This preserves differences between
definitions that play the same clip. The other chessmen select their definitions directly. The Fallen, Dullahan,
Enigma, Blood-goyle, Nevan, Lady and Jester play the events of their running clips. Hand-driven animators that use
a clip for several definitions share its event list. Chess landings, royal castles, the Queen's wind-up and the
brothers' pedestal flashes also play their code events. The mixer advances sample positions in 16.16 fixed point.
Enemy emitters currently use centered mixing. Some authored IDs have no matching tone in the loaded bank.

## Cutscenes

See CUTSCENES.md (Sound): each real-time demo streams its own SDATA track (`<package>.adx`).

## Not yet

- **Sound effects**: remaining enemy code and motion calls, and event scripts' `se` kind 2 (`FUN_0033ee90`).
  The scripts' `se` kinds map to types as `FUN_0020be20` does: 0 -> 8 (the room's bank, played with the op's bank),
  1 -> 0, 2 -> 7, 3 -> 2, 4 -> 1.
- The deferred states' exact handling (commands 12-16).
- The title's and Game Over's music (Continue.adx, SDATA 27, by its name; the port's Game Over is a 2.5 s pause before
  the restart).
