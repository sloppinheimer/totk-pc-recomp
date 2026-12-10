// coop_enemy_hitfx.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

uint64_t en_contact_attacker(uint64_t entry);
void en_hitfx_strikers(uint64_t dc);
int en_hitfx_hook(Cpu *c);
void en_hitfx_phase0(Cpu *c);
int en_hitfx_msg(const CoopCtrMsg *msg, int from);

#ifdef __cplusplus
}
#endif
