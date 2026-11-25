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
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "cfg.h"
#include "coop_enemy.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

const char *coop_actor_name(uint64_t a, char *out, size_t n);

#define REL_N 512
typedef struct {
    _Atomic uint64_t child;
    _Atomic uint32_t key;
    uint64_t parent, pa;
    uint32_t pb, seen, idx, nh;   // nh: the child's name hash when it was found (coop_world_name_hash)
    uint8_t derived;              // its key is its place's mixed with this game's id and a count (rel_put: a second child of one place)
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
    // A new child in a place whose key another live child of this game holds: a Keese swarm's fallen bodies, made into
    // its holder slot Keese_Cadaver while the bodies the swarm made first (its ten children, woken as the first to fall)
    // still lie dying under the same slot's keys. Given the place's key, two actors of this game carried one key: the
    // checker's "dup: two in A" in build/survey-flock2, and the second was never sent, the key being known ("missing: in
    // A only"). So such a child takes a key of its own, the place's mixed with this game's player id and a count, and is
    // sent under it by the spawn sync (spawn_send takes a child's relation key), so the other games make it by name where
    // this game's stands. Only a second live child of one place: a Talus's arm, a Stal head and every first child keep
    // their place's key as before. (A derived key stays the child's for its life: rel_put keeps it at each walk.)
    // (a holder slot's only: a Shooter's records are its own, one actor each, and a shot is replayed on the copies' own
    // record, never made by name)
    if (f < 0 && kname) {
        for (int i = 0; i < REL_N; i++) {
            uint64_t o = atomic_load_explicit(&rel[i].child, memory_order_relaxed);
            if (!o || o == child || atomic_load_explicit(&rel[i].key, memory_order_relaxed) != key || !rel_live(&rel[i], o)) continue;
            static uint32_t gen;
            int id = coop_net_id();
            uint32_t g = ++gen, k2 = fnv(fnv(key, &id, 4), &g, 4);
            static int said_d;
            char cn[48];
            if (said_d++ < 40) rt_log("coop: en: rel: %s %llx comes to a place whose key %08x %llx holds: keyed %08x of its own", coop_actor_name(child, cn, sizeof cn), (unsigned long long)child, key, (unsigned long long)o, k2 ? k2 : 1);
            key = k2 ? k2 : 1;
            if (free >= 0) rel[free].derived = 1;
            break;
        }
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
    if (r->derived && atomic_load_explicit(&r->child, memory_order_relaxed) == child) key = atomic_load_explicit(&r->key, memory_order_relaxed);   // (its own key, kept)
    else if (atomic_load_explicit(&r->child, memory_order_relaxed) != child && key == rel_key_of(pa, pb, kname, khash, idx)) r->derived = 0;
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
        // (up to 64 shots a name: the Rito boss's SpreadBullet reserve holds more than 16, build/survey-ds-rito)
        if (!coop_rd(sl, &h, 4) || !h || !coop_rd(sl + 8, &n, 4) || !n || n > 64 || !(arr = coop_rd_ptr(sl + 0x10))) continue;
        for (uint32_t i = 0; i < n; i++) {
            uint64_t c = link_actor(arr + 0xf8ull * i + 0x20);
            if (c && c != parent) rel_put(c, parent, pa, pb, NULL, h, i, frame);
        }
    }
}
// A Talus's weak point (its ore, Enemy_Golem_WeakPoint*, Golem_Fort_WeakPoint) is a separate actor its WeakPointUser
// component [comps+0x500] lists: 0x20-byte entries, count u32 +0x20, at +0x28; an entry is the weak point's actor link
// (+8 its reference, +0x10 its id, -1 none), +0x14 0 and +0x15 nonzero for it to count [read: research enemy/gaps R41
// 2.1, main+0x1c2a5d0]. Not a holder slot or a Shooter reserve, so the fort's was made in each game and sent by name.
// Keyed here under the slot name "WeakPoint", the index its place. [guess: whether +0x28 holds the entries or a pointer
// to them; both are tried, and the one that names a live actor is logged]
static void walk_weakpoints(uint64_t parent, uint64_t pa, uint32_t pb, uint32_t frame) {
    uint64_t U = coop_rd_ptr(en_comps(parent) + 0x500);
    uint32_t n = 0;
    if (!U || !coop_rd(U + 0x20, &n, 4) || !n || n > 8) return;
    for (int way = 0; way < 2; way++) {
        uint64_t arr = way ? U + 0x28 : coop_rd_ptr(U + 0x28);
        int found = 0;
        for (uint32_t i = 0; arr && i < n; i++) {
            uint64_t e = arr + 0x20ull * i, c = link_actor(e);
            uint8_t b14 = 1, b15 = 0;
            if (!c || c == parent || !coop_rd(e + 0x14, &b14, 1) || !coop_rd(e + 0x15, &b15, 1) || b14 || !b15) continue;
            rel_put(c, parent, pa, pb, "WeakPoint", 0, i, frame), found = 1;
        }
        static int said[2];
        if (found && !said[way]++) rt_log("coop: en: rel: weak points found with the entries %s +0x28", way ? "at" : "pointed to by");
        if (found) return;
    }
}
// ---- A weak point's break, carried (docs/coop/boss-fights.md #4) ------------------------------------------------------
// A boss's weak points that no sync takes are each game's own: Colgera's Obj_ThinFilmBoard_WeakPoint_DungeonBoss_Rito
// boards and their _UpCover and _DownCover ice, which its WeakPointUser makes at its bones (Weakpoint_A to _C,
// Ice_A_Up to Ice_C_Down) in each game, with a life and a death of their own [read: its pack's WeakPointUserParam and
// the boards' LifeParam and DeathParam]. A board or cover broken in one game stayed whole in the other. So each game
// watches every enemy's WeakPointUser entries whose actor no sync takes (not coop_enemy_spawn_synced: a Talus's ore and
// Gohma's weak point are parts of the enemy sync already), keyed by the enemy and the entry's index (its bone, the same
// in every game: the entries come from the enemy's own parameter list). When an entry's actor that was alive goes
// (state 7 to 11), the others are told its enemy, index and name (an OBJS packet of kind 6, coop_players.c), and each
// takes the life of its own entry of that index and name, so its board breaks by its own death. Not when more than
// two of one enemy's go in one look (its unload), nor for one this game broke on another's word in the last 2 s (the
// echo). Counted.
#define WPB_N 256
static struct { Enid id; int idx; uint64_t actor; uint32_t gen; uint32_t unlinked; char name[48]; float pos[3]; } wpb[WPB_N];   // (the last live actor of each, its +0x10, and the frame its entry stopped linking it, 0 linked)
static struct { Enid id; int idx; uint32_t frame; } wpb_applied[16];
static PlatMutex wpb_lk = PLAT_MUTEX_INIT;
static CoopObj wpb_out[16];
static int wpb_out_n;
static _Atomic uint32_t n_wpb_told, n_wpb_applied, n_wpb_missing, n_wpb_unload, n_wpb_far, n_wpb_badidx;
// (entry idx's actor. The entries are those +0x28 points to: walk_weakpoints tries that and an inline layout, and every
// "weak points found" line of the saved runs, 418, was "pointed to by +0x28" [seen: build logs, 2026-11-25]; the inline
// one stays a guess, so it is not read here: a guessed layout could send false breaks)
static uint64_t wp_entry_actor(uint64_t U, uint32_t n, int idx) {
    uint64_t arr = coop_rd_ptr(U + 0x28), e = arr ? arr + 0x20ull * (uint32_t)idx : 0;
    uint8_t b14 = 1, b15 = 0;
    if (!e || idx < 0 || (uint32_t)idx >= n || !coop_rd(e + 0x14, &b14, 1) || !coop_rd(e + 0x15, &b15, 1) || b14 || !b15) return 0;
    return link_actor(e);
}
static void wpb_watch(En *e, uint32_t frame) {
    uint64_t U = coop_rd_ptr(en_comps(e->actor) + 0x500);
    uint32_t n = 0;
    if (!U || !coop_rd(U + 0x20, &n, 4) || !n || n > 16) return;
    int gone_now = 0, gone_idx[16];
    CoopObj gone_o[16];
    for (int i = 0; i < (int)n; i++) {
        uint64_t c = wp_entry_actor(U, n, i);
        char nm[48] = "";
        if (c) coop_actor_name(c, nm, sizeof nm);
        int k = -1, fr = -1;
        for (int j = 0; j < WPB_N && k < 0; j++) {
            if (wpb[j].actor && enid_eq(wpb[j].id, e->id) && wpb[j].idx == i) k = j;
            else if (fr < 0 && !wpb[j].actor) fr = j;
        }
        if (k >= 0) {   // (the actor it had: gone? Read only while its +0x10 is the one it had, so not after its memory went to
            // another actor; and found going whether or not the entry still links it: a dead board can stay linked)
            int32_t st = 0;
            uint32_t g = 0;
            int same = coop_rd(wpb[k].actor + 0x10, &g, 4) && g == wpb[k].gen;
            int going = same && coop_rd(wpb[k].actor + COOP_ACTOR_STATE, &st, 4) && st >= 7 && st <= 11;
            if (!going && same && wpb[k].actor == c) { wpb[k].unlinked = 0; goto keep; }   // (alive, still its entry's)
            // (alive but no longer linked by its entry: watched 3 s more by its +0x10, for a break that comes after the unlink)
            if (!going && same && !c) {
                if (!wpb[k].unlinked) wpb[k].unlinked = frame ? frame : 1;
                if (frame - wpb[k].unlinked < 180) continue;
            }
            if (going && gone_now < 16) {
                CoopObj *o = &gone_o[gone_now];
                memset(o, 0, sizeof *o);
                o->id = 1;
                snprintf(o->name, sizeof o->name, "%s", wpb[k].name);
                memcpy(o->pos, wpb[k].pos, 12);
                memcpy(&o->q[0], &e->id.a, 8), memcpy(&o->q[2], &e->id.b, 4), memcpy(&o->q[3], &i, 4);
                gone_idx[gone_now++] = i;
            }
            wpb[k].actor = 0;
        }
        if (!c || !alive_st(c) || coop_enemy_spawn_synced(nm)) continue;
        if (k >= 0 && wpb[k].actor) continue;
        if (k < 0) k = fr;
        if (k < 0) continue;
        wpb[k].id = e->id, wpb[k].idx = i, wpb[k].actor = c, wpb[k].gen = 0, wpb[k].unlinked = 0;
        coop_rd(c + 0x10, &wpb[k].gen, 4);
        snprintf(wpb[k].name, sizeof wpb[k].name, "%s", nm);
        coop_rd(c + COOP_ACTOR_POS, wpb[k].pos, 12);
        continue;
    keep:
        coop_rd(c + COOP_ACTOR_POS, wpb[k].pos, 12);   // (its latest place, for the notice)
    }
    if (gone_now > 2) { atomic_fetch_add(&n_wpb_unload, (uint32_t)gone_now); return; }   // (its unload, not a break)
    for (int g = 0; g < gone_now; g++) {
        int echo = 0;
        for (int j = 0; j < 16; j++) echo |= enid_eq(wpb_applied[j].id, e->id) && wpb_applied[j].idx == gone_idx[g] && frame - wpb_applied[j].frame < 120;
        if (echo) continue;
        plat_mutex_lock(&wpb_lk);
        if (wpb_out_n < 16) wpb_out[wpb_out_n++] = gone_o[g];
        plat_mutex_unlock(&wpb_lk);
        uint32_t nt = atomic_fetch_add(&n_wpb_told, 1) + 1;
        if (nt <= 40 || !(nt % 50)) rt_log("coop: en: weak point: %s's %s (entry %d) broke here: the others are told (%u so far)", e->name, gone_o[g].name, gone_idx[g], nt);
    }
}
int coop_enemy_wp_gone(CoopObj *out, int max) {   // (coop_players.c destroy_watch: the breaks to tell, taken)
    plat_mutex_lock(&wpb_lk);
    int n = wpb_out_n < max ? wpb_out_n : max;
    memcpy(out, wpb_out, sizeof(CoopObj) * (size_t)n);
    memmove(wpb_out, wpb_out + n, sizeof(CoopObj) * (size_t)(wpb_out_n - n)), wpb_out_n -= n;
    plat_mutex_unlock(&wpb_lk);
    return n;
}
void coop_set_life(uint64_t a, int v);   // coop_world.c
int coop_life_of(uint64_t a);            // coop_world.c
void coop_enemy_wp_apply(const CoopObj *o, int from) {   // (coop_players.c objs_receive, kind 6: another game's break)
    Enid id = {0};
    int idx = -1;
    memcpy(&id.a, &o->q[0], 8), memcpy(&id.b, &o->q[2], 4), memcpy(&idx, &o->q[3], 4);
    char want[48];
    snprintf(want, sizeof want, "%.47s", o->name);
    uint64_t a = 0, boss = 0;
    void coop_lock_wait(PlatMutex *m);   // coop_spawn.c
    coop_lock_wait(&en_lock);   // (the table read under its lock)
    for (int i = 0; i < EN_N && !boss; i++) {
        En *e = &en_tab[i];
        if (e->used && enid_eq(e->id, id) && e->cell >= 0 && en_alive(e->actor, e->gen)) boss = e->actor;
    }
    plat_mutex_unlock(&en_lock);
    uint64_t U = boss ? coop_rd_ptr(en_comps(boss) + 0x500) : 0;
    uint32_t n = 0;
    if (boss && (!U || !coop_rd(U + 0x20, &n, 4) || !n || n > 16 || idx < 0 || (uint32_t)idx >= n)) {   // (an index its enemy has, only)
        uint32_t nb = atomic_fetch_add(&n_wpb_badidx, 1) + 1;
        if (nb <= 20) rt_log("coop: en: weak point: player %d's break names entry %d of enemy %016llx, which has %u here: refused (%u so far)", from, idx, (unsigned long long)id.a, n, nb);
        return;
    }
    {   // (only from a game whose Link is near that enemy, as a placed object's destroy notice: coop_players.c near_sender)
        int coop_players_near_sender(int from, const float p[3], float m);   // coop_players.c
        float bp[3];
        if (boss && (!coop_rd(boss + COOP_ACTOR_POS, bp, 12) || !coop_players_near_sender(from, bp, 60.0f))) {
            uint32_t nf = atomic_fetch_add(&n_wpb_far, 1) + 1;
            if (nf <= 20) rt_log("coop: en: weak point: player %d's break of %s (entry %d): its Link is not within 60 m of the enemy here: refused (%u so far)", from, want, idx, nf);
            return;
        }
    }
    if (U && n && n <= 16)
        {
            uint64_t c = wp_entry_actor(U, n, idx);
            char nm[48];
            if (c && alive_st(c) && !strcmp(coop_actor_name(c, nm, sizeof nm), want)) a = c;
        }
    if (!a) {
        uint32_t nm_ = atomic_fetch_add(&n_wpb_missing, 1) + 1;
        if (nm_ <= 20 || !(nm_ % 50)) rt_log("coop: en: weak point: player %d's %s (entry %d of enemy %016llx) broke there: none of it alive here (%u so far)", from, want, idx, (unsigned long long)id.a, nm_);
        return;
    }
    static int ai;
    wpb_applied[ai % 16].id = id, wpb_applied[ai % 16].idx = idx, wpb_applied[ai++ % 16].frame = coop_sess_frame_no();
    if (coop_life_of(a) > 0) coop_set_life(a, 0);
    uint32_t na = atomic_fetch_add(&n_wpb_applied, 1) + 1;
    if (na <= 40 || !(na % 50)) rt_log("coop: en: weak point: player %d's %s (entry %d) broke there: this game's broken too, its life taken (%u so far; %u told, %u not found, %u gone in an unload, %u refused far, %u refused for their index)", from, want, idx, na,
                                       atomic_load(&n_wpb_told), atomic_load(&n_wpb_missing), atomic_load(&n_wpb_unload), atomic_load(&n_wpb_far), atomic_load(&n_wpb_badidx));
}
// An Evermean's Real is the child of its Dummy, the tree that makes and wakes it (holder slot Real) [read: research
// enemy/gaps R62 Evermean 3], and the Dummy is no enemy of the sync, so the relation, which walks enemies, did not key
// the Real: each game's Dummy made its own, paired by name and adoption. So once a second the Evermeans' Dummies here
// are walked too, under the Dummy's own identity, the same in every game: its placement's hash, or for one made at
// run time its spawn-sync key (EN_RT).
uint32_t coop_world_spawn_key(uint64_t a);   // coop_world.c
void coop_actors_all(void (*fn)(uint64_t actor, const char *name, uint32_t key, void *arg), void *arg);   // coop_world.c
typedef struct { uint64_t a[32]; int n; } Dummies;
static void dummy_one(uint64_t a, const char *name, uint32_t key, void *arg) {
    (void)key;
    Dummies *d = arg;
    if (d->n < 32 && name && !strncmp(name, "Enemy_Treant", 12) && strstr(name, "_Dummy") && alive_st(a)) d->a[d->n++] = a;
}
// TOTK_COOP_TEST_DUMMY_PROBE=1: once a second, each Evermean Dummy here and its Real (holder slot Real): their states
// (+0x24) and sleep masks (+0x28), and this Link's distance. The written question (research enemy/gaps R80 2): in the
// game whose own Dummy made its Real, the Real woke 11 s after its make in build/survey-swarm5 and not at all in the
// Deer run, the by-name copy's in about 1 s. The Dummy's graph wakes the Real within 70 m when the holder's test
// (main+0x1b129f0) finds it in state 6 or 3. A Real held in another state answers that; a Real in 6 or 3 that stays
// asleep points at the Dummy's own update (its AI's update count is not read here: no offset is known).
static uint64_t holder_slot(uint64_t parent, const char *want, int *entries) {   // (walk_holder's tree read, one slot's first actor)
    uint64_t H = coop_rd_ptr(en_comps(parent) + 0xc8), root = H ? coop_rd_ptr(H + 0x28) : 0, stack[64];
    int sp = 0, visited = 0;
    *entries = -1;
    if (root) stack[sp++] = root;
    while (sp && visited++ < 64) {
        uint64_t n = stack[--sp], l = coop_rd_ptr(n), r = coop_rd_ptr(n + 8), kp = coop_rd_ptr(n + 0x18), arr = coop_rd_ptr(n + 0x30);
        if (l && sp < 64) stack[sp++] = l;
        if (r && sp < 64) stack[sp++] = r;
        uint32_t cnt = 0;
        char kn[32] = "";
        if (!kp || !coop_rd(kp, kn, sizeof kn - 1) || strcmp(kn, want) || !arr || !coop_rd(n + 0x28, &cnt, 4) || cnt > 16) continue;
        *entries = (int)cnt;
        for (uint32_t i = 0; i < cnt; i++) {
            uint64_t e = coop_rd_ptr(arr + 8ull * i), c = e ? link_actor(e + 0x28) : 0;
            if (c && c != parent) return c;
        }
        return 0;
    }
    return 0;
}
static void dummy_probe(uint64_t dm, uint32_t key, int placed) {
    static int on = -1, said;
    if (on < 0) { const char *v = cfg_get("TOTK_COOP_TEST_DUMMY_PROBE"); on = v && *v == '1'; }
    if (!on || said >= 600) return;
    int ents = -1;
    uint64_t real = holder_slot(dm, "Real", &ents), me = coop_player_actor();
    int32_t ds = -1, rs = -1;
    uint32_t dmask = 0, rmask = 0;
    float dp[3] = {0, 0, 0}, lp[3] = {0, 0, 0};
    coop_rd(dm + COOP_ACTOR_STATE, &ds, 4), coop_rd(dm + 0x28, &dmask, 4), coop_rd(dm + COOP_ACTOR_POS, dp, 12);
    if (real) coop_rd(real + COOP_ACTOR_STATE, &rs, 4), coop_rd(real + 0x28, &rmask, 4);
    float d = -1;
    if (me && coop_rd(me + COOP_ACTOR_POS, lp, 12))
        d = sqrtf((dp[0] - lp[0]) * (dp[0] - lp[0]) + (dp[1] - lp[1]) * (dp[1] - lp[1]) + (dp[2] - lp[2]) * (dp[2] - lp[2]));
    said++;
    rt_log("coop: en: dummy probe: Dummy %llx (%s %08x) state %d sleep mask %08x at %.1f %.1f %.1f, %.1f m from this Link; its Real %llx state %d sleep mask %08x (slot Real: %d entries, -1 no slot)",
           (unsigned long long)dm, placed ? "placed" : "made at run time", key, ds, dmask, dp[0], dp[1], dp[2], d, (unsigned long long)real, rs, rmask, ents);
}
static void walk_dummies(uint32_t frame) {
    static Dummies d;
    d.n = 0;
    coop_actors_all(dummy_one, &d);
    for (int i = 0; i < d.n; i++) {
        uint64_t h = en_hash_of(d.a[i]);
        uint32_t k = h ? 0 : coop_world_spawn_key(d.a[i]);
        if (h) walk_holder(d.a[i], h, en_life_no(), frame);
        else if (k) walk_holder(d.a[i], k, EN_RT, frame);
        dummy_probe(d.a[i], h ? (uint32_t)h : k, h != 0);
    }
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
        walk_weakpoints(e->actor, e->id.a, e->id.b, frame);
        wpb_watch(e, frame);   // ("A weak point's break, carried")
    }
    static uint32_t last_d;
    if (frame - last_d >= 60) last_d = frame, walk_dummies(frame);
    for (int i = 0; i < REL_N; i++) {   // (a child gone, or another actor in its memory: let go of)
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_relaxed);
        if (c && (coop_world_name_hash(c) != rel[i].nh || (!alive_st(c) && frame - rel[i].seen > 60))) atomic_store(&rel[i].child, 0), atomic_fetch_sub(&rel_n_used, 1);
    }
    // (each child's spawn-sync key is its relation's: a child keyed before under another key, its place, is keyed again)
    void coop_spawn_key_child(uint64_t a, uint32_t key);   // coop_spawn_sync.c
    for (int i = 0; i < REL_N; i++) {
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_acquire);
        if (rel_live(&rel[i], c)) coop_spawn_key_child(c, atomic_load_explicit(&rel[i].key, memory_order_relaxed));
    }
}
uint32_t coop_enemy_rel_key(uint64_t child) {   // 0: no relation known
    if (!child || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++)
        if (atomic_load_explicit(&rel[i].child, memory_order_acquire) == child && coop_world_name_hash(child) == rel[i].nh) return atomic_load_explicit(&rel[i].key, memory_order_relaxed);
    return 0;
}
// A holder child's parent actor here and its slot's name (into kn, n bytes), 0 when the child is no holder child keyed
// here (a Shooter's reserve has no slot name).
uint64_t coop_enemy_rel_holder_parent(uint64_t child, char *kn, size_t n) {
    if (!child || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++)
        if (atomic_load_explicit(&rel[i].child, memory_order_acquire) == child && coop_world_name_hash(child) == rel[i].nh && rel[i].kname[0]) {
            if (kn && n) snprintf(kn, n, "%s", rel[i].kname);
            return rel[i].parent;
        }
    return 0;
}
uint64_t coop_enemy_rel_holder_child(uint64_t parent, const char *kname, uint32_t *key) {   // that parent's child in that holder slot here, 0 none
    if (!parent || !kname || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++) {
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_acquire);
        if (c && rel[i].parent == parent && !strcmp(rel[i].kname, kname) && rel_live(&rel[i], c)) {
            if (key) *key = atomic_load_explicit(&rel[i].key, memory_order_relaxed);
            return c;
        }
    }
    return 0;
}
// (that parent's children in that holder slot here, each with its key and its index in the slot, those keyed by their
// place only; how many, up to max)
int coop_enemy_rel_holder_children(uint64_t parent, const char *kname, uint64_t *out, uint32_t *keys, uint32_t *idx, int max) {
    int n = 0;
    if (!parent || !kname || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N && n < max; i++) {
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_acquire);
        if (!c || rel[i].derived || rel[i].parent != parent || strcmp(rel[i].kname, kname) || !rel_live(&rel[i], c)) continue;
        out[n] = c, keys[n] = atomic_load_explicit(&rel[i].key, memory_order_relaxed), idx[n] = rel[i].idx, n++;
    }
    return n;
}
int coop_enemy_rel_derived(uint64_t child) {   // 1: a second child of its place, with a key of its own (rel_put)
    if (!child || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++)
        if (atomic_load_explicit(&rel[i].child, memory_order_acquire) == child && rel_live(&rel[i], child)) return rel[i].derived;
    return 0;
}
// 1: the key a Shooter reserve of one of the enemies with an actor here would have, for any record of its slots up to
// the slot's record count, made yet or not (walk_shooter's keys). Such a part comes from that enemy's own pool, grown to
// its owner's count (coop_enemy_shot.c "A copy's pool in step"), and is not made by name: game A, its Stalnox's pool a
// Rib short of B's, made B's third Rib by name when B threw it, and then its own fourth (build/moves-ribs1). Under the
// enemy lock (coop_enemy.c remake_pass).
int coop_enemy_rel_pool_key(uint32_t key) {
    if (!key) return 0;
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->life != EN_LIVE || e->cell < 0 || !e->actor || !en_alive(e->actor, e->gen)) continue;
        uint64_t S = coop_rd_ptr(en_comps(e->actor) + 0x448), base = S ? coop_rd_ptr(S + 0x20) : 0;
        uint32_t cap = 0;
        if (!base || !coop_rd(S + 0x2c, &cap, 4) || !cap || cap > 256) continue;
        for (uint32_t s = 0; s < cap; s++) {
            uint32_t h = 0, n = 0;
            if (!coop_rd(base + 0x38ull * s, &h, 4) || !h || !coop_rd(base + 0x38ull * s + 8, &n, 4) || !n || n > 64) continue;
            for (uint32_t k = 0; k < n; k++) if (rel_key_of(e->id.a, e->id.b, NULL, h, k) == key) return 1;
        }
    }
    return 0;
}
int coop_enemy_rel_key_known(uint32_t key) {   // 1: a relation key this game gave a child of one of its enemies (the child here now or not)
    if (!key || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++) if (atomic_load_explicit(&rel[i].key, memory_order_relaxed) == key && rel[i].parent) return 1;
    return 0;
}
// Every live child of the relation table, its key and its parent (the checker's once-a-second record of where each part
// sits, coop_check.c); how many, at most max.
int coop_enemy_rel_list(uint64_t *child, uint32_t *key, uint64_t *parent, int max) {
    int n = 0;
    if (!atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N && n < max; i++) {
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_acquire);
        if (!c || !rel_live(&rel[i], c)) continue;
        child[n] = c, key[n] = atomic_load_explicit(&rel[i].key, memory_order_relaxed), parent[n] = rel[i].parent, n++;
    }
    return n;
}
uint64_t coop_enemy_rel_child(uint32_t key) {   // this game's child of that relation key, 0 none
    if (!key || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++) {
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_acquire);
        if (c && atomic_load_explicit(&rel[i].key, memory_order_relaxed) == key && rel_live(&rel[i], c)) return c;
    }
    return 0;
}
int coop_enemy_rel_reserve(uint64_t child) {   // 1: a Shooter's reserve of its parent (walk_shooter), 0 a holder's child or none
    if (!child || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++)
        if (atomic_load_explicit(&rel[i].child, memory_order_acquire) == child && coop_world_name_hash(child) == rel[i].nh) return !rel[i].kname[0];
    return 0;
}
int coop_enemy_rel_parent(uint64_t child, uint64_t *pa, uint32_t *pb) {   // the parent's identity in the enemy sync
    if (!child || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++)
        if (atomic_load_explicit(&rel[i].child, memory_order_acquire) == child && coop_world_name_hash(child) == rel[i].nh) { *pa = rel[i].pa, *pb = rel[i].pb; return 1; }
    return 0;
}
