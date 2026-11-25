# A copy's shot had no target: the King Gleeok's ice pillars (2026-11-24, net-builder; the tester's play on main dbb4af9e)

- **Seen** (the tester's play, 2026-11-24: MARK 1 and 2 at 15:26:26-27, window 1 world 990.30 s, window 2 989.91 s;
  both live logs read only):
  - Window 1 ran the King Gleeok f337052fe9b2958d (taken over at epoch 9) through Fly_Attack_Huge_Ice_StartLoop. Its
    picture has the ice pillars standing. Window 2's has none, only a yellow beam near player 1.
  - Window 1's Link was struck seven times by "striking object Drake_Icicle". Window 2's log never names Drake_Icicle.
  - The Gleeok's two shoots of the attack (records 5f026c96/0 and 770deb42/0) were captured, stated and made on the
    copy ("the copy Enemy_Drake_Mix ... shoots 5f026c96/0", each time). No other shot was captured through the
    attack: window 1's captures stayed at 106 from its line 46663 to 48193.
- **Read** (Ghidra; Pack/Actor/Drake_Burst_Beam_Large_Ice and Enemy_Drake_Mix):
  - The icicles are not the Gleeok's shots. Its Shooter makes the beam Drake_Burst_Beam_Large_Ice. The beam's own
    Shooter keeps the Drake_Icicles (its ShooterParam, made at its creation). The beam's AI node
    ExecuteDrakeBurstBeamLargeIce (vtable main+0x375e7d8, update main+0x2290108) rains them:
    - it takes a record of the beam's Shooter, main+0x1bf8df4;
    - it shoots it with a FallPos cell through main+0x1bfbaa4, which looks the record up (main+0x1bf8b50) and calls
      FN_SHOOT;
    - it adds a fall mark (main+0x2292464).
  - The node rains around the place of a link's actor, the beam's Shootable ([comps+0x440]) +0x90. When that link
    holds no live actor, the node ends the beam (main+0x1bf6c7c) and fails.
  - A shot record's target is a link at R+0x38:
    - the shoot at a linked target (main+0x1bfbb28, reached from OneShotShooterShootFromTarget through main+0x1bfbf4c)
      assigns it (main+0x1b0614) just before its FN_SHOOT;
    - FN_PREPARE fills it from the shooter's own target list by the block's index (Q+0x1964).
    - The projectile takes the record at the shoot (main+0x1bf7410 into its Shootable +0x248).
  - The copy replays FN_SHOOT alone, so its record kept no target: its beam ended without raining.
  - [guess: that the beam's +0x90 link is the record's target. The other link it could be, the shooter, the copy had.]
  - In the owner, the beam is in the held set under the Gleeok (held_shooter). So each icicle's FN_SHOOT reached
    en_shot_hook, which let it run and stated nothing (its Shooter is neither the enemy's nor its equipment's).
- **Built** (coop_enemy_shot.c, "A shot's target"; TOTK_COOP_EN_SHOT_TARGET, on unless 0):
  - The owner reads each captured shot's target as a player (0 none, 1 + net id, 0xff another actor): before a shoot,
    after a prepare. MShot carries it in a byte that was padding.
  - The copy links its record to its own actor of that player before its shoot, and after its prepare, through the
    game's own assign main+0x1b0614. coop_enemy_copy.c en_actor_ref gives the actor's link reference (brain_ref_of).
  - So a beam, a homing shot, or any projectile that follows its target has the owner's target on the copy. This is
    general, not by name.
  - The shots line counts: targets given on copies, had it, refused, not found here, no player, and shots of a
    projectile's own Shooter not stated. One line per projectile name, the first eight: "<enemy>'s projectile <name>
    shoots with its own Shooter: not stated".
- **Since 2026-11-25** a projectile's own shots are the owner's alone (TOTK_COOP_EN_SUB_SHOT, on unless 0;
  coop_enemy_shot.c "A projectile's own shots", settings row in enemy-sync.md). What follows is how it works with that
  setting off.
- **Built, with it** (coop_enemy_copy.c held_shooter_at; TOTK_COOP_EN_HELD_SUB, on unless 0):
  - A projectile's own Shooter's projectiles are held under the same enemy, one level down: at each rebuild of the
    held set, and at once when the projectile shoots (the shot dispatch).
  - The electric beam's own Shooter makes the Drake_Lightnings (its ShooterParam). Window 1's were sent to window 2 as
    made objects ("I made Drake_Lightning"). With window 2's beam now making its own, window 2 would have shown both
    and sent its own back. Held, the object sync takes neither (coop_enemy_holds), and each game shows its own beam's.
  - Each game's Link is then struck by what its own window shows, as with every other copy's shot.
- **After the lead's review (2026-11-24):**
  - The links, read (main+0x1b0614, main+0x14f334, main+0x1aff9c): +8 the target's reference (also the lock the assign
    takes), +0x10 its id (-1 empty), +0x14 to +0x16 flags; +0 is not read. An actor's reference is at actor+0x1a8.
    main+0x14f334(link, actor, flag) links to an actor (releasing the old target; refusing one going away), and
    main+0x1aff9c(link) releases one. The copy now links through main+0x14f334 and builds no link of its own.
  - A shoot whose player's actor is not here yet waits up to 3 frames for it, then goes without ("shoots waited").
  - No target stated: a target the copy's reused record still holds is let go ("let go").
  - The held set takes a projectile's own shots only when that projectile's last shot has a player for its target in
    this game (en_shot_sub_ok): the owner's stated one, a copy's linked one. Otherwise its shots are left to the object
    sync, as before, so the pillars and lightnings are never in one window only for a target the copy could not link.
  - Still open: a target the copy cannot link after its wait while the owner stated a player. The owner holds its own
    beam's shots then, and the copy's beam has no target: one window only. Counted in "not found here" and "refused".
- **Not covered:**
  - The copy's beam rains its own icicles: its node picks its own times and leads the target, so the pillars stand in
    both windows but not at the same places. Making them the owner's would need the copy's projectile's AI stopped
    and its marks sent too, as an enemy's are. Left for after hand play shows how far apart they stand.
  - A target that is not a player (another enemy, an animal) stays the copy's own.
  - The lightnings no longer match between the windows either (before, window 2 showed window 1's).
  - Nothing run: the tester's hand play judges it (a King Gleeok's huge ice, fire and electric attacks in window 2).
