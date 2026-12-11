// coop_blast.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int blast_make(Cpu *c, const char *name, const float pos[3], int made, int delay);
int blast_theirs(uint64_t a, const char *nm, const float p[3]);
void blast_tick(Cpu *c);
void bomb_test(Cpu *c);
void hold_test(Cpu *c);

int coop_players_blast_others(uint64_t src);
void coop_players_hold_calc(Cpu *c, uint64_t actor);

#ifdef __cplusplus
}
#endif
