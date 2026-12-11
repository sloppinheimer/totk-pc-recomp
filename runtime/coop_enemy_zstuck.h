// coop_enemy_zstuck.c: what it gives other files.
#pragma once
#include <stdatomic.h>
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

extern _Atomic int coop_zstuck_any;   // (read through en_zstuck_node)
// a Gibdo's stuck items, told
void en_zstuck_owned(uint64_t actor, EnCell *m);
int en_zstuck_held(int cell, uint64_t actor);
int en_zstuck_msg(const CoopCtrMsg *m);
void en_zstuck_frame(Cpu *c);
void en_zstuck_end_hold(Cpu *c, uint64_t actor, EnCell *m);
void en_zstuck_copy(Cpu *c, uint64_t actor, EnCell *m);
void en_zstuck_sweep(Cpu *c);
void en_zstuck_node_tick(Cpu *c);
// Each node's tick (coop_enemy_copy.c en_copy_hook, main+0x1920, x0 the node): a Gibdo's ExecuteZombieStuckWeapon
// node is looked at, the class test made only once a Gibdo is known here (it runs for every node of every actor).
static inline void en_zstuck_node(Cpu *c) {
    if (atomic_load_explicit(&coop_zstuck_any, memory_order_relaxed)) en_zstuck_node_tick(c);
}

#ifdef __cplusplus
}
#endif
