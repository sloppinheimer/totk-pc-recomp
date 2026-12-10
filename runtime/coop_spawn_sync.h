// coop_spawn_sync.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_world_int.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

// The sync of enemies made at run time (coop_spawn_sync.c).
// 0: not an actor the spawn sync announced or made
uint32_t coop_world_spawn_key(uint64_t a);
void coop_spawn_key_child(uint64_t a, uint32_t key);
void spawn_tick(Cpu *c);
void spawn_take(Cpu *c, const SpawnPacket *sp, int from);
void coop_actor_created(uint64_t a);
// an enemy marked created goes to the spawn sync
int coop_spawn_at_mark_on(void);
void coop_actor_marked(uint64_t a);
int coop_spawn_made_here(uint32_t key);
int coop_spawn_is_test_foe(uint64_t a);
int coop_spawn_sent_here(uint32_t key);
int coop_spawn_made_for_other(uint64_t actor);
void coop_spawn_sync_alone(Cpu *c);
int coop_spawn_remake(uint32_t key, const char *name, const float pos[3], const float rot[9], int from);

#ifdef __cplusplus
}
#endif
