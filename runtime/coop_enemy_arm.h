// coop_enemy_arm.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "cpu.h"
#include "simd.h"

#ifdef __cplusplus
extern "C" {
#endif

int en_arm_hook(Cpu *c, uint64_t off);
void en_arm_precalc(Cpu *c, uint64_t actor, EnCell *m, int queue);
void en_arm_cell_reset(int cell);
void coop_enemy_arm_flush(void);
void en_arms_cell_reset(int cell);
void en_arm_stream_owner(int cell, Enid id);
void en_arm_stream_copy(int cell, Enid id, int owner_peer, int64_t T);
int en_arm_msg(const CoopCtrMsg *m);
void en_arm_read(uint64_t actor, uint8_t out[2]);
int en_sweep_hook(Cpu *c, uint64_t off);
int en_sweep_msg(const CoopCtrMsg *m);
void en_sweep_guard(Cpu *c, uint64_t actor, EnCell *m);
void en_sweep_precalc(Cpu *c, uint64_t actor, EnCell *m);
void en_sweep_state(uint64_t actor, const char *name, EnState *s);

#ifdef __cplusplus
}
#endif
