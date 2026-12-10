// coop_chest.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_net.h"
#include "coop_state.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int coop_chest_known(int owner, uint32_t id);
int coop_chest_create(Cpu *c, int owner, uint32_t id, const char *name, const float pos[3], const float rot[9], uint8_t *handle);
// A chest an enemy dropped (coop_chest.c): sent as its other drops are, made in the other games with its owner's
// instance list once its record is in, and opened once. Map chests stay each player's own (prop_skip's "TBox_").
int coop_chest_name(const char *nm);
void coop_chest_own(uint64_t a, uint32_t id);
void coop_chest_move(int owner, uint32_t id, int to_owner, uint32_t to_id);
void coop_chest_copy_made(int owner, uint32_t id, uint64_t a);
void coop_chest_receive(Cpu *c, const CoopObj *o, int from);
void coop_chest_tick(Cpu *c);

#ifdef __cplusplus
}
#endif
