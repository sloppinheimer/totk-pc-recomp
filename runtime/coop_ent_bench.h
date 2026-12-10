// coop_ent_bench.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

// the entities and the devices that are none
void coop_ent_audit(FILE *f);
void coop_ent_bench_tick(Cpu *c, uint64_t me);

#ifdef __cplusplus
}
#endif
