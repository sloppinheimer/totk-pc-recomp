// Co-op: a Gloom hand's hold of another player's stand-in, in the game that runs the hand (PLAN.md "The Gloom Hands",
// gate B; research enemy/gaps/R74-gloom-hands.md rounds 6 to 9). On by default since step 5, with the hands in the
// enemy sync (coop_enemy.c kind_of) and the stand-in pack keeping its Rider
// (make_puppet_pack.py and charmod.py keep RiderRef by default); a pack made with --keep "" has no Rider, and nothing
// here acts.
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
// them. The node's own type (node+0xf0) is set to 0 too, before each update while it holds a stand-in: with any other
// type its GrabLoop ends the hold by the hand's distance to its catch point (within 1.8 m across, or 10.5 m off), which
// cut the stand-in's holds to 0.4 to 2.5 s against a Link's 20 s (build/gate-b2; research R74 round 12), so a Link's
// type is the owner's truth. Type 0 also starts a pad rumble at GrabEnd (main+0x2b6bb6c, "Middle"), meant for the held
// player, whose own game gives it from its own hold (gate D): in this game it is skipped during a stand-in's hold.
// The hold has no get-off of its own (a Link's eaten node gets itself off as it leaves), so the stand-in is put off
// with the game's get-off main+0xc448c8(its Rider, 1, 1) when the hold reaches 18 or 19, when the hold's update has
// not run for HOLD_LOST_FRAMES (a hold torn down by a death, the swarm's sleep or its spring-out never reaches 18), or
// when the hand is no longer run here.
//
// The struggle (gate C; research R74 round 12): the hold ends at its GrabEnd when its struggle count (node+0x8c, from
// HoldAttackGachaFrame) has run down, a step each tick the rider's Rider word +0xf8 has bit 26 set; a Link's own eaten
// node sets that bit each frame its player mashes, and its game clears the word every frame. A stand-in has no player,
// so the held player's own game says it: each hand this game runs states its hold (whom it holds, its phase) to every
// game each frame it holds and for HOLD_TAIL_FRAMES after (ENM_HOLD kind 1, latest-only, keyed by the hand); a game whose
// own player a hand holds answers each frame with whether that player mashes (kind 2, to the hand's owner; the game's
// own test main+0x1cfbc70(its Link): a button of the pad mask 0x3275 pressed, or the stick swung); and before each of the
// hold's updates the owner sets or clears bit 26 of the stand-in's Rider word by that answer, so the hold counts what the
// held player does, and a word left set on a frame the stand-in's own update skipped is not counted again.
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_enemy.h"
#include "coop_ctr.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "coop_ctn.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_swarm.h"
#include "coop_game.h"
#include "coop_mount.h"
#include "coop_players.h"


#define HOLD_N 16   // (the hands this game runs and its copy hands)
#define HOLD_LOST_FRAMES 4
#define BLOCKED_MAX 300   // (frames in a row a game's block of a hand's update is not counted as its hold stopped: 5 s)
#define FN_NODE_ACTOR 0x6bc918
#define STR_HOLD_TYPE 0x2c6972b   // "HoldAttackTargetType", the key the hold writes (main+0x2373da0)
#define FN_MASH 0x1cfbc70         // (the Link actor): 1 while its player mashes (ExecutePlayerReactionEaten's own test)
#define HOLD_TAIL_FRAMES 30       // (frames a hold's end is still stated)
#define MASH_FRESH_NS 100000000ull   // (a held player's answer older than this counts as no mash)
#define HOLD_KEY 0x484f4c4400000000ull   // (ENM_HOLD's latest-only keys: the hand's state key with these)
#define MASH_KEY 0x4d41534800000000ull
#define FN_REACT_PICK 0xd3c800        // (selector, child index): the Player's reaction selector picks that child
#define FN_EATEN_PICK 0x2785b7c       // (selector, &already): the Eaten decision, from a fresh Eat contact (research R75)
#define RET_EATEN_PICK 0x2785278      // (its one call, in main+0x27851f8)
// ENM_HOLD (coop_enm.h): kind 1, the owner's word of a hand's hold (who: the held player's id, 0 none; phase: the
// hold's); kind 2, the held player's game's answer (mash 1 while that player mashes)
typedef struct { uint64_t key; Enid id; uint32_t epoch; uint8_t kind, who, phase, mash; } MHold;


// One hold per hand that ran a hold node here lately: its node, its phase after its last update, the frame of that
// update, and the stand-in it holds (player id and that stand-in's Rider), 0 none. The hooks and the hands' pre-calc
// run on the game's own threads; the table is taken under its lock.
typedef struct { uint64_t hand, node, rider; uint32_t phase, frame, seat_frame, end_frame, mashed, catch_frame, held_since, d_try_frame, d_tries, word_frame, gen, last_tick, any_word_frame, agen, blk_run; int who, last_who, caught_standin, d_seated; } Hold;   // (last_tick: the frame of the hand's last pre-calc here; any_word_frame: a copy hand's last frame its owner's word named any player held)   // (word_frame, gen: a copy hand's last frame its owner's word named this game's player, and the hand's generation then)   // (d_*: gate D, this game's Link put on this copy hand by its owner's word: the last try's frame, the tries, and whether it sits on it by that)   // (held_since: a copy hand here, the frame its owner first said it holds this game's player, 0 not held)
static Hold holds[HOLD_N];
static _Atomic int standin_catches;   // (stand-in holds caught here: TOTK_COOP_TEST_HELD_DYN ab's parity)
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
    coop_rd(hand + 0x10, &free_h->agen, 4);
    return free_h;
}

static uint64_t rider_of(uint64_t actor) { uint64_t k = coop_actor_comps(actor); return k ? coop_rd_ptr(k + 0x410) : 0; }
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
    uint64_t k = coop_actor_comps(standin), C = k ? coop_rd_ptr(k + 0x428) : 0, L = C ? coop_rd_ptr(C + 0x50) : 0, tab = L ? coop_rd_ptr(L + 0x10) : 0;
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
    uint64_t k = coop_actor_comps(hand), a = k ? coop_rd_ptr(k + 0x40) : 0, b = a ? coop_rd_ptr(a + 0x18) : 0, G = b ? coop_rd_ptr(b + 0x18) : 0;
    uint64_t obj = G ? coop_rd_ptr(G + 0x40) : 0, vt = obj ? coop_rd_ptr(obj) : 0, fn = vt ? coop_rd_ptr(vt + 0x30) : 0;
    if (!fn) return;
    static _Alignas(16) uint64_t name;
    name = MOD_MAIN_BASE + STR_HOLD_TYPE;
    coop_guest_call(c, fn, obj, (uint64_t)(uintptr_t)&name, type, 0);
}
// (the game's calls are made with the table's lock let go: a call that reached a hook of this file would wait on it)
typedef struct { uint64_t hand, rider; int who; uint32_t held; const char *why; uint32_t mashed; } Off;
static Off take_off(Hold *h, const char *why) {   // (under the lock: the hold forgets its stand-in)
    Off o = {h->hand, h->rider, h->who, coop_sess_frame_no() - h->seat_frame, why, h->mashed};
    h->last_who = h->who, h->end_frame = coop_sess_frame_no();
    h->rider = 0, h->who = 0, h->mashed = 0;
    return o;
}
static void put_off(Cpu *c, const Off *o) {   // (the lock let go)
    if (!o->rider) return;
    int was = rides(o->rider) == o->hand;
    if (was) coop_guest_call(c, MOD_MAIN_BASE + COOP_RIDER_GET_OFF, o->rider, 1, 1, 0);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 200)
        rt_log("coop: swarm: hold: hand %llx lets player %d's stand-in go (%s) after %u frames, %u of them with that player's mash: it %s, and it %s, at %.3f s (session clock)", (unsigned long long)o->hand, o->who, o->why, o->held,
               o->mashed, was ? "sat on the hand" : "had left the hand already", rides(o->rider) == o->hand ? "still sits on it" : "is off", coop_sess_frame_ns() / 1e9);
}

// The hand's sync identity (its id, epoch and owner's relay id), 0 none
static int hand_id(EnCell *m, Enid *id, uint32_t *epoch, int *owner_peer) {
    int16_t i = atomic_load(&m->en);
    if (i < 0 || i >= EN_N || !en_tab[i].used) return 0;
    *id = en_tab[i].id, *epoch = en_tab[i].epoch;
    if (owner_peer) *owner_peer = en_peer_id(en_tab[i].owner);
    return 1;
}
static void hold_say(EnCell *m, int who, uint32_t phase) {   // (the owner: kind 1 to every game)
    MHold q = {0};
    if (!hand_id(m, &q.id, &q.epoch, NULL)) return;
    q.key = en_state_key(q.id) ^ HOLD_KEY, q.kind = 1, q.who = (uint8_t)who, q.phase = (uint8_t)phase;
    coop_ctr_send(0, ENM_HOLD, 0, &q, sizeof q);
}
// The stand-in's Rider word, bit 26, set or cleared by its player's answer (fresh, and of this hold's epoch); 1 set
// The held player's game says its Link left the hand by itself (kind 2, phase 1, under 100 ms old): gate D
static int left_said(EnCell *m, int who) {
    MHold q;
    Enid id;
    uint32_t ep = 0;
    uint64_t age = ~0ull;
    if (!hand_id(m, &id, &ep, NULL)) return 0;
    int len = coop_ctr_latest(who, ENM_HOLD, en_state_key(id) ^ MASH_KEY, &q, sizeof q, &age);
    return len == (int)sizeof q && q.kind == 2 && q.epoch == ep && age < MASH_FRESH_NS && q.phase == 1;
}
static int struggle_put(EnCell *m, uint64_t rider, int who) {
    MHold q;
    Enid id;
    uint32_t ep = 0, w = 0;
    uint64_t age = ~0ull;
    if (!hand_id(m, &id, &ep, NULL) || !coop_rd(rider + 0xf8, &w, 4)) return 0;
    int len = coop_ctr_latest(who, ENM_HOLD, en_state_key(id) ^ MASH_KEY, &q, sizeof q, &age);
    int on = len == (int)sizeof q && q.kind == 2 && q.epoch == ep && age < MASH_FRESH_NS && q.mash;
    uint32_t nw = on ? w | (1u << 26) : w & ~(1u << 26);
    if (nw != w) ST32(rider + 0xf8, nw);
    return on;
}

// (test, with the hold: what places a holding hand, research R74 round 16) every 15 frames of a hold past its catch, a
// stand-in's or this game's Link's: the rider's position-calculator point the hold aims at (apc = [[rider actor+0x228]
// +0xe0], its cached kind-4 vec3 at apc+0x38; NaN unset), the hold's catch point node+0xa8 and its height goal +0xd8, its
// per-tick rider point +0xcc, the hand's and its swarm's places, and the hand's blackboard floats TargetDiffGroundHeight
// and CurrentDiffGroundHeight (its actor blackboard's float table: {hash, index} at [bb+0x150], count bb+0x15c, values
// [bb+0x128]), which set its height under its root
static float bb_float(uint64_t bb, uint32_t hash) {
    uint64_t tab = coop_rd_ptr(bb + 0x150), vals = coop_rd_ptr(bb + 0x128);
    uint32_t cnt = 0;
    if (!tab || !vals || !coop_rd(bb + 0x15c, &cnt, 4) || !cnt || cnt > 4096) return NAN;
    uint32_t k = hash % cnt, start = k;
    do {
        uint32_t h = 0, ix = 0;
        if (!coop_rd(tab + (uint64_t)k * 8, &h, 4) || !h) return NAN;
        if (h == hash) { float v = NAN; coop_rd(tab + (uint64_t)k * 8 + 4, &ix, 4); coop_rd(vals + (uint64_t)ix * 4, &v, 4); return v; }
        k = k + 1 < cnt ? k + 1 : 0;
    } while (k != start);
    return NAN;
}
static void hold_place_log(Cpu *c, uint64_t hand, uint64_t node, uint32_t ph, int standin, uint32_t since) {
    static _Atomic int said;
    if (since % 15 || atomic_load(&said) >= 300) return;
    atomic_fetch_add(&said, 1);
    float apc[3] = {NAN, NAN, NAN}, a8[3] = {NAN, NAN, NAN}, cc[3] = {NAN, NAN, NAN}, d8 = NAN, hp[3] = {0}, sp[3] = {0}, rp[3] = {0};
    uint64_t rider = 0;   // (the stand-in held, or this game's Link)
    hl_lock();
    Hold *h = hold_of(hand, 0);
    if (h && h->rider) rider = coop_rd_ptr(h->rider + 0x18);
    hl_unlock();
    if (!rider && !standin) rider = coop_player_actor();   // (a hold of this game's Link)
    uint64_t ap = rider ? coop_rd_ptr(coop_actor_comps(rider) + 0xe0) : 0;
    if (ap) coop_rd(ap + 0x38, apc, 12);
    if (rider) coop_rd(rider + COOP_ACTOR_POS, rp, 12);
    coop_rd(node + 0xa8, a8, 12), coop_rd(node + 0xcc, cc, 12), coop_rd(node + 0xd8, &d8, 4);
    coop_rd(hand + COOP_ACTOR_POS, hp, 12);
    uint64_t swarm = 0;
    for (int i = 0; i < EN_N; i++) {   // (its swarm: the one whose kernel names it)
        En *e = &en_tab[i];
        if (!e->used || strncmp(e->name, "MiasmaSwarm", 11)) continue;
        coop_rd(e->actor + COOP_ACTOR_POS, sp, 12);
        swarm = e->actor;
        break;
    }
    {   // (research R74 round 18, the two candidates left: the holding hand's root springs toward the swarm kernel's body
        // kernel+0xa8, not the swarm actor's place; or a body in contact holds the root. Per line: that body's place and
        // velocity, the hand's and the rider's main bodies (place, velocity) and their distance, kernel+0x80, and the
        // rider's Rider+0x12c)
        uint64_t K = swarm ? coop_rd_ptr(coop_actor_comps(swarm) + 0x340) : 0, kb = K ? coop_rd_ptr(K + 0xa8) : 0;
        uint64_t hb = coop_main_body(hand), rb = rider ? coop_main_body(rider) : 0, rr = rider ? rider_of(rider) : 0;
        float km[12] = {NAN}, kv[3] = {NAN, NAN, NAN}, hm[12] = {NAN}, hv[3] = {NAN, NAN, NAN}, rm[12] = {NAN}, r12c = NAN;
        int32_t k80 = -1;
        km[3] = km[7] = km[11] = hm[3] = hm[7] = hm[11] = rm[3] = rm[7] = rm[11] = NAN;
        if (kb) coop_rd(kb + 0x98, km, sizeof km), coop_rd(kb + 0xf8, kv, 12);
        if (hb) coop_rd(hb + 0x98, hm, sizeof hm), coop_rd(hb + 0xf8, hv, 12);
        if (rb) coop_rd(rb + 0x98, rm, sizeof rm);
        if (K) coop_rd(K + 0x80, &k80, 4);
        if (rr) coop_rd(rr + 0x12c, &r12c, 4);
        float dx = hm[3] - rm[3], dy = hm[7] - rm[7], dz = hm[11] - rm[11];
        // (round 19: the seat's own matrix the game places a rider by, the Rider's +0x48 rows (translation at +0x54,
        // +0x64, +0x74 [guess: the rows' layout]), beside the mod's bind matrix, and the rider's body velocity)
        float sm[12] = {NAN}, bm[12] = {NAN}, rv[3] = {NAN, NAN, NAN};
        sm[3] = sm[7] = sm[11] = bm[3] = bm[7] = bm[11] = NAN;
        if (rr) coop_rd(rr + 0x48, sm, sizeof sm);
        if (rider) coop_mount_bind_matrix(rider, bm);
        if (rb) coop_rd(rb + 0xf8, rv, 12);
        {   // (round 20: the system group the ride gives a rider's bodies is a deferred write, [body+0x60] +0xb4 the id,
            // +0xb8 a byte, +0xd4 bit 18, skipped while body+0x68 has bit 8 or 29: per line, those of the rider's and the
            // hand's main bodies, so a stand-in's and a Link's are seen side by side)
            uint32_t r68 = 0, rb4 = 0, rd4 = 0, h68 = 0, hb4 = 0, hd4 = 0;
            uint8_t rb8 = 0, hb8 = 0;
            uint64_t rp60 = rb ? coop_rd_ptr(rb + 0x60) : 0, hp60 = hb ? coop_rd_ptr(hb + 0x60) : 0;
            if (rb) coop_rd(rb + 0x68, &r68, 4);
            if (rp60) coop_rd(rp60 + 0xb4, &rb4, 4), coop_rd(rp60 + 0xb8, &rb8, 1), coop_rd(rp60 + 0xd4, &rd4, 4);
            if (hb) coop_rd(hb + 0x68, &h68, 4);
            if (hp60) coop_rd(hp60 + 0xb4, &hb4, 4), coop_rd(hp60 + 0xb8, &hb8, 1), coop_rd(hp60 + 0xd4, &hd4, 4);
            rt_log("coop: swarm: hold: groups: hand %llx holding %s, %u frames in: the rider's body +0x68 %08x, pending group %u byte %u word %08x; the hand's body +0x68 %08x, pending group %u byte %u word %08x",
                   (unsigned long long)hand, standin ? "a stand-in" : "this game's Link", since, r68, rb4, rb8, rd4, h68, hb4, hb8, hd4);
        }
        rt_log("coop: swarm: hold: bodies: hand %llx, %u frames in: the kernel's body %llx at %.2f %.2f %.2f moving %.2f %.2f %.2f (the swarm actor at %.2f %.2f %.2f); the hand's body at %.2f %.2f %.2f moving %.2f %.2f %.2f; the rider's body at %.2f %.2f %.2f moving %.2f %.2f %.2f, %.2f m from the hand's; the Rider's seat matrix at %.2f %.2f %.2f, the bind matrix at %.2f %.2f %.2f; kernel+0x80 %d; the rider's Rider+0x12c %.3f",
               (unsigned long long)hand, since, (unsigned long long)kb, km[3], km[7], km[11], kv[0], kv[1], kv[2], sp[0], sp[1], sp[2], hm[3], hm[7], hm[11], hv[0], hv[1], hv[2],
               rm[3], rm[7], rm[11], rv[0], rv[1], rv[2], sqrtf(dx * dx + dy * dy + dz * dz), sm[3], sm[7], sm[11], bm[3], bm[7], bm[11], k80, r12c);
    }
    uint64_t bb = coop_guest_call(c, MOD_MAIN_BASE + 0x9f7a78, hand, 0, 0, 0);
    float td = bb > 0x10000 ? bb_float(bb, 0x621a8dd8u) : NAN, cd = bb > 0x10000 ? bb_float(bb, 0x27d2cc41u) : NAN;
    rt_log("coop: swarm: hold: place: hand %llx holding %s, phase %u, %u frames in: rider point %.2f %.2f %.2f (the rider at %.2f %.2f %.2f); catch %.2f %.2f %.2f, height goal %.2f, rider point now %.2f %.2f %.2f; the hand at %.2f %.2f %.2f, its swarm at %.2f %.2f %.2f (%+.2f m); ground diff target %.2f, current %.2f",
           (unsigned long long)hand, standin ? "a stand-in" : "this game's Link", ph, since, apc[0], apc[1], apc[2], rp[0], rp[1], rp[2], a8[0], a8[1], a8[2], d8,
           cc[0], cc[1], cc[2], hp[0], hp[1], hp[2], sp[0], sp[1], sp[2], hp[1] - sp[1], td, cd);
}

static __thread int hold_deep, hold_standin;   // (hold_standin: in a hold's update while it holds a stand-in)
// The hold's update main+0x237326c (x0 the node), for a hand this game runs: the seat before it, the type after it.
int en_swarm_hold_hook(Cpu *c, uint64_t off) {
    if (hold_deep) return 0;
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
            uint64_t ok = coop_guest_call(c, MOD_MAIN_BASE + COOP_RIDER_RIDE, r, lnk, 1, 0);
            int on = rides(r) == hand;
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 100)
                {
                    int n = on ? atomic_fetch_add(&standin_catches, 1) + 1 : atomic_load(&standin_catches);
                    const char *e = cfg_get("TOTK_COOP_TEST_HELD_DYN");
                    int dyn = !e || (strcmp(e, "ab") ? *e != '0' : (n & 1));
                    rt_log("coop: swarm: hold: hand %llx's Eat reached player %d's stand-in %llx (%d contacts): the seat claim answered %llu, the stand-in %s it, at %.3f s (session clock); its body %s (catch %d)",
                           (unsigned long long)hand, p, (unsigned long long)sa, n_seen, (unsigned long long)(ok & 1), on ? "sits on" : "does not sit on", coop_sess_frame_ns() / 1e9,
                           dyn ? "dynamic, moved by its velocity" : "static, teleported", n);
                }
            if (on) {
                hl_lock();
                if ((h = hold_of(hand, 1)) != NULL) h->rider = r, h->who = p, h->seat_frame = fr;
                hl_unlock();
                break;
            }
        }
    }
    {   // (the held player's struggle, before the update counts it)
        uint64_t r = 0;
        int who = 0;
        hl_lock();
        if ((h = hold_of(hand, 0)) != NULL && h->rider) r = h->rider, who = h->who;
        hl_unlock();
        if (r && rides(r) != hand) {   // (test: a held stand-in found off its hand, before the hold sees it)
            static _Atomic int said_off;
            int32_t on = -1, st = -1;
            uint32_t mid = 0;
            float hp[3] = {0}, sp[3] = {0};
            uint64_t sa = coop_rd_ptr(r + 0x18);
            coop_rd(r + 0x38, &on, 4), coop_rd(r + 0x30, &mid, 4), coop_rd(hand + 0x24, &st, 4);
            coop_rd(hand + COOP_ACTOR_POS, hp, 12);
            if (sa) coop_rd(sa + COOP_ACTOR_POS, sp, 12);
            float dx = hp[0] - sp[0], dy = hp[1] - sp[1], dz = hp[2] - sp[2];
            if (atomic_fetch_add(&said_off, 1) < 40)
                rt_log("coop: swarm: hold: hand %llx's stand-in is off it before its update: its Rider riding %d, mount id %08x; the hand's state %d, %.1f m from the stand-in",
                       (unsigned long long)hand, on, mid, st, sqrtf(dx * dx + dy * dy + dz * dz));
        }
        if (r) {   // (a Link's type, so the hold ends as a Link's does: above)
            uint32_t ty = 0;
            if (coop_rd(node + 0xf0, &ty, 4) && ty != 0) ST32(node + 0xf0, 0);
        }
        if (r && left_said(m, who)) {   // (its player's Link left the hand in its own game: the stand-in let go, gate D)
            hl_lock();
            Off lo = (h = hold_of(hand, 0)) != NULL && h->rider == r ? take_off(h, "its player's Link left the hand in its own game") : (Off){0};
            hl_unlock();
            put_off(c, &lo);
            r = 0;
        }
        if (r && struggle_put(m, r, who)) {
            hl_lock();
            if ((h = hold_of(hand, 0)) != NULL && h->rider == r) h->mashed++;
            hl_unlock();
        }
    }
    {
        hl_lock();
        hold_standin = (h = hold_of(hand, 0)) != NULL && (h->rider || h->caught_standin);   // (its catch was of a stand-in, to its next GrabStart: the rumble plays on the first 18, an update after the let-go unless the struggle ended it)
        hl_unlock();
    }
    hold_deep = 1, c->pc = addr;
    rt_dispatch(c);
    hold_deep = 0, hold_standin = 0;
    uint32_t ph = 0;
    coop_rd(node + 0x80, &ph, 4);
    Off o = {0};
    uint32_t was = ph;
    int holding = 0, say = -1;
    hl_lock();
    h = hold_of(hand, 0);
    if (h) {
        was = h->phase;
        if (ph == 16 && was != 16) h->catch_frame = fr, h->caught_standin = h->rider != 0;   // (the catch: the hold's start)
        if ((ph == 18 || ph == 19 || ph == 14) && h->catch_frame && was != ph) {
            static _Atomic int said_len;
            if (atomic_fetch_add(&said_len, 1) < 200)
                rt_log("coop: swarm: hold: hand %llx's hold of %s lasted %u frames from its catch to its %s", (unsigned long long)hand,
                       h->caught_standin ? "a stand-in" : "this game's Link", fr - h->catch_frame, ph == 18 ? "GrabEnd" : ph == 19 ? "GrabFailed" : "next GrabStart");
            h->catch_frame = 0;
            if (ph == 14) h->caught_standin = 0;
        }
        if (ph == 14) h->caught_standin = 0;
        h->phase = ph, h->frame = fr;
        if (h->rider && (ph == 18 || ph == 19)) o = take_off(h, ph == 18 ? "its GrabEnd" : "its GrabFailed");
        else holding = h->rider != 0;
        // (a hold of this game's own Link is said too, with this game's player: the other game keeps the swarm with this
        // one through this game's stand, as for a stand-in's hold; held_answer acts only on its own player's number)
        int own = !h->rider && (ph == 16 || ph == 17 || ph == 20);
        say = holding ? h->who : own ? coop_net_id() : h->end_frame && fr - h->end_frame <= HOLD_TAIL_FRAMES ? 0 : -1;
    }
    hl_unlock();
    if (say >= 0) hold_say(m, say, ph);
    {   // (test: the holding hand's place, every 15 frames of a hold)
        uint32_t cf = 0;
        int st = 0;
        hl_lock();
        if ((h = hold_of(hand, 0)) != NULL) cf = h->catch_frame, st = h->caught_standin;
        hl_unlock();
        if (cf && (ph == 16 || ph == 17 || ph == 20)) hold_place_log(c, hand, node, ph, st, fr - cf);
    }
    if (was != ph) {
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 400)
            rt_log("coop: swarm: hold: hand %llx (run here) phase %u -> %u%s", (unsigned long long)hand, was, ph, holding || o.rider ? ", holding a stand-in" : "");
    }
    put_off(c, &o);
    if (holding) hold_type_write(c, hand, 0);   // (after the hold's own write of 6: research R74 round 9 2)
    return 1;
}

// The rumble main+0x2b6bb6c, called by a type-0 hold at its GrabEnd (from main+0x2373764, returning to main+0x2373768;
// its 16-byte handle the caller does not read: research R74 round 13 4): skipped in this game while the hold holds a
// stand-in, whose player's pad is in the other game. 1: skipped.
int en_swarm_rumble_hook(Cpu *c) {
    if (!hold_standin || c->x[30] != MOD_MAIN_BASE + 0x2373768) return 0;
    c->x[0] = 0, c->x[1] = 0;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: swarm: hold: the GrabEnd rumble of a stand-in's hold is not played here (its player's pad is in its own game)");
    return 1;
}

static int held_rider(uint64_t r) {
    int any = 0;
    hl_lock();
    for (int i = 0; i < HOLD_N && !any; i++) any = holds[i].hand && holds[i].rider == r;
    hl_unlock();
    return any;
}
static int coop_swarm_me_seated(void);
void en_swarm_getoff_seen(Cpu *c, uint64_t off) {   // (coop_enemy_hooks.c: the three get-offs, before they run)
    if (!c->x[0]) return;
    {   // (this game's Link, put on a hand by its owner's word: what takes it off, gate D; research R75 round 5)
        uint64_t link = coop_player_actor();
        if (link && c->x[0] == rider_of(link) && coop_swarm_me_seated()) {
            static _Atomic int said_me;
            if (atomic_fetch_add(&said_me, 1) < 60)
                rt_log("coop: swarm: held: this game's Link's Rider is taken off by main+0x%llx, called from main+0x%llx, at frame %u, %.3f s (session clock)", (unsigned long long)off,
                       (unsigned long long)(c->x[30] - MOD_MAIN_BASE), coop_sess_frame_no(), coop_sess_frame_ns() / 1e9);
            return;
        }
    }
    if (!held_rider(c->x[0])) return;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 60)
        rt_log("coop: swarm: hold: a held stand-in's Rider %llx is taken off by main+0x%llx, called from main+0x%llx (x1 %llx, x2 %llx)", (unsigned long long)c->x[0],
               (unsigned long long)off, (unsigned long long)(c->x[30] - MOD_MAIN_BASE), (unsigned long long)c->x[1], (unsigned long long)c->x[2]);
}

// Each frame, for a hand in the sync (coop_enemy_copy.c en_copy_precalc): a hold that holds a stand-in and has stopped
// (its update not run for HOLD_LOST_FRAMES), or a hand no longer run here, puts the stand-in off.
// (test: TOTK_COOP_TEST_MASH=<a>,<b>: the held player's game answers "mashes" from a s to a + b s after it learns of a
// hold, whatever its pad does, so a scripted run can show the struggle ending a hold)
static int mash_test(uint32_t held_frames) {
    static int on = -1;
    static float a, b;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_TEST_MASH"); on = e && sscanf(e, "%f,%f", &a, &b) == 2; }
    if (!on) return -1;
    float s = held_frames / 60.f;
    return s >= a && s < a + b;
}
static int me_left_of(uint64_t hand);
static void held_answer(Cpu *c, uint64_t hand, EnCell *m) {   // (a copy hand: is this game's player held by it?)
    MHold q, r = {0};
    int owner = 0;
    uint64_t age = ~0ull;
    if (!hand_id(m, &r.id, &r.epoch, &owner) || owner <= 0) return;
    int len = coop_ctr_latest(owner, ENM_HOLD, en_state_key(r.id) ^ HOLD_KEY, &q, sizeof q, &age);
    // (while the owner's game is paused its word stands with its world, up to 60 s: the hold pauses with the world of
    // the game that holds, as a ridden mount and a stood-on enemy are kept through a menu; the lead's decision for step
    // 3, 2026-11-23)
    uint64_t max_age = coop_sess_peer(owner) == COOP_SESS_PAUSED ? 60 * 1000000000ull : 200000000ull;
    int word = len == (int)sizeof q && q.kind == 1 && q.epoch == r.epoch && age < max_age && q.who != 0;
    int held = word && q.who == coop_net_id() && coop_net_id() > 0;
    uint32_t fr = coop_sess_frame_no(), since = 0, was = 0;
    hl_lock();
    Hold *h = hold_of(hand, word);
    if (h && word) h->any_word_frame = fr;
    if (h) {
        was = h->held_since;
        if (held && !was) h->held_since = fr, h->d_tries = 0;
        if (held) h->word_frame = fr, h->gen = atomic_load_explicit(&m->gen, memory_order_relaxed);
        if (!held) h->held_since = 0;
        since = h->held_since;
    }
    hl_unlock();
    if (held && !was) rt_log("coop: swarm: hold: this game's player is held by hand %llx, its owner's (player %d) word, phase %u, at frame %u, %.3f s (session clock)", (unsigned long long)hand, owner, q.phase, fr, coop_sess_frame_ns() / 1e9);
    if (!held) {
        if (was) rt_log("coop: swarm: hold: this game's player is let go by hand %llx after %u frames (its owner's word%s), at frame %u, %.3f s (session clock)", (unsigned long long)hand, fr - was, len == (int)sizeof q && q.kind == 1 && q.who == 0 ? "" : " gone", fr, coop_sess_frame_ns() / 1e9);
        return;
    }
    if (!h) return;   // (no room in the table: not answered)
    uint64_t link = coop_player_actor();
    int t = mash_test(fr - since);
    r.key = en_state_key(r.id) ^ MASH_KEY, r.kind = 2, r.who = (uint8_t)coop_net_id();
    r.phase = (uint8_t)me_left_of(hand);   // (1: this game's Link left the hand by itself, gate D)
    r.mash = (uint8_t)(t >= 0 ? t : link ? (int)(coop_guest_call(c, MOD_MAIN_BASE + FN_MASH, link, 0, 0, 0) & 1) : 0);
    coop_ctr_send(owner, ENM_HOLD, 0, &r, sizeof r);
}
void coop_swarm_hand_tick(Cpu *c, uint64_t hand, EnCell *m) {
    if (atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY) held_answer(c, hand, m);
    Off o = {0};
    int tail = 0;
    hl_lock();
    Hold *h = hold_of(hand, 0);
    uint32_t fr = coop_sess_frame_no();
    if (h) {   // (frames this hand's own calc did not run, its world standing, are not frames its hold stopped in: step 3)
        if (h->last_tick && fr - h->last_tick > 1) h->frame += fr - h->last_tick - 1;
        // (nor frames the game blocked the hand's update in: its blocked bit, actor+0x5ac bit 6, which a game-wide pause
        // tag sets on every actor from a menu's first frame, before this mod's own judge of a stand calls it after 150
        // ms (research zonai/sync-v3/run4/blocked: all 12 entries into "blocked 1" came before "this Link is paused").
        // The hold's update stops with it and comes back with it; in build/cov-gstand B let a held stand-in go 118
        // frames into its hold as its inventory opened)
        // At most BLOCKED_MAX frames in a row: the game may set the bit for more than a menu (a hand asleep, a time
        // stop), and past that the hold's take-off rules run as before, so no stand-in is held for good (the lead's
        // review of 5d1ad282)
        uint32_t f5ac = 0;
        int blocked = h->last_tick != fr && coop_rd(hand + 0x5ac, &f5ac, 4) && (f5ac & 0x40);
        if (!blocked && h->last_tick != fr) h->blk_run = 0;
        if (blocked && h->frame < fr && h->blk_run < BLOCKED_MAX) {
            h->frame++, h->blk_run++;
            if (h->blk_run == BLOCKED_MAX)
                rt_log("coop: swarm: hold: hand %llx blocked by the game %d frames in a row: its hold's take-off rules run again", (unsigned long long)hand, BLOCKED_MAX);
            // (how often it acts, test-run rule 10: the frames and the runs of them that met a hold)
            // (counted for an entry in a hold only, phases 14 to 20 or a stand-in on it: every hand of the swarm has an
            // entry, and dry-blk2 counted 600 for a 150-frame menu)
            static uint32_t blk_n, runs, last_fr;
            int in_hold = h->rider || (h->phase >= 14 && h->phase <= 20);
            if (in_hold) {
                blk_n++;
                if (fr != last_fr && fr != last_fr + 1) runs++;
                last_fr = fr;
            }
            if (in_hold && (blk_n == 1 || !(blk_n % 60)))
                rt_log("coop: swarm: hold: hand %llx holding %s: a frame its update was blocked by the game, not counted as its hold stopped; %u such frames in %u runs so far", (unsigned long long)hand, h->rider ? "a stand-in" : "this game's Link", blk_n, runs);
        }
        h->last_tick = fr;
    }
    if (h && h->rider) {
        if (atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) o = take_off(h, "the hand is no longer run here");
        else if (fr - h->frame > HOLD_LOST_FRAMES) o = take_off(h, "its hold stopped without its end");
    }
    if (h && !h->rider && h->end_frame && fr - h->end_frame <= HOLD_TAIL_FRAMES && fr - h->frame > 1) tail = 1;   // (its end still said, its update not running)
    hl_unlock();
    put_off(c, &o);
    if (tail && atomic_load_explicit(&m->state, memory_order_relaxed) == EM_OWNED) hold_say(m, 0, 0);
}

// ---- Gate D: this game's Link held by its copy of a hand, by the owner's word (PLAN.md "The Gloom Hands", gate D;
// research enemy/gaps/R75 rounds 1 and 2) -------------------------------------------------------------------------------
// The held player's own Link goes into its own eaten reaction (ExecutePlayerReactionEaten: its struggle, its gloom, its
// rumble) on this game's copy of the hand its owner's game states holds it (ENM_HOLD kind 1, held_answer), and out of
// it when that word ends. The game's only way in is the Player's reaction selector (SelectorPlayerSchedulerReaction):
// its slot 39 (main+0x883c3c), run every calc of the selector once it has picked, reaches the Eaten decision
// main+0x2785b7c only on a frame with a hit, which claims the seat from a fresh Eat contact, sets the Player
// component's +0xb00 bit 0x20000 (the eaten node's enter needs it) and picks the selector's Eaten child (byte
// selector+0x2b) [read: R75]. The owner's word comes on any frame, so at slot 39's entry, while it names this player
// and this Link sits on nothing, the hook does what main+0x27851f8 does after a catch: the seat claim main+0x502e60
// (this Link's Rider, a link to the copy hand, 1, 0), the bit, the pick main+0xd3c800(selector, [selector+0x2b]), and
// slot 39 answers 1 (its calc then runs no other pick). A catch this game would make by itself from its copy hand's
// own Eat contact (the copy's clip arms its Tongue) is refused at the decision's call: by this game's geometry and a
// network delay late, it could catch where the owner missed, and nothing on the copy hand would end it. When the
// owner's word ends, slot 39's hook takes this Link off that hand, main+0xc448c8(Rider, 1, 1), the hold's own release;
// the eaten node then ends on its lost mount. [guess: that the selector is calced every frame, read as far as its
// calc; that a hit while held picks no HugeHit: the native guard is not read, logged when it comes]
// A hand the word was heard for is still that copy here: its cell, the same generation, a copy, a MiasmaTentacle, and
// the word heard in the last 6 frames. A hand taken over here, deleted or another actor at its address is not.
static int word_holds(const Hold *h, uint32_t fr) {
    if (!h->held_since || fr - h->word_frame > 6) return 0;
    EnCell *m = en_cell_of(h->hand);
    uint32_t g = 0;
    char nm[32] = "";
    if (!m || atomic_load_explicit(&m->gen, memory_order_relaxed) != h->gen || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY) return 0;
    if (!coop_rd(h->hand + 0x10, &g, 4) || g != h->gen) return 0;
    return !strncmp(coop_actor_name(h->hand, nm, sizeof nm), "MiasmaTentacle", 14);
}
static uint64_t selector_actor(uint64_t sel) {
    uint64_t a = sel ? coop_rd_ptr(sel + 8) : 0, b = a ? coop_rd_ptr(a + 8) : 0;
    return b ? coop_rd_ptr(b + 0x1f8) : 0;
}
// The actor's link reference ([ref+0x40] the actor, [ref+0x48] its id), found among its first words as coop_mount.c
// coop_mount_precalc_ride finds a horse's
static uint64_t ref_of(uint64_t actor) {
    uint32_t id = 0;
    if (!coop_rd(actor + 0x10, &id, 4)) return 0;
    for (int o = 0; o < 0x400; o += 8) {
        uint64_t p = coop_rd_ptr(actor + (uint64_t)o);
        uint32_t rid = 0;
        if (p > 0x10000 && p != actor && coop_rd_ptr(p + 0x40) == actor && coop_rd(p + 0x48, &rid, 4) && rid == id) return p;
    }
    return 0;
}
// This game's Link's gloom (research R75 round 3; comps = [link+0x228]): the Life component L = [comps+0x2f8], its max
// hearts lost to gloom [[L+0x1848]+8] (quarter hearts), its life [[L+0x1830]+8] and max [[L+0x1838]+8]; the Condition
// component's record [[comps+0x1a8]+0x158], request word +0x18 (the eaten node sets 0x80) and state +0x1c; WorldInfo
// [comps+0x518], flags [[wi+0x1e8]+8] (the eaten node sets 0x2000). Logged every 15 frames while it sits on a hand and
// for 2 s after, and once a second otherwise, so the other Link's stands beside it (gate D, item 4).
static uint32_t react_calls;   // (slot 39's entries for this Link since the last gloom line: whether the selector runs every frame)
static void gloom_log(uint64_t link, int on_hand) {
    static uint32_t last, last_on;
    react_calls++;
    uint32_t fr = coop_sess_frame_no();
    if (on_hand) last_on = fr;
    int near = last_on && fr - last_on <= 120;
    if (fr - last < (near ? 15u : 60u)) return;
    uint32_t frames = fr - last, calls = react_calls;
    last = fr, react_calls = 0;
    uint64_t k = coop_actor_comps(link), L = k ? coop_rd_ptr(k + 0x2f8) : 0, cond = k ? coop_rd_ptr(k + 0x1a8) : 0, wi = k ? coop_rd_ptr(k + 0x518) : 0;
    uint64_t pg = L ? coop_rd_ptr(L + 0x1848) : 0, pl = L ? coop_rd_ptr(L + 0x1830) : 0, pm = L ? coop_rd_ptr(L + 0x1838) : 0;
    uint64_t cr = cond ? coop_rd_ptr(cond + 0x158) : 0, wf = wi ? coop_rd_ptr(wi + 0x1e8) : 0, cr2 = L ? coop_rd_ptr(coop_rd_ptr(L + 0x1908) + 0x158) : 0;
    int32_t gl = -1, lf = -1, mx = -1;
    uint32_t rq = 0, st = 0, fl = 0;
    if (pg) coop_rd(pg + 8, &gl, 4);
    if (pl) coop_rd(pl + 8, &lf, 4);
    if (pm) coop_rd(pm + 8, &mx, 4);
    if (cr) coop_rd(cr + 0x18, &rq, 4), coop_rd(cr + 0x1c, &st, 4);
    if (wf) coop_rd(wf + 8, &fl, 4);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 2000)
        rt_log("coop: swarm: held: gloom: this game's Link %s: gloom %d, life %d of %d; condition request %#x state %#x%s; world flags %#x; its reaction selector entered %u times in %u frames; at frame %u, %.3f s (session clock)",
               on_hand ? "on a hand" : "free", gl, lf, mx, rq, st, cr2 && cr2 != cr ? " (Life's record differs)" : "", fl, calls, frames, fr, coop_sess_frame_ns() / 1e9);
}
// This game's Link's seat by a hand's owner's word, this game's own (the lead's review, 2026-11-22: kept apart from
// the hand table, whose entries may be reused): the hand and its generation, and whether it left that hand by itself
// while the word still held (its struggle's GrabEnd is the owner's; a hit's HugeHit or its death here are its own).
static struct { uint64_t hand; uint32_t gen, frame; int seated, left; } me_seat;
static void seat_bit(uint64_t link, int on) {   // (the eaten node's enter needs Player +0xb00 bit 0x20000: R75 round 1)
    uint64_t pc = coop_rd_ptr(coop_actor_comps(link) + 0x3a8);
    uint32_t w = 0;
    if (pc && coop_rd(pc + 0xb00, &w, 4)) ST32(pc + 0xb00, on ? w | 0x20000 : w & ~0x20000u);
}
// The word for this game's player: the copy hand it names (word_holds), 0 none
static uint64_t word_hand(uint32_t fr, Hold **out) {
    uint64_t want = 0;
    for (int i = 0; i < HOLD_N && !want; i++) if (holds[i].hand && word_holds(&holds[i], fr)) want = holds[i].hand, *out = &holds[i];
    return want;
}
// Each frame at phase 0 (coop_spawn.c, beside the checker's), whatever runs of the Link: the release, when the word for
// the hand it was put on ends or names another (its owner's hold over, the hand taken over here or gone), with the
// hold's own get-off main+0xc448c8(Rider, 1, 1); and a Link off that hand by itself while the word still holds is told
// to the hand's owner (ENM_HOLD kind 2, phase 1: "left"), whose game then lets its stand-in go, and is not put back
// for that hold.
// A hand freed or gone mid-hold (its actor another or none: the generation at +0x10 changed) frees its place in the
// table, its stand-in let go first; none would otherwise, and 16 such would leave no place for a hold (the lead's review)
static void holds_sweep(Cpu *c) {
    for (int i = 0; i < HOLD_N; i++) {
        Off o = {0};
        hl_lock();
        Hold *h = &holds[i];
        uint32_t g = 0;
        int gone = h->hand && (!coop_rd(h->hand + 0x10, &g, 4) || g != h->agen);
        if (gone) {
            if (h->rider) o = take_off(h, "its hand is gone");
            memset(h, 0, sizeof *h);
        }
        hl_unlock();
        if (o.rider) {   // (the hand is gone: the get-off by the rider alone, its mount no longer resolving)
            uint64_t r = o.rider;
            int32_t riding = 0;
            if (coop_rd(r + 0x38, &riding, 4) && riding == 1) coop_guest_call(c, MOD_MAIN_BASE + COOP_RIDER_GET_OFF, r, 1, 1, 0);
            rt_log("coop: swarm: hold: player %d's stand-in let go: its hand %llx is gone", o.who, (unsigned long long)o.hand);
        }
    }
}
void coop_swarm_held_phase0(Cpu *c) {
    holds_sweep(c);
    uint64_t link = coop_player_actor(), r = link ? rider_of(link) : 0, on = r ? rides(r) : 0;
    uint32_t fr = coop_sess_frame_no();
    // This game's Link held natively by a hand of this game's that has since gone to another game (a change of owner
    // mid-hold: the copy's hold node no longer runs, and nothing would ever end the hold). In build/gd-held, A's world
    // stood in its own Link's hold, the stand offered the swarm, B took it, and A's Link sat 1,717 frames on A's copy of
    // the hand while B's hands caught A's stand-in: one Link held in each world. Ended cleanly here with the hold's own
    // release, as a load or a warp ends it (step 3; the stand itself no longer gives a holding swarm away).
    if (on && !(me_seat.seated && on == me_seat.hand)) {   // (with SWARM_HELD off a copy hand never seats this Link: the lead's review)
        EnCell *hm = en_cell_of(on);
        char nm[32] = "";
        if (hm && atomic_load_explicit(&hm->state, memory_order_relaxed) == EM_COPY && !strncmp(coop_actor_name(on, nm, sizeof nm), "MiasmaTentacle", 14)) {
            coop_guest_call(c, MOD_MAIN_BASE + COOP_RIDER_GET_OFF, r, 1, 1, 0);
            if (link) seat_bit(link, 0);
            rt_log("coop: swarm: held: this game's Link is taken off hand %llx, now another game's copy (a change of owner in its hold), at frame %u, %.3f s (session clock): it %s",
                   (unsigned long long)on, fr, coop_sess_frame_ns() / 1e9, rides(r) == on ? "still sits on it" : "is off");
            return;
        }
    }
    if (!me_seat.seated) return;
    Hold *hw = NULL;
    hl_lock();
    uint64_t want = word_hand(fr, &hw);
    hl_unlock();
    if (want != me_seat.hand) {
        if (r && on == me_seat.hand) coop_guest_call(c, MOD_MAIN_BASE + COOP_RIDER_GET_OFF, r, 1, 1, 0);
        if (link) seat_bit(link, 0);
        rt_log("coop: swarm: held: this game's Link is taken off hand %llx (its owner's hold has ended or its hand is gone) at frame %u, %.3f s (session clock): it %s",
               (unsigned long long)me_seat.hand, fr, coop_sess_frame_ns() / 1e9, r && rides(r) == me_seat.hand ? "still sits on it" : "is off");
        me_seat.seated = 0, me_seat.left = 0;
        return;
    }
    if (on != me_seat.hand) {   // (off it by itself, the word still holding)
        if (link) seat_bit(link, 0);
        me_seat.seated = 0, me_seat.left = 1;
        rt_log("coop: swarm: held: this game's Link left hand %llx by itself (%s) at frame %u, %.3f s (session clock): told to its owner", (unsigned long long)me_seat.hand,
               on ? "it sits on something else" : "it sits on nothing", fr, coop_sess_frame_ns() / 1e9);
    }
}
int en_swarm_react_hook(Cpu *c) {   // (the entry of slot 39, main+0x883c3c; x0 the selector)
    uint64_t sel = c->x[0], link = coop_player_actor();
    if (!link || selector_actor(sel) != link) return 0;
    uint64_t r = rider_of(link), on = r ? rides(r) : 0;
    { char nm0[32] = ""; gloom_log(link, on && !strncmp(coop_actor_name(on, nm0, sizeof nm0), "MiasmaTentacle", 14)); }
    uint32_t fr = coop_sess_frame_no();
    Hold *hw = NULL;
    hl_lock();
    uint64_t want = word_hand(fr, &hw);
    if (!want || (me_seat.left && want != me_seat.hand)) me_seat.left = 0;   // (a word for another hold, or none: a new one may seat it)
    int try_now = want && !on && r && !me_seat.seated && !me_seat.left && hw->d_tries < 5 && fr - hw->d_try_frame >= 30;
    if (try_now) hw->d_try_frame = fr, hw->d_tries++;
    uint32_t since = hw ? hw->held_since : 0, tries = hw ? hw->d_tries : 0, gen = hw ? hw->gen : 0;
    hl_unlock();
    if (!try_now) return 0;
    uint64_t ref = ref_of(want);
    if (!ref) { rt_log("coop: swarm: held: hand %llx has no link reference found: this game's Link is not put on it", (unsigned long long)want); return 0; }
    static __thread _Alignas(16) uint64_t lk[4];
    uint32_t id = 0;
    coop_rd(want + 0x10, &id, 4);
    memset(lk, 0, sizeof lk);
    lk[0] = coop_rd_ptr(r + 0x20), lk[1] = ref, memcpy(&lk[2], &id, 4);
    uint64_t ok = coop_guest_call(c, MOD_MAIN_BASE + COOP_RIDER_RIDE, r, (uint64_t)(uintptr_t)lk, 1, 0) & 1;
    if (rides(r) != want) {
        rt_log("coop: swarm: held: the seat claim on hand %llx for this game's Link answered %llu and it does not sit on it: not put in its eaten reaction (try %u)", (unsigned long long)want, (unsigned long long)ok, tries);
        return 0;
    }
    seat_bit(link, 1);
    uint8_t eaten = 0;
    coop_rd(sel + 0x2b, &eaten, 1);
    coop_guest_call(c, MOD_MAIN_BASE + FN_REACT_PICK, sel, eaten, 0, 0);
    me_seat.hand = want, me_seat.gen = gen, me_seat.frame = fr, me_seat.seated = 1, me_seat.left = 0;
    rt_log("coop: swarm: held: this game's Link is put on hand %llx by its owner's word (heard from frame %u) and its reaction picks Eaten (child %u) at frame %u, %.3f s (session clock)", (unsigned long long)want, since, eaten, fr, coop_sess_frame_ns() / 1e9);
    c->x[0] = 1;
    return 1;
}
// Whether this game's Link left the hand by itself in this hold (coop_swarm_held_phase0): held_answer tells the owner.
static int me_left_of(uint64_t hand) { return me_seat.left && me_seat.hand == hand; }
static int coop_swarm_me_seated(void) { return me_seat.seated; }
// The selector's picks (main+0xd3c800, x0 the selector, w1 the child) of this game's Link while it sits on a Gloom hand
// or in the 2 s after: logged with its HugeHit child (byte selector+0x26) and its Eaten child (+0x2b), so a run shows
// whether a hit while held breaks the hold (PLAN.md "The Gloom Hands", gate D's measured items). The pick runs.
void en_swarm_pick_seen(Cpu *c) {
    uint64_t sel = c->x[0], link = coop_player_actor();
    if (!link || selector_actor(sel) != link) return;
    static uint32_t last_on;
    uint32_t fr = coop_sess_frame_no();
    uint64_t r = rider_of(link), on = r ? rides(r) : 0;
    char nm[32] = "";
    if (on && !strncmp(coop_actor_name(on, nm, sizeof nm), "MiasmaTentacle", 14)) last_on = fr;
    if (!last_on || fr - last_on > 120) return;
    uint8_t huge = 0, eaten = 0;
    coop_rd(sel + 0x26, &huge, 1), coop_rd(sel + 0x2b, &eaten, 1);
    uint32_t ch = (uint32_t)c->x[1] & 0xff;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 200)
        rt_log("coop: swarm: held: this game's Link's reaction picks child %u (%s; HugeHit %u, Eaten %u) at frame %u, %.3f s (session clock), %s", ch,
               ch == eaten ? "Eaten" : ch == huge ? "HugeHit" : "another", huge, eaten, fr, coop_sess_frame_ns() / 1e9, on ? "on a hand" : "off its hand");
}
// A contact on this game's Link taken out of its list before its reaction reads it (coop_contact.c contacts_filter,
// after the outcome is told; research R75 round 4: refused or with its Eat bit cleared, a copy hand's Tongue is still a
// hit, a flinch the owner's stand-in never had, and a further one on a held Link picks HugeHit, which ends the hold):
// from a copy hand, its Eat (entry +0x1b2 bit 5: the catch is its owner's word, en_swarm_react_hook), and while this
// Link sits on that hand, every contact of it. 1: take it out.
int coop_swarm_contact_drop(uint64_t attacker, uint8_t f1b2) {
    if (attacker <= 0x10000) return 0;
    EnCell *m = en_cell_of(attacker);
    char nm[32] = "";
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY || strncmp(coop_actor_name(attacker, nm, sizeof nm), "MiasmaTentacle", 14)) return 0;
    {   // (only while the hand's owner's game runs: one gone, paused or loading leaves a copy that no word comes from until
        // the hand-over takes it, and its Eat is then this game's to decide; the lead's review, 2026-11-22)
        Enid id;
        uint32_t ep = 0;
        int owner = 0;
        if (!hand_id(m, &id, &ep, &owner) || owner <= 0 || coop_sess_peer(owner) != COOP_SESS_RUNS) return 0;
    }
    uint64_t link = coop_player_actor(), r = link ? rider_of(link) : 0;
    int sits = r && rides(r) == attacker;
    if (!sits && !(f1b2 & 0x20)) return 0;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: swarm: held: a contact of copy hand %llx on this game's Link is taken out (%s) at frame %u, %.3f s (session clock)", (unsigned long long)attacker, sits ? "this Link sits on it" : "its Eat: the catch is its owner's", coop_sess_frame_no(), coop_sess_frame_ns() / 1e9);
    return 1;
}
// The Eaten decision's call (main+0x2785b7c from main+0x2785278; x0 the selector, x1 &already): refused for this game's
// Link while an Eat contact in its received list comes from a copy hand, unless a hand this game runs made one too.
int en_swarm_eaten_hook(Cpu *c) {
    if (c->x[30] != MOD_MAIN_BASE + RET_EATEN_PICK) return 0;
    uint64_t link = coop_player_actor();
    if (!link || selector_actor(c->x[0]) != link) return 0;
    // (not while this Link sits on a hand: there a refused Eat is a failed catch, which picks a hit by the hit level,
    // and the hit's reaction ends the eaten node; research R75 round 3. The native "already riding" answer is left to
    // the game, and the run logs what the reaction picks while held: en_swarm_pick_seen)
    { uint64_t r = rider_of(link); if (r && rides(r)) return 0; }
    uint64_t k = coop_actor_comps(link), C = k ? coop_rd_ptr(k + 0x428) : 0, L = C ? coop_rd_ptr(C + 0x50) : 0, tab = L ? coop_rd_ptr(L + 0x10) : 0;
    uint32_t a = 0, b = 0;
    if (!tab || !coop_rd(L + 8, &a, 4) || !coop_rd(L + 0x18, &b, 4)) return 0;
    uint32_t n = a < b ? a : b;
    if (n > 64) n = 64;
    int copy_eat = 0, own_eat = 0;
    uint64_t from = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t e = tab + (uint64_t)i * 0x1c0;
        uint8_t f94 = 0, f1b2 = 0;
        if (!coop_rd(e + 0x94, &f94, 1) || !coop_rd(e + 0x1b2, &f1b2, 1) || !(f1b2 & 0x20)) continue;
        uint64_t lnk = e + ((f94 & 1) ? 0x78 : 0x60), ref = coop_rd_ptr(lnk + 8), att = ref ? coop_rd_ptr(ref + 0x40) : 0;
        EnCell *m = att > 0x10000 ? en_cell_of(att) : NULL;
        char nm[32] = "";
        if (!m || strncmp(coop_actor_name(att, nm, sizeof nm), "MiasmaTentacle", 14)) continue;
        int st = atomic_load_explicit(&m->state, memory_order_relaxed);
        if (st == EM_COPY) copy_eat = 1, from = att; else if (st == EM_OWNED) own_eat = 1;
    }
    if (!copy_eat || own_eat) return 0;
    if (c->x[1] > 0x10000) ST8(c->x[1], 0);
    c->x[0] = 0;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: swarm: held: an Eat of copy hand %llx on this game's Link is not taken here: its owner's game decides the catch", (unsigned long long)from);
    return 1;
}

// The held stand-in's body, dynamic or static (research R74 round 21): a held Link's main body is a dynamic body active
// in the world (its +0x68 0x9404, the hand's too), which nothing writes during the hold; the stand-in's is asked to be
// static (motion type 0) every tick and teleported onto the seat every tick (0x1444 | 0x04000000: static, the
// teleport latch), an infinite mass inside the hand's tip that the solver can only resolve by pushing the hand, the
// hand then carried 3 to 16 m off its kernel at 5 to 10 m/s and its far test tripping (build/gc-bodies, gc-groups).
// Dynamic, the held stand-in is moved to its seat by its velocity (coop_players.c held_follow), not teleported.
// Dynamic by default (build/gc-dyn, 2026-11-23, 59.8 fps: the held stand-in's body read 0x9404 as a held Link's, the
// hand at rest at 0.04 and 0.08 m/s over two holds that ran to their GrabEnd, where the static holds' hands slid at
// 3.3 and 5.0 m/s). TOTK_COOP_TEST_HELD_DYN: 0 static (as before), ab every second hold (both kinds in one run).
int coop_swarm_held_dynamic(uint64_t actor) {
    static int mode = -1;
    if (mode < 0) { const char *e = cfg_get("TOTK_COOP_TEST_HELD_DYN"); mode = !e ? 1 : !strcmp(e, "ab") ? 2 : *e != '0'; }
    if (!mode || !coop_swarm_holds_standin(actor)) return 0;
    return mode == 1 || (atomic_load(&standin_catches) & 1);
}
// Whether this actor is a stand-in a hand here holds, sitting on it: its place is then the seat's, which its own Rider
// gives it each frame (research R74 round 14: the Rider's pass seats its actor at the seat matrix times its own local
// rows), not its owner's reported place, which before gate D is that of a Link standing free in its own game; placed
// there and its body moved there every frame, the held stand-in dragged its hand 15 to 29 m (build/gate-c1, -c2).
// coop_players.c leaves it to the seat while so.
int coop_swarm_holds_standin(uint64_t actor) {
    if (!actor) return 0;
    uint64_t r = rider_of(actor), hand = 0;
    if (!r) return 0;
    hl_lock();
    for (int i = 0; i < HOLD_N && !hand; i++) if (holds[i].hand && holds[i].rider == r) hand = holds[i].hand;
    hl_unlock();
    return hand && rides(r) == hand;
}

// Step 3 (the lead's decision, 2026-11-23): the game whose hand holds someone keeps the swarm and its hands through its
// own stand, as a ridden mount; the hold pauses with that world. coop_enemy.c own_pass asks the first in a stand: a
// hand this game runs that holds a rider (15 to 18, or 20, the struggle), its update run up to 4 frames before the stand
// began. coop_enemy.c's paused take-over asks the second: a copy hand here whose owner's word names someone held,
// heard in the last 6 frames (the word is kept through the owner's pause, held_answer).
int coop_swarm_keep_through_stand(const char *name) {
    if (!name || strncmp(name, "Miasma", 6)) return 0;
    int ms = coop_stood_for_ms();
    uint32_t fr = coop_sess_frame_no(), stand = ms >= 0 ? (uint32_t)(ms * 60 / 1000) + 1 : 0;
    int any = 0;
    hl_lock();
    for (int i = 0; i < HOLD_N && !any; i++) {
        const Hold *h = &holds[i];
        any = h->hand && h->node && ((h->phase >= 15 && h->phase <= 18) || h->phase == 20) && fr - h->frame <= HOLD_LOST_FRAMES + stand;
    }
    hl_unlock();
    return any;
}
int coop_swarm_word_held(const char *name) {
    if (!name || strncmp(name, "Miasma", 6)) return 0;
    uint32_t fr = coop_sess_frame_no();
    int any = 0;
    hl_lock();
    for (int i = 0; i < HOLD_N && !any; i++) any = holds[i].hand && holds[i].any_word_frame && fr - holds[i].any_word_frame <= 6;
    hl_unlock();
    return any;
}
// Whether a hand this game runs is in a hold now (phases 14 to 18, its update run in the last HOLD_LOST_FRAMES): the
// hand-over offers no swarm while one is (coop_enemy.c handover), so a hold is not torn across games.
// How long the longest hold this game runs has lasted since its catch, in frames (a hand in phases 16 to 18 whose update
// ran in the last HOLD_LOST_FRAMES); -1 none. For the test TOTK_COOP_EN_TEST_OFFER_HOLD (coop_enemy.c handover).
int coop_swarm_held_frames(void) {
    uint32_t fr = coop_sess_frame_no();
    int best = -1;
    hl_lock();
    for (int i = 0; i < HOLD_N; i++) {
        const Hold *h = &holds[i];
        if (h->hand && h->catch_frame && h->phase >= 16 && h->phase <= 18 && fr - h->frame <= HOLD_LOST_FRAMES && (int)(fr - h->catch_frame) > best)
            best = (int)(fr - h->catch_frame);
    }
    hl_unlock();
    return best;
}
int coop_swarm_holding(void) {
    uint32_t fr = coop_sess_frame_no();
    int any = 0;
    hl_lock();
    for (int i = 0; i < HOLD_N && !any; i++) any = holds[i].hand && holds[i].phase >= 14 && holds[i].phase <= 18 && fr - holds[i].frame <= HOLD_LOST_FRAMES;
    hl_unlock();
    return any;
}

// The Gloom Hands' swarm, once a second (research enemy/gaps/R74-gloom-hands.md, rounds 1 to 3; PLAN.md "The Gloom
// Hands"): for each live MiasmaSwarm, its role in the enemy sync (o this game runs it, c a copy, - not synced),
// its body (kernel +0x134, 0 "Ganondorf" the Phantom Ganon, 1 "Swarm"; kernel
// [comps+0x340], set by main+0x1bb9974), its BSA form key (a name, at [BSA+0x2628], BSA [comps+0x158]), its kernel's
// state (+0x250: 6 keeps the hands asleep, its leave wakes them, main+0x1bb4d70), and its hands as its own ActorHolder
// holds them under "MiasmaTentacle" ([comps+0xc8]; asleep ones too, which the live-actor list leaves out): how many,
// how many asleep (bit 0 of the hand's sleep mask, actor+0x28: main+0x55251c sets it, main+0x9d5414 clears it), and how
// many of them the kernel's slots name (u32 count at kernel+0x748, the slots behind the pointer at kernel+0x750, 0x58
// each, +0x18 the hand; filled at the kernel's start, main+0x1bbc8a4). Stage 1's second question: does a copy's game
// have its hands asleep, or none at all.
static uint64_t sw_link_actor(uint64_t link) {   // (an actor link's actor, live: coop_enemy_rel.c link_actor)
    uint64_t ref = link ? coop_rd_ptr(link + 8) : 0;
    uint32_t id = ~0u, rid = 0;
    if (!ref || !coop_rd(link + 0x10, &id, 4) || id == ~0u || !coop_rd(ref + 0x48, &rid, 4) || rid != id) return 0;
    return coop_rd_ptr(ref + 0x40);
}
int coop_swarm_hands(uint64_t comps, uint64_t *out, int max) {   // (the holder's "MiasmaTentacle" entries' actors)
    uint64_t H = comps ? coop_rd_ptr(comps + 0xc8) : 0, root = H ? coop_rd_ptr(H + 0x28) : 0, stack[64];
    int sp = 0, visited = 0, n = 0;
    if (root) stack[sp++] = root;
    while (sp && visited++ < 64) {
        uint64_t nd = stack[--sp], l = coop_rd_ptr(nd), r = coop_rd_ptr(nd + 8);
        if (l && sp < 64) stack[sp++] = l;
        if (r && sp < 64) stack[sp++] = r;
        uint64_t kp = coop_rd_ptr(nd + 0x18), arr = coop_rd_ptr(nd + 0x30);
        uint32_t cnt = 0;
        char kn[32] = "";
        if (!kp || !coop_rd(kp, kn, sizeof kn - 1) || strcmp(kn, "MiasmaTentacle") || !arr || !coop_rd(nd + 0x28, &cnt, 4) || cnt > 16) continue;
        for (uint32_t i = 0; i < cnt && n < max; i++) {
            uint64_t e = coop_rd_ptr(arr + 8ull * i), c = e ? sw_link_actor(e + 0x28) : 0;
            if (c) out[n++] = c;
        }
    }
    return n;
}

// ---- The Gloom Hands' swarm wakes its hands in the copy's game too (research enemy/gaps/R74-gloom-hands.md, round 3) ----
// A MiasmaSwarm keeps its hands asleep in its kernel's state 6 and wakes them as it leaves it: the kernel ([comps+0x340],
// its own component) runs a table of 12 states, and main+0x1bba104(kernel+0x250, n) runs the old state's leave, the new
// state's enter, then stores n; state 6's enter sets each held hand's sleep bit (main+0x55251c), its leave
// (main+0x1bb4d70) clears it (main+0x9d5414) [read]. The swarm's AI asks those changes, and a copy runs no AI, so in the
// stage 1 run (build/run-gloom1) the copy's game never had a hand awake [seen: no live hand there]. So the game that runs
// the swarm states its kernel's state (EnState kst, + 1), and the copy's game makes each change of it through
// main+0x1bba104 on its own kernel, so each state's leave and enter run there as in the owner's, its own hands sleeping
// and waking with them. Not into or out of states 7 and 8, the stuck timer's give-up endings (main+0x1bbb964), whose
// modules are the AI's (they drop and delete) [read: R74 round 2 4; what each other state does is not read]. In stage
// 1's run the copy's kernel stood at state 0 while its owner's went 6, 2: a rule keyed on state 6 alone would not have
// woken anything there [seen]. Its hands are its own actors with their own AI
// (each game's hands grab and let go its own Link).
// Test (TOTK_COOP_TEST_GLOOM_KILL=<s>; survey_places.ps1's special "gloom-spring"): that long after the game that runs a
// swarm first states it, each of its hands has its life set to 0, so its swarm springs out (all hands gone) and the copy's
// follow of state 5 is seen. The life: the hand's life component [comps+0x2f8], its value at [L+0x1830]+8 [guess: R74
// round 5 names it as the Player's; that a hand dies of it natively is not read].
static void swarm_kill_test(uint64_t actor) {
    static int at = -2;
    static uint64_t first_ns;
    static int done;
    if (at == -2) { const char *v = cfg_get("TOTK_COOP_TEST_GLOOM_KILL"); at = v ? atoi(v) : -1; }
    if (at < 0 || done) return;
    uint64_t now = plat_now_ns();
    if (!first_ns) first_ns = now;
    if (now - first_ns < (uint64_t)at * 1000000000ull) return;
    uint64_t hands[16];
    int n = coop_swarm_hands(coop_actor_comps(actor), hands, 16), k = 0;
    for (int i = 0; i < n; i++) {
        uint64_t L = coop_rd_ptr(coop_actor_comps(hands[i]) + 0x2f8), v = L ? coop_rd_ptr(L + 0x1830) : 0;
        uint32_t life = 0;
        if (v && coop_rd(v + 8, &life, 4)) ST32(v + 8, 0), k++;
    }
    done = 1;
    rt_log("coop: swarm: test: the swarm %llx's %d hands given life 0 (%d of %d had a life value)", (unsigned long long)actor, n, k, n);
}
// ---- A swarm's hands die in every game (PLAN.md "The Gloom Hands", stage 3; ENM_SWARM) ---------------------------------
// Each game has the swarm's hands as its own actors (its holder's "MiasmaTentacle" entries, in the holder's order, the same
// in every game [guess: the same placement's data]), and each game's Link strikes its own. So a hand's death is told: the
// game that runs the swarm, when one of its hands dies, tells every game (kind 1), which gives its own hand of that index
// life 0; a copy's game, when one of its hands dies where its owner's was not told dead, tells the owner (kind 2), which
// kills its own and then tells every game. A kind 1 is taken only from the swarm's owner, a kind 2 only by the owner, the
// index below 16. Dead: the hand's life value 0, its life component [comps+0x2f8], value [L+0x1830]+8 [guess, R74 round
// 5], counted only once it was seen above 0. A hand that lives again (its swarm re-makes it; not read) is seen alive and
// may die again.
typedef struct { Enid id; uint32_t epoch; uint8_t kind, idx, pad[2]; } MSwarm;
static int sw_hand_life(uint64_t hand, uint32_t *life) {
    uint64_t L = coop_rd_ptr(coop_actor_comps(hand) + 0x2f8), v = L ? coop_rd_ptr(L + 0x1830) : 0;
    return v && coop_rd(v + 8, life, 4);
}
static void sw_hand_kill(uint64_t hand) {
    uint64_t L = coop_rd_ptr(coop_actor_comps(hand) + 0x2f8), v = L ? coop_rd_ptr(L + 0x1830) : 0;
    uint32_t life = 0;
    if (v && coop_rd(v + 8, &life, 4) && life) ST32(v + 8, 0);
}
void en_swarm_hands_phase0(void) {   // (phase 0, the enemy sync's lock held)
    uint64_t me = coop_ctr_me();
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->cell < 0 || !e->owner || strncmp(e->name, "MiasmaSwarm", 11) || !coop_actor_is(e->actor, e->gen)) continue;
        uint64_t hands[16];
        int n = coop_swarm_hands(coop_actor_comps(e->actor), hands, 16);
        for (int k = 0; k < n; k++) {
            uint32_t life = 0;
            if (en_cell_of(hands[k]) || !sw_hand_life(hands[k], &life)) continue;   // (a hand the enemy sync holds: its death is the sync's, gate A)
            uint16_t bit = (uint16_t)(1u << k);
            if (life) { e->sw_seen |= bit, e->sw_dead &= (uint16_t)~bit, e->sw_told &= (uint16_t)~bit, e->sw_ack &= (uint16_t)~bit; continue; }
            if (!(e->sw_seen & bit)) continue;
            // (a copy's game sends its kind 2 again once a second until its owner's kind 1 for that hand comes: one sent
            // as the owner changed went to the game that no longer runs it)
            uint32_t fr = coop_sess_frame_no();
            if ((e->sw_dead & bit) && e->owner != me && (e->sw_told & bit) && !(e->sw_ack & bit) && fr - e->sw_resend >= 60) {
                MSwarm m = {e->id, e->epoch, 2, (uint8_t)k, {0}};
                en_send(en_peer_id(e->owner), ENM_SWARM, &m, sizeof m), e->sw_resend = fr;
            }
            if (e->sw_dead & bit) continue;
            e->sw_dead |= bit;
            if (e->sw_told & bit) continue;   // (its death came by word: not told back)
            MSwarm m = {e->id, e->epoch, (uint8_t)(e->owner == me ? 1 : 2), (uint8_t)k, {0}};
            if (e->owner == me) en_send_all(ENM_SWARM, &m, sizeof m);
            else en_send(en_peer_id(e->owner), ENM_SWARM, &m, sizeof m), e->sw_resend = fr;
            e->sw_told |= bit;
            float hp[3] = {0}, sp[3] = {0};
            coop_rd(hands[k] + COOP_ACTOR_POS, hp, 12), coop_rd(e->actor + COOP_ACTOR_POS, sp, 12);
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: swarm: %s %016llx's hand %d (%+.1f %+.1f %+.1f m from its swarm) died here: told %s", e->name, (unsigned long long)e->id.a, k, hp[0] - sp[0], hp[1] - sp[1], hp[2] - sp[2], e->owner == me ? "every game" : "its owner");
        }
    }
}
int en_swarm_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_SWARM) return 0;
    const MSwarm *q = (const MSwarm *)m->d;
    if (m->len != (int)sizeof *q || q->idx >= 16 || (q->kind != 1 && q->kind != 2)) return 1;
    uint64_t me = coop_ctr_me();
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || !enid_eq(e->id, q->id) || e->cell < 0 || strncmp(e->name, "MiasmaSwarm", 11) || !coop_actor_is(e->actor, e->gen)) continue;
        if (q->kind == 1 ? e->owner != m->from : e->owner != me) return 1;   // (a death from its owner; a death asked of the owner only)
        uint64_t hands[16];
        int n = coop_swarm_hands(coop_actor_comps(e->actor), hands, 16);
        if (q->idx >= n) return 1;
        if (en_cell_of(hands[q->idx])) return 1;   // (a hand the enemy sync holds: its death is the sync's; a life written on a copy is taken for a blow)
        uint16_t bit = (uint16_t)(1u << q->idx);
        e->sw_told |= bit;   // (killed by word: phase 0 does not tell it back, unless this game runs it and the word was a copy's)
        if (q->kind == 1) e->sw_ack |= bit;   // (its owner's word: a copy's kind 2 for it is not sent again)
        if (q->kind == 2) {
            if (e->sw_dead & bit) { MSwarm r = {e->id, e->epoch, 1, q->idx, {0}}; en_send_all(ENM_SWARM, &r, sizeof r); return 1; }   // (already dead here: its word again)
            e->sw_told &= (uint16_t)~bit;   // (the owner tells every game of its own hand's death in phase 0)
        }
        float hp[3] = {0}, sp[3] = {0};
        coop_rd(hands[q->idx] + COOP_ACTOR_POS, hp, 12), coop_rd(e->actor + COOP_ACTOR_POS, sp, 12);
        sw_hand_kill(hands[q->idx]);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: swarm: %s %016llx's hand %d (%+.1f %+.1f %+.1f m from its swarm) given life 0: %s", e->name, (unsigned long long)e->id.a, q->idx, hp[0] - sp[0], hp[1] - sp[1], hp[2] - sp[2], q->kind == 1 ? "its owner's died" : "it died in a copy's game");
        return 1;
    }
    return 1;
}
int8_t en_swarm_state_of(uint64_t actor, const char *name) {   // (the owner: its kernel's state + 1; 0 not a swarm)
    if (strncmp(name, "MiasmaSwarm", 11)) return 0;
    swarm_kill_test(actor);
    uint64_t k = coop_rd_ptr(coop_actor_comps(actor) + 0x340);
    int32_t st = -1;
    return k && coop_rd(k + 0x250, &st, 4) && st >= 0 && st < 12 ? (int8_t)(st + 1) : 0;
}
// The body and form with the state (stage 2; research R74 round 5, read): the owner's AI swaps its body where it changes
// state, and a copy runs no AI, so the copy takes them from the state it follows. At the spring-out (state 5) the owner
// sets BodyType 0, "Ganondorf", and resets its BSA form; back to the swarm (state 6) BodyType 1, "Swarm", and the form
// "Swarm" [read: the graphs; that only these two states carry the swaps is not read]. The body: main+0x1bb9974(kernel,
// BodyType), the controller's matter body, kernel+0x134, a no-op when it matches. The form: main+0x88d524(BSA+0x1a88,
// &key, reset), which keeps the key's pointer (so a static one), then for a change clears BSA+0x24 bit 0x4000, for a
// reset calls main+0x88d794(BSA) and sets it (ChangeForm main+0xd1417c, ResetForm main+0x2502b40) [read]. The model's
// visibility, ForceNoHit and perception, other nodes of that step, are not made here.
static const char *const sw_key_swarm = "Swarm", *const sw_key_default = "cReservedDefaultFormChangeKey";
static void swarm_body(Cpu *c, uint64_t actor, EnCell *m, uint64_t k, int st) {
    // (the Phantom Ganon body from the owner's state 5 to its state 6; the form the body's: "Swarm" with the swarm body,
    // the reset one with the Ganon body. Each made only when it differs, and tried again at most once in 30 frames: a
    // call that did not take is not made every frame. The form is keyed on the form itself, not only on a body swap: a
    // copy that starts in state 6 with the swarm body kept its default form in the stage 1 run)
    if (st == 5) m->sw_ganon = 1;
    else if (st == 6) m->sw_ganon = 0;
    uint32_t fr = coop_sess_frame_no();
    if (fr - m->sw_try < 30) return;
    int want_body = m->sw_ganon ? 0 : 1;
    int32_t body = -1;
    uint64_t bsa = en_bsa(actor), fp = bsa ? coop_rd_ptr(bsa + 0x2628) : 0;
    char form[16] = "";
    if (fp) coop_rd(fp, form, sizeof form - 1);
    int form_ok = want_body ? !strcmp(form, "Swarm") : strcmp(form, "Swarm") != 0;
    if (!coop_rd(k + 0x134, &body, 4) || (body == want_body && (form_ok || !bsa))) return;
    m->sw_try = fr;
    if (body != want_body) coop_guest_call(c, MOD_MAIN_BASE + 0x1bb9974, k, (uint64_t)want_body, 0, 0);
    if (bsa && !form_ok) {
        if (want_body == 1) {   // (ChangeForm, main+0xd1417c)
            coop_guest_call(c, MOD_MAIN_BASE + 0x88d524, bsa + 0x1a88, (uint64_t)(uintptr_t)&sw_key_swarm, 0, 0);
            ST32(bsa + 0x24, LD32(bsa + 0x24) & ~0x4000u);
        } else if (!(LD32(bsa + 0x24) & 0x4000u)) {   // (ResetForm, main+0x2502b40: only while its bit is clear, as there)
            coop_guest_call(c, MOD_MAIN_BASE + 0x88d524, bsa + 0x1a88, (uint64_t)(uintptr_t)&sw_key_default, 1, 0);
            coop_guest_call(c, MOD_MAIN_BASE + 0x88d794, bsa, 0, 0, 0);
            ST32(bsa + 0x24, LD32(bsa + 0x24) | 0x4000u);
        }
    }
    int32_t now = -1;
    char form2[16] = "";
    coop_rd(k + 0x134, &now, 4);
    fp = bsa ? coop_rd_ptr(bsa + 0x2628) : 0;
    if (fp) coop_rd(fp, form2, sizeof form2 - 1);
    if (m->kst_said < 30) m->kst_said++, rt_log("coop: swarm: the copy %llx's body from %d to %d (now %d), its form from \"%.12s\" to \"%.12s\", with its owner's state %d", (unsigned long long)actor, body, want_body, now, form, form2, st);
}
// ---- A copy hand's link to its swarm (PLAN.md "The Gloom Hands", gate D; research R74 rounds 2, 3, 6) ----------------
// A hand's actions read its TentacleInfo, an actor-blackboard pointer (key 0x231c4a98) to its swarm kernel's slot that
// names it, which its brain's OneShotMiasmaTentacleInitialize sets (main+0x25447d4) and a copy, whose brain never runs,
// never has; one of its actions run by the act layer without it read through a null at node+0x50 and crashed both games
// (main+0x2375b00, build/gate-a). So before a copy hand's action is run, its TentacleInfo is set as the node sets it: the
// slot of its own game's swarm kernel whose +0x18 is the hand (count kernel+0x748, the slots behind [kernel+0x750], 0x58
// each), stored by the blackboard's own setter main+0x2371a44(blackboard, index, &value). The blackboard is
// main+0x9f7a78(hand); the key's index is found as main+0x26b4908 finds it: open addressing over the {hash, index}
// table at [bb+0x2b8], count at bb+0x2c4, from hash % count; the value's array is [bb+0x290], the index under bb+0x288.
// [guess: that the Initialize node's other two steps, the hand's link to its swarm and its controller unit's mode 2, are
// not needed for its actions; the act layer's run says]
static int sw_tinfo_index(uint64_t bb) {
    uint64_t tab = coop_rd_ptr(bb + 0x2b8);
    uint32_t cnt = 0;
    if (!tab || !coop_rd(bb + 0x2c4, &cnt, 4) || !cnt || cnt > 4096) return -1;
    uint32_t start = 0x231c4a98u % cnt, k = start;
    do {
        uint32_t h = 0, ix = 0;
        if (!coop_rd(tab + (uint64_t)k * 8, &h, 4) || !h) return -1;
        if (h == 0x231c4a98u) { coop_rd(tab + (uint64_t)k * 8 + 4, &ix, 4); return (int32_t)ix; }
        k = k + 1 < cnt ? k + 1 : 0;
    } while (k != start);
    return -1;
}
void en_swarm_hand_tinfo(Cpu *c, uint64_t hand, EnCell *m) {   // (a MiasmaTentacle in the sync, copy or owned, before its calc)
    uint64_t bb = coop_guest_call(c, MOD_MAIN_BASE + 0x9f7a78, hand, 0, 0, 0);
    int ix = bb > 0x10000 ? sw_tinfo_index(bb) : -1;
    int32_t n = 0;
    uint64_t vals = bb > 0x10000 ? coop_rd_ptr(bb + 0x290) : 0;
    static _Atomic int said_why;
    if (ix < 0 || !vals || !coop_rd(bb + 0x288, &n, 4) || ix >= n) {   // (no such key: said, a few times)
        if (atomic_fetch_add(&said_why, 1) < 6) rt_log("coop: swarm: hand %llx: no TentacleInfo key on its blackboard (blackboard %llx, index %d, values %llx, count %d)", (unsigned long long)hand, (unsigned long long)bb, ix, (unsigned long long)vals, n);
        return;
    }
    if (coop_rd_ptr(vals + (uint64_t)ix * 8)) return;   // (set already)
    uint64_t slot = 0;
    for (int i = 0; i < EN_N && !slot; i++) {   // (its own game's swarm whose kernel's slot names it)
        En *e = &en_tab[i];
        if (!e->used || e->cell < 0 || strncmp(e->name, "MiasmaSwarm", 11) || !coop_actor_is(e->actor, e->gen)) continue;
        uint64_t k = coop_rd_ptr(coop_actor_comps(e->actor) + 0x340), arr = k ? coop_rd_ptr(k + 0x750) : 0;
        uint32_t ns = 0;
        if (!arr || !coop_rd(k + 0x748, &ns, 4) || ns > 16) continue;
        for (uint32_t s = 0; s < ns && !slot; s++) if (coop_rd_ptr(arr + (uint64_t)s * 0x58 + 0x18) == hand) slot = arr + (uint64_t)s * 0x58;
    }
    if (!slot) {
        if (atomic_fetch_add(&said_why, 1) < 6) rt_log("coop: swarm: hand %llx: no TentacleInfo, and no swarm kernel slot here names it", (unsigned long long)hand);
        return;
    }
    static _Alignas(16) uint64_t val;
    val = slot;
    coop_guest_call(c, MOD_MAIN_BASE + 0x2371a44, bb, (uint64_t)ix, (uint64_t)(uintptr_t)&val, 0);
    int ok = coop_rd_ptr(vals + (uint64_t)ix * 8) == slot;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: swarm: the hand %llx's TentacleInfo (%s) set to its swarm's slot %llx: %s", (unsigned long long)hand,
                                                atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY ? "a copy" : "run here", (unsigned long long)slot, ok ? "taken" : "refused");
}
void en_swarm_follow(Cpu *c, uint64_t actor, EnCell *m) {   // (the copy, before its calc)
    if (!m->show_kst) return;
    int want = m->show_kst - 1;
    uint64_t k = coop_rd_ptr(coop_actor_comps(actor) + 0x340);
    int32_t st = -1;
    if (!k || !coop_rd(k + 0x250, &st, 4) || st < 0 || st >= 12 || st == 7 || st == 8 || want == 7 || want == 8) return;
    uint64_t x[31], sp = c->sp, pc = c->pc, lr = c->x[30];
    memcpy(x, c->x, sizeof x);
    swarm_body(c, actor, m, k, want);
    if (st == want) { memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc, c->x[30] = lr; return; }
    coop_guest_call(c, MOD_MAIN_BASE + 0x1bba104, k + 0x250, (uint64_t)want, 0, 0);
    memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc, c->x[30] = lr;
    int32_t now = -1;
    coop_rd(k + 0x250, &now, 4);
    if (m->kst_said < 20) m->kst_said++, rt_log("coop: swarm: the copy %llx's kernel from state %d to its owner's %d (now %d): its hands %s", (unsigned long long)actor, st, want, now, want == 6 ? "put to sleep" : st == 6 ? "woken" : "as they were");
}
