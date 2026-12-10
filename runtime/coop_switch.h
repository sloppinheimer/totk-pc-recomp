// coop_switch.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_switch_node(uint64_t node);
int coop_switch_set_hook(Cpu *c);
int coop_switch_take(const void *data, int n, int from);
void coop_switch_plates_send(const uint64_t *hash, int n);
void coop_switch_phase0(Cpu *c);

#ifdef __cplusplus
}
#endif
