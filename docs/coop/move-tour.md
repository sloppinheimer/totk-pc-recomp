# The move tour

(Moved from PLAN.md, which is at its size limit.)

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
- **How the tour asks one** (coop_enemy_act.c moves_seq_ask, from the enemy's own calc). A container whose record count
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

