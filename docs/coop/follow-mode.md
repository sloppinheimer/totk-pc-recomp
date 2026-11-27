# Follow mode: one gamepad, two games, one place

`tools\coop\play_two.ps1 -Follow` (`TOTK_COOP_FOLLOW=<game 1's player name>` in both games; `runtime/coop_follow.c`).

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
- A small put is checked a tick later: B's Link must be within 0.2 m of it plus what its own speed at the put carried
  it since (a sprint or a glide is not a miss; a Link held by a body only B has has no speed of its own). Three misses
  in a row hold the puts off 0.25 s, doubling to 2 s. A wait drops the check and the count.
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
judges the walk (game A's world seconds 10 to 22, where `follow_a.txt` walks): B's Link within 0.5 m (level) and the
yaws within 5 degrees at every sample.

The scripted test: `tools\coop\follow_test.ps1 [-Tag <name>]`, a pair through `run_pair.ps1` (game A on
`tools\coop\follow_a.txt`, game B on `follow_b.txt`, `TOTK_COOP_FOLLOW=A` in both) that claims the GPU slot and runs the
check. `-Off` is the control: no follow, both games still writing their record (`TOTK_COOP_TEST_FOLLOW_RECORD=1`).
The two games' world clocks start at their own loads' ends, so B's script runs a little later than A's (0.7 to 1.9 s
in the runs below): harder than one pad, whose presses reach both games at once. Game B's script turns its camera about 90 degrees and walks 1.5 s on its own before
the common walk, so a run without the follow cannot pass by the two games simply doing the same.

## Results (2026-11-26, 60 fps in both games in every run; the walk at world 20 to 32 s before follow-on4)

| Run | Follow | B's Link from A's, level: median / 95 % / max | Cameras' yaw apart: median / 95 % / max | Verdict |
|---|---|---|---|---|
| follow-dry1 | on, the camera turned by plus the error | 0.15 / 0.31 / 0.34 m | 169 / 178 / 180 degrees: B's camera spun 20 degrees a frame | FAIL: the sign (fixed) |
| follow-on2 | on | 0.14 / 0.31 / 0.33 m (56 corrections in the walk, none long) | 0.01 / 2.9 / 3.7 degrees | PASS |
| follow-on4 | on, turns capped at 180 degrees a second; the walk at world 10 to 22 s | 0.13 / 0.30 / 0.34 m (40 corrections) | 0.03 / 2.9 / 3.7 degrees; the follow turned the camera at most 96 degrees a second | PASS |
| follow-travel2 | on; A fast-travels 636 m to a recorded floor by Ukouh Shrine (`-Travel`), judged at A's world 14 to 24 s | 0.01 / 0.20 / 0.28 m; up or down at most 0.74 m; the long put stood after 0.7 s, no second put | 0.01 / 0.04 / 0.07 degrees | PASS |
| follow-off1 | off (the control) | 32 / 43 / 44 m (B walked off and fell 14 m) | 92 / 160 / 177 degrees | FAIL, as it must |
| follow-travel1 | on; A fast-travels 640 m at world 8 s (`follow_test.ps1 -Travel`) | void: `run_pair.ps1`'s fall guard stopped it 2 s after, as A fell 16.6 m from the test travel's default place (279 1582 915, above the ground) | - | void (the place) |

follow-travel1, read from its records up to the stop: 0.2 s after A's travel B's Link was put 639 m onto it, 0.3 m
above; it fell with A's 16.6 m and landed 0.03 m from it at the same height (1565.4), and the long put counted as done
0.8 s after it, with no second put. The judged window (A's world 14 to 24 s) was never reached, so it is no proof; follow-travel2
(the floor that run recorded) is.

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
