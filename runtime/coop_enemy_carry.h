// coop_enemy_carry.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_enemy.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_enemy_carry_tick(Cpu *c);
void en_carry_frame(int cell, const float pos[3], const float quat[4], int64_t T);
void en_carry_owner(Cpu *c, Enid id, uint64_t enemy, int cell);
void en_carry_copy(Cpu *c, int cell, Enid id, int owner_peer, uint64_t enemy);
int coop_carry_held_run_here(uint64_t a);
void en_carry_held_refill(void);
int coop_enemy_carry_probe(uint64_t enemy, int cell, float out[12]);

#ifdef __cplusplus
}
#endif
