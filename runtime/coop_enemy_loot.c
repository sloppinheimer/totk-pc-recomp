// What a dying enemy leaves, in every game once (docs/coop/enemy-sync.md B.9; research R13, G8).
//
// A copy rolls and makes no drops (both the reserve and the release of its death sit under the death component's
// "no drops" bit, which a copy has), so loot is made in the owner's game alone, by main+0x1c78060: one create request
// (main+0x599670) per item with the dying enemy as creator. The object mirror (coop_objects.c prop_fn) sent a new loose
// object only when it first saw it within 6 m of this Link and nearer it than any stand-in, and never a Weapon_ within
// 3 m of an enemy: loot of a kill far from the owner's Link, or by the other player's blow, and every weapon an enemy
// let fall, stayed in the owner's game alone. Here the owner's game notes each item as it is asked for, and each weapon
// an enemy it runs lets go of (the drop request main+0x1b738e4(equipment user, request, slot)), and the mirror takes
// the noted ones as this game's made objects wherever they are.
//
// A noted drop is tied to its dropper's death, not to a time (the tester's Hinox play, 2026-11-20: only the game that
// ran the Hinox showed its eleven drops). main+0x1c78060's x1 is the dropper (it reads the dropper's place at +0x2b4
// and its death component) [read]. For a death that waits (a Hinox's, and most enemies' in the thirteenth survey) the
// items are made asleep at the death's start and woken at its end [read: facts/enemies.md 9.4], and the object
// mirror's scan sees an actor only once it runs its calc, so a Hinox's loot came to the mirror about 7 s after its ask,
// and a note kept 300 frames had gone by then. A note now waits while its dropper is there and 10 s after it has gone
// (at most 4 min), for an object of its name within 20 m of where the dropper was. Read with it, in the mirror
// (coop_objects.c prop_fn): a note was used up by any object of its name the scan saw, also one already made (a kill's
// first Item_Enemy_07 could take its sibling's note on the next scan), and a taken object was still held to the
// new-objects gate of a load or warp and then never asked again; and the place a note was held to was any dying
// enemy's at the ask, which the dropper is not yet. So an object made for a note is not asked again (made_ring), a note
// stays taken until its object is made, a noted drop is made past that gate, and a note's place is its dropper's. Each
// note, made or given up, goes to the audit record ("loot"; tools/coop/sync_audit.py loot-missing), and a note given up
// says why.
//
// An actor in the tables below is its address with its id (+0x10): the game gives a gone actor's memory to the next one,
// above all at a travel (the tester's Talus play, 2026-11-29, game 2: one address was a Moblin's dropped horn, then a
// bow, then a Talus's ore). made_ring held addresses alone and kept them for good, so at that travel a placed chest, a
// placed WildHorseCreateTag and others in old drops' memory were sent as drops, and made a second time in the other
// game, and the ore's own note was never taken (docs/coop/enemy-sync.md 6).
//
// The kill counters: a copy's own death record arms the counters' writer (main+0xb28394(record)) as the owner's does,
// so both games added one to DefeatedNum and the like, and the shared value went up by two. On a copy the record's
// "done" bit (byte +0x30 bit 3) is set at the writer's entry, which then does nothing.
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_enemy.h"
#include "coop_game.h"
#include "coop_math.h"
#include "coop_net.h"
#include "coop_state.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_check.h"
#include "coop_ctn.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_loot.h"
#include "coop_ent.h"
#include "coop_players.h"
#include "coop_destroys.h"
#include "coop_objects.h"
#include "coop_star.h"
#include "coop_world.h"
#include "coop_enemy_held.h"


#define LOOT_N 48
#define PEND_N 96
#define PEND_GRACE 600          // frames a note waits after its dropper has gone (its items wake at its death's end)
#define PEND_MAX (60 * 240)     // and at most, from its ask
#define PEND_NEAR_M 20.0f       // an object of its name within this of where its dropper was, at the ask or last
#define PEND_LATE 3600          // past PEND_GRACE, until so many frames from its dropper's end, a note with no object yet looks farther off:
#define PEND_FAR_M 40.0f        // it rolled or fell away, so a drop is not lost by its note's age
// The noted drops (above). state: 0 free, 2 waiting for its object, 3 taken (the mirror's candidate, not made yet).
// Written under pend_lock: the ask comes on its dropper's thread, the mirror's scan and phase 0 on others.
typedef struct {
    uint8_t state, has_at, autop;   // autop: an item this game's auto placement made (coop_enemy_loot_note_auto), not a drop
    uint8_t resv, woke;         // resv: a reserved drop (made asleep, released later: "Reserved drops" below); woke: its actor has run since
    uint32_t wake, bound_at;    // (resv) the frame its actor was first seen running (the drop's rules count from there), and the bind's
    char name[48], by[48];      // the item, and its dropper's name
    uint64_t dropper, taken;    // the dropper (main+0x1c78060's x1), and the object the mirror took for it
    uint32_t dropper_id, taken_id;   // their +0x10 then
    _Atomic uint64_t bound;     // (autop, resv) its actor, bound when the game handed it over (coop_enemy_loot_bind)
    uint64_t cell;              // (autop, resv) the create's handle cell (the slot's): the request writes its pool record there
    uint32_t gen;               // (autop, resv) the bound actor's +0x10 when bound: another value there is another actor
    uint32_t frame, alive, serial, refused;   // the ask's frame, the last frame its dropper was there, its number, the mirror's refusals
    float at[3], last[3];       // where its dropper was at the ask, and last
    const char *why;            // the mirror's last reason not to take an object of its name near it
    uint8_t yield;              // the thing broke in another game too, whose drop stays (coop_enemy_loot_yield)
} Pend;
static Pend pend[PEND_N];
static atomic_flag pend_lock = ATOMIC_FLAG_INIT;
static _Atomic int n_pend, n_letgo;   // (the noted drops and the let-go weapons pending: 0, nothing to look up)
static uint32_t pend_serial;
// The drops made lately (coop_enemy_loot_made frees their notes), for coop_enemy_loot_yield. Under pend_lock.
static struct { uint64_t actor; uint32_t id, frame, serial; uint8_t yield; float at[3]; char name[48], by[48]; } recent[32];
static unsigned recent_n;
static int is_still(uint64_t a, uint32_t id) { return id && coop_actor_id(a) == id; }   // still the actor that had that id, not another in its memory
static int pend_room(uint32_t frame);
static void plock(void) { while (atomic_flag_test_and_set_explicit(&pend_lock, memory_order_acquire)) ; }
static void punlock(void) { atomic_flag_clear_explicit(&pend_lock, memory_order_release); }
// The record of each note (coop_enemy_loot_audit): 1 noted, 2 made (its object's number), 3 given up (why), 4 held
// again (a made drop an enemy holds once more: its number, by the enemy's name; the mirror does not send it while held),
// 5 unreleased (a reserved drop whose item went while it slept: never in the world, so no loss; "Reserved drops").
// letgo: a weapon an enemy of this game's let go of or threw (below), not a noted drop: the same three events.
typedef struct { double t; uint8_t kind, letgo, autop, resv; char name[48], by[48]; uint32_t serial, id; float p[3]; const char *why; } LootEv;
static LootEv lev[64];
static int lev_n, lev_over;
static LootEv *ev_put(int kind, int letgo, const char *name, const char *by, uint32_t serial, const float p[3], uint32_t id, const char *why) {   // (under pend_lock)
    if (lev_n >= 64) { lev_over++; return NULL; }
    LootEv *v = &lev[lev_n++];
    v->t = plat_now_ns() / 1e9, v->kind = (uint8_t)kind, v->letgo = (uint8_t)letgo, v->autop = v->resv = 0, v->serial = serial, v->id = id, v->why = why;
    snprintf(v->name, sizeof v->name, "%s", name), snprintf(v->by, sizeof v->by, "%s", by), memcpy(v->p, p, 12);
    return v;
}
static void ev_push(int kind, const Pend *e, uint32_t id, const char *why) {
    LootEv *v = ev_put(kind, 0, e->name, e->by, e->serial, e->last, id, why);
    if (v) v->autop = e->autop, v->resv = e->resv;
}
// Objects made for a note, or for a weapon let go of: ours, never asked again (a note was used up by its own sibling).
// Each is that very actor (its id and name too), until it goes (phase 0). Written under pend_lock, the actor last.
#define MADE_N 64
static struct { _Atomic uint64_t actor; _Atomic uint32_t id; char name[48]; } made_ring[MADE_N];
static unsigned made_n;
static int made_has(uint64_t a, const char *nm) {
    for (int k = 0; k < MADE_N; k++)
        if (atomic_load_explicit(&made_ring[k].actor, memory_order_acquire) == a)
            return is_still(a, atomic_load_explicit(&made_ring[k].id, memory_order_relaxed)) && !strncmp(made_ring[k].name, nm, sizeof made_ring[k].name - 1);
    return 0;
}
static void made_put(uint64_t a) {   // (its own entry again, a free one, or the oldest)
    int k = -1;
    plock();
    for (int i = 0; i < MADE_N && k < 0; i++) if (atomic_load(&made_ring[i].actor) == a) k = i;
    for (int i = 0; i < MADE_N && k < 0; i++) if (!atomic_load(&made_ring[i].actor)) k = i;
    if (k < 0) k = (int)(made_n++ % MADE_N);
    atomic_store(&made_ring[k].actor, 0);
    atomic_store(&made_ring[k].id, coop_actor_id(a)), coop_actor_name(a, made_ring[k].name, sizeof made_ring[k].name);
    atomic_store_explicit(&made_ring[k].actor, a, memory_order_release);
    punlock();
}
static __thread uint64_t tl_dropper;
// Weapons an owned enemy let go of or threw (thrown: taken once it rests), each with the loot record's events as a noted
// drop has (history/PLAN.md "Drops in both games wherever they lie"): noted at the let-go, made with its object's number once the
// mirror makes it, or lost, with why, when the mirror has not taken it within LETGO_WAIT frames of the let-go (or has
// taken it and not made it). taken: the mirror's candidate, not made yet. The fields past actor and frame are written
// under pend_lock.
#define LETGO_WAIT 600
static struct {
    _Atomic uint64_t actor;
    _Atomic uint32_t frame, id;   // id: the actor's +0x10
    uint8_t thrown, taken;
    float last[3], at[3];
    uint32_t serial;
    char name[48], by[48];
    const char *why;   // (the mirror's last reason not to take it)
    // (phase 0's looks while it is there, "A let-go never released" below: the enemy that held it at the let-go, whether
    // the last look found it still in that enemy's slot, whether it ran its calc, how far it lay from the let-go's place,
    // and how often the mirror asked about it)
    uint64_t holder;
    uint32_t holder_id, looks;
    uint8_t inhand, ran;
    float off;
} let_go[LOOT_N];
// What a copy threw here (B.14): this game's own flying thing. It is no loose object of anyone's while it flies, and it
// is deleted once it rests (or after 10 s): the owner's game's thrown thing, at rest, is the one object that stays.
static struct { _Atomic uint64_t actor; _Atomic uint32_t id; uint32_t frame, still; _Atomic uint32_t asked, done; uint32_t kind, del; float last[3]; char name[48]; } thrown[16];   // (asked..kind: "A thrown thing breaks once"; done: the frame its end was last asked for; del: its delete)
static int letgo_is(int i, uint64_t a) {   // let_go[i] is a, that very actor
    return atomic_load(&let_go[i].actor) == a && is_still(a, atomic_load_explicit(&let_go[i].id, memory_order_relaxed));
}
static int taken_is(const Pend *e, uint64_t a) { return e->state == 3 && e->taken == a && is_still(a, e->taken_id); }
static __thread int tl_in_drop;
static _Atomic uint32_t n_items, n_weapons, n_counters;

// ---- Reserved drops ----
// main+0x1c78060 makes a drop's items two ways [read: the lifted code, its item loop]. With no reservation slot (x4 0:
// DropMgr_drop main+0x1c77af8 making them fresh) each is one create main+0x599670 with no handle cell (x3 0). With one
// (x4, from main+0x1c77d0c, the reservation) each is main+0x1c77a60(slot, ...), whose create is given the slot's +8 as
// its handle cell: the item is made asleep there and woken when the reservation is released (facts/enemies.md 9.4). The
// reservation is made at a waiting death's start (main+0x1b55ad8) and, through main+0x1b55bb4, by an AI node's enter
// (main+0x251d42c, whose vtable entry is at main+0x37e32d8), which a Kokko runs at once when it loads [read: the
// tester's play of 2026-12-18, game 1's log: each of two Animal_Kokko_A asked for Item_Material_04 in its first frame
// run here, 90 m from this Link, and a play of 2026-11-22 had six Kokkos ask at one moment]. Such a note waited 10 s,
// then up to a minute for an object of its name near the dropper, and was given up as "never sent" for an egg that was
// never in the world: the reserved egg sleeps and runs no calc, so the mirror never sees it, and a Kokko is no
// Enemy_, whose life holds a note. And had the egg been released later, nothing would have been waiting for it.
// So a reserved note keeps the create's handle cell and is bound to its actor by its pool record when the game marks
// it created, as an auto placement's note is (coop_enemy_loot_bind). While that actor sleeps the note waits, for as
// long as the actor lives; once it has run (released) the drop's usual rules hold, from that moment. One whose actor
// goes while it sleeps (its dropper unloaded, say) ends as "unreleased" (kind 5 in the record), no loss. At most
// RESV_MAX reserved notes sleep at once, so a crowded area leaves room for the drops; past that a reserved note is
// kept as any drop's is. (That the game marks a reserved item created while it sleeps is the reading of
// coop_ent_id.c coop_ent_created_hook, "every actor in the making"; a note that never binds says so in the log and
// keeps the old rules.)
#define RESV_MAX 32
static _Atomic int n_resv;   // (the reserved notes pending: 0, nothing to bind for them)
// main+0x599670's entry (coop_spawn.c): inside a drop's item loop the name asked for is noted, with its dropper.
void coop_enemy_loot_create(Cpu *c) {
    if (!tl_in_drop) return;
    uint64_t np = coop_rd_ptr(c->x[1]);
    char nm[48] = "", by[48] = "?";
    if (!np || !coop_rd(np, nm, sizeof nm - 1) || !nm[0]) return;
    uint32_t frame = coop_sess_frame_no();
    if (!frame) frame = 1;
    uint64_t d = tl_dropper;
    float at[3] = {0};
    if (d) coop_actor_name(d, by, sizeof by);
    int has_at = d && coop_rd(d + COOP_ACTOR_POS, at, 12);
    plock();
    int i = pend_room(frame);
    if (i < PEND_N) {
        Pend *e = &pend[i];
        memset(e, 0, sizeof *e);
        memcpy(e->name, nm, sizeof nm), memcpy(e->by, by, sizeof by);
        e->dropper = d, e->dropper_id = coop_actor_id(d), e->frame = e->alive = frame, e->serial = ++pend_serial, e->has_at = (uint8_t)has_at;
        memcpy(e->at, at, 12), memcpy(e->last, at, 12);
        if (c->x[3] > 0x10000 && atomic_load(&n_resv) < RESV_MAX) e->resv = 1, e->cell = c->x[3], atomic_fetch_add(&n_resv, 1);   // ("Reserved drops")
        e->state = 2;
        atomic_fetch_add(&n_pend, 1);
        ev_push(1, e, 0, NULL);
    }
    uint32_t sn = pend_serial;
    int resv = i < PEND_N && pend[i].resv;
    punlock();
    if (i == PEND_N) {
        static int said;
        if (said++ < 20) rt_log("coop: en: loot: %s's drop asks for %s, and the table of noted drops is full (%d): not noted, so not sent", by, nm, PEND_N);
        return;
    }
    if (atomic_fetch_add(&n_items, 1) < 40)
        rt_log("coop: en: loot: %s's drop asks for %s (noted drop %u%s): this game's, wherever it lands, until its death has ended", by, nm, sn,
               resv ? ", reserved: made asleep, waited for while it sleeps" : "");
}
// A drop another file knows is coming, by name, its dropper and the place it is made at (the sky dragons' parts:
// coop_dragon.c dr_items, which reads the hit that drops one before the dragon's own update makes it). Noted as a
// drop's ask is, so the object mirror takes the part as this game's made object wherever it falls.
void coop_enemy_loot_note_drop(const char *nm, uint64_t dropper, const float at[3]) {
    if (!nm || !nm[0]) return;
    uint32_t frame = coop_sess_frame_no();
    if (!frame) frame = 1;
    char by[48] = "?";
    if (dropper) coop_actor_name(dropper, by, sizeof by);
    plock();
    int i = pend_room(frame);
    uint32_t sn = 0;
    if (i < PEND_N) {
        Pend *e = &pend[i];
        memset(e, 0, sizeof *e);
        snprintf(e->name, sizeof e->name, "%s", nm), memcpy(e->by, by, sizeof by);
        e->dropper = dropper, e->dropper_id = coop_actor_id(dropper), e->frame = e->alive = frame, e->serial = sn = ++pend_serial, e->has_at = 1;
        memcpy(e->at, at, 12), memcpy(e->last, at, 12);
        e->state = 2;
        atomic_fetch_add(&n_pend, 1);
        ev_push(1, e, 0, NULL);
    }
    punlock();
    if (i == PEND_N) {
        static int said;
        if (said++ < 20) rt_log("coop: en: loot: %s drops %s, and the table of noted drops is full (%d): not noted, so not sent", by, nm, PEND_N);
        return;
    }
    if (atomic_fetch_add(&n_items, 1) < 40)
        rt_log("coop: en: loot: %s drops %s at %.0f %.0f %.0f (noted drop %u): this game's, wherever it lands", by, nm, at[0], at[1], at[2], sn);
}
// ---- Items this game's auto placement made (docs/coop/one-roll.md "The one roll by the member's own radius, and the rolled items
// announced"): coop_enemy_fx.c notes each at its create call (x30 main+0x538ca8) with its slot's place and the create's
// handle cell, as a drop is noted, by "AutoPlacement". The game marks its actor created later (main+0x54cb00): the
// note is bound to that actor by its name and its pool record (the actor's +0x1b8 is the record the request wrote into
// the handle cell: coop_ent_id.c), not by place, so an item that fell or rolled since is still its own (the lead's
// review of 48cd9d5e4). A bound actor is checked before each use, alive (state 2..6) with its +0x10 as when bound, as
// the census checks its actors (coop_check.c): picked up, unloaded or its memory another actor's, the note is given up
// at once, and nothing reads through it again. A note the mirror refuses is given up at once too, with the mirror's
// reason. The object mirror takes the bound actor as this game's made object
// even when it is at rest (coop_enemy_loot_bound: a resting item runs no calc, so the mirror's scan of the live list
// alone never sees it). A note lives while this game's Link is within AUTO_KEEP_M (xz) of its place, at most PEND_MAX
// from its ask, and takes at most AUTO_MAX of the notes, so the drops always have room.
#define AUTO_KEEP_M 300.0f
#define AUTO_MAX 48
static _Atomic int n_auto;   // (the auto notes pending: 0, nothing to bind)
static _Atomic uint32_t n_auto_noted, n_auto_full, n_auto_bound;
// (autop) its bound actor still that actor: alive, and its +0x10 as when bound
static int auto_alive(const Pend *e) {
    uint64_t a = atomic_load_explicit(&e->bound, memory_order_relaxed);
    return a && coop_actor_live(a) && coop_actor_gen_is(a, e->gen);
}
void coop_enemy_loot_note_auto(const char *nm, const float at[3], uint64_t cell) {
    uint32_t frame = coop_sess_frame_no();
    if (!frame) frame = 1;
    plock();
    int i = PEND_N;
    if (atomic_load(&n_auto) < AUTO_MAX)
        for (i = 0; i < PEND_N && pend[i].state; i++) ;
    uint32_t sn = 0;
    if (i < PEND_N) {
        Pend *e = &pend[i];
        memset(e, 0, sizeof *e);
        snprintf(e->name, sizeof e->name, "%s", nm), snprintf(e->by, sizeof e->by, "AutoPlacement");
        e->frame = e->alive = frame, e->serial = sn = ++pend_serial, e->has_at = 1, e->autop = 1, e->cell = cell;
        memcpy(e->at, at, 12), memcpy(e->last, at, 12);
        e->state = 2;
        atomic_fetch_add(&n_pend, 1), atomic_fetch_add(&n_auto, 1);
        ev_push(1, e, 0, NULL);
    }
    punlock();
    if (i == PEND_N) {
        uint32_t k = atomic_fetch_add(&n_auto_full, 1);
        if (k < 20 || !((k + 1) % 100))
            rt_log("coop: en: roll: this game's auto placement makes %s at %.0f %.0f %.0f, and its notes are full (%d of the %d): not noted, so the others do not get it (%u so far)",
                   nm, at[0], at[1], at[2], AUTO_MAX, PEND_N, k + 1);
        return;
    }
    uint32_t k = atomic_fetch_add(&n_auto_noted, 1);
    if (k < 40 || !((k + 1) % 100))
        rt_log("coop: en: roll: this game's auto placement makes %s at %.0f %.0f %.0f (noted drop %u): this game's object, sent to the others (%u so far)", nm, at[0], at[1], at[2], sn, k + 1);
}
// The game marks an actor created (coop_ent_id.c coop_ent_created_hook, main+0x54cb00, any thread): an auto note of its
// name whose handle cell holds the actor's pool record takes it. (Not at the hand-over of the create queues,
// coop_spawn_sync.c coop_actor_created: an auto-placed actor is not handed over there, and no note bound in
// build/roll-items2.)
int coop_enemy_loot_binding(void) { return atomic_load_explicit(&n_auto, memory_order_relaxed) > 0 || atomic_load_explicit(&n_resv, memory_order_relaxed) > 0; }
void coop_enemy_loot_bind(uint64_t a, const char *nm) {
    uint64_t r = 0;
    uint32_t g = 0;
    if (!coop_enemy_loot_binding() || !(r = coop_rd_ptr(a + 0x1b8)) || !coop_rd(a + 0x10, &g, 4)) return;
    int got = -1, other_name = 0, miss_sn = 0, resv = 0;
    uint64_t miss_cell = 0;
    plock();
    for (int i = 0; i < PEND_N && got < 0; i++) {   // (by the pool record alone; a name that differs is only said)
        Pend *e = &pend[i];
        if (e->state != 2 || !(e->autop || e->resv) || atomic_load_explicit(&e->bound, memory_order_relaxed) || !e->cell) continue;
        uint64_t cr = coop_rd_ptr(e->cell);
        int same = !strncmp(e->name, nm, sizeof e->name);
        // (a reserved note binds an actor of its own name alone: its cell is a reservation slot's, which the manager gives
        // to the next reservation once this one is done or failed; the auto notes keep their rule)
        if (cr == r && e->resv && !same) continue;
        if (cr == r) e->gen = g, atomic_store(&e->bound, a), got = (int)e->serial, other_name = !same, resv = e->resv, e->bound_at = coop_sess_frame_no();
        else if (same && !miss_sn) miss_sn = (int)e->serial, miss_cell = cr;
    }
    punlock();
    if (got >= 0 && resv) {   // (a reserved drop's item: "Reserved drops")
        static _Atomic uint32_t n_rb;
        uint32_t k = atomic_fetch_add(&n_rb, 1);
        if (k < 40 || !((k + 1) % 100)) rt_log("coop: en: loot: noted drop %d (%s) is the reserved actor %llx the game marked created (%u bound so far)%s", got, nm, (unsigned long long)a, k + 1, other_name ? ", though the note names another" : "");
        return;
    }
    if (got < 0) {   // (an actor of a noted name whose record is no note's: why a note did not bind, the third items run's question)
        static _Atomic uint32_t n_miss;
        uint32_t k = miss_sn ? atomic_fetch_add(&n_miss, 1) : 0;
        if (miss_sn && (k < 20 || !((k + 1) % 100)))
            rt_log("coop: en: roll: %s %llx marked created, of noted drop %d's name, its pool record %llx, the note's handle cell holds %llx: not bound (%u so far)",
                   nm, (unsigned long long)a, miss_sn, (unsigned long long)r, (unsigned long long)miss_cell, k + 1);
        return;
    }
    if (other_name) rt_log("coop: en: roll: noted drop %d binds %s %llx by its pool record, though the note names another", got, nm, (unsigned long long)a);
    uint32_t k = atomic_fetch_add(&n_auto_bound, 1);
    if (k < 40 || !((k + 1) % 100)) rt_log("coop: en: roll: noted drop %d (%s) is the actor %llx the game marked created (%u bound so far)", got, nm, (unsigned long long)a, k + 1);
}
// The bound auto notes' actors not taken yet, for the object mirror's scan (coop_objects.c report_props): fn is called
// for each that ran no calc in the last second (the scan of the live list has it otherwise), outside the lock.
void coop_enemy_loot_bound(void (*fn)(uint64_t a, void *arg), void *arg) {
    if (!atomic_load(&n_auto)) return;
    uint64_t v[AUTO_MAX];
    int n = 0;
    plock();
    for (int i = 0; i < PEND_N && n < AUTO_MAX; i++)
        // (taken, state 3, too: the take marks the note before the mirror has it among its candidates, which a full
        // candidate list or object table can refuse, and a resting actor would then never be offered again)
        if ((pend[i].state == 2 || pend[i].state == 3) && pend[i].autop && auto_alive(&pend[i])) v[n++] = atomic_load(&pend[i].bound);
    punlock();
    for (int i = 0; i < n; i++) if (!coop_world_live_now(v[i])) fn(v[i], arg);
}
static void pend_free(Pend *e) {   // (under pend_lock)
    if (e->autop) atomic_fetch_sub(&n_auto, 1);
    if (e->resv) atomic_fetch_sub(&n_resv, 1);
    e->state = 0;
    atomic_fetch_sub(&n_pend, 1);
}
static int pend_room(uint32_t frame) {   // (under pend_lock) a free entry, else the oldest drop's with no object past its 10 s, given up; PEND_N none
    int i = 0, old = PEND_N;
    while (i < PEND_N && pend[i].state) i++;
    for (int k = 0; i == PEND_N && k < PEND_N; k++)
        if (pend[k].state == 2 && !pend[k].autop && frame - pend[k].alive > PEND_GRACE && (old == PEND_N || pend[k].frame - pend[old].frame > 0x80000000u)) old = k;
    if (i == PEND_N && old < PEND_N) ev_push(3, &pend[old], 0, "no object of its name was found, and the table of noted drops was full"), pend_free(&pend[old]), i = old;
    return i;
}
// Another game says a placed thing named `by` broke there, at about `at`, and it is not here (coop_destroys.c destroy_apply;
// the sender's number is the lower one): when it broke here by itself too within the last 5 s, both games dropped. This
// game's drops of it go: those made, those taken, and those still to come once they are there (yield_tick). Things that
// fell or were pushed lie apart in the two games: 6 m. What is never sent (a single arrow, Obj_ArrowNormal_A_01) is each
// game's own and stays.
#define YIELD_M 6.0f
#define YIELD_FRAMES 300
static const char yield_why[] = "both games broke it: the lower player number's drop stays";
static int yield_near(const char *name, const char *by, const float at[3], const char *want, const float q[3]) {
    float dx = at[0] - q[0], dy = at[1] - q[1], dz = at[2] - q[2];
    return !strcmp(by, want) && strncmp(by, "Enemy_", 6) && dx * dx + dy * dy + dz * dz <= YIELD_M * YIELD_M && coop_obj_name_sent(name);
}
void coop_enemy_loot_yield(const char *by, const float at[3], int from) {
    uint32_t frame = coop_sess_frame_no();
    int n = 0;
    plock();
    for (int i = 0; i < PEND_N; i++)
        if (pend[i].state && !pend[i].autop && pend[i].has_at && !pend[i].yield && frame - pend[i].frame <= YIELD_FRAMES && yield_near(pend[i].name, pend[i].by, pend[i].at, by, at))
            pend[i].yield = 1, n++, ev_push(3, &pend[i], 0, yield_why);
    for (int i = 0; i < 32; i++)
        if (recent[i].actor && !recent[i].yield && frame - recent[i].frame <= YIELD_FRAMES && yield_near(recent[i].name, recent[i].by, recent[i].at, by, at))
            recent[i].yield = 1, n++, ev_put(3, 0, recent[i].name, recent[i].by, recent[i].serial, recent[i].at, 0, yield_why);
    punlock();
    if (n) rt_log("coop: en: loot: player %d's %s broke there in the same moment as this game's: this game's %d drops of it go, theirs stay", from, by, n);
}
static void yield_tick(Cpu *c) {   // (phase 0)
    uint64_t go[16];
    int n = 0;
    plock();
    for (int i = 0; i < PEND_N && n < 16 && atomic_load(&n_pend); i++)
        if (pend[i].state == 3 && pend[i].yield && is_still(pend[i].taken, pend[i].taken_id)) go[n++] = pend[i].taken, pend_free(&pend[i]);
    for (int i = 0; i < 32 && n < 16; i++) {
        if (!recent[i].actor || !recent[i].yield) continue;
        if (is_still(recent[i].actor, recent[i].id)) go[n++] = recent[i].actor;
        recent[i].actor = 0;
    }
    punlock();
    for (int i = 0; i < n; i++) {
        char an[48];
        if (!coop_actor_live(go[i]) || coop_held_here(go[i]) || coop_enemy_holder(go[i])) continue;   // (gone, or held by somebody: left)
        coop_actor_name(go[i], an, sizeof an);
        coop_deleted_here(go[i]);
        uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, go[i], 0, 0, 0);
        rt_log("coop: en: loot: %s, a drop both games made, deleted here (the answer %llu)", an, (unsigned long long)(r & 1));
    }
}
// Phase 0: each note's dropper, while it is there, and the notes that are over.
static void pend_tick(uint32_t frame) {
    if (!atomic_load(&n_pend)) return;
    float me[3];
    uint64_t me_a = coop_player_actor();
    int have_me = me_a && coop_rd(me_a + COOP_ACTOR_POS, me, 12);
    plock();
    for (int i = 0; i < PEND_N; i++) {
        Pend *e = &pend[i];
        if (!e->state) continue;
        char nm[48];
        float p[3];
        if (e->autop && have_me && (me[0] - e->at[0]) * (me[0] - e->at[0]) + (me[2] - e->at[2]) * (me[2] - e->at[2]) <= AUTO_KEEP_M * AUTO_KEEP_M) e->alive = frame;   // (an auto note: while this Link is near)
        if (e->autop && atomic_load_explicit(&e->bound, memory_order_relaxed) && !auto_alive(e)) {   // (its actor went before the mirror made it its own)
            ev_push(3, e, 0, "its actor went (picked up, unloaded or deleted) before the object mirror made it its own");
            static int said_gone;
            if (said_gone++ < 40) rt_log("coop: en: roll: noted drop %u (%s) given up: its actor went before the object mirror made it its own", e->serial, e->name);
            pend_free(e);
            continue;
        }
        // A reserved drop bound to its actor ("Reserved drops"): waited for while that actor sleeps, however long; ended
        // with no loss when the actor goes while it sleeps; once it has run, the rules below count from that frame.
        if (e->resv && e->state == 2 && atomic_load_explicit(&e->bound, memory_order_relaxed)) {
            uint64_t ra = atomic_load_explicit(&e->bound, memory_order_relaxed);
            if (!auto_alive(e)) {
                const char *gone = e->woke ? "its reserved item was released and went before the object mirror took it"
                                           : "its reserved item went while it slept (never released into the world)";
                ev_push(e->woke ? 3 : 5, e, 0, gone);
                static int said_rg;
                if (said_rg++ < 40) rt_log("coop: en: loot: noted drop %u (%s of %s) ended, %.1f s after its ask: %s", e->serial, e->name, e->by, (frame - e->frame) / 60.0, gone);
                pend_free(e);
                continue;
            }
            // (seen running a second and more after the bind: the seen table is kept by address alone, so within a second
            // of its making a run seen there may be the calc of the actor that had the address before)
            if (!e->woke && frame - e->bound_at > 70 && coop_world_live_now(ra)) {
                e->woke = 1, e->wake = frame;
                static int said_rw;
                if (said_rw++ < 40) rt_log("coop: en: loot: noted drop %u (%s of %s) released, %.1f s after its ask: its actor %llx runs", e->serial, e->name, e->by, (frame - e->frame) / 60.0, (unsigned long long)ra);
            }
            if (!e->woke) { e->alive = frame; continue; }   // (so its 10 s count from the release)
        }
        // (an enemy's death holds its note; any other dropper's, a tree's or a pot's, has its 10 s from the ask)
        if (e->dropper && !strncmp(e->by, "Enemy_", 6) && is_still(e->dropper, e->dropper_id) && coop_actor_live(e->dropper) &&
            !strcmp(coop_actor_name(e->dropper, nm, sizeof nm), e->by)) {
            e->alive = frame;
            if (coop_rd(e->dropper + COOP_ACTOR_POS, p, 12)) memcpy(e->last, p, 12);
        }
        uint32_t from = e->resv && e->woke ? e->wake : e->frame;   // (a released reserved drop's from its release)
        if (frame - e->alive <= PEND_GRACE && frame - from <= PEND_MAX) continue;
        // Past its 10 s a drop's note is given up only when its object is known to have gone, or after PEND_LATE, or when the
        // table needs the room (pend_room): taken and not made yet (a full table, a full list of candidates) it waits for
        // as long as the object lives; with no object yet it is looked for farther off (pend_near).
        if (!e->yield && !e->autop) {
            if (e->state == 3 && is_still(e->taken, e->taken_id) && coop_actor_live(e->taken)) continue;
            if (e->state == 2 && frame - e->alive <= PEND_LATE && frame - from <= PEND_MAX) continue;
        }
        if (e->yield) { pend_free(e); continue; }
        const char *why = e->state == 3 ? "taken by the object mirror and never made"
                          : e->refused ? e->why
                          : e->autop ? (atomic_load(&e->bound) ? "its actor was never taken by the object mirror" : "the game never marked its actor created (by its pool record)")
                          : e->resv && !atomic_load(&e->bound) ? "a reserved drop (made asleep) whose actor the game never marked created (by its pool record)"
                          : e->resv ? "its reserved item was released, and no object of its name was taken within 10 s of that"
                          : "no object of its name ran within 20 m of its dropper until 10 s after its death";
        ev_push(3, e, 0, why);
        static int said;
        if (said++ < 40) rt_log("coop: en: loot: noted drop %u (%s of %s) given up, %.1f s after its ask: %s; the other games do not get it", e->serial, e->name, e->by, (frame - e->frame) / 60.0, why);
        pend_free(e);
    }
    punlock();
}
static int pend_near(const Pend *e, uint64_t a, const float p[3]) {
    if (e->autop) { (void)p; return atomic_load_explicit(&e->bound, memory_order_relaxed) == a; }   // (its bound actor alone)
    if (e->resv && atomic_load_explicit(&e->bound, memory_order_relaxed))   // (a bound reserved drop: its actor alone, that very actor, once released)
        return e->woke && atomic_load_explicit(&e->bound, memory_order_relaxed) == a && coop_actor_gen_is(a, e->gen);
    // (an unbound one: not by place while its bind may still come, its first 10 s; past that it keeps the old rules)
    if (e->resv && coop_sess_frame_no() - e->frame <= PEND_GRACE) return 0;
    if (!e->has_at) return 1;
    for (int k = 0; k < 2; k++) {
        const float *q = k ? e->last : e->at;
        float dx = p[0] - q[0], dy = p[1] - q[1], dz = p[2] - q[2];
        float m = coop_sess_frame_no() - e->alive > PEND_GRACE ? PEND_FAR_M : PEND_NEAR_M;
        if (dx * dx + dy * dy + dz * dz <= m * m) return 1;
    }
    return 0;
}
// (under pend_lock) The waiting note of that name an object at p is for: of those pend_near takes, the one whose dropper
// was nearest it; PEND_N none. Not the first in the table: an older note looks 40 m off past its grace, and in the tester's
// play of 2026-12-18 a Bokoblin's bundle of arrows answered for another Bokoblin's, 34 m off, which had died a minute
// before (the record then gave the wrong reason for the second).
static int pend_best(const char *nm, uint64_t a, const float p[3]) {
    int best = PEND_N;
    float bd = 0;
    for (int i = 0; i < PEND_N; i++)   // (a note bound to this very actor first, before any note by place)
        if (pend[i].state == 2 && (pend[i].autop || pend[i].resv) && atomic_load_explicit(&pend[i].bound, memory_order_relaxed) == a &&
            !strncmp(pend[i].name, nm, sizeof pend[i].name) && pend_near(&pend[i], a, p)) return i;
    for (int i = 0; i < PEND_N; i++) {
        const Pend *e = &pend[i];
        if (e->state != 2 || strncmp(e->name, nm, sizeof e->name) || !pend_near(e, a, p)) continue;
        float d = 0;
        if (!e->autop && e->has_at) {
            float da = coop_dist2(p, e->at), dl = coop_dist2(p, e->last);
            d = da < dl ? da : dl;
        }
        if (best == PEND_N || d < bd) best = i, bd = d;
    }
    return best;
}
// The object mirror (coop_objects.c prop_fn) did not take an object of a noted name, for why (a reason it states).
void coop_enemy_loot_refused(uint64_t a, const char *nm, const char *why) {
    float p[3];
    if (atomic_load(&n_letgo)) {   // (a let-go weapon the mirror declines: said once per reason, which was silent before)
        static int said_lg;
        plock();
        for (int i = 0; i < LOOT_N; i++) {
            if (!letgo_is(i, a) || let_go[i].why == why) continue;
            let_go[i].why = why;
            if (said_lg++ < 40) rt_log("coop: en: loot: noted drop %u (%s let go of by %s) declined by the object mirror, %.1f s after it: %s", let_go[i].serial, let_go[i].name, let_go[i].by, (coop_sess_frame_no() - atomic_load(&let_go[i].frame)) / 60.0, why);
        }
        punlock();
    }
    if (!atomic_load(&n_pend) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    plock();
    int i = 0;
    while (i < PEND_N && !taken_is(&pend[i], a)) i++;
    if (i == PEND_N) i = pend_best(nm, a, p);
    if (i < PEND_N) {
        Pend *e = &pend[i];
        e->why = why, e->refused++;
        if (e->autop) {   // (an auto note at once: it names its actor, so the mirror's no is final; the lead's review)
            ev_push(3, e, 0, why);
            static int said_ref;
            if (said_ref++ < 40) rt_log("coop: en: roll: noted drop %u (%s) given up: the object mirror did not take it: %s", e->serial, e->name, why);
            pend_free(e);
        }
    }
    punlock();
}
// A drop this game took over from a player who left (coop_players.c): its own from now on, never asked again.
void coop_enemy_loot_adopt(uint64_t a) {
    made_put(a), coop_star_taken_over(a);
}
// The object mirror made a (taken) object its own under number id: the note is done. 0 for an item of this game's auto
// placement, 1 for a drop: what stays when this player leaves.
int coop_enemy_loot_made(uint64_t a, uint32_t id) {
    int drop = 1, star = 0;
    made_put(a);
    {   // (a shooting star this game made: the census's created hook never saw it, its create having no handle and so,
        // likely, no pool record; noted here from its announce instead, build/star-sync3; docs/coop/sky-drops.md)
        char sn[24];
        // (and its Star Fragment, Item_Ore_J, which the census of the owner's game also missed: build/star-sync6, where B
        // noted the mirror's copy at the landing and A, which made it, nothing. Given with the far reach: only these, told
        // apart here as this game's made objects, are noted within CENSUS_STAR_M)
        if (coop_census_on()) {
            coop_actor_name(a, sn, sizeof sn);
            if (!strcmp(sn, COOP_STAR_NAME) || !strcmp(sn, "Item_Ore_J")) coop_census_created_far(a);
        }
    }
    plock();
    for (int i = 0; i < LOOT_N && atomic_load(&n_letgo); i++) {
        if (!letgo_is(i, a) || !let_go[i].taken) continue;
        float p[3];
        if (!coop_rd(a + COOP_ACTOR_POS, p, 12)) memcpy(p, let_go[i].at, 12);
        ev_put(2, 1, let_go[i].name, let_go[i].by, let_go[i].serial, p, id, NULL);
        static int said;
        if (said++ < 40) rt_log("coop: en: loot: noted drop %u (%s let go of by %s) is this game's object %u, %.1f s after it", let_go[i].serial, let_go[i].name, let_go[i].by, id, (coop_sess_frame_no() - atomic_load(&let_go[i].frame)) / 60.0);
        atomic_store(&let_go[i].actor, 0), atomic_fetch_sub(&n_letgo, 1);
        break;
    }
    punlock();
    if (!atomic_load(&n_pend)) return drop;
    plock();
    for (int i = 0; i < PEND_N; i++) {
        Pend *e = &pend[i];
        if (!taken_is(e, a)) continue;
        drop = !e->autop, star = !strcmp(e->name, "Item_Ore_J") && !strcmp(e->by, COOP_STAR_NAME);
        ev_push(2, e, id, NULL);
        unsigned rk = recent_n++ % 32;
        recent[rk].actor = a, recent[rk].id = coop_actor_id(a), recent[rk].frame = e->frame, recent[rk].serial = e->serial, recent[rk].yield = e->yield;
        memcpy(recent[rk].at, e->at, 12), memcpy(recent[rk].name, e->name, sizeof e->name), memcpy(recent[rk].by, e->by, sizeof e->by);
        static int said;
        if (said++ < 40) rt_log("coop: en: loot: noted drop %u (%s of %s) is this game's object %u, %.1f s after its ask", e->serial, e->name, e->by, id, (coop_sess_frame_no() - e->frame) / 60.0);
        pend_free(e);
        break;
    }
    punlock();
    if (star) { coop_star_dropped(a, id); }
    return drop;
}
// The object mirror (coop_objects.c report_props) found a drop it made under number id held by an enemy once more (a
// let-go weapon picked up again, or a dying enemy's slot still listing it): told to the record once, as kind 4, so
// sync_audit does not take the drop it does not send while held for one missing.
void coop_enemy_loot_held(uint64_t a, uint32_t id, const char *nm, const char *holder) {
    float p[3] = {0};
    coop_rd(a + COOP_ACTOR_POS, p, 12);
    plock();
    ev_put(4, 0, nm, holder, 0, p, id, NULL);
    punlock();
}
// (audit_tick, coop_players.c) the notes since the last line: ,"loot":[...],"loot_over":n
void coop_enemy_loot_audit(FILE *f) {
    static LootEv v[64];
    plock();
    int n = lev_n, over = lev_over;
    memcpy(v, lev, sizeof(LootEv) * (size_t)n);
    lev_n = 0;
    punlock();
    static const char *const kind[8] = {"?", "noted", "made", "lost", "held", "unreleased", "?", "?"};
    fputs(",\"loot\":[", f);
    for (int i = 0; i < n; i++) {
        fprintf(f, "%s{\"t\":%.3f,\"ev\":\"%s\",\"n\":%u,\"id\":%u,\"p\":[%.2f,%.2f,%.2f],\"name\":", i ? "," : "", v[i].t, kind[v[i].kind & 7], v[i].serial, v[i].id,
                v[i].p[0], v[i].p[1], v[i].p[2]);
        coop_audit_str(f, v[i].name);
        fputs(",\"by\":", f), coop_audit_str(f, v[i].by);
        if (v[i].why) fputs(",\"why\":", f), coop_audit_str(f, v[i].why);
        if (v[i].letgo) fputs(",\"letgo\":1", f);
        if (v[i].autop) fputs(",\"auto\":1", f);
        if (v[i].resv) fputs(",\"resv\":1", f);   // (a reserved drop: it may sleep for as long as its dropper is there; "Reserved drops")   // (made by this game's auto placement, not dropped: not judged as an enemy's drop)
        fputc('}', f);
    }
    fprintf(f, "],\"loot_over\":%d", over);
}

// A weapon an enemy this game runs let go of (or threw), noted: the object mirror takes it as this game's object wherever
// it lies (coop_objects.c prop_fn, coop_enemy_loot_take). From the drop request's hook below, and from a Gibdo's stuck
// weapon its update let go of (coop_enemy_zstuck.c zs_note_drop). by: its enemy's name; at: where it was let go of.
// The noted drop's serial, 0 when it was noted already or the table is full.
int coop_enemy_loot_letgo(uint64_t w, const char *by, const float at[3], int thrown) {
    uint32_t frame = coop_sess_frame_no();
    char wn[48];
    coop_actor_name(w, wn, sizeof wn);
    plock();
    int i = 0, again = 0;
    for (; i < LOOT_N && !again; i++) again = letgo_is(i, w);   // (asked twice for one let-go: kept as it is)
    for (i = 0; i < LOOT_N && !again; i++) if (!atomic_load(&let_go[i].actor)) break;
    uint32_t sn = 0;
    if (!again && i < LOOT_N) {
        let_go[i].thrown = (uint8_t)(thrown != 0), let_go[i].taken = 0, let_go[i].why = NULL, memset(let_go[i].last, 0, 12), memcpy(let_go[i].at, at, 12);
        let_go[i].holder = coop_enemy_holder(w), let_go[i].holder_id = let_go[i].holder ? coop_actor_id(let_go[i].holder) : 0;
        let_go[i].inhand = let_go[i].holder != 0, let_go[i].ran = 0, let_go[i].looks = 0, let_go[i].off = 0;
        snprintf(let_go[i].name, sizeof let_go[i].name, "%s", wn), snprintf(let_go[i].by, sizeof let_go[i].by, "%s", by);
        let_go[i].serial = sn = ++pend_serial;
        atomic_store(&let_go[i].frame, frame ? frame : 1), atomic_store(&let_go[i].id, coop_actor_id(w)), atomic_store(&let_go[i].actor, w), atomic_fetch_add(&n_letgo, 1);
        ev_put(1, 1, wn, by, sn, at, 0, NULL);
    }
    punlock();
    if (!again && atomic_fetch_add(&n_weapons, 1) < 40) {
        if (i < LOOT_N) rt_log("coop: en: loot: %s %s its %s: a loose object of this game's from here (noted drop %u)", by, thrown ? "throws" : "lets go of", wn, sn);
        else rt_log("coop: en: loot: %s %s its %s, and the table of let-go weapons is full (%d): not noted, so not sent", by, thrown ? "throws" : "lets go of", wn, LOOT_N);
    }
    return (int)sn;
}

// ---- A drop once (the tester's Hinox play, 2026-11-29: four bundles of firewood in each game from one thrown trunk) ----
// What a broken thing leaves (main+0x1c78060, its dropper in x1) was noted and sent by every game it broke in. The hook
// was written for enemies, whose copies drop nothing, and things have copies too: the Hinox's trunk broke in its owner's
// game (two bundles, sent), in the copy's hand in the other (one, sent), and once more there as the mirror's copy of the
// thrown trunk, set off by its owner's notice (one, sent). Now a drop is not made here when it is another game's to
// leave, by what the dropper is at that moment:
//   - in the hand of an enemy's copy, or thrown by one (its owner's enemy's thing drops, wherever it breaks; a break of
//     the copy's here is told to the owner by enemy and slot, and the owner's thing then drops);
//   - set off here on another game's word (coop_players.c setoff: a made object's copy, a placed thing: a crate, a
//     barrel, an ore deposit, a tree's trunk): the game that sent the word has dropped it.
// A copy of another game's object that breaks here by itself still drops here: its owner is told it went away and deletes
// its own, which drops nothing.
// And only a drop whose items are all of names the mirror sends (x3: the count, the items at +8, 200 bytes each, the
// name's pointer first): a single arrow (Obj_ArrowNormal_A_01), a chest or an animal is never sent, so each game keeps
// its own, as before (a crate in build/play-20261129-fuse held arrows in both games). A bundle of arrows is sent since
// 2026-12-18 (coop_objects.c arrow_bundle).
// A drop refused here is another game's to send; should that player leave before it has, the thing would be in no game.
// So what was refused is kept: the items' names and counts, where, and whose it was (who set the thing off, or the player
// whose game runs the enemy; not known, anyone's). Within 10 s: listed there of late, it came, and stays by the
// leave's own rule (coop_objects.c "What a leaving player's enemies dropped"). That player gone first: made here
// (coop_left_make), named alike in every game that refused it when the thing set off names it. Refused by a game whose
// word was never to come (it had left already): not refused at all.
#define REF_N 16
static struct { uint32_t frame; int from, n; uint64_t tag; float at[3]; char name[8][48]; uint8_t cnt[8], seen[8]; } refused[REF_N];   // (seen: how many of it that player has listed at once; plock)
static int drop_owner(uint64_t d, uint64_t h, uint64_t *tag) {   // (the player whose drop it is, 0 not known)
    int p = coop_players_set_off_by(d, tag);
    EnCell *m = !p && h ? en_cell_of(h) : NULL;
    int16_t ei = m ? atomic_load_explicit(&m->en, memory_order_relaxed) : -1;
    if (!p && ei >= 0 && ei < EN_N && en_tab[ei].used) p = ent_peer_i(en_tab[ei].owner) + 1;
    return p;
}
static void refuse_note(uint64_t d, uint64_t items, int from, uint64_t tag) {
    float at[3];
    uint32_t n = 0;
    uint64_t e = coop_rd_ptr(items + 8);
    if (!coop_rd(d + COOP_ACTOR_POS, at, 12) || !e || !coop_rd(items, &n, 4)) return;
    plock();
    int k = 0;
    for (int i = 1; i < REF_N; i++) if (!refused[i].frame || (refused[k].frame && refused[i].frame - refused[k].frame > 0x80000000u)) k = i;
    memset(&refused[k], 0, sizeof refused[k]);
    refused[k].from = from, refused[k].tag = tag, memcpy(refused[k].at, at, 12);
    for (uint32_t i = 0; i < n && refused[k].n < 8; i++) {
        uint64_t np = coop_rd_ptr(e + i * 200);
        int32_t cnt = 1;
        if (!np || !coop_rd(np, refused[k].name[refused[k].n], 47) || !refused[k].name[refused[k].n][0]) continue;
        if (!coop_rd(e + i * 200 + 0xb8, &cnt, 4) || cnt < 1 || cnt > 16) cnt = 1;   // (how many of it, main+0x1c78060's loop)
        refused[k].cnt[refused[k].n++] = (uint8_t)cnt;
    }
    refused[k].frame = coop_sess_frame_no() ? coop_sess_frame_no() : 1;
    punlock();
}
static void refused_tick(void) {   // (phase 0)
    uint32_t frame = coop_sess_frame_no();
    for (int k = 0; k < REF_N; k++) {
        static typeof(refused[0]) r;   // (a copy: refuse_note fills a place from another thread)
        plock();
        r = refused[k];
        punlock();
        if (!r.frame) continue;
        NetState st;
        uint64_t age = 0;
        int here = r.from ? coop_net_remote(r.from, &st, &age) : 0;
        if (!r.from) for (int id = 1; id <= COOP_MAX_PLAYERS && !here; id++) here = coop_net_remote(id, &st, &age);
        int all = r.n > 0;   // (first listed since 2 s before the refusal: it came. Of a player who just left too, whose list stands while its Link goes)
        for (int i = 0; i < r.n; i++) {
            int n = coop_left_listed(r.from, r.name[i], r.at, 25.0f, (int)(frame - r.frame) + 120);
            if (n > r.seen[i]) r.seen[i] = (uint8_t)(n < 255 ? n : 255);
            all &= r.seen[i] >= r.cnt[i];
        }
        int done = all || (here && frame - r.frame > 600) || !here, made = 0;
        for (int i = 0; i < r.n && !here && !all; i++)
            for (int j = r.seen[i]; j < r.cnt[i]; j++) {   // (what was listed is W7's to take over, or was picked up since)
                float p[3] = {r.at[0] + 0.3f * (float)j, r.at[1] + 0.5f, r.at[2] + 0.3f * (float)i};
                coop_left_make(r.name[i], p, r.tag ? r.tag * 0x9e3779b97f4a7c15ull | 1 : 0, 0x40000000u + (uint32_t)(i * 16 + j), r.from), made++;
            }
        if (made) rt_log("coop: en: loot: a drop of %d kinds refused here for player %d, who left before all of it was listed: %d made here", r.n, r.from, made);
        plock();
        if (refused[k].frame == r.frame && refused[k].tag == r.tag) {   // (not another's place meanwhile)
            memcpy(refused[k].seen, r.seen, sizeof r.seen);
            if (done) refused[k].frame = 0;
        }
        punlock();
    }
}
// 0: made here. Else why not, for the log.
static const char *drop_others(uint64_t d, uint64_t items) {
    if (d < 0x10000 || items < 0x10000) return 0;
    const char *why = coop_players_set_off_here(d) ? "set off here on another game's word" : coop_enemy_loot_thrown(d) ? "thrown here by an enemy's copy" : 0;
    uint64_t h = why ? 0 : coop_enemy_hand_holder(d), e = coop_rd_ptr(items + 8);
    if (h && coop_enemy_role(h) == 2) why = "in the hand of an enemy's copy";
    uint32_t n = 0;
    if (!why || !e || !coop_rd(items, &n, 4) || !n || n > 64) return 0;
    for (uint32_t i = 0; i < n; i++) {
        char nm[48] = "";
        uint64_t np = coop_rd_ptr(e + i * 200);
        if (!np || !coop_rd(np, nm, sizeof nm - 1) || !nm[0] || !coop_obj_name_sent(nm)) return 0;
    }
    uint64_t tag = 0;
    int from = drop_owner(d, h, &tag), any = 0;
    NetState st;
    uint64_t age = 0;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) any |= (!from || id == from) && coop_net_remote(id, &st, &age);
    if (!any) return 0;   // (whose it was has left: made here)
    refuse_note(d, items, from, tag);
    return why;
}
// From en_copy_hook. 1: the function was run here.
int en_loot_hook(Cpu *c, uint64_t off) {
    switch (off) {
    case 0x1c78060: {   // a drop's items are made (only ever for an enemy that is no copy)
        static __thread int deep;
        if (deep) return 0;
        {   // A shooting star the object mirror made here as another game's copy dies at its landing as its owner's does,
            // and its death drops a Star Fragment (its drop table, 100 %): not made here, so this game has the owner's
            // fragment only, sent as its drop (coop_roll.c "The shooting stars").
            uint64_t d = c->x[1];
            char dn[40];
            int own = 0;
            uint32_t oid = 0;
            if (d > 0x10000 && !strcmp(coop_actor_name(d, dn, sizeof dn), COOP_STAR_NAME) &&
                coop_obj_ident(d, &own, &oid) && own != coop_net_id()) {
                static _Atomic uint32_t n_star_copy_drop;
                uint32_t k = atomic_fetch_add(&n_star_copy_drop, 1);
                if (k < 20) rt_log("coop: star: the copy %llx of player %d's star dies here: its drop is not made (%u so far)", (unsigned long long)d, own, k + 1);
                return 1;   // (x0 left: the drop returns nothing, its one return path writes no x0, and of its two callers
                            // main+0x1c77d0c sets x0 to 1 after it and main+0x1c77af8 returns at once [read: the lifted code])
            }
        }
        const char *others = drop_others(c->x[1], c->x[3]);
        if (others) {   // ("A drop once"; returned as the star's above)
            static _Atomic uint32_t n_others;
            uint32_t k = atomic_fetch_add(&n_others, 1) + 1;
            char on[48];
            if (k <= 40 || !(k & (k - 1))) rt_log("coop: en: loot: %s's drop is not made here: it is %s, whose drop is sent (%u so far)", coop_actor_name(c->x[1], on, sizeof on), others, k);
            return 1;
        }
        coop_players_broke(c->x[1]);   // (a placed thing that breaks here: told, whatever the watch of them makes of it)
        uint64_t was = tl_dropper;
        deep = 1, tl_in_drop = 1, tl_dropper = c->x[1] > 0x10000 ? c->x[1] : 0, c->pc = MOD_MAIN_BASE + off;   // (x1: the dropper)
        rt_dispatch(c);
        deep = 0, tl_in_drop = 0, tl_dropper = was;
        return 1;
    }
    case 0x1b73be4:     // (the same arguments: a throw)
    case 0x1b738e4: {   // (x0 the equipment user, x1 the request, w2 the slot): an enemy this game runs lets go of what it holds
        uint64_t eu = c->x[0], ref = eu > 0x10000 && (uint32_t)c->x[2] < EN_EQ_N ? coop_rd_ptr(eu + 0x20 + (c->x[2] & 0xff) * 0x18 + 8) : 0, w = ref ? coop_rd_ptr(ref + 0x40) : 0;
        // (the slot's own thing alone, as the held table takes it (coop_enemy_held.c coop_eq_slot_own): in the tester's
        // play of 2026-12-18 a Bokoblin's slot 5 still linked to its pipe's memory after the pipe went, where a
        // Rock_Weapon had been made meanwhile; its dying drop request on that slot was noted as a let-go of the rock,
        // which it never held, and the record called the rock never sent)
        if (w && !coop_eq_slot_own(eu, (int)(c->x[2] & 0xff), w)) return 0;
        uint64_t holder = w ? coop_enemy_holder(w) : 0;
        // (and the holder the held table names is the enemy whose equipment user lets go: coop_eq_slot_own takes a thing
        // with an equipment component in a reused record, which may be another enemy's weapon)
        if (!w || !holder || coop_enemy_role(holder) != 1 || !coop_eq_points_to(eu, holder)) return 0;
        char hn[48];
        float at[3] = {0};
        coop_actor_name(holder, hn, sizeof hn);
        if (!coop_rd(w + COOP_ACTOR_POS, at, 12)) coop_rd(holder + COOP_ACTOR_POS, at, 12);
        coop_enemy_loot_letgo(w, hn, at, off == 0x1b73be4);
        {   // the copies let go at once, not after the three looks of the held-things rule (0.8 s)
            uint8_t req[0x30] = {0};
            coop_rd(c->x[1], req, sizeof req);   // (a drop's request too: the copy drops its own with it, coop_enemy_copy.c "A dropped weapon, once")
            en_equip_event(holder, (int)(c->x[2] & 0xff), off == 0x1b73be4, req, c->x[3], c->x[4]);
        }
        return 0;
    }
    case 0xb28394: {   // the kill counters' writer (x0 the record, its actor at +0x18): not for a copy
        uint64_t rec = c->x[0], actor = rec > 0x10000 ? coop_rd_ptr(rec + 0x18) : 0;
        uint8_t b = 0;
        if (!actor || coop_enemy_role(actor) != 2 || !coop_rd(rec + 0x30, &b, 1) || (b & 8)) return 0;
        b |= 8;
        memcpy((void *)(uintptr_t)(rec + 0x30), &b, 1);
        char an[48];
        if (atomic_fetch_add(&n_counters, 1) < 20) rt_log("coop: en: loot: the kill counters of the copy %s are left to its owner's game", coop_actor_name(actor, an, sizeof an));
        return 0;
    }
    }
    return 0;
}

void en_loot_thrown(uint64_t actor) {
    plock();
    int i = 0;
    while (i < 16 && atomic_load(&thrown[i].actor)) i++;
    if (i < 16) {   // (its actor last: phase 0 and the mirror read an entry by it)
        thrown[i].frame = coop_sess_frame_no(), thrown[i].still = 0, memset(thrown[i].last, 0, 12), thrown[i].kind = thrown[i].del = 0;
        atomic_store(&thrown[i].asked, 0), atomic_store(&thrown[i].done, 0);
        coop_actor_name(actor, thrown[i].name, sizeof thrown[i].name);
        atomic_store(&thrown[i].id, coop_actor_id(actor)), atomic_store(&thrown[i].actor, actor);
    }
    punlock();
}
int coop_enemy_loot_thrown(uint64_t a) {   // (the object mirror: not a loose object to send)
    for (int i = 0; i < 16; i++) if (atomic_load_explicit(&thrown[i].actor, memory_order_relaxed) == a && is_still(a, atomic_load(&thrown[i].id))) return 1;
    return 0;
}
// ---- A thrown thing breaks once (history/PLAN.md W9) ----
// What a copy throws flies in each game by that game's own physics, so a Hinox's trunk broke 0.09 s after the throw on one screen,
// as if in the hand, and 0.8 s after it on its owner's (sessions/20261130-012910, game 1's log 5904 and 5909, game 2's 5646 and
// 5706). So a break of it here (a death of kind 1, 8 or 16) waits for its owner's: for HOLD_F frames it is refused, and it is
// done when the owner's word comes (a destroyed thing of its name, coop_destroys.c destroy_apply; a made one that broke,
// destroy_apply's made-object part) or when none has by then (its Link was too far off to tell it). Explosives go by their own rules: not held.
// A trunk's break is such a death [read]: its graph (AI/LumberedTreeTrunk.root), let go of by a hand, asks kind 16 at its body's
// first contact (OneShotDeathRequestDeath, main+0x251722c -> main+0x1b4b738), as the life update does for one with no life left
// (main+0x440d4c), and nothing else starts a death: main+0x1b4fb9c, which writes its kind, is called by main+0x1b4b738 alone. The
// graph asks once, so the end asks again. While it is held it would strike on where its owner's is gone: its blows on this
// Link are taken out (coop_contact.c), no longer than the 300 frames after which it goes anyway.
// The end is asked for from the co-op tick too: phase 0 is not run for enemies while no game is joined, and a session that ended in
// the hold would have left it unbroken. An end that is not taken (a death row that ignores it, a hook's refusal) is asked for again
// every END_AGAIN_F frames, and so is the delete of one at rest, until it is gone: an entry goes with its actor alone, when an
// enemy has it in hand again, or when its end was declined once and a Link has it by now (held, built with or fused: theirs).
#define HOLD_F 60
#define END_AGAIN_F 30
static _Atomic uint32_t n_hold;
int coop_enemy_loot_thrown_hold(uint64_t a, uint32_t kind) {   // (any thread) 1: that death is refused
    for (int i = 0; i < 16; i++) {
        if (atomic_load_explicit(&thrown[i].actor, memory_order_relaxed) != a || !is_still(a, atomic_load(&thrown[i].id))) continue;
        uint32_t frame = coop_sess_frame_no(), none = 0;
        if (atomic_load(&thrown[i].done) || strstr(thrown[i].name, "Bomb") || frame - thrown[i].frame >= 300) return 0;
        if (atomic_compare_exchange_strong(&thrown[i].asked, &none, frame ? frame : 1)) {
            thrown[i].kind = kind;
            uint32_t k = atomic_fetch_add(&n_hold, 1) + 1;
            if (k <= 20 || !(k & (k - 1))) rt_log("coop: en: loot: the %s a copy threw breaks here %u frames after the throw: held for its owner's word (%u so far)", thrown[i].name, frame - thrown[i].frame, k);
            return 1;
        }
        return frame - none <= HOLD_F;
    }
    return 0;
}
int coop_enemy_loot_thrown_spent(uint64_t a) {   // (any thread) its break is asked and held: it strikes nobody any more
    for (int i = 0; a && i < 16; i++)
        if (atomic_load_explicit(&thrown[i].actor, memory_order_relaxed) == a && is_still(a, atomic_load(&thrown[i].id))) return atomic_load(&thrown[i].asked) != 0 && coop_sess_frame_no() - thrown[i].frame < 300;
    return 0;
}
static int thrown_taken_up(uint64_t a) {   // (a Link's by now: asked no second time)
    return coop_contraption_follower(a) || coop_held_here(a) || coop_ctn_part(a) || coop_fuse_shown_att(a) || coop_link_lift_holds(a);
}
static void thrown_end(Cpu *c, int i, const char *why) {   // (phase 0 or the co-op tick)
    uint64_t a = atomic_load(&thrown[i].actor);
    uint32_t asked = atomic_load(&thrown[i].asked), frame = coop_sess_frame_no(), was = atomic_load(&thrown[i].done);
    if (!a || !is_still(a, atomic_load(&thrown[i].id)) || (was && frame - was < END_AGAIN_F) || !atomic_compare_exchange_strong(&thrown[i].done, &was, frame ? frame : 1)) return;
    if (!was) rt_log("coop: en: loot: the %s a copy threw is ended here %u frames after the throw: %s", thrown[i].name, frame - thrown[i].frame, why);
    if (coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DEATH, a, asked ? thrown[i].kind : 16, 0, 0) & 1) return;
    if (!asked) thrown[i].kind = 16, atomic_store(&thrown[i].asked, frame ? frame : 1);   // (asked for again by thrown_watch)
    static uint32_t n;
    if (!was && n++ < 20) rt_log("coop: en: loot: the %s a copy threw: its end was not taken (%u such): asked for again until it is gone", thrown[i].name, n);
}
static void thrown_watch(Cpu *c, int i) {   // (the hold is over, or an end was not taken)
    int32_t st = 0;
    uint64_t a = atomic_load(&thrown[i].actor);
    uint32_t asked = atomic_load(&thrown[i].asked), frame = coop_sess_frame_no();
    if (!a || !asked || (!atomic_load(&thrown[i].done) && frame - asked <= HOLD_F) || !is_still(a, atomic_load(&thrown[i].id)) || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st > 6) return;
    if (atomic_load(&thrown[i].done) && thrown_taken_up(a)) { atomic_store(&thrown[i].actor, 0); return; }
    thrown_end(c, i, "no word of its owner's");
}
void coop_enemy_loot_thrown_tick(Cpu *c) {   // (the co-op tick: coop_players.c)
    for (int i = 0; i < 16; i++) thrown_watch(c, i);
}
int coop_enemy_loot_thrown_word(Cpu *c, const char *name, const float at[3]) {   // (the owner's broke) 1: there was one here
    int best = -1;
    float bd = 60.0f * 60.0f, p[3];
    for (int i = 0; i < 16; i++) {
        uint64_t a = atomic_load(&thrown[i].actor);
        if (!a || atomic_load(&thrown[i].done) || strcmp(thrown[i].name, name) || !is_still(a, atomic_load(&thrown[i].id)) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) continue;
        float d = coop_dist2(p, at);
        if (d < bd) bd = d, best = i;
    }
    if (best < 0) return 0;
    thrown_end(c, best, "its owner's broke");
    return 1;
}
// Phase 0: a thing a copy threw here is deleted once it rests.
void en_loot_phase0(Cpu *c) {
    uint32_t frame = coop_sess_frame_no();
    pend_tick(frame);   // (the noted drops)
    yield_tick(c);
    refused_tick();
    coop_star_tick(c);   // coop_star.c
    plock();
    for (int k = 0; k < MADE_N; k++) {   // (an object made for a note has gone: its entry with it)
        uint64_t a = atomic_load(&made_ring[k].actor);
        int32_t st = 0;
        if (a && (!is_still(a, atomic_load(&made_ring[k].id)) || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6)) atomic_store(&made_ring[k].actor, 0);
    }
    // ---- A let-go never released ----
    // The let-go hook (en_loot_hook, main+0x1b738e4) notes the drop request, not a drop: a request may leave the thing
    // where it is. In the enemy tour of 2026-12-18 (build/survey-2026-12-18/Assassin_Rider) a Yiga rider's bow, put away
    // on its vehicle (slot 3 hidden; the census had it go to sleep 0.7 s after its make and never wake), stayed at the
    // vehicle's place 30 m up while the rider fell; the dying rider's request on slot 3 was noted as a let-go, the slot
    // still listed the bow after it, and the bow went away with its rider about 40 frames later, unmoved, in both games (the
    // census's "rm" in each). It never ran, so the object mirror (which scans the actors that ran) never saw it, and the
    // note was given up as "never sent" though no game had a bow lying there. So each look while the thing is there
    // notes whether it is still in its holder's slot (coop_enemy_in_hand), whether it ran, and how far it lies from the
    // let-go's place; a note whose thing went away still in that slot, within 0.5 m of the let-go's place and never taken
    // ends as "unreleased" (kind 5, no loss: sync_audit counts it as an end), and every unmade end is said with what the
    // looks saw. A note ends when its thing goes, not at LETGO_WAIT only.
    for (int i = 0; i < LOOT_N; i++) {
        uint64_t a = atomic_load(&let_go[i].actor);
        uint32_t f = atomic_load(&let_go[i].frame);
        if (!a) continue;
        int still = letgo_is(i, a), live = still && coop_actor_live(a);
        int32_t st = -1;
        if (still) coop_rd(a + COOP_ACTOR_STATE, &st, 4);
        if (live) {   // (the looks, while it is there)
            float q[3];
            uint64_t h = let_go[i].holder;
            // (only while its holder is there; once it has gone the last reading stands: the rider's actor went at
            // 12773.65 and the bow by the census's next look at 12773.89, in that order or in one frame)
            if (h && is_still(h, let_go[i].holder_id)) let_go[i].inhand = (uint8_t)(coop_enemy_in_hand(a, h) != 0);
            if (coop_world_live_now(a)) let_go[i].ran = 1;
            if (coop_rd(a + COOP_ACTOR_POS, q, 12)) {
                float d = coop_dist3(q, let_go[i].at);
                if (d > let_go[i].off) let_go[i].off = d;
            }
        }
        // (gone: another actor in its memory, or going away, 7 to 11, which no state leaves; below 2 is no end, as for the
        // thrown things below)
        int gone = !still || st > 6;
        if (!gone && frame - f <= LETGO_WAIT) continue;
        // (still there: not given up, it is taken when it can be; at most PEND_MAX)
        if (live && frame - f <= PEND_MAX) continue;
        float p[3];
        if (!still || !coop_rd(a + COOP_ACTOR_POS, p, 12)) memcpy(p, let_go[i].at, 12);
        int unrel = !let_go[i].taken && gone && let_go[i].inhand && let_go[i].off < 0.5f;
        const char *why = unrel ? "it went away still in its enemy's slot, where the let-go left it: never a loose object in this game"
                        : let_go[i].taken ? "taken by the object mirror and never made"
                        : let_go[i].why ? let_go[i].why
                        : !let_go[i].looks ? (let_go[i].ran ? "the object mirror never looked at it, though it ran" : "the object mirror never saw it: it never ran its calc after the let-go")
                        : "the object mirror never took it within 10 s of the let-go";
        ev_put(unrel ? 5 : 3, 1, let_go[i].name, let_go[i].by, let_go[i].serial, p, 0, why);
        static int said;
        if (said++ < 40)
            rt_log("coop: en: loot: noted drop %u (%s let go of by %s) %s, %.1f s after it: %s%s (its state %d; in its holder's slot at the last look %d, ran %d, "
                   "at most %.1f m from the let-go's place, the mirror's looks %u)", let_go[i].serial, let_go[i].name, let_go[i].by, unrel ? "ends unreleased" : "given up",
                   (frame - f) / 60.0, why, unrel ? "; nothing to send" : "; the other games do not get it", still ? st : -1, let_go[i].inhand, let_go[i].ran, let_go[i].off,
                   let_go[i].looks);
        atomic_store(&let_go[i].actor, 0), atomic_fetch_sub(&n_letgo, 1);
    }
    punlock();
    for (int i = 0; i < 16; i++) {
        uint64_t a = atomic_load(&thrown[i].actor);
        int32_t st = 0;
        float p[3];
        if (!a) continue;
        thrown_watch(c, i);
        // (gone: another actor at its address, or one going away, 7 to 11, which no state leaves (facts/engine.md 1.3). Below 2
        // or a place that does not read is no end: looked at again)
        if (!is_still(a, atomic_load(&thrown[i].id)) || (coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st > 6)) { atomic_store(&thrown[i].actor, 0); continue; }
        if (st < 2 || !coop_rd(a + COOP_ACTOR_POS, p, 12)) continue;
        float dx = p[0] - thrown[i].last[0], dy = p[1] - thrown[i].last[1], dz = p[2] - thrown[i].last[2];
        memcpy(thrown[i].last, p, 12);
        thrown[i].still = dx * dx + dy * dy + dz * dz < 0.01f * 0.01f ? thrown[i].still + 1 : 0;
        if (frame - thrown[i].frame < 20 || (thrown[i].still < 20 && frame - thrown[i].frame < 300)) continue;
        if (coop_enemy_holder(a)) { if (frame - thrown[i].frame >= 300) atomic_store(&thrown[i].actor, 0); continue; }   // (in a hand again: an enemy's, no thrown thing)
        if (thrown[i].del && frame - thrown[i].del < END_AGAIN_F) continue;
        if (thrown[i].del && thrown_taken_up(a)) { atomic_store(&thrown[i].actor, 0); continue; }
        char an[48];
        coop_deleted_here(a);
        uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, 0, 0, 0);
        if (!thrown[i].del) rt_log("coop: en: loot: the %s a copy threw here rests: deleted (the answer %llu); its owner's game's is the one that stays", coop_actor_name(a, an, sizeof an), (unsigned long long)(r & 1));
        thrown[i].del = frame ? frame : 1;   // (a delete may be declined: asked for again; the entry goes with the actor)
    }
}

// The object mirror asks of a loose object it looks at: 1 when it is a noted drop of this game's (or a weapon let go
// of), taken for its note until the mirror makes it (coop_enemy_loot_made), and 1 again for it after.
int coop_enemy_loot_take(uint64_t a, const char *nm) {
    uint32_t frame = coop_sess_frame_no();
    if (made_has(a, nm)) {   // (made for a note: not asked again)
        // A weapon made already that an enemy picked up and let go of again has a new note: it is this same object, under
        // its number, so the note is done (it was "given up" in the record 10 s later, though the object was sent).
        for (int i = 0; i < LOOT_N && atomic_load(&n_letgo); i++) {
            int own = 0;
            uint32_t oid = 0;
            float p[3];
            if (!letgo_is(i, a) || coop_enemy_holder(a) || !coop_obj_ident(a, &own, &oid) || own != coop_net_id()) continue;
            if (!coop_rd(a + COOP_ACTOR_POS, p, 12)) memcpy(p, let_go[i].at, 12);
            plock();
            if (letgo_is(i, a)) {
                ev_put(2, 1, let_go[i].name, let_go[i].by, let_go[i].serial, p, oid, NULL);
                atomic_store(&let_go[i].actor, 0), atomic_fetch_sub(&n_letgo, 1);
            }
            punlock();
        }
        return 1;
    }
    for (int i = 0; i < LOOT_N; i++) {
        if (!letgo_is(i, a)) continue;
        uint32_t f = atomic_load(&let_go[i].frame);
        plock();
        if (letgo_is(i, a)) let_go[i].looks++;   // (said when the note ends unmade)
        punlock();
        if (let_go[i].taken) return 1;   // (taken, not made yet: a candidate again)
        if (frame - f > PEND_MAX) return 0;   // (phase 0 gives it up)
        if (coop_enemy_holder(a) && frame - f < 20) return 0;   // (still listed as held: asked again at the next look)
        if (let_go[i].thrown && frame - f < 300) {   // a thrown thing: this game's object once it rests (each game has its own in flight)
            float p[3] = {0};
            coop_rd(a + COOP_ACTOR_POS, p, 12);
            float dx = p[0] - let_go[i].last[0], dy = p[1] - let_go[i].last[1], dz = p[2] - let_go[i].last[2];
            memcpy(let_go[i].last, p, 12);
            // (at rest: unmoved for 20 frames. The mirror looks twice at one world time, so one look without a move was
            // any thrown thing in flight: the Hinox's trunk was made an object 0.5 s after its throw, 4 m up, and the
            // other game had a second one, 2026-11-29)
            static uint32_t moved[LOOT_N];
            if (dx * dx + dy * dy + dz * dz > 0.03f * 0.03f) moved[i] = frame;
            if (frame - f < 30 || frame - moved[i] < 20) return 0;
        }
        plock();
        if (letgo_is(i, a)) let_go[i].taken = 1;
        punlock();
        return 1;
    }
    // (not only at the first look: a reserved item is made asleep at the death's start and woken at its end. One of the
    // name within 20 m of where its dropper was, made at run time: a placed one of the name is the map's, in every game.)
    float p[3];
    if (!atomic_load(&n_pend) || !coop_rd(a + COOP_ACTOR_POS, p, 12) || coop_actor_placed(a)) return 0;
    int got = 0;
    plock();
    for (int i = 0; i < PEND_N && !got; i++) if (taken_is(&pend[i], a)) got = 1;   // (taken before, not made yet)
    int b = got ? PEND_N : pend_best(nm, a, p);   // (the note of the nearest dropper)
    if (b < PEND_N) pend[b].state = 3, pend[b].taken = a, pend[b].taken_id = coop_actor_id(a), got = 2;
    punlock();
    return got != 0;
}
// A drop of this game's for sure: an object made for a note, a weapon let go of, or one of a noted name near its dropper.
int coop_enemy_loot_ours(uint64_t a, const char *nm) {
    for (int i = 0; i < LOOT_N && atomic_load(&n_letgo); i++) if (letgo_is(i, a)) return 1;
    return coop_enemy_loot_noted(a, nm);
}
// Whether coop_enemy_loot_take would take a, without taking it: an object made for a note, or one of a noted name
// near its dropper. For a name the mirror never sends of itself (a chest, coop_chest.c), so that its noted drop is let
// through to the take.
int coop_enemy_loot_noted(uint64_t a, const char *nm) {
    float p[3];
    if (coop_actor_placed(a)) return 0;   // (the map's, in every game: never a drop)
    if (made_has(a, nm)) return 1;
    if (!atomic_load(&n_pend) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return 0;
    int got = 0;
    plock();
    for (int i = 0; i < PEND_N && !got; i++)
        got = taken_is(&pend[i], a) ||
              (pend[i].state == 2 && !strncmp(pend[i].name, nm, sizeof pend[i].name) && pend_near(&pend[i], a, p));
    punlock();
    return got;
}
