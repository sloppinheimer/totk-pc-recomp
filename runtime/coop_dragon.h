// coop_dragon.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"
#include "simd.h"

#ifdef __cplusplus
extern "C" {
#endif

int coop_dragon_index(uint64_t a);
int coop_dragon_runs_here(int i);
// the game this game's dragon follows, 0 none
int coop_dragon_copy_peer(int i);
int coop_dragon_is(uint64_t a);
int coop_dragon_bind_name(const char *nm);
void coop_dragon_precalc(Cpu *c);
void coop_dragon_frame(Cpu *c, const int64_t *T, const int64_t *delay, const int *have_t);
int coop_dragon_ride_here(uint32_t *id, float p[3], float r[9]);
int coop_dragon_body_pose(uint32_t id, float p[3], float r[9]);
void coop_dragon_second(void);

#ifdef __cplusplus
}
#endif
