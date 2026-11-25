// What the files split out of coop_world.c share with it (docs/coop/enemy-sync.md B.28). Declarations only.
#ifndef COOP_WORLD_INT_H
#define COOP_WORLD_INT_H
#include <stdint.h>
#include <stdatomic.h>
#include "cpu.h"

int coop_player_actors(uint64_t *actors, int *net_ids, int max);   // coop_players.c
void coop_actors_all(void (*fn)(uint64_t actor, const char *name, uint32_t key, void *arg), void *arg);   // coop_world.c: every actor of the reference pool
uint32_t coop_world_actor_key(uint64_t a, const char *name, const float home[3]);   // coop_world.c: an actor's key (an enemy's, a placed one's)
int coop_world_live_now(uint64_t a);   // coop_world.c: the actor ran its calc in the last second

// The rotating ground (coop_ground.c).
#define GROUND_KIND 0x5247   // "GR"
#define GR_MAX 16
typedef struct { uint32_t key; float angle, speed; uint8_t on, inv, pad[2]; } GroundState;
typedef struct { uint32_t kind, n; GroundState g[GR_MAX]; } GroundPacket;
_Static_assert(sizeof(GroundPacket) <= COOP_HIT_MAX, "GroundPacket fits a HIT packet");
void ground_tick(Cpu *c, uint64_t me);
void ground_take(const GroundPacket *p, int n, int from);
// The swaying ground (GroundControlActor_WaveLoop, coop_ground.c "Swaying ground"): the host's six phases of each
#define WAVE_KIND 0x5657     // "WV"
#define WV_MAX 16
typedef struct { uint32_t key; float ph[6], factor; } WaveState;   // ph: the helper's +0x38..+0x4c (radians, 0..2 pi); factor: 0 paused
typedef struct { uint32_t kind, n; WaveState w[WV_MAX]; } WavePacket;
_Static_assert(sizeof(WavePacket) <= COOP_HIT_MAX, "WavePacket fits a HIT packet");
void wave_take(const WavePacket *p, int n, int from);

// The players' body poses and the stand-in (coop_standin_pose.c); the older enemy sync's bone packets use its numbers.
#define POSE_BONE 12   // bytes a bone takes in a pose packet
int16_t coop_pose_q16(float v, float scale);
void coop_pose_w_of(const float *m, float A[3][3], float t[3]);
int coop_pose_inv3(const float a[3][3], float o[3][3]);
float coop_pose_fk_error(const float (*w)[16], const float (*rec)[24], int i, int p);
void coop_puppet_tick(uint64_t me);
// coop_world.c: a Link's path from the actor to its body skeleton, and the skeleton test.
extern const uint32_t coop_skel_path[8];
int coop_is_skeleton(uint64_t s);

// A blow's contacts (coop_contact.c): the size of one contact record.
#define CONTACT_SZ 0x1c0
extern uint64_t coop_world_me;         // coop_world.c: this game's Link
uint32_t coop_world_enemy_key(const char *name, const float home[3]);   // coop_world.c: the key of an actor placed nowhere
uint32_t coop_world_name_hash(uint64_t a);                             // coop_world.c: an actor's name's hash
int coop_actor_placed(uint64_t a);                                      // coop_world.c: an actor of the map's placement
extern uint64_t coop_world_enemies[512];                                // coop_world.c: every live enemy here, as last listed
extern int coop_world_n_enemies;
int coop_life_of(uint64_t a);                                           // coop_world.c: an actor's life points, -1 without a life component

// The sync of enemies made at run time (coop_spawn_sync.c).
uint32_t coop_world_spawn_key(uint64_t a);   // 0: not an actor the spawn sync announced or made
#define SPAWN_KIND 0x5053   // "SP"
#define SPAWN_GONE 0x4753   // "SG"
#define SPAWN_ACK 0x4153    // "SA": a SPAWN or SPAWN_GONE taken (its kind in .to, its key in .key): coop_spawn_sync.c sp_out
typedef struct { uint32_t key, to, kind, pad; char name[48]; float pos[3], rot[9]; } SpawnPacket;
_Static_assert(sizeof(SpawnPacket) <= COOP_HIT_MAX, "SpawnPacket fits a HIT packet");
void spawn_tick(Cpu *c);
void spawn_take(Cpu *c, const SpawnPacket *sp, int from);

void coop_hitchan_tick(Cpu *c, uint64_t me);   // coop_hitchan.c: the HIT channel's packets to their syncs, then the spawn sync's tick

#endif
