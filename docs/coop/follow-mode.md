# Follow mode: one gamepad, two games, one place

`tools\coop\play_two.ps1 -Follow` (`TOTK_COOP_FOLLOW=<game 1's player name>` in both games; `runtime/coop_follow.c`).
`play_family.ps1` and `play_next.ps1` take `-Follow` too: both Links put at the family's A place, so a hand play of every
enemy family runs in follow mode, from family to family without a restart.

## The problem

`play_two.ps1` starts two games on one PC, both moved by one gamepad. Each game's camera stands at its own angle and
place, so one push of the stick walks the two Links in different directions, and within seconds the player no longer
moves both together.

## What was weighed (read from the code, 2026-11-26)

- **(a) B's Link put on A's each frame, B's input ignored.** A's Link pose is already in every state A sends
  (`NetState.pos`, `rot`), and `ForceSetMatrix` (main+0x45ce70, facts/engine.md 6.4) places an actor. But a Link that is
  only put does not walk: with its input ignored B's Link would slide in its standing pose, unless A's animation were
  replayed on the player's own Link, which nothing does today (the stand-in's replay works on a PlayerPuppet). A put
  every frame of the player's own controller is also not measured anywhere.
- **(b) B's stick turned by the yaw between the two cameras.** Gives one push one direction, but the views stay apart.
  Once the cameras share a yaw it is not needed.
- **(c) B's camera copied from A's.** How the game sets its camera's target is open, and writing another Player into
  the camera's caches stripped that Player's model (facts/engine.md 12.3). The free camera's angles, though, are
  already written by our own code: the direct mouse turns it at its final spherical angles (`mouse_direct.c`
  `orbit_angles`: the final yaw on the stack and the kept yaw at +0x120).

**Built: (c) by its angles, with (a) as the correction.** Each frame B's free camera is turned by half the yaw between
A's camera and its own, at the place the mouse turns it. With both cameras at one yaw, the one pad moves both Links the
same way: B's Link walks, runs, jumps and animates by its own input. What drift is left (frame timing, a press only one
game took) is put right by a put at A's place and facing once B's Link is 0.25 m off level or 1.5 m up or down; over
6 m (a fast travel, a fall) the same put, then a second's pause. This is the least risky: the game keeps running its
own Link and camera, and the two writes it makes are ones the co-op and the mouse already make every day.

## How it works (`coop_follow.c`)

- Both games know who leads: `TOTK_COOP_FOLLOW` names the leader; the game whose `TOTK_COOP_NAME` is that name leads,
  the other follows. The follower finds the leader among the session's players by that name.
- On the players tick after its own state is made (`coop_players.c`, after `coop_net_publish`), the follower takes the
  leader's latest state, checked where it is received: under 0.5 s old, in this game's map, its place and rotation
  finite. It carries the leader's place and camera yaw on to this frame at the velocity and turn rate of its last two
  states (at most 0.15 s; on one PC both games' frame stamps are the one performance counter).
- The camera: the yaw of each game's camera is taken from its own camera query (`NetState.cam_dirz`, as
  `coop_cam_pack` fills it for the enemy sync), so both are read the same way. The error goes to the camera hook, which
  turns the free camera by half of it a frame (at most 180 degrees a second, so a wrong sign or a bad state turns it slowly and cannot spin it). The yaw here grows as the camera turns left; the
  free camera's own yaw grows as it turns right, so the hook turns it by minus the error (measured: the first run,
  turned by plus the error, spun the camera 20 degrees a frame). Only the free camera is turned: aiming, the scope, abilities and
  scripted cameras are left to the game, and the error is taken up when the free camera is back.
- It waits (and says why in the log, once each change) while this game is in a menu or a load, while the pad moves
  only the game in focus (F9; `input.c` `input_pad_focus_only`), while either Link is in an event or rides, and while
  the leader's state is old or in another map.
- The long put (over 6 m) waits until the leader has landed (under 3 m/s up or down), puts B 0.3 m above the
  leader's place and holds: once a second it puts again, at the leader's place then, while B stands over 2 m off or
  3 m under it, done after 30 ticks B stood there with the world moving, given up after 10 s. A wait (a menu, a load,
  the put's own load, a map change) pauses the hold: its clocks move on by the wait.
- A small put is pending until it shows: taken once B's Link stands nearer where it was put than its place before
  the put, both carried on by its own velocity at the put (a sprint or a glide is no miss; a Link held by a body only
  B has has no velocity of its own), the height counted (a put for a stair or a ledge alone), and within 0.25 m of it;
  or within 0.2 m of the put's place itself (a Link that stopped or turned after it) while 0.2 m or more off its old place
  carried on (a Link put back and walking on passes through that disc; within both the tick decides nothing); a miss once 0.15 s passed without. No other small put is
  made meanwhile, and none on a tick without a fresh sample of B's own velocity. Three misses in a row hold the puts
  off 0.25 s, doubling to 2 s; a put made while B moved up or down over 3 m/s is not judged. A wait or a load drops the
  check, the count and a back-off under way.
- In follow mode no body of a game's own Link collides with a stand-in's or its gear's (`coop_life.c`
  `coop_life_veto`, the pair predicate the stand-ins are kept off builds by). Each game's stand-in of the other is held
  still at the other's Link, which is this Link's place: the two shoved each other apart, 0.3 m at every put, and the
  Links stood 0.68 m apart, two capsules' width (follow-ready1: game A's Link, standing with no input, moved at each of
  B's puts onto it; the small puts' check called them misses, rightly, and backed off). The 20 ms puts before the
  check hid it (follow-on4).
- Each game hides the other player's stand-in while it stands within 3 m of its own Link (`coop_players.c`
  `standin_eaten_hide`): the two Links are one place, and the stand-in would show a second Link in the first.
- Every 5 s the follower logs its corrections, the largest gap before one and the camera's largest yaw error.

## How it is measured

With `TOTK_COOP_DEBUG=1` each game writes `logs/follow.jsonl` ten times a second: its own Link's place and facing and
its camera's yaw and pitch as the PlayerCamera actor has it (not the query the follow steers by), stamped with the PC's
performance counter. `tools/coop/follow_check.py <A> <B>` pairs each of B's samples with A's at the same moment and
judges the walk (seconds 10 to 22 of game A's script clock, where `follow_a.txt` walks): B's Link within 0.5 m (level) and the
yaws within 5 degrees at every sample.

The scripted test: `tools\coop\follow_test.ps1 [-Tag <name>]`, a pair through `run_pair.ps1` (game A on
`tools\coop\follow_a.txt`, game B on `follow_b.txt`, `TOTK_COOP_FOLLOW=A` in both) that claims the GPU slot and runs the
check. `-Off` is the control: no follow, both games still writing their record (`TOTK_COOP_TEST_FOLLOW_RECORD=1`).
The two games' world clocks start at their own loads' ends, seconds apart, so the walk starts both scripts in step
(`TOTK_COOP_TEST_SCRIPT_SYNC=1`, `coop_sess.c` `coop_test_script_us`): their timed lines count from one moment of the PC's
counter, the first whole 2 s at least 0.5 s after both games are in the world, as one pad's presses reach both at
once. Each game logs the moment; the check voids a run whose two differ. Before follow-push6 B's script ran 0.7 to 5 s
behind A's. Game B's script turns its camera about 90 degrees and walks 1.5 s on its own before
the common walk, so a run without the follow cannot pass by the two games simply doing the same.

## Results (2026-11-26, 60 fps in both games in every run; the walk at world 20 to 32 s before follow-on4)

| Run | Follow | B's Link from A's, level: median / 95 % / max | Cameras' yaw apart: median / 95 % / max | Verdict |
|---|---|---|---|---|
| follow-dry1 | on, the camera turned by plus the error | 0.15 / 0.31 / 0.34 m | 169 / 178 / 180 degrees: B's camera spun 20 degrees a frame | FAIL: the sign (fixed) |
| follow-on2 | on | 0.14 / 0.31 / 0.33 m (56 corrections in the walk, none long) | 0.01 / 2.9 / 3.7 degrees | PASS |
| follow-on4 | on, turns capped at 180 degrees a second; the walk at world 10 to 22 s | 0.13 / 0.30 / 0.34 m (40 corrections) | 0.03 / 2.9 / 3.7 degrees; the follow turned the camera at most 96 degrees a second | PASS |
| follow-travel2 | on; A fast-travels 636 m to a recorded floor by Ukouh Shrine (`-Travel`), judged at A's world 14 to 24 s | 0.01 / 0.20 / 0.28 m; up or down at most 0.74 m; the long put stood after 0.7 s, no second put | 0.01 / 0.04 / 0.07 degrees | PASS |
| follow-off1 | off (the control) | 32 / 43 / 44 m (B walked off and fell 14 m) | 92 / 160 / 177 degrees | FAIL, as it must |
| follow-ready1 (2026-11-27, main's f8706fb38) | on, the small put's check one tick after it, back-off on | 0.16 / 1.59 / 3.15 m: the puts backed off to 2 s | max 3.7 degrees | FAIL: the stand-ins shoved the Links apart (below) |
| follow-push1 | on, no Link-to-stand-in contact (`coop_life_veto`) | 0.10 / 0.27 / 1.02 m; standing, B 0.09 m off with no put | max 3.6 degrees | FAIL: three false misses as A stepped off a 1.5 m ledge |
| follow-push2 | on, and misses in the air not judged | 0.19 / 7.03 / 7.99 m, one long put | max 4.2 degrees | FAIL: a put does not always show on the next tick (below) |
| follow-push3 (3f172d103) | on, a put pending until it shows or 0.15 s | 0.12 / 0.29 / 0.35 m, 164 corrections, no back-off | 0.01 / 5.7 / 6.18 degrees | FAIL on the yaw, accepted for the merge (below) |
| follow-travel3 (3f172d103) | on, `-Travel` | 0.00 / 0.00 / 0.00 m; the 635 m long put held over B's load (0.1 s) and stood after 0.7 s, no second put | 0.00 degrees | PASS |
| follow-push4 (80eb07150) | on, a take judged by the two places carried on by B's velocity | 0.16 / 0.30 / 0.32 m, 142 corrections, no back-off | 0.01 / 3.0 / 3.65 degrees | PASS |
| follow-travel4 (80eb07150) | on, `-Travel` | 0.00 / 0.00 / 0.00 m; the long put held over B's load and stood after 0.7 s | 0.00 degrees | PASS |
| follow-push5 (22819682f) | on, the take judged with the height too, or within 0.2 m of the put | 0.15 / 0.28 / 0.31 m, 141 corrections, no back-off | 0.01 / 3.55 / 5.89 degrees (B's script about 4 s behind A's: the yaw accepted above) | level PASS, the yaw over 5 degrees |
| follow-travel5 (22819682f) | on, `-Travel` | 0.00 / 0.00 / 0.00 m | 0.00 degrees | PASS |
| follow-push6 (f46dcf903) | on, both scripts in step (both at the counter's 20930 s; the two games saw each other in the world 53 ms apart) | 0.02 / 0.05 / 0.07 m, no correction in the walk (24 before it, against B's own input), no back-off | 0.04 / 0.82 / 1.01 degrees; the facing at most 17.6 | PASS |
| follow-travel6 (f46dcf903) | on, `-Travel` | 0.00 / 0.00 / 0.00 m; the long put held over B's load (0.2 s) and stood after 0.7 s | 0.00 degrees | PASS (run_pair's own check failed on the census: an insect made in A alone at the travel's place) |
| follow-push7 (1948b89ac) | on, in step; a tick near both the put and the old place carried on decides nothing | 0.06 / 0.14 / 0.16 m, no correction in the walk (24 before it), no back-off | 0.04 / 0.88 / 2.05 degrees; the facing at most 35.3 | PASS |
| follow-travel1 | on; A fast-travels 640 m at world 8 s (`follow_test.ps1 -Travel`) | void: `run_pair.ps1`'s fall guard stopped it 2 s after, as A fell 16.6 m from the test travel's default place (279 1582 915, above the ground) | - | void (the place) |

follow-travel1, read from its records up to the stop: 0.2 s after A's travel B's Link was put 639 m onto it, 0.3 m
above; it fell with A's 16.6 m and landed 0.03 m from it at the same height (1565.4), and the long put counted as done
0.8 s after it, with no second put. The judged window (A's world 14 to 24 s) was never reached, so it is no proof; follow-travel2
(the floor that run recorded) is.

follow-ready1 to push3 (2026-11-27), what each found:
- Each game's stand-in of the other is held still (motion type 0) at the other's Link, which in follow mode is this
  Link's own place. The two shoved each other 0.3 m at every put and settled 0.68 m apart, two capsules' width: game A's
  Link, standing with no input, moved at each of B's puts. The back-off rightly called those puts misses; the 20 ms
  puts before it (follow-on4) had only hidden the push. Since then no body of a game's own Link, or of its gear,
  collides with a stand-in's (`coop_life.c` `coop_life_veto`, about 22000 refused contacts per walk).
- A put does not always show on the next tick. In push2 B stood still where it was put 0.1 s later, yet the one-tick
  check read it 5 m off three times: the puts backed off to 2 s and the gap grew to 8 m. A put is now pending until the
  Link stands at it (nearer it than its place before the put, both carried on by its own velocity) or 0.15 s passed.
- The yaw in push3: the two games' world clocks start at their own loads' ends, and B's script ran 3.7 s (push2) and
  5 s (push3) behind A's, against 0.7 to 1.9 s before. So B's own script never turned during A's turns, and the follow
  carried them alone. Cross-correlated, B's camera trailed A's by 40 ms in push2 and push3, about 6 degrees at A's 86
  degrees a second: the ramp lag of a proportional loop with gain 0.5, plus a frame before the hook turns the camera.
  In follow-on4 and push1, where both cameras turned by their own input as with one pad, it trailed by 0 to 10 ms. Not
  tuned: a feed-forward or a higher gain would make B lead, or ring, in the one-pad case. Since then the walk starts
  both scripts in step (above), so it judges the one-pad case.
- From the review of 22819682f: a load or a gate now clears `hold_until` (a back-off under way held the puts up to 2 s
  after it), and the 0.2 m disc is a take only while B's Link stands 0.2 m or more off its old place carried on by
  its speed (a Link the game put back, walking on at 3 m/s, would pass through the disc of a put 0.3 m ahead of it 33 ms
  after it). A tick where the Link stands within 0.2 m of both decides nothing, and a put whose 0.15 s end on one is
  not judged.
- Open (the lead's 71-stop tour, 2026-11-27): when both games were sent on a travel (play_next.ps1 -Follow wrote both
  games' travel files), game 2's follow still had game 1's Link at the last stop and long-put game 2 back there: 20 s
  and two loads at the Gloom stop. play_next.ps1 -Follow on main now sends game 1 alone. The follow should not long-put
  to a leader place older than this game's own last travel put.
- Open (review of 1948b89ac, for the morning): a body that holds the Link only partway, a standing Link held 0.12 m
  on from its old place and 0.18 m short of a 0.3 m put, is within 0.2 m of both at every put. That ends neither a
  take nor a miss, so the misses never reach three and the back-off never starts: it is put into the body again at
  each put (one a pending window, about 0.15 s, apart). To settle with a run where a stand-in's body stands 0.3 m
  ahead of the follower and the backed-off count should rise, or by counting such an end twice in a row as a miss.

The pictures of follow-on2 at the same moment show both windows looking the same way at one Link each.
From A's world 10 s (B's own 90-degree turn and walk included, `--from=10`): B's Link at most 0.34 m from A's, the
yaws at most 3.7 degrees apart. Nothing steers the pitch; it stayed within 1.1 degrees, and the two cameras' places
within 0.30 m (median) and 1.16 m (most).

Not covered: the Links' facing. In follow-on2 it was apart by 0.3 degrees at the median but up to 139 at moments: B's
script ran 0.7 s after A's (above), so at each change of direction B's Link still faced its old way until its own
input came (compared at the same script time instead, it is no closer: 115 degrees at 95 %, as B's camera follows
A's by the clock, not by the script). A put gives it A's facing; between puts its facing is its own input's. With one pad both get each press
at once, which the scripts cannot show: the tester's hand play judges it. Also not covered: aiming, the scope, the
abilities, climbing, gliding, riding (it waits) and fast travel (a put after it), and the other player's name tag,
which still shows over the hidden stand-in.
