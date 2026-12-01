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
| World manager's thunder manager ([[[main+0x395dc20]]+0xd0]+0x228), strike main+0x21c43b4 | LightningStrike, the bolt in a thunderstorm and at metal gear | The weather (storm) and the Link's gear | Yes [read: coop_elem.c] | **Covered**: coop_elem.c "lightning" tells each strike to the others, and a shown strike's blast is inert. The weather and time of day are the host's (coop_players.c "Weather"). **Doubled**: each game's thunder manager still rolls its own storm, and each game shows both rolls ("Storm lightning strikes twice" below) [read] |
| AutoPlacementMgr, the sequence auto-placement (push main+0xa80f28, executor main+0x5399d0) | The ambient enemies, animals and items of the ecosystem tables: wolves, night Stalkoblins, materials, weapons | The area's records, around the manager's tracked place (the Link), by time of day and the ecosystem tables | Yes [read: coop_enemy_fx.c "One roll"] | **Covered for enemies, animals and items**: one roll (coop_enemy_fx.c, docs/coop/one-roll.md). The lower-id player's game rolls; enemies go by the spawn sync (coop_spawn_sync.c), items by the object mirror (coop_enemy_loot.c). Birds, fish and insects are animals of the sync since 2026-11-25 (coop_mount.c small_animals) and go with them; fairies and sky gulls are not in that list |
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
2. **Fairies and sky gulls** (birds, fish and insects are covered since 2026-11-25). Two different flocks, fish and fairies at the same pond. It is seen
   all the time. It matters little, except for fairies: a fairy caught in one game is not caught in the other, and one
   is a revive. The one roll leaves them out by design ("no channel").
3. **Rupee rabbits.** Rare and worth rupees: one player sees a rabbit the other can't catch. Whether their make goes
   through the one roll is the first read.
4. **Wandering travellers and merchants.** Seen on every road. One player talks to or trades with a merchant the other
   doesn't see. The trade itself is each game's own anyway. It needs an NPC sync, which does not exist.
5. **Brightbloom buds in the Depths.** If the bud sprouting is a world make (not read), one player's lit area grows buds
   the other doesn't have. The lights matter in the Depths' darkness.

Next after those: the Sky Gulls (seen on every sky island, harmless), and a storm's lightning, which is covered but
doubled (below).

## Storm lightning strikes twice (2026-11-28, read only)

**Where a storm strike comes from** [read: research elements/E3-lightning-weather-areas.md 1c]:
- The thunder manager TM = [[[main+0x395dc20]]+0xd0]+0x228 runs a thunderstorm state machine, main+0x62aac4. In its
  striking states, each check draws the game's random number against a chance.
- On a hit, main+0x21c4c74 picks the point: the local player's place plus its motion over 3 s, then ±30 m on x and on
  z. A 3 s warning follows, then main+0x21c3a6c strikes.
- main+0x21c3a6c sometimes moves the strike onto a struck-by-thunder actor near that point (the metal case). Otherwise it
  jitters the point ±15 m and casts down for the ground. Then it calls the strike, main+0x21c43b4, at level 2.
- So every game rolls its own storm, at random times and places around its own Link.

**What coop_elem.c does** [read: coop_elem.c "lightning", coop_elem_hook's FN_STRIKE case, strikes_phase0]:
- **Sending.** The hook on main+0x21c43b4 sees every strike of this game's own: the storm's, an arrow's, a node's.
  - A strike within 12 m of another player's reported place, and nearer it than this game's Link, is "aimed at" that
    player. It is neither made here nor sent.
  - Any other strike is made here and sent (ELM_STRIKE, five times over a second).
- **Receiving.** The receiving game calls main+0x21c43b4 itself, at the sent place and level, with `strike_showing`
  set, so its own hook does not send it back.
- **Its blast.** The strike's LightningStrike actor within 3 m and 5 s of a shown strike is "shown only". Its reactions
  reach this game's own Link and nothing else.

**The three answers:**
1. **Does game B show A's strike as well as its own? Yes** [read]. Nothing holds a game's own storm. Each game shows
   its own rolls and the other's, so two players together in one storm see about twice the single-player rate.
   - The record shows it [read: build/sessions/20261122-204837, the tester's play of 2026-11-22]. In 43 s (session
     clock 45378 to 45421 s, in ms in the log lines), game 1 rolled 5 strikes and game 2 rolled 4.
   - Each game showed all 9: its own 5 or 4 ("lightning strikes here ... told to the others") and the other's
     ("player N's lightning strike K shown at"). It took 0.01 to 0.03 s from one game's line to the other's.
   - A single game's storm would have shown 4 or 5.
2. **Does a received strike burn or shock things? Only this game's own Link** [read]. The shown strike's blast is
   shown only (`strike_blast` -> `shown_only`). Its reactions are dropped except on this game's own Link (coop_elem_hook
   FN_REACT: "each game decides the hits on its own player"). The strike's game states what it lit to the others. Its
   effect, the water or dry bolt, is picked from the receiving game's own terrain [read: E3 1d.1].
3. **Can a strike be counted twice? Yes, in one way seen** [read: the same record].
   - The plain path is not doubled [read]: a received strike is made under `strike_showing` and never sent back.
   - But the record has an echo. Game 1's strike 5 at -1547.7 125.7 -524.0 was shown in game 2 at 45420171 ms. At
     45421354 ms, 1.2 s later, game 2's own hook logged a strike of its own at exactly the same place. It sent that as
     its strike 4, and game 1 showed it at 45421379 ms. So both games show two bolts at one spot 1.2 s apart.
   - What made the second strike is not read. A guess: the shown strike charged something there with an electric
     element, a struck-by-thunder actor or an element of this game's own, whose component then asked for a strike at its
     own place (E3 1b: the comp+0xac request path through main+0x21c43b4). Coordinates equal to 0.1 m point to a
     strike at an actor's or the last strike's place, not to a new storm roll.

**The fix's shape (not built)**, after the sky blocks ([sky-drops.md](sky-drops.md)): one game rolls the storm, the
others hold their own roll.
1. **The hold.** Hook the storm's two strike callers, main+0x21c3a6c (the autonomous strike near the chosen point) and
   main+0x21c4074 (the strike on request), not main+0x21c43b4 itself. Each returns without striking while:
   - a lower-id player's Link is within about 150 m (xz) of this game's Link;
   - that player's game runs (`coop_sess_peer` RUNS);
   - and its heartbeat says it rolls storms for the others (a new `COOP_CTR_HB_*` bit, as the sky drop's
     `COOP_CTR_HB_SKY`).

   The range is a margin, not a game value: the strike lands within about 30 + 15 m of its roller's Link, plus the 3 s
   lead. Arrows and nodes go through the chemical component's request (E3 1b), not these two callers, so they stay each
   game's own and are still sent, as now.
2. **The other player's metal.** While held, the roller's storm only aims at things near the roller's Link, so a held
   player in metal gear is never struck. Two shapes:
   - (a) The held game lets through main+0x21c3a6c's metal branch when the struck-by-thunder actor it found is this
     game's own Link or something it carries. The point and the chance are then this game's own roll, so the rate
     near metal is per player, as in single play.
   - (b) The roller's game picks a point near each player's reported place in turn.

   (a) is the smaller change. That the metal branch can be told apart at main+0x21c3a6c's entry is not read: it is
   decided inside, after the first random draws.
3. **The echo.** In the receiving game, an own strike within 3 m and 2 s of a shown strike is not sent, because the
   shown strike's game already made it there. Whether that second strike should be made here at all waits on what made
   it (answer 3, not read).
4. **The guard, as the sky drop's.** If no shown strike has come in a long held storm (some minutes while this game's own
   weather is a thunderstorm), this game rolls its own again until one comes, so a lost roller never leaves a storm
   without bolts.

**Built (2026-11-28, coop_elem.c "The storm rolled once").** It
differs from the shape above in one way: the hold is at the strike's own hook, main+0x21c43b4, already one of the element
sync's, by its caller's return address (main+0x21c3fdc for main+0x21c3a6c, main+0x21c40d0 for main+0x21c4074). Two new
hook addresses would have meant a new test in the generated code (coop_hooks.h) for the same choice. Arrows and nodes
reach the strike by main+0x21c4358's tail call, with their own caller's return address, so they are not held.
- **The metal (item 2):** which branch of main+0x21c3a6c chose the point can't be told at the strike's entry. Both
  branches end at the one call 0x21c3fd8 with the place at x29-0x24, and no argument says which [read: 0x21c3e00 to
  0x21c3fd8]. So (a) is done by place: a held storm strike within 2 m of this game's Link is let through and sent. A
  ground strike lands there by chance only [inferred].
- **The echo (item 3):** an own strike within 3 m and 2 s of a shown one is made but not sent.
- **The guard (item 4):** after 8 held storm strikes with no other game's strike shown here, this game strikes its own
  until one comes. It is counted in held strikes, not in time.
- **The heartbeat:** `COOP_CTR_HB_STORM` (32).
- **The census:** each strike made in a game gets an "ls" line (place, own or shown, storm or not;
  coop_check.c coop_census_strike), since the pooled LightningStrike actor has no "mk".
- **The judge:** check.py `strikes_judged` pairs strikes one to one within 2 m and 1 s; one with none is a FAIL. Both
  games' own storm strikes within 100 m and 30 s of each other are a FAIL too, because pairing alone would pass a doubled
  storm.
- **The test:** tools/coop/storm_test.ps1, with game A asking for weather 7 at world second 20 (TOTK_COOP_TEST_WEATHER).

**The runs (2026-11-28, claude/storm-hold 92ab4b608, the camp save, both Links at the camp's travel spot, weather 7 from
world second 20, 120 s each):**
- **build/storm-sync1, the sync on: PASS.** Game A rolled 2 storm strikes, and B showed each at its place, 0.00 m and
  +0.01 s and +0.03 s. B held 3 strikes of its own storm ("this game's storm strike ... is held: player 1's Link is 28 to
  37 m off") and made none. check.py: "lightning strikes: 2 in A (2 of its own storm), 2 in B (0 of its own storm); 2 made
  in both", with no "lightning strike:" FAIL line. The run's other FAIL lines are the camp's Bokoblins fighting the
  Links, not the storm.
- **build/storm-ctl1, with it off (a setting that is gone): FAILs, as the control must.** There were 13 strikes in each game: 7 of
  A's storm and 6 of B's, each also shown in the other. The FAIL line: "both games' storms rolled strikes near each
  other, 28 pair(s)".
- Not shown by these runs:
  - a held game's own metal strike, since neither Link was struck;
  - the echo rule, since no echo came;
  - the guard, since B held only 3 of its 8.

  A's storm made 2 strikes in the sync run against 7 in the control, in the same 120 s. The storm's own random timing
  (E3 1c) can account for that, but it is not settled by two runs.

**The review of 92ab4b608, settled (2026-11-28):**
1. **Who sets the request flag TM+0x58?** Only main+0x21c34d0, the one function in the lifted code that stores the flag
   with the request record (its actor at TM+0x60, set 0; its place; its level at TM+0x7c; TM+0x80) [read: a scan of
   every lifted function for those stores together; the seven others that matched are other objects' fields, outside the
   weather code]. It draws the game's random number before it does so (main+0xc8b920) [read], and its only caller is
   the storm machine main+0x62aac4, at 0x62b440 [read: the only direct call in the lifted code; Ghidra shows no data
   reference to it]. main+0x21c4074 likewise has the storm machine's call at 0x62b164 as its only caller [read]. So
   every strike that comes through 0x21c40d0 is the storm's own roll, and the hold stays as it is. That a vtable or other
   indirect path reaches either function was searched in Ghidra's references only.
2. **The roller's weather.** COOP_CTR_HB_STORM is now set only while the weather at the game's own Link is a
   thunderstorm, 6 or 7. The weather enum's names at main+0x364a37c are Invalid, Bluesky, Cloudy, Rain, HeavyRain,
   Snow, HeavySnow, ThunderStorm, ThunderRain, and so on [read]. The tester's storm struck under 7, and a clear day reads
   0, so the base is -1 [inferred]. The storm machine's own striking state (TM+0x34) is not decoded, so it is not tested.
3. **The echo rule** now covers storm strikes only, by the same two return addresses as the hold. An arrow's or a
   node's strike is sent as ever.
4. **The judge from what the games made.** check.py's `strike_makes_judged` pairs the census's own LightningStrike
   "mk" lines one to one, within 2 m and 1 s. Two blasts at one place in one game, within 2 m and 2 s, are a FAIL, and
   so is a blast with no pair.

   Offline re-judge of the two records:
   - **build/storm-sync1 now FAILs**: "game B made two blasts at [-456.0, 133.7, 598.2] within 0.09 s (one by the
     mirror)". Game A's object mirror sent A's own second strike's blast ("I made LightningStrike"), and B made a copy
     beside the strike it showed. That makes three blasts for two strikes, which the hook's "ls" lines don't see.
   - **Fixed**: coop_players.c prop_fn never sends a LightningStrike actor now, a game's own or a shown one, since the
     element sync makes every strike in each game.
   - **build/storm-ctl1 still FAILs**, on both storms rolling. It also has two blasts 0.9 m and 1.9 s apart in each game
     ([-440.8, 132.7, 613.5]): A's strike 3 and B's own strike 3. That is the echo of the 2026-11-22 play again, a game's
     own strike at the place of a shown one.

**build/storm-sync2 (dea171818, the review fixes, the same setup): PASS.**
- Game A rolled 6 storm strikes, and B showed each at its place ("6 made in both at one place and time").
- The census's makes: 6 LightningStrike blasts in each game, all paired, none by the mirror.
- B held 4 strikes of its own storm and made none.
- B's held strike 2, at -441.8 132.3 613.4, fell where A's strike 3 landed 8 s later (-441.8 132.7 613.4). The same
  place to 0.4 m in two games' independent rolls points to a struck-by-thunder object there that both storms' metal
  branches chose [inferred]. That would also explain the 2026-11-22 play's "echo" and storm-ctl1's pair 0.9 m apart:
  both storms aimed at one metal thing, not one strike calling another.

**The review of dea171818's follow-ups (2026-11-28, no runs):**
- **The census's makes are complete in these records.** Each game had one LightningStrike "mk" line per "ls" line:
  storm-sync2 6 and 6, storm-ctl1 13 and 13, storm-sync1 A 2. storm-sync1 B had one more, the mirror's copy [read: the
  records]. So the strike's pooled actor is seen made, and the census comment that said otherwise is corrected. The
  blasts are still judged only where a game's makes (the mirror's aside) reach its strike lines; else they are "NOT
  JUDGED", not a pass or a fail.
- **Two blasts at one place** are a FAIL only when neither is a game's own arrow's or node's strike. A shown strike takes
  its cause from its own game's line.
- **The storm bit's weather:** coop_weather_now is -1, so there is no COOP_CTR_HB_STORM, while the weather is unsure (a
  jump of the Link until a read after it) or the last read is over 3 s old. read_weather runs only from the player
  state's send, every 30 ticks, while the game has a Link [read: coop_players.c].
- **Offline re-judge:** storm-sync1 FAILs (the mirror's blast), storm-sync2 passes, and storm-ctl1 FAILs, as before.

**Known limits (not fixed; play is two players):**
- **A chain of three:** player 3 holds for player 2, which holds for player 1 out of player 3's reach. Player 3's storm
  then gets no strikes near it. The sky drops have the same limit.
- **The guard:** a shown strike from any distance resets its count, even one from a roller far off.

Test: two Links together in a storm. Pass when each game logs only the roller's storm strikes (the held
game none of its own, except metal ones under (a)), and the census pairs every LightningStrike in both games at one
place and time. The control (the hold off) must show both games' rolls, as in 20261122-204837.

## The five reads of 2026-12-01

- **Rupee rabbits:** placed in the map (97 Animal_RupeeRabbit_A and 7 of the Satori's, by a quest flag, in the Banc files), so each
  has one key in every game and is one animal of the animals' sync (coop_mount.c's kinds). RupeeRabbitMgr makes nothing: its update
  is the base's (vtable main+0x36d9c68). The ones a Bubbulfrog leaves are a kind of their own (Animal_RupeeRabbit_FromCaveMaster),
  made at run time [their way into the other game not read].
- **Brightblooms:** 71 LightBallBud_Small and one _Large placed. A thrown or shot seed blooms as it dies (LightBall.root, OneShotBloomLightBall,
  main+0x1ba9188, through [comps+0x310]). Whether the bud it makes is its drop (sent as one, and the set-off copy's refused) is not
  read; no kept record has a seed thrown.
- **Sky gulls:** placed (93, and 4 swarms); SkyGullMgr makes the ones that follow a Link (IsFollowingSkyGullEnable), each game's own.
- **Travellers:** TravelerMgr from Game/TravelerInfo/TravelerInfo.byml, each game's own people, as every NPC is.
- **LimiterActorCountMgr:** cuts nothing near a Link (facts/engine.md 4.3). **Death Mountain:** no run-time maker found by name.

## Open questions (each needs a run or a deeper read)

1. Settled below ("Storm lightning strikes twice"): yes, it is doubled.
2. What makes FldObj_ShootingStar: which AINB holds `ExecuteShootingStar`, at what time and rate, and does the fragment
   come from the star actor or from a separate create? The node's calc is not read; it is registered at main+0x245572c.
3. Is a rupee rabbit made by the auto placement, so that the one roll already holds it? Is a Brightbloom bud a world
   make or a placed actor switched on?
4. Does LimiterActorCountMgr cut kinds differently in two games with different actor counts, so that a copy is cut in
   one game only?
5. Death Mountain: is there any run-time maker of falling rocks or fireballs? None was found by name.
