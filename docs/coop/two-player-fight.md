# A real two-player fight with enemies (a read, 2026-11-25, the survey builder; no code, no run)

PLAN's open item: today an enemy fights only the player of the game that runs it, and the hand-overs make up for it.
This reads how an enemy perceives and chooses its target, where its battle target (slot 0) is written, where the game
puts its own Link back over a stand-in, and names the smallest change that lets an owner fight the other player's
stand-in. Marks: **read** (decompiled or read in data this pass, or in the research note named), **seen** (measured in a
run, the run named), **guess** (no code or run behind it). Addresses are main+offset (Ghidra 0x7100000000 + offset).
Built on research enemy/gaps R21 (this same question, 2026-11-17), G2 and R10, and enemy/verify/03; what this pass
re-read in Ghidra says so.

## 1. How an enemy perceives

- **Who can be a candidate.** An enemy picks only from its own perception receiver's lists, [[actor+0x228]+0x380]+0x40
  + sense*8 (0 sight, 1 hearing); none of the search or switch code reads a global player. **read** (facts/enemies.md
  6.5; verify/03 claim 1)
- **What fills the sight list.** The receiver update main+0x45b930 rebuilds it every full update: resident emitters only
  while receiver bit 3 is set (the force-battle graphs), this frame's events (hearing, terror), the registry, and the
  sensor world's box query (non-resident emitters on a sensor layer). **read** (facts/enemies.md 6.3)
- **The affiliation filter** main+0x9755a4 (re-read in Ghidra this pass): an emitter record whose affiliation byte (+4)
  is set in the enemy's blocked mask (u16 +0x48) is dropped; one whose byte is in the enemy's target-affiliation list
  is kept (type 10 with further checks); otherwise a fallback keeps it only for owner type in mask 0x81e, emitter
  affiliation 1..4 or 11, emitter flag +0x1c bit 12, level > 0 and emitter +6 in 0x81e. **read**
- **The sight test** main+0x1f41c90: affiliation, range, angle, vertical band, then a ray. **read** (facts 6.3)
- **The Player's emitter is resident**, so an ordinary enemy (receiver bit 3 clear) never senses it through the box
  query; it senses this game's Link anyway because the Player code feeds it [guess on the exact path: the manager's
  player field main+0x3a6ea80 +0x58 is read by 0x45b930, facts/player.md 6, "doubtful"]. A second actor with the
  Player's resident emitter is never noticed. **seen** (2026-11-05 to 11-07, facts/player.md 6)

## 2. How an enemy chooses, and where slot 0 is written

Slot k = [comps+0x4b0] + 0x28 + k*0xe8 (0 Main, 6 Investigate): an actor link (+8), the emitter id (+0x84), kind
(+0xe2: 1 a place, 2 an actor), kind byte (+0x93, the target's affiliation type), time since seen (+0x80), the cached
place (+0x20..+0x28). **read** (facts 6.4)

- **main+0xa70734, the writer from a perceived record** (re-read in Ghidra): (slot, PerceiveData pd, opts). It resets the
  slot, resolves pd's emitter ([pd+0xb8]) to its actor link ([pd+0xb8]+0x1f8); if that actor is live and not in state 7
  to 11 ([actor+0x24]), it fills the slot from the link (main+0xa70a1c) and stores the emitter id at +0x84; otherwise it
  writes a PLACE target (+0xe2 = 1) at the emitter's place, its id at +0xd4. 35 calling functions, 42 sites, among them the notice core
  main+0x1866e14 (twice, at 0x1867218 and 0x18672d0). It chooses no one: it writes the record it is handed. **read**
- **main+0xa70a1c, the writer from an actor link**: the slot from a link, kind byte from the target's emitter; a target
  with no emitter is not written; states 7..11 refused. 15 callers. **read** (verify/03 claim 3; R10)
- **Notice** (an idle enemy): ByAffiliationList (update main+0x2748258) runs ten states in priority order: confusion,
  damage (the last attacker, Life+0x1170), a friend's payload, hearing, a friend's alert, terror (state 8, verb 0x35),
  the sight search (state 9 -> main+0x1863290 -> core 0x1866e14), which takes the LAST sight entry that passes the
  filters and writes it with 0xa70734 (into slot 6 for a Bokoblin; EnemyDiscovered then copies slot 6's actor into
  slot 0 by its perception id). **read** (facts 6.5; verify/03 claims 1, 2, 4)
- **In battle: SwitchBattleTargetIfNeeded** (base main+0x18658f8) each frame parks one candidate and adopts it:
  - the tracker main+0x1866728 looks at the FIRST sight entry `cand` (a native comparator: same group, then
    affiliation rank; equal ranks keep the first) **read** (verify/03 3.3);
  - if slot 0's actor is "bad" (main+0x1865e88: dying or dead by its death component, BSA status 0x13, owner-side
    checks), `cand` replaces it at once when inside the sight radius **read**;
  - else main+0x1865f9c (re-read in Ghidra): `cand` is parked only if its distance is no more than the distance to
    slot 0's CACHED place (+0x20) and it is inside the sight radius (main+0x18660ec); then code 9 when the current
    target is beyond 15 m, else code 10 when `cand` is within 20 degrees of facing (the float at main+0x2d024b4), else
    nothing **read**;
  - the adopter **main+0x1866bf4** (re-read in Ghidra) writes slot 0 from the parked entry's actor link
    (main+0x1859ce0 -> main+0xa70a1c) and returns 2, or 3 when the new target is not tracked in the receiver's list 0.
    Every switch of slot 0 in battle goes through it. **read** The parked entry is not a bare link: section 12.
  - the last attacker is adopted only when not visible (key 7); a lost slot 0 falls back to the nearest earlier
    battle target (key 4). **read** (verify/03 3.4)

## 3. Where the game puts this game's Link back over a stand-in

The owner's game knows the other player only as the stand-in (a PlayerPuppet). The mod already writes it into slot 0:
a copy's and a taken-over enemy's slot 0 is filled with this game's actor for the player its owner names
(coop_enemy_copy.c brain_hold, main+0xa70a1c), and a taken-over Wizzrobe held a stand-in there, "seen every frame and
fought". **read** (code), **seen** (enemy-sync B.6, B.21)

What then takes slot 0 back to this game's Link, on the game that runs the enemy:
1. **The switch rule, every battle frame** (section 2). The stand-in is not in the sight list (its emitter is the
   Player's, resident; section 4), so this game's Link is the only sight candidate, and it is parked and adopted through
   main+0x1866bf4 whenever it is no farther than the stand-in's cached place and either the stand-in is beyond 15 m or
   the Link is within 20 degrees of the enemy's facing. **read** (the rule); that this is what happens to a held
   stand-in is a **guess** (no slot log of an owner holding one).
2. **Not the "bad target" path**: the death test main+0x19634cc (re-read in Ghidra) returns "alive" for an actor with no
   death component ([[X+0x228]+0x1c8] null), and the stand-in's pack leaves the life components out (facts/player.md
   7). So a stand-in in slot 0 is never dropped as dead. **read**
3. **LoseSight** (core main+0x185c65c) rises only when the slot's link is invalid or the target's affiliation type
   differs from the slot's kind byte +0x93; it writes slot 6, not slot 0. **read** (facts 6.5)
4. **The notice path** of an idle enemy only ever sees this game's Link (the stand-in is not sensed), so an enemy that
   has not noticed anyone always starts on this game's Link. **read** (the path), **seen** (2026-11-07: a stand-in made
   sensed with --target-fix was noticed for 3 s, then the enemy fought this game's Link 30 m away; why is open).
5. **The mod's own rule B.22** (coop_enemy_copy.c, the owner's state): a change of slot 0 from one player to another
   within 3 s of the last is put back; a change to no one or to a non-player is left alone. **read** (code)

## 4. What a stand-in lacks that a Link has

| | Link | stand-in (PlayerPuppet, default pack) | effect on a fight |
| --- | --- | --- | --- |
| perception emitter | the Player's, resident, PerceptionPlayer | the same, resident (non-resident only with make_puppet_pack.py --target-fix, a test, off) | never in an ordinary enemy's sight list: never noticed, never a switch candidate **read** |
| DefaultAffiliation (GameActorInfo) | Player | none (Player only with make_puppet_pack.py --game-fields DefaultAffiliation or --target-fix, tests, off; section 8) | the emitter's affiliation type at registration is the affiliation component's [guess: none or 0 without the row]; the slot's kind byte +0x93 is taken from it, so it must not change while held **read** (the rule); the stand-in's is 6, the Player's, from its AffiliationParam **seen** (3901 of 3902 "kinds 6 2" lines of the plays of 2026-11-20 to 30, emitter 43) |
| Player component | yes | left out | gives off no Terror (Player code main+0x4c2bb0 calls the producer main+0x4cac5c): an animal never noticed it, and an enemy's terror notice (ByAffiliationList state 8) never sees it **read**; coop_animal.c coop_an_standin_terror gives off that terror for it (on since 0d96ef593, 20 to 31 a second **seen**) |
| life / death components | yes | left out | reads as alive to the switch's death test (section 3) **read**; its hits are taken out in the owner's game (contacts_filter), so damage reaches the real player only through the copy's own attack in that player's game **read** (R21 3b) |
| Rider, brain, camera | yes | left out | camera-reading enemy nodes and QueryGetResidentPlayerPos use the local player **read** (R21 2b) |

## 5. The smallest change: the owner fights the stand-in, by the mod's choice held at the adopter

Recommendation, as R21 section 5 put it ("one owner, two targets by the mod"), narrowed to one hook:

- **The owner chooses.** In the enemy's pre-calc on the game that runs it, for an enemy in a battle verb, the mod
  picks between this game's Link and each other player's stand-in at its owner-reported place: the nearer, switching
  only when the other is nearer by a margin and the last change is 3 s old (B.22's number). It writes its choice with
  main+0xa70a1c when slot 0 does not name it (as brain_hold already does), clearing slot 6 only on a change. **guess**
  (design)
- **The game's own switch is refused at its one door.** A hook at the entry of main+0x1866bf4 (the adopter): when the
  mod holds a choice and the parked entry's actor is not it, return 3 ("not usable") without the write. Every battle
  switch goes through that call (section 2), so the Link no longer takes slot 0 back from a held stand-in, and the hold
  is not undone and redone each frame (as a re-fill after the switch would be). The notice path (main+0xa70734 from
  the core) is left alone: an idle enemy still notices this game's Link first, and the mod's choice then moves it.
  **read** (the door); the effect is a **guess** until a run.
- **What the callers do with the 3** (re-read in Ghidra for the review of 8039d39ab). The adopter returns 3 on its own
  too, when its write fails or the new target is not tracked, so 3 is one of its ordinary results. It has three callers,
  and none of them clears slot 0 or sets a "switched" flag on a 3; each only keeps the result. **read**
  - main+0x18669fc (key 8, the parked entry) and main+0x1866d1c (key 3 or 4, reached through main+0x1866aa0) store it
    in the node's cached result +0x424 and their step's byte +0x421 (2, 3 or 4).
  - The third caller, near main+0x1863a9c, writes it to its out-parameter.
  - They call the adopter again only when +0x421 differs from their own step or the call is forced. Otherwise they
    return the cached +0x424. So a refusal is not retried every frame. It is retried when the node's search changes step
    (for example, main+0x1865dac's own sight rule sets +0x421 to 1) or when forced (main+0x1865a64 forces it when
    [+0x26a8] == 3). **read**
  - The 3 goes up through main+0x1865dac and main+0x1865a64 to main+0x18658f8. That function is called from 13
    places (node classes' own updates) and maps result 3 to its own result 3. What each graph then does with a 3 is **not read**.
  - The hook runs at the function's entry (FN_ENTER in runtime/coop_hooks.h returns before the body). So the
    callee-saved registers and sp are untouched, and only x0 changes, as in the other COOP_HOOKED_EN hooks that return
    nonzero. **read**
  - The refusal also skips the adopter's first call, [*this + 0x30](), which the game's own 3 still makes. What that
    call does is **not read**.
- **The next point is wrong** (2026-11-30, section 12): the hook read the parked actor's reference 8 bytes early, so it
  saw a player nowhere and refused nothing, whatever the game parked. The refusal now returns 2, not 3.
- **The hold rests on the owner's writes, not on the refusal** (build/two-camp3, section 9). The adopter was called 13
  and 12 times on enemies the mod knows, and never on an enemy run here with a player parked: in these camp fights the
  game's battle switch never offered a player to its adopter. **seen** (one camp run; the earlier two counted no
  refusal either). So what keeps an enemy on the other player's stand-in is the owner's choice written into slot 0
  once a second at most (two_choose, 11 and 17 writes), and the refusal is a guard for a switch not seen yet. Why the
  switch parks no player there (its sight candidate is this game's Link, section 2) is **not read**.
- **The hook's gate** (review of 8039d39ab). It refuses only while all of these hold:
  - the enemy is EM_OWNED;
  - its choice is a player who has an actor in this game now;
  - slot 0 names a player;
  - the parked actor is another player.

  The choice is cleared at every bind, every pre-calc not run as the owner, and every way out of two_choose that does
  not end on a choice: no player in slot 0, a place not read, or no player with an actor. So a stale choice can never
  keep an enemy from taking its own Link in a fresh fight. **read** (code)
- **Nothing in the stand-in changes.** It is already fillable (its resident emitter has an id and a kind byte), reads
  alive, and is "seen every frame" once held. **seen** (B.6, B.21)
- **The copies need nothing new.** STATE already says whom slot 0 names as a player; the other game's copy fills its
  slot 0 with its actor for that player, which there is that player's own Link, so the copy's attack is aimed at the real
  player and its blow lands there as a copy's armed blows do. **read** (brain_hold); for kinds armed by nodes only
  (Chuchu, Keese swarm) the copy's attack needs the node-arming relay to hurt anyone **read** (coop_enemy_arm.c header)

Why not the other way (the stand-in made a sensed, Player-affiliated emitter, --target-fix): the game then chooses
between the two by list order and the switch rule; it makes the stand-in a target for every enemy of the owner at
once, synced or not; and its only run fought the local Link anyway. **seen** (2026-11-07), **read** (G2 7)

Checked in a run by: one line per second per held enemy on its owner, slot 0's +0xe2/+0x84/+0x80, the mod's choice,
and each refusal at main+0x1866bf4; a Bokoblin whose owner's Link stands 20 m off and the stand-in 5 m keeps
`slot 0 = PlayerPuppet` for 20 s, closes on the stand-in's place, and its copy in the other game attacks that player.

## 6. What it breaks in the hand-over rules (coop_enemy.c handover, own_pass; R21 1a)

- **The nearness offer** (the other player 6 m nearer than the owner's for 6 s, within 35 m) becomes the wrong tool:
  with the owner fighting the stand-in, an offer would move the enemy away in the middle of a fight it is already
  having with that player, and change its owner and its target at once. It has to stop for an enemy whose slot 0 names
  the stand-in, or for every enemy in a battle verb. **guess** (design)
- **B.22's put-back** would fight the mod's own choice: the owner's choice must set the same "last change" time, or a
  choice made within 3 s of the game's own change is put back. **read** (the rule)
- **Still needs the hand-over** (R21 5, **guess** unless marked): an idle enemy noticed only by the other player (the
  notice sees only the owner's Link, **read**); the struck flinch and knock-back (the hitter's physics); enemies whose
  nodes read the local camera or the resident player (listed and sorted in section 11; the resident player's place
  answered with the choice's there); force-battle receivers (bit 3), whose graph searches slot 0 from the resident list itself; latency for melee
  against a far player; Kohga-like two-actor fights. The "struck" offer and the "no longer runs it" and load offers
  stay as they are.
- **The take-over itself** is unchanged: B.6's fill of slot 0 at a change of owner is what the owner's hold extends.

**How near a Link must be for its game to run an enemy** (read 2026-11-25; it sets the hand-over window).

The mod's own test: a game "runs" an enemy when all three hold (coop_enemy.c cell_runs). **read**
- its calc ran in the last 30 frames;
- its far gate is open (en_gate_open: [[comps+0xb0]+0x84] <= [X+0x264]^2);
- a graph runner of it was entered in the last 90 frames (coop_enemy_copy.c en_copy_hook sets run_frame).

Once the test fails, the owner offers the enemy ("this game no longer runs it") within half a second.
TOTK_COOP_EN_HANDOVER=0 does not hold that offer back.

What decides it, for the Bokoblin family:
- **Not the ActorInfo CalcRadius.** It is 20 m for 143 enemy rows, Bokoblins and Moblins among them, yet they fight
  and run well beyond 20 m. Its use as the calc's bound is **not read**. The ActorInfo radii are 20 (calc), 150
  (display) and 250 (load), and DeleteRadiusOffset is 10. The far delete is at DisplayRadius + DeleteRadiusOffset =
  160 m from an observer (research zonai unload-travel, main+0x265928). **read** (data and that function)
- **The calc skip of the LOD manager** (research enemy/gaps R51 for the manager; this pass for the rescue distance and
  the AI's hold). **read** unless marked
  - The Bokoblin Junior's LODParam (ForbidPushJobDefault_RescueHigh): CalcSkipRescueDistance 50 (+0x54),
    CalcSkipRescuePriority 1 (+0x58), EnableRescueDistanceLimit True (+0xa2), EnableRescueInOutsideViewFar False,
    CalcIntervalOnCalcSkipForce 0 (no forced interval), AreaNearDistance 10, AreaMiddle0DistanceScale 5 (offsets from
    the parser main+0x2b8ce14: the field pointer is stored just before each name).
  - [LOD+0x84] is the squared distance to the nearest viewer's point, which is 5 m in front of a render camera
    (R51 1.2, 1.3). It is this game's camera, not its Link and not the enemy's target.
  - The area class (LOD+0xac, main+0x63f3a0..0x641e68): 5 within AreaNearDistance + the actor's radius (10 m + r), 4
    within AreaNearDistance x AreaMiddle0DistanceScale + r (50 m + r), 3 within [LOD+0x58], 2 within twice [LOD+0x58],
    1 beyond. What [LOD+0x58] holds is **not read**.
  - The manager's skip pass (main+0x63de50) sets the skip bit (LOD+0xbc bit 4) for an enemy out of every camera's
    view or occluded (area class not 0), and for one in view only in area class 1, beyond twice [LOD+0x58], unless
    LOD+0xb0 bit 24 (main+0x6481f4; R51 1.4). An enemy out of view (view class 1, area class 3 or more) or occluded
    (view class 2) so skipped becomes a rescue candidate (LOD+0xbf bit 1, added to a list by priority at
    main+0x648a1c) only if, with EnableRescueDistanceLimit, [LOD+0x84] < CalcSkipRescueDistance^2 (the read of +0x54
    at main+0x64817c; compare at main+0x648180..0x648198). Out of view or occluded beyond 50 m it is never rescued and,
    with no forced interval, skipped every frame. The branches for out of view in area class 1 or 2
    (main+0x6489b0) and for a skipped enemy in view (main+0x64934c) are **not read**.
  - The skip bit gives the 0x40 pause mask (gate C), and under it the calc skips the BSA tick (G1-runners step 14,
    main+0x420ff0): no brain, no Utility runner, no action scheduler.
  - The game's own exemption is the hold LOD+0x90 (R51 1.5). The AI update (update_A, main+0x443b08) sets it itself:
    reason 5 (main+0x4e6a4c(LOD, 5)) while the Main slot's status byte BSA+0x26a8 is not 0 (an interrupt requested or
    running), reason 6 while any of the five action slots holds a verb whose attribute word (BSA+0x4e0 + verb*0x10 + 8)
    has bit 0, the Attack attribute (build/re/enemy/verbs README). Each is cleared by the same update when it no longer
    holds. A held enemy is left out of the skip pass, so its calc runs.
  - Not read: [LOD+0x58], the rescue's budget, the far gate's radius [X+0x264]; the 34 other functions that call the hold
    (main+0x4e6a4c; R51 counts 19 with reason 1 alone); only update_A's two were opened.
- **So a fighting enemy keeps its calc only while it attacks or is interrupted, as far as read.** The rescue distance
  is to this game's camera, not to the enemy's target, so no rescue by target exists in the code read. The Bokoblin's
  AI holds its LOD only through the two reasons above, and its graphs' own LOD nodes are the pickup and camp-eat ones
  (research R19 node census). That no other hold caller acts for a fight is a **guess** (not opened); R47 saw owners
  playing battle clips thinned at 10 to 20 m (**seen**), which fits. Between two attacks (a battle wait, an approach, a
  strafe) the hold is cleared; if this game's camera point is then more than 50 m away and the enemy is out of view or
  occluded, the next manager update skips it, its AI stops, and nothing re-sets the hold, since the update that would
  is the one skipped. **read**; that it plays out so in a game is a **guess** (no run). An enemy in view of the owner's
  camera is skipped only beyond twice [LOD+0x58], a bound not read, so for a fight the owner watches, 50 m is not the
  bound.
- **The asked case: an enemy fighting the far player.** Say game F owns an enemy that fights F's player from afar (an
  archer, or a fight F's camera has turned away from) while the other player N stands near it. When F's camera point
  is over 50 m from the enemy and the enemy is out of F's view or occluded (or in view beyond twice [LOD+0x58]), it
  **does drop**: at its next gap between attacks F's game stops entering its runners, cell_runs fails within 90
  frames, F offers it ("this game no longer runs it") half a second later, and N's game, which runs it, takes it. The
  hold covers a swing and an interrupt, so the drop does not come inside one. N's game then fills slot 0 at the take-over
  with the enemy's old target, F's stand-in there (facts/enemies.md 6.6, R10; **read** there, not re-read here), and
  whether it keeps fighting F's stand-in or turns to N's Link is section 5's choice in N's game. To keep such a fight
  with F instead, the remedy is the hold (R51 2: F's game sets a reason number the game does not use while the enemy's
  slot 0 names a stand-in): the lead's call.
- **Other families not read.** Only the Bokoblin Junior's LODParam was read. A family with a NoCalcSkipUtility graph
  (Lynel, Hinox, Frox, Talus, Gleeok: G1-runners) enters main+0x50b404 on the paused path (G1 step 16), which may keep
  run_frame fresh: cell_runs would then never fail, and no offer would be made. It would be a frozen enemy, not a
  hand-over. **read** (the lifted calc, the call that returns to main+0x429490); since 2026-12-01 that entry and slot 51's
  (main+0x19508ec) no longer mark it run (D117), so it is offered as a Bokoblin is.
- **Seen in two-notice1.** Game A's Link stood 56 to 83 m from the camp's ten enemies. A's game stopped running every
  one of them within seconds of its put, the nearest at 56 m. They stood idle, and nothing had noticed anyone. In the
  camp fights both Links were within about 15 m and both games ran the enemies. **seen**

So, as read: a Bokoblin out of view or occluded is run only by a game whose camera point is within 50 m of it (one
in view: up to twice [LOD+0x58], not read). An owner farther than that offers it within about two seconds; a fighting
enemy is offered at its next gap between attacks.
- The nearness offer (the other Link 6 m nearer for 6 s, within 35 m) acts only while both games still run it.
- Beyond it, the "no longer runs it" offer moves the enemy as soon as the owner's game stops running it.
- So an enemy that only the other player is near, idle or fighting, is in practice run by that player's game
  (section 9, two-notice1).
- Not settled: [LOD+0x58], the far gate's radius [X+0x264], what CalcRadius does. A cheap check: one line per second
  of [LOD+0x84], +0xac, +0xad, +0x90, +0xbc bit 4 and whether a runner was entered, for a Bokoblin fighting the
  stand-in as the owner's Link walks away (no such run made).

## 7. Open, and what settles each

- That the stand-in really holds through a battle with the adopter refused (no run): the one-line slot log above.
- The stand-in's kind byte (+0x93) with no DefaultAffiliation row: 6 in the plays' records, settled (D120).
- What an enemy's UnidentifiedTerrorDiscovered graph does with slot 6, and whether the stand-in's terror reaches a
  given enemy's sense list 3 at all (the receiver's filters): a slot log of an idle Bokoblin near a stand-in (below).

## 8. The stand-ins' terror and enemies (2026-11-25, after animal-builder's note animals-terror-path.md)

Every stand-in gives off terror every other frame since main's 0d96ef593, as Link's Player code does (the producer
main+0x4cac5c, no resident test). **read** (animal-builder). The one place an enemy's notice takes terror is
ByAffiliationList state 8, read now (the state table at main+0x38e2a68 holds one handler per state, the eighth
main+0x2748fcc, disassembled with the research's capstone script; its callees in Ghidra):

- it runs only while the module's byte [module+0x3140] is set (a per-module switch; what sets it is not read), and
  then main+0x18635d0 on the sub-object at module+0x2898: only while the brain's flag ([main+0xaed284(actor)]+0x24
  bit 3) is clear, it searches **sense list 3** with the battle tracker main+0xb41828 (the comparator of section 2:
  first entry, same group, affiliation rank), and on a find **writes slot 6 (Investigate), not slot 0**, through
  main+0x18636ac -> main+0xa70734 (opts {0, 1, 1}, sense 1), then asks brain verb 0x35 with force
  (main+0xad9844(BSA, 0x35, 1)), once until the state is left (+0x410). **read**
- Brain verb 0x35 is UnidentifiedTerrorDiscovered, "felt a terror source it cannot see (e.g. an arrow), reaction";
  83 enemy schedulers have it (SocialEnemyBase, Lynel, AndroidEnemyBase). **read** (build/re/enemy/verbs/brain_verbs_ids.tsv)
- So the stand-ins' terror, where it reaches an idle enemy, makes it turn to investigate the stand-in, not fight it.
  To fight, the Bokoblin path copies slot 6's actor into slot 0 only in EnemyDiscovered, which picks it **by its
  perception id from the sight list** (section 2), and the stand-in is never in the sight list: so the terror leads
  to an investigation that finds no one and goes back to idle, or the enemy notices this game's Link meanwhile.
  **read** (the paths); the outcome is a **guess** (no run).

So the terror is not a cheaper lever for the fight than section 5's: it moves only slot 6 and only for an idle
enemy. It is a useful first half of the notice problem (section 6, "an idle enemy noticed only by the other
player"): with section 5's hold in place, an owner could take a stand-in in slot 6 after verb 0x35 as the battle
target, by the same choice and write as section 5. **guess** (design)

**Why the noticing half counted 0 in both camp runs** (read 2026-11-25, for the lead's "an idle enemy only the other
player is near"):
1. **No terror was given off in those runs.** The branch they were built from did not yet have main's 0d96ef593, so
   TOTK_COOP_AN_STANDIN_TERROR was still off by default there. **read** (git: 0d96ef593 not an ancestor of the runs'
   exes 4de996e4 and earlier)
2. **The terror would have been filtered out anyway.**
   - State 8 searches sense list 3 through main+0xb41828 with a filter functor whose test is main+0x1863500 (the vtable
     at main+0x361e0d0, +0x10). A terror record passes only if all of these hold:
     - [rec+0x58] bit 1 and [rec+0x98] bit 20 are set;
     - main+0x1879948 is true: the emitter's affiliation, byte +5 of its EmitterData ([rec+0xb8]), is in the enemy's
       TargetAffiliations and not in its blocked mask (main+0x442ea4 on the enemy's affiliation component,
       [[actor+0x228]+0xf0]);
     - main+0x1879a88 passes;
     - three tests of the emitting actor's own components through EmitterData+0x1f8 (main+0x1879b5c, b64, b84) do not
       reject it.
     **read**
   - A Bokoblin's TargetAffiliations is mostly [EnemyZonau, Player, Sage, PlayerCreated], with Player = 6. **read**
     (research gaps/00-running-notes.md)
   - The stand-in's GameActorInfo row had no DefaultAffiliation, so its emitter was not of the Player.
   - The stand-in foe test of 2026-11-07 showed what that row does: with the Player's AffiliationParam alone, a
     Bokoblin never became aware; with the row's DefaultAffiliation added, it did. **seen**
   - So no enemy took a stand-in's terror. Animals did, because their filters do not test affiliation (animal-builder's
     note).
3. **The fix, kept off:** make_puppet_pack.py --game-fields DefaultAffiliation puts the Player's DefaultAffiliation
   on the stand-in's row. It was the default for two runs (two-camp3, two-notice1), and is off again (default none)
   until its benefit is seen (section 9, two-notice1). Its emitter stays resident. Checked: the made table's PlayerPuppet row reads
   DefaultAffiliation Player. **read** The character stand-ins copy that row (charmod.py table_rows).
   - It reaches a game only when make_puppet_pack.py and charmod.py sets are run again on main's build, since the game
     build only copies romfs-patches.
   - What else changes: force-battle receivers (IsReceiveResidentEmitter, about 40 families' waitbeforeforcebattle
     graphs) read the resident list, and their search may now pick a stand-in as it picks this game's Link. On the owner
     that is the two-target choice's case; a copy does not think. **read** (the lists); the effect is a **guess**.
   - Still not read: what sets the record flags (+0x58 bit 1, +0x98 bit 20) for a resident emitter's terror, what sets
     the module switch [module+0x3140] that state 8 runs under, and what writes EmitterData+5 (+4 is the affiliation
     copied at registration, main+0xa6b878; +5 starts at 0 there).
   - So whether an idle Bokoblin now takes a stand-in's terror is a **guess** until a play or a run shows "noticed by
     the other player only" above 0.

## 9. The built change and its one run (2026-11-25)

Built on claude/enemy-survey-ab1684 as section 5 says: coop_enemy_copy.c "One owner,
two targets" (two_choose in an owned enemy's pre-calc, margin 4 m, 3 s; en_two_adopt_hook at main+0x1866bf4's entry,
registered in coop_hooks.h COOP_HOOKED_EN), B.22 taking the owner's choice as the last change, and coop_enemy.c
handover holding back a nearness offer while slot 0 names a stand-in (a blow's offer stays). Counted on the reliable
5 s line (TOTK_COOP_DEBUG): changes of choice, refusals at the adopter, offers held back, writes of slot 0, and whom the
enemies run in each game fight, this game's Link or another player's stand-in, by name.

The section 8 lever (the stand-ins' terror, on by default since 0d96ef593) is no free notice: state 8 writes slot 6
and verb 0x35 only, so the noticing half still needs the hand-over or a later step. **read**

The noticing half, added on the lead's word: on an enemy run here for all, with slot 0 empty, brain verb 0x35 and
slot 6 naming another player's stand-in, that stand-in is taken as the battle target by the same choice and write
(two_choose), counted apart ("noticed by the other player only"). The verb is left to the game. That this makes an idle
enemy fight the other player is a **guess** until the camp run counts one or more.

**The run's question, written before it**: in the west camp fight (survey.ps1 -Families Bokoblin, its default scripts and
strikes, both Links at the camp), with the change on:
1. Which player each enemy run in each game fights: does any enemy fight the other player's stand-in (the "two: run here
   and fighting a player" lines), and do the counts show the game's switches refused at the adopter?
2. Owner changes a minute (check.txt "Owner changes", summed, over game A's world time) against the last camp run,
   pose-pack's build/phx-b1 (2026-11-24 22:01): 30 changes in 2.3 min, 13.1 a minute, 2 of them by a nearness hand-over.
3. The frame rate (the runner's windows, floor 45) and no crash.
Judged on the checker's report and the pictures as every survey run is.

**The run, build/two-camp1** (2026-11-25 07:06, exe of ba637605, judged; ledgered):
1. Who fights whom, on the 5 s lines: game A ran 6 enemies in a fight, 2 on its own Link and **4 on player 2's stand-in**
   (three Bokoblin Juniors and the Middle); game B ran 6, 4 on its Link and **2 on player 1's stand-in** (the Dark and a
   Moblin Junior). So enemies run by one game fought the other player through the stand-in, which before this the
   game's switch took back to its own Link. **seen**
   Counts in all: A 0 changes of choice, 0 refusals at the adopter, 22 nearness offers held back, 5 writes of slot 0;
   B 4 changes, 0 refusals, 13 held back, 7 writes; 0 noticed by the other player only in either game.
   0 refusals: the game's switch never reached its adopter with another player in this fight (or the hook did not run:
   not shown by this run). The noticing half stays a **guess** (0 counted).
2. Owner changes: 22 in 2.3 min, **9.5 a minute** (1 by a nearness hand-over), against 13.1 (30, 2 by a nearness
   hand-over) in build/phx-b1. **seen**
3. 59.9 fps in both games (0 frames over 33 ms), no crash, FATAL 0. The checker's 13 findings are effect counts on two
   Juniors (87 to 95 % found) and 4 Rock_Weapon wakes in A only: the camp's usual kinds, not the target. **seen**

**The second run, build/two-camp2** (2026-11-25, exe of 4de996e4, the review's fixes; **void**, ledgered "fall"): game
B's Link fell 5.1 m after a strike put, and the run stopped there. Up to then the 5 s lines showed:
- A: 6 changes of choice, 12 nearness offers held back, 11 writes of slot 0, and at one time 6 of 7 fighting enemies on
  player 2's stand-in.
- B: 10 changes, 15 held back, 15 writes, and at one time 6 of 8 on player 1's stand-in.
- Both: **0 refusals** at the adopter, 59.7-59.8 fps, no crash.

So two runs with enemies held on a stand-in for minutes saw no refusal. Either the game's switch rarely reaches the
adopter for a player, or the hook is not reached. The generated f_7001866bf4 does start with FN_ENTER (**read**). The
5 s line now counts every adopter call on an enemy the mod knows, and those on an enemy run here with a player parked
("calls of the adopter"). The tester's next play shows which explanation holds; no third run was made under the tester's
rule.

**The third run, build/two-camp3** (2026-11-25 08:15, exe of 402e1df9, judged; ledgered).

What it ran: the stand-in's row had the Player's DefaultAffiliation, with the pack and character sets made again in this
worktree's build, and stand-in terror was on: 30 events a second in each game, none without an emitter. The questions
were written first (build/two-camp3/question.txt).
1. Noticed by the other player only: **0** in both games. The camp script never makes this case: both Links walk into
   the camp together, so no idle enemy has only the other player near it. The run does not answer the question either
   way.
2. Nothing turned on the stand-in that should not. **seen**
   - There was no stand-in damage or death line, and FATAL was 0.
   - The checker's 11 counted findings are the camp's usual effect counts: Vo_SmallDamage on four enemies run by A, and
     Chemical_Fire on the Dark (13 in two-camp1).
   - The stand-in contacts read as before: 10 found and 4 none, against 11 and 6.
   - Owner changes were 10.3 a minute, against 9.5.
   - The pictures show both fights and both stand-ins as before.
   - The sync audit found 1 mismatch, which two-camp1 did not have: player 1's Link was 6.56 m off in game B at 79.4 s,
     moving at 4.7 m/s (a pair of snapshots).
   - The camp has no NPC or guard, so that case is not covered.
3. Load: 59.9 fps in both games (2 frames over 33 ms each), no crash.
4. The adopter's count: **13 and 12 calls on enemies the mod knows, 0 of them on an enemy run here with a player
   parked.** **seen** (Wrong: the count read the wrong offset, section 12.) So in these fights the game's battle switch never offered a player to its adopter. The refusal
   cannot fire there, and the hold on the other player's stand-in rests on the owner's own writes of slot 0 (11 and 17
   writes).

**The noticing run, build/two-notice1** (2026-11-25, exe of 4eb0bb34 merged with main; **void**, ledgered "other").

Setup: the stand-in row was Player, and the question was written first. A was put 69 m from the west camp at its 10 s,
B into the camp at its 45 s, both idle, with TOTK_COOP_EN_HANDOVER=0.

What happened:
- A claimed all the camp's enemies just after its put, the only Link near.
- Within seconds A offered every one of them: "this game no longer runs it". At 69 m its game stops running the camp.
  That offer is not the distance hand-over, so TOTK_COOP_EN_HANDOVER=0 does not hold it. With nobody to take them, A
  let them go to rest.
- B claimed them fresh at its put ("nobody had it"), and they fought B's own Link: "8 this game's Link".

So no idle enemy run by A ever had only player 2 near it, and the path was not tested. 60 fps in both games, no FATAL.
**seen**

What this says about the case itself: an enemy runs only in a game whose Link is near enough for its world to run it.
When only the other player is near, the game that runs the enemy is in practice that player's, and there it notices
that player's real Link. The case the terror row is for is narrower: both games run the enemy, the owner's Link is the
farther, and the nearness offer has not yet moved it (6 m nearer for 6 s, within 35 m). **read** (coop_enemy.c
handover); how near a Link must be for its game to run a camp is **not read**. The row stays out of main until that
narrower case is shown.

**The mounted stand-in** (the lead gave this case, through animal-builder's note): while the other player rides, the
stand-in's actor is placed on the seat bone of this game's copy of the mount each frame (coop_players.c, the placement
step and body_matrix: coop_mount_seat). two_choose reads the stand-in actor's own place, so it takes the seat, not the
horse. A stand-in has no life component, so it reads alive mounted or not. **read**. That an enemy fights a mounted
stand-in is not **seen**: the camp script has no ride.

## 10. The struck flinch (coverage2, 2026-11-25, built, not run)

- **The reaction is the owner's own already.** A blow of the other player's on a copy goes to the owner whole
  (`coop_enemy_hit.c` "Blows whole"), and the owner adds it to its own enemy's hit list. Its own
  calculator and reaction selector then take it: damage, weak point, flinch and knock-back, both attacker handles naming
  the striker's stand-in. The flinch is the game's own automatic hit reaction (work-log.md "The whole blows' flinches are
  the game's own") **read**; the Hinox play's blows were added and took their life in the owner's game **seen**. So
  section 6's "the struck flinch and knock-back" needs no hand-over for the reaction itself.
- **What was missing: the turn.** A game alone turns a struck enemy on its attacker. With one owner and two targets the
  choice went by nearness, and the adopter refused the game's own switch to the striker, so only the struck hand-over
  (an offer to the striker's game while the owner's Link is past 15 m) made it turn, by an owner change. **read**
- **Built**: the freshest blow of either player wins the choice (two_choose), each blow
  weighed once, held 3 s like any choice, then nearness again. The other player's blow is the owner's `hit_by` (set
  when its forwarded blow lands). This game's own Link's blow on an enemy run here is noted by the contact filter
  (`coop_contact.c`, the kept contacts whose attacker is this Link, one blow per attack id;
  `coop_enemy_copy.c` coop_enemy_two_own_blow). So the enemy turns back to this game's Link when it strikes, as well
  as to the other player. While the enemy's slot 0 names its striker here, the struck hand-over offer is held back;
  an animal's struck offer stays (an animal notices only its own game's Link). Counted on the 5 s line ("two:
  struck": turned to the other player, turned back to this game's Link, offers held), read by the session table.
- **Not done:** the knock-back's direction from the stand-in's place (R40's second suspect) is unchanged. Whether
  the turn reads well is for the tester's play.

## 11. Nodes that read this game's Link or camera (coverage2, 2026-11-25, one fix built, not run)

Section 6's last leftover: enemy graph nodes that read the resident player or the local camera instead of slot 0, so
with two targets they still act on this game's Link. Found with the enemy census (research `enemy/tools/census.pkl`:
node classes per graph reached by each of 221 enemy actors) and sorted by how many map placements the families
reaching them have (all `Banc/*.bcett.byml`: 8,926 enemy placements; enemies the auto-placement spawns, many Keese,
Chuchus and Octoroks, are not in that count). **read** (data), unless marked.

| node (graph) | families (placements) | what it does with "the player" | here |
|---|---|---|---|
| ExecuteActorFixPlayerLookPos (Lizalfos basicattack, ActorCommon FixPlayerLookPos) | Lizalfos (924), Zonai constructs (539), Hinox, CDungeon | writes the node's LookPosOffset into the actor's own component (+0xe4; NaN at leave): where a Link's look goes on this actor, not a target **read** Ghidra main+0x220c254 | nothing to do |
| QueryGetResidentPlayerPos (Chuchu.die.impl, Frox interruptdie) | Chuchu (494, and spawned ones), Frox (147) | the death module measures to this game's Link: within 10 m 4, beyond 8, then the elemental burst | **fixed** (below) |
| QueryPhysicsIsPlayerHitSensor (Golem ExecuteNoHitForAttack) | Golem (337) | a type test: true when a contact of the actor's named contact collection ('Attack') is with a body whose filter record ([body+0x148]+8) has layer 2; the Golem's attack ends its no-hit window on it **read** (Ghidra main+0x26eac74, the graph). No player is named. The layer is set per body in the physics files: the Player's bodies name `LayerEntity: Player` (Player, Player_RideStanding) and its target sensor `LayerSensor: Player`, where an enemy's name `LayerEntity: Character`, `SubLayerEntity: Enemy` (Enemy_Base) and `LayerSensor: Enemy` **read** (the packs' Phive params). The stand-in (PlayerPuppet) keeps every Phive file of the Player unchanged and changes only the actor parameters' Category to Enemy (make_puppet_pack.py), so its bodies carry the Player's layers and it counts like this game's Link. That the loader takes the layer from these fields and never from the category is not traced in the code, but no category is in them | nothing to do |
| ExecuteAPCBowLockOnCameraLookPosOffsetOverride (LikeLike hugehit) | Like Like (203) | the local bow camera's look offset | the camera's own, per game |
| QueryCameraGetGameCameraWorldPosition (OctarockBase_SpringOutPrepare) | Octorok (190) | the eye of the camera block [[main+0x395e090]] (from its view matrix, +0x4380) and the vector at +0x43d0 (DIrZ): the Octorok comes up within 30 m of that place, turned by DIrZ's XZ **read** (Ghidra, the graph) | **fixed** (below) |
| QueryCameraGetCameraWorldDirectionVector (Wizzrobe nocalcskip utility; a Hinox local module) | Wizzrobe (72), Hinox (70) | three rows of the "3D" camera's matrix (found through [[main+0x395eea8]]+0x28), LookVector first: the Wizzrobe inverts it for a place before the camera, the Hinox dots it with the line from slot 0's place to its bone ("is it looked at") **read** (machine code, the graphs) | **fixed** (below) |
| OneShotPerceptionsetSetIsReceiveResidentEmitters (EnemyCommon waitbeforeforcebattle) | 130 actors of 15 families reach it, but the plug IsStartForceBattle is wired in 55 placements in 7 Depths map sections only | at the plug's rise, one sight search with resident emitters: slot 0 = this game's Link; then the brain's verb, where the choice's hold takes over **guess** | rare; left |
| SelectorMoveToCameraFrontXZ (a Lynel local module) | Lynel (34) | moves toward the front of the local camera from slot 0: its functions (main+0x277682c, +0x2776edc, +0x2776fa4) read the camera block inline, two fields of it and its whole view frustum (+0x42e0..+0x44a4) **read** (Ghidra) | **written** (D118, 2026-12-01): the camera is asked only while the slot's kind byte is the Player's 6 (main+0x2777214); for another player's stand-in the tick runs with the kind 0, and the game's own other way, the front of where the target faces, is taken |
| QueryZonauBlockMasterCalcShotBaseHeightInCamera, QueryIsNearDungeonBossRitoThornsToPlayer | Flux Construct, the Rito boss | the local camera; the resident player | bosses; left |

No Keese placement wires the force battle, and no Keese graph has another of these nodes; flee from a player goes
through the enemy's own receiver (QueryPerceptionIsPlayerDiscoveredBySenseType, which a sensed stand-in satisfies).

- **Built**: QueryGetResidentPlayerPos (main+0x2661614) is hooked. For an enemy run
  here whose choice (or, with none, slot 0) is another player whose stand-in is here, the node's place output is that
  stand-in's place (actor +0x2b4) and its found bool true; anything else (no enemy the sync knows, a copy, this game's
  Link chosen) runs the game's own. The query reads ResidentActorMgr's last entry through main+0x1fc9f6c and writes
  [node+0x20 & ~3] and [node+0x28] through main+0xaecd98 **read** (Ghidra). Counted on the 5 s line ("two: player
  place": asks by enemies run here, answers with the other player's), read by the session table. A hook-list change
  regenerates every function.
- **Built**: each game
  sends its own camera as its two camera queries answer it (coop_cam_pack, coop_enemy_copy.c: the queries run on nodes
  of its own; NetState cam_pos, cam_dirz, cam_look, cam_have), and both queries (main+0x2603630, +0x260327c) are hooked:
  for an enemy run here whose choice (or slot 0) is another player whose stand-in is here, they answer with that player's
  camera when its state is under 1 s old and in this game's map, through the game's own output setters; anything else
  runs the game's own. Counted on the 5 s line ("two: camera"), read by the session table. The pick of the player is
  the one the player-place hook uses (two_node_other, the node's actor read guarded).
- **Built**: the Octorok's spring-out also asks whether its appear place is in view
  (QueryUserPerceptionIsInsideSphereAnyPos, vtable main+0x38d9460, feeding its delete condition). Its execute is a jump
  to the same calc as the plain class (main+0xabf024, already hooked), its sphere centred on its Vector input **read**
  (machine code). For an enemy run here, when this game's camera says no, each other player's sent camera is asked: the
  place is moved to where it sits in this game's camera's frame were it at that place in the other's, and the game's own
  calc runs on a node of its own (coop_enemy_copy.c view_place). The view volume is this game's (field of view, near and
  far planes), the camera the other's. Counted on the 5 s line ("view: place").
- **Not done (camera):** the Lynel's selector (above). What +0x43d0 is (by its name the camera's Z axis) is read raw,
  not decoded: the answer is the other game's same field either way. A zoomed camera (a bow's aim) on the other side
  has a narrower view than this game's volume assumes.
- **Not done:** whether the choice still names the killer when the die module runs (two_choose clears a choice when
  slot 0 names no player; the hook then falls back to slot 0, then to the game's own). The camera rows: answered above, but for the Lynel.

## 12. The target tug: slot 0 written to and fro (2026-11-30, read, records and code; not compiled, not run)

**What was seen** (the hand plays of 2026-11-29 in follow mode: build/play-20261129-horriblin, build/sessions/20261129-215655
and 20261129-225132). On enemies run by game 2, slot 0 was written by our code up to 31 times in a second and changed player
up to 61 times in a second; in game 1 up to 6 and 10. Two Cliff Bokoblins in verb 44 were written about twice a second for
50 s. In the storms the frame record shows a cycle: this game's Link in slot 0 for one frame, the stand-in for two (or one).

**The writer** is the adopter main+0x1866bf4.
- **seen:** its calls and our writes rise together in every 5 s window of the play that has the most of them, verb 44
  included. In the totals, calls against put-backs and choices: 150/162, 213/258 and 407/417 in game 2; 17/19, 20/39 and
  30/39 in game 1. (A choice written after a blow has no call, so the writes are more.)
- **read:** the adopter's third argument is the parked entry, laid out as a target slot's head: serial +0, the actor link
  at +8 (reference +0x10, id +0x18). main+0x1859ce0 hands the entry whole to main+0x1d6fd50, which tests it with
  main+0x43da30 (fields +0x10 and +0x18) and takes the link from +8 (main+0x4640c4). Our hook read the reference at +8, the
  link's vtable, and so knew no parked actor as a player. "0 switches refused" and "0 with a player parked" (section 9)
  were that error.

**What parks this game's Link** (key 8 of the enemy's memory, [comps+0x330]) is one of these, and the records do not say
which. The new log line does, by the codes named here. **read** unless marked
- The tracker main+0x1866728: code 9 or 10 (the nearness rule main+0x1865f9c: the candidate's level distance against the
  distance to slot 0's kept place; beyond 15 m, or within 20 degrees of facing), or at once with code 5 (target dead), 6
  (its BSA attribute 0x13) or 7 (the game-balance record asks for another target), 8 in one class.
  In the Horriblin's storm it was not the nearness rule, if slot 0's kept place was the stand-in's own place, as it was to
  0.2 m in most lines of a taken-over enemy: from 47634.73 s the Link was 0.4 to 0.5 m farther than the stand-in and up to
  31 degrees off the enemy's facing, at 12 to 14 m. **seen**
- Codes 1 and 2: the last attacker, after an interrupt ([BSA+0x26a8] == 3).
- The handler main+0x18642c8 (at the module's vtable +0x10, class EnemyCommonCommonSwitchBattleTargetIfNeededModule): when
  slot 0's target has **no game-balance record** ([comps+0x268], its +0xd8 and +0x12; main+0x1d71b70) it parks the first
  player in sight, with no nearness and no facing, once per entry of the module. A stand-in never has that record:
  make_puppet_pack.py leaves GameBalanceClientRef out. The likeliest, a **guess**: what would enter the module afresh every
  2 or 3 frames is not read (its own result 3, failure, when the new target is not in the sight list, could).
- **Why game 2 and not game 1: not settled.** Why both games' enemies were on the other's stand-in is: with one gamepad both
  Links strike at once, this game's blow is noted first and the other's, forwarded, is the fresher, so the struck turn chose
  the other player. **read**, and **seen** in the "struck by player" lines just before each storm.

**What it changes in the enemy.**
- **read:** a write of slot 0 (main+0xa70a1c) resets the whole slot: time since seen 0, the kept place and the kind byte
  taken afresh from the target, the time held (+0xdc) 0. It calls nothing of alert, scheduler or verb. A clear of slot 6
  empties the noticed one, which EnemyDiscovered reads at its Enter and the battle-info "Targeting" flag when slot 0 is empty.
- **read:** a parked candidate is more than a note. While the action sequence is busy (BSA+0x64 is 1) main+0x1865a64 raises
  BSA+0x21, the counter the node ExecuteBSATransitionDesiredReasonBrainWaitingForActionSeqNotBusy raises. Its readers are
  QueryBSAIsTransitionDesiredAnyReason (in ten graphs, the shared ActorCommon.SetActionByActionVerbContainer modules and
  HorablinCreepMoveLandBattle among them), the Moblin's and the Lynel's movers and the Bokoblin's cancel queries. So **the
  tug does change what enemies do**: their sequences are asked to end each time, and the scheduler chooses again. That it
  really ended the Horriblin's each time is a **guess** (no record of the sequences).
- **Verb 12 against 15 (Horriblin), read:** the body decides. LandBattle asks for verb 15 when the form is HangingUpsideDown,
  HangingBattle asks for 12 when it is Standing. Going up is the fourth of LandBattle's 18 sequences, before every attack
  (HorablinMoveToCeiling): taken when it stands, has no pick-up target (slot Sub) and HangingBattleProhibitReason is 0, and
  forbidden for a while after one (60 and 30 frames in its data). That reason (main+0x2243d50) is geometry: the ceiling over it and
  over slot 0's kept place, with its own place against that one while creeping. It reads the place, never who it is, so two
  Links at one place give one answer. HorablinCeilingBattle has jump-offs of its own. A Horriblin that goes up and down all
  through a fight is what these graphs describe.
- **Could the same writes hold an enemy in another state?** By reading, no latch was found besides the notice's own (BRAIN_LATCHED
  of the stuck-notice branch), whose cause is another. EnemyLost, EnemySearch and Investigate read slot 6, which a write of
  slot 0 cleared each time: in a tug an enemy that loses sight has nothing to search. LoseSight never rises for a target
  whose link is live and whose kind byte holds.

**Does the jumping line up with the writes?** The six decisions to go up (the clip 1bd873cc begins):

| When (s) | Junior | The last change of its slot 0 |
|---|---|---|
| 47581.18 | 5b0f | 0.6 s before |
| 47581.26 | a1e9 | the same frame; the sequence before had just ended, which is when the adopter runs too |
| 47622.93 | both | none for 35 s: the first second after game 2 took them over |
| 47636.61 | 5b0f | 3.6 s before |
| 47641.98 | a1e9 | the frame before, at the end of 2 s of storm |

While game 2 ran them the Junior written 96 times went up twice and the one written 5 times went up twice. **So the jumping is
not shown to come from the writes**; the last row is the one trip that would fit a sequence cut short.

**The fix** (coop_enemy_copy.c; the hook list and the net version are unchanged):
1. The adopter's hook reads the parked actor where it is, and checks its id. A refusal returns 2, what an update that
   switched nothing returns (1 busy, 2 success, 3 failure), and takes the entry off the parked list as the adopter's own
   last step does, so it does not go on asking the sequence to end.
2. **Two players within 2 m of each other are one place** (two_side): whom slot 0 names is the choice, a blow of the other
   turns nothing, the game's switch is taken and becomes the choice, and B.22 puts nothing back. In follow mode an enemy then
   fights its owner's own Link, as in a game alone: no write of ours, and nothing parked against it.
3. B.22's put-back shares the choice's limit: the two together write slot 0 at most every 30 frames. Slot 6 is cleared only
   when the fill of slot 0 took.

Apart, the struck turn, the 4 m margin, the 3 s rule and the gone player are as they were. 2 m is under the 4 m margin, so the
nearness rule never parts two players who stand together. A player in a menu, a cutscene or dead counts by its stand-in, as
before; one who is gone has no actor, two_side is false and the choice goes to who is left. With three and more players each
test is between the two players concerned. A hand-over is unchanged: the fill at the take-over, then the rules above.

**The check** (check.py targets_judged, tests/target_tug_judge_test.py): more than 3 of the owner's writes of one enemy in a
second or 10 in ten, or more than 6 changes between players in the frame record in a second. All three plays fail it.

**Not proved.** Nothing is compiled or run. With the players apart, whatever parks the Link may park it again after a refusal
and ask the sequence to end each time, as it does today. The line "the game's switch to player ..." names the code, so one
fight with the players 5 m apart says whether the parking itself must be refused. That needs a hook on main+0x1bb16a0 (the
one place all of them park through) or on main+0x18642c8, and so a changed hook list.

**The one look for the tester:** one Horriblin, F9 off and game 2's Link in another part of the map, one minute of fight without
killing it. Count how often it goes up. The plays had one trip in 12 to 21 s.
