// coop_enemy_physfx.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void en_physfx_phase0(Cpu *c);
int coop_physfx_emit(Cpu *c);
int coop_physfx_msg(const CoopCtrMsg *msg);

#ifdef __cplusplus
}
#endif
