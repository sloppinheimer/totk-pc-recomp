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
