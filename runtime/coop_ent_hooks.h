// coop_ent_hooks.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int coop_phase0_hook(Cpu *c, uint64_t addr);
void coop_ent_seq_calc(Cpu *c);
void coop_ent_tick(Cpu *c, uint64_t me);
int coop_ab_force_inert(void);

#ifdef __cplusplus
}
#endif
