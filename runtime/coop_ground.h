// coop_ground.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_world_int.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void ground_take(const GroundPacket *p, int n, int from);
int coop_ground_hook(Cpu *c, uint64_t off);
void wave_take(const WavePacket *p, int n, int from);
void coop_ground_tap(uint64_t node, uint64_t actor);
void ground_tick(Cpu *c, uint64_t me);

#ifdef __cplusplus
}
#endif
