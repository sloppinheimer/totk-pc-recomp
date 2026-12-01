// The rotating ground's sync: moved out of coop_world.c as it was (docs/coop/enemy-sync.md B.28: the world file
// is taken apart so the older enemy sync in it can go). Nothing here is the enemy sync's. Its packets come in on the
// HIT channel, which the world file's peer_tick reads and hands to ground_take.
#include <math.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "coop_far.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_notices.h"
#include "coop_world_int.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"

// ---- rotating ground (TotK Online's ActorGroundControlSync, read for behaviour only): a GroundControlActor_Rotate
// actor turns the platforms tied to it. Two nodes in 1.4.3 drive the same turn helper (main+0x298a20c: (helper, input,
// out)): the actor's own logic node ActorLogicGroundControlRotate (its parameters name it; enter main+0x1cf0160,
// update main+0x1cf0260: x0 the node, x1 the frame time; node+8 the actor, helper at node+0x28), and the AI node
// ExecuteGroundControlRotate (vtable main+0x37733c0; enter main+0x2329078, update main+0x2329170: x1+0xc the frame
// time; actor [[[node+8]+8]+0x1f8], helper at node+0x20). Helper: +8 top speed, +0xc acceleration (RotateSpeedX,
// RotateAccelX times pi/180, set by the enter), +0x10 speed now, +0x14 the angle (radians, kept in 0..2 pi), +0x18
// the ground control's index. Its input: two bytes, turn and turn the other way, then the frame time. With either on,
// the speed goes to the top speed; with neither, to 0; while the speed is not 0 it adds speed * time to the angle and
// puts the turn on the ground control (main+0x2988330). The logic node reads its two bytes each update from the
// actor's blackboard, RotateAxisX and RotateAxisXInv (main+0x1b13c9c, the two calls before the helper): a placed one
// whose switch is off stands still (the H-5 one in a pair test: the helper ran each frame, the turn was never set,
// 2026-11-07). The logic node's angle at node+0x3c is TotK Online's 1.2.1 place.
// Each update's entry is hooked (coop_ground_hook, coop_spawn.c). The host (the lowest player id in this game's map: ground_map_host) sends
// each node's angle, speed and two switch bytes ten times a second ("GR" packets, up to GR_MAX), and in the others a
// node's update first takes the host's: its angle moved on by the host's speed for the time since it came, the speed,
// and (logic nodes) the switch bytes, answered in place of its own blackboard's, so the platforms turn and stand as
// the host's.
// Test: TOTK_COOP_TEST_GROUND=<s>[,x,y,z] (both games, tools/coop/ground_pair_3rd.txt): at that world time this Link
// is put at x y z (default 4 m above the placed one at 2394.5 267.0 520.8, Banc/MainField/H-5_Static, RotateSpeedX
// 6); every second each node's state and what turns ground near the Link are logged (ground_probe_log).
// TOTK_COOP_TEST_GROUND_SPIN=1: the host turns its logic nodes on (RotateAxisX answered 1), for a test where the
// platform's switch is off.
#define GH_SPEED 0x10   // helper+
#define GH_ANGLE 0x14
#define GH_TOP 0x8
#define GROUND_N 32
// The nodes seen (the updates run on game threads): node, its actor, its helper, when last seen, the switch bytes its
// blackboard last gave (logic nodes); key and home set by the tick.
static struct {
    _Atomic uint64_t node, actor, helper;
    _Atomic int64_t seen_us;
    _Atomic uint32_t key;
    _Atomic uint8_t on, inv, logic;
    float home[3];
} gnodes[GROUND_N];
static struct { _Atomic uint32_t key; GroundState s; _Atomic uint64_t ns; } ground_in[GR_MAX];   // the host's
static int ground_test_on(void) {
    static int on = -1;
    if (on < 0) on = cfg_get("TOTK_COOP_TEST_GROUND") != NULL;
    return on;
}
static int ground_spin(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_TEST_GROUND_SPIN"); on = e && *e == '1'; }
    return on;
}
// The game that states the moving ground: the lowest player id among the players in this game's map (coop_notices.c
// coop_map_here, a peer's NetState.map), this game included. The world's host (coop_world_role 1, the lowest id of all)
// stated it before 2026-11-25: with player 1 in the world and players 2 and 3 in one shrine, nobody stated that shrine's
// ground (player 1 runs none of its nodes) and 2 and 3 refused each other's (the lead's review). Kept 100 ms.
static _Atomic int map_host_id;
static _Atomic uint64_t map_host_ns;
static int ground_map_host(void) {
    uint64_t now = plat_now_ns();
    if (now - atomic_load(&map_host_ns) < 100000000ull && atomic_load(&map_host_id)) return atomic_load(&map_host_id);
    uint16_t coop_map_here(void);
    int me = coop_net_id(), low = me;
    uint16_t here = coop_map_here();
    for (int i = 1; i <= COOP_MAX_PLAYERS; i++) {
        if (i == me || !coop_net_live(i)) continue;
        NetState st;
        uint64_t age = 0;
        if (!coop_net_remote(i, &st, &age) || st.map != here) continue;
        if (!low || i < low) low = i;
    }
    atomic_store(&map_host_id, low), atomic_store(&map_host_ns, now);
    return low;
}
static int ground_host_me(void) { int me = coop_net_id(); return me && ground_map_host() == me; }
static float wrap_2pi(float a) {
    const float tp = 6.28318531f;
    a = fmodf(a, tp);
    return a < 0 ? a + tp : a;
}
// Test counters (ground_probe_log): node updates and enters of each kind, helper runs, turns set (with their callers).
static _Atomic uint32_t gp_update[2], gp_enter[2], gp_helper, gp_set;
static struct { _Atomic uint64_t lr; _Atomic uint32_t n, idx; } gp_callers[16];
// While a logic node's update runs on this thread: its slot, how many blackboard bytes it has read, and what to answer.
static __thread int bb_slot = -1, bb_reads, bb_force;
static __thread uint8_t bb_want[2];
static int ground_slot(uint64_t node, uint64_t actor, uint64_t helper, int logic) {
    int f = -1;
    for (int i = 0; i < GROUND_N && f < 0; i++) if (atomic_load_explicit(&gnodes[i].node, memory_order_acquire) == node) f = i;
    for (int i = 0; i < GROUND_N && f < 0; i++) {
        uint64_t z = 0;
        if (atomic_compare_exchange_strong(&gnodes[i].node, &z, node)) f = i, atomic_store(&gnodes[i].key, 0);
    }
    if (f < 0) return -1;
    atomic_store_explicit(&gnodes[f].actor, actor, memory_order_relaxed);
    atomic_store_explicit(&gnodes[f].helper, helper, memory_order_relaxed);
    atomic_store_explicit(&gnodes[f].logic, (uint8_t)logic, memory_order_relaxed);
    atomic_store_explicit(&gnodes[f].seen_us, frame_step_world_us(), memory_order_release);
    return f;
}
// The host's state for this key, moved on to now; 0 if none fresh.
static int ground_host(uint32_t key, GroundState *out) {
    uint64_t now = plat_now_ns();
    for (int i = 0; i < GR_MAX; i++) {
        uint64_t ns = atomic_load_explicit(&ground_in[i].ns, memory_order_acquire);
        if (!ns || atomic_load_explicit(&ground_in[i].key, memory_order_relaxed) != key || now - ns > 1000000000ull) continue;
        *out = ground_in[i].s;
        if (atomic_load_explicit(&ground_in[i].ns, memory_order_acquire) != ns) return 0;   // changed while read
        out->angle = wrap_2pi(out->angle + out->speed * (float)(now - ns) / 1e9f);
        return 1;
    }
    return 0;
}
static void ground_take_host(int f, uint64_t helper) {   // a guest: the host's angle and speed before the update
    uint32_t key = atomic_load_explicit(&gnodes[f].key, memory_order_acquire);
    GroundState s;
    if (!key || ground_host_me() || !ground_host(key, &s)) return;
    uint32_t b;
    memcpy(&b, &s.angle, 4), ST32(helper + GH_ANGLE, b);
    memcpy(&b, &s.speed, 4), ST32(helper + GH_SPEED, b);
    bb_force = 1, bb_want[0] = s.on, bb_want[1] = s.inv;
    static _Atomic int said;
    if (!atomic_fetch_add(&said, 1)) rt_log("coop: ground %08x turns as the host's (angle %.3f, speed %.3f, on %d %d)", key, s.angle, s.speed, s.on, s.inv);
}
// ---- Swaying ground (GroundControlActor_WaveLoop): 12 in shrines (Dungeon044, 053, 066), 2 in the world -----------
// [read, 2026-11-25] Two nodes drive one wave helper, main+0x298ac9c (helper, {frame time, factor}): the actor's logic
// node ActorLogicGroundControlWaveLoop (update main+0x1cf0668: x0 the node, x1 the frame time; node+8 the actor, the
// helper at node+0x28, its input at node+0x20) and the AI node ExecuteGroundControlWaveLoop (vtable main+0x3773778;
// enter main+0x2329dd0, update main+0x2329edc: x1+0xc the frame time, factor 0 while its byte [node+0x78] is 0; the
// actor [[[node+8]+8]+0x1f8], the helper at node+0x20). Helper: cycles at +8 +0xc +0x10 (linear x y z) and +0x20 +0x24
// +0x28 (angular), radii +0x14 .. and +0x2c .., six phases +0x38 (linear x), +0x3c (y), +0x40 (z), +0x44 (angular x),
// +0x48, +0x4c, each moved on by 2 pi * time * factor / its cycle and kept in 0..2 pi; +0x50 the ground control's
// index. The swing put on the ground control is sin of each phase times its radius. The enter (main+0x298a800) takes
// each phase from where the group stands now (asin of offset / radius), so a phase runs from whenever that game loaded
// the place: two games' swings stand apart by their load times. As the turning ground: the host sends each node's six
// phases ten times a second ("WV" packets), and in the others each node's update first takes the host's, moved on to
// now by its own cycles, when they stand more than WAVE_EPS apart (counted: adopted, corrected).
#define WAVE_EPS 0.05f
#define WAVE_N 32
static struct {
    _Atomic uint64_t node, actor, helper;
    _Atomic int64_t seen_us;
    _Atomic uint32_t key, gen, factor;   // factor: the update's, as float bits (0 paused)
    _Atomic uint8_t logic, taken, unplaced;
} wnodes[WAVE_N];
static struct { _Atomic uint32_t key; WaveState s; _Atomic uint64_t ns; } wave_in[WV_MAX];
static _Atomic uint32_t n_wave_adopt, n_wave_fix, n_wave_sent, n_wave_unplaced, n_wave_stale;
static int wave_slot(uint64_t node, uint64_t actor, uint64_t helper, int logic, float factor) {
    int f = -1;
    for (int i = 0; i < WAVE_N && f < 0; i++) if (atomic_load_explicit(&wnodes[i].node, memory_order_acquire) == node) f = i;
    for (int i = 0; i < WAVE_N && f < 0; i++) {
        uint64_t z = 0;
        if (atomic_compare_exchange_strong(&wnodes[i].node, &z, node)) f = i, atomic_store(&wnodes[i].key, 0), atomic_store(&wnodes[i].taken, 0), atomic_store(&wnodes[i].unplaced, 0);
    }
    if (f < 0) return -1;
    atomic_store_explicit(&wnodes[f].actor, actor, memory_order_relaxed);
    atomic_store_explicit(&wnodes[f].helper, helper, memory_order_relaxed);
    atomic_store_explicit(&wnodes[f].logic, (uint8_t)logic, memory_order_relaxed);
    uint32_t g = 0, fb;
    coop_rd(actor + 0x10, &g, 4), memcpy(&fb, &factor, 4);
    atomic_store_explicit(&wnodes[f].gen, g, memory_order_relaxed), atomic_store_explicit(&wnodes[f].factor, fb, memory_order_relaxed);
    atomic_store_explicit(&wnodes[f].seen_us, frame_step_world_us(), memory_order_release);
    return f;
}
static float wave_diff(float a, float b) {   // a - b, in -pi..pi
    float d = wrap_2pi(a - b);
    return d > 3.14159265f ? d - 6.28318531f : d;
}
static void wave_take_host(int f, uint64_t helper) {   // a guest: the host's phases, moved on to now, before the update
    uint32_t key = atomic_load_explicit(&wnodes[f].key, memory_order_acquire);
    if (!key || ground_host_me()) return;
    uint64_t now = plat_now_ns();
    for (int i = 0; i < WV_MAX; i++) {
        uint64_t ns = atomic_load_explicit(&wave_in[i].ns, memory_order_acquire);
        if (!ns || atomic_load_explicit(&wave_in[i].key, memory_order_relaxed) != key || now - ns > 1000000000ull) continue;
        WaveState s = wave_in[i].s;
        if (atomic_load_explicit(&wave_in[i].ns, memory_order_acquire) != ns) return;   // changed while read
        static const int cyc[6] = {0x8, 0xc, 0x10, 0x20, 0x24, 0x28};
        float age = (float)(now - ns) / 1e9f, want[6], have[6];
        int apart = 0;
        for (int k = 0; k < 6; k++) {
            float cy = 0;
            coop_rd(helper + (uint64_t)cyc[k], &cy, 4), coop_rd(helper + 0x38 + 4 * (uint64_t)k, &have[k], 4);
            // (moved on only while the host's runs: its factor 0, paused, keeps its phases where it stated them)
            want[k] = fabsf(cy) > 1.1920929e-07f && s.factor != 0 ? wrap_2pi(s.ph[k] + 6.28318531f * age * s.factor / cy) : s.ph[k];
            if (!isfinite(want[k]) || !isfinite(have[k])) return;
            apart |= fabsf(wave_diff(want[k], have[k])) > WAVE_EPS;
        }
        if (!apart) return;
        for (int k = 0; k < 6; k++) { uint32_t b; memcpy(&b, &want[k], 4), ST32(helper + 0x38 + 4 * (uint64_t)k, b); }
        int first = !atomic_exchange(&wnodes[f].taken, 1);
        uint32_t n = atomic_fetch_add(first ? &n_wave_adopt : &n_wave_fix, 1) + 1;
        if (first || n <= 5 || n % 200 == 0)
            rt_log("coop: wave %08x sways as the host's: %s (%u such)", key, first ? "its phases taken" : "its phases put right, more than 0.05 rad apart", n);
        return;
    }
}

// ---- Ground on a rail (GroundControlActor_RailLoop): 3 in Dungeon007, 1 in Dungeon043 -----------------------------
// [read, 2026-12-01] Its logic node (enter main+0x1cefc9c, update main+0x1cefe48: node+8 the actor) drives the rail helper
// at node+0x38 (main+0x298b1bc(helper, {move byte, the rail +8, frame time +0x10}, out); node+0x20 the byte, node+0x28 the rail, as
// its last update had them). Helper: +8 the cursor, which main+0x29508d8(speed, time, cursor, out, rail) moves on: +0 the
// rail point's index, +4 the part of the way to the next, +8 a byte, the direction, +0xc the wait left at a point; +0x1c the
// speed (MoveVel); +0x38 the ground control's index. Where it stands is main+0x29513bc(index + part, rail, place, direction).
// Each game's cursor starts at its enter, so two games' platforms stand apart by their load times.
// The update reads its move byte (main+0x1b13c9c, back to main+0x1cefea0) with the node in x20, before it moves the cursor, so
// that read, hooked already, is where the host's cursor is taken: moved on to now by the game's own function, and only when
// it stands more than RAIL_EPS from this game's. It is stated with the swaying ground's, by the actor's placement:
// ph[0] the index over 100, ph[1] the part, ph[2] the direction, ph[3] the wait over 10, factor its move byte.
#define RAIL_READ_LR 0x1cefea0
#define RAIL_EPS 0.15f
#define RAIL_N 8
static struct { _Atomic uint64_t node, actor; _Atomic int64_t seen_us; _Atomic uint32_t key, gen; _Atomic uint8_t taken, unplaced; } rnodes[RAIL_N];
static _Atomic uint32_t n_rail_adopt, n_rail_fix;
typedef struct { uint32_t idx; float part; uint8_t dir, pad[3]; float wait; } RailCursor;
static int rail_cursor(uint64_t node, RailCursor *o, uint64_t *rail, uint32_t *n) {
    *rail = coop_rd_ptr(node + 0x28);
    return *rail && coop_rd(*rail + 8, n, 4) && *n > 1 && *n < 600 && coop_rd(node + 0x40, o, sizeof *o) && o->idx < *n && isfinite(o->part) && isfinite(o->wait);
}
static void rail_at(Cpu *c, uint64_t rail, const RailCursor *q, float out[3]) {
    static __thread float pd[6];
    __uint128_t v0 = c->v[0];
    float t = (float)q->idx + q->part;
    uint32_t b;
    memcpy(&b, &t, 4);
    c->v[0] = b, memset(pd, 0, sizeof pd);
    coop_guest_call(c, MOD_MAIN_BASE + 0x29513bc, rail, (uint64_t)(uintptr_t)pd, (uint64_t)(uintptr_t)(pd + 3), 0);
    c->v[0] = v0, memcpy(out, pd, 12);
}
static void rail_read(Cpu *c, uint64_t node) {   // the node's update, before its cursor moves
    uint64_t a = node > 0x10000 ? coop_rd_ptr(node + 8) : 0;
    if (!a) return;
    int f = -1;
    for (int i = 0; i < RAIL_N && f < 0; i++) if (atomic_load_explicit(&rnodes[i].node, memory_order_acquire) == node) f = i;
    for (int i = 0; i < RAIL_N && f < 0; i++) {
        uint64_t z = 0;
        if (atomic_compare_exchange_strong(&rnodes[i].node, &z, node)) f = i, atomic_store(&rnodes[i].key, 0), atomic_store(&rnodes[i].taken, 0), atomic_store(&rnodes[i].unplaced, 0);
    }
    if (f < 0) return;
    uint32_t g = 0, key = atomic_load_explicit(&rnodes[f].key, memory_order_acquire), n;
    coop_rd(a + 0x10, &g, 4);
    if (atomic_load(&rnodes[f].actor) != a || atomic_load(&rnodes[f].gen) != g) key = 0, atomic_store(&rnodes[f].key, 0);   // (another actor's node at this address)
    atomic_store(&rnodes[f].actor, a), atomic_store(&rnodes[f].gen, g);
    atomic_store_explicit(&rnodes[f].seen_us, frame_step_world_us(), memory_order_release);
    if (!key || ground_host_me()) return;
    uint64_t now = plat_now_ns(), rail;
    static __thread RailCursor q;
    RailCursor me;
    float speed = 0, at[3], mine[3], d2 = 0;
    if (!rail_cursor(node, &me, &rail, &n) || !coop_rd(node + 0x38 + 0x1c, &speed, 4) || !isfinite(speed)) return;
    for (int i = 0; i < WV_MAX; i++) {
        uint64_t ns = atomic_load_explicit(&wave_in[i].ns, memory_order_acquire);
        if (!ns || atomic_load_explicit(&wave_in[i].key, memory_order_relaxed) != key || now - ns > 1000000000ull) continue;
        WaveState s = wave_in[i].s;
        if (atomic_load_explicit(&wave_in[i].ns, memory_order_acquire) != ns) return;   // changed while read
        memset(&q, 0, sizeof q);
        q.idx = (uint32_t)(s.ph[0] * 100.0f + 0.5f), q.part = s.ph[1], q.dir = s.ph[2] > 0.5f, q.wait = s.ph[3] * 10.0f;
        if (q.idx >= n || !(q.part >= 0 && q.part <= 1)) return;
        if (s.factor != 0) {   // (the host's moves: on to now)
            __uint128_t v0 = c->v[0], v1 = c->v[1];
            float age = (float)(now - ns) / 1e9f;
            uint32_t b0, b1;
            static __thread uint8_t out[4];
            memcpy(&b0, &speed, 4), memcpy(&b1, &age, 4);
            c->v[0] = b0, c->v[1] = b1;
            coop_guest_call(c, MOD_MAIN_BASE + 0x29508d8, (uint64_t)(uintptr_t)&q, (uint64_t)(uintptr_t)out, rail, 0);
            c->v[0] = v0, c->v[1] = v1;
        }
        if (q.idx >= n || !isfinite(q.part) || !isfinite(q.wait)) return;
        rail_at(c, rail, &q, at), rail_at(c, rail, &me, mine);
        for (int k = 0; k < 3; k++) d2 += (at[k] - mine[k]) * (at[k] - mine[k]);
        if (!(d2 > RAIL_EPS * RAIL_EPS)) return;
        memcpy((void *)(uintptr_t)(node + 0x40), &q, 9);   // (its index, part and direction)
        memcpy((void *)(uintptr_t)(node + 0x40 + 0xc), &q.wait, 4);
        int first = !atomic_exchange(&rnodes[f].taken, 1);
        uint32_t k = atomic_fetch_add(first ? &n_rail_adopt : &n_rail_fix, 1) + 1;
        if (first || k <= 5 || k % 200 == 0) rt_log("coop: rail: %08x runs as the host's: its cursor %s, %.2f m off (point %u + %.2f; %u such)", key, first ? "taken" : "put right", sqrtf(d2), q.idx, q.part, k);
        return;
    }
}
static void rail_tick(int64_t now_us, WavePacket *p) {   // from wave_tick: each node keyed once, the host's cursors stated
    for (int i = 0; i < RAIL_N; i++) {
        uint64_t node = atomic_load_explicit(&rnodes[i].node, memory_order_acquire), a = atomic_load(&rnodes[i].actor), rail;
        uint32_t g = 0, n, key = atomic_load(&rnodes[i].key);
        int32_t st = 0;
        if (!node || !a) continue;
        if (now_us - atomic_load(&rnodes[i].seen_us) > 2000000) {
            atomic_store(&rnodes[i].key, 0), atomic_store(&rnodes[i].actor, 0), atomic_store_explicit(&rnodes[i].node, 0, memory_order_release);
            continue;
        }
        if (atomic_load(&rnodes[i].unplaced) || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || !coop_rd(a + 0x10, &g, 4) || g != atomic_load(&rnodes[i].gen)) continue;
        if (!key) {
            char nm[64];
            float home[3];
            int coop_actor_placed(uint64_t a);   // coop_world.c
            coop_actor_name(a, nm, sizeof nm);
            if (!coop_rd(a + COOP_ACTOR_POS, home, 12)) continue;
            if (!coop_actor_placed(a)) { atomic_store(&rnodes[i].unplaced, 1); continue; }
            key = coop_world_actor_key(a, nm, home);
            atomic_store_explicit(&rnodes[i].key, key, memory_order_release);
            rt_log("coop: rail: %s %08x at %.1f %.1f %.1f runs on its rail here", nm, key, home[0], home[1], home[2]);
        }
        RailCursor q;
        uint8_t mv = 0;
        if (!ground_host_me() || p->n >= WV_MAX || !rail_cursor(node, &q, &rail, &n)) continue;
        coop_rd(node + 0x20, &mv, 1);
        WaveState *s = &p->w[p->n++];
        memset(s, 0, sizeof *s);
        s->key = key, s->ph[0] = (float)q.idx / 100.0f, s->ph[1] = fminf(1, fmaxf(0, q.part)), s->ph[2] = q.dir != 0;
        s->ph[3] = fminf(6, fmaxf(0, q.wait) / 10.0f), s->factor = mv != 0;
    }
}

// ---- A floating water tap (DgnObj_FloatingWaterTap_A_03: 5 in Dungeon069) --------------------------------------------
// [read, 2026-12-01] Its ExecuteShootFloatingWater (vtable main+0x37ab310; enter main+0x2453ef0, update main+0x24545b0) shoots a
// block of water each time the countdown at node+0x24 (30ths of a second, from IntervalTime, a float [node+0x58] points to, x 30) reaches
// 0, and counts only while the byte at node+0x30 is set: the last block is 1 m off, or there is none. Both start at its enter,
// so two games' taps shoot out of step by their load times. The map's host states both with the swaying ground's, by the tap's
// placement (ph[0] the countdown as a part of its start, times 6; ph[1] the byte); the others' countdown, while both count, is
// the host's moved on to now, taken when it stands more than TAP_EPS off. The node is seen at its tick, through the hit
// switches' own list (coop_switch.c coop_switch_node): taps alone, and only where one is loaded.
#define TAP_VT 0x37ab310
#define TAP_EPS 2.0f
#define TAP_N 8
static struct { _Atomic uint64_t node, actor; _Atomic int64_t seen_us; _Atomic uint32_t key, gen; } taps[TAP_N];
static _Atomic uint32_t n_tap;
static int tap_state(uint64_t node, float *left, float *from, uint8_t *on) {
    uint64_t ip = coop_rd_ptr(node + 0x58);
    return ip && coop_rd(ip, from, 4) && (*from *= 30.0f, coop_rd(node + 0x24, left, 4)) && coop_rd(node + 0x30, on, 1) && isfinite(*left) && isfinite(*from) && *from >= 1 && *from < 36000;
}
void coop_ground_tap(uint64_t node, uint64_t actor) {   // (an AI node of a tap's is ticked)
    if (!coop_world_role() || coop_rd_ptr(node) != MOD_MAIN_BASE + TAP_VT) return;
    int f = -1;
    for (int i = 0; i < TAP_N && f < 0; i++) if (atomic_load_explicit(&taps[i].node, memory_order_acquire) == node) f = i;
    for (int i = 0; i < TAP_N && f < 0; i++) {
        uint64_t z = 0;
        if (atomic_compare_exchange_strong(&taps[i].node, &z, node)) f = i, atomic_store(&taps[i].key, 0);
    }
    if (f < 0) return;
    uint32_t g = 0, key = atomic_load_explicit(&taps[f].key, memory_order_acquire);
    coop_rd(actor + 0x10, &g, 4);
    if (atomic_load(&taps[f].actor) != actor || atomic_load(&taps[f].gen) != g) key = 0, atomic_store(&taps[f].key, 0);
    atomic_store(&taps[f].actor, actor), atomic_store(&taps[f].gen, g);
    atomic_store_explicit(&taps[f].seen_us, frame_step_world_us(), memory_order_release);
    float left, from;
    uint8_t on;
    if (!key || ground_host_me() || !tap_state(node, &left, &from, &on) || !on) return;
    uint64_t now = plat_now_ns();
    for (int i = 0; i < WV_MAX; i++) {
        uint64_t ns = atomic_load_explicit(&wave_in[i].ns, memory_order_acquire);
        if (!ns || atomic_load_explicit(&wave_in[i].key, memory_order_relaxed) != key || now - ns > 1000000000ull) continue;
        WaveState s = wave_in[i].s;
        if (atomic_load_explicit(&wave_in[i].ns, memory_order_acquire) != ns) return;   // changed while read
        float want = s.ph[0] / 6.0f * from - 30.0f * (float)(now - ns) / 1e9f;
        if (s.ph[1] < 0.5f || want < 1 || fabsf(want - left) <= TAP_EPS) return;   // (the host's waits, or is shooting now)
        memcpy((void *)(uintptr_t)(node + 0x24), &want, 4);
        uint32_t k = atomic_fetch_add(&n_tap, 1) + 1;
        if (k <= 10 || k % 200 == 0) rt_log("coop: tap: %08x shoots with the host's: its countdown %.1f -> %.1f of %.0f (%u such)", key, left, want, from, k);
        return;
    }
}
static void tap_tick(int64_t now_us, WavePacket *p) {   // from wave_tick
    for (int i = 0; i < TAP_N; i++) {
        uint64_t node = atomic_load_explicit(&taps[i].node, memory_order_acquire), a = atomic_load(&taps[i].actor);
        uint32_t g = 0, key = atomic_load(&taps[i].key);
        int32_t st = 0;
        float left, from;
        uint8_t on;
        if (!node || !a) continue;
        if (now_us - atomic_load(&taps[i].seen_us) > 2000000) {
            atomic_store(&taps[i].key, 0), atomic_store(&taps[i].actor, 0), atomic_store_explicit(&taps[i].node, 0, memory_order_release);
            continue;
        }
        if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || !coop_rd(a + 0x10, &g, 4) || g != atomic_load(&taps[i].gen)) continue;
        if (!key) {
            char nm[64];
            float home[3];
            int coop_actor_placed(uint64_t a);   // coop_world.c
            coop_actor_name(a, nm, sizeof nm);
            if (!coop_rd(a + COOP_ACTOR_POS, home, 12) || !coop_actor_placed(a)) continue;
            key = coop_world_actor_key(a, nm, home);
            atomic_store_explicit(&taps[i].key, key, memory_order_release);
        }
        if (!ground_host_me() || p->n >= WV_MAX || !tap_state(node, &left, &from, &on)) continue;
        WaveState *s = &p->w[p->n++];
        memset(s, 0, sizeof *s);
        s->key = key, s->ph[0] = 6.0f * fminf(1, fmaxf(0, left / from)), s->ph[1] = on != 0, s->factor = 1;
    }
}

int coop_ground_hook(Cpu *c, uint64_t off) {   // coop_spawn.c coop_hook, with the main offset entered
    if (off == 0x1b13c9c && c->x[30] == MOD_MAIN_BASE + RAIL_READ_LR && coop_world_role()) rail_read(c, c->x[20]);   // (a rail's update reads its move byte)
    if (off == 0x1b13c9c && bb_slot < 0) return 0;   // (a read every system makes: out at once)
    if (off == 0x2329edc || off == 0x1cf0668) {   // the WaveLoop nodes' updates ("Swaying ground", above)
        if (!coop_world_role()) return 0;
        uint64_t node = c->x[0], ai = off == 0x2329edc;
        uint64_t a = !node ? 0 : ai ? coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(node + 8) + 8) + 0x1f8) : coop_rd_ptr(node + 8);
        // (its factor this update: the AI node's is 0 while the byte at [node+0x78] is 0, else 1; the logic node's input
        // at node+0x24, beside the frame time it writes at node+0x20)
        float factor = 1.0f;
        if (ai) { uint64_t bp = coop_rd_ptr(node + 0x78); uint8_t b = 1; if (bp && coop_rd(bp, &b, 1)) factor = b ? 1.0f : 0.0f; }
        else if (!coop_rd(node + 0x24, &factor, 4) || !isfinite(factor)) factor = 1.0f;
        int f = a ? wave_slot(node, a, node + (ai ? 0x20 : 0x28), !ai, factor) : -1;
        if (f >= 0) wave_take_host(f, node + (ai ? 0x20 : 0x28));
        return 0;
    }
    if (!coop_world_role()) return 0;
    int test = ground_test_on();
    if (off == 0x298a20c) { if (test) atomic_fetch_add_explicit(&gp_helper, 1, memory_order_relaxed); return 0; }
    if (off == 0x2329078 || off == 0x1cf0160) { if (test) atomic_fetch_add_explicit(&gp_enter[off == 0x1cf0160], 1, memory_order_relaxed); return 0; }
    if (off == 0x2988330) {
        if (!test) return 0;
        atomic_fetch_add_explicit(&gp_set, 1, memory_order_relaxed);
        uint16_t idx = 0xffff;
        coop_rd(c->x[1], &idx, 2);
        for (int i = 0; i < 16; i++) {
            uint64_t have = atomic_load(&gp_callers[i].lr), lr = c->x[30];
            if (have == lr || (!have && atomic_compare_exchange_strong(&gp_callers[i].lr, &have, lr))) {
                atomic_fetch_add(&gp_callers[i].n, 1), atomic_store(&gp_callers[i].idx, idx);
                break;
            }
        }
        return 0;
    }
    if (off == 0x2329170) {   // the AI node: its switch bytes are its own inputs, not taken here
        if (test) atomic_fetch_add_explicit(&gp_update[0], 1, memory_order_relaxed);
        uint64_t node = c->x[0], a = node ? coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(node + 8) + 8) + 0x1f8) : 0;
        int f = a ? ground_slot(node, a, node + 0x20, 0) : -1;
        if (f >= 0) ground_take_host(f, node + 0x20), bb_force = 0;
        return 0;
    }
    if (off == 0x1cf0260) {   // the logic node: run here, its two blackboard reads watched (and answered in a guest)
        static __thread int inside;
        if (inside) return 0;
        if (test) atomic_fetch_add_explicit(&gp_update[1], 1, memory_order_relaxed);
        uint64_t node = c->x[0], a = node ? coop_rd_ptr(node + 8) : 0;
        int f = a ? ground_slot(node, a, node + 0x28, 1) : -1;
        if (f < 0) return 0;
        bb_force = 0, bb_reads = 0;
        ground_take_host(f, node + 0x28);
        if (!bb_force && ground_host_me() && ground_spin()) bb_force = 1, bb_want[0] = 1, bb_want[1] = 0;
        bb_slot = f;
        inside = 1;
        c->pc = MOD_MAIN_BASE + off;
        rt_dispatch(c);
        inside = 0;
        bb_slot = -1, bb_force = 0;
        return 1;
    }
    if (off == 0x1b13c9c) {   // the blackboard's byte read: only the first two inside a logic node's update
        static __thread int inside;
        if (inside || bb_slot < 0 || bb_reads >= 2) return 0;
        int k = bb_reads++, f = bb_slot;
        inside = 1;
        c->pc = MOD_MAIN_BASE + off;
        rt_dispatch(c);
        inside = 0;
        // (the byte the node gets, after the answer: kept as the blackboard's own, the host sent 0 0 while
        // TOTK_COOP_TEST_GROUND_SPIN turned it, and the guest's speed fell to 0 and set no turn; pair test 2026-11-07)
        if (bb_force) c->x[0] = (c->x[0] & ~1ull) | bb_want[k];
        uint8_t v = (uint8_t)(c->x[0] & 1);
        if (k == 0) atomic_store_explicit(&gnodes[f].on, v, memory_order_relaxed);
        else atomic_store_explicit(&gnodes[f].inv, v, memory_order_relaxed);
        return 1;
    }
    return 0;
}
typedef struct { float me[3]; int n; char line[1400]; int len; } GroundNear;
static void ground_near_one(uint64_t a, const char *nm, uint32_t key, void *arg) {
    GroundNear *g = arg;
    (void)key;
    if (!strstr(nm, "GroundControl")) return;
    float p[3];
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    float d = sqrtf((p[0] - g->me[0]) * (p[0] - g->me[0]) + (p[1] - g->me[1]) * (p[1] - g->me[1]) + (p[2] - g->me[2]) * (p[2] - g->me[2]));
    if (d > 80 || g->n >= 12 || g->len > (int)sizeof g->line - 160) return;
    int32_t st = 0;
    coop_rd(a + COOP_ACTOR_STATE, &st, 4);
    uint64_t t = coop_rd_ptr(a + 0x228), ph = t ? coop_rd_ptr(t + 0x50) : 0, ctl = ph ? coop_rd_ptr(ph + 0x20) : 0;
    uint64_t gc = ctl ? coop_rd_ptr(ctl + 0x140) : 0;
    uint16_t idx = 0xffff;
    if (gc) coop_rd(gc + 0xc, &idx, 2);
    g->len += snprintf(g->line + g->len, sizeof g->line - g->len, " %s at %.1f m (%.1f %.1f %.1f) state %d%s index %d;", nm, d, p[0], p[1], p[2], st,
                       coop_world_live_now(a) ? " live" : " at rest", idx == 0xffff ? -1 : idx);
    g->n++;
}
// Test (TOTK_COOP_TEST_GROUND), each second: the GroundControl actors within 80 m of this Link (every actor, at rest
// too), and the calls since the last line: node updates and enters (AI, logic), helper runs, turns set with their
// callers' return addresses and indices.
static void ground_probe_log(uint64_t me) {
    GroundNear g = {.n = 0, .len = 0};
    if (!coop_rd(me + COOP_ACTOR_POS, g.me, 12)) return;
    coop_actors_all(ground_near_one, &g);
    rt_log("coop: test: ground: this Link at %.1f %.1f %.1f; GroundControl actors within 80 m: %d;%s", g.me[0], g.me[1], g.me[2], g.n, g.line);
    char cl[600];
    int n = 0;
    cl[0] = 0;
    for (int i = 0; i < 16 && n < (int)sizeof cl - 60; i++) {
        uint64_t lr = atomic_load(&gp_callers[i].lr);
        if (!lr) break;
        n += snprintf(cl + n, sizeof cl - n, " main+%#llx x%u (index %u);", (unsigned long long)(lr - MOD_MAIN_BASE), atomic_exchange(&gp_callers[i].n, 0),
                      atomic_load(&gp_callers[i].idx));
    }
    rt_log("coop: test: ground: in the last second: logic node update %u, enter %u; AI node update %u, enter %u; turn helper %u; turn set %u;%s",
           atomic_exchange(&gp_update[1], 0), atomic_exchange(&gp_enter[1], 0), atomic_exchange(&gp_update[0], 0), atomic_exchange(&gp_enter[0], 0),
           atomic_exchange(&gp_helper, 0), atomic_exchange(&gp_set, 0), cl);
}
static void wave_tick(int64_t now_us, uint64_t now);   // (below)
void ground_tick(Cpu *c, uint64_t me) {
    if (coop_net_on()) wave_tick(frame_step_world_us(), plat_now_ns());
    if (!coop_net_on()) return;
    static int64_t test_at = -2;
    static float test_p[3] = {2394.5f, 271.0f, 520.8f};
    int test = ground_test_on();
    if (test_at == -2) {
        const char *v = cfg_get("TOTK_COOP_TEST_GROUND");
        test_at = v ? (int64_t)(atof(v) * 1e6) : -1;
        const char *xyz = v ? strchr(v, ',') : NULL;
        if (xyz) sscanf(xyz + 1, "%f,%f,%f", &test_p[0], &test_p[1], &test_p[2]);
    }
    int64_t now_us = frame_step_world_us();
    if (test_at >= 0 && now_us >= test_at) {   // put there once, as TOTK_COOP_TEST_TRAVEL does (coop_notices.c)
        test_at = -1;
        float m[12] = {1, 0, 0, test_p[0], 0, 1, 0, test_p[1], 0, 0, 1, test_p[2]};
        coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, me, (uint64_t)(uintptr_t)m, 0, 0);
        rt_log("coop: test: ground: this Link put at %.1f %.1f %.1f", test_p[0], test_p[1], test_p[2]);
    }
    static uint64_t last_send, last_test;
    uint64_t now = plat_now_ns();
    int log = test && now - last_test > 1000000000ull;
    if (log) last_test = now, ground_probe_log(me);
    GroundPacket p = {.kind = GROUND_KIND};
    for (int i = 0; i < GROUND_N; i++) {
        uint64_t node = atomic_load_explicit(&gnodes[i].node, memory_order_acquire), a = atomic_load(&gnodes[i].actor);
        uint64_t helper = atomic_load(&gnodes[i].helper);
        if (!node || !a || !helper) continue;
        if (now_us - atomic_load(&gnodes[i].seen_us) > 2000000) {   // not updated for 2 s: gone (or asleep)
            atomic_store(&gnodes[i].key, 0), atomic_store_explicit(&gnodes[i].node, 0, memory_order_release);
            continue;
        }
        char nm[64];
        coop_actor_name(a, nm, sizeof nm);
        uint32_t key = atomic_load(&gnodes[i].key);
        int logic = atomic_load(&gnodes[i].logic);
        if (!key) {   // keyed once, by where it was first seen (a placed one by its placement: actor_key)
            if (!coop_rd(a + COOP_ACTOR_POS, gnodes[i].home, 12)) continue;
            key = coop_world_actor_key(a, nm, gnodes[i].home);
            atomic_store_explicit(&gnodes[i].key, key, memory_order_release);
            rt_log("coop: ground: %s %08x at %.1f %.1f %.1f is turned by its %s node here", nm, key, gnodes[i].home[0], gnodes[i].home[1],
                   gnodes[i].home[2], logic ? "logic" : "AI");
        }
        GroundState s = {.key = key, .on = atomic_load(&gnodes[i].on), .inv = atomic_load(&gnodes[i].inv)};
        float top = 0;
        coop_rd(helper + GH_ANGLE, &s.angle, 4), coop_rd(helper + GH_SPEED, &s.speed, 4), coop_rd(helper + GH_TOP, &top, 4);
        if (log) {
            GroundState h;
            int have = ground_host(key, &h);
            rt_log("coop: test: ground %s %08x (%s node) angle %.3f speed %.3f (top %.3f) switch %d %d%s; host's %s %.3f speed %.3f switch %d %d", nm, key,
                   logic ? "logic" : "AI", s.angle, s.speed, top, s.on, s.inv, ground_host_me() ? " (host)" : "", have ? "now" : "none",
                   have ? h.angle : 0.0f, have ? h.speed : 0.0f, have ? h.on : 0, have ? h.inv : 0);
        }
        if (ground_host_me() && p.n < GR_MAX) p.g[p.n++] = s;
    }
    if (ground_host_me() && p.n && now - last_send > 100000000ull) {
        last_send = now;
        coop_net_hit_send(&p, (int)(offsetof(GroundPacket, g) + p.n * sizeof p.g[0]));
    }
}
// The swaying ground's tick (from ground_tick): each node keyed once, as a turning one is; the host's phases sent.
static void wave_tick(int64_t now_us, uint64_t now) {
    static uint64_t last_send, last_said;
    WavePacket p = {.kind = WAVE_KIND};
    for (int i = 0; i < WAVE_N; i++) {
        uint64_t node = atomic_load_explicit(&wnodes[i].node, memory_order_acquire), a = atomic_load(&wnodes[i].actor), helper = atomic_load(&wnodes[i].helper);
        if (!node || !a || !helper) continue;
        if (now_us - atomic_load(&wnodes[i].seen_us) > 2000000) {
            atomic_store(&wnodes[i].key, 0), atomic_store_explicit(&wnodes[i].node, 0, memory_order_release);
            continue;
        }
        {   // (the same actor still, and alive: a node seen up to 2 s ago may stand on a gone actor's memory. Its state and
            // generation, not coop_world_live_now: a ground control's actor may run no calc of its own, its logic node
            // turning the ground, and would read as not live while it sways)
            uint32_t g = 0;
            int32_t st = 0;
            if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || !coop_rd(a + 0x10, &g, 4) || g != atomic_load(&wnodes[i].gen)) {
                atomic_fetch_add(&n_wave_stale, 1);
                continue;
            }
        }
        if (atomic_load(&wnodes[i].unplaced)) continue;
        uint32_t key = atomic_load(&wnodes[i].key);
        if (!key) {
            char nm[64];
            float home[3];
            coop_actor_name(a, nm, sizeof nm);
            if (!coop_rd(a + COOP_ACTOR_POS, home, 12)) continue;
            // (by its placement alone: a key from where it is would differ between games for a swaying one)
            int coop_actor_placed(uint64_t a);   // coop_world.c
            if (!coop_actor_placed(a)) {
                atomic_store(&wnodes[i].unplaced, 1);
                uint32_t n = atomic_fetch_add(&n_wave_unplaced, 1) + 1;
                rt_log("coop: wave: %s at %.1f %.1f %.1f has no placement: not stated or taken (%u such)", nm, home[0], home[1], home[2], n);
                continue;
            }
            key = coop_world_actor_key(a, nm, home);
            atomic_store_explicit(&wnodes[i].key, key, memory_order_release);
            rt_log("coop: wave: %s %08x at %.1f %.1f %.1f is swayed by its %s node here", nm, key, home[0], home[1], home[2], atomic_load(&wnodes[i].logic) ? "logic" : "AI");
        }
        if (ground_host_me() && p.n < WV_MAX) {
            WaveState *s = &p.w[p.n];
            s->key = key;
            int ok = 1;
            for (int k = 0; k < 6; k++) ok &= coop_rd(helper + 0x38 + 4 * (uint64_t)k, &s->ph[k], 4) && isfinite(s->ph[k]);
            uint32_t fb = atomic_load(&wnodes[i].factor);
            memcpy(&s->factor, &fb, 4);
            ok &= isfinite(s->factor);
            if (ok) p.n++;
        }
    }
    rail_tick(now_us, &p), tap_tick(now_us, &p);
    if (ground_host_me() && p.n && now - last_send > 100000000ull) {
        last_send = now;
        coop_net_hit_send(&p, (int)(offsetof(WavePacket, w) + p.n * sizeof p.w[0]));
        atomic_fetch_add(&n_wave_sent, 1);
    }
    if ((atomic_load(&n_wave_sent) || atomic_load(&n_wave_adopt)) && now - last_said > 30000000000ull) {
        last_said = now;
        rt_log("coop: wave: %u statements sent as the host; %u nodes took the host's phases, %u put right since; %u without a placement, %u reads of a node no longer live skipped",
               atomic_load(&n_wave_sent), atomic_load(&n_wave_adopt), atomic_load(&n_wave_fix), atomic_load(&n_wave_unplaced), atomic_load(&n_wave_stale));
    }
}
void wave_take(const WavePacket *p, int n, int from) {
    if (n != (int)(offsetof(WavePacket, w) + p->n * sizeof p->w[0]) || p->n > WV_MAX) return;
    {   // (only from the host of this game's map, as ground_take)
        int me = coop_net_id();
        if (from < 1 || from > COOP_MAX_PLAYERS || from == me || from != ground_map_host()) return;
    }
    uint64_t now = plat_now_ns();
    for (uint32_t k = 0; k < p->n; k++) {
        int bad = 0;
        for (int j = 0; j < 6; j++) bad |= !isfinite(p->w[k].ph[j]) || p->w[k].ph[j] < -0.01f || p->w[k].ph[j] > 6.3f;   // (written into the game's wave helper)
        bad |= !isfinite(p->w[k].factor) || fabsf(p->w[k].factor) > 100.0f;
        if (bad) continue;
        int f = -1;
        for (int i = 0; i < WV_MAX && f < 0; i++) if (atomic_load(&wave_in[i].key) == p->w[k].key) f = i;
        for (int i = 0; i < WV_MAX && f < 0; i++) if (now - atomic_load(&wave_in[i].ns) > 2000000000ull) f = i;
        if (f < 0) continue;
        atomic_store(&wave_in[f].ns, 0);
        wave_in[f].s = p->w[k];
        atomic_store(&wave_in[f].key, p->w[k].key);
        atomic_store_explicit(&wave_in[f].ns, now, memory_order_release);
    }
}
void ground_take(const GroundPacket *p, int n, int from) {
    if (n != (int)(offsetof(GroundPacket, g) + p->n * sizeof p->g[0]) || p->n > GR_MAX) return;
    {   // Only from the host of this game's map, the lowest player id in it (ground_map_host; before 2026-11-25 the
        // world's host). Any player's packets were taken before the code review of 2026-11-17.
        int me = coop_net_id();
        if (from < 1 || from > COOP_MAX_PLAYERS || from == me) return;
        if (from != ground_map_host()) return;
    }
    uint64_t now = plat_now_ns();
    for (uint32_t k = 0; k < p->n; k++) {
        if (!isfinite(p->g[k].angle) || !isfinite(p->g[k].speed) || fabsf(p->g[k].speed) > 100.0f) continue;   // (written into the game's turn helper)
        int f = -1;
        for (int i = 0; i < GR_MAX && f < 0; i++) if (atomic_load(&ground_in[i].key) == p->g[k].key) f = i;
        for (int i = 0; i < GR_MAX && f < 0; i++) if (now - atomic_load(&ground_in[i].ns) > 2000000000ull) f = i;
        if (f < 0) continue;
        atomic_store(&ground_in[f].ns, 0);   // (a reader skips it, or sees the change and drops what it read)
        ground_in[f].s = p->g[k];
        atomic_store(&ground_in[f].key, p->g[k].key);
        atomic_store_explicit(&ground_in[f].ns, now, memory_order_release);
    }
}
