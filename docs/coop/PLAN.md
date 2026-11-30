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
| F1 | A device fused to a weapon shows off on the stand-in | Read and written, kind by kind (entity-sync.md "A fused device on the stand-in"): flame, frost, shock, light, hover stone, rocket, wheel, large wheel, fan, hydrant, homing cart and construct head show all that the holder's own game shows of them (the last two do nothing while fused, in any game); the beam is shown once coop_life.c lets it shoot (coop_fuse_may_shoot). Waiting: the cannon's ball, for the lead's yes to four bits of the state (a stand-in has no attack record of a Player's, main+0x224ee04, so its cannon shoots only when told); the spring's head, for a record of whether the holder's own game moves it | written |
| F2 | What a stand-in's fused material makes by another way than its Shooter may act in the other game | Every Expand* field is a Shootable and each of the 46 materials that has one is its Shooter's owner, and a field's link to its shooter is that Shooter's actor (main+0x1d1c0f0), so it is held, also one from the shared pool, which goes round the refused call. Of the ten chemical classes nine are not a material's, or their node does not run now (a flint's spark); main+0x36565f0 is the fire of a field's flowers, made by the scene. The tenth, a swing's wind (a frond, a Korok leaf), blows in both games, each on what it runs: left so | written |
| F3 | A blow whose attacker is the stand-in | The game names an attachment's blow after its holder (main+0x1d19380). A contact whose striking object is the fused material, or its shot, is taken out (coop_contact.c); it stands alone, no other branch's line is needed. The stand-in's own weapon keeps the rules of its blows | written |
| F4 | A device fused to an arrow is off in the other game; a placed thing that has a replacement (bomb flower, fruit, snowball, icicle) fused by one player stays in the other's world now and then | Arrow: the copy is kept asleep 300 m under, so nothing of it acts, and its on state is not sent; a flight is under a second: for the tester to leave or ask. Source: the game kills it in the call that attaches it (main+0x475ccc), its replacement is on the item, and only a scan each 10 ticks saw the dying one. Its death is noted now and told as fused (coop_players.c, 9f032aa8d; not compiled, not run) | written |
| F5 | A rock fused in a place the other player has loaded far away stays there; a late joiner's fused barrel goes off | fuse_apply keeps a gone-log entry when the thing is not here or lies over 40 m from the fuser, a logged fused thing is deleted (ba56250c6), and the mark goes with the log to a late joiner (1235b67d6) | written |
| F6 | Tarrey Town, the pouch menu, a build part's glue as it is fused | All read (facts/player.md 9, entity-sync.md "Every fuse"). Pouch: the material dies with kind 12, told as nothing, and its name goes a second later: right. Tarrey Town: the shop makes the two as world objects from the pouch, so each is the one player's made object, seen by the other once held: nothing doubled. Glue: cut while the item is put away (main+0x474040), else by the strain; until then the fused part, stated as gone, was entered again as a new part of the build and made and lost again in the other game: it is not entered now (coop_ent_id.c ent_enter_glued) | written |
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
| E4 | With the Links apart an enemy's attack is cut short each time the game's own target switch is refused | The codes are in the log now: 7 refusals of one Hinox in the play of 2026-11-30 (code 10, the nearness rule, and code 0 three times each, code 1 once; a second or more apart but for one pair), never in a storm, so the parked switch is not raised each frame. Missing: whether the attack under way ended at each (BSA+0x21 at a refusal is in no record) | blocked |
| E5 | A grab or an aimed shot of an enemy that fights the follower's own Link misses the leader's, in follow mode | Melee and a held tree land: the leader's Link was struck by the copy of a Hinox the follower's game ran, its target the follower's own Link (seen, play-20261130-hinox-sit); arrows of a Lizalfos the follower's game ran struck it too (seen, play-20261129-arrows, the build before the target fix). Missing: a grab. One record of a Like Like, Frox or Gloom Hands run by the follower's game while it reaches for the Links: the follower's Link takes no contact, so whether the leader's is caught by the copy is not seen | blocked |
| E6 | A Link put off a mount: its pose after it | The call is the Player's own: main+0x2787008 gets off with main+0xc448c8(rider, 1, 1) and then enters its own next state. Missing: which Player node leaves the ride's state when the Rider component says it rides nothing and the Player did not ask; no put-off is in a record ("is put off its horse" in no kept log) | blocked |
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
| E22 | Built in from "Left off" on 2026-11-30, not yet shown on enough kinds: every near enemy's body drawn as its owner's, the empty slot 0, an Octorok's slot 7, the resumed step | Seen: the tester's play at the Molduga's place (build/play-20261130-six): 185,600 poses put, 99.2 % before the push, none of another number of bones, 49 KB/s at most, under 0.02 ms a frame; attacks armed on the copy in 100 % of the owner's frames and never without it; no pop seen; slot 0 stopped once in each game (an Electric Chuchu's Wait), at once. Only a Molduga, herons, small birds, a Desert Octorok and a few camp enemies were near. By reading: an enemy past 100 m or the 180 KB/s draws its own clips and steps between the two; from 40 m its owner's LOD may thin its poses. Run 2026-11-30 (build/pose1130): a Lynel, a Hinox, Octoroks: the drawn pose p95 0.024 to 0.05 m, 60 fps. The run as a whole: the Hinox PASS (six changes of owner, one at p95 0.165 m, up to 0.80 m off for five frames), the Lynel FAIL (E24, E28), the Octoroks FAIL (E23, E29, a fox's gait 94.4 %). Not run: Bokoblin and Animals_Horse_Mount. Not compared: the largest step with its owner's; an Octorok's copy let go of its grass with its owner's. Asked: is the streamed copies' drawn pose within 0.15 m at p95 in every family, is their largest step's p99 no larger than their owner's, and is an Octorok's copy given its second grass ("is given OctObj_" in slot 7: not met) | written |
| E23 | An Octorok's body 0.3 to 0.4 m off for 3 s after it changes games | build/pose1130, two of its changes of owner: drawn pose p95 0.33 and 0.41 m, over 0.3. Not read | open |
| E24 | A Lynel's weapon drawn or put away in one game alone | build/pose1130: 83 % of its draws and put-aways found in the copy's game (bar 95 %). Not read; whether older than net 57 not known | open |
| E25 | An insect's wing 0.17 m off on its copy | build/pose1130: one probe bone of Animal_Insect_H, p95 0.17 m; nothing else of it | open |
| E26 | A camp Bokoblin's body drawn 1.6 m off at one bone for 3 s, once | build/bomb1130, t 68116, the copy of p965c2117291356fd in game A, from once-a-second snapshots. Not read | open |
| E27 | A copy's shot flies 21 to 144 degrees off its owner's | build/bomb1130, after player 1's bomb: eight samples (a Dark, a Junior, the Middle), 60 to 90 frames after the shoot. Not read; the run's own verdict is FAIL for it | open |
| E28 | A Link's shock wave woken in one game alone | build/pose1130, Lynel: PlayerShockWave woken twice in each game with no match in the other. Not read | open |
| E29 | An Earthwake's effect not shown about the other player's stand-in | build/pose1130, Octorok: player 2's PlayerAttackGrave, one snapshot, 90.2 s. Not read; the Lynel's two casts were broken off and not judged | open |
| E30 | Not read by anybody but who wrote it | The reviewer did not reach: the pose for every enemy (00727ba72), the Octorok's slot 7 (6a5f79492), coop_elem.c, the rest of F3's contact change; the Korok fix (96b792b39 to e03888d9f) was read by the lead alone; the lead's own switch removals (TOTK_COOP_MAP, TAGS_INFRAME, the stubs) were not compared by object code | open |
| E31 | What the reviewer left as low | A peer with a changed client can claim a gone player's world and end kept drops (coop_players.c LEFT_HELLO); an OBJS kind of 10 or more is taken as a listing (older); whether a reason-0 delete's children write a save mark (engine.md 4.6, +0x118) is not read | open |

### From the old audit branch (task/coop-audit-fixes, read to the end 2026-11-30)

What of its one commit (77 files) is a fault still in main. The rest checks reads that cannot fail, or is gone from main since.

| # | What a player sees, or what is missing | What is known | State |
|---|---|---|---|
| A1 | With the notices off (TOTK_COOP_NOTICES=0) neither game knows which map its Link is on: what is kept apart by map (a shrine's inside, a temple) is not | coop_notices.c coop_notices_tick returns before the map is read (my_map, coop_map_here). And its `now < last_now` ("a save loaded") never runs: the world's clock does not go back (frame_rate.c) | open |
| A2 | A build of the game's 1.2.1 runs 1.4.3's hooks | coop_hooks.h and coop_spawn.c coop_hook test no game version; the addresses are 1.4.3's | open |
| A3 | An animal deleted by its own AI is told with the reason of another's delete | coop_animal.c left_q: the reason (left_why) is stored after the actor, so a reader between the two takes an old one; the horses' at line 443 too | open |
| A4 | A message held back by a full inbox waits for its sender's next packet | coop_ctr.c: what take_reliable kept in order is moved only when another packet of that player comes | open |
| A5 | A flame left hanging where a burning player's stand-in was | It is bound to nothing; with its stand-in gone (the player left, made again) nobody stopped it. Written 2026-11-30: coop_elem.c flames_left | written |
| A6 | A device made at the address of one that just went is not told, or told with that one's death | coop_ent_id.c: the mirror's questions and the deaths were kept by address alone. Written 2026-11-30: by the actor's own number too, and a death of another actor at an entity's address is not its | written |
| A7 | A switch or lift one player turns comes up to 10 s late in the other game | coop_switch.c coop_switch_phase0: the list is taken in order and stops at one whose thing is not here, so all behind it wait its 10 s out | open |
| A8 | A new enemy moved by the bodies of one that went, for up to a second | coop_enemy_copy.c bodies_cached: its 16 rows are kept by address alone, 60 frames | open |
| A9 | A thrown javelin's hold or a held effect of one enemy ended for another | coop_enemy_fx.c jav_copy and own_held: by address alone | open |
| A10 | A part or a held thing taken for another enemy's | coop_enemy_rel.c: a row's child is checked by name alone and its parent not at all, both by address | open |
| A11 | A hooked function that takes floats, run by its hook after a call into the game, gets other floats | coop_guest_call keeps x0 to x30 and not v0 to v7. Read over the lifted code: of 230 hooked functions none is a pass-through of a float argument, and 56 load v0 to v7 before the hook runs, so only a hook that calls the game first and then runs the function itself is left | open |
| A12 | Map markers and notices off their place in a window with black bars | coop_markers.c and ui/coop_notices.cpp place by the window; the game's picture is gfx_fit_rect's part of it. The name tags are drawn in the game's own picture (vk_tags.c) | open |
| A13 | A player's name in letters the menu's font does not hold shows as boxes; the on-screen keyboard's Delete cuts half a letter | ui/menu.cpp builds its glyphs from the menu's own texts; ui/coop_tab.cpp:82 takes one byte | open |
| A14 | Name tags wrong or missing with TOTK_REPLAY_WORKERS set (off by default) | vk_tags.c keeps one state (T) that every recording thread writes | open |
| A15 | A packet with a place or a float that is none (a broken or changed client) is taken | coop_net.c, coop_enemy*.c: lengths are checked, values only here and there (E31 names two) | open |
| A16 | A copy makes an attack its owner of before told, just after it changed games | coop_enemy_arm.c en_arm_msg and en_sweep_msg ask that this game is not the owner, not that the sender is | open |
| A17 | Tables used by several threads with no lock of their own | coop_enemy_carry.c cs, coop_enemy_act.c actq, coop_mount.c mt, coop_ground.c ground_in and wave_in, coop_spawn_sync.c keyed and made, coop_players.c props and mir. The audit locked each; that two threads do use one at a time was not shown | open |
| A18 | An enemy's first states read against another's key after its table row was used again | coop_enemy_copy.c st_tx and st_rx: kept by the row, with the player, the key's number and the epoch, and not the enemy's id | open |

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
| O20 | The smoother animal copies | Branch claude/animals2-slot0, 2026-11-27, never merged. 9c29864df does not go in as it is (its builder, 2026-11-30): its two changes make check.py looser (a second live copy of one key pairs; an animal gone with life left in one game alone is no death) and were not shown still failing on a real miss | open |
| O21 | The big audit commit | Branch task/coop-audit-fixes, 2026-11-29: read to the end 2026-11-30: A1 to A18 | read |
| O22 | Checks and test tools never merged | claude/rib-arm-fix, check-uses-fix, test-spawn-device, zealous-ritchie-124ef4, parts-hang-3ea00e, take-mode, animals-gate1-mine, coop-arrow-tail-wip | open |
| O23 | What the other documents hold as not run, not read, not covered or parked | Over 400 mentions in docs/coop/*.md and facts/, none of them a row here: each is to be a row, or found settled | open |
| O24 | A fox made in one game alone | Three times in the behaviour runs of 2026-11-26; left out of its builder's list, found by them 2026-11-30 | open |
| O25 | A horse's effects missing on its copy | Two of them in the same runs; left out of the same list | open |
| O26 | Insects, herons and hawks stutter on their copies | Told 2026-11-26 as one shared cause: that was three insects' copies before the run-on's bound (coop_animal.c run_off); no bird's spikes were looked at. The chase set-up's insects and a heron (r91bcf973) were left as "not mine unless asked" | open |
| O27 | A horse's slot 0 runs empty at a take-over | build/horse-reset, recounted 2026-11-30: all 19 owner-empty lines come right after that horse's copy-empty line, so "owners show it too" (told 2026-11-26, and in the run ledger) is wrong; 48 of 80, not 47; the word reads 638 at the onset where the reset-all would leave 200. The log has changes alone, so "copies only" fits and is not proved. The stop since refused for a copy (799d0d4d5) rests on build/horse-slot1, not on this | open |
| O28 | A bird's effect word told late to a copy made late (ENM_XLREQ) | Never shown: both runs void, the herons never fled | open |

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

**Written and never merged** (branches): claude/animals2-slot0 (an animal's copy eases the step after a run-on),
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
