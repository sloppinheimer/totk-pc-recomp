// coop_lightroot.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int coop_lightroot_take(const void *data, int n, int from);
void coop_lightroot_phase0(Cpu *c);

#ifdef __cplusplus
}
#endif
