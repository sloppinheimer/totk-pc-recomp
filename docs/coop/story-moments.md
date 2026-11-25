# Story moments seen from the other game

The tester's decision (2026-11-25): story and quests are not synced, and each player follows their own story. What one
player sees of the other must still look right: the other player in a conversation or a cutscene, talking to an NPC,
riding an elevator, gliding in a cutscene. The stand-in must not freeze mid-stride, slide, or float.

This page says what the stand-in does in those moments today, from the code, and what is not known yet. It is a
reading: nothing here was run. Marks: [code] read in our runtime for this page, [inference] reasoned from that code,
[unread] not read in the game yet.

## What the stand-in is made from

- **The owner's game sends** its Link's state about 30 times a second (`NetState`, `runtime/coop_net.h`) [code]:
  - its place and turn, read at phase 0 with that frame's stamp (`coop_players.c` coop_players_phase0);
  - the first 16 slots of its Link's animation player (clip, weight, frame, rate, body mask), read from the model's
    player `[[[actor+0x228]+8]+0x28]+0x40` (`coop_standin_anim.c` coop_anim_pack, anim_player_of). The rate is
    measured over world time, at least 30 ms back;
  - its gear, its map layer (flags bits 15-16), what it rides (`ride_owner`, `ride_id`, `ride_off`), and bit 14
    "its model hidden by its eaten reaction".
- **Nothing in the state says the Link is in an event, a conversation or a cutscene** [code]. The one such reading
  is "this Link is paused" (the world clock and the Link both still for 150 ms, `coop_players.c` coop_players_tick).
  It only sends neutral buttons. The stand-in is not told.
- **The stand-in's game shows it** [code]:
  - at its owner's time on the reports' frame stamps, between the two reports around that time
    (`coop_players.c` owner_smoothed);
  - past the newest report, on at the last velocity for at most 0.1 s, then held there;
  - its body put there each tick with the owner's velocity (snap, snap_velocity);
  - each sent slot played at the sent frame plus rate times the state's age, the age capped at 1 s, eased toward
    that from its own clock, a new clip or a jump of more than 4 frames taken at once (`coop_standin_anim.c`
    coop_anim_apply, anim_eased);
  - hidden only when its owner is in another map, a shrine, where it last stood (2a89498c7), or by the eaten bit.
- **What the stand-in stands on** is its owner's absolute world place, unless its owner rides one of these
  (`coop_players.c` ride_resolve) [code]:
  - an object a co-op player sends;
  - a part of a build;
  - a copy of a third player's object;
  - a sky dragon (`COOP_RIDE_DRAGON`).
  Then it is put at its place on this game's copy of that thing.

## Each moment today

### A conversation with an NPC

- The owner's game keeps sending: the input poll and phase 0 still run [inference: no code stops them in a
  conversation].
- If the conversation's idle and gesture clips play in the Link's animation player, the stand-in plays them
  [unread: whether they do].
- The NPC is each game's own. In the viewer's game it does nothing, so the stand-in faces a silent NPC. That matches
  the tester's decision [inference].

### A cutscene (an event)

- **Hidden Link.** When the event hides the owner's Link, nothing hides the stand-in: only the eaten bit and another
  map do. So the stand-in stays visible where the owner's own Link is not [code, for what hides it; unread, for
  which events hide the Link].
- **Moved Link.** When the event moves the owner's Link, the stand-in follows the place read at phase 0. A long move
  between two reports is drawn as a slide across the gap over one report interval: owner_smoothed blends between
  reports and has no jump rule [code].
- **Animation.** Two cases [unread: which path event animations take]:
  - the event's animations play in the Link's animation player: the stand-in plays them;
  - they play on another path (the event's own animation of the model): the sent slots keep the clip that was
    playing, so the stand-in walks or runs in place, or slides at the event's moves [inference].
- **Reports stop** (a load inside the event):
  - the stand-in's place is carried on for 0.1 s at the last velocity, then held [code];
  - its clips run on at their last rate for up to 1 s of age, then stop easing forward [code];
  - so it freezes mid-stride where it was, the tester's words [inference].

### Riding an elevator

- A placed lift the game moves (a tower's, a cave's, a shrine's entrance) is none of the ridden kinds above [code].
  The stand-in is put at its owner's absolute place.
- Each game moves its own lift. When only the owner called it, the viewer's lift is elsewhere, and the stand-in
  rises through the shaft standing on nothing, or stands inside the viewer's lift [inference].
- A shrine's entrance lift ends in the shrine's own map, so the stand-in is hidden where it last stood (2a89498c7)
  [code].

### Gliding in a cutscene (a Skyview Tower launch)

- The launch is an event [unread: how the tower moves the Link].
- The place goes as in any glide. The paraglider is sent as an object in the Link's frame (`COOP_OBJ_ONLINK`)
  [code].
- Whether the launch's poses are in the animation player is the same open question as the cutscene animation above
  [unread].

## Read since, and built (2026-11-25)

1. **In an event, and what kind** [read]:
   - The event manager is E = `[main+0x3ada558]`, the same singleton as `[[main+0x395dff8]]`. `[E+0x58]` is the
     playing event's context P, and 0 when none plays. QueryIsPlayingMainEvent (calc main+0x2686e10) answers
     exactly that.
   - The playing entry is `[[P+0xeb8] + 8 * [P+0xf18]]`, and main+0x2b3b15c returns its name at entry+8.
   - Its EventType sits at entry+0x254; what its values mean is not read.
   - The kind comes from the name, as the event flows are named: "Dm", "DmT" and "DmF" (513 flows) are the
     cutscenes, travel's DmF_SY_WarpOut and DmF_SY_WarpIn among them. "Npc" and "NPC" (763) are the talks.
     Everything else is another event.
   - The temple bosses' arena events are cutscenes too, though not "Dm" flows (parts-builder's boss read, gap 7):
     BossBattle_Common's Boss_<X>_TransformBoss entries play a boss's phase change through the Dm_* demos, and each
     SageOf<X>_BossAppear is the boss's entrance. Both are taken as cutscenes by those entries' names, and each event
     is counted once.
   - The flow's own name is not taken: it also holds BossBattle_CommonA and _CommonB and is marked
     WithPlayableEvent.
   - **Built** (`runtime/coop_story.c`): the owner sends the kind in NetState flags bits 17..18 (0 none, 1 a talk,
     2 a cutscene, 3 another). The stand-in is hidden while its owner is in a cutscene (`coop_players.c`
     standin_eaten_hide). Each change of the owner's event is logged with its name, and each hide and show is
     counted.
2. **Event animations**: not read in the game. While its Link is in an event, the owner counts the states whose
   sent clips stood still for a second ("clips held a second" in the story line). Through talks, that count says
   whether their clips reach the model's animation player. Cutscenes no longer need it: the stand-in is hidden.
3. **A Link an event hides**: covered by the cutscene hide. A talk is not known to hide the Link [inference].
4. **The lifts** [read, the 1.4.3 actor list]: Obj_Zonau_DeepElevator_A_01/_A_02 and
   MinusObj_Zonau_DeepElevatorBase_A_01 (the Depths), Obj_GerdoElevatorStep_B_01/_B_02, FldObj_HugeMazeElevator_A_01/_A_02,
   and the dungeon lifts (DgnObj_ElectricElevator_A_01, DgnObj_*RailLift*, DgnObj_Small_Lift_A_01).
   - **Built** (`coop_story.c`, "Lifts"; `coop_players.c` ride_objects, ride_resolve, ride_place): a Link on one
     sends ride_owner `COOP_RIDE_LIFT` (0xfb) and, as ride_id, the lift's placement hash folded to 31 bits, with its
     place in the lift's frame.
   - The viewer finds its own lift by that hash. It places the stand-in on it only while that lift is within 1.5 m
     of the owner's place. Otherwise it keeps the owner's world place, the only-the-owner-called-it case, as
     before. Both choices are counted.
   - A lift's footprint is not read. A Link steps on one only when it is within 4 m across and 0 to 3 m above the
     lift's origin, and its floor contact is that lift. The contact is read at phase 0 from the Player controller's
     contact list (`coop_enemy_copy.c` en_support_any), only while a lift is near. Both outcomes of that test are
     counted.
   - The viewer goes onto its lift within 1.5 m and off beyond 3 m, or after 0.5 s beyond 1.5 m. Each switch is
     counted and logged (the lead's review).

## What a quest makes (2026-11-25, moblin-builder)

The story is each player's own; what one player sees of the other's story should look right. Two cases: an enemy or
thing that one game's quest makes and the other game's story never makes, and a player further along in the story.

**How quests make things.**
- An event or quest makes an actor through the game's create, like any spawner: the create queue hands every new actor
  over at main+0x89841c, and the game marks it created at main+0x54cb00. Nothing there says who asked for it
  (`coop_spawn_sync.c`'s notes) **[read]**.
- Many quest enemies are not made at run time at all. They are map placements waiting on a story flag (their Presence).
  The whole Ganondorf finale is built that way: its waves, the rematches, the Phantom Ganons and Ganondorf himself are
  placements in MinusField E-4 behind DefeatGanondorf_* flags (`coop_enemy_placed.c`'s notes) **[read]**.
- A disguised Yiga (Npc_Assassin_*) holds its enemy in an ActorHolder slot "Identity" (Enemy_Assassin_Junior, MaxActors
  1). The NPC's own AI is a three-node utility graph; its reveal is its own event flow (Npc_Assassin_001.bfevfl), which
  names Enemy_Assassin_Junior as the event member NpcAssassin_Identity with an EventMemberCreateMethod, beside
  Npc_Assassin_001_Appear and the cutscene Dm_SY_0004 **[read: the flow's strings]**. So the enemy is made as that
  event's member at the reveal, not at the NPC's load **[read; the order of the flow's steps not parsed]**.

**What the other game sees.**
- **An enemy a quest makes at run time** (no map placement): the spawn sync announces every `Enemy_` it is handed with
  no placement hash, whoever made it, and the other game makes a copy there with the same key **[read]**. The copy is
  the enemy sync's, so it fights both players. If the other game's own story makes the same enemy at the same place,
  its own actor of that name within 3 m takes the copy's key and the copy goes: one enemy, not two **[read:
  coop_spawn_sync.c, the made_held rule]**. Announced while this game plays an event, it is counted and named ("made
  while this game plays an event") **[built]**.
- **A quest enemy that is a flag-gated placement**, present in one game only because the players' flags differ: placed
  in the other game as a copy (TOTK_COOP_EN_PLACED_COPY) **[built]**. One saved as gone there (a player who already won
  it) is left out and counted.
- **A Yiga revealed in one game**: its Identity child is an `Enemy_` made at run time, so it is announced and copied as
  above **[read]**. Its NPC is no enemy of the sync, so the relation keying (`coop_enemy_rel.c`, which walks enemy
  parents only) does not key it by its parent **[read]**. The reveal is the talking player's event alone, so the other
  game's own NPC, never revealed there, stood in disguise beside the copy: two figures, which the 3 m rule does not take
  (it acts only when that game's own reveal makes its own enemy) **[read]**. Now, while another game's Enemy_Assassin_*
  (a copy, or one made here for another game) is within 3 m of this game's Npc_Assassin_*, that NPC is not drawn, not
  talked to (its attention sender switched off as the game's own OneShotAttentionSenderChangeValid does it, main+0xf54cd8)
  and not touched (its main body static, every contact pair of its bodies refused by the contact veto); it comes back
  once no such Yiga is beside it and no Link is within 60 m (TOTK_COOP_STORY_DISGUISE, on unless 0; `coop_disguise.c`;
  counted and named) **[built, not run]**. The contact veto is rebuilt by the contraption sync's tick
  (`coop_ent.c`), so with that sync off the NPC is not drawn and not talked to but can still be touched **[read]**.
- **A thing (no enemy) a quest makes** (an NPC's cart, a cutscene's prop): the object mirror sends a thing as this
  Link's made object only when it first appears within 6 m of this Link and nearer it than any stand-in, or when this
  Link holds it **[read: coop_players.c prop_fn]**. A quest thing made beside the player was so taken for the player's,
  and made in the other game, whose story never made it. Now one first seen while this game plays an event is its
  story's: left to its own game until a player holds it (Ultrahand, Recall, the hands), when it becomes that player's
  made object as any held thing does (TOTK_COOP_STORY_OBJ, on unless 0; counted and named) **[built]**. The rule's "an
  event plays" is the event manager's playing event (above); a quest thing made with no event playing is taken as before
  **[guess: most are made by the quest's event]**.
- **A player further along**: the further player's world is that game's own. Its enemies reach the other game by the two
  rules above, and its things stay in its game unless held. Its arena walls, areas and the next phase's trigger are not
  shared; coverage2 shares a fight's phase flags within its arena **[read: the lead's assignment]**.

Not seen: none of this has been run. The counts above are in the logs for the next play.
