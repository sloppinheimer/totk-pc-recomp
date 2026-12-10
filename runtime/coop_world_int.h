// What the files split out of coop_world.c share with it (docs/coop/enemy-sync.md B.28). Declarations only.
#ifndef COOP_WORLD_INT_H
#define COOP_WORLD_INT_H
#include <stdint.h>
#include <stdatomic.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif


// The rotating ground (coop_ground.c).
#define GROUND_KIND 0x5247   // "GR"
#define GR_MAX 16
typedef struct { uint32_t key; float angle, speed; uint8_t on, inv, pad[2]; } GroundState;
typedef struct { uint32_t kind, n; GroundState g[GR_MAX]; } GroundPacket;
_Static_assert(sizeof(GroundPacket) <= COOP_HIT_MAX, "GroundPacket fits a HIT packet");
// The swaying ground (GroundControlActor_WaveLoop, coop_ground.c "Swaying ground"): the host's six phases of each
#define WAVE_KIND 0x5657     // "WV"
#define WV_MAX 16
typedef struct { uint32_t key; float ph[6], factor; } WaveState;   // ph: the helper's +0x38..+0x4c (radians, 0..2 pi); factor: 0 paused
typedef struct { uint32_t kind, n; WaveState w[WV_MAX]; } WavePacket;
_Static_assert(sizeof(WavePacket) <= COOP_HIT_MAX, "WavePacket fits a HIT packet");

// The players' body poses and the stand-in (coop_standin_pose.c); the older enemy sync's bone packets use its numbers.
#define POSE_BONE 12   // bytes a bone takes in a pose packet

// A blow's contacts (coop_contact.c): the size of one contact record.
#define CONTACT_SZ 0x1c0

#define SPAWN_KIND 0x5053   // "SP"
#define SPAWN_GONE 0x4753   // "SG"
#define SPAWN_ACK 0x4153    // "SA": a SPAWN or SPAWN_GONE taken (its kind in .to, its key in .key): coop_spawn_sync.c sp_out
typedef struct { uint32_t key, to, kind, pad; char name[48]; float pos[3], rot[9]; } SpawnPacket;
_Static_assert(sizeof(SpawnPacket) <= COOP_HIT_MAX, "SpawnPacket fits a HIT packet");


#endif

#ifdef __cplusplus
}
#endif
