# The entity sync (contraptions), as built

This page says what the contraption sync does now, read from the code on `main` (2026-11-17). The code
calls it the **entity sync**: what it keeps the same is any *entity* (a Zonai device, an Autobuild part, or anything
glued to one), and a contraption is one island of entities. Hence the page's name.

Its specification and the older design pages were removed on 2026-11-17 (their game facts are in
[facts/](facts/README.md); the pages are in git history, commit 2604efb8); an "S n.n" or "v3 NN" in a code comment
names one of their sections. Where anything and the code differ, the code is what runs. Code is cited as file and function. "Not confirmed" means the code says it but no run this page could check shows
it.

## What a player who joins late or comes back gets (read 2026-11-25)

A joiner misses what is sent once and not kept. Each sync, read:

- **Enemies, horses, animals:** the enemy sync's burst on a join, a return, or a load: claims, declarations,
  tombstones (enemies killed, kept for the Blood Moon's life number), resting records. Boss modes ride their STATE.
- **Koroks found:** none is given to a joiner ("Only if there", 2026-11-30). The burst names those found before only as not
  theirs (`coop_korok.c coop_korok_burst`), so that what the others show of a solved puzzle is not done in the joiner's game.
- **Entities (devices, glued or grabbed map objects):** every island owned here is stated at a join. DEAD and GONE rows
  last 10 s, so a joiner does not hear of a placed map entity destroyed earlier (as below).
- **Destroyed placed objects and cut trees:** told once to the games there (OBJS kind 3), and kept for the session in
  a log (`coop_players.c`, "The session's destroys", 2026-11-25): sent in the enemy sync's
  burst, applied in a game where the object stands loaded later (key, name, a standing actor within 2 m of the logged
  place, destroy_apply's guards), a cut tree with its logged pieces. Cleared at a Blood Moon (the life number); an
  entry whose object stands again in a game that had it gone is dropped there. Placed map entities' DEAD rows still last
  10 s; their destroy goes by this log when the object watch saw it.
- **World progress** (chests opened, shrines, quest flags) is each player's own. A boss fight's phase flags are shared in
  the fight alone (`coop_gamedata.c`).
- **Time of day and weather:** follow the host continuously. **Loose objects and drops:** sent continuously while
  within 20 m (drops 100 m) of a Link. **Enemy drop chests:** stated once a second.
- **Placed objects moved:** the mover's game sends a moved placed object, at rest too, whenever any player's Link
  (a joiner's too) is within 20 m of it, while that game has it loaded (`coop_objects.c prop_fn`, its touched entries
  kept). Once the mover's game has unloaded it, loads or has left, the game that still has it states it where it stands, so
  the mover's own, made again as it loads at its place in the map [inferred: main+0x5993d0's callers all take the
  placement], goes where it was left ("Two games and one placed thing"; loose bodies alone, no pick-ups: history/PLAN.md F10).
- **What an enemy wore, gone** (OBJS kind 5 carries the live break): a copy compares what each equipment slot holds
  with its owner's stated equipment at every look and lets go of what the owner's lacks after three looks
  (`coop_enemy_copy.c`, the equipment compare), so a joiner's copy drops a helmet broken before it came.

## In one paragraph

Every entity has one id for life and one **owner**, the game that simulates it. Entities joined by glue form an
**island**, which has one owner. The owner reads its own world every frame and **states** each island whole to every
other game (ISLAND), and sends a fast pose with the devices' state (POSE). Every other game holds a **copy** and
**reconciles** its world toward the statement: it makes what is missing, replays deaths, breaks glue the statement
lacks and makes glue it has. A copy is moved by a velocity **drive** toward the owner's pose, and **gates** stop game
code in the copying game from pushing it. Ownership moves only when the owner answers a request (TAKE, then GRANT or
REFUSE), or by a claim when the owner is gone, loading, paused and silent, or offers the island.

## Files

| File | What it holds |
|---|---|
| `runtime/coop_ent.h`, `coop_ent_msg.h` | Types (`Eid`, `Ent`, `Bond`, `Island`, `Stated`, `Grp`) and the wire structs, types 40 to 55. |
| `runtime/coop_ent.c` | The table, the event ring, reading the world into bonds and islands, the sets the hooks read, the group views, the order of a phase-0 pass. |
| `runtime/coop_ent_own.c` | Ownership and every message: statements, POSE, TAKE/GRANT/REFUSE, REQ, DEATH, INDEX, NEED, OFFER_ALL, the pause queue. |
| `runtime/coop_ent_rec.c` | Reconcile a copy to its statement; break and make one bond; glue across two owners. |
| `runtime/coop_ent_id.c` | The identity of new actors; the hooks' events (create, delete, death, glue, grab, toggle). |
| `runtime/coop_ctn.c`, `coop_ctn.h` | The code that touches the game: the drive, gate G1, devices, deaths replayed, burning, springs, a rider's weight, the recipe and the copy maker. |
| `runtime/coop_ent_hooks.c` | Where the sync runs from each frame, and the copy gates (`coop_phase0_hook`). |
| `runtime/coop_life.c` | Lifetime hooks used here: G4 (no local death for a copy's part), I16 (stand-ins never collide with parts), the bond maker's capture, the delete hook. |
| `runtime/coop_ent_log.c` | The session record and the tester's mark key. |
| `runtime/coop_ent_bench.c` | The per-second audit's entity part, and the test bench (`TOTK_COOP_BENCH`). |
| `runtime/coop_autobuild.c` | Autobuild research tests (`TOTK_COOP_TEST_AB*`); not part of the sync. |

## Threads

- **Phase 0**: `coop_ent_hooks.c coop_ent_seq_calc` -> `coop_ent.c coop_ent_phase0`, at GameDataMgr::calc
  (main+0xa72b00) outside the parallel actor update. Everything that walks or changes the table or the world. Holds
  `ent_lock`.
- **The co-op tick**, only while another player is in the session: `coop_ent_hooks.c coop_ent_tick` (from
  `coop_hitchan.c coop_hitchan_tick`): the object mirror's answers (`coop_ent_mirror_tick`), the drive
  (`coop_ent_drive` -> `coop_ctn.c ctn_drive`), a save's devices, the bench, the session record.
- **The net tick**: `coop_ent.c coop_ent_net` (from `coop_spawn.c coop_tick`): the heartbeat's PAUSED and LOADING flags,
  and while paused or loading the pause queue, GRANT and REFUSE, and TAKE answers.
- **Any game thread**: hooks read the published sets (`ent_set_has`) and post events to a ring (`ent_post`).

Reliable messages and join/leave events reach the sync through its own reader of the transport's inbox
(`coop_msg.c`, `COOP_MSG_ENT`), which `coop_ent.c ent_reader_open` opens at the first poll. The enemy sync reads the
inbox first in each poll; a reader that is not open has its messages dropped (with one log line).

The order of a phase-0 pass (`coop_ent_phase0`): peer events; the pause queue and the transport's messages; the latest
POSE, APPLIED and INDEX; the ring's events; each entity's liveness and main-body matrix (`world_caches`); creates and
the copy maker; bonds (every 250 ms, or at once after a change); islands; this Link's hold and ride; islands again;
timers; this game's grabs and rides, and glue operations; sending; reconcile (not in a load); the kept device code
(`ctn_phase0_kept`); the published sets and group views (`publish`); a status line.

## Identity

An entity's id is `Eid` (`coop_ent.h`): the incarnation of the game that made it and a serial, or incarnation 0 and
the map key for a placed map actor.

- **A device this player puts out.** The async create (main+0x599670) is hooked (`coop_ent_id.c
  coop_ent_create_hook`). It decides by the caller: the Autobuild part maker (lr main+0x1d3bb98) mints a **preview**
  per maker run; a capsule opening (lr main+0x1b7f8c8) mints only when this game's Link opened it; any other `SpObj_`
  create asks the object mirror. When the game marks the actor created (main+0x54cb00, `coop_ent_created_hook`) the
  decision becomes an event, and phase 0 mints the Eid (`ent_ring_events`).
- **Autobuild previews** are not sent. A maker run is confirmed together once each of its parts has shown the
  hologram bit (SPR +0x20 bit 51) and every bit is clear again, and no bond is queued (or a second has passed since the
  bits cleared). A run whose hologram never showed waits with no limit (`coop_ent_id.c ent_ring_events`).
- **Anything glued.** An actor that becomes an end of a real glue edge and is no entity yet is entered
  (`coop_ent_id.c ent_enter_glued`, from `coop_ent.c bonds_read`). The object mirror is asked its name on the co-op
  tick, and `entered` makes the Eid: a map actor by its key; an object the mirror has a pair for by (owner's
  incarnation, `0x80000000 | id`), so two games that enter one thing mint one entity; else a new serial.
- **Things that stood there before the players met** (placed while alone, left of an earlier session): one set for all,
  nothing deleted (`coop_ent_saved.c`). Written, compiled, not run (`tools/coop/saved_test.ps1`). No save holds one: no save key
  (GameDataList) has a name or place of a thing put out, and one out of its range is made again by no code.
  - *Who tells first:* the game that hosts the session (its relay runs in it; `COOP_CTR_HB_HOST` in its heartbeat); with a relay of
    its own, the lower relay id. Nothing is deleted on this answer: a wrong one costs a thing shown twice.
  - *What stood there* is listed on the co-op tick once the game runs with another player there, and again after each load: actors
    with a SpecialPower receiver, no map placement, no copy, not fused. A device with no identity is given one; a build's parts
    have one from its glue. Until it is looked at nothing is told of it (`ENT_HELD`, in no island).
  - *The other game looks*, once the first has told (`COOP_CTR_HB_TOLD`) and its index agrees: the nearest of the name both ways,
    within 0.75 m and 30 degrees, is the same thing, and this game's actor becomes that entity's (no create, no delete; not
    `ENT_COPY`, so it stays when its owner goes, and is never deleted to be made again whole). A build is the same only as a whole
    island. One with none of its name within 10 m is told as its own. One with one near, and not at the place, cannot be told
    apart: it stays in its own game until its player takes it in hand.
  - *No copy is made here* before the look (`ent_saved_waits`): it would stand in the thing's place.
  - *A load in the session:* the game that loaded looks, at everyone's (its world has none then: a save holds none). *A player cut
    off who comes back* without a load: the ids are the same, and the greater epoch owns; what either put
    out meanwhile is looked at as at the first meeting. *Not loaded then:* there is no such thing.
  - Batteries and autobuilt parts are like any; a same thing is paid for by its owner, as a copy is.

## Ownership

`coop_ent_own.c ent_apply_owner` is the one rule for taking an owner from a message: a pair is taken only if its epoch
is greater, or equal with a greater incarnation. All members of an island share the greatest epoch.

- **Claim** (`own_claim`, epoch + 1): a grabbed map entity nobody owns; a request whose owner left, is loading, or is
  paused and silent for 1 s while not holding or riding it; an island whose owner left the session 2 s ago (not within
  3 s of this game's own reconnect); a switch asked of a paused, loading or gone owner.
- **TAKE** (`own_causes`, `own_grab`, `req_send`): this Link's Ultrahand takes hold of another game's entity
  (TAKE_GRAB), or this Link rides another game's steering stick (TAKE_RIDE). Sent again every 0.3 s.
- **The owner's answer** (`take_in`): GRANT at epoch + 1, to everyone, when the island is idle (not held or ridden
  there), not offered, and the asker's digest and layout agree with the owner's. Else REFUSE: not the owner (the
  request is forwarded once to the owner named), stale, held, or ridden. An island that is offered, or an owned
  entity with no stored island, gets no answer (`take_in`). A GRANT is sent again every 0.5 s until the new owner is
  heard or 5 s have passed.
- **A grab or ride that is not granted**: a refusal, or 1.5 s with no answer, ends this Link's hold with the game's own
  refusal message (0x20510006, main+0x2b76c34; read back and sent up to three times, `own_end_hold`) or its ride with
  the game's get-off (main+0xc448c8, `own_end_ride`). A grab of an island whose owner holds or rides it is ended at once,
  with no TAKE.
- **The seat claim** (main+0x502e60, `coop_ent_id.c coop_ent_seat_hook`) is refused on a stick of an island whose
  owner holds or rides it.
- **An unload** of an owned entity with no delete seen freezes its island and offers it for 2 s (POSE with the offer
  flag, `own_unload`). With no claim, each member whose actor went is stated GONE (a map entity: FREE, nobody's).
- **A load**: OFFER_ALL to everyone at once and every 0.5 s while loading (`own_net`).
- **Paused or loading** (no phase 0 for 300 ms, `ent_paused`): incoming messages wait in a pause queue of 1024; GRANT
  and REFUSE are still taken from the net tick, and TAKE is answered there while paused and not loading (`own_net`).
- An entity this game owns, alive by the table, with no actor here for 3 s, is stated GONE (FREE for a map entity).

## Statements and copies

**ISLAND** (`coop_ent_own.c stmt_build`, reliable, in pieces of one transport payload): the island's members (id,
owner, epoch, life, death kind, green, the mirror's name for it, actor name, scale, radius, its pose relative to the
root), its bonds (the two ends, their body keys, the relative pose), the far ends (other owners' entities glued to it),
and for an island of 2 to 21 members with no far end the **recipe**: the game's own record of the group, taken from its
history writer (main+0x1913694, `coop_ctn.c ctn_recipe`). A statement is owed to a peer when the island's digest
changes, and sent in order while the queue takes it.

**POSE** (latest per island): the root's main-body matrix and velocity, the owner's clock, the class (idle, held,
ridden), the offer flag, who pays, and per member the device bits and floats. 30 a second while a member moved in the
last second, once a second at rest, at once on a class or device change.

**APPLIED** (once a second, from each copy's game): the digest it has and its reconcile state. **INDEX** (every 2 s):
a count and hash of what the owner owns, to find what a copy still holds that its owner no longer has; NEED and
INDEX_END answer it.

**Reconcile** (`coop_ent_rec.c rec_one`, per statement):

1. Deaths and goings are replayed whatever the distance: a death with its kind (`ctn_death_put`), a plain delete, or a
   GONE copy deleted.
2. If members are missing and this Link is out of range (the smallest member radius less 10 m less the island's
   reach, at least 15 m, from the newest root pose), the copy is FAR and nothing is made.
3. If nothing of a 2+ island is here and a recipe came, the island is made whole by the **copy maker**: the game's own
   Autobuild part maker and confirm, run from the owner's record, at no cost to this player (`coop_ctn.c
   ctn_make_start`, `ctn_make_pass`; `coop_life.c coop_life_free_confirm`). It waits while another make runs, a design
   is selected or a preview is open (`ctn_make_wait`, which says why); where this Link stands in the way the copy is made that far
   above its place (the lift `ctn_make_wait` gives `ctn_make_start`). It is not used when a member
   may be bound to an actor of the object mirror's, or when a member's name is one no statement makes. Every player has the
   build object it needs, with or without the ability (facts/zonai.md 7, measured 2026-11-09); without it the island would wait. An
   island whose runs of the maker fail is given back to it, 2 to 30 s apart, and tried no other way (history/PLAN.md D46).
4. Otherwise each missing member is made by a plain create (`coop_request_create`, or `_autobuilt` for a green part),
   or bound to the actor the object mirror has for it.
5. Bonds: an edge here that the statement lacks is broken (main+0x1cf54d4, `rec_break`); a stated bond with no edge
   is made (`rec_make`, below).
6. Layout: each member is compared with its stated pose relative to the root (0.3 m, 15 degrees). A member off for 1 s
   has its bonds broken and is placed again (rung 2).
7. A pass that acted and still differs counts. After four, every run-time actor of the island here is deleted and the
   island made whole from the recipe (rung 3), not with a map member or a member this game owns. Failing that, the
   island is **not shown** here, tried again after a back-off doubling from 2 s to 30 s.

What another game states is checked before it is made: a member named as a player, character, enemy, animal, horse,
chest, dungeon object, armor or one of the game's helpers is not made (`coop_game.c coop_create_refused`), nor one
whose place is not a finite number; a recipe's bonds must name parts it has, and each part's name must be its
member's and allowed. A far end never changes the owner of an entity this game owns. Ownership taken by a statement
or a GRANT is otherwise trusted from any player (claims of a paused or loading owner's entities use them; history/PLAN.md
step 0).

Copies are marked `ENT_COPY`. A green (Autobuilt) copy is made by the Autobuild create, so it looks green as the
owner's does.

## The drive

A copy's island is moved as one rigid body (`coop_ctn.c follow_rigid`, on the co-op tick). Each frame it gets one
linear and one angular velocity from the owner's newest root samples and sent velocity, predicted to the owner's
present, plus a bounded correction. Every part's main body is written `v = V + W x r`, so its bonds see no relative
motion. What a physics step takes off the written vertical velocity (gravity, damping) is measured and added back.

- When the owner rests and the copy sits where it should, nothing is written and the bodies may sleep.
- Out of place at rest for 2 s, the copy is put in place (SetTransform through `ctn_place`), at most 3 times per rest.
- More than 10 m off, it is teleported to the newest pose (`ctn_teleport`).
- Members behind a body other than the main one (on a joint) are not written.
- No pose for 2.5 s: the copy is not driven.
- An island under an open request or glue operation here is not driven.

## Gates on copies

- **G1** (`coop_ctn.c coop_g1`): a write to the main body of a driven copy is dropped, except the drive's own: the
  velocity setters main+0x567750, 0x25a1f0, 0x40e490, the impulses 0x44be18, 0x29ae114, 0x29ae7a8, the forces
  0x29ae7fc, 0x29a4afc, and SetTransform 0x25a450. A spring's two launches (returning to main+0x221a9c0 and 0x221aa14)
  and a part this game's Link holds pass.
- **Device nodes** (`coop_ent_hooks.c coop_phase0_hook`): on a driven copy a fan's push (main+0x2487104) does nothing;
  the device nodes that push their own part (rocket, sled, balloon, wing, hover stone, stabilizer, spring, stake,
  homing cart, steering stick) run with their body writes skipped; wheel and cart motors are skipped; a wheel's motion
  node runs once with its "inert" branch, which takes its motor constraints off, and is then skipped.
- **Toggles**: a hit's toggle on a copy's device (main+0x4a3500) is taken off and sent to the owner as a REQ
  (`coop_ctn_toggle_asked`). A jump attack's switch event is sent the same way (`coop_ctn_event_seen`).
- **Who pays**: a device another player pays for charges no gauge here (main+0x1fa4ca8, 0x1fa4ed4 skipped) and keeps
  its "can pay" bit set, so a watcher's empty gauge or distance does not switch the copy off.
- **G4** (`coop_life.c`): a part of a copy takes no death from this game's own causes.
- **I16** (`coop_life.c`): a stand-in never collides with a contraption part.
- **Strain and the 21-part cap** belong to the owner: on a strand with an end in another game's entity, the strain
  check (main+0x190f034), the glue manager's list add (main+0x191642c) and the cap's kill (main+0x190d924) are skipped
  (`coop_ent_rec.c coop_ent_strand_hook`).
- A copy's device striking an enemy that is a copy here is left to the game that runs that enemy
  (`coop_contact.c contacts_filter`, via `coop_ctn_emitter_of_followed`). So is one striking an enemy this game runs,
  while another player's Link is within 60 m of it: the game that runs the part counts the blow on its copy and sends the
  loss. With no Link that near, that game may have no copy, and the blow here stays. Built, not run
  (`survey.ps1 -Setup part-hit`, `part_hit_check.py`).

## Devices

At the owner, `coop_ctn.c ctn_owner_state` reads per member: whether it takes the switch and is on (the blackboard
bool `SpecialParts_IsOn`, else component 11), a wheel's spin and steer, a steering stick's axes, a time bomb's fuse
and armed state, a spring's extension, limit and enables, and whether it burns. POSE carries them.

At a copy whose statement agrees, `dev_follow` (on the co-op tick) and the phase-0 code set them the same:

- **On and off**: by the message the device's on/off node takes as "set on" or "set off" (0x6b510000 / 0x6b510001,
  through main+0x2b76c34), compared twice a second. Any part that takes the switch follows; the code does not list
  kinds. Whether beam emitters, batteries and hydrants follow was not confirmed.
- **Wheels and sticks**: their blackboard floats (`floats_follow`).
- **Time bombs**: the fuse.
- **Springs**: the joint's limit and enables by the game's own setters, and the head placed at the owner's extension
  (`springs_phase0`).
- **Burning**: a copy that differs is ignited or put out with the game's own requests (`burning_phase0`). It is compared again
  each 0.2 s.
- A toggle asked of the owner sets every switched device of the island to the state wanted, and the asking player pays
  (`ctn_toggle_put`). Off for 2 s, whoever switches it on next pays.

**A rider's weight**: another player's stand-in on a build weighs nothing in the owner's game (I16), so the owner adds
its weight as a force at the stand-in's feet on the ridden part (`coop_ctn.c rider_weight`, main+0x29ae7a8).

## Glue

**Glue by hand, one owner.** A glue edge this game makes between its own entities is just a new bond: the next
`bonds_read` sees it, the island's digest changes, a new statement goes out, and the copies make the bond with the
game's direct bond (main+0x1c05a98) and set its glue look (edge +0xef, the part's bit 18; `coop_ent_rec.c rec_make`).
So hand glue shows in the other games. Breaking glue is a bond that leaves the next statement; copies break their edge.

**Glue across two owners** (S 8). A glue made here between an entity this game owns and another game's opens an
**operation** (`rec_edge_found`): BOND_REQ to the other owner. That owner (`rec_bond_req`, `serve_step`) places the
smaller fragment, makes the bond, and GRANTs the merged island to one owner: itself if its Link holds or rides it, else
the gluing game (`serve_finish`). A refusal (not the owner, gone, over 21 parts, not here, could not be placed) or no
answer breaks the gluing game's edge (`OP_BREAKING`).

**Making a bond on a copy**: the fragment is taken out of the drive and placed so the two bodies stand as stated
(`place_for_bond`); a frame later the bond's preconditions are checked and the direct bond called; 5 s for all of it.
At 22 parts the game would break every glue edge of the part, so a make that would pass 21 is refused.

## Riding

`coop_ent.c link_read` finds the stick this Link rides (`ctn_stick_rider`); the island's class is then RIDE. Riding
another game's stick opens TAKE_RIDE, so the rider's game runs the contraption once granted. While its owner holds or
rides it, the seat is refused here. The class a copy shows ages to idle after 2 s without a POSE, not while its owner
is paused.

## Death

A delete of an owned entity's actor (main+0x63baa8, hooked in `coop_life.c` -> `coop_ent_id.c coop_ent_delete_hook`)
that is a destroy, not an unload, states the entity DEAD. An accepted death request (`coop_ent_death_seen`) sends DEATH
with its kind. Copies replay it with the game's death request (main+0x1953184, G4 lifted for it; `ctn_death_put`), or
delete the part if the replay did not take it in a second. DEAD and GONE rows are dropped 10 s after the last
statement of them.

## A fused world object

A player's Fuse takes a world object (a weapon, a rock, a Zonai device, a monster part on the ground) onto its weapon or
shield (coop_players.c "A Fuse, read from its source" and "A fused object"). What the game does is in
[facts/player.md](facts/player.md) section 9: the source itself becomes the attachment, or is killed for a replacement;
the weapon is not made again.

Rewritten 2026-11-29 from the play of that day and the code of the game. **The code below is read and not run**: it was
written while the tester was playing. Corrected: the page said that a Fuse makes the weapon again with the material's
name, and called build/sessions/20261120-192157 a Fuse seen. That record has the menu open and the weapon changing: it is
the equipping of a weapon fused before. The trigger built on it (the weapon create) was never reached by a Fuse, so
nothing of this section ran in any play.

### The failed Fuse of 2026-11-29

Game 1's Link fused its copy of game 2's object 9 (`Weapon_Lsword_109`, an enemy's drop, the copy its own enemy copy's
drop) onto `Weapon_Lsword_168` (build/play-20261129-fuse).
- **The Fuse went through.** In game 1's audit the copy's place is 1.7 to 1.8 m across from the Link at 43749, 43781,
  43817, 43896, 43906 to 43914 and 43917, each time at the same place in the Link's frame for its pose and moving 1 to 2
  cm with its breathing, while the Link stands still: the tip of its weapon [seen]. Only an attachment moves so [read].
- **place_copy held it on the ground.** It wrote the owner's place into the actor, the body and the model matrix each
  tick, so the weapon looked as before and the attachment lay there, with no prompt because it is an attachment [read].
  Between those samples the audit reads the owner's place: the copy's own update ran in some frames and not in others
  (asleep, its velocity put to 0 each tick) [guess].
- **No weapon create** named a material [seen], and none is made by a Fuse [read], so fuse_tick never started.
- **What was left: one item had become two.** Game 2's Link picked its own up (43944.6). Game 1's copy was asked to be
  deleted 1.5 s after it left the listing (43946), and is not gone to the end of the record [seen: it has no "rm" line,
  as the mirror's other deleted copy of that weapon has]. The delete call declines while a holder counts in
  its reason's byte of [[actor+0x1a8]+0x50] (main+0x63baa8, facts/player.md 9) [read; which holder an attachment has is inferred]. No
  longer driven, it stands on game 1's weapon: "the weapon on p1 showed as fused". Game 1's save has the fused weapon,
  game 2's has the other.
- **A second fault in the same second.** Game 2's stand-in in game 1 was given `Weapon_Lsword_109` fused with
  `Obj_LiftRockWhite_A_01` [seen]. That material was of the Weapon_Sword_021 held 460 s before: my_fuse was set by the
  weapon create alone, and a weapon picked up from the ground with the hand empty is not created. It may be what the
  tester saw as fused, or the first; the records don't tell which.

### How it works now

- **A copy of another player's object.** fuse_take_copy is asked first on every path that places or deletes one. Once it
  is on this Link's gear, its owner is told as of a pick-up (take_note), the slot is freed and the actor is left alone.
  While it is being fused (states 2 and 3, 5 s at most) it is neither moved, deleted, handed over nor frozen (copy_place: a frozen
  copy runs no calc, and the Fuse's steps are in its calc, so a Fuse of a rock's copy could never end). A Fuse cancelled
  leaves it loose: it is put back at its owner's place.
- **The owner's side.** It deletes its own, as at a pick-up, unless its own Link holds it or has it fused.
- **A lost notice** goes again each second while the owner still lists the object, for 30 s (take_again). Pick-ups too.
  **A late or repeated one** finds nothing by that number, and does nothing. **The owner gone**, or no longer listing it:
  the copy on this Link's gear is kept, the owner is told all the same.
- **This game's made object:** no longer listed once it is the attachment (fuse_own); every other game's copy goes. One
  killed for its replacement: its death is not told as a destroy (coop_players_death_seen), and its listing ends.
- **A placed or keyed object:** told in OBJS kind 7, three times over 1.5 s, taken once. Each other game, within 40 m of
  the sender, deletes its own of that key, or of that name within 2 m of the place, and never one a Link or a stand-in
  holds or has fused. Kept in the gone log, for a late joiner.
- **An entity this game owns** (a Zonai device, a part of a build): stated as gone (coop_ent_id.c ent_ring_events).
- **An entity another game owns:** let go of here, and its owner asked (REQ_FUSED, each half second for 10 s). The owner
  states it dead by a plain delete and deletes its actor, again for 5 s while a lock holds it; the glue of a build goes
  with the part, and what is left is stated again as one island or more. Late or again: done at once (it is dead there).
  Refused by a game that no longer owns it: asked of the one that does. Owner paused, loading or gone: claimed after a
  second, and stated dead by this game, whose statement its old owner takes when it is back. For 12 s no statement
  brings a copy of it back here, so the copy maker makes none; after that an owner that never answered is followed.
- **An attachment let go of** and lying loose is sent as this game's made object.
- **A fused item lying in the world** (dropped, thrown, an enemy's): CoopObj.att names what its own link gives, with both
  lives. The copy is made with Equipment_Attachment, and the lives are put in its cells, only lowered. Its owner's
  changing, the copy is made again (after a second). Picked up by either player it is the game's own pick-up of a fused
  item. Deleted with its item, a material left behind is deleted once it is loose (orphan_note).
- **What the other games show on the stand-in** is the name the item's own link gives, read each tick (fuse_names), 47
  letters, sent with the gear; the stand-in's item is made again when it changes. The shield's was the nearest actor to
  it; the records have CameraXLinkControl, a wolf, dropped ore and fields taken for it, and loose ones told as destroyed.
- **A fused device:** its on state is put on the stand-in's (fuse_dev_show), and it acts on nothing there (coop_ent_fuse.c):
  "A fused device on the stand-in", below.
  No device fused to what a stand-in holds charges this player (coop_fuse_standin_dev).
- **One that goes off or breaks** on a Link's gear is told as it dies (OBJS kind 8, twice, taken once) and set off on the
  stand-in; with none there an explosive is made at the place. Every blast goes off in every game, and strikes an enemy
  only where it is run and a placed breakable only in the fusing game, by coop_contact.c's rules for a blast set off on
  another game's word. No reaction of this world reaches what a stand-in has fused (coop_elem.c).
- **What a stand-in's fused material gives off** (a ruby's heat, a frost gem's cold, sparks, a field, a blow) acts on nothing
  here while it is not set off on its owner's word: its reactions reach neither this world nor this Link and it touches no
  ground (coop_elem.c), its Shooter has nothing to shoot and it does not break or go off by itself (coop_life.c: death kinds
  1, 8 and 16 refused), a contact it made itself, or by a shot, is taken out (coop_contact.c), and lightning aimed at it is
  its player's. Its look stays. A field (Expand*) is a
  Shootable of the material's own Shooter, so the link to its shooter holds it [read: every one, player.md 9]. A flint's spark and
  a wind capsule have nodes of their own: not run (coop_ent_fuse.c skip_material). A swing's wind (a frond,
  a Korok leaf) blows in both games, each on what it runs. A blow of the stand-in's own weapon keeps the
  rules of a stand-in's blows.
- **What is sent as a loose object** goes by the object's state, not by the fused material's name. A new object of such a
  name is called made here only after a second loose (fuse_wait).
- What is kept is an actor with its id (+0x10): fused_own, the copies' Fuse fields, the arrows, the names' items.
- Counts and changes of a copy's state: the `coop: fuse:` lines. Net version 56.

### Every fuse, and what both games show

Marks: **read** in the code or the game, **seen** in a record, **guess**. Nothing here has been run; "works" means read.

| Source, onto a weapon or shield | Both games | Mark |
|---|---|---|
| This game's made object (dropped, thrown and lying, a capsule's) | works. Was: kept lying in the other game | read |
| A copy of another player's `Weapon_` or `Item_` object | works; was the failed case | read; the fault seen |
| A copy of another player's rock, plank or other object | works: was frozen, so the Fuse stopped at "asked" | read |
| A placed or keyed object | works; not from over 40 m | read |
| A placed one another player moved | works: no longer pulled back (force_to) | read |
| An enemy's dropped weapon, the enemy run here, or a copy enemy's own drop | works | read |
| A monster part, ore or fruit on the ground | works (`Item_`) | read |
| A material with a replacement (its parameters name another actor) | works: its death is told as fused, not as a break. A placed one's death is noted as it is asked (kind 7), since the watch's scan each 10 ticks may miss it | read |
| A Zonai device or a part of a build, this game's entity | works: stated as gone; the rest of the build is stated again from the game's own graph, whenever it cuts the part's glue (no step of the Fuse that was read does) | read; it is cut while its item is put away (main+0x474040), else by the strain |
| The same, another game's entity | works: REQ_FUSED | read |
| A chest's item | goes to the pouch, no world object of it is fused | read |
| What anyone holds, carries or has fused | no source: refused while someone's hand or lift has it, or in states 2 to 4 (main+0x1b22a04, main+0x1b23ed0) | read |
| A shop's or a stand's item | one an NPC owns (a map link "Owned", in the RomFS: 900 things, among them Item_Fruit_H, Item_Ore_L and the *_OwnedByNpc kinds; their owners Npc_HatenoVillage023 and others) is asked of the owner instead of fused (main+0x1b23ed0, main+0x1a470b0, message 0x3dc60002; that kind 2 is the Fuse: inferred from the caller). Any other: told as a placed or keyed object, the other game's own of it goes | read |

| Target or moment | Both games | Mark |
|---|---|---|
| One-handed, two-handed, spear, shield | the same path; a shield's material has its owner's size | read |
| A bow's arrow, a material from the menu | the arrow code's (report_arrows): sent with the arrow, set off where it hits. The copy is asleep, its body out of reach: nothing of it acts before that, and a device on it shows off. The entries are by actor and id now | seen earlier; the device read |
| A material from the pouch, for a weapon | dropped first: this Link's made object, as the first row | read (ours); that there is no other way, guess |
| A weapon that has a fusion, or takes none | the game refuses the press: an item that has an attachment, or takes none, answers 1, an empty slot 2 (main+0x4b3c7c, main+0x1d0b550) | read |
| Destroying a fusion from the pouch menu, or it breaking | works: the name goes 1 s after the link is empty. From the menu it dies with kind 12, so it is not told as going off | read |
| Taking it apart at Tarrey Town | the pouch entry goes and the two are made as world objects beside the counter, in this game alone (made in an event: kept here until a player holds one). The other player sees them once one is picked up; nothing is doubled | read |
| Put away, taken out, swapped, equipped again, picked up with the hand empty | works | read; the create seen |
| The weapon breaking | the gear follow | seen earlier |
| Dropped or thrown with its fusion, either player picking it up | works: the copy is fused, with its lives | read; that the pick-up reads the copy's link, as an enemy's does (main+0x238fd20), guess |
| A save's weapon lying in the world | placed: each game's own | read |
| An enemy's fused weapon dropped | listed as any drop: its material goes with it | read |
| A fused device | on and off on the stand-in, as much of its look as the table below says | read that it acts on nothing; that the message takes and it shows there, guess (a captain's device took it: seen) |
| A fused device's battery | the owner's, in its own game; not shown, and never charged here | read |
| A fused bomb, barrel, jelly or other thing going off | goes off once in each game | read; the look and the place, guess |
| The stand-in's weapon's element | the element sync's (its item). The material's own glow is its actor's, as made here | read |
| What the stand-in's fused material gives off (a ruby's heat, frost, sparks, light, wind) | shown, and acts on nothing here; its owner's game states what its own did | read; a Muddle Bud's or a puffshroom's field made as it bursts comes with the going off, guess |
| Saved and reloaded, a travel | the game's own: the pouch has the material's name; the stand-in's comes with the gear | read |
| A player joining late | the gear and its materials go in the states; a placed source by the gone log | read |
| Two players fuse or take one source in the same moment | **both keep one**, by the user's decision (2026-11-29): below | read |

### A fused device on the stand-in

While fused (attachment state 4) both inert tests (main+0x1c02914, main+0x1c02990) say yes, so a device's own node that asks
one does not push, thrust, lift or stabilize [read]. What a device does is its behaviour graphs' nodes [read: each kind's
pack], and each node is run by the node tick main+0x1920, hooked for the enemies already. So (runtime/coop_ent_fuse.c), for a
device fused to what a stand-in holds:
- a node that makes, shoots, strikes or pushes something **does not run** (skip_node, by its class);
- every other node of it runs with its body writes refused (coop_ent_hooks.c), and its on/off node charges nobody;
- what it gives off reaches nothing: its chemical objects by their class and the field that has their device (coop_elem.c
  free_actor: a stream's piece main+0x3628988 at +0x178, main+0x3628678 and main+0x36298c8 at +0x50, a wind main+0x362a1b0
  at +0x98, water main+0x3629bc0 at +0x100), and a thing whose shooter it is (coop_fuse_held_shot);
- a contact whose striking object is it, or a shot of it, is taken out whoever the attacker is (coop_contact.c). The game
  names as the attacker the striking thing's topmost owner, and its walk (main+0x1d19380) goes from an attachment to its item
  (+0x2f0) and from an item to its holder (component comps+0x508, +0x530): a material's blow names the stand-in [read]. Before,
  such a contact was let through.

Corrected: the page said a flame's objects are of class main+0x3628678 with the actor at +0x50. That is the pool's one-object
way; a device's stream makes class main+0x3628988 (main+0x1b3bfa4), which nothing held.

Which kinds are shown: coop_fuse_dev_shown. "Lit" is the device's own glow and sound of being on (its animation follows its on
bool); the last column is what of the holder's look is missing and the exact fact that blocks it. **All read; none of it
compiled or run.** The node numbers are derived from the name getter's slot, checked on one class the running game named.

| Device | On the stand-in | What its nodes do, and how each is held [read] | Not shown, and the missing fact |
|---|---|---|---|
| Flame | its fire | FirePillarSwitchModule runs (main+0x249cf7c, the emitter main+0x1b3882c): attack sensors off by the emitter's +0x20 bit 0 (main+0x1b3a908, main+0x1b3aa30), reactions and ground by class | - |
| Frost | its ice breath | the flame's node, reactions and ground by class. Ice: its pieces make it here as the holder's do there, each game its own and none sent (history/PLAN.md F15), by the piece's own cast and the emitter's look ahead (main+0x1b383b0). Both are held back while the object mirror would send a block (coop_ent_fuse.c ice_held) | where a piece's shot falls otherwise here, its ice does. (The node writes and kills its live pieces with no lock, main+0x18f3854 and 0x18dd51c, and the ring's job main+0x1902568 steps nothing: so no step runs beside the node [inferred]) |
| Shock | lit, its sparks: "Chemical_Electricity", which the chemical system plays on what is electrified (main+0x6ebd00 kind 5) and the device's ELink2 and SLink2 users have, played here by key (coop_ent_fuse.c look_tick) | OneShotChemicalSwitchGenerator not run: no element of it is electrified | `Chemical_ElecConnect`, the arc to what it touches: nothing it touches is electrified by it here |
| Light, hover stone | whole | as before (ExecuteFlashLightAI, main+0x23096e8; main+0x230a3fc, main+0x2309b88) | - |
| Rocket | its flame | ExecuteRocketMotion's calls read: body writes refused, it lets go of its own bonds (main+0x455e10), no kick node is on its graph; its end (death kind 16) refused, its owner's comes | - |
| Wheel | its turning | the motion's inert branch; ExecuteFastWheelModelControlAttached (main+0x22f98bc) sets a bone alone | - |
| Fan | blades, glow, sound; its lines of wind: "Chemical_Wind", which the wind object itself plays (main+0x18fcc20; not the graph, as said here before), played here and placed as that does | the wind's node (main+0x24e0ed0: the wind object and message 0x08e50014) not run | the lines are not shortened at what they blow on (main+0x24e1300); the push, on purpose |
| Beam | lit, and its beam: ExecuteBeamDevice (main+0x2232ae0) runs, and its Shooter's prepare is let through (coop_life.c, coop_fuse_may_shoot) | the beam is a thing it shot, held as the rest: it is not armed here (main+0x1bf20cc, coop_fuse_arm_hook), and its contacts are taken out of the struck actor's list, of an enemy's parts' lists (coop_contact.c parts_contacts) and while the device comes off (coop_fuse_shot_going); no chemical element. Its second body, BeamCutting, is kinematic, layer NoHit, sub-layer AttackHitEnemy: it pushes nothing and meets enemies alone | what it paints on the enemies' navigation and its BeamTerror act here, as the flame's does |
| Cannon | lit; where its ball goes off, a ball is made here and set off (cannon-ball.patch, gaps-world's file: OBJS kind 8, no new message, no bit of the state) | ExecuteCanonMotionPostCalc not run | the ball's flight (80 m/s, under a second) |
| Hydrant | lit, its sound; its jet: each drop's "Chemical_Water..." (main+0x18fa450, main+0x18fb430; not ExecuteWaterPumpSwitchAI's, as said here before), played here along the drop's way from the emit node's own place and velocity | ExecuteChemicalEmitWaterObj, ...OnWeaponAttachment, ExecuteActorWaterPompApplyForce not run: what wets and pushes | the splash where a drop hits: a drop passes through and ends after a second. How fast it falls is a guess |
| Spring | lit | its motion and attack nodes not run | the head, if the holder's own game moves it while fused: recorded (`coop: fdev: ... a spring's head`) |
| Large wheel | its turning ("AttachmentOn", main+0x21e6704) | CaterpillarWheelModule runs: while fused its motor is put off (main+0x21e589c) and its attack sensors' contacts are taken out. That SpObj_SwitchWheel_B_01 is it: guess | - |
| Homing cart | whole | ExecuteChaserControl runs: fused it is inert, or on a shield leaves before its motors (main+0x225c52c). The shield's attack node not run | nothing: its wheels turn in no game while fused |
| Construct head | whole | ExecuteGolemHeadControl and its off node run: fused, the inert branch puts the motor off and the eye out (main+0x2322258). ExecuteFloorMagnet not run | nothing: it turns in no game while fused |
| Stake, time bomb | - | the stake has no switch (+0x60 is 0, measured); the bomb goes off on its owner's word | nothing to show |

Kept on purpose: a flame's and a working device's *terror* (perception, main+0x1bc5b78). An enemy this game runs can see the
other player's flame nowhere else; a copy's brain does not run. And a balloon of a build this game runs fills over it
(main+0x260ee68 reads the objects in its sensor): in the holder's game that balloon is a copy.

Wing, balloon, sled, cart, mirror, pot, stick, battery and stabilizer have no on state to show.

**What a run must show** (tools/coop/fuse_dev_check.py on the two records; its --self-test shows each rule failing): the device
on in the holder's game is on on its stand-in, and nothing is struck by it. For the eye: no fire, ice or shock of it on the
watching game's grass, water, crate, enemy or Link. Lines: `coop: fdev:`, `its node of class main+... not run here`.

### Decided: both at once

**Decided by the user on 2026-11-29: both keep one, left as it is.** Two players who take or fuse the same thing within the
time a message needs (under a tenth of a second on a good link) each keep one. Nothing is lost or half fused; it is logged.

Why not settled by the owner's word: the material would have to come back off the other player's weapon. The game has a
detach (main+0x1b23a78, in state 4), but what it does to the pouch could not be read to the end (the handlers that clear a
material's name, main+0x1b7057c and main+0x1b715a0, are the item's own breaking and the bow's). A name left in the pouch
would fuse the weapon again at its next equip; a wrong entry cleared loses a player's fusion.

## A felled tree and a copy's blow on the world

The lead's decision of 2026-11-25: one game decides what its own strike or swing does to the world, and the others
take the result. The move tour's one-game trees (move-tour-findings.md) were each a felling no sync carried.

- **A tree cut, pulled up or felled, anywhere loaded** (coop_destroys.c "A tree's cut", "A tree felled anywhere"):
  - **Where it is seen.** A cut ends in the delete request with reason 0 (facts/engine.md 4.5). `coop_players_tree_delete` (called by
    coop_life.c at the delete request, before it runs) reads the tree's Lumbered component there. Its state tells a cut
    (3 and up; 2 and up for a low tree) from an area going away (1, not told). Its links name its stump and its trunk.
    Its pull request tells that an enemy has pulled it up.
  - **What is told.** `tree_tell`, on the next tick, sends OBJS kind 3: the tree (COOP_OBJ_CUT) with its stump after it.
    A low tree is told as a plain destroy. Both go into the gone log, for who joins late or has not loaded it.
  - **The trunk.** One that falls is this game's made object (`coop_enemy_loot_letgo`): one trunk, shown in the other
    games, and what is cut from it is left once. One an enemy pulled up is in that enemy's hand: the equipment sync gives
    the copy its own.
  - **The other game.** It deletes its tree (by key, or the nearest of the name within 2 m) and makes the stump by name.
    It takes a cut live when the sender's Link is within 40 m of the tree, otherwise from the gone log when the tree
    stands within 150 m of its own Link (glog_tick). A tree it cut already makes nothing.
  - **A plain destroy of a tree never leaves it standing** (`placed_set_off`, `lowfell_tick`): a standing tree is
    deleted; any other has its life taken, and is deleted if it still stands a second later.
  - **Before 2026-11-29** the pieces were looked for at the tree's place after it had gone, and those that stood there
    before were left out as an older cut's. The game makes them before the tree goes, so none was ever found: the
    Hinox's tree went out as a plain destroy and stayed in the other game. All 12 cuts in the kept logs had 0 pieces (the
    nine Obj_TreeChemical_B_01 among them are low trees, which have none).
  - dwatch tells no standing tree by itself any more (one that goes uncut is logged). twatch still notes the far trees:
    more than 4 going in one scan is an area going away, for the struck objects below.
  - A whole tree or a stump first seen near this Link is never taken as its made object (prop_fn): a tree runs only once it
    is touched, so it was "new" then, and the other game was sent a second one.
  - Both players cutting one tree in the same moment: history/PLAN.md W5. A tree back in one game while another game's gone
    log still has it cut: history/PLAN.md F12.
- **A copy's blow on a placed object** (coop_contact.c contacts_filter):
  - A contact on a placed breakable that the enemy sync does not know is taken out, counted. That covers a contact
    whose attacker is an enemy's copy, whose striking object a copy holds, or whose striking object is a copy's
    mirrored shot. The owner's game breaks its own and tells it.
  - The breakables are coop_obj_breakable: a tree, a crate (Kibako*), a barrel (a name with Barrel), an ore deposit
    (Obj_Mineral*), a breakable boulder (Obj_RockBroken*) and a cracked cave wall (WallCrack, added 2026-12-18), read
    from the RomFS's actor packs. A copy's blow on
    anything else (a switch, crystal, door, Korok target or NPC) is kept, as before.
  - None of those names falls under deny_prefix, deny_name's substrings or prop_skip's fixed names, checked against
    every actor pack name. So each passes destroy_apply and glog_name_ok on arrival [read]. A live destroy needs the
    sender's Link within 40 m; a farther one goes to the gone log and is applied within 150 m of the receiver's Link.
  - Read: in b12, A's copy of the Stalnox felled A's own trees with its held trunk 0.4 s after its TreeAttack
    event, and the same second A's Link was struck with that trunk as the striking object. The owner, B, broke
    other trees, and each game answered the other's notice "not here" [seen].
  - A blow whose attacker is this game's Link is kept, even with a copy's dropped weapon.
- **A placed object this game's enemy breaks** (coop_players.c): told from anywhere
  loaded, by the trees' rule, since the copy no longer breaks it.
  - contacts_filter hands each such breakable to the tick, with the blow's time taken there, when it is struck by an
    enemy this game decides for or by what one holds. The hand-over is a locked ring of 32; when it is full, an
    actor is lost and counted.
  - The tick drains the ring at destroy_watch's scan (every 10th tick). A standing one goes into the far watch.
    One already going (state 7..11) with a blow under 10 s old was broken by it and is told at once; before, such a
    break was skipped.
  - A watched one going within 10 s of its blow is told as a destroy (OBJS kind 3), and the gone log takes it.
  - None is told while the area seems to be going away: more than 4 far trees or struck objects going in one scan
    (those found going at the drain included), more than 4 near objects going, or destroy_watch's quiet after a
    warp or a load.
  - Counted: told, of them gone at the drain, gone over 10 s after the blow, struck, lost.
- **A blast on a placed breakable** (coop_contact.c blast_breakables):
  - Why: every explosive goes off in every game, so each game's blast broke that game's breakables, and the worlds
    parted where the blasts did not land alike.
  - A blast does not come through the contact list. It is the second list [dc+0x1900] of the hit update.
  - Each node's source is the object at +0x48. main+0x18ddbc4 stores the source there, and the game resolves it by
    a cast through its vtable +0 and takes the actor at +0x270 (main+0x1cd16c4, main+0x1b35b70) [read].
  - The cast is answered only by main+0x18d50f4 (thunk main+0x18d4bb4, entry 0 of the vtable at main+0x3626048,
    offset-to-top 0), which returns the object itself or 0 [read]. coop_contact.c blast_source does the same: entry 0
    must be that thunk, and then the source is [object+0x270].
  - A source that cannot be read (another cast, no actor, no name) is counted and its node left alone: that blast
    acts in both games as before, breaking each game's breakable on its own.
  - Another game's blast (coop_players_blast_others) is marked skipped on a placed breakable that the enemy sync does
    not know. Its source is another game's here: a copy of another player's object, a placed one held at another
    game's report, one set off here by another game's destroy notice, one made here to go off for another game's,
    or an enemy copy's mirrored shot. That game breaks its own and tells it.
  - This game's own blast on one is noted for the struck path, so its break is told from anywhere loaded.
  - Counted: taken out, this game's own noted, sources not read.
- A shot whose contact names no enemy goes by the enemy that shot it (the shot's link to its shooter).
- A strike shown from another game fells nothing, by design (the felling game tells it).
- Built, not run.

## Messages

Types 40 to 55 (`coop_ent_msg.h`), over `coop_ctr.c`; the transport keeps the latest of each unreliable type per
(sender, key).

| No. | Name | Kind | What |
|---|---|---|---|
| 40 | POSE | latest per island | root pose, velocity, class, offer, payer, devices |
| 41 | ISLAND | reliable, bulk, pieces | the whole statement |
| 42 | TAKE | reliable | a grab or ride asks for an island |
| 43 | GRANT | reliable, to all | new owner and epoch for listed members, with the devices' state |
| 44 | REFUSE | reliable | why not |
| 45 | OFFER_ALL | reliable | this game is loading: take what you can |
| 46 | NEED | reliable | ask for one statement, or everything |
| 47-49 | BOND_REQ, BOND_ACK, BOND_NAK | reliable | glue across owners |
| 50 | REQ | reliable | a toggle or a switch event asked of the owner, or that the asker's Link has fused its copy of it |
| 51 | DEATH | reliable | an owned part died, with its kind |
| 52 | INDEX | latest | count and hash of what a game owns |
| 53 | APPLIED | latest per island | a copy's digest and state |
| 54 | REQ_ANS | reliable | done or refused |
| 55 | INDEX_END | reliable, bulk | end of a NEED-everything answer |

## A lost reliable message

Over a slow link, `coop_ctr.c` ("A lost message", 2026-11-25; measured in
[internet-play.md](internet-play.md)) keeps one lost packet from holding a stream:

- A control message (channel 0) of up to 256 bytes goes again 20 ms after its first send, whatever its stream has in
  flight. It goes a third time 40 ms after its first send while its stream has 16 or fewer in flight. The copies are
  not new tries: the round trip is still timed from the first send.
  - A real link loses packets in bursts, and one copy 10 ms later, at the next tick, often died with its first send.
  - A burst of messages was sent once, so a loss in it held every later one about 1.4 round trips.
  - The figures are in [internet-play.md](internet-play.md), "Burst loss".
- Each ACK goes again once, 10 ms later.
- An ACK reports the whole window of 64 past the first missing message. It reported 32. The ACK is 16 bytes, with
  `bits_hi` added at its end: an older build's 12-byte ACK is still read, and an older build reads the first 12.
- A message numbered before one an ACK took after its latest send, and still not taken 1.25 round trips after that
  send, goes again at once. Its next timeout is not doubled for it.
- The ctr line every 5 s says:
  - on the sender's side: messages, the most in flight and waiting, the longest first send to ACK, the sends made
    early, and the copies;
  - on the receiver's side: how many messages waited behind an earlier one, and the longest wait.
- `tests/coop_ctr_loss_test.c` checks each rule with the net layer stubbed. Its case 7 runs both ends of the channel
  over a simulated link that loses packets in bursts.

## More than two players, and a player that drops out

Sessions take up to 8 players (`COOP_MAX_PLAYERS`); every test has had 2. What was read for 3 or more (2026-11-25,
by reading only):

- **Fixed: streams after a one-sided silence** (`coop_ctr.c`, "Streams started again"). A player silent for 6 s here
  had its streams dropped while it kept its own, and both directions of reliable traffic stopped for good when it was
  heard again. Each link now has a generation in every packet's header. Counted on the ctr line: streams started
  again, packets dropped as older. `tests/coop_ctr_gen_test.c` plays both cases with the net layer stubbed.
- **Fair shares and one send for everyone** (`coop_ctr.c`, "A fair share for each player", 2026-11-25):
  - The latest-only slots (`SLOTS` 1024) and the reliable inbox (`INBOX` 256) are every player's together. Each player
    now has a floor of each (`FAIR_SLOTS` 96, `FAIR_INBOX` 24): one over its floor takes a free one only while the
    others' unfilled floors stay free, and a full store gives up the oldest slot of the player most over its floor.
    One player alone may still use all of both. What a full inbox holds back is handed on, and its ACK sent, at the next
    tick that finds room (`hand_on_all`, since 2026-12-01); before, with its sender's next packet.
  - An unreliable message to everyone goes as one packet to relay id 0, which both relays hand to every other player.
    It went once per player. Reliable messages stay once per player (each has its own stream).
  - Counted on the ctr line: slots in use, slots under 2 s old given up, messages held for a full inbox, slots taken
    from a player over its floor, messages held for another's floor, sends to everyone at once.
  - `tests/coop_ctr_fair_test.c` checks the floors with a player streaming 1500 keys and filling the inbox, and the
    one send.
- **Numbers that are none** (since 2026-12-01): a POSE whose matrix, a statement whose root, live member or bond, and a
  bond request whose pose is not finite or is off the map is not taken (`pose_in`, `stmt_apply`, `rec_bond_req`); a
  velocity or a device's value that is not is left out.
- **Read, holds for N players:**
  - incarnations and routes by relay id (`coop_ctr_route`, `peers[COOP_MAX_PLAYERS + 1]`), with per-stream windows
    and resends per player;
  - the enemy hand-over: nearest of all players, ties by player number; claims ordered by epoch, then incarnation;
  - the one roll: a game holds for any lower-numbered player's Link inside the record's radius (`roll_lower`);
  - player arrays: per-slot arrays hold 8 and per-id arrays 9 (`coop_players.c`, `coop_elem.c`, `coop_enemy.c`).
    The only "first other player" uses are test hooks (`TOTK_COOP_EN_TEST_OFFER_*`, `TOTK_COOP_TEST_FAR_COPY`, the
    spawn tests).
- **Not covered** (history/PLAN.md O15, with the go for more than two players):
  - the census and the checker pair game A against game B only (`tools/coop/check.py`);
  - the relay itself;
  - the per-player test placements that assume ids 1 and 2 (`coop_players.c`, `coop_autobuild.c` test code).

## Per-frame cost: walks of the actor pool

Read 2026-11-25, without new runs.

- **What a walk costs.** A walk of the reference pool (`coop_world.c`, `coop_actors_all`) reads every slot up to 4096
  empty ones past the last live actor. For each live actor it reads the name (two reads), the state and the place,
  each through `coop_rd`. That makes some tens of thousands of guest reads a walk (an estimate: not measured before
  this change).
- **How many walks ran.** Each user walked on its own, about fifteen a second in all:

  | User | Rate |
  |---|---|
  | the destroyed-object watch (`coop_players.c`) | 6 a second |
  | the Korok scan (`coop_korok.c`, a walk of its own) | 4 a second |
  | the props' key find | up to 4 a second |
  | the lift scan (`coop_story.c`) | 2 a second |
  | the part and carry finds | 1 a second each |
  | finds on events | as they come |

- **What changed.** The periodic users now share one look, taken at most every 10 frames (`coop_actors_recent`,
  `coop_actors_recent_st` for the Korok scan's state 1):
  - About 6 looks a second replace about 16 walks.
  - Each user sees what it saw before, at most 10 frames old, which its own beat already allowed.
  - The finds on events still walk when they ask, so an actor made this frame is there.
- **Lines in the log.** Every 10 s, two `coop: actors:` lines:
  - the walks on events and the shared looks, their time in milliseconds and the longest, the scans served, the
    slots read, and the live actors;
  - the live enemies' list (made again every 3 ticks over 16384 cells), its time and the longest.
- **Not changed.** The per-copy shot passes (`en_shot_precalc`, about 128 slots read a copy per frame) and the
  enemy table's per-entry phase 0 work: small against a walk.

## Settings

| Setting | Default | What |
|---|---|---|
| `TOTK_COOP_DEBUG` | off | the session record (`coop_ent_log.c`) and the copies' follow line |
| `TOTK_COOP_RECORD` | unset | when set, decides the session record alone |
| `TOTK_COOP_FOLLOW_TRACE` | off (`1` on) | one `coop: ftrace:` line per written copy per frame (the reports read it) |
| `TOTK_COOP_BENCH` | unset | test bench scenes (`coop_ent_bench.c`, `play_two.ps1 -Bench`) |
| The `TOTK_COOP_TEST_AB*` tests | off | Autobuild research (`coop_autobuild.c`) |

## Leftovers in the code

- `coop_life.c`'s header names `TOTK_COOP_TEST_X15` and `_X6`, which nothing reads now (history/PLAN.md F11).
