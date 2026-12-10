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
int coop_swarm_me_seated(void);
int me_left_of(uint64_t hand);
void coop_swarm_hand_tick(Cpu *c, uint64_t hand, EnCell *m);
int coop_swarm_held_on(void);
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

#ifdef __cplusplus
}
#endif
