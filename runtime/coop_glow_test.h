// coop_glow_test.c: the test of the held object's green glow (TOTK_COOP_TEST_GLOW).
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_glow_part(Cpu *c, uint64_t part);   // (coop_spawn.c beam_hook: after this Link's part was drawn, under the beam's lock)
void coop_glow_tick(Cpu *c);                  // (coop_ent_hooks.c coop_ent_tick)

#ifdef __cplusplus
}
#endif
