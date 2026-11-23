// Co-op: what an enemy drives (PLAN.md "What an enemy carries or drives").
//
// A Yiga rider sits at the ControlStick of a built vehicle: its Rider component ([comps+0x410]) holds the ridable
// (rider+0x28 a reference, its actor at +0x40, valid while rider+0x38 is 1 and the ids at rider+0x30 and ref+0x48 agree,
// as coop_mount.c mount_of_rider reads it), and the vehicle is the parts glued to that ridable (ctn_part_edges, the
// game's glue edges). To the object sync those parts are loose placed objects, each sent by whichever game moved it
// last (coop_players.c props): in the tester's play of 2026-11-22 game 1 sent the fans and the wing while game 2 ran the
// rider after a hand-over, and each game showed another vehicle.
//
// The rule: what an enemy drives is its enemy's. Both games put the vehicle's parts in the enemy-held set
// (coop_enemy_copy.c en_held_add), so the object sync neither sends them nor takes reports for them. The enemy's owner
// states each part's place and turn in the enemy's frame, latest-only (ENM_CARRY) every other frame; the other game
// puts its own part of the same world key there each tick, from its copy of the enemy, so the vehicle stays under the
// rider through every hand-over (the new owner states, the old one follows). Each game finds the build from its own
// rider (owner or copy) and holds its parts as soon as the rider has it, so neither ever sends one; the message only
// places them. Moving one glued part does not break its glue by force (an Autobuild or Ultrahand bond is made with
// IsBreakable 0: research zonai/physics/README.md); a bond goes when a part is destroyed or removed. Off by default: TOTK_COOP_EN_CARRY=1.
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_ent.h"
#include "coop_sess.h"
#include "coop_world_int.h"
#include "host.h"
#include "layout.h"

uint32_t coop_actor_world_key(uint64_t a);   // coop_world.c

#define CARRY_KEY 0x6361727200000000ull   // "carr": this message's latest-only key, beside the enemy's state key
#define CARRY_N 21                         // parts of one build (a CmbAct holds 21)
#define CARRY_SLOTS 16

typedef struct { uint32_t okey; float p[3], r[9]; } CPart;   // its world key; place and turn in the enemy's frame
typedef struct { uint64_t key; Enid id; int64_t ns; uint8_t n, pad[3]; CPart part[CARRY_N]; } MCarry;

int carry_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_CARRY"); on = e && *e == '1'; }
    return on;
}
static uint64_t ridden_by(uint64_t enemy) {   // the actor the enemy's Rider rides, 0 none (coop_mount.c mount_of_rider)
    uint64_t k = en_comps(enemy), rider = k ? coop_rd_ptr(k + 0x410) : 0;
    int32_t on = 0;
    uint32_t id = 0, rid = 0;
    if (!rider || !coop_rd(rider + 0x38, &on, 4) || on != 1) return 0;
    uint64_t ref = coop_rd_ptr(rider + 0x28), a = ref ? coop_rd_ptr(ref + 0x40) : 0;
    if (!a || !coop_rd(rider + 0x30, &id, 4) || id == ~0u || !coop_rd(ref + 0x48, &rid, 4) || rid != id) return 0;
    return a;
}
static int island_of(Cpu *c, uint64_t first, uint64_t out[CARRY_N]) {   // the ridable, then the parts glued to it
    int n = 0;
    out[n++] = first;
    for (int i = 0; i < n; i++) {
        CtnEdge e[32];
        int ne = ctn_part_edges(c, out[i], e, 32);
        for (int k = 0; k < ne && n < CARRY_N; k++) {
            int dup = 0;
            for (int j = 0; j < n; j++) dup |= out[j] == e[k].other;
            if (!dup && e[k].other) out[n++] = e[k].other;
        }
    }
    return n;
}
static int pose_of(uint64_t a, float p[3], float r[9]) { return coop_rd(a + COOP_ACTOR_POS, p, 12) && coop_rd(a + COOP_ACTOR_ROT, r, 36); }
static void to_local(const float P[3], const float R[9], const float p[3], const float S[9], float lp[3], float lr[9]) {   // R^T (p - P), R^T S
    float d[3] = {p[0] - P[0], p[1] - P[1], p[2] - P[2]};
    for (int j = 0; j < 3; j++) lp[j] = R[0 * 3 + j] * d[0] + R[1 * 3 + j] * d[1] + R[2 * 3 + j] * d[2];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) lr[i * 3 + j] = R[0 * 3 + i] * S[0 * 3 + j] + R[1 * 3 + i] * S[1 * 3 + j] + R[2 * 3 + i] * S[2 * 3 + j];
}
static void from_local(const float P[3], const float R[9], const float lp[3], const float lr[9], float p[3], float S[9]) {   // P + R lp, R lr
    for (int i = 0; i < 3; i++) p[i] = P[i] + R[i * 3] * lp[0] + R[i * 3 + 1] * lp[1] + R[i * 3 + 2] * lp[2];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) S[i * 3 + j] = R[i * 3] * lr[j] + R[i * 3 + 1] * lr[3 + j] + R[i * 3 + 2] * lr[6 + j];
}
void en_held_add(uint64_t actor, uint64_t holder);   // coop_enemy_copy.c
uint64_t en_state_key(Enid id);                     // coop_enemy_copy.c

// Per enemy (cell): its parts here, in the order its owner states them, and its owner's latest message (copies).
static struct { int cell; uint32_t gen; int n; uint64_t part[CARRY_N]; uint32_t at; MCarry m; int have_m; uint32_t scan_at; int nl; uint64_t local[CARRY_N]; uint32_t local_at; } cs[CARRY_SLOTS];   // local: (copies) the build its own rider holds here
static int slot_of(int cell, int make) {
    uint32_t gen = atomic_load(&en_map[cell].gen), fr = coop_sess_frame_no();
    int free = -1;
    for (int i = 0; i < CARRY_SLOTS; i++) {
        if (cs[i].gen && cs[i].cell == cell && cs[i].gen == gen) return i;
        if (free < 0 && (!cs[i].gen || fr - cs[i].at > 600)) free = i;
    }
    if (!make || free < 0) return -1;
    memset(&cs[free], 0, sizeof cs[free]);
    cs[free].cell = cell, cs[free].gen = gen ? gen : 1, cs[free].at = fr;
    return free;
}
static _Atomic uint64_t n_sent, n_taken, n_put, n_bad;

// The owner, at phase 0 for each enemy it runs: what it drives, stated every other frame.
void en_carry_owner(Cpu *c, Enid id, uint64_t enemy, int cell) {
    if (!carry_on() || cell < 0 || cell >= EN_MAP_N) return;
    uint64_t v = ridden_by(enemy);
    int s = v ? slot_of(cell, 1) : slot_of(cell, 0);
    if (s < 0) return;
    uint32_t fr = coop_sess_frame_no();
    if (!v) { cs[s].n = 0; return; }
    if (!cs[s].n || cs[s].part[0] != v || fr - cs[s].scan_at >= 30) {   // (the build read again twice a second)
        cs[s].n = island_of(c, v, cs[s].part), cs[s].scan_at = fr;
        static int said;
        if (said++ < 20) rt_log("coop: en: carry: an enemy run here (%llx) drives a build of %d parts here", (unsigned long long)enemy, cs[s].n);
    }
    cs[s].at = fr;
    for (int i = 0; i < cs[s].n; i++) en_held_add(cs[s].part[i], enemy);
    if (fr & 1) return;
    float P[3], R[9];
    if (!pose_of(enemy, P, R)) return;
    MCarry m;
    memset(&m, 0, offsetof(MCarry, part));
    int k = 0;
    for (int i = 0; i < cs[s].n; i++) {
        float p[3], S[9];
        if (!pose_of(cs[s].part[i], p, S)) continue;
        CPart *o = &m.part[k++];
        o->okey = coop_actor_world_key(cs[s].part[i]);
        to_local(P, R, p, S, o->p, o->r);
    }
    m.key = en_state_key(id) ^ CARRY_KEY, m.id = id, m.ns = (int64_t)coop_sess_frame_ns(), m.n = (uint8_t)k;
    if (k && coop_ctr_send(0, ENM_CARRY, 0, &m, (int)(offsetof(MCarry, part) + k * sizeof(CPart)))) atomic_fetch_add(&n_sent, 1);
}
// The copy, at phase 0 (coop_enemy_copy.c pass 2): the build its own Rider holds here, held at once (before any
// message names it, so this game never sends one of its parts), and its owner's newest message.
void en_carry_copy(Cpu *c, int cell, Enid id, int owner_peer, uint64_t enemy) {
    if (!carry_on() || cell < 0 || cell >= EN_MAP_N) return;
    uint64_t v = ridden_by(enemy);
    if (v) {
        int sl = slot_of(cell, 1);
        uint32_t fr = coop_sess_frame_no();
        if (sl >= 0) {
            if (!cs[sl].nl || cs[sl].local[0] != v || fr - cs[sl].local_at >= 30) cs[sl].nl = island_of(c, v, cs[sl].local), cs[sl].local_at = fr;
            for (int i = 0; i < cs[sl].nl; i++) en_held_add(cs[sl].local[i], enemy);
            cs[sl].at = fr;
        }
    }
    MCarry m;
    uint64_t age = 0;
    int len = coop_ctr_latest(owner_peer, ENM_CARRY, en_state_key(id) ^ CARRY_KEY, &m, sizeof m, &age);
    if (len < (int)offsetof(MCarry, part) || age > 1000000000ull) return;
    if (!enid_eq(m.id, id) || m.n > CARRY_N || len != (int)(offsetof(MCarry, part) + m.n * sizeof(CPart))) { atomic_fetch_add(&n_bad, 1); return; }
    int s = slot_of(cell, 1);
    if (s < 0) return;
    if (!cs[s].have_m || m.ns > cs[s].m.ns) cs[s].m = m, cs[s].have_m = 1, atomic_fetch_add(&n_taken, 1);
    cs[s].at = coop_sess_frame_no();
}
typedef struct { const MCarry *m; uint64_t *part; float at[3]; } KeyScan;
static void key_scan_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    KeyScan *ks = arg;
    float p[3];
    (void)nm;
    for (int i = 0; i < ks->m->n; i++)
        if (!ks->part[i] && ks->m->part[i].okey == key && coop_rd(a + COOP_ACTOR_POS, p, 12)) {
            float dx = p[0] - ks->at[0], dy = p[1] - ks->at[1], dz = p[2] - ks->at[2];
            if (dx * dx + dy * dy + dz * dz < 80.f * 80.f) ks->part[i] = a;   // (this game's part of that key near its copy)
        }
}
void coop_props_carry_put(Cpu *c, uint64_t a, const float pos[3], const float rot[9]);   // coop_players.c
// The copy's game, each tick of the object sync (coop_players.c, after its reports): each part where its owner's is,
// in its copy of the enemy's frame.
void coop_enemy_carry_tick(Cpu *c) {
    if (!carry_on()) return;
    uint32_t fr = coop_sess_frame_no();
    for (int s = 0; s < CARRY_SLOTS; s++) {
        if (!cs[s].gen || !cs[s].have_m || fr - cs[s].at > 30) continue;
        EnCell *em = &en_map[cs[s].cell];
        uint64_t enemy = atomic_load(&em->actor);
        if (enemy <= 1 || atomic_load(&em->state) != EM_COPY || atomic_load(&em->gen) != cs[s].gen) continue;
        float P[3], R[9];
        if (!pose_of(enemy, P, R)) continue;
        int miss = 0;
        for (int i = 0; i < cs[s].m.n; i++)   // (first from the build its own rider holds, by world key)
            for (int j = 0; !cs[s].part[i] && j < cs[s].nl; j++)
                if (cs[s].local[j] && coop_actor_world_key(cs[s].local[j]) == cs[s].m.part[i].okey) cs[s].part[i] = cs[s].local[j];
        for (int i = 0; i < cs[s].m.n; i++) miss |= !cs[s].part[i];
        if (miss && fr - cs[s].scan_at >= 60) {   // (its parts found by key, at most once a second)
            KeyScan ks = {&cs[s].m, cs[s].part, {P[0], P[1], P[2]}};
            cs[s].scan_at = fr;
            coop_actors_all(key_scan_fn, &ks);
        }
        cs[s].n = cs[s].m.n;
        for (int i = 0; i < cs[s].m.n; i++) {
            uint64_t a = cs[s].part[i];
            if (!a) continue;
            float p[3], S[9];
            from_local(P, R, cs[s].m.part[i].p, cs[s].m.part[i].r, p, S);
            en_held_add(a, enemy);
            coop_props_carry_put(c, a, p, S);
            atomic_fetch_add(&n_put, 1);
        }
    }
    static uint32_t said;
    if (fr - said >= 600) {
        said = fr | 1;
        if (atomic_load(&n_sent) || atomic_load(&n_taken))
            rt_log("coop: en: carry: %llu messages sent, %llu taken, %llu refused, %llu part puts", (unsigned long long)atomic_load(&n_sent),
                   (unsigned long long)atomic_load(&n_taken), (unsigned long long)atomic_load(&n_bad), (unsigned long long)atomic_load(&n_put));
    }
}
// The checker's record (coop_check.c): the first four parts' places less the enemy's, as this game has them; the
// count, 0 none.
int coop_enemy_carry_probe(uint64_t enemy, int cell, float out[12]) {
    if (!carry_on() || cell < 0 || cell >= EN_MAP_N) return 0;
    int s = slot_of(cell, 0);
    float P[3], R[9];
    if (s < 0 || !cs[s].n || !pose_of(enemy, P, R)) return 0;
    for (int i = 0; i < 4; i++) {
        float p[3] = {0, 0, 0}, S[9];
        if (i < cs[s].n && cs[s].part[i] && pose_of(cs[s].part[i], p, S)) for (int j = 0; j < 3; j++) out[i * 3 + j] = p[j] - P[j];
        else for (int j = 0; j < 3; j++) out[i * 3 + j] = 0;
    }
    return cs[s].n;
}
