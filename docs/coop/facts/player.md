# The player: Link, gear, riding, hits on Link

What the game does with the Player actor, its gear, what it rides and what hits it (TotK 1.4.3). Conventions are in
[README.md](README.md): addresses are main+offset, `comps` is the component table `[actor+0x228]`. Each fact carries a
mark: **read** (code or data), **measured** (seen in a run, with its date), **inferred**, or **open**. The actor
lookup, the actor's position and rotation, skeletons, animation slots, input and the camera are in
[engine.md](engine.md); Ultrahand, glue and devices are in [zonai.md](zonai.md).

## 1. The Player and its life

**Life** [read]
- Link's life is the ordinary Life component (`comps+0x2f8`), with ExtraLife (yellow hearts) and BreakLife on and a
  Player damage calculator. Current life is a u32 at `[L+0x1830]+8`, max at `[L+0x1838]+8`, in quarter hearts.
  Measured 2026-11-04: 14 of 152 for 3.5 of 38 hearts. Source: enemy-system "Link as the victim"; re-notes "Enemies".
- The life update main+0x4400b0 applies the frame's damage. It also asks death kind 16 itself when an actor's life
  reaches 0 (for parts: zonai.md 9).
- **Open (C23): where Link's hearts really live.** In a 2026-11-06 session Link lost hearts while the cell above did
  not go down and main+0x4400b0 took nothing off it; the note concluded "a Player's hearts are kept elsewhere". Other
  runs (2026-11-06, hits delivered through main+0x31dbc0, section 4) saw that cell fall 14 -> 11 -> 8. Not settled.
  Source: proxy-plan "A bomb arrow's blast hurts the far Link" against re-notes "Enemies".
- **Invincibility gate** [read]: while Player flag P+0xae8 bit 19 is set (the byte `[[comps+0x3a8]+0xaea]` bit 3),
  the Player damage calculator drops most hits (one hit hash, 0x907efc91, still passes). Its setter is not found.
  "PlayerDamageMessages" only makes a Sage talk. Source: enemy-system "Link as the victim"; research: enemy/gaps/G7 4.3.

**What a Player's update writes outside itself** [read, measured 2026-11-04]. A second Player actor running its own
update showed which shared systems a Player touches (the tour runs of re-notes "A co-op Link must not change this
game"):
- Game data: setters main+0x170210, 0x16fdcc, 0x170490, 0x282280, 0x2aabf84, 0x923d20, 0x16ee70, 0x31d824 are
  called from inside a Player's update, some every frame from the player state code (main+0x281d28, 0x281d40,
  0x282a0c, 0x2b04c8, 0x2b0568). main+0x923d20 (game data [main+0x395dff0], 1, &key, value) sets an enum; the Player
  calls it from main+0x207eba0 with key 0x57f52eb8 (the record of the player's last action, values from the table
  "AttackByWeapon" and others), and the instant tips ("To shield surf...") show from it.
- Tips: main+0x207ea50 (tips manager, tip id) queues a tip.
- HUD control guide: every Player's calc shows and hides prompts on the one CtrlGuide screen (engine.md, input and
  UI).
- Ability screen effects ([main+0x3a5e878]: start main+0x2056f3c, end main+0x205719c, focus main+0x2057384) and the
  Ultrahand object highlight main+0x585a30 (from the model update main+0x580ff0, outside the calc) follow whichever
  Player uses an ability. The red Ultrahand tint showed in the other view for 4-5 frames.
- The A button of a Player starts talks, pick-ups, opening, cooking and mounting on whatever this game holds near it.
- A Player's fatal fall brings the game's Game Over.
Source: re-notes "Instant tips from a co-op Link", "A co-op Link must not change this game".

## 2. The EquipmentUser

The EquipmentUser component is `comps+0x230` on the Player and on enemies. [read]

| Offset | What | Mark | Source |
|---|---|---|---|
| +0x28 | gear table, 0x18 a row; the row's first word is a reference whose +0x40 is the item actor | measured 2026-11-04 | re-notes "Gear" |
| rows | 0 weapon, 8 head, 9 body, 10 legs, 11 sheath, 14 quiver, 15/16 extras; bow and shield rows not seen (found by name) | measured | re-notes "Gear" |
| +0x570 + slot * 0x100 | per-slot request records; +0xf0 the slot's command word, +0xf4 the visible byte | read | enemy-sync-spec B.34; research: enemy/gaps/R19 |
| +0x660 | weapon attack byte: 1 for about 0.1 s in each swing (same offset in 1.2.1) | measured 2026-11-07 | proxy-plan "the stand-in as TotK Online's" |
| +0x1430 + 8 * slot | the slot's create handle | read | re-notes "Gear" |
| +0x1620 | an object every EquipmentUser shares (the Player's and any other's point to the same one) | measured 2026-11-07 | proxy-plan, held-item placement |
| +0x3f14 | the lightning wait's time | read | element-sync-spec 5.6 |
| +0x4600 | flag word (bits below), written only by atomic read-modify-write | read | research: enemy/gaps/G7 4.2 |
| +0x4608 | a position stored when bits 4/5 of +0x4600 are set | read | G7 4.2 |
| +0x4620 + slot | in-hand byte per slot (slot 0 weapon, 3 bow, 4 shield), bit 1 = in hand | measured 2026-11-05 | re-notes "Items in hand" |

**Flag word +0x4600** [read unless marked]
- Bits 10 to 13: read by the guard classifier (section 4) as guard (11, 13) and just guard (10, 12). Their writer
  was not found; most likely the shield animation's JustGuard window [inferred].
- Bit 16: the lightning wait. Set only by the Sage's thunder field node (main+0x2438e60, through the request
  0x75e90009 to main+0xe26964) and by the AI node OneShotEquipmentUserSetLightningWait (main+0x2529c3c), which no
  graph of 1.4.3 uses. A thunderstorm's static warning on metal gear is not this bit but the gear's own chemistry
  (elements.md). An arrow shot during the wait carries lightning (ShootableArrow_IsLightningWait, main+0x1d1fb70).
- Bit 17: set when an attack meets the raised shield; the Player's hit filter cancels a hit while it is set
  (section 4). Measured 2026-11-06.
- Bit 19 (0x80000): the jump or fall attack. Bit 33: an arrow attachment. Source: enemy-sync-spec B.34.
- Bits 4/5 (0x10, 0x20): set by main+0x1b738e4. G7 read that function as "weapon use begins"; the later enemy reading
  uses it as an enemy's drop call (enemy-sync-spec B.13). Which is right for the Player: open.
- Bit 45: set by main+0x1b7c3f4 when an equip fails or the slot is empty.

**Visible byte** [read]: the game's setter main+0xced8c0 writes the byte at +0x570 + slot * 0x100 + 0xf4 and sets bit
0x200 of the slot's command word, which the component's own calc then acts on. Other command bits: 0x100 damage,
0x20000 extinguish, 0x10000 re-fit. Source: enemy-sync-spec B.34.

**In hand** [measured 2026-11-05]
- The hold query main+0x3e322c (eq, slot 0 / 3 / 4) answers 1 when the item is out; it reads the in-hand byte's bit 1.
  The item's own hold state (`[[item+0x228]+0x208]+0x3d0` bit 0, `+0x3d4 == 1`) is a second, separate record.
- The bow's in-hand bit is set only for a moment when the bow comes out, not while aiming.
- The game's in-hand calls (1.4.3 addresses matched from TotK Online's 1.2.1 ones): setEquipmentInHand main+0x4f5700,
  removeEquipmentInHand main+0x4f5194 [read].
- main+0x3e322c reads the row's actor link at eq+0x20 + row x 0x18 (rows 0 to 7; a row past 7 reads row 0) with no check
  of its own: id at +0x10 not -1, then the reference object at +8 is read at +0x48 and +0x40 [read, Ghidra 2026-11-19]. Given
  memory that is not an EquipmentUser it crashes (the second survey's CaveMaster run, game B: memory matched as the
  remade stand-in's EquipmentUser by a word equal to the actor; its row 3 held a float 1.0 where the reference is, and
  the fault reads as address -1 because 0x3f80000000000000 is not a canonical address). The game's own callers take the
  EquipmentUser from [comps+0x230] (main+0x6c5400, main+0xbb0290, which ask rows 0, 3 and 4 of every Player) [read];
  coop_players.c does the same since (eq_field) and asks a row only when it reads as a link (gear_in_hand).
- Held-item placement [read, measured 2026-11-07]: main+0x45a460, a method of the item's component (x1 the holder),
  called from main+0x455108 for every holder, follows the holder's +0x1620 object. With that object's +0x2cc set, it
  asks game data (key 0x90b81999, by slot) for this game's player's item in that slot; when the player has none it
  never reads the holder's in-hand byte, so the item is not put in the hand. With +0x2f4 bit 0 set and +0x2cc clear
  on that object, it reads the holder's own byte. A null object there crashed another thread (main+0xc9ad84).
  Item placement also reads the model matrix: main+0x25cf88 and main+0x269f70.

**"The player's EquipmentUser"** [read, measured 2026-11-05]
- The global `[[[main+0x39601e8]]+0x480]` holds the EquipmentUser the game takes as the player's. A newly made
  Player actor takes this field over (it went 0, then the new Player's).
- Loading another save keeps this game's Link actor and its EquipmentUser. The load's re-dress, main+0xd97d70
  (main+0xd97dac: slots 0, 8, 7, 9, 10, 11 through main+0xc4a5f4), goes to the EquipmentUser in that global, not to
  the calling Link's. Frame chain of the re-dress: main+0xc4aba4 <- 0xd97e08 / 0xd97dfc <- 0xd97d90 <- 0x1fe4ed4
  <- ... <- 0x244d48 (a Player's update).
Source: re-notes "Second-save gear, traced", "Proxy mode, gear (stage 2)".

## 3. Creating gear

[read; calls confirmed working 2026-11-04]
- **Slot build** main+0xc4a5f4 (eq, slot) reads the slot's item from the save and creates it by name.
- **Weapons** main+0xaf100c (eq, slot, &name, 1 in hand / 2 put away, life -1, extra life -1, &attachment, 1, 0, 0,
  0, -1, 0, -1). The 7th argument (a string object) is the fused material's actor name (for a rock-fused stick:
  AsbObj_RockParts_C_S_01). It clears the slot's handle and destroys the old item first; an empty name leaves the
  slot empty. `&name` is +0 char*, +8 capacity 0x40.
- **Armour** main+0xc48ac0 / main+0xc4961c (eq, slot, &name, dye, 0, 1). The dye is the 4th argument: the save holds
  an enum mapped to 0..14, else -1 (undyed). Measured 2026-11-05: dye 10 travelled as 10; dye 3 gave a darker tunic.
  A horse's tack node calls main+0xc48ac0 too.
- **Create slots**: 0 weapon, 7 bow, 8 shield, 9 head, 10 body, 11 legs; 3 sheath, 6 quiver and 15/16 extras are made
  along with them. The table rows (section 2) are not in create-slot order.
- A Player builds its gear from the save's inventory: two Players on one save look alike. Each Player makes its own
  weapons, armour, quiver, Zonai devices, PlayerRaulHand, Obj_OneTouch_Connection and WakeBoardRope; ThrowBox,
  CarryBox, Parasail and Dm_Npc_RevivalFairy are one per game (resident helpers). Measured 2026-11-04.
- A dropped weapon is the equipped weapon's own actor (it kept its address). Measured 2026-11-05.
- The Player's sword, shield and bow are actors of their own, each with one solid body. Source: contraption-sync-v3 29.2; research
  zonai/gear-physics.
Source: re-notes "Gear", "Armor dye", "Proxy mode in a play session", "Equipment, HUD, camera".

## 4. Hits on Link

**The delivery** [read, measured 2026-11-06]
- An attacker arms an attack slot on its SensorHit component (`comps+0x428`). On contact, the victim's SensorHit
  calc (main+0x303be0) filters the hit and copies a 0x1c0-byte hit entry into its list at `[SH+0x50]`. The same
  contact also adds a 0xa8-byte entry to the attacker's second list `[SH+0x58]` with the same class byte (R17).
- Life::calcDamage, the hit update (main+0x300a30), runs on the victim's own thread and turns the entries into the
  damage component's fields. main+0x31dbc0 (x0 the damage component's receiver at +0x190, x1 the attack, x2 the hit,
  0xe8 bytes: damage, kind, attacker handle, directions, flags) merges a hit into the receiver; the hit functions
  call it up to three times per hit, once with damage and a kind.
- The hit's record on the damage component (`comps+0x2f8`): +0x1a4 kind (4 for a sword, back to 0 the next frame),
  +0x1a8 damage in quarter hearts, +0x1c0 the attacker's reference, +0x1c8 its id, +0x1d0 attack flags, +0x1d8 type,
  +0x1dc power, +0x1fc the hit place, then its direction; list links at +0x260..+0x270. The contact records wait at
  `[dc+0x1910]+0x50`, 0x1c0 bytes each.
- A sword's attack flags carry the melee bit 0x100000; an arrow's and a bomb's do not. Measured 2026-11-06.
- A hit entry given to a Link's own list at the start of its hit update is taken as a hit of its own (damage and
  knock-back by the update itself). Measured 2026-11-06: two hits of 3, life 14 -> 11 -> 8. A delivery from another
  thread raced the update and broke an object at +0x1238 (two crashes). Copying the record's words into the Link is
  not taken.
Source: proxy-plan "Enemies shared" (its hits, contact replay); enemy-system "Hits and damage"; research: enemy/gaps/R17.

**The guard classifier** [read] main+0x1a54430, called from the entry builder main+0x1a55134, stores a class in the
entry's byte +0x0b. The builder also stores the attack id pair at +0x38/+0x3c.

| Class | Meaning | Condition |
|---|---|---|
| 0 | a plain hit | none of the below |
| 1 | guarded | equipment word +0x4600 bit 11 or 13 with the geometric test passing; or a forced guard set by AI flags |
| 3 | guarded at the right moment (parry) | bit 10 or 12 (`1 | 2`) |
| 4 | avoided | attribute bit 35 clear and the defender's sensor flag or Dodge hold event (0x3e) active, and its ignore list allows it |

A guard break is no class value. Guard type names (strings at main+0x36512d8): None, GuardSuccessNoReaction,
GuardSuccessDodge, GuardSuccess, GuardSuccessRepelAttacker, GuardBreak, GuardJustSuccess. Source: research
enemy/gaps/G7 4.2, R11 1.1.

**What cancels or changes a hit on Link** [read]
- The Player damage calculator is vtable main+0x368d990. Slot 7 (main+0x1cca41c) returns at hit state 6, clears the
  hit when the invincibility gate (section 1) holds, or when the guard ints read 7. The listener (slot 9,
  main+0x1cca59c) is the Player's damage filter.
- The Player's hit filter main+0x319120 (from main+0x1cca59c) cancels a hit while EquipmentUser +0x4600 bit 17 is
  set. Measured 2026-11-06: with the bit set, hits were cancelled with no reaction at all (the Link stood as before).
- A guarded hit reaches main+0x31dbc0 with damage 0 and nothing else different: the block is decided where the hit
  is built, from the attack's contact with the shield. It is not the guard check the delivery runs (main+0x1cd380c
  from main+0x1cceaac), and flag +0xe0 bit 3 is the guard's result, not a skip. Measured 2026-11-06.
- Shield raised, as seen from outside: component `comps+0x3b8` word +0x160 bit 28; the BSA action 0x41 at
  `[comps+0x158]+0x84`; actor +0x328 bit 1. With the sword on the back and ZL held, hits still landed. Measured
  2026-11-06.
- The classifier and filter use the attacker's ActorLink, its sensor flag and a geometric test; with an attacker
  that does not resolve, the attacker is treated as absent (G7 4.3).
- Link's small, medium and huge reactions are chosen in the Player scheduler's reaction selectors (not decoded).

**Perfect guard** [read, the last link inferred]: the window is the guarding Link's own animation hold event JustGuard
(id 0x38; QueryASGetHoldEventJustGuard), on its own game's clock, and works through bits 10/12 of +0x4600 at
SensorHit calc time. Only the defender's game can decide it. The attacker learns of it from its own `[SH+0x58]`
entries (+0x0b bit 0 guarded, bit 1 just guarded), which its graphs ask through QueryIsOnHitFlagGuardJust
(main+0x2686148) and main+0x2632958; that list is rebuilt at each SensorHit calc. After a guard, an enemy's own node
sets its attack pause `[[comps+0x268]+0x3c]` to 10 + 5 x a random number below 1. Source: G7 4.4; R11; R17.

**Perfect dodge and flurry rush** [read; corrects G7 4.5]: the flurry-rush entry for Link's client is created by Link's
own Player logic (main+0x4c2bb0, call site main+0x4c3578) as an empty request, in the LimiterMgr list at
`[[main+0x395e090]+0x31a8]`. The LimiterMgr's per-frame update (main+0x684e10, store at main+0x685904) then fills the
kind word (+0x20), the attack id (+0x24), the attacker's ActorLink and the active bit, from the attacker's playing
animation and AttackParam and the geometry against Link. It runs no AI node of the attacker. The rush starts when an
entry exists with kind 4, 5, 6 or 10 (main+0x1d0a990; trigger main+0x23ba3b8). An enemy is "receiving a just avoid"
when a marked entry of anybody names it. G7 had guessed the enemy wrote the entry. Source: research enemy/gaps/R18.

**Hold event ids** [read, order inferred from the list]: the names at main+0x3713428 are the hold-event enum: 0
AtCollision, 1 ShieldAtCollision, 2 Ragdoll, 3 JstAvdRec, 5 Guard, 17 WeaponBlur, 56 JustGuard (0x38), 62 Dodge
(0x3e), 64 OverrideReaction, among others. Source: G7 4.1.

## 5. Riding

**The Rider component** `comps+0x410` [read]
- +0x20 a handle to the ridden actor (slot +0x28, id +0x30); +0x38 == 1 while riding; +0x3c seat; +0x44 type. The
  controller's state word 3 means steering a stick.
- "This Link rides horse H" is Rider +0x38 == 1 with +0x20 naming H; `Horse_IsRide` is worked out each frame from the
  Rider component by main+0x321e8c. This corrects the older "no riding flag of 1.4.3 is known" and its box test
  (C27).
- ExecutePlayerRide writes Rider +0xf8 to +0x168 (the rider's input); the horse's ExecuteHorseRiddenByPlayer reads
  them through its seat, in the same game.
Source: contraption-game-facts 34 (stick-head); horse-animal-sync-spec 4.6, 5; research: horses/H2, H3.

**Seat claim and ride end** [read]
- main+0x502e60(rider component, ridden handle, mode or type, seat) claims a seat and returns bit 0 (0 refused); the
  rider's actor is `[x0+0x18]`. Every refusal returns before any write. The player's ride on a horse passes type 1,
  seat 0 (main+0xd3c160 re-seats a saved rider at a load). A stick ride starts from an event node (main+0x22ec6fc) or a
  Player selector candidate (main+0x590220); both pass mode 0.
- Every seat a Link takes is claimed there: 23 calling functions (tools/coop/callers.py), four of them the Player's contact candidates main+0x58fe90,
  0x58fff0, 0x590220 and 0x590380, for the RidableTypes 13 TelescopeBase, 10 Sled, 5 ControlStick and 9 Dragon. Type 1
  binds the rider to the seat's bone, 2 is a stick's, 3 a towed ride's (it needs the link at Rider +0x178 and writes no
  bind). WagonSeat is the seat of 22 wagons, rafts and trains (AsbObj, DgnObj). **read**
- The Player's get-off main+0x2787008: while main+0x592264 says riding, and the mount is no ControlStick, RaumiGolem or
  Dragon, it calls main+0xc448c8(rider, 1, 1) and enters its next state; not riding, it goes straight to that state. **read**
- main+0x592264 means "already riding" and cannot name a stick (corrects contraption-game-facts 49.6, which had it refuse a
  mount: C11).
- A ride ends with main+0xc448c8(rider, 1, 1), as the Player's own controls do (an enemy rider is put off with
  (rider, 0, &0)).
- A seat is emptied by the rider's end of ride, by the rider's teardown, or by the ridden actor's own per-frame check
  when the occupant is dead or gone.
- The code that puts a rider on the saddle each frame was not found [open].
Source: contraption-game-facts 35 (seat-rider), 49.6, 50.6; horse-animal-sync-spec 5, 6.

**A steering stick's rider** [read]: a stick's rider is the occupant of the one seat of its Ridable component; the
seat is filled only by the rider's own ride start. Its rider sources are component 129 (`comps+0x408`: count +0x20,
pointer array +0x28); main+0x42cbdc reads a source with state +0x18 == 2, +0x74 <= 0 and a live handle as the rider
(`[[src+8]+0x40]`). The stick's "engaged" input is its own on/off latch, whose condition is the seat test; it is true
only in the game where the seat is really occupied. The Link takes the stick with its A button inside its own state
machine, not by a call. Source: contraption-game-facts 34 (stick-head), 35 (seat-rider); contraption-sync.md "Phase 4, second
step"; re-notes "Autobuild copies" (earlier research).

**What carries a Link on a moving body** [read, measured]
- The Link is a character controller. CharacterUpdateAttachGround (main+0x1f554f8) casts a ray 4 m down from 1 m above
  the Link; on a hit it adds the hit body's point velocity (main+0x29a9398, v + w x (p - com)) to the character's
  move, replacing last frame's surface velocity, and stays armed 5 s. The ray's call returns to main+0x1f556c4.
  Whether it reads the pending or the stepped velocity: open. Source: research zonai/physics s3.
- So a body moved only by teleport has no velocity and leaves the Link behind. Measured 2026-11-08/09: a plank driven
  by linear velocity each tick carried the Link within 0.01-0.1 m at 3 m/s; teleported each tick it left the Link 12 m
  behind in 4 s. The plank was dynamic in both rows (the old table called some rows "keyframed": C13). An earlier run
  (2026-11-05) that saw no carry on a moving copy is corrected by this one.
- What the Link stands on is in no field of its actor (none in its first 0x4000 bytes). It can be read each frame
  from the controller's contact list, or at the ground ray's call.
- Standing on a contraption is decided by the group floor-contact test main+0x1c04dd8 (dispatcher main+0x1beaa9c),
  which skips contacts inside the group.
- Seats are a separate mechanism (`game::ride::RidingRigidBodyParam`, `RidableSeatParam`): a rider is attached by a
  constraint with its own breakable flag. `MovingPlatformConstraint` exists as a name; its factory returns 0.
Source: contraption-sync.md "Phase 0 results" 1; re-notes "Riding a co-op player's object"; contraption-sync-v3 45.1; research
zonai/sync-v3/p6/controller.

**Weight and push** [read]
- The game sends no force for a Link standing on or walking into something. The Link's main matter body is dynamic,
  10 kg, ContactMassScale 0.1, moved by velocity (PlayerApplyRigidBody main+0x29901c8 -> main+0x298ffd0 ->
  main+0x567750), plus a 90 kg WeightBody and sweepers.
- The contact-mass scale (main+0x2282b8) applies per contact only between two dynamic bodies and, for a Link, only
  when it pushes (a side contact with commanded momentum along the normal: 1 kg), never when it stands: standing,
  the load on a part of mass m_p is 10 m_p / (10 + m_p). The "is pushing" test reads the controller's commanded
  speed. A static or keyframed body gets no scaling and is an immovable obstacle.
- The one impulse the controller applies by code, CharacterUpdatePushObject (main+0x1f591b8: ApplyLinearImpulse
  main+0x29ae114, or an angular velocity), does not go through the collision pair filter. It was not shown to run
  for the player.
- An actor without a controller record that is made dynamic risks a null read in the foot-band test main+0x2a86318.
Source: contraption-game-facts 41 (weight-push); contraption-sync-v3 45.1; research: zonai/sync-v3/p6/mass.

## 6. The player as enemies see it

- **Emitters** [read]: every actor with a PerceptionEmitterParam makes a unit sensor sphere on layer
  PerceptionEmitter in its physics controller set (main+0x943620). The parameter reader main+0x1abe6e0 names
  SubLayerSensor, IsResidentEmitter, NoiseAndTerrorOnlyEmitter and NoEmitUntilConditionsMet (param +0x78..+0x81).
  The Player: resident, PerceptionPlayer. SageCommon: resident, PerceptionSage. EnemyCommon (enemies and horses): not
  resident, PerceptionEnemy. Resident are the Player, the Sages and their puppets and Dm_ versions, and two Gerudo
  dungeon zombies.
- **Resident emitters are not sensed**: an enemy takes them only from the manager's resident list, and only while its
  receiver flag bit 3 (u16 +0x34) is set, which the force-battle graph does. A Bokoblin's receiver has DefaultFilter
  PerceptionFilterEnemy, IsReceiveFromSensorWorld true, IsReceiveResidentEmitter false. So a second actor with the
  Player's resident emitter is never noticed (measured 2026-11-05 to 11-07).
- **Affiliation**: GameActorInfo (RSDB) holds DefaultAffiliation for 1356 actors (the Player's "Player"). Enemies
  keep targets by affiliation (TargetAffiliations: Player, Sage, PlayerCreated, ...).
- Measured 2026-11-07: an actor from the Player's pack with a non-resident emitter and DefaultAffiliation Player was
  noticed by a Bokoblin (awareness c882 for about 3 s), which then fought the real Link 30 m away. Why it went for
  the Link is open (candidates in enemies.md, targets).
- **The manager's player field** [read; doubtful]: the perception manager `[main+0x3a6ea80]` +0x58 (the same field as
  `[main+0x3ad9830]+0x250`) holds this game's Link's data, and main+0x45b930 (the receiver update) reads it. The
  enemy reading calls "manager +0x58 = the resident player" doubtful; in runs that field was read about once per
  run. Three more globals hold this Link's perception data and no second Player's: `[main+0x3a4e6a8]+0x98`,
  `[main+0x3a4e6e0]+0x370`, `[main+0x3a83a30]+0x3b0`. Perception ids are allocation serials: this Link had id 4,
  second Players 0x2b and 0x29 (measured 2026-11-04).
- main+0x72b4e8 takes a scale factor from the registry `[main+0x3a75a40]` (key 0x5d5d398d); it is not "the player".
- **Not targeting**: 1.4.3 main+0x1d1fc70 is TotK Online's 1.2.1 "PlayerPuppet is a player" hook (main+0x1736dec,
  the same code). Its one caller main+0x1d1f9e8 is in the bow function that loads "IsAdditionalArrowBow": a bow check.
  main+0x1a30670 (actor system, out link, &name) finds the one actor of a name ("Player") and is not called in a fight.
Source: re-notes "Enemy targets: not found", "The stand-in and enemies' perception"; proxy-plan "Enemies and the
stand-in"; enemy-system "Perception and sight", "Targets", "Single-player assumptions". C1 and C2 (the perception
component and the "awareness words") are settled in enemies.md.

## 7. An actor made from the Player's pack (the stand-in)

What the game does with an actor whose pack is the Player's with the Player, brain, camera, riding and life
components left out (the co-op stand-in). These are game behaviours, measured 2026-11-07 unless marked.
- **Actor tables**: a new row added to the RSDB actor tables crashed the load; ActorInfo and GameActorInfo are paired
  by row position, so a row must be renamed in place [measured].
- **No Rider, no Player component**: it cannot ride or take a stick; the ride start reads the Rider component without
  a check [read]. It has most likely no character-controller record (a hook on the controller update saw one
  controller in a whole run) [inferred].
- **Animation**: clips played straight on its animation player (play call main+0x1b569fc, engine.md) never pass
  through graph nodes, so graph events (WeaponBlur) are missing. Each slot's body mask is a layer object of the
  animation graph G (`[G+0x1a8]` whole body, `[G+0x1f0]`, `[G+0x2c8]` upper body); the flags the stand-in's own graph
  sets in those masks differ from a Link's, and with its own flags it stood in a T pose in a sword fight.
- **Sword trail**: the Player's SwordBlur component (`comps+0x4a8`, vtable main+0x367e028; update main+0x275954 every
  frame) looks through the animation graph (`[[[comps+0x40]+0x18]+0x18]`, the layers' nodes) for an active ASB event
  of kind 17 (WeaponBlur, the hand as a game::WeaponBlurType) and while one is on emits the weapon's "Blur_Default"
  effect on the weapon in that hand. Handle at +0xc8 (an effect pool index and serial, meaningless in another game),
  event at +0xe0, +0x2a is 1 while the effect lives (about 0.17 s a swing). [read, measured]
- **Held items** follow the shared +0x1620 object (section 2); a stand-in's held sword stays on its back unless that
  object reads the holder's own byte.
- **Motion type**: TotK Online asks requestChangeMotionType (1.4.3 main+0xae4300) for type 0 on its main body every
  tick; what that changes was not checked.
- **Bodies**: a Player's bodies sit in several places of its physics object (engine.md, physics bodies); the stand-in
  has the Player's bodies by data, including a second body the main-body path misses.
- **Lightning**: with the chemical parameter IsEquipmentAvoidLightningTarget true (the Lynels', Ganondorf's and the
  Sage golem's have it), a storm builds no static on what the actor holds and no strike is drawn to it [read]. Its
  chemical component has no elements and its update does not run, so it cannot burn by its own chemistry [measured,
  element-sync-spec 5.7].
Source: proxy-plan "the stand-in as TotK Online's", "The stand-in's sword trail"; element-sync-spec 5.6, 5.7;
contraption-game-facts 35 (seat-rider); contraption-sync-v3 45.1; research: zonai/sync-v3/p6/pose, controller, zonai/player-physics.

## 8. Link's things

**Arrows** [measured 2026-11-05]
- A bow's arrow is an actor (NormalArrow; other types have "Arrow" in the name). The first is made at the bow on the
  ZR press, 1.1-1.4 m from Link; it flies on release (21 m in 0.12 s) and sticks; the next is put on the bow 46 ticks
  after the release.
- Each game also makes two arrows 0.45 m from every Link at load (the quiver, by the look).
- A fused arrow's material is an actor of its own: a Bomb Flower made a BombFruit 1.0 m from the arrow, which moved
  with it and blew up when the arrow hit.
- An arrow made on its own, not by a bow, sleeps: actor state (+0x24) 6 where a nocked arrow is at 4, its model's
  +0x244 at 6 (5), and +0x28 bit 0 set. Running its calc, asking state 4 through vtable +0xf8, or setting +0x28 did not
  wake it. The game stopped calling a frozen arrow's calc after two frames. What a bow does to keep its arrow awake is
  open. (The state machine itself: engine.md, C26.)
- **Trail** [read]: a shot arrow emits its trail once as its flight starts. The flight update main+0x1d23a4c (slot 24
  of the flight state, vtable main+0x3693970, the arrow at its +0x18) calls main+0x1d24498, which emits
  "ArrowTail" (or "LongThrow_ArrowTail") through main+0x4f4e40 (x0 the link user `[comps+0x68]`, x1 &name, x2 2,
  two handles out by x8), keeping the handles at +0x1b0 and a flag at +0x1ed. main+0x1d24498 [read 2026-12-18]: returns
  at once when +0x1ed is set or the arrow's XLink user (main+0x2af5338: `[[+0x18]+0x228]+0x68`) is null; resolves the
  actor link at `[[+0x50]+0x130]` (an empty link at main+0x3a51738 when none); with an actor there whose attachment
  component (comps+0x120) is missing or has state +0x420 other than 4 it returns without an emit and without the flag; state 4 and
  +0x438 or +0x440 set: no emit, flag set; state 4 and bit 10 or 22 of +0x2b4 or bit 11 of +0x2b8: "LongThrow_ArrowTail"
  at +0x1b0 and, unless +0x19c bit 0, "LongThrow_SonicWave" at +0x1c0; otherwise "ArrowTail" at +0x1b0. main+0x4f4e40
  emits by name on the user's ELink (+0x70, handle +0) and SLink (+0x78, handle +8) for kind 2. An emit made for an arrow that was never
  shot lives in the effect pool but draws nothing; its pool entry differs from a shot arrow's only in two flag words
  (+0x8 0x2 against 0x402, +0x34 0x3 against 0xf). What sets those bits is open. Effect pool handles are checked
  against group bases `[main+0x395f388]`, sizes `[main+0x395f390]` and a serial at +0x20.
- **The bullet part's states** [read 2026-12-18, lifted code; Ghidra has no function at these addresses]: an arrow's
  bullet part (a 0x348-byte object, vtable main+0x367cb60, made by main+0xdd3114; its init main+0xb322fc) makes six
  state objects at init, ids 0 to 5, kept at owner+0x38+8*id (id 0 made inline, ids 1-5 by the factory main+0xe310e4,
  x0 the owner, x1 the heap, w2 the id, through a delegate). Each state has the owner at +0x50 and the arrow (owner
  +0x18) at +0x18. With owner+0xd8 equal to 1 (an arrow's), id 2 is the flight (0x1f8 bytes, vtable main+0x3693970;
  its constructor sets the handles at +0x1b0..+0x1cf to none, group 0xff and 0xffff, and +0x1ed to 0) and id 3 a
  0x98-byte state (vtable main+0x3694268, what it does not read). The flight's slot 23 (main+0x1d21fbc, its enter by
  the look) clears +0x1ed. The pointer at `[[arrow+0x228]+0x3d8]+0x340` is the current state [inferred: the
  2026-11-08 scan found the flight there on a shot arrow; the play of 2026-12-18 found state 3 there on every placed
  copy]. So the flight object of any arrow is `[[cur+0x50]+0x48]`, there from its init whether it flies or not.
- Copied arrows' trails (2026-11-25): the mirror's arrow copies are placed, never shot, so they have no trail.
  Carrying one needs either what sets the two flag words above or the flight start replayed on the copy. Built
  (coop_objects.c arrow_trail, 2026-11-25; until 2026-12-18 it read the flight object without the deref above and so
  never found one: no trail line in the tester's play of 2026-12-17; then it took the current state for the flight,
  which on a copy is state 3: "flies but has no flight object" on every copy in the play of 2026-12-18; now it takes
  state 2 from the current state's owner): the flight start main+0x1d24498 is run on the copy's flight object
  at its owner's arrow's release, with the copy's actor at its drawn place while it flies (it is kept 300 m under it
  otherwise). That the flag words are its being out of view is a guess [open].
- The bow function family near main+0x1d1f960, 0x1d1f9e4, 0x1d1fa54 and 0x1d1ffd0 is where TotK Online puts its
  crash guards [read].
Source: re-notes "Arrows", "Arrow copies are not drawn"; proxy-plan "arrow trails".

**The Master Sword's beam** [measured 2026-11-06]: PlayerBeam, a pooled actor, awake while it flies; scale 0.3 (actor
+0x2e4); 50 m/s along its first direction. What makes its burst on a hit was not found. Source: proxy-plan "The
Master Sword's beam".

**The Earthwake shockwave** [read 2026-11-18]: PlayerAttackGrave, one pooled per Link (the Player's ShooterParam:
MaxActors 1, OnInitialization; shooter key 0xd111dbe1 = murmur3 of the name). The Player's AI node
ExecutePlayerSpecialAttack (update main+0x24111ec; scheduler branch SpecialAttack, BSA action verb 148) shoots it at the
start of the charge through main+0x1d06720: Shooter [comps+0x448], prepare main+0x1bf8df4, shoot main+0x1bfbb28 at
the target from [comps+0x128] (main+0x1b26edc, which does not check for null), else main+0x1bf8f74 at the Link's
position 1 m ahead. Node state +0x88: 0 idle, 1 charging, 2 burst sent, 3 end. When the charge ends it queues
0x7691000b ("shoot spike") to the grave by its id (+0x380) through main+0x1959574 (main+0x2b76c34). When the node
leaves it queues 0x7691000c ("cancel spike"): after every burst, about 0.5 s later, and alone on an early leave [log
2026-11-18, Probe C: 5 bursts in one game, 2 in the other, each followed by 0xc]. The channel is the casting Link's
+0x378 and word 0 the grave's id [log, same]. The payload (x2) is a 0x58-byte body main+0x1959574 allocates and
main+0x1959664 fills (vtable main+0x3633e18; a 3x4 block of floats, or NaN, and two floats, from the node's data); the
grave's listener main+0x2705268 reads only the header's id [read 2026-11-18], so a send with no payload does. The grave's AI (AI/PlayerAttackGrave.root) runs in shootable state 2
or 3 and bursts only on 0x7691000b (listeners main+0x2705268, main+0x27050e0, which compare the id alone); a copy made
by name starts in state 3 (enemies R6b) but never gets that message, so it glows and moves without bursting. Its
attack strength comes from QueryGetShootableParentChargeRatio (calc main+0x266415c): the u32 at
[parent's EquipmentUser]+0x4614 (switch: 1, 2, 3; other values 1). Source: research players/P1 sections 4 and 5.
A PlayerPuppet stand-in has the Player's Shooter and grave row (max 1) but nothing at [comps+0x128] (most likely
AttentionReceiver, left out of the puppet pack: the name is a guess from the slot order, research P1 5.1), and an EquipmentUser at [comps+0x230] [log 2026-11-18, Probe A]. In the shooter's grave
row (0x38 bytes, key at +0), [row+0x10] holds the pool entries, 0xf8 bytes each, with the actor link at entry+0x20
(main+0x1bfd18c, main+0x1d06720); the handle main+0x1d06720 fills is 0x18 bytes: +8 the holder, +0x10 the id (-1
empty), +0x14 a byte that must be set; the actor is [holder+0x40] while [holder+0x48] is that id (main+0x1b2f20)
[read 2026-11-18].
The node reads the Player component [comps+0x3a8] (main+0x0bd3698); its +0xb68 is the AS command index, whose name
is [[G+0x20] + index * 0x48]+0x10 with G = [[[comps+0x40]+0x18]+0x18] and the count at [G+0x18]. main+0x1bccd80 and
main+0x1cfcc50 only test that name ("DotonCharge" before the shot, "DotonSpike" before the end); the node plays no
effect itself (main+0x1cfcab0 after the shot posts a request at the Link's place to a manager, main+0x18b290c, not
read further) [read 2026-11-18]. The Player's AS has the commands DotonCharge, DotonHoming and DotonSpike; ELink and
SLink have keys DotonCharge and DotonHoming, none DotonSpike [read 2026-11-18, the AS and xlink files' names]. The
charge ratio EquipmentUser +0x4614 is written every update by main+0x4c2bb0 from [x19+0x1150] as 0, 1 or 2 (x19 an
object whose +0x18 is the Link; what +0x1150 counts is not read) [read 2026-11-18]; it read 0 at all eight bursts of
the third camp play.

**The AS's XLink bridge** [read 2026-11-18] is the component at [comps+0x298]. Its +0x70 is the actor, +0x80 the XLink
holder (+0x70 effect user, +0x78 sound user), +0x2a an s8 first action slot, +0x2b the count, +0x34 and +0x38 the
effect and sound slot masks, and +0x48 the names last set, per slot. Its update is main+0x253cb0 (the bridge, G, flag);
the node OneShotXLinkRequestChangeAction (run main+0x25aae54) calls it with G = main+0x2af5268(actor).
- For the n-th running AS command it sets XLink action slot n + [+0x2a] to the command's name, when that changed.
- The call is main+0x2546ac(user + 0xb0, name, frame, slot) on each user whose mask has the slot. main+0x2546ac picks
  the user instance's slot, and main+0x288df0 finds the action by name, ends the current one and starts the new one's
  triggers. A name the slot lacks ends the current one.
- So the Earthwake's glow and field are actions, not keys: an emit by key (main+0xa98cf8) found neither DotonCharge
  nor DotonHoming [measured 2026-11-18, the step 4a run].
- [comps+0x3a8]+0xb68 read 0 at every Earthwake while the command's name changed, so it is the place in the running
  list [measured 2026-11-18].
- A 2 s hold of Y with the weapon put away gives no Doton command at all; with it drawn (an R press and release 3 s
  before, as the step 4a scripts have it) the same hold goes DotonCharge, DotonHoming, the burst, DotonSpike. A short
  Y tap with the weapon drawn starts DotonCharge and ends it at once [measured 2026-11-19, PLAN step 6.1's second
  west run against the step 4a runs]. Which state the charge needs (drawn, or the R press's own) is not read.

**The shockwave** [read 2026-11-20; the landing cause likely]: PlayerShockWave (a Shootable, DamageType Shockwave,
targets Enemy, EnemyZonau, Predator, EnemyLikeLike, EnemyAssassin; ShooterParam row MaxActors 1, row key 0x2d026e3b,
the murmur3 of its name as the grave's 0xd111dbe1 is) is shot by the Player's EquipmentUser, whose param names it
(ShockWaveActorName). main+0x1b7a384(s0 scale, s1 damage rate, x0 EquipmentUser, x1 position, w2 attack type, x3
slot, w4 row key, x5 flag) stores the key at eq+0x3ef4 and calls main+0x1b798f0, which builds the request and calls
the Shooter's main+0x1bfbaa4 from main+0x1b7a244; main+0x1b790e0 calls main+0x1b798f0 too. Callers of main+0x1b7a384:
the AS node ExecuteEquipmentUserWeaponHitGroundShockwave (params ActorName, TargetScale, EquipmentSlot, DamageRate,
AttackType, IsShootWaveOnRay; main+0x22d6f34) and main+0x23edb64. main+0x1b798f0 reads the weapon's `[comps+0x508]`
and `[eq+0x1620]` without a null check. In the eleventh survey the waves came as a Link landed after a put mid-swing.
Source: coop_standin_fx.c, "The shockwave".

**The paraglider** [measured 2026-11-14]: the Parasail actor is made when the paraglider is first opened, then kept
and used again; it is never new a second time. Source: contraption-sync-v4-spec 24, note 5.

**Shield surf** [measured 2026-11-05]: the surfing Link's shield is out of hand, under its feet (about -0.15, 0.15, 0
in the Link's frame), and back on its back after.

**Ultrahand's beam** [read 2026-12-18, Ghidra, unless marked]
- The draw main+0x916860 (x0 a Player's Ultrahand part, x1 `{float dt, +8 the Link}`) runs once a frame for each
  Link that has a part; a PlayerPuppet stand-in has none. It first gives every used segment of the global pool at
  `[[main+0x395f6f8]]` back (+0x1f0 count, +0x1f4 capacity, +0x1f8 the used list of pointers, +0x200 the free list).
  Two Players running it at once broke the free list (a read of -1 in main+0x19164e0, 2026-11-05) [inferred cause];
  coop_spawn.c beam_hook runs one at a time.
- In part states 3 (the hand flies; the end is part +0x298) and 5 (holding; the end is the held actor's grab point:
  main+0x1b0ede0 on `[[held+0x228]+0x480]`, which is its body's matrix (main+0x1c092b4: +0x98..+0xc0) moved by a local
  offset) it draws; in any other state it ends its effects and returns. The hand is the Link's model matrix at the part's
  +0xd0a0 (model) and +0xd0a2 (bone index), less its x axis times a constant (DAT main+0x2d02618); with no bone, the
  Link's own matrix.
- **The pool is not the beam.** The draw pushes three segments (main+0x19164e0, 0x18 bytes: two points) along a
  quadratic curve from the hand through `hand*0.75 + end*0.25 + 1.5*clamp(VX,-1,1)*side` to the end, ray-casts each, and
  writes the nearest hit to `[[[main+0x395dc78]]+0x128]+0xae8` (+0x8c..+0xb8, flag bits 3 and 4 at +0xc). Who reads
  the pool's segments: not found.
- **The beam is three effects**, made by index through main+0x21d4b88(w1 the index; it fills the handle pair through x8) on one actor per game,
  the link at `[[main+0x3a4f4c0]+0x9dc0]` (the global the slot main+0x395f398 points at; its +0x9da8 links the map
  markers' effect actor), through its XLink holder comps+0x68 with effect and sound (main+0x6d24a4 mode 2). Names by
  index: the table at main+0x373a150 (0 UltraHand_Launch ... 9 UltraHand_PlayerConnection, 17
  UltraHand_PlayerConnectionTop, 18 UltraHand_FollowDust, 19 UltraHand_Failure).
  - 9, handle at part +0xcf20: the cord, placed by matrix (main+0x28e33e8, 3x4 rows): columns the side axis
    `normalize(-d.z, 0, d.x)`, the hand-to-end direction d times the length, their cross product; at the hand.
  - 17, part +0xcf30, state 5 only: at the end (main+0x6d2354, a place).
  - 18, part +0xcf60, 20 handles of 0x10: one a metre along the curve (floor(length), at most 20), each at the curve's
    point i/length, z axis the curve's direction there, x `normalize(z.z, 0, -z.x)`; the rest ended.
- Seven named floats on that actor's users, set every frame of a draw through main+0x21d4ed4 -> main+0x6e3efc (names
  by main+0x6e3fd4 from `[holder+0x60]`, values at `[[holder+0x70]+0x98]` and `[[holder+0x78]+0x98]`, one per name):
  the cord's length, its bend VX, VY, VZ (in the cord's frame: the part's smoothed hold offset, +0xa8..+0xb0, rate
  +0xb4), a near-the-limit rate (from the camera's limits, `[[main+0x395f700]+0x5118]+0x150`), and the cord's
  transparency and draw rates (part +0x290, +0x294, toward a target the pool manager's +0x270 bit 0 and +0x274 set).
  The names are Japanese strings in main (0x2cc1d4b, 0x2bfb435, 0x2ca160c, 0x2c675f3, 0x2cb1cc7, 0x2c6f6da, 0x2c57460).
  So two cords made on that actor share these floats.
- Carried (coop_standin_beam.c, 2026-12-18, built, not run): the owner reads the hand and end from the pool's first
  and last points after its draw, in its Link's frame, with the seven floats; the other games make the three effects at
  the stand-in with handles of their own, by the steps above.
- **The held object's green glow** [open]: what turns it on is still not found; none of the object's words measured
  turns it on. Ruled out or read so far
  [read 2026-12-18, Ghidra and the lifted C, unless marked]:
  - **The UltraHandVoxel renderer draws glue, not the held object** [inferred]. It is made by main+0xb75d08 (vtable
    main+0x36ba240) and set up by main+0xb907b0, and kept at `[[[main+0x395dc78]]+0x128]+0xb08` (the same graphics
    object whose +0xae8 the beam's ray-cast writes); it holds a mutex at +0x728. Its entry adder main+0x1eee604 has one
    caller, main+0x190e044, and its model adder main+0x1eee4a8 is reached only through main+0x1b880e0 <- main+0x1b0ad24,
    whose two calls are both in main+0x190e044. main+0x190e044 works on a pair of physics bodies (its +0x48 and +0x4c)
    and the actors on them, under the renderer's mutex: a bond between two parts [inferred from what it reads]. Not read:
    the renderer's other methods main+0x1eedc48 .. main+0x1eeedec (main+0x1eee9b0 among them, called from
    main+0x28557a0 and main+0xdac28), so another feeder is not ruled out.
  - **The connection-effect actors** on the Ultrahand manager `[[main+0x395f6f8]]` (the beam pool's owner) are glue
    too [inferred from their names]: +0x98 count, +0xa0 slots of 0x5f0, each making an actor
    UltraHand_Connection_Effect2 (main+0x994048) whose EffectInfo component's +8 is set to the slot; +0x20/+0x28 slots
    of 0xa70 make CombinedActorIntegrator actors (main+0x993d10). Both are made ahead by main+0x993c1c.
  - **The grab handshake: no visual call in the functions read.** The part's update main+0x915dfc, on the hand
    reaching its target (state 3 to 4), sends 0x20510003 to the target (main+0x1d55494, the target from part +0xd8) and
    emits effects 1 (UltraHand_Hit, placed at the hit) and 8 (UltraHand_Grab, handle part +0xcf50). Effect 8 is placed
    nowhere read; it lives through states 4 and 5 and is ended by the part's reset main+0xb9b3a4 (which also sends the
    release 0x20510005 and ends the cord's handles) or when the state falls below 3. The target's SPR handler
    main+0x1c0bf20 answers 0x20510003 with the accept main+0x1c0b83c and 0x20510004; the part's handler main+0x1d5d0d4
    on 0x20510004 links part +0xf8 and sets state 5. The accept sends itself 0x20510021, which main+0x1c067bc handles
    with main+0x4bf998 (sets SPR +0x150 bit 8, on this actor and on one it finds through comps+0x208) and
    main+0x2b8464 (comps+0xb0 +0x90 = (x & ~6) | 4); 0x20510022 sets SPR +0x20 bit 2. The release main+0x1c0b8a8
    (0x20510005, 0x20510011) clears SPR +0x20 bit 16, calls main+0x4bf998 again and clears request 3 on comps+0xb0
    (main+0x2b244fc). comps+0xb0 holds a request word at +0x90 (bit n+3 for request n, set by main+0x4e6a4c, 35
    callers); request 3 is the one thing besides SPR bit 16 and the holder link that the accept sets and the release
    clears. Not read: what the comps+0xb0 component is and what reads request 3, and who reads SPR +0x20 bit 16.
  - **Component 80 (comps+0x280)** holds model draw parameters [inferred]: main+0x9e72d0 writes its +0x64 and +0x68
    (floats, 1.0 by default) and the flag words +0xac (dirty bits) and +0xb4. Whether the glow is one of its fields
    was not found: main+0x1b2220c (the Fuse attachment's, by its +0x320 and +0x428 [inferred]) and main+0x2e27b0 set
    +0xb4 bit 16; who reads it was not followed.
  - **Not the object's flag words, not UltraHand_Grab** [measured 2026-12-18, tools/coop/glow_test.ps1 with
    runtime/coop_glow_test.c, the bench's fan scene; build/glow-test, its pictures every 0.5 s]. The fan's words in the
    holder's game (flag words checked every co-op tick): at rest SPR +0x20 0x2, +0x150 0x80, comps+0xb0 +0x90 0x8000;
    while the hand aims at it (from 22.8 s) SPR +0x20 0x4002 / 0xc002 and +0x90 0x8002 / 0x8004, alternating within
    each frame; from the grab (24.2 s) SPR +0x20 0x30002 (0x34002 for one frame), +0x150 0x86 (0x186 in the frame
    the accept runs: main+0x4bf998's bit 8, gone the next), +0x90 0x8044 (request 3 and state 2); back to 0x2 / 0x80
    after the release at 38 s. The copy in the other game keeps 0x2 / 0x80 / 0x8000 throughout.
    - With SPR +0x20 bits 16 and 17 set on the copy by hand (from 27 s on the other game's clock, which ran about
      5.6 s behind the holder's: the hold there was 18.6 to 32.5 s), the other game itself set +0x150 to 0x86 and
      began alternating +0x90 0x8002 / 0x8004; with request 3 set too (from 31 s) the copy had the holder's three
      words exactly. In its pictures from 27.5 to 32.5 s the copy is in view, carried in the air with the beam's dust,
      and has no glow [seen].
    - In the holder's game the two fans not held glow orange (the targets to attach to) with plain words 0x2 / 0x80,
      and the held fan glows green from the aim on [seen]. So the colour is not kept on the object.
    - The part's effect 8 UltraHand_Grab (part +0xcf50) ended every frame from 32 s (main+0x6e34e8, handle pair, -1;
      logged ended five times, then not alive): the fan glowed green on to the release [seen]. The fan also glows
      green from the aim on, before the grab makes that effect, and the unheld fans glow orange with none. Not the
      glow.
  - **Component 80 (comps+0x280) +0xa0 marks the aim and the hold; set alone on the copy it draws nothing** [measured
    2026-12-18, second run, build/glow-test-2; its block of 0x120 bytes for every fan four times a second]. In the
    holder's game the fan's +0xa0 is 0x10049 at rest, 0x10059 from the aim (bit 4, when the green starts), 0x10079 in
    the grab's frame and 0x10069 while held (bit 5), 0x10049 again at the release; the two fans lit orange keep
    0x10049, and no other word of the block differs between the three fans. The copy in the other game keeps 0x10049.
    Set there by hand (0x20 from 1.5 s into the hold, 0x10 too from 4.5 s, with the SPR bits and request 3 from 10.5
    s), the words stayed as set and the copy, in view while carried, showed no glow in any picture [seen]. The code
    that sets these bits was not found in the lifted C by its store (an OR of 0x10 or 0x20 stored at +0xa0, plain or
    exclusive, nor a clear of 0x10 or 0x30): it may write the word whole. Not tried: setting component 80's dirty
    bits (+0xac, which main+0x9e72d0 sets with each field it changes) with it, so the game may not have applied the
    poke.
  - **The outline is the local player's Ultrahand mode** [seen, second run, the holder's pictures]: with Ultrahand
    out and nothing aimed at (21.5 s) all three fans glow orange; the one aimed at turns green (23.5 s) and stays
    green while held; with Ultrahand put away after the release (39 s) none glows. In the other game, whose Link has
    no ability out, nothing is outlined at all.
  - **What is left** [inferred]: a renderer that outlines every object Ultrahand can take while this game's Link has
    it out, the focused one (aimed at or held) green, the rest orange; nothing measured on the object (SPR,
    comps+0xb0, component 80) differs for the orange fans. A per-ability focus link (main+0x1d55414 keeps the
    focused actor at +0xb8 of its holder and plays UltraHand_FocusOn / FocusOff through main+0x2057384; called from
    main+0x2416138) may be what picks the green one. Showing the other player's held object green would then mean
    outlining one object in a game whose Link has no Ultrahand out, which the mode may not allow.
    Next step [proposed]: a frame dump (TOTK_DUMP) of the holder's game at a held frame and at one before the aim,
    to find the pass that draws the outline and from it the list it reads. A parameter table of outline, focus-outline and
    scrolling-highlight colours ("OutlineColor", "FocusOutlineColor", "ScrollHighlightColor", "FinalModelColor"; its
    reader main+0x1ebbcec, vtable near main+0x36b4cc0) is a candidate; which renderer owns it is not read (the name
    string "game__gfx__GuideRendererParam" at main+0x2c80f0e is referenced from main+0x1eb2cd0, near that reader
    but in no function Ghidra knows; "GuideRendererParam" at main+0x2ccb522 from main+0xe63dc4). The model passes
    "Model(Outline/Opa+AlphaMask)" (main+0x2c84dd5, referenced in main+0x2853510) are the other lead.
Source: Ghidra, main+0x916860 and the functions named; re-notes "Zonai devices: what turns one on".

**Abilities** [read, likely]: the ability end call main+0x205719c takes ids 1 UltraHand, 2 OneTouchBond (Fuse), 3
CeilingClipper (Ascend), 4 ReverseRecorder (Recall), 5 AutoBuilderMaker. What Recall, Fuse and Ascend do to
contraption parts is not read. Source: research zonai/sync-v3/review3/facts.md E4.

**Wind on cloth** [measured 2026-11-05]: after a fan's wind, a Link's hair and clothes can keep flapping. The flapping
is not in the 127 body bones, and no object of the Havok cloth wind class TthclSimpleWindAction (vtable
main+0x35c4888; base wind +0x20, gust +0x40 made by main+0x150dcb4) exists in the scene. What sets the cloth's wind
is open. Source: re-notes "Proxy hair and clothes stay blown after a fan".

## 9. Fuse

[read, Ghidra and the code of 1.4.3, 2026-11-29, unless marked]
- **The press** is the node ExecutePlayerOneTouchBond (vtable main+0x3797590, update main+0x23f7e1c, enter main+0x23f7cb0, leave
  main+0x23f8260). It has no functions in Ghidra. Its button test main+0x23f837c takes interaction 0x34 of the Link's
  interactor [comps+0x128] with a target, writes the slot asked for into the equipment user (+0x3ee4: 0 weapon, 4
  shield, 8 none; setter main+0x1b73668) and runs that interaction on the target (main+0x1b27264). Its answers
  in the Player's work (main+0xbd3698), +0x11a0 (weapon) and +0x1198 (shield), are written at main+0x4b3c74..0x4b3c98: 2
  with no item in the slot; 0 when main+0x1d0b550 (the shield's main+0x1d0b5d0) says it can: an item, no attachment on it
  (main+0x4da0b8), one that takes them (main+0x1b757fc), and the pouch's main+0x20aed20; else 1.
- **The source's attachment component** is comp 36, C = [comps+0x120], on everything that can be fused. State C+0x420:
  - 0 loose; 1 an effect step (not read);
  - 2 asked for: main+0x1b240fc, which also sets C+0x320, the link of who asks (a Player);
  - 3 being attached: main+0x1b22a7c, which sets C+0x2f0, the link of the item (from C+0x41c or the asker's +0x3ee4);
  - 4 attached: main+0x4fd1bc, the next update unless the item or the asker is gone;
  - 5 killed while attached; 6 let go of and growing back to its size.
  - A source taken into someone's hands while in 2 or 3 is let go of (main+0x1b22a04, main+0xb299bc).
  - Nothing in the steps waits for the source's place or body: moving it does not stop a Fuse.
- **The component's update** is main+0x473ac0, from the source's own calc, so a source whose calc does not run stays in 2.
- **Replacement.** When its attachment parameters name one (main+0x1b22e18, not empty), the same update also kills the
  source, death kind 7 (PickedUp), and the named actor is what is fused. Else the source itself is the attachment.
- **The item's side.** The holder's equipment user gets message 0x75e90007 and sets bit 0x1000 of its slot's command word;
  the item's update then writes its own link to the attachment, [item comps+0x208]+0xb0 (main+0x456674), a frame or two
  after. Who writes the pouch's entry of the material (names 0x42a18401 / 0x25efa387, life 0x0355c603) is not read.
- **The weapon is not created again.** Of the 19 callers of main+0xaf100c none is on this path, and a Fuse of the play of
  2026-11-29 has no create [seen]. A create with a material is the equipping of an item fused before, whose attachment
  is made new with it.
- **An item made with a material.** The instance parameters Equipment_Attachment (a string) and, for a material with a life,
  Equipment_AttachmentLife (an int, handed on as the material's Life_InitLife): read from the item's blackboard by its
  equipment component's create step main+0xaaa240, which makes the material. The slot build, an Autobuild and an enemy's
  pick-up (main+0x238fd48, from the item's own link) pass them.
- **The detach** is main+0x1b23a78(C): state 0, the links cleared, C+0x428 bit 0 set. Callers: the node
  OneShotAttachmentRequestDetach (main+0x24fd654, in state 4), main+0x1b4cf8c, 0x1ba588c, 0x2230100. What it does to the
  pouch is not read.
- **A press on a thing with an Ultrahand or other ability lock** (main+0x9fb7fc(SPR, 2)) is refused with that lock's
  feedback message.
- **How a material ends on its item**: death kind 16 (main+0x480fe8, main+0x1b7150c: its life, or used up), 8 or 1 for what
  goes off, 12 when it is taken off with its item (main+0x1b70bd8, main+0x1b70c18).
- **A source with a replacement** (AttachmentParam ReplacementActorName, 158 kinds) dies in the call that attaches it: main+0x475c78
  main+0x4fd1bc (state 4, the item's link written), then main+0x475ccc main+0x1953184 kind 7, then main+0x1b22ea0.
- **A material broken from the pouch menu** (main+0x20c2d10) or by OneShotEquipmentUserRequestDeathAttachment (main+0x25274bc):
  main+0x1b743c8 sets bit 0x80 of the slot's command word, and 0x2000000 when the second byte it is given is not 0 (both give 0);
  the item's update main+0x45a460 makes of them bits 4 and 14 of its +0x500, and the attachment's update (main+0x474740,
  main+0x476240) dies with kind 12, or 16 with bit 14.
- **Taken apart at Tarrey Town** (Npc_Goron025): OneShotScrapFromPouch (main+0x2571ffc) calls main+0x20b109c, which makes the
  weapon and the material as two world actors (main+0x599670, instance parameter PouchContent_IsCreatedByPlayer) at the anchors
  ScrapDst_Equipment and ScrapDst_Attachment, and takes the pouch's entry away (main+0x20a9a28).
- **Glue.** None of main+0x1b240fc, 0x1b22a7c, 0x4fd1bc releases the source's bonds. The attachment's update does
  (main+0x474040 -> main+0x455e10) each tick while the item's +0x3d4 is 2, which also switches its chemistry off (put away
  [inferred]). No other call of a Fuse's steps to what removes an edge was found (main+0x473ac0's callees, five deep), and no graph that
  runs OneShotActorRemoveAllBonds is one of a Fuse: with the weapon in hand the glue goes by the strain [inferred].
- **Fields** (Expand*): all 45 actors are Shootables; the 46 fusible actors with a ChemicalExpandParam each have a Shooter that has
  the field of their own element. OneShotShooterShootShockwave (main+0x258ecd8) shoots by
  main+0x1bfc008: main+0x1bf8df4, or a shared pool's (main+0x1bf9160, 0x1fcd6fc, given the Shooter's own actor, +0x18), which
  writes that actor into the Shootable's link to its shooter (main+0x1d1c0f0, main+0x1b0e7c4: its component's +0x70).
- **A delete may be declined.** main+0x63baa8 with reason 0, 3, 4, 6 or 8 does nothing but call vtable +0xe8 while the byte of
  [[actor+0x1a8]+0x50] for that reason is neither 0 nor 0xff (reason 0 byte 2, 3 byte 3, 4 byte 4, 6 byte 6, 8 byte 5: table
  main+0x2d88b98). **The byte is a count**, not eight votes (as said here before): how many holders keep the actor from that
  kind of delete, 0xff for good. A holder is a lock handle with a mask of the bytes it counts in; main+0x15838 takes it and
  main+0x1b9b8c gives it back, when the handle is cleared or set to another actor, or the actor dies; nothing ends it by time.
  Byte 3, the far delete's, is the one most kinds of holder take (34 functions with that mask alone), byte 2 few. Reasons 1, 2, 5
  and 7 ask no byte **[read]** (research zonai/sync-v3/m2/p7/delete-refused, main+0x1b9b8c again 2026-12-01). So an attachment asked
  to be deleted with reason 3 lived on **[seen once]** because its item's link, or another holder of it, counted in byte 3
  **[inferred: which handle an attachment's item takes, and with what mask, is not read]**.

### 9.1 A weapon's durability and modifier

[read, Ghidra and the lifted C of 1.4.3, 2026-11-30]
- **Where a weapon actor has its modifier:** its equipment component K = [comps+0x208]: the type at K+0x4f8, the value at
  K+0x4fc, both ints. K's create step main+0xaaa240 takes them from the actor's blackboard, by the murmur3 of the instance
  parameters Equipment_ExEffectType (0x8db85188) and Equipment_ExEffectValue (0x974cddfc). The getters are main+0x1b0a130 and
  main+0x1b0a178. The pouch's main+0x209ce1c reads both and has the pouch's two fields of them (0x746585e5, 0x446d8c20): the
  pick-up [inferred: that it is the pick-up].
- **An item made with them:** the instance list's entries of type 2 (an int at +0x98; writers main+0x186f0e8 and
  main+0xaf2b90): Life_InitLife, Life_InitExtraLife, Equipment_RecordExtraLife, Equipment_ExEffectType, Equipment_ExEffectValue,
  and Life_AddMaxLife with the value when the type is 3 or 4 and the value is over 0. So the pouch makes one (main+0x20af624),
  an enemy's equip (main+0xaf100c) and its upgrade at a pick-up (main+0x238f74c).
- **The blackboard:** blocks of {count, names, value count, values}, 0x10 bytes by two: strings at +0 (a pointer each), ints at
  +0x98 (4 bytes), bools at +0x188 (1 byte), each block with its hash table after it.

## 10. Not read

- Where Link's hearts are kept, if not in the Life cell (C23); the setter of the invincibility bit P+0xae8 bit 19.
- The writer of EquipmentUser +0x4600 bits 10-13 (guard, just guard).
- Link's reaction choice (small, medium, huge) in the Player scheduler selectors; fall damage (verbs 0xad..0xaf,
  L+0x1240/0x1242); armour set bonuses; fairy revival.
- The code that puts a rider on the saddle each frame; whether AttachGround reads pending or stepped velocity.
- Why an enemy that noticed a Player-like actor fights this game's Link instead.
- What keeps a bow's arrow awake; what turns an arrow trail emit into a drawn effect; the sword beam's burst.
- What moves a Link's cloth in wind.
- What Recall, Fuse and Ascend do to Zonai parts.
