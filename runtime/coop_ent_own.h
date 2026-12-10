// coop_ent_own.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_ent.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int ent_apply_owner(Ent *e, uint64_t owner, uint32_t epoch);
extern Req reqs[REQ_N];
// step 8: statements owed, POSE, APPLIED, INDEX, NEED
void own_send(Cpu *c);
int own_send_to(uint64_t inc, int type, int flags, const void *d, int len);
// S 5.1, 5.7: owner this game, stated at once
void own_claim(Ent **members, int n, const char *why);
// a statement is owed (peer -1: all)
void own_owe(Island *is, int peer);
void own_owe_ent(Ent *e, int peer);
// REQ to the owner (toggle, switch event)
void own_req(Ent *e, uint8_t kind, uint32_t value);
// the id of an open request on e's island, 0 none
uint32_t own_req_open_for(const Ent *e);
// this Link's Ultrahand took hold of e
void own_grab(Cpu *c, Ent *e);
// S 5.5: the refusal message; read back and resent
void own_end_hold(Cpu *c, Ent *e);
void own_end_ride(Cpu *c);
void own_grant(uint64_t asker, uint32_t id, uint64_t new_owner, Ent **mem, int n, uint32_t epoch, uint8_t kind);
void own_fused_tick(Cpu *c);
void own_death(Ent *e, uint8_t kind);
// one reliable message, at phase 0
void own_receive(Cpu *c, const CoopCtrMsg *m);
// POSE, APPLIED, INDEX (phase 0 step 1)
void own_slots(void);
void own_peer_events(void);
void own_timers(Cpu *c);
// S 5.8: an accepted unload of an owned entity
void own_unload(Cpu *c, Ent *e);
// step 7: TAKE for grabs and rides
void own_causes(Cpu *c);
// phase 0 reads the pause queue first
int own_pq_take(CoopCtrMsg *m);
// the net tick: pause queue, TAKE answers, repeats
void own_net(void);

#ifdef __cplusplus
}
#endif
