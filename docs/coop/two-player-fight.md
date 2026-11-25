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
  writes a PLACE target (+0xe2 = 1) at the emitter's place, its id at +0xd4. 41 callers, among them the notice core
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
    Every switch of slot 0 in battle goes through it. **read**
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
| DefaultAffiliation (GameActorInfo) | Player | none (Player only with --target-fix) | the emitter's affiliation type at registration is the affiliation component's [guess: none or 0 without the row]; the slot's kind byte +0x93 is taken from it, so it must not change while held **read** (the rule), **guess** (the stand-in's value) |
| Player component | yes | left out | gives off no Terror (Player code main+0x4c2bb0 calls the producer main+0x4cac5c): an animal never noticed it, and an enemy's terror notice (ByAffiliationList state 8) never sees it **read**; coop_animal.c TOTK_COOP_AN_STANDIN_TERROR gives off that terror for it (off, not run) |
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

## 7. Open, and what settles each

- That the stand-in really holds through a battle with the adopter refused (no run): the one-line slot log above.
- The stand-in's affiliation type and kind byte (+0x93) with no DefaultAffiliation row: read the emitter record of a
  held stand-in once (it must stay equal or LoseSight's time runs).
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

## 9. The built change and its one run (2026-11-25)

Built on claude/enemy-survey-ab1684 as section 5 says, TOTK_COOP_EN_TWO_FIGHT (on; =0 off): coop_enemy_copy.c "One owner,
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

**The mounted stand-in** (the lead gave this case, through animal-builder's note): while the other player rides, the
stand-in's actor is placed on the seat bone of this game's copy of the mount each frame (coop_players.c, the placement
step and body_matrix: coop_mount_seat). two_choose reads the stand-in actor's own place, so it takes the seat, not the
horse. A stand-in has no life component, so it reads alive mounted or not. **read**. That an enemy fights a mounted
stand-in is not **seen**: the camp script has no ride.

## 10. The struck flinch (coverage2, 2026-11-25, built, not run)

- **The reaction is the owner's own already.** A blow of the other player's on a copy goes to the owner whole
  (`coop_enemy_hit.c` "Blows whole", TOTK_COOP_EN_BLOW), and the owner adds it to its own enemy's hit list. Its own
  calculator and reaction selector then take it: damage, weak point, flinch and knock-back, both attacker handles naming
  the striker's stand-in. The flinch is the game's own automatic hit reaction (work-log.md "The whole blows' flinches are
  the game's own") **read**; the Hinox play's blows were added and took their life in the owner's game **seen**. So
  section 6's "the struck flinch and knock-back" needs no hand-over for the reaction itself.
- **What was missing: the turn.** A game alone turns a struck enemy on its attacker. With one owner and two targets the
  choice went by nearness, and the adopter refused the game's own switch to the striker, so only the struck hand-over
  (an offer to the striker's game while the owner's Link is past 15 m) made it turn, by an owner change. **read**
- **Built** (TOTK_COOP_EN_TWO_STRUCK, on): the freshest blow of either player wins the choice (two_choose), each blow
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
| QueryPhysicsIsPlayerHitSensor (Golem ExecuteNoHitForAttack) | Golem (337) | by name a type test of a contact | not decoded |
| ExecuteAPCBowLockOnCameraLookPosOffsetOverride (LikeLike hugehit) | Like Like (203) | the local bow camera's look offset | the camera's own, per game |
| QueryCameraGetGameCameraWorldPosition (OctarockBase_SpringOutPrepare) | Octorok (190) | the local camera's place, in its spring-out | not decoded; the owner's camera decides |
| QueryCameraGetCameraWorldDirectionVector (Wizzrobe nocalcskip utility; a Hinox local module) | Wizzrobe (72), Hinox (70) | Hinox: the camera's look against its bone-to-slot-0 line (by its shape an "is it aimed at" test) | not decoded; the owner's camera decides |
| OneShotPerceptionsetSetIsReceiveResidentEmitters (EnemyCommon waitbeforeforcebattle) | 130 actors of 15 families reach it, but the plug IsStartForceBattle is wired in 55 placements in 7 Depths map sections only | at the plug's rise, one sight search with resident emitters: slot 0 = this game's Link; then the brain's verb, where the choice's hold takes over **guess** | rare; left |
| SelectorMoveToCameraFrontXZ (a Lynel local module) | Lynel (34) | moves toward the front of the local camera from slot 0 | not decoded |
| QueryZonauBlockMasterCalcShotBaseHeightInCamera, QueryIsNearDungeonBossRitoThornsToPlayer | Flux Construct, the Rito boss | the local camera; the resident player | bosses; left |

No Keese placement wires the force battle, and no Keese graph has another of these nodes; flee from a player goes
through the enemy's own receiver (QueryPerceptionIsPlayerDiscoveredBySenseType, which a sensed stand-in satisfies).

- **Built** (TOTK_COOP_EN_TWO_PLAYERPOS, on): QueryGetResidentPlayerPos (main+0x2661614) is hooked. For an enemy run
  here whose choice (or, with none, slot 0) is another player whose stand-in is here, the node's place output is that
  stand-in's place (actor +0x2b4) and its found bool true; anything else (no enemy the sync knows, a copy, this game's
  Link chosen) runs the game's own. The query reads ResidentActorMgr's last entry through main+0x1fc9f6c and writes
  [node+0x20 & ~3] and [node+0x28] through main+0xaecd98 **read** (Ghidra). Counted on the 5 s line ("two: player
  place": asks by enemies run here, answers with the other player's), read by the session table. A hook-list change
  regenerates every function.
- **Not done:** whether the choice still names the killer when the die module runs (two_choose clears a choice when
  slot 0 names no player; the hook then falls back to slot 0, then to the game's own). The camera rows: each reads the
  camera of the game that runs the enemy, so only the owner's camera counts; a fix would need the other player's
  camera sent, and none of them was decoded.
