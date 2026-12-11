# Korok puzzles and shrines in co-op: what they're made of and what we sync

The coverage builder's study of 2026-11-25, read-only, with its five follow-up reads and the build plan the tester
approved ("Yes, go ahead", and both players get the Korok seed). [history/PLAN.md](history/PLAN.md) has where it stands.

Read-only study, no runs. Marks used below:
- **[read]**: counted from the game's map data, or read in our code.
- **[inferred]**: a name or role I gave from the objects placed together; not read in the game's logic.
- **[estimate]**: a guess about behaviour; a run or a deeper read would settle it.

Data source: every placement in the 1.4.3 maps, decoded from build/extracted/v143/romfs with research's totk_io.py and
tools/coop/byml.py: 1,294 map files, 571,125 placements. The merged-geometry files were left out. The script and its
output (actors.jsonl) are in the builder's scratchpad, not kept.

## 1. Korok puzzles

### The Korok itself [read]
- **Hidden Koroks:** 808 placements. `Npc_HiddenKorokFly` 465 and `Npc_HiddenKorokGround` 343, in MainField, Sky,
  Depths, caves and castle maps.
- **Carry-Korok pairs:** 100 (`KorokCarryPassenger_Pair` with `KorokCarry_Destination`, `_Backpack` and
  `KorokCarryProgressKeeper`). 808 + 2 × 100 = 1,008, about the game's 1,000 seeds.
- **The puzzle kind is a parameter of the Korok's placement**, `Dynamic.HideType` (absent on 161 of them). The objects
  placed within 12 m of each Korok name the kind.
- **The answer:** a `KorokAnswerResponce` actor (603 placed) sits with the pattern and stone puzzles. `Area` actors are
  the trigger volumes.
- **The reward:** a found Korok is a per-placement save flag (Bool64bitKey) plus "Koroks carried".

### Kinds by HideType [counts read, names inferred from the objects]

| HideType | Count | Objects with it (count near) | What the player does [inferred] | Building blocks |
|---|---|---|---|---|
| none | 161 | Obj_LiftRockWhite_Korok 146, LiftRockGerudo/Eldin 14, IvyBurn_Korok 19 | lift or burn the thing hiding it | placed object moved or burnt |
| 1 | 77 | Area | reach a spot (the sparkle) | trigger area |
| 5 | 38 | ForbidAutoPlacementAreaOnlySphere | reach a spot (sphere) | trigger area |
| 2 | 26 | Area, by water | reach a spot | trigger area |
| 25 | 4 | Area, chest nearby | reach a spot | trigger area |
| 15 | 60 | FldObj_KorokStone 59, AnswerResponce, SilhouettePazzle_* | complete a stone circle or a shape | placed object moved, answer check |
| 6 | 48 | Obj_DecorationLiftRock*_Korok, AnswerResponce | complete the rock pattern | placed object moved, answer check |
| 24 | 27 | FldObj_PushRock_A_M, FldObj_KorokStonePlace | push the rock into its place | placed object moved, answer check |
| 10 | 54 | Obj_KorokPot, ChainEyeBolt, Chain | the chained pot | placed physics object, chain |
| 8 | 42 | FldObj_KorokPinwheel, KorokTarget | shoot the balloons on the pinwheel | target hit/broken, answer check |
| 9 | 25 | FldObj_KorokTarget | shoot a target | target hit/broken |
| 19 | 28 | FldObj_KorokCatchSeed, KorokCatchBase | catch the falling seed | timed actor sequence |
| 3 | 45 | Obj_Plant_Korok | follow the moving flower | timed actor sequence |
| 4 | 34 | FldObj_KorokGoal | race to the goal stump | timed race |
| 11, 17, 18 | 45 | FldObj_KorokGoalBlock, KorokStartingBlock, sky islands | sky race or dive | timed race |
| 20 | 26 | FldObj_KorokBottle, KorokPlug(Float), Chain_KorokPlug | pull the plug or bottle | placed physics object, chain |
| 23 | 34 | FldObj_KorokTooreRoofTree_Bottom | the roof tree | placed object |
| 7 | 19 | Obj_KorokPlate, fruit | an offering on the plate | item dropped on the plate |
| 12, 13 | 15 | HyliaWoodRuinShelter, HiddenKorokCheckRoofActor | rebuild a shelter's roof | Ultrahand build, answer check |
| carry | 100 pairs | KorokCarryPassenger_Pair, Destination, Backpack | carry a Korok to its friend | an NPC on the player |

Total: 808 hidden + 100 pairs.

## 2. Shrines

### What a shrine is to the game [read in our code and the data]
- Each of the 152 shrines is its own map, `Banc/SmallDungeon/Dungeon<nnn>_Static/_Dynamic`.
- A game loads it when its own Link takes the entrance's elevator, and leaves the outside world behind. The game reports
  it through QueryIsInSmallDungeon, main+0x4cb1a0, which our `coop_notices.c in_small_dungeon` reads for the "has entered
  <shrine>" notice.
- So a shrine is shared only when both Links are inside the same one. When only one Link is inside, the other game has
  no shrine loaded.
- What our sync does with a stand-in whose player is in a different map is **[estimate, not read]**. Our places are
  world coordinates, and a shrine's are its own local frame (small numbers around 0), so a stand-in may show at a wrong
  place outside, or not at all. That is the first thing to read.

### What the 152 shrine maps hold [read: actor names per map, grouped by my regexes]
- **Every shrine:** the same base. Entrance warp, goal, chest (`TBox_Dungeon_Stone`, 135), event actors, the
  anti-Zonai field.
- **51 shrines have nothing more** than that base (plus a `EftLoc_ZonauBand_01`). **[estimate]** These are the blessing
  shrines, whose test is outside or none.
- **37 have enemies** (`Enemy_Zonau_Robot_*`, the practice dummies): the combat and proving shrines.

The puzzle shrines are built from these mechanisms. A shrine usually has several, so the counts overlap:

| Mechanism (my grouping) | Shrines | Examples of actors |
|---|---|---|
| gates and shutters | 77 | SS_object_ShutterFenceOnly00, DgnObj_ShutterFence_*, BoxShutter |
| physics boxes and boards | 65 | DgnObj_BoardIron_*, BoxIron, KibakoDungeon, Barrel, BlockCrack |
| switches | 56 | AncientBallSwitch, SwitchHit, SwitchTarget, SwitchCandleStick |
| Zonai devices | 44 | SpObj_SwitchWheel, WindGenerator, FastWheel, Rocket, ControlStick, FlameThrower, TimerBomb |
| balls | 40 | DgnObj_AncientBall_*, RockRollA, SpikeBall |
| enemies | 37 | Enemy_Zonau_Robot_Junior/Middle(_Lookout), Enemy_CDungeon_Practice |
| moving floors | 30 | GroundControlActor_SimpleMoveTo / WaveLoop, floatFortParts |
| fire and ice | 25 | FireBox, FirePillar, FireFruit, IceFruit, IvyBurn, Candle |
| water | 23 | WaterPump, DungeonWaterFlow, WaterPlane |
| rails and trolleys | 21 | IronRail, TrolleyRailManagementActor |
| ropes and chains | 12 | Rope, RopeWire, EyeBolt |
| electricity | 11 | ElectricWire_*, ElectricGenerator, ElectricCable |
| beams and mirrors | 10 | BeamDevice, IRBeamDevice, LightMirror |

## 3. The building blocks against our code

| Block | What exists in our code [read] | What's missing |
|---|---|---|
| A. A map-placed object a player moves (rock, ball, box, board, pot) | The object mirror: `coop_players.c` report_props / prop_fn, which sends a placed object this game moves by its world key ("I move <name>"), and the other game holds its copy at the report (is_driven). | **[estimate]** Whether a copy held at the report still presses the other game's switch or sits in its answer place. |
| B. Ultrahand and glue on placed things | The entity sync: `coop_ent.c` (owner per island, states it whole), `coop_bonds.c` (glue), and the copies' gates in `coop_ent_hooks.c` coop_phase0_hook. On (TOTK_COOP_CONTRAPTION=0 off). | Recall (rewind) and Fuse on placed puzzle objects: not read. |
| C. Zonai devices (SpObj_) | The entity sync plus `coop_ctn.c`: a copy's devices are set as its owner's (switches, wheels, sticks, time bombs, springs, burning). | Shrine devices that are map-placed rather than made by a player: **[estimate]** the same path, not checked. |
| D. Enemies | The enemy sync (`coop_enemy*.c`), on. | Nothing new. Combat shrines play as any fight. |
| E. Something broken or destroyed (balloon, target, crate, ivy) | The destroy notice: `coop_players.c` destroy_watch ("was destroyed here; the others are told"). | **[estimate]** Whether targets and balloons count as destroyed objects there. |
| F. The answer check (KorokAnswerResponce, Area, the goal of a shrine) | None. Each game judges its own world. | Nothing, if A, B and E make both worlds the same: each game then finds the answer itself. **[estimate]** |
| G. The Korok's reveal (it pops out, says its line, gives the seed) | None. | **Missing.** One generic event: "Korok <placement hash> found by player N". The other game plays the reveal, and its flag follows the reward option the tester picks (solver only, or both). |
| H. Switch, gate and floor states (a switch hit by a blow, a crystal, a timed gate) | None for map-placed switches. coop_ctn.c covers Zonai device switches only. | **Missing.** A generic state sync for map-placed switch actors (on/off and timer), owned by the game whose Link touched it last, as the device switches are. |
| I. Elements (fire, ice, electricity, burning ivy and candles) | `coop_elem.c`, on by default since 2026-11-24 (141306aac; this row first said off, wrongly). Placed objects with a chemical component are carried by placement hash. | Fixed 2026-11-25 (below, "I, read"): ground fire and strikes from another map or layer. |
| J. Being in the same map | coop_notices.c knows when a Link enters a shrine. | **Missing:** a stand-in whose player is in another map (one Link in a shrine) shown nowhere. Possibly a notice "wait at the shrine" or a follow-in. |
| K. Water, rails, trolleys, moving floors, beams | None. Map machinery each game runs itself. | **[estimate]** These follow from H if they are driven by switch states; time-driven ones (WaveLoop) differ in phase between the games. |
| L. Timed sequences (flower chase, seed catch, races) | None. | Per kind (section 5). |
| M. The reward (Korok seed, shrine clear, Light of Blessing, chest) | A found Korok and its seed: `coop_korok.c`. Shrine states and the Light of Blessing are each player's own (the tester, 2026-11-25; the code that shared them is out of the tree since 2026-11-30), as map chests are (playing.md). | None. |

## 4. Coverage once each missing generic block is added [estimate, ranked by puzzles unlocked]

Assuming A, B, C, D and E work as their names say. Each is a separate check, since only the enemy sync is proven in
shrines and fields.

1. **G, the Korok reveal event (small: one message, the other game plays the reveal).** With A, B and E it makes about
   **590 of 808 hidden Koroks** solvable together:
   - stand on a spot: 145;
   - lift or burn: 161;
   - stone circle, pattern, push into place: 135;
   - pots and plugs: 80;
   - balloons and targets: 67, if E covers them.
   - Without G both players solve but only the solver's game shows the Korok.
2. **J, the same map (a read first, then likely a small fix).** Without it, nothing in a shrine works unless both enter
   together. All 152 shrines.
3. **H, map-placed switch and gate states.** The largest shrine block: switches in 56 shrines, gates in 77 (gates open
   from switches). With A, B, C, D, H and J, my rough count is **about 100 of the 101 non-blessing shrines** playable
   together, less those that need I or K.
4. **I, elements on.** The 25 fire/ice shrines, the 19 burn-the-ivy Koroks, and fire in other shrines.
5. **K, machinery.** About 30 to 40 shrines have moving floors, water, rails or beams. Driven by switches they follow
   from H; time-driven ones may be out of phase. **[estimate]**

Together: about 590 Koroks plus the 51 blessing shrines (whose inside is empty) with G and J. The bulk of the puzzle
shrines with H, then I and K.

## 5. The few that need per-kind work

- **Flower chase (45), seed catch (28), races (79: stump races 34, sky goal blocks 45):** 152 Koroks in 4 kinds. These
  are timed actor sequences that start at one player's approach. Making both games run one sequence is per-kind work.
  The cheap answer: the solver's game runs it, and the other game sees the solver's stand-in and gets the reveal by G.
- **Carry-Korok pairs (100):** a Korok NPC riding on a player or their contraption. That is one kind: the carried Korok
  shown on the carrier's stand-in, as held gear is.
- **The roof tree (34) and shelter roofs (15):** Ultrahand assembly. B should cover it **[estimate]**; checked as one
  kind.
- **Shrines:** I found no per-shrine special case in the data. The 2 odd ones in the "nothing more" group (dials,
  puzzle rings: Dungeon numbers in the scratchpad's shrine_tags.json) look like H. A shrine whose puzzle needs both
  players to stand in one map (J) is the rule, not a special case.

So the per-kind work is 4 Korok kinds plus the carry pair: **5 kinds, about 250 of 908 Koroks**. No shrine needs per-shrine
code that I found [estimate].

## What I'd read next, before any code
1. J: what a stand-in shows today when its player is in a shrine and this Link is outside.
2. E: whether a Korok balloon or target goes through destroy_watch.
3. A: whether a mirrored placed rock or ball sitting at its report triggers the other game's answer area or switch.
4. G: the hidden Korok's reveal: what makes it appear and say its line (its AI and the KorokAnswerResponce link), so
   the other game can play it.
5. H: how a map-placed switch (AncientBallSwitch, SwitchHit) holds its state and signals its gate.

---

## The five reads (2026-11-25, read-only)

### Read 1: a stand-in when its player is in a shrine and this Link is not ("same map") [read]
- **What a game says about itself:** nothing about which map it is in. The heartbeat (`coop_ctr.h CoopCtrHb`) carries
  only paused, loading, enemy and roll flags. `coop_sess.h`'s peer states are RUNS, PAUSED, LOADING, SILENT and GONE.
  Only `coop_notices.c` reads QueryIsInSmallDungeon (in_small_dungeon), and it uses it for the "has entered <shrine>"
  notice alone (near = 2 in the notice packet).
- **What the place means:** a stand-in is placed at its player's reported Link position, a plain x, y, z. A shrine's map
  is in a frame of its own. Its `StartPos` sits at about (0, -2 to 6, ±30 to 84) in each Dungeon<nnn> map, near the world
  origin, not at the shrine's entrance.
- **So, today, when one Link is in a shrine:**
  - The outside game shows the shrine player's stand-in somewhere around the world origin, (0, y, 30) or so
    **[estimate: not seen in a run]**.
  - The shrine game shows the outside player's stand-in at their world place, normally far from the shrine's small
    coordinates.
- **The worse part, for every sync that goes by distance to a Link [estimate, from how they read places]:**
  - The enemy sync's hand-over to a nearer player, the far rule (coop_far.c), the object mirror's 20 m, the census and
    the one roll all take the shrine player's Link as standing near the world origin.
  - The outside game may hand enemies near the origin to a game that has not loaded them, or hold its own auto-placement
    for a player who is not there.
  - The shrine game's own enemies may be judged against an outside Link that happens to stand near its small
    coordinates.
- **The block needed, J (generic, small):** each game states its map in its heartbeat and position report: the surface
  and Sky, the Depths, or SmallDungeon <nnn> (and LargeDungeon or cave if those are separate maps). Every place rule
  then counts a player in another map as absent:
  - the stand-in is hidden (or marked at the shrine's entrance in the outside game);
  - its place is left out of the enemy hand-over, coop_far.c, the roll, the mirror and the census.
  - Two players in the same shrine read as today: same map, same keys and placement hashes.
  - I found no run that entered a shrine with a second game watching. A dry run of it is the first proof.

### Read 2: Korok balloons and targets through the destroy notice [read]
- `coop_destroys.c destroy_watch` notes every keyed actor (not an entity, not a copy, not a name prop_skip leaves out)
  **within 20 m of this game's own Link** (dwatch_fn's test on the squared distance, > 400). Every 10 ticks it tells, by
  world key, any noted actor that went to state 7 to 11.
- **So a balloon or target this Link breaks from more than 20 m away is never told.** The Korok archery kinds
  (KorokTarget, QuietlyTarget, the pinwheel balloons: 67 Koroks) are mostly shot from farther. E covers them only at
  close range today.
- **Fix (generic, small):** note keyed actors near where this Link's arrows land, or within a wider radius for
  target-like names. Not read: which actor a pinwheel balloon is. It may be a part of FldObj_KorokPinwheel, not a placed
  actor of its own.

### Read 3: does a mirrored rock or ball trigger the other game's answer or switch? [read the sync; trigger an estimate]
- **How a moved object is mirrored** (coop_players.c, the comment above PROPS_N, and is_driven / set_driven): once a
  placed object moves in this game within 20 m of this Link, with no other player's report moving it, it is sent with
  its key while within 20 m of a Link, at rest too. The other games force **their own actor** of that key to that
  place (COOP_FORCE_MATRIX) and mark it driven. A game whose actor of that key is not in its live list (at rest, no
  per-actor calc) shows a copy instead, and its own stays where it was (key_missing: "the object can show twice").
- **What the checks read:** a ball switch (Logic/AncientBallSwitch*_Logic) is a sensor area,
  `HoldActorObserverBySensorHitInfo` with ActorName DgnObj_AncientBall_03 and ActorNum 1, held 45 frames into
  `ActorLogicSwitchAS`. So the other game's switch fires from its own ball standing in its area.
- **Read, 2026-12-01: it fires.** The mirror moves the other game's own body by its velocity while it is under 0.5 m off, and sets the
  body itself when it is farther (coop_objects.c force_to), so the sensor has the body. The look for it goes over every actor, at
  rest too (coop_world.c coop_actors_recent); "not updated here" is of 2026-11-05 and no longer so. A game that has none of that key
  shows a copy, and the observer asks the actor's name alone (ActorName, ActorNum 1), so a copy of the ball counts as the ball.
- **Mended there:** a key once missing stayed missing, so the copy stayed beside the game's own thing once that loaded.

### Read 4: the hidden Korok's reveal [read: the logic graphs]
- **Every puzzle kind is a field-logic graph** in `Logic/HiddenKorok_<Kind>_*.logic.module.ainb`: 84 graphs. Their
  kinds, in the game's own words, replace my inferred names in section 1:
  - LiftUpRock (and InIce, UnderIvy, UnderPushRock, UnderThorns), MissingRock, SilhouettePazzle, ReturnPushRock;
  - KorokTarget and QuietlyTarget, TrackingFlower, TimeLimitRing (Start, Goal), KorokCatch and PetitKorokCatch;
  - PullOutPlug, HangingPot, PotSet and QuietlyPot, Offerring;
  - RepairAbandonedBuilding, JizoUnderTheRoof, CeilingClipper, Diving, AirlyJump, StickWall;
  - InvisibleRailMoveKorok, LeafEffect, and Hidden_Korok_BellRings.
  - The carry pairs have their own graphs (KorokCarry_Pair_*).
- **Every kind ends in one graph, `HiddenKorok_Base`.** Its native node `ActorLogicHiddenKorok` has inputs `Found`,
  `Launch`, `Run`, `EmmitEffect`, Logic_Create, Logic_Delete and RespawnTrigger, and puts out `Appear`. A kind's graph
  feeds Base its `Clear`. For example, LiftUpRock's `ActorLogicKorokLiftRock` gives Clear when the rock is off
  (NotBuried); MissingRock's Base gives Clear from its answer.
- **So the reveal has one generic point for every kind:** the native ActorLogicHiddenKorok of that Korok's placement
  going to Found or Appear.
- **The block G, as a plan:**
  - The game where a Korok appears states "Korok <placement hash> appeared".
  - The other game sets the same input on its own node for that placement (Found, or Clear into Base) so its own Korok
    plays its reveal. A game where that Korok isn't loaded is told nothing.
  - Separate from it, behind its own setting, the **reward**: the found flag and the seed in each save. Solver only (the
    default, no write), or both. Either
    way the reveal is the same, so the tester's choice changes one setting, not the reveal.
- **Not read:** ActorLogicHiddenKorok's native code (its class, and where Found and Appear are read in main). That is
  the next read before any code. The node name is the string to find it by.

### Read 5: how a map switch holds its state [read]
- **The RomFS has 14 switch logic graphs:** the AncientBallSwitch ones, AncientSwitch_WithArea, LargeFloorSwitch,
  SlowSwitch, SwitchShutter, SwitchWheel_Respawn and TalkAboutSageSwitch.
- **A ball switch holds no state of its own to send:** its state is "the named ball is in my area" (read 3), held 45
  frames. Its gate reads the switch's ActorLogicSwitchAS.
- **So for switches of that kind, H is not a state sync at all.** It is read 3's question: does the other game's ball
  stand in the area. That makes H much smaller than the first estimate above, if read 3 holds.
- **Not read:** the hit switches and targets (SwitchHit 11, DgnObj_SwitchTarget_A 16 in shrines) have no logic graph in
  the RomFS. Their state lives in the actor (a hit turns it on). A hit by the other player's stand-in does not count
  here: coop_contact.c takes stand-in contacts out. So those need H as a state sync (owner = the game whose Link hit
  it), or the stand-in's hit let through for map switches only. They are 27 placements in shrines.

### What the reads change in the plan
1. **J (same map) is the first block.** It is generic and small: a map field in the heartbeat and the position report,
   and every place rule skips a player in another map. Without it a shrine visit can also unsettle the outside world's
   enemies.
2. **G (the Korok reveal) has one point for all kinds** (ActorLogicHiddenKorok in HiddenKorok_Base). The reward stays
   behind its own setting. Next read: the node's native code.
3. **H shrinks:** ball switches follow the mirrored ball. Only the 27 hit switches need a state sync, or the stand-in's
   hit let through.
4. **E needs its 20 m widened** for targets and balloons.
5. **The deciding run, once J exists:** both Links in one shrine; one rolls a ball onto a switch; read the other game's
   switch and gate. That settles read 3 and most of H.

---

## The build plan (2026-11-25, after the tester's "Yes, go ahead"; reads done, code after the 19:30 merge)

### G, the Korok reveal [read; marked where an estimate]
- **The Korok's brain** (Pack/Actor/Npc_HiddenKorok{Ground,Fly}, AI/HiddenKorok.brain.root.ainb) requests the discovery
  event `DmF_SY_HideCharaDiscovery` when `QueryLogicGetBool('Found')` OR a blackboard-bound bool is true. Found is the
  ActorLogicHiddenKorok input that every kind's graph feeds through HiddenKorok_Base.
- **Separately, the brain sets its logic plug `Appear`** (ExecuteLogicSetContraryBool, contrary `Hide`) from a
  blackboard bool. It writes that bool (ExecuteBlackboardSetBool) from `IsAppearKorok.<instance id>` (the save's found
  flag) OR the blackboard. HiddenKorok's only blackboard bool is `IsChecked` (HiddenKorok BlackboardParamTable).
- **The discovery event is the reward.** Its flow (Event/EventFlow/DmF_SY_HideCharaDiscovery) has
  EventTriggerAppearHiddenKorok, EventTriggerSetAppearOwnGameData (the IsAppearKorok flag in the save) and
  GetPouchContent Obj_KorokNuts (the seed). So triggering Found in the other game gives that player the seed, a save
  write, and a cutscene.
- **QueryLogicGetBool's execute** is shared, main+0x5805f4 (its vtable at main+0x3898210, name getter main+0x269e3d8):
  - the actor is node → +8 → +8 → +0x1f8;
  - the plug id is u32 `[node+0x20]`, looked up by main+0x5806a8 in the logic component `[actor+0x228]+0xd0`;
  - the result goes to `[node+0x38] & ~3`.
  - The id is a hash of the plug name. **[estimate]** It is murmur3_32, as our blackboard keys are (coop_ctn.c,
    coop_game.c coop_murmur3). The code logs the ids it sees on Korok actors once, so a run confirms it.
- **The plan:**
  - **Send:** when a hidden Korok here goes from not found to found, send "Korok <placement hash> found by player N".
    Found means its `IsChecked` blackboard bool turns true (the brain sets it once IsAppearKorok is set by the event).
    Checked twice a second for Npc_HiddenKorok* actors near this Link. New message ENM 113 (enemy range, the lead's
    number): placement hash and player.
  - **Reveal (on by default, TOTK_COOP_KOROK_REVEAL=0 off):** the other game writes `IsChecked = true` on its own
    Korok of that placement, if loaded. Its brain then sets Appear, and the Korok stands there found: no event, no seed,
    no save write. A Korok not loaded then is told nothing; it shows as not found until that player finds it or a "both"
    reward sets its flag. Counted: sent, applied, not loaded.
  - **Reward (both, the tester's choice of 2026-11-25; "Only if there" of 2026-11-30 narrows it, history/PLAN.md). The
    Korok run must show the logged Found plug id matching, and the other game's event firing once (one seed, one
    cutscene), with nothing doubled for the solver.** with both, the other game also answers
    QueryLogicGetBool('Found') true for that placement (a hook on main+0x5805f4), so its own discovery event runs: that
    player gets the seed and the flag, with the cutscene. A Korok not loaded then: nothing.
    The seed is given by the event alone.
  - **Timed kinds** (TrackingFlower, KorokCatch, TimeLimitRing, carry pairs): nothing kind-specific. The solver plays
    them, and the found state reaches the other game as above.

### E, balloons and targets [read]
- A Korok balloon or target is a placed actor of its own: `FldObj_KorokTarget_A_01` (151 placed; 38 of them on
  pinwheels, FldObj_KorokPinwheel_A_01 being only the holder). It has a life, cloth chemistry and a death component
  (DeathParam HiddenKorokObject), so it dies to state 7 to 11 like any destroyed object.
- **The plan (built):** destroy_watch (coop_destroys.c dwatch_fn) notes keyed
  actors named FldObj_KorokTarget* within 120 m of this Link, not 20, so a balloon shot from afar is told. Counted.

### H, hit switches [read; whether it is needed is an estimate]
- **DgnObj_SwitchTarget_A's state lives in its AI** (AI/SwitchTarget.root.ainb). A hit with the right damage type or
  attribute, or a physics impulse over its ImpulseThreshold (QueryPhysicsIsAnyHitEntity), drives SwitchControlState.
  SwitchHit has no AI graph of its own in its pack beyond its info.
- **coop_contact.c** takes out contacts only when the struck actor is a stand-in, or an enemy the sync knows
  (contacts_filter). A map switch's contact from a stand-in's blow is **not** taken out. So a stand-in's sword, which
  swings at its owner's attack, may flip the switch in the other game by itself **[estimate: not run]**. A stand-in's
  arrow is a copy (arrow_copies), and whether it hits is not read.
- **The plan:** no code first. The deciding run reads it: B's Link strikes a SwitchTarget, and A's switch is read.
  Only if it doesn't flip: share the switch's on state, owned by the game whose Link hit it (H as a state sync).

### The runs (after the build)
1. **The deciding run:** both Links put on a ball-switch shrine's trigger area (Dungeon004, about 708 m from the camp,
   or another from the ball+switch list), so both enter. A test setting has game A force its DgnObj_AncientBall onto
   the switch's area. Read B's switch and gate (ActorLogicSwitchAS on), and B's ball (mirrored or missing-key).
2. **A Korok run:** a LiftUpRock Korok (the commonest kind) near the camp; game A's Link lifts its rock by a test
   setting that deletes or moves it. Read A's "found" send, and B's Korok appearing with no event and no seed.


## G, read again before the code (2026-11-25, after the merge) [read]

The plan above took `IsChecked` for a quiet reveal. The bindings say otherwise:
- **The bindings:** a `[blackboard-bound]` input names a global parameter by index in its flag's low bits. The brain's
  global list (AINB header +0x20, Npc_HiddenKorok AI/HiddenKorok.brain.root.ainb) holds int #0 `HideType`, and bools
  #0 `Appear`, #1 `ImmediatelyTurn` and #2 `IsChecked`. HideType and IsChecked carry bit 31: they are blackboard keys.
  Appear and ImmediatelyTurn carry bit 23: the AI's own.
- **What reads them:**
  - node 24 (`IsRequest` of the discovery event's request) is `Found` OR bool #2 **`IsChecked`**;
  - node 9 branches on bool #0 `Appear`;
  - node 17 and node 20 make Appear from `IsAppearKorok` (the save flag) OR Appear, and set the logic plug Appear from it.
- **So writing `IsChecked` starts the discovery event**, with its seed and its save flag. It is not a quiet reveal.
  It is the "both" reward, which is the tester's default. It needs no Found plug id and no new hook (a new address in
  COOP_HOOKED would rebuild every generated file).
- **A reveal without the event** follows the AI's own `Appear` (from IsAppearKorok or set inside the AI). Neither is
  reachable without a save write or a write into the AI's own globals. So "solver" means nothing shows in the other
  game: its Korok stays hidden there until that player finds it.
- **The send side is still open.** The solver's game must notice its own find:
  - Its Korok's IsChecked is not known to turn true on a find; the event, run by Found, sets IsAppearKorok.
  - IsAppearKorok is a Bool64bitKey. Its key is not the Korok's placement hash: none of the 808 hashes is among the
    130,375 GameDataList keys, nor their 32-bit halves, nor a fixed XOR of them. The key comes from
    QueryGetNonStructGameDataStruct ("IsAppearKorok" plus the instance id): **next read**, in Ghidra.
  - With that key, the send side is a Bool64bitKey change seen in coop_gamedata.c's calc hook (main+0xa72b00,
    hooked already), and the receive side can skip a Korok already found there. That stops an echo: the other game's own
    event would otherwise send "found" back.
- **The blackboard write itself** is a known pattern: coop_chest.c sets IsOpened through the game's bool setter
  main+0xb37cc0 (bb, index, &value).

## Built (2026-11-25, no runs: the tester's play checks it) [built; read]

- **G** (`runtime/coop_korok.c`, ENM_KOROK 113): every 15 frames each loaded `Npc_HiddenKorok*` is read for its
  logic plug Appear, by a plain-read copy of the game's own lookup main+0x5806a8 (three trees of the logic component
  `[actor+0x228]+0xd0`), and for its blackboard IsChecked, twice a second. Either turning 0 to 1 on a Korok not told by
  another game sends its placement hash, once, and the log says which sign fired: no read shows which of the two the
  game moves on a find (the AINB reader does not decode a blackboard setter's target), so both are watched. A Korok
  already out when it loads is not sent. A heard hash skips a Korok whose IsChecked or Appear is already true. A heard hash writes IsChecked (main+0xb37cc0) on this game's Korok of
  that placement, so its own event runs; one already out is counted and left; one not loaded waits for its load. A
  Korok set so is not sent back.
  - **[estimate]** The plug id is murmur3_32("Appear"), like the blackboard keys. The first Korok seen logs the ids and
    what each reads (`coop: korok: plugs`); a plug not found reads -1 and nothing is sent. The tester's session log
    confirms it or shows it wrong.
  - Counts every 30 s: `coop: korok: ... found here and told; ... heard, ... set here, ... appeared here already, ...
    not loaded here yet; ... dropped`.
  - Not done: a Korok found while the other game is away. The told list lives for the session only, and the save's
    IsAppearKorok key is still unread (above).
- **E** (`coop_destroys.c dwatch_fn`): `FldObj_KorokTarget*` noted within 120 m.
  Each told break logs `coop: korok target: ... told`.
  - **The key, read:** coop_world.c coop_actors_all keys an object by its name and the place this game first saw it
    run (else where it is now), to half a metre. A target on a pinwheel or rail has moved before each game first sees
    it, so the two keys differ. The receiver (destroy_receive) then takes the nearest live one of that name within 8 m
    of the told place, one not already set off (counted: "not here by its key: the nearest of the name"). A pinwheel's
    balloons may be taken in another order, but each told break takes one, so the Korok's count holds.
  - **The reach, read:** the receiver set a keyed object off only with the sender within 40 m of it. A Korok target
    is now taken with the sender within 130 m, as it is told from up to 120 m.
- **H**: no code. coop_contact.c filters only contacts on stand-ins and known enemies, so a stand-in's blow reaches a
  map switch. Whether the switch flips is for the tester's play.

## Temples' own stages on the map field (2026-11-25, built, not run) [read; the stage names an estimate]

- **A temple is placed twice** in the 1.4.3 Banc files:
  - **In the world:** Banc/MainField/LargeDungeon (Wind, Water, Thunder) and Banc/MinusField/LargeDungeon (Fire), at
    the world's coordinates (Wind at x -2976..-2745, y 1485..2086). A player walks into these, and the map stays the
    world, as it should.
  - **As stages of their own:** Banc/LargeDungeon/LargeDungeon<Fire|Water|Wind|Thunder|Soul|HyruleCastle>, in a local
    frame within about 300 m of the origin. Banc/LargeDungeon/StartPos names them for the bosses
    (StartPos_LargeDungeonFire_Boss, _DefeatBoss), the castle (StartPos_CDungeon073) and the prologue
    (StartPos_HyruleCastleIncident). Soul and HyruleCastle have no world copy.
- **How the game says which stage it has loaded:** QueryBancGetCurrentNormalizedBancName (its execute main+0x25e1474)
  calls main+0x1995210 on a {buffer, capacity} pair.
  - That function walks the scene chain [[main+0x395ff38]+0x28]+0x150 down to the innermost stage and copies its
    name (+0x158).
  - Otherwise it takes the loaded path without its folders and extension (main+0x511d40).
  - It uses nothing of the pair but the buffer and its capacity.
- **Built** (coop_notices.c banc_name, temple_map):
  - Once a second each game reads that name.
  - A name `LargeDungeon<X>` is map 0xff00 + 1..6, held 0.5 s before it counts, as a shrine's entry is; 0xfeff is
    another LargeDungeon name. A shrine stays 1 + n; a temple stage comes first.
  - Every new name is logged (`coop: map: the stage loaded is ...`), and entries are counted ("temple stages
    entered").
- **[estimate]** That the name of a temple's own stage reads `LargeDungeon<X>` follows from the file names. The first
  play's `the stage loaded is` lines show the real names: MainField and MinusField in the world, and something for a
  shrine.

## I, read (2026-11-25, built, not run)

- **The element sync has been on by default since 2026-11-24** (141306aac; with no setting since 2026-11-30). The table
  above said otherwise, wrongly.
- **What it states:**
  - Placed objects with a chemical component (ivy, wood, candles, torches) and the enemy sync's enemies, each named by
    its placement hash or sync key. These are the same in every map, so they are safe.
  - Ground cells (fire on grass), named by **x and z alone**.
  - Lightning strikes, named by a place.
- **What was unsafe:**
  - **Another map:** a cell or strike from a player in a shrine or a temple's own stage stands in that map's local frame,
    near the world's origin. It would light the world's grass near the origin in the other game.
  - **Another layer:** a cell from a player on a sky island lands on the surface grass at the same x and z, and a cell
    from the surface lands on the Depths' grass, whenever the other player's cell window covers that place.
- **Built** (coop_elem.c peer_elsewhere):
  - A player's cells are not taken while it is in another map, or while its Link is more than 300 m above or below this
    Link.
  - A strike from another map is not shown.
  - All of these are counted in the sync's line ("not taken: cells from another map, from another layer, strikes from
    another map") and logged.
- **Each cell's own height (built after the lead's yes, same day) [read].**
  - The cell's set-up, main+0x1f100e8 (FN_CELL_INIT), writes its centre: x at +0x2c, y at +0x30, z at +0x34. The y is
    taken from the ground's heights there (+0x14, +0x18), and the state byte +0xa (R_STATE) is not 0 once set up: the set-up writes it 1, and burning (2) and burnt (3) follow. (The first build of this, ee079db04, tested for 1 and so sent no height for a burning cell; fixed the same day.)
  - ElmCell now carries that y and is 16 bytes, not 12. CELLS_PAGE goes from 96 to 72, so a page still fits a message
    and 4 pages still hold 254 cells. This moves the net version, with the batch's own bump.
  - A copied cell whose height and this game's own cell's at that x and z differ by more than 20 m is another layer's
    ground, and is not taken (counted, "at another height"). Both games set a cell up from the same ground, so the same
    cell's heights agree.
  - The 300 m test of the Links' heights stays only as the fallback for a cell stated without its height (its record
    not set up), counted apart.

## Carry pairs (read 2026-11-30: a talk clears one, no touch)

Read: KorokCarryPassenger_Pair and KorokCarry_Destination (pack AI and event flows), KorokCarry_EventStarter.event.root in
Pack/AI.Global.Product.140, the keeper's AI, and the code named. Until 2026-11-30 this page said that the friend's touch clears the pair
(HoldSendMessageToKorokCarryBySensorHitInfo): no AI of the pair has that node.

- **The pair:** a placed passenger (KorokCarryPassenger_Pair), its friend (KorokCarry_Destination, with a tent _Backpack) and a
  KorokCarryProgressKeeper, found from each other by the links of their placement records (record +0xf0; main+0x253f4b0).
- **The start:** a talk with the passenger: its events SetInProgress and GetGoalPos (the keeper gets message 0x52790000).
- **Near:** the passenger's own AI (ExecuteKorokCarryStartKorok, main+0x2352790) sets IsInClearDist on itself and, by message 0x52790007,
  on the friend, within ClearDist 10 m of the point 4 m before the friend (GoalAreaDiff) and no more than 2.5 m under it; past
  NotClearDist 13 m it takes both back (0x52790008).
- **The clear:** a talk with either of the two while that one reads IsInClearDist: the event KorokCarry_Destination_D_T or
  KorokCarryPassenger_Pair_D_T (one name for every talk with them, cleared or not). The flow gives the seed
  (GetPouchContentByActorName, Npc_HiddenKorokGround<AfterGreeting_KorokCarry>), then EventKorokCarryDoOnClear1 sends 0x52790001 to the
  keeper, which writes the save's `KorokCarryProgress[its instance id]` = Clear and sets its logic's output IsClear (main+0x2351914,
  main+0x23519c0). Started at the friend, the passenger is sent messages and waited for by nothing: it need not be loaded.
- **Two players:** each needs their own talk. With their own passenger loaded the mirror brings it (a placed thing a Link moved, by its
  key), but its AI knows where the friend is only once that player has talked with it (IsAlreadyGetGoalPos; main+0x2352850 to 0x235287c
  and 0x2353698), so it makes the friend ready for one who has, and for nobody else. The mirror's copy of the other's passenger (their own unloaded
  at home) has no placement and no calc after its first ticks (copy_place): it makes nobody ready, so who waited at the friend with it
  beside them could not clear theirs [read].
- **So (2026-11-30, written, not seen):** a clear heard from another game, its player with this one (200 m, same map), sets IsInClearDist on
  this game's own friend of that pair, by its link to the passenger's placement hash, until the pair is clear here (the keeper): the
  player talks to it and gets theirs. A pair that reads clear within 3 s of being seen first is a save's, not told.
- **The watch** (coop_korok.c carry_phase):
  - Each game reads its passengers' IsInProgress and IsClear, its friends and their keepers' IsClear, and logs "carried here" and
    "cleared here".
  - A game's own clear is told to the others in ENM_KOROK with kind 1 (in the message's former padding).
  - The other game counts whether its own pair also cleared within 15 s, or logs why not: not loaded, reads clear now,
    or "stands here, not delivered".
  - A 30 s line gives the counts (`coop: korok: carry:`).
- **Check:** `carry_test.ps1`, `carry_check.py` (the keepers and the talks, by name).

## Floor plates and the other player's stand-in (2026-11-25, moblin-builder: read; a watch built, not run)

- **The plate** (an actor whose name has "SwitchStep": DgnObj_SwitchStepOnce_*, FldObj_SwitchStep_Cave, ...): its button
  (Ptm_DgnObjStaticDynamicSwitch_01_Button, SwitchStep_Body_1) is a Dynamic body on the GroundObject layer **[read:
  research zonai/gear-physics body_layers table]**, on a slider whose travel is its On or Off (coverage2's read).
- **What the plate tests** [read, 2026-11-25: the pack's AI SwitchStepSliderConstraint(Once).root.ainb; its one
  selector SelectorSwitchStepOnOff, main+0x279c76c, parameters at main+0x279cb8c]: the travel alone. Each update
  reads the physics constraint named "SwitchSlider" and takes its position less its minimum. It is On once that is
  at or under DistanceThreshold for FrameThreshold frames running, and Off again past it unless IsOnce. No actor, no
  contact and no weight is read. So whatever holds the button down presses the plate, whether a Link, a box or a
  stand-in, and the stand-in presses it exactly when its body pushes the button down.
- **The stand-in's body does, by all that is read** (2026-12-01; not seen). The plate: the button is a Dynamic body of 25 kg with
  no gravity, held up by the slider's motor (80 N, the cave's and the large ones 90 N; travel 0.36 m, large ones 1.30 m),
  On at 0.15 m or less above its lowest for 6 frames (`DistanceThreshold`, `FrameThreshold`; the Once graph 0 frames), the same
  in every graph of the ten packs that have one (SwitchStep, SwitchStepOnce, SwitchStepLOnce, DgnObj_SwitchStepOnce_B,
  DgnObj_Small_SwitchStepOnce_A_L_02, DgnObj_Electric_SwitchStepOnce_A_01, FldObj_SwitchStep_Cave,
  FldObj_AncientPillarSwitch_A_01, SkyObj_Structure_Parts_Variant_B_85, TwnObj_HyruleCastleObject_SteppingSwitch_A_01).
  - Awake: the stand-in is put in place every tick by main+0x45ce70 -> 0x25a450, a transform request, and the flush
    (main+0x182eb0 -> 0x184530) wakes every body its own filter meets within its box and 1 cm (main+0x189550). So a button at rest is
    woken. The broadphase then has it as moved (main+0x185ea0).
  - Meets: its main body is on the layer Player with the Player's own masks (the pack's MainMatterRigidBody, kept by
    make_puppet_pack.py), in the world (the same body shoved a steering stick, and 13,016 of its pairs were let in before
    coop_life.c refused them). The button is on GroundObject, where it meets the Player that stands on it in one game. The one
    thing of ours that refuses a pair of the stand-in's is I16, for a contraption's part; a plate is none.
  - Wins: the body is static, so nothing the motor gives moves it; it lies where its owner's Link stands on the pressed
    button, up to the whole travel inside a raised one, and it goes down with it, 60 ms behind. 0.15 m is far over
    what a contact leaves open.
  - Not read: the numbers of the layer matrix; that the solver takes a static body against a motor of 80 N so is how Havok
    works, not read here.
- **Shared** (2026-12-01, not run; coop_plates.c): since only the slider's travel is read, whatever holds the button down is a press. A
  game whose button is down of itself (a Link, a box, a stand-in) says so five times a second (the hit switches' packet), the
  others in that shrine push their own button down while that word is fresh. A game that pushes, or did within 1.5 s, says
  nothing of that plate, so no two hold it down for each other. Whether the stand-in's own body presses it no longer matters.
- **The watch** (coop_plates.c): once a second, for each plate within 30 m of a
  stand-in, the button's height against its rest (its highest with no Link or stand-in within 3 m); "pressed" is the plate's own
  On, 0.21 m down or more (1.15 m for a large one; until 2026-12-01 it was said from 1 cm on, so it could not fail); a stand-in standing
  on it (1 m across, 0 to 1.5 m above) logs "coop: plate: <plate> pressed by player <n>'s stand-in" once per plate and
  player, or "<plate>: player <n>'s stand-in stands on it here but its button is not down" at most once per plate a
  minute, with the counts. If the next play shows the second line, the plate's state is carried as one share with H. (No kept
  log of 2026-11-29 or -30 has either line: no play was at a plate.)

## Shrine machinery on a clock (2026-11-25, read; WaveLoop built, not run)

- **What runs on a clock** [read: the 1.4.3 Banc files]: only the GroundControlActor loops.
  - 20 in 8 shrines: Dungeon053 has 10 WaveLoop platforms; 007 has 3 RailLoops carrying IR beam devices; 043 a
    RailLoop and a Rotate carrying a jump board; 004 a Rotate (a pile and a board); 044 a WaveLoop carrying an
    AncientBallSwitch; 048 a rotating floor; 042 a rotating cylinder; 066 a WaveLoop carrying a SwitchTarget.
  - The world has 24 Rotate and 2 WaveLoop more.
- **What follows a switch instead:**
  - SimpleMoveTo (47 in 15 shrines) makes one move, started by its logic.
  - The shrines' logic timers (HoldGeneralDelayBool 117 in 63 graphs, HoldGeneralTimerSwitch 28 in 18) count from a
    switch.
  - These follow switch state (H), not a clock.
- **Rotate was already synced:** coop_ground.c, since 2026-11-07. The host sends each node's angle,
  speed and switch bytes, and the others' updates take them.
- **WaveLoop, built** (coop_ground.c "Swaying ground"):
  - Its helper (main+0x298ac9c) keeps six phases at +0x38..+0x4c, each moved on by 2 pi x time / its cycle.
  - Its enter (main+0x298a800) takes each phase from where the group stands, so two games' swings stand apart by their
    load times.
  - Both nodes' updates are hooked: logic main+0x1cf0668 (helper node+0x28, actor node+8), and AI main+0x2329edc
    (helper node+0x20, actor [[[node+8]+8]+0x1f8]).
  - The host sends the phases ten times a second ("WV" packets on the HIT channel). Each other game's update takes them,
    moved on to now by its own cycles, only when they stand more than 0.05 rad apart.
  - Counted: nodes adopted, phases put right, statements sent. Each node is logged once with its key (`coop: wave:`).
  - After the lead's review (2026-11-25):
    - The host also sends its factor. It is 0 while paused: the AI node's byte at [node+0x78] is 0, or the logic node's
      input at node+0x24 is 0. A paused host's phases are not moved on.
    - A node is keyed by its placement alone; one without a placement is skipped and counted.
    - A node seen up to 2 s ago is read only while its actor's state (2..6) and generation still hold, counted.
- **RailLoop, built** (2026-12-01, not run; coop_ground.c "Ground on a rail"): 4, in Dungeon007 and 043. [read]
  - Its logic node is main+0x1cefc9c (enter) and main+0x1cefe48 (update); main+0x1cf0c04, read before as a candidate, is a move-to
    node's. The rail's cursor is at node+0x40: the rail point, the part of the way to the next, the direction and the wait at a point;
    main+0x29508d8 moves it on, main+0x29513bc says where it stands.
  - The map's host states it with the swaying ground's packets; the others take it, moved on to now by the game's own function, when it
    stands more than 0.15 m from theirs. The update's read of its move byte (hooked already) is where it is taken: no new hook.
  - Whether it moves at all is its own logic's move byte in each game, as a switch's (H).
- **Everything else that moves on its own in a shrine** (parts-hang, 2026-11-25) [read: every actor placed in the 691
  Banc/SmallDungeon maps, and their packs' AI and blackboards]:
  - DgnObj_FloatingWaterTap_A_03, 5 taps in Dungeon069 only, is the one more clock. Its AI (CreateFloatingWater:
    ExecuteShootFloatingWater, IntervalTime 3 s) shoots a floating water block at an interval and moves it with a set
    velocity. Its frame counter (CreateCurrentFrame, CreateTotalFrame) is the graph's own variable, not a blackboard key:
    the tap's blackboard holds IntervalTime, OunceRestitutionScale, StartSpeed and two bools only. So two games' taps
    shoot out of step, by their load times. **Built**
    (2026-12-01, not run; coop_ground.c "A floating water tap"): the node counts down at its own +0x24 and only while its last
    block is 1 m off (+0x30); the map's host states both, the others count with it.
  - Water levels: the water planes (FldObj_WaterPlane_A_01 in 12 shrines, DgnObj_Small_WaterPlane_A_01) have no AI. They
    rise or fall only as GroundControl moves started by a switch, so they follow H.
  - Not clocks: the clock hands (DgnObj_Small_ClockHand_A_01, Dungeon063: SwitchGear AI) and the water wheels
    (DgnObj_Small_WaterWheel_A_01 to _03: SpurGear AI, Rotate with start and end speeds) turn when their gear is turned.
    The waterfalls and DungeonWaterFlow are models and effects that do not move.
- **Stand-ins on moving ground:** ride_resolve names a ridden placed object by its key from where it was first seen.
  For a moving platform that differs between the games, so the stand-in stands at its player's world place. With the
  phases the same, that place is on the platform in both games.

## The discovery event in the other game (2026-11-25, read; counted, not run)

- G's "both" makes the other game's own discovery event (DmF_SY_HideCharaDiscovery) run whenever the solver finds a
  Korok. **The game waits for a fitting moment itself** [read, the player's AI]:
  - Player.action.root has an InterruptWaitForEventStart state.
  - Player.scheduler.reactionpreevent picks the pre-event pose by what the player is doing: Wait, Ride, RideRobot,
    RideDragon, Manipulate, Swim or Crouch.
  - So the receiver adds no gate of its own. [estimate: whether a fight or a glide holds the event back is not read;
    the count below shows it]
- **Counted** (coop_korok.c): from this game's IsChecked write to the event playing here, read by pose-pack's
  coop_story.c (`coop_story_event_name`).
  - Each wait is logged: "discovery event plays here N s after".
  - One not played within 120 s is logged and counted.
  - The 30 s line gives the average and the longest wait.
- **The stand-in through the event:** coop_story.c (pose-pack, in main since net 48) hides a stand-in while its
  player is in a "Dm*" cutscene, and this event is one. Nothing more is needed here.

## Recall on what another game drives (2026-11-25, read; built, not run)

- **The game** [read]:
  - Recall's "being rewound" is on the same component the Ultrahand hold uses, [comps+0x480]: its word +0x150, bit 3.
    QueryActorSpecialPowerIsRewindingByReverseRecorder's execute, main+0x25c33b4, reads it through main+0x1b0ef0c.
  - Only a game's own Link rewinds in it: a co-op Link's abilities do not run in the viewer's game (coop_game.c).
  - No clean remote start was found: the Player's own AI runs it (ExecutePlayerReverseRecorder), with its own target
    pick (main+0x1bd0138).
- **Before:** a copy of another game's object was put at its owner's place every tick (the object mirror's
  place_copy), or held at the other game's last report for 5 s (keyed placed objects, props_hold), or kept by its
  island's owner (a build's part). A Recall on it was pulled back each tick.
- **Built** (coop_ctn.c coop_rewound_here, coop_hand_has):
  - "Rewound here" counts as "held here" wherever a hold hands an object over:
    - the object mirror's take-over of a copy (obj_take_over);
    - a placed object becoming this game's to send (prop_fn);
    - the 5 s hold at another game's report, which now also skips a held object, so a grab in those 5 s is no longer
      pulled back;
    - the entity sync's held island, and its never-take-from-the-hand guard.
  - The old owner's game then makes its own actor the copy, as for a grab, and shows the flight back.
  - Counted per place: `coop: recall: ... rewound by this Link: this game's to move now`.
  - [estimate] The object's recorded track lives on its actor, which stays across the handover, so the rewind goes on.
- **An enemy's thrown rock sent back** (built 2026-11-25, ENM_RECALL, `coop_enemy_shot.c` "A recalled projectile"; read again
  2026-12-01):
  - The caster's game states its projectile's pose while it is rewound and 3 s after; the others drive theirs of that record.
  - The bit asked is the generic component's: those that take Recall (AcceptReverseRecorder: the Octoroks' rocks,
    Enemy_MiddleBoss_Goron_Bullet, the Taluses' arms) have it, and Enemy_Octarock's own AI asks it of its rock by that
    very query (OctarockWater.interruptseq).
  - What sets that bit is not found (history/PLAN.md D106): the first "recall:" line shows it.
  - The rewind runs on the caster's own actor, which no other game drives: nothing is handed over.

## One fight, not one story: boss phase flags (2026-11-25, read; built, not run)

- **The tester's rule:** the story is each player's own, but a fight two players are in together is one fight.
- **What a phase is** [read: the 1.4.3 Banc placements' Presence, the logic modules]:
  - A bool world flag that gates the arena's placements: walls, areas, the next wave, the rematch bosses, and the next
    phase's EventRequestActor (Dm_GA_0030, 0032, 0028, MainChallenge_BeforeVSGanon in the finale).
  - The finale's waves are set by Set_Ganondorf_ArmyBattle_*: TriggerGameDataSetBoolTrue on an AND over the wave's
    enemies, under the MainChallenge step DefeatMonsterArmy. So a wave follows its enemies' deaths, which the enemy sync
    carries, and both games mostly set it themselves within moments. The EventRequestActor appears with the flag and
    asks for its event, so the phase's cutscene follows in each game.
- **The flags** (coop_gamedata.c boss_names, 31): the plain flags among the arenas' Presence flags.
  - Arenas: the finale (MinusField E-4), the Wind and Fire temples' bosses, the Fire and Water mid-bosses, the Spirit
    boss, the three maze bosses, and the Korok forest's colosseum.
  - The "_Exp" flags are expressions of story flags, never set, so they are left out.
- **Built** (coop_gamedata.c "One fight, not one story"):
  - Shared on its own path, with no catch-up.
  - **Sending:** a game sends a listed flag it sets to true while another player stands in its map (the map field)
    within 200 m of its Link. Sets are caught from the bool queue at GameDataMgr::calc and from the event-flag setter's
    hook. Each is sent three times ("BOSS" packets on the HIT channel).
  - **Taking:** a game takes a flag only while its own Link stands in the sender's map within 200 m of the sender's
    Link, through the game's own bool queue.
  - **Counted:** sent, taken, already set, not sent (nobody in this fight), not taken (this Link not in it).
  - **The cutscene's delay:** "event '...' starts here N s after a phase flag taken from another game / set by this
    game".
- **Not done:**
  - A phase cutscene that the second game would only get from the taken flag: its own EventRequestActor runs its own
    event, so it plays there too, at most the network's delay later. The count shows any longer wait.
  - The arena limits are "the same map, within 200 m of each other", not the arena's own outline. The arena outlines
    are map data, and would have to come from the RomFS at run time, not from the repository.

## H, hit switches: read and built (2026-11-25, not run)

- **Switch kinds in the SmallDungeon maps:**
  - The physical objects: DgnObj_*SwitchTarget, *AncientBallSwitch*, *SwitchStep*, *SwitchGear*, candlesticks and
    SpObj_SwitchWheel.
  - The helper switch actors: SwitchHit 11, AncientBallSwitch 8, SwitchStep 6, SwitchStepOnce 5, SwitchGear 6,
    SwitchCandlestick 4, SwitchWind 7, SwitchHitOnce 2.
- **How each states itself** [read: their packs' AI]:
  - All of them give the shrine's logic plugs (OnState/OffState, or SwitchAS), which their own AI rewrites every
    update. A plug written from outside does not hold.
  - **Plate** (SwitchStep): SelectorSwitchStepOnOff, from its slider constraint, i.e. physics. Its cause is a weight.
  - **Ball switch** (AncientBallSwitch): ActorLogicSwitchAS, i.e. the ball's body on it.
  - **Hit switch** (SwitchHit, SwitchHitOnce, DgnObj_SwitchHitGravity): its root AI's own bool "Active". A hit sets it
    with ExecuteBlackboardSetBool, and SwitchControl turns it into the plugs.
  - **Candlestick:** no AI. Its fire is the element sync's.
  - **Wind switch:** a windmill's rotation, its physics.
- **What was carried:**
  - A ball moved by a player is a keyed object the mirror carries, so the other game's own ball reaches its own switch.
  - Nothing carried a hit or a switch's state.
- **Built** (coop_switch.c):
  - The game whose hit switch's own AI writes "Active" (ExecuteBlackboardSetBool's execute main+0x625fc8, hooked; kind
    0, the name "Active", the switch's actor known by its placement hash) sends {placement hash, value}. It sends it
    three times, in "SWCH" packets on the HIT channel.
  - A game whose Link is in the sender's map sets the same bool on its own switch, through the blackboard's own setter
    (vtable +0x78). The map is a shrine or a temple stage, never the world, and is judged by this game's own view of
    the sender, its NetState.
  - The switch's root blackboard is found from its nodes' ticks (main+0x1920), keeping the one whose lookup of
    "Active" answers.
  - **No echo:** the setter is not the node, and a write of the value already held is no news.
  - **Counted:** sent, taken, already so, sender not in this map, switch or blackboard not known within 10 s.
  - The read of the AI's own blackboard is facts/engine.md 9.1.
- **The toggle SwitchHit, read (2026-11-25)** [read: SwitchHit.root.ainb with research's ainb.py; Ghidra]: its root's
  own bool #0 is "Active", as SwitchHitOnce's. Its writes are ExecuteBlackboardSetBool of kind 0 and key Active: True
  (nodes 3, 4), False (6, 30), and the toggle (node 32), whose value is QueryInvertBool of Active (node 40). SwitchControl
  (node 7) and SwitchControlState read it.
  - The execute writes only when the node's +0x18 bit 1 is set and its class's vtable +0x110 is the base one. The
    sender now checks both: without them, a toggle node run again with the bit clear would have read the old value as
    a change and sent a false flip. Counted as "set-bool calls that write nothing".
- **Not done:**
  - Plates: a stand-in's weight is not read, so it is on the tester's play list.
  - Ball switches: the shrine-ball run was held, so they are left to the mirror.

## Koroks, only if there (2026-11-30; compiled, not run)

The tester's decision ("Only if there"): a Korok another player finds is found for a player, with its seed, only when they were
there when it happened. It replaces the "both" reward of 2026-11-25 and its catch-up list (G, above).

- **There: within 200 m of the Korok, in its map, judged in the game that hears of it**, by its own Link as the word comes (in a
  menu they are where they were; in a load they are nowhere). One number for every kind, and why 200 [read: 1.4.3's
  RSDB/ActorInfo and Banc files, 808 Koroks and 100 pairs]:
  - A hidden Korok loads within 170 m, its areas, answer checks and start blocks within 180 m. So beyond 200 m a game has no
    Korok that could be found there, whatever its stand-ins, copies or moved objects do.
  - A balloon lies up to 76 m from its Korok and is told from up to 120 m: 196 m.
  - Every other part lies within 116 m of its Korok, but a flower chase's (161 m) and a race's start (median 77 m, nine in ten
    within 167 m, the longest 288 m, a sky race's 185 m): a player who waits at the start of one of the few longest races is
    not there.
  - A carried friend: there is where it is delivered, the pair's Korok. The one who was there gets theirs by their own talk with their own
    friend ("Carry pairs"), their passenger loaded or not.
- **What gives it: the Korok's own brain, asked by IsChecked** [read, 2026-11-30, after the run korok1]. The brain asks for
  the discovery event while Found OR IsChecked, but only while its logic outputs say Hide, not Appear; Appear it takes from the
  save. So a Korok the save has found asks for nothing, whatever is written. korok1 was played on the camp save, which has every
  Korok found (its pouch holds Obj_ProofKorok), and our code could not tell: an output's id in the logic's tree is its name's
  hash ^ 7 (main+0x2367670), and Appear was read by the plain hash, so every Korok read "no such plug". Both are read now. [Seen: in 129 records on that save
  a Korok's Found reads 1; on the early save of profile-v143 it reads 0, build/root-both-void.]
  - IsChecked is written only while the brain says Hide and the actor is calculated (state 4, within about 70 m), and again at
    each look until the event is asked for ([event member]+0x24 is 1). ASK_S (3 s) on with nothing asked for, the event is
    asked for by name through the game's own request (main+0x2b231cc), once.
  - **Distance:** the event's request itself asks none [read: main+0x2b232d4, main+0xcac4cc, main+0xcac698]; it is the brain that
    runs only in a calculated actor. So a player who was there, 70 to 200 m off, sees nothing then, and gets the Korok's event when
    they come within about 70 m of it, as long as the session lasts. What the event does with a Link farther off (it has a
    step that relocates the player round the Korok) is not read, so it is never asked for from there.
  - **A solver's find** is told by Found, Appear or IsChecked turning true in a Korok whose brain said Hide for 2 s before.
- **Not there: nothing, now or later.** No list at a join, a return or a load. One that was there and whose Korok is not loaded
  yet still gets it when it loads.
- **Its puzzle stays to be done.** What the world syncs carry of one [read: coop_players.c], and what is done:

| What | Could it solve or spoil the puzzle of one who was not there? | Now |
|---|---|---|
| a moved rock, stone, plug, pot (the object mirror, by key) | yes: it is put where the finder's is, also at rest while either is within 20 m of it | not taken farther than 120 m from it (a loose or rolling rock, 84 m): so never by one who is over 200 m from its Korok, whose parts lie within 76 m (116 m); nor, after a find without this player, within 130 m of that Korok |
| a copy of one whose own stands unloaded | yes: a second rock on the answer place | the same |
| a roof over a statue, an offering on a plate | yes: the copy of any board or fruit counts | any placed thing or food within 12 m of a Korok found without this player is not taken |
| a popped balloon, a broken rock (destroyed) | yes: balloons load from 300 m | as the moved rock |
| the log of the session's destroys | yes: gone at every load, so never solvable again | a puzzle's things are not in it: they come back by the game's own rule |
| a stone fused to a weapon | yes: taken away | as the moved rock |
| a stand-in in a puzzle's area (its body has the Player's layer, as the areas ask) | only where the Korok is loaded: within 200 m, so by one who is there | nothing needed |
| things glued or held with Ultrahand (the entity sync), fire on a balloon (the element sync) | yes, as the moved rock | asked of gaps-fuse (their files): the same question, `coop_korok_left` |

  It is asked by `coop_korok_left`, and counted ("words on a puzzle's things not taken"). When this game finds the Korok itself it
  ends.
- **A joiner** hears which Koroks this game found before it came, as not theirs, so the same holds for them.
- **The price:** a player 84 to 200 m from a Korok's rock (120 m from any other part) does not see it moved by the other, and sees it
  where it was; they are given the Korok all the same. A rock, push rock or shelter that is no Korok's is taken however far off: of the
  surface's 847 of these kinds 293 are a Korok's, by its AiGroup, and all of them lie within 130 m of it (4 of the others do too) [read:
  the Banc files]; in play it is read off the placement records of the rock's map unit (coop_korok.c rock_piece).
- **After a save was loaded** (a wipe) what was found and told is another time's: a find is told again, and nobody gets an event for one
  of the time before. Another session's finds are forgotten; those who are met name theirs.
- **Not covered:** a puzzle half done together, then finished after this player left: their half stays as it was until the game
  makes the area anew (solvable, never worse than they left it). A Korok found in an earlier session is not told.
- **Check:** `tools/coop/korok_check.py` (17 made records; it fails one given from afar, one not given to who was there or
  given with no event of its own, and one solved under who comes later), on the audit's "koroks". **Run:** `tools/coop/korok_test.ps1` (its question is at its head).
- **The one look:** one player finds a Korok with the other beside them, and one with the other far away: does the one beside get
  the Korok's event and its seed, does the other get nothing, and is that puzzle still undone when they walk to it?

## Shrines and lightroots, two players (2026-11-30, "Only if there")

Read from the game's data (Set_DungeonClear_Base, DungeonGoalTerminal, DmF_SY_SmallDungeonGoal, MinusFieldCheckPoint,
DmF_SY_CheckPoint) and from 1.4.3's code; not run. No game data is sent between the games for either.

- **A shrine: each player finishes it themselves, at their own altar; nothing is written for the other.**
  - The altar's press, its event and what the event does are that game's alone: it asks that save whether the shrine is clear
    (EventQueryIsClearDungeon: a clear one gives no second blessing), gives the seal, writes EventTriggerSetDungeonClear and
    takes that Link out (EventReserveBancChangeExitSmallDungeon). So one blessing each, also both at once, also one who had it.
  - The other game's shrine is its own map: nothing in it ends or unloads when the first player is taken out. The altar is
    gated by its own press alone.
  - The way to it is each game's own doors, opened by that game's own puzzle (what the syncs above carry). A door one game has
    open and the other shut is a puzzle gap, not the altar's. What the first player held or stood on is gone when they leave
    [inferred].
  - A player who comes out without pressing theirs has not cleared it, by the rule.
- **Story:** the altar's event has steps for the four shrines of the Great Sky Island (Dungeon060 to 063) and the last of all;
  each asks its own save. A player inside is there by their own game, so none is pushed by the other's press.
- **A lightroot: both at it get it, by each game's own event** (`coop_lightroot.c`).
  - Until a game's own root is pressed it is dark there: its light, the map's mask and its travel point come from that save's
    ArrivalPointState. So of two at one root the second saw it dark while the first saw it lit.
  - The first player's press is told (its placement hash). In a game whose Link is within 30 m of that root (the light's own
    radius in its file), in the same map, with the presser there too by that game's own view, the root is given the message a
    press gives it (main+0x1b28234, the AttentionSender's receive); its brain and DmF_SY_CheckPoint do the rest: that player's
    Link is put at the root, as for a press, and gets the map, the light and the travel point. One lit there already gets
    nothing.
  - Farther off, joining, coming back or loading: nothing. Coming nearer, that player sees a dark root and lights their own.
  - The event's reward for every root lit, and its first-time words, ask that save.
- **What can fail:** the handler is the AttentionSender's own message receive (its class's virtual +0x90) and the brain's question
  reads what it writes: read, not seen. Whether a held event waits for a Link in the air or in a fight is the game's, not read.
- **Koroks** have their own path (`coop_korok.c`, PLAN W18). Their puzzles' things in the entity and element syncs are left when
  `coop_korok_left` says so: an island whole (`coop_ent_rec.c rec_left`), fire stated on a placed thing (`coop_elem.c`).
- **The check:** `tools/coop/gamedata_test.ps1` (its four questions are at its head) and `gamedata_check.py` (both games' whole
  game data before and after). The shrine is for the eye: two players in one shrine, P1 at the altar first; P2, still inside,
  sees P1 go, presses their own altar, gets one blessing, comes out; both maps show it cleared.
