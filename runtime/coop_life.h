// coop_life.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_life_free_confirm(int on);
uint64_t coop_life_ability(void);
void coop_life_death_allow(int on);
int coop_life_hook(Cpu *c, uint64_t addr);
int coop_life_v3(Cpu *c, uint64_t off);
int coop_life_veto(Cpu *c);
void coop_life_veto_rebuild(Cpu *c, const uint64_t *parts, int nparts, const uint64_t *driven, int ndriven, const uint64_t *moving, int nmoving);
// contacts of this Link with a stand-in refused, follow mode)
uint32_t coop_life_veto_follow_count(void);
// in an order every game has the same
int coop_life_entity_bodies(Cpu *c, uint64_t actor, uint64_t *out, int max);
int coop_life_bodies(Cpu *c, uint64_t actor, uint64_t *out, int max);
void coop_life_veto_ghost_drop(uint64_t actor);
uint32_t coop_life_veto_ghost_count(void);

#ifdef __cplusplus
}
#endif
