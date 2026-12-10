// coop_enemy_hooks.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int coop_enemy_hook(Cpu *c, uint64_t off);
int coop_enemy_shared(Cpu *c, uint64_t off);

#ifdef __cplusplus
}
#endif
