// coop_spawn_sync.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_net.h"   // (COOP_HIT_MAX)
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SPAWN_KIND 0x5053   // "SP"
#define SPAWN_GONE 0x4753   // "SG"
#define SPAWN_ACK 0x4153    // "SA": a SPAWN or SPAWN_GONE taken (its kind in .to, its key in .key): coop_spawn_sync.c sp_out
typedef struct { uint32_t key, to, kind, pad; char name[48]; float pos[3], rot[9]; } SpawnPacket;
_Static_assert(sizeof(SpawnPacket) <= COOP_HIT_MAX, "SpawnPacket fits a HIT packet");


// The sync of enemies made at run time (coop_spawn_sync.c).
// 0: not an actor the spawn sync announced or made
uint32_t coop_world_spawn_key(uint64_t a);
void coop_spawn_key_child(uint64_t a, uint32_t key);
void spawn_tick(Cpu *c);
void spawn_take(Cpu *c, const SpawnPacket *sp, int from);
void coop_actor_created(uint64_t a);
// an enemy marked created goes to the spawn sync
void coop_actor_marked(uint64_t a);
int coop_spawn_made_here(uint32_t key);
int coop_spawn_is_test_foe(uint64_t a);
int coop_spawn_made_for_other(uint64_t actor);
void coop_spawn_sync_alone(Cpu *c);
int coop_spawn_remake(uint32_t key, const char *name, const float pos[3], const float rot[9], int from);

#ifdef __cplusplus
}
#endif
