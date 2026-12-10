// Co-op: the actor-blackboard keys a take-over carries (coop_enemy_mode.c), as tools/coop_mode_keys.py reads them from
// the RomFS at each install into build/<version>/coop_mode_keys.inc. Compiled per install, as romfs.c is
// (tools/build_game.py INSTALL_SIDE): the keys are the game's data, never part of the shipped library.
#include <stddef.h>

#include "coop_enemy.h"
#include "coop_mode_keys.h"

const CoopModeKey coop_mode_keys[] = {
#include "coop_mode_keys.inc"
    {NULL, 0}};
const int coop_mode_keys_n = (int)(sizeof coop_mode_keys / sizeof *coop_mode_keys) - 1;
