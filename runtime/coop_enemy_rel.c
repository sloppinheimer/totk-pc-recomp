// An enemy's children by the game's own relation (docs/coop/history/PLAN.md "The hand play's shared causes", cause B).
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
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "coop_math.h"
#include "cfg.h"
#include "coop_enemy.h"
#include "coop_net.h"
#include "coop_state.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "coop_ctr.h"
#include "coop_enemy_act.h"
#include "coop_enemy_rel.h"
#include "coop_ent.h"
#include "coop_game.h"
#include "coop_players.h"
#include "coop_objects.h"
#include "coop_spawn.h"
#include "coop_spawn_sync.h"
#include "coop_world.h"


#define REL_N 512
typedef struct {
    _Atomic uint64_t child;
    _Atomic uint32_t key;
    uint64_t parent, pa;
    uint32_t cg, pg;              // the two actors' numbers (+0x10): another actor made at either's address is not it (history/PLAN.md A10)
    uint32_t pb, seen, idx, nh;   // nh: the child's name hash when it was found (coop_world_name_hash)
    uint8_t derived;              // its key is its place's mixed with this game's id and a count (rel_put: a second child of one place)
    uint8_t wp;                   // its child is a Frox's rock (Enemy_Mogurudo*, a weak point by name): "A keyed weak point's break, carried"
    _Atomic uint8_t wpst;         // that watch's state of the child: 0 not yet seen whole, 1 seen whole, 2 its break told or taken (done)
    _Atomic uint8_t wpnd;         // that watch set the child's no-drops bit (its enemy another game's): only such a bit is cleared again
    char kname[32];
} Rel;
static int rel_is(const Rel *r, uint64_t c) { return c && coop_actor_id(c) == r->cg && coop_world_name_hash(c) == r->nh; }   // its child still that actor, of the name it was found with
static int rel_of(const Rel *r, uint64_t parent) { return r->parent == parent && coop_actor_id(parent) == r->pg; }            // its parent still that actor
static int rel_live(const Rel *r, uint64_t c) {   // its child still that actor, and alive
    return c && coop_actor_live(c) && rel_is(r, c);
}
static Rel rel[REL_N];
static _Atomic int rel_n_used;

static uint32_t rel_key_of(uint64_t pa, uint32_t pb, const char *kname, uint32_t khash, uint32_t idx) {
    uint32_t h = COOP_FNV_SEED ^ 0x52u;   // (apart from the spawn sync's other keys)
    h = coop_fnv1a(h, &pa, 8), h = coop_fnv1a(h, &pb, 4);
    if (kname) h = coop_fnv1a(h, kname, strlen(kname));
    else h = coop_fnv1a(h, &khash, 4);
    h = coop_fnv1a(h, &idx, 4);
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
            uint32_t g = ++gen, k2 = coop_fnv1a(coop_fnv1a(key, &id, 4), &g, 4);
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
    if (r->derived && atomic_load_explicit(&r->child, memory_order_relaxed) == child && r->cg == coop_actor_id(child)) key = atomic_load_explicit(&r->key, memory_order_relaxed);   // (its own key, kept)
    else if ((atomic_load_explicit(&r->child, memory_order_relaxed) != child || r->cg != coop_actor_id(child)) && key == rel_key_of(pa, pb, kname, khash, idx)) r->derived = 0;
    if (atomic_load_explicit(&r->child, memory_order_relaxed) != child || r->cg != coop_actor_id(child)) atomic_store(&r->wpst, 0), atomic_store(&r->wpnd, 0);   // (another child: its break not yet watched)
    r->wp = (uint8_t)(!strncmp(cn0, "Enemy_Mogurudo", 14) && coop_weak_point_name(cn0));   // (a Frox's rock only: "A keyed weak point's break, carried")
    r->parent = parent, r->pa = pa, r->pb = pb, r->idx = idx, r->seen = frame, r->nh = coop_world_name_hash(child), r->cg = coop_actor_id(child), r->pg = coop_actor_id(parent);
    snprintf(r->kname, sizeof r->kname, "%s", kname ? kname : "");
    atomic_store_explicit(&r->key, key, memory_order_relaxed);
    atomic_store_explicit(&r->child, child, memory_order_release);
}
// A holder slot that links back to the actor's own parent is no child of it: a Stal head's BoneBody slot holds its body
// (the head's ActorHolderParam BoneHeadEnemyCommon, and its utility root's OneShotActorHolderTryConnectActor connects it
// [read: research enemy/moves parts-and-rain.md 1]). Walked as a child, the body of a head knocked off in the tester's
// follow play (2026-12-18, game 1) was keyed by its relation to the head ("Enemy_Bokoblin_Bone_Junior 1d111a910 keyed
// 39a8f6c6 by its relation to its enemy (was 314b2531)"); its spawn key going, the spawn sync told the other game it
// was gone, and that game deleted its copies of all three Stals of the camp while the first ran them on (the checker's
// missing, life and parts lines for 314b2531, c94b8a90 and cc4b8f49). So a child that is this parent's own parent by
// the relation, or any actor in a slot named BoneBody, is left out.
static int rel_parent_of(uint64_t child, uint64_t maybe_parent) {   // 1: child is keyed here as maybe_parent's child
    if (!child || !maybe_parent || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++)
        if (atomic_load_explicit(&rel[i].child, memory_order_acquire) == child && rel_is(&rel[i], child) && rel_of(&rel[i], maybe_parent)) return 1;
    return 0;
}
static void walk_holder(uint64_t parent, uint64_t pa, uint32_t pb, uint32_t frame) {
    uint64_t H = coop_rd_ptr(coop_actor_comps(parent) + 0xc8), root = H ? coop_rd_ptr(H + 0x28) : 0;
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
        if (!strcmp(kn, "BoneBody")) continue;   // (a Stal head's link back to its body: above)
        for (uint32_t i = 0; i < cnt; i++) {
            uint64_t e = coop_rd_ptr(arr + 8ull * i), c = e ? coop_link_actor_live(e + 0x28) : 0;
            if (c && c != parent && !rel_parent_of(parent, c)) rel_put(c, parent, pa, pb, kn, 0, i, frame);
        }
    }
}
static void walk_shooter(uint64_t parent, uint64_t pa, uint32_t pb, uint32_t frame) {
    uint64_t S = coop_rd_ptr(coop_actor_comps(parent) + 0x448), base = S ? coop_rd_ptr(S + 0x20) : 0;
    uint32_t cap = 0;
    if (!base || !coop_rd(S + 0x2c, &cap, 4) || !cap || cap > 256) return;
    for (uint32_t s = 0; s < cap; s++) {
        uint64_t sl = base + 0x38ull * s, arr = 0;
        uint32_t h = 0, n = 0;
        // (up to 64 shots a name: the Rito boss's SpreadBullet reserve holds more than 16, build/survey-ds-rito)
        if (!coop_rd(sl, &h, 4) || !h || !coop_rd(sl + 8, &n, 4) || !n || n > 64 || !(arr = coop_rd_ptr(sl + 0x10))) continue;
        for (uint32_t i = 0; i < n; i++) {
            uint64_t c = coop_link_actor_live(arr + 0xf8ull * i + 0x20);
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
    uint64_t U = coop_rd_ptr(coop_actor_comps(parent) + 0x500);
    uint32_t n = 0;
    if (!U || !coop_rd(U + 0x20, &n, 4) || !n || n > 8) return;
    for (int way = 0; way < 2; way++) {
        uint64_t arr = way ? U + 0x28 : coop_rd_ptr(U + 0x28);
        int found = 0;
        for (uint32_t i = 0; arr && i < n; i++) {
            uint64_t e = arr + 0x20ull * i, c = coop_link_actor_live(e);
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
// watches every enemy's WeakPointUser entries whose actor no sync takes (not coop_enemy_spawn_synced: a Talus's ore,
// Gohma's weak point and a Frox's rocks are keyed by their relation; a Frox's rocks' breaks go by "A keyed weak point's
// break, carried" below), keyed by the enemy and the entry's index (its bone, the same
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
    return coop_link_actor_live(e);
}
static void wpb_watch(En *e, uint32_t frame) {
    uint64_t U = coop_rd_ptr(coop_actor_comps(e->actor) + 0x500);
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
            int same = coop_actor_gen_is(wpb[k].actor, wpb[k].gen);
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
        if (!c || !coop_actor_live(c) || coop_enemy_spawn_synced(nm)) continue;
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
int coop_enemy_wp_gone(CoopObj *out, int max) {   // (coop_destroys.c destroy_watch: the breaks to tell, taken)
    plat_mutex_lock(&wpb_lk);
    int n = wpb_out_n < max ? wpb_out_n : max;
    memcpy(out, wpb_out, sizeof(CoopObj) * (size_t)n);
    memmove(wpb_out, wpb_out + n, sizeof(CoopObj) * (size_t)(wpb_out_n - n)), wpb_out_n -= n;
    plat_mutex_unlock(&wpb_lk);
    return n;
}
void coop_enemy_wp_apply(const CoopObj *o, int from) {   // (coop_objects.c objs_receive, kind 6: another game's break)
    // (id 2, a keyed weak point's, is no longer taken here: its break goes by its enemy's owner, ENM_WPK, "A keyed weak
    // point's break, carried")
    if (o->id != 1) return;
    Enid id = {0};
    int idx = -1;
    memcpy(&id.a, &o->q[0], 8), memcpy(&id.b, &o->q[2], 4), memcpy(&idx, &o->q[3], 4);
    char want[48];
    snprintf(want, sizeof want, "%.47s", o->name);
    uint64_t a = 0, boss = 0;
    coop_lock_wait(&en_lock);   // (the table read under its lock)
    for (int i = 0; i < EN_N && !boss; i++) {
        En *e = &en_tab[i];
        if (e->used && enid_eq(e->id, id) && e->cell >= 0 && coop_actor_is(e->actor, e->gen)) boss = e->actor;
    }
    plat_mutex_unlock(&en_lock);
    uint64_t U = boss ? coop_rd_ptr(coop_actor_comps(boss) + 0x500) : 0;
    uint32_t n = 0;
    if (boss && (!U || !coop_rd(U + 0x20, &n, 4) || !n || n > 16 || idx < 0 || (uint32_t)idx >= n)) {   // (an index its enemy has, only)
        uint32_t nb = atomic_fetch_add(&n_wpb_badidx, 1) + 1;
        if (nb <= 20) rt_log("coop: en: weak point: player %d's break names entry %d of enemy %016llx, which has %u here: refused (%u so far)", from, idx, (unsigned long long)id.a, n, nb);
        return;
    }
    {   // (only from a game whose Link is near that enemy, as a placed object's destroy notice: coop_players.c coop_players_near_sender)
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
            // (not a keyed one: its break comes by its key alone, which checks its relation and keeps its drop single)
            if (c && coop_actor_live(c) && !strcmp(coop_actor_name(c, nm, sizeof nm), want) && !coop_enemy_spawn_synced(nm)) a = c;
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
// ---- A keyed weak point's break, carried (ENM_WPK) -----------------------------------------------------------------
// The weak points the spawn sync takes (coop_enemy_spawn_synced: a Frox's back rocks, Enemy_Mogurudo_WeakPoint, five
// in its holder slot WeakPoint; a Talus's ore; Gohma's) are keyed by their relation here and made in every game beside
// their enemy, but they are no enemy of the enemy sync (coop_enemy.c kind_of leaves every part out), so nothing told a
// death: each game's rock lived and died by its own hits. In the tester's follow play of 2026-12-18 game 1's Link broke
// a rock of the Frox that game 2 ran, on game 1's copy (its drop, Item_Ore_I, at 02:46:11, four seconds before the
// mark), and game 2's stayed whole. The first carry (8296123c) let either game tell a break by an OBJS notice, and
// Codex's review of it (2026-12-18) found three faults: a rock broken in both games within its 30-frame hold dropped
// an ore in each; a notice could be lost for good (destroy_watch drains its queue unsent in the quiet after a warp or
// a load and past four at once, the OBJS transport has no acknowledgement, and a receiver with no relation or no
// readable component used it up); and any peer whose Link was near could break a rock. So the enemy's owner is the
// one authority over its keyed weak points (README rule 7):
// - No drop of a copy's own. While another game runs the enemy, each whole keyed weak point of it here has its death
//   component's no-drops bit (D+0x2c bit 0, facts/enemies.md 9.3) set, before any hit can start its death (the drop
//   is reserved at its death's stage A); it stays through the enemy's death there (the rocks die after it), and is
//   cleared again only if this game takes the enemy over, or the enemy goes unsynced, while the rock is whole, and at
//   a session's end (en_rel_idle). Only a bit this file set is cleared. The owner's rock alone drops, and the object
//   mirror carries its ore.
// - A copy's break is a claim. A keyed weak point seen whole and later, the same actor, with life 0 or its death
//   started, its enemy still whole (its enemy's own death takes its rocks in every game: at the Frox's death both
//   games' rocks dropped in one frame), is in the owner's game added to the enemy's broken set at that look. In a
//   copy's game it is held 30 frames, for its enemy's death to show, and then a claim {enemy, key} goes to the owner
//   (en_send, reliable and in order), sent again every second, ten times at most, until the owner's set holds the key.
// - The owner takes a claim (from a game whose Link is within 60 m of the enemy here) by taking its own rock's life,
//   its drop on, and adds the key to the set at once. A claim for a key already in the
//   set has the set sent again; one for a rock in its own hold here is left to that hold.
// - The broken set. Per enemy (its Enid) this game keeps the keys broken; the owner sends its set to every game
//   (en_send_all) when it grows and every 2 s, so a game that loads late or comes back from a warp catches up. A set is
//   taken only from the enemy's owner (m->from is its entry's owner) and only grows (an enemy's next life is another
//   Enid). Every pass, each game breaks any whole child of a relation whose enemy and key are in a set, its no-drops
//   bit set first, and marks it done; a child not there yet, or one whose components cannot be read, is tried again at
//   the next pass, so nothing is used up by a miss. A game that takes an enemy over keeps its set and states it on.
// Messages are taken on the net thread into an inbox and acted on in phase 0 under en_lock, where the relations are
// written. A child of a derived key (rel_put: this game's own second child of one place) has no counterpart elsewhere
// and is left out. Only a Frox's rocks (Enemy_Mogurudo*, a weak point by name; rel_put sets wp): a Talus's ore and
// Gohma's weak point, carried by the first carry too, are each game's own again, since whether either is made again
// under its key within one fight was not read, and a set that only grows would then break the new one at once in
// every game, the owner's too. Counted.
// - Not read (inferred): that a rock's death component honours the no-drops bit as an enemy's does, and that a rock's
//   death goes through its life reaching 0.
// - Known limits (Codex's review of this, 2026-12-18): a claim is a word, as a copy's hit (ENM_HIT) is: the owner checks
//   the claimant's nearness, not a blow on its rock; a sender is known by the incarnation its messages carry, as for
//   every enemy message; a copy's break whose enemy this game takes over in the hold has dropped nothing anywhere (its
//   ore lost, the break kept); and an owner's rock that breaks in the 10 frames before its next look, while the enemy
//   changes hands, is claimed from the new owner, whose rock drops too.
#define WPK_HOLD 30
#define WPK_KEYS 8      // keys of one enemy's set (a Frox has five rocks)
#define WPK_SETS 64
#define WPK_IN 32
typedef struct { Enid id; uint8_t claim, n, pad[2]; uint32_t key[WPK_KEYS]; } MWpk;   // (claim 1: a copy's game to the owner, n 1; 0: the owner's broken set)
static struct { uint32_t key, frame; uint64_t pa; uint32_t pb; char name[48]; } wpk_pend[16];   // (a copy's game's breaks, in their hold)
static struct { Enid id; uint32_t key[WPK_KEYS], seen, sent; uint8_t n, used, grew; } wpk_set[WPK_SETS];   // (phase 0, under en_lock)
static struct { Enid id; uint32_t key, sent; uint8_t used, tries; char name[48]; } wpk_claim[16];           // (phase 0, under en_lock)
static struct { MWpk q; uint64_t from; int from_id; } wpk_in[WPK_IN];   // (the net thread's, under wpb_lk)
static int wpk_in_n;
static _Atomic uint32_t n_wpk_told, n_wpk_with_enemy, n_wpk_claimed, n_wpk_claim_lost, n_wpk_claim_taken, n_wpk_claim_far, n_wpk_claim_none,
    n_wpk_set_in, n_wpk_set_refused, n_wpk_broken, n_wpk_nodrop, n_wpk_bad, n_wpk_inbox_full, n_wpk_full;
static int wpk_dying(uint64_t a) {   // its death started (facts/enemies.md 9.2: a phase, and not the 0x4000 flags alone)
    uint64_t D = coop_rd_ptr(coop_actor_comps(a) + 0x1c8);
    uint32_t w = 0;
    return D && coop_rd(D + 0x20, &w, 4) && ((w >> 1) & 7) && (w & 0xc000) != 0x4000;
}
static int wpk_whole(uint64_t a) { return coop_actor_live(a) && coop_life_of(a) > 0 && !wpk_dying(a); }
static int wpk_enemy_ok(const En *b) {   // its enemy here alive and not dying
    return b && b->life == EN_LIVE && b->cell >= 0 && b->actor && coop_actor_is(b->actor, b->gen) && coop_life_of(b->actor) != 0 && !wpk_dying(b->actor);
}
static int wpk_set_of(Enid id, int make) {
    int fr = -1, old = -1;
    uint32_t f = coop_sess_frame_no();
    for (int i = 0; i < WPK_SETS; i++) {
        if (wpk_set[i].used && enid_eq(wpk_set[i].id, id)) return i;
        if (!wpk_set[i].used) { if (fr < 0) fr = i; }
        else if (old < 0 || f - wpk_set[i].seen > f - wpk_set[old].seen) old = i;
    }
    if (!make) return -1;
    int i = fr >= 0 ? fr : old;   // (full: the one whose enemy was seen longest ago)
    memset(&wpk_set[i], 0, sizeof wpk_set[i]);
    wpk_set[i].id = id, wpk_set[i].used = 1, wpk_set[i].seen = f;
    return i;
}
static int wpk_has(int s, uint32_t key) {
    for (int k = 0; s >= 0 && k < wpk_set[s].n; k++) if (wpk_set[s].key[k] == key) return 1;
    return 0;
}
static void wpk_add(int s, uint32_t key) {
    if (wpk_has(s, key)) return;
    if (wpk_set[s].n >= WPK_KEYS) { atomic_fetch_add(&n_wpk_full, 1); return; }
    wpk_set[s].key[wpk_set[s].n++] = key, wpk_set[s].grew = 1;
}
// (the net thread, the enemy reader: coop_enemy_fx.c en_fx_msg) 1: it was one
int en_wpk_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_WPK) return 0;
    const MWpk *q = (const MWpk *)m->d;
    int ok = m->len == (int)sizeof *q && q->claim <= 1 && q->n >= 1 && q->n <= WPK_KEYS && (!q->claim || q->n == 1);
    for (int k = 0; ok && k < q->n; k++) ok = q->key[k] != 0;
    if (!ok) { atomic_fetch_add(&n_wpk_bad, 1); return 1; }
    plat_mutex_lock(&wpb_lk);
    int room = wpk_in_n < WPK_IN;
    if (room) wpk_in[wpk_in_n].q = *q, wpk_in[wpk_in_n].from = m->from, wpk_in[wpk_in_n++].from_id = m->from_id;
    plat_mutex_unlock(&wpb_lk);
    if (!room) {
        uint32_t n = atomic_fetch_add(&n_wpk_inbox_full, 1) + 1;
        if (n <= 20) rt_log("coop: en: weak point: player %d's %s came with %d waiting: dropped, its repeat brings it again (%u so far)", m->from_id, q->claim ? "claim" : "broken set", WPK_IN, n);
    }
    return 1;
}
static void wpk_send_set(int s, int to) {   // (to 0: every game)
    MWpk q;
    memset(&q, 0, sizeof q);
    q.id = wpk_set[s].id, q.n = wpk_set[s].n;
    memcpy(q.key, wpk_set[s].key, sizeof q.key);
    if (to) en_send(to, ENM_WPK, &q, sizeof q);
    else en_send_all(ENM_WPK, &q, sizeof q);
    wpk_set[s].sent = coop_sess_frame_no(), wpk_set[s].grew = 0;
}
static Rel *wpk_rel(uint64_t pa, uint32_t pb, uint32_t key, uint64_t *child) {   // the keyed weak point of that enemy and key here, its child live
    for (int i = 0; i < REL_N; i++) {
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_acquire);
        if (c && rel[i].wp && !rel[i].derived && atomic_load_explicit(&rel[i].key, memory_order_relaxed) == key && rel[i].pa == pa && rel[i].pb == pb && rel_live(&rel[i], c))
            return *child = c, &rel[i];
    }
    return NULL;
}
static void wpk_take_in(uint64_t me) {   // (the messages since the last pass)
    static struct { MWpk q; uint64_t from; int from_id; } in[WPK_IN];
    plat_mutex_lock(&wpb_lk);
    int n = wpk_in_n;
    memcpy(in, wpk_in, sizeof in[0] * (size_t)n), wpk_in_n = 0;
    plat_mutex_unlock(&wpb_lk);
    for (int j = 0; j < n; j++) {
        const MWpk *q = &in[j].q;
        En *b = en_find(q->id);
        if (!q->claim) {   // (a broken set: from its enemy's owner only)
            if (!b || b->owner != in[j].from || b->owner == me) {
                uint32_t nr = atomic_fetch_add(&n_wpk_set_refused, 1) + 1;
                if (nr <= 20) rt_log("coop: en: weak point: player %d's broken set of enemy %016llx: %s: refused (%u so far)", in[j].from_id, (unsigned long long)q->id.a, !b ? "no such enemy here" : "not its owner", nr);
                continue;
            }
            int s = wpk_set_of(q->id, 1);
            for (int k = 0; k < q->n; k++) wpk_add(s, q->key[k]);
            wpk_set[s].grew = 0;   // (not this game's to send)
            atomic_fetch_add(&n_wpk_set_in, 1);
            continue;
        }
        // (a claim: this game must run the enemy, alive, and the claimant's Link be near it)
        uint32_t key = q->key[0];
        uint64_t c = 0;
        float bp[3];
        if (!b || b->owner != me || !wpk_enemy_ok(b)) continue;   // (not ours, or dying: the claimant's set comes from its owner, or its death takes the rocks)
        if (!coop_rd(b->actor + COOP_ACTOR_POS, bp, 12) || !coop_players_near_sender(in[j].from_id, bp, 60.0f)) {
            uint32_t nf = atomic_fetch_add(&n_wpk_claim_far, 1) + 1;
            if (nf <= 20) rt_log("coop: en: weak point: player %d's claim on %s (key %08x): its Link is not within 60 m of it here: refused (%u so far)", in[j].from_id, b->name, key, nf);
            continue;
        }
        int s = wpk_set_of(q->id, 0);
        if (wpk_has(s, key)) { wpk_send_set(s, in[j].from_id); continue; }   // (broken here already: the claimant gets the set again)
        int held = 0;
        for (int k = 0; k < 16; k++) held |= wpk_pend[k].key == key && wpk_pend[k].pa == q->id.a && wpk_pend[k].pb == q->id.b;
        if (held) continue;   // (broken here, in its hold: the set follows)
        Rel *r = wpk_rel(q->id.a, q->id.b, key, &c);
        if (!r || !wpk_whole(c)) {
            uint32_t nm_ = atomic_fetch_add(&n_wpk_claim_none, 1) + 1;
            if (nm_ <= 20 || !(nm_ % 50)) rt_log("coop: en: weak point: player %d's claim on %s (key %08x): no whole one here now (%u so far)", in[j].from_id, b->name, key, nm_);
            continue;
        }
        // (its drop is this game's: a no-drops bit set while it was a copy's is cleared first, both read before either
        // is written; the break goes into the set at once, its watch told it is done)
        uint64_t D = coop_rd_ptr(coop_actor_comps(c) + 0x1c8);
        uint16_t sw = 0;
        if (!D || !coop_rd(D + 0x2c, &sw, 2)) continue;   // (unreadable now: the claim comes again)
        if ((sw & 1) && atomic_load(&r->wpnd)) sw &= (uint16_t)~1u, memcpy((void *)(uintptr_t)(D + 0x2c), &sw, 2), atomic_store(&r->wpnd, 0);   // (set while a copy's: taken over since)
        atomic_store(&r->wpst, 2);
        coop_set_life(c, 0);
        wpk_add(wpk_set_of(q->id, 1), key);
        uint32_t na = atomic_fetch_add(&n_wpk_claim_taken, 1) + 1;
        char nm[48];
        if (na <= 40 || !(na % 50)) rt_log("coop: en: weak point: player %d broke %s's %s (key %08x) there: broken here, its owner's, with its drop (%u so far)", in[j].from_id, b->name, coop_actor_name(c, nm, sizeof nm), key, na);
    }
}
static void wpk_watch(uint32_t frame) {   // (phase 0, under en_lock: en_rel_phase0, every 10 frames)
    uint64_t me = coop_ctr_me();
    wpk_take_in(me);
    for (int i = 0; i < REL_N; i++) {
        Rel *r = &rel[i];
        uint64_t c = atomic_load_explicit(&r->child, memory_order_acquire);
        if (!c || !r->wp || r->derived || !rel_is(r, c)) continue;
        Enid pid = {r->pa, r->pb, 0};
        En *b = en_find(pid);
        // (owned: this game runs its enemy; other: a known other game does. Neither, as an unsynced enemy's: each game's own)
        // (the bit stays through the enemy's death there: its rocks die after it; it is cleared only when this game runs
        // the enemy or nobody does)
        int owned = b && b->owner == me, other = b && !owned && b->owner && b->life != EN_UNSYNCED, own_again = owned || (b && b->life == EN_UNSYNCED);
        int live = coop_actor_live(c), life = coop_life_of(c), dying = wpk_dying(c);
        uint32_t key = atomic_load_explicit(&r->key, memory_order_relaxed);
        if (b && live && life > 0 && !dying) {   // (whole: the no-drops bit by who runs its enemy, and a stated break taken)
            uint64_t D = coop_rd_ptr(coop_actor_comps(c) + 0x1c8);
            uint16_t sw = 0;
            int s = wpk_set_of(pid, 0), broken = wpk_has(s, key);
            if (D && coop_rd(D + 0x2c, &sw, 2)) {
                int nd = other || broken;
                if (nd && !(sw & 1)) sw |= 1, memcpy((void *)(uintptr_t)(D + 0x2c), &sw, 2), atomic_store(&r->wpnd, 1), atomic_fetch_add(&n_wpk_nodrop, 1);
                else if (!nd && own_again && (sw & 1) && atomic_load(&r->wpnd)) sw &= (uint16_t)~1u, memcpy((void *)(uintptr_t)(D + 0x2c), &sw, 2), atomic_store(&r->wpnd, 0);
                if (broken && (sw & 1)) {   // (broken by its owner's word: no drop of its own, its death not told back)
                    atomic_store(&r->wpst, 2);
                    coop_set_life(c, 0);
                    uint32_t nb = atomic_fetch_add(&n_wpk_broken, 1) + 1;
                    char nm[48];
                    if (nb <= 40 || !(nb % 50)) rt_log("coop: en: weak point: %s's %s (key %08x) is broken by its owner's word: broken here too, no drop of its own (%u so far)", b->name, coop_actor_name(c, nm, sizeof nm), key, nb);
                    continue;
                }
            }
            if (atomic_load(&r->wpst) == 0) atomic_store(&r->wpst, 1);
            continue;
        }
        if (life != 0 && !dying) continue;   // (gone, not dead: an unload takes the actor away whole)
        if (atomic_load(&r->wpst) != 1) continue;   // (never seen whole here, or done)
        if (owned) {   // (the owner's break, with its drop: into the set at once, with no hold, so no change of hands comes between)
            atomic_store(&r->wpst, 2);
            char nm[48];
            if (!wpk_enemy_ok(b)) {   // (dying with its enemy: its death takes the rocks in every game)
                uint32_t nw = atomic_fetch_add(&n_wpk_with_enemy, 1) + 1;
                if (nw <= 20 || !(nw % 50)) rt_log("coop: en: weak point: %s (key %08x) died with its enemy %s dead or dying here: not told (%u so far)", coop_actor_name(c, nm, sizeof nm), key, b->name, nw);
                continue;
            }
            wpk_add(wpk_set_of(pid, 1), key);
            uint32_t nt = atomic_fetch_add(&n_wpk_told, 1) + 1;
            if (nt <= 40 || !(nt % 50)) rt_log("coop: en: weak point: %s's %s (key %08x) broke here, its owner's: the others are told (%u so far)", b->name, coop_actor_name(c, nm, sizeof nm), key, nt);
            continue;
        }
        int f = -1;
        for (int k = 0; k < 16 && f < 0; k++) if (!wpk_pend[k].key) f = k;
        if (f < 0) continue;   // (no room: asked again at the next pass, its state still 1)
        atomic_store(&r->wpst, 2);
        wpk_pend[f].key = key, wpk_pend[f].frame = frame ? frame : 1, wpk_pend[f].pa = r->pa, wpk_pend[f].pb = r->pb;
        coop_actor_name(c, wpk_pend[f].name, sizeof wpk_pend[f].name);
    }
    for (int k = 0; k < 16; k++) {   // (the held breaks: the owner's set, or a claim)
        if (!wpk_pend[k].key || frame - wpk_pend[k].frame < WPK_HOLD) continue;
        Enid pid = {wpk_pend[k].pa, wpk_pend[k].pb, 0};
        En *b = en_find(pid);
        uint32_t key = wpk_pend[k].key;
        if (!wpk_enemy_ok(b)) {
            uint32_t nw = atomic_fetch_add(&n_wpk_with_enemy, 1) + 1;
            if (nw <= 20 || !(nw % 50)) rt_log("coop: en: weak point: %s (key %08x) died with its enemy %016llx dead, dying or gone here: not told (%u so far)", wpk_pend[k].name, key, (unsigned long long)pid.a, nw);
            wpk_pend[k].key = 0;
            continue;
        }
        if (b->owner == me) {   // (taken over in the hold: this game's word now, though its rock dropped nothing)
            wpk_add(wpk_set_of(pid, 1), key);
            uint32_t nt = atomic_fetch_add(&n_wpk_told, 1) + 1;
            if (nt <= 40 || !(nt % 50)) rt_log("coop: en: weak point: %s's %s (key %08x) broke here before this game took its enemy over: the others are told, no drop (%u so far)", b->name, wpk_pend[k].name, key, nt);
        } else if (en_peer_id(b->owner) > 0) {
            int f = -1;
            for (int j = 0; j < 16 && f < 0; j++) if (!wpk_claim[j].used) f = j;
            if (f < 0) continue;   // (no room: kept, asked again at the next pass)
            wpk_claim[f].id = pid, wpk_claim[f].key = key, wpk_claim[f].sent = frame - 60, wpk_claim[f].tries = 0, wpk_claim[f].used = 1;
            snprintf(wpk_claim[f].name, sizeof wpk_claim[f].name, "%s", wpk_pend[k].name);
            uint32_t nc = atomic_fetch_add(&n_wpk_claimed, 1) + 1;
            if (nc <= 40 || !(nc % 50)) rt_log("coop: en: weak point: %s's %s (key %08x) broke here, on another game's enemy: its owner is asked (%u so far)", b->name, wpk_pend[k].name, key, nc);
        }
        wpk_pend[k].key = 0;
    }
    for (int j = 0; j < 16; j++) {   // (the claims: sent until the owner's set holds the key)
        if (!wpk_claim[j].used) continue;
        En *b = en_find(wpk_claim[j].id);
        int s = wpk_set_of(wpk_claim[j].id, 0);
        if (!wpk_enemy_ok(b) || wpk_has(s, wpk_claim[j].key)) { wpk_claim[j].used = 0; continue; }   // (stated, or its enemy gone or dying)
        if (b->owner == me) {   // (taken over meanwhile: this game's word now, though its rock dropped nothing)
            wpk_add(wpk_set_of(wpk_claim[j].id, 1), wpk_claim[j].key), wpk_claim[j].used = 0;
            continue;
        }
        if (frame - wpk_claim[j].sent < 60) continue;
        if (wpk_claim[j].tries >= 10) {
            uint32_t nl = atomic_fetch_add(&n_wpk_claim_lost, 1) + 1;
            if (nl <= 20) rt_log("coop: en: weak point: %s's %s (key %08x): its owner did not take the break after 10 claims: left broken here only (%u so far)", b->name, wpk_claim[j].name, wpk_claim[j].key, nl);
            wpk_claim[j].used = 0;
            continue;
        }
        MWpk q;
        memset(&q, 0, sizeof q);
        q.id = wpk_claim[j].id, q.claim = 1, q.n = 1, q.key[0] = wpk_claim[j].key;
        en_send(en_peer_id(b->owner), ENM_WPK, &q, sizeof q);
        wpk_claim[j].sent = frame, wpk_claim[j].tries++;
    }
    for (int s = 0; s < WPK_SETS; s++) {   // (the owner's sets: at once when grown, and every 2 s)
        if (!wpk_set[s].used) continue;
        En *b = en_find(wpk_set[s].id);
        if (b) wpk_set[s].seen = frame;
        else if (frame - wpk_set[s].seen > 3600) { wpk_set[s].used = 0; continue; }   // (its enemy gone a minute: let go of)
        if (b && b->owner == me && wpk_set[s].n && (wpk_set[s].grew || frame - wpk_set[s].sent >= 120)) wpk_send_set(s, 0);
    }
    static uint32_t said_at;
    if (frame - said_at >= 1800 && (atomic_load(&n_wpk_told) || atomic_load(&n_wpk_claimed) || atomic_load(&n_wpk_set_in))) {
        said_at = frame;
        rt_log("coop: en: weak point: keyed breaks: %u told as owner, %u claimed (%u taken by this game as owner, %u refused far, %u with none whole, %u lost after 10), %u sets taken (%u refused), %u broken by an owner's word, %u no-drops bits set, %u with their enemy, %u bad, %u inbox full, %u past %d keys",
               atomic_load(&n_wpk_told), atomic_load(&n_wpk_claimed), atomic_load(&n_wpk_claim_taken), atomic_load(&n_wpk_claim_far), atomic_load(&n_wpk_claim_none), atomic_load(&n_wpk_claim_lost),
               atomic_load(&n_wpk_set_in), atomic_load(&n_wpk_set_refused), atomic_load(&n_wpk_broken), atomic_load(&n_wpk_nodrop), atomic_load(&n_wpk_with_enemy), atomic_load(&n_wpk_bad),
               atomic_load(&n_wpk_inbox_full), atomic_load(&n_wpk_full), WPK_KEYS);
    }
}
// A session's end (coop_enemy.c deactivate, the net tick, under en_lock): its enemies' identities start again (life_no
// 1), so a set kept would break the rocks of the next session's enemy of the same identity, and a copy's rock kept its
// no-drops bit with nobody to drop for it. The tables are let go of here; the bits are given back at the next phase 0
// (en_rel_idle), on the game's own thread, as they were set.
static _Atomic int wpk_release;
void en_rel_session_end(void) {
    memset(wpk_pend, 0, sizeof wpk_pend), memset(wpk_claim, 0, sizeof wpk_claim), memset(wpk_set, 0, sizeof wpk_set);
    plat_mutex_lock(&wpb_lk);
    wpk_in_n = 0;
    plat_mutex_unlock(&wpb_lk);
    atomic_store(&wpk_release, 1);
}
void en_rel_idle(void) {   // (every phase 0 with no session, while a bit is owed: given back once it is read, the actor confirmed)
    int left = atomic_load(&wpk_release);
    if (!left) return;
    int n = 0, unsure = 0;
    for (int i = 0; i < REL_N; i++) {
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_acquire);
        if (!atomic_load(&rel[i].wpnd)) continue;
        if (!c || !rel_is(&rel[i], c)) { atomic_store(&rel[i].wpnd, 0); continue; }   // (another actor now, or none: nothing of ours to give back)
        int life = coop_life_of(c);
        uint64_t D = coop_rd_ptr(coop_actor_comps(c) + 0x1c8);
        uint16_t sw = 0;
        if (life < 0 || !D || !coop_rd(D + 0x2c, &sw, 2)) { unsure++; continue; }   // (not read now: tried again at the next phase 0)
        if (life == 0 || wpk_dying(c)) { atomic_store(&rel[i].wpnd, 0); continue; }   // (dying: its drop is decided)
        if (sw & 1) sw &= (uint16_t)~1u, memcpy((void *)(uintptr_t)(D + 0x2c), &sw, 2), n++;
        atomic_store(&rel[i].wpnd, 0);
    }
    atomic_store(&wpk_release, unsure && left < 600 ? left + 1 : 0);   // (unread ones looked at for 10 s at most)
    if (n || (unsure && left == 599)) rt_log("coop: en: weak point: the session ended: %d Frox rocks of other games' Froxes drop their own again%s", n, unsure && left == 599 ? "; some could not be read for 10 s and keep their no-drops bit" : "");
}
// An Evermean's Real is the child of its Dummy, the tree that makes and wakes it (holder slot Real) [read: research
// enemy/gaps R62 Evermean 3], and the Dummy is no enemy of the sync, so the relation, which walks enemies, did not key
// the Real: each game's Dummy made its own, paired by name and adoption. So once a second the Evermeans' Dummies here
// are walked too, under the Dummy's own identity, the same in every game: its placement's hash, or for one made at
// run time its spawn-sync key (EN_RT).
typedef struct { uint64_t a[32]; int n; } Dummies;
static void dummy_one(uint64_t a, const char *name, uint32_t key, void *arg) {
    (void)key;
    Dummies *d = arg;
    if (d->n < 32 && name && en_is_treant(name) && strstr(name, "_Dummy") && coop_actor_live(a)) d->a[d->n++] = a;
}
// TOTK_COOP_TEST_DUMMY_PROBE=1: once a second, each Evermean Dummy here and its Real (holder slot Real): their states
// (+0x24) and sleep masks (+0x28), and this Link's distance. The written question (research enemy/gaps R80 2): in the
// game whose own Dummy made its Real, the Real woke 11 s after its make in build/survey-swarm5 and not at all in the
// Deer run, the by-name copy's in about 1 s. The Dummy's graph wakes the Real within 70 m when the holder's test
// (main+0x1b129f0) finds it in state 6 or 3. A Real held in another state answers that; a Real in 6 or 3 that stays
// asleep points at the Dummy's own update (its AI's update count is not read here: no offset is known).
static uint64_t holder_slot(uint64_t parent, int *entries) {   // (walk_holder's tree read: the "Real" slot's first actor)
    uint64_t H = coop_rd_ptr(coop_actor_comps(parent) + 0xc8), root = H ? coop_rd_ptr(H + 0x28) : 0, stack[64];
    int sp = 0, visited = 0;
    *entries = -1;
    if (root) stack[sp++] = root;
    while (sp && visited++ < 64) {
        uint64_t n = stack[--sp], l = coop_rd_ptr(n), r = coop_rd_ptr(n + 8), kp = coop_rd_ptr(n + 0x18), arr = coop_rd_ptr(n + 0x30);
        if (l && sp < 64) stack[sp++] = l;
        if (r && sp < 64) stack[sp++] = r;
        uint32_t cnt = 0;
        char kn[32] = "";
        if (!kp || !coop_rd(kp, kn, sizeof kn - 1) || strcmp(kn, "Real") || !arr || !coop_rd(n + 0x28, &cnt, 4) || cnt > 16) continue;
        *entries = (int)cnt;
        for (uint32_t i = 0; i < cnt; i++) {
            uint64_t e = coop_rd_ptr(arr + 8ull * i), c = e ? coop_link_actor_live(e + 0x28) : 0;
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
    uint64_t real = holder_slot(dm, &ents), me = coop_player_actor();
    int32_t ds = -1, rs = -1;
    uint32_t dmask = 0, rmask = 0;
    float dp[3] = {0, 0, 0}, lp[3] = {0, 0, 0};
    coop_rd(dm + COOP_ACTOR_STATE, &ds, 4), coop_rd(dm + 0x28, &dmask, 4), coop_rd(dm + COOP_ACTOR_POS, dp, 12);
    if (real) coop_rd(real + COOP_ACTOR_STATE, &rs, 4), coop_rd(real + 0x28, &rmask, 4);
    float d = -1;
    if (me && coop_rd(me + COOP_ACTOR_POS, lp, 12))
        d = coop_dist3(dp, lp);
    said++;
    rt_log("coop: en: dummy probe: Dummy %llx (%s %08x) state %d sleep mask %08x at %.1f %.1f %.1f, %.1f m from this Link; its Real %llx state %d sleep mask %08x (slot Real: %d entries, -1 no slot)",
           (unsigned long long)dm, placed ? "placed" : "made at run time", key, ds, dmask, dp[0], dp[1], dp[2], d, (unsigned long long)real, rs, rmask, ents);
}
// A tree whose Real runs in another game and sleeps here (history/PLAN.md E42). Each game's Dummy wakes its own Real by its own graph, with
// the parameter block the Real's death needs, within 70 m of a Link (research R80). In build/run1b-1130/Treant_D five of B's ran
// while A's, 29 to 49 m from A's Link, slept 13 to 58 s on, and three of them woke within four seconds as A's Link was put
// elsewhere: the LOD skips the calc of what no camera of its own game sees (lod_hold, coop_enemy_copy.c), the Dummy's with it
// [that this kept them asleep is inferred: the probe above was off]. So such a Dummy, and no other, is held out of that skip by
// the hold lod_hold uses (bit LOD_HOLD_N + 3 of [comps+0xb0]+0x90, what main+0x4e6a4c and main+0x2b244fc set and clear [read]),
// and its own graph wakes its Real; let go once the Real is awake or none runs elsewhere.
// A tree whose Real is made and not yet in its holder's slot too: the slot's link is taken in the tree's own calc
// [inferred], so one skipped from its make on knew of no Real and was never held. In build/run3-1201/Treant_D, game A, the tree
// 131addad stood at 49 m in state 4 with "its Real 0" from 37539 on, its child made at 37539.59, and the Evermean made by name
// beside it trembled in it for 42 s, until the slot had the child (log 17571).
#define DUMMY_LOD_BIT (1u << 0x13)
#define EMPTY_HOLD_NS 20000000000ull
static int real_runs_elsewhere(uint32_t key) {   // (under the enemy lock: phase 0)
    uint64_t me = coop_ctr_me(), now = en_now();
    for (int i = 0; i < EN_N; i++) {
        const En *e = &en_tab[i];
        if (!e->used || e->id.a != key || e->id.b != EN_RT || e->life != EN_LIVE || !e->owner || e->owner == me || !e->snap_w) continue;
        uint8_t sl = e->st[(e->snap_w - 1) % EN_SNAP_N].slp;
        return (sl & 0x80) && !(sl & 1) && e->st_new_ns && now - e->st_new_ns < 3000000000ull;
    }
    return 0;
}
static uint32_t dummy_real_key(uint64_t dm) {   // (the key its Real has here, made yet or not: walk_dummies')
    uint64_t h = coop_actor_hash(dm);
    uint32_t k = h ? 0 : coop_world_spawn_key(dm);
    return h ? rel_key_of(h, en_life_no(), "Real", 0, 0) : k ? rel_key_of(k, EN_RT, "Real", 0, 0) : 0;
}
// 1: an Evermean of that key comes from a tree that stands here, awake and within the 80 m at which its graph makes its Real
// (research R80): it is not made by name beside the tree (coop_enemy.c remake_pass, which waits POOL_WAIT_NS for it).
int coop_enemy_rel_dummy_key(uint32_t key) {
    static Dummies d;
    uint64_t me = coop_player_actor();
    float lp[3], dp[3];
    if (!key || !me || !coop_rd(me + COOP_ACTOR_POS, lp, 12)) return 0;
    d.n = 0;
    coop_actors_all(dummy_one, &d);
    for (int i = 0; i < d.n; i++) {
        int32_t ds = 0;
        int ents = -1;
        if (!coop_rd(d.a[i] + COOP_ACTOR_STATE, &ds, 4) || ds < 2 || ds > 5 || !coop_rd(d.a[i] + COOP_ACTOR_POS, dp, 12)) continue;
        float x = dp[0] - lp[0], y = dp[1] - lp[1], z = dp[2] - lp[2];
        if (x * x + y * y + z * z >= 80.f * 80.f || dummy_real_key(d.a[i]) != key) continue;
        holder_slot(d.a[i], &ents);
        return ents > 0;
    }
    return 0;
}
static void dummy_wake(const Dummies *d) {
    static struct { uint64_t dm, lod, since; uint8_t done; } held[32];   // (done: held EMPTY_HOLD_NS with its slot still empty, let go till its Evermean runs nowhere else)
    for (int i = 0; i < d->n; i++) {
        int ents = -1, slot = -1, has = -1;
        uint64_t dm = d->a[i], real = holder_slot(dm, &ents), lod = coop_rd_ptr(coop_actor_comps(dm) + 0xb0);
        uint32_t key = real ? coop_enemy_rel_key(real) : ents > 0 ? dummy_real_key(dm) : 0;
        int32_t rs = real ? 0 : 3, ds = 0;
        coop_rd(dm + COOP_ACTOR_STATE, &ds, 4);
        if (real) coop_rd(real + COOP_ACTOR_STATE, &rs, 4);
        int elsewhere = key && lod && COOP_STATE_ASLEEP(rs) && ds >= 2 && ds <= 5 && real_runs_elsewhere(key), want = elsewhere;
        for (int k = 0; k < 32; k++) { if (held[k].dm == dm) has = k; else if (!held[k].dm && slot < 0) slot = k; }
        if (has >= 0 && held[has].lod != lod) held[has].dm = 0, slot = has, has = -1;   // (another actor in its memory)
        if (has >= 0 && real) held[has].done = 0, held[has].since = en_now();
        else if (has >= 0 && !held[has].done && en_now() - held[has].since > EMPTY_HOLD_NS) held[has].done = 1;
        if (has >= 0 && held[has].done) want = 0;
        if (want ? has < 0 && slot < 0 : has < 0) continue;
        // (asked anew each time: another tree made at the same address with the same component has no bit of it)
        if (want) __atomic_fetch_or((uint32_t *)(uintptr_t)(lod + 0x90), DUMMY_LOD_BIT, __ATOMIC_SEQ_CST);
        else __atomic_fetch_and((uint32_t *)(uintptr_t)(lod + 0x90), ~DUMMY_LOD_BIT, __ATOMIC_SEQ_CST);
        if (want && has >= 0) continue;
        if (want) held[slot].dm = dm, held[slot].lod = lod, held[slot].since = en_now(), held[slot].done = 0;
        else if (!held[has].done || !elsewhere) held[has].dm = 0;   // (a done one stays noted, so it is not held anew)
        else if (held[has].done == 2) continue;   // (said)
        else held[has].done = 2;
        static unsigned said;
        if (said++ < 60) rt_log("coop: en: dummy: the tree %llx (state %d) %s: its Real %llx (%08x, state %d) %s", (unsigned long long)dm, (int)ds, want ? "held out of the LOD's skip" : "let go",
                                (unsigned long long)real, key, (int)rs, want ? "sleeps here and runs in another game" : elsewhere ? "did not come into its slot" : rs == 3 || rs == 6 ? "runs nowhere else" : "is awake");
    }
    for (int k = 0; k < 32; k++) {   // (a tree that is not in the list any more: let go of, when it is still there and is that tree)
        int here = 0;
        for (int i = 0; i < d->n && !here; i++) here = d->a[i] == held[k].dm;
        if (here || !held[k].dm) continue;
        char nm[48] = "";
        if (strstr(coop_actor_name(held[k].dm, nm, sizeof nm), "Dummy") && coop_rd_ptr(coop_actor_comps(held[k].dm) + 0xb0) == held[k].lod)
            __atomic_fetch_and((uint32_t *)(uintptr_t)(held[k].lod + 0x90), ~DUMMY_LOD_BIT, __ATOMIC_SEQ_CST);
        held[k].dm = 0;
    }
}
static void walk_dummies(uint32_t frame) {
    static Dummies d;
    d.n = 0;
    coop_actors_all(dummy_one, &d);
    for (int i = 0; i < d.n; i++) {
        uint64_t h = coop_actor_hash(d.a[i]);
        uint32_t k = h ? 0 : coop_world_spawn_key(d.a[i]);
        if (h) walk_holder(d.a[i], h, en_life_no(), frame);
        else if (k) walk_holder(d.a[i], k, EN_RT, frame);
        dummy_probe(d.a[i], h ? (uint32_t)h : k, h != 0);
    }
    dummy_wake(&d);
}
// An Evermean another game runs awake with no actor here: the trees are looked at then, ten times a second while it lasts and
// not at the next second's look (2 of them were 1.8 and 2.5 s late, build/run2-1130/Treant_D).
static int treant_wanted(void) {
    uint64_t me = coop_ctr_me(), now = en_now();
    for (int i = 0; i < EN_N; i++) {
        const En *e = &en_tab[i];
        if (!e->used || e->id.b != EN_RT || e->cell >= 0 || e->life != EN_LIVE || !e->owner || e->owner == me || !e->snap_w || !en_is_treant(e->name)) continue;
        uint8_t sl = e->st[(e->snap_w - 1) % EN_SNAP_N].slp;
        if ((sl & 0x80) && !(sl & 1) && e->st_new_ns && now - e->st_new_ns < 3000000000ull) return 1;
    }
    return 0;
}
// (phase 0, coop_enemy.c, under its lock) each enemy entry with an actor here, once in ten frames
void en_rel_phase0(void) {
    uint32_t frame = coop_sess_frame_no();
    static uint32_t last, last_d;
    if (frame - last_d >= 6 && treant_wanted()) last_d = frame, walk_dummies(frame);
    if (frame - last < 10) return;
    last = frame;
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->life != EN_LIVE || e->cell < 0 || !e->actor || !coop_actor_is(e->actor, e->gen)) continue;
        walk_holder(e->actor, e->id.a, e->id.b, frame);
        walk_shooter(e->actor, e->id.a, e->id.b, frame);
        walk_weakpoints(e->actor, e->id.a, e->id.b, frame);
        wpb_watch(e, frame);   // ("A weak point's break, carried")
    }
    wpk_watch(frame);   // ("A keyed weak point's break, carried")
    if (frame - last_d >= 60) last_d = frame, walk_dummies(frame);
    for (int i = 0; i < REL_N; i++) {   // (a child gone, or another actor in its memory: let go of)
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_relaxed);
        if (c && (!rel_is(&rel[i], c) || (!coop_actor_live(c) && frame - rel[i].seen > 60))) atomic_store(&rel[i].child, 0), atomic_fetch_sub(&rel_n_used, 1);
    }
    // (each child's spawn-sync key is its relation's: a child keyed before under another key, its place, is keyed again)
    for (int i = 0; i < REL_N; i++) {
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_acquire);
        if (rel_live(&rel[i], c)) coop_spawn_key_child(c, atomic_load_explicit(&rel[i].key, memory_order_relaxed));
    }
}
uint32_t coop_enemy_rel_key(uint64_t child) {   // 0: no relation known
    if (!child || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++)
        if (atomic_load_explicit(&rel[i].child, memory_order_acquire) == child && rel_is(&rel[i], child)) return atomic_load_explicit(&rel[i].key, memory_order_relaxed);
    return 0;
}
// A holder child's parent actor here and its slot's name (into kn, n bytes), 0 when the child is no holder child keyed
// here (a Shooter's reserve has no slot name).
uint64_t coop_enemy_rel_holder_parent(uint64_t child, char *kn, size_t n) {
    if (!child || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++)
        if (atomic_load_explicit(&rel[i].child, memory_order_acquire) == child && rel_is(&rel[i], child) && rel[i].kname[0] && rel_of(&rel[i], rel[i].parent)) {
            if (kn && n) snprintf(kn, n, "%s", rel[i].kname);
            return rel[i].parent;
        }
    return 0;
}
uint64_t coop_enemy_rel_holder_child(uint64_t parent, const char *kname, uint32_t *key) {   // that parent's child in that holder slot here, 0 none
    if (!parent || !kname || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++) {
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_acquire);
        if (c && rel_of(&rel[i], parent) && !strcmp(rel[i].kname, kname) && rel_live(&rel[i], c)) {
            if (key) *key = atomic_load_explicit(&rel[i].key, memory_order_relaxed);
            return c;
        }
    }
    return 0;
}
// (that parent's children in that holder slot here, or in any of its holder slots with kname NULL, each with its key,
// its index in the slot and, with kn, its slot's name; those keyed by their place only; how many, up to max)
int coop_enemy_rel_holder_children(uint64_t parent, const char *kname, uint64_t *out, uint32_t *keys, uint32_t *idx, char (*kn)[32], int max) {
    int n = 0;
    if (!parent || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N && n < max; i++) {
        uint64_t c = atomic_load_explicit(&rel[i].child, memory_order_acquire);
        if (!c || rel[i].derived || !rel_of(&rel[i], parent) || !rel[i].kname[0] || (kname && strcmp(rel[i].kname, kname)) || !rel_live(&rel[i], c)) continue;
        out[n] = c, keys[n] = atomic_load_explicit(&rel[i].key, memory_order_relaxed), idx[n] = rel[i].idx;
        if (kn) snprintf(kn[n], sizeof kn[n], "%s", rel[i].kname);
        n++;
    }
    return n;
}
// That parent's holder entry of that slot and index here whose child is that actor (walk_holder's tree: the slot's
// entries at node +0x30, each entry's +0x28 the child's actor link), 0 none: the one entry a wake of exactly that child
// is asked of (coop_enemy_copy.c holder_kid_follow).
uint64_t coop_enemy_rel_holder_entry(uint64_t parent, const char *kname, uint32_t idx, uint64_t child) {
    uint64_t H = parent && kname ? coop_rd_ptr(coop_actor_comps(parent) + 0xc8) : 0, root = H ? coop_rd_ptr(H + 0x28) : 0;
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
        if (!kp || !coop_rd(kp, kn, sizeof kn - 1) || strcmp(kn, kname) || !arr || !coop_rd(n + 0x28, &cnt, 4) || idx >= cnt || cnt > 16) continue;
        uint64_t e = coop_rd_ptr(arr + 8ull * idx);
        return e && coop_link_actor_live(e + 0x28) == child ? e : 0;
    }
    return 0;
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
        if (!e->used || e->life != EN_LIVE || e->cell < 0 || !e->actor || !coop_actor_is(e->actor, e->gen)) continue;
        uint64_t S = coop_rd_ptr(coop_actor_comps(e->actor) + 0x448), base = S ? coop_rd_ptr(S + 0x20) : 0;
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
        if (atomic_load_explicit(&rel[i].child, memory_order_acquire) == child && rel_is(&rel[i], child)) return !rel[i].kname[0];
    return 0;
}
int coop_enemy_rel_parent(uint64_t child, uint64_t *pa, uint32_t *pb) {   // the parent's identity in the enemy sync
    if (!child || !atomic_load(&rel_n_used)) return 0;
    for (int i = 0; i < REL_N; i++)
        if (atomic_load_explicit(&rel[i].child, memory_order_acquire) == child && rel_is(&rel[i], child)) { *pa = rel[i].pa, *pb = rel[i].pb; return 1; }
    return 0;
}
// ---- A holder child its owner's graph makes, carried (ENM_HOLDKID; the camp meat) ----
// A camp member's meal: its WaitAtCamp graph's node OneShotActorHolderTryRequestCreateActor (calc main+0x24f40d0)
// makes the child kept in its ActorHolder under the node's key ("CampItem": Item_Meat_01 in its hand), and
// OneShotActorHolderRequestDelete (calc main+0x24f30fc) deletes it again [read: research enemy/gaps G6 1.2, R24;
// Ghidra]. The create node takes its actor as [[[node+8]+8]+0x1f8] (main+0x9a89c4), the holder as [[actor+0x228]+0xc8]
// (main+0xc3c7f8), its key as the const char * at [[node+0x20] & ~3], and visits that key's entries (main+0x1b11d38, a
// tree from holder+0x28 ordered by strcmp of +0x18, an entry count u32 at +0x28 and an array at +0x30): each entry
// whose vtable +0x38 answers bit 0 is asked to make its actor with vtable +0x40(entry, actor, 0) (the visitor
// main+0x24f424c). The delete node's key is at [[node+0x30] & ~3]; with its byte at [node+0x20] set it deletes every
// entry's actor (main+0x24f32f4: the entry's handle, main+0x2ae6d8c), else the one at the index [[node+0x40] & ~3]
// [read]. Both node classes are refused on a copy (coop_enemy_act_deny.inc, category 4), and nothing else made the
// meat there: the object mirror copies loose objects and the spawn sync takes only enemies and their parts (above), so
// a copy played EatMeat with an empty hand (survey-droppick5, B's Bokoblin_Junior's meat for 25 s, none in A; the
// census's "Made before the other game had its maker", 2026-11-25).
// So the owner's own create is told: at the create node's entry on an enemy run here its key is noted, and when that
// key's child is live (its owner's pre-calc, every 5 frames) and is an item (an Item_ name the spawn sync does not take)
// its state is sent: live, again every 2 s while it lives, and gone at the delete node's entry or when the key holds no
// live child any more (ENM_HOLDKID, reliable; a key whose child is no item is not carried, logged once per name). The
// copy's game keeps the latest state per enemy and key, and the copy's pre-calc makes its own child the way the node
// does (its own holder's entries of that key, +0x38 then +0x40 with the copy as actor) while its owner's lives and the
// copy's does not, at most three tries 30 frames apart, and asks the delete of its own (main+0x63baa8, reason 0, as the
// node's handle delete does) once its owner's is gone. The copy's child is its own holder's, so it sits in its hand as
// its owner's does. A copy that appears while its owner's child lives gets it from the 2 s repeat. A gone word is kept
// 2 s and each look deletes what is there (the copy's create is asynchronous: its child can come after the word, as a
// camp meat gone within 0.6 s would); a live word not said again in 5 s is taken as gone (its owner's game no longer
// runs the enemy); a game that takes the enemy over carries on with the keys its copy was given, so its own look tells
// them; the delete node's one-index form (its byte at +0x20 clear) is left to that look, which tells a key gone only
// when it holds no live child (the advisor's review, 2026-11-25).
typedef struct { Enid id; uint32_t seq, life; uint8_t live, pad[3]; char key[32]; } MHoldKid;   // (life: the owner's record of that enemy, new at each actor or take-over, so its seq starting again is not taken as old)
#define HK_KEYS 2
#define HK_IN 64
static struct { uint64_t actor; uint32_t gen, life; struct { char key[32]; uint8_t st; uint32_t at, sent_at, seq; } k[HK_KEYS]; } hk_own[EN_MAP_N];   // (st 1 noted at the node, 2 carried, 3 not an item)
static struct { Enid id; uint64_t from; char key[32]; uint32_t seq, life, at, tried_at, asked_at, seen_at; uint8_t used, live, tries, asked, reasks, reasks_all; } hk_in[HK_IN];   // (asked: 1 an ask of this word answered 1, at asked_at, and none after it until 6 s pass with no child; 2 an ask under way; seen_at: a child last seen. Every stamp here is on coop_sess_run_no's clock)
static uint32_t hk_lives;   // (under hk_lk)
// (a const char * read whole, else a byte at a time up to its end: coop_rd is all or nothing, and a name near the end
// of a readable page would fail as a whole)
static int hk_rd_str(uint64_t p, char *out, size_t n) {
    memset(out, 0, n);
    if (!p) return 0;
    if (coop_rd(p, out, n - 1)) return out[0] != 0;
    for (size_t i = 0; i + 1 < n; i++) if (!coop_rd(p + i, out + i, 1) || !out[i]) break;
    return out[0] != 0;
}
static PlatMutex hk_lk = PLAT_MUTEX_INIT;
static _Atomic uint32_t n_hk_noted, n_hk_sent, n_hk_gone, n_hk_notitem, n_hk_taken, n_hk_made, n_hk_failed, n_hk_del, n_hk_noslot, n_hk_bad, n_hk_reask;
// (the slot of that key in an actor's holder: its entries' array and count; 0 none)
static uint64_t hk_slot(uint64_t actor, const char *want, uint32_t *cnt) {
    uint64_t H = coop_rd_ptr(coop_actor_comps(actor) + 0xc8), root = H ? coop_rd_ptr(H + 0x28) : 0, stack[64];
    int sp = 0, visited = 0;
    *cnt = 0;
    if (root) stack[sp++] = root;
    while (sp && visited++ < 64) {
        uint64_t n = stack[--sp], l = coop_rd_ptr(n), r = coop_rd_ptr(n + 8), kp = coop_rd_ptr(n + 0x18), arr = coop_rd_ptr(n + 0x30);
        if (l && sp < 64) stack[sp++] = l;
        if (r && sp < 64) stack[sp++] = r;
        char kn[32] = "";
        uint32_t c = 0;
        if (!kp || !hk_rd_str(kp, kn, sizeof kn) || strcmp(kn, want) || !arr || !coop_rd(n + 0x28, &c, 4) || c > 16) continue;
        *cnt = c;
        return arr;
    }
    return 0;
}
static int hk_live(uint64_t actor, const char *key, uint64_t *out, int max) {   // (that key's live children, up to max)
    uint32_t cnt = 0;
    uint64_t arr = hk_slot(actor, key, &cnt);
    int n = 0;
    for (uint32_t i = 0; arr && i < cnt && n < max; i++) {
        uint64_t e = coop_rd_ptr(arr + 8ull * i), ch = e ? coop_link_actor_live(e + 0x28) : 0;
        if (ch && ch != actor) out[n++] = ch;
    }
    return n;
}
// (coop_enemy_copy.c's lift check) 1: body is the copy's own child under a key its owner's game told of, a meal this code made
// on it: its lift is the copy's to make. Refused as any lift by a copy is, the meat was made and lay loose, put to its owner's
// place by the carry sync every second, 0.2 to 1.3 m off each time (build/sessions/20261129-215655, 43726 to 43738, history/PLAN.md D14)
int en_holdkid_own(uint64_t actor, uint64_t body) {
    EnCell *m = en_cell_of(actor);
    int16_t ei = m ? atomic_load(&m->en) : -1;
    if (ei < 0 || ei >= EN_N || !en_tab[ei].used || !body) return 0;
    Enid id = en_tab[ei].id;
    char key[4][32];
    int nk = 0, own = 0;
    plat_mutex_lock(&hk_lk);
    for (int j = 0; j < HK_IN && nk < 4; j++) if (hk_in[j].used && hk_in[j].live && enid_eq(hk_in[j].id, id)) memcpy(key[nk++], hk_in[j].key, 32);
    plat_mutex_unlock(&hk_lk);
    for (int k = 0; k < nk && !own; k++) {
        uint64_t ch[4];
        int n = hk_live(actor, key[k], ch, 4);
        for (int i = 0; i < n; i++) if (ch[i] == body) own = 1;
    }
    return own;
}
static int hk_item(uint64_t ch, char *nm, size_t n) {
    coop_actor_name(ch, nm, n);
    return !strncmp(nm, "Item_", 5) && !coop_enemy_spawn_synced(nm);
}
// (a word made under hk_lk and sent after it is let go, so hk_lk is never held while en_lock is waited for)
static void hk_word(MHoldKid *q, int16_t ei, int cell, int k, int live) {
    memset(q, 0, sizeof *q);
    q->id = en_tab[ei].id, q->seq = ++hk_own[cell].k[k].seq, q->life = hk_own[cell].life, q->live = (uint8_t)live;
    snprintf(q->key, sizeof q->key, "%s", hk_own[cell].k[k].key);
    hk_own[cell].k[k].sent_at = coop_sess_run_no();
}
static void hk_send(const MHoldKid *q, int n) {
    if (!n) return;
    coop_lock_wait(&en_lock);   // (the actor's update thread: the outbox is the co-op tick's)
    for (int i = 0; i < n; i++) en_send_all(ENM_HOLDKID, &q[i], sizeof q[i]), atomic_fetch_add_explicit(q[i].live ? &n_hk_sent : &n_hk_gone, 1, memory_order_relaxed);
    plat_mutex_unlock(&en_lock);
}
// (the counts, once in 30 s when one changed: tools/coop/session_features.py reads this line)
static void hk_counts(void) {
    static _Atomic uint32_t last_f, last_sum;
    uint32_t f = coop_sess_frame_no(), lf = atomic_load(&last_f);
    if (f - lf < 1800 || !atomic_compare_exchange_strong(&last_f, &lf, f)) return;
    uint32_t v[11] = {atomic_load(&n_hk_noted), atomic_load(&n_hk_sent), atomic_load(&n_hk_gone), atomic_load(&n_hk_notitem), atomic_load(&n_hk_taken),
                      atomic_load(&n_hk_made), atomic_load(&n_hk_failed), atomic_load(&n_hk_del), atomic_load(&n_hk_noslot), atomic_load(&n_hk_bad),
                      atomic_load(&n_hk_reask)};
    uint32_t sum = 0;
    for (int i = 0; i < 11; i++) sum += v[i];
    if (sum == atomic_exchange(&last_sum, sum)) return;
    rt_log("coop: en: holder child: %u keys noted at the create node, %u told live, %u told gone, %u not items; %u words taken, %u children made, %u makes failed, %u deleted, %u with no such key, %u words refused, %u asked again with no child, in all",
           v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10]);
}
// From en_copy_hook at the create node's (del 0) or the delete node's (del 1) calc entry, x0 the node: the game's own
// call runs after it (0).
int en_holdkid_hook(Cpu *c, int del) {
    uint64_t node = c->x[0], a = node > 0x10000 ? coop_rd_ptr(node + 8) : 0, b = a ? coop_rd_ptr(a + 8) : 0, actor = b ? coop_rd_ptr(b + 0x1f8) : 0;
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return 0;
    int16_t ei = atomic_load(&m->en);
    if (ei < 0 || ei >= EN_N || !en_tab[ei].used) return 0;
    uint64_t pp = coop_rd_ptr(node + (del ? 0x30 : 0x20)), kp = pp > 0x10000 ? coop_rd_ptr(pp & ~3ull) : 0;
    char key[32] = "";
    if (!kp || !hk_rd_str(kp, key, sizeof key)) return 0;
    int cell = en_cell(m);
    MHoldKid q[1];
    int nq = 0;
    plat_mutex_lock(&hk_lk);
    if (hk_own[cell].actor != actor || hk_own[cell].gen != en_tab[ei].gen) memset(&hk_own[cell], 0, sizeof hk_own[cell]), hk_own[cell].actor = actor, hk_own[cell].gen = en_tab[ei].gen, hk_own[cell].life = ++hk_lives;
    int k = -1, fr = -1;
    for (int j = 0; j < HK_KEYS; j++) {
        if (hk_own[cell].k[j].st && !strcmp(hk_own[cell].k[j].key, key)) k = j;
        else if (!hk_own[cell].k[j].st && fr < 0) fr = j;
    }
    uint64_t allp = del ? coop_rd_ptr(node + 0x20) : 0;
    uint8_t all = 0;
    if (del && !(allp > 0x10000 && coop_rd(allp, &all, 1))) all = 0;
    if (del && all) {   // (its owner's delete of every entry: told at once when carried. A delete of one index is left to
                        // the pre-calc's look, which tells the key gone only when it holds no live child)
        if (k >= 0 && hk_own[cell].k[k].st == 2) hk_word(&q[nq++], ei, cell, k, 0);
        if (k >= 0 && hk_own[cell].k[k].st != 3) hk_own[cell].k[k].st = 0;
    } else if (del) {
    } else if (k < 0 && fr >= 0) {
        snprintf(hk_own[cell].k[fr].key, sizeof hk_own[cell].k[fr].key, "%s", key);
        hk_own[cell].k[fr].st = 1, hk_own[cell].k[fr].at = coop_sess_run_no();
        atomic_fetch_add_explicit(&n_hk_noted, 1, memory_order_relaxed);
    } else if (k >= 0 && hk_own[cell].k[k].st == 0) hk_own[cell].k[k].st = 1, hk_own[cell].k[k].at = coop_sess_run_no();
    plat_mutex_unlock(&hk_lk);
    hk_send(q, nq);
    return 0;
}
// The hold-kid's waits are all on one clock, coop_sess_run_no: the frames this game's world ran. The session's frame
// count goes on through a menu (60 a second through B's pause in moves-r4's frame rows) while no enemy's calc runs, so
// a wait on it would end at the first look after a long menu, a create still to finish (the lead's review,
// 2026-11-25). Each enemy is looked at once 5 of those frames have passed since its last look, at any rate its calc
// runs (a far copy's calc may not run each frame), not on frames whose number divides by 5.
static uint32_t hk_look_own[EN_MAP_N], hk_look_copy[EN_MAP_N];   // (per map cell: the clock at its last look, 0 none)
static int hk_due(uint32_t *last, uint32_t f) {
    if (*last && f - *last < 5) return 0;
    *last = f ? f : 1;
    return 1;
}
// The owner's pre-calc (coop_enemy_fx.c en_fx_owned): its noted keys' children looked at every 5 running frames.
void en_holdkid_owned(uint64_t actor, EnCell *m) {
    uint32_t f = coop_sess_run_no();
    int cell = en_cell(m);
    if (!hk_due(&hk_look_own[cell], f)) return;
    hk_counts();
    int16_t ei = atomic_load(&m->en);
    if (ei < 0 || ei >= EN_N || !en_tab[ei].used) return;
    MHoldKid q[HK_KEYS];
    int nq = 0;
    char said_nm[HK_KEYS][48], said_key[HK_KEYS][32];
    int nsaid = 0;
    plat_mutex_lock(&hk_lk);
    if (hk_own[cell].actor != actor || hk_own[cell].gen != en_tab[ei].gen) {
        // (first seen run here: a game that takes an enemy over carries on with the children its copy was given, so
        // its own look tells them live and gone; the words it kept as a copy are let go of)
        memset(&hk_own[cell], 0, sizeof hk_own[cell]), hk_own[cell].actor = actor, hk_own[cell].gen = en_tab[ei].gen, hk_own[cell].life = ++hk_lives;
        int k = 0;
        for (int j = 0; j < HK_IN; j++) {
            if (!hk_in[j].used || !enid_eq(hk_in[j].id, en_tab[ei].id)) continue;
            if (hk_in[j].live && k < HK_KEYS) snprintf(hk_own[cell].k[k].key, sizeof hk_own[cell].k[k].key, "%s", hk_in[j].key), hk_own[cell].k[k].st = 2, hk_own[cell].k[k].sent_at = f, k++;
            hk_in[j].used = 0;
        }
    }
    for (int k = 0; k < HK_KEYS; k++) {
        uint8_t st = hk_own[cell].k[k].st;
        if (st != 1 && st != 2) continue;
        uint64_t ch[4];
        int n = hk_live(actor, hk_own[cell].k[k].key, ch, 4);
        if (st == 1) {
            if (!n) { if (f - hk_own[cell].k[k].at > 90) hk_own[cell].k[k].st = 0; continue; }   // (the node made none: an entry already full, or the create failed)
            char nm[48];
            if (!hk_item(ch[0], nm, sizeof nm)) {
                hk_own[cell].k[k].st = 3;
                atomic_fetch_add_explicit(&n_hk_notitem, 1, memory_order_relaxed);
                static char said[16][48];   // (read and written under hk_lk only, held here)
                static int ns;
                int seen = 0;
                for (int j = 0; j < ns && !seen; j++) seen = !strcmp(said[j], nm);
                if (!seen && ns < 16) {
                    snprintf(said[ns++], sizeof said[0], "%s", nm);
                    rt_log("coop: en: holder child: %s's key %s made %s: not carried (no item, or one the spawn sync takes)", en_tab[ei].name, hk_own[cell].k[k].key, nm);
                }
                continue;
            }
            hk_own[cell].k[k].st = 2;
            hk_word(&q[nq++], ei, cell, k, 1);
            snprintf(said_nm[nsaid], sizeof said_nm[0], "%s", nm), snprintf(said_key[nsaid], sizeof said_key[0], "%s", hk_own[cell].k[k].key), nsaid++;
        } else if (!n) {
            hk_word(&q[nq++], ei, cell, k, 0);   // (gone by another way than the delete node: let go of, or its enemy's own end)
            hk_own[cell].k[k].st = 0;
        } else if (f - hk_own[cell].k[k].sent_at >= 120) hk_word(&q[nq++], ei, cell, k, 1);   // (again, for a copy that came since)
    }
    plat_mutex_unlock(&hk_lk);
    hk_send(q, nq);
    for (int i = 0; i < nsaid; i++) {
        uint32_t s = atomic_load(&n_hk_sent);
        if (s <= 20 || !(s % 100))
            rt_log("coop: en: holder child: %s %llx (run here) made %s under key %s: told to its copies (noted %u, told live %u, told gone %u, not items %u; on copies: taken %u, made %u, failed %u, deleted %u, no such key %u, refused %u)",
                   en_tab[ei].name, (unsigned long long)actor, said_nm[i], said_key[i], atomic_load(&n_hk_noted), s, atomic_load(&n_hk_gone), atomic_load(&n_hk_notitem),
                   atomic_load(&n_hk_taken), atomic_load(&n_hk_made), atomic_load(&n_hk_failed), atomic_load(&n_hk_del), atomic_load(&n_hk_noslot), atomic_load(&n_hk_bad));
    }
}
// (the enemy reader, the net thread) 1: it was one
int en_holdkid_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_HOLDKID) return 0;
    const MHoldKid *q = (const MHoldKid *)m->d;
    if (m->len != (int)sizeof *q || !memchr(q->key, 0, sizeof q->key) || !q->key[0] || q->live > 1) { atomic_fetch_add(&n_hk_bad, 1); return 1; }
    uint64_t me = coop_ctr_me();
    int ok = 0;
    for (int i = 0; i < EN_N && !ok; i++)
        ok = en_tab[i].used && enid_eq(en_tab[i].id, q->id) && en_tab[i].owner != me && en_tab[i].owner == m->from;
    if (!ok) return 1;   // (no copy of it here, or not from its owner)
    uint32_t f = coop_sess_run_no();
    plat_mutex_lock(&hk_lk);
    int at = -1, fr = -1, old = 0;
    for (int j = 0; j < HK_IN; j++) {
        if (hk_in[j].used && enid_eq(hk_in[j].id, q->id) && !strcmp(hk_in[j].key, q->key)) { at = j; break; }
        if (!hk_in[j].used && fr < 0) fr = j;
        if (hk_in[j].used && f - hk_in[j].at > f - hk_in[old].at) old = j;
    }
    if (at < 0) at = fr >= 0 ? fr : old;
    else if (hk_in[at].from == m->from && hk_in[at].life == q->life && q->seq <= hk_in[at].seq) { plat_mutex_unlock(&hk_lk); return 1; }   // (an older word of the same record)
    int fresh = !hk_in[at].used || !enid_eq(hk_in[at].id, q->id) || strcmp(hk_in[at].key, q->key) || hk_in[at].live != q->live;
    hk_in[at].id = q->id, hk_in[at].from = m->from, hk_in[at].seq = q->seq, hk_in[at].life = q->life, hk_in[at].at = f, hk_in[at].live = q->live, hk_in[at].used = 1;
    snprintf(hk_in[at].key, sizeof hk_in[at].key, "%s", q->key);
    if (fresh && q->live) hk_in[at].tries = 0, hk_in[at].asked = 0, hk_in[at].reasks = 0, hk_in[at].reasks_all = 0, hk_in[at].seen_at = 0;   // (tried_at kept: a gone word still deletes a child its last try makes late)
    plat_mutex_unlock(&hk_lk);
    atomic_fetch_add(&n_hk_taken, 1);
    return 1;
}
// The copy's pre-calc (coop_enemy_fx.c en_fx_precalc, its v registers kept there): its owner's children made or deleted
// on its own holder, every 5 frames.
void en_holdkid_copy(Cpu *c, uint64_t actor, EnCell *m) {
    uint32_t f = coop_sess_run_no();
    int cell = en_cell(m);
    if (atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY || !hk_due(&hk_look_copy[cell], f)) return;
    hk_counts();
    int16_t ei = atomic_load(&m->en);
    if (ei < 0 || ei >= EN_N || !en_tab[ei].used) return;
    Enid id = en_tab[ei].id;
    // (its owner's game paused or in a load, by its heartbeat (coop_sess_peer): its repeats stand with its world, as its
    // clock does, so its live words are not aged meanwhile; else a copy in a game that runs would take them as gone
    // after 5 s and delete a meat its owner still holds. The owner's game offers its enemies at such a stand and this
    // game may take them over, carrying the words on; the lead's review, 2026-11-25)
    int ops = coop_sess_peer(en_peer_id(en_tab[ei].owner)), owner_stands = ops == COOP_SESS_PAUSED || ops == COOP_SESS_LOADING;
    struct { char key[32]; uint8_t live; int j; } w[4];
    int nw = 0;
    plat_mutex_lock(&hk_lk);
    // (a copy now: what this game noted while it ran the enemy is let go of, so a take-over later starts from the words
    // it is given as a copy, not from its own older record of the same actor; the review, 2026-11-25)
    if (hk_own[cell].actor == actor) memset(&hk_own[cell], 0, sizeof hk_own[cell]);
    for (int j = 0; j < HK_IN && nw < 4; j++) {
        if (!hk_in[j].used || !enid_eq(hk_in[j].id, id)) continue;
        // (a live word its owner has not said again in 5 s, twice its repeat: taken as gone. Its owner's game no longer
        // runs it, or the gone word was lost with that game)
        if (hk_in[j].live && owner_stands) hk_in[j].at = f;
        else if (hk_in[j].live && f - hk_in[j].at > 300) hk_in[j].live = 0, hk_in[j].at = f;
        // (a gone word is kept 2 s, and 5 s after this game's last ask, and each look deletes what is there: the copy's
        // own create may still be making it. An enemy that goes stops its owner's repeat, so its words end so too)
        if (!hk_in[j].live && f - hk_in[j].at > 120 && (!hk_in[j].tried_at || f - hk_in[j].tried_at > 300)) { hk_in[j].used = 0; continue; }
        memcpy(w[nw].key, hk_in[j].key, 32), w[nw].live = hk_in[j].live, w[nw].j = j, nw++;
    }
    plat_mutex_unlock(&hk_lk);
    for (int i = 0; i < nw; i++) {
        uint64_t ch[4];
        int n = hk_live(actor, w[i].key, ch, 4);
        if (!w[i].live) {   // (its owner's is gone: its own deleted)
            if (!n) continue;
            uint64_t ta = tl_act_actor;
            tl_act_actor = 0;
            // (this code's delete, not told to the others as destroyed, as the equipment sync's own: coop_enemy_copy.c)
            for (int k = 0; k < n; k++) coop_deleted_here(ch[k]), coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, ch[k], 0, 0, 0), atomic_fetch_add(&n_hk_del, 1);
            tl_act_actor = ta;
            static _Atomic int said_del;
            if (atomic_fetch_add(&said_del, 1) < 30) {
                char nm[48];
                rt_log("coop: en: holder child: the copy %s %llx deletes its own under key %s, as its owner's is gone (here: words taken %u, made %u, failed %u, deleted %u, no such key %u, refused %u)",
                       coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, w[i].key, atomic_load(&n_hk_taken), atomic_load(&n_hk_made), atomic_load(&n_hk_failed),
                       atomic_load(&n_hk_del), atomic_load(&n_hk_noslot), atomic_load(&n_hk_bad));
            }
            continue;
        }
        plat_mutex_lock(&hk_lk);
        int same = enid_eq(hk_in[w[i].j].id, id) && !strcmp(hk_in[w[i].j].key, w[i].key);
        if (n) {   // (its own is there: the wait starts over, and so do the re-asks a word may make in a row)
            if (same) hk_in[w[i].j].seen_at = f, hk_in[w[i].j].reasks = 0;
            plat_mutex_unlock(&hk_lk);
            continue;
        }
        // (a taken ask whose child never came, or a child gone while its owner's word still lives: after 6 s of running
        // time with no child, since the ask or since a child was last seen, the word may be asked again, still one taken
        // ask at a time, at most 5 times in a row with no child and 20 times a word; the lead's review, 2026-11-25.
        // Longer than the 5 s a gone word is kept after the last ask for a create still making its child (above), so a
        // late child is not met by a second ask)
        if (same && hk_in[w[i].j].asked == 1 && hk_in[w[i].j].reasks < 5 && hk_in[w[i].j].reasks_all < 20) {
            uint32_t last = hk_in[w[i].j].asked_at, sa = hk_in[w[i].j].seen_at;
            if (sa && (int32_t)(sa - last) > 0) last = sa;
            if (f - last >= 360) hk_in[w[i].j].asked = 0, hk_in[w[i].j].tries = 0, hk_in[w[i].j].reasks++, hk_in[w[i].j].reasks_all++, atomic_fetch_add(&n_hk_reask, 1);
        }
        // (asked again only while no ask of this word answered 1: the create is asynchronous, and an ask taken makes its
        // child some frames later; a second taken ask would make a second child. Which create the entry's +0x40 asks and
        // what its +0x38 answers while one is pending are not read, so the copy waits on its own taken ask instead)
        int go = same && hk_in[w[i].j].live && !hk_in[w[i].j].asked && hk_in[w[i].j].tries < 3 && (!hk_in[w[i].j].tried_at || f - hk_in[w[i].j].tried_at >= 30);
        if (go) hk_in[w[i].j].tries++, hk_in[w[i].j].tried_at = f, hk_in[w[i].j].asked = 2;   // (under way: no other look asks meanwhile)
        plat_mutex_unlock(&hk_lk);
        if (!go) continue;
        uint32_t cnt = 0;
        uint64_t arr = hk_slot(actor, w[i].key, &cnt);
        int asked = 0;
        if (!arr || !cnt) atomic_fetch_add(&n_hk_noslot, 1), cnt = 0;
        uint64_t ta = tl_act_actor;
        tl_act_actor = 0;   // (not under a copy's action: the create request refuses those, coop_spawn.c)
        for (uint32_t k = 0; k < cnt; k++) {   // (as the node's visitor main+0x24f424c: each entry ready to make, asked to)
            uint64_t e = coop_rd_ptr(arr + 8ull * k), vt = e ? coop_rd_ptr(e) : 0, f38 = vt ? coop_rd_ptr(vt + 0x38) : 0, f40 = vt ? coop_rd_ptr(vt + 0x40) : 0;
            if (!f38 || !f40 || !(coop_guest_call(c, f38, e, 0, 0, 0) & 1)) continue;
            if (coop_guest_call(c, f40, e, actor, 0, 0) & 1) asked++;
            else atomic_fetch_add(&n_hk_failed, 1);
        }
        tl_act_actor = ta;
        if (asked) atomic_fetch_add(&n_hk_made, (uint32_t)asked);
        plat_mutex_lock(&hk_lk);
        if (enid_eq(hk_in[w[i].j].id, id) && !strcmp(hk_in[w[i].j].key, w[i].key) && hk_in[w[i].j].asked == 2) hk_in[w[i].j].asked = asked ? 1 : 0, hk_in[w[i].j].asked_at = f;
        plat_mutex_unlock(&hk_lk);
        if (!cnt) continue;
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 30) {
            char nm[48];
            rt_log("coop: en: holder child: the copy %s %llx makes its own under key %s, as its owner's lives (entries %u, asked %d; here: words taken %u, made %u, failed %u, deleted %u, no such key %u, refused %u)",
                   coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, w[i].key, cnt, asked, atomic_load(&n_hk_taken), atomic_load(&n_hk_made), atomic_load(&n_hk_failed),
                   atomic_load(&n_hk_del), atomic_load(&n_hk_noslot), atomic_load(&n_hk_bad));
        }
    }
}
