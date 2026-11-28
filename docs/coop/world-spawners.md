# World spawners: what the game makes on its own, and what our sync covers

Started 2026-11-28 (survey builder). This is a read only: no game was run and nothing was built. It was asked after the
sky blocks of the tester's play of 2026-11-28 fell in each game on its own ([sky-drops.md](sky-drops.md) on
claude/net-sim-6c0199). Each fact is marked [read] or [inferred]. "Not read" means nobody here has looked.

## How the list was made

- The scene managers: the name table at main+0x36d9688 to main+0x36d99cb in the exe (about 60 `*Mgr` names) [read].
  Their parameter files are in the romfs under `Scene/Component/*MgrParam` and `Game/*MgrParam` [read: the romfs index,
  build/extracted/v143/romfs/index.json].
- The actor packs under `Pack/Actor` whose names suggest something that appears or falls by itself [read: the same
  index].
- The world manager's parameter block, built by main+0xeed194. It names the actor parameters of `LightningStrike` and
  `FldObj_ShootingStar`, beside its weather, sky and Blood Moon palettes [read]. So the world manager makes both
  [inferred].
- Our side: a search of `runtime/coop_*.c` for each name and kind. The entries below cite the files that were found.

## The spawners

| Spawner (maker, address) | What it makes | Trigger | Per game, around its own Link? | Our sync |
| --- | --- | --- | --- | --- |
| JunkBoxMgr, update main+0xd58560 | Obj_SkyFallenBox_A_01 to _03, mossy blocks from 600 m up | Its own timer (Often 45 s to Rarely 240 s), about 150 m from the Link | Yes [read] | **Being fixed**: sky-drops.md, `TOTK_COOP_SKY_SYNC`, on claude/net-sim-6c0199, not on main yet |
| World manager (params main+0xeed194), the node `ExecuteShootingStar` (registered at main+0x245572c) | FldObj_ShootingStar, the falling star that leaves a Star Fragment (Item_Ore_J) | Night, clear sky [inferred]; the game-data flag `IsDisableShootingStar` (read by main+0x21a91c8) turns it off [read] | Yes [inferred]: the world manager runs in each game | **Not found.** No mention of ShootingStar or Item_Ore_J in runtime/ or docs/coop |
| World manager's thunder manager ([[[main+0x395dc20]]+0xd0]+0x228), strike main+0x21c43b4 | LightningStrike, the bolt in a thunderstorm and at metal gear | The weather (storm) and the Link's gear | Yes [read: coop_elem.c] | **Covered**: coop_elem.c "lightning" tells each strike to the others, and a shown strike's blast is inert. The weather and time of day are the host's (coop_players.c "Weather"). Open: each game's thunder manager still rolls its own storm strikes, so two players together may see twice the strikes [inferred, not read] |
| AutoPlacementMgr, the sequence auto-placement (push main+0xa80f28, executor main+0x5399d0) | The ambient enemies, animals and items of the ecosystem tables: wolves, night Stalkoblins, materials, weapons | The area's records, around the manager's tracked place (the Link), by time of day and the ecosystem tables | Yes [read: coop_enemy_fx.c "One roll"] | **Covered for enemies and items**: one roll (coop_enemy_fx.c, docs/coop/one-roll.md). The lower-id player's game rolls; enemies go by the spawn sync (coop_spawn_sync.c), items by the object mirror (coop_enemy_loot.c). **Not covered: birds, fish and insects.** The one roll says they "have no channel and stay each game's own" (coop_enemy_fx.c roll_kind) |
| SkyGull (Scene/Component/SkyGullMgrParam, MainField) | Animal_SkyGull_A and Animal_SkyGull_Swarm, the sky island gulls | The sky area [inferred] | Yes [inferred] | **Not found**: no SkyGull in runtime/. A bird, so not in the one roll either |
| Fairies (Animal_Insect_Fairy) | Fairies at springs and in the field | The ecosystem tables (an insect class) [inferred] | Yes [inferred] | **Not covered** as an insect (above). coop_players.c and coop_enemy_rel.c name fairies only for other uses |
| RupeeRabbitMgr (the scene table) | Animal_RupeeRabbit_A, the rare rabbit that drops rupees | Not read | Yes [inferred] | **Not found** for the manager. coop_mount.c knows the animal's gait only; whether its make goes through the auto placement's one roll is not read |
| LightBallBudMgr (the scene table; `SeqOneShotLightBallBudMgrRequestCreateNeighborBuds`) | The Depths' Brightbloom buds that sprout beside a lit one [inferred from the name] | A bloom lit near it [inferred] | Yes [inferred] | **Not found**: no LightBallBud in runtime/ |
| TravelerMgr (game::traveler::TravelerMgr) | The wandering travellers and merchants on the roads [inferred from the name] | Each game's own schedule [inferred] | Yes [inferred] | **Not found**: there is no NPC sync in runtime/ |
| WildHorseMgr, `ExecuteWildHorseCreate` (herd make main+0xd7ff68) | A wild horse herd | The herd's tag area | Yes [read: coop_mount.c FN_HERD] | **Code exists**: coop_mount.c hooks the herd make. Its coverage was not read here |
| HiddenKorokMgr | The hidden Koroks (pops, races, carried Koroks) | Their puzzles | Yes [inferred] | **Code exists**: coop_korok.c, coop_story.c |
| DragonMgr | The four dragons' flight and parts | Its own paths | One world path [read: docs/coop/dragons.md] | **Covered**: coop_dragon.c, dragons.md |
| The Blood Moon (`OneShotStartBloodyMoonEventWorldMgr`) | The world reset: defeated enemies made again | The time (a full moon at midnight) | Yes | **Covered**: ENM_MOON, coop_enemy.c and coop_dragon.c |
| Run-time enemy makers: a night's Stalkoblins, Gloom Spawn hands (MiasmaSwarm), Bubbulfrogs (CaveMaster), Wizzrobe summons, Yiga ambushes (Assassin), the `*_Ambush` Guard Bokoblins | Enemies with no place in the map | Each maker's own trigger | Yes | **Covered**: the spawn sync (coop_spawn_sync.c) announces any enemy made at run time, and the enemy sync gives it one owner (enemy-sync.md). The Yiga disguises: coop_disguise.c |
| DropMgr | An enemy's or an object's drops | A death or a break | Yes | **Covered**: coop_enemy_loot.c, drops-and-handover-effects.md |
| HorablinMgr (`QueryHorablinMgrCalcSafeJumpOffPos`, `IsAssignedPathInRange`) | Nothing new: the Horriblins' ceiling paths and jump-off places [inferred from its queries] | - | - | Not a spawner [inferred] |
| LimiterActorCountMgr | Nothing: it caps how many of a kind live at once [inferred from the name] | - | Yes | Not a spawner. Each game's cap may cut differently (open question 4) |
| Death Mountain eruptions | Not found: no eruption, meteor or fireball maker by name in the scene table, the world manager's block or the packs. The `DgnObj_Fire_Debris_*` packs are the Fire Temple's placed debris [inferred] | - | - | Not found on either side |

The other scene managers in the table are loaders, culling, saving, the camera, the UI or physics bodies, not
spawners [inferred from their names]: BancLoadMgr, AreaCullingMgr, SystemCullingMgr, AutoSaveMgr, NavMeshMgr,
StaticCompoundBodyMgr, TeraRigidBodyMgr, ScopeMgr, SensorMgr, CaveMarkerMgr, LocationMgr, TimerMgr, WarpMgr,
FootprintMgr, EnergyGaugeMgr, GameSafetyMgr, LowGravityMgr, ShooterMgr, RouteRailMgr, TrolleyRailMgr, CraftSignboardMgr,
LavaSolidMgr, DestructibleMgr, ColorVariationChangeMgr, EnemyGameSpecialInfoMgr, BattleTipsGolemMgr, CompanionMgr,
ChallengeFollowerMgr, OwnedHorseMgr, ResidentActorMgr, LargeDungeonMapMgr, AmiiboMgr, LaunchParameterMgr,
RelocateObstacleMgr, CompoundNavMeshObjectMgr, LoadProgressMgr, LoadingPauseMgr, BakeLoadMgr, PlayingInfoMgr.
AmiiboMgr does make the Amiibo drops, but only on a player's scan.

## The uncovered ones, ranked

By how often two players would see the mismatch, and how much it matters to them:

1. **Shooting stars.** Each game drops its own star at night, about once a night in clear weather [inferred, the rate
   is not read]. The one who sees it chases a Star Fragment, a rare item for upgrades, that the other player's world
   doesn't have. It is seen every clear night, and it's the tester's own guess. The fix is the sky blocks' shape: one
   game rolls, and the others get its star and its fragment by the object mirror.
2. **Birds, fish and insects, fairies among them.** Two different flocks, fish and fairies at the same pond. It is seen
   all the time. It matters little, except for fairies: a fairy caught in one game is not caught in the other, and one
   is a revive. The one roll leaves them out by design ("no channel").
3. **Rupee rabbits.** Rare and worth rupees: one player sees a rabbit the other can't catch. Whether their make goes
   through the one roll is the first read.
4. **Wandering travellers and merchants.** Seen on every road. One player talks to or trades with a merchant the other
   doesn't see. The trade itself is each game's own anyway. It needs an NPC sync, which does not exist.
5. **Brightbloom buds in the Depths.** If the bud sprouting is a world make (not read), one player's lit area grows buds
   the other doesn't have. The lights matter in the Depths' darkness.

Next after those: the Sky Gulls (seen on every sky island, harmless), and a storm's lightning, which is covered but
maybe doubled (open question 1).

## Open questions (each needs a run or a deeper read)

1. Does each game's thunder manager still roll its own storm strikes while both show the host's weather, so that each
   game shows both games' strikes? coop_elem.c tells every strike of a game's own, the weather's too, and holds none
   that I found.
2. What makes FldObj_ShootingStar: which AINB holds `ExecuteShootingStar`, at what time and rate, and does the fragment
   come from the star actor or from a separate create? The node's calc is not read; it is registered at main+0x245572c.
3. Is a rupee rabbit made by the auto placement, so that the one roll already holds it? Is a Brightbloom bud a world
   make or a placed actor switched on?
4. Does LimiterActorCountMgr cut kinds differently in two games with different actor counts, so that a copy is cut in
   one game only?
5. Death Mountain: is there any run-time maker of falling rocks or fireballs? None was found by name.
