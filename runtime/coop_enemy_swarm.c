// Co-op: a Gloom hand's hold of another player's stand-in, in the game that runs the hand (PLAN.md "The Gloom Hands",
// gate B; research enemy/gaps/R74-gloom-hands.md rounds 6 to 9). Test setting TOTK_COOP_EN_SWARM_HOLD=1, with the
// hands in the enemy sync (TOTK_COOP_EN_KINDS) and a stand-in pack that keeps its Rider (make_puppet_pack.py --keep
// RiderRef); with the default pack the stand-in has no Rider and nothing here acts.
//
// A hand's hold is the node ExecuteMiasmaTentacleHoldAttack (update main+0x237326c), a phase machine in node+0x80 (u32):
// 14 GrabStart, 15 the catch window, 16 GrabStartCatch, 17 GrabLoop, 18 GrabEnd, 19 GrabFailed. It seats no one: in
// phase 15 it waits for its seat to read ridden, and a Link's own AI seats that Link from the hand's Eat contact it
// received (main+0x2785b7c). A stand-in has no such AI, so here, before the hold's update in phase 15, a stand-in whose
// SensorHit received-contact list holds this hand's contact with the flag the Player's AI tests is seated the way that
// AI seats its Link: main+0x502e60(its Rider, the contact's attacker link, kind 1, seat 0). Once seated, the hold types
// its rider: with no Player component a stand-in is type 6, which plays the grab clips meant for other riders, and the
// hold writes that type to the hand's animation as HoldAttackTargetType every tick (round 9). So after each of its
// updates while it holds a stand-in, 0 (a Link) is written there, so the Link's clips play and the pose stream carries
// them; the node's own type is left at 6, as type 0 would also start the GrabEnd rumble meant for this game's player.
// The hold has no get-off of its own (a Link's eaten node gets itself off as it leaves), so the stand-in is put off
// with the game's get-off main+0xc448c8(its Rider, 1, 1) when the hold reaches 18 or 19, when the hold's update has
// not run for HOLD_LOST_FRAMES (a hold torn down by a death, the swarm's sleep or its spring-out never reaches 18), or
// when the hand is no longer run here.
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_enemy.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

uint64_t coop_player_standin(int net_id);   // coop_players.c

#define HOLD_N 8
#define HOLD_LOST_FRAMES 4
#define FN_RIDE 0x502e60      // (rider component, mount link, claim kind, seat)
#define FN_GET_OFF 0xc448c8   // (rider component, 1, 1)
#define FN_NODE_ACTOR 0x6bc918
#define STR_HOLD_TYPE 0x2c6972b   // "HoldAttackTargetType", the key the hold writes (main+0x2373da0)

int coop_swarm_hold_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_SWARM_HOLD"); on = e && *e == '1'; }
    return on;
}

// One hold per hand that ran a hold node here lately: its node, its phase after its last update, the frame of that
// update, and the stand-in it holds (player id and that stand-in's Rider), 0 none. The hooks and the hands' pre-calc
// run on the game's own threads; the table is taken under its lock.
typedef struct { uint64_t hand, node, rider; uint32_t phase, frame, seat_frame; int who; } Hold;
static Hold holds[HOLD_N];
static _Atomic int hold_lk;
static void hl_lock(void) { while (atomic_exchange_explicit(&hold_lk, 1, memory_order_acquire)) { } }
static void hl_unlock(void) { atomic_store_explicit(&hold_lk, 0, memory_order_release); }
static Hold *hold_of(uint64_t hand, int make) {
    Hold *free_h = NULL;
    for (int i = 0; i < HOLD_N; i++) {
        if (holds[i].hand == hand) return &holds[i];
        if (!holds[i].hand && !free_h) free_h = &holds[i];
    }
    if (!make) return NULL;
    if (!free_h) {   // (the oldest that holds no one)
        for (int i = 0; i < HOLD_N; i++) if (!holds[i].rider && (!free_h || holds[i].frame < free_h->frame)) free_h = &holds[i];
        if (!free_h) return NULL;
    }
    memset(free_h, 0, sizeof *free_h);
    free_h->hand = hand;
    return free_h;
}

static uint64_t rider_of(uint64_t actor) { uint64_t k = en_comps(actor); return k ? coop_rd_ptr(k + 0x410) : 0; }
// What a Rider sits on (riding word +0x38 is 1, its mount link at +0x20: +8 the reference, whose +0x40 is the actor and
// +0x48 its id, +0x10 the id the link holds), 0 nothing (coop_mount.c mount_of_rider)
static uint64_t rides(uint64_t rider) {
    int32_t on = 0;
    uint32_t id = 0, rid = 0;
    if (!rider || !coop_rd(rider + 0x38, &on, 4) || on != 1) return 0;
    uint64_t ref = coop_rd_ptr(rider + 0x28), a = ref ? coop_rd_ptr(ref + 0x40) : 0;
    if (!a || !coop_rd(rider + 0x30, &id, 4) || id == ~0u || !coop_rd(ref + 0x48, &rid, 4) || rid != id) return 0;
    return a;
}
// The contact of this hand in a stand-in's SensorHit received-contact list that the Player's AI seats a Link from
// (main+0x2785b7c, round 9 3): the list L = [[comps+0x428]+0x50], min(u32 L+8, u32 L+0x18) entries of 0x1c0 at [L+0x10];
// the attacker an actor link at entry+0x78 when byte entry+0x94 bit 0 is set, else at entry+0x60 ({+8 the reference,
// +0x10 its id}); the flag byte entry+0x1b2 bit 5 [guess: the Eat attribute]. The link, 0 none.
static uint64_t hand_contact(uint64_t standin, uint64_t hand, int *n_seen) {
    uint64_t k = en_comps(standin), C = k ? coop_rd_ptr(k + 0x428) : 0, L = C ? coop_rd_ptr(C + 0x50) : 0, tab = L ? coop_rd_ptr(L + 0x10) : 0;
    uint32_t a = 0, b = 0;
    if (!tab || !coop_rd(L + 8, &a, 4) || !coop_rd(L + 0x18, &b, 4)) return 0;
    uint32_t n = a < b ? a : b;
    if (n > 64) n = 64;
    if (n_seen) *n_seen = (int)n;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t e = tab + (uint64_t)i * 0x1c0;
        uint8_t f94 = 0, f1b2 = 0;
        if (!coop_rd(e + 0x94, &f94, 1) || !coop_rd(e + 0x1b2, &f1b2, 1)) continue;
        uint64_t lnk = e + ((f94 & 1) ? 0x78 : 0x60), ref = coop_rd_ptr(lnk + 8);
        uint32_t id = 0, rid = 0;
        if (!ref || coop_rd_ptr(ref + 0x40) != hand || !coop_rd(lnk + 0x10, &id, 4) || !coop_rd(ref + 0x48, &rid, 4) || id != rid) continue;
        if (f1b2 & 0x20) return lnk;
    }
    return 0;
}
// HoldAttackTargetType on the hand's animation: G = [[[[hand+0x228]+0x40]+0x18]+0x18], the call
// (*[[G+0x40]]+0x30)([G+0x40], &name, type), name the game's own string (round 9 2)
static void hold_type_write(Cpu *c, uint64_t hand, uint32_t type) {
    uint64_t k = en_comps(hand), a = k ? coop_rd_ptr(k + 0x40) : 0, b = a ? coop_rd_ptr(a + 0x18) : 0, G = b ? coop_rd_ptr(b + 0x18) : 0;
    uint64_t obj = G ? coop_rd_ptr(G + 0x40) : 0, vt = obj ? coop_rd_ptr(obj) : 0, fn = vt ? coop_rd_ptr(vt + 0x30) : 0;
    if (!fn) return;
    static _Alignas(16) uint64_t name;
    name = MOD_MAIN_BASE + STR_HOLD_TYPE;
    coop_guest_call(c, fn, obj, (uint64_t)(uintptr_t)&name, type, 0);
}
// (the game's calls are made with the table's lock let go: a call that reached a hook of this file would wait on it)
typedef struct { uint64_t hand, rider; int who; uint32_t held; const char *why; } Off;
static Off take_off(Hold *h, const char *why) {   // (under the lock: the hold forgets its stand-in)
    Off o = {h->hand, h->rider, h->who, coop_sess_frame_no() - h->seat_frame, why};
    h->rider = 0, h->who = 0;
    return o;
}
static void put_off(Cpu *c, const Off *o) {   // (the lock let go)
    if (!o->rider) return;
    int was = rides(o->rider) == o->hand;
    if (was) coop_guest_call(c, MOD_MAIN_BASE + FN_GET_OFF, o->rider, 1, 1, 0);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 200)
        rt_log("coop: swarm: hold: hand %llx lets player %d's stand-in go (%s) after %u frames: it %s, and it %s", (unsigned long long)o->hand, o->who, o->why, o->held,
               was ? "sat on the hand" : "had left the hand already", rides(o->rider) == o->hand ? "still sits on it" : "is off");
}

static __thread int hold_deep;
// The hold's update main+0x237326c (x0 the node), for a hand this game runs: the seat before it, the type after it.
int en_swarm_hold_hook(Cpu *c, uint64_t off) {
    if (hold_deep || !coop_swarm_hold_on()) return 0;
    uint64_t node = c->x[0], addr = MOD_MAIN_BASE + off;
    uint64_t hand = coop_guest_call(c, MOD_MAIN_BASE + FN_NODE_ACTOR, node, 0, 0, 0);
    EnCell *m = hand > 0x10000 ? en_cell_of(hand) : NULL;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return 0;
    uint32_t ph0 = 0, fr = coop_sess_frame_no();
    coop_rd(node + 0x80, &ph0, 4);
    hl_lock();
    Hold *h = hold_of(hand, 1);
    int want = h && ph0 == 15 && !h->rider;
    if (h) h->node = node;
    hl_unlock();
    if (want) {   // (the catch window: a stand-in this hand's Eat reached is seated)
        for (int p = 1; p <= COOP_MAX_PLAYERS; p++) {
            uint64_t sa = p == coop_net_id() ? 0 : coop_player_standin(p), r = sa ? rider_of(sa) : 0;
            if (!sa) continue;
            if (!r) {
                static _Atomic int said_nr;
                if (atomic_fetch_add(&said_nr, 1) < 3) rt_log("coop: swarm: hold: player %d's stand-in has no Rider (the default pack): no hand can hold it", p);
                continue;
            }
            int n_seen = 0;
            uint64_t lnk = rides(r) ? 0 : hand_contact(sa, hand, &n_seen);
            if (!lnk) continue;
            uint64_t ok = coop_guest_call(c, MOD_MAIN_BASE + FN_RIDE, r, lnk, 1, 0);
            int on = rides(r) == hand;
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 100)
                rt_log("coop: swarm: hold: hand %llx's Eat reached player %d's stand-in %llx (%d contacts): the seat claim answered %llu, the stand-in %s it",
                       (unsigned long long)hand, p, (unsigned long long)sa, n_seen, (unsigned long long)(ok & 1), on ? "sits on" : "does not sit on");
            if (on) {
                hl_lock();
                if ((h = hold_of(hand, 1)) != NULL) h->rider = r, h->who = p, h->seat_frame = fr;
                hl_unlock();
                break;
            }
        }
    }
    hold_deep = 1, c->pc = addr;
    rt_dispatch(c);
    hold_deep = 0;
    uint32_t ph = 0;
    coop_rd(node + 0x80, &ph, 4);
    Off o = {0};
    uint32_t was = ph;
    int holding = 0;
    hl_lock();
    h = hold_of(hand, 0);
    if (h) {
        was = h->phase;
        h->phase = ph, h->frame = fr;
        if (h->rider && (ph == 18 || ph == 19)) o = take_off(h, ph == 18 ? "its GrabEnd" : "its GrabFailed");
        else holding = h->rider != 0;
    }
    hl_unlock();
    if (was != ph) {
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 400)
            rt_log("coop: swarm: hold: hand %llx (run here) phase %u -> %u%s", (unsigned long long)hand, was, ph, holding || o.rider ? ", holding a stand-in" : "");
    }
    put_off(c, &o);
    if (holding) hold_type_write(c, hand, 0);   // (after the hold's own write of 6: research R74 round 9 2)
    return 1;
}

// Each frame, for a hand in the sync (coop_enemy_copy.c en_copy_precalc): a hold that holds a stand-in and has stopped
// (its update not run for HOLD_LOST_FRAMES), or a hand no longer run here, puts the stand-in off.
void coop_swarm_hand_tick(Cpu *c, uint64_t hand, EnCell *m) {
    if (!coop_swarm_hold_on()) return;
    Off o = {0};
    hl_lock();
    Hold *h = hold_of(hand, 0);
    if (h && h->rider) {
        uint32_t fr = coop_sess_frame_no();
        if (atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) o = take_off(h, "the hand is no longer run here");
        else if (fr - h->frame > HOLD_LOST_FRAMES) o = take_off(h, "its hold stopped without its end");
    }
    hl_unlock();
    put_off(c, &o);
}

// Whether a hand this game runs is in a hold now (phases 14 to 18, its update run in the last HOLD_LOST_FRAMES): the
// hand-over offers no swarm while one is (coop_enemy.c handover), so a hold is not torn across games.
int coop_swarm_holding(void) {
    if (!coop_swarm_hold_on()) return 0;
    uint32_t fr = coop_sess_frame_no();
    int any = 0;
    hl_lock();
    for (int i = 0; i < HOLD_N && !any; i++) any = holds[i].hand && holds[i].phase >= 14 && holds[i].phase <= 18 && fr - holds[i].frame <= HOLD_LOST_FRAMES;
    hl_unlock();
    return any;
}
