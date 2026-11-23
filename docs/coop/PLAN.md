# Co-op plan: enemies act, never decide

Written 2026-11-17. This page is the plan. If something is not on it, it is not the plan; the other co-op documents are
reference.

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

## Where it stands (read from the code and the spec, 2026-11-17)

- Since step 5 it is on by default for three Bokoblins (Junior, Guard Junior, Dark), off for the rest;
  `TOTK_COOP_EN_ACT=1` turns it on for every enemy, `0` off. A copy's Main slot runs its owner's request, made when this game shows the owner
  at the request's time (`en_act_precalc`), with the owner's controller move state and velocity written first
  (`cct_write`).
- Blocking is by node type: 276 classes in 10 categories (`coop_enemy_act_deny.inc`), 267 from an audit of 578
  outward-acting classes and nine that step 2's reading found reaching an engine function (facts/enemies.md 4.1).
  About a fifth were placed by name only, so some may be in the wrong category.
- Animation still comes from the owner's stated slots; plays the action asks for are answered "played" and not made.
- Measured in 80 s scripted runs (B.41): a Yiga footsoldier, a Chuchu and three Bokoblins with every verb on; no
  crash, no leak, tables equal, the same command 95 to 100 % of frames. In a play session a copy's melee blow did
  hurt the other player (B.39).
- Never seen: a fight with every verb on (a throw, a drop, a death), any other family, a play session with the layer
  on.

## Rules for this work

1. **One front.** Enemies until step 5 is done. The horses, lightning and elements work waits.
2. **No design switch without a side-by-side test in play.**
3. **A test passes on what both games show, not on what the sync believes.** The mismatch checker (step 1) and
   paired screenshots from both games are the evidence. A report says what was checked, what was not, and the
   mismatch count; never "clean" without the list behind it.
4. **Read before building.** Every engine function blocked in step 2 is read first, callers included.
5. **The tester's time is for how it feels.** Scripted runs with the checker find desyncs; a play session is asked
   for, by name, at step 4.
6. **This page is kept current.** Each step's result is written here when it ends.

## Steps

### 0. The clean-up (2026-11-17, now `main`)

Done: every branch of the co-op work merged into one branch; the co-op code mapped; about 8,300 lines of code that
could not run, experiments, failed alternatives and unused tests removed (co-op runtime about 38,500 to 30,200
lines); eleven bugs found by reading fixed (hook addresses with an extra digit, contraption state restored from
uninitialised memory, a shield fuse scale never applied, a shared message number, and others); records and
measurements behind `TOTK_COOP_DEBUG=1`; the documents replaced by this plan, two how-it-works pages and facts/
(README.md). Two short two-game runs after the removals: no crash, stand-ins and an enemy copy shown in both games.

Not exercised by those runs (both Links stood still, nobody fought or built): the fixes that change behaviour. The
Shooter-sleep replay of a copy's prepared shot runs for the first time (`TOTK_COOP_EN_SHS=0` turns it off); a
stand-in's fused shield material is scaled to its owner's; the spawn sync leaves an enemy seen dead to the enemy
sync; game-data catch-up has its own flag (game-data version 4); failed create requests are released. Moving
stand-ins, contraptions, hits and the horse sync were not run either.

Seen in both runs and in a run before the clean-up (`fam-Enemy_Bokoblin_Junior`): a Bokoblin made by
`TOTK_COOP_TEST_SPAWN` beside the Links on the Great Sky Island platform leaves its owner's game a few seconds after it
is made, without dying (`coop_spawn_sync.c spawn_tick` then sends its gone notice). Found (2026-11-17, a 60 s run with
`TOTK_COOP_TEST_FOELOG`; facts/enemies.md 13.3): its brain finds no path home there, takes ForceReturnHome and its own
AI asks a far delete (reason 3) 8.5 s after it is made. Not our code. The test enemy alone is now kept from that one
delete (`coop_life.c coop_life_hook`); what it does after the refusal is not seen yet (it is likely to stay in
ForceReturnHome and not fight). Step 4's fight needs a place with a navigation path (a camp save).

Before any run in the main checkout (`C:\Dev\totkCoop`): its build and stand-in pack date from 2026-11-15, before
the clean-up. Run `.venv\Scripts\python tools\coop\make_puppet_pack.py --version v143` (the pack changed: the
stand-in avoids lightning) and then a full `tools/build_game.py --version v143` (the hook list changed). The lifted
code is current (`recomp/` did not change).

The review before step 1 was done on 2026-11-17 (its report, `build/CODEBASE_REVIEW.md`, stays outside git: it lists
weak spots of a public repository; finding IDs below are its). Fixed, in the report's order (commits 7cb76921 to
6061ab3f; each built, none run in the game yet):
- SYNC-001: the contraption sync opens its reader of the transport's inbox; the enemy sync, on by default, had been
  taking and dropping all its reliable messages and join/leave events.
- SEC-003, SEC-010, SEC-011, SEC-016: hosting asks for a session code (the address players type is now
  `<address> <code>`; the standalone relay takes `--code`); the router's forward follows the relay. The packet version
  is 32 (31 for the code, 32 for a player state without the fields nothing read).
- BUG-001, BUG-002, BUG-003, SEC-002, SEC-008, SEC-009: what another game sends is checked before it is used (numbers,
  offsets, counts); a stack overflow in the contraption status line and a write through a stale actor address fixed.
- SEC-001, SEC-004, SEC-005, SEC-006, SEC-012, SEC-013: names and owners of what another game asks this one to make,
  move or delete are checked where received (README rule 7).
- REL-001, REL-002, SEC-014, SYNC-004, SYNC-005, SYNC-008, BUG-004, BUG-005: session and slot lifetimes (a lost LEAVE,
  copy requests released, tables that filled and never emptied).
- TEST-001 to TEST-006: the test tools judge the copies' real places, fail on any FATAL line and when nothing was
  compared, and no longer pass on the sync's own bookkeeping.
- SYNC-002, SYNC-003, RACE-001, RACE-002, RACE-003, SEC-015, SEC-017, REL-004, BUILD-001, ARCH-001, DUP-001, DOC-001,
  DOC-002: the enemy outbox and shot table, threads' shared state, shared-world stamps, the rotating ground's sender,
  test tracers, hooks and functions with no use, docs and comments.

Run once (2026-11-17, `run_session.ps1`, 90 s, both games standing still, no pictures taken): game A hosted with the
code, game B joined with `127.0.0.1 TEST42`, each game made the other's stand-in ("slot 0: Player ... in the world"
in both logs), the router was asked for the forward only after the relay had the port (no router answered here), no
FATAL line and no message dropped for an unopened reader. B's leave at 70 s fell after the run's end. Nothing else of
these fixes has been exercised: moving players, enemies, contraptions and hits wait for step 1's runs.

Left, and where it goes:
- With step 2 (engine reads): SYNC-006, whether one actor's calc can run inside another's (an enemy copy's
  thread-local marks stay set across other actors' calcs, and a held brain's grace may turn away another actor's
  target reset). Its change was taken back (4d217dc4): the calc is reached only through its vtable entry, but a call
  through that entry from inside another calc is not ruled out by reading. Step 2's part 3 keys the node tick and the
  target reset on the call's own actor, which holds either way; whether calcs nest is still not read (R26 names the
  run that decides). PERF-001 was settled by reading the calc's
  entry and fixed again (see its commit).
- A protocol change for contraption ownership (SEC-007 in the report; no step yet). The session code keeps it to
  invited players.
- With step 1's runs: SYNC-007, a contraption copy's device striking an enemy this game runs counts in both games.
  Leaving it to the device's game (tried in e9b9ddcf, taken back) loses the blow when that game has not loaded the
  enemy; the checker's life column shows which case happens.
- Replaced by step 1's checker: the enemy bench's own bookkeeping (tables equal, shot counts; en_bench does not run
  the checker yet). The sync audit's empty enemy list is removed.
- `coop_hooks.h`: the enemy hooks 0x2314ab0, 0x42ec98, 0x1b87a9c, 0x195321c, 0xa70a1c, 0x4e603c, 0x4f59ec, 0xc448c8
  and 0x1b70a04 have no handler; step 2 is to use them and replaces 0x1bb16a0 and 0x1ba7710.
- Small, when the files are next touched: duplicated helpers (quaternion conversions, FNV hashes, main-body lookups,
  the equipment-slot walk, the "paused" tests, the report's consolidation table); comments that still name removed files or tests (fewer than the 40 listed before);
  48 input scripts in
  `tools/coop/` that no file names; the untracked `map_hold.txt` and `menu_hold.txt`; the
  parked branches `claude/coop-arrow-tail-wip` and `claude/quizzical-poincare-8711f5`.

### 1. The mismatch checker

Both games write, once a second, every actor within reach of either Link, read from the game's own memory: identity
(placement hash or the sync's run-time id), name, position, rotation, life, death state, the command in each
animation slot, what each equipment slot holds, whether it is drawn. A tool lines the two games' records up by time
and identity and lists every difference beyond a tolerance, including an actor that exists in one game only. It
replaces the sync audit's enemy check, which always wrote an empty list.

The scripted pair runs use the Python relay (`server/coop_relay.py`); players host from the Co-op tab with the
in-game relay (`coop_relay.c`). At least one checker run hosts from game A's tab, so the relay players use is tested.

Movement and animation are judged from the first pass, per enemy copy against its owner, from each game's
per-frame record. Targets (set before the first measurement; a step is not done on state agreement alone):
- lag (the delay that best lines the copy's path up with the owner's, while it moves): at most 200 ms on one PC;
- place error at that lag: 95th percentile at most 0.3 m;
- stutter (the copy's frame-to-frame acceleration, RMS, over the owner's): at most 1.5 times;
- the owner's command in the first animation slot: at least 95 % of frames;
- the animation's phase (clock difference on the same command, in seconds of the owner's clock rate): 95th
  percentile at most 0.1 s;
- once a second: no difference that holds two seconds in place, rotation, life, death, ragdoll, drawn, slot commands
  or equipment, and no enemy within 60 m of a Link shown in one game only;
- added after the baseline (what an action does): attacks armed with the owner in at least 95 % of the owner's armed
  moments, and armed without the owner in at most 5 % of the copy's armed frames; effects and sounds started by key:
  at least 95 % of the owner's made in the copy's game too, at most 5 % of the copy's game's not the owner's; every
  blow between an enemy and a Link in both games, with the same outcome. A run with none of attacks armed, effects by
  key or blows recorded is "not judged".

Done when: it runs on a scripted pair, its report lists differences by actor and kind, and a deliberate desync
(an enemy moved in one game by a test key) shows up in it.

Built (2026-11-17): `runtime/coop_check.c` writes each game's `logs/check.jsonl` (with
`TOTK_COOP_DEBUG=1`), read from the game's memory with the enemy sync's readers of slots and equipment
(`en_read_anim`, `en_read_equip`, which tell no other game anything); `tools/coop/check.py` compares the two
(enemy-sync.md, "Checks"); `run_pair.ps1`, `run_session.ps1` and `play_two.ps1` run it at the end. The deliberate
desync is `run_pair.ps1 -Nudge <t>,<s>,<m>`: game B shows its first enemy copy m metres east of where its owner's
state puts it, through the copy's own shown place, so its pictures show it too. The sync audit's empty enemy list and
its enemy check are removed. Checked without a game: `check.py` on a made-up pair of records found a 120 ms lag, the
planted 5 m desync in its window, and an enemy in one game only.

First run (2026-11-17, `run_pair.ps1`, 60 s, both Links standing, a test Bokoblin at 20 s, pictures from both games):
the record was read in both games with no unreadable line; 7 enemy-seconds compared once a second; the copy against
its owner frame by frame: the same command 99 % of frames, phase p95 0.03 s, place error p95 0.58 m (it moved 1.8 s,
too little for lag and stutter, so not judged against the 0.3 m target). One difference listed: the new Bokoblin was in
game A only for its first 2 s (the spawn sync sends a new enemy about 2 s after it is made). The pictures agree: both
games showed it beside the Links, then running off, then gone. A commit review of the checker found ten ways
`check.py` could pass on too little or judge wrongly (a nudge asked for and never made, no copy that moved, two
owners, unreadable lines, duplicate identities, the owner per second, the lag match, phase per command); all fixed:
a run where no copy moved enough is now "not judged" (exit 2), not a pass.

Gate runs (2026-11-17, both Links standing, a test Bokoblin at 20 s, the planted desync asked of game B at 35 s for
8 s, pictures from both games):
- `run_pair.ps1` (the Python relay): PASS. The planted desync was listed on that Bokoblin for its 8 s and nothing else
  was; the Bokoblin stayed (its AI asked its far delete every 3.3 s, refused) and ran about, so movement was judged for
  the first time: lag 60 ms, place error p95 0.11 m, stutter 0.71x, the owner's command 100 % of frames, phase p95
  0.004 s, all within the targets. 27 enemy-seconds compared once a second.
- `run_session.ps1` (game A hosts from its Co-op tab, B joins with the code): FAIL, on a real desync. The Links stood at
  the platform's edge there and fell about 38 m at 26 s (the Bokoblin was at them); A handed the Bokoblin to B, whose
  Link was then nearer (26.5 m against 34.1 m: the rule working); in B it took ForceReturnHome and its actor went
  (B's log: "offered (this game's actor is gone)"; the keep is only in the game that spawned it, so very likely the same
  far delete, not logged in B); A took it back from its copy; and B never had it again: "missing", 26 s, until the
  end. The planted desync was not made (B had no copy at 35 s), and check.py says so. While B ran it, lag 60 ms and
  place error p95 0.11 m both ways.
- Found: **a run-time enemy whose actor is gone in one game while it lives on in another is never made again in the
  first** (the spawn sync makes copies only when an enemy is made). In play: a run-time enemy that one game unloads
  (its player walks off) and another takes over is gone for the first player when they come back. Goes to step 3's
  list (no change made yet).
- Pictures: `TOTK_SHOTS` times each game's pictures by its own world clock, and game B starts 3 to 4 s after A, so
  pictures of a moving enemy are not of one moment; they show it is there in both, not where. The checker's places are
  of one moment (the PC's clock).

The baseline before step 2 (2026-11-17, the camp save `build/profile-v143-camp`, restored from a worktree recycled in
the clean-up; `run_pair.ps1` with `camp_melee.txt` for A and `camp_watch.txt` for B, 110 s, seven Bokoblins, pictures
from both; the same run with the action layer off, as players have it, and on, `TOTK_COOP_EN_ACT=1` at its default
verbs). A fought in both (enemies' life went down; none died); B watched from about 30 m; no FATAL; 560 enemy-seconds
compared in each.

| | layer off | layer on |
|---|---|---|
| lag (the four that moved) | 70 ms each | 70 ms each |
| place error p95 | 0.03 m | 0.04 to 0.07 m |
| stutter | 1.19 to 1.23x | 1.18 to 1.27x |
| owner's command, worst copy | 90 % (three under 95 %) | 96 % |
| phase p95, worst | 0.084 s | 0.081 s |
| life differences | none | none |
| differences held two seconds | 6: a Guard Bokoblin run by neither game (each its own) for 19 s; a bow in slot 3 of a Guard Bokoblin in one game only, 40 s and 22 s; ragdoll 3 s twice; a command 4 s | 4: the bow in one game only, 36 s; a sword in one only, 3 s; ragdoll 2 s; a command 2 s |

So on what the checker measures, the action layer changes little: movement and life are the same, commands agree a
little better. That is expected: in both models the copy's animation is the owner's stated one. What the layer is for
(effects, sounds, arming, held things, physics an action does) the checker does not see yet; to measure step 2 onward
against this baseline, the checker needs those (an enemy's effects by key, its armed attacks, hits on each Link).
Lasting differences found in both runs, with or without the layer: a Guard Bokoblin's bow held in one game only, and
(one run) an enemy each game ran as its own. One run each: no repeat.

The baseline again with what an action does (2026-11-17, the same two runs after the checker learnt attacks armed,
effects by key and blows; no FATAL; pictures show A fighting in the camp in both games, B watching from 30 to 40 m):

| | layer off | layer on |
|---|---|---|
| attacks armed with the owner (four Bokoblins that fought) | 99, 93, 52, 100 % | 96, 86, 61, 89 % |
| attacks armed on the copy without the owner | 1, 3, 47, 0 % | 24, 3, 42, 12 % |
| blows between an enemy and A's Link in both games | 8 of 30 (22 in A only) | 10 of 28 (18 in A only) |
| effects and sounds by key | none recorded in either game | none recorded in either game |
| movement (lag, error p95, stutter) | 70 ms, 0.05 to 0.08 m, 1.10 to 1.51x | 70 ms, 0.03 to 0.04 m, 1.19 to 1.26x |

- Arming is the first measure where the two models differ: with the layer on, copies arm attacks their owner did
  not (up to 42 % of their armed frames; 24 % for the Dark Bokoblin, which agreed 99 % with the layer off). The
  action's own arming nodes and the arm replay may both be arming: step 2 reads this first.
- One Bokoblin (p5cb495b...) disagrees in both models (about half its armed frames): its attacks are armed on the copy
  at other times than on its owner. Not read yet.
- Blows: every blow listed in one game only is in A (where they happened) and not in B, whose Link was 30 to 40 m
  off: B did not register the copy's blows on A's stand-in, nor the stand-in's on the copies, most of the time.
  Whether that is what B shows (a blow that misses there) or the game not testing hits that far from its own Link is
  not known; a run with B close to the fight tells.
- Effects by key: the Bokoblins started none in this fight (the enemy sync logged none either), so the effect record
  is not shown to work yet; a Fire Wizzrobe (its `WeatherFlash` is started by key, measured 2026-11-17) shows it.
- One run each, no repeat.

Two runs to settle those (2026-11-17, layer off):
- Both Links fighting in the camp (`camp_melee.txt` for both, 110 s): an enemy's blow on a Link is in that Link's game
  only, in every case (A: 24 on its Link, none on B's stand-in; B: 15 on its Link, none on A's stand-in). That is the
  design (a stand-in takes no enemy contact; each game decides hits on its own Link from what it shows), so the check
  is now: a copy's blow on a Link must come while the enemy's owner had an attack armed. 3 did, 1 did not (a Bokoblin
  hit B's Link with nothing armed in A: a blow the owner never made). A Link's blow on an enemy was in both games 21
  times, in one only 2, with the same outcome every time. Some blows of an enemy on its own game's Link came with no
  arm call at all, so arming is not every attack. Attacks armed agreed worse than with B watching (22 to 93 % found
  per copy), not read yet.
- A Fire Wizzrobe beside A (90 s, the Great Sky Island platform): it floated by the Links in both games and never
  attacked (no shot, no weather, nothing armed), so effects by key are still not shown to work. Only AI nodes and a few
  engine paths start an effect by key (36 calls of main+0xa98cf8 in the game, read in Ghidra); clips start theirs
  otherwise. Effects by key are now "not judged" alone when none were started; the run is judged on the rest.

Step 1 is done by its "done when": the checker runs on a scripted pair, lists differences by actor and kind, finds the
planted desync, and one run hosted from the Co-op tab.

### 2. Block at engine functions

While a copy's action runs, this thread knows it (`tl_act_actor` in `coop_enemy_act.c`). A call made under that flag
into any of these is refused, whichever node made it:

- actor create (main+0x599670 by caller; main+0xaf100c for equipment)
- equipment mode (main+0x4f59ec)
- drop and throw records (main+0x1b738e4, main+0x1b73be4)
- remove (main+0x1b70a04), pick up (main+0x1d71dfc), lifter throw (its entry main+0x1ba796c)
- shoot and prepare (the Shooter's entries)
- the death request, the drop and kill-flag bits
- noise for other actors (ExecutePerceptionEmitNoise)

The full list, with arguments and sources, is facts/enemies.md section 4; read it before building. It corrects two
addresses this plan first had: main+0x1bb16a0 is the AI's memory of a weapon, not the pick-up, and main+0x1ba7710 is
the lifter's release setter, not the throw; both are off `coop_hooks.h` now, replaced by the throw's entry.
Addresses no runtime code uses yet rest on the research notes alone and are read again before use. For each function: what its callers do when it is refused (a node that expects an actor back
may crash). The class list stays as a second net; a refusal at an engine function logs the node class, so a
class missing from the list is found.

Done when: each function is read and blocked, and a scripted run with every verb on logs the refusals with no crash.

Read (2026-11-17, research enemy/gaps/R24, R25, R26; facts/enemies.md 4.1 has each function's safe answer). The
design, built as one piece:
1. **Refusals.** At each function of facts/enemies.md 4.1, first thing in its hook: when `tl_act_actor` is set (and,
   where the function names its actor, that actor is the marked one), skip the body with the answer the table gives
   and log the function and return address once per pair. New hooks: the lifter throw main+0x1ba796c, drop now
   main+0x1b55b48 and reserve main+0x1b55bb4, the noise and terror producers main+0x1f40d34 and main+0x4cac5c,
   placementSetDead main+0x195321c's existing hook, the Bool64 setter main+0x2ab6dcc. main+0x1ba7710 and
   main+0x1bb16a0 come off the hook list when nothing else uses them. The mod's own replays run outside the mark and
   are untouched.
2. **Deny list.** The nine classes R24 found missing (facts 4.1) go into `coop_enemy_act_deny.inc`;
   OneShotEquipmentUserRequestChangeState stays off it.
3. **Marks by actor** (SYNC-006). Each decision keyed on a thread mark checks the call's own actor: the node tick under
   `tl_act_actor` compares the node's actor ([[[node+8]+8]+0x1f8]); the target reset main+0x24f0a9c compares [x0]
   with the held actor instead of testing that `tl_grace_bsa` is set (today it leaks into every later calc on the
   thread until the next enemy's, with no nesting needed). That holds whether or not one calc can run inside another,
   which reading did not settle (R26).
4. **The play limit** (both models, measured: most of the copies' extra and late arming, so late blows on the copy's
   game's Link). `coop_enemy_copy.c slots_apply` stamps its 12-frame limit at every play, so a command that follows
   another within 200 ms (Turn, then Attack) starts 200 ms late; the clock is then jumped to the owner's, which does
   not move the clip's events (facts 5.3). Stamp the limit only when a play did not take. Catching up without a jump
   across an event (main+0x1b569fc, read first) is left for after this step.

Built (2026-11-17), not run: the four parts above, in one branch. Part 1 is `coop_enemy_act.c en_act_refuse`, asked
first in `en_copy_hook`'s marked block, in `coop_spawn.c coop_hook` for the three creates and in `coop_life.c` for the
deaths and the Shooter's prepare; the six new hooks were checked in Ghidra as function entries of the shapes the
research gives, and the create's error-code pointer as the entry's [sp+8]. A death is refused under the mark alone
(R25), not only when it is about the marked copy: an action asks deaths of other actors too (its weapon by the remove,
a lifted actor, bullets). Part 2 adds the nine classes (276 now). Part 3 keys the node tick and the target reset on the
call's own actor (`tl_grace_actor`). Part 4 stamps `slot_try` only when the command read back after a play is not
the one asked. Each change was syntax-checked with clang; no game was built or launched.

Gate: the camp fight (`camp_melee.txt` for both Links) with the layer on and every verb on
(`TOTK_COOP_EN_ACT=1`, `TOTK_COOP_EN_ACT_VERBS=all`): no crash, each refusal logged by function and caller, and the
checker's list against the baseline above: attacks armed with and without the owner better than before (the play
limit), nothing new in the once-a-second list.

Gate run (2026-11-17, built from the step's four commits 0a88d075 to 7a54b8d7; 110 s, both Links fighting; pictures
from both games show the fight, each player's stand-in in it, the same guard effect in both):
- No crash, no FATAL. Refused in B (the copies' game), each logged once with its caller: a Shooter's prepare
  (from main+0x2452110), shoot (main+0x258e710) and sleep (main+0x2560898). No refusal "let through" for another actor.
- Attacks armed, much better (the play limit): with the owner 94, 100, 100, 100, 100, 100 and 90 % per copy (the
  baseline with both fighting: 22 to 93 %), without the owner 0 or 1 % (baseline up to 62 %).
- Worse: the copies game A showed of enemies game B ran moved with stutter 1.79, 1.97 and 4.74x and one place error
  p95 of 0.33 m (targets 1.5x and 0.3 m; the copies B showed of A's enemies, 0.22 to 1.31x; the baseline with the
  layer off, 0.91 to 1.29x). Whether the play limit or the layer with every verb
  causes it is not known: the same run with the layer off tells.
- Once a second, 9 differences held two seconds (the baseline, 8): new are two Bokoblins missing in B for 2 s and a
  rotation 27 degrees apart for 2 s; the bow held in one game only again (20 s).
- Blows: a Link's blow on an enemy in both games 17 times, in one only 7, another outcome once; one copy's blow on A's
  Link with its owner (B) not armed.
So the gate is not passed: no crash and the refusals work, arming is fixed, but movement got worse on one side.

The same fight with the layer off (2026-11-17, same build): stutter 1.01 to 1.24x on every copy that moved (place
error p95 0.05 to 0.12 m), attacks armed without the owner 0 to 4 %, no FATAL. So **the play limit is good and the
stutter is the layer's** (every verb on). Not read yet, a guess: what a copy's action does to its own body (its
controller's move, the physics an action asks) fights the placing of the copy at its owner's pose.

Read (2026-11-17, research enemy/gaps/R27): the guess was wrong. Nothing moves a copy off its placing (its place is
its owner's at the lag on almost every frame; "frames not at the pose asked" 0 throughout). The stutter figure was
the checker's: it set the jerk of a copy over the seconds its owner ran it against the owner game's whole run, which
includes the seconds that game showed the enemy as a copy. Fixed (`check.py` takes the owner's frames of the same
seconds); with it, the gate run's copies are 1.15 to 1.28x, under the target. What is real: in B, three enemies B
had run the layer on as copies and then took over **flew** after a blow (10 m up in 0.1 s, falling at 90 m/s,
sliding 30 to 66 m/s, at a partial ragdoll), and their copies in A showed it faithfully; nothing flew with the layer
off. Three causes stay possible: a jump request a copy's action leaves on its controller (OneShotPhysicsCctSetJumpHeight,
main+0x38011a8, makes the same request as the denied OneShotPhysicsCctJump, read; it is now on the deny list); the
controller's move state written by index each frame (`coop_enemy_act.c cct_write`), which skips the state change's
leave and edge flags; or chance (three cases). What the take-over does not undo: the controller's state and the
action's queue cell. Next: the same gate run (it decides the first), then, if flights remain, read `ChangeMoveState`
main+0x298f7a8, the jump module's vtable +0x60 and the result pass main+0x240440 before changing `cct_write`.

Gate run again with SetJumpHeight denied (2026-11-17, 5a0147cb): no FATAL; frames where an enemy moved more than
0.5 m: 58 (the first gate run 138, the layer off 0). Two of the three enemies that flew no longer do; the Dark
Bokoblin still flew in B (its owner then) after a take-over, and its copy in A showed it. So the jump request was one
cause and not the only one: the move state written by index (`cct_write`) or what a take-over leaves on the
controller stays, and the reading above comes next. Otherwise: stutter 0.82 to 1.48x on every copy measured (within
target), place error p95 under 0.3 m but the flier's 0.29; every copy's blow on a Link came while its owner had an
attack armed (5 of 5); a Link's blow on an enemy in both games 18 times, in one only 4; attacks armed with the owner
under 95 % for two Bokoblins game A ran; 8 differences held two seconds, as in the baseline (the bow held in one game
only, ragdoll states 2 to 5 s, short animation differences).

Read (2026-11-17, research enemy/gaps/R28): the flights are not the layer's. Every one (4 of 4, both gate runs) began
within 0.15 s of a partial ragdoll started on an enemy in a full one (or on the same frame), and the partial one was
the flinch our sync asks for another game's hit (`coop_enemy_hit.c`): a killing hit, or a hit while the enemy lay
ragdolled. It only met enemies game B owned, and B owned only enemies it had taken over (which had been layer copies
there), which is why it looked like the layer's; the layer-off run never met the pair. Fixed: no flinch for a
killing hit (`en_hit_phase0`) and none while the ragdoll state is 3 (`en_hit_precalc`). Built; not yet run.
SetJumpHeight stays denied (it is the same act as the denied jump).

**Gate passed** (2026-11-17, f931baa7; the same camp fight, layer on, every verb; 16 take-overs between the games):
- No crash, no FATAL. Refusals logged in both games: the Shooter's prepare, shoot and sleep, each with its caller.
- No flight: 4 single frames over 0.5 m in all (the first gate run 138, the second 58), none a launch.
- Movement within target on every copy measured: lag 70 ms, place error p95 0.04 to 0.08 m, stutter 0.94 to 1.09x.
- Attacks armed with the owner 97 to 100 % per copy but one Bokoblin at 72 %; without the owner 0 to 3 % (the
  baseline: 22 to 93 % and up to 62 %).
- Once a second, 8 differences held two seconds, the baseline's number and kinds: the Guard Bokoblin's bow in one
  game only (43 and 54 s), a Guard Bokoblin each game ran as its own (6 s), ragdoll states (5 s), two Bokoblins
  missing in one game for 2 s. The pictures show the fight in both games and nothing in the air.
- Blows: one copy's blow on a Link, with its owner armed; a Link's blow on an enemy in both games 18 times, in one
  only 6, with another outcome 2 (the layer-off run: 6 and 1).
Carried to step 3: the bow in one game only, the enemy both games run as their own, the run-time enemy not made again
(step 1), the Link's blows seen in one game only, and attacks armed late on one Bokoblin. The layer does help arming with the
owner: 94 to 100 % per copy with it, 81 and 43 % for two Bokoblins without it (a clip started at the owner's command
still arms by its own clock). Next: read what moves a copy's body while its action runs (`cct_write`, the
controller's move state and velocity, and the action's own movement requests) against `en_copy_precalc`'s placing,
before any change.

### 3. All slots and interrupts, for the Bokoblin family

The aim, from the start: requests of all five slots, interrupt requests, and the form key. Added from steps 1 and 2:
the five desyncs carried above. Read in research R29 (slots, interrupts, form), R30 (bow, two games running an enemy
as their own, the run-time enemy not made again) and R31 (a Link's blows in one game, late arming), 2026-11-17; their
code claims checked against `main` and Ghidra (main+0x3486a4) the same day.

What was found:
- **Slots** (R29 1). The action request (main+0x50ad74) takes its slot from the request; each slot has its own state,
  and only Main runs the move-control adjustment and the interrupt teardown. A Bokoblin uses Main for every action
  and Sub only for the lower body while riding a horse (verbs 24 Ride, 0 None, asked once at a state's enter and
  leave). It has no SP graphs. The camp fight has no horse, so its gate cannot show Sub working.
- **Interrupts** (R29 2). Today an interrupt request on the owner is told as a stop, so a hit sends its copies to
  Wait. Sent with the interrupt bit, a copy would tear down its own action and could stay in "interrupt requested".
  Sent with that bit cleared and the force bit kept, the light reactions (SmallHit, MediumHit, Repelled, Guard,
  GuardBreak, GuardJustRepelled, StealthHit, Paralyze, Combust, Fall, SightDown) enter the right root and act on
  nothing step 2 leaves open. The heavy ones (Die, Struggle, Thrown, HugeHit, CriticalHit, WeakPointHit, Smash,
  Frozen, BrokenArmor) switch the body to rigid-body mode and push it, R28's launch shape.
- **Form key** (R29 3). BSA+0x2628 is a pointer to text; the default builds no prefix. A Bokoblin's forms are
  `Sleep`, `HorseRide`, `RideSeat`, and the form decides which root a verb finds (`Sleep_InterruptSmallHit`). Nothing
  carries the owner's form today.
- **Bow** (R30 1). The copy drops its own bow: while the owner's Guard nocks an arrow its bow's attachment link holds
  the arrow, the copy's does not, and the held-things rule drops the bow "to make it again with the attachment". The
  two creates fail, the tries never reset, and a take-over by that game then deletes the real bow in the other.
- **Both games' own** (R30 2). Not a desync of what players see: the enemy rests because neither game runs it (parked
  by the game's battle LOD manager, or both Links far). The checker reads it as two owners.
- **Run-time enemy not made again** (R30 3). Nothing makes a copy again: the spawn sync makes copies only on the
  maker's one SPAWN, and the enemy sync binds only actors that appear. Also: the maker's SPAWN_GONE deletes the
  enemy everywhere even when another game owns and fights it.
- **A Link's blows in one game** (R31 1). The checker's: it asks for the stand-in's contact in the other game, which
  `contacts_filter` throws away by design. Life agreed in both games all run.
- **Late arming** (R31 2). Copies 20 m or more from their game's Link stop advancing their clip between the clocks
  `slots_apply` writes, so its events, the arm among them, never come. The game is not updating those copies'
  animation; what gates it is not read (main+0x348680 skips when bits 17 or 18 of the player's +0x124 are set).
  R29's copy calls answered 3 ("this slot already took a request this frame", 8 % and 33 % of calls) also show
  copies whose calc did not run between two of our calls [guess: the same throttle].

Design:
1. **Owner, every slot** (`coop_enemy_act.c en_act_owner`). Tell every slot, keeping the last verb, variation and form
   per slot. Mode 1 when any of the three changed, not only the verb. For slots 1 to 4, verb 0 (None) is a real
   request and is told. Light interrupts are told with an interrupt mark; heavy ones and every other unlisted
   request stay a stop, as today.
2. **Message** (`MAct`). Add the slot and the form text (32 bytes). Checked on receipt: slot below 5 (5 and over run
   on Main), verb in range, flags only bits 0 and 8, texts ended and printable, the form one of the family's known
   ones or empty.
3. **Copy** (`en_act_precalc`). One queue per copy and slot. Each frame: set the form if it changed (main+0x88d524,
   then main+0xd141fc, outside the action mark; the text kept in a table the mod never frees), then call Main, then
   the other slots that hold a request. The interrupt bit is cleared, the force bit kept. Stop per slot: Main asks
   Wait with mode 1, as today; slots 1 to 4 ask None the way the game's own fill does (mode 0, +0x24 4, +0x28 0x11c).
   The half-second rule ("nothing told: Wait") stays for Main only; other slots hold their request until told. A
   take-over leaves slots 1 to 4 with None.
4. **Bow** (`coop_enemy_copy.c`). `equip_read_more` reads no attachment for slot 3. `eq_tries` and `eq_att_tries` go
   back to 0 after 10 s, and a create's failure bit (eu+0x4600, bit 0x200000000000, research G8 3.2) is logged.
5. **Run-time enemy made again** (`coop_enemy.c` phase 0, a new `coop_spawn_sync.c coop_spawn_remake`). For an entry
   that is run-time, alive, owned by another game, has no actor here and has a name: when the owner's latest STATE
   place is within 60 m of this game's Link [guess: inside a Bokoblin's unload radius, facts 13.5 open] and no
   remake was asked in the last 10 s, make it by name at that place under the same key, through `spawn_take`'s
   create path. `cell_resolve` then binds it as a copy and `far_sweep` covers it. The maker sends SPAWN_GONE only when
   no other game owns a live entry of that key. The test foe's keep from its own far delete applies in every game,
   not only the maker's, so the test does not bounce between games.
6. **Checker.** `coop_check.c role()` writes "r" for an OWN cell this game does not run (a reader of `runs()` in
   `coop_enemy.c`); check.py lists "owner" only when no game has "o" and one has "l". A Link's blow on an enemy is
   judged in the striker's game; the other game's stand-in contact is listed, not judged. A per-frame line for each
   stand-in (its weapon attack byte +0x660 and weapon place) is recorded as information.
7. **Far copies' clips** (research R32, 2026-11-17). Bits 17 and 18 of the player's +0x124 are not the throttle
   ("graph not built", "stopped at clip end"); the other AS_update callers are not a slower path; the calc is entered
   every frame and AS_update inside it is skipped by one of four gates, one of which (the 0xc4 pause masks on
   actor+0x3fc) would also explain R29's "answered 3". The stall turns on and off per copy in blocks of 10 to 40 s,
   more often at 20 to 35 m but also at 5 to 15 m. Its writer is not found, so no switch can be held. The calc's
   per-slot status loop does run on a copy. The change: AS_update adds 1 to G+0xd8 on every run (main+0x432fa0, read
   in Ghidra). At the calc-entry hook, a copy within 40 m of any Link shown in its game whose G+0xd8 did not move
   since the previous calc gets one AS_update call from us (x0 = G, s0 = the calc's dt times [AC+0x98], as the calc
   does at main+0x41ca18..0x41ca30; main+0xb51440 is the game's own call outside the calc). A once-a-second line per
   copy logs which gate held (R32 5.4's fields), so the gate run both checks the change and names the gate. Unread:
   whether the arm call (main+0x421a7c) is reached on the pause-mask path; if the run shows events but no arming, that
   is next.

Done when: the camp fight with the layer on, every verb, all slots and the light interrupts runs with no crash; no
`lets go of its Weapon_Bow_004` line in either game; no "owner" finding for a resting enemy; every copy within 40 m
arms with its owner at 95 % or more; and the checker's difference list is read and explained. A session run
(`run_session.ps1`, the test foe) shows the run-time enemy made again in the game that lost it.

8. **A Link's hit effects in the other game** (added 2026-11-17 at the user's request). A Link's blow counts only in
   its player's game; the other game throws its stand-in's contact away (`contacts_filter`), so whether the other
   player sees the hit spark and hears the hit sound depends on where those start: from the contact, or from the
   enemy's reaction. Read first where a blow's spark and sound start; then the checker records them in both games and
   compares them, as it does effects started by key.

   Read in research R35 (2026-11-17; its call site checked in Ghidra): the spark and the hit sound are one "Hit"
   request to the game's reaction system (main+0x2b4f008 on [main+0x395f518]+0x30), made by the struck body's own calc
   for each entry of its received-hit list after the damage step (main+0x1b90cb4 from main+0x422a18, then
   main+0x1b91844, which picks the type, Hit, Guard, GuardJust, HitIneffectual and others, from the victim's results).
   So the striker's game shows them and **the other game shows neither**: its stand-in's contact is taken out of that
   list. The checker never saw this: the request does not pass ELink/SLink, and no run has recorded one "x" or "s"
   event at all. Design (a later batch, after the R34 batch passes; two new hooks, so a full rebuild):
   - the striker's game sends, per blow of its Link on an enemy, the request it posted (type, flags, properties, place
     and normal relative to the enemy) in a new message; the other game posts the same request with its own users
     (the stand-in's and its enemy's). Sent properties, not recomputed, so a guard plays as a guard;
   - the checker records each "Hit" request ("r": victim, attacker, attack id, type) in both games and compares: an
     "r" in the striker's game within 2 frames of each blow, and one for the same enemy in the other game within
     0.3 s with the same type;
   - read before building: main+0x1b946f4, which runs after the requester's post on the struck actor [guess: the
     hit-stop, which would also be R34 item 4's missing pause], and which user is the source of a sword blow.

   Built (2026-11-22, the tester's play: the Lynel showed no spark or hit sound in the other game; coverage session,
   coop_enemy_hitfx.c, `TOTK_COOP_EN_HITFX=1`, off by default; message ENM_HITFX 106):
   - main+0x1b946f4(C = [comps+0x298], type, flag) is no hit-stop: it sets C+0x1c bits 3 and 4 and writes the
     reaction type into an int table of C+0x80 (+0x70 / +0x78, the values at +0x98, a changed bit at +0x88): the struck
     actor's own state, carried with it, so the other game posts only the request [read].
   - The source of a sword blow's request is the striker's user, request+0x28 = [[comps+0x80]+0x20] of the Link (R35
     1.2). A hook at the request (main+0x2b4f008, type "Hit" 0xfd30db51) sends one when its source is this game's Link
     and its target an enemy of the sync (owner or copy here), or its target this game's Link and its source such an
     enemy: the 0x148-byte request with its two users cleared, the place less the struck actor's place. The other game
     posts it to its own reaction manager ([main+0x395f518]+0x30) with its own users: the sender's stand-in and its
     enemy, the place on its own struck actor. Its own posts are not sent again.
   **Corrected the same night (the tester):** the other game does show the spark on most blows; it goes missing only
   sometimes, in the owner's window on the other Link's blows (window 2: game 2 ran the Lynel, game 1's Link struck),
   not tied to the daze or the ride. R35's "the other game shows neither" holds for a copy struck by the stand-in's
   contact, not for a blow sent whole: the owner adds it to the enemy's received-hit list ("player 1's blow N added to
   ... hits", coop_enemy_hit.c), and the owner's own calc then runs its damage step and posts the reaction as for its
   own Link's blow. In tonight's logs (build\play-2200-lynel) every one of game 1's blows 27 to 42 on game 2's Lynel
   was added and took life there; which of them lacked the spark cannot be told from those logs (no request was
   recorded then). So the replay above, posting every request, would double the spark wherever one plays: it stays
   off, and is to be turned on only for an arrival path the owner's own calc cannot reach, named with its reason.
   The hook now records every "Hit" request on an enemy of the sync whenever the checker records, setting or not:
   "G" this game's Link struck it (or it struck this Link), "T" this game's own calc posted one for a stand-in's blow
   (or an enemy's on a stand-in), "S" the replay posted one.
   **Pass:** a fight where both Links strike one enemy, each game running it in turn (the Lynel place). The checker's
   "Hit reactions" test (check.py): each "G" has exactly one "T" or "S" of the same enemy and kind in the other game
   within 0.3 s, for at least 90 % of them, and none has two. The first run without the replay names the blows whose
   owner posted none (a "G" with no "T"); those blows' arrival in the owner's log ("added to its hits", "a hit
   waiting", "taken over", a merged blow) gives the path to fix in the owner's own calc. A mark picture of each window
   at one blow shows the spark in both, and the other player hears the hit.

Built (2026-11-17, merge 606f6f71: seven commits, reviewed, the review's eight findings fixed; no warning; a second
review's four findings fixed in 269c915d). Not checked in code: the request's +0x24 field from the other game, and the
known form keys leave out keys that come through graph links.

**First gate run: FAIL** (2026-11-17, 269c915d; the camp fight, layer on, every verb; records in `build/gate5`):
- Good: no crash. No bow difference and no "owner" finding. Light interrupts told as forced requests. Movement within
  target on every copy (lag 60 to 70 ms, error p95 0.03 to 0.28 m, stutter 1.04 to 1.20x).
- Bad: attacks armed with the owner fell for the copies of game A's enemies in game B: 9 % (p8e74ea9), 38 %
  (p5cb495b), 75 % (the Dark Bokoblin, also 17 % armed without its owner), against 97 to 100 % in step 2's gate. At the
  missed attacks the copy's clip advanced every frame, so it is not the clip stall. Not found yet. Signs:
  - game B logged copies' Main calls with the slot's graph never run for whole seconds ("60 calls, its graph run 0
    times");
  - each game logged ten (the log's cap) action requests from the other refused by the new message checks, with no
    reason given;
  - the logs cap most action lines at their first few dozen, so they cannot show which requests were lost.
- Part 7's record names the stall: while a copy's clip stood, the game ran its AS_update about 8 times a second (not
  never), with actor+0x3fc 0x22901 against 0x800 or 0x22800 when it ran fully, and LOD+0xb6 bit 7 clear (0x40, 0x48
  against 0xc0, 0xc8). No pause mask of gates B or C was set. The 30-calc wait added after the second review stops
  the mod's call for such a copy, since the game's 8 runs a second reset the count; the wait has to go or change.
- One copy's blow on a Link with its owner not armed (game A, paced24f).
- Still in the list: ragdoll states for 4 to 6 s (three enemies), one shield held in one game for 2 s, one Bokoblin
  missing in one game for 2 s after dying.

Cause (research R33, 2026-11-17; its two key reads checked in Ghidra): not the action layer. A copy whose
actor+0x3fc has bit 0 or 1 set takes the calc's reduced body (main+0x41bb8c), which reaches neither AS_update nor the
arm poll (main+0x42ec98, from main+0x421a7c), nor the slots' per-frame clear (hence "answered 3" and "graph run 0").
Every missed arm fell in seconds with bit 0 set; copies in the full body armed 96 %. Step 2's gate had the same zero
for a copy 20 to 25 m off, and passed only because its fight kept copies nearer. Separately, every Run (verb 4) request
was refused by the new checks [guess: the float size limit]. Fixed: part 7 now acts exactly when the reduced body is
taken (read at the entry), making AS_update and then the arm poll as the full body does; the 30-calc wait is gone; the
request checks no longer limit the numbers' size, and a refusal logs which check and the verb. What sets bits 0 and 1
is not read. Built; the gate is to be run again.

Second gate run (2026-11-17, d8beed7c; records in `build/gate6`): not a valid gate. The PC was busy with another game,
and both test games ran at 32 to 34 fps (1 % low 14 to 15) against 59 to 60 in the first run. Lag, stutter and the
command and phase shares fail on that and are not judged. What it does show: no crash; attacks armed with the owner
91 to 100 % per copy (from 9 to 75 %), the mod's update and arm poll rarely needed (most copies stayed in the full
body at that frame rate); no bow difference, no "owner" finding. The refusal log named the check: Run (verb 4) and
verb 1 requests carry flag bits 1 and 2 (0x2, 0x6), which "bits 0 and 8 only" refused; the number-size limit removed
before was not it. The check now passes every bit but the interrupt bit as asked, as step 2 did (their meaning is
not read). To be run again on a quiet PC.

Third gate run (2026-11-17, f543f837; records in `build/gate7`; both games 59 to 60 fps): FAIL, near. No crash, no
request refused, no bow difference, no "owner" finding. Movement within target on every copy measured (lag 60 to
70 ms, error p95 0.05 to 0.09 m, stutter 0.54 to 1.06x). Attacks armed with the owner 100 % on every copy but one
(p5cb495b's copy in A: 88 %, and 9 % armed without its owner). What fails:
- command same under 95 % on three copies in game A of enemies game B ran, each of which moved little (87 to 91 %);
- one copy's blow on a Link with its owner not armed (A, p8e74ea9 at 29293.2);
- once a second: a Guard Bokoblin's slot 0 "Run" in A against "Wait" in B for 6 s; ragdoll states for 2 to 6 s
  (three enemies); one Bokoblin in A only for 2 s and one with differing death words for 4 s, both around a death.
Not explained yet: the logs cap the action lines, and none of the Guard's lines in A show the 6 s.

Explained (research R34, 2026-11-17; its code claims checked):
- Checker artefacts: the command share of a copy that moved under 2 s is taken at lag 0, so every owner change counts
  the copy's normal 70 ms delay (at 70 ms the three pass, 95.6 to 99.1 %); the Guard's "Run against Wait" is six
  separate seconds whose samples fell on a command change; a copy's ragdoll state reads 0 by design while its owner's
  bones show the ragdoll; a take-over's second is judged against the old owner.
- Real, small: (5b) a hand-over is offered in the same pass that applies the striker's hit, so the flinch plays in the
  game that gave the enemy away and not in the striker's; (5c) a copy's death word takes a fallback second cause,
  since the DEATH message's word is not used; (5d) a copy still waiting at death phase 3 when its owner's actor goes
  is freed and runs its own Die and ragdoll 2 s longer, sliding 4 m.
- A timing limit: (4) after the other player's blow the owner's clip stands about 0.1 s (hit-stop) and the copy's does
  not, so it swings about 43 ms early; one episode in six, enough to fail 95 %.
- Open: (3) a blow on L1 named the Junior copy (nothing armed, 6.6 m off) while the Dark Bokoblin beside L1 had a rising
  horn blow armed. Which body struck is not in the record.

Fixes (one batch, one build):
1. check.py: a copy whose lag was not measured is compared at a nominal 70 ms; a take-over's second is left out of the
   per-frame comparison; an "anim" difference skips a second where either side's sampled clock is below the copy's
   delay; "ragdoll" counts only where the owner's state is 0 and the copy's is not. Shown on `build/gate7` (those
   findings go, 5b's stays) and on step 1's planted-desync run `build/gate1` (it still fails).
2. coop_enemy.c handover: no offer while the entry has an unapplied hit or the actor's ragdoll state is not 0 (5b).
3. coop_enemy_hit.c: ENM_DEATH keeps the owner's death word, and a copy's death request takes cause and second cause
   from it when no stated state has one yet (5c); ENM_DEATH_END gives a copy waiting at phase 3 the signal before its
   entry is freed (5d).
4. coop_enemy_copy.c slots_apply: when the copy is ahead, the rate bend may go down to 0, so an owner's stand-still
   holds the copy (4). Stutter is watched in the gate run.
5. Logs, before the next run: each contact on this game's Link from an enemy (attacker, striking object, type, level,
   power, attack id, attacker place and ragdoll state; item 3); the hand-over line with the unapplied hit and ragdoll
   state; the copy's death line with where its word came from, and the phase at DEATH_END; a setting that lifts the
   action lines' caps for one named enemy.
Item 3's own fix waits for its log line. Still to run for step 3's Done: the session run with the test foe (part 5).

Fourth gate run (2026-11-17, merge 7c0d0e6f; records in `build/gate8`; both games 59 to 60 fps): FAIL on one item.
No difference held two seconds; movement within target on every copy (lag 60 to 70 ms, error p95 0.04 to 0.09 m,
stutter 1.12 to 1.27x); command same 99 to 100 %; every copy blow on a Link with its owner armed; no crash. The fixes
fired: two hand-overs held for a hit or flinch, eight "became a copy" with nothing under way, three copy deaths from
the owner's DEATH word, three copies given the end signal. The pictures show the fight in both games, nothing in the
air. What fails: the Dark Bokoblin's copy in B armed with its owner just under 95 %. All 14 of the owner's arm windows
had a copy window, but from 32529 on the copy's windows ended up to 0.09 s before the owner's (in gate7 they ended at
the copy's lag after it). Part 7's record names the cause: in eight seconds the copy's every calc took the reduced
body and the mod made AS_update each frame, while the game also ran it 24 to 42 times a second by a path R33 did not
find; the clip stepped twice in those frames and ran ahead. Fixed: the mod's AS_update now fills only a frame the game
left without one (G+0xd8 unmoved since its previous entry, our own call not counted). Built; to be run again, with the
session run. Item 3 decided nothing this run (no blow without its owner armed).

Fifth gate run (2026-11-17, e4daee10; `build/gate9`; 59 fps): FAIL on two items. The double step is gone: the Dark's
copy now gets about 60 AS_update runs a second in every state, ours filling the reduced-body frames. Movement, commands
(99 to 100 %), copy blows (6 of 6 with the owner armed) and every other copy's arming (96 to 100 %) pass. Failing:
- the Dark Bokoblin's copy in B armed with its owner 91 %: every owner window has a copy window, but in the seconds its
  calc takes the reduced body (actor+0x3fc 0x2901, ours driving) the copy's windows start 8 to 34 ms after the
  owner's instead of the usual 60 to 90 ms and end 30 to 90 ms early: its clip runs a few frames ahead while the mod
  drives it. Not read yet;
- the Dark's shield (slot 4, Weapon_Shield_006) held by its owner in A and not by its copy in B for 15 s from 32915.
  Not read yet.

For part 5's session run, a test setting: `TOTK_COOP_TEST_FOE_DROP=<s>` makes a game delete its own actor of the test
enemy once, s seconds after it first holds it as a copy, since the test keep now refuses the far delete that lost it in
step 1's run (coop_spawn_sync.c foe_drop_test). Built; not yet run.

Session run (2026-11-17, be8e87d9; `build/session3`; game A made the test Bokoblin at 20 s, game B dropped its copy
10 s after it had one): FAIL. The drop worked and the re-make fired at once ("lives on in player 1's game and has no
actor here: made again here", 2.1 to 2.6 m from B's Link), but every create it asked stayed pending (handle status 2)
for its 10 s and was given up ("could not be made (2)"); the first copy, made from A's SPAWN, had been made at once.
The enemy was "missing" in B 39 s to the end. The re-make also logged "made again" once before the first copy was
bound, harmlessly (that create was already in flight). Why a later create of the same name stays pending is not read.

Explained (research R36, 2026-11-17; its key reads checked in Ghidra and the code), and fixed (built):
- The re-make's creates did not stay pending: each was given up in the tick it was asked. `spawn_tick` read `now`
  before `remake_tick`, the create was stamped after it, and the unsigned "given up after 10 s" test wrapped. Fixed:
  `now` is read again after `remake_tick`.
- The shield (and the Guard's bow since step 2): the copy's equipment create passed the holder's slot (4, 3) where the
  game wants an equipment kind (8 shield, 7 bow, 0 weapon; the game's own node at main+0x25237d8 / 0x25238d4).
  Accepted, never filled. Fixed: the slot is mapped to its kind, and slots with no kind read are not made.
- The Dark's early arms: the game's cheap animation step (main+0x348680, for an on-screen actor) advances the clip
  nodes' own times without raising events or counting G+0xd8, so part 7 saw "missed" and stepped the node times a
  second time; the events came at about twice the clock. Fixed [guess, to be confirmed by the run]: after the mod's
  AS_update, G+0xe0 is set to 1, which makes that cheap step run the full AS_update itself (events raised, counted),
  so the mod stays out.

Sixth gate run (2026-11-17, c0fd6e95; `build/gate10`; 59 fps): no difference held two seconds; the Dark's copy armed
with its owner 100 % (from 91), so the cheap-step fix holds; movement and commands within target. Still failing:
- two Junior copies' arming, 89 % (p8e74ea9, one window 0.13 s early among nine) and 57 % (p5cb495b, a single owner
  window of 14 frames, the copy 0.17 s late): small samples, not read further yet;
- two copy blows on a Link "with the owner unarmed": item 3 decided. The new contact line shows the contact naming the
  Junior paced24f as the attacker while the striking object was the Dark Bokoblin's own body (1.6 m off; the Junior
  3.4 m, unarmed). The checker now records a body blow's striking enemy as the striker (coop_check.c coop_check_hits);
  the outcome sent to the wrong enemy's owner is left for now (it only logs for "landed").
Session run (`build/session4`): the re-make works. B dropped its copy, the enemy sync asked a re-make at once and the
second try made it ("made again for the enemy sync: requested here", then "made here"); B was without it 10 s, since
the first try found the deleted actor still keyed. Fixed: an actor of that key, or one made for it, counts only while
alive (coop_spawn_sync.c spawn_make). Built.

Seventh gate run (2026-11-17, 6667dec1, the second review's four fixes in; `build/gate11`; 59 fps): FAIL, small. No
difference held two seconds; every copy armed with its owner 95 to 100 %; every copy blow on a Link with its owner
armed (4 of 4); movement within target (lag 60 to 70 ms, error p95 0.04 to 0.07 m, stutter 1.10 to 1.21x); no "lets go
of its Weapon_Bow" line in either game; the pictures show the fight in both games, nothing in the air. Failing:
- "armed without the owner" over 5 % on two copies in B (the Dark, 10 % of a few dozen frames; p5cb495b, 5 %): both
  copies took the full body all fight (part 7 made no call for them), so not the G+0xe0 cycle; edge frames of short
  windows, not read further;
- the parked Guard pacb28d's phase p95 over 0.1 s, in both games' copies (it stood all fight; its copy in A was
  driven by part 7, about 40 of 60 updates ours and the rest the game's, the one in B not at all). Not read further.
- Not exercised: the equipment-kind fix (no "is given" line: no copy lost a held thing this run).
Session run (`build/session5`): PASS for part 5. B dropped its copy and the re-make made it again on the first try;
no difference held two seconds (arming and blows not judged: no fight in that run).
Part 8 (hit effects) is not part of this step's Done; it carries to its own batch after step 3.

Explained (research R37, 2026-11-17; its G+0x150 branch and code claims checked):
- The extra armed frames: a blow of a game's own Link on an enemy stalls every enemy's clip in that game about 0.1 s
  (the game's hit-stop), and the other game does not stall; a copy armed then runs about 0.09 s late. Real, small and
  inherent: each game has its own hit-stop. A known limit. [guess: main+0x1b946f4, which runs after the hit request
  (research R35), may be that hit-stop; if so, part 8 is where it could be carried across.] check.py: for the copy's
  frames from 0.05 s before to 1 s after such a blow, the arm check's late side is 150 ms; the early side stays 50 ms,
  so an early arm still fails.
- The parked Guard's phase: a checker artefact. A crawling wait clip's few hundredths of a second, divided by its
  near-zero owner rate, read as 0.17 to 0.44 s; the phase rate is now at least half the record's clip rate. Why the
  owner's clock crawls after a take-over is open.
- Real, still: driven copies' events run about 1.5x their clock in some windows (gate10's p8e74ea9 early window). The
  G+0xe0 write is now made in every frame part 7 acts, not only after its own AS_update; a per-frame line for the
  enemy `TOTK_COOP_EN_LOG_KEY` names ("coop: en: clip frame:") shows G+0xe0, G+0x150, G+0xd8, G+0x124 and node 0's time.
Checked both ways on the records: gate11's four findings go; gate10 still fails on p8e74ea9's early arm; gate8 and
gate9 are unchanged; step 1's planted desync (`build/gate1`) is still found. Built.
Next gate run, pass: driven copies' arm edges inside a command at about 1x their owner's, AS_update runs at most about
61 a second. Fail: more than 60 runs a second (forcing the full path doubles a counted update); the per-frame line then
names the path, G+0x150 among them.
Open, not failing: full-body copies the game updates only 14 to 24 times a second (a part 7 gap, R37 3).

Eighth gate run (2026-11-17, b2e2f9c2; `build/gate12`; 60 fps; `TOTK_COOP_EN_LOG_KEY` on p8e74ea9): **PASS.** No crash;
no difference held two seconds; every copy armed with its owner 99 to 100 %, none without it; 6 of 6 copy blows on a
Link with the owner armed; movement within target (lag 60 ms, error p95 0.03 to 0.05 m, stutter 1.07 to 1.21x); no
"lets go of its Weapon_Bow" line; the pictures show the fight in both games, nothing in the air. Part 7's pass sign
holds: in every full second a copy was driven, the game's and ours made 60 to 62 AS_update runs (30 to 41 ours), so
the G+0xe0 write doubles nothing. Lines reading over 60 are the record line's own: it is printed only while the enemy
is a copy, so after seconds as an owner its count spans them (one read 1205 with none of ours); a per-second line it
is not. The named Junior was never driven this run, so the per-frame line wrote nothing, and its early-swing case
did not come up to be judged.
With the session run's pass (`build/session5`), step 3's Done is met: the camp fight with the layer, every verb, all
slots and the light interrupts runs with no crash; the bow is kept; no "owner" finding for a resting enemy; every
copy arms with its owner at 95 % or more; the differences of each run are read and explained (R33, R34, R36, R37); the
run-time enemy is made again in the game that lost it. Not exercised by these runs: the Sub slot (no horse), a copy
given a lost shield or bow (the kind fix), and the early-swing fix on a driven copy in an armed window.
Known limits carried: each game's own hit-stop (a copy's arm up to about 0.1 s late in the striker's game); a Link's
hit spark and sound missing in the other game (part 8, its own batch); full-body copies the game updates 14 to 24
times a second; the parked Guard's crawling wait clip after a take-over (cause open).

### 4. One camp fight in play

Asked of the tester, by name, with the layer on for Bokoblins. The checker runs and screenshots are taken from both
games. This is the side-by-side test that settles the design.

Done when: the tester has played it and the checker's report and the tester's account agree on what was wrong.

The layer stays off by default until this step passes (`play_two.ps1` does not turn it on: the play session is
started with `TOTK_COOP_EN_ACT=1` and `TOTK_COOP_EN_ACT_VERBS=all` set, and `-Profile build\profile-v143-camp` for
the camp save). Decided 2026-11-18. Since step 5 the layer is on by default for the camp's Bokoblins and neither
setting is needed for them.

**First play, 2026-11-18** (`build/play1`: the camp save, the layer on with every verb, `TOTK_COOP_ELEM=1`, about
3 minutes, both games closed cleanly). The tester saw the enemies right in both games. The checker agrees for the
enemies: no difference held two seconds in 795 enemy-seconds, copies 60 to 70 ms behind with error p95 under 0.1 m,
arming 99 to 100 %, 42 Link blows (32 hit, 10 guarded). Its one FAIL is its own: a Guard Junior's arrow that struck
the guest's Link was judged as a blow "with no attack armed", and a shot needs none. The sync audit (Links, objects,
time, weather) found only two stuck arrows 1.4 to 1.5 m apart.

The tester also saw two things neither report shows, both outside the enemy sync, so step 4 is not passed until 4a
is done and played:
- a Farosh-horn arrow's shock dome (`ElectricWaterBall`) shown forever in the other game: its copy is frozen in place
  as an arrow's copy is, so it never ends (guest log: the copy made, never gone);
- the Earthwake Technique's shockwave (the unarmed special attack) no longer shows on the other game's stand-in. It
  did on 2026-11-05 (bb88ea86, "The proxy makes its own sword beam and Earthwake shockwave"). A candidate, not
  checked: a876b72f (2026-11-17) dropped the life fields the proxy's attacks used ("proxy attacks: its life, so the
  proxies' match").

### 4a. Fixes from the first play, and the reports' reach

Before step 5, in one build, then played again by the tester:

1. **Weather.** Research weather/W1: `follow_host_weather`'s release `WX_RELEASE` main+0x21d0c18 is
   OneShotWmSetUsePlayerPosForEvent, not a release; the real one is main+0x21d0814 (wm, flag), ResetWeather. While
   forced, the guest's own reading echoes the force, so the "again" test cannot see rain. Fix the release (and
   `docs/coop/facts/engine.md` 11.2), and add W1 section 5's measurement line, once a second from the first ready
   read, behind `TOTK_COOP_DEBUG`. The flag and the rain test (W1 section 4, items 2 and 3) wait for what that line
   shows.
   What it showed in the second and third camp plays (W1 section 6). Each host went from 0 to HeavyRain (3) by its
   own forecast, and the guest was forced to 3 within a second:
   - Flag: stays 0. The guest's three climate objects faded at the rate of the host's own fade, and nothing pinned or
     outranked the force (R+0xcdc and R+0xce0 -1, override -1, no cave blend in every probe). The host's fade took
     21 s, and its rain came from 15 s to 33 s. Flag 1 would show full rain at once.
   - Rain test: not written. No probe shows what it is for: the guest's own weather showing through a force, or rain
     under a forced clear. Neither play had a forced clear over rain. The run that settles it: the camp save with
     `TOTK_COOP_FAKEWEATHER=0` in game A and `camp_watch.txt` in both, about 2.5 minutes, through the guest's own
     turn to rain about a minute in. The test is needed only if the guest's `rain 0x15` then rises while its objects
     read `0>0 1.000`.
   - Found instead: a time-of-day set on the guest (`follow_host_time`) ended the weather fade at once, both times
     one came during a fade. There were 18 sets in the second play's 3 minutes, from 1 s to 30 s apart. The guest had
     full rain (2.0) 11 s after the change in the second play and 3 s after it in the third. The host's rain began at
     15 s and was full at 33 s. Why is not read: the time request, main+0xb6bff8, runs a world update on a fresh
     request. This is a follow-up for the time follow, not changed here.
   - The probe's `cell` reads -1 in every probe of both games, the host's 0 and 3 included. So it is not the
     forecast's type, and W1 section 3's "the guest's own forecast" stays unread.
2. **The checker's shots.** A copy's blow on a Link by a shot (an arrow, a thrown thing) is not judged against the
   owner's armed attack.
3. **The shock dome** and any other effect actor a fused arrow leaves: the copy ends when its owner's does, or is not
   made and the stand-in's arrow makes its own (to be read first).
4. **The Earthwake shockwave** on the stand-in: what broke it (to be read first, from the git history and the proxy
   attack code), then put back.
   Fix B is chosen (research players/P1 section 4.5): the stand-in shoots its own grave, and the burst message
   0x7691000b is sent to it. It waits for Probes A and C (P1 section 5.4, in the build with `TOTK_COOP_DEBUG=1`).
   The probes answered in the second camp play (2026-11-18), and fix B is written (`coop_players.c`, "The
   Earthwake"; `TOTK_COOP_EARTHWAKE=0` turns it off): the owner sends counters for its grave waking and for the
   burst and end messages, and the other game shoots the stand-in's own grave, copies the charge ratio and sends the
   same two messages. Not yet run. The audit's attack-effect-missing shows only that the stand-in's grave was shot
   (it notes a grave waking, not bursting); whether it bursts is told by the pictures and by the grave's state in
   the `coop: earthwake: ... the end sent` line.
   The third play (2026-11-18): the stand-in's grave bursts, but its Link shows no glow and no field while it
   charges. Those are the Player's XLink actions named as its AS commands (DotonCharge, DotonHoming), which a
   stand-in, running no AS, never has. The owner sends its Doton AS command (NetState.earthwake_as). The other game
   sets that action on the stand-in's users, as the AS's XLink bridge ([comps+0x298], main+0x253cb0) does, through
   main+0x2546ac. It is held until the command changes, then ended with "". The first step 4a run showed an emit by
   key finds neither. Not run yet: `coop: earthwake: slot N: XLink action '...' set` gives the slot and each user.
5. **The reports' reach.** A difference the tester sees must show in a report. The sync audit gains what a Link does
   that the other game should show: its attacks and special moves (the proxy attack effects: the sword beam, the
   Earthwake shockwave), the effect actors its arrows and fused materials leave (each made and ended in both games),
   and a list of what neither report checks, printed at the end, as `check.py` does. Done when a run with each of
   items 3 and 4 broken fails the audit, and the fixed build passes it.
6. **A copy's gear deletes told as destroyed.** In the first play B's copy of a Bokoblin let go of its sword and
   shield as its owner's enemy dropped them; B told them destroyed, and A took the life of its own dropped loot of
   those keys (research players/P2, side observations). The enemy sync's own deletes of a copy's gear, of a thing a
   copy threw once it rests, and of an object another game's enemy picked up are not told (`coop_deleted_here`).
7. **No hand-over mid-ragdoll when this game stops running an enemy.** In the second play A paused while its Dark
   Bokoblin was at ragdoll state 3, stopped running it, and offered it to everyone; B took it with none, and A's copy
   lay on for a second (check.txt's one FAIL). The "no longer runs it" offer now waits while the ragdoll state is
   not none, for at most 3 s more, as the offers to a nearer player do (`coop_enemy.c own_pass`). Replaced in item
   8:
   - The hold is gone. Only an AI node ends a full ragdoll (read), and a game that no longer runs the enemy runs none
     of its graphs, so the hold ran to its bound (seen in the first step 4a run, 2.5 s).
   - The lying copy is recovered at the switch instead (item 8).

Done when: items 1 to 5 are in, the audit and the checker pass a scripted run that does each (a Farosh-horn arrow,
an Earthwake, a host far away and back), and the tester plays the camp again with nothing seen that the reports
do not list.

The shock dome (item 3) is left to the tester's replay of the camp, with no test hook (decided 2026-11-18): no timed
script makes one certain (the third runs, below). Item 5's dome half is the second `-Broken` run's (cd1c6023)
long-lived-effect.

The scripted run is `tools/coop/step4a_run.ps1`, about 3.5 minutes, in two runs:
- The plain run checks each case by its log lines, then the audit and the checker. The input is `step4a_a.txt` and
  `step4a_b.txt`: each player does an Earthwake with the other watching from behind, A knocks the camp down with a
  second one and pauses 2.5 s, B shoots three arrows fused with Farosh's horn at the ground in the rain (a dome is
  sent only when it forms within 6 m), and A goes 1500 m away from 125 s to 145 s.
- `-Broken` turns items 3 and 4 off (`TOTK_COOP_EARTHWAKE=0`, and `TOTK_COOP_TEST_DOME_SENT=1` sends the dome as
  before) and passes when the audit reports both.

The records so far already show both halves of item 5. The first play (dome sent) fails the audit with
long-lived-effect. The second (no Earthwake on the stand-in) fails with attack-effect-missing. The third passes, but
it had no dome, since its horn arrows flew before the rain.

The first plain run (2026-11-18, `build/step4a/fixed`) passed the Earthwake on both stand-ins, the pause hold and the
far leg, with no audit mismatch. It failed on four things:
- Neither sword was thrown (R only raised it), and the Earthwakes came anyway, so the throw is no longer checked.
- B's arrows took the strip's first material, the Silver Lynel Saber Horn. The strip's order is the save's material
  pouch, Farosh's horn at index 26, so the first draw now steps 26 places along it.
- The glow emit found nothing. Those are XLink actions, now set through the AS's own bridge call (`coop_players.c`,
  "The Earthwake's look").
- The checker held a copy's re-picked sword 2 s late. A copy now acts at its first gear look after its owner's
  pick-up message (`coop_enemy_fx.c`, ENM_PICK).

The second runs (2026-11-18, cd1c6023):
- `-Broken` failed the audit on both items, as it must. Only player 1's first grave was flagged:
  - player 2's burst 0.1 s inside the audit's 10 s join grace;
  - A's camp Earthwake was broken off before its burst, in both runs.
- The plain run set the glow actions on both stand-ins; whether they show is for the pictures.
- B's strip reached Farosh's horn, but the arrow capture missed it (first seen 1.53 m off, the reach 1.5 m) and took
  the revival fairy. B's arrow struck 2.5 m off, its field shocked B, and no dome formed.
- The checker's FAILs:
  - The arming of a Bokoblin Junior around owner changes the scripted pauses caused: at A's pause, and again in B's
    material strip. Its first attack after a take-over came on the new copy 0.3 s late. That is not fixed: it was
    there before (play3's check.txt).
  - A life difference while a Dark Bokoblin lost 30 a second. The checker now allows 0.3 of the owner's last second's
    loss.

Then:
- The capture reach is 1.75 m: the dragons' parts attach 1.529 m from the arrow.
- Dm_, Npc_ and Enemy_ actors are never an arrow's material.
- `-Broken` sends the dome within 20 m.
- B shoots farther off and casts after the grace.
- A's camp casting is back on the first run's timing.
- Pictures: several windows of their own step (`runtime/boot.c`).

The third runs (2026-11-18, e6396a82):
- Works:
  - Both Earthwakes and the pause case.
  - The horn was taken as Item_Enemy_213 on every draw.
  - The pictures show the glow: B's stand-in's blue hand glow and its burst pillar in A, and A's stand-in's burst in
    B, with a faint blue before it.
  - `-Broken` flagged all three graves.
- No dome formed in either run, so neither the dome case nor `-Broken`'s long-lived-effect could be judged.
  - The arrows struck 45 m off: the 0.4 s tilt is too shallow.
  - What makes a dome is seen, not read. Both domes seen came where the field shocked a wet enemy: the first play's
    Dark Bokoblin, and the second `-Broken` run's two Bokoblins. A field on the wet ground or on B's own Link (the
    second plain run) made none. The element system makes it (main+0xbbdae8 reads its name); the code that decides
    when was not followed.
  - The enemy must be one the shooter's game runs: a copy takes no element reactions (`coop_elem.c`; research
    players/P2).
  - No timed script makes it certain:
    - At 105 s the enemies stood where the fight left them: one Bokoblin Junior within 3 to 5 m of B in the plain
      run, none within 40 m in `-Broken`.
    - B's own material strip stands B's world, so B hands its enemies to A. That Junior was B's until 107.6 s and
      A's from 108.6 s, before the first shot.
    - The input script cannot aim at a wet enemy of B's.
  - The run now says "NOT JUDGED" for the dome when none formed, and ends with 2 instead of PASS. Decided: the dome is
    left to the tester's replay (Done, above).
- The audit's weather mismatch (16 and 17 s, in both runs) was the trip, not the far rule:
  - In the plain run the travel did not hold: the frame after the put had A back at the camp, 98 m from B. A
    Bokoblin Junior 3 m off was in its Attack clip then; no contact on A's Link was logged, and why the game undid
    the put is not read. The test now puts it again while the game undoes it (`coop_notices.c` travel_keep), and the
    run fails the case if it gives up. The case's own lines had passed: B's "weather back to this game's forecast"
    came from A's one far frame.
  - The host sent the far place's weather (0) from its own camp, both ways. In `-Broken` the last read before the
    travel back was made far away, and it was sent from the camp until the next read. In the plain run the read 3
    ticks after the undone put, made at the camp, still gave 0; the read 30 ticks later gave 3. The guest was set to
    0, then to 3 again, and that fade read 0 for 16 s. A read now counts only when it is made more than 30 ticks after
    a jump of the Link (50 m in a tick), and -1 is sent until then (`coop_players.c` weather_to_send).
  - The audit now applies the runtime's rule: within 300 m the guest must be set to the host's weather, and show it
    once the set has faded (20 s; the guest read the rain 16 to 17 s after its set). The record gains the guest's set
    and when it was made (`wx_forced`, `wx_forced_at`). Both runs' records, with those fields added from their logs,
    then show no weather mismatch. The snapshots left to a fade are counted and printed (16 and 18 here, the
    longest stretch 16 and 17 s), and "Not checked here" names them.
- The checker's equip FAIL is real: B's copy of a Bokoblin Junior ran 4 s (5 s in `-Broken`) without its sword.
  - The pick-up message came. The copy asked for the sword at its first look, inside its own Pickup_R.
  - The slot was still empty a second after that first create. A second create came 2 s later (one create in 2 s),
    and the slot filled 2 to 3 s after it. Whether the first completed late or never is not known.
  - The same thing happened in both runs, to the same enemy and sword. In play2 and play3, creates made later in
    Pickup_R filled the slot within 0.6 s. Why this one does not is not read.
  - The create line now gives the copy's clip, and the look logs when the slot fills or that it is still empty a
    second on (`coop_enemy_copy.c`, eq_watch).
- The checker's one unarmed blow was the stand again. B's material strip stood its world for 2 s. A Junior copy's
  swing begun then armed 1 s after its owner's and struck B's Link. The blow judgement now leaves such a blow out as
  the arming judgement does, and lists it (open risks, "A copy's clip across its game's stand"). That late swing is
  a defect a player sees; only the check stops counting it.
- Not looked into then: in A, each copy of B's horn was set off with "life -1" and "had not gone off 180 ticks after
  it was set off" (read in the fourth runs, below).

The fourth runs (2026-11-18, afb16691):
- The plain run: every case ok, the travel held both ways, and the audit shows no mismatch. The dome was not judged
  (none formed). The checker's one FAIL is the equip.
- `-Broken`: the dome formed 68.4 m from B's Link, past the 20 m the test sends, so there was no long-lived-effect.
  The run now judges that only for a dome within 20 m (`step4a_run.ps1`).
- The equip FAIL, read:
  - In A a copy's Weapon_Sword_168, created in its Pickup_R, filled in 0.27 s. In B the copy's Weapon_Sword_103 was
    still empty a second after each of two creates (in Pickup_R, then in Run 2.1 s later). It filled 4.2 s after the
    first (the checker's record, between two seconds).
  - Not a lying sword: B had none. Its copy's own had been deleted when A's enemy let go of it, 6.6 s before. A's
    dropped sword was never sent (A's audit sent list names no sword then, and B logged no copy of it), and B logged
    no pick delete.
  - Not the name: Sword_103 filled in 0.27 s on A's copy in `-Broken`. Not the clip: the 0.27 s create was in
    Pickup_R too.
  - Seen in every record: each create that stayed empty past a second was on a copy whose calc took the reduced body
    every frame (60 a second, LOD +0xb6 40), and filled only around the second its copy left it (four step 4a
    runs). Each create on a copy in the full body filled within 0.6 s (A's copies, play2, play3).
  - Read in Ghidra: the create (main+0xaf100c) keeps a pool record per kind and marks the kind in flight. The
    equipment user's update (main+0x619fa0) moves it on, and from there, with the holder's state 4, the actor is
    equipped (main+0x4997c0, main+0x4f3834). It is the only code Ghidra's references find that reaches the equip. A
    second create cancels the first's record, so the 2 s retry restarted the wait.
  - Not read: what runs the update's one caller, main+0xb5aa84 (a vtable entry that makes the update on every call),
    and whether the reduced body skips it.
- The fix (`coop_enemy_copy.c`, eq_create_state), not built or run:
  - No second create while this code's first is in flight (up to 10 s).
  - While one is in flight on a copy in the reduced body, the update is made once a frame, as `clip_drive` makes
    AS_update. A second update in a frame moves nothing twice.
- What the next run logs to settle it:
  - The create line gives the kind's bookkeeping before and after: the pending bit, the state, the record's status,
    the copy's state and which body its calc takes.
  - The look gives it again a second on and at the fill (or 10 s on), with the count of updates made.
  - State 1 a second on means not made yet; 2, made and not equipped; 0 or 3 with the slot empty, finished with
    nothing equipped.
  - A pick message that finds nothing here to delete is now logged (`coop_enemy_fx.c`).
- B's horn arrows show no electric field in A. Read:
  - A copy of a fused material is set off by taking its life (`coop_players.c` arrow_copies), which works for a Bomb
    Flower. Farosh's horn has no life component: its pack has no life parameter, and a DeathParam of
    Item_Enemy_ExpandChemical. So taking it sets nothing off. In A all six copies logged "life -1" and "had not gone
    off 180 ticks after", and A logged no field of its own waking, while B's ExpandItemEnemyElectricField fields woke.
  - The fields are not sent ("each game makes its own or none"), so A shows none.
  - Not read: how the owner's game ends the horn (which death or delete, with which cause). The death reasons are an
    enum (LifeDepleted_Electric, Unequiped_ExternalRequest and more, strings from main+0x366f9c2), and the horn's procedure
    table was not found as a file.
  - Not fixed. The owner's game now logs how its arrow's fused material ends ("the fused material of my arrow N ...
    ends here": death or delete, x1, x2, the callers; `coop_life.c` fuse_end_log). The set-off line says when the
    copy has no life. The next run gives the cause to replay on the copy.

The fifth run (2026-11-18, ca42f0f8, plain only):
- The checker passes: no equip difference held. Every case's lines are there, and the dome formed 64.3 m off (not
  sent in the plain run). Two failures:
- The travel's "given up" line was wrong: the travel held.
  - After the put the world stood still for about a second ("this Link is paused ... clock still"), loading the far
    place, and the Link read -28.8 283.8 480.0 all that while. The 30 puts of `travel_keep` ran out in it.
  - Once the world ran again the Link stood at 279.0 1582.0 915.0 ("moved 1536 m in a tick ... Dungeon060") until the
    travel back.
  - `travel_keep` now counts and puts only in ticks where the world clock moved (`coop_notices.c`). The far spot is
    kept.
- The audit's link-gear (93 times from 52.7 s), two defects of ours:
  - A's enemy picked up a Weapon_Sword_168, and its pick message named it by key (its name and where it was first
    seen). In B that key found B's own Link's sword: B deleted it ("this game's Weapon_Sword_168 (object
    1/2333400670) is deleted"), and its gear went to none right after. Why the keys matched is not read (guess: both
    Links carry that sword from the save's one starting spot). The pick now never deletes an actor in a Link's or a
    stand-in's equipment, or one an enemy holds (`coop_enemy_fx.c` held_by_anyone).
  - B's game took up a Sword_168 again within a moment. A's stand-in had been emptied, but its slot still held the old
    sword, which was being let go of, so "nothing to change" skipped the new one (read from the code; A logged no
    "owner's gear slot 0 is Weapon_Sword_168" after the "-"). Once the old one was deleted, the
    stand-in held nothing for the rest of the run. An old item being let go of no longer counts as held
    (`coop_players.c`, the gear follow).
- How B's game ends its horn, from the new lines: every horn, the death request main+0x1953184(horn, 16, 0) from
  main+0x196305c, then the death component's delete 20 ms later.
  - A copy of a fused material with no life is now given that request, kind 16, where one with life has its life
    taken (`coop_players.c` arrow_copies).
  - Only the horn was seen. Another lifeless material may die another way; the owner's game logs it.
  - Risk, as research players/P2 says: A's field is then a real one, and its element effects in A are not made
    inert. Its hits on A's enemy copies are already filtered.
- None of these is built or run.

The sixth run (2026-11-18, 4ca02b84, plain only): **PASS** on every case, the audit with no mismatches and the
checker with no FAIL, no FATAL in either game; the shock dome NOT JUDGED (none formed in B), as decided above.
- The travel held (put at 279.0 1582.0 915.0 and back), and A's stand-in kept B's Weapon_Sword_168.
- A's copies of B's horn arrows went off 10 to 12 ticks after the death request, and A made its own electric field
  (ExpandItemEnemyElectricField woke in A); no life difference held.
- `-Broken` was not run again: its two halves were shown on cd1c6023 (the dome) and afb16691 (all three graves).
- Left for Done: the tester's replay of the camp, with the shock dome among what they try.

The tester's replay (2026-11-18, 95dec742, `build/play4`: the camp save, the layer on with every verb,
`TOTK_COOP_ELEM=1`). The tester: "All looked pretty good". The reports agree: the checker passes (no difference held
two seconds in 909 actor-seconds), the audit finds no mismatches, and no game hit a FATAL. Five Earthwakes (A 3, B 2),
each with its glow set on the other game's stand-in; A shot four Farosh-horn arrows, two shock domes formed in A
(made in each game, not sent; the tester saw none stay up, and no report checks an unsent effect's end), and B's copies of those arrows went off and made their own fields; A paused
13 times.

Not done yet: the tester then added that at a pause "the enemies froze for a moment but recovered after a few
seconds", which neither report showed. A's enemies stood in B until B took them over (read again for item 8, below:
the first reading's causes were wrong):
- A offered them 2.0 s after its world stood, and B took them at once on the offer. B's "player 1 is paused" line,
  1 s into the stand, came from the PAUSED heartbeat, which no take used.
- The Dark Bokoblin was offered 4.3 s into the stand of 29540.1 (PC seconds), because A had taken it on B's offer
  9.9 s before. Not item 7's ragdoll hold: A logged no hold then. The "3.7 s" was another case: a nearness hand-over
  after A ran again.
- On A's shorter pauses nobody took them, and they stood until A ran again.

8. **Enemies frozen in the other game while their owner pauses.** The checker compares a copy with its owner, so an
   owner standing in its menu and its copy standing with it agree.
   - Why they stood, from the play4 logs (A's "this Link is paused" and offer lines against B's takes, stamped by the
     nearest "en: pos:" line). Each cause is marked **seen** (logs), **read** (code) or **guess**:
     - The offer came 2.0 s into a stand: `runs()` stays true for 90 frames after the last graph runner (1.5 s), then
       `notrun_ns` waits half a second. Seen at 29500.38 for a stand from 29498.4, read in `own_pass`.
     - It came up to 10 s later for an enemy this game had taken on an offer, because `no_offer_until_ns` gates the
       offer to everyone too. Seen: the Dark Bokoblin, taken at about 29534.45 and offered at 29544.37; a Guard
       Junior (acb28d27), taken at 29536.17 and offered at 29546.12, 6 s into the stand. Read.
     - Item 7's ragdoll hold is read to add up to 3 s, though a standing world's ragdoll does not move on. Seen in
       the first step 4a run (`build/step4a/fixed`): a Bokoblin Junior at ragdoll state 3 was held for the whole
       2.5 s pause. Not seen in play4, where A logged no hold.
     - A Guard Junior B never ran (on its lookout, 33 m from B's Link) cannot be taken: A's offer was not taken, the
       enemy rested, and A claimed it again. Seen. B's game parks it (guess: its battle LOD manager).
     - B's PAUSED line, 1 s into the stand (`en_world_stands`, 60 frames), drove no take: every take was "its owner
       offered it". Seen.
   - The reports' reach. `check.py` lists each copy that stood (place, turn, command and clock held)
     over 1 s while its owner's game stood, and counts it as a FAIL when:
     - it was within 40 m of its game's Link;
     - that game did not sit in a menu then;
     - that game did not leave the owner's offer of it untaken.
     Results:
     - play4 FAILs on two: a Bokoblin Junior 2.0 s (from 29498.5) and the Dark Bokoblin 4.3 s (from 29540.2), both
       until B took them, as the logs' stand and take times give. It lists the Guard Junior B never ran (3.9 s) and
       two stands where both games sat in a menu.
     - play2 FAILs on two Dark Bokoblin stands of 1.0 and 1.1 s, with no hand-over. play1 and play3 pass the line.
     - `build/step4a/fixed` passes it: B was 77 to 94 m away during A's pause.
     - The stretch is found on samples a quarter second apart, then its ends are followed frame by frame.
     - A FAIL above 1 s, since a stand that hands over at the limit below should leave its copies about 0.8 s (derived
       from the limit and the offer's passage, not seen: nothing is built).
   - The hand-over (not built or run). A game whose world stands offers every enemy it runs to everyone once its
     clock and its Link have stood 0.75 s (`coop_enemy.c STAND_OFFER_MS`, `coop_players.c coop_stood_for_ms`).
     - The offer covers each enemy none of whose graph runners was entered since the stand was first seen. It is
       made with no ragdoll hold and not kept back for 10 s after a take.
     - A game whose own world stands takes nothing offered and makes no paused take, and drops an offer seen then:
       its owner may run the enemy again first, and a withdrawn offer sends nothing (the code review's finding). Both
       games stood within 50 ms of each other at four play4 pauses. Nobody then takes the offer, the enemy rests in
       2 s, and the first game that runs claims it.
     - Not in the pass that applies another game's hit (`pend_dmg`), as the nearness hand-over waits (R34 5b).
     - An enemy nobody takes now rests 2.75 s into a stand rather than 4 s (the net tick's 2 s, as before).
     - The limit, from 48 stands timed in the play1 to play4 logs (paused to runs): 14 were under 0.75 s, 7 from 0.75
       to 1 s, 18 from 1 to 2 s and 9 longer. Under the limit nothing changes owner, and the copies stand as long as
       the stand, under 0.75 s. Over it the copies stand 0.75 s plus the offer's passage. That passage was 0.03 to
       0.07 s from offer to take in play4 and step4a/fixed. So about 0.8 s, inside the checker's 1 s.
     - The churn this costs: 34 of the 48 stands now hand their enemies over. Each hand-over carries the known
       late first attack of a copy whose clip ran through its game's stand (open risks).
   - The lying copy (not built or run). A's own actor becomes a copy in mid-ragdoll and lay on in it once A ran
     again, while B's actor, which took it over, had none: item 7's play2 FAIL.
     - Seen in play2's record: A's copy was in state 3 at 53929.0 and in state 0 at 53930.0. What ended it is not
       read (guess: the action layer, on in that play, running an action of its owner's).
     - Read in Ghidra (facts/enemies.md 8): only an AI node, a reaction module or a request calls the recovery start
       main+0x1bdf2b4. A copy runs none, and the ragdoll's own update ends only state 2 by itself, and state 1 once
       the first body is out of its dynamic mode.
     - So nothing read ends the state 3 a copy had at the switch, and a copy is meant to have no ragdoll of its own:
       it shows its owner's as bones.
     - The fix takes the Recover module's steps on the copy in its next pre-calc, with no get-up clip between
       them. The copy plays its owner's commands from there; no get-up clip is played, as the owner's actor has none
       to send. The steps:
       - the call main+0x1bdf2b4(rag);
       - state 0 written with main+0x1bdc9a0(rag, 0), as the module does when its clip is done;
       - the clear of the animation player's flag G+0x124 bit 5 (what reads it is not read).
       The run on 2db7642d had only the call. Its copy stood in state 1 for 2 to 3 s (seen; the checker's "ragdoll"
       FAIL, A 1 B 0). The update's own 1 to 0 waits on another component's flag (read), so the write is not left
       to it. A switch in state 1, mid get-up, gets the same steps, and state 2 is left to the update, which ends it
       (read).
     - Not posed from the owner's bones: B's actor, a copy until it took over, has no ragdoll, so B sends no pose.
     - It also covers item 7's case: any switch of this game's actor to a copy in state 3, a pause's or a "no longer
       runs it" offer's. So item 7's 3 s hold goes entirely (`coop_enemy.c own_pass`).
     - Guess, the risk: the copy's main body is static (its root written). The recovery gives the follow target back
       to the character controller on such a body. Nothing like it has been run, and a partial start on such a body
       threw the drawn model (facts/enemies.md 8).
   - The scripted run's pause (`step4a_run.ps1`, `step4a_a.txt` 40 s, 2.5 s) now wants these lines:
     - A's "offered (this game's world stands)", a "became a copy ... ragdoll state 3" and its "its recovery started"
       line, after the camp Earthwake and before the travel;
     - B's takes on the offer.
     It also prints the checker's freeze lines.
     - B runs into the camp for 10 s from its 25 s, after watching A's Earthwake, and back at its 40 s.
     - Reckoned from the last plain run's record, 6 s would have left B 41 to 46 m from the fallen enemies, past the
       checker's 40 m. 10 s puts B about 24 m from the Dark Bokoblin (guess, not run).
     - Where B stands at 104 s is not known: A's own run back in that record curved 45 m off its way in. The arrow
       case's lines do not depend on the spot.
     - The checker's "ragdoll" line must show no difference held at the pause.
   - The scripted run on 2db7642d (2026-11-18, `build/step4a/fixed`): no FATAL, no audit mismatch. A offered all six
     of its enemies "(this game's world stands)" and B took all six. Its four failures:
     - The ragdoll: A's copy of the knocked-down Junior was in state 1 for 2 s after its recovery started (its line
       is in A's log: "ragdoll state now 1"). Fixed above: state 0 is now written too.
     - The arming of a Junior copy in B, 18 % of its armed frames without its owner. All of them were in the second
       A stood in the far place's load (32127.6):
       - A's clip held at 26.5, and B took no state of it from 32128.9;
       - B's copy played its own clip on to 31.1 and armed twice (seen).
       The arming check now leaves out a copy's frames while its owner's game stood, and says how many. A copy
       that plays on while its owner's states have stopped is a follow-up, not item 8's.
     - Two lookout Guard Juniors listed (not counted) standing 5 to 6 s in B, 42 to 43 m from B's Link. Seen:
       - each owner's battle LOD manager parked them: command WaitBattleLODMgr_Wait at a held clock, in A from its
         take at 32037, 5 s before the pause, and in B again after B took them back;
       - both games showed the same parked pose. It is the game's own parking, not the pause.
       The freeze line now takes a stretch only when it begins in a stand of the owner's game. Re-checked on the old
       records: play4 and play2 as before, play1 and play3 pass, and this run lists none.
     - The travel gave up after 30 puts while the far place's load ran, though the put held 2 s later (A's next
       line has the Link at 279.0 1580.1 915.0). `travel_keep` (`coop_notices.c`) now waits for the Link at the
       place, putting again at most once a second, and gives up 10 s after the put.
   - Done when the scripted pause shows the copies taken within the limit, and the checker's line passes. play4 shows
     the line reports a longer stand.
   - The scripted run on 37bb75ef (2026-11-18, with the travel notice fix merged): **PASS** on every case, the audit
     with no mismatches, the checker with no FAIL and "copies standing while their owner's game stood: none over
     1 s", no FATAL; the shock dome NOT JUDGED (none formed). A's knocked-down Junior, a copy at the hand-over, logged
     "its recovery started and ended ..., ragdoll state now 0", and no ragdoll difference held. The travel held both
     ways (0.6 and 0.5 s after the put), and B showed "A travelled to Ukouh Shrine" (its travel point) with no
     "has entered". Item 8 is done.
   - Found in it: B's arrow fuse capture took a Farosh horn's ExpandItemEnemyElectricField and
     ExpandFruitElectricWaterField, woken by the next nocked arrow, for that arrow's material. The capture now
     refuses every shot effect name (`coop_players.c` arrow_track_fn, shot_effect_name); built, not run.
   - Left for step 4a's Done: the tester's next replay of the camp, with a pause among what they try.
9. **After a take-over, the new owner's enemies slide with their animation stuck.** The tester's replay on 51cfc486
   (2026-11-18, `build/play5`): at a pause "they still stop for a moment, and they get stuck in their animations and
   slide around for a few seconds"; everything else looked good. The hand-over itself is in time: each pausing game
   offered its enemies about 0.6 s after its world stood and the other took them (both logs, 33799 to 33824). What
   is wrong comes after the take, in the game that now owns them, and shows alike in both games, so the checker's
   copy-against-owner compare cannot see it. Each finding is marked **seen** (records, logs), **read** (code) or
   **guess**:
   - What the tester saw, seen in play5's per-frame record: A paused at 33810.0. B's copies stood with A's clips
     until B took them about 0.6 s later (item 8's limit, not this fault). Then three Bokoblins B now ran moved at
     7.6 to 7.8 m/s for 2.1 to 2.9 s with their Run clip's clock standing (the Junior 8e74ea9e at 53.58 from 33810.1
     to 33813.5). Each played normally, 30 units a second, from the first other command its AI asked. A's take at
     33824.7 did the same for 0.4 s, until the next command.
   - The cause: the rate `slots_apply` leaves in the slot (S+0xd0).
     - Read: while the owner's clip stands, a copy ahead of it has its rate cut, to 0 when it is half a unit ahead,
       and the rate stays in the slot. Nothing at the take puts it back. Only a play that takes writes S+0xd0
       (facts/enemies.md 5.1), and a play of the command the slot already has, asked with ignore_same, does nothing.
     - Guess: that the AI's run node asks Run with ignore_same. Seen: its Run did not restart.
     - Seen: in the second before the take, those three logged 53 states, 0 frames held and 18 to 20 rates bent. The
       fourth, 5cb495b6, had 6 frames held, and the held path puts the stated rate back first. It ran on at 30 units
       a second after the same take.
     - Ruled out:
       - `clip_drive`: seen, all were in the full body with none of our AS_update calls;
       - the held clock's no-advance flag: read and measured to last one update (facts/enemies.md 5.2);
       - the brain hold: read, it turns away verbs, not plays;
       - the dynamic body: read, it is what lets the AI move it.
   - The fix (`coop_enemy_copy.c` slots_release, not built or run): before its first calc as this game's own, each
     slot that still plays the command `slots_apply` last stated gets that command's stated rate. A slot at exactly 0
     under another command, or whose owner stated 0, gets 1.0, the rate the game's modules play at. It also undoes the 10 % catch-up bend,
     which a nearness hand-over left the same way. Each rate put back is logged ("thinks again: slot N (Run at clock
     ...) plays at rate 1.00 again (its owner's), it was 0.00"). `TOTK_COOP_EN_TEST_SKIP=a` leaves it out.
   - The reports' reach (`check.py` stuck_clips): an enemy whose slot-0 command and clock are held over 1 s while it
     moves over 0.5 m/s, in the game that runs it, from the logged moment of a take-over on. It is a FAIL unless the
     enemy is in a ragdoll state or not alive. It prints how many take-overs of a moving enemy it judged.
     - Its risk, a guess, not seen in play1 to play5: an enemy whose own clip stands at its end while its body is
       moved (carried, launched without a ragdoll, a rider on a moving horse) would be counted too.
     - play5: FAIL on the three, "2.1 to 2.9 s from 33810.7 at 7.6 to 7.8 m/s, Run held ...; 0.1 s after B took it
       over" (A's 0.4 s is under the limit).
     - `build/step4a/fixed`, the run on 37bb75ef that passed item 8: FAIL on three in B after the scripted pause's
       take, 1.4 to 5.6 s.
     - play3: FAIL on one (B, 1.8 s at 2031.3). So it was there before item 8. play1, play2 and play4 list none.
     - `build/step4a/broken`: four, one of them 9.4 s. That record's logs have no `en: pos:` lines, so its take
       moments are not known.
   - The scripted run (`step4a_run.ps1`) already makes the case: B runs into the camp before A's pause, so what B
     takes is chasing it. The run prints the checker's stuck lines, the count of moving take-overs judged and B's
     rates put back. A run with no moving take-over says NOT JUDGED and ends with 2.
   - play5's other FAILs were the reports judging a game whose world stood. Neither is the runtime's.
     - The missing Bokoblins. Seen: from 33862 B sat in its menu, then a load (33870) for a travel to Dungeon124's
       travel point 590 m off. B logged "this game is in a load: its copies are let go and its enemies offered", its
       actors read state 11 at 33870 and none at 33871. Its Link's place read the camp until 33874. `check.py` now
       leaves out a missing actor in a second its game sat in a load, or in the menu stand the load began, and
       prints the count (28 actor-seconds in play5).
     - The time of day. Seen: the 46 snapshots are B's 36 s and 12 s in its menus and the seconds just after.
       `follow_host_time` sets nothing while this game's clock stands (read: sets all through a load hung it, a play
       session, 2026-11-06). The set came at B's first second out each time: 27234 to 29406, and 29415 to 30202 (B's
       log). The jumps are the host's time that ran on meanwhile. `sync_audit.py` now leaves out the guest's stands
       and 5 s after, as it did the host's, and prints the count. play5's audit then has no mismatch; play1 to play4
       are unchanged.
   - What the lead's run must show (`step4a_run.ps1` on this build):
     - B logs "plays at rate ... again ..., it was 0.00" at the pause's take;
     - the checker lists no stuck clip, with at least one take-over of a moving enemy judged;
     - every other case as on 37bb75ef.
     Then the tester's replay, with a pause while the enemies chase.
   - The scripted run on 65990235 (2026-11-18): **PASS** on every case, both reports, no FATAL; the dome NOT JUDGED.
     B put slot rates back 18 times at its take-overs, the checker judged 16 take-overs of a moving enemy and found
     no clip standing while its enemy moved; one copy stood 1.3 s in A, 51 m from A's Link (listed, not counted).
     Item 9 is done in the scripted run; the tester's replay is left for step 4a's Done.

The tester's replay on 997a6dc4 (2026-11-18, `build/play6`): "Works perfect", with a pause while the enemies chased.
The checker found no clip standing while its enemy moved (4 moving take-overs judged of 11 logged) and counted no
copy standing at a pause; no FATAL. **Step 4a is done, and with it step 4**: the scripted run passes, and the tester
saw nothing the reports do not list. What the reports did list, none of it seen by the tester, left as follow-ups:
- check.txt, 7 "unpaired ... B only" for 3 s from 35803, and audit.txt "player 1's Link is not shown in player 2's
  game" 3 times from 24.6 s: both in B's arrival after its fast travel to Jiosin Shrine, 767 m off (B: "this game is
  in a load" at 35802.5). Guess: the reports judge the first seconds after a load, as they no longer do during one.
- check.txt "dead Enemy_Bokoblin_Junior p5cb495b6422fa7c4: 21 s from 35875: A death 0x8303, B death 0x8307": one
  game logged "its death was stated", the other "its death began in this game". Which bit 0x4 is, and whether both
  games took its death as their own, is not read.

### 5. Take out what the actions replace

The step begins by turning the layer on by default for the Bokoblin family, since step 4 showed it in play.

The hand-made replays of B.17 to B.36 (effects by key, the arm replay, held effects, and the rest) are removed for
families whose copies run their actions, each only where the checker shows the action does the same.

Done when: those replays are gone for the Bokoblin family and the checker's list is no longer than before.

The replays' inventory, read from `main` at 999bb562 (research `enemy/S5-replay-inventory.md`, 2026-11-18): for the
camp's Bokoblins almost every replay of B.17 to B.36 is either the only carrier of what it carries (the layer does
not do it, by design or because its node sits in a brain or actionseq graph a copy never runs) or never fires (no
node of that kind in their graphs). Neither kind can pass "the checker shows the action does the same": the first
does not, the second has nothing to show. So step 5 gates off the never-firing ones, each with a line that says when
it would have fired, and leaves the only carriers. The order and what is done:

0. **The attack layer and hit-receive bytes (B.35b) written while a copy runs an action.** `en_copy_precalc` left
   `en_arm_precalc` out whole while the copy ran an action, held bytes and all. A Bokoblin's layer node
   (`OneShotSensorHitRequestChangeAtLayer`) is only in `Enemycommon.brain.confusionbattle` [read: R19's node table,
   every F01 and F10 row], a brain graph a copy never runs, so a confused Bokoblin's copy kept its own layer
   [guess: that this node is what writes SensorHit +0x23, by its name]. Now the two bytes are written whatever the
   copy runs, and only the node-armed queue waits for the action (`coop_enemy_arm.c en_arm_precalc`'s `queue`).
   `TOTK_COOP_EN_TEST_SKIP=l` puts back the old way. No check sees it: `check.jsonl` has neither byte, and no camp
   run had a confused enemy (no "attack layer" or "hit-receive" line in play1 to play6 or the step 4a runs [read]).
   The lead's run must still show none of those lines; one is a moment the copy's byte differed from its owner's,
   to be read. A check would need SensorHit +0x23 and bit 0 of +0x26 in the once-a-second actor line.
1. **The layer on by default for the Bokoblins the camp proved** (`coop_enemy_act.c act_mode`, `act_default`). The
   lead named F01 and F10 (research R3's families; no other Bokoblin family was a judged copy in the camp runs, though
   a Middle and a Stalkoblin were near in some), with the rule
   that a form the camp never played stays off. Played means a copy the checker judged: role "c" in `check.jsonl` of
   play1 to play6 and the step 4a runs [read] has only `Enemy_Bokoblin_Junior`, `Enemy_Bokoblin_Guard_Junior` and
   `Enemy_Bokoblin_Dark`. So those three, exact names, every verb. Off, though in F01 or F10: Guard_Junior_Cliff (its
   owner told two actions in the plays [read: the told lines], never a copy within 120 m of a Link), Ambush,
   Golem_Fort, TreeHouseTop, NoSleep_Junior, Sniper_Junior, Armor_Junior, Senior, Armor_Dark and Armor_Senior (in no
   play). They run the same graphs [read: q1_families.tsv], so likely the same, but not seen; each is one name in
   `act_default` once a run judges it. Unset, the layer tells those three every verb and nothing of any other enemy;
   `TOTK_COOP_EN_ACT=0` is off; `=1` is on for every enemy, as the step 2 to 4 runs had it, and without
   `TOTK_COOP_EN_ACT_VERBS` it still tells the three every verb (others the old 131, 145, 108). Every game of a
   session must have the same setting. `play_two.ps1` never set the layer (the plays were started with it set), and
   `step4a_run.ps1` no longer sets it; its `-AllFamilies` sets `TOTK_COOP_EN_ACT=1` and `_VERBS=all` as before.
   - So the lead's run differs from the step 4a runs it is compared with: those ran actions on every enemy, the camp's
     Zonau robots and any Middle or Stalkoblin among them; this one on the three names only. The check that would
     show a difference is the whole checker: the "missing", "command", "armed" and "blow" lines of the three names.
   - The run must show, in both logs, "the first action of a Enemy_Bokoblin_..." for the three names it meets and for
     no other name (`step4a_run.ps1` checks both).
   - It must run at the default: no `TOTK_COOP_EN_ACT*` in the shell that starts it, and no `coop_en_act` in a
     `totk.ini` of its build folders (none in build/v143, v143b or the camp profile on 2026-11-18 [read]).
   - Other scripts on the camp save now run with the layer on for the three names where they ran with it off:
     `en_bench.ps1`, `run_pair.ps1`, `run_session.ps1`, `play_two.ps1` and the cases that use them. Their earlier
     results were made with it off; none was changed or run here.
2. **Removal 1: the node-armed attack queue (B.35a) for the three names** (`coop_enemy_act.c en_act_replaces`, letter
   `a`; `coop_enemy_arm.c en_arm_precalc` with queue -1). It was already left out while a copy ran an action; now
   always for those copies. F01 and F10 have no arm node [read: R3's q3_attack_arming_per_enemy.tsv, 0 instances, route
   AS_only, and R19's node table, shared modules included]; no "graph arms an attack" line in play1 to play6 or the
   step 4a runs [read], and their copies armed by their clips 99 to 100 % (play1, play2). So the gate changes nothing
   that was seen [guess: for every fight, from the graphs]. Each stated request it drops is logged ("arm: step 5: ...
   not made here"); `TOTK_COOP_EN_KEEP=a` puts the queue back.
   - The check that would show a difference: `check.py` "armed" (the owner's armed moments the copy had within 50 ms,
     95 %; the copy's armed frames without the owner). The lead's run must show it at the step 4a run's level, and no
     "step 5: ... not made here" line in either log (`step4a_run.ps1` fails on one: a dropped request is a moment the
     gate was wrong).
3. **Removal 2: the effects by key (B.17a) and the held effects (B.23a) for the three names** (letter `f`;
   `coop_enemy_fx.c en_fx_precalc` lets go of the stated emits of such a copy, logging each). The swift-attack bit
   (B.31), the magic weather (B.17b) and the pick-up (B.17c) share the file and stay: each is the only carrier. F01
   and F10 have no `OneShotXLinkSearchAndEmit` or `ExecuteXLinkSearchAndEmitAndFade` node [read: R19's node table,
   every F01 and F10 row, shared modules included]; no "fx:" line in play1 to play6 or the two step 4a runs, and every
   `check.txt` says "0 effects and sounds by key" [read]. So, as for item 2, the gate changes nothing that was seen,
   and a "fx: step 5: ... not made here" line fails the lead's run. `TOTK_COOP_EN_KEEP=f` puts them back.
   - Kept off rather than kept on, though no check can show the action does the same: there is nothing for it to do,
     and the dropped-emit line is the check that the gate changed nothing in a run. Not to be read as "the layer
     makes these effects": for these names nothing makes any.
   - The check that would show a difference is `check.py` "effects" (the owner's emits by key found in the copy's
     game, 95 %; extra under 5 %), and it has never judged anything: no run has recorded an "x" or "s" event (R35).
     Proving the record needs a run where an enemy emits by key near both Links and both games record it: a Yiga's
     `Sign` (B.41 measured its held emit with the layer on: `TOTK_COOP_EN_ACT_FAMILY=Enemy_Yiga`, verb 108), or a
     Stalkoblin's smash (F20, a heavy interrupt, so B.17's replay alone shows it). Then, for held ones, a stop event
     per user (main+0x6e34e8), which the record lacks. That proves the record, not this removal: for F01 and F10 no
     run can show an emit by key.
4. **Not done here, each with what it needs.**
   - Removal 3, a slot's shown byte (B.34): done in the second round, item 6.
   - Removal 4, the draw and put-away replay (B.11): done in the second round, item 7. The "equip" check named here
     does not judge it (item 5).
   - Kept for the three names, each the only carrier [read: the inventory]: the pick-up (B.17c), the ragdoll refusal
     (B.18), the brain hold (B.21), one target at a time (B.22), the ambient veto (B.23b), the swift bit (B.31), the
     model's looks (B.33), the held attack bytes (B.35b, item 0) and the Shooter sleep (B.36).
   - play3's one FAIL, which the inventory counted in "no longer than before": answered since, `check.py`'s "armed"
     leaves out a copy's frames while its owner's game stood (step 4a; the step 4a run's check.txt lists 241 owner
     frames left out).

What the lead's run (`tools/coop/step4a_run.ps1`, the camp save, the built branch) must show for step 5's Done:
- PASS on every step 4a case, and the checker's list no longer than the step 4a run on 997a6dc4 (`build/step4a/fixed`:
  no difference held two seconds, PASS) for the three names, with "armed" at its level. That run had the layer on for
  every enemy, this one for the three names only: a difference of a Zonau robot or of a Middle or Stalkoblin is one
  of the replays it now runs on, not of step 5's removals.
- In both games "the first action of a" one of the three names, and of no other enemy.
- No "arm: step 5:" or "fx: step 5:" line, and no "attack layer" or "hit-receive" line (item 0: one is a copy whose
  byte differed from its owner's, to be read).
- "B's layer told actions" needs B to have run a camp Bokoblin, as every step 4a run did [read: role "o" in B's
  check.jsonl]; if not, that case says MISSING and the run is not judged on it.

The lead's run on cc258c5c (2026-11-18, no `TOTK_COOP_EN_ACT*` set, `build/step4a/fixed`; the baseline kept as
`build/step4a/fixed-997a6dc4`): **PASS** on every step 4a case, both reports, no FATAL; the dome NOT JUDGED.
- Both games' layer told actions of Enemy_Bokoblin_Dark, Guard_Junior and Junior, and of no other enemy.
- "Replays step 5 leaves out that had something to make: 0"; "copies given their owner's attack layer or hit-receive
  bit: 0".
- The checker's list as the baseline's: no difference held two seconds in either; "armed" 100 % on every judged
  copy (6 here, 7 there); copies' error p95 0.10 to 0.11 m here, 0.09 to 0.10 m there.
- 8 moving take-overs judged with no clip standing; no copy standing at the pause.
So items 0 to 3 of this first round are in; removals 3 (B.34) and 4 (B.11) are next, as written above.

The second round (2026-11-18, on c5a751b5):

5. **A check for what a slot shows.** The draw writes the slot's visible byte 1 and the put-away 0; the state byte
   that the draw replay and the "equip" check read (+0x4620 + slot) holds only for a moment and read 0 in all but
   three of 27,618 held slot-seconds of the camp records (facts/enemies.md 10.1) [read]. So "equip" judges the held
   thing, never drawn or put away, and removal 4 needs another check.
   - The record: each second's actor line has "sh", per equipment slot the visible byte (+0x570 + slot * 0x100 +
     0xf4): 1 shown, 0 hidden, -1 nothing held (`coop_enemy_copy.c en_read_equip`, `coop_check.c`).
   - The check: `check.py` "shown", a slot holding the same thing in both games whose byte differs, held two seconds
     as the other kinds; older records have no "sh" and are not judged. Tried on play6's records with an "sh" added:
     the same eight lines as `main`'s checker with nothing planted, and with B's slot 0 of one Junior hidden for 5 s,
     one more, "shown ... 5 s ... A shown B hidden" [measured, on the recorded files].
   - It is a new kind, so "no longer than before" counts it from the lead's next run on. With the replays as they are
     it should list nothing [guess: the B.34 replay corrects any difference every frame and never had to in the camp
     runs, below].
6. **Removal 3: a slot's shown byte (B.34) for the three names** (`en_act_replaces(actor, 's')` in `en_copy_precalc`'s
   B.34 block; `TOTK_COOP_EN_KEEP=s` puts it back).
   - Not inert by the graphs alone. F01 and F10 have no `EquipmentUserRequestSetVisible` or
     `RequestAllEquipmentVisible` node [read: R19's node table], but the draw and put-away write the same byte, and a
     copy runs its owner's Drawn and Sheathed (item 7). The replay was the backstop for a copy that missed one.
   - It never had to act. It compares every frame, and in play1 to play6 and the step 4a runs it never wrote (no
     "shows/hides what its slot" line [read]): each copy's byte equalled its owner's stated one whenever it looked,
     with Drawn and Sheathed told. Whether the owners' bytes ever changed in those runs is not in their records ("sh"
     is new).
   - With the gate, each write it would have made is logged ("equip: step 5: the copy ...'s slot k is shown, its
     owner's hidden: not written"), and `step4a_run.ps1` fails on one. `check.py` "shown" (item 5) is the check that
     shows a difference.
7. **Removal 4: the draw and put-away replay (B.11) for the three names** (`en_act_replaces(actor, 'd')` in
   `en_copy_precalc`'s draw block; `TOTK_COOP_EN_KEEP=d` puts it back). The real test of step 5's rule, and the
   premise it was set on was wrong: `check.py` "equip" does not judge drawing, since the state byte it reads holds
   only for a moment (item 5). So it rests on the code, a weak sighting, and the new "shown" check.
   - The code [read]. A Bokoblin's Drawn and Sheathed actions hold `OneShotEquipmentUserRequestChangeState`
     (`Bokoblin.action.drawn.module`, `sheathed.module`; its EquipmentState an immediate 1 or 2: R19's node table;
     which module has which value is [guess, by their names]). Its calc (main+0x252605c) calls main+0x4f59ec(equipment
     user, slot, state) and skips state 0 (Ghidra, the call at main+0x25260a8). `en_act_refuse` refuses that function
     on a copy for mode 0 only. The deny table does not hold the class. The owner tells Drawn (verb 57) and Sheathed
     (58): every verb is on for the three names.
   - Seen, weakly. "A copy in verb 57 ticks a node of class vtable main+0x37e6ea0" (that class) in ten of the camp
     games' logs (play1 A and B, play2 A, play4 A and B, play6 A and B, step4a/fixed B, step4a/broken A,
     step4a/fixed-997a6dc4 A), and in verb 58 in one (step4a/fixed-997a6dc4 B) [read]. That line is logged once per class per game, so it shows the node
     was ticked on a copy, not how often or that its call was made. One copy's record read state 2 (play2 B, a Dark
     Bokoblin's Weapon_Sword_109) and one read 4 (play1 B, a Guard Junior's pipe) for a second [read]. The replay
     never logged a call in any of build's logs, so something on the copy wrote them, its action [guess: the only
     code on a copy that calls the draw].
   - Not evidence. "The replay never acted" says little: it acts only on a stated 2 or 4, which the transient byte
     almost never gives, whether or not the copy drew.
   - With the gate, each call it would have made is logged ("equip: step 5: the copy ...'s slot k is not drawn as its
     owner's ...: not made"), and `step4a_run.ps1` fails on one. `check.py` "shown" is the check that shows a
     difference, since the draw shows the slot's thing and the put-away hides it. The B.34 replay (item 6) is off for
     the three names too, so no replay hides what the copy's action failed to draw.
   - The lead's run must show no "shown" line and no "equip: step 5:" line. One is a copy whose own action did not
     draw or put away as its owner did. If so, set `TOTK_COOP_EN_KEEP=s` (the visible byte back) or `=sd`, and keep
     the gates off until it is read.

The lead's run on 16a6b0b6 passed, but every "sh" in it read 1 or -1: no draw or put-away came near both Links, so
items 6 and 7 were not exercised. The third round (2026-11-18, on b6d07b32):

8. **A case that draws and puts away, and a check that sees it.**
   - **What makes a camp Bokoblin draw [read: the told lines].** In play1 to play6 and the step 4a runs every Drawn (57)
     and Sheathed (58) came from a Guard Junior (36 told lines). It is always Discover (51), then Drawn, UseTool
     (60), Sheathed, and that triple again while the alarm goes on (play1 A: one lookout drew six times). That is the
     lookout's alarm, with the horn it holds in slot 5 (`BokoblinPipe`). R19's node table gives the ChangeState node's slot as
     an immediate 5 in these graphs. No other cause (losing the target, a long idle, a weapon thrown and picked up) told
     a Drawn or Sheathed in those runs.
   - **"sh" cannot see it [read: the 16a6b0b6 run's records].** The horn reads shown (1) at rest, in every second of
     both games' records, for every lookout in every role. The draw sets it to 1, so a draw changes nothing. Whether the
     put-away hides it depends on a flag the decompile tests (+0x2d2 of an object the put-away walks to) [not read]. A
     horn shown at rest says it does not, so "a 0 then a 1" would likely never come [guess].
   - **So the record has the calls as events.** The hook of main+0x4f59ec, already in `COOP_HOOKED_EN`, adds "d" (a draw)
     or "p" (a put-away) to the record, keyed by the slot, with "src": `act` under a copy's own action, `sync` from the
     B.11 replay, empty otherwise (`coop_check.c coop_check_equip`, `coop_enemy_hooks.c`). Only the runtime is rebuilt:
     the hook list does not change.
     - `check.py` judges them as it judges effects: each draw or put-away by an owner, while the other game shows the
       enemy within 40 m, must come in the copy's game (same slot, 0.3 s before to 0.8 s after), 95 %; the copy's
       extras under 5 %.
     - The effects judgement now counts a copy's extra only within 40 m too. Before, one farther off would have been a
       false FAIL; no record had an effect by key to show it.
     - Tried on the 16a6b0b6 run's records: unchanged with nothing planted (PASS). With a draw and a put-away of one
       Junior's slot 5 planted in A and only the draw in B: "missing ['p5']", a FAIL. With both in B: PASS.
       [measured, on the recorded files]
   - **The case** (`step4a_run.ps1`): MISSING, so not a pass, unless the checker judged at least one draw and one
     put-away by an owner near the other game's Link. A copy that missed one is the checker's FAIL.
     - **Not certain, and no script change here makes it so.** A copy ticked the horn's node in each step 4a run kept
       from before 16a6b0b6 (on 997a6dc4, its -Broken run, on cc258c5c) and in none on 16a6b0b6 [read: the "ticks a node
       of class vtable main+0x37e6ea0" line]. That line does not say whether a Link was within 40 m.
     - The lookouts' discovery depends on where B's Link runs and when, which the scripts' timed stick input does not
       fix. A run that fails only on this case says the case was not exercised, not that the sync is wrong.
     - What would make it certain [guess, not read]: a test setting that puts B's Link in a lookout's view, unseen, at a
       set second (as `TOTK_COOP_TEST_TRAVEL` puts A's), with the lookout's place read from the camp's records.
   - **Outside the three names this check judges the B.11 replay, and may fail.** That replay acts only on the state
     byte, which holds only for a moment (item 5). An enemy of another family that draws near both Links would likely
     show "missing". That is the replay's gap from before step 5, not a removal's [guess: no such draw in the records].

The lead's run on 6e5090bc (2026-11-18) passed but for item 8's case: 0 draws, 0 put-aways near both Links. The fourth
round:

9. **The lookout's alarm, made to happen.**
   - **A test setting:** `TOTK_COOP_TEST_PUT=<s>,x,y,z` (`coop_notices.c travel_test`). At that world second this
     Link is put there and held, as a travel's put is (`travel_put`, `travel_keep`). It is not told as a travel: a put
     under 250 m is none (`TRAVEL_JUMP_M`).
   - **The lookout and the spots [read: the camp records].**
     - Lookout: `p50c9d02e88bf9988`, a Guard Junior on its tower at -89.0 134.1 502.4, facing +x (yaw 102 degrees).
       It stands there in every camp record.
     - Spots: where play6's guest ran past it, -69.0 128.9 497.7 and -73.1 129.2 486.7, 20.5 m and 22 m in front, 1 and
       33 degrees off its facing. Each Link is put 0.7 m above that ground.
     - In play6 this lookout told Drawn with the guest about 40 m off and 67 degrees aside [read: play6 B's told line
       against its record], so 20 m dead ahead is inside what it sees. Its sight range and angle are not read
       (facts/enemies.md 6.3 has the test, not its numbers).
     - The other two lookouts face where no Link has stood (pacb28 +z, pc965 away from the camp).
   - **The schedule** (`step4a_run.ps1`):
     - A is put at its 155 s, 10 s after its travel back (145 s), so the camp is loaded again in A. B is put at its
       152 s, some 3 to 6 s of A's later. B's script ends at 120 s and A's at 59 s, so neither Link moves after.
     - Both Links stand 12 m apart, each within 40 m of the lookout, so both games' records judge it. Neither is 6 m
       nearer, so no hand-over by nearness is due.
     - The camp is calm by then in the 16a6b0b6 run (its enemies eating and looking up at 165 to 171 s) [read].
     - `-Seconds` is 215 now, which gives some 182 world seconds, for the alarm's some 10 s after the puts.
   - **The proof** (`step4a_run.ps1`):
     - The lookout's every told line is logged in both games (`TOTK_COOP_EN_LOG_KEY=50c9d02e88bf9988`), past the
       told line's cap.
     - The case is MISSING unless both puts are logged and held, and one game logged, after its put, that lookout's
       Discover (51), Drawn (57), UseTool (60) and Sheathed (58) in that order.
     - Item 8's case and the checker then need the draw and put-away found in the other game.
     - Tried on recorded logs, with a put line set at their top: play1's logs pass it (A ran that alarm). The 16a6b0b6
       run's logs give MISSING, with the verbs each game told of the lookout listed [measured].
   - **Not certain still, though likely.**
     - [guess] The lookout may already be in battle at 155 s and not discover again. In the 16a6b0b6 run it played
       LookUp at the end.
     - Both Links stand among the camp's enemies for the last 15 to 25 s, and may take blows.
     - A put may also land in the ground: the y is the record's, with 0.7 m above it.
     - If the case is MISSING, the listed verbs say which.

The lead's run on 16a6b0b6 (2026-11-18, the defaults): **PASS** on every step 4a case, both reports, no FATAL; the
dome NOT JUDGED. No "shown" line, no "equip: step 5:" line, 0 left-out replays with something to make, 12 moving
take-overs judged with no clip standing. But it did not exercise items 6 and 7: every slot in both records' "sh" is
1 (shown) or -1 (nothing held), never 0. No enemy put a weapon away or drew one in it, so the gates had nothing to
leave out. Step 5's rule for B.11 and B.34 is not yet shown by a run; it wants a case where a camp Bokoblin
sheathes and draws (verbs 57 and 58, seen ticking in 11 camp logs) while a Link is near both games.

The lead's run on 495111c5 (2026-11-18, the defaults, both Links put before lookout p50c9d02e88bf9988): **PASS** on
every step 4a case, both reports, no FATAL; the dome NOT JUDGED. The lookout's alarm ran in A (Discover, Drawn,
UseTool, Sheathed); its owner drew and put away near the other game's Link and B's copy did both ("1 draws (1 made
in the copy's game), 1 put-aways (1)"), every draw and put-away in B's record made by the copy's own action
(`"src":"act"`, 4 of 4), none by a replay. **Step 5 is done for the three Bokoblin names**: the replays its rule could
take out (B.35a, B.17a/B.23a, B.34, B.11) are gated off with a switch each to put them back, the checker's list is
no longer than the 997a6dc4 baseline's, and the replays that still carry something the layer does not (the
inventory's list above) stay.

### 6. Widen family by family

Each family: every verb on, a scripted run with the checker, the facts its actions read that a copy lacks (as the
controller state was for a Chuchu) found from where its actions stall, fixed, run again. Then its replays come out.

The order (the lead, 2026-11-18): first the rest of the Bokoblin line, then the Boss (F11, F56), then the Stalkoblin
(F20, F35).

#### 6.1 The rest of the Bokoblin line (2026-11-18, on 6bbd1988)

The names: F05 whole (`Enemy_Bokoblin_Middle`, `Guard_Middle` and its Cliff, Ambush and TreeHouseTop forms,
`Armor_Middle`), and the F01 and F10 forms no run has judged (`Guard_Junior_Cliff`, `Guard_Junior_Ambush`,
`Armor_Junior`, `Senior`, `Armor_Senior`, `Armor_Dark`).

1. **What their graphs have beyond F01 and F10: nothing** [read: the AI graphs of the extracted RomFS, through research
   R19's census and its AINB reader, 2026-11-18].
   - Every name of F05 has F01's 390 graph files but one: its Main root is `BokoblinMiddle.action.root` (in its own
     pack) for `Bokoblin.action.root`. The two roots have the same 145 commands, and under each the same nodes, node
     for node, inputs included. The one difference the reader shows is a self-reference by file name in Walk's
     inputs. Brain, utility, interrupt sequence, move control and every module they call are the same files.
   - `Senior`, `Armor_Senior` and `Armor_Dark` have exactly `Enemy_Bokoblin_Dark`'s graph set (`BokoblinSenior.action.root`,
     `hornattacksenior`, which calls `hornattackdefault`). Dark is one of step 5's names.
   - `Guard_Junior_Cliff`, `_Ambush` and `Armor_Junior` have exactly `Enemy_Bokoblin_Junior`'s set.
   - By content, not only by name: each of the line's 15 packs carries 11 to 13 AI files of its own, none at a path of
     AI.Global's, and every such path has one content in every pack that carries it (hashed, 2026-11-18). So the
     modules the names share are the same bytes.
   - So no node class of theirs is new to the deny table or to `en_act_refuse`, and no new interrupt, held effect or
     arm node comes with them. R19's tables say the same for F05 (no emit by key, no held emit, no arm node).
   - What differs is per actor and per placement: parameters, the animation set, what is held (a helmet in slot 7 for
     the Armor forms, a bow and a horn for the Guards), the Role (1 a lookout, 2 a stationary one), and the level
     sensor (below).
2. **The layer on for them under a setting, no code needed.** `TOTK_COOP_EN_ACT_FAMILY` (name prefixes) with
   `TOTK_COOP_EN_ACT_VERBS=all` already does it, in both games: a name it lets in that is not one of `act_default`'s
   keeps every replay of the mod's (`en_act_replaces`). The default does not change. The first-action line now says
   which setting let the name in and whether its replays are kept ("its replays kept", or for step 5's three "the
   replays step 5 took out stay out"). The run's prefixes take no `Boss_` or `Bone_` name.
3. **A place to test.** Placed enemies, not test spawns: a spawn has no placement, no placed gear, one key per spot.
   - The level sensor swaps a name at a placement (facts/enemies.md 13.2). In the camp save, every placement without
     `IsLevelSensorTarget` came as its placed name, and the two with it as `Enemy_Bokoblin_Dark` [read: the placements
     against the step 4a logs (the camp save) and play6's (the tester's camp play, its save `build/prof-play-camp-1`)].
     So only placements without the flag are used.
   - The placements read: `build/re/enemy/data/bokoblin_places2.tsv`, every `Enemy_Bokoblin*` of the Banc files with
     its place, hash, Presence and Dynamic fields.
   - Four places, each a `-Place` of the run (below). Each Link is put between two placed enemies at most 9 m apart,
     1 m above the line between their heights [guess: no ground height there is read].
   - Each place has other enemies too, fought with their replays as before: a Moblin (`Enemy_Moriblin_Junior`) at
     `west`, three `Enemy_Moriblin_Senior` at `plateau` (one 5 m from A's put), a sleeping `Enemy_Golem_Fort_A` 6 m
     from the `cliff` lookouts, none at `tower` [read: every `Enemy_` of the places' Banc files within 80 m]. As in
     step 5's run, a checker finding on a name outside the line is that name's replays, not this family's; the script
     lists the checker's lines that name the place's new names apart.

   | -Place | Where | New names judged there | Evidence |
   |---|---|---|---|
   | `west` | the camp 370 m west of the start, -447 132 622 | Middle `p965c2117291356fd` (with a Dark and six Juniors) | read: play6's host made it there as a Middle, at -458.1 132.3 622.7 |
   | `plateau` | a camp at 3001 387 -1225 | 2 Middles, 2 Guard_Middle lookouts with a horn, a Senior | Banc only; every y 387.0 [guess: a flat floor] |
   | `tower` | a camp at 1521 304 2585 | Armor_Senior, Senior, 3 Guard_Middle lookouts | Banc only; y 300 to 308, the puts on the upper level [guess] |
   | `cliff` | 300 m north of the start, -110 145 798 | 2 Guard_Junior_Cliff | read: made as that name in gate3, gate10, gate12, never near a Link |

   - Not reachable by a placement here, so not in this run: `Armor_Dark` (no placement without the flag),
     `Guard_Junior_Ambush` (one, 900 m off, alone), `Armor_Junior` (two, 1400 m off), and `Guard_Middle_Cliff`,
     `_Ambush` and `Armor_Middle`. Those three share one camp, -717 166 1008, with a `Boss_Middle` that has the flag.
     The question for the lead: a fifth place for those three (the Boss is F11 and stays off), and a test spawn for
     Armor_Dark? A test spawn would come without its placed gear.
4. **The run** (`tools/coop/step6_run.ps1`, `step6_a.txt`, `step6_b.txt`; the camp save).
   - The Earthwakes come first, on the camp save's start spot, unnoticed, as in step 4a, each 3 s after an R press
     that draws the sword: B's at its 11 s, A's at 20 s. A cast with no burst is NOT JUDGED (exit 2), since it is not
     about the family; a burst with no grave shot in the other game is MISSING.
   - Both Links are put at the place, A at its 26 s and B at its 21 s, B a second or two first
     (`TOTK_COOP_TEST_TRAVEL`: over 250 m, so each is told as a travel).
   - The pauses come before any blow: B at its 27 s (A takes what B runs), A at 37 s (B takes it back), each 2.5 s.
     A pause in a game that ran no enemy then is NOT JUDGED; at least one must be judged.
   - Then both strike (Y every 0.8 s): A from 42 to 60 s, B from its 36 to 56 s.
   - Every action line of one enemy of the place is logged in both games (`TOTK_COOP_EN_LOG_KEY`). Pictures one a
     second, more about each pause. About 2.5 minutes.
5. **What a copy may lack, predicted from the graphs and the code.** The graphs are those that passed, so nothing
   new is predicted from them [inferred]. What remains comes from what differs per actor. Each item is a question the
   run answers, with the line or check that answers it:
   - **The Armor forms' helmet.** A broken helmet is the BrokenArmor reaction (0x9e), a heavy interrupt, so the copy
     is told a stop and does not run it (`light_interrupt`) [read]. The copy loses its own helmet only when its owner's
     stated slot 7 empties, through the equipment rule that deletes what the owner no longer holds
     (`coop_enemy_copy.c`, `eq_drop`) [read]. Unread: whether the owner's helmet goes as a loose object (the object
     mirror's, then) or is destroyed with an effect. The run lists "lets go of its ... (slot 7)". The `tower` place
     can show it only if a blow breaks the helmet [guess: not certain with timed sword blows].
   - **The Guard_Middle lookouts' alarm.** It is the same Discover, Drawn, UseTool, Sheathed that step 5 judged on a
     Guard_Junior [inferred: the same graphs]. For these names the B.11 replay is still on, beside the copy's own
     Drawn. If both draw within the checker's window, the copy's game counts an extra draw [guess]. The draw being
     there twice changes nothing on screen.
   - **Forms.** The camp forms known so far (Sleep, HorseRide, RideSeat) are carried. A form these names use that is
     not in `form_known` makes the owner tell a stop, and is logged ("is in form ... which is not carried"); the run
     lists them. The Cliff (Role 2, `StationaryLookout`) and Ambush forms' forms are not read.
   - **Weapons.** The places' Middles and Senior hold `Weapon_Sword_108`, their Guard_Middles `Weapon_Bow_003`
     [read: the placements]; the camp's Juniors held others. An action picks its branch by the copy's own held weapon (QueryEquipmentGetEquipWeaponType)
     [read: the node in the root]. A copy holding something else than its owner takes another branch. The checker's
     "equip" shows such a difference.
   - **Stalls.** A copy's action that waits on a fact it lacks shows as the slot's graph running with its owner moved
     on. The run lists what the copies' game answered other than 0: 2 (no slot object) and 3 (counted only). It also
     lists the node classes turned away, the engine calls refused, and the controllers given their owner's move
     state. A refused request (a check of `act_msg_ok`) is a FAIL.
6. **Pass conditions** (each `-Place` its own run; `west` first, the one place with a made Middle logged):
   - every case's lines: both puts made and held; each player's Earthwake and its stand-in's in the other game; A's
     pause offered and taken by B; B's pause offered and taken by A;
   - the layer told the place's new names, each "its replays kept"; step 5's three "stay out"; no Boss_ or Bone_ name;
   - a copy the checker judged (its "run by" line) of each new name of the place;
   - no refused request, no "step 5:" line, no FATAL, and the checker and the sync audit at rc 0;
   - the lists of item 5 are read, not judged.
   The command, one per place:
   `powershell -ExecutionPolicy Bypass -File tools\coop\step6_run.ps1 -Place west` (then `plateau`, `tower`, `cliff`).
   Records in `build\step6\<place>`. The script prints where each Link stood just after 10 s and at the end, and a
   Link's death ("moved ... after its death"). A put that sank or fell, or a Link killed, shows there and in the
   pictures, and is a place to move, not a sync fault.
7. **After a passing run, not before:** the names it judged go into `act_default`, and step 5's removals for them, each
   with its gate and switch, as step 5 did.

The lead's run on 2d531ea0 (2026-11-19, `-Place west`; records in `build/step6/west`): **FAIL**, but not on the new
family. `Enemy_Bokoblin_Middle` p965c2117291356fd was judged in both directions (error p95 0.04 m, armed with its
owner 100 %), no engine call refused, no "step 5:" line, both pauses taken, no FATAL. What failed, read from the
records (2026-11-19), and what is done:
1. **Both Earthwakes NOT JUDGED.** Put 3 to 5 m from the camp's Juniors, both Links were struck before their casts
   burst: B at its 7.05 s, 1 s after its put, and A at 14.57 s, 1.1 s into its charge (its DotonCharge never reached
   DotonHoming, the step before every burst of the step 4a runs). B's own 12 s cast made no Doton command at all.
   [read: the contact and life lines] Fixed in the run: both cast on the start spot, unnoticed, before the travel.
2. **"equip" (Junior p718f2666fb71908e, slot 0, 6 s from 41706).** Not the create's flight: in B each of the three
   creates filled, 0.27 s, 0.27 s and 1.87 s on (the full body, no update of ours needed). Each sword was then taken by
   the stand-in code. B's stand-in of player 1 had a gear row left on player 1's deleted Weapon_Sword_168 (its sword
   broke, the audit's 39.5 s). The copy's new sword was made at the freed address, so the row read it as the stand-in's.
   `coop_players.c` then "emptied" the stand-in of it every 6 ticks and deleted it as its old item ("proxy: its old
   Weapon_Sword_103, still in its gear, is deleted"), twice [read: B's log lines 6990 to 8230]. Fixed: every read of
   a stand-in's gear rows (`gear_row_actor`) takes a row's actor only by the game's own test of an actor link
   (main+0x1b2f20, read in Ghidra: the link's id equals its reference object's, and the actor is not going away),
   and so does `coop_eq_row_ref` (coop_life.c's contraption veto and coop_world.c's contact handle read rows through
   it). The enemy side's `equip_held` already compares an id and is left as it is. This game's own Link's rows
   (`read_my_gear`) take the same test; a row read between the game's two writes of a link would read as empty for
   that tick, as any unlocked read could before [inferred: not seen].
3. **"missing" (Junior p7416c0bb5e3936ba, 2 s in A only).** A death: B ran it, and its actor went within 0.2 s of
   B's last once-a-second record of it, which still read phase 3 (0x8307). A's copy never took a stated phase over 3
   (no "given the signal (its owner's death is in phase" line in A), so it waited at phase 3 until B's DEATH_END, got the signal then (`death_signal_due`), and took over 2 s more to go. It
   ran a ragdoll of its own meanwhile (A's "rag: start asked ... from main+0x187c108", after its entry was freed).
   Both of A's dying copies (actors 1d0950850 and 1d36d8350) had only that late signal.
   Not fixed: why a copy given the signal at phase 3 takes 2 s where its owner took 0.2 s is not read (the death
   tick main+0x1b4badc's phases 4 to 7). **Question for the next run's records:** the copy's death word each frame
   from the signal to its actor's delete.
4. **One copy blow with its owner unarmed, and "armed without the owner" 9 % (Junior p718f, run by A).** One moment:
   B's copy appeared at 41675.785, in its first frame jumped to its owner's clip (68a799a2) at clock 48.75, and its
   clip armed at 49.25 and struck B's Link. A's owner had played that clip from clock 25.7 past 49 without arming. Of
   the copy's armed frames without its owner near, about 18 of some 60 are those first frames [measured roughly, outside check.py]. Not fixed: why the owner's clip did not
   arm where the copy's did is not in the records (the clip line is logged only for copies). The new run puts both
   Links at the place about the same moment, so fewer copies may appear mid-attack [guess].
5. **"draws the owner had not 100 %" (Moblin pb52e6756db02289c).** Not the B.11 replay: both games logged its slot-4
   draw with `src` empty (neither an action nor a replay), each at the moment its own Link came and the actor
   appeared there (A at 41671.5, B at 41675.8). It is each game's own draw at the actor's load. Fixed in check.py: a
   draw or put-away from 1.05 s before to 0.5 s after a game's first second's line of that enemy (every enemy within
   120 m) is left out and counted, with the other game's event it matches (`APPEAR_S`). Not the first per-frame line,
   which lists only enemies within 40 m and would also take one that walks in and draws (the review's catch). On the
   step 4a, play1 and play6 records nothing changes (0 left out); on these, that finding alone goes.
6. **The sync audit's link-gear (player 1's slot 0 "-", its stand-in in B holding Weapon_Sword_168, 2 snapshots).**
   Player 1's sword broke. The stand-in code lets an old item stay in hand up to 1 s (60 ticks, `old_items_tick`)
   before it deletes it, and checks every 6 ticks; with the deletion's own frames, about 1.5 s [read: B's lines 6990
   to 7082]. The design of 2026-11-05 (a save loaded with another item), not changed here. **Question for the lead:**
   should a stand-in's item go at once when its owner's slot goes to none (a broken weapon), or should the audit allow
   a gear change that long? **The lead (2026-11-19): at once; the keep is only for a save load.** Done in the second
   round below.

The lead's second run, on 134b2d22 (2026-11-19, `-Place west`; records in `build/step6/west`): **FAIL**. The audit
found no mismatch (the stand-in gear fix held), no FATAL, the Middle judged in both directions again (error p95 0.02
and 0.04 m). Read from the records, and what is done (the second round):
1. **Both Earthwakes NOT JUDGED again, unhit, on the start spot.** A's 20 s hold logged no Doton command at all, nor
   B's 11 s one; the Doton lines came only later, from the fight's taps, each a DotonCharge ended at once. The step 4a
   scripts press R for 1 s three seconds before each hold (A 20 s, B 8 s), which draws the sword; step 6's inputs had
   left it out [read: both runs' input and earthwake lines]. Fixed: the same R presses (A 17 s, B 8 s).
2. **Ten enemies "missing" in A for 2 s from 43174.** A's arrival: A was put at 43173.9, and its seconds' lines at
   43174 and 43175 list no enemy while its Link already stands at the camp; at 43176 all ten. B, put 1 s earlier,
   listed them at once. The game's own load flag stayed 0 (the audit sample said menu 1 for 43175 only). Fixed in
   check.py (`travel_loads`): after a move of a game's own Link over 250 m between two seconds' lines, the seconds
   in which its line lists no enemy, up to 10 s, count as its load, as `load_stands` does for a load (also play6's
   travels). On these records the ten go; play1, play5, play6 and both step 4a runs keep every finding (only
   seconds of "far", never counted, shrink).
3. **"equip" (the Middle, slot 0, 2 s from 43187): its death.** A ran it. Its Die released its sword at 43186.3, a
   loose object. B's copy, dying, was asked to delete its own sword at once ("lets go ... the delete answered 1"), but
   a second on B still read the copy holding it, until the copy's entry went at 43188.3. Fixed, likely: the enemy
   side's slot read (`coop_enemy_copy.c equip_held`) now also refuses an actor going away (state 7 to 11), as the
   game's link test does [guess: that the sword was going away in that second; the per-second equip line now logs the
   held actor's state, which the next run shows].
4. **B's pause MISSING: B ran nothing when it paused.** Its table before the pause read "0 this game's". The enemies
   it had claimed went to A by nearness at its 30 to 51 s, or died: by its 57.5 s the two Links had killed most of
   the camp [read: B's own lines]. Fixed in the script: both pauses before any blow, B's first (it came first and
   claimed the camp), and a pause in a game that ran no enemy is NOT JUDGED rather than MISSING, with at least one
   pause judged.
5. **Decision 6, done:** when a stand-in's owner's weapon, bow or shield slot goes to none, the stand-in's old item
   is deleted at once (`coop_players.c old_item_now`). The second in hand stays only within 10 s of the owner's world
   clock going back by over 2 s, taken for a save load on its side [guess: that a load restarts the world clock is
   not read; a load whose "none" comes before its clock goes back gets the at-once delete, which is what happens
   everywhere else now]. From the commit review: an item made again after its slot went to none (the owner's sword
   back within a tick or two, step 4a's fifth run) takes back the "made again" rule, so the old one goes only once
   the new one holds the slot, not into an empty hand; and a reused slot forgets the last owner's clock.
6. Still open, not settled by this run's records: the dying copy's 2 s tail (item 3 of the first run) and a new
   copy's first-frame arm (item 4).

The lead's third run, on 18ddaa53 (2026-11-19, `-Place west`): every case ok (both Earthwakes, both pauses, the
Middle judged both ways), the audit without a mismatch, no difference held two seconds, no FATAL. The checker FAILs
on stutter, phase, command share and arming of copies, most in game A. Read from the records (2026-11-19):
1. **The frame rate.** Both games ran at 46.7 then 25.6 fps (A) and 45.2 then 25.3 (B) by their frametime lines,
   against 52 to 54 in the step 4a runs; already at the start spot, before the travel. The record lines came 44 to 50
   a second against about 110 in step 4a [read]. Whether the PC was busy is the lead's to say. `step6_run.ps1` now
   prints each game's frametime lines.
2. **The checker's "clock X/s" is wrong, in every run.** It divides each "f" pair's clock change by the pair's PC
   time, and the "f" lines come in bursts (here a median 9 ms apart where a whole frame's step lies between). An
   owner's clip read once a second from the seconds' lines (same clip, a world second apart) advances 30 units a
   world second in both runs (p50 29.9 and 30.0) [measured on the records]; the "f" figure reads 70 a second in the
   step 4a run and 145 here. It is used only to turn a phase difference into seconds, so every phase figure so far
   is about half of what it is. **Question for the lead:** take the rate from the seconds' lines (30 a second)? That
   doubles the phase figures of every run, step 4a's baselines too, against the 0.1 s target. Not changed here.
3. **But the copies' fault is real, and in A.** Measured without any timing: for each "f" pair, each copy's clock
   change over the median owner clock change in the same pair. Step 4a: p50 1.00, p90 1.00 to 1.03 in both games.
   This run: B p50 1.02, p90 1.05; A p50 1.04, p90 3.53, 38 % of steps over 1.5x, several Juniors at p50 2.7 to 3.0,
   from A's arrival on [measured]. A's per-second clip lines give the cause: its copies' AS_update ran a median 5
   times a second (52 in the step 4a run), none of them ours. Where the 0xc4 pause masks of actor+0x3fc held without
   their exemption (gate C, research R32 3.1), 4 a second, for 324 copy-seconds near the Links; unmasked copies 23
   a second [read]. In the step 4a runs every copy so masked was a far one. Part 7 acted only in the reduced body,
   so it never acted: the clips fell behind, slots_apply bent their rate up (34 to 41 bends a second), and each rare
   update then stepped the clip about three times its owner's in one frame: the stutter, phase and arming of A's
   copies. Which named mask holds them is not read [guess: this game's battle LOD manager parking the enemies beyond
   those it fights itself, decided by its own Link, not by the owner's; a fact a copy's game decides that its
   owner's did not].
   **Fixed (part 7 widened, `coop_enemy_copy.c clip_drive`):** gate C, once held 15 frames (a hit-stop's 0.1 s is left
   to the game), is driven as the reduced body is: AS_update in a frame the game made none, G+0xe0, the arm poll. The
   clip line counts those calcs. **The next run's questions:** A's copies' clock step against their owners' near 1.0
   (the measure above), the clip lines' runs near 60 a second for masked copies, and their arming. [guess: whether
   the gate C path reaches the game's own arm poll is not read; if it does, the poll runs twice in a frame, and the
   copies' "armed without the owner" would show it.]
4. Not explained by this: the unmasked copies' 23 runs a second at about 45 fps, in both games. The owners' clips
   step the same in the same pairs (p50 1.0), so it is the game's own pace at that frame rate [inferred].

The lead's fourth run, on 2b1d8ef5 (2026-11-19, `-Place west`): every case ok, the audit without a mismatch, no
difference held two seconds, no FATAL, every stutter 1.24x or under. The checker FAILs on arming only. Read from the
records (2026-11-19):
1. **The gate C drive never acted.** Every clip line in both games reads "0 held by the 0xc4 pause mask past 15
   frames", though A's lines read the mask with no exemption (actor+0x3fc 0x2e940, `[comps+0x88]+0x20` 0) in 395
   copy-seconds, and the copy's calc was entered about 60 times a second (its action lines' "60 calls"). So the
   stutter's fix in this run is not the drive's [inferred: the frame rate or the place's fight was different; not
   read]; A's copies' clock step against their owners' in the same record still has p90 7.4. Why the hold never
   reached its 15 frames is not known: the frame-gap rule of 2b1d8ef5, or the mask not read at the calc's entry.
   **Changed:** the hold is timed by the PC clock (driven after 0.25 s; begun anew only after 0.1 s without a masked
   reading, so an unmasked reading between masked ones does not end it), and the clip line counts the calc entries
   and those that read the mask, so the next run says which.
2. **Junior p3bd8 (run by B, the copy in A): a real offset of that copy.** The copy in A armed each 722b swing at
   clip clock 22.2 to 22.4 where its owner armed at 19.0 to 19.6, and ended 3 units late too (5 swings) [measured].
   Every other copy, in both games, armed at its owner's clip clock (p50 18.8 to 19.4). That copy is the masked one
   above (0x2e940, 9 to 11 AS_update runs a second): its events come only with the game's rare updates [inferred].
   The drive of item 1 is the fix; the next run's question is its arming.
3. **Junior p7416 (run by A, the copy in B): "armed without the owner 10 %" is the stand's edge, 2 frames.** B's copy
   armed late (clip 722b at 68.6 to 70.7, its owner not armed there) in a clip begun before B's pause, which the
   checker already leaves out; the attack stayed on into the next clip's first two records (de01, begun 0.27 s after
   the stand ended), and those two were all of its extra. **Fixed in check.py:** a copy's armed frames within 0.1 s
   of an armed frame left out for a stand belong to that window, and are not judged as extra (the owner's side is
   judged as before). On the kept records (step 4a and its baseline, play1, play2, play6, this run) only this line
   changes. Why the copy armed at 68.6 at all is not read: its clip ran through B's stand by clock writes (3.8 units
   each 0.12 s, facts/enemies.md 5.3), which skip events, and the owner's 722b has no arm there.
4. **The 2.59 m (p7416 run by B, its copy in A): one frame at its appearance.** A's actor of it appeared at A's 27.6 s
   (after A's travel). Its first two records, 14 ms, stand at its placement (-442.25 613.19), its first clip the
   game's own (0bd5), before the first stated place is written; the next record is at its owner's place [read]. Not
   judged (the maximum is listed only); a load's first frame.

The lead's run at `west` on d0a15a19 (2026-11-19): **PASS** on every case but one, both reports PASS (no difference
held two seconds), no FATAL; B's pause NOT JUDGED ("B ran no enemy when it paused"; it passed on 18ddaa53 and
2b1d8ef5). The gate-C drive acted (27,716 calcs driven through the 0xc4 pause mask in 673 clip lines), the worst
stutter 0.92x. The Middle was judged both ways. `west` passes; `cliff`, `plateau` and `tower` are next.

The lead's run at `cliff` on d0a15a19 (2026-11-19; records in `build/step6/cliff`): every case ok, the audit without a
mismatch, no FATAL; both Guard_Junior_Cliff judged both ways (p15dc error p95 0.03 m or under, stutter 0.74x or under,
armed 100 %). The checker FAILs on three. Read from the records (2026-11-19):
1. **The lookout pb62de's put-away "missing" in A's copy (draws and put-aways 50 %): not the action, and not B.11.**
   - The lookouts stood on the Golem fort, which woke and lifted them (the lookout from y 148 to 153 in 1 s).
   - B ran the lookout: Discover, Drawn, UseTool told; A's copy drew the horn by its own action ("src":"act", 0.1 s
     after its owner).
   - At 45855.9, mid-UseHorn, B's lookout let go of its horn ("loot: ... lets go of its BokoblinPipe (slot 5): a
     loose object"), and B destroyed it. 0.2 s later B recorded a put-away of slot 5. No Sheathed was told, and none
     ran in A.
   - A's copy followed the drop as the sync does: it deleted its own horn ("lets go of its BokoblinPipe ... its
     owner's enemy holds nothing there"). It had nothing left to put away, so the owner's "p5" had no match [read].
   - [guess: the put-away is part of the drop's own code, not of a Sheathed action.]
   **Changed:** the "d" and "p" events record where the call came from ("from", main+ offset: the ChangeState node's
   is main+0x25260ac, read in the lifted code). check.py judges only the AI node's calls and the sync's replay; any
   other caller is left out and counted with the load-time ones. Tried on these records with the "from"s planted
   (the drop's p from elsewhere, the draws from the node): the 50 % goes and the draw stays judged; as recorded
   (no "from") nothing changes. The next run's "from" of that p settles the guess. B.11 stays out for Guard_Junior:
   its draw came from its own action here as in step 5.
2. **"equip" (Guard_Junior_Cliff p15dc, slot 0, 2 s from 45865): a let-go at the hand-over, cause not settled.**
   - At A's pause (45864.0) A's copy, just made one, let go of its sword at once ("its owner's enemy holds nothing
     there"). A second later it was given one again (0.53 s), as B's enemy held all along (B's records: slot 0
     Weapon_Sword_103 every second).
   - No "slot differs" line came first, so the three-look compare did not ask it. That leaves a drop message
     (ENM_EQUIP) from B; what sent it is not in the logs.
   **Changed:** the copy's game logs each drop or throw message it takes ("player N says its enemy let go of what it
   held in slot k") and each let-go the compare asks ("after N looks"), so the next run names the path.
3. **Four Enemy_Golem_*_Arm_* "missing" in B for 92 s: the Golem family, a step 6 follow-up.**
   - B made the Golem fort's four arm parts at its load: "spawn sync: Enemy_Golem_Upper_Arm_R 84261848 made here at
     -108.7 140.8 802.0: sent to the others", one per arm.
   - A made its own on that SPAWN ("made in player 2 game: requested here").
   - A's records list them all run long (role "r": its own, not synced, run by no one here). B's records never list
     them [read].
   - So the arms are in the enemy sync's kinds in A, where they are free actors the spawn sync made, and not in B,
     where they are the Golem's own parts [guess: B's held parts are not cells of the enemy sync; not read].
   - **The follow-up (the Golem family):**
     - how a Golem's parts are made and held: its ActorHolder, and whether a copy's Golem makes its own (a made actor
       is blocked on a copy);
     - whether A's spawn-sync arms are attached to A's Golem or stand free at its place;
     - and so whether the checker should judge parts as their own enemies.

The lead's second `cliff` run, on d5c094d8 (2026-11-19): every case ok, the audit without a mismatch, no FATAL, the
cliff guard's sword difference gone (no let-go this run, so item 2's path is still not named). The checker FAILs on
the lookout pb62de's draws and put-aways 50 % again, and on the Golem family. Read from the records:
1. **The lookout's missing put-away: from the AI's node, but in a heavy reaction.**
   - B ran the lookout. Discover, Drawn and UseTool were told, and A's copy drew the horn by its own action
     (`"from":"0x25260ac"`, `"src":"act"`).
   - Mid-UseHorn, B's lookout was smashed: InterruptSmash, verb 154, a heavy reaction its copy is told as a stop. It
     went to ragdoll state 3, and the smash knocked its horn loose ("lets go of its BokoblinPipe (slot 5): a loose
     object").
   - 5 ms later the reaction's own module put slot 5 away, through a ChangeState node: `"from":"0x25260ac"`, so the
     AI's own node, not a drop's code as the first run's guess had it.
   - A's copy took the drop message ("its owner says its enemy let go of what it held in slot 5") and deleted its
     horn, so it had nothing to put away [read: both logs and records].
   - So it is no miss of the copy's Drawn or Sheathed, and B.11 stays out.
   **Changed in check.py:** a put-away is not judged when its slot reads empty in that game's next second's line
   (within 1.5 s): the thing left the holder. On these records the 50 % goes; the step 4a run's lookout put-away (a
   Sheathed, the horn kept) stays judged; west, step 4a and its baseline, play1 and play6 are unchanged.
2. **The Golem family** (the four arms "missing", and Enemy_Golem_Fort_A's phase p95 over 0.1 s): the follow-up
   written above. **Changed in step6_run.ps1:** the run fails only on a checker finding that names one of the
   layer's names under test (step 5's three and the line's forms, the prefixes of `TOTK_COOP_EN_ACT_FAMILY`). It
   counts a difference held two seconds, a per-enemy FAIL line, and a copy's blow with its owner unarmed. Every
   other family's are listed as "other families (follow-ups, not counted)". A finding naming no enemy still counts,
   and the checker's own rc and verdict are printed above as before. On these records: 0 findings on the layer's
   names, 5 on others, PASS.
3. The new drop-message log line printed the sender's id cut to 32 bits ("player 1463987824"); it now prints the
   whole id.

The lead's runs at `plateau` and `tower` on 613be4aa (2026-11-19; records in `build/step6/plateau` and
`build/step6/tower`): every case ok in both, the audits without a mismatch. Read from the records:
1. **Tower, the Guard_Middles' draws and put-aways (67 %, 50 %, 75 %): the checker's.** Each missed one fell inside
   the stand of the pause that had just made the copy's game the copy's: its copy graph ran 0 times in those
   seconds, its calls answered 3, and its owner drew or put away meanwhile [read]. Not a lookout's alarm as at cliff.
   **Changed in check.py:** an owner's draw or put-away the copy missed during its own game's stand is left out and
   counted ("while the copy's game stood"); one the copy made all the same is judged as any. On the kept records the
   four misses go, west passes, cliff and plateau are unchanged.
2. **Tower, the Armor_Senior run by B, error p95 over 0.3 m: not explained.** The errors fell in seconds where game A
   took 20 to 36 of B's states a second for it while B sent about 55 per enemy, with the enemy running down the
   tower's steps between sparse states [read]. Why A took so few is not read. **Changed:** the motion line now gives
   the longest gap between two states taken (by their stamps) and between two passes reading them, so the next run
   tells a sender's gap from a reader's. Diagnostics only, no fix.
3. **Plateau, the two blows with the owner unarmed: Moblins' thrown Bokoblins, not the line's own attacks.** At A's
   pause both Moblins, run by A, had just thrown a Bokoblin each (Lifted, Fall, then SmashDamage); B took them all
   mid-flight. The two blows in A came 2.3 s and 6 s after the landings, from the Middle in DownRecover and the Dark in
   SideWalk, neither armed in either game. Their contacts name a Moblin as the attacker and the Bokoblin's body as the
   striking object, with the bytes +0x92/+0x93 at 0 1 [read: both logs]. Every other "0 1" contact in the kept records
   is a thrown thing (rocks, arrows, bombs, fire fruit), and every armed body blow (a HornAttack, armed 0x8000) reads
   3 1 [read]. No owner's game has a thrown body's blow [read]. So A's copies kept a thrown body's attack after B had
   taken them [guess: the thrown state's end is run by what A no longer runs for a copy; what ends it is not read].
   The named attacker alone proves nothing: B's Senior's own armed HornAttack named a Moblin 18 m off. **Not fixed**,
   and not excused in check.py: A's player was struck by a standing Bokoblin. A copy's Liftable state is now logged
   at each change (`coop: en: lift:`), to read with the Moblin family's lift and throw, the follow-up these two lines
   belong to. They will fail again on such a throw.
4. **Plateau, the Middle run by A, stutter over 1.5x (error max 10 m): a lift that outlived a hand-over.** B's Moblin
   had lifted the Middle while B ran both; at B's pause A took both, A's actors were not lifted, A's Middle went on
   fighting. B's copy stayed in B's Moblin's hand: 49 to 58 frames a second not where its owner's states put it for
   3 s, 4 m off, then 10 m at the throw, where B's copy fell to the ground while its owner flew [read: B's motion
   lines, both records]. The Dark, lifted only
   in A, read 0 such frames: copies do not lift by themselves [read]. **Fixed** (`coop_enemy_copy.c lift_let_go`):
   a copy's Lifter found holding is asked to let it fall, once a second while it holds, the game's own request
   main+0x1ba756c (release mode 4, research enemy/gaps/R20-lifter-state). What consumes it is not read [guess: the
   held actor's Liftable states]; the log line gives the phase, reference and mode before and after, and the held
   copy's Liftable state lines show whether it let go. Not covered: an enemy still run here held by a lifter that
   became a copy (it is let fall too), and a throw in flight at a hand-over (item 3).
5. **Plateau, the Senior's phase p95 over 0.1 s both ways: the run's tail, not gate C or the first-frame arm.** The
   clip lines show part 7 acting, and its arming reads 100 % with its owner, 0 % without. The Links were knocked off
   the plateau's east edge (B's at world 50 s, A's at 76 s) and stayed 89 m below the enemies, 30 to 36 m off
   horizontally, inside the per-frame record's and part 7's 40 m, both horizontal. Before the fall 0.6 % and 2.0 %
   of the Senior's frames were over 0.1 s, after it 24 % and 89 %; the Moblins' phase follow-ups are the same tail
   [measured]. Run by B: B stated it once a second, its Search clip standing at one clock for 15 s (B's own LOD); the
   copy in A, run on at the stated rate between states, played 30 units ahead and was written back at each state.
   **Fixed** (the show path's branch with no state after T only): a slot whose clock stood between the two newest
   states is shown at the stated clock, not run on; the motion line counts such frames. Run by A: A advanced its own
   far Senior about 20 units a second while stating rate 1, and B's copy, 35 states a second on the interpolating
   branch, ran up to 12 units ahead. **Not changed:** that branch carries step 5's passing names; it is left as the
   tail's known limit. **For the lead:** the plateau place loses both Links off the edge partway (see the Link lines);
   a later spot or holding the Links back keeps the tail out of the judging.
6. Follow-up of another family, not counted: tower's "dup Enemy_Giant_Attention, two in A" (13 s): the Hinox's
   attention object, the Hinox family's step 6.

The lead's decisions on that round (2026-11-19), done on this branch, not run:
1. **The plateau place moved off the spine.** The camp stands on a spine 20 to 30 m wide with drops of about 89 m on
   both sides [read: the map's Area volume at 3008 373 -1227, 23 by 91 m, just under the top; the placements of
   I-3 and their merged ground objects, the top's objects at 387, the low ones at 296 to 306 on both sides; and the
   run's own records]. No spot on it is back from an edge, and moving the Links before the fight does not change
   where blows push them. The Links are now put on the wider top south of it, A at 3006 388 -1287 and B at 3011 388
   -1289 (a ruin lookout, rocks rising east, ground objects for 35 m south): the enemies come down the spine from the
   north, so their blows push the Links south onto that top [inferred from the placements; the terrain's own heights
   were not read: its tiles are packed, not a plain grid]. From there the Senior is 25 m off and the Middles 36 and
   60 m; the two Guard_Middle lookouts, stationary 85 m off, are left to `tower`, which has three. So `plateau` judges
   the Middle and the Senior; its logged enemy is the Senior.
   **step6_run.ps1:** a Link that ends more than 15 m below its put makes the run NOT JUDGED (exit 2), its findings
   listed: the copies are then judged far below both Links, not in the fight. On the first plateau records it says
   both Links fell (B at world 50 s, A at 76 s); on west's it says nothing.
2. **Thrown bodies are the Moblin step's.** check.py tells a blow by a body an enemy threw from the body's own: the
   striking object an enemy's body that is not the attacker the contact names, the contact's byte +0x92 at 0 (from
   the record's new "nam" and "b92" fields, `coop_check.c coop_check_hits`, or for older records the log's contact
   line). In a game that does not run the body it is listed as "X threw Y, which struck L1" and failed under the
   thrower ("thrown by a Moblin: its lift and throw are not synced"), so `step6_run.ps1` lists it under other
   families. On the first plateau records the two blows move to the two Moblins, and the line's "no attack armed"
   count is 0; tower, cliff, west, play1 and play6 are unchanged. The Moblin step below has it as its first item.

The lead's second runs at `plateau` and `tower`, on 653c7b23 (2026-11-19): no FATAL, the audits without a mismatch.
1. **Plateau NOT JUDGED: no fight.** Both Links stood at their puts from world 30 s to the end [read: the Link
   lines]. Not the put's hold: it ended 0.6 s after the put ("this Link is there"). The scripts never walk a Link; the
   fight came at every place because the put is 3 to 5 m from the enemies. At 25 m none noticed in 80 s: the Senior
   and a Moblin ate, the Middles and the other Moblins squatted, the whole run [read: the seconds' lines' clips].
   **Changed:** the Links are put at the spine's south end, A 5.7 m south of the Senior and B 8.7 m from it, every
   enemy north of them, so their blows push the Links south along the spine onto the wider top and not over its sides
   [inferred from the placements, as before]. The Middles are 41 to 44 m off and come with the camp. The fall guard
   stays.
2. **Tower, the lookout p3afcea's "draws and put-aways the owner had not 25 %": the checker's.** No doubling: every
   draw and put-away of that copy came from its own action (`"src":"act"`), none from B.11's replay (`"sync"`) [read:
   both records]. The extra was B's own put-away at 50842.35: B took the lookout over at about 50841.9 (its log), and
   its own AI asked the put-away (`"src":""`, `"from"` the AI node) 0.45 s later, while the seconds' line of 50842
   still named A. **Changed in check.py:** a draw or put-away by the AI's own node outside any action or replay is
   that game's AI running the enemy, which no copy does, so it is judged as that game's in a take-over's second, and
   counted ("by a game's own AI in a second its line gave the other game"). On this run tower passes; the first
   runs' records and west, cliff and plateau are unchanged. So step 5's removal is not shown to be needed for these
   names; the switch-over stays for when all places pass.
3. **Tower, the Armor_Senior run by B: error p95 0.21 m, under 0.3 m this run.** The new gap lines: A took 51 to 61
   states a second with gaps of 20 to 39 ms between states, but in its two low seconds (25 and 27 states) the longest
   gap between states, 62 to 70 ms, came with A's own passes 53 to 57 ms apart; B's gaps stayed 29 to 47 ms. So the
   sparse intake is A's own pass rate, a frame hitch in A, not the sender [read]. Nothing changed.

The lead's third runs at `plateau` and `tower`, on dfabc6e4 (2026-11-19): no FATAL, the checker PASS with 0 counted
findings in both. Plateau: both Middles and the Senior judged both ways, NOT JUDGED only because B fell 22 m at world
56 s. Tower: the Armor_Senior, the Senior and the three Guard_Middles judged both ways, NOT JUDGED because B fell 15 m
at world 108 s; its audit holds one mismatch, an object (player 1's TimerBarrelBomb 3.05 m off at 39.2 s). **The
lead's call: all four places pass for the Bokoblin line** (west and cliff outright; plateau and tower clean on every
judged copy, the falls only cutting how much was compared).

**The switch-over (2026-11-19, as step 5 did for its three names).**
1. **act_default takes the line's judged names:** `Enemy_Bokoblin_Middle`, `Enemy_Bokoblin_Guard_Middle`,
   `Enemy_Bokoblin_Guard_Junior_Cliff`, `Enemy_Bokoblin_Senior` and `Enemy_Bokoblin_Armor_Senior`, each a copy judged
   both ways at one place or more (west and plateau the Middle, tower the Guard_Middle, the Senior and the
   Armor_Senior, plateau the Senior too, cliff the Guard_Junior_Cliff) [read: the four places' checker reports].
   `Enemy_Bokoblin_Guard_Middle_Cliff` stays off: B's layer told its actions at the plateau (two of them, run by B),
   but neither game's records ever list one, so no copy of it was judged [read].
2. **Their replays are gated off the same way**, by the same code: `en_act_replaces` leaves B.35a (`a`, the
   node-armed attack queue), B.17a and B.23a (`f`, effects by key and held effects), B.34 (`s`, a slot's visible byte)
   and B.11 (`d`, the draw and put-away) to the copy's action for every act_default name, each with its switch
   (`TOTK_COOP_EN_KEEP` puts a letter's replay back). **Step 5's readings carry over** because the graphs are the
   same files: item 1 above (the Middle forms' root node for node F01's; Senior and Armor_Senior the Dark's set;
   Guard_Junior_Cliff the Junior's; every shared module the same bytes in every pack) with R19's node table, which has
   no arm node, no emit by key and no held emit in F01, F05 or F10, and no SetVisible node in F01 or F10, whose files
   F05's graphs are [read]. **Seen in these runs:**
   with the replays still kept, every draw and put-away a copy of the new names made in the four places' last runs was
   its own action's (`"src":"act"`), none B.11's (`"sync"`) [read: the records]; so B.11 had nothing left to make
   for them, as for step 5's names.
3. **Run plan (the lead's).** `step6_run.ps1` now runs at the defaults (no `TOTK_COOP_EN_*`; `-Layered` brings back the
   family setting for a later family), and its replay gate counts the eight names. `step4a_run.ps1`'s default check
   takes the eight too. Rerun at the defaults: `-Place west` (the Middle with step 5's Juniors and Dark), `-Place tower`
   (the three Guard_Middle lookouts with their horn draws, which B.11 carried before, the Senior and the Armor_Senior),
   and `-Place cliff` for the Guard_Junior_Cliff, the one name only cliff judges. Each must show the layer told the
   names with "the replays step 5 took out stay out", 0 left-out replays that had something to make, and the
   checker's counted findings at 0. The step4a camp run at its default is the regression check of step 5's names.

The lead's runs at the defaults, on 7f832d59 (2026-11-19): no FATAL. `west` PASS and the step4a camp run PASS (step
5's names did not regress). `tower` FAIL on 2 counted, `cliff` FAIL on 13. Read from the records (build/step6/tower,
build/step6/cliff); **none of it is the switch-over's**, all is the checker's:
1. **Cliff: the lookouts' place, turn, stutter and command (52081 to 52084): A's copies in A's travel load.** A's Link
   was still at the start spot, 257 m off, until A's travel put at 52082; B had been put at 52079, woke the Golem fort
   (B's GetUp at 52081) and its lookouts were thrown, rising 7 m. A then sat in the load after its travel (audit "menu"
   at 52082 and 52083): its copies stood at one clock and place for 2 s, up to 7.8 m off, and caught up when A ran
   [read: both records, A's Link lines, A's audit]. A world that stands moves none of its copies. Also counted there:
   52080's 118 command misses of p8efd3, A's copy at one clock while A's Link was 257 m off (only B's stand-in near
   it), and 52085's 37, B's pause with its clip at 40.0 while A's copy played on.
2. **Cliff, pb62de's draws and put-aways 33 %: a new owner's graph start.** A took the lookout over at 52148.46 (its
   log) and its AI put slot 5 away twice, at 52149.13 and 52149.14, the horn shown in both games before and after; B,
   the copy, made none [read]. Not B.11's: every copy draw and put-away there was the action's.
3. **Tower, the Senior's sword 3 s from 51918: B's pause.** B paused at about 51917 and offered the Senior; A took it.
   B's copy asked the sword's create at 51918.2 while B's world still stood (audit "menu" at 51918 and 51919): the
   create stayed pending (status 3) and took at 51919.5, when B ran again [read: B's log, its audit]. The 1.33 s was
   B's stand, not a slow full-body create.
4. **Tower, the Armor_Senior's turn 35 and 27 degrees apart (51945, 51946): the copy's delay in a Turn clip.** Both
   played Turn, the copy's clock 2.3 units (75 ms) behind, the places within 0.2 m [read]. A Turn clip spins several
   hundred degrees a second.
**Changed in check.py:** (a) a copy's frames while either game stood (a menu or a load) are left out of place,
command, phase and stutter (the arming already left them out), and its per-second pairs while its own game stood are
not judged ("a copy not judged in N actor-seconds"); (b) a copy's frames are judged only within 120 m of its own
game's Link; (c) a put-away by a new owner within 1 s of its logged take-over that the copy did not make is left out
and counted; (d) a copy's turn that is its owner's of a moment within the lag target before (its owner's own frames)
is not apart. On these records `cliff` and `tower` pass; west, play1 and every earlier step 6 record keep their
verdict. Two earlier findings go with them: play6's death word 21 s apart (both games in menus from 35873 to 35895,
the whole of it) and the first tower run's Armor_Senior error p95 (0.35 to 0.28 m, its worst frames in stands; item
2 of that run read its sparse intake without that).
The audit's TimerBarrelBomb places (3.34 and 2.95 m) are the object follow-up below.

#### Step 6 follow-ups (from 6.1, 2026-11-19; their place in the order is the lead's)

- **The Moblin family: lift and throw** (6.x below): the thrown-body blows in the game that does not run the body,
  and a lifted copy's let-go (`lift_let_go`, unconfirmed).
- **The Golem family: the arm parts** (6.1's cliff run): the fort's four arms in A only, made there by the spawn sync,
  not the Golem's own parts as in B.
- **The Hinox family: `Enemy_Giant_Attention` two in A** for 13 s at the tower (6.1's first tower run): its attention
  object.
- **Object sync: a TimerBarrelBomb 3.05 m off** (allowed 1.00) at 39.2 s of 6.1's third tower run: player 1's, an
  object, not an enemy.
- **The step 6 runs' Link falls:** in the third plateau and tower runs B fell 22 m and 15 m, cutting the comparison
  short (the run NOT JUDGED). The puts at the plateau's spine end and the tower's upper level stand by drops; a put
  or a script that keeps the Links on the level (or a judging that stops at the fall instead of the whole run).
- **The forms no placement reaches, judged by graph identity only:** `Armor_Dark` (no placement without the level
  sensor's flag), `Guard_Junior_Ambush` (one, 900 m off, alone), `Armor_Junior` (two, 1400 m off), and the Boss
  camp's `Guard_Middle_Cliff`, `Guard_Middle_Ambush` and `Armor_Middle` (with a flagged `Boss_Middle`). Their graphs
  are the judged names' (6.1 item 1), so they are likely the same, but not seen; act_default leaves them off until a
  copy of each is judged (a test spawn would come without its placed gear).

#### 6.2 The Moblin family (its follow-ups written 2026-11-19 from 6.1's plateau run; the work below them on 7fbd1970)

1. **A Bokoblin a Moblin threw strikes a Link in the game that does not run the body.** Seen in 6.1's plateau run:
   A ran both Moblins and threw a Bokoblin each just before A's pause handed every enemy to B, mid-flight. In A the
   two bodies, now copies, struck A's Link 2.3 s and 6 s after landing, one in DownRecover, one in SideWalk, armed in
   neither game; the contacts name the Moblin and carry the thrown things' byte (+0x92 at 0). No owner's game has
   such a blow [read: both logs and records]. The player really was hit. [guess: the thrown body's attack is ended
   by something the copy's game stopped running at the hand-over; what ends it is not read.] To read first: what
   arms and ends a thrown body's attack (the Liftable's state 6 and its state objects, main+0x1cdb000 to
   0x1cdf600; research enemy/gaps/R20-lifter-state 6.2 and 6.3), and whether those states run on a copy; the
   `coop: en: lift:` lines (a copy's Liftable state at each change) of a run with a throw.
2. **The lift and throw are not synced at all.** A copy does not lift by itself (6.1's plateau run: the Dark, lifted
   only where its owner ran, read no frame off its owner's place in the other game), and the layer refuses the
   pick-up and the lifter's throw under a copy's action; the copy's held or thrown body is placed by its own owner's
   states. R20's recipe (lift at once
   main+0x1ba75d0, throw main+0x1ba796c with the owner's vector) is the starting point. 6.1 added only the let-go of
   a lift that outlived a hand-over (`coop_enemy_copy.c lift_let_go`), unconfirmed: what consumes the fall request
   is not read.
3. The Moblins' phase findings at `plateau` were the run's tail, both Links 89 m below (6.1); judge them again on a
   run whose Links stay up.

**What 6.2 read and changed (2026-11-19, on 7fbd1970; not built or run).**
1. **The family** [read: the AI graphs through research R19's census and reader; the map's Banc placements]. Six
   forms: Junior, Junior_LongSight, Junior_Lookout_Cliff and Middle share one graph set (`Moriblin.action.root`),
   Senior and Dark another (`Moriblin_Senior.action.root`, their own interrupt sequence, which counts the interrupts
   of verb 160 to a random 2 to 6 [what verb 160 is: not read], and `Moriblin.action.interruptguard`). The Bone forms are the Stal family (F30, F49), not this step's. Beyond the
   Bokoblin line: the Moblin's own attacks, turn, lift, throw and interrupts (31 graph files), 21 node classes, two
   acting outward: ExecuteMoriblinDownSwingAttackEnd (waits on a clip, nothing outward) and a game-balance call
   already denied. No new arm node, emit by key or held emit. The lift is the Bokoblins' own lift module with the
   Moblin's hand keys; the throw plays the throw clip and calls the lifter's throw at its event. Every Lifter node
   class is denied on a copy. The level sensor swaps Moblins as it does Bokoblins: the plateau's flagged Senior
   placement came as `Enemy_Moriblin_Dark` [read]; a Dark is placed once. facts/enemies.md 10.5, 13.2 and 15.
2. **a. The thrown-body blow: found and fixed in the design.** The Liftable's thrown state arms the body's attack once,
   at its start (main+0x1ba555c, attack type 0x17 in the SensorHit's body slot), and only that state's own end takes it
   off (main+0x1ba5718 in its leave) [read; that this class is state 6, thrown, is inferred]. Its update marks it done
   on a contact of the body's physics [read; that this is the landing is inferred]. The arm goes through the slot
   writer, not main+0x1bf20cc, so the arming record never sees it: "armed in neither game" in 6.1's plateau run.
   A copy whose game threw the body before a hand-over stays in the thrown state [guess: its interrupt graph left
   the thrown interrupt with its new owner's word, and the rigid-body mode with it, so no landing is found], armed.
   The fix: the owner now states its Liftable's state (STATE's `lift`, a padding byte, so the message keeps its
   size), and a copy found in the thrown state while its owner's is not has its thrown attack ended once by the game's
   own main+0x1ba5718, the call the state's end makes (`coop_enemy_copy.c lift_let_go`). A copy's own lifter
   never throws (refused under its action, not replayed); that a lifter this game runs could lift and throw a copy was
   missed here and is what the plateau run showed (below). Every Liftable state change of an owned enemy is now
   logged, beside the copies'.
   **b. The let-go's consumer: partly read.** The lifter's release block (mode, throw type, vector) is copied into the
   held body's Liftable by the start of the state that follows a bound one, in the body's own calc (main+0x1ce015c)
   [read]; what ends a bound state on a fall request is still not read, so `lift_let_go` stays unconfirmed until a
   run logs a copy's lifter asked to let fall and its held copy's Liftable leaving the bound state.
   **c. The phase findings:** the last plateau record (B's Link fell 22 m at world 56 s, NOT JUDGED) has the Moblins'
   phase p95 at 0.018 to 0.054 s and no thrown-body blow; it cannot settle them. `-Place plateau -Moblin` judges the
   Senior and the Dark (the other graph set); the moblin place judges only the Middle.
3. **The runs: `step6_run.ps1 -Place moblin`, and `-Moblin` at west and plateau.** A Moblin camp at -445 127 1120 (E-6): one `Enemy_Moriblin_Middle`
   (unflagged, sword and shield) with seven `Enemy_Bokoblin_Middle` 6 to 16 m south, every placement at y 127.2 to
   127.4 [guess: flat], no other enemy within 80 m; one plain camp group, no links, presence or rails [read]. `-Moblin`
   (implied by that place) runs `-Layered` with the Moblin prefixes (Junior, Middle, Senior, Dark; no Bone) and the
   Bokoblin line's, since `TOTK_COOP_EN_ACT_FAMILY` replaces act_default's list, counts the findings of both, and judges
   the place's Moblin forms: the Middle at moblin, the Junior at west, the Senior and the Dark at plateau. Besides 6.1's
   cases it lists the lifts and throws each game made (the owned Liftable lines), the copies' Liftable states, the
   copies whose thrown attack was ended and the lifters asked to let fall; a run where no Liftable reached the thrown
   state is NOT JUDGED on the throw, since a throw is the Moblin's AI's choice, and a run with throws but no copy left
   thrown at a hand-over is NOT JUDGED on the fix (it ends only such a copy's attack). A copy left thrown whose owner's
   Liftable is thrown too or not stated is logged as left. A thrown body's blow on a Link in a game that does not run
   it names the thrower and fails the run.

**Run plan (the lead's).** One rebuild (no hook-list change). Then
`powershell -ExecutionPolicy Bypass -File tools\coop\step6_run.ps1 -Place moblin`, then `-Place plateau -Moblin` and
`-Place west -Moblin` (about 2.8 minutes each). Pass: every case's lines, a copy of each of the place's Moblin forms
the checker judged, 0 refused requests, no FATAL, the audit clean and 0 counted checker findings (thrown-body blows
among them), no Link fallen. A PASS with the throw or the fix NOT JUDGED does not show the fix working: it needs a
pause in a throw's flight, which the script cannot time. plateau's Links have fallen before (6.1). Then the Moblin names go into `act_default` and their replays out, as step 5 did.

**The lead's runs on 99f85da5 (2026-11-19): moblin, plateau -Moblin, west -Moblin.** No FATAL, the audit without a
mismatch in all three. Read from the records (build/step6/<place>, 2026-11-19):
1. **moblin FAIL, 1 counted: "missing" Bokoblin_Middle pacfa1d855504aed5, 2 s in B only from 55313: the dying copy's
   tail, not the lift.** The lifted one was p1b42aef2611191ee (Liftable 0, 1, 2, 7, 0: let fall). pacfa1d8 was A's,
   burned and smashed; its death began at about 55309.5 and A's actor went at about 55312.1. B's copy, dying from the
   owner's DEATH word, waited at phase 3 and got its signal only at DEATH_END ("freed at its owner's end, is given the
   signal at phase 3", 55312.1), thought again with its Die clip at 75.4 and ran its own ragdoll; its actor stayed
   about 3 s more [read: both logs]. No state with its owner's phase over 3 reached it. This is step 6.1's open item
   (the dying copy's 2 s tail, item 3 of the first run): why a copy signalled at phase 3 takes 2 s where its owner
   took 0.2 s is still not read (the death tick main+0x1b4badc's phases 4 to 7 on a copy). Not the Moblins'.
   Moriblin_Middle was judged both ways; no throw (NOT JUDGED).
2. **west -Moblin FAIL, 2 counted.**
   - **pda1f2702dce2bc55 at 55648.8: the checker's.** B took it over at 55648.003 (its log) and its own enemy struck
     B's Link at 55648.81, B's contact line saying "this game decides for it"; A's 55648 line, written at 55648.005
     before A offered it at 55648.053, still named A, and check.py takes a blow's owner from the whole second [read].
     check.py now takes it from a take-over logged in that second before the blow, stamped by any position line (B,
     a copy game for 6 s, had no owned line near it). On the records this one blow goes, and a moblin blow of
     p1b42aef at 55327.97, after A's take-over at 55327.01 ("this game decides for it" too), moves to the owner's own
     game; plateau is unchanged.
   - **p9eecb3d05239809b at 55644.46: a new owner's swing that did not arm.** A took it over at 55641.88 and at once
     played clip 722b46eb from clock 0, through 70.9 at 55644.34, with no arm record; B's copy (its game's own until
     then) played the same clip and armed type 14 at clock 68.46 (55644.335) and struck B's Link [read: both records].
     It is not the family setting: TOTK_COOP_EN_ACT_FAMILY lets the Juniors in with act_default's handling
     (coop_enemy_act.c family_listed, en_act_replaces) [read], and no Liftable line names them. It is step 6.1's item
     4 (an owner's clip passing the arm point unarmed where the copy's arms), here 2.6 s after a take-over, not a
     fresh copy's first frame. Why the new owner's clip did not arm is not read: the arm poll main+0x42ec98 arms from
     the clip's active event entries, and what an owner's attack sets that a take-over's skips is the reading to do
     [guess: the take-over's brain starts mid-action, the open risk below].
   Moriblin_Junior judged both ways; no throw.
3. **plateau -Moblin NOT JUDGED (A fell 20 m at world 65 s, B 97 m at 95 s).** 4 lifts, 1 throw by an owner, and
   **the copies lifted too: by a Moblin the other game ran.** In B, B's own Moriblin_Senior c7138936 (verbs 3, 1, 40)
   lifted and threw B's copy of the Middle p52a750114a5a6161, which A ran, from 55505 to 55509.2 (its Liftable 0, 1,
   2, 3, 6), while A's Middle stood: B's copy was up to 17.7 m from its owner's place, 6 m up [seen: both logs, the
   position lines]. That is the Middle's "stutter over 1.5x" (run by A); its later throw in A (A's own Moblin, both
   A's) the copy in B followed within 0.3 m. In A a copy of a Middle B ran was lifted and thrown the same way (55540 to 55543.8; which Moblin lifted it the lines do not say). In both the
   thrown copy's attack was ended at once (the fix of item 2a, "its owner's Liftable is in state 0") [seen]. And A's
   copy of a Moblin was found holding A's copy of the Dark (lifter phase 2): `lift_let_go` asked the fall, the
   lifter's phase went to 0 and the held copy's Liftable 2 -> 7 -> 0 within 70 ms: **2b seen working.**
   **Fixed in the design:** no lifter lifts an enemy that is a copy in its game (`en_copy_hook`, the lift check
   main+0x1ba6dec answers false: every lift entry calls it first and writes nothing on false) [read]. A hook-list
   change: a full rebuild. The armed shares under 95 % (Middle run by B, Senior c7138936 run by B) and the Dark's
   phase p95 over 0.1 s (run by A) were not read further: the run is not judged, and the Middle's and the Senior's
   came in those cross lifts' seconds [guess, from their times].
4. **The places.** plateau loses its Links in every run (6.1 and now) and is left for the Moblins too. `-Place
   seniors` (I-1, 3200 83 -3486): two Moriblin_Senior (one flagged, likely a Dark) and a Bokoblin Armor_Senior in one
   plain camp group, y 82.9 to 83.3 [guess: flat], nothing else within 60 m. The moblin place kept both Links up.
5. **The throw cannot be made certain with what exists.** A Moblin lifts and throws by its brain's choice (the lift
   module's target comes from its action verb's arguments); no script input or setting of ours makes that choice, and
   the lifts seen came 6 s (moblin) to 66 s (plateau) after the puts. A test setting that asks a Moblin's brain for its lift verb on a
   chosen Bokoblin (requestBrainVerb, facts/enemies.md 3.2) would make one, once its verb and arguments are read; not
   written. With the lift check, a throw now happens only where one game runs both Moblin and Bokoblin.

**Run plan (the lead's, after a full rebuild).** `step6_run.ps1 -Place moblin`, `-Place seniors`, `-Place west
-Moblin`. Pass as above. Expect "lifts of a copy refused" lines where a Moblin goes for a Bokoblin the other game
runs, and no copy thrown. The dying copy's tail (moblin) and the new owner's unarmed swing (west) are open readings,
not fixed: either may fail a run again.

**The lead's runs on a88cdcdc (2026-11-19): moblin, seniors, west -Moblin.** The checker PASSES in all three (0
counted), no FATAL; Moriblin_Middle, Moriblin_Senior and Moriblin_Junior judged both ways. At seniors the lift check
refused 7 lifts, owners made 6 lifts and 3 throws, no copy was thrown. Each run still FAILs on these, read from the
records (2026-11-19):
1. **Engine calls refused under a copy's action: all carried by the sync, now judged so.** The verbs, from the game's
   action-verb names (facts/enemies.md 3.1): 138 RangedAttack, 40 Wait, 46 Throw.
   - The Shooter's prepare, shoot and sleep (verbs 138 and 40), by the copies of a bow Bokoblin_Middle (moblin,
     pacfa1d855504aed5) and of the Moriblin_Dark (seniors): the owner's shots reach the copy by the shot replay
     (coop_enemy_shot.c), which made every one: moblin, B's owners stated 6 prepares, 6 shoots and 28 sleeps and A's
     copies made 6, 6 and 28, A's 1, 1, 2 against 1, 1, 2; seniors, A's 6, 6, 29 against 6, 6, 29, B's 3, 2, 2
     against 3, 2, 2 [read]. The copy's own call is refused so it does not shoot twice. The spear Middle's copy
     (p020d02b5b3654992) reached a prepare in its RangedAttack whose owner stated none: its action went where its
     owner's did not, so nothing was lost by the refusal; why it went there is not read (a fact the copy's action
     reads that it lacks, step 6's question) [guess].
   - The lifter's throw (verb 46), by the copies of the Moriblin_Senior peccf86800ead7a96 in A and B: each within
     20 ms of its owner's own throw of the Armor_Senior in the other game (its Liftable 3 -> 6) [read]. A copy's
     lifter holds nothing; the thrown body is an enemy whose owner's states the copy follows (6.2's plateau run: within
     0.3 m in flight).
   - **step6_run.ps1** now judges a refused call: one of those four kinds passes when the shot replay made every owner
     shot stated in the other game (prepares, shoots, sleeps counted each way, printed); any other refused call FAILs.
     On the three runs' records the counts are equal.
   - Also: the seven refused lifts at seniors were tried by B's *copy* of the Senior (the setup by key, main+0x1ba6bb4,
     from main+0x1ba6cc0) [seen]. The lift check now refuses a lift by a lifter that is a copy too.
2. **"MISSING B's pause" at moblin and west: B had nothing at the place to offer.** A had claimed every enemy at the
   place (B's lines "this game's actor is its copy (the actor appeared)"), and B's table's two "this game's" entries
   at its pause were the start spot's Guard_Junior lookouts, their actors gone (offered "its actor is gone" later), so
   the case was judged and its offer line never came [read]. Which game claims the place first varies with the two
   games' clocks. step6_b.txt now pauses again at its 40 s, after A's pause has handed B every enemy A ran (taps from
   43 s), and the script judges B's case on either pause. Not run.
3. **seniors audit, player 2's AsbObj_RockParts_C_S_01 2.83 m off at 59.9 s: not a throw.** B's rock lay still at
   3194.3 83.3 -3468.7 from 57033 on (B's own samples); A's mirror of it jumped up to 2.8 m at 57036 and 57040 and fell
   back each time, B's stand-in in A 4.3 m from it and swinging (B's Y taps) [read: both audits]. What struck A's
   mirror is not in the lines [guess: the stand-in's swing]. The object mirror's class, with the TimerBarrelBomb of
   6.1 (the step 6 follow-ups): not the Moblins'.

**The lead's runs on 310e0758 (2026-11-19, build/step6-*-r3.txt): moblin, seniors, west -Moblin.** No FATAL; every
owner shot made on its copy; both pauses ok everywhere; 28 lifts refused at seniors. Read from the records
(2026-11-19, overnight, decided without the lead):
1. **The Bokoblin-line stutters are not a runtime change.** Since step 6.1 (7fbd1970) the runtime changed only in the
   lift code (the STATE lift byte, the thrown-attack end, the lift check) [read: git diff of runtime/]; nothing on a
   copy's place or motion. Every copy over 1.5x was run by B and shown in A, in the stretches 310e0758's second B
   pause (B's 40 s) made: B ran the place's enemies only from A's pause to that pause, 3 to 15 s.
   - **moblin (p7a61e28b, pd2d79ec4, p994ff7ad):** two samples each, the copy's first frame in A (57799.83): made as
     A's Link came, it went from its placement pose onto its owner's place, 1.97, 4.20 and 4.91 m in one frame, and
     nothing like it after [read: the frames]. That is the sync's teleport (an owner's jump over 1.5 m is not eased,
     coop_enemy_copy.c), not motion. check.py's stutter now leaves out a step over 1.5 m in one frame: always for the
     owner, and for the copy in its first 0.5 s or within 0.6 s after its owner's own teleport (6.1's cliff lookouts
     thrown by the Golem). A copy's later teleport still counts: plateau's Middle held by its game's own Moblin keeps
     its finding. On the kept records only these three change.
   - **west (p9eecb3d, 1.62x, 657 frames, 58102 to 58117):** no teleport. Its copy's steps in A were uneven (0.03 to
     0.13 m) against its owner's even ones in B (0.06 rising to 0.13) in an attack lunge, with A's record stamps
     uneven too (4 ms, then 14 ms), and its copy run by A in the same run was 0.81x; in round 1, with B running the
     enemies through the fight, every copy run by B was 0.3 to 0.76x [read]. Not fixed in the runtime: whether the
     copy's uneven steps are its pose or the record's stamping is not read. **step6_b.txt's second pause moves to its
     64 s,** after both games' taps, so B runs the enemies through the fight as in rounds 1 and 2 and the window is no
     longer the take-over's first seconds.
2. **moblin "missing" Middle p020d02b5, 2 s in A only from 57811: an owner kept by its standing world.** It was dying
   in A from 57807.61; its copy in B got the signal at its owner's phase 4 (57809.96) and ran its death to its end; A
   paused at 57810 and its dying actor went only when A ran again, at 57812.38 [read]. check.py no longer counts a
   missing second whose enemy is dying in its owner's game while that game stands (the owner's line has the death
   word's valid bit, the game a stand).
3. **moblin "3 copies stood over 1 s": dying enemies, which no stand offers.** The three Middles were dying in A from
   57807.61 (their death words set from 57808) and stood in B through A's pause (57810 to 57812.5); coop_enemy.c's
   stand offer skips any enemy not live (`e->life != EN_LIVE`) [read], so a dying enemy's copy stands with its owner's
   world. check.py lists such a stretch and does not count it.
4. **moblin, Moriblin_Middle run by B armed without its owner: a fresh copy armed a window its owner passed unarmed.**
   A's copy appeared at 57799.18, took its owner's clip 4357022b at clock 28.5 and armed type 4 at clock 43 to 49
   (57800.36 to 57800.58); its owner in B armed type 4 in the same clip at clock 14 to 21 and not past 42 [read]. It is
   step 6.1's item 4 again, and west round 1's take-over swing, the copy arming where its owner did not. In all three
   the owner had just begun to run the enemy (B claimed it at 57797.29 and began the clip 1.5 s later; west's new owner
   began its clip at the take-over). The owner's arm gate SensorHit+0x22 bit 1 is set at creation (research
   enemy/gaps/R20-sensorhit) and is not the difference; what is: not read. To read: the arm poll main+0x42ec98's per
   event check (main+0x1bf4348) on an owner in its first seconds, and whether the game balance's attack permission
   (an enemy's turn to attack, its reserve, SelectorGameBalanceAttackPermission) holds back a fresh owner's swing [guess].
   Not fixed: gating a copy's arm on its owner's would throw away the local blows the design keeps.
5. **seniors:** the audit's rock (player 1's AsbObj_RockParts_C_S_01, 1.79 m) is the object mirror again (round 2's
   reading), not a throw. The held difference is an Octorok, a run-time spawn made in B at 57951.84 and unpaired until
   the spawn sync sent it at 57953.53: the scan sends a new enemy only after SCAN_SETTLE (4) half-second scans, so both
   games' own spawns at one place can pair [read: coop_spawn_sync.c spawn_scan]. The spawn sync's latency, the
   Octorok's family: a follow-up.

**The survey's shared findings (2026-11-19, the survey on bf7ae5cb, build/survey; overnight, decided without the
lead).**
1. **"draws" (Bokoblin_Boss, Lizalfos, Horablin, Lynel, Zonau_Golem): the replay families' copies made none of their
   owners' draws and put-aways: a real miss, fixed in the runtime.** In every one the owner's draws and put-aways came
   from its AI's node (main+0x25260ac: Lizalfos 13 and 13 judged, Bokoblin_Boss's Boss_Middle 6 and 6, Horablin 1,
   Lynel 3 and 1, Zonau_Golem 6), and the copy's game recorded none, neither its own nor the sync's ("src" empty or
   "act" only) [read: the records]. Not a load draw (those, from main+0x4f40b0 and 0x4f4038, are left out already) and
   not a doubled one. Cause: B.11 judged the owner's slot state byte (+0x4620 + slot), which holds only for a moment;
   its own comment said it never acted [read: coop_enemy_copy.c]. **Fixed:** the owner states its AI's last draw or
   put-away as an event (STATE's `dp`, two bytes that were padding: a sequence, the slot and the mode, from the hook at
   main+0x4f59ec), and the copy makes the game's own call once for each new one. A copy whose actions the layer runs
   is skipped (its own Drawn and Sheathed make the call; with both it would draw twice). Runtime only, no hook-list
   change. Not shown until a run: the kept records cannot change.
   - One finding is the layer's, not the replay's: Bokoblin_Boss's Guard_Middle p347b5af4c2c31870, a layer name, drew
     by its own action 0.85 s and 0.98 s after its owner (60067.9 to 60068.8, 60083.8 to 60084.7), past the checker's
     window, and two later owner calls had none [read]. Left as a follow-up of step 5's names.
2. **"stutter" (Lizalfos, Lynel, Golem_Little, Sandworm, Wizzrobe, Toby, Zonau_BlockMaster): one shared cause, the
   record's sampling, not the copies; not fixed.** The frame record is written from the input poll (runtime/ov_input.c
   coop_tick, coop_players.c, coop_check.c coop_check_tick), about 120 times a second, each line stamped when it reads
   the place, while the place moves about 60 times: 54 to 79 % of the lines of those enemies repeat the line before in
   both games, and their worst samples are all a move next to a repeat, an acceleration of about the speed over a 4 to
   14 ms gap [read: the records]. The measure then follows how fast the enemy moves (these families are the fast ones)
   and each game's poll phase. Two other measures were tried on every kept record and dropped: the lines where the
   place changed only (it turned copies of 0.6x into 3x and back, plateau's to 140x) and the place on a 30 Hz grid
   (it flagged the moblin snaps at 7 to 14x and a cliff lookout at 3x); neither is shown to measure the motion. The fix
   belongs in the recorder: one frame line per game frame, read at one fixed point after the actors' calc and stamped
   with that frame's time; where that point is is not read. Until then a stutter over 1.5x of a fast enemy is not
   evidence by itself; its frames must be read.
3. **Bokoblin at west, p9eecb3d05239809b (run by B), armed 90 % with its owner and 9 % without:** every armed stretch
   of its owner B matched the copy within 0.04 to 0.07 s but one, at the distance hand-over at 59916.59 (A gave it to
   B, whose Link stood 2.9 m from it): A's clip, begun while A ran it, armed at 59917.03, its new owner's at 59917.09
   [read]. The take-over's class (the open risk below), not a lost arm.
4. No checker change, so `survey.ps1 -Rejudge` gives main's summary again; the draws fix shows only in a new survey.

**The frame record, once a game frame (2026-11-19, overnight).**
- Where: the record's frame line was made by coop_check_tick, from the players' tick (coop_players.c
  coop_players_tick), from coop_tick, from the input poll (runtime/ov_input.c) [read]: about twice a game frame, at no
  fixed point of it. A fixed point exists: GameDataMgr::calc (main+0xa72b00), hooked already, runs once a frame at
  actor phase 0, outside the parallel actor update, and there coop_sess_phase0 stamps the frame, its time
  (coop_sess_frame_ns) and number (coop_sess_frame_no), before every sync's pass [read: coop_spawn.c's hook and its
  comment; that phase 0 comes after the previous frame's actor update is the hook's comment, not measured here].
- Changed: the frame line is made there now (coop_check.c coop_check_frame, called right after coop_sess_phase0),
  once a frame, with the places, clips and attack bits as the previous frame's update left them (arm_mask takes this
  frame or the one before), stamped "t" with that frame's phase-0 time and given its number "fr"; the poll's tick
  keeps the once-a-second lines and the hooks' tables and writes the frame lines phase 0 queued (one lock, whole
  lines; a full queue counts lost lines). Same format but the added "fr". No hook-list change.
- check.py: a row carries the frame number when the record has it; a second line of one frame is not taken, and the
  stutter's accelerations need three frames running. Lag needs nothing more: its times are the frame stamps. An old
  record has no "fr" and judges exactly as before (the whole output compared on eight kept records: no line differs).
- **The simulation on saved records is not possible.** They have no frame number, and the only proxy, a frame line
  equal to the one before in every enemy, drops 6 to 49 % of lines where each enemy repeats its place in 54 to 79 %:
  a line holds several enemies and differs as soon as one of them moved between the two polls. Its stutter values
  (0.06 to 0.9x) are no more a measure than the old ones. The new record must be run: the stutter of the survey's fast
  families on it is the test.

**A new owner's first seconds (2026-11-19, overnight; the records of step 6 and the first survey).** Each case read
from both games' frames:
1. **The survey's Stal Moblin (Moriblin_Bone pb0f19aeac2c7bee6, run by B for 8 s after A's pause): the checker's lag.**
   Once A's world ran again its copy followed B's every command 70 to 90 ms behind and armed with it (B 60562.22 and
   60564.32, A 60562.29 and 60564.39) [read: the frames]; the enemy went 0.1 m in those seconds, and the lag fitted on
   the record's line-to-line noise was 550 ms, at which the command (77 %), phase, arming both ways and error failed.
   **check.py** now fits the lag on frames moving over 0.5 m/s across a quarter second; which copies are judged is
   unchanged. On every kept record only these six findings (and the place's Treant's lag) go.
2. **West round 1, the Junior p9eecb3d05239809b at 55644.46: a copy's clip begun while its game stood.** A took it over
   at 55641.88, asked verb 130 (LargeAttack) at once, played clip 722b46eb from 0 and armed it at clock 19 (55642.6);
   the new owner's swing was armed [read: A's record; correcting the earlier reading that it was not, which looked
   only past 55643.3]. B began the same clip at 55642.05, inside its own pause (B stood from 55641.3 to 55643.8), its
   clock caught up by writes (38, 42, 45.8) while the clip's events stayed at its own start, and armed at its written
   clock 68.5, 1.7 s late, and struck B's Link [read]. Facts/enemies.md 5.3's measured rule: a written clock does not
   move a clip's events.
3. **The moblin run's Moriblin_Middle (pe2251e4b7545f750, run by B, armed without its owner): a fresh copy.** Not a
   take-over: B claimed it at 57797.29. A's copy appeared at 57799.18, took B's clip 4357022b at clock 28.5 at
   57799.86, and armed from 57800.36 to 57800.58: the clip's window 14 to 21 (where B armed it, 57799.32 to 57799.56)
   counted from the copy's own start at 57799.86 [read: both records, 0.47 to 0.70 s at 30 a second]. The same rule.
   Step 6.1's item 4 (a fresh copy that jumped into its owner's clip at 48.75 and armed at 49.25) fits it [inferred].
4. **The survey's Bokoblin at west, the hand-over by distance at 59916.59:** the old owner's clip, now a copy's, armed
   60 ms before its new owner's: the new owner's clip had been a copy's, started 60 ms after its owner's, and kept
   that start [inferred from the rule; 60 ms]. Small; left.
5. Not found in these cases: the brain's forced verb and target at a take-over (the 4 frames, the 600-frame narrow
   hold) changing a swing, the arm poll's event check main+0x1bf4348, or the game balance's attack permission; the
   new owner of item 2 armed its own swing in time.
**Fixed in the design:** a copy's clip nodes move with its written clock (enemy-sync.md "Animation", `nodes_follow`;
facts/enemies.md 5.3 for the node records, read in the cheap step main+0x348680): every active node of the slot is
moved on by the jump times its speed, at once for a jump of the clip in hand and for 3 frames after a play, whose
nodes the next update makes. So a copy joining a clip mid-way, or catching up after its game stood, arms where its
owner did. A runtime rebuild, no hook-list change. Not run: which node time the events come from is a guess, and the
run's `coop: en: clip: ... moved on with its clock` lines with the arming judged by check.py are the test; a run that
shows a copy's clip skipping or snapping is the sign to turn it off (`TOTK_COOP_EN_TEST_SKIP=n`).

**The next design item: hand the body to the lifter's game when a lift starts.** With the lift check, a Moblin never
lifts a Bokoblin the other game runs, so a camp split between the two games loses its throws. The fuller design moves
the body's ownership to the lifter's game at the lift's start:
- In the lifter's game, at the lift check (main+0x1ba6dec) for a body that is a copy here: ask the body's owner for it
  (a take request, as the hand-over's offer and take do for a pause), answer false meanwhile (the AI tries again or
  picks another target), and once this game owns the body let the check pass.
- In the body's owner's game: give it up at once when the asker runs the lifter and the body is not in a lift or a
  thrown state of its own (its Liftable state 0), refuse otherwise; the body then becomes a copy there, as at a
  pause's hand-over, and its copy follows the lift and the throw by the new owner's states.
- To read first: whether a Bokoblin taken over mid-fight starts its brain well enough to be lifted at once (the
  take-over risk below); the latency of the ask (the body's Liftable went from 1 to 2 in 0.46 to 0.53 s in the runs, seen); and what the
  lifter's AI does with a refused check (`Bokoblin.action.lift`'s failure branch, its node 53 a debug log of category
  Game.Lifter [read]; what it then picks is not read).
- **Written (2026-11-20, the tester's rule: send what happened, block only as a logged net).** The three reads:
  - A refused check: the lift module asks the setup on Enter (OneShotAttentionLifterRequestSetupLift) and the lift
    (OneShotLifterRequestLifting) at its pickup clip's trigger; a lifter not then bound to the body ends the action in
    Failure and cancels the setup (node 14: OneShotLifterTryRequestSetupLiftCancel and the Game.Lifter log) [read: the
    graph]. What the AI picks next is not read.
  - The latency: the setup to the lift is 0.46 to 0.53 s (the body's Liftable 1 to 2, seen); the ask, the offer and the
    take are two message passes and two phase-0 passes [guess: about 0.1 s between two games on one network].
  - A body taken over mid-fight: the take-over runs as the hand-over's does (its brain kept, B.37) [guess: well enough
    to be lifted; the survey's hand-overs by distance mid-fight went on fighting].
  So the check lets a setup through for a copy body lifted by an enemy this game runs (the check returns to
  main+0x1ba7100 and 0x1ba6cc0; a lifter not run here is refused as before) and marks the copy (`lift_ask_ns`). The
  module's setups sit in the Lift action alone, so each is a lift attempt: the kept logs' refusals, up to 24 in one
  Moriblin_Bone run, were all the setup by key (0x1ba6cc0) of an owned Moblin at a copy Bokoblin, retried after each
  refusal [read]; the next phase-0 pass asks its owner (ENM_LIFT, type 73); the owner gives it as a hand-over
  does (a targeted offer), unless it is lifted, carried or thrown there, a hit, flinch or ragdoll is under way, it is
  not drawn or mid-interrupt, or the asker does not run; the lifter's game takes it, and by the lift itself it is this
  game's, which the check passes. A body still a copy at the lift is refused as before, and the module cancels its setup.
  The lift at once (main+0x1ba75d0) has no setup: refused, the owner asked all the same. A lifter that is a copy still
  never lifts: its lift is its owner's, and the copy shows it by its owner's states. No hand-over by distance while the
  body is lifted, carried or thrown (handover). Logged: "a lifter of this game would lift it: player N asked for it",
  "offered to player N, whose lifter would lift it", "... kept (why)", "the setup of the lift of the copy ... let
  through". `TOTK_COOP_EN_TEST_SKIP=g` refuses as before. A runtime rebuild of both exes, no hook-list change;
  syntax-checked, not built or run. The test: the moblin or seniors place with the camp split between the two games
  (a Moblin of one game, its Bokoblins of the other); the throw is in both games' records, its body run by the lifter's
  game from the lift on.

**6.2's follow-ups.**
- A Moblin and a Bokoblin run by different games: written (the body handed to the lifter's game at the lift, above),
  not run.
- An owned lifter holding a body that a hand-over then makes a copy is not let go (only a copy lifter is).
- The dying copy's tail and the new owner's unarmed swing (the runs above); round 4's item 4 for the reading.
- The object mirror's rock (both seniors runs) and the spawn sync's 2 s settle for run-time spawns (round 4).
- Done, not run: the frame record once a game frame (above). A run on it settles the fast families' stutter.
- **Done in survey 7's round (the draws follow the word, below): a layer name's own draw 0.85 to 0.98 s after its owner's** (the survey's Bokoblin_Boss, Guard_Middle
  p347b5af4c2c31870, a step 6.1 name). Read: B, its owner, told verb 57 (Drawn) at 60066.30 and its AI drew the horn
  (slot 5) at 60067.91, 1.6 s on; A's copy drew by its own action at 60068.76, 0.85 s after its owner; again at
  60083.75 (A's owner) against 60084.73 (B's copy), 0.98 s; and two later owner calls (a put-away at 60094.1, a draw at
  60095.6) had none in the copy's game [read: both records and logs]. The checker counts a draw found only within its
  window, so these read as missing. To read: what the Drawn action waits on before its draw (its clip's event, or a
  query the copy answers late), from the copy's action lines with TOTK_COOP_EN_LOG_KEY on that lookout; whether the
  two later calls came under a verb the copy was not told. 6.1's tower lookouts drew in time, so it is not the name
  alone [guess: the Boss camp's lookout drew mid-alarm].
- `survey_b.txt` (the survey's) pauses B again at its 40 s as 310e0758's step6_b.txt did, so its copies run by B are
  judged over the take-over's first seconds only (round 4, item 1): the survey's owner should weigh moving it.
- The lift and throw themselves are not synced (item 2 above): R20's recipe (lift at once main+0x1ba75d0, throw
  main+0x1ba796c with the owner's vector) remains the starting point; with it, a copy would be thrown in its own game
  and arm its own thrown attack, and the fix above would then leave it (its owner states 6).
- What ends a bound state on a fall request (the let-go), and which Liftable state the second arming class (vtable
  main+0x368f210) is.
- A copy left in the thrown state keeps it: only its attack is ended. Taken back by a pause, it is an owner whose
  Liftable states 6 until the game leaves that state, if it does; what that does to its own game's AI is not read.
- The fix is tried only by a pause in a throw's flight; a run that times one (or a test setting that holds a throw
  until a pause) is open.

**6.1 done (2026-11-19, main 176f103d).** At the defaults (7f832d59: eight Bokoblin names in `act_default`, their
replays gated off) the lead's runs: `west` PASS, the camp `step4a_run.ps1` PASS (the dome NOT JUDGED), `tower` and
`cliff` FAIL on findings 176f103d showed were the checker's (copies judged while a game stood or loaded, a new
owner's put-away in its take-over second, a Turn clip's lag), with check.py re-run on their saved records then
PASS, and `west` still PASS. No FATAL in any. The rest of the Bokoblin line (Middle, Guard_Middle,
Guard_Junior_Cliff, Senior, Armor_Senior) runs its own actions by default with its replays out; the forms no
placement reaches stay off until a copy is judged. Next family: the Moblins (follow-up 1 above first).

#### 6.3 The Chuchus (2026-11-22, net-sim; from the take-over pops)

Why now: a Chuchu taken over mid-attack starts its attack again from the crouch, in the air, and dropped 2.95 m in its
first own calc (R73 addendum 4; "The take-over pops"). A copy outside the action layer never runs its owner's module,
so the module restarts at the take-over. A copy inside it runs the module with its owner, so it is already in its
owner's child and goes on.

1. **What their graphs have beyond the Bokoblin line** [read: R19's census tables, nodes_all_families.tsv and
   map_part*.tsv, joined with the node table and runtime/coop_enemy_act_deny.inc, 2026-11-22].
   - The family's four audited names are `Enemy_Chuchu_Electric_Junior` (F12), `_Fire_Junior` (F13), `_Ice_Junior`
     (F14) and `Enemy_Chuchu_Junior` (F22). They use 67 node classes; 13 are not the Bokoblin line's.
   - Denied already (four): ExecuteSpringOutEnemyDelete and OneShotGenericDeleteThisActor (actor delete),
     OneShotChemicalSwitchGenerator (its element generators, stated by the chg sync), and
     OneShotGameBalanceStartNewAttackInterval (GBClient).
   - Allowed, as B.41 keeps (nine), all on the copy's own body, clips, arming or effects:
     - ExecuteChuchuTackle (C1 and C2: its HighJump and JumpAttack plays and the body's flight);
     - ExecuteIceChuchuLandAttack (N5 and C9: an armed frost attack and its effect by key);
     - ExecuteSensorHitSetupAttack (N5);
     - ExecutePrepopup (N4: the body pulled by its velocity);
     - ExecuteModelChangeDynamicDisplayScale (model scale);
     - OneShotModelSetVisible (C13);
     - ExecuteLODHoldDisableCounter, ExecutePhysicsDisableCalcImpactIntensityAutoReset and
       OneShotConditionSetNoTrigSightDown (LOCAL).
   - So no new deny row. The interrupt and death modules are the Bokoblin line's shared ones (interruptdie,
     interruptfrozen).
2. **The layer on for them under a setting, no code.**
   - `TOTK_COOP_EN_ACT_FAMILY` lists act_default's eight names and `Enemy_Chuchu`. When set it replaces the default
     list (coop_enemy_act.c family_listed).
   - `TOTK_COOP_EN_ACT_VERBS=all`: unset, a name outside act_default is told only 131, 145 and 108.
   - The Chuchus keep their replays (en_act_replaces is act_default's only); their node-armed queue is left out while
     their copy runs an action, as for any family.
3. **Places:** the survey's Chuchu (two Ice Juniors, a Golem_Dark and a Keese swarm near), Zombie_Boss (the cave's
   Chuchus, an Electric among them) and Keese (a Fire Chuchu near) places.
4. **Pass condition**, the three places on a GPU slot with tonight's settings (`TOTK_COOP_EN_POSE_ALL`, `_PREPUSH`,
   `_MODELROOT`, `_EASE`, `TOTK_COOP_EN_TAKE_RESUME`, `TOTK_COOP_EN_HO_EASE`, `TOTK_COOP_EN_TEST_POSE`) and
   `TOTK_COOP_EN_TAKE_PLACE=1`, judged against the same places without the layer (the survey builder's gate runs):
   - a Chuchu's first action told and run on its copy ("the first action of a Enemy_Chuchu... is told to its copies");
   - refusals: no engine call refused under a Chuchu copy's action that nothing carries;
   - plays: each copy's command the owner's in 95 % or more of frames, and no plays answered that the copy did not
     make;
   - arming: 95 % or more with the owner, 5 % or less without;
   - effects by key: each owner's matched in the copy's game;
   - drawn pose: no worse than the place's run without the layer;
   - the take-over: a Chuchu taken over mid-attack continues its owner's child (first_frames.py: no first-frame step
     over 0.3 m beyond its motion), counted, with none taken mid-attack said so.
5. **Run** (build/chu-act, 9bf34428 on main, slot 1; the Keese place at 59.3 and 59.5 fps, judged; Chuchu at 51.9 and
   53.8, Zombie_Boss at 54.2 and 55.0, read only).
   - The layer ran for them: each place logged a Chuchu's first action told to its copies, Ice Junior, Electric Junior
     and Fire **Senior**. The Senior is not one of R19's audited names (F12 to F14 and F22 are Juniors); its graphs
     are not read.
   - Refusals: 2 engine calls, both a Shooter's prepare by a Chuchu_Electric copy in verb 131, which the shot replay
     carries (prepares stated and made). None that nothing carries. **Pass.**
   - Plays: every Chuchu copy's command its owner's in 100 % of frames, phase p95 0.018 to 0.040 s. **Pass.**
   - Arming and effects: no Chuchu armed frames or effects by key in these fights' records, so not judged.
   - Drawn pose, streamed frames: p95 0.016 to 0.096 m, 0 or 1 over 0.15 m per copy. **Pass.**
   - The take-over, the case this step is for:
     - Keese: 26 take-overs, the Fire Senior's 5 while it moved 3 to 8 m in their 3 s, each going on. Its first
       frames stepped at most 0.05 m. **Pass** on the step. Read later (item 6): all five were in its looping move
       clip 22ccd730, not its attack's clips, so none was mid-attack.
     - Zombie_Boss: 19 take-overs, none over 0.3 m.
     - The Chuchu place's one over 0.3 m (0.80 m) is its Zonau_Golem_Dark, which is not in the layer.
   - **Fails: stutter at two copies' first frames.**
     - The Fire Senior's copy in B jumped 0.99 m on its first frame at 889. First read as the old owner's ease at a
       fast take-over; the survey builder's read corrects it: B has no row of that actor before frame 2741, its log
       says "this game's actor is its copy (the actor appeared)" after B's world stood, and the next frame put it at
       the stream 0.99 m off, while A's rows move about 0.02 m a frame. It is a new copy's first state, the same snap
       as the Electric's below (fixed in main by e7cc749d, a new copy put at its owner's state before its first draw).
     - An Electric copy in A jumped 1.03 m on its first frame at 531, with no take-over logged then. Not read.
   - Kept behind the family setting, not in act_default: two places are unjudged on fps, the Senior's graphs are
     unread, and the old owner's step at a fast take-over is open.
6. **The open items read, and the two places again** (build/chu-act2, f8926e2e, slot 2, 16:21 to 16:27 EST).
   - The Fire Senior's graphs: its 20 AI files (the root graph and every module it loads) are byte-identical to the
     Fire Junior's, which R19 audited (F12 to F14, F22). Nothing new to read or deny.
   - The Electric copy's 1.03 m at 531: the step is on the copy's first record frame (frames since its put -1, then 1,
     the frame after "the actor appeared"), with no take-over. It is a new copy's first state put on it while its
     owner moved, the snap the pose-packet builder is fixing; not the layer's.
   - Zombie_Boss at 59.4 and 59.5 fps, judged: every copy's command its owner's in 99 to 100 % of frames; streamed
     pose p95 0.026 to 0.029 m; 24 take-overs, none over 0.3 m; one engine call refused, a Shooter's prepare by an
     Electric copy in verb 131, which the shot replay carries. **Pass** on these. **Fails on stutter** at three copies
     in A, each on its first record frame after the actor appeared (two Electrics 1.03 and 1.39 m, a
     Zombie_Boss_Junior 0.56 m): the same new-copy snap, not the layer's.
     Of its take-overs 5 are Chuchu_Electric ones, all going on, one while it moved 8.6 m in its 3 s; those in the
     record were in Wait (0bd501c0) or the move clip 22ccd730, none mid-attack. The Electric copy's own Shooter
     prepare came after its owner's replayed shot in B's log, so its module was not ahead there.
   - Chuchu at 51.1 and 52.6 fps again, as in chu-act (51.9 and 53.8): the place itself runs under 58, so it is read
     only. Command the owner's in 98 to 100 %. Its three counted findings:
     - An Ice Junior copy (p7351dfa, run by B) armed without its owner, from 29490.57 to 29491.63, where its owner
       armed in HighJump from 29491.13 (most of the owner's arm fell in A's stand). It is the action layer, not the
       checker. A's log: the copy's own node armed it (main+0x2444e70, about 40 calls in that second), at the end of
       its crouch clip JumpAttackStart_A, while its owner at T was still on the ground (the stated places rise only in
       HighJumpStart, from 29490.51). Its module, ChuchuIce.action.basicattack (verb 131; node 8 an Element_Sequential:
       10 the crouch, ExecuteASPlay; 12 the jump, two OneShotASPlay and OneShotPhysicsCctJump; 16 in the air until
       QueryPhysicsCctIsPreLand; 32 ExecuteChuchuTackle with ExecuteSensorHitSetupAttack, the arm), went through 12
       and 16 at once and armed in 32 about 0.55 s early. The layer gives the copy's controller its owner's move state
       at T every frame ("given its owner's"), and at that moment the owner's was still the ground's, so the in-air
       wait passed [inference: the query was not read]. In chu-act the other Ice copy armed 55 ms after its owner,
       late in HighJumpStart: there the owner's air state at T came first. (First read here as the copy's clip run
       past its owner's to an arm event; Chuchus are armed by nodes only, coop_enemy_arm.c, so that reading was
       wrong.) Open, with the lead: how a copy's own module is kept to its owner's.
     - The other Ice Junior (p18bd6337): drawn pose p95 0.15 m, against 0.05 m in chu-act and gate6. Not read.
     - The stretch of an enemy standing with a moving clip is the Zonau_Golem_Dark in A, outside the layer.
   - So at the two judged places (Keese, Zombie_Boss) the layer passes on plays, pose and refusals, and what fails
     there is the new copy's first-state snap (both copies' first-frame steps, the Senior's 0.99 m too), not the
     layer. Not passed: no Chuchu was taken over mid-attack at any place, so the case this step is for is not shown;
     no Fire Chuchu armed as a copy in any record, so its own-node arm, the Ice's above, is not judged; the Ice
     Juniors' one place runs under 58 fps and shows the copy's module ahead of its owner's.
   - The runs let in every name starting `Enemy_Chuchu` (TOTK_COOP_EN_ACT_FAMILY matches prefixes, coop_enemy_act.c
     family_listed), so sizes no run met were let in too; act_default takes exact names, and a name there is told every
     verb without TOTK_COOP_EN_ACT_VERBS (verb_listed), so adding names leaves the Bokoblins as they are.
7. **The new-copy put, Zombie_Boss again** (build/chu-snap, main e7cc749d merged, slot 2, 16:43 to 16:46 EST; no
   pass condition was written before it: the question was only whether the first-frame steps went). At 49.2 and
   50.8 fps, so not judged. A logged 13 new copies put at their owners' places before their first calc, an Electric
   among them 1.02 m from where its game made it, others 0.00 to 0.36 m; B none. No first-frame stutter finding is
   left (stutter max 1.14x, against chu-act2's three at 0.56 to 1.39 m).
8. **The copy's module kept to its owner's** (from item 6's Ice arming; the lead chose this, 2026-11-22). The cause:
   a copy's own module advances on its own frames (its clip's end, its own queries), so it can run a child ahead of
   its owner's. The fix: the copy's module Sequential does not move past the child its owner's is in, and moves on
   when its owner's has. Read first (research R74, the Sequential's advance), then built.
   - **Places** (the Chuchu place runs at 47 to 54 fps): `tools/coop/survey_places.ps1` Chuchu_Fire, F-2 797 280
     -2374 in the Lost Woods, two Fire Juniors, and Chuchu_Ice, D-7 -1330 250 2010, two Ice Juniors; neither with
     another enemy within 60 m [read: the map's Banc files].
   - **The places' check, before the fix** (build/chu-place, this branch, the layer on for the Chuchus as in item 4,
     the run's question only whether the places serve): each runs at 58 fps or more in both games, and at each a
     Chuchu copy shows its owner armed (owner armed frames counted for a copy). The copies' arming figures are kept
     as the before for the fix.
   - **The check** (build/chu-place, c25b05a5, slot 2, 16:59 to 17:05 EST):
     - Chuchu_Ice serves: 59.7 and 59.8 fps, and all four copies (two Juniors, each copied both ways) have their
       owner's arming to judge, 67 to 206 owner armed frames each, with their own node arming them ("the copy ... 's
       own node arms an attack" in both logs). The before: three copies armed in 100 % of their owner's armed frames
       and one (p8e4ae24a1a176712, run by B) in 65 %; none armed without its owner. Also one stretch of an enemy moving
       with its clip standing in the game that runs it, not read.
     - Chuchu_Fire does not: A's Link fell 149 m below its put at 41 s (the put is not on the ground there), and both
       games ran at 54 fps. Another Fire place is to be found; the Fire Juniors' basic attack arms by the same tackle
       node as the Ice's, so the Ice place judges the fix.
   - **The fix** (`runtime/coop_enemy_seq.c`, `TOTK_COOP_EN_SEQ=1`, off by default; message 100 ENM_SEQS, latest-only):
     at each update of an Element_Sequential node (main+0xa82ffc, hooked) of an enemy the layer runs, the owner notes
     its running child, and states each such node at phase 0 with the child's slot, the one before and the stamp of
     the change (as ARMS states its runs). The copy, at its own node's update, with its owner's at T: further on, one
     child on by the node's own set-child call (main+0x244be0, as its update makes it); its own child finished and its
     owner's not further on, the update run under flag bit 13 (no move on) with bit 27 clear, both put back at the
     next update. Its owner not in the node at T, or no statement within 0.5 s of T: the game's own. A hold over 2 s
     lets go and is logged. [read: R74; the lifted node tick tests bit 27 with bit 21, and the set-child call leaves
     the old child, writes +0x1e and makes the new one]
   - **Pass condition** (build/chu-seq, the Chuchu_Ice place, the layer on for the Chuchus as in item 4, at 58 fps or
     more in both games; the same build with `TOTK_COOP_EN_SEQ` off, then on, at 0,0,0 and at 100,20,1):
     - the hook works where it should: its first lines name a Chuchu's actor and `ChuchuIce.action.basicattack` (the
       actor path of R74 5), and with it on the copies' counts show held updates or moves on (a clean run with
       neither says nothing of the fix);
     - arming: every Ice copy with its owner armed in 95 % or more of its owner's armed frames and without it in 5 %
       or less, on, at both links, against off's;
     - no hold let go (the 2 s line), no loop-guard line, and no FATAL;
     - plays, pose and take-overs no worse than off's; take-overs mid-attack counted, none said so.
     - Before act_default takes any name with it on: the Bokoblin west camp with `TOTK_COOP_EN_SEQ=1` no worse than
       off (their Sequentials ran free when they passed).
   - **The run** (2026-11-23, net-sim at 303da42c's build, tools/coop/chu_seq_test.ps1, one slot): build/chu-seq,
     four cases in this order. Its question is the pass above.
     - off0: TOTK_COOP_EN_SEQ=0 on this PC's link;
     - on0: TOTK_COOP_EN_SEQ=1 on this PC's link;
     - offnet: TOTK_COOP_EN_SEQ=0 at 100,20,1;
     - onnet: TOTK_COOP_EN_SEQ=1 at 100,20,1.
     The Bokoblin west camp check comes after, only if this passes.
   - **Result (judged, FAIL; 59.8+ fps in all four, no FATAL).**
     - The hold engaged: 222 to 226 held updates and 22 to 27 moved on, none let go, no loops.
     - Copies arming under 95 % with their owner: 1 off and 0 on at 0,0,0; 4 off and 0 on at 100,20,1. The hold
       cures the copy that arms too little.
     - Copies arming over 5 % without their owner: 1 off and 1 on at 0,0,0; 1 off and 3 on at 100,20,1. The hold
       makes more copies arm without their owner on a delayed link, so it fails its pass.
     - Counted findings: 3 off, 1 on at 0,0,0; 6 off, 4 on at 100,20,1.
     - TOTK_COOP_EN_SEQ stays off and out of the play build. Not read yet: why a held copy arms while its owner
       does not at 100 ms. [guess: the hold lets the copy's child run on its owner's T, but its arming node runs on
       the copy's own clip, so a 100 ms late move-on lands inside the owner's next arming window]
     - The Bokoblin camp check and the off-cost check are dropped for now (the lead's work plan, 2026-11-23).
   - **What the hook costs with the setting off** (the lead's ask, 2026-11-22: main+0xa82ffc is hooked in every game,
     and every graph's Sequential goes through it). The Bokoblin camp (the survey's Bokoblin place), one pair alone,
     `-Perf`, the same settings, twice back to back: a build of the same tree without the hook (the runtime as of
     5639888b, build/v143-nohook) and this one with `TOTK_COOP_EN_SEQ` unset. The hook costs real time if the mean
     frame time outside the fight is 0.3 ms or more above the build without it in either game, or that build holds
     58 fps where this one does not. If it does, the hook's early test moves before the dispatch (or the hook goes
     behind a build flag) before it merges.
   - **The run** (2026-11-23, tools/coop/offcost_test.ps1, one slot, survey.ps1 -Family Bokoblin -Perf; its question
     the paragraph above).
     - Two builds of one tree, net-sim at the same commit: build/v143, the hook in; build/v143-nohook, made with
       --runtime build/rt-nohook/runtime, whose coop_hooks.h alone lacks main+0xa82ffc.
     - run_pair.ps1 links the slot's game folders from COOP_RUN_SRC when set (build/v143 by default).
     - The order: the build without the hook, then this one, back to back. Each game's mean frame time from the
       "coop: perf" windows before the strikes (windows 2 to 5, about 20 to 60 s), against the other build's.
     - The hook costs real time if it is 0.3 ms or more higher in either game, or the build without it holds 58 fps
       where this one does not.



### Survey (2026-11-19): every overworld family as the sync is today

Converting the families one by one, blind, is too slow for some 30 of them. The tester agreed to survey them first:
one short scripted two-game fight per family at the defaults, judged by the existing reports, then fix only what
fails, the commonest failure first. Run once on bf7ae5cb (2026-11-19, 05:10 to 06:25 EST, the lead), then the harness
changed (below); not run again.

- **The run:** `tools/coop/survey.ps1` (`-Family <f>` one family, `-Plan` the list and the time only, `-Rejudge` the
  kept records again). Per family it calls `step6_run.ps1` with the family's puts (its new `-PutA`, `-PutB`,
  `-Names`, `-Counted`, `-Keep` and `-Rejudge`; its six places run as before) and `survey_a.txt` / `survey_b.txt`:
  - an Earthwake each on the camp save's start spot, as step 6's runs do;
  - both Links put by the group, B 21 s, A 26 s;
  - a pause each (A at 32 s, B at its 50 s);
  - B walks in at its 60 s for 1.2 s;
  - both swing at whatever stands in front (A from 66 s, B from 62 s);
  - a second pause each after the fight (A at 90 s, B at its 114 s), so each game pauses once while it runs the place's
    enemies, whichever claimed them first. `step6_run.ps1` judges each game's pause case on either of its two pauses.
  - Each pause comes 20 s or more after the take-over before it, and the fight about 10 s after one, so a new owner's
    first seconds overlap no pause and no blow. Until the second run the first pair was A's 37 s and B's 40 s, which
    left B 6 to 9 s with what it took: the Bone Moblin's six findings below. The run needs about 125 s of A's clock,
    so `-Seconds` is 160.
- **Defaults:** no `TOTK_COOP_EN_*` set (any in the shell is removed), so the Bokoblin line runs on the layer and
  every other family on its replays. About 3.2 minutes a family, 23 families, about 75 minutes in all.
- **By hand:** `tools/coop/play_family.ps1 -Family <f>` opens both games for the tester's own play at a family's place
  (play_two.ps1 on the camp save, its saves given again each start; each Link put at its survey spot at world second
  20; `TOTK_COOP_ELEM=1` and no `TOTK_COOP_EN_*`, the family's own survey setting only with `-SurveySettings`), prints
  what to try there, and keeps the play's records in `build/sessions/<start time>` with both reports. The places are
  the survey's own table, `tools/coop/survey_places.ps1`, which survey.ps1 reads too.
- **The fight (since the tenth run):** the swings landed nothing before (the tester's and the lead's reading of the ninth run): every family's record said "Link
  on an enemy, in its player's own game: none", the put leaving each Link facing +z, and in six families no enemy
  struck a Link either. So no run had judged a player's blow on the other game's enemy (its damage, flinch, ragdoll,
  death and kill across the games). Each Link is now put beside the nearest of the family's enemies, facing it, 0.2 s
  before each of its scripted swings (`TOTK_COOP_TEST_STRIKE`, A from 65.8 s and B from 61.8 s, every 0.8 s, at the
  family's `reach`, 1.8 m when not given), rather than locked on with ZL: a lock-on takes whichever enemy is nearest,
  of any family, and leaves the closing to the stick, and neither could be checked without a run. A run is NOT JUDGED,
  never PASS, unless check.py's "Survey counts" show, by the family's names: at least 2 blows of each game's own Link
  landed in its own game, at least 1 blow of the family on a Link, and for a family marked `dies` one death seen in
  both games. The summary line ends with those counts ("fight: ..."). Families whose enemies fly or swim under the
  sand (`nofight`: Keese, Toby, Wizzrobe, Zombie_Boss's Moth Gibdos, Sandworm) can land blows only when they come down,
  so the line says why when theirs are missing [guess: whether they land is for the next run to show]. The `reach`
  and `dies` values are guesses from the bodies' size and the small enemies' life, not read.
- **The strike check (one Bokoblin run on 23f0dbf5, the lead's; read from its record):** the strike puts worked (a put
  1.8 m from a Bokoblin, facing it, every 0.8 s in both games), yet no Link blow landed (A none, B none; the family on a
  Link 76). Both Links were bare-handed: the Earthwake's set-up, R held 1 s at A's 17 s and B's 8 s, throws the sword
  (the audit's hands read 5, then gear slot 0 "-" from A's 18.8 s and B's 9.5 s, for the rest of the run), as the
  Earthwake, the unarmed special attack, needs the empty hand. Each later tap of Y then began an unarmed Earthwake
  charge ("this Link's AS command is DotonCharge" at each tap, then "not a Doton one") and swung nothing; the stand-ins'
  frame records carry no weapon all run. A Link's blow is recorded in its own game whether the enemy is a copy there or
  its own (the hand plays' records: blows on copies and owners alike, with the sword drawn, hands 5). So
  survey_a.txt and survey_b.txt no longer throw the sword before the put: the taps from 66 s and 62 s find it sheathed,
  the first draws it and each swings [the draw by Y is the game's control, not shown by a record yet]. The Earthwake
  comes after the swings (R at A's 85 s and B's 81 s, Y held 2 s two seconds later), before A's second pause; one
  broken off beside the enemies is listed in the verdict, not asked (a burst whose grave the other game did not shoot
  is still a FAIL). What the next run shows if the blows land: no "DotonCharge" in the swing windows, the audit's
  hands 4 or 5 with Weapon_Sword_168 in gear slot 0 through them, "contact on the copy of ... kept: attacker
  Player... (this Link)" lines and "this player took N life from the copy of ... (a contact kept on it ...)", and
  check.py's "Survey counts: Link blows landed ...: A: Enemy_...=N; B: Enemy_...=N".
- **The eleventh run (on a2372f2c, read from its records, 2026-11-20):** blows landed in most families and the hit
  ledger balanced; 1 PASS (Zombie), no FATAL. What did not:
  - *"ghost" in six families* (Giant, Golem, Golem_Fort, Golem_Little, LikeLike, Sandworm) was the audit's line
    "ghost: not judged (an older record ...)": neither game sent any object in those runs, so nothing was judged and
    no ghost was found in any family. sync_audit.py now says "neither game sent ..." for such a record.
  - *The fights not judged, by the records:* **Golem_Little**: B's Link slid down the slope after its put, and every
    strike put was refused, the nearest Pebblit (B's own) 3.6 m above it, while a copy 1.1 m below stood 21 m off (the
    strike setting now passes over one too high for the nearest lower one). **Zonau_Golem** B, the same 23 refusals:
    B's walk at its 60 s took it off the ledge, 14 m down between its 61 s and 61.9 s (survey_b.txt walks no more: the
    strike puts from 61.8 s bring it in). **LikeLike**: both Like Likes stand on a rock shelf 3.5 to 3.8 m above the
    gully the Links stand in (A's picture at 66 s); B's one put at 1.8 m dropped it back into the gully and the rest
    were refused, A's all 23; no record shows ground at the shelf's height, so no put there is offered [open: a place
    on the shelf, to be read from the map]. **Golem** (and Golem_Fort, a FAIL with the same 0 and 0): no contact of a
    Link on the Talus is recorded in the 23 swings of each game, and its life fell only twice (380 to 372, once in each game, sent
    or taken with no blow record): a Talus takes a blow only at its ore, which the checker's blow records never
    showed; the swings from the ground reach its rock. **Giant**: the Hinox, asleep, woke at the swings (A's 66.6 s),
    changed owner five times between A's 69.1 s and 82.2 s by the struck rule (each game's Link struck it, put 4.0 m
    from it as the other was, so each game handed it on 3 s after taking it), and from about 72 s played
    Notice to the end in both games, its frame running on to 1938 while its life fell 600 to 464, never arming an
    attack: an enemy finding, the follow-up "a Hinox taken over while it wakes" below, not hidden by a setting. **Keese** and **Toby**: the
    nearest Keese stood 3.6 to 7.5 m above the Links (one 1.6 m above, farther off, was not tried), the Aerocuda 60 m
    off. **Moriblin** (a FAIL with 0 and 0): its Moblin died at the
    camp's barrel bombs: A's went off at B's 24 s, set off in both games, and it burned and died there (what set
    them off in A is not read), so no Moblin lived within 25 m of either Link at the swings. **Chuchu** (a FAIL
    with 0 and 0): the two Chuchus beside the Links died by 36 s, each just after its own blow on B's Link (no life of
    theirs sent or taken as a player's hit); the four left were 45 to 67 m off. **Sandworm**: no Molduga
    stood within the search's 25 m at 33 of the 46 strike times (it swims under the sand), and 4 more found it above. These stay NOT JUDGED, never PASS, as the
    survey's rule says.
  - *attack-effect-missing in 11 families* (each a Link's PlayerShockWave not shown about its stand-in): the stand-in
    made none. The Player's EquipmentUser shoots the wave (facts/player.md 8, "The shockwave"), and the waves read came
    as a Link landed after a strike put lifted it 0.3 m mid-swing [likely an airborne attack's landing wave, which a
    player gets from any jump attack; the owner now logs the AS command running at each shot]. `coop_players.c` "The shockwave": the owner
    notes each shoot request on its Link's Shooter for the PlayerShockWave row (the Shooter hook main+0x1bfbaa4,
    already on the enemy list: no hook-list change) and sends the latest with a count (NetState.wave_*, 24 bytes); the
    other game makes the same EquipmentUser call on the stand-in, with the owner's scale and attack type, only when the
    stand-in's Shooter has the row, and its EquipmentUser, slot-0 weapon and parameter table have three of the fields
    the call reads unchecked (one more, the default AttackParam call's return, is not read). The
    stand-in's wave is told from this Link's own by its pool in the audit, and its hits on enemies are taken out like
    the grave's. `TOTK_COOP_WAVE=0` turns it off. Not built or run. What shows it working in the next run, per game
    and its Link: the owner's "coop: wave: this Link's PlayerShockWave N at ..." lines, its audit's PlayerShockWave
    "fx", the other game's "its owner's PlayerShockWave shot from its stand-in ... (answered 1)" lines and that
    game's PlayerShockWave "fx_near" for the owner, the four counts equal and above 0, and no attack-effect-missing
    for PlayerShockWave. No "fx" at all with "fx_near" present means the pool test took this Link's own wave for a
    stand-in's (the "neither ... told by distance" line says so); a "not shown: ..." line names what the stand-in
    lacked.
- **A player's hits judged:** check.py's per-second life check cannot show a lost or a doubled hit: a copy's life is
  written from its owner's, so both games agree again within 1.5 s either way. It now keeps a ledger per enemy: the
  life all games sent for it as their players' hits ("this player took N life from the copy of ...") against the life
  its owners took ("another player's hits take N life from ..."). Less taken is a lost hit, a FAIL, unless the enemy
  died (a hit after the death is not applied, by design). A sent loss with no blow of that player's in the 2 s before is
  listed as such (the element sync's double or the copy's own world, the written follow-ups). The copy's flinch, ragdoll and death after a
  hit are the per-second "ragdoll", "dead" and "anim" checks, and a kill shows in "deaths seen in both games". Judged
  on four eighth-run records, the ledger balances (a captain construct's 3 and 6, a Lizalfos's 10, a Guard Bokoblin's
  3), and all 68 kept records of the first to eighth runs read no Link blow landed in either game.
- **Needs a rebuild of both exes** for the strike setting (`coop_notices.c`, `coop_enemy_copy.c`; no hook-list change),
  syntax-checked, not built or run; the survey's runs need it. check.py and the harness need none.
- **Two pairs at once** (the tester's decision, 2026-11-20): `survey.ps1 -Parallel` splits the families by their last
  run time (`took.txt`) between pair 1 (`build143`, `build143b`, port 41900) and pair 2 (`build143c`,
  `build143d`, port 41910, tag p2), starts pair 2 once pair 1's games are up and 32 GB are free (physical and
  commit; else after pair 1, said so), and merges the halves' `summary-pair1.txt` and `summary-pair2.txt` into
  `summary.txt`. `-Pair 1|2` runs one half. Every survey run's games use lower test graphics (`run_pair.ps1`:
  1280x720, render scale 50, shadow map 512; `-FullQuality` the game's own; the frame limit untouched), and each line
  ends with "load: ..." (fps, frames over 33 ms, GPU time with `-Perf`, peak commit, the family's largest lag,
  stutter and phase). `-LoadCheck -Families a,b` runs the families one after another at full and at low graphics and
  then in two pairs at low, with TOTK_TRACE=perf, and prints each family's load line per round, before the split is
  trusted. Not run yet.
- **Special moves forced** (the tester's list, 2026-11-20; `survey.ps1 -Cases <names|all>`, `survey_places.ps1`
  `$specials`): each case runs at its family's place with its settings and is NOT JUDGED, never PASS, unless its proof
  holds: the move's commands (a regex of the "coop: en: pos:" lines) played by the enemy's owner in one game and by its
  copy in the other, and for some a log line. `TOTK_COOP_TEST_VERB` (`coop_enemy_act.c en_test_verb`) asks the game that
  runs an enemy for an action verb with the game's own request, from its pre-calc; `TOTK_COOP_TEST_STRIKE` takes
  `,<up m>` to put a Link on an enemy's back. The cases: **lynel-charge** (RushAttack 0x85; proof RushAttack),
  **horriblin-hang** (JumpToCeiling 0x10; proof WaitRoof: proved on the eleventh run's kept record by a re-judge, owner
  and copy in both games), **talus-ore** (each Link put 9 m up, on its back; proof a damage command and the life its
  copies lost) [guess: the ore stands there], **likelike-swallow** (a Like Like made between the Links' spots at the
  Aerocuda place, each Link put 1.5 m in front; proof any Eat command past EatSearch, EatAttackStart and EatAttackFail)
  [guess: the ground there and the swallow's names], **molduga-bomb** (three Zonai time bombs beside A's Link, then
  RushAttack; proof Eat, InsideBomb, Confus or Down) [guess: that a time bomb is what it eats]. Not forced: the Hinox's
  eye (no setting chooses a blow's kind, and a sword does not reach the eye). Whether a forced verb holds against the
  scheduler's own request of the frame is not read. These cases show the move happens and both games show it; that the
  move is carried right (a swallow's seat, an ore hit's reaction) is what each run then reads.
- **The Horriblin's early arm** (read by a reader, research enemy/moves Horriblin-hang-arming; the eleventh and twelfth
  runs' records): not the hang. The Horriblin struck from the floor, and its copy armed another clip, 0.57 s before
  its owner: the owner Attack_Lsword's window (TwoHandWeaponBasic, type 17, clock 38 to 43), the copy the upside-down jab
  (ThrustWeaponBasic, 20, at 19 to 24) [the jab a guess: the only clip with that window]. The clip of a command is picked by
  the animation blackboard's HorablinMovingType, which only an AI node sets (OneShotHorablinChangeMoveType,
  main+0x25394a8, with the form beside it) [read]; a copy runs no AI, and in every failing attack the copy's game had last
  run the enemy on the ceiling. Fixed, not built or run (`coop_enemy_copy.c` mv_of, mv_write): the game that runs a
  Horriblin states the value (EnState.mv, read back from its form: 0 default, 1 Hanging, 2 Creeping, 3
  HangingUpsideDown), and the copy's game sets it on its copy with the node's own setter before its clips are played, and
  on an enemy it takes over. Its log: "coop: en: move type: ... given its owner's HorablinMovingType N". The 10.5 m jump is
  the copy's first frame, made at the placement while the owner's had already dropped 7 to 12 m at its load: a checker
  count (`error max`), not a sync fault [seen]. The checker does not compare an armed window's type (open: it would have
  named this at once).
- **Records:** `build/survey/<family>`, with step6_run's output as `run.txt`. One line per family goes to
  `build/survey/summary.txt`: place, verdict, counted findings by kind, other families' findings, refused calls,
  FATAL.
- **What counts:** a finding counts when it names one of the family's names. A run that did not exercise the family
  is NOT JUDGED, with the reason: a put that gave up or fell, no judged copy of the family, no pause judged, an
  Earthwake broken off, or the checker's own NOT JUDGED (no copy moved 2 s, nothing armed, no blow). A fault of the
  sync is a FAIL, wherever it is. A Link's death is noted on the line and does not change the verdict. A Link that
  fell off the place makes the run NOT JUDGED, its counted findings listed on the line, as `step6_run.ps1` lists them. A fall
  from the fallen game's 85 s on, after both games' swings, is judged on the record up to 3 s before it.
  A family marked as standing (a Like Like: it stays on its spot) is "PASS standing" where the checker's
  only NOT JUDGED is that no copy moved, the record shows the fight (an owner's armed frames its copy armed too,
  95 % or more, or blows on a Link that were all shots) and each copy stood within 0.5 m of its owner; its lag and
  stutter are not measured.
- **The places [read: the map's Banc files of the extracted RomFS, surface tiles and sky islands]:**
  - Only placements without `IsLevelSensorTarget`, and none with a Presence. The first build took a Presence with
    `IsNegation` true ("until a quest is done") as present; the first run showed the opposite for
    `SageOfGerudo_IsCompleted_Exp`: the Gibdos and Moth Gibdos with `IsNegation` true never appeared, while two
    Bokoblin_Senior and three Lizalfos with `IsNegation` false on the same flag did. So the camp save is past the
    Gerudo sage's quest [read from the run, not from the save].
  - A is put 4 m from the named placement (6 to 15 m for the big ones, 2.5 m for the Like Like), on its -z side unless
    an object stands there. B is put 4 m farther and 4 m aside.
  - Each put's height is 1 m above the median height of the objects placed within 8 m, or above the enemy's own
    placement where none are or where that is higher (the Gibdo and Like Like places) [guess: no ground height is
    read; a fall shows as the run's FELL].
  - B's walk heads at the group only where B is on its -z side [guess: a put leaves the Link facing +z].
  - The camp save is morning (tod about 25400 s), so night forms are taken from their AllDay placements.
  - The selection scripts and their output are in the session notes (`survey-scripts`), not in the repository.

| Family | Place | Judged | Note |
|---|---|---|---|
| Bokoblin | `west` camp, -447 132 622 | the Middle, the line's names | step 6.1's place; on the layer |
| Bokoblin_Boss | F-7 567 200 2396 | a Boss_Middle | four Middles and an Armor_Middle by it |
| Bokoblin_Bone | F-2 740 285 -2395 | three Bone_Junior_AllDay | the Lost Woods [its fog unread] |
| Moriblin | `moblin` camp, -445 127 1120 | the Middle | 6.2's place, here on its replays |
| Moriblin_Bone | F-2 208 282 -2273 | two Moriblin_Bone_Junior_AllDay | the Lost Woods |
| Lizalfos | I-6 3803 433 1675 | Middle, Guard_Middle, Ice | |
| Horablin | H-6 2232 144 1524 | two Juniors | hanging under a rock shelf; both Links on the floor below, where B fought in the second run |
| Lynel | D-4 -1554 215 -139 | a Junior | both Links 8 m in front of it (it faces +z), B 2.5 m beside A; distance hand-over off |
| Giant (Hinox) | E-3 -742 187 -1263 | a Junior | |
| Golem (Talus) | J-2 4063 256 -2973 | a Junior | its arms and weak points listed, not counted |
| Golem_Fort | `cliff`, -110 145 798 | Golem_Fort_A | woke and was judged in 6.1 |
| Golem_Little (Pebblit) | B-3 -3643 292 -1121 | four | both Links on the Pebblits' +z side, off the -z drop |
| Sandworm (Molduga) | A-7 -4797 133 2800 | one, on a rail | desert heat by day; B put 2.5 m beside A |
| LikeLike | I-7 3222 161 2640 | two Plane, 26 m apart | A 2.5 m in front of one; standing |
| Zombie (Gibdo) | B-7 -3544 108 2655, by a Gibdo nest | three Juniors, no Presence | desert heat by day |
| Zombie_Boss (Moth Gibdo) | the cave Cave_GerudoDesert_0044, -2495 70 3724 | two | a cave put [unproven]; a Bubbulfrog, Chuchus, Keese and Pebblits in the cave |
| Chuchu | Great Sky Island 694 1593 1448 | two Ice_Junior | |
| Keese | F-2 728 290 -2315, the Lost Woods | three AllDay | |
| Wizzrobe | D-4 -1558 128 -529 | an Electric | |
| Treant (Evermean) | H-7 2368 335 2664 | three Dummies | both Links on the +x side, off the west slope |
| Toby (Aerocuda) | H-6 2738 224 1193 | one | |
| Zonau_Robot | G-7 1984 299 2502 | two Middles | both Links 10 to 12 m +x of them, off the -x and -z edges; B 3 m +z of A, off a hole; distance hand-over off |
| Zonau_Golem | Great Sky Island 816 1670 1456 | two Juniors | |

**After the first run (2026-11-19, on bf7ae5cb; harness only, not run again):**

- **"Missing A's pause"** at eight places (Octarock, Chuchu, Keese, Golem_Little, Wizzrobe, Zonau_Golem, CaveMaster,
  Drake), and NOT JUDGED on a pause at Giant, Zombie and Zombie_Boss. A's pause at 37 s held none of the place's
  enemies: B had claimed them, and A offered none (Wizzrobe, CaveMaster, Drake) or only enemies away from the place
  that B's world no longer held, which B let rest (Octarock: an Octorok 80 m off; Chuchu, Keese, Zonau_Golem,
  Golem_Little: Lizalfos, constructs, a Keese swarm and a Like Like). That is the case step 6.2's moblin runs found. The second
  pauses above answer it. B's comes some 30 s after it takes A's enemies, not in the take-over's first seconds
  (`step6_b.txt` says why); the first pair, A's 37 s and B's 40 s, still leaves B 6 to 9 s with what it takes.
- **Moriblin's NOT JUDGED on A's pause** was the script's: A took six enemies by distance in the second before its
  pause, after its last table line, which still said none, and offered all six as its world stood. `step6_run.ps1`
  now counts a pause's enemies as the most of that table line and the enemies offered as the world stood.
- **No fight:**
  - At **LikeLike** the checker had no armed frame: the two Electric Like Likes stood still and shot A's Link 18
    times (the 18 blow contacts). A was put 5 m to their +x side, facing +z and not them, and B walked past.
    A Like Like arms by both the animation's poll and AI nodes (`facts/enemies.md`), so a plain one met close is
    expected to arm [guess: not run].
  - At **Zombie** and **Zombie_Boss** no Gibdo appeared (the Presence reading above).
  - At **Assassin** no Yiga appeared. The nine without a Presence are the Tribune disguise event's
    (`Tribune0N_Assassin_*`).
- **The Yiga [guess]:** every other Yiga placement on the surface, the sky islands and in the caves waits on a
  `DisguiseAssassin` flag (130 on the surface, 6 in a cave), or stands where an `Npc_Assassin` and the cave's or the
  hideout's event actors do (`AssassinBranch_Cave_RoomNG`, `AssassinSecretBase_*`). That leaves the B-6 group
  outside the hideout, with an army manager (`Army_GerudoAzitoOutside`) beside it. If no Yiga appears there either,
  `Assassin` joins the families left out: no Yiga stands as an enemy at load.
- **Expected NOT JUDGED on the rerun, places not changed** (the checker's records of the first run; each was a FAIL
  on the pause, which hid it):
  - **Chuchu** and **Keese** (both F-7): no actor of the family appeared in either game, and nothing in the logs names
    one; why their placements did not load is not read.
  - **CaveMaster** (I-4): both Links fell 300 to 500 m after the put, and no Bubbulfrog appeared.
  - **Octarock**: both Octoroks stayed in `HideWait` with the Links 5 to 9 m off, nothing armed and no blow. An
    Octorok's arming is among the 22 not found (`facts/enemies.md`), so "nothing armed" may stay.
  - **Horablin**, **Zonau_BlockMaster**: no armed frame and no blow; the Flux Construct stood in `BreakDownToCube`.
  - **Drake**: two blows, no armed frame.

**After the second run (2026-11-19, on e54ca0e4; read from its kept records, harness only, not run again):**

- **No fight:**
  - **Lynel** [read]: it faces +z, and both Links were put 12 and 16 m behind it. From A's 28 s it walked 15 m off and
    stood in Wait 28 to 35 m from both Links for the rest of the run, before either first pause; in the first run,
    with the same puts, it fought. So neither the second pauses nor the walk changed it. Both Links are now put 8 and
    12 m in front of it.
  - **Octarock** [read]: both Octoroks stayed in `HideWait` in both runs with the Links 5 to 9 m off. The Links are now
    put 12 and 16 m off, about 3 m above the Octoroks [guess: an Octorok comes up to shoot at a Link farther off].
    Its arming is among the 22 not found, so `check.py` now takes a record whose blows on a Link were all shots as a
    fight without asking for armed frames.
  - **Chuchu, Keese** [read]: their F-7 placements appeared in neither run, though nothing gates them in the map
    [guess: the camp save's own record of enemies killed until the next blood moon]. They move to placements seen
    to appear: two Ice Chuchus on the Great Sky Island (the Zonau_Golem run) and three Keese in the Lost Woods (the
    Bokoblin_Bone run). The Ice Chuchu arms by its AI node; the Electric Chuchu's arming is among the 22 not found,
    so an Electric place could never be judged.
- **Pauses not reached:**
  - **Horablin:** B's Link dropped from its put (144.9 m) to 131.4 m, under the hanging Horablins, so B's world ran
    none and distance gave them to A; B is now put beside A.
  - **Golem_Little:** B fell 98 m at its put; B is now put beside A.
  - **CaveMaster:** A fell 582 m into the Depths at the I-4 place, and B then crashed (below). It moves to the cave
    Bubbulfrog of the Moth Gibdos' cave, where a cave put worked.
  - **Sandworm:** A's pauses offered nothing, while its table line still said "2 this game's": the start spot's two
    lookouts, offered as gone before the pause. `step6_run.ps1 PauseOf` now counts a pause's enemies by the
    enemies offered as the world stood, which a stand offers all of, so the case is NOT JUDGED there.
  - **Assassin:** no Yiga appeared at the gatekeepers either, so the family is left out. A's pause offered only a
    Toby that B's world no longer held, and it rested; a case whose every offer rested is now NOT JUDGED, not
    MISSING.
- **Treant, 19 findings** [read]: not the unpaired rule (the run's checker had none of 02208d64's) nor the place, but
  the order. B's Dummies woke first and B sent its three Evermeans, which A made; then A's own three woke and were
  sent too, one under the same key (`d4b6ce00`, `dup` two in A for 95 s) and two 1.4 and 1.9 m off under new keys,
  which B then made. So A had six and B five, and A's own unsynced Evermean struck A's Link while the owner in B had no
  attack armed. In the first run A's own woke before B's word came and took its keys. 3ff19f0b's adoption (a game's
  own actor takes the key of one made here for another, by key or by name within 3 m) covers all three; not run.
- **Golem_Fort's audit** is the fence boards again (1.30 m off at 111 s); 3ff19f0b's `prop_skip` was not in the run.
- **Bokoblin_Bone's audit** [read]: at B's 79.8 and 80.8 s, B's own state named its shield (slot 2) as fused with
  `ExpandChuchuJellyElectricField`, an electric jelly's field, which the sync leaves to each game. The same reader
  sent the shield as fused with `EventCamera`, and A gave B's stand-in that gear. Follow-up for the players sync:
  the shield's fused-material read takes other actors bound to the shield.
- **B's crash at CaveMaster** [read: its log]: after A's Link fell into the Depths, B rebuilt player 1's stand-in and
  stopped at main+0x3e322c reading address -1, x19 holding the new stand-in's EquipmentUser + 0x68 (the records are
  kept in build/overnight/CaveMaster-crash). Follow-up for the players sync. Just before, B's spawn sync sent
  `Enemy_DungeonBoss_Zora_Bullet_AirRaid a004c983` six times under one key: a follow-up for the spawn sync.

**After the third run (2026-11-19, on 0fb745b9, which has none of 8bec046c; read from its kept records and judged again
with this harness, not run again):** the run used the old places and pause judging, so Octarock, Keese, Chuchu and
Assassin say nothing of 8bec046c's changes: at Octarock both Links were put at the old 5 to 9 m, the F-7 Chuchus and
Keese appeared in neither game a third time, and Assassin was dropped after it.

- **No fight or no motion:**
  - **LikeLike** [read]: it fought (its owners armed 105 and 45 frames, the copies too in 95 and 100 %, two blow
    contacts), but both Like Likes moved 0.0 s in both games, so no copy moved enough for the checker's lag and
    stutter. A Like Like stays where it is placed. The survey now marks it standing (above): judged again, "PASS
    standing". `check.py`'s rule is left as it is. A narrow pass: one copy armed with its owner on 95 % of frames, the
    threshold, and the second run failed this place on arm-missed.
  - **Octarock**: at the old puts both Octoroks stayed in place a third time (0.0 and 0.1 s moved), nothing armed and
    no blow. It is marked standing as well, so at the 12 and 16 m puts a fight of shots alone can pass; not run.
  - **Keese**: no Keese appeared at F-7, a third time; the Lost Woods place is not run yet.
  - **Drake** [read]: the Gleeok stood in `Wait` on its spot for the whole run in both games, as in the two runs before,
    and shot B's Link nine times from there (`Drake_Beam_Small_Electric`). Its flight never started, and what starts it
    is not read, so the copy was never judged beyond `Wait`: it cannot be made certain here, and the family is left
    out (below).
  - **Zonau_BlockMaster** [read]: the Flux Construct fought. It broke into its flying form, shot three times, its copy
    followed at 70 ms and its effects by key matched. But nothing was armed and no block struck a Link. The checker
    records an attack armed only at the SensorHit arm call (main+0x1bf20cc, `coop_enemy_arm.c`), while its attacks
    are its blocks, swept as rigid bodies (research enemy R19, F18) [guess: they never make that call; only its flying
    form's shots were seen]. So no run judged its fight. A follow-up for the record (the blocks' blows on a Link); the
    family is left out (below), and with it one of the places that measured stutter.
- **Pause cases not reached:**
  - **Golem_Fort (B's)** [read]: B claimed the fort's enemies at load, then a lookout's blow at its 25 s and the Talus
    arm at its 44 s knocked B's Link 22 m off. Distance gave all of them to A before B's pause at 50 s, and after A's
    pause at 90 s B gave them back the same way before its pause at 114 s. Both of B's pauses held none: NOT JUDGED,
    which a fight that moves the Links can always leave. Not made certain.
  - **Toby (both)** [read]: B claimed the Aerocuda at load, so A's pause at 32 s held none (NOT JUDGED: what A offered,
    two far enemies, rested). Its owner went for two barrels in `Catch_Rock`, and its copy in A followed it down onto
    them, 17 m from A's Link. A's game then moved one barrel, and the copy lost its 2 life there with no blow in either
    record. A sent that as this player's hit, and the Aerocuda died at B's 46 s, before B's pause at 50 s. A sync
    finding, not the place's: whatever life a copy loses in its own game is counted as this game's hits and sent to its
    owner (`coop_enemy_hit.c`: the life lost since it was last written goes to `hit_dmg`), so a copy struck by
    something of its own world, not this game's Link, kills its owner's enemy [guess: the barrel struck it].
    Follow-up for the hit sync; the place stays.
  - **Chuchu (A's)** and **Assassin (B's)**: the old places (above).
- **Bokoblin_Boss's refused Shooter call** [read]: no arrow went missing. A's sixth prepare and shoot were of an
  `ExpandFruitElectricWaterField`, a field a Guard Bokoblin's shock arrow made through its Shooter (shooter 132), which
  the effect sync leaves to each game; B's copy had no such record, and B's world made no such field of its own then.
  So A's world had a shock field there that B's did not. `step6_run.ps1` now leaves a stated shot out of the count
  when the owner's flight line names its projectile a field (as `coop_players.c` `shot_effect_name` does) and prints
  how many: 5 of 5 made. A follow-up for the shot sync: the stater could leave fields out. Judged again, the run's
  remaining FAIL was the Bokoblin line's (six draws and put-aways of a Guard Bokoblin's slot 5 that step 5 leaves to the
  copy's own action), so the survey names those as the Bokoblin line's: "PASS". Those six are a real `step6_run.ps1`
  FAIL that the third run's summary hid behind the Shooter count: a follow-up for the Bokoblin line (step 5's replays
  of slot 5).
- **Zonau_Golem** (none of the three is the family's sync alone):
  - **anim ×2** [read]: the owner's slot 4 (the eye's material clip) went empty after `Mat_EyeOn`, while the copy
    played `Mat_EyeOff` on for 4 and 14 s, its clock running past 400. `coop_enemy_copy.c` `slots_apply` skips a
    slot whose owner states no command, so a copy's clip in a slot its owner emptied plays on. It shows only where a
    slot 1 to 4 empties, here the constructs' eyes. Follow-up for the animation sync.
  - **draws ×1** [read]: the owner drew slots 3 and 0 in one frame and the copy drew only slot 0. The state carries
    one draw or put-away, the last (`coop_enemy_copy.c` `en_dp_owner`). The Lynel's two draw findings in the same run
    are the same, slots 0 and 4 in one frame, so this is not the family's. Each draw of a frame is stated since the
    fifth survey's reading (below).
  - **the audit's mismatch** [read]: a sharp rock (`AsbObj_SharpRock_A_S_01`) that A's game ran rested 4.3 m above
    the ground there from 36 s, while B's copy lay on the ground: an object sync matter [guess: in A it rested on
    something B's world did not have].
- **Zonau_Robot** [read]: B's findings (command, phase, arm-missed, arm-extra) all come from the checker's lag. B owned
  the construct twice, from its 22 to 50 s beside it and from its 87 to 97 s, after its Link was struck off the -z edge
  at 73 s and fell 156 m. Measured on the frames of each spell, neither lags 190 ms. In the first, the copy's place is
  nearest its owner's at 70 ms (max 0.14 m; 0.84 m at 190 ms), and its command matched on 98 % of frames and it armed
  32 of the owner's 33 armed frames, none without it. In the second the construct barely moved (0.01 m at any of the
  three lags) and its command matched on 99 %. Only at the 190 ms the checker fitted do the findings appear, so the
  fit is spurious, as the Stal Moblin's 550 ms was (c652409e): check.py's lag fit, for its lag and stutter's builder,
  not the family's. The run's FELL line had made `step6_run.ps1` NOT JUDGED, but the survey counted the findings as a
  FAIL. It now lists them under a fall, not judged, and B is put where A stood at its 121 s, away from the edge
  [guess: away from the spear's reach; where B's walk then ends, no record or placement shows].
- **The walk-in** [read]: B's walk at its 60 s goes mostly -x (dx -4 to -8 m, dz -1 to -3 m) at seven of eight places
  read, not +z, so the note above that it heads at the group from the -z side does not hold.

**After the fifth run (2026-11-19, on b5b7b8a3; the Lynel and Golem records read and judged again, not run again):**

- **Lynel: draws ×2** [read: both games' records]. The draws are its AI's own (from main+0x25260ac). At each of the
  two take-overs (A's at 82870.35, B's at 82890.66) the new owner's AI drew slots 0 and 4 within 3 microseconds, and
  the copy drew slot 4 only, by the sync. STATE's `dp` held the AI's last call alone (`en_dp_owner`), so of two in a
  frame one was lost: the sync's fault, not the checker's, and the same as the Zonau_Golem's draw finding. Fix (written
  and syntax-checked, not built): `dp` is a word of two bits per equipment slot, one turned at each draw or put-away
  of it and one set when it was a draw, stated until the next change. The copy makes a call for each slot whose bits
  changed. A draw and a put-away of one slot between two states the copy shows leave it with the last. [guess: a copy
  that stays one while its enemy goes from one owner to another (three games) would compare two owners' words; two
  games never do.]
- **Golem (Talus): missing ×1** [read]: the checker's. A's first line after its put at 83203 listed only the Talus's
  four arms, which the spawn sync had made at the place B announced them. The next line listed nothing, and the one
  after listed A's own Talus. `check.py travel_loads` ended the load at the first line that listed any actor, so the
  2 s were judged. Now only a placed enemy ends it. Judged again: no difference held two seconds (the two Octoroks'
  far notes in those seconds go with it). On step 6's six kept records and every survey family's kept stage the old
  and new checkers give the same lines, two in another order (Drake, Golem_Fort); on the second run's Golem stage the
  load covers three actor-seconds more (the arms made in A before its Talus) and its findings are the same.
- **Golem (Talus): arm-missed ×1** [read]: the copy in B armed 70 % of A's 210 armed frames. The 63 missed are
  exactly three slams of 21 frames (83242.7, 83248.0, 83308.1). Each is a second or third pass of one command
  (`4156ff05`) whose owner's clock fell from 158.5 to 0 and ran again; every first pass armed. A fourth, first pass
  that missed (83231.5) fell in B's pause, its clip standing, and is left out as a clip through its game's stand.
  A controller's clock does not wrap with its clip (facts/enemies.md 5.2), so the fall is a new play of the same
  command [guess: the owner's AI asked it; what it asked was not read]. With the command unchanged, `slots_apply`
  asked no play. It wrote the copy's clock back (B's read 158.99 then 0.456), and its clip nodes, which `nodes_follow`
  never moves back, stayed at the clip's end, so the AtCollision events never came again. (B's `AttackHit` effects
  on those slams are the effect sync's replay of the owner's node, not the copy's clip.) Fix (written and
  syntax-checked, not built): an owner's clock falling more than 6 units under the same command plays the command again
  on the copy, as a new play (the request's ignore_same 0), not under hold nor at a copy's first state
  (`TOTK_COOP_EN_TEST_SKIP=p` leaves it). Not the Talus's alone: any repeat of one command by a new play.
- **Needs a rebuild of both exes** (the runtime's `coop_enemy.h`, `coop_enemy.c`, `coop_enemy_copy.c`; no hook-list
  change). The next Lynel and Golem runs are the test.

**After the fifth run, the rest (on b5b7b8a3; the records read and judged again, not run again):**

- **A Link fell** [read: the Links' tracks and the blows on them]:
  - **Golem_Little (B)**: a Pebblit's blow at B's 25.6 s struck B's Link off the -z drop beside its put, and it fell
    112 m. Both puts sat at the drop's edge (the records' ground ends at z -1124). Both Links are now put on the
    Pebblits' +z side, 16 to 20 m from the drop: A where a Pebblit and A's Link stood in that run, B by the placed
    objects at -3643 295 -1105 [guess: the ground beyond -1102 is not read].
  - **Treant (A)**: blows pushed A's Link 30 m west over 80 s, and it slid off the slope by the cliff wall at 2358
    2648 and fell 58 m. Both Links are now put on the flat's +x side, where an Evermean walked in the first run (y
    334.4 to 334.5), so the blows push them away from the slope [guess: that they push them east].
  - **Zonau_Robot (A and B)**: both Links were put on the constructs' -x side, and their blows pushed both off the -x
    edge near x 1974 (A at its 79 s, B at its 42 s; 155 m down). Both are now put 10 to 12 m +x of the constructs, by
    the placed objects at 1994 to 2003 [guess: the +x edge is not read, and no record shows a Link there].
  - B's walk (the stick at its 60 s) is left as it is: no fall came from it.
- **Sandworm, neither pause** [read]: at each pause the pausing game did not run the Molduga. Its jumps threw both
  Links on arrival and later (B 25 m at its 67 to 79 s), they stood 30 to 90 m apart, and the hand-over gave the
  Molduga to the nearer Link four times (at A's 48 s, B's 67 and 97 s and A's 102 s). B is now put 2.5 m beside A,
  which no hand-over by distance separates (it needs 6 m nearer) [guess: a jump that throws them apart still parts
  them]. Not taken: running this family with `TOTK_COOP_EN_HANDOVER=0`, which would leave the defaults.
- **CaveMaster: no judged copy** [read]: neither game ever made the Bubbulfrog. There is no record line for it within
  120 m of either Link and no owner line in either log, and the same run's Zombie_Boss fight, its Links on the cave
  floor 17 m from it, shows none either. A's Link stood at 89.1 m, the placement's own height, for the whole run while
  B's dropped to the cave floor at 63 [guess: A was put in the ceiling's rock]. Left out (below).
- **Chuchu: drawn x3** [read]: three Ice Chuchus 60 m off rested in both games (`r` in both) and read the actor's
  drawn bit (+0x444 bit 23) 0 in A and 1 in B. Both games turn that bit on and off themselves on the enemies they
  run (the hide lines of both logs), and the sync neither states nor writes it. `check.py` no longer compares the bit
  for an enemy that rests in both games; the hidden mask is still compared. Judged again, the three remain for 9 s
  instead of 108: the seconds when a copy in A of B's enemy read 0 against its owner's 1 [guess: it is that game's
  own draw or LOD state; its writer is not read]. Not changed for an owner and its copy until the bit is read.
- **The audits** (the object sync, not the enemy sync; follow-ups):
  - Chuchu: a flamethrower (`SpObj_FlameThrower_A_01`) that A's game moved 4 m at 35 s, with B's copy 6.4 m from it.
  - Wizzrobe: B's `Item_Fruit_I`, with A's copy 3.6 m from it for 108 s.
  - Zonau_Golem: the sharp rock 4.4 m up in A, as in the third run.
- **Zonau_Golem: anim x2** [read]: as in the third run, and now the cause in full. The owner's AI emptied slot 4
  (the eye's material) within a second of `Mat_EyeOff`, and its copy played `Mat_EyeOff` on to clock 1166, also
  after that game took the enemy over, since `slots_apply` skips a slot its owner states empty. Fix (written and
  syntax-checked, not built): a copy's slot 1 or above that its owner stated empty in two shown states running is
  removed by the game's own call, main+0x2934934(s0 blend 1.0, x0 the animation player, w1 the slot, w2 1), as the AI
  node at main+0x24dfb84 calls it [read in Ghidra] (`TOTK_COOP_EN_TEST_SKIP=e` leaves it). Its draws x1 was the one
  draw a frame that 26375dff's word fixed; not run since.
- **Needs a rebuild of both exes** (`coop_enemy_copy.c`); the harness and check.py changes need none.

**After the sixth run (on 3ae53ce7, which has none of 8882e2a1; read from its kept records and judged again, not run
again):** so its Golem_Little, Treant and Zonau_Robot runs used the old puts and its Chuchu run the old checker.

- **Judged again with 8882e2a1's checker** [read]: the sixth Chuchu run has no `drawn` finding (its three were
  Chuchus resting in both games 60 m off). The sixth Lynel run already shows 26375dff's draws word working, though
  B's pause was not reached: 5 draws and 1 put-away by an owner, all 6 made in the copy's game too, with each game the
  owner in turn.
- **Treant: "a judged copy ... compared none"** was `step6_run.ps1`'s: it took a judged copy only under a placement's
  key (`p...`), and the Evermeans its Dummies make are run-time spawns, judged frame by frame under `r...` keys (lag
  70 ms, the copies armed in 100 % of their owners' armed frames). It now takes both. Over every kept record of the
  first, second, third, fifth and sixth runs, only the Treant runs change, and no name is newly met by a part alone.
- **Horablin, no fight** [read]: the two hang under a rock shelf at 133 m, and both Links stood on the shelf at
  144.7 m, above them; one dropped to the floor (131.5 m) and searched, the other crept along the shelf, and neither
  ever armed. In the second run B had fallen from its put to the floor under them, and there they fought: each armed
  24 frames, three blow contacts, one of them a thrown thing. Both Links are now put on the floor where B stood then,
  2.7 m apart. The seventh run, at the old put, passed with no armed frame and no blow (its copies moved and drew):
  the floor put is for the fight.
- **Lynel, B's pause not reached** [read]: each pause handed the Lynel over, and the distance hand-over gave it straight
  back to A: after A's first pause B took it and offered it to A at once (A's Link 5.6 m from it, B's 11.7 m), and
  after A's second the same (16.9 m and 45.5 m). So B's pauses held none. The seventh run, at the same puts, missed
  A's case instead: the hand-over moved it seven times, either way, as the Lynel pushed the Links 20 to 40 m apart
  (A's Link 40 m off its put by its second pause), and A's two pauses each fell while B ran it. B is now put 2.5 m
  beside A, both 8 m in front of it, so no Link starts 6 m nearer than the other. That only lowers the odds: once the
  Lynel has pushed a Link apart, a pause catches it in the pausing game by chance. Not taken: the family with
  `TOTK_COOP_EN_HANDOVER=0`, which would leave the defaults. Its draws are judged whatever the pauses do.
- **Toby, both pauses not reached** [read]: the hit sync, not the place, as in the third run. B ran the Aerocuda from
  the load; it carried a barrel in `Catch_Rock`, B sent the barrel as an object it moved, and A's game moved its own
  barrel to B's report ("a co-op player moves Barrel"). A's copy, following its owner there, lost its 2 life at A's
  45 s with no blow of A's Link, and A sent that to B as this player's hit; the Aerocuda died before B's first pause.
  The contact filter (`coop_contact.c` `contacts_filter`) took out of a copy's contacts the blows of a stand-in, of
  other enemies and of followed devices, but not those of another player's object. It now takes those out too: a
  placed object this game forces to another game's report, or the copy of an object another player made
  (`coop_players.c` `coop_players_others_object`), unless the contact names this game's Link as the attacker
  [guess: the barrel's was a contact; no record names it]. Every
  contact a copy keeps is now logged (40 lines: attacker, striking object, whether this Link), and the hit line says
  whether a contact was kept on the copy in the 2 s before, so the next run shows which way its life went. Not taken:
  sending a copy's lost life only after a kept contact, until a run shows what else takes it. Left: if A's swings kill
  the Aerocuda (2 life) before A's second pause, A's case is still not judged, as B claims it at the load.
- **Octarock: left out** [read]: in four runs both Forest Octoroks stayed in `HideWait` with the Links 5 to 9 m and 12 to
  18 m off, in front of them (in the sixth, 18 and 28 degrees off their facing, from their placement's rotation;
  sight 45 degrees and 100 m, `UnderGroundOctarock` perception). The one Octorok that ever woke, at the Zonau_Robot
  place, noticed a Link 38 to 53 m off and went back into hiding without a shot. Its wait graph (`Octarock.brain.wait`)
  wakes on a perception search and then a territory check (`EnemyOctarock.SelectorCheckTerritory`), a module with no
  nodes in the graph files, and its arming is among the 22 not found, so no place can be made certain (below).
- **Golem_Little, Zonau_Robot** (fell again in the sixth run, at the old puts): 8882e2a1's puts are in the seventh run.
  Golem_Little's missing A's pause was the fall's: B fell 108 m at its 41 s, and A's offer at its second pause was not
  taken in B, 84 m away. `step6_run.ps1` called the run NOT JUDGED, but the survey counted the missing case as a
  FAIL; a pause case missing in a run where a Link fell is now NOT JUDGED there too.
- **Chuchu: drawn** [read]: the actor's drawn bit (+0x444 bit 23) follows the game, not the owner nor the AI. In the
  fifth run's 9 s, three Ice Chuchus 64 to 85 m from the Links read 0 in A and 1 in B whichever game ran them, as owner
  and as copy (the roles changed between two seconds and the bits did not); A's own line turned it 1 then 0 while its
  slot 0 played the same command; every Chuchu within 10 m of a Link read 1 in both games. The sixth Golem_Fort run's
  two Talus-arm findings were the same, copies 23 to 37 m from A's Link, and the second's four [guess: it is each game's draw or LOD state by
  its own camera; its writer is not read]. `check.py` now compares it only for an enemy within 20 m of both Links
  (`DRAWN_NEAR`); the hidden mask, which AI nodes set and the copy is given, is compared everywhere. Judged again: the
  fifth Chuchu record and the second and sixth Golem_Fort records lose those findings and nothing else; the other 50
  kept records of the first, second, third, fifth and sixth runs give the same output.
- **Chuchu: the audit** [read]: the flamethrower is an enemy-equipment case, not a lone object. In B, the owner, the
  captain construct took B's placed flamethrower (`SpObj_FlameThrower_A_01`, the placement's key) onto its sword. A's
  copy was given its owner's sword with its attachment [inferred: the copy's gear is made with the attachment's name
  as the create's argument, `coop_enemy_copy.c`, and A's log has a new SpObj_FlameThrower_A_01 that was not placed],
  so A's own placed one stayed loose where A's put had moved it, and A sent it as moved for the
  rest of the run; the audit compared it with B's, which the construct carried 6.5 m off. Follow-up for the
  enemy-equipment sync: a copy given an attachment its owner took from the world should take this game's own placed
  object of that key, not make one. Not changed here.
- **Wizzrobe: the audit** [read]: both games sent the fruit (`Item_Fruit_I`, key 61f4deec) at -1561.5 125.8 -539.2 for
  the whole run, while the actor A matched to B's report of that key stood 5.2 m off: it started 0.6 m from that spot
  and rolled to -544.4 in the first seconds after the put, and never moved back. So two actors of A's carry that key:
  the audit writes a sent object's place from its own actor when it finds one, and for a keyed one it finds the
  object's entry by its key (`coop_players.c` `made_actor`), so A's sent one stood at -539.2 while the matched one stood
  at -544.4 [guess: the sent place could be the last report only if that entry had lost its actor]. Two fruits appeared
  at once near A's Link at its put. Follow-up for the object sync's keys; why B's report did not move the second one
  is not read.
- **Bokoblin_Bone: the audit** [read]: the shield's fused material is found by a scan for the actor nearest the shield,
  and it took an event's camera (`EventCamera`, sixth run) and an electric jelly's field (`ExpandChuchuJellyElectricField`,
  second and seventh runs) for one; the other game's Link had none. `coop_players.c` `shield_fuse_fn` now leaves out
  `EventCamera` and the element system's fields (`shot_effect_name`).
- **Needs a rebuild of both exes** (`coop_contact.c`, `coop_players.c`, `coop_enemy_hit.c`; no hook-list change),
  syntax-checked, not built or run. The harness and check.py changes need none.

**The seventh run's tests of 8882e2a1's puts (on 25e5fda4, which has none of the above; read from its kept records):**

- **Golem_Little: PASS** at the new puts: no fall, both pauses judged, the four Pebblits' copies judged both ways.
- **Treant: FAIL, 4 findings, now judged** [read]: at the new puts no Link fell and the Evermeans fought (each armed 16
  to 144 owner frames). The four findings are the arming of two Evermeans B ran: `ec1372f` armed with its owner in
  94 % of 97 frames and 5 % without, `d4b6ce00` 62 % of 16 and 31 % without; their copies in A followed at 70 ms with
  the command the same on every frame. That run's `step6_run.ps1` still printed the MISSING line the key fix removes.
  Not read yet: the next item for the Treant.
- **Toby: both pauses not reached, the barrel a third time** [read]: "a co-op player moves Barrel (key 7e5dfc9f)" comes
  in A's log just before A's copy lost its 2 life with no blow of A's Link, as in the third and sixth runs; the run had
  none of 3f219496's filter.
- **Zonau_Robot: NOT JUDGED, B fell 17 m** [read]: both pauses were judged and no blow pushed a Link off, but B's walk
  at its 60 s (4 m -x, 1.6 m -z) took it from its put at 1996.5 2494 into a hole at 1991 2492, 17 m down. B is now put
  3 m +z of A, so the walk ends where A stood in that run (1988 to 1993 at z 2496 to 2498, height 300).

**After the eighth run (on d3165751, which has 3f219496 to bf1d8e66; read from its kept records, the two falls judged
again, not run again):** Octarock is out of it (23 families); Horablin passes on the floor put.

- **Golem_Little and Treant: B pushed off after the fight** [read]: both pauses were judged, and B was struck some ten
  times and pushed off the -z edge at its 101 s (115 m) and its 97 s (78 m), after A's second pause and the last swing.
  A fight of 100 s against blows with no guard pushes a Link wherever it stands. `step6_run.ps1` now judges a run whose
  Link fell from its world's 85 s on, after both games' swings, on the record up to 3 s before the fall: the checker on
  a copy of both records cut there (`<keep>\_cut`), the pause cases from the logs as before, and the fall listed as
  "after the fight, fallen". A fall before 85 s leaves the run NOT JUDGED. Judged so: Golem_Little FAIL, one Pebblit
  B ran armed with its copy in 92 % of 25 owner frames (5 % without); Treant FAIL, two Evermeans B ran, `ec1372f` 90 % of 51
  (8 % without) and `d4b6ce00` 87 % of 77, the same two as in the seventh run. Both are the arming of copies in A of enemies B runs: the next item.
- **Follow-up, the distance hand-over churns** (the lead's decision, 2026-11-19): eight owner changes in one Lynel fight
  is a fault in its own right, not only the survey's. When blows push the Links apart the enemy goes to whichever Link
  is 6 m nearer, back and forth (`coop_enemy.c` `handover`: HAND_GAIN_M 6 m, HAND_HOLD 6 s with a new owner). Give it
  hysteresis or a longer hold after a distance hand-over, and judge it at the Lynel place with the setting off (the
  owner changes per minute of fight, and the fight's findings).
- **Follow-up, a Hinox taken over while it wakes** [read, eleventh run, Giant]: asleep until the swings, the Hinox
  woke at A's 66.6 s (WakeUp, SleepEnd), and went from A to B at A's 69.1 s by the struck rule ("offered to player 2
  (its Link is 4.0 m from it, this game's 4.0 m)"), then back and forth every 3 to 4 s to A's 82.2 s, five changes
  (both Links struck it and stood 4.0 m off; each game offers an enemy to the player who struck it within 5 s once it
  has held it 3 s: the hand-over churn above, by its other rule). It turned, and from about 72 s played Notice to the
  end of the record in both games, through B's 37 s with it after A's 82.2 s and A's own after its 119.5 s, the clip's frame running on (1938 at the end) and its
  life falling 600 to 464, with no attack armed. Whether the take-
  over in the middle of its wake-up leaves its graphs in Notice, or the Hinox cannot find a target standing 4 m from
  its feet, is not read: read its notice and find nodes, then judge it at the Giant place with one owner change.
- **Lynel and Zonau_Robot: a pause not reached** [read]: the blows push a Link 10 to 40 m from the other in the first
  seconds (the Lynel's pushed B 10 m off its put by its 25 s and 35 m from A by its 60 s; the constructs' spear pushed B 15 m east by its
  59 s), and the distance hand-over then gives them to the nearer Link between the pauses: in the eighth run the Lynel
  changed owner eight times and A's pauses both fell while B ran it, as in the four runs before; at Zonau_Robot B's
  game gave both constructs to A at the load (A's Link 6.4 m nearer) and never ran them at a pause. No put keeps a Link
  where blows land. Both families now run with `TOTK_COOP_EN_HANDOVER=0` (survey.ps1's `env`, step6_run.ps1's
  `-GameEnv`), and the verdict says so: ownership then moves at the pauses only, which is what their cases judge; the
  distance hand-over is judged at the other families' places, where it moves enemies in every run.
- **Toby: both pauses not reached, a fourth time** [read]: the copy lost its 2 life with "no contact kept on it in the
  2 s before", so 3f219496's guess was wrong: the carried barrel's damage does not come through a contact. Over the
  eighth run every copy's lost life sent with no contact kept was of that kind: the Aerocuda's 2, and, just after the
  element sync set a copy burning or frozen, 3 life of a captain construct twice, a Lizalfos's 10 and a Guard
  Bokoblin's 3, sent to owners whose own enemies burned or froze too [inferred]; the two Link blows on copies had a
  contact kept 0.03 and 0.04 s before. `coop_enemy_hit.c` can send a copy's lost life only after a contact kept on
  that copy or a blow of this Link on anything (an enemy's part, a weak point, is an actor the sync does not list) in
  the 2 s before. That rule is **off by default** and `TOTK_COOP_EN_TEST_SKIP=k` turns it on (the other way round from
  the other letters): read in the code and the facts, nothing says whether a bomb flower's or a bomb arrow's blast, a
  fire fruit's fire, a Zonai cannon, flame emitter or beam, or a shock makes any contact on the struck actor (the
  checker records only blows between an enemy and a Link, so no record shows them either), and the rule would leave
  out this player's own damage of that kind on the other game's enemies. An Earthwake's grave is named in a contact,
  as attacker or striking object (`coop_contact.c`), so its contact on a copy is kept and counts. By default every
  loss is sent as before, and a loss the rule would leave out says "k would not send it" on its hit line. The Toby place runs at the defaults (the lead's decision: the survey judges what players get), so it stays NOT
  JUDGED while the Aerocuda dies before the pauses. Two written follow-ups, both known faults:
  - **The element sync's double** (to be read and solved in the element and hit syncs, not by the contact filter): a
    copy set burning or frozen by the element sync from its owner's state loses life in its own game, and that life
    is sent to the owner as this player's blow while the owner's enemy burns or freezes too, so the damage counts
    twice (the eighth run: a captain construct's 3 twice, a Lizalfos's 10, a Guard Bokoblin's 3, each just after the
    element sync's "asks ... to ignite" or "to freeze" on the copy).
  - **A copy's life lost to its own world's things**: the Aerocuda's copy lost its 2 life by the barrel it carried, with
    no contact kept and no element set (four runs), and that was sent as this player's blow. Its cause in the game
    (a carried object's damage, a fall) is not read.
  Read or run each damage a player can cause on a copy (a bomb flower, a bomb arrow, a fire fruit, the Zonai cannon,
  flame emitter and beam, a shock, an Earthwake) for a kept contact before any rule leaves life unsent.
- **Chuchu and Zonau_Golem: the audits** [read]: objects, all one kind. A placed object that a construct picks up lies
  loose in one game and is carried in the other: at Chuchu A's construct carried A's placed flamethrower (its place
  followed the construct) while B's lay at rest where B sent it, 1.9 m off; at Zonau_Golem B's construct carried B's
  sharp rock while A's lay 4 m up, and A's carried A's flamethrower while B's lay loose, 11.6 m off. The owner's
  construct takes its own world's placed object; its copy is given an attachment by name [inferred, as above], so the
  copy's game keeps its own placed one where it was. Follow-up for the enemy-equipment sync, the same as the sixth
  run's: the attachment stated by its placement's key, and the copy's game taking its own placed object of that key
  (or putting it away) instead of a new one; the game's call that fuses an existing actor to a held weapon is not read.
- **Needs a rebuild of both exes** (`coop_enemy_hit.c`, `coop_contact.c`; no hook-list change: by default only the hit
  line's words change), syntax-checked, not built or run. The harness changes need none.

Left out of this pass (the coverage pass of 2026-11-22 gives most of these a place or a spawn case: the census below):

- **No reachable placement:**
  - `Lizalfos_Bone`: none on the surface or the sky islands.
  - `Giant_Bone`: its six surface placements are not AllDay forms, so likely night-only [inferred from the names].
    The AllDay ones are in caves and the Depths.
  - `Mogurudo` (Frox): Depths only. The Molduga is `Sandworm`.
  - `Kohga`, `Assassin_Senior`: bosses, Depths only.
  - `Assassin` (Yiga): no Yiga stood as an enemy in the runs. On the surface, the sky islands and in the caves, 136
    wait on a disguise flag, the nine at E-6 are the Tribune event's (first run), the B-6 gatekeepers never appeared
    (second run), and the rest stand with an `Npc_Assassin` and an event.
  - `Bee_Swarm`: none on the surface or the sky islands.
  - `CaveMaster` (Bubbulfrog): at Cave_GerudoDesert_0044 it was made in neither game in the fifth run, nor in that
    run's Zombie_Boss fight 17 m from it [guess: the camp save has it defeated, as a Bubbulfrog does not come back;
    its flag not read]; on the surface place I-4, A fell 582 m into the Depths (second run).
- **No fight the survey can judge:**
  - `Drake` (Gleeok): at D-6 it stood in `Wait` on its spot in all three runs and shot from there; its flight never
    started, and what starts it is not read.
  - `Zonau_BlockMaster` (Flux Construct): its attacks are its blocks, which the checker's arm record does not see,
    and no block struck a Link in three runs (the third run's reading above).
  - `Octarock` (Octorok): at H-5 the two Forest Octoroks stayed hidden in four runs with the Links 5 to 18 m off in
    front of them, and the one that woke elsewhere went back without a shot; what wakes it is native code not read,
    and its arming is among the 22 not found (the sixth run's reading above).
- **Not judged by this script:**
  - `Keese_Swarm`: all 37 surface placements fly a rail, and where the swarm goes along it is not read.
  - `Dragon_*`: the four dragons are not fought.
- **Out of the first pass by the brief:** the bosses (DungeonBoss*, MiddleBoss*, Ganondorf, PhantomGanon) and enemy
  parts (arms, heads, weak points, bullets).
- **Only one form per place:** the other forms of a stem wait for its family's own step, as step 6.1 did for the
  Bokoblin line. These include the Fire and Electric Lizalfos, the Chuchus but the Electric, the Golem's Fire and
  Ice, and the Wizzrobes' Fire and Ice.

**The census: every enemy type by layer (the coverage pass, 2026-11-22; the tester's words: "make sure all enemy types
in all 3 levels of the world are covered").** Read from the extracted 1.4.3 RomFS: every `Enemy_*` placement of every
Banc file but the merged chunks (3,405 merged files sampled: none holds an enemy), 8,926 placements, counted once per
placement hash. A type is one of research R3's families (actors with one AI graph set; R19's census), grouped here by
creature; a creature counts as covered when a run judged (PASS or FAIL) a copy of one of its types, as this survey has
always taken one form per place ("Only one form per place", above). Layers: sky (MainField/Sky), surface (the field
tiles), cave (MainField/Cave), Depths (MinusField); "other" is shrines, temples, the castle and the boss vehicles.
Conditions: a Presence (a game-data flag), an event (`BSA_ForbidCalcEventName`), a rail. Judged: the names with a
copy judged frame by frame in a judged survey record (`check.txt` "run by"), any worktree's, newest first. The tables
and scripts are in the shared notes (`coverage/`), not in the repository.

| Creature (R3 families) | sky | surface | cave | Depths | other | conditions | judged in | status |
|---|---|---|---|---|---|---|---|---|
| Bokoblin (F01 F05 F10 F11 F56) | 0 | 1567 | 91 | 1659 | 18 | 88 Presence, 143 rails | Bokoblin, Bokoblin_Boss, Bokoblin_Archer, Golem_Fort, Moriblin | covered (Junior, Middle, Senior, Dark, Armor_Dark, Boss_Middle, the Guards) |
| Stal Bokoblin (F20; heads F35) | 0 | 24 | 30 | 37 | 0 | 12 Presence; 3 night-only | Bokoblin_Bone, Moriblin_Bone | covered (Bone_Junior_AllDay); the night form not run |
| Moblin (F16 F50) | 0 | 201 | 6 | 200 | 12 | 17 Presence | Moriblin, Bokoblin, Bokoblin_Archer | covered (Junior, Middle, Senior); Moriblin_Dark (Depths, F50 with the Senior) not run |
| Stal Moblin (F30; heads F49) | 0 | 8 | 4 | 5 | 0 | 3 Presence | Moriblin_Bone, Bokoblin_Bone | covered (AllDay) |
| Horriblin (F06) | 0 | 15 | 120 | 79 | 0 | | Horablin, horriblin-hang | covered (Junior, Dark) |
| Lizalfos (F27 F28 F47 F48 F75 to F78) | 0 | 541 | 7 | 331 | 21 | 35 Presence | Lizalfos | covered (Middle, Guard_Middle, Ice); Junior, Fire, Electric, Senior, the Gerudo Canyon pop-ups not run |
| Black-horned Lizalfos (F74) | 0 | 0 | 0 | 24 | 0 | | Lizalfos_Dark (Depths) | covered: FAIL (checker rc 1, no counted finding; drawn-pose to 2.74 m); blows 9 and 11, the family on a Link 7 |
| Stalizalfos (F72; head F73) | 0 | 0 | 0 | 0 | 0 | no placement | stalizalfos-night | covered, thinly: made by game A at 23:00 beside the night Stalnox, compared in both games, killed and its death seen in both; FAIL (missing, other); blows 1 and 1, none on a Link (under the survey's 2 and 1) |
| Lynel (F03) | 0 | 15 | 0 | 19 | 0 | | Lynel, Lynel-handover, lynel-charge | covered (Junior); the Depths' Lynel_Boss forms not run |
| Hinox (F38 F62 F63) | 0 | 23 | 6 | 19 | 2 | | Giant | covered (Junior); Middle, Senior not run |
| Stalnox, night (F60) | 0 | 6 | 0 | 0 | 0 | night only | Giant_Bone_Night (23:00, TOTK_COOP_TEST_TIME) | covered: FAIL (pos, rot, arm-extra); blows 6 and 4, the family on a Link 6 |
| Stalnox, AllDay (F61; eye F37) | 0 | 0 | 4 | 10 | 0 | | Giant_Bone (Depths) | covered with the candidate settings (FAIL, 8 findings; 59.9 fps); the defaults' run (FAIL: missing 3, arm-extra and stutter on its thrown Rib; blows 12 and 10, on a Link 14) ran at 57.6 fps in both games, under the 58 bar, so it does not count: rerun queued (survey-redo3) |
| Talus (F09 F40 F67) | 0 | 30 | 7 | 26 | 0 | | Golem, talus-ore, talus-throw | covered (Junior); Middle, Senior, Fire, Ice not run |
| Battle Talus (F39) | 0 | 18 | 0 | 6 | 0 | | Golem_Fort | covered |
| Pebblit (F64 F65 F66) | 0 | 220 | 26 | 2 | 2 | | Golem_Little | covered (plain); Fire, Ice not run |
| Frox (F29) | 0 | 0 | 0 | 40 | 0 | | Mogurudo (Depths) | covered: FAIL (arm-extra, arm-missed) in the third run; blows 4 and 10, the family on a Link 19. In the first a Link fell through the floor, in the second both (below) |
| Baby Frox (F80) | 0 | 0 | 0 | 52 | 0 | | Mogurudo_Baby (Depths) | covered: FAIL (a stutter); blows 5 and 3, deaths seen in both games 2, none on a Link at the defaults (13 with the candidate settings) |
| Molduga (F87) | 0 | 4 | 0 | 0 | 0 | rails | Sandworm, molduga-bomb | covered |
| Like Like (F42 to F46; F71 Tar) | 6 | 57 | 76 | 49 | 15 | | LikeLike, likelike-swallow | covered (Plane, judged standing); Crack, Electric, Fire, Ice not run; Tar is the Zora boss's, with a Presence |
| Gibdo (F92 F93 F94) | 0 | 149 | 31 | 20 | 16 | 147 Presence | Zombie | covered (Junior) |
| Moth Gibdo (F89 F90 F91) | 0 | 17 | 4 | 11 | 2 | 21 Presence | Zombie_Boss | covered (Junior) |
| Chuchu (F12 F13 F14 F22) | 31 | 238 | 47 | 150 | 28 | | Chuchu, Zombie, Keese, Bokoblin_Bone | covered (Ice, Electric, Fire); the plain Chuchu (F22) not run |
| Keese (F02) | 9 | 93 | 92 | 191 | 17 | 13 Presence | Keese, Bokoblin_Bone | covered (AllDay) |
| Keese swarm (F41 F68) | 1 | 36 | 6 | 0 | 0 | 43 rails | Chuchu, captain-device, keese-swarm-spawn | covered (Swarm_Cave); the plain Keese_Swarm (F41, no placement) by spawn: PASS, blows 2 and 2, the family on a Link 4, its death seen in both games |
| Wizzrobe (F07) | 1 | 71 | 0 | 0 | 0 | | Wizzrobe, Treant | covered (Electric, Electric_Senior) |
| Evermean (F17; Dummies) | 0 | 106 | 0 | 257 | 0 | 5 Presence | Treant, evermean-death | covered (surface); the Depths' Treant_E not run |
| Aerocuda (F51 F88) | 8 | 237 | 0 | 62 | 8 | 12 Presence | Toby, Lizalfos | covered (Junior) |
| Octorok (F81 to F85) | 0 | 177 | 9 | 4 | 0 | 2 Presence | | not covered: it stayed hidden in four runs (left out, above) |
| Bubbulfrog (F21) | 4 | 26 | 117 | 0 | 0 | | bubbulfrog-spawn | made and compared, no fight (not covered for a fight): by spawn on the cave floor, judged in both games, moving in one (lag 70 ms; the other's error p95 reads nan), FAIL (two unnamed findings: 9 s with no animation update, a ragdoll copy given no pose); no blow either way, and it shot (CaveMaster_Bullet handed over). The camp save's own was made in neither game (left out, above) |
| Bee swarm (F55) | 0 | 0 | 0 | 0 | 0 | no placement | bee-spawn | covered by spawn: judged in both games, FAIL (sync audit rc 1, checker rc 1 with no counted finding); blows 1 and 1, the swarm on a Link 5, its death seen in both games |
| Soldier construct (F04 F95) | 129 | 112 | 0 | 15 | 191 | 29 Presence | Zonau_Robot | covered (Middle) |
| Captain construct (F31 F52) | 10 | 28 | 0 | 1 | 18 | | Zonau_Golem, Chuchu | covered (Junior, Dark) |
| Flux Construct (F18) | 15 | 0 | 0 | 20 | 0 | | | not covered: it flew and was judged moving, but its fight (its blocks) is not recorded (left out, above) |
| Gleeok (F08) | 3 | 10 | 0 | 1 | 0 | | Drake_Mix (Depths) | covered: the King Gleeok flew (Fly_Fly, Fly_Hover, Fly_HoverDash), owner and copy with the same command in 100 % of frames; FAIL (a stutter on its copy); no Link blow landed (it stayed above a sword's reach), the family on a Link 13. The D-6 Fire Gleeok on the surface stood in Wait (left out, above) |
| Yiga: footsoldier, blademaster, archer (F19 F33 F34 F53) | 0 | 149 | 8 | 4 | 2 | 136 Presence | yiga-spawn, Assassin_Depths | covered by spawn: a footsoldier and a blademaster made by game A at the Aerocuda place, both judged in both games; FAIL (checker rc 1, no counted finding); blows 8 and 10, the family on a Link 17. No surface or cave placement stood as an enemy (left out, above); the Depths archers (Assassin_Depths, IsCutAppear) appeared in neither game in its rerun [guess: an Npc_Assassin's event brings them]. The archer (F34) by spawn (yiga-archer-spawn): made and compared (only with B the owner), FAIL (missing, other), but no fight, no blow either way: not covered for a fight |
| Yiga rider (F32) | 0 | 0 | 0 | 74 | 0 | 61 rails | Assassin_Rider (Depths) | not covered: made and compared in both games (owner and copy), but no fight: it stayed at its vehicle's stick, 0 blows either way (FAIL only by the checker's 4 differences) |
| Master Kohga (F54 F69 F70) | 0 | 0 | 0 | 6 | 2 | events | kohga-spawn | not covered for a fight: made by spawn and compared in both games, FAIL (fx, rot), but no fight: no blow either way (made with no vehicle, he did not attack [guess: his fights are his vehicles']). His placed fights are an event's (left out, above) |
| Temple bosses and their Depths rematches (F23 to F26, F36) | 0 | 0 | 0 | 19 | 9 | 13 Presence, 16 events | DungeonBoss_Underground (Depths) | covered: the Mucktorok's Depths rematch made and judged in both games; FAIL (sync audit rc 1, checker rc 1 with no counted finding); blows 7 and 7, the family on a Link 13. The Seized Construct made by spawn (zonaiboss-spawn) NOT JUDGED: it threw both Links 24 m down off the Aerocuda place (A at 115 s, B at 45 s); its copy was judged in both games. The temples' own fights, the Uncleared forms and the Spirit Temple's placed boss wait on quest flags and events |
| Moragia, Phantom Ganon, Ganondorf (F79 F86 F58 F59) | 0 | 1 | 0 | 8 | 10 | Presence and events on all | phantomganon-spawn, ganondorf-spawn | Phantom Ganon covered by spawn: FAIL (stutter, arm-extra, other; a Link fell after the fight), blows 1 and 11, the family on a Link 9. Ganondorf covered by spawn: FAIL (other; a Link fell after the fight), blows 0 and 2, the family on a Link 68. Moragia (F79) not run: one placement, inside its quest's Presence and event |
| Shrine practice construct (F57) | 0 | 0 | 0 | 0 | 12 | shrines | | not covered: shrines are not a survey layer |

By layer, judged runs now stand in all three: the sky islands (the Chuchu and captain construct places, judged before this pass), the surface with its caves (every other family before this pass; the Moth Gibdos in Cave_GerudoDesert_0044; the night Stalnox in this one), and the Depths (this pass: the Frox, baby Froxes, Black-horned Lizalfos, AllDay Stalnox, King Gleeok, the Mucktorok's rematch, the Yiga rider). All at the defaults, about 60 fps in both games, records in the coverage worktree's build\survey-depths1 to 4, survey-night1, survey-spawn1 to 3 and survey-boss1; the candidate settings for tonight (`TOTK_COOP_EN_POSE_ALL`, `_PREPUSH`, `_MODELROOT`, `_EASE`, `TOTK_COOP_EN_TEST_POSE`) in survey-cand1.

**Defaults against tonight's candidate settings** (`TOTK_COOP_EN_POSE_ALL`, `_PREPUSH`, `_MODELROOT`, `_EASE` and
`TOTK_COOP_EN_TEST_POSE` on top). Only runs at 58 fps or more in both games count; the runs of 11:15 to 11:26, made with
both of this pass's pairs up, ran at 36 to 57 fps and are left out (build\survey-redo1, -redo2, -cand3, part of -cand5).
Counts are findings; blows are A's, B's and the family's on a Link. Builds: before the merge of main at 1c060021 (net
version 34); the reruns on it follow.

| Type | defaults | candidate |
|---|---|---|
| Frox | FAIL: arm-extra, arm-missed; 4/10/19 (survey-depths3) | not yet judged: the one run at 58 fps had B's Link fall through the floor (the strike, below) |
| Baby Frox | FAIL: stutter; 5/3/0 (depths2) | FAIL: stutter 2; 6/2/13 (cand1) |
| Black-horned Lizalfos | FAIL: checker rc 1, nothing counted; 9/11/7 (depths2) | FAIL: other 3; 7/3/18 (cand1) |
| AllDay Stalnox | FAIL: error 2, missing, arm-extra, pos; 10/2/11 (redo3) | FAIL: 8 (arm-extra 2, error, stutter, missing, pos, rot, other); 8/10/12 (cand1) |
| King Gleeok | FAIL: stutter; 0/0/13 (depths3) | FAIL: other 2; 0/0/7 (cand1) |
| Mucktorok's rematch | FAIL: audit, checker nothing counted; 7/7/13 (depths3) | FAIL: audit, checker nothing counted; 0/6/12 (cand1) |
| Night Stalnox | FAIL: pos, rot, arm-extra; 6/4/6 (night1) | FAIL: 7 (other 2, arm-extra 2, rot, stutter, error); 7/7/9 (cand1) |
| Stalizalfos (spawn, 23:00) | FAIL: missing, other; 1/1/0 (spawn1) | FAIL: other 2, missing; 2/0/0 (cand2) |
| Yiga footsoldier and blademaster (spawn) | FAIL: checker nothing counted; 8/10/17 (spawn1) | not judged: both Links knocked down the place's drop (cand2); rerun at a flat clearing queued |
| Yiga archer (spawn) | FAIL: missing, other; no fight (spawn3) | FAIL: other 2, missing; 3/11/0 (cand4) |
| Bubbulfrog (spawn) | FAIL: 2 unnamed; no fight (spawn2) | FAIL: checker nothing counted; no fight (cand4) |
| Bee swarm (spawn) | FAIL: audit, checker nothing counted; 1/1/5 (spawn2) | FAIL: other; 1/1/5 (cand4) |
| Keese swarm (spawn) | PASS; 2/2/4 (spawn2) | FAIL: error; 2/2/4 (cand4) |
| Phantom Ganon (spawn) | FAIL: stutter, arm-extra, other; 1/11/9 (boss1) | not judged: both Links knocked down the drop (cand5); rerun at the clearing queued |
| Ganondorf (spawn) | FAIL: other; 0/2/68 (boss1) | not judged: as Phantom Ganon (cand5) |
| Master Kohga (spawn) | FAIL: fx, rot; no fight (boss1) | FAIL: fx, rot; no fight (cand5) |
| Seized Construct (spawn) | not judged: both Links thrown down the drop (boss1); rerun at the clearing queued | FAIL: other 2; 7/0/11 (cand5, at the clearing) |
| Yiga rider (Depths) | FAIL: checker nothing counted; no fight (depths3) | not judged at 58 fps (cand3 ran at 38) |

**The Frox and a Link through the floor: the strike setting's, not the game's.** In three of the Frox's four runs a Link fell through the Depths' floor, 1892 to 2389 m. The first was the strike put at its buried origin, 8 m under the floor (638c6a6a keeps a Link's height over an enemy 2.5 m below it). The others came after its Attack_Press, but the put again: in survey-cand1 B's Link was put 8 m from the Frox at the Frox's height (y -477.27, its origin -477.57) at 74.6 s, 0.4 m below where it had stood at 73.7 s (-476.9), and read -479.5 at 74.68 s, 2.6 m under that in 0.08 s, faster than a fall [seen: its audit, the strike line, the Frox's pos lines] [guess: the ground at the put's spot stands higher than the Frox's origin, and the put left the Link inside it]. 7f91324d puts a Link no lower than it stands, for every family. Rerun: queued (survey-redo1, survey-cand3).

**The weather in the Depths (a finding for the weather sync).** In every Depths run of this pass whose audit was read, the sync audit found the guest set to rain (type 1 or 2) all run long while the host showed weather 0 (Mogurudo_Baby, Lizalfos_Dark, Drake_Mix, DungeonBoss_Underground: 19 to 116 snapshots each), and in none of the four surface runs read (Giant_Bone_Night, the yiga, Bubbulfrog and Ganondorf spawns) [seen: their audit.txt]. Why the guest is pinned to rain under the Depths' roof is not read.

**A buried copy (the tester's play of 2026-11-22, 18:09; research notes coverage\play-1809-ambush-read.md).** Game A's desert ambush Lizalfos lay buried under B's stand-in for 166 s while B's copy of it stood drawn in B's own Link and shocked it 62 times. Three fixes, each behind its own setting, none run yet:
- The ambush appears beside its own game's Link only, for an enemy made at run time (`TOTK_COOP_EN_AMBUSH_OWN`, a94088eb).
- The distance hand-over measures from the place before a warp (`TOTK_COOP_EN_HAND_WARP`, d58f76e1).
- A copy takes its owner's buried state (`TOTK_COOP_EN_BURIED`, coop_enemy_copy.c "A buried enemy"): its Tgt sensor in or out of the world, its Tg sensor on or off, and its lock-on valid or not, as the owner's Lizalfos.action.appear set them. Its sensors' layer mask is not carried: the node applies it through a table (main+0x29b9cf0) and no field gives it back as the owner asked.
**Pass:** the desert ambush, or a buried Lizalfos made by `TOTK_COOP_TEST_SPAWN` near both Links. While its owner is buried, its copy has no Tgt body in the world, its Tg sensor off and its lock-on invalid (its "coop: en: buried:" lines). The copy's game's Link can neither lock on to it nor strike it (no "contact on the copy" line for it). With `TOTK_COOP_EN_COND=1` it shocks no Link (no "electrified" line in that game). At its owner's appear all three come back within 10 frames (one change in 3 frames), and the fight then goes on as any Lizalfos's does. The checker's record carries the copy's and the owner's hidden mask ("hm") to show it is not drawn too.

**A copy's flock (the tester's play of 2026-11-22, about 21:00; research notes coverage\play-1809-ambush-read.md 11).** Game 2's copy of a Keese swarm game 1 ran showed its bats in their start grid, wings out, still; game 1's flew. The bats are no actors: they are the members of the swarm component [comps+0x498] (count +0xf0, pointers +0xf8), and each member's update (its class's slot +0x20, main+0x1d69a34) steers it, builds its matrix and puts it on its model, whose own update (main+0x24cc30) runs its animation. The copy's actor runs paused with only its animation driven (its "clip:" line: "driven through the 0xc4 pause mask"), and the members' goals come from the swarm's nodes and their random draws, which no copy runs. So the copy is given its owner's members as they are (`TOTK_COOP_EN_FLOCK`, coop_enemy_flock.c, off by default): the owner states each member's place in the swarm's frame, its turn, fade, flags and model scale, latest-only (ENM_FLOCK), every other frame; the copy's game writes them into its own members at the owner's instant it shows, one writer, and does what the member's update does last (the model's matrix, scale, dirty bit and update). The Bee swarm has the same component and takes the same carry. The bats' flap is no update of theirs either: the swarm's nodes ExecuteASPlayForSwarm and OneShotASPlayForSwarm play an animation command on every member's animation instance (component [comps+0x1f0], main+0x1b567b8), and a copy runs no node: its members were given none, the bind pose. So the owner also states its members' command (member 0's, slot 0), and the copy's game plays it on its members when theirs differs, with the same call. The nodes' play rate is not stated (1.0 is played).
**Pass:** a Keese swarm made by `TOTK_COOP_TEST_SPAWN` between both Links (the keese-swarm-spawn case), with `TOTK_COOP_EN_FLOCK=1`. The checker's flock test (check.py, "Flocks"): in the frames where both games draw it, each member's place in the swarm's frame in the copy's game is within 1.0 m of its owner's at the copy's lag (median over members and frames), the copy's members travel at least half as far as the owner's over the run (a still flock fails), and in at least 80 % of the frames they play the animation command the owner's played within 0.3 s (the record's command hash; a flock that follows its owner in its bind pose fails). A mark picture of each window at the same moment shows the bats flying and flapping in both, none T-posed or in a grid; the hash shows a command was given, not that a clip runs, so the pictures decide the flap. Without the setting, the same run shows the grid (the test fails), so the test sees the fault.

**A swarm's member deaths (the lead, 2026-11-22, after build/survey-flock2's 13 Keese_Cadaver findings).** Read so far [ghidra, research R19 map_part4]:
- A member dies only by the swarm's node OneShotSwarmKillSubActors (calc main+0x259e83c): main+0x1c1595c(S, count, place, step) marks the `count` live members nearest the place off and hidden (m+0x70 |= 3) and lowers S+0x9c, the live count. A blow on the swarm reaches its Life and its graph, which picks the count; the members have no life of their own.
- The fallen bodies come from OneShotSwarmReplaceFallingKeese (main+0x259eae4) and OneShotSwarmCreateRequestDeadActors (main+0x259df20): spawn requests into the holder slot Keese_Cadaver. Both games already made ten Keese_Cadaver children with the swarm, keyed alike by their relation (build/survey-flock2: 43cd1817, f3a0d906, ...); the owner's request then made a second actor of a key it already had ("dup: two in A"), and the other game made none ("missing: in A only"), and the bodies' drops were never sent.
- So the owner's truth is already where the kill happens: a blow on a copy is sent whole to the owner (coop_enemy_hit.c), the owner's graph kills the members, and the flock carry (TOTK_COOP_EN_FLOCK) writes the dead members' flags into the copy at the owner's instant. Not yet carried: S+0x9c, and the bodies.
Design (not built): the flock state also carries S+0x9c; the spawn sync takes a fallen body made in the owner's holder slot as the relation child of that key (the one already there, not a second), and the other game makes it at the owner's place; its drops then go by the loot sync. The Bee swarm's members die the same way [guess: its nodes not read].
**Pass:** a Keese swarm killed by both players' blows (each landing at least one kill). Each member's death shows once in each game; the Keese_Cadaver keys match in both, with 0 dup and 0 missing (check.py's family table); the drops are in both (sync_audit: 0 loot-missing).

**What an enemy carries or drives (the tester's plays of 2026-11-22, 20:33, 20:53 and about 21:20; research notes coverage\play-1809-ambush-read.md 8, 10).** Three faults, one cause: a Zonai part or object an enemy holds, lifts or drives is a loose object to the object sync, moved by world reports from whichever game moved it last, apart from the enemy. A Yiga rider's built vehicle (Assassin_Rider, the Depths Yiga base) had its fans and wing sent by game 1 while game 2 ran the rider after a hand-over; an Aerocuda's barrel was held in the air in the copy's game by the owner's reports alone and fell when they stopped at 20 m; a captain's fused flamethrower was sent for a moment. The rule: what an enemy drives (the build its Rider's ridable belongs to: the ridable, then every part glued to it, ctn_part_edges) is its enemy's. The object sync neither sends it nor takes reports for it in either game; the enemy's owner states each part's place and turn in the enemy's frame, latest-only (ENM_CARRY), and the other game puts its own part of the same key there each frame, through every hand-over (the new owner states, the old one follows). `TOTK_COOP_EN_CARRY=1` turns it on (off by default). The Aerocuda's barrel takes the same rule once the Lifter's carried body is read (not yet).
The tester saw the vehicle fall apart in both windows: in the play's logs game 1 moved its own glued wing to game 2's world reports ("a co-op player moves SpObj_LiftGeneratorWing_A_01 (key 70d26726)"), game 2 drew copies of game 1's moved parts beside its own ("not updated here: a copy"), and game 1's destroy of the wing took the life of game 2's glued wing ("player 1 destroyed ... set off here too") [seen: build\play-2120-vehicle]. A move of one glued body does not break its glue by force: an Autobuild or Ultrahand bond is made with IsBreakable 0 and goes only when a part is destroyed or removed [read: research zonai/physics/README.md, the bond maker main+0x1c05b84]; so the vehicle fell apart by the destroy, with the per-part moves fighting the rigid bonds and the copies drawn beside. Whether a placed vehicle's bonds come from the same maker is not read. Each game finds the vehicle from its own rider (owner or copy, [comps+0x410]) and holds its parts as soon as the rider has it, before any ENM_CARRY names them, so no window remains where either game sends a part; the message only places them. The rule also keeps the destroy from another game off what an enemy holds or drives (coop_players.c destroy_apply).
**Pass:** the Assassin_Rider place with `TOTK_COOP_EN_CARRY=1`, both Links near the rider until it drives off and a hand-over happens. The vehicle stays whole in both games with the rider driving it, through the hand-over: no "I move", "a co-op player moves" or "destroyed ... set off here too" line for its parts in either game while the rider drives it, and the mark pictures show it in one piece. The owner's game is judged on its own first: with no sync write reaching its parts, its glue holds while the rider drives (a mark picture of the owner's window alone, the vehicle whole under its rider, before and after the hand-over, and no part of it in the object sync's lines of that game). The checker's carry test (check.py, "Carried"): each of the first four parts' place relative to the enemy in the copy's game is within 0.5 m of its owner's at the copy's lag (median), before and after the hand-over. A mark picture of each window at the same moment shows the vehicle whole under its rider in both. Without the setting the same run shows the parts' places differ (the test sees the fault).

Not enemies the sync takes, by the census: the Gloom Hands, `MiasmaSwarm` (40 surface, 2 cave and 5 Depths placements,
with `_DekuTree` and `_LastDungeon`; a BSA, a LifeParam and Phantom Ganon's graphs): not an `Enemy_*` name, so
coop_enemy.c `kind_of` leaves them to each game, and with them the Phantom Ganons they become [guess: from the pack's Phantom Ganon graphs]. A fix for the sync, not a
survey place. The dragons (`Enemy_Dragon_*`, not fought), the army managers (`Enemy_Army_Manager_*`, no BSA) and the
parts (weak points, heads, eyes, Dummies, bullets) are not whole enemies (`kind_of`'s comment).

**A copy's flock (the tester's play of 2026-11-22, about 21:00; research notes coverage\play-1809-ambush-read.md 11).** Game 2's copy of a Keese swarm game 1 ran showed its bats in their start grid, wings out, still; game 1's flew. The bats are no actors: they are the members of the swarm component [comps+0x498] (count +0xf0, pointers +0xf8), and each member's update (its class's slot +0x20, main+0x1d69a34) steers it, builds its matrix and puts it on its model, whose own update (main+0x24cc30) runs its animation. The copy's actor runs paused with only its animation driven (its "clip:" line: "driven through the 0xc4 pause mask"), and the members' goals come from the swarm's nodes and their random draws, which no copy runs. So the copy is given its owner's members as they are (`TOTK_COOP_EN_FLOCK`, coop_enemy_flock.c, off by default): the owner states each member's place in the swarm's frame, its turn, fade, flags and model scale, latest-only (ENM_FLOCK), every other frame; the copy's game writes them into its own members at the owner's instant it shows, one writer, and does what the member's update does last (the model's matrix, scale, dirty bit and update). The Bee swarm has the same component and takes the same carry. The bats' flap is no update of theirs either: the swarm's nodes ExecuteASPlayForSwarm and OneShotASPlayForSwarm play an animation command on every member's animation instance (component [comps+0x1f0], main+0x1b567b8), and a copy runs no node: its members were given none, the bind pose. So the owner also states its members' command (member 0's, slot 0), and the copy's game plays it on its members when theirs differs, with the same call. The nodes' play rate is not stated (1.0 is played).
**Pass:** a Keese swarm made by `TOTK_COOP_TEST_SPAWN` between both Links (the keese-swarm-spawn case), with `TOTK_COOP_EN_FLOCK=1`. The checker's flock test (check.py, "Flocks"): in the frames where both games draw it, each member's place in the swarm's frame in the copy's game is within 1.0 m of its owner's at the copy's lag (median over members and frames), the copy's members travel at least half as far as the owner's over the run (a still flock fails), and in at least 80 % of the frames they play the animation command the owner's played within 0.3 s (the record's command hash; a flock that follows its owner in its bind pose fails). A mark picture of each window at the same moment shows the bats flying and flapping in both, none T-posed or in a grid; the hash shows a command was given, not that a clip runs, so the pictures decide the flap. Without the setting, the same run shows the grid (the test fails), so the test sees the fault.

**The flock runs of 2026-11-23.** The tester's case (keese-place-swarm-flock, build/survey-kpsw3, 58.9 / 58.4 fps): PASSED on the flock test, the copy's members 0.01 m (in A) and 0.19 m (in B) from their owner's at the median, travelling 146 % and 125 % of theirs (within the shaking rule), the owner's command played in 100 % of the frames; the mark pictures at w0040003 show the bats scattered in flight in both windows. Without the carry (keese-place-swarm, build/survey-kpsw2): 1.68 and 1.85 m, and game B's picture at w0037003 shows its bats in straight rows, the start grid the tester saw, but B ran at 57.5 fps: not judged. kpsw3's two other findings are not the flock's: the owner's stutter over 1.5x in A, and the old owner's view stepping back 1.11 m at a take-over (PLAN.md "The take-over pops"). The bee swarm (bee-flock, build/survey-flockb, 59.8 / 59.9 fps): 0.09 and 0.06 m, travel 101 % and 100 %, command 100 % in both directions; its one finding is the Aerocuda's drawn pose there (1.6 m); the bees are a few pixels in the pictures, which cannot tell their flap.

**A swarm's member deaths (the lead, 2026-11-22, after build/survey-flock2's 13 Keese_Cadaver findings).** Read so far [ghidra, research R19 map_part4]:
- A member dies only by the swarm's node OneShotSwarmKillSubActors (calc main+0x259e83c): main+0x1c1595c(S, count, place, step) marks the `count` live members nearest the place off and hidden (m+0x70 |= 3) and lowers S+0x9c, the live count. A blow on the swarm reaches its Life and its graph, which picks the count; the members have no life of their own.
- The fallen bodies come from OneShotSwarmReplaceFallingKeese (main+0x259eae4) and OneShotSwarmCreateRequestDeadActors (main+0x259df20): spawn requests into the holder slot Keese_Cadaver. Both games already made ten Keese_Cadaver children with the swarm, keyed alike by their relation (build/survey-flock2: 43cd1817, f3a0d906, ...); the owner's request then made a second actor of a key it already had ("dup: two in A"), and the other game made none ("missing: in A only"), and the bodies' drops were never sent.
- So the owner's truth is already where the kill happens: a blow on a copy is sent whole to the owner (coop_enemy_hit.c), the owner's graph kills the members, and the flock carry (TOTK_COOP_EN_FLOCK) writes the dead members' flags into the copy at the owner's instant. Not yet carried: S+0x9c, and the bodies.
Design: the flock state also carries S+0x9c (built: coop_enemy_flock.c, the live count); not built: the spawn sync takes a fallen body made in the owner's holder slot as the relation child of that key (the one already there, not a second), and the other game makes it at the owner's place; its drops then go by the loot sync. The Bee swarm's members die the same way [guess: its nodes not read].
**Pass:** a Keese swarm killed by both players' blows (each landing at least one kill). Each member's death shows once in each game; the Keese_Cadaver keys match in both, with 0 dup and 0 missing (check.py's family table); the drops are in both (sync_audit: 0 loot-missing).

**Family findings of the first run (read from its kept records, 2026-11-19).** Each item gives the cause, how it is
known, and the fix or follow-up.

1. **Drake (Gleeok): pos ×6, rot ×4.**
   - Cause [read]: every finding is on the Gleeok's `Enemy_Drake_Attention` parts, none on the Gleeok, which stood.
     Its ActorHolder `Head_Attention` holds three, bound to each head's `EyeBall` bone, the holder their parent (the
     census). So each game's Gleeok, owner or copy, made its own three, logged "made here: sent to the others". The
     spawn sync also made the other game's three in each game, standing free where they were announced: six in each.
     The checker compared one key's head-bound part in one game with the free one in the other, 1 to 6 m apart.
   - Fix (written and syntax-checked, not built: needs a rebuild of both games' exes): `coop_enemy.c kind_of` leaves
     `Enemy_Drake_Attention` out, so neither the enemy sync nor the spawn sync takes it (the object sync takes no
     `Enemy_` name), and each game keeps its own Gleeok's three. The Hinox's two leg marks, `Enemy_Giant_Attention`
     (its ActorHolder `Leg_Attention`), are the census's only other attention actors and showed the same in the Giant
     run (dup two in A for 98 s, pos 1 to 4 m, unpaired: its eight other families' findings), so `kind_of` leaves
     them out too.
   - The general case (written and syntax-checked, not built or run). A part that every game's parent makes is made
     twice in a game that gets the other's SPAWN before its own parent makes it, because the "own one within 3 m
     takes its key" test in `spawn_make` finds none yet. The Moriblin_Bone run shows it on an Evermean, `dup` two in
     B for 81 s [read: B made A's `f605277f` at its request, then its own woke at the same place and was sent under
     that key]. The Golem run shows it on the Talus's arms (item 4). A name or a family can't tell such a part from
     what only the owner's AI makes (a Wizzrobe's summons), so `coop_spawn_sync.c` decides per actor, with two rules
     (`enemy-sync.md`, "Enemies made at run time"):
     - A part whose update parent is this game's copy of an enemy is not sent: the copy's AI is off, so its own body
       made it, and the owner's game sends its own. The parent is read from the actor's update dependencies, the
       ring at +0x1c0 into the edge table main+0x281168 walks [read]. That a holder child or a Talus arm has such an
       edge to its enemy is a guess: the census's `DependencyWithHolder: Parent` names one, and the code that makes
       the ActorHolder's children is not read. If it has none, the rule never fires and the next one still holds.
       When the owner's SPAWN comes, the nearest unkeyed part of that name the copy made, within 20 m, takes its key.
     - This game's own new actor where one made here for another game stands, of its key or its name within 3 m,
       takes that key, and the made one is deleted. This holds whatever the parent, and covers the Evermean and the
       arms in either order.
     The Drake and Hinox marks stay out by name as well: they have the enemy sync's cells, and a copy's mark would be
     bound to its owner's pose against its bone.
2. **Treant (Evermean): unpaired ×3.**
   - Cause [read]: three Evermeans woken in B were listed by address for 2 s (63257, 63258), then carried their keys
     in both games from 63259. That is the spawn sync's scan, which keys a new actor after four scans 0.5 s apart
     (`SCAN_SETTLE`).
   - Fix (`check.py`): an actor listed by address is not counted unpaired in its first 3 s (`UNKEYED_S`). The kept
     record now passes, and so does step 6.2's seniors record, whose one unpaired Octorok was the same settle.
3. **Moriblin_Bone: error, command, phase, arm-missed, arm-extra and lag.**
   - Cause [read: the records' roles]: all six are on one Junior while B ran it. B ran it twice: the 8 s from 60559
     to 60567, between A's first pause and B's first pause, and from 60644 to the record's end at 60648, which fell in
     a 5 s stand of A at its 122 s (its audit's menu 1 from 60643 to 60647, after "I made GameDataActor"; its cause
     not read, and no other family's A stood then). The checker leaves out frames while either game stands, so the
     findings come from the first window [inferred from that rule], where B was measured in its first seconds as the
     new owner. These are
     the take-over's first seconds `step6_b.txt` moved its own pause away from, and step 6.1's open fresh-owner arming.
     A, now the copy, armed in all its armed frames without its owner. A ran it well outside that window: lag 60 ms,
     error p95 3 cm.
   - Fix (the harness, after the second survey): the pauses are spaced as above, A's first at 32 s and B's at its
     50 s. Another way, not taken: leave a copy's first seconds after a take-over out of lag and error in
     `check.py` (the other builder's part).
4. **Golem (Talus): thrown-blow ×1.**
   - Cause [read]: no rock and no throw. The blow's record read `b92` 0 and `nam` "" (no thrower). Its contact line
     named no attacker ("-") and the Talus's own body as the striking object, 9.4 m from B's Link. `check.py
     thrower_of` fell back from the record to its test for older records and took the Talus for a body it had thrown
     itself.
   - Fix (`check.py`): a record that has `b92` decides alone. The blow is now judged as a copy's blow, made while its
     owner had an attack armed.
   - The Talus's four arms in B only for 101 s are item 1's doubling [read: both logs and records]. A's Talus made
     its arms and sent them (`2f9047da` and three more), B made those four for A, then B's own Talus made its four and
     sent them under the same keys (a key comes from the name and the place). Neither game's own arms are in its
     record; the four B made for A stood free at the place A had announced. Fixed by item 1's rules.
5. **Sandworm (Molduga): fx ×1.**
   - Cause [read]: B's Molduga played `BombNotEat` twice at 61831.84. A's copy first appeared at 61831.96, just after
     A's put, so there was no copy to play it. `check.py`'s `near` takes half a second either side.
   - Fix (`check.py`): an owner's effect or sound from before its copy's first frame in the other game is left out
     and counted on its own line.
6. **Golem_Fort: the sync audit's mismatch.**
   - Cause [seen]: two wooden fence boards (`Obj_ShieldFenceWood_A_M_04`), about 9 m above the fort Talus and 6 m
     beside it, so on its back [inferred from the places]. B owned them
     (the object mirror), and A held them 1.46 m off, allowed 1.13, for two snapshots at 28.9 s while the Talus's
     GetUp ran in both games. [guess: A's own copy of the Talus, rising on its own clip, carried A's held boards.]
   - Read after: they don't rest on the Talus. Each board's placement has a Phive `ConstraintLink` of type `Fixed`,
     not breakable, whose `Refer` is the fort Talus `pc8344ccd6156d492`, and the Talus links to both
     (`RespawnFlagSyncLink`). So every game's Talus carries its own boards, and the object mirror made B, whose Talus
     moved them with no stand-in within 3 m (`coop_players.c prop_fn`'s rule for a placed object), their sender, while
     A held its own to B's place.
   - Fix (written and syntax-checked, not built): `prop_skip` leaves `Obj_ShieldFenceWood_A_M_04` out, so each game's
     Talus keeps its own. In the Banc files of 1.4.3's MainField, the map's 7919 constraint links include 12 to an
     enemy, all of them these boards on fort Taluses (two each). These are also the only placements of the name, so
     the name stands exactly for "fixed to an enemy by its placement". Reading the constraint from the actor at run
     time is not read (the physics constraint's layout); a placed object knocked about by an enemy, not fixed to it,
     is still sent by whichever game moved it, as before.
7. **Zonau_Robot: phase ×1.**
   - Cause [seen]: phase p95 0.101 s against the 0.1 s bar, on the Middle A ran, with lag 60 ms, error p95 3 cm,
     command 99 % and arming 100 %. Pairing its frames at the 60 ms lag puts the excess in two clips, `c646a2c9`
     and `0bd501c0` [an estimate by this reading, not check.py's; the clips' names not read].
   - Follow-up: name those clips. Nothing to change at the bar.

**The third survey's two crashes in game B (2026-11-19, on 0fb745b9), read from the kept records.** Neither came from
the changes since e54ca0e4 that write game memory [read for each]: the clip node move (c652409e) logged no move in the
Golem_Little game and only on a Little Construct copy in the Zombie_Boss game, its writes inside node records of its own
slot; the frame record reads only; the spawn sync's new paths logged nothing in either game; the fort boards are a name
left unsent. Both are older paths that this survey's places reached for the first time.
1. **Zombie_Boss: FATAL in main+0x187db28 reading 0x362dfd578.** A shot prepare of the electric Chuchu (main+0x1bf9af8,
   through main+0x9d5608 to the actor create main+0xa6d7f0, which copies each text cell's text) [read]. Its request
   block's cell 1, `XLinkKey` type 1, points at +0x98 to the text `Attack` in A's heap, and A's log names that address
   a FOREIGN ADDRESS; B's copy was given it as it was [read: both logs]. No Chuchu shot in the earlier surveys [seen].
   **Fixed:** the owner puts a text cell's text in the block's unused cells and points the cell there (coop_enemy_shot.c
   texts_inline); a copy given a text cell that still points out of the block makes no call and logs it.
2. **Golem_Little: FATAL in main+0x1920 reading 0x1f.** The node tick called itself at main+0x1dd8 with node 36 of
   its graph's list null [read: the bytes at lr]. Right after the survey's travel made the Little Constructs, B asked
   the copy at 1d085c660 for verb 8 with force: the address the Bokoblin Junior copy 50c9d02e had held until the travel,
   and verb 8 that Bokoblin's brain verb in A's log, while no Golem_Little had stated one [read: both logs; the Golem
   498e1ab6 alone then shows verb 8]. B took the Golem_Littles over, let them think again, its brain hold turned a verb
   away, and the crash came 0.2 s later in the first frames of B running them [read: the log]. The cause: a cell that
   starts again for another actor in a gone one's memory (map_touch) kept the old actor's shown state and brain hold, so
   the copy hold forced a Bokoblin's verb on a new Golem [read: map_touch's list of what it clears; the reuse of that
   cell inferred from the address]. That the forced verb broke the graph is B.37's reading, the same function and read.
   **Fixed:** map_touch clears the shown state and the brain hold with the rest. A crash again in main+0x1920 would
   point at the take-over's switch back on a graph that never ran.

**Stutter in the third survey: real, and fixed in the design (2026-11-19).** The per-frame record showed it first:
- **What a copy did [read: the records].** A copy never repeated a frame (one in 914 to 1008 moving frames), but 2 to
  3 % of its moving frames were double steps, and its owner had none. The running Wizzrobe's owner went 0.10 m every
  frame whatever the frame took. Its copy went 0.14 to 0.18 m in the frame after a 24 to 31 ms one and 0.06 m in the
  9 to 12 ms one after it. Each copy step was the enemy's speed times the previous frame's counter time.
- **Why [read: the code].** The game steps by the mean of the last five display intervals (`frame_rate.c`), so
  everything it moves goes the same distance every frame. The co-op frame stamp was the performance counter at phase 0.
  So the owner's even motion was stated at uneven times, with velocities between 4 and 10 m/s for a 6 m/s run, and
  the copy, placed at the counter's T, moved by each frame's own time against a world moved by the game's step.
  A player sees the copy shudder against the ground and the camera when the frame times alternate.
- **Fix.** The stamp goes on by the game's step each frame (`frame_step_game_us`) and is pulled toward the counter by
  a sixteenth of the difference, at most 1 ms a frame. It is set to the counter when 100 ms off (`coop_sess_phase0`).
  `TOTK_COOP_WALL_STAMP=1` gives the counter as before. The frame record is stamped with it too, so the checker
  measures motion against game time from now on; check.py is unchanged.
- **Before and after, simulated from the kept frames** (the scratch script simpace.py: the owner's frames as states,
  each copy frame placed by the Hermite interpolation at stamp minus 100 ms). Simulated with the counter, the copy's
  jerk came within a few percent of the measured one, so the simulation reproduces the build:

  | Copy | jerk measured | simulated, counter | simulated, paced | doubles counter → paced |
  |---|---|---|---|---|
  | Wizzrobe in A | 157 | 158 | 31 | 30 → 6 |
  | Wizzrobe in B | 130 | 146 | 24 | 21 → 2 |
  | Giant in A | 79 | 80 | 13 | 15 → 1 |
  | Sandworm in A | 370 | 353 | 74 | 32 → 1 |
  | Moriblin_Bone in A | 105 | 89 | 21 | 33 → 3 |
  | Horablin in B | 171 | 169 | 62 | 8 → 2 |

  The owner's own jerk on the paced stamp falls about by half, its even steps no longer read at uneven times. The
  Horablin copy keeps 2.7 times its owner's on the paced stamp, its double steps also after uneven frame pairs; the
  rest is not read.
- **Not run.** A runtime rebuild with no hook-list change; the next survey's stutter lines are the test.
- **The fourth survey (on 676c4917): one-sided, and what was built was not what was simulated [read: the Bokoblin
  run's records].** Copies in B of A's enemies went to 2.6 to 5.0 times their owners', copies in A to 0.1 to 0.5,
  lag 80 ms. The stamps did not drift: each game's stayed 0 to 28 ms behind its counter at every s line. But their steps
  came in pairs, 34 ms then 0.6 ms (513 such in B, 278 in A, over 6900 frames): the built stamp added the game
  clock's change since the last phase 0, and that clock is added to at each present, on the present's own thread, so a
  phase 0 now and then saw two steps and the next none. A copy placed at such a T stood a frame and stepped twice, and
  the checker read the record's 0.6 ms steps as great speeds. The simulation above added one step a frame, the mean
  of the last five intervals. The stamp now adds the game's step once a phase 0 (`frame_step_now_us`), as simulated.
- **The fifth run at west (on b5b7b8a3): stutter fixed both ways (copies 0.68 to 0.95x), phase worse [read: the
  records and logs].** With the counter's stamp (third survey) every west copy's phase p95 was 0.016 to 0.059 s, and
  its clip trailed its owner by the same 75 ms as its place. Now the copies of A's enemies read 0.033 to 0.078 s, and
  those of B's 0.08 to 0.108 s (three over the 0.1 s bar). In A their clip trailed by 95 to 130 ms against a place lag
  of 75 ms, its clock 1 to 2.5 units behind for a minute at a time while it played 4 % fast. That is a clock steered
  at a T that ran fast while the clip could not keep up. The cause is the delay: with the counter's stamp it sat at
  its 50 ms floor nearly always; with the paced one, each stamp up to 28 ms behind its own counter, the clock samples
  spread wider and the delay rode between 50 and 73 ms at up to 1 ms a frame. Each move of T beyond the stamp's step
  reached the place at once and the clip through slots_apply's steering, cut to the band at once when ahead and at
  most 10 % faster when behind, so it left the clip behind. **Fixed:** T as shown goes on by this game's stamp step,
  the estimate's and the delay's moves eased in at most 0.25 ms a frame (`clock_step`); a set estimate or T 100 ms off
  is taken at once, as a jump. Place and clip now see one smooth T. Not run; the lag (70 to 80 ms against 60 to 70)
  stays as wide as the samples' spread makes the delay. The one stood copy (B's Junior p718f, 1.0 s before its take
  over, at the bar) is not read.

**The arming left in the fifth survey (2026-11-19, on b5b7b8a3), read from the Moriblin, Zombie and Golem records.**
Every case but one is a clock written back with its clip nodes left where they were. c652409e moved the nodes only
with a clock written on.
1. **Moriblin_Middle pe2251e4b7545f750, run by B (copy in A): arm-missed and arm-extra.** Every swing armed in both games
   within 70 ms, except at the hand-over at 82260. A, the old owner now a copy, had its clock written back from 14.50 to
   11.87 at 82259.72 and armed at clock 25.36 to 27.86 while B armed at 28.37 to 31.37: 37 ms before its owner instead
   of 70 ms after [read: both records' frames].
2. **The same, run by A (copy in B): lag 350 ms, command, phase and both arming findings.** A checker artefact. The
   enemy moved in only 153 of A's frames, all within 2 s of its three take-overs, where the copy eases between two
   places; the lag was fitted 350 ms on them. The copy followed every clip and arming by 75 ms [read: its frames and my
   own fit]. Leaving out the take-over seconds, or fitting on the median, moved other copies' lags on the kept records
   (west's p7416 to 160 ms and a new arming failure). **Fixed in check.py afterwards (survey 6's round):** the fit
   takes a lag only where over 20 of the copy's frames pair with its owner moving, and for this copy that count grew
   with the lag: 3 frames at 60 ms, 5 at 80 ms (mean place error 0.015 m, the least of all), over 20 only from 350 ms,
   so the first long lag that passed was taken. The lag is now fitted only when the usual 70 ms itself pairs over 20
   frames, else taken as 70 ms, as for a copy that moved too little. On 20 kept records two copies change: this one
   (its five findings go) and the third survey's Zonau_Robot_Middle p90760799d59e1297, run by B (14 frames at 60 to
   80 ms, error 0.022 m there, its lag fitted 190 ms; its copy armed 60 to 75 ms after its owner in every swing; its
   command, phase and both arming findings go).
3. **Zombie_Junior p99e735c93f785a2a, run by B (copy in A): arm-missed and arm-extra.** The hand-over at 84176: A's copy
   armed at clock 51.99 against its owner's 55, its clock written back as in 1 [read]. B's copy did the same at 84103.5
   (50.09) for the swing run by A, there within the bar. The 84082 swing that A's copy armed for one frame came in A's
   scripted pause, when its world and its copies' clips stood; the checker had already left those owner frames out.
4. **Golem_Junior p4eacdd6cc5cfa8b0, run by A (copy in B): arm-missed.** B's copy ran its looping clip 4156ff05 through
   the window 40 to 50 with no arming twice, after the owner's wraps at 83241.5 and 83246.9, while its clock followed its
   owner's [read]. The owner wrapped to 0 a moment before the copy, the copy's clock was written back across the clip,
   and its node stayed at its end [guess: such a node raises nothing until a new play; it armed again at each new play].
**Fixed:** the nodes move back with a clock written back (`nodes_shift`; their time before the step and time played not
below 0). The node move is logged for the first 6 of each copy. Not run.

**Survey 5's Zombie_Boss thrown blow and survey 6's phase (2026-11-19).**
- **Zombie_Boss "thrown-blow" (48 blows in B, 84348.2 to 84349.1) is no throw [read: both games' records and logs].**
  The body that struck B's Link was the electric Chuchu p4e7483b3015f2a8b, a placed enemy never lifted (no Liftable
  or throw line in either game), striking with its own body (byte +0x92 at 0). The frame record's blow lines named
  the Zombie_Boss_Junior as the contact's attacker (`nam`), so check.py's thrown-body rule took the Zombie_Boss for
  its thrower. Its bullet had struck B's Link 50 ms before. The lift fix is the Liftable's thrown state, which this
  never reached, so it could not apply. Why the game's contact named the Zombie_Boss is not read [guess: that
  contact's attacker link left over from the bullet's]. **Then fixed:** the frame record carries each actor's Liftable
  state as a twelfth element (coop_check.c liftable_of: 0 with no Liftable, else 0x80 | state, as EnState.lift). On a
  record that has it, check.py takes a blow as thrown only if the body was in the thrown state 6 in either game within
  3 s before it. Records without it judge as before (nine kept records unchanged). On the Zombie_Boss record given that
  element, never 6, the finding goes; with the Chuchu set to 6 around its blows, it comes back. Its 48 blows then count
  as a copy's blows with its owner unarmed. That is the electric Chuchu's own body; not read further.
- **The phase tail's cause [read: the records and clip_drive].** The three Juniors' copies in A had their clip stand
  on every second or third frame, 31 to 50 animation updates of 61 calcs a second, under the game's 0xc4 pause mask
  (gate C), which the mod drives only after 0.25 s and only in frames with no update. A catch-up of at most 10 % cannot
  make up a frame with no step, so the copy fell behind to the 3-unit write and again, every 0.2 to 0.3 s. Simulated
  with smooth steps, the built catch-up keeps p95 at 0.015 to 0.025 s, so the catch-up was not the cause. Replayed from
  the recorded steps, with writes at 3 units the p95 is 0.085 to 0.092 s against 0.101 to 0.106 s measured; at 1.5
  units it is 0.044 to 0.047 s, with about twice as many writes, each half as deep. **Changed:** slots_apply writes a
  clock 1.5 units behind, still 3 ahead. The TreeHouseTop copy at Bokoblin_Boss (0.418 s on 454 frames) is another
  case, not read. Why the mask holds these copies is still R32's guess, this game's battle LOD manager.
- **Phase in survey 6 (on 3ae53ce7, with d9b5dbf6).** Bokoblin_Boss went from 5 phase findings to 1. Bokoblin still
  has 3, at 0.102, 0.103 and 0.111 s. Its copies' clip lag now matches their place lag: 75 to 90 ms against 75 ms,
  median offset -0.07 to +0.07 units, where survey 5 had 95 to 130 ms [read]. What is left is a tail: at its 5th
  percentile the copy is about 2.9 units behind, just short of the 3-unit clock write [read]. That fits the slow
  catch-up of slots_apply when behind, at most 10 % faster [guess, not read].

**Survey 7's Bokoblin_Boss "draws" (2026-11-19, on 25e5fda4).** Three findings, of two enemies [read: both games'
records and logs, build/survey/Bokoblin_Boss].
- **Guard_Middle p347b5af4c2c31870, a layer name, run by B then by A: its copies made none of four.** B's owner told
  Drawn (verb 57) at 90657.03 and its AI drew the horn (slot 5) at 90658.42, at DrawHorn clock 6; A's copy ran verb 57
  for 6 s, its graph 8 or 9 times a second, its DrawHorn clip crossing clock 6 by play once (A's frame lines, at
  90658.40) and otherwise by its clock written (it ran at about 35 units a second against its owner's 5, written back
  each time it was 3 units ahead), and drew nothing; it made no put-away for B's at 90674.65 either. Run by A, its AI
  drew at 90746.15 and B's copy drew nothing; only the later put-away came by B's copy's own action. The Drawn and
  Sheathed graphs (Bokoblin.action.drawn.module, sheathed.module) are a Simultaneous of the clip's play and a
  BoolSelector on `QueryASGetTriggerEvent`: the call is made only on a graph tick that sees the clip's one-frame trigger
  (the slot's trigger words E+0x30, which every AS update rebuilds, research G5 3.1) [read: the graphs]. The copy's
  graph ticks seldom while the mod drives its clip [guess: the trigger came and went between two ticks; not logged].
  The fourth survey's 0.85 and 0.98 s late draws are the same node.
- **Boss_Middle p918d1c899f92b6ec, run by B: the first draw.** B's AI drew the horn at 90651.52, 0.17 s before A made
  the enemy (A's load put slot 5 away at 90651.69). A's copy noted the first word and made no draw until the owner's
  put-away at 90654.38, playing UseHorn meanwhile [guess: with the horn put away; the shown byte reads 1 in both games
  throughout, so the record does not say where it sat].
**Fixed:** a copy whose actions the layer runs follows the stated word as every other copy does, and the node's own
draw or put-away on a copy (returning to main+0x25260ac) is refused under the action (`en_act_refuse`; the node uses
nothing the call answers). A copy's first shown word draws each slot drawn there whose last call in this game was no
draw (`dp_here`, every call made here), if the slot holds a thing; a clear bit is no sign, so no put-away is made then.
Its premise, that a node draw's slot stays drawn until a node put-away or a drop, held in the kept records: of 228 node
draws by an owner (157 in sv3 to sv8's copies, 71 in survey 7), none had its slot's next call a put-away by other code.
A copy's replay calls turn its own stated word too, so after a take-over it states its last. `TOTK_COOP_EN_TEST_SKIP=w`
and `f` leave the two parts out; `step6_run.ps1` counts the new refusal as carried. A runtime rebuild, no hook-list
change; syntax-checked, not built or run. The kept
records cannot change; the next survey shows it.

**Survey 7's flips, read (2026-11-19, on 25e5fda4) [read: the four families' records and logs, copied before survey 8].**
Four families failed on one finding each after passing in survey 5 or 6. None is a measure sitting at its bar:
- **Keese "phase" (0.304 s against 0.1): a real fault, shown by where the Keese happened to hover against the send
  rule's 40 m.** The owner states an enemy with no Link within 40 m that does not move once a second (S 6.1). A's Keese
  p474785cb8864707b hovered 40.01 m from B's Link and 44.8 m from A's (the seconds' lines' `links`), 1 cm past that
  edge, so B's copy took one state a second for 4 s (93669 to 93673, "1 states taken", gaps 999 to 1016 ms; B's other
  Keese copy, p474785cb94d3146d, took 53 to 60). A's game moved its Hover clock 15 units a second at
  rate 1; B's copy, run on at the stated rate, went 15 units ahead in each second and was written back at each state,
  up to 13 units (0.43 s) off. Each run's Keese hovers about 40 m from the Links' puts, so a run tips either side
  of the edge [guess: the frame records of surveys 5 and 6 were not kept]. Survey 4's Keese failure was stutter, not
  this. **Fixed:** the owner states the pace its game moved each slot's clock (`slots_pace`, the slot's `pace` byte),
  and a copy runs a clock on past its newest state at that pace (`TOTK_COOP_EN_TEST_SKIP=c` leaves it). The pace is
  stated after 8 frames of a command, and a state is sent when it is first known or moves by a tenth. Replayed on A's
  frame lines with its states once a second, the copy's phase p95 over those 4 s would be 0.023 s, against 0.467 s at
  the stated rate (0.400 s with no state sent for the pace, as the first second of each command has none). A runtime
  rebuild, no hook-list change; syntax-checked, not built or run. A run shows it in the copy's motion line: "N run on
  at a stated pace, slot 0's last P of its rate".
- **Zombie "stood" (1.4 s against 1 s): the run's start makes it.** B claimed the three Gibdos at 92925.1 inside its own
  load stand after the put (its audit's menu seconds 92924 and 92925), ran them in its reduced body, and stopped running
  them; it offered them at 92927.37 ("this game no longer runs it": coop_enemy.c own_pass offers 0.5 s after a game
  stops running an enemy) and A took them at once. A's copy paa789332083fd686 stood from 92926.0, the end of B's stand, until then. It needs the claim to land in a
  load stand, so it comes and goes with the two games' load timing. Not a fault of the copy; the half-second offer of a
  game that stops running an enemy it claimed in a load could be shortened [guess: not read further].
- **Golem "fx" (4 of 6): a rare real fault, a hand-over seam.** B offered the Talus to A at 92129.70 (A's Link nearer),
  A took it over at 92129.75, and B started AttackHit_Right at 92129.82 as its last act as owner [inferred from B's
  clock, written back only at 92129.85; the log's stamp bounds the switch only to after 92129.80]. A was the owner by then, so it replayed nothing, and its own graph did not start it [guess: the node was behind
  it in the clip it took over]. The
  second missing one is the same key's sound. It needs a hand-over within about 0.1 s of an effect by key. Not
  fixed: a new owner would have to make the effects its old owner stated after the take-over (follow-up).
- **Bokoblin_Boss "draws": the run's start, and a fault now fixed.** The counted one was the Boss_Middle's first draw,
  made 0.17 s before the copy's game had the enemy (above; fixed in badf885b). The Guard_Middle's draw failures, the
  layer's node missing its trigger, were in every kept Bokoblin_Boss record (surveys 3, 6 and 7: 0 to 67 % found), but
  the survey counts a family's own names only, so survey 6 passed with them in its record (0 and 50 %), and survey 4
  with four of its draws logged as left to the layer's action.

**When a family counts as passing (the stop rule).** One three-minute run samples a few seconds of the cases that fail
(a hand-over within 0.1 s of an effect, a Keese hovering still just past 40 m, a claim inside a load), so one run's verdict
flips on one finding. So:
1. A family **passes** when it passed the last two surveys run on the same sync, or three of the last four.
2. Its failing finding does not hold it back when that finding is read and is one of:
   - **noise:** the measure within 10 % of its bar, and the frames show no difference a player would see;
   - **the run's own timing:** the scripted pauses, puts and loads (a claim inside a load stand, an owner's act before
     the copy's game had the enemy), named in this section;
   - **a known fault written here with its follow-up:** read, its cause stated, and the next survey not depending on it;
   - **pending a fix:** a fix committed for it and not yet run, with the record line named that shows it worked. The
     family is pending, not passing, until a survey on the fix shows that line and no new finding.
   It still holds the family back when it is read as a fault that has no fix or follow-up written, or not read at all.
3. A finding of one family's names seen at another family's place (the survey counts a place's own names only, as the
   Guard_Middle's draw failures at Bokoblin_Boss were not) counts against the family whose name it is.
4. The surveys **stop** when every judged family passes by 1 or 2, with no FATAL and no refused call in the last two.
   A family NOT JUDGED in the last two runs is listed apart, with what its place or script lacks.
By this rule, on survey 7:
- Zombie: the run's timing, so it passes on surveys 6 and 7 with this read.
- Golem: a known fault with its follow-up written above; it passes if survey 8 shows nothing else.
- Keese: pending 61976521's pace. Settled by a copy's motion line with frames "run on at a stated pace" and its
  phase under the bar, or by a run whose Keese stays within 40 m.
- Bokoblin_Boss, and the Bokoblin line for the Guard_Middle: pending badf885b. Settled by "equip: the copy ... draws
  what its slot 5 holds: its owner's first stated word" or a judged first draw found, and the Guard_Middle's draws and
  put-aways found in the copy's game (95 % or more) with "OneShotEquipmentUserRequestChangeState's draw or put-away"
  refused under the action.

**Survey 8's Bokoblin and Lizalfos findings (2026-11-19, on d3165751) [read: both records and logs, copied before
survey 9].**
- **Bokoblin "anim" x3 are no copy's.** The camp's Dark p01e285ef56523487 and Juniors p5cb495b6422fa7c4 and
  p8e74ea9ed3be09ca, at the start spot, read "r" in both games' seconds' lines (resting, run by neither) from before
  the puts, 93 m from both Links. A showed Squat standing at clock 3.593; B showed WaitBattleLODMgr_WaitAtCamp, its
  clock moving 0 to 1 unit a second: each game's battle LOD manager parked its own actor with a clip of its own. There
  is no copy, so no copy-side system overrode an owner's command, and badf885b's refusal (only under a copy's action)
  cannot touch them. Not new: the same four camp enemies turned between Squat and WaitAtCamp in each game at its own
  moment in survey 4's Bokoblin record (its seconds' lines; its one anim finding was another Junior's Turn), and gave
  42 such lines in 17 kept records of other families' runs (the start spot is every run's); they count only in the
  Bokoblin run, the place whose names they are. R30 2 (step 3) already holds a resting enemy both games' own.
  **Changed (check.py):** an enemy no game runs whose clip stands in both games since the second before (its clock
  moving under a tenth of the clip rate) is not compared for its command. Judged again on the 51 kept records, only
  those lines go.
- **Lizalfos "owner": the design's wait for a maker's claim.** B's own spawner made an Ice Lizalfos at run time 120 m
  off (r000000000c4705f0, "spawn sync: ... made here ... sent to the others", 95600.59); A made one for it by the spawn
  sync (95600.77) and held it new ("n") while it waited for B's claim (coop_enemy.c cell_resolve, up to 5 s, B.37). B
  claimed nothing, as B did not run it either, and both then listed it resting. **Changed (check.py):** a run-time
  enemy new in a game within RT_WAIT_S (5 s) of its first line there is not counted for its roles. On the kept records
  that drops this one and a Bee_Swarm's in another, nothing else.
- **Lizalfos "equip": a real fault of the spawn sync, not fixed.** A's Ice Lizalfos held nothing in slot 0 for 98 s
  while B's held Weapon_Sword_105. The spawn sync makes the other game's actor by its name alone (coop_spawn_sync.c
  spawn_make, coop_request_create), so it carries none of what the maker's spawner gave it [guess: B's spawner chose the
  sword; A's create by name gave none]. While neither game runs it, nothing gives it one. When a game claims it, its
  copy takes the owner's held things: claimed by B, A's copy is given the sword; claimed by A, B's copy lets go of its
  sword and the Lizalfos fights unarmed in both. Follow-up: the SPAWN message states the maker's held things by slot,
  and the game that makes the actor for it gives them at the make, by the equipment create the copy uses
  (coop_enemy_copy.c), or the maker claims its run-time enemies whatever their distance until another game runs them.

**Survey 11's stand-in gear (2026-11-20, on a2372f2c) [read: both games' audits and logs, Bokoblin and Bokoblin_Bone,
copied].** With the Links' blows landing at last, each game's stand-in lost items its owner still held. Second by
second in the audits:
- Bokoblin: B's stand-in of player 1 held no shield from 68.5 s (B's world) to the end, while player 1 kept its
  Weapon_Shield_004 throughout. From 67.7 s B asked to take the shield out every 6 ticks ("stand-in: slot 0:
  Weapon_Shield_004 taken out", 40 lines, the log's cap) and it never took: the slot held nothing. That is the
  audit's link-gear and link-hands (x67 each).
- Paired on the audits' wall time `t`, four of the six stand-in losses are the owner's own break arriving, in the
  same second, as the gear follow should: in Bokoblin_Bone A's shield (t 5697) and sword (5710) and B's sword (5711),
  and in Bokoblin B's sword (5340). Two came with the owner's still whole: in Bokoblin B's stand-in of player 1 lost
  its shield at t 5338 (B's world 68.5 s), 0.05 s after B's own Link was struck (67.65 s, no blow on the stand-in
  recorded), and player 1 kept its own to the end; in Bokoblin_Bone A's stand-in of player 2 lost its shield at
  t 5696, 2 s before player 2's broke (5698), as A's own Link was being struck. Those two are the audits' link-gear
  and link-hands (Bokoblin x67, Bokoblin_Bone x2).
Neither the in-hand guard (gear_in_hand) nor the old-item delete took them: no delete, drop or old item is logged then,
and the in-hand query ran on, finding nothing in the slot; the slot's actor had gone to the states 7 to 11 the row test
reads as empty (gear_row_actor), the game's own removal.
**Cause [read: both games' element lines, audits and life lines]: the wooden Weapon_Shield_004 burned up in this game.**
- Bokoblin_Bone: both Links burned from about t 5680 and 5688 to 5703 and 5705 (2 life a second), and the element sync
  put each owner's flame on its stand-in ("player N's Link burns: the flame is put on its stand-in"). All four shields
  went: each Link's own in its own game (A t 5697, B 5698) and each stand-in's in the other (5696, 5697), each burning
  on its own clock, one 2 s before its owner's.
- Bokoblin: B's own grass burned under B's stand-in of player 1 (cells -446.3 618.2, -446.3 620.1, -444.3 618.2 from
  t 5335.7, the stand-in at -445.6 621.2), and its shield went at t 5338, while player 1, in A's world, kept its own.
- The coincidence with this game's own Link being struck was the same fight, not the cause.
**Fixed (coop_elem.c, coop_players.c):** a stand-in's weapon, bow and shield take no reaction in this game, as a copy's
elements take none (comp_hook, `coop_standin_item`: the items each stand-in held at its last tick); the stand-in itself
still burns as its owner does [guess: the fire reaches a held item by a reaction into its element; the burn is not
logged]. `TOTK_COOP_STANDIN_ITEM_BURN=1` lets them burn as before. The owner's own break still comes through its gear.
Kept as a logged safety net: an item the owner holds that the stand-in's slot has lost is made again, 2 s after the
last give at the earliest (`TOTK_COOP_STANDIN_REMAKE=0` leaves it). Written, off by default: the item's life put back
to its maximum each tick (item_life_hold, `TOTK_COOP_STANDIN_ITEM_LIFE=1`), off until it is read whether a stand-in's
item is tied to this game's pouch (the create's Equipment_IsCreatedAsPouchActor). A runtime rebuild, no hook-list
change; syntax-checked, not built or run. In a run:
  - with a Link burning or standing in fire, no "made again" line and no link-gear finding: the burn kept off;
  - "stand-in: slot N: gear slot K holds nothing, its owner ...: made again" once per loss: something else took it, to
    be read;
  - the same line every 2 s for one slot: something keeps taking the item, to be read;
  - with the hold on, "its ...'s life ... put back" lines and no loss: wear was the cause.
- **Then (the tester's question): an owner's item that really burns.** Closed to the other world's reactions, the
  stand-in's item showed nothing of its owner's burning. Now each game states, with its Link (ElmLink, in its six spare
  bytes), the first two elements of what its Link holds (weapon, bow, shield), and the other game asks its stand-in's
  item into that state by the game's own requests (ignite, burn out, freeze, go out, a charge: ask_do, as for a copy's
  element), never a delete. An owner's item that burns out asks a burn-out of the stand-in's; the owner's gear then
  empties the stand-in's slot as any change. Both games log each change ("this Link's shield ... (held) element N:
  normal -> burning, at T ms", "player N's stand-in's shield ... -> burning", with the stand-in's request as "asks ...
  to ignite"). The test: `tools/coop/held_burn_run.ps1` (the camp save, both Links idle at its start; at 30 s game A
  asks its own shield to burn by `TOTK_COOP_ELEM_TEST_HELD=30,2,ignite`); it passes when both games' shields burn
  within 1 s of each other, the shield leaves both, B gives no shield again and no FATAL. In a play: stand with a
  wooden shield by a campfire or a fire Bokoblin's flame until it burns, while the other player watches the stand-in.
  [guess: a held item runs its own chemical update, so the request takes, as the stand-in's shields burned by
  themselves in survey 11; the stand-in's body does not, and links_phase0 steps it.] Two more parts with it:
  - A stand-in's held item is shown only (shown_only): burning as its owner's does, its flame reaches nothing of this
    world but this game's own Link, as the stand-in's own, while the owner's game states the same fire.
  - The re-make holds off for 5 s after a stand-in's item burned or its owner's was stated burning
    (coop_elem_held_burnt): it burns out on this game's clock, and the slot reads empty until the owner's gear says
    its own went. Said as "... not made again, it burned".
  Only an item's first two elements are carried; the test request's line gives the item's element count, states and
  flags (+0x90), so a shield that does not burn shows whether it has a burnable element there and took the request. A
  runtime rebuild of both exes (the statement's new bytes), no hook-list change; syntax-checked, not built or run.

### Element damage on copies, and the suppressions to convert (2026-11-20, the tester's rule)

The tester's standing rule: when a copy does something its owner did not, the fix sends what happened in the owner's
game so the copy shows it; a block stays only as a logged safety net beside the real sync.

**Element damage in one game (written, not run).** A copy enemy's elements take no reaction of its own world (eset,
S 5.4): its burning, freezing and shock are its owner's, given by the owner's statement. Two faults followed, and both
are now sent instead of left:
- **The double.** A copy burning or frozen as its owner's lost life in its own game, and that life went to the owner
  as this player's blow while the owner's enemy took the same element's damage (the eighth survey's captain construct,
  Lizalfos and Guard Bokoblin). The element sync now notes when a copy's element last burned, froze or carried a charge
  or its condition said so (Thing.hot_frame), and a copy's life lost within a second of that with no blow of this
  player's is not sent: "lost N life burning, frozen or charged as its owner's ... not sent" (coop_enemy_hit.c). This
  narrows the `k` question below, it does not close it: a blast or a fire with no kept contact on a copy that burns is
  withheld too, and whether those make a contact is not read. check.py's hit ledger lists each enemy's withheld life
  against what its owners took. `TOTK_COOP_EN_HOT_SEND=1` sends it as before.
- **This player's element lost.** A reaction of this world into a copy (a fire arrow's flame, a frost blade's cold, a
  shock) was dropped at the copy's element, and the owner's game had only the hit's damage. It is now told to the
  enemy's owner (ElmAsk, type 94, as a strike in eight slots, each five times over a second), who asks its own enemy's
  element the same by the game's request (ask_do): "a reaction of this world (from SOURCE) into the copy ... told to
  player N as ask K" and "player N's world reacted into its copy of X element E (ask K): asked here the same". So one
  game applies the element and its damage, and the copy shows both by its owner's states. What it asks is read from
  the reaction's source element (burning: ignite; frozen: freeze; charged: charge) [guess: a reaction carries its
  source's element]. Only a source the owner's world lacks is told: this game's Link, what it holds, and an arrow,
  bomb or thrown thing made at run time (no placement hash) that is no enemy and no thing the element sync states. A
  placed campfire or brazier stands in both worlds and reacts into the owner's enemy there, where that game decides;
  told, a forced ignite would overrule it (B's Bokoblin run dropped 3833 reactions by 67 s). Nothing is asked when
  the copy already shows the state, and each (enemy, element, request) at most once a second. Whether the ignite
  request respects an enemy's fire immunity is not read.
- **Not covered (a gap):** a reaction with no source actor found, a burning ground cell or warm air. This player's
  fire on the ground under another game's enemy reaches that game as copied cells, and a copied cell's fire lights
  nothing there (FN_CONTACT). Whether the owner's enemy then burns is not read; to read first.
`TOTK_COOP_ELEM_ASK=0` leaves the forward out. A runtime rebuild of both exes (coop_elem.c, coop_enemy_hit.c, coop_enemy.c),
no hook-list change; syntax-checked, not built or run. The test: a fire arrow at a copy; the hit ledger (check.py)
balances with no "no blow" line, and both games' element lines show the burn starting in the owner's game.

**Suppressions to convert: a first pass** [read: the log lines and comments of coop_enemy*.c, coop_contact.c and
coop_players.c, and en_copy_hook's branches; not opened: the skip branches of en_loot_hook, en_fx_hook, en_shs_hook
and en_arm_hook, the 278 lines of coop_enemy_act_deny.inc one by one, coop_life.c's death refusals, and coop_players.c
beyond its three log lines found]. Each: what it blocks, the owner's truth, how that is sent, and whether the block is
a net beside a sync or a gap.

| Where | What it blocks on a copy or stand-in | The owner's truth, and how it is sent | Net or gap |
| --- | --- | --- | --- |
| `en_copy_hook` lift check | a lift of a copy body, a lift by a copy lifter | body: handed to the lifter's game (ENM_LIFT, above); lifter: its owner lifts, its states sent | net (converted) |
| the switch (`is_off`, runner entries turned away) | the copy's own AI and physics calc | the owner's place, clips, actions, verbs and target by STATE and ACT | net (the design) |
| `en_act_refuse` | a copy action's creates, drops, throws, removes, pick-ups, lifter throws, shots, sleeps, death requests, placementSetDead, Bool64 writes, noises | each is made in the owner's game and carried: EQUIP, the throw, shots and sleeps (coop_enemy_shot.c), DEATH, loot | net, but a noise is not sent: **gap** (the owner's enemy's noise is heard only in its game) |
| `coop_enemy_act_deny.inc` (278 lines) | a copy action's node classes that act on the world | as above, by the owner's game | net; each class's carrier is not checked one by one: **to read** |
| ragdoll start on a copy | the copy's own partial or full ragdoll | the owner's ragdoll as bones (coop_enemy_pose.c) | net |
| brain verb and target reset of a held brain | a held copy's own verb and target changes at a take-over | the owner's verb and target (brain_hold) | net |
| death switches (`d`) | a copy's own drops and death requests | DEATH, the drop by the owner's game | net |
| step 5's left-out replays (`a`, `f`, `s`) for the layer's names | arm queue, keyed effects, shown byte made by the replay | the copy's own action makes them; the draw (`d`) is now the replay's (badf885b) | **gap to check**: a layer copy's arming and effects follow its own graph, which missed one-frame triggers for the draw |
| held effect not made again (fx) | a stated held effect the copy's own node also started | the owner's statement; the copy's own node already shows it | net |
| shot whose text points into its owner's memory | a copy's shot with a foreign text pointer | `texts_inline` sends the texts in the block | net |
| equip: slots held otherwise, let go | a copy's held thing its owner does not hold | EQUIP and the gear follow | net |
| kill counters of a copy | this game's count of a copy's death | the owner's game counts it; nothing tells this game's | **gap** (this player's kills of another game's enemy are not counted here) |
| spawner auto placement not asked | this game's own spawn where another game's stands | the spawn sync's copy of the other's | net |
| contact filter: stand-in contacts | blows on a stand-in counted here | the stand-in's owner's game counts them on its Link | net |
| contact filter: another enemy, a followed device, another player's object on a copy | those contacts here | the game that runs the struck one (or the device, or that player) counts them and sends the hit | net |
| hit: lost life with no blow (`k`, off) | sending a copy's life lost to its own world | the owner's | gap when on (the Aerocuda's carried barrel, not read); off by default |
| hit: lost life while hot (new) | sending a copy's element damage | the owner's element damage, this player's element by ElmAsk | net (converted) |
| element: eset (copies' and stand-ins' elements) | this world's reactions into a copy, a stand-in and what it holds | the owner's element states (THINGS, LINK); into a copy enemy they now go to its owner (ElmAsk) | net; **gap** for a stand-in: this world's fire on another player's stand-in does not reach that player's Link |
| element: shown-only sources | a mirrored shot's, a stand-in's, a shown strike's reactions into this world | the source's owner's game makes them | net |
| element: copied cells light nothing | a copied burning cell's fire here | the cell's game's fire | **gap**: what it does to an enemy that game does not run (above) |
| stand-in held items take no reaction | this world's fire on a stand-in's items | the owner's items' elements (ElmLink, 8decf596) | net (converted) |
| stand-in item life hold (off) | wear here | the owner's item, its break by the gear | off; read first whether the item is tied to this pouch |
| stand-in re-make | an item the slot lost here | the gear follow | net, logged |
| stand-in shock wave not shown | an owner's PlayerShockWave whose stand-in lacks what it needs | the owner's wave | **gap** where its line names what is lacking |

## Suppressions to convert

The tester's standing rule (2026-11-20): when a copy does something its owner did not, the fix is to send what really
happened in the owner's game, never only to block, skip or leave out the copy's side; a block stays only as a logged
safety net beside the real sync. Each builder lists its own areas under its own heading.

### The objects, effects and Links (the survey builder, 2026-11-20)

Read by mechanism: every name list (`coop_players.c` `deny_pre`, `deny_name`'s words, `prop_skip`), every early exit
of `prop_fn`, `report_props`, `props_receive`, `arrow_copies`, `destroy_watch` and `destroy_apply`, and the hooks of
`coop_elem.c`, `coop_ent_hooks.c` and `coop_life.c` that answer for the game. Each entry is one of: **delegated** (a
sync that exists states it; nothing to convert), **protocol** (an ownership refusal, not a suppression), **block**
(nothing of the owner's is sent: to convert), or **design** (per player on purpose: the tester's decision).

**Blocks, to convert:**
1. **A fort Talus's boards** (`prop_skip`: `Obj_ShieldFenceWood_A_M_04`). Read: each of the 12 placements is fixed
   to its fort Talus by a Phive `ConstraintLink` (Fixed), so each game's Talus carries its own and nothing is sent; the
   copy's boards are right only while the copy's Talus body is where its owner's is. To send: the owner of the Talus
   states each board's pose in the Talus's frame, and the copy's game holds its own board there, kept as the safety net
   "never a by-name copy of an object fixed to an enemy". Two things block the plain keyed send: a keyed object's key
   is its name and where this game first saw it run (`coop_world.c coop_actors_keyed`, `enemy_key`), so a board first
   seen after its Talus moved is keyed apart in each game, and the receiver would make a loose copy by name; and which
   body the Fixed constraint binds (the Talus's root or a bone's body), so whether holding the board fights the
   constraint, is not read. So the boards go by their enemy: the enemy's identity (`coop_enemy_key`) and the board's
   side in its frame, not a key. **Converted, not built or run** (`coop_players.c`, "Objects fixed to an enemy"): the
   game that runs a fort Talus sends each of its two boards in the Talus's frame (`COOP_OBJ_ONENEMY`, the id the
   Talus's identity folded and the board's side, the lower or higher x in its frame), and the game with the copy holds
   its own board at that pose in its copy's frame (`force_to`), never sending it nor making one by name (`prop_skip`
   keeps the name, the safety net). `TOTK_COOP_FIXED=0` turns it off. The audit gets the board's world place in the
   sender's "sent" and in the holder's "held", so its object check compares them. What shows it in a Golem_Fort run:
   "coop: fixed: ... 2 of its Obj_ShieldFenceWood_A_M_04 found here" in both games, "sent in its Enemy_Golem_Fort's
   frame" in the game that runs it, "held here in its copy ...'s frame" in the other, and no object mismatch for the
   boards. Still open: whether holding the board fights its Fixed constraint (the copy's Talus body is posed from its
   owner's bones).
2. **Objects a construct carries** (Chuchu, Zonau_Golem audits: a flamethrower, a sharp rock). The copy is given what
   its owner's construct holds by name (`coop_enemy_copy.c`, the held-things rule, `eq_make`), so its game makes a new
   one and keeps its own placed one where it lay. A weapon an enemy picks up from the ground goes the same way: the
   copy is given a new one and the copy's game deletes its own lying one (`coop_enemy_fx.c`, ENM_PICK). To send the
   real one, research enemy/gaps R16 4.2 has the recipe: the copy's game finds its own actor of that object
   (`coop_obj_find`) and makes the game's own pick-up call on the copy, `main+0x1d71dfc(&link, copy, 1)`. Not read
   yet: how a bare ActorLink is built for that call (R16: "NOT SEEN"), and how the object mirror lets go of an object
   an enemy took. A construct's carried device is not that pick-up: in the eleventh survey's Chuchu run A's construct
   (Zonau_Golem_Dark) had SpObj_FlameThrower_A_01 on its Weapon_Sword_164's attachment link ("its attachment link
   gives ... SpObj_FlameThrower_A_01, state 4"), B's copy's sword none ("gives 0"), and neither game logged a pick-up.
   So for constructs the call to read is the game's fuse of an existing actor to a held weapon (not read). The same
   run's A gave its stand-in's shield that flamethrower as its fused material ("proxy: slot 0: its shield's fused
   SpObj_FlameThrower_A_01 (1d6ab6f38)", the construct's actor): the shield's fused-material read takes other actors
   bound to it, the written follow-up. **Written, off by default, not built or run** (`coop_enemy_copy.c`, "A placed
   device"; research enemy/moves captain-attach.md, read by a reader): the captain fuses the placed device itself, through
   the device's own update (state 2, main+0x1b22a7c, then 3, which calls main+0x4fd1bc(C, W) with C its component
   [[D+0x228]+0x120] and W the weapon; the weapon's attachment link is written a frame or two later). The game that runs
   the construct states the mirror's name of the object fused to its slot-0 weapon (EnState.ato, ati); the copy's game,
   whose copy holds that weapon with nothing fused, finds its own actor of it and makes the same call in the copy's
   pre-calc after the read checks, then checks the weapon's link a second on: three tries, then the by-name remake again.
   `TOTK_COOP_EN_ATTACH=1` turns it on. Off by default because that the call is safe outside the device's own update is
   [likely], with a race on the component's fields named by the reader; a scripted run at a captain's place with it on
   decides (its lines: "coop: en: attach: ... given this game's SpObj_... by the device's fuse call" and "... its link
   gives the device (fused)"). Not read: the sender of the message that starts a captain's take (0x09ab0034).
3. **The effect products each game makes on its own** (`deny_pre`: `Expand*` fields, `ElectricWaterBall`,
   `IceWall_Piece`, `SmokeBomb_Smoke`). Checked on the eleventh survey's logs, by the plat clock both games share
   (`coop: clock: ... t`), each game's own wakes ("coop: effect: this game's ... woke"), paired within 2 s by name:
   - the same in both games: Golem_Fort (4 and 4 ExpandFruitFireField), Zombie_Boss (3 and 3
     ExpandElectricField_ChuchuLv1);
   - not the same: Bokoblin_Bone (A 2, B 4 ExpandChuchuJellyFireField, none paired), Bokoblin_Boss (one A-only
     ExpandFruitElectricWaterField 35 m off, one B-only ExpandFruitElectricField), Chuchu (A 2 ice fields, B 6 fire
     fields, none paired), Lizalfos (6 A-only ExpandFruitElectricField, one A-only and one B-only ExpandIceField; 23
     paired).
   What set them off, read in the logs: Bokoblin_Bone's are the fields of a Bone Bokoblin's fire arrows, which B ran
   ("flight of ExpandChuchuJellyFireField ... (run here)"); A, whose copy's shot is a mirror made inert there, made
   none. Chuchu's followed jelly items destroyed in one game and set off in the other ("player 1 destroyed
   Item_Enemy_15: set off here too"), A's and B's of different jellies. So what is to be sent is the cause upstream (the
   enemy's projectile's impact, the item set off), not the field: sending the field too would double it wherever both
   games agree, as at Golem_Fort. Lizalfos's A-only electric fields' cause is not read. To make this lasting, the
   audit is to record each game's own wakes (name, place, time), as attack effects are, and compare them.
4. **Miasma** (Gloom Hands, `deny_pre`): made in one game when its Link came near; a copy of a MiasmaTentacle crashed
   the other game (main+0x4f2894). Nothing is sent: the other player sees no Gloom Hands. Not read: what the hands'
   own sync would need (they are enemies in effect).
5. **BeamosBeam while the contraption core is on** (`report_props`): every game's copy of a Beamos device fires its
   own beam. Whether the copies' beams match the owner's (direction, target) is not checked.
6. **Sage_ companions and Weapon_Bow_128, Tulin's bow** (`deny_pre`): sent as moved objects, their copies came and
   went and the bow showed on the other Link. Nothing is sent now: the other player sees no companion.
7. **Animal_ and Npc** (`deny_pre`): no sync of animals (other than horses, `coop_mount.c`) or people; each game has
   its own.
8. **Objects over 20 m from every Link** (`prop_fn`, `report_props`): not sent; a thing moved there (a blast's) stays
   moved in one game.
9. **Destroyed objects** (`destroy_watch`): more than 4 going away in one scan are taken for an area unloading and not
   told; one over 20 m from this Link is not watched. A large blast's breakage stays in one game.
10. **Arrows' fused materials going away** and objects in state 7..11 (`prop_fn`): not sent once going away; their
    set-off is told by `arrow_copies`' own rule (delegated for arrows; for other objects, nothing).
11. **An enemy's dropped arrows** (`prop_skip`: any name with "Arrow"). A Bokoblin's, Moriblin's or Toby's drop of
    `Obj_ArrowNormal_A_01` or `Obj_ArrowBundle_A_01` is noted (`coop_enemy_loot.c`) and never sent, so only the owner's
    game has it: 15 such asks in the thirteenth survey (Bokoblin_Boss, Golem_Fort, Moriblin, Toby), none sent. The rule is the shot-arrow sync's (an "Arrow" copy
    is kept 300 m under until it is shot, `coop_players.c` audit and `arrow_copies`), so a dropped arrow is not merely
    let through: it needs to go as a loose object apart from the shot arrows. The audit now fails it as loot-missing
    ("its name is never sent (prop_skip)").
12. **An enemy's dropped animals** (`deny_pre`: `Animal_`): a Chuchu's or a ChuchuBoss's `Animal_Insect_*` drop is noted
    and never sent (the thirteenth survey's CaveMaster, Chuchu and Zombie_Boss). Fails as loot-missing the same way.

**Loot reached one game only (the tester's Hinox play, 2026-11-20; the survey builder).** Read: a note of a drop was
kept 300 frames (`coop_enemy_loot.c`), and a waiting death's items are made asleep at its start and woken at its end;
the object mirror sees an actor only once it runs its calc, so the Hinox's eleven drops came 7 s after their asks and
none was sent. The thirteenth survey misses some short deaths' drops too (Keese 3 of 6, Zonau_Golem 1 of 2,
Moriblin_Bone 3 of 10, Zombie_Boss 1 of 1, Chuchu 11 of 19, counted from the logs and audits against what each owner
sent as made), for reasons read in the mirror: a note was used up by any object of its name the
scan saw, also one already made; a taken object was held to the load-or-warp gate and never asked again; and a note's
place was any dying enemy's at the ask, before the dropper is dying. Which of these each survey miss was is not read
(no line said). **Fixed, not built or run:** a note is tied to its dropper (main+0x1c78060's x1) and waits until 10 s
after it has gone; an object goes to one note and is not asked again once made; a noted drop is made past the gate.
Each note, made or given up with its reason, is in the audit record ("loot"), and `sync_audit.py` fails a death's drop
the other game never showed (`loot-missing`; an older record by counts from the logs, `--loot-logs` for two logs alone:
it fails the Hinox play's logs and the survey's Keese, Zonau_Golem and others, and passes Bokoblin). To prove it: any
survey family with a kill, both games' "noted drop <n> ... is this game's object" lines and no loot-missing, and a
Hinox kill (`survey.ps1 -Families Giant`) the same.

**The weather's state, and a copy's wetness (the tester's Talus play, 2026-11-20; the survey builder).** The rocks
were gray in the guest and brown in the host. Read from the logs (build\overnight\talus-play-2): the host's
forecast climate object faded 0>2 at 0.625 with no rain yet, while the guest, forced to type 2 with a fade, had its
fade ended at once by its own time-of-day set to the host's (0.002 to 1.000 and its rain 0 to 1 between two probe
lines, the effect facts/engine.md 11.2 records), and both records read "weather 2". **Fixed, not built or run:** each
game sends its forecast climate object's from, to and fade and its rainfall (NetState.wx_*), and the guest is pinned
to the host's once a second by the game's own setter of a pinned fade, main+0x21d08ac (from, type, fade; read in its
code), which the force branch applies straight away (weather/W1 2.6); let go with main+0x21d0954, at once. The audit
records "wx" and `sync_audit.py` fails `weather-state` on a from, to, fade (0.1) or rain (0.25) difference held past
3 s; such records allow "weather" 3 s too, not the 20 s fade. `TOTK_COOP_WEATHER_PIN=0` forces the type alone as
before. Not read: whether the rain follows a pinned fade (the audit's rain compare shows it), and the other two
climate objects ([W+0x240], [W+0x250]), which the force sets to the same values while the host's own stay as they
are. **A copy's wetness is its own game's:** `coop_elem.c` states each element's wet bit but asks a copy for no change
of it (`ask_of` has no wet case; the comment "wetness is stated but is no claim"), so a copy in its own game's rain
gets wet there whatever its owner's is. In the play the Talus was wet in the guest's rain and dry in the host's sun,
and when the climb handed it over both games' lines went "wet -> normal" within 131 ms. **Not converted yet:** the
copy needs its owner's wetness written, and what writes an element's wetness each step (the rain factor of the cells'
step) is not read, so writing it could fight the game's own rain on the copy every frame. With the weather pinned the
two games' rain agrees, which leaves the wetness of things the rain does not reach (water, a pot thrown).
**But the pin's rain is wrong (the lead's fort play on 19480123, which has the pin, build\overnight\fort-play-1):** the
guest's fade was the host's to the third decimal every second, 0>3 from 0.011 to 1.000, while its rain jumped to 1.72
at fade 0.686 and 2.0 some 8 s later, the host's rising from 0.05 to 0.9 over 30 s [seen: both logs' probe lines];
`weather-state` failed it (rain 1.67 against 0.05). [guess: the setter's bit 33, "instant", sent each second, sets the
rain at its end.] Read since (research enemy/moves parts-and-rain.md section 3): the rain's ramp, main+0x231420, takes
its instant flag from bit 33 in the forced branch, and the pinned branch applies from, type and fade without it.
**Fixed, not built or run:** only the first pin goes through the setter; each later one writes the request's three
pinned fields without bit 33, so the rain ramps at its own rate from fade 0.65 on as the host's. Not read: the other
writers of the instant flag (args byte 0, the climate word's bit 0x400, args+1).

**An enemy's parts go with their enemy (the tester's Talus and Stalkoblin plays, 2026-11-20; the survey builder).**
Read (research enemy/moves Talus-arms.md): a Talus's four arms are its own Shooter's actors, made once and slept and
woken for each throw; the game makes no replacement arms. The "new arms" of the Talus play were the spawn sync's: an
arm keyed where its game first saw it run was keyed again after its sleep under a new key, the other game made a new
arm by name for that key, and the enemy sync's re-make made another ("lives on in player 2's game ... made again
here"), so each game showed its own four and the other's four, the copies of game 1's at the Talus's spawn spot. And
each arm, its weak point and a Stal head were handed over by distance by themselves: a Stalkoblin's head was run by
game 1 while game 2 ran its body as the body lifted the head back on. **Fixed, not built or run:** a Talus arm's key is
its Talus's identity and its name (`coop_spawn_sync.c part_key`), the same in every game, so each game's own arm is
the one keyed, a SPAWN or a re-make of it finds this game's own (asleep or not), and none is made by name while a
Talus of this game is within 40 m; and a part (a Talus's arm or weak point, a Stal head: `coop_enemy.c en_part_of`,
its enemy found by name and place) is never offered by itself, and the game that runs its enemy claims it.
`TOTK_COOP_EN_PARTS=0` turns the second off. check.py fails `parts-count`, `parts-double`, `part-stuck` and
`part-owner` (both plays' records fail them). **What the copy's own body shows (read since, parts-and-rain.md):** a
Talus's arm on its body is its model's material (Mt_Rock_R/L and its _Seal form) and rigid bodies, set by an AI node a
copy does not run; a Stal body's head is its material Mt_Head (with eye and horn materials), turned off at the
separation and on again when the body carries the head back, which it connects into its BoneHead holder slot and puts
to sleep, not deleted. **Fixed, not built or run:** the game that runs the enemy states which of those materials its
model shows (EnState.mat, read from the model's visibility bits), and the copy's game sets its copy's the same by the
model's own setter, main+0x284444c, before its clips (`TOTK_COOP_EN_PART_MATS=0` off); the record has "mat" and
check.py fails `parts-shown` (a made-up record of the Talus play's bare and armed bodies fails it). Not done: the
arm's rigid bodies (main+0xb58168 gets one, main+0x4ed2c4 adds, main+0x1cb230 removes; which Atk condition is which
side is not read), the Stal head's eye and horn materials (their names not read), and the Stal body's model unit
index (unit 0 is a guess: a name not found there is not stated).

**Delegated (a sync states it):** `Player`, `Armor_`, `Accessory_`, the gear and fused materials of a Link (the
stand-in's gear); `Enemy_` and what an enemy holds (the enemy sync); `Horse_` parts and horses (`coop_mount.c`);
arrows (`report_arrows`); a build's parts and followed devices (the contraption core; `coop_ent_hooks.c` skips a
follower's device nodes and body writes because the owner's poses are sent); element states (`coop_elem.c`: one game
decides, the others are given its state; a copy's own reactions and contacts are dropped as the decided state comes);
a lightning strike aimed at another player (made by that player's game, shown here); the Link's PlayerShockWave and
Earthwake grave (shot from the stand-in, "The shockwave", "The Earthwake").

**Engine helpers, not things in the world:** `WakeBoardRope`, `Obj_OneTouch_Connection`, `Dm_Npc_RevivalFairy`,
`CarryBox`, `ThrowBox`, `CombinedActorIntegrator`, `MergedActor`, `UltraHand_Connection_Effect`, the shrine entrance,
warp point, cannon terminal and door a warp brings in, and `deny_name`'s words (`Camera`, `Event`, `Control`,
`Manager`, `Sensor`, `Area`, `System`). Each was sent once and broke something; none is a thing a player sees move.
Whether the Ultrahand glue effect between parts shows the same in both games is not checked.

**Protocol (not suppressions):** the entity sync's TAKE, REFUSE and seat refusals (`coop_ent_own.c`,
`coop_ent_id.c`); `coop_life.c`'s G1 and G4, which keep this game's writes and deaths off parts another game runs
(that game's state is sent).

**Design (the tester's decision):** `TBox_`, chests, each player's own: map chests. A chest an enemy dropped (a boss's
death chests) is in every game and opened once (coop_chest.c; "A boss's death chests in both games, opened once").

### Weak points and riding a Lynel (2026-11-20, from the moves reader's notes)

**Survey 13's "life" findings (2026-11-20, on b08183e1) [read: the Bokoblin, Moriblin and Zombie records and logs,
copied].**
- **Bokoblin's three and Moriblin's one: a burning copy's own world's tick.** B owned a Moriblin_Junior that burned
  (both games asked "ignite" as it changed hands at 16318.6): B's life 62, 52, 42, 32, 22, 12, 10 a tick, so the owner
  burns and takes its element damage itself and none is lost. A's copy, burning by B's statement, took the same ticks
  of its own game; the hit sync held a copy at its own lowered life for 1.5 s after any loss, as for this player's
  blow, so A read 10 below B at each tick (A 42 B 52). The ledger's "50 life its copies lost while hot ... not sent" was
  that, and so were the Bokoblin Juniors' 3 and the Moriblin_Middle's 30. **Fixed (coop_enemy_hit.c en_hit_precalc):**
  such a loss (the copy hot as its owner's, no contact of this player's kept on it in the 2 s before) is neither counted
  nor held, and the copy's life is its owner's again in the same frame. Only a contact kept on that copy counts as this
  player's when it is hot (this Link's blow on anything, which counts for a weak point, is near every tick in a fight).
  The game's tick still takes the life for that one frame: what applies element damage (L+0x1230, the condition bits
  L+0x1780) is not read, so it is not stopped there. `TOTK_COOP_EN_HOT_SEND=1` counts it as before. A runtime rebuild,
  no hook-list change; syntax-checked, not built or run. A run shows "... its own world's tick, put back to its
  owner's N" lines and no "life" finding for a burning copy.
- **Zombie (A 57 B 56, then A 54 B 55): a hit across a take-over.** The ledger balances (8 sent, 8 taken). B's blow came
  as the Zombie passed to A (17485), and A took it about 1.2 s after B sent it, while B's copy showed it at once by the
  hold; a second later A was ahead by its own player's hits, not yet on B's copy. Not lost; left.
- **Moriblin's copy ragdoll (B 2, its owner none, 16690): a hand-over seam.** B owned the Moriblin_Middle, offered it to
  A at 16689.75, and in that moment applied a hit of A's player with its flinch, a partial ragdoll (state 2); it became
  a copy 50 ms later still in it ("became a copy ... ragdoll state 2"). The switch ends a copy's own full ragdoll and
  get-up (rag_end), not a partial one, which its own update ends in about 0.5 s. A, the new owner, flinched at its own
  application of B's hit at 16690.48. Not fixed: whether writing state 0 ends a partial ragdoll safely is not read;
  the follow-up is to pass a hit that comes between an offer and its claim to the taker instead of applying it.

**Weak points: blows whole (written, not run)** [research enemy/gaps/R40-hit-entry-inject.md, R41-weak-points.md].
- What was lost [read: coop_enemy_hit.c MHit; moves/INDEX.md C2]: a blow of the player whose game shows a copy reached
  the owner as the life the copy lost, written into the life word; the owner's damage calculator and reaction selector
  never saw it, so no weak-point, critical, stealth or type-and-intensity reaction (the Hinox's fall on its eye, the
  Lynel's stagger, a Lizalfos's head-shot smash) happened in the owner's game. No record shows it [seen: none landed].
- Where a weak point lives [read, R41]: the Hinox's eye, the Lynel's and a Lizalfos's head are entries of the enemy's
  own head-shot list (bones Eyeball, Head); the struck enemy decides: main+0x1cd263c masks the blow's attribute bits
  11 to 13 and main+0x1cd0514 sets bit 11 again from the hit's place and direction against those bones, and
  main+0x1cd20f0 multiplies the damage on it. (So facts/enemies.md 7.4 and 7.5 are corrected: bit 11 is the victim's
  verdict, and there is a head-shot multiplier.) The reactions: the Hinox interruptweakpointhit (interruptsmash with
  element 8), the Lizalfos interruptsmash, the Lynel interruptweakpointhit. The Talus's ore is an actor of its own,
  Enemy_Golem_WeakPoint on bone Point_A, whose hit list the Talus's damage step pulls in; what marks that hit is open.
- **Written:** this Link's contact kept on a copy is sent to the owner whole with the copy's pose (ENM_BLOW, type 81),
  and the owner adds it to its own enemy's hit list in its next hit update, after the contact filter: the plain fields
  as sent, the hit's place and direction moved into the owner's enemy's frame, both handles the striker's stand-in by
  the game's link assign (main+0x1b0614), the body the owner's enemy's main body, a fresh id, guard class 0, the
  stealth id for a stealth blow; only in a free slot, and a damage entry not behind a native one of the same frame;
  released a frame on if the game left it; the slot zeroed from +0x90 on before it is filled. The life the copy lost
  is still sent as a number, with the blow's number in MHit's pad (above the pass-on count): the owner takes it only
  when that blow never reached its hit list (not run there, no room in 1 s), and keeps it as the striker's hit for the
  struck hand-over either way ("... is its blow K's, added to its hits: not taken again"). The owner's own
  calculator decides the weak point, the damage and the reaction, and the copy shows them by its owner's states
  [read for the fields and the game's add and release; that +0x40 is a place and +0x4c a direction, the link layout
  (vtable from main+0x395d8c8, the reference, its id, hold 1) and the recipe as a whole are guesses].
- The old whole-contact route (9aeb444e, removed in 6284b032) launched the struck enemy into the sky; its cause is
  still open (R40 section 5). Its first suspect, the body pointer built from the striker's heap offset, is gone (the
  owner's main body here); the second, the stand-in's own place and velocity steering the knock-back, remains. R40
  section 6 gives the log that settles it; the add's line now says the body, the knock-back rule and class, the
  stand-in's place and velocity (+0x320) and the enemy's place, and the life line how far the enemy moved in the 3
  frames after. `TOTK_COOP_EN_BLOW=0` sends the life number as before.
- A gap: within 1.5 s of a blow sent whole, any other life the copy loses with a contact kept (a blast just after an
  arrow) rides on the same blow's number and is not taken when that blow was added.
- Not covered: the Talus's ore (its blow is kept as before: the ore's hit list in the owner's game would have to be
  named by its index in the Talus's weak-point list, R41); the guard class from the owner's own defender state (the
  classifier main+0x1a54430 is not run; a blow is a hit).
- check.py's hit ledger: a blow sent whole ("... (blow K): ... sent whole") that its owner never added ("player N's blow
  K added to X's hits") is a lost hit, a FAIL, unless the enemy died; blows are keyed by their striker and number; the
  life each took ("player N's blow K took M life from X") is listed.
- **The tests:** (1) any place with the hand-over off (`TOTK_COOP_EN_HANDOVER=0`, as the Lynel place runs), so the
  striker stays a non-owner: its blows on copies log "sent whole", the owner "added" and "took", the ledger balances,
  the owner's enemy plays its own damage reaction and the copy shows it ("command same"), and no enemy flies (check.py's
  teleport and place checks; a launch is the R40 question). (2) A weak point: an aimed blow is needed, so a bow at the
  Hinox's eye or the Lynel's head: a play test, not a survey one (an input script that aims is not written). The
  tester shoots the eye of a Hinox the other player's game runs, with the hand-over off, and the Hinox must fall in
  both games, with "added to Enemy_Giant_...'s hits" and its attributes' bit 11 (0x800) in the owner's log.

**Riding a Lynel (written, not run)** [research enemy/gaps/R42-lynel-mount.md].
- How a mount starts [read: data, graphs, decompile]: the Lynel's `Lynel_Ride` attention needs only place and line of
  sight (a box over its back and a 4 m fan); its do-action flag is off in an interrupt and on again after, and its
  weak-point stagger turns it on. The Player's seat claim is the horse's: main+0x58f700 -> main+0x1d034c0 or
  main+0x1d03620 -> main+0x502e60(rider, handle, type 1, seat 0), for a seat 0 RidableType in mask 0x101b, which holds
  Lynel (3) with Horse, LargeHorse, Bear and Deer [read; the type numbers inferred from the order of the enum's name
  table]. Ridden by a Player, the Lynel's brain goes to `rodeo`, whose `Struggle` plays the bucking clips, arms an
  attack and sets seat-word bits (main+0x83bd00; 1 the throw, 0x10 the last attack) [read]; what the rider does on each
  bit is open.
- Whose game runs it: the rider's [guess, as for a horse]. coop_mount.c's horse rules have no kind check: the game
  whose Link sits on an entry takes it (coop_mount_claim, own_pass), keeps it while ridden (coop_mount_keep), states the
  rider and its place in the mount's frame (MOUNT), and the other game puts the rider's stand-in there
  (coop_mount_place) and refuses its own seat claim on it (the ride hook, coop_ent_id.c) [read]. They were off with
  TOTK_COOP_MOUNTS, and the rider was stated only for horses and animals.
- **Written:** the riding rules run for an enemy with a seat on their own setting, `TOTK_COOP_RIDE_ENEMY` (on unless
  0; a Lynel by name, `Enemy_Lynel*`); the owner states the Lynel's rider; with TOTK_COOP_MOUNTS off nothing else of the
  mounts runs (what an enemy rides, the gaits, the tack, the herds). The Lynel's rodeo and struggle are its brain's, in
  the rider's game, and its clips reach the other game by STATE. A runtime rebuild of both exes, no hook-list change;
  syntax-checked, not built or run.
- Open: the copy's do-action byte (its attention +0x64) is one past the 0x40 attention bytes the sync states, so the
  mount prompt may not show on a copy whose owner's stagger turned it on [guess]; a non-owner then cannot mount by the
  button. The seat claim on a copy by the test hook below does not need the prompt.
- **The test** (the survey's Lynel place, `TOTK_COOP_EN_HANDOVER=0` as it runs, A owning the Lynel):
  `TOTK_COOP_TEST_RIDE=40,Enemy_Lynel,2` (the third field the player whose game claims, so the place's settings may
  reach both games), so from 40 s game B's Link claims seat 0 of the Lynel copy within 60 m by the game's own seat
  call (five tries a second apart; the Links stand 8 m off then, and whether the claim needs the Link near is not
  read). It passes when: B logs "this Link claims seat 0 of Enemy_Lynel_... (a copy
  here ...): the seat claim answered 1, this Link sits on it"; B takes the Lynel ("taken over by this game (this game's
  actor sits on it)"); B states the rider ("rider 0 -> N"); A logs "its owner states rider N" and its stand-in of B
  stands at the stated seat place; check.py's "command same" holds for the Struggle clips; both games' life agrees;
  and at the end the rider goes back to 0. Whether the Player enters its ride state after a claim it did not make
  itself is not read, so a claim that answers 1 with the Link not riding is the run's first question.

### The tester's Lynel and Hinox plays (2026-11-20, on 0c71f55f)

**A big enemy's ragdoll was never shown on its copy** [read: coop_enemy_pose.c, the play and session logs].
- The tester's Hinox play: the owner (game 1) started the death ragdoll ("ragdoll state 0 -> 3", from main+0x187c108),
  the other game's copy played Die and knelt there; no "en: pose:" line in either game, nor in the Lynel play, whose
  owners flinched (state 2) 27 times in A and 11 in B.
- Nothing cut the pose path off: every kept session of 2026-11-18 that logged poses ran ragdolls of Bokoblins only, and
  a Lizalfos's poses were sent and put on the play build itself (build\sessions\20261120-183159: 185 sent, 325 put).
  A pose went as one message of at most 1100 bytes, the transport's datagram (COOP_CTR_MAX 1200): 30 bytes of root and
  12 a bone, 89 bones. coop_enemy_bones_pack answered 0 for a larger skeleton and nothing was sent or logged. That
  the Lynel's and the Hinox's skeletons have more than 89 bones is inferred from that [guess: the counts are not read;
  the new line below names them].
- **Fixed:** a pose goes in up to four parts of 1100 bytes, one latest-only message each (the part's number in the
  key's top byte), each with the pose's number, its whole length and its place in it; the copy's game takes a pose once
  every part of the same pose number has come within 0.3 s, and checks each against the others. 330 bones fit (the
  stand-ins' PUP_BONES). A skeleton the pack still refuses is logged ("coop: en: pose: X's skeleton of N bones is not
  sent"). A runtime rebuild of both exes, no hook-list change; syntax-checked, not built or run. A run shows "en: pose:
  N ragdoll poses sent ... put" lines in a Hinox or Lynel fight and the copy lying as its owner lies.
- **check.py** (poses_judged): a game that ran an enemy in a ragdoll state (its seconds' line "rag" above 0, role "o")
  and sent no pose is a FAIL, and so is the other game when it listed that enemy as its copy then and put none. The
  per-second compare reads the copy's own ragdoll state, which a copy never enters, so the dead path passed. Any
  "skeleton ... not sent" line (now once per enemy) and any pose not put are FAILs too, as the counts are every enemy's. Judged
  again, both Hinox plays and the Lynel play FAIL on it; the kept survey records keep their verdicts (their big
  families had no ragdoll, their Bokoblins sent and put).

**check.py judges owners too** [read: the Lynel play's records; judged again on 51 kept survey records].
- *Running in place* (running_in_place): an enemy the game runs, standing (under 0.1 m/s over a quarter second) with a
  moving command (Move, Run, Walk, Dash, Rush) whose clock runs on at a quarter of the clip rate or more, over 1 s, is a
  FAIL; not counted when a ragdoll or death reads in half its seconds or more, or when the stretch outside that game's
  stands is 1 s or less. The compare sets a copy against its owner, so both standing so passed; stuck_clips is the
  reverse. It fails the Lynel play three times (A, 0.1 to 0.3 s after taking it over, Move_Normal running at 20 to 30
  units a second for 8.6, 15.3 and 25.3 s). Judged again, it also finds the stall in kept survey records that passed:
  the third survey's Lynel (B, 6.9 and 13.6 s, 10 s after a take-over), its Treant (9.7 s, 0.3 s after one), the sixth's
  Zombie_Junior (46.8 s, 11 s after one) and the eighth's Bokoblin place (a Junior 2.0 s, a Moriblin 12.7 s) [seen;
  whether each is the same stall is not read].
- *No animation update* (clip_idle): an "en: clip:" second with "AS_update runs 0" for an enemy within 40 m of a Link
  listed by its game, whose calc was entered 30 times or more that second, outside that game's stands (its audit's
  menu seconds, or between "this Link is paused" and "runs") is a FAIL. The game that runs an enemy now logs the line
  too, "(run here)", with its calc entries, body type, level speed and brain verb (coop_enemy_copy.c, the owner's part
  of the copy pass). In the Lynel play every 0-run second was a copy in its own game's pause, so none counts; the
  owner's lines were not logged then, so the owner's side of this check has not met a record yet (an owner parked by
  the 0xc4 masks near a Link, or in a death ragdoll, may be its first FAIL to read).
- *Owner churn* (owner_changes): the changes a hand-over to one nearer player made (its old owner's "offered to player
  N" in the 3 s before) are counted per enemy; more than 3 inside any 60 s is a FAIL, and all changes are listed by
  family. The pauses the survey scripts hand enemies over by design and are not counted. The Lynel play: 14 changes, 7
  by distance, 4 inside a minute: FAIL. Judged again, the 13th and 14th surveys' Bokoblin and Moriblin places, the 8th's
  Lizalfos and Bokoblin places and the 13th's Zombie place fail it too: the churn follow-up (above, "the distance
  hand-over churns") is now a FAIL wherever it happens.

**The survey runs each family with the hand-over on** [read: survey.ps1]. A family whose "env" turns the distance
hand-over off (the Lynel, the Zonau_Robot constructs) gets a second run with that setting left out, as the tester
plays: "<family>-handover", after the family, its records in build\survey\<family>-handover; `-Families
Lynel-handover` runs it alone. Parse-checked; `-Plan` lists both. Not run.

**The Lynel stood after a take-over ("on one screen it slides around, on the other it runs in place")** [read:
research enemy/gaps/R43-lynel-takeover-stall.md, the play's records].
- Seen: game A's take-overs of epochs 4, 6, 8 and 10 left the Lynel standing as A ran it, the same place and turn for 8
  to 25 s while its slot-0 clock ran on at 30 units a second (AttackOneHandSwordClose_A past 500, Move_Normal 38 to
  579), no new clip played, its brain verb held (21 ToArms, 12 LandBattle), its graph runners entered; B, the copy's
  game, showed it so, and check.py passed both. A's take-overs of epochs 12 and 14 and B's of 5, 11, 13 and 15 played
  new clips at once; B's of epoch 3 stood 2.5 s.
- Not the animation update: the calc's gates read exactly (main+0x41c9cc..0x41ca34, main+0x42302c): gate A needs bit 1
  of [[main+0x3989e40]]+0x48, which read 01 throughout, so it was open; AC+0x9c read 01 (no main+0x348680 path); every
  "AS_update runs 0" second of a copy fell in that game's own pause. The owner's clip ran because the owner updated it.
  The earlier note that a latched G+0x124 bit 12 stopped it is withdrawn [disproved by the global byte].
- The cause [likely, R43]: a verb asked of a copy (brain_hold, the owner's verb with force) reaches its brain
  (BSA+0x58) while this game's scheduler (main+0x44ff30) is turned away; the action-sequence tick (main+0x46edd4)
  changes its running record only on the brain's change flag (BSA+0x24 bit 2) or once the record stops reporting
  "running" [read]. At the take-over the brain already held its owner's verb, so brain_hold asked nothing and no flag
  was set, and the record of the verb that game last ran itself stayed in charge. In all twelve take-overs of the play,
  each that stood came after a verb forced on that game's copy since its scheduler last ran a record of its own, and
  each without one went on at once; epoch 10's stand ended when an arrow's stun changed the verb [seen, R43 3]. Who
  clears bit 2 on a copy is not read.
- **Fixed** (coop_enemy_copy.c, the take-over in en_copy_precalc): after a verb was asked with force of this game's copy
  since this game last ran the enemy (EnCell verb_forced, set by brain_hold's copy hold), the owner's verb is asked with
  force at the take-over even when the brain already holds it (main+0xad9844), which sets the change flag (research R10 1c), so the new owner's first
  tick starts that verb's sequences afresh. Only for a graph that started (brain_hold's check). Logged: "brain: X taken
  over: verb V (its owner's V), BSA+0x24 a -> b, +0x26a8 s; the scheduler's running record R of verb v, its status
  r"; the owner's per-second "en: clip: ... (run here)" line gives BSA+0x24 and the record's verb and status too.
  TOTK_COOP_EN_TEST_SKIP=j: not asked again. A runtime rebuild of both exes, no hook-list change; syntax-checked, not
  built or run. The test: the survey's Lynel-handover run (a pause hands it over and the distance hand-over gives it
  back), and the stretches the check above found in the kept records: check.py's "in place" list empty, and the
  take-over line's BSA+0x24 with bit 2 set after the call (bit 2 clear before it and the record's verb another than
  the brain's is the case R43 names).
- Also read [R43 4]: main+0x1bdd934 is inside main+0x1bdd810, the plain game's partial-ragdoll start, called by the
  ragdoll update for a flinch asked or by the automatic hit reaction (main+0x490218): a Lynel gets it from a local
  Link's blow too. Seen in B's log at 7392: its own Link's arrow, then "ragdoll state 0 -> 2" on the Lynel it ran. The
  whole blows' flinches are the game's own.

**Eye shots from the copy's game hit the owner's Hinox off its eye** [read: research enemy/gaps/R44-weak-point-keying.md;
seen: the Hinox play's second records].
- Seen: game B's arrows at the eye of the Hinox A ran: B's own damage step took 28 (120 in the stun), A added each blow
  and took 14 (60) in seven of nine; blow 9 took 120 in both, so the added entry can carry a weak point.
- Read (R44 1, 2): a blow's weak point is the struck enemy's own geometric test, main+0x1cd0514(Life+0x190,
  [Life+0x1940], q, &i), on a query made from the entry's place +0x40 and direction +0x4c only (not its body, shapes or
  colliders): for each head-shot entry i not masked by Life+0x114a, the place within the check radius of the bone's
  check centre and the ray along the direction within the hit radius of its hit centre, from the bone's current matrix
  (main+0x1ccfc90). The add moved the place by the actor's root alone; the eye's place comes from the skeleton. And
  Life+0x114a is set whole by the AI node OneShotDamageCalculatorSetDisableCalcHeadShot (0xff: the Hinox's guard arm over
  its eye, its stun); a copy runs no AI, so its mask stayed 0 and its own verdict said yes where its owner's said no.
  Which of the two each "no" was is not in the records.
- **Fixed** (coop_enemy_hit.c, "Weak points"): the copy's game asks the game's own test of each blow it keeps for the
  owner, in its hit update after the contact filter (en_blow_verdict), and sends the weak point found with the hit's
  place from that point's hit centre and its direction, in the copy's root frame (MBlow wp, wo, wd, wlen). The owner
  puts the place at its own bone's hit centre plus that offset, its direction turned by its own root, asks the same
  test, and, when that misses and its mask leaves the point on, puts the place on the hit centre (within by the test's
  own rule). A point its mask turns off is left as its own "no". The point sent is checked against the owner's own list
  (its count, main+0x21e70c) and the offsets for finite, bounded numbers before anything is written. The owner states its mask (EnState.hsm) and the copy's
  game writes it into its copy's Life+0x114a (en_hsm_copy), so the copy's verdict and its shown life follow the owner's
  AI. The add's line ends "; on the copy's weak point i (mask m, x m from its check centre, y from its hit centre; this
  game's test finds j)", or says the point is masked; the striker's "sent whole" line gives the point found there.
- **The stand-in's velocity at the add** (R44 6): actor+0x320 read (0, -200, 0) at every arrow blow, the stand-in's body
  velocity after the physics step (the game's body copy main+0x257310), and the damage step takes the attacker's +0x320
  into rule 0's knock-back (main+0x1cd03f0, the attacker counted 6.7 m above itself) and the flinch angle. It is now
  written at the add from the stand-in's player's stated velocity (coop_players.c coop_player_standin_vel). [guess:
  nothing rewrites it before the enemy's damage step]
- A runtime rebuild of both exes, no hook-list change; the enemy state and the blow message grow (both games the same
  build); syntax-checked, not built or run. [guess: that the test's calls have no side effects beyond the query and the
  index; R44 did not open main+0x1cd0b14.] The test: the tester's shots at the eye of a Hinox the other game runs: both
  games take the same life for each arrow, the add's line finding the point, a guarded eye saying "masked" in both.


**A Hinox's copy slid as it walked** [read: research enemy/gaps/R45-move-blend-input.md; seen: the Hinox play's second
records].
- Seen: from 22511.0 to 22512.1 both games played Move_Normal (6917315e), the copy's clock 2.5 frames behind, both moving
  4.3 to 5.2 m/s; the copy's legs did not match its ground speed.
- Read (R45): Move_Normal is no blend on a speed. Its root node (Enemy_Giant.root.asb node 65) picks by the animation
  blackboard's int RequestGear (1 the walk, 2 the run) and, inside, blends its curve clips by the float StickX (-1 to
  1). StickX is the quadruped component's curve rate (Q = [comps+0x3e0], Q+0xe4), written only by the AI nodes
  ExecuteQuadrupedUpdateASInput*, and the gear fields Q+0x20..+0x2c and +0x30 only by ExecuteQuadrupedRequestGear; a copy
  runs no AI, so it kept what its own AI last wrote. The Lynel's graphs have the same keys; Bokoblins and Moriblins
  do not.
- **Fixed** (coop_enemy_copy.c gear_of, gear_write): the game that runs a Hinox or a Lynel states its RequestGear and
  StickX (the blackboard's getters by name, vt+0x168 and vt+0x170) and the five gear fields (a byte at each of Q+0x20,
  +0x24, +0x28, +0x2c, and the float +0x30: EnState gq, g30, rgear,
  stx); the copy's game writes them before each calc of the copy, every frame (the int and float setters by name, vt+0x30
  and vt+0xa8, and Q+0xe4 and the gear fields plainly), so a copy taken over also starts from its owner's gear.
  TOTK_COOP_EN_TEST_SKIP=o: not written. [guess: what natively writes RequestGear for a Hinox; that the setters are
  safe on a copy each frame; what Move_Normal shows for another gear]
- **check.py** (gear_judged): once a second the copy's game logs what its copy's blackboard holds after its calc
  against its owner's ("en: gear: ..."); two seconds running with another RequestGear, or StickX more than 0.05 off,
  is a FAIL. No kept record has the line, so none is judged by it yet.

**An enemy's shock arrows were plain on its copy** [read: research enemy/gaps/R46-enemy-arrow-element.md; seen: the
Talus play's logs].
- Seen (R46): the reverse of the first report: whichever game ran the Bokoblin_Guard_Middle cdd92863e86f0854 had its
  fruits burst, shock fields appear and its own Link shocked; the copy's game had none. At the tester's mark (game 1
  running it, epoch 8) game 1's picture shows the nocked arrow glowing, game 2's copy nothing. Every flight in both logs
  is NormalArrow 669e0164.
- Read: the element is a second actor, an ElectricalFruit from the Guard's placement key EquipmentUser_Attachment_Arrow
  (hash 0xd43f7fbf), held ready in the equipment user's link EU+0x15c0 (main+0xc48d68 asks for it; no random roll). The
  EU's arrow prepare main+0x1b75888 runs the Shooter's prepare (main+0x1bf8df4, which answers the record index) and,
  only when that took, wakes the held fruit (main+0x9d5414) and asks for the next; EU+0x4600 bit 33 (set by the owner's
  utility graph, OneShotInvalidateArrowAttachment; cleared by main+0xe24bc4) drops it instead. The fruit fuses itself to
  the arrow in its own attachment update (main+0x473ac0, main+0x4fd1bc). The copy's shot replay calls the bare prepare
  main+0x1bf9af8 (coop_enemy_shot.c en_shot_precalc), so its arrow is never given a fruit.
- **Written: the statement and the check.** The owner logs, at each arrow it shoots, what its EU's link holds just
  before the shoot drops it, the fruit its prepare woke, and bit 33 ("en: shot: arrow: X (run here) shoots K/I with N
  (EU+0x4600 bit 33 b)"); the copy at each replayed shoot what its own link holds (at the inner prepare the link is
  still empty, the ready fruit in its handle EU+0x15d8: the first version read it there). check.py (arrows_judged) pairs them by enemy and record
  within 2 s and FAILs an owner arrow with an attachment whose copy's was none or another: it fails today by design.
- **Not done: the copy's wake.** R46 5 prefers running main+0x1b75888 whole on the copy with the owner's record index
  written into its block's +0x14 under a mod flag (main+0x1bf8df4, already hooked in coop_life.c, then prepares that
  exact index through main+0x1bf92cc), over making the wake's calls by hand, whose block is partly unread. Open before
  writing it: who puts the arrow into the fruit's component (C+0x2f0); whether the EU's per-frame update main+0x1b6e898,
  which also calls main+0x1b75888, would prepare arrows of its own on a copy; when main+0xe24bc4 clears bit 33; and the
  object mirror's destroy watch, which tells the other game of each fruit's burst and could delete the copy's next
  reserved fruit once copies carry them (coop_players.c destroy_watch should skip an enemy's held attachment).
- Read (research enemy/gaps/R61-archer-fruit-at-shoot.md): fefb6daf's archer case was inconclusive because its Guard
  had lost its bow before it shot (its one "arrow" a thrown rock); and our shoot-time read missed fruit that was there:
  at the Boss camp the owner's electric Guard made a field with 23 of its 25 arrows, all logged "with -", while its
  copy made one with 16 of 25, one where its owner's had none (the copy's own equipment-user update woke its own
  fruit). The fruit is woken at the EU's arrow prepare main+0x1b75888, not at the shoot [read].
- **Fixed** (coop_enemy_shot.c, "The fruit on an arrow"; a NEW HOOK on main+0x1b75888, a hook-list change): the owner's
  game runs that prepare, reads the woken fruit and marks the prepare captured inside it (MShot.fruit) and notes the
  fruit for its record's shoot line; a copy's own call is refused; the replay of a prepare with a fruit calls it in
  place of the bare prepare when the game's own conditions hold (the gate main+0x1b7be9c, the bow drawn), with the
  owner's record index given to the Shooter's prepare inside it (main+0x1bf8df4, its v3 hook) and bit 33 cleared;
  else the bare prepare. Each woken fruit is kept out of the object mirror's destroy watch and its destroy apply
  (the first run with copies carrying fruit set off five of game B's own fruits from game A's bursts).
  TOTK_COOP_EN_ARROW_FRUIT=0 turns it off. **Repro** (Bokoblin_Boss place, one pair alone, 58 to 59 fps): the shoot
  lines name the fruit in both games. Counted arrow by arrow up to the Guard's next shoot (research R61 5,
  R61-data arrow_fields2.py; the first count looked only 60 log lines on and missed the fields of arrows that flew on
  toward the Links, 0.36 to 0.86 s later): the owner's arrows made a field on 20 of 20 across three runs, and its
  copy's on 19 of 20 (the miss, repro-fruit3-on record 2, a field in A and none in B); with it off, both runs' owner
  arrows made a field and neither copy arrow did. R61's own records recount as 24 of 25 (the miss an arrow that
  stuck and never made one). The copy's own prepares are refused (the shots line counts them since); dropped shots 2
  a game as before. The owner's rate did not drop: the first count's 8 of 20 was the counter's window. An EU prepare
  that makes another record than its owner's is no longer followed by the bare prepare (it would leave two
  prepared). [guess: that the woken fruit is the one on the arrow; the game-data int the EU's own update also
  tests is not tested]


**Enemies stuttered while the other player looked at them** (the tester's Boss Bokoblin camp play: "when one player's
camera is facing away and the other is looking") [read: research enemy/gaps/R47-view-lod-animation.md; seen: its
records].
- Seen: the roots did not step (check.py's "stutter", the root's, read 0.1 to 0.97x); the clips did. Game A's copies
  bent their rate 50 to 56 times a second and wrote their clock up to 7. Measured from the records: a copy's slot-0 clock
  held or jumped in 61 % (A) and 59 % (B) of its frame steps in the seconds its own game updated it under 20 times, 45 and
  39 % at 20 to 49, and still 23 and 27 % at 50 and more.
- Read and seen (R47): the owner's own game thins the animation of an enemy it does not attend to. Its pre-calc
  (main+0x2e27b0) sets a named mask (key 0x69eb5887) from its LOD component's +0xbc, whose bit 4 carries 0x40, gate C;
  the logged actor+0x3fc values break down into those parts. Thinned, the owner's clock stepped one frame in 3 to 7,
  half a unit each, with no catch-up (the clip at 0.13 to 0.35 of its speed), in 437 (A) and 746 (B) owner-seconds of
  battle clips, 136 of 447 of them with the other player's Link within 20 m; the copy followed that clip (its clock 1.03x
  its owner's: 62 % of its frames held, the rest stepped or bent). Not read: who writes LOD+0xbc and whether by the
  camera, which key sets the reduced body (bit 0).
- **Fixed** (coop_enemy_copy.c clip_drive, both roles; R47's option (a)): an enemy this game runs, in the reduced body
  or under gate C held 0.25 s, within 40 m of another player's stand-in, gets this game's own AS update in each frame
  its game makes none (with the calc's step, G+0xe0 1), as a copy near a Link already did; the arm poll only in the
  reduced body. One near this game's own Link only is left to the game. Each player then sees an enemy at its speed. The
  frame rule for both roles: the update is made when the entry finds the reduced body or the held mask and either the
  previous calc made none or the previous entry found the full body; with the first alone, the first masked frame
  after a full one was lost (driven copies 46 to 48 updates a second, R47). R47's option (b), a copy at its own steady
  rate, drifts or plays the owner's slow motion; not taken. The owner's "en: clip: ... (run here)" line gives its runs,
  ours, and its reduced-body and masked entries. TOTK_COOP_EN_TEST_SKIP=u: owners not driven. A runtime rebuild, no
  hook-list change; syntax-checked, not built or run. [guess: that LOD+0xbc's mask is the camera's; that our update of an
  owner in the reduced body has no cost the game meant to save beyond its frame time.]
- **check.py**: the clip's steadiness (clip_uneven), per enemy and role: of a clip's frame steps (one command, frames 8
  to 25 ms apart, its mean step above 0), the share that holds or jumps (over 2.5 times its median moving step, or
  back). The owner's own share is taken over its frames within 40 m of the other game's Link, a FAIL over 10 %; the
  copy's is a FAIL over its owner's by 5 %. The first version keyed on the median of all steps and left out a thinned
  owner (median 0). The Boss Bokoblin play: owners up to 76 % (the first six judged: 2 to 76 %), copies alike. Judged again, 35 of the 51 kept survey
  records fail it: 228 owner findings (thinned near the other game's Link: what the owner drive above addresses), 27
  copies beside a thinned owner, and 62 copies beside a steady owner (10 % or less). Those 62 are the copy's own: its
  game's thinning of the copy (the new frame rule raises a driven copy to one update a frame) and the catch-up's rate
  cuts and clock writes (slots_apply), which this commit does not change: open, for the next survey's numbers.
- Also fixed with it (a review): the owner's clip line's new format was not read by clip_idle; a doubled update (more
  runs than calc entries, over 60 by 6) is a FAIL; an owner is driven through gate C only for its LOD's thinning mask
  (LOD+0xb8 bit 0x40), not for any other pause of its own game.


**Riders on a fort Talus** (the tester's fort Talus play: the lookout Bokoblins looked perched or floating on the copy)
[read: research enemy/gaps/R48-rider-support-body.md; seen: build\overnight\fort-play-1, from the frame records].
- Seen (R48): in the Talus's root frame the copy riders matched their owners' (median 0.07 m; MARK 1 +-5 s, p95 0.17
  m), except when the Talus and its riders had different owners (from 25841: up to 1.98 m) and a 0.1 s spike of 1.26 m at
  the turn's clip change. What drifted was the rider against the copy's boards: 1.5 to 2.0 m at 25821 to 25822, about
  1.3 m at 25842 to 25844. At MARK 1 no board was synced at all (about 30 m from both Links, past fix_report's 20 m).
- Read (R48): the deck is the Talus's body RigidBody_Fort, a kinematic body that follows its Fort bone, and the boards'
  constraint fixes them to that body, not to the actor; the actor's frame moved 1.1 to 4.9 m against the deck in one
  turn in the owner's own game. So d0076aec's board frame was the wrong one. No field holds "the body I stand on"; the
  character controller's contact list does, walked as the game's node main+0x26dc5ec walks it.
- **Fixed** (coop_enemy_copy.c, "A rider on a moving enemy"): the game that runs an enemy within 60 m of a Link reads,
  every third frame, from its contact list (the game's getter main+0x298f9cc and iterator main+0x525574, whose result
  goes through x8, as the node calls them [read: the lifted call site]), the listed enemy whose body it touches (the most upward contact normal, either sign), that body's
  index in the platform's bodies (coop_life.c all_bodies) and its place and turn in that body's frame (+0x98), held
  0.3 s (EnState sup_*); the copy's game puts its copy at its own copy platform's body times that offset, whatever its
  role, at the same T, or by the world place when that body is not here or would move it over 20 m, logged.
  TOTK_COOP_EN_TEST_SKIP=i: not stated. Not stated while the rider is in any ragdoll state or lifted (off its deck, its
  place its bones'), and a copy whose owner states a ragdoll is not put on its deck. The boards (coop_players.c
  fix_report, fix_receive) are stated and held in the Talus's body 10 of its 26 (coop_enemy_copy.c
  coop_enemy_deck_frame, in either role, logged in each game), with COOP_OBJ_ONDECK; a board stated in a frame the
  other game cannot find is not held (logged with its own count); the two sides are told apart by z, not x (7 cm apart,
  R48 0.7). Another game's offsets and body index are bounded before they are used. [guess: that the bodies come in the
  same order in both games; that body 10 is RigidBody_Fort; the contact normal's sign; that a rider's controller runs
  the game's ground carry]
- Both are behind settings, off (TOTK_COOP_EN_RIDE_DECK=1, TOTK_COOP_EN_BOARD_DECK=1), until their repro passes.
  Three repros at the Golem_Fort place, one pair alone, 2026-11-20 (45 to 50 fps, 1% low 27 to 30, below a pair
  alone's 52 to 60 on the same GPU: the tester's own game at the time [guess]; the checks here do not depend on timing):
  - First (the nearest kinematic body as the boards' deck): the rider check failed (8.65 and 5.59 m); the boards were
    sent in the actor's frame first and picked bodies 1 and 5, limb bodies, while every lookout stood on body 10 in
    both games. Of its failing pairs, all but one second were the checker's own (two lines a second apart on a rider
    moving after a take-over, a 0.18 m bob of a standing rider read a second late in the copy, a ragdoll's seconds);
    the second left, in each lookout, was game B's first second after its own pause ended, both copy lookouts at
    their places from before the pause.
  - Second (body 10, the checker as below): passes, on 5 seconds paired a rider (the fight knocked them off and broke
    a board).
  - Third (with the boards' line): FAILS both checks, briefly. Every rider 0.27 to 0.30 m off, in y, in game A's
    copy, at its seconds 547 to 550, the three seconds after A's own pause ended (its world stood 37544 to 37546.7),
    against cm otherwise (30 seconds paired). The boards: median 0.03 to 0.07 m, up to 0.48 m, two seconds running in
    game B, at its first seconds as the copy (540 to 541 and 614 to 615) and 0.15 to 0.21 m later, mostly in z.
  - Reading [guess, consistent with the records]: in those seconds the deck body moved up to about 7 m in height
    against the Talus's root within a second (the fort Talus's rise and slam: body 10 from y 3.6 to -3.2 in the
    platform's frame, B's owner lines 37546 to 37549), and the rider and the board are put against the deck's pose
    read in phase 0, the end of the previous frame: a frame of that motion is 0.15 m at 45 fps. A's copy Talus was
    also at another phase of that motion than its owner just after A's pause (its body at 3.10 where B's was at -2.93,
    second 550): the drawn-pose gap of a copy after its game stood, not the riders'.
  - Read (research enemy/gaps/R57-deck-pose-frame-order.md): +0x98 is the body's last transform, written after each
    physics step; a deck tracks its bone from the slot-50 pass, and a copy's is teleported there each slot 50 with no
    velocity (its root's put sets Ctl+0x188 bit 0, and the warp handler sets the tracked bodies' transforms). Where the
    step runs against phase 0 and slot 50 was not found, but read as the game reads a body's next pose
    (main+0xa14d78: a pending set transform's matrix at [[body+0x60]+8] while that block's +0xd4 bit 6 is set, else
    +0x98), the deck in phase 0 is the bone pose of the frame before in either order; bare +0x98 is one frame or two
    behind. **Fixed** (coop_enemy_copy.c deck_now): the copy's rider put and board hold use that pose carried a frame
    on from this game's own previous sample (p + (p - p_prev), R R_prev^T R; TOTK_COOP_EN_TEST_SKIP=z: not carried),
    and the record lines measure the copy's place before this frame's put against the deck as last drawn.
  - Fourth repro (the fix; one pair alone, 45 to 50 fps, contended): the riders pass, on 8 paired seconds each, one
    second over (0.34 and 0.54 m) at a hand-over; the boards FAIL in game A (two seconds running, up to 0.86 m), at
    its first seconds as the copy and at 914 to 915 (0.27 to 0.34 m, along the deck's z), and game B's side 1 sat 0.18
    to 0.20 m off in z for many seconds, which no frame of lag makes [guess: the hold against the board's own Fixed
    constraint, R48 0.4]. Both stay off. Open: the boards' hold against their constraint; the riders' coverage.
  - **Fixed** (coop_players.c fix_held_release): a board held on a copy's deck is made keyframed while held (the
    game's own motion-type call, main+0xae4300, as a copy's main body is made static), so its Fixed constraint no longer
    pulls it toward its own rest while force_to drives it to its owner's place; its type comes back when the hold ends
    (a take-over, or no statement). TOTK_COOP_EN_BOARD_KF=0 leaves the type alone. [seen, the cause: under the
    velocity hold, game B's board sat 0.18 to 0.20 m off for many seconds, a gap the hold asks 1 m/s to close]
  - **Fifth repro (one pair alone, 59 to 60 fps, 1% low 44 to 51: the GPU free then): passes**, and both are on by
    default since (TOTK_COOP_EN_RIDE_DECK=0, TOTK_COOP_EN_BOARD_DECK=0 turn them off). Riders: 99 to 102 seconds
    paired, at most 0.03 m. Boards: median 0.03 to 0.04 m in both games, no two seconds running over 0.15 m. One
    second each over at a change of owner: game B's first second as the copy (0.25 m), and game A's first line as the
    copy at 40637 (2.85 and 2.95 m: the new owner's first statement had side 0 where side 1 stands and side 1 4.5 m
    along the deck, its boards just released from their hold) [seen, once; not read].
- **check.py** (riders_judged): each game logs once a second a rider's place in its platform body's frame ("en: rider:
  ... (run here|copy) on P body k at x y z ...; the body at ... in the platform's") with the body's place in the
  platform's root frame, so a different body in the two games shows; two adjacent seconds more than 0.15 m apart is a
  FAIL, each copy line against the nearest of its owner's lines of the second before, the same second and the next (the
  two games log at their own moments and the copy runs late), only while the owner's rider stands (within 0.2 m those
  seconds, one owner throughout), and not in or a second around a ragdoll its owner's game logged while running it.
  The seconds over are listed. [open: the copy put by the world, its line absent, is not judged]
- **check.py** (boards_judged): the game with the copy logs once a second, for a board stated in the deck frame, where
  its board stands in its own deck frame before that frame's hold, and its owner's place there ("fixed: board: ...");
  two seconds running more than 0.15 m apart is a FAIL. [open: the line reads before the hold against a place stated
  up to a frame earlier; the owner's board in its own deck frame is not logged]

**A Link's lift of a copy enemy** (the tester at the Pebblits on main 19480123: "the player that does not own the
Pebblit cannot pick it up") [read: research enemy/gaps/R49-player-lift-of-copy.md; seen: build\overnight\pebblit-play-1].
- Seen: game A refused eight setups ("the lift of the copy Enemy_Golem_Little ... by Player ... refused (its owner's game
  runs the body), from main+0x1ba6cc0"), 0.10 to 0.52 s apart; game B, the owner, lifted and threw the same Pebblit.
- Read (R49): the lift check asked the owner only for an enemy lifter this game runs; this game's Link has no cell.
  The Link's node ExecutePlayerLift asks the setup by key at its enter (main+0x23f43dc), then at the pick-up's trigger the
  request lifting main+0x1ba7388 and the request lifted main+0x1ba7504, neither of which calls the check: simply letting
  the setup through would lift the copy anyway, as in step 6.2's plateau run. The same hole was there for enemy lifters
  (OneShotLifterRequestLifting, main+0x254146c, calls main+0x1ba7388, not main+0x1ba6a20 as the code's comment and this
  plan said). A refusal at main+0x1ba7388 cancels cleanly: the node fails and its leave calls the setup cancel
  main+0x1ba722c, which puts the lifter back to phase 0. 8 frames (133 ms) from the Link's setup to its request [seen, one
  sample]; a take on one PC about a frame.
- **Fixed** (coop_enemy_copy.c en_copy_hook): this game's own Link is this game's lifter too; at a setup of a copy body
  the setup is let through, the owner asked, and (lifter, body, time) kept; the request lifting (a NEW HOOK,
  main+0x1ba7388, COOP_HOOKED_EN: a hook-list change, a full rebuild) is refused while that body is still a copy here and
  the lifter in phase 1, and otherwise let run, its line giving the time since the setup. Every check entry drops the
  lifter's record first. [guess: that the request's flags bit 0 needs no cancel of ours (the callers' leave cancels); a
  slow link may refuse the first press, its next finds the body this game's]
- What the other game shows: the copy followed the owner's own lift and throw state by state in the play [seen, R49], by
  the state sync as it is.
- **check.py** (lifts_judged): each refused lift of a copy by this game's Link, at the setup or at the request, a setup
  let through whose body did not become this game's within 2 s, and a lifting let run with the body still a copy, are
  FAILs.
  The Pebblit play fails it eight times.
- **Still refused by the owner** (the tester at the Pebblits again, 2026-11-22: "which I brought up before. And it's
  still not fixed"; build\v143\logs and build\v143play\logs, survey place Golem_Little B-3, game B running the four
  Pebblits).
  - Seen: game A's Link tried twice, at a907a704c6e46afb and 80c0251601b45b3a. Each setup was let through and the
    owner asked. Each request was refused 149 and 144 ms after the setup, still a copy.
  - B answered both asks "player 1's lifter would lift it: kept (it is in an interrupt action)". Each time B's own
    lift had already ended (Liftable 5 -> 0, B 152147 and 154096), and the Pebblit lay in its "Lifted" action, which
    it played to its end, about 3 s, before its death. B never offered it, so no later press could work.
  - Read (coop_enemy.c, the ENM_LIFT case): the owner's answer copied the distance hand-over's tests. One of them keeps
    an enemy whose BSA+0x26a8 status byte is 1 or 2 (an interrupt action under way). That test is the distance
    hand-over's, for a move a take-over would restart from its root (the restart is skipped mid-interrupt,
    coop_enemy_copy.c en_copy_precalc's take-over block). A lift needs no such wait: the lifter's own lift starts its
    own Lifted action in its game, and the lift's own truth is the body's Liftable state, which the answer tests first.
  - Timing [seen, one sample each]: the owner's answer reached the asker about 150 ms after the setup, and the Link's
    request comes 8 frames (133 ms) after it. So even an offer would come after the request, and the first press
    would be refused; the tester rejects a lift that takes two presses.
- **Fixed** (coop_enemy.c ENM_LIFT): the owner keeps the body from another game's lifter only when it is lifted,
  carried or thrown there (Liftable state above 0), a hit, flinch or ragdoll is under way, it is not drawn, the asker
  does not run, or this game's Link sits on it. The interrupt-action test is gone from the lift's answer; the distance
  hand-over keeps it.
- **Fixed, the first press** (coop_enemy_copy.c lift_hold; a NEW HOOK on ExecutePlayerLift's update main+0x23f45b0,
  COOP_HOOKED_EN: a hook-list change, a full rebuild). R49's rule 3: while the Link's request lifting is due (node
  phase 0, P+0xad8 bit 0x100), its lifter is in phase 1, its lift action (action state 0x2a) runs and the recorded
  body is still a copy, the update is not run, so the bit stays set and the request is asked again next frame. It ends
  when the body is this game's (the request goes on), when the action ends, or after TOTK_COOP_EN_LIFT_HOLD_MS
  (default 400, at most 800); then the update runs and the request is refused as before. [read: the update's three
  phases and its getters, Ghidra; guess: that the hold shows only as the body reaching the Link's hands later than its
  clip's grab, by the hold's length]
- Read, why the put-down Pebblits died (B's own game, never handed over: 80c0 was B's from its claim to its death):
  GolemLittle.interruptseq.root asks the death (OneShotDeathRequestDeath, reason 16) of a Pebblit lifted at least once
  (QueryLiftedAtLeastOnce) that is on the ground (QueryLiftableIsOnGround) with its blackboard bool set, which the
  graph sets from QueryLiftableIsThrown while it is off the ground; not thrown, it is given interrupt verb 173
  instead. So B's game took both Pebblits as thrown. Each hung still at its hold height (1.2 and 1.4 m over where it had
  stood, its Liftable 5 -> 0) for about 3 s, then died and dropped its ore. What state 5 is, and what held it in the
  air, is not read. [open: a run with B's Link lifting and dropping a Pebblit, frame records on, decides whether the
  hang is the game's or ours]
- **check.py** (lifts_judged) judges a refusal by the owner's answer to that ask. Kept because the body is "lifted,
  carried or thrown here" (held by the other game's lifter) is a correct refusal, counted apart. Every other refusal
  is a FAIL, the owner's reason given. The holds are reported, the longest given.
- **Pass** (one pair, the survey place Golem_Little B-3, after the tester's play):
  - B's Link lifts a Pebblit B runs, puts it down, and A's Link presses lift at it once, within 2 s: B offers it, A
    takes it, and A's first press lifts it (A's line "held N ms ...: the body is this game's: the request goes on",
    then its Liftable 0 -> 2), on this PC and with TOTK_COOP_TEST_NET=100,20,1 in both games.
  - While B's Link holds a Pebblit, A's press is refused with B's "kept (it is lifted, carried or thrown here)", and A's
    first press after B's put-down lifts it.
  - Handed back afterwards (A's Link far, B's near), the Pebblit acts again in both games: it leaves "Lifted", and B's
    own AI moves it within 5 s of its take-over.
  - lifts_judged: no FAIL; the pictures show the Pebblit in A's Link's hands in both windows. (2026-11-20, the tester's rule: treat the cause, not the symptom)

The tester's hand play of eleven families on 0c71f55f and 19480123 found more than twenty faults that both reports had
passed. Read against the readers' notes (research enemy/gaps R43 to R48, enemy/moves Talus-arms.md and
parts-and-rain.md, weather W1), they fall into five causes. A fix for one finding that leaves its cause standing is
not done. Marks as in the notes: [read], [seen], [guess].

| Cause | Findings it explains | Mechanism, with its mark |
|---|---|---|
| A. A copy is a second live simulation steered by a few stated values. What the owner's game decides and does not state, the copy's game decides again for itself or not at all. | Lynel and Hinox stand after a take-over (R43); Hinox walk slide (R45); shock arrows plain on the copy (R46); Talus arms drawn per game (Talus-arms 3); eye shots off the weak point (R44); riders drift on the fort (R48); guest rain (W1, parts-and-rain); the wet flag in the copy's own rain [guess] | R43: the scheduler starts a verb only on the change flag, which a copy's forced verb never set [read]. R45: Move_Normal blends on blackboard floats (UserSpeed and others) that the copy's own game fills [read]. R46: the copy's arrow replays the bare Shooter prepare and skips the equipment user's attachment wake [read]. Talus: the arm on the body is a model material toggled by a node and stated by blackboard HasRightArm and HasLeftArm [read]. R44: the weak point is tested on bones, which the copy poses itself [read]. R48: a rider is carried by its ground body's point velocity, and a copy's body is static, with no velocity [read]. |
| B. What an enemy holds, reserves or wakes is treated as an enemy or object of its own. | Talus arms doubled (Talus-arms 2); Stal head on in one game, off in the other (parts-and-rain 1); a player cannot lift a copy (the lift check refuses a Player lifter) | Talus: the arms are made once per Talus and reused; the "new" arms were the same actor under a new key from the mod's spawn sync [read]. Stal: the head is a sleeping reserve actor woken at the separation, not made [read]. Each then took its own owner by distance [seen]. |
| C. The owner's game spares work on what its own player does not attend to, while another player watches it. | Stutter and freezes when one camera looks away (R47); copies' clip steadiness 6 to 25 % against 0 to 5 % for owners in the kept surveys | R47: the LOD component's named pause mask thins the owner's clip to one frame in 3 to 7, and the copy follows it frame by frame [read + seen]. What sets the mask's bit (camera or distance) is not read. |
| D. A take-over is a set of restores found one at a time, and the distance hand-over makes many. | The Lynel stand (14 owner changes), arming after take-overs (four families), draws at take-over, the wet flag at a hand-over | en_copy_precalc's take-over block restores state item by item; R43 adds one more [read]. Offers fire at exact distance ties (2.0 m against 2.0 m) [seen]. No reading yet of whether the game has its own clean way to restart an enemy's AI. |
| E. The reports compared what is sent, not what is drawn. | Every case above passed check.py and sync_audit.py | The checks compare roots, commands and clocks; a pose, a blend, a material, a part's owner and a held attachment were never compared [read: the checks]. |

**Cause B, by the relation (the survey builder, 2026-11-20).** The enemy children of the RomFS census (research
enemy/gaps/R3-data q1_child_actors.tsv), by family:

| Family | Children (holder slot or Shooter reserve) | Covered |
|---|---|---|
| Golem (Talus, Fire, Ice) | Upper/Lower_Arm_L/R, Shooter reserves | relation key and owner; the arm on the body (materials); not its rigid bodies |
| Bokoblin, Moriblin, Lizalfos Bone | the head, holder BoneHead | relation key and owner; the head on the body (Mt_Head); not its eye and horn |
| Giant (Hinox, Stal Hinox) | Eye and Leg_Attention (holder); Bone_Arm_L, Chin, Rib (Shooter) | holder children by the relation; the Stal Hinox's thrown bones in its own table, by the relation (no enemy's shootables come from the system pool: research R65) |
| Drake (Gleeok) | Head_Attention (holder) | by the relation |
| Keese swarm | Keese_AllDays, Keese_Cadaver (holder) | by the relation, its children made by its AI announced by their relation key |
| Wizzrobe | Chuchu, Keese summons (holder) | by the relation (made by the owner's AI, announced by their relation key, made by name in the other game); seen keyed in the census run of 2026-11-21 (holder slots Chuchu and Keese) |
| Treant | the real Treant (its Dummy's holder Real) | by the relation since 72577d52: its Dummies are walked too, under the Dummy's placement hash or spawn-sync key; a copy made by name before the game's own Dummy woke its Real gives way to that Real (a doubled Evermean in game A before); at its death the Dummy is tombed for the other games (51180e59) |
| CaveMaster, Zombie, LikeLike, Octarock, MiddleBoss, Dragon, dungeon bosses | bullets, tar, thorns, tornadoes (Shooter, some holder) | own-table reserves and holder children by the relation; no enemy's shootables come from the system pool (R65) |
| Assassin, Kohga, LikeLike, Mogurudo, Octarock, Sandworm | holder slots with no named child (riding, KeepActor, EatActor, Keep_Weapon, TimerBomb) | by the relation when an enemy fills them |

**Fixed, not built or run when written:** `coop_enemy_rel.c` walks each enemy the sync knows, its ActorHolder slots
([comps+0xc8], the tree from +0x28, each slot's key string and entries, the child's link at entry+0x28) and its
Shooter's own reserve table ([comps+0x448], +0x20, 0x38-byte slots, 0xf8-byte records, the child's link at +0x20)
[read: parts-and-rain.md round 3], and gives each child a key of its relation (its parent's identity, the slot's key or
name hash, the index), the same in every game. The spawn sync keys the child by it (`coop_spawn_key_child`), announces
it by it, takes this game's own child of that key for a SPAWN or a re-make, and sends no reserve child of the census's
names before its relation is known; a child goes with its parent's owner (`coop_enemy.c en_part_of`, the relation first,
name and place only for one never seen in a table). The spawn sync no longer gives a woken reserve actor a new key:
its key is its relation's whatever it slept. `TOTK_COOP_EN_REL=0` turns the relation off. The system pool's shootables are not followed: a Shooter looks
a name up in its own table first, and the system pool's list (Game/ShootGlobalParam/Default) holds only
SmokeBomb_Smoke and Confusion_Effect; every surveyed shooter's shootables are its own table's [read: research enemy/gaps
R65]. 889980ef, which followed them behind TOTK_COOP_EN_REL_POOL=1, is reverted. Not read: whether a child's
dependency edge survives its sleep.
**The census for the families not yet played (the survey builder, 2026-11-21; runs at their places, one pair alone, GPU
shared, so only the keys and owners judged).** Keyed by the relation, seen: the Keese swarm's members (Keese_AllDay and
Keese_Cadaver, holder slots), the Moth Gibdo's Enemy_Zombie_Bullet (Shooter reserve), the Wizzrobe's summoned Chuchu
and Keese (holder slots), the fort Talus's arms. Not by the relation:
- **The Evermean's Real** and **a Talus's weak point** (its WeakPointUser's actor, [comps+0x500]): keyed by their
  relation since 72577d52 (both games the same keys at the Treant and Golem_Fort places; no key twice in a frame
  record after the give-way).
- **A summoned Keese remade three times before one stood** (the Wizzrobe place, a 26 fps run): not seen again in a
  49 fps run of the same place, where the summons were keyed and none was remade.
- **A Like Like's EatActor child and an Aerocuda's barrel** (survey.ps1 -Cases likelike-swallow; -Families Toby with
  TOTK_COOP_TEST_VERB=50,80,15000,800,Enemy_Toby,0xd4, both 59.9 fps): the swallow played in both games
  (EatAttackLoop, Resisted, DigestLoopWeapon) and the Aerocuda lifted (Catch_Rock); neither holds an enemy part (a
  Link or its weapon; a world object the object mirror has), and neither run had a part or lift finding.
The captain construct's fused device (an attachment): fused on the copy by the device's own call (TOTK_COOP_EN_ATTACH,
on, 0a35e09e) and switched on and off as its owner's (TOTK_COOP_EN_DEVON, on, c881f6e1). The talus-throw run's 176 s of left arms "with no animation update" were checker noise: a thrown
arm has no animation player (69fed086).

**Cause A, the rain (the survey builder).** The guest's rain was its own derivation of the host's fade: the ramp
main+0x231420 rewrites the forecast climate object's +0x2b8 every update and no setter of it exists [read: round 3].
So the host sends its +0x2b8 itself and the guest writes it into its own each tick while pinned; its own ramp moves it
one step at most between writes. Not read: where the wetting reads the rain in the frame.

**The Molduga: cause A (the survey builder, 2026-11-20; research enemy/moves Molduga.md).** Its root, commands,
clocks and drawn bits agree in both games' records [seen: the lead's molduga play]. What a copy does not run:
- **Its depth under the sand** is a bone offset its AI writes: `Sandworm.utility.nocalcskip.root` runs SandOffsetUpdate,
  easing the blackboard's CurrentSandOffset (from -8) toward TargetSandOffset, and ExecutePhysicsBoneMatrixControl moves
  Skl_Root by it through a request in the bone modifier [[[[comps+0x50]+0x20]+0x158]+0x148] [read]. All three sites
  that tick that unit go through main+0x50b404, the runner the mod turns away on a copy [read], so a copy has no
  request and stands about 8 m higher, through the sand [inferred], and a former owner keeps its last [guess]; at each
  of the five hand-overs the new owner resumed from its own stale offset [inferred], a candidate for the flicker.
- **Its sand wake** is the native TerrainDeform component, which runs on a copy, from three blackboard values
  (TerrainUpdateType, IsValidTerrainDeformBasePos, TerrainDeformBasePos) only the owner's utility node writes [read];
  and its 50 m HeightField collision body, placed 15 m behind it each frame by ExecuteSandWormHeightField, stays where
  a copy's game last put it [inferred].
- **The Link it threw** was a hit, not a push: game 1 line 1796, attack id 409, power 60, knock-back type 1 level 4, the
  copy's clip-armed Smash (ForceSuperSmash, impulse 5000) [seen; read]. On a copy its eight attack sensors follow bones
  that stand up to 8 m higher, at the surface where the Link is [inferred], and the copy lacks the owner's no-hit holds
  and its seven 80-tonne body parts' collision switch-off during the rush [inferred].
The fix at the cause: the owner states those blackboard values, and the copy runs the two units that only apply them
(the NoCalcSkip unit and the wake's and the HeightField's nodes), through the runner gate, for this family; asked of
the reader (the AI blackboard's setters, how the gate tells a unit). Check: `drawn-pose` (check.py, from the record's
"b0" and "bn") compares the body's offset from its model and three bones between the games; it needs a run to show
that the record's "b0" reads the offset [guess: that the bone finals and the model's matrix share an origin].
**Run (survey.ps1 -Families Sandworm, one pair alone, 2026-11-20):** the copy's unit ran (about a runner call a frame),
its bone modifier held one request and its CurrentSandOffset was its owner's to the hundredth, yet `drawn-pose` failed:
its bones 8 m above its owner's for the whole record ("b0" is bone 0's final in the model's space and agrees; the
offset is below bone 0). Read since (Molduga.md round 3): the requests are applied only from the calc's full body
(main+0x34aa60 -> main+0x450d8c -> main+0x295d83c), which a copy's reduced body never reaches. Applying them after the
copy's model phase by main+0x295d83c and a push was tried: applied about once a frame, the bones still 8 m high in most
seconds (once matching); why the write does not hold to the draw is not read, so that write is off by default
(TOTK_COOP_EN_BONE_REQ=1).
**Fixed since, by the owner's pose (2026-11-21).** The request's bone is Skl_Root (body record 3) in pose-skeleton
numbering; written as that record (9a828560, on), the copy's drawn pose went from p50 8.01 / p95 8.76 m to 0.11 /
1.19 m. The rest was the copy's own clip sampling (Molduga.md round 6: nothing but the clips poses the owner's rear
body), so the owner's whole skeleton is streamed (a51d26f4, TOTK_COOP_EN_POSE_STREAM, on): each pose stamped at the
phase 0 that sends it, translations at 1/512 m (Skl_Root stands 8 to 30 m from Root), the copy blending the two poses
around its T. Clean runs, p95 owned by A / by B: 0.046 / 0.045 m (mold8), 0.068 / 0.117 m (mold11), 0.075 / 0.041 m
(mold17), 0.107 m (mold18, by check.py's per-second delay, 9bcc4adc); stream off 14.0 / 1.7 m.
**Parked, two stretches** (lead, 2026-11-21): mold14 (owned by A, 0.68 m, a 2 s dive: the copy's rear body 1.7 m lower,
sideways the same, no delay fitting it, p50 0.57 m at the best) and mold16 (owned by B, 0.26 m after the per-second
delay). Known: they are not the pose's timing against the root (each frame's put lies between its two poses, the root
and the pose share one delay to 2 ms in every clean run, and that delay moves with the peer's clock, 63 to 81 ms); a
30-a-second stream misses the frame between two poses at the switch into JumpAttack (1.3 m for two frames), and sending
every frame did not remove the tails (tried, reverted, 683c7e12). Not read: what bends the copy's rear body in those
two dives when its pose is its owner's at that moment. The per-frame put record (TOTK_COOP_EN_TEST_POSE=1, the probe's
fields 10 to 13) is there for the next such stretch. Under a shared GPU the switch miss grows: at 24 fps (mold19) the
stream is about 12 poses a second, and the lunge switches read 1.9 to 3.9 m for 7 to 16 frames, p95 0.44 / 1.48 m.

**The Molduga, for the tester's next play** (2026-11-22; the tester saw it throw a Link into the sky, odd sand bumps, and
a flicker and a jump at a change of owner). Judged with the three on (`TOTK_COOP_EN_POSE_ALL`, `_PREPUSH`,
`_MODELROOT`) and `TOTK_COOP_EN_BB_UNIT=1`, at the Sandworm place, one pair alone at 58 fps or more. Pass conditions:
- **a. Its hit zones follow its drawn body.**
  - Every copy's sensors' bone targets within 0.01 m of its drawn bones at p95 (check.py `SHAPE_GAP`).
  - No blow of a copy's on a Link with its owner's attack not armed.
- **b. Its sand wake and collision as its owner's.**
  - The copy's TerrainUpdateType, IsValidTerrainDeformBasePos and TerrainDeformBasePos (within 0.5 m) equal its
    owner's in 95 % of the frames both games run it.
  - CurrentSandOffset within 0.5 m in 95 % of those frames.
- **c. No flicker and no jump at a change of owner.** In the 3 s after each take-over:
  - the drawn pose at p95 under 0.3 m;
  - no frame where the root moves more than 1 m from the frame before;
  - its drawn mask unchanged against its owner's.
- **d. The two parked dives.** What bends the copy's rear body (mold14, mold16) is read and fixed: drawn pose p95
  under 0.15 m in a dive.
- **e. The lunge under load.** At the switch into JumpAttack, frames over 1 m no more than 2 a switch at 58 fps or more.
  Where a frame rate of 24 cannot close it, why, in numbers.

**The take-over resumes the owner's step (cause D, every family; 2026-11-22).** Found at the Molduga's take-overs in
the air (build/mold-bb2, the per-frame controller probe): the new owner's scheduler, stopped and started again at the
take-over, picks its verb's first sequence (research enemy/gaps/R73: the picker main+0x46f770 is always given start
index 0 there). The Molduga's verb 6 (EnemyDiscovered: [0] Turn then SwimFast, [1] Jump, [2] Stop) went to Turn while
its owner was in the Jump, and its controller then took it down to the sand at 82 to 200 m/s: 26 m in 6 frames at
436.6, 8 m in 5 at 440.8 [seen]. The owner states its running record's index under its brain verb (EnState.sidx); at a
take-over the new owner writes its owner's controller move state and velocity (cct_write) and gives the picker that
index for its first pick (TOTK_COOP_EN_TAKE_RESUME=1, off by default; TOTK_COOP_EN_TEST_FLIP=resume,<s> for judging).
Pass conditions, at 58 fps or more:
- **Every take-over:** the new owner's first pick gets its old owner's index (the log line), in every family run.
- **The Molduga taken over in the air** (TOTK_COOP_EN_TEST_OFFER_IN=JumpAttack,20: its owner offers it mid-leap): no
  frame where the root goes down faster than the owner's own dive does (3.3 m/s, 0.06 m a frame at 60); and the
  leap ends in a dive as its owner's do. If the new owner's own action cannot carry the leap on (a Jump started
  afresh from that height, the reader's warning), the copy-action path for it (TOTK_COOP_EN_ACT_FAMILY=Enemy_Sandworm)
  is tried, with whether its controller's jump fights the stream's puts.
- **The take-over windows** (c above, and the Lynel hand-over churn record): drawn pose p95 under 0.3 m, no root step
  over 1 m, with the resume on against off in the same run.

**Runs (2026-11-22, the Sandworm place, the three on with `TOTK_COOP_EN_BB_UNIT=1`).** Judged: build/mold-res (59.5 /
59.5 fps; resume flipped every 7 s, the Molduga offered mid-leap) and build/mold-act (59.6 / 59.1, the same with the
copy-action path on for it). Not judged for their frame rate, other pairs on the GPU: build/mold-bb (55.6 / 56.6),
mold-bb2 (45.0 / 45.7), mold-bb3 (58.1 / 54.7).
- **a passes.** The sensors' bone targets 0.0000 m from the drawn bones over 1,874 to 1,958 frames a copy, flip on and off.
- **b, not quite.** Per frame at the copy's lag (check.py bb_judged): sand offset 100 %, the wake's type 99 to 100 %, its
  valid flag 100 % in every run; the wake's base place within 0.5 m 90 to 98 % (p95 0.15 to 0.69 m), under 95 % for the
  copy in B in mold-res (90 %). Compared once a second at one instant it had read 35 and 64 %: the base place moves
  metres a second against the root in a swim, and the copy shows its owner of about 80 ms before.
- **c, without the resume:** each take-over in the air went to Turn at once and the controller took the body down at 82
  to 200 m/s (mold-res 615 and 629, mold-bb2 436.6 and 440.8): the snap the tester saw. **With it** (the first pick got
  its owner's step 1 of 3 at every take-over in the on windows): the leap's step goes on (JumpAttack, then
  JumpAttackDive, no Turn), but the new owner's controller falls at once at 66.7 to 70.4 m/s from 17.7 m up (575.3), as
  no jump node drives it there. **With the copy-action path on as well** (mold-act 319, one take-over in the air): the
  controller goes from +26.2 to -26.4 m/s and the body down at 26.5 m/s at most, as its owner's untouched leaps (24.6 to
  26.0), and the leap ends in a dive. Left: (1) the new owner starts from its copy's place, its owner's of 80 ms before,
  so the old owner's game steps back 1.7 m at 21 m/s and holds 3 frames (318.235; check.py's stutter 4.78x); (2) the
  leap's top is cut, the controller turning from +22.6 to -12.5 m/s at the take-over (its top 150.9 m against its
  owner's 160 to 163); (3) the copy-action path spoils the copy's drawn pose in a swim: p95 0.489 m, 465 of 3,193
  frames over 0.15 m, a 23 s SwimFast stretch up to 1.07 m with the same command and clock, against 0.153 m without it.
  So that path is not kept for the Molduga as it stands. Limited to the Jump (verb 13; build/mold-act13, 59.6 / 59.3
  fps) it launched a second leap when taken over twice in one: a new Enter of the jump module from mid-air (research
  R73 addendum 2), one leap to 229.7 m.
- **c passes in the air with the owner's gravity and velocity after the first tick** (build/mold-leap, 59.8 / 59.8 fps,
  the resume flipped every 7 s, the old owner's ease on). The owner states its controller's gravity as the
  controller's own getter gives it (K's vtable +0x1f8, which the node QueryPhysicsCctGetGravity reads, main+0x26daf74;
  EnState.cgrav), and a game that takes it over in the air gives it back through the setter the node
  OneShotPhysicsCctSetGravity calls (+0x200, main+0x2554e30), with its owner's velocity, in the three frames after its
  first tick [read]. Its first tick had left it at -126.5 and -40.0 m/s; the owner's +22.6 and -11.9 then held, and
  the gravity read -19.72 and -15.78 m/s^2 in both games (0.68 and 0.544 of 29). B took it over rising at 149.0 m: the
  leap's top 162.1 m against its owner's 163.5 (mold-base, three leaps), its fall at most 13.3 m/s; A took it back
  falling at 156.6 m: at most 22.7 m/s (its owner's own leaps 24.6 to 26.0), then the dive at 3.2 m/s as its owner's.
  Off in the same run: Turn and 89.6 and 198.7 m/s. Judged from the games' "en: pos" lines: the frame record held no
  rows then, the Molduga farther from both Links than the record's reach. **With the night's settings** (TAKE_RESUME=1
  and HO_EASE=1, no flip; build/mold-tonight, 59.8 / 59.8 fps, on 35e922aa): five take-overs in the air, each the
  owner's arc: tops 159.5 to 164.8 m (taken over past the top at 159.5 twice), falls at most 12.0 to 23.8 m/s, each
  leap ending in its dive on the sand; the old owner's game stepped back at most 0.66 m; no stutter finding.
- **The night's settings at other families' take-overs** (on b0951c31; each change of owner's 3 s: the copy's drawn
  pose, the old owner's step back, a stand: the new owner not moving and its clip still where it had moved or played):
  - The Lynel place (build/takes-lynel, 59.5 / 59.2 fps, its hand-overs at the pauses): 3 take-overs, each first pick
    its owner's step, no stand, no step back. One copy's pose p95 0.315 m in its 3 s, against 0.064 / 0.074 m over the
    whole run: 1.2 s in, for 15 frames, the copy's clip clock held four frames at a time (33.5, 36.0, 38.0, 40.5)
    while its owner's went 0.5 a frame, so its new owner's poses came about one in four then [seen]; why is not read.
  - The Bokoblin_Boss camp (build/takes-boss, 53.7 / 53.7 fps, not judged for its frame rate, another pair on the GPU):
    37 changes of owner, many at once at the pauses; 27 first picks its owner's step and none refused; no stand; the
    old owner's step back at most 0.25 m; drawn pose p95 at most 0.255 m.
  - **Judged in every run since** (check.py takeovers_judged, 37cc5324): the copy against its owner's frames at the
    instant it shows. Rejudged so: the Lynel's 5 changes at most 0.030 m (its 0.315 m above was the first script's
    pairing at a fixed 80 ms while the copy's delay was 70 ms in a charge: its poses came every frame, 33 ms apart, at
    70 to 83 ms, and what held four frames at a time was its clip clock, from the states, not what is drawn), the
    Molduga's 11 at most 0.086 m, the camp's 35 at most 0.038 m; no stand, no step back over 1 m. Without the ease
    (build/mold-res) it fails 4 steps back of 1.78 to 2.04 m; in the tester's play of 2026-11-22 (before the ease and
    the resume) 6 of 1.23 to 1.67 m and one window at 0.54 m.
- **The "differences held two seconds" FAILs** (the tester's play of 2026-11-22: 4; build/takes-lynel: 5) were all the
  seconds' drawn-pose compare, none the game's:
  - Bokoblins 1.5 to 2.0 m apart for 2 to 8 s: a camp about 1.6 km from both Links that no game ran (roles "r" and
    "l"), each game drawing its own idle, WaitAtCamp in one and Squat in the other. That compare now takes only an
    enemy one game runs and the other shows as its copy.
  - The Lynel's bone 0 1.55 and 9.01 m apart (47 and 11 s) while its frames read bone 0 against its model 0.000 m:
    bone 0's final is from each game's grid origin, which main's compare (wrap10, f3bcaabc) now reads on 10 m steps;
    and its bones 1.72 m apart for 4 s in a charge, two samples about 80 ms apart where its frames read p95 0.064 m. A
    second whose frame rows hold the pose probe in both games is now left to the per-frame drawn pose.
  - Rejudged: build/takes-lynel PASS; the tester's play holds none (its FAIL is now its take-over windows above).
- **The old owner's ease passes** (build/mold-hoease, 59.7 / 59.7 fps, flipped every 7 s): stepped back 0.03 to 0.43 m
  at a take-over on, 0.66 to 0.93 m off (0.8 to 2.0 m in mold-res and mold-act), no stutter finding (0.42x). It still
  holds 1 to 8 frames where the new owner's first states come late: it eases onto the stream and makes no motion of
  its own.
- **d passes where no take-over is.** Against the owner's own frames at the instant the copy shows (the frame line's
  "x", coop_enemy_pose_shown_at): the dives p95 0.032 m in mold-res's off windows (681 frames), 0.110 m in mold-act's;
  the dives just after a take-over in the air 0.20 to 0.21 m. Under load the older measure read 0.24 to 0.27 m (45 and
  54.7 fps); a pose every frame under load (`TOTK_COOP_EN_POSE_SPAN_MS`, 36 by default: every other frame at 60, every
  frame below about 55) is built and not yet run against the old rule (`TOTK_COOP_EN_TEST_FLIP=span,<s>` flips 17
  against 36 ms in one run).
- **e passes.** One frame over 1 m at each switch into JumpAttack at 59.8 fps (mold-base, 4 switches), and one at 45
  fps (mold-bb2, 5 switches): 1.2 to 2.9 m on the switch's first frame, then under 0.6 m.

**The owner's pose for every family (cause A; designed 2026-11-21, a prototype off by default, not run).**

The survey gate of 2026-11-21: 35 runs, all at clean frame times, with no family passing.
- **The plain reading:** drawn-pose fails in every family whose copy samples its own clips. It passes where the
  owner's pose is streamed (the Molduga) and in the captain construct.
- **This is the general form**, if the node-time fix does not close the gap. It extends the Molduga's stream
  (coop_enemy_pose.c): `TOTK_COOP_EN_POSE_ALL=1`, and `TOTK_COOP_EN_POSE_ALL_N` for the budget.

- **Which enemies.**
  - The owner streams the enemies it runs within 40 m of another player's stand-in in its game, nearest first, at
    most N (6), chosen twice a second at phase 0 (`pose_all_pick`).
  - Whether the copy is drawn in the other game is not known to the owner [guess: 40 m is about the draw range of
    a humanoid's full skeleton].
  - A copy puts any fresh pose it is sent.
- **The packet.** As the Molduga's:
  - a 30-byte root, then 12 bytes a bone: the rotation's smallest three components at 1/32767, and the translation
    at 1/512 m in three int16;
  - a 44-byte message header per part of up to 1,100 bytes (89 bones);
  - sent every other frame (30 a second at 60 fps).
- **Bytes per enemy, by its skeleton** (the models' FSKL bone counts):

  | Family | Bones | Bytes a pose | Parts | KB/s |
  |---|---:|---:|---:|---:|
  | Keese | 7 | 158 | 1 | 4.7 |
  | Talus | 22 | 338 | 1 | 10 |
  | Chuchu | 25 | 374 | 1 | 11 |
  | fort Talus | 49 | 662 | 1 | 20 |
  | soldier construct | 55 | 734 | 1 | 22 |
  | Gibdo | 60 | 794 | 1 | 24 |
  | Lizalfos | 65 | 854 | 1 | 26 |
  | Moth Gibdo, Horablin | 67 | 878 | 1 | 26 |
  | captain | 74 | 962 | 1 | 29 |
  | Like Like | 75 | 974 | 1 | 29 |
  | Bokoblin | 76 | 986 | 1 | 30 |
  | Moblin | 82 | 1,058 | 1 | 32 |
  | Boss Bokoblin | 85 | 1,094 | 1 | 33 |
  | Aerocuda | 87 | 1,118 | 1 | 34 |
  | Wizzrobe | 89 | 1,142 | 1 | 34 |
  | Hinox, Molduga | 109 | 1,426 | 2 | 43 |
  | Lynel | 116 | 1,510 | 2 | 45 |

- **Totals per peer.**
  - A ten-Bokoblin camp would be about 300 KB/s. With the budget of six, about 180 KB/s (1.4 Mbit/s).
  - Nothing past 6 is sent: the seventh enemy keeps its own clip's pose.
  - The next saving, not built: send a bone's translation only when it differs from its last sent one, with a
    per-pose mask. Most bones only rotate, so a Bokoblin's pose would come down to about 76 x 6 + a few
    translations, about 530 bytes (16 KB/s).
- **Parts.**
  - Two parts: the Hinox, the Molduga and the Lynel (over 89 bones).
  - Everything else fits one part.
  - POSE_PARTS (4) and PUP_BONES (330) hold any family above.
- **With the clip sync.**
  - Left as it is: the copy's clips still play its owner's commands and clocks.
  - Its events, effects, attack arming and the sensors that follow its bones still come from its own clips.
  - The stream only writes the drawn bones, after the model phase: the root's records against the copy's own root
    (`coop_enemy_bones_put`).
  - Each pose carries the owner's frame stamp. The copy blends the two around its T, the moment its root shows, so
    pose and root come from one owner moment: in every clean Molduga run they shared a delay to 2 ms.
  - The ring holds 6 poses (100 ms at 30 a second).
- **A packet late.**
  - Past the newest pose, the newest is shown.
  - With no pose for 0.3 s, the copy's own clip pose is drawn again. That is what it drew before the stream, and the
    clip sync keeps it near.
  - A ragdoll keeps its own path: its two newest poses by arrival.
- **Not built.**
  - The copy's game asking for the stream only while it draws that copy.
  - The translation mask.
  - A per-family bone subset, such as a humanoid's upper body only.

Judged, once moblin-builder's node-time runs are in, against the gate's figures for the same places. Pass condition:
drawn-pose p95 0.15 m in the families streamed, with no new arming, effects or blow findings.

**First run (2026-11-21, build/survey-pall-off and -on, one pair alone).**
- The Bokoblin camp's frames over 0.15 m went from 1,509 of 11,622 off to 1,417 of 15,345 on. Split by check.py's
  streamed flag (7c6bfb92), the streamed frames had 505 of 10,613 (4.8 %) and the unstreamed 910 of 3,949 (23 %).
- The streamed Lynel stayed 0.2 to 0.7 m off its owner at the same command and clock: 423 of 591 frames over 0.15 m,
  although each frame was put between the two poses around T.
- About 175 KB/s with six Bokoblins streamed, and 44 KB/s for the Lynel.

**The stream as the copy's pose for everything (cause A; built 2026-11-21, `TOTK_COOP_EN_POSE_PREPUSH=1`, off by
default).** Research enemy/gaps R69: inside the model phase main+0x245030, the phase's own push main+0x24cc30 builds the
finals from the copy's records. After it, the sensors, rigid bodies and equipment aim at those finals through
main+0x469ba0. The stream's put came after the phase, so it was drawn while a streamed copy's blows, bodies and held
weapon followed its own clips.
- **The fix.** The stream's records are written at the entry of that push, called from the phase (x30 main+0x245968),
  for a streamed copy's model only, and no second push is made (`coop_enemy_pose.c` `en_pose_push`). A phase that makes
  no push keeps the old put after it, counted in the pose line.
- **The measure.** `en_pose_target` notes each bone target read after the put (main+0x469ba0's unit record and model).
  The per-frame record gives how many were read, and the largest gap between a target's bone at the read and as drawn.
- **R69 5's suspects**, logged once per skeleton in both games (the "skeleton (owner)" and "(copy)" lines): bones whose
  record word 0 has both bits 0x0c000000, the build kind, the [sk+0x50] callback, and the scale. A suspect that differs
  between the two games is folded in after the run that shows it.
- **Pass condition**, one pair alone at 58 fps or more, with `TOTK_COOP_EN_POSE_ALL=1`, `TOTK_COOP_EN_POSE_PREPUSH=1`
  and `TOTK_COOP_EN_TEST_POSE=1`:
  - at the Lynel place, the streamed frames' drawn-pose p95 is under 0.15 m;
  - every streamed copy's shapes' bone targets are within 0.01 m of its drawn bones at p95 (check.py
    `SHAPE_GAP`: every bone target read after the put, the "Weapon" sensors on the holder's own list among them, R69 2);
  - at the Bokoblin place, the streamed frames over 0.15 m are no more than 4.8 %;
  - no new arming, effect or blow findings against build/survey-pall-on;
  - the pose line's puts after the phase stay near 0.
- **First run (2026-11-21, build/survey-prepush, one pair alone, 59.6 to 59.9 fps): FAIL at the Lynel; the Bokoblins
  pass.**
  - Pre-push ran: 2,692 and 3,013 streamed puts went before the phase's own push, and 232 and 148 after it (the phase
    made none).
  - Bokoblin camp: 243 of 10,750 streamed frames over 0.15 m (2.3 %, against 4.8 % with the put after the phase).
    The unstreamed frames: 454 of 3,845.
  - Lynel: streamed p95 0.36 m (copy in B) and 0.58 m (copy in A), 1,198 of 3,663 frames over 0.15 m (33 %). With the
    put after the phase it was p95 1.04 and 0.71 m, 72 %. Better, not under 0.15 m.
  - The shapes' check is **not measured**. Every streamed frame read 0 bone targets: on these copies nothing after the
    push calls main+0x469ba0 with the copy's model. The trackers reach the finals some other way (R69: the bone getter,
    unit vtable +0x78, is inlined in main+0x24fee0), so the hook has to move to where they read. Until then the claim
    that the shapes follow the stream rests on R69's order read alone.
  - **R69 5's suspects, settled for the Lynel** [seen: the skeleton lines, both games]: no bone with the 0x0c000000
    record bits, build kind 2 (so no [sk+0x50] callback; object 0, bone -1), and the scale exactly 1. None of the three
    is the Lynel's gap.
  - In the Bokoblin and Moblin skeletons the scale moves, up to 0.30 off 1 in both games' records, and the stream does
    not carry it.
  - Findings against build/survey-pall-on:
    - Bokoblin: other=7 and arm-missed=1, against other=8. The arm-missed is one copy armed in 0 of 2 owner frames,
      with 48 left out. Arming comes from the copy's own clips, which the pre-push does not change [inference]: a
      count too small to judge.
    - Lynel: other=4, against other=2 and error=1. Its new lines are 1 s with no animation update, and the copy's
      RequestGear or StickX off its owner's for 2 s. Its root error over 0.3 m is gone.
    - No effect or blow finding in either run.
- **Second run (2026-11-21, build/survey-scale, with `TOTK_COOP_EN_POSE_SCALE=1` as well; 59.7 to 59.9 fps).**
  - **Where the Lynel's gap is.** Bone 0 against its own model, now in the per-frame record and judged at the copy's
    lag, is p50 and p95 0.000 m in both games, and the model's place (the root's error) is p95 0.17 to 0.20 m. Its
    streamed drawn pose is p95 0.56 and 0.59 m. So the gap is in the bones' shape from bone 0, not where the model is
    put.
    - The once-a-second line's "bone 0 from its model 1.1 to 1.4 m" is the raw bone-0 final of both games at one
      instant, with no lag. At a gallop, the lag of a fast mover [inference]; the Bokoblins, standing, read 0.00 there.
    - The Horriblin's hang (bone 0 8.1 m off its model in one game, x and z equal) is another case.
  - **Scale streamed: worse, so it stays off** (`TOTK_COOP_EN_POSE_SCALE`, off by default). Only bones whose scale is
    more than 0.002 off 1 are sent, 8 bytes each, and the copy sets every bone's scale (1 where none is sent).
    - The Bokoblin camp's streamed frames over 0.15 m: 599 of 11,494 (5.2 %), against 2.3 % without it.
    - Per copy, the streamed p95's median went from 0.071 to 0.104 m, and the quartiles from 0.043 to 0.107 m to
      0.077 to 0.141 m.
    - The Lynel's scale is 1, so the stream sent it nothing new. Yet its streamed frames over 0.15 m went from 33 % to
      72 % between the two runs: one run per side does not separate a small change from the spread between runs.
    - Not read: whether record floats 4 to 6 are the scale the build applies (R69 5 names them so).
- **Within one run (2026-11-21, build/survey-flip-prepush, `TOTK_COOP_EN_TEST_FLIP=prepush,10`: on and off by turns
  every 10 s in both games, judged apart by check.py; 59.6 to 59.9 fps).**
  - **Drawing: no change, as designed.** The pre-push moves only when the records are written, not what they hold.
    - Bokoblin streamed frames over 0.15 m: 268 of 5,891 on (4.5 %), 123 of 3,370 off (3.6 %).
    - Lynel: 1,129 of 1,826 on (61.8 %), 812 of 1,592 off (51.0 %).
    - The 4.8 % to 2.3 % of the two single runs was the spread between runs.
  - **Shapes: they follow the stream** [seen]. Research enemy/gaps R70: on a copy, the calc's own warp clears the put
    bits before the phase. So after the push, the sensors are aimed by main+0x24fee0, which reads the bone's final
    itself; the measure moved to its entry (x30 main+0x247040 or 0x2470b0, x2 the unit record, x4 the model).
    - Bokoblins: 17 copies, 14,408 frames, the sensors' bone targets 0.0000 m from the drawn bones at p95 and max.
      The pass condition's shapes check passes there.
    - Lynel: no sensor target read on that path. Its shapes are aimed some other way, not read.
    - R70's guess holds: at the push, the copy's Ctl+0x188 & 0x403 = 0x400, bits 0 and 1 already clear.
  - **The Lynel's model has two units** (model+0x28's table): unit 0, its 116-bone body, which the stream writes and
    the probe reads; and unit 1, 3 bones, not streamed. The probe's three bones (29, 58, 87) all fail on unit 0, the
    streamed one, so the gap is not a second unit. The next place to look is where unit 0's finals are built from the
    streamed records.
  - **The shapes' other side** (build/survey-flip2, prepush flipping): with the put after the phase, the streamed
    Bokoblin copies' sensors aim 0.25 to 2.26 m (p95) from the drawn bones. With the pre-push, p95 0.0000 m for every
    copy with enough frames; the worst frame reaches 1.6 m. So the pre-push is worth having, with pose-all.
- **The Lynel's gap, found by measurement** (`TOTK_COOP_EN_TEST_REBUILD=1`: in one game, the drawn finals against
  finals the game's own push builds again, the finals cleared first).
  - The owner draws exactly its records: 0.000 m at all 116 bones in 130 of 131 checks (build/survey-rebuild2).
  - A copy draws exactly its records: 0.000 m in 132 checks.
  - Finals built from the records as the stream packs and puts them miss the owner's by 0.1 to 0.18 m at bone 0,
    growing to 0.6 m down the chain. Bone 58's record agrees to 2 mm, the 1/512 m step.
  - So the loss is the model's matrix. The put wrote model+0x1f8 as the copy's actor's place and turn. The owner's
    model phase sets it from the main body (main+0x257310 at 0x245654), and a Lynel's body turns off its actor's turn
    [inference: the rebuild's numbers, not read in the code].
- **The fix (`TOTK_COOP_EN_POSE_MODELROOT=1`, off by default).** The pose's root carries the owner's model matrix
  against its actor (place in the actor's frame and turn, bytes 30 to 57; `POSE_ROOT` 58). The copy's model matrix is
  its own actor's times that, so its root stays the stated one. Judged with the flip test (build/survey-flip-mroot2):
  - Lynel streamed frames over 0.15 m: 50 of 570 with it on (8.8 %), 285 of 382 off (74.6 %). By copy:
    - the copy in A (run by B): p95 0.074 m on (465 frames), 0.510 m off;
    - the copy in B (run by A): p95 0.838 m on, over 105 frames in three short windows, 0.579 m off; not read
      further.
  - Bokoblin: no change, as their bodies keep their actors' turn: 4.6 % on, 4.9 % off.
  - The rebuild of the stream's records: median 0.010 m, max 0.85 m, over 89 checks (0.1 to 0.6 m before).
  - 59.8 to 59.9 fps at the Lynel place. 58.3 to 58.4 at the Bokoblin place, above 58 but contended.
  - The first run of it was wrong: the turn was written at bytes 46 to 61, over the first bone's, which made the
    copies 11 m off (build/survey-flip-mroot).
- **A short gate with the three on** (2026-11-21, build/gate-three: `TOTK_COOP_EN_POSE_ALL`, `_PREPUSH`, `_MODELROOT`
  and `TOTK_COOP_EN_TEST_POSE`; one pair alone each; drawn pose split by streamed frames within each run).

  | Family | Streamed over 0.15 m | Unstreamed over 0.15 m | Median copy's streamed p95 | Shapes gap p95 | KB/s peak (mean) | fps A / B |
  |---|---:|---:|---:|---:|---:|---|
  | Lynel | 59 of 2,642 (2.2 %) | 44 of 501 (8.8 %) | 0.109 m | none read there | 45 (38) | 59.9 / 59.9 |
  | Giant | 68 of 1,208 (5.6 %) | none | 0.128 m | none read there | 43 (37) | 59.8 / 59.9 |
  | Moriblin_Bone | 334 of 8,294 (4.0 %) | 938 of 2,363 (39.7 %) | 0.156 m | 0.0000 m | 100 (43) | 59.7 / 59.9 |
  | Treant | 132 of 6,100 (2.2 %) | 16 of 23 | 0.048 m | 0.0000 m | 61 (33) | 59.4 / 59.4 |
  | Bokoblin_Boss | 698 of 10,504 (6.6 %) | 142 of 422 (33.6 %) | 0.165 m | 0.0000 m | 182 (111) | 56.9 / 55.9: not judged |
  | Bokoblin_Bone | 604 of 4,993 (12.1 %) | 283 of 763 (37.1 %) | 0.283 m | 0.0000 m | 85 (55) | 59.1 / 57.3: not judged |
  | Lizalfos | 279 of 4,280 (6.5 %) | 239 of 561 (42.6 %) | 0.188 m | 0.0000 m | 113 (68) | 59.8 / 59.9 |

  - Every family still fails on findings of its own, most of them differences held two seconds and drawn-pose lines.
    The Treant's arming apart from its owner (3 extra, 3 missed) was in the survey gate too (3).
  - **Why frames go unstreamed** (read from the records: each unstreamed copy frame against its owner's frame then,
    with the roles from the once-a-second lines).
    - Past the budget of six: 7 % (Moriblin_Bone) and 16 % (Bokoblin_Boss); in the other camps, none.
    - The owner's record not holding the enemy (beyond its check range): 12 to 26 %.
    - The rest, 32 to 88 %: within 40 m of the other Link and within the budget, put earlier, then not for 11 to over 60
      frames. So the stream to that copy stopped for a while.
      - Not read: whether the owner's pick, which measures to the stand-in's actor, saw it beyond 40 m.
    - So a smaller packet to raise the budget is not the main lever. The gaps are.
  - **The B copy's 0.838 m** in build/survey-flip-mroot2 is the same thing [read from the record]. B's stand-in was
    carried from the Lynel at about 16 m/s to 167 m, the pick dropped it at 40 m, and the copy drew its newest pose:
    fresh by arrival, but 151 ms to 1.9 s old by its T (blend 1). With poses arriving, it read p50 0.01 to 0.03 m.
  - **The streamed tail** (the streamed frames still over 0.15 m, read from the same records at each copy's lag).
    - None of the moments below explains most of it: 52 to 88 % of the tail falls outside them all.
    - Within 1 s of a change of owner: 9 to 22 % in most families, 48 % for the Giant.
    - Within 1 s of the stream resuming: 2 to 15 % (the Lizalfos 15 %).
    - A pose past the newest: at most 6 %. Fast turns, the owner's yaw over 180 degrees a second: at most 6 %.
    - The probe bone furthest off is most often n/4 (bone 19 of a Bokoblin's 76, 29 of the Lynel's 116); for the
      Lizalfos it is n/2. Which bones those are, and what moves them, is not read.
- **The gaps, by cause** (2026-11-21; build/gate-slots, gate-pick, gate-pick2; one pair alone at 59.7 to 59.9 fps).
  - **Slots.** Each game held 8 poses for its own enemies and its copies together. A slot was freed only 90 frames after
    its last use, so a camp both games stream starved. Now 32 (`POSE_SLOTS`).
    - Moriblin_Bone's unstreamed copy frames went from 22 % (gate-three) to 8 % (gate-slots).
    - Its streamed frames over 0.15 m went from 4.0 % to 2.5 %, and the median copy's p95 from 0.156 to 0.061 m.
    - With 32, no pose was ever refused for want of a slot.
  - **(b) the owner's model phase not run:** small. The pick's own counts per enemy: frames chosen, frames its model
    phase ran while chosen, poses sent. In nearly every 5 s window they were chosen = phase = 2 x sent. A few windows
    ran short (65, 40, 20; once 25, 0, 0), near the pauses.
  - **(c) not taken:** small. The copy's counts, every pose it did not take, and why:
    - none had parts from two poses, and none lacked a slot;
    - 170 to 478 were older than 0.3 s;
    - 7,600 to 8,800 were the same pose again, which is normal.
  - **(a) the pick:** most of what is left. When the pick chooses an enemy it is sent and taken, so the remaining gaps
    are frames it was not chosen.
    - The pick measured its 40 m to the stand-ins' actor positions, which stay where a stand-in was made
      (coop_players.c `coop_player_places`). In one run they stood up to 2.8 to 4 km from their players' places.
    - It now measures to the reported places.
    - **Correction, 2026-11-21 (the audit of the actor field's readers):** the field does not stay where the stand-in
      was made. coop_puppet_place writes it each frame the stand-in's update runs [read]. The pick's own line in
      build/gate-pick read it within 1.6 m of the reported place in most 10 s windows, and 2.8 and 4 km only in the
      window of the survey's own travel put, when the stand-in stood at the old place for about a second and its error
      line read up to 4,013 m, back to 0.00 m within a second [seen]. In two windows it read 7.1 and 9.9 m with the
      world running and no put or hold: the error line had the stand-in up to 7.14 m behind its owner for half a second
      in a fight (gate-pick2 Moriblin_Bone B at 61.5 s) [seen; why it lags so, not read]. So the pick's change counts
      at a warp and in such moments; dbd1c115 credits its 22 to 8 % at Moriblin_Bone to the slots.
    - The other sites that measure how far another player is now take the reported places too: the LOD hold and the
      owner's clip drive (coop_enemy_copy.c clip_links), the check records' "near a Link" (coop_check.c links_of) and
      the storm strike's owner (coop_elem.c strike_theirs). The hand-over by distance, the herd, the markers and the
      far sweep already did; the far sweep also takes the stand-ins' fields, nearest of all, so a stale field only keeps
      a thing. Sites that need where the stand-in's body stands in this game keep the field: the blow's attacker place
      (coop_enemy_hit.c), things put on it or its shield, the nearest-Link owner of an object made here, riders' weight,
      its burning effect and the name tags. Built, not run.
    - **Pass condition for its Lynel run** (written before it, 2026-11-22; the Lynel place, one pair alone, each game at
      58 fps or more, the distance hand-over on as by default): check.py's owner-change line counts no enemy handed to
      a nearer player more than 3 times inside 60 s, and no finding that the control run (main before 06b38625) lacks.
      The `en: lod: ... held for another player's view` lines still come while the other Link is within 40 m. Expected
      beside it: the distance hand-over (coop_enemy.c handover) measures to the reported places already
      (coop_player_positions_ids), so this change does not touch its input. In the tester's Lynel play
      (build/sessions/20261122-083744) its 10 offers read places 6 to 40 m apart that the Lynel crossed: 7 to a Link
      nearer by more than the margins, and 3 under the struck rule to the striker's Link 24.0, 32.3 and 23.9 m off,
      farther than this game's at 15.2 m (this game's past HAND_FAR_M 15 m). So the churn there is the rules', not
      the places' [read in its logs].
    - **Its run, 2026-11-22** (build/run-place-lynel, this branch at a3a639b5, 59.9 fps in both games): FAIL on the
      churn alone, 9 changes, 8 by the distance hand-over, at most 5 inside 60 s. Nothing else new: its 5 differences
      held two seconds are once-a-second drawn-pose lines that every Lynel run before it had too (1 to 5). The LOD hold's
      lines came. Of the 8 offers, 5 were made while the offering game's own Link stood 5.5 to 14.8 m from the Lynel.
- **The distance hand-over in a fight both players stand in** (coop_enemy.c handover, HAND_BUDGET; enemy-sync.md
  section 7). An offer by distance or by a blow is made only while this game's Link is over 15 m from the enemy, out of
  the fight, and only to a Link nearer than it by the rule's margin (6 m, or 1.5 m for the striker). The struck rule had
  also offered to a striker farther off whenever this game's Link stood past 15 m. And an enemy whose owner changed 3
  times in the last 60 s is not offered by either rule until the oldest of those is 60 s old, unless this game's Link is
  over 35 m off. The stand's and the lifter's offers are unchanged.
  - **Pass condition for its run** (written before it): the survey's Lynel-handover, one pair alone, each game at 58 fps
    or more: check.py's owner-change line counts no enemy handed to a nearer player more than 3 times inside 60 s, with
    at least one change of owner in the run (else NOT JUDGED: the rule never had to choose), every offer line by
    distance or blow naming this game's Link over 15 m, and nothing the run above lacks: the Lynel's blows on a Link all
    while its owner had an attack armed, its copies' clip, command and arming lines no worse than above.
  - **Its run, 2026-11-22** (build/run-hand-lynel, db3283af; A at 57.9 fps, B at 58.0, so by the 58 fps rule not
    judged on timing): the churn passes, 5 changes, 4 by the hand-over, at most 3 inside 60 s (FAIL before at 5). Every
    offer named this game's Link over 15 m off (15.1 to 26.8 m), none to a farther Link. The Lynel's blows on a Link: 3,
    all while its owner had an attack armed; its copies held or jumped 0.2 and 1.1 % of their clip steps, command 99 %,
    arming 100 %. Two findings the run before lacked, both in Lynel runs before this change: the Lynel in place with
    RushAttackStart and RushAttackEnd running in A, its owner, 7.2 and 8.9 s after an owner change (gate-three and
    shapes-slope had the same, 11.2 and 27.3 s after one), and its copy in B with RequestGear or StickX off its owner's
    2 seconds running (gate-slots, shapes-slope and four flip runs had it). The budget never fired (no "kept from
    player" line): the pass is the 15 m gate's alone, at exactly 3 inside 60 s, on one run.
  - **After a review of that run** (no run since): the struck rule offers again to the striker wherever it stands within
    80 m once this game's Link is past 15 m, as edd71000 made it (an enemy turns on the player who strikes it from afar);
    the run's version had asked the striker to be 1.5 m nearer too, which dropped that, and that margin
    (TOTK_COOP_EN_HAND_TIE_M) is gone, the gate holding what it held (both Links in the fight). The budget counts offers
    to one game, made here or to this game, not changes of owner: a stand's offers go to every game and spend none of it,
    where a count of changes would have let menus keep an enemy on a player 15 to 35 m off for up to 60 s. Its run is
    owed: the pass condition above stands, and the budget is still untested; the tester's Lynel play, replayed against
    the gate alone, leaves 5 offers in about 80 s, so in such play the budget is what keeps the count.
  - **Its run, 2026-11-22: PASS** (build/run-hand2-lynel, cb95419f with main merged, one pair alone, 59.8 and 59.9 fps;
    build/run2-procs.txt sampled only this pair's two games): 4 owner changes, 3 by the hand-over, at most 3 inside
    60 s. Every offer named this game's Link past 15 m (16.2, 18.6, 29.6 m), and the budget held a fourth once ("kept
    from player 1 for 28 s: offered to one game 3 times in 60 s", this game's Link 15.2 m off, the other's 12.3 m). The
    Lynel's blows on a Link: 4, all while its owner had an attack armed; its copies held or jumped 0.0 and 0.9 %,
    command 99 and 100 %, arming 100 %. Its other findings are in Lynel runs before this change: the drawn-pose
    differences (5), one second with no animation update in both games at once (4800.9; flip-ease's Lynel had 1 and 2),
    and the audit's PlayerShockWave not shown about a stand-in (pose-pack's and survey-builder's Lynel audits had it).
    - Afterwards, Moriblin_Bone's unstreamed copy frames were 26 % in one run and 10.5 % in the next: the spread
      between runs is too wide to judge the change on two runs.
  - **The Molduga's churn, 2026-11-22** (survey-builder's build/pass-lyn/Sandworm in its worktree, 26640262 with main
    84a67712, 59.9 fps; check.py FAIL: 6 changes, 5 by the hand-over, at most 4 inside 60 s). Its leaps and swims carry
    it 20 to 50 m between two Links about 20 m apart. Two holes in the budget [read: both games' offer lines and
    check.py's change times]: the "player left the place" exception passed two offers at this game's Link 48.7 and
    35.2 m off (the second while the budget held, the other Link 26.1 m off), a Link that had not moved; and the
    budget, held once for 1 s, let the fifth go 60 s after its first's offer, while check.py times each change at its
    take, so it counted that one inside 60 s. The change: the exception needs this game's Link past HAND_M and the Link
    it goes to within HAND_FAR_M (with Links 20 m apart that cannot both hold), and the budget's window is
    HAND_BUDGET_S + HAND_TAKE_S, 65 s.
    - **Pass condition for its run** (written before it): the survey's Sandworm place with that run's settings
      (TOTK_COOP_EN_POSE_ALL, PREPUSH, MODELROOT, EASE, BB_UNIT, TAKE_RESUME, HO_EASE=1 and TOTK_COOP_EN_TEST_FLIP=place,7),
      one pair alone, each game at 58 fps or more: check.py's churn line holds no enemy handed to a nearer player more
      than 3 times inside 60 s, with at least one change by the hand-over (else NOT JUDGED); every offer made past the
      budget names the other Link within 15 m; and the Molduga's other findings no worse than that run's.
    - **Its run, 2026-11-22: the churn PASSES; the rest NOT JUDGED** (build/ho-sandworm, f14277af with main merged,
      one slot by the lead's tool, 58.8 fps in both games): 4 changes of owner, 2 by the hand-over, at most 1 inside
      60 s (4 before). Three offers by distance, each with this game's Link 18.7 to 25.8 m off and the other's 12.6 to
      17.0 m; one withdrawn untaken. The budget never had to hold (no "kept from player" line), so no offer went past
      it, and the new exception was not met. The run's other finding, a drawn-pose difference held 16 s (bones from
      bone 0 up to 7.97 m apart), is not compared: this build has no "place" flip (its TOTK_COOP_EN_TEST_FLIP=place,7
      read "off"), which survey-builder's run had, so the two runs ran different pose code. A Molduga run on a build
      with both is owed for that half.
  - Not yet read: why an enemy within 40 m of the reported place and within the six goes unchosen for 11 frames or
    more. It is the next read, through the pick's own decision per enemy.
- **The pick's decisions, per enemy** (build/flip-pick, logged once in 5 s with `TOTK_COOP_EN_TEST_POSE=1`).
  - No enemy within 40 m by the pick's own measure went unchosen; the budget never bound. Every unchosen enemy was
    beyond 40 m by its measure, or briefly not live.
  - So the record reads' "within 40 m and the budget, not streamed" came from the record's measure (the stand-in's
    weapon place) disagreeing with the pick's.
  - The pick ran on frame % 30, which skips a pick when the frame number steps over a multiple of 30. It now runs 30
    frames or more after the last.
  - Flipping its measure every 10 s (`pickplace`), the reported places against the actor fields: Moriblin_Bone 9.2 %
    unstreamed on, 5.5 % off; Lizalfos 12.9 % and 0.6 %.
    - The Lizalfos' unstreamed frames sat in one window a game, 90 to 100 s and 70 to 80 s: the pauses' hand-overs,
      both in "on" windows.
    - The two measures agree within 0 to 2.5 m but for one window at the start (2.8 to 4 km, before the first report).
    - So the flip there was the script's timing, not the measure, and the places stay. Flips from here on use a
      period that does not line up with the script (7 s).
  - **At once on a change of owner** (build/gate-pickonce): the pick also runs in the frame the enemies a game runs
    change, as at a pause's hand-over. It fired 78 times.
    - Unstreamed copy frames in the 8 s after a pause: Moriblin_Bone 4.2 % (4.5 % before), Lizalfos 3.4 % (9.3 %).
    - The rest of each run moved both ways (1.2 % against 8.8 %, and 16.9 % against 5.0 %). What that rest is, is not
      read.
- **The stale pose eased** (`TOTK_COOP_EN_POSE_EASE=1`, off by default; build/flip-ease, the ease flipped every 7 s,
  the owner's sends stopped for 1 s in every 5, `TOTK_COOP_EN_TEST_DROP=5`).
  - Bokoblin ran at 55.4 and 56.1 fps: not judged.
  - Lynel, 59.8 and 59.9 fps, against the pass condition:
    - in the gaps, frames over 0.15 m: copy in A 27 % eased against 43 % unstreamed, copy in B 56 % against 62 %:
      **pass**;
    - no pop: the probe bones' frame-to-frame step p99, eased against the stream alone: copy in A 0.517 against
      0.518 m, **pass**; copy in B 0.935 against 0.419 m, **fail**. Its own clips' step was 0.818 m, so the eased
      frames may carry their own clips' speed; not read;
    - outside the gaps, the stream alone with the ease on against streamed frames with it off: 2.1 % against 9.9 %,
      and 0.7 % against 2.6 %: **pass**.
  - **The pop, read by the ease's turns** (build/flip-ease, again in build/flip-ease2). The probe's bones are already
    taken from bone 0 in the actor's root frame, so the step is not the Lynel's travel.
    - At three of its four turns the step is like any frame's: leaving the stream, reaching the stream, reaching its
      own clip, medians 0.07 to 0.16 m.
    - At the fourth, leaving its own clip (the first eased frame after the copy drew its own clips alone), the median
      is 0.68 to 0.99 m, in 4 to 6 events per copy.
    - Easing the model matrix from the one the copy's own phase set, not from its actor's, did not change it
      (build/flip-ease2: 0.68 and 0.73 m). Its cause is not read.
    - Bokoblin ran at 57.5 fps in A: again not judged. Its own-clip exits were 0.06 to 0.38 m.
  - **Lizalfos' unstreamed frames outside the pauses** (build/gate-pickonce): most were one copy, the Ice Lizalfos in
    B, for about 25 s (session seconds 35960 to 35985), with no put for over 60 frames.
    - Its owner, A, chose and sent it every pick until 35972 (150 poses in 5 s), then dropped it beyond 40 m (40.2 to
      45.5 m).
    - B took poses all through, its count rising from 1,979 to 2,585, but none was put on that copy from 35960. Not
      read why.
    - A guess to check: the receive keeps a pose under its table entry's cell, the put looks under its actor's.
    - **Read** (build/rx-liz, rx-liz2: per copy, what the receive found each 5 s and the puts it got). The cells
      agree, and every copy that took poses was put on every frame: the Ice copy took 150 and got 300 puts in each
      5 s of its 23 s "gap".
    - The probe's frames since the put were stamped only by the streamed branch. A copy whose owner states its
      ragdoll is put by the ragdoll branch, by arrival, so it read as unstreamed. That branch stamps it now, marked.
    - With it counted, the Lizalfos' unstreamed copy frames were 240 of 8,638 (2.8 %), 67 % of them enemies outside
      the owner's own record.
    - The copy's ragdoll-branch puts matched the owner's stated ragdoll seconds; none outlasted them in that run.
  - **The ease's exit from its own clip, a reading** [inference, not measured]. A copy with a weight of 0 and no fresh
    pose takes the branch that puts its owner's looks and bone record over its own clip. Its first eased frame is on
    the streamed branch, which puts no looks, so the ease starts from its own clip without the looks it was drawn
    with a frame before. A Lynel's looks turn its head and upper body.
    - **Fixed so** (build/flip-ease3, the Lynel, 59.8 and 59.9 fps, ease flipped every 7 s, the sends stopped 1 s in
      every 5): while easing, the bones its owner's looks turn take their own side of the blend from those looks.
    - Leaving its own clip now steps a median 0.164 m (copy in B, 6 events; 0.73 m before) and 0.528 m (copy in A,
      2 events, too few). The other turns step 0.04 to 0.09 m.
    - Eased frames over 0.15 m: 17 % and 4 % (27 % and 56 % before).
- **The slope families' sensors** (research enemy/gaps R71). An actor with a FittingModelToSlope component (the
  Lynel, the Hinox, the Lizalfos) has its model phase call the trackers' twin, main+0x2a0e40, at 0x24944c. That twin aims
  the same sensors through main+0x24fee0, from 0x2a1040 and 0x2a10b0, which the probe did not take.
  - Taken too now (build/shapes-slope, the three on, one pair alone at 59.8 and 59.9 fps): every Lynel, Hinox and
    Lizalfos copy's sensors stood 0.0000 m from its drawn bones (p95 and max), over 791 to 3,768 frames each.
  - With the pre-push, every family's measured sensors follow the stream.
  - A held sword's own blow sensor follows the weapon actor's place, not a holder bone [read: R71].
  - **The held weapon on the hand** [read: R71, its last section].
    - A held weapon places itself in its own model phase: main+0x257310's ModelBind call (main+0x25cf88) reads the
      holder's hand bone final times the bind's local matrix.
    - So it follows the finals the stream writes, never the copy's own clip: the same frame if it runs after its
      holder, else one frame late.
    - **Measured by** (built, not run; `TOTK_COOP_EN_TEST_POSE=1`): a test hook on main+0x257310 for the held weapon
      of a streamed copy (`coop_eq_weapon`). It logs the bind (parent id, mode, bone and its name) and whether the
      weapon was placed before or after its holder's put that frame. It gives the weapon's place against the holder's
      bone final as drawn times the bind's local matrix, and the same for its blow sensor's target at main+0x24fee0.
    - **Pass:** at the Bokoblin and Lynel places, with the three on, one pair alone at 58 fps or more, a copy's held
      weapon and its blow sensor within 0.05 m of the holder's streamed hand times the bind, in the same frame.
    - **Run** (build/weapon-ease, Bokoblin at 58.2 and 59.2 fps, Lynel at 59.9 and 59.8; the ease flipped every 7 s and
      the sends stopped 1 s in every 5).
      - Every held sword is bound in mode 0 to its holder's 'Weapon_R' bone (25 on a Bokoblin, 51 on the Lynel).
      - Its place against the holder's hand times the bind: 0.000 m in every placement measured, thousands at the
        Bokoblins and hundreds at the Lynel. **Pass.**
      - Its blow sensor: 0.000 m at the Bokoblins, hundreds a window. **Pass.** The Lynel's sword sensor was not read
        on that path (none counted).
      - **The same frame: partly.** A weapon was never placed before its holder's put in a frame. Where its placement
        came in a frame with no put of its holder yet (40 to 60 % of windows' placements at the Bokoblins, 7 to 17 %
        at the Lynel), it followed the streamed hand one frame late.
  - **The ease, judged at both places** (the same run).
    - Leaving its own clip: Bokoblin medians 0.05 to 0.14 m by copy; Lynel 0.104 and 0.250 m over 3 events each.
    - In the gaps, eased frames over 0.15 m: Bokoblin 157 of 3,224 (4.9 %) against 862 of 6,034 unstreamed
      (14.3 %); Lynel 105 of 592 (17.7 %) against 486 of 553 (87.9 %).
    - The eased frames' step p99 against the stream alone's:
      - 13 of 17 Bokoblin copies no larger, 4 larger by more than 0.05 m;
      - Lynel 0.416 against 0.423 m, and 0.856 against 0.559 m.
- **The pose stream's packet, smaller** (designed 2026-11-22; `coop_enemy_pose.c` `pose_encode`, `pose_decode`; on by
  default, `TOTK_COOP_EN_POSE_PACK=0` the old one). The stream took 30 KB/s a Bokoblin, 45 a Lynel and 182 KB/s at the
  Bokoblin_Boss camp (build/gate-three), 12 bytes a bone.
  - **Only the wire changes.** The owner packs each pose as before. The send encodes it, and the copy decodes what it
    takes back into the same pose. The ring, the blend around T, the ragdoll's branch, the pre-push and the put are
    untouched.
  - **Rotation:** the smallest three components at B bits each, and the largest's index: 2 + 3B bits a bone, against
    48. B is 10 to 15, by the skeleton's reach from bone 0 as the owner drew it. It is chosen so that the step times the
    reach is about 2 mm, the translation's own 1/512 m step: a Bokoblin about 11, a Lynel about 12, the Molduga 14 to 15
    [arithmetic, not measured].
  - **Translation:** at 1/512 m as before, sent only for a bone whose translation is not its key pose's. Most bones only
    rotate. A rotation whose code is its key pose's is left out the same way.
  - **Key poses.** Every 6th pose (0.2 s) carries every bone and becomes the reference; so does the first pose of a
    stream, of a new skeleton, or after the format was off. It goes under its own latest-only keys. The slots are polled,
    and a copy's frame over 33 ms skips a pose with nothing lost, so "against the last one sent" would not be safe. Every
    other pose names its key; the copy keeps its two newest keys and refuses a pose whose key it does not hold, counted.
    A lost key costs at most the 5 poses until the next one, never a wrong pose.
  - **Exact as before:** the root's 56 bytes (the actor's place and turn, the model's matrix against it), the message's
    stamp, the scale list. The first u16 carries the bone count with a flag bit, so each pose is read by its own format,
    whatever the copy's flip window.
  - **Measured by:**
    - `TOTK_COOP_EN_TEST_FLIP=pack,7`, the new packet on and off by turns;
    - each 5 s pose line and each flip window, the KB/s sent and the KB/s the old format would have sent for the same
      poses;
    - the rebuild test's "sent" kind (`TOTK_COOP_EN_TEST_REBUILD=1`), the owner's drawn finals against finals built from
      the pose as the copy decodes it, which in on windows is the new wire;
    - `TOTK_COOP_EN_TEST_KEYDROP=<n>`, every n-th key not sent.
  - **Arithmetic** (the offline round trip, a 116-bone pose with 5 rotations and 3 translations changed against its
    key): a key 1,283 bytes at B 11 against 1,468, the pose after it 149. A moving enemy changes most rotations, so the
    real size between keys is about 61 + n x (2 + 3B) / 8 + the masks: a Bokoblin about 420 bytes, a Lynel about 650.
    Not measured.
  - **Pass condition.** One run of Bokoblin_Boss and Lynel (survey.ps1), one pair alone, both games at 58 fps or more,
    with `TOTK_COOP_EN_POSE_ALL`, `_PREPUSH`, `_MODELROOT`, `_EASE`, `TOTK_COOP_EN_TEST_POSE=1`,
    `TOTK_COOP_EN_TEST_REBUILD=1` and `TOTK_COOP_EN_TEST_FLIP=pack,7`. If Bokoblin_Boss runs under 58 fps, as in
    build/gate-three (56.9 and 55.9), the Bokoblin camp (six streamed) judges the drawn pose in its place.
    - **Bytes:** in the on windows, the KB/s sent is no more than 60 % of what the old format would have sent for the
      same poses, at both places. Its peak 5 s window is set against 182 KB/s (Bokoblin_Boss) and 45 KB/s (Lynel).
    - **The decoded pose:** the rebuild test's "sent" probe bones, p95 within 5 mm of the old format's in the same run's
      off windows.
    - **Drawn pose no worse** (check.py's flip split of the streamed frames): with it on, the share of frames over
      0.15 m no more than 2 percentage points above the off windows at the Bokoblin place, 10 above at the Lynel. Those
      margins are the spread seen in build/survey-flip-prepush with nothing drawn changed (0.9 and 10.8 points). The
      p95 no more than 0.02 m above.
    - **Decoding:** no pose not decoded. Poses refused for want of their key, under 1 % of the poses taken.
    - A second, short run at the Lynel with `TOTK_COOP_EN_TEST_KEYDROP=3`: after each dropped key, no more than 5 poses
      refused before the next one decodes (refused at most 5 x keys dropped), and none not decoded.
  - **First run** (2026-11-22, build/pack-flip, eb0fa2f2; the flip every 7 s).

    | Place | fps A / B | KB/s on (the old format for the same poses) | Peak 5 s window, on / off | Rebuild "sent" probe p95, on / off |
    |---|---|---|---|---|
    | Bokoblin_Boss | 56.7 / 57.9: drawn pose not judged | A 31.6 (80.4, 39 %), B 28.7 (70.0, 41 %) | 68.8 / 175.8, 65.1 / 172.2 | 5 / 7 mm, 7 / 7 mm |
    | Lynel | 59.8 / 59.7 | A 6.5 (17.6, 37 %), B 7.1 (19.3, 37 %) | 17.3 / 45.1, 17.5 / 45.0 | 10 / 9 mm, 10 / 9 mm |

    - **Bytes: pass** at both places. The keys' rotation bits came out at 11 for the Bokoblins, 13 for the
      Boss_Middle, and 12 and 13 for the Lynel. Between keys, 41 to 45 % of the rotations and 2 to 8 % of the
      translations differed from their key.
    - **The decoded pose: pass,** within 1 mm of the old format's at p95.
    - **Decoding: pass:** no pose refused, none not decoded. 719 to 873 keys were put in the ring as poses.
    - **Drawn pose at the Lynel** (check.py's flip split):
      - the copy in A: on 52 of 626 streamed frames over 0.15 m (8.3 %, p95 0.179 m), off 108 of 415 (26.0 %, p95
        0.375 m);
      - the copy in B: on 8 of 416 (1.9 %, p95 0.124 m), off 3 of 172 (1.7 %, p95 0.078 m).
      - The share over 0.15 m passes for both. The p95 bound (0.02 m) **fails for the copy in B**, on 172 off frames.
        The decoded pose is the old one's to 1 mm, so this is the spread between windows [inference].
    - **The Bokoblin camp** (build/pack-flip2): 55.2 / 55.3 fps with a second pair running, not judged. Bytes: 42 %
      of the old format, peak window 62 to 71 KB/s against 150 to 166.
    - **The key-drop run** (build/pack-keydrop, 59.9 / 59.9 fps): 1,068 and 1,015 poses refused for 89 and 81 keys
      dropped, about 12 a key against the bound of 5, and none not decoded. The receive decoded the slot's latest pose
      every frame, before its same-pose check, and a pose stays in the slot about two frames, so each refused pose was
      counted twice or more. Fixed: the same-pose check comes before the decode, and a pose refused is not tried again
      until a new key comes. Bytes with every third key lost: peak 14.9 to 15.0 KB/s.
  - **Second run** (2026-11-22, one pair alone).
    - **The Bokoblin camp, judged** (build/pack-flip3, 59.1 / 59.5 fps), in Bokoblin_Boss's place.
      - Bytes: on, A 34.8 KB/s against 83.4 as the old format, B 40.6 against 97.7 (42 %). Peak 5 s window 74.5 and
        75.6 KB/s on, 173.9 and 178.6 off. **Pass.**
      - The decoded pose: rebuild "sent" probe p95 7 mm on, 7 mm off. **Pass.**
      - Drawn pose, all 19 streamed copies: on, 357 of 9,143 frames over 0.15 m (3.9 %); off, 673 of 9,691 (6.9 %).
        **Pass.** The median copy's p95: 0.127 m on, 0.152 m off. By copy, 3 of 19 more than 0.02 m worse with it
        on, 8 more than 0.02 m better.
      - Decoding: 12 poses refused of 13,146 taken in A, all with no key dropped (the flip's turns), 0 in B; none not
        decoded. **Pass.**
    - **The key-drop run again** (build/pack-keydrop2, 59.9 / 59.9 fps): 504 refused for 85 keys dropped, 585 for 98,
      5.9 and 6.0 a key; none not decoded.
      - The one over 5 is the counter again. The pose told against the lost key is still in the slot when the next
        key comes, about 33 ms before the pose after that key. Keeping that key cleared the refused mark, so that pose
        was tried and counted a second time, once a key dropped.
      - Less that one, 4.9 and 5.0 a key: within the bound [inference: the count, not a run of the fix].
      - Fixed: a refused pose is tried again only when its own key comes. Not run since.
    - **A fault in that fix, found and fixed** (2026-11-22). The refused-mark reset was put between the key-kept
      test and its else, so the else ran for every key kept. Each key was kept, but its pose went into no ring and was
      counted as not decoded.
      - It went to main in 4480bc6a. Survey-builder's Molduga run on 050dc678: 257 keys kept, 0 in the ring, 257 "not
        decoded". build/fix-ragt and fix-hyst ran with it.
      - So their copies lost one streamed pose in six, in the flip's on and off windows alike. Their on and off
        comparisons stand; their shares may read a little high [inference]. The packet's judged runs were built before
        it: 1,122 keys in the ring, none not decoded in build/pack-flip3.
      - Fixed: braces around the key-kept branch.
      - Confirmed (build/keyring, the Lynel with `TOTK_COOP_EN_TEST_KEYDROP=3`, 59.5 / 59.5 fps): 154 of 155 and 186
        of 186 keys put in the ring, none not decoded. Refused 385 for 79 keys dropped and 460 for 92, 4.9 and 5.0 a
        key: **within the bound of 5.**
    - **The Molduga on the new packet** (survey-builder's run on 050dc678, its game logs; the drawn pose not judged
      here): peak 20.4 to 20.7 KB/s against 42.7 to 43.8 as the old format, about 48 %. 6 and 10 poses refused. It ran
      with the fault above.
    - **Not run on the new packet:** the Molduga, before that run. It takes the same encode; its reach should give it 14 or 15 bits
      [not measured].
  - **Verdict.** Every place judged passes on bytes, the decoded pose and decoding. The drawn pose passes on the share
    over 0.15 m. At the Lynel one copy's p95 bound fails (0.124 m on against 0.078 m off, over 172 off frames), while
    the rebuild test puts the decoded pose within 1 mm of the old one. Bytes for the camps: from 182 KB/s (gate-three)
    to a peak window of 65 to 76 KB/s. The Lynel: from 45 to 17.5.
- **The Lynel's streamed gaps in the tester's play, read from the records** (build/sessions/20261122-083744, 2026-11-22;
  no run). The streamed copies stood p95 0.197 m (in B, run by A) and 0.271 m (in A, run by B) off their owner, and
  041c9790 reached 1.44 m at the same command and clock.
  - **Not the stream's rate.** The owner's own unsent frames against the blend of the two sent poses around each: p95
    0.056 and 0.049 m, 0.8 and 1.0 % over 0.15 m; 041c9790 p95 0.11 m, max 0.19 m. The blend is linear in the probe's
    places, not per bone, so this is an estimate.
  - **041c9790's 1.44 m is the stream stopping.** From 1595.108 the copy in B held its newest pose: T past it by 49 to
    249 ms, its bones standing while its owner's rose 1.4 m. From 1595.342 no put came at all, and it drew its own clip,
    0.43 to 0.50 m off. A's pick dropped the Lynel then ("beyond 3, nearest 40.0 m"), as its flinch ended. The ease was
    off in that play.
  - **The copy in A's excess is the ragdoll's branch.** Its streamed frames by how they were put:
    - put by the ragdoll's branch in the Lynel's flinches (partial ragdoll, state 2): 413 frames, 41.6 % over 0.15 m,
      p95 0.330 m;
    - blended at T: 1,972 frames, 2.0 %, p95 0.089 m;
    - the newest held past 33 ms: 14 frames, 93 %.
    - The copy in B, the same split: blended 4.6 % (p95 0.141 m), ragdoll branch 4.8 %, held 88 % (p95 1.28 m).
    - The ragdoll's branch shows a copy's two newest poses by arrival, one interval late. The copy's root stands at its
      T, 70 to 80 ms behind, so in each flinch pose and root came from two owner moments.
- **Two fixes for those gaps** (2026-11-22; `coop_enemy_pose.c`, both on by default).
  - **A streamed copy blends at T in a ragdoll too** (`TOTK_COOP_EN_POSE_RAGT=0` turns it off). A copy that takes the
    stream (`pose_stream_in`) shows the two poses around its T whatever its owner's ragdoll state. A copy not streamed
    keeps the ragdoll's branch. The probe marks such frames with a negative span (-1 - span).
  - **The pick's range with a margin** (`TOTK_COOP_EN_POSE_PICKHYST=0` turns it off). An enemy is chosen within 40 m,
    and one streamed is dropped only past 45 m. `TOTK_COOP_EN_POSE_ALL_M=<m>` sets the choosing range for a test, with
    the drop range 5 m past it. With `TOTK_COOP_EN_TEST_POSE=1`, each choice and drop is logged with its distance and
    the session clock.
  - **Pass conditions**, at the Lynel place, one pair alone at 58 fps or more, with the stream's settings as above:
    - Ragdoll at T: one run with `TOTK_COOP_EN_TEST_FLIP=ragt,7`. The copy frames put in a stated ragdoll, judged
      against their owner at their lag:
      - on windows: over 0.15 m at most 5 %, the blended frames' own rate in the play (2.0 and 4.6 %);
      - off windows: the ragdoll's branch as before.
      - Not judged if the run has fewer than 100 such frames in each window.
    - The margin: one run with `TOTK_COOP_EN_POSE_ALL_M=8` and `TOTK_COOP_EN_TEST_FLIP=pickhyst,7`, so that the
      Links' moves in the fight cross the edge often. An enemy dropped and chosen again within 5 s:
      - on windows: none;
      - off windows: counted, as the case the margin is for.
      - Not judged if the off windows show none either.
  - **Runs** (2026-11-22, one pair alone, 59.9 / 59.9 fps both).
    - **Ragdoll at T: not judged** (build/fix-ragt).
      - The fix ran: 139 copy frames in the on windows were put at T in a stated ragdoll (the probe's negative span),
        and none by the ragdoll's branch. 125 went by that branch in the off windows.
      - None of the 139 can be judged: in all of them the owner, A, did not draw the Lynel (view 1, outside its
        cameras), and the probe compares only frames drawn in both games.
      - The off windows' ragdoll-branch frames drawn in both: 89 (11.2 % over 0.15 m). Under the 100 the condition asks.
      - **A question this raises:** what the owner streams while it does not draw the enemy. The probe's rule says a
        skeleton a game does not draw is not posed; if the owner's records then stood, its copy would draw a standing
        pose.
      - **Answered from the records** (build/fix-ragt, fix-hyst, pack-flip, pack-flip3; no new run): they do not
        stand.
        - A streamed copy draws the records its owner sends. Its probe bones' step from one frame to the next, by the
          owner's view class at the copy's lag: Lynel p50 70 to 102 mm a frame with the owner at view 1, against 83 to
          100 mm at view 3, and no frame standing (under 0.5 mm) at view 1. The camp's copies are the same: p50 17 to
          89 mm at view 1.
        - The owner's own probe bones move at view 1 as at view 3: p50 70 to 93 mm.
        - The copy against its owner at view 1, at the same lag: Lynel 3.5 to 30 % over 0.15 m, against 15 to 25 % at
          view 3 in the same runs, and the camp's copies 0 to 6 % against 5 to 15 %. So at these distances (2 to 20 m)
          the owner evaluates an enemy it does not draw, and its bones there are its pose.
        - The early repro's frozen bones (a copy asleep, 11 m off) were a far, unrendered skeleton. Whether one past the
          animation's LOD distance stands is not read.
      - **Judged again with the owner's view-1 frames** (the same records): the copy in B, put at T in a ragdoll in
        the on windows, 138 frames, 8 over 0.15 m (5.8 %), p95 0.157 m. By the ragdoll's branch in the off windows,
        125 frames, 13 over (10.4 %), p95 0.235 m. Blended frames: 3.5 % on, 4.3 % off.
        - **Fails the 5 % bound by 0.8 points,** with half the old branch's share. The 5 % was the blended frames'
          share in the play; in this run they read 2.0 to 4.3 %.
      - **check.py judges a streamed copy against its owner at view 1 too** (2026-11-22). The report splits those
        frames out: "streamed, by the owner's view". A copy not streamed is still judged against view 3 only. Re-judged
        records, the drawn-pose FAIL list against before:
        - build/fix-ragt: the Lynel copy run by B no longer fails (p95 0.162 m over 660 frames, now 0.110 m over
          1,945). At view 1, 30 of 1,285 frames are over 0.15 m; at view 3, 39 of 659.
        - build/pack-flip3: a new FAIL, the Moblin pb52e6756db02289c run by B, p95 0.311 m over 455 frames, every one
          at view 1. The owner's bones move there (p50 157 mm a frame, none standing). The copy is as far off as the
          other copy, run by A, at view 3 (22 % and 25.5 % over 0.15 m). So this is the Moblin's own gap, hidden before,
          not a view-1 artifact.
        - build/fix-hyst, pack-flip and pack-keydrop2: the same FAILs. Each copy's judged frames went up by 40 to 160 %.
      - **The Moblin's FAIL is mostly the checker's pairing** (build/pack-flip3, the copy in A of pb52e6756db02289c;
        read from the records, 2026-11-22).
        - check.py pairs a copy frame with the owner's nearest frame at a lag it fits to the root once a second, in
          whole frames (17 ms steps). The Moblin's probe bones move p50 157 mm a frame, so one frame of mispairing is
          about 0.16 m.
        - The same copy frames against the owner's pose blended continuously at a 75 ms lag: 6.0 % over 0.15 m, p95
          0.158 m. At 60 or 90 ms: 42 and 47 %. At the best moment within 34 ms of the lag: 2.3 %, p95 0.096 m, and
          that moment's offset is p50 0 ms.
        - check.py read p95 0.311 m. The copy in B: 3.3 %, p95 0.109 m at the lag; 1.5 % and 0.063 m at its best. A
          Bokoblin copy, for scale: 1.4 % and 0.068 m, at its best 0.020 m.
        - So the stream draws the Moblin's pose within about 0.1 m at the moment it shows. The checker's frame-quantized
          pairing adds the rest.
      - **The fix, in the checker: pair a streamed copy frame at the moment its root shows.** Two probe values are
        added, each in ms before the frame line's own time (-1 none):
        - T, the owner's moment the copy's root shows (`pose_T`, set by coop_enemy_copy.c);
        - the moment of the pose it drew: the two poses' stamps blended by the put's share; the newest pose's own stamp
          when T is past it.
        check.py compares such a frame with the owner's probe bones blended between the owner's two frames around T,
        instead of the nearest frame at the fitted lag. It also reports, per copy, the drawn moment against T (a stale
        pose shows there), and the old pairing's numbers beside the new.
        - **Pass condition:** one run of the Bokoblin camp (with its Moblin), one pair alone at 58 fps or more, the
          stream's settings as before:
          - T's lag (the first value) within one frame (17 ms) of check.py's fitted lag at p50, for every streamed copy;
          - every streamed copy's p95 under the new pairing no more than 0.01 m above the old pairing's;
          - the Moblin's verdict as the new pairing gives it. If it still fails 0.15 m, the cause is in the stream, and
            that is read next.
      - **What the stream costs in frame time** (2026-11-22; survey-builder's gate batch ran the Bokoblin camp at 51.9 and
        52.9 fps with the stream's settings). `TOTK_COOP_EN_TEST_FLIP=poseall,<s>` turns the whole stream
        (`TOTK_COOP_EN_POSE_ALL`) on and off by turns.
        - Each flip window's line gives this game's frames in it: their mean time, the fps, and the count over 33 ms.
        - It also gives the stream's own work, in ms of thread time a frame, by part: the pick, the pack and encode,
          the send, the receive and decode, the put (the push's own work included where we push), and the drawn-pose
          probe (test only).
        - **The run:** the Bokoblin camp, one pair alone with no build running, `-Perf`, the stream's settings,
          `TOTK_COOP_EN_TEST_POSE=1`, the flip every 7 s. Its on windows also judge the pairing at T above.
        - **The question it answers:** does the stream cost real time? It does if the on windows' mean frame time is
          1 ms or more above the off windows' in either game, or if the on windows fall under 58 fps while the off
          windows hold 58. If it does, the parts' thread time says where, and that part is fixed next. If it doesn't,
          the 51.9 fps is somewhere else: the probe's own share, the hold's full calcs, or the load from the other
          slot.
        - **The run** (build/frametime, 2026-11-22 12:30, the Bokoblin camp; another pair held the second slot for most
          of it). **The stream does not cost real time.**
          - The on windows against the off ones (nine pairs after the first): mean frame time 18.44 ms against 18.28 in
            A, 18.40 against 18.34 in B, 0.16 and 0.06 ms apart.
          - The stream's own thread time a frame, at most: pack and encode 0.37 ms, put 0.14, receive and decode 0.04,
            pick and send under 0.01. The probe (test only) costs 0.10 to 0.11 ms in both windows.
          - The slow frames: 46 to 54 fps from 15449 to 15505 s (the fight), in on and off windows alike, and 58 to 60
            fps outside it. So the camp's 51.9 fps comes from the fight in both games, or the other pair, not the
            stream. The hold's full calcs are the next suspect; they are not measured here.
        - **The pairing at T, judged in the same run's on windows** (every streamed copy, the same frames by both
          pairings):
          - T's lag against the fitted lag: p50 -7 to +7 ms for every copy. **Pass** (within 17 ms).
          - p95 by the new pairing, then the old: 0.012 to 0.099 m, against 0.053 to 0.389 m. Every copy lower.
            **Pass.**
          - The Moblin: 0.061 m (7 of 408 frames over 0.15 m), against 0.324 m (63); and 0.044 m (27 of 1,688), against
            0.125 m (60). **It passes** by the new pairing.
          - Stale poses stay visible: the drawn pose's moment against T was p50 0 ms, and 0 to 17 frames per copy were
            over 33 ms stale.
          - The copies' whole-run drawn-pose lines still mix in the off windows, where the stream was off.
      - **The pick by bytes, not a count of six** (2026-11-22; survey-builder's gate batch 1: in camps of 10 to 19,
        the copies past the six picked drew their own clips, the Boss_Middle 84 frames at p95 1.59 m, a Guard_Middle
        2.09 m for 16 s).
        - **The design.** The pick still takes the enemies within 40 m of another player, nearest first. It now
          stops when their estimated bytes would pass a budget, `TOTK_COOP_EN_POSE_ALL_KBS` (default 180 KB/s, the
          old format's peak with six at the Bokoblin_Boss camp in build/gate-three). The cap on the count rises to
          `TOTK_COOP_EN_POSE_ALL_N` 32. An enemy's estimate is its own recent bytes a pose (the wire and the headers, a
          running average), times 30; an enemy not yet sent counts 500 bytes a pose. The game's pose slots go from 32
          to 64, so a camp both games stream still finds one.
        - **Measured by** `TOTK_COOP_EN_TEST_FLIP=budget,7`: on, the budget; off, six as before. Each flip window's
          line also gives this game's KB/s of poses sent. check.py splits the unstreamed copy frames by window.
        - **Pass condition,** at the Bokoblin_Boss camp, the stream's settings, `TOTK_COOP_EN_TEST_POSE=1`:
          - unstreamed copy frames: the on windows' share at most half the off windows';
          - KB/s: the peak 5 s line at most 189 (the budget plus 5 %);
          - frame time: the on windows' mean within 1 ms of the off windows' in both games;
          - drawn pose: the streamed frames over 0.15 m in the on windows no more than 2 points above the off windows'.
          - The camp ran 56.7 and 57.9 fps in build/pack-flip. If it runs under 58 again, the drawn pose is not judged,
            and the bytes, the unstreamed share and the frame time are still read.
        - **The run: not judged** (build/budget, 2026-11-22 12:37, 52.0 / 53.5 fps, survey-builder's pair in the other
          slot throughout).
          - No copy frame was unstreamed in either window: 0 of 6,268 on, 0 of 7,048 off.
          - In this fight never more than 8 enemies stood within 40 m of the other player at a pick, mostly 4 to 6. The
            estimate peaked at 95 KB/s, so the budget never bound.
          - The gate batch's case, more than six in range, did not come.
          - Read all the same: peak 5 s line 155.4 KB/s (A) and 117.0 (B), under 189. Frame time 0.46 and 0.6 ms
            above the off windows on average, with the fight's dips in both.
          - The budget stays on by default. The camp the tester plays tonight is where more than six come in range.
      - **The pick's range: 100 m in, 110 m out** (2026-11-22; survey-builder's Lynel run on 26640262 had 248 unstreamed copy
  frames at p95 0.92 m, A's Link 54 m from the Lynel, past the 40 and 45 m and in plain sight).
  - **The change.** The pick takes the enemies within 100 m of another player, drops one streamed past 110 m, nearest
    first, and the byte budget (180 KB/s) still caps what is sent. The owner's LOD hold keeps its 40 and 45 m. So past
    45 m a streamed pose may come from an owner its camera thins: still its owner's motion, not the copy's own clip.
    `TOTK_COOP_EN_TEST_FLIP=range,<s>` flips it against the old 40 and 45 m.
  - **Pass condition**, at the Lynel place and the Bokoblin camp, the stream's settings, `TOTK_COOP_EN_TEST_POSE=1`:
    - unstreamed copy frames, on windows, at most the off windows', and fewer wherever an enemy stands 45 to 110 m off;
    - KB/s: the peak 5 s line at most 189;
    - frame time: the on windows' mean within 1 ms of the off windows' in both games;
    - streamed frames over 0.15 m, on windows, no more than 2 points above the off windows'. Not judged under 58 fps.
  - **Result** (2026-11-22): **passed at the Lynel; the camp not judged** (it ran at 52 fps beside another pair).
    - The Lynel (build/range-lynel, 58.8 to 59.0 fps, alone):
      - frame time on against off: A 17.01 against 16.97 ms, B 16.96 against 16.94;
      - pose bytes at most 24.1 KB/s;
      - unstreamed copy frames 0 on against 0 and 1 off;
      - streamed frames over 0.15 m 0 and 0 on against 1 and 5 off.
      - B streamed a Bokoblin_Guard_Junior 67 m off in the on windows only.
      - Its one FAIL, the Lynel copy's RequestGear or StickX off for 2 s, is the state's, not the stream's.
    - The Bokoblin camp (build/range-bok): 51.4 to 52.4 fps, as survey-builder's pair held the other slot from 14:23 to
      past the end. It points the same way:
      - unstreamed copy frames 214 on against 762 off;
      - the peak 177.1 KB/s;
      - frame time 0.2 ms lower in the on windows in both games;
      - streamed frames over 0.15 m 29 on against 47 off.
    - check.py's unstreamed count has no distance cut: every probed copy frame of each window, the 45 to 110 m band
      included.
- **What the owner's LOD hold costs in frame time** (2026-11-22). `TOTK_COOP_EN_TEST_FLIP=hold,<s>` turns the hold
        (coop_enemy_copy.c `lod_hold`) on and off by turns. With it off, the game thins enemies its own camera does not
        need, and the owner's clip drive still steps a thinned clip. The flip windows' lines give the frame times.
        - **The run:** the Bokoblin camp, the stream's settings, `TOTK_COOP_EN_TEST_POSE=1`, the flip every 7 s, one pair
          alone (the report says if the other slot ran).
        - **The question:** does the hold cost real time? It does if the on windows' mean is 1 ms or more above the off
          windows' in the fight's stretch, in either game. If it does, read whether the hold can keep only what the
          stream and the copies need (the model phase and the AI) rather than the whole calc.
        - **The run** (build/holdflip, 2026-11-22 12:43, 56.3 / 56.9 fps; survey-builder's pair ran in the other slot
          throughout). **The hold does not cost real time.**
          - The fight's windows, on against off: A 19.17 ms against 18.77 (+0.40), B 18.80 against 18.24 (+0.56). The
            largest single pair was +1.6 ms.
          - The off windows, no hold, also ran 18 to 20 ms in the fight. So the fight's slow frames are the game's own
            fight, with the other pair's load. No narrower hold is needed for frame time.
          - 10 enemies were held in each game at the camp.
          - **The owners' own clips, on and off the hold:** held steps 0.7 % of 26,937 with the hold on, 4.7 % of
            25,821 off; jumps 0.1 and 0.0 %. Every one of the 20 owner enemies held more often with the hold off. So the
            hold does keep owners' clips even, its purpose.
      - **The Lizalfos_Middle whose owner's clip held or jumped in 19 % of its steps** (survey-builder's
        build/gate2/Lizalfos, p6bcefb771e62ef3c run by A; read from its records, no run). It is not cause C:
        - 18 of its 115 s are QuickSearch standing for 18 s from 16269.8, when A's element sync logs it frozen
          ("condition 0 -> 8"). A frozen enemy's clip stands: the game's own freeze.
        - The rest are 16177.6 to 16180.6 and 16238 to 16240 (SmashDamage, DownWait, DownRecover), where A ran no
          AS_update for it, with 60 calc entries a second, none of them reading the 0xc4 pause mask and none in the
          reduced body.
        - In those same seconds every enemy in A held its clip, the ones A runs and its copies alike (four of four,
          31 to 52 held steps of about 60 a second), while A's world clock ran on. B's clips ran.
        - So it is a stop of every enemy's animation in game A alone. It is A's own scripted pauses: tools/coop/
          survey_a.txt opens the inventory for 2.5 s at A's world 32 s and 90 s, A's world stands, and A offers B
          what it runs. A's world clock read 31.72 s at 16177 and about 90 s at 16238.5, the two stretches.
          - The "s" rows' world value went on rising through them, 1 s a second, so the checker did not see the pause
            there [inference: which clock that value is, not read].
        - **What is left:** check.py's owner clip check (`clip_uneven` on the owner's rows) counts the owner's own
          game's pause and a frozen enemy as an uneven clip. Leaving out an owner's frames while its game stands, and
          while it is frozen (the element condition 8), would leave this Lizalfos at none. Not done.
      - **The budget overshot at the Bokoblin camp** (the same run): 10 enemies streamed, and the 5 s lines reached
        187.7, 195.0 and 197.7 KB/s against 180. The estimate was each enemy's bytes a pose times 30, refreshed twice a
        second, and a ragdoll's poses, sent whatever the pick, were not charged.
        - **Fixed:** each enemy is charged the larger of that estimate and what it sent since the last pick, a second's
          worth. The enemies sent though not picked (ragdolls, the Molduga) are charged first.
        - **Pass condition:** at the Bokoblin camp with `TOTK_COOP_EN_TEST_FLIP=budget,7`:
          - the on windows' peak 5 s KB/s at most 189;
          - the unstreamed copy frames in the on windows at most half the off windows' (six there);
          - the frame time within 1 ms.
        - **The run** (build/budget2, 2026-11-22 12:49, 49.8 / 50.2 fps, moblin-builder's pair in the other slot: under
          58, so the drawn pose is read, not judged).
          - Unstreamed copy frames: 57 of 5,755 on (1.0 %), 348 of 4,222 off (8.2 %). **Pass.**
          - Peak 5 s lines 175.8 (A) and 177.6 KB/s (B), up to 10 enemies chosen. **Pass.**
          - Frame time, on against off: +0.5 ms (A) and +0.6 ms (B). **Pass.**
          - Streamed frames over 0.15 m: 29 of 5,698 on (0.5 %), 39 of 3,874 off (1.0 %).
      - **check.py leaves an owner's frozen frames out of its clip check** (2026-11-22). Each game's log gives when an
        enemy it runs was frozen by an element (coop_elem.c's condition lines, bit 8). Those frames are left out of the
        owner's clip check, by the enemy's name, since the line names no id. The report counts what it left out: the
        owner's frames in its own game's stands (already left out before) and those frozen.
        - Re-judged build/gate2/Lizalfos: the Lizalfos_Middle run by A goes from 18.9 % to 0.3 % with 1,029 frozen frames
          left out, and its FAIL goes. Nothing else in that record changed.
      - **The far case: an enemy streamed far from its owner's own camera** (2026-11-22; read, and the records, no run).
        - **Read** (research enemy/gaps R51 1.4 and 1.5, R47 1.2). The LOD manager sets an enemy's skip bit by its
          own game's cameras:
          - its view class: outside every camera, or occluded;
          - its area class: by distance, from AreaNearDistance;
          - a forced one-in-N interval.
          Our hold (coop_enemy_copy.c `lod_hold`, a bit of LOD+0x90) takes the enemy out of that pass, so the skip bit
          and the pass's cloth, draw and push-job skips are cleared, at any distance and view. The hold is set within
          40 m of another player's stand-in and let go past 45 m, the stream's own bands. So a streamed enemy is held,
          however far it stands from its owner's camera.
        - **Two gaps.**
          - The hold measures from the stand-ins' actor fields (`clip_links`), while the pick measures from the players'
            reported places. In build/flip-pick the two stood 2.8 to 4 km apart in a window at the start, before the
            first report, and within 0 to 2.5 m after it. In such a window a streamed enemy can be unheld and thinned.
          - Nothing outside the LOD manager that might skip a skeleton by camera distance is read (GameLODParam's
            `EnableSystemCullingMgr` is a name only).
        - **The records.** No streamed frame in any record has the owner's own Link past 45 m from the enemy; the
          tester's Lynel play reaches 42 m. With the owner's Link 20 to 45 m off, 2 and 27 % of the copy's frames
          stood (a step under 0.5 mm), and the owner moved in 1 of 33 and 40 of 134 of them. Every one of those 41
          held a stale pose after the stream stopped (span 0, T 25 to 124 ms past the newest: the 6917315e and
          041c9790 stretches, the pick's drop) or was put by the ragdoll's branch. Both are the causes fixed above. None
          was a fresh pose standing.
        - **The run that would show it** (not run): the Lynel place with `TOTK_COOP_EN_HANDOVER=0`, A's Link put 80 to
          150 m off the Lynel and B's within 20 m, so A runs it and streams it while it stands far past A's camera
          distance bands. With `TOTK_COOP_EN_TEST_SKIP=m` (no hold) in one run and the hold in another.
          - The measure: the copy's probe step against its owner's, the share standing while the owner's clip clock
            moves, and the owner's slot-0 clock steps (R47's thinning: one step in 3 to 7).
          - Pass with the hold: the owner's clock steps every frame, and the copy stands in no frame its owner moves.
          - Needs a put for A beyond the place's 8 m layout (survey_places.ps1).
    - **The margin: fails as written** (build/fix-hyst, the range set to 8 m and the drop range 13 m).
      - On windows: 6 drops, 3 of them chosen again within 5 s.
      - Off windows: 10 drops, 10 chosen again within 5 s.
      - The drops in the on windows came at 13.9, 13.9, 13.9 and 16.7 m. Two more, at 12.3 and 12.6 m, came below the
        drop range, near take-overs [guess: the enemy changed owner].
      - In the off windows, three drops came within 2 m of the 8 m edge (8.6, 8.8, 9.7 m), and none did in the on
        windows.
      - At 8 m, the fight itself carries the Lynel 2 to 17 m from the other Link in a few seconds. So "chosen again
        within 5 s" counts real moves as well as edge churn, and the test cannot tell the two apart.
      - Judged at the real 40 and 45 m it needs a place where an enemy crosses 40 m, which no survey place has. The
        tester's play is the place.
- **The Molduga's 1.0 m on half its frames: the ease's step** (2026-11-22; survey-builder's gate batch 5, build/gate5,
  drawn pose p95 1.02 m against 0.07 to 0.15 m on 35e922aa this morning).
  - Frames drawn near one pose were right (p50 0.010 m), frames blended between two 1.0 m off. In the same frames the
    probe's ease share read 0.88 and 1.00 by turns (1,205 and 1,200 frames). This morning's clean run had the ease off
    (-1 in every frame).
  - **The cause** (coop_enemy_pose.c, en_pose_phase, the ease's step): when the share stood at 1 and its target was 1,
    the step took the decrement branch, so it went 1, 0.875, 1, 0.875 frame by frame. Every streamed copy with the ease
    on drew 12 % of its own clip every other frame. A Molduga's own sand offset stands metres from its owner's, so its
    12 % was 1.0 m.
  - Ruled out by flips: the state wire (survey-builder's build/mold-stflip, the same fault on and off) and the pose
    packet (build/mold-pack, the same fault with the old format).
  - Fixed: the share holds where it stands once it reaches its target.
  - The ease's earlier judgements carry the same 12 % mix in half their streamed frames; small for enemies near their
    own clip, as most are.
  - **Pass condition:** the Sandworm, one pair, the stream's settings with the ease on: the ease share 1.00 in the
    streamed frames that are not easing, and the drawn pose at T p95 under 0.15 m, as this morning's.
  - **The run** (build/mold-ease, 2026-11-22 13:40, 59.8 / 59.8 fps): the share 1.00 in 3,515 and 1,791 streamed frames,
    the rest easing. Drawn pose at T p95 0.036 and 0.035 m; the frames blended between two poses p95 0.058 and 0.042 m,
    1 % over 0.15 m. **Pass.**
- **Every reliable message, audited** (2026-11-22; net-builder found the reliable stream, 64 in flight, saturated at the
  Bokoblin_Boss camp over a 100 ± 20 ms, 1 % link, by enemy messages sent every frame). Read from the code; the rates
  from net-builder's "en: reliable:" lines (build/lan-arms/Bokoblin_Boss, its branch claude/net-sim-6c0199).
  - **What is reliable** (coop_ctr.c, COOP_CTR_RELIABLE: acknowledged, sent again, in order, the window of 64):
    - **The enemy queue** (`en_send`, `en_send_all`, coop_enemy.c). At the camp, by type, a second:
      - ENM_ACT (66): 34 to 293, nearly all of it. Every frame of an action's repeats. **net-builder is moving it to
        latest-only** (96c7b83e).
      - ENM_ARM (61): 0 there, already latest-only on net-builder's branch (8952956d, node arms stated with their
        stamps).
      - The rest, 0 to 14 a second, all on events: PLAY (63, a clip or gear name learned), ATTN (87), DECL (62), CLAIM
        (72), HIT (65), OFFER (75), PROJ (80), SHS (64). Also CLAIM, OUTCOME, DEATH, DEATH_END, TOMBS, REST, NEED, LIFT,
        UNSYNCED, SYNC_END, MOON, SWEEP, FX, PICK, EQUIP, BLOW, SWARM, which were under 1 a second there. None repeats a
        frame.
    - **The entity sync** (coop_ent_own.c, coop_ent_rec.c): ENT_ISLAND (a statement, on the bulk channel, sent only
      when its island is owed: a change of its digest, an attach or a build, not motion); ENT_TAKE, GRANT, REFUSE,
      REQ_ANS, REQ, NEED, DEATH, OFFER_ALL, INDEX_END, BOND_REQ, BOND_ACK and BOND_NAK, all on events. Not counted in
      any line: nothing found that repeats a frame.
  - **Latest-only** (coop_ctr.c slots, the newest kept): ENM_STATE, ENM_POSE, ENM_INDEX, ENM_MOUNT (horses), ENT_INDEX,
    and the element sync's ELM_ASK and ELM_STRIKE (each five times over a second) and ELM_LINK (every third frame).
  - **The net layer** (coop_net.c, no acknowledgement and no resend, outside the reliable stream):
    - the player state NetState and its pose: latest, every tick;
    - OBJS, the world objects (coop_players.c): queued, each packet once;
    - HIT, a queue of single datagrams: the gamedata (sent again on its own schedule), the ground (every 100 ms), the
      notices (every 0.4 s), and **the spawn sync's SPAWN and SPAWN_GONE, each sent once** (coop_spawn_sync.c
      `spawn_send`, the gone pass).
  - **So:** only ENM_ACT and ENM_ARM repeated every frame on the reliable stream, and both are net-builder's. Nothing
    else needs to move to latest-only.
  - **The other risk on a lossy link** is the other way round: the spawn sync sends a run-time enemy's SPAWN and its
    SPAWN_GONE once, unacknowledged, so 1 % of them are lost.
    - A lost SPAWN is covered in part: the enemy sync's remake pass makes the enemy again near this game's Link, from
      its owner's state.
    - A lost SPAWN_GONE leaves this game's one in place.
    - Sending GONE three times over a second is safe as read: the receiver deletes only an actor still under that key
      and clears it.
    - A repeated SPAWN needs a read of spawn_make's in-flight guard (its `made[]` list) before it is safe against a
      second create. Not done.
    - **Fixed so** (2026-11-22, the lead's call: an acknowledged path): SPAWN and SPAWN_GONE stay on the HIT channel,
      but each is answered with SPAWN_ACK (its kind in `.to`), and the sender keeps it (`sp_out`) and sends it again
      0.25, 0.5, 1 and 2 s after, until every other player here has answered. 4 s after the first send it is let go,
      logged.
      - A repeat is safe: spawn_make makes nothing for a key it holds alive or is making (`made[]` state 1, or an actor
        not going away), and a GONE deletes only an actor still under its key.
      - A game without the answer ignores SPAWN_ACK (an unknown kind on the channel).
    - **Pass condition:** the Golem place (its Talus makes its arms at run time), one pair, `-Net 100,20,10` (10 %
      loss):
      - no SPAWN or SPAWN_GONE let go unanswered;
      - some sent again, the loss at work;
      - no key made twice in either game ("made here" once a key).
    - **Result** (2026-11-22, build/spawn-ack3): passed, on a forced loss rather than the simulated link's.
      - The `-Net 100,20,10` run (build/spawn-ack): B sent 2 SPAWN and 2 SPAWN_GONE (the Talus's arms), all 4
        answered, none lost, so nothing was sent again (8 datagrams all through at 10 % loss: about 0.43). The test link
        did drop the HIT queue's other datagrams, 1 or 2 in 10 s. spawn-ack3 ran with no test link: the test hook `TOTK_COOP_TEST_SPAWNDROP=2` leaves out the first send of every second packet; with
        it, four Bokoblin_Junior spawned in each game at 40 s (`TOTK_COOP_TEST_SPAWN`).
      - Each game's left-out first send (A's 6fb979b0, B's 70811371) was sent again and answered: A sent 3, 1 again,
        3 answers; B 2, 1 again, 2 answers; none let go in either.
      - No key made twice in either game. The other game had made each left-out key through the enemy sync's remake
        before the repeat came, and the repeat made nothing (`made[]`).
      - The let-go then came on the tick after the fifth send, before its answer could come; it waits until 4 s from the
        first send now. No packet in the run reached it, so the run's figures stand.
      - Not covered: a lost SPAWN_GONE (spawn-ack's two GONE went through the first time), and a lost answer.
    - **A SPAWN and a GONE of one key** (the lead's review, fixed in main's sp_send: sending one drops the other's
      resends, so a late SPAWN no longer remakes an enemy already gone, nor a late GONE deletes its key's new copy).
      - The check: `TOTK_COOP_TEST_SPAWN_DELETE=<s>` (new) has the maker delete each enemy it made at run time s seconds
        after making it, without its dying, so its GONE follows the SPAWN at once. A kill would not do: a death goes
        by the enemy sync, with no GONE.
      - **Pass condition:** the Golem place, four Bokoblin_Junior spawned at 40 s, `TOTK_COOP_TEST_SPAWNDROP=1` (every
        first send left out, so the SPAWN's resends are still due when the GONE goes) and `_SPAWN_DELETE=0.1`:
        - in each game, no copy of a deleted key made after the maker's delete line, or one made then deleted by
          the GONE;
        - none let go unanswered.
      - **Result** (build/spawn-del, 2026-11-22 15:22, on main with the fix): **the spawn sync's part passes**; the
        condition as written does not, for the enemy sync's re-make.
        - No enemy was made from a SPAWN after its GONE: the 3 SPAWNs' first sends were left out and their resends
          dropped when the GONE went (each game: 6 sent, 3 sent again, 3 answers, the GONEs', none let go).
        - Every copy of a deleted key made after its delete came by the enemy sync's re-make ("made again for the
          enemy sync"), not a SPAWN. With both Links beside it, the re-make made it again from its entry, the GONE
          deleted that, and it was made again later. That is the re-make's own cover for a lost SPAWN (above);
          in play an enemy made at run time goes away without dying only when unloaded, far from its maker.
        - The hook deleted each enemy at once, not 0.1 s on: the tick's first stamp read the make as in the future
          (fixed since; the run's figures stand, the GONE following the SPAWN even sooner).
- **The Golem_Fort place's 38.6 / 43.2 fps** (survey-builder's gate batch 4, build/gate4 on 844a0989): not the place.
  - Its run went from 13:08 to 13:11 (its log's last write, 183 s). Its "coop: perf" lines read 361 to 411 frames each
    10 s (24 to 28 ms a frame) from the first one on, as slow standing as fighting. My Horablin run (build/horab) held
    the other slot from 13:08:25 to 13:11:22, so two pairs ran.
  - The same place with the stream flipped on and off (build/fort-poseall, 2026-11-22 13:20, `-Perf`): 59.3 / 59.7 fps,
    GPU 4.7 to 4.9 ms a frame, the on windows 16.66 to 17.93 ms and the off 16.64 to 17.18. The stream's own work was
    at most 0.25 ms of thread time a frame. Survey-builder's pair ran in the other slot for part of it.
  - So the fort runs at 59 fps with the stream, its cost under a millisecond. The hold flip and a solo baseline were not
    run: there is no slowdown left to explain.
- **The hold's and the pick's margin across a change of owner** (2026-11-22; survey-builder's build/gate3/Horablin,
  read from its records).
  - **The case.** A Bokoblin_Guard_Middle stood for 11 s after B took it over, at 16809. In B: "AS_update runs 0" of
    51 to 61 calc entries a second, all through the 0xc4 pause mask; no "lod:" line for its actor at all; view 1. It
    stood 38 to 39 m from B's own Link and 42.8 to 43.7 m from A's stand-in. A had it as a copy at 43.5 m from A's
    Link and drew it standing still.
  - **The cause.** The owner's LOD hold (coop_enemy_copy.c `lod_hold`) and the pose pick (`pose_all_pick`) take an
    enemy within 40 m of another player's stand-in, and keep one already held or streamed to 45 m. A game that has
    just taken an enemy over has neither held nor streamed it, so the band starts again at 40 m. At 43 m the new owner
    neither held nor streamed it, and its own camera did not see it, so its LOD paused it.
  - **The fix.** For its first second as this game's, an enemy is taken to the 45 m band, by the hold and by the pick,
    as if it had been held and streamed: the band carries across the change of owner. A copy is not held, as before:
    its own game's camera decides, and a copy that game does not see is not drawn there.
  - **Pass condition**, at the Horablin place (gate3's, where the case came), one pair, the stream's settings,
    `TOTK_COOP_EN_TEST_POSE=1`:
    - every enemy taken over within 45 m of the other player's stand-in is held within 1 s ("lod: ... held");
    - no owned enemy within 45 m of the other player's stand-in has a second with "AS_update runs 0";
    - not judged if no take-over comes with an enemy 40 to 45 m from the other player.
  - **The run: not judged** (build/horab, 2026-11-22 13:08, 45.8 / 44.1 fps, survey-builder's pair in the other slot).
    - All four take-overs, at 4.6 to 32.9 m, were held within 1 s.
    - No owned second within 45 m of the other player's stand-in had "AS_update runs 0".
    - None came 40 to 45 m off, the fix's own case.
    - The same judge on gate3's records (the old build) gives that case: "c8ce50 owned here at 16808.6, 43.1 m from
      the stand-in: NOT held within 1 s", then 11 seconds of no update.
- **The enemy state on the wire, smaller, and room to grow** (designed 2026-11-22; coop_enemy_copy.c `st_encode`,
  `st_latest`).
  - **Where it stands.** MState is 1,096 bytes against the transport's 1,100-byte payload: a 32-byte header and EnState
    1,064, its six clip slots 48 bytes each from byte 776, sent as far as `nslot`. So no builder can add a stated field.
    An enemy near a player is stated every frame: "60 states, 56,160 bytes in the last second" for one Lynel, about
    55 KB/s, three times its pose stream.
  - **Only the wire changes**, as for the pose. The owner fills EnState as now. The send encodes it, and the copy's
    receive and `en_owner_place` decode it back into the same MState, so every reader of EnState is untouched.
  - **The form.** The state's body is cut into 4-byte words.
    - A key state sends a mask of its words that are not zero, and those words.
    - Every other state sends a mask of the words that differ from its key's, and those words.
    - A key goes every 6 sends, or at 0.25 s since the last, or on the first send. It goes under its own latest-only
      keys, so the states after it cannot overwrite it before the copy reads it.
    - The copy keeps its two newest keys and refuses a state whose key it does not hold (counted), so a lost key costs
      the states until the next one: 0.1 s near a player, and every state is its own key once a second far away.
  - **Room to grow.** A message may go in two parts, so MState may reach 2,000 bytes; the assert moves there. The old
    format (one message, MState itself) stays only while MState fits one payload; once a builder grows it, the old
    format is gone. `TOTK_COOP_EN_STATE_PACK=0` sends the old one, and `TOTK_COOP_EN_TEST_FLIP=state,<s>` flips it.
  - **Measured by:** the "en: sent" line, with the old format's bytes for the same states beside it, and the key size
    at p99; keys kept, states refused for want of their key, states not decoded.
  - **Pass condition,** at the Bokoblin camp, the stream's settings, `TOTK_COOP_EN_TEST_POSE=1`, the flip every 7 s:
    - bytes per enemy per second, on windows, at most 50 % of the old format's for the same states;
    - none not decoded; refused under 1 % of the states taken;
    - **headroom:** the key's wire size at p99 at most 900 bytes, so one part holds MState with 200 bytes more of
      stated fields;
    - copies no worse, on against off, at the moment each copy's root shows (T): the root's error p95 no more than
      0.02 m above, the command the same in no fewer frames (1 point margin), and the slot-0 clock's phase p95 no more
      than 10 ms above.
  - **The run** (build/stpack, 2026-11-22 13:02, the Bokoblin camp, 52.9 / 51.9 fps; parts-hang's pair in the other
    slot and moblin-builder's build at its start, so the fps is not judged).
    - Bytes, the seconds sent all on the wire: A 2.38 MB against 9.97 MB as the old format (24 %), B 2.83 against
      12.75 MB (22 %). **Pass.**
    - Keys at p99 per second: at most 480 bytes. One part holds MState with 600 bytes more. **Pass.**
    - Copies at T, on against off: root error p95 0.001 against 0.002 m; the command the same 98.5 against 98.6 %;
      clock phase p95 27 against 48 ms. **Pass.**
    - None not decoded. **Pass.**
    - **Refused: fails as written.** A refused 15 states, B 340, about 2.7 % of A's 12,691 states. All 340 came in
      B's first second: the count stood at 340 in its first state line and did not move through the run's 30-odd
      changes of owner. B kept 1,848 of A's 1,849 keys.
      - So it is the start: each copy entry's first key comes up to 0.25 s after the owner's deltas begin.
      - The counter counted each read, and the receive and en_owner_place both read, so a state was counted more
        than once.
      - Fixed: a refusal is counted once a state. A new epoch also forces a key, so a state is never told against a
        key of an earlier ownership.
      - Re-measured in the Horablin run (build/horab, 45.8 / 44.1 fps, another pair running), counted once a state:
        A refused 20 of B's 1,593 states (1.3 %), B 15 of A's 2,447 (0.6 %). None not decoded.
        - The refusals came 2 to 8 at a time, at the claims and the changes of owner: a new copy entry waits for its
          first key, at most 0.25 s.
        - A's 1.3 % misses the 1 % bound. A refused state is not a wrong one: the copy keeps its older states.
        - **Fixed so:** every state of an epoch's first 0.2 s goes as a key (`ST_KEY_FIRST_NS`), so a copy entry that
          comes a few frames after the change of owner finds one. About 12 keys a take-over, some 3 KB.
        - **Pass condition:** at the Horablin place, the wire always on, one pair: states refused under 1 % of those
          taken, in both games.
        - **The run** (build/horab2, 2026-11-22 13:14, 59.6 / 59.5 fps): A refused 25 of B's 6,327 states (0.40 %), B 18
          of A's 8,131 (0.22 %), none not decoded. **Pass.** Its take-overs, at 17.7 to 36.3 m, were all held within
          1 s, with no owned second within 45 m at "AS_update runs 0". None came 40 to 45 m off.
      - The same run: bytes 21 % (A) and 20 % (B) of the old format; keys at most 448 bytes; copies at T, root error
        p95 0.001 m on and off, the command the same 99.2 against 99.1 %. Clock phase p95 50 ms on against 39 off: 1 ms
        past the 10 ms margin, the other way from the Bokoblin run (27 against 48) [inference: the spread between
        windows].
- **molduga-bomb proved** (build/survey-force13).
  - Three cannonballs were made at the first eat update in the special's window: at the Molduga actor's own x and z,
    y + 0.4, and 3 m to each side (`TOTK_COOP_TEST_SPAWN_AT=enemyat,...`; research enemy/moves Molduga.md, the
    fourth reading). They came 1.6 to 4.3 m from the EatCheck sphere's centre.
  - The owner's graph started BombEat; the three balls were destroyed and the other game told.
  - It played its bomb's stun, GroggyStart, Loop and End: 315 frames as owner in A, 314 as the copy in B, which also
    started BombEat as its owner's graph did.
  - The proof is now the Groggy clips and the BombEat effect; the old pattern, Eat|InsideBomb|Confus|Down, matched
    none of it.
  - The first try fixed its places at the Molduga's first eat, 30 s before the balls were made (build/survey-force12):
    the places now wait for the spawn's own time.
  - It fails only on the sync audit: a player's attack effect not shown about its stand-in.
- **Plan: the stale pose eased, not dropped** (not built). Past about 2 frames stale (the copy's T beyond its newest
  pose by more than 33 ms), the drawn pose eases from that newest pose to the copy's own sampled pose over 8 frames. It
  eases back over 8 frames when poses come again.
  - With the pre-push, the copy's records at the push's entry are its own clips' sample. So the ease writes each
    record as the blend of the two: rotation by slerp, translation linearly.
  - The model root eases the same way, from the owner's model against its actor to the copy's actor alone.
  - Nothing switches in one frame.
  - **Test:** `TOTK_COOP_EN_TEST_DROP=<s>` stops the owner's pose sends for 1 s every `<s>` seconds, so the gaps come
    in one run, judged with the flip test's split.
  - **Pass condition** at the Lynel and Bokoblin places, one pair alone at 58 fps or more:
    - in the gaps' seconds, frames over 0.15 m no worse than the same run's unstreamed frames;
    - no pop: the copy's largest frame-to-frame probe-bone step in the 8 frames of each ease, p99, no larger than in
      its ordinary streamed frames;
    - the streamed frames outside the gaps unchanged against the same run without the ease.
- **lynel-charge proved** (build/survey-force6, judged again with the Horn clips as its proof): verb 0x85's clips are
  HornAttackStart, Loop and End, the charge itself; the RushAttack ones belong to 0x89 DashAttack (research enemy/moves
  Lynel.md, the second correction). Owner and copy played them in both games, 99 to 151 frames each; 3 forcings.
- **Open finding, not chased** (build/survey-flip-prepush/Bokoblin, check.txt): two Juniors' roots stood off their
  owners for 3 to 5 s from session second 28148.
  - pb7e0b287bfe7c1d8: 2.28 m, 114 degrees.
  - p3bd8cbb6cc5f222c: 2.90 m, 105 degrees.
  - Each also failed error p95 over 0.3 m and stutter over 1.5x.
  - That is neither at a flip (28150) nor at a change of owner (28122, 28158). The pre-push writes no actor place, so
    it is not the cause [inference].


Not yet read, so not placed: whether the Ice Lizalfos's balls are drawn in both games (no pictures).

What changes in the work:
- **A finding goes to its cause.** A builder's fix names the cause row it answers and checks the row's other findings
  for the same mechanism. Cause A: list the enemy actor's components and blackboard values as stated by the owner,
  left running on a copy, or off on a copy. The "left running" column is the bug list, found without play sessions.
  Cause B: an enemy's reserve and holder actors (ShooterParam reserves, ActorHolderParam children, attachments, a
  lifted body) take their enemy's owner and key, never one of their own. Cause C: the owner's game treats another
  player's Link as a viewer for its LOD. Cause D: read whether the game has its own restart of an enemy's AI before
  adding restores, and give the distance hand-over a margin so ties do not churn.
- **Done is judged on what is drawn.** A drawn-pose check, a few bones per enemy per frame in both games (an extension
  of TOTK_COOP_EN_TEST_POSE), must fail on 19480123 for the Hinox walk and the Molduga before their fixes count. A
  family is fixed when that check and the cause rows' checks pass, and then the tester plays it.
- **Small merges, each run.** 19480123 carried a weak-point fix that always missed and a rain jump, both passed by a
  read of the diff. From here a runtime merge comes with a scripted repro at its kept spot and a written pass
  condition, run before the tester plays it.


**The shared causes, first fixes and the done gate (2026-11-20, on this branch; each run one pair alone at 58 to 60 fps,
1% low 41 to 53 fps)** [read: research enemy/gaps R50 to R52; seen: the repro records under build\repro-*].
- **Cause E, the drawn-pose check** (check.py, with TOTK_COOP_EN_TEST_POSE=1; 7758b625): three bones per enemy per
  frame in both games, from bone 0 in the root frame, with the LOD's view class; a copy's against its owner's at its
  lag, in frames drawn in both, over 0.15 m at p95 is a FAIL. It FAILs the Hinox (survey place, 3.4 to 3.9 m, with or
  without the walk keys' write) and the Molduga (p50 8.0, p95 9.7 m, its root within 7 cm): the gate holds, and it has
  passed nothing yet (every family fails 0.15 m: Bokoblins 0.2 to 0.9, the Lynel 1.0 to 1.4; matched asleep frames
  agree to 1 cm). The Hinox, by bone: the hand and the head carry it (p95 3.5 to 3.9 and 2.9 m), the waist 0.1 to
  0.6 m. Read by a reader (research enemy/gaps/R53-blend-node-phase.md): what is drawn comes from each active clip node's
  own time (+4), which the copy's controller clock write does not move (only nodes_follow does), and two causes make the
  gap: a twist, the hand and head turned by one yaw of up to about 32 degrees with the waist matched, following game
  A's own Link (an upper-body look-at or IK: the look arbiter [comps+0x318], LookIK, CommandUseIK, not read yet); and a
  phase, B's copy walking 6.2 clock units behind its owner after B's world stood. Corrected for both in the records,
  p95 3.87 to 0.83 m. nodes_shift drops a looping clip's shift past its length instead of wrapping it (a defect, R53).
  Withdrawn: "the gear write does not answer the slide" (it rested on p95; p50 fell 2.52 to 0.14 m and 3.02 to 0.86
  m), and "1.7 s unposed after the copy came up" (B's own pause, 30155 to 30158). The weak-point add was not exercised:
  the survey's swings hit no weak point (all 24 blows "weak point -1").
- **The twist, fixed by the owner's looks** (cause A: research enemy/gaps/R54-upper-body-twist.md, R56-lookik-bone-
  index.md; coop_enemy_pose.c, "An owner's looks"): the twist is the game's LookIK. The Hinox's battle verb's start
  procs switch on its Head, Waist (Spine_1, 30 degrees each side) and Eyeball looks, aimed at its target slot 16; a
  copy's forced verb runs those procs too, and aims at its own slots, never stated [read]. The bones each look turns
  are held by its solvers, already resolved to pose bones, which the pose skeleton's map turns into the body
  skeleton's records [read, R56]; the looks are applied inside the model phase main+0x245030, before the records and
  the final matrices [read]. So the owner's game reads, after each model phase of an enemy it runs, the rotations
  its looks left on those records (found once per actor: a Hinox 3, 50, 38, Spine_1, Eyeball and Head; a Bokoblin 2
  and 27 [seen]) and states them (EnState lkq, lkb, lkn); the copy's game blends its two states at its T and writes
  them over its own records after its own phase, marks the model changed and pushes it, as a ragdoll's pose is put.
  TOTK_COOP_EN_LOOK=0 turns it off. **Repro (Giant place, one pair alone, the same build both runs, 51 to 56 fps, 1%
  low 28 to 32)**: with it off, the Hinox's drawn pose p50 1.19 and 1.60 m, p95 4.26 and 2.76 m (by its owner A and
  B); on, p50 0.15 and 0.17, p95 1.05 and 0.68 m. The best single yaw over hand and head (R54-data twist.py, its own
  pairing by command and nearest clock) is p50 0 degrees in both copies (up to 32 before, R53). The gate still FAILs,
  by its own pairing: B's copy (A owns) hand 0.97, head 0.58, cloth 0.23 m at p95, worst in WaitChance (p95 3.21 m,
  189 frames; twist.py: the hand 0.9 m lower at p50, no yaw), then SleepEnd 1.08, Move_Normal 1.01 m; A's copy (B
  owns) hand 0.67, head 0.31, cloth 0.19 m, worst AttackHorn 0.69 m, then Move_Normal 0.33, AttackHand_L 0.25 m. What
  is left is not a turn; not read. The Boss camp's Armor_Dark head (R54 4: the copy turning its head toward the
  stand-in at the Head look's 60-degree limit) is the same mechanism. **Boss camp rerun** (Bokoblin_Boss place,
  TOTK_COOP_EN_TEST_POSE=1, looks on, one pair alone at 44 to 50 fps, 1% low 27 to 29, below a pair alone: contended;
  the pose check does not depend on timing): Armor_Dark p95 0.33 and 0.26 m (0.9 m in R54's records, an earlier
  build), the other Bokoblins 0.14 to 0.43 m but one Middle 2.02 m (command 7c4ef971, B's copy), Boss_Middle unchanged at
  4.55 and 3.04 m (f142e605 and 0e446332 its worst commands: R54 4's horn-hand height, not the twist). Every one still
  FAILs the 0.15 m gate; no same-build run with the looks off was made here.
- **What is left of the Hinox's and the Boss's drawn pose: three causes, not one** (research enemy/gaps/R58-hand-pose-
  sources.md, read; no run):
  - The Boss's UseHorn and DrawHorn take a branch of an int selector on the AS key ReservedBossOrderType (1 Defense, 2
    NearAttack, 3 FarAttack), which only the brain's order nodes change (OneShotEnemyBossSetOrderType, main+0x1c857d8)
    [read]; in all nine horn episodes the copy showed the branch its own game last chose as owner [seen]. This
    corrects R50 (bound, right on a copy) and R54 (per game). **Tried, and it does not answer**: the owner stated
    its order object's type (main+0x1c85c0c(actor), +8) and the copy's game set its own with the game's setter
    main+0x1c857d8 before each calc and at a take-over. Repro (Bokoblin_Boss place, TOTK_COOP_EN_TEST_POSE=1, one pair
    alone, 57 to 60 fps): the copies' orders followed their owners' (logged: 0 to 1, 2 to 0, 1 to 2, 5 to 2), and
    Boss_Middle's drawn pose stayed p95 4.23 and 4.39 m in the same horn commands (f142e605, 0e446332). So the AS key
    does not read the order object's +8 [seen]; that was a separate field, the custom key BossOrderData.
  - **Fixed** (coop_enemy_copy.c bord_write; research enemy/gaps/R60-anim-branch-sources.md 1): the key is bound
    (flag 0x80, the ASB's file reference 0, the Bokoblin_Boss blackboard table) to the actor blackboard's S32 of the
    same name, which the AS reads through its link table on every read, and which only the Boss's Main and brain
    graphs set; its three selectors read it once, as the command's tree is entered [read]. So the owner states that int
    (EnState bord) and the copy's game stores it into its own actor blackboard before its clips each frame and at a
    take-over (the bare store, minding the lock and bumping the change counter). TOTK_COOP_EN_BOUND_KEYS=0 turns it
    off. **Repro** (the same place and setting, one pair alone, 58 to 59 fps): the copies' values followed their
    owners' (0, 1 and 5 logged), and Boss_Middle's drawn pose fell from p95 4.23 and 4.39 m (the order-object try,
    the same base) to 0.70 and 0.54 m, its horn commands f142e605 from 4.81 to 0.70 m and 0e446332 from 3.67 to 0.39
    m. It still FAILs the 0.15 m gate (worst now 40a653eb, 3.24 m over 34 frames, and b8da3ab8, 1.14 m).
  - The Hinox's AttackHorn: a hand IK the copy never runs. The AI node ExecuteForestGiantHornAttackControlHandIK casts a
    ray 6 m about each hand and drives the IK controller at the look set's +0x138 (targets main+0x2959e28, weight
    main+0x29583b0) [read]; from ground contact only the hand is off, 0.3 to 0.6 m [seen]. Fix: state its two targets,
    weights and on bit (about 30 bytes while on) and replay the node's three calls on the copy before its model phase.
  - The Hinox's WaitChance: its root is a 0.5 and 0.5 choice between Wait_Chance_Loop and Wait_Chance_Hungry_Loop, a
    random pick in each game [read; guess: that node type 14 is a random selector]; the error is 0 at the loop's ends
    and up to 3.2 m mid-loop [seen, one episode].
  - Read (research enemy/gaps/R60-anim-branch-sources.md 2): the pick is main+0x1068608(node, slot, controller set,
    out byte), type 14's vt+0xf0, called through that slot only; it draws by weight from the global xorshift once, as
    the selector is entered, and every enemy random selector read (the Hinox's 3, a Bokoblin's 16, the Boss's 6, the
    Lizalfos's, Moblin's, Horriblin's) keeps its child after. **Fixed** (coop_enemy_copy.c, "A random pick"; a NEW HOOK on
    main+0x1068608, a hook-list change): the game that runs an enemy keeps its latest pick per (slot, node index) and
    states up to six (EnState pk); the copy's game returns its owner's child at its own pick of the same slot and node
    (and sets the out byte as the game does), drawing its own only when none is stated. A pick is taken only for a
    slot of an enemy this sync knows: the copy's in its pre-calc on that thread, the owner's by its slots' pointers,
    mapped each frame as its state is built (in the first run no owner's pick came inside its calc's thread mark).
    TOTK_COOP_EN_PICK=0 turns it off. **Repro** (Giant place, one pair alone, 58 to 59 fps): the owner's pick at
    WaitChance's root (node 305) was stated and the copy took its child ("takes its owner's child"); that episode's
    drawn pose is not judged, the owner's game not drawing the Hinox then (view class 1), and the Boss camp's run
    entered no random selector. A stated child is bounded by the node's child count ([[node+0x18]+0x1c], a byte), a
    cell's picks are reset when its enemy changes, and each stated pick carries its game's pick count, so a copy takes
    a pick once and draws its own, logged, if it enters the node again before its owner's next pick is stated.
    **Repro 2** (Giant place, one pair alone, 58 to 59 fps; WaitChance drawn in both games, 390 frames each): the
    owner picked twice at the root, the copy took both, and WaitChance's drawn pose in B's copy fell from p50 0.95 and
    p95 3.21 m (repro-look) to p50 0.05 and p95 0.10 m over 396 frames: **passes the gate**. The Hinox as a whole still
    FAILs (p95 1.11 and 0.28 m), its worst command now 6f32c5e8, 4.52 m over 118 frames in B's copy, not read. [guess:
    that a node entered under more than one parent, as in BeLazy, picks alike each time: the latest pick per node is
    stated, not their order]
  - SleepEnd and Move_Normal: R53's clip-node phase, not a new source.
- **Cause A** (R50): one AS-blackboard mirror does not answer all three: the Hinox slide is AS keys (but see above), the
  Talus arms are model material bits and actor-blackboard bools (HasRightArm, HasLeftArm are in no ASB), the shock
  arrows an equipment-user step. Four mechanisms: AS keys by a per-family list from the ASB census, written by one path
  (to replace gear_write's keys and mv_write; not written yet), material visibility (Talus arms, a Stal's head), the
  actor blackboard's bools (mem_keys), the arrow's wake (R46). R50's left-running list, ranked: stale AS keys (Golem_Fort
  IsSomeoneOnFort and HasFort, the Lynel's NextDrawnWeaponType and GroundNormal, ShieldEquip, SubsTgHitHeight, the
  Molduga's DirectionAngle, StickX, IsBattleMovement), material visibility, the LOD, battle info, elements, node-driven
  bodies, weak points on the copy's bones, the look-at target.

**The cause-A table** (an enemy actor's components and blackboard values on a copy; research enemy/gaps
R50-copy-component-table.md, read 2026-11-20, brought up to this branch; the actor blackboard's keys per family are a
reader's open task, R59). Copy: **S** stated by the owner (its EnState field), **R** left running, its own update
deciding, **O** off, only AI nodes drive it and a copy runs none; **R+S** and **O+S** with some of its state written
from the owner's. Component slots are `[actor+0x228] + (registry index + 23) * 8` (R50 1). Rows with nothing a player
sees are left to R50.

| Slot | Component | Copy | What a player can see, and where it stands |
|---|---|---|---|
| +0x00 | actor blackboard (node memory) | O+S | `mem`: IsMagicWeather and IsShootMagicObj (mem_keys); every other key stays as the copy last had them. R59's census (below): 46 to 215 keys a family, 745 that change at run time. |
| +0x08 | model units (materials) | O | Material visibility [unit+0xe8], set by OneShotSetMaterialVisible nodes, is not stated: the Talus arm on the body, a Stal's head and eye. Open (mechanism b). |
| +0x40 | AS (animation) | R+S | `sl[]` commands, rates, clocks, pace; the clip a command plays is chosen from the copy's own AS blackboard (below). The drawn pose's gate FAILs every family (Hinox p95 0.68 to 1.05 m after the looks). |
| +0x50 | physics | R+S | The main body static, put. Riders in the platform body's frame (`sup_*`) and a fort Talus's boards in its deck's (bba1bb70): built, off by default, the frame order open (R57). Bodies added by nodes (the Talus arms) not stated. |
| +0x68 | XLink (effects, sounds) | R+S | Native triggers run; node one-shots replayed (en_fx); held node effects not built. |
| +0xb0 | LOD | R, both roles | The owner's thinning near a stand-in: held by the game's own hold (lod_hold, 547753cd). The copy's own LOD flags stay stale from its empty BSA slots [guess: their effect]. |
| +0x140 | BattlePresentation | R | `binfo` stated, not written: the life gauge, marks and battle music follow the copy's own state. Open. |
| +0x158 | BSA (AI) | O+S | Runners turned away; the brain verb and target slot 0 forced (brain_hold); every take-over restarts the scheduler (7c3c8628). |
| +0x180, +0x1a8 | Chemical, Condition | R (S with TOTK_COOP_ELEM=1) | Burn, ice, shock and wet from the copy's own world: the element sync is off by default. |
| +0x230 | EquipmentUser | R+S | `eq`, `att`, `eqs`, `dp`: creates, draws, throws replayed. The arrow attachment's wake (R46) not stated: a copy's shock arrows are plain. Open (mechanism d). |
| +0x280 | model controller (looks) | R+S | `look`, `lk`, `hide`. |
| +0x2f8 | Life | R+S | `hp`, `hsm`. The weak point is tested on the copy's own bones, the owner rebuilding it on its own (R44; the eye case passes, fefb6daf). |
| +0x300, +0x308 | Liftable, Lifter | R+S | `lift`; a Link's lift of a copy waits for the take-over (R49). |
| +0x318 | LookIK arbiter | R+S | Runs on the copy aimed at its own slots; the bones its looks turn are stated and written over the copy's after its model phase (`lkq`, 592a671c). |
| +0x3e0 | Quadruped | R+S | `gq`, `g30`, RequestGear and StickX (gear_write); UserSpeed follows natively. |
| +0x3e8 | Ragdoll | O+S | `rag` and the owner's bones (coop_enemy_pose.c). |
| +0x428 | SensorHit | R+S | Clip arming runs; node arms replayed; `arm`. |
| +0x440, +0x448 | Shootable, Shooter | R+S | Prepare, shoot and sleep replayed (coop_enemy_shot.c). |
| +0x4a0 | SweepOut | O | Collision layers set by nodes: a copy keeps the layer it last had. |
| +0x4b0 | Target | R+S | Slot 0 forced; the other 17 are the copy's own (slot 16 the Hinox's look target, now answered by the looks' bones). |
| +0x4f8, +0x500 | WeakPoint, WeakPointUser | O+S | The parts' crush and no-hit bits are node-set (R41); `hsm` stated. |

The AS blackboard by family (R50 2): **stated**: HorablinMovingType (`mv`), RequestGear and StickX (the Hinox, the
Lynel: gear_write); **fed natively** from stated state: UserSpeed; **bound** to the copy's own tables, right as its
data is: WeaponUser_*, WorldInfo_*, ReservedBossOrderType, ASPlayRate*; **stale on a copy** (no node writes them; their
native writers not read), each picking or blending clips under the same stated command: Golem_Fort IsSomeoneOnFort and
HasFort (17 reads), the Lynel's NextDrawnWeaponType and GroundNormal, the Lizalfos's ShieldEquip and SubsTgHitHeight,
the Moblin's SubsTgHitHeight, the Molduga's DirectionAngle, StickX and IsBattleMovement; **per game**: Weather and
Temperature. The recipe (R50 3): one per-family key list from the ASB census, read by name on the owner and set by name
on the copy before slots_apply, under 30 bytes an enemy. Not built.

The actor blackboard by family (research enemy/gaps/R59-actor-blackboard-census.md, read; no run): of the 745
(family, key) rows that change at run time, 6 are stated, 2 are written by the damage step and read by the owner's AI,
about 25 change what a player sees on a copy, 290 are stale and steer the new owner's AI at a take-over, 146 only an AI
node reads, and 235 have no reader found. **What a player sees first**: a Stal's HeadShoted and DamageLightElement,
written by the damage step into the struck copy's blackboard so the owner's AI never sees them; the Stal Hinox's
HasEye; the Gibdo's IsChemicalDown; the Chuchu's IsChemicalOnFromAI; the Lizalfos's IsTongueAttack; a Stal's
OnlyApplyArrowDamage, FirstDead, FirstLightDead; the Frox's IsFedStunDamage. **At a take-over**: in every family
IsEndConfuseBattle, TemporaryReturnState, IsContactConfusionInInterrupt, PathFindingResultToTargetMain,
IsUnReachableToTarget, IsReturnedHome, IsDirectChangeToSleep, IsEndReturnFromDamage; the Talus's HasRightArm,
HasLeftArm, IsFort; the Horriblin's CurrentHorablinMovingType (from `mv`); the Gleeok's DrakePhase; the Yiga's
NowLifeMode; the Boss Bokoblin's ReservedBossOrderType (stated since: bord_write, above); IsReturnedHome,
TemporaryReturnState and PathFindingResultToTargetMain (stated since, in every family: the key test, below). Corrections:
IsShootMagicObj in mem_keys is dead (every setter writes the graph's own blackboard; no actor table declares it); and
Enemy_Sandworm is the Molduga, Enemy_Mogurudo the Frox, so R50's and this table's "Molduga" keys (DirectionAngle,
StickX, IsBattleMovement) are the Frox's. Recipe (R59): `mem` grows to 15 bools (IsMagicWeather, the six shared brain
bools, HasRightArm, HasLeftArm, IsFort, HasEye, IsChemicalDown, IsChemicalOnFromAI, IsTongueAttack,
OnlyApplyArrowDamage), a new int8 bbi[4] (TemporaryReturnState, PathFindingResultToTargetMain, one of the family's
own), and HeadShoted and DamageLightElement as two bits of the hit message, copy to owner. Not built. [guess, R59: that
the component tables join the actor blackboard, and that bound graph inputs read it]

**The families not yet played, by the read and the drawn-pose check** (2026-11-21; research
enemy/gaps/R62-untested-families.md, read; survey runs with TOTK_COOP_EN_TEST_POSE=1, one pair alone, at each place of
tools/coop/survey_places.ps1). The check compares three bones per enemy, copy against owner, in frames drawn in both
games; p95 over 0.15 m FAILs. Run-to-run spread is large: the same command differs by a factor of two to five between
runs of one build, so a single pair of runs does not judge a fix (below). Frame rates: batch 1 56 to 59 fps, batches 2
and 3 38 to 51 fps (1% low 17 to 28; the GPU shared).

| Family | Drawn pose, p95 (worst command) | Found by the read, not visible to the check (R62) |
|---|---|---|
| Gibdo (Zombie_Junior) | 0.17 to 1.97 m (7baf43ae 1.84 m, 13f2879a); a later run 0.30 to 0.37 m | IsChemicalDown (the damage step reads it in the striker's game: the burnt-down window's damage); the Zombie_Crawl body and the sleep hit mask; bound keys IsCrawlMoving, EnemyDefenseIsTargetNear (below) |
| Chuchu | Fire (at the Keese place) 0.04 to 0.06 m: passes; Ice not judged (drawn in one game at a time) | the spring-out hide through the drawn bit (`vis` stated, never written: the AI's hide request belongs in the copy's +0x9d hide byte, R62); GelEnemy bits (Gel+0x170, its eye, cloth on/off); the element aura (Condition +0x54, the Chemical generator), even with TOTK_COOP_ELEM=1 |
| Keese | 0.035 m, one Keese, one direction (the probe saw none before: below) | a Fire, Ice or Electric Keese's flame, switched by a node; the swarm component unread |
| Wizzrobe (Electric) | 0.41 and 0.47 m (6a66a39a 1.05 m) | nothing new (teleport, rod, bone matrix covered) |
| Evermean (Treant_Broadleaf) | 0.52 to 2.78 m, a later pair 0.22 to 7.25 m, nearly all in 2b00ed36 on bone n/4 | AttackDirectionAngle (AS float, node-written every frame; stated since); its attack a SweepOut (off on a copy; its requests replayed since, below); the disguise: each game's Dummy wakes its own Evermean, and at death only the owner's Dummy is deleted [guess: a tree stays in the other game]; the gloom shader's disable while it sleeps |
| Aerocuda (Toby_Junior) | 1.76 and 2.76 m (190485cd, f9648b81, 227bfa82) | the hit bodies TgtArm, TgtTail, TgtArmWait added and removed by nodes; the perch's hide through the drawn bit; RollRate and IsLifting node-written AS keys |
| Soldier construct (Zonau_Robot_Middle) | 0.08 to 0.39 m | its head and horn no-hit, set by TgtHead nodes |
| Captain construct (Zonau_Golem_Junior) | 0.04 to 0.74 m (50fbeef8 0.6 to 2.3 m) | ZonauGolemForm (bound, 20 reads) and WeaponRangeRate (node-written); SpecialPartsControl messages to its fused device never reach a copy |
| Fire Like Like (at the Keese place) | 2.99 to 5.00 m, standing in one command (892ac8f5); **fixed**: 0.025 and 0.035 m | its Doubt look turns nine bones in one solver (Spine_1 to Mouth, up to 179 degrees), each game aiming at its own point [read, seen: R63]; look_find dropped solvers of more than 8 bones and stated 6: now 16 and 12 (EN_LK_N) |
| Bokoblins at the Boss camp (seen there) | the copies whose owner is game B: 1.2 to 2.5 m in SpearSpinAttackWalkSecondRound (7c4ef971) | one clip, no selector, not one yaw [read, seen: R63]: a phase (the copy 30 to 90 ms behind, from B's whole-world stops and the copy's hard clock writes; the recipe: state the active clip nodes' own times), and a pose the owner never shows (the hand swinging 75 degrees back where the owner's goes round), not read |

- **Fixed, a blind spot of the check** (coop_enemy_pose.c is_skeleton): the skeleton test asked for 20 bones or more,
  and the probe saw none of a Keese's 19,000 frames a game; from 4 (the arrays' sizes and the shared pointer still
  decide), the next run judged one Keese at 0.035 m. The same test gates the ragdoll poses and the looks' bones, so
  those now reach skeletons of 4 to 19 bones too.
- **The Evermean's sweep-out, replayed** (coop_enemy_arm.c, "A sweep-out request"; research enemy/gaps/R64-as-bool-and-
  sweepout.md 2; NEW HOOKS on the five request functions main+0x1c18260, 0x1c182cc, 0x1c17980, 0x1c18338, 0x1c183b8, a
  hook-list change): a sweep-out record turns some of the enemy's bodies to no-hit, and once asked to end pushes out what
  overlaps them [read; guess: the push is the receiver's of message 0x8e50015]; only AI nodes ask for it, so a copy kept
  its bodies' full collision through the lunge. The game that runs the enemy tells each request {enemy, the set's hash,
  which}; the copy's game makes the same request once on its own component before the copy's calc, so its own sweep-out
  runs on its own overlaps (the other player's Link pushed in that player's game, where a copy's blows on a Link are made
  too). TOTK_COOP_EN_SWEEP=0 turns it off. **Repro** (Evermean place, one pair alone, 59 fps): the owners told their
  requests on the three sets (Attack, Attack_cct, AntiOverlap: StartNoHit, then SweepOutAndEnd) and each copy made them,
  its record holding the request bit (01, 04) and in state 0 or 1 right after.
  - Safeguards after a review (a lost or late end would leave a copy's Body and Head no-hit, unhittable): the requests
    are made in the order they came and only for a set the copy's table holds; the owner states which of its sets are
    on (EnState swh), and a set on in the copy that its owner's has not had on for 0.5 s, or still on when the copy is
    taken over, is ended with the game's own force end (main+0x1c183b8). A first guard ending any set after 3 s ended
    the brain's AntiOverlap 11 times a minute while its owner's stayed on, so it went. Only the Evermean so far (225
    sweep-out node instances are in the AI pack; the action-layer Bokoblins' copies run their own action graphs).
  - **Repro 2** (the same place, one pair alone, 59 fps): 60 requests told, 60 made, none dropped, none of an unknown
    set; each copy record went through its cycle, off to no-hit (1), to the push-out state (3), and off again (0); one
    set ended for its owner's off for 0.5 s, five at a copy's end.
  - **The push, by the read** (research R64 5): message 0x8e50015's receiver is the PhysicsRef component (slot +0x90,
    main+0x5660ac, case 0x15). It sets a velocity and never a place: a minimum speed |w| away from the enemy, as a
    ragdoll's body top-up, a skipped controller's body top-up, or the controller's knock-back accumulator, and nothing
    in the contact list asks whether the actor is a player or a stand-in [read]. So in each game the copy's push would
    move that game's own Link as its owner's moves its own, as far as the copy stands where its owner does [guess:
    that Link passes the delivery's actor gates, takes the default receive and is in the record's contact set, none of
    them read or logged; which of the paths it takes not read]. It also pushes the stand-in in the copy's game, a second push of a
    Link its own game already pushed; snap() places the stand-in again each tick, so the expected effect is a nudge
    while they overlap [guess]. coop_players.c's "moved by its physics since placed" line would show it; if it does,
    the fix is to drop case 0x15 for a stand-in target. Not run.
- **Decided by the key test, and fixed** (coop_enemy_copy.c bk_keys, ak_keys, kc_note; check.py keys_judged): R62's
  per-kind bound-key list (bord_write generalized) and an AS float list, each judged by the key itself, not the run's
  pose: in the copy's game, each listed key's own value before the write against its owner's stated one, every frame,
  said once a second, with TOTK_COOP_EN_TEST_KEYS_NOWRITE=1 comparing without writing (whole-run pose pairs had not
  discriminated: the same command differs two to five times between runs). **Key repros** (one pair alone, 49 to 59
  fps), not written, then written:

  | Key | Copy not its owner's, not written | Written | Kept |
  |---|---|---|---|
  | Boss ReservedBossOrderType (the control) | 53 to 66 % | (stated since 4e231ac5) | yes |
  | Gibdo EnemyDefenseIsTargetNear | 10 to 11 % | 0 to 2 frames in 8,600 to 10,000 | yes |
  | Gibdo IsCrawlMoving | 0 % of 19,500 | 0 | no: no fault |
  | Captain ZonauGolemForm | 5 to 37 % (a Dark captain 91 to 100 %) | 1 to 4 in 1,100 to 7,000 | yes |
  | Captain WeaponRangeRate | 0 % of 9,500 | 0 | no: no fault |
  | Evermean AttackDirectionAngle | 89 to 97 % | 6 to 12 in 5,100 to 7,600 | yes |
  | Lizalfos SubsTgHitHeight (Middle, Ice) | 40 to 91 % (Guard, Fire 0 %) | 0 to 6 in 2,300 to 4,400 | yes |
  | Moblin SubsTgHitHeight (Middle) | 93 to 100 % (Dark, Lookout 0 %) | 1 in 1,800 to 5,000 | yes |
  | Horriblin SubsTgHitHeight | 0 % of 11,800 | | no: no fault |
  | Lynel NextDrawnWeaponType | 59 to 100 % | 0 to 1 in 3,400 | yes |
  | Lynel GroundNormal | 99 to 100 % | 39 to 45 % (its owner's changes every frame), 1 to 14 after this game's write with its owner's unchanged | yes |
  | Lizalfos ShieldEquip | 0 % of 16,500 | | no: no fault |
  | Fort Talus HasFort, IsSomeoneOnFort | 0 % of 6,800 | | no: no fault |
  | every family IsReturnedHome (R59's take-over keys) | 61 % (Bokoblins, Lizalfos, Lynel, Moblin up to 100 %) | 0 to 7 in 550 to 34,000 | yes |
  | every family PathFindingResultToTargetMain | 16 % (4 to 65 % by enemy) | 0 to 2 % (its owner's changes as it paths), 0 to 1 after this game's write with its owner's unchanged | yes |
  | every family TemporaryReturnState | 0.1 % (one Moblin 11 %) | 0 | yes |
  | every family IsEndConfuseBattle, IsContactConfusionInInterrupt, IsUnReachableToTarget, IsDirectChangeToSleep, IsEndReturnFromDamage | 0 % of about 88,000 each | | no: no fault |
  | Talus HasRightArm, HasLeftArm, IsFort | not in the Golem_Junior's actor blackboard there | | no |

  The three take-over keys, written, at eight more places (2026-11-21, one pair alone at each survey place, the pass
  condition written before the runs: at most 2 % of frames not the owner's, 3 % for PathFindingResultToTargetMain, at
  most 1 frame after a write with the owner's unchanged, and the full families' own key as before): the Hinox, Talus and
  Stalkoblin (the families the tester played), the Boss Bokoblin, Gibdo and captain (EN_BK_N full: their own key 0 %
  differing, none after a write, so the three new keys pushed nothing out), the Lizalfos and the Moblin. Every
  (enemy, key) row of 100 frames or more, with the other families met there (Keese, Chuchu, Like Like, Wizzrobe,
  Octorok and others), differed on 0 to 2 % of its frames, none after a write. Frame rates 59 to 60 fps at the Hinox and
  the Talus's game A, 23 to 48 fps elsewhere (1% low 14 to 29), with the GPU 71 % busy when no game ran: shared.
  Written, no frame differed again after this game's write with its owner's unchanged: nothing on a copy writes these
  back. The AS list takes floats, ints (the getter and setter by name vt+0x168, vt+0x30) and bools (the getter by name
  vt+0x178 and the setter vt+0xb0: research R64 1). The second batch at 58 to 59 fps. Settings TOTK_COOP_EN_BOUND_KEYS=0 (it replaces TOTK_COOP_EN_BOSS_ORDER) and TOTK_COOP_EN_AS_KEYS=0. What
  these keys change in the drawn pose is not judged by this test; the whole-run pose stays noisy (the written runs:
  Gibdo 0.42 to 0.65 m, Evermean 0.17 to 5.10 m, captain 0.15 and 0.39 m).
- **An element enemy's touch, from R68** (coop_enemy_copy.c "An element enemy's touch"; coop_check.c, check.py; built,
  TOTK_COOP_EN_COND=1 on, off by default). The touch is an attack the enemy's own Condition update (main+0x269400, in the
  model phase main+0x245030) arms on its "Condition" sensors while a slot's state bit for its element is on (slot+0x2c
  bit 0 fire, 7 ice, 6 electric), and disarms when off [read: research enemy/gaps/R68-element-touch-gate.md]. A copy's
  bits follow its own elements, its owner's follow the AI's switch bytes too. Now the owner states each slot's three
  bits (EnState cdw), and the copy's slots hold them for the length of its model phase, then get their own back, so the
  copy's slot update never meets them. The once-a-second actor record gains "cnd" (either role's own bits), and check.py
  judges a copy's element touch by its owner's bit for that element in that second or the next to it, a FAIL when it
  was off (unjudged without "cnd"). Why the touches log attack id 0: not answered by the read (R68 3.1; the end of frame
  main+0x2765e0 zeroes a slot's id when no switched-on sensor of the AT group points to it, a [guess] for these).
  - **Pass condition for its run** (written before it; the survey's Chuchu place, one pair alone, each game at 58 fps or
    more, TOTK_COOP_EN_COND=1): in each copy's game, every element touch of a copy on that game's Link comes in a second
    when its owner's Condition bit for that element was on (check.py's element line: 0 "while it was off"), and the
    copy's touches start and stop with the owner's bit: none in a run of 2 s or more with the owner's bit off. Its
    "cond" summary line shows copies' phases run with owner's bits, and check.py's arming line ("cna", the slots each
    game's Condition update armed, slot+0x24 0x200) has a copy's seconds alike with its owner's except at edges (at most
    1 s each). With TOTK_COOP_EN_TEST_COND_OFF=20,8 the owner states its first Chuchu's bits off for 8 s from its 20 s:
    that copy's touches and arming stop from 0.2 s after the window opens to its end and come back after, while its
    owner's arming goes on. No new effect, blow or hp finding on copies against the control (the copy's burning bit is
    held through its whole model phase). NOT JUDGED when the "cond" line shows 0 slot words changed all run and the test
    window never opened, or no copy touches a Link. The control is the same with the setting off.
- **The Gloom Hands** (research enemy/gaps/R74-gloom-hands.md, two rounds of reading, 2026-11-22). Not synced today:
  each game runs its own. What the read found:
  - MiasmaSwarm is the Phantom Ganon, not its maker: one map actor, 49 placements (a few at night only, 18 behind
    Presence flags), with two bodies, a hidden Swarm body that holds up to five MiasmaTentacle hands through its
    ActorHolder and the Gloom Spawn body. The form is a physics body swap another game can set (main+0x1bb9974, kernel
    +0x134) and a BSA form key (BSA+0x1a88, read back at +0x2628); one model of 193 bones for both, a hand 34 [read].
  - A hand links itself to its swarm by its own AI (OneShotMiasmaTentacleInitialize, main+0x25447d4: the swarm kernel's
    slot naming the hand, kernel+0x750, set as TentacleInfo); a hand without it crashes in its search node
    (main+0x4f2894), which is why a hand copied as an object crashed the other game [read]. Who creates the hands is not
    found (not a swarm node; the holder's create through main+0x1b12c5c has no swarm caller).
  - A Link is grabbed by its own AI from a hit it took (main+0x2785b7c seats it on the hand's seat, RidableType 15), and
    only the hand's AI (its HoldAttack node) ends the ride; no native release was found [read].
  - The ending's drops, its dead flag (IsRespawn False) and its world request are the AI's, the owner's alone; the
    defeat counter is native (the limiter holder) [read, part seen in G3].
  - The design, by stages, each with its pass condition written before its run:
    1. **Identity and pose.** One game runs the swarm; the other's is its copy, from its states and the pose stream. The
       hands stay each game's own for now: each game's hands run their own AI against that game's swarm, so a Link is
       grabbed and let go by its own game's hands as the game does it. That needs a copy's swarm to have linked hands,
       which the read cannot say. Taken in by the test setting TOTK_COOP_EN_KINDS=MiasmaSwarm only (the survey's
       "Gloom" place), off for play.
    2. **The form.** The owner's body and form key stated, set on the copy through main+0x1bb9974 and the form write.
    3. **The hands**, by what stage 1 shows: if a copy's swarm has linked hands, each hand's life follows its owner's (a
       hand killed in one game dies in the other: the relation keys them by the kernel's slot); if not, the design is
       read again before anything is built. A hand is never made by name (it cannot live without its swarm).
    4. **The ending.** The owner's death and its drops as any enemy's; the dead flag and the world request are the
       owner's game's; the copy's game gets its death signal (the defeat counter then is its own).
  - **Stage 1, the question for its run** (written before it; the survey's Gloom place, F-4 127 137 -954, a placement
    with no PlacementType or Presence flag; one pair alone at 58 fps or more; with the pose stream's candidate settings):
    the once-a-second "coop: swarm:" line in each game gives the swarm's role, body, form, action state, the
    MiasmaTentacle hands within 40 m and how many of them its kernel's slots name. Answered when one game runs the swarm
    and the other has it as a copy for 30 s or more with the swarm awake (hands within 40 m in the owner's game): does
    the copy's game have hands then, and are they in its kernel's slots? Gate: no FATAL in either log (a crash in
    main+0x4f2894 in the copy's game answers "the hands need the swarm's AI"), no hand made by name (the spawn sync's
    and the relation's lines name no MiasmaTentacle), and check.py's lines for the swarm listed. NOT ANSWERED when the
    swarm never woke, when the put missed the place, or when either game ran under 58 fps.
  - **Stage 1's run, 2026-11-22: answered, no** (build/run-gloom1, 12eeb551 with main at 544d692c, 59.6 fps in both
    games; another pair ran beside it, build/run3-procs.txt; no FATAL in either game): **a copy's swarm has no hands.**
    B ran the swarm from its first seconds (action state 6, no hands), and from 8195 to 8201 it woke (action state 2)
    with 5 MiasmaTentacle hands within 40 m, which it kept to the end, also in the two stretches its swarm was a copy
    (8219 to 8225 and at 8285, after B's pauses). A had the swarm as a copy from 8195, and ran it twice after those
    take-overs, at action states 2, 9 and 1, and never had a hand within 40 m. So the hands are made where the swarm's
    AI wakes it, and a game that takes a woken swarm over does not make them. The kernel-slot count read 0 in both games
    with B's 5 hands there, so that field is not where a hand's slot names it; the count means nothing. The form key
    differed between the games throughout (A 02ca8c3a and b3da4b75, B 7c14b1a8), as stage 2 expects. check.py's two
    counted findings are the swarm's MiasmaArea effect, started in both games under keys that do not match, and its
    copies' motion was judged too little to compare (lag 70 and 80 ms, error p95 0.01 m).
  - **What that means for the design**: stage 1's split (the swarm synced, its hands each game's own) leaves the copy's
    game with no hands at all, so its player can neither see nor be grabbed by them; it stays a test setting, never for
    play. The hands need either the copy's game making its own by the swarm's own wake step (each game's hands then
    grab and let go its own Link natively, and their deaths are stated), or copies of the owner's hands, which have no
    AI and so cannot let a seated Link go. Which, waits on the read of the call that made B's hands at its wake (round 3
    of R74).
  - **Round 3 of R74, read (no run):** at the wake the swarm does not make its hands, it wakes them. Its kernel (its
    own component) runs 12 states through main+0x1bba104(kernel+0x250, n), the old state's leave then the new one's
    enter; state 6's enter sets each held hand's sleep bit (actor+0x28 bit 0, main+0x55251c) and its leave clears it
    (main+0x1bb4d70, main+0x9d5414). The record counted live actors only, which leaves sleeping hands out, so A's "no
    hand" may have been five asleep. The kernel's slots sit behind a pointer (count kernel+0x748, array at
    [kernel+0x750]), which the record had read in place; the form key is a name. What creates the hands is still not
    found; they exist when the kernel starts (main+0x1bb5908 slots only actors already there).
  - **Stage 3, first step: the copy's kernel follows its owner's** (coop_enemy_copy.c swarm_follow; EnState kst). The
    owner states its kernel's state; the copy's game makes each change of it on its own kernel through
    main+0x1bba104, never into or out of 7 and 8 (the give-up endings), so the copy's own hands sleep and wake as its
    owner's do, and each game's hands go on as its own actors (grab and release by their own AI, on their own game's
    Link). The record now counts the holder's hands, asleep or not, and the ones the kernel's slots name.
    - **Pass condition for its run** (written before it; the Gloom place, one pair alone, each game at 58 fps or more,
      the same settings as stage 1): in the copy's game the record shows the swarm's hands (holder entries) in the
      seconds its owner's are there; within 2 s of the owner's kernel leaving state 6 the copy's game logs its kernel's
      change and its hands' sleep count falls to 0, as the owner's does; no FATAL in either game; no hand made by name.
      If the copy's game's holder has no hands at all in those seconds, the hands are not made there and the design is
      read again (NOT a fail of this step's code). NOT ANSWERED when the swarm never woke or a game ran under 58 fps.
    - **Its run, 2026-11-22: PASS** (build/run-gloom2, b1af324c, 59.6 and 59.7 fps with another pair beside it,
      build/run4-procs.txt; no FATAL in either game; no line of the spawn sync or the relation names a MiasmaTentacle).
      Both games' holders had the swarm's 5 hands from the first record, asleep, all 5 in their kernel's slots: stage
      1's "no hand" in the copy's game was the record's (live actors only). At 9441 the owner's kernel (B) left state 6
      for 1, the copy's game logged the same change on its own kernel that second ("its hands woken"), and its hands'
      sleep count went 5 to 0 with the owner's; it followed to 2 at 9445, and both stayed at 2 with 5 hands awake to the
      end, across 4 changes of owner. The copy's BSA form key read "cReservedDefaultFormCha..." for its first seconds,
      "Swarm" after: the form, stage 2, is not yet stated.
      - Not shown: no hand reached a Link in either game (no blow or contact on a Link, the survey's NOT JUDGED: no
        blows landed, no copy moved enough to compare), so each game's hands grabbing and letting go its own Link is
        not yet seen. The next run puts the Links nearer the hands and records each hand's seat (its rider), with the
        Link's own seat, per game.
    - **The grab, pass condition for its run** (written before it; the Gloom place with both Links put 3 m from the
      swarm, one pair alone, each game at 58 fps or more): the record's per-game tail gives this game's Link's distance
      to the nearest hand and its seat flag (Player+0xb00 bit 0x20000, set when its own AI seats it on a hand). In each
      game, the copy's game included, its Link is seated on a hand at least once and let go again (the flag 1, then 0),
      by that game's own hands; no FATAL; no hand made by name; no Link seated for more than 15 s (a ride no AI ends).
      NOT JUDGED when no hand comes within 2 m of a Link in a game, or a game ran under 58 fps.
    - **Its run, 2026-11-22: NOT JUDGED by the record, the pictures say the hands act** (build/run-gloom3, ddae9c5e,
      59.8 fps in both games, no FATAL, no hand made by name). The copy's kernel followed its owner's again (0 to 6, 6 to
      1, 1 to 2, the hands woken with the owner's), across 5 changes of owner, 5 hands awake in both games, the nearest
      1.1 to 5.2 m from each game's Link. The seat flag never read 1 in either game, the owner's included, while the
      pictures show hands holding each game's Link with gloom hearts on its HUD and the sky red in both (A at 56 and
      76 s, B at 56.8 s, build/run-gloom3/Gloom/shots): so Player+0xb00 bit 0x20000 is not where a seat shows, and the
      grab is not measured. The record has no blow of a hand either: the check record logs contacts of the enemies the
      sync knows, and the hands are not among them. The seated field and the Link's gloom are R74's round 4. check.py
      failed on one once-a-second difference held two seconds, its only finding.
    - **R74 round 4 (read):** the bit is on the Player component, [[player+0x228]+0x3a8]+0xb00, not the actor, and
      nothing found clears it; the held state is the Link's Rider component R = [comps+0x410]: R+0x38 1 while seated,
      R+0x20 the ridden actor's link (a MiasmaTentacle for a hand). The Link's gloom is its life component's break
      life, u32 [[L+0x1848]+8], L = [comps+0x2f8], quarter hearts. The record now counts this Link's frames seated on a
      hand each second, the longest run of them, and its gloom.
    - **The grab, pass condition for its second run** (written before it; as the first, the record's fields as above):
      in each game, the copy's game included, its Link is seated on a hand for 1 frame or more and let go (a second
      with 0 frames after one with some), its gloom rises in the seconds it is held, and no run of seated frames lasts
      over 15 s (900 frames); no FATAL; no hand made by name. NOT JUDGED when no hand comes within 2 m of a Link in a
      game or a game ran under 58 fps.
  - **R74 round 5 (read):** the form is a name the BSA keeps by pointer, main+0x88d524(BSA+0x1a88, &key, reset), the
    change clearing BSA+0x24 bit 0x4000, the reset calling main+0x88d794 and setting it; the body swap main+0x1bb9974
    (kernel, BodyType) touches only the controller's body and kernel+0x134. The owner's graphs swap them where the state
    changes: the spring-out (state 5) BodyType 0 and a reset form, back to the swarm (state 6) BodyType 1 and "Swarm"
    [read]; state 5's own enter does not swap. A hand's AI does nothing at its death (kept, likely re-woken [guess]);
    what marks a dead hand in its kernel's slot and what re-makes one are not found. The death's drops and its world
    request (the sky) are the owner's AI's; the placement's dead flag and the defeat counter are native.
  - **Stage 2, the body and form with the state** (coop_enemy_copy.c swarm_body; no new state: the lead's word of
    2026-11-22, Gloom state goes in its own message, asked for hand deaths). The copy, as it follows its owner into
    state 5 or 6, swaps its body and form as the owner's graphs do at those states. TOTK_COOP_EN_TEST_SKIP=g leaves them.
    The test TOTK_COOP_TEST_GLOOM_KILL=<s> (the survey special "gloom-spring") gives each of the owner's hands life 0 at
    that second, so the owner springs out.
    - **Pass condition for its run** (written before it; the special gloom-spring, one pair, each game at 58 fps or
      more): the owner's swarm reaches state 5 with body 0, and within 2 s the copy's game logs its body swapped 1 to 0
      with that state, its record's body 0 and form no longer "Swarm" while its owner's is the same; no FATAL. NOT
      JUDGED when the owner never reaches state 5 (the life write did not kill its hands, which says the guess was
      wrong) or a game ran under 58 fps. Known gap, not judged: the copy's game's own hands are not killed (hand deaths
      are stage 3), so the copy's Phantom Ganon stands with its hands still out.
  - **Stage 3, a hand's death in every game** (coop_enemy_copy.c "A swarm's hands die in every game"; ENM_SWARM, type 95,
    routed to the enemy reader by coop_msg.c reader_of, the lead's word of 2026-11-22: per-game deaths would be a
    half-measure). Each game's hands stay its own actors; a hand's death is told by its holder index. The game that runs
    the swarm tells every game when one of its hands dies (kind 1, taken only from the owner), and each gives its own
    hand of that index life 0; a copy's game tells the owner when one of its hands dies first (kind 2, taken only by the
    owner), which kills its own and tells every game. Dead is the hand's life value at 0 after it was seen above 0
    [guess: the life field, R74 round 5].
    - **Pass condition, with stage 2's, for the gloom-spring run** (written before it): when the test gives the owner's
      hands life 0, the owner's log says each died and was told to every game, and within 2 s the copy's game logs each
      of its hands given life 0 by its owner's word, and no hand death told back; then the owner reaches state 5 and the
      copy follows it with its body swapped (stage 2's condition). In the Gloom run (no kill test), a hand a Link kills
      in either game dies in the other too, by the lines of both games, if one is killed. NOT JUDGED as above.
  - **After a review of stages 2 and 3** (built, before their runs): the life field is the enemy sync's own (en_hp_of
    and hp_write read and write every enemy's life at [[comps+0x2f8]+0x1830]+8), not only the Player's. The form is now
    keyed on the form itself (a copy that started at state 6 with the swarm body kept its default form), made at most
    once in 30 frames and the reset only while BSA+0x24 bit 0x4000 is clear, as ResetForm does. A kind 2 is sent again
    once a second until its owner's kind 1 for that hand comes (one sent as the owner changed reached a game that no
    longer runs it), and an owner given a kind 2 for a hand already dead answers with its kind 1. The death lines give
    each hand's offset from its swarm, so the holder-index pairing can be checked by place; the record gives each
    hand's life. Judged by the record (hand lives, the owner's state 5, the copy's body and form), not by the "died" and
    "given life 0" lines, which a write that kills nothing would print too. Stage 2's condition adds: the copy's form
    reads "Swarm" in the swarm seconds before the spring-out. Known: a hand's own heal calculator (R74 round 5) could
    raise a written 0 again; the record's lives show it if so. Kind 2 is a non-owner's word (as ENM_BLOW), taken only
    by the swarm's owner.
  - **The grab's second run, 2026-11-22: PASS** (build/run-gloom4, e3938bc0 on GPU slot 2 (pair 2) at 59.3 fps in both
    games, free memory 31.3 GB at the claim against the slot's 32; another pair beside it; no FATAL, no hand made by
    name). In each game, the copy's game included, its own hands seated its Link and let it go: A, its swarm a copy
    (14030 to 14042), seated 93 to 121 frames a second, a hold of up to 1,224 frames, its gloom 8 to 36; B, its swarm a
    copy (14044 to 14054), up to 1,347 frames, gloom 40 to 64; B as owner, 1,242 frames (20.7 s), then let go. The
    copies' holds are as long as the owner's, and each ended, so the condition's 15 s was too short a guess: the game's
    own hold runs about 20 s. The copy's form went from the default to "Swarm" at its first follow. Every hand's life
    stayed 250 (none was struck dead). The checker's one finding is a once-a-second difference held two seconds, and the
    audit's an attack effect not shown about a stand-in, both of kinds earlier runs had.
  - **The same hands in the same places** (the lead's condition of 2026-11-22: the tester sees both screens side by
    side). The swarm record now gives each hand's place against its swarm (x y z m, by holder index), once a second in
    each game. **Pass condition, judged in the spring-out run** (written before it): for every second both games record
    the swarm awake (state 2 or later, hands awake), each hand's place in the copy's game against the same hand's in the
    owner's game, the same second, is within 1.5 m at p95 over the run, by holder index. [guess, before the run: it
    fails. Each game's hands run their own AI, each after its own Link, and nothing states their places, so a hand
    that holds A's Link in A holds nothing in B. If it fails, the hands' design is the lead's to choose again: hands
    drawn from their owner's (copies with their own grab of their own game's Link kept, which no AI of theirs ends),
    or each game's own as now.]
  - **The spring-out run, 2026-11-22** (build/run-gloom-spring, 7a0dfa6e on GPU slot 2 at 59.1 and 59.3 fps, the Gloom
    family with TOTK_COOP_TEST_GLOOM_KILL=50; no FATAL, no hand made by name):
    - **Stage 3, a hand's death in every game: PASS.** At 15684 the test gave the owner's (B's) five hands life 0; B
      logged each death and told every game, and A gave its own five hands life 0 the same second (A's record: lives
      0,0,0,0,0 at 15685), none told back. A life of 0 kills a hand natively: the owner sprang out after it. The hands
      came back at life 125 in both games two seconds on, the swarm's own [guess: its re-make at half life]. (A's own
      test fired at 15709 when it ran the swarm again, and B took its word the same second.)
    - **Stage 2, the body and form: PASS.** At 15687 the owner (B) reached state 5 with body 0 and its form reset; A's
      copy followed that second, "body from 1 to 0, its form from Swarm to cReservedDef...", its record body 0 and the
      default form with its owner's. Before it the copy's form read "Swarm" in the swarm seconds (from 15621).
    - **The same hands in the same places: FAIL**, as written down before the run. Over 95 seconds with the swarm awake
      in both games, 475 hand pairs by holder index: p50 6.38 m, p95 13.65 m, max 132.8 m; 5 % within 1.5 m. Each
      game's hands run their own AI after their own Link. The holder-index pairing itself holds by place at the death
      (the same index nearest the same side of its swarm in both games is not shown: the hands were 2 to 12 m apart).
    - check.py's counted findings: the swarm's copy's stutter over 1.5x (its body mostly hidden, moving with its
      hands), its MiasmaArea effect under keys that do not match (as stage 1's), and one stretch of the swarm standing
      with a moving clip in its owner's game.
    - **For the lead:** with each game's own hands, the two screens show the hands in different places; matching them
      means drawing the owner's hands in the other game (their pose stream, or their places stated and put), and then
      a copy's hand cannot let a Link go by its own AI, so its grab of the other game's Link would need its owner's
      release stated (the seat is the Link's Rider, R+0x38; the hand's HoldAttack ends it, R74 round 2). Not built.
  - **The hands as enemies, the lead's design of 2026-11-22** (the hands must match on both screens): the owner's AI
    decides for all its hands, the other player's stand-in a target as a Link; copies drawn from the owner's pose
    stream; a copy hand performs its owner's move through the act layer (coop_enemy_act.c), so its grab of its own
    game's Link happens when the owner's hand grabs that Link's stand-in and ends with the owner's hold. Not for the
    tester's play of 2026-11-22; behind its setting. **R74 round 6 (read), what it needs:**
    - The hold (ExecuteMiasmaTentacleHoldAttack, vtable main+0x37805c8, update main+0x237326c) is a phase machine at
      node+0x80: 14 GrabStart, 15 the reach and catch test, 16 GrabStartCatch, 17 GrabLoop, 18 GrabEnd, 19 GrabFailed.
      It seats no one: it waits for its seat to read ridden, and with none it runs out to GrabFailed. Held, it copies
      the rider's pad block each tick and ends at GrabEnd when a struggle bit counts down [guess: the bit], or at a cap
      of 300 [guess: frames]. No life or heart call is in it: the gloom is the held Link's own [guess].
    - The way in is the hand's ActionSeq MiasmaTentacle_Battle (verbs 129, 130, 193) and its LargeAttack command; none
      of the hand's or the swarm's node classes is on coop_enemy_act_deny.inc.
    - **The stand-in cannot be held as built**: a seat is claimed by the rider's Rider component (main+0x502e60, a
      method of [comps+0x410]), and tools/coop/make_puppet_pack.py leaves the Player's RiderRef out of PlayerPuppet. With
      it kept, the owner's game would claim the hand's seat for its stand-in when the hand's Eat reaches it (the hold
      needs no Player: the sages' variants hold others), and the hold would end at its cap, the stand-in giving no
      struggle input unless the other player's is stated.
    - A copy hand needs TentacleInfo, which its brain's OneShotMiasmaTentacleInitialize sets: it can be set by the
      game's setter main+0x2371a44 (the hand's blackboard, key 0x231c4a98, the kernel slot naming the hand), with the
      hand's link to its swarm and its controller unit's mode 2 [guess that both are needed].
    - Open: what arms the hand's Eat (no node in its graphs: its AS or native [guess]); whether the catch is the shape
      cast of phase 15 or the hit; the no-rider timeout; whether damage ends a hold.
  - **The lead's choice, 2026-11-22: RiderRef on the stand-in**, the owner's game holding its stand-in, the held
    player's struggle stated; behind the pack switch, the pack of the tester's play left as it is. The switch is
    make_puppet_pack.py's own --keep RiderRef, off unless given. Its test pack is built apart, build/romfs-patches-rider
    (a copy of this worktree's romfs-patches, then make_puppet_pack.py --keep RiderRef --out it), told to the games by
    TOTK_ROMFS_PATCHES: it differs from the default only in Pack/Actor/PlayerPuppet.pack.zs.
    - **The switch alone, pass condition** (written before its runs; no Gloom; each one pair, each game at 58 fps or
      more, against the same run with the default pack): (1) the survey's Bokoblin camp, and (2) the survey's Lynel
      place with TOTK_COOP_TEST_RIDE=40,Enemy_Lynel,2 (player 2's Link claims seat 0 of the Lynel; coop_mount.c: the
      other game's stand-in then rides its copy of the Lynel). Pass: no FATAL; sync_audit's kinds and check.py's
      counted findings the same as the default pack's run, or each new one shown to be the runs' spread; in (2) the
      seat claim's line and the mount sync's lines alike in both runs. The horse is not run: horses are off for play
      (play_two.ps1), and mount_horse_3rd.txt needs TOTK_COOP_TEST_MOUNT_PUT, which is gone.
    - **Its runs, 2026-11-22** (each pair the default pack's run then the RiderRef pack's, one slot by the lead's tool;
      both RiderRef runs' games logged the overlay build/romfs-patches-rider checked):
      - **The Lynel seat claim: PASS** (build/rider-ride-off and -on, 59.4 to 59.9 fps, no FATAL): the same one finding
        in both (stood=1, the place's own), the seat claim answered 1 and the Link sat on the Lynel in both, and the
        mount sync's lines alike (the owner's rider 0 to 3, the copy stating it).
      - **The camp: NOT JUDGED** (build/rider-camp-off and -on, 52.4 to 53.8 fps with another pair beside them, under 58).
        For the record: the default pack's run had 2 findings (anim), the RiderRef run's 4 (two places, a stutter, an
        anim, all of enemies at 52 fps), none naming a stand-in. To be run again alone.
  - **R74 round 7 (read):** the hand's Eat is armed by its animation, not a node: the Tongue attack (sensor Punch_R,
    Eat and GuardPierceAll) from a clip's AtCollision event (main+0x42ec98), so a copy hand playing its owner's clip
    arms it itself [the clip not read]. The catch is the seat turning ridden (main+0x1beb324 in phase 15), not the
    cast. The owner's game would seat its stand-in with main+0x502e60(the stand-in's Rider, a link to the hand, 1, 0)
    on the Eat contact; the Link's own path adds only a bit the hold never reads. **But once seated, the hold types its
    rider**: a Player component gives target type 0 (a Link), none and no sage record gives type 6, written to the
    animation as HoldAttackTargetType, which picks the grab clips; what type 6 plays is round 8's. The struggle is a
    word of the rider's Rider block (+0xf8, bit 26 [guess: the escape input]); the release is no get-off in the hold,
    and another game unseats its own Link with main+0xc448c8(its Rider, 1, &0) [read: the signature].
  - **R74 round 8 (read):** a stand-in rider is typed 6 (the check at main+0x2373400 reads the rider's Player component;
    none and no sage record leaves 6), which plays the RaumiGolem grab clips; the hold otherwise runs as for a Link
    (GrabLoop, the struggle or the 300 cap), only type 0 adding a call at GrabEnd (main+0x2b6bb6c, not read). The held
    Link's node is ExecutePlayerReactionEaten (vtable main+0x3798168): its update sets Rider+0xf8 bit 26 when the
    player mashes (main+0x1cfbc70: pad mask 0x3275 or the stick), the bit the hold counts down; its leave gets the Link
    off, main+0xc448c8(Rider, 1, 1). What makes the Player's eaten scheduler leave that node is not read.
  - **The build, by gates** (each gate's run before the next; all behind TOTK_COOP_EN_KINDS, the hands added there, and
    the RiderRef pack, test settings only):
    - **A. The hands are the swarm's synced children.** A hand enters the enemy sync with its swarm (the relation keys
      it by the holder's "MiasmaTentacle" index, the same children in every game; never made by name: a hand cannot
      live without its swarm), and goes with the swarm's owner. In the copy's game it is a copy: drawn from its owner's
      pose stream, run through the act layer (its LargeAttack and the hold node, none on the deny list), its
      TentacleInfo set by the game's setter (main+0x2371a44) from its own swarm's kernel slot, as its AI would. Gate:
      the hands' places within 0.3 m p95 copy against owner by holder index (the swarm record's offsets), no FATAL.
    - **B. The owner holds the stand-in.** With the RiderRef pack, when the owner's hand's Eat reaches the other
      player's stand-in in phase 15, the owner's game claims the hand's seat for it (main+0x502e60), sets the hand's
      animation HoldAttackTargetType to 0 so the Link clips play and are streamed (the node's own type is left: type 0
      would also make the GrabEnd call meant for this game's player), and at the hold's end unseats it
      (main+0xc448c8(its Rider, 1, 1)), the stand-in having no node of its own to.
    - **C. The struggle stated.** The held player's game, while its Link sits on a hand (Rider+0x38 1, the mount a
      MiasmaTentacle), sends its Rider+0xf8 bit 26 each frame it is set (the swarm message, a new kind); the owner's
      game ORs it into the stand-in's Rider+0xf8 before the hand's update.
    - **D. The copy's grab follows its owner's.** In the held player's game the copy hand's hold node runs by the act
      layer, its Eat armed by its streamed clip, its own Link seated by that Link's own AI; when the owner's hold ends,
      the copy's game ends its Link's ride by the eaten node's own call if it is still seated.
    - **Gate A's first run, 2026-11-22: FATAL in both games** (build/gate-a, 0448d038, with the act layer on for the
      hands): an access violation reading 0x20 in f_7002375b00, a hand action's enter (main+0x2375b00). It calls the
      hands' action-base enter (main+0x2370c30), which returns at once when the hand has no TentacleInfo, then reads
      [[node+0x50]+0x20] with node+0x50 never set [read]. A copy hand has no TentacleInfo (its brain's
      OneShotMiasmaTentacleInitialize sets it, round 2), so the act layer may run no hand action until it is set; that
      moves to gate D. Gate A runs again without the act layer for the hands (the survey place Gloom-hands), its
      condition the same: the places and no FATAL.
    - **Its second run, 2026-11-22: FATAL again in both games** (build/gate-a, without the act layer; 49.9 and 45.2
      fps): the same read at main+0x2375b00, right after a copy hand was taken over ("thinks again"): its own AI then
      ran its actions with no TentacleInfo, its Initialize having run in no game for it. The relation keyed all five
      hands in both games by their holder index, and none was made by name. So the copy hands' TentacleInfo is set
      while they are copies (coop_enemy_copy.c hand_tinfo, 9bac9e19), before any take-over, and gate A runs a third
      time with it.
    - **Its third run, 2026-11-22: FATAL in the owner's game** (build/gate-a, d34cb6db, 58.0 and 57.4 fps): the copy's
      game ran (its hands copies, none made by name: its re-make of each was refused, "not made by name"), and the
      owner's game crashed at the same read when the sync let its own hands think again after their swarm woke: the
      sync's stop and restart of an owned hand skips the Initialize its game's own wake runs, and no line said the copy
      hands' TentacleInfo was set (the setter ran only for copies, and said nothing when it found nothing). Now it runs
      for every hand in the sync, owned or copy, before its calc, and says why when it sets nothing. The camp pair of
      the RiderRef switch ran again (build/rider-camp2-off and -on) at 55.3 to 56.9 fps, under 58, so NOT JUDGED again:
      life findings 1 and 2, one other family's in the RiderRef run, none naming a stand-in.
    - **Its fourth run, 2026-11-22: no FATAL; the hands' places match, their drawn bones do not** (build/gate-a,
      af8a5468, 59.2 and 59.4 fps). Every hand's TentacleInfo was set in both games ("taken", the owner's hands too),
      none was made by name, and their lives matched between the games (234, 210, 250, 246, 250). Each hand's root
      followed its owner's: error p95 0.02 to 0.03 m at a lag of 70 to 80 ms, and the swarm record's places by holder
      index p50 0.10, p95 0.57 m (once a second, unpaired in time), all within 1.5 m. But check.py's drawn pose, nearly
      every frame streamed, has each hand's bones 0.67 to 5.07 m off its owner's at p95 (the swarm's own 0.007 m), and
      1 to 5 m in the 3 s after each change of owner: its 21 counted findings are these. So something moves a hand's 34
      bones after the stream puts them in the copy's game [guess: a physics chain or its own IK on the tentacle, as
      research enemy/verify/09 guessed]. Gate A fails on the drawn pose; what drives a hand's bones is the next read.
    - **R74 round 10 (read):** nothing native bends a hand after the put: its IK (Tentacle_End to Arm_End, driven by the
      hold and its utility node), its three LookIK nodes, its ragdoll chain read-back and its slope fit all run inside
      the model phase, before the records and the push; the swarm's per-hand bodies hold a hand only at its root. The
      run itself shows the copy draws exactly its put (its model-phase bones against its drawn ones, 0.0000 m), and is
      worse while the owner draws the hand (p95 5.0 m against 2.0 m). **The question for its run** (written before it;
      the Gloom-hands place with TOTK_COOP_EN_TEST_REBUILD=1, coop_enemy_pose.c rebuild_test): in the owner's game, do a
      hand's drawn finals equal the finals its push builds again from its own records ("owner"), and from the records
      as the copy gets them ("sent")? If "owner" differs, the owner draws a stage after its push (the stream must read
      later); if "owner" agrees and "sent" differs, the pack loses the hand's pose; if both agree, the copy's put or
      its unit is the place ("copy"). Answered when each kind logs a hand at least 5 times.
    - **Its run, 2026-11-22** (build/gate-a-rebuild2, c04c3a6b, one slot by the lead's tool, 43 fps in both games:
      under 58, so gate A is not judged by it; build/gate-a-rebuild before it is void, another pair's two games joined
      its relay): **answered, and none of the three is the place.** Each game draws exactly the finals its push builds
      from its records: "owner" 0.000 m at every bone in 125 of 125 lines, "copy" 0.000 m in 126 of 126, and "sent"
      (the owner's pose packed, put and built again) within 0.020 m at p95. The copy's frames show where the gap is
      made: its probe bones step a median 0.27 m from one frame to the next (the owner's own 0.03 to 0.05 m) but only
      0.07 to 0.09 m over two, so it alternates between two poses frame by frame; and each copy hand is nearest its own
      owner's hand, never another's, so the relation pairs them right. The alternation is the stale pose's ease
      (TOTK_COOP_EN_POSE_EASE=1, coop_enemy_pose.c en_pose_phase): the stream's share steps 0.875, 1, 0.875, 1 and never
      holds 1, and on each 0.875 frame an eighth of the copy's own clip pose and its own model matrix is drawn; a hand's
      own clips, with no act layer and no brain at gate A, stand metres from its owner's pose, so that eighth moves its
      bones 0.3 to 2 m. Its cause is the one main's 08a7529b fixed (the share stepped down while it and its target were
      both 1), not a target that flaps: after the share first reaches 1, every copy in both games reads 1 and 0.875 in
      strict turns (1122 and 1124 frames in A, 1159 and 1159 in B), below 0.875 in 1 or 2 frames and 0.875 twice running
      once; a target that fell to 0 on the frames T passed 33 ms would also give runs and lower shares. (The first
      reading of this run blamed the fixed 33 ms against poses 25 to 58 ms apart; T stands between two poses held, so
      its staleness is 0 there.) Gate A runs again on a build with 08a7529b.
    - **Gate A's fifth run, 2026-11-22** (build/gate-a5, 14b3bd05 with main merged, so 08a7529b's ease; one slot by
      the lead's tool; A 57.6 fps, B 57.9, a hair under 58, so not judged on timing): no FATAL; the ease holds 1 on
      every copy hand (1162 of 1162 frames in A, 97 of 97 in B) and the flicker is gone (a copy's probe steps 0.06 m
      a frame, 0.11 over two, 0.17 over three: smooth), but every copy hand still stands p95 2.3 to 2.5 m off its
      owner's, the copy in A a median 1.0 m off at every lag from 0 to 0.67 s: a steady wrong shape, not a lag. Each
      copy hand is nearest its own owner's hand. **The suspect: the bones' scale.** A hand's records animate scale (floats
      4..6) up to 0.67 off 1 in the owner's game, and the stream sends none by default (TOTK_COOP_EN_POSE_SCALE, off
      since the Bokoblin camp's single run, PLAN.md "Scale streamed: worse"), so a copy hand's bones keep its own clips'
      scale (0.25 to 0.52 off 1 in the skeleton lines) along a 34-bone chain [inferred: that floats 4..6 are the scale
      the build applies is R69 5's reading].
      - **The question for its run** (written before it): the Gloom-hands place with TOTK_COOP_EN_TEST_FLIP=scale,10
        (the scale streamed and not by turns of 10 s in both games, judged apart by check.py), on main merged at net
        version 34: is a copy hand's drawn pose p95 within 0.3 m while the scale is streamed, and over it while it is
        not? Both games at 58 fps or more for the gate's own verdict; the flip's two halves compare within the run
        whatever the rate.
      - **Its run, 2026-11-22: answered, the scale** (build/gate-a-scale, 66120076 with main merged at net version 34,
        one slot by the lead's tool, 59.6 fps in both games, no FATAL). Streamed frames, each copy hand in each game,
        p95: with the scale streamed 0.022 to 0.062 m (5 to 20 of 275 to 1,450 frames over 0.15 m); without it 0.56 to
        5.19 m (44 to 1,230 of 123 to 1,532 over 0.15 m). So with the scale streamed the hands' drawn pose meets gate A's
        0.3 m at p95 in every hand and both directions; without it none does. The run's own FAILs are the off halves and
        four changes of owner (0.72 to 3.15 m in the 3 s after each, which spans both halves). Gate A's pose condition is
        met with TOTK_COOP_EN_POSE_SCALE=1; it stays off by default on one Bokoblin camp run judged between two runs
        (Second run above), so the next run is the same flip at the Bokoblin camp, to judge it within one run there.
        - **The question for that run** (written before it): the survey's Bokoblin place with the pose settings of
          that run (TOTK_COOP_EN_POSE_ALL, PREPUSH, MODELROOT, EASE and TEST_POSE=1) and TOTK_COOP_EN_TEST_FLIP=scale,10,
          one pair alone at 58 fps or more: are the camp's copies' streamed frames over 0.15 m and their p95, with the
          scale streamed, within the spread of the two halves of a flip that changes nothing (prepush: 4.5 % on, 3.6 %
          off), or worse? Within it, the scale goes on by default; worse, it goes on for the kinds that animate it
          past 0.3 off 1 and the camp's own cause is read.
        - **Its two runs, 2026-11-22: NOT JUDGED on the rate, alike in both** (build/scale-flip-camp and -camp2,
          81d3aaf9, one slot by the lead's tool with another pair on the other slot; 53.0 and 53.7 fps, then 55.9 and
          56.2; no FATAL). Streamed frames over 0.15 m, the camp's 19 to 20 copies together: scale streamed 120 of
          16,158 (0.74 %) and 48 of 12,122 (0.40 %); not streamed 89 of 12,677 (0.70 %) and 75 of 16,705 (0.45 %). The
          copies' p95s' median 0.021 m streamed against 0.032 m not, in the second. Two copies read worse streamed in
          the first (a Moriblin_Junior p95 0.218 against 0.028 m, a Bokoblin_Junior 0.173 against 0.066 m) and not in
          the second. Within the spread of a flip that changes nothing in both runs; the 58 fps condition is unmet in
          both.
        - **The lead's word, 2026-11-22:** no default change today and no further camp run; TOTK_COOP_EN_POSE_SCALE=1
          goes into the tester's play settings with the rest, that play the judged run, the defaults moving together
          after it. The Gloom places carry it from now on.
    - **Gate B, built** (coop_enemy_swarm.c; TOTK_COOP_EN_SWARM_HOLD=1, the survey place Gloom-hold, with the RiderRef
      pack given as TOTK_ROMFS_PATCHES). An entry hook on the hold's update (main+0x237326c), for a hand this game runs:
      before it, in phase 15, a stand-in whose SensorHit received-contact list holds this hand's contact with the flag
      the Player's AI tests (entry+0x1b2 bit 5, round 9 3) is seated as that AI seats its Link (main+0x502e60, its Rider,
      the contact's link, kind 1, seat 0); after it, while the hand holds a stand-in, its animation's
      HoldAttackTargetType is written 0. The stand-in is put off (main+0xc448c8(its Rider, 1, 1)) at phase 18 or 19, when
      the hold's update has not run for 4 frames (a death, the swarm's sleep or its spring-out never reach 18), or when
      the hand is no longer run here (each hand's pre-calc looks). And the hand-over offers no swarm while one of its
      hands is in phases 14 to 18 (coop_enemy.c handover), as it offers no lifted enemy. Checked before the build
      [read]: the stand-in keeps SensorHitRef (make_puppet_pack.py's PLAYER_ONLY does not name it); the seat hooks
      (coop_mount.c, coop_ent_id.c) refuse only horses and this Link on a stick; the RiderRef pack differs from main's
      default pack only in PlayerPuppet, and that pack and its tools are unchanged since 2026-11-17 (a comment).
      - **Seen in gate A's runs, for C and D:** a game's own Link is seated on a hand while its swarm is a copy there
        (build/gate-a5: A seated in 20 of its 54 copy seconds, a hold up to 1,341 frames; gate-a-scale 6 of 60), with no
        act layer: so a copy hand's contact already seats this game's Link, by that Link's own AI, and nothing of the
        copy's ends it but the Link's own eaten node [inferred: the longest run counts across a change of owner].
      - **Pass condition for B's run, the owner's side** (written before it; the held player's half is C and D's): the
        Gloom-hold place with the RiderRef pack, one pair alone, each game at 58 fps or more: in a game that runs the
        swarm, at least one hand's phase-15 catch seats the other player's stand-in (its line "sits on"), that hand's
        hold goes on to 16 and 17 (not 19), and the stand-in is put off within 10 frames of the hold's 18 or 19 or its
        stop ("is off"); no stand-in held over 25 s; no FATAL; no hand made by name; no hand-over of the swarm while a
        hand is in phases 14 to 18. NOT JUDGED when no hand's Eat reaches a stand-in (no "reached" line) or a game ran
        under 58 fps. What the held Link and its copy hand show in the other game is logged, not judged.
      - **Its first run, 2026-11-22: NOT JUDGED, the stand-in has no Rider** (build/gate-b1, 8e0eb383, one slot by the
        lead's tool, 57.1 fps in both games; no FATAL; both games logged the RiderRef overlay checked and its
        PlayerPuppet added). Every catch window in both games found the other player's stand-in with [comps+0x410] 0
        ("no Rider (the default pack)"), so nothing was seated, and no "reached" line. The pack does keep RiderRef (its
        ActorParam has 35 components, RiderRef among them, against the default's 34), so the stand-in's Rider is not
        made, or not at that slot: why is R74 round 11's read. The hook itself ran as built: the owner's hands' holds of
        their own game's Link logged their phases (A: 15 to 16 three times, 15 to 19 ten; B: 15 to 16 five times, 17 to
        18 three), and a phase 20 the read did not list, A's holds going 17, 20, 17, 20 and 20 to 18 [guess: the
        struggle's step]. The Rider pack's camp pair (build/rider-camp-off2 and -on2, the same batch) ran at 54.1 to
        54.3 fps: again under 58, not judged (the default pack's run 1 finding, arm-missed; the Rider pack's 2,
        stutter).
      - **R74 round 11 (read), why: the stand-in is not PlayerPuppet.** The games make each other player's stand-in
        from the character sets (tools/coop/charmod.py sets, the mod zz-coop-characters in the mods folder): this run's
        was PlayerPuppet_LnkV ("stand-in PlayerPuppet_LnkV" in both logs), whose ActorParam has 34 components and no
        RiderRef, charmod.py dropping its own PLAYER_ONLY list with no switch. The overlay's PlayerPuppet, with RiderRef,
        was never made. So **the RiderRef switch has not been in any run yet**: the switch-alone runs above (the Lynel
        seat claim's PASS and the camp pairs) ran the same LnkV stand-in in both packs, and say nothing of it. The
        Rider's component is made from RiderRef alone, its slot comps+0x410 the same for every actor (the registry's
        index 107 plus the engine's 23 slots, as Ridable +0x408, PlayerRef +0x3a8, SensorHit +0x428), with no test of
        category or Player component in its factory or the component loop [read]; whether its own setup takes an
        actor without PlayerRef or LifeRef is not read, and a run shows it.
      - **The switch where the stand-in is made:** charmod.py sets takes --keep as make_puppet_pack.py does (none
        unless given; without it the sets come out byte for byte as the play's, checked against build/v143/mods). The
        test set is built apart, build/mods-rider (charmod.py sets --mods build/mods-rider --keep RiderRef; its
        PlayerPuppet_LnkV has 35 components, RiderRef among them), and given to the games as TOTK_MODS_DIR. The
        switch-alone runs (the Lynel seat and the camp, against the same runs without it) are owed again with it.
      - **Its second run, 2026-11-22: PASS on the owner's side** (build/gate-b2, 7cd72cde, the test sets by
        TOTK_MODS_DIR (both games: "1 folders in" build/mods-rider), one slot by the lead's tool, 58.3 fps in both
        games, no FATAL, no hand made by name). The stand-in's Rider is made (so its setup takes an actor without
        PlayerRef or LifeRef). 16 holds of the other player's stand-in, 14 in A and 2 in B, each from the hand's Eat
        contact in the stand-in's list (1 contact each) with the seat claim answering 1 and the stand-in sitting on the
        hand; every hold went on to 16 and 17, none to 19; 12 ended at the hold's GrabEnd, the stand-in put off the same
        frame, and 4 by the 4-frame stop rule (the stand-in already off the hand in 3 of them), all within 10 frames;
        the longest 150 frames, none near 25 s; no swarm offered while a hand held. The run's two findings are a
        change of owner of a hand (the old owner's view 2.15 m back) and one once-a-second difference.
        - **Open, for C:** the stand-in's holds are short, 23 to 150 frames (0.4 to 2.5 s), against a Link's own of
          about 1,200 frames in the earlier runs, and the stand-in left the hand by itself in 3 of the 16. What ends
          them early is not read: the hold ends at GrabEnd when its struggle bit counts down (round 6, the rider's Rider
          +0xf8 bit 26 [guess]), so the stand-in's own Rider word may read as a struggle. Gate C makes that word the
          held player's own: the bit set while that player mashes, and clear otherwise.
      - **The switch alone, with the switch, 2026-11-22: PASS** (each pair the play's sets then the test sets by
        TOTK_MODS_DIR, f135257f, one slot by the lead's tool, 59.6 to 59.9 fps in all four runs, no FATAL; both games
        of each test run read build/mods-rider):
        - **The Lynel seat claim** (build/rider3-ride-off and -on, TOTK_COOP_TEST_RIDE=40,Enemy_Lynel,2): the seat claim
          answered 1 and B's Link sat on the Lynel in both, the mount sync's lines alike (the owner's rider 0 to 3, the
          copy stating 3 then 0), and each run's one finding the same, a once-a-second difference held two seconds.
        - **The camp** (build/rider3-camp-off and -on): the sync audit "no mismatches" in both. check.py's counted
          findings: the play's sets 2 (a copy standing with its owner's stand, life), the test sets 6 (stutter over
          1.5x of three Bokoblins, an arming under 95 %, a 1.20 m step at a change of owner, life). None names a stand-in,
          and each new kind is in runs without a Rider on any stand-in: stutter over 1.5x in build/rider-camp-on2 (two
          Bokoblins, the same Dark among them), the arming in rider-camp-off2, the step at a change of owner in
          gate-a-rebuild2. So the switch changes nothing these runs judge [inferred: one run a side; the kinds are of
          enemies, the stand-in's Rider seated nowhere in a camp].
    - **R74 rounds 12 and 13 (read), what ends a hold.** The hold counts its struggle at the top of each tick: once a
      delay (node+0x88, HoldAttackWaitGachaFrame) has run out, each tick the rider's Rider word +0xf8 has bit 26 steps
      node+0x8c (HoldAttackGachaFrame) down, and at 0 it goes to 18. In GrabLoop (17) it also ends at a cap (node+0x84
      over 300), at a struggle tick (to 20, GrabStruggle, and back to 17 when its clip ends), when the seat no longer
      reads ridden, and, **for any type but 0, by the hand's distance to its catch point** (within 1.8 m across, or
      10.5 m or more off with node+0x84 over 10): the cause of the stand-in's short holds. A rider's Rider word is
      cleared every frame by its own update, and nothing sets bit 26 on a stand-in. Type 0 besides skips those ends,
      plays the rumble main+0x2b6bb6c at GrabEnd (its handle unused by its caller), and writes three hand-blackboard
      keys once a catch (IsEnableAttackPos, AttackPos, AttackDir) whose one reader is the swarm's census (main+0x1bbc9fc):
      it names the holding hand in kernel+0x11c, so another hand whose seat is not ridden ends its hold, and stops the
      swarm body's chase past 7 m of AttackPos, as with a Link; it reads the rider's Rider record with null checks, and
      nothing of the camera, sound, HUD, Player or Life reads them. The hold's enter always starts at 14 and resets its
      counters; the node keeps no rider link, reading seat 0 each tick. The lead's word, 2026-11-22: type 0 for a
      stand-in's holds, the rumble skipped in the owner's game only (the held player's own game plays it from its own
      hold, gate D), the keys read first (round 13), the hold's length judged against a Link's in the same run.
    - **Gate C, built** (coop_enemy_swarm.c, ENM_HOLD 99, latest-only). The owner states each hand's hold every frame
      it holds a stand-in and 30 frames after (kind 1: whom it holds, its phase); a game whose own player a hand holds
      answers each frame with whether that player mashes (kind 2, to the hand's owner: the Player's own test
      main+0x1cfbc70 on its Link; TOTK_COOP_TEST_MASH=<a>,<b> answers "mashes" from a to a + b s into the hold for a
      scripted run); before each of the hold's updates the owner sets or clears bit 26 of the stand-in's Rider word by
      the freshest answer under 100 ms, and sets the node's type to 0. The rumble is skipped in this game during a
      stand-in's hold (an entry hook on main+0x2b6bb6c, its return main+0x2373768). Each hold's length from its catch
      (16) to its 18, 19 or next 14 is logged, a stand-in's or this game's own Link's.
      - **Pass condition for C's runs** (written before them; the Gloom-hold place with the test sets, one pair alone,
        each game at 58 fps or more): (1) without the mash test, the stand-in's holds last as this game's own Link's do
        in the same run (their median lengths within a quarter of each other, or both ending at the cap), every
        stand-in GrabEnd with the rumble's "not played here" line, and the held player's game logging "held by" each
        hold and "let go" after its end; (2) with TOTK_COOP_TEST_MASH=3,60, the stand-in's holds end at GrabEnd after
        frames with its player's mash (the let-go line's count over 0), their median shorter than in (1), the Links'
        own holds as in (1). Both: no FATAL, no hand made by name, no swarm offered while a hand holds. NOT JUDGED with
        no stand-in hold or under 58 fps.
      - **Its first two runs, 2026-11-22: NOT JUDGED** (build/gate-c1 and -c2, 4b6a0e83, the test sets, one slot by the
        lead's tool; 52.1 to 56.0 fps, under 58; no FATAL). What they show:
        - **The struggle reaches the hold.** In c2 (TOTK_COOP_TEST_MASH=3,60) one stand-in hold took 61 frames of its
          player's mash and ended at its GrabEnd after 253 frames, the stand-in sitting on the hand to then, and its
          rumble was not played in the owner's game ("not played here").
        - **The stand-in leaves the hand by itself.** Every other stand-in hold, 7 in the two runs, ended by the
          4-frame stop rule with the stand-in already off the hand, 96 to 184 frames after its catch and before any mash
          (the mash test opens at 3 s); none ended by distance any more, the node at type 0. This game's own Link's holds
          in the same runs: 458 to 2,784 frames.
        - **R74 round 14 (read), the order was the other way:** in all seven the hold node stopped itself first, still in
          GrabLoop, and the stand-in came off after (no 17 to 18 line; the hand's next phase is a new 14, and six of the
          seven go on to the hand's Disappear clip). In the five with a brain line after, the hand's brain verb went from 12
          to 31 at the stop, where a Link's hold keeps 12: the hand's own AI left the hold. And the held stand-in, placed
          and snapped every frame at its owner's place (its owner's Link stood free in its own game, not seated: gate D is
          not built), dragged its hand 15.6 to 29 m in three holds, against 0.1 to 3.7 m in a Link's. The hold's node ends
          itself past 20 m of its catch point. So the stand-in is now left to the seat while it sits on a hand here
          (f35abf70: no placement, no snap); why the hand's AI leaves verb 12 is round 15's read.
        - **R74 round 15 (read), why the AI leaves:** verb 12 is LandBattle, 31 MoveToSafePosition, whose only action is
          a Warp (the hand's Disappear). Its one setter is brain node 167, under a test of the hand's blackboard bool
          IsFarFromSwarm, looked at every tick; the bool's one writer is the hand's own utility (main+0x2375b6c), on its
          round-robin turn in verbs 12 and 7: far is the hand over 20 m from its swarm or a ground ray between them hit,
          counted up while far until over 60. Nothing in the chain tests a Player, a Life, the target or the rider. What
          differs is where the hand is: in a Link's holds it stays within about 2 m of its swarm's height and 8 m of it;
          in the five stand-in holds that warped it sank 2.7 to 4.2 m under its swarm (one already in GrabStartCatch),
          and two ended 25 m out; the one stand-in hold that lasted kept the hand above it. Holding IsFarFromSwarm false
          would hide that and leave the hand where it should not be, so the next read is why it sinks (round 16).
          Seen too: once the hand is out of the hold with its seat ridden, its utility sets the seat's bit 0 each tick,
          which the Rider's own pass then takes the rider off by [inferred: a RiderParam byte not read], the stand-in's
          let-go after the warp.
        - **R74 round 16 (read), what places a holding hand:** the hold aims the hand's tip (an IK target, not the
          actor) at its catch point, made once a seat from the rider's position-calculator point ([[rider+0x228]+0xe0],
          its kind-4 vec3 at +0x38, the Player's TentacleHoldPositionData on Spine_2 [inferred]; NaN unset, and then the
          hold stores the world origin) pulled back along a ray from the hand; the hand actor is put at its swarm's
          per-hand root plus CurrentDiffGroundHeight, eased toward TargetDiffGroundHeight, a 5 m cast down under the root
          clamped to -4 to 0. The deepest sinks (-4.17, -4.23 m) are that clamp; nothing in the cast reads the rider, so
          why only stand-in holds sink is not read (the cast's filter, the hand controller's flags). The 25 m drifts fit
          the old placement, which pushed the held stand-in 11.8 m sideways in one catch. Next run (once the tester's play
          is over): the Gloom-hold place on f35abf70 and its test log (every 15 frames of each hold, a stand-in's and a
          Link's: the rider point, the catch point and height goal, the hand's and swarm's places, both ground diffs), to
          read the sink with the stand-in left to its seat.
        - **The place log's run, 2026-11-22** (build/gc-diag, aaa709dc's exe with the RiderRef test sets by an absolute
          path, one slot; 54.9 and 55.9 fps, a diagnostic, not judged; the first try that night held no stand-in: the
          sets' relative path was read from each game's own folder, now made absolute by run_pair.ps1). Two stand-in
          holds, 125 and 262 frames, each ended by the stop rule with the stand-in already off. **The sink read:** both
          ground diffs stood 0 in every line, stand-in's and Link's, so the height goal is not it. In the stand-in's holds
          the rider's place stood still to 0.02 m for the whole hold, at the place of the catch, while the hand went from
          its swarm's height to 2.6, 4.1, 4.7, 5.2 m under it (A) or 0.7 to 2.2 m (B); in this game's Link's holds the
          Link rose 1.3 m onto the hand and moved with it, and the hand stayed at its swarm's height. So the seat moves a
          Link and not the stand-in: a stand-in's own update does not run, the game's per-frame placement of a seated
          rider (main+0x2af936c, the seat bone times the bind's local matrix, research animals/D-rider-attach) is part of
          it, and the hold, aiming the hand's tip at a rider that does not come, pulls the hand down to it. **Fixed (not
          yet run):** a stand-in held by a hand here is put each frame where the seat would put a rider, the hand's seat
          bone as drawn times its ModelBind's local matrix (coop_mount.c coop_mount_bind_matrix; coop_players.c places
          and snaps it there, with no velocity of its own), not left to a seat that never moves it.
        - **Gate C's judged runs, 2026-11-23: FAIL** (build/gc-cap with TOTK_COOP_TEST_MASH=999,1 and build/gc-mash with
          3,60; 871bac23, the RiderRef test sets, one slot, 59.6 to 59.9 fps, no FATAL). The sink is gone: in every stand-in
          hold the hand stayed at its swarm's height (-0.37 m) with the stand-in on its seat bone. (1) The cap run: of the
          stand-in's four holds two ended at their GrabEnd after 678 and 608 frames, as this game's Link's did (623 to 641,
          one 2,792), each with its rumble "not played here" and the held game's held and let-go lines; two stopped after
          181 and 185 frames, the hand's brain at verb 31 (MoveToSafePosition) and its Rider taken off by main+0xc448c8
          from main+0x4689f4: the median 397 against 632, not within a quarter. (2) The mash run: three of four stand-in
          holds ended at their GrabEnd after 241 to 246 frames, 60 to 66 of them with the held player's mash, shorter than
          the cap run's, as asked; one stopped at 128 frames as in (1). What still differs: in the stopped holds the hand
          stood 9 to 10 m off its swarm, which had crawled 8 m away from it during the hold (A: the swarm from 132.2 -947.9 to
          133.5 -955.9 while the hand held at 126 to 131 -946 to -953), where in a Link's hold the swarm came to its hand
          (127.4 to 120.9, 2 to 6 m off). The far test is a 20 m distance or a ground ray from 1 m above the hand to 1 m above
          the swarm (research R74 round 15), so with the swarm that far the ray meets the ground. Why the swarm leaves a
          hand holding a stand-in and comes to one holding a Link is the next read (R74 round 17: what moves a swarm during
          its hand's hold, and which target it follows).
        - **What carried the hand off (2026-11-23, research R74 rounds 17 to 21, the logs of build/gc-bodies, gc-groups,
          gc-dyn):** the swarm walks the same way in both kinds of hold (its kernel's goal 9 m off the catch, round 17), the
          hand's root springs to the kernel's body, which stands where the swarm does, and no joint ties a hand to its
          rider (rounds 18, 19). What differed was the stand-in's body: static (motion type 0, which the mod asks of a
          stand-in every tick) and teleported onto the seat every tick, its +0x68 word 0x04001444, where a held Link's is a
          dynamic body active in the world, 0x9404 as the hand's own, which nothing writes in the hold (round 21). An
          infinite mass put inside the hand's tip each step the solver could only resolve by pushing the hand, carried at
          3 to 16 m/s round its rider until the far test tripped. **Fixed:** a held stand-in's body is dynamic and brought to
          its seat by its velocity (coop_players.c held_follow), not teleported (f6f4a40f; on by default since the A/B run
          build/gc-dyn, 59.8 fps: dynamic, the body read 0x9404 and the hand rested at 0.04 and 0.08 m/s in the two holds that
          ran to their GrabEnd, one of three stopping at 126 frames with the hand still converging; static, 3.3 and 5.0 m/s).
          TOTK_COOP_TEST_HELD_DYN=0 gives the static body again. Gate C's judged runs come next.
        - **Gate C's judged runs again, 2026-11-23: PASS** (build/gc-cap2 with TOTK_COOP_TEST_MASH=999,1 and build/gc-mash2
          with 3,60, 300 s each; fa4f017a, the held stand-in's body dynamic; the RiderRef test sets; one slot, 59.8 to 59.9
          fps; no FATAL; no hand made by name). (1) The cap run: of the stand-in's 11 holds, 10 ran to their GrabEnd after 623
          to 663 frames, as this game's Links' (623, one 2,285): the medians 623 and 623; each GrabEnd with its rumble "not
          played here", and the held game logged 11 "held by" and 11 "let go". (2) The mash run: 4 of 5 stand-in holds ended
          at their GrabEnd after 241 frames, 60 of them with the held player's mash, shorter than the cap run's; the Links'
          own holds 623 as in (1). Left: one hold in each run still stopped early (361 and 94 frames, the hand's brain at
          verb 31), where no Link's hold did in these runs; the survey's counted findings of the place (fx, arm-missed and
          "other", the hands' effects and arms) are the hands' sync's, not the hold's, and stay with step 4 of the plan to
          done. **The early stops, read from the logs (the lead's ask):** each fell as its game's world stood. In gc-cap2 A the
          hold stopped at 63447.14 s (session clock), and the next lines are "this Link is paused (clock still 0.15 s)" and
          the swarm "offered (this game's world stands)" at 63447.7; in gc-mash2 B it stopped at 63838.33 and the swarm was
          offered on the stand at 63838.74. The hand's update did not run in the stand, and the table's rule (a hold whose
          update has not run for 4 frames lets its stand-in go) ended the hold, 0.4 to 0.6 s before the stand's offer handed
          the swarm to the other game. So they are step 3's case, a hold meeting a change of owner, ended cleanly with the
          release stated (the held game's "let go" lines), not the hand's own AI; none of the other offers fell inside a
          hold. Step 3 decides whether a short stand should keep the hold instead.
        - Two faults of the build, since fixed (not yet run): the held player's game kept its "held since" per thread, so
          it logged each hold's "held by" three times (the hands' pre-calc runs on more than one thread), now per hand
          under the table's lock; and the rumble skip was keyed on the hold still holding its stand-in, which the let-go
          of a hold not ended by the struggle clears one update before its GrabEnd's rumble, now on the hold having
          caught a stand-in, to its next GrabStart. The table holds 16 hands (this game's and its copies).
        - Not a baseline: without the mash test the held player's game answers by its pad, and a scripted Link's
          buttons may read as a mash; a run with the test set never to open (TOTK_COOP_TEST_MASH=999,1) is the cap run.
    - **R74 round 9 (read):** main+0x2b6bb6c is a controller rumble ("Middle"), for the held player's own game only,
      which runs it itself; the owner's game needs nothing of it for its stand-in. The hold writes HoldAttackTargetType
      by a call on the hand's animation player (G = [[[[hand+0x228]+0x40]+0x18]+0x18], the object at [G+0x40], its
      slot +0x30, the key as a string, the value a u32), and rewrites it every tick while its node's type is 6: for the
      stand-in it is written to 0 every frame between the hand's update and its animation's. The Eat on the stand-in is
      in the stand-in's SensorHit received-contact list ([[comps+0x428]+0x50], 0x1c0 entries, the attacker's link at
      +0x78 or +0x60) [inferred: the puppet keeps SensorHitRef].
    - **Gate D, built (research enemy/gaps/R75 rounds 1 and 2; the lead's word of 2026-11-22: the held player's own Link
      in its own eaten reaction).** Seating the held player's Link with the ride call does not reach the eaten node: the
      only way in is the Player's reaction selector, its slot 39 (main+0x883c3c), whose Eaten decision main+0x2785b7c
      claims the seat itself from a fresh Eat contact on a frame with a hit, sets Player +0xb00 bit 0x20000 (the eaten
      node's enter needs it) and picks the selector's Eaten child [read]. A copy hand's own Eat contact would catch by
      the held game's geometry, a network delay late or where the owner missed, with nothing on the copy to end it. So
      (coop_enemy_swarm.c, "Gate D"): at slot 39's entry, while the owner's ENM_HOLD kind 1 names this player and this
      Link sits on nothing, the claim on this game's copy of that hand, the bit and the pick (main+0xd3c800); at the
      Eaten decision's call (main+0x2785274), a copy hand's Eat refused; when the word ends, main+0xc448c8(Rider, 1, 1).
      The mount sync's claim of an entry this game's actor sits on leaves a MiasmaTentacle to its owner (coop_mount.c
      coop_mount_claim). ENM_HOLD 99 is not on main yet: it needs a net bump at the merge. On its own setting,
      TOTK_COOP_EN_SWARM_HELD=1 (with SWARM_HOLD), so gate C runs without it.
      - **Pass condition for D's runs** (the lead's word, 2026-11-22; written before them; the Gloom-hold place with the
        test sets and TOTK_COOP_EN_SWARM_HELD=1, one pair alone at 58 fps or more, against the same run without it):
        (1) for each stand-in hold the owner's game logs (its "Eat reached" line, sits on), the held game's Link is
        put on its copy of that hand and its reaction picks Eaten within 10 frames (the session clock of both logs;
        this is the measure of the selector running every frame while held), and taken off within 10 frames of the
        owner's let-go; (2) no stand-in hold the owner did not state: every "put on" line follows an owner's "Eat
        reached" for that player; (3) a hit while held: each pick the held Link's reaction makes while on a hand is
        logged ("reaction picks child"), and none is HugeHit before the owner's let-go, the owner's hand's phase at
        that time logged in its own game; (4) the gloom rising on the held Link only (the held game's gloom values
        while held, the other Link's flat in those seconds; the fields from R75 round 3); (5) no FATAL, no hand made
        by name; (6) one "put on" line per stated hold (the hook tries up to 5 times: more than one is a hold broken
        and taken again, a fail). The control (without the setting) shows the held player's Link free in its own game
        while the owner's stand-in is held. NOT JUDGED with no stand-in hold or under 58 fps.
      - **Gate D's run, 2026-11-23: PASS** (build/gd-held, fa4f017a with TOTK_COOP_EN_SWARM_HELD=1 and the cap setting, the
        RiderRef test sets, 300 s, one slot, 59.7 fps in both, no FATAL, no hand made by name; its control is gc-cap2,
        where the held player's Link stayed free in its own game). (1) A held B's stand-in five times; each time B's Link
        was put on B's copy of that hand and its reaction picked Eaten 1 to 2 frames after A's catch (64600.982 against
        64601.008 s on the session clock, and alike in the other four), and was taken off 1 frame after A's let-go
        (64611.351 against 64611.388), by the hold's own release main+0xc448c8. (2) Every "put on" followed an "Eat reached"
        of A's for that player, one per hold (6). (3) No pick of the Reaction selector (its table with HugeHit 6 and Eaten
        11) came inside the five holds: no HugeHit while held. (The pick log names every selector of the Link, whose
        children tables differ: only that table's picks are counted.) (4) The held Link lost its gloom in its own game,
        4 quarter hearts at each hold's end, as at its native holds' ends (4 to 8), the eaten node's own. (5) Not judged
        by it: B's hand held A's stand-in once (64636.4) while A's Link was already in a native hold of A's own hand
        15ea5e9d0 in A's world, so A's Link was not put on B's hand (it sat on another): the swarm's hands stood run by
        two games at that moment, a hold of one Link in each world. That split is the hands' ownership's (step 4), not
        D's, and is the next finding to read. The struggle under D (the held player's own mash through its eaten node)
        was not in this run (the cap setting).
    - **The hands run by two games at once, read (2026-11-23, from build/gd-held's logs):** the hands never split from their
      swarm (every change of owner moved the swarm and its five hands together, "a part goes with its enemy"). What
      happened at 64636.4: A's hand 15ea5e9d0 held A's own Link from A's log line 9517; A's world then stood, the stand
      offered the swarm, and B took it (epoch 3); A's hand became a copy whose hold node no longer runs, and A's Link sat
      on it natively for 1,717 frames (to its next GrabStart, after A took the swarm back) while B's hand caught A's
      stand-in in B's world. One Link held in each world, a hold carried across a change of owner and never ended.
      Step 3 (a958fec9, built) keeps a holding swarm through its own game's stand; for any change of owner that still
      comes mid-hold (a load, a warp, the hand-over's other rules), this game's Link sitting on a hand that is now
      another game's copy, not by that game's word, is taken off at once by the hold's own release (coop_enemy_swarm.c
      coop_swarm_held_phase0; written, not built).
      - **Pass condition for step 3's run** (written before it; the Gloom-hold place with the test sets, SWARM_HOLD,
        SWARM_HELD and the survey's menu stands, one pair at 58 fps or more): every stand of a game whose hand holds
        someone logs "held through this game's stand" and no offer of the swarm in it, the hold going on after the stand
        to its GrabEnd or the struggle; no Link held in both worlds at once (no "held by" line in a game whose Link sits
        on its own copy hand); a hold met by a change of owner by another rule ends within 10 frames with the release
        logged in both games. **Floor 58 fps** (test-run rule 8): the 10-frame release is a timing number.
    - **Step 4, what both windows draw (research enemy/gaps/R76, 2026-11-23):**
      - *The MiasmaArea.* It is a sound, not an effect, and no AI node starts it: main+0x1bb90c0, run every frame from
        the swarm's model step (main+0x245030 -> main+0x1bb8fd0), copies included, plays it while the swarm's kernel
        state is neither 0 nor 6 and a hand's miasma record (kernel+0xd8) has intensity over 0.01 within 100 m; the
        intensity follows each hand's action. In build/mg-proof the copy's state was right at 2541.45 s but its hands took
        their owner's verb only when the sync bound them, at 2543.85, and the sound started at 2543.87, 2.5 s after the
        owner's: check.py's "missing" and "extra" MiasmaArea. Not relayed (ENM_FX would be fought by the gate each model
        phase): the copy's hands are to take their owner's verb from the moment its kernel wakes them.
      - *The Phantom Ganon* is the MiasmaSwarm actor itself in its Ganondorf body (stage 2), so it is synced as one entry
        once MiasmaSwarm is a default kind; no separate actor to sync.
      - *Visibility, no-hit, perception.* The owner's swarm hides, turns no-hit and turns its perception off by AI nodes a
        copy does not run (OneShotGameModelControllerSetVisible or OneShotModelSetVisible, OneshotChangeForceNoHitMode,
        OneShotPerceptionSetEnableOrDisable, and in the Ganon's hide OneShotModelSetAlpha and EnableDepthShadowOnly): in
        mg-proof the owner's swarm stood not drawn and its copy drawn for 236 s (check.py "drawn"). Which of them the mod's
        AI-hide path does not catch is R76 round 2's read.
      - *R76 round 2 corrects the lag:* the 2.5 s was game A's scripted menu (its inventory open 2.485 s, A's world
        standing), not its hands; the sync binds a woken hand at its first calc, already the earliest point. check.py now
        excuses an owner's effect or sound started while the copy's game stood, and the copy's own start of it within half
        a second of the stand's end (tried on build/mg-proof: MiasmaArea no longer missing or extra). The swarm's hide in
        mg-proof came by OneShotModelSetVisible run by an ActionSeq (MiasmaSwarm_Follow node 3), which the node tick hook
        never sees: its calc main+0x2545e18 is hooked to the same AI-hide path (written, not built). ForceNoHit (calc
        main+0xf58014, IsNoHit [node+0x30]; applied by main+0x3cc9b4([comps+0x258], 0, IsNoHit, 1)) and perception (calc
        main+0xf6f240, IsEnable [node+0x30]; main+0x43abbc([comps+0x378]+0x20, [main+0x396c950], IsEnable) and bit 0 of
        [comps+0x380]+0x34) are next, as stated bytes of the swarm's state (two EnState bytes: the lead's word first).
      - **Pass condition for step 4's run** (written before it; the Gloom place with the hands synced, one pair at 58 fps or
        more): the MiasmaArea started in both games within 0.5 s of each other at each wake (check.py's effects-by-key
        for the swarm at 95 % or more found), no "drawn" finding of the swarm or its hands, the swarm struck in one game
        only while its owner's is open to hits; and with the gloom-spring case, the Phantom Ganon body in both games and
        its death in both. NOT JUDGED with no wake of the swarm in the run or under 58 fps. **Floor 58 fps** (test-run
        rule 8): the MiasmaArea's 0.5 s is a timing number. The no-hit and perception carry (4e315dc8), judged in the
        same run, asks only yes or no: each "no-hit" and "perception" line of the owner's followed by the copy's state
        alike (a copy of a no-hit enemy not struck there, a stand-in's blow on it refused) would alone run at 45 fps.
    - **build/s34-hold (2026-11-23, judged, A 59.7 / B 59.8 fps):** step 3 seen: B's two stands while its hand held its
      own Link logged "held through this game's stand" for the swarm and its five hands and "stand hold ended" after; B's
      hand held player 1's stand-in twice (687 frames), neither inside a stand. Its one counted finding, "drawn
      MiasmaSwarm" (A mask 0x1 bit 1, B mask 0x1 bit 0, 240 s), was the two hiding routes: the owner's AI clears the
      actor's drawn bit (+0x444 bit 23; OneShotModelSetVisible's calc main+0x2545e18 writes it whatever the actor has),
      the copy is given the hide as its model controller's +0x9d. The game's own show and hide (main+0xbb0bec) writes
      bit 23 only for an actor with no model controller ([comps+0x280] null) and otherwise the controller's hidden mask
      +0x9b (main+0xbb0dd0, reason bit 2) [read]; 9 lifted functions write bit 23 and none of main's lifted code was
      found testing it after a load of +0x444 [read: a scan of generated/v143/main; a reader through another path is not
      excluded]. Both games' pictures at 56 and 93 s show no swarm figure in either window. check.py now compares an
      owner and its copy by "hidden by either route" when either has the mask; the bare bit as before otherwise.
      No ForceNoHit node ran there (the class is in four graphs only: EnemyCommon.brain.waitbeforeforcebattle, run under
      the map's IsStartForceBattle; the temple bosses' warps; Ganondorf's BackStep and SideStep; the Stal forest giant's
      interrupted death; research R19's nodes_all_families.tsv), and the copy's perception apply had no line: it has one
      now ("perception: ... (a copy) on|off as its owner's AI asked", "no-hit: ... (a copy) put in|out of no-hit").
      The checker's "mask" is +0x9d; +0x9b, the mask the game's own hide sets, is not recorded (a follow-up).
      - **Pass conditions for the coverage runs before step 5** (the lead's list, written before the runs):
        - *No-hit carry* (special-ganondorf-spawn, the Aerocuda place, Ganondorf made at 30 s; survey-cand5 saw 23
          BackSteps and 16 SideSteps a game; yes or no, floor 45): each owner "no-hit: Enemy_Ganondorf ... (run here)"
          line is followed in the other game within 1 s by "no-hit: Enemy_Ganondorf ... (a copy) put" the same way. NOT
          JUDGED with no owner line.
        - *Perception apply and a stand inside a stand-in's hold* (Gloom-hold with the test sets, SWARM_HOLD, SWARM_HELD,
          MASH 999,1 and tools\coop\survey_b_gloomstand.txt, B's inventory opened 2.5 s every 9 s from 95 s; yes/no,
          45, the lead's word after cov-gstand2; its 60 s dry run first, test-run rule 10, asks only that the blocked
          frames were counted in a hold and the hold went on): each owner "perception" line followed in the other game by the copy's; each B stand while its hand holds
          player 1's stand-in logs "held through this game's stand", the stand-in still on the hand after the stand
          (its "holding a stand-in" lines go on past the stand's end, no "lets player 1's stand-in go" inside it), and
          no offer of the swarm in it. NOT JUDGED with no stand-in hold met by a stand.
        - *The hands-split moment* (Gloom-hold as above with survey_b.txt and TOTK_COOP_EN_TEST_OFFER_HOLD=120,2: the
          swarm offered to the other game once a hand has held someone 120 frames; floor 58): the hold met by that change
          of owner ends within 10 frames in the game whose Link or stand-in sat on the hand, logged in both games, and
          no Link held in both worlds at once (no game's Link seated on a hand that is its copy for over 10 frames).
          NOT JUDGED with no offer from the test.
      - **build/cov-ganon (void) and build/cov-gstand (judged, A 59.8 / B 59.7 fps), 2026-11-23:**
        - *Ganondorf:* 28 BackSteps a game and no "no-hit" line: its OneshotChangeForceNoHitMode (and the perception
          node beside it) sit in Ganondorf.action.backstep's just-avoid state, entered only when a blackboard bool set
          from QueryIsGetJustAvoidData is true [read: the AINB], which the scripted fight never gave. Not that place. The
          temple bosses' DungeonBossBase.action.warp runs it on every warp with no gate (WarpOut: no-hit on, the model
          hidden by OneShotSetOnlyModelVisible, attention off; WarpIn: the reverse) [read: the AINB].
        - *No-hit and perception: PASS on the swarm itself* (it runs ForceNoHit too): B's owner said "no-hit" once and
          "perception" off, on, off; A's copy applied each in turn ("put in no-hit", "off ... flag word now 2750", "on
          ... now 2751", "off ... now 2750").
        - *A stand inside a stand-in's hold: FAIL, fixed.* B's hand held player 1's stand-in when B's inventory opened at
          its 50 s, and B let the stand-in go 118 frames in, "its hold stopped without its end", with no "held through"
          line: the hold's update stops in the menu's first frame, and the stand is judged only after 150 ms of a still
          clock and Link (coop_players.c), while the stand-in's release (coop_enemy_swarm.c coop_swarm_hand_tick) waits
          HOLD_LOST_FRAMES, 4. Now a frame in which the game blocked the hand's update (its blocked bit, actor+0x5ac bit
          6, which a game-wide pause tag sets on every actor from a menu's first frame: research zonai/sync-v3/run4/
          blocked, all 12 entries into it before this mod's "this Link is paused") is not counted as a frame the hold
          stopped in; each such frame is counted in the log (test-run rule 10). A first version read a still clock and
          Link instead (01219165), an inference the lead turned down: a still Link in an event with time frozen would
          read as a stand. The eleven later stands all met holds of B's own Link, each "held through" and "stand hold
          ended".
        - *build/cov-gstand2 and build/cov-split, both void (fps):* the runner's guard stopped them at B 32.7 fps (65 s
          into the run, a picture at 34 s shows the Links on grass before any wake) and A 57.8 fps (one 335 ms frame at
          world 82.88 s). Every 10 s perf line of cov-split in both games has a mean of 16.6 to 17.4 ms a frame; its low
          windows (276 to 439 frames) are frames not presented (a put's load, a stand), not slow ones. The place is not
          heavy; cov-gstand2 kept no frame log of its window.
        - *Not counted, information:* "28 copies stood over 1 s while their owner's game stood" (the hold kept through
          its game's stand stands the copies too, as designed), and player 1's stand-in in B 1.47 m p95 off its Link on
          the hand (the held-stand-in place, gate C's, not this step's).
    - **Step 5, the defaults (2026-11-23, for the evening's play build; the tester's process: a fix in the batch is on,
      with a setting to turn it off):** MiasmaSwarm and MiasmaTentacle taken by kind_of (TOTK_COOP_EN_GLOOM=0 off), their
      pose streamed always as the Molduga's; SWARM_HOLD and SWARM_HELD on; POSE_SCALE on for the Gloom's alone (unset; 1
      every streamed enemy, as before; 0 none); RIDE_SEAT on, its seat put counted in the log; the stand-ins keep their
      Rider (charmod.py and make_puppet_pack.py --keep RiderRef by default, "" none). The other pose options the Gloom
      runs had on (POSE_ALL, PREPUSH, MODELROOT, EASE) are every family's and stay as they are. The stand-in hold
      through a menu and the rider on the seat go to the tester's hand play.
    - **Where the Gloom Hands stand (2026-11-23, the moblin builder, at the wind-down; branch claude/step6-moblins-8bd517):**
      - *Done:* gate A (the hands' places, with TOTK_COOP_EN_POSE_SCALE); stages 2 and 3 (the spring into Phantom Ganon,
        a hand's death in both); gate B (the owner holds the stand-in); gate C (the struggle stated; PASS on gc-cap2 and
        gc-mash2, the held stand-in's body dynamic, fa4f017a); gate D (the held player's own Link in its eaten reaction by
        the owner's word; PASS on gd-held).
      - *Built, not run:* step 3, a hold kept through its game's own stand (a958fec9); the Lynel rider on its copy's seat
        bone, with the checker's riders block (26b1c805 and after; MOUNT grows 12 bytes); every path a test setting names
        made absolute by run_pair.ps1.
      - *Open:* the swarm's hands run by two games at once (gd-held 64636.4: one Link held in each world); the place's
        counted findings (the hands' effects and arms); the struggle under gate D (a mash run); the Phantom Ganons fully
        synced and what both windows draw (step 4); the ambient-spawn one-roll for enemies and animals (the veto that never
        fired, PLAN.md "Animals: one world" item 1); ENM_HOLD 99 and the MOUNT size need a net bump at the merge.
      - *Next:* a run of a stand inside a hold (step 3), gate D with the mash, the hands-split read, then step 4 and the
        defaults (MiasmaSwarm and MiasmaTentacle into kind_of, SWARM_HOLD, SWARM_HELD, POSE_SCALE on, RiderRef in the play's
        stand-in sets).
    - **Pass condition for B to D** (written now, before their build): the hands' places within 0.3 m p95; in the held
      player's game its Link's seat taken within 10 frames of the owner's claim on its stand-in, and let go within 10
      frames of the owner's hold's end; the gloom rising on the held Link only (the other Link's gloom flat in those
      seconds); no FATAL; no hand made by name.
- **The element touch's run, 2026-11-22** (build/run-cond-chuchu, a3a639b5 with TOTK_COOP_EN_COND=1 and
  TOTK_COOP_EN_TEST_COND_OFF=20,15; A at 57.9 fps, B at 56.7, so by the 58 fps rule not judged; A's Link fell 63 m at
  75 s, which the survey marks NOT JUDGED). Element touches of a copy on a Link: 90 while its owner's Condition bit for
  that element was on, 0 while it was off; the control with the setting off was not run, so "0 while off" has nothing
  to stand against. Armed slots by second, copy against owner: 403 alike, 4 not. Two of the 4 are p7351's copy in A
  armed at 2769 and 2770 while its owner's bit in B was off from 2769 (both had armed at 2768): the copy held its arming
  2 s after its owner let it go; why is not read (a stated word not renewed is the guess). One, 2779 to 2780 of p18bd, is
  at an edge. The fourth is the test's: the window opened in B on p7351 (actor 1582913a0, stated off from 2782.5 for
  15 s); its owner armed at 2786 and its copy in A did not, and outside the window the copy armed with it (2768, 2777).
  So the arming part of the test is shown, once; no copy touched a Link in A in the window, so its touches part is not.
  The copies' slot words were changed to their owners' bits 690, 504 and 250 times in A's first 30 s, and 220 in one
  window in B. The audit's two kinds are the weather, as in every Chuchu run before, and loot not sent (three of an ice
  Chuchu's drops), which none of those runs had, as no Chuchu died in them.
- **The element touch, judged again (the lead's word, 2026-11-22).** In the tester's play a copy of a buried Electric
  Lizalfos shocked the tester's Link 62 times while its owner's touch bits were clear (coverage-builder's read: the
  owner's cnd 0x81000000 and generators 0, the copy's cnd 0x81000004 and generators 1, ElectricLoop playing on the copy):
  the copy's own Condition update armed its electric slot by its own bits, which TOTK_COOP_EN_COND (90daa9d1, off) sets to
  its owner's around its model phase. Its element generators (the ElectricLoop) are TOTK_COOP_EN_CHEM's, also off, and
  not this setting's: with the touch fixed the copy would still show its owner's generators off as on.
  - **Pass condition for its runs** (written before them; each one pair alone at 58 fps or more, against the same run
    with the setting off): (1) the survey special cond-lizalfos (an Electric Lizalfos made in A at 30 s beside the Links
    at the Lizalfos place) with TOTK_COOP_EN_COND=1: check.py's element-touch lines show the copy's armed slots alike
    with its owner's in at least 95 % of the seconds both record, and every touch of a copy on a Link in a second its
    owner's bit for that element was on (0 while off), with at least one touch while on; (2) the Chuchu place with
    TOTK_COOP_EN_COND=1 and TOTK_COOP_EN_TEST_COND_OFF=20,15: the same, and no touch of that Chuchu's copy inside the
    window. The runs with the setting off show the fault (a touch while the owner's bit was off, or armed slots unlike);
    if they show none, the fault is not reproduced there and the pass says only that the setting changes nothing. NOT
    JUDGED with no touch of a copy on a Link, or under 58 fps.
  - **The glow too (the lead's word, 2026-11-22):** a copy showing ElectricLoop while its owner's generators are off is as
    wrong as the shock, so TOTK_COOP_EN_CHEM=1 goes into the same runs with TOTK_COOP_EN_COND=1 (both on, against both
    off), and the pass condition adds: check.py's new "element generators" line (a copy's generators by second against
    its owner's, coop_check.c's "chg" record) alike in at least 95 % of the seconds both record, the Electric Lizalfos's
    among them. Checked on build/run-cond-chuchu's records: 407 alike, 0 not.
- **Runs of 2026-11-21 after the survey gate** (this branch at e4b4c2b4, one pair alone, 59 to 60 fps in every game):
  - **The drawn clip nodes: they remove nothing.** At the Bokoblin and Lynel places, the control (the default, measured
    only) against TOTK_COOP_EN_NODES=1, TOTK_COOP_EN_TEST_POSE=1: the Bokoblins' frames over 0.15 m at the same command
    and clock 1,586 against 3,096, the share of them fitting an owner frame within 0.4 s 53 % against 29 %; most copies'
    p95 higher (the Middle 0.048 against 0.266 m, the Dark 0.055 against 0.274 m); the Lynel's 1,113 against 3,843 frames,
    its p95 0.91 and 0.57 m against 0.87 and 0.65 m. No arming, effect or blow finding in either. The control's own
    measure: paired nodes within half a unit of their owner's on 66 to 69 % of frames, the weights never different,
    slot 0's fade off by more than 0.1 in 465 of 1,203 Bokoblin copy-seconds (over 0.5 in 197) and 27 of 159 Lynel ones.
    So node times drift but do not draw the gap; the fade remains the candidate; the steer stays off. Not judged: the
    index-pairing test (it needs the per-frame pose matched to the node lines). [seen: build/repro-nd-*]
  - **The fort Talus's boards (80493cfe): pass.** At the Golem_Fort place, six changes of owner: no board more than 0.15
    m off for more than 1 s running (at most 0.16 m), each spell as a copy with its "held keyframed" lines, and in
    spells where something turned a board's body back to dynamic it was keyframed again [seen: build/repro-r3-Golem_Fort].
  - **The element generators: not the gate.** At the Chuchu place with TOTK_COOP_EN_TEST_CHEM_OFF=60,5 and its control:
    every Chuchu's and Keese's generator bits read 0 in every second, owner and copy, in both games, though the ice
    Chuchu's touch froze a Link in the gate's batch 4; the test's window never opened (neither game ran the Chuchu for
    60 s from its first second); one element touch in the run. So the bit main+0x1b2fcfc sets does not gate a touch, or
    this reads another; the generator sync is off by default (TOTK_COOP_EN_CHEM=1), check.py lists element touches
    unjudged, and what gates them is not read (the Condition slots' state is the next candidate). [seen:
    build/repro-r3-Chuchu-*]
- **The survey gate's batch 4, read: an element enemy's touch** (coop_enemy_copy.c, "An enemy's element generators";
  coop_check.c, check.py; no run). The 613 blows in the Chuchu record were game A's copy of B's ice Chuchu touching A's
  Link: entries of kind 11, power 0, level 0, many a second, from the Chuchu's own body; the fire, electric Chuchus,
  electric Keese, Wizzrobe and Gibdo make the same with kinds 10 and 12 [seen: every such contact line in the gate].
  Whose contact strikes the Link in each game [read: contacts_filter]: in the Link's own game, its copy of the enemy's,
  as for every blow of an enemy on a Link, because the owner's game has only its stand-in, which takes no contact (the
  owner's game logged none on its stand-in here, at the same 0.6 m). So the copy's touch is the only route; the element
  sync (coop_elem.c) states the element status of things, and no route carries an owner's touch to the other Link. What
  makes it the owner's truth is that the copy's body gives what its owner's gives: its Chemical's generators, switched
  by AI nodes (OneShotChemicalSwitchGenerator: main+0x1b2fcfc sets bit 0 of [element+0x298]+0x50 [read]), which a copy
  kept as its standup left them (R62 3). Now the owner states its generators (EnState chg) and the copy's game switches
  its own to match by the same call before the copy's calc, only below its own element count (the call reads through a
  null node past the list's count), with a summary line of the switches every 10 s. Not stated: the Condition slots'
  switch, which only sets request bytes whose resulting state is not read; and the Chuchu's IsChemicalOnFromAI, left for
  its own key test. Owners' own element bodies touch their own game's Link the same way (the Fire Chuchu Senior's 50
  lines, the Electric Keese's 10, the Electric Chuchu's 8, "this game decides for it"), so the copy's touches are the
  enemy's native behaviour, and check.py's arming test was the wrong one for them; that the generator bit is what gates a
  touch is a [guess] the run settles. coop_elem.c reads the Chemical component but not these bits [read]. check.py judges a copy's element touch (the record's new "ty", 10 to 12) by its owner's generators in that
  second (the record's new "chg") instead of the arming an aura never has, a FAIL when they were off; an older record is
  judged as before. Whether B's generator was off during the 613 is not recorded.
  - **Pass condition for its run** (written before it; the survey's Chuchu place, one pair alone, with
    TOTK_COOP_EN_TEST_CHEM_OFF=60,5: the game that runs the first Chuchu turns its generators off for 5 s at its 60 s,
    then back; then the same with TOTK_COOP_EN_CHEM=0 as the control): in the copy's game, that Chuchu's touches (kind
    10 to 12) on its Link come in the 5 s before the window, none from 0.2 s after the window opens to its end, and come
    again after it; in the control they go on through the window. NOT JUDGED if no touch comes in the 5 s before. If they
    go on through the window with the change, the generator bit does not gate the touch, check.py's element test is
    withdrawn (the touches left unjudged), and the gate is read further (the Condition slots).
  - **Pass condition for 80493cfe's run** (the fort Talus boards; the survey's Golem_Fort place, one pair alone): no
    board off its copy deck by more than 0.15 m for more than 2 s running after any change of owner; each spell as a
    copy shows its boards keyframed (a "held keyframed" line, or the board line's "made keyframed here"); any release
    that found the body changed says so.
- **The survey gate's batch 3, read** (build/gate/b3 in the survey's worktree, main d4018200; no run):
  - **Fort Talus boards** (coop_players.c fix_receive, fix_held_release): every stretch of a board off its owner's place
    began when a game became a copy again after a change of owner (A: 1.2 m for 17 s from its epoch 5, after its stand
    offer; B: 0.7 m for 3 s from epoch 4, 3.6 m at epoch 6), while its first copy spells (epochs 1 to 3) held both
    boards within centimetres, each with "held keyframed (its body's type was 2)". The later spells logged no keyframe:
    only a dynamic body was made keyframed, once per hold entry, and the release cleared that entry silently when it
    found the body no longer keyframed, so a body that something else had turned back was held by velocity against its
    Fixed constraint [seen: the records; read: the code; what turned it back is not read]. Now any type but keyframed
    is made keyframed whenever a hold finds it so (its first type put back when not held), the release says when it
    finds the type changed, and the board line gives the body's type. 7d2c2624's run passed with no change of owner
    after the first. Not run.
  - **Fort Talus arm** (Enemy_Golem_Lower_Arm_L, error 1.32 m): game A made the arm again at its owner's place 56 m
    from A's actor ("lives on in player 2's game and has no actor here") 4 s before the fort's take-over took it as a
    part; for those 4 s it stood 1.32 m off. That is the parts relation's making-again (survey-builder's), handed there.
  - **Talus effects** (check.py, effects by key): all 14 AttackHit_Left starts in each game had the other game's within
    14 to 35 ms, every copy's "as its owner's graph did"; the two counted extra were at B's stand (2167.66 and 2167.69),
    where the owner's was left out unjudged and its copy's then counted as made alone. check.py now counts a copy's
    start as extra only if no unmatched owner start of that key lies in the window (one owner start excuses one copy
    start): rejudged, 0 of 14 and 0 of 8.
- **Cause A, the copy's own clip sampling: the drawn clip nodes** (coop_enemy_copy.c, "The drawn clip nodes"; research
  enemy/gaps/R53 1 and 4 B, R63 1; written 2026-11-21, not built or run). Read from the survey gate's batch 1 on main
  d4018200 (Bokoblin, Bokoblin_Bone, Bokoblin_Boss, Moriblin, Moriblin_Bone; every kind FAILed the drawn pose):
  - 95 % of the copies' frames over 0.15 m were at the same command and clock as their owner's at the lag [seen].
  - Of those, 18 to 41 % fit any owner frame of that command within 0.4 s under 0.1 m, and those within a frame (median
    11 to 20 ms): no phase of the clock. The rest, 59 to 82 %, a pose the owner never drew at that command [seen].
  - Their worst bone is n/4, the right hand (Finger_A_1_R in a Bokoblin's 76 bones and the Boss's 85; Finger_B_2_L in a
    Stalkoblin's 46), in 55 to 77 % of those frames; one yaw about the root fits 1 to 5 %; the copy's weapon and hold
    state (eq, sh) are its owner's in all but 0.2 %; the share over 0.15 m is 33 to 48 % in a command's first 0.1 s
    and 10 to 29 % after its first second, the command before it the same in both games [seen].
  - So the gap is not a phase of the clock: 59 to 82 % of the off frames are a pose its owner never drew at that
    command. One turn of the hand alone, or of the head alone, about a root axis fits 16 to 37 % (a weak test: such a
    turn keeps a bone's distance from bone 0, which a turn of Spine_1 does not), so a look's residual is not excluded;
    the looks were stated and put throughout (7,800 to 39,000 a game) [seen].
  - Three things on a copy's slot that its sampling reads and nothing sets to its owner's [read: the cheap step
    main+0x348680 and the full update main+0x432fa0]: each active clip node's own time (+4), which is what is drawn (R53
    1), while a copy steered only the controller clock; slot 0's own fade (S+0x180, stepped by S+0x188 x dt while S+0x18c
    is under 1, eased into S+0x184), the cross-fade's progress; and the controllers' weights (ctx+0x6c), stated but never
    applied. Which of the three makes the off frames is not shown: the records keep slot 0's clock and three bones.
  - An active entry's node index (+0x1a) is handed out at run time, so it is not the pairing key [read]: a clip node
    that enters takes the lowest free record of its slot's fixed pool (its enter main+0x8e0fe4 scans S+0x178 for the
    first record with flag bit 0 clear and puts the index in the instance's +0x96, which the clip calc copies into
    +0x1a); the pool's size is fixed at the slot's build; a play leaves the old child before the new one enters, and a
    mode-2 play cross-fades, keeping the outgoing nodes' records until their weight (+0x6c) reaches 0, so the incoming
    nodes' records hang on what played before (research enemy/gaps/R65-data/index-assignment.md, a reader's read). The
    pairing key is the node's definition: the entry's instance (+0x20) holds it at +0 (main+0x57c2c4 [read]), and its
    u16 at +0xa is its index in the ASB's node table (main+0x46ddf0, the reader's [read]). The n-th active node of a
    definition in a slot pairs with its owner's n-th (one command replayed in a fade has two), its length matching.
  - The change (written, syntax-checked, not built or run): the owner states its slots' active nodes (definition, own time,
    length; slot 0's first, 10 in all) and slot 0's fade (progress, speed); EnState grows to 1048 bytes. A copy's slot
    whose nodes pair (same slot, index and length) is steered by its nodes' median error, in clock units, with the
    clock's own band, cut and bend, one rate for both; at the hard write (1.5 units behind, 3 ahead, a play) each paired
    node over a quarter unit off is put at its owner's time at T (its stated time plus its speed x the slot's clock at T
    less the clock stated with it, wrapped when it loops), and the clock is kept within its band by a write of its own.
    A slot whose nodes do not pair keeps the clock's rule and nodes_follow. nodes_shift wraps a looping node instead of
    dropping its shift (R53 1). Compared, not written: the weights (a controller present in both) and slot 0's fade.
    Off by default, measuring without writing or steering, until a run shows the nodes pair; TOTK_COOP_EN_NODES=1 turns
    it on. The motion line gives nodes put on and back, paired,
    paired within half a unit, unpaired, the largest node error, and the weights' and fade's largest differences. Both
    games need the build: the state's layout changed.
  - **Pass condition for its run** (written before it; the survey's Bokoblin and Bokoblin_Boss places, one pair alone,
    TOTK_COOP_EN_TEST_POSE=1; first the control, the default, then the change with TOTK_COOP_EN_NODES=1):
    - The control says which it is: in the copies' off seconds, paired nodes off by more than half a unit on most
      frames (node times), or the fade off by more than 0.1 (the fade), or the weights off by more than 0.1 (the
      weights). If none is, the cause is elsewhere (the looks' residual, a bone written from outside the AS) and the
      change is not judged on the pose.
    - The pairing by definition holds: in the control, paired nodes within half a unit on 80 % or more of the frames
      where the copy's pose is within 0.15 m of its owner's.
    - With the change, if the control named node times: the share of off frames with no owner frame within 0.4 s
      falls under 20 % (from 59 to 82 %), and the copies' drawn-pose p95 at the same command and clock falls by half or
      more for most Bokoblins.
    - No regression against the control: attacks armed (the copy too, and armed without its owner), effects and sounds
      by key, blow contacts, and no drawn-pose regression in a kind the gate passed.
- **A thinned owner's pace, and the hold's reach** (research enemy/gaps/R55-copy-side-thinning.md 4; coop_enemy_copy.c
  en_copy_phase0 pass 2, slots_apply, en_copy_precalc; check.py): a copy follows its owner's clip at the pace its owner's
  game moved it (the state's slot pace) between two states as well as past the newest, so a copy of an owner its own
  LOD thinned plays a steady slow clip, not its owner's staircase (TOTK_COOP_EN_TEST_SKIP=y: the stated rate between
  states, as before); the LOD hold is set within 40 m of a stand-in and let go past 45 m (LOD_FAR_M), not at 40 m both
  ways; check.py judges a copy's clip steps within 40 m of its own game's Link and in frames its game draws, the
  owner's window. **Repro** (the Bokoblin_Boss place, one pair alone, 58.7 to 59.9 fps, TOTK_COOP_EN_TEST_POSE=1; the
  pass condition written before the runs; P0 the same with SKIP=y): the hold at most once set and let go per enemy in
  any 5 s in both games (31 to 40 such lines a run), with 89 to 130 copy-and-Link seconds at 38 to 45 m: passes. No
  owner was thinned (1 to 5 % of its steps held), so the pace part is not judged; the copies' own held-or-jumped shares
  stay 6 to 13 % (P0 8 to 15 %) against their owners' 1 to 5 %, the copy-side class of R55, not this one, and still
  FAILs. The spear spin there (R63 1a): the one 1a copy whose owner is B that spun, Armor_Dark p3284944, drew p95 0.43
  m over 90 frames in SpearSpinAttackWalkSecondRound (7c4ef971) against R63's 1.21 m at 38 to 51 fps: the phase case
  passes the written bound (0.5 m) at 59 fps; P0 drew no 7c4ef971 among its worst commands, so whether the pace or the
  free GPU did it is not told apart. R63 1b stays: Middle pe2dc375's copy 2.57 m p95 over 138 frames, its cause unread
  (the per-node probe).
  - **The copies' FAIL was the checker's** (78f22e73): the held-or-jumped steps came in bursts at the same seconds for
    every copy of one game, that game's own two inventory pauses, where its world stands and only the hard writes move a
    copy's clock (one jump of 2 to 2.5 units after 3 or 4 frames standing); the new same-window share took them, as
    motion() does not. Rejudged, the copies stand at 0 to 0.7 % (P0 0 to 1.3 %) and no copy FAILs: no copy-side gate
    thins them [seen: their AS update ran on every calc entry, none in the reduced body or through the pause mask].
  - **1b, what it is not** (read from these records, no run): not a ragdoll or a blow of the copy's own player (rag 0
    in both games, no blow of B's on pe2dc375 in 62062 to 62067), not the weapon's class (pe2dc375 holds a Lsword_108,
    R63's other 1b copy p3fa7962 a one-handed Sword_109, as do the clean 1a copies), not the pace (it was off in R63's
    record) and not a GPU stop (59 fps here). The copy's command and clock match its owner's at its lag. What bends the
    hand stays unread: the records keep slot 0's clock and three bones only, so R63's probe (slot 0's active nodes' own
    times and weights, the spine's local rotations, both games) is the next step, and it needs a run at the Boss camp.
- **Cause C, fixed by the game's own hold** (R51; coop_enemy_copy.c lod_hold): the LOD manager (main+0x63de50) marks an
  enemy to skip its calc when no viewer of this game sees it, and its viewers are this game's cameras only. Any bit of
  LOD+0x90 keeps it out of that pass: an owned enemy within 40 m of a stand-in is held with reason 0x10
  (main+0x4e6a4c / main+0x2b244fc), let go otherwise. SKIP=m. **Repro (Bokoblin_Boss place):** with the hold and the
  owner drive off (SKIP=mu) owners held or jumped in 18 to 84 % of their clip steps and copies in 42 to 84 %, 13
  findings; with them on, owners 1 to 8 %, copies 0 to 2 % but two (11, 16 %, beside steady owners: the copy-side
  class), 2 findings. Passes; the hold did it, not the drive (the drive made 1 and 3 updates in all the owner-seconds,
  the game's own updates 91 % of the calc entries).
  - **The copy-side class, read 2026-11-22** (records build/repro-pace-p1, the Boss place after 00ab4866; no run). The
    11 and 16 % of R55 were its owners' thinning, answered by the pace (00ab4866). What is left is the copies' own:
    copies held or jumped 6 to 13 % of their clip steps against owners 0.1 to 4 % that were not thinned (check.py on
    00ab4866; judged again today, 0.0 to 0.7 %: the answer below). Replayed from
    the frame rows: of the copies' bad steps, 75 to 90 % are single held frames with no double step after them, 5 to
    20 % a held frame then a double one, and 0 to 5 % jumps. The seconds of 35 to 47 holds are the copy's own game in
    its menu (AS_update 0 of 61 calc entries; check.py leaves those seconds out). In the other seconds AS_update ran on
    54 to 61 of 54 to 61 calc entries and the motion lines bent 0 to 10 rates, so neither a missed update nor the
    ahead-cut alone accounts for 3 to 6 held frames a second [seen]. Which does is not in the record: each frame line now
    carries "ct", per copy its AS_update count (G+0xd8), slot 0's rate, the path slots_apply took with its error, the
    frames since that catch-up ran (a frame with none would otherwise show the last one's path) and G+0x126 (bits 1 and 2
    make AS_update return at once, so a count is not a played step) (coop_enemy_copy.c CT_*; coop_check.c), built.
    - **The question for its run** (written before it): at the survey's Bokoblin_Boss place, one pair alone, each game at
      58 fps or more, for every held or jumped clip step of a copy outside its game's stood seconds, which of these
      holds: no AS_update since the frame before (G+0xd8 unchanged), the ahead-cut (path 3, rate 0), a written clock
      (path 2 or 6), or none of them (AS_update ran, a rate over 0, no write). The share of each is the answer; the fix
      goes to the largest. NOT ANSWERED when the copies' bad steps come to under 200.
    - **Its first run, 2026-11-22: NOT ANSWERED** (build/run-ct-boss, 3f0aacdb): the games ran at 34.6 and 31.8 fps,
      what else loaded the PC then not known, and at that rate no stretch of frames 8 to 25 ms apart was long enough to
      judge a step. The "ct" key was written (2,716 and 2,989 frame lines).
    - **Answered, 2026-11-22** (build/run-ct2-boss, cb95419f merged with main at 786ec529 and later, one pair alone, 59.3
      and 59.4 fps; build/run2-procs.txt sampled only this pair's two games): **there is no copy-side class in what is
      judged.** check.py, as it judges since 78f22e73 (frames the copy's game draws, within 40 m of its Link, outside
      either game's stands), gives the copies 0.0 to 0.7 % against their owners 0.9 to 3.7 %. Judged again with today's
      check.py, the records this read started from (repro-pace-p1) give the copies 0.0 to 0.7 % too: their 6 to 13 % was
      the measure on 00ab4866, which counted the copy's own menu stands and frames no camera drew. Over every frame of
      the new run, drawn or not and at any distance, the copies' 1,408 bad steps outside the stands were: 955 (68 %)
      held by the ahead-cut to rate 0, 190 (13 %) with no AS_update that frame, 94 (7 %) held in the band at rate 1, 61
      written jumps, and the rest scattered. The ahead-cut holding a copy that is ahead of its owner is what it is for;
      those holds fall in frames nobody sees. No runtime change. The drawn-pose FAILs of that run are the pose stream's
      (it ran without TOTK_COOP_EN_POSE_ALL).
- **Cause D, a hand-over's life** (coop_enemy_hit.c, "A hand-over's life"; coop_enemy.c en_apply_owner and the
  offers): every hit's life is taken once, by whichever game runs the enemy, across a change of owner. Found in the
  Hinox key run on 3727cb42: player 2's blow 12 (20 life) waited in game A's hit list while A's world stood, A offered
  the Hinox, B claimed it, and the blow, dropped a second later, was "taken as a number" on what was now A's copy, so not
  at all; B's life kept the 20 only because B claimed inside its copy's 1.5 s hold of its own lower life (A's last 512,
  B's 492) [seen]. Now:
  - an offer (to a nearer player, at a stand, to a lifter) waits while a blow sent whole waits here, as it waits for a
    hit waiting (R34 5b), so the blow is added by its owner's calculator, flinch and knock-back with it; one not added in
    1 s is dropped and taken as its number while this game still runs the enemy;
  - a game that gives an enemy up all the same (a load, a claim without an offer) passes on what it owed: a hit
    waiting, a blow waiting with its number, a dropped blow's number, each naming its striker (MHit by); a number that
    comes later is passed on as before. Such a blow is taken as its number: its flinch and knock-back are not made;
  - the game that takes it over sets its life to the old owner's at the hand-over (MHit last), less what it lost since
    its claim: its copy's own life was its owner's stated one a few frames old, or its own lower one for 1.5 s after
    its player's blow, whose number could then come passed on and be taken twice;
  - check.py: a blow both added and taken as its number, or more life taken than its copies sent, FAILs ("taken twice").
  **Repro** (Hinox place, one pair alone, 49 to 55 fps; the pass condition written before the build): with every whole
  blow made to wait 600 ms (TOTK_COOP_EN_TEST_BLOW_WAIT=600) 14 blows sent whole, 14 added, 80 life taken and 80 sent;
  without, 12, 12, 56 and 56; no number dropped on a copy; each take-over set its life from the old owner's "given up"
  line (all at 600 life with nothing lost since the claim: the take-overs came before the blows). The hold itself is
  NOT JUDGED: no offer met a waiting blow in either run.
  - After a review: a waiting blow also expires in phase 0 (no hit update runs while the world stands, so the hold
    would have lasted the whole menu); an offer also waits for a blow added whose life its calc has not yet taken; the
    life given up is read only from a bound live actor, taken only from the game it came from, bounded, and the loss
    since the claim clamped at 0; a number whose blow this game added before the change is not passed on; the struck
    rule's striker is the blow's, never this game's own player; check.py counted a blow taken as its number both as
    covered and as taken, and now covers only blows added to a hit list (a made-up log pair: no FAIL for a blow taken
    as its number, a FAIL for one added and taken as a number, and for one never taken).
  - **Repro 2** (the same place, 55 to 60 fps; pass condition written before the build), with TOTK_COOP_EN_TEST_HAND_STRUCK=1
    (a struck Hinox offered to the striker's game at once) and TOTK_COOP_EN_TEST_BLOW_WAIT=600: every struck offer
    waited for its blow ("a blow waiting 1", then offered), no blow passed on, 10 blows sent whole, 10 added, 40 life
    sent and covered; one take-over set the life 564 -> 560, its old owner having taken a hit it had not yet stated.
    With `,nohold` the offers went with a blow waiting: four blows passed on with their hand-over, each taken once by
    the new owner as its number after its life was set to the old owner's (596 -> 600, then 600 -> 596); 40 life sent,
    24 covered by blows added and 16 taken as numbers. No lost hit and no hit taken twice in either. Their FAILs are the
    test's own: the churn it forces, and the copy one blow below its owner while its Link strikes it (its own hold
    against an owner that takes each blow 600 ms late). coop_blow_add then re-checks its slot after the re-lock, as phase 0
    and a hand-over now free slots too; a plain run on that build (59.9 and 60 fps): 12 blows sent whole and added, 68
    life sent and covered, each take-over at its old owner's life. Not exercised: the first record's own case, a stand
    with a blow waiting (no run logged the phase 0 expiry, so it and the stand's hold are [read]), a hand-over in a
    load, and any third game.
- **Cause D** (R52): the game has no single safe "restart the AI" call; its scheduler's own stop then start
  (main+0xafb858, main+0xa12ba4 on BSA+0x1a88) starts the verb's container afresh whatever the change flag says, and
  replaces R43's same-verb force (kept as the mid-interrupt fallback). R52 also corrects R43: the calc's write of
  BSA+0x24 clears only bit 3. Made at a take-over after a verb forced on the copy, with no interrupt under way.
  First made only after a verb forced on the copy (R43's discriminant): the Lynel-handover repro then stood 11.4 s
  after an unforced take-over (B, 30711.4), its owner running its animation 61 times a second at 0.00 m/s with the
  scheduler's record of the brain's own verb 12, status 17, the change flag clear [seen]: a record that runs and never
  moves on, whatever its verb. **Now made at every take-over** (graph started, no interrupt under way). **Repro, two
  Lynel-handover runs with it:** 22 take-overs, each "its scheduler stopped and started again", no in-place stretch
  (against one stand in 10 take-overs without it): passes, on two runs only. The
  struck rule's margin (1.5 m, TOTK_COOP_EN_HAND_TIE_M): no tie offer in either run (every gap 1.8 m or more), but the
  churn stays (7 and 4 hand-overs to a nearer player inside 60 s: the Lynel pushes the Links apart); a longer hold
  after a take-over, not a margin, is what would end it [guess].

### The pose stream over an internet link (2026-11-22)

Every run so far had both games on one PC: a packet took well under a millisecond and none was lost. The tester
plays over the internet.

- **The simulator** (`TOTK_COOP_TEST_NET=<delay ms>,<jitter ms>,<loss %>`; `survey.ps1 -Net`;
  docs/agents/running.md, "Over a slow link").
  - Each game holds every packet it sends for the delay, plus a jitter drawn evenly within plus or minus the jitter,
    or drops it by the loss chance (`coop_net.c` net_send). Set in both games, so each direction gets it once:
    `100,20,1` is a 200 ms round trip.
  - Packets keep their order: the receive keeps the latest state and the transport's latest-only slots keep whatever
    came last, so reordering, which a real path does rarely, is not modelled.
  - Two were written the same day, this branch's (b8f09eb4, which the first runs below used) and the Moblin builder's
    (a3a639b5, merged to main first). Main's is kept; they model the same link, and check.py reads either's log
    line.
- **What the code predicts** (read, before any run):
  - **The copy's lag.** The clock estimate (`coop_sess.c` clock_step) takes the smallest offset of the last 3 s,
    about 80 ms (100 minus the jitter's 20). The delay on top is the deviations' p95 plus two state intervals, about
    38 + 33 = 71 ms, clamped to 50 to 150 ms. So a copy shows its owner about 150 to 170 ms late, against 70 to 80
    ms on this PC: about 80 to 100 ms more. That is under check.py's 200 ms lag target, and inside the drawn-pose
    lag fit's range (33 to 200 ms).
  - **The pose ring.** A copy's T stands about 30 to 70 ms behind the newest pose it holds. The ring keeps 6 poses,
    about 165 ms at 30 a second, so it covers T.
    - A lost pose leaves a 66 ms gap, and a Lynel pose of two parts is lost if either part is (2 %). That can put T
      past the newest pose by more than the ease's 33 ms, for a few frames.
    - The 0.3 s tests are by arrival, so the delay alone does not trip them.
  - **The hand-over.** A claim waits srtt + 4 rttvar + 0.1 s, at most 0.4 s (`coop_sess_hold_s`), about 0.33 to
    0.4 s at a 200 to 240 ms round trip. That is over the round trip, so two claims should not cross. A lost
    reliable message is sent again after its RTO (1.5 srtt + 4 rttvar, about 0.35 s).
- **Runs.** `survey.ps1 -Families Lynel,Bokoblin_Boss` with `TOTK_COOP_EN_POSE_ALL=1`, `_PREPUSH=1`, `_MODELROOT=1`,
  `_EASE=1` and `TOTK_COOP_EN_TEST_POSE=1`, once with `-Net 0,0,0` (build/net-lan) and once with `-Net 100,20,1`
  (build/net-100). One pair alone; a run is judged only at 58 fps or more in both games. The Lynel runs with the
  distance hand-over off (survey_places.ps1), so churn is judged at Bokoblin_Boss only.
- **Pass condition**, the 100,20,1 run (absolute figures: the Lynel's streamed share moved from 33 % to 72 % between
  two runs that changed nothing it used, so a difference of a few points between the two runs decides nothing):
  - The link was on: each game's `link` lines hold 95 to 110 ms on average and lose 0.5 to 1.5 % of packets, with
    no queue full. The 0,0,0 run shows none.
  - The lag: each copy's fitted lag is 60 to 130 ms over its 0,0,0 figure and under 250 ms.
  - The drawn pose:
    - at Bokoblin_Boss, streamed frames over 0.15 m under 10 % per copy;
    - at the Lynel, streamed frames over 0.15 m no more than 15 points over the 0,0,0 run's;
    - eased frames under 10 % of each copy's streamed frames in both places.
  - Sensors and the held weapon: the shapes' gap p95 under 0.01 m, and the weapon lines' place and blow sensor
    within 0.05 m, as on this PC.
  - Arming: the copy armed in 95 % or more of its owner's armed frames, and armed without its owner in 5 % or less of
    its own.
  - Blows: every blow a Link landed on a copy is sent whole and added by its owner.
  - Hand-overs at Bokoblin_Boss: no enemy with more than 3 owner changes inside 60 s, and no more than twice the
    0,0,0 run's changes.
  - Both pauses' hand-overs ok, no FATAL, no new kind of finding.
  - A finding that grows from the 0,0,0 run is read to its cause before it is called the network's or the
    checker's: for example check.py's LAN constants, `NOMINAL_LAG` 70 ms and the drawn-pose lag fit's 200 ms ceiling.
- **First runs** (b8f09eb4, 2026-11-22).
  - build/net-lan and build/net-100 ran beside other pairs (54 and 31 fps) and are not judged.
  - build/net-100b and build/net-lanb ran alone. The Lynel ran at 59.8 to 59.9 fps in both. Bokoblin_Boss ran at 48 to
    56 fps even alone, so by the rule that place is reported, not judged: with the stream on it does not reach
    58 fps on this PC.
  - **The link.** Held 110 to 113 ms on average and lost 0.98 to 1.08 % of packets, with no queue full.
    - The mean is over 100 ms because packets keep their order. In a burst, each packet waits for the slowest drawn
      before it.
    - The pass condition's 95 to 110 ms was miscalibrated for that.
  - **The lag.** Every copy's fitted lag was 180 to 240 ms, against 70 to 80 on one PC.
    - That is over check.py's 200 ms target, and the drawn-pose lag fit stopped at 200 ms. So every copy failed on lag,
      and its pose was judged against the wrong owner moment.
    - Fixed in the checker (4e916946): the lag target, the usual lag and the fit's reach move by the link's logged
      delay plus jitter.
  - **The eased share.** It was about half of each streamed copy's frames at the camp on one PC too: the stream's
    budget of six rotates among its eight enemies. "Eased frames under 10 %" was miscalibrated and is not judged.
  - **Broken by the link, at its cause: the node arms on the reliable stream.**
    - An owner's node-armed attack is told every frame it is on (ENM_ARM), each as a reliable message on the
      enemies' one reliable stream to each player.
    - That stream keeps 64 messages in flight (`coop_ctr.c` WIN), so at about 220 ms a round trip it carries about 300
      a second. A camp of armed Bokoblins asked for more.
    - At Bokoblin_Boss, game B's queue reached 2,048 messages and dropped 541 ("not sent (queue full)" in its table
      line; 0 on one PC).
    - A claim behind that backlog came about 10 s late. The Boss Bokoblin was run by both games from 13640 to 13649
      (check.py's owner finding, roles A o B o), its life differed by 4 and the two showed different clips.
    - Each lost packet also held the whole stream until it was sent again, about 0.35 s. A copy stops a node's arming
      4 frames after the last message (`ARM_FRAMES`), so the Lynel's copies armed in only 79 and 82 % of their owner's
      armed frames, against 100 % on one PC.
    - The missed frames sat inside the copy's armed windows, with its nearest armed frame 0.1 to 0.2 s away on both
      sides: holes, not a shift.
  - **The fix** (`TOTK_COOP_EN_ARM_STREAM`, on by default; `0` the old reliable path; `TOTK_COOP_EN_TEST_FLIP=arms,<s>`
    by turns in the owner).
    - The owner states its node arms latest-only, one message per enemy (ENM_ARMS, `coop_enemy_arm.c`, "The node arms
      streamed"). It goes every second frame while any is on, for 0.3 s after the last ends, and at once at each start
      or end.
    - Each request carries the owner's frame stamp of its unbroken run's first frame and of its last frame on.
    - The copy makes the request while its T is inside that run, so it arms at the owner's moment it shows, whatever
      the delay, jitter or a lost packet. The copy still takes the old message from a game that sends it.
    - Each game's TOTK_COOP_DEBUG log now has a `coop: en: reliable:` line every 5 s: the messages a second queued to
      the players, the five busiest types and the most that waited.
  - **Its pass condition**, one run with the fix on throughout at both places over 100,20,1, and one over 0,0,0 (a
    flip would let the old path's backlog spill into the new path's windows at the camp):
    - over 100,20,1, every copy armed in 95 % or more of its owner's armed frames, and armed without its owner in 5 %
      or less of its own;
    - no "not sent (queue full)" and no owner finding (both games owning) at Bokoblin_Boss;
    - the reliable line's rate under 150 messages a second, and at most 64 waiting;
    - over 0,0,0, arming as before (100 %), the Lynel at 58 fps or more;
    - over both, no new kind of finding against build/net-100b and build/net-lanb.
  - **The fix's runs.**
    - build/net-arms (8952956d to 639626f2, 100,20,1, alone at 58.5 to 59.9 fps): the Lynel's copies armed in 100 and
      100 % of their owner's armed frames (79 and 82 % before). **Pass.**
    - The camp still overflowed: 332 and 1,054 "not sent (queue full)", 2,048 waiting. The new reliable line named the
      rest: ENM_ACT (type 66) at 284 to 291 a second, the Bokoblins' Main request told every frame.
    - build/lan-arms, 0,0,0: the camp armed in 100 % for every copy, with no owner finding. **Pass.** That run's Lynel
      half was lost: a build linked over its exe.
    - Main's repeats latest-only too (96c7b83e: ENM_ACTL; coop_enemy_act.c, "Main's repeats streamed"), then main
      84a67712 merged in (1648675b; the new pose and state packets, version 33). The two runs were build/net-m1 and
      build/lan-m1, on GPU slot 2. The Lynel ran at 59.6 to 59.7 fps. The camp ran at 50 to 52 fps beside another pair:
      its pose figures are not judged, its stream's are.
      - The reliable stream at the camp over 100,20,1: 12 and 23 messages a second, at most 0 waiting, 0 dropped
        (290 a second, 2,048 waiting and 1,054 dropped before). The busiest types are events. No owner finding.
        **Pass.**
      - Arming over 100,20,1: 100 % in both games at the Lynel. **Pass.**
      - The Lynel's drawn pose over 100,20,1: copy in A p95 0.044 m over 2,846 frames, copy in B 0.299 m over 892.
        Over 0,0,0: 0.312 and 0.032 m.
      - The rest of the pass condition over 100,20,1 (the camp's from its 50 fps run: read, not judged):
        - Ownership: no owner finding at either place. No "offer withdrawn (the nearer player's game did not take
          it)" in either camp log, against 7 and 4 in build/net-100b, where that race made the two owners.
        - Hand-overs at the camp: at most 4 changes of one enemy, none to a nearer player inside 60 s; 0,0,0 had 1 to 3.
        - The lag: 190 to 200 ms, against 70 to 90 ms over 0,0,0 (+110 to 130). **Pass.**
        - Blows: every blow sent whole was added (6 of 6 and 9 of 9; 17 of 17 over 0,0,0). Every copy's blow on a Link
          came while its owner had an attack armed (12 and 6). **Pass.**
        - Sensors and held weapons: the shapes' gap 0.0000 m, and the weapon lines 0 over 0.05 m. **Pass.**
          - Not the link's: over 0,0,0 the camp's weapon lines had held weapons 45 to 55 m from the hand times the bind,
            with none over the link.
          - **Read** (build/lan-m1).
            - In game B's five bad windows, the placements measured were 1,200 plus exactly the ones over 0.05 m: four
              weapons a full 300 frames on their hands, and one more measured only part of the time, always 45 to 55 m
              off. Game A had two such windows.
            - They came after the weapons changed hands. In A the Bokoblins let go of four swords and picked them up
              again. In B the copies' weapons were deleted and new ones made for them, and B took the enemies over.
            - The measure's table (`coop_enemy_pose.c` wp_tab) is keyed by the weapon's address. It keeps the holder of
              that holder's last streamed put and is never cleared. A weapon still bound, but no longer the recorded
              holder's held one, was measured against that holder's hand: a new weapon at a freed one's address, or
              one bound to another enemy.
            - The game places a weapon by its own bind, so what is drawn is not in question [inference: the weapon
              lines are the only evidence and they compare against the wrong holder].
          - **Fixed in the measure.** At each placement and sensor read, the recorded holder must still hold that
            weapon (`coop_eq_weapon`) and have been put within the last 2 frames. Otherwise the entry goes, with a line
            naming the weapon, its holder and why. The first gaps over 0.05 m are logged with the weapon, its holder,
            its bind's parent and the holder's own weapon.
          - **Pass condition**, one run of the camp over 0,0,0 on a GPU slot:
            - the weapon lines 0 over 0.05 m, sensors included;
            - the dropped-entry lines name the weapons that went to another holder or were let go;
            - no other finding changes against build/lan-m1.
          - **Run** (build/lan-wp, a9ee6b3b on main 1c060021, slot 2; A 53.8 and B 54.6 fps, under 58, so by the rule
            not judged on what is drawn).
            - The weapons changed hands again: 11 let go in each game, and 8 and 3 picked up.
            - The weapon lines: 0 over 0.05 m in every window in both games, the sensors included (B had 51 to 132 a
              window before).
            - 22 entries went:
              - mostly "still holds it but is no longer streamed", the pick's turns;
              - 5 "holds no weapon": Sword_109, Lsword_108, Sword_106, Sword_108 and Lsword_113, let go;
              - in A, Weapon_Sword_109 at 1580412a0, the address of an Lsword_108's holder earlier in the run. A freed
                actor's memory is reused, so a table keyed by address goes stale.
            - The camp's verdict: PASS, with no findings.
            - So it was the measure, not the drawing. The cause is the reused and let-go weapons.
  - **A Main enter after a stop, and the requests' clock** (the lead's review of 96c7b83e; fix in main 6e20cedc).
    - The case: a stop, then the same verb asked again. The enter goes reliable and its repeats latest-only. A repeat
      came first, the late enter was let go of as older, and the repeat only cleared the stop, so the copy stayed in
      the old root. Main now enters on any request after a stop (en_act_precalc).
    - Read: a request's time is its sender's own session clock (`coop_sess.c` coop_sess_frame_ns), on that PC's
      counter.
      - Another game's clock does not continue it: two PCs' counters are apart, and on this PC the two games share
        one counter, so the runs here could not show it.
      - It also steps back when 100 ms off its counter.
      - So the newest-time rule (`en_act_msg` in_ns) now starts again for another sender (`in_from`). A request over
        2 s older than the newest is taken as a step of that clock, not as a late one: a late reliable request comes at
        most about 1 s after its repeats.
      - Each request let go of is counted, enters apart from repeats, and the first 20 are logged with their age.
    - **Pass condition**, the camp over 100,20,1 on a GPU slot:
      - the enters let go of are counted;
      - each copy's command matches its owner's in 95 % or more of frames (check.py's command share), with no
        "anim" finding that build/net-m1 did not have;
      - no request let go of by more than 2 s.
    - **Run** (build/net-stop, 7a298bfb on main 02e8b6f9, slot 1; A 49.8 and B 50.3 fps beside another pair, so by the
      rule not judged on what is drawn).
      - Let go of as older: 11 enters and 7 repeats in A, 6 and 6 in B.
      - The enters were 195 to 388 ms older than a repeat already put in: one resend's wait, the lead's case. The
        repeats were 17 to 21 ms older, a repeat read after a newer request.
      - No request was let go of by more than 2 s.
      - Every copy's command matched its owner's in 97 to 100 % of frames, with no anim or owner finding. So the
        copies entered on the repeats that followed (the enter on a change of verb, and main's enter after a stop).
      - The camp's own findings: none. The run is FAIL only on one engine call refused under a copy's action, and the
        sync audit.
      - That call: the copy 15e7912a0, a Bokoblin archer, in verb 169, had "the drop record main+0x1b738e4" refused
        (from main+0x1b6fa40). It is not the link's: the same copy's Weapon_Bow_003 was let go on its owner's word
        (EQUIP, "its owner's enemy holds nothing there"). So "nothing carries" may be the checker's list missing EQUIP
        drops. Routed to the lead.
- **Two PCs' counters** (the lead's question, 2026-11-22).
  - **Read.** Every stamp the enemy sync sends is its sender's `coop_sess_frame_ns`, on that PC's counter:
    - a state's `s.ns`, a pose's `ns`, an action request's `ns`, a shot's `ns`, the node arms' runs and the
      declaration's `ns` (the last never read).
    - The receiver compares them only against that sender's T, `coop_sess.c` clock_step: this game's stamp minus the
      smallest offset of the last 3 s, eased; jumped when 250 ms off for a second.
      - That covers the states and their blend, the take-over windows' state times, the pose ring and its blend, the
        arms runs, the ACT queue's due times (en_shot_T_of) and the shots (peer_T).
      - ACT's newest-time rule compared one sender's stamps only, now reset for another sender (7a298bfb).
    - The players' stand-ins used the owner's world clock with an offset of their own (`coop_players.c` woff_us), not
      the counter. Since the glide fix (below, "The stand-in's glide stutter") they are shown at their owner's T on
      its frame stamps as well; the world clock stays for a state without one.
    - The entity sync, the transport's round trips, the spawn sync and the ground measure local durations only.
    - Not on the synced clock, by design: the flip test's windows and `TOTK_COOP_EN_TEST_DROP` (test only), and the
      checker's record, which pairs the games by the PC's counter.
  - **Test** (`TOTK_COOP_TEST_CLOCK=<offset ms>,<ppm>`, `survey.ps1 -ClockB`): game B's stamp as another PC's counter
    would read it. The record and the flip test stay on the PC's counter (`coop_sess_frame_pc_ns`). Any comparison of
    another game's stamp with this PC's raw counter would show under it.
  - **Pass condition**, the Lynel and the camp over 0,0,0 with `-ClockB 3600000,100` (an hour ahead, 100 ppm fast)
    on a GPU slot, against build/lan-m1:
    - B logs the skew;
    - check.py pairs the games: frames compared within 20 % of lan-m1's;
    - every copy's lag 70 to 90 ms in both games;
    - arming 95 % or more with the owner and 5 % or less without;
    - no owner finding and no request let go of by more than 2 s;
    - the node arms' "not taken" count 0;
    - shot replays stated equal to made;
    - drawn pose and stutter within lan-m1's pass or fail at each place.
  - **Runs.**
    - build/lan-clk: 3fb3af49, the Lynel at 59.8 fps, the camp at 52. The camp's streamed frames were 4.6 % over 0.15 m,
      against 0.2 % unskewed on the same build (build/lan-clk0) and 0.1 % in lan-m1.
    - **Read: the test's probe, not the sync.** The drawn-pose probe's root and drawn moments (`coop_enemy_pose.c`, its
      values 21 and 22) are the copy's stamp minus its owner's: exact on one PC's one counter, an hour out under the
      skew. check.py paired the skewed game's copies an hour from their owner's frame and fell back unevenly.
    - Fixed (d00646d1): the drift runs from the counter's zero, so a game's skew at any PC moment follows from its
      setting, and check.py takes the two games' skews out of those values (clock_skews).
    - build/lan-clk2 (d00646d1, slot 1; the Lynel at 59.5 and 59.4 fps, judged; the camp at 46.9 beside another pair,
      read only), against build/lan-m1 and build/lan-clk0:
      - B logs the skew, and check.py pairs 197 and 1,087 actor-seconds (204 and 1,101 to 1,115 unskewed). **Pass.**
      - Every copy's lag 70 to 100 ms. Arming 100 % with the owner, 0 % without. No owner finding. **Pass.**
      - Requests let go of: 4, at most 24 ms older. The node arms' "not taken": 0. **Pass.**
      - Shot replays: as stated, but one extra prepare and shoot made of B's, as in lan-m1. **Pass.**
      - Streamed frames over 0.15 m: the Lynel 1.1 % (1.3 % in lan-m1), the camp 0.1 % (0.2 and 0.1 %).
      - Stutter at most 0.94x and 1.04x (1.11x and 0.80 to 2.17x unskewed). **Pass.**
      - The two take-over step-backs of lan-clk did not come again.
      - One finding: the Lynel's copy, drawn pose p95 0.39 m in the 3 s after a change of owner.
        - **Read:** it is the stream's range, not the link, the skew or the new owner's controller.
        - The copy is game B's, the old owner's, after A took the Lynel over at 24959.17. B's Link was then 51 to 54 m
          away. A's pick logged "chosen 0, beyond 3 (nearest 48.9 m)": past the stream's 40 m reach, so A sent no pose.
        - B's copy eased off the old pose in 8 frames, then drew its own clips for 1.9 s (24959.30 to 24961.15), visible
          at that distance.
        - The stream came back when B's Link closed to about 37 m (24961.17), and left again at 44.7 m (24962.75).
        - The other take-overs in the run and in lan-m1 and net-m1, with the Links nearer, held p95 0.015 to 0.033 m.
        - So the checker's take-over measure judges frames the stream does not reach by design (pose_all_pick, 40 and
          45 m). Whether it should count them apart, or the stream reach further, is the pose builder's and the
          lead's call.
        - **Covered by af0d7e14** (in main since 7a8458ee, after this run's build): the pick takes enemies at 100 m
          and lets go at 110 m, the byte budget still capping, so this Lynel at 51 to 54 m would have been streamed.
    - **So two PCs' counters, an hour apart and 100 ppm apart, are read right by every enemy stream.** The only
      misread was the test probe's.
        - Effects by key: each owner's matched in the copy's game. **Pass.**
      - **Not judged:** the camp after the Main repeats went latest-only. No run of it over the link at 58 fps or more
        exists. Its stream and ownership figures stand; its pose, command and churn figures are unjudged.
      - **Builds must match.** A game without these commits paired with one that has them loses its node arms
        silently, and a Bokoblin copy's Main stops every half second for want of repeats. Both say version 33, so
        nothing refuses the pair: a version or capability bump at merge is the lead's call.
  - **Main's new packets under loss** (asked by the lead; 100,20,1 against 0,0,0, the same build):
    - Poses refused for want of their key, of those taken: 0.8 to 1.2 % at the camp; at the Lynel 4.7 % in A (62 of
      1,309) and 0.8 % in B. Over 0,0,0: 0. A Lynel pose is two parts, so a key is lost if either part is, and up to
      five poses after it go.
    - The frames the ease covers then are poor:
      - over 100,20,1: copy in A 45 eased frames, 40 of them over 0.15 m, their step p99 1.11 m against 0.44 m
        streamed; copy in B 117 eased, 79 over, step p99 0.86 against 0.36 m;
      - over 0,0,0: 45 and 5 eased frames, step p99 0.53 m.
    - States refused for want of their key: 0.65 to 1.0 % in both places (0 to 7 over 0,0,0).
      - The copies' longest gap between two states taken was 149 and 150 ms over 100,20,1, against 50 ms with the
        unpacked states on the same link (build/net-arms) and 36 to 43 ms over 0,0,0. That is longer than the copy's
        clock buffer (50 to 150 ms, here about 65 to 85).
      - Stutter then failed at the Lynel: 1.71 and 1.95x over 100,20,1, against 1.11 and 0.83x over 0,0,0 and 0.79x
        before the packet. That the state gaps cause it is an inference: the comparison with 0.79x spans the merge of
        main, which changed more than the state packet. One Lynel run over 100,20,1 with `TOTK_COOP_EN_STATE_PACK=0`
        would decide it.
    - **A real cost of both packets under 1 % loss, at their cause:** a lost key costs every delta until the next
      key. The fix belongs in the packets (not built here; the packets are the pose builder's):
      - send each key twice, a frame apart, which would make a lost key 1 in 10,000;
      - or base the deltas on the key the copy has acknowledged.
    - **The fix: deltas told against a key the copy holds** (2026-11-22, the pose builder; the lead's order after the
      pick's range).
      - **Why not keys twice.** Key poses are about 38 % of the pose stream's bytes: at the Lynel, 62 keys of about
        850 bytes against 312 deltas of about 280 in 5 s (from the wire line's counts and its 76 bones; an estimate).
        Twice would add that much on every link. At the camp the budget (180 KB/s) already binds, so it would stream
        fewer enemies.
      - **The losses are more than plain loss, too.** At the Lynel A refused 62 poses, about 12 keys of the 225 it
        took, 5 %, where two parts at 1 % predict 2 %. The latest-only slots keep the newest by arrival
        (coop_ctr.c `take_unreliable`), and the link's +-20 ms is wider than the 33 ms between two poses, so a later
        part can be overwritten by an earlier. A repeat helps only the plain loss; a delta told against a key the copy
        is known to hold is refused for none of them.
      - **The change.**
        - Each copy tells its owner, latest-only (ENM_KACK, 98), the newest pose key and state key it holds for each
          of that owner's enemies, about 30 times a second.
        - The owner keeps its last 4 keys of each stream. It tells each delta against the newest of them that every
          player whose answer for that enemy is under 0.5 s old holds. With no such answer (a new copy, an older
          build), or answers none of which names a key it still keeps, against its newest key, as before. The answers
          never force a key: over a link slower than the kept keys' span, each forced key would be a new newest no
          answer named yet, and every pose would go as a key.
        - The copy keeps its last 4 keys of each stream (2 before), as the key a delta names may be a round trip old.
        - No wire change in the pose or the state: each already names the key it is told against.
        - A copy decoding against its last good key was not taken: an unsent bone or word means "as in the named
          key", so another key gives wrong values.
        - Over a fast link the answer comes in a frame or two, so about one delta in five after each key is told
          against the key before, 6 to 7 poses old. Over 100 ms most are told against a key 7 to 13 poses old, so
          they grow.
        - Not covered: a stream's first round trip (no answer yet), and slower links. The 4 kept keys span 0.8 s of
          poses but only 0.33 to 0.44 s of states (60 a second, a key about every 110 ms, build/kack-lynel-on). So
          past a round trip of about 0.3 s, a state answer names keys the owner no longer keeps, and the deltas go
          against the newest, as before.
        - The answers' 0.5 s freshness against that span is safe: the copy lets a kept key go only after 4 newer ones,
          which its owner kept after it, so a key the owner still keeps is still held (the lead's review of d1da1cbc).
          kack_send's read of st_rx runs in phase 0 under en_lock, after every st_latest of the frame (en_copy_phase0
          and remake_pass), on the same thread: no race.
        - `TOTK_COOP_EN_TEST_FLIP=keyack,<s>` flips the owner's choice (on: the held key; off: its newest).
      - **Pass condition**, the stream's settings and `TOTK_COOP_EN_TEST_POSE=1`. Not judged under 58 fps; the camp
        only with the other slot free.
        - First, the Lynel over `-Net 0,0,0` with the flip every 7 s and `TOTK_COOP_EN_TEST_KEYDROP=5` (every fifth
          key pose not sent): in the on windows 0 poses refused for want of their key, in the off windows about 5
          for each key left out; pose KB/s on within +10 % of off (the fast link's cost).
          - **Result** (build/kack-drop, 2026-11-22 14:51, 59.8 to 59.9 fps): **passed.**
            - Poses refused for want of their key: on windows 0 of 826 in A and 1 of 1,218 in B, against off windows
              144 of 691 and 172 of 853 (93 and 57 keys left out).
            - Pose KB/s on against off: A 9.4 against 8.6 (+9 %), B 7.1 against 7.8.
            - Drawn pose, streamed frames: on p95 0.035 and 0.034 m (2 and 8 over 0.15 m), off 0.456 and 0.469 m.
            - States refused: on 0 and 3, off 1 and 3. B's 3 with it on were not read.
            - The run's FAILs (drawn pose p95 0.18 and 0.33 m overall, and after the changes of owner) are the off
              windows' refusals; the on windows have none.
        - Then over `-Net 100,20,1`:
        - The Lynel and the Bokoblin camp, the flip every 7 s: in the on windows, poses and states refused for want of
          their key at most 0.1 % of those taken in both games (a state's "taken" counts the deltas decoded; keys
          come through their own slots), while the off windows show the old rate. Pose KB/s
          on within +20 % of off, and frame time within 1 ms. At the camp, unstreamed copy frames on at most 1 point
          above off.
        - The Lynel with it on throughout: stutter at most 1.2x (0.83 to 1.11x over 0,0,0); the eased frames' step
          p99 at most 0.6 m (0.53 over 0,0,0); the longest gap between two states taken at most 60 ms.
      - **Result over `-Net 100,20,1`** (2026-11-22, the Lynel; the camp not run yet, for want of a free PC): **the
        poses and the stutter pass; the states at a change of owner, A's pose bytes and A's longest state gap do not.**
        - The flip run (build/kack-lynel, 59.6 / 59.7 fps, survey-builder's pair in the other slot):
          - poses refused: on 0 of 844 and 0 of 334, off 14 of 851 (1.65 %) and 5 of 330. **Pass.**
          - states refused: on 5 of 629 (0.79 %) in A and 0 of 612 in B, off 10 of 551 (1.81 %) and 0 of 742.
            **Fails in A.** They come 0.1 to 0.7 s after a change of owner, in the epoch's first round trip, before any
            answer names a key of the new epoch (the case listed as not covered).
          - pose KB/s on against off: A 3.8 against 3.0 (+27 %), B 7.7 against 6.8 (+13 %). **A fails the +20 %**,
            on a stream of a few KB/s: the deltas told against keys 7 to 13 poses old are larger, as expected.
          - frame time 16.73 against 16.76 ms in A, 16.70 against 16.75 in B. **Pass.**
          - drawn pose, streamed frames: on p95 0.024 and 0.032 m, off 0.044 and 0.176 m.
        - With it on throughout (build/kack-lynel-on, 58.6 / 58.3 fps, net-builder's pair in the other slot):
          - stutter 0.90 and 0.80x, against 1.71 and 1.95x before (net-builder's build/net-m1). **Pass.**
          - eased frames 9 in A and none in B, against 45 and 117 before: too few for a step p99. **Pass.**
          - the Lynel's longest gap between two states taken: 66 ms in A and 57 in B, against 149 and 150 before
            (36 to 43 over 0,0,0). **A is 6 ms over the 60 ms.**
          - poses refused 2 and 2, states 2 and 8 (62, 12 and 22, 26 before).
        - A's pose bytes +27 % on a lossy link: accepted (the lead, 2026-11-22).
        - **The states at a change of owner** (the lead's order: the tester watches them). An epoch's first 0.2 s
          goes as keys, and the first answer naming one of them comes a round trip after its first, about 0.25 s
          over 100 ms. So the deltas between were told against a key nobody had confirmed.
          - **The change.**
            - With the answers on, an epoch's every-state keys go on past 0.2 s until an answer names one of its
              kept keys, at most 0.6 s.
            - Only one key in ST_KEY_EVERY of those is kept, by the owner and the copy alike: the owner marks the
              others ST_F_UNKEPT, and the copy takes them as states without keeping them. So the 4 kept span 0.4 s
              on both sides, not 4 frames, and an answer a round trip old still names one the owner keeps.
            - An owner of an older build marks none, so its copies keep every key as before.
            - The copy's state wire line now comes whenever it took or refused states, not only when it sent some,
              so each game's refusals can be placed in time.
          - **Pass condition**, the Lynel over `-Net 100,20,1`, the stream's settings, with it on throughout, at
            58 fps or more:
            - no state refused for want of its key in the 1 s after any change of owner, in either game;
            - states refused at most 0.1 % of those taken over the run;
            - state KB/s within +20 % of build/kack-lynel-on's.
          - **Result** (build/kack-epoch, 2026-11-22 15:16, 59.8 / 59.7 fps, moblin-builder's pair in the other slot):
            **the changes of owner pass; the run's total does not.**
            - No state refused in the 1 s after any of the Lynel's 5 changes of owner, in either game. **Pass.**
            - States refused over the run: A 8 of the 1,444 deltas B sent (0.55 %), B 7 of A's 1,624 (0.43 %).
              That is against 1.8 % before (build/kack-lynel's off windows), but **over the 0.1 %**. A's 5 came 1.2 to
              2.2 s after the Lynel's first claim, past the 0.6 s; the rest are spread out, one every 5 to 10 s.
              Deltas told against the newest because no kept key was held by all: 9 in A, 1 in B. So most of the
              refusals come with no fresh answer at all, and the counters do not say for which enemy.
            - Bytes a state 271 and 291 against 272 (+0 to +7 %). **Pass.**
            - Stutter 0.78 and 0.84x. The Lynel's longest gap between two states while it moved: A 122 ms just after
              its first claim, otherwise at most 54 ms; B 166 ms once. From 25471 s its owner's clip stood (its clock
              held at 2.08) and sent a state a second, so A's lines read 1 s gaps there.
            - Placed (build/kack-refuse, the line for each refused state, 59.8 fps): A refused none. B's 5 were all a
              resting Bokoblin_Guard_Junior's last delta, 2 to 4 s old, read again under the newer keys that had
              replaced it. The state shown was the newer key's, so nothing was lost; it was counted refused once
              each. The owners' lines also showed answers naming kept keys four behind their owner's: an unkept key
              came over a kept one on their shared latest-only slot before the copy read it (the lead's review).
            - **Fixed so:** a delta older than the key read is not decoded nor counted refused, and an unkept key goes
              on its own slot (ST_UNKEPT_SLOT), the copy reading both.
            - **Result** (build/kack-refuse2, 2026-11-22 15:34, 59.9 fps both):
              - states refused 0 and 0, of 3,190 and 2,817 deltas sent. **Pass.**
              - bytes a state 280 and 284 against 272 (+3 to +4 %). **Pass.**
              - the Lynel's longest gap between two states 50 ms in both games. **Pass.**
              - eased frames 0 and 10.
              - stutter 0.66x (A's Lynel) and **1.23x (B's), just over the 1.2**. Its state gaps were at most 50 ms,
                so not them. **Placed** (from the records): A made the copy while its owner set off; the first state
                put on it, 0.5 s later, moved it 1.12 m in one frame onto its owner (26419.08 s, Wait to Move_Normal).
                That one second holds 36 % of the copy's summed acceleration, so without it the figure is about 1.0x
                (an estimate). check.py leaves a copy's first-frame snap out only over 1.5 m (TELEPORT_M). In the other
                runs the Lynel stood while its copy appeared (first steps 0.09 to 0.12 m). Not the key wire: a copy
                made behind a moving owner.
          - **The camp** (build/kack-camp, the flip every 7 s, 2026-11-22 15:39): **not judged**, 49.1 / 49.5 fps, as
            net-builder's pair took the other slot a minute in. Read anyway:
            - states refused in the on windows 0 of 9,377 and 0 of 4,928, against 1.42 and 1.26 % off;
            - poses refused in the on windows 28 of 10,236 (0.27 %) and 13 of 6,297 (0.21 %), against 0.90 and
              1.18 % off: **over the 0.1 %**. The camp's pick changes streams often, and a new stream's first round
              trip has no answer (the case not covered); that they come there is unverified, as the poses have no
              line per refusal yet;
            - pose KB/s on 48.9 and 78.2 against off 54.6 and 83.7; frame time on 19.31 and 19.39 ms against 20.18
              and 20.15;
            - unstreamed copy frames 0.2 % on against 0.1 % off.
          - **The camp's pose refusals placed** (build/kack-camp-refuse, the line for each refused pose, 52 fps, not
            judged): 51 in A and 18 in B. Nearly all are in a copy slot whose newest pose came 3 to 54 s before: a
            stream the pick dropped and took again. The owner's slot was made anew, so the stream began again from
            pose 1 with a new key, then deltas told against it with no answer yet ("no answer from anyone"). Where
            that key was lost or late, the next five poses were refused (A's cell 969: poses 2 to 6 naming 0c7b,
            held 0be4 0bde 0bd8 0bcf from the stream before). The states' epoch case, in the poses.
          - **The fix**, as the states': a new stream's poses go as keys until an answer names one of its kept keys,
            0.6 s at most. Only one in POSE_KEY_EVERY of those is kept, by the owner and the copy alike; the others
            are marked PK_UNKEPT (0x40 of the B byte) and go under their own part keys (+32), the copy taking them as
            poses only.
            - **Pass condition**, the camp over `-Net 100,20,1` with the flip every 7 s, both slots held
              (gpu-slot.ps1 -Both), at 58 fps or more:
              - poses refused in the on windows at most 0.1 % of those taken, in both games;
              - pose KB/s on within +20 % of off;
              - unstreamed copy frames on at most 1 point above off;
              - frame time within 1 ms.
            - **Result** (build/kack-camp2, both slots held, 59.1 / 59.4 fps): states pass (refused 0.02 and 0.04 % with
              the answers on, 1.09 and 1.11 % off), unstreamed frames pass (0.0 % on, 0.1 % off), frame time within
              0.2 ms. Poses refused with it on 0.30 % in A (28 of 9,344; off 1.01 %) and 0.07 % in B (6 of 8,088):
              **A fails**. Pose KB/s on 56.5 against 46.1 in A (+23 %, over the +20 %), 66.0 against 58.7 in B.
              - Every on-window refusal was again a stream taken back after a gap, of 10 to 56 s. This time the
                owner's slot had lived through the gap, so its stream counted as running and never waited: the
                copy's only answer was the stale one from before, and the deltas went against the owner's new key.
                The wait came 9 times in A and none in B.
              - **Fixed so:** a stream the pick left for more than 0.5 s (POSE_RESUME_NS) begins anew, with a key and
                the wait.
            - **Result** (build/kack-camp3, both slots held, 59.5 / 59.4 fps, 2026-11-22 16:10): **passed.**
              - poses refused with the answers on: 6 of 9,147 in A (0.07 %), 0 of 5,617 in B; off 0.74 and 0.42 %;
              - states refused with them on: 4 of 12,324 (0.03 %) and 0 of 6,552; off 1.13 and 1.18 %;
              - pose KB/s on against off: 40.2 against 45.0, 64.6 against 68.3 (lower with the answers on);
              - unstreamed copy frames 0.1 % on, 0.0 % off;
              - frame time 16.76 and 16.78 ms on, 16.83 and 16.85 off;
              - new streams waited for an answer 81 and 67 times; unkept keys taken 63 and 78.
              - A's 6 left: one Bokoblin_Middle's four poses naming a key not yet come, and two single ones, in
                steady streams (their newest pose 66 to 244 ms old).
- **A new copy's first frame** (2026-11-22, the lead's order; build/kack-refuse2's B Lynel, stutter 1.23x).
  - **Read.** A placed enemy's actor is made by the game when its area loads, at its own placement. Its cell is made
    in its first calc, EM_NEW, and the game draws that frame where it made it. Phase 0 binds it as a copy only on the
    next frame, and its pre-calc then puts it at its owner's place. The frame records (written at GameDataMgr::calc,
    before the enemy pass, so each holds the frame before) show it: frame 2884's record has the game's place, turn
    and Wait clip at clock 0.5, frame 2885's the owner's place and Move_Normal at 9.0, 1.12 m on.
  - So a new copy stands one frame where the game made it. Pass 1 also read no states for an entry before its
    actor was bound (`e->cell < 0`), so there was nothing to put it at sooner. A run-time copy is made at its owner's
    place (spawn_make, from the SPAWN or the re-make's state), so only placed enemies show it.
  - **The change.**
    - Pass 1 reads the states of an entry another game runs before its actor here appears. Its keys and answers are
      then warm when the actor comes.
    - A new actor's first pre-calc (EM_NEW), whose placement's entry another game runs, is put at that entry's state
      at its owner's T before its first calc and draw.
  - **Pass condition**, the Lynel over `-Net 100,20,1`, the stream's settings: each copy that appears has its first
    frame record within 0.3 m of its owner at T; the log says each such put; no other change in the run's figures
    (stutter and drawn pose no worse than build/kack-refuse2, fps 58 or more).
  - **Result** (build/newcopy, 2026-11-22 16:28, 59.6 fps both): the put came once, A's Lynel copy, **0.00 m** from
    where the game made it, as its owner stood then. No figure worse: stutter 0.76 and 0.81x (1.23 before), drawn
    pose p95 0.17 and 0.25 m. **The moving owner's case was not exercised**; net-builder's build/chu-act Zombie_Boss
    (a Chuchu copy dropped 1.03 m from its placement height in its first put, 6.33x) is the next check.
  - **Taken out of main for tonight's build** (the lead, 5721bcf4), its review's four points, **fixed so**:
    - The put is put()'s teleport (main+0x45ce70), read: with no physics component (actor+0x228, then +0x50) or no
      body record it writes only the actor's two transforms; with them, the body's own setter. Each step tests for
      none, so an actor whose body is not made yet is safe.
    - No lock in the pre-calc: phase 0, under en_lock, publishes the places (nc_publish), and the pre-calc reads them
      by a seqlock. The put is looked for again next frame while the table is being written, and is given up only
      when the table has nothing for it.
    - An entry is published only as cell_resolve would bind it: this life (id.b), no live actor of it bound already,
      its name (the actor's must match), its owner's newest state under 1 s old.
    - Pass 1 reads an entry whose actor has not appeared one frame in 8, timed: at most 0.17 ms a second in all
      (build/newcopy-zb, newcopy-ly).
  - **Result** over `-Net 100,20,1` (2026-11-22 16:40, both runs beside net-builder's pair, 51 and 53 to 56 fps, not
    judged on frame time):
    - Zombie_Boss (build/newcopy-zb): six puts, 0.00 to 0.28 m. Net-builder's Chuchu (6.33x in build/chu-act) read
      1.12 and 0.45x. Its own 1.03 m put did not come in this run. The run's FAILs (element touches with the Condition
      bit off, 110; differences held) were in net-builder's run before the change too.
    - The Lynel (build/newcopy-ly): one put, 0.01 m; stutter 0.96 and 1.06x. Its FAILs: error p95 0.41 m in A, and
      draws and put-aways found 33 % in B's copy, new in this run. The copy's first-state draw lines read the same as
      before the change, so not from it as far as read; not placed.
    - **A moving owner at a copy's coming is still not exercised**: no run of these had one.
  - **Net-builder's read** (its build/chu-snap at Zombie_Boss, on main e7cc749d: the put of 35c84507, before the rework; 49 to 51 fps, not judged): 13 puts
    in A with real gaps, among them an Enemy_Chuchu_Electric_Junior at 1.02 m and another at 0.36 m, and two
    Zombie_Boss_Junior at 0.23 m; none in B. No first-frame stutter FAIL left, stutter at most 1.14x. Before the put,
    build/chu-act2 had three such copies at 0.56 to 1.39 m.
  - **A copy made far from where the game makes it** (the survey case newcopy-moving, tools/coop/survey_places.ps1:
    game B travels to the Lynel's place at 60 s, not 26, after A's Link has stood before it since 26 s;
    build/newcopy-mv2, 2026-11-22 16:59, over 100,20,1, 57.4 / 56.8 fps): **proved**. B's new copy was put 28.54 m from
    where the game made it, as the Lynel had walked from its placement. Its first frame record is at its owner's
    place (0.00 m from A's 190 ms before), and so is each after. Its first frame still plays the game's own Wait
    clip; its owner's clip from the next. Stutter 1.11 and 0.88x. The owner's root stood in those frames, so a root
    in motion at that moment is still not seen; the put's place is its owner's at T either way.
    - The first two tries put B elsewhere: a travel away and back (TOTK_COOP_TEST_TRAVEL_BACK) returns a Link to
      where it stood before its one travel, its start, not the place (build/newcopy-mv); and survey.ps1 -Pair with
      no -Families halves the cases between the pairs, so a lone case needs -Families special-<case>.
              - B's claim had no answer from anyone for its first 1.6 s (53 deltas told against its newest key, past
                the 0.6 s): A's copy entry came late. None of them was refused.

### The survey's forced moves: a Talus's thrown arm and a hanging Horriblin (2026-11-22, the parts-hang builder)

Two findings of the forced-move cases (the survey builder's build/survey-force2 and survey-force3, 2026-11-21).

**1. The Talus's thrown arm (cause B).** In `talus-throw` the throw and the regrowth played in both games, but each
arm was asleep in one game (state 6, death word 0x930f) and awake in the other (state 4) for 8 to 50 s, 2 to 5 m and 40
degrees apart, with different draw masks.
- **What happened** [seen: both games' logs and records]. The arms' owner was the game that ran the Talus at their
  first throw, and stayed so: the left arms B's, the right arms A's, while the Talus changed owner five times. At its
  landing an arm's death began; its entry went to "dying" in both games. The game puts a thrown arm back to sleep
  (its death table's RequestSleep) and wakes the same actor at the next throw's prepare [read: research enemy/moves
  Talus-arms.md 2 and 5]. So the actor never went and its entry stayed "dying" for the rest of the run: the owner's arm
  was awake again with no death, while its copy, woken by the replayed prepare (coop_enemy_shot.c), was asked its death
  again in the same second ("death: asked of the copy ... from its owner's stated state") and slept. And a "dying"
  part is never claimed for its enemy (coop_enemy.c own_pass), so the arms never went with their Talus.
- **Fix at the cause.** A holder or reserve child's death ends in its sleep, and its next use is the same life
  again. The game that runs it sees its actor awake with no death word after a death (`coop_enemy_hit.c
  en_reserve_woke`): its entry is live again, and it tells the other games (DEATH_END with `woke`), whose copies are
  live again and are asked no death until a new DEATH comes, whatever a state shown a frame late still says. A copy
  is taken as woken before that word too, by a prepare of its record in its own game (`en_reserve_prepared`): the
  replayed prepare comes as early as 50 ms after its owner's, before the owner can see its arm awake. And a part goes
  with its enemy while it lies in its reserve after a death (asleep, or woken here), so the game that runs the Talus
  runs its sleeping arms and wakes them itself. The off-by-default TOTK_COOP_EN_RESERVE_SLEEP (free the entry at the sleep),
  never run, goes.
- **Pass condition** (`survey.ps1 -Cases talus-throw`, one pair alone at 58 fps or more, the move proved):
  - no `dead`, `drawn`, `pos` or `rot` finding on an arm longer than 2 s;
  - no `part-owner` finding, judged now on a sleeping arm too (check.py left out every part with a death word, which
    hid this one);
  - no `parts-count` or `parts-shown` finding longer than 2 s;
  - every forced throw's arms woken and thrown in both games ("prepares its projectile" and "shoots" lines in the copy's
    game for each throw its owner made), and the arm's entry live again in both after each regrowth ("lives again").
- **Run** (build/parts-talus, on a45f07f5, beside another pair (the GPU slots), 59.6 fps in both games; proved: forced 9 times, Throw_L
  played as owner and copy in both games, 82 to 165 frames each). **Passes on life and owner; fails on place, turn and
  mask, all asleep or held.**
  - No `dead`, `part-owner` or `parts-count` finding (the old record, re-judged with the corrected part-owner: 4, 4 and
    1). Every second both games list an arm, it is awake in both or asleep in both: it sleeps and wakes in the same
    second in both, through the Talus's change of owner at 6438, where the left arms' owner went with it.
  - Per frame, the arms' copies stand p50 0.07 to 0.14 m and p95 0.22 to 0.51 m from their owners (p50 3.0 to 15.4
    and p95 13.5 to 19.0 m before); the lower arm's 0.48 and 0.51 m at p95 are over the 0.3 m bound, in its flight.
  - Left: the upper left arm's `pos` (36 s, 2.1 m), `rot` (57 s, 43 degrees) and `drawn` (57 s), the lower one's
    `drawn` (14 s). 46 of the place seconds are both games' arms asleep: each lies where its own game's flight ended,
    the copy about 2 m off and 1.6 m higher, as its death is asked on the DEATH message, before its shown state reaches
    the landing. A sleeping arm's place is not shown (it wakes at the Talus's hand). The rest are held or thrown.
  - **The draw mask, an open finding (cause A, "The AI's hide").** Held at the Talus's hand, the owner's arm reads
    drawn bit 0 and its copy 1; thrown, both 1, with the copy's not-drawn mask set by its owner's stated hide. The arm's
    graph hides it in Sleep and Prepare and shows it in flight (research enemy/moves Talus-arms.md 1), so the readings
    fit a drawn bit of 1 for drawn, and an AI hide stated the other way round for this node: the owner's log says "asks
    to be drawn" as its arm is held and "hidden" as it is thrown. If so, the copy's game draws the held arm beside the
    body's own and hides the thrown one. Not settled: the pictures did not show the Talus, and the Chuchu and Aerocuda
    readings of the hide's polarity (research enemy/gaps R62, R64) disagree.
  - **Found and fixed** (b017078e): the AI's hide read OneShotModelSetVisible's input from the wrong place. The calc
    (main+0x2545e18) reads IsVisible as the byte that [node+0x20] points to, and sets the drawn bit for nonzero [read];
    the hook read the byte at node+0x20 itself, the low byte of the pointer, a fixed and arbitrary value per node
    instance. Every enemy on screen in the run read the drawn bit set, in both games [seen]. This changes the Chuchu's
    spring-out and the Aerocuda's perch too, whose earlier readings rested on that byte.
- **The hide fix on the Chuchu and the Aerocuda** (the lead, 2026-11-22: b017078e changes their hide too). One run of
  each survey place (Chuchu, Toby) with tonight's settings (`TOTK_COOP_EN_POSE_ALL`, `_POSE_PREPUSH`, `_POSE_MODELROOT`,
  `_POSE_EASE`, `TOTK_COOP_EN_TAKE_RESUME`, `TOTK_COOP_EN_HO_EASE`, `TOTK_COOP_EN_TEST_POSE`, all 1), at 58 fps or more.
  **Pass:** an AI hide request is seen on an owner of the family ("ai hide: ... asks to be hidden"); on the owner, the
  drawn bit follows its AI's last request (hidden: 0, drawn: 1) in the seconds after it; whether each enemy of the family
  is drawn (drawn bit set, no not-drawn mask) agrees between the games in 95 % or more of its paired seconds within
  20 m of both Links, outside a game's stand; no `drawn` finding of the family longer than 2 s.
  - **Runs** (build/hide-fix, on f3bcaabc, one slot each beside another pair).
    - **Aerocuda** (Toby, 59.6 and 59.8 fps): drawn alike in both games in all 104 paired owner and copy seconds, 5 of
      them within 20 m of both Links; no `drawn` finding. Its owner asked to be hidden and then drawn (B), but before the
      record listed it: the perch's hidden stretch itself was not compared. **Passes on what was compared; the hide not
      exercised.**
    - **Chuchu** (53.9 and 52.6 fps): **not judged**, under 58 beside the other pair. Its owners only asked to be drawn
      (two Appear springs); no `drawn` finding by check.py; drawn alike in the 4 paired seconds within 20 m. Seen: in
      12874 to 12877 an owner stood hidden in the ground (drawn bit 0, Wait) while its copy was drawn, with no "asks to
      be hidden" in its log: the hide was set before the sync knew the enemy (at its load), so no request was stated.
      Not covered by the fix: an owner states only the requests its hook sees.
- **The regrowth stall** (read, not settled). Between forced throws the Talus's own brain asked, per forcing: in the
  26d4e729 record A 4, 138, 57, 57 and B 1, 57, 129, 57, 40; in the control on main A 4, 129, 129, 129, 129 and B 129,
  57, 129, 129, 129; in the a45f07f5 run A 4, 4, 129, 129, 129, 129 (verbs: 57 Drawn, 129 BasicAttack, 4 Run, 22 Turn,
  40 Wait; build/re/enemy/verbs). RepairArm is in Golem.action.Drawn (research enemy/moves Talus-arms.md 3), so the
  newer builds' Talus punches (NoWeaponAttack, even with the arm it threw) instead of regrowing, in both games, and
  regrows mostly in the first seconds after a take-over, when its scheduler is restarted. Not the owner, the target
  (B's stand-in in A in both builds), the distance (9 m in both) nor the case's settings (the same). The runtime
  changes between 26d4e729 and 3968e578 are the pose stream's, off by default. Next: the same case on 26d4e729's
  build and on main, to tell a build from chance.
- **The sleeping arms 2 m apart**: left as written above; they are not drawn.
- **Control** (build/talus-control: main's exe at 3968e578, the same case and place, beside another pair, 59.9 fps;
  proved): `dead` 68 and 70 s, `part-owner` 61 s twice, `parts-count` 22 s. The fault reproduces without the fix.
- **Run on b017078e** (build/parts-talus2, beside another pair, 59.5 and 59.6 fps; proved: Throw_L and RepairArm_L
  as owner and copy in both games, 180 to 217 frames each):
  - no `dead`, `part-owner` or `parts-count` finding; no arm `drawn-pose` (by the corrected check);
  - whether an arm is drawn (drawn bit set, no not-drawn mask) agrees between the games in 99 of 113 arm-seconds (88 %),
    against 53 of 121 on a45f07f5 and 13 of 179 in the control; the 14 left are single seconds at a change of state;
  - per frame the arms' copies stand p50 0.05 to 0.11 m and p95 0.17 to 0.41 m from their owners (the lower arm's 0.33
    and 0.41 over the 0.3 m bound, in flight);
  - the regrowth played in both games. In the a45f07f5 run it did not play at all after the first throw, and in the
    control none came for 83 s after a throw (8395 to 8478), both with game A running the Talus: not these changes,
    not read;
  - left: the upper arm's `pos` 39 s (2.3 m) and `rot` 52 s (32 degrees): asleep, each game's arm lies where its own
    flight ended; in flight the actors' places stand 2 to 3 m apart while their bone 0 is drawn at the same place;
    and `drawn` 14 s and 4 s at the changes of state.

**2. The Horriblin's hang (cause A).** In `horriblin-hang` a hanging Horriblin's bone 0 read 8.1 m off its model in one
game and on it in the other (y 1.15 against 9.24, x and z equal).
- **Read from the records** [seen: both games' per-second lines and logs, Horablin_Junior p1018a6af15a3fcbe and
  Horablin_Dark pb6258f1f846b8464, 22844 to 22874].
  - The record's "b0" is bone 0's final translation, which reads as its world place less a 10 m step: an enemy at y
    431.15 reads 1.15, and so does every listed actor of the horriblin-hang and mold-base records (803 of 808 lines
    within 0.5 m; the five others are below). So 1.15 against 9.24 is 431.15 against 429.24, a gap of 1.9 m, not 8.1.
  - It is not the hang. Each of those seconds is in a game whose world stood: at 22848 A, at its scripted pause, gave
    both Horriblins away ("offered (this game's world stands)") and drew them where they had hung for 2 s, while their
    actors followed B's 1.9 m lower; at 22872 B did the same at its pause. A standing game draws its copies as they
    stood, which check.py's drawn pose did not leave out (its place check does).
- **Fixed in the checker (cause E):** `drawn-pose` compares the two games' bone 0 places on the record's 10 m steps
  (a gap over 5 m reads as its remainder), and leaves out a second either game's world stood, as `pos` does, and a
  model either game does not draw (asleep or hidden: not posed). (A first version took each game's bone 0 against its
  own actor: a Talus's thrown arm, drawn at the same place in both games, then read 8 to 12 m off, its actors' places 2
  to 3 m apart in flight.) Re-judged on the survey-force3 record: the two Horriblin findings (6 s and 12 s) are gone;
  left are two 2 s bones findings, the Junior's JumpSuperStart at 22863 (bones 4.17 m, bone 0 0.49 m) and the Dark one
  at 22945 (bones 1.90 m, bone 0 0.00 m), and the three Bokoblins' (2.87 m, their own clips).
- **The tasked check, still run:** one `-Cases horriblin-hang` run with `TOTK_COOP_EN_POSE_ALL=1`,
  `TOTK_COOP_EN_POSE_PREPUSH=1` and `TOTK_COOP_EN_POSE_MODELROOT=1`. Pass: no Horriblin `drawn-pose` finding by the
  corrected check, the move proved, one pair alone at 58 fps or more.
- **Run** (build/parts-hang, on 9774895a, beside another pair; the three on and `TOTK_COOP_EN_TEST_POSE=1`, 59.6 and 59.7 fps; proved: JumpSuperEndRoof
  and RoofToCreep 100 and 103 frames, owner in B and copy in A). Bone 0 stood on its actor (0.00 m) in every second of
  both Horriblins in both games. Per frame, the drawn pose at the copy's lag: p50 0.006 to 0.007 m, p95 0.029, 0.140 and
  0.077 m by copy (the Junior copied in B, the Dark copied in B and in A). Left: one 2 s once-a-second `drawn-pose` of
  the Junior at 6992 (bones 1.55 m apart, bone 0 0.00 m), in a MeleeWeaponDoubleAttack whose two samples stood 2 clock
  units apart (each game's own frame, as DRAWN_BONE_M's note has it): the per-frame check, at the lag, read 0.029 m. The
  run's FAIL is elsewhere: a draw and put-away found in the copy's game 75 % (under 95 %), two stretches of an enemy
  standing with a moving clip, and 5 seconds with no animation update. Not chased here.

**3. The weather in the Depths (cause A; the coverage builder's Depths runs, build\survey-depths2 in its worktree).**
In the Depths the host showed weather 0 and its guest beside it was set to 2 (116 and 19 snapshots of the sync audit).
- **Read** [seen: both games' probe lines, Mogurudo_Baby; read: main+0x229080, research weather/W1 section 1]. What a
  game shows is one of W's climate objects, by its place's blends: the cave's [W+0x258], else the below-height one
  [W+0x250] when W+0xf8 is over 0.5 (1.000 in the Depths), else an area's [W+0x240], else the forecast's [W+0x248]. Each
  is updated from a cell of its own (W+0x1f4 the forecast's, W+0x208 the below-height one's), so in the Depths the host's
  [W+0x250] stood 0>0 while its forecast object faded 0>2. The guest was pinned to the host's forecast state, and the
  request's pin reaches all three objects (main+0x22d964), so its own Depths object was forced 0>2 too and showed 9,
  CaveRain, rain 0.09 against the host's 0.
- **Fix at the cause** (`coop_players.c`, "The weather's fields"): each game reads the three forced objects and which
  one its own place shows; the host sends them (NetState `wx_a_*`, `wx_l_*`); the guest is pinned to the host's state of
  the object its own place shows: the Depths' in the Depths, an area's in an area, the forecast's on open ground. The
  rainfall written each tick is the forecast's, only while that is the one pinned. "The place's weather" (within 300 m
  of the host) is measured level, in x and z: the cells are by x and z, and a Link in the Depths below the host is 400
  to 900 m from it in y. The sync audit judges the guest against the host's state of the guest's own field.
- **Pass condition** (one pair alone at 58 fps or more, the profile of the survey runs, whose forecast faded 0>2 at
  about 28 s in the coverage runs):
  - both Links in the Depths at the baby Frox place (4444 -348 -2283): no `weather` or `weather-state` finding; the
    guest's log says it is pinned to the host's below-height state; its getter reads the host's below-height type, not
    9;
  - split, the host's Link on the surface above that place (4455 107 -2259) and the guest's in the Depths below it: no
    `weather` or `weather-state` finding, the guest pinned to the host's below-height state while the host shows its own
    forecast;
  - on the surface, no new weather finding in the Horriblin run (the forecast's pin as before).
- **Runs** (on 9774895a; beside another pair, mean frame 16.7 to 17.0 ms in every 10 s window). Not run: a Link in the
  sky above the host, and an area's climate object (wx_k 0). That the forecast's and the below-height cells are by x and
  z, as the area blend's grid is, is a guess; the audit measures level as the runtime does, so it cannot catch a wrong
  rule.
  - **Both in the Depths** (build/wx-depths): **passes.** The host's forecast faded 0>2 and then 2>1 while it stood in
    the Depths (33 and 81 snapshots) and it showed 0 throughout; the guest was pinned to the host's below-height state
    in 115 snapshots and showed 0 in all; no `weather` or `weather-state` finding (116 and 19 in the coverage runs).
  - **Split** (build/wx-split1, host on the surface, guest in the Depths below): no `weather` or `weather-state`
    finding; the host showed 2, then 1, its forecast; the guest, pinned to the host's below-height state, showed 0. But
    in the tick its Link was put into the Depths it was pinned to the host's forecast, by the field it had read on the
    surface, and its getter read 9, CaveRain (world 21 to 22 s; the audit's "still fading", not judged). The check.py
    FAIL of that run is the split itself: enemies of one field only, which the other game never loads (`missing`).
  - The pin was then made to wait while this Link stands 50 m or more from where its field was read (bdd60f70). **Run
    again** (build/wx-split, on 2ea1ce34, 16.8 ms a frame): the same, and it is the guest's own game: for two reads after
    the put its own below-height blend (W+0xf8) still read 0 while the Depths loaded, so its field was still the surface
    by its own game's reading, and the put's tick moves no place the wait could see. When its blend read 1 it was
    pinned to the host's below-height state at the next read; its getter read 9 once, at a fade of 0.147, and the
    rainfall stayed 0.0000 in every probe line. In 109 snapshots it was pinned to the host's below-height state and
    showed 0 while the host showed 2, then 1; no `weather` or `weather-state` finding. **Passes**, with that one read.

### Stal heads and a Stal body's collapse (2026-11-22, the parts-hang builder; the survey builder's gate batch 1)

Two findings of build/gate1/Bokoblin_Bone in the survey builder's worktree (on 444bf2e0, tonight's settings).

**1. A Stal head missing in one game (cause B).** A Moblin's head (Moriblin_Bone, run by B) was off and awake in B for
14 s (13462 to 13475) and then back on its body, asleep; a Bokoblin's head (run by A) off for 4 s before it died. In the
other game the head did not appear: `missing` 52 s and 4 s, `parts-count` 1 against 0. The tester saw the same in a hand
play.
- **Read** [seen: both logs and records; read: research enemy/moves parts-and-rain.md 1]. Each game has its own head
  from the body's load, asleep in the body's BoneHead holder slot and keyed by the relation. The separation wakes it
  (`OneShotActorHolderTryCancelSleepActor`: main+0x24f39b8 -> main+0x1b11a5c(holder, &key, &block)); the carry back
  puts it to sleep (main+0x1b11c84 ... main+0x55251c(head, 0)). The owner's head woke and was claimed; in the other game
  the enemy sync said "has no actor here: made again here" every 10 s (six times for the Moblin's head), and the spawn
  sync found this game's own head keyed and asleep, counted it as there, and made nothing: a sleeping head runs no calc,
  so the enemy sync never bound it, and nothing woke it. The body's head material agreed in both games throughout (16
  off, 17 on): only the loose head was missing.
- **Fix at the cause** (`coop_enemy_copy.c`, "A Stal head"): a copy body whose owner's body shows its head off, while its
  owner's head lives (a live entry of the head's key run by another game), wakes this game's own sleeping head with the
  game's own cancel-sleep, main+0x1b11a5c on the body's holder with the key BoneHead, at the body's place (its owner's head live or dying: one struck dead within a second still falls and dies there); the head then
  runs, is bound as the copy of the owner's head by its key and follows its owner's place. When the owner's body shows its
  head again, a copy head that is awake is put back to sleep, main+0x55251c(head, 0), as the carry does (its slot still
  links it: the wake does not drop the link).
- **Pass condition** (the Bokoblin_Bone survey place, one slot, 58 fps or more, tonight's settings): every head the
  owner knocks off appears in the other game within 1 s ("wakes this game's own head" in its log), with no `missing` or
  `parts-count` finding of a head longer than 2 s; a head carried back sleeps again in both games ("puts this game's
  own head back to sleep"); no head in one game only, and none woken whose owner's head is not live.

- **Runs** (the Bokoblin_Bone place, tonight's settings, one slot beside another pair at 52.9 to 57.6 fps: the states
  judged, the timing not).
  - build/stal-head (34d578b3): no wake at all; build/stal-head2 (a72aa24b), with the reasons logged: a head asleep in its
    slot in state 3 as well as 6 is now taken, and one copy (B) woke its head ("woken"), which was bound as the copy at
    once ("this game's actor is its copy"), followed its owner at p95 0.02 m and took B's player's blow to its owner (1
    sent, 1 taken); its `missing` was gone. The other copy (A) did not wake for a head its owner's game struck dead
    within a second, its entry no longer live: 3 s `missing`.
  - build/stal-head3 (732e0930, the owner's head live or dying): all three heads knocked off were woken in the copy's
    game (two in A, one in B); **no head `missing` or `parts-count` finding**, and the three heads died in both games.
    **Passes on the states.** Not exercised: a head carried back (all three died), so the sleep again is not run.
  - build/stal-head-mori (the Moriblin_Bone place, 361a6f28's build, 58.6 and 56.9 fps): B woke three heads (a Stal
    Bokoblin's and two Stal Moblins'), and no head `missing` or `parts-count` finding came, where the survey builder's
    gate batch 2 on main had three heads in A only for 66 to 74 s. Its `missing` findings are three Evermeans 24 to 57 m
    off. **Passes on the states at both places.**
  - The run's FAILs are drawn pose, not judged at these frame times: the Stal bodies' collapses (2.1 to 3.4 m, below),
    the woken heads tumbling (p95 0.57 to 0.60 m), the Chuchu and the Moblin.

**2. A Stal body 3.32 m off its stream (p611e, run by A).** The copy's drawn pose p95 3.317 m over 833 frames, all of it in
the two collapses (13438 to 13443, 13445 to 13451: SmashDamage, DownWait, UniteStart, Unite), "same command and clock",
streamed every frame. The owner was in a full ragdoll (state 3) through both, so its pose went by the ragdoll branch.
- **Read** [seen: the per-frame probe of build/gate1 and build/stal-head, copy against owner at the copy's lag]. It is
  not the pairing (p95 3.4 to 3.7 m at every lag from 50 to 150 ms) and not the whole collapse: frame by frame, one frame
  in two stands within 0.02 to 0.1 m of its owner and the next 1.3 to 4 m off, the bad frames drifting smoothly
  downward as a sequence of their own, while the copy is put every frame. The other Stal copy (p3cf5, copy in A,
  build/stal-head): put by the plain stream p95 0.123 m; in its owner's full ragdoll put by the ragdoll's branch p95
  2.09 m, and blended at T (TOTK_COOP_EN_POSE_RAGT, on by default since 3fac00d2) p95 2.68 m, the bad frames alternating
  in 250 of 320 cases. With RAGT flipped every 10 s (build/stal-head): p611e's copy p95 2.51 m on against 1.22 m off,
  p3cf5's 3.53 against 0.78 m. [guess: between two puts the copy's own physics moves the Stal's separated pieces, whose
  bone constraints its owner's AI turns off in the collapse, so they fall and lie where its own world puts them]. Not
  read: what writes those bones on the copy's other frames. Pass condition when fixed: the collapse's frames under
  0.15 m at p95. Until then RAGT makes a Stal's collapse worse; its owner (the pose builder) should know.
- **Not the pre-push** (build/stal-prepush, TOTK_COOP_EN_TEST_FLIP=prepush,10, 53.4 and 54.6 fps): p611e's copy p95 3.40 m
  with the put at the push's entry, 4.31 m with it after the phase, and the bad frames alternate in both (288 and 274
  alternating pairs in one 10 s window each). So what writes them comes after the whole model phase.
- **The writer, a reading** [read: main+0x2afa920, the method a vtable slot at main+0x39465b0 holds, on the actor (its
  place at +0x2b4, its components at +0x228)]: it calls main+0x257310 (the physics to the actor's place, which the mod
  already hooks) and then main+0x290b90 on [comps+0x50], which reads the ragdoll's bodies back into the pose
  (main+0x2752c8, skipped when its object's +0x10 bit 11 is set or its +0x16 is 0xffff) and rebuilds it; it also tests
  the actor's +0x3fc against 0xc4, the LOD pause mask. [guess: that it runs once a physics step, 30 a second, after the
  model phase: so on one frame in two the copy's own ragdoll bodies, which nothing drives, are read back over the
  stream; their sequence drifting down fits bodies falling]. Not read: who calls the method and when, and what the
  copy's ragdoll bodies' motion is (dynamic, keyframed) while its own ragdoll is not started. The fix to try: hold a
  streamed copy's ragdoll bodies keyframed to the stream while its owner states a ragdoll, or keep this readback off
  for it.
- **One model phase, put over** [seen: the once-a-second "pd" of build/stal-head2]: every Stal copy's frames had one
  model-phase entry and one put over it, the collapse's too; so no second phase writes the pose. Pose builder's reading
  (2026-11-22): our code writes nothing after the put and never touches a copy's ragdoll bodies.
- **The measure** (`TOTK_COOP_EN_TEST_POSE=1`, a test hook on main+0x2afa920, `coop_enemy_pose.c en_pose_phys_hook`):
  on a streamed copy, per run of that method, the frame, the LOD pause mask, the copy's ragdoll state, its slot 0 clip,
  the readback object's skip bits, and how far bones 5, 20 and 40 move in the call. **The question:** does it run on
  exactly the bad frames of a copy in its owner's full ragdoll, and does its rebuild move the copy's bones from its own
  clip or from its ragdoll's bodies? The fix follows: a streamed copy's pose wins over that rebuild (put after it, or
  the rebuild kept off a streamed copy), never the frames hidden.
- **What the measures settled** (Bokoblin_Bone, tonight's settings, 2026-11-22; the timing judgements left aside, the
  frame-by-frame pattern not timing's):
  - main+0x2afa920 never ran in either game (build/stal-phys2: its hook's count line never came): **not the writer**.
  - Every bad frame was already bad at the end of the copy's own model phase, the probe there equal to the next phase
    0's (build/stal-phase: 533 of 533 and 72 of 72): **nothing writes the bones after the put; the put draws a bad
    pose.** Not tied to its blend weight or its path (bad at f 0 as at 1, pre-push and after the phase alike).
  - The owner's records are what it draws on every frame of its full ragdoll, both parities (build/stal-rebuild3, the
    rebuild test made every frame in a full ragdoll: 0.000 m in 662 frames); its every-30-frames "sent" test, the
    pose packed and unpacked, read 0.010 m at most (build/stal-rebuild).
  - Not the wire format: with TOTK_COOP_EN_POSE_PACK=0 the copy still read p95 3.11 m, alternating (build/stal-nopack).
  - Left: between the owner's pack after its phase and the pose the copy takes into its ring (the send, the receive,
    or which poses the copy pairs). [guess: some poses the copy holds are not the owner's pose of their stamp]. The next
    measure: the owner logs a checksum of each pose it sends with its stamp, the copy one of each it takes and of the
    two it blends, per frame of a collapse.
- **The cause: the stale-pose ease, fixed on main in 08a7529b** (2026-11-22).
  - **Checksums** (build/stal-csum, 7d574c43, TOTK_COOP_EN_POSE_PACK=0, 55.6 and 52.6 fps). The checksum of a pose is
    taken where the owner sends it (en_pose_precalc, the one sender), where the copy takes it into its ring, and for
    the two poses each put blends.
    - Every pose taken was the one sent under its number and stamp: 873 of 873.
    - Every half of every put was a sent pose: 2116 of 2116.
    - So the bad frames were not in transit, the ring or the pairing.
    - The same stamp drew a bad frame and then a good one in 18 of 46 cases: the cause lay in the copy's own frame.
  - **The ease share.** The probe's ease share was 0.875 on 209 of the 304 bad frames, against 63 of the 239 good ones.
    This is the ease's flapping (1, 0.875 frame by frame) that main fixed in 08a7529b, which this branch lacked.
    Each flapped frame mixed an eighth of the copy's own clip pose and model matrix into the stream's. In a full
    ragdoll a Stal's pieces stand up to 47 m from bone 0, so an eighth of them is metres.
  - **The rerun** (build/stal-ease, main merged at bedaf1e2, tonight's settings, 51.9 and 50.3 fps: the timing not
    judged).
    - Every streamed frame's share was 1, outside one ease-in of 7 frames.
    - The alternation is gone. p611e's copy: p50 0.037 m, p95 0.58 m over 1187 frames, against p95 3.1 to 5.4 m and
      one bad frame in two before. The Stal Moblin's copies: p95 0.54 and 0.36 m.
    - The 70 frames over 0.5 m are short runs at the collapse's sharpest moves (4523 to 4529), not alternating.
  - **Left.**
    - The 0.15 m pass condition, at 58 fps or more.
    - Whether TOTK_COOP_EN_POSE_RAGT still makes a Stal's collapse worse: its flip runs predate the fix.
- **The woken head's steady gap (0.57 to 0.77 m, p50 equal to p95): its skeleton is collapsed** [seen: the per-frame
  probe of build/stal-ease, stal-csum, stal-head3, stal-head-mori].
  - Every head that stal_head_follow woke has all three probe bones exactly on bone 0 (0.000 m) on every frame. That
    is 108 of 108, 79 of 79, 263 of 263, up to 4263 of 4263 frames per head, in each of the four runs.
  - The same head woken by its own game's AI is posed: bones 0.13 to 0.46 m from bone 0, collapsed on 0 frames.
  - So the steady gap is the head's own size. The copy draws neither its own clip nor the stream.
  - **Is the head streamed?** Yes: the owner's pick chose it (build/stal-ease A, cell 3038, chosen at 1.4 m). The copy
    took the stream's pose and pushed it, at share 1, with the pre-push ("skeleton (copy) ... 12 bones" at its push).
    Its probe stayed 0.000 m through those frames too.
  - **Does it draw its own clip?** Its clip runs: 28 AS updates a second, on its owner's command 3d692a71. Its bones
    are collapsed before any put, during the puts and after them. In build/stal-ease they were collapsed even after B
    came to run the head itself.
  - **So our wake leaves something unset that the game's wake sets.** The game's node (main+0x24f39b8) passes its
    OverwriteParam block at +0x40 (the velocity and the FirstDead and spin flags) where ours passes 0. With
    IsDisconnectActorLink it also drops the holder link: main+0x1b113bc, the entry's virtual +0x28. Ours keeps the
    link on purpose. [guess: a head still linked to its body's BoneHead slot is drawn as attached, its bones not built
    or written over by the body's head constraint (HeadConstraintSettingBody Head)].
  - Not read yet:
    - The nodes' IsDisconnectActorLink and OverwriteParam values. The research AINB reader does not print those inputs.
    - What the head's model push skips while it is linked.
    - What the player in the copy's game sees: no picture of a woken copy head was taken.
  - **Folded in: the Moriblin_Bone "two heads for one body"** (the survey builder's step2-refusals worktree,
    build/rerun2, read 2026-11-22). The finding: parts-double 4 s, B had 2 Moriblin heads about pb0f19..., and the
    heads drew 0.72 and 0.77 m off, one as a take-over finding.
    - They are two bodies' heads. stal_head_follow woke c59adac3 for the copy body 15e93df68 (B line 7509) and
      14824de6 for the copy body 15f1f04e8 (B line 7854), each from its own BoneHead slot.
    - check.py assigns a part to its nearest enemy of the kind (part_parent and rivals by distance), and in B both
      lay nearer pb0f19. So the parts-double is the checker's, not a second head. [guess: the other body's copy stood
      off its owner's place in B then]. Better: assign a Stal head by its relation key, which the runtime knows.
    - Both heads in B are collapsed on every frame (310 of 310, 149 of 149). In A, which ran them, neither is. So
      the 0.72 and 0.77 m are the collapse above, and so is the take-over finding.
  - **Read further (2026-11-22, no run: the tester's play holds the GPU)**:
    - The wake itself is the game's. main+0x24f39b8 builds the same block ours does (place +0, rotation +0xc with the
      byte 7 at +0x48, else 5; velocity +0x30; OverwriteParam +0x40). Both go through main+0x1b11a5c and the entry's
      wake to main+0x9d5414(head, mask 1, params). That clears sleep reason bit 0 of head+0x28. When no reason is
      left (0x7ff clear) it calls the actor's virtual +0xf8 for each reason cleared and 0xb for the whole wake.
    - The game passes OverwriteParam, which ours leaves 0.
    - With IsDisconnectActorLink it drops the link (main+0x1b113bc, the entry's virtual +0x28).
    - The head's own graph then runs in the game that runs it. Bone_Head_Common.utility.root's Enter runs
      OneShotEnemyHandleCreateEffectAndFadeIn and OneShotSetupCctGroundEdgeUnstuckerParam. Its brain root runs
      OneShotActorHolderDisconnectActorLinkAndRequestResetDependency (main+0x24f2ec8, again main+0x1b113bc).
    - A copy runs none of these. [guess: the head's model is built only once one of them has run (the fade-in's
      model start, or the link's drop with its dependency reset), so a copy head keeps its sleeping skeleton].
    - **Next, a measure when the GPU is free.** For each woken head, in both games, the first frames and once a
      second:
      - head+0x28 (the sleep reasons), its state, its model's +0x240 bits and fade;
      - whether its finals are all zero or only equal;
      - the BoneHead slot's link.
      The question: which of these the owner's head has and the copy's lacks. The fix makes that step on the copy
      head too (as the owner's game does), never hides it.
- **The eyes and horn left floating** (the tester's Stal play, 2026-11-22, build\sessions\20261122-181854 in the
  main checkout; no picture). B ran both Stals (its "part materials ... 81 -> 80": its head hidden); A showed the
  copies and woke its own heads (Bokoblin 1d5e0b650, Moriblin 1d23a2788).
  - Cause [read]: the separation's nodes (BoneEnemyCommon.SeparateHeadDeadSpinning and .action.interruptsmash; the
    carry module shows them again) hide three materials of the body's own model, BoneEnemyParam's HeadMaterialName,
    EyeMaterialName and HornMaterialName. Their defaults, which no Stal's parameter file overrides, are Mt_Head, Mt_Eye
    and Mt_Horn (main+0x1dc8b20). The copy was given Mt_Head alone (A's "part materials" lines list no other), so its
    body went on drawing its eyes and horn where its head had been.
  - **Fixed, built, not run:** the part-material statement carries Mt_Eye and Mt_Horn too, each with a found bit
    (EnState.mat bits 4..6; no size change), and the copy sets each its owner found. The horn's unit is
    HornModelUnitAccessIndex, whose default is not read: it is looked up in unit 0, and if not found there it is left
    out alone (the "part materials" line says). check.py's parts-shown compares the found ones.
  - The pass: at the next Stal run, A's "part materials" line finds Mt_Eye and Mt_Horn, and when the owner's head
    comes off its copy logs both hidden, as its owner's. A picture of the copy after a separation shows no eyes or
    horn on the body.
- **The Stalnox's eye seen out in one game only** (the tester's Stalnox play, 2026-11-22 about 21:04; the survey place
  Giant_Bone, body 50103a8a84649d4f, eye `Enemy_Giant_Bone_Eye_AllDay` keyed a67458bf by its holder slot Eye):
  - **Seen.** B ran the Stalnox after a take-over and knocked its eye out (DamageNoEye at 1 life). B claimed the woken
    eye ("nobody had it") and ran it on the ground.
    - A, showing the copy, logged eight times "lives on in player 2's game and has no actor here: made again here".
      That made nothing, as it did for Stal heads before the head work: the spawn sync counts this game's own
      sleeping eye as there.
    - A's picture shows the eye still in the copy's head and none on the ground. B's shows it on the ground.
    - Both pictures' boss bars read "Defeated" at 1 life, B's (the owner's) too, so it is not the copy's bar.
      3928720f (pack-builder) is about a copy's bar coming up, not this.
  - **Read** (the actor pack). The Stalnox is a bone enemy whose "head" is its eye. Its BoneEnemyParam
    (Enemy_Giant_Bone) names HeadActorLinkKey "Eye" (the holder slot: Eye -> Enemy_Giant_Bone_Eye(_AllDay),
    dependency Parent, one actor), HeadMaterialName Mt_Eye and HeadBoneName Eyeball. The eye's own
    BoneEnemyPartsParam names its bodies, a catch area of 3 m and its way back (Stal_Giant_Eye_LandBattle_MoveToBody).
    So the eye goes out and back as a Stal head does: the body's Mt_Eye hidden and its slot's sleeping child woken,
    then shown again and put back to sleep.
    - Inference: the body's Mt_Eye is what draws the eye in the copy's head (its game never hid it). Whether the
      material is in the body's unit 0 is not read; the "part materials" line will say.
  - **Fixed, built, not run** (coop_enemy_copy.c `mat_stalnox`, `stal_head_follow`):
    - A Stalnox body (Enemy_Giant_Bone, _AllDay) states its Mt_Eye as a Stal body states its Mt_Head.
    - Its copy follows it: Mt_Eye hidden when its owner's is, and its own eye woken from its slot Eye while its
      owner's eye is out and run by the owner's game, then bound as that eye's copy by its key. When the owner's
      Mt_Eye is shown again, the copy eye is put back to sleep.
    - Its parts (the eye, Rib, Chin, Arm_L) are not taken as bodies; before, they took the Stal list and found nothing.
    - After a hand-over the eye goes with its body's owner as a Stal head does (coop_enemy.c en_part_of).
  - **Checker** (tools/coop/check.py):
    - The Stalnox and its eye are a PARTS pair, so parts-count, parts-shown and part-owner apply.
    - The new **part-place** test: a part out (awake, not hidden) in the game that runs it and not out in the other,
      or out in both with its copy more than 1 m (plus a quarter second of its owner's speed) from its owner's; or a
      copy out while its owner's is in.
    - Run on tonight's records (copied at 21:05), it reports "part-place Enemy_Giant_Bone_Eye_AllDay: 70 s: out in game
      B, which runs it ...; not shown in game A", beside parts-count and missing.
  - **The bones it tears off kept on the copy's body** (same play, after game 1 took the Stalnox back; the tester:
    window 2, the copy, "the bones being ripped off do not show on its body").
    - Read (the graphs' names): its prepare graph StalForestGiant.action.prepareweapon hides the bone it takes, with
      OneShotSetMaterialVisible on Mt_Rib_1 to Mt_Rib_4, Mt_Chin or Mt_Arm_L, as the Shooter's prepare wakes that part
      (Enemy_Giant_Bone_Rib, _Chin, _Arm_L, its reserve children). Its carry graph shows them again. The interrupt
      weakpointhit graph hides Mt_Eye and wakes the eye from its holder.
    - The copy's body kept them all: its graphs do not run, and nothing stated them.
    - The thrown part itself flew in both games: the copy's shot replay wakes its own reserve part, and the Rib's
      flight lines match its owner's within 0.1 m. The pose stream sends no skeleton for the parts ("of 0 bones is
      not sent"): their places are their actors'.
    - **Fixed, built, not run:** the Stalnox's material list is seven, Mt_Eye and the six bones. The part-material byte
      states a list of more than four as seven shown bits, with no found bits: one not found is stated shown, and the
      copy sets each it finds itself. EnState does not grow.
    - The checker's record field is now "mats" (bit k shown, 8 + k found). check.py reads it, or the older "mat".
      The Stalnox's PARTS pair now includes the Rib, Chin and Arm_L, so part-place and parts-shown cover the bones.
    - **The landed bones stayed out on the copy.** check.py with the bones as parts, on the play's records (copied at
      21:12), found:
      - part-place for a Rib (25 s) and the Chin (8 s): "out in game B as a copy; asleep or hidden in game A";
      - parts-double: game B had both Ribs out about the Stalnox for 158 s.
      - The owner's thrown part goes back to sleep about 5 s after it lands (state 4 to 6). The copy's lay awake on
        the ground 8 to 20 s longer, until its own logic or a hand-over slept it. Nothing stated its owner's sleep.
      - **Fixed, built, not run:** the owner states whether its actor sleeps, in a byte that was padding
        (EnState.slp; EnState does not grow). A copy that is a relation child of an enemy, awake while its owner's
        sleeps, is put to sleep by the call a Stal head's carry back makes (main+0x55251c(actor, 0)), at most once a
        second (`part_sleep_follow`). Its wake stays the replayed prepare's, or stal_head_follow's.
      - Not read: whether the owner's game still sends state for an actor that sleeps. If it does not, the copy keeps
        its owner's last awake state and nothing changes, which the next run's "put to sleep" lines will show.
  - **Pass condition** (a pair at the Giant_Bone place, the eye knocked out at least twice, once by each game's player,
    and the Stalnox handed over once while its eye is out and once while it is in; and at least two bones torn off and
    thrown by each game as the owner):
    - no part-place, parts-count, parts-shown or missing finding for the eye, the bones or its body;
    - both games' "part materials" lines find Mt_Eye and the six bones' materials on the body; pictures of the copy
      after a bone is torn off show it gone from its body;
    - pictures from both games while the eye is out show it on the ground and not in the head;
    - when the eye goes back, the copy's game logs it put back to sleep.

### Drops in both games wherever they lie (2026-11-22, the parts-hang builder; net-builder's build\net-stop)

The tester's first complaint was drops seen by one player only. In net-builder's build\net-stop (its worktree), a
Bokoblin archer run by B was shocked and let go of its Weapon_Bow_003 (B's log: "lets go of its Weapon_Bow_003").
- **The hand was carried.** The copy's own drop record was refused, as a copy's drop is its owner's to make. The
  owner's let-go reached the copy by EQUIP, and A deleted its copy's bow.
  - The FAIL was step6_run.ps1's "refused ... that nothing carries", which counted no drop record as carried.
  - Fixed in 5dd38c51: a refused drop or throw record is carried when the same copy let go of or threw its held
    thing as its owner's.
- **The loose bow never reached A.** B never sent it as an object: it is not in B's audit "sent". Both Links stood 35
  to 39 m from the archer [seen: the audits' me.p].
  - The object mirror (coop_players.c report_props) sends a made object at rest only within 20 m of a Link, and
    says it "gone" past that. coop_enemy_loot.c says a noted drop and a let-go weapon are sent "wherever they are".
  - The Bokoblin_Dark's dropped sword in the same run was let go at about 22997 s and first sent at 23005 s, when a
    Link came near.
  - Nothing judged a let-go weapon. sync_audit's loot-missing covers noted drops only, and skips a made drop "not sent
    while both Links were over 20 m off".
- **The fix (the owner's truth: a drop exists in both games wherever it lies within the enemy sync's range).**
  - A made object the mirror took as a noted drop or a let-go weapon is sent while within 100 m of a Link. That is
    the pose stream's reach (POSE_ALL_M), toward what a player sees. Other made objects keep 20 m.
  - A let-go weapon gets the loot record's events, as a noted drop has: noted at the let-go, made with its object's
    number, or lost with why. A made drop that is not sent says once why: held by an enemy, or out of range.
  - sync_audit judges both kinds: a made drop must be sent within 5 s while a Link is within 100 m of it, and shown
    in the other game while it is sent.
- **Pass condition** (the survey case `drops-far`, at the Bokoblin_Boss place, one slot; states, so not tied to 58 fps):
  - Both Links are put 35 to 39 m from the camp and stay there (nostrike).
  - The camp's boss is killed at 15 s by the game that runs it (TOTK_COOP_EN_TEST_KILL with a name).
  - Every drop of an enemy, noted item or let-go weapon, that its game made as an object is in that game's "sent"
    within 5 s and shown as a copy in the other game while sent, with both Links over 20 m from it.
  - sync_audit has no loot-missing finding, and no drop is left "not judged" for range.
- **The run** (build/drops-far, 46.0 and 47.5 fps; the states judged): **passes.**
  - B ran the boss and killed it at 15 s. It noted six items and let go of its Weapon_Lsword_113.
  - All seven were made as B's objects and first sent 0.4 to 2.0 s after.
  - Every one was shown as a copy in A in every second that both Links stood over 20 m from it: 89 s for each item,
    67 s for the sword. The old mirror would have said each "gone" once it came to rest there.
  - sync_audit: no mismatches, no loot note.
  - The boss walked toward the Links before its death, so its drops lay 14 to 22 m from the nearest Link at their
    nearest.
  - The sword's 2 s: the mirror logged it "listed as held by the enemy Enemy_Bokoblin_Boss_Middle" just after its
    let-go. A dying enemy's slot still holds its let-go weapon for a moment. The Bokoblin_Dark's sword in
    build\net-stop waited 7.7 s, by the same rule or by range [guess: not told apart there].
  - The survey line's FAIL is other findings: four Bokoblins' stutter, one draw, and a copy's refused Shooter prepare.
- **The review's checks, rerun** (build/drops-far2 on 0b61a2ae, 37.7 and 38.0 fps; build/drops-far3 with the held
  test narrowed, 50.0 and 51.1 fps). The other drops pass:
  - The let-go weapons were sent 1.8 to 2.5 s after their let-go. Each first had the "held" event, its dying enemy's
    slot still listing it.
  - Every item but one was sent 0.2 to 1.0 s after it was made, and shown in A in every second both Links stood over
    20 m from it (81 and 89 s).
- **One drop missing in both runs.** The boss's horn, Item_Enemy_132, was never sent, and A never showed it.
  - B's mirror took it as held, within a frame of making it, by the camp's one archer (Guard_Middle) that had fused
    an ElectricalFruit to its arrow. In drops-far3 this was by coop_enemy_in_hand too: in one of its slots, or fused to
    what is in one. No pick of it is logged.
  - [guess: a link the archer keeps to the used fruit (an Item_ actor), whose memory the horn took]. Not read yet:
    what clears the fruit's link after a shot.
  - sync_audit's held excuse is kept for let-go weapons alone. A noted item listed as held counts as missing:
    drops-far3 reads loot-missing 1, the horn. **Open.**
    They are not drops.

### A boss's death chests in both games, opened once (2026-11-22, the parts-hang builder; the tester's Molduga play)

The tester killed a Molduga (A ran it) and A showed its two chests while B showed none (both games' mark-009.png).
- **What the game does** [read: the actor packs; TreasureBox.module and its local module; Ghidra].
  - The chests are the Molduga's drops: its table Enemy_Sandworm_Normal_02 drops TBox_Field_Iron_Sandworm twice
    (MaxNumberOfDropChance 2) with DropActorDropTable "Sandworm". A's loot record noted both (drops 8 and 9).
  - The drop makes each chest with an instance-parameter list at create argument +0x58 holding Drop__DropTable
    "Sandworm" (main+0x1c78060, list adder main+0xaf2648; requestCreateActor main+0x599670 copies the list in
    main+0x59a9f0 and main+0x59ec50 before it returns). A list entry is 200 bytes: type at +0 (1 a string), the name
    pointer at +8, its capacity at +0x10, the name at +0x14, a string's value pointer at +0x98.
  - A chest decides its content once, when its AI starts (TreasureBox.module, its local module): from its
    Drop__DropTable when that is set (main+0x2624df0 rolls it), else its Drop__DropActor, else its
    DefaultDropActorName (Item_Ore_E for this one). The content lives in the graph's own blackboard (Content), which is
    not read here. A chest made by name has no table, so it would hold the wrong thing.
  - Opening: pressing at the chest requests the event DmF_SY_Treasurebox with Content as its ContentName; the event's
    EventTriggerTreasureBoxOpened sets the actor blackboard's IsOpened (a bool, key 0xbf903519) and turns the chest's
    drop and its open prompt off. While IsOpened (or its placement's IsTreasureBoxOpen) is set, the graph shows the
    chest opened and gives no prompt.
  - Why B had none [read: A's log]: the mirror refused both chests by name (prop_skip's "TBox_", the tester's earlier
    decision for chests) before the loot record could take them. Drop 9's "no object ... within 20 m" was the refused
    reason going to the first note of the name only (coop_enemy_loot_refused stops at one).
  - The Molduga's items did reach B [seen: build\sessions\20261122-175834 in the main checkout]: B's audit had live
    copies of A's objects 66 to 73 (Item_Enemy_210, _24, _25) from world 389.6 s, each within a few millimetres of
    A's, and B's mark-004 shows them by A's stand-in. In B's mark-003 they stand behind the Yiga and the stand-in.
    Only the chests were missing.
- **The design (the owner's truth).**
  - A chest the loot record took is sent as a made object, as its other drops are. Map chests stay each player's own.
  - Its owner reads its instance strings (Drop__DropTable, Drop__DropActor) from its blackboard and sends them in a
    chest record (an OBJS packet of its own kind) with its opened state. The other games make their copy only once
    that record is in, with the same instance list, so the copy rolls from the same table.
  - Opened once: the game whose player opens a chest (its IsOpened set by its own event) is the opener. A copy's
    opener tells the chest's owner; the owner takes the first and sets its own chest opened, and its record carries
    the state to every copy, which is set opened (IsOpened written by the game's own setter). A second opener after the
    first is logged as "opened twice".
  - **Not the owner's truth yet, said plainly:**
    - The content. Each game rolls its own from the same table, and only the opener's roll is given. The owner's
      roll is in its graph's blackboard, not read; reading it and passing it as Drop__DropActor would make it exact.
    - The press. IsOpened is set inside the event, after the press. Two players who press within that time each get
      a content. Closing that needs the press itself (the open prompt's reserved state, the event request) or one
      prompt for one game at a time, neither read yet.
- **Pass condition** (a pair at the Molduga's place; states and pictures, not tied to 58 fps):
  - The Molduga is killed by the game that runs it. Within 5 s of its chests being made, the other game shows a copy
    of each within 1 m of the owner's, and its log says each copy was made with the owner's Drop__DropTable.
  - The other game's player opens one copy: that game's Link is given one item and plays the open; within 2 s the
    owner's chest shows opened in its picture, and no prompt is offered on it.
  - The owner's player opens the other chest: within 2 s the copy shows opened and offers no prompt.
  - No "opened twice". No freeze of either Link's input after an open (the chest test's 2026-11-05 question).
  - Both press one chest within 100 ms: reported, not passed: the press race above.

### The take-over pops (2026-11-22, net-sim, from the survey builder's take-over findings)

The new owner's first own calc still moved some enemies about 1 m with TAKE_PLACE on.
- **Seen** (the survey builder's build/gate6):
  - A Chuchu_Electric (Zombie_Boss place), in its Jump, moved 0.97 m on its second own frame (0.85 m down, 0.45 m
    aside), its controller at vy -6.62, then fell at about 0.1 m a frame.
  - A Zonau_Golem_Dark (Chuchu place), in AttackBeamSwingB, moved 0.99 m in its first own calc: (-0.014, -0.285,
    -0.945) m, which is (-0.8, -17, -57) m/s at 60 fps. Its controller then read vy -16.12, the speed that closes a 1 m
    gap in a frame (as R73's Molduga).
  - Both had the copy's controller in move state 1, the air's, when it was given its place. Every take-over in those
    records placed in state 0 or 2 stood.
- **Read** (`coop_enemy_copy.c`):
  - At a take-over, `cct_place` gave the controller its drawn place first, still in the copy's air state.
  - The owner's move state and velocity (`en_act_cct_put`) came only after it, in `resume_arm`, and only with
    `TOTK_COOP_EN_TAKE_RESUME`.
  - The game's own node does nothing but call the same setter (main+0x25540bc -> main+0x298cddc -> K vtable +0xc0).
    What the controller's step does with a place set in the air's state is not read [inference: it keeps the copy's
    state and velocity into its first step].
- **The fix** (`TOTK_COOP_EN_TAKE_STATE`, on by default; `TOTK_COOP_EN_TEST_FLIP=takestate,<s>`): at a take-over the
  controller is given its owner's move state and velocity first, then its place, then the first calc runs.
  - For the first take-overs from the air's state, the controller's block (D = [K+0x18]: the matrix at D+0xa0, the
    vectors at D+0xf8 and D+0x104) is logged before the state, after it and after the place.
- **Pass condition**, the survey's Chuchu and Zombie_Boss places on a GPU slot, `TOTK_COOP_EN_TAKE_PLACE=1`,
  `TOTK_COOP_EN_TAKE_RESUME=1`, the stream's settings, `TOTK_COOP_EN_TEST_POSE=1` and the flip every 7 s:
  - in the on windows, no take-over's first 6 own frames step over 0.3 m beyond its motion before (the survey
    builder's first_frames.py);
  - the take-overs from the air's state counted in both windows, with the logged blocks, so a pass is not on none.
- **Run** (build/take-st, 8277e087 on main 5364df9b, slot 2; the Zombie_Boss place at 55 fps, the Chuchu place at 49:
  under 58, so not judged on what is drawn; the steps are the controller's own). The flip's off windows held only 2
  take-overs, so the on windows are read against build/gate6.
  - **Seen in the logged blocks:** a copy's controller left in the air's state carries a velocity grown to the clamp,
    D+0xf8 vy -200 and -161. That is R73's -200 at a take-over, and the first step's gap-closing speed.
    - Given its owner's state and velocity first, the block holds the owner's state and velocity (0, or the owner's
      jump's (-2.51, 5.57, 4.34)), and the place lands on that.
  - 14 take-overs from the air's state in the on windows:
    - 13 stood, at most 0.02 m in the first calc: 10 whose owner was on the ground, 3 in the air and 1 hovering.
    - In build/gate6 both pops were take-overs from the air's state.
  - **One pop remains:** the Chuchu_Electric 15f5642e0, taken over mid HighJump with its owner in the air (state 1, vy
    +5.57).
    - Its block after the writes was right: place -2487.90 66.56 3743.40, velocity the owner's.
    - Yet its first calc dropped it 2.95 m to the ground below (y 63.61) and left its controller in the ground's state.
    - Its resume re-picked "verb 12, its owner's step 1 of 2", restarting the jump action. R73's addendum 2 reads that
      such a re-ask runs the jump's Enter afresh (OneShotPhysicsCctJump and the module's own state).
    - So this is the restarted action [inference], not the controller's left-over state. Not read further.
  - Keeping TOTK_COOP_EN_TAKE_STATE on: it ends the controller's -200 m/s at every take-over from the air's state.
    The jump action's restart is open, the survey builder's resume work.
### Animals: one world (2026-11-22, the tester's decision; the moblin builder)

**Why.** At the Pebblit place at night a wolf pack stood in one game and not in the other, and neither log named a
wolf: no animal is synced (sync limits, item 7, `deny_pre`). The tester's decision: every animal exists once per world,
with one owner and a copy in the other game; the game whose world did not make an animal makes none of its own. NPCs stay
out. Readings: research animals/A-one-roll.md (area-made animals), B-small-animals.md (birds, fish, insects, swarms,
catching), C-ai-on-world.md (fleeing, noticing, packs, attacks, drops, the Kokko), and D-rider-attach.md (a rider's
stand-in on its mount; being read), on top of facts/horses-animals.md and research horses/H1 to H4.

**What exists.** `coop_mount.c` already makes horses and 40 land animals kinds of the enemy table (identity, owner,
copy switch, pose, animation, life and death are the enemy sync's), with their gait floats, a horse's tack, riders and
wild herds in MOUNT (70). It is behind `TOTK_COOP_MOUNTS=1` and has never been run, so horses are not synced today
either. Its riding rules alone run for a Lynel (`TOTK_COOP_RIDE_ENEMY`, on). Birds, fish, insects and swarms are in no
list.

**Read, and what it decides** [read unless marked; each reading's addresses are in its report]:
1. *Area-made animals* (A): every class (land animals, birds, fish, insects) is made by the same auto-placement node and
   manager as the ambient enemies: the push main+0xa80f28 (x0 the manager M, x1 a pointer to the name's pointer, w2 the
   count, w3 0, s0 the group radius), then per member the confirm step main+0x53c7f0 and the create at main+0x538ca4.
   The candidate point, at `[M+0x38]+0x48/+0x50`, is random in one 200 m cell of the 3x3 around the manager's tracked
   place (inferred the local Link's; its writer not found), at least 10 m from it, so 10 m to about 300 m away. Wolves
   have no time gate: the night pack can be area-made at any hour. The manager knows only its own slots: a copy the mod
   makes counts toward none of its caps. A member deleted from outside frees its slot and may make a replacement.
   **The veto `coop_enemy_fx.c en_fx_hook` (case 0xa80f28) reads the name from x3, which is 0 at the push's only call
   (main+0xa80d58 `mov w3, wzr`; seen again here): it has never refused a push.** Its line ("spawner: this game's auto
   placement ... is not asked for") is in no log of the tester's play of 2026-11-22. So the ambient enemies are made by
   both games as before it was written [inferred].
2. *Small animals* (B): birds, fish and insects are character-controller actors moved only by AI nodes, so the enemy
   copy switch and put hold them; their self-deletes are AI nodes. A catch goes through main+0x1bd9f24 or main+0x1bda088,
   main+0x1bd80b8, then the push main+0x1bd7ce4 (x0 the pouch component, the actor at [x0+0x18], the picker's link
   +0x48, the mode +0x60), which adds to the pouch and asks death cause 7, PickedUp: deleted with no drop, the respawn
   flag cleared [inferred for a pick outside an event]. A fish killed by a bomb dies with cause 16, which waits for its
   own death clip's signal, then drops `Item_FishGet_A`. A bird swarm has the Keese swarm's component (members at
   [comps+0x498]+0xf8, up to 100), its members driven by the native node ExecuteSwarmGullMove (main+0x2465ac0) and the
   swarm's own calc main+0x1c14f3c; the bird a hit leaves is made ahead, asleep, through the create request
   main+0x599670 from main+0x1c15bfc, so the spawn sync never sees it.
3. *The AI on the world* (C): a fled animal is destroyed by its AI through main+0x63b6b0 (x30 main+0x2534c7c plain,
   main+0x2534d34 the far form; the same nodes end an interrupted death, a vanish and an anger), not unloaded. An
   animal's escape target comes from the terror list, and the stand-in gives off no terror [inferred], so an animal
   reacts only to the Link of the game that runs it. Wolf orders are a noise (level 10) and the death message a
   message to predators within 30 m: both work only among animals of one game. Bites and swipes are the enemy arm
   (ExecuteSensorHitSetupAttack, main+0x1bf20cc). A Kokko's egg is a drop with no death (the drop now, main+0x1b55b48);
   an angered Kokko writes game data `Kokko_IsAngry` and fires up to 16 homing `Kokko_Simple`.
4. *Cost*: a STATE is about 220 bytes (median of the "en: sent" lines, build/gate-c2 and rider3; p95 350). At the
   enemies' rate (every frame while a player is within 40 m) a moving animal is 13 KB/s. Placed animals (H1's
   placements): the densest place, C-5 about -2481 317 612, has 99 within 40 m and 218 within 100 m (median 6 and 16),
   before area-made ones; the table holds 256 entries (`EN_N`), enemies included.

**The design** (each part on its setting, off until its gate passes; the sync's rule throughout: the owner's truth is
sent, nothing of the copy's is suppressed):
1. **Kinds** (`coop_mount.c coop_mount_kind`): the land animals and horses as now (`TOTK_COOP_MOUNTS`); birds, fish and
   insects by class (`TOTK_COOP_AN_SMALL`); bird swarms (`TOTK_COOP_AN_SWARM`). Scenery horses and event donkeys (no
   brain, no life) and the effect-only placed actors (`Animal_Insect_EP`, butterflies, small fish shoals) stay out.
2. **One roll** (`TOTK_COOP_AN_ROLL`): while the Links stand within 300 m of each other (the 3x3 window of 200 m cells
   a candidate point is drawn in), only the game of the lowest player number rolls, and every other game refuses each
   push and each member at the confirm step (for records queued before, and for replacements): one roller, so no race
   on a delayed remote place and no density doubled by two managers filling their caps. Apart, a game refuses a point
   another game's Link is nearer to, and rolls the rest: no game can roll around another's Link (A Q4), so each rolls its
   own surroundings. What the roller makes goes to the other game by the spawn sync (the kinds are spawn-synced:
   `coop_enemy_spawn_synced`). A record's
   replacement for a member another game now owns is refused at the confirm step. The enemy names' veto is fixed to
   the same rule only on the lead's word (it changes the ambient enemies, which have run doubled all along).
3. **Leaving without dying** (message 104, `ENM_AN_LEFT`): the owner's AI destroying its own animal (main+0x63b6b0 from
   the two node sites, the brain verb telling a flight from an interrupted death) and a catch in the owner's game remove
   the copies; the entry ends with a tombstone for the life, as a death's does, with no rest, so no other game claims it
   and no game's placement makes it again. The owner's own placement is already off: the flight clears its respawn flag
   and the destroy marks it destroyed (C 1) [inferred: not made again before the next life].
4. **A catch on a copy** (message 105, `ENM_AN_CATCH`): the catcher's game keeps its own catch (the item goes to that
   player's pouch now) and tells the owner, whose game removes its animal by the same death (cause 7: no drop, the
   respawn flag cleared) and sends 104 to any other copy. Both players catching one insect in one network delay both
   keep one (logged; not prevented).
5. **Bird swarms** reuse coverage-builder's flock carry (`coop_enemy_flock.c`, ENM_FLOCK 101: members as stated by the
   owner, written before the copy's calc), with its per-message member count raised or split for 100 members; the
   copy's Gull node and swarm calc must not move its members; the dead bird the owner's swarm leaves is announced by
   the spawn sync (its create call caught as the area-made ones are) and the copy's own is not made.
6. **Rates and budget** (the enemies' pick, for animals): an animal's STATE is sent by its distance to the nearest Link of
   another game: within 20 m every frame, within 50 m every third, within 120 m every twelfth, else once a second, and 3
   frames after any change as for enemies; all animals' STATE share a budget (`TOTK_COOP_AN_KBS`, 80 KB/s), nearest
   first, an animal past it dropping one tier. The enemies' sends are not charged to it.
7. **The table**: whether animals and enemies fit 256 entries is measured at the C-5 place (gate 1's written question:
   the peak entries and the "table full" count); if they do not, `EN_N` rises, or an animal is taken only within 150 m
   of a Link, decided by that count.
8. **Who runs an animal**: animals notice only their own game's Link, so the game of the nearer player runs one, by the
   enemies' hand-over, with 50 m for an animal (its sight) in place of 35 m; a pack (animals of one name within 30 m of
   each other) is handed over together, so its orders and death messages stay in one game. Letting the stand-in give
   off terror (main+0x4cac5c), so one game's animals notice both players, is an option, not this step.
9. **Riding** (the lead's report, 2026-11-22: a Lynel ridden by player 2 showed player 2's stand-in 1.9 m behind its
   saddle in game 1, not in a riding pose): the stand-in rides as the owner's Link does, on the seat's bone every frame,
   in the owner's riding clip, through the bucking and the throw. **Read (research animals/D-rider-attach.md and
   F-rider-pose.md):** the game seats a rider by its ModelBind, writing the rider actor's matrix every frame as the seat
   bone's world matrix times a local one (main+0x25cf88, main+0x2af936c); MOUNT was sent every frame and its offset
   re-read, so the stand-in was not left where it mounted, but it was placed from its owner's offset in the mount's
   root frame, on a copy whose bones come about 50 ms late, with the owner's world turn and its velocity (spikes of
   16 m/s); the riding Link's pose is packed every frame (main+0x257310 takes its ModelBind branch), so the stand-in had
   its skeleton. The ride of 2026-11-22 lasted 10.4 s and ended in the Lynel's RodeoEnd, the game's own throw
   [inferred]. **Built (26b1c805, the lead's choice (b)):** the owner states its riding Link's matrix in the seat bone's
   frame (MOUNT's roff with sunit, sbone and rq; MOUNT grows 12 bytes: a net bump at the merge), and the other game puts
   the stand-in's whole matrix on its own copy's seat bone as drawn, with no velocity of its own. One rule for the
   Lynel, horses, the giant horse, the donkey, bears and deer; the sand seal tows its rider and is not seated so.
   The checker's frame lines give each rider and riding stand-in in its mount's root frame ("rd"), and check.py's
   riders block judges the stand-in against its owner's Link at the lag that fits each second (gate 6).
10. **Kokko anger**: the owner's only; its `Kokko_Simple` go to the other game as shots; `Kokko_IsAngry` stays per game.
    The egg drop is sent as loot from the drop now (main+0x1b55b48), not only from a death.
11. **Not synced on purpose**: NPCs; what an animal notices (each game's own Link, item 8).

**Checker tests** (`coop_check.c` and `check.py`; the record lists every Animal_ and GameRomHorse actor but tack within
120 m of a Link whatever the settings, so a control run shows what the sync leaves out):
- *Shown in both*: each animal within 60 m of both Links shown in both games, paired by placement or spawn key, per
  class; a failure as `missing` or `unpaired` (an area-made animal of one game only), `dup` (two of one identity).
- *Rolls*: each game records its manager's creates (name, candidate point, time; the create call main+0x538ca4); a
  second in which both games created while their Links stood within 300 m of each other is a double roll. Two rolls
  land at unrelated points of their cells, so pairing actors cannot show one: with the spawn sync both games' animals
  are paired.
- *Place and gait*: `pos` as for enemies, and from the frame lines within 40 m the error at the copy's delay against
  H4 B7's bars by gait; the gait floats (RequestGear, StickX) alike within 0.05 in at least 95 % of the seconds both
  record; `anim` the same command.
- *Death and drops*: dead in both within 1 s; the drops (the loot audit) in both games where they lie.
- *Gone in both*: an animal destroyed by its AI or caught in one game gone in the other within 1 s, not dead there.
- *Riding*: while the record names a rider on a mount, its stand-in's drawn root in the mount's frame against the
  owner's Link's in the owner's mount frame, every frame, at the copy's delay.

**Survey places** (from H1's placements; C-5 holds most classes at once):
- *fauna* (C-5, both Links at -2210 400 450 [guess: standable ground there, not read], by day and at 23:00): a pack of 4 Animal_Wolf_A (-2195 405 442,
  pe88f16bcb74d7809), birds (-2229 374 601: 10 LittleBird_A, 6 Crow_A), 4 Boar_B (-2554 305 537), insects (-2198 271
  794: 25 Insect_N); the table count runs here.
- *deer* (D-5, -1858 269 343): 5 Doe_A and a Deer_A within 30 m.
- *fish* (I-8, 3434 105 3947: 16 Fish_F, 14 Fish_G) [guess: water there, not read].
- *swarm* (C-4, -2613 292 -322): Animal_Pigeon_B_Swarm.
- *kokko* (F-6, 374 115 1106): 8 Kokko_A.
- *Lynel* (the existing place) and a horse (TEST_SPAWN of a GameRomHorse beside the Links, ridden by
  `TOTK_COOP_TEST_RIDE`) for riding.
- *area-made*: the fauna place with both Links 120 m apart and then together, for the one-roll gate.

**Gates** (written before the runs; each one pair alone at 58 fps or more, the run against the same run with its
settings off, which must show the fault, else the pass says only that the setting changes nothing; NOT JUDGED with no
animal of the class within 60 m of both Links, or under 58 fps):
1. *Placed land animals and horses* (`TOTK_COOP_MOUNTS=1`, fauna and deer places): no `missing`, `unpaired` or `dup`
   among them in the judged seconds; `pos` and `anim` findings under 2 % of the paired seconds; the gait floats alike in
   95 %; one animal killed by each Link dead in both with its drops in both; the table count and the bytes a second
   (the "en: sent" lines) under the budget, reported.
2. *One roll* (`TOTK_COOP_AN_ROLL=1` with 1): over 5 minutes at the area-made place with the Links together, creates in
   one game only (no double roll), and no area-made animal shown in one game only within 60 m of both Links; with the
   Links 400 m apart each game creates around its own Link. The control (the setting off) shows creates in both games
   in one second. NOT JUDGED when neither game's manager created an animal there (A did not read whether that area's
   ecosystem lists any).
3. *Gone in both* (with 1): a deer scared off by the owner's Link and one by the other Link (after its hand-over) gone in
   both games within 1 s of its owner's delete, and back in neither for the rest of the run (no blood moon).
4. *Small animals* (`TOTK_COOP_AN_SMALL=1`): gate 1's conditions for birds, fish and insects at their places; an insect
   and a fish caught by each Link gone in both within 1 s, the item in the catcher's pouch only.
5. *Bird swarms* (`TOTK_COOP_AN_SWARM=1` with coverage-builder's flock carry): the members' places within 0.5 m p95 of
   the owner's; one dead bird per hit, in both games.
6. *Riding* (the Lynel place, then a horse): the stand-in on its mount within 0.10 m p95 and 0.25 m at most of the
   owner's Link in the mount's frame, every ridden frame; the riding clip the same command in 95 % of the frames; the
   ride ends in both within 0.5 s of each other.
7. *Kokko*: one angered Kokko's projectiles shown in both games; an egg laid in one game lying in both.

**Messages**: 104 `ENM_AN_LEFT` and 105 `ENM_AN_CATCH` (reliable, small). STATE and MOUNT are unchanged in shape; the
gait floats travel in MOUNT as now. Any EnState field added is told to the lead first.

### The tester's Molduga play: the boss bar, the sand dust, the light (2026-11-22, pose-pack)

Mark 1 at 18:03:55; game B ran Enemy_Sandworm 0a00113ed5e79610, game A had its copy. The tester: B showed the
Molduga's name and life bar and big sand clouds, A showed neither, and A's picture was greenish and hazy.

- **The boss bar** [read: main+0x4f8328, main+0x4f8f90, main+0x4faf4c, main+0x4f911c]. The battle-info component
  ([comps+0x140]) builds its flags afresh each frame. "Targeting" (+0x38 bit 0x100) is set when the target holder's
  slot 0 holds an actor; otherwise, under a condition not decoded (main+0x4f8da8's value 10), when slot 6 (the noticed
  one) holds anything. The same call judges the presentation's start and end and sets 0x400 (the bar, the music
  focus). The Molduga's start is TargetingOrConfusing (0x100, or the blackboard bool IsConfusePresentation) and
  InRange (100 m); its end InRangeAndOnGround and Targeting.
  - Seen in the play: A's copy had flags 0x20 against its owner's 0x520, and its slot 0 was "no one" at every hold,
    because its owner's slot 0 named no actor (stated tgt 0). When A ran the Molduga after a take-over, its flags went
    0x20 -> 0x520 with slot 0 empty: the Molduga targets from slot 6. A's copy after handing it back kept 0x520.
  - Fix (coop_enemy_copy.c noticed_hold): the owner states whom slot 6 names (EnState ntc, the spare byte after
    sidx), and a copy's slot 6 is given this game's actor of that player at a change (FN_SLOT_FILL), cleared once when
    the owner's names no one again. `TOTK_COOP_EN_TEST_SKIP=N` leaves it out.
  - **Pass condition** (one pair at the Sandworm place, `TOTK_COOP_EN_BB_UNIT=1`, 58 fps or more, both games'
    pictures at the Molduga's first surfacing): the copy's battle flags have 0x100 and 0x400 in 95 % of the seconds
    its owner's do (the `battle info` lines); the copy's game shows the name and life bar in its picture whenever the
    owner's does; and the `noticed:` line says "given". The life the bar shows is the copy's own, which is its
    owner's ("hp" in the `pos` lines). Not covered: a Molduga that targets from slot 0, the other boss families.
- **The sand dust** [read: ELink2/elink2.Product.140.belnk.zs, user Enemy_Sandworm]. No node starts it: the swim
  dust is the ELink user's property trigger on 水平速度 (horizontal speed) -> Move, switched on the property 状態
  (state); the jump, dive, rise and land effects are action triggers on the slot AS[0] (the AS's command) and Act.
  The copy's calc runs in full (A's `clip:` lines: 0 calcs in the reduced body), so the copy's ELink user lacks an
  input: its 水平速度 [guess: from its body, which a copy has static and moved by puts], its 状態, or its calc's
  XLink part (LODParam EnableXLinkSkip). Not fixed. Settled by one probe run: a log of every emit
  (main+0x340b94: user, key) in both games, which is a new entry hook (COOP_HOOKED_EN) and a rebuild of the
  generated code.
- **The light**: both games logged weather 0 with B pinned to the host's forecast, and B's time of day set to the
  host's about 85 s before the mark. Nothing logged explains A's greenish haze. Not read: the area's environment and
  post effects, or whether B's look is the boss battle's own environment, which A lacked with the bar.

### The tester's Talus play: a slow owner and a death (2026-11-22, pose-pack)

build/sessions/20261122-181507, Enemy_Golem_Junior p4eacdd6cc5cfa8b0; the checker read the drawn pose p95 0.30 m (run by
A) and 0.15 m (by B), 0.54 and 0.80 m in the 3 s after two changes of owner. The tester saw nothing wrong. All of it is
on the body's bone 5 (the probe's bones 5, 11, 16 of 22); the arms are actors of their own, outside this measure.
- **B's first second as owner (36204.7 to 36205.9).** Both games slowed then, B to 39 to 41 ms frames (about 25 fps),
  A to 27 to 28. The owner still sent a pose each frame (pose_send_frame's 36 ms rule), but the copy's T ran 0 to
  40 ms past its newest pose while its root ran on past its newest state (A's motion line: "19 run on at a stated
  pace"), and the pose was held at the newest: drawn up to 40 ms late, then a jump, 0.2 to 1.3 m frame by frame.
  - **Fix**: past the newest, the pose runs on from the two newest, for 50 ms at most (coop_enemy_pose.c,
    POSE_RUNON_NS; `TOTK_COOP_EN_POSE_RUNON=0` holds as before). The clock's own delay (coop_sess.c, two state
    intervals of a fixed 16.7 ms) is unchanged: it moves T 0.25 ms a frame, too slow for a two-second dip.
  - **Pass condition** (a held slow owner: one pair at the Talus place, the owner's game held at 30 fps by
    `TOTK_FPS_LIMIT=30` (its lowest; the play's dip was about 25), the copy's at 58 or more; the case covered is an owner whose frames stay
    slow, and the dip in the play is the same rule over 2 s): the copy's drawn pose p95 under 0.15 m on its streamed
    frames; the frames whose T is past the newest pose (the probe's span 0) under 5 % of them, against about two thirds
    in the play's dip; the `run on past the newest pose` count in the pose line above 0; and in a second run with
    `TOTK_COOP_EN_POSE_RUNON=0` the same window over 0.15 m, so the difference is the run-on's. Not covered: a
    reversal inside the 50 ms (the run-on overshoots by up to that motion).
- **The death (36213.9 on, run by A).** The pick dropped the dying Talus ("not live") at 36214.21, and its copy in B
  eased off and played the death clip alone for 2.2 s, until A's ragdoll poses came at 36216.8: unstreamed, p95
  1.165 m over 115 frames.
  - **Fix**: a dying enemy whose actor lives stays in the pick (coop_enemy_pose.c, pose_all_pick;
    `TOTK_COOP_EN_TEST_SKIP=Y` drops it as before). Its ragdoll's poses go by the same one stream (phase 0 sends a
    picked enemy and a ragdoll alike), and a dying copy took puts in the play (B, 36216.8).
  - **Pass condition**: a Talus killed in a pair run (the survey's Golem_Junior place, its death forced as the survey
    forces it): the copy streamed in 95 % of the frames from its owner's death to its actor's end; its drawn pose p95
    under 0.15 m over them; with `Y` the unstreamed stretch back, so the difference is the pick's.
- **What cost the frames.** By frames a second in both records: the Talus with its arms, alive and fighting, ran 56 to
  61 in both games (36190 to 36203). Every slow second sat on a grass fire from bomb arrows, burning in both games: 46
  cells at 36204 (A 54 and 38 frames, B 52 and 26, back at 36206 when they went out), and 141, 101 and 39 cell lines at
  36210 to 36214 (A 40 to 28, B 55 to 22, back at 36215). The Talus died inside the second fire, not before the dip.
  Not split: the game's fire (its effects on one GPU, two games) against our element sync's work per burning cell,
  as the minute's frame-cost breakdown was cut by the session's end at 36219. Another load on the PC: this session's
  greps over the generated code ran at 36212 (23:17:27 UTC), inside the second dip and not the first; other sessions'
  work then is not known.

### The tester's Lizalfos play: the Ice Lizalfos's ice trail (2026-11-22, pose-pack)

Mark 2 at 19:16:18 (copies of both logs and pictures in the session notes, lizalfos-ice-mark2): game A ran
Enemy_Lizalfos_Ice 9f515e79a8f0453b and drew a white mist and a trail of ice chunks; B's copy drew none.
- **What it is** [read, seen]. Not the breath: the breath is `AttackIce`, six Lizalfos_IceBall shots (785be7ce/0 to
  5), and B's copy shot all six by the shot sync and made its own ExpandIceField where they landed (B's log, twice in
  the play). At the mark A played its horn slash, `HornAttackSharpStart`, `_A`, `_B` (the tester: the ice trail follows the horn's swing). Its module, `Lizalfos.action.sharphornattack`, only plays those commands (ExecuteASPlay): no emit node, no Shooter. The ELink2 data
  (elink2.Product.140.belnk.zs, user Enemy_Lizalfos_Ice) ties `HornAttackSharp`, `_A`, `_B` and `_C` on the action
  slot AS[0] to the key `Horn_Attack_Ice`, a plain asset held from frame 12 to 28 (and 38 to 50) of the command. No
  AI node starts it, so the effect replay never sees it; B's copy played `HornAttackSharpStart` and the rest, and drew
  no Horn_Attack_Ice. The chunks are particles: what hurts a Link in the charge is its clip-armed horn attack, which
  a copy arms by its clip (Lizalfos.md, "armed 100 %"); the trail itself hurts nothing [inferred: an effect asset, not an actor or a shot].
- **The same gap as the Molduga's dust**: a copy's ELink user does not play its own triggers, action (AS[0], Act)
  or property, while the command and clock are its owner's. Which input it lacks is not read: the AS slot's action
  push into the user was not found (the XLink component's setup main+0xa5aef0 names the slots AS[0] to AS[16], Act,
  ActSub and the rest; its per-frame push is not among the class's methods read), and the user's own trigger pass is
  not found. "Act" is the AI's action slot: a copy, running no AI, has no Act actions, so a Molduga's InterruptSmash
  landing dust cannot come that way at all.
- **Logged now** (coop_enemy_fx.c xl_say, `coop: en: fx: users:` once in 30 s an enemy, owner and copy): each effect
  and sound user's emit guard (main+0x4db630: its current buffer's +0x20) and its resource's +0xb0 (searchAndEmit,
  main+0x340980 refuses at 0); and the replay's handle read back ("effect 1 made, 0 not"), so a replayed key the
  copy's user refuses shows.
- **The record of what is drawn** (the lead's rule, the tester's verdict of the night: the copies' particle effects
  are missing for every enemy and must always be synced). Every XLink event is set up in one place, `emit(%s)`
  main+0x340b94 (event setup main+0x340f00 has no other caller [read]), so an entry hook there records each effect
  ("y") and sound ("t") made on an enemy's user by its key, whatever made it: a node, the user's own trigger, a
  component, the replay (coop_check.c coop_check_emit_made; a new COOP_HOOKED address, so the generated code is
  rebuilt). check.py judges them as it does effects by key: "Effects and sounds made, by any path".
- **Pass condition for the fix** (the lead's): at the Chuchu, Lizalfos and Molduga places, one pair each with the
  record on, the copy's effects made match its owner's by key in 95 % or more (check.py "effects made" found share,
  `fx_found`), with the tester's eye as the final check. The first run with the recorder also answers whether a
  trigger's effect goes through main+0x340b94 at all: an owner's `HornAttackSharp_A` with no `Horn_Attack_Ice` "y"
  would say it does not.
- **The recorder's first run** (build/survey-fx on 217194eb, the survey's Chuchu, Lizalfos and Sandworm places, one pair
  on slot 1, 47 to 59 fps): it saw 392, 2738 and 436 effects and sounds made, where the old by-key record saw 0, 0 and
  32. So the triggers' effects go through main+0x340b94: the Ice Lizalfos's owners made `Horn_Attack_Ice` and its copies
  did not. The copies' share of their owners' effects, by name (fx_found, target 95 %):
  - Ice Chuchus 6 of 14 and 5 of 13 (that pair ran at 47.6 and 47.4 fps: under 58, not judged, to run again; missing `Charge_Ice`, `ChemicalAttack`, `JumpAttack`, `Damage_Dead`, `VoNotice`, `Walk`);
  - Lizalfos: the Middle 118 of 365 and 51 of 303, the Guard 19 of 85 and 25 of 70, the Ice 60 of 352 and 120 of 343
    (missing `AttackTongue`, `AttackTongueReady`, `BackStep`, `FootStep`, `Footprint`, `Horn_Attack_Ice` and voices);
  - the Molduga 7 of 18 and 21 of 64 (missing `Appear`, `Body`, `Dive`, `JumpAttack`, `Anger`), and its copies made
    28 and 51 the owner had not;
  - a captain construct beside the Chuchus 6 of 55 and 18 of 64 (`Mvmt_*` and `AttackRushStart`).
  - So the fix's work is all of it: footsteps, voices, attacks and deaths alike. The cause placed above (a copy's effect
    user follows no change of its AS[0] action) fits the clip-driven ones. The extras on the Molduga's copies are
    its own triggers firing off its own state: they are the same fault seen from the other side.
- **An effect that never ends: the Frox's inhale** (the tester's Frox play, 2026-11-22, Enemy_Mogurudo_Junior
  26b7746911947d00; logs kept in the session notes, frox-inhale) [seen in the logs; read in the ELink2 data]. Its tall
  whirlwind is the key `Inhale`, an action trigger of AS[0] on `InhaleStart`, `InhaleLoop` and `InhaleTurn`, held while
  that action runs and ended by the trigger when the action changes. Game 2 ran it and played `InhaleStart` (its log
  line 126460), and 28 lines later handed it to game 1 (126488) while still in `InhaleStart`: its actor became a copy,
  and window 2's whirlwind stayed for good. Its copy then played `InhaleStart` and `InhaleLoop` again (from 127473) and
  drew none, and game 1's copy drew none at all. So it is one cause, seen from both ends: a copy's effect user follows
  no change of its AS[0] action, neither the start of a trigger's effect nor its end, and an enemy that becomes a copy
  mid-action keeps whatever its triggers had started. TOTK_COOP_EN_TAKE_STATE was 0 that night; the new owner did not
  inherit the effect (window 1 showed none).
- **The fort Talus's rise dust, the same cause** (the tester's play, 2026-11-22, Enemy_Golem_Fort_A c8344ccd6156d492;
  logs kept in the session notes, fort-talus-dust) [seen in the logs; read in the ELink2 data]. Its rise is `GetUp`
  (and `Unite`), whose AS[0] action triggers start the keys `Vibration` and `Unite`. Game 1 claimed it (its line
  129493), played `GetUp` as its owner (129578), and handed it to game 2 at 130180 still in `GetUp`: its actor a copy
  from then, the dust lasted until about 131002 (its copy's `Wait`) or 131502 (game 1 took it back), some 10 s of
  clock lines [inferred which: an owner's user follows its actions again]. No effect replay was involved (no "told to
  its copies" line for it then), so not a start told back. Six hand-overs followed (A 130175, 131502, 134203, 136763);
  the case is a hand-over within an action that a trigger holds an effect for.
- **Pass condition, the end** (added for the fix): an effect a game started for an enemy ends in that game when its
  owner's ends, wherever the enemy's ownership is by then: in the record, every "y" of a held effect in a game is
  followed by its end within 1 s of the owner's end, across a hand-over too (a Frox handed over mid-inhale, forced as
  the survey forces a hand-over, `TOTK_COOP_EN_TEST_OFFER_IN=InhaleStart,<clip clock>`; and a fort Talus handed over in
  its `GetUp`, `TOTK_COOP_EN_TEST_OFFER_IN=GetUp,<clip clock>`, its `Vibration` and `Unite`), and no effect of an enemy left in a
  game 5 s after its owner's ended. The record needs the effect's end for that: the event's kill (not yet hooked) is
  added with the fix.
- **The cause, corrected** (2026-11-23, from the recorder's run build/survey-fx) [read from the records]. "A copy's
  effect user follows no change of its AS[0] action" is one source of three, not the cause of the whole gap.
  - The users are open on a copy. All 45 `fx: users:` lines of copies read guard 1 and resource 1, as their owners'
    do.
  - The clip's own events pair. Vo_Jump, SknSmall, Throw_*, Vo_Attack_* and HornAttack_Frozen came in both games
    within 0.8 s, 85 to 100 % of them.
  - A copy made none of the rest. Counted by the frame lines' copy list (each event placed by the nearest frame),
    copies made 0 FootStep, 0 Footprint and 0 Horn_Attack_Ice, against owners' 517, 321 and 22 at the Lizalfos place.
    Of 347 effects there, copies made 3.
  - The sources [read in Ghidra]:
    - **The foot component.** FootStep and Footprint are emitted only by comps+0x468's update, main+0x3291a0 (and
      its Footprint part main+0x33fda4), called from the component dispatch main+0x194fd7c. It decides a step from
      its own foot test (its +0xb8 enable, its +0xb9, a foot-contact pass over its +0xa0 feet), not from a clip event.
    - **The ELink user's action triggers** (Horn_Attack_Ice; the Molduga's Dive, Body, Appear, JumpAttack).
    - **A tail not yet placed** (SknBig, Vo_ArrowShoot, RagdollLand, Vo_Damage_S, Drag:*; the Chuchus' Walk and
      Charge_Ice).
- **The measure, its question written before the build:** each made effect and sound records where it was called
  from: "from", the emit's return, and "from2", the frame above it. A once-in-2-s line per enemy ("fx: foot:")
  gives its foot component's +0xb8, +0xb9, +0x9c and +0xa8, and the early-return word [[F+0x18]+0x228]+0x68 +200,
  owner and copy alike. From one pair at the Lizalfos place and one at the Sandworm place, at 58 fps or more:
  (1) every missing key of the copies goes into a source by its callers, with the share found per source;
  (2) the foot component's values on a copy against its owner's, and which one differs.
  The design is chosen per source after that:
  - a source that can run from what a copy already has (bones, clip, action) gets the input it lacks;
  - one that needs state only an owner has is carried by key from the owner's emit, and the copy's own emits of
    that source are left out.
- **Pass condition for the read** (one pair at the Lizalfos place, its Ice form fighting, `TOTK_COOP_DEBUG=1`):
  the copy's `users:` lines against its owner's: guard and resource equal, or the one that differs named; and every
  replayed SearchStart, BombNotEat or other key "made". Then the fix: either the copy's user given what it lacks, or,
  if the trigger pass cannot run on a copy, the owner's trigger emits carried by key as the replay carries node emits
  (a hook at the emit, main+0x340b94, which is a new COOP_HOOKED_EN address and a rebuild of the generated code).

### The tester's Moblin play: seven deaths at once (2026-11-22, pose-pack)

build/sessions/20261122-192216. The Bokoblin copies' drawn-pose tails (p95 0.45 to 4.0 m) are one stretch, 40188.5 to
40190.9 [read: both records, per frame]: A won the camp's group of seven at 40187.4 and its Link killed them in a second
(electricity, fire, ragdolls, 14 and 10 drop requests in the two games). Both games fell to 18 to 20 fps (A 21 frames
in the second 40189, B 15, from 60) until 40190.5. The owner sent each ragdoll's pose every frame, 34 to 50 ms apart;
the copy's T ran 60 to 100 ms past its newest pose (B took one pose a 60 ms frame, latest-only, seq 49, 53, 55, 57, 61
never put), the ease stepped it off a stream stale over 33 ms, and the copy drew its own death clip, the same command
and clock as its owner's, while its owner's body was a ragdoll thrown metres: 1.8 to 4.5 m. Not a pick drop (a ragdoll
is sent unpicked) and no riders. Notes: pose-pack-moblin-play-placed.md.
- **Fix** (coop_enemy_pose.c): a copy whose owner states a ragdoll is never eased onto its own clips while its stream
  is fresh (under 300 ms), and its pose runs on past the newest like any stream's (POSE_RUNON_NS, 50 ms at most).
- **Pass condition** (a pair at the survey's Bokoblin camp, a ragdoll forced there as the survey forces one, both games
  held at 30 fps by `TOTK_FPS_LIMIT=30` for the window so the stream is 30 to 60 ms stale): no frame of a
  ragdoll-stated copy at an ease share under 1; its drawn pose p95 under 0.30 m in the ragdoll's seconds (against
  1.8 to 4.5 m here); with `TOTK_COOP_EN_POSE_EASE=0` the same window as a check that the ease was the difference.
- **The frame rate: not split.** The play logged no part's time (the stream's work timers printed only in a flip
  window). In both games the slowest seconds are the deaths' seconds, with 19 burning cells in A and 17 in B, 6 to 7
  deaths, 7 ragdolls starting and 10 to 14 drop requests; five other dips (40215, 40274, 40312, 40325, 40337, 26 to 41
  fps, in both games in the same seconds) have nothing logged beside them. This session ran no tool at 40188 to
  40191; other sessions' work then is not known.
  - Logged now under `TOTK_COOP_DEBUG=1`: `coop: en: pose: work:` once a second, the frames and the stream's work by
    part (pick, pack and encode, send, receive and decode, put) in ms of thread time a frame.
  - **Pass condition for the split** (one run after the play, the same camp, debug on): in the seconds of a group's
    death the stream's parts summed under 2 ms a frame, or named as the cost; then the same deaths in one game run alone, with
    no other player joined (the setting for that is not read), for the game's own cost against the pair's.

### "Next family" in a hand play (2026-11-22, the tester's request, pose-pack)

Both Links are moved to another family's survey place while the games run, without a restart:
`tools\coop\play_next.ps1 -Family <name>` writes each game's place from tools\coop\survey_places.ps1 (A's to game
1, B's to game 2) into the travel files play_two.ps1 gives the games (`TOTK_COOP_TRAVEL_FILE`, build\travel_cmd_1.txt
and _2.txt). Each game reads its file four times a second from its Link's tick and puts its Link there as the test
travel does (coop_notices.c travel_file, held and put again as travel_keep holds a put), and logs `coop: travel file:
request <n>: <family>: this Link put at x y z`, the line a session record splits by. A request is acted on only while
the world runs: not in a load (coop_sess_loading), not while phase 0 stands (a menu), only after the world clock has
moved for half a second running, and not while an earlier put is still being held; until then it waits.
- **Pass condition** (a short scripted pair after the play, play_two's settings, no input script needed): a request
  written at the world's 30 s and another at 60 s (two families' places) each logged once in both games, each Link
  within 20 m of its place 2 s after its line ("is there" from travel_keep), the second request's line in each game
  after the first's; a request written while a game sits in its load screen or a menu is logged only after it leaves
  them, and no crash or hang in either game; the session's check.jsonl and logs carry both lines so the record splits.
  Not covered: a request while a Link is in a shrine or riding.
- **First play (2026-11-22, build/sessions/20261122-203932): no move.** A Wizzrobe request at about 20:47 was logged by
  neither game in 15 s of a running world. The setting reached them (cfg_get reads the environment for any key; the
  start's own travel held in both, 0.6 and 0.7 s). The gate counted 30 of this Link's ticks with the world clock moving
  and started again at any tick that read the same clock; that clock moves at the game's presents (frame_rate.c
  world_clock), not at the Link's tick, so a repeat came often enough that the count seldom reached 30 [inferred from
  the code; the ticks' clock values were not logged]. Now it counts the world's time since it last stood (half a
  second), and a waiting request says why every 5 s (`coop: travel file: request <n>: <family> waits: ...`).

### Copies' clips held or jumped, every family (2026-11-22, the lead's live checker run, pose-pack)

check.py on the live logs of the tester's play (build\check_live.txt) failed "the copy's clip held or jumped" for
every family since the Toby launch, the copies 2 to 10 times their owners: Keese_Electric 21 % (owner 2 %),
Golem_Little 10 % (1 %), Golem_Fort_A 9 % (0 %), Zombie_Boss_Junior 9 % (1 %), Chuchu_Electric 8 % (1 %),
Bokoblin_Guard_Junior 6 % (0 %). The measure (check.py clip_uneven): within one command's frame-by-frame stretch, a
step of the clip clock that stands (under 1e-4), goes back, or is over CLIP_JUMP times the stretch's median step.
- **Pass condition** (the lead's): every copy's held-or-jumped share within 2 points of its owner's, at the families
  above and one pair at the survey's Bokoblin camp, at 58 fps or more in both games; with the cause's switch off the
  same window over it, so the difference is the fix's.
- **The cause** [read: both live records, 2026-11-22]. The LOD manager thins an enemy past its near area (one calc in
  four or five frames); an owner within 40 m of another player's stand-in is held out of that (LOD+0x90 bit 19, cause
  C), a copy was not. By the copy's distance to the nearest Link: within 20 m 1 to 7 % of its steps held, from 20 to
  40 m 11 to 47 %. Drawn or not: copies held 4.4 % (A) and 1.8 % (B) of drawn steps against their owners' 1.3 and
  0.3 %, and 6.6 and 9.5 % undrawn; a drawn copy's holds come as runs of three or four frames then one step of 2.0
  to 2.5 units, the thinning's rhythm.
- **Fix** (coop_enemy_copy.c): a copy within 40 m of this game's own Link is held as its owner is held near the
  stand-in (let go past 45 m). `TOTK_COOP_EN_TEST_SKIP=L` leaves copies unheld, the pass condition's off window. Its
  cost is a copy's full calc each frame within 40 m (its AI does not run), as the owner's hold costs.

### The tester's construct deaths: the copy draws a fall of its own (2026-11-22, pose-pack)

Two captain constructs (Enemy_Zonau_Golem_Junior 8b8794b694997f47 and 84e5b7e44c215358, the Zonau_Golem place on the
Great Sky Island), both run by game 2, died "weird on one screen": window 1, game 1, the copy. Their owners' deaths in
game 2 looked right. Read from the play's live records (build\v143play\logs of both games, at the games' 21:24 and
21:25), frame by frame with the pose probe (TOTK_COOP_EN_TEST_POSE=1 was on).
- **What follows the owner** [seen]. The copy's actor place and turn follow its owner's through the whole death, the
  rise of 2.6 m and the turns at `Die` 61 to 108 included (its "asked" place is the owner's). Its `Die` clock runs
  2.4 units behind its owner's (about 80 ms). Its last frame came 0.04 and 0.07 s after its owner's.
- **What does not: the drawn bones** [seen]. Before the death the copy's three probe bones stood within 0.01 to 0.02 m
  of its owner's at the moment its root shows. From `Die` 0.5 they part: 1.0 m at the owner's `Die` 1.5, 4.7 m at its `Die` 6, then
  7 to 14 m to the removal, both deaths. check.py's whole-play drawn pose read p95 9.6 and 11.7 m for the two.
  - The owner falls one way, and its two deaths ended in different lies (their probe bones 1.6 to 1.9 m apart).
  - The copy falls the other way after rising, and its two deaths ended in the same pose to the centimetre (at `Die` 55).
  - From `Die` 41 on, the copy's bones stand still in its root frame. So when the actor rises and turns at `Die` 61
    to 76, the copy's pieces rise and turn with it. The owner's stay where they lie in the world.
- **The stream at the death** [seen].
  1. The play build dropped the construct from the pick 0.35 s after its death ("dropped at 7.8 m", "not live 1").
     That build predates 7d9eddfa (on pose-pack, not on main), which keeps a dying enemy in the pick while its actor is
     in state 2 to 6. The constructs' actors stayed in state 4 until their removal (the records' "st").
  2. In the 0.35 s it was still streamed, the copy was put on every frame: the pose one frame old, the stream's share
     1, the drawn moment 78 ms behind. Its bones still went its own way: 1.0 m off at the third frame of `Die`,
     6.9 m at the twentieth. So keeping the stream through the death does not fix it alone.
- **Not the size refusal** [seen: the play's report, build\sessions\20261122-205154, and both logs]. "Could not send
  the pose of 5 (A) and 2 (B) enemies in a ragdoll (their skeletons too large)" counted skeletons of 0 bones: a
  Hinox's rib, chin and eye, the Talus's two arms and a bee swarm, parts with no skeleton read. No construct was
  refused. The runtime now says "has no skeleton read" for those, and check.py lists them without failing.
- **The reading** [inferred, not read in the game's code].
  - The owner's pieces vary from death to death: physics. The copy's fall is the same each time: a clip.
  - A put that won would have drawn on the copy what the stream carries. The Stal collapse found nothing that writes
    a copy's bones after the put (above). So the records the owner sends hold its clip's fall, not its pieces as it
    draws them.
  - The constructs' death module `ZonauCommon.die.module` runs `OneShotRRCRqeustAddEntityDynamicBody` (R19: families
    F04, F31, F52, F57, F95, the soldier and captain constructs among them). Its node, main+0x2571558, appends one
    request (an entity number from its input, 3 or 5 in the data, and a vector) to the ragdoll-reaction component's
    list at +0x1a0 (count; +0x1a4 capacity, +0x1a8 the entries, +0x1b0 the free list) [read]. That component is the
    one whose state at +0x20 reads 0 through the deaths [seen]. [guess: the list turns those pieces into dynamic
    bodies that fall where physics puts them, outside the ragdoll states the stream watches]. A copy runs none of its
    AI's nodes, so its pieces stay on the clip.
  - Not the other phase that reads bodies back into bones: main+0x2afa920, with its readback main+0x290b90 (its only
    caller), is slot 50 of another class's table (main+0x3946420; slot 49 main+0x2afa5f8), not the enemies' phase
    main+0x245030, and it calls no 0x245030 [read: the table and the lifted f_7002afa920]. The constructs ran
    main+0x245030, one entry a frame with the put over it (the records' "pd").
  - Not read: where the list's requests are taken, and how those bodies' places reach the owner's bones: its records
    before or after the stream's sample, a record's build bits the stream does not write, or its finals.
- **Pass condition** (the Zonau_Golem place, 58 fps or more in both games; one kill run by each game, by hand or forced):
  - Through every death, from the owner's last second alive to its removal, the copy's three probe bones are judged in
    world places, each frame rebuilt from its own actor place and turn. Against its owner's at the moment the copy
    shows: within 0.3 m at p95, with no stretch over 1 m longer than 0.25 s.
  - The copy is removed within 0.5 s of its owner.
  - check.py's "Deaths" judges both. On the saved records of this play it judged 11 deaths and failed six:
    - the two captain constructs, p95 11.1 and 12.9 m, over 1 m for 3.6 s;
    - two soldier constructs (Enemy_Zonau_Robot_Middle, run by game 2), p95 5.3 and 5.2 m, over 1 m for 2.9 and 1.9 s:
      the same fault, by its size;
    - a Molduga, p95 1.10 m, and an Electric Chuchu, p95 0.45 m, their actors' places 0.00 m apart: their bones,
      not read yet.
    - Passed: a Bokoblin, two cliff Bokoblins, a Zombie_Boss_Junior (p95 0.04 to 0.11 m) and the fort Talus (0.27 m).
    - Every copy was removed 0.03 to 0.10 s after its owner.
- **The measure** (after the play; TOTK_COOP_EN_TEST_POSE=1 TOTK_COOP_EN_TEST_REBUILD=1 at the place):
  - (a) The rebuild test runs on every frame of a dying enemy, the owner's and the copy's. At the owner's sample, are
    its drawn finals the finals its records build? If not, the records lack the pieces. Its line also counts the
    records whose word 0 carries the bits 0x0c000000 (built from the parent's final, not written by the stream) and
    gives bone n/2's word, in both games.
  - (b) The probe gains the owner's own bones as they stood at its sample, beside the bones as drawn. Does anything
    write its bones after the sample?
  - (c) The rebuild test's copy kind: does the copy draw its records after the put?
- **The fix follows the measure.** If (a) differs, the owner sends what it draws: each bone's record made from its
  final and its parent's final. If the build bits differ between the games, the stream carries them. If (b) differs,
  the sample moves after that writer. If (c) differs, the copy's put goes after what overwrites it. Not written until
  the measure has answered.
- **For the run.** It needs pose-pack's build: (a) and (c) fire only while a dying enemy stays streamed (7d9eddfa).
  The dying lines stop at 1500, about three deaths of both kinds, so kill the constructs first. Read (b) at `Die` 0 to
  10, before the actor turns: it is in the root frame.

### The tester's Mucktorok: the copy's shark lies on the floor (2026-11-22, pose-pack)

The tester's words: "Mucktorok needs the molduga fix wherein the molduga wasn't doing its in-the-ground pose properly".
Enemy_DungeonBoss_Zora_Underground 382c9d3a1d195e40, the survey place DungeonBoss_Underground (Depths), from the travel
request 16 in both games' live logs. Game 2 (build143play) claimed it and ran it until a hand-over at epoch 2; game 1
(build143) had its copy. The tester's mark 14 (22:00:55, both games, at the start of an `AttackSharkSwim`):
- game 1, the copy: the whole shark lies on top of the arena floor, its body, fins and eye in full view;
- game 2, the owner: a dark heap in the muck with one glowing spine above it.
- **Not the Molduga's mechanism** [seen: both records at the mark]. The boss's own skeleton is drawn the same in both
  games: its actor at the same place and height (-443.631), bone 0 on its actor's place in both, its three probe bones
  within 0.02 m of each other, both drawn (view 3), the stream put on the copy every frame. The Molduga's depth was a
  bone offset of its own skeleton; the Mucktorok's skeleton has none that differs.
- **What its shark is** [read: the census of its graphs, R19's node map, Ghidra]. In its Main graph (which a copy never
  runs):
  - `ExecuteShooterPrepare` readies a projectile actor of its Shooter, `Enemy_DungeonBoss_Zora_Bullet_Shark` or
    `Enemy_DungeonBoss_Zora_Bullet_SharkFin`, held at its bone `Root` with the parent-child dependency on;
  - `OneShotDungeonBossZoraSharkAsPlay` (main+0x251ef4c) sets the value SharkASName (main+0x196d460) that picks the
    shark's clip (`SharkSwim`, `SharkTurn`, `SharkWaveJumpStart`, `TarSharkRush` and the rest);
  - `OneShotDungeonBossZoraSharkSleep` and `...SharkModelBindClear` send messages to the shark actor
    (main+0x22042a0);
  - `OneShotSetOnlyModelVisible` (main+0x2588c64) shows or hides the boss's own model: main+0x1b87b50 writes the model
    controller's +0x9c with dirty bit 0x100000, or, with no controller, the actor's +0x444 bit 16.
  - The sync covers some of these: the shot replay makes every prepare and shoot of the owner's on the copy
    (coop_enemy_shot.c), and a copy takes its owner's +0x9c with its dirty bit (coop_enemy_copy.c, the model looks).
    The shark's clip value and the two messages have no carry [read]. Not seen in the records: the boss's +0x9c and
    the shark actors (the record lists enemies, not their projectiles).
  - [guess: the owner shows the shark actor in its tar clip in place of the boss's hidden model, and the copy shows its
    own boss model, or a shark with no clip of its owner's]. The measure decides.
- **The other swimmers and diggers, by mechanism** [read: the census of every Enemy_ actor's graphs]. The Molduga's
  depth runs in a NoCalcSkip unit with `ExecutePhysicsBoneMatrixControl` and `ExecuteSandWormHeightField`: of all
  enemies, only Enemy_Sandworm has bone-matrix control in such a unit (Sandworm.utility.nocalcskip and its
  SandOffsetUpdate module). Every other `ExecutePhysicsBoneMatrixControl` is in a Main graph (the sleeping and ragdoll
  deaths, the Stal carry, a Like Like's eat, a Lizalfos's mimic, a Hinox's punch), whose bone requests the bone record
  (TOTK_COOP_EN_BONE_REC, on) and the pose stream already carry. Other NoCalcSkip units (the Talus kinds, the Treants,
  the Wizzrobes) move no bones. `OneShotConditionSetHidingInGround` (Talus, Octorok) and
  `QueryWorldInfoGetUndergroundRate` set or read states, not poses. So a rule by mechanism picks the Molduga alone
  today; it belongs in the generated key table (below), not in a second list.
- **Pass condition** (the DungeonBoss_Underground place, 58 fps or more in both games, each game owning it once, through
  `AttackSharkSwim`, `SharkTurn` and a wave jump):
  - every second both games list it, the copy's model enabled flag (+0x9c) is its owner's;
  - every projectile the owner holds (its record prepared) is held in the copy's game too, by name, within 1 m of the
    owner's and with the same hidden mask, in 95 % of those seconds, no stretch of over 2 s without;
  - the boss's drawn pose stays as it is now (check.py's drawn pose p95 0.15 m);
  - and a mark picture of each game through a swim shows the same shark.
  - check.py's "Held projectiles and the model's enabled flag" judges the first two from the records' "me" and "pj".
- **The measure** (the records, every enemy): the seconds' line gains "me", the model controller's +0x9c, and "pj",
  each projectile its Shooter holds or has shot (record state 1 or 2): its actor's name, the record's state, its place
  and its hidden mask. Run at the place after the play: which of the guesses holds names the fix (the shark's clip
  value carried, its messages replayed, or the copy's own model hidden).
- **"One muck was shooting, the other was just idle"** [seen: both games' seconds records from the travel request to
  the boss's rest, 204 seconds listed in both]. The boss's own slot-0 clip was its owner's in 203 of the 204 seconds,
  both before and after the hand-over at epoch 2: the boss itself did not stand idle on either screen. What shoots and
  swims is its projectiles: the shark (above) and the muck shots (Bullet_TarCreator, _SeaAnemone, _AirRaid, _Beam).
  Each game made its own reserve of them at the boss's home at load ("made here ... sent to the others"; one request
  answered each way), and the shot replay drives the copy's own records ("taken from owners, made on copies" rose with
  the owner's shots). Which projectiles stood still on the copy is not in these records: the "pj" field above records
  them, and the same pass condition judges them.
- **"If neither link is looking at it, it ... stops attacking"** [seen: game 1's records, 9684 to 9808 on the session
  clock's seconds mod 10000, game 1 then running it]. From 9684 the boss swam `AttackSharkSwim` in a 10 m circle for
  over two minutes and attacked no more, its clip running at 30 a second and its place moving, so it was not paused
  (the LOD's pause holds the clip and the place). Both Links stood still 25 m from it the whole time. Its view class
  was 1 (outside game 1's cameras) then, but it had also turned, beamed and turned again at view 1 (9663 to 9677), so
  not being seen is not what stopped it [inferred]. [guess: its AI waits for a target that moves or comes into its
  range: `ExecuteDungeonBossZoraAimForPrey`, `ExecuteDungeonBossZoraMetaAI`, `ExecuteDoungeonBossZoraSharkMigration`
  (radius 22) are its own nodes, not read]. Whether vanilla does the same is the question: one game alone at the place,
  its Link standing still 25 m off for 90 s, facing the boss and facing away, against the same with the other game's
  Link there. If the lone game also circles, it is the boss's own; if not, the co-op stand-in or the LOD hold is.
  The frame-drop item (the culling stutter) is not this: here the clip ran on.
- **Keys, one table.** The Molduga's keys (bb_kinds in coop_enemy_copy.c) and its whole pose always sent
  (pose_stream_molduga) are by name. Survey-builder's coop_mode_keys.py reads the RomFS for the take-over's keys (R59's
  T). The rule by mechanism belongs there as a second list, generated the same way: the keys a NoCalcSkip unit reads
  that only graphs a copy does not run write, and the kinds whose NoCalcSkip unit has bone-matrix control (stated every
  frame in EnState, its unit let run, its pose always sent). Done after that generator lands on main, not beside it.

**Where it stands** (2026-11-23, the animal builder, on the moblin builder's 1adf4bd5 and 42e91371):
- *Gate 1, built, not run.* The moblin builder's commits added:
  - the record's animals ("u", with `TOTK_COOP_CHECK_ANIMALS=1`);
  - the gait record ("gq");
  - the gear carry for horses and animals;
  - the 50 m hand-over with packs;
  - the copy's carry past its newest state;
  - the places `Animals_Wolves` and `Animals_Deer`.
- On top of them:
  - The gait floats are typed and set by name. The id calls (vt+0x290, vt+0x70) had never been tried. Variation, a
    string key, is out [read: each ASB's blackboard, research animals/scratch-E].
  - A received MOUNT is checked.
  - The budget is ranked (`coop_animal.c`, the lead's rule of 2026-11-23). The kept animals keep their tier: within
    20 m, aiming at a Link, in a battle verb, or ridden. The rest drop tiers, farthest first, until the budget holds.
    Each animal's tier is logged every second.
  - The table line gives its peak and the entries refused.
  - check.py's section "Horses and animals" gives the gate's verdict per class, as the pass condition above states
    it. The tiers are checked: no near or kept animal drops.
  - Each place has a `-control` (`TOTK_COOP_CHECK_ANIMALS=1` alone, judged with `--animals`), plus
    `Animals_Wolves_Night` and `Animals_Horse`. The horse place is the lead's word: MOUNTS turns the horses' code on.
- On made-up records check.py passed a copied deer and failed a planted gait mismatch and a near animal's dropped
  tier. The survey's Bokoblin record, with a bird and an insect added, kept its FAIL list.
- The first judged run (Animals_Wolves on af94dcda, 59.5 and 59.6 fps):
  - 9 land animals within 60 m of both Links, one owner and one copy in every second;
  - no pos, anim or owner finding;
  - the gait alike in 97.5 % of seconds, compared every frame at the copy's lag;
  - 4 wolves dead in both games in the same second;
  - table peak 24 of 256 entries;
  - animal bytes at most 73 KB/s, never over the budget;
  - no near or kept animal dropped a tier.
  It failed on 3 seconds of a rupee rabbit missing in game B, 7 m from its Link. B's own AI deleted it at its flight's
  end, A took the offered entry over, and A's animal stood alone until A's AI deleted it too. So gate 3's message 104
  is built now (`coop_animal.c`, ENM_AN_LEFT), not run.
  - Both Links fell 25 m at 70 to 78 s, the strike chasing the wolves (the survey's line says NOT JUDGED for that).
  - check.py's per-copy motion lines had the command the same under 95 % for two wolves and the rabbit, and clips
    held or jumped 6 to 7 %. The lead's word: gate 1 counts these too (the "Horses and animals" section lists them).
    The animals' part was their own: the copies 20 to 40 m from their game's Link were stated every third frame. Now
    an animal is stated every frame within 40 m, as an enemy is, and is kept there under the budget. A Like Like of the
    same run held or jumped 10 % with every frame stated: that cause is the enemies' and pack-builder's.
  - The strike's search is its 25 m again (no radius): at 150 m it chased the wolves and both Links fell off the place.
- The copies' battle commands (the second and third judged wolf runs, build/survey-animals-w2 and -w3).
  - What happened: the copies stood in Wait while their owners played Roar, BattleTurn and Hit_BackStep.
  - The cause is the Quadruped event, not the AS_update gates: a wolf's battle actions ask an event
    (ExecuteQuadrupedRequestEvent, main+0x1bdb640, Q+0x6c), and the component plays that event's command; a copy
    asked none [read].
  - The owner now states its event for every actor with a Quadruped component, and the copy's game asks the same
    request when it changes (b0554371 and its follow-up).
  - Which actors reach a graph that asks one [read: research animals/scratch-E/qev_scan.py over the RomFS's AI
    graphs, 38 such graphs]:
    - every Lynel: Junior, Middle, Senior, Dark and the four Boss forms, by QuadrupedCommon.action.turn.module;
    - all 37 horses;
    - 30 animals: bear A and B, boar A and B, bull, cassowary and sky cassowary, cow, deer, doe, dog A to C, elk,
      fox A and B, goat, Pao, rupee rabbit, sheep, squirrel, the sand seals (A to C, SP_A, SP_C), wild goat, wolf A
      to C.
    - No other enemy: the Hinox, the Kokkos and the birds reach none.
- Left for the run to show:
  - both games' area-made animals (until gate 2);
  - the puts' heights [guess];
  - a deer's kill: the swings come at 62 to 84 s, after the deer fled from the puts.
- Not covered by gate 1:
  - the densest place's table and bytes;
  - the animals' drops (sync_audit.py);
  - the 58 fps rule;
  - a horse's tack and the wild-herd hook (no herd at the horse place).

**Where it stands at the wind-down** (2026-11-23 05:10 US Eastern, the animal builder; branch claude/animals-d120bc):
- Done (judged on slot 1, both games over 58 fps; records in build/survey-animals-*):
  - Wolves by day pass gate 1 for the animals (r2-Animals_Wolves): no animal finding, gait alike 97.7 %, bytes never
    over the budget, no near or kept animal dropped a tier, wolves dead in both games with their drops in both.
  - The controls (TOTK_COOP_MOUNTS off, judged with check.py --animals) show the fault:
    - wolves: 51 missing animal-seconds, pos and anim each 5.3 %, a wolf dead in one game only;
    - deer: 38 missing, pos 18.7 %.
  - The Lynel control on 421f5cad passes check.py (frame-by-frame gait 100 %): the Quadruped event carry reaching
    Lynels regresses nothing.
- Built, not run (72092c25):
  - animals stated every frame to 45 m, which ends the deer's stutter at 39 to 42 m [inferred from r4];
  - a horse's bools and StickValue/StickY carried.
- Open:
  - Deer (r4, 59.7 fps): 2 fleeing copies with stutter over 1.5x; the 45 m change is meant for them.
  - Night wolves (r4, 59.7 fps): one copy's clip held or jumped 8 % within 40 m (12 of 1075 steps), Wait looping.
    The catch-up's clock error is not taken modulo the loop. pose-pack has it as a shared copy item ("A copy's
    looping clip sawed back past its loop", its branch 101b8260).
  - The ridden horse (r5-Animals_Horse, GameRomHorse21, a Bokoblin_Middle's mount, 59.9 fps): anim in 40.4 % of
    paired seconds, the copy's slot dropping Move_Ridden. The horse bools did not change it; the cause is not read.
    The Bokoblin rider fails error and stutter. The rider placement is moblin-builder's seat-bone code (abb05683).
  - The unridden horse (r5-Animals_Horse_Wild, GameRomHorseSpPattern at E-5 -338 129 53): NOT JUDGED, no horse within
    60 m of both Links. Whether it is there at the camp save's hour, or wanders off, is not read.
  - Not run yet: the controls of both horse places and of the night wolves; deer and night wolves on 72092c25.
- Next:
  1. Read why the ridden horse's copy drops Move_Ridden. Its rider's ride state on the copy is the first suspect: the
     copy Bokoblin seated by the ride call.
  2. Find an unridden horse that stands at its placement.
  3. Rerun the deer and the night wolves (after pose-pack's loop fix).
  4. Gate 1 passes when wolves, deer, night wolves and both horse cases pass. Then gate 2, the one roll.

**Where it stands** (2026-11-23 afternoon, the animal builder; the test-run rules of that day apply: a put only from a
recorded Link stand, every run in the ledger):
- Deer pass gate 1 (r7-Animals_Deer, judged, 58.3 fps or more): the six copies' stutter 1.01 to 1.10x (two were over
  1.5x in r4), gait alike 96.5 %, command the same in every frame, lag 80 ms. The run's FAIL is a Treant in game A only
  (coverage2's item).
- **The bytes** (the lead's ask after r7): game B sent a median 89 KB/s of animals against the 80 KB/s budget, 15 KB/s a
  fleeing deer; over it only with the six kept deer, which never drop, so the budget rule held. STATE_PACK was already
  on (86 KB/s against 335 in the old form) and no animal streams a pose. Of B's 101 KB in one second: deltas about
  60 KB (about 200 bytes each), keys about 22 KB (56 a second), MOUNT 15 KB; the 44-byte header of each send is in
  those. The cuts, animals only:
  - MOUNT of an animal no one rides at most every sixth frame (coop_mount.c coop_mount_owner);
  - an animal's state keys by time alone, every 250 ms, not also one in six states (coop_enemy_copy.c st_send);
  - with TOTK_COOP_DEBUG=1, the changed words of animal deltas by part of the state once a second ("an: delta words"),
    for a second pass that snaps the floats that move without need.
  - Left as they are: the 45 m every-frame tier (it ended the stutter), the wire's header and mask (a format change).
  - **Pass**: the deer place again, B's animals under 80 KB/s median, stutter at most 1.10x, lag 80 ms, gait alike at
    least 96.5 %, command the same 100 %.
- The ridden horse (research animals/ridden-horse-slot.md, quadruped-slot-reader.md):
  - The cause [seen, r7-Animals_Horse, 18 onsets]: the Quadruped component's own command driver, main+0x4be790, run in
    every actor calc with no AI in the chain, so on a copy too. Each onset showed its gear reset (Q+0x20..0x2c 0 0 6 5)
    and Q+0x220 changing, the copy's rider links ([[comps+0x88]+0x18]) 0 (its name was read wrongly there, see below).
    The animation-set switch (the other suspect) held still.
  - The fix (cdbb97837, the lead's word: by mechanism, not by case): on any quadruped's copy the driver runs only where
    an event is asked or in play (it plays the carried event) or where its own name is the owner's stated slot-0
    command, and returns at once elsewhere, as its own Q+0xac bit 3 test does. Its name (main+0x1974e50) [read]: "Move_"
    and its type (Normal, Escape, Attack, Ridden, EscapeEx, AttackEx, main+0x36359b8) while its gear is not 0, else the
    string [Q+0x38] points at (a pointer: the "en: slot empty" record read its bytes as a name until cdbb97837).
    Counted by reason once a second ("an: driver"); TOTK_COOP_AN_DRIVER=0 runs it always.
  - Why the wolves' and deer's copies kept their commands [read: section 3 of the reader; seen]: their owners' commands
    are the driver's own names or events, and gear_write copies the type and gear words and the event carry the events,
    so the copy's driver names the owner's command and plays nothing over it (command the same in every frame, deer r7
    and r8). Move_Ridden is the driver's own name too (type 3), so the ridden horse's copy failed elsewhere: at its
    onsets its gear words had been reset, which only the ridden branch's reset does, and with gear 0 its name is the
    string [Q+0x38] points at, not the owner's command. Which state first set the copy apart is not read; the test
    covers it whichever it was, and a ridden deer, bear or Lynel, or an eat or death clip a node plays, by the same test.
  - Run: a 100 s dry run first (its question: the test acted, and the horse copy's slot 0 held), then the full run.
- **The ninth deer run and tonight's batch** (2026-11-23, r9b-Animals_Deer on 0df19602d, judged FAIL at 58.2 fps):
  - Stutter 0.44 to 1.09x (pass); lag 90 ms on five deer (the bar 80, as r8); gait alike 86 % (the bar 95; 96.5 % in r7
    and r8). B 204 bytes a state while it runs the herd, against 266 in r7 and 238 in r8: the zeroing's cut.
  - **States per second did not rise** [seen, "an: sent", B's seconds over 100 states]: 316 (r7), 327 (r8), 312 (r9b) a
    second while B runs the herd, at 84, 78 and 64 KB/s. The medians over the whole run (47 in r8, 62 in r9b) follow
    how long B ran the herd, not its rate.
  - **The copies' delay did not grow** [seen, "en: motion" in A]: 61.7, 63.2, 62.5 ms in r7, r8, r9b. So the 90 ms the
    checker fits since r8 is not the delay a copy shows its owner at; where the other 10 ms come from is not read.
  - **The gait drop is StickX, not RequestGear** [seen, the "g" lines at check.py's fixed 70 ms]: StickX more than 0.05
    off in 24 % of copy frames in r9b, 17 % in r8; RequestGear alike in 99 % of both. Inferred: the same fault as the
    lag (a fleeing deer's StickX turns fast, and a copy later than the compared moment reads off).
  - **The driver test never acted** [seen: every count 0 in both games]: the deer copies' calcs were mostly held by
    the 0xc4 pause mask and their AS_update driven by clip_drive ("31 to 38 of them ours" a second), where the horse
    copy's ran free ("0 of them ours", r7-Animals_Horse). So the driver is not reached on a deer copy [inferred: the
    gating of the call at 0x421b34 under that mask is not read]. An early return 0 runs the driver; only the counted
    return 1 skips it, so the test cannot have skipped a deer's driver unseen. Off by default since 21f8c804f
    (TOTK_COOP_AN_DRIVER=1), and it now counts every call and each way out, for its next batch.
  - Tonight's batch: 21f8c804f, TOTK_COOP_MOUNTS on by default (=0 off), the driver test off.
- The ridden pair's owner flips (5 in 2 minutes): agreed with the moblin builder, written after the Gloom merge lands:
  a rider on a mount changes owner by distance only past HAND_GAIN_M + 10 m and 20 s after its last change, its mount
  offered with it in the same frame.
- The unridden horse: GameRomHorse01 made in game A only at 40 s, its copy made by the sync in B; the dry rerun
  (dry2-Animals_Horse_Wild) had it run by A and copied in B for 57 s, gait alike 98 %.

### A clinging enemy at a take-over: the cling, or nothing (2026-11-22, the parts-hang builder; the tester's Like Like and Horriblin plays)

TOTK_COOP_EN_TAKE_STATE took enemies off their walls and ceilings. The lead turned it off for the rest of that night's
play.

- **Seen.**
  - **The wall Like Like** (session 20261122-202207, `Enemy_LikeLike_Plane` 120d18e4f2db2ea3; A's lines 5026 to 5045):
    - A took it over from B's game. Its copy's controller was in move state 1 (the air's); B's was in 2 (Free).
    - The write changed the index alone, from 1 to 2.
    - The first calc turned the body from tilted (up axis 0.41) to upright and moved it 0.7 m out of the wall, the
      controller at vy 59.94. From the third frame it hung there upright at vy 0, for the rest of the record. B's copy
      followed it.
    - The control: B's own claim of it, released from the load hold with its own state 1 kept (nothing was stated to
      write), stayed on the wall within 0.02 m, its tilt kept, for 22 s.
  - **The Horriblin's second drop** (the tester's play at 20:15:20): a take-over with its owner in Free ("stated 82",
    A's line 10617). It came off its ceiling to stand upright 3.7 m below it, at the same place as its first drop.
  - **The Horriblin's first drop** was not this (its session's first claim, 20:12:58). A's own actor, released from the
    load hold after 12 frames, had nothing stated to write and was left in state 1. It came off on the first calc after
    the release, 4.06 m. The same drop is in the 2026-11-20 survey runs, before TAKE_STATE existed.
    - Inference: a hanging Horriblin holds Free natively. B's own Horriblin stated 2 at its hand-over, and A's own
      resting one stayed on its ceiling for 20 s. The hold stopped A's actor before its own set-up gave it its cling.
    - What gives a Horriblin its cling is not read: its utility root's OneShotCorrectPlacement and
      OneShotRegisterCreepMover, and its creep mover.
- **Read** (Ghidra):
  - **The game's state change.** OneShotPhysicsCctChangeMoveState (main+0x2553ef0) and the controller's own step
    (main+0x240440) change the state machine [K+0x40] the same way:
    - they keep the state left at +0x54;
    - they call the left state object's leave (its vtable +0x30) and clear its +0xc and its byte +0x10;
    - only then do they set the index at +0x50.
    - The step also marks a landing or a take-off at +0x58 and +0x59.
  - **The states:** 0 ground, 1 air, 2 Free. Free's wanted-state handler keeps Free (research G4-movement), so a
    controller in Free stays there with no gravity.
  - **The rotate type.** It is at R+0x34, where R = [[cct+0xe0] + 0x18 if [cct+0xd8] >= 4, else + 0] and cct =
    [[[comps+0x50]+0x20]+0x10]. The node OneShotPhysicsSetCharacterControllerUpdateRotateType (main+0x255d54c) writes it.
    - Its values are 0 AlignForwarDirUnitY (the body kept upright), 1 AlignForwarDirGivenY, 2 None, 3 Zero (the names
      at main+0x3927538).
    - Most enemies' default is 0 (research G4-movement).
  - **The move up direction** is read through K's vtable +0x50 (QueryPhysicsCctGetMoveUpDir) and set through +0x58
    (ExecutePhysicsCctSetMoveUpDir).
- **Cause** [inference: the step's rotation code is not read]. A copy's AI never runs, so its controller keeps its
  kind's defaults: the air's state and the upright rotate type. Free given alone kept the copy's upright rotate type.
  The first step turned the body upright against its wall, which pushed it out, and Free kept it floating.
- **The fix** (coop_enemy_act.c cct_write, coop_enemy_copy.c where the owner fills its state):
  1. The owner states its rotate type with its move state in EnState.cct: bits 2 and 3, with 0x40 for "stated".
     EnState does not grow.
  2. A take-over, and the act layer's copy before its action, give the controller the owner's rotate type first.
     Then they change the state the way the node does (`cct_state_set`), not as a bare index.
  3. An owner in Free with no rotate type stated (an older build) is not given its state at all: the cling, or
     nothing.
  4. The move up direction is not given. The owner's game logs it, once per change, for a controller in Free with a
     rotate type other than 0 ("en: cling:"). The new owner's game logs its own at a take-over into Free ("taken over
     into its owner's Free"). A run settles whether it must go too; it would take 4 bytes of MState's last 4.
  5. The Horriblin's first drop, the load hold's, is left for its own read (above).
- **Pass condition** (a pair at the Like Like cave and at the Horriblin cave; TOTK_COOP_EN_TAKE_STATE on, the frame
  record):
  - Each enemy is taken over at least twice while on its wall or ceiling (the Like Like after a swallow; a Horriblin by
    walking under it).
  - The new owner's enemy stays within 0.3 m of its place and 10 degrees of its tilt for 5 s, in both games.
  - No frame within 1 s of a take-over shows its controller above 5 m/s while its owner held still, and none of the
    first 3 frames after it does at all.
  - In those first 3 frames, the body's up axis stays within 0.05 of its old owner's last stated one (net-builder's
    condition).
  - The "taken over into its owner's Free" lines show the owner's rotate type given, and the move up direction against
    the drawn up axis.
  - Not judged below 58 fps.

### The swallow: the eaten player's stand-in in the copy's mouth (2026-11-22, the parts-hang builder; the tester's Like Like play)

- **Seen** (session 20261122-202207, mark 1):
  - B ran the Like Like and swallowed B's own Link. B's picture shows the mouth from in front, and no Link.
  - A's picture shows B's stand-in outside the copy's mouth.
  - The stand-in stood where B's Link's actor stood (A's audit `links` against B's `me.p`, within 0.05 m, 43760 to
    43764). So B does not draw its eaten Link at its actor's place.
  - Nothing synced a swallow:
    - the relation (coop_enemy_rel.c) keys only enemy children;
    - the audit's `ride` does not count the Like Like's seat;
    - the stand-in's only seat code is the Gloom hand's (coop_enemy_swarm.c), behind a test setting, for the hand's
      owner game.
- **Read** (Ghidra). The eaten Link's node is ExecutePlayerReactionEaten (vtable main+0x3798168). Its enter
  (main+0x23fdd58):
  - picks its eaten type from the player component's +0xb00 bits 15 to 17;
  - for types 0 and 1, hides the Link's model with main+0xbb0dd0(GMC, 0, 2). That sets bit 2 of the model
    controller's hidden byte GMC+0x9b (GMC = [comps+0x280], main+0x1b9ce0) and the model's update flag GMC+0xac bit 0
    when the byte goes from none to some.
  - So the eaten Link is not drawn: it is hidden, not drawn by the seat.
  - Not read: which eater gives which type, and the node's leave (no function defined at its vtable's later slots).
    The bit going back is inferred from the Link showing again after a spit-out.
- **The fix** (coop_players.c, NetState flags bit 14). The eaten player's game sends its Link's GMC+0x9b bit 2 every
  state. The other games set the same bit on its stand-in, by the same steps as main+0xbb0dd0, and clear it when it is
  cleared (`standin_eaten_hide`). Nothing is seated: the eaten Link is hidden in its own game, and the stand-in is
  hidden where it stands. The audit's `me` record gains `"eaten"`. The packet's layout and version are unchanged; an
  older build leaves the bit at 0.
  - Not read: whether anything else sets bit 2 of a Link's GMC+0x9b (a camera's fade, a cutscene). If something does,
    the stand-in hides then too. The pass condition's "hidden" lines outside a swallow would show it.
- **The Frox, the same** (the tester's play, 2026-11-22 about 21:07, the survey place Mogurudo; Enemy_Mogurudo_Junior
  26b7746911947d00, run by game 1 at its InhaleEatConnection, 46420.3).
  - Game 1's Link actor stood at (-2249.5, -472.3, 1961.9) through the eat, and game 2's stand-in of it was within
    0.2 m of that (the audits' `me.p` and `links`).
  - Game 1's picture (mark 5) is from inside the Frox's mouth with no Link drawn. Game 2's shows the stand-in on the
    copy's head.
  - So the Frox's eat hides the eaten Link as the Like Like's does, and the stand-in stood where the hidden Link's
    actor was. The same bit carries it: one fix for every eater whose eat hides its Link (the Like Like, the Frox, and
    by the lead's word the Molduga).
  - An eater whose eat leaves its Link drawn (the eaten reaction's type 2, which does not hide) is not covered. Which
    eater uses that type is not read.
- **Pass condition** (a pair at the Like Like cave and one at the Frox place; each player swallowed at least once, by
  an eater the other game runs and by one their own game runs):
  - From the swallow to the spit-out, the other game's "stand-in: slot N: hidden" and "shown again" lines bracket the
    eaten player's audit `"eaten":1` seconds, within 0.2 s at each end.
  - Pictures from both games during the swallow show neither the Link nor its stand-in.
  - The stand-in is shown and standing within 1 s of the spit-out.

### A held beam aimed as its owner's (2026-11-22, the parts-hang builder; the tester's King Gleeok fight)

- **Seen** (survey place Drake_Mix, Enemy_Drake_Mix f337052fe9b2958d, run by game 2; mark 12 at 21:47:42):
  - Game 2's picture shows the heads' beams going down at the Links. Game 1's, the copy's, shows them going straight
    up.
  - The copy shot each beam on time: each owner line "shoots c3eba457/0", "8e6b2aae/0", "35aa5f41/0" (one per head)
    has the copy's "the copy ... shoots" line beside it.
- **Read.**
  - A Gleeok's held beam (EnemyCommon.action.beamrangedattack, Drake.action.rangedattack) is prepared and shot as any
    Shooter shot, which the shot replay carries with the owner's velocity and target (coop_enemy_shot.c). While held,
    its graph moves the shot's aim every frame with ExecuteShooterUpdateTargetPos (research moves/Gleeok.md; R19 names
    it "not carried").
  - Its call, main+0x1bfa320(S, &name hash, index, &place) (Ghidra), finds the record of that name and index in the
    Shooter's table (S+0x20, 0x38 a slot, records of 0xf8). It writes the place to the record's +0xac and sets bit 0x40
    of its +0xd9.
  - A copy's graph does not run, so its record kept no aim of its owner's. Inference: the beam then points by its own
    default, up. The step that turns the record's aim into the beam's direction is not read.
  - The research census finds the node in three families: the Gleeok (Drake), the Gerudo boss (beamrangedattack) and
    the Electric Like Like (electricattack). The Hinox's eye shot, the constructs' beams and the Lizalfos' breath do not
    use it: their aim is the prepare's and the shoot's, which the replay carries. The checker below measures all of
    them.
- **The fix** (coop_enemy_shot.c, "A held shot's aim"):
  - The game that runs the enemy reads, at phase 0, each record of the enemy's own Shooter that is shot (state +0xdf 2)
    with bit 0x40 of +0xd9 set. It tells the record's aim (+0xac) to its copies at most once every three frames per
    record, and at once when it moved over 0.5 m since the last told.
    - It is read rather than hooked: a new entry hook changes coop_hooks.h, whose test every generated function folds,
      so the whole game rebuilds.
    - A Shooter held by the enemy's equipment is not read.
  - The copy's game keeps the newest aim per record and makes the same call on its own Shooter's record before each
    calc, for as long as the aims keep coming (half a second after the last).
- **Checker** (coop_check.c "j" events, tools/coop/check.py `shot-aim`):
  - Each game records every shot its enemies shoot, owner and copy alike: the projectile's place and its aim point (its
    shootable's +0x100) 1, 10, 30, 60 and 90 frames after the shoot.
  - check.py pairs the owner's and the copy's samples by enemy, record and frame. It reports a copy whose start is more
    than 1.5 m from the owner's, or whose direction to its aim point is more than 15 degrees off the owner's.
- **Beams on forever** (same fight, mark 13 at 21:49:28: both pictures show a beam held from a fallen head; the tester:
  "the beams seem to get stuck on forever"). The Gleeok changed owner about 23 times in ten minutes.
  - A held beam is a Shooter shot, not an effect: its projectile (Drake_Beam_*) lives while its record is shot. Its
    end is its action's own sleep of the shot (main+0x1bfa698 and its kin), which en_shs_hook tells to the copies.
  - At a change of owner, neither game's action reaches that end. The game that gives the enemy away stops its AI
    where it stood. The game that takes it over starts its brain's verb afresh (the scheduler's stop and start).
  - So a beam shot before the change, the old owner's own or the new owner's replayed one, is held by no action in
    either game and stays [inference: no per-shot record of the beams in this build's logs].
  - **Fixed, built, not run** (coop_enemy_shot.c `en_shot_end_held`, from the switch both ways in coop_enemy_copy.c):
    - At each change, in both games, each shot record of the enemy's own Shooter whose aim is held (state 2, +0xd9
      bit 0x40) is put to sleep with main+0x1bfa698(S, name hash, index).
    - In the new owner's game the call goes through en_shs_hook and reaches the copies too.
    - A shot in flight that no action aims (an arrow, a rock) is left to land.
    - Not pack-builder's effect recorder: the beam is a projectile actor, not an effect by key.
- **Pass condition** (a pair at the Drake_Mix place, King Gleeok beams from each game as owner, at 58 fps or more; and
  one each at a Hinox, a construct with a beam, and a fire Lizalfos):
  - A hand-over during a held beam (the flip test's turns, or walking): both games' "held shot ... put to sleep" lines
    at the change, and no beam drawn in either game's picture 2 s after it unless the new owner shoots a new one.
  - `shot-aim` reports nothing.
  - At least 10 beam samples are compared per owner.
  - Pictures from both games during a beam show it at the same Link.
### Where the parts-hang builder stands (2026-11-23, wind-down)

- **Done, run and passed:**
  - A boss's shots wait for their relation key (2e95df82, 537faa68). Coverage2's FATAL was game B's tornado, made
    by name with no Shooter record behind it (main+0x232153c, a read of 0x7c). In build/survey-bossshots the Gerudo
    boss's 12 tornados were keyed alike in both games, none were sent or made by name, and there was no FATAL.
  - In build/survey-bossshots2 the Rito boss's 21 SpreadBullet, 14 Tornado_Short, 4 Tornado and 3 Thorns were keyed
    the same way and none were made by name. Both runs were at 59.7 fps or more. Both places are still FAIL or NOT
    JUDGED on findings unrelated to the shots: Gerudo's drawn pose; at Rito a Link fell.
- **Built, not run or not judged:**
  - The element-touch pass with TOTK_COOP_EN_COND=1 (build/survey-cond) was NOT JUDGED: Chuchu ran at 52 fps,
    Keese at 57.3 to 57.9. Keese showed 0 arming mismatches; Chuchu showed 3, plus 12 fire touches from
    Zonau_Golem_Dark. It needs a rerun at 58 fps or more, and a control with COND off.
  - The swarm member deaths (476f5a5c, 54763fbe, coverage-builder's flock live count) were NOT JUDGED: the Links
    fell in build/survey-swarm2. That run saw 8 Keese_Cadaver deaths in both games with 0 dup, and only A's player
    killed.
  - The Stalnox thrown bones: 2e95df82 also stops sending its Rib, Chin and Arm_L by place, the likely cause of
    survey-parts' "two ribs in B". Not rerun.
- **Open:**
  - A freshly loaded clinging enemy is released from EM_HELD with a default controller and drops: Horriblins about
    4 m, the Like Like 1.7 to 2 m.
  - The Gleeok copy's beam does not follow R+0xac: shot-aim 23 of 58 off. The j sample's aim field is the start
    place.
  - The held-beam end at a hand-over (en_shot_end_held) is untested.
  - A dying swarm body is claimed by the other game's copy (09241638 lingered in B).
  - The Stalnox eye knock-out is untested.
  - Zora and Goron boss shots are uncovered: Zora has no survey place, and Goron's shots are not enemy names.
  - The net version needs a bump for the cct byte, flags bit 14, the mat byte, slp, ENM_AIM 81 and the flock's live
    count.
- **Next:** rerun the element pass and the swarm pass, judged at 58 fps or more. Then the cling load-hold drop. Then
  the Gleeok beam steering.
### The stand-in's glide stutter (2026-11-22, net-sim, the tester's play)

The tester: "watching the other player gliding, there's some stutter / rubber banding."
- **Seen** (`build\sessions\20261122-201214`, game 1 watching slot 0; research players/glide-stutter-2026-11-22):
  - The drawn mesh is where the stand-in is placed: "drawn root against placed" is 0.0 mm through the glide.
  - The placed position strays from a straight line by 38 to 114 mm a frame on average while its owner glides
    (about 12 m/s), up to 240 to 410 mm. Running: 10 to 60 mm, and the largest of a second was again and again
    120.3 to 120.9 mm, one frame's travel. Standing: 0 to 5 mm.
  - The top bone's per-frame steps show a steady 5.5 cm sink broken by bursts of short-then-long frames. The
    watcher's own frame stamps never repeat. Game 2 watching game 1 shows the same.
  - The owner's velocity as the stand-in used it read 0 in about every other second's sample, and once 13 m/s up
    while its owner sank at 3 m/s.
  - The 50 m jump at 45 to 52.6 s: the watching game was in a menu, its world paused. That one is by design.
- **Read** (`coop_players.c`, `frame_rate.c`, `coop_sess.c`):
  - A state's place was read in the input poll and stamped with `frame_step_world_us`. That clock is stepped in
    `frame_step_present`, from `nvnQueuePresentTexture`. The poll runs twice in some frames (`coop_standin_anim.c`,
    the clip rates).
  - The enemy sync met the same race with its frame stamp (`coop_sess.c`, "This game": stamps 34 ms then 0.6 ms
    apart, hundreds of times a run) and stamps once a frame at phase 0 instead.
  - The owner's velocity was taken from arrival times: two states taken in one poll came 0 s apart.
  - The offset `woff_us` went down at once to any earlier sample.
  - Which thread calls `GetNpadStates` was not read. The fix build logs the poll's, phase 0's and the presents'
    threads once.
- **The fix** (`TOTK_COOP_PUPPET_FRAME_CLOCK`, on by default; 0 is the old way):
  - Each game reads its Link's place and rotation at phase 0 with that frame's stamp and sends them with it
    (`NetState.frame_ns`, 8 more bytes: the net version is the lead's to bump at merge, in `coop_net.h` and
    `server/coop_relay.py`).
  - The stand-in is shown at its owner's T on those stamps (`coop_sess_clock`, now stepped once a frame whoever asks
    first, so the stand-in and its owner's enemies share one T). The owner's velocity is taken from the stamps. A
    state of the same frame as the one before takes its place in the history.
  - The world clock stays for a state without a stamp, and its offset now moves toward the smallest sample of the
    last two seconds by at most 0.5 ms a state.
  - Measured with `TOTK_COOP_DEBUG=1`:
    - the jerk line counts which way each placement went (at T between two states, past the newest, before the
      oldest, on the world clock) and carries its world time;
    - every 600 polls, a line gives how far the world clock moved between two polls (0, 1, 2+ steps) and how far
      apart the frame stamps sent were.
- **The test** (`tools\coop\glide_test.ps1`, judged by `tools\coop\glide_check.py`):
  - A's Link is put 60 m over the Chuchu_Ice place at its 34 s, opens the paraglider at 35.5 s and glides straight
    for 16 s. B stands 20 m off below and watches. Pictures of B every second from 36 to 52 s.
  - One pair, run twice back to back on one build: `-FrameClock off`, then on.
  - The judge on the record of the tester's play gives: mean 54.4 mm, max 410.6 mm, both games 60.1 fps.
- **Pass condition**:
  - Off: the stutter shows, a jerk mean of 20 mm or more from 1.5 s to 11 s after B shows the paraglider's copy.
  - On, over the same window:
    - jerk mean under 10 mm and max under 30 mm;
    - no placement on the world clock;
    - both games at 58 fps or more in the 10 s window inside the glide;
    - the pictures show the stand-in gliding, no FATAL.
  - The cause's check is read, not asked: the threads line and the world clock's 0- and 2-step moves between polls.
  - If the poll and the presents share a thread and the clock never moves 0 or 2 steps between polls, the cause is
    elsewhere (the arrival-time velocity, the offset) and the run says which of those the fix's counts point at.
- **Run (2026-11-23, build of df29c8f4 and after, slot 2, A put 200 m up):**
  - The cause, confirmed: in both games the input poll, phase 0 and the presents run on three threads. Between two
    polls the world clock moved 0 steps 300 times, 1 step 300 and 2+ up to 2 times in 600: the poll runs twice a frame,
    and a present lands between them now and then (0/1 splits of 273/326).
  - Off (build/glide-off3): jerk mean 84.8 mm, max 394.0 mm, every placement on the world clock. One of A's
    windows was at 57.5 fps, so the judge says NOT JUDGED; the stutter is plain.
  - On (build/glide-on3): **PASS**. Jerk mean 2.3 mm, max 18.2 mm, 2160 placements between two reports at T, 0 past
    the newest, 0 on the world clock, both games 59.9 fps, no FATAL. The stand-in's top bone sinks 5.4 to 6.1 cm
    every frame, with no short-then-long frame.
  - The first runs put A 60 m up; its glide met rising ground after 1.7 s, and its landing (146 mm, real motion)
    fell in the judged window.
  - Not shown: the pictures. B's camera faced the Chuchus attacking it, not A above, so no picture shows the
    stand-in gliding.
- **Not covered by this test**: level motion is measured, but a glide that turns is not; a link with loss or delay
  (`-Net`) is not run; a horse or a device ride is not run.

### A Link flung off the fort Talus at a take-over (2026-11-22, net-sim, the tester's play)

Game 1's Link climbed the fort Talus (the Golem_Fort place, Enemy_Golem_Fort_A c8344ccd6156d492) and was flung far
off. Research enemy/talus-fling-2026-11-22; the records were copied while the games ran.
- **Seen:**
  - The Talus changed hands six times in about two minutes, all by the distance rule.
  - Game 2 last held it back 13 s on the budget (3 offers in 65 s). It then offered it to game 1 at "10.4 m, this
    game's 23.3 m". Game 1's Link was on the collapsed Talus then, 8.4 m above its root, in LargeDamageLoop/End.
  - Game 1 took it over (epoch 6). The brain restarted verb 12 ("nothing to resume": the old owner's step -1). The
    first own states went from the stream's LargeDamageEnd 36.6 to Turn 1.0.
  - The Talus's root moved 0.03 m in the 6 frames after the take-over, its controller vy 0.
  - Game 2's view of game 1's Link:
    - in the second before the take-over: error 0.02 to 0.09 m, velocity at most 1.9 m/s (standing);
    - in the second after: velocity 85.0 31.6 -127.1 m/s (156 m/s, up and outward), error to 10 m.
  - Game 1's Link landed 84 m off.
  - The hits before (134686..136113) were arrows from 23 to 30 m: the Link was not on the copy then.
  - The copy's 10 m bone-0 flips (134621..135534) came while the Link was away; none came at the take-over.
- **Read:**
  - On a copy the deck is teleported to its bone each slot 50 with zero velocity (R57 3.3: the root put sets
    Ctl+0x188 bit 0). It carries nothing and throws nothing.
  - On the owner, every tracked body is driven by velocity, (next - curr) / dt (R57 0.3: main+0x25fd6c,
    main+0x40e490). That is clamped to the body's class limit or 5000 m/s [read]; the fort's class limit was not read.
  - At a take-over, curr is the copy's last teleported pose and next the new owner's own bone pose.
  - **The cause [inference]:** the first own frames drove the bodies under the Link by velocity across the difference
    between the stream's LargeDamageEnd pose and the new owner's own pose (its brain restarted at Turn). A difference of
    2.5 m in a frame is 150 m/s.
  - Which of the two made the difference, the tracking from the copy's pose or the animation cut, is not separated.
    No body velocity was logged.
  - Spec 4.6's mount rule is the precedent for the design: a game whose Link sits on an entry claims it and keeps it
    while ridden (`coop_mount_claim`, `coop_mount_keep`). Standing on or climbing an enemy's body has no such rule.
- **The design (the lead, 2026-11-22: built right after the glide test, before the Ice run and the off-cost check, as a
  throw at 156 m/s ends a play; (a) and (b) both, read first: R75, the climbed surface; R76, the warp at a take-over):**
  - (a) **The Link's game runs what its Link stands on or climbs.** Only that game has its Link's controller and the
    enemy's bodies in one physics world. A copy's bodies are teleported and carry no one.
    - The game whose Link is in contact with an enemy's body claims it 0.1 s after the contact begins
      (`TOTK_COOP_EN_TOUCH`, on; coop_enemy.c, "What this game's Link stands on or climbs").
      - Standing: the controller contact with the most upward normal, walked as R48 walks a rider's.
      - Climbing: the game's own test, read in R75 "Climbing now": bit 22 (Climb) of the Player's action-verb
        attributes, as the enemies' QueryIsTargetClimb reads it. It is set exactly for the verbs 69 DashUp,
        70 Climb and 71 ClimbLadder. Then the climb extension's link [K+0x1958] names the actor climbed, read
        for 69 and 70 only, since a ladder keeps the last wall's link.
      - A part's enemy is claimed for a part.
      - Not claimed when the owner states its own Link touches it (EnState.gb bit 1).
    - The owner keeps it from the distance and struck offers while its Link stays in contact, and for 1 s after.
  - (b) **A take-over under a Link throws no one** (`TOTK_COOP_EN_TAKE_WARP`, on; coop_enemy_copy.c "A take-over
    throws no one"). Research R76 [read]:
    - The call: the game's own warp mark, main+0x2962ee0(Ctl), at the entry of main+0x257310. Slot 50 calls that
      at main+0x245654, after the calc and before the model push.
    - It sets Ctl+0x188 bits 0 and 1 and the ragdoll's or the controller's warp mark, nothing else. Slot 50 then
      skips the velocity tracking, and main+0x269b88 teleports each tracked body to its bone's world matrix of this
      frame with zero velocity.
    - All 675 rigid-body units of the 306 Enemy packs have WarpMode 0 (AfterUpdateWorldMtx, the teleport). So the
      path serves every enemy with tracked bodies.
    - R57 3.3's route was wrong: the calc's own warp block (main+0x426c60) consumes a put's bits before slot 50.
    - Made on the new owner's first own frame, and on each frame of its first 2 s in which slot 0's clip changes
      (the brain restart's cut, the Talus's LargeDamageEnd to Turn).
    - That frame carries no rider, and a dynamic body in the sets is put in place at velocity 0 [read].
    - [guess: whether actor+0x5ad bit 1 skips main+0x257310 on a first own frame; each warp is logged]
  - (a) makes (b) the normal case: the Link's game takes the enemy over as its Link gets on.
- **Pass condition** (the Golem_Fort place, one pair on a GPU slot):
  - A's Link is put on the fort Talus's deck while B runs the Talus; B pauses twice, A twice.
  - With (a) on:
    - A claims the Talus within 0.5 s of its Link's first contact with it;
    - no distance or struck offer of it while A's Link is on it;
    - every take-over of it logs the frames after with this Link's velocity.
  - With (b) on: in the 30 frames after each take-over, this Link's speed stays under 10 m/s above the deck's own (the
    deck's from its body's velocity), and this Link stays within 3 m of its place on the deck.
  - Both games at 58+ fps; pictures each second; no FATAL.
  - (b) off, the same run, is the flip. It may not throw: a take-over during the Talus's wait has no animation cut, so
    the flip asks only for the logged body velocities, not for a throw.
  - From the review of daf0e272 (the lead's reviewer):
    - The claim counts from the start of an unbroken contact (a gap of one frame allowed), so a landing that
      jumps off at once claims nothing.
    - The warp watch is 2 s of time, not 120 frames.
    - No spike of this Link's velocity on a frame warped for a clip change: the "touch: frame N after the
      take-over" lines against the "tracked bodies teleported" lines. If one spikes, that warp must carry the
      rider or wait while a Link touches.
    - Each climb's end logs the cached verbs and the climb's link ("this Link's climb ends"). No claim names the
      link's enemy after an end.
  - The fort's boards and riders (the lead, from the play's check_report, build\sessions\20261122-205154): no
    "board 2962985f ... off its copy deck by more than 0.15 m" line in either game. The riders b62de4a5 and 15dc7108
    keep error p95 under 0.3 m and stutter under 1.5x in both games. No rider steps back over 0.5 m at a change of
    the fort's owner. These are asked as fixed, not as fewer, with every change of owner of the run counted
    beside them.
  - A climbing Link stays on through a take-over (the lead, 2026-11-22): put A's Link on the Talus's side, climbing,
    with a take-over during the climb; it is still climbing 1 s after, the climbed body's level speed under 40 m/s
    in every frame of it (the game ends a climb above that, R75).
- **Not covered:** a Talus that walks or throws while ridden; a Link climbing (not standing on) the copy; the other
  climbable enemies (a Hinox, a Lynel's back).

- **Runs (2026-11-23, slot 2, tools/coop/talus_test.ps1):**
  - build/talus-on (the first): A, in its own menu, took back by its Link's touch what its menu's stand had just
    offered, 31 times. Touch claims are now never made in a menu.
  - build/talus-on2: at every take-over under A's standing Link, A's Link stayed within 1.13 m of its place in its
    deck's frame, at speeds up to 104 m/s: the deck carried it (the warp on).
  - The lead's decision (i), 2026-11-23: the touching game keeps the enemy through its own menu, as a ridden mount;
    a load, a warp or its Link's death ends the touch at once. Each hold is logged with its length.
  - build/talus-on3 (warp on) and talus-off3 (warp off), with the menu hold and the review fixes:
    - the Talus part passes in both: one take-over, A's touch claim 0.1 s after the put; A kept it through both
      menus (1.8 s each) and never gave it up; A's Link within 0.32 m (on) and 0.50 m (off) of its place on the
      deck, at most 14.4 and 9.2 m/s; both games at 59.5 to 60 fps; no FATAL.
    - The flip did not throw: that take-over in the Talus's Wait had no animation cut, as PLAN expected. The warp
      is judged carried there, not shown needed.
    - FAIL, the riders and the boards: in B, the lookouts' copies had error p95 0.60 and 1.41 m (stutter 8 to 11x),
      and the boards were off the copy deck 0.62 to 0.65 m for 3 to 4 s (on); off, worse (15 s).
    - The riders are enemies of their own. B claimed them and offered one to A by distance (8.5 against 17.1 m),
      so the lookouts on A's walking Talus were run by B: copies of the deck carried B's riders. The touch and
      steady rules do not cover a rider on an enemy. Proposed: a rider goes with its platform's owner, as a part goes
      with its enemy (coop_enemy.c en_part_of), while it stands on it (the rider support, sup_on).
- **Runs with a rider going with its platform (cbc1408b; build/talus-on5, talus-on6):**
  - The lookouts went to A with the Talus ("it stands on an enemy this game runs") and were held through A's menus.
  - talus-on6, the Link on the deck throughout: A kept the Talus through both menus (1.8 s and 4.3 s for the 5 s
    menu) and never gave it up. B drew the Talus and both lookouts unmoved during each hold (0.00 m). A's Link stayed
    within 1.28 m of its deck place. No FATAL.
  - In the deck's frame the copies sit where their owner states them, to 0.01 m (B's "put on body 10" lines against
    A's "run here" lines). The world error that remains is the Talus copy's own pose:
    - check.py: "anim slot 0: A SleepForward_A B GetUp" for 14 s, "rot 26 degrees apart" for 6 s;
    - so the lookouts' copies were 1.6 m off at p50 (2.0 m p95) and the boards 2 s off the copy deck.
    - Not the rider rule: the Talus copy's clip in B did not follow its owner's after A's take-over. Not read yet.
  - talus-on5: A's Link stepped onto a lookout's head and off the Talus before A's second menu, so that menu offered
    the Talus by the rules. The lookout that stayed on had error p95 0.06 m. The judge now counts a give-up as a
    fault only while A's Link touches the Talus.
- **The lookouts' offset (read from build/talus-on6, no run; 2026-11-23):**
  - Not a T: rider_copy puts a rider at its owner's T[id], the platform's T when one game runs both; on9's lags of
    330 to 590 ms came while the two had different owners or while A's copy got no calc.
  - At matched stamps (90 ms), each lookout's copy stood a steady 1.0 to 1.9 m along the Talus's forward axis (+z in
    its root frame) from its owner, while the Talus's root matched (0.00 m), its yaw within 2 degrees, and the clips were
    the same. The lookouts stand about 6.7 m above their deck's origin, so a deck pitched about 13 degrees in the copy
    gives that. rider_say's place on the deck matched (0.01 m) but measures no turn.
  - The run (talus test, one slot): the rider line now gives body 10's up and forward axes in the Talus's root frame
    in both games. Expected if the deck's turn is the cause: the copy's up or forward axis off the owner's by 10 to 15
    degrees while the place matches. Then the cause is in how the copy's deck is turned (its model matrix against
    its actor's, R69 3 and TOTK_COOP_EN_POSE_MODELROOT, or the deck's bone), read before any fix.
- **talus-on10 (2026-11-23): the deck's turn, confirmed.**
  - The frame rate was 57.8 to 59.9 fps, with one of B's windows under 58, so the run is not judged as a pass. The
    axes do not depend on it.
  - The owner's fort body (body 10, RigidBody_Fort) turns against its root by 12 to 30 degrees of yaw and about 10
    of pitch. Every copy's stays within 2 degrees of its root.
  - Rotating each lookout's owner place by the owner's axes against the copy's predicts 0.65 to 3.9 m, the measured
    error (p50 1.0 to 1.8 m, p95 2.1 to 4.5 m). The body's place matches to 0.26 m.
  - There was no owner split: talus_check.py now compares the two by stamp. Its earlier 1 s and 2 to 4 s were
    whole hand-over seconds.
  - [read: data] The turn is the Fort's LookIK "Waist", which turns bone Spine_1 (record 2 here; 30 degrees left
    and right, 20 down, 10 up). RigidBody_Fort tracks bone Fort, on Spine_1.
  - look_put (coop_enemy_pose.c) writes the owner's Spine_1 turn after the copy's model phase. The copy draws its
    fort turned, but its tracked bodies take their pose where that write never reaches them.
  - Research: totkCoop-research enemy/talus-deck-turn-2026-11-23.md.
  - Next, a read: where a bone-tracking kinematic body takes its pose (body+0x98), against main+0x289620 and
    main+0x24cc30. Then the owner's look goes into the pose before the phase's own flush, so every tracked body
    follows; or the tracking runs again after look_put.
  - Expected in the run after the fix: the copy's body 10 up and forward within 2 degrees of the owner's, and the
    lookouts' error p95 under 0.3 m.
  - Built (TOTK_COOP_EN_LOOK_PREPUSH, on): coop_enemy_pose.c look_write puts the owner's look rotations into the
    copy's records at the entry of the phase's own push (en_pose_push, x30 main+0x245968), as a streamed pose goes in;
    the bone-tracking bodies after that push (R69) take them. After the phase, with a push of its own, only when the
    phase made none. The pose line's "looks put on copies (N at the phase's own push)" counts both: nearly all should
    be at the push.
  - talus-on11 (36 to 43 fps: another session's pair ran in the other slot, so the run is not judged): the looks went
    in at the push (B: 6011 of 6291), and the copy's fort body still stayed on its root's axes (to 0.02), the owner's
    turning 12 to 27 degrees; the lookouts p95 2.1 and 4.4 m.
    - [read: lifted main+0x245030, R76 1 and 2] On a shown copy the bone trackers are skipped (Ctl+0x188 bit 0,
      set by put's ForceSetMatrix every frame). Its bodies go through the warp main+0x269b88 -> main+0x2a61c4
      instead, which sets a keyframed WarpMode 0 body to its bone's world matrix from the push.
    - The look write did not mark the model changed (model+0x240 bit 0), which the push needs to rebuild the finals
      (coop_enemy_bones_put marks it for a streamed pose). It does now. The next run's look line gives the mark as
      found and the warp bits at the push.
    - Expected: the copy's fort body turns with its owner's, within 2 degrees. If it still does not, the warp's
      target for this body is the next thing to read: main+0x469ba0, and the unit's mode.
  - talus-on12 (35 to 47 fps, other sessions' pairs in both slots: not judged): **the deck turns.**
    - The look line: the model was marked changed already at the push, and the warp bits were 0, so on this copy
      the bone trackers ran from the push's finals.
    - While A ran the Talus and it was not attacking (1442 to 1457 in the logs' seconds): the copy's fort body
      within 0 to 2 degrees of its owner's. The error its turn predicts is 0.01 to 0.14 m, and the lookouts' error
      per second p50 0.1 to 0.3 m.
    - Left 1 (1458 to 1464): the Talus struck A's Link off its deck. The copy's deck turned about 1 s behind its
      owner's: the owner's turn at one second showed at the next. The lookouts were 1.1 to 4.7 m off, which is all
      of the p95 (3.1 and 4.6 m). Not read yet. The copy's state delay was 70 to 86 ms then, so it is not the
      copy's T. [guess: the attack's clips on the copy, whose nodes never pair on the Talus ("nodes 0 paired, 60
      with none or another length", controller weights off by 1.00 in its motion lines)]
    - Left 2 (1464 on): after B took the Talus back, A's copies of the lookouts kept a steady 0.25 to 0.45 m.
      - Read, no run: it is the deck's turn again, on A's side. B's fort body turned about 14 degrees against its
        root, and A's copy's stayed under 2 (its rider lines, 1465 to 1482).
      - It is not the copy's lag: A's copy delay was 74 to 76 ms, against the judge's 90 ms.
      - A put looks on its copies, 650 of every 670 at the push, but its counters are for all copies together.
      - Whether the Talus copy was among them is not known. The motion line now gives each copy's own count of
        looks put at the push, after the phase, or not fresh (built after the Gleeok run).
    - Before A's put (1416 to 1429), A's far copies were 6 m off without a calc, as the judge expects.
    - Left 1 read (no run). B's pose lines: in 1453 to 1463 the looks put at the phase's own push fell from all to
      about 60 %. 414 of 633 puts were at the push, then 405 of 630; the rest were after the phase.
      - So in those frames the phase made no push of its own, and the tracked bodies kept the finals of an
        earlier push.
      - [read: lifted main+0x245030, L_7000245928] The gate before the push at 0x245964:
        - when model+0x240 bit 0 is set, it pushes if any unit's byte +0x1e has bit 4;
        - when that bit is clear, it pushes only for a unit that also has +0x12 bit 8 [guess: a unit marked
          changed].
      - Nothing in the phase clears bit 0 before the gate. The phase sets it where it writes the model's matrix
        (L_7000245b34).
      - So a copy whose own clip changed nothing that frame skipped the push.
      - The fix: when its owner's looks are fresh, mark the copy's model changed before its phase, so the push, the
        looks at it and the trackers after it always run.
      - Expected: B's looks put at the push equal all its looks put on the Talus, and the copy's deck within 2
        degrees of its owner's through the attack too.
  - talus-on13 (2026-11-23): void. run_pair.ps1's first fall guard counted B's Link lifted by the waking Talus as a
    fall: put 3.5 m from its root, B's Link was raised 8 m and set down 16 m off within 5 s. The guard now measures from
    where a put leaves a Link (main a37ce8c2b).
  - The test's B now stands 19.9 m south of the sleeping Talus, on open ground where a Link stood still in
    build/survey/Golem_Fort's A record (check.jsonl world 112 to 115 s, -108.54 140.29 782.08).
  - The next run is the Talus's last before it goes back to the tester (talus-on14). Its pass, as written above:
    - the lookouts' error p95 under 0.3 m after A's put, and no owner split;
    - the copy's fort body within 2 degrees of its owner's, the attack included;
    - every look put on the Talus copy at the phase's own push (its motion line's count);
    - A's Link carried on the deck through both take-overs;
    - both games at 58 fps or more.
  - **talus-on15 (2026-11-23): judged, FAIL** (59.5 and 59.9 fps at the least, no guard; logged judged).
    - The lookouts were 2.04 and 4.63 m off at p95 (p50 1.24 and 2.11 m), with step-backs of 1.34 and 4.22 m at
      changes of owner. A's Link was carried on the deck through both take-overs (0.34 m at most).
    - The copy's fort deck turned in neither game: the owner's 14 to 34 degrees, every copy's under 3.
    - Yet the Talus copy's motion line has its owner's looks put at its phase's own push in nearly every frame:
      60 to 61 a second in B, and in A once it settled.
    - In talus-on12 the same path turned the copy's deck while the Talus was not attacking. What is new since:
      3bfbe5a4 (the model marked changed before the phase) and the merge of main, whose copy and pose changes are
      about animals.
    - Read so far (lifted main+0x245030 and main+0x24cc30):
      - the push builds the finals only for a model marked changed (model+0x240 bit 0) and clears the mark at its
        end;
      - the phase's call to main+0x34526c (at 0x246690) and the push at 0x245964 are on separate paths: neither
        reaches the other (R69-data/cfg.py), and only the push at 0x245964 reaches the bone trackers.
      - So why 3bfbe5a4 would stop the turn is not shown. [guess: 3bfbe5a4, as the one runtime change of
        net-sim's own between the two runs]
    - The Talus is the tester's again: on11 and on12 void (fps), on13 and on14 void (the guards), on15 judged FAIL.
    - Next, a read before any run: which path the copy's phase takes, and whether the trackers run in it.
  - **The read (2026-11-23): the fort body is not tracked on a copy, because nothing touches it.**
    - [read: lifted main+0x29ac838, L_70029ac91c to L_70029ac970; main+0x29ad5a4, L_70029ad640 to L_70029ad6a4]
      Both rigid-body trackers skip a body whose unit's flags (u16 +0) have bit 5 set while the body's +0x11c is 0.
      [guess: bit 5 is IsSkipTrackingWhenNoHit, +0x11c the body's contacts]
    - RigidBody_Fort carries IsSkipTrackingWhenNoHit (R48 1).
      - In the owner's game the lookouts stand on it, so it is tracked.
      - On a copy the lookouts are put, not standing.
      - In talus-on12 B's Link stood on or against the Talus, and the copy's deck turned. The attack lag was B being
        knocked off.
      - In talus-on15 B stood 20 m away, so nothing touched the copy's deck.
      - So 3bfbe5a4 is not the cause; it stays.
    - The fix (TOTK_COOP_EN_TRACK_COPY, on): inside a shown copy's model phase (marked by en_pose_phase,
      coop_enemy_pose.c), both trackers are hooked (en_track_hook). For their run, each body of theirs whose unit has
      bit 5 and whose +0x11c is 0 gets bit 0 of +0x11c set, then cleared after, both by compare-and-swap, so a
      contact the physics writes meanwhile is kept. A copy shows its owner's pose, so its bodies go where its bones
      are, touched or not.
    - The body's field is changed, not the unit's bit: the units come from the resource's parameters (R76 3) and
      may be shared by every actor of a kind, whose trackers run on other threads (the lead's review).
    - The run after it (talus-on16, the last before the tester): the pass as above.
      - The copy's fort body within 2 degrees of its owner's at rest and in the attacks, in both games.
      - The lookouts' error p95 under 0.3 m after A's put.
      - The tracker line's count of runs with the bits cleared above 0.
      - Both games at 58 fps or more.
  - **talus-on16 (2026-11-23): judged, FAIL; the Talus is the tester's again.**
    - 58.5 and 59.2 fps at the least, no guard. The lookouts were 2.02 and 2.60 m off at p95.
    - The menu hold (1.8 s, B's three held 0.00 m), the touch take-over, the carry on the deck (0.09 m), no owner
      split and no step-back over 1 m all held.
    - The copy's fort deck still kept its root's turn: the owner's 14 to 28 degrees, the copy's under 2.
    - The tracker fix never engaged: "0 copy tracker runs with untouched bodies let track" in both games' pose
      lines, so no copy's body was marked.
    - Not known which of these:
      - the trackers were not called in the copy's phase (Ctl+0x188 bit 0 and the warp path instead);
      - the entity set's layout read is wrong;
      - the hook was not reached for copies.
    - A further point against the bone being turned at all on the copy: the calc's own warp (main+0x269b88 at
      main+0x427390, R76) teleports a keyframed WarpMode 0 body to its bone's target with no skip test, and the
      copy's deck did not turn either.
      - So whether bone Fort is under Spine_1 in the skeleton is the next read, and whether a written Spine_1
        record reaches Fort's final at all.
      - [guess, not read: that Fort is Spine_1's child]
    - The lesson: a fix's own count goes in a 60 s dry run before the judged one.
  - **The read for which of the three (2026-11-23, the tester: "Read, trial, then one run").**
    - Not the build: main_0026.o, which holds main+0x29ac838, was rebuilt at 15:18:40, after coop_hooks.h took the
      two addresses at 15:13:24.
    - Not the warp path, as far as read:
      - R70 and R76 say the copy's calc runs its own warps (main+0x269b88 and main+0x267504, from main+0x427390 and
        main+0x4273a4), which clear Ctl+0x188's put bits before the phase;
      - the phase's look line read the bits as 0 at its push.
    - So either the hook ran outside a marked copy phase, or it met no body with the skip flag and +0x11c at 0.
      - The tracker's other skip tests come before +0x11c: [body+0x140]+8 & 0x3f equal to 0x10, and +0x68 bit 11.
        Either stops a body before the touch test, and this fix does not answer them.
    - The trial (talus-dry1, 75 s, the talus test's A and B, nothing judged but this). It gives:
      - the hook's counts every 5 s: calls, calls in a copy's phase, bodies, with the skip flag, marked, stopped by
        the 0x10 kind, by +0x68 bit 11;
      - once, the fort Talus copy's bodies with their unit flags, +0x11c, kind and bit 11.
    - Its question: is the hook's count of copy tracker runs with a body marked above 0, and does the copy's deck
      turn follow its owner's (within 2 degrees)? Yes: the one full run. No: the counts name which test stops it,
      and that is fixed before anything else runs.
  - **talus-dry1 (2026-11-23, 75 s, judged): no.** The two trackers were never called in a copy's phase.
    - B: 0 calls in 11 windows, while it ran the sleeping Talus and then held a copy.
    - A: 0 while it held a copy; 596 in the window after it took the Talus over (its own, about 2 a frame).
    - So the copy's phase does not run the trackers at all, and the contact mark had nothing to work on.
    - Read: the phase skips both trackers while Ctl+0x188 bit 0 is set (L_700024a19c), and its warp main+0x269b88
      places the bodies instead (main+0x2a61c4 by the unit's WarpMode and the body's motion type, R76 2).
      - A shown copy's put sets that bit every frame (ForceSetMatrix).
      - The deck kept on its root's turn, which fits the warp carrying a body by the main body's move (qB qA^-1
        pose), not to its bone. [guess: which branch the fort body takes, not read]
    - Next, before any build: read main+0x2a61c4 against the fort body's motion type and WarpMode. The next trial
      gives Ctl+0x188 at the tracker gate in a copy's phase, and the fort body's +0x68 bits 6 and 7 and its unit's
      +0x10.
  - **Read: the warp's per-body place (main+0x2a61c4).** The lead's hold, 2026-11-23: reading only on the Talus
    until the tester answers; no build or run.
    - [read: lifted, L_70002a6224, L_70002a6638 to L_70002a666c, L_70002a658c, L_70002a66cc, L_70002a6850] By its
      unit (x2) and its body (x0):
      - WarpMode (+0x10) 2: nothing.
      - A body pending a motion type (+0x60's request with +0xd4 bit 2): that one; pending dynamic (+0x80 2) goes as
        dynamic.
      - Dynamic (+0x68 bits 6 and 7 both clear): placed by the main body's move, qB qA^-1 times its pose. That
        carries it with the root and does not move it to its bone.
      - Keyframed or static with WarpMode 1, and a unit bound to no bone with target kind 7: the same move-carried
        place.
      - Keyframed with WarpMode 0: the bone's target, main+0x469ba0, then SetTransform. With +0x68 bit 23 set, the
        branch at L_70002a6930 instead [not read].
      - Static with WarpMode 0: main+0xa14d78, then the bone's target.
    - So the copy's deck kept its root's turn because the fort body took a move-carried branch or bit 23's.
      RigidBody_Fort's unit is WarpMode 0, by R76's census (all 675 enemy units), so the likely cause is that the
      copy's fort body is dynamic (or pending dynamic), or has bit 23 set. [guess: which, not read]
    - The fix, by what the trial reads:
      - dynamic or pending dynamic: in the copy's phase, give the fort body (each tracked body of a shown copy whose
        unit is WarpMode 0) the keyframed branch's sequence: the target from main+0x469ba0, SetTransform
        main+0x25a450 and main+0x40e490, as the owner's tracking reaches it;
      - or find what makes the copy's tracked bodies dynamic and leave them keyframed;
      - bit 23: read L_70002a6930 first.
    - The trial (after the tester's answer, 60 s, nothing else judged). In a copy's phase at the warp, logged once a
      second for the fort body:
      - Ctl+0x188 & 3;
      - its +0x68 bits 6, 7 and 23;
      - its pending request (+0x60, +0xd4 bit 2, +0x80);
      - its unit's +0x10 and +0x14 and its bone indices (+4, +6).
    - Its question: which branch of main+0x2a61c4 the copy's fort body takes. The fix's own trial then asks whether
      the copy's deck turns with its owner's within 2 degrees, before the one full run.
  - **Parked for hand play (the tester, 2026-11-23): no more scripted Talus runs.** The fix goes into the next
    playtest build, and the tester climbs the Fort Talus there.
    - Read, the gap closed:
      - +0x68 bit 23 only adds a warning on the way (L_70002a6930 calls the body's first virtual and main+0x408590,
        then rejoins the keyframed WarpMode 0 path). It does not change the place; ruled out.
      - The keyframed WarpMode 0 sequence (L_70002a66f0 to L_70002a6778): main+0x469ba0(out, unit, qB, model, Ctl)
        with out holding the body's pose, then SetTransform main+0x25a450(body, out), then main+0x40e490(body, zero,
        zero, 0) with the zero vector at [main+0x395dab0].
      - qB is main+0x2922e4(out, matrix) of the warp record's second matrix (main+0x269b88).
    - The fix (TOTK_COOP_EN_BONE_BODY, on; coop_enemy_pose.c bone_bodies, after a shown copy's model phase): each
      tracked body that is
      - bound to a bone (unit +4 or +6 not 0xffff), with WarpMode 0,
      - and that the warp carries with the root (dynamic or pending dynamic: neither keyframed nor static),
      gets the keyframed branch's own sequence, qB taken from the main body's pose. Not for a copy shown in a
      ragdoll pose; keyframed and static bodies stay the game's.
    - What the hand play's log answers (both games' totk.log):
      - every 5 s: "coop: en: bonebody: bone-bound WarpMode 0 bodies of shown copies seen N; of them carried by the
        warp and given their bone's target M, put there M";
      - once a second for the fort Talus's copy, each body: +0x68 keyframed, static and bit 23, pending dynamic,
        WarpMode, bones, whether it was put at its bone here, and its angle from its bone's target before.
      - So the first question (which branch) is the keyframed and static bits of the fort body's line. The second
        (does the fix put the deck) is its angle before against the next second's line, and the deck's look in the
        pictures.
    - Watch for, in the play: the lookouts standing on the copy's fort deck (not floating beside it) while the other
      player's Talus turns to face someone, in both windows.
    - From the lead's review of 77816a86:
      - bone_bodies acts on the Talus kinds alone (Enemy_Golem*), its kind read once per cell.
      - The take-over warp is skipped while this game's Link stands on or climbs the enemy, as it carries no rider.
        Whether actor+0x5ad bit 1 skips main+0x257310 on a first own frame is unread.
      - The old owner's clips apply only on a first own calc within 0.5 s of the change of owner.
      - Every early return in handover clears the steady margin's start.
  - Also expected to go, with the same cause [guess]: the board off its copy deck and the 1.47 m step-back at a
    change of owner.
- **The climbed surface (R75) [read unless marked]:**
  - A climbing Link does not take its wall from the controller's contact list.
  - The climb is the controller extension `CharacterExternalPlayerClimb` (K: the entry of `[Ctl+0x10]`'s extension
    array whose vptr is main+0x36cebd8). It probes on its own and keeps the climbed actor as an ActorLink at
    `[K+0x1958]`, set each climb update from that frame's hit body (main+0x1f4705c) and not cleared when the climb ends.
  - So the claim reads that link only while the Link is climbing. The gate `[P+0x18] == [K+0x40]` (the controller on
    the climb body) is [guess]; the first run logs it beside the link.
  - The game ends a climb whose body moves over 40 m/s level: a take-over spike tears a climbing Link off too.

### A fight's owner held steady (2026-11-22, net-sim; the lead, from the tester's King Gleeok fight)

The King Gleeok (Drake_Mix f337052fe9b2958d, the Depths F-1) changed owner 9 times by game 1's log in its first part,
about 23 by the lead's count over ten minutes. Each take-over restarted its AI (the survey builder's ENM_MODE carries
that); the tester saw it "getting stuck in one pose multiple times".
- **Read (the two games' logs):**
  - Nearly every change is the struck rule: a blow of the other player's, sent whole, then an offer to the striker 3 s
    after the take-over, wherever it stands within 80 m. This game's Link is past HAND_FAR_M (15 m) all the time
    around a boss that flies 30 to 90 m off.
  - The offer to the farther Link (game 2, "its Link is 35.9 m from it, this game's 29.1 m") is that rule: player 1's
    blow 25 came 1 s after game 2's take-over, and the offer 3.3 s after it. Likewise "35.3 m, this game's 28.5 m".
  - The others are game 1's stands ("this game's world stands", menus in the fight), each taken back by game 1's next
    blow about 1 s after its world runs again. And two distance offers inside 3 m (44.4 against 41.7 m, 41.7 against
    40.2 m), past the 6 m gain only because the numbers were read at different moments [guess].
  - The budget (3 offers to one game in 65 s) is counted per game, so two games passing it back and forth spend two
    budgets: up to 6 changes a minute.
- **The rule (built with the Talus claim, after the glide test):**
  - A fight's owner: an enemy that this game's player struck, or that targeted this game's Link, in the last 10 s is
    in this game's fight. While it is, neither the distance rule nor the struck rule offers it, whatever the distances.
    The struck rule stays for an owner out of the fight (an archer from afar, edd71000's case).
  - Hysteresis: the distance rule asks the other Link nearer by the greater of HAND_GAIN_M and a third of this game's
    distance, for 2 s running.
  - A hold: after any change of owner, no distance or struck offer for 20 s; after a stand's the game that stood waits
    out the same 20 s. An owner whose player left the place (past HAND_M, the other's Link within HAND_FAR_M) is not
    held. TOTK_COOP_EN_STEADY=0: the rules as before (the flip).
  - No offer while it attacks: not while an attack of it is armed (its node or animation arms, coop_enemy_arm.c) or a
    shot of its is prepared and not yet released, nor for 1 s after. [guess: where the Gleeok's breath aim shows; read
    before building]
  - The stands stay as they are, since a game in a menu runs nothing. After a stand's take-over, the game that stood
    gets it back only by its world standing again or by the rules above, not by its first blow.
- **Pass condition** (the Drake_Mix place, one pair, 5 minutes of both Links striking, two pauses each):
  - at most 4 changes beyond the four pauses' own;
  - none while an attack is armed or a shot prepared (each offer line says the arm and shot state);
  - none to a farther Link while the owner's player is in the fight;
  - every Link blow on it reaches its owner, the ones landed across an offer or a claim too: each game's blows sent
    against the owner's blows taken, by number (the hit lines' "blow N sent whole" and "is its blow N's, added to its
    hits"), none missing and its life down by their sum (the tester, 2026-11-22: "I can't even damage it now", while
    the logged hits all landed, 12000 to 10609);
  - an eye hit stuns it in both games: the owner's stun (its reaction to the eye) and the copy showing it within the
    copy's lag;
  - both games at 58+ fps, pictures each 5 s, no FATAL.
- **gleeok-on3 (2026-11-23, both slots, 59.2+ fps, judged): the owner rules PASS.**
  - 5 changes of owner: the 4 stands' own and 1 beyond (the first run had 9). That one was an offer by A's blow,
    with no attack armed and no shot prepared.
  - Not exercised: about 9 arrows hit early (12000 to 11860 life), then none. Only 1 blow crossed an owner change,
    and it reached its owner; there was no eye stun.
  - The tester's decision: these two items are judged by hand in the next hand play; the arrow and stun scripting
    is dropped.
  - Watch for: after the Gleeok changes owner, every hit still takes its life down in both games' health bars, and
    an arrow to an eye stuns it in both windows at once.

### The Frox's inhale stuck forever, and its swallow (#4, the tester's play of 2026-11-22)

The read: the shared notes' frox-read-2026-11-23.md.
- **The inhale.** B ran the Frox when its first inhale began, and A took it over mid-inhale (46409.9, 46410.5).
  - A copy's AI stops by its runner entries being turned away (R1 9), so no running node leaves. A held emit's leave
    is its effect's stop (main+0x24902e0 is main+0x6e34e8(node+0x20, -1), read).
  - So B's own inhale effect stayed on [guess: that the inhale's look is a node's held effect, not read].
  - The fix (coop_enemy_fx.c, TOTK_COOP_EN_FX_SWITCH_STOP, on): the owner notes each held emit's node at its enter
    and drops it at its leave. Phase 0 makes the node's own leave call for each still noted, once its enemy is no
    longer this game's (the same actor).
  - Logged: "coop: en: fx: ... no longer this game's: the held effect its own node ... started is stopped by that
    node's leave (N so far)".
  - Watch for: the Frox's inhale wind stops in both windows when the other player takes it over mid-inhale.
  - The game's own graph stop, against the narrow leave (read: R52 1.2 to 1.4; for parts-builder's beams):
    - main+0xafb76c(BSA), R52 layer 2, leaves every running brain instance (main+0x465eb4, root switch
      main+0x565f74), stops the scheduler, and leaves the five action slots' graphs.
    - Its caller update_B (main+0x4bfbf0) starts the AI again while BSA+0x24 bit 0 is set. On a copy that may
      rerun the graph's enters, emits included [guess: whether a copy's BSA tick reaches that start, not read].
    - So the narrow leave of each noted node is used, not the full stop.
- **The swallow (net-builder's; for the batch after moblin-builder's RIDE_SEAT is in main, the lead, 2026-11-23).**
  - The eaten Link sits in the enemy's Ridable seat, which nothing states. The stand-in is drawn at the player's actor
    place, outside the copy's lagging mouth. In B the stand-in of A's eaten Link jerked 43 to 77 mm a frame
    (frox-read 1).
  - Which enemies eat through a seat [read: every Enemy pack's RidableParam, 306 packs]:
    - "Predation": the Like Likes (11 packs; bone Attach, no offset, GetOffFromBone Head);
    - "PredationMogurudo": the Frox, Junior, Middle and Senior (bone Link_Root, offset 4 m on x, turned 180 on x).
    - The other Ridables are rides, not swallows: the Lynels, Enemy_Dragon_Light_002, Enemy_Kohga_Golem.
    - The Molduga (Enemy_Sandworm) has none. The Gloom hand holds by its own, coop_enemy_swarm.c's.
    - The Mucktorok: moblin-builder is reading it; the census found no Predation seat on any other pack.
  - The design, on coop_mount's rider statement and moblin-builder's coop_mount_seat:
    - the eaten player's game states "seated in enemy X (its id), seat 0, type Predation";
    - the other game seats that player's stand-in in its copy of X's seat 0, placed by the seat's saddle bone and
      offset on the copy each frame, as RIDE_SEAT seats a Lynel's rider;
    - the stand-in is let go at the spit-out, when the statement ends;
    - while seated, the stand-in's own place from its player's state is not used.
  - Read before building:
    - how the game shows its own eaten Link in the seat: drawn at the saddle, or hidden as the Like Like's mouth
      covers it (the eaten node ExecutePlayerReactionEaten);
    - coop_mount_seat, from moblin-builder (2026-11-23):
      - it works by bone, not by seat index: the owner (seat_rel) reads the rider's ModelBind ([comps+0x18] +0x38 unit,
        +0x3a bone) and states the unit, bone, offset and turn in that bone's frame (MOUNT 70: sunit, sbone, roff, rq);
      - the copy's game returns the copy's bone matrix times that, every frame, for the stand-in's place, body matrix
        and velocity (coop_players.c);
      - RIDE_SEAT is on in moblin-builder's tip f5c397aa.
    - So the first read: whether an eaten Link takes its eater's seat through the seat claim main+0x502e60 (hooked),
      making the eater a mount entry with seats[], and its ModelBind carries the seat bone. If both, the swallow comes
      from RIDE_SEAT once coop_mount takes the Predation kinds; if not, what binds the eaten Link instead.
  - Logged per seat taken and let go, with the stand-in's distance from the copy's saddle, for the hand play.
  - Watch for: the swallowed Link shows inside the Frox's or Like Like's mouth in the other window, not beside it.

### Where net-sim stands (2026-11-23, at the wind-down)

- **Done:**
  - The stand-in's glide stutter passed (jerk mean 2.3 mm, max 18.2 mm).
  - A Link on the fort Talus's deck is carried through take-overs (0.00 to 1.28 m in the deck's frame). The rule
    for this: the touch claim, the menu hold, riders going with their root platform, and the take-over starting
    from the old owner's clips.
  - The lookouts' error is read to its cause, the deck's turn (talus-on10, above): the Fort's LookIK on Spine_1
    reaches the copy's drawing but not its tracked fort body.
  - talus_check.py judges the lookouts from A's put on, and an owner split by stamp.
- **Built, not run:**
  - The steady rule for fights (TOTK_COOP_EN_STEADY), with the Gleeok test: bow shots aimed by
    TOTK_COOP_TEST_AIM, run by tools\coop\gleeok_test.ps1 -BothSlots. It waits for the lead's word that the tester
    is not gaming.
- **Open:**
  - The lookouts, 2.1 to 4.5 m off at p95.
  - The boards off the copy deck, and the 1.47 m step-back at a change of owner, probably the same cause.
  - The shockwave redraw on a reused pool actor, not shown either way: the question goes in the next run with the
    stand-in swinging the Master Sword, with pictures.
- **Next, in order:**
  1. The read of where a bone-tracking body takes its pose (body+0x98) against main+0x289620 and main+0x24cc30,
     through the lifted C, as R56 did (Ghidra has no function there).
  2. The fix, preferably the owner's look put into the pose before the phase's own flush. The Hinox and Like Like
     look tests run again with it.
  3. The talus test, judged by the pass written above.
  4. The Ice place run (PLAN 6.3 item 8).
  5. The off-cost check (the nohook build remade at this base).
  6. The Gleeok -BothSlots run, when told.
### A clinging enemy at its first claim (2026-11-23, the parts-hang builder)

- **Seen.** A Horriblin claimed by the game that loaded it ("nobody had it") was held (EM_HELD, the claim's hold of at
  most 0.4 s) and dropped about 4 m to stand upright under its ceiling at the release, with nothing of an owner's
  written (the tester's play, 20:12:58; the 2026-11-20 survey runs, before TAKE_STATE). In build/survey-cling3 the
  Horriblins dropped about 4 m and the wall Like Like 1.7 to 2 m the same way.
- **Read** (coop_enemy_copy.c, en_copy_precalc). While an enemy is off (new, held or a copy) its main body is made
  static (main+0xae4300, type 0). At its release it was made dynamic (type 2) always. Its own type before it was
  made static was never kept.
- **Cause** [guess: a clinging enemy's own body type on its wall or ceiling is not read; that it is not dynamic is
  the guess]. The release turned a clinging body dynamic, and it fell from its hold.
- **Fix** (built after the queued runs end): the type is read (body_type) when the body is made static and given
  back at the release; "its body back to its own motion type" is logged when that is not dynamic.
- **Pass** (a pair at the Horablin cave and the LikeLike place, both games at 58 fps or more): after the session's
  first claim of each clinging enemy, it stays within 0.3 m of its hang place, its up axis kept, for 10 s in both
  games' frame records (cling_judge.py), and the release logs its own type. If the log says nothing (its type was
  dynamic after all), the guess is wrong: then what the hold turns away of its AI's first ticks (its utility root's
  OneShotCorrectPlacement and OneShotRegisterCreepMover) is read next, and that run counts as judged (FAIL).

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

### The Like Like copies' held clips at the wolf place (2026-11-23, pose-pack, the lead's question)

animal-builder's wolf run 5 (its worktree's `build/survey-animals-w5`, 59.9 and 59.8 fps) failed both Like Like copies
in A: their clips held or jumped in 94 and 95 % of their frame steps, their owners' (in B) in 1 %.
- **A real hold, not a misread idle loop** [read from the frame rows]. The copy's clock (the frame entry's tenth value)
  stood at one value on 2531 of 2544 one-frame steps. The owner's clock moved 0.5 a frame on 2028 of them, its idle
  running on.
- **The cause is one step before part 7** [read from A's clip lines]. For 112 of 114 seconds, A's clip line for each
  copy has "AS_update runs 0 … of 0 calc entries", with actor+0x3fc 0x20002 and LOD +0xb6 0x48. The game does not
  enter the copy's calc at all. Part 7 (coop_enemy_copy.c clip_drive) acts at the calc's entry, so it never runs.
  B's owners have 60 calc entries a second with actor+0x3fc 0.
- **Why only here** [seen]. At the survey's own LikeLike place, the copies held 0.0 to 0.6 % (parts-hang's
  survey-cling runs). At the wolf place, the Like Likes sit on a shelf about 25 m below the Links (y 384 against 409
  to 413). So the copy's game parks a copy it judges far or out of sight, by its own Link, which the owner's game does
  not do to an enemy it runs. That is the same kind of fact as gate C's [inference].
- **Not read:** who calls the calc, and which test skips it for a copy (actor+0x3fc bit 1 together with bit 17, or the
  LOD byte). The fix belongs there: drive a copy's clip in a frame its calc was not entered, as part 7 does for the
  reduced body. The question for its run, written now: at the wolf place, each copy's clip held or jumped within 5
  points of its owner's, with its clip lines' AS_update runs near 60 a second.
- **Run 6 (`build/survey-animals-w6`, animal-builder's 421f5cad) has the same cause** [read]. Its one held anim
  difference is "Enemy_LikeLike_Plane pe90df0990f971964: 44 s from 63207: slot 2: A - B WeakOff". The copy in A has
  nothing in slot 2 while its owner plays WeakOff, so the copy is missing the owner's clip, not holding one its owner
  left. For those 45 seconds, A's clip lines for that copy show the same parked calc as run 5: 0 calc entries,
  actor+0x3fc 0x20002, LOD 0x48. A copy whose calc is never entered takes none of its owner's slot plays either. The
  same fix covers both.

### A copy's looping clip sawed back past its loop (2026-11-23, animal-builder's case, the lead's hand-over)

Record `build/survey-animals-r4-Animals_Wolves_Night`: the copy of Animal_Wolf_A pe88f16bcb74d7809 in A, run by B.
Its clip held or jumped 8 % within 40 m, the owner's 0 %. Every bad step is in Wait, a looping clip. The copy's slot-0
clock stepped -180.27 (its controller wrapped at the loop), then +181.91 (path 2, CT_WRITE), the catch-up writing its
owner's 180.9 back. The owner's clock runs on past the loop length and never wraps. [Read in coop_enemy_copy.c
slots_apply:] the clock error `e = wantc - (local + 0.5 * rate)` and the write it decides are not taken modulo the clip's
length; only the nodes' error is (`node_wrap`, and `err` beside it). So every wrap of the copy's clock against an
unwrapped owner's comes back as a write across the clip. Any enemy copy on a long looping idle is open to it.
- **Not read:** why the copy's controller wraps when its owner's does not (one controller kept against a cross-fade
  to a new one, or the copy's clock alone passing a length test), and where the slot's loop length is read for the
  clock.
- **The fix to make** (after reading that): for a looping slot, take the clock error modulo its length, as the nodes'
  error is, and never write a looping clock back across its loop. **The question for its run, written now:** at the
  Night wolf place, the copy's clip held or jumped within 5 points of its owner's, with no CT_WRITE of more than half
  a loop at a wrap.

### pose-pack: where it stands (2026-11-23, wind-down)

Branch `claude/pose-pack-5d2baf`, main merged in at 44066ee7. None of its code commits are on main.
- **Done (measured):** the effects recorder's first run (build/survey-fx). The copies made 17 to 43 % of their
  owners' effects by name. Its Chuchu pair ran at 47 fps and is not judged.
- **Built, not run:**
  - 3928720f boss bar (slot 6 target).
  - 7d9eddfa dying pick and pose run-on.
  - 805fe37e effect users' readiness lines.
  - a17e5bac ragdoll ease.
  - 8423afe2 and cf6a49b8 travel file.
  - 272d9416 effects recorder hook.
  - ade6e9d9 a near copy's LOD held.
  - 6b35fb36 and 5559130 the Deaths judge.
  - 44c9f921 and the "pj"/"me" measure (Mucktorok).
  - d198efa4 0-bone refusal text.
- **Open, read, not fixed:**
  - The effects fix: a copy's ELink user does not follow its owner's AS[0] action changes. The pass condition is
    95 % by name at the Chuchu, Lizalfos and Molduga places.
  - The Like Like copies' calc never entered (wolf runs 5 and 6).
  - A looping clip's clock written back across its loop (slots_apply).
  - Constructs' death poses (the measure run).
  - The Mucktorok runs, including a lone game for the circling.
  - Key-table list 2, after take-mode lands on main.
- **Next:** read and fix the effects user's action input, then the calc skip and the loop wrap. After that, the
  measure runs in the queue's order (Chuchu rerun at 58 fps or more, travel two-move, ragdoll ease, Talus, clip hold,
  boss bar, construct deaths, Mucktorok), one pair at a time.
- **Read further, 2026-11-23: not a loop wrap** [read from the record's frame rows].
  - **The four "wraps" are restarts.** The copy's clock went to exactly 0.0 for one frame at 180.3, 360.0, 259.9 and
    120.4: no one loop length. Its owner's clock ran on smoothly through each, and the next frame's write put the copy
    back at its owner's. A loop wrapping by its length would land near 0.3, not at 0.0. So the copy's clip was
    started again in its game by something unread, and taking the error modulo the length (written above as the fix)
    would not stop it.
  - **Most of the 8 % is something else.** Only 27 of the copy's 143 bad steps fall within 0.6 s after a restart. The
    rest are runs of held frames: A's clip lines show the copy held by the 0xc4 pause mask (gate C), with "AS_update
    runs 30 (30 of them ours) … of 60 calc entries". Part 7 (coop_enemy_copy.c clip_drive) filled only half the
    frames the game left without an update, and the slot's catch-up then wrote it forward (paths 4, 4, 2).
  - **Open:** why clip_drive fills one frame in two under gate C (the "of 60 calc entries, 30 reading it" lines), and
    what starts the copy's clip again. Both are in the shared copy path and come after the effects measure.

### The copies' foot steps: the controller's air state (2026-11-23, pose-pack)

The effects measure (build/survey-fx2, fc7763bb; void at 50 to 55 fps and logged so in the ledger) still placed the
foot source by its callers, which a frame rate does not change [seen, not judged]. Every FootStep came from
main+0x32a5e8 and every Footprint from main+0x340520, both inside the foot component's update main+0x3291a0, and
copies made none.
- **The cause** [read in Ghidra, seen in the foot lines]. On every copy the foot line read +0x9c growing (65 s) and
  +0xa8 at 0.000; on owners +0xa8 ran on (26 to 62 s). +0xa8 is the component's clock, advanced only at the update's
  end. +0x9c counts time while the character controller's current state is the air's: its type is 1, the
  state machine [K+0x40] of coop_enemy_act.c en_act_cct_read. In that state a parameter's +0xc1 makes the update
  return before any step. A copy's controller stays in the air state between action asks, because its body is
  static and its place written; cct_write gives it its owner's state only at an ask and at a take-over.
- **Fixed** (coop_enemy_act.c en_act_cct_phase, called from coop_spawn.c at the entry of the component phase
  main+0x194fd7c): a copy whose owner stated its move state is given that state index before its components run,
  as cct_write gives it. `TOTK_COOP_EN_TEST_SKIP=F`: not given.
- **Pass condition**, written before the run. One pair at the Lizalfos place, at 45 fps or more (rule 8):
  - the copies' FootStep and Footprint found against their owners' (check.py "effects made") at 95 % or more;
  - (rule 8: a yes-or-no run, at a 45 fps floor; the copies' motion is listed, and judged only if both games ran at 58 or more)
  - the "controller in move state … at its component phase" lines present.
  Then a second run with `F`: their FootStep and Footprint back at 0, so the difference is this write's. Not covered:
  the action triggers' effects (Horn_Attack_Ice) and the tail, which are the next sources.

### Next: the copies' action-trigger effects (2026-11-23, pose-pack, written while the foot fix builds)

Horn_Attack_Ice (AS[0] on HornAttackSharp_*), the Molduga's Dive, Body, Appear and JumpAttack: copies made none.
- **Read** [Ghidra]. The XLink component's setup (main+0xa5aef0, the component at [comps+0x68]+…, its actor at +0x70)
  builds one table of named slots: Act, ActSub, ActSp*, the Shootable, Liftable and Equipment states, AS[0] to AS[16]
  (from the AS at [[comps+0x40]+0x18]+0x18, up to 17), Skl[*], Mat[*] and RagdollReaction. Each is an entry {name,
  index, value string} in the list at component+0x48 (count +0x40), the value starting as "". The AI's action holder
  is given the component as its listener for good (holder+0x58 = component+0x10). The AS gets one only for the setup
  call (AS+0x80 set, then cleared). So what writes AS[0]'s value each frame is not yet read.
- **The question, for a logged measure (no run of its own: it rides on the foot fix's run, in the same build: the foot line gains each user's slots, "mask m n c: k:a/f", a slot's a 1 when it holds one of the user's actions, f its frame):** each enemy's
  AS[0] entry value against its AS slot 0's command, owner and copy, once in 2 s. If a copy's value stays "" or
  stale while its command changes, the push is in the owner's play path (the AI node's play), not in the AS, and the
  copy's play (coop_enemy_copy.c slots_apply, FN_PLAY) needs it. If the value is right on the copy, the trigger pass
  itself is skipped on a copy, which the emit callers of an owner's Horn_Attack_Ice name.
- **Pass condition for its fix:** at the Lizalfos place, the Ice's copies' Horn_Attack_Ice found at 95 % of their
  owners' (check.py "effects made"); at the Sandworm place, Dive, Body, Appear and JumpAttack likewise.
- **Read further, 2026-11-23: probably covered by ade6e9d9 (built, not run)** [inferred from the code; the wolf
  runs were made on animal-builder's branch, which lacks it]. The calc the clip lines count is the actor calc
  (main+0x41bb20, coop_enemy_copy.c's calc-entry hook). In B, owners near the other player's stand-in are held by
  the LOD hold (LOD+0x90) and enter it 60 times a second. ade6e9d9 holds a copy the same way within CLIP_NEAR_M
  (40 m, level distance) of its game's own Link. The Like Likes stood about 25 m from the Links, so they would be
  held. The wolf place is only on animal-builder's branch (its survey family Animals_Wolves), so its run waits for
  ade6e9d9 on main, or comes from animal-builder. **Pass condition:** at the wolf place, the Like Like copies' clip
  lines show 55 or more calc entries a second; their clips held or jumped within 5 points of their owners' share; and
  no slot-2 difference (WeakOff) held over 1 s.
- **The held frames under gate C: written, not built** (2026-11-23). coop_enemy_copy.c clip_drive acted only on
  entries whose mask read set. A copy's entry with no mask read, within CLIP_MASK_GAP_NS (0.1 s) of a masked one in
  a hold, is now driven as the masked entries are. The "missed" test still leaves any frame the game updated to the
  game. `TOTK_COOP_EN_TEST_SKIP=G`: as before. **Pass condition** (the Night wolf place, animal-builder's family): the
  wolf copies' clip lines show 55 or more AS_update runs a second under gate C, and their clips held or jumped within
  5 points of their owners' share. The restarts to 0.0 are a separate question, left open.
- **Its run, judged FAIL** (build/survey-foot1, 2b79ad38 plus main's guards; one pair at the Lizalfos place,
  59.9 and 59.9 fps, a fight in both games). Copies made 0 of their owners' 514 FootStep and 0 of 238 Footprint.
  No "controller in move state … at its component phase" line came, so the write never ran: every copy's move-state
  index already equalled its owner's. Yet the foot lines read as before: on copies +0x9c grew (0.5, then 61 s) with
  +0xa8 at 0; on owners +0xa8 ran on (60.5, 120.5). So the copies' current state is the air's while its index is
  their owners'. Either the state objects behind one index differ between the games, or the foot test reads more
  than the index says [not read].
- **The measure, question written before its build:** the foot line gains the controller's state index, the type
  (+8) of each of its three state objects, the machine's +0x58 byte and the controller's +0x189, owner and copy; and
  a count of copies' component phases reached (en_act_cct_phase), to prove the hook runs. One pair at the Lizalfos
  place, 45 fps floor (yes or no: which field differs).
- **The measure's run** (build/survey-foot2, c273bf29; one pair at the Lizalfos place, 58.3 and 58.5 fps, a fight)
  [read from the foot lines]. The state objects are typed alike in every enemy: 0 ground, 1 air, 2 a third. Owners
  stood at index 0 in 146 of 169 lines. Copies stood at 1, the air, in 143 of 169; a copy's foot clock ran only
  while it stood at 0. So the cause is the one placed above: a copy's controller is in the air state. The write
  never ran because en_act_cct_phase was never reached for a copy: "copies' component phases so far 0" through the
  run. The hook at the component phase's entry is not reached for an enemy copy, for a reason not read (it is
  reached for co-op Links: coop_players_phase).
- **Changed, not yet run:** the write is also asked at the copy's calc entry (coop_enemy_copy.c, beside
  clip_drive), and the foot line counts the component phase's hook entries for any actor. **Pass condition**
  (unchanged; 45 fps floor): copies' FootStep and Footprint found at 95 % of their owners'; and copies at index 0
  in about the share their owners are.

### Queued after the effects fix: the key-state trim (the lead's yes, 2026-11-23)

Some EnState tails keep their last values past what is stated: lkq/lkb past lkn, brv while brn is -1, nd past ndn,
pk past pkn, and the unstated akv/bkv/bbv entries. A delta pays nothing for them, but every key state sends them in
full [read: the unset-bytes audit, which found no other stray memory in what is sent]. The fix: zero them when
unstated, if the key's encoding (coop_enemy_copy.c st_encode) packs zero words; otherwise send only up to each count.
**Measure:** the key states' bytes per enemy at the survey's Boss Bokoblin camp, before and after.
- **Run 3, judged FAIL** (build/survey-foot3, f04fe35c merged with main at db537378; 59.7 and 59.7 fps, a fight in
  both games). The write at the calc ran (16,731 asks; copies on the ground state, index 0, in 152 of 181 foot lines
  against their owners' 142 of 181). The copies' foot clock now ran in 129 of 181 lines (owners' 171). Yet copies
  made 0 of their owners' 399 FootStep and 0 of 128 Footprint. So the air state was one gate, and another stops the
  step. The component-phase hook counted 0 entries for any actor: main+0x194fd7c is reached without FN_ENTER's hook
  [inferred: the phase's callers reach its body some other way; not read]. The write at the calc stands; the
  component-phase call is dead code and goes.
- **The other gate, as read so far** [Ghidra, main+0x3291a0]. A step comes from the component's own read of the AS
  node's event track: event types 0x12 and 0x13 (per foot) whose time falls in a window taken from the node's
  current frame (+0xfc of the node record at the AS's +0x20, index from the component's parameter +0xb0) and a
  floor of 0.25 or a constant. Then +0xb9 (this AS being the list's second) decides whether the edge counts. Which
  of these differs on a copy is not read. Next: read the window's two ends exactly; if they come from fields the
  copy's clip path writes or skips (slots_apply's clock writes, the nodes), give the copy those, else carry the
  owner's FootStep and Footprint by key with the contact's place.
- **The window's measure, question written before its build:** the foot line gains, for the AS's slots 0 to 2
  (AS = [[[comps+0x40]+0x18]+0x18], its slot objects [[AS+0x20] + 0x48 k]): the slot's frame (+0xfc), its byte +200
  (bit 4 makes the component skip the window test), whether it holds an event set (+0x60), and that set's counts
  (+0xa0 and +0x20, the foot loop's bounds). One pair at the Lizalfos place, 45 fps floor (yes or no: which input
  differs between owner and copy).
- **Run 4, the window's measure** (build/survey-foot4, f6eebd56; 59.8 and 59.8 fps): the AS slots' event sets and
  flags read the same on owner and copy (two slots; slot 0's event count 0 to 5 alike; +200 = 0x08). So the event
  track is not the difference. Two corrections [the advisor's reading, checked]: the foot component is run from
  the actor job phase main+0x2f9910 (its FootStep's from2, main+0x2fac1c, lies in it), not from main+0x194fd7c,
  whose hook never fires and whose call is removed; and the step itself is a foot record's edge (records [F+0x30],
  count F+0x28: bit 1 of +0x70 the foot down, changed when the frame's computed down bit differs), the down bits
  coming from the foot-height path (each foot's place written to +0x98..+0xa0, NaN first) or the event path.
- **The feet's measure, question written before its build:** the foot line gives each foot record's flags, last
  change and place. On a copy: places NaN (the height path not run), or placed but never changing down (its height
  test fails), or changing as the owner's (then the emit's own conditions are next). 45 fps floor.
- **Run 5, the feet's measure** (build/survey-foot5, 392b0b1e; 58.7 and 58.6 fps) [read from the foot lines]. Both
  owner and copy take the event path: their feet's places stay NaN, so the foot-height path does not run. A step
  needs the time since that foot's last change, |F+0xa8 − record +0x74|, to pass the parameter's +0xb8. On every
  copy the component clock +0xa8 stood still: 78.48 through the whole run for the Middle in A. Its feet's last
  changes stood with it, while +0x9c, the air time, grew. The controller's index read flipped between 0 and 1: the
  calc's write is undone before the actor job phase main+0x2f9910, which runs the foot component, and there the
  air state returns before the clock moves.
- **Changed:** the write is also made at the entry of main+0x2f9910 (coop_spawn.c), for the job's actor
  ([x0+0x20], as f_70002f9910 loads it) and for x0, whichever is a copy. The count of the job phase's hook entries
  shows the hook runs. Rule 10's dry run (60 s, its only question: it acted, and the copies' foot clock moved and
  they made FootStep), then the full run against the pass condition above.
