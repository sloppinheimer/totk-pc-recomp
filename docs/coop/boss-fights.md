# Boss fights: what the sync covers and what it misses (2026-11-25)

The story's big fights, read for two players: the five temple bosses and their Depths rematches, the Gloom fights,
the Phantom Ganons, and Ganondorf with the Demon Dragon. Three readers went through the code, the docs and the run
records. Each claim below is marked **read** (seen in code, a doc or a log), **seen** (a run showed it) or **guess**.
Nothing here was run for this page.

## Ranked gaps

| # | Gap | Fights | Owner, state |
|---|---|---|---|
| 1 | **The arena and the boss exist only in the game whose story placed them.** Temple boss stages (`LargeDungeon<X>`) load only for the player who started the fight. Each game keeps its own quest flags and boss Presence flags, and the spawn sync never announces placed actors, so the partner's game may have no boss to copy **[read]**. 16 boss placements are gated by `BSA_ForbidCalcEventName`, which nothing in the runtime handles **[read]**. | every story fight | history/PLAN.md "Not started" (story progress); placed copies for differing Presence on moblin-builder's branch (`coop_enemy_placed.c`); temple stages as maps on coverage2's branch. Not one builder's piece. |
| 2 | **The Sages are not shown in the other game.** `Npc` and `Sage_` names are never sent or copied by default. `coop_sage.c` (ENM_SAGE 115, docs/coop/sages.md) shows them as copies, on since 2026-11-30, never run **[read]**. A Sage's blow on a copy reaches the owner as a life number only, with no weak point or reaction **[read; whether contacts_filter lets a Sage actor's contact through is not read]**. Riju's lightning: its wait reaches the stand-in (NetState flags bit 12), and each strike is made in the other game with an inert blast; a strike whose element's actor can't be found within 12 m of the partner is made in neither game **[read]**. | the five temple bosses | the Sage copies' builder; needs a run with a Sage out |
| 3 | **The story Gloom Spawn fights were not synced.** `kind_of` (`coop_enemy.c`) matched the exact name `MiasmaSwarm`, so `MiasmaSwarm_DekuTree` and `MiasmaSwarm_LastDungeon` were each game's own: two bosses, two fights, separate kill credit and drops **[read]**. | Deku Tree and last-dungeon Gloom Spawn | **fixed, built, not run** (parts-hang, below) |
| 4 | **Weak points and parts are carried as life only.** Colgera's weak points are `Obj_ThinFilmBoard_WeakPoint_DungeonBoss_Rito` boards and their `_UpCover` and `_DownCover` ice, made at its bones (Weakpoint_A to _C, Ice_A_Up to Ice_C_Down) by its WeakPointUser in each game; as `Obj_` names they are neither enemies nor spawn-synced, so each game's boss has its own, and a board or ice broken in one game is not carried **[read: its pack's WeakPointUserParam]**. (`Enemy_DungeonBoss_Rito_Weakpoint` and its `_Up`, `_Down`, `_Spike` are sub-models of its model file, not actors **[read: the RomFS index]**.) Marbled Gohma's weak point sat 2.7 m off for 4 s, and nothing carries Yunobo's leg breaks **[seen; read]**. The Seized Construct's Zonai devices are not tied to the boss in the other game, and their activation isn't carried **[read]**. | Colgera, Gohma, Seized Construct | parts-hang next: the weak-point names and their relation keys |
| 5 | **The finale is not shared.** The Demon Dragon (`Enemy_Dragon_Darkness`, a name from the pack list only) is in neither the enemy sync nor `coop_dragon.c`, which handles three dragons **[read]**. A stand-in riding the Light Dragon is drawn at its owner's absolute place, off the viewer's dragon **[read]**. `Enemy_Ganondorf_Miasma` and the phase change were never run, and nothing handles the Phantom Ganon army **[read]**. The Flurry Rush against Ganondorf is not carried: only the ordinary swift-attack bit is, so a perfect dodge by the player whose game doesn't run Ganondorf never reaches the game that does **[read; its effect in play is a guess]**. | Ganondorf, Demon Dragon | not started |
| 6 | **Boss copies stray in the runs there are.** Mucktorok: shark and fin 7 to 22 m from the owner's, held projectiles matched in 63 % of seconds (b13), and no call is known that wakes or rebinds the shark after the copy puts it to sleep **[seen; read]**. Queen Gibdo, with game A as owner: the copy jumped 180 m, vanished from one game for 2 s and stuttered 4.5x **[seen; guess: its warp]**. Gloom: the swarm was missing from one game for about 100 s in every tour (b4, b5, b11) **[seen; cause not read]**. | Mucktorok, Queen Gibdo, Gloom | moblin-builder (Mucktorok, list item 2); the others not owned |
| 7 | **Arena events.** The `DmT_*_BossIn/Out` cutscenes hide the stand-in; so do the `SageOf*BossAppear` rows and `BossBattle_Common`'s but its two playable ones (coop_story.c arena_demo; the playing entry's name is its row of RSDB/EventSetting **[read, 2026-12-01]**). | the five temple bosses | pose-pack's story moments |

## Per fight

- **Colgera** (Enemy_DungeonBoss_Rito, rematch Rito_Underground): its thorns, tornadoes and spread bullets get the same
  relation keys in both games (survey-bossshots2) **[seen]**. Never judged as a fight: both Links fell off the rematch
  place in both runs **[seen]**. Gaps: #4 (weak points), #2 (Tulin), #1.
  - Its warp and flight effects (2026-12-18): its AI nodes emit WarpBall, WarpBall_Disappear, RushAttack and the Fly_00 to
    Fly_02 loops by keys written in the code **[read]**, and a copy runs no AI, so none came in the other game **[seen:
    the enemy tour of that day]**. Now carried (coop_enemy_physfx.c PHX_RITO_WARP, PHX_RITO_FLY), the
    warp's with their place. Built, not run. Open: a carried loop is stopped after 30 s (PHX_HELD_MAX_NS), and one begun
    before the other game had its copy is not made there, so the Fly loops can be missing from a copy.
  - Its copy's "place error" in that tour (p95 0.36 and 0.40 m) is time, not place: against its owner's path the copy was
    0.01 to 0.03 m off, 66 to 86 ms behind where the checker judges it at one fixed 80 ms, and the boss flies at 30 to
    64 m/s **[measured: check.jsonl]**. The warp itself was taken in one frame. The stutter (1.43x) is the same moment:
    its owner's game has no frame record for about 150 ms at the warp, and the copy stood at the newest state
    **[measured]**; so that game hitched there **[inferred]**, why is not known. Neither is changed.
- **Marbled Gohma** (DungeonBoss_Goron, rematch Goron_Underground): the body copies near-perfectly and its shockwaves land
  in both games **[seen]**. Its shots are not enemy names, so the shot replay does not cover them **[read]**. That run
  contradicts facts/enemies.md, which lists no child rows for it **[seen]**. Gaps: #4 (its weak point, Yunobo's legs), #2.
- **Mucktorok** (DungeonBoss_Zora, rematch DungeonBoss_Underground): made and judged in both games; FAIL on audit and
  checker with no counted finding; blows 7 and 7 **[seen]**. Gaps: #6 (shark), #2 (Sidon's shield and the floor tar are
  each game's own) **[read]**.
- **Queen Gibdo** (DungeonBoss_Gerudo, rematch Gerudo_Underground): her beam and tornadoes keyed alike **[seen]**. Gaps:
  #6 (the 180 m jump), #2 (Riju's lightning).
- **Seized Construct** (Enemy_DungeonBoss_Zonau): only made by test spawn outside its arena; drawn pose 0.37 to 0.40 m
  off **[seen]**. It has a Depths placement with no flag: MinusField G-8, 1372.3 -637.0 3297.7 **[read: the Banc files]**. Gaps: #4 (its devices), #2 (Mineru), #1.
- **Gloom** (MiasmaSwarm, MiasmaTentacle): the swarm and its hands are synced by default, with pose streaming, wake, hand
  deaths, the spring into the Gloom Spawn body and the grab (gates B to D) **[read]**. No move tour reached the Gloom
  Spawn body; its shots and weapons were made in one game only in b4; no run has its death, drops or the sky clearing
  (stage 4 not built) **[seen; read]**. Gaps: #3, #6.
- **Phantom Ganons** (Enemy_PhantomGanon): covered only as a test spawn (survey-boss1 FAIL on stutter, arm-extra; cand5
  not judged); 5 to 7 owner changes in two minutes **[seen]**. There is no trio: they are placed in fives,
  three times (the castle's own stage, MainField Castle -254 444 -1074 with no flag, the finale), each five linked to one
  Enemy_Army_Manager_005, whose members one game runs (coop_enemy.c lg_refresh: the link is the ninth of nine, of 16 looked at) **[read]**. Gaps: #1, #5.
- **Ganondorf and the Demon Dragon**: Ganondorf covered only as a test spawn (survey-boss1 FAIL, cand5 not judged)
  **[seen]**. Gaps: #5, #1.

Stale docs noted by the readers: plan-steps.md, survey_places.ps1 and work-log.md still say the Gloom Hands are not
synced, which the code contradicts.

## Built from this page

- **#3, the story Gloom Spawn swarms** (parts-hang, 2026-11-25): `kind_of` also takes `MiasmaSwarm_DekuTree` and
  `MiasmaSwarm_LastDungeon`, so each is one enemy run by one game. The swarm's other code already takes them by the prefix
  (`strncmp(e->name, "MiasmaSwarm", 11)`). The first one taken is logged once per name ("a story Gloom Spawn, taken as one
  enemy"). Built, not run. Each still exists only where its own story placed it (#1).
- **#4, a boss's weak points and parts** (parts-hang, 2026-11-25), one design for every boss: a part is its boss's holder
  child, Shooter reserve or WeakPointUser entry, keyed alike in every game by that relation (coop_enemy_rel.c
  walk_holder, walk_shooter, walk_weakpoints, run for every enemy) and owned with its boss (coop_enemy.c en_part_of).
  Read in the runs: Colgera's thorns (holder slots Head_, Abdomen_, Tail_Thorns) and its tornadoes and spread bullets
  (Shooter reserves) were keyed so (survey-bossshots2), and so was Gohma's weak point (holder slot WeakPoint, moves-b14);
  the rematch Colgera has no weak-point actors, its weak points are its own states (BrokenWeakPoint_Tail_Small).
  - Built: one weak-point test for every place that names them, `coop_weak_point_name` (WeakPoint or Weakpoint). It
    changes nothing for Colgera: the read showed its `_Weakpoint` names are sub-models, not actors, and its weak points
    are `Obj_ThinFilmBoard_*` boards its WeakPointUser makes in each game.
  - Built (parts-hang, 2026-11-25): a weak point no sync takes is carried when it breaks (coop_enemy_rel.c "A weak point's
    break, carried"): each game watches every enemy's WeakPointUser entries whose actor no sync takes, keyed by the enemy
    and the entry's index (its bone); a live one that goes is told (OBJS kind 6), and each other game takes the life of
    its own entry of that index and name, so Colgera's boards and ice covers break in both games. Counted ("weak point:"
    lines). Needs a net version bump. Built, not run.
  - Counted: a boss's part (or a boss) the spawn sync sends by its place because no relation keys it ("sent by its
    place: no relation keys it to its boss"), so a temple play names any part linked some other way.
  - Built (2026-12-01, not run): Yunobo's leg breaks on Marbled Gohma (coop_enemy_copy.c "Marbled Gohma's legs"). They are no actors:
    ExecuteDungeonBossGoronMetaAI reads which Tgt leg body a hit with bit 2 of +0x1b2 is on, and keeps the legs in the actor
    blackboard's LegFlag and LegNum and the animation blackboard's twelve IsBroken bools [read: the code]. The owner states the broken
    legs (EnState.hitb), the copy makes the node's own calls; a charge of the copy's player's Yunobo goes to the owner whole, on
    the owner's body of that leg. After a change of owner the new one's AI counts the legs left from the first, not which.
  - Built (2026-12-01, not run): the Seized Construct's devices, and Kohga's golem's, whose pack holds the same ones. They are its
    ActorHolder's children, slots Cannon (8), ElectricRod (8), Rocket (3) and WindGenerator (8), all `SpObj_*`
    (AlwaysStrongReference; Cannon and ElectricRod IsCreateFirstWithHolder), each game's own. Its arms are weapons in five equipment
    slots (0, 1, 5, 4, 6). `ExecuteDungeonBossZonauScrabildCreate` (main+0x22b4abc) wakes a free child of the holder slot at that
    weapon's place and asks it to fit itself (main+0x1b74824); RequestDetachWait takes one off (main+0x4f5b50), RequestActivateWait
    and its reset fire it (main+0x1b6f608) [read: the decompiles]. A copy ran none of it: the equipment follow let go of its arms and made
    them again with the device by name, twice at most, and nothing fired. Now the owner's word (EnState.att, which device each slot has;
    EnState.devon, which slots are fired) is carried out on the copy by those same calls (coop_enemy_copy.c boss_gear_write), and its
    arms are never let go of for a device. A slot whose holder has no free child is not filled.
  Built, not run.
- **#5, the Demon Dragon** (parts-hang, 2026-11-25): `Enemy_Dragon_Darkness` is a default kind (`kind_of`), so one game runs
  it and the other shows its copy. Its parts come by the generic path, read from its pack: its WeakPointUser's four
  `Enemy_Dragon_Darkness_WeakPoint` (bones WeakPoint_01 to _04) and `Enemy_Dragon_Darkness_SecretStone`
  (Forehead_SecretStone), its Shooter's twelve `Enemy_Dragon_Darkness_Bullet_004` (CreateMethod Mixed) and its holder's
  `Enemy_Dragon_Darkness_Bullet_006` at Muzzle. Logged once when first taken. Not run: the fight is reached only at the
  story's end, and the tester's play judges it. Still open for the finale: it exists only in a game whose story reached
  it (#1); the stand-in on the Light Dragon (animal-builder); Ganondorf's Miasma form, phase change and the Phantom Ganon
  army, never run.
