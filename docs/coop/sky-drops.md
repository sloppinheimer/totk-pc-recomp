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
   about 180 m of its Link. The timer is the manager's own gate, and nothing of its slots is touched. Out of that reach,
   each game drops its own.
2. **The announce.** At the create, the block's name and place are noted the way an auto-placed item is
   (`coop_enemy_loot_note_auto`, with the slot's handle cell). The note is bound to the actor by its pool record when
   the game marks the actor created. The object mirror then sends the block as this game's made object, within 800 m
   (3D) of a Link (`coop_players.c` SKY_SEND_M; drops use 100 m). The other game makes it there and drives it to its
   owner's pose as it falls and lands.
3. **The census.** A sky block is noted within 260 m (xz) of a Link (CENSUS_SKY_M). The usual 150 m missed the tester's
   block, which is made 120 to 180 m out. Each noted block gets an "sk" line while it moves (every 6 frames, when it has
   moved 0.05 m or more since its last line) and one when it comes to rest (`coop_check.c sky_track`).
4. **The judge.** `check.py sky_judged` pairs each block that came to rest in one game with a block of its name in the
   other game. The pairing is one to one, with the rest places within 4 m and the rest times within 2 s. A block with
   none is a FAIL, judged only while the other game's record ran.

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
  - Open: what +0x45f's player bit is and why the clock stands after a test travel; then one run with the fix and one
    control.