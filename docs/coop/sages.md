# The Sages, seen from the other game

Each player's Sages follow them in their own game. This page says what the other game shows of them today, and what
each Sage's ability does there, from the code. It is a reading: nothing here was run. Marks: [code] read in our
runtime for this page, [inference] reasoned from that code, [unread] not read in the game yet.

## The Sages' actors (the 1.4.3 actor list)

| Sage | Its avatar | Its ability's own actors |
|---|---|---|
| Tulin (wind) | Npc_Tulin_Sage | not found by name [unread] |
| Riju (lightning) | Npc_Gerudo_Queen_Young [inference: the only Riju actor in the list] | LightningStrike_Sage |
| Yunobo (fire) | Npc_Goron_Yunbo_Sage (and _Puppet) | ExpandField_GoronSage, ExpandField_GoronYunboSagePuppet |
| Sidon (water) | Npc_Zora_Prince_Sage | not found by name [unread] |
| Mineru (spirit) | Npc_RaumiGolem_Sage (the construct) | not found by name [unread] |

Also in the list: Sage_Soul_Rito/_Gerudo/_Goron/_Zora/_Zonau, Sage_NormalArrow, SoulSage_NormalArrow,
Sage_EventStarter, SageUnsummonArea and SageTransOrderArea.

## The summoned avatar is Sage_Soul_* (read and built 2026-12-01, not run)

What this page calls the vow is the avatar: the summon main+0xc6c700 makes `Sage_Soul_<k>` by name; its pack has the Sage's
own model (Sage_Soul_Rito: Npc_Rito_Moto_Young, with Npc_Tulin_Sage's equipment and shooter; Sage_Soul_Zonau: the construct's model
and RidableParam) and its skill's nodes. Npc_*_Sage is the Sage in person, in its temple's story. The owner's side sent only the second, so
no summoned Sage was shown: records have "follower slots: 0 Sage_Soul_Rito: not the avatar". Both are sent and made
now, by form (SageOne.soul).

- The companion manager holds its avatar by its own create handle (+0x40), not by a search, so no copy is taken for it.
- The abilities' effects and sounds on the avatar go as before (kind 2).
- Mineru's construct is shown; a rider is at its owner's place, as the construct is at its own, both at the owner's time.
- Only OneShotAddFollowPlayer's calc calls the register function (main+0xd344a0's one reference), and it is refused for a copy.
- Sidon's shield's own node is still unread.
- A copy's SageSoul component neither hides nor moves it (`coop_sage.c` soul_still).
- Not carried: the actors an ability makes (ExpandField_GoronSage), the construct's attached parts.

Below, "vow" and "no avatar" are the words of before.

## What the other game shows today

- **No Sage avatar** [code]:
  - The object sync sends no actor whose name starts with "Npc" or "Sage_" (`coop_players.c` deny_pre).
  - No other game makes one on another game's word (`coop_game.c` coop_create_refused).
  - The enemy sync takes no Npc (`coop_enemy.c` kind_of).
  - So the other game shows the stand-in alone, with none of its owner's Sages around it.
- **The Sages are each player's own** [code]:
  - No game data of theirs is shared: `PlayerStatus.*`, the companions among it, and Mineru's construct.
  - A player who has woken a Sage has it in their own game only, and the other player's game keeps its own Sages.
  - There is no duplicate set: each game shows its own player's Sages and nothing of the other's [inference].

## What each ability does in the other game

A Sage's blow on an enemy is decided where it lands, in the game whose Sage it is (the Sage is there only).

- **On an enemy that game runs**, the hit is that game's own, and the enemy sync carries its life and death to the
  other game [code: `coop_enemy_hit.c`, a hit is a copy's life lost].
- **On a copy of an enemy the other game runs**, the life the copy lost is sent to its owner as a HIT, whatever
  struck it. A Sage's blow counts like the Link's [code].
- So in the other game, enemies react to the blows and die as they should, but with no visible striker [inference].

Per Sage:

- **Riju's lightning**:
  - The strike goes through the game's strike function main+0x21c43b4 with its "sage" argument. `coop_elem.c` sends
    every strike of this game's own, with that bit, and the other games make the same strike at the same place.
  - There the blast actor is inert, shown only (`coop_elem.c` strike_blast) [code].
  - So the other game sees Riju's lightning, without Riju, and its damage is the owner game's alone.
- **Yunobo's charge**:
  - Yunobo is not shown.
  - His blast field (ExpandField_*) is not sent: "Expand" is one of the denied shot-effect names (`coop_players.c`
    shot_effect_name) [code].
  - The other game sees the enemies hit and nothing else [inference].
- **Tulin's gust**:
  - Tulin is not shown.
  - The gust's effect on the Link (its glide pushed on) shows as the stand-in's motion, which follows its owner's
    place [code].
  - Whether the gust's own effect is an XLink event on the Link (which the Link effect carry would take to the
    stand-in) is not read [unread].
- **Sidon's water**:
  - Sidon is not shown.
  - Whether the water shield on the Link is an effect of the Link's own (carried by the Link effect carry) or an
    actor of its own is not read [unread].
- **Mineru's construct**:
  - The construct is an Npc, so it is not shown [code].
  - A Link riding it rides nothing the other game knows of (no ride kind for it, `coop_players.c` ride_objects).
  - So its stand-in is drawn in its riding pose at its owner's place, in the air beside nothing [inference].
  - The construct's own attacks are not shown [inference].

## Read since: can an avatar be held as a puppet? (2026-11-25)

**Not safely by the enemy copy path as it is.**

- **A Sage registers itself with the player, by name.** Each Sage's own brain runs the node OneShotAddFollowPlayer
  (calc main+0xd3438c, vtable main+0x37ce308; its name getter main+0x24f5fd4) [read].
  - The node hands its actor to the follower manager's register function, main+0xd344a0.
  - That function puts the actor in its Sage's slot by actor name: Npc_Tulin_Sage or Sage_Soul_Rito in slot 0,
    Npc_Goron_Yunbo_Sage slot 1, Npc_Zora_Prince_Sage slot 2, Npc_Gerudo_Queen_Young slot 3, Npc_RaumiGolem_Sage
    slot 4. The slots sit at +0x1c8 + 0x120 * slot, guarded by the mutex at +0x10e8 [read].
  - The manager comes from the scene's component 0x16, `[[S+0x1e8]+0x58]+0xb0`, through its vtable lookup
    [read: main+0xd3438c].
- **One slot per Sage, and a second avatar is deleted.**
  - When the slot already holds a live actor (not in state 7..11), the register function keeps one of the two. It
    decides by whether each was made with the "DynamicGenerateSage" reason (main+0x2af54d4).
  - It deletes the other by main+0x2ae6d8c -> main+0x63baa8, the actor delete request: deleting bit +0x28 bit 17,
    vtable +0xe0 [read].
- **What a copy of the other player's Tulin would do** [inference from the above]:
  - In a game that has its own Tulin out, the copy registering would get one of the two deleted, possibly that
    player's own Tulin.
  - In a game without one, the copy would become that player's own follower in the manager.
- **Why the enemy copy path does not prevent it.** A copy's AI is switched off only once its interrupt graph has
  started, or after 30 frames (`coop_enemy.h` EnCell.warm). The Sage's brain can run its add-follower node before
  then [inference].
- **What would make it safe** (not built):
  - Refuse OneShotAddFollowPlayer (main+0xd3438c) for an actor that is a copy, with the node's result left as it
    leaves a failed call. That is a hook, so a hook-list change.
  - Switch the copy's AI off from its first calc.
  - The other lookups of these names are not all read. One was: main+0x1db319c, a target pass over the follower
    list. It works on the manager's list, which a refused copy is not in [read].

## Read since: the abilities, Mineru's construct, and the other lookups by name (2026-11-25)

**The abilities are nodes of each Sage's own brain** [read: their names in the AI node list]:
- Tulin: ExecuteTulinSageSkillWind makes an element wind, "Chemical_Wind_SageSkill" (and "_NoScale"). Its
  parameters are SageSkillWind* and SageTulinParam. It is not an actor of its own.
- Yunobo: ExecuteGoronSageSkillRiding and ExecuteGoronSageSkillShootLine. The Link is carried with Yunobo, and his
  CCT is set for it (ExecutePhysicsCctGoronSageSkillCctSetting). His blast field is ExpandField_GoronSage.
- Riju: SageSkill_Gerudo_Thunder_Charge, then the strike, main+0x21c43b4 with its sage bit (carried today).
- Sidon: game__npc__ZoraSageParam. His shield's own node was not found by name [unread].
- What follows for copies: a copy's AI is off, so no ability runs on a copy. Only its owner's Sage uses one, as
  today, and nothing is doubled [inference]. What the other game sees of an ability is only what is carried: the
  strike today.

**Mineru's construct** (Npc_RaumiGolem_Sage) [read: its node and parameter names]:
- It is a Sage avatar like the others: follower slot 4, the same OneShotAddFollowPlayer, the same refusal needed.
- Its rider steers it (QueryRaumiGolemGetRidableInput). Its parts attach and detach (RaumiParts,
  OneShotRaumiGolemSetPartsAttachState, the ScraBuild mode), and it has its own weapons (RaumiGolemRightWeapon,
  RaumiGolemLeftWeapon).
- The parts' state is not carried by the copy plan; the construct shows its own default parts [inference].

**Other lookups by name.** Every place that refers to an avatar's name was read: its string's references, and every
load of the name tables at main+0x36d62d0 (the avatars) and main+0x36d62f8 (the vows, Sage_Soul_*) found by a scan
of the code for adrp+add/ldr.
- main+0xd344a0, the follower manager's register function (above): matches the actor handed to it by name.
- main+0x1b60d4 and main+0x1b61b4, in the manager's per-slot pass: compare the name of the actor already in a slot
  (its handle at slot+0x60) with that slot's table entry. These see only the manager's own actors.
- main+0x1a2db8 and main+0xd31040: pass a table name to the actor create request main+0x599670. They make this
  game's own Sage and look nothing up.
- main+0x1db319c, a target pass: works on the follower list it is given, and compares names only to leave Tulin and
  Mineru out of one step.
- main+0x18ae32c: compares the name of the actor it is called for with Npc_RaumiGolem_Sage, for a distance of 2.5.
  It finds no other actor.
- main+0x1af33c, main+0x1b6104, main+0x1f98ed0 and main+0x1fa006c: the vow table. The vows are not copied.

None of these walks the world's actors by name to find a Sage, so a copy kept out of the manager is found by none
[read; the four vow-table users read only as far as that table's load].

## Built (2026-11-25): Sage copies (`runtime/coop_sage.c`, ENM_SAGE 115)

How it works:
- **The owner's side.** Every 6 frames, it reads its follower manager's five slots and sends each avatar (never a vow
  or a copy) that is live, drawn and within 80 m. Each one carries its place, turn, frame stamp and 7 animation
  slots.
- **The viewer's side.** The viewer makes each avatar by name.
  - It shows it at its owner's time T (the stand-in's clock) and plays its slots.
  - It deletes it when its owner stops sending it for 2 s, when the owner's stand-in is hidden (another map, a
    cutscene), or when it is farther than 100 m from this game's Link.
  - It asks for one again at most every 2 s.
- **Never thinks.** The copy's brain is emptied at each calc from the first one, and only after its runner record is
  checked as the copy's own.
  - Its runners, its action request and its node ticks are turned away.
  - Its follower registration is refused by a new hook on main+0xd3438c (in `COOP_HOOKED_EN`).
  - A copy found in this game's follower slot anyway is deleted.
- **Fixed owner.** It is no entry of the enemy sync, and the census leaves it out.
- **Animation masks.** A Sage's mask offsets are kept out of the list that guards the offsets other players send for
  their Link stand-ins (`coop_standin_anim.c` anim_bind_off).

Counted in the "coop: sage:" line every 10 s:
- the bytes a second it sends;
- the states it hears, and those it refuses as bad;
- the copies it makes, deletes, and makes again after they went;
- runner calls turned away, node ticks refused, brains emptied, and brain records not found;
- follower registrations refused, and copies found in a follower slot;
- slots the copy's own graph rewrote between two plays.

**On since 2026-11-30, with no setting** (off until then; the lead, 2026-11-25). Never run.

**Read again (2026-11-30), against the code of today.**
- **The other player cannot use a copy [read].** Every action button goes through the Player's action pick (main+0x4b32b0 and
  on, the one writer of the Player work's +0x118c, which picks the guide main+0x1bcfbcc shows). It takes its target from
  main+0x5e2d54 on the Link's interaction component [comps+0x128]: lists of what is in reach, each with its actor at +8 and
  what it offers at +0x34; one that offers 0 is passed over. Which of those a Sage puts in is not read, so whatever a copy
  puts in is taken back there, each tick, and counted with what it offered. A press in the one frame before that is open.
- **What could crash, and what was done:**
  - a refused effect left its caller's handle unwritten (stale stack): an invalid one is written now, as the enemy
    effects' refusal does;
  - a copy standing in a load's teardown or a cutscene: none is made then, and those there go;
  - the copy's brain: the fields emptied are the ones every actor's calc reads (read 2026-11-25); the record is checked to
    be the copy's own, and "record not found" counts a copy whose is not, which then would think;
  - what this session changed since (the delete hook, the take-overs) asks for this game's made objects and the mirror's
    copies, and a Sage copy is neither. The contact and element syncs' part in one is not read.
- **What reading cannot show, so a run must:** that a Sage avatar made by name with no Sage of its own in the game's
  manager lives through its first calcs at all. No line of it ever ran with a copy there.
- **The run's question:** "with P1's Sage out, is it in P2's window, beside P1's stand-in, with no A prompt on it, for 5
  minutes without a crash?" TOTK_COOP_TEST_SAGE makes the vow but no avatar (below), so it needs a Sage summoned by hand from
  the pouch: `tools/coop/sage_test.ps1` starts the pair, says the step, keeps the record and judges it (`sage_check.py`); "coop: sage:" every 10 s has the counts.

**After the review of 136381b93** (the lead, 2026-11-25):
- **Each state on its own latest-only slot.** Each Sage's state goes as its own latest-only message, and its first 8
  bytes are a key fixed per Sage (SAGE_KEY). The viewer reads each player's five slots with `coop_ctr_latest` on the
  tick. Before this, the state went to a slot keyed by its sequence number: never read, and a new slot each time.
- **Marked a copy from its create request.** A copy is marked as soon as its request's record holds the actor
  (`[*handle+8]`, as main+0x50d6bc hands it over), before any calc of it.
  - A dropped copy that was already made is claimed and deleted, and a pending request is cancelled.
- **The brain's offsets are the ones every actor's calc uses.** The generic actor calc (main+0x41bb20, the lifted
  f_700041bb20, which every actor runs) reads `[comps+0x158]+0x2618`, the controller's +0x19c and the instance's +0xde
  and +0xd8. So the writes go to the fields a Sage's own calc uses [read].
- **Held effects stopped, not forgotten.** A copy's held effects are stopped by their handles when it goes.
- **Told keys stay inside the Sage's own resources.** A told effect key is looked up in the copy's own XLink
  resources alone.

**The abilities, carried show-only** (`coop_sage.c`, "A Sage's effects and sounds"):
- Every effect and sound made on one of this game's avatars' XLink users is told by key (ENM_SAGE kind 2, reliable),
  and so is its end. The copy's game makes it on the copy's user and stops it at its end, after 30 s, or when the
  copy goes. The copy's own emits are refused.
- So Tulin's gust, Yunobo's charge, Riju's charge and Sidon's water show with their effects and sounds, wherever
  those are effects of the avatar.
- Not carried: the actors an ability makes (Yunobo's ExpandField_GoronSage), and where an effect is placed after its
  emit. Counted in the sage line.

**The create reason, read:**
- The text "DynamicGenerateSage" exists once (main+0x2c4f5f9), and the follower register function main+0xd344a0 is
  its only reader. It compares the reason at `[actor+0x370]+0xf8` (main+0x2af54d4) to decide which of two avatars in a
  slot to keep.
- A copy never reaches it, because its registration is refused. Were one to slip through, the reason would make the
  copy the one kept, so the copy's empty reason is the safer choice.

**Runs (2026-11-25), both void.** Camp save, the copies on in both games, nobody touching a copy.
- build/sage-b1: no crash, 60 fps, no Sage state sent.
- build/sage-b2, with the follower-slot line: both games found the follower manager, and all five slots were empty.
  No Sage was out at load (the save holds the vows), so no copy was made.
- Not told apart without a Sage out: dismissed Sages, or a misread slot. The read matches main+0xd344a0's own.
**Parked (2026-11-25): the interaction read, and the crash run.** Both wait for the tester's play with
a Sage out.
- Where the read stands:
  - The A guide for a Sage ("T_CompanionGuideA_00", drawn by main+0x2148790) takes its type and command text from
    the UI value store `[[main+0x395dff0]]`, under hashed keys (0xca62c947 the group, 0x3ffc8e66 the type, 0xd7e9ac3a
    the command). It reads no actor [read].
  - Whatever writes those keys picks the target, and it is not found.
  - "CompanionMgr" exists, and is likely the follower manager the copies are kept out of [inference].
  - The "Accessible…" parameters are the AI's pathing to its target, not the player's prompt [read: their names].
- What closes it: that writer read. If it picks through the manager's slots, the copies are inert. If it searches
  nearby actors, its candidate filter would refuse a copy, or the copy's interaction would be switched off at its
  creation.
- Saves: the camp profile (every slot) and the tester's play copies hold all five vows (`Obj_SageSoulPlus_*`), so the
  pair's save has the Sages. Whether one is out at load is for the run to show.

**Unread:**
- Whether this game's Link can use a copy: a Sage's A prompt, Yunobo's ride, or mounting Mineru's construct. The
  player's interaction-target search is not found yet.
- Whether a copy offers the prompt is an inference, not a read: the copies are Npc actors with their own components.

## The summon test hook, and why run sage-c1 made no Sage (read 2026-11-25)

`TOTK_COOP_TEST_SAGE=<name>` (`coop_sage.c` test_sage_tick) does what the pouch's Summon does. The pouch's item
action is main+0x2173d18, cases 0xf to 0x18: summon and dismiss for each Sage. It takes the companion manager, the
scene's component 0x12 (main+0x89f9b0, cast with the type object main+0xc1eb14 returns). Then, for Sage k
(0 Wind/Tulin, 1 Fire/Yunobo, 2 Water/Sidon, 3 Electric/Riju, 4 Soul/Mineru), it calls [read]:
- main+0x1fa1e20(manager, k), which sets manager+0x160 bit k;
- main+0xc6c700(manager, k, 1), which creates `Sage_Soul_<k>` beside the Link with "IsCreateFromMenu" (or, if one is
  there, has the follower manager take it: main+0x1fa0f40), and logs "summon_companion" (main+0x1fa1a4c);
- main+0x1fa1c60(manager, k, 1), which sets the game data `PlayerStatus.Companion.<k>.IsSummon` (member 0xe2d35fd8 of
  the struct `PlayerStatus.Companion.<k>`; main+0x1fa1d38 reads it).

The hook leaves out the rest of each case: main+0x20c0750 and main+0x21178d4 (the pouch's own UI), and the menu
state bits at pouch+0x56a and pouch+0x5d8 [read: the calls are there; what they do is not read].

**Run sage-c1** (void, other): each game's summon made the vow, and the follower slot held it (`follower slot 0 holds
Sage_Soul_Rito`, `follower slot 2 holds Sage_Soul_Zora`). No avatar (`Npc_*_Sage`) followed within 8 s. It was the
third void Sage run, so no fourth run was made.

What makes an avatar [read]:
- The game's `DynamicGenerateSage` create (main+0xd31040) is inside main+0xd30e78. That is the follower manager
  (scene component 0x16) going over its five slots: a slot's avatar is made when the Companion struct member
  0xcb7e9f49 (name not found; value hash per Sage, e.g. 0x2e3bb283 for Wind) reads true for that slot, and the slot's
  handles at manager+0x1c0 and +0x1c8 hold no live actor.
- main+0xd30e78 runs only when main+0x1b10ec (the scene is TestScene or LearningScene) is true, or manager+0xf40
  bit 5 is set.
- Bit 5 is the level's GameBancParam `IsEnableChallengeFollower`. Sequence/OnLoadBancParam's node
  SeqOneShotInitializeChallengeFollower (calc main+0xcf8bcc) sets it from SeqQueryGetBoolFromGameBancParam at level
  load, and Sequence/UnloadBanc clears it. Only MainField's GameBancParam has the key, and it is true there.
- main+0xd30e78 is called only from main+0xd30cf8. That is the calc of the Sequence node
  SeqOneShotSceneRequestCreateResidentActors (research's node_map.tsv), a one-shot at scene setup. So it makes the
  avatars of a save whose member 0xcb7e9f49 is set as the scene loads. It does not make a Sage summoned during play.
- The one writer of member 0xcb7e9f49 found is main+0x1f986dc, which sets it if unset. It is called by the node
  ExecuteWaitForDynamicSagePresence (main+0x2482e20), whose only use in the RomFS is GameSystemActor's event root AI
  (`AI/GameSystemActor.event.root.ainb`): an event waiting for a Sage.
- main+0x1a02a0 (a virtual function, table main+0x36d6238 slot 7; whose class is not read) also reads member
  0xcb7e9f49 for each slot (+0x1e0, stride 0x120). Before its branch at main+0x1a073c it also reads the global bool
  0x4ad84dbc (main+0x478c0) and +0x27c bit 0. Where that branch goes is not read.

So [inference, from the reads above]: the summon in play does not reach main+0xd30e78 at all. Its avatar comes from
another path, unread: the `Sage_Soul_*` actor's own AI or main+0x1a02a0. The gate the lead named was most likely
open (the camp is in MainField). The hook does make the vow exactly as the pouch does. What it may lack is unread:
- whatever the vow's own AI waits for;
- the pouch's menu-state bits, or its closing (the pouch's Summon runs with the menu open, the game paused);
- a state of the Link's (the camp's Link is fighting).

What a fourth run needs before it can pass:
1. Read the `Sage_Soul_*` actor's AI (its pack's AI files) and main+0x1a02a0's branch, for what makes `Npc_*_Sage`
   after a field summon. Or skip that path by starting from a save whose Sages are out: summon in one session, save,
   and load that save in both games. The scene's resident-actor create then makes the avatars (main+0xd30e78, read
   above).
2. Log, at the summon and 8 s later, for the summoned slot: member 0xcb7e9f49, IsSummon, manager+0xf40 bit 5,
   +0x27c bit 0, and the global 0x4ad84dbc. A void run then says which one held.
3. A place with no fight near the Links. The camp's Bokoblins keep both Links fighting.

## The fourth try: a save with the Sage out (2026-11-25): parked

The lead's sidestep was to summon, save, and load that save in both games. Two dry setup launches (ledgered
sage-setup-1 and -2) went first, on profile-v143 with game A's Link put on the fan tests' flat ground. The pair run
(sage-d1) was not made, because it could not pass. **The Sages are parked for the tester's play** (the setting of then stayed
off).

What the setup launches showed (`TOTK_COOP_TEST_SAGE_LOG` lines at the first tick, the summon, +8, +16, +24 s):
- The level gate is open: follower manager+0xf40 bit 5 = 1 (MainField's IsEnableChallengeFollower).
- The global bool 0x4ad84dbc = 1, +0x27c bit 0 = 0 for every slot.
- The save that loaded (slot_01) already holds Wind IsSummon = 1, yet no Sage at load. The summon makes `Sage_Soul_Rito`
  in follower slot 0 and keeps IsSummon 1.
- The member 0xcb7e9f49 stays 0 in every log, even after the game's own setter main+0x1f986dc (e = 4, slot 0;
  it reported "not asked before"). So the setter's write does not hold, or something clears it at once
  [guess: the follower manager clears it while the slot's handle holds a live actor, the vow; not read].
- The first summon of a Sage shows the message "Tulin's vow has granted you the power to summon his avatar", which
  waits for A, with the vow's green spirit beside the Link (setup 1's pictures). With A pressed through it (setup 2),
  the message cleared, and the later presses talked to a nearby Steward Construct (the put place is not quiet for A
  presses). Still no avatar in 24 s.
- The autosave request (main+0x1f8ed24 on the autosave manager) writes a save when asked after that message:
  slot_02/progress.sav, Wind IsSummon 1 and the avatar flag 0. That is the same state as profile-v143's slot_01,
  which made no Sage at load, so a pair loading it could not pass.

So [inference]: a field summon's avatar is not made through the flag 0xcb7e9f49. It needs something of the real
input that the hook and the scripted A presses do not give: the vow's spirit's own AI (`Sage_Soul_*`'s pack, unread),
or the pouch's menu state and its closing. The quickest proof is the tester's own play: summon a Sage from the pouch
with TOTK_COOP_TEST_SAGE_LOG=1 within the first 30 s after loading (the slot lines come at the
first tick and 8, 16, 24 and 32 s after it), and they show what the real summon sets that the hook does not.

## What to read next (Ghidra, no runs)

1. How a Sage avatar is made and follows: the companion manager, what it reads to place each avatar, and whether an
   avatar made in a game without that Sage can be posed from outside (as the enemy copies are: AI off, the owner's
   animation and place) without its own AI pulling it to that game's Link.
2. Each ability's actors and effects:
   - Tulin's gust;
   - Sidon's shield;
   - Yunobo's ExpandField and its Puppet;
   - Mineru's construct's parts and attacks;
   - which of them are XLink events on the Link's own user, and so already go to the stand-in.
3. What Sage_Soul_* are (the vows that summon each Sage), and what the other game would need of them: nothing, if
   the avatars are shown as copies.
