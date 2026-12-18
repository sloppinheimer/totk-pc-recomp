// coop_standin_beam.c: what it gives other files (a Link's Ultrahand beam, drawn at its stand-in).
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_beam_drawn(uint64_t part, uint64_t ctx);   // (coop_spawn.c beam_hook: after this Link's draw, under the beam's lock)
void coop_beam_owner_tick(void);                     // (phase 0: this Link's beam sent)
void coop_beam_standins_tick(Cpu *c);                // (each players' tick: the stand-ins' beams drawn)

#ifdef __cplusplus
}
#endif
