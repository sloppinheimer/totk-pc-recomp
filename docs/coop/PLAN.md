# Co-op: where it is

Two copies of the game, one per player, joined over the network. Each player sees the other's Link, and both share one
world: enemies, animals, objects and weather.

## The one idea

One game **owns** each thing (an enemy, a horse, a contraption) and runs it for real. Every other game shows a **copy**
that follows what the owner sends. Whatever touches the shared world (a death, a drop, an explosion) happens only in
the owner's game and is sent to the rest. When a player gets closer, ownership can move to that player's game.

Each area's how-it-works page has the details: [enemy-sync.md](enemy-sync.md), [entity-sync.md](entity-sync.md) (contraptions).

## What works (as built)

- **Joining:** two games join on one PC or over the internet (tested at 150 ms lag).
- **The other player:** the other Link is shown with its gear, animations, effects and sounds, and on the map.
- **Enemies:** one game runs each fight and the other shows it, including bosses and their phases.
- **Animals:** horses, dragons, birds, fish and insects are one world.
- **Objects:** objects that are moved, cut down or destroyed stay that way in both games. Contraptions, Ultrahand and
  glue are synced too.
- **World:** weather, time of day, fire, ice and lightning are shared.

The tester last played stops 1 to 12 (2026-11-30). Nothing built since has been played. Some of it passed scripted
runs; much of it was only built and read.

## What the tester noticed is broken

*(In the tester's words. Something goes here only when a player would notice it.)*

1. "One rock blew up, the other didn't" (2026-12-17, follow mode on one PC; marked with Home, the session kept in
   build/sessions/20261217-234723, marks 1 and 2 at 23:50:42 and 23:50:44). A rock broken in one game stayed whole in
   the other. Read from the session: both Links shot a bomb arrow (one pad); game 1's blast broke a placed `WallCrack`
   (a bombable cave wall, 5 m from the Links; its drop of two rock pieces is logged) and game 1 never told the break
   (no "destroyed here" line). Game 2 showed the blast only as a copy, which breaks nothing. Suspected, not proven:
   `coop_destroys.c` destroy_watch drops a scan where more than 4 things go at once as "an area going away", and a
   bomb's blast is such a scan. `WallCrack` is also missing from `coop_obj_breakable`.
2. "When you knock down the skeleton bokoblins ... and they break apart, for one player, the horn is floating"
   (2026-12-18, follow mode; the Home press reached neither log). The tester assumes every horned skeleton does it.
   In the logs: each skeleton's head (`Enemy_Bokoblin_Bone_Junior_Head`) drops a horn (`Item_Enemy_77`) about 2.2 s
   after its death, made in the game that ran it and shown in the other as a copy. The tester: game 2 floated it.
   Game 2's log shows the copy of only one of game 1's three horns (object 9, a plain Bokoblin's), none of the two its
   skeleton heads dropped (objects 14 and 15); its own three horns are its own made objects. So the floating one is
   not yet tied to a log line.
3. "The bones are also flicker-y/glitchy as they roll around on the floor" (2026-12-18, the same skeleton
   Bokoblins). The collapsed skeleton's bones, rolling on the ground, flicker or jump. Which game is not known yet.
4. "Knocked the head off of one and only one player saw it" (2026-12-18 00:05:52 and 00:05:54, marks 1 and 2 of the
   follow session started 23:5x on 2026-12-17; kept in build/sessions once the games close). Game 1 ran the skeleton
   (`Enemy_Bokoblin_Bone_Junior_AllDay`) and its pictures show the skull on the ground beside the Links. Game 2's log
   has its own head woken as the copy (`coop_enemy_copy.c` stal_head_follow) 9 s before the marks, and at the marks
   that copy stands where game 1's head is (-225.86 -376.24 1184.89, within 3 mm). Yet game 2's pictures show no
   skull there (its camera looked nearly straight down at the Links, about 3.6 m from the skull). Read so far: the copy
   head is in place but apparently not drawn. Not read yet: what hides a woken head's model.
6. "The player arrow trails not syncing across the 2 windows" (2026-12-18). The other player's arrows fly without
   their trail. Both games make copies of the other's arrows (the "copy of arrow N was asleep: woken" lines), but
   neither log has a single "arrow trail" line: `coop_objects.c` arrow_trail never reported a trail made this session.
   Its one silent path is a copy whose flight object is not found (`n_trail_noobj`, never logged). Earlier work
   (the tag `archive/claude/coop-arrow-tail-wip`, "Parked, not working") made the effect on a copy and found it alive
   but not drawn: its effect entry differs from a shot arrow's in two flag words (facts/player.md, "Trail"), and what
   sets them is not read.
7. "Follow mode doesn't copy ZL presses" (2026-12-18). By design so far: `input.c` takes ZL out of the follower's pad
   while it follows (`coop_follow_shields`), because game 2's own lock-on pointed its camera at a target of its own and
   the follow then swept it back (follow-mode.md, "Hits"). So game 2's Link never raised its shield, strafed or
   side-hopped with ZL. Changed (the tester's choice): game 2 keeps ZL, and its camera is left to its own lock-on
   while ZL is held and 0.3 s after. Built with the pitch fix; not yet played.
8. Ultrahand's beam is not shown on the other player (the tester's wish, 2026-12-18; mark 3 at 00:15:51). Game 1
   draws its own beam and the held block glows green; game 2 shows the same block plain, and only a few green sparks on
   the stand-in's arm. Read so far: the beam is drawn by a Player's Ultrahand part (main+0x916860) into one global pool
   of segments that each draw clears first (facts/player.md 8, "Ultrahand's beam"; `coop_spawn.c` beam_hook), and a
   stand-in has no Ultrahand part of its own. Not read: the segment's layout, so whether segments for the other
   player's beam can be pushed after this Link's draw, and what makes a held object glow.
9. From the checkers, the tester's choice to list (2026-12-18, the follow session's first 21 minutes, read from the
   live records): skeleton Bokoblins disagree the most. Game 2 had loose heads game 1 never showed, for 40 to 50 s, and
   twice two heads about one skeleton; their life differed (2 against 1); a mounted skeleton (`_AllDay`) stood 4 m off
   and 56 degrees turned for 89 s. (check.py: part-place, parts-double, life, pos, rot.)
10. From the checkers: drops not in player 2's game. Two `Obj_ArrowBundle_A_01` were never sent (one by prop_skip, one
    because no object of its name ran within 20 m of its dropper in 10 s); a horn (`Item_Enemy_77`) and a
    `BokoblinPipe` were sent later than 5 s. (sync_audit.py: loot-missing.)
11. From the checkers: the weather differed for about 27 s at 164 s into the session (the host clear, the guest set to
    7), then agreed. (sync_audit.py: weather.) Read from both audit files: not a difference a player saw. Both Links
    dived into the Depths at 164 s and both games showed weather 0 from then; only the guest's set value stayed the
    surface's 7 until 169 s. The audit compared the host's shown weather with that set value. `sync_audit.py` now
    reports a set that lags only when the two games show different weather; on this session it reports none.
12. From the checkers: copies' animations out of step with their owners', so a different swing shows; the largest a
    `Enemy_Moriblin_Dark` in game 2, 48 s. (check.py: clip nodes, history/PLAN.md O16.)
13. From the checkers: a skeleton horse (`GameRomHorseBone_AllDay`) drawn 6.7 m from its owner's for 7 s.
    (check.py: drawn-pose.)
14. "One player's ninja has a health bar, the other's does not (window 1). Window 1 can't hit or lock onto the enemy
    at all" (2026-12-18, marks 4 to 8 at 00:21:19 to 00:21:32; the Yiga: `Enemy_Assassin_Middle` 021572b2 and
    ac8ffcf3, `Enemy_Assassin_Junior` 978aae22). Game 1 made them, let them go unclaimed at 00:20:2x, and has shown
    them as copies of game 2's since. At 00:20:31 game 1 still hit one (a blow sent, 10 life taken); in the marks'
    minute its log has no contact with any of them at all, while game 2's picture shows the Yiga locked on and game 1's
    Link swinging beside it. Its log does say the copy's life gauge is "held off the screen, as its owner's", then "let
    be shown again". Suspected, not read: the copy keeps a state of its owner's Yiga (the vanish or the smoke
    escape) that turns its hit and lock-on bodies off, and never gets it back.
5. Seen in the pictures of item 4, not reported: in follow mode game 2's camera looked nearly straight down while
   game 1's looked level. The follow keeps the two cameras' yaw only, not their pitch.
15. "I bombed an armored bokoblin and its armor didn't break" (2026-12-18, follow play, about 02:4x). The armored
    Bokoblin (Enemy_Bokoblin_Armor_Junior 9cb671fa69b66dda) was game 2's. In game 2 its armor piece
    (Armor_Bokoblin_Junior) broke and dropped its Obj_ArmorSpike_A, which game 1 got as a copy; nothing in the co-op
    code carries the armor's break to the copy, so game 1's copy most likely kept its armor on. Not read further.
16. "The follow mode camera is randomly going crazy" (2026-12-18). Game 2's follow.jsonl: the pitch follow turned its
    camera away from game 1's, down to -89 degrees at the 90 degree/s cap while game 1's stayed near -10, and there
    the yaw read none, so the yaw follow stopped too. The pitch follow is off (`PITCH_FOLLOW` 0); item 5 is open again.
17. Not seen in play, from Codex's review of 2026-12-18 (checked against the code, not yet fixed): `coop_destroys.c`
    notes a delete's reason in `coop_players_placed_delete`, called from `coop_life.c`'s hook before the game answers
    the request. So (a) a destroy that the game refused followed by an accepted unload leaves `unload` set, which keeps
    it out of a crowded scan's `gone_d`, yet a scan of four or fewer goers still tells every goer (`gone`) as a break;
    and (b) an accepted destroy followed by a refused unload sets both flags, so a crowded scan drops a real break.
    Fixed (not played): `coop_life.c` runs a placed object's delete request inside its hook and notes the reason only
    when the game accepted it (w0 1), as the entity sync's hook does; accepted unloads (3 to 6) are kept by actor and
    id, and a placed object whose accepted delete was an unload's is not told as a break in any scan, nor by the
    struck-object paths. Still open (older than today, from the same review): a crowded scan (more than 4 near ones
    going) drains the weak-point queue without sending it, so a Colgera board broken in such a scan is never told.
18. "Broke a rock on a Frox's back and it did not sync" (2026-12-18, mark 4 at 02:46:15). Game 1 ran the Frox
    (Enemy_Mogurudo_Junior a9305156d60a6b06) when its bomb broke three of its five rocks (Enemy_Mogurudo_WeakPoint) in
    one look; game 1's log has no line telling them. Not fixed: a first guess (wpb_watch's "more than two at once is an
    unload") was wrong and taken back, as Codex's review found that watch skips them: Enemy_Mogurudo_WeakPoint is a
    spawn-synced enemy part (`coop_enemy.c` coop_enemy_part_name), carried by the spawn and enemy syncs, not by
    wpb_watch. Which of those paths should tell the break is not yet traced.

### Where each item stands (2026-12-18: all merged into main and built; none played yet)

- 1, cave wall: the cause was not the crowded scan. `WallCrack` was missing from `coop_obj_breakable`, and the wall
  was 23.5 m from the Link, past the watch's 20 m. Now it is told from its drop at any distance, and a crowded scan
  still tells a placed thing whose death the game asked. Check: bomb a cracked cave wall from over 20 m; both games
  show it open.
- 2, floating horn: not fixed; no log line ties it to an object yet. Mark it when seen.
- 3, flickering bones: not looked at.
- 4, skull seen in one game only: a woken copy head now asks its body's update dependency dropped, as its own AI
  does. Check: knock a skull off in the game that doesn't run the skeleton; the other window shows it.
- 5, follow camera pitch: kept at the leader's, its sense found by a probe. Played 2026-12-18: the probe kept wrong
  senses and threw game 2's camera to the ground (item 16); turned off. Needs the pitch read in one convention.
- 6, arrow trails: the copy's flight object was read one pointer short, so no trail start ever ran; fixed. Whether
  the trail now draws is the play's question; if not, the "made but not drawn" problem is next (`coop: arrow trail:`
  lines in the log say which case). Played 2026-12-18 (marks 1-3 at 02:41:23): still no trail in either window. Every
  flying copy logged "flies but has no flight object": the object at [[arrow+0x228]+0x3d8]+0x340 is there, but its
  vtable is main+0x3694268, not the main+0x3693970 the code expects, so the start is never run. Next: find what
  main+0x3694268 is and where a shot arrow's flight object really lives.
- 7, ZL in follow mode: passed to game 2, its camera left to its own lock-on while ZL is held.
- 8, Ultrahand beam: built; the other player's cord, end glow and dust are drawn at their stand-in. The green glow on
  what they hold is still missing (what draws it is not found). Check: hold something in one window, watch the other.
  Played 2026-12-18: the first draw crashed game 2 (the emit's handle went in x0, not x8; fixed in 1fb066ee). After
  the fix the beam shows in the other window; the green glow does not, as expected.
- 9, skeleton camp copies vanishing and coming back after a head came off: a head's link back to its body re-keyed
  the body, so the other game was told the skeletons were gone; fixed. Still open: a skeleton riding a skeleton horse
  drawn 4 m off its horse in the other game; and a body taken over by this game while its head is off keeps the copy's
  dropped update dependency (Codex's review of the merge: the give-back runs for copies only).
- 10, drops missing: arrow bundles are sent now (the "Arrow" rule caught them), and a copy no longer takes another
  drop's note. The pipe was the game deleting it itself.
- 11, weather: a false alarm of the audit; fixed there.
- 12, animations out of step: all eight cases were idle enemies 75 to 200 m from both Links; the checker now leaves
  them out. Nothing a player sees.
- 13, skeleton horse drawn where it had stood while it walked on, about 90 m away: a real fault, not fixed; one debug
  run decides between two causes. The other two cases were not sync faults.
- 14, Yiga that can't be hit: a Yiga handed over mid-vanish kept its untouchable state as a copy; the copy now runs
  the vanish's own end. Check: fight Yiga in the game that doesn't run them, after one vanishes and changes hands.

## Next

1. The tester plays the current build. Anything that looks wrong goes on the list above.
2. Fix that list, one item at a time, each seen in the next play.
3. Later, if the tester wants: see whether the owner/copy code can become one mechanism driven by small per-kind
   tables, instead of a hand-written path for each enemy family and object.

## Where the old lists went

The old plan, with its 276 rows of "Known gaps", its decisions and the enemy message numbers, is
[history/PLAN.md](history/PLAN.md); the last build list is [history/build-list.md](history/build-list.md). They are not
a to-do list. Look one up when a new bug looks familiar; code comments still cite their rows by id.
