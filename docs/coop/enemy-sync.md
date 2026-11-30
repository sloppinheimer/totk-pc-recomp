# The enemy sync, as built

This page says what the enemy sync does now, read from the code on `main` (2026-11-17). The plan for
where it goes next is [PLAN.md](PLAN.md). The older design and spec pages were removed on 2026-11-17 (their game facts are in
[facts/](facts/README.md); the pages themselves are in git history, commit 2604efb8); a "B.NN" or "S n.n" in a code
comment names one of their sections.

Code is cited as file and function. "Not confirmed" means the code says it but no run or play session that this page
could check shows it.

## In one paragraph

Every enemy that two games both have is run by one game, its **owner**. In every other game the same actor is a
**copy**: the game's own actor of that enemy, with its thinking switched off, put each frame where the owner says, and
given the owner's animation commands. What the owner's enemy does to the shared world (dies, drops loot, shoots,
throws, picks up) is done for real in the owner's game and replayed or carried to the copies. A player's blow on a copy
is decided in that player's game, and the life it took is sent to the owner. The owner changes when another player
comes nearer, strikes the enemy, or the owner leaves, loads or pauses.

## Files

| File | What it holds |
|---|---|
| `runtime/coop_enemy.h` | Shared types: `Enid`, `EnState` (what STATE carries), `EnCell` (per actor), `En` (per entry); message numbers 60 to 89. |
| `runtime/coop_enemy.c` | The table, identity, ownership, the reliable messages, peers, the record, and the order of phase 0. The kinds list (`kind_of`). |
| `runtime/coop_enemy_hooks.c` | The entry hooks: `coop_enemy_shared` (actor calc and action request) and `coop_enemy_hook` (every other `COOP_HOOKED_EN` address). |
| `runtime/coop_enemy_copy.c` | The copy switch (`en_copy_hook`), placing and animating copies (`en_copy_precalc`), STATE both ways (`en_copy_phase0`), equipment, AI memory, attention, the brain hold. |
| `runtime/coop_enemy_hit.c` | Life, hits, death, tombstones, the outcome of a copy's blow on this game's Link. |
| `runtime/coop_enemy_shot.c` | Shots (prepare and shoot replayed on the copy), a Shooter put to sleep, the "foreign address" log. |
| `runtime/coop_enemy_fx.c` | Effects started by AI nodes, magic weather, a weapon picked up, the ambient-spawn veto. |
| `runtime/coop_enemy_arm.c` | Attacks armed by AI nodes. |
| `runtime/coop_enemy_pose.c` | Ragdoll poses sent as bones. |
| `runtime/coop_enemy_zstuck.c` | A Gibdo's stuck arrows and weapon, stated by its owner and made or taken over on its copies (ENM_ZSTUCK); each entry knows its Gibdo by address and id (actor +0x10). |
| `runtime/coop_enemy_loot.c` | Drops and thrown weapons noted for the object mirror; kill counters refused on copies. |
| `runtime/coop_enemy_act.c`, `coop_enemy_act_deny.inc` | The action layer (off by default): a copy runs its owner's action, with its node classes denied by list and its calls into engine functions refused (`en_act_refuse`). |
| `runtime/coop_contact.c` | Which contacts of a blow count, and where. |
| `runtime/coop_spawn_sync.c` | Enemies made at run time, made in the other games too. |
| `runtime/coop_mount.c` | Horses and land animals as kinds of this sync (off by default). |
| `runtime/coop_animal.c` | How often a horse's or an animal's STATE goes: tiers by distance, one budget (with `TOTK_COOP_MOUNTS` on). |
| `runtime/coop_check.c` | The mismatch checker's record of what this game shows of every listed actor near a Link (not part of the sync: it reads the game, never the sync's tables). |

## Threads

- **The net tick** (`coop_enemy.c coop_enemy_net`, called from `coop_spawn.c coop_tick` at every gamepad poll, also in
  a menu or a load): peers, join and leave, the reliable messages, offers that end, INDEX, the record.
- **Phase 0** (`coop_enemy.c coop_enemy_phase0`, once a frame at GameDataMgr::calc, outside the parallel actor
  update): binds actors to entries, claims, offers, takes over, reads and sends STATE, fills what copies show.
- **The actor's own update thread** (`coop_enemy.c coop_enemy_calc` -> `coop_enemy_copy.c en_copy_precalc`, and the
  function-entry hooks): reads only its own map cell.

Phase 0 and the net tick hold `en_lock`. Some hooks on actor threads take it too (the outcome, the action owner, FX,
ARM, SHS), and so do this game's blood moon (`en_moon_local`) and the wild-herd hook (`coop_mount.c
coop_mount_herd_hook`).

## Which actors are enemies here

`coop_enemy.c kind_of` takes an actor by the start of its name: `Enemy_Bokoblin`, `_Moriblin`, `_Horablin`,
`_Lizalfos`, `_Chuchu`, `_Keese`, `_Octarock`, `_Wizzrobe`, `_Zonau_Robot`, `_Zonau_Golem`, `_Assassin`, `_LikeLike`,
`_Lynel`, `_Treant`, `_Zombie_`, `_Toby`, `_Giant`, `_Golem`, `_Mogurudo`, `_CaveMaster`, `_Drake`,
`_Zonau_BlockMaster`, `_DungeonBoss_`, `_Ganondorf`, `_PhantomGanon`, `_Kohga_`, `_MiddleBoss_`, `_Sandworm`,
`_CDungeon_`, `_Bee_Swarm` (in the code's words, "every whole enemy"; spec B.32 says what each was seen to do). Weak points, dummies, bullets, tornadoes, thorns, event starters and secret
stones are left out. With `TOTK_COOP_MOUNTS` (on unless `=0`), horses and land animals are taken too (`coop_mount.c
coop_mount_kind`). `TOTK_COOP_EN_KINDS=<prefix>,...` adds prefixes for a test.

## Identity

An entry's id is `Enid` (`coop_enemy.h`):

- A **placed** enemy: its placement hash (`coop_enemy.c en_hash_of`, `[actor+0x370]+0x88`) and the session's **life
  number**. The life number starts at 1 and rises by one at each blood moon (`coop_enemy.c en_moon_local`,
  `moon_apply`; MOON tells the others). A moon drops every tombstone, resting record and entry of the life before.
  A game told of a moon less than five minutes ago does not raise the number again for its own moon.
- An enemy **made at run time**: the key the spawn sync gave it (`coop_spawn_sync.c coop_world_spawn_key`) and the
  marker `EN_RT`.

If two games' actors for one placement have different names, the placement is **unsynced** for the session
(`coop_enemy.c unsynced_set`, UNSYNCED): each game keeps its own.

## The life of one enemy

### 1. Seen

Its first calc (main+0x41bb20) goes through `coop_enemy_hooks.c coop_enemy_shared` to `coop_enemy.c
coop_enemy_calc`, which makes a map cell (`map_touch`) if `kind_of` takes the name. While a session is on, the cell
starts as **NEW** (held); with no session it is **OWN** (the game's own, not synced).

A new actor thinks for up to 30 frames until its interrupt graph has started (`coop_enemy_copy.c en_copy_precalc`,
the `warm` flag). Only then may the switch turn it off. Switched off earlier, it lost its interrupt graph for good.

### 2. Claimed or bound

Phase 0 looks at every NEW or OWN cell (`coop_enemy.c cell_resolve`):

- An entry for its id exists: the actor is bound as **OWNED** (this game runs it) or **COPY**.
- Its placement is tombstoned (it died in another game this life): the actor is put away (`coop_enemy_hit.c
  en_hit_precalc`, the placement's own dead call main+0x195321c, then a delete request).
- Nobody has it and this game runs it (its calc ran in the last 30 frames, its far gate is open, a graph runner was
  entered in the last 90 frames): this game **claims** it (CLAIM, DECL) at epoch 1 (or one above a resting record's).
  A new actor is first held for the session's hold time (`coop_sess_hold_s`, state **HELD**), standing still.

Claims wait after a join or a load (`coop_enemy.c claims_allowed`): 2 s after the load ended, 2 s after each peer was
ready (half a second more for the game with the smaller incarnation), and until each peer has stated everything
(SYNC_END) or 5 s have passed.

An enemy made at run time in this game for another game's announcement is not claimed here for 5 s: its maker
claims it, and this actor becomes the copy (`coop_spawn_sync.c coop_spawn_made_for_other`).

### 3. Owned

Ownership is an (epoch, owner) pair that only rises. `coop_enemy.c en_apply_owner` is the one place it changes: a pair
is taken only if its epoch is greater, or equal with a greater incarnation.

Each frame the owner reads its enemy (`coop_enemy_copy.c en_copy_phase0`, pass 1) and sends **STATE** (unreliable,
the latest per enemy): place, rotation, velocity, life, death word, the animation slots (command hash, rate, the
blend clocks), what each equipment slot holds, what is fused to it, whether it is drawn or put away and shown, the
ragdoll state, the model's hidden mask and looks, the brain verb and target player, the battle-info words, the swift
attack bit, the character controller's move state and velocity (and whether its main body is static), its AI's draws and put-aways (`dp`: a 16-bit word,
two bits per equipment slot k: bit 2k turned at each one, bit 2k + 1 set when the last was a draw), the Liftable's state (`lift`, 0x80 | [comps+0x300]
+0x34 when its +0x30 bit 0 is set, 0x80 | 0 when not, 0 with no Liftable; PLAN.md step 6.2), the attack layer bytes, the
magic weather type, two AI memory bools. A Liftable state change is logged (`coop: en: lift: <name> <id> (run here)`),
so a run shows every lift and throw in the game that made it. It is sent every frame while a player is within 40 m or the enemy moved, for 3 frames after a change,
else once a second. A jump of over 1.5 m in a frame counts as a teleport and is not smoothed.

The target is kept from flickering (`en_copy_phase0`, B.22): a change from one player to another less than 3 s after
the last change is put back, at most every 30 frames together with the owner's choice (`two_choose`). Not between two
players within 2 m of each other (`two_side`): they are one place to the enemy, and the game's own choice stands and is
stated. The battle switch's adopter (main+0x1866bf4) is refused a player who is not the choice (`en_two_adopt_hook`), or,
between players standing together, makes that player the choice (two-player-fight.md section 12).

### 4. Copied

(A copy whose owner's enemy holds the perfect-dodge permission, the limiter's kind-1 list that Ganondorf's and the
Sages' nodes ask for, asks the same permission here while its owner's state says so (EnState.gb bit 2: the owner's
client's +0x34 bit 1, the game's own mark of it held, `coop_enemy_fx.c` "The perfect dodge's permission"), so a Link
here can flurry-rush it; given back when it clears or the copy stops being one, checked every frame at phase 0; an
entry whose actor is gone is only freed, as the game's teardown gave it back.)

(A Sage copy, `coop_sage.c`, is no actor of this sync, but the same hook turns its runners, its action request and its
node ticks away, `coop_enemy_calc` empties its brain from its first calc, and the hook on main+0xd3438c refuses its
follower registration: docs/coop/sages.md.)

A copy does not think. `coop_enemy_copy.c en_copy_hook` turns away its behaviour-graph runners (main+0x50b404,
0x2beb80, 0x42e0c8, 0x44ff30) and its action request (main+0x50ad74), and refuses any node tick (main+0x1920) on its
thread. `four_writes` empties its interrupt graph's runner before each calc. Its main body is made static.

Before each calc, `en_copy_precalc`:

- **Place.** Phase 0 picks the two states around T, the time this game shows that owner at (`coop_sess_clock`), and
  interpolates (Hermite on place, normalised lerp on rotation). With no later state, the newest is held. States and T
  are on the frame stamp, which goes on by the game's own step each frame and is pulled toward the performance counter
  (`coop_sess_phase0`; `TOTK_COOP_WALL_STAMP=1` gives the counter as before), so a copy moves by the game's step as the
  world around it does. `put` writes
  the matrix (COOP_FORCE_MATRIX) and the actor's own transforms. The clocks then run on from the newest state at its
  stated rate (a standing enemy is stated once a second), except a slot whose clock stood between the two newest
  states (same command, play and controller, under 0.05 units in 20 ms or more): the owner's game held that clip
  still (its own LOD of a far enemy), and the copy's is shown at the stated clock (PLAN.md step 6.1's plateau run).
  Run on, a clock moves at the pace its owner's game moved it (`slots_pace`: each frame's clock step against the
  stated rate's, averaged over 16 frames, stated in the slot's `pace` byte): that game may step a far enemy's clip on
  some frames only, its rate staying 1, and the seventh survey's Keese copy, run on at the stated rate, went 15 units
  ahead each second (`TOTK_COOP_EN_TEST_SKIP=c` leaves it).
- **Animation.** `slots_apply` plays the owner's command in each slot by the game's own play request (main+0x4dc628)
  when it differs, at once; a command the slot did not take (read back after the play) is asked again 12 frames later
  at the soonest. Clocks more than 1.5 units behind or 3 units ahead are written, and since PLAN.md step 6.2 the slot's clip nodes go with
  them (`nodes_follow`): each active node of the slot (the list at [G+0xf8], the node records at [S+0x178]) has its
  time, its time before the step and its time played moved by the jump times its speed, at once for the clip in
  hand and for 3 frames after a play, whose nodes the next update makes; on a copy also for the 3 AS updates (G+0xd8)
  after a play or after 6 frames or more with none (its own game's stand, a park), whoever played, so a node made only
  at the first update after a stand is put at the clock written meanwhile (before, the Fort Talus's copy drew
  RepairArm_R 50 units behind its clock after its game's pause, its bones 2.3 to 3 m off: moves-r2 Golem_Fort_D,
  `coop_enemy_copy.c` "A play's nodes in a copy whose own AS stood"); back as well as on (a hand-over's old owner
  runs ahead, a loop's wrap writes a clock back across the clip), never below 0, never past a node's length, not a
  node that is not stepped (`TOTK_COOP_EN_TEST_SKIP=n` leaves them). A clip's attack events follow those node times,
  not the written clock (facts/enemies.md 5.3), so without it a copy that joined a clip late armed the clip's window
  counted from its own start. A new play of the command a slot already has, the owner's clock falling more than 6
  units under the same command (a clip's own run never lowers it: its controller clock runs on to 1e6), is played
  again on the copy (the request's ignore_same 0), so the clip and its nodes start again with the owner's: written
  back alone, the clock went to the start and the nodes stayed at the clip's end, and the Talus's repeated slams
  armed the first pass only (the fifth survey). Not under hold, nor at a copy's first state
  (`TOTK_COOP_EN_TEST_SKIP=p` leaves it), but for one exception: in each slot's first state within 30 frames of this
  game giving the enemy up, the same command with the new owner's clock under this actor's own by 1 unit (its clip
  stood at the change) or by 6 (it moved) is a new play too (`EnCell.give_on`, set in `coop_enemy.c`
  en_apply_owner). And at any state, a fall of more than 1 unit after the owner's stated clock stood 0.25 s under
  that command (`EnCell.was_moved_ns`) is a new play: a parked clip that its owner's AI plays again from 0 fell by
  less than 6, read as a copy ahead, and the catch-up held the copy at rate 0 until the owner passed it (Insect_H
  effb34b6 in the survey's build/beh-e1b-two-hand: its owner B's Wait stood at 2.66 for 2 s, then B played it from 0,
  and A's copy stood 14 frames). A slot 1 or above that its owner stated empty in two shown states running
  is removed on the copy by the game's slot removal (main+0x2934934, as the AI's node calls it): an AI node empties a
  partial slot, and the copy, which runs no AI, played the constructs' `Mat_EyeOff` on for 20 s and more
  (`TOTK_COOP_EN_TEST_SKIP=e` leaves it). A copy behind by more than half a unit is caught up by up
  to 10 % of the rate; one ahead by more than half a unit has its next step cut so its clock lands half a unit ahead
  (the rate down to 0, never below), so an owner's clip that stands (hit-stop) holds the copy's too (research R34 4).
- **Clip kept playing** (`clip_drive`, first in `en_copy_precalc`, PLAN.md step 3 part 7 and step 6.1). The calc
  may skip AS_update (main+0x432fa0) for a copy; AS_update adds 1 to G+0xd8 on every run (G the animation player).
  The mod acts for a copy within 40 m (horizontal) of any Link shown here in two states read at the calc's entry:
  the reduced body (actor+0x3fc bit 0 or 1), and the 0xc4 pause masks of actor+0x3fc without the exemption of
  `[comps+0x88]+0x20` bit 4 (not the IsAS mask, bit 18) once they have held 0.25 s by the PC clock (a reading after
  0.1 s without one begins the hold anew), so a hit-stop is left to the game. Then, when the count did not move since its previous calc entry, one AS_update call from the mod, with s0 =
  the calc's dt ([x1+4] of the calc's argument, or [[main+0x395da70]+0x10] when actor+0x5ac bit 0) times AC+0x98 (AC =
  [comps+0x40]); not when G+0x126 & 6, where AS_update returns at once. G+0xe0 is set to 1 when it is 0, and the
  arm poll (main+0x42ec98) is made when the SensorHit's byte +0x22 has bit 1. With `TOTK_COOP_DEBUG=1` a line a
  second per copy (`coop: en: clip:`) gives the runs, the mod's calls, the calcs in each state that second and the
  words the calc's gates read.
- **A lift left over** (`lift_let_go`, after `clip_drive`). A copy whose Lifter ([comps+0x308]) is found holding
  (phase +0x98 2 or 3, a valid reference +0xc8) is asked to let it fall, once a second while it holds,
  main+0x1ba756c(lifter): a lift made while this game ran the lifter outlives the hand-over that made it a copy, and
  kept the held enemy's copy in its hand against its owner's states (PLAN.md step 6.1's plateau run). What consumes
  that request is not read (research enemy/gaps/R20-lifter-state 6.2); the line `coop: en: lift:` gives the phase,
  reference and release mode before and after, and a copy's Liftable state (+0x34: 2 to 4 bound, 6 thrown) at each
  change. Read since (PLAN.md step 6.2): the release block of the lifter (+0x168 to +0x1b0: mode +0x174, throw type
  +0x178, vector +0x1a0) is copied into the held body's Liftable (+0x120 to +0x168; mode +0x12c, throw kind +0x130) by
  the start of the Liftable state that follows a bound one (main+0x1ce015c), in the held body's own calc; what ends the
  bound state on a fall request is still not read.
- **No lift of a copy by this game until it is handed here, and none by a copy** (`en_copy_hook`, PLAN.md step 6.2). The lift check main+0x1ba6dec(lifter,
  &body, reference, by purpose), which every lift entry makes first, answers false when the body is an enemy that is a
  copy here, whoever the lifter is, and when the lifter ([lifter+0x18]) is a copy here; the entry then writes nothing,
  as for a body that cannot be lifted. Logged
  (`coop: en: lift: the lift of ... refused`). The body's owner's game never lifted it: in step 6.2's
  plateau run a Moblin game B ran lifted B's copy of a Middle game A ran, held it 15 m off its owner's place and threw
  it. A lift with lifter and body run in one game is left to the game; the other game sees the body only by its
  owner's states. **A copy body is handed to the lifter's game at the lift** (PLAN.md 6.2's design item): its setup
  is let through, the body's owner is asked for it (ENM_LIFT) and offers it as a hand-over does, and by the lift itself
  the body is this game's; one still a copy then is refused and the lift module cancels its setup. No hand-over by
  distance while the body is lifted, carried or thrown.
- **A thrown copy's attack** (`lift_let_go`, PLAN.md step 6.2). A copy whose Liftable is in the thrown state (6) while
  its owner states a Liftable that is not (`show_lift`, from STATE's `lift`, taken only as 0x80 | 0 to 15) has its
  thrown attack ended once, by the game's own main+0x1ba5718(liftable), the call the thrown state's end makes. The
  thrown state arms that attack once at its start (attack type 0x17 in the body slot of the SensorHit, main+0x1ba555c)
  and only its end takes it off; its update marks it done when the body's physics reports a contact (that this is the
  landing is inferred). A copy's game threw the
  body before a hand-over (or, before the lift check above, its own lifter threw a copy), its new owner's was never
  thrown, and (a guess: the thrown interrupt and its rigid-body
  mode left with the new owner's word) the copy never found its landing: it struck that game's Link seconds after it
  lay still (step 6.1's plateau run). A copy left thrown whose owner's Liftable is thrown too or not stated is logged
  and left. The state is left to the game; `coop: en: lift:`
  gives the owner's state, the throw kind and the +0x114 gate.
- **Life and death.** `coop_enemy_hit.c en_hit_precalc` (below).
- **Equipment.** Every 16 frames phase 0 compares what the copy holds with what the owner's enemy holds. After three
  differing looks (at the first within 2 s of the owner's game saying its enemy picked up a weapon, ENM_PICK: in the
  first step 4a run a re-picked sword reached the copy 2 s late), a thing the owner does not hold is deleted, and a missing one is made by the game's equipment create
  (main+0xaf100c), at most once in 2 s and twice per slot, tried again 10 s after the last try; the log line of each
  create shows the equipment user's create-failed bit (+0x4600, 0x200000000000) before and after. A thing with the
  wrong fused attachment is let go of and made again, twice per slot, again 10 s on. No attachment is stated or
  compared for the bow (slot 3): its link holds the nocked arrow while the owner aims. Draw and sheathe follow the owner's AI by event (PLAN.md step 6.2): in the owner's game each
  call of main+0x4f59ec(equipment user, slot, 1 draw | 2 sheathe) from OneShotEquipmentUserRequestChangeState (the
  call returning to main+0x25260ac) on an enemy run here, not the sync's, raises a sequence (`en_dp_owner`, from the
  hook at main+0x4f59ec), turns its slot's bits in STATE's `dp` word; the copy makes the same call once for each slot
  whose bits changed, with the mode the draw bit says (the first word it sees is only noted: those came before this
  game showed the enemy). Until the fifth survey the word held only the last call, a sequence with its slot and mode,
  so of two in one frame the copy made one: the Lynel's new owner drew slots 0 and 4 at each take-over and the copy
  drew slot 4 only. A draw and a put-away of one slot between two states the copy shows leave it with the last. Until step 6.2 this
  compared the state byte +0x4620 + slot, which holds only for a moment, and made none of the survey's replay
  families' draws. A copy whose owner's actions the layer runs (`en_act_runs`) follows the word too, and its own Drawn
  and Sheathed actions' call (from OneShotEquipmentUserRequestChangeState, returning to main+0x25260ac) is refused
  (`coop_enemy_act.c en_act_refuse`), so it draws once. Those graphs make the call only on a graph tick that sees the
  clip's one-frame AS trigger (`QueryASGetTriggerEvent`), and a copy's graph ran 8 or 9 times a second: in the seventh
  survey the Bokoblin_Boss camp's Guard_Middle copies drew and put away none of their owners' four, and in the fourth
  two came 0.85 and 0.98 s late (`TOTK_COOP_EN_TEST_SKIP=w` leaves it to the action, logging "equip: step 5: ... left to
  the copy's own action"). A copy's first shown word is noted, and each slot the word has drawn whose last call in this
  game (`dp_here`, every call here whoever made it) was no draw is drawn then, if it holds a thing: the seventh survey's
  Boss_Middle owner drew its horn 0.17 s before the copy's game made the enemy, and its copy made no draw for 2.9 s
  (`f` leaves it). A copy's replay calls turn its own word too, so the word it states after a take-over is its last. The slot's shown byte follows the
  owner's, except for the action layer's default names (PLAN.md step 5 item 6): the draw and put-away write it (the
  replay's since the seventh survey, their own Drawn and Sheathed actions' before), and each write the replay would make is logged ("equip: step 5: the copy ...'s slot k is shown, its
  owner's hidden: not written"). A drop is told at once (EQUIP) and the copy lets go at once. The copy's thing is deleted as this code's
  own delete (`coop_players.c coop_deleted_here`), never told to the others as destroyed: told, the owner's game
  destroyed its own dropped loot of that key. So are a thing a copy threw, once it rests (`coop_enemy_loot.c
  en_loot_phase0`), and this game's object another game's enemy picked up (`coop_enemy_fx.c`).
- **Throws.** When the owner's enemy throws (EQUIP, thrown), the copy makes the same throw with the owner's request
  (main+0x1b73be4). The thrown thing in this game is this game's own; it can hurt this game's Link. It is deleted once
  it rests (`coop_enemy_loot.c en_loot_phase0`).
- **Shots.** `coop_enemy_shot.c en_shot_precalc` replays the owner's prepare (main+0x1bf9af8) and shoot
  (main+0x1bfbc44) on the copy's own Shooter record of the same key and index, at T. The 0x1980-byte request block
  travels with its zeros squeezed out; the bone name a prepare holds the shot at travels as text.
- **A Shooter put to sleep** (B.36): `en_shs_precalc` makes the owner's calls of main+0x1bfa698, 0x1bfa87c and
  0x1bfa4e0 on the copy's Shooter. Those hooks were registered with a wrong address until commit 6287624e; this replay
  only started running then. Not confirmed in play.
- **A recalled projectile** (`coop_enemy_shot.c`, ENM_RECALL 117, latest-only): Recall on an enemy's thrown rock or shot
  runs only in the caster's game. That game states the rewound projectile's record and pose while it is rewound
  (`coop_rewound_here`, coverage2's) and for 3 s after while it flies back. Every other game drives its own projectile
  of that record to that pose with the object mirror's put (`coop_players_follow_pose`). In the caster's game the recalled
  projectile's hit on a copy enemy is this Link's blow, sent whole; before, `contacts_filter` took it out as the enemy's
  own shot. A projectile driven on another game's recall takes no hit of its own. Counted ("recall:" lines). Built, not
  run.
- **A copy's pool in step** (`coop_enemy_shot.c slot_grow`): a Shooter slot's byte +0x34 is how many of its records
  are in use (the Shooter's loop main+0x1bf7fe0 walks records 0 to min(+0x34, +8)); the owner's graph raises it with
  the request main+0x1bfd6a8(S, key, n), a copy's graph never runs. The owner states each slot's count with each shot
  (MShot.want) and in SHS (fn main+0x1bfd6a8, a1 the key, a2 the count) on a change and every 5 s; the copy's slot is
  grown to it, never shrunk, at the statement and at each replayed shot. The grow is the request where the request can
  land on the count. It cannot in one case: the slot's first use (its cursor +0x24 still -1) and a count one above the
  copy's. There the request first sets +0x24 to min(+0x34 + 1, +8) - 1 and +0x34 to min(+0x34 + 1, +8), then adds n,
  and n 0 makes it return with nothing done, so any call lands at least two above [read: main+0x1bfd6a8's disassembly,
  0x1bfd6f4 to 0x1bfd764]. So those two writes are made directly, as the request makes them: the slot's int32 +0x24
  (the cursor) set to the copy's old count, and its byte +0x34 set to the owner's. The request writes nothing else.
  Counted as direct grows, each logged with the count and cursor before and after.
- **AI memory.** `mem_write` gives the copy's blackboard the owner's `IsMagicWeather` and `IsShootMagicObj`, so a
  game that takes the enemy over finds them.
- **Prompts.** `attn_copy` gives the copy the owner's attention reasons (Sneakstrike, lock-on, auto-aim), through the
  game's own setter (main+0x4e603c), every 8 frames.
- **Effects.** `coop_enemy_fx.c en_fx_precalc`: effects and sounds an AI node started by key, one-shot or held, made
  on the copy's own effect and sound users (not for the action layer's default names, whose graphs have no such node:
  PLAN.md step 5; each stated one dropped is logged "fx: step 5: ... not made here"). Effects that the animation starts happen on the copy by themselves and
  are not sent. The owner's magic weather is asked of the weather manager for the copy.
- **Node-armed attacks.** `coop_enemy_arm.c en_arm_precalc`: while the owner keeps sending ARM, the copy calls the arm
  function (main+0x1bf20cc) once a frame with the owner's request (not while the copy runs its owner's action, and
  never for the action layer's default names, whose graphs arm by the clip only: PLAN.md step 5), and
  writes the attack layer and hit-receive bytes whatever it runs: a Bokoblin's layer node is in a brain graph
  (`Enemycommon.brain.confusionbattle`), which a copy never runs [read, R19's node table]. Until PLAN.md step 5 both
  were left out while an action ran; `TOTK_COOP_EN_TEST_SKIP=l` leaves the two bytes out again then.
  Attacks armed by the animation (main+0x42ec98) happen on the copy by itself, since its clip plays.
- **Looks.** The model controller's looks (ice, the death effect, the fade, the hidden mask, model enabled) and the
  hidden mask of the copy and what it holds follow the owner's, each with its dirty bit.
- **Ragdoll.** A copy starts no ragdoll of its own (`en_copy_hook`, main+0x1bddcb0 refused). While the owner's enemy
  is in any ragdoll state, `coop_enemy_pose.c` sends its skeleton every other frame (POSE) and the copy's skeleton is
  overwritten with the two newest, blended, after its model phase.
- **The ground's texture on a Talus** (`coop_enemy_copy.c`, "The ground's texture on a Talus"; TOTK_COOP_EN_TEX). One node of
  a Talus's or a Pebblit's AI paints it once with the texture of the ground it lies on, and a thrown arm's graph paints the arm; a
  copy runs neither and showed its model's own gray. The game that runs it states the texture's number and kind (EnState
  `tex`, the pad word after `brn`: no length changed), and the copy's game paints by the same calls (main+0x1ee4518,
  main+0x1ee44a4), writes the blackboard's two numbers and the XLink property, whenever its model shows another. A game that
  takes one over keeps the old owner's: its own node starts there and would paint the ground of that moment. check.py
  "texture" compares what both models show (check.jsonl "tx"). Not built or run yet.
- **The brain hold** (B.21). When the owner states a verb, the copy's brain is asked for it with force and its target
  slot 0 is filled with this game's actor of the player the owner's enemy fights (`brain_hold`). This runs brain
  procedures on a copy (the head's look-at). It is not asked of a brain whose graph has not started (B.37). A cell that starts again for
  another actor in a gone one's memory keeps nothing of the old actor's shown state or brain hold (map_touch).

What a copy does run: its calc, its animation (with the attacks and effects its clips start), its damage step on this
game's blows, its equipment user, its own physics on a static body, its death once asked, its blows on this game's
Link.

What a copy does not run: its brain, utility and scheduler graphs, its interrupt graph, any AI node, its own ragdoll,
its drops, its kill counters.

### 5. Hit

**A player's blow on a copy.** The game of that player applies the blow to its copy as the game wrote it, so the blow,
the flinch and the numbers show at once. Before the next calc `en_hit_precalc` sees the copy's life below what it last
wrote; the difference goes into `hit_dmg`. Phase 0 sends it to the owner as **HIT** (reliable, `en_hit_phase0`). Its
line says whether this game's player struck in the 2 s before: a contact kept on the copy (`coop_contact.c`, whose
filter leaves only this Link's blows and this world's own things on a copy) or a blow of this Link on anything, an
enemy's part among them. Life lost with neither is often the copy's own world's doing (a carried barrel, the element
sync's burning or freezing of the copy), but whether a bomb, fire, shock or a Zonai device of this player's makes a
contact is not read, so it is still sent; `TOTK_COOP_EN_TEST_SKIP=k` leaves it out, for the run that settles it. For
1.5 s the copy shows the lower of the stated life and its life after that hit, so the life does not jump back while
the hit travels.

The owner adds the points (`en_hit_msg`), writes its enemy's life, asks a flinch (byte +0x149 of the ragdoll
component) and at 0 life asks the death (main+0x1b4b738). A HIT that reaches a game after the enemy changed owner is
passed on, at most twice.

**Contacts** (`coop_contact.c contacts_filter`, run at each damage component's hit update main+0x300a30):

- On a **stand-in**: every contact is removed. Its player's own game has the blow on the real Link.
- On an enemy this sync knows: a stand-in's contacts are removed (that player's game counts the same blow on its own
  actor), and so are those of the Earthwake grave this game shot for a stand-in, named as attacker or as striking
  object (`coop_players_standin_grave`; its owner's game counts its own grave's).
- On a **copy**: contacts of other enemies, what they hold, their shots, and devices of another player's contraption
  are removed too. The game that runs the struck enemy counts those.
- `TOTK_COOP_CONTACT_FILTER=0` turns all of this off.

**A copy's blow on this game's Link.** It is built in this game from this game's copy, as any enemy's blow, from
an attack armed by the copy's clip, by the ARM replay, or by the action layer when it is on. How it ended (hit, guarded, guarded at the right moment, avoided) is
told to the owner as **OUTCOME** (`coop_enemy_hit.c coop_enemy_outcome`). Every blow on this game's Link that names an enemy, by its own body or
by what it holds, owned here or a copy, is logged once per enemy and attack id ("coop: contact: this Link struck by the enemy",
`coop_contact.c enemy_blow_log`, 60 lines): the contact's attacker and striking object with their places and
distances from the Link, the striking object's holder, the enemy's ragdoll state, and the contact's type, level, power
and class, so a blow named after an enemy that had nothing armed can be told from a neighbour's (research R34 3). On a guarded outcome the owner's enemy
waits 10 to 15 s before its next attack, as the game's own node does after a guard (`en_hit_msg`).

### 6. Dying

When the owner's death word becomes valid, the owner sends **DEATH** (reliable) and keeps a **tombstone** for a placed
enemy (`en_hit_phase0`). Every game keeps the tombstone; a placement's actor seen later is put away.

A copy never dies by itself. Its death component's bits 0x81 are set (no drops, no requests but the sync's). On DEATH
its death is asked with the owner's causes (main+0x1b4b738), it waits at its third phase, and it is given the "Die
ran" signal when the owner's death has passed that phase (`en_hit_precalc`). The causes come from the owner's word in
the state the copy shows; until a shown state has a valid word (a copy shows its owner about 70 ms late), from the word
DEATH carried, which is kept when valid, in a phase and with a cause 0 to 20 (`En.death_word`, `EnCell.death_word`);
with neither, LifeDepleted with second cause 1. The line "asked of the copy" says which (research R34 5c). A copy's kill-counter writer
(main+0xb28394) is turned off by setting its done bit (`coop_enemy_loot.c en_loot_hook`).

Loot is the owner's: `coop_enemy_loot.c` notes each drop item as the owner's drop makes it, and each weapon an owned
enemy drops or throws. The object mirror then sends them as this game's objects (`coop_enemy_loot_take`).
A note is tied to its dropper's death, not to a time: main+0x1c78060's x1 is the dropper, and a waiting death's items
are made asleep at its start and woken at its end, so a Hinox's loot reached the mirror about 7 s after its ask, past
the 5 s a note was kept (the tester's Hinox play, 2026-11-20). A note waits while its dropper is there and 10 s after it
has gone (4 min at most), for an object of its name made at run time within 20 m of the dropper's place at the ask or
last. The mirror takes an object for one note only, keeps the note until the object is made, makes a noted drop past
the new-objects gate of a load or warp, and never asks again for an object made for a note (`made_ring`). Every actor
these tables keep is its address with its id (+0x10), as the game gives a gone actor's memory to the next one: until
2026-11-29 `made_ring` held addresses alone, for good, and after a travel a map chest and a horse's create tag in old
drops' memory were sent as drops and made twice in the other game (the tester's Talus play). The lines:
"coop: en: loot: <dropper>'s drop asks for <item> (noted drop <n>)", "noted drop <n> ... is this game's object <id>",
and "noted drop <n> ... given up ...: <why>". Each note, made or given up, goes to the audit record ("loot"), which
`tools/coop/sync_audit.py` judges as `loot-missing`.

When the owner's actor is gone, **DEATH_END** frees the entry everywhere (`en_dead`). A copy still dying ends by
itself; one whose death has not passed its third phase is first marked (`EnCell.death_sig_frame`, 2 s), and once it
thinks again its own thread gives it the signal at phase 3 (`coop_enemy_hit.c death_signal_due`), so its death tick
runs on to the delete instead of its own Die action and ragdoll (research R34 5d: 2 s longer, sliding 4 m). The "dead"
line gives the copy's phase at DEATH_END.

A holder or reserve child's death does not end in its going: a Talus's thrown arm asks its death at its landing, its
death table puts it to sleep, and the next throw's prepare wakes the same actor (research enemy/moves Talus-arms.md).
So the game that runs it watches its entry while it is dying (`coop_enemy_hit.c en_reserve_woke`): its actor awake
again (state 2 to 5) with no death word, it is live again, and DEATH_END goes with `woke` set, which makes the other
games' entries live again instead of freeing them. A copy is marked woken (`EnCell.woke`) by that word, and before it
by a prepare of its record in its own game (`en_reserve_prepared`, from `coop_enemy_shot.c`: its parent's copy
replaying its owner's prepare, which comes as early as 50 ms after it, or its parent run here waking a child another
game still runs); a woken copy is asked no death, neither on a shown state, which a frame or two late can still read
its owner's death from before the wake, nor on its "dying" entry, until a new DEATH comes. A child lying in its
reserve after a death, asleep or woken here, goes with its enemy's owner as a live part does (`coop_enemy.c
own_pass`), so the game that runs a Talus wakes and throws its sleeping arms itself.

### 7. Handed over

`coop_enemy.c handover` (on unless `TOTK_COOP_EN_HANDOVER=0`) offers an enemy this game runs to another player's game
(OFFER to that game) when:

- this game's Link is over 15 m from it (`HAND_FAR_M`: out of the fight), that player's Link is within 35 m of it and
  at least 6 m nearer than this game's, this game has had it for at least 6 s, and no offer of it failed in the last
  10 s (to any game: `no_offer_until_ns` is the enemy's); or
- that player struck it in the last 5 s (HIT), this game has had it for at least 3 s, this game's Link is over 15 m
  from it, and that player's Link is within 80 m, nearer or not (an enemy turns on the player who strikes it from
  afar).

Neither once it was offered to one game 3 times in the last 60 s (`HAND_BUDGET`; `En.hand_ns`, each such offer counted
by the game that made it and the game it was for), until the oldest of those is 65 s old (60 s and `HAND_TAKE_S`, the
offer's take: check.py times each change where it is taken), unless its player has left the place: this game's Link
over 35 m from it while the other Link is within 15 m of it ("kept from player N" says so once an epoch). Over 35 m
alone let a Molduga that leaps and swims 20 to 50 m between two Links 20 m apart change owner 4 times in 60 s
(build/pass-lyn/Sandworm in the survey's worktree, 2026-11-22). A stand's offers go to every game and are not counted;
a lifter's are. In a fight both players stand in, the enemy stays with its owner: before this, a Lynel that charged
from one Link to the other changed owner 5 times in 60 s (PLAN.md).

Never in the middle of an interrupt action, never while the enemy is not drawn (a Wizzrobe in its unseen flight), and
never while a hit or a flinch is under way here: a hit received and not yet applied (`pend_dmg`, applied by
`en_hit_phase0` after the hand-over pass), a flinch asked of pre-calc (`EnCell.flinch`) or of the ragdoll (rag+0x149
bit 0), or a ragdoll state other than none (rag+0x20). The flinch is the game's native partial ragdoll and plays only
in the game that applies the hit; offered in the same pass, it played in the game that gave the enemy away and not in
the striker's (research R34 5b). A held offer is logged once per enemy and epoch ("not offered to player N yet"), and
a game whose enemy became a copy logs what was still under way then ("became a copy with a hit of ...").
An offer not taken in 2 s is withdrawn, and not made again for 10 s.

A game whose **world stands** (a menu: its clock and its Link still, `coop_players.c coop_stood_for_ms`) offers
every enemy it runs to everyone once it has stood 0.75 s (`STAND_OFFER_MS`), counted from when the clock and the Link
last moved: each enemy no graph runner of which was entered since the stand was first seen, and not a horse this
game's actor sits on, and not in the pass that applies another game's hit (`pend_dmg`). Neither the ragdoll hold
nor the 10 s after a take (below) keeps it back: a standing world's ragdoll does not move on. Its copies in the other
games should then stand about 0.8 s before they are taken (derived, not yet run); a stand under 0.75 s changes no
owner (14 of the 48 stands timed in the camp plays, PLAN.md step 4a item 8). The offer is withdrawn when this game
runs the enemy again.

When this game no longer runs the enemy (for half a second) or no longer has its actor, it offers it to everyone, not
within 10 s of taking it on an offer (`no_offer_until_ns`). In a load it offers everything at once. An offer to
everyone that nobody takes in 2 s lets the enemy **rest** (`gone`, GONE and REST records).

A game takes an offered enemy, or one whose owner has been paused or is in a load, only while its own Link is within
the enemy's keep range of its actor there, and claims a rested one only so: beyond it the game deletes the actor as far
in a moment. The range is the far test's (main+0x265928, read for any actor, placed or made): ActorInfo's
DisplayRadius plus DeleteRadiusOffset (160 m for the Bokoblins and Moblins, 90 m for a fox), scaled by the actor's
scale, plus the test's own additions (`coop_enemy.c` keep_range_of). An actor the test never deletes as far, a part of
it not modelled, or a range under 10 m gives "not read", and the take goes ahead as before; each name's range is logged
once. Game B took three Guard Juniors 176 m off at A's menu and deleted them 2 s later, and they had no actor there for
9 s (build/beh-e1b-one-hand). A game in range waits 0.75 s while another running player's Link, not the owner's, is
nearer and in range and has an actor there (a placed enemy, or one made at run time within 60 m of it), so the
nearest takes it (`take_far`; counted in its "not taken ... beyond its keep range" line; `TOTK_COOP_EN_TAKE_RANGE=0`
off). An owner that left is taken from whatever the range: nobody else runs it, and a far taker's delete rests it for
the first game in range.

Neither offer waits for a ragdoll. Only an AI node ends a full ragdoll (the Recover module calls the recovery start
main+0x1bdf2b4), and this game runs no graph of the enemy then, so waiting changed nothing. The 3 s hold of PLAN.md
step 4a item 7 ran to its bound. Instead, this game's actor that becomes a copy in its own full ragdoll (state 3) or
its get-up (state 1) has it ended in its next pre-calc (`en_apply_owner` marks `EnCell.rag_end`,
`coop_enemy_hit.c en_hit_precalc` acts on it). It takes the Recover module's three steps, with no get-up clip between
them:
- the recovery start, main+0x1bdf2b4(rag);
- state 0 written (main+0x1bdc9a0), as the module writes it when its clip is done;
- the animation player's ragdoll flag G+0x124 bit 5 cleared, as the module's leave clears it.
Before, such a copy lay on in it while the game that took it had none (the second camp play). With the start alone,
the step 4a run on 2db7642d had the copy in state 1 for 2 to 3 s. A partial ragdoll (state 2) is left to the
ragdoll's own update, which ends it. Not run yet.

A copy's game **takes** the enemy (`coop_enemy.c own_pass`, `take`, epoch + 1) when it runs it and:

- its owner offered it in the last 3 s, and this game's own world does not stand; or
- its owner left, or is in a load; or
- its owner has been paused for 5 s, or for 1 s while this game's player hit it in the last 5 s (not a horse whose
  rider is in a menu), and this game's own world does not stand.

A game whose own world stands would run nothing it took, and it drops an offer seen then: the owner may run the
enemy again first, and a withdrawn offer sends nothing. Both games stood within 50 ms of each other at four of the
tester's pauses in play4; nobody then takes the offer, and the enemy rests until a game that runs claims it.

On a take-over (`en_copy_precalc`) the interrupt graph gets its saved fields back, the body becomes dynamic again, the
copy and what it holds are drawn again, the AI memory bools are written, and the brain is forced to the owner's verb
and target for 4 frames. Before its first calc as this game's own, `slots_release` gives each animation slot its
own rate back (S+0xd0): the rate the owner last stated for the command the slot still plays, or 1.0, the rate the
game's modules play at, for a slot left at 0 under another command. `slots_apply` writes its bent rate into the slot
and leaves it: 0 while the owner's clip stands (its game in a menu, its states still coming at one clock), up to 10 %
off while it catches up. Only a play that takes writes the rate again, and the AI asking the command the slot already
has, with ignore_same, changes nothing (facts/enemies.md 5.1; that the run node asks so is a guess). Before this, a
copy taken over at a pause ran its Run clip at rate 0, sliding over the ground, until its AI changed command: 2.1 to
2.9 s in the tester's replay, 1.4 to 5.6 s in the step 4a run on 37bb75ef (PLAN.md step 4a item 9). Each rate put
back is logged ("plays at rate ... again"). Not built or run yet. After that the hold
goes on for up to 600 frames, until the brain's own start has come and gone, no longer putting the verb and target back.
In both forms only what the brain's own start asks is turned away, a verb or the target slots' reset made while the
brain's root node is in its Enter part, or a forest, snow or sand Octorok's root Sequential in its first child
(`brain_starting`; facts/enemies.md 2.8). Any other verb asked (a module's of the
verb in hand, or the root's Update, also in the start's own tick, with or without force) goes through and ends the hold,
and any other reset goes through: a verb setter asks once, so one turned away leaves the enemy in its state for good.
A start does more than ask: on the way it puts its enemy into the form it idles in (Sleep, Mimic, WallMimic, SleepMode,
SearchMode) and, for a Hinox or a Stalnox, shuts its sight or hearing. Refusing the verb alone left a Hinox in its fight in
the form Sleep, where its root runs the get-up module: at the next blow it sat and woke (the tester's play, 2026-11-30). So
the owner states form and senses (EnState `mv`, `mv_of`: for every enemy, beside a Horriblin's way of moving), a take-over
gives them before the brain runs (`form_take`: the default or an idle form, or any form in an idle one's place), and where
a start's verb is turned away, what it put is put back at that call, and once more at the next pre-calc for what it puts
after its ask. An ask of the owner's own verb stands, with its form: a sleeper stays asleep. Logged as "coop: en: form:",
and each "held: ask" and each second after a take-over says the form and whether the senses are open.
`TOTK_COOP_EN_TEST_SKIP=S` leaves it out. Not built or run yet.
Each ask and reset a hold meets is logged with its enemy and what became of it ("held: ask", numbered);
`tools/coop/held_asks.py` fails on an enemy that stays in the state it asked to leave, and on one taken over in its fight that its start put to sleep. Not built or run yet. The hold's marks are thread-local and stay
set until the next mapped enemy's pre-calc on that thread, so each decision checks the call's own actor: the verb
request's brain, and the target reset's actor ([x0], main+0x24f0a9c).

A game whose world stands (a menu: no graph runner entered for any enemy it runs for a second) also says PAUSED in its
heartbeat (`en_world_stands`, `coop_sess.c`): the paused take above, a fallback for an owner that does not offer, reads
it.

## Joins, loads and checks

- A peer that comes, or runs again after a load, gets a **burst** (`coop_enemy.c burst`): every claim, declaration,
  unsynced placement, tombstone and resting record of this game, the command names, then SYNC_END. Entries of that
  peer it did not name again are let go (`stale`).
- A game in a load lets its copies go and offers its enemies (`deactivate(1)`).
- Every 2 s each game sends an **INDEX** (count and hash of what it runs). Two differing INDEXes in a row and the peer
  is asked for everything (NEED with a zero id). An entry with no declaration is asked for by NEED.
- Every game must run this sync. A peer whose heartbeat lacks the enemy flag stops the sync for everyone while it is
  there, with a notice on screen (`coop_notices.c coop_notice_enemy_sync`).

## Enemies made at run time

`coop_spawn_sync.c` (on unless `TOTK_COOP_SPAWN_SYNC=0`):

- An enemy with no placement in the map (a night's Stalkoblins, a spawner's) is announced to the others (SPAWN: key,
  name, place, rotation) from the game's create hand-over (`coop_actor_created`) and a scan twice a second
  (`spawn_scan`). Part actors of an enemy (weak points, dummies, bullets) are announced too.
  A Gleeok's three head marks and a Hinox's two leg marks (`Enemy_Drake_Attention`, `Enemy_Giant_Attention`) are
  not: every game's Gleeok or Hinox makes its own (its ActorHolder `Head_Attention` or `Leg_Attention`), and made for
  the other game too they stood free beside them (`coop_enemy.c kind_of`).
- A part whose update parent is this game's copy of an enemy is not announced (`spawn_send`, `part_of_copy`): the
  copy's AI is switched off, so its own body made it (a Talus's arms, a weak point), and the owner's game announces its
  own. The parent is read from the game's update dependencies (`dep_parent`: the actor's ring at +0x1c0 into the edge
  table at `[[main+0x395da68]]+0x2f8`, as main+0x281168 walks them; `facts/engine.md` 2.3).
- Each other game makes one by name at that place (`spawn_take`, `coop_request_create`), or gives the key to its own
  actor of that name within 3 m, or else to the nearest part of that name within 20 m that its copy of an enemy made
  (a Gleeok's heads stood up to 6 m apart in the two games).
- Several made at one spot at once have the same name and place, and so the same place key. The first takes the place
  key, and each next one the place key folded with a count: the first count whose key no live actor here holds
  (`spawn_send`; 15 at most, and a full count is logged each time). In moves-r7's Bokoblin_D, B's Depths made three
  Stalkoblins at one spot in one frame and sent all three under one key. A made one copy for the three, and two ran in
  B alone.
  - **The pairing is by count only.** The games share no order for siblings. Their auto placement is driven by each
    game's own Link and its global random generator (`facts/enemies.md` 13.3), so the games make different sets. In
    that record, A's made one Stalkoblin at another spot at the same moment as B's three. A sibling the other game
    gets is made there from its sent key, so that pair is exact.
  - Order would matter only if both games made the same siblings themselves at one spot. Then each own actor takes,
    at its make, the key of a copy of that name within 3 m, or of the place key at any distance. Each own actor sent
    under its own counted key meets the other game's under the same key. Either way the pair is fixed when the
    siblings are fresh at the same spot, and from then on each key is one enemy in every game.
  - What can be wrong: the other game's sibling under a key may be one that was made earlier and has walked off
    (made seconds apart, the games loading an area up to 27 s apart). The fresh one here then takes over a sibling
    that has a life and a fight of its own.
- This game's own new actor where one made here for another game stands, of its key or its name within 3 m, takes
  that key, and the made one is deleted (`spawn_send`, deleted by `spawn_tick`): the other game's came first, and this
  one is the same enemy made by this game's own spawner. Before, both carried the key: an Evermean woken from its
  Dummy stood twice in one game, and a Talus's four arms stood free beside the Talus.
- When the maker's enemy goes away without dying (unloaded), SPAWN_GONE deletes the others', unless another game owns
  a live entry of that key (`coop_enemy.c coop_enemy_rt_kept_elsewhere`, read under `en_lock`; when the lock is busy it
  is asked again on the next tick): that game fights it. An enemy seen dead is
  left to the enemy sync, whose death the copies are still playing.
- A run-time enemy that another game runs and this game has no actor of is made again here (`coop_enemy.c
  remake_pass`, phase 0): alive, its name declared, its owner's game running, the owner's latest STATE (under 2 s old)
  within 60 m of this game's Link, not asked in the last 10 s. `coop_spawn_remake` queues it and `spawn_tick` makes it
  through `spawn_make`, the create part `spawn_take` uses (without the per-player rate and 500 m checks, which are
  about another game's SPAWN, and without giving the key to an actor of this game within 3 m: at the owner's live
  place that could be an unrelated enemy of the same name). `cell_resolve` binds it as the copy by its key; `far_sweep` covers it.
- The enemy `TOTK_COOP_TEST_SPAWN` made is marked in its SPAWN (`pad` 1, only 0 or 1 taken), and every game keeps the
  actor of that key from its own AI's far delete (`coop_life.c`, `coop_spawn_is_test_foe`).
- A copy made here for another game is deleted when it is more than 1000 m from every player (`far_sweep`,
  `coop_far.c`; `TOTK_COOP_FAR=0`, `TOTK_COOP_FAR_M`).
- These packets ride the HIT channel (`coop_net_hit_send`), not the enemy stream. Nothing orders a SPAWN against a
  CLAIM for the same enemy; the 5-second wait in `cell_resolve` covers it.

A game's auto placement makes no member of a record whose point is within that record's own make radius (rec+0x14,
xz, and 150 m in height) of a lower-id player's Link: that game rolls there (the confirm step main+0x53c7f0,
`coop_enemy_fx.c en_roll_confirm`). Only names another game gets are held: the spawn sync's, and the items the object
mirror announces, which are noted at their create (`coop_enemy_roll_create`, `coop_enemy_loot.c`
coop_enemy_loot_note_auto) and sent as this game's made objects. Wild horse herds are made in one game only
(`coop_mount.c coop_mount_herd_hook`).

## Messages

All go through `coop_msg.c` on the enemy stream. "Reliable" ones go through the sync's own per-peer outbox
(`coop_enemy.c en_send`, `out_flush`), in order.

| No. | Name | Kind | What |
|---|---|---|---|
| 60 | STATE | latest per enemy | the owner's state of one enemy (`coop_enemy_copy.c en_copy_phase0`) |
| 61 | ARM | reliable | a node-armed attack request (`coop_enemy_arm.c`); with `TOTK_COOP_EN_ARM_STREAM` (on) the owner sends ARMS instead, and a copy still takes ARM |
| 62 | DECL | reliable | name, kind, life, pose of a claimed enemy |
| 63 | PLAY | reliable | a command or held thing's name for its hash, once per name and peer |
| 64 | SHS | reliable | a Shooter put to sleep (`coop_enemy_shot.c en_shs_hook`); with fn main+0x1bfd6a8, a slot's records in use (`cnt_owner_scan`); with fn main+0x1b7b808, how far its bow is drawn (`charge_owner_scan`) |
| 65 | HIT | reliable | life a player's blows took from a copy |
| 66 | ACT | reliable | the action layer's request: an enter, a stop, a slot 1 to 4 request; Main's repeats go as ACTL with `TOTK_COOP_EN_ACT_STREAM` (on) |
| 67 | OUTCOME | reliable | how a copy's blow on a Link ended |
| 68 | DEATH | reliable | the owner's enemy began dying |
| 69 | DEATH_END | reliable | the owner's actor is gone; with `woke`, its holder or reserve child woke for its next use (live again) |
| 70 | MOUNT | latest per entry | horse gait, tack, rider (`coop_mount.c`, off by default) |
| 71 | TOMBS | reliable | tombstones, in a burst |
| 72 | CLAIM | reliable | (id, epoch) rows; the first of a burst marks the rest stale |
| 74 | REST | reliable | resting records |
| 75 | OFFER | reliable | offered to one game or to all |
| 76 | GONE | reliable | let go: it rests |
| 77 | NEED | reliable | ask for one entry, or everything (zero id) |
| 78 | INDEX | latest | count and hash of what a game runs, every 2 s |
| 79 | SYNC_END | reliable | end of a burst, with the life number |
| 80 | PROJ | reliable | a prepare or shoot with its request block |
| 82 | EQUIP | reliable | the owner's enemy dropped or threw what a slot holds |
| 83 | MOON | reliable | a blood moon: the new life number |
| 84 | UNSYNCED | reliable | a placement whose actors differ by name |
| 86 | POSE | latest per enemy | ragdoll bones (`coop_enemy_pose.c`) |
| 87 | ATTN | reliable | attention reason bytes |
| 88 | FX | reliable | an effect by key, one-shot, held start or stop |
| 89 | PICK | reliable | the owner's enemy picked up a weapon: the other games delete their lying one |
| 96 | ARMS | latest per enemy | its node-armed requests with each run's first and last owner stamps, every second frame while any is on, at once at a start or end, 0.3 s after; the copy makes those whose run holds its T (`coop_enemy_arm.c`, "The node arms streamed") |
| 97 | ACTL | latest per enemy | a repeat of its Main action request (same verb, variation and form, mode 0), put into the copy's queue through ACT's checks; a told request older than one put in is let go of (`coop_enemy_act.c`, "Main's repeats streamed") |
| 104 | AN_LEFT | reliable | a horse or an animal its owner's own AI deleted (a flight's end, the far form): the copies put away, the entry freed with no rest, a placed one left with reason 0 tombed (`coop_animal.c`) |
| 112 | ACTXL | latest per enemy | the action of the enemy's AI that its owner's game gives the enemy's XLink users' Act slot (read as the XLink component's update main+0x253998 reads it: [[comps+0x158]+0x1f0]'s action, its name in the table at main+0x36370b8, its frame; a serial moved where that part names it); a copy's game names its users' Act record and moves its frame (`coop_enemy_fx.c` "A copy's Skl and Act slots", which also gives a copy's Skl slots their clips; `TOTK_COOP_EN_TEST_SKIP=K` no Skl, `=Q` no Act). On by default (`TOTK_COOP_EN_ACTXL=0` off): counted over the seconds one game runs the enemy and the other shows it, the Stal Bokoblins' Roar_Blow_Allways came 43 and 20, 30 and 15 times by the owner and on the copy in build/act-stal (coverage2's run: about 340 and 8 to 16); the rest of that shortfall is not yet read. The poll's listener main+0x2b808f4, which this part first heard, is not on an owner's path: in build/xl-setcount (`TOTK_COOP_EN_XLSET_COUNT=1`, the Bone Moblin place) no call of main+0x2b7b308 or main+0x28e8618 named an Act record while the owner's head made Head_Bite 8 times |
| 100 | SEQS | latest per enemy | the steps of its Element_Sequential nodes (file, node, running child, the one before, the change's stamp) while the action layer runs it, every second frame and at once at a change; the copy keeps its node's child to its owner's at T (`coop_enemy_seq.c`, `TOTK_COOP_EN_SEQ=1`) |
| 124 | XLREQ | latest per enemy and slot | the action its owner's AI asked of a request slot of the enemy's XLink component (its +0x28 slots, the setter main+0x1b95a58; a heron's メインステート, whose 逃走 makes Feather at frame 0); a copy's game asks the same of its copy's component, which names the slot at frame 0 and moves its frame (`coop_enemy_fx.c` "A copy's request slots"; `TOTK_COOP_EN_XLREQ=0` off) |

73, 81 and 85 are free; 90 to 94 are the element sync's. Every message sent each frame for an enemy is latest-only: the
reliable stream keeps 64 messages in flight per round trip, about 300 a second at a 200 ms round trip, and every-frame
reliable messages filled it at a camp (PLAN.md, "The pose stream over an internet link"). SPAWN and SPAWN_GONE (the spawn sync) and the contact filter use the HIT channel instead.

What a message may do is checked against who sent it: ATTN, EQUIP and PICK are taken only from the game that owns
that enemy here, DEATH and DEATH_END never from another game than its owner here (an enemy with no entry yet is taken
as stated); PICK deletes only a `Weapon_`; MOON and SYNC_END raise the life number by 64 at most;
a PLAY name must hash to the hash it is given for; a copy is given no equipment named as a player, character, enemy,
animal, chest or armor. SPAWN is taken at most 32 times a second from a player and, when its last place is under 2 s
old, only within 500 m of it, with a finite place and rotation.

## Settings

For players and testers (all read with `cfg_get`, so `totk.ini` can set them as `coop_...` keys):

| Setting | Default | What |
|---|---|---|
| `TOTK_COOP_ENEMY` | on (`0` off) | the whole enemy sync; every game in the session must agree |
| `TOTK_COOP_EN_HANDOVER` | on (`0` off) | the hand-over by nearness and by a blow |
| `TOTK_COOP_EN_PARTS` | on (`0` off) | an enemy's parts (a Talus's arms and weak point, a Stal head) go with their enemy's owner, never handed over by themselves (`coop_enemy.c en_part_of`) |
| `TOTK_COOP_EN_PART_MATS` | on (`0` off) | a copy's model shows its owner's part materials: a Talus's arms (`Mt_Rock_R`, `Mt_Rock_L`), a Stal body's head (`Mt_Head`) (`coop_enemy_copy.c mat_read`, `mat_write`) |
| `TOTK_COOP_EN_REL` | on (`0` off) | an enemy's holder and reserve children keyed and owned by the game's own relation (`coop_enemy_rel.c`) |
| `TOTK_COOP_EN_BB_UNIT` | off (`1` on) | a copy Molduga is given the values its NoCalcSkip unit applies and runs that unit (`coop_enemy_copy.c` "Values its owner's AI sets"); off until its drawn-pose repro passes |
| `TOTK_COOP_EN_BONE_REQ` | off (`1` on) | with the unit on (`TOTK_COOP_EN_BB_UNIT=1`): the bone modifier's request applied after the copy's model phase (`coop_enemy_pose.c bm_apply`); it did not move what is drawn |
| `TOTK_COOP_EN_BONE_REC` | on (`0` off) | the owner's record of the bone its bone modifier's request moves (the request's pose bone mapped through the pose skeleton to the body record: Skl_Root for the Molduga), put over the copy's after its model phase (`coop_enemy_pose.c bone_req_put`); the Molduga's drawn pose p95 8.76 to 1.19 m, still over the gate |
| `TOTK_COOP_SPAWN_SYNC` | on (`0` off) | enemies made at run time made in the other games |
| `TOTK_COOP_CONTACT_FILTER` | on (`0` off) | which contacts count where |
| `TOTK_COOP_EN_FX` | on (`0` off) | node effects, weather, pick-up, ambient veto |
| `TOTK_COOP_EN_ARM` | on (`0` off) | the node-armed attack replay |
| `TOTK_COOP_EN_SEQ` | off (`1` on) | a copy the action layer runs keeps each Element_Sequential node of its graphs at its owner's running child at T: moved one child on when its owner's is further, held (flag bit 13, bit 27 clear) when its own finished first (`coop_enemy_seq.c`; PLAN.md step 6.3 item 8) |
| `TOTK_COOP_EN_SEQ_STATE` | unset (`all`) | with `TOTK_COOP_EN_SEQ=1`, the owner states the Element_Sequential steps of every enemy it runs, not only the action layer's, for a take-over to land at its old owner's step (`coop_enemy_seq.c en_seq_owner_step`); the copies still hold and move on only for the layer's |
| `TOTK_COOP_EN_ARM_STREAM` | on (`0` off: each node arm call told as a reliable message, ENM_ARM) | an owner's node-armed attacks stated latest-only every second frame with each run's first and last stamps, and made on the copy while its T is inside the run (`coop_enemy_arm.c`, "The node arms streamed"); the reliable messages filled the reliable stream over a 200 ms round trip (PLAN.md, "The pose stream over an internet link") |
| `TOTK_COOP_EN_ACT_STREAM` | on (`0` off: every Main request reliable, ENM_ACT) | Main's repeats (the same verb, variation and form as the last told, mode 0) sent latest-only as ENM_ACTL and put into the copy's queue at its phase 0; enters, stops and slots 1 to 4 stay reliable (`coop_enemy_act.c`, "Main's repeats streamed") |
| `TOTK_COOP_EN_SWEEP` | on (`0` off) | an owner's sweep-out requests (an Evermean's swing: its bodies no-hit, then the push-out) made on its copy's own component (`coop_enemy_arm.c`, "A sweep-out request") |
| `TOTK_COOP_EN_PICK` | on (`0` off) | an animation's random picks (a random selector's child: the Hinox's WaitChance clip) stated by the owner and taken by its copy (`coop_enemy_copy.c`, "A random pick") |
| `TOTK_COOP_EN_ARROW_FRUIT` | on (`0` off) | an enemy's arrow fruit (an archer's ElectricalFruit) woken on its copy as on its owner: the owner's EU arrow prepare marks the stated prepare, the copy's replay runs its own EU prepare with the owner's record, and a copy's own prepares are refused (`coop_enemy_shot.c`, "The fruit on an arrow") |
| `TOTK_COOP_EN_CHARGE` | on (`0` off) | how far an enemy's bow is drawn (EU+0x3f00) followed by its copy, which starts and ends the sparks of the fruit on its arrow as in its owner's game (`coop_enemy_shot.c`, "An arrow's charge") |
| `TOTK_COOP_EN_COPY_SHOT` | on (`0` off) | a copy's own prepare or shoot on its Shooter, or on the Shooter of what it holds or has fused, refused (its owner's comes by the shot replay); counted either way and the first callers logged; a projectile's own Shooter is `TOTK_COOP_EN_SUB_SHOT`'s (`coop_enemy_shot.c`, "A copy's own shot") |
| `TOTK_COOP_EN_SUB_SHOT` | on (`0` off) | a projectile's own shots (the King Gleeok's beams' icicles and lightnings, a Mucktorok's beams') are its parent's owner's: the owner states each with the parent record (MShot sub, pkey, pidx), the copy makes it on its own projectile of that record, and a copy's projectile's own calls are refused; such projectiles are held in every game whatever their target. Counted, with the bytes a second (`coop_enemy_shot.c`, "A projectile's own shots") |
| `TOTK_COOP_EN_LINK_GROUPS` | on (`0` off) | a placed enemy is owned with its group by the map's links, as a part with its enemy (`en_part_of`): a boss's linked minions with the boss (Ganondorf's Miasma form and its four Parturitions), and the members of the Phantom Ganon army manager (Enemy_Army_Manager_005*, its meta AI) with the one of least placement hash. Links read from the game's own link table ([[main+0x395dfe8]+0x240], from a placement record's +0xf0; `coop_enemy.c` "Groups by the map's links"); other army managers and links between ordinary enemies are left out. Counted, each new member logged |
| `TOTK_COOP_EN_EVENT_COPY` | on (`0` off) | a copy that performs in this game's own story event (its EventPerformer [comps+0x90] with +0x84 bits 0 and 1: a boss's entrance or transform) has its event controller ([c90+0x48]) run and its nodes ticked, which the copy switch turned away; meanwhile it is not put at its owner's place, its owner's clips and brain are not applied and its body takes its own motion type back, and after the event it is eased onto its owner's stream. A death, drop or placementSetDead its event asks is refused, its owner's decides. Counted and logged by name, with the event-running global's value once per copy (`coop_enemy_copy.c`, "A copy in a story event") |
| `TOTK_COOP_EN_PART_WAKE` | on (`0` off) | a Shooter reserve part that is a copy here, asleep while its owner states it awake for a second (one its owner's game woke before this game had the copy, or by a call the shot replay does not carry: the Mucktorok's shark and fin, boss-fights.md gap 6), is woken from its boss copy's pre-calc by the game's wake for a reserve's reason, main+0x9d5414(actor, 1 << 5), once a second at most; counted, woken and still asleep (`coop_enemy_copy.c` part_wake_follow) |
| `TOTK_COOP_EN_WARM_INERT` | on (`0` off) | a new actor that is not this game's own (new, held, or a copy) has its graph runners and action requests turned away from its first calc, not only after its warm-up: the warm-up still waits for its interrupt graph, which its calc starts inline, before the four writes hold that graph (`coop_enemy_copy.c` en_copy_hook). Counted per actor at the warm-up's end: the frame, whether its interrupt graph started, the runner entries turned away in it |
| `TOTK_COOP_EN_PLACED_COPY` | on (`0` off) | a placed enemy another game runs and states, whose placement this game skips by its own Presence flag (two games at different progress; the Yiga disguise levels), is placed here anyway as that enemy's copy: the map-unit service's ask (main+0x66aa70) is answered with the Presence left out, and the delete check's re-judge (main+0x639f90) answers present while the entry lives; never owned here (coop_enemy.c take), and deleted by the game's own re-judge once the entry ends. A placement saved as gone here, or skipped by its time and weather conditions alone, is left as it is. Counted and logged per placement (`coop_enemy_placed.c`). Needs the two hook-list entries, 0x700066aa70 and 0x7000639f90 |
| `TOTK_COOP_EN_COPY_SHS` | on (`0` off) | a copy's own sleep of all its Shooter's shots (main+0x1bfa87c, which two AI nodes' leave functions call), or of what it holds or has fused, refused (its owner's comes by the sleep replay); made after all when nothing of its owner's (a sleep or a shot of that enemy) follows within 2 s; the record sleeps (main+0x1bfa698, main+0x1bfa4e0) let through; counted either way and the first callers logged; a projectile's own Shooter is let be (`coop_enemy_shot.c`, en_shs_hook) |
| `TOTK_COOP_EN_DROP_OWN` | on (`0` off) | a weapon an enemy drops is one actor in both games: the copy drops its own with the owner's request, the object mirror pairs it with the owner's object, and the copy picks up that one at its owner's pick-up; off, the copy's is deleted and one made by name in the next hand (`coop_enemy_copy.c` "A dropped weapon, once"; [drops-and-handover-effects.md](drops-and-handover-effects.md)) |
| `TOTK_COOP_EN_GONE_NEAR` | on (`0` off) | an enemy this game runs whose actor went away is ended in every game (ENM_AN_LEFT, reason 4) when the game's delete request came from an AI node's own delete, offered when from the lifetime function's unload; with neither seen in 10 s, ended when it went within 30 m of this game's Link in a running world; each way counted and the caller logged (`coop_enemy.c` "Gone: ended or offered"; the delete seen in `coop_life.c`) |
| `TOTK_COOP_EN_BOUND_KEYS` | on (`0` off) | animation keys bound to the actor blackboard, stated and stored into the copy's before its clips: the Boss Bokoblin's ReservedBossOrderType, the Gibdo's EnemyDefenseIsTargetNear, the captain construct's ZonauGolemForm, and in every family IsReturnedHome, TemporaryReturnState and PathFindingResultToTargetMain, which steer a new owner after a take-over; at most `EN_BK_N` (4) an enemy (`coop_enemy_copy.c` bk_keys) |
| `TOTK_COOP_EN_AS_KEYS` | on (`0` off) | animation keys only an AI node writes, stated and set on the copy before its clips: the Evermean's AttackDirectionAngle, the Lizalfos's and Moblin's SubsTgHitHeight, the Lynel's NextDrawnWeaponType and GroundNormal (`coop_enemy_copy.c` ak_keys) |
| `TOTK_COOP_EN_COND` | on (`0` off; on by default since 2026-11-24) | an element enemy's touch on a Link (fire, ice, electricity): the game that runs it states its Condition slots' touch bits (slot+0x2c bits 0, 7, 6), and the copy's slots hold them through its model phase, where its Condition update arms or disarms the touch, then get their own back (`coop_enemy_copy.c` cnd_of, en_cond_phase; research R68) |
| `TOTK_COOP_EN_EQ_SLOTS` | off (`1` on; unproven: build/survey-grass1 and -grass2 void) | a copy is given what its owner's enemy holds in every equipment slot, each by its own create kind (slots 0 to 7: kinds 0, 1, 2, 7, 8, 12, 13, 14, read from the equip step main+0x4997c0), so an Octorok's hiding grass (slot 7) too; off, only the weapon, bow and shield (`coop_enemy_copy.c` eq_kind_of) |
| `TOTK_COOP_EN_CHEM` | off (`1` on; its bit read 0 throughout the Chuchu run of 2026-11-21) | an element enemy's Chemical generators (what its body's touch gives a Link: fire, ice, electricity), stated by the game that runs it and switched to match on the copy before its calc (`coop_enemy_copy.c` chg_of, chg_write) |
| `TOTK_COOP_EN_NODES` | off: measures only (`1` on) | a copy's slot whose active clip nodes pair with its owner's is steered by their error and has them put at its owner's node times at T; off, it compares nodes, weights and fade without writing (the owner states them either way; `coop_enemy_copy.c`, "The drawn clip nodes") |
| `TOTK_COOP_EN_LOOK` | on (`0` off) | an owner's looks (LookIK: the bones its look controllers turn, as its model phase left them) stated and written over its copy's after the copy's model phase (`coop_enemy_pose.c`, "An owner's looks"; PLAN.md, the twist) |
| `TOTK_COOP_EN_POSE` | on (`0` off) | ragdoll poses (in up to four parts of 89 bones each: a Lynel's or a Hinox's skeleton is more than one message) |
| `TOTK_COOP_EN_POSE_STREAM` | on (`0` off) | the Molduga's whole pose sent always, as a ragdoll's, stamped with its owner's frame and shown at its copy's T (`coop_enemy_pose.c pose_stream`); with it the copy's drawn pose p95 0.05 to 0.12 m, without it 1.2 to 14 m |
| `TOTK_COOP_EN_POSE_RUNON` | on (`0` off) | a streamed copy's pose past its owner's newest runs on from the two newest, as the root runs on, for 50 ms at most; off, the newest is held (`coop_enemy_pose.c`, POSE_RUNON_NS; PLAN.md "The tester's Talus play") |
| `TOTK_COOP_EN_TEX` | on (`0` off) | the ground's texture on a Talus, its arms and a Pebblit, as its owner's (`coop_enemy_copy.c`, "The ground's texture on a Talus") |
| `TOTK_COOP_EN_POSE_ALL` | off (`1` on) | every family's pose streamed as the Molduga's, for the owned enemies within 40 m of another player's stand-in, the nearest `TOTK_COOP_EN_POSE_ALL_N` (6) (`coop_enemy_pose.c pose_all_pick`; PLAN.md "The owner's pose for every family") |
| `TOTK_COOP_EN_POSE_MODELROOT` | off (`1` on) | a streamed copy's model matrix (model+0x1f8) its own actor's times its owner's model matrix against its owner's actor, carried in the pose's root, instead of its actor's alone: a Lynel's body turns off its actor (PLAN.md, "The Lynel's gap, found by measurement") |
| `TOTK_COOP_EN_POSE_SCALE` | the Gloom Hands' alone (`1` every streamed enemy, `0` none) | the bones whose scale is off 1 streamed too; worse in its one run of every family (PLAN.md); a Gloom hand animates its bones' scale up to 0.67 off 1 |
| `TOTK_COOP_EN_ANY_VIEW` | on (`0` off) | QueryUserPerceptionIsInsideSphere (the plain class) answers yes on the owner when a copy's game said within 1.5 s that its camera sees the copy (ENM_SEEN 107): the Mucktorok, Keese, Wizzrobes, Octoroks, the Aerocuda, the cave boss, the Stal giant's eye (`coop_enemy_copy.c` "Any player's camera"); and the AnyPos class (a place, the Octorok's spring-out) answers yes when another player's sent camera sees that place (`view_place`, "A place in any player's view") |
| `TOTK_COOP_EN_SHARK` | on (`0` off) | a Mucktorok's shark asleep and its model bind cleared on the copy as its owner's (EnState.akpad; `coop_enemy_copy.c` "The shark's sleep and bind") |
| `TOTK_COOP_EN_ONE_ROLL` | on (`0` off) | the sequence auto-placement's members rolled by one game: a member whose record's point is within the record's make radius (xz, 150 m in height) of a lower-id Link is not made here, for the names another game gets (the spawn sync's, and the items the object mirror announces); those items are noted at their create and sent as made objects (`coop_enemy_fx.c en_roll_confirm`, `coop_enemy_roll_create`) |
| `TOTK_COOP_EN_TAKE_SEQ` | on (`0` off) | at a take-over each restarted Element_Sequential of the enemy's graphs resumes at its old owner's step (`coop_enemy_seq.c`, "A take-over resumes its old owner's steps"): the owner states every enemy's Sequentials (ENM_SEQS, on a change and once a second, not while its world stands), the new owner moves each node once in the 60 frames after its scheduler's restart; counted per family and graph. In build/tseq-gloom the Gloom hands' Appear came 22 and 24 times in the 2 s after 24 take-overs (survey-builder's moves-b4: 5 and 0 at one), the statements at most 717 bytes a second a game |
| `TOTK_COOP_EN_GLOOM` | on (`0` off) | the Gloom Hands' MiasmaSwarm and MiasmaTentacle taken into the sync (no Enemy_ names), their pose always streamed as the Molduga's (PLAN.md "The Gloom Hands", step 5) |
| `TOTK_COOP_EN_SWARM_HOLD` | on (`0` off) | a hand's hold of another player's stand-in, stated to that player's game (ENM_HOLD 99), kept through its game's menu (`coop_enemy_swarm.c`) |
| `TOTK_COOP_EN_SWARM_HELD` | on (`0` off) | the held player's own Link in its own eaten reaction on its copy of the hand, by the owner's word (gate D) |
| `TOTK_COOP_RIDE_SEAT` | on (`0` off) | a rider (a Lynel's, a horse's) on its mount's seat bone in the other game, not at its owner's place in the mount's frame (`coop_mount.c` coop_mount_seat) |
| `TOTK_COOP_RIDE_BONE` | on (`0` off) | the seat bone as the frame before drew it, read at phase 0, for the rider's stand-in; off, as it stands when the stand-in is placed (`coop_mount.c` seat_bone_note) |
| `TOTK_COOP_RIDE_RODEO` | on (`0` off) | a Lynel this game's Link sits on, out of its rodeo verb for 0.5 s, is asked it again (`coop_mount.c` lynel_rodeo) |
| `TOTK_COOP_EN_TEST_FLIP` | off | `<prepush\|scale\|modelroot\|pickplace\|ease\|arms>,<s>`: that option on and off by turns of the session clock in both games, each frame line saying which, judged apart by check.py |
| `TOTK_COOP_TEST_NET` | off | `<delay ms>,<jitter ms>,<loss %>`: a test link on every datagram this game sends, set in both games (`survey.ps1 -Net`): docs/agents/running.md, "Over a slow link"; check.py moves its lag figures by the logged delay and jitter |
| `TOTK_COOP_TEST_CLOCK` | off | `<offset ms>,<ppm>`: this game's session stamp read as another PC's counter would, that far ahead and that many millionths fast (`coop_sess.c` clock_skew); the checker's record and the flip test stay on the PC's counter (`coop_sess_frame_pc_ns`), so check.py still pairs the games. Set for one game (`survey.ps1 -ClockB`) |
| `TOTK_COOP_EN_TEST_REBUILD` | off | in one game, an enemy's drawn finals against finals its push builds again from its records (owner), from the stream's records (sent) and on a copy (copy), logged; every frame of an owner in a full ragdoll, and of every kind while the enemy is dying |
| `TOTK_COOP_EN_POSE_PREPUSH` | off (`1` on) | a streamed copy's pose written into its records at the entry of its model phase's own push (main+0x24cc30 from main+0x245968), so its sensors, rigid bodies and equipment follow the stream in the same frame, instead of put after the phase (`coop_enemy_pose.c en_pose_push`; research enemy/gaps R69) |
| `TOTK_COOP_EN_AI_HIDE` | on (`0` off) | the owner's AI's last OneShotModelSetVisible request, a hide stated as bit 1 of the state's hide byte and a show as bit 2, done once at each new one to the copy's drawn bit (bit 23 of +0x444) as the node does it, so body, shadow and what it holds go as in its owner's game; the model's "not drawn" byte, depth and shadow only, stays for the owner's own mask (a Wizzrobe's unseen flight) (the Chuchu's spring-out, the Aerocuda's perch, a thrown Talus arm; `coop_enemy_copy.c` "The AI's hide") |
| `TOTK_COOP_EN_GAUGE` | on (`0` off) | a copy's life gauge is off the screen while its owner's AI keeps its own off: bit 0 of the battle-info word [comps+0x140]+0x40, stated already (EnState.binfo2), set on the copy and cleared only where this was set by it or by this game's own AI before; put back when it is a copy no longer (`coop_enemy_copy.c` "A hidden life gauge"). Not run yet |
| `TOTK_COOP_EN_BURIED` | on (`0` off) | a Lizalfos's copy (not a Bone one's) takes its owner's buried state: its Tgt sensor in or out of the world, its Tg sensor on or off and its lock-on valid or not, as its graphs set them (Lizalfos.action.appear; the Gerudo Canyon pop-ups' Hide and Disappear, the only graphs that remove the Tgt sensor); the owner states the three (EnState.bur; Tgt out only with the lock-on invalid), and the copy's game switches off what its owner's has off and puts back only what it switched off, or what its own AI had off when it gave the enemy away or before its actor's warm-up ended. All of it is put back at a take-over, and a reused cell starts with none (`coop_enemy_copy.c` "A buried enemy"). The sensors' layer mask is not carried. Seen on (build/play-20261129-shadow, no blow on a buried copy); the come-back at an appear and the take-over have not been seen |
| `TOTK_COOP_EN_FLOCK` | on (`0` off) | a copy shows its owner's swarm members (a Keese swarm's bats, a Bee swarm's bees: the records of the swarm component [comps+0x498], no actors): the owner states each member's place in the swarm root's frame, turn, fade, flags and model scale, latest-only (ENM_FLOCK, 101) every other frame, and the copy's game writes them at the owner's instant it shows and does the member update's last step, the model's matrix, scale and update (`coop_enemy_flock.c`). Not run yet; PLAN.md "A copy's flock" has its pass |
| `TOTK_COOP_EN_CARRY` | on (`0` off) | what an enemy drives is its enemy's: the build its Rider's ridable belongs to (the ridable and every part glued to it) is put in the enemy-held set in both games, so the object sync neither sends it nor takes reports for it (nor for anything else an enemy holds), and the enemy's owner states each part's place and turn in the enemy's frame, latest-only (ENM_CARRY, 102), toward which the other game moves its own build's root (the ridable) by speed each tick, its glue carrying the rest, and puts the whole build at once when the root is over 0.5 m or 0.35 rad off (`coop_enemy_carry.c` coop_enemy_carry_tick). A part destroyed in the game that runs the enemy is told in the message's gone list (its key, for 3 s, when its life was 0 or the enemy was within 60 m of that game's Link) and the copy's game destroys its own part of that key; a destroy notice for a held part is applied only by the game that runs its holder, whose gone list then tells the rest (`coop_enemy_carry.c` "A part destroyed"). An enemy that rides nothing has what its Lifter holds ([comps+0x308], not an enemy) taken the same way, and at the let-go its owner states an empty build so the copy's game lets go at once. With the setting off the builds are still found while the checker records, for the carry test's record alone. First run shook (PLAN.md "The first carry run"); the root-only drive not run yet; PLAN.md "What an enemy carries or drives" has its pass |
| `TOTK_COOP_EN_CARRY_HOLD` | on (`0` off) | a copy's build that nothing holds up in its game (the Yiga rider's vehicle, which its owner's rider holds in the air by its own AI): the root is driven by speed between two puts at once too, its pull at most 15 m/s, and a put gives each part its owner's speed, so the build no longer falls between puts and through the rider's copy (`coop_enemy_carry.c` coop_enemy_carry_tick; move-tour-findings.md Assassin_Rider) |
| `TOTK_COOP_EN_TWO_STRUCK` | on (`0` off) | with one owner and two targets, the freshest blow of either player on an enemy run here makes that player its choice (held 3 s, then nearness), so it turns on its striker as a game alone turns a struck enemy on its attacker; its flinch and damage are already its own (blows whole), and while it fights its striker here the struck hand-over offer is held back (not for animals) (`coop_enemy_copy.c` two_choose, `coop_contact.c` this Link's blows, `coop_enemy.c` handover; two-player-fight.md section 10) |
| `TOTK_COOP_EN_TWO_PLAYERPOS` | on (`0` off) | an enemy run here whose choice is the other player asks the resident player's place (QueryGetResidentPlayerPos: the Chuchu's and the Frox's death modules) and gets that player's stand-in's place, not this game's Link's (`coop_enemy_copy.c` en_two_ppos_hook; two-player-fight.md section 11) |
| `TOTK_COOP_EN_TWO_CAMERA` | on (`0` off) | each game sends its camera as its camera queries answer it (NetState cam_*), and an enemy run here whose choice is the other player gets that player's camera from QueryCameraGetGameCameraWorldPosition (the Octorok's spring-out) and QueryCameraGetCameraWorldDirectionVector (the Wizzrobe, a Hinox module) (`coop_enemy_copy.c` cam_answer; two-player-fight.md section 11) |
| `TOTK_COOP_EN_HITFX` | on (`0` off) | a blow's spark and hit sound in the other game: a hook at the reaction request (main+0x2b4f008) sends each "Hit" request whose source is this game's Link and whose target an enemy of the sync, or the other way round, reliably (ENM_HITFX, 106), with its users cleared and its place less the struck actor's; the other game posts it with its own users, the sender's stand-in and its own actor of that enemy (`coop_enemy_hitfx.c`). Sent: an enemy's blow on the sender's Link, and the sender's Link's blow on an enemy the sender runs (not a blow on a copy there, sent whole: its owner's calc posts that). Posted at the manager the game's own posts pass, 120 ms after it came, unless this game's own calc posted one of that kind for that enemy and a stand-in in the last 0.3 s. Run: build/survey-hitfx4; PLAN.md step 3 part 8 has its pass and the first record |
| `TOTK_COOP_EN_WORN` | on (`0` off) | what an enemy wears (an Octorok's grass, a horn, a greave, a held weapon), gone by a blow in one game, goes in the other by its enemy's identity and slot (coop_players.c destroy_watch, worn_apply; PLAN.md "What an enemy wears, gone by a blow"); off, it is told as a placed object by each game's own world key, which does not match |
| `TOTK_COOP_EN_HAND_WARP` | on (`0` off) | the distance hand-over measures from the enemy's place before a warp while it warps: a step of 10 m or more between two looks holds the place it had before, until 0.75 s passes with no such step, then it is where the warp landed (`coop_enemy.c` hand_place). A Yiga's warp stands it one frame each at three or four spots 15 to 25 m off, and in the tester's play of 2026-11-22 the hand-over offered it from those spots. Not run yet |
| `TOTK_COOP_EN_AMBUSH_OWN` | on (`0` off) | an ambush (an enemy the auto placement makes near a player, which warps beside its target: NearCreatableEnemy_SpringOutPrepare) appears beside its own game's Link only, for an enemy made at run time (EnCell.rt; a placed hidden enemy, an Octorok or a buried Chuchu, still springs at either player): its appear place (QueryCalcAppearPos, main+0x25f0c1c) is refused when its base stands within 2 m of another player's stand-in and 4 m or more from this game's Link, the calc's outputs set to its own "no place" values (`coop_enemy_act.c` en_appear_hook; the tester's play of 2026-11-22, where game A's desert Lizalfos lay buried under B's stand-in for 166 s). Not run yet |
| `TOTK_COOP_EN_HITB` | on (`0` off) | an Aerocuda's Tgt bodies TgtArm, TgtTail, TgtArmWait in or out of the world as its owner's (`coop_enemy_copy.c` hitb_read, hitb_write) |
| `TOTK_COOP_EN_PART_TOMB` | on (`0` off) | a placed Dummy its enemy's AI deletes (an Evermean's tree) tombed and deleted in the other games 5 s later (`coop_enemy.c` "A placed part") |
| `TOTK_COOP_EN_DEVON` | on (`0` off) | a captain construct's fused device on or off as its owner's (its SpecialParts_IsOn), switched on the copy by the device's own on/off message (`coop_enemy_copy.c` "A captain's device"); acts only on a device fused to the copy's weapon (`TOTK_COOP_EN_ATTACH=1`); the message sent as the captain's node sends it (from the copy's queue to its attachment link's id); followed its owner's at the first try 5 times of 6 in its repro; `TOTK_COOP_EN_TEST_DEVON=<s>` asks each copy's device on from then |
| `TOTK_COOP_EN_RIDE_DECK` | on (`0` off) | an enemy standing on another enemy stated and put in its platform body's frame, against the deck as drawn this frame (PLAN.md, riders on a fort Talus) |
| `TOTK_COOP_EN_BOARD_DECK` | on (`0` off) | a fort Talus's boards stated and held in its deck body's frame, not its actor's |
| `TOTK_COOP_EN_BOARD_KF` | on (`0` off) | a board held on a copy's deck made keyframed while held, so its own constraint does not pull it off its owner's place (coop_players.c fix_held_release) |
| `TOTK_COOP_EN_SHS` | on (`0` off) | the Shooter-sleep replay |
| `TOTK_COOP_EN_ACT` | on for three Bokoblins (`0` off, `1` every enemy) | the action layer (below); every game in the session must agree |
| `TOTK_COOP_MOUNTS` | on (`0` off; on by default since 2026-11-23, the tester's "sync all animals") | horses and land animals |
| `TOTK_COOP_AN_KBS` | 80 | with `TOTK_COOP_MOUNTS` on: the animals' STATE budget in KB/s (`coop_animal.c`) |
| `TOTK_COOP_AN_NEARER` | on (`0` off) | an animal this game parks or leaves still goes only to a nearer player's game, or stays (`coop_enemy.c`, "To the nearer player's game" above) |
| `TOTK_COOP_CHECK_ANIMALS` | off (`1` on) | the checker's record lists every horse and animal the sync does not take, as role "u" (`coop_check.c coop_check_wild`) |
| `TOTK_COOP_FAR`, `TOTK_COOP_FAR_M` | on, 1000 | deleting far copies of run-time enemies |
| `TOTK_COOP_DEBUG` | off (`1` on) | the owner's and copy's `coop: en: pos:` lines that `tools/coop/en_report.py` reads |

For finding a fault (tests):

| Setting | What |
|---|---|
| `TOTK_COOP_EN_KINDS=<prefix>,...` | more kinds by name prefix |
| `TOTK_COOP_EN_LOG_KEY=<key>` | every action line ("told to its copies", the copy's per-call and per-second lines) and blow line of the one enemy with that key (16 hex digits, as the logs print it), past their caps (`coop_enemy.c coop_enemy_log_all`) |
| `TOTK_COOP_EN_NOSWITCH=1` | ownership runs, no copy is switched off or moved |
| `TOTK_COOP_EN_KEEP=<letters>` | put back a replay PLAN.md step 5 leaves out for the action layer's default names: `a` the node-armed attack queue (B.35a), `f` the effects started by key and the held effects (B.17a, B.23a), `s` a slot's shown byte (B.34), `d` the draw and put-away (B.11; read only with `TOTK_COOP_EN_TEST_SKIP=w`, as the replay is made for every copy since the seventh survey) |
| `TOTK_COOP_EN_TEST_SKIP=<letters>` | leave a part of the copy out: `b` take-over brain, `v` copy brain hold, `s` static body, `r` ragdoll refusal, `h` life write, `d` death switches, `t` target no-flicker, `q` the equipment user's update made for a create in flight on a copy in the reduced body, `a` the slot rates put back at a take-over, `l` the attack layer and hit-receive bytes while a copy runs an action, `n` the clip nodes moved with a written clock, `p` the play asked again when its owner's clock falls under the same command, `e` a slot its owner emptied removed, `k` (the other way round: turns a rule on) a copy's lost life with no blow of this player's left unsent, `x` a shot block's texts sent in the block (coop_enemy_shot.c texts_inline), `w` the draw word followed by a copy whose actions the layer runs (its own Drawn and Sheathed actions draw instead, as before the seventh survey), `f` a new copy's draws its owner stated before it appeared, `c` the pace a clock runs on at past the newest state (the stated rate instead), `g` a copy body's owner asked for it when a lifter here would lift it (the lift refused as before), `j` the owner's verb asked again with force at a take-over when the brain already holds it (PLAN.md, the Lynel's take-over stall), `o` a quadruped copy's RequestGear, StickX and gear not written, `u` an enemy run here not driven near another player's stand-in when its game thins it, `i` no rider stated on the enemy it stands on, `m` an owned enemy's LOD not held near another player's stand-in, `z` a copy's rider and board put on the deck's pose as the game reads it, not carried a frame on (coop_enemy_copy.c deck_now), `N` a copy's target slot 6 not given its owner's noticed player (coop_enemy_copy.c noticed_hold), `Y` a dying enemy dropped from the pose pick at its death (coop_enemy_pose.c), `L` a copy's LOD not held near this game's Link (coop_enemy_copy.c lod_hold), `R` a play its owner restarted between two states shown on from the earlier state's clock, past the clip's end, instead of from the later state's clock run back to the restart moment (coop_enemy_copy.c, the per-slot clock in pass 2), `I` a take-over with this game's BSA+0x26a8 not 0 never restarted on its old owner's word (its newest Act action no interrupt: coop_enemy_fx.c en_fx_owner_act_interrupt), as before, `S` a take-over's form and senses not given, and a refused start's not put back (coop_enemy_copy.c form_take) |
| `TOTK_COOP_WALL_STAMP=1` | the frame stamp is the performance counter at phase 0, not paced by the game's step (coop_sess.c coop_sess_phase0) |
| `TOTK_COOP_EN_TEST_BLIND=<s>` | take none of this game's own actors for that long after the session began |
| `TOTK_COOP_EN_TEST_SHADOW=1` | keep this Link where the first other player's stand-in stands |
| `TOTK_COOP_EN_TEST_KILL=<s>` | the nearest owned enemy loses all its life |
| `TOTK_COOP_EN_TEST_KILL_STUCK=1` | the test kill takes only a Gibdo whose node holds a stuck item in this game (coop_enemy_hit.c) |
| `TOTK_COOP_EN_ZSTUCK=0` | a Gibdo's stuck items are not carried to its copies; each game rolls its own |
| `TOTK_COOP_EN_TEST_HIT=<s>[,<points>]` | a made-up hit on the first copy |
| `TOTK_COOP_EN_TEST_OUTCOME=<s>[,<class>]` | made-up outcomes sent to an owner |
| `TOTK_COOP_EN_TEST_COND_OFF=<s>,<d>[,<prefix>]` | the game that runs the first enemy of that name prefix (default Enemy_Chuchu) states its Condition touch bits off for d seconds from s seconds after it first stated it (with TOTK_COOP_EN_COND=1) |
| `TOTK_COOP_EN_TEST_CHEM_OFF=<s>,<d>[,<prefix>]` | the game that runs the first enemy of that name prefix (default Enemy_Chuchu) turns its element generators off for d seconds at s, then back |
| `TOTK_COOP_EN_TEST_BLOW_WAIT=<ms>[,nohold]` | a blow sent whole is added only once it has waited that long (under 1000), so an offer meets a waiting blow; `nohold`: the offers do not wait for it, so a hand-over passes it on (`coop_enemy_hit.c`, "A hand-over's life") |
| `TOTK_COOP_EN_TEST_HAND_STRUCK=1` | an enemy struck by another game's player is offered to that game whatever the distances (`coop_enemy.c` handover) |
| `TOTK_COOP_EN_TEST_KEYS_NOWRITE=1` | the stated keys compared on the copy without being written (`en: key:` lines, check.py keys_judged): a key whose copy never differs has no fault |
| `TOTK_COOP_EN_TEST_EYE=1` | (in the copy's game) this Link's blow kept on a copy is put on the copy's weak point 0, at its hit centre, before the weak-point verdict, so a scripted swing makes the case an aimed arrow at a Hinox's eye makes (`coop_enemy_hit.c`; the lines "weak point 0 here" and the owner's "this game's test finds 0") |
| `TOTK_COOP_EN_TEST_POSE=1`, `TOTK_COOP_EN_TEST_POSEROOT=1` | bone place log; write the root from the pose (known to throw copies into the sky) |
| `TOTK_COOP_EN_TEST_GMC=<prefix>` | model controller dumps (read per cell inside `held_rebuild`) |
| `TOTK_COOP_EN_TEST_SHOTS=1` | log Shooter entries |
| `TOTK_COOP_TEST_FAR_COPY=<s>[,name]` | a made-up SPAWN, to test `far_sweep` |
| `TOTK_COOP_TEST_PUT=<s>,x,y,z` | this Link put there at that world second and held there, not told as a travel (`coop_notices.c travel_test`): `step4a_run.ps1` puts both Links before a camp lookout |
| `TOTK_COOP_TEST_STRIKE=<from>,<to>,<period ms>,<reach m>,<prefixes>[,<up m>]` | from world second `<from>` to `<to>`, every `<period>`, this Link put `<reach>` m from the nearest live enemy whose name begins with one of the `\|`-separated prefixes (within 25 m; one over 2.5 m above it is passed over for the nearest lower one), facing it, once each time (`coop_notices.c strike_test`): `tools/coop/survey.ps1` sets it 0.2 s before each scripted swing, so the swings land; with `<up>`, put that much above the enemy's origin, any height (a Talus's back) |
| `TOTK_COOP_TEST_VERB=<from>,<to>,<period ms>,<hold ms>,<prefix>,<verb>[,<slot>]` | from world second `<from>` to `<to>`, every `<period>`, each enemy this game runs whose name begins with `<prefix>`, within 40 m of this Link, is asked for action verb `<verb>` (a number: `build/re/enemy/verbs/action_verbs_ids.tsv`) on slot `<slot>` (0 Main) with the game's own action request, mode 1 and the force bit, then again each frame for `<hold>` ms (`coop_enemy_act.c en_test_verb`): `tools/coop/survey.ps1 -Cases` forces a family's special move with it |
| `TOTK_COOP_EN_ATTACH` | on (`0` off): a copy whose owner's construct has a placed Zonai device fused to its weapon gets this game's own actor of that device fused by the device's own call, main+0x4fd1bc, in its pre-calc, three tries, instead of a weapon made again by name (`coop_enemy_copy.c`, "A placed device"; research enemy/moves captain-attach.md) |
| `TOTK_COOP_KOROK` | on (`0` off): a hidden Korok found in one game is told to the others by its placement hash (ENM_KOROK, 113, reliable) when its blackboard IsChecked or its logic plug Appear turns true (`coop_korok.c`; docs/coop/puzzles-and-shrines.md "G") |
| `TOTK_COOP_KOROK_REWARD` | `both` (default): the other game writes IsChecked on its own Korok of that placement, so its own discovery event gives that player the seed and the save flag; a Korok not loaded waits until it loads; `solver`: nothing is sent or set |
| `TOTK_COOP_TARGET_WATCH` | on (`0` off): destroy_watch notes Korok balloons and targets (`FldObj_KorokTarget*`) within 120 m of this Link, not 20, so one shot from afar is told as broken (`coop_players.c dwatch_fn`; "E"); the other game takes it with the sender within 130 m, and by the nearest of its name within 8 m when its key is not found there (a pinwheel's or rail's) |
| `TOTK_COOP_WAVE` | on (`0` off): a swaying ground's six phases (GroundControlActor_WaveLoop) taken from the host, as a turning ground's angle is (`coop_ground.c`, "Swaying ground"; docs/coop/puzzles-and-shrines.md "Shrine machinery on a clock") |
| `TOTK_COOP_EN_SLOW_STATE` | on (`0` off): the owner states each enemy's time rate against real time in each slot's `trate` (actor+0x280 x layer 0's rate x the game speed), and its pace is measured against it, so a copy plays its owner's hit-stop, bow and flurry-rush slow motion from its first frame to its last (`coop_enemy_copy.c` slots_pace; facts/enemies.md 5.2) |
| `TOTK_COOP_EN_SLOW_ASK` | on (`0` off): a copy this game's own slow motion slows (its rate against real time under 0.9: a flurry rush, a bow aim) is asked of its owner (ENM_SLOW 116, latest-only, every 6 frames), and the owner runs its own enemy at the lower of its rate and the asked one: the step the frame driver hands the actor's calc (main+0x41bb20's x1) scaled, so its AI, moves and animation slow together. Asks from farther than 50 m are refused and an ask held past 15 s is no longer applied, both counted. Accepted: the owner's player sees that enemy slowed while the other player's stand-in rushes it (`coop_enemy_copy.c` "A slow asked of the owner") |
| `TOTK_COOP_RECALL` | on (`0` off): an object this game's Link rewinds with Recall counts as held here wherever a hold hands an object over (the object mirror's take-over, a placed object sent, the 5 s hold at another game's report, a build's island), so the caster's game moves it and the others see it fly back (`coop_ctn.c` coop_hand_has; puzzles-and-shrines.md "Recall on what another game drives") |
| `TOTK_COOP_BOSS_FLAGS` | on (`0` off): a boss arena's phase flags (31: the finale's waves and phases, the temple, mid- and maze bosses', the colosseum's) are shared while both players are in that fight (the same map, within 200 m), on their own path with TOTK_COOP_SHARE_WORLD off too, and the delay to each phase's event is counted (`coop_gamedata.c` "One fight, not one story"; puzzles-and-shrines.md) |
| `TOTK_COOP_SWITCH` | on (`0` off): a shrine's hit switch (SwitchHit, SwitchHitOnce, DgnObj_SwitchHitGravity) turned by its own AI is told by placement hash, and a game whose Link is in the sender's shrine map (its own view of the sender) sets the same AI bool "Active" through the blackboard's setter (`coop_switch.c`; puzzles-and-shrines.md "H, hit switches") |

## Checks

The mismatch checker judges what both games show. With `TOTK_COOP_DEBUG=1` each game writes `logs/check.jsonl`
(`runtime/coop_check.c`), read from its own memory: once a second every actor of a listed kind within 120 m of a
Link (name, place, rotation, life, actor state, death word, ragdoll state, drawn, each animation slot's command and
clock, each equipment slot's held thing, state and visible byte), and every frame the place, rotation and first slot of those
within 40 m, with the attack types it has armed (the arm call main+0x1bf20cc, from the clip, an AI node or the
arm replay); and as they happen, the effects and sounds an enemy starts by key (ELink main+0xa98cf8, SLink
main+0xa98d00, hooked for this) and the blows between an enemy and a Link (the contacts of a body's hit update,
main+0x300a30, read before `coop_contact.c` takes any out). An actor is named by its placement hash, else by the spawn
sync's key, else by its address (this game's alone); a Link by its player's id. Its role says what this game does
with it: o runs it for all, c a copy, l its own (unsynced) while this game runs it (`coop_enemy.c
coop_enemy_cell_runs`, the ownership pass's test), r its own while nothing runs it here, h held, n new (the second's
line has "v":2 since "r" came). The per-frame line also has each stand-in's weapon attack byte (EquipmentUser
+0x660) and its weapon's place ("sl"). With `TOTK_COOP_CHECK_ANIMALS=1` every horse and animal the sync does not take is listed too, as role "u", and each
quadruped's gait ("gq": its gear, RequestGear, StickX) is read at phase 0 every 15th frame (`coop_check_gait0`); every
frame a line "g" gives each synced horse's and animal's RequestGear and StickX within 40 m of a Link, which check.py
compares at the copy's lag.
check.py's section "Horses and animals" judges them per class (PLAN.md "Animals: one world", gate 1) when a game
logged `coop: mount: on`, or with `--animals` (a control); findings of an actor "u" in both records stay out of the
run's differences.
`tools/coop/check.py <dir A> <dir B>` pairs the two records by time and identity and lists each difference
that holds two seconds (shown in one game only, not run for all by exactly one game unless both games hold it
resting, place, rotation, life, death, ragdoll, drawn, command, equipment, a held thing shown in one game and
hidden in the other: "shown", records from 2026-11-18 on), the owner's draws and put-aways of what a slot holds
found in the copy's game (the record's "d" and "p" events, from the hook of main+0x4f59ec, keyed by the slot, with
who made it on a copy: "act" its own action, "sync" the draw replay; judged as the effects are, only while the other
game shows the enemy within 40 m, the copy's extras too), per copy against its owner the
lag, the place error at that lag, stutter, the share of frames with the owner's command, the animation's phase and
the attacks armed with the owner, the owner's effects by key found in the copy's game, every enemy copy's blow on a
Link while its owner had an attack armed (a shot, whose striking object is neither a body nor in the enemy's hand, is
counted on its own line instead: the blow event's "shot", or for a record from before 2026-11-18 the contact line of
the game's log), and each Link's blow on an enemy in its player's own game, with the other
game's stand-in contact listed as information (that contact never counts: `contacts_filter`; a Link's shot, an
arrow or the like, is counted apart, as a stand-in has no contact for it: the record marks it since 2026-11-18; a
game whose blows on enemies include none by its own Link id, other than the other game's stand-in contacts, leaves
the run not judged), and each copy that stood over 1 s in its own game while its owner's game stood in a menu or a
load (its place, turn, command and clock held from a moment in that stand; counted within 40 m of its game's Link,
when that game ran and did not leave the owner's offer of it untaken; PLAN.md step 4a item 8), and each enemy that
moved over 0.5 m/s for over 1 s with its first slot's command and clock held, in the game that runs it, from the
logged moment of a take-over on (a FAIL, unless in a ragdoll state or not alive; it prints how many take-overs of a
moving enemy it judged; PLAN.md step 4a item 9). An actor missing in a game that sat in a load, or in the menu stand
a load began, is not judged: that game lets its copies go there. The arming check leaves out a copy's frames while
its owner's game stood;
PLAN.md step 1 has the targets. `run_pair.ps1`,
`run_session.ps1` and `play_two.ps1` run it at the end. `run_pair.ps1 -Nudge <t>,<s>,<m>` plants a desync to show
it is found (`TOTK_COOP_TEST_NUDGE`: game B shows its first enemy copy m metres off for s seconds).

`tools/coop/en_bench.ps1` runs fixed two-game cases on the camp save and judges each from both games' logs with
`tools/coop/en_report.py`: the two tables equal at the end, no leak, the copy's actor within 1 cm of its owner's
enemy standing and 12 cm moving (95th percentile, measured where the copy's actor stands, `en_copy_precalc`'s
`coop: en: pos:` lines, `TOTK_COOP_DEBUG=1`), the same animation command in 95 % of samples. A FATAL line fails a
case; a case whose event did not happen is "not judged", and a run with nothing judged exits 2. The tables and the
shot counts are the sync's own records, kept for finding a fault; a test passes on the checker's report (PLAN.md,
rule 3), which en_bench does not run yet.

## Built but off or not confirmed

### The action layer (on for the Bokoblin line's judged names; `TOTK_COOP_EN_ACT=0` off, `1` every enemy)

`coop_enemy_act.c`. On by default since PLAN.md step 5, with every verb (`act_default`, exact names), for the names the
checker judged as copies: step 5's `Enemy_Bokoblin_Junior`, `Enemy_Bokoblin_Guard_Junior` and `Enemy_Bokoblin_Dark`
[read: role "c" in play1 to play6 and the step 4a runs], and since step 6.1's switch-over `Enemy_Bokoblin_Middle`,
`Enemy_Bokoblin_Guard_Middle`, `Enemy_Bokoblin_Guard_Junior_Cliff`, `Enemy_Bokoblin_Senior` and
`Enemy_Bokoblin_Armor_Senior` [read: judged both ways at step 6.1's four places, the checker passing on every judged
copy]. Their graphs are F01's, F05's (node for node F01's) and F10's, so step 5's reasons for leaving their replays out
hold for all eight. The rest of the line (Guard_Middle_Cliff, told at the plateau but never in either game's records;
the Ambush, Golem_Fort and TreeHouseTop forms, NoSleep_Junior, Sniper_Junior, Armor_Junior, Armor_Middle and
Armor_Dark, no placement a run reached) and every other enemy stay off by default. `TOTK_COOP_EN_ACT=1` turns it on for every enemy as the step 2 to
4 runs had it; `TOTK_COOP_EN_ACT_FAMILY` (name prefixes) names the enemies in either mode. Every game of a session must
have the same setting: the owner decides what is told, and the copy's game leaves replays out by its own. A name the
prefixes let in that is not one of `act_default`'s keeps every replay of the mod's (`en_act_replaces`): PLAN.md step 6
runs a family's actions that way, with `TOTK_COOP_EN_ACT_VERBS=all`, before its replays come out
(`tools/coop/step6_run.ps1`). The first-action line says which setting let the name in and whether its replays are
kept.

The owner sends each action request its enemy asks of any of its five slots (ACT: the slot, the
request, the variation and the form key's text) whenever it is for a listed verb (`en_act_owner`; every verb for the
default names, else 131, 145, 108; `TOTK_COOP_EN_ACT_VERBS`, a list or `all`, for every enemy), and
once more, as a stop, when it no longer is. The first told action of each actor name is logged once ("the first action
of a ... is told to its copies (the layer on ...; its replays kept)" or "...; the replays step 5 took out stay out)"),
past the told line's cap of 80. For slots 1 to 4 verb 0 (None) goes as that slot's stop once after a told
request (the copy's stop is the game's own None; the scheduler's fill asks None of empty slots over and over). It keeps the
last verb, variation and form per slot, and tells mode 1 when any of them changed. An interrupt request (flags bit
0) is told, with a mark, only for the light reactions (verbs 151, 152, 155, 160, 162, 164, 166, 167, 169, 173, 237);
the heavy ones (death and the rigid-body reactions) are a stop. A form the receiver would refuse makes the request a
stop. The receiving game checks the message (`act_msg_ok`): from the enemy's owner, slot below 5 and the request's
own, verb in range, flags only bits 0 and 8, numbers finite or NaN and within 1e5, texts ended and printable, the form
one of the known keys or empty. It keeps one queue per copy and slot. The copy makes the requests on its own slots
when this game shows the owner at the request's time (`en_act_precalc`): first the owner's form, by the game's own
setter (main+0x88d524 then main+0xd141fc, or for the default form main+0x88d524 with the default key and
main+0x88d794, as OneShotBSAChangeForm and OneShotBSAResetForm do), with the text kept in a table never freed; then
Main, then the other slots that hold a request, after writing the owner's controller move state and velocity
(`cct_write`). An interrupt runs with bit 0 cleared; the force bit 8 is kept only on the call of a request just
taken. Under that call (`tl_act_actor`) `en_copy_hook` lets the one call tree through the switch. A
node tick of the copy's own (the node's actor, [[[node+8]+8]+0x1f8], is the marked one) whose class is in
`coop_enemy_act_deny.inc` (276 classes in 10 categories) is turned away and marked succeeded (`en_act_tick_seen`); a
node of another actor under the mark, were one calc ever run inside another's, is judged as outside it. A play the action asks for is answered "played" and not made, since the copy's slots
already play the owner's commands (`TOTK_COOP_EN_ACT_PLAYS=1` lets them through). A stop, or for Main nothing for
half a second, asks Main for Wait (verb 40) with mode 1 once, and a slot 1 to 4 for None with mode 0, as the game's
own fill (main+0x46f020); slots 1 to 4 keep their request until told and ask it again each frame with mode 0. A copy
that thinks again (`en_act_leave`, from `en_copy_precalc`) drops its queues and asks None of each slot 1 to 4 that
holds a started request other than None; in the game that now owns it that None is told to the other copies as the
slot's stop. A cell's queues are also dropped when `map_touch` starts the cell for another actor, and a queue whose
copy has had no calc for 5 s is taken as free by `en_act_msg`. While a copy runs an action the
ARM replay is skipped and an effect its own node started is not started again. For the default names the ARM replay
is left out whatever the copy runs (`en_act_replaces`, PLAN.md step 5), and so are the stated effects by key and held
effects (B.17, B.23): each stated request or effect dropped is logged ("arm: step 5:" or "fx: step 5: ... not made
here"), and `TOTK_COOP_EN_KEEP` puts them back. The swift-attack bit, the magic weather and the pick-up, which share
`coop_enemy_fx.c`, stay.

Under the same mark, whichever node makes the call, `en_act_refuse` skips the engine functions an action's outward acts
end in, with the game's own "nothing done" answer (facts/enemies.md 4.1): the actor create (main+0x599670, 0 and error
code 1), the equipment creates (main+0xaf100c, main+0xc4961c: 0, at their entries), equipment mode 0 (main+0x4f59ec,
a drop where it is; modes 1 and 2 run), the drop and throw records (main+0x1b738e4, main+0x1b73be4), the remove
(main+0x1b70a04), the pick-up (main+0x1d71dfc: 1), the lifter's throw (main+0x1ba796c: 1), the Shooter's prepare
(main+0x1bf8df4: -1), shoot (main+0x1bfbaa4, main+0x1bf8f74, main+0x1bfbb28: 0) and sleeps (main+0x1bfa698,
main+0x1bfa4e0, main+0x1bfa87c: 0), the death requests (main+0x1953184, main+0x1b4b738: 1), the drop now and reserve
(main+0x1b55b48, main+0x1b55bb4: 0), placementSetDead (main+0x195321c), the game data Bool64 setter (main+0x2ab6dcc)
and the noise producers (main+0x1f40d34, main+0x4cac5c). The equipment user's entries and the pick-up are refused only
when the actor they name (the holder [x0+0x18], the picker x1) is the marked copy, and logged "let through" otherwise;
the rest are refused under the mark alone, a death included, since an action asks deaths of other actors too (its
weapon, a lifted actor). Each (function, caller) pair is logged once with the last node class the action ticked, and
the per-call line counts the refusals. The calls are routed as before: `en_copy_hook`'s marked block for the
`COOP_HOOKED_EN` addresses, `coop_spawn.c coop_hook` for the creates, `coop_life.c` for the deaths and the prepare, each
asking `en_act_refuse` first. The mod's own replays run before the action call, outside the mark.

The five slots, the light interrupts and the form key (PLAN.md step 3, parts 1 to 3) are built and not yet run. `TOTK_COOP_EN_ACT_ALLOW` and `TOTK_COOP_EN_ACT_DENY` change
the deny table for a test. PLAN.md lists what was measured with it.

### An arrow's charge (`TOTK_COOP_EN_CHARGE`, on; not compiled, not run as of 2026-11-29)

`coop_enemy_shot.c`, "An arrow's charge"; the game's side is facts/elements.md 7. The owner reads its enemies' EU+0x3f00
at phase 0 (`charge_owner_scan`) and states it as ENM_SHS with fn main+0x1b7b808: a1 the rate's bits, a2 the count of
draws with the stage above it (0 not drawn, 1 drawn, 2 drawn past 1), seq its last stated shot. It goes at each change of
count or stage, at each 0.1 of rate and every 30 frames while drawn. `charge_take` takes it from the enemy's owner only,
into a ring per copy (`chq`); `charge_precalc`, after the frame's shots and sleeps, takes up each word when this game
shows that owner at its time and has made the shots before it, and gives its copy's EU the rate by the game's own
setter. The setter's frame bits, the arrow's blackboard and the fruit's effects are then the game's.

- A draw begins once: it waits (45 frames at most) for the copy's fruit to be on its arrow, as the game starts the
  sparks on that one frame only; one past 1 already is begun at 0.02, the complete frame following on the next.
- A draw whose end was lost is ended for a frame before the next. No word for 120 frames is a rate of 0.
- A change of owner: `charge_drop` (from `en_shot_end_held`, in both games) sets 0; the new owner's action starts anew.
- A Bokoblin kind whose copy runs its action (`coop_enemy_act.c`; the setter's nodes are not in the deny list) and has
  begun the draw itself is left to its own node until the owner's draw is over.
- The stuck arrow, the flight and the field at the landing are as they were: none of them reads the rate.
- The draw also moves the copy's bow, whose own update (main+0x1c971a0) reads the rate (`BowChargeRate`), and the plain
  arrow's own charge light.

Record and check: `charge_rec` watches each woken fruit's two effect handles in both games and writes check.jsonl "ac"
lines ("fruit", "on", "full", "off": coop_check.c `coop_check_charge`); check.py `charges_judged` pairs them by enemy and
arrow record. The fault of 2026-11-29 reads "the draw's sparks in its owner's game only" (`tests/coop_check_charges.py`).

### The Shooter-sleep replay

Runs since commit 6287624e (see above). Not confirmed in play.

### Horses and land animals (`TOTK_COOP_MOUNTS`, on; `=0` off)

`coop_mount.c`. Horses and animals become kinds of this sync, with their gait values, a horse's tack and riders in
MOUNT; a ridden horse belongs to its rider's game (`coop_mount_claim`, `coop_mount_keep`, `coop_mount_ridden` in
`own_pass`). PLAN.md "Animals: one world" is the plan; gate 1 turns the setting on. Built, not run:
- **One rider, one owner** (`coop_mount.c`, changed 2026-11-29 after the hand play of that day; not compiled, not run). The
  rider's game runs the mount. The mount's owner settles who that is:
  - A game whose Link sits on another game's mount claims it once (`coop_mount_claim`): not while another player's Link
    is stated on it (`coop_mount_other_rider`), not in the first second under a new owner that has stated no rider yet,
    and one entry at most every 2 s.
  - A change of owner keeps who was last stated on it for 2 s (`coop_mount_owner_changes`), though the statement itself
    is forgotten. Before, it left nothing, and both games claimed again every frame: 808 changes in 12.5 s.
  - A Link seated while its own game ran the mount, or whose game has run it for 1 s, is the rider. A claim that crossed
    it is taken back, once a sitting. The other game then hears the rider stated and puts its own Link off after 0.5 s
    (main+0xc448c8, as the Player's own controls do).
  - No touch and no platform rule takes a mount another player's Link rides.
  - The seat claim main+0x502e60 is refused, before any write, for a mount another game's rider is stated on, the 2 s
    after a change of owner included (`coop_mount_ride_hook`).
  - Two claims at one epoch go to one game (`en_apply_owner`), and the other's Link is put off. A lost MOUNT is sent
    again with the next STATE; an owner in a menu keeps its rider; one in a load or gone loses the mount as before.
- **The ridden state** (`lynel_rodeo`, `TOTK_COOP_RIDE_RODEO=0` off; not run). A Lynel's graph asks its rodeo verb, 26, once
  when a Player is found on it. Turned away by the hold after a take-over, that left it fighting with its rider seated for
  good. A seated Lynel in any other verb for half a second is asked it again, five times a sitting at most.
- **The rider on the copy** (`seat_bone_note`, `TOTK_COOP_RIDE_BONE=0` off; not run). The seat bone is read at phase 0, as the
  frame before drew it, against the copy's actor, and the stand-in is put there times the actor's place now. Read when
  the stand-in was placed, it was the bone before or after this frame's model phase as the jobs fell. Its clips and the
  mount's are shown at one instant: both step the one session clock of that player (`coop_sess_clock`).
- **What each mount has** (read unless it says seen):

  | Mount | One rider, one owner | Rider on the copy |
  |---|---|---|
  | Lynel | fixed (failed, seen 2026-11-29) | fixed (failed, seen 2026-11-29) |
  | Horses: own, wild, tamed, giant, skeleton, after a Stal rider | fixed, the same path; one mount and owner change worked (seen, survey-horse-mount5) | fixed (failed there, seen) |
  | A horse an enemy rides | a Link's seat on it is refused in the other game (rider 0xff) | the copy rider sits by the game's own ride call |
  | Bear, deer | the horses' path, never seen | the horses' path, never seen |
  | Like Like, Frox (the mouth) | the same rules; the seat is refused while another is in it | the seat bone, as above; never seen |
  | Ridable donkey, sand seals, wagon seat | unknown: their types are not in the Link's mask 0x101b (R42), so another claim seats it | unknown; a seal tows its rider |
  | Kohga, Yiga and construct seats | enemy riders: carried with the build (`coop_enemy_carry.c`) | the same |
  | Control sticks, dragons | the entity sync and `coop_dragon.c`, not this | not this |

  What the other game shows of a rider: the gaits, jump, braking, bucking and the rodeo by the mount's STATE and MOUNT (a
  walk, a gallop and a jump seen), saddle and bridle by MOUNT's tack (read), getting off and the throw by rider 0 and
  the Link's own place (seen 2026-11-29), torch, bow and blows by the stand-in's own sync, as on foot (read), dying on
  it likewise (unknown). Mounting has no path of its own: the stand-in goes to the seat when MOUNT says so (guess: a
  jump of up to the seat's height in one frame).
- **The check**: `python tools/coop/ride_check.py <game 1's record> <game 2's>`, and in check.py: owner changes a second,
  two riders, a rider seated with a Lynel fighting, backward steps, and a rider that snaps off its seat. The record of
  2026-11-29 fails all five.
- **Gait.** RequestGear (an int) and StickX go in STATE by the quadruped gear path (`coop_enemy_copy.c gear_family`
  takes every `Animal_` and `GameRomHorse` name; one with no Quadruped component states none). MOUNT carries the
  kind's other floats, read and written by name (the animation blackboard's getter vt+0x170 and setter vt+0xa8), each
  name only its own ASB's keys (`coop_mount.c gait_names`). A received MOUNT with a value not finite, a rider's
  place over 10 m off or a seat or type out of range is dropped (`coop_mount_take`).
- **Send rate** (`coop_animal.c`). An owned horse's or animal's STATE goes by its distance to the nearest Link of
  another game: within 40 m every frame (as an enemy), 60 m every third, 120 m every twelfth, else once a second; one
  standing beyond 40 m once a second; 3 frames after a change. Once a frame the owned animals are ordered: the kept
  ones first (within 40 m, a target naming a player, a battle verb 6, 10, 12 or 22, or ridden by this game's actor), then the
  rest nearest first, against `TOTK_COOP_AN_KBS`. A kept one keeps its tier. Any other one past the budget drops
  tiers until it fits or is sent once a second, so the farthest are cut first.
  - With `TOTK_COOP_DEBUG=1`, once a second: `coop: an: sent: ...` and `coop: an: tiers ...`, each animal's worst
    tier, its base tier, k when kept, and its distance.
  - A copy past its newest state goes on along that state's velocity for up to 0.25 s (`en_copy_phase0` pass 2).
- **Hand-over.** An animal is offered within 50 m (`HAND_AN_M`), and a pack (one name within 30 m) goes to the game
  that runs most of it (`coop_enemy.c pack_to`).
- **To the nearer player's game** (`coop_enemy.c` own_pass, an_nearer, an_offer; `TOTK_COOP_AN_NEARER=0` off). An
  animal this game no longer runs while its actor is here is offered only to a running game whose Link is nearer by
  6 m (`AN_GAIN_M`), and kept with none, never to everyone: an offer to everyone that no nearer game took rested, and
  the first game to run it claimed it, the farther one too (Fox_A in build/beh-p4-unarmed-bokoblin, parked by B's own AI
  35 m from B's Link, went to A, 70 m off). One this game runs but leaves still for 1 s (the reduced body or its LOD's
  thinning mask on every calc entry and no AS_update, ours or the game's: `EnCell.own_live_ns`, set in
  `coop_enemy_copy.c` clip_drive, set again at each change of owner) is offered so too. Both wait 6 s after a take
  (`HAND_HOLD`) and use the hand-over's budget
  and its "offered to player N" line. An animal whose actor is gone here is still offered to everyone, as any enemy.
  Not a horse this game's actor sits on, its player's own horse, or what this Link stands on.
- **The table.** The once-a-second table line also gives the peak entries since the session began and the entries
  refused for a full table.
- **Gone without dying** (message 104, `coop_animal.c`). An owned animal deleted by its own AI node (the delete
  request or its fade form from main+0x2534c7c, 0x2534c98, 0x2534d34 or 0x2534d50, `coop_life.c`) ends at phase 0:
  - one left with reason 0 (a flight's end) and placed is tombed for the life;
  - ENM_AN_LEFT goes to every game, whose copy is put away. The placement's dead call is made only for a tombed one.
  - The entry is freed everywhere with no rest record.
  - An actor being put away is not claimed again (`cell_resolve`).
  - Before this, the game that ran it offered the entry, and another game took over an animal that stood on alone.

## Leftovers in the code

- `runtime/coop_hooks.h COOP_HOOKED_EN` still lists game functions with no handler: main+0x2314ab0, 0x42ec98,
  0x1b87a9c, 0xa70a1c, 0x4e603c and 0xc448c8. Each costs one test on every call of that function.
- Comments that no longer match: `coop_enemy.c`'s file comment and the net tick's first log line still say
  `TOTK_COOP_ENEMY=1` turns it on and that an older enemy sync in `coop_world.c` keeps other kinds (it is on unless `0`,
  and the older sync is gone); `cell_resolve` names `coop_world.c` for `coop_world_spawn_key` (it is in
  `coop_spawn_sync.c`); `coop_mount.c` gives MOUNT as
  type 66 (it is 70); the flinch comment in `en_copy_phase0` pass 2 describes a request no longer made;
  `coop_contact.c`'s file comment still names a device hit test and the HIT channel's contact packets, both removed.
- Logging not behind `TOTK_COOP_DEBUG`: `held_rebuild`'s "(test)" lines, the copy's hidden-mask and battle-info lines
  in `en_copy_phase0`, the action layer's SensorHit line.
