// coop_enemy_swarm.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_enemy.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

// (held by a Gloom hand here: the seat places it, coop_enemy_swarm.c)
int coop_swarm_holds_standin(uint64_t actor);
int en_swarm_hold_hook(Cpu *c, uint64_t off);
int en_swarm_rumble_hook(Cpu *c);
void en_swarm_getoff_seen(Cpu *c, uint64_t off);
void coop_swarm_hand_tick(Cpu *c, uint64_t hand, EnCell *m);
void coop_swarm_held_phase0(Cpu *c);
int en_swarm_react_hook(Cpu *c);
void en_swarm_pick_seen(Cpu *c);
int coop_swarm_contact_drop(uint64_t attacker, uint8_t f1b2);
int en_swarm_eaten_hook(Cpu *c);
// (held by a Gloom hand, its body dynamic: coop_enemy_swarm.c)
int coop_swarm_held_dynamic(uint64_t actor);
int coop_swarm_keep_through_stand(const char *name);
int coop_swarm_word_held(const char *name);
int coop_swarm_held_frames(void);
int coop_swarm_holding(void);

int coop_swarm_hands(uint64_t comps, uint64_t *out, int max);
// The Gloom Hands in the enemy sync (from coop_enemy_copy.c's reader, phases and copies)
int en_swarm_msg(const CoopCtrMsg *m);
void en_swarm_follow(Cpu *c, uint64_t actor, EnCell *m);
void en_swarm_hands_phase0(void);
int8_t en_swarm_state_of(uint64_t actor, const char *name);
void en_swarm_hand_tinfo(Cpu *c, uint64_t hand, EnCell *m);

#ifdef __cplusplus
}
#endif
