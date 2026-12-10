// coop_hitchan.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

// the HIT channel's packets to their syncs, then the spawn sync's tick
void coop_hitchan_tick(Cpu *c, uint64_t me);

#ifdef __cplusplus
}
#endif
