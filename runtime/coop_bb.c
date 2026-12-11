// The actor blackboard's reads (coop_bb.h). Only memory reads (coop_rd): a host test can compile it with its own.
#include <string.h>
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
int coop_bb_cell(uint64_t bb, uint32_t sec, uint32_t hash, int size, CoopBbCell *out) {
    int ix = bb ? coop_bb_index(bb, sec, hash) : -1;
    uint64_t vals = ix >= 0 ? coop_rd_ptr(bb + sec + 8) : 0;
    out->val = out->lock = out->count = 0;
    if (!vals) return 0;
    uint64_t lk = coop_rd_ptr(bb + sec + 0x48), cn = coop_rd_ptr(bb + sec + 0x58);
    out->val = vals + (uint64_t)ix * (uint64_t)size;
    out->lock = lk ? lk + (uint64_t)ix : 0, out->count = cn ? cn + (uint64_t)ix : 0;
    return 1;
}
int coop_bb_locked(const CoopBbCell *c) {
    uint8_t l = 0;
    return c->lock && coop_rd(c->lock, &l, 1) && (l & 1);
}
void coop_bb_store(const CoopBbCell *c, const void *v, int size) {
    uint8_t n = 0;
    memcpy((void *)(uintptr_t)c->val, v, (size_t)size);
    if (c->count && coop_rd(c->count, &n, 1)) n++, memcpy((void *)(uintptr_t)c->count, &n, 1);
}
