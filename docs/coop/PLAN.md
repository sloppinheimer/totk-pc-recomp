# Co-op plan: enemies act, never decide

Written 2026-11-17, rewritten 2026-11-25. This page is the plan: why, how the work runs, where each area stands,
the decisions, the open items and the risks. The other co-op documents are reference ([README.md](README.md) lists them).

## Why this plan

The enemy sync is being built one visible thing at a time: effects, arming, throws, held effects, ragdolls, prompts,
each made again by hand on a copy whose AI does not run. The spec counts about 9,700 node instances of such acts
(the old enemy sync spec, B.38; facts/enemies.md has the reading). That list does not end, and it is why progress comes in tiny increments.

The fix is to let the game do the work. In the game that runs an enemy (its owner) nothing changes. In every other
game the enemy's copy keeps the part of the AI that performs a move and loses the part that chooses one:

- **Decides (off on a copy):** the brain, the utility graph, the scheduler and its action sequence. They pick the
  target and the move.
- **Acts (on for a copy):** the action slots. They perform the move the owner chose: its effects, sounds, attack
  arming, held items, physics on the copy's own body.
- **Blocked on a copy:** anything a move does to the shared world (an actor made or deleted, a drop, a throw, a
  pick-up, a shot, a death, loot, game data, noise for other actors). The owner's game does those for real and the
  sync carries them.
- **Local:** whether a copy's blow hits this game's own Link is decided in this game, from what it shows.

The cost of this design does not grow with the number of enemy kinds: it is the owner's requests, a few blocks at
engine functions, and the facts of the copy's own state an action reads.

History, so it is not repeated: a first form of this (2026-11-07, the "native model" in `coop_world.c`) kept one
request per enemy, so empty requests for slots 1 to 4 overwrote the Main one and copies ran mostly on their own AI.
It was replaced by copies that play and never think (2026-11-15) without a side-by-side test. The action layer
(`coop_enemy_act.c`, B.38 and B.41) is this design done properly, still off by default.


## How the work runs (since 2026-11-23)

The tester's decision of 2026-11-23, after a day when most fixes sat on branches: fixes reach the play build in
batches, and the tester's time goes to how the game feels.

- **Batches.** When builders have fixes ready, each sends the lead one line: the branch tip, "builds clean", and
  what the tester should look at. The lead reviews each branch, merges them into `main`, bumps `COOP_NET_VERSION`
  once if a message changed, and builds. Then the tester gets the play build and a list of what to look at; the
  tester's launch is the check that both games start and join, and a failed launch is fixed or rolled back at once.
  (A 2-minute smoke run before the hand-over was dropped on 2026-11-25: it never failed in four batches.)
- **A fix ships on by default**, with a setting only to turn it off. It needs to build clean, to have been read
  (no guesses), and to log a count of when it acts. A fix that is not proven and could do harm ships off, and the
  plan says so.
- **Finding what doesn't sync is the tools' job, not the tester's.** The census ([census.md](census.md)) pairs every
  actor, effect and sound one game made near the Links against the other game's, from every scripted run and every
  hand-play session. The move tour ([move-tour.md](move-tour.md)) makes each family's enemy perform every attack it
  has, so the census covers every move without hand play.
- **More building, less running** (the tester, 2026-11-25). A fix's proof is the tester's next play, which the
  census reads; builders don't run proof or regression runs. A scripted run only when a fix
  can't ship without a number (a data rate that could swamp the link, a crash to rule out), one run, asked of the
  lead first. The move tour still visits each family once to find misses. Looks go to the tester's hand play.
- **One GPU slot.** Runs take the slot through `build\gpu-slot.ps1`; builds go through `build\build-queue.ps1`;
  every run is logged in the run ledger. The share of runs that answer their question is meant to be at least 90 %.
- **The lead hands out enemy message numbers** (below), and keeps this page current at every batch.

## Where it stands (2026-11-25)

Each area's how-it-works page is the detail; this is the summary. "On" means on by default. `main` is at net version
50, with the four batches of 2026-11-25 merged (each branch reviewed; the reviews found and had fixed about twenty
real bugs before merge, several of them crashes or security holes).

- **Enemies** ([enemy-sync.md](enemy-sync.md)). One game owns each enemy; the other shows a copy. Copies take their
  owner's pose, slots, AI actions (the Act carry), effects and sounds (the effect carry, ENM_PHYSFX), element touches
  (only while the owner's element is on) and shots (a copy's own Shooter calls are refused and the owner's replayed in
  its order). A take-over resumes each AI sequence at the old owner's step. Ambient spawns and items are rolled once,
  by one game ([one-roll.md](one-roll.md)); an enemy the game places on its own is announced as soon as it is made.
  The blocks that fall from the sky (JunkBoxMgr's Obj_SkyFallenBox) are dropped by one game too ([sky-drops.md](sky-drops.md)).
  Parts (Talus arms, Stal heads, Stalnox bones, Gleeok heads) are relation-keyed. The move tour has covered most
  overworld, sky and Depths families; the ones it can't reach go to hand play.
  - Off: the slot-7 item table (an Octorok's hiding grass: two runs never met the case; hand play with
    TOTK_COOP_EN_EQ_SLOTS=1).
  - Since net 48: a projectile's own shots (the Mucktorok shark's beams, the King Gleeok's falling ice) are the
    owner's only (TOTK_COOP_EN_SUB_SHOT); a copy's Shooter keeps its owner's reserve count (the Stalnox's thrown ribs);
    a copy's own Shooter sleep-all is refused (TOTK_COOP_EN_COPY_SHS); a copy's ride is cleared at every change of owner.
  - Since net 49: a placed enemy present in one game only (world flags differ) is shown there as its copy
    (TOTK_COOP_EN_PLACED_COPY); a copy's AI runners are turned away from its first frame (TOTK_COOP_EN_WARM_INERT,
    with a fallback for a kind whose interrupt graph doesn't start); drops and pick-ups on again; a rider is not a
    part of its mount (no more owner flapping).
  - Since net 50: slow motion travels with the enemy (its owner states its time rate; a copy slowed here asks its
    owner, ENM_SLOW); Recall on an enemy's thrown rock or shot is followed in every game (ENM_RECALL); a copy plays its
    part in its own game's story event (TOTK_COOP_EN_EVENT_COPY); a boss's linked minions and the Phantom Ganon army
    are owned with their boss (TOTK_COOP_EN_LINK_GROUPS); a boss's broken weak points are broken in both games; the
    Demon Dragon is synced; a boss fight's phase flags are shared while both players are in its arena
    (TOTK_COOP_BOSS_FLAGS, taken only while this game sees the sender in the arena); the other player's arrows have
    their trails; a Link can flurry-rush a Ganondorf the other game runs (his perfect-dodge permission carried).
  - Late join and rejoin: what each sync gives a joiner is in [entity-sync.md](entity-sync.md); since net 50 the
    Koroks found in the session are sent too, and the session's destroyed placed objects and cut trees
    (TOTK_COOP_GONE_LOG), also applied when a player reaches a place loaded only later.
- **Players.** Each Link is shown in the other game by a stand-in that plays its owner's pose, clips, gear, effects
  and sounds. Each game says which map it is in (the world, or a shrine): a player in another map is left out of
  every distance rule and its stand-in hidden (TOTK_COOP_MAP). Map markers show the other player by layer
  ([map-markers.md](map-markers.md)). Temple boss stages and the castle count as maps of their own too. Each link
  carries a generation, so a player who drops out and comes back restarts both games' streams cleanly. Story moments
  ([story-moments.md](story-moments.md)): each game states its Link's event kind, the other hides the stand-in through
  a cutscene, and a stand-in rides a placed lift. Each player's Sages are shown in the other game as copies with their ability effects ([sages.md](sages.md)),
  off by default (TOTK_COOP_SAGES=1) until whether the other player can interact with a copy is read.
- **Animals.** Placed animals are one world (one game owns each). The sky dragons are shared on their rails, with
  their parts and back items, on by default since 2026-11-25 (TOTK_COOP_DRAGONS=0 off; the tester's play judges them)
  ([dragons.md](dragons.md)). Birds and fish are one world too (TOTK_COOP_AN_SMALL, on), area-made animals sent at their
  create mark ([one-roll.md](one-roll.md)), a catch on a copy told to its owner; Stal horses keyed to their riders;
  insects (within 60 m of a Link) and bird swarms too; the Light Dragon followed on the same rail. Since net 50: a
  wild horse tamed from the other game's herd, a player's own horse kept in its game, a horse left at a stable gone
  from both; animals notice the other player's stand-in (TOTK_COOP_AN_STANDIN_TERROR, on after a clean run).
- **World objects.** Contraptions, Ultrahand, glue and Zonai devices ([entity-sync.md](entity-sync.md); its last update
  2026-11-17, and no builder has worked on it since: beam emitters, batteries and hydrants untested, Recall and Fuse on
  placed objects not read, the census and the move tour don't cover contraptions yet), moved and
  destroyed placed objects (the object mirror), weather and time of day. The element sync (`coop_elem.c`, fire, ice
  and electricity on the world) is on by default since 2026-11-24 (TOTK_COOP_ELEM=0 off).
- **Puzzles and shrines** (the tester's go, 2026-11-25). The study is [puzzles-and-shrines.md](puzzles-and-shrines.md).
  Since net 48: a Korok found in one game is found in the other, whose own event gives that player the seed
  (TOTK_COOP_KOROK, reward "both" by default), and Korok balloons and targets are shared within 120 m. Since
  31bc5b1cf a shrine's hit switch flipped in one game flips in the others in that shrine (TOTK_COOP_SWITCH); plates and
  ball switches go by physics (the mirror moves the ball; a watch logs whether a stand-in presses a plate).
- **Tools.** The census and its report (`session_report.py`), the move tour and its pre-check (a put must be on a
  recorded floor, 12 m from the place's enemies), the run guards, the ledger. A closed play session writes its sync
  misses by owner to build/session-findings-<time>.md by itself. `tests/coop_static_check.py` now also fails on a
  hook's rt_call without the caller's registers kept, and on a message type sent with no reader.
- **Trees and shrine machinery** (since net 49). A tree one player cuts falls in every game. Swaying and rotating
  shrine platforms follow the lowest player id in that map. Rail platforms (4, in two shrines) are parked.
- **Internet play** ([internet-play.md](internet-play.md)). Measured at an 80 and a 150 ms round trip with 1 % loss:
  60 fps, no blow lost or doubled. Since 401d1cfd8 a lost reliable message no longer holds its stream for a timeout.
  Open: a Talus both Links stand on changes owner more often over the link than on a LAN (net-builder), and the
  census at 150 ms is unread.

## Decisions

The tester's, unless marked as the lead's. Newest first.

- 2026-11-28: in follow mode the follower's Link takes no hit ([follow-mode.md](follow-mode.md)), so the tester can play the
  enemy run-through alone. Until that plays well nothing else is worked on.
- 2026-11-25 (the lead, overnight): the two-player fight goes in on by default after two camp runs; the Sages get
  one more run from a save with them out, then wait for the tester's play.
- 2026-11-25 (the lead, overnight): an enemy fighting the far player is let drop to the near game at its next gap
  between attacks (two-player-fight.md section 6); that game fights the far player's stand-in. No LOD hold is built
  unless the play shows such a fight breaking off.
- 2026-11-25 (the lead, within the tester's story rule): a boss fight two players are in together is one fight. The
  flags its phase events set are shared while both are in that arena's map; the story outside the fight stays per
  player.

- 2026-11-25: **more building, less running**: fixes ship on a read, a clean build and a count; the proof is the
  tester's play.
- 2026-11-25: no smoke run before a play build; the tester's launch is the check.
- 2026-11-25: contraptions are re-proven later ("last I checked it was in a decent state").

- 2026-11-25: **story and quests are not synced as such.** Each player talks to their own NPCs and follows the story
  in their own game; what matters is that progressing together feels like co-op and looks right, without glitches.
  The work is in what one player sees of the other during story moments (talks, cutscenes, quest-made actors), not
  in sharing quest flags.

- 2026-11-25: Korok puzzles are solved together, and **both players get the seed** (each game plays its own reward
  and saves its own flag; "solver only" is a setting). Puzzle and shrine work goes ahead from the study.
- 2026-11-25 (the lead): a projectile's own shots (the Mucktorok shark's beams, the King Gleeok's falling ice) are
  the owner's only, like every other enemy shot.
- 2026-11-24: sync misses are found by the census and the move tour, not by the tester; the tester judges looks.
- 2026-11-24: the sky dragons are synced fully. The map markers show the other player's layer.
- 2026-11-24: the King Gleeok's rain is judged in hand play, with the census reading that session.
- 2026-11-23: fixes reach the play build in batches; scripted runs only for what eyes can't judge; builders work the
  tester's bug list in order.
- 2026-11-22: all animals are one world.
- 2026-11-20: when a copy does something its owner did not, send what really happened in the owner's game; a block
  stays only as a logged safety net (the suppressions list, now in [work-log.md](work-log.md)).

## Open items

Owned by a builder unless marked.

- Internet play at real lag (80 and 150 ms, jitter, loss): measured, then the worst fixed (net-builder, from
  2026-11-25).
- The Sages made testable without the tester's save (a test summon), then switched on if one run passes (pose-pack).
- A real two-player fight: since f37947f9d an enemy's owner chooses between its Link and the stand-ins, held at the
  battle switch's one adopter (TOTK_COOP_EN_TWO_FIGHT, on; [two-player-fight.md](two-player-fight.md)); two camp runs
  had most enemies on the other player. Left: an idle enemy noticed only by the other player (survey-builder), the
  struck flinch, camera-reading enemies.
- The move tour's findings ([move-tour-findings.md](move-tour-findings.md)), routed 2026-11-25: shots and pooled
  wakes (net-builder), parts, barrels, cut trees and shutters (parts-builder), enemy effects and voices (moblin-builder,
  after the tester's play shows which remain with the Act carry on), enemies spawned in one game (coverage2), Stal
  horses (animal-builder). Every family has had one tour; the rest are hand play.
- Contraptions re-proven: the census extended to contraption parts and device states, and a scripted contraption
  tour (build, glue, steer, hand over, every device kind), as the enemies have. Later, by the tester's choice
  (2026-11-25: "last I checked it was in a decent state").
- Waiting on the tester's eyes: the shrine exit with one player inside, a Like Like's confusion, archers' fruit
  arrows, thunderstorm strikes, an Octorok's hiding grass, the families the tour can't reach.
- The death ragdoll on copies (the tester's play, 2026-11-25): a Construct and a Hinox don't ragdoll when they die in
  the game that shows the copy, and likely other families too. The Constructs' pieces now carried (ENM_DYNBODY, not run);
  the Hinox's cause not found without a record of its death (work-log.md, "The death ragdoll on copies").
- Later (the lead, 2026-11-25: hours of reading for a rare race): a boss chest opened by two players in one second,
  gated at the press (work-log.md, "The press, read 2026-11-25").
- Parked (the lead, 2026-11-25): the Sages until a save has one out; the Seized Construct's devices
  ([boss-fights.md](boss-fights.md)); the Queen Gibdo's fall; rail platforms in shrines; Dungeon069's floating water
  tap (one shrine, timing only).
- Fuse on world objects: since 13ef1378a a fused object goes in every game (TOTK_COOP_FUSE_TAKE; entity-sync.md "A
  fused world object"). Its notice's rate cap (30 a second a sender, coop_players.c fuse_apply) and this game's own
  made object fused (no longer listed, so the copies go; fuse_tick, 7ad40b64e) are built, not yet seen in play.
  Not covered: a fused arrow's material; a source's death a frame before its weapon's create.
- Quest-made enemies and objects: since 84239d7a2 a quest's enemy is copied like any (it fights both players) and a
  thing made during an event stays in its own game until a player holds it (TOTK_COOP_STORY_OBJ;
  [story-moments.md](story-moments.md)). Left: the Yiga reveal (a guess), and whether the other player's stand-in
  presses a shrine floor plate (moblin-builder).
- Not started: more than two players.
- World spawners (2026-11-28): the blocks that fall from the sky (JunkBoxMgr) fell in each game on its own; one game
  drops them since a3376479e ([sky-drops.md](sky-drops.md)), and one game rolls a storm's lightning since 8b895cfcb. The
  shooting stars' sync is built and off. Every other spawner that makes things on its own is
  listed in [world-spawners.md](world-spawners.md) (read only); not covered, most visible first: shooting stars, birds,
  fish, insects and fairies, rupee rabbits, travellers and merchants, Brightbloom buds.

## After enemies (draft, 2026-11-28: the lead's order, for the tester to change)

The areas below are the open items above in the order the lead proposes once the enemy families are done. Each one
starts only with the tester's go (rule 1).

1. **World spawners.** Fix what the survey finds unsynced, most visible first (shooting stars, sky blocks, night
   spawns, storm strikes).
2. **Contraptions re-proven.** The census extended to contraption parts and device states, then a scripted contraption
   tour as the enemies have; beam emitters, batteries, hydrants, Recall and Fuse on placed objects read first.
3. **Shrines and puzzles.** The shrine exit with one player inside, floor plates under a stand-in, rail platforms.
4. **The Sages on.** A test summon so they can be run without the tester's save, then on by default after one pass.
5. **Copies' deaths.** The death ragdoll on copies (Constructs, Hinoxes and likely others).
6. **Internet play at real lag.** The Talus owner churn over the link, the census at 150 ms.
7. **Boss leftovers.** The Seized Construct's devices, the Queen Gibdo's fall, the boss chest opened by two at once.
8. **More than two players.**

## Enemy message numbers

Taken on `main`: 60-89 (the `ENM_*` enum), 95-104, 106, 107, 108 (ENM_AIM), 109 (ENM_DRAGON), 110 (ENM_LINKFX),
111 (ENM_PHYSFX), 112 (the Act carry). 105 is left unused (an old meaning). 113 (ENM_KOROK),
114 (ENM_AN_CATCH), 115 (ENM_SAGE, the Sages shown in the other game), 116 (ENM_SLOW, an asked slow-motion),
117 (ENM_RECALL, an enemy's projectile recalled), 118 (ENM_GONELOG, the session's destroys for a late joiner), 119 (ENM_FLUXSHOT, the Flux Construct's block shots), 120 (ENM_RAGXL, an enemy's RagdollReaction XLink starts and ends, such as Vo_SmallDamage; merged), 121 (ENM_DYNBODY, the owner's Construct death-piece event, OneShotRRCRqeustAddEntityDynamicBody; merged),
122 (ENM_ASBACK, the owner's AS slot frame stepping back under the same name; merged),
123 (ENM_HOLDKID, reliable: an owner's holder child its graph made, such as the camp meal meat, live or gone),
124 (ENM_XLREQ), 125 (ENM_TESTSHOT, test only), 126 (ENM_MATPH), 127 (ENM_ZSTUCK).
128 is reserved for ENM_STARFRAG (net-builder, 2026-11-28: a Star Fragment kept for the session until the other
player comes to it; not started). The next free number is 129. Every number is in `ENM_ALL`
(`coop_enemy.h`), which routes it and refuses a duplicate.
A builder asks the lead for a number before using one; `coop_enemy.c` `enm_numbers_once` makes a duplicate a compile
error.
## Rules for this work

1. **The tester's bug list first.** Builders work it in order; a new area starts only with the tester's go.
2. **No design switch without a side-by-side test in play.**
3. **A test passes on what both games show, not on what the sync believes.** The mismatch checker (step 1) and
   paired screenshots from both games are the evidence. A report says what was checked, what was not, and the
   mismatch count; never "clean" without the list behind it.
4. **Read before building.** Every engine function blocked in step 2 is read first, callers included.
5. **The tester's time is for how it feels.** The census and the move tour find desyncs; the tester judges looks.
6. **This page is kept current, by the lead, at every batch.** It stays short: a write-up goes to the topic doc of
   its area and gets one line here at most.


## Steps

The steps (0 to 6, each with its gate and pass) are in [plan-steps.md](plan-steps.md). The builders' dated write-ups
from 2026-11-20 to 2026-11-24 (the suppressions to convert, the hand-play fixes) are in [work-log.md](work-log.md).

## Open risks

- **A copy's clip across its game's stand.** A game in a menu, or just out of one, moves none of its copies' clips.
  The catch-up after does not move a clip's events (facts/enemies.md 5.3), so the clip then running arms late, once.
  - The take-overs that the scripted pauses cause come at the same moment. In the second step 4a run and in play3
    this showed as a take-over's late first attack. It is not the take-over: the new owner told its action at once,
    and the new copy's clip ran at its owner's clock.
  - The checker now leaves out a copy's clip that began before its game stood, for its arming and for its blows on a
    Link, and lists what it left out. The clip nodes' times now move with the clock (c652409e, `nodes_follow`); not
    run yet.
  - A player sees it. In the third step 4a run B's material strip stood its world for 2 s, and a Bokoblin Junior
    copy's swing struck B's Link 1 s after its owner's swing had ended.
- **Owner changes mid-fight.** Four in one short fight (B.39). A copy that becomes the owner starts its brain in the
  middle of an action; the crash of B.37 is guarded but not proven impossible. It also keeps what the copy's
  animation follow wrote into its slots: the bent clip rate made it slide with its clip standing (step 4a item 9; put
  back at the take since). Other leftovers of `slots_apply` and the copy's look writes were not searched.
- **Hits "inconsistent"** in the tester's play session (B.39): not explained.
- **Delay.** A copy starts each move one network delay after its owner.
- **Facts read from the copy's own surroundings** (its target, the ground) may differ from the owner's; position and
  rotation are eased to the owner's, and the checker shows what remains.
