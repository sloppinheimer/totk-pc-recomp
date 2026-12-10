// coop_test_spawn.c: what it gives other files.
#pragma once
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_test_spawn_again(void);
void coop_test_spawn_tick(Cpu *c);
uint64_t coop_spawn_test_foe(void);

#ifdef __cplusplus
}
#endif
