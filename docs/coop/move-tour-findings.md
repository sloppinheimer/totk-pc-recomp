# Move tour findings, 2026-11-25

Every finding of the move tour ([move-tour.md](move-tour.md)) by family, with an owner guess: the survey builder's list
of 2026-11-25 05:00, routed by the lead the same morning. A builder who fixes or rules out a row says so here.

Runs: build/moves-* in the step2-refusals worktree (b3 to b15 tonight; four1, b1, b2, lynel2, gleeok3/4, fort3,
moriblin3 earlier). Each family's own check.txt has the full lines. Tours b3 to b7 ran on the exe of 2026-11-24 17:11
(no Act carry, no copy-shot refusal); b8 to b15 on main dd61694d. The Act carry and the copy-shot refusal were never
in any tour, and the reruns on main aaebc1e6 were dropped by the tester's rule. Left out everywhere: the Links' own
gear and Purification waves, the start area's fire fruit and its fields, footsteps, drag and ragdoll physics effects
(already routed to pose-pack).

SPAWN_AT_MARK (first in 3386198c7, 2026-11-25 04:25 UTC) was in none of the tours: all ran on dd61694d or older.

Owner guesses: net = net-builder (shots, pooled projectiles); parts = parts-builder (parts, armour, made-twice
objects); moblin = moblin-builder (enemy effects and voices, the Act slot); pose = pose-pack (physics effects);
animal = animal-builder; cov2 = coverage2 (the count-based recheck first); ? = not placed.

## Pooled shots and wakes (uses / shots)
| family | finding | owner |
| --- | --- | --- |
| Lizalfos (b2) | Lizalfos_IceBall woken 5 and ExpandIceField 6 in B only; NormalArrow 15 in B unmatched | net: the ice balls fixed by the shoot request (a bare shoot asks its Shooter for the ball, counted; in main since the 2026-11-24 batch); the arrows not read |
| Chuchu_D | Ice Lizalfos ExpandIceField shot 3 in B only | net: likely the same ice-ball case (the shoot request); not rerun |
| Wizzrobe | ThunderRodLv1Thunder woken 6 A / 2 B unmatched | net: fixed by the copy-shot refusal (dd4f6335; build/moves-net4 matched) |
| Wizzrobe_S | ThunderRodLv1Thunder woken 15/12 and shot 5/5 unmatched | net: covered by the copy-shot refusal (the same rod's pool); not rerun |
| Zonau_Robot | NormalArrow woken 99 A / 3 B unmatched (49 paired); BeamosBeam 1 in B only | net, the arrows covered by the order fixes (c5f1b564 in main, 6944937c): the owner (A) prepares arrow N, puts record N and then the whole Shooter to sleep, and prepares the next arrow (/2 then /4), which it keeps drawn (its own calls in order, b12 A's log). The tour's exe made a frame's prepares before its sleeps, so the copy slept the drawn arrow: 45 of the copy's 52 arrow wakes slept within 0.12 s, against 1 of the owner's 148, and the census missed the rest. Not rerun. BeamosBeam not read |
| Zonau_Robot_D | Rock_Weapon shot 5 and woken 4 in A only | net |
| Golem_Fort_D | NormalArrow woken 17/17 unmatched (81 paired), the cliff Bokoblins' | net, not the Zonau_Robot's case: 98 wakes in each game, 6 and 3 slept at once; the 17/17 are pairing misses of equal counts [guess: timing; not read further] |
| Moriblin (moriblin3) | NormalArrow woken 2/9 unmatched (67 paired) | net, not the Zonau_Robot's case: 69 and 76 wakes, none slept at once; not read further |
| Lynel_D | NormalArrow woken 1 in A only | net, not read: 66 and 61 wakes, both games' arrows sleep at once alike (40 and 26) |
| Keese_D (void run) | a Chuchu's shot (3893906e) shot 1, replayed 0; NormalArrow 2/3 unmatched | net, not read (a void run; 7 and 8 arrow wakes) |
| Gloom, Gloom-hands | GanondorfArrow woken 1 B only / 7 A only | net, not fixed: no stated shot names it (the census has makes and sleeps only, maker not known). Gloom-hands: the 7 are in the copy's game (A took 122 shots and made 122), so the copy's own Shooter calls, now refused and counted by the copy-shot refusal and 6944937c's refusal of a copy's own sleeps (TOTK_COOP_EN_COPY_SHS), are the likely source [guess: which Shooter wakes it not read]. Gloom (b4): the 1 is in the owner's game while A dropped 120 of 122 shots for want of a copy: a missing copy, not a shot; net. cov2 (2026-11-25, read): in b4, game B (the owner) stated 120 shots, and game A dropped all 120 because it had no enemy entry for their shooter (coop_enemy_shot.c en_shot_phase0's miss, not "its copy not placed"). A had the MiasmaSwarm's copy, so the shooter is another enemy B ran. The run never named it. Now the owner names each shooter at its first stated shot and the copy's game names each id it drops ("states its first shot", "dropped: no copy of it here"), so the tester's play names it; the fix follows from that name. The tour ran on the exe of 2026-11-24 17:11 (no SPAWN_AT_MARK) |
| Gerudo_Underground | DungeonBoss_Gerudo_Beam woken 5 in A only (38 paired) | net: ruled out as a desync. One beam actor sleeps and wakes about every frame in both games (b14: A 47 sleeps and 46 wakes, B 40 and 39, in the same seconds), the Lynel flame's sleep-then-prepare; the census, one look in 3 frames, catches a different share of the toggles in each game. All 139 shots were made on the copy. The order fixes c5f1b564 and 6944937c apply; nothing more built |
| DungeonBoss_Underground | Mucktorok SharkFin bullets woken 1/2, Shark 0/1 unmatched | moblin (sub-shot carry) |
| Golem_D | Talus arm shots 3 against 2 replayed (two keys); arm wakes 10 in A only, 2 in B only | parts: **the 3 against 2 and the left arms' 2 in B only fixed, built, not rerun** (ac106b6e9, in main since the 2026-11-25 batch). The cause (read, b10 logs): in A, the copy's game, part_sleep_follow put the thrown left arms to sleep for reason 0 (A 1961, 1980: "put to sleep"; the tour exe was older than ac106b6e9). B's next prepare of edeb16aa/f6612558 was replayed in A and answered 0 (A 3163, 3167), so A's shoot flew nothing, while B's arms lived again (B 3190). That is the Stalnox Rib's case: a Shooter's prepare wakes its reserve for reason 5 only, and since ac106b6e9 a reserve copy sleeps for reason 5. The right arms' 10 in A only: A ran them, and their shots paired 11 of 11 (d9a5192b, fae1a74c). The 10 are wakes the relation names with no shot; not read further |
| Golem_Fort_D | Talus arm wakes 2 in A only | parts |
| Giant_Bone | Enemy_Giant_Bone_Rib woken 2 in A only (its shooter the Stalnox) | parts: **fixed, built, not rerun** (b58a53d39, 2026-11-25). The copy's Stalnox had a Rib fewer in use than its owner's, and its replayed prepare asked its Shooter to fill the slot to capacity, so it made a Rib its owner never had (build/moves-ribs1). Now the copy's slot is grown to the owner's stated count and never past it, and a reserve of a pool here is not made by name (coop_enemy_shot.c "A copy's pool in step"; counted in the "pools:" line). ac106b6e9 had fixed the earlier cause: Ribs put to sleep for reason 0 |
| Bokoblin_Bone_D | Stal Bokoblin heads woken 23 in B only; Rock_Weapon shot 6/6 and woken 4/4, none paired | parts (heads), **read, not fixed** (2026-11-25, b10 logs). (1) Most of the 23 follow their bodies' owner flapping: the Stal 3524ff392aea3115 changed owner 159 times in A's log and its Stal horse 2c037d15 148 times; its head 2831d3f1 91 times, each time "a part goes with its enemy". In B, while the head was run by A, stal_head_follow woke B's copy head (64 "woken" lines) and part_sleep_follow put it back to sleep because A's was asleep (40 lines, the log's cap): the two rules disagree whenever the head's owner is not its body's. The rider and horse flapping is the mount sync's (animal-builder / the mount fix below), not the heads'. (2) Apart from it: in A the holder wake of head 7a7352f1 (body 98b6827cc4a7fbe5, 3 hand-overs) was refused 677 times, so that head stayed asleep in A while its body's owner showed it off. Why main+0x1b11a5c refused it is not read yet (parts). The parts fix to build: one rule for a Stal head's sleep, its body's statement; part_sleep_follow leaves a holder child of a body that states it off; the rocks ruled out for net: the throws come at the same times in both games (41814.26/41814.19, 41820.08/41820.01, 41823.06/41822.99 s), but the thrower p1bb1ff65a1e3a63d stands 119 m apart in the two games (A -3988 -362 3619, B -3995 -362 3500), so nothing pairs. Fixed in the mount sync: game A, taking the Stal back as a copy, seated it on its Stal horse by game B's statement of 40 s before (a change of owner kept the cell's shown ride: coop_enemy.c en_apply_owner passed no cell to coop_mount_forget), the horse 47 m off in A, and B, riding nothing, never said so; the copy stayed on the horse to the end. Now the cell's ride goes with the owner, and a new owner states its ride once (counted: rides cleared, first statements). Not rerun |

## Made in one game (census)
| family | finding | owner |
| --- | --- | --- |
| Zombie, Wizzrobe_S | shock-fruit fields (ExpandFruitElectricWaterField, ExpandFruitElectricField) 55/54 and 35/33 made in B only, no enemy within 30 m | ruled out for net, no arrow: in b3 both games make the pair of fields again and again at the same two points (-3548.8 143.9 2591.6, -3549.2 144.1 2590.7), 35 m above and 50 m from both Links, which stand still: A 27 times, B 82, and nothing else is censused there. A source each game runs on its own (a lying shock fruit or a world object [guess: not read]) at its own rate; for coverage2 or the element sync; cov2: **not a miss** (2026-11-25, read). The Zombie spot is a shock-fruit tree (Obj_TreeChemical_B_01 with its placed ElectricalFruit). Each game logs its pooled fields there at state 11 (already going), each gone in 0.2 to 0.6 s: 54 and 164 makes on 15 and 27 reused addresses. Wizzrobe_S's are the same, at a water plane under the lightning island's strikes. check.py leaves out an Expand* field made at state 7 to 11 and gone within a second; rejudged, both rows clear. The Zombie_Boss Electric Keese fields stay (made at state 3 by an enemy) |
| Zombie_Boss | ExpandFruitElectricWaterField 4 and ExpandItemEnemyElectricField 4 in B only, by an Electric Keese | net |
| Lizalfos (b2) | ElectricalFruit 32 A / 4 B unpaired | net, not fixed: one fruit per arrow pairs (73 paired; 88 of 89 arrows carried their fruit on both). The extras are one burst: about 55 made and gone in 2 s in A, the owner, right after the Guard Lizalfos's shock arrow at 15640.3 s, against 6 in B [guess: the fruit bursting where the arrow landed, which differs per game; not read]. b2 ran before EU_STALE and the arrow fixes; the fruit archer is in the tester's hand play (the lead, 2026-11-24) |
| Treant | ThunderRodLv1Thunder made 24 in B only (a Wizzrobe Senior near) | net: likely covered by the copy-shot refusal (the Wizzrobe's rod pool, as above); not rerun |
| Wizzrobe_S | ExpandThunderRodBallElectricWaterField 5 in A only | net: covered with the thunder in part: in build/moves-net4 (with the refusal) 6 paired, 1 made in A only and 1 woken in B only remain; not read further |
| LikeLike_S | LightningStrike 2 in B only (sky) | cov2 (routed) |
| Gloom | MiasmaTentacle 10 in A only; EnemyShockWave and PhantomGanon_Miasma_Sphere 2 in A only | moblin (routed) |
| Gloom-hands | MiasmaTentacle 5/5, ShockWave 1/1, Miasma_Sphere 1/1 unpaired; Item_Material_11 3 in A only | moblin |
| Giant_Bone | a Rib made 1 in B only | parts: **fixed, built, not rerun**: the same cause and fix as the woken Rib above (b58a53d39) |
| Giant_D | Stal Bokoblin 2/1 and a head 1/0 unpaired; GiantGreave_Iron_L 1/1 | parts: **read in part, not fixed** (2026-11-25, b9 logs). The Stal (run-time key 1ed40ffc, made by A and copied by B through the spawn sync, B 16637-16648) rides the Hinox d9412bf0d7ab6bb0 as a platform rider (B 19352: "put on body 19 of its platform"). Its head c4b9303d is keyed alike in both games by the relation (A 17156, B 16658). B's copy head was out 14.78 m from A's for the last 12 s with no stal head line in B, so B woke it some other way than stal_head_follow [not read]. Why the Stal and the greave did not pair (place or time) is not read |
| Bokoblin_Bone_D | Stal horses (GameRomHorseBone_AllDay) 3/2 unpaired; a Stal head 1 in A only | animal (horse), parts (head) |
| Zombie_D | Gibdos (Enemy_Zombie_Junior) 1/3 and a Moth Gibdo 1/1 unpaired; Confusion_Effect 2/2 | cov2: **not a miss** (2026-11-25, read). All 13 Gibdos are placed, and both games list each under its placement key for the whole run. A logged no make for most of them at its load. check.py now pairs a make with an actor both games list at that place: rejudged, the Gibdos are gone. Confusion_Effect not read |
| Toby | a Chuchu and its water field 2/1 unpaired | cov2 (2026-11-25, read). A's spawner made three Chuchus. Two were announced and copied, and one of them was paired after the check.py fix above (made at a parked place, then moved). The third lived 1 s in A only, never announced. TOTK_COOP_SPAWN_AT_MARK (merged after this tour) announces at the create mark, and its going is told as gone. **Covered, not run** |
| LikeLike_D | LikeLikeRock 1/2 unpaired | moblin |
| Horablin | LikeLikeRock 10 in A only (another place's) | moblin |
| Hinox (four1) | stone-throw effects owner only | moblin |
| Moriblin (moriblin3) | BarrelBomb2 4 and a crate 2 in A only; v_lifted on four Bokoblins in the copy game only | parts (barrels): **read, ruled out for parts** (2026-11-25; rejudged with main's check.py, the same lines). Two of the four barrels and the two crates (Kibako_Contain_01) are A's makes of placed objects at A's area load (21487.1 s, state 1). B has the same barrels (its element lines name 7fb9fdb9478494df and 8f1714646b0b9d23) but loaded them before its census began (21464 s) and logs no make, so nothing pairs: a census gap for placed objects (cov2's check.py). The other two (21765.8 and 21780.2 s, state 4) came right after barrels detonated in A only: A's element lines "normal -> detonated (mine)" for 7fb9fdb9478494df at 21764.2 and 8f1714646b0b9d23 at 21779.5; B logs no detonation. A barrel blown up in one game is the element and destroy sync's, not a part's [guess: what set it off in A not read]. moblin (lift, routed) |
| Lizalfos_PopUp | the Yiga's AttackGrave and WindCutter (four kinds) 2 each in A only, no enemy within 30 m. **Read (moblin-builder): not an effect.** They are the reserves of a Yiga Blademaster that only game A placed, 85 m from the Links at -2255.9 256.5 1813.7: the Gerudo Canyon road trap RoadTrapAssassin1 (C-6_Static: AssasinTextNPC with the banana trap). Three alternatives stand on that spot, each with its own Presence flag: Enemy_Assassin_Junior on DisguiseAssassinLv1 and on Lv4A, and Enemy_Assassin_Middle on Lv4B. AttackGrave is the Middle's Shootable child, and the WindCutters belong to its Weapon_Lsword_114, which A made at that spot and B did not. So the two games' DisguiseAssassin flags differed. Not found by reading: what sets those flags (no string in main, the AI packs or the event files). | world flags |
| Zonau_BlockMaster_S | Block 1/2 and CoreBlock 1/1 unpaired; EnemyShockWave_DetectHit 1 in B only | parts |
| Octarock, Toby, Moriblin | an Octorok and its bullet/grass made in one game, 100 m off (another place's spawn) | cov2: **not a miss** (2026-11-25, rejudged). The other game's own Link was 90 to 120 m off, so check.py's 90 m rule for no-maker makes leaves it unjudged (Toby: Enemy_Octarock, Octarock_Bullet and OctObj_Grass_01 among them; Octarock and Moriblin_D: no row). Not SPAWN_AT_MARK's |
| several | trees cut (Obj_Tree*_Stump/Trunk) and Zonai shutters (DgnObj_Zonau_Shutter_A_04) in one game | parts |

## Effects and voices one game only, or counts apart (all cov2 first: the count recheck)
| family | finding | owner after |
| --- | --- | --- |
| LikeLike | WaitDrool, Confusion, Spit_Loop, VomitWeapon | moblin (Act slot; no Act carry in the run) |
| Zombie, Zombie_D | Gibdo GillMove, Vo_WalkShrinking, BoneVibration; Vo_Attack 3-5 more in A | moblin |
| Zombie_Boss | Moth Gibdo Flap 8-9 and Vo_HoveringWander owner only | moblin |
| Horablin | Dig, GrabAndShoot_AttackThrowCreep_Start, Vo_Roof_GrabRock; the Dark's anger voices | moblin |
| Treant | Evermean BasicAttack, Move_Water, Leaves/Wood | moblin (routed: waits for cov2) |
| Wizzrobe | Hand, Doron, Summon, Warp | moblin |
| Golem_Fort (fort3) | Talus Unite, RepairPullOut, ReactionEffect, Rub, Debris; arms' Death_Disappear in A only | moblin / parts |
| Golem_D, Golem_Fort_D | arm Death_Disappear 18 / 4 more in A, MiasmaAura 9 more; Wood_Creak 30 more in B | parts |
| Bokoblin_Bone_D | Stal horses' ReinBridle and SpursWeak 100s more in one game; StalBokoblin roar 16-191 more | animal (horse), moblin (roar) |
| Zonau_Robot, Zonau_Robot_D | construct Sensor, SearchFanLaserStart 90 more in A, Run 5-94 more, Mvmt_Rattle | moblin |
| Zonau_Golem | Sensor 6-7 more in A | moblin |
| Gloom-hands | tentacles' MiasmaGround 5-7 and Bone_Mvmt 4-5 more in B; the swarm's Vo_Attack_L 6 more in B | moblin |
| Assassin_Rider | the rider's Vo_Damage_S 48 more in A | moblin |
| Keese, Keese_D | Keese Flap 48/25 apart, VoFlyWait 3 | moblin |
| Lynel_D | Vo_Roar_Move 9 more in A | moblin |
| Giant_Bone_Night | the Stalnox bones' Land:Obj 6-7 more in A | pose |
| Lizalfos (b2) | Vo_Jump, SknSmall/SknBig, Throw, the Guard's PlayPipe, an Aerocuda's flap | moblin |

## Not judged, and why
- Hand play (tester): Chuchu (void twice), Chuchu_Ice, Kohga (never showed from 12-15 m), Chuchu_Fire, CaveMaster_S,
  Keese_S, Bokoblin_Archer, Zonau_Robot_Lookout_S, Rito_Underground, Toby_D, Zonau_Robot_S (no ready stand),
  Mogurudo_Baby, Chuchu_S, Toby_S, Bokoblin_D, Moriblin_Bone_D, Zombie_Boss_D (an enemy at every rest).
- Void once, not rerun under the tester's rule: Keese_D (a real slide down a 114 m slope; a flat stand found),
  Zonau_BlockMaster_D and _S (no fight from 12 m: a list of 4 sequences and no move).
- Skipped: Drake_Mix, Drake_Mix_S (the Gleeok, by hand), Treant_D (moblin-builder's act-treant), the animal places.
- Dropped reruns on main aaebc1e6 (the tester's rule): LikeLike, Wizzrobe_S, Zonau_Robot.
