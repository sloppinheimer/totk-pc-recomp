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
  turns the free camera by half of it a frame (at most 20 degrees). The yaw here grows as the camera turns left; the
  free camera's own yaw grows as it turns right, so the hook turns it by minus the error (measured: the first run,
  turned by plus the error, spun the camera 20 degrees a frame). Only the free camera is turned: aiming, the scope, abilities and
  scripted cameras are left to the game, and the error is taken up when the free camera is back.
- It waits (and says why in the log, once each change) while this game is in a menu or a load, while the pad moves
  only the game in focus (F9; `input.c` `input_pad_focus_only`), while either Link is in an event or rides, and while
  the leader's state is old or in another map.
- Each game hides the other player's stand-in while it stands within 3 m of its own Link (`coop_players.c`
  `standin_eaten_hide`): the two Links are one place, and the stand-in would show a second Link in the first.
- Every 5 s the follower logs its corrections, the largest gap before one and the camera's largest yaw error.

## How it is measured

With `TOTK_COOP_DEBUG=1` each game writes `logs/follow.jsonl` ten times a second: its own Link's place and facing and
its camera's yaw and pitch as the PlayerCamera actor has it (not the query the follow steers by), stamped with the PC's
performance counter. `tools/coop/follow_check.py <A> <B>` pairs each of B's samples with A's at the same moment and
judges the walk (from A's first step after B began to follow to 1 s after its last): B's Link within 0.5 m (level) and
the yaws within 5 degrees at every sample.

The scripted test: `run_pair.ps1 -ScriptA tools\coop\follow_a.txt -ScriptB tools\coop\follow_b.txt` with
`TOTK_COOP_FOLLOW=A` in both games. Game B's script turns its camera about 90 degrees and walks 1.5 s on its own before
the common walk, so a run without the follow cannot pass by the two games simply doing the same.

## Results

(below, by run)
