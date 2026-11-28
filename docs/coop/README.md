# Co-op: where things are, and the rules for keeping them

Read this before any co-op work. It is short on purpose: one page says what is planned, two say how the code works
now, one folder holds what is known about the game.

## The documents

| Document | What it is | Who keeps it current |
|---|---|---|
| [PLAN.md](PLAN.md) | The plan: why, how the work runs, where each area stands, the tester's decisions, the open items and risks. Short on purpose. If something is not on it, it is not the plan. | The lead, at every batch |
| [plan-steps.md](plan-steps.md) | The plan's steps 0 to 6, each with its gate and pass | Every change that starts, finishes or changes a step |
| [work-log.md](work-log.md) | The builders' dated write-ups of 2026-11-20 to 2026-11-24 (the suppressions to convert, the hand-play fixes), moved out of PLAN.md. History | Nobody: new write-ups go to a topic page |
| [enemy-sync.md](enemy-sync.md) | How the enemy sync works now, from the code | Every change to `runtime/coop_enemy*.c` and what it calls |
| [entity-sync.md](entity-sync.md) | How the contraption (entity) sync works now, from the code | Every change to `runtime/coop_ent*.c`, `coop_ctn.c` |
| [facts/](facts/README.md) | What is known about the game itself: addresses, structures, measured behaviour | Every new reading or measurement of the game |
| [playing.md](playing.md) | How to play co-op | Every change a player would notice |
| [character-mods.md](character-mods.md) | Character mods in co-op | Changes to `coop_chars.c` and `tools/coop/charmod.py` |
| [fork-differences.md](fork-differences.md) | Every line the co-op adds to upstream files, and why | Every such line added or removed |

Topic pages: one area's reading, design and proof, kept by the builder who works on it, with one line in PLAN.md.

| Document | What it is |
|---|---|
| [census.md](census.md) | The census: every actor, effect and sound one game made near the Links, paired against the other game's |
| [move-tour.md](move-tour.md) | The move tour: each family's enemy performs every attack in a scripted pair, so the census covers every move |
| [move-tour-findings.md](move-tour-findings.md) | Every finding of the move tour by family, with its owner; builders mark rows fixed or ruled out |
| [survey-gate.md](survey-gate.md) | The survey gate before a play: every family at its place on the build the tester will play |
| [survey-coverage.md](survey-coverage.md) | Enemy kinds no survey place covers: every `Enemy_*` pack matched against the survey's families |
| [one-roll.md](one-roll.md) | Ambient spawns and items rolled once, by one game, and announced |
| [world-spawners.md](world-spawners.md) | Every system that makes things in the world on its own (scene managers, the world manager), and which ones the sync doesn't cover, ranked |
| [shot-targets.md](shot-targets.md) | A copy's replayed shot gets its owner's target (the King Gleeok's ice pillars) |
| [drops-and-handover-effects.md](drops-and-handover-effects.md) | A dropped weapon made once and shown in both games, and effects at a change of owner |
| [dragons.md](dragons.md) | The sky dragons shared between games |
| [map-markers.md](map-markers.md) | The other player's map and minimap markers, by layer |
| [puzzles-and-shrines.md](puzzles-and-shrines.md) | Korok puzzles and shrines: what they are built from, what we sync, and the build plan |
| [story-moments.md](story-moments.md) | The other player in a conversation, a cutscene, a lift or a launch: what its stand-in does, and what to read |
| [boss-fights.md](boss-fights.md) | The story's big fights (temple bosses, Gloom, Phantom Ganons, Ganondorf, the Demon Dragon): what the sync covers, gaps ranked |
| [two-player-fight.md](two-player-fight.md) | How an enemy chooses its target, why it fought only its own game's Link, and the change that lets it fight both players |
| [internet-play.md](internet-play.md) | Two games over a simulated internet link (80 and 150 ms round trip, jitter, loss): the figures, and the reliable channel's fix for a lost message |
| [sages.md](sages.md) | The other player's Sages: what the other game shows of them and of their abilities, and what to read |
| [follow-mode.md](follow-mode.md) | One gamepad and two games on one PC kept together (`play_two.ps1 -Follow`): the follower's camera at the leader's yaw, its Link on the leader's; the design and the measurement |

## Rules

1. **No new plan, spec, audit or punch-list files.** The plan is PLAN.md; how something works goes in the how-it-works
   page of its area, written from the code; facts about the game go in facts/. An area's reading, design and proof go
   in its topic page (above), listed in this README the day it is made, with one line in PLAN.md. Nothing is
   appended to PLAN.md as a running log.
2. **The code is the truth.** A how-it-works page describes the code as it is; a change to the code changes the page
   in the same commit. When a page and the code disagree, the code wins and the page is fixed.
3. **Facts are about the game, marked and sourced** (facts/README.md). A reading that corrects an older one replaces
   it and says so.
4. **A test passes on what both games show**, not on what the sync logs about itself (PLAN.md, "Rules for this
   work"). A report says what was checked, what was not, and why.
5. **Co-op code stays in co-op files.** Upstream files get one-line calls or includes, each listed in
   fork-differences.md.
6. **No test settings without a script that uses them.** A `TOTK_COOP_TEST_*` setting is added with the script that
   sets it and removed when the script goes. Records and periodic measurements run only with `TOTK_COOP_DEBUG=1`.
7. **What another game sends is checked where it is received**: who sent it (the game that owns what it is about),
   what it names (only names that may be made or deleted on another game's word) and its numbers (finite, in range,
   counts within the bytes received). A sender's filter is not a check: another game may be modified or broken, and
   a hosted session can be reached from the internet. `python tests/coop_static_check.py` runs with every co-op change.
