# The map markers by layer

Moved out of [history/PLAN.md](history/PLAN.md) whole, since history/PLAN.md was then at the content check's size limit (2026-11-24; it is short again since 2026-11-25).

## The map markers by layer (the tester's design, 2026-11-24; the moblin builder)

The other players' markers on the map and the HUD minimap (runtime/coop_markers.c, ui/coop_markers.cpp) showed every
player on every layer alike. Now a player on another layer than the one shown is drawn dimmed (two fifths of the
alpha), with a small arrow toward that player's layer (the sky above the surface above the Depths); on its own layer
as before.
- *Which layer shows* is the T pane of Pa_Map_00 that shows: N_GroundT_00, N_UndergroundT_00 or N_SkyT_00, set by the
  game on the map and on the minimap alike [read: the markers' own pane walk].
- *Which layer a player is in* is the game's own answer, not a height cut: the minimap is the map in its MiniMap pose,
  centred on the Link, and shows the layer the game puts its Link in [seen in our logs: "the minimap shows (depths
  layer)" with the Link at the Depths places, -3170 -3516; "(sky layer)" on the Great Sky Island, 800 1443]. So each
  game states its own Link's layer as its minimap last showed it, in NetState flags bits 15..16 (0 not known, 1 the
  surface, 2 the Depths, 3 the sky: no size change), and the others draw by that. A player whose layer is not known
  yet is drawn as before.
- *The game's heights*, read on the way and not used: WorldMgr/WorldParam/MainField.game__wm__WorldParam (the Bootup
  pack) sets SkyMargin 150 and UndergroundHeight -40; SkyHeight and UndergroundMargin take the code's defaults (not
  read). The world manager loads it (main+0x68b830, [manager+0xd8] the resource); the fields' offsets are in its
  reflection main+0x745584.
- Each change of this Link's layer and of a player's is logged with a count. Built, not run: the tester judges it in
  play.
