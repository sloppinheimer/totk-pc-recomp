// The actor blackboard's reads (coop_bb.h). Only memory reads (coop_rd): a host test can compile it with its own.
#include "coop_bb.h"
#include "coop_game.h"

uint64_t coop_actor_bb(uint64_t a) {
    uint64_t t = coop_actor_comps(a), c0 = t ? coop_rd_ptr(t) : 0;
    return c0 ? coop_rd_ptr(c0 + 0x10) : 0;
}
int coop_bb_find(uint64_t bb, uint32_t sec, uint32_t hash) {
    uint64_t tab = bb ? coop_rd_ptr(bb + sec + 0x30) : 0;
    int32_t size = 0, count = 0;
    if (!tab || !coop_rd(bb + sec + 0x3c, &size, 4) || !coop_rd(bb + sec, &count, 4) || size <= 0 || size > 4096) return -1;
    uint32_t at = hash % (uint32_t)size;
    for (int i = 0; i < size; i++, at = (at + 1) % (uint32_t)size) {
        struct { uint32_t hash; int32_t index; } e;
        if (!coop_rd(tab + 8 * (uint64_t)at, &e, 8)) return -1;
        if (!e.hash) return COOP_BB_NO_KEY;
        if (e.hash == hash) return e.index >= 0 && e.index < count ? e.index : -1;
    }
    return COOP_BB_NO_KEY;
}
int coop_bb_index(uint64_t bb, uint32_t sec, uint32_t hash) {
    int i = coop_bb_find(bb, sec, hash);
    return i < 0 ? -1 : i;
}
