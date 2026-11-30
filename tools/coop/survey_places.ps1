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
    # (The places' Link spots checked 2026-11-23 against every Link stand on record: the survey and test records'
    # check.jsonl and the tester's play sessions. A stand is a Link still 2 s or more that then walked 1 m or more
    # with no put between: a put held in a wall stays still. A spot counts as stood on when a stand is within 0.5 m
    # level and up to 3.5 m below it. The spots moved and those flagged say so above their entries; a flagged entry's
    # nostand names the game whose spot has none, a or b, and play_next.ps1 -List says so)
    # (41 places' spots moved 2026-11-26 by tools/coop/place_spots.py, each entry's "moved" naming its old two: the move
    # tour's pre-check refused 57 of the 85 places by its 12 m clear rule, their spots set 4 to 10 m from the enemy before
    # that rule. The new ones are recorded floors 0.3 m up, 13 to 25 m from the place's own enemies, 3 to 8 m apart.
    # Nine stand off their enemy's level, no level pair being recorded there: Horablin +6 to +7 m (the enemy above the
    # spot), Zombie_Boss +8, Keese +3 to +5, Wizzrobe +3, Lizalfos_Dark +11, Bokoblin_D +2.5, Golem_D +6 to +7, Keese_D +6,
    # Bokoblin_Archer +9 to +10. The move tour's puts take its enemy at any height (TOTK_COOP_TEST_STRIKE_ANY_H in
    # survey.ps1's leash), so it reaches them; a strike put without it passes over one more than 2.5 m above the Link)
    @{f = 'Bokoblin'; place = 'west camp -447 132 622 (E-5): Middle p965c2117291356fd, a Dark, six Juniors; a Moblin'; a = '-443.0,132.5,609.2'; b = '-444.4,132.5,606.5'; names = 'Enemy_Bokoblin_Middle'; counted = ''; seen = 'step6_run.ps1 west, passed in PLAN step 6.1'; dies = 1; moved = '2026-11-26 from -445.8,133.3,609.8 and -450.6,133.5,610.6'}
    # (the Boss place's spots moved 2026-11-26: the old ones, 565.6,201.3,2401.6 and 569.6,201.3,2405.6, stood 6.2 and 10.3 m
    # from the Boss and 1.6 and 1.9 m over their recorded floors, and the pre-check refused the place. The new ones are
    # floors Links stood still on in the Boss place's runs (build/survey/Bokoblin_Boss, net-sim's lan-wp), 0.3 m over
    # them, 15 m from the Boss and 13 m or more from every enemy of the camp, 6 m apart)
    @{f = 'Bokoblin_Boss'; place = 'F-7 567 200 2396: Boss_Middle p918d1c899f92b6ec with four Middles and an Armor_Middle'; a = '566.2,199.7,2410.6'; b = '572.2,199.7,2409.6'; names = 'Enemy_Bokoblin_Boss_*'; counted = 'Enemy_Bokoblin_Boss_'}
    @{f = 'Bokoblin_Bone'; place = 'F-2 740 285 -2395 (the Lost Woods): three Bone_Junior_AllDay (p611e5d4135541238) and a Moriblin_Bone'; a = '728.3,285.9,-2400.1'; b = '731.6,285.4,-2406.1'; names = 'Enemy_Bokoblin_Bone_*'; counted = 'Enemy_Bokoblin_Bone_'; dies = 1; moved = '2026-11-26 from 738.9,285.9,-2399.0 and 742.9,286.1,-2403.0'}
    @{f = 'Moriblin'; place = 'moblin camp -445 127 1120 (E-6): Moriblin_Middle pe2251e4b7545f750 and seven Bokoblin_Middles'; a = '-438.1,127.6,1115.8'; b = '-445.6,127.5,1113.8'; names = 'Enemy_Moriblin_Middle'; counted = 'Enemy_Moriblin_Junior,Enemy_Moriblin_Middle,Enemy_Moriblin_Senior,Enemy_Moriblin_Dark'; seen = 'step6_run.ps1 moblin, layered (PLAN step 6.2); here at the defaults, on its replays'; reach = '2.5'; moved = '2026-11-26 from -442.5,128.3,1125.3 and -448.1,128.3,1125.1'}
    @{f = 'Moriblin_Bone'; place = 'F-2 208 282 -2273 (the Lost Woods): two Moriblin_Bone_Junior_AllDay (pf80db3508f00d769), three Bokoblin_Bone'; a = '206.3,281.7,-2291.3'; b = '207.5,281.6,-2286.7'; names = 'Enemy_Moriblin_Bone_*'; counted = 'Enemy_Moriblin_Bone_'; reach = '2.2'; dies = 1; moved = '2026-11-26 from 206.9,282.4,-2277.2 and 210.9,282.2,-2281.2'}
    @{f = 'Lizalfos'; place = 'I-6 3803 433 1675: Middle p6bcefb771e62ef3c, a Guard_Middle and an Ice'; a = '3815.5,435.0,1669.0'; b = '3815.2,434.6,1665.4'; names = 'Enemy_Lizalfos_*'; counted = 'Enemy_Lizalfos_'; moved = '2026-11-26 from 3801.9,434.7,1671.0 and 3805.9,433.3,1667.0'}
    # (the Horriblin place moved, 2026-11-20: the tester found the H-6 2232 144 1524 place broken as the Like Like's,
    # the put landing among walls that are not drawn; its two Juniors hang under the same white-cliff tunnel object,
    # FldObj_CliffWhiteTunnel_A_01, 13 m off. Of the 13 surface Horriblin placements with no Presence, the others are
    # that tunnel's second Junior, seven Seniors inside Hyrule Castle (castle interiors, AreaCulling within 12 m), two
    # Seniors in the castle's corridors and one in its escape passage; this G-3 Junior (its CreateHorablinMovingType 1,
    # Hanging) is the only one outdoors with no tunnel, cave or castle interior within 30 m [read: the map's Banc
    # files]. It hangs about 6.5 m above the minerals on the ground under it, by Death Mountain's hardened lava: a Link
    # without fire protection may burn there [guess: the heat there is not read]; a "Link died" line says so)
    @{f = 'Horablin'; place = 'Horablin_Junior p5b0fd99a96917dff hanging at 2232 144 1524 (another Junior 21 m off), the survey''s first Horablin place (build/survey/Horablin); both Links put on the ground 15 to 16 m from it, 12 m under it'; a = '2234.5,131.7,1516.3'; b = '2229.1,131.9,1514.1'; names = 'Enemy_Horablin_*'; counted = 'Enemy_Horablin_'; moved = '2026-11-26 from G-3 1632 435 -1869 (Eldin, p1018a6af15a3fcbe; spots 1620.5,428.2,-1865.8 and 1623.4,427.4,-1860.5): a 42 m drop 15 m from its spots took A''s pushed Link in build/night-moves/Horablin, and a recorded floor 115 m down 7 m from them (build/gate/b6/special-horriblin-hang), tour_precheck.py drop_near'}
    @{f = 'Lynel'; place = 'D-4 -1554 215 -139: Lynel_Junior pbba5089292f5b303, alone, facing +z; both Links put 8 m in front of it, B 2.5 m beside A (put 12 m behind it, it walked off unseeing in the second run; with B 4 m behind A, the distance hand-over gave it back to A after each pause that gave it to B, in the sixth run)'; a = '-1566.0,215.6,-120.4'; b = '-1563.2,215.4,-115.9'; names = 'Enemy_Lynel_*'; counted = 'Enemy_Lynel_'; reach = '2.5'; moved = '2026-11-26 from -1555.1,215.6,-130.5 and -1552.6,215.6,-130.5, then from -1555.9,214.7,-125.5 and -1551.6,214.5,-124.9 (a drop within 20 m, tour_precheck.py drop_near)'}
    @{f = 'Giant'; place = 'E-3 -742 187 -1263: Giant_Junior (Hinox) p9e17d1551063fd24, alone; A put 14 m off (10 m was under the tour pre-check''s 12 m)'; a = '-743.8,188.1,-1277.2'; b = '-739.8,188.1,-1276.8'; names = 'Enemy_Giant_*'; counted = 'Enemy_Giant_Junior,Enemy_Giant_Middle,Enemy_Giant_Senior'; reach = '4.0'}
    @{f = 'Golem'; place = 'J-2 4063 256 -2973: Golem_Junior (Talus) p4eacdd6cc5cfa8b0, alone'; a = '4061.9,255.6,-2986.6'; b = '4065.2,255.7,-2986.9'; names = 'Enemy_Golem_Junior'; counted = 'Enemy_Golem_Junior,Enemy_Golem_Middle,Enemy_Golem_Senior,Enemy_Golem_Fire,Enemy_Golem_Ice'; reach = '4.0'; moved = '2026-11-26 from 4061.2,256.8,-2982.9 and 4065.2,256.5,-2986.9'}
    @{f = 'Golem_Fort'; place = 'cliff lookouts -110 145 798 (E-5): Golem_Fort_A pc8344ccd6156d492 6 m from two Guard_Junior_Cliff'; a = '-115.8,141.0,791.1'; b = '-120.3,140.7,795.9'; names = 'Enemy_Golem_Fort_A'; counted = 'Enemy_Golem_Fort_A'; seen = 'step6_run.ps1 cliff: the Golem woke and was judged (PLAN step 6.1)'; reach = '4.0'; moved = '2026-11-26 from -110.7,144.8,798.2 and -111.7,145.3,800.4'}
    @{f = 'Golem_Little'; place = 'B-3 -3643 292 -1121: four Golem_Little (Pebblit, p498e1ab6c1f9d2d0); both Links put 22 to 28 m west of them on floors Links stood still on, at the Pebblits'' height (moved 2026-11-26 from their +z side, 16 to 20 m from the -z drop: put at its edge, B was struck off it at its 26 s in the fifth run and fell 112 m; 4 m beyond, 98 m in the second)'; a = '-3665.1,293.9,-1106.1'; b = '-3670.9,294.7,-1103.5'; names = 'Enemy_Golem_Little*'; counted = 'Enemy_Golem_Little'; reach = '1.2'; dies = 1; moved = '2026-11-26 from -3641.5,295.1,-1108.0 and -3645.0,296.1,-1104.5, then to the Pebblits'' level'; wake = '-3646.1,294.7,-1108.2'}
    # (Sandworm, 2026-11-23: game 1's spot put on the stand at -4800.62 133.21 2784.80
    # (build\survey-force11\special-molduga-bomb\A), 2.6 m from the earlier one. FLAG: game 2's spot has no
    # recorded stand within 4 m; the nearest is game 1's, 4.8 m off)
    @{f = 'Sandworm'; nostand = 'b'; place = 'A-7 -4797 133 2800 (desert): Sandworm (Molduga) p0a00113ed5e79610, on a rail; B put 2.5 m beside A (put 4 m off, the Links stood 30 to 90 m apart in the fifth run once its jumps had thrown them, and the Molduga went to the nearer Link four times, so neither game ran it at its pause) [guess: a jump that throws the two Links apart still parts them]'; a = '-4799.5,133.5,2775.8'; b = '-4792.0,133.5,2777.2'; names = 'Enemy_Sandworm'; counted = 'Enemy_Sandworm'; nofight = 'the Molduga swims under the sand: a sword reaches it only when it is thrown up'; moved = '2026-11-26 from -4800.6,133.2,2784.8 and -4796.1,134.2,2786.4'}
    # (the Like Like place moved, 2026-11-20: at I-7 3222 161 2640, a ravine 23 m from a white-cliff tunnel object
    # (FldObj_CliffWhiteTunnel_A_01, with its _Far model) and 33 m from cliff parts, the tester saw the Like Likes stand
    # on air and walked into walls not drawn, in both windows, and every survey there was NOT JUDGED. It is no cave: no
    # actor of a Banc/MainField/Cave group lies within 150 m, and a cave is an actor of its own group, Cave_<name> with
    # its Phive body. Which object's collision stood undrawn is not read; the new place has no tunnel, cliff part or
    # cave within 30 m, its nearest big objects rocks 8 to 14 m off and a Korok tent at 35 m [read: the map's Banc files])
    # (the Links on the ground under the wall Like Like, recorded stands: in parts-hang build/survey-cling3 each Link put at
    # y 128.8 fell 5.4 m and stood at 123.43, A's log line 1663 and B's line 1734; at 128.8 the fall guard stopped the
    # family, build/survey-clingdry)
    @{f = 'LikeLike'; place = 'H-6 2652 128 1876: a LikeLike_Plane alone in the open (p120d18e4f2db2ea3), no tunnel, cliff part or cave within 30 m; A put 2.5 m in front of it'; a = '2646.0,123.4,1864.1'; b = '2660.1,123.4,1863.8'; names = 'Enemy_LikeLike_*'; counted = 'Enemy_LikeLike_'; stands = 'a Like Like stays where it is placed'; near = '5.5'; moved = '2026-11-26 from 2651.9,123.5,1873.7 and 2654.9,123.5,1869.7, 2.5 m off, under the pre-check''s 12 m: the night ran a spawn tour with both Links 13 to 16 m off and no swallow came; now the spots are recorded floors 13.3 and 14.6 m off, and A is put 5.5 m off (a recorded floor 5.7 m from it) whenever it stands 3 m farther, inside its LikeLikeParam''s MeleeLength, 9.75 m (Pack/Actor/Enemy_LikeLike_Plane: read; that it is the swallow''s reach is not)'}
    @{f = 'Zombie'; place = 'B-7 -3544 108 2655 (desert), by a Gibdo nest: three Zombie_Junior (Gibdo, p99e735c93f785a2a) with no Presence'; a = '-3543.5,109.2,2641.7'; b = '-3544.0,111.0,2638.5'; names = 'Enemy_Zombie_Junior*'; counted = 'Enemy_Zombie_Junior'; moved = '2026-11-26 from -3545.8,109.5,2650.9 and -3541.8,109.5,2646.9'}
    @{f = 'Zombie_Boss'; place = 'cave under the desert, Cave_GerudoDesert_0044 -2495 70 3724: two Zombie_Boss_Junior (Moth Gibdo, p5f87d0dae1841936) with no Presence; a CaveMaster_Senior, Chuchus, Keese and Pebblits in the cave'; a = '-2491.2,61.8,3714.8'; b = '-2487.5,62.4,3714.8'; names = 'Enemy_Zombie_Boss_*'; counted = 'Enemy_Zombie_Boss_'; nofight = 'Moth Gibdos fly: a blow lands only when one comes down'; moved = '2026-11-26 from -2496.1,64.3,3719.5 and -2492.1,64.3,3715.5'}
    @{f = 'Chuchu'; place = 'the plain Chuchu_Junior: no recorded place of one on the surface (its only recorded ones are Chuchu_Ss, in the sky, with no floor 13 to 25 m off), so its place is refused [reach] and tour_batch.ps1 tours it on the surface arena; the spots here, on the Great Sky Island at 694 1593 1448, hold two Chuchu_Ice_Junior (p18bd6337a937eaf5), and Enemy_Chuchu_* toured those as "Chuchu", build/night-moves/Chuchu, the lead, 2026-11-26'; a = '675.0,1592.7,1449.0'; b = '677.4,1592.9,1446.1'; names = 'Enemy_Chuchu_Junior'; counted = 'Enemy_Chuchu_Junior'; dies = 1; moved = '2026-11-26 from 692.3,1593.6,1443.6 and 689.3,1593.6,1439.6, then from 683.5,1592.7,1430.6 and 684.1,1593.4,1433.9 (a drop within 20 m, tour_precheck.py drop_near)'}
    # (PLAN step 6.3, item 8: the Chuchu place runs at 47 to 54 fps, so a Fire and an Ice Chuchu that attack as copies
    # are judged at two open places with no other enemy within 60 m [read: the map's Banc files, MainField F-2 and
    # D-7]; the Links are put 4 to 5 m from one of the pair, a metre above its placement [guess: the ground there not read])
    # (Chuchu_Fire: FLAG, game 2's spot has no recorded stand within 4 m; the nearest is game 1's, 5.4 m off. A Link
    # put here fell 149 m before, build\chu-place)
    @{f = 'Chuchu_Fire'; nostand = 'b'; place = 'F-2 797 280 -2374 (the Lost Woods, east): two Chuchu_Fire_Junior 33 m apart, no other enemy within 60 m'; a = '801.4,281.3,-2370.7'; b = '796.4,281.3,-2368.7'; names = 'Enemy_Chuchu_Fire_Junior'; counted = 'Enemy_Chuchu_Fire_Junior'}
    @{f = 'Chuchu_Ice'; place = 'D-7 -1330 250 2010: two Chuchu_Ice_Junior side by side, no other enemy within 60 m'; a = '-1326.4,252.8,2023.0'; b = '-1321.8,251.3,2021.2'; names = 'Enemy_Chuchu_Ice_Junior'; counted = 'Enemy_Chuchu_Ice_Junior'; moved = '2026-11-26 from -1330.3,251.5,2014.4 and -1326.3,251.5,2013.4'; wake = '-1329.7,250.8,2012.7'}
    # (the Gloom Hands: MiasmaSwarm is the Phantom Ganon, one map actor whose hidden Swarm body holds up to five MiasmaTentacle
    # hands; research enemy/gaps R74. This F-4 placement has no PlacementType, Presence flag or logic group, so it stands
    # at any time of day [read there]. The swarm and its hands are kinds of the enemy
    # sync (PLAN.md, "The Gloom Hands"); the ground under the put is a guess)
    @{f = 'Gloom'; place = 'F-4 127 137 -954: a MiasmaSwarm (the Gloom Hands), no Presence flag; both Links put 3 m south of it (at 8 m no hand reached a Link: build/run-gloom2)'; a = '127.0,138.0,-951.0'; b = '129.0,138.0,-951.0'; names = 'MiasmaSwarm*'; counted = 'MiasmaSwarm'; env = 'TOTK_COOP_EN_TEST_POSE=1'}
    # (the Gloom Hands' gate A: the same place, the hands taken into the enemy sync as the swarm's children, copies drawn
    # from their owner's pose stream with their bones' scale, which a hand animates up to 0.67 off 1 (build/gate-a-scale);
    # the act layer comes with gate D, once a copy hand's TentacleInfo is set: without it a hand's action enter
    # (main+0x2375b00) read through a null at node+0x50 and crashed both games, build/gate-a)
    @{f = 'Gloom-hands'; place = 'F-4 127 137 -954: a MiasmaSwarm (the Gloom Hands), no Presence flag; both Links put 3 m south of it (at 8 m no hand reached a Link: build/run-gloom2)'; a = '127.0,138.0,-951.0'; b = '129.0,138.0,-951.0'; names = 'Miasma*'; counted = 'Miasma'; env = 'TOTK_COOP_EN_TEST_POSE=1'}
    # (gate B: the same, the owner's hands holding the other player's stand-in, coop_enemy_swarm.c. It needs character
    # sets whose stand-ins keep the Rider: tools/coop/charmod.py sets and make_puppet_pack.py keep RiderRef by default
    # since step 5; with sets made with --keep "" nothing is held, and the hold's lines say so)
    @{f = 'Gloom-hold'; place = 'F-4 127 137 -954: a MiasmaSwarm (the Gloom Hands), no Presence flag; both Links put 3 m south of it (at 8 m no hand reached a Link: build/run-gloom2)'; a = '127.0,138.0,-951.0'; b = '129.0,138.0,-951.0'; names = 'Miasma*'; counted = 'Miasma'; env = 'TOTK_COOP_EN_TEST_POSE=1'}
    @{f = 'Keese'; place = 'F-2 728 290 -2315 (the Lost Woods): three Keese_AllDay (p474785cbbbc9c023), seen in the Bokoblin_Bone run; the Links put where each stood in the play of 2026-11-22 (the old spots put one inside a tree); a Fire Like Like, a Fire Chuchu, an Octorok within 60 m'; a = '738.6,283.6,-2300.9'; b = '741.6,285.1,-2305.5'; names = 'Enemy_Keese*'; counted = 'Enemy_Keese'; dies = 1; nofight = 'Keese fly: a blow lands only when one swoops to a Link'; moved = '2026-11-26 from 722.9,286.0,-2313.2 and 728.7,286.3,-2317.2'}
    @{f = 'Wizzrobe'; place = 'D-4 -1558 128 -529: Wizzrobe_Electric p3efd5bbba8516f79, alone'; a = '-1560.8,124.6,-541.4'; b = '-1557.2,124.2,-543.2'; names = 'Enemy_Wizzrobe_*'; counted = 'Enemy_Wizzrobe_'; nofight = 'the Wizzrobe floats and blinks away: a blow lands only when it comes down'; moved = '2026-11-26 from -1559.4,126.8,-535.0 and -1555.4,126.8,-539.0'}
    @{f = 'Treant'; place = 'F-2 229 280 -2268 (the Lost Woods): Treant_Broadleaf_Dummy p22af4e77055bdafe (Evermean) and three more within 50 m; Stal Bokoblins and Moblins of the Moriblin_Bone place 9 to 22 m off (AllDay, another family). Moved off H-7 2368 335 2664: there an Evermean''s BasicAttack knocked B''s Link into a ragdoll at 65.8 and 76.0 s and it rolled 55 m and 16 m down the slope (build/night-moves/Treant; its recorded floors within 30 m span 322 to 340 m); here they span 280.5 to 282.6 m, flat enough that a knock-down cannot roll a Link off its ground, the lead, 2026-11-26'; a = '221.5,280.9,-2290.3'; b = '219.4,280.9,-2290.9'; names = 'Enemy_Treant_*'; counted = 'Enemy_Treant_'; moved = '2026-11-26 from 2381.1,334.9,2651.5 and 2383.4,335.7,2653.3 (H-7), before that from 2379.5,335.4,2657.5 and 2382.5,335.5,2653.5'}
    @{f = 'Toby'; place = 'H-6 2738 224 1193: Toby_Junior (Aerocuda) pcd315cc9ade95df8, alone'; a = '2741.3,224.2,1206.1'; b = '2746.3,225.6,1203.6'; names = 'Enemy_Toby_*'; counted = 'Enemy_Toby_'; dies = 1; nofight = 'the Aerocuda flies: a blow lands only when it swoops to a Link'; moved = '2026-11-26 from 2736.7,225.0,1197.9 and 2740.7,225.0,1201.9'}
    @{f = 'Zonau_Robot'; place = 'G-7 1984 299 2502: two Zonau_Robot_Middle (constructs, p90760799d59e1297); both Links put 10 to 12 m +x of them, by the placed objects at 1994 to 2003 301 2494 to 2499 (on their -x side blows of the constructs pushed both Links off the -x edge near 1974 in the fifth run, 156 m down; B at 1986 2493 was struck off the -z edge in the third) [guess: the +x edge of the island is not read; the objects stop at 2003]; B 3 m +z of A, where its walk at its 60 s (4 m -x, 1.6 m -z) ended in the seventh run, at A''s spot (from 1996.5 2494 it walked into a hole at 1991 2492 and fell 17 m); since the eleventh run B walks no more and stays at its put until the strike puts'; a = '1997.3,301.1,2496.6'; b = '1996.2,301.1,2499.5'; names = 'Enemy_Zonau_Robot_*'; counted = 'Enemy_Zonau_Robot_'; moved = '2026-11-26 from 1993.5,301.6,2497.0 and 1995.0,301.8,2500.0'}
    @{f = 'Zonau_Golem'; place = 'Great Sky Island 816 1670 1456: two Zonau_Golem_Junior (captain constructs, p84e5b7e44c215358)'; a = '832.5,1670.8,1465.5'; b = '830.9,1671.3,1462.7'; names = 'Enemy_Zonau_Golem_*'; counted = 'Enemy_Zonau_Golem_'; reach = '2.5'; moved = '2026-11-26 from 814.7,1671.0,1448.5 and 818.7,1671.0,1444.5, then from 810.8,1670.5,1443.4 and 815.4,1670.8,1441.7 (a drop within 20 m, tour_precheck.py drop_near)'}
    # The Depths (MinusField; the coverage pass, 2026-11-22). A put reaches it as any put does: the game streams the
    # surface's and the Depths' map cells in one index space (main+0xc9ea34 names a cell: ids under 0x140 are
    # MainField's, 0x140 to 0x3ff MinusField's), and in the second survey's CaveMaster run A's Link, fallen to y -355,
    # had the Depths-only Lizalfos_Dark made around it [read: build\overnight\CaveMaster-crash]. Each place: a placement
    # with no Presence, no IsLevelSensorTarget and no BSA_ForbidCalcEventName, no gloom (Miasma_*, MiasmaSwarm) within
    # 40 m; each put's height 1 m above the median of the objects within 8 m, or above the enemy's own placement where
    # none are [guess: no ground height is read; a put that sinks or falls shows in the FELL line]. The Depths are dark:
    # the pictures show what the game's light shows there.
    @{f = 'Mogurudo'; place = 'Depths -2253 -478 1975: Mogurudo_Junior (Frox) p26b7746911947d00, alone, buried; both Links put 10 m on its -z side, B 2.5 m beside A'; a = '-2251.8,-477.1,1960.0'; b = '-2246.5,-477.3,1959.8'; names = 'Enemy_Mogurudo_Junior'; counted = 'Enemy_Mogurudo_Junior,Enemy_Mogurudo_Middle,Enemy_Mogurudo_Senior'; reach = '8.0'; radius = '60'; side = '1'; seen = 'the first run (build\survey-depths1): both games made it and ran it in turn, it came up under B at its 23 s and threw it 43 m, and A, put at its buried origin by a strike, fell 1892 m through the world at 83 s (the strike now keeps a Link''s height over an enemy 2.5 m below it, and searches 60 m here); the second (build\survey-depths2): both Links, put 4 m from it, fell through the floor at 71 to 73 s, A 4 m and B 9 m from where it had just dived [guess: 4 m from its origin a Link stands inside its body, and its dive takes the Link under the floor]; the third (build\survey-depths3), with the strike at 8 m: neither Link fell, and the fight was judged (FAIL, arm-extra and arm-missed)'; moved = '2026-11-26 from -2252.9,-476.8,1965.2 and -2250.4,-476.8,1965.2'}
    # (Mogurudo_Baby: game 1's spot from a Link's recorded stand. At the earlier 4443.5 -348.5 -2282.7, not a recorded
    # stand, game 1's Link sank 1 m into the ground and stuck (the tester's play, build\sessions\20261122-205154, game 1's
    # travel 14); after its unstick put it stood at 4441.67 -347.58 -2276.22 (its log's "this Link stops falling"). Game
    # 2's spot stood: 4446.00 -348.50 -2282.70, its own log after travel 14)
    # (Mogurudo_Baby, 2026-11-23: both spots put on recorded stands, game 1's at 4440.56 -347.83 -2276.62
    # (build\play-2200-lynel\B), game 2's at 4446.00 -347.45 -2282.70, 1 m over the earlier spot
    # (build\survey-depths2\Mogurudo_Baby\B))
    @{f = 'Mogurudo_Baby'; place = 'Depths 4444 -347 -2279: two Mogurudo_Baby_Junior (baby Froxes, p25b10c3e375b41f2) 10 m apart'; a = '4454.1,-348.3,-2299.5'; b = '4460.7,-348.9,-2297.4'; names = 'Enemy_Mogurudo_Baby_Junior'; counted = 'Enemy_Mogurudo_Baby_Junior'; dies = 1; moved = '2026-11-26 from 4440.6,-347.8,-2276.6 and 4446.0,-347.5,-2282.7'}
    @{f = 'Lizalfos_Dark'; place = 'Depths -3178 -677 -3503 (B-1): Lizalfos_Dark p9c66c85b52702571, a wall-mimic Lizalfos_Dark 12 m off and two Bokoblin_Dark'; a = '-3176.5,-677.2,-3527.7'; b = '-3171.8,-677.0,-3531.4'; names = 'Enemy_Lizalfos_Dark'; counted = 'Enemy_Lizalfos_Dark'; moved = '2026-11-26 from -3178.3,-675.1,-3507.1 and -3175.8,-675.1,-3507.1'}
    # (moved 2026-11-27: the Stalnox stands at -1089.5 -379.7 -54.0 in the records (night-moves Giant_Bone, 283 samples
    # within 0.5 m), 7.5 m from the A put and 10.4 m from the B put before, so the pre-check's clear rule refused build/
    # rib-arm1. Both puts on recorded floors on its -z side, 18 and 14 m from it: A moves-ribs1's B stand 4 s still, B its
    # stand 6 s still)
    @{f = 'Giant_Bone'; place = 'Depths -1093 -380 -47: Giant_Bone_AllDay (Stalnox) p50103a8a84649d4f, alone; both Links put 14 to 18 m on its -z side, B 3.9 m beside A'; a = '-1085.5,-378.0,-72.0'; b = '-1086.6,-378.0,-68.3'; names = 'Enemy_Giant_Bone_AllDay'; counted = 'Enemy_Giant_Bone_'; reach = '4.0'; moved = '2026-11-27 from -1093.0,-377.9,-60.4 and -1087.6,-378.4,-64.1; 2026-11-26 from -1092.7,-379.1,-56.5 and -1090.2,-379.1,-56.5'}
    @{f = 'Assassin_Rider'; place = 'Depths -2419 -308 3514 (a Yiga base): Assassin_Junior_Rider p891bc8a30f631ce3 at the stick of a built vehicle (IsRideNoMoveRidable), a Rider_Bow 45 m off on a rail'; a = '-2419.3,-336.4,3508.1'; b = '-2416.8,-336.4,3508.1'; names = 'Enemy_Assassin_Junior_Rider*'; counted = 'Enemy_Assassin_Junior_Rider'}
    # (the Gleeok: at D-6 its Fire form stood in Wait in all three runs and its flight never started. Its land battle
    # passes to the air battles by SelectorDrakeLandBattleNextPhase, whose one input is a blackboard bool
    # ExternalChangeRequest, and its game parameters hold LandPhaseTime 700 and AirPhaseTime 700 (Enemy_Drake's
    # DrakeGameParam; the unit and who sets the bool are not read). The King Gleeok of the Depths is placed 50 m above
    # the ground of its battle place [read: the map's Banc files], so it starts in the air [guess])
    @{f = 'Drake_Mix'; place = 'Depths 334 -464 -3122 (F-1): Drake_Mix (King Gleeok) pf337052fe9b2958d, placed 50 m above its battle place''s ground; both Links put on the ground 15 m on its +x side'; a = '348.5,-514.4,-3122.1'; b = '348.5,-514.4,-3119.6'; names = 'Enemy_Drake_Mix'; counted = 'Enemy_Drake_Mix'; reach = '4.0'; nofight = 'the King Gleeok flies 50 m up: a blow lands only when it comes down'}
    # (a temple boss's Depths rematch: each of the four bosses has three Underground placements on a Depths battle
    # ground (MinusObj_BattleGround_A_01, a DarkRevealSphere), with no Presence and no forbidding event; each starts
    # its fight with an event, StartEventNameOnConditionOne Boss_Zora_Underground_TransformBoss [read: the map's Banc
    # files; what the event needs is not read, and a run shows whether it starts with two games])
    @{f = 'DungeonBoss_Underground'; place = 'Depths -1244 -444 -2014 (D-3): DungeonBoss_Zora_Underground (the Mucktorok''s rematch) p382c9d3a1d195e40 on its battle ground; both Links put 12 m on its -x side, B 2.5 m beside A'; a = '-1255.8,-442.7,-2014.3'; b = '-1255.8,-442.7,-2011.8'; names = 'Enemy_DungeonBoss_Zora_Underground'; counted = 'Enemy_DungeonBoss_'; reach = '4.0'}
    # (the other three temple bosses' Depths rematches, on their battle grounds as the Mucktorok's: each placement on a
    # MinusObj_BattleGround with no Presence and no forbidding event; both Links 12 m on its -x side, B 2.5 m +z of A, 1 m
    # above the boss's own placement, the ground's height [read: the map's Banc files; guess: the ground stands flat there])
    @{f = 'Gerudo_Underground'; place = 'Depths -2721 -547 77 (C-5): DungeonBoss_Gerudo_Underground (Queen Gibdo''s rematch) pdf76c0bc13e58828 on its battle ground'; a = '-2732.7,-545.8,76.7'; b = '-2732.7,-545.8,79.2'; names = 'Enemy_DungeonBoss_Gerudo_Underground'; counted = 'Enemy_DungeonBoss_'; reach = '4.0'}
    @{f = 'Goron_Underground'; place = 'Depths -2793 -440 759 (C-5): DungeonBoss_Goron_Underground (Marbled Gohma''s rematch) p7b802eb5a7a6b85c on its battle ground'; a = '-2804.9,-439.3,759.0'; b = '-2804.9,-439.3,761.5'; names = 'Enemy_DungeonBoss_Goron_Underground'; counted = 'Enemy_DungeonBoss_'; reach = '4.0'}
    @{f = 'Rito_Underground'; place = 'Depths -4371 -530 -3047 (A-1): DungeonBoss_Rito_Underground (Colgera''s rematch) p286e9cf0d7028971 on its battle ground; both Links put on the floor 207 m under the old spots, where they landed from them (the stop tour of 2026-11-27, build/sessions/20261127-151139)'; a = '-4412.1,-735.7,-3084.7'; b = '-4409.6,-735.7,-3084.7'; names = 'Enemy_DungeonBoss_Rito_Underground'; counted = 'Enemy_DungeonBoss_'; reach = '4.0'; nofight = 'Colgera flies: a blow lands only when it comes down'}
    # (the surface creatures' Depths places (the lead's rule, 2026-11-22: every type judged in each layer it lives in, as
    # the Depths bring their own forms, gloom and dark). Each picked by the coverage pass's gen_depths.py (the shared
    # notes' coverage folder): a Depths placement with no Presence, IsLevelSensorTarget, forbidding or start event or
    # rail, no gloom within 35 m, the fewest other families within 40 m; puts on the first side with objects within 8 m
    # and 4 m of the enemy's height, 1 m above their median, else 1 m above the enemy's own placement [guess: the ground
    # there]. No Pebblit has such a Depths placement)
    @{f = 'Bokoblin_D'; place = 'Depths -4010 -366 3640: Bokoblin_Middle p2c740deb552b416d, with 1 Bokoblin_Middle, 1 Bokoblin_Armor_Middle, 1 Bokoblin_Bone_Junior_AllDay; puts 4 m off, their height from 10 objects within 8 m'; a = '-4009.6,-367.0,3614.1'; b = '-4006.9,-367.1,3611.3'; names = 'Enemy_Bokoblin_*'; counted = 'Enemy_Bokoblin_'; moved = '2026-11-26 from -4009.6,-364.9,3635.8 and -4007.1,-364.9,3635.8'}
    @{f = 'Moriblin_D'; place = 'Depths 2201 -733 -3196: Moriblin_Dark p8884d91da6d1661f, with 1 Moriblin_Middle, 1 Moriblin_Junior, 1 Moriblin_Senior; puts 5 m off, their height from 1 objects within 8 m'; a = '2175.9,-733.0,-3189.1'; b = '2179.7,-733.1,-3184.9'; names = 'Enemy_Moriblin_Dark'; counted = 'Enemy_Moriblin_'; reach = '2.5'; moved = '2026-11-26 from 2195.6,-732.5,-3195.7 and 2195.6,-732.5,-3193.2'}
    @{f = 'Horablin_D'; place = 'Depths -4366 -367 3752: Horablin_Middle p69a05fc3d8b71043, with 1 Horablin_Dark, 1 Horablin_Senior, 1 Horablin_Junior; puts 4 m off, their height from 1 objects within 8 m'; a = '-4355.0,-375.3,3731.5'; b = '-4351.8,-374.5,3732.8'; names = 'Enemy_Horablin_*'; counted = 'Enemy_Horablin_'; moved = '2026-11-26 from -4365.6,-368.1,3748.1 and -4363.1,-368.1,3748.1'}
    @{f = 'Lizalfos_D'; place = 'Depths 2194 -363 1939: Lizalfos_Electric p200feaaa11e792a4, with 1 Lizalfos_Ice, 1 Lizalfos_Dark, 1 Lizalfos_Fire; puts 4 m off, their height from 0 objects within 8 m'; a = '2194.5,-361.6,1935.5'; b = '2197.0,-361.6,1935.5'; names = 'Enemy_Lizalfos_*'; counted = 'Enemy_Lizalfos_'}
    @{f = 'Lynel_D'; place = 'Depths -1439 -380 1262: Lynel_Boss p3f21577acc0312ea, alone; puts 8 m off, their height from 2 objects within 8 m'; a = '-1453.3,-379.2,1260.0'; b = '-1458.2,-379.2,1258.1'; names = 'Enemy_Lynel_*'; counted = 'Enemy_Lynel_'; reach = '2.5'; moved = '2026-11-26 from -1446.6,-378.4,1261.7 and -1446.6,-378.4,1264.2'}
    @{f = 'Giant_D'; place = 'Depths -4325 -372 3465: Giant_Middle pd9412bf0d7ab6bb0, alone; puts 10 m off, their height from 2 objects within 8 m'; a = '-4322.2,-373.0,3443.1'; b = '-4318.3,-372.9,3442.0'; names = 'Enemy_Giant_*'; counted = 'Enemy_Giant_Junior,Enemy_Giant_Middle,Enemy_Giant_Senior'; reach = '4.0'; moved = '2026-11-26 from -4324.6,-371.2,3455.1 and -4322.1,-371.2,3455.1'}
    @{f = 'Golem_D'; place = 'Depths -4010 -649 1696: Golem_Junior p7432b6793ae3c2cb, alone; puts 10 m off, their height from 0 objects within 8 m'; a = '-4004.5,-650.3,1672.7'; b = '-3998.6,-651.0,1674.0'; names = 'Enemy_Golem_*'; counted = 'Enemy_Golem_Junior,Enemy_Golem_Middle,Enemy_Golem_Senior,Enemy_Golem_Fire,Enemy_Golem_Ice'; reach = '4.0'; moved = '2026-11-26 from -4010.2,-647.7,1686.2 and -4007.7,-647.7,1686.2'}
    @{f = 'Golem_Fort_D'; place = 'Depths -4393 -457 -1935: Golem_Fort_A p0a32e1ff473cf93c, alone; within 40 m 2 Bokoblin_Guard_Middle_Cliff, 1 Bokoblin_Guard_Middle; puts 8 m off, their height from 1 objects within 8 m'; a = '-4393.3,-452.7,-1943.4'; b = '-4390.8,-452.7,-1943.4'; names = 'Enemy_Golem_Fort_A'; counted = 'Enemy_Golem_Fort_A'; reach = '4.0'}
    @{f = 'Bokoblin_Bone_D'; place = 'Depths -3966 -367 3620: Bokoblin_Bone_Junior_AllDay p98b6827cc4a7fbe5, with 2 Bokoblin_Bone_Junior_AllDay, 1 Bokoblin_Armor_Middle; puts 4 m off, their height from 0 objects within 8 m'; a = '-3954.6,-366.2,3598.9'; b = '-3948.3,-365.7,3601.3'; names = 'Enemy_Bokoblin_Bone_*'; counted = 'Enemy_Bokoblin_Bone_'; dies = 1; moved = '2026-11-26 from -3966.4,-365.5,3616.1 and -3963.9,-365.5,3616.1'}
    @{f = 'Moriblin_Bone_D'; place = 'Depths -3676 -706 -3600: Moriblin_Bone_Junior_AllDay paa4b58f3d145ff61, with 1 Moriblin_Bone_Junior_AllDay; puts 4 m off, their height from 5 objects within 8 m'; a = '-3676.3,-706.6,-3603.8'; b = '-3673.8,-706.6,-3603.8'; names = 'Enemy_Moriblin_Bone_*'; counted = 'Enemy_Moriblin_Bone_'; reach = '2.2'; dies = 1}
    @{f = 'Zombie_D'; place = 'Depths -4099 -365 3689: Zombie_Junior p1c7535e0e05b6b04, with 3 Zombie_Junior; puts 4 m off, their height from 3 objects within 8 m'; a = '-4086.9,-366.1,3668.8'; b = '-4081.6,-365.7,3671.2'; names = 'Enemy_Zombie_Junior*'; counted = 'Enemy_Zombie_Junior'; moved = '2026-11-26 from -4098.6,-364.5,3685.2 and -4096.1,-364.5,3685.2'}
    @{f = 'Zombie_Boss_D'; place = 'Depths -4022 -362 3794: Zombie_Boss_Junior pc051d0cce2bc11e3, with 1 Zombie_Boss_Junior; within 40 m 1 Zombie_Junior; puts 4 m off, their height from 3 objects within 8 m'; a = '-4008.9,-362.3,3773.9'; b = '-4003.6,-362.0,3775.6'; names = 'Enemy_Zombie_Boss_*'; counted = 'Enemy_Zombie_Boss_'; nofight = 'Moth Gibdos fly: a blow lands only when one comes down'; moved = '2026-11-26 from -4021.9,-362.1,3790.0 and -4019.4,-362.1,3790.0'}
    @{f = 'Chuchu_D'; place = 'Depths -4163 -744 -3592: Chuchu_Ice_Junior pc5f8c3212364d47e, with 1 Chuchu_Ice_Junior; within 40 m 2 Keese_Ice_AllDay, 2 Bokoblin_Guard_Middle, 1 Bokoblin_Dark; puts 4 m off, their height from 6 objects within 8 m'; a = '-4163.9,-745.5,-3610.9'; b = '-4160.1,-744.7,-3608.1'; names = 'Enemy_Chuchu_Ice_Junior'; counted = 'Enemy_Chuchu_Ice_Junior'; dies = 1; moved = '2026-11-26 from -4163.4,-743.4,-3596.4 and -4160.9,-743.4,-3596.4'; wake = '-4163.4,-744.9,-3596.3'}
    @{f = 'Keese_D'; place = 'Depths -4151 -738 -3593: Keese_Ice_AllDay p392717fa1b7954a9, with 1 Keese_Ice_AllDay; within 40 m 2 Bokoblin_Guard_Middle, 2 Chuchu_Ice_Junior, 1 Bokoblin_Dark; puts 4 m off, their height from 1 objects within 8 m'; a = '-4141.2,-743.8,-3586.6'; b = '-4144.5,-743.7,-3583.2'; names = 'Enemy_Keese*'; counted = 'Enemy_Keese'; dies = 1; nofight = 'Keese fly: a blow lands only when one swoops to a Link'; moved = '2026-11-26 from -4147.1,-738.6,-3592.6 and -4147.1,-738.6,-3590.1'}
    @{f = 'LikeLike_D'; place = 'Depths -4641 -361 1839: LikeLike_Crack_RagdollShort pa22add98d70b1c28, with 1 LikeLike_Plane_RagdollShort; within 40 m 3 Bokoblin_Middle, 1 Bokoblin_Armor_Senior, 1 Bokoblin_Guard_Middle; puts 2.5 m off, their height from 0 objects within 8 m'; a = '-4641.1,-360.1,1836.6'; b = '-4638.6,-360.1,1836.6'; names = 'Enemy_LikeLike_*'; counted = 'Enemy_LikeLike_'; stands = 'a Like Like stays where it is placed'}
    @{f = 'Treant_D'; place = 'Depths -2050 -448 1159: Treant_E_Dummy p1cc2c06da40a7574, with 3 Treant_E_Dummy; puts 4 m off, their height from 0 objects within 8 m'; a = '-2049.9,-447.0,1154.5'; b = '-2047.4,-447.0,1154.5'; names = 'Enemy_Treant_*'; counted = 'Enemy_Treant_'}
    @{f = 'Toby_D'; place = 'Depths -2455 -429 -896: Toby_Junior p6c94f6d4fdf5943e, alone; within 40 m 1 Bokoblin_Guard_Middle; puts 4 m off, their height from 0 objects within 8 m; both Links put on the floor 96 m under the Aerocuda, where they landed from the old spots at its height (the stop tour of 2026-11-27, build/sessions/20261127-151139)'; a = '-2479.2,-523.5,-879.7'; b = '-2476.7,-523.5,-879.7'; names = 'Enemy_Toby_*'; counted = 'Enemy_Toby_'; dies = 1; nofight = 'the Aerocuda flies: a blow lands only when it swoops to a Link'}
    @{f = 'Octarock_D'; place = 'Depths 3195 -647 -542: Octarock p22e9e56f51e80e56, with 2 Octarock (the water kind, AI OctarockWater: it rises only from its water, so the spawn tour on the dry Depths arena saw it hide through RangedAttack and its battle sequence, build/night-moves/Octarock_D); puts 24 and 26 m off on recorded floors, past the 20 m within which an Octorok hides (research enemy/gaps/R78)'; a = '3172.4,-646.1,-533.9'; b = '3169.2,-646.1,-538.5'; moved = '2026-11-26 from 3188.6,-643.4,-542.2 and 3188.6,-643.4,-539.7 (no recorded floor, 7 m from an Octorok)'; names = 'Enemy_Octarock*'; counted = 'Enemy_Octarock'}
    @{f = 'Zonau_Robot_D'; place = 'Depths 938 -456 2174: Zonau_Robot_Middle_Lookout p99866b80ed6fd499, with 1 Zonau_Robot_Senior; puts 8 m off, their height from 3 objects within 8 m'; a = '936.1,-455.0,2160.1'; b = '943.7,-455.8,2157.9'; names = 'Enemy_Zonau_Robot_*'; counted = 'Enemy_Zonau_Robot_'; moved = '2026-11-26 from 938.0,-457.8,2166.0 and 940.5,-457.8,2166.0'}
    @{f = 'Zonau_BlockMaster_D'; place = 'Depths -4146 -379 2961: Zonau_BlockMaster_Middle pbd5d3280de3741b1, alone; puts 12 m off, their height from 0 objects within 8 m'; a = '-4146.5,-378.4,2949.0'; b = '-4144.0,-378.4,2949.0'; names = 'Enemy_Zonau_BlockMaster_*'; counted = 'Enemy_Zonau_BlockMaster_'; reach = '2.5'; nofight = 'the Flux Construct flies and strikes with its blocks'}
    # (the Octorok back in the survey (the coverage pass, 2026-11-22). Its wake, read from its graphs: Octarock.brain.root
    # enters its wait brain only while a blackboard bool set by the native module Octarock.utility.updateBattleEnable is
    # true (that node's one parameter IUseOnceInScreen, False here [guess, from the name: the Octorok has to be on a
    # player's screen]); the wait brain searches a target with perception SenseType 4 and wakes it only inside its
    # territory (EnemyOctarock.SelectorCheckTerritory, native) [read: the graphs, research enemy tools dump.py]. Every
    # run of it was before the strike puts (the sixth survey and before): the Links stood facing +z, the camera behind
    # them, the Octoroks 5 to 18 m off and maybe off screen. The strike puts each Link 1.8 m from the nearest Octorok,
    # facing it, from 62 s; the place is the old one, both Links 12 and 16 m off)
    @{f = 'Octarock'; place = 'J-1 4114 289 -3022: Octarock_Forest p14044823874929172396, with another 16 m off (p11570237789254543087); both Links put 0.5 m over stands recorded in the animals worktree build\overnight\talus-play-2\2\check.jsonl (lines 9603 and 8259: 4127.18 286.71 -3004.73 and 4129.77 286.61 -3003.93), 21.9 and 24.1 m from it, no strike puts: an Octorok rises and shoots only at a target over 20 m off (research enemy/gaps/R78). The H-5 place had no recorded stand that far (its Links at 12 to 14 m kept both in HideWait, build\survey-ds-octa)'; a = '4131.7,286.1,-2999.0'; b = '4134.9,285.8,-2997.4'; names = 'Enemy_Octarock*'; counted = 'Enemy_Octarock'; nostrike = 1; stands = 'an Octorok rises and hides on its spot'; moved = '2026-11-26 from 4127.2,287.2,-3004.7 and 4129.8,287.1,-3003.9'}
    # (Master Kohga with his vehicle: his four Depths fights have no Presence; each placement's BSA_ForbidCalcEventName
    # stops his AI only while its event runs, and he builds his vehicle from the placement's CreatePrefabPath
    # (Craft_AutoCar_Koga_Spike_3_Rocket for the first fight) [read: the map's Banc files]. The first fight's, at E-6, is on
    # the ground; B-7's and I-4's ride rails in the air (IsRailMode, IsRideFlyMachine), B-3's has an Npc_Assassin_Senior_01
    # on his spot. Whether the camp save's quest lets the first fight start is not read: the run shows it)
    @{f = 'Kohga'; place = 'Depths -727 -414 1858 (E-6): Assassin_Senior (Master Kohga, his first fight, on a spiked car he builds) p262589b318566498; both Links 12 m on his -z side, on the anchors'' ground at -419'; a = '-727.0,-417.5,1846.0'; b = '-724.5,-417.5,1846.0'; names = 'Enemy_Assassin_Senior'; counted = 'Enemy_Assassin_Senior'; reach = '2.5'}
    # (the sky islands' creatures, each with a sky place (the lead's rule, 2026-11-22, as the Depths got), picked as the
    # Depths places were (gen_sky.py, the shared notes' coverage folder) from MainField/Sky's placements. No Bokoblin,
    # Moblin, Lizalfos or Talus is placed on the sky islands; the Chuchu and captain construct places above are sky ones
    # too, and the Keese_Swarm_Cave was judged at the Chuchu place)
    @{f = 'Zonau_Robot_S'; place = 'sky 3624 1296 -522: Zonau_Robot_Senior pd5eaa85c71968cdc, with 1 Zonau_Robot_Middle_Lookout, 2 Zonau_Robot_Senior; puts 8 m off, their height from 0 objects within 8 m'; a = '3624.5,1296.7,-530.3'; b = '3627.0,1296.7,-530.3'; names = 'Enemy_Zonau_Robot_*'; counted = 'Enemy_Zonau_Robot_'}
    @{f = 'Zonau_Robot_Lookout_S'; place = 'sky -3194 1200 -3272: Zonau_Robot_Middle_Lookout pb63b5a5c2a736e4b, with 1 Zonau_Robot_Middle, 1 Zonau_Robot_Middle_Lookout; puts 8 m off, their height from 1 objects within 8 m'; a = '-3194.1,1201.6,-3264.5'; b = '-3191.6,1201.6,-3264.5'; names = 'Enemy_Zonau_Robot_*'; counted = 'Enemy_Zonau_Robot_'}
    @{f = 'Zonau_BlockMaster_S'; place = 'sky 1133 863 3273: Zonau_BlockMaster_Senior paaf293566632424e, alone; puts 12 m off, their height from 2 objects within 8 m'; a = '1121.3,863.7,3272.5'; b = '1121.3,863.7,3275.0'; names = 'Enemy_Zonau_BlockMaster_*'; counted = 'Enemy_Zonau_BlockMaster_'; reach = '2.5'; nofight = 'the Flux Construct flies and strikes with its blocks'}
    @{f = 'Chuchu_S'; place = 'sky 88 1496 1318: Chuchu_Junior pf3544a2908664b3b, with 3 Chuchu_Junior; puts 4 m off, their height from 1 objects within 8 m'; a = '88.0,1496.4,1314.3'; b = '90.5,1496.4,1314.3'; names = 'Enemy_Chuchu_Junior'; counted = 'Enemy_Chuchu_Junior'; dies = 1}
    @{f = 'Keese_S'; place = 'sky 203 1488 1612: Keese_AllDay p6a3581a4f1c6847c, with 2 Keese_AllDay; both Links on ground a Link stood on in build\survey-ds-keeses, 0.5 m above it (its A check.jsonl: 199.086 1486.090 1612.149 in the second lines 81 to 326, 201.314 1486.928 1612.095 from line 2531 for 70 s); the default strike put (1.8 m) woke the sleeping Keese there (research enemy/gaps/R78). Spots 4 to 7 m off the Keese dropped Links 55 m below the island (survey-ds-keeses B, survey-keeses2 A), and a strike put to 5 m took B off it'; a = '199.1,1486.6,1612.1'; b = '201.3,1487.4,1612.1'; names = 'Enemy_Keese*'; counted = 'Enemy_Keese'; dies = 1; nofight = 'Keese fly: a blow lands only when one swoops to a Link'}
    @{f = 'Toby_S'; place = 'sky -3284 1219 -3278: Toby_Junior p0747315fb2edb832, with 2 Toby_Junior; puts 4 m off, their height from 0 objects within 8 m; both Links put on the Zonau_Robot_Lookout_S spots, the nearest floor a Link stood on, 90 m east of the Aerocudas (at their height the Links fell 470 m, the stop tour of 2026-11-27, build/sessions/20261127-151139)'; a = '-3194.1,1201.6,-3264.5'; b = '-3191.6,1201.6,-3264.5'; names = 'Enemy_Toby_*'; counted = 'Enemy_Toby_'; dies = 1; nofight = 'the Aerocuda flies: a blow lands only when it swoops to a Link'}
    @{f = 'LikeLike_S'; place = 'sky 1057 922 3358: LikeLike_Plane_RagdollShort p6f0a68cfe029b9fe, with 2 LikeLike_Plane_RagdollShort; puts 2.5 m off, their height from 7 objects within 8 m'; a = '1056.8,924.0,3355.1'; b = '1059.3,924.0,3355.1'; names = 'Enemy_LikeLike_*'; counted = 'Enemy_LikeLike_'; stands = 'a Like Like stays where it is placed'}
    @{f = 'Drake_Mix_S'; place = 'sky -4471 1390 -2275: Drake_Mix pf113be5d455d6956, alone; puts 15 m off, their height from 0 objects within 8 m; both Links put on the floor 37 m under the old spots (put at 1390.9 they fell to 1352.6, the stop tour of 2026-11-27, build/sessions/20261127-151139)'; a = '-4470.4,1353.1,-2290.8'; b = '-4467.9,1353.1,-2290.8'; names = 'Enemy_Drake_Mix'; counted = 'Enemy_Drake_Mix'; reach = '4.0'; nofight = 'the King Gleeok flies: a blow lands only when it comes down'}
    @{f = 'CaveMaster_S'; place = 'sky 409 1507 1681: CaveMaster_000 p97bbbc2bc486219d, alone; within 40 m 2 Chuchu_Middle; puts 4 m off, their height from 2 objects within 8 m'; a = '409.0,1511.7,1677.0'; b = '411.5,1511.7,1677.0'; names = 'Enemy_CaveMaster_*'; counted = 'Enemy_CaveMaster_'}
    @{f = 'Wizzrobe_S'; place = 'sky 989 885 2979: Wizzrobe_Electric_Senior p87f6b7bf9e897eb1, alone; puts 4 m off, their height from 3 objects within 8 m'; a = '988.9,882.5,2974.9'; b = '991.4,882.5,2974.9'; names = 'Enemy_Wizzrobe_*'; counted = 'Enemy_Wizzrobe_'; nofight = 'the Wizzrobe floats and blinks away: a blow lands only when it comes down'}
    # (a buried enemy: the Gerudo Canyon pop-up Lizalfos hide by the clock, not by a Link's distance. The Fire ones are out
    # from 7:05 to 19:00 and buried the rest, the Ice ones out from 19:05 to 7:00 (the game's GameActorInfo DeleteTimes:
    # docs/coop/facts/enemies.md 13.1). Set at 7:03, the camp save shows the Fire ones out and the Ice ones buried all run;
    # TOTK_COOP_TEST_TIME=8,72000 turns it round. Both Links put 12 m off on its -x side, where the ground objects stand at
    # 286.0 [read: the map's Banc files], and the strike puts from 62 s bring the Links to it)
    @{f = 'Lizalfos_PopUp'; place = 'F-7 -2244 287 1897 (Gerudo Canyon): Lizalfos_Fire_GerudoCanyon_PopUp p1df8312edc713ff3, buried, with another and two Ice pop-ups; both Links put 12 m on its -x side'; a = '-2263.0,287.0,1900.2'; b = '-2262.3,288.0,1904.3'; names = 'Enemy_Lizalfos_Fire_GerudoCanyon_PopUp'; counted = 'Enemy_Lizalfos_'; moved = '2026-11-26 from -2255.5,287.0,1897.2 and -2255.5,287.0,1899.7'}
    # (the night-only Stalnox, F60: its surface placements are night forms, and the camp save starts at 7:03; at its
    # placement stands a FldObj_Giant_Bone, the skeleton lying there by day [read: the map's Banc files]. The host
    # asks for 23:00 at its world second 8 (TOTK_COOP_TEST_TIME, coop_players.c time_test), before either Link is put,
    # and the guest follows the host's clock [guess: the Stalnox rises at its placement at night])
    # (the animals, PLAN.md "Animals: one world", gate 1: run with
    # TOTK_COOP_CHECK_ANIMALS=1, the record's animals. Places from the
    # map's placements (research horses/H1's placements; "counted": the land animals placed within 120 m): the Links
    # put 6 m above a placed animal's height 10 to 12 m from the group [guess: the ground under the put is not read; a
    # Link falls to it, and a FELL line says so]. The wolves attack the Links; the deer flee from them)
    # (gate 1's runs, judged by check.py's "Horses and animals". The strike searches its 25 m
    # only (no radius): with 150 m both Links chased the wolves off the place and fell 25 m (build/survey-animals,
    # 2026-11-23); the swings come at 62 to 84 s, so a deer killed is not certain, and the
    # wolves, which come at a Link, are the kill's place. The horse place: the lead's word, 2026-11-23: MOUNTS turns the
    # horses' code on, which no run had shown.)
    @{f = 'Animals_Wolves'; place = 'C-5 -2195 406 443: a pack of four Animal_Wolf_A (pe88f16bcb74d7809), birds 160 m off (-2229 374 601), Boar_B 4 at -2554 305 537; both Links put 12 m on the pack''s -x side, B 2.5 m beside A, each 0.3 m above where it stood in the second wolves run (its records'' Link lines, build/survey-animals-r2-Animals_Wolves)'; a = '-2207.4,408.4,442.6'; b = '-2207.1,408.5,445.2'; names = 'Animal_Wolf_A'; counted = 'Animal_Wolf_,Animal_RupeeRabbit_,GameRomHorse'; reach = '1.8'; dies = 1; nofight = 'wolves run at and round a Link: a blow lands when one bites'; env = 'TOTK_COOP_CHECK_ANIMALS=1'}
    @{f = 'Animals_Wolves_Night'; place = 'C-5 -2195 406 443: a pack of four Animal_Wolf_A (pe88f16bcb74d7809), birds 160 m off (-2229 374 601), Boar_B 4 at -2554 305 537; both Links put 12 m on the pack''s -x side, B 2.5 m beside A, each 0.3 m above where it stood in the second wolves run (its records'' Link lines, build/survey-animals-r2-Animals_Wolves), at 23:00'; a = '-2207.4,408.4,442.6'; b = '-2207.1,408.5,445.2'; names = 'Animal_Wolf_A'; counted = 'Animal_Wolf_,Animal_RupeeRabbit_,GameRomHorse'; reach = '1.8'; dies = 1; nofight = 'wolves run at and round a Link: a blow lands when one bites'; env = 'TOTK_COOP_CHECK_ANIMALS=1;TOTK_COOP_TEST_TIME=8,82800'}
    @{f = 'Animals_Deer'; place = 'D-5 -1858 269 343: five Animal_Doe_A and an Animal_Deer_A within 30 m (p0049623e7a336f4e); both Links put 10 m on the herd''s -x side, B 2.5 m beside A, each 0.3 m above where it stood for the whole fourth run (its records'' Link lines, build/survey-animals-r4-Animals_Deer: A at -1868.14 271.43 342.99, B at -1867.40 269.53 345.63; put together at 274.8, B slid 5.3 m and the guard ended the sixth run, build/survey-animals-r6-Animals_Deer)'; a = '-1868.1,271.7,343.0'; b = '-1867.4,269.8,345.6'; names = 'Animal_Doe_A,Animal_Deer_A'; counted = 'Animal_Doe_,Animal_Deer_,Animal_WildGoat_,Animal_Fox_,Animal_Bull_'; reach = '1.8'; nofight = 'the deer flee from a Link: a blow lands only on one cornered'; env = 'TOTK_COOP_CHECK_ANIMALS=1'}
    @{f = 'Animals_Horse'; place = 'E-5 -318 146 952: a placed GameRomHorse21, a Bokoblin_Middle''s mount (the first run, build/survey-animals-r4-Animals_Horse: the Bokoblin rides it); both Links put 0.3 m above where each stood for the fifth run (its records'' Link lines, build/survey-animals-r5-Animals_Horse: A at -330.00 146.43 952.02; B, put 2.5 m beside A, ended at -336.08 145.64 955.85, 7 m from its put, which the run guard now ends a run for); no strike: a horse is watched, not fought'; a = '-330.0,146.7,952.0'; b = '-336.1,145.9,955.8'; names = 'GameRomHorse21'; counted = 'GameRomHorse'; nostrike = 1; env = 'TOTK_COOP_CHECK_ANIMALS=1'}
    @{f = 'Shrine_Enter'; place = 'E-5 -240 132 372: Dungeon142''s entrance (DgnObj_ZonauShrineEntrance_A_01 at -240.49 132.0 372.0, the shrine nearest the camp save''s place, 190 m), its elevator in the middle; game A''s Link put on the elevator so it rides down into the shrine, game B''s 12 m off on the plaza, staying outside; at 100 s A is put on the shrine''s StartPos (-46.0 0.0 -10.5 in Dungeon142''s own frame) for its way up [guess: whether standing there takes it up, or the elevator wants a prompt, is not read]. The camp''s enemies 150 to 250 m off are the surface ones watched for a change of owner; no strike'; a = '-240.5,132.6,372.0'; b = '-240.5,132.6,384.0'; names = 'Enemy_*'; counted = 'Enemy_'; nostrike = 1; extraA = 'TOTK_COOP_TEST_PUT=100,-46.0,0.6,-10.5'}
    @{f = 'Animals_Horse_Wild'; place = 'E-5 -342 129 54: an unridden horse, GameRomHorse01 made at 40 s (after the puts at 21 to 26 s) by the test spawn in game A only, the other game making its copy (made in both games at one place, each game''s own stood beside the shared one, unpaired, build/survey-animals-dry2-Animals_Horse_Wild). No placed horse here stood unridden: the placed GameRomHorseSpPattern 4 m off appeared in neither game (build/survey-animals-r5-Animals_Horse_Wild), the placed GameRomHorse21 are each a Bokoblin''s mount (Links from an Enemy_Bokoblin in their map files), and the wild horse tag here (WildHorseCreateTag06) made no herd in that run; both Links put 8 m on its -x side, B 2.5 m beside A, where they stood at heights 128.24 and 128.07 for the whole fifth run (its records'' Link lines, build/survey-animals-r5-Animals_Horse_Wild); the horse made 0.8 m above that [guess: the ground 8 m east of them, not stood on, is the same within a metre]; no strike: a horse is watched, not fought'; a = '-350.0,130.6,53.0'; b = '-350.0,130.6,55.5'; names = 'GameRomHorse01'; counted = 'GameRomHorse'; nostrike = 1; env = 'TOTK_COOP_CHECK_ANIMALS=1'; extraA = 'TOTK_COOP_TEST_SPAWN=GameRomHorse01@40;TOTK_COOP_TEST_SPAWN_AT=-342.0,129.0,54.2'}
    @{f = 'Animals_Horse_Mount'; place = 'E-5 -342 129 54, the Animals_Horse_Wild place: GameRomHorse01 made at 40 s by the test spawn in game A only, so A runs it and B has its copy; B''s Link claims its seat 0 at its world 48 s (TOTK_COOP_TEST_RIDE, the game''s own seat call, coop_mount.c ride_test) and rides it forward 6 s twice from 54 s (survey.ps1 -ScriptB tools\coop\survey_b_ride.txt). The question, written before the run: does the horse go to B''s game within a second of the seat (coop_mount_claim, one owner change, none back), does A''s copy follow B''s horse (the copy''s path error) and does B''s stand-in sit on A''s copy''s seat bone (check.py mount_riders_judged, p95 0.10 m, max 0.25 m)? No strike: a horse is ridden, not fought'; a = '-350.0,130.6,53.0'; b = '-350.0,130.6,55.5'; names = 'GameRomHorse01'; counted = 'GameRomHorse'; nostrike = 1; env = 'TOTK_COOP_CHECK_ANIMALS=1'; extraA = 'TOTK_COOP_TEST_SPAWN=GameRomHorse01@40;TOTK_COOP_TEST_SPAWN_AT=-342.0,129.0,54.2'; extraB = 'TOTK_COOP_TEST_RIDE=48,GameRomHorse01,2'}
    @{f = 'Giant_Bone_Night'; place = 'D-5 -1177 140 115 at night: Giant_Bone (night-only Stalnox) p916c6930c476b79f, alone, where its skeleton lies by day; both Links put 10 m on its -z side, B 2.5 m beside A'; a = '-1174.5,140.0,99.8'; b = '-1172.2,140.0,102.5'; names = 'Enemy_Giant_Bone'; counted = 'Enemy_Giant_Bone'; reach = '4.0'; env = 'TOTK_COOP_TEST_TIME=8,82800'; moved = '2026-11-26 from -1177.0,140.6,104.6 and -1174.5,140.6,104.6'}
    # (Bokoblin_Archer: FLAG, game 1's spot has no recorded stand of its own within 4 m; the nearest is game 2's spot,
    # 2.5 m off at the same height)
    @{f = 'Bokoblin_Archer'; nostand = 'a'; place = '3908 219 -2953 (the tester''s Talus play): Bokoblin_Guard_Middle pcdd92863e86f0854 on a lookout, its arrows fused with an ElectricalFruit (its placement''s EquipmentUser_Attachment_Arrow, research enemy/gaps R46); both Links 12 m west of it, put 6 m above its height [guess: the ground under the put is not read; a Link falls to it, and a FELL line says so]'; a = '3895.9,209.2,-2950.5'; b = '3899.3,210.2,-2950.4'; names = 'Enemy_Bokoblin_Guard_Middle'; counted = 'Enemy_Bokoblin_Guard'; nofight = 'an archer on a lookout: its blows on a Link are arrows, and the Links swing at it only if the strike put reaches its lookout'; moved = '2026-11-26 from 3896.0,225.4,-2953.3 and 3896.0,225.4,-2950.8'}
)
# Left out of this pass, and why (PLAN.md "Survey" has the same list).
$leftOut = @(
    # (the coverage pass, 2026-11-22: the Depths' types, the night Stalnox and the types with no reachable placement have
    # places or spawn cases above; PLAN.md "Survey", the census, lists every type with its status)
    'Lizalfos_Bone (Stalizalfos): no placement anywhere (a night or Depths spawner makes it): the stalizalfos-night case makes one'
    'Keese_Swarm: the 43 placed swarms are Keese_Swarm_Cave (judged at the Chuchu place); the plain Keese_Swarm has no placement: the keese-swarm-spawn case makes one'
    "Kohga, Assassin_Senior (Master Kohga): his four Depths fights and the two boss vehicles are an event's: each placement has a BSA_ForbidCalcEventName or a StartEvent, and at B-3 an Npc_Assassin_Senior_01 stands on his spot; not reached by a put, and a test spawn of a boss whose fight an event starts is not tried"
    "Assassin (Yiga) on the surface and in the caves: 136 wait on a DisguiseAssassinLv* flag (Presence), the rest stand with an Npc_Assassin and its event; none stood as an enemy in the runs. The two Depths archers with no Presence (1801 -524 1226, IsCutAppear, by an Npc_Assassin) appeared in neither game in two runs (build\survey-depths3, -depths4). The yiga-spawn and yiga-archer-spawn cases make them; the Depths place Assassin_Rider has the rider"
    'Bee (Enemy_Bee_Swarm): no placement (a BeeHome makes it): the bee-spawn case makes one'
    "CaveMaster (Bubbulfrog): the camp save's cave one at Cave_GerudoDesert_0044 was made in neither game [guess: defeated, as a Bubbulfrog does not come back]: the bubbulfrog-spawn case makes one on that cave's floor"
    "MiasmaSwarm (Gloom Hands): taken by the enemy sync now (coop_enemy.c kind_of), with its hands as its parts; covered by the Gloom and Gloom-hands places above"
    "Drake (Gleeok) on the surface: at D-6 the Fire Gleeok stood in Wait on its spot in all three runs and shot from there; the King Gleeok of the Depths (Drake_Mix, above) flew and was judged (build\survey-depths3), so the flight is covered there; what starts a surface Gleeok's flight is not read"
    "Zonau_BlockMaster (Flux Construct): it flew, shot its blocks and was judged moving (lag 70 ms in the third run), but no run judged its fight: the checker records an attack armed only at the SensorHit arm call (main+0x1bf20cc), while its attacks are its blocks, swept as rigid bodies (research enemy R19, F18) [guess: they never make that call; only its flying form's shots were seen], and no block struck a Link in three runs. A follow-up for the record, not the place"
    "Octarock (Octorok): left out after four runs (the sixth survey and before) in which the two Forest Octoroks at H-5 stayed hidden; back in as the Octarock place above, whose strike puts face them"
    'Dragon_*: the four dragons, placed in DeepHole, not fought'
    # (the coverage list, tools\coop\survey_coverage.py and docs\coop\survey-coverage.md, 2026-11-26)
    "CDungeon_Practice (the training Construct): placed only in the combat-training shrines; a pair reaches it only with both Links in a shrine, and the Shrine_Enter place has no run yet"
    "Army_Manager_*: no body; each holds an enemy group's shared boss bar (Life_BossLifeGaugeSubtitle), its enemies the camps' own kinds"
    "Bosses: the temple bosses' own fights, Moragia, the Goron chapter's MiddleBoss_Goron, Ganondorf and Phantom Ganon are placed only with a Presence on a quest flag and a forbidding event (temples, the castle, the Depths' last battle); the DungeonBoss_Underground place takes one of the twelve Depths rematches, which have neither. Enemy parts (arms, heads, weak points, bullets) are not whole enemies"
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
    @{s = 'newcopy-moving'; of = 'Lynel'; extraB = 'TOTK_COOP_TEST_TRAVEL=60,-1563.2,215.4,-115.9'; logproof = 'new, another game.s: put at its owner.s place';
      note = 'game B''s Link travels to the Lynel place''s B put at 60 s, not 26 (on a recorded floor with no drop near; the old spot, -1552.6 215.6 -130.5, stood 1.1 m above its floor, build/ease-lynel): A''s Link has stood at its put in front of the Lynel since 26 s, so B''s copy is made while its owner moves (PLAN.md "A new copy''s first frame"; the put, coop_enemy_copy.c new_copy_put). A travel away and back put B back where it stood before its one travel, its start, not the place (build
ewcopy-mv, the first try)'}
    @{s = 'lynel-charge'; of = 'Lynel'; extra = 'TOTK_COOP_TEST_VERB=66,84,6000,2000,Enemy_Lynel,0x85,0,both'; proof = 'HornAttackStart|HornAttackLoop|HornAttackEnd'; nostrike = '1';
      a = '-1555.1,214.6,-123.47'; b = '-1552.1,214.6,-123.47';
      note = 'verb RushAttack 0x85 every 6 s from 66 s, held 2 s at +0x28 and +0x4c with flag bit 8 on every request, both Links put 15 m along the Lynel''s facing from its placement (-1553.582 214.597 -138.469, yaw 0 in every record''s first frame), 3 m apart, at the height a Link stood 2.4 m from there (214.52, build\gate\b2), and no strike puts, which walked them off the plateau''s edge (build\survey-force5): within CloseBattleDist 6.3 the Lynel''s selector takes its near branches and HornAttack asks verb 185 each frame, so a once-rewritten 0x85 played HornAttack (build\survey-force3, 2026-11-21); at 12 to 30 m it takes AssaultAttack, RushAttack or DashAttack at even weight (research enemy/moves Lynel.md, "Correction, 2026-11-21"); verb 0x85''s clips are HornAttackStart/Loop/End, the charge itself (RushAttack* belong to 0x89 DashAttack: research enemy/moves Lynel.md, the second correction), so the proof is the Horn clips'}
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
    # (the drops repro, 2026-11-22: PLAN.md "Drops in both games wherever they lie"; passes when sync_audit.py has no
    # loot-missing finding and no drop is left unjudged for range)
    @{s = 'drops-far'; of = 'Bokoblin_Boss'; extra = 'TOTK_COOP_EN_TEST_KILL=15,Enemy_Bokoblin_Boss'; nostrike = '1';
      a = '602.5,195.2,2410.5'; b = '597.3,195.2,2411.6'; logproof = 'is made to lose all its life';
      note = 'the camp''s boss killed at 15 s by the game that runs it (TOTK_COOP_EN_TEST_KILL with a name), both Links put 35 to 39 m from the camp where a Link stood in net-builder''s lan-clk run, and kept there: its drops, items and let-go weapons, lie over 20 m from both; judged by sync_audit.py''s loot-missing'}
    @{s = 'captain-device'; of = 'Chuchu'; extra = 'TOTK_COOP_EN_TEST_DEVON=40'; logproof = 'device: the copy .* device is (on|off) now, as its owner';
      note = 'the Dark captain near the Chuchu place holds a fused flamethrower; the copy is given this game''s own by its fuse call, and its on and off follow its owner''s (TOTK_COOP_EN_DEVON); from 40 s each copy''s device is asked on (TOTK_COOP_EN_TEST_DEVON); judged by a copy''s device taking its owner''s state'}
    @{s = 'molduga-bomb'; of = 'Sandworm'; extra = 'TOTK_COOP_TEST_SPAWN=Obj_CannonBall_A_01+Obj_CannonBall_A_01+Obj_CannonBall_A_01@62;TOTK_COOP_TEST_SPAWN_AT=enemyat,Enemy_Sandworm,3,eatnode;TOTK_COOP_TEST_SPAWN_GAP=0.2;TOTK_COOP_EN_TEST_EAT=1'; reach = '10';
      proof = 'GroggyStart|GroggyLoop|GroggyEnd'; logproof = 'BombEat';
      note = 'three cannonballs at the first eat update from 62 s, in the game that runs the Molduga: at its actor''s x and z and y + 0.4, and 3 m to each side, 0.2 s apart (TOTK_COOP_TEST_SPAWN_AT=enemyat,...; the eat the runs saw is its jump''s, whose rising head passes the actor''s place: research enemy/moves Molduga.md, the fourth reading; 5 m ahead of its front bone, the ball hung 8 m under the sand, build\survey-force11), while its eat node runs, the only frames its mouth can eat (TOTK_COOP_TEST_SPAWN_AT=enemy,...,eatnode; keyed to Tackle, no ball was made: it played SwimNormal, SwimFast, JumpAttack, JumpAttackDive and Turn, build\survey-force8; they have no gravity and stay where made; set 3 m beside the Link, no Molduga bone came within 8.8 m of one, build\survey-force7; the mouth''s EatCheck sensor is a 6 m sphere 2 m before the Head bone, research enemy/moves Molduga.md "The eat, second reading"), the eat probe logging each update''s EatCheck index, contacts and how near the Molduga''s bones come to each ball; each Link put 10 m from the Molduga before each swing, the distance hand-over off so the game that runs the Molduga keeps it with its own cannonballs: it charges (Tackle) by itself, and only its charge eats, only what its mouth''s attack sensor touches that frame, free and accepted (research enemy/gaps R67 4; enemy/moves Molduga.md "The eat"); TOTK_COOP_EN_TEST_EAT logs each touched actor the eat node tests and its answer, so a run that does not eat names the refusing step. The eat shows as its bomb''s stun, GroggyStart, Loop and End (InterruptDown), and the BombEat effect by key: the first run that ate (build\survey-force13) played them in both games, owner and copy, which the old proof Eat|InsideBomb|Confus|Down did not match. The cannonball is the one thing tagged MogurudoEatAsBomb (R67 4, the tags); with Zonai time bombs (tagged MogurudoStunActor only) beside both Links, both games'' Molduga reached its choice ten times and played BombNotEat each time (build\survey-force2, 2026-11-21); in the survey gate the bombs were made in A only and lay 17 m or more off, and the verb RushAttack 0x85 it was asked never took'}
)
# Types with no placement a run can reach (the coverage pass, 2026-11-22; PLAN.md "Survey", the census): each made by
# game A beside both Links (TOTK_COOP_TEST_SPAWN, as likelike-swallow makes its Like Like) at a place both Links stood
# on, and judged as a family is, on its own names. No proof: the case asks the family's judged copy, blows and fight.
# The Yiga (F19, F33): every surface and cave placement waits on a DisguiseAssassinLv* flag (Presence) or stands with an
# Npc_Assassin and its event, and none stood as an enemy in the survey's runs. The Bubbulfrog: the camp save's cave one
# was made in neither game (it does not come back once defeated [guess: its flag not read]). The bee swarm: no
# placement; a BeeHome makes it (59 on the surface). Plain Keese_Swarm: no placement (the 43 placed swarms are
# Keese_Swarm_Cave, judged at the Chuchu place). Lizalfos_Bone: no placement at all (a night or Depths spawner's).
$specials += @(
    @{s = 'yiga-spawn'; of = 'Giant_Bone_Night'; names = 'Enemy_Assassin_Junior,Enemy_Assassin_Middle'; counted = 'Enemy_Assassin_';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Assassin_Junior+Enemy_Assassin_Middle@30;TOTK_COOP_TEST_SPAWN_AT=-1175.8,140.6,108.6';
      note = 'a Yiga footsoldier and a blademaster made at 30 and 34 s 4 m before the Links in the night Stalnox''s clearing by day (no env: the camp save''s morning, its skeleton lying there); at the Aerocuda place they knocked both Links 23 to 24 m down its drop (build\survey-cand2)'}
    @{s = 'yiga-archer-spawn'; of = 'Toby'; names = 'Enemy_Assassin_Shooter_Junior'; counted = 'Enemy_Assassin_';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Assassin_Shooter_Junior@30;TOTK_COOP_TEST_SPAWN_AT=2738.7,225.0,1199.9';
      note = 'a Yiga archer (F34) made at 30 s between the Links at the Aerocuda place: the two placed in the Depths with no Presence (Assassin_Depths, IsCutAppear) appeared in neither game in its second run, as an Npc_Assassin''s event brings them [guess]'}
    @{s = 'bubbulfrog-spawn'; of = 'Zombie_Boss'; names = 'Enemy_CaveMaster_Senior'; counted = 'Enemy_CaveMaster_';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_CaveMaster_Senior@30;TOTK_COOP_TEST_SPAWN_AT=-2494.1,65.3,3717.5';
      note = 'a Bubbulfrog made at 30 s on the cave floor between the Links, 19 m below and 19 m from the placed one (p6d4f284dfe6f6350 at -2513 89 3724, made in neither game in the fifth run)'}
    @{s = 'bee-spawn'; of = 'Toby'; nostrike = '1'; names = 'Enemy_Bee_Swarm'; counted = 'Enemy_Bee_Swarm';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Bee_Swarm@30;TOTK_COOP_TEST_SPAWN_AT=2738.7,225.0,1199.9';
      nofight = 'a bee swarm flies about a Link: a sword''s blow on it is not certain';
      note = 'a bee swarm made at 30 s between the Links at the Aerocuda place (none is placed; a BeeHome makes one)'}
    @{s = 'keese-swarm-spawn'; of = 'Toby'; nostrike = '1'; names = 'Enemy_Keese_Swarm'; counted = 'Enemy_Keese_Swarm'; env = 'TOTK_COOP_TEST_AIM=32,400,Enemy_Keese_Swarm,60,0';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Keese_Swarm@30;TOTK_COOP_TEST_SPAWN_AT=2738.7,227.0,1199.9';
      nofight = 'a Keese swarm flies: a blow lands only when it swoops to a Link';
      note = 'a Keese swarm (F41, no placement) made at 30 s, 2 m above the ground between the Links at the Aerocuda place'}
    # (the flock carry, PLAN.md "A copy's flock": the same swarms with TOTK_COOP_EN_FLOCK=1, judged by check.py's flock
    # test; the cases above, without it, show the fault the test sees. The Keese cases turn each Link's camera onto the
    # swarm from 32 s (TOTK_COOP_TEST_AIM), so the shots of both games show its bats)
    @{s = 'keese-swarm-flock'; of = 'Toby'; nostrike = '1'; names = 'Enemy_Keese_Swarm'; counted = 'Enemy_Keese_Swarm'; env = 'TOTK_COOP_TEST_AIM=32,400,Enemy_Keese_Swarm,60,0';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Keese_Swarm@30;TOTK_COOP_TEST_SPAWN_AT=2738.7,227.0,1199.9';
      nofight = 'a Keese swarm flies: a blow lands only when it swoops to a Link';
      note = 'the keese-swarm-spawn case with the flock carry on: the copy shows its owner swarm members'}
    # (what an enemy drives, PLAN.md "What an enemy carries or drives": the Yiga rider's vehicle with TOTK_COOP_EN_CARRY=1,
    # judged by check.py's carry test; the Assassin_Rider place without it shows the fault)
    @{s = 'rider-carry'; of = 'Assassin_Rider'; env = 'TOTK_COOP_EN_CARRY=1;TOTK_COOP_TEST_AIM=20,400,Enemy_Assassin_Junior_Rider,60,0';
      note = 'the Assassin_Rider place with the carry on: the vehicle the rider drives is placed by the rider owner game in both'}
    # (what an enemy carries, the same rule: the Aerocuda's barrel, the tester's play of 2026-11-22 20:53, with
    # TOTK_COOP_EN_CARRY=1; both cameras on the Aerocuda from 20 s so the shots show the barrel in its claws. The Links stand
    # where the tester's did, between the Aerocuda and the four placed barrels 11 m from it: from the Toby place's spots
    # beyond it, build/survey-barrel1, it lifted none)
    @{s = 'toby-barrel'; of = 'Toby'; env = 'TOTK_COOP_EN_CARRY=1;TOTK_COOP_TEST_AIM=20,400,Enemy_Toby_Junior,60,0'; a = '2739.0,224.6,1188.0'; b = '2743.0,224.6,1191.0';
      note = 'the Toby place with the carry on: the barrel the Aerocuda lifts is placed by its owner game in both'}
    # (an enemy's blow on the other game's Link, its spark in this game: coop_enemy_hitfx.c's replay of those alone, judged
    # by check.py's hit reactions; the Lynel place without it, build/survey-hitfx0, had 1 of 4)
    # (the Evermean's late wake in the game whose own Dummy made it, research enemy/gaps R80 2: the survey's Treant place
    # H-7, its two placed Evermean Dummies and the Treant_D one, both Links on the place's stands (they stood there in
    # step2-refusals build/survey-rel4, A's log line 1285 on), put there at 26 s from the camp, outside every Dummy's 80 m
    # make and 70 m wake, so each game's wake of each Real is in the record. That run showed the pattern of the late wake:
    # B claimed the Reals and A said "lives on in player 2's game ... made again here" (its lines 1395 to 1410). The written
    # question: in the game whose Real wakes late, is it held in a state other than 6 or 3 until it wakes, or asleep in 6
    # or 3? TOTK_COOP_TEST_DUMMY_PROBE logs both each second, in both games)
    @{s = 'evermean-wake'; of = 'Treant'; nostrike = '1'; env = 'TOTK_COOP_TEST_DUMMY_PROBE=1';
      logproof = 'dummy probe: Dummy [0-9a-f]+ \(placed .*its Real [0-9a-f]*[1-9a-f][0-9a-f]* state';
      nofight = 'an Evermean stands as a tree until its Dummy wakes it';
      note = 'the Treant place H-7 with the Dummy probe on: each Evermean Dummy and its Real, state and sleep mask, once a second in both games, from the arrival'}
    # (the same probe at the deer control place D-5, for an Evermean the auto placement makes: at H-7 the placed ones' Reals
    # woke 2 to 4 s after each Link's arrival in both games, build/survey-ewake1, so the late wake belongs to a Dummy made
    # at run time. Here one was made about 20 m from the Links in parts-hang's build/survey-swarm5 and in the Deer run; the
    # Links on the stands recorded there (animals-d120bc build/survey-animals-Animals_Deer-control, A's log line 2083 on,
    # B's line 1474). Whether a Dummy is made this run is the auto placement's: its log proof is a run-time Dummy's line)
    @{s = 'evermean-wake-made'; of = 'Bokoblin'; a = '-1868.1,271.4,343.0'; b = '-1868.2,270.6,345.3'; nostrike = '1'; names = 'Enemy_Treant_*'; counted = 'Enemy_Treant_'; env = 'TOTK_COOP_TEST_DUMMY_PROBE=1';
      logproof = 'dummy probe: Dummy [0-9a-f]+ \(made at run time';
      nofight = 'an Evermean stands as a tree until its Dummy wakes it';
      note = 'the deer control place D-5 with the Dummy probe on: an Evermean Dummy the auto placement makes, and its Real'}
    @{s = 'lynel-hitfx'; of = 'Lynel';
      note = 'the Lynel place with the hit spark replay of an enemy blow on a Link on'}
    # (the tester's own case, 2026-11-22 about 21:00: a Keese swarm made by spawn.ps1 beside game 1's Link at the Keese place
    # in the Lost Woods, its copy made in game 2 by the sync; there game 2's copy showed its bats in a grid in their bind
    # pose. The same spawn, 2 m from A's Link, both cameras on the swarm: without the flock carry, then with it)
    @{s = 'keese-place-swarm'; of = 'Keese'; nostrike = '1'; names = 'Enemy_Keese_Swarm'; counted = 'Enemy_Keese_Swarm'; env = 'TOTK_COOP_TEST_AIM=32,400,Enemy_Keese_Swarm,60,0';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Keese_Swarm@30;TOTK_COOP_TEST_SPAWN_AT=724.9,287.0,-2311.2';
      nofight = 'a Keese swarm flies: a blow lands only when it swoops to a Link';
      note = 'the tester case: a Keese swarm spawned beside A at the Keese place, the copy in B, without the flock carry'}
    @{s = 'keese-place-swarm-flock'; of = 'Keese'; nostrike = '1'; names = 'Enemy_Keese_Swarm'; counted = 'Enemy_Keese_Swarm'; env = 'TOTK_COOP_TEST_AIM=32,400,Enemy_Keese_Swarm,60,0';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Keese_Swarm@30;TOTK_COOP_TEST_SPAWN_AT=724.9,287.0,-2311.2';
      nofight = 'a Keese swarm flies: a blow lands only when it swoops to a Link';
      note = 'the tester case with the flock carry on'}
    # (the same at the flat west camp: at the Aerocuda ledge both Links followed the swarm down and fell 24 m, so its
    # member deaths went unjudged, build/survey-swarm2; the swarm made 2.5 m above the ground between the Links)
    # (the Links' spots are the Bokoblin place's, recorded stands: animals-d120bc build/survey/Bokoblin, A's put at log line
    # 1358 and B's at 1323, every landing of that run within 20 m between y 132.1 and 134.4; the strike leashed to 12 m)
    @{s = 'keese-swarm-flock-camp'; of = 'Bokoblin'; names = 'Enemy_Keese_Swarm'; counted = 'Enemy_Keese_Swarm'; env = 'TOTK_COOP_TEST_AIM=32,400,Enemy_Keese_Swarm,60,0;TOTK_COOP_TEST_STRIKE_LEASH=12';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Keese_Swarm@30;TOTK_COOP_TEST_SPAWN_AT=-448.2,136.0,610.2';
      nofight = 'a Keese swarm flies: a blow lands only when it swoops to a Link';
      note = 'keese-swarm-flock at the flat west camp: the swarm member deaths, each once in each game'}
    # (the same with the swarm alone, at the tester's word "Lighter spot": the camp run's game B dipped to 54.9 fps as the
    # swarm and the camp's eight enemies met both Links, build/survey-swarm4. The Links on recorded stands at the deer
    # control place, D-5, where no enemy stood within 190 m after the arrival and both games ran 58.7 to 60 fps:
    # animals-d120bc build/survey-animals-Animals_Deer-control, A still at -1868.1 271.4 343.0 (A's log line 2083 on), B
    # landed at -1868.2 270.6 345.3 (B's line 1474); the heights seen there 269.5 to 272.2, so the strike leashed to 6 m)
    @{s = 'keese-swarm-flock-quiet'; of = 'Bokoblin'; a = '-1868.1,271.4,343.0'; b = '-1868.2,270.6,345.3'; names = 'Enemy_Keese_Swarm'; counted = 'Enemy_Keese_Swarm'; env = 'TOTK_COOP_TEST_AIM=32,400,Enemy_Keese_Swarm,60,0;TOTK_COOP_TEST_STRIKE_LEASH=6';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Keese_Swarm@30;TOTK_COOP_TEST_SPAWN_AT=-1866.5,274.0,344.2';
      nofight = 'a Keese swarm flies: a blow lands only when it swoops to a Link';
      note = 'keese-swarm-flock with the swarm alone, at the deer control place D-5 -1868 271 343 (not the camp): the swarm member deaths, each once in each game'}
    # (a dropped weapon made once and picked up in both games, docs/coop/drops-and-handover-effects.md: the camp's
    # Bokoblins let go of their weapon in place every 10 s by the test's own let-go, TOTK_COOP_EN_TEST_DROP, and are asked
    # the PickUp verb (55, their action root's) every 2.5 s, so a copy's drop, its pairing and a copy's pick-up happen
    # in the run; no strike, so they live; judged by the "en: drops:" counts and the census)
    @{s = 'bokoblin-drop-pick'; of = 'Bokoblin'; nostrike = '1'; env = 'TOTK_COOP_EN_TEST_DROP=38,10,Enemy_Bokoblin_;TOTK_COOP_TEST_MOVES=40,2500,2000,Enemy_Bokoblin,55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55|55';
      nofight = 'the run asks a drop and a pick-up, no fight';
      note = 'the Bokoblin camp with each Bokoblin dropping its weapon every 10 s and asked to pick one up every 2.5 s'}
    @{s = 'bee-flock'; of = 'Toby'; nostrike = '1'; names = 'Enemy_Bee_Swarm'; counted = 'Enemy_Bee_Swarm';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Bee_Swarm@30;TOTK_COOP_TEST_SPAWN_AT=2738.7,225.0,1199.9';
      nofight = 'a bee swarm flies about a Link: a sword blow on it is not certain';
      note = 'the bee-spawn case with the flock carry on: the copy shows its owner swarm members'}
    # (the bosses whose every placement waits on a quest flag or an event, made by a test spawn instead (the brief: "bosses
    # by spawn if no placement can be reached"). A spawned actor has no placement, so none of its placements' Dynamic
    # (BSA_ForbidCalcEventName, StartEvent...) [read: coop_spawn.c spawn asks the actor manager for the name at a place]; whether each starts its fight
    # without its event is what the run shows [guess])
    @{s = 'phantomganon-spawn'; of = 'Giant_Bone_Night'; names = 'Enemy_PhantomGanon'; counted = 'Enemy_PhantomGanon';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_PhantomGanon@30;TOTK_COOP_TEST_SPAWN_AT=-1175.8,140.6,108.6';
      note = 'a Phantom Ganon (what Gloom Hands become) made at 30 s 4 m before the Links in the night Stalnox''s clearing by day; at the Aerocuda place, with the candidate settings, it knocked both Links 24 m down its drop (build\survey-cand5)'}
    @{s = 'kohga-spawn'; of = 'Toby'; names = 'Enemy_Assassin_Senior'; counted = 'Enemy_Assassin_Senior'; reach = '2.5';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Assassin_Senior@30;TOTK_COOP_TEST_SPAWN_AT=2738.7,225.0,1199.9';
      note = 'Master Kohga made at 30 s between the Links at the Aerocuda place, with no vehicle'}
    @{s = 'zonaiboss-spawn'; of = 'Giant_Bone_Night'; names = 'Enemy_DungeonBoss_Zonau'; counted = 'Enemy_DungeonBoss_Zonau'; reach = '4.0';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_DungeonBoss_Zonau@30;TOTK_COOP_TEST_SPAWN_AT=-1175.8,140.6,112.6';
      note = 'the Spirit Temple''s Seized Construct made at 30 s 8 m before the Links in the night Stalnox''s clearing by day; at the Aerocuda place it threw both Links 24 m down its drop (build\survey-boss1)'}
    @{s = 'ganondorf-spawn'; of = 'Giant_Bone_Night'; names = 'Enemy_Ganondorf'; counted = 'Enemy_Ganondorf'; reach = '2.5';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Ganondorf@30;TOTK_COOP_TEST_SPAWN_AT=-1175.8,140.6,108.6';
      note = 'Ganondorf made at 30 s 4 m before the Links in the night Stalnox''s clearing by day; at the Aerocuda place, with the candidate settings, he knocked both Links 24 m down its drop (build\survey-cand5)'}
    @{s = 'gloom-spring'; of = 'Gloom'; extra = 'TOTK_COOP_TEST_GLOOM_KILL=50'; logproof = 'coop: swarm: the copy .* body from 1 to 0';
      note = 'the Gloom Hands swarm springs out into its Phantom Ganon body: at 50 s the game that runs it gives each of its hands life 0 (PLAN.md, "The Gloom Hands", stage 2); proved when the copy''s game swaps its body to the Ganondorf one with its owner''s state 5'}
    @{s = 'yiga-rider-spawn'; of = 'Giant_Bone_Night'; names = 'Enemy_Assassin_Junior_Rider'; counted = 'Enemy_Assassin_';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Assassin_Junior_Rider@30;TOTK_COOP_TEST_SPAWN_AT=-1175.8,140.6,108.6';
      note = 'a Yiga rider made with no vehicle at 30 s 4 m before the Links in the night Stalnox''s clearing by day: the Depths one (Assassin_Rider) stayed at its vehicle''s stick and never fought [guess: with no vehicle it fights on foot]'}
    @{s = 'moragia-spawn'; of = 'Giant_Bone_Night'; names = 'Enemy_MiddleBoss_Goron'; counted = 'Enemy_MiddleBoss_'; reach = '4.0';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_MiddleBoss_Goron@30;TOTK_COOP_TEST_SPAWN_AT=-1175.8,140.6,116.6';
      note = 'Moragia (F79: its one placement waits on SageOfFire_Presence_BossMiddle and its event) made at 30 s 12 m before the Links in the night Stalnox''s clearing by day [guess: away from its lava it may not act]'}
    @{s = 'practice-spawn'; of = 'Giant_Bone_Night'; names = 'Enemy_CDungeon_Practice'; counted = 'Enemy_CDungeon_';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_CDungeon_Practice@30;TOTK_COOP_TEST_SPAWN_AT=-1175.8,140.6,108.6';
      note = 'the shrines'' practice construct (F57, placed only in shrines, which no survey put reaches) made at 30 s 4 m before the Links in the night Stalnox''s clearing by day'}
    @{s = 'stalizalfos-night'; of = 'Giant_Bone_Night'; names = 'Enemy_Lizalfos_Bone_Junior'; counted = 'Enemy_Lizalfos_Bone_'; reach = '1.8'; dies = 1;
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Lizalfos_Bone_Junior@30;TOTK_COOP_TEST_SPAWN_AT=-1175.8,140.6,108.6';
      note = 'a Stalizalfos (F72, no placement at all) made at 30 s, 4 m before the Links at the night Stalnox place, at 23:00'}
    # (the element touch with its owner's Condition state, TOTK_COOP_EN_COND, given as the run's extra setting: in the
    # tester's play of 2026-11-22 a copy of a buried Electric Lizalfos shocked a Link 62 times while its owner's touch
    # bits were clear, PLAN.md "The element touch")
    @{s = 'cond-lizalfos'; of = 'Lizalfos'; names = 'Enemy_Lizalfos_*'; counted = 'Enemy_Lizalfos_';
      extraA = 'TOTK_COOP_TEST_SPAWN=Enemy_Lizalfos_Electric@30;TOTK_COOP_TEST_SPAWN_AT=3803.9,435.0,1673.0';
      note = 'an Electric Lizalfos made in A at 30 s, 2 to 6 m from the Links at the Lizalfos place'}
)
# Not forced: the Hinox's eye. No setting chooses a blow's kind (a made-up hit is points only, TOTK_COOP_EN_TEST_HIT), and
# a sword does not reach an eye some 9 m up; a bow aimed by an input script is not tried. Its weak-point reaction from the
# other player's blow is not carried either (the owner gets points only, coop_enemy_hit.c): a hit-kind message first.
