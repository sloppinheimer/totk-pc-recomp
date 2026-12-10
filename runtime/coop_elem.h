// coop_elem.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

// another game's lightning strike, shown here
int coop_elem_shown_strike(uint64_t actor);
// the storm rolled once (another game holds its storm strikes for this one only when this is set: this game syncs storms and its own weather is a thunderstorm)
int coop_storm_on(void);
int coop_elem_hot_recently(uint64_t actor);
int coop_elem_hook(Cpu *c, uint64_t off);
int coop_elem_held_burnt(uint64_t standin, int k);
void coop_elem_phase0(Cpu *c);

#ifdef __cplusplus
}
#endif
