# The one roll for ambient spawns

Moved out of [PLAN.md](PLAN.md) whole, since PLAN.md was then at the content check's size limit (2026-11-24; it is short again since 2026-11-25). The plan's own entries on ambient spawns ("Animals: one world", item 2) point here.

## The one roll by the member's own radius, and the rolled items announced (2026-11-24; the moblin builder)

**Why.** The first one-roll (6b97c8a4) held a whole push back while a lower-id Link stood within 100 m on x and z, and was
set off (8e87aa71): a player 50 to 100 m off got few ambient spawns or none, and a Link in the Depths held back a surface
roll. The census then found each game rolling its own auto-placed materials (a Weapon_Sword_044 at the Octarock place
in game A only: parts-builder's read of build/survey-census2), and the object mirror announces none of them.

**Read** [read unless marked; research animals/A-one-roll.md Q2, Q5, and this pass in its dumps scratch-A\dall.txt]:
- The push main+0xa80f28 only queues a record (name, count, point) at a point anywhere in the 3x3 of 200 m cells
  around the manager's tracked place, 10 m to about 300 m away. The 50 m of main+0x2d026d0 is the test of a *locator*
  point only (birds, fish), not the distance of a spawn: the first one-roll's comment had it wrong.
- A record's members are made by the executor, one per call. The pre-check main+0x5399d0 makes one only while the
  tracked place is within the record's rec+0x14 metres (xz) of the record's point (0x539b2c `fcmp`; rec+0x14 is the
  actor's info value R+0xb8, its name not settled) [A Q2].
- Before each member the executor asks the confirm step main+0x53c7f0 (x0 the controller M; its one caller 0x5380fc),
  and makes the member only if M+8 is set after it (0x538100 `ldrb w8,[x19,#8]; cbz` to 0x538dac, which only steps
  M+0x62 on and returns 0; M+8 is cleared after each use at 0x53810c). Not running main+0x53c7f0 refuses one member
  cleanly: no slot, no count. The record is `M+0x88 + [M+0x62]*0x98` (0x53c5ec: `ldrsh [x0,#0x62]`, stride 0x98, below
  0x100), its name pointer at +0 (0x53c618 `ldr x11,[x9]` is the name the create gets through x1), its point at +0x70,
  +0x80, +0x90 (0x53c79c..0x53c7a4).
- The member is made by the create request main+0x599670 at 0x538ca4, the executor's only one (the one
  `bl 0x599670` in main+0x52e000..0x548000), x3 = the slot's handle cell slot+0x28; the slot's place (+0x38, +0x3c,
  +0x40) is written before the call. No placement record (x5 = 0).
- One root graph makes land animals, birds, fish, insects and materials. The material graph
  (AutoPlacementMaterial.module) names Item_Fruit_K, Item_Fruit_L, Obj_RockParts_C_L_01, Weapon_Sword_044 and
  Weapon_Sword_167 (a byte search of the RomFS graphs; names that come from the ecosystem tables are not listed).

**What changes** (`TOTK_COOP_EN_ONE_ROLL`, on by default, `0` off; both halves together, since announcing alone doubles
the items and holding alone leaves them missing):
1. *The hold, per member, by the game's own rule.* At the confirm step, a game does not make a member of a record whose
   point is within that record's rec+0x14 (xz) of a lower-id Link whose game runs, and within 150 m in height of it
   (the height margin is mine, not a game value: a Link in the Depths or on a sky island makes its own). That Link's
   game makes members only inside that same radius of its Link, so inside it the lower-id game's roll is the only
   one, and outside it this game's. The push itself is no longer held. Queued records and the replacement members
   of A Q3, which never pass the push, are held the same. A held record is offered again each frame (A (b) 10): it
   is counted once per record, and the line names the radius, so the tour settles what rec+0x14 is in metres.
2. *What is held:* a name the other game gets: one the spawn sync announces (coop_enemy_spawn_synced: the enemies, and
   the animals with TOTK_COOP_MOUNTS), or a material the object mirror announces (below: an Item_, Weapon_ or Obj_
   name the mirror sends, not prop_skip). Birds, fish and insects have no channel and stay each game's
   own, unheld.
3. *The rolled items announced.* At the create call (x30 main+0x538ca8) a material's name and its slot's place are
   noted as a drop is (coop_enemy_loot.c, by "AutoPlacement", marked auto in the record, which sync_audit does not
   judge as an enemy's drop). The note is bound to its actor when the game marks that actor created (main+0x54cb00:
   its name and its pool record, review item 3), and the object mirror takes the bound actor as this game's made object,
   whether or not it ran its calc in the last second (a resting sword does not), so the others make it where it lies
   (sent within 100 m of a Link, as drops are). A note lives while this game's Link is within 300 m of it, at most 4 min,
   and is given up with its reason in the log and the record.

**The review of 48cd9d5e4** (the lead's reviewer, 2026-11-24: nothing confirmed, four plausible holes), and what changed:
1. *A hold where the lower-id game has no record*: its push queues records only in the 3x3 cells around its Link, while
   a record's radius could reach past that. The hold now also needs the point in that game's window (the 200 m cells
   as the manager counts them, from the lower Link as this game shows it), so a radius past it holds nothing. A game
   loading or in a menu is not held for: coop_sess_peer is RUNS only while the peer's heartbeat is under a second old,
   says no loading, and its world clock moved in the last 0.3 s (coop_ctr.c COOP_CTR_HB_PAUSED). A game that does not
   hold and announce (the setting off, or an older build) is not held for either: its heartbeat now says it does
   (COOP_CTR_HB_ROLL, a bit in the flags, no size change), and the hold needs it.
2. *A freed actor read through a note*: a bound note's actor is checked alive (state 2..6) with its +0x10 as when bound
   before each use, and the note is given up at once when it is not (picked up, unloaded, deleted, or its memory
   another actor's).
3. *Room and reach*: an item is noted only within 300 m of a Link (this one or a co-op one; first 100 m, the mirror's
   reach for drops, which the first proof runs showed too short: below);
   a note the mirror refuses is given up at once with the mirror's reason; the full table is logged with a count. The
   bind is by name and the create's pool record, not by place: the create's handle cell (x3, the slot's +0x28) holds the
   pool record the request made, and the actor carries the same record at +0x1b8 (coop_ent_id.c), so an item that
   falls or rolls before it is marked created still binds. It was first bound at the create queues' hand-over
   (coop_actor_created), where no auto-placed item came in build/roll-items2; it is now bound at the created hook,
   main+0x54cb00, which every actor passes (the census's hook).

**Not covered** (said in each result):
- What each game rolled before the Links came within the radius stays, in both games: the items are announced both
  ways, so they double in the overlap; the animals and enemies too, by the spawn sync.
- An item whose owner's Link walks away unloads under the other player (as a drop does).
- The manager's tracked place being the Link's is inferred (its writer not found, A Q4); the lower-id Link is taken
  where this game shows its stand-in, a frame or two late, so at the radius's edge a member can be made twice or
  not at all.
- A hand-over of an area-made animal leaves the old owner's record free to make a replacement once its Link is back
  inside the radius: held here only while the lower-id Link stands inside it too.

**Test** (the tour, once the slot is cleared; the written question: at the Octarock place and the fauna place with the
Links together, are an area-made item and animal shown in both games, made by one?): the census diff (each actor made
in one game only within 150 m of a Link) has no auto-placed material or synced animal; the "one roll" count lines
show members held with their radius; the control (TOTK_COOP_EN_ONE_ROLL=0) shows the Weapon_Sword_044 kind in one game
only. Then with the Links 400 m apart each game's count of held members stays 0. Also: the noted, bound and made counts
of the items agree (a gap is a note given up, with its reason); and while the higher-id game holds records it still
makes members outside the lower Link's radius (that a held record lets the executor go on to the next is inferred,
A (b) 10: none made there would be the executor stuck on it).

**The proof pass** (the lead's ask, 2026-11-24; run after the review of main..48cd9d5e4 is clear, one scripted pair,
recorded stands only, 45 fps floor, the game logs kept):
- *Before it*: merge main into this branch (it lacks the census, 4788ef04 / 3bdfe252 and later) and rebuild (rule 9).
- *Written question*: with both Links inside one auto-placement record's radius, are the ambient items and animals made
  once and shown in both games?
- *Run 1, items, the Octarock place* (survey_places.ps1 "Octarock", J-1, the recorded stands 4127.2 287.2 -3004.7 and
  4129.8 287.1 -3003.9, 2.7 m apart, so each Link is inside any record's radius around the other): the census found
  Weapon_Sword_044 made twice in game A, none in B (build/survey-census2, coverage2's worktree). 3 minutes, no strike
  puts. Passes when: the census lists no Item_, Weapon_ or Obj_ made in one game only with no maker known or a
  material's name; game B (the higher id) logs "does not make its" lines above 0 with their radius; game A logs
  "auto placement makes ... noted" above 0, and its noted, bound and made counts agree or each gap has its "given up"
  reason; each item A made is a copy in B (the census pairs it). NOT JUDGED when neither game's auto placement made an
  item there in the run (no "makes" line and no held line).
- *Run 2, animals, a deer or wolf place* (TOTK_COOP_MOUNTS on, its default): survey_places.ps1 "Animals_Wolves" (C-5,
  A at -2207.4 408.4 442.6, B 2.5 m beside it) or "Animals_Deer" (D-5, A at -1868.1 271.7 343.0, B at -1867.4 269.8
  345.6), each put 0.3 m above where the Links stood in animal-builder's runs (build/survey-animals-r2-Animals_Wolves,
  -r4-Animals_Deer in its worktree). 3 minutes. Passes when: the census lists no
  Animal_ land animal made in one game only (insects, birds and fish are each game's own and excused); B's held lines
  above 0 for an Animal_ name; each animal A's auto placement made is a copy in B by the spawn sync.
- *The control*: run 1 again with TOTK_COOP_EN_ONE_ROLL=0, which must show an item or animal made in one game only (or
  in both, unpaired); else the pass says only that the setting changes nothing there.
- Not covered by the pass: what each game made before the run's put; the Links 400 m apart (the no-hold case: a later
  run).
- *The Kokko* (2026-11-25, PLAN "Animals: one world" design 10) [read]: its angry swarm is Kokko_Simple shots of the
  angry Kokko's Shooter (research animals/C 6c), and a Kokko is an animal entry, so the enemies' shot sync already
  states them and the copy's pool follows its owner's requests (coop_enemy_shot.c, no kind gate). Its egg is a drop
  with no death: the drop-now main+0x1b55b48 calls main+0x1c77af8, which makes the items through main+0x1c78060, where
  coop_enemy_loot.c notes every drop of a dropper that is no copy, so the owner's egg is announced as any drop. What
  was missing: a hit on another game's Kokko. A Kokko is invincible with a damage reaction, so its copy loses no life
  and the life-based hit forward sent nothing. Now a blow of this Link kept on an animal's copy with no life lost goes
  to its owner as a blow of no damage (coop_enemy_hit.c, at most once in half a second), the owner notes who struck it,
  and the struck rule offers an animal to the striker's game even with the owner's Link near (coop_enemy.c), so the
  striker's next blows count to the anger there and the swarm is at that player in both games. The blow that hands it
  over is not counted toward the anger [inferred: the count lives in the owner's selector, main+0x2756bac, not read].
  Kokko_IsAngry and the raging music stay per game. Counted in "en: hits" (animals struck with no life lost).
- *Insects and bird swarms* (2026-11-25, built, not run; under TOTK_COOP_AN_SMALL, on): the insects are animals of the
  sync, taken into the table only within 60 m of a Link, this game's or another's (coop_enemy.c, the cell's admission;
  one farther is asked again in half a second and stays its game's own till then: 1,973 are placed, more than EN_N holds
  where they gather). The bird swarms (Crow, Gull, Pigeon, Pigeon_B) are animals of the sync too, and the flock carry
  (coop_enemy_flock.c) states their members: up to 120 in two messages (part 1 under its own key), and an animal's
  swarm only when its STATE goes (its tier) and at most every other frame, its bytes charged to the animals' budget
  beside its STATE's (coop_animal.c coop_an_flock_sent). A swarm's cadaver birds are its holder children, keyed by the
  relation as a Keese swarm's (coop_enemy_rel.c). Counted in "an: small": insects taken in near a Link and asks far
  from every Link; the flock's own 10 s line.
- *Birds and fish* (2026-11-25, built, not run; `TOTK_COOP_AN_SMALL`, on by default, =0 off): the birds and fish made one
  by one (coop_mount.c small_animals: little birds, herons, crows, gulls, hawks, pigeons, fish; not the swarms) are
  animals of the sync (KIND_SMALL): one owner and a copy, the animals' rates and budget (coop_animal.c), and, as the spawn
  sync announces them, held by the one roll (roll_kind). A bird's take-off deletes it by its flee module
  (main+0x2239e74 calling main+0x63b6b0): ended in every game as an AI delete is (ENM_AN_LEFT). A catch on a copy
  (the death request of cause 7, PickedUp) keeps the item in the catcher's pouch, puts the copy away, and tells the owner
  (ENM_AN_CATCH, 114), which ends its own as an AI delete; a catch of the owner's own is its death, sent as any. Counted:
  "an: catch" and, every 10 s, "an: small" (birds and fish run here and copies; all animals' states, KB a second
  against the 80 KB budget, and the frames the budget dropped one a tier).
- *Area-made animals sent at their create mark* (2026-11-25): the auto placement's members are not handed over at the
  getActor hook, and the create mark took only Enemy_ names, so an area-made animal was sent only by the half-second scan.
  The roll-wolves run's two Animal_Fox_A in A only were never sent at all; the mark now takes every animal kind
  (coop_spawn_sync.c coop_actor_marked), and spawn_send logs once per name why it did not send an animal ("made here not
  sent: ..."), so the next run says which test held them.
- *Items held and sent*: by name, Item_, Weapon_ and Obj_ only (the material graph's five names and the ecosystem
  tables' items); the creator volumes' RockBall and any other name stay each game's own. At most 48 item notes wait at
  once; the mirror sends up to 256 objects and the receiver makes 32 a second.

## The proof runs (2026-11-24, on 268484ee: main fb448bc9 merged)

One pair, slot 1, 3 minutes each, both games at 59.9 fps; the game logs are in each record's game-logs folder.

| run | record | what it showed | verdict |
|---|---|---|---|
| items, Octarock place | build/roll-items | B (player 2) held 12 records: 2 Weapon_Sword_044, 3 Animal_Fox_A, 2 Animal_Wolf_A, a squirrel, a boar, a bear, a deer, a Treant dummy; A sent its Animal_Fox_A by the spawn sync and B made the copy (key 2edd1cf5). A noted no item: its one Weapon_Sword_044 was made 100 m or more from both Links (4054 255 -2942) and so not noted, while B held its own sword 108 m from A's Link. The census's one-game items: Item_Fruit_M twice in A, from no auto-placement create (no roll line names it: another maker, not read) | FAIL: the 100 m note reach is short of the 180 m hold |
| control, one roll off | build/roll-items-off | no held lines; Animal_Wolf_A 4 times in A only, FireFruit in both unpaired | the fault shows |
| animals, Animals_Wolves | build/roll-wolves | B held 4 (3 Animal_Fox_A at the save's start place before the puts, 1 Weapon_Sword_044); the census's Animal_Fox_A twice in A only, at that start place (14 132 652): A's spawn sync never logged them as handed over (not read why: made before the session ran, or by a hand-over site it does not hook) | FAIL, at the start place, not at the pack |
| items, again (the 300 m note) | build/roll-items2 | B held 13; A noted its 2 swords, and bound neither: no auto-placed actor came through the create queues' hand-over, where the note was bound | FAIL: the bind's place |
| items, again (bound at the created hook) | build/roll-items3 | B held 7 (foxes, a wolf, boars, a deer: radius 180 m); A noted 2 Weapon_Sword_044, bound both and made both its objects 1 and 2 within 0.1 s; B made 1 sword of its own outside A's radius, noted, bound and made the same. All three lay over 100 m from both Links, which did not walk to them, so none was sent ("not sent while it is"): shown in both is not reached | the hold and the announce work up to the send; the send itself not judged |

**Still to show:** an item sent and shown in the other game: a run whose Links walk to within 100 m of a noted item (none of the three runs did).

**Read from them:** rec+0x14 is 180 m for the swords, foxes, wolves, boars, bears, deer and squirrels (170 m for the
squirrel of one record, 360 m for the Treant dummy): the held lines' radius. So an item is now noted within 300 m (the
manager's window) of a Link, and the items run is to be run again on that build. The start-place foxes are the spawn
sync's open point (who hands an auto-placed animal over before the puts); the animal builder's.

