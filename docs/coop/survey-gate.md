# The survey gate before a play

A full enemy survey on the build the tester will play, every family at its place and every special case, one pair of
games alone on the machine, with the drawn-pose probe on. Its summary goes under history/PLAN.md's cause rows (A to E).

## How it runs

- `survey.ps1 -Families <batch> -ExtraEnv 'TOTK_COOP_EN_TEST_POSE=1' -Records build\gate\<batch>`: six batches of
  four to six families, then `survey.ps1 -Cases all -ExtraEnv 'TOTK_COOP_EN_TEST_POSE=1' -Records build\gate\specials`.
  About 3.2 minutes a run; 26 family runs (Lynel and Zonau_Robot twice, with the distance hand-over off and on) and
  9 specials, about 113 minutes in all.
- Batches of 15 to 20 minutes, not one long run: a pause between them lets another session's run or the tester's game
  in, and a bad batch is seen early.
- Before each batch: no other `totk.exe` running (`Get-Process totk`). The frame-time line of each run (mean fps,
  frames over 33 ms) is reported with its verdict. A run under 50 fps or with over 300 frames over 33 ms is marked
  contended: its timing checks (lag, stutter, clip steadiness, drawn pose) are not judged, only its states.

| Batch | Families |
|---|---|
| 1 | Bokoblin, Bokoblin_Boss, Bokoblin_Bone, Moriblin, Moriblin_Bone |
| 2 | Lizalfos, Horablin, Lynel (both passes), Giant |
| 3 | Golem, Golem_Fort, Golem_Little, Sandworm, LikeLike |
| 4 | Zombie, Zombie_Boss, Chuchu, Keese, Wizzrobe |
| 5 | Treant, Toby, Zonau_Robot (both passes), Zonau_Golem, Bokoblin_Archer |
| 6 | the specials (`-Cases all`) |

## What PASS means

**Every family**, from check.py and sync_audit.py, by survey.ps1's own verdict:
- no counted finding of the family's names, including:
  - drawn-pose (per frame, p95 at most 0.15 m, at the copy's own per-second delay);
  - part-owner, parts-count, parts-double, part-stuck and parts-shown;
  - the rider and board checks;
  - the owner's and the copy's clip steadiness;
  - arming and blows, missing and doubled enemies;
- sync_audit with no mismatch of loot, weather state or the Links' hands;
- the fight exercised: each game's Link landed at least 2 blows on the family, and the family at least 1 on a Link.
  Short of that, NOT JUDGED, never PASS.

**By family**, beyond that:

| Family | Also needed | Not judged when |
|---|---|---|
| Bokoblin, Bokoblin_Bone, Moriblin_Bone, Golem_Little, Chuchu, Keese, Toby | one death of the family seen in both games (`dies`) | none died |
| Bokoblin_Boss | the Boss's drawn pose (its horn hand, ReservedBossOrderType stated) | |
| Lynel, Zonau_Robot | both passes: the distance hand-over off, and on | |
| Golem, Golem_Fort | no parts finding on the arms; the fort's riders and boards on their decks; the weak point keyed by its Talus (`en: rel: ... WeakPoint`) | |
| Sandworm | the drawn pose at p95 0.15 m with the owner's pose streamed | the Molduga's two parked dive stretches are listed, not counted (PLAN, the Molduga) |
| LikeLike | standing: lag and stutter are not measured (`stands`) | |
| Zombie_Boss, Wizzrobe | each summon or bullet keyed by its relation (`en: rel:`), none in one game only | |
| Treant | each Evermean keyed by its Dummy (`holder slot Real`); no key twice in a frame record | |
| Toby | the AI's hide (perch) and the hit bodies followed (`ai hide`, `hit bodies` lines) | |
| Zonau_Golem | its form by the bound keys; a fused device fused on the copy (`attach: ... state 0 -> 4`) | no captain took a device |
| Sandworm, Zombie_Boss, Keese, Wizzrobe, Toby, Bokoblin_Archer | | the fight's blow counts: these fly, swim or shoot from a lookout (`nofight`) |

**Specials**, each by its proof (the move played in both games, or its log line):

| Special | Of | Proof |
|---|---|---|
| lynel-charge | Lynel | RushAttack in both games |
| horriblin-hang | Horablin | WaitRoof, Ceiling, Hanging or Roof in both |
| talus-ore | Golem | Damage or Down in both (a strike on the ore) |
| talus-throw | Golem | Throw_R, Throw_L or RepairArm in both; no parts finding. No RepairArm for up to 83 s comes inside the test's forcing: its forced throw (TOTK_COOP_TEST_VERB 40 to 110 s, 3 s in every 9) rewrites the owner's own requests, mostly BasicAttack; the repair (in Golem.action.Drawn) came once the forcing ended, in the owner's game and on main's exe alike (build/parts-talus, parts-talus2, talus-control in the parts-hang worktree). Inside the window A's AI never repaired in three runs and B's did in two (3 repairs); why is not read |
| likelike-swallow | Toby place | an Eat command past EatSearch, EatAttackStart and EatAttackFail, or Spit or Digest |
| weather-change | Bokoblin | the guest pinned to the host's rain (`weather: pinned to the host's`); no weather-state mismatch |
| molduga-bomb | Sandworm | Eat, InsideBomb, Confus or Down in both |
| evermean-death | Treant | the Dummy tombed (`part tomb:`); no Evermean or tree in one game only after |
| captain-device | Chuchu | a copy's fused device taking its owner's on or off (`device is on/off now, as its owner's`) |

## The summary

Per family and special: PASS, FAIL or NOT JUDGED, with the run's fps and frames over 33 ms. Each FAIL goes under its
cause row in history/PLAN.md ("The hand play's shared causes"), with the finding that placed it there:
- A: what the owner's game decides and does not state, so the copy's game decides it again or not at all;
- B: what an enemy holds, reserves or wakes, treated as an enemy or object of its own;
- C: the owner's game sparing work on what its own player does not attend to;
- D: a take-over's restores, which the distance hand-over makes many;
- E: a check comparing what is sent, not what is drawn.
