# Co-op: where it is

Two copies of the game, one per player, joined over the network. Each player sees the other's Link, and both share one
world: enemies, animals, objects and weather.

## The one idea

One game **owns** each thing (an enemy, a horse, a contraption) and runs it for real. Every other game shows a **copy**
that follows what the owner sends. Whatever touches the shared world (a death, a drop, an explosion) happens only in
the owner's game and is sent to the rest. When a player gets closer, ownership can move to that player's game.

Each area's how-it-works page has the details: [enemy-sync.md](enemy-sync.md), [entity-sync.md](entity-sync.md) (contraptions).

## What works (as built)

- **Joining:** two games join on one PC or over the internet (tested at 150 ms lag).
- **The other player:** the other Link is shown with its gear, animations, effects and sounds, and on the map.
- **Enemies:** one game runs each fight and the other shows it, including bosses and their phases.
- **Animals:** horses, dragons, birds, fish and insects are one world.
- **Objects:** objects that are moved, cut down or destroyed stay that way in both games. Contraptions, Ultrahand and
  glue are synced too.
- **World:** weather, time of day, fire, ice and lightning are shared.

The tester last played stops 1 to 12 (2026-11-30). Nothing built since has been played. Some of it passed scripted
runs; much of it was only built and read.

## What the tester noticed is broken

*(Empty. Filled from the tester's next play, in their words. Something goes here only when a player would notice it.)*

## Next

1. The tester plays the current build. Anything that looks wrong goes on the list above.
2. Fix that list, one item at a time, each seen in the next play.
3. Later, if the tester wants: see whether the owner/copy code can become one mechanism driven by small per-kind
   tables, instead of a hand-written path for each enemy family and object.

## Where the old lists went

The old plan, with its 276 rows of "Known gaps", its decisions and the enemy message numbers, is
[history/PLAN.md](history/PLAN.md); the last build list is [history/build-list.md](history/build-list.md). They are not
a to-do list. Look one up when a new bug looks familiar; code comments still cite their rows by id.
