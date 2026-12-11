# The sky dragons: one dragon each

(2026-11-24, the tester's item; animal-builder. Moved out of history/PLAN.md, which was then at its size limit (2026-11-24; history/PLAN.md is short again since 2026-11-25).)

The tester's item: the four dragons a Link rides on the back of (Farosh, Dinraal, Naydra, the Light Dragon) must be
one dragon each in both games, a Link on its back shown there in both, its parts and drops one world.
[read] / [inferred] / [open] as in history/PLAN.md.

**What each game does today** [read: the romfs and main+0x1fa3f9c, 0x63bcf0, 0x1c6948c, 0x1c6ca50, 0x5f3410,
0x5ed20c, 0x5edb58]:
- One placed actor each, in the Depths' bank file Set_DragonRail_Static (Banc/MainField/DeepHole): Enemy_Dragon_Fire
  (Dinraal), _Ice (Naydra), _Electric (Farosh), _Light_001 (the Light Dragon, in an AiGroup with the Master Sword's grab
  event). Each names its rail: Rail_For_Dragon_Fire (31 points, closed), _Ice (17), _Electric (21); the Light Dragon five
  (Low, High, First_Island and two connectors), picked by the game-data flags IsEnabled_*Rail_For_DragonLight.
- A scene component, DragonMgr (Scene/Component/DragonMgrParam/Default), keeps an entry per dragon with a rail mover:
  a pose block (the place and rotation, the speed at +0x30), a rail parameter t (a float, its whole part the point
  index) and the rail. The dragon's own **Dragon component** ([actor+0x228]+0x1e0, main+0x1951660) has a mover of its
  own, loaded from the entry's (main+0x63b158), and moves the dragon in its own calc (main+0x4ed370 -> main+0x502288):
  in mode 1 (comp+0xf8) main+0x5ed20c(dt, mover) advances t by the speed over the rail's tangent (main+0x5edb58,
  main+0x5ee7bc) and, near the rail, puts the pose at the rail's place and tangent at t; off it, steers toward it
  (main+0x1c6d264); then the body follows the pose by physics. Every tenth frame a mover whose rail has a game-data
  flag re-finds the nearest enabled rail (main+0x5ed5b0: the Light Dragon's; the three others' rails have none).
  [open: what advances the entry while no actor is loaded, and whether the component writes back to it]
- **IsWritePosToGameData**: each dragon's place and direction are written to the save (GameDataHashPos/Dir) and read
  back at load. So each game has its own four dragons, each where its own save left it, moving on each game's own
  clock: two games on one save start together and drift apart with each game's menus and loads [inferred]; on two
  saves they start apart. coop_enemy.c kind_of takes no Enemy_Dragon_ name (Enemy_Drake is the Gleeok), so no sync
  touches them.
- Its AI (AI/Enemy_Dragon_*.root.ainb) only shoots: DragonShootBullet at Dragon_PlayerPos, this game's Link
  (DragonFlameBall, DragonIceBall, DragonThunderBall). EnviromentSetting Distance 50: its element around it [open: what
  reads it].
- A Link on its back does not sit (no seat): ExecutePlayerRideDragon (main+0x2405fb8) sets player flags; the Link
  stands on the dragon's 31 kinematic bodies (Enemy_Dragon_Body_0..30) along 35 spine bones. Nothing samples the rail
  for them (main+0x5efc08's callers are the movers' own): they most likely follow a trail of the head's own places
  [inferred], so a dragon put at once kinks until it has flown its length.
- Parts (ActorHolder, Parent, one each): Scale, Claw, Fang, Horn (Fire: Item_Enemy_38, 39, 47, 211; Ice 49, 50, 51,
  212; Electric 53, 54, 55, 213; Light 158, 159, 160, 214). The Dragon component's update (main+0x4ed370) runs its drop
  module DM = [comp+0x48] (main+0x4f32ac, skipped while comp+0x19c2 is set) **[read]**:
  - A part, main+0x1c6a7c0. Within 300 m, once its next-drop time has come (DM+0x28 {u32 minute, i32 second} on the
    game's clock [[main+0x3a83968]+0xd0] vcall +0x30, in minutes), a hit by this game's Link drops one. The hit test
    is main+0x1c6b0dc: the sensor's hit list, an attacker of type 6, or of type 12 whose shooter is of type 6.
  - Its kind comes from the hit body's material: 牙 Fang, 爪 Claw, 角 Horn, else Scale (the table at main+0x36833d0).
  - The holder makes it at the hit place. The next-drop time is then set ahead by the param's interval and written to
    the save (GameDataHashNextItemDropTime, not shared).
  - Dragon_IsDropItemProhibit is set only from "that time has not come" (hash 0xb3f927e3 in main+0x4f32ac).
  - The part runs Item_Enemy_Dragon.root: bound, FlyStart, HitGround, then an item. The facts note's claim that dragon
    parts come from OneShotActorHolderTryRequestCreateActor is wrong: no dragon graph holds that node.
- Back items (ItemDropSetting, BindActorCreateDistance 80, Item_Enemy_228 to 231), main+0x1c6ab44 **[read]**:
  - There are twelve points, Item_01..12. Each is a progress-save Bool behind the struct BindPointRespawnGameDataHash
    (Enemy_Dragon_*_Item_Respawn; handle DM+0x32f0; its members are the points' bone hashes, default true, reset type
    0x150).
  - On coming within 80 m (DM+0x99 0), the Bools are read into DM+0x9a (main+0x1c6bb74), and each point there gets its
    item (DM+0x9c made, DM+0x9e asked; slots at DM+0xb8, 0x18 bytes each, +8 the holder's object).
  - A made item that went (picked up) clears its point and writes its Bool false (main+0x1c6bc38, through the bool
    setter main+0x923d20).
  - Out of range, every item is let go (vcall +0x68).
  - Nothing in the module puts a Bool back. [inferred: the Blood Moon's reset, by its reset type]

**The design** (owner and copy, as the enemies; not built):
1. **One owner per dragon: the game whose Link is nearest it** (another game takes it when its Link is 50 m nearer),
   so its AI shoots at a Link that is there; keyed by name (four names, one actor each). **While a Link stands on it,
   it stays in that Link's game, and with Links of two games on it, in the game that had it** (the lead's rule,
   2026-11-24, as a climbed Talus stays): a hand-over mid-ride would throw the rider. "Stands on" is the touch scan's
   own answer (coop_enemy_ride.c support_of, which now takes a dragon's body for this Link, en_touch_raw).
2. **The owner sends its rail state, not a pose** (ENM_DRAGON 109, latest-only, ten a second, 64 bytes with the items of design 5 and the rail's flag of design 8): t, its rate
   in points a second, the rail's point count, closed and direction, the mode, the mover on, and the sender's Link's
   distance. Every game flies its own dragon by its own mover; a copy only **trims its t** toward the owner's at the
   owner's present (at most a fifth of the frame's own advance), so neither the dragon nor a Link on it is ever moved
   at once while this game's Link is near. More than two seconds of flight off and this Link over 300 m away: t is put
   at the owner's, and the mover's own steer flies it back onto the rail there. Built as piece 1 (coop_dragon.c), the
   three elemental dragons; the Light Dragon since 2026-11-25 (design 8).
3. **What the copy's game writes to its own save for the dragon's place** (IsWritePosToGameData): the place it shows,
   which is the owner's, since its own mover flies the same rail at the owner's t; so a later solo load of either save
   starts where the shared dragon was. Nothing extra is written for it [inferred: which of the two movers the save's
   place is read from, the component's or the manager entry's, is open; if the entry's, and nothing copies the
   component's back while the dragon is loaded, the save keeps the place of the last load instead].
4. **A Link on its back** (piece 3, built): the players' ride path gets a third kind, COOP_RIDE_DRAGON (ride_owner
   0xfc): the body this Link stands on is the touch scan's support body (coop_enemy_ride.c en_touch_body), the ride id
   (1 + the dragon's index) << 8 | that body's slot in coop_life.c coop_life_entity_bodies' list, the offset in that body's
   frame (coop_players.c ride_carry; nothing forced: the dragon's own body carries this Link). Another game puts its
   stand-in on that body of its own dragon, its last place led by its travel of the last frame (ride_place;
   coop_dragon.c coop_dragon_body_pose), so it does not trail 80 ms behind a dragon at flight speed. The list takes only
   the arrays walked by index (the main and controller bodies, the named array, the pack's entity sets in its order),
   not the sensor sets or the extra holder's linked lists, whose order is the order nodes were added [read: coop_life.c
   all_bodies' sources; inferred: each array is filled in the pack's order]. Every entry keeps its slot, an empty one
   too, none merged, so one game's missing body moves no other's (the lead's review); "dragon: <name> bodies: N slots;
   empty ...; from slot 0 (dm) ..." is logged in each game when the count changes, to check the order: the same in every game (928 lines
   of 315 logs, read 2026-12-01: 52 slots, the Light Dragon 53, none empty; of the 506 lines taken as it lay near its start, 505 have every slot
   within 6 m of the median shape). The ride lasts while the contact is unbroken (a frame's gap), not the touch
   scan's 1 s hold, which stated an offset of tens of metres after the Link had left. Counted ("dragon: ride: ...").
5. **Parts and back items** (built, not run; coop_dragon.c dr_items, dr_items_decide; the three elemental dragons).
   No game writes another player's save (the lead's rule, 2026-11-24: the tester plays from locked saves).
   - **Which game drops a part: the hitting game, by its own timer** [read: main+0x1c6a7c0 asks only its own hit list
     and its own DM+0x28; the owner has no part in it, and the other games' stand-ins have no hits].
     - The game reads that hit before its update makes the part: main+0x1c6b0dc only reads the hit list, and gives
       the kind and the place.
     - It notes the part as a drop (coop_enemy_loot.c coop_enemy_loot_note_drop). The object mirror then takes the
       part as this game's made object wherever it falls and announces it: the others make a copy of it.
     - Each game states its drop count and the minutes its next drop is held off (MDragon drops, hold_min). A game
       that sees another's count rise holds its own next drop off as long: DM+0x28 in memory is set to its own clock's
       now plus those minutes, never shortened, and never written to its save. A hit there in that time drops nothing
       (refused).
     - Two games' Links that hit within one state's time (0.1 s) each drop one. This is counted ("within a second of
       another's").
   - **The back items: one set for the session, each save its own.**
     - Each game states the points its own Link took in this session (MDragon bind). The pickup is the game's own,
       which writes its own save's Bool false, as the game does.
     - Every game keeps the union of all the games' takes, also after a game has left, until the taker's game states the
       point no more (its own save's Bool, false since the pickup, reads true again: 2026-12-01), and shows those
       points empty. A made item there is let go (the module's own let-go), and its bit cleared in DM+0x9a only: its
       Bool is untouched.
     - The module reads its Bools again only on coming within 80 m (DM+0x99 0), not each frame [read:
       main+0x1c6ab44]. So a session-only hide holds. That read is done here first, once in ten frames while out of
       range: DM+0x9a is set to the Bools (main+0x1c6bb74) less the taken points and DM+0x99 to 1, so the module makes
       only the rest.
     - The bound items are not sent as objects: each game has its own twelve (coop_objects.c prop_skip,
       coop_dragon.c coop_dragon_bind_name).
   - MDragon grows from 48 to 56 bytes (the lead's yes; the net version goes up at the merge).
   - Counted: "dragon: items: parts: made here, announced, refused, holds taken, within a second of another's; back
     items: taken by this Link, hidden here, reads masked".
   - Not covered:
     - Covered since (2026-12-01): a reload or the dragon made anew in the session: the hold is put on the new actor's timer
       for what is left of it. A taken back item is there again once the taker's save has it again: its reset type 0x150 has
       not the Blood Moon's bit (facts/engine.md, "What is saved where"), so the moon brings none back.
     - A copy arrow strikes nothing, so it drops no part [read: coop_objects.c arrow_trail, its body 300 m under it and its
       calc frozen]. A back item can't be knocked loose: no node of its graph unbinds it (Item_Enemy_DragonRock.root), and
       it ignores the special powers while the dragon's (IsDragonGenerate) [read]; fused where it is, it is taken as by hand
       [inferred].
6. **Its shots** (piece 2, built): the AI's only work is to shoot. Its graph's module DragonShootBullet.module
   prepares a fireball (ExecuteShooterPrepareWithTarget, target slot 0: this game's Link) and shoots it
   (OneShotShooterShoot), through the Shooter's two calls an enemy's shot uses (main+0x1bf9af8, main+0x1bfbc44)
   [read: the module's nodes; the Shooter param: DragonFlameBall, made on request, up to 20]. The game that runs the
   dragon makes them and states them as an enemy's shots (ENM_PROJ), with the dragon's id (EN_DRAGON_A(i),
   EN_DRAGON_B); a game whose dragon follows another's refuses its own (the call answers 0: no record prepared, as a
   copy's refused calls) and makes the owner's on its own Shooter, [[dragon+0x228]+0x448], when it shows that owner at
   the shot's time, at the entry of its Dragon component's update (main+0x4ed370), in the dragon's own calc, as an enemy
   copy's shots are made in its pre-calc (coop_enemy_shot.c en_shot_dragon_hook, en_shot_dragon_replay; coop_dragon.c
   coop_dragon_precalc), every register of the update put back after. A dragon's shot is taken only from the game its
   dragon follows now. A follower's prepare is refused, not answered as done [read: the node's prepare step
   main+0x2451bec asks again each frame while its index is unset and sets no failure on a -1; main+0x1bf9348 tries each
   ready record in turn]: its AI waits in the prepare holding no record, where a "done" would give it an index it then
   shoots and lets go of. So a fireball flies at the owner's Link, in both games. The copy's
   fireball is not marked a mirror for the element sync: it burns where it lands in each game, as the owner's does.
   Counted in the dragon line ("shots: stated, own refused, owners' made here, dropped").
   A state is taken only on its rail (0 <= t < its count) and at most 50 points a second; t is wrapped with fmodf, so
   no number from a packet can hold phase 0 in a loop (the lead's review). A game whose own mover cannot be read now
   still keeps the owner and the game it follows, and states its distance alone.
7. Counts (TOTK_COOP_DEBUG=1): "dragon: state sent / taken / put at once", "dragon: ride on body N", the owner changes.
   On by default since 2026-11-25 (the lead's word under the tester's rule, more building and less running: the
   tester's play judges it by its counts).
8. **The Light Dragon** (2026-11-25, built, not run):
   - Enemy_Dragon_Light_001, the flying one with parts (Fang 160, Claw 159, Horn 214, Scale 158) and twelve back items
     (Item_Enemy_231), and no Shooter, so no shots [read: research enemy/gaps/R3-data q1_child_actors.tsv]. Its parts
     and back items go by design 5 as the others'.
   - Its mover's rail is one of five, each with a game-data flag (IsEnabled_*Rail_For_DragonLight) that the player's
     own quest sets; every tenth frame the mover takes the nearest enabled one (main+0x5ed5b0). Each game states its
     rail's flag hash (M+0x20, a hash of the flag's name, so the same in every game; MDragon grows 8 bytes to 64), and a
     game follows the owner only on the same rail and the same point count, closed flag and direction. On another
     (the two players' quests apart) its dragon flies its own: counted ("not: another rail") and logged with both flags.
   - The Master Sword on its head, its grab event and its other events are each game's own (the tester's decision of
     2026-11-25: each player follows the story in their own game). Enemy_Dragon_Light_002 is the event's dragon
     (category System, only its HairForEvent holder, placed once) and is not taken.
   - Its free flight (mode 2: ExecuteDragonHoldDisableRailMove, ExecuteDragonSetTargetPos) is not followed, as for the
     others (counted "not: a mode or mover off").
   - Not covered: which rail each quest step enables, and whether the mover's own re-find undoes a trim on a rail edge.

**Still to read** (no runs): what advances the manager's entry while no dragon is loaded, and which mover the save's place
comes from: seen by a player only in a later game played alone, as where that save's dragon starts. Free flight (mode 2) and
the Light Dragon's events are each player's own story (the decision of 2026-11-25). The dragons stay out of the enemy sync (kind_of): an enemy copy's held calc would hold the
Dragon component's update, which is what flies it.

