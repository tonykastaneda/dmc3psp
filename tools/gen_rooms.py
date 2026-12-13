#!/usr/bin/env python3
"""Rooms for the missions, from the player's disc: ROOM_xxx.BIN stages and rooms_runtime.h.

A stage's data slot (the one after it) holds:
  a text chunk   doors: BoxIn (centre, size), NextRoom, NextPosId, Type, and Mission conditions
  POS            player starts, one for each NextPosId
  EST            the encounter scripts, as bytecode. After a 0x20 header, a table at the end holds
                 n groups x 5 difficulties (Easy, Normal, Hard, Very Hard, Dante Must Die) of offsets
                 into the ops; each runs up to the next offset in the table. Ops:
                   12[rank]                      heads a set (3, 5, 10: seems to be the enemies' rank)
                   2[class, ?] then 3[x, y, z]   spawn
                   9[1, frames]                  wait
                   9[0, n, frames]               wait until n or fewer are alive, then wait
                   0[]                           end of a thread
                 Others (5 facing, 7, 8, 13, 20, 32) aren't used yet.

Which groups a room runs in a mission isn't read from the game yet: MISSIONS below says, chosen by
matching what the HD Collection spawned and the walkthrough. See docs/GAME_FLOW.md.
"""
import argparse
import math
import re
import struct
import subprocess
import sys
from pathlib import Path

from dmc3_image import AfsArchive, Iso9660
from prepare_stage import pac_entries
import gimmicks

# How many light hits a breakable takes: its vital over about what one light hit does (a Pride's 250 is 6 hits,
# an estimate already). Red orb crystals run on their own clock and payout (main.c crystals_update, decoded); their
# hits and orbs here are unused.
VITAL_PER_HIT = 42.0
CRYSTAL_HITS, CRYSTAL_ORBS = 10, 10

# Stage slots (stNNN.pac); the room's data is the next slot.
# Which of a room's story pieces (gimmicks.story_tag) show, by mission: {room: [(first mission, last mission,
# sets shown)]}; the room's other tagged sets are hidden then. From the event scripts' on-enter switches
# (EventTbl03 room 6: all off, then on by its counter). 006 before Cerberus wakes: his ice (102), the upper fence
# (104) and the ice (109). After he's beaten (counter 2): the entrance ice (100), his broken ice (103), the fence.
# Mission 4's script has no room 6, so the room stays as Mission 3 left it.
STORY = {"006": [(1, 3, (102, 104, 109)), (4, 20, (100, 103, 104))]}
# 210, the Sunken Opera House: EventTbl09 switches STAY 150 off on entry (gimmick_cmd10 [150, 0]).
STORY["210"] = [(9, 20, ())]
STORY["436"] = [(21, 21, ())]  # EventTbl21 +0x53a0: Nevan's white STAY 150 sheet is off here too.
# COLLISION sets that belong to a story piece of the same number: 122's rubble (STAY 100) and its three walls
# in front of the door to 127, which the Mute Goddess blasts away in Mission 6 (psp/testroom/mission6.c).
STORY_WALLS = {"122": (100,), "237": (201,)}   # 237: the wall behind its combat adjudicator
SLOTS = {"000": 272, "001": 276, "002": 280, "003": 284, "004": 288, "005": 292, "006": 296, "009": 308,
         "100": 324, "101": 328, "102": 332, "104": 340, "105": 344, "110": 364, "111": 368, "112": 372,
         "103": 336, "113": 376, "120": 404, "121": 408, "122": 412, "123": 416, "124": 420, "125": 424, "126": 428, "127": 432,
         # SE: the Jester's arenas follow st400 at 736, four slots a room. 422 is Mission 5's.
         "422": 824,
         # The Jester's later arenas: 448 (from 218, Mission 12's, group 1) and 449 (from 129, Mission 17's, group 2);
         # st447 isn't on the disc, so they're 924 and 928.
         "448": 924, "449": 928,
         "300": 680, "301": 684, "302": 688, "303": 692, "304": 696, "305": 700, "306": 704,
         "307": 708, "308": 712, "309": 716, "310": 720, "311": 724, "312": 728, "313": 732}
# Mission 7 (Upper Temen-ni-gru to the Peak of Darkness): room 1xx is GDATA 324 + 4 x (n - 100).
SLOTS.update({"114": 380, "115": 384, "127": 432, "134": 460, "135": 464, "136": 468, "137": 472, "138": 476,
              "142": 492, "144": 500})
# Mission 9 (Forbidden Land): room 2xx is GDATA 512 + 4 x (n - 200).
SLOTS.update({f"{n}": 512 + 4 * (n - 200) for n in range(201, 212)})
# Mission 11 (Forbidden Land 1F to the Torture Chamber).
SLOTS.update({f"{n}": 512 + 4 * (n - 200) for n in (212, 213, 214, 217, 239, 240)})
# Mission 13 route, including the optional rear/side rooms from EventTbl13.
SLOTS.update({str(n):512+4*(n-200) for n in (228,229,230,232,233,234,236,241)})
# Mission 14 (Forbidden Land 3F down to the Residential Area): 0xx is GDATA 272 + 4 x n.
SLOTS.update({f"{n}": 512 + 4 * (n - 200) for n in (221, 225, 231, 233, 235, 236, 237)})
SLOTS.update({"007": 300, "008": 304})
# Mission 16 (Central Temen-ni-gru 1 and 2): room 1xx is GDATA 324 + 4 x (n - 100).
SLOTS.update({f"{n}": 324 + 4 * (n - 100) for n in (106, 107, 108, 109, 116, 117, 118, 119, 146)})
# Mission 18 (the Netherworld): room 4xx is GDATA 736 + 4 x (n - 400).
SLOTS.update({f"{n}": 736 + 4 * (n - 400) for n in (400, 401, 402, 403, 406, 412, 413, 414, 415, 416, 417, 418, 419, 420)})
# The Secret Missions' rooms: st600-st611 (Secret Mission n is room 599 + n), two GDATA slots a room from 932.
SLOTS.update({f"{n}": 932 + 2 * (n - 600) for n in range(600, 612)})
SLOTS.update({"411":780, "012":320})  # Mission 20 arena and ending street.
# mission: first room, the door out of which ends it (None: clearing the script ends it), {room: groups}
MISSIONS = {
    1: ("000", None, {"000": [0, 1]}),
    # EventTbl02: clear group 0, then group 1, then the ground-level Vanguard (group 3).
    # Group 2 is the rooftop cinematic actor; group 4 is the cutscene-skip alternative to group 3.
    2: ("001", None, {"001": [0, 1, 3]}),
    # 002 66 Slum Avenue: the Enigmas, then the Seven Hells; 009 Bullseye; 004 Love Planet, the Hell Sloths.
    # 006's only group is one class-43 enemy (Cerberus).
    # From its event script (EventTbl03): 002 runs groups 2, 1, 0 as Dante moves along it, then 3 (the main
    # wave); 009 runs 2 on entry; 004 seals its doors and runs 1, then 0; 006 starts group 0 after demo 6.
    3: ("002", "100", {"002": [2, 1, 0, 3], "009": [2], "004": [1, 0], "006": [0]}),
    # Mission 4, from its event script (GDATA EventTbl04): 100 Chamber of Echoes -> 101 Entranceway -> 102 Living
    # Statue Room -> 103 Silence Statuary (its lift) -> 110 Incandescent Space -> 100 2nd floor -> 112 Endless
    # Infernum, falling into 104 Chamber of Sins -> back to 112 -> 111 Giantwalker Chamber (the Gigapede, class 41)
    # -> 110, where the Astronomical Board (item 36) ends it. 101's group isn't in the script: 0 is a guess.
    4: ("100", None, {"101": [0], "102": [1], "110": [0], "104": [0], "111": [0]}),
    # Mission 5, from EventTbl05 (GDATA 243): after demo 11 it starts in 111 at its start 2, where 7 Blood-goyles
    # (group 1, EST 32 = CEm014) lock the doors. Cleared, a door to 422 opens: the Jester (group 0, EST 62 =
    # CEm044). Beating him unlocks 111. Then 112 -> 100 -> 101 -> 102 (group 3: Enigmas and Gluttonies; the Soul
    # of Steel) -> back to 112, whose door to 113 the Soul of Steel opens -> 113 Surge of Fortunas, its lift
    # (groups 0-3, waves as it climbs) -> 120 Azure Garden (the Divinity Statue) -> 121 Firestorm Chamber: Agni
    # & Rudra (group 0, EST 45 = CEm027). Their fall clears the mission. 110 (groups 1, 0) is off the route.
    5: ("111", None, {"111": [1], "422": [0], "102": [3], "113": [0, 1, 2, 3], "110": [1], "121": [0]}),
    # Mission 6, from EventTbl06 (GDATA 244): 122 Mute Goddess' Chamber -> 123 Chamber of 3 Trials -> the trials 126
    # (Wisdom: group 0 only after a wrong doorway), 125 (Skill: group 0 once its Essence is taken) and 124 (Warrior:
    # group 0 under a barrier the two crest switches lift) -> 122, the Essences into the statue -> 127 The Dark
    # Corridor, whose area 0 (demo 15) clears it. When 126's and 125's groups run is psp/testroom/mission6.c's.
    6: ("122", None, {"124": [0], "125": [0], "126": [0]}),
    # Mission 7, from EventTbl07 (docs/GAME_FLOW.md): 127 (start 2) -> 114 -> 115 Divine Library (group 1, Damned
    # Pawns) -> 114 -> 134 -> 135 Skull Spire (group 0) -> 136 Tranquil Souls Room (group 0) -> 137 Lift Room ->
    # 100 -> 101 (groups 1, 2) -> 105 Cursed Skull Chamber (group 0) -> back up -> 135 -> 138 -> 142 -> 144 Peak of
    # Darkness: Vergil (group 0, EST 58). Demo 322 after him clears the mission.
    7: ("127", None, {"115": [1], "135": [0], "136": [0], "101": [1, 2], "105": [0], "144": [0]}),
    # EventTbl08: Heart/lungs are stage actors, woken by item 46 at 302 area 0.
    8: ("300", None, {"302": [0], "304": [0], "305": [0], "308": [0], "312": [0]}),
    # Mission 9, from EventTbl09 (GDATA 247): 201 Rotating Bridge -> 202 Provisions Storeroom (group 0, Arachnes, as
    # area 0 is crossed) -> 203 Subterranean Garden (the light beam opens seal 101 on its door to 204) -> 204 Subground
    # Water Vein -> 205 Rounded Pathway -> 206 Subterranean Lake -> 207 -> 208 (group 0 as item 47, the Ambrosia, is
    # taken) -> back to 206 -> 209 Limestone Cavern (group 0; the Ambrosia at the relief, area 0, opens door 1) ->
    # 210 Sunken Opera House: Nevan (group 0, EST 49). 204, 205 and 207 have no script section: their group 0 is a
    # guess from the walkthrough (Enigmas in 204, demons by the blades in 205 and 207).
    9: ("201", None, {"202": [0], "204": [0], "205": [0], "207": [0], "208": [0], "209": [0], "210": [0]}),
    # EventTbl10 (GDATA 248): return from Limestone Cavern with the Neo-Generator.
    10: ("209", None, {"209": [2], "205": [0], "202": [1], "207": [1]}),
    # Mission 11, from EventTbl11 (GDATA 249): 212 Gears of Madness (group 0, 2 Enigmas) -> 213 Altar of Evil Pathway
    # (group 1, Soul Eaters) -> 214 Altar of Evil (the slide blocks, then group 2: a Hell Vanguard and Soul Eaters;
    # psp/testroom/mission11.c) -> 239 the Temperance Wagon -> (216, the wagon ride: a stand-in, see EXTRA_DOORS) ->
    # 240 -> 217 Torture Chamber: Beowulf (group 0, EST 51).
    11: ("212", None, {"212": [0], "213": [1], "214": [2], "217": [0], "216": [0, 1]}),
    13: ("229", None, {"229": [0], "241": [0], "234": [0]}),
    20: ("411", None, {"411": [0], "012": [0]}),
    # Mission 14, from EventTbl14 (GDATA 252): 237 Lair of Judgement Ruins (its combat adjudicator opens door 0) -> 235
    # Underwater Elevator -> 225 Subterranean Lake -> 231 Top Obsidian Path -> 233 Vestibule -> 214 Altar of Evil (group
    # 0 on entry) -> 239 -> (the wagon) -> 240 -> 236 Hell's Highway (the chessmen, groups 2-6) -> 221 Subterranean
    # Garden -> 204 Subground Water Vein (its blue light, door 0, to 007) -> 007 Love Planet -> 008 13th Avenue, whose
    # area 0 plays demo 326 and clears it (psp/testroom/mission14.c). The route between the script's rooms is the
    # walkthrough's, matched by door links.
    14: ("237", None, {"214": [0], "236": [2, 3, 4, 5, 6]}),
    # Mission 16, from EventTbl16 (GDATA 254): 106 Sun & Moon Chamber -> 108 -> 109 Waking Sun Chamber (the Golden Sun,
    # item 56; group 1 as it's taken: 2 Damned Rooks, EST 29) -> 105 Cursed Skull Chamber (group 1) -> 102 Living Statue
    # Room (group 2: 2 Enigmas, 4 Blood-goyles) -> 146 Chamber of Sins (the Onyx Moonshard, item 55; group 0: 4 of EST
    # 38, 1 of EST 36) -> back to 106, both set at area 1, door 0 opens -> 107 -> 118 -> 117 -> 111 -> 116 -> 115 The
    # Divine Library: Lady (group 0, EST 55). The route between the script's rooms is by door links.
    16: ("106", None, {"105": [1], "109": [1], "102": [2], "146": [0], "115": [0]}),
    # Mission 18, from EventTbl18 (GDATA 256): 400 Unsacred Hellgate -> 401 Damned Chess Board (group 0, the chessmen) ->
    # 402 Road to Despair (group 0: 2 Fallen) -> 403 Lost Souls Nirvana, the hub: its doors 0-8 lead to the bosses in
    # 412-420 (Cerberus, Gigapede, Agni & Rudra, Nevan, Beowulf, Geryon, Doppelganger, Leviathan's heart, two Hell
    # Vanguards). Each beaten lights its cell on the bingo board (BINGO 888); a line of them opens the mirror (GATE 501)
    # to 406, demo 50 and Mission Clear (psp/testroom/mission18.c).
    18: ("400", None, {"401": [0], "402": [0], "412": [0], "413": [0], "414": [0], "415": [0], "416": [0], "417": [0],
                       "418": [0], "419": [0], "420": [0]}),
}
# The Secret Missions' fights (group 0 of each room's EST; 603's four waves ride its lift). They're entered from
# any mission's host room (psp/testroom/secret_missions.c), so every mission carries them.
SECRET_GROUPS = {"600": [0], "601": [0], "602": [0], "603": [0, 1, 2, 3], "607": [0]}
for _first, _end, _sets in MISSIONS.values():
    _sets.update(SECRET_GROUPS)
# Where a mission starts in its first room, when not at start 0.
FIRST_START = {5: 2, 7: 2, 10: 2, 11: 1, 14: 1}
# A mission cleared by a room's fight being over (its boss), not a door or an item.
CLEAR_ROOMS = {5: "121", 7: "144", 8: "302", 9: "210", 10: "211", 11: "217", 13: "234"}   # 9: Nevan (the game then plays demo 24 by 210's door 1)
OP_SPAWN, OP_WAIT, OP_WAIT_ALIVE, OP_PARAM, OP_SUMMON_LIMIT, OP_WAIT_AREA, OP_MAZE_CLEAR = range(7)
# Divinity Statues: where the event scripts open the shop (op 7a after examining in an EVE area). Mission 3's
# is in 13th Avenue, area 0 of room 005's EVE chunk (its four corners average to this). Rooms whose EVE chunk has
# a statue area (type 5, as 120's Azure Garden) are added from it (parse_shop_area).
SHOPS = {"005": (5211.4, 780.7, 1539.8)}
# Lifts that work: 103's carries Dante up to the door into 110 in Mission 4. Others aren't on a route yet.
LIFT_ROOMS = {"103", "113", "603"}   # 603: Secret Mission 4's elevator
# Where a lift rises to when the room has no door above it: 603, Secret Mission 4, to its EVE area 3 (y 4225).
LIFT_TOPS = {"603": 4225.0}
# Elevators that run both ways in one mission: (mission, low, high, the item that must be used first or -1).
# Mission 7's: 137's goes down to its door into 100 (at -700) once the Orihalcon powers it; 100's runs from the
# floor to start 5 (5750), under its door back to 137. The heights are the doors' and starts' [inferred].
ELEVATORS = {"137": (7, -650.0, -200.0, 43), "100": (7, 0.0, 5750.0, -1),
             "219": (15, 286.0, 1300.0, -1)}
# Rooms whose CATAPULT sets (super jump pads) work: 114 Heavenrise Chamber's six, 3000 apart.
CATAPULT_ROOMS = {"114", "119"}
# A mission that ends on an item instead of a door: room, the item's place (the room's ITM chunk), and the
# room whose fight must be over first.
GOALS = {4: ("110", (1517.4, 838.0, 417.3), "111")}
# Doors that stay shut until another room's fight is over, as the event script's flags do:
# (mission, room, the door's next room, the room that must be cleared).
GATES = [
    (4, "100", "112", "110"),   # the 2nd floor's way on opens after Incandescent Space (flag 0)
    (4, "100", "110", "111"),   # Incandescent Space is reached by 103's lift first
    (4, "112", "111", "104"),   # Endless Infernum's seal holds until the Chamber of Sins (flag 6)
    (4, "110", "111", "111"),   # the Giantwalker Chamber is entered from 112's side
    (4, "112", "113", "999"),   # not part of Mission 4
    (4, "111", "422", "999"),   # the Jester's door is Mission 5's
    (5, "111", "112", "422"),   # 111 unlocks when the Jester's beaten (flag 2)
    (5, "111", "110", "422"),
]
# Key items (CItemKey) and where they're used, from EventTbl05: item ids 36 Astronomical Board, 37 Vajura, 39 Soul
# of Steel. A key item's place is its record in the room's ITM chunk (20 bytes: id, x, y, z, a word); a use spot
# is the EVE area the script checks (sw_in_area n, examine, sw_item_got id == 1, then take_item id).
START_ITEMS = {5: [36]}   # Mission 5 begins with Mission 4's Astronomical Board
# (mission, item, room it lies in, the item that must be used before it shows). The Vajura shows once the Board's
# set in 100 and the Soul of Steel once the Vajura's set in 102: the script reveals them with gimmicks (100's
# 200/201/400, 102's 100-104) that aren't converted, so they simply appear [inferred from the script's order].
KEY_ITEMS = [(5, 37, "100", 36), (5, 39, "102", 37), (8, 46, "305", -1)]
# (mission, item, room, EVE area index).
ITEM_USES = [(5, 36, "100", 3), (5, 37, "102", 0), (5, 39, "112", 1), (8, 46, "302", 0)]
# Mission 7 (EventTbl07, the walkthrough): 43 the Orihalcon Fragment (115, under a Damned Pawn), 44 the Siren's
# Shriek (136, dropped by its statue), 45 the Crystal Skull (105). The port lays them out from the start.
KEY_ITEMS += [(7, 43, "115", -1), (7, 44, "136", -1), (7, 45, "105", -1)]
# Mission 7: the Orihalcon at 137's lift panel (area 0), the Siren's Shriek at 100's crimson flame (area 2), the
# Crystal Skull at 135's skull pillar (area 0).
ITEM_USES += [(7, 43, "137", 0), (7, 44, "100", 2), (7, 45, "135", 0)]
# A room whose fight waits for an item to be picked up: 102's group 3 starts as the Soul of Steel's taken
# (block 1: sw_item_got 39 == 1, door_lock, spawn_group 3).
ITEM_HOLDS = [(5, "102", 39), (7, "105", 45)]   # 105: its fight starts as the Crystal Skull is taken
# Sets an item's use takes away: the Vajura opens 102's cage round the Soul of Steel (STAY 100-103 slide aside,
# gimmick_cmd2c, and COLLISION 104 goes, gimmick_cmd10). The port hides them instead of moving them. 100's STAY
# 400 (the Vajura on its stand) is above the story tags' range, so it stays after the Vajura's taken.
ITEM_OPENS = [(5, "102", 37, [100, 101, 102, 103, 104])]
# Doors that stay shut until an item's used: 112's door 2 (to 113) is enabled by the Soul of Steel.
ITEM_GATES = [(5, "112", "113", 39)]
# Mission 7: 137's lift down needs the Orihalcon; 100's doors to 101 the Siren's Shriek (door 4, door_enable);
# 135's door 2 (to 138) the Crystal Skull (door_disable 2 until it's set).
ITEM_GATES += [(7, "137", "100", 43), (7, "100", "101", 44), (7, "135", "138", 45)]
# Mission 9: the Ambrosia (47) lies on 208's altar; taking it starts 208's fight (block 1); used at 209's relief
# (area 0) it enables door 1, into 210.
KEY_ITEMS += [(9, 47, "208", -1)]
ITEM_HOLDS += [(9, "208", 47)]
ITEM_USES += [(9, 47, "209", 0)]
ITEM_GATES += [(9, "209", "210", 47)]
# Mission 16: taking each sphere puzzle's reward starts its room's fight. Using both in room 106 unlocks room 107.
KEY_ITEMS += [(16, 56, "109", -1), (16, 55, "146", -1)]
ITEM_HOLDS += [(16, "109", 56), (16, "146", 55)]
ITEM_USES += [(16, 56, "106", 1), (16, 55, "106", 1)]
ITEM_GATES += [(16, "106", "107", 56), (16, "106", "107", 55)]
# Mission 10: Stone Mask at 209, Neo-Generator beyond the lake bridge.
KEY_ITEMS += [(10, 48, "209", -1), (10, 49, "206", 48)]
# Spiral is offered at room 206's rifle stand (STAY 500's effect position, inside EVE area 1).
KEY_ITEMS += [(m, 31, "206", -1, (11603.0, 3899.0, 4575.0)) for m in (9, 10)]
ITEM_USES += [(10, 48, "206", 0), (10, 49, "201", 1)]
ITEM_OPENS += [(10, "206", 48, [101])]
ITEM_GATES += [(10, "201", "211", 49)]
# Mission 13: item 51 from the crystal puzzle, used at 232's seal.
KEY_ITEMS += [(13,51,"233",-1)]
# Weapons and a style picked up (player.c own_items gives them; docs/GAME_FLOW.md "What Dante owns"). None has an ITM
# record, so each lies at a place given here. Mission 3: the Shotgun, 003's STAY 300 (2168, 183, 1624), behind the
# blue seal (EventTbl03 room 3 blocks 4 and 5: give_item 29, gimmick 300 off). Mission 6: Artemis on the statue's
# stand in 122 (STAY 200, "the laser and its stand"; its area 0's middle), shown once the third Essence is set
# (mission6.c). Mission 12's Quicksilver isn't laid: the script gives it straight after Geryon (228: wait 30,
# give_item 34), as main.c does.
KEY_ITEMS += [(3, 29, "003", -1, (2168.0, 183.0, 1624.0)), (6, 30, "122", -1, (2551.0, 400.0, 2505.0))]
ITEM_USES += [(13,51,"232",0)]
ITEM_GATES += [(13,"232","234",51)]
ITEM_OPENS += [(13,"232",51,[100])]
# Doors that aren't in a room's door list: 142's area 0 plays demo 17, whose AFTER_DEMO is goto_room 144, 0.
# (room, box centre and full sizes as BoxIn, next room, its start)
EXTRA_DOORS = {"142": [((5521.5, 3701.0, 3503.5, 101.0, 2000.0, 601.0), "144", 0)]}
# Mission 11: 239's area 0 boards the wagon (its door 1, to 216 start 0, is an event door): the ride (216's TRUCK set,
# psp/testroom/wagon.c; its groups 0 then 1), then 240's start 3 (mission11.c m11_room_done). Mission 14 still skips it.
EXTRA_DOORS["239"] = [((3005.5, 1451.0, 3527.5, 263.0, 3000.0, 131.0), "216", 0, 11, 11),
                      ((3005.5, 1451.0, 3527.5, 263.0, 3000.0, 131.0), "240", 3, 14, 14)]   # Missions 11 and 14

# ---- Mission 12, "Hunter and hunted", from EventTbl12 (GDATA 250; docs/GAME_FLOW.md). After demo 31 it starts in 217
# (Torture Chamber) at start 1 -> 240 -> the Temperance Wagon ride (216: the wagon's waves 2-4) -> 239 -> 214 (group 1)
# -> 213 Altar of Evil (group 0) -> 212 (group 2) -> 211 Gears of Madness (group 0) -> 201 The Rotating Bridge -> 218
# -> 228 Underground Arena: Geryon (group 0, EST 50 = CEm029; psp/testroom/geryon_boss.c), whose fall clears it.
# 201's bridge as in Mission 10: item 50 (given in 217) at EVE area 2 turns it, area 3 toggles it (mission10.c).
ITEM_USES += [(12, 50, "201", 2)]
SLOTS.update({"211": 556, "212": 560, "213": 564, "214": 568, "216": 576, "217": 580, "218": 584, "228": 624,
              "239": 668, "240": 672})
MISSIONS[12] = ("217", None, {"214": [1], "213": [0], "212": [2], "211": [0], "216": [2, 3, 4], "228": [0], "448": [1]})
FIRST_START[12] = 1
CLEAR_ROOMS[12] = "228"
# 218's door 4 leads to the Jester's second encounter (448, group 1: its spawn record's op 8 (0, 1)); the script
# disables it once he's beaten (flag 4).
# 240's door into the ride (216) is a box the wagon carries Dante into: here, a box on the wagon at start 0.
# Mission 18: the Netherworld's rooms are joined by GATE sets (mirrors), not doors: each one's place and next room
# (next00 room, start). A box 400 across and 800 high round it stands in for stepping into it.
EXTRA_DOORS["400"] = [((2300.0, 1050.0, -1075.0, 400.0, 800.0, 400.0), "401", 0, 18, 18)]
EXTRA_DOORS["401"] = [((2500.0, -50.0, 3400.0, 400.0, 800.0, 400.0), "402", 0, 18, 18)]
EXTRA_DOORS["402"] = [((2271.0, 1638.0, -1580.0, 400.0, 800.0, 400.0), "403", 0, 18, 18)]
EXTRA_DOORS["240"] = [((6400.0, 1500.0, 7001.0, 500.0, 400.0, 500.0), "216", 1, 12, 12)]   # Mission 12's wagon only

# ---- Mission 15, "The gatecrasher", from EventTbl15 (GDATA 253; docs/GAME_FLOW.md). After demo 41 it starts in 222
# Upper Subterran Garden at start 1 (group 0: 2 Fallen, EST 29) -> 202 (group 2: 3 Arachnes) -> 219 Devilsprout Lift
# -> 200 (its flame portal enables 202's) -> 219 -> 202, whose portal turns the coloured doors -> 212 (group 3:
# 3 Blood-goyles) -> 213 (group 2: 4 Dullahans; Orihalcon Fragment 52) -> 212 -> 227 -> 208 (fragment 53) -> 227
# -> 226 -> 224 (group 0: 2 Soul Eaters; fragment 54) -> 226 -> 211 -> 219: the three fragments at its control (area
# 0) raise the lift (area 1) to 106, where demo 42 clears the mission. The coloured doors: psp/testroom/mission15.c.
SLOTS.update({"200": 512, "219": 588, "222": 600, "224": 608, "226": 616, "227": 620, "106": 348})
MISSIONS[15] = ("222", None, {"222": [0], "202": [2], "212": [3], "213": [2], "224": [0]})
FIRST_START[15] = 1
CLEAR_ROOMS[15] = "106"   # demo 42 plays in 106's area 0, a few steps from where the lift arrives
KEY_ITEMS += [(15, 52, "213", -1), (15, 53, "208", -1), (15, 54, "224", -1)]
ITEM_USES += [(15, 52, "219", 0), (15, 53, "219", 0), (15, 54, "219", 0)]
ITEM_GATES += [(15, "219", "106", 52), (15, "219", "106", 53), (15, "219", "106", 54)]
# Room 219's lift is generated from set 100 and uses its authored door 4 at the top.

# ---- Mission 17, "Inner-demons", from EventTbl17 (GDATA 255; docs/GAME_FLOW.md). After demo 46 it starts in 133 at
# start 1 -> 128 God-cube Chamber (its cubes up to door 2) -> 129 Tri-sealed Antechamber -> 132 Trial of Wisdom (group 0:
# 3 Dullahans) -> 131 Trial of Skill (its red pod, a CATAPULT, up to door 1) -> 140 Pitch-Black Void -> 141 Skull Spire
# (group 0: 4 Abyss, EST 24) -> 138 Moonlight Mile -> 143 Dark-pact Chamber: area 0 plays demo 47 -> 139 Apparition
# Incarnate: the Doppelganger (group 0, EST 52 = CEm034; psp/testroom/doppelganger_boss.c) -> demo 48, 139's middle ->
# 143 start 2: area 1 clears the mission. 130 (Trial of the Warrior, group 0), 121 (group 1) and 449 are side trips.
SLOTS.update({"128": 436, "129": 440, "130": 444, "131": 448, "132": 452, "133": 456, "139": 480, "140": 484,
              "141": 488, "143": 496})
MISSIONS[17] = ("133", None, {"132": [0], "141": [0], "139": [0], "130": [0], "449": [2]})   # 449: the Jester's third
FIRST_START[17] = 1
CATAPULT_ROOMS.add("131")
# 143's area 1 (block 3: counter 0 is 1 after the Doppelganger, sw_in_area 1 -> mission_clear): walk into it.
GOALS[17] = ("143", (5028.1, 4185.0, 3539.2), "139")

# ---- Mission 19, "Forces collide", from EventTbl19 (GDATA 257; docs/GAME_FLOW.md). After demo 51 it starts in 406 Room
# of Fallen Ones (group 0: 5 Abyss) -> 405 Nirvana of Illusions (group 0: Abyss; the green mirrors) -> 404 Infinity
# Nirvana (group 0, the hourglass; the Samsara, item 57) -> (403 Lost Soul Nirvana, 406, back) -> 405: the Samsara at
# the golden statue (area 0) opens the window (door 1) -> 408 End of the Line -> demo 52 -> 421 Forbidden Nirvana:
# Arkham (group 0, EST 53; group 1 after demo 53 is his second round, with Vergil; psp/testroom/arkham_boss.c), whose
# defeat (demo 328) clears the mission.
SLOTS.update({f"{n}": 736 + 4 * (n - 400) for n in (403, 404, 405, 406, 408, 421)})
MISSIONS[19] = ("406", None, {"406": [0], "405": [0], "404": [0], "421": [0]})
CLEAR_ROOMS[19] = "421"
KEY_ITEMS += [(19, 57, "404", -1)]
ITEM_USES += [(19, 57, "405", 0)]
ITEM_GATES += [(19, "405", "408", 57)]   # area 1's floor is the slope at 4185
# The mirror positions are the rooms' GATE sets. Their trigger boxes begin on the corresponding walkable floors.
EXTRA_DOORS["404"] = [((2395.6, 0.0, 940.6, 400.0, 800.0, 400.0), "403", 1, 19, 19)]
EXTRA_DOORS["403"] = [((4150.0, 3980.0, 1225.0, 300.0, 800.0, 300.0), "406", 0, 19, 19)]
EXTRA_DOORS["406"] = [((2500.0, 0.0, 2200.0, 400.0, 800.0, 240.0), "405", 0, 19, 19)]
# Seals a room's crest switch takes down (CStageSetSwitch / CStageSetSeal, docs/BAR_CRANK_SPEC.md): EventTbl03
# room 3 binds switch 100 to flag 32 and puts seal 200, blue, on door 1 (to 004). (mission, room, switch set,
# seal set, the door's next room, colour 0 red / 1 blue / 2 purple.)
SWITCH_SEALS = [(3, "003", 100, 200, "004", 1)]
# Mission 9's 203: seal 101 on the door to 204 (door_attach_seal [101, 1, 1, 1]) goes when the light-beam puzzle
# (CRYSTAL 102) is solved, flag 34 (main.c: secret_missions.c's crystal code); crest switch 100 is its reset panel.
SWITCH_SEALS += [(9, "203", 100, 101, "204", 1)]
SWITCH_HIT = ((0.0, 0.0, -20.0), 60.0)                  # sphere: local centre, radius (CStageSetSwitch +0x7c0)
SEAL_BOX = ((0.0, 0.0, -50.0), (200.0, 180.0, 50.0))   # local centre, half sizes (CStageSetSeal +0xfc0, layout inferred)
SEAL_BOARD = (154.8, -218.1, 203.7)                     # model 17: half width, bottom, top


def write_secret_orbs(iso_path, out):
    """Secret Mission 6's red orbs: every record in 605's ITM chunk (20 bytes: id, x, y, z, a word)."""
    with Iso9660(iso_path) as iso:
        afs = AfsArchive(iso, "GDATA.AFS")
        entry = afs.entries[SLOTS["605"] + 1]
        data = pac_entries(iso.read_file("GDATA.AFS", entry["offset"], entry["size"]))
    chunk = next(c for c in data if c and c[:4] == b"ITM\0")
    recs = [struct.unpack_from("<I3f", chunk, 0x10 + i * 20) for i in range(struct.unpack_from("<H", chunk, 6)[0])
            if 0x10 + i * 20 + 20 <= len(chunk)]
    out.write_text("/* Generated from the player's disc by tools/gen_rooms.py (write_secret_orbs): room 605's items. */\n"
                   f"#define SECRET_ORB_COUNT {len(recs)}\n"
                   "static const float secret_orbs[SECRET_ORB_COUNT][3] = {"
                   + ",".join(f"{{{x:.1f}f,{y:.1f}f,{z:.1f}f}}" for _, x, y, z in recs) + "};\n")


# Secret Mission 12's blocks (st611): every set with a hit box drawn from models 0-32, and the tag prepare_stage.py
# gives the moving ones' batches (BLOCK_TAG + set number) so the runtime can pose them.
BLOCK_ROOM, BLOCK_TAG = "611", 160
# The rooms whose blocks run so: st611 and Mission 17's 128, the God-cube Chamber (its cubes are the same sets).
BLOCK_ROOMS = ("611", "128")


def block_sets(game_text, pnst):
    """[(set, motion or None)] for st611's blocks; motion is gimmicks.set_motion's, one bone only."""
    out = []
    for s in gimmicks.parse_game(game_text):
        if s["kind"] not in ("STAY", "DUMMY") or s["box"] is None or s["model"] is None or s["model"] > 32:
            continue
        m = gimmicks.set_motion(pnst, s["model"])
        if m and len(m[2]) > 6:
            m = None
        out.append((s, m))
    return out


def write_blocks(iso_path, out):
    """st611's blocks for psp/testroom/blocks.c: place, hit box, and each moving one's channels (keys as changes from
    frame 0, a 1200-frame loop), from the room's own PNST (gimmicks.set_motion)."""
    rows, keys, chans = [], [], []
    for room in BLOCK_ROOMS:
      with Iso9660(iso_path) as iso:
        afs = AfsArchive(iso, "GDATA.AFS")
        slot = SLOTS[room]
        stage = pac_entries(iso.read_file("GDATA.AFS", afs.entries[slot]["offset"], afs.entries[slot]["size"]))
      game = next((c for c in stage if c[:6] == b"# GAME"), b"").decode("latin1").replace("\r", "")
      for s, m in block_sets(game, stage[5]):
        pts = [v[:3] for tri, _ in gimmicks.model_triangles(gimmicks.models(stage[5])[s["model"]]) for v in tri]
        if not pts:
            continue
        centre = m[1] if m else tuple((min(q[k] for q in pts) + max(q[k] for q in pts)) / 2 for k in range(3))
        pivot = m[0] if m else centre
        first_chan = len(chans)
        for axis, ks in (m[2] if m else []):
            chans.append(f"{{{axis},{len(keys)},{len(ks)}}}")
            keys += [f"{{{f},{v:.3f}f}}" for f, v in ks]
        box = s["box"]
        rows.append(f"{{{int(room)},{s['number']},{BLOCK_TAG + s['number'] if m else 0},{first_chan},{len(chans) - first_chan},"
                    f"{{{pivot[0]:.1f}f,{pivot[1]:.1f}f,{pivot[2]:.1f}f}},{{{centre[0] + box[0]:.1f}f,{centre[1] + box[1]:.1f}f,{centre[2] + box[2]:.1f}f}},"
                    f"{{{box[3]:.1f}f,{box[4]:.1f}f,{box[5]:.1f}f}}}}")
    lines = ["/* Generated from the player's disc by tools/gen_rooms.py (write_blocks): st611's and 128's blocks. */",
             "typedef struct { short frame; float value; } BlockKey;",
             "typedef struct { short axis, first, count; } BlockChannel;   /* axis 0-2 move x/y/z, 3-5 turn x/y/z */",
             "typedef struct { short room, number, tag, first, count; float pivot[3], centre[3], half[3]; } BlockSet;",
             f"#define BLOCK_SET_COUNT {len(rows)}", f"#define BLOCK_CHANNEL_COUNT {len(chans)}", f"#define BLOCK_KEY_COUNT {len(keys)}",
             "static const BlockSet block_sets[BLOCK_SET_COUNT] = {" + ",\n".join(rows) + "};",
             "static const BlockChannel block_channels[BLOCK_CHANNEL_COUNT] = {" + ",".join(chans) + "};",
             "static const BlockKey block_keys[BLOCK_KEY_COUNT] = {" + ",".join(keys) + "};", ""]
    out.write_text("\n".join(lines))


# Mission 19's hourglass in 404 (st404): its parts by model, each tagged HOURGLASS_TAG + model by prepare_stage.py so
# psp/testroom/mission19.c can pose them, with the SET each belongs to (the room's # GAME): 100 the frame (models 0,
# 1), 103 the sphere (3), 101 the sand (6-8), 102 the sand of the turned glass (18-20). EventTbl19 drives the sets by
# number (gimmick_cmd10 hides one, cmd0c shows it, cmd2c [set, motion, ...] plays its motion).
HOURGLASS_ROOM, HOURGLASS_TAG = "404", 170
HOURGLASS_MODELS = ((0, 100), (1, 100), (3, 103), (6, 101), (7, 101), (8, 101), (18, 102), (19, 102), (20, 102))
HOURGLASS_MOTIONS = 3


def scm_bind(pnst, model):
    """A model's SCM node records as bound: [(translation, rotation)] (32 bytes each: x, y, z, its length, rx, ry,
    rz, 0)."""
    scm = gimmicks.pnst_slot(pnst, 10 * model)
    nodes = scm[0x11]
    block = struct.unpack_from("<I", scm, 0x1C)[0]
    table = struct.unpack_from("<4I", scm, block)[3]
    recs = [struct.unpack_from("<8f", scm, block + table + r * 32) for r in range(nodes)]
    return [(r[0:3], r[4:7]) for r in recs]


def mot_end(pnst, model, index):
    """The end frame of a prop's motion `index` (its MOT header), where a looped one starts again."""
    from mot_ps2 import parse_mot
    pac = gimmicks.pnst_slot(pnst, 10 * model + 1)
    entries = struct.unpack_from(f"<{struct.unpack_from('<I', pac, 4)[0]}I", pac, 8)
    return int(parse_mot(pac[entries[index]:])["end_frame"])


def write_hourglass(iso_path, out):
    """st404's hourglass parts for mission19.c: motions 0-2 of each from the room's PNST (gimmicks.set_motion_bones);
    0 the run of the sand (looped), 1 a still pose (the fight over), 2 the turn as the sand runs out. Bone 1 turns
    the whole part (the frame and sand spin, the sphere rolls) about its place; bone 2, the sand's own, moves and
    scales it about its place. Each value is a change from the node's bound pose in the SCM, the pose the mesh is
    baked in (turns and moves its difference, scales its ratio to 1), so every motion of a part shares one base."""
    with Iso9660(iso_path) as iso:
        afs = AfsArchive(iso, "GDATA.AFS")
        slot = SLOTS[HOURGLASS_ROOM]
        stage = pac_entries(iso.read_file("GDATA.AFS", afs.entries[slot]["offset"], afs.entries[slot]["size"]))
    rows, motions, chans, keys = [], [], [], []
    for model, set_number in HOURGLASS_MODELS:
        bind = scm_bind(stage[5], model)
        p1 = p2 = None
        refs = []
        for index in range(HOURGLASS_MOTIONS):
            bones = gimmicks.set_motion_bones(stage[5], model, index)
            if not bones:
                refs.append(-1)
                continue
            if p1 is None:
                p1 = bones[1][0] if 1 in bones else (0.0, 0.0, 0.0)
                p2 = bones[2][0] if 2 in bones else p1
            first, end = len(chans), max(1, mot_end(stage[5], model, index))
            for bone, wanted in ((1, (3, 4, 5)), (2, (0, 1, 2, 6, 7, 8))):
                if bone not in bones or (bone == 2 and model == 3):
                    continue
                for axis, ks in bones[bone][1]:
                    if axis not in wanted:
                        continue
                    base = 1.0 if axis >= 6 else bind[bone][1][axis - 3] if axis >= 3 else bind[bone][0][axis]
                    vals = [(f, v / base if axis >= 6 else v - base) for f, v in ks]
                    if all(abs(v - (1.0 if axis >= 6 else 0.0)) < 1e-4 for _, v in vals):
                        continue   # as bound throughout
                    chans.append(f"{{{axis},{len(keys)},{len(vals)}}}")
                    keys += [f"{{{f},{v:.4f}f}}" for f, v in vals]
            refs.append(len(motions))
            motions.append(f"{{{first},{len(chans) - first},{end}}}")
        p1 = p1 or (0.0, 0.0, 0.0)
        p2 = p2 or p1
        rows.append(f"{{{model},{set_number},{HOURGLASS_TAG + model},{{{','.join(map(str, refs))}}},"
                    f"{{{p1[0]:.1f}f,{p1[1]:.1f}f,{p1[2]:.1f}f}},{{{p2[0]:.1f}f,{p2[1]:.1f}f,{p2[2]:.1f}f}}}}")
    lines = ["/* Generated from the player's disc by tools/gen_rooms.py (write_hourglass): Mission 19's hourglass. */",
             "typedef struct { short frame; float value; } HourglassKey;",
             "typedef struct { short axis, first, count; } HourglassChannel;   /* 0-2 move, 3-5 turn, 6-8 scale */",
             "typedef struct { short first, count, end; } HourglassMotion;   /* its channels; its last frame */",
             "typedef struct { short model, set, tag, motion[%d]; float pivot[3], pivot2[3]; } HourglassPart;   "
             "/* motion: -1 none */" % HOURGLASS_MOTIONS,
             f"#define HOURGLASS_MOTION_KINDS {HOURGLASS_MOTIONS}",
             f"#define HOURGLASS_PART_COUNT {len(rows)}", f"#define HOURGLASS_MOTION_COUNT {len(motions)}",
             f"#define HOURGLASS_CHANNEL_COUNT {len(chans)}", f"#define HOURGLASS_KEY_COUNT {len(keys)}",
             "static const HourglassPart hourglass_parts[HOURGLASS_PART_COUNT] = {" + ",\n".join(rows) + "};",
             "static const HourglassMotion hourglass_motions[HOURGLASS_MOTION_COUNT] = {" + ",".join(motions) + "};",
             "static const HourglassChannel hourglass_channels[HOURGLASS_CHANNEL_COUNT] = {" + ",".join(chans) + "};",
             "static const HourglassKey hourglass_keys[HOURGLASS_KEY_COUNT] = {" + ",".join(keys) + "};", ""]
    out.write_text("\n".join(lines))


def write_crystals(iso_path, out):
    """CStageSetCrystal's eight layouts (the light-beam puzzles: Mission 9's 203, Secret Mission 10's 609), read from
    the player's SLUS_213.61: the pointers at 0x5bef40, each to up to 24 records {type, dir, x, y} (shorts; type 0
    the start, 1 the end, 2 a relay, 3 the cover, 4 the end of the list). FUN_0041f460 lays them out, FUN_0041fbf0
    runs the beam."""
    with Iso9660(iso_path) as iso:
        elf = iso.read_file("SLUS_213.61", 0, iso.files["SLUS_213.61"]["size"])
    phoff, count = struct.unpack_from("<I", elf, 0x1c)[0], struct.unpack_from("<H", elf, 0x2c)[0]
    segs = [struct.unpack_from("<6I", elf, phoff + k * 32) for k in range(count)]
    def off(va):
        return next(o + va - v for t, o, v, p, fs, ms in segs if t == 1 and v <= va < v + fs)
    rows = []
    for layout, ptr in enumerate(struct.unpack_from("<8I", elf, off(0x5bef40))):
        recs = []
        for j in range(24):
            kind, direction, x, y = struct.unpack_from("<4h", elf, off(ptr) + 8 * j)
            if kind == 4:
                break
            recs.append(f"{{{kind},{direction},{x},{y}}}")
        rows.append("{" + str(len(recs)) + ",{" + ",".join(recs or ["{0,0,0,0}"]) + "}}")
    out.write_text("/* Generated from the player's SLUS_213.61 by tools/gen_rooms.py (write_crystals). */\n"
                   "typedef struct { short type, dir, x, y; } CrystalRecord;\n"
                   "typedef struct { short count; CrystalRecord recs[24]; } CrystalLayout;\n"
                   "static const CrystalLayout crystal_layouts[8] = {" + ",".join(rows) + "};\n")


def parse_hazards(game_text):
    """COLLISION sets that hurt Dante on touch ("atk true", "platk true": 205's and 207's bladed pillars): their
    cylinders, as (x, y, z, height, radius, interval frames). A cylinder is "cx, cy, cz h, r" around its pos (the
    height first: 126's pedestal pole is 160 high, 32 across)."""
    out = []
    for block in re.split(r"\n(?=# SET)", game_text):
        head = block.split("\n", 1)[0]
        if not re.match(r"# SET\s+\d+\s+COLLISION", head):
            continue
        body = "\n".join(line.split(";")[0] for line in block.split("\n")[1:])
        if not re.search(r"\batk\s+true", body) or not re.search(r"\bplatk\s+true", body):
            continue
        cyl = re.search(r"\bhit\s+cylinder\s+([-\d.]+)\s*,\s*([-\d.]+)\s*,\s*([-\d.]+)\s*,?\s*([-\d.]+)\s*,\s*([-\d.]+)", body)
        pos = re.search(r"\bpos\s+([-\d.]+)\s*,\s*([-\d.]+)\s*,\s*([-\d.]+)", body)
        interval = re.search(r"\binterval\s+([-\d.]+)", body)
        kind = re.search(r"\bkind\s+(\d+)", body)
        if not cyl or not pos:
            continue
        c = [float(v) for v in cyl.groups()]
        p = [float(v) for v in pos.groups()]
        out.append((p[0] + c[0], p[1] + c[1], p[2] + c[2], c[3], c[4], float(interval[1]) if interval else 60.0,
                    int(kind[1]) if kind else 0))
    return out


def parse_doors(text):
    doors = []
    for block in re.split(r"\n#\s*DOOR|^#\s*DOOR", text)[1:]:
        box = re.search(r"^BoxIn\s+\S+\s+([-\d.]+)\s+([-\d.]+)\s+([-\d.]+)\s+([-\d.]+)\s+([-\d.]+)\s+([-\d.]+)", block, re.M)
        room = re.search(r"^NextRoom\s+(\w+)", block, re.M)
        start = re.search(r"^NextPosId\s+(\d+)", block, re.M)
        kind = re.search(r"^Type\s+(\w+)", block, re.M)
        low, high = 0, 99
        for condition in re.findall(r"^Mission\s+(<=|>=|==)\s*(\d+)", block, re.M):
            value = int(condition[1])
            if condition[0] in ("<=", "=="):
                high = min(high, value)
            if condition[0] in (">=", "=="):
                low = max(low, value)
        number = re.match(r"\s*(\d+)", block)
        if box and room:
            doors.append(dict(box=[float(x) for x in box.groups()], next=room[1], start=int(start[1]) if start else 0,
                              press=bool(kind and kind[1] == "BtnOn"), low=low, high=high,
                              id=int(number[1]) if number else -1))
    return doors


def parse_starts(data):
    chunk = next(c for c in data if c and c[:4] == b"POS\0")
    count = struct.unpack_from("<H", chunk, 6)[0]
    return [struct.unpack_from("<4f", chunk, 0x14 + i * 0x30) for i in range(count)]


def parse_items(data):
    """The ITM chunk: {item id: (x, y, z)}, the first place of each id."""
    chunk = next((c for c in data if c and c[:4] == b"ITM\0"), None)
    out = {}
    if chunk is None:
        return out
    for i in range(struct.unpack_from("<H", chunk, 6)[0]):
        at = 0x10 + i * 20
        if at + 20 > len(chunk):
            break
        item, x, y, z = struct.unpack_from("<I3f", chunk, at)
        out.setdefault(item, (x, y, z))
    return out


def parse_area(data, index):
    """An EVE area's 4 corners (x, z), its floor y and its height."""
    chunk = next(c for c in data if c and c[:4] == b"EVE\0")
    at = 0x10 + index * 0x80
    corners = [struct.unpack_from("<3f", chunk, at + 0x20 + k * 16) for k in range(4)]
    height = struct.unpack_from("<f", chunk, at + 0x60)[0]
    return [(c[0], c[2]) for c in corners], corners[0][1], height


def parse_shop_area(data):
    """A Divinity Statue's own area: an EVE area of type 5 opens the shop when Dante examines inside it
    (FUN_00209c00: records of 0x80 from +0x10, type byte at +4, the 4 corners as xyzw at +0x20). Room 120 has
    one. Returns its corners' average, or None."""
    chunk = next((c for c in data if c and c[:4] == b"EVE\0"), None)
    if chunk is None:
        return None
    for i in range(struct.unpack_from("<H", chunk, 6)[0]):
        at = 0x10 + i * 0x80
        if at + 0x80 <= len(chunk) and chunk[at + 4] == 5:
            corners = [struct.unpack_from("<3f", chunk, at + 0x20 + k * 16) for k in range(4)]
            return tuple(round(sum(c[j] for c in corners) / 4, 1) for j in range(3))
    return None


def parse_lifts(text):
    """A stage's LIFT gimmicks (its "# GAME" text): place, turn, hit box (offset, half sizes), and the
    SWITCH that sets it going."""
    lifts, switch = [], None
    for block in re.split(r"\n(?=# SET)", text):
        head = block.split("\n", 1)[0]
        values = {}
        for line in block.split("\n")[1:]:
            line = line.split(";")[0].strip()
            if line:
                m = re.match(r"(\w+)\s*(.*)", line)
                if m:
                    values[m[1]] = [float(x) for x in re.findall(r"-?\d+(?:\.\d+)?", m[2])]
        if " SWITCH" in head and "pos" in values:
            switch = values["pos"][:3]
        if " LIFT" in head and "pos" in values and "hit" in values:
            lifts.append(dict(pos=values["pos"][:3], yaw=(values.get("rot") or [0, 0, 0])[1], box=values["hit"][:6]))
    for lift in lifts:
        lift["switch"] = switch
    return lifts


def ops_between(chunk, start, end):
    out, at = [], start
    while at + 4 <= end:
        op, count = chunk[at], chunk[at + 1]
        if count > 8:
            at += 4
            continue
        if at + 4 + 4 * count > len(chunk):
            break
        args = struct.unpack_from(f"<{count}i", chunk, at + 4)
        at += 4 + 4 * count
        if op != 12:
            out.append((op, args))
    return out


def parse_groups(data):
    """The EST chunk's groups: [group][difficulty] = [(op, args)]."""
    chunk = next((c for c in data if c and c[:4] == b"EST\0"), None)
    if chunk is None:
        return []
    _, count, table_at = struct.unpack_from("<HHI", chunk, 4)
    table = struct.unpack_from(f"<{count * 5}I", chunk, table_at)
    bounds = sorted(set(x for x in table if x) | {table_at})
    return [[ops_between(chunk, table[g * 5 + d], min(b for b in bounds if b > table[g * 5 + d])) if table[g * 5 + d] else []
             for d in range(5)] for g in range(count)]


def fight_doors(ops):
    """A mission's EVT ops -> {room: {door: (seal set, colour) or None}}: in a room whose script spawns enemies, the doors
    it door_locks (op 0x44) or door_disables (0x47), the ones the fight holds shut. A locked door shows the seal
    door_attach_seal (0x33: set, door, lock flag, colour) gave it, as it stood at the lock; a disabled one shows nothing.
    Seals with a lock flag are puzzles (Mission 3's room 3), not fights. The door is the room's # DOOR number."""
    out, room, seals, shut, spawns = {}, None, {}, {}, False
    for op in list(ops) + [{"op": 0x07, "args": [None]}]:
        o, a = op["op"], op["args"]
        if o == 0x07:
            if room is not None and spawns and shut:
                out[room] = shut
            room, seals, shut, spawns = a[0], {}, {}, False
        elif o == 0x33 and len(a) == 4 and a[2] == -1:
            seals[a[1]] = (a[0], a[3])
        elif o == 0x44 and a:
            shut[a[0]] = seals.get(a[0])
        elif o == 0x47 and a:
            shut.setdefault(a[0], None)
        elif o == 0x3e:
            spawns = True
    return out


def compile_script(groups, wanted, difficulty, group_delays=None):
    """The groups in order, threads one after another: the first thread of a group spawns who's there at
    the start, its next the timed waves."""
    out, pending = [], None
    for g in wanted:
        if g >= len(groups):
            continue
        if group_delays and g in group_delays:
            out.append((OP_WAIT_ALIVE, 0, group_delays[g], 0, 0))
        for op, args in groups[g][difficulty]:
            if op == 2:
                pending = args[0]
            elif op == 3 and pending is not None:
                out.append((OP_SPAWN, pending, args[0], args[1], args[2]))
                pending = None
            elif op == 8 and len(args) >= 2:   # a value for the enemy just spawned (the Jester's encounter, +0x481e)
                out.append((OP_PARAM, args[0], args[1], 0, 0))
            elif op == 9 and args and args[0] == 1 and len(args) >= 2:
                out.append((OP_WAIT, args[1], 0, 0, 0))
            elif op == 9 and args and args[0] == 0 and len(args) >= 3:
                out.append((OP_WAIT_ALIVE, args[1], args[2], 0, 0))
            elif op == 13 and args:   # the encounter manager's living population limit for Greed summons
                out.append((OP_SUMMON_LIMIT, args[0], 0, 0, 0))
    return out


def compile_room_script(mission, room, groups, wanted, difficulty):
    if (mission, room) == (14, "236"):
        ops = []
        for group in wanted:
            ops.append((OP_WAIT_AREA, group + 14, 0, 0, 0))
            ops.extend(compile_script(groups, [group], difficulty))
            ops.append((OP_WAIT_ALIVE, 0, 0, 0, 0))
            ops.append((OP_MAZE_CLEAR, group, 0, 0, 0))
        return ops
    delays = {1: 40, 3: 30} if mission == 2 else {1: 60} if (mission, room) == (11, "216") else None
    return compile_script(groups, wanted, difficulty, delays)


# Append after the story and secret mission room lists; preserve their indices.
SLOTS.update({str(n): 736 + 4 * (n - 400) for n in range(423, 447)})
MISSIONS[21] = ("423", None, {})  # Palace's dynamic EST groups are selected by bloody_palace.c.


def write_palace(rooms, out, iso_path):
    """Local-only encounter bytecode, never copied into committed C sources."""
    lines = ['/* Generated from the owner\'s disc by gen_rooms.py. */',
             'typedef struct { short room, group, count; const PalaceOp *ops; } PalaceScript;']
    scripts = []
    for number in [*range(422, 447), 448, 449]:
        for group in range(len(rooms[str(number)]['groups'])):
            ops = compile_script(rooms[str(number)]['groups'], [group], 1)
            name = f'bp_{number}_{group}'
            lines.append(f'static const PalaceOp {name}[] = {{' +
                         ','.join('{%d,%d,%d,%d,%d}' % op for op in ops or [(0,0,0,0,0)]) + '};')
            scripts.append(f'{{{number},{group},{len(ops)},{name}}}')
    lines += [f'#define BP_SCRIPT_COUNT {len(scripts)}',
              'static const PalaceScript palace_scripts[] = {' + ','.join(scripts) + '};']
    # The first green/white op_8b in each ROOM is its portal-arrival reward.
    # Later ops (Lady's defeat pickups) are separate and not arrival rewards.
    import event_dump
    pickups, seen, number = [], set(), None
    with Iso9660(iso_path) as iso:
        afs = AfsArchive(iso, 'GDATA.AFS')
        entry = afs.entries[259]
        _, ops, _ = event_dump.disassemble(iso.read_file('GDATA.AFS', entry['offset'], entry['size']))
        for op in ops:
            if op['op'] == 7:
                number = op['args'][0]
            elif op['op'] == 0x8b and len(op['args']) == 4:
                x, y, z, kind = op['args']
                if kind in (12, 15) and (number, kind) not in seen:
                    seen.add((number, kind))
                    pickups.append(f'{{{number},{kind},{{{x}.0f,{y}.0f,{z}.0f}}}}')
    lines += ['typedef struct { short room, kind; float pos[3]; } PalacePickup;',
              f'#define BP_PICKUP_COUNT {len(pickups)}',
              'static const PalacePickup palace_pickups[] = {' + ','.join(pickups) + '};']
    out.write_text('\n'.join(lines) + '\n')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("iso", type=Path)
    ap.add_argument("--output", type=Path, required=True, help="where ROOM_xxx.BIN go")
    ap.add_argument("--header", type=Path, required=True)
    args = ap.parse_args()
    rooms = {}
    with Iso9660(args.iso) as iso:
        afs = AfsArchive(iso, "GDATA.AFS")
        for name, slot in SLOTS.items():
            entry = afs.entries[slot + 1]
            data = pac_entries(iso.read_file("GDATA.AFS", entry["offset"], entry["size"]))
            stage = pac_entries(iso.read_file("GDATA.AFS", afs.entries[slot]["offset"], afs.entries[slot]["size"]))
            game = next((c for c in stage if c.lstrip(b"\r\n").startswith(b"# GAME")), b"").decode("latin1").replace("\r", "")
            doors = parse_doors(data[0].decode("latin1").replace("\r", ""))
            # An extra door may name the missions it's for: (box, next, start[, first mission, last mission]).
            doors += [dict(box=list(e[0]), next=e[1], start=e[2], press=False, low=e[3] if len(e) > 3 else 0,
                           high=e[4] if len(e) > 4 else 99) for e in EXTRA_DOORS.get(name, [])]
            rooms[name] = dict(doors=doors, starts=parse_starts(data),
                               groups=parse_groups(data), lifts=parse_lifts(game),
                               breakables=gimmicks.breakables(game, stage[5]) if len(stage) > 5 else [],
                               story=gimmicks.story_tags(game), sets={g["number"]: g for g in gimmicks.parse_game(game)},
                               hazards=parse_hazards(game))
            tags = {s["index"]: n for n, s, *_ in rooms[name]["breakables"]}
            # Walls that go with a story piece: they share its tag, so hiding the piece takes them away too.
            for s in gimmicks.parse_game(game):
                if s["kind"] == "COLLISION" and s["number"] in STORY_WALLS.get(name, ()):
                    tags[s["index"]] = gimmicks.STORY_TAG + s["number"] - 100
            opened = {n for m, r, item, numbers in ITEM_OPENS if r == name for n in numbers}
            tags.update({s["index"]: gimmicks.STORY_TAG + s["number"] - 100 for s in gimmicks.parse_game(game)
                         if s["kind"] == "COLLISION" and s["number"] in opened})
            # Lady's five perch crosspieces are STAY boxes, not HITS floors.
            # Enable their own authored colliders, not all STAY camera volumes.
            perch_sets = (47, 51, 55, 59, 63) if name == "115" else ()
            stay_numbers = set()
            if name == "236":
                panels = [s for s in gimmicks.parse_game(game) if s["kind"] == "STAY" and 101 <= s["number"] <= 118]
                tags.update({s["index"]: gimmicks.story_tag(s) for s in panels})
                stay_numbers.update(s["number"] for s in panels)
            rooms[name]["boxes"] = gimmicks.collision_boxes(game, tags, stay_numbers=stay_numbers)
            if perch_sets:
                authored = gimmicks.collision_boxes(game, tags, stay_numbers=perch_sets)
                # Negative tag: permanent structural box whose top is walkable.
                # Keep existing boxes' behaviour unchanged in other rooms.
                rooms[name]["boxes"] += [(-1, c, h, a) for tag, c, h, a in authored
                                         if (tag, c, h, a) not in rooms[name]["boxes"]]
            rooms[name]["gims"] = gimmicks.switches_and_seals(game, stage[5])[1] if len(stage) > 5 else []
            # A seal's hand (its bmodel, an EFM: prepare_seal_hand.py) is drawn with this room texture, its board's.
            rooms[name]["hands"] = {}
            for s in gimmicks.parse_game(game):
                if s["kind"] == "SEAL" and s.get("bmodel") is not None and len(stage) > 5:
                    efm = gimmicks.pnst_slot(stage[5], 10 * s["bmodel"])
                    if efm[:4] == b"EFM ":
                        from mod_ps2 import parse_mod
                        rooms[name]["hands"][s["number"]] = parse_mod(b"MOD " + efm[4:], split_submeshes=True)[0][0]["header_count"]
            rooms[name]["spins"] = ([(t, p, r) for t, p, r, _ in gimmicks.spin_parts(game, stage[5])[0]]
                                    if slot in gimmicks.SPIN_SLOTS and len(stage) > 5 else [])
            rooms[name]["items"] = parse_items(data)
            rooms[name]["catapults"] = sorted((s for s in gimmicks.parse_game(game) if s["kind"] == "CATAPULT"),
                                              key=lambda s: s["pos"][1])
            rooms[name]["areas"] = {a: parse_area(data, a) for m, _, r, a in ITEM_USES if r == name}
            shop = parse_shop_area(data)
            if shop and name not in SHOPS:
                SHOPS[name] = shop
        # The doors each story mission's fights hold shut, and their seals (EventTblNN, GDATA slot 238 + NN).
        import event_dump
        fights = {}
        for mission in range(1, 21):
            entry = afs.entries[238 + mission]
            _, ops, _ = event_dump.disassemble(iso.read_file("GDATA.AFS", entry["offset"], entry["size"]))
            fights[mission] = fight_doors(ops)
    # A room's stage is rebuilt when the stage tools are newer than it (they were cached forever: rooms built on
    # 2026-11-04 missed the exact palettes and the SCM object tags cutscenes hide by).
    tools_time = max(Path(__file__).with_name(n).stat().st_mtime for n in ("prepare_stage.py", "scm_ps2.py", "gimmicks.py"))
    for name, slot in SLOTS.items():
        out = args.output / f"ROOM_{name}.BIN"
        if not out.exists() or out.stat().st_mtime < tools_time:
            subprocess.run([sys.executable, str(Path(__file__).with_name("prepare_stage.py")), str(args.iso), "--output", str(out), "--slot", str(slot)], check=True)

    names = list(SLOTS)
    write_palace(rooms, args.header.parent / "bloody_palace_runtime.h", args.iso)
    index = {n: i for i, n in enumerate(names)}
    lines = ["/* Generated from the disc by tools/gen_rooms.py */", "#pragma once",
             "typedef struct { float box[6]; short next, number, start; unsigned char press, low, high; } RoomDoor;",
             "typedef struct { short op, a, b, c, d; } RoomOp;",
             "typedef struct { const char *file; const float (*starts)[4]; const RoomDoor *doors; short door_count; } Room;",
             "typedef struct { const RoomOp *ops; short count; } RoomScript;",
             "typedef struct { short first_room, end_room; RoomScript scripts[5][%d]; "
             "short goal_room, goal_after; float goal[3]; short first_start, clear_room; } MissionInfo;  /* scripts[Easy, Normal, Hard, Very Hard, DMD][room] (EST columns) */" % len(names),
             "typedef struct { short mission, room, next_number, needs_room; } DoorGate;",
             "/* A lift: centre, turn (degrees), half sizes, its top's low and high heights, and the switch. */",
             "typedef struct { short room; float x, z, yaw, half_x, half_z, low, high, switch_pos[3]; short mission, need_item; } RoomLift;",
             "typedef struct { short room; float x, y, z, half; } RoomCatapult;",
             "#define ROOM_NONE (-1)",
             "enum { ROOM_OP_SPAWN, ROOM_OP_WAIT, ROOM_OP_WAIT_ALIVE, ROOM_OP_PARAM, ROOM_OP_SUMMON_LIMIT, ROOM_OP_WAIT_AREA, ROOM_OP_MAZE_CLEAR };",
             f"#define MISSION_COUNT {max(MISSIONS)}",
             f"#define MISSION_PRESENT_MASK 0x{sum(1 << (m - 1) for m in MISSIONS):x}u"]
    for name in names:
        r = rooms[name]
        lines.append(f"static const float room_{name}_starts[][4] = {{" + ",".join("{%.1ff,%.1ff,%.1ff,%.1ff}" % tuple(s) for s in r["starts"]) + "};")
        cells = []
        for d in r["doors"]:
            target = index.get(d["next"], "ROOM_NONE")
            box = ",".join(f"{v:.1f}f" for v in d["box"])
            cells.append(f"{{{{{box}}},{target},{int(d['next'])},{d['start']},{int(d['press'])},{d['low']},{d['high']}}}")
        lines.append(f"static const RoomDoor room_{name}_doors[] = {{" + ",".join(cells or ["{{0},ROOM_NONE,0,0,0,0,0}"]) + "};")
    lines.append("static const Room rooms[] = {")
    for name in names:
        lines.append(f'    {{"ROOM_{name}.BIN", room_{name}_starts, room_{name}_doors, {len(rooms[name]["doors"])}}},')
    lines.append("};")
    for mission, (first, end, sets) in MISSIONS.items():
        for room, wanted in sets.items():
            for difficulty in range(5):
                ops = compile_room_script(mission, room, rooms[room]["groups"], wanted, difficulty)
                print(f"mission {mission} {'ENHVD'[difficulty]} room {room} groups {wanted}: {len(ops)} ops, "
                      f"{sum(1 for o in ops if o[0] == OP_SPAWN)} spawns")
                lines.append(f"static const RoomOp m{mission}_{difficulty}_{room}_ops[] = {{" +
                             ",".join("{%d,%d,%d,%d,%d}" % o for o in ops or [(0, 0, 0, 0, 0)]) + "};")
                if not ops:
                    lines[-1] = lines[-1].replace("{{0,0,0,0,0}}", "{{0,0,0,0,0}}")
    for difficulty in range(5):
        ops = compile_script(rooms["202"]["groups"], [3], difficulty)
        lines.append(f"static const RoomOp m15_return_202_{difficulty}[] = {{" +
                     ",".join("{%d,%d,%d,%d,%d}" % op for op in ops) + "};")
    lines.append("static const RoomScript m15_return_202[] = {" + ",".join(
        f"{{{name},sizeof({name})/sizeof(RoomOp)}}" for name in (f"m15_return_202_{d}" for d in range(5))
    ) + "};")
    # Mission 19's 404: each EST group on its own, for EventTbl19's spawn_group as the hourglass runs out (group 1,
    # then group 0) and for a skipped run-out (op 53: group 2). psp/testroom/mission19.c.
    for group in range(3):
        for difficulty in range(5):
            ops = compile_script(rooms["404"]["groups"], [group], difficulty)
            lines.append(f"static const RoomOp m19_404_g{group}_{difficulty}[] = {{" +
                         ",".join("{%d,%d,%d,%d,%d}" % op for op in ops or [(OP_WAIT, 0, 0, 0, 0)]) + "};")
    lines.append("static const RoomScript m19_404_groups[3][5] = {" + ",".join(
        "{" + ",".join(f"{{m19_404_g{g}_{d},sizeof(m19_404_g{g}_{d})/sizeof(RoomOp)}}" for d in range(5)) + "}"
        for g in range(3)) + "};")
    gates = [(m, index[r], int(n), index.get(need, 99)) for m, r, n, need in GATES if r in index]
    lines.append(f"#define DOOR_GATE_COUNT {len(gates)}")
    lines.append("static const DoorGate door_gates[] = {" + ",".join("{%d,%d,%d,%d}" % g for g in gates) + "};")
    # Key items (mission_items.c): where they lie, where they're used, fights and doors that wait on them.
    lines.append("/* A key item lying in a room (its ITM record), shown once item `after` is used (-1: always). */")
    lines.append("typedef struct { short mission, item, room, after; float x, y, z; } RoomKeyItem;")
    cells = []
    for m, item, r, after, *at in KEY_ITEMS:
        x, y, z = at[0] if at else rooms[r]["items"][item]
        cells.append(f"{{{m},{item},{index[r]},{after},{x:.1f}f,{y:.1f}f,{z:.1f}f}}")
    lines.append(f"#define ROOM_KEY_ITEM_COUNT {len(cells)}")
    lines.append("static const RoomKeyItem room_key_items[] = {" + (",".join(cells) or "{0}") + "};")
    lines.append("/* Where a key item is used: an EVE area, its corners (x z), floor and height. */")
    lines.append("typedef struct { short mission, item, room; float xz[4][2], y, height; } RoomItemUse;")
    cells = []
    for m, item, r, a in ITEM_USES:
        corners, y, height = rooms[r]["areas"][a]
        cells.append(f"{{{m},{item},{index[r]},{{" + ",".join(f"{{{x:.1f}f,{z:.1f}f}}" for x, z in corners) + f"}},{y:.1f}f,{height:.1f}f}}")
    lines.append(f"#define ROOM_ITEM_USE_COUNT {len(cells)}")
    lines.append("static const RoomItemUse room_item_uses[] = {" + (",".join(cells) or "{0}") + "};")
    lines.append("/* A room whose fight waits until an item is picked up, and doors held until an item's used. */")
    lines.append("typedef struct { short mission, room, item; } RoomItemHold;")
    cells = [f"{{{m},{index[r]},{item}}}" for m, r, item in ITEM_HOLDS]
    lines.append(f"#define ROOM_ITEM_HOLD_COUNT {len(cells)}")
    lines.append("static const RoomItemHold room_item_holds[] = {" + (",".join(cells) or "{0}") + "};")
    lines.append("typedef struct { short mission, room, next_number, item; } RoomItemGate;")
    cells = [f"{{{m},{index[r]},{int(n)},{item}}}" for m, r, n, item in ITEM_GATES]
    lines.append(f"#define ROOM_ITEM_GATE_COUNT {len(cells)}")
    lines.append("static const RoomItemGate room_item_gates[] = {" + (",".join(cells) or "{0}") + "};")
    lines.append("/* A stage tag hidden once an item's used (a cage opened). */")
    lines.append("typedef struct { short mission, room, item, tag; } RoomItemOpen;")
    cells = [f"{{{m},{index[r]},{item},{gimmicks.STORY_TAG + n - 100}}}" for m, r, item, numbers in ITEM_OPENS for n in numbers]
    lines.append(f"#define ROOM_ITEM_OPEN_COUNT {len(cells)}")
    lines.append("static const RoomItemOpen room_item_opens[] = {" + (",".join(cells) or "{0}") + "};")
    cells = [f"{{{m},{item}}}" for m, items in START_ITEMS.items() for item in items]
    lines.append(f"#define START_ITEM_COUNT {len(cells)}")
    lines.append("static const short start_items[][2] = {" + (",".join(cells) or "{0}") + "};")
    lifts = []
    for name in names:
        if name in ELEVATORS:
            mission, low, high, need = ELEVATORS[name]
            for lift in rooms[name]["lifts"]:
                (x, y, z), box = lift["pos"], lift["box"]
                lifts.append(f"{{{index[name]},{x:.1f}f,{z:.1f}f,{lift['yaw']:.1f}f,{box[3]:.1f}f,{box[5]:.1f}f,{low:.1f}f,"
                             f"{high:.1f}f,{{{x:.1f}f,{y + box[1] + box[4]:.1f}f,{z:.1f}f}},{mission},{need}}}")
                print(f"room {name}: elevator at {x:.0f},{z:.0f} from {low:.0f} to {high:.0f} (mission {mission})")
        if name not in LIFT_ROOMS:
            continue
        for lift in rooms[name]["lifts"]:
            (x, y, z), box = lift["pos"], lift["box"]
            # The hit box hangs from its place: (0, -3000, 0) with half height 3000 is a column whose top is
            # the lift's floor. Where it rises to: the highest door in the room above its floor.
            top = max([d["box"][1] for d in rooms[name]["doors"] if abs(d["box"][0] - x) < box[3] + 50
                       and abs(d["box"][2] - z) < box[5] + 50] + [y])
            top = LIFT_TOPS.get(name, top)
            sw = lift["switch"] or [x, y, z]
            lifts.append(f"{{{index[name]},{x:.1f}f,{z:.1f}f,{lift['yaw']:.1f}f,{box[3]:.1f}f,{box[5]:.1f}f,{y + box[1] + box[4]:.1f}f,"
                         f"{top:.1f}f,{{{sw[0]:.1f}f,{sw[1]:.1f}f,{sw[2]:.1f}f}},0,-1}}")
            print(f"room {name}: lift at {x:.0f},{z:.0f} from {y + box[1] + box[4]:.0f} to {top:.0f}, switch {sw}")
    shops = [f"{{{index[r]},{x:.1f}f,{y:.1f}f,{z:.1f}f}}" for r, (x, y, z) in SHOPS.items() if r in index]
    lines.append("typedef struct { short room; float x, y, z; } RoomShop;")
    lines.append(f"#define ROOM_SHOP_COUNT {len(shops)}")
    lines.append("static const RoomShop room_shops[] = {" + (",".join(shops) or "{0}") + "};")
    lines.append("/* A room's breakable prop: its number (the stage batches' tag), where, how big, hits it takes, and up to")
    lines.append(" * two red orb rolls (amount, % chance), or a red orb crystal paying orbs each hit. tools/gimmicks.py. */")
    lines.append("typedef struct { short room, number; float x, y, z, radius, height; short hits, crystal, orbs[2], chance[2]; } RoomBreakable;")
    cells = []
    for name in names:
        for number, s, (x, y, z), radius, height in rooms[name]["breakables"]:
            crystal = s["kind"] == "ORBREAK"
            hits = CRYSTAL_HITS if crystal else max(1, round((s["vital"] or 1) / VITAL_PER_HIT))
            rolls = [(a, ch) for item, a, ch in s["items"] if item == "RED_ORB"][:2]
            if crystal:
                rolls = [(CRYSTAL_ORBS, 100)]
            rolls += [(0, 0)] * (2 - len(rolls))
            cells.append(f"{{{index[name]},{number},{x:.1f}f,{y:.1f}f,{z:.1f}f,{radius:.1f}f,{height:.1f}f,{hits},{int(crystal)},"
                         f"{{{rolls[0][0]},{rolls[1][0]}}},{{{rolls[0][1]},{rolls[1][1]}}}}}")
    lines.append(f"#define ROOM_BREAKABLE_COUNT {len(cells)}")
    lines.append("static const RoomBreakable room_breakables[] = {" + (",".join(cells) or "{0}") + "};")
    print(f"{len(cells)} breakables")
    lines.append("/* A room's solid boxes (tools/gimmicks.py collision_boxes): its COLLISION walls and breakable props, centre,")
    lines.append(" * half sizes and yaw; tag = a breakable's number (gone once broken), 0 = always. */")
    lines.append("typedef struct { short room, tag; float x, y, z, hx, hy, hz, yaw; } RoomBox;")
    cells = []
    for name in names:
        for tag, (x, y, z), (hx, hy, hz), yaw in rooms[name]["boxes"]:
            cells.append(f"{{{index[name]},{tag},{x:.1f}f,{y:.1f}f,{z:.1f}f,{hx:.1f}f,{hy:.1f}f,{hz:.1f}f,{yaw:.4f}f}}")
    lines.append(f"#define ROOM_BOX_COUNT {len(cells)}")
    lines.append("static const RoomBox room_boxes[] = {" + (",".join(cells) or "{0}") + "};")
    print(f"{len(cells)} solid boxes")
    lines.append("/* A room's story pieces hidden in a span of missions (tag = the stage batches', from tools/gimmicks.py). */")
    lines.append("typedef struct { short room, tag, first, last; } RoomStory;")
    cells = []
    for name in names:
        tags = rooms[name]["story"]
        for first, last, shown in STORY.get(name, []):
            for tag in sorted(set(tags.values())):
                if tag - gimmicks.STORY_TAG + 100 not in shown:
                    cells.append(f"{{{index[name]},{tag},{first},{last}}}")
    lines.append(f"#define ROOM_STORY_COUNT {len(cells)}")
    lines.append("static const RoomStory room_story[] = {" + (",".join(cells) or "{0}") + "};")
    lines.append("/* A crest switch and the seal it takes down: the switch's hit sphere (x y z r) and place (x y z yaw), the")
    lines.append(" * seal's wall (centre, half sizes, yaw radians) and board (centre x y z, half width, bottom, top, yaw). */")
    lines.append("typedef struct { short mission, room, next_number, colour, sw_number, seal_number; float hit[4], disc[4], box[7], board[7]; } RoomSwitchSeal;")
    cells = []
    for mission, name, sw_n, seal_n, door, colour in SWITCH_SEALS:
        if name not in index:
            continue
        sw, seal = rooms[name]["sets"][sw_n], rooms[name]["sets"][seal_n]
        def world(g, local):
            r, p = gimmicks._rotation(g["rot"]), g["pos"]
            return tuple(p[i] + sum(r[i][k] * local[k] for k in range(3)) for i in range(3))
        hit = world(sw, SWITCH_HIT[0])
        box = world(seal, SEAL_BOX[0])
        yaw = math.radians(seal["rot"][1])
        board = tuple(seal["pos"]) + (SEAL_BOARD[0], seal["pos"][1] + SEAL_BOARD[1], seal["pos"][1] + SEAL_BOARD[2], yaw)
        f = lambda v: ",".join(f"{float(x):.1f}f" for x in v)
        cells.append(f"{{{mission},{index[name]},{int(door)},{colour},{sw_n},{seal_n},{{{f(hit + (SWITCH_HIT[1],))}}},"
                     f"{{{f(tuple(sw['pos']) + (sw['rot'][1],))}}},{{{f(box + SEAL_BOX[1])},{yaw:.4f}f}},"
                     f"{{{f(board[:6])},{yaw:.4f}f}}}}")
        print(f"room {name}: switch {sw_n} hit {hit}, seal {seal_n} wall {box} +- {SEAL_BOX[1]}, door to {door}")
    lines.append(f"#define ROOM_SWITCH_SEAL_COUNT {len(cells)}")
    lines.append("static const RoomSwitchSeal room_switch_seals[] = {" + (",".join(cells) or "{0}") + "};")
    # The crest switches and seals baked from their own models (gimmicks.switches_and_seals), for gimmick_models.c.
    lines.append("/* A room's crest switch (kind 1) or seal (kind 0) drawn from its model: its set number, first stage tag, whether")
    lines.append(" * it's on another set's joint (baked at the origin, placed by the runtime), the door a seal stands in (-1: none")
    lines.append(" * within 4 m), a seal's hand texture (the room's, -1: no hand), and its baked place (x y z, then the 3 x 3")
    lines.append(" * turn, row-major). tools/gimmicks.py. */")
    lines.append("typedef struct { short room, number, kind, tag, attached, door, hand; float o[3], r[9]; } RoomGimmick;")
    cells = []
    for name in names:
        for g, kind, tag, attached in rooms[name]["gims"]:
            door = -1
            if kind == "SEAL" and not attached:
                best = 400.0
                for i, d in enumerate(rooms[name]["doors"]):
                    dist = math.hypot(d["box"][0] - g["pos"][0], d["box"][2] - g["pos"][2])
                    if dist < best and abs(d["box"][1] - g["pos"][1]) < 600.0:
                        best, door = dist, i
            if attached:
                o, r = (0.0, 0.0, 0.0), gimmicks._rotation((0.0, 0.0, 0.0))
            else:
                o, r = g["pos"], gimmicks._rotation(g["rot"])
            f = lambda v: ",".join(f"{float(x):.4f}f" for x in v)
            hand = rooms[name]["hands"].get(g["number"], -1) if kind == "SEAL" else -1
            cells.append(f"{{{index[name]},{g['number']},{int(kind == 'SWITCH')},{tag},{int(attached)},{door},{hand},"
                         f"{{{f(o)}}},{{{f([r[i][k] for i in range(3) for k in range(3)])}}}}}")
    lines.append(f"#define ROOM_GIMMICK_COUNT {len(cells)}")
    lines.append("static const RoomGimmick room_gimmicks[] = {" + (",".join(cells) or "{0}") + "};")
    # fight_doors: per story mission and room, the doors its fight holds shut (index into the room's doors) and the
    # seal set drawn in each (-1: none, the door is only disabled) with its colour (0 red, 1 blue, 2 purple).
    lines.append("/* The doors a story mission's fight holds shut (EventTblNN's door_lock / door_disable in a room that spawns),")
    lines.append(" * with the seal door_attach_seal put in each (-1: none) and its colour. tools/gen_rooms.py fight_doors. */")
    lines.append("typedef struct { unsigned char mission, door; short room, seal, colour; } RoomFightDoor;")
    cells = []
    for mission, per_room in sorted(fights.items()):
        for number, doors in sorted(per_room.items()):
            name = f"{number:03d}"
            if name not in index:
                print(f"fight doors: mission {mission} room {name} isn't built")
                continue
            for door, seal in sorted(doors.items()):
                at = next((i for i, d in enumerate(rooms[name]["doors"]) if d.get("id") == door), None)
                if at is None:
                    print(f"fight doors: mission {mission} room {name} has no door {door}")
                    continue
                gim, colour = seal if seal else (-1, 0)
                if gim >= 0 and not any(kind == "SEAL" and g["number"] == gim for g, kind, _, _ in rooms[name]["gims"]):
                    print(f"fight doors: mission {mission} room {name} door {door}: seal {gim} has no board")
                cells.append(f"{{{mission},{at},{index[name]},{gim},{colour}}}")
    lines.append(f"#define ROOM_FIGHT_DOOR_COUNT {len(cells)}")
    lines.append("static const RoomFightDoor room_fight_doors[] = {" + (",".join(cells) or "{0}") + "};")
    lines.append("/* A room's turning prop parts (gimmicks.spin_parts): stage tag, the axis's place, radians a frame about y. */")
    lines.append("typedef struct { short room, tag; float x, z, rate; } RoomSpin;")
    cells = [f"{{{index[name]},{t},{p[0]:.1f}f,{p[2]:.1f}f,{r:.6f}f}}" for name in names for t, p, r in rooms[name]["spins"]]
    lines.append(f"#define ROOM_SPIN_COUNT {len(cells)}")
    lines.append("static const RoomSpin room_spins[] = {" + (",".join(cells) or "{0}") + "};")
    lines.append("#define ROOM_GIMMICKS_DONE 1")
    print(f"{len(cells)} switches and seals from their models")
    lines.append("#define SWITCH_CHARGE 300.0f      /* CStageSetSwitch: damage to spin it up, */")
    lines.append("#define SWITCH_FLAMES 560.0f      /* then to light all 8 flames, */")
    lines.append("#define SWITCH_PER_FLAME 70.0f")
    lines.append("#define SWITCH_WINDOW 120.0f      /* frames after a hit before it runs down, */")
    lines.append("#define SWITCH_DRAIN 2.0f         /* by this a frame */")
    pads = []
    for name in names:
        if name in CATAPULT_ROOMS:
            pads += [f"{{{index[name]},{s['pos'][0]:.1f}f,{s['pos'][1]:.1f}f,{s['pos'][2]:.1f}f,75.0f}}"
                     for s in rooms[name]["catapults"]]
    lines.append(f"#define ROOM_CATAPULT_COUNT {len(pads)}")
    lines.append("static const RoomCatapult room_catapults[] = {" + (",".join(pads) or "{0}") + "};")
    # Damage: the set's kind picks an attack record at 0x5b63d0 + kind * 0x40 (FUN_00399c70); +4 is the damage.
    kind_damage = {0: 900.0, 1: 600.0, 2: 25.0, 3: 300.0}
    cells = [f"{{{index[name]},{x:.1f}f,{y:.1f}f,{z:.1f}f,{h:.1f}f,{r:.1f}f,{iv:.1f}f,{kind_damage.get(k, 900.0):.1f}f}}"
             for name in names for x, y, z, h, r, iv, k in rooms[name]["hazards"]]
    lines.append("/* Parts of a room that hurt on touch (COLLISION sets with atk and platk): an upright cylinder, the frames")
    lines.append(" * between hurts. tools/gen_rooms.py parse_hazards. */")
    lines.append("typedef struct { short room; float x, y, z, height, radius, interval, damage; } RoomHazard;")
    lines.append(f"#define ROOM_HAZARD_COUNT {len(cells)}")
    lines.append("static const RoomHazard room_hazards[] = {" + (",".join(cells) or "{0}") + "};")
    print(f"{len(cells)} hazards")
    lines.append(f"#define ROOM_LIFT_COUNT {len(lifts)}")
    lines.append("static const RoomLift room_lifts[] = {" + (",".join(lifts) or "{0}") + "};")
    lines.append("static const MissionInfo missions[MISSION_COUNT] = {")
    for mission, (first, end, sets) in MISSIONS.items():
        per = []
        for difficulty in range(5):
            cells = []
            for name in names:
                if name in sets and compile_room_script(mission, name, rooms[name]["groups"], sets[name], difficulty):
                    v = f"m{mission}_{difficulty}_{name}_ops"
                    cells.append(f"{{{v},(short)(sizeof({v})/sizeof(RoomOp))}}")
                else:
                    cells.append("{0,0}")
            per.append("{" + ",".join(cells) + "}")
        # The end is the number of the room whose door leaves the mission.
        goal = GOALS.get(mission)
        tail = (f',{index[goal[0]]},{index[goal[2]]},{{{goal[1][0]:.1f}f,{goal[1][1]:.1f}f,{goal[1][2]:.1f}f}}' if goal
                else ',ROOM_NONE,ROOM_NONE,{0,0,0}')
        tail += f',{FIRST_START.get(mission, 0)},{index[CLEAR_ROOMS[mission]] if mission in CLEAR_ROOMS else "ROOM_NONE"}'
        lines.append(f'    [{mission - 1}] = {{{index[first]},{int(end) if end else "ROOM_NONE"},{{' + ",".join(per) + "}" + tail + "},")
    lines.append("};")
    args.header.write_text("\n".join(lines) + "\n")
    write_crystals(args.iso, args.header.parent / "crystal_runtime.h")
    write_secret_orbs(args.iso, args.header.parent / "secret_orbs_runtime.h")
    write_blocks(args.iso, args.header.parent / "blocks_runtime.h")
    write_hourglass(args.iso, args.header.parent / "hourglass_runtime.h")


if __name__ == "__main__":
    main()
