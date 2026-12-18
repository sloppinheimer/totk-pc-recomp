# Follow mode: one gamepad, two games, one place

`tools\coop\play_two.ps1 -Follow` (`TOTK_COOP_FOLLOW=<game 1's player name>` in both games; `runtime/coop_follow.c`).
`play_family.ps1` and `play_next.ps1` take `-Follow` too: both Links put at the family's A place, so a hand play of every
enemy family runs in follow mode, from family to family without a restart. `play_next.ps1 -Follow` puts game 1's Link
only, and game 2's comes by the follow's long put. When it put both, game 2's follow still had game 1's Link at the last
stop and put it back there. That cost a load at most stops, and at the Gloom stop 20 s and two loads (the stop tour,
build/sessions/20261127-151139; follow-only: build/sessions/20261127-155634, every move one long put, standing in 0.9 s
or less). Open: the follow should not long-put to a leader place older than this game's own last travel put.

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
  scripted cameras are left to the game, and the error is taken up when the free camera is back. An error of 45 degrees
  or more on two of the leader's states in a row (a state read on two ticks counts once) is turned in one step instead
  (a cut, as the game's own camera reset is), and never swept: until then, and for 0.25 s after one that did not take
  (60 ms on still more than 12 degrees, plus the leader's turn rate over the time since the snap's aim, off the
  leader's yaw then: the game moving that camera itself, or the wrong way; 5 s after four in a row), such an error is
  not turned.
- Hits (the tester's camp fight, build/sessions/20261128-025952, on main 718a2080f). Game 1's camera turned 58 degrees
  in 0.2 s while game 2's went 105 the other way with its pitch set to 0, 175 degrees apart; later game 2's camera
  stood 100 to 178 degrees off for 2 s with the free camera's hook not called. Each was swept back at the 180 degrees
  a second cap: the whip. That ZL did it (game 1 locking on to a Bokoblin, game 2 with no target setting its camera
  behind its Link, then locking on to another) is inferred: the session records no buttons; in the scripted hit test
  game 2's camera went its own way in the script's ZL holds and at no hit outside them. And while game 1's Link was
  thrown about, the small puts copied it onto game 2's every tick (63 in 5 s, long puts of 9.3 and 6.2 m): the snap.
  Now each game sends, in follow mode, whether its Link is in a hit reaction (Player component +0xad8 bit 0x20, which
  the Player's reaction selector keeps its pick by; twelve node enters in the lifted code set it, as many as the
  selector has reactions besides None, so one per reaction is inferred, and the hit test checks that every life lost
  falls within one; NetState flags bit 19) and its camera's mode (bits 20 to 23, `input_camera_context`, for the logs
  only: it says the free camera while game B's own lock-on holds the free camera's hook off). The bit missed throws
  (follow-hit-new1: game B's Link, hit with it clear, flew 12 m), so a life of 4 or more lost counts for a second after
  it too (bit 24; burning and arrows take 1 or 2 without a throw; forgotten in a load, so a save with less life is no
  hit); the Link's ragdoll state and its animation's ragdoll flag, read for enemies, never set at the Link's throws and
  are not used. The bit cleared after every reaction measured (16 in follow-hit-new3 and new4, 0.1 to 1.5 s), and a
  shield raised with no hit left it clear (new4's guard hold). The store that clears it was not found: no masked store
  of +0xad8 in the lifted code drops 0x20 (its writers in main+0x23e0000..0x2402000 and the selector's code set or drop
  other bits; the two R75 named clear other bits), so it may go through a pointer or a whole-word reset not read. So a
  safety net only, for each Link apart: its bit counts until 10 s after the later of its last rise and that Link's last
  life lost of 4 or more (chip damage, a burn's or the Gloom's, renews nothing, so it cannot keep the follow off),
  then not until it clears; a hand's hold or a knock-down with its stand-up is well under that. (A 3 s cap,
  b5c2b682b's review, would have brought the puts back on a Link still held or lying down.) The two Links' rises and
  losses are forgotten with the life, at the follow's waits, in a load and with no Link. While either Link reacts and
  0.3 s after, nothing is put; a gap of 1 m or more then is closed by a long put.
- Known limits (not fixed): a reaction held over 10 s with no loss of 4 or more (a Like Like's swallow) has its puts
  back after 10 s. In `follow_check.py --hit`: B's own lock-on starting within a snap's 60 ms check can fail the
  "snap not held" rule; that rule is not judged when B has no sample 0.5 to 0.7 s after the snap; the wrong-way rule
  judges only snaps whose needed turn is 45 to 150 degrees (nearer 180 the sense is not plain); and a leader whose
  states stop coming (its frame stamp not moving) reads to the follow as a camera held where it was.
- Open: game 2's own lock-on on another target still points its camera there while it lasts (the two games' lock-on
  targets are not shared; 19 sample pairs in follow-hit-new2). A ZL press with nothing to lock on turns game 2's
  camera behind its Link over about 0.4 s, and a snap made in that turn does not stay: it is tried again 0.25 s on. The
  long put after a reaction is often taken back by the game at once. In follow-hit-new6 this was 40 of the 44 times
  B's Link moved over 9 m/s: put onto A's once a second through two holds (from world 26.0 and 31.2 s), then thrown
  5 to 9 m back at 40 to 90 m/s on the next sample. Both are read in "Two open items read" below; the fixes wait for
  the tester's hand play.
- Open: the script clocks in step (`TOTK_COOP_TEST_SCRIPT_SYNC`, `coop_sess.c` `script_sync_tick`) can still start
  apart. Each game picks the first whole 2 s on the counter 0.5 s after it saw every game in the world, and two such
  moments 35 ms apart fell either side of a mark (follow-push10: A saw it at 3587.493 s and took 3588, B at 3587.528 s
  and took 3590; the check voided the run). The fix is for the leader to pick the mark and send it; a follow-up.
- It waits (and says why in the log, once each change) while this game is in a menu or a load, while the pad moves
  only the game in focus (F9; `input.c` `input_pad_focus_only`), while either Link is in an event or rides, and while
  the leader's state is old or in another map.
- While the leader rides a horse or a Lynel (or sits in an eater's mouth) B stands by (`stand_by`; built 2026-11-29, not
  compiled, not run). Its Link sits on no mount (`coop_mount.c`, the ride hook, while it follows), is not put, takes no
  hit, and its pad moves only the camera and opens the menus (`input.c`). Over 20 m from the mount it is put on the
  mount's own trail, 6 m or more behind it, at most once a second, so B's window goes on showing the ride. The leader's
  stand-in is shown while it rides, however near. When the leader gets off, the follow goes on: over 6 m, one long put.
  Riding along was not taken: B's Link would be put on a moving back 50 times a second, and it took the Lynel by touch
  18 times so in the hand play of 2026-11-29, where both Links had mounted it with one press of A.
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
- **The pitch** (the tester, 2026-12-18: game 2's camera looked nearly straight down while game 1's looked level).
  The follower's free camera is tilted towards the leader's pitch too, by half the difference a frame, at most 90
  degrees a second, within the camera's own limits (`coop_follow_orbit_pitch`, the same hook as the yaw). Both
  pitches are read from the camera query, as the yaw is. Which way the free camera's pitch tilts that reading is not
  read from the game: the follower probes it (0.4 s one way, kept if the difference shrank, else the other way),
  logs the sense found, and probes again if the difference then stays over 45 degrees for 1.5 s. Neither the yaw nor
  the pitch is turned while ZL is held, read at the camera hook's own call as well as on the tick.
  **Off since the first play (2026-12-18, `PITCH_FOLLOW` 0 in `coop_follow.c`)**: the probe kept a sense that turned
  game 2's camera away from game 1's, down to its -89 degree limit at 90 degrees a second while game 1's stayed near
  -10; there the yaw reads none, so the yaw follow stopped too. The pitch has to be read in one convention in both
  games (the hook's own orbit pitch sent, say) before it is followed again.
- **Side by side** (the tester, 2026-12-17: see both Links, the second a bit off to the side). The follower's Link
  stands 1.5 m to the leader's right: the right as the leader's camera looks (from its eye to the leader's Link), picked
  at each put and kept in the world until the next, so turning the camera moves neither Link. It is put back there once
  1 m off (level) or 3 m up or down, 0.6 m above the higher of the two Links' heights, since the spot's ground is not
  read, and only at a spot inside the world (else onto the leader). A long put still goes onto the leader's own place; after it, and after puts beside it that did not stay (a wall,
  a ledge), and after two puts in a row for the height alone (the spot off a ledge: a put into the air reads as
  taken), the side is off and the follower stands on the leader as before, until the leader has walked 3 m on. The
  first put after a camera turn moves the follower to the new right, up to 3 m across. Not yet played.
- Each game hides the other player's stand-in only while it stands within 0.4 m of its own Link (`coop_players.c`
  `standin_eaten_hide`): with the side off the two Links are one place, and the stand-in would show a second Link in
  the first. Beside each other, both Links and their names are shown.
- Every 5 s the follower logs its corrections, the largest gap before one and the camera's largest yaw error.

## Two open items read (2026-11-28; Ghidra and the hit runs' records, no runs)

Each claim says how it is known: [read] from the code, [records] from follow-hit-new2 to new6, [inferred], [open].

### The long put taken back after a hit

- **What the records show.** The put lands: the next sample has B's Link at A's place. Then the Link slides back the
  way it came, 4 to 6 m in the first 0.1 s, and then on at a decaying 10 to 20 m/s for 0.3 to 0.8 s. It ends past its
  old place, not on it: 2 m past in new6's first hold (z 527.2 against 529.2) and up to 6 m past in its second. So
  something pulls the Link, rather than the game putting back a place it kept [records]. Of the 17 long puts by the
  table's rule (B onto A within 1 m from 2 m or more away), 8 were taken back and 9 held:
  - new3 1 of 2 back, new4 1 of 5, new5 2 of 2, new6 4 of 6; new2's 2 held.
  - Neither B's own lock-on (the free camera off in its ZL holds) nor the stand-in contacts the veto refused tell the
    two apart. Every put taken back came within 10 s after a hit on one of the Links. But so did puts that held, 1.3
    to 3.4 s after a hit of 46 to 55 [records].
- **What the put does to a Link.** ForceSetMatrix (main+0x45ce70) [read, Ghidra and research enemy/gaps R57, R70]:
  - It first calls the vtable +0x30 of `[[[actor+0x228]+0x50]+0x90]` (not read).
  - It ORs 3 into Ctl+0x188 (Ctl = `[[[actor+0x228]+0x50]+0x20]`). The calc's warp handlers then warp every entity
    body set and the Ctl+0x160 list (bit 0, main+0x269b88), and the sensor sets (bit 1, main+0x267504).
  - It sets bit 2 of +0x18 on each entry of `[[Ctl+0x158]+0x118]` (main+0xd1010c), a list not identified.
  - When the character controller P = `[[Ctl+0x10]+8]` has the main body as its body (P+0x18), it calls P's vtable
    +0xc0; otherwise it calls SetTransform on the main body.
  - For the vtable main+0x392b7d8, seen on the camp enemies' controllers, +0xc0 is main+0x27820. That calls
    SetTransform on the body, then +0x248 (main+0x27860), which tells the controller's two extension lists of the
    teleport: `[[P+0x50]+0x28]` through each one's +0x40, and `[[P+0x50]+0x38]` through +0x50. That the Player's
    controller has this vtable is inferred.
  - Whether the ragdoll's bodies are among what the warp handlers move is not read [open]. It decides the inference
    below.
- **The Player's ragdoll is not told by the controller.**
  - The Player has an external `CharacterExternalPlayerRagdoll`. Its nodes find it by name in a different list, the
    holder's `[[Ctl+0x10]+0x58]` (count +0x50). main+0x2410290, 0x24105f0, 0x2410918, 0x24109ec and 0x2410bcc look
    it up there [read].
  - Its byte +0x138 bit 0 reads as "in the ragdoll" [inferred from its uses]. In main+0x2410bcc (the rolldown node:
    it reads the actor's speeds +0x320 and +0x32c and plays PlayerRolldown) the roll runs while the bit is set and ends
    5 calls after it clears [read].
  - main+0x24105f0 keeps bit 3 of the Player component's +0xadc ([comps+0x3a8], the word after our reaction bit's)
    set while the bit is clear and clears it while the bit is set [read]. That would be a cheaper sign, if that node
    runs whenever the ragdoll does [open].
  - The Player's ragdoll reaction node (parameters bound at main+0x242317c: DownTime, IsCctFollowRagdoll,
    OnGroundCounter, RagdollReactionParam, IsForceDown, ...) passes IsCctFollowRagdoll into the ragdoll start
    (main+0x187bfc4, which hands it on to main+0x1bddcb0). A `CharacterUpdateFollowRagdoll` exists by name [read; its
    code not read].
- **The leading candidate** [inferred]:
  - In a reaction that ragdolls the Link, its controller follows the ragdoll's bodies. If the put does not move
    them, the ragdoll left behind pulls the Link back, and the put holds once the Link has stood up.
  - The reaction bit 0x20 clears before that, so the 0.3 s settle is short of it. This fits the slide's direction,
    back the way it came.
- **What does not fit yet:**
  - The second hold's first put (new6, 31.15 s) started 3.3 m from A, and the Link ended 9.4 m off. A pull to the
    old place would have ended near 3.3 m.
  - new6's first taken-back put (26.01 s) came 1.3 s after a hit of 4 that moved B's Link only 0.8 m. Whether that
    hit ragdolled it is not known [open].
- **Other candidates, not ruled out:**
  - Pushes from what stands at A's place in B's game. A's stand-in is there, and a character's pushes bypass the
    pair filter the veto uses (facts/engine.md 6.5).
  - The put's jump becoming a velocity at actor +0x320 (facts/engine.md 6.4), which the rolldown node reads.
- **One logged line would tell these apart.** At each long put and for 0.5 s after, log:
  - the ragdoll external's +0x138 byte (found by name as the nodes find it);
  - the stand-in's distance from the put's place;
  - B's velocity on the next frame;
  - whether the put held or was taken back.

  Not run.
- **Fixes, if that line shows the ragdoll, for after the tester's play.** Both are unbuilt.
  - (a) Hold the long put while +0x138 bit 0 is set: a read each tick, no write to the game.
  - (b) Move the ragdoll with the put: the game's own node `OneShotRequestWarpRagdollRigidBody` (its name function
    main+0x256d754) warps it, but its code is not read.

### Game B's own lock-on

- **What B's camera aims at.**
  - The lock-on camera's step (`LockOn / Target`, main+0x23d7140; `mouse_direct.c` turns its offset) aims along
    +0x338 minus +0x344 of its base object, a target point minus a look point. The base object is the step's
    param_1[4], whose +0x420 is the stick `mouse_direct.c` reads. The stick only adds the offset +0xbc, which the step
    limits and lets return [read].
  - Who writes +0x338 is not found. facts/engine.md 12.3 already has the camera's target open [open].
- **Where a target is offered.** Each lockable actor has an attention sender ([comps+0x130]) with one "not offered for a
  reason" byte per client type at +0x24 + type. For a Bokoblin the LockOn client is a 180-degree fan, 20 m, with line
  of sight. The game's setter is main+0x4e603c (sender, reason bit, client type, offered), which also marks the
  clients' records [read] facts/enemies.md 12.2. `coop_enemy_copy.c` (`attn_owner`) already sends the owner's bytes
  to the copies.
- **Where the Link's pick is held.** The Player's [comps+0x128] holds a target list (main+0x1b26edc: state +0xe8 2 or
  3, entries at +0x60, under a mutex at +0x78), and the Earthwake shoots at its first entry [read]. That it is the
  attention receiver, and that its entry is the lock-on target, are guesses (facts/player.md 7). How ZL chooses among
  several offered senders is not read [open].
- **One logged measurement would settle it.** During the hit test's ZL holds, log [comps+0x128] +0xe8 and its first
  entry's actor in both games (read only). That says whether this is the pick and whether the two games pick apart.
- **Options, with what each costs** (none built):
  1. **B takes A's target.**
     - How: A sends its target's enemy id (the enemy sync's Enid, one field in NetState). In B, every other sender near
       B's Link gets a reason bit of ours on its LockOn client (main+0x4e603c), so B's ZL can lock on to that one alone.
     - Needs: the pick's read above.
     - The enemy sync carries these bytes, so the bit must be kept out of it [read: `coop_enemy_copy.c`].
       - On an enemy B's game owns, `attn_owner` sends all 0x40 bytes whenever they change, so a bit of ours would
         also end A's lock-on on it. It must be masked out of what is sent.
       - On a copy, `attn_copy` sets every bit that differs from the owner's back to the owner's value, for types 1
         and up. So ours would be undone unless that compare leaves it out. Type 0 is not carried at all; its log line
         calls it lock-on.
     - When A has no target, every sender is masked: as option 2 for that press.
     - Gains: B's ZL then picks the same enemy if it passes B's own fan, range and sight. B stands at A's place with
       A's camera yaw, so it usually does [inferred]. Both Links then strafe, hop and face around one target, and
       the cameras agree.
     - Not covered: a target the enemy table does not hold (an animal, an object) falls to option 2 for that press.
  2. **B's lock-on off while following** (the reason bit on every sender in B's game).
     - Cost: the cheapest, with no target to read. The same masking from the enemy sync as option 1 is needed.
     - But B's ZL then becomes "ZL with nothing": the camera turns behind its Link (about 0.4 s, the snap's retry
       above). On one pad the same stick then strafes A's Link (LockOnMove) and runs B's, and a jump is a side hop
       or a backflip in A but a plain jump in B. The small puts would correct B through every lock-on of a fight.
  3. **Camera only.** While B's camera is in its own lock-on, turn the step's offset toward A's yaw at
     `mouse_direct.c`'s LockOn sites (main+0x23d75b4, 0x23d75c4).
     - Cost: the sites are known.
     - But the game limits that offset and lets it return, so it cannot hold a large difference. The Links still
       move around two targets.
  4. **As now.** The snap puts the camera right once B's lock-on ends; the Links part while it lasts.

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

The hit test: `follow_test.ps1 -Hit` (both games on `tools\coop\follow_hit.txt` in step: the camp save, a run into the
Bokoblin camp, standing there while it fights, ZL held 2 s of every 5 with a swing) and `follow_check.py --hit`: no put
of B's Link while either Link is in a hit reaction (the records' `react`; in an older game's records, 0.5 s after each
life lost) and no small put in the 0.3 s after one; no whip: B's camera 45 degrees or more off A's on two samples in a
row while the follow turned it between them by its capped turn; no hold: B's camera 45 degrees or more off for over
0.6 s while B followed and its camera was the free one, whatever the follow did (the record's `free`, the count of every
call of the free camera's hook, rose; flat, B's camera was in a mode of its own, its own lock-on: reported apart. Not the
record's `ctx`, which says the free camera while B's own lock-on holds its update off, follow-hit-new3. Records from
before `free` are judged by `hook`); no snap the wrong way (B's camera turned against the 45 to 150 degree turn that would have put it on
A's at the next sample); and no snap the follow judged not to stay (`snapbad`) with B still 45 degrees or more off
0.6 s later. It reports, not judges, the gap
after each reaction, throws outside every reaction (a Link over 9 m/s) and the reaction bit in the guard hold (ZL from
2 to 5 s of the script, before the camp notices; the record's `hands` shows the shield). `tools/coop/follow_doctor.py`
makes, with no game, doctored records of the judged cases from new3's and new4's, checks each and exits 1 when a
verdict is not the one expected: B held 100 degrees off for 1.5 s with the free camera running and the follow turning
nothing (fails), the same in a mode of its own (passes), a reaction bit held 6 s with no put (passes) and with one put
4 s in (fails), a snap the wrong way (fails). It needs those two runs' records (build/ is not in the repository). On the
tester's records it fails (puts in 38 of 48 hits, 10 whips), and on 1948b89ac in follow-hit-old2 (puts in 10 of 11
hits, 2 whips; game B's camera off in a mode of its own for 30 sample pairs, in the ZL holds). With the fix, follow-hit-new3 passes: no put in
any of 7 reactions, no whip, 4 snaps (all stayed), 18 sample pairs off in B's own camera mode; the long put after the
reaction at 26.6 s was taken back four times and stood 4.5 s after it. The walk with the snap, follow-push8: PASS, level
within 0.13 m, yaw within 1.13 degrees, one snap (131 degrees, at the opening, before the walk). After the review of b5c2b682b
(the life sign as its own bit 24, the bit's 3 s cap, the snap counted per leader state, the hold and wrong-way checks):
follow-hit-new4 passes, no put in 9 reactions or their settles, no whip or hold (no snap was needed: the camera was not
exercised there); in its guard hold game A's shield was in hand and the reaction bit clear at all 24 samples, so a
raised shield without a hit does not set it. follow-push9: PASS, level within 0.23 m, yaw within 1.03 degrees, one snap
(131 degrees, at the opening; it stayed). On 911cea075 follow-hit-new6 passes (no put in 5 reactions, no whip or hold, one snap of 153
degrees that stayed); its walk follow-push10 was void (the scripts' start race, open items), and the walk again,
follow-push11, passes: level within 0.26 m, yaw within 1.60 degrees, one snap (131 degrees, at the opening; it stayed).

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
abilities, climbing, gliding, riding (it waits) and fast travel (a put after it). The other player's name tag is not
drawn while its stand-in is hidden (since 2026-12-01; `coop_players.c` `players_publish`).

## The follower's Link takes no hit (2026-11-28)

This replaces the hit pauses, the 10 s net and the long put after a reaction described above: they are out of the code.
While it follows, the follower's Link takes no contact and no blast (`coop_follow_shields`; `coop_contact.c`
`contacts_filter`, `blasts_filter`). The leader's Link is the one hit. Its pad had no ZL either until 2026-12-18; now it
keeps ZL (the tester: "follow mode doesn't copy ZL presses"), so it shields, strafes and locks on, and while ZL is held
and 0.3 s after, the follow turns neither its camera's yaw nor its pitch (`coop_follow.c`, `ZL_HOLD_NS`). Not yet
played. Nothing of this acts while it waits (a menu, a load, an event, F9) or with follow mode off.

`follow_test.ps1 -Hit` is judged by `tools/coop/follow_together.py`: how far apart the Links and cameras were. The old
`follow_check.py --hit` judged the pauses and passed follow-hit-new6, where the Links stood over 1 m apart for 48 % of
the fight. One run, build/follow-nohit1 (a Bokoblin camp, 38 s, 5 hits on the leader's Link): 0.0 % over 1 m, 0.5 m at
most at the record's 10 Hz, no long put. The tick's own report has gaps of up to 1.7 m before a put while the leader's
Link is thrown.

Blasts: the list's bit is honoured for every actor, as the one function that reads the list (main+0x1cd16c4, by
main+0x190415c) skips the node; 51 bomb blasts on the follower's Link are in the plays of 2026-11-29 and 30. A contact
list does carry entries the damage step passes over, those whose byte +0x0a is 1 or 2 (main+0x1cd0c80); they go with the
rest. Not read: what else looks at those. Elements and grabs come by neither list.
