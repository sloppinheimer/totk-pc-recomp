// coop_star.c: what it gives other files.
#pragma once
#define COOP_STAR_NAME "FldObj_ShootingStar"   // the shooting star (the actor coop_star.c follows)
#include <stdint.h>
#include "coop_ctr.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_star_deleted(uint64_t a, uint32_t reason, int ours);
void coop_star_dropped(uint64_t a, uint32_t n);
void coop_star_taken_over(uint64_t a);
void coop_star_object(uint64_t o);
void coop_star_death(uint64_t a, uint32_t kind);
int coop_star_msg(const CoopCtrMsg *m);
void coop_star_burst(int id);
void coop_star_tick(Cpu *c);

#ifdef __cplusplus
}
#endif
