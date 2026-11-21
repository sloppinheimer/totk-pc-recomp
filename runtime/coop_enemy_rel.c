// An enemy's children by the game's own relation (docs/coop/PLAN.md "The hand play's shared causes", cause B).
//
// What an enemy holds or keeps in reserve was synced as enemies of their own: a Talus's arms (its Shooter's reserve
// actors, made once and slept and woken for each throw) came back under new spawn-sync keys and were made again by name
// in the other game, and a Stal head (its body's ActorHolder child, asleep while attached and woken at the separation)
// was handed over by distance by itself (the tester's Talus and Stalkoblin plays, 2026-11-20). The relation is in the
// game's own tables [read: research enemy/moves parts-and-rain.md, round 3]:
// - the ActorHolder H = [comps+0xc8] (H+0x18 the parent): its slots in a binary tree from [H+0x28], each node +0 and +8
//   its two sides, +0x18 its key (a const char*, e.g. "BoneHead"), +0x28 a u32 count and +0x30 an array of entry
//   pointers, the index within the key its place there; each entry's +0x28 the child's actor link;
// - the Shooter S = [comps+0x448] (S+0x18 its actor): its own table at [S+0x20], capacity u32 [S+0x2c], 0x38-byte
//   slots, +0 the name's hash (0 empty), +8 the record count, +0x10 the array of 0xf8-byte records, each record's +0x20
//   the child's actor link;
// - an actor link: +8 its reference R, +0x10 its id; live while [R+0x48] is the id, the actor [R+0x40]. A sleeping child
//   stays linked.
// So once in ten frames each enemy the sync knows is walked, and each child found gets a key of its relation, its
// parent's identity in the enemy sync, the slot's key and the child's index, the same in every game: the spawn sync keys
// the child by it (and announces it by it, so a game whose parent has no such child, a summoner's summon, makes one),
// a SPAWN or a re-make of that key takes this game's own child, and the child goes with its parent's owner
// (coop_enemy.c en_part_of). A child let go of by its slot (a Stal head off its body) keeps its relation while it lives.
// Only a child the spawn sync takes (an enemy, or an enemy's part: coop_enemy.c coop_enemy_spawn_synced) is kept: a
// holder or Shooter also holds fruit, rocks, bullets and shockwaves, which the object mirror and the shot sync have,
// and the first run keyed them too. A child's name hash is kept with it and checked at each use: an actor freed and
// another made at its address took the key in that run (a FireFruit's key on a TwnObj_FairySpringClose_E_01).
// TOTK_COOP_EN_REL=0 turns it off.
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "cfg.h"
#include "coop_enemy.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

const char *coop_actor_name(uint64_t a, char *out, size_t n);

#define REL_N 512
typedef struct {
    _Atomic uint64_t child;
    _Atomic uint32_t key;   // 0: a parent only (a global-pool shootable: walk_pooled), its spawn-sync key left as it is
    uint64_t parent, pa;
    uint32_t pb, seen, idx, nh;   // nh: the child's name hash when it was found (coop_world_name_hash)
    char kname[32];
} Rel;
uint32_t coop_world_name_hash(uint64_t a);   // coop_world.c
int coop_enemy_spawn_synced(const char *nm);   // coop_enemy.c
static int rel_live(const Rel *r, uint64_t c) {   // its child still that actor: alive, of the name it was found with
    int32_t st = 0;
    return c && coop_rd(c + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6 && coop_world_name_hash(c) == r->nh;
}
static Rel rel[REL_N];
static _Atomic int rel_n_used;

static int rel_on(void) {
    static int on = -1;
    if (on < 0) { const char *v = cfg_get("TOTK_COOP_EN_REL"); on = !(v && *v == '0'); }
    return on;
}
static int alive_st(uint64_t a) {
    int32_t st = 0;
    return a && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6;
}
static uint64_t link_actor(uint64_t link) {
    uint64_t ref = link ? coop_rd_ptr(link + 8) : 0;
    uint32_t id = ~0u, rid = 0;
    if (!ref || !coop_rd(link + 0x10, &id, 4) || id == ~0u || !coop_rd(ref + 0x48, &rid, 4) || rid != id) return 0;
    uint64_t a = coop_rd_ptr(ref + 0x40);
    return alive_st(a) ? a : 0;
}
static uint32_t fnv(uint32_t h, const void *p, size_t n) {
    const uint8_t *b = p;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u;
    return h;
}
static uint32_t rel_key_of(uint64_t pa, uint32_t pb, const char *kname, uint32_t khash, uint32_t idx) {
    uint32_t h = 2166136261u ^ 0x52u;   // (apart from the spawn sync's other keys)
    h = fnv(h, &pa, 8), h = fnv(h, &pb, 4);
    if (kname) h = fnv(h, kname, strlen(kname));
    else h = fnv(h, &khash, 4);
    h = fnv(h, &idx, 4);
    return h ? h : 1;
}
static void rel_put(uint64_t child, uint64_t parent, uint64_t pa, uint32_t pb, const char *kname, uint32_t khash, uint32_t idx, uint32_t frame) {
    char cn0[48];
    if (!coop_enemy_spawn_synced(coop_actor_name(child, cn0, sizeof cn0))) return;   // (an enemy or an enemy's part only: above)
    uint32_t key = rel_key_of(pa, pb, kname, khash, idx);
    int f = -1, free = -1;
    for (int i = 0; i < REL_N && f < 0; i++) {
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_relaxed);
        if (c == child) f = i;
        else if (free < 0 && !c) free = i;
    }
    if (f < 0) {
        if ((f = free) < 0) return;
        atomic_fetch_add(&rel_n_used, 1);
        static int said;
        char cn[48], pn[48];
        if (said++ < 60)
            rt_log("coop: en: rel: %s %llx is %s's child (%s %s, index %u): key %08x", coop_actor_name(child, cn, sizeof cn), (unsigned long long)child,
                   coop_actor_name(parent, pn, sizeof pn), kname ? "holder slot" : "Shooter reserve", kname ? kname : "(by name hash)", idx, key);
    }
    Rel *r = &rel[f];
    r->parent = parent, r->pa = pa, r->pb = pb, r->idx = idx, r->seen = frame, r->nh = coop_world_name_hash(child);
    snprintf(r->kname, sizeof r->kname, "%s", kname ? kname : "");
    atomic_store_explicit(&r->key, key, memory_order_relaxed);
    atomic_store_explicit(&r->child, child, memory_order_release);
}
static void walk_holder(uint64_t parent, uint64_t pa, uint32_t pb, uint32_t frame) {
    uint64_t H = coop_rd_ptr(en_comps(parent) + 0xc8), root = H ? coop_rd_ptr(H + 0x28) : 0;
    uint64_t stack[64];
    int sp = 0, visited = 0;
    if (root) stack[sp++] = root;
    while (sp && visited++ < 64) {
        uint64_t n = stack[--sp];
        uint64_t l = coop_rd_ptr(n), r = coop_rd_ptr(n + 8);
        if (l && sp < 64) stack[sp++] = l;
        if (r && sp < 64) stack[sp++] = r;
        uint64_t kp = coop_rd_ptr(n + 0x18), arr = coop_rd_ptr(n + 0x30);
        uint32_t cnt = 0;
        char kn[32] = "";
        if (!kp || !coop_rd(kp, kn, sizeof kn - 1) || !kn[0] || !arr || !coop_rd(n + 0x28, &cnt, 4) || cnt > 16) continue;
        for (uint32_t i = 0; i < cnt; i++) {
            uint64_t e = coop_rd_ptr(arr + 8ull * i), c = e ? link_actor(e + 0x28) : 0;
            if (c && c != parent) rel_put(c, parent, pa, pb, kn, 0, i, frame);
        }
    }
}
static void walk_shooter(uint64_t parent, uint64_t pa, uint32_t pb, uint32_t frame) {
    uint64_t S = coop_rd_ptr(en_comps(parent) + 0x448), base = S ? coop_rd_ptr(S + 0x20) : 0;
    uint32_t cap = 0;
    if (!base || !coop_rd(S + 0x2c, &cap, 4) || !cap || cap > 256) return;
    for (uint32_t s = 0; s < cap; s++) {
        uint64_t sl = base + 0x38ull * s, arr = 0;
        uint32_t h = 0, n = 0;
        if (!coop_rd(sl, &h, 4) || !h || !coop_rd(sl + 8, &n, 4) || !n || n > 16 || !(arr = coop_rd_ptr(sl + 0x10))) continue;
        for (uint32_t i = 0; i < n; i++) {
            uint64_t c = link_actor(arr + 0xf8ull * i + 0x20);
            if (c && c != parent) rel_put(c, parent, pa, pb, NULL, h, i, frame);
        }
    }
}
// A shootable lent by the Shooter's global pool (a bullet, a tornado, a Stal Hinox's thrown bone: research enemy/gaps
// R3-data, the census) is not in its shooter's own table, so walk_shooter does not find it; the lend stores its shooter
// as an actor link at +0x70 of the shootable's Shootable component [comps+0x440] (main+0x1d1c0f0 -> main+0x1b0e7c4)
// [read: research enemy/moves Talus-arms.md, "Shootable owner"]. So each enemy entry the sync knows that has such a
// link to another enemy the sync knows is that enemy's child for its owner (en_part_of), its key left as the spawn
// sync gave it: several of one name can be lent at once, and their index is not read. [guess: that the component at
// [comps+0x440] is the Shootable itself; the read names a cast through its virtual +0, not read, so a pointer that is
// not resolves to no link and nothing is taken]
// OFF by default (TOTK_COOP_EN_REL_POOL=1) until a run shows it: no survey case has a pooled shootable's owner judged yet.
static void walk_pooled(En *e, uint32_t frame) {
    static int on = -1;
    if (on < 0) { const char *v = cfg_get("TOTK_COOP_EN_REL_POOL"); on = v && *v == '1'; }
    if (!on) return;
    uint64_t sc = coop_rd_ptr(en_comps(e->actor) + 0x440), p = sc ? link_actor(sc + 0x70) : 0;
    if (!p || p == e->actor) return;
    EnCell *pm = en_cell_of(p);
    int16_t pi = pm ? atomic_load_explicit(&pm->en, memory_order_relaxed) : -1;
    if (pi < 0 || pi >= EN_N || !en_tab[pi].used) return;
    char cn[48];
    if (!coop_enemy_spawn_synced(coop_actor_name(e->actor, cn, sizeof cn))) return;
    int f = -1, free = -1;
    for (int i = 0; i < REL_N && f < 0; i++) {
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_relaxed);
        if (c == e->actor) f = i;
        else if (free < 0 && !c) free = i;
    }
    if (f < 0) {
        if ((f = free) < 0) return;
        atomic_fetch_add(&rel_n_used, 1);
        static int said;
        char pn[48];
        if (said++ < 40) rt_log("coop: en: rel: %s %llx is lent by %s's Shooter pool: its enemy's owner runs it", cn, (unsigned long long)e->actor, coop_actor_name(p, pn, sizeof pn));
    } else if (atomic_load_explicit(&rel[f].key, memory_order_relaxed)) return;   // (one of a table: walk_shooter's)
    Rel *r = &rel[f];
    r->parent = p, r->pa = en_tab[pi].id.a, r->pb = en_tab[pi].id.b, r->idx = 0, r->seen = frame, r->nh = coop_world_name_hash(e->actor);
    r->kname[0] = 0;
    atomic_store_explicit(&r->key, 0, memory_order_relaxed);
    atomic_store_explicit(&r->child, e->actor, memory_order_release);
}
// (phase 0, coop_enemy.c, under its lock) each enemy entry with an actor here, once in ten frames
void en_rel_phase0(void) {
    if (!rel_on()) return;
    uint32_t frame = coop_sess_frame_no();
    static uint32_t last;
    if (frame - last < 10) return;
    last = frame;
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->life != EN_LIVE || e->cell < 0 || !e->actor || !en_alive(e->actor, e->gen)) continue;
        walk_holder(e->actor, e->id.a, e->id.b, frame);
        walk_shooter(e->actor, e->id.a, e->id.b, frame);
        walk_pooled(e, frame);
    }
    for (int i = 0; i < REL_N; i++) {   // (a child gone, or another actor in its memory: let go of)
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_relaxed);
        if (c && (coop_world_name_hash(c) != rel[i].nh || (!alive_st(c) && frame - rel[i].seen > 60))) atomic_store(&rel[i].child, 0), atomic_fetch_sub(&rel_n_used, 1);
    }
    // (each child's spawn-sync key is its relation's: a child keyed before under another key, its place, is keyed again)
    void coop_spawn_key_child(uint64_t a, uint32_t key);   // coop_spawn_sync.c
    for (int i = 0; i < REL_N; i++) {
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_acquire);
        uint32_t k = atomic_load_explicit(&rel[i].key, memory_order_relaxed);
        if (k && rel_live(&rel[i], c)) coop_spawn_key_child(c, k);
    }
}
uint32_t coop_enemy_rel_key(uint64_t child) {   // 0: no relation known
    if (!child || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++)
        if (atomic_load_explicit(&rel[i].child, memory_order_acquire) == child && coop_world_name_hash(child) == rel[i].nh) return atomic_load_explicit(&rel[i].key, memory_order_relaxed);
    return 0;
}
uint64_t coop_enemy_rel_child(uint32_t key) {   // this game's child of that relation key, 0 none
    if (!key || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++) {
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_acquire);
        if (c && key && atomic_load_explicit(&rel[i].key, memory_order_relaxed) == key && rel_live(&rel[i], c)) return c;
    }
    return 0;
}
int coop_enemy_rel_parent(uint64_t child, uint64_t *pa, uint32_t *pb) {   // the parent's identity in the enemy sync
    if (!child || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++)
        if (atomic_load_explicit(&rel[i].child, memory_order_acquire) == child && coop_world_name_hash(child) == rel[i].nh) { *pa = rel[i].pa, *pb = rel[i].pb; return 1; }
    return 0;
}
