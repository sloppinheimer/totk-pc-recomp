# Co-op: where things are, and the rules for keeping them

Read this before any co-op work. [PLAN.md](PLAN.md) says where the work stands and what is next, on one page.

## The documents

| Document | What it is |
|---|---|
| [PLAN.md](PLAN.md) | Where co-op stands, what the tester noticed is broken, and what is next. One page |
| [enemy-sync.md](enemy-sync.md) | How the enemy sync works, from the code |
| [entity-sync.md](entity-sync.md) | How the contraption (entity) sync works, from the code |
| [facts/](facts/README.md) | What is known about the game itself: addresses, structures, measured behaviour |
| [playing.md](playing.md) | How to play co-op |
| [character-mods.md](character-mods.md) | Character mods in co-op |
| [fork-differences.md](fork-differences.md) | Every line the co-op adds to upstream files, and why |
| [history/](history/) | The old plan and its 276 known gaps, the build lists, the steps, the work logs. Reference only |

Topic pages, kept as reference and not kept current (the code and its comments win where they differ):
[census.md](census.md), [move-tour.md](move-tour.md), [move-tour-findings.md](move-tour-findings.md),
[survey-gate.md](survey-gate.md), [survey-coverage.md](survey-coverage.md), [one-roll.md](one-roll.md),
[world-spawners.md](world-spawners.md), [shot-targets.md](shot-targets.md),
[drops-and-handover-effects.md](drops-and-handover-effects.md), [dragons.md](dragons.md), [map-markers.md](map-markers.md),
[puzzles-and-shrines.md](puzzles-and-shrines.md), [story-moments.md](story-moments.md), [boss-fights.md](boss-fights.md),
[two-player-fight.md](two-player-fight.md), [internet-play.md](internet-play.md), [sages.md](sages.md),
[follow-mode.md](follow-mode.md), [sky-drops.md](sky-drops.md), [plan-steps.md](plan-steps.md).

## Rules

Fewer rules, followed (the fresh start of 2026-12-11; the old ones are in history/PLAN.md).

1. **The tester's play decides what is broken.** Something goes on PLAN.md's list when a player would notice it, in
   plain words. The checkers and tours are tools for finding causes, not the judge.
2. **Read the game before writing code that depends on it**: facts/ first, then the research notes, then Ghidra. A new
   reading goes into facts/ in the same change.
3. **A fix is on, with no setting** (the tester, 2026-11-30). Not ready means not merged.
4. **Say only what was checked.** A report quotes the result it read: what passed, what failed first, what was not
   checked. The tester's "that works" closes an item.
5. **Fix by reading; run when reading can't answer**, and say what the run checks in one line. Runs take the shared
   GPU slot (`build\gpu-slot.ps1`) and builds go through `build\build-queue.ps1`.
6. **Co-op code stays in co-op files.** Upstream files get one-line calls or includes, each listed in
   fork-differences.md.
7. **What another game sends is checked where it is received**: who sent it (the game that owns what it is about),
   what it names (only names that may be made or deleted on another game's word) and its numbers (finite, in range,
   counts within the bytes received). A sender's filter is not a check: another game may be modified or broken, and
   a hosted session can be reached from the internet.
8. **No test setting without a script that uses it.** A `TOTK_COOP_*TEST_*` setting is added with the script that sets
   it and removed when the script goes.
9. **The code checks pass before a commit**: `python tests/coop_static_check.py`, `python tests/coop_units_check.py`
   and `python tools/check_content.py --staged`.
10. **Docs follow the code when an area is reworked.** In between, the code and its comments are the truth.
11. **Talking to the tester:** plain words, English enemy names, no row ids or check names.
