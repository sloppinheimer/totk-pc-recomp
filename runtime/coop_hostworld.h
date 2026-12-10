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
void coop_hostworld_follow(Cpu *c, int have_host, int host_far, float host_time, int32_t host_weather, const NetState *host_st);
void coop_hostworld_audit(FILE *f);
float day_seconds(void);
// the EquipmentUser slots they are (coop_players.c)
int coop_weather_now(void);

#ifdef __cplusplus
}
#endif
