// coop_test_spawn.c: what it gives other files.
#pragma once
#include <stdatomic.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_test_spawn_again(void);
void coop_test_spawn_tick(Cpu *c);
extern float coop_test_spawn_pt[8][3];   // (the test spawns' places, coop_test_spawn_n of them)
extern _Atomic int coop_test_spawn_n;
uint64_t coop_spawn_test_foe(void);

#ifdef __cplusplus
}
#endif
