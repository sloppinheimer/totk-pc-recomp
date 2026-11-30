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
- **What the tester is told about a state comes from `tools/coop/status_report.py`, as it prints it** (2026-11-30: a report by
  hand had called two failed runs a match). A run is planned in it before it is made, with its kinds, saves, control and
  checks; a row is seen only by the tester's typed words; a session that did none of the work reads the result before
  the tester gets it. `known-bad` is the report it must catch.
- **One GPU slot.** Runs take the slot through `build\gpu-slot.ps1`; builds go through `build\build-queue.ps1`;
  every run is logged in the run ledger. The share of runs that answer their question is meant to be at least 90 %.
- **The lead hands out enemy message numbers** (below), and keeps this page current at every batch.

## Where it stands (2026-11-25)

Each area's how-it-works page is the detail; this is the summary. "On" means on by default. `main` was then at net version
50 (57 since 2026-11-30, the build after the hand play of stops 1 to 12), with the four batches of 2026-11-25 merged (each branch reviewed; the reviews found and had fixed about twenty
real bugs before merge, several of them crashes or security holes).

- **Enemies** ([enemy-sync.md](enemy-sync.md)). One game owns each enemy; the other shows a copy. Copies take their
  owner's pose, slots, AI actions (the Act carry), effects and sounds (the effect carry, ENM_PHYSFX), element touches
  (only while the owner's element is on) and shots (a copy's own Shooter calls are refused and the owner's replayed in
  its order). A take-over resumes each AI sequence at the old owner's step. Ambient spawns and items are rolled once,
  by one game ([one-roll.md](one-roll.md)); an enemy the game places on its own is announced as soon as it is made.
  The blocks that fall from the sky (JunkBoxMgr's Obj_SkyFallenBox) are dropped by one game too ([sky-drops.md](sky-drops.md)).
  Parts (Talus arms, Stal heads, Stalnox bones, Gleeok heads) are relation-keyed. The move tour has covered most
  overworld, sky and Depths families; the ones it can't reach go to hand play.
  - An Octorok's hiding grass (slot 7) is given to its copy since 2026-11-30; no run has met the case yet.
  - Since net 48: a projectile's own shots (the Mucktorok shark's beams, the King Gleeok's falling ice) are the
    owner's only; a copy's Shooter keeps its owner's reserve count (the Stalnox's thrown ribs);
    a copy's own Shooter sleep-all is refused; a copy's ride is cleared at every change of owner.
  - Since net 49: a placed enemy present in one game only (world flags differ) is shown there as its copy; a copy's AI runners are turned away from its first frame; drops and pick-ups on again; a rider is not a
    part of its mount (no more owner flapping).
  - Since net 50: slow motion travels with the enemy (its owner states its time rate; a copy slowed here asks its
    owner, ENM_SLOW); Recall on an enemy's thrown rock or shot is followed in every game (ENM_RECALL); a copy plays its
    part in its own game's story event; a boss's linked minions and the Phantom Ganon army
    are owned with their boss; a boss's broken weak points are broken in both games; the
    Demon Dragon is synced; a boss fight's phase flags are shared while both players are in its arena
    (taken only while this game sees the sender in the arena); the other player's arrows have
    their trails; a Link can flurry-rush a Ganondorf the other game runs (his perfect-dodge permission carried).
  - Late join and rejoin: what each sync gives a joiner is in [entity-sync.md](entity-sync.md); since net 50 the
    Koroks found in the session are sent too, and the session's destroyed placed objects and cut trees
    (the gone log), also applied when a player reaches a place loaded only later.
- **Players.** Each Link is shown in the other game by a stand-in that plays its owner's pose, clips, gear, effects
  and sounds. Each game says which map it is in (the world, or a shrine): a player in another map is left out of
  every distance rule and its stand-in hidden. Map markers show the other player by layer
  ([map-markers.md](map-markers.md)). Temple boss stages and the castle count as maps of their own too. Each link
  carries a generation, so a player who drops out and comes back restarts both games' streams cleanly. Story moments
  ([story-moments.md](story-moments.md)): each game states its Link's event kind, the other hides the stand-in through
  a cutscene, and a stand-in rides a placed lift. Each player's Sages are shown in the other game as copies with their ability effects, which
  its Link cannot use ([sages.md](sages.md); W17).
- **Animals.** Placed animals are one world (one game owns each). The sky dragons are shared on their rails, with
  their parts and back items, on by default since 2026-11-25
  ([dragons.md](dragons.md)). Birds and fish are one world too, area-made animals sent at their
  create mark ([one-roll.md](one-roll.md)), a catch on a copy told to its owner; Stal horses keyed to their riders;
  insects (within 60 m of a Link) and bird swarms too; the Light Dragon followed on the same rail. Since net 50: a
  wild horse tamed from the other game's herd, a player's own horse kept in its game, a horse left at a stable gone
  from both; animals notice the other player's stand-in.
- **World objects.** Contraptions, Ultrahand, glue and Zonai devices ([entity-sync.md](entity-sync.md); its last update
  2026-11-17, and no builder has worked on it since: beam emitters, batteries and hydrants untested, Recall and Fuse on
  placed objects not read, the census and the move tour don't cover contraptions yet), moved and
  destroyed placed objects (the object mirror), weather and time of day. The element sync (`coop_elem.c`, fire, ice
  and electricity on the world) is on.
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
  shrine platforms follow the lowest player id in that map. Rail platforms (4, in two shrines) are row O8.
- **Internet play** ([internet-play.md](internet-play.md)). Measured at an 80 and a 150 ms round trip with 1 % loss:
  60 fps, no blow lost or doubled. Since 401d1cfd8 a lost reliable message no longer holds its stream for a timeout.
  What is left: O14.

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

## Known gaps

Every gap a fix left open, so none is found twice. The lead keeps this list: a fix's hand-over may leave nothing open
that is not a row here, and a row goes only when the tester has seen it right in play, or has decided to leave it
(Decided, below). 
Every row has an owner and a next step in `tests/coop_owners.txt`, and `tests/coop_static_check.py` check 10 lets no commit through without (the tester,
2026-11-30: "The 'move on' thing creates gaps wherein nothing gets solved and you and I both forget about it until it hits us again."). Nobody
leaves a row for later: one that waits says for what. Nothing open stands anywhere else in this page.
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
| W14 | A camera sent as an arrow's fused material; one arrow told with two or three BombFruits | Seen 2026-11-30 (Talus, both games; the Pebblit plays and older records too, so not one of the nine fixes: the capture's rule is older, only the camera's place did it). Written, built, not run: the capture refuses what the receiver refuses (deny_name), and what a stand-in's item has fused, also after it was taken. No real material was lost by it: a material's entry carries the mark, never its arrow's; only a full table (32) could. The BombFruits [seen]: one is the arrow's; one, made with the second arrow of game 2's bow (Weapon_Bow_040, two arrows a shot) at the shot, is real and went off; one, taken just after the other player's bow was told as fused, is the stand-in's [by the time; its link was not read], and never went off | written |
| W15 | A drop vanishes for the player beside it when the player whose game runs it travels away | Decided 2026-11-30 ("It stays") and written, built, not run: told by the unload's reason (3 to 6), the owner lists it on until the player it names has it ([drops-and-handover-effects.md](drops-and-handover-effects.md) "A drop whose owner goes away"; check: away_check.py, which fails on play-20261129-hinox with `--look 4`). Items and weapons a player put there stay too. Also written: a game's own unload of a copy is no pick-up or destroy of the owner's. Needs net version 57: listing flags 32 and 128, OBJS kind 9's word 4, state flag bit 25. Not covered: a bomb flower, a carried box, a device, an autobuilt part, arrows (named in the document); delete reasons 7 and 10, which are not read | written |
| W16 | A shooting star is each player's own; the other player, coming to a landed one alone, gets no Star Fragment | Read and written 2026-11-30, on (coop_star.c; [sky-drops.md](sky-drops.md) "A landed star"): one game rolls it, the others show it, its tower of light too; whoever comes within the game's 25 m gets the fragment, and it stays for the session, one of it. Check: star_check.py. Run 2026-11-30 (build/star1130): player 1's star landed and waited, player 2 came alone (player 1 1,200 m off), one Star Fragment lay there in both games to the end, 197 s (read from the audits by hand: star_check.py judged nothing, exit 2, as player 2 came before the star had lain still for two lines). Not shown: that the star is still there for a Link that comes minutes later (the far unload of its actor is not read), that the tower asked for on a copy is seen | written |
| W17 | The other player's Sages are not there | Written 2026-11-25, read again against today's code and made safer 2026-11-30, on, never run ([sages.md](sages.md) "Read again"): no copy while this game loads or plays an event, none can be used (its offer is taken back), and its refused effects leave no stale handle. Check: sage_check.py. A run must show, with a Sage of the other player out: no crash at the first copy; "record not found 0" and "copies found in a follower slot 0"; what "offers taken back" counts | written, never seen running: a Sage comes out by the pouch alone |
| W18 | A Korok another player finds far off is found here too | Written 2026-11-30 ("Only if there"): found for who was within 200 m, in its map (by its own event once they are within about 70 m of it); nothing from afar, at a join or a load; the puzzle of one found without this player is not done here by the others ([puzzles-and-shrines.md](puzzles-and-shrines.md) "Koroks, only if there"). The first run (build/korok1) showed nothing: its save has every Korok found, which our read of Appear could not see (mended 2026-11-30). Run 2026-11-30 (build/korok3, PASS): both there, the event ran to its end in both and the Korok came out in both; found with the other 1,325 m off, the other got nothing and it was still hidden as they came. A brain's own request never came in 3 s: the event is asked for by name. Not counted: the seed. In that run the test hook asked for both events; a real lift was seen once (build/korok2, the second Korok). Check: korok_check.py; run: korok_test.ps1. Open: who waits at a carried Korok's friend with their own passenger unloaded (how a pair is cleared without it is not read); glued things and fire ask coop_korok_left (merged, never run) | written |
| W19 | Weapons and things made in one game alone, by a maker the census does not know | build/star1130: Weapon_Sword_103, 106, 108, 109 in player 2's game, by camp Bokoblins; build/root-both: a spear, two bows, a sword, Npc_Shiekah_Cane and a saddle in player 1's. Not read: whether a player sees any of it | open |
| W20 | The other player's Link shown 24 m off for a moment | build/talus-bomb, 2026-11-30: player 2's Link 24.42 m off in player 1's game at 62.9 s, moving 24.4 m/s, two snapshots (allowed 6.85). Not read: a put of the test, a throw by the Talus, or the sync | open |

### Fuse (coop_ent*, coop_elem.c, coop_contact.c)

| # | What a player sees | What is known | State |
|---|---|---|---|
| F1 | A device fused to a weapon shows off on the stand-in | Read and written: flame, frost, shock, rocket and wheel show their look; fan, beam, cannon, hydrant, spring, large wheel, homing cart and construct head are lit without the wind, beam, ball, water or turning, each with its missing fact (entity-sync.md "A fused device on the stand-in"). With ba56250c6 (fuse_dev_show) and d57a4fb57 (the node tick): merged together or it does not link | written |
| F2 | What a stand-in's fused material makes by another way than its Shooter may act in the other game | Every Expand* field is a Shootable and each of the 46 materials that has one is its Shooter's owner, and a field's link to its shooter is that Shooter's actor (main+0x1d1c0f0), so it is held, also one from the shared pool, which goes round the refused call. Of the ten chemical classes eight are not a material's, or their node does not run now (a flint's spark). Missing: the maker of main+0x36565f0 (main+0x1a503e0); a shot's own wind has no actor in it | written |
| F3 | A blow whose attacker is the stand-in | The game names an attachment's blow after its holder (main+0x1d19380). A contact whose striking object is the fused material, or its shot, is taken out (coop_contact.c); it stands alone, no other branch's line is needed. The stand-in's own weapon keeps the rules of its blows | written |
| F4 | A device fused to an arrow is off in the other game; a placed thing that has a replacement (bomb flower, fruit, snowball, icicle) fused by one player stays in the other's world now and then | Arrow: the copy is kept asleep 300 m under, so nothing of it acts, and its on state is not sent; a flight is under a second: for the tester to leave or ask. Source: the game kills it in the call that attaches it (main+0x475ccc), its replacement is on the item, and only a scan each 10 ticks saw the dying one. Its death is noted now and told as fused (coop_players.c, 9f032aa8d; not compiled, not run) | written |
| F5 | A rock fused in a place the other player has loaded far away stays there; a late joiner's fused barrel goes off | fuse_apply keeps a gone-log entry when the thing is not here or lies over 40 m from the fuser, a logged fused thing is deleted (ba56250c6), and the mark goes with the log to a late joiner (1235b67d6) | written |
| F6 | Tarrey Town, the pouch menu, a build part's glue as it is fused | All read (facts/player.md 9, entity-sync.md "Every fuse"). Pouch: the material dies with kind 12, told as nothing, and its name goes a second later: right. Tarrey Town: the shop makes the two as world objects from the pouch, so each is the one player's made object, seen by the other once held: nothing doubled. Glue: cut by no step of the Fuse that was read; nothing of ours waits for it. Missing: the call that cuts it | read |
| F7 | Zonai devices (and what is built of them) that stood in a world before the players met were in that player's game alone | One set now, nothing deleted: the second game's same things become the first's entities, its others are told, and what cannot be told apart stays until it is taken in hand (coop_ent_saved.c, entity-sync.md). What was put out alone between two meetings was not looked at again: it is now (written 2026-11-30). The two cases that were left do not exist: no save holds a device put out (every save key read, GameDataList; 442 saves), and one out of its range is made again by no code (main+0x5993d0's callers). Run: tools/coop/saved_test.ps1 two, one, again | written |

### Shrines and lightroots (coop_lightroot.c)

| # | What a player notices | What is known | State |
|---|---|---|---|
| S1 | A lightroot one player lights with the other at it is lit for both | Each game's own event is asked; nothing is sent of the save (puzzles-and-shrines.md "Shrines and lightroots, two players"). Run 2026-11-30 (build/root-both): player 1 lit it, player 2 10 m off got their own event, it is lit in both saves. Not shown: that nothing else of a save goes across (no control run, and both games played copies of ONE save: 30 entries ended the same in both and none was told apart), the case 60 m off, and the case of two different saves | written |
| S2 | A shrine with both players in it: each presses their own altar, one blessing each | Read: nothing to build, nothing is written for the other | read |

### Enemies (coop_enemy*.c)

| # | What a player sees | What is known | State |
|---|---|---|---|
| E1 | A Hinox in a fight sits down and gets up as if woken | Cause read 2026-11-30: at a take-over its brain's start puts the form Sleep and shuts its sight before the verb it asks, and the hold refused only the verb; a blow then woke it. 18 brains can do it. The form, stated by the owner, is given and put back (enemy-sync.md, the take-over; `held_asks.py` fails this play). Not compiled | written |
| E2 | A forest, snow or sand Octorok in a fight goes idle and forgets its target at a take-over | All 23 roots that are no SplitTiming read: 20 ask nothing at their start; these three do, from a Sequential's first child, and the rule of 2510138d3 let it through (the ask: build/night-moves/Octarock). brain_starting knows them now. Not compiled | written |
| E3 | A start's own forced verb 43 (frozen) or unforced 15 is turned away when the owner states another | Read: right as it is. The frozen test is asked only there and in the frozen module itself; a frozen owner states 43 and the ask then passes, so one turned away comes of a state left here since the other game thawed or put it down | read |
| E4 | With the Links apart an enemy's attack is cut short each time the game's own target switch is refused | The codes are in the log now: 7 refusals of one Hinox in the play of 2026-11-30 (code 10, the nearness rule, and code 0 three times each, code 1 once; a second or more apart but for one pair), never in a storm. Read: each refusal came from main+0x18669fc (step 2, key 8, a parked entry), whose only way in is main+0x1865a64, and that one does not go on while BSA+0x64 is 1 (busy), but for a reaction (BSA+0x26a8 is 3); it raises "transition desired" while an entry is parked. The adopter's two other callers are not those. So outside a reaction the sequence was not busy at the refusal, which cuts nothing itself: the raise comes at the parking, a frame or more earlier, as it does in a game alone, and ends when the refusal takes the entry off. Missing: how long the entry was parked before each refusal, so whether an attack was under way then; the parking (main+0x1bb16a0) is in no record, and hooking it needs the lead's word | blocked |
| E5 | A grab or an aimed shot of an enemy that fights the follower's own Link misses the leader's, in follow mode | Melee and a held tree land: the leader's Link was struck by the copy of a Hinox the follower's game ran, its target the follower's own Link (seen, play-20261130-hinox-sit); arrows of a Lizalfos the follower's game ran struck it too (seen, play-20261129-arrows, the build before the target fix). Missing: a grab. One record of a Like Like, Frox or Gloom Hands run by the follower's game while it reaches for the Links: the follower's Link takes no contact, so whether the leader's is caught by the copy is not seen | blocked |
| E6 | A Link put off a mount: its pose after it | The call is the Player's own: main+0x2787008 gets off with main+0xc448c8(rider, 1, 1) and then enters its own next state. Read too: the other way round, main+0x2787008 is where the Player itself gets off; it asks the Rider (main+0x592264) and gets off only if it rides, and takes a different next state if it does not. Missing: which Player node leaves the ride's state when the Rider component says it rides nothing and the Player did not ask; no put-off is in a record ("is put off its horse" in no kept log) | blocked |
| E7 | A mount the follower's game runs: the leader rides, the follower stands by | Read: the follower's own seat is refused before the owner is looked at; the leader's Link sits at once and its game claims the mount, so the follower's runs it for the claim's trip only, and stands by (coop_mount_rides) once it is the leader's. Missing: one play with a ride since 858789c9d (ride_check.py judges it) | blocked |
| E8 | A stand-in held by a Gloom Hand jerks on its hand; a rider follows its mount's bounce one frame late | The held one's seat bone is taken at phase 0 now, as a mount's (coop_mount_bind_matrix). The late frame is left: its fix needs the stand-in ordered after its mount's model phase | written |
| E9 | Donkey, sand seals, the wagon's seat | Read: every seat a Link takes goes through main+0x502e60 with type 1 (a stick's 2; a towed seal's 3, inferred), which is hooked; its 17 callers differ only in how they find the mount. So the donkey, bear and deer are ridden as a horse; a seal's rider has no seat bone (type 3 writes no bind) and is shown at its place in the seal's frame. A wagon's, raft's or train's seat (WagonSeat, 22 AsbObj and DgnObj actors) is on no enemy entry: whether a Link can take it is not read (the claim mask 0x101b leaves it out) | read |
| E10 | A copy with a charged bow bends and plays its draw; three Bokoblin kinds may draw twice | Read: the bend is the bow's own, from the same rate as its owner's, so it is right. Eight Bokoblin kinds run their own nodes too (the rate's nodes are not on the deny list); a draw those began is left alone. Two only if the copy's action begins after its owner's draw is told: rangedattack sets the rate 0 as it begins. The record shows it: two "on" of one draw in the copy's "ac" rows (check.py judges the sparks) | read |
| E11 | Settings the survey had on and a play had off | None is left: every switch of the enemy files is out (2026-11-30). The distance hand-over, which the survey turned off for a Lynel's and the Constructs' scripted pauses, is always on: a pause that finds the pausing game running none of them says nothing | read |
| E12 | A Construct's copy does not fall apart as it dies (likely others) | Its pieces are carried since ENM_DYNBODY, never run. Missing: one Construct's death in a play ("en: dynbody:" in both logs). A Hinox's was seen right by the tester (2026-11-30, build 858789c9d) | blocked |
| E13 | A Stone Talus is brown in the game that runs it and gray in the other | Cause read 2026-11-30: one node of its AI (ExecuteModelMimicGolem) paints it with the ground's texture, in a unit a copy never runs; its arms and the Pebblits the same way. Seen: the plays of 2026-11-20 and 2026-11-30. Its owner states the texture and the copy is painted by the game's calls, kept over a change of owner; check.py "texture" reads both models (enemy-sync.md; net version 57's EnState `tex`, no length changed). Measured for Pebblits, both running games, 2026-11-30: 59 in the owner's model, 4 (its default) in the copy's; one taken over asleep stayed 4, its take-over having resumed its utility graph past the paint (a new owner starts those graphs at their start now, and paints what its old owner stated) | written |
| E14 | A Link meets a ragdolled enemy's copy where it is not drawn | By the code: the put comes after the model phase, so the copy's bodies stay on its own clip (a Hinox's Die, up to 2 m off, the 1.8 s it lies there). Not seen in a play or a record | read |
| E15 | A blow's attacker is read wrong where its contact names none ("attacker TwnObj_HyruleCastleMerge_A_01_Far", 4777 m off) | Read: the attacker is handle B of a contact (+0x78) only while +0x94 bit 0 is set, else handle A (+0x60); coop_contact.c and coop_enemy_hitfx.c read B's actor without that bit and without the link's id, so a left-over reference names whoever has its memory. It decides: coop_enemy_outcome is not told how that blow ended, and a left-over naming a Link, an enemy or a stand-in would keep or drop a contact wrongly. Seen: six lines of the plays of 2026-11-29 and 30 (a Hinox's four with none, a Talus's TwnObj, a Lizalfos's MergedActorD100). Written in coop_enemy_hitfx.c and the checker's record (the bit and the id; with the bit clear the attacker is the striking object, main+0x1cd263c); coop_contact.c's other tests are gaps-fuse's, which has the reading | written |
| E16 | A Talus's thrown arm's copy leaves the hand late | It does not (`build/play-20261130-talus`): the check read the copy's body velocity, 0 on any copy put by its owner's states; every sample was off, 24 of 24, and the left arm's six too, which were not judged for a stand before them. By its places each arm's copy is on its owner's path at its lag, over 0.6 m off in one frame of a throw; the 13.59 m is a frame at 59000.13, the arms hidden as their owner's were prepared 23 m away. check.py now tells a shot's flight by its places (0 of 24 off; a copy left lying still fails: tests/coop_check_shot.py). Not the take-over, the lane or a first use | written |
| E17 | An arm's copy stood 7 s after its owner's had ended | It did not stand: both games' arms went to sleep in their reserve at 59004.3 and 59004.4 (actor state 6, death word set, 0.07 m apart) and lay so till the next use. The check asked for the death word half a second too early; it looks at the owner's next line now and does not count it | written |
| E18 | A blast on a Talus counts in the game whose Link shot it, not in its owner's | Read: an ore is an actor of its own; the Talus's damage step pulls the ore's own blast list ([ore comps+0x180], main+0x1cd0bd8, main+0x1cd497c), while blasts_filter (coop_contact.c) looks at the struck actor's own list and knows no ore (no role, no holder): so the copy loses the life and sends it (seen: no "a blast on the copy" line in either log). Meant by the design: the owner's own blast alone. Seen: the owner's copy of the blast took nothing in five of five, so filtering the ore alone would make the bombs do nothing: both or neither. It may be wider than the Talus (gaps-fuse's count of the kept records): an enemy the game runs lost life to the other's bomb in four of four on 2026-11-22, and nothing in six of six on 2026-11-29 and 30, one kind buried, so not proved; the copy's filter did take out eight bombs on a Molduga's copy, so the filter is not to be opened. Run 2026-11-30 (build/bomb1130): player 1's bomb took 25 of 25 from a Bokoblin player 2's game runs, 0.8 m off: bombs do hurt. For the Talus it is as it was. Run 2026-11-30 (build/talus-bomb): player 2's bomb inside the Talus's root: in its owner's game the blast took an arm off (ArmBreak_L, part materials 93 to 91), no life in either game (380); no line for the ore in either: it says nothing of the ore. Missing: whether the reaction reaches the owner's enemy. Logged since claude/gaps-fuse-d63084 1c2f451a3: "coop: contact: e17: this game's <enemy>" and no loss: refused after the list; no such line within 3 m of a "set off here": the reaction never came | blocked |
| E19 | Pebblits do not wake | Cause read 2026-11-30 and seen live (`build/play-20261130-pebblit`): asleep, a Pebblit's body is static and its graph looks for a Link only while its controller is on the ground; the take-over's warp (2026-11-23, made at a first claim too) clears the controller's contact, which a static body never finds again, so it is in the air for good. Since: no warp while the main body is static; the owner states a static body (EnState.cct 0x10) and its copy is taken over in the air, to land by itself; a saved static type goes back dynamic. Not the Link's gear: nothing is looked for at all in that state. check.py "asleep" fails the play (three of four; in `build/play-20261130-pebblit2` all four, the last one taken over) and passes the plays of 2026-11-20. Other sleepers: the one other sleep graph that asks for the ground, a Gibdo's, asks it for its slope fit alone, and its body is not static. Not run: what is open is whether the warp of a dynamic Pebblit's first frame leaves it a contact A Link on top cannot wake it either: the module looks for no one in that state (how a blow of 0 life would wake one is not read). The one that "stands" is in its sleep clip, upright, where its body slid 1.2 m as its take-over made it dynamic on the slope; its paint was skipped (E13) | written |
| E20 | A Molduga taken over in its leap gives its fight up in the air | Read and seen (build/play-20261130-molduga 60125, -molduga-six 60782): its fight's module reads slot 6 once, at its Enter; its owner's is a place (what it heard), stated as no one, so the new owner's was empty: a reset and verb 29, the brain's own ask, rightly let through by the hold. Since: a new owner in verb 6 with an empty slot 6 names whom the old one fought, else its own Link. held_asks.py fails both plays (an ask of 29, 46 or 47 within 1.5 s of a take-over in a fight); no other family gives up so in the plays of 2026-11-28 to 30. Open: a touch take by a Link thrown up by the leap | written |
| E21 | A Molduga's sand particles along its body as it swims are missing on a copy | Read and seen (the tester's marks of 2026-11-30 02:50:56, build/play-20261130-six): the key Move is a trigger on the XLink users' horizontal speed (the sound's on speed), set from the actor's velocity, which a put copy has none of: 24 by its owner and 2 on the copy. Since: a Molduga's and an Evermean's copy has its owner's speed on its users (coop_enemy_fx.c en_speed_give), so its own game makes the effect, with the body, ends it, makes it for a copy first shown in the middle, and goes on at a change of owner; nothing is carried. No other enemy has a trigger on a speed. Not covered: the state property that ends it while a Molduga is stunned. check.py fails on it | written |
| E22 | Built in from "Left off" on 2026-11-30, not yet shown on enough kinds: every near enemy's body drawn as its owner's, the empty slot 0, an Octorok's slot 7, the resumed step | Seen: the tester's play at the Molduga's place (build/play-20261130-six): 185,600 poses put, 99.2 % before the push, none of another number of bones, 49 KB/s at most, under 0.02 ms a frame; attacks armed on the copy in 100 % of the owner's frames and never without it; no pop seen; slot 0 stopped once in each game (an Electric Chuchu's Wait), at once. Only a Molduga, herons, small birds, a Desert Octorok and a few camp enemies were near. By reading: an enemy past 100 m or the 180 KB/s draws its own clips and steps between the two; from 40 m its owner's LOD may thin its poses. Run 2026-11-30 (build/pose1130): a Lynel, a Hinox, Octoroks: the drawn pose p95 0.024 to 0.05 m, 60 fps. The run as a whole: the Hinox PASS (six changes of owner, one at p95 0.165 m, up to 0.80 m off for five frames), the Lynel FAIL (E24, E28), the Octoroks FAIL (E23, E29, a fox's gait 94.4 %). Not run: Bokoblin and Animals_Horse_Mount. Largest step against the owner's (check.py now prints both, between the same two moments): the Hinox 1.415 m against its owner's 1.228 (A runs it) and 1.337 against 1.418; the Lynel 0.460 against 0.485 and 0.403 against 0.418; Octoroks 0.470 against 0.455 and 0.462 against 0.435; every insect under its owner's. Larger in three of the six, by 15 % in the Hinox: the frames between two poses (E32); check.py fails one over 1.1 times its owner's. The missing half: `tools\coop\survey.ps1 -Families Bokoblin,Animals_Horse_Mount -ExtraEnv 'TOTK_COOP_EN_TEST_POSE=1'`. An Octorok's copy let go of its grass within a second of its owner's (pa091bdf7b35166ef, 68720 and 68721; the other kept it in both). Asked: is the streamed copies' drawn pose within 0.15 m at p95 in every family, is their largest step's p99 no larger than their owner's, and is an Octorok's copy given its second grass ("is given OctObj_" in slot 7: not met) | written |
| E23 | An Octorok's body 0.3 to 0.4 m off for 3 s after it changes games | Cause read and proved on records in memory. A bone's record has bits the build of the finals reads (main+0x28408a0): both of 0x0c000000, its turn and place are not looked at; both of 0x03000000, its scale is not. The stream wrote a copy's floats and left its own clip's bits, and sent no scale. While a copy's game stood in its menu its clip had stopped at a scale 0.231 off 1, and its owner's had gone on. A parent's uneven scale moves and turns its child's place, which is the 8 to 17 degrees too. Proved: the 25 skeletons of the two memory snapshots of build/play-20261130-pebblit3, built so from their records, match their drawn finals to 0.0008 m; with the scale left out, or the bits left set, a Lizalfos is 0.164 m off. The scale goes with every pose now and the bits are cleared, also for a look's turn. That the one bad run of 2026-11-21 with scale sent was the bits is inferred. Compiled. The check that fails without it: check.py, the drawn pose after a change of owner (0.33 and 0.41 m in build/pose1130/Octarock) | written |
| E32 | A streamed copy between two poses: a Hinox's bone up to 0.80 m off in a swing | Read (build/pose1130/Giant, 68548.7): a pose each second frame; a frame on a pose is 0.01 m off, one between two up to 0.80 m, as the bone moves 2 to 3 m a frame and not at a steady speed. What is left of the 180 KB/s goes to the nearest enemies now, at a pose a frame (pose_full); twelve poses are kept, a key each 0.2 s either way, the run-on over 25 ms or more as before. Compiled. The check that fails without it: check.py "the copy's largest step from one frame to the next" (1.42 m over 1.1 times its owner's 1.23 in that record) | written |
| E33 | A stand-in's bone scale or turn may be left out of what is drawn | Read by gaps-enemies 2026-11-30: coop_standin_pose.c (its write of the records) writes the floats and leaves the record's bits, as the enemies' stream did (row E23: main+0x289620 clears them, & 0xf0ffffff). Not seen | open |
| E24 | A Lynel's weapon drawn or put away in one game alone | The check's: read in the record (build/pose1130/Lynel, pbba5089292f5b303). B claims the Lynel, A puts the bow away at 68332.579, hears the claim at 68332.591 and its sync draws the bow again at 68332.612, so B never had it to make. Older than net 57: 2 of 1,153 own draws and put-aways in 554 kept records are undone so, the other on 2026-11-20 (62 ms). check.py leaves such a pair out and counts it (given_up); the record reads 5 of 5 and its one finding is gone. The check that fails without it: tests/coop_check_shot.py | written |
| E25 | An insect's wing 0.17 m off on its copy | Read: the bone beats every 4 frames and a pose went every 2nd, so by the frame the poses fell on, the copy's beat or stood still (68324.97 to 68325.15 in build/pose1130/Lynel: the owner's 0.03, 0.22, 0.03, -0.17 m, the copy's 0.03). A pose a frame now for the nearest, E32. The check that fails without it: check.py's drawn pose p95 of Animal_Insect_H (0.17 m) | written |
| E26 | A camp Bokoblin's body drawn 1.6 m off at one bone for 3 s, once | The check's: read in the record (build/bomb1130, p965c2117291356fd, 68113 to 68120). Both games play BeNoisy, whose arm swings; the once-a-second lines compare two games 80 ms apart. The copy's bone 5 at clip clock 9.52 is 1.179, 1.250, 0.352 and its owner's at 9.5, five seconds on, 1.183, 1.250, 0.352. check.py compares at the same clock before it fails one (same_clock_bones; tests/coop_check_shot.py). Not new with net 57: no pose is in it | written |
| E27 | A copy's shot flies 21 to 144 degrees off its owner's, and starts half a metre off | The angles are the check's: thrown rocks after they hit something, where each world's bounce is its own (shot_struck; tests/coop_check_shot.py). The start is real. Measured over 578 shots of the kept records: a copy's starts on its launch place (0.00 m, at most 0.02), a held one's owner's 0.54 to 0.87 m from it. Read: a held rock's body moves with the hand (29.37 m/s logged at the owner's shoot), so at the release it is a physics step behind the actor's place, which the launch takes as its own (main+0x1d2df0c, component +0x100); a copy's held body is set to the hand, and falls there (16 m/s down logged). Asked of the lead: the owner's real start in the shot's message, given to the copy's rock after its launch | open |
| E28 | A Link's shock wave woken in one game alone | build/pose1130, Lynel: PlayerShockWave woken twice in each game with no match in the other. Not read | open |
| E29 | An Earthwake's effect not shown about the other player's stand-in | build/pose1130, Octorok: player 2's PlayerAttackGrave, one snapshot, 90.2 s. Not read; the Lynel's two casts were broken off and not judged | open |
| E30 | Not read by anybody but who wrote it | The reviewer did not reach: the pose for every enemy (00727ba72), the Octorok's slot 7 (6a5f79492), coop_elem.c, the rest of F3's contact change; the Korok fix (96b792b39 to e03888d9f) was read by the lead alone; the lead's own switch removals (TOTK_COOP_MAP, TAGS_INFRAME, the stubs) were not compared by object code | open |
| E31 | What the reviewer left as low | A peer with a changed client can claim a gone player's world and end kept drops (coop_players.c LEFT_HELLO); an OBJS kind of 10 or more is taken as a listing (older); whether a reason-0 delete's children write a save mark (engine.md 4.6, +0x118) is not read | open |

### Decided: left as it is

- Two players fuse the same thing in the same moment: both keep one (the tester, 2026-11-29).

### Set down elsewhere before, and forgotten there (2026-11-30)

They stood under "Open items", "Parked" and "Open risks", which nobody worked from.

| # | What a player sees, or what is missing | What is known | State |
|---|---|---|---|
| O1 | Two players fight: an enemy that stands idle and is noticed by the other player only | Left of the two-player fight ([two-player-fight.md](two-player-fight.md)), 2026-11-25 | open |
| O2 | Two players fight: the struck flinch; enemies whose AI reads the camera | Left of the two-player fight, 2026-11-25 | open |
| O3 | What the move tours found | [move-tour-findings.md](move-tour-findings.md), handed to builders who have ended since; which of it is still there is not read | open |
| O4 | To be seen: the shrine exit with one player inside, a Like Like's confusion, archers' fruit arrows, thunderstorm strikes, an Octorok's second grass | Waiting for the tester's eyes since 2026-11-25 | open |
| O5 | A boss chest opened by two players in one second | work-log.md "The press, read 2026-11-25"; set aside by the lead as rare | open |
| O6 | The Seized Construct's devices | [boss-fights.md](boss-fights.md); parked by the lead 2026-11-25 | open |
| O7 | The Queen Gibdo's fall | [boss-fights.md](boss-fights.md); parked by the lead 2026-11-25 | open |
| O8 | Rail platforms in two shrines (four of them) | Parked by the lead 2026-11-25 | open |
| O9 | Dungeon069's floating water tap | Timing only, one shrine; parked by the lead 2026-11-25 | open |
| O10 | The Yiga reveal | A guess ([story-moments.md](story-moments.md)) | open |
| O11 | Whether the other player's stand-in presses a shrine's floor plate | Not read | open |
| O12 | Contraptions: a census of their parts and device states, and a scripted tour | The tester, 2026-11-25: "last I checked it was in a decent state": later | open |
| O13 | World spawners not synced: birds, fish, insects and fairies, rupee rabbits, travellers and merchants, Brightbloom buds | [world-spawners.md](world-spawners.md), read 2026-11-28 | open |
| O14 | Internet play: a Talus both Links stand on changes owner more often over the link; the census at 150 ms is unread | [internet-play.md](internet-play.md) | open |
| O15 | More than two players | Not started | open |
| O16 | A copy's clip across its game's stand: its blow can land a second late | Seen in the third step 4a run; `nodes_follow` (c652409e) came after, not run for it. The checker leaves such a clip out | open |
| O17 | What slots_apply and the copy's look writes leave in an enemy that changes games | Named as a risk (B.39); one left-over mended, the others not searched | open |
| O18 | Hits "inconsistent" in a play | The tester, B.39: never explained | open |
| O19 | A copy's AI reads its own game's target and ground | Named as a risk: what of it a player sees is not read | open |
| O20 | The smoother animal copies | Read by its builder 2026-11-30: nothing of claude/animals2-slot0 goes onto main. Its cause was measured on three insects before run_off; on 52 stuttering copies it would act on 148 of about 1040 spikes, on build/pose1130 27 of 28 insects are under the bar. Both its checker changes were wrong, not loose: the misses they hid are real (D153) | read |
| O21 | The big audit commit | Branch task/coop-audit-fixes, 2026-11-29: which of it is a fault still in main is not read | open |
| O22 | Checks and test tools never merged | claude/rib-arm-fix, check-uses-fix, test-spawn-device, zealous-ritchie-124ef4, parts-hang-3ea00e, take-mode, animals-gate1-mine, coop-arrow-tail-wip | open |
| O23 | What the other documents hold as not run, not read, not covered or parked | Gone through 2026-11-30: 857 notes = 40 called settled (16 on a document's word, 12 on a commit not run when it was made: not settled, to become rows) + 132 a row already + 685 in the D rows, per file and per line in its hand-over. By marked lines and the lines beside them, not the documents whole: a note in other words is missed. Each D row is still to be read against today's code; world-spawners.md and two-player-fight.md contradict the code or themselves (D93, D120) | open |
| O24 | A fox made in one game alone | Three times in the behaviour runs of 2026-11-26; left out of its builder's list, found by them 2026-11-30 | open |
| O25 | A horse's effects missing on its copy | Two of them in the same runs; left out of the same list | open |
| O26 | Insects, herons and hawks stutter on their copies | Told 2026-11-26 as one shared cause: that was three insects' copies before the run-on's bound (coop_animal.c run_off); no bird's spikes were looked at. The chase set-up's insects and a heron (r91bcf973) were left as "not mine unless asked" | open |
| O27 | A horse's slot 0 runs empty at a take-over | build/horse-reset, recounted 2026-11-30: all 19 owner-empty lines come right after that horse's copy-empty line, so "owners show it too" (told 2026-11-26, and in the run ledger) is wrong; 48 of 80, not 47; the word reads 638 at the onset where the reset-all would leave 200. The log has changes alone, so "copies only" fits and is not proved. The stop since refused for a copy (799d0d4d5) rests on build/horse-slot1, not on this | open |
| O28 | A bird's effect word told late to a copy made late (ENM_XLREQ) | Never shown: both runs void, the herons never fled | open |

### What the other documents held (2026-11-30, animal2-builder; 685 of 857 notes are these rows)

The rows say what the documents say, most of them of 2026-11-24 to 27: whoever takes one reads the code of today first.

| # | What a player sees, or what is missing | What is known | State |
|---|---|---|---|
| D1 | A story boss and its arena are there only for the player whose story placed it | Read (boss-fights.md #1): placed actors are never announced; 16 placements hang on BSA_ForbidCalcEventName, which nothing handles; Gloom Spawn and Demon Dragon likewise. Missing: a way to show a placed boss in a game whose story did not place it (boss-fights.md 12,53,91) | read |
| D2 | The Deku Tree's and the last dungeon's Gloom Spawn fight as two fights | Written 2026-11-25: kind_of takes both names. Never run. Missing: one play of either fight: the line 'a story Gloom Spawn, taken as one enemy' in both logs (boss-fights.md 14,53) | written |
| D3 | A temple boss's weak points (Colgera's boards and ice) break in one game alone | Written 2026-11-25: a break is told by the enemy and the entry's index (OBJS kind 6). Never run. A part no relation keys is counted. Missing: one temple boss play: 'weak point:' lines, and 'sent by its place' (boss-fights.md 15,67,85) | written |
| D4 | Yunobo breaks Marbled Gohma's leg in one game alone | Read: the legs are no actors; nothing carries a break. Missing: which state of the boss holds a broken leg (boss-fights.md 70) | read |
| D5 | Ganondorf's second form, the Demon Dragon and the Phantom Ganon army | The Demon Dragon is taken as an enemy (written, never run); the Miasma form, the change of phase and the army were never run; a stand-in on the Light Dragon is drawn off the viewer's dragon. Missing: a save at the finale (boss-fights.md 16,42,90,93) | open |
| D6 | A perfect dodge slows the enemy in the dodger's game alone | Read: the swift-attack bit is carried; that the rush itself is carried to the game that runs the enemy is not. What slows the enemy is unread (facts/enemies.md 7.7). Missing: what the rush writes on the enemy (boss-fights.md 16) | read |
| D7 | Boss copies stray: Mucktorok's shark 7 to 22 m off, the Queen Gibdo 180 m, the Gloom swarm missing for 100 s | Seen in the tours b4 to b13. The later tours of 2026-11-26 still fail on SharkFin (night-moves/DungeonBoss_Underground). Missing: what wakes or binds the shark again; the Gibdo's warp; why one game has no swarm (boss-fights.md 17) | open |
| D8 | A stand-in stands in a boss's entrance scene | Read: SageOf*_BossAppear and BossBattle_Common do not hide it, the DmT_*_BossIn/Out do. Missing: the two names in the hide's list, or why not (boss-fights.md 18) | read |
| D9 | Colgera, the Seized Construct, a lone Phantom Ganon and Ganondorf were never judged as a fight; the Phantom trio can have three owners | Test spawns alone; both Links fell at Colgera's place. Missing: a place each can be fought at; whether the trio's meta AI needs one owner (boss-fights.md 24,34,38,40,41) | open |
| D10 | (a checker's gap) What the census cannot see | An actor without its pool record is not noted; placed objects loaded before the census began (b8's barrels) log no make; a copy under one audit second; B's own drops of a broken box have no line. Missing: whether any of these hides a miss a player saw (census.md 5,40,65; internet-play.md 280; move-tour-findings.md 59; sky-drops.md 330) | open |
| D11 | (a checker's gap) The players' census: no element state, ride or being eaten as a cause; a stand-in's own usual lag and bone count unknown | Named 2026-11-24 and 25; the targets are the enemies'. Missing: one record of a play read for the two numbers (census.md 9,12) | open |
| D12 | (a checker's gap) About 420 single census rows of kept records were never read | 157 animals, about 65 the mirror's, about 200 unread; contraption copies carry no maker line. Missing: the records of 2026-11-25 are gone from build/: only new ones can be read (census.md 65; one-roll.md 159) | open |
| D13 | (a checker's gap) The end of held effects (loops) was never judged on real play | 'q' lines written since 2026-11-25; no record with them was read for its share or its false findings. Missing: one record read (census.md 26) | open |
| D14 | A copy eats its camp meal with no meat in hand | Written 2026-11-25 (ENM_HOLDKID), never run: the copy's make comes seconds late from the repeat; the holder entry's create and whether the delete hook lets a copy's meat go are not read. Missing: one camp meal in a record; Item_Meat_01 is in no FAIL of the 2026-11-26 tours (census.md 42,44,61,62; internet-play.md 270) | written |
| D15 | (a checker's gap) en_bench passes on the sync's own tables, not on check.py | enemy-sync.md says check.py is not run by it; en_bench.ps1 names check.py three times now. Missing: whether it passes on its verdict (enemy-sync.md 752) | open |
| D16 | (a checker's gap) More than two games are never compared | check.py and the census pair A with B; the test placements assume ids 1 and 2; the relay. Missing: waits for O15 (entity-sync.md 636,638) | open |
| D20 | A stand-in of another character wears bare pieces, no refitted armor | Read: copies of the 332 refitted packs could be made; not done. Missing: the tester's wish for it (character-mods.md 140; playing.md 66) | read |
| D21 | A stand-in of a mod character: its eyes may not move; two characters with one letter may mix materials; a weapon only the mod adds is not shown | Read 2026-11-08, not tested. Missing: one look at such a stand-in (character-mods.md 143,145,147,149) | read |
| D22 | Character mods: rar and 7z archives, a real download, the tab's switch, three players, the Riju mod's weapons and Gerudo Town, code mods, release installs | Named as not tested or not possible. Missing: each needs one try (character-mods.md 150,151,196,219,231; playing.md 67) | open |
| D25 | The sky dragons shared between games | Built, never run (2026-11-25): one owner per dragon, the ride, parts and back items, the Light Dragon. Missing: one play with both at one dragon: 'dragon:' lines (bodies' order, ride, dr_items) (dragons.md 59,87,89,90,147) | open |
| D26 | A dragon's taken parts come back or double | Not covered: a reload in the session; a part an arrow's copy hits; a back item knocked loose; a Blood Moon; which place the save keeps; free flight and the quest's rails. Missing: each is unread (dragons.md 23,25,30,75,107,119,120,121,122,123,159,161) | open |
| D28 | What becomes of a bomb flower, a thrown thing that is no item, a carried box, when its owner goes | Written in drops-and-handover-effects.md as 'goes'; a bomb flower's new owner would run it as its own [guess: armed anew]. Missing: named in W15's row too; whether the tester wants them kept (drops-and-handover-effects.md 157) | written |
| D29 | An effect an old owner begins in the last frame before a change of owner is missing in the new owner's game | Read: there is no emit path for an enemy this game runs. Missing: whether a player sees it (drops-and-handover-effects.md 197) | read |
| D30 | A copy that holds something keeps it, or a thrown enemy's copy strikes a Link after it lies still | What consumes the lifter's fall request, what ends a bound Liftable, and what takes it out of 'thrown' are not read; a copy left thrown is logged and left. Missing: those three reads (facts/enemies.md 10.5) (enemy-sync.md 205,210,230,231,232; facts/enemies.md 1137,1151,1156,1157) | open |
| D31 | A bomb, fire, shock or device of this player on a copy may count twice or not at all | Not read whether it makes a contact. Missing: the contact path of each (with E18) (enemy-sync.md 340) | open |
| D32 | A change of owner at a paused game takes about 0.8 s, a stand under 0.75 s changes none | Derived, not run. A partial ragdoll is left to itself. Missing: read off a play record's 'stood' lines (enemy-sync.md 449,479,480) | open |
| D33 | A taken-over enemy slides with a still clip (its rate put back) | Written 2026-11-18, in the build since; seen only as the fault. Missing: 'plays at rate ... again' in a play's log and no slide beside it (enemy-sync.md 503) | written |
| D34 | Stal Bokoblins' roar and other Act effects are short on the copy | ACTXL on: 43 and 20 of it, 30 and 15; the rest of the shortfall is not read. Missing: the rest (enemy-sync.md 637) | open |
| D35 | What an enemy drives (a build moved by its root alone) | The root-only drive was never run after the first carry run shook. Missing: a Yiga rider's or a captain's build in a play (enemy-sync.md 687) | open |
| D36 | The five slots, the light interrupts and the form key of the action layer | The page says built and not yet run; the layer is on for eight Bokoblin names and was played on 2026-11-30. Missing: their counts in a play's log (PLAN.md 317; enemy-sync.md 824) | open |
| D37 | An arrow stuck in a target, in flight or landing has no field of its copy | Read: none of them reads the draw's rate; left as they were. Missing: whether a player sees a difference (enemy-sync.md 842) | read |
| D38 | Two Links at one mount: one rider, one owner | Written 2026-11-29 (d880831a0), compiled since, never run after 858789c9d. Missing: E7's play (enemy-sync.md 858,859,865,874,875,877) | written |
| D39 | A Link on a mount as seen by the other: a bear, a deer, a Like Like's or Frox's mouth, dying on it, a jump up to the seat as it mounts | The same path, never seen; the jump is a guess. Missing: one ride each (enemy-sync.md 888,889,897,898; facts/horses-animals.md 213) | open |
| D40 | An animal goes to the farther player, or is freed for good, at an offer nobody takes | Written 2026-11-25 and 26 (AN_GAIN_M, ENM_AN_LEFT); seen only as the fault (Fox_A). Missing: an animal's 'own:' lines in a play (enemy-sync.md 932) | written |
| D41 | A copy's shot with a target that is no player, or one this game cannot link, rains in one window | Read (shot-targets.md): counted in 'not found here' and 'refused'; +0 of the link and the beam's +0x90 are guesses. Missing: the count in a King Gleeok play (shot-targets.md 27,51,59,65) | read |
| D42 | A King Gleeok's ice pillars and lightnings stand at other places in the two windows | Read: the copy's beam rains its own. Never run. Missing: the tester's word whether it is bad enough (shot-targets.md 62,64,66,67) | read |
| D43 | What ends a copy's freeze, its shock stun, its burn: conditions on enemies | facts/elements.md 4: what clears the frozen bit, who sets frozen-in-ice, durations and per-tick damage are not read. Missing: those reads (facts/elements.md 212,215,311,312) | open |
| D45 | A box or rock one player moved is back at its place, or moved, after the mover left or unloaded it | Read in part: the touched entries are told to a joiner only while the mover's game has it loaded; what the game's own reload does with it is not read. Missing: that read (entity-sync.md 34,35) | read |
| D46 | A build cannot be made in the other game (no Autobuild object, a map member) | Read: not shown, tried again after 2 to 30 s. Missing: 'not shown' in a play's log (entity-sync.md 187) | read |
| D47 | A device striking an enemy counts in both games | [open] in entity-sync.md: left to the device's game it would do nothing when that game has not loaded the enemy. Missing: a rule for who counts it (entity-sync.md 232,234) | open |
| D48 | A copy that burns may not come to the state of its owner's | Not shown by reading that ignite or put out alone does it. Missing: one burning board in both windows (entity-sync.md 251) | open |
| D49 | A fuse's look and its going off: the copy asleep in some frames, a doubled item, a pick-up of a fused weapon, a fused bomb's place, a material's field as it bursts, a shop's item | Guesses named in entity-sync.md ('Every fuse'); the doubled item of 2026-11-29 left by a delete call that declined. Missing: each is one look; the eight votes of a delete (facts/player.md 9) are not read (entity-sync.md 316,317,319,371,372,381,397,403,409,412,414,416; facts/player.md 457,469,479,494,495,502) | open |
| D50 | A device fused to what a stand-in holds is lit and does nothing: fan, beam, cannon, hydrant, spring, large wheel, cart, construct head; no fire or ice of it on grass, water or a crate | F1; each device's missing fact is in the table. Missing: the tester's word which of them are missed (entity-sync.md 413,444,448,452,453,454,455,456,457,458,459) | open |
| D51 | Two players each break the same thing, or an enemy's shot breaks a crate far off, in one game alone | Read: a source that cannot be read is left alone; a shot whose contact names no enemy is not carried. Missing: the counts in a play's log (entity-sync.md 548,555,556,557,559,560) | read |
| D52 | (load) The walks of the actor pool each frame: cost never measured before the change | An estimate in entity-sync.md. Missing: nothing a player sees today: 60 fps in the plays (entity-sync.md 646) | open |
| D53 | Beam emitters, batteries and hydrants of a build in the other game; Recall and Fuse on placed puzzle things; shrine devices | Not known (playing.md, PLAN 'Where it stands', puzzles B and C); a hover stone's range, what drains a battery and breaks it off are unread (zonai.md 8.5). Missing: O12's scripted tour, with these named in it (facts/zonai.md 616,632,637,898; playing.md 60; puzzles-and-shrines.md 98,99) | open |
| D55 | Game 2 is sent back to where game 1 was before a travel (two loads) | play_next sends game 1 alone since 2026-11-27; the rule (no long put to a place older than this game's own travel) was never written: coop_follow.c has none. Missing: the rule (follow-mode.md 9,342) | open |
| D56 | The follower is put into a body again and again when it is held partway | Review of 1948b89ac: an end within 0.2 m of both is neither a take nor a miss, so no back-off. Missing: count such an end twice in a row as a miss (follow-mode.md 346) | open |
| D57 | After a hit that knocks it over, the follower is pulled away from the leader again | Read: 8 of 17 long puts were taken back; the ragdoll is the first candidate. Hits are out for the follower since ecd039548 (2026-11-28), so it can come from a fall or an explosion alone. Missing: whether a follower that takes no hit can still ragdoll; the logged line was never written (follow-mode.md 92,146,156,167,171,174,181,192,196) | read |
| D58 | Follow mode: facing between puts, aiming, scope, abilities, climbing, gliding, the name tag over the hidden stand-in | Not covered (follow-mode.md). Missing: the tester's run-through meets them all (follow-mode.md 357,361) | open |
| D59 | The follower's Link and blasts, elements, grabs, other enemies than those of the test | Not tested; whether a contact list carries entries that are no attack is not read. Missing: with E5 (follow-mode.md 378,379) | open |
| D60 | Two games' scripts start apart by 2 s in a scripted run | TOTK_COOP_TEST_SCRIPT_SYNC can pick two different whole seconds. Missing: a test's fault, none of a play (follow-mode.md 94) | open |
| D61 | Over the internet: a Link's pull on a Talus, late drops, stalls at burst loss | O14. Built and not run: the touch read from the newest state (owner_touch); not measured: a link with a capacity limit; the send rate line in a game. Missing: one play over a real link (internet-play.md 118,142,153,207,215,224,226,228,244,247) | open |
| D62 | Rows of the 150 ms census never read: a stand-in's shield made again 6 times, 16 bare arrows, a camera taken for a fused material | Written 2026-11-25, never run; Weapon_Shield_004 is still in the FAIL lists of five tours of 2026-11-26 (Keese_D, Lizalfos_D, Lizalfos_Dark, Lizalfos_PopUp, Wizzrobe). Missing: whether those five are the same; the stand-in's shield is W14's camera refusal too (internet-play.md 256,261,266,271) | written |
| D63 | The other player's marker by layer on the map | Written 2026-11-24, 'not run: the tester judges it'. Missing: a look at the map with one player in the Depths (map-markers.md 23) | written |
| D64 | The others' arrows have no trail in flight | Written 2026-11-25 (arrow_trail), never run; the branch claude/coop-arrow-tail-wip is parked as not working; what sets the two flag words is unread (player.md 8). Missing: a look at an arrow in flight (facts/player.md 354,356; playing.md 80) | written |
| D65 | Menus of the other players are not shown | playing.md 'Not yet'. Missing: the tester's wish for it (playing.md 80) | open |
| D70 | An arrow or a thrown rock shown in one game alone (Construct, fort Talus, Moblin, Lynel, Keese) | Tours of 2026-11-24 and 25; some covered by later fixes and not rerun. The tours of 2026-11-26 still fail on NormalArrow (Bokoblin_Bone_D, Golem_Fort, Keese_D, Zonau_Robot) and Rock_Weapon (Bokoblin, Golem_Fort, Horablin_D, Lizalfos, Toby_D, Zonau_Robot_D, Zonau_Robot_S). Missing: those records' lines (move-tour-findings.md 22,26,27,28,29,30,31) | open |
| D71 | A Gloom Spawn's arrows in one game alone: 120 shots dropped for want of a copy | Read: the shooter is an enemy B ran and A had not; named in the log since. GanondorfArrow is in no FAIL of the 2026-11-26 tours. Missing: the line 'dropped: no copy of it here' in a Gloom play (move-tour-findings.md 32) | read |
| D72 | A Beamos beam, a fruit's burst, a Wizzrobe's thunder in one game alone | Not read or covered in part; BeamosBeam still fails in night-moves/Zonau_Robot; ElectricalFruit and ThunderRodLv1Thunder are in no FAIL of 2026-11-26. Missing: the Construct's beam (move-tour-findings.md 23,24,25,26,44,45,46,47) | open |
| D73 | Talus arms, Stalnox ribs, Stal heads: a part living, asleep or made in one game alone | Fixed 2026-11-25 (ac106b6e9, b58a53d39, 65afd7e58), not rerun at that time; Enemy_Giant_Bone_Rib still fails in night-moves Giant_Bone and Giant_Bone_Night. Missing: those two records; a head out 14.8 m off with no line (Giant_D) (move-tour-findings.md 35,36,38,51,52,56,57) | open |
| D74 | The Flux Construct's blocks in one game alone | Read and written 2026-11-25; Zonau_BlockMaster_Block still fails in night-moves/Zonau_BlockMaster_D and _S of 2026-11-26. Missing: whether those records have the fix (move-tour-findings.md 64,65) | read |
| D75 | A tree felled in one game by an enemy's swing or a strike | W1, W3, W13 for a pulled or burnt tree; a Stalnox's swing fells different trees in the two games (still in night-moves/Giant_Bone_Night). Missing: whether W3's 'uncut' covers a tree an enemy's copy breaks (move-tour-findings.md 63) | open |
| D76 | A barrel blown up in one game alone | Read in part: the element sync's 'detonated (mine)' in A, nothing in B (21764 s); what set it off is not read. Missing: BarrelBomb2 is in no FAIL of 2026-11-26: a play with barrels (move-tour-findings.md 59) | read |
| D77 | Effects and voices its owner makes and the copy does not: Evermean, Gibdo, Horriblin, Wizzrobe's hands, Constructs' sensor, Gloom's tentacles, Keese's flap, Lynel's roar, Lizalfos | Counted 2026-11-25; the AS bridge, the trigger pass and ACTXL came after. Still failing 2026-11-26: Move_Water (Treant_D), Vo_Damage_S (Moriblin_Bone_D), Flap (Gerudo_Underground), Wait_Suck (Lizalfos), PowerStedy (Zonau_Golem), ZonauPower_Steady (Zonau_Robot_D), JumpTurn (Mogurudo). Missing: those records; 'missing' by family in the tester's run-through (move-tour-findings.md 58,73,77,78,79,81,82,83,84,86,87,88,90,91,92,93,360,480) | open |
| D78 | A Yiga rider's vehicle strikes its own rider on the copy; it hangs in the air | Read and written 2026-11-25 (carry hold), not run; night-moves/Assassin_Rider's owner did nothing on any forced verb, so it judged nothing. Missing: a placed Yiga rider in a play (with D35) (move-tour-findings.md 89) | read |
| D79 | Enemy effect and voice fixes of 2026-11-25 to 27 written and never seen: the AS bridge, the Act word before the current one, a command of a frame, a clip's phase by id, the node emits (Lynel's roar, an Aerocuda's tornado), a burrower's frozen slots, the footprint's refusal | Each is in main and compiled; most have a count in the log. Missing: the counts in the plays of 2026-11-30 (move-tour-findings.md 113,125,145,146,157,166,207,208,217,218,221,249,275,295,297,351,368,376,396,403,449,457,482,489) | open |
| D80 | A voice or effect missing at a change of owner between two running games | Every change in those runs was a paused offer; a hand-over with both running was not seen. Missing: the plays of 2026-11-30 have such changes (move-tour-findings.md 233,234,235,236,238,242) | open |
| D81 | A Stalnox's carried part jumps 0.5 m for one frame on the copy | Parked 2026-11-27 after six pairs: the writer is not named; the hand bone's place at the attach is not sampled. Missing: that sample; branch claude/rib-arm-fix holds the test log (O22) (move-tour-findings.md 405,432,433) | open |
| D82 | A clip runs past its owner's empty slot 0 (attacks of Stal enemies, a Chuchu, a Lizalfos) | Built in since as the slot-0 stop (b889a34df, E22). Who empties the owner's slot is not read; for horses the rule is 799d0d4d5 (O27). Missing: E22's play on more families (move-tour-findings.md 459,464,472,475,476,477) | open |
| D83 | Records kept by an actor's address alone can be taken by a new actor there | Fixed for copy_as_make and the Act part (generation). Not read: coop_enemy_act.c jp, coop_enemy_arm.c sw_open, coop_enemy_copy.c kc, pk_own, pk_took, coop_enemy_fx.c rag_copy, coop_enemy_pose.c bb_cell. Missing: those seven read, as W10 did for the world objects (move-tour-findings.md 377) | open |
| D84 | A Construct Captain's glow is 1.9 s late on its copy | Not moved by the phase carry; why is not read (PowerStedy still fails in night-moves/Zonau_Golem). Missing: that read (move-tour-findings.md 370) | open |
| D85 | A copy makes one sound its owner does not (Wait_Suck), a dance voice is missing 97 m off, an insect or a pawing unpaired at a take-over | Single cases, not read. Missing: seen again in night-moves/Lizalfos (Wait_Suck) (move-tour-findings.md 250,252,277,278,319,320) | open |
| D86 | Families no tour judged: 17 left to the hand play, the hidden Chuchus, Keese_D and the Gleeok skipped | night-moves of 2026-11-26 has records of all but Assassin's, Zonau_Robot_Lookout_D and the spawn-only kinds; whether the wake reaches a hidden enemy is not known. Missing: which of those records are void (move-tour-findings.md 9,491,492,493,495,496,501,502,503,504; move-tour.md 142,159) | open |
| D87 | A move tour cannot show what an attack looks like, its approach, a picker's action, a rain made under an actor's own name | By design of the tour; the Gleeok's ExternalChangeRequest and 'made under its own name' counts were never written. Missing: the tester's eyes (move-tour.md 56,112,124) | open |
| D88 | The fort Talus shows nothing on three forced steps; what a bare verb 138 needs; a Moblin's catch is not told from a free animal; the Yiga rider has no place | survey-coverage.md, 2026-11-26: tour gaps, read in part. Missing: a step's own put of the Links (survey-coverage.md 55,57,59,61,63,65,69,72,74,76,77) | open |
| D89 | Enemy kinds no place covers (25 whole kinds), story bosses' names not read | survey-coverage.md lists them. Missing: which of them the tester's 71 stops miss (survey-coverage.md 44,46) | open |
| D90 | A Talus's arms are not repaired within the first 83 s of game A's run, B's are | Seen in five runs with a forced throw; why is not read. A's forced verb rewrites the requests. Missing: a play with a Talus: does it repair in both (survey-gate.md 63) | open |
| D91 | Items rolled before the Links met, or 400 m apart, are there twice; a walked-away item unloads under the other | Read (one-roll.md). Where the manager's tracked place comes from is inferred. Missing: the tester's word whether it is seen (one-roll.md 72,73,75,76,112) | read |
| D92 | The ambient items' announce up to the send was seen, shown in both was not | roll-items3 (2026-11-24): none lay near a Link. The records are gone from build/. Missing: an ambient sword both walk to in a play (one-roll.md 163) | open |
| D93 | Foxes, birds, fish, insects and Kokkos made in one game alone, or a swarm angry at one | Written 2026-11-25 (AN_SMALL, on), 'not run'; O13 says unsynced, coop_animal.c has had them since: the two pages disagree. A Kokko's blow that hands it over is not counted. Missing: world-spawners.md's row against coop_mount.c small_animals; O24's fox (one-roll.md 124,126,161,170; world-spawners.md 26) | written |
| D94 | Rupee rabbits, Brightbloom buds, fairies, sky gulls, travellers: each player's own | O13; how each is made is not read. Missing: the five reads of world-spawners.md 'Open questions' (1 is settled) (world-spawners.md 28,29,66,246) | open |
| D95 | A wild herd is made in both games | coop_mount.c hooks the herd make; its coverage was not read. Missing: that read (world-spawners.md 32) | open |
| D96 | A cap on how many of a kind live cuts a copy in one game alone (LimiterActorCountMgr); Death Mountain's rocks | Not read; none found by name. Missing: the manager's read (world-spawners.md 39,248,250) | open |
| D97 | A storm's strike comes twice at one spot, or a held game has no strike of its own | Run 2026-11-28 (28 strikes paired). Not shown: a held game's metal strike, the echo rule, the guard; what made the second strike is a guess; the storm machine's own state is not decoded. Missing: a storm at metal gear in both games (facts/elements.md 314; world-spawners.md 110,134,138,173,174,175,176,193) | open |
| D98 | A sky block moved by the other player's Recall or Ultrahand, or with three players, or beyond 400 m | Not covered (sky-drops.md); the 600 s guard and the send-back of an armed drop never ran. Missing: none has been met (sky-drops.md 83,84,86,87,89,158,164) | open |
| D99 | The star's details: how often it falls, its direction, the sky islands' catch-in-air stars, a pending star after a load, the copy's own game data | W16 covers the landed star; these stand beside it, not read. Missing: each is a read; the catch-in-air stars are a quest of their own (sky-drops.md 172,175,188,228,264,271,273; world-spawners.md 245) | open |
| D100 | A box or ball one player moves does not press the other's plate or answer place | [estimate] read 3: an object at rest that this game never updated is the open case. Missing: one ball on a switch in both windows (puzzles-and-shrines.md 215,674) | open |
| D101 | A stand-in whose player is in a shrine or another map stands somewhere near the world's origin, or is nowhere | Map field in NetState since 2026-11-25 (PLAN 'Where it stands': left out of everything); what the outside game shows was an estimate. No 'wait at the shrine' notice. Missing: one player in a shrine, seen by the other (O4's exit) (puzzles-and-shrines.md 64,106,174,188) | open |
| D102 | A hit switch or target turned in one game alone, or twice by a stand-in's sword or arrow | Written 2026-11-25 ('H, hit switches'), never run; whether a stand-in's arrow hits is not read. Missing: one SwitchTarget struck in a play (puzzles-and-shrines.md 250,319,320,634) | written |
| D103 | Korok balloons and targets: which actor a balloon is, a carried pair's passenger on the stand-in | Written 2026-11-25; W18 has the give; the watch for carry pairs never ran. Missing: a pinwheel Korok in a play (puzzles-and-shrines.md 200,446,459) | written |
| D104 | A door, rail, trolley, water level or WaveLoop out of step between the games | WaveLoop written, never run; rails O8; the tap O9; where the rail's cursor is kept is not read. Missing: a shrine with moving floors (puzzles-and-shrines.md 107,126,503) | open |
| D105 | A discovery's event (a place's name) in the other game, held by a fight or a glide | Counted, never run. Missing: the count in the plays of 2026-11-30 (puzzles-and-shrines.md 559,566) | open |
| D106 | Recall on what the other game drives; an enemy's thrown rock recalled flies on in the other game | Written 2026-11-25; ENM_RECALL 117 since. The rock: 'the next item if the tester notices it'. How a rewind goes on across a hand-over is an estimate. Missing: one Recall of a rock and of a build (puzzles-and-shrines.md 576,581,597,602) | written |
| D107 | A boss's phase flag given by the other game | Written 2026-11-25, never run: a phase scene may play again, later; the limit is 200 m, not the arena. Missing: a temple boss play (with D3) (puzzles-and-shrines.md 604,629,631) | written |
| D108 | Temple stages on the map; ground fire and strikes from another map or layer | Written 2026-11-25, never run; the stage names are an estimate; a strike from another map is not shown (by design). Missing: one player in a temple (puzzles-and-shrines.md 389,415,432) | written |
| D109 | A shrine's altar: an event that waits for a Link in the air or in a fight; a door open in one game | S1, S2; the handler is read, never seen. Missing: with S1 and S2 (puzzles-and-shrines.md 738,747,763,764) | open |
| D110 | Sages: Tulin's gust, Sidon's shield, Mineru's construct and a rider on it, as seen by the other | W17 has the copies; the abilities' effects on the Link are not read; two menu-state bits, the summon's own path and Sidon's node are unread. Missing: a Sage out in a play (with W17) (boss-fights.md 13; sages.md 11,14,15,50,55,59,61,63,65,68,109,256,278,280,283,284,286,298,302,312,322) | open |
| D111 | A stand-in in a talk, a cutscene or a tower launch | Hidden in cutscenes since 2026-11-25; a talk's and the launch's animation path is not read; 'clips held a second' is counted. Missing: the count in the plays of 2026-11-30 (story-moments.md 47,54,59,79,82,83,92,106,109) | open |
| D112 | A lift: the stand-in on it, its footprint | Written 2026-11-25, never run; both choices are counted. Missing: one lift ride in a play (story-moments.md 119) | written |
| D113 | A disguised Yiga, a quest's own thing, an enemy already won in the other save | Written 2026-11-25 (coop_disguise.c), never run; that most quest things are made inside an event is a guess. Missing: O10's play (story-moments.md 153,163,169,172,177) | written |
| D115 | An enemy that fights the other player turns back to its own (the target switch) | Read and written 2026-11-30 (23f39a584: the adopter's hook read a wrong word, so the older 'never offers a player' was an error). Nothing of it was run before the build; E4 has the refusals. Missing: 'the game's switch to player' lines in a play (two-player-fight.md 71,74,103,106,110,260,400,507,537,546,551,578,595) | read |
| D116 | An idle enemy notices the other player alone, or its terror, and does nothing | O1. Never shown (two-notice1: no enemy had only player 2 near it); the resident emitter's path, the module's switch and verb 0x35's outcome are unread. Missing: a camp with player 2 alone near it (facts/horses-animals.md 191; facts/player.md 382; two-player-fight.md 25,82,263,273,278,285,290,323,324,327,344,345,364,419,426) | open |
| D117 | An enemy out of its owner's view stops, or is handed on at 50 m | Read for the Bokoblin alone; [LOD+0x58], the rescue's budget, the far gate's radius, the hold's 33 other callers and other families (Lynel, Hinox, Frox, Talus, Gleeok) are not. Missing: those reads (two-player-fight.md 188,201,209,216,217,222,226,227,239,242,248) | read |
| D118 | An enemy's node asks for this game's camera or Link (Wizzrobe, Hinox, Lynel, Flux Construct, Colgera) | O2. One fix written 2026-11-25; the rest left. Missing: seen as an enemy that acts on the wrong player (two-player-fight.md 94,457,473,474,475) | open |
| D119 | A struck enemy does not turn on who struck it | Written 2026-11-25 (section 10), never run. Missing: one blow by the player whose game does not run it (two-player-fight.md 165,435,443) | written |
| D120 | The stand-in as a target: its affiliation and kind byte, animals' terror of it | Not read: the values of a held stand-in. coop_animal.c gives off the terror (its section says off and not run, section 8 says on since 0d96ef593). Missing: one logged emitter record; which of the two is true (two-player-fight.md 91,93,261) | open |
| D121 | Why an enemy jumps up and down (Horriblin's, Junior's) while the two games write its target | Not shown to come from the writes (section 12). Missing: the plays of 2026-11-30 after 23f39a584 (two-player-fight.md 536,575) | open |
| D122 | Follow mode's ragdoll, facts of the battle: the module's result 3 in 13 places, the LODs' branches, the adopter's first call | Not read (two-player-fight.md 5, 6). Missing: read only if D115 shows a fault (two-player-fight.md 114,122,127,140) | open |
| D130 | (facts) How an enemy's AI is stopped and held: brain controller's path, sleep and pause bits, far gate values, modules' bodies, callers of the runners, interrupts | facts/enemies.md 2, 13.5, 17: not read. What a player sees of it: not known. Missing: read when a fault points there (facts/enemies.md 154,163,165,217,268,391,494,1426,1429,1555,1556,1557,1570) | open |
| D131 | (facts) The animation's own: 23 starts, the random value, layers, event times and their consumers, blackboard writers | facts/enemies.md 5, engine.md 7.4: not read. Missing: a guess of these decides nothing in the code but the events' time (+8 to +4), 'not run' (facts/enemies.md 512,530,541,552,557,586,594,752,1443,1559) | open |
| D132 | (facts) Perception and targets: why a Player-like actor is left for this game's Link, what an emitter of a Player needs | facts/enemies.md 6, player.md 6. Missing: with D116 (facts/enemies.md 1554; facts/player.md 286,526) | open |
| D133 | (facts) Hits: what marks an ore's hit, which field launches an enemy, the attacker's guard record, the flurry rush, the invincibility bit, impact and condition damage, the hit-receive bit | facts/enemies.md 7, 16, player.md 2. Missing: the ore is E18's; the launch is guarded by not adding whole entries (facts/enemies.md 311,773,803,809,846,856,866,877,1543,1545,1561) | open |
| D134 | (facts) Ragdoll: the path out of state 3, G+0x124 bit 5, bits 15 and 16 | facts/enemies.md 8. Missing: with E14 (facts/enemies.md 890,905,910,916) | open |
| D135 | (facts) Death, drops and saves: the death message's receiver, what keeps a placed actor gone, the reduced create, the camp's cleared record and chest, 'tonight's' blood moon, the level score's refresh, who fills the list at main+0x65b710 | facts/enemies.md 9, 13; engine.md 4.6. Missing: a camp's chest and the blood moon are seen by a player: in no row (facts/enemies.md 442,1034,1039,1278,1563,1565; facts/engine.md 371) | open |
| D136 | A camp's chest, its cleared mark and the blood moon in two games | Not read (facts/enemies.md 9.6, 13.4). Missing: whether both games open the chest and whose moon it is (facts/enemies.md 1046,1417) | open |
| D137 | Two games spawn enemies of different levels, or a skeleton stands undrawn, or a spawn has no path home | facts/enemies.md 13.2, 13.3: who refreshes the score, what a flagged placement becomes in another save, the despawn rule. Missing: with two saves (S1's case) (enemy-sync.md 462; facts/enemies.md 1342,1356,1369,1398,1410,1571) | open |
| D138 | (facts) Equipment: what creates and finishes a piece, the slot's state byte, who reads bit 45, whether enemy weapons wear out, throw's request | facts/enemies.md 4, 10. Missing: the wear is seen by a player: in no record (facts/enemies.md 408,411,1077,1080,1081,1102; facts/player.md 71,522) | open |
| D139 | (facts) Shots: cell types 6, 9, 0xd, 0xe, 0x14; a flame's id pairs | facts/enemies.md 11. Missing: an address sent to the other game would crash it: types seen were numbers (facts/enemies.md 1189,1197) | open |
| D140 | (facts) Families: how a part's damage reaches the body, families' special moves never fought, a Like Like's swallow, a Lynel's charge, the marks' and bars' drawing | facts/enemies.md 12.3, 15, 17. Missing: the run-through meets each (facts/enemies.md 1250,1444,1489,1499,1566,1567,1568) | open |
| D141 | (facts) Where a Link's hearts are kept; its reactions, fall damage, set bonuses, fairy revival | facts/player.md 1, 10. Missing: stand-ins carry no life of their own (facts/player.md 17,521,523) | open |
| D142 | (facts) A bow's arrow kept awake, the cloth's wind, what Earthwake's charge needs, a stand-in's chemistry | facts/player.md 7, 8, engine.md 7.5. Missing: a stand-in's clothes stay blown after a fan: seen 2026-11-05 (facts/engine.md 648; facts/player.md 304,322,327,344,350,394,412,444,527,528) | open |
| D143 | (facts) Riding: what puts a rider on the saddle, AttachGround's velocity, pushes past the pair filter | facts/player.md 5, horses-animals.md. Missing: with E6 and E8 (facts/horses-animals.md 207; facts/player.md 227,242,265,525) | open |
| D144 | (facts) Horses: gear words and ids, spur count, tack's create block, slope fit, UidHash, the Lord of the Mountain, taming, the herd's despawn | facts/horses-animals.md 2 to 8. Missing: a horse's gait and tack in the other game (facts/horses-animals.md 34,88,100,116,120,130,198,202,208,209,210,211,212) | open |
| D145 | A player's own horse called, taken out or sold while the other rides it | Written (coop_mount_own_keep, horse_create, ENM_AN_LEFT), never run. Missing: one whistle with the other on the horse (facts/horses-animals.md 162,169) | written |
| D146 | (facts) The engine: loads and their delete-all, far-unload observers, masks, body flags, skeletons, dictionaries, controllers, camera target, HUD, map mapping | facts/engine.md. Missing: none is known to be seen (facts/engine.md 94,140,167,168,205,301,311,321,331,456,533,573,601,610,621,772,822,836,838,839,840,845,855,871,886,957; facts/player.md 50) | open |
| D147 | (facts) Zonai devices: masks, group links, solver, glue from outside, Autobuild's preview and charge, latches, energy, motion tuning, NPC vehicles, what Recall, Fuse and Ascend do to parts | facts/zonai.md. Missing: with O12 (facts/player.md 439,529; facts/zonai.md 65,78,149,239,271,294,329,410,435,438,453,504,638,710,735,827,842,891,893,895,900,904,905,906) | open |
| D148 | (facts) Elements: element lists, GrassWarm, listeners of a burn, the wind object, ignite's bits, electricity through water, ice | facts/elements.md. Missing: with F2 and D43 (facts/elements.md 14,19,40,43,78,79,87,109,156,160,233,236,237,284,304,306,307,308,309,313) | open |
| D149 | A tree whose life is written to 0 stays whole: what turns the Lumbered component on | facts/engine.md 4.5: W4's missing half. Missing: the same read as W4's (facts/engine.md 354,355) | open |
| D150 | A placed thing the far test keeps for an unread reason | facts/engine.md 4.3: a plank at 1200 m not deleted; observers unread. Missing: with W2 and W15's 'reasons 7 and 10' (facts/engine.md 294) | open |
| D151 | A fish or a bird caught, a Link's catch in the other game (AN_SMALL) | Written 2026-11-25; insects and swarms 'not run' (one-roll.md). Missing: one catch seen by the other (one-roll.md 135) | written |
| D152 | (a test's fault) After a test travel the cutscene Dm_SY_0035 may play, or the world stand | Not read; the scripted pairs play the camp save since 2026-11-28, which does not show it (three runs lost before). Missing: what starts it: only if it shows on the camp save (sky-drops.md 111,135,136,137,138,146,149,310) | open |
| D154 | (a checker's gap) What follow_check.py does not judge of the camera's one-step turn | The snap rules: not held is skipped with no sample 0.5 to 0.7 s after, the wrong way only for 45 to 150 degrees, a leader whose states stop reads as a still camera. The snap is still in coop_follow.c. Missing: whether follow_together.py, which judges a play since, covers it (follow-mode.md 84) | open |
| D153 | An animal ended in one game is there again in the other: an insect for 0.9 s, a fox for 3 s, another for under 1 s | Seen in three records of 2026-11-26 (night-moves/Bokoblin_Archer 3fba312c, beh-night-giant-unarmed 215846d2, beh-night-zonaugolem-sword 2cdb064d). After "gone in player 1 game: deleted here" the enemy sync finds it "lives on in player 1's game" and makes it again; after "ended in every game, no tomb" the other game claims it 7 s later ("nobody had it"). Foxes 70 to 106 m off, the insect 56 m. Missing: which word crosses which; how many of the 22 one-sided insects and of O24's three foxes are this | read |

## Left off

**No fix has a setting** (the tester, 2026-11-30: "I want to be rid of that garbage for good."). The 241 names of `tests/coop_settings.txt` that day
are 19 (130 more names are a test's or the log's, which check 9 leaves out, and stay): what starts a play or feeds a tool (NAME, RELAY, JOIN, HOST_CODE, HIDE_CONSOLE, FOLLOW, CHARTOOL, CHARFETCH_FILE,
CHAR_LINK, PYTHON, SPAWN_FILE, TRAVEL_FILE, AUDIT, CHECK, CENSUS) and the menu's own (TAGS, TAG_FOV, MARKERS, NOTICES).
`tests/coop_static_check.py` fails on any other (check 9), and on one off when nothing sets it that is not named here (check 8).

- **What was off is built in:** the Molduga's sand, the owner's pose for every enemy, no running in place, the Octorok's second
  grass, the resumed step of a take-over, the devices of a save, the shooting stars and the Star Fragment, the Sages. What of
  these is not shown yet has a row in Known gaps.
- **Taken out, with their code:** what was tried and no better (BONE_REQ, NODES, CHEM, POSE_EASE, POSE_SCALE), the switches back
  to a worse behaviour, what only measured, the autobuilt label, the stand-in's item life, TAKE_PLACE, EN_SEQ's hold on copies,
  the shared world progress of 2026-11-07.
- **What was on:** the live branch is word for word what it was, proved on the object code, function by function, by the sessions that took them
  out; the hand-overs name the few read by eye, and row E30 the lead's own.

**Partly on:** the action layer (copies run their owner's actions) for eight Bokoblin names alone; their other kinds have
the same graphs and were never seen. Fused devices on a stand-in: by kind ([entity-sync.md](entity-sync.md)).

**Written and never merged** (branches): claude/animals2-slot0 is dropped (row O20);
task/coop-audit-fixes (one commit of 2026-11-29 over nearly every co-op file). Checkers
and test hooks by their titles: claude/zealous-ritchie-124ef4, claude/parts-hang-3ea00e, claude/check-uses-fix,
claude/rib-arm-fix, claude/test-spawn-device. Parked as not working: claude/coop-arrow-tail-wip.

## After enemies (draft, 2026-11-28: the lead's order, for the tester to change)

The areas below are rows of Known gaps in the order the lead proposes once the enemy families are done. Each one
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
