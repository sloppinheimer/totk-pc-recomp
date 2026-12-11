// coop_hostworld.c: what it gives other files.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include "coop_net.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_hostworld_put(Cpu *c, uint64_t me, NetState *st);
void coop_hostworld_follow(Cpu *c, const NetState *host_st, uint64_t me);   // host_st NULL: no host
void coop_hostworld_audit(FILE *f);
float day_seconds(void);
int coop_weather_now(void);   // the weather here, -1 while it is not known (unsure, or its read over 3 s old)
int coop_weather_raw(void);   // the weather as last read, whatever its age (the audit line)

#ifdef __cplusplus
}
#endif
