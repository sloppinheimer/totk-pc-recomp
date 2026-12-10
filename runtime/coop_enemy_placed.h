// coop_enemy_placed.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int en_placed_forced(uint64_t hash);
void en_placed_guarded(void);
int en_placed_ask_hook(Cpu *c);
int en_placed_rejudge_hook(Cpu *c);
void en_placed_phase0(void);

#ifdef __cplusplus
}
#endif
