// coop_disguise.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int coop_disguise_ghosts(uint64_t *out, int max);
void coop_disguise_tick(Cpu *c);

#ifdef __cplusplus
}
#endif
