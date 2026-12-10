// coop_enemy_flock.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_enemy.h"
#include "cpu.h"
#include "simd.h"

#ifdef __cplusplus
extern "C" {
#endif

int en_flock_owner(Cpu *c, Enid id, uint64_t actor, int cell, int animal, int due);
void en_flock_copy(int cell, Enid id, int owner_peer, int64_t T);
void en_flock_write(Cpu *c, uint64_t actor, int cell);
int coop_enemy_flock_probe(Cpu *c, uint64_t actor, float out[12], uint32_t *cmd_hash);

#ifdef __cplusplus
}
#endif
