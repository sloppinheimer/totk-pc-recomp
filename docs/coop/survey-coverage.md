# Enemy kinds no survey place covers

Every `Enemy_*` actor pack in the 1.4.3 romfs (306) was matched against the names and counted lists of the families in
`tools/coop/survey_places.ps1`. Matching used `tools/coop/tour_precheck.py` `own`: a name, or a trailing wildcard or
counted name as a prefix. Shrine_Enter was left out of the match, because its `Enemy_*` covers every enemy. The
placement counts come from the map's Banc files (MainField, MinusField, SmallDungeon, LargeDungeon, NormalStage), as
`tour_precheck.py banc_enemies` reads them. 66 packs match no family (read 2026-11-26). None of them gets a place a pair
can reach today, for the reasons below. Where an English name is not certain, it says so.

## Not whole enemies (41)

- **Group managers, Army_Manager_005 to _123 (22 packs).** They have no body: each holds the shared boss bar of an
  enemy group (`Life_BossLifeGaugeSubtitle`). Examples: "Army_HyruleCastle" at Hyrule Castle, "SaihateEnemies03" at a
  subjugation camp in J-8, and "PhantomGanon" with its transformation event. Their enemies are the camps' own kinds,
  which the families cover.
- **Parts and shots (16 packs).** These belong to an enemy the families already have, or to a boss below:
  - weak points: Dragon_Darkness_WeakPoint; MiddleBoss_Goron_WeakPoint, _A, _B, _C; Mogurudo_WeakPoint (the Molduga's);
    ZombieCocoon_, ZombieNest_ and ZombieWall_WeakPoint (the Gibdo hive's);
  - shots: Dragon_Darkness_Bullet_004, _006; MiddleBoss_Goron_Bullet; Zombie_Bullet;
  - other parts: Dragon_Darkness_SecretStone, Dragon_Light_Hair, Drake_Attention.
- **Event actors (3 packs).** EventStarter and PhantomGanon_EventStarter start an event. Enemy_Drake (plain) is never
  placed; the Gleeoks are its _Fire, _Ice and _Electric kinds below.

## Whole enemies with no place (25)

- **Yiga Clan.** Assassin_Junior (Yiga Footsoldier, 52 placed), Assassin_Middle (Yiga Blademaster, 20),
  Assassin_Shooter_Junior (Yiga Archer, 77), and the _GateKeeper and _Gatekeeper kinds (7 and 5).
  - The surface ones wait on a DisguiseAssassinLv* flag (Presence), and the rest stand with an Npc_Assassin and its event.
  - None stood as an enemy in the runs; the two Depths archers with no Presence appeared in neither game.
  - The yiga-spawn and yiga-archer-spawn cases make them, and the Depths place Assassin_Rider has the rider
    (`$leftOut` in survey_places.ps1).
- **Yiga training kinds.** Assassin_Junior_Practice, Assassin_Shooter_Junior_Practice and
  Assassin_Junior_Shooter_Subordinates are placed nowhere: an event or a hideout's training makes them. The spawn cases
  above cover their kinds.
- **The training Construct, CDungeon_Practice (10 placed, all in shrines).** It stands in the combat-training shrines
  (Dungeon121 and others), in a sequence the shrine sets (`InitialPracticeSequence`). A pair can reach it only with both
  Links inside a shrine. The Shrine_Enter place, which takes game A's Link down a shrine's elevator, has no run yet.
  Once it does, a place in a training shrine can follow.
- **Gleeoks on the surface.** Drake_Fire (4 placed), Drake_Ice (3) and Drake_Electric (3).
  - At D-6 the Fire Gleeok stood in Wait on its spot in all three runs, shooting from there.
  - The King Gleeok of the Depths (Drake_Mix) flew and was judged, so the flight is covered there.
- **The four dragons and the Light Dragon.** Dragon_Fire (Dinraal), Dragon_Ice (Naydra), Dragon_Electric (Farosh),
  Dragon_Light_001 and _002. Each is placed once, in DeepHole, and not fought.
- **Story bosses.** Dragon_Darkness (one placement; its English name not read), Ganondorf, Ganondorf_Miasma,
  PhantomGanon (15 placed), Kohga_Golem and Kohga_GolemRider (Master Kohga's machine, one each), and MiddleBoss_Goron
  (the Goron chapter's mid-boss at H-2; its English name not read).
  - Each is placed with a Presence on a quest flag, a forbidding event, or both.
  - For example, MiddleBoss_Goron needs SageOfFire_Presence_BossMiddle, and three BSA_ForbidCalcEventName hold its
    calc for its demo.
  - The DungeonBoss_Underground place takes one of the twelve Depths rematches, which have neither.
- **Bees, Bee_Swarm.** Never placed: a BeeHome makes them. The bee-spawn case makes one.

`tools/coop/survey_coverage.py <romfs dir>` prints the list again: run it after a change to the places or the game version.

## Open: an animal the toured enemy holds

step6_run.ps1 files a finding under other families only when every actor it names is a proved animal that the toured family does not ride (`Ours`, from check.py `enemy_mounts`). What an enemy holds or swallows is not in the record. So an animal the toured family holds, such as a Moblin's catch, is not told apart from a free one, and its finding would go under other families. No night record has one (2026-11-26).

## Open: Assassin_Rider (Yiga rider) has no place the tour can run

No place; the spawn tour can't exercise it. A Yiga rider drives a built Zonai vehicle from its stick (IsRideNoMoveRidable), not a horse. The spawn tour makes a bare rider with no vehicle, and its owner did nothing on any forced verb: night-moves/Assassin_Rider, 0 of 7 visible, about 4.9 s per step in both games. The placed rider p891bc8a30f631ce3 (Depths -2419 -308 3514) stands on a cliff-top platform of a Yiga base. Every recorded floor within 40 m of it has a recorded floor 37 to 57 m below within 20 m, so the pre-check refuses it [drop]. Of the 74 placed riders, none has a recorded floor 13 to 25 m off that passes the pre-check (2026-11-26). It needs its vehicle made with it, or floors recorded near a rider on level ground.

## Open: Golem_Fort (Fort Talus) sequences 2 and 3 and verb 138 show nothing at the cliff place

night-moves/Golem_Fort is VOID at 7 of 11 visible. Three steps ran in game B as asked and its owner started no clip: step 3 (verb 138 on slot 0, 0.65 s), step 7 (seq 2, `Golem_LandBattle_HaphazardAttack`, 15.5 s) and step 8 (seq 3, `Golem_Fort_LandBattle`, 12.9 s). Through steps 7 and 8 it held one looping clip (hash 0bd501c0, B's record 86.3 to 114.9 s), with B's Link 21 to 23 m and A's 28 to 29 m off. That is not a sync miss, and the place can show seq 3. The graphs below are read from the Enemy_Golem_Fort_A pack, node numbers as `ainb.py` reads them.

- **Seq 3 is the Fort Talus's own fight.** The scheduler picks it by itself after every forced sequence ("preempted by ... (seq 3)" in both games' logs), so it runs between the steps of every tour.
  - Its graph (`Golem_Fort_LandBattle.actionseq.root`) keeps the target in a band, under attack permission on slot 16 (node 58). It walks back when the target is inside the inner bound (nodes 28, 29). Between the bounds it waits facing the target, or turns when it isn't facing it (nodes 43, 45 to 48). Outside the outer bound it walks there with pathfinding (nodes 26, 44). An arm attack comes only when the attack target is within a set distance (nodes 16, 19, 20).
  - The bounds are blackboard-bound and not read.
  - In its unforced spell after B's tour it held 0bd501c0 for 11.5 s, then started clip 22ccd730 at B's 190.7 s, with the Links 25 to 30 m off. The copy showed the same clip changes at the same moments (A's record runs 4.65 s ahead).
  - So step 8's blank comes from where the Links stood during that step.
- **Seq 2 (forced).** `IsEnemyOutOfTerritory` only decides the brain's own pick, which a forced step skips. Inside the graph:
  - It turns (node 0) or waits (node 7) under attack permission on slot 0 (node 24) and a 45 degree facing range (node 28).
  - An arm throw (verb 138, through `Golem.ExecuteBSAInvokeRangedAttackActionVerb`, nodes 17 and 22) or Drawn (verb 57, node 18) is reached only through three blackboard-bound bools (nodes 42, 19, 20), whose keys are not read.
  - It stood in one clip. Which branch held is not determined.
- **Verb 138 (forced on slot 0).** In these graphs it appears only inside that arm-throw module, aimed at slot 16. What a bare verb 138 on slot 0 needs is not determined.
- **Not changed.** A place-wide `near` moves only A's Link, and only for the whole tour. B owned the Talus at steps 7 and 8, and seq 4 (the chase) walked to B's Link from 22.8 m, which a held-near Link would likely take away. What could work is a per-step put that moves the Links out of where they stood for seq 3 only; the unforced spell started a clip with them 25 to 30 m off. It is unverified and needs a run.
