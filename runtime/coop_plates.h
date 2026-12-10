// coop_plates.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_plates_take(uint64_t hash);
void coop_plates_tick(Cpu *c);

#ifdef __cplusplus
}
#endif
