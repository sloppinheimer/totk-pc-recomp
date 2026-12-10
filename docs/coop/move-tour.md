# The move tour

(Moved from PLAN.md, which was then at its size limit (2026-11-24; PLAN.md is short again since 2026-11-25).)

### The move tour: every attack of every family in a scripted pair (2026-11-24, the survey builder; the tester's ask)

The tester: scripted fights never reach special attacks (a phase, a health threshold, a flying rain attack), and testing
each attack by hand does not scale. The tour makes the owner's enemy run each of its attacks in turn, a few seconds
apart, with both Links near, so the records hold every attack's clip, effects, sounds and made actors in both games, and
the census diff finds what does not sync.

- **How an enemy picks an action** [read: facts/enemies.md 3.2 to 3.4; research enemy/gaps/R22; main+0x46edd4 and
  main+0x46f770 decompiled this pass]. The brain holds a verb ([BSA+0x58]). The scheduler at BSA+0x1a88 keeps, per brain
  verb, a container of action-sequence records (0x120 bytes each; [sched+0x58+verb*0x30+0x20]: +0x10 the count, +0x18
  the array). main+0x46edd4 starts the first record whose conditions pass (main+0x46f770 walks from a start index and
  tests each record's conditions; a container of another kind returns the record at the index without a test). The
  record's graph then asks actions: main+0x50ad74(BSA, request, mode). That request names the action by its verb (and
  variation) and starts the slot graph's root `<formKey>_<Verb>` from the slot graph's command table; it is the only
  path that ticks a slot's action graph. The deciding units only change requests; the slot graph does the action.
- **Can a test ask for an action: yes** [read; seen in the survey's forced cases]. TOTK_COOP_TEST_VERB (coop_enemy_act.c
  en_test_verb) already asks one action verb of every enemy this game runs, with the game's own request call. It rewrites
  the game's own request on the slot at the entry of main+0x50ad74, because a request of ours made at the calc's entry
  never stood (the calc clears the slot's "asked this frame" bit and the scheduler's request replaced it). With ",both"
  it sets the forced verb at +0x28 too, as a Lynel's HornAttack branch needed (build/survey-force3). It forced a
  Lynel's RushAttack, a Like Like's Eat and a Horriblin's JumpToCeiling in the survey's cases.
- **Each family's attacks are listed in its data** [read: the research tool enemy/moves/tools/cmds.py, run this pass].
  A family's action root graph (AI/<Family>.action.root.ainb, in its actor pack or AI.Global) has a command table: the
  names it answers, with form key and variation (the Lynel's 78: DashAttack, RushAttack, LargeAttack,
  ConsecutiveAttack, SpecialAttack01 to 03, SpinAttack, JumpAttack, HornAttack, DrawnBow, Warp...). Its verbs' ids are
  the action verb enum (build/re/enemy/verbs/action_verbs_ids.tsv, 284 values).
- **What the tour asks, and what it cannot.** An action verb runs the action graph itself: its clips, effects, sounds,
  armed attacks and made actors (a shot, a summon). A move that is an action sequence of several actions (an approach,
  then the attack, then a recovery) runs here as its attack action alone; a phase or health threshold matters only where
  the action graph itself reads it (a form key: the root's name carries it, and the tour asks the form the enemy is in).
  Not asked: the kind of a hit, a mount, a lure (research enemy/moves INDEX "the only moves a verb cannot force").
- **The plan.**
  1. tools/coop_move_list.py <actor>: the action verbs of its action root that are moves (not locomotion, waits,
     searches, sleeps or interrupts), with their ids, from the RomFS, into build/<ver>/moves/<actor>.txt (derived data
     stays in build/). It reuses tools/coop_mode_keys.py's RomFS and AINB readers, with the command table added.
  2. TOTK_COOP_TEST_MOVES=<from s>,<period ms>,<hold ms>,<prefix>,<id>[|<id>...][,<slot>]: from <from>, every <period>
     the next id of the list is asked of each enemy this game runs whose name begins with <prefix>, as TEST_VERB asks
     one (the rewrite of the game's own request, ",both", the hold), once round the list. Logged: each ask with its
     verb and the slot's root before and after, and a count of the asks that took (rule 10). TOTK_COOP_TEST_KEEP_LIFE=1
     keeps this Link's life at its value at the first ask, so an attack does not end the tour.
     In a hold, only the first request carries the force (flag bit 8); a later one keeps the verb without it, and is
     forced again only when the slot no longer runs the verb with its action started (2026-11-25: the force on every
     request re-entered the action each frame, and the census read its enter's effects as the enemy's; move-tour-findings.md
     "The tour's own re-entry"). Counted in the tour's done line. TOTK_COOP_TEST_MOVES_REFORCE=1: the force on every
     request, as before.
  3. survey.ps1 -Moves: for each family, the list made by step 1 for its counted names, the strikes off, both Links put
     at the family's place, the tour from 40 s; one short run per family, logged in the ledger by its record folder.
- **Pass** (a numbers run per family: what synced, judged by the census diff, not by looks; 45 fps floor, rule 8): in the
  owner's game, every listed verb is asked and its root starts (the log's root after the ask is that verb's), at least
  90 % of the list; in the other game, the copy plays each asked attack's command within 0.5 s (check.py "command same"
  for the tour's span), and coverage2's census diff lists each attack whose clips, effects, sounds or made actors
  differ between the games. Not covered: what each attack looks like (the tester's hand play), the moves above that a
  verb cannot ask, and an action sequence's approach and recovery around its attack.

## Action sequences (2026-11-24, the survey builder)

Special attacks are mostly action sequences of several actions (a King Gleeok's rise, flight and rain), which the
scheduler starts from its records, so a verb alone did not reach them (build/moves-gleeok1: 15 of 17 verbs rewritten,
the census found no attack of the Gleeok made).

- **How the scheduler starts one** [read: main+0x46edd4, main+0x46f770, main+0x4e10dc, main+0x1a2f168]. The scheduler
  at BSA+0x1a88 keeps per brain verb v a container ([sched+0x58+v*0x30+0x20]: +0x10 the count, +0x18 the records, 0x120
  bytes each). main+0x46f770 tests the records' conditions from a start index and returns the first that passes;
  main+0x4e10dc(sched, record) starts it (sched+0xb80 the running record, entered through its vtable +0x20). It runs
  until its graph's status (main+0x1a2f168) is 2 or 3; it is left early when the brain's verb is no longer the record's
  (byte +0x11a), and a container whose byte +0x28 has bit 0 picks again every tick, so its first passing record takes
  over at once (the Gleeok's LandBattle: FirstAirBattle, build/moves-gleeok2).
- **The records' names** are in the data: Game/BSA/ActionSeqContainer/<Family>_<BrainVerb>.bgyml lists the records in
  order (AinPath, or ActionVerb and its variation; ConditionsRef). tools/coop_move_list.py adds each family's battle
  containers' records (a brain verb with "Battle" in its name; each record once, LandBattle's first) to its list as
  `s<brain verb>:<index>:<count>`: the Gleeok's six (First and Second Land Battle, First, Second and Third Air Battle,
  the gear-lapse attacks), the Lynel's seven, the Bokoblin Middle's twenty-one.
- **How the tour asks one** (coop_enemy_act_test.c moves_seq_ask, from the enemy's own calc). A container whose record count
  is not the data's is not asked (logged). The picker's answer (moves_seq_pick, at main+0x46f770's entry, through
  en_take_resume_hook) is armed for the step and returns the tour's record untested at every pick. When the brain is in
  another verb it is asked the container's verb with force (main+0xad9844); when it is in that verb the running record
  is left as main+0x46edd4 leaves one (its vtable +0x30, sched+0xb80 cleared, +0xc26 0, +0xb88 the one left) and ours is
  started with main+0x4e10dc.
- **A sequence's step lasts until it ends**, 30 s at most (2 s at least; 5 s when no enemy could be asked). Each enemy
  asked is followed from the frame after: its record's status while it runs, then "seq <i> of brain verb <v> ended:
  success" (2), "failure" (3), "preempted by record <r>" or "left with no record after it". The arm is let go then and
  at each step change. A verb step lasts -MovePeriodMs (5 s) and is asked once at its start.
- **Each step answers "started" or "not started"** the frame after (a verb: its slot holds it with "action started", +0x4c
  and +0x7c bit 0, read 8 frames on; a sequence: the scheduler runs its record). The pass counts "started".
- **Runs.** moves-gleeok1 (verbs only): 15 of 17 rewritten, no attack actor made, the census listed voice and flap
  effects in one game. moves-gleeok2 (sequences, picks not yet held): the sequences started and were replaced the next
  frame; Main's four attacks started, about half the head steps did not (the head's slot held None or another attack 8
  frames on); the census listed the ice beam's effects (Beam_Start_Ice, Burst_Beam_Small_Start_PRE_L,
  Vo_RangeAttack_Inhole_L) made in game B only, whichever game ran it, and no ice actor. moves-gleeok3 (the picks held,
  steps till the end): its question is whether each air battle starts and ends, and whether the census lists or pairs
  the rain's ice.
- **moves-gleeok3** (the picks held, steps till the end; 59.8 fps): every air battle started and held. ThirdAirBattle and
  FirstAirBattle ran to the 30 s cap; the two gear-lapse records ended success; SecondAirBattle and FirstLandBattle
  were preempted by FirstAirBattle. The census paired 87 and listed no Gleeok actor in one game only; the ice beam's
  and the horns' effects (Burst_Beam_Large_Ice_Loop, Beam_Start_Ice, Burst_Beam_Small_Start_PRE_L,
  Vo_RangeAttack_Inhole_L, Ice/Fire/Electric_Horn, MiasmaAura) were each made in one game only, in all three runs.

## Where the Gleeok's rain is, and why the census cannot see it (2026-11-24, read; no run)

- **The air battles** [read: research enemy/moves/tools/dump.py on Drake_LandBattle_First/Second/ThirdAirBattle
  .actionseq.root.ainb; research enemy/moves/Gleeok.md]. Each air battle's graph flies the body (action verb 74 on Main,
  a chase position from QueryDrakeAirBattleTargetChasePos, kept inside its nest's territory by CanMoveRatio) and has
  each head attack in turn: for slots 1 to 3 (QueryBSAIsActionSlotInterrupt per slot), a SelectorGenericFrameCounter
  between attacks, then RangedAttack (138), RangedLargeAttack (139) or SpecialAttack01/02 (148/149) on the head, aimed
  at target slot 0, 13 or 14. FirstAirBattle and SecondAirBattle watch the shootables Left_, Center_ and
  Right_Burst_Beam_Small (QueryShooterIsShootableJustGuardRefected); a counter ForbidAttackOverlapCounter spaces the
  heads' attacks. The next phase is chosen by SelectorDrakeLandBattleNextPhase on the blackboard bool
  ExternalChangeRequest, whose setter is not read [Gleeok.md, open].
- **The rain is the heads' small burst beams** [read: Gleeok.md: the rapid-fire node
  ExecuteDrakeSmallBurstBeamRapidFireAttack, the shootables Drake_Burst_Beam_Small and its _Fire, _Ice and _Electric
  forms, the Ice form's impact]. Time: none beyond the frame counters between head attacks (their frame counts are
  inputs not decoded here); no phase key gates a head's attack inside an air battle; the place: the body chases the
  target within its territory, so a Link outside the nest's ratio is chased back to its edge.
- **Why the census sees none of it** [seen in the records]: the burst beams and their impacts are made once, when the
  Gleeok loads, as its shooter's pool, in both games: Drake_Burst_Beam_Small_Ice 33 in A and 32 in B, its _Ice_Impact 10
  in each, at 7821 to 7822 s in moves-gleeok1, 5 each in moves-gleeok2 and 3. A rain fires pooled actors: it makes
  none, so a census of what each game made cannot list or pair it. The census pairs the pools themselves.
- **What would see it**: a census of a pooled shootable's use, not its making: each wake (state 6 to 4, the shooter's
  shoot) or each impact, per name, place and time, in both games; or the beams' "shots" record check.py already keeps
  for a Shooter's prepare and shoot (PROJ), compared per name between the games. Not built.


## The spawn tour: the families no place of theirs gives a stand (2026-11-25, moblin-builder)

The 2026-11-25 pre-check refused 17 of the 19 families the tester was left to fight by hand, and every refusal was the
family's own spot: a put 2 to 8 m from its enemies, or on no recorded floor [read: tour_precheck.py on them]. What
voids a tour is a Link falling 15 m (step6_run.ps1's FELL), not an enemy walking up to it [read], so the place to
stand matters more than the distance. `survey.ps1 -Moves -Spawn` (and `tools\coop\tour_batch.ps1 -Spawn`, one family a
pair, logged to the ledger) gives every such family one place per realm instead of a place of its own:

- the family's enemy (the name the games ran at its own place, else the map's there) made by game A's test spawn at
  30 s (`TOTK_COOP_TEST_SPAWN`, `_AT`). That enemy is announced and copied in game B as any run-time enemy, marked so
  neither game's far delete takes it [read: coop_spawn_sync.c, the announce's `coop_spawn_test_foe` test];
- both Links on the arena's recorded stands, 14 and 17 m from it; the tour from 40 s, its prefix the made actor's name;
- the arenas (tour_precheck.py `ARENAS`), found in the recorded floors: every floor a Link stood still on within 30 m of
  the stands within 3 m of their height (no drop to fall), no enemy placed within 50 m of the spawn [read]. Surface:
  the camp save's field (-42 131 546), also the sky families' (their enemies are the surface's actors); Depths:
  336 -515 -3121 (the Stals there are out by day [guess]).
- The pre-check still checks the arena's stands for recorded floors and the 12 m, and that no enemy of the made name
  is placed within the tour's 40 m.

Not reached by it: what a family does only at its own place (a sky Construct's lookout post, an Aerocuda over a drop,
Colgera's arena, Master Kohga's car and event fight); the spawn tour asks its moves on flat ground.

## The tour's gaps: hidden enemies, and roots named past the family word (2026-11-25, the survey builder; read, no run)

**A hidden enemy is not run until a Link is near.** An enemy enters the sync, and the tour can ask it a verb, only from
its own calc (coop_enemy.c coop_enemy_calc: map_touch, then en_test_verb), and the ask rewrites the enemy's own request
(en_test_verb_req at main+0x50ad74's entry). A Chuchu under the ground has no calc at all while the Links stand 12 m or
more off: in build/moves-b15-Chuchu_Ice (Links 13 and 15 m off) neither game's log or record names a Chuchu, and the tour
rewrote none of its 4 steps; asking Appear first changes nothing, as there is no request to rewrite. In net-sim's
build/chu-place a Link put 4.5 m off had both Chuchus in the record 1.7 s after its put, already playing Appear. So the
tour wakes such an enemy first: survey.ps1 -WakeA x,y,z puts game A's Link on a recorded floor a few metres from it,
then at 34 s back on its stand (TOTK_COOP_TEST_PUT), and the tour begins at 40 s. Whether the woken enemy keeps running
once A is back 12 m off is not known [guess: it does, its fight begun]; the first run with -WakeA answers it. The
pre-check checks the wake put for a recorded floor and not for the 12 m (it is near the enemy on purpose).

Recorded wake floors (tour_precheck's floor index; each 0.5 m above its floor):
| place | enemy at | wake | from |
| --- | --- | --- | --- |
| Chuchu | 691.5 1592.8 1444.9 | 689.30,1592.71,1439.62 (5.8 m) | travel-notice build/rj8/chuchu B line 80 |
| Chuchu_Ice | -1328.3 250.4 2010.0 | -1325.57,251.16,2014.70 (5.5 m) | coverage2 build/survey-mark1 A line 3865 |
| Chuchu_Fire | 797.4 280.3 -2373.7 | 796.40,280.62,-2368.70 (5.1 m) | net-sim build/chu-place B line 53 |
| Chuchu_S | 88.0 1495.5 1318.3 | 88.00,1495.60,1314.30 (4.0 m) | coverage2 build/survey-ds-chus A line 44 |
| Keese_S | 203.1 1487.9 1612.0 | 199.09,1486.59,1612.15 (4.4 m) | coverage2 build/survey-ds-keeses A line 81 |

CaveMaster_S has no recorded floor 3 to 6 m from its enemy. Kohga is not a hidden enemy but the Depths Yiga boss: its
placement starts its battle at an event (StartEventNameOnConditionOne MinusYiga_KohgaBeginBattleEnd) and its brain is
held through two story events (BSA_ForbidCalcEventName Dm_OT_0022, BluePrint_2ndTutorialOK). The camp save has no such
state, and story is not synced (PLAN.md, the tester's decision of 2026-11-25): the tour cannot reach it.

**A root named past the family word.** coop_move_list.py looked for the global AI pack's roots under the family word
(Enemy_Zonau_BlockMaster_Middle -> Zonau), the actor's own name, and the first word of its pack's sequence roots. A Flux
Construct's root is AI/Zonau_BlockMaster.action.root.ainb, so its list had no move, only its 4 battle sequences, and from
12 m none started (build/moves-b14-Zonau_BlockMaster_D, _S). Every leading run of the words is tried now, of the actor's
name and of its pack's action and interrupt sequence roots: the Flux Construct gets 8 moves (BasicAttack, SpecialAttack01
to 03, JumpAttack, LargeAttack, DodgeAttack, SpinAttack), the Lizalfos 5 more (LargeAttack, OrderAttack, SpinAttack,
MoveAttack, DashAttack), the Yiga rider 5 more (Appear, PreparePopup, DisturbanceAttack, Warp, WarpAvoid). No other
survey family's list changes.
