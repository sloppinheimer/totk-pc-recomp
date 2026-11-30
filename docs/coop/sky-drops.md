# Sky drops: the blocks that fall from the sky

Started 2026-11-28 (net-builder), from the tester's hand play build/sessions/20261128-025952. PLAN.md points here.

## The miss

On the surface near the Links, in the rain, game 2 showed a big mossy block coming down beside the ruins while game 1
showed nothing there (mark 1, session time about 62623.5, 11:55 in-game). Five seconds later game 1 showed only the dust
of its own block's landing, while game 2's block was still in the air (mark 2, about 62628.5). Neither game's census had
a make for it.

## What the block is, and what drops it [read]

- The block is `Obj_SkyFallenBox_A_01`, `_A_02` or `_A_03`: mossy Zonai cubes, with the texture
  `Rock_SkyFallenBoxCorner_A`, the sounds `Obj_SkyFallenBox_FallingWind` and `_FallEnd`, and a `JunkBoxParam`
  (DistanceToGround 30). Their 101 map placements are all high up, at y 479 to 729; none is on the ground at the play
  spot.
- A scene manager drops them: `JunkBoxMgr`, made by main+0xcd9a34 in the scene manager table (main+0xc1d9b0). Its
  object is 0x470 bytes and its vtable is at main+0x36d74c8.
- `Game/JunkBoxMgrParam/Base` sets where a drop goes:
  - which block: A_01 40 %, A_02 30 %, A_03 30 %;
  - SpawnDistance 150 from the Link, DistanceRandomRange 30, SpawnDirAngleRange 45;
  - SpawnHeight 600;
  - a ground test (BankCheck*).
- `Game/JunkBoxMgrFallModeParam` sets how often: Often 45 s and at most 4 blocks, Sometimes 80 s and 3, Rarely 240 s
  and 1, or None.
- Its update, main+0xd58560, counts a timer at mgr+0x40 down:
  - The helper main+0x21ad30 steps it. That it counts down is inferred; its body is not read through.
  - Once the timer is at most 1.2e-7, the branch L_7000d588e0 runs. It resets the timer to 30, and it is the only way
    to the pick and the create.
  - The pick, main+0xd595b4, makes one draw of the game's random number (main+0xc8b920) against the table and writes
    the name into the holder at mgr+0x3b8.
  - The create is the request main+0x599670, called from main+0xd59350:
    - x1 is the holder (its name pointer at +0);
    - x2 is the create argument (the place at +0; flags +0x90 = 1, place only);
    - x3 is the slot's handle cell.
  - The manager polls that handle with main+0x2ae4ca0, where status 3 means made and a null handle reads 0.
- So each game dropped its own blocks, on its own clock, around its own Link. That is the miss.

The Black Moblin that caught and threw at the same moment (its Moriblin_Catch and Moriblin_Throw events, 62618.8 to
62626.5) threw a Bokoblin_Junior, which the lift sync logged. It is not the block.

## What changes (coop_enemy_fx.c, "The sky drops"; `TOTK_COOP_SKY_SYNC`, on by default, `0` off)

This follows the one roll ([one-roll.md](one-roll.md)): one game drops, and the others get its block.

1. **The hold.** At the update's entry, while a lower-id player's Link stands within 400 m (xz) and 150 m (y) of this
   game's Link, this game's timer is kept at 1 s or more. Three conditions apply: that Link's game runs
   (`coop_sess_peer` RUNS), its heartbeat says it drops for the others (`COOP_CTR_HB_SKY`), and its drops land within
   about 180 m of its Link. The timer is the manager's own gate, and nothing of its slots is touched. A drop armed before
   the hold began is held too: in state 0 its wait (mgr+0x34) is kept at 1 s or more; in state 1 or 2 it is sent back
   through the update's own fall-back, the pick again and state 0 (state 1 by clearing +0x45c, state 2 by setting its
   tries +0x1c to their count +0x20), and nothing is made. The lower game is waited for only while its heartbeat is under a
   second old and says neither loading nor paused. Out of that reach,
   each game drops its own. **The guard:** if no other game's block has come here by the mirror in 36000 held manager
   updates (600 s at 60 a second; the manager updates about once a frame, and a menu or load stops it, so they never
   count), this game drops its own again until one comes, so a failed announce or copy, or the other game's fall mode
   None (which the hold cannot see), never leaves it with no blocks (`coop: sky: no other game's block came here ...`).
2. **The announce.** At the create, the block's name and place are noted the way an auto-placed item is
   (`coop_enemy_loot_note_auto`, with the slot's handle cell). The note is bound to the actor by its pool record when
   the game marks the actor created. The object mirror then sends the block as this game's made object, within 800 m
   (3D) of a Link (`coop_players.c` SKY_SEND_M; drops use 100 m). The other game makes it there and drives it to its
   owner's pose as it falls and lands.
3. **The census.** A sky block is noted within 260 m (xz) of a Link (CENSUS_SKY_M). The usual 150 m missed the tester's
   block, which is made 120 to 180 m out. Each noted block gets an "sk" line while it moves (every 6 frames, when it has
   moved 0.05 m or more since its last line) and one when it comes to rest, with its +0x10 ("g") (`coop_check.c
   sky_track`). A rest counts only once the block has fallen 20 m below its first line: one still for a moment after its
   make, up in the sky, is not a landing.
4. **The judge.** `check.py sky_judged` pairs each block that came to rest in one game with a block of its name in the
   other game. The pairing is one to one, with the rest places within 4 m and the rest times within 2 s. A block with
   none is a FAIL, judged only while the other game's record ran. Blocks are told apart by address and +0x10, so one made
   again at a freed address is another block.

Count lines: `coop: sky: this game drops ...` (drops, noted, forced tries, updates held, holds), and
`coop: sky: this game's sky drop is held ...`.

**Test hook.** `TOTK_COOP_TEST_SKYDROP=<s>`: from the save's world second s on (the clock `TOTK_COOP_TEST_TRAVEL` reads),
the timer is set to 0, again every 3 s, until the manager makes a block (at most 20 tries). A forced try is held like the game's own
expiry.

## Not covered

- What each game dropped before the Links came within 400 m of each other stays in both games, with both announced.
- A block whose owner's Link walks away leaves the copy where the object mirror last drove it.
- A block that a Recall or Ultrahand of the other player moves goes by the object mirror's own rules (a moved object of
  another game's), not read here.
- With three or more players, the highest id can be held for one lower game while another lower one drops, and then
  wait out the guard (36000 held updates) with no blocks of its own; play is two players (the lead's review, case C).
- Beyond 400 m apart, each game rolls its own drops, so the two players together see up to twice the single-player
  rate of blocks. The 400 m is my margin, not a game value.

## Test

Written question: with both Links at the tester's place, does one sky block fall in both games, at one place and time?

The run: tools are in the branch's notes. Both Links are put at -598 128.6 476 and 2.5 m beside it. Both games force
their timer from world second 30, 18 s after the travel.

- Passes when check.py prints "sky drops" with every block landed in both games, no "sky drop:" FAIL line, B's held
  lines above 0, and A's "drops ... noted".
- The control (`TOTK_COOP_SKY_SYNC=0`, the old behaviour) must fail: each game drops its own, so a "sky drop:" FAIL
  line.
- Results so far (2026-11-28, build/sky-drop1 to sky-drop5 in the branch's worktree, one pair each, silent):
  - **The hold works.** In every run game B (player 2) held its drop at every update ("this game's sky drop is held:
    player 1's Link is 0 m off", over 200 holds a run), and B made no block.
  - **No block was dropped**, so the announce, the mirror's copy and the landing judge are not shown yet. Game A's
    forced tries set the timer to 0 (from 15 to 18 s left) and it stayed 0 at every later try, never reset to 30. So
    the expiry ran each update and something between it and the create refused. The gate bytes were +0x45d 1, +0x45e
    0, +0x461 0, so the update passed its first gate and took the timer path. Not the cause, by these runs: the Link
    standing (sky-drop4 walked A's Link), and clear weather (sky-drop5 rained, weather 3). The game's clock stood
    still in the test save (`tod` constant in audit.jsonl); whether that matters is not read.
  - **Read since** (the lifted f_7000d58560 and main+0x1fafedc..0x1fb0378): the expiry only arms a drop. State 0 waits
    mgr+0x34 (game time), state 1 needs mgr+0x45f clear (written from the player by main+0x7216f0), and state 2 makes the
    block once five place tests agree (an area query, the place, a cast 500 m up, the ground there, the bank test).
    After a test travel the game clock stood (state 0's wait held at 2086 s) and +0x45f was 1, which refuses
    (build/sky-drop6). At the save's start place, with the wait forced, the machine reached state 2 and every place
    test round failed (build/sky-drop7). The test hook now forces the wait and clears +0x45f in the forcing game; its
    run at the tester's place (sky-drop8) was stopped before it ended.
  - **Every check that can refuse a drop** (read in the lifted f_7000d58560 and main+0x1fafedc..0x1fb0378), in order:
    1. The update's entry: mgr+0x50 and its +0x150 non-null; a layer-bit test against hash 0x786f777e (main+0xd585a4 to
       0xd585fc) that returns when the bit is set; mgr+0x45d must be non-zero (0 returns; it was 1 in every run).
    2. The main timer mgr+0x40, stepped by main+0x21ad30 in game time (it froze with the clock): the drop is armed only
       when it is at most 1.2e-7 (L_d588e0, which resets it to 30, picks the name and sets mgr+0x18 = 0).
    3. The area loop: an entry of mgr+0x120 (count +0x118) passing main+0x1b0614, and the place mgr+0x464 not NaN.
    4. State 0: mgr+0x34 (game time) must reach 1.2e-7, then +0x45c = 1 and state 1.
    5. State 1 (from main+0xd59024): +0x45c and +0x460 non-zero, main+0x1fafe7c false, **mgr+0x45f zero** (1 sends it back
       to a pick); +0x45f is written every frame from a player component by main+0x7216f0.
    6. State 2, up to +0x20 (10) tries: main+0x1fafedc (an area query on mgr+0x28: answers 1 and 3 refuse), main+0x1faff80
       (the place: NaN refuses), main+0x1fb01d4 (a cast 500 m up: a hit refuses), main+0x1fb02dc (a ground query at the
       place: false refuses), main+0x1fb0378 (the bank test: a slope over the parameter refuses).
  - **Why the forced drops failed:** in every test with a travel (sky-drop1 to 6, sky-sync1) the game's world stood about a
    second after the Link landed and stayed so: "this Link is paused (... clock still ...)" and "this game's world
    stands" in the log, the audit's tod constant, both timers frozen. The tester's play had the same travel and stood only
    for its load. With both timers forced to 0 and +0x45f cleared (sky-sync1), mgr+0x40 was never reset to 30 and the
    state never left 0: the update does not reach its timer section while the world stands (check 1 or the update not
    called; which is not read). What makes a scripted Link's world stand there is not read (a modal screen after the
    landing is a guess). Without a travel (sky-drop7, the save's start place, a mountain) the forced drop reached state 2
    and all 10 tries failed check 6 (which test, not known).
  - Not shown, so: a block made, its copy, the landing judge. Next (not done): find what stands the world after a test
    travel (a screenshot at the landing would show a screen), or a flat place near the save's start reachable without a
    travel; then the one sync run and the one control.
  - **What stands the world (read from build/sky-sync1's logs, 2026-11-28):** both games played the cutscene Dm_SY_0035 a
    second after the travel's landing at -598 128.6 476 ("story: this Link's event: a cutscene 'Dm_SY_0035'", then "this
    Link is paused" to the end); a scripted game never skips it, so the clock and the drop's timers stood. On a copy of
    the tester's prof-play-1 (build/sky-sync2) it played too. The tester's play travelled to -443 132.5 609 and walked
    on, with no cutscene. What starts Dm_SY_0035 is not read.
  - **At the camp spot too (build/sky-sync3):** a travel to -443.0 132.5 609.2, where the tester's session and the
    71-stop tour played no cutscene, played Dm_SY_0035 in both test games. So it is not the spot; what in the test's
    start triggers it is not read.
- **The pass (2026-11-28, on the camp save build\profile-v143-camp, the tester's play's; both Links at -443.0 132.5 609.2):**
  - build/sky-sync4, sync on: A dropped Obj_SkyFallenBox_A_02, noted, bound and sent; B showed the mirror's copy. B,
    held 1268 updates, still dropped A_03 (armed before its hold, then let on by the test's forcing of mgr+0x34), and A
    showed its copy. check.py: "2 landed in both at one place and time": 0.01 m and -0.04 s, 0.00 m and -0.04 s. PASS.
  - build/sky-ctl1, TOTK_COOP_SKY_SYNC=0: each game dropped its own Obj_SkyFallenBox_A_01, 13.3 m and 5 s apart; two
    "sky drop: ... had none within 4 m and 2 s" FAIL lines. The control fails as it must.
  - Since sky-sync4: the hold keeps state 0's wait (mgr+0x34) at 1 s too, so an armed drop in a held game waits. Built,
    not run (the run budget was spent): that B makes no block of its own while held is not shown.
  - Not covered: the 600 s guard (no run holds that long); a block moved by a player's Recall or Ultrahand; two games
    whose Links are more than 400 m apart.
- **After the lead's review of 557ecb0cc (2026-11-28):** the landing counts only after a 20 m fall, blocks are told by
  address and +0x10, the hold waits only for a running peer, the guard counts held updates, and states 1 and 2 are sent
  back to state 0. Re-judged offline, sky-sync4 still passes on landings (both blocks at rest at y 127.6 to 128.1, after
  falls from y 733) and sky-ctl1 still fails. build/sky-sync5 (sync on, camp save): A dropped Obj_SkyFallenBox_A_01, B
  showed its copy, landed 0.00 m and +0.01 s apart; B, held (30 hold lines), made no block of its own. PASS. Not run:
  the states 1 and 2 send-back (no drop was in those states at a hold's start), and the 36000-update guard.

## Shooting stars (2026-11-28, net-builder)

**What makes a star** (read: Ghidra and the lifted code of 1.4.3, the romfs):
- The world's star object ([world]+0x230) runs its roll, main+0x62a574: one draw of the game's random (main+0xc8b920)
  against a window of the day's time (main+0x21c28ac, the time from main+0x21c0b20 on the global main+0x3a21740). The
  window's bounds and the draw's threshold are not read.
- On a hit it calls the place chooser main+0x21c29c8(star object): a game-state test (bit 1 of a byte at +0x463d of a
  global), the Link's place inside the map's bounds (x and z within 4000), a random place around the Link from two more
  draws (the figures 1000, 500 and 3200 m are in it; the exact spread is not read), then the create
  main+0x21c2754(star object, place).
- The create asks requestCreateActor for the world parameters' `ShootingStarActor` (the field +0xb8, filled by the
  parameter parser main+0x745584: FldObj_ShootingStar) at that place, with no handle; its call returns to main+0x21c2850.
- The star's own AI (FldObj_ShootingStar.root.ainb) runs `ExecuteShootingStar` (main+0x2454f04): it flies the star along
  its velocity, casts to the ground, refuses ground within 700 m of a fixed point (x 312), and on landing keeps the place
  in game data (main+0x21c2cf0, hashes 0x337ce96 and 0x6ac2686b; main+0xc193ac makes a pending star again from there
  after a load), sets the star object's state, and asks its death.
- Its death drops Item_Ore_J, the Star Fragment (DropParam FldObj_ShootingStar, drop table FldObj_ShootingStar_Normal,
  100 %, IsNeedExplodedDrop).
- `IsDisableShootingStar` is an area climate parameter (read by main+0x21a91c8 beside TemperatureType, FogType and
  WindPower), not a game-data flag as world-spawners.md says: an area switches the stars off.
- The `Set_ShootingStar*` map logic modules are another thing: sky-island prefabs (area, DestinationAnchor,
  Item_CatchInAir) with their own once-a-day flags (ShootingStar_TodayArised, ShootingStar_LastArisedNo). Not covered.

So each game rolled its own star around its own Link.

**A landed star (2026-11-30, read; coop_star.c has the addresses).** Corrects what the runs below took for granted:
- The star object's byte at +9 is its stage: 1 flying, 2 to 4 given up, 5 not seen, 6 landed, 7 waiting, 8 reached, 9 its time
  over. The landing is kept, and the tower stands, only when the star was in the camera's view for over 0.2 of its flight.
  star-sync3 and -sync4, whose stars went with no drop, fit stage 5 [inferred; the stage is logged now].
- It then waits, with a tower of light, until this game's Link is within 25 m (x and z). Only then does it die, and its
  death drops the fragment: so star-sync6 and starfrag1, where A was put on it, had one at once.
- So the holder's Link alone could set it off. coop_star.c lets any player: the holder ends its star without the drop, and the
  game of the player who came makes the fragment. One record a star (ENM_STARFRAG) says who holds it; unloaded with nobody
  by, or its holder gone, it is made for whoever comes next. It took the place of net-sim's record, which began at the drop.
- The tower is emitted by the holder's node alone; each other game asks for it on its copy (key BrightTower).
- check: `tools/coop/star_check.py` (`--selftest`: 8 made records, 6 of which must fail).

**The run's question:** "B's Link alone comes to A's waiting star, A's 900 m off: does one Star Fragment lie there, shown in
both, and is the tower seen in B's window before?" `sky_test.ps1 -Kind star`, then star_check.py on the two records. A's star
must be seen flying by A's camera: "this game's star: not seen enough" in A's log voids it. What else to read in it: whether
the star is still sent after a minute with both Links far (its far unload is not read).

**What changes** (coop_enemy_fx.c, "The shooting stars"):
1. The hold: the place chooser is not run in a game while a lower-id player's Link that drops stars for both
   (`COOP_CTR_HB_STAR`) stands within 600 m (xz) and its game runs (fresh heartbeat, not loading or paused). That is the
   chooser's own "no star this time". The guard: after 3 held rolls with no other game's star come by the mirror, the
   game rolls its own again until one comes.
2. The announce: at the create (x30 main+0x21c2850) the star is noted by name and place (coop_enemy_loot_note_drop), and
   the object mirror sends it within 800 m (coop_players.c SKY_SEND_M); the other game makes and drives its copy.
3. The fragment: the owner's star's death drop goes through main+0x1c78060, where every drop is noted and sent
   (coop_enemy_loot.c). A copy star's death drop is refused there, so the other game has the owner's fragment only.
   That picking it up in one game removes it in both is expected from the object mirror's destroy notice for a made
   object (entity-sync.md: every other game deletes the copy of a made object); not read for this item, not run.
4. The census notes FldObj_ShootingStar within 260 m and tracks its fall ("sk" lines); check.py's sky judge pairs the
   landings.

Test hook `TOTK_COOP_TEST_STAR=<s>`: from world second s, the roll's entry hands the star object to the place chooser
(the game's own place, tests and create; the roll's draw and window skipped), every 3 s until a star is made, at most
20 tries. `tools/coop/sky_test.ps1 -Kind star` runs it on the camp save at the camp spot, with the host's clock set to
23:00 (`TOTK_COOP_TEST_TIME=8,82800`).

**Not covered:** the roll's window and rate (not read); a pending star made again from game data after a load (each
game's own landing place); the copy star's own game-data write in the other game; the sky-island catch-in-air stars;
three or more players (as the sky blocks).
**The star's first run (build/star-sync1, 2026-11-28 13:08): void.** run_pair's guard found two games of another worktree
running in the slot ("GUARD: clash ... no pair started", exit 15). Nothing of the stars is shown yet.

**The lead's review of eb324a502, read (no runs):**
- The state-2 cancel cannot leave a create in flight: the update that reaches the create (0xd5934c) goes on to the pick
  and state 0 in the same update, and the request is tracked by its slot's handle cell, not by the state. So a manager in
  state 2 at the hook's entry has made no request for that drop. Forcing +0x1c to +0x20 takes the path the game's own
  exhaustion of its 10 tries takes (0xd590c0 to the pick); the +0x24, +0x28, +0x30 that the state-1 step clears
  (0xd59024) are cleared there again before state 2 reads them.
- A copy noted low in its fall: in sky-sync4 and sky-sync5 every copy was first logged 604 to 606 m above its landing (the
  mirror sends a block from its make, within 800 m), so the 20 m rule had room. check.py now lets the other game's block
  match on its first rest even without a 20 m fall of its own (a copy made late, as a Link came within reach); the block
  judged still needs its fall. Re-judged: sky-sync4 and sky-sync5 still pass, sky-ctl1 still fails.
**The star's sync run (build/star-sync2, 2026-11-28; camp save, 23:00): not judged, stopped there.**
- A's own roll made FldObj_ShootingStar at -484.7 633.4 882.9 (0 forced tries: its night roll), noted it, and the mirror
  made B's copy ("a copy of object 1 (FldObj_ShootingStar)"). B made no star of its own: its forced tries were held, and
  once the guard let them through the chooser itself made nothing.
- Not judged: the star's landing and the fragment. The star was made 277 m (xz) from the Links, outside the census's
  260 m reach for sky things, so it got no "sk" lines; no Item_Ore_J was made in either game in the run's 120 s (the
  star not landed yet, or landed outside the census's reach). The fragment's pick-up was not tested: it lands at a
  random place, which a scripted Link cannot walk to cheaply.
- The guard counted the test's forced tries as held rolls and let B roll again 9 s after the copy came: a guard in rolls
  depends on the roll rate, which is not read.
- Next (not done): the census reach for the star and its fragment (1000 m or more), a longer run or the record kept until
  the star lands, the guard counted in time held (as the sky blocks' held updates) and not on forced tries; then the one
  sync run and the one control.

**The clash of build/star-sync1:** the survey's storm-sync1 released its slot at about 13:08:24, its record copied, and
its two games were still closing when this run's run_pair started at 13:08:30. Both runs held the slot as the rules say;
run_pair's clash guard now gives other games up to 30 s to go before it counts a clash.
**The star's second sync run (build/star-sync3, 2026-11-28; 180 s; the guard in held game time, the census at 1000 m
for the star and Item_Ore_J, the fragment sent within 800 m): not judged, stopped there.**
- The flight, read in the node's enter (main+0x2454ad4): a speed of 400 to 500 km/h (111 to 139 m/s) from one draw, a
  direction from a lookup (main+0x62b650, not read) turned by a random angle. The path's length is not read.
- A's own roll made the star at -657.9 633.4 823.8; B showed its copy and was held at every roll (9), making none.
- The star flew about 720 m west and ended near -1389 142 946, about 950 m from the Links ("went off or broke there" in
  B's log for A's star). B's copy was deleted on the way by the mirror's far rule ("1001 m from every player").
- A's census never noted its own star: its create has no handle (main+0x21c2754), so the actor likely has no pool
  record, which the census's created hook needs (inferred). B's copy (the mirror's, with a handle) was noted.
- No Item_Ore_J was made in either game's census. Whether the star's end makes it, and where, is not shown.
- So the stars sync as far as the star's make, its copy, and the hold; its landing and fragment are not shown, and a
  star landing over 800 m from both Links is not sent (B never sees where it ends).
- Open, for the lead: the test cannot place the Links where the star lands (its direction is not read); the mirror's and
  the census's reaches would have to cover about 1000 to 1500 m for this, or the test follow the star.
**A Star Fragment far from both Links (read, 2026-11-28; a known gap).** The object mirror keeps a noted drop only while
the owner game's actor lives: a loot entry beyond its send reach is skipped, not dropped, and sent once another Link
comes within reach (coop_players.c report_props). The one roll's item note lives while its own game's Link is within
300 m, at most 4 min (coop_enemy_loot.c AUTO_KEEP_M). one-roll.md: an item unloads under the other player when its
owner's Link walks away. Item_Ore_J has no life condition of its own, so how far the owner's game keeps it is not
readable. So a fragment the owner's game lets go of is not there for the other player who comes to it later. The fix
(after the merge, the lead's go): a session-kept fragment record (name, place, owner, id), ENM_STARFRAG (128, reserved),
made in the other game when its Link comes within item reach, gone in both on pick-up.

Since build/star-sync3: a star's copy is kept, and the star sent, within 1500 m (coop_players.c STAR_SEND_M, the far
rule too); the census notes it within 1500 m, and a game's own star is given to the census when the mirror takes it
(coop_enemy_loot_made), its create having no pool record. Test hook TOTK_COOP_TEST_STAR_GO=1 (game B in sky_test.ps1
-Kind star): its Link is sent to where its star copy ended, through its TOTK_COOP_TRAVEL_FILE.
**The star's third sync run (build/star-sync4, 2026-11-28): void by the test's own put, stopped there.**
- Shown: A's own roll made FldObj_ShootingStar at -543.9 634.0 688.4; B showed its copy, held its own (3 holds), and the
  star landed in both games at -1217.2 147.1 386.4, 0.00 m and -0.01 s apart (check.py: "landed in both at one place and
  time"). The 1500 m reach kept B's copy to the end.
- The void: B's Link was put 3 m above the landing (TOTK_COOP_TEST_STAR_GO), fell, and run_pair's place guard stopped
  the pair (exit 12). The put also took B about 800 m from A's Link, so B's hold rightly let go, and B's forced try made
  a second star of its own there, which A showed as a copy. Both are the test's: force in A only, and put B 0.5 m up.
- Not shown: the Star Fragment. Neither game's census had an Item_Ore_J, here or in star-sync3, though this landing
  (about 805 m from A's Link) was inside the census's 1500 m. Whether the star's end makes the fragment under that name,
  or the census misses it as it missed A's star (a make with no pool record), is not read.
**Where the fragment comes from (2026-11-28).** In build/star-sync3 and -sync4 game A's star went away at its landing
("went off or broke here") with no death drop through main+0x1c78060 and no Item_Ore_J anywhere [read: the logs]. The
star node's enter (main+0x2454ad4) compares the star's place with the landing place kept in game data and, within 1 m,
marks itself done at once, with no flight [read]. main+0xc193ac makes a FldObj_ShootingStar from that kept place through
the create the hook announces (main+0x21c2754) [read]. So the fragment on the ground is most likely a second
FldObj_ShootingStar made at the landing, its Item_Ore_J drop the pick-up [inferred]. main+0xc193ac is reached only from
main+0xc192f8, which has no direct reference (a table's) [read, the lead]: it clears +0x390, bit 1 of +0x88, sets
+0x26c to two NaNs, resets the sub-objects at +0x388 (main+0xc19374), +0x228 (main+0xc1936c) and +0x230 (main+0xc193ac),
then sets bit 4 at [main+0x3a6c360]+0x2c0 [read, the lead]. That it runs at a stage or area load, the landing's area
loading, is [inferred]. The test therefore sends both Links to the landing (TOTK_COOP_TEST_STAR_GO in A too).
**The star's fourth sync run (build/star-sync5, 13:36): void (fps).** run_pair's fps guard ended it: game B at 1.1 fps
over 10 s, its longest frame 915 ms, 162 s into the run (the ledger). No star was made before it, and A's log holds none
of the star test's lines (not even the hook's first): not read further. The fragment's second make stays not shown.
**The star's fifth sync run (build/star-sync6, 14:20, the fixed test): the fragment shown; void by run_pair's place
guard.**
- The star: A's forced try made FldObj_ShootingStar at -691.9 634.0 34.5; it landed in both games at -1146.5 147.1
  -546.5, 0.00 m and +0.01 s apart; B held its own roll.
- The fragment: with A's Link sent to the landing, A's star's death drop asked for Item_Ore_J ("FldObj_ShootingStar's
  drop asks for Item_Ore_J (noted drop 19)"), A made it ("I made Item_Ore_J (number 00000012)"), and B showed the
  mirror's copy ("a copy of object 18 (Item_Ore_J)"), its census at -1146.50 147.12 -546.55, the landing place. So the
  fragment is the star's death drop after all, not a second star (the reading above was wrong); in star-sync3 and -sync4
  A's Link stood 800 to 950 m off and the drop never ran (that the drop needs its area loaded is inferred).
- check.py's one "star fragment" FAIL ("made in B, none in A") is A's census missing its own fragment, as it missed its
  own star: the census is now given the fragment at the mirror's take too (coop_enemy_loot_made). Not run since.
- The void: A's Link slid 5.2 m from its put (0.5 m above a slope) within 3 s, run_pair's place guard (exit 12).
**What acts with the stars' sync off (TOTK_COOP_STAR_SYNC unset or not 1, the default; 2026-11-28, for the merge).**
- Inert: the hold (coop_star_choose_hook returns at once), the announce (coop_star_create notes nothing, one log line a
  star), a copy's death drop refused (coop_enemy_loot.c), COOP_CTR_HB_STAR, the mirror's 1500 m reach and far-delete for
  FldObj_ShootingStar and its 800 m reach for Item_Ore_J (coop_players.c: all gated on coop_star_on(); off, a fragment is
  a drop as any other, sent within 100 m as before).
- Acting, record only: the census's 1500 m for FldObj_ShootingStar and Item_Ore_J and their "sk" fall lines, the census
  given a game's own star and fragment at the mirror's take (coop_enemy_loot_made: only noted things, so only drops when
  off), check.py's star judge; the test hooks TOTK_COOP_TEST_STAR and TOTK_COOP_TEST_STAR_GO when set.
- It goes on with ENM_STARFRAG (128), the session-kept fragment, the lead's ruling: with the sync on and no such record,
  a player who goes to the star alone gets no fragment, as the far-later case above.
**The lead's review of eb324a502..d0b018f00 (no runs).**
- The roll's and the chooser's hooks (main+0x62a574, main+0x21c29c8) are registered at build time, as every optional hook
  is (COOP_HOOKED_EN in runtime/coop_hooks.h; FN_ENTER tests the address when the lifted C is compiled). Their cost when
  off is the dispatch and the hook's first test, a cached flag: the roll hook's test setting read once
  (star_test_ms), the chooser's coop_star_on(), the same as the other optional hooks.
- The census is given a game's own star and fragment only while it is on (coop_census_on(), as coop_ent_id.c's hook),
  and with the far reach only through that take (coop_census_created_far): an ordinary Item_Ore_J lying 150 to 1500 m
  off is no longer noted, so it cannot stand unpaired in the star judge. Left: any Item_Ore_J this game's mirror takes
  as its made object (a noted drop of that name) is noted out to 1500 m.
- "This game's star is held" is said once a hold, its end once with its count, and the guard's opening once.
- After the early returns: main+0x21c29c8 writes no x0 on its return and its caller (main+0x62a574) reads only its own
  fields after it; main+0x1c78060 returns nothing (its one return path writes no x0), and of its callers main+0x1c77d0c
  sets x0 to 1 after it and main+0x1c77af8 returns at once [read: the lifted code]. So nothing is set there.

**Known limits:** the world clock going back (a load of an earlier save) leaves the guard's start after "now", so it
waits until a call that is not held starts it again; a star first seen by the other game between 1000 and 1500 m from
every player is never made there as a copy (the mirror's far rule keeps a copy to 1500 m but makes none past 1000 m).
