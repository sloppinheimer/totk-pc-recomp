# Move tour findings, 2026-11-25

Every finding of the move tour ([move-tour.md](move-tour.md)) by family, with an owner guess: the survey builder's list
of 2026-11-25 05:00, routed by the lead the same morning. A builder who fixes or rules out a row says so here.

Runs: build/moves-* in the step2-refusals worktree (b3 to b15 tonight; four1, b1, b2, lynel2, gleeok3/4, fort3,
moriblin3 earlier). Each family's own check.txt has the full lines. Tours b3 to b7 ran on the exe of 2026-11-24 17:11
(no Act carry, no copy-shot refusal); b8 to b15 on main dd61694d. The Act carry and the copy-shot refusal were never
in any tour, and the reruns on main aaebc1e6 were dropped by the tester's rule. Left out everywhere: the Links' own
gear and Purification waves, the start area's fire fruit and its fields, footsteps, drag and ragdoll physics effects
(already routed to pose-pack).

Owner guesses: net = net-builder (shots, pooled projectiles); parts = parts-builder (parts, armour, made-twice
objects); moblin = moblin-builder (enemy effects and voices, the Act slot); pose = pose-pack (physics effects);
animal = animal-builder; cov2 = coverage2 (the count-based recheck first); ? = not placed.

## Pooled shots and wakes (uses / shots)
| family | finding | owner |
| --- | --- | --- |
| Lizalfos (b2) | Lizalfos_IceBall woken 5 and ExpandIceField 6 in B only; NormalArrow 15 in B unmatched | net |
| Chuchu_D | Ice Lizalfos ExpandIceField shot 3 in B only | net |
| Wizzrobe | ThunderRodLv1Thunder woken 6 A / 2 B unmatched | net (copy-shot refusal) |
| Wizzrobe_S | ThunderRodLv1Thunder woken 15/12 and shot 5/5 unmatched | net (copy-shot refusal) |
| Zonau_Robot | NormalArrow woken 99 A / 3 B unmatched (49 paired); BeamosBeam 1 in B only | net |
| Zonau_Robot_D | Rock_Weapon shot 5 and woken 4 in A only | net |
| Golem_Fort_D | NormalArrow woken 17/17 unmatched (81 paired), the cliff Bokoblins' | net |
| Moriblin (moriblin3) | NormalArrow woken 2/9 unmatched (67 paired) | net |
| Lynel_D | NormalArrow woken 1 in A only | net |
| Keese_D (void run) | a Chuchu's shot (3893906e) shot 1, replayed 0; NormalArrow 2/3 unmatched | net |
| Gloom, Gloom-hands | GanondorfArrow woken 1 B only / 7 A only | net |
| Gerudo_Underground | DungeonBoss_Gerudo_Beam woken 5 in A only (38 paired) | net |
| DungeonBoss_Underground | Mucktorok SharkFin bullets woken 1/2, Shark 0/1 unmatched | moblin (sub-shot carry) |
| Golem_D | Talus arm shots 3 against 2 replayed (two keys); arm wakes 10 in A only, 2 in B only | parts |
| Golem_Fort_D | Talus arm wakes 2 in A only | parts |
| Giant_Bone | Enemy_Giant_Bone_Rib woken 2 in A only (its shooter the Stalnox) | parts (routed) |
| Bokoblin_Bone_D | Stal Bokoblin heads woken 23 in B only; Rock_Weapon shot 6/6 and woken 4/4, none paired | parts (heads), net (rocks) |

## Made in one game (census)
| family | finding | owner |
| --- | --- | --- |
| Zombie, Wizzrobe_S | shock-fruit fields (ExpandFruitElectricWaterField, ExpandFruitElectricField) 55/54 and 35/33 made in B only, no enemy within 30 m | net (arrow fruit, as the Boss camp's) |
| Zombie_Boss | ExpandFruitElectricWaterField 4 and ExpandItemEnemyElectricField 4 in B only, by an Electric Keese | net |
| Lizalfos (b2) | ElectricalFruit 32 A / 4 B unpaired | net |
| Treant | ThunderRodLv1Thunder made 24 in B only (a Wizzrobe Senior near) | net |
| Wizzrobe_S | ExpandThunderRodBallElectricWaterField 5 in A only | net |
| LikeLike_S | LightningStrike 2 in B only (sky) | cov2 (routed) |
| Gloom | MiasmaTentacle 10 in A only; EnemyShockWave and PhantomGanon_Miasma_Sphere 2 in A only | moblin (routed) |
| Gloom-hands | MiasmaTentacle 5/5, ShockWave 1/1, Miasma_Sphere 1/1 unpaired; Item_Material_11 3 in A only | moblin |
| Giant_Bone | a Rib made 1 in B only | parts (routed) |
| Giant_D | Stal Bokoblin 2/1 and a head 1/0 unpaired; GiantGreave_Iron_L 1/1 | parts |
| Bokoblin_Bone_D | Stal horses (GameRomHorseBone_AllDay) 3/2 unpaired; a Stal head 1 in A only | animal (horse), parts (head) |
| Zombie_D | Gibdos (Enemy_Zombie_Junior) 1/3 and a Moth Gibdo 1/1 unpaired; Confusion_Effect 2/2 | ? (spawn sync) |
| Toby | a Chuchu and its water field 2/1 unpaired | ? (spawn sync) |
| LikeLike_D | LikeLikeRock 1/2 unpaired | moblin |
| Horablin | LikeLikeRock 10 in A only (another place's) | moblin |
| Hinox (four1) | stone-throw effects owner only | moblin |
| Moriblin (moriblin3) | BarrelBomb2 4 and a crate 2 in A only; v_lifted on four Bokoblins in the copy game only | parts (barrels), moblin (lift, routed) |
| Lizalfos_PopUp | the Yiga's AttackGrave and WindCutter (four kinds) 2 each in A only, no enemy within 30 m | moblin |
| Zonau_BlockMaster_S | Block 1/2 and CoreBlock 1/1 unpaired; EnemyShockWave_DetectHit 1 in B only | parts |
| Octarock, Toby, Moriblin | an Octorok and its bullet/grass made in one game, 100 m off (another place's spawn) | ? (spawn sync) |
| several | trees cut (Obj_Tree*_Stump/Trunk) and Zonai shutters (DgnObj_Zonau_Shutter_A_04) in one game | parts |
| Zonau_BlockMaster_D (b17) | the Flux Construct's blocks (Zonau_BlockMaster_Block_Middle) 5 made in B only (52 paired) | parts |
| Zonau_BlockMaster_S (b17) | its blocks (Block_Senior) 26 made in A only (56 paired) | parts |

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
| Zonau_BlockMaster_D, _S (b17) | Cube_Attack_Pre 55 and 57 more in A; UFOShot_Block_Stanby 6 and UFO_Shot 4 more in B | moblin |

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
