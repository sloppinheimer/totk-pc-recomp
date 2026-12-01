// Co-op: entities, the identity of actors and the events of the hooks (docs/coop/entity-sync.md sections
// 4 and 10, cited as S).
//
// A Zonai device the game makes here gets its Eid where the game marks the actor created: the create hook decides
// what the request is (ours, a map actor, an Autobuild part, a capsule opening, another creator's) and remembers it
// by the request's pool record; the hook on the function that marks an actor created finds that record on the new
// actor and posts the decision to the ring. Any other actor becomes an entity when it is an end of a glue, and takes
// its Eid from the name the object mirror has for it, so two games that enter one thing mint one entity.
// The hooks post what they see (creates, deletes, deaths, glue, grabs, hits); phase 0 turns the events into state.
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctn.h"
#include "coop_ctr.h"
#include "coop_ent.h"
#include "coop_ent_msg.h"
#include "coop_game.h"
#include "coop_net.h"
#include "dispatch.h"
#include "host.h"
#include "layout.h"

void coop_lock_wait(PlatMutex *m);
int coop_obj_ident(uint64_t a, int *owner, uint32_t *id);        // coop_players.c (the tick's tables)
uint64_t coop_obj_find(int owner, uint32_t id, const char *name);
int coop_is_copy(uint64_t a);
int coop_obj_made_here(uint64_t actor);                           // the mirror's own test of "made by this game"
void coop_obj_entity(uint64_t actor);
int coop_actor_placed(uint64_t a);                                // coop_world.c: an actor of the map's placement
uint32_t coop_actor_world_key(uint64_t a);
int ent_ring_take(Ev *out);
void ent_held_hint(uint64_t actor);
int coop_ent_strand_hook(Cpu *c, uint64_t off);

// ---- The create hooks (S 4.2) ----------------------------------------------------------------------------------------------------
static struct { _Atomic uint64_t r; _Atomic uint32_t info; } pend[PEND_N];   // pool record -> decision | batch << 8
static __thread int creating;
void coop_ent_creating(int on) { creating = on; }   // set around every create this code asks (coop_game.c, the maker)
static _Atomic uint32_t stand_in_capsules, pend_full;

// A row is claimed by a compare-exchange to a reserved value, so two threads never take one free row; its decision is
// stored before its record. Rows older than 10 s are free again (a request that failed never reaches the second hook).
static int64_t pend_ms[PEND_N];
static void pend_set(uint64_t r, uint32_t info) {
    int64_t now = ent_ms();
    for (int i = 0; i < PEND_N; i++) {
        uint64_t have = atomic_load_explicit(&pend[i].r, memory_order_relaxed);
        if (have != r) continue;
        if (info) atomic_store(&pend[i].info, info), pend_ms[i] = now;
        else atomic_store(&pend[i].r, 0);
        return;
    }
    if (!info) return;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < PEND_N; i++) {
            uint64_t have = atomic_load(&pend[i].r);
            if (have == 1 || (have && (!pass || now - pend_ms[i] < 10000))) continue;   // (pass 1 takes a row left over for 10 s)
            if (!atomic_compare_exchange_strong(&pend[i].r, &have, 1)) continue;
            atomic_store(&pend[i].info, info), pend_ms[i] = now;
            atomic_store(&pend[i].r, r);
            return;
        }
    atomic_fetch_add(&pend_full, 1);
}
// Ice on water (PLAN.md F15): each game makes its own, out of the same pieces: a build's frost emitter, a captain's, a fruit's field and
// what a stand-in has fused give off theirs in every game, and the manager takes a piece's order within 3 m of a block it has as that
// block's (main+0x1fb1b94 -> 0x1fb1f78), so no second one comes of it. So none is sent: the mirror would make a block no manager knows.
// Its name is taken from the manager's own create, below (it has one, "Obj_FreezeBoard_A_02", written at main+0xea538c).
static char ice_nm[64];
static _Atomic int ice_have, ice_unsent;
int coop_ent_ice_made(uint64_t a, const char *nm) {   // (the object mirror's scan asks it of what it would send: coop_players.c prop_fn)
    int coop_actor_placed(uint64_t a);   // coop_world.c
    if (!atomic_load_explicit(&ice_unsent, memory_order_relaxed)) atomic_store(&ice_unsent, 1);
    return atomic_load_explicit(&ice_have, memory_order_acquire) == 2 && !strcmp(nm, ice_nm) && !coop_actor_placed(a);
}
int coop_ent_ice_unsent(void) { return atomic_load_explicit(&ice_unsent, memory_order_relaxed); }   // (that scan has the line)
// main+0x599670, the asynchronous create request: (mgr, &name, arg, handle x3, lane, placement record x5, ...). It is
// run inside the hook; afterwards [x3] is the pool record R the request made.
int coop_ent_create_hook(Cpu *c, uint64_t addr) {
    static __thread int inner;
    if (inner) { inner = 0; return 0; }
    char nm[64] = "";
    uint64_t np = coop_rd_ptr(c->x[1]), x3 = c->x[3], x5 = c->x[5], lr = c->x[30] - MOD_MAIN_BASE;
    int ours = creating;
    if (np) coop_rd(np, nm, sizeof nm - 1);
    if (lr == 0x1fb2924) {   // the record for PLAN.md F15: the ice manager's create (main+0x1fb2858, from its update main+0xea494c)
        static _Atomic uint32_t n;
        uint32_t q = atomic_fetch_add(&n, 1) + 1;
        if (q <= 40 || !(q & (q - 1))) rt_log("coop: ice: the game makes %s here, t %.3f (%u so far)", nm[0] ? nm : "an unnamed one", plat_now_ns() / 1e9, q);
        int none = 0;
        if (nm[0] && atomic_compare_exchange_strong(&ice_have, &none, 1)) memcpy(ice_nm, nm, sizeof ice_nm), atomic_store_explicit(&ice_have, 2, memory_order_release);
    }
    uint32_t dec = DEC_NONE;
    static _Atomic uint32_t batch = 1;
    static _Atomic int64_t batch_ms;
    if (ours || x5) dec = DEC_NONE;   // (ours: bound by its handle, S 4.1; a placement record: a map actor)
    else if (lr == 0x1d3bb98) {       // the Autobuild part maker: one batch per maker run
        int64_t now = ent_ms();
        if (now - atomic_exchange(&batch_ms, now) > 500) atomic_fetch_add(&batch, 1);
        dec = DEC_MINT_PREVIEW | (atomic_load(&batch) & 0xff) << 8;
    } else if (strncmp(nm, "SpObj_", 6) || strstr(nm, "Capsule")) dec = DEC_NONE;
    else if (lr == 0x1b7f8c8) {       // a capsule opening into its device: its Player is [(x3 - 0x3e88) +0x18]
        if (coop_rd_ptr(x3 - 0x3e88 + 0x18) == coop_player_actor()) dec = DEC_MINT;
        else atomic_fetch_add(&stand_in_capsules, 1);
    } else dec = DEC_ASK_MIRROR;
    inner = 1;
    c->pc = addr;
    rt_dispatch(c);
    uint64_t r = x3 && (c->x[0] & 1) ? coop_rd_ptr(x3) : 0;
    if (r) pend_set(r, dec);
    return 1;
}
// main+0x54cb00(actor): the game marks an actor created here (the pool record R at actor +0x1b8 gets status 3 and the
// actor at R +8). Run inside the hook, then the record is looked up. The read before the wrap is a plain load: the
// function runs for every actor in the making, and x0 is the actor it was called for.
int coop_ent_created_hook(Cpu *c, uint64_t addr) {
    static __thread int inner;
    if (inner) { inner = 0; return 0; }
    uint64_t actor = c->x[0];
    int coop_census_on(void);              // coop_check.c: the checker's census of every actor made near a Link
    void coop_census_created(uint64_t a);
    int coop_enemy_loot_binding(void);     // coop_enemy_loot.c: an item the auto placement made waits for its actor
    void coop_enemy_loot_bind(uint64_t a, const char *nm);
    int coop_spawn_at_mark_on(void);       // coop_spawn_sync.c: an enemy marked created goes to the spawn sync
    void coop_actor_marked(uint64_t a);
    int cen = coop_census_on(), bind = coop_enemy_loot_binding(), spm = coop_spawn_at_mark_on();
    if (!actor || !*(uint64_t *)(uintptr_t)(actor + 0x1b8)) return 0;
    // (main+0x54cb00 is the actor's state machine: it makes one, and it ends one, +0x28's bit 17 asked by the delete
    // (main+0x63baa8). One asked to go is no make: a thing made before the record began, whose making record is still at
    // +0x1b8, came here as its place was left and read "made in this game alone", build/root-both's eight at 67925.015)
    uint32_t asked = 0;
    coop_rd(actor + 0x28, &asked, 4);
    inner = 1;
    c->pc = addr;
    rt_dispatch(c);
    if (spm) coop_actor_marked(actor);
    if (cen && !(asked >> 17 & 1)) coop_census_created(actor);
    if (bind) { char bn[48]; coop_enemy_loot_bind(actor, coop_actor_name(actor, bn, sizeof bn)); }
    uint64_t r = *(uint64_t *)(uintptr_t)(actor + 0x1b8);
    if (!r || (*(uint32_t *)(uintptr_t)r & 0xffff) != 3 || *(uint64_t *)(uintptr_t)(r + 8) != actor) return 1;
    for (int i = 0; i < PEND_N; i++) {
        if (atomic_load_explicit(&pend[i].r, memory_order_relaxed) != r) continue;
        uint32_t info = atomic_load(&pend[i].info);
        atomic_store(&pend[i].r, 0);
        Ev ev = {0};
        ev.kind = EV_CREATED, ev.actor = actor, ev.gen = ctn_gen_of(actor), ev.decision = (uint8_t)(info & 0xff), ev.batch = (uint8_t)(info >> 8);
        if (ev.decision) ent_post(&ev);
        break;
    }
    return 1;
}
// The test bench (coop_ent_bench.c): a device it made and claimed gets an identity as one this player put out.
void coop_ent_test_mint(uint64_t actor) {
    Ev ev = {0};
    ev.kind = EV_CREATED, ev.actor = actor, ev.gen = ctn_gen_of(actor), ev.decision = DEC_MINT;
    ent_post(&ev);
}
// main+0xa1bc30, the synchronous create (placement record in x3): none of its callers read makes a device; a device
// name through it is logged.
int coop_ent_create_sync_hook(Cpu *c) {
    char nm[64] = "";
    uint64_t np = coop_rd_ptr(c->x[1]);
    static _Atomic int said;
    if (c->x[3] || !np || !coop_rd(np, nm, sizeof nm - 1) || strncmp(nm, "SpObj_", 6)) return 0;
    if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: ent: a device (%s) made by the synchronous create from main+%#llx: not given an identity there", nm, (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
    return 0;
}

// ---- The delete and death hooks (S 10.3, 10.4) ------------------------------------------------------------------------------------
// main+0x63baa8(actor, reason), for an entity's actor only: run inside the hook and posted when it answered 1 (an
// accepted request; later ones answer 0), with the reason, the return address and the load flag as read then.
int coop_ent_delete_hook(Cpu *c, uint64_t addr) {
    static __thread int inner;
    if (inner) { inner = 0; return 0; }
    uint64_t actor = c->x[0];
    if (!ent_set_has(ENT_SET_ENT, actor)) return 0;
    Ev ev = {0};
    ev.kind = EV_DELETE, ev.actor = actor, ev.gen = ctn_gen_of(actor), ev.reason = (uint32_t)c->x[1], ev.lr = c->x[30] - MOD_MAIN_BASE;
    ev.flag = (uint8_t)((coop_ent_ours_delete() ? 1 : 0) | (ent_loading() ? 2 : 0));
    inner = 1;
    c->pc = addr;
    rt_dispatch(c);
    if (c->x[0] & 1) ent_post(&ev);
    return 1;
}
void coop_ent_death_seen(uint64_t actor, uint32_t kind) {   // an accepted death request (coop_life.c, after G4)
    if (!ent_set_has(ENT_SET_OWNED, actor)) return;
    Ev ev = {0};
    ev.kind = EV_DEATH, ev.actor = actor, ev.gen = ctn_gen_of(actor), ev.reason = kind;
    ent_post(&ev);
}
void coop_ent_glue_made(uint64_t ba, uint64_t bb, uint64_t edge) {   // the bond maker's wrap, a non-zero edge (coop_life.c)
    Ev ev = {0};
    ev.kind = EV_GLUE, ev.actor = ba, ev.a2 = bb, ev.edge = edge;
    ent_post(&ev);
}
void coop_ent_structure_event(void) {   // a bond made, an edge removed (coop_life.c)
    static _Atomic int64_t last;
    int64_t now = ent_ms();
    if (now - atomic_exchange(&last, now) < 5) return;   // (many edges of one change: one event)
    Ev ev = {0};
    ev.kind = EV_STRUCT;
    ent_post(&ev);
}
void coop_ent_grab_seen(uint64_t spr, uint64_t holder) {   // main+0x1c0b83c: an Ultrahand took hold
    Ev ev = {0};
    ev.kind = EV_GRAB, ev.actor = spr, ev.a2 = holder;
    ent_post(&ev);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 200) rt_log("coop: ent: %lld an Ultrahand takes hold (SPR %llx)", (long long)ent_ms(), (unsigned long long)spr);
}
void coop_ent_toggle_seen(uint64_t actor, int want) {   // a hit here on a device another game owns: the state wanted
    Ev ev = {0};
    ev.kind = EV_TOGGLE, ev.actor = actor, ev.gen = ctn_gen_of(actor), ev.flag = (uint8_t)want;
    ent_post(&ev);
}
void coop_ent_switch_seen(uint64_t actor, uint8_t bits) {   // a switch event put on such a device (a jump attack)
    Ev ev = {0};
    ev.kind = EV_SWITCH, ev.actor = actor, ev.gen = ctn_gen_of(actor), ev.flag = bits;
    ent_post(&ev);
}
// The seat claim main+0x502e60(rider component, stick handle, mode, seat): refused for this Link on a stick of an
// island whose owner holds or rides it (S 5.6). Every refusal of the game's own returns before any write.
int coop_ent_seat_hook(Cpu *c) {
    uint64_t rider = c->x[0], h = c->x[1];
    if (!rider || !h || coop_rd_ptr(rider + 0x18) != coop_player_actor()) return 0;
    uint64_t slot = coop_rd_ptr(h + 8), stick = 0;
    uint32_t id = 0, sid = 0;
    if (slot && coop_rd(h + 0x10, &id, 4) && id != ~0u && coop_rd(slot + 0x48, &sid, 4) && sid == id) stick = coop_rd_ptr(slot + 0x40);
    if (!ent_set_has(ENT_SET_REFUSE_STICK, stick)) return 0;
    static _Atomic int64_t said;
    int64_t now = ent_ms();
    if (now - atomic_exchange(&said, now) > 2000) rt_log("coop: ent: this Link may not take a stick its owner holds or rides: the seat is refused");
    c->x[0] = 0;
    return 1;
}
// The new hooks of this file and of coop_ent_rec.c, from coop_spawn.c coop_hook.
int coop_ent_hook(Cpu *c, uint64_t addr) {
    uint64_t off = addr - MOD_MAIN_BASE;
    if (off == 0x54cb00) return coop_ent_created_hook(c, addr);
    if (off == 0x599670) return coop_ent_create_hook(c, addr);
    if (off == 0xa1bc30) return coop_ent_create_sync_hook(c);
    if (off == 0x502e60) { int coop_mount_ride_hook(Cpu *c); return coop_mount_ride_hook(c) || coop_ent_seat_hook(c); }   // (a horse's seat: coop_mount.c)
    if (off == 0x190f034 || off == 0x191642c || off == 0x190d924) return coop_ent_strand_hook(c, off);
    return 0;
}

// ---- The mirror asked (S 4.4): phase 0 asks, the co-op tick answers a tick later ----------------------------------------------------
#define ENTER_N 32
static struct {
    uint64_t actor; uint32_t gen; uint8_t kind, answered, has_pair, is_copy, made_here; int owner; uint32_t id; int64_t ms;
} enter[ENTER_N];   // kind 1: an end of a glue; 2: a device another creator made (ASK_MIRROR)
static void enter_ask(uint64_t actor, uint8_t kind) {
    int f = -1;
    uint32_t gen = ctn_gen_of(actor);
    for (int i = 0; i < ENTER_N; i++) {
        if (enter[i].actor == actor) {
            if (enter[i].gen == gen) return;
            f = i;   // (asked of an actor that went; this one is another at its address: its question instead)
            break;
        }
        if (f < 0 && !enter[i].actor) f = i;
    }
    if (f < 0) { ent_full("mirror question"); return; }
    memset(&enter[f], 0, sizeof enter[f]);
    enter[f].actor = actor, enter[f].gen = gen, enter[f].kind = kind, enter[f].ms = ent_ms();
}
void ent_mirror_forget(uint64_t actor) { if (actor) enter_ask(actor, 3); }
void ent_enter_glued(Cpu *c, uint64_t actor) {
    (void)c;
    char nm[48];
    if (!actor || !ctn_alive(actor) || !ctn_spr(actor) || ent_by_actor(actor)) return;
    coop_actor_name(actor, nm, sizeof nm);
    if (!strncmp(nm, "Player", 6)) return;
    // (A part that is fused, or being fused (attachment state [comps+0x120]+0x420 2 to 5), was stated as gone. Its glue may be
    // there still: of the steps of a Fuse only one breaks it, main+0x474040 (main+0x455e10), each tick while its item is put away;
    // with the weapon in hand it goes by the strain. Entered again, the others made it again in the build and lost it again.)
    uint64_t t = coop_rd_ptr(actor + 0x228), k = t ? coop_rd_ptr(t + 0x120) : 0;
    int32_t fs = 0;
    if (k && coop_rd(k + 0x420, &fs, 4) && fs >= 2 && fs <= 5) {
        static uint64_t said;
        static int64_t said_ms;
        if (said != actor || ent_ms() - said_ms > 1000) said = actor, said_ms = ent_ms(), rt_log("coop: ent: %lld %s is fused (state %d) and its glue to the build is still there: no entity", (long long)ent_ms(), nm, fs);
        return;
    }
    enter_ask(actor, 1);
}
// On the co-op tick, where the mirror's tables live.
void coop_ent_mirror_tick(void) {
    coop_lock_wait(&ent_lock);
    for (int i = 0; i < ENTER_N; i++) {
        if (!enter[i].actor || enter[i].answered) continue;
        if (enter[i].kind == 3) { coop_obj_entity(enter[i].actor), enter[i].answered = 1; continue; }   // (an actor minted at its create: the mirror forgets it)
        if (enter[i].kind == 2) {   // (the mirror takes some ticks to call an object made here: asked for 2 s)
            enter[i].made_here = (uint8_t)(coop_obj_made_here(enter[i].actor) != 0);
            if (!enter[i].made_here && ent_ms() - enter[i].ms < 2000) continue;
        }
        else {
            enter[i].has_pair = (uint8_t)(coop_obj_ident(enter[i].actor, &enter[i].owner, &enter[i].id) != 0);
            enter[i].is_copy = (uint8_t)(coop_is_copy(enter[i].actor) != 0);
        }
        if (enter[i].kind == 1 || enter[i].made_here) coop_obj_entity(enter[i].actor);
        enter[i].answered = 1;
    }
    for (int i = 0; i < ENT_N; i++) {   // a pair received: the actor the mirror has for it
        Ent *e = &ents[i];
        if (!e->used || !e->mir_id || e->mir_resolved || e->actor || (e->left_ms && ent_ms() - e->left_ms < 1000)) continue;
        uint64_t a = coop_obj_find(e->mir_owner, e->mir_id, e->name);
        if (!a && ent_ms() - e->entered_ms < 1000) continue;   // (asked again until 1 s has passed: a keyed scan runs once a second)
        e->mir_actor = a, e->mir_copy = (uint8_t)(a && coop_is_copy(a)), e->mir_resolved = 1;
        if (a) coop_obj_entity(a);
    }
    plat_mutex_unlock(&ent_lock);
}
static void entered(uint64_t actor, uint32_t gen, int has_pair, int owner, uint32_t id, int is_copy) {
    uint64_t me = coop_ctr_me();
    Eid eid;
    uint8_t flags = 0;
    if (!me || !ctn_alive_as(actor, gen) || ent_by_actor(actor)) return;
    int map = coop_actor_placed(actor);
    if (map) {   // S 4.3: the key the mirror holds for it, else its world key; computed once, stored
        uint32_t key = has_pair && (id & COOP_OBJ_KEYED) ? id & ~COOP_OBJ_KEYED : coop_actor_world_key(actor) & ~COOP_OBJ_KEYED;
        eid = (Eid){0, key}, flags = ENT_MAP, id = COOP_OBJ_KEYED | key, has_pair = 1, owner = 0;
    } else if (has_pair && !(id & COOP_OBJ_KEYED)) {
        uint64_t oinc = coop_ctr_incarnation(owner);
        if (!oinc) oinc = me;
        eid = (Eid){oinc, 0x80000000u | id};
        if (is_copy) flags = ENT_COPY;
    } else {
        eid = (Eid){me, ent_mint_serial()}, has_pair = 0;
        if (ent_saved_hold(actor, gen)) flags = ENT_HELD;   // (it may have stood here before: looked at first, coop_ent_saved.c)
    }
    Ent *e = ent_new(eid);
    if (!e) return;
    ent_bind(e, actor);
    e->flags |= flags, e->mir_known = 1;
    if (has_pair) e->mir_owner = (uint8_t)owner, e->mir_id = id, e->mir_resolved = 1, e->mir_actor = actor;
    if (!e->owner) e->owner = me, e->epoch = e->epoch + 1;   // (nobody's: claimed, above the epoch it had)
    else if (e->owner != me && !e->epoch) e->owner = me, e->epoch = 1;   // (a row another game stated first keeps its owner)
    if (e->life == LIFE_FREE) e->life = LIFE_LIVE;
    ent_mark_due(e);
    char b[24];
    rt_log("coop: ent: %lld %s (%s) is an entity now: an end of a glue (%s)", (long long)ent_ms(), ent_eid_str(e->id, b), e->name,
           map ? "a map object" : has_pair ? (is_copy ? "the mirror's copy of another player's object" : "an object of this game the mirror sent") : "known to no one else");
}

// ---- Step 2: the ring (S 10) ------------------------------------------------------------------------------------------------------------
static struct { uint64_t actor; uint32_t gen, kind; int64_t ms; } died[64];
static int died_i;
static int died_kind(uint64_t actor, uint32_t gen, uint32_t *kind) {
    for (int i = 0; i < 64; i++) if (died[i].actor == actor && died[i].gen == gen && ent_ms() - died[i].ms < 10000) { *kind = died[i].kind; return 1; }
    return 0;
}
int coop_fuse_mine(uint64_t actor);   // coop_players.c: fused to this Link's gear
static Ent *ent_by_actor_raw(uint64_t actor) {   // by pointer alone: the actor of a delete event may be past its states already
    for (int i = 0; actor && i < ENT_N; i++) if (ents[i].used && ents[i].actor == actor) return &ents[i];
    return NULL;
}
void ent_ring_events(Cpu *c) {
    Ev ev;
    uint64_t me = coop_ctr_me();
    int64_t now = ent_ms();
    char b[24];
    static uint32_t lost_seen;
    uint32_t ent_ring_lost(void);
    if (ent_ring_lost() != lost_seen) {   // an overflow: every owned entity is read again by step 3 (S 10)
        lost_seen = ent_ring_lost();
        rt_log("coop: ent: the event ring overflowed (%u events lost so far): the world is read again", lost_seen);
        ent_mark_due(&ents[0]);
    }
    // the mirror's answers
    for (int i = 0; i < ENTER_N; i++) {
        if (!enter[i].actor) continue;
        if (!enter[i].answered) { if (now - enter[i].ms > 5000) enter[i].actor = 0; continue; }
        if (enter[i].kind == 1) entered(enter[i].actor, enter[i].gen, enter[i].has_pair, enter[i].owner, enter[i].id, enter[i].is_copy);
        else if (enter[i].kind == 3) { }
        else if (enter[i].made_here && me && ctn_alive_as(enter[i].actor, enter[i].gen) && !ent_by_actor(enter[i].actor)) {
            Ent *e = ent_new((Eid){me, ent_mint_serial()});
            if (e) ent_bind(e, enter[i].actor), e->owner = me, e->epoch = 1, e->mir_known = 1, enter[i].kind = 3, enter[i].answered = 0;
            if (e) continue;   // (kept one more tick: the mirror frees its row for it)
        }
        enter[i].actor = 0;
    }
    while (ent_ring_take(&ev)) {
        switch (ev.kind) {
        case EV_CREATED: {
            if (!me || !ctn_alive_as(ev.actor, ev.gen) || ent_by_actor(ev.actor)) break;
            if (ev.decision == DEC_ASK_MIRROR) { enter_ask(ev.actor, 2); break; }
            Ent *e = ent_new((Eid){me, ent_mint_serial()});
            if (!e) break;
            ent_bind(e, ev.actor);
            e->owner = me, e->epoch = 1, e->mir_known = 1;
            if (ev.decision == DEC_MINT_PREVIEW) e->flags |= ENT_PREVIEW, e->batch = ev.batch, e->holo_seen = 0, e->preview_ms = now;
            enter_ask(ev.actor, 3);   // (the mirror may have taken it as an object in the frame before: it forgets it)
            if (ctn_part_green(ev.actor)) e->flags |= ENT_GREEN;
            rt_log("coop: ent: %lld %s (%s) made here%s", (long long)now, ent_eid_str(e->id, b), e->name, ev.decision == DEC_MINT_PREVIEW ? " by an Autobuild (a preview until it is confirmed)" : "");
            break;
        }
        case EV_GLUE: rec_glue_made(c, &ev); break;
        case EV_STRUCT: ent_mark_due(&ents[0]); break;
        case EV_DEATH: {
            died[died_i % 64].actor = ev.actor, died[died_i % 64].gen = ev.gen, died[died_i % 64].kind = ev.reason, died[died_i++ % 64].ms = now;
            Ent *e = ent_by_actor_raw(ev.actor);
            static struct { Eid e; uint32_t kind; int64_t ms; } said[16];
            static int said_i;
            int again = 0;
            if (!e || e->gen != ev.gen || e->owner != me || e->life != LIFE_LIVE || (e->flags & ENT_UNTOLD)) break;
            for (int i = 0; i < 16; i++) again |= eid_eq(said[i].e, e->id) && said[i].kind == ev.reason && now - said[i].ms < 3000;
            if (again) break;   // (some rules ask every frame: once per entity and kind in 3 s)
            said[said_i % 16].e = e->id, said[said_i % 16].kind = ev.reason, said[said_i++ % 16].ms = now;
            own_death(e, (uint8_t)ev.reason);   // the other games replay it on their copies
            break;
        }
        case EV_DELETE: {
            Ent *e = ent_by_actor_raw(ev.actor);
            uint32_t kind = 0xff;
            if (!e || e->gen != ev.gen) break;
            if (ev.flag & 1) break;                                   // a delete this code asked
            if (e->flags & ENT_UNTOLD) { ent_drop(e); break; }        // a cancelled hologram, a thing nothing was told of: nothing is sent (S 4.6)
            if (e->owner != me || e->life != LIFE_LIVE) break;        // a copy's going is local (S 5.8)
            int dead = died_kind(ev.actor, ev.gen, &kind);
            uint64_t lr = ev.lr;
            // Reason 0 is the game's "delete this actor": every death procedure (straight, through the deferring wrapper
            // or its later runner), the lapse and green-kill fallbacks, a pick-up. The unloads have their own reasons
            // (3, 4, 5, 6, 7, 10). So reason 0 is a destroy, but for a refused creation (from main+0x54db94).
            (void)dead;
            int destroy = ev.reason == 0 || ev.reason == 2;
            if (ev.reason == 2) kind = 0xff;
            if (ev.reason == 0 && lr == 0x54db94) break;              // a refused creation
            if (ev.flag & 2) destroy = 0;                             // the teardown of a load: an unload
            if (destroy) {
                rt_log("coop: ent: %lld %s (%s) destroyed here (reason %u from main+%#llx, death kind %u)", (long long)now, ent_eid_str(e->id, b), e->name, ev.reason, (unsigned long long)lr, kind);
                e->life = LIFE_DEAD, e->death_kind = (uint8_t)kind, e->dead_ms = now;
                own_owe_ent(e, -1);
                ent_mark_due(e);
            } else {
                rt_log("coop: ent: %lld %s (%s) unloads here (reason %u from main+%#llx%s): offered", (long long)now, ent_eid_str(e->id, b), e->name, ev.reason,
                       (unsigned long long)lr, ev.flag & 2 ? ", loading" : "");
                e->unload_ms = now;
                own_unload(c, e);
            }
            break;
        }
        case EV_GRAB:
            // (the SPR's actor, found among the entities; whether this Link is the holder is read at once after, by
            // coop_held_here. A thing that is no entity is the mirror's.)
            for (int i = 0; i < ENT_N; i++) if (ents[i].used && ents[i].actor && ctn_spr(ents[i].actor) == ev.actor) { ent_held_hint(ents[i].actor); break; }
            break;
        case EV_TOGGLE: case EV_SWITCH: {
            Ent *e = ent_by_actor(ev.actor);
            if (e && e->owner != me && e->owner) own_req(e, ev.kind == EV_TOGGLE ? 1 : 2, ev.flag);
            break;
        }
        default: break;
        }
    }
    // S 4.6: a preview is cleared for a whole maker run together: when no part of the run is a hologram any more (SPR
    // +0x20 bit 51) and no SPR has a bond queued (+0x2b0), or a second after the last hologram bit went. Counted from
    // the confirm, not from the hologram's making: a design can be aimed for a long time.
    for (int i = 0; i < ENT_N; i++) {
        Ent *e = &ents[i];
        if (!e->used || !(e->flags & ENT_PREVIEW)) continue;
        // A preview whose actor is gone with no delete seen (it went before its row was in the published set the
        // delete hook reads) is a cancelled one: dropped. Kept, it never confirmed, its run never ended, and the copy
        // maker waited on it for good (code review 3).
        if (!e->actor || !ctn_alive_as(e->actor, e->gen)) { ent_drop(e); continue; }
        int holo = 0, queued_any = 0, seen = 1;
        for (int k = 0; k < ENT_N; k++) {
            Ent *o = &ents[k];
            if (!o->used || !(o->flags & ENT_PREVIEW) || o->batch != e->batch) continue;
            uint64_t spr = o->actor ? ctn_spr(o->actor) : 0, f20 = 0;
            int32_t queued = 0;
            if (!spr || !coop_rd(spr + 0x20, &f20, 8)) holo = 1;
            else if (f20 >> 51 & 1) holo = 1, o->holo_seen = 1;
            else if (coop_rd(spr + 0x2b0, &queued, 4) && queued) queued_any = 1;
            seen &= o->holo_seen;   // (each part by itself: the screen's own actors of the same run show the bit at once and go)
        }
        if (holo) { e->make_ms = 0; continue; }
        // The parts of an Autobuild are there a second or two before the hologram bit is on them (the Autobuild screen
        // is still open: SPR +0x20 read 0x2 then, 0xc014000000002 once the design was picked, a bench run). A run
        // whose hologram has not been seen yet is not confirmed by the bit being clear: it waits for the bit, with no
        // limit (a limit of 30 s stated the Autobuild screen's own parts of a player who looked at one design that
        // long, code review 3). Said once a minute while it waits.
        if (!seen) {
            static int64_t said;
            if (now - e->preview_ms > 60000 && now - said > 60000)
                said = now, rt_log("coop: ent: %lld parts of a part maker's run of this game have shown no hologram for over a minute: they stay this game's alone", (long long)now);
            continue;
        }
        if (!e->make_ms) e->make_ms = now;   // (confirmed: every hologram bit is clear)
        if (queued_any && now - e->make_ms < 1000) continue;
        // The mark of a part made from zonaite (SPR +0x150 bit 0) is not yet there in the frame the hologram bits go:
        // read then, a Fanplane of four green parts was stated as plain and the other game drew plain parts (a bench
        // run). 0.4 s more, and a part that turns green later still is taken below.
        if (now - e->make_ms < 400) continue;
        uint8_t batch = e->batch;
        int parts = 0, green = 0;
        for (int k = 0; k < ENT_N; k++) if (ents[k].used && (ents[k].flags & ENT_PREVIEW) && ents[k].batch == batch) {
            ents[k].flags &= (uint8_t)~ENT_PREVIEW, ents[k].make_ms = 0, parts++;
            if (ents[k].actor && ctn_part_green(ents[k].actor)) ents[k].flags |= ENT_GREEN, green++;
        }
        rt_log("coop: ent: %lld an Autobuild of this game is confirmed: %d parts, %d made from zonaite", (long long)now, parts, green);
        ent_mark_due(e);
    }
    for (int i = 0; i < ENT_N; i++) {   // (a part that reads green only after it was stated: said, and stated again)
        Ent *e = &ents[i];
        if (!e->used || e->owner != me || !e->actor || e->life != LIFE_LIVE || (e->flags & (ENT_PREVIEW | ENT_GREEN)) || !ctn_part_green(e->actor)) continue;
        e->flags |= ENT_GREEN;
        rt_log("coop: ent: %lld %s reads as made from zonaite only now, after it was stated: stated again", (long long)now, ent_eid_str(e->id, b));
        own_owe_ent(e, -1);
        ent_mark_due(e);
    }
    // An entity that this Link has fused (coop_players.c "A fused object"): its actor is the attachment of this Link's weapon
    // or shield now, not a thing in the world. One of this game's is stated as gone by a plain delete, and let go of without
    // one here. Kept, the other games went on showing it, at the weapon's place. One another game owns: that game is asked
    // (REQ_FUSED) to let its own go; here it is let go of at once, and for 12 s no statement of its owner brings a copy of
    // it back (stmt_apply), after which an owner that never answered is followed again.
    void own_fused_tick(Cpu *c);   // coop_ent_own.c
    own_fused_tick(c);
    for (int i = 0; i < ENT_N; i++) {
        Ent *e = &ents[i];
        if (!e->used || !e->owner || e->owner == me || !e->actor || e->life != LIFE_LIVE || !coop_fuse_mine(e->actor)) continue;
        rt_log("coop: ent: %lld %s (%s), another game's, is fused to this Link's gear: its owner is asked to let its own go", (long long)now, ent_eid_str(e->id, b), e->name);
        e->life = LIFE_DEAD, e->death_kind = 0xff, e->dead_ms = now, e->fused_until = now + 12000;
        own_req(e, REQ_FUSED, 0);
        ent_unbind(e);
        ent_mark_due(e);
    }
    for (int i = 0; i < ENT_N; i++) {
        Ent *e = &ents[i];
        if (!e->used || e->owner != me || !e->actor || e->life != LIFE_LIVE || (e->flags & ENT_UNTOLD) || !coop_fuse_mine(e->actor)) continue;
        rt_log("coop: ent: %lld %s (%s) is fused to this Link's gear: stated as gone", (long long)now, ent_eid_str(e->id, b), e->name);
        e->life = LIFE_DEAD, e->death_kind = 0xff, e->dead_ms = now;
        own_owe_ent(e, -1);
        ent_mark_due(e);
        ent_unbind(e);
    }
}

// ---- Step 4: creates of copies that completed (S 4.1) ------------------------------------------------------------------------------------
void ent_creates(Cpu *c) {
    int64_t now = ent_ms();
    for (int i = 0; i < ENT_N; i++) {
        Ent *e = &ents[i];
        if (!e->used || !e->making) continue;
        if (ent_loading()) { coop_handle_release(c, e->handle), e->making = 0; continue; }
        int st = coop_handle_status(e->handle);
        if (st == 3) {
            uint64_t ref = 0, a = coop_claim(c, e->handle, e->link, &ref);
            e->making = 0;
            if (a) ent_bind(e, a), e->flags |= ENT_COPY, ent_mark_due(e);
            else e->death_ms = now;   // (the claim gave no actor: not asked again for 5 s)
        } else if (st == 4 || now - e->make_ms > 10000) {
            char b[24];
            rt_log("coop: ent: %lld the copy of %s (%s) was not made (%s): tried again after a wait", (long long)now, ent_eid_str(e->id, b), e->name, st == 4 ? "the create failed" : "no answer in 10 s");
            coop_handle_release(c, e->handle), e->making = 0, e->death_ms = now, e->why = WHY_CREATE_FAILED;
        }
    }
}
