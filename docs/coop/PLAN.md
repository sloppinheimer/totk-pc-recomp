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
- **A fix is on, with no setting** (the tester, 2026-11-30; before, an unproven one shipped off, and 15 were never
  turned on). It needs to build clean, to have been read (no guesses), and to log a count of when it acts. One that is
  not ready to be on is not merged: it stays on its branch, with a row in Known gaps. One that does harm is fixed or
  taken out. `tests/coop_static_check.py` check 9 fails on any new TOTK_COOP_* name but a test's or the log's.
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
    (the gone log), also applied when a player reaches a place loaded only later.
- **Players.** Each Link is shown in the other game by a stand-in that plays its owner's pose, clips, gear, effects
  and sounds. Each game says which map it is in (the world, or a shrine): a player in another map is left out of
  every distance rule and its stand-in hidden (TOTK_COOP_MAP). Map markers show the other player by layer
  ([map-markers.md](map-markers.md)). Temple boss stages and the castle count as maps of their own too. Each link
  carries a generation, so a player who drops out and comes back restarts both games' streams cleanly. Story moments
  ([story-moments.md](story-moments.md)): each game states its Link's event kind, the other hides the stand-in through
  a cutscene, and a stand-in rides a placed lift. Each player's Sages are shown in the other game as copies with their ability effects, which
  its Link cannot use ([sages.md](sages.md); W17).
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
  A Korok found in one game is found in the other when its player was there, whose own event gives them the seed ("Only if
  there": W18), and Korok balloons and targets are shared within 120 m. Since
  31bc5b1cf a shrine's hit switch flipped in one game flips in the others in that shrine; plates and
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

- 2026-11-30: **progress only if you were there** ("Only if there"): a shrine cleared, a lightroot lit or a Korok found by
  another player counts for a player who was in that shrine or at that place when it happened, by their own game's event;
  nothing from afar, nothing at a join or a load. Koroks change with it (since 2026-11-25 they reached everyone, and who
  joined). The shared world progress of 2026-11-07 (off since 2026-11-08) goes: quests, flags, shops, counts.
- 2026-11-30: what a leaving or far-travelling player's enemies dropped stays ("They stay", "It stays";
  W7, W15, [drops-and-handover-effects.md](drops-and-handover-effects.md)).
- 2026-11-30: **no settings on fixes** ("If I tell you to fix something, and you fix it, why are you gating it behind a
  setting that you leave off?"). No fix gets a setting any more, and every setting there is goes: what was left off is
  finished, shown to work and built in ("Left off").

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
- Fuse on world objects: entity-sync.md "A fused world object" (rebuilt at net 56, first played
  2026-11-30). What is left is in Known gaps, F1 to F6.
- Quest-made enemies and objects: since 84239d7a2 a quest's enemy is copied like any (it fights both players) and a
  thing made during an event stays in its own game until a player holds it
  ([story-moments.md](story-moments.md)). Left: the Yiga reveal (a guess), and whether the other player's stand-in
  presses a shrine floor plate (moblin-builder).
- Not started: more than two players.
- World spawners (2026-11-28): the blocks that fall from the sky (JunkBoxMgr) fell in each game on its own; one game
  drops them since a3376479e ([sky-drops.md](sky-drops.md)), and one game rolls a storm's lightning since 8b895cfcb. The
  shooting stars' sync is built and off. Every other spawner that makes things on its own is
  listed in [world-spawners.md](world-spawners.md) (read only); not covered, most visible first: shooting stars, birds,
  fish, insects and fairies, rupee rabbits, travellers and merchants, Brightbloom buds.

## Known gaps

Every gap a fix left open, so none is found twice. The lead keeps this list: a fix's hand-over may leave nothing open
that is not a row here, and a row goes only when the tester has seen it right in play, or has decided to leave it
(Decided, below). 
State: **open** (nobody has read it through), **read** (its cause is known), **written** (fixed, not played), **blocked**
(what is missing is named in the row).

### World objects (coop_players.c, coop_enemy_loot.c)

| # | What a player sees | What is known | State |
|---|---|---|---|
| W1 | A tree a Hinox pulls up stands on its stump in the other game | The other game deletes its tree with reason 3 (COOP_DELETE_REASON), the far unload: its placement record loses bit 9, and the map makes the tree again at once. Measured 2026-11-30 at the Hinox, twice: the owner's record has +0x98 1008b2d1 (bits 7 and 9 set, no actor); the other's 5008b050, with a new tree whose id follows its stump's. Facts: engine.md 4.1. Written 2026-11-30: reason 0 and the owner's dead mark (bit 0), facts engine.md 4.6. once_check.py now wants the row that says the tree is gone in each game (it passed this play; it fails on it now, for want of the rows). Open: a tree comes back when one game alone makes its area anew (none of the Hinox's has a saved flag); only the gone log takes it again | written |
| W2 | Any placed thing one player destroys, fuses or takes may come back in the other game | The same reason 3 at every other delete of a placed thing: coop_players.c (destroy_apply, glog_tick, placed_set_off, lowfell_tick, fuse_apply, worn, props), coop_enemy_carry.c. Written 2026-11-30: all through gone_delete, 0 for a placed thing, 3 for one made at run time, and what became of it is in the record. Left at 3: a placed thing the entity sync runs. Not read: whether a taken or fused thing's death sets bit 0, so a placement another system puts back (engine.md 4.6, the last three rows) may differ; what fills that list. A thing whose saved flag is each player's own (reset type 0x50: breakable boulders, 50 crates, 218 trees, chests) comes back in the other player's game after a load when it was deleted there, not killed | written |
| W3 | A tree killed by lightning, a bomb or fire stands in the other game | Written 2026-11-30: a tree whose delete is its death's (the call it returns to, or its death component dying) is told uncut, and the other game deletes its own. No record has one; that fire and lightning end a tree by its own death is not seen | written |
| W4 | A tree whose life is written to 0 stays whole | A standing tree is deleted, not written (683c5f752); any other is deleted if it stands a second later, and stays gone since W1. Missing for more: what wakes the Lumbered component of a tree at rest, whose update (main+0xe2b5ac) did not run then | written |
| W5 | Two players cut one tree in the same moment: two trunks | Written 2026-11-30: a game told of a cut of a tree it cut itself within 5 s deletes its trunk when the sender's number is lower, unless it is held. Not covered: one player's axe and an enemy's pull in the same moment | written |
| W6 | A thing both games break by themselves drops twice (crates, a thing that burns in both) | Written 2026-11-30: a game told of the break of a thing that went here too, by itself, within 5 s takes its own drops of it back when the sender's number is lower (coop_enemy_loot_yield). Not covered: a thing over 20 m from either Link, never told; one already picked up | written |
| W7 | A drop lost: refused in one game and never sent by the other; or it goes when its owner's player leaves | Decided 2026-11-30 ("They stay") and written: a leaver's drops are taken over, once, as they are, and given back or settled when they return; a refused drop whose owner leaves unsent is made; an unfinished note is not given up while its object lives ([drops-and-handover-effects.md](drops-and-handover-effects.md) "What a leaving player's enemies dropped"; check: left_check.py). Needs net version 57: CoopObj +4 bytes, OBJS kind 9, flag 64 in a listing. Not covered, with what is missing: a chest with a drop table keeps this game's roll, not its owner's (where the roll is kept is not read); what a Hinox or a boss is about to drop as its game leaves (its items sleep until its death's end; whether the taker of its enemy makes them is in coop_enemy*.c); a drop this game has no copy of, over 1000 m off | written |
| W8 | A thing that never comes to rest is never sent | Read: it is. A thrown thing is taken at rest or 300 frames (5 s) after the throw at the latest (coop_enemy_loot_take); one that breaks or goes before that is not (the Hinox's trunk, given up "going away"), and its drops are sent | read |
| W9 | A copy's trunk breaks in its hand at the throw | Seen in the records of 2026-11-30: not in the hand. The copy's trunk broke 0.09 s and 1.5 s after it was thrown, in flight; its owner's 0.8 s and 0.1 s after. At the first throw the tree made again (W1) stood 7 m off [guess: it was hit]. The two games' trunks fly apart; its drop is the owner's. Missing: what the first one struck, which no row has | read |
| W10 | A stranger's object driven, frozen, deleted or never sent | Written 2026-11-30: each table keys its actor by address and id (+0x10): props, mir[].actor, adopt, cut_made, dkilled, old_items (its own +0x380), key_found, driven, dwatch, twatch, ehold; my_arrows and fused_own had theirs | written |
| W11 | A second weapon of the name a Link already has in hand is never sent | Written 2026-11-30: by the actor, not the name: a drop this game noted, one sent already, and a placed weapon, when it is in no Link's gear and no stand-in's item. The name rule stays for anything else new near a Link, so a weapon this Link drops while it holds its like is not sent (not read: whether it is the same actor as in the hand) | written |
| W12 | A weapon an enemy picks up and drops again: its drop "given up" in the record | Written 2026-11-30: the new note is done at once, with the number its object has | written |
| W13 | A felled tree's trunk as a made object; the stump made by name | The stump is seen right in the play of 2026-11-30. Seen there too, and written: the trunk the Hinox holds (_Trunk_Aligned) was taken as made by the Link 6 m off and shown beside the one the copy was given (object 3). A trunk felled by a player: never seen | written |
| W14 | A camera sent as an arrow's fused material; one arrow told with two or three BombFruits | Seen 2026-11-30 (Talus, both games; the Pebblit plays and older records too, so not one of the nine fixes: the capture's rule is older, only the camera's place did it). Written, not compiled, not run: the capture refuses what the receiver refuses (deny_name), and what a stand-in's item has fused, also after it was taken. No real material was lost by it: a material's entry carries the mark, never its arrow's; only a full table (32) could. The BombFruits [seen]: one is the arrow's; one, made with the second arrow of game 2's bow (Weapon_Bow_040, two arrows a shot) at the shot, is real and went off; one, taken just after the other player's bow was told as fused, is the stand-in's [by the time; its link was not read], and never went off | written |
| W15 | A drop vanishes for the player beside it when the player whose game runs it travels away | Decided 2026-11-30 ("It stays") and written, not compiled, not run: told by the unload's reason (3 to 6), the owner lists it on until the player it names has it ([drops-and-handover-effects.md](drops-and-handover-effects.md) "A drop whose owner goes away"; check: away_check.py, which fails on play-20261129-hinox with `--look 4`). Items and weapons a player put there stay too. Also written: a game's own unload of a copy is no pick-up or destroy of the owner's. Needs net version 57: listing flags 32 and 128, OBJS kind 9's word 4, state flag bit 25. Not covered: a bomb flower, a carried box, a device, an autobuilt part, arrows (named in the document); delete reasons 7 and 10, which are not read | written |
| W16 | A shooting star is each player's own; the other player, coming to a landed one alone, gets no Star Fragment | Read and written 2026-11-30, on, not compiled, not run (coop_star.c; [sky-drops.md](sky-drops.md) "A landed star"): one game rolls it, the others show it, its tower of light too; whoever comes within the game's 25 m gets the fragment, and it stays for the session, one of it. Needs net version 57 (ENM_STARFRAG 128). Check: star_check.py. A run must show two facts: that the star is still there for a Link that comes minutes later (the far unload of its actor is not read), and that the tower asked for on a copy is seen | written |
| W17 | The other player's Sages are not there | Written 2026-11-25, read again against today's code and made safer 2026-11-30, on, never run ([sages.md](sages.md) "Read again"): no copy while this game loads or plays an event, none can be used (its offer is taken back), and its refused effects leave no stale handle. Check: sage_check.py. A run must show, with a Sage of the other player out: no crash at the first copy; "record not found 0" and "copies found in a follower slot 0"; what "offers taken back" counts | written |
| W18 | A Korok another player finds far off is found here too | Written 2026-11-30 ("Only if there"): found for who was within 200 m, in its map; nothing from afar, at a join or a load; the puzzle of one found without this player is not done here by the others ([puzzles-and-shrines.md](puzzles-and-shrines.md) "Koroks, only if there"). Check: korok_check.py; run: korok_test.ps1. Open: who waits at a carried Korok's friend with their own passenger unloaded (how a pair is cleared without it is not read); glued things and fire need gaps-fuse's lines (coop_korok_left) | written |

### Fuse (coop_ent*, coop_elem.c, coop_contact.c)

| # | What a player sees | What is known | State |
|---|---|---|---|
| F1 | A flame, frost, shock, beam, cannon, fan, hydrant, rocket, spring, stake, wheel, homing cart or construct head fused to a weapon shows off on the stand-in | Each one's unread call is in entity-sync.md "A fused device on the stand-in" | open |
| F2 | What a stand-in's fused material makes by another way than its Shooter may act in the other game | Expand* actors; chemical emissions of other classes | open |
| F3 | A blow whose attacker is the stand-in | Keeps the stand-in's own rules | open |
| F4 | A fused arrow's material; a fuse source that dies a frame before its weapon is made | Not covered | open |
| F5 | A rock fused in a place the other player has loaded 60 m away stays there | Over 40 m it is refused | read |
| F6 | Tarrey Town, the pouch menu, a build part's glue as it is fused | Guessed | open |

### Enemies (coop_enemy*.c)

| # | What a player sees | What is known | State |
|---|---|---|---|
| E1 | A Hinox in a fight sits down and gets up as if woken | Seen 2026-11-30: one game took it over (its Link stood on it), and 0.1 s later its graph asked verb 36 (ReturnFromDamage) with force, from main+0x1861268; the hold let it through and the Hinox played SleepEnd, Notice. Before 2510138d3 that ask was turned away | read |
| E2 | Brains whose root is no SplitTiming | 18 of 23 not read; the hold turns nothing away from them | open |
| E3 | A start's own forced verb 43 or unforced 15 is turned away when the owner states another | Read | open |
| E4 | The game parks a candidate again after each refused target switch and ends its sequence | coop_enemy_copy.c two_*; code, step and handler are now in the log | open |
| E5 | Grabs and aimed shots of an enemy that fights the other game's stand-in at the same place | Not read | open |
| E6 | A Link put off a mount: its pose after it | main+0xc448c8 with 1, 1 has never acted | open |
| E7 | A mount the follower's game runs: the leader rides, the follower stands by | Not proved | open |
| E8 | A rider follows its mount's bounce one frame late; a stand-in held by a Gloom Hand reads its bone at the old moment | coop_mount_bind_matrix | read |
| E9 | Donkey, seals, the wagon's seat | Which claim seats a Link is unknown | open |
| E10 | A copy with a charged bow bends and plays its draw; three Bokoblin kinds may draw twice | Not read | open |
| E11 | Settings the survey has on and a play has off | HANDOVER=0 (Lynels, Constructs, molduga-bomb), POSE_ALL, PREPUSH, MODELROOT, EASE, SCALE (Gloom) | open |
| E12 | A copy does not ragdoll as it dies (Construct, Hinox, likely others) | PLAN.md | open |

### Decided: left as it is

- Two players fuse the same thing in the same moment: both keep one (the tester, 2026-11-29).

## Left off

Every co-op setting that is off when nothing sets it, from the code on 2026-11-30 (the tester: "That's the second fix
that's been left off. Are there any other toggles left off?"). `tests/coop_static_check.py` check 8 fails when the code
has one that is not here, or a row's setting is not off any more. A row leaves when it is turned on, or taken out of
the code. A hand play sets none of them (`play_family.ps1` removes every one of the shell's and sets the element sync).

**To empty this section, and every other setting** (the tester, 2026-11-30: "We need to resolve them now, make sure they
work, then remove their 'toggles' so they're just built into the game without toggles. I want to be rid of that garbage
for good."). All 241 settings of `tests/coop_settings.txt` go, but for what starts a play or feeds a tool (NAME, RELAY,
JOIN, HOST_CODE, HIDE_CONSOLE, FOLLOW, CHARTOOL, CHARFETCH_FILE, CHAR_LINK, PYTHON, SPAWN_FILE, TRAVEL_FILE, AUDIT, CHECK,
CENSUS) and the menu's own (TAGS, TAG_FOV, MARKERS, NOTICES).

- **Finished and built in:** the Molduga's sand, the owner's pose for every enemy (three settings), no running in place,
  every equipment slot, the two of a take-over, the devices of a save, the shooting stars, the Sages.
- **Taken out:** the rows under "Tried" and "Not fixes", the autobuilt label, the stand-in's item life, the shared world progress of 2026-11-07.
- **On today:** the switch and its dead branch go, the live one stays word for word; each file's object code is the same
  before and after with the switch at its default.
- **Shown to work**, each before it counts as done: read through for harm; a count in the log that says it acted; a check
  that can fail; then one look by the tester or one scripted run whose question is written first. Not shown: a row in
  Known gaps that says so.

**Fixes never turned on.** Each was parked for a proof nobody came back to, but where the row says otherwise.

| Setting | What a player gets with it | Why it is off, and whether that holds |
|---|---|---|
| TOTK_COOP_EN_BB_UNIT | The Molduga's sand: its wake and the 50 m ground it carries, in the copy's game too | Off "until its drawn depth is fixed": the pose stream fixed that on 2026-11-21. Runs of 2026-11-22: a passes, b 98 to 100 % but the wake's place (90 to 98 %, asked 95), c passes. The reason is out of date |
| TOTK_COOP_EN_TAKE_RESUME | An enemy taken over mid-attack goes on with that step instead of starting its sequence again (a Molduga in the air turned and shot down at 82 to 200 m/s) | Measured good on the Molduga, the Lynel and a Boss Bokoblin camp, 2026-11-22. One fault known: a Chuchu taken over in its high jump dropped 2.95 m. The sequence and state of a take-over (both on) came after it and do part: what it adds now is not measured |
| TOTK_COOP_EN_TAKE_PLACE | No dip or step of up to 1 m in the first frame after an enemy changes games | Two pops in the air's state, 2026-11-22; giving it the owner's state (on since) fixed that: then 13 of 14 stood. The reason is mostly out of date |
| TOTK_COOP_EN_POSE_ALL | Every near enemy's body is drawn as its owner's, where a copy now samples its own clips | Never judged on and off since the node clocks and the Act carry. Before them 2 to 10 times nearer; up to 180 KB/s. Needs one play on and off |
| TOTK_COOP_EN_POSE_MODELROOT | With POSE_ALL: a body that turns off its actor (a Lynel 0.1 to 0.6 m) | As POSE_ALL |
| TOTK_COOP_EN_POSE_PREPUSH | With POSE_ALL: blows, bodies and held weapons follow the drawn body | As POSE_ALL |
| TOTK_COOP_EN_SLOT0_STOP | A copy no longer runs or waits in place for 2 to 45 s while its owner plays no clip | Off 2026-11-26 "until a pair shows it"; no pair was run |
| TOTK_COOP_EN_EQ_SLOTS | An Octorok's hiding grass (and anything else in those slots) on the copy | Both runs void 2026-11-25: no Octorok drew a second grass. The Octorok stop of the run-through shows it |
| TOTK_COOP_SAVED_DEVICES | Zonai devices that stood there before the session, in both games | It deletes, and takes the first to connect for the host: must be rewritten first (code review 3) |
| TOTK_COOP_EN_SEQ | A copy that runs actions keeps its owner's step in a sequence | "Until judged" (2026-11-22); concerns the eight Bokoblins of the action layer alone |
| TOTK_COOP_SHARE_WORLD | Shared story and quest progress | Decided off: each player's story is their own (2026-11-25); boss phases and Koroks are shared on their own |

**Partly on:** the action layer (copies run their owner's actions) for eight Bokoblin names alone; their other kinds have
the same graphs and were never seen. Fused devices on a stand-in: by kind ([entity-sync.md](entity-sync.md)).

**Tried, no better or worse, kept off:** TOTK_COOP_EN_BONE_REQ (moved nothing drawn), TOTK_COOP_EN_NODES (worse: 1,586
frames off became 3,096), TOTK_COOP_EN_CHEM (its bit always read 0; the element touch that works is on),
TOTK_COOP_EN_POSE_EASE (a pop of 0.7 to 1 m), TOTK_COOP_EN_POSE_SCALE (on for the Gloom Hands; worse for every other).

**Not fixes:** switches back to an old, worse behaviour: TOTK_COOP_EN_BLAST_SEND, TOTK_COOP_EN_HOT_SEND,
TOTK_COOP_EN_ACT_PLAYS; measuring:
TOTK_COOP_EN_XLSET_COUNT.

**Written and never merged** (branches): claude/net-sim-6c0199 (Star Fragment), claude/animals2-slot0 (an animal's copy
eases the step after a run-on), task/coop-audit-fixes (one commit of 2026-11-29 over nearly every co-op file). Checkers
and test hooks by their titles: claude/zealous-ritchie-124ef4, claude/parts-hang-3ea00e, claude/check-uses-fix,
claude/rib-arm-fix, claude/test-spawn-device. Parked as not working: claude/coop-arrow-tail-wip.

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
128 (ENM_STARFRAG, a landed shooting star and its Star Fragment, coop_star.c). The next free number is 129. Every number is in `ENM_ALL`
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
