// coop_ent_saved.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

// what stood here before the players met
void coop_ent_saved_tick(Cpu *c);
int ent_saved_hold(uint64_t actor, uint32_t gen);
int ent_saved_waits(void);
int ent_saved_told(void);
void ent_saved_pass(Cpu *c);

#ifdef __cplusplus
}
#endif
