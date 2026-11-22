// Co-op: the enemy sync's entry hooks. coop_hooks.h COOP_HOOKED_EN registers the game functions the enemy sync uses,
// and coop_spawn.c coop_hook sends each call to coop_enemy_hook; the actor's calc (main+0x41bb20) and the action
// request (main+0x50ad74), which other co-op code hooks too, come through coop_enemy_shared first.
#include <stdint.h>

#include "coop_enemy.h"

int coop_enemy_calc(Cpu *c);   // coop_enemy.c

// The actor's calc and the action request. Nonzero: the function is not run.
int coop_enemy_shared(Cpu *c, uint64_t off) {
    if (!coop_enemy_new()) return 0;
    if (off == 0x41bb20) {
        coop_enemy_calc(c);
        return 0;
    }
    return en_copy_hook(c, off);
}

// Every other hook of COOP_HOOKED_EN. Nonzero: the function is not run.
int coop_enemy_hook(Cpu *c, uint64_t off) {
    // (the model's push and a shape's bone target: a streamed copy's pose goes into its records before its model phase's
    // own push, and its shapes' targets are measured; both hot, both let the function run. coop_enemy_pose.c, R69)
    if (off == 0x24cc30) { int en_pose_push(Cpu *c); return en_pose_push(c); }
    if (off == 0x469ba0) { int en_pose_target(Cpu *c); return en_pose_target(c); }
    // (a Shooter's shoot request: this Link's PlayerShockWave is noted for its stand-in elsewhere, whether or not the
    // enemy sync is on; coop_players.c, "The shockwave")
    if (off == 0x1bfbaa4) { void coop_players_shot_seen(Cpu *c); coop_players_shot_seen(c); }
    int r = coop_enemy_new() && en_copy_hook(c, off);
    if (off == 0x1bf20cc && !r) coop_check_arm(c);   // an attack armed, and the arm call runs: the mismatch checker's record (coop_check.c)
    if (off == 0x4f59ec && !r) { void coop_check_equip(Cpu *c); coop_check_equip(c); }   // a draw or put-away that runs (coop_check.c)
    if (off == 0x4f59ec && !r && coop_enemy_new()) { void en_dp_owner(Cpu *c); en_dp_owner(c); }   // the AI's own of an enemy run here, stated to its copies (coop_enemy_copy.c)
    return r;
}
