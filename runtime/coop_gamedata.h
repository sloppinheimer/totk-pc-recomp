// coop_gamedata.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int coop_gamedata_event_bool(Cpu *c, uint64_t addr);
// 1 when the packet was its own
int coop_gamedata_take(const void *data, int n, int from);
void coop_gamedata_calc(uint64_t gmd, uint64_t me);

#ifdef __cplusplus
}
#endif
