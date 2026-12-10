// coop_trace.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_trace_hit(uint64_t addr, Cpu *c);
void coop_trace_tick(uint64_t me);

#ifdef __cplusplus
}
#endif
