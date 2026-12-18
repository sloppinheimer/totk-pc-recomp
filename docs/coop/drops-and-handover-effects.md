# A dropped weapon once, and effects at a change of owner (2026-11-24, the parts-hang builder)

## A weapon an enemy drops, made once and shown in both games

**Seen** (the census of `build/moves-bokoblin1`, survey-builder's worktree): `Weapon_Sword_103` made twice in game B only.
In game A, which ran the Bokoblins:
- one Junior let go of its sword (`loot: ... lets go of its Weapon_Sword_103 (slot 0)`);
- the next Junior picked it up at once (`drop Weapon_Sword_103 (number 00000001) is held by the enemy ...: not sent while it is`);
- it was one actor throughout.

In game B:
- the first copy deleted its sword at its owner's let-go (`the copy ... lets go of its Weapon_Sword_103 (slot 0): its owner's enemy holds nothing there`);
- the next copy was given a new one by name in its hand;
- nothing lay on the ground in between.

**The fix** (coop_enemy_copy.c "A dropped weapon, once"; coop_players.c `coop_obj_adoptable`, `adopt_for`, `adopt_sweep`;
coop_enemy_fx.c `pick_own`):
- The owner's let-go sends its request, as a throw's does. The copy drops its own weapon with that request, by the
  game's call `main+0x1b738e4(equipment user, request, slot)`.
- The object mirror pairs the copy's dropped weapon with the owner's object of it: the first wanted copy of its name
  within 3 m. It does this instead of making a second by name, and never sends that weapon as this game's own.
- When the owner's enemy picks the weapon up (ENM_PICK, which now carries the call's w2), the copy of that enemy picks
  up this game's own weapon by the game's call `main+0x1d71dfc(&reference, picker, w2)`.
  - The weapon is found by its object number, or, for one the owner never sent, by name and place.
  - The mirror lets go of a copy that an enemy here holds, instead of deleting or placing it.
- A drop that this game's Link picks up before the pairing is told to the owner as a pick-up of its object (take_note).
  So the owner's enemy cannot take a second.
- A drop never paired in 10 s, and in no hand, is deleted.
- **On by default** since 2026-11-25 (net-builder; `TOTK_COOP_EN_DROP_OWN=0` is the delete and the make by name as
  before). Counts: the `en: drops:` line.
  - build/survey-droppick4 and droppick5 made extra swords by name (24 in game A; then 12 in A and 3 in B with
    ce15be95e's `ehold`).
  - **Cause (read from droppick5's records):**
    - The mirror took a weapon for one "in an enemy's hand" by the held set (`coop_enemy_holder`). That set also lists
      the projectiles an enemy's Shooter keeps ready, and a weapon its enemy has just let go of stays there a while (the
      owner's log: "listed by the enemy ... in no slot (among its Shooter's ready projectiles)").
    - So in game A, one second after its copies dropped and paired their swords, the mirror let go of objects 1, 2
      and 3 as "in an enemy's hand here" (25119 s), 4 s before any enemy picked one up.
    - `ehold` then kept them from being made while the list held them, and they were made again by name once the
      list let go (the copies of objects 2, 5 and 9 at 25125 to 25126 s).
    - A copy's pick-up by name and place passed over the same listed swords, and in one case took the camp's placed
      sword instead.
  - **The fix:** a weapon is in a hand only when it is in its holder's equipment slots (`coop_enemy_hand_holder`, by
    `coop_enemy_in_hand`). This holds for the mirror's let-go, `ehold`, the 10 s sweep of unpaired drops, and the
    copies' pick-up by name. A weapon only on a Shooter's list stays paired, counted ("looks at a weapon on a
    Shooter's list but in no hand").
  - **The later extras** (game A, 25141 to 25158 s, each gone 0.5 s later): no second cause, the same one in game B, then
    the copy.
    - B's copy dropped its sword, paired it with A's object 5, and let it go as "in an enemy's hand" at once.
    - Its pick-ups then fell back to name and place, and took the camp's placed `Weapon_Sword_103` each time (B's
      1583b51d0, at 25134, 25141 and 25151 s).
    - That placed sword, neither paired nor a copy's registered drop, went out as B's own object 18. A made a copy of
      object 18 at each of B's drops and dropped it as soon as B's copy held it again.
    - With the hand test the pairing holds, the pick-up goes by object number, and the placed sword is never taken.
- **To check:** the census of a Bokoblin camp move tour (`survey.ps1 -Families Bokoblin -Moves`). The sword should
  pair in both games, and the counts should show drops, pairings and pick-ups.

## What a broken thing leaves, left once (2026-11-30)

**Seen** (the tester's Hinox play, 2026-11-29, `build/play-20261129-hinox`): one thrown trunk left four bundles of firewood
in each game.
- Game 1, which ran the Hinox, broke its trunk and made two (objects 52 and 53, sent).
- Game 2's copy had the trunk break in its hand as it threw it, and made one (object 49, sent).
- Game 1's thrown trunk was taken as resting 0.5 s after the throw, in the air (object 51). Game 2 made a copy of it, was
  told it had gone off, set it off, and made one more (object 50, sent).

**The cause** [read, seen]: main+0x1c78060 makes the drop of anything that dies, in every game it dies in, and its hook
noted and sent each. Enemies' copies drop nothing; things had no such rule.

**The fix** (coop_enemy_loot.c "A drop once"): at main+0x1c78060 a drop is not made here when it is another game's to
leave, by its dropper: in the hand of an enemy's copy, or thrown by one; or set off here on another game's word
(coop_players.c `setoff`, by actor and id: a made object's copy, a placed thing). Only when every item of it is of a name
the mirror sends: single arrows (Obj_ArrowNormal_A_01), chests and animals are not, so each game keeps its own of those (bundles of arrows are sent since 2026-12-18: below). A copy of another game's
object that breaks here by itself still drops here, since its owner deletes its own.
A thrown thing is at rest after 20 frames without a move (the mirror looks twice at one world time, so one look without a
move said nothing).

**What enemies throw or hold that breaks into drops** [read: the actor packs' drop tables]:
| Thing | Who | Covered |
|---|---|---|
| a pulled tree's trunk (Obj_Tree*_Trunk_Aligned: firewood) | Hinox, Stalnox, Moblin | yes: held or thrown by a copy, or set off |
| a barrel, a crate (Barrel*, Kibako*) | carried and thrown by a Moblin, Bokoblin | when the other game's is set off by the notice; when both break it by themselves, the drops of the higher player number's game are taken back |
| a lifted rock (AsbObj_RockParts_C_S_01, _05) | carried | the same |
| an ore deposit, a breakable boulder, a cracked cave wall (Obj_Mineral*, Obj_RockBroken*, WallCrack) | struck by any of them | the same |
| a shot rock or bomb (Giant_Rock_Weapon, Giant_Bomb_Weapon, Horablin_Rock_Weapon, Bokoblin_Boss_Rock_Weapon) | Hinox, Horriblin, Boss Bokoblin | has no drop table |

**A thing both games break by themselves** before either hears of the other's break. Seen: two crates at 43387 and 43399
of `build/play-20261129-fuse`, the second burnt out in both by the element sync. Each game tells the other, which has none
standing. The one with the higher player number then takes back its own drops of it (coop_enemy_loot.c
coop_enemy_loot_yield): those noted or made within the last 5 s, of a dropper of that name within 6 m, when the thing of
that key went here by this game's own doing (coop_destroys.c own_gone), unless one is held. Written 2026-11-30, not run.
Two players cutting one tree in the same moment: the same with the trunks (trunk_yield).

**The check:** `python tools/coop/once_check.py <game 1> <game 2>` (the two record folders). On this play it fails: the
tree, the firewood and a tree sent as made. Since 2026-11-30 it also wants, of every placed thing that went or was taken
away, the "pg" rows that say it is gone a second and five seconds later in each game (coop_players.c "A thing taken away
here on another game's word"; facts/engine.md 4.6): a record without them does not pass.

## What a leaving player's enemies dropped

The tester, 2026-11-30: "They stay". Written, not compiled, not run. The design is in coop_players.c, the section of this
name; what follows is what it holds to and where it stops.

**What stays:** a drop, marked in its listing (COOP_OBJ_DROP): what an enemy, a broken thing, a dragon or the sky left, a
weapon an enemy let go of, a felled tree's trunk, a chest an enemy dropped.

| Of the leaving player's | What happens |
|---|---|
| drops, lying loose | taken over by the lowest-numbered player still here, at once; the others wait 2 s for that claim |
| drops in a hand here (an Ultrahand, a Link, an enemy) | left to that hand's own rule, as before |
| what they threw down or dropped from the pouch, their arrows and bombs | go, as before: made objects, not drops |
| devices and builds | the entity sync's own rule, as before |
| stand-in and its gear | go, as before: no objects |
| what their game's auto placement made | goes: the games that go on place their own |
| a drop another player lifted (Ultrahand) | was that player's own from then on, and goes with them |

**How each end is seen** [read]: a clean leave sends BYE and the relay tells LEAVE at once; a crash or a lost link is 6 s
without a state (the relay's 5 s); a session this game ends or loses itself ends with every other player gone. All come to
mir_release_all. Before, an unheard object's listing ended after 1.25 s, so a crash had deleted every copy before it was
known. A drop of a silent player is now kept listed until it is heard or gone. A travel is no leave: the next section.

**What it is:** every copy of a weapon is now made with its durability and its modifier, as it already was with its fused
material ([facts/player.md](facts/player.md) 9.1): this also mends a pick-up of a copy, which gave a plain weapon. A chest is
made with its table and drop actor, and its opened state and who opened it go with it.

**Once, also when they return:** a drop is named by its owner's world (a random number a process draws) and its number, not
by a player number or incarnation, which change at every join. A returning owner that lists its own again has the taker's
turned into a copy of it, where it lies; what was picked up on one side is told to the other, whose own goes. If both were
picked up while apart, each keeps its own: nothing can undo that.

**A refused drop** ("A drop once", above) is remembered with its items, place and owner for 10 s. If that player leaves
before it is listed, it is made here, named by the thing that was set off, so two games that refused it do not both keep one.

**A note past its 10 s** is kept while the object it took lives, and with none yet looks 40 m around for a minute more; a full
table gives up the oldest of those first, and says so.

**The check:** `python tools/coop/left_check.py <game 1> <game 2>`: judged by what the games sent and showed. `--selftest` runs
it on made records: the old behaviour, a doubled drop, a changed weapon and both having one after a return must fail. No
record kept so far has a leave with drops near: all are "not judged", exit 2.

## A drop whose owner goes away

The tester, 2026-11-30: "It stays". Written, not compiled, not run. The design is in coop_players.c, the section of this name.

**What it was** [seen, play-20261129-hinox, t 48735]: player 1 travelled 1414 m; within 2 s its game had unloaded its drops,
stopped listing them, and the copies went though player 2 stood 2 m from them (the follower came 7 s later).

**How an unload is told** [read]: every delete goes through main+0x63baa8, a deferred one with the reason it was asked with.
Reasons 3 and 5 (far), 4 (a load's teardown) and 6 (a map unit) are unloads. This code deletes its own run-time actors with
3 as well, so its calls are told apart by where they return. 7 and 10 are a placement's own logic taking it away: no unload.

| Of the player who goes away | For the one beside it |
|---|---|
| a drop (an enemy's, a broken thing's, a dragon's or the sky's, a felled tree's, an enemy's chest) | stays |
| an item or a weapon they threw, dropped or put there (the code's word for it: new within 6 m of them, nobody's drop, not placed) | stays; their own again in every way but that the game of the one who stayed runs it |
| the same, when they leave the session | goes, as before: the tester's word of W7 is for drops |
| a bomb flower, another fruit, a seed or a pinecone they put down | stays, as an item does (put_item, 2026-11-30): none goes off by lying there |
| a box, a board, a boulder they carried | the map's: every game has its own, where it was left |
| arrows | go: their numbers are the arrow code's |
| Zonai devices, autobuilt parts | the entity sync's own rule |
| what their game's auto placement made | goes: each game places its own |
| a placed thing | goes from the listing: every game has its own |
| a drop nobody's Link is within 100 m of, or whose copy is not loaded | goes after 2 s (10 s when a player's state is old) |
| a save they loaded, a shrine, the Depths, the sky | as a travel |

**Once:** the owner names one player at a time (the nearest, 1.5 s each); that game alone takes it, and its claim ends the
owner's listing. Two that answered late are settled as W7's two takers: the lower number's stays. An unloaded number never
comes back, so a late packet that lists it changes nothing. A run-time actor is never made again by the game that unloaded
it ([facts/engine.md](facts/engine.md) 4.3), so the traveller who returns sees a copy of the taker's, and a pick-up by
either is the taker's drop gone. The single game's lapse and range rules go on as the actor's own, in the taker's game: past
its own range it unloads there too and is offered on, or goes.

**Follow mode:** a game says in its state (flag bit 25) that it follows its leader. A follower and its leader are never named
to each other, however late the follower comes after. With F9 (the pad to one game) the two are two players.

**A copy this game unloaded** in its own travel was told to its owner as picked up (within 3 m) or destroyed (what is no item),
and the owner's own went though its world stood. Such a copy is now wanted again, and nothing is told.

**The check:** `python tools/coop/away_check.py <game 1> <game 2>`. `--selftest`: the old behaviour, a doubled one, another
weapon, one only listed on and never taken, both having one, one doubled at the return, and a flip in a travel of both must
fail. On play-20261129-hinox with `--look 4` (before the follower came) it fails with 3 lost; without it that travel is of
both and is not judged.

## An effect at a change of owner

**Seen** (`build/moves-gleeok2`, Drake_Mix): the King Gleeok's ice beam start, its pre-burst and its voice were "made in
game B only".
- 15 of the 17 beam starts matched in both games within 0.1 s.
- Both misses fell on a change of owner (8299 and 8328).

**The fix** (coop_enemy_fx.c, ENM_FX): an effect from the game this one has just offered the enemy to is kept for the
copy that this game's actor is about to be.
- Before the fix it was dropped, because this game still counted itself the owner: the new owner's first emits came
  before its claim.
- This includes an offer to any game (a pause's hand-over).

**Not covered:** the old owner's last emit reaching this game after this game took the enemy over (8330: A, the new owner,
missed the pre-burst only). That would need an emit path for an enemy this game runs.

## Drops missing in the other game (2026-12-18)

**Seen** (the sync audit on the tester's follow-mode play of 2026-12-18): four enemy drops never reached the other game.

**The causes:**
- **Bundles of arrows** (`Obj_ArrowBundle_A_01`, `_A_02`, which Bokoblins, Lynels and iron crates drop) [read]:
  `prop_skip_fixed` refused every name with "Arrow" in it, so a bundle was never sent, as a shot arrow is not.
  - The second bundle in the audit had the wrong reason ("no object of its name ran") [inferred from the records]. The
    first bundle's note was 62 s old and looked 40 m off. The second bundle woke 34 m from where its dropper last was, so the refusal went to the
    first note, the first in the table, and the second note was given up with the default reason.
- **An `Item_Enemy_77` in game 2** [records read; which actor was which inferred from the census times]: two Bokoblins
  died at one spot, one in each game. Game 1's drop came to game 2 as a copy at the same place. That copy runs before
  the mirror claims it, with no copy mark yet, and it took game 2's note for its own drop (0.7 s after the ask; real
  drops took 2.1 to 2.5 s). The mirror then claimed the actor as the copy, so game 2's own drop, woken 1.4 s later,
  had no note and was never sent.
- **The horn a lookout drops** (`BokoblinPipe`): no defect. The game deletes it about 0.3 s after the let-go, in the
  owner's game too (seen twice, here and in an older play). The audit looks once a second and never saw it sent.

**The fix:**
- `coop_objects.c` `arrow_bundle` / `shot_arrow`: a bundle is sent as an object, a drop like any other. The tests that
  mean a shot arrow go by `shot_arrow`: `prop_skip_fixed`, a copy held 300 m under and its placement and wake, take-over,
  a leaving player's drops, the audit's place, and `arrow_track_fn`, which skips bundles. A bundle is `pickable`, so
  its copy runs its own update as an item's does (a frozen copy cannot be picked up). The receiver's name check
  (`deny_name`) is unchanged. `tools/coop/sync_audit.py` no longer takes a resting bundle for a shot arrow.
- Since a bundle's name is now sent, "A drop once" counts bundles among sent names: a crate set off here on another
  game's word leaves its bundle to that game, which sends it.
- `prop_fn`: an actor that is a copy being made here (`copy_pending_is`: its +0x1b8 pool record is the one the copy's
  create wrote into its handle) is left to the mirror's claim and takes no note.
- `coop_enemy_loot.c` `pend_best`: an object answers the note of the nearest dropper (take and refusal), not the first
  note in the table.

**Left as it was** (the review of this change): `coop_enemy_loot_yield` matches a broken thing's drops by the dropper's
name and 6 m, not by its placement, so two like crates side by side, one broken in both games at once, could take back
the other's drops too. That held for every sent drop name before; bundles now join them.

**Not run.** To check in the next play: an enemy that drops a bundle of arrows in one game shows it on the ground in the
other at once, and picking it up in either game removes it from both.
