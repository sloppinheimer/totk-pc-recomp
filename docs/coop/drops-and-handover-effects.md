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
- **Off by default** since 2026-11-24 (the tester's rule after the last allowed run): `TOTK_COOP_EN_DROP_OWN=1` turns
  the drops and the copies' pick-ups on. Off, a copy's weapon vanishes at its owner's let-go and is made by name in the
  next hand, as before. Counts: the `en: drops:` line.
  - build/survey-droppick4 (on): the copies' pick-ups worked (gives by name 1 and 0, from 16 and 15), but game A made 24
    swords the other did not. After a copy enemy picked its own back up, the mirror let go of that copy, and the
    owner's next listing (which lists a weapon in its enemy's hand too) made it again. ce15be95e keeps such an object
    from being made while it is in an enemy's hand here (`ehold`, coop_players.c).
  - build/survey-droppick5 (on, with ce15be95e): still 12 extra swords in A and 3 in B. The hold worked for the first
    let-go; the later ones came after the copies picked their swords up again ("its slot's actor in state 4", then
    `en: pick: no ... to delete`) and were not read further.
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
