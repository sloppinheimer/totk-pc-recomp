// coop_enemy_zstuck.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

extern _Atomic int coop_zstuck_any;
// a Gibdo's stuck items, told
void en_zstuck_owned(uint64_t actor, EnCell *m);
int en_zstuck_held(int cell, uint64_t actor);
int en_zstuck_msg(const CoopCtrMsg *m);
void en_zstuck_frame(Cpu *c);
void en_zstuck_end_hold(Cpu *c, uint64_t actor, EnCell *m);
void en_zstuck_copy(Cpu *c, uint64_t actor, EnCell *m);
void en_zstuck_sweep(Cpu *c);
void en_zstuck_tick(Cpu *c, uint64_t node);

#ifdef __cplusplus
}
#endif
