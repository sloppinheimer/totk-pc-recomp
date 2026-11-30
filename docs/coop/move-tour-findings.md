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
| Zonau_Robot_D | Rock_Weapon shot 5 and woken 4 in A only | parts: **read, covered by b58a53d39, not rerun** (2026-11-25, b14). All five are one Lookout's (Enemy_Zonau_Robot_Middle_Lookout 067ec7ff3f96d293), owned by A from 49025: A threw at 49036, 49081, 49097, 49109 and 49138, and B's copy played the same PickupAndThrowStone each time. The rock is the Construct's own Shooter's OnRequest projectile (slot 2aa831cf). A made its 2 rocks at 48793 by its first request; B's copy had none in use until 49152, so each replayed prepare answered 0 and each shot made nothing (B: "prepares its projectile 2aa831cf/0 ... the call answered 0"); the throw at 49206, after B had its rocks, was made in both. The copy's pool lagging its owner's is what b58a53d39 ("A copy's pool in step") ends, and it landed after this run (its log ends 09:00 UTC, the commit is 09:32 UTC; no "shot: pool" or "shots: pools" line in it). Why B's slot filled at 49152 is not read. The Robot_Dark's 2 rocks made in A only are the same case |
| Golem_Fort_D | NormalArrow woken 17/17 unmatched (81 paired), the cliff Bokoblins' | net, not the Zonau_Robot's case: 98 wakes in each game, 6 and 3 slept at once; the 17/17 are pairing misses of equal counts [guess: timing; not read further] |
| Moriblin (moriblin3) | NormalArrow woken 2/9 unmatched (67 paired) | net, not the Zonau_Robot's case: 69 and 76 wakes, none slept at once; not read further |
| Lynel_D | NormalArrow woken 1 in A only | net, not read: 66 and 61 wakes, both games' arrows sleep at once alike (40 and 26) |
| Keese_D (void run) | a Chuchu's shot (3893906e) shot 1, replayed 0; NormalArrow 2/3 unmatched | net, not read (a void run; 7 and 8 arrow wakes) |
| Gloom, Gloom-hands | GanondorfArrow woken 1 B only / 7 A only | net, not fixed: no stated shot names it (the census has makes and sleeps only, maker not known). Gloom-hands: the 7 are in the copy's game (A took 122 shots and made 122), so the copy's own Shooter calls, now refused and counted by the copy-shot refusal and 6944937c's refusal of a copy's own sleeps (TOTK_COOP_EN_COPY_SHS), are the likely source [guess: which Shooter wakes it not read]. Gloom (b4): the 1 is in the owner's game while A dropped 120 of 122 shots for want of a copy: a missing copy, not a shot; net. cov2 (2026-11-25, read): in b4, game B (the owner) stated 120 shots, and game A dropped all 120 because it had no enemy entry for their shooter (coop_enemy_shot.c en_shot_phase0's miss, not "its copy not placed"). A had the MiasmaSwarm's copy, so the shooter is another enemy B ran. The run never named it. Now the owner names each shooter at its first stated shot and the copy's game names each id it drops ("states its first shot", "dropped: no copy of it here"), so the tester's play names it; the fix follows from that name. The tour ran on the exe of 2026-11-24 17:11 (no SPAWN_AT_MARK) |
| Gerudo_Underground | DungeonBoss_Gerudo_Beam woken 5 in A only (38 paired) | net: ruled out as a desync. One beam actor sleeps and wakes about every frame in both games (b14: A 47 sleeps and 46 wakes, B 40 and 39, in the same seconds), the Lynel flame's sleep-then-prepare; the census, one look in 3 frames, catches a different share of the toggles in each game. All 139 shots were made on the copy. The order fixes c5f1b564 and 6944937c apply; nothing more built |
| DungeonBoss_Underground | Mucktorok SharkFin bullets woken 1/2, Shark 0/1 unmatched | moblin (sub-shot carry) |
| Golem_D | Talus arm shots 3 against 2 replayed (two keys); arm wakes 10 in A only, 2 in B only | parts: **the 3 against 2 and the left arms' 2 in B only fixed, built, not rerun** (ac106b6e9, in main since the 2026-11-25 batch). The cause (read, b10 logs): in A, the copy's game, part_sleep_follow put the thrown left arms to sleep for reason 0 (A 1961, 1980: "put to sleep"; the tour exe was older than ac106b6e9). B's next prepare of edeb16aa/f6612558 was replayed in A and answered 0 (A 3163, 3167), so A's shoot flew nothing, while B's arms lived again (B 3190). That is the Stalnox Rib's case: a Shooter's prepare wakes its reserve for reason 5 only, and since ac106b6e9 a reserve copy sleeps for reason 5. The right arms' 10 in A only: A ran them, and their shots paired 11 of 11 (d9a5192b, fae1a74c). The 10 are wakes the relation names with no shot; not read further |
| Golem_Fort_D | Talus arm wakes 2 in A only | parts: **read, not fixed** (2026-11-25, b10 logs). All 12 arm shots of the fort Talus 0a32e1ff473cf93c, run by A, were replayed in B (be25741f 6, d9a5192b 3, fae1a74c 3, edeb16aa 2, f6612558 2). The 2 are A's own arms living again after their thrown death ended in their sleep (A 20852-20853 and 28049-28050, "woken for its next use"), wakes with no shot. Ruled out as a gap (read 2026-11-25): A's "lives again" is the next throw's own prepare: at Throw_R both arm actors are put at the Talus's root, hidden ("ai hide") and woken (A 20830-20853), and B replays that prepare. The arms on the body are its materials Mt_Rock_R and Mt_Rock_L, which the copy follows (coop_enemy_copy.c mat_talus, since 2026-11-20), so B's Talus is not left armless; the census's 2 are the root wakes paired with nothing within 1 s |
| Giant_Bone | Enemy_Giant_Bone_Rib woken 2 in A only (its shooter the Stalnox) | parts: **fixed, built, not rerun** (b58a53d39, 2026-11-25). The copy's Stalnox had a Rib fewer in use than its owner's, and its replayed prepare asked its Shooter to fill the slot to capacity, so it made a Rib its owner never had (build/moves-ribs1). Now the copy's slot is grown to the owner's stated count and never past it, and a reserve of a pool here is not made by name (coop_enemy_shot.c "A copy's pool in step"; counted in the "pools:" line). ac106b6e9 had fixed the earlier cause: Ribs put to sleep for reason 0 |
| Bokoblin_Bone_D | Stal Bokoblin heads woken 23 in B only; Rock_Weapon shot 6/6 and woken 4/4, none paired | parts (heads), **fixed, built, not rerun** (2026-11-25, b10 logs). (1) Most of the 23 follow their bodies' owner flapping: the Stal 3524ff392aea3115 changed owner 159 times in A's log and its Stal horse 2c037d15 148 times; its head 2831d3f1 91 times, each time "a part goes with its enemy". In B, while the head was run by A, stal_head_follow woke B's copy head (64 "woken" lines) and part_sleep_follow put it back to sleep because A's was asleep (40 lines, the log's cap): the two rules disagree whenever the head's owner is not its body's. The rider and horse flapping is the mount sync's (animal-builder / the mount fix below), not the heads'. (2) Apart from it: in A the holder wake of head 7a7352f1 (body 98b6827cc4a7fbe5, 3 hand-overs) was refused 677 times, so that head stayed asleep in A while its body's owner showed it off. Read (2026-11-25, parts): the refusals began in A 5 lines after part_sleep_follow put that copy head to sleep (A 27540, then 27545 on) while its body's owner showed it off, so it is the same rule fight as (1), ended by 65afd7e58 ("left awake"). The wake's refusal conditions are read (coop_enemy_copy.c stal_head_follow): the slot entry wakes only a head in state 6 or 3, through main+0x9d5414(head, 1), which refuses with bit 17 of +0x28 set or, asleep, without reason 0 or with another reason left. Which of them held in b10 is not known (that exe logged no word); the refusal line now logs the whole sleep word. The parts fix, built (65afd7e58, in main): one rule for a Stal head's sleep, its body's statement; part_sleep_follow leaves a holder child of a body that states it off. Not rerun. The rocks are ruled out for net: the throws come at the same times in both games (41814.26/41814.19, 41820.08/41820.01, 41823.06/41822.99 s), but the thrower p1bb1ff65a1e3a63d stands 119 m apart in the two games (A -3988 -362 3619, B -3995 -362 3500), so nothing pairs. Fixed in the mount sync: game A, taking the Stal back as a copy, seated it on its Stal horse by game B's statement of 40 s before (a change of owner kept the cell's shown ride: coop_enemy.c en_apply_owner passed no cell to coop_mount_forget), the horse 47 m off in A, and B, riding nothing, never said so; the copy stayed on the horse to the end. Now the cell's ride goes with the owner, and a new owner states its ride once (counted: rides cleared, first statements). Not rerun |

## Made in one game (census)
| family | finding | owner |
| --- | --- | --- |
| Zombie, Wizzrobe_S | shock-fruit fields (ExpandFruitElectricWaterField, ExpandFruitElectricField) 55/54 and 35/33 made in B only, no enemy within 30 m | ruled out for net, no arrow: in b3 both games make the pair of fields again and again at the same two points (-3548.8 143.9 2591.6, -3549.2 144.1 2590.7), 35 m above and 50 m from both Links, which stand still: A 27 times, B 82, and nothing else is censused there. A source each game runs on its own (a lying shock fruit or a world object [guess: not read]) at its own rate; for coverage2 or the element sync; cov2: **not a miss** (2026-11-25, read). The Zombie spot is a shock-fruit tree (Obj_TreeChemical_B_01 with its placed ElectricalFruit). Each game logs its pooled fields there at state 11 (already going), each gone in 0.2 to 0.6 s: 54 and 164 makes on 15 and 27 reused addresses. Wizzrobe_S's are the same, at a water plane under the lightning island's strikes. check.py leaves out an Expand* field made at state 7 to 11 and gone within a second; rejudged, both rows clear. The Zombie_Boss Electric Keese fields stay (made at state 3 by an enemy) |
| Zombie_Boss | ExpandFruitElectricWaterField 4 and ExpandItemEnemyElectricField 4 in B only, by an Electric Keese | net |
| Lizalfos (b2) | ElectricalFruit 32 A / 4 B unpaired | net, not fixed: one fruit per arrow pairs (73 paired; 88 of 89 arrows carried their fruit on both). The extras are one burst: about 55 made and gone in 2 s in A, the owner, right after the Guard Lizalfos's shock arrow at 15640.3 s, against 6 in B [guess: the fruit bursting where the arrow landed, which differs per game; not read]. b2 ran before EU_STALE and the arrow fixes; the fruit archer is in the tester's hand play (the lead, 2026-11-24) |
| Treant | ThunderRodLv1Thunder made 24 in B only (a Wizzrobe Senior near) | net: likely covered by the copy-shot refusal (the Wizzrobe's rod pool, as above); not rerun |
| Wizzrobe_S | ExpandThunderRodBallElectricWaterField 5 in A only | net: covered with the thunder in part: in build/moves-net4 (with the refusal) 6 paired, 1 made in A only and 1 woken in B only remain; not read further |
| LikeLike_S | LightningStrike 2 in B only (sky) | cov2: **fixed before the rejudge** (2026-11-25, read). The strikes are the element sync's: 12 pair at the same spots in both games. The 2 are an echo: B's own strike near the Like Like (31322.1 s, 31332.6 s) was shown in A by the element sync, A's object mirror sent that shown strike as A's make ("I made LightningStrike"), and B made a copy beside its own. 6cf96d141 (on main, after this tour) has the mirror skip a shown strike (coop_elem.c coop_elem_shown_strike, coop_players.c prop_fn). Not rerun |
| Gloom | MiasmaTentacle 10 in A only; EnemyShockWave and PhantomGanon_Miasma_Sphere 2 in A only | moblin (routed) |
| Gloom-hands | MiasmaTentacle 5/5, ShockWave 1/1, Miasma_Sphere 1/1 unpaired; Item_Material_11 3 in A only | moblin |
| Giant_Bone | a Rib made 1 in B only | parts: **fixed, built, not rerun**: the same cause and fix as the woken Rib above (b58a53d39) |
| Giant_D | Stal Bokoblin 2/1 and a head 1/0 unpaired; GiantGreave_Iron_L 1/1 | parts: **read in part, not fixed** (2026-11-25, b9 logs). The Stal (run-time key 1ed40ffc, made by A and copied by B through the spawn sync, B 16637-16648) rides the Hinox d9412bf0d7ab6bb0 as a platform rider (B 19352: "put on body 19 of its platform"). Its head c4b9303d is keyed alike in both games by the relation (A 17156, B 16658). B's copy head was out 14.78 m from A's for the last 12 s with no stal head line in B, so B woke it some other way than stal_head_follow [not read]. Why the Stal and the greave did not pair (place or time) is not read |
| Bokoblin_Bone_D | Stal horses (GameRomHorseBone_AllDay) 3/2 unpaired; a Stal head 1 in A only | animal (horse), parts (head). **Horses: built, a34829098 (on main)**: the mount a copy of its rider sits on takes its owner's horse's key within 20 m (was 3 m): A's Stal Bokoblin copies make and ride their own horses, 3.2 to 5.5 m off their owners' at B's SPAWN (b10's A log) |
| Zombie_D | Gibdos (Enemy_Zombie_Junior) 1/3 and a Moth Gibdo 1/1 unpaired; Confusion_Effect 2/2 | cov2: **not a miss** (2026-11-25, read). All 13 Gibdos are placed, and both games list each under its placement key for the whole run. A logged no make for most of them at its load. check.py now pairs a make with an actor both games list at that place: rejudged, the Gibdos are gone. Confusion_Effect not read |
| Toby | a Chuchu and its water field 2/1 unpaired | cov2 (2026-11-25, read). A's spawner made three Chuchus. Two were announced and copied, and one of them was paired after the check.py fix above (made at a parked place, then moved). The third lived 1 s in A only, never announced. TOTK_COOP_SPAWN_AT_MARK (merged after this tour) announces at the create mark, and its going is told as gone. **Covered, not run** |
| LikeLike_D | LikeLikeRock 1/2 unpaired | moblin |
| Horablin | LikeLikeRock 10 in A only (another place's) | moblin |
| Hinox (four1) | stone-throw effects owner only | moblin |
| Moriblin (moriblin3) | BarrelBomb2 4 and a crate 2 in A only; v_lifted on four Bokoblins in the copy game only | parts (barrels): **read, ruled out for parts** (2026-11-25; rejudged with main's check.py, the same lines). Two of the four barrels and the two crates (Kibako_Contain_01) are A's makes of placed objects at A's area load (21487.1 s, state 1). B has the same barrels (its element lines name 7fb9fdb9478494df and 8f1714646b0b9d23) but loaded them before its census began (21464 s) and logs no make, so nothing pairs: a census gap for placed objects (cov2's check.py). The other two (21765.8 and 21780.2 s, state 4) came right after barrels detonated in A only: A's element lines "normal -> detonated (mine)" for 7fb9fdb9478494df at 21764.2 and 8f1714646b0b9d23 at 21779.5; B logs no detonation. A barrel blown up in one game is the element and destroy sync's, not a part's [guess: what set it off in A not read]. moblin (lift, routed) |
| Lizalfos_PopUp | the Yiga's AttackGrave and WindCutter (four kinds) 2 each in A only, no enemy within 30 m. **Read (moblin-builder): not an effect.** They are the reserves of a Yiga Blademaster that only game A placed, 85 m from the Links at -2255.9 256.5 1813.7: the Gerudo Canyon road trap RoadTrapAssassin1 (C-6_Static: AssasinTextNPC with the banana trap). Three alternatives stand on that spot, each with its own Presence flag: Enemy_Assassin_Junior on DisguiseAssassinLv1 and on Lv4A, and Enemy_Assassin_Middle on Lv4B. AttackGrave is the Middle's Shootable child, and the WindCutters belong to its Weapon_Lsword_114, which A made at that spot and B did not. So the two games' DisguiseAssassin flags differed. Not found by reading: what sets those flags (no string in main, the AI packs or the event files). | world flags |
| Zonau_BlockMaster_S | Block 1/2 and CoreBlock 1/1 unpaired; EnemyShockWave_DetectHit 1 in B only | parts: **ruled out** (2026-11-25, b14 census). Both games made the same 54 Zonau_BlockMaster_Block_Senior and 2 CoreBlock_Senior and removed 27 each, all at one spot within 0.2 s as the construct assembled; the census pairs by the nearest in time within 4 m, so a few of 50 alike pair crosswise. The B-only EnemyShockWave_DetectHit is the construct's attack effect, not a part (moblin's, with the other construct effects) |
| Octarock, Toby, Moriblin | an Octorok and its bullet/grass made in one game, 100 m off (another place's spawn) | cov2: **not a miss** (2026-11-25, rejudged). The other game's own Link was 90 to 120 m off, so check.py's 90 m rule for no-maker makes leaves it unjudged (Toby: Enemy_Octarock, Octarock_Bullet and OctObj_Grass_01 among them; Octarock and Moriblin_D: no row). Not SPAWN_AT_MARK's |
| several | trees cut (Obj_Tree*_Stump/Trunk) and Zonai shutters (DgnObj_Zonau_Shutter_A_04) in one game | parts: **read in part** (2026-11-25). The shutters are ruled out: in b8 Moriblin_D, A made the shutter at state 3 and it was removed 0.95 s later (37303.51 to 37304.46 s, its "rm" line); no play touched it, so it was area streaming in one game. b9 Lizalfos_D is the same kind of single make, not read further. The trees in b12 Giant_Bone_Night are not a cut carried wrongly. The Stalnox wields a trunk: B's Stalnox held Obj_TreeBroadleaf_A_L_Trunk_Aligned, and A's equipment sync gave its copy one by its own create (A 6778-6820), which is the census's A-only make at 46154.0 s. The loose Trunk was made in both games 0.07 s apart (46158.53 and 46158.60 s, 0.05 m apart), and its row comes from pairing. The other trees, read 2026-11-25 (parts-builder), are fellings in one game by a cause no sync carries, never a Link's cut. **b7 LikeLike_S:** A's own thunderstorm strike 2 (1076.2 929.6 3379.6, 31306.50 s) felled the SkyBroadleaf standing there; A's loot line for its fruit follows 0.05 s later. The Links stood at 1074 926 3341, 38 m away, beyond destroy_watch's 20 m. B logs none of A's six strikes as shown (that tour's exe was of 2026-11-24). **b8 Wizzrobe_S:** each game makes its own strikes, and the other game shows them. A's strike 2 (1009.0 884.6 2991.8) felled the TreeBurned at 1009 884 2992 in A, the A-only Trunk and Stump. B's strike 3 (954.6 876.1 2939.9) felled the SkyBroadleaf there in B, the B-only rows. A shown strike fells nothing (coop_elem_shown_strike), so each tree stays whole in the other game. A strike 5 felling within 20 m of a Link was told and applied (A 7302). **b12 Giant_Bone_Night:** the Stalnox breaks trees as it swings in each game, the owner's enemy in its game and the copy in the other. The two games broke different trees: A told key 3597cf28, B told 32c8c11f, and each answered the other's notice with "not here" [guess: the copy's swing hits the world in its own game; who broke which is not read]. A's two Broadleaf Stumps and Trunks near the Stalnox at 46210.5 s are of that. **b9 Lizalfos_D:** its check.txt has no tree rows. Owners: strikes are the element sync's; the copy's swing is the enemy sync's. A felling told from any distance (destroy_watch's reach) would cover b7 and b8; making a strike fell in every game is the other way. The lead chose the telling (2026-11-25), and the copy's blow on a placed object is now taken out: entity-sync.md "A felled tree and a copy's blow on the world" (built, not run). destroy_watch (coop_players.c) tells only a placed object's going within 20 m of this game's Link, and deletes it in the other game; it carries no cut (no stump or trunk), so a tree an enemy breaks away from the Links stays whole there. Building a cut carry is an open decision for the lead |
| Zonau_BlockMaster_D (b17) | the Flux Construct's blocks (Zonau_BlockMaster_Block_Middle) 5 made in B only (52 paired) | parts: **read, fixed, built, not run** (2026-11-25): the same cause as the _S row below, read on this run's records: B owned the construct (Enemy_Zonau_BlockMaster_Middle) through its UFOShot at 53053 to 53056 and made 5 blocks at 53059, taken away at 53060; A ran its copy through the same UFOShot and made none. The same fix |
| Zonau_BlockMaster_S (b17) | its blocks (Block_Senior) 26 made in A only (56 paired) | parts: **read, fixed, built, not run** (2026-11-25). The blocks are the construct's holder parts (slots CoreBlock and Block 1 to 26), fired by its own AI's block nodes (ShootBlock, MultiShotBlock, SideShotBlocks, FallShootRemainingBlocks, PrepareShootBlocks) and given back by UFORegenerateShootBlock. Each UFOShot of the owner made 5 and took 5 away about a second later (the census, per second): A ran it from 53410 and made 26, B, the copy's game, made none (B, running it at 53396, made 4). A copy runs no node, so its blocks never flew; the owner's notices of its blocks' going were answered "not here". Now the owner sends each of those six calls with its arguments (ENM_FLUXSHOT 119) and each copy makes the same call on its own block-master component, and a construct's blocks are held as its own, so a copy's block on a Link is the copy's blow and breaks no placed object (coop_enemy_shot.c "A Flux Construct's block shots"; counted in the "flux:" lines) |

## Effects and voices one game only, or counts apart (rejudged by count, coverage2, 2026-11-25)

Every run below rejudged with main's check.py (it now compares an enemy's effects by count per key over the run, owner
against copy, and leaves out a copy's first second). All the tours ran before the Act carry (ENM_ACTXL 112, which gives
a copy's XLink users its owner's AI action, the Act slot) and the copy-shot refusal. An effect only the owner makes is
what a copy's Act slot would start, so each "still" row is a miss on the tour's exe, and whether ACTXL covers it is for
the next tour. Not read here: which slot each trigger sits on (the Treant's are named below, the rest are not).

| family | finding | rejudged |
| --- | --- | --- |
| Treant | Evermean BasicAttack, Move_Water, Leaves/Wood | **still, owner only:** on both Evermeans and either owner, BasicAttack (3 to 6 a run) and Move_Water with its sound Water_Move (3 to 9) are made by the owner and never by the copy. Both come from the per-user trigger pass main+0x390670 (BasicAttack from its call at main+0x3916e0, the same call the copy's paired Leaves, Wood and Land come from; Move_Water from main+0x3921f4, a branch gated on the trigger record's +0x1c byte) [read: records and Ghidra]. BasicAttack is the AI action of that name [inferred: an Act-slot trigger, ACTXL's]. Land and the Leaves/Wood extras are gone by count (the extras were likely the copy's game's own Link's blows on it [inferred: not read]) |
| LikeLike | WaitDrool, Confusion, Spit_Loop, VomitWeapon | **still:** Confusion 4 owner only. The rest are gone by count |
| Zombie, Zombie_D | Gibdo GillMove, Vo_WalkShrinking, BoneVibration; Vo_Attack 3-5 more in A | **still:** Vo_Attack 3 to 5 owner only on four Gibdos; Vo_Damage 9 owner only (Zombie). GillMove 3 more on a copy (information). The rest are gone |
| Zombie_Boss | Moth Gibdo Flap 8-9 and Vo_HoveringWander owner only | **not a miss:** Flap is 6 to 8 apart in both directions (owner more and copy more), a rate, not a missing trigger. Vo_HoveringWander is gone |
| Horablin | Dig, GrabAndShoot_AttackThrowCreep_Start, Vo_Roof_GrabRock; the Dark's anger voices | **still:** the Dark Horriblin's AnglyHitArm_01 6 owner only. The rest are gone (b2's and b3's runs) |
| Wizzrobe | Hand, Doron, Summon, Warp | **still:** Hand 7 and 15, Doron 5 and 7, owner only under either owner. Summon and Warp are gone |
| Golem_Fort (fort3) | Talus Unite, RepairPullOut, ReactionEffect, Rub, Debris; arms' Death_Disappear in A only | **still:** ReactionEffect 3 owner only; RubShort 3 more on the copy (information). The rest are gone, and b2's and b3's runs have no row |
| Golem_D, Golem_Fort_D | arm Death_Disappear 18 / 4 more in A, MiasmaAura 9 more; Wood_Creak 30 more in B | **still, parts:** the arms' Death_Disappear 18 and 4 and MiasmaAura 9 owner only; Wood_Creak 30 more on the copy |
| Bokoblin_Bone_D | Stal horses' ReinBridle and SpursWeak 100s more in one game; StalBokoblin roar 16-191 more | **the tour's own (2026-11-25):** the roar's 16 owner-only fall in step 11's hold (verb 137), where the owner made StalBokoblin_Vo_Roar_Blow_Allways 59 times in 2 s, one a frame: the tour re-entered the action each frame (below); not a miss of the copy; the horses as before (animal, built). New by count: the detached heads' Roll and Land 3 to 15 owner only (pose), and one head's MiasmaAura 63 and BlownOff 41 on the copy only |
| Zonau_Robot, Zonau_Robot_D | construct Sensor, SearchFanLaserStart 90 more in A, Run 5-94 more, Mvmt_Rattle | **still:** Sensor and SearchFanLaserStart 8 to 90, Run 5 to 94 and ZonauPower_S_02 4 to 14 owner only; Mvmt_Rattle 6 and 13 and ZonauStringParticle 3 and 4 on the copy only. b11's run has no row |
| Zonau_Golem | Sensor 6-7 more in A | **still:** Sensor 6 and 7 owner only |
| Gloom-hands | tentacles' MiasmaGround 5-7 and Bone_Mvmt 4-5 more in B; the swarm's Vo_Attack_L 6 more in B | **still,** as listed (owner only) |
| Assassin_Rider | the rider's Vo_Damage_S 48 more in A | **copy more, read (2026-11-25): a real extra, not a census miscount.** The owner's 249 records on the rider are 120 draws and 122 put-aways of its bow (slot 3) and 5 effects or sounds, none Vo_Damage_S, so the census's 0 is right. A's copy took 87 Hit reactions ("T0" records: a Hit on it from neither this Link nor a post) and played Vo_Damage_S 64 times (48 past the count tolerance). The log names the source users: its own Yiga contraption's parts, SpObj_ControlStick_A_01 and AsbObj_Assassin_BaloonkeyPlate_01 (40 lines, coop_enemy_hitfx.c "a Hit on an enemy from source user"); B's owner took none. So in the copy's game the rider's vehicle parts strike it [inferred: they stand apart from where the owner's do; not read]. Also from this record: the owner's 240 bow draws and put-aways in 30 s, 2 made by the copy ("missing d3, p3"). Unowned: the Yiga vehicle carry (bug-list #6). **Read and built (coverage2, 2026-11-25, not run):** the owner's vehicle hangs in the air, held by its rider's own AI (Vehicle_Magic), and nothing holds the copy's: the carry drove its root only within 0.5 m and a put kept each body's fall speed, so it fell up to 15 m and was put back every 30 frames (members 10,488 m against 0 m), through the rider's copy. TOTK_COOP_EN_CARRY_HOLD drives it between puts and stills each put. The 240 draws and put-aways are the tour's own: its step 1 (verb 138) rewrote the rider's request each frame of its 2 s hold from 47284.03, the first of them; not a sync input |
| Keese, Keese_D | Keese Flap 48/25 apart, VoFlyWait 3 | **still:** Flap 48 and 25 owner only (Keese_D, under either owner). VoFlyWait 3 is on the copy (Keese) |
| Lynel_D | Vo_Roar_Move 9 more in A | **still:** 9 owner only |
| Giant_Bone_Night | the Stalnox bones' Land:Obj 6-7 more in A | **still, pose:** Land:Obj 6 and 7 owner only on four bones; Vo_Damage_S 5 owner only |
| Lizalfos (b2) | Vo_Jump, SknSmall/SknBig, Throw, the Guard's PlayPipe, an Aerocuda's flap | **still:** Vo_Damage_S 10 and Vo_Die 3 owner only (Lizalfos_Middle). Chemical_Electricity is 3 and 4 apart in both directions (not a miss). The rest are gone |
| Zonau_BlockMaster_D, _S (b17) | Cube_Attack_Pre 55 and 57 more in A; UFOShot_Block_Stanby 6 and UFO_Shot 4 more in B | **the tour's own (2026-11-25):** Cube_Attack_Pre 55 and 57 owner only fall in step 8's hold (verb 134), 59 and 57 in its 2 s, one a frame: the tour re-entered the action each frame (below); not a miss of the copy; the UFO shots 6 and 4 on the copy only |
| Golem_Little (b2) | (new by count) | RubHigh 5 and 6 on the copy only (information) |

The rejudged reports: coverage2's scratchpad, not kept; rerun `tools/coop/check.py <run>/A <run>/B` on any of them.

## The tour's own re-entry (coverage2, 2026-11-25)

Until 2026-11-25 a tour step's hold asked its verb with the force on every request, which re-entered the action each
frame, and its enter's effects and draws with it (coop_enemy_act.c en_test_verb_req; now the force goes only on the first
request and when the slot no longer runs the verb). A scan of every run here for one key at 25 a second or more inside a
step's hold, on the enemy (a one-off scan, not kept) found: the Yiga rider's bow 120 draws and
put-aways (Assassin_Rider), the Flux Constructs' Cube_Attack_Pre 57 and 59 (Zonau_BlockMaster), the Stal Bokoblins'
Roar_Blow_Allways 55 to 59 (Bokoblin_Bone, Bokoblin_Bone_D), the Gloom Spawn and the Depths bosses' WarpOut 76 to 118
(DungeonBoss_Underground, Gerudo_Underground, Goron_Underground) and the King Gleeok's Burst_Beam_*_Start 91 to 118
(gleeok1 to 4). The rows above that they explain are marked; the WarpOut and beam counts paired in both games and made
no row. A Link's own FallFlap in the Treant run is a Link's, not the tour's.

## The spawn tours' misses (moblin-builder, 2026-11-25; build/moves-sp1, moves-sp2)

Read in the records, the XLink data (tour reader: each key's trigger slot) and Ghidra; built, not run.
- **Vo_SmallDamage owner only on Bokoblins** (Bokoblin_D 10, Bokoblin_Archer 13, bystanders in Toby_S). Its
  triggers are on the Bokoblin user's RagdollReaction slot (HeadSmallDamage, HeadSmallDamage_WhileAttacking) and on
  Act Interrupt* actions. The owner's every one came from the slot's naming (main+0x288df0). A copy is not hit, its
  ragdoll never reacts, and nothing carried the slot. **Fixed:** coop_enemy_fx.c "A copy's RagdollReaction slot"
  (ENM_RAGXL 120, one message a change, at most one an enemy a frame), and a copy's own naming of the slot is refused
  (main+0x254d10), so a blow the copy shows in its own game does not voice twice. The same slot holds the Vo_Damage_S of the Lizalfos, the Yiga and the
  Constructs (追撃, 反応なし), so their damage voices should pair too.
- **Vo_MagicStart 662 more on a Yiga Blademaster's copy** (Zonau_Robot_S). The copy's own trigger pass (main+0x3916e0)
  fired its Act/BasicAttack frame-0 trigger every 2 to 3 frames through the owner's 4.4 s attack: the copy's Act record
  frame was written by the Act carry and by another writer in turn, and went back each time. **Fixed:** the carry
  stops moving a slot's frame once it finds one it did not write (coop_enemy_fx.c xl_frame_move; counted). The other
  writer is read as the copy's own XLink Act part (main+0x253998), not seen running.
- **Kohga's Vehicle_Appear_Car and Vehicle_Disappear_Car never on the copy**, under either owner. They come from an AI
  node that places its emit at a position or a matrix (calc main+0x25216a4), which the effect carry left out.
  **Fixed:** that node is hooked and stated with its place, and the copy's game puts its emit there by the node's own
  calls (ENM_FX at the MFxAt length).
- **Toby_S, stuck in Pre_Attack at clock 0 and the copy 6 m off:** the tour's own. The stuck 2 s is step 4's hold
  (verb 46, world 55.0 to 57.0 s), and the 6 m is step 5's (verb 106, 60.2 to 62.2 s). sp1 ran on the forcing that
  re-entered the action every frame (above).
- **The Depths Gleeok's Tongue** (every Depths run): Tongue sits on looping idle clips (AS[2] Wait and Fly_Hover at
  frames 15 and 116, AS[1] Attack_Tail). The counts are 107 against 127, most pairs within 0.1 s, and the extras are
  on both sides. Not a restart: 30 of the copy's 33 unpaired Tongues fell in Fly_Hover at its slot-0 clock 128 to 389,
  none under 128, in seconds when its slots were played, and twice with a catch-up that wrote the clock 3 units back
  (two Tongues each, the 15 and the 117). **Fixed** for every enemy's copy, in the frames its XLink users are given
  (coop_enemy_fx.c copy_as_make): a slot just played is given its frame once its animation has updated, and a frame
  that steps back mid-clip is held. The cause is in work-log.md, "AS frames that step back". The owner's 10 unpaired
  (7 in Fly_Hover at 117 to 415, 3 in another clip) are not explained.

## The field batch's effects and voices (moblin-builder, 2026-11-25; build/moves-r3)

Bokoblin_D (the new arena) and Bokoblin_Archer (its rows before step 24 only: its enemy died there; its four extras
fell at 90611 to 90629, step 24 began at 90702). The Gleeok's Tongue rows are the old Depths arena's own and left out.
Read in the records and Ghidra; built, self-test passed, not run.
- **HornAttackStart and Vo_HornAttack_Pre_01 again on every Bokoblin copy** (13 and 5 more on Bokoblin_D's two
  owners' copies, 4 on the Archer's), with PunchVoice (9), v_PreAttack_l_0 (3): all frame-0 triggers of AS[0] actions
  (HornAttackStart, NoWeaponAttack, JumpAttackStart), all from the copy's trigger pass (0x3916e0), never the owner's.
  Each fell in the frame the copy named the next action, 1.43 s after its paired naming: the owner's HornAttackStart
  ran 43 frames into HornAttack, and the copy's game made it again just before naming HornAttack. Its frame-3 and
  later triggers (pawing, Vo_HornAttack_Pre_02) did not come again, so the record was written the new clip's first
  frames (0 to 2) under the old action. No owner's step-back word was near (none told between 90169 and 90197), so
  copy_as_make did not let it through. The writer: the copy's own XLink update runs (its RagdollReaction part was
  refused 20000 times on B's copies [seen]), and its AS bridge main+0x253cb0 writes each AS[k] record (int) of the
  slot's frame whenever the slot's command is not new [read], so in the frames copy_as_make waits for a played slot it
  wrote the new clip's frames under the old name [guess: that this write is the one; the counts below say]. **Fixed**
  (coop_enemy_fx.c "A copy's own AS bridge"): the bridge runs, and the frames it writes on the records copy_as_make
  gives are put back, so those have one writer (TOTK_COOP_EN_ASBRIDGE=0 leaves them). The "given its AS slots" line
  counts the bridge's calls on copies, its watched runs, its frames put back and the records it named, and a
  read-back: a record's frame found other than the one given last (any other writer). If the bridge wrote every
  frame, copy_as_make's holds (the Gleeok's Tongue, ENM_ASBACK) never held before this, which the r3 Tongue extras (7
  and 5, with both in the build) fit; with it, watch for copies making fewer AS-trigger effects than their owners.
- **Moriblin** (the camp): Moriblin_Vo_Roar_Wait_Blow_Small (13 and 4 more) and Vo_AttackPre_Big (9 and 3) on the
  copies, AS[0] frame-0 and frame-2 triggers, the extras from the pass; at 91448.54 the copy's game made the Roar twice
  in two frames after its change of clip, its owner once [seen]. Read as the same cause [guess: not traced per frame].
- **Lizalfos**: void (game B under 58 fps), no rows. Lynel_D, Wizzrobe, Keese, LikeLike and Zombie were still running.
- **Chemical_Fire twice on the burning Bokoblin's copy** (3 burns): its owner's carried one (0x340ab8) and its own
  element's (0x18d823c) about 80 ms later. A copy's chemical emits are not refused, as its element reads their
  handle (coop_enemy_physfx.c). **Fixed** (coop_enemy_physfx.c "One chemical event"): the owner marks a chemical one,
  and the copy's game makes it only if its own element made none of that key within 300 ms; else it waits that long
  and makes it late. Counted on the "made on its copy" line.

## The behaviour proofs' voices (moblin-builder, 2026-11-25; survey's build/beh-p4-spear, beh-p4-unarmed-bokoblin)
The step judge's misses, read by who makes each key in the owner's game (the emit's caller and the SLink2 triggers).
The runs predate the AS bridge put-back and the chemical pairing (survey's exe 10c0fab75).
- **The Moblin's Wait_Blow / Suck roars** (Run, PickUp, Turn): every one fell in a scripted pause of the copy's
  game ("A's pause: A offers its enemies as its world stands"; the stand-in's "its world paused" line). A paused game's
  copies run their calc and no AS_update, about 1.75 s, so they show nothing then. Not a sync miss. **The judge** now
  leaves such spans out (check.py game_pauses), taken from the game's own pause state, not from its copies: a stalled
  copy sync holds the copies' AS_update counts just as a pause does (the lead's review). A frame record's "ps" is 1
  while that game's clock and Link have both stood 150 ms (coop_check.c coop_check_frame, coop_players.c
  coop_runs_for_ms: the co-op tick's test, no menu flag of the game's; the tour's Links stand, so it is the clock's
  stand). A record from before that field takes its log's "this Link is paused" to "this Link runs" lines, timed by
  the input script's PLUS before each (its "input: script frame N at MS ms: PLUS", MS on the clock lines' "world"
  seconds), about 2.5 s a pause. On moves-r4, beh-p4-spear and beh-p4-unarmed-bokoblin the step judge's lines are the
  same as with the copy-count test it replaces, but for one more key looked for (and shown) in moves-r4's step 10.
- **moves-r4/Moriblin's step 15 Eat (CampEat in A) is a real pause of B**: B's script pressed PLUS at 92642.77 and
  again at 92645.27 (its frames 8071 and 8221), its "this Link is paused" and "runs" lines between. B ran the Moriblin
  until it offered it at that pause ("offered (this game's world stands)"), A took it over by 92643.80, and A's step 15
  made its Eat and Wait_Suck keys as the owner at 92643.68 to 92645.16, all inside B's pause; B, a copy by then, made
  none of them until its Wait_Suck at 92645.33. Before the pause, with B the owner, A's copy made B's Eat and Wait_Suck
  about 0.08 s after B's. Not a miss.
- **v_Attack_l_a of a thrown Bokoblin** (seven throws): it is the XLink slot LiftableState's action Thrown at frame 5,
  not an AS trigger. The XLink update names that slot from the actor's own Liftable state, and a copy is thrown only in
  its owner's game, so its slot was never named Thrown. **Fixed** (coop_enemy_fx.c "A copy's LiftableState slot"):
  on a copy the slot is named by its owner's stated Liftable and counted as the game counts it. Every state is named,
  as the game names each; the slot's one action trigger in the ELink2 and SLink2 data is Thrown at frame 5
  (v_Attack_l_a; two SLink users have the slot, each with that one action and trigger, no ELink user has it), so no
  other state plays anything there, and no other sync makes v_Attack_l_a (the copies showed none before). The namings are
  counted by state on enemies run here and on copies (the "LiftableState slots named by state" line), for the next
  throw run to set the two games side by side. **Checked again (2026-11-26):** the record's seven Fall windows are all
  Thrown: each begins within a few lines of its owner's "its Liftable state 3 -> 6". The record (22:32 UTC) predates
  the fix (73fc6fe0e, 23:01 UTC), and no record since has a throw. In the later beh-e1b-insect1 and beh-e1c-shield-only
  records, both games' copies had their slot named OnGround once each, by their owners' state 0, and their frames
  counted on (4140 to 11072 in all), so the hook's return-address test passes on copies. A Thrown naming and its
  v_Attack_l_a on a copy are not yet seen. Both games count 0 namings on enemies run here: those enemies' states never
  changed in those runs, and their first naming may come before the enemy is marked as run here (not read).
- **HornAttack and Vo_AttackRotate** (twice): AS[0]/HornAttack at frame 0. Its owner plays HornAttack for 0.02 s
  between HornAttackStart and HornAttackRise; the copy's AS played it too, but its XLink users were given nothing
  while the slot waited for its update, and the slot held HornAttackRise when the wait ended. **Fixed** (coop_enemy_fx.c
  copy_as_make): the first new name a waiting slot held is given at 0 before the one it holds then.
- **Vo_SmallDamage at a throw's landing** (three times): 0.385 s into the landing clip, from the trigger pass; read as
  Act/InterruptThrownToOnGround at frame 11 (11 frames at 30 a second), which the Act carry (ENM_ACTXL) gives the copy.
  **Read and fixed (2026-11-25):** the copy's own XLink Act part (main+0x253998) wrote its idle AI action's frame over
  the carried one every frame. en_actpart_hook refused it only for a group of one slot, and the Bokoblins' have two
  ("its Act part has 2 slots: run"), so every carried Act frame of their copies was left to that writer (19 of B's 20
  "left to the game's own writer" lines in the record, Guard Juniors). A trigger at frame 0 still fired at the naming,
  but one at frame 11 waited on the copy's idle frame. The part names a slot past the first only on a user whose slot
  mask (+0x34, +0x38) has its bit, so a group whose other slots no user has is now refused as a one-slot group is.
  Not read: the Moriblin's six such lines in game A, whose one-slot part is refused (another writer).
- AttackNoWeapon in NoWeaponAttack: in a pause, as above.
- **The start voices at a hand-over** (survey's behaviour matrix, c669251f0: every missing window of the toured
  enemy's own picks began within 1 s of a change of owner; beh-e1b-one-hand Bokoblin [17] Vo_HornAttack_Pre_02 and
  pawing, beh-e1b-two-hand Moriblin [17] Roar_Wait_Blow_Small, beh-p4-unarmed-bokoblin PickUp [7]'s roars). Each
  hand-over was a paused offer ("offered (this game's world stands)"): the old owner gave the enemy up because its
  world stood, and it then sat in that pause, as the copy, through the new owner's window. Its copy ran its calc and
  no AS_update: 0 of 61 and 3 of 60 runs in the Bokoblin's two seconds (B 102790.6 to 102792.5), 0 of 60 and 4 of 60
  in the two-hand Moriblin's. The clip's triggers (Pre_02 at its frame 3 and later, pawing) wait on AS_update, so they
  could not fire. Pre_01 came from the Act part, which runs in the calc. The windows after the pause were shown.
  Not a sync miss. check.py's step judge already leaves out such keys (game_pauses, above): survey's check.txt files
  were written by an older check.py. The current one, rerun on the three records, says each of those windows is
  "not judged (game X paused while its owner made ...)" or shown on the keys left, and none at a hand-over is
  missing. **Not covered:** in these runs every hand-over of the toured enemy is a paused offer, so a hand-over
  between two running games, with the old owner's copy running, was not seen. The new owner's side is shown: its
  key lists hold the frame-0 voices. The misses still left in those reruns are other items: HornAttack and
  Vo_AttackRotate in HornAttackStart (one-hand step 170, p4 B steps 132 and 157; the p4 record was written
  before copy_as_make's fix above (73fc6fe0e), and whether the one-hand record's exe had it was not checked), Fall's v_Attack_l_a, Vo_SmallDamage (before 63561153e), and the far Guard Junior's Itchy voices (one-hand
  steps 86 and 90).
- **The Moriblin's roars in beh-e1c-shield-only** (survey's, at 655d806ad; the lead's two, 2026-11-26). Neither
  happened in a pause, and the copy's AS_update ran.
  - Step 16 (B): not a miss. The tour left B's window open across the hand-over at 105181.6, until B ran the
    Moriblin again at 105220, so the judge read 38 s of B's copy-side keys as its owner's. **Fixed** (e355a4656): the
    tour cuts a window at the change of owner, and check.py's step judge ends one at its game's first "another game's
    now" line. The same cut moves one-hand steps 86 and 90 (the Guard Junior's Itchy voices) off the missing list.
  - Step 32 (A): a real miss. The owner's Run (8d57e66a, a 26-frame loop, Suck_Small at its frame 9) reached clock 87.00
    in its last frame and roared; the copy's last frame of it was 86.99, and its XLink users never passed frame 9.
    **Fixed** (919d5c124, coop_enemy_fx.c "A command's last frames"): at a name change the old name's record is moved
    on to its owner's last stated clock first. Not seen in a run yet.
  - Open: at 105210.94 the copy made a Wait_Suck its owner did not, its Wait (0bd501c0) having run 0.5 past its
    owner's last clock 2.00. Wait's AS triggers are at 4 and 25, so it is not the AS record; Skl[0]/Wait at frame 3 is
    a guess, not read.
- **GrassTrackLoop "ended 2 s or more before its owner's"** (beh-live-one-hand, -two-hand and -bow, 2026-11-26): not
  an early stop. The owner ends a spell and restarts it 10 to 12 ms later. The copy's end of the old spell came about
  0.54 s after the owner's end, and paired by key it read as the new spell's end. Fixed in the checker: each end is
  paired with its own start by the event's generation (54dcfe600). The 0.54 s was real: the end was told at the
  owner's free, after its fade, and the copy then faded again. Now it is told at the owner's stop (0cda881cd).
- **The spear camp's Bokoblins 40 to 60 m from the copy's Link** (survey's beh-b1-spear and beh-b1-spear-move
  rejudged under the reach rule, main c11b718d8; the lead's ask, 2026-11-25). A ran the camp's Dark Bokoblin p01e28 and
  Juniors p5cb49, p8e74 and paced2 from 105854.6 to 105876.4, and B's copies showed 0 to 33 % of their effects.
  - What was missing: within 60 m of B's Link, only FootStep (main+0x32a5e8, the foot component). Every voice and AS
    key of theirs in reach was shown (the Dark 6 of 6, paced2 7 of 7). B's Link was 52 to 62 m off at those steps.
  - Why: the four copies were not LOD-held (the copy hold's reach was 40 m, let go past 45 m), and B's LOD manager ran
    them in the reduced body on 60 of 60 calc entries a second (actor+0x3fc 0x22901, 0x2e941). The game's own AS_update
    still ran 60 a second, so the voices came. The foot component's update did not run: its clock +0xa8 stood at
    6.638, its air time at 0, in every foot line of all four. Their drawn pose stood 1.6 to 2.6 m from their owners'
    through the same 13 to 16 s (check.txt drawn-pose), so a player saw it.
  - Across both records and both games, no copy within 45 m of its game's Link took the reduced body in any second.
    In B, from 50 m on, most did. B's owners took it in no second to 75 m of B's Link; A's owners in spear-move did in
    some seconds from 40 m (16 of 48 at 40 to 45 m).
  - spear-move steps 210 and 220 (p8e74's PickupAndThrowStone: dig2, v_jump, v_Throw, 63 to 67 m from B's Link): from
    106123.2 the copy was in the reduced body more than 40 m from both Links, so clip_drive stopped (AS_update 0 a
    second). Its owner's states also thinned past the 40 m send rule (gaps of 399 and 933 ms).
  - **Fixed** (coop_enemy.h EN_SEEN_M): one reach, 60 m (check.py's MISS_NEAR), let go past 65 m, for the owner's
    every-frame states, both LOD holds and clip_drive. Not run yet. The rerun's measure: B's copies in reach have the
    reduced body in 0 seconds, their foot clock moves, and FootStep is found at 95 % or more.
  - Open: spear-move step 66 (p8e74's WaitAtCamp Vo_Dance at 106098.23, from2 0x2890c0, 97 m from B's Link) fits
    neither cause: the copy's AS ran 60 a second. Not read.
- **Start triggers missing at a command played again after a one-frame command** (the lead's trigger-pass read,
  2026-11-26). The pass main+0x390670 and the naming main+0x288df0 were read; neither drops a trigger the copy's frames
  reach. The drops were in copy_as_make (coop_enemy_fx.c).
  - A, then B for one or two frames, then A again, on both games' slot 0: the Moblin's NoWeaponAttack_B, Run,
    NoWeaponAttack_B (beh-night-moriblin-spear-hit step 30: Moriblin_Vo_Attack and Moriblin_NoWeaponAttack, AS[0] at
    20 and 10); the Hinox's 7baf43ae, Move_Normal, 7baf43ae (moves-oneframe Giant, Vo_Run1 at 145676.65, Move_Normal's
    naming at 0); the Lizalfos' SideStep, Run, SideStep (beh-night-lizalfos-one-hand steps 24, 114 and 116: Vo_Jump at
    SideStep 2, Vo_PreAttack at Run 0). The copy showed B on its own slot each time, but both plays came while the slot
    waited for its update. The wait ended on A, the name given last, so B was dropped and A's new play was held as a step
    back (no word: the owner's name never stepped back). Now B is given at 0 and A named after it.
  - The Hinox's Vo_Run1 at 145722.21: Move_Normal is a 45-unit loop with Vo_Run1 at 0, made each lap from the pass. Its
    20th wrap came on its last frame (900.0) before the next command. The owner told the step back (ENM_ASBACK); the
    copy crossed it (900.36), but the next command was played in the same pre-calc, so the frame was never given
    ("no step back of its own" 1 in B). Now an unused word for the name the slot leaves (CRC and frame checked) gives
    that frame for one pre-calc before the new name.
  - The one-frame show (9d7c480e6) is reverted: the copy showed every one of these commands, and the show never fired.
    A command held only between two of the copy game's frames is still not shown; none has been seen.
  - The rerun's measure: those five steps' keys made on the copy; the AS line's "commands played again" and "step backs
    under a name the slot left" above 0; no new copy-only Vo_Run1, Vo_Jump or Moriblin_Vo_Attack.
- **The Lynel's copy clip "held or jumped" in 40 to 52 % of its frame steps** (beh-night-lynel-own-gear and
  -zonai-stone, 2026-11-26): the checker's, not a stutter. The Lynel's 7baf43ae is a standing clip: its owner holds it
  at clock 0.000 for 50 to 816 frames, and the copy holds it too, entered a frame or two late at 0.5 and run on to 1.0
  or 1.5 in its first two to six steps. Those few moves lifted the stretch's mean step over clip_uneven's floor, so
  every standing step after them counted as held, while the owner's stretch, all 0, was left out. Those stretches were
  the whole of it (584 of 1251 and 947 of 2363 copy steps in own-gear). Its moving clips' holds (6917315e, 0bd501c0)
  fall with its owner's own game's stands. A stretch that moves only in its first 8 steps and less than 0.05 units after
  them is now left out (tests/clip_uneven_test.py): both records judge 0.0 % for the copy both ways. Since the lead's
  review: a clock step under 0.01 (COPY_DRIFT) is a standing one in copy_frozen, so a stuck copy that drifts 0.001 to
  0.004 now and then against a running owner is still a freeze, the owner's step having to be over twice the copy's;
  clip_uneven holds a step under 0.01 or a fifth of the clip's own step, whichever is less, so a slow clip is no freeze
  and not held (planted tests). Not fixed: the
  copy's standing pose is 0.5 to 1.5 units into the clip against its owner's 0 (its run-on past the newest state); not
  measured as visible. Whether a Link was mounted is not in the frame rows read.
- **The Bokoblin copies' extra effects** (beh-night-bokoblin-one-hand-chase and -swap-nearer on main b07cbf071, 6 to 8 %
  "made the owner had not"): all of them FootStep (the checker's per-key counts: 59 against 70, 77 against 87, 46
  against 52, 41 against 47). Every Land a copy played, its owner's carried one, was followed 65 to 100 ms later by two
  FootSteps in one frame; the owners' own Lands never were. The foot component main+0x3291a0 sets +0x98 (its last
  step's clock) and +0xac to its clock only when its FootStep_Land emit gives back a live handle, and a foot steps only
  more than 2.0 past +0x98 [read]. A copy's own Land is refused (physfx), so its feet stepped at the touch-down. Fixed:
  the refusal writes both, as the live handle would (coop_enemy_physfx.c phx_foot_landed; TOTK_COOP_EN_TEST_SKIP=T off).
  Not run. Junior 5cb495b6's 83 % (run by A) is 5 of 6 keys: its one unpaired pawing, at 149460.69, came as A took
  it over from B (the hand-over to the nearer player at 149460); every pawing before it paired. Not read further.
- **Bokoblin_Guard_Junior's 2a396ed0 and 1979ee35 "not on the copy"** (chase step 72, swap-nearer step 238): the
  checker's. The bowman stood 46 m from the copy game's Link, past the frame line's 40 m (runtime/coop_check.c), and that
  game's rows of it stopped 21 ms before and 61 ms after its owner began the command, which the copy shows about 0.08 s
  later. A part its owner made under TOUR_LAG_S before the copy game's rows of that enemy stop is now cut as at the
  record's end, unless the copy showed it, and only when the copy game's once-a-second line taken after the stop (the
  first with no frame row of it between) places the copy more than the frame line's 40 m from that game's Links and
  within 3 m of its owner's place then (the owner's frame row, else its game's lines around that time). The line nearest
  the part's time cannot serve: one taken before the stop, rows still running, has the copy near by definition. Nor can
  the owner game's own Links: it writes rows only within 40 m of them, and the two Links are often far apart (a rule
  asking that read the step-72 case, copy 46 m from A's Link and owner by B's, missing). A copy lost, gone, thrown far
  from its owner, or back near reads missing (tests/step_cut_test.py, its made-up records holding only rows a real one
  can).
- **Vo_Dance and v_Search not on A's copies** (swap-nearer steps 53 and 55, a 41 s pick): the checker's. B's two
  Bokoblins danced at 149399.3 to 149400.5, 74 m from both Links, with no frame row of them in either game. A key its
  owner made only while the copy's game had no row of it within 0.5 s, that game's line nearest then (one with no row
  around it) placing the copy beyond 40 m at its owner's place, is no longer looked for (the same for a command begun or
  an attack armed), as the effects measure's near() does; one the copy made anyway still counts. A step whose only such
  keys were far is still judged on a command begun or an attack armed near (it was skipped whole before). Re-judged offline: chase 187 shown, 0 missing (1 before); swap 196
  shown, 0 missing (3 before); beh-night-lizalfos-one-hand unchanged (98, 3).
- **The Zonai constructs' laser, power and equip-build effects** (build/night-moves/Zonau_Robot step 1, Zonau_Golem
  steps 1 and 9). Three causes [read: the users' tables (scratchpad xl_find.py), the records' emits and roles]:
  Sensor and SearchFanLaserStart are the property trigger IsFanLaserOn, an actor-blackboard bool only the AI sets:
  now a bound key of both families (coop_enemy_copy.c bk_keys). ScraBuild_WaitEquipment is a held effect the
  equipment user's main+0x2ff1b0 makes by key while its thing in build waits, 6 of 6 by an owner: now carried
  (coop_enemy_physfx.c, as a Gloom hand's MiasmaGround). PowerStedy and ZonauPower_Steady are Mat[0]/StringLoop's
  frame-0 trigger: named in step (0.1 s), but the loop's wraps run on each game's own phase (1.8 s and about 10 s
  apart), the Mat slot's frame not carried. ENM_MATPH (coop_enemy_fx.c, "A copy's material animations") moves a copy's
  material-animation frame to its owner's phase at the time its copy is shown, once a loop is seen to close twice at
  the same length; off by default (TOTK_COOP_EN_MATPH=1) until a pair shows the float it writes steps and wraps as a
  frame. The record's "mph" carries each entry's id, frame, rate and loop in both games, and check.py mph_judged fails a
  copy over 0.3 s from its owner's phase (tests/mph_judge_test.py). Built, not run. The equip line's "(2)" and "(0)"
  are the in-hand state byte +0x4620 + slot (2 drawn, 4 put away), which holds only for a moment (enemy-sync.md).
  The night tour's Zonau_Robot_D (Senior and Middle_Lookout: SearchFanLaserLoop unshown in every spell, Sensor and
  SearchFanLaserStart never on the copy) ran main's exe, without the bound key. Senior and Middle_Lookout play
  Junior's ELink and SLink users (their packs hold only Enemy_Zonau_Robot_Junior's ELinkParam and SLinkParam, their
  ActorParam chain Senior or Middle_Lookout < Middle < Junior), whose three fan-laser keys (the ELink's Sensor, the SLink's
  SearchFanLaserStart and SearchFanLaserLoop) come only from property IsFanLaserOn, and bk_keys' "Enemy_Zonau_Robot"
  prefix takes all three. **Pass rule for the Zonau_Robot_D pair** (MATPH off): the step judge shows SearchFanLaserStart,
  SearchFanLaserLoop and Sensor on the copy in every step the owner made them, and the copy's log has the bound key
  line "IsFanLaserOn 0 -> 1, its owner's". Read, not judged: ZonauStringParticle (an ELink property on the distance to
  the camera, so possibly each game's own view) and ZonauPower_Steady (Mat[0]/StringLoop's phase, ENM_MATPH's ground).
  **ZonauStringParticle is each game's own** (the lead's item, 2026-11-26 night): the property pass (main+0x3921f8)
  makes it on entry into the camera-distance condition, and a copy's game makes it from its own camera: the 26 night
  Construct records had 100 starts by owners and 126 by copies at times of their own, the step judge reading it
  missing in 24 of 25. check.py now counts it with the common keys (CENSUS_COMMON), so the step judge and the
  per-enemy census leave it out. Not the MATPH id mismatch: that was ENM_MATPH pairing entries by place, where a
  copy's list can hold another entry first (beh-night-zonaurobot-shield-flame 193719.0: owner [589824, none], copy
  [393216, 589824]); copy_matph now pairs by id. Built, not run. The Captain's PowerStedy is a Mat wrap; its copy
  wrapped 1.85 s after the owner's in beh-night-zonaugolem-sword, with the ids in the same places and no loop known
  (loop 0 in every line). Why it was not moved is not read.
- **A copy made at a freed actor's address** (night-moves/Chuchu_Fire, the 22:23 rerun; the lead's item, 2026-11-27):
  B's copy of the Fire Chuchu was made at 159158aa8, where an insect's copy had been, and none of its owner's AS[0]
  naming keys came on it (FireAttack 0 of 8, VoNotice 0 of 7, Walk, JumpAttack), while its AppearLand came 33 times from
  the trigger pass. A's copy, at an address of its own, showed its owner's. A cell is found by the actor's address, and
  copy_as_make's records and last names (asp) and the Act part's (act_copy) were kept by address alone, so the insect's
  stood. Both are now kept by the actor's generation too (coop_enemy_fx.c). Built, not run. Other caches kept by address
  alone, not read for this: coop_enemy_act.c jp, coop_enemy_arm.c sw_open, coop_enemy_copy.c kc, pk_own, pk_took,
  coop_enemy_fx.c rag_copy, coop_enemy_pose.c bb_cell.
- **The Depths Electric Chuchu's command share** (6 records): its owner's slot 0 read no command for 11 to 45 s before its
  Appear while its copy played Wait (Moriblin_Bone_D: B's owner 15 s at view 1; Assassin_Rider: A's owner 18 s drawn, view
  3). The copy's slot 0 is never emptied, "A copy's clip past its owner's empty slot 0" above; It is
  since 2026-11-30 (slots_apply, "An owner's empty slot 0"). Its Hit_Additional (2 records) is made by code after a hit, 2 of 3 by a Beamos's beam
  (SpObj_Beamos_A_01) in the owner's game, a world object's hit the copy is not given.
- **A command played again after a frame of another** (the lead's Stalnox item, 2026-11-27; night-moves Giant_Bone step 7,
  parts' rib-arm2 steps 3, 5, 7, 14): the Stalnox body's second throw in a row (ThrowLiftedObject, 6203d5e4 for one frame,
  ThrowLiftedObject from 0) made none of its six trigger-pass keys on the copy, though its slot followed both commands.
  The copy's users never saw the frame between, so the replay read as a step back under one name and was held at the first
  throw's last frame. Over the night's 127 records such replays kept 68 % of their owners' trigger-pass keys on the copy
  against 95 % for other plays (horses out): the Stalnox 4 of 50, Golem 1 of 10, Lizalfos_Guard 1 of 10, Armor_Dark
  Bokoblin 16 of 61, Horablin 34 to 14; the Bone Bokoblins' combo replays were whole (182 of 184). copy_as_make now takes
  a step back to a play's start after a play slots_apply made on that slot (EnCell as_nplay) as a new play: the record
  ended and named again at 0. The previous-action Act word (f1784a9d7) gives the copy the frame between, and three pairs
  with it were whole; what still missed is the same throw played again from its start with nothing between
  (giantbone-asb2, owner A's ThrowLiftedObject 149.5 to 0.0 at 2727: no step-back word, 0 of 6 keys on the copy). Such a
  play, its owner's clock falling to AS_FROM_START or under, counts in as_nplay too; a fall that ends far from the start
  (a cross-fade's, 146.3 to 126.0 there) does not. Built, not run.
- **A command of a frame** (giantbone-replay3 8 of 20, asb2 2 of 22, replay1, night-moves step 8): the Stalnox owner's
  slot 0 passes through 6203d5e4 for one frame between commands, and its copy's slot ran the old command into the new.
  Lost two ways: the copy's latest-only read of the states (replay3's copy kept 53 of the 61 a second its owner sent,
  short in all 232 seconds; hold1 on the same exe 60, so the run's, not the exe's), and pass 2's pick of the newest
  state at or before T (asb2's two misses came in seconds with nothing lost). The owner now carries a slot-0 command of
  2 frames or less for 6 frames after it (EnState pcmd0 with a change count, net version 55), and a copy that missed it
  plays it for a frame first. Built, not run.
- **The Stalnox's carried part pops 0.5 m for one frame on the copy** (parts, 2026-11-27; the "stutter over 1.5x" of rib-arm2,
  giantbone-replay1 and four more): **parked, writer not named**, after six Giant_Bone pairs with the grab test log
  (TOTK_COOP_TEST_GRABLOG=1, coop_enemy_copy.c grab_sample; claude/rib-arm-fix). The pops, each one frame on a copy part
  only, the owner's smooth:
  - grab-pop1: six, 0.49 to 0.64 m up or down and back, 1.25 to 1.4 s after a prepare (A's copy Rib 58756864 at frame 3362).
  - grab-pop2: A's copy Rib 58756864, frame 3435, +0.63 m.
  - grab-pop3: A's copy Rib, frame 3421, +0.508 m (B's at 18225 fell outside every window).
  - grab-pop4: A's copy Rib f8cde686, frame 5018, +0.511 m.
  - grab-pop5: B's copy Rib a8a1a775, frame 5591, +0.503 m.
  - grab-pop6: B's copy Rib, frame 5647, +0.513 m, and B's copy Chin, 5951, +0.62 m (A's Chin at 5551, -0.50 m, is
    another pattern, outside a carry start).

  The signature: the pop is on the carry's first frame, and on the frame the copy Stalnox's turn first changes after
  standing still (grab-pop2 to 6; grab-pop1 one frame before it). Its quaternion steps about 1°, its place stays. The
  owner turns in the same single step with no pop. On every carry, owner and copy alike, the Stalnox's slot 0 goes
  Pickup* > BattleTurn for one frame > ThrowLiftedObject. The copy's BattleTurn clock is often 0.49 to 0.50 against the
  owner's 0.000, but most copy BattleTurns do not pop (grab-pop6: A 3429, B 4208, B 18578 at 0.5, no pop).

  Each pop is our put of the frame before plus about 0.5 m in y alone, written after our put and before the next
  pre-calc. Our next put brings it back. Ruled out by the log:
  - our put: the part's main body stays exactly at our put, static (type 0), every frame, the pop frame too. Only the
    actor's matrix moves;
  - the attach's local matrix: C+0x40..+0x6c is the same every frame (translation 0.5, 0.1, -0.1), and C stays linked
    to the copy Stalnox's Weapon_R, bones 0/37;
  - the holder's root: its actor's place, the model's world matrix model+0x1f8, bone 0's final and our forced matrix
    (COOP_FORCE_MATRIX) are equal and do not step (grab-pop6);
  - our pose stream: the copy Stalnox has no pose-stream put (grab-pop5), so its own animation poses it;
  - the hand from bone 0 at the part's pre-calc: steady, no 0.5 m step (grab-pop5).

  Left: the hand bone's place at the attach's own time within the frame, after that frame's pose is computed, is not
  sampled. A [guess]: the copy's one-frame BattleTurn, or its blend in at the turn's frame, poses the hand 0.5 m off for
  the pass the attach reads.

  Also noted: a copy part's body is made static (type 0, en_copy_precalc's body_static) while its owner's is dynamic (type
  2), and the owner's actor sits 0.1 to 0.15 m off its body. Not tied to the pop.

  The root frame at each prepare (lying, then the shooter's root, then the hand, one frame) is the engine's own, shown by
  both games' parts (grab-pop3), not a miss. The held-teleport skip that stopped our put matching it is dropped
  (363cd21e3).
- **The Fire Chuchu's Chemical_Fire** (chuchu-fire-fix1, chuchufire-gen1: owner 10, copy 6): made by its fire element's
  state setter (main+0x18d81d0, the state's name from main+0x3626b00: Chemical_FireStart, Chemical_Fire, ...) as the
  element lights, and carried by physfx (PHX_CHEM), where a carried chemical one waits 300 ms for the copy's own. Five of
  the owner's were a wet Chuchu lighting for one frame (coop_elem "normal -> burning (mine)" and back 16 ms later), so
  their ends came while they waited and they were dropped: the copy game's "5 ended while waiting dropped". Now made after
  the wait and stopped after the owner's own length, as an effect only: the copy's element is not lit (the lead's word:
  a one-frame burn must not touch the other game's Link). A first try that latched the burn into coop_elem's rounds
  (7865a88fb) was reverted on review. Built, not run.
- **The Soldier Construct's Run** is an SLink action trigger (Act/Run, Walk, Turn, WalkBackwards and Skl[0], frame 0), not
  the camera: in the four behaviour records 88 to 94 % of its owners' starts pair with its copy's. In
  night-moves/Zonau_Robot_Lookout_S the owner's AS went 13f2879a then 5fbc7c88 every 0.78 s and made Run each time (18
  from 175592 to 175605.5); the copy followed the commands but made 4. The cause [read: the emits and coop_enemy_fx.c]: each cycle's Run is the
  naming of Act Turn (from main+0x2890c0, where the attack loop's own keys come from the trigger pass on both games),
  and the AI holds Turn for 1 to 2 frames; ENM_ACTXL is latest-only and the copy looks every 6 frames, so the next
  action's word had overwritten Turn's in about 4 looks of 6. The word now carries the action before the current one,
  and a copy that has not named it gives it first (MActXl's pserial, pframe, paction; a new key). Built, not run.
- **A copy's clip past its owner's empty slot 0** (checks builder's overrun list, build/night-moves): in all five
  records the owner's own slot 0 went to no command (00000000) for 2.0 s (Lizalfos_PopUp 3.0 s) and the copy left the
  old clip 0.09 s after its owner's next command: Bokoblin_Bone cc19f413 (B none 150850.40 to 150852.40, A's copy on
  StalSleep to 416.5 until 150852.49), Moriblin_Bone, Chuchu_Fire, Lizalfos_D (the same command again after the gap)
  and Lizalfos_PopUp [read: the records' "f" rows, scratchpad cmdtrace.py]. No timeout: slots_apply skips a stated
  empty command on slot 0 (coop_enemy_copy.c, "slot 0 always plays the body's command"; the partial-slot removal
  main+0x2934934 was read for slots 1 and up only), so the copy's clock runs on past the clip's end. Not read yet: what
  empties the owner's slot 0 (main+0xb00abc's three callers, slot_empty_say's comment), whether the copy's pose differs
  while it runs on (a one-shot past its end may hold its last frame), and Chuchu_Ice's 500 ms late loop restart, a
  separate path. No fix yet.
  Player-visible where the clip moves [read: the once-a-second lines' "bn", scratchpad posetrace.py]: the owner's
  body holds still while its slot 0 is empty (Lizalfos_PopUp's bones moved 0.005 m in 3 s), and a copy runs on.
  Lizalfos_PopUp's copy ran Run, a loop, in place for 3 s (its bones 0.2 to 1.5 m a second); Lizalfos_D's copy ended
  0.5 to 1.0 m from its owner's pose; Bokoblin_Bone's StalSleep is a still pose, the same in both games (0.02 m).
  Who empties an enemy owner's slot 0 is not read. Only main+0xb00abc writes a slot's command "" (the horse copies'
  reading, research animals/quadruped-slot-reader.md 00 and 7): its slot stop main+0xb008e8, the AS-set switch
  main+0x2934d00, and the reset main+0x9dcc50. Of b008e8's callers, the AS-play action node at 0xef60ec stops its own
  slot when it leaves (IsUndoOnLeave), which fits an AI node that plays a command and is left for one that plays none
  (an attack, 2 s without a command, the attack again) [guess, not read]. A copy could stop its slot 0 where its owner
  states it empty twice running, through the stop the slots 1 and up already use; untested on slot 0, so behind a
  default-off switch.
- **The burrowers' slot freezes** (Molduga, Frox): a copy's carried XLink slot yielded to a user frame its game had
  named long before and left (main+0x288df0 clears a record's action, +0x30, when no action matches, and keeps its
  frame), so the slot stood 500 to 1000 times a record. xl_frame_ok now reads only the records that hold an action
  (coop_enemy_fx.c). A young Frox's JumpTurn AS[0] reads as the same case. Built, not run.
- **The Lynel's Roar from its AI** (build/night-moves/Lynel, Lynel_D): the node ExecuteGenericEmitEffectInputActorUpdateMtx
  emits its key on enter (main+0x231eec8), moves the effect's matrix each update (main+0x231ef48) and stops it on leave
  (main+0x231ef98) [ghidra: the class's four virtuals after the input binding main+0x231efd0], so once per node run,
  never each frame. Only two graphs hold it [read: every enemy pack's and loose AI graph, scratchpad emit_users.py]:
  the Lynel's SpecialAttack03 (Roar; its AS[0]/RoarStart trigger makes another Roar, each game's own) and the
  Aerocuda's (Toby_Junior_Sky) tornado attack (Wind, which no trigger makes). Carried now (coop_enemy_physfx.c
  PHX_EMIT_NODE), so a copy shows each once: the trigger's its own, the node's its owner's. Built, not run.

## Not judged, and why
- Hand play (tester): Chuchu (void twice), Chuchu_Ice, Kohga (never showed from 12-15 m), Chuchu_Fire, CaveMaster_S,
  Keese_S, Bokoblin_Archer, Zonau_Robot_Lookout_S, Rito_Underground, Toby_D, Zonau_Robot_S (no ready stand),
  Mogurudo_Baby, Chuchu_S, Toby_S, Bokoblin_D, Moriblin_Bone_D, Zombie_Boss_D (an enemy at every rest).
- Void once, not rerun under the tester's rule: Keese_D (a real slide down a 114 m slope; a flat stand found).
- The newly reachable families (2026-11-25, main 321b40ce's exe, one run each, build/moves-b17-*): the two Flux
  Constructs ran with their 8 moves (the root Zonau_BlockMaster, 21a13bf1) and were judged, rows above; 2 and 3 of 12
  steps rewrote in each. Chuchu, Chuchu_Ice and Chuchu_Fire, with the wake put (survey.ps1 -WakeA), were void (place):
  the runner's place guard read the put back to the stand at 34 s as the wake travel's miss, its log line read after the
  record line, and stopped each run before the tour (fixed in run_pair.ps1, 4b4a66cc: a miss stops a run only when the
  next second still has it). So whether the wake reaches a hidden enemy is still not known. Chuchu_S and Keese_S had no
  recorded floor under a stand: not run. All five go to the hand play, under the one-run rule.
- Skipped: Drake_Mix, Drake_Mix_S (the Gleeok, by hand), Treant_D (moblin-builder's act-treant), the animal places.
- Dropped reruns on main aaebc1e6 (the tester's rule): LikeLike, Wizzrobe_S, Zonau_Robot.
