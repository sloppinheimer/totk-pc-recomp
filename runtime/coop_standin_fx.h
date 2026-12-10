// coop_standin_fx.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_net.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int coop_linkfx_emit(Cpu *c);
int coop_linkfx_msg(int from, int type, const void *d, int len);
void lfx_owner_tick(void);   // (phase 0: the user pointers the hook compares)
void lfx_standin_tick(Cpu *c);   // (each tick: the owners' events made and ended on their stand-ins)

void coop_standin_ew_reset(int i);
void coop_standin_ew_heard(int i, uint8_t earthwake, uint8_t as);
void ew_standin_tick(Cpu *c, int i);   // (each tick, a live stand-in: its owner's Earthwake played on it)
uint8_t ew_owner_tick(uint64_t me);    // (this Link's Earthwake state, for its NetState)
int ew_as_code(uint64_t me);           // (this Link's Doton AS command, for its NetState)
void probe_standin_shooter(int slot, uint64_t standin, uint64_t me);
uint64_t grave_of(uint64_t actor);     // (a Link's PlayerAttackGrave actor, 0 none)
uint64_t coop_players_ew_channel(void);
void coop_players_grave_msg(uint64_t channel, uint32_t id);

void coop_standin_wave_reset(int i);
void coop_standin_wave_heard(int i, const NetState *st);
void wave_standin_tick(Cpu *c, int i);   // (each tick, a live stand-in: its owner's shockwave shots played on it)
void wave_owner_tick(uint64_t me, NetState *st);   // (this Link's shots, into its NetState)
uint64_t wave_of(uint64_t actor);   // (a Link's PlayerShockWave actor, 0 none)
int coop_players_standin_shot(uint64_t a);
void coop_players_shot_seen(Cpu *c);

#ifdef __cplusplus
}
#endif
