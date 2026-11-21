# The enemy survey's places (docs/coop/PLAN.md, "Survey"): each family's place, puts, names and settings, and the
# families left out with why. Dot-sourced by tools\coop\survey.ps1 (which says how the places were chosen) and by
# tools\coop\play_family.ps1, so both use the one table.
# "reach": how far from the nearest of the family's enemies each Link is put before each swing (tools\coop\survey.ps1's
# strike setting, 1.8 m when not given; more for the big bodies) [guess: from the bodies' size, not read]. "dies": the
# family's enemies are taken to die within a run's swings, so a death seen in both games is asked of the run [guess:
# the small ones, their life not read]. "nofight": why a sword's blows on it are not certain, said when they are missing.
# Each family: place (where, in words), the two puts (x,y,z), the names that must have a judged copy (a name ending
# in * stands for every name it begins), and the prefixes whose findings count. "seen" says what a run has shown there.
$families = @(
    @{f = 'Bokoblin'; place = 'west camp -447 132 622 (E-5): Middle p965c2117291356fd, a Dark, six Juniors; a Moblin'; a = '-445.8,133.3,609.8'; b = '-450.6,133.5,610.6'; names = 'Enemy_Bokoblin_Middle'; counted = ''; seen = 'step6_run.ps1 west, passed in PLAN step 6.1'; dies = 1}
    @{f = 'Bokoblin_Boss'; place = 'F-7 567 200 2396: Boss_Middle p918d1c899f92b6ec with four Middles and an Armor_Middle'; a = '565.6,201.3,2401.6'; b = '569.6,201.3,2405.6'; names = 'Enemy_Bokoblin_Boss_*'; counted = 'Enemy_Bokoblin_Boss_'}
    @{f = 'Bokoblin_Bone'; place = 'F-2 740 285 -2395 (the Lost Woods): three Bone_Junior_AllDay (p611e5d4135541238) and a Moriblin_Bone'; a = '738.9,285.9,-2399.0'; b = '742.9,286.1,-2403.0'; names = 'Enemy_Bokoblin_Bone_*'; counted = 'Enemy_Bokoblin_Bone_'; dies = 1}
    @{f = 'Moriblin'; place = 'moblin camp -445 127 1120 (E-6): Moriblin_Middle pe2251e4b7545f750 and seven Bokoblin_Middles'; a = '-442.5,128.3,1125.3'; b = '-448.1,128.3,1125.1'; names = 'Enemy_Moriblin_Middle'; counted = 'Enemy_Moriblin_Junior,Enemy_Moriblin_Middle,Enemy_Moriblin_Senior,Enemy_Moriblin_Dark'; seen = 'step6_run.ps1 moblin, layered (PLAN step 6.2); here at the defaults, on its replays'; reach = '2.5'}
    @{f = 'Moriblin_Bone'; place = 'F-2 208 282 -2273 (the Lost Woods): two Moriblin_Bone_Junior_AllDay (pf80db3508f00d769), three Bokoblin_Bone'; a = '206.9,282.4,-2277.2'; b = '210.9,282.2,-2281.2'; names = 'Enemy_Moriblin_Bone_*'; counted = 'Enemy_Moriblin_Bone_'; reach = '2.2'; dies = 1}
    @{f = 'Lizalfos'; place = 'I-6 3803 433 1675: Middle p6bcefb771e62ef3c, a Guard_Middle and an Ice'; a = '3801.9,434.7,1671.0'; b = '3805.9,433.3,1667.0'; names = 'Enemy_Lizalfos_*'; counted = 'Enemy_Lizalfos_'}
    # (the Horriblin place moved, 2026-11-20: the tester found the H-6 2232 144 1524 place broken as the Like Like's,
    # the put landing among walls that are not drawn; its two Juniors hang under the same white-cliff tunnel object,
    # FldObj_CliffWhiteTunnel_A_01, 13 m off. Of the 13 surface Horriblin placements with no Presence, the others are
    # that tunnel's second Junior, seven Seniors inside Hyrule Castle (castle interiors, AreaCulling within 12 m), two
    # Seniors in the castle's corridors and one in its escape passage; this G-3 Junior (its CreateHorablinMovingType 1,
    # Hanging) is the only one outdoors with no tunnel, cave or castle interior within 30 m [read: the map's Banc
    # files]. It hangs about 6.5 m above the minerals on the ground under it, by Death Mountain's hardened lava: a Link
    # without fire protection may burn there [guess: the heat there is not read]; a "Link died" line says so)
    @{f = 'Horablin'; place = 'G-3 1632 435 -1869 (Eldin, by hardened lava): a Horablin_Junior hanging (p1018a6af15a3fcbe; another Junior 14 m off), no tunnel, cave or castle within 30 m; both Links put on the ground under it'; a = '1627.6,429.2,-1867.0'; b = '1623.6,429.2,-1863.0'; names = 'Enemy_Horablin_*'; counted = 'Enemy_Horablin_'}
    @{f = 'Lynel'; place = 'D-4 -1554 215 -139: Lynel_Junior pbba5089292f5b303, alone, facing +z; both Links put 8 m in front of it, B 2.5 m beside A (put 12 m behind it, it walked off unseeing in the second run; with B 4 m behind A, the distance hand-over gave it back to A after each pause that gave it to B, in the sixth run)'; a = '-1555.1,215.6,-130.5'; b = '-1552.6,215.6,-130.5'; names = 'Enemy_Lynel_*'; counted = 'Enemy_Lynel_'; env = 'TOTK_COOP_EN_HANDOVER=0'; reach = '2.5'}
    @{f = 'Giant'; place = 'E-3 -742 187 -1263: Giant_Junior (Hinox) p9e17d1551063fd24, alone'; a = '-743.8,188.1,-1272.8'; b = '-739.8,188.1,-1276.8'; names = 'Enemy_Giant_*'; counted = 'Enemy_Giant_Junior,Enemy_Giant_Middle,Enemy_Giant_Senior'; reach = '4.0'}
    @{f = 'Golem'; place = 'J-2 4063 256 -2973: Golem_Junior (Talus) p4eacdd6cc5cfa8b0, alone'; a = '4061.2,256.8,-2982.9'; b = '4065.2,256.5,-2986.9'; names = 'Enemy_Golem_Junior'; counted = 'Enemy_Golem_Junior,Enemy_Golem_Middle,Enemy_Golem_Senior,Enemy_Golem_Fire,Enemy_Golem_Ice'; reach = '4.0'}
    @{f = 'Golem_Fort'; place = 'cliff lookouts -110 145 798 (E-5): Golem_Fort_A pc8344ccd6156d492 6 m from two Guard_Junior_Cliff'; a = '-110.7,144.8,798.2'; b = '-111.7,145.3,800.4'; names = 'Enemy_Golem_Fort_A'; counted = 'Enemy_Golem_Fort_A'; seen = 'step6_run.ps1 cliff: the Golem woke and was judged (PLAN step 6.1)'; reach = '4.0'}
    @{f = 'Golem_Little'; place = 'B-3 -3643 292 -1121: four Golem_Little (Pebblit, p498e1ab6c1f9d2d0); both Links put on the Pebblits'' +z side, 16 to 20 m from the -z drop (put at its edge, B was struck off it at its 26 s in the fifth run and fell 112 m; 4 m beyond, 98 m in the second); A where a Pebblit and A stood in the fifth run, B by the placed objects at -3643 295 -1105 [guess: the ground +z of -1102 is not read]'; a = '-3641.5,295.1,-1108.0'; b = '-3645.0,296.1,-1104.5'; names = 'Enemy_Golem_Little*'; counted = 'Enemy_Golem_Little'; reach = '1.2'; dies = 1}
    @{f = 'Sandworm'; place = 'A-7 -4797 133 2800 (desert): Sandworm (Molduga) p0a00113ed5e79610, on a rail; B put 2.5 m beside A (put 4 m off, the Links stood 30 to 90 m apart in the fifth run once its jumps had thrown them, and the Molduga went to the nearer Link four times, so neither game ran it at its pause) [guess: a jump that throws the two Links apart still parts them]'; a = '-4798.6,134.2,2786.4'; b = '-4796.1,134.2,2786.4'; names = 'Enemy_Sandworm'; counted = 'Enemy_Sandworm'; nofight = 'the Molduga swims under the sand: a sword reaches it only when it is thrown up'}
    # (the Like Like place moved, 2026-11-20: at I-7 3222 161 2640, a ravine 23 m from a white-cliff tunnel object
    # (FldObj_CliffWhiteTunnel_A_01, with its _Far model) and 33 m from cliff parts, the tester saw the Like Likes stand
    # on air and walked into walls not drawn, in both windows, and every survey there was NOT JUDGED. It is no cave: no
    # actor of a Banc/MainField/Cave group lies within 150 m, and a cave is an actor of its own group, Cave_<name> with
    # its Phive body. Which object's collision stood undrawn is not read; the new place has no tunnel, cliff part or
    # cave within 30 m, its nearest big objects rocks 8 to 14 m off and a Korok tent at 35 m [read: the map's Banc files])
    @{f = 'LikeLike'; place = 'H-6 2652 128 1876: a LikeLike_Plane alone in the open (p120d18e4f2db2ea3), no tunnel, cliff part or cave within 30 m; A put 2.5 m in front of it'; a = '2651.9,128.8,1873.7'; b = '2654.9,128.8,1869.7'; names = 'Enemy_LikeLike_*'; counted = 'Enemy_LikeLike_'; stands = 'a Like Like stays where it is placed'}
    @{f = 'Zombie'; place = 'B-7 -3544 108 2655 (desert), by a Gibdo nest: three Zombie_Junior (Gibdo, p99e735c93f785a2a) with no Presence'; a = '-3545.8,109.5,2650.9'; b = '-3541.8,109.5,2646.9'; names = 'Enemy_Zombie_Junior*'; counted = 'Enemy_Zombie_Junior'}
    @{f = 'Zombie_Boss'; place = 'cave under the desert, Cave_GerudoDesert_0044 -2495 70 3724: two Zombie_Boss_Junior (Moth Gibdo, p5f87d0dae1841936) with no Presence; a CaveMaster_Senior, Chuchus, Keese and Pebblits in the cave'; a = '-2496.1,64.3,3719.5'; b = '-2492.1,64.3,3715.5'; names = 'Enemy_Zombie_Boss_*'; counted = 'Enemy_Zombie_Boss_'; nofight = 'Moth Gibdos fly: a blow lands only when one comes down'}
    @{f = 'Chuchu'; place = 'Great Sky Island 694 1593 1448: two Chuchu_Ice_Junior (p18bd6337a937eaf5), seen in the Zonau_Golem run; a Zonau_Golem_Junior and a CaveMaster within 60 m'; a = '692.3,1593.6,1443.6'; b = '689.3,1593.6,1439.6'; names = 'Enemy_Chuchu_*'; counted = 'Enemy_Chuchu_'; dies = 1}
    @{f = 'Keese'; place = 'F-2 728 290 -2315 (the Lost Woods): three Keese_AllDay (p474785cbbbc9c023), seen in the Bokoblin_Bone run; a Fire Like Like, a Fire Chuchu, an Octorok within 60 m'; a = '726.2,286.6,-2319.1'; b = '730.2,286.8,-2323.1'; names = 'Enemy_Keese*'; counted = 'Enemy_Keese'; dies = 1; nofight = 'Keese fly: a blow lands only when one swoops to a Link'}
    @{f = 'Wizzrobe'; place = 'D-4 -1558 128 -529: Wizzrobe_Electric p3efd5bbba8516f79, alone'; a = '-1559.4,126.8,-535.0'; b = '-1555.4,126.8,-539.0'; names = 'Enemy_Wizzrobe_*'; counted = 'Enemy_Wizzrobe_'; nofight = 'the Wizzrobe floats and blinks away: a blow lands only when it comes down'}
    @{f = 'Treant'; place = 'H-7 2368 335 2664: Treant_D_Dummy pd8f591beb2b2e689 and two Treant_Broadleaf_Dummy (Evermeans); a Bokoblin_Senior; both Links put on the +x side, where an Evermean walked in the first run (put on the -x side, A was struck 30 m west in the fifth run, slid off the slope by the cliff wall at 2358 2648 and fell 58 m)'; a = '2379.5,335.4,2657.5'; b = '2382.5,335.5,2653.5'; names = 'Enemy_Treant_*'; counted = 'Enemy_Treant_'}
    @{f = 'Toby'; place = 'H-6 2738 224 1193: Toby_Junior (Aerocuda) pcd315cc9ade95df8, alone'; a = '2736.7,225.0,1197.9'; b = '2740.7,225.0,1201.9'; names = 'Enemy_Toby_*'; counted = 'Enemy_Toby_'; dies = 1; nofight = 'the Aerocuda flies: a blow lands only when it swoops to a Link'}
    @{f = 'Zonau_Robot'; place = 'G-7 1984 299 2502: two Zonau_Robot_Middle (constructs, p90760799d59e1297); both Links put 10 to 12 m +x of them, by the placed objects at 1994 to 2003 301 2494 to 2499 (on their -x side blows of the constructs pushed both Links off the -x edge near 1974 in the fifth run, 156 m down; B at 1986 2493 was struck off the -z edge in the third) [guess: the +x edge of the island is not read; the objects stop at 2003]; B 3 m +z of A, where its walk at its 60 s (4 m -x, 1.6 m -z) ended in the seventh run, at A''s spot (from 1996.5 2494 it walked into a hole at 1991 2492 and fell 17 m); since the eleventh run B walks no more and stays at its put until the strike puts'; a = '1993.5,301.6,2497.0'; b = '1995.0,301.8,2500.0'; names = 'Enemy_Zonau_Robot_*'; counted = 'Enemy_Zonau_Robot_'; env = 'TOTK_COOP_EN_HANDOVER=0'}
    @{f = 'Zonau_Golem'; place = 'Great Sky Island 816 1670 1456: two Zonau_Golem_Junior (captain constructs, p84e5b7e44c215358)'; a = '814.7,1671.0,1448.5'; b = '818.7,1671.0,1444.5'; names = 'Enemy_Zonau_Golem_*'; counted = 'Enemy_Zonau_Golem_'; reach = '2.5'}
    @{f = 'Bokoblin_Archer'; place = '3908 219 -2953 (the tester''s Talus play): Bokoblin_Guard_Middle pcdd92863e86f0854 on a lookout, its arrows fused with an ElectricalFruit (its placement''s EquipmentUser_Attachment_Arrow, research enemy/gaps R46); both Links 12 m west of it, put 6 m above its height [guess: the ground under the put is not read; a Link falls to it, and a FELL line says so]'; a = '3896.0,225.4,-2953.3'; b = '3896.0,225.4,-2950.8'; names = 'Enemy_Bokoblin_Guard_Middle'; counted = 'Enemy_Bokoblin_Guard'; nofight = 'an archer on a lookout: its blows on a Link are arrows, and the Links swing at it only if the strike put reaches its lookout'}
)
# Left out of this pass, and why (PLAN.md "Survey" has the same list).
$leftOut = @(
    'Lizalfos_Bone: no placement on the surface or the sky islands'
    'Giant_Bone: its six surface placements are not AllDay forms, so likely night-only [inferred from the names]; the AllDay ones are in caves and the Depths'
    'Mogurudo (Frox): placed in the Depths only (MinusField); the Molduga is Sandworm, above'
    'Keese_Swarm: all 37 surface placements fly a rail (Rails in each); where the swarm goes along it is not read'
    'Kohga, Assassin_Senior: bosses, placed in the Depths only'
    "Assassin (Yiga): no placement on the surface, the sky islands or in the caves stood as an enemy in the runs. 130 on the surface and 6 in a cave wait on a DisguiseAssassin flag; the nine at E-6 are the Tribune disguise event's and never appeared (first run); the gatekeepers outside the B-6 hideout never appeared either (second run); the others stand with an Npc_Assassin and the cave's or hideout's event"
    'Bee (Enemy_Bee_Swarm): no placement on the surface or the sky islands'
    "CaveMaster (Bubbulfrog): at Cave_GerudoDesert_0044 the CaveMaster_Senior p6d4f284dfe6f6350 was made in neither game in the fifth run, its Links put 4 m from it, nor in that run's Zombie_Boss fight 17 m from it on the cave floor (no record line, no owner line); on the surface place I-4 A fell 582 m into the Depths (second run) [guess: the camp save has it defeated, as a Bubbulfrog does not come back; its flag not read]"
    "Drake (Gleeok): at D-6 the Gleeok stood in Wait on its spot in all three runs and shot from there; its flight never started, and what starts it is not read, so the copy was never judged beyond Wait"
    "Zonau_BlockMaster (Flux Construct): it flew, shot its blocks and was judged moving (lag 70 ms in the third run), but no run judged its fight: the checker records an attack armed only at the SensorHit arm call (main+0x1bf20cc), while its attacks are its blocks, swept as rigid bodies (research enemy R19, F18) [guess: they never make that call; only its flying form's shots were seen], and no block struck a Link in three runs. A follow-up for the record, not the place"
    "Octarock (Octorok): the two Forest Octoroks at H-5 stayed hidden (HideWait) for the whole run in four runs with the Links 5 to 9 m and 12 to 18 m off, in front of them (in the sixth run 18 and 28 degrees off their facing, read from their placement); an Octorok that noticed a Link 38 to 53 m off went back into hiding without a shot (sixth run, the Zonau_Robot place). Its waking is a perception search and a territory check made by native code that the graph files do not hold, and its arming is among the 22 not found, so no place could be made certain"
    'Dragon_*: the four dragons, placed in DeepHole, not fought'
    'Bosses (DungeonBoss*, MiddleBoss*, Ganondorf, PhantomGanon) and enemy parts (arms, heads, weak points, bullets): out of the first pass'
)

# The special moves forced for certain (tools\coop\survey.ps1 -Cases <names|all>; the tester's list, 2026-11-20). Each
# runs as a family does, at the place of "of" (its puts, names, reach and settings), with "extra" in both games and
# "extraA" in game A only, and is judged on its proof as well: "proof", a regex of the animation commands ("coop: en:
# pos:" lines) the move plays, must be played by the enemy's owner in one game and by its copy in the other; "logproof",
# a regex of log lines, must be in either game's log. A case short of its proof is NOT JUDGED, never PASS.
# TOTK_COOP_TEST_VERB (coop_enemy_act.c en_test_verb) asks the enemy's own game for an action verb
# (build\re\enemy\verbs\action_verbs_ids.tsv). The verbs, the commands' names and the spots are from the moves reader's
# notes (the research repository's enemy\moves) and the eleventh survey's records; where one is a guess it says so.
$specials = @(
    @{s = 'lynel-charge'; of = 'Lynel'; extra = 'TOTK_COOP_TEST_VERB=40,84,8000,1500,Enemy_Lynel,0x85'; proof = 'RushAttack';
      note = 'verb RushAttack 0x85 every 8 s; the charge plays RushAttackStart/End (the moves notes, seen in an earlier run)'}
    @{s = 'horriblin-hang'; of = 'Horablin'; extra = 'TOTK_COOP_TEST_VERB=40,84,12000,1000,Enemy_Horablin,0x10'; proof = 'WaitRoof|Ceiling|Hanging|Roof';
      note = 'verb JumpToCeiling 0x10 every 12 s; the hang plays WaitRoof (seen 272 frames in the eleventh run) [guess: that the verb sends a landed one back up]'}
    @{s = 'talus-ore'; of = 'Golem'; up = '9.0'; reach = '0.5'; proof = 'Damage|Down'; logproof = 'took \d+ life from the copy of Enemy_Golem|another player.s hits take \d+ life from Enemy_Golem';
      note = 'each Link put 9 m above the Talus, its back, before each swing (TOTK_COOP_TEST_STRIKE with <up>) [guess: the ore stands there; the Junior is 8.8 m tall]; a blow is its ore''s (no contact of a Link on a Talus is recorded), shown by the life it lost'}
    @{s = 'likelike-swallow'; of = 'Toby'; names = 'Enemy_LikeLike_*'; counted = 'Enemy_LikeLike_'; reach = '1.5';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_LikeLike_Plane@30;TOTK_COOP_TEST_SPAWN_AT=2738.7,225.0,1199.9';
      proof = '^Eat(?!Search|AttackStart|AttackFail)|Spit|Digest';
      note = 'a Like Like made between the two Links'' spots at the Aerocuda place (flat ground both stood on in every run) [guess: the ground between them], each Link put 1.5 m in front of it before each swing; the swallow is any Eat command past EatSearch, EatAttackStart and EatAttackFail [guess: its names]'}
    # (the parts repro, 2026-11-20: a Talus throws its arms and repairs them; the cause-B fix passes when check.py has no
    # parts-count, parts-double, part-stuck, part-owner or parts-shown finding and both games play the throw and the repair)
    # (the weather repro, 2026-11-20: the host's weather fades to rain from 45 s; the guest pinned to it passes when
    # sync_audit.py has no weather-state or weather finding, its rain within 0.25 of the host's at every second)
    @{s = 'weather-change'; of = 'Bokoblin'; extraA = 'TOTK_COOP_TEST_WEATHER=45,2'; logproof = 'weather: pinned to the host.s: \d+>2 at 0\.[0-9]';
      note = 'the host (game A) asks for rain (type 2) with a fade at 45 s by the game''s own request (TOTK_COOP_TEST_WEATHER); the guest is pinned to its fade and shown its rainfall'}
    @{s = 'talus-throw'; of = 'Golem'; extra = 'TOTK_COOP_TEST_VERB=40,110,9000,3000,Enemy_Golem,0x8a'; proof = 'Throw_R|Throw_L|RepairArm';
      note = 'verb RangedAttack 0x8a every 9 s, held 3 s (its arm throw, research enemy/moves Talus.md), the Links put 9 m off: the Talus throws by itself only at 14 m or more, or with its target over 1 m below it, and punches nearer (research enemy/gaps R67 2), so the verb is its own request rewritten to the throw, with this Link''s place as AttackPos; before that rewrite it was never answered, and the Talus throws by itself at range (153 throw and repair commands with the Links 15 m off, none at the family''s 4 m; at 15 m both Links fell 165 m off the place); the throw plays Throw_R or Throw_L and the regrow RepairArm_R or RepairArm_L'; reach = '9'}
    @{s = 'evermean-death'; of = 'Treant'; extra = 'TOTK_COOP_EN_TEST_KILL=60'; logproof = 'part tomb: .*Treant.*Dummy';
      note = 'each game kills the enemy it runs nearest its Link at 60 s (TOTK_COOP_EN_TEST_KILL), an Evermean at this place: its Dummy (the tree) is deleted with it and tombed for the other game (coop_enemy.c "A placed part"); judged by the tomb line and by no Evermean or tree left in one game only'}
    @{s = 'captain-device'; of = 'Chuchu'; extra = 'TOTK_COOP_EN_TEST_DEVON=40'; logproof = 'device: the copy .* device is (on|off) now, as its owner';
      note = 'the Dark captain near the Chuchu place holds a fused flamethrower; the copy is given this game''s own by its fuse call, and its on and off follow its owner''s (TOTK_COOP_EN_DEVON); from 40 s each copy''s device is asked on (TOTK_COOP_EN_TEST_DEVON); judged by a copy''s device taking its owner''s state'}
    @{s = 'molduga-bomb'; of = 'Sandworm'; extra = 'TOTK_COOP_TEST_SPAWN=SpObj_TimerBomb_A_01+SpObj_TimerBomb_A_01+SpObj_TimerBomb_A_01@66.5'; reach = '10';
      proof = 'Eat|InsideBomb|Confus|Down';
      note = 'three Zonai time bombs beside each game''s Link from 66.5 s, each Link put 10 m from the Molduga before each swing: it charges (Tackle) by itself, and only its charge eats, only what its body hits (research enemy/gaps R67 4); in the survey gate the bombs were made in A only and lay 17 m or more off, and the verb RushAttack 0x85 it was asked never took [guess: that a time bomb is what it eats]'}
)
# Not forced: the Hinox's eye. No setting chooses a blow's kind (a made-up hit is points only, TOTK_COOP_EN_TEST_HIT), and
# a sword does not reach an eye some 9 m up; a bow aimed by an input script is not tried. Its weak-point reaction from the
# other player's blow is not carried either (the owner gets points only, coop_enemy_hit.c): a hit-kind message first.
