// coop_ent_id.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_ent_creating(int on);
// a block the ice manager made
int coop_ent_ice_made(uint64_t a, const char *nm);
int coop_ent_ice_unsent(void);
void coop_ent_test_mint(uint64_t actor);
int coop_ent_delete_hook(Cpu *c, uint64_t addr, int watched);   // (watched: a placed object's request whose answer coop_destroys.c wants)
int coop_ent_delete_placed_again(void);   // (1 at the second entry of a placed object's request that hook ran: return at once)
void coop_ent_death_seen(uint64_t actor, uint32_t kind);
// posted for a non-zero edge only
void coop_ent_glue_made(uint64_t ba, uint64_t bb, uint64_t edge);
void coop_ent_structure_event(void);
void coop_ent_grab_seen(uint64_t spr, uint64_t holder);
void coop_ent_toggle_seen(uint64_t actor, int want);
void coop_ent_switch_seen(uint64_t actor, uint8_t bits);
int coop_ent_hook(Cpu *c, uint64_t addr);
// the object mirror frees its rows for an actor, on its own tick
void ent_mirror_forget(uint64_t actor);
// S 4.4: an end of a glue that is no entity yet
void ent_enter_glued(Cpu *c, uint64_t actor);
// from the co-op tick: what the object mirror knows of an actor
void coop_ent_mirror_tick(void);
// identity and the hooks' events
void ent_ring_events(Cpu *c);
void ent_creates(Cpu *c);

#ifdef __cplusplus
}
#endif
