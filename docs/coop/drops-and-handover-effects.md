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
