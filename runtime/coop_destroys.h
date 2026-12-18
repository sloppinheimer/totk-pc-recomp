// coop_destroys.c: what it gives other files.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "cpu.h"
#include "coop_ctr.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_players_tree_delete(uint64_t a, uint32_t reason, uint64_t ret);
int coop_players_placed_delete_watched(uint64_t a, uint32_t reason);   // (any thread: whether the delete request's answer is wanted)
void coop_players_placed_delete(uint64_t a, uint32_t reason);   // (any thread: a delete request the game accepted)
void coop_players_struck_by_mine(uint64_t a);
int coop_players_set_off_here(uint64_t a);
int coop_players_set_off_by(uint64_t a, uint64_t *tag);
int coop_players_gone_delete(Cpu *c, uint64_t a, const char *why);
void coop_gone_burst(int id);
int coop_gone_msg(const CoopCtrMsg *m);
void coop_players_broke(uint64_t a);
int coop_dkilled_has(uint64_t actor);   // an actor this game deleted itself, never told as destroyed

#ifdef __cplusplus
}
#endif
