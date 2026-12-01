// Co-op: a shrine's hit switch flipped in one game flips in the others in that shrine (docs/coop/puzzles-and-shrines.md
// "H, hit switches"; docs/coop/facts/engine.md "An AI's own blackboard").
//
// What the game does [read, 2026-11-25: the switch packs' AI, Ghidra]:
// - A hit switch (SwitchHit, SwitchHitOnce, DgnObj_SwitchHitGravity) keeps its state in its root AI's own blackboard
//   bool "Active" (the AINB's global bool #0, flagged as the AI's own, not an actor-blackboard key). A hit
//   (QuerySensorHitIsHitTgExtention with a damage type, or QueryPhysicsIsAnyHitEntity over ImpulseThreshold) runs an
//   ExecuteBlackboardSetBool that writes it; SwitchControl and SwitchControlState read it and set the logic plugs the
//   shrine's doors read. Those plugs are rewritten by the switch's own AI every update, so the bool is the place to
//   share: written there, the switch's own AI shows it.
// - ExecuteBlackboardSetBool's execute (main+0x625fc8, x0 the node): its blackboard kind *[node+0x50] (0 the graph's
//   own, 1 the actor's [[actor+0x228]]+0x10, ...), its key name **[node+0x40], its value *[node+0x60]; for kind 0 the
//   graph instance is [node+8] and its blackboard [[node+8]+0x20], whose vtable +0x298 finds a name's index (x1 a
//   pointer to the char * name) and +0x78 sets a bool (index, value). The node's actor is [[[node+8]+8]+0x1f8].
// - Plates and ball switches decide by physics (a weight or a ball on them): left to the object mirror, which moves the
//   other game's own ball; candlesticks have no AI (their fire is the element sync's); the wind switch turns by its
//   windmill's physics.
// So: the game whose switch's own AI wrote "Active" sends it (placement hash, value) in "SWCH" packets on the HIT channel,
// three times; a game whose Link stands in the sender's map (a shrine or a temple stage, by this game's own view of the
// sender: its NetState) sets the same bool on its own switch through the blackboard's setter. A value written so is
// not sent back: the setter is not the node, and the switch's own later writes of the same value are not news.
#include <math.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_game.h"
#include "coop_net.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"

#define SW_N 32
#define SW_KIND 0x48435753u   // "SWCH"
#define SET_BOOL_VT 0x78      // the AI blackboard's bool setter (index, value)
#define FIND_VT 0x298         // its index of a name (a pointer to the char * name)
static const char *const ACTIVE = "Active";

// The table: a slot stays where it is for as long as its switch lives (a gone switch's slot is freed, actor 0, and a later
// switch takes it), so an index an AI thread holds never moves to another entry. The AI threads' writes (bb, last) are
// made under tl after checking the slot still holds their actor, and phase 0 frees and claims slots under tl, so a write
// never lands on a slot that changed hands between its find and its write. hash, gen and ix are phase 0's alone.
static struct {
    _Atomic uint64_t actor, bb;   // (actor 0: a free slot)
    uint64_t hash;
    uint32_t gen;
    uint8_t flipped;              // it was turned since it loaded, here or on another's word (phase 0 and the set hook's thread)
    uint8_t tap;                  // a floating water tap (sw_tap): has no "Active" here
    int32_t ix;                   // the index of "Active" in bb, -1 not looked up yet
    _Atomic int8_t last;          // the value last written here or seen written, -1 none yet (the set hook's thread and phase 0)
} sw[SW_N];
static _Atomic int sw_n;          // (the slots up to the last one in use: free ones among them have actor 0)
static PlatMutex tl = PLAT_MUTEX_INIT;
static _Atomic uint32_t n_sent, n_taken, n_same, n_notmap, n_nobb, n_dropped, n_moved, n_nowrite;

static int sw_tap(const char *nm) { return strstr(nm, "FloatingWaterTap") != NULL; }   // (no switch: its node's tick is coop_ground.c's, "A floating water tap")
static int sw_kind(const char *nm) { return strstr(nm, "SwitchHit") != NULL || sw_tap(nm); }
static int sw_find(uint64_t actor) {
    if (!actor) return -1;   // (0 marks a free slot)
    int n = atomic_load(&sw_n);
    for (int i = 0; i < n && i < SW_N; i++) if (atomic_load_explicit(&sw[i].actor, memory_order_relaxed) == actor) return i;
    return -1;
}

// ---- the switches here, by placement hash (every 30 frames) ----
uint64_t en_hash_of(uint64_t actor);   // coop_enemy.c: an actor's placement hash
static void scan_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    (void)key, (void)arg;
    if (!sw_kind(nm) || sw_find(a) >= 0) return;
    uint64_t h = en_hash_of(a);
    if (!h) return;
    uint32_t g = 0;
    coop_rd(a + 0x10, &g, 4);
    plat_mutex_lock(&tl);
    int n = atomic_load(&sw_n), i = 0;
    while (i < n && atomic_load(&sw[i].actor)) i++;   // (a free slot first, else a new one)
    if (i < SW_N) {
        sw[i].hash = h, sw[i].gen = g, sw[i].ix = -1, sw[i].tap = (uint8_t)sw_tap(nm), sw[i].flipped = 0;
        atomic_store(&sw[i].last, -1), atomic_store(&sw[i].bb, 0);
        atomic_store(&sw[i].actor, a);
        if (i == n) atomic_store(&sw_n, n + 1);
    }
    plat_mutex_unlock(&tl);
}
static void sw_prune(void) {   // (gone or reused actors free their slot: nothing moves; free slots at the end leave the count)
    int n = atomic_load(&sw_n);
    for (int i = 0; i < n; i++) {
        uint64_t a = atomic_load(&sw[i].actor);
        uint32_t g = 0;
        int32_t st = 0;
        if (!a || (coop_rd(a + 0x10, &g, 4) && g == sw[i].gen && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st >= 1 && st <= 6)) continue;
        plat_mutex_lock(&tl);
        atomic_store(&sw[i].actor, 0), atomic_store(&sw[i].bb, 0), atomic_store(&sw[i].last, -1);
        sw[i].hash = 0, sw[i].ix = -1;
        plat_mutex_unlock(&tl);
    }
    // (with none left, coop_switch_node, called for every AI node, returns at its first test again)
    plat_mutex_lock(&tl);
    for (n = atomic_load(&sw_n); n > 0 && !atomic_load(&sw[n - 1].actor); n--) ;
    atomic_store(&sw_n, n);
    plat_mutex_unlock(&tl);
}

// ---- the node tick's entry (coop_enemy_hooks.c, every AI node): a switch's own blackboard, from its root's nodes ----
void coop_switch_node(uint64_t node) {
    if (!atomic_load_explicit(&sw_n, memory_order_relaxed) || node < 0x10000) return;
    uint64_t inst = coop_rd_ptr(node + 8), ctl = inst ? coop_rd_ptr(inst + 8) : 0, a = ctl ? coop_rd_ptr(ctl + 0x1f8) : 0;
    int i = a ? sw_find(a) : -1;
    if (i >= 0 && sw[i].tap) { void coop_ground_tap(uint64_t node, uint64_t actor); coop_ground_tap(node, a); return; }
    if (i < 0 || atomic_load_explicit(&sw[i].bb, memory_order_relaxed)) return;
    uint64_t bb = coop_rd_ptr(inst + 0x20);
    if (!bb) return;
    plat_mutex_lock(&tl);   // (bit 0: seen, not yet checked to hold "Active": phase 0 checks it, a guest call)
    if (atomic_load(&sw[i].actor) != a) atomic_fetch_add(&n_moved, 1);
    else if (!atomic_load(&sw[i].bb)) atomic_store(&sw[i].bb, bb | 1);
    plat_mutex_unlock(&tl);
}

// ---- the sender: ExecuteBlackboardSetBool's entry (coop_enemy_hooks.c, main+0x625fc8) ----
static struct { uint64_t hash; uint8_t v, left; uint64_t next_ns; } out[16];
static PlatMutex lk = PLAT_MUTEX_INIT;
int coop_switch_set_hook(Cpu *c) {   // 0: the node runs as ever
    uint64_t node = c->x[0];
    if (!atomic_load_explicit(&sw_n, memory_order_relaxed) || node < 0x10000) return 0;
    int32_t kind = -1;
    uint64_t kp = coop_rd_ptr(node + 0x50), np = coop_rd_ptr(node + 0x40), vp = coop_rd_ptr(node + 0x60);
    if (!kp || !coop_rd(kp, &kind, 4) || kind != 0 || !np || !vp) return 0;
    uint64_t name = coop_rd_ptr(np);
    char nm[8] = {0};
    if (!name || !coop_rd(name, nm, 7) || strcmp(nm, ACTIVE)) return 0;
    uint64_t inst = coop_rd_ptr(node + 8), ctl = inst ? coop_rd_ptr(inst + 8) : 0, a = ctl ? coop_rd_ptr(ctl + 0x1f8) : 0;
    int i = a ? sw_find(a) : -1;
    if (i < 0) return 0;
    // (the execute writes only when the node's +0x18 bit 1 is set and its class's vtable +0x110 is the base one whose
    // write it inlines, the pointer at main+0x396cb70 [read: Ghidra, main+0x625fc8]; a call with the bit clear writes
    // nothing. Not mirrored, a toggle switch's write (SwitchHit.root node 32: its value is QueryInvertBool of Active,
    // node 40) run again with the bit clear would read the old value as a change and send a false flip back.)
    uint32_t nf = 0;
    uint64_t nvt = coop_rd_ptr(node);
    if (!coop_rd(node + 0x18, &nf, 4) || !(nf & 2) || !nvt || coop_rd_ptr(nvt + 0x110) != coop_rd_ptr(MOD_MAIN_BASE + 0x396cb70)) {
        atomic_fetch_add(&n_nowrite, 1);
        return 0;
    }
    uint8_t v = 0;
    if (!coop_rd(vp, &v, 1)) return 0;
    v = v != 0;
    uint64_t bb = coop_rd_ptr(inst + 0x20);
    plat_mutex_lock(&tl);   // (the slot still this switch's, else nothing is written to it)
    if (atomic_load(&sw[i].actor) != a) { plat_mutex_unlock(&tl); atomic_fetch_add(&n_moved, 1); return 0; }
    if (!atomic_load(&sw[i].bb) && bb) atomic_store(&sw[i].bb, bb | 1);
    int was = atomic_exchange(&sw[i].last, (int8_t)v);
    uint64_t h = sw[i].hash;
    if (was >= 0 && was != v) sw[i].flipped = 1;
    plat_mutex_unlock(&tl);
    if (was < 0 || was == v) return 0;   // (its first write is where it starts: no news; nor the same value again)
    plat_mutex_lock(&lk);
    int f = -1;
    for (int k = 0; k < 16 && f < 0; k++) if (out[k].hash == h || !out[k].left) f = k;
    if (f >= 0) out[f].hash = h, out[f].v = v, out[f].left = 3, out[f].next_ns = 0;
    plat_mutex_unlock(&lk);
    char an[48];
    rt_log("coop: switch: %s %016llx turned %s here: told to the players in this map", coop_actor_name(a, an, sizeof an), (unsigned long long)h, v ? "on" : "off");
    return 0;
}

// ---- packets ----
typedef struct { uint32_t kind; uint16_t map, n; struct { uint64_t hash; uint8_t v, pad[7]; } e[8]; } SwPacket;
static struct { uint64_t hash; uint8_t v; int from; uint64_t ns; } in[16];
static int in_n;
int coop_switch_take(const void *data, int n, int from) {   // (the packet loop) 1 when it was a switch packet
    const SwPacket *p = data;
    if (n < (int)offsetof(SwPacket, e) || p->kind != SW_KIND) return 0;
    if (p->n > 8 || n != (int)offsetof(SwPacket, e) + p->n * (int)sizeof p->e[0] || from < 1 || from > COOP_MAX_PLAYERS || from == coop_net_id()) return 1;
    uint16_t coop_map_here(void);
    NetState st;
    uint64_t age = 0;
    uint16_t here = coop_map_here();
    if (!here || !coop_net_remote(from, &st, &age) || st.map != here) { atomic_fetch_add(&n_notmap, p->n); return 1; }   // (a shrine or stage, and the sender in it as this game sees it)
    plat_mutex_lock(&lk);
    for (int k = 0; k < p->n; k++) {
        if (p->e[k].pad[0] == 1) { void coop_plates_take(uint64_t hash); coop_plates_take(p->e[k].hash); continue; }   // (a floor plate that is down there: coop_plates.c)
        int w = 0;
        while (w < in_n && in[w].hash != p->e[k].hash) w++;
        if (w < in_n) {   // (one of this switch waits: the newer word takes its place, its wait new when it says another thing)
            if (in[w].v != (p->e[k].v != 0)) in[w].v = p->e[k].v != 0, in[w].ns = plat_now_ns();
            in[w].from = from;
            continue;
        }
        if (in_n >= 16) { atomic_fetch_add(&n_dropped, 1); continue; }
        in[in_n].hash = p->e[k].hash, in[in_n].v = p->e[k].v != 0, in[in_n].from = from, in[in_n++].ns = plat_now_ns();
    }
    plat_mutex_unlock(&lk);
    return 1;
}

// The floor plates down here, for the others in this map (coop_plates.c; from the co-op tick)
void coop_switch_plates_send(const uint64_t *hash, int n) {
    uint16_t coop_map_here(void);
    SwPacket p;
    memset(&p, 0, sizeof p);
    p.kind = SW_KIND, p.map = coop_map_here();
    for (int i = 0; i < n && p.n < 8; i++) p.e[p.n].hash = hash[i], p.e[p.n].v = 1, p.e[p.n++].pad[0] = 1;
    if (p.map && p.n) coop_net_hit_send(&p, (int)offsetof(SwPacket, e) + p.n * (int)sizeof p.e[0]);
}

// ---- phase 0 (coop_enemy_copy.c en_copy_phase0): scan, check blackboards, apply, send ----
void coop_switch_phase0(Cpu *c) {
    static uint32_t tick;
    uint64_t now = plat_now_ns();
    if (!(++tick % 30)) {
        sw_prune();
        void coop_actors_all(void (*fn)(uint64_t, const char *, uint32_t, void *), void *arg);   // coop_world.c
        coop_actors_all(scan_fn, NULL);
    }
    int n = atomic_load(&sw_n);
    for (int i = 0; i < n; i++) {   // (a blackboard seen: does it hold "Active"? its index, by the blackboard's own lookup)
        uint64_t bb = atomic_load(&sw[i].bb);
        if (!(bb & 1) || !atomic_load(&sw[i].actor)) continue;
        bb &= ~1ull;
        uint64_t vt = coop_rd_ptr(bb), fn = vt ? coop_rd_ptr(vt + FIND_VT) : 0;
        static const char *name;
        name = ACTIVE;
        int32_t ix = fn ? (int32_t)coop_guest_call(c, fn, bb, (uint64_t)(uintptr_t)&name, 0, 0) : -1;
        if (ix >= 0 && ix < 4096) sw[i].ix = ix, atomic_store(&sw[i].bb, bb);
        else atomic_store(&sw[i].bb, 0);   // (a module's blackboard: the root's comes with a later node)
    }
    plat_mutex_lock(&lk);
    int kept = 0;   // (those whose switch is not here wait at the front, in their order; they hold up no other)
    for (int done = 0; done < in_n; done++) {
        int i = -1;
        for (int k = 0; k < n && i < 0; k++) if (in[done].hash && sw[k].hash == in[done].hash && atomic_load(&sw[k].actor)) i = k;
        uint64_t bb = i >= 0 ? atomic_load(&sw[i].bb) : 0;
        if (i < 0 || sw[i].tap || !bb || (bb & 1) || sw[i].ix < 0) {   // (not here, or its blackboard not known yet: kept 10 s)
            if (now - in[done].ns < 10000000000ull) { in[kept++] = in[done]; continue; }
            atomic_fetch_add(&n_nobb, 1);
            continue;
        }
        if (atomic_load(&sw[i].last) == in[done].v) { atomic_fetch_add(&n_same, 1); continue; }
        uint64_t vt = coop_rd_ptr(bb), fn = vt ? coop_rd_ptr(vt + SET_BOOL_VT) : 0;
        if (!fn) continue;
        coop_guest_call(c, fn, bb, (uint64_t)sw[i].ix, in[done].v, 0);
        sw[i].flipped = 1;
        atomic_store(&sw[i].last, (int8_t)in[done].v);   // (its own later write of this value is no news: no echo)
        uint32_t t = atomic_fetch_add(&n_taken, 1) + 1;
        char an[48];
        rt_log("coop: switch: player %d's %016llx turned %s: this game's %s set so (%u taken)", in[done].from, (unsigned long long)in[done].hash,
               in[done].v ? "on" : "off", coop_actor_name(atomic_load(&sw[i].actor), an, sizeof an), t);
    }
    in_n = kept;
    {   // A player who comes into this shrine later: their switches stand as they were made, and were told of no turn before.
        // What was turned here since is told again as they come (what they hear already so is no news: n_same). The lowest
        // id of those inside tells it.
        static uint16_t there[COOP_MAX_PLAYERS + 1];
        uint16_t coop_map_here(void), here = coop_map_here();
        int low = coop_net_id(), came = 0;
        for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
            NetState st;
            uint64_t age = 0;
            uint16_t m = id != coop_net_id() && coop_net_remote(id, &st, &age) && age < 3000000000ull ? st.map : 0;
            if (here && m == here && there[id] == here && (!low || id < low)) low = id;   // (inside before now)
            if (here && m == here && there[id] != here) came = id;
            there[id] = m;
        }
        if (came && low == coop_net_id())
            for (int i = 0, told = 0; i < n; i++) {
                int8_t v = atomic_load(&sw[i].last);
                if (!atomic_load(&sw[i].actor) || sw[i].tap || !sw[i].flipped || v < 0) continue;
                int f = -1;
                for (int k = 0; k < 16 && f < 0; k++) if (out[k].hash == sw[i].hash || !out[k].left) f = k;
                if (f < 0) break;
                out[f].hash = sw[i].hash, out[f].v = (uint8_t)v, out[f].left = 3, out[f].next_ns = now + 1000000000ull;
                if (!told++) rt_log("coop: switch: player %d came into this map: the switches turned here are told (%016llx is %s, the first)", came, (unsigned long long)sw[i].hash, v ? "on" : "off");
            }
    }
    SwPacket p = {.kind = SW_KIND};
    uint16_t coop_map_here(void);
    p.map = coop_map_here();
    for (int k = 0; k < 16 && p.n < 8; k++) {
        if (!out[k].left || now < out[k].next_ns) continue;
        p.e[p.n].hash = out[k].hash, p.e[p.n++].v = out[k].v;
        out[k].left--, out[k].next_ns = now + (out[k].left == 2 ? 500000000ull : 1500000000ull);
    }
    plat_mutex_unlock(&lk);
    if (p.n && p.map) coop_net_hit_send(&p, (int)offsetof(SwPacket, e) + p.n * (int)sizeof p.e[0]), atomic_fetch_add(&n_sent, p.n);
    static uint64_t said;
    if ((atomic_load(&n_sent) || atomic_load(&n_taken) || atomic_load(&n_notmap)) && now - said > 30000000000ull) {
        said = now;
        int live = 0;
        for (int i = 0; i < n; i++) live += atomic_load(&sw[i].actor) != 0;
        rt_log("coop: switch: %d hit switches here; sent %u, taken %u, already so %u; not taken: sender not in this map %u, switch or its blackboard not here within 10 s %u, queue full %u; AI-thread writes dropped as their slot changed hands %u; a switch's set-bool calls that write nothing (the node's gate) %u",
               live, atomic_load(&n_sent), atomic_load(&n_taken), atomic_load(&n_same), atomic_load(&n_notmap), atomic_load(&n_nobb), atomic_load(&n_dropped),
               atomic_load(&n_moved), atomic_load(&n_nowrite));
    }
}
