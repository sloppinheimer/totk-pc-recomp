// The HIT channel's reader: every packet that comes on it is handed to the sync it belongs to. The channel carries
// the shared world progress (coop_gamedata.c), the rotating ground (coop_ground.c), a player's blow sent to the game
// that runs the enemy (coop_contact.c), the sync of enemies made at run time (coop_spawn_sync.c) and the travel
// notice (coop_notices.c); a packet is told by its size and the kind word each of them carries. Split out of
// coop_world.c (docs/coop/enemy-sync.md B.28).
#include <stddef.h>
#include <stdint.h>

#include "coop_game.h"
#include "coop_net.h"
#include "coop_notices.h"
#include "coop_gamedata.h"
#include "coop_ground.h"
#include "coop_hitchan.h"
#include "coop_spawn_sync.h"
#include "coop_switch.h"

// The packets this channel carries fit one HIT packet
_Static_assert(sizeof(GroundPacket) <= COOP_HIT_MAX, "GroundPacket fits a HIT packet");
_Static_assert(sizeof(WavePacket) <= COOP_HIT_MAX, "WavePacket fits a HIT packet");
_Static_assert(sizeof(SpawnPacket) <= COOP_HIT_MAX, "SpawnPacket fits a HIT packet");


// Once a frame while another player is in the session (coop_world.c peer_tick): each packet to its sync.
void coop_hitchan_tick(Cpu *c) {
    int from = 0, n;
    static _Alignas(16) uint8_t in[COOP_HIT_MAX];
    while ((n = coop_net_hit_take(in, sizeof in, &from)) != 0) {
        if (coop_gamedata_take(in, n, from)) continue;
        if (coop_switch_take(in, n, from)) continue;   // (a shrine's hit switch: coop_switch.c)
        const SpawnPacket *sp = (const SpawnPacket *)in;
        if (n >= (int)offsetof(GroundPacket, g) && ((const GroundPacket *)in)->kind == GROUND_KIND) ground_take((const GroundPacket *)in, n, from);
        else if (n >= (int)offsetof(WavePacket, w) && ((const WavePacket *)in)->kind == WAVE_KIND) wave_take((const WavePacket *)in, n, from);
        else if (n == (int)sizeof(SpawnPacket) && (sp->kind == SPAWN_KIND || sp->kind == SPAWN_GONE || sp->kind == SPAWN_ACK)) spawn_take(c, sp, from);
        else if (n == (int)sizeof(CoopTravelPacket) && ((const CoopTravelPacket *)in)->kind == COOP_TRAVEL_KIND)
            coop_notice_travel_take((const CoopTravelPacket *)in, n, from);
    }
}
