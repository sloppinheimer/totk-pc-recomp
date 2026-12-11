// coop_ground.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_net.h"   // (COOP_HIT_MAX)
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


void ground_take(const GroundPacket *p, int n, int from);
int coop_ground_hook(Cpu *c, uint64_t off);
void wave_take(const WavePacket *p, int n, int from);
void coop_ground_tap(uint64_t node, uint64_t actor);
void ground_tick(Cpu *c, uint64_t me);

#ifdef __cplusplus
}
#endif
