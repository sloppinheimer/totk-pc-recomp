// coop_world.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

// A controller's input fields (controller layout in re-notes): Switch buttons (input_map.h B_*) and sticks -1..1.
// prev and held carry the previous frame's mask and the per-bit hold counters for this controller.
// The shared world (coop_world.c): every actor the per-actor calc updates, and the per-frame sync.
void coop_actor_seen(uint64_t actor);
uint32_t coop_world_name_hash(uint64_t a);
void coop_actors_live(void (*fn)(uint64_t actor, void *arg), void *arg);
// re-notes "The hit's mark on the device": +0x1a4 state, +0x1c8 the attacker's id, +0x1d0 flags, +0x1d8 type, +0x1dc
// power, +0x1fc the hit place) for this Link and each co-op Link, logged when +0x1a4 turns nonzero, with the life: what
// an enemy's hit leaves on a frozen proxy (its update, which takes the record, does not run) against this Link's.
// -1 when it has no life component
// -1 with no life component)
// an actor's life points, -1 without a life component
int coop_life_of(uint64_t a);
void coop_set_life(uint64_t a, int v);
void coop_end_life(Cpu *c, uint64_t a, int life);   // life to 0, or the death request (kind 16) where it has none (life < 0)
void coop_set_off(Cpu *c, uint64_t a, const char *name, int life);   // a Zonai device by its death of kind 8, else coop_end_life
int coop_life_max_of(uint64_t a);
// the key of an actor placed nowhere
uint32_t coop_world_enemy_key(const char *name, const float home[3]);
// an actor of the map's placement
// (a placed weapon of the name of one in a Link's hand is watched as any other is: gear_loose)
int coop_actor_placed(uint64_t a);
// an actor's key (an enemy's, a placed one's)
uint32_t coop_world_actor_key(uint64_t a, const char *name, const float home[3]);
// the actor ran its calc in the last second
int coop_world_live_now(uint64_t a);
void coop_actors_keyed(void (*fn)(uint64_t actor, const char *name, uint32_t key, int first, void *arg), void *arg);
void coop_actors_recent(void (*fn)(uint64_t actor, const char *name, uint32_t key, void *arg), void *arg);
// every actor of the reference pool
void coop_actors_all(void (*fn)(uint64_t actor, const char *name, uint32_t key, void *arg), void *arg);
void coop_actors_recent_st(int lo, void (*fn)(uint64_t actor, const char *name, uint32_t key, int st, void *arg), void *arg);
// (the key coop_actors_all gives)
uint32_t coop_actor_world_key(uint64_t a);
int coop_enemy_within(const float p[3], float m);
// every live enemy here, as last listed
#define COOP_WORLD_ENEMIES_MAX 512
// The live enemies' list, made again each frame (at most COOP_WORLD_ENEMIES_MAX): how many, and the i-th
int coop_world_enemy_n(void);
uint64_t coop_world_enemy_at(int i);
int coop_is_skeleton(uint64_t s);
// coop_world.c: a Link's path from the actor to its body skeleton, and the skeleton test.
extern const uint32_t coop_skel_path[8];

int coop_is_coop_life(uint64_t comp);
// (this Link as the checker's record names it, coop_check.c link_ident)
extern uint64_t coop_world_me;
void coop_world_tick(Cpu *c, uint64_t me);

#ifdef __cplusplus
}
#endif
