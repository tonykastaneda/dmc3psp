# Finish line

StandIns.md lists everything that isn't the game's own code or data yet. This file freezes which of those get fixed:
the stand-ins a player would notice and that the disc and the game's code can settle. It doesn't grow unless the
owner adds to it. Done is every box ticked, and Missions 1-20 each playing from start to Mission Clear on the PSP.

Sorted 2026-12-10 from StandIns.md's 60 entries.

## Must fix (24 of 24)

- [x] 1. Enemy health from their own parameter blocks: it already was (+0x2c); now rounded to the nearest sixth of the
      Pride's 250 rather than down (a Gluttony's 700 had been 666).
- [x] 2. Hurt shapes: the kinds with their own cap tables (the Pride, Envy, the Abyss, the Soul Eater, the Knight,
      Agni & Rudra, Beowulf, the Arachne) are hit through their posed hurt caps, and take the blow's record damage.
      The rest have no cap table in the port (the other Hells', the Enigma's, the Goyle's ... would need exporting).
- [x] 3. Style meter: the taunts' and evades' points (FUN_00340dc0's callers), and the taunt by rank (2:0-2:3).
- [x] 4. Mission 7: 105's hanging ball drawn from its own EFM model and chain (as Mission 16's spheres now are).
- [x] 5. Mission 13: 201's bridge turned by item 50; Quicksilver given as the script gives it (no pickup in the game).
- [x] 6. Mission 18: the bingo board drawn lit.
- [x] 7. Mission 19: the hourglass run from EventTbl19's own blocks: its timer has no HUD in the game (op 80
      never shows it); the turn (motion 2, set 102's sand), groups 1 then 0 with op 42's removals, the white flash.
- [x] 8. Mission 6: 124's switches' flames: red in the game too (FUN_00306870 makes them blue only in 202, 212, 226
      and 227, and never recolours one); the port already drew them so. Checked lit in PPSSPP (`m6lit`).
- [x] 9. Mission 3: the unlock camera event, from 003's own block: op 32's flag 32 read as the switch lit, and the
      event's door_unlock opens the seal (as 203's, with its end crystal's flag 34).
- [x] 10. Mission 9 and the adjudicators: beaten, the statue goes as its model is hidden, with V0x230 / V0x22f and sound
       0x45 (FUN_004679a0), not an explosion; 206's rifle is STAY 500's own model and glint (G 100), hidden once taken.
- [x] 11. Hell Greeds: a hit doesn't break a coffin in the game (base hit method, no damage state) and landing makes
       no burst: it flies on 60 frames fading, with its own V0x1b7 riding it throughout.
- [x] 12. Fallen: the higher-rank spear throw (action 0x16). His rank is CDifficult's value as he spawns (400 or more:
       rank 1, `0x619a38`); rank 1's states 0x28 / 0x29 rise 200 (in place / over Dante) and run 0x16, and 0x21 dives;
       the spear (CEm011Shl00, `0045a330`) flies with record 3, stops, and bursts 62 frames later (radius 300, record 6).
       Left as stand-ins (StandIns.md): the AI value's count and CDifficult's tier multiplier.
- [x] 13. Beowulf: his feathers are his pack's V0xbe and burst as V0x142 with sound 0x19 on a touch (FUN_0040d6c0).
- [x] 14. Geryon's missiles' effects and hit; Cerberus's particle programs (now motes). Cerberus's are the game's (pfx.c).
       The shells' hit is record 5 of 0x5d69b0 (1000, heavy, a 170 sphere 150 over the missile), and their flight
       is the game's: the launcher keeps Geryon's own Y (4bdaf0, +0x4d0) and the missiles skim his floor (4bddf0 /
       4be160), so a bridge missile hits a grounded Dante (PPSSPP `germissiles`). Their effects' elements and textures
       are read (GERYON_SPEC.md); their look is the model elements' blend, moved to the PS2-capture list.
- [x] 15. P effects: Line02 (FUN_001f7c50 / 001f7d80): 24 lines laid back along a C record's B-spline (FUN_001f7880),
       the C records exported with their P. The just block's V0x265 shows its rays (P0); Vergil's P425 waits on his
       deflect, which isn't played (StandIns.md).
- [x] 16. Moving blocks' and God-cubes' sides stop Dante (Mission 17, Secret Missions 12 / 611): each set's hit box is a
       solid collider on joint 1's whole frame (FUN_002ed690, hit_ride); walked into 128's cube, he stops at its face.
- [x] 17. Secret Mission 608: the wagons' shots stop at walls: shots skip the triangles whose HITS flags (>> 16) share
       bit 2, the shell group's mask (FUN_0022cdc0 / FUN_001fffc0), in every room; 608's cage has it, so shots leave
       the cart and stop at the wall behind the track. (No riders were seen on the wagon in that run: StandIns.md.)
- [x] 18. Bloody Palace: the bosses' entrance and defeat cameras: EventTbl21's already played; its trigger blocks now
       wait for the game's trigger bits (evt+0x5c) where the bosses' code sets them, not the clear (435's climb
       cameras checked in PPSSPP). Left: the Jester's bits 1 / 2 need his own moves 0x14 / 0x15 (StandIns.md).
- [x] 19. Status: the Equip, Map and File pages; Holy Water as Dante's throw. Holy Water is now the game's: no throw
       move (state 0x2b only waits on his cancels); a 40-frame clock (+0x28cc), then every enemy takes Dante's record
       0x5a6a70 for the difficulty (10000 on Easy / Normal) x its class's column 7 (FUN_002f22c0; Cerberus his own,
       FUN_002abac0), bosses and chessmen included, and V0x36e plays on him (FUN_002e0930). Equip is ported
       (CUIDStatusWeapon, slot 3387). Map is the game's tables (CUIDStatusMap: the mission's areas, visited rooms by
       their visit bits, the zoom on a room's record, the doors' markers, the room pictures; MAP.BIN). File is its
       index, sections, categories and entries with their unlock rules, names, icons and descriptions (FILE.BIN);
       an entry's own page (pictures, the moves' IPU films) isn't (StandIns.md).
- [x] 20. Game Over: the GameOver.sfd movie on End (MDATA1 entry 2, converted with the others); the game's lettering
       and art (slot 1708, CUIDGoldOrb's id293).
- [x] 21. Arkham: Vergil's own moveset as the partner; the Legions' own AI. The Legions' AI is ported (3e9cd0's hover,
       sideways, dash, lunge, rise and death; StandIns.md). The partner is CPlVergil (pl001, docs/VERGIL_PLAYER.md): his
       command table (0x5b7160), action handlers 1-14 and taunt (FUN_00323410 / 00324bd0: the Yamato combos on TRI and
       SQ, R1's 6 / 7, the air slash 8, the teleport 9), his scripts, motions, caps and records (0x5a7500), Yamato's places
       and motions (0x598930, plwp_vergilsword), Devil Trigger (0:50, pl014's body); PPSSPP `vp1`-`vp3`.
- [x] 22. Real-time cutscenes (PortJobs.md's last job), docs/CUTSCENES.md. A Hide clip begins by its HideKind
      (FUN_0021c280 / 0024d290): H hides the model, D shows it, A plays its .hid (FUN_00214870 / 00214ae0: the objects
      below its count shown then keyed, the rest keep their state) and without one changes nothing; a clip plays only
      inside its Life and what it set stays. Demo 59's "book" is the desk phone: the receiver spun in his hand at 3580
      is one rigid object no .hid keys, as on the PS2. The model's draw state is its record word at +8 (FUN_00199380):
      the ALPHA table at 0x58ddf0, depth by bit 20, fog by bit 16, unlit 0x20 / bit 17, vertex alpha 0x10, ported for
      the cutscenes, stage, enemies and bosses. Every cutscene regenerated; PPSSPP sc_d59, blend_flags_demos.
- [x] 23. The Mission Clear results screen (CSceneResult / CUIDResult), docs/GAME_FLOW.md "Mission Clear": the
      session's counters as the game keeps them (time in play frames, HP lost, Red Orbs taken, item costs, the style
      meter's damage-weighted figure; measured on the PS2), each row's rank and the overall by the table at 0x599730
      for the mission and difficulty, the rank and boss bonuses onto the orbs, the screen from GDATA 1665 over 1683
      with its phases and sound bank (GDATA 219), Save / Mission Select / Next, the best rank in the save (version 2).
      PPSSPP res_m1 / res_m2.
- [x] 24. The style meter's display, docs/HUD.md: the game's rank display (FUN_0033f9b0 / 0033fee0 / 003406d0): each
      rank's model posed by id100.pac entry 17's motion (letter, word, then sword, with scale), the flash at its frame
      10, the 30-frame fade on a drop (the change at once from SS / SSS), and the gauge as the game draws it: not the
      sword but a pulsing bar, gauge / 700 x 64 wide at (520, 47). PPSSPP rank_pop / rank_m2.

## Overlooked (2026-12-13) (8 of 9)

Whole features of the game the port never started.

- [x] 1. Difficulties (docs/GAME_FLOW.md "Difficulties and unlocks", `unlocks.c`): Mission Select's six mode rows
  (0x5db2d0) opened by the game's unlock table (0x5e1040, `tools/gen_unlocks.py`) from the conditions a clear meets
  (FUN_0051e770 / 0051ee20), with Easy's Game Over offer (FUN_005140d0, message 12601) and the notices; each mode's
  own clears and best ranks (save version 3); the EST tables' five columns (Heaven or Hell plays Hard's);
  FUN_002f17a0's factors on every blow, Heaven or Hell's one-hit kills, the orbs' multiplier, CDifficult's five rows;
  Dante Must Die's Devil Trigger gauge (FUN_0032bad0, the classes' AI table +0x1c); the results graded on the
  difficulty's row. Heaven or Hell is in (difficulty 2 with 0x1d0d73d); Hell and Hell isn't in this game's code (its
  mode table has six). Left as stand-ins: StandIns.md.
- [x] 2. Gold Orb mode (0x1d0d740; docs/GAME_FLOW.md "Game Over"): New Game's choice (FUN_003300e0, the title's two
  labels), kept in the save; the shop's last row the mode's orb (0x5db628); Game Over's two flows (FUN_005140d0 Gold:
  Rebirth spends a Gold Orb, Continue free; FUN_00514840 Yellow: Continue spends a Yellow Orb, none: Restart / End)
  acted on as FUN_0023bd80 does; slot 1709's art.
- [x] 3. Total Ranking on Mission Select (docs/GAME_FLOW.md "Total Ranking"): CUIDTotalRanking's 15 models from GDATA
  3132 shown by FUN_004e9220's rules over each mode's saved best ranks, the Secret Missions (now saved) and the unlocks;
  Mission Select in the game's row order.
- [x] 4. Demo Digest (docs/GAME_FLOW.md "Demo Digest"): CUIDDemoDigest's 66 entries opened by FUN_00541010's rules,
  its two modes, arrows and titles (GDATA 3225), each entry's cutscene or movie played through the real-time player.
- [x] 5. Gallery (docs/GAME_FLOW.md "Gallery"): CUIDGallery's ten categories, their pictures (GALLERY.BIN from GDATA
  3805-3860 and the notice pictures) and videos (six MDATA1 movies), opened by the unlock bits the game sets.
- [x] 6. The boot screen (CSceneBoot; GAME_FLOW.md's scene table): the notice in the game's dialog style (FUN_00231d30),
  OK to go on, then Dolby.sfd as FUN_002317d0 plays it; the wording the port's (StandIns.md).
- [x] 7. Costumes (docs/GAME_FLOW.md "Costumes"): L1 / R1 on Mission Select through the open ones with their
  pictures, each costume's pack (COSTUME_<pack>.BIN: body, textures, coat, cloth) on Dante, the results' picture by
  pack, the unlock bits 14-23, the Super costumes' Devil Trigger that doesn't run down (FUN_0021eae0).
- [ ] 8. Vergil as a playable character (Vergil mode): selectable, with his missions' flow, styles, weapons and shop.
  In so far (GAME_FLOW.md "Vergil mode"): New Game's choice, the scenes skipped as his mode does, his grading table,
  his Mission Select pictures, the player on the partner's CPlVergil moveset and model. Left: CPlNewVergil's own
  moveset (Beowulf, Force Edge, Dark Slayer), his packs worn, his shop (StandIns.md).
- [x] 9. Smaller ones: the cutscene cloth's wind (demo .clt Wind / WindLocal / WindParent, FUN_0022f270's step;
  fourteen demos re-baked; CUTSCENES.md "Cloth"); the Queen's charge now ends when it strikes (+0xcac's +8 & 0x30000
  are a collider's connected bits, not the stage's; CHESS_ROYALS_SPEC.md); Geryon's missile record kind 2 (a
  knockdown); the File entries' pages (pictures, and the moves' films converted, StandIns.md).

## Needs a PS2 capture to settle (off the line unless captured)

- Cutscenes' glow / depth of field and colour; the fog and brightness fits (Mission 20's street, the cutscenes).
- Nevan's V0x38e dome, the model elements' blend (Geryon's missiles' V0xea / V0x36f / V0xfc and G0x215 too: their
  elements read, M23's blue cloud alpha-blended draws as flat sheets in the port); Mission 19's mirror glow (E0x2e0's scroll; tried, docs/NATIVE_FX.md).
- The enemies' round shadow sizes (CEfcShadow's caller not found; docs/NATIVE_FX.md); the light's direction.
- The Bloody Palace's remaining blend and particle differences.

## Accepted

Everything else in StandIns.md: by design (the PSP's own save screens, Best floor's sidecar), or internal numbers and
readings a player can't see (hit shapes, model blend bits, the held guard, Royalguard's internals, the bosses' and
chessmen's decoded-but-inferred fields, rooms data, motions picked by reading, timing estimates in Missions 6, 14, 15,
16 and the Secret Missions, Lady's and the ending street's internals).
