// Co-op: what an enemy drives (history/PLAN.md "What an enemy carries or drives").
//
// A Yiga rider sits at the ControlStick of a built vehicle: its Rider component ([comps+0x410]) holds the ridable
// (rider+0x28 a reference, its actor at +0x40, valid while rider+0x38 is 1 and the ids at rider+0x30 and ref+0x48 agree,
// as coop_game.c coop_rider_mount reads it), and the vehicle is the parts glued to that ridable (ctn_part_edges, the
// game's glue edges). To the object sync those parts are loose placed objects, each sent by whichever game moved it
// last (coop_players.c props): in the tester's play of 2026-11-22 game 1 sent the fans and the wing while game 2 ran the
// rider after a hand-over, and each game showed another vehicle.
//
// The rule: what an enemy drives is its enemy's. Both games put the vehicle's parts in the enemy-held set
// (coop_enemy_held.c en_held_add), so the object sync neither sends them nor takes reports for them. The enemy's owner
// states each part's place and turn in the enemy's frame, latest-only (ENM_CARRY) every other frame; the other game
// moves its own build's root (the ridable) toward its owner's place each tick by speed, from its copy of the enemy, and
// its glue carries the rest (coop_enemy_carry_tick), so the vehicle stays under the rider through every hand-over (the
// new owner states, the old one follows). Each game finds the build from its own
// rider (owner or copy) and holds its parts as soon as the rider has it, so neither ever sends one; the message only
// places them. Moving one glued part does not break its glue by force (an Autobuild or Ultrahand bond is made with
// IsBreakable 0: research zonai/physics/README.md); a bond goes when a part is destroyed or removed. (Without
// it the tester's Yiga vehicles fell apart in both games, 2026-11-22.)
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "coop_math.h"
#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_ent.h"
#include "coop_game.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "coop_ctn.h"
#include "coop_enemy_carry.h"
#include "coop_enemy_copy.h"
#include "coop_players.h"
#include "coop_destroys.h"
#include "coop_world.h"
#include "coop_enemy_held.h"

// A part's key, the same in both games: its placement hash, folded, for a placed part (a Yiga vehicle's parts are placed
// in the map with their glue, the same in both games: research enemy/gaps/R61), else its world key. The world key alone
// is its name and the place this game first saw it, which differs between the games for a part already moving when
// first seen: in build/survey-carry6 the rail rider's copy matched its two fans to nothing and its wing and light came
// out 7.3 m off their owner's places, while its stick, close to its first place, was 2 m off.
static uint32_t part_key(uint64_t a) {
    uint64_t h = coop_actor_hash(a);
    return h ? (uint32_t)(h ^ (h >> 32)) | 1u : coop_actor_world_key(a);
}

#define CARRY_KEY 0x6361727200000000ull   // "carr": this message's latest-only key, beside the enemy's state key
#define CARRY_N 20                         // parts of one build stated (a CmbAct holds 21; 20 fit in one message with the name hash)
#define CARRY_HOLD 32                      // parts of one build held (all of a CmbAct's; the first CARRY_N stated)
#define CARRY_SLOTS 16

typedef struct { uint32_t okey, nh; float p[3], r[9]; } CPart;
#define CARRY_HIST 8                       // a copy's owner's messages kept, newest last: 8 at every other frame are 0.27 s, past the shown delay (coop_sess.c, at most 0.15 s)   // its world key, its name's hash; place and turn in the enemy's frame
// gone: the keys of parts destroyed in the owner's game in the last CARRY_GONE_NS (0 none), whose own part the other
// game destroys too ("A part destroyed" below)
#define CARRY_GONE 4
#define CARRY_GONE_NS 3000000000ull
typedef struct { uint64_t key; Enid id; int64_t ns; uint8_t n, pad[3]; uint32_t gone[CARRY_GONE]; CPart part[CARRY_N]; } MCarry;
_Static_assert(sizeof(MCarry) <= COOP_CTR_PAYLOAD, "one ENM_CARRY in one message");

// The actor is bound now to a cell of the enemy sync, as its own enemy or a copy: its cell's actor, not freed (EM_FREE),
// and of the actor's own generation (+0x10). A freed actor's cell keeps its address until the next phase 0 lets it go
// (coop_enemy.c coop_enemy_phase0) and until a new actor at that address is taken (map_touch
// starts the cell again only for an actor of a listed kind), so the address alone could take a vehicle part made in a
// freed horse's memory for that horse.
static int synced_enemy(uint64_t a) {
    EnCell *m = a > 0x10000 ? en_cell_of(a) : NULL;
    return m && atomic_load_explicit(&m->state, memory_order_relaxed) != EM_FREE && coop_actor_gen_is(a, atomic_load_explicit(&m->gen, memory_order_relaxed));
}
// The actor the enemy's Rider rides, 0 none (coop_game.c coop_rider_mount), and 0 for a mount the enemy sync takes as
// its own enemy (a horse: coop_enemy.c kind_of, coop_mount.c), as lifted_by leaves out an enemy held. Such a mount's
// copy is put at its owner's place by its own stream (coop_enemy_copy.c en_copy_precalc), and its copy rider sits on it
// by its seat; driven here too, as its rider's one-part build, it had two writers. In night-moves' Bokoblin_D the four
// skeleton horses (GameRomHorseBone_AllDay) under Bokoblin riders were each a "build of 1 parts": the carry tick moved
// the horse toward the rider's frame by speed (105,087 times in game B) and put it at once 351 times, against its own
// put each frame, and the copy's rider-to-horse offset held at about 0.5 m off its owner's for seconds at a time, then
// stepped back in one frame (747 of game B's carried-group jumps over 0.3 m; the owner's offset stayed within 0.2 m
// of the seat). Every carried group judged in the nine records re-judged with check.py's jump rule was such a horse.
static uint64_t ridden_by(uint64_t enemy) {
    uint64_t a = coop_rider_mount(coop_rider_of(enemy), NULL, NULL);
    if (!a || synced_enemy(a)) return 0;
    return a;
}
// What the enemy's Lifter holds, 0 none (history/PLAN.md "What an enemy carries or drives": an Aerocuda's barrel). The Lifter
// is [comps+0x308] (a Moblin's, coop_enemy_copy.c lift_let_go; the same component slot for every enemy [guess]), its
// phase +0x98 (2 lifting, 3 holding), and its held reference an actor link at +0xc8: the actor's id at +0xc8 (its
// +0x3f0), the link's holder at +0xd8 and the id it was made with at +0xe0, valid while the holder's +0x48 is that id;
// the actor is the holder's +0x40, while its state +0x24 is not 7 to 11 (going away) [ghidra: main+0x43da30 checks the
// link so, main+0x1ba7388 resolves it]. Read without the game's call, which takes a reference on the actor. An enemy
// held (a Moblin's Bokoblin) is its own enemy sync's, not this file's.
static uint64_t lifted_by(uint64_t enemy) {
    uint64_t k = coop_actor_comps(enemy), lf = k ? coop_rd_ptr(k + 0x308) : 0;
    int32_t ph = 0, aid = 0, own = 0, st = 0;
    if (!lf || !coop_rd(lf + 0x98, &ph, 4) || (ph & ~1) != 2) return 0;
    uint64_t a = coop_link_actor(lf + 0xd0);
    if (!a || a == enemy || !coop_rd(a + 0x24, &st, 4) || (uint32_t)(st - 7) < 5) return 0;
    if (!coop_rd(lf + 0xc8, &aid, 4) || !coop_rd(a + 0x3f0, &own, 4) || own != aid || synced_enemy(a)) return 0;
    return a;
}
static int island_of(Cpu *c, uint64_t first, uint64_t out[CARRY_HOLD]) {   // the ridable, then the parts glued to it
    int n = 0;
    out[n++] = first;
    for (int i = 0; i < n; i++) {
        CtnEdge e[32];
        int ne = ctn_part_edges(c, out[i], e, 32);
        for (int k = 0; k < ne && n < CARRY_HOLD; k++) {
            int dup = 0;
            for (int j = 0; j < n; j++) dup |= out[j] == e[k].other;
            if (!dup && e[k].other) out[n++] = e[k].other;
        }
    }
    return n;
}
static int pose_of(uint64_t a, float p[3], float r[9]) { return coop_rd(a + COOP_ACTOR_POS, p, 12) && coop_rd(a + COOP_ACTOR_ROT, r, 36); }
static uint32_t name_hash(uint64_t a) {   // (FNV-1a of its name: a part's world key is its name and the place each game first saw it at, which
                                          // differs between the games for a build made at run time and moving, the rail rider's cart)
    char nm[48];
    uint32_t h = COOP_FNV_SEED;
    h = coop_fnv1a_str(h, coop_actor_name(a, nm, sizeof nm));
    return h;
}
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

// Per enemy (cell). own: (the owner) the build its enemy drives, as it states them. part: (copies) this game's parts of
// the keys its owner's latest message (m) states, in the message's order. local: (copies) the build its own rider holds
// here. A game whose enemy is handed over keeps both, so the copy's order is always its owner's message's. The root's drive (copies): the root's last target place and
// turn and its world time (lt_*), and the frame of the last time the whole build was put at once (snap_at).
static struct {
    int cell; uint32_t gen; int n, no; uint64_t own[CARRY_HOLD], part[CARRY_N];
    uint32_t own_key[CARRY_HOLD]; int own_life[CARRY_HOLD];   // (owner) each part's key and its life last read (-1 none)
    uint32_t gone_key[CARRY_GONE]; uint64_t gone_ns[CARRY_GONE];   // (owner) its parts destroyed lately, told for CARRY_GONE_NS
    uint32_t done_key[8]; int done_n;   // (copies) gone keys already applied here
    uint32_t at; MCarry m; int have_m; uint32_t scan_at; int nl; uint64_t local[CARRY_HOLD]; uint32_t local_at;
    float lt_p[3], lt_r[9]; int64_t lt_us; uint32_t snap_at; int let_go, all;   // (all: copies, the whole build moved by one rigid motion, not its root alone)
    float fp[3], fq[4]; uint32_t f_at; int f_on; int64_t f_T;   // (copies) the owner's world place and turn of the enemy at the instant shown, and that instant on its owner's clock (en_carry_frame)
    uint32_t mkey[CARRY_N], pkey[CARRY_N];   // pkey: the part's own world key when it was matched (a part matched by name has another than its owner's)
    uint64_t kid; uint32_t kid_at;   // (copies) an item its owner holds, alone, and when it was first this one (carry_leave)
    int m_peer, hn, hw; struct { int64_t ns; int n; uint32_t okey[CARRY_N]; float p[CARRY_N][3], q[CARRY_N][4]; } h[CARRY_HIST];   // (copies) m's sender, and its owner's messages kept (part_at)
    uint64_t held_prev[CARRY_N];   // (copies) the parts held at the last tick: one of them out of the held set at the next is counted (n_unheld)
    uint64_t put_body[CARRY_N]; int n_put, put_pend, put_checked, put_tel; uint32_t put_at;   // (copies) the last put-at-once's bodies, for its check a frame on   // (copies) the key each part was matched for, by key or by name: a new message's other key finds it again
} cs[CARRY_SLOTS];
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
static _Atomic uint64_t n_sent, n_taken, n_put, n_bad, n_snap, n_speed, n_rest, n_byname, n_drop, n_gone_told, n_gone_applied, n_gone_missing, n_held_destroy,
                        n_far_speed, n_put_still, n_all, n_unheld;
// (a cached part, before any write through it: its actor alive as the enemy sync reads one, state 2 to 6, and still the
// part it was, its world key the one it had when found. A part broken or deleted between two scans left a pointer into
// a freed actor, and the tick wrote into it: the lead's review, 2026-11-23. Dropped, the next scan finds it again.)
static int part_live(uint64_t a, uint32_t key) {
    return a > 0x10000 && coop_actor_live(a) && part_key(a) == key && !synced_enemy(a);   // (nor an enemy of the sync's own now: ridden_by)
}

// The owner, at phase 0 for each enemy it runs: what it drives, stated every other frame.
void en_carry_owner(Cpu *c, Enid id, uint64_t enemy, int cell) {
    if (cell < 0 || cell >= EN_MAP_N) return;
    uint64_t v = ridden_by(enemy);
    if (!v) v = lifted_by(enemy);   // (what it carries: its parts the same way, a lone body its root)
    int s = v ? slot_of(cell, 1) : slot_of(cell, 0);
    if (s < 0) return;
    if (cs[s].m_peer) cs[s].have_m = 0, cs[s].hn = 0, cs[s].m_peer = 0;   // (run here now: what another owner stated is not kept for a later copy)
    uint32_t fr = coop_sess_frame_no();
    if (!v) {   // (let go: an empty statement for a few frames, so the copy's game lets its own go at once)
        if (cs[s].no) cs[s].no = 0, cs[s].let_go = 8;
        if (cs[s].let_go > 0 && !(fr & 1)) {
            MCarry m;
            memset(&m, 0, offsetof(MCarry, part));
            m.key = en_state_key(id) ^ CARRY_KEY, m.id = id, m.ns = (int64_t)coop_sess_frame_ns(), m.n = 0;
            if (coop_ctr_send(0, ENM_CARRY, 0, &m, (int)offsetof(MCarry, part))) atomic_fetch_add(&n_sent, 1);
            cs[s].let_go--;
        }
        return;
    }
    cs[s].let_go = 0;
    if (!cs[s].no || cs[s].own[0] != v || fr - cs[s].scan_at >= 30) {   // (the build read again twice a second)
        cs[s].no = island_of(c, v, cs[s].own), cs[s].scan_at = fr;
        for (int i = 0; i < cs[s].no; i++) cs[s].own_key[i] = cs[s].own[i] ? part_key(cs[s].own[i]) : 0, cs[s].own_life[i] = cs[s].own[i] ? coop_life_of(cs[s].own[i]) : -1;
        static int said;
        if (said++ < 20) rt_log("coop: en: carry: an enemy run here (%llx) drives a build of %d parts here", (unsigned long long)enemy, cs[s].no);
    }
    cs[s].at = fr;
    uint64_t now_ns = coop_sess_frame_ns(), me = coop_player_actor();
    float ep[3], mp[3];   // (the enemy within 60 m of this game's Link: nothing of its build is unloaded by distance)
    int near = me && pose_of(enemy, ep, (float[9]){0}) && coop_rd(me + COOP_ACTOR_POS, mp, 12) &&
               coop_dist2(ep, mp) < 60.f * 60.f;
    for (int i = 0; i < cs[s].no; i++) {
        if (cs[s].own[i] && (!coop_actor_live(cs[s].own[i]))) {   // (gone: read again next tick)
            if ((cs[s].own_life[i] == 0 || near) && cs[s].own_key[i]) {   // (destroyed: its life at 0 when last read, or gone near this Link; one unloaded far off kept its life: not told)
                int g = 0;
                for (int q = 1; q < CARRY_GONE; q++) if (cs[s].gone_ns[q] < cs[s].gone_ns[g]) g = q;
                cs[s].gone_key[g] = cs[s].own_key[i], cs[s].gone_ns[g] = now_ns, atomic_fetch_add(&n_gone_told, 1);
            }
            cs[s].own[i] = 0, cs[s].scan_at = fr - 30, atomic_fetch_add(&n_drop, 1);
        }
        if (cs[s].own[i]) {
            int l = coop_life_of(cs[s].own[i]);
            cs[s].own_life[i] = l > 0 ? l : l == 0 ? 0 : -1;
            en_held_add(cs[s].own[i], enemy);
        }
    }
    if (fr & 1) return;
    float P[3], R[9];
    if (!pose_of(enemy, P, R)) return;
    MCarry m;
    memset(&m, 0, offsetof(MCarry, part));
    int k = 0;
    for (int i = 0; i < cs[s].no && k < CARRY_N; i++) {   // (the first CARRY_N: the root and the parts nearest it in the glue)
        float p[3], S[9];
        if (!pose_of(cs[s].own[i], p, S)) continue;
        CPart *o = &m.part[k++];
        o->okey = part_key(cs[s].own[i]), o->nh = name_hash(cs[s].own[i]);
        to_local(P, R, p, S, o->p, o->r);
    }
    m.key = en_state_key(id) ^ CARRY_KEY, m.id = id, m.ns = (int64_t)coop_sess_frame_ns(), m.n = (uint8_t)k;
    for (int q = 0; q < CARRY_GONE; q++) if (cs[s].gone_key[q] && now_ns - cs[s].gone_ns[q] < CARRY_GONE_NS) m.gone[q] = cs[s].gone_key[q];
    if (k && coop_ctr_send(0, ENM_CARRY, 0, &m, (int)(offsetof(MCarry, part) + k * sizeof(CPart)))) atomic_fetch_add(&n_sent, 1);
}
// A part's stated place and turn are finite, its place within reach of its enemy, its turn a turn's numbers.
static int part_ok(const CPart *o) {
    for (int j = 0; j < 3; j++) if (!isfinite(o->p[j]) || fabsf(o->p[j]) > 80.f) return 0;
    for (int j = 0; j < 9; j++) if (!isfinite(o->r[j]) || fabsf(o->r[j]) > 1.01f) return 0;
    return 1;
}
// The copy's frame (coop_enemy_copy.c pass 2, before coop_enemy_ride.c en_rider_copy): its owner's world place and turn at the instant this
// game shows. Not the copy's own place: a rider on its own vehicle's body is put in that body's frame here (en_rider_copy),
// so a build put in the copy's frame would follow the rider that follows it (the rail rider's copy shook in
// build/survey-carry3: its place 1.4 to 2.9 m off the one asked, 868 m of its parts' travel against its owner's 57 m).
void en_carry_frame(int cell, const float pos[3], const float quat[4], int64_t T) {
    if (cell < 0 || cell >= EN_MAP_N) return;
    int s = slot_of(cell, 0);
    if (s < 0) return;
    for (int k = 0; k < 3; k++) if (!isfinite(pos[k])) return;
    float l = 0;
    for (int k = 0; k < 4; k++) l += quat[k] * quat[k];
    if (!isfinite(l) || l < 0.5f || l > 1.5f) return;
    memcpy(cs[s].fp, pos, 12), memcpy(cs[s].fq, quat, 16), cs[s].f_at = coop_sess_frame_no(), cs[s].f_on = 1, cs[s].f_T = T;
}
// The copy, at phase 0 (coop_enemy_copy.c pass 2): the build its own Rider holds here, held at once (before any
// message names it, so this game never sends one of its parts), and its owner's newest message.
void en_carry_copy(Cpu *c, int cell, Enid id, int owner_peer, uint64_t enemy) {
    if (cell < 0 || cell >= EN_MAP_N) return;
    uint64_t v = ridden_by(enemy);
    if (!v) {   // (nothing it drives here, or a mount the enemy sync runs (ridden_by): a build held before is let go of, so
                // neither the match from its own build nor a message of its owner's moves it again)
        int sl = slot_of(cell, 0);
        if (sl >= 0 && cs[sl].nl) cs[sl].nl = 0, memset(cs[sl].local, 0, sizeof cs[sl].local), memset(cs[sl].part, 0, sizeof cs[sl].part);
    }
    if (v) {
        int sl = slot_of(cell, 1);
        uint32_t fr = coop_sess_frame_no();
        if (sl >= 0) {
            if (!cs[sl].nl || cs[sl].local[0] != v || fr - cs[sl].local_at >= 30) cs[sl].nl = island_of(c, v, cs[sl].local), cs[sl].local_at = fr;
            for (int i = 0; i < cs[sl].nl; i++) {
                if (cs[sl].local[i] && (!coop_actor_live(cs[sl].local[i]))) { cs[sl].local[i] = 0, cs[sl].local_at = fr - 30, atomic_fetch_add(&n_drop, 1); continue; }   // (gone: read again next tick)
                if (cs[sl].local[i]) en_held_add(cs[sl].local[i], enemy);
            }
            cs[sl].at = fr;
        }
    }
    {   // (a new owner: what the old one stated is dropped at once, before any message of the new one's comes; its clock is
        // not the old one's, so its first message is taken whatever its time, and part_at never blends the two. Before, a
        // copy whose own rider kept its slot fresh drove its build by the old owner's last message, and a new owner whose
        // clock was behind the old one's had every message refused until its clock passed the old owner's last)
        int sl = slot_of(cell, 0);
        if (sl >= 0 && cs[sl].m_peer != owner_peer) cs[sl].have_m = 0, cs[sl].hn = 0, cs[sl].lt_us = 0, cs[sl].m_peer = owner_peer;
    }
    MCarry m;
    uint64_t age = 0;
    int len = coop_ctr_latest(owner_peer, ENM_CARRY, en_state_key(id) ^ CARRY_KEY, &m, sizeof m, &age);
    if (len < (int)offsetof(MCarry, part) || age > 1000000000ull) return;
    int ok = m.ns > 0 && enid_eq(m.id, id) && m.n <= CARRY_N && len == (int)(offsetof(MCarry, part) + m.n * sizeof(CPart));
    for (int i = 0; ok && i < m.n; i++) ok = part_ok(&m.part[i]);
    if (!ok) { atomic_fetch_add(&n_bad, 1); return; }
    int s = slot_of(cell, 1);
    if (s < 0) return;
    // (and a time a second or more behind the last taken: another game on the same relay id, whose clock that is)
    if (cs[s].m_peer != owner_peer || (cs[s].have_m && m.ns + 1000000000 < cs[s].m.ns)) cs[s].have_m = 0, cs[s].hn = 0, cs[s].lt_us = 0, cs[s].m_peer = owner_peer;
    if (!cs[s].have_m || m.ns > cs[s].m.ns) {
        cs[s].m = m, cs[s].have_m = 1, atomic_fetch_add(&n_taken, 1);
        int w = cs[s].hw = (cs[s].hw + 1) % CARRY_HIST;
        cs[s].h[w].ns = m.ns, cs[s].h[w].n = m.n;
        for (int i = 0; i < m.n; i++)
            cs[s].h[w].okey[i] = m.part[i].okey, memcpy(cs[s].h[w].p[i], m.part[i].p, 12), coop_quat_unit_of_rot(m.part[i].r, cs[s].h[w].q[i]);
        if (cs[s].hn < CARRY_HIST) cs[s].hn++;
    }
    for (int q = 0; q < CARRY_GONE; q++) {   // ("A part destroyed": its owner's part of this key destroyed there, this game's too, once)
        uint32_t gk = m.gone[q];
        int done = !gk;
        for (int j = 0; j < 8 && !done; j++) done = cs[s].done_key[j] == gk;
        if (done) continue;
        cs[s].done_key[cs[s].done_n++ % 8] = gk;
        uint64_t a = 0;
        for (int j = 0; j < cs[s].nl && !a; j++) if (cs[s].local[j] && part_key(cs[s].local[j]) == gk) a = cs[s].local[j];
        for (int j = 0; j < CARRY_N && !a; j++) if (cs[s].part[j] && part_key(cs[s].part[j]) == gk) a = cs[s].part[j];
        char nm[48];
        if (!a) { atomic_fetch_add(&n_gone_missing, 1); rt_log("coop: en: carry: a part (key %08x) of the build of a copy here (%llx) destroyed in its owner's game: none of that key here", gk, (unsigned long long)enemy); continue; }
        int life = coop_life_of(a);
        if (life > 0) coop_set_life(a, 0);
        else { coop_players_gone_delete(c, a, "carry"); }   // (a placed part stays gone: coop_players.c)
        atomic_fetch_add(&n_gone_applied, 1);
        rt_log("coop: en: carry: %s (key %08x) of the build of a copy here (%llx) destroyed in its owner's game: destroyed here too (%s; %llu so far)",
               coop_actor_name(a, nm, sizeof nm), gk, (unsigned long long)enemy, life > 0 ? "life taken" : "deleted", (unsigned long long)atomic_load(&n_gone_applied));
    }
    if (!cs[s].m.n) { cs[s].n = 0; memset(cs[s].part, 0, sizeof cs[s].part); }   // (its owner let go: nothing put here)
    cs[s].at = coop_sess_frame_no();
}
typedef struct { const MCarry *m; uint64_t *part; float at[3]; } KeyScan;
static void key_scan_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    KeyScan *ks = arg;
    float p[3];
    (void)nm;
    (void)key;
    uint32_t pk = 0;
    for (int i = 0; i < ks->m->n; i++)
        if (!ks->part[i] && ks->m->part[i].okey == (pk ? pk : (pk = part_key(a))) && coop_rd(a + COOP_ACTOR_POS, p, 12) && !synced_enemy(a)) {
            float dx = p[0] - ks->at[0], dy = p[1] - ks->at[1], dz = p[2] - ks->at[2];
            if (dx * dx + dy * dy + dz * dz < 80.f * 80.f) ks->part[i] = a;   // (this game's part of that key near its copy)
        }
}
static float len3(const float v[3]) { return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
static int in_local(int s, uint64_t a) {   // a is glued to the build this game's own rider holds
    for (int j = 0; j < cs[s].nl; j++) if (cs[s].local[j] == a) return 1;
    return 0;
}
#include "coop_far.h"
#define CARRY_SNAP_M 0.5f     // the root this far from its owner's place (or CARRY_SNAP_RAD turned): the build put at once
#define CARRY_SNAP_RAD 0.35f
#define CARRY_SNAP_GAP 30     // frames between two such puts at least
#define CARRY_SNAP_S 0.05f    // and CARRY_SNAP_M is more by the distance its target goes in this time (counted to CARRY_PUT_MPS: 1 m at most)
#define CARRY_SNAP_JUMP_MPS 40.f   // a target faster than this jumped: no more
#define CARRY_REST_MPS 0.05f  // the owner's root moving slower than this (and turning slower than this in rad/s) is at rest
#define CARRY_REST_M 0.05f    // and a copy's root at rest within this of it is left alone: no write at all
#define CARRY_ALL_M 0.2f      // the root this far below its place: the whole build moved with it, not the root alone
#define CARRY_ALL_OK_M 0.02f  // until it is this near
#define CARRY_PULL_MPS 15.f   // the pull toward the target, at most (a root far off between two puts)
#define CARRY_PUT_MPS 20.f    // a put's speed, from its target's last step, at most: a faster step is the target's frame put over, not a speed
// A part's place and turn in its enemy's frame at T, the instant of its owner's game this game shows (its owner's clock;
// 0 unknown: the newest message's). Its owner states them every other frame, and the tick drives the root by the change
// of its target from one frame to the next: taken from the newest message alone, that change was all of a message's step
// on the frame it came and none on the next, so the root went at twice its owner's speed, then at none. In the play of
// 2026-12-18 (build/sessions/20261218-023947, game B) a Moriblin_Dark's lifted TimerBarrelBomb moved 0.3 to 1.1 m and
// 0.01 to 0.06 m on alternate frames while its owner's moved 0.37 to 0.41 m on each (check.py "carried": it shakes, 23
// jumps), and the lag it left set off two of its three puts at once. The newest message was also ahead of the enemy's
// frame it was put in, which is shown at T. So the part is read at T, as the enemy's own pose is: between the two kept
// messages about T; past the newest, on at the step of the last two for at most the time between them; before the
// oldest, the oldest. Two messages blended are of the same part and at most 0.2 s apart (across a wider gap, messages
// lost, the part goes on past the first as it did before the second came, not back to it), the part's step between them
// at most 2 m (more is a put or a new grip in its owner's game, not a motion: the later one is taken).
static int hist_part(int s, int k, uint32_t okey) {   // the index of the part okey in kept message k (k 0 the newest), -1 none
    if (k >= cs[s].hn) return -1;
    int w = (cs[s].hw - k + CARRY_HIST) % CARRY_HIST;
    for (int i = 0; i < cs[s].h[w].n; i++) if (cs[s].h[w].okey[i] == okey) return w * CARRY_N + i;
    return -1;
}
static void part_at(int s, int i, int64_t T, float lp[3], float lr[9]) {
    const CPart *o = &cs[s].m.part[i];
    memcpy(lp, o->p, 12), memcpy(lr, o->r, 36);
    if (T <= 0 || !cs[s].hn) return;
    int k = 0, a = -1, b = -1;
    for (; k < cs[s].hn; k++) {   // (newest first: a, the newest at or before T; b, the one after it)
        int x = hist_part(s, k, o->okey);
        if (x < 0) break;
        if (cs[s].h[x / CARRY_N].ns <= T) { a = x; break; }
        b = x;
    }
    if (a < 0 && b < 0) return;
    float p[3], q[4];
    if (a < 0) {   // (T before every message kept: the oldest)
        memcpy(p, cs[s].h[b / CARRY_N].p[b % CARRY_N], 12), memcpy(q, cs[s].h[b / CARRY_N].q[b % CARRY_N], 16);
    } else {
        const float *pa = cs[s].h[a / CARRY_N].p[a % CARRY_N], *qa = cs[s].h[a / CARRY_N].q[a % CARRY_N];
        int64_t ta = cs[s].h[a / CARRY_N].ns;
        memcpy(p, pa, 12), memcpy(q, qa, 16);
        int c = b;
        float u = 0;
        if (b >= 0 && cs[s].h[b / CARRY_N].ns - ta > 200000000) b = -1;   // (a gap of lost messages: on from a, as before b came, not back to a)
        if (b >= 0) {   // (between a and b)
            int64_t tb = cs[s].h[b / CARRY_N].ns;
            u = (float)(T - ta) / (float)(tb - ta);
        } else {        // (past a, the newest or the last before a gap: on from the one before it, c)
            c = hist_part(s, k + 1, o->okey);
            int64_t tc = c >= 0 ? cs[s].h[c / CARRY_N].ns : 0;
            if (c < 0 || ta - tc <= 0 || ta - tc > 200000000) c = -1;
            else u = T - ta >= ta - tc ? -1.f : -(float)(T - ta) / (float)(ta - tc);   // (c's side of a, negative: on past a)
        }
        if (c >= 0) {
            const float *pc = cs[s].h[c / CARRY_N].p[c % CARRY_N], *qc = cs[s].h[c / CARRY_N].q[c % CARRY_N];
            float d[3] = {pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2]};
            if (len3(d) <= 2.f) {
                for (int j = 0; j < 3; j++) p[j] = pa[j] + d[j] * u;
                coop_quat_nlerp(qa, qc, u, q);
            } else if (b >= 0 && u >= 0.5f) memcpy(p, pc, 12), memcpy(q, qc, 16);
        }
    }
    memcpy(lp, p, 12), coop_rot_of_quat(q, lr);
}
// A build nothing holds up in the copy's game. The Yiga rider's vehicle hangs in the air in its owner's game, held there by
// its rider's own AI (its Vehicle_Magic, made by main+0x249021c in the owner's record; a copy runs no AI), and fell in the
// copy's: in survey-builder's build/moves-b13-Assassin_Rider (step2-refusals worktree) the copy's parts travelled 10,488 m
// against their owner's 0 m, falling up to 15 m below the rider and put back every 30 frames. The root was driven by
// speed only within CARRY_SNAP_M of its target, and a put keeps each body's speed, so after each put the build fell on at
// the speed it had, about 0.8 m a frame, and passed through the rider's copy, which stays at its owner's place: 87 Hits
// on it from its own ControlStick and balloon plate, and 64 damage voices its owner never made. So the root is driven by
// speed between two puts too (its pull at most CARRY_PULL_MPS), and a put gives each part its owner's speed.
// Counted.
// The copy's game, each tick of the object sync (coop_players.c, after its reports): the build where its owner's is,
// in its copy of the enemy's frame. Writing every part each tick shook a still vehicle about its place and threw the
// rail rider's (build/survey-carry1: the copy's parts travelled 15 to 58 times their owner's), each part's write
// fighting the glue that holds it to the next. So only the root (the ridable, the owner's first part) is moved, by
// speed: the owner's speed (the change of its target over the step) plus a pull of 5 per second toward the target, and
// the rigid glue carries the rest (research zonai/physics/README.md, "What to drive in the co-op sync"). A root at rest
// near its owner's place is not written at all. When the root is too far off for speed to close (a hand-over, the first
// message), every part of the build is put at its owner's place in one step, so no bond is stretched, at most twice a
// second. A part its owner states that is glued to no part of this game's build (a part broken off here) is moved on
// its own, as a loose part is (coop_players_follow_pose: by speed, put when far).
// What a copy lifts itself is its own lifter's to place: a camp meal, made on the copy on its owner's word, whose lift by it is let
// through (gaps-enemies, coop_enemy_rel.c en_holdkid_own). 1: neither moved nor put here. Held in its own hand, always; an item its
// owner holds and it does not yet, for CARRY_KID_F frames, so it is where the copy reaches for it. After those it is put as before,
// 0.5 to 1.3 m once a second in build/sessions/20261129-215655, where the lift was refused and it lay loose: nothing holds it then.
#define CARRY_KID_F 120
static _Atomic uint32_t n_left;
static int carry_leave(int s, uint64_t enemy, uint64_t root, uint32_t fr) {
    char nm[48];
    if (!root) return 0;
    if (lifted_by(enemy) == root) {
        if (cs[s].kid != root || cs[s].kid_at) {
            uint32_t k = atomic_fetch_add(&n_left, 1) + 1;
            if (k <= 20) rt_log("coop: en: carry: %s is in the hand of the copy %llx: left to its lifter (%u so far)", coop_actor_name(root, nm, sizeof nm), (unsigned long long)enemy, k);
        }
        cs[s].kid = root, cs[s].kid_at = 0;
        return 1;
    }
    if (cs[s].m.n != 1 || strncmp(coop_actor_name(root, nm, sizeof nm), "Item_", 5)) return 0;
    if (cs[s].kid != root) cs[s].kid = root, cs[s].kid_at = fr ? fr : 1;
    return cs[s].kid_at && fr - cs[s].kid_at < CARRY_KID_F;   // (one that was in its hand and is not any more: not left)
}
void coop_enemy_carry_tick(Cpu *c) {
    uint32_t fr = coop_sess_frame_no();
    int64_t now = frame_step_world_us();
    for (int s = 0; s < CARRY_SLOTS; s++) {
        if (!cs[s].gen || !cs[s].have_m || fr - cs[s].at > 30) continue;
        EnCell *em = &en_map[cs[s].cell];
        uint64_t enemy = atomic_load(&em->actor);
        if (enemy <= 1 || atomic_load(&em->state) != EM_COPY || atomic_load(&em->gen) != cs[s].gen) continue;
        float P[3], R[9];
        if (cs[s].f_on && fr - cs[s].f_at <= 2) memcpy(P, cs[s].fp, 12), coop_rot_of_quat(cs[s].fq, R);   // (its owner's place: en_carry_frame)
        else if (!pose_of(enemy, P, R)) continue;
        int miss = 0;
        for (int i = 0; i < cs[s].m.n; i++)   // (a part no longer alive or no longer that actor: let go of, found again below)
            if (cs[s].part[i] && !part_live(cs[s].part[i], cs[s].pkey[i])) cs[s].part[i] = 0, atomic_fetch_add(&n_drop, 1);
        for (int i = 0; i < CARRY_HOLD && i < cs[s].nl; i++) {   // (and its own rider's build, which the match reads)
            if (cs[s].local[i] && (!coop_actor_live(cs[s].local[i]))) cs[s].local[i] = 0, atomic_fetch_add(&n_drop, 1);
        }
        for (int i = 0; i < cs[s].m.n; i++)   // (a part found for another key before: an older message's order)
            if (cs[s].part[i] && cs[s].mkey[i] != cs[s].m.part[i].okey) cs[s].part[i] = 0;
        for (int i = cs[s].m.n; i < CARRY_N; i++) cs[s].part[i] = 0;
        for (int i = 0; i < cs[s].m.n; i++)   // (first from the build its own rider holds, by world key)
            for (int j = 0; !cs[s].part[i] && j < cs[s].nl; j++)
                if (cs[s].local[j] && part_key(cs[s].local[j]) == cs[s].m.part[i].okey) cs[s].part[i] = cs[s].local[j];
        for (int i = 0; i < cs[s].m.n; i++) {   // (then by name, the nearest unclaimed part of its own build to the stated place, within 3 m)
            if (cs[s].part[i]) continue;
            float want[3], wr[9], best = 9.f;
            from_local(P, R, cs[s].m.part[i].p, cs[s].m.part[i].r, want, wr);
            for (int j = 0; j < cs[s].nl; j++) {
                uint64_t a = cs[s].local[j];
                float q[3], S[9];
                int used = 0;
                for (int k = 0; k < cs[s].m.n; k++) used |= cs[s].part[k] == a;
                if (!a || used || name_hash(a) != cs[s].m.part[i].nh || !pose_of(a, q, S)) continue;
                float d2 = coop_dist2(q, want);
                if (d2 < best) best = d2, cs[s].part[i] = a;
            }
            if (cs[s].part[i]) atomic_fetch_add(&n_byname, 1);
        }
        for (int i = 0; i < cs[s].m.n; i++) miss |= !cs[s].part[i];
        if (miss && fr - cs[s].scan_at >= 60) {
            static int said;
            if (said++ < 20) {
                int nm = 0;
                for (int i = 0; i < cs[s].m.n; i++) nm += !cs[s].part[i];
                rt_log("coop: en: carry: the build of a copy here (%llx): %d of its owner's %d parts not found here (its own build %d parts)", (unsigned long long)enemy, nm, cs[s].m.n, cs[s].nl);
            }
        }
        if (miss && fr - cs[s].scan_at >= 60) {   // (its parts found by key, at most once a second)
            KeyScan ks = {&cs[s].m, cs[s].part, {P[0], P[1], P[2]}};
            cs[s].scan_at = fr;
            coop_actors_all(key_scan_fn, &ks);
        }
        // (after the scan: a part it finds was noted a frame late, so the test above dropped it as another actor and the next scan
        // found it again a second on. Between, nothing moved it: a barrel over a copy's head fell, and blew up in this game alone, history/PLAN.md D76)
        for (int i = 0; i < cs[s].m.n; i++) if (cs[s].part[i]) cs[s].mkey[i] = cs[s].m.part[i].okey, cs[s].pkey[i] = part_key(cs[s].part[i]);
        cs[s].n = cs[s].m.n;
        uint64_t root = cs[s].part[0];
        float tp[CARRY_N][3], tr[CARRY_N][9];
        int64_t T = cs[s].f_on && fr - cs[s].f_at <= 2 ? cs[s].f_T : 0;
        for (int i = 0; i < cs[s].m.n; i++) {
            float lp[3], lr[9];
            part_at(s, i, T, lp, lr);
            from_local(P, R, lp, lr, tp[i], tr[i]);
            if (cs[s].part[i]) {   // (a part held at the last tick and out of the held set now: what en_carry_held_refill is for, counted)
                if (cs[s].held_prev[i] == cs[s].part[i] && !coop_enemy_holds(cs[s].part[i])) atomic_fetch_add(&n_unheld, 1);
                en_held_add(cs[s].part[i], enemy), coop_props_carry_hold(cs[s].part[i]);
            }
        }
        memcpy(cs[s].held_prev, cs[s].part, sizeof cs[s].held_prev);
        for (int i = 1; i < cs[s].m.n; i++)   // (a part not glued to this game's build: on its own)
            if (cs[s].part[i] && cs[s].nl && !in_local(s, cs[s].part[i])) coop_players_follow_pose(c, cs[s].part[i], tp[i], tr[i]), atomic_fetch_add(&n_put, 1);
        if (cs[s].n_put && !cs[s].put_checked && fr - cs[s].put_at >= 1) {   // (a frame on: each put body's "teleported last step" bit 26 of body+0x68 together, R79)
            int tel = 0;
            for (int k = 0; k < cs[s].n_put; k++) {
                uint64_t f = 0;
                tel += cs[s].put_body[k] && coop_rd(cs[s].put_body[k] + 0x68, &f, 8) && (f >> 26 & 1);
            }
            cs[s].put_checked = 1, cs[s].put_tel = tel;
        } else if (cs[s].n_put && cs[s].put_checked == 1 && fr - cs[s].put_at >= 40) {   // (and its own build read again since: whole or not)
            cs[s].put_checked = 2;
            static int said;
            if (said++ < 20) rt_log("coop: en: carry: the put at once of %d bodies: %d pending right after, %d teleported in the step after; its own build %d parts 40 frames on", cs[s].n_put, cs[s].put_pend, cs[s].put_tel, cs[s].nl);
        }
        float rp[3], rr[9];
        if (carry_leave(s, enemy, root, fr)) { cs[s].lt_us = 0; continue; }
        if (!root || !pose_of(root, rp, rr) || now < 0) continue;
        if (cs[s].lt_us == now) continue;   // (the tick runs twice at one world time: once a frame)
        float off[3] = {rp[0] - tp[0][0], rp[1] - tp[0][1], rp[2] - tp[0][2]}, turn[3];
        coop_rot_delta(tr[0], rr, turn);   // (the turn from where the root is to its target)
        float gap = len3(off), tgap = len3(turn), snap_m = CARRY_SNAP_M;
        // (a root driven by speed follows a fast target a frame or two behind: its speed takes at the next physics step.
        // In the enemy tour of 2026-12-18 (build/survey-2026-12-18/Bokoblin_Boss) a lifted BarrelBomb2 swung up at 0.3 to
        // 0.4 m a frame in its owner's game; each copy's lagged 0.51 to 0.55 m at the swing and was put at once, a step 0.37
        // to 0.55 m past its owner's (check.py "carried": game A's one jump, two of game B's eight). So the distance that
        // puts it grows with its target's own speed, by CARRY_SNAP_S of it: 0.85 m more at that swing's 17 m/s. A target that
        // steps faster than CARRY_SNAP_JUMP_MPS (0.67 m a frame; the swing's fastest was 0.40) jumped (a hand-over, a new
        // grip), no speed: the distance stays CARRY_SNAP_M, and the build is put, not driven at the jump's speed below)
        if (cs[s].lt_us > 0 && now > cs[s].lt_us && now - cs[s].lt_us <= 500000) {
            float d[3] = {tp[0][0] - cs[s].lt_p[0], tp[0][1] - cs[s].lt_p[1], tp[0][2] - cs[s].lt_p[2]};
            float sp = len3(d) / ((float)(now - cs[s].lt_us) / 1e6f);
            if (sp <= CARRY_SNAP_JUMP_MPS) snap_m += fminf(sp, CARRY_PUT_MPS) * CARRY_SNAP_S;
        }
        if ((gap > snap_m || tgap > CARRY_SNAP_RAD) && fr - cs[s].snap_at >= CARRY_SNAP_GAP) {
            // (all of it or none: far from every player the build is the game's own, as a loose object is; a part left
            // out would stay behind its glue)
            int far = coop_far_from_players(rp), nput = 0;
            float pv[3] = {0, 0, 0}, pw[3] = {0, 0, 0};   // (its owner's speed, from the target's last step: the parts' own after the put)
            if (cs[s].lt_us > 0 && now > cs[s].lt_us && now - cs[s].lt_us <= 500000) {
                float dt = (float)(now - cs[s].lt_us) / 1e6f;
                for (int j = 0; j < 3; j++) pv[j] = (tp[0][j] - cs[s].lt_p[j]) / dt;
                if (len3(pv) > CARRY_PUT_MPS) memset(pv, 0, sizeof pv);   // (the 2026-12-18 play's third put took ~90 m/s from its frame's turn stepping 0.8 rad: two 1.5 m steps after it)
            }
            for (int i = 0; !far && i < cs[s].m.n; i++)
                if (cs[s].part[i] && (i == 0 || !cs[s].nl || in_local(s, cs[s].part[i]))) {
                    uint64_t b = coop_props_carry_place(c, cs[s].part[i], tp[i], tr[i]);
                    if (nput < CARRY_N) cs[s].put_body[nput++] = b;
                    if (coop_props_carry_speed(c, cs[s].part[i], pv, pw)) atomic_fetch_add(&n_put_still, 1);
                }
            cs[s].n_put = nput, cs[s].put_at = fr, cs[s].put_checked = 0;
            {   // (each put body's request pending, [body+0x60]+0xd4 bit 6, right after the puts: all of them should be)
                int pend = 0;
                for (int k = 0; k < nput; k++) {
                    uint32_t w = 0;
                    uint64_t rq = cs[s].put_body[k] ? coop_rd_ptr(cs[s].put_body[k] + 0x60) : 0;
                    pend += rq && coop_rd(rq + 0xd4, &w, 4) && (w >> 6 & 1);
                }
                cs[s].put_pend = pend;
            }
            cs[s].snap_at = fr, atomic_fetch_add(&n_snap, 1);
            static int said;
            if (said++ < 20) {   // (each part: its name, whether it is glued to this game's build, how far off its target)
                char d[600], nm[48];
                int o = 0;
                for (int i = 0; i < cs[s].m.n && o < (int)sizeof d - 80; i++) {
                    float q[3], S[9];
                    uint64_t a = cs[s].part[i];
                    float g = a && pose_of(a, q, S) ? coop_dist3(q, tp[i]) : -1.f;
                    uint64_t bb[8];
                    uint8_t bk[8];
                    int nb = a ? ctn_bodies(c, a, bb, bk, 8) : 0;
                    o += snprintf(d + o, sizeof d - o, "; %s %s %.2f m %d bodies", a ? coop_actor_name(a, nm, sizeof nm) : "-", a && in_local(s, a) ? "glued" : "loose", g, nb);
                }
                rt_log("coop: en: carry: the build of a copy here (%llx, %d parts, its own rider's %d) put at its owner's places at once: its root %.2f m and %.2f rad off%s",
                       (unsigned long long)enemy, cs[s].m.n, cs[s].nl, gap, tgap, d);
            }
        } else if (cs[s].snap_at && fr - cs[s].snap_at < 3) {
            // (the game's teleport takes at each part's update: no speed is written until it has, or the root would be
            // pulled back across the gap it was put over)
        } else if (cs[s].lt_us > 0 && now - cs[s].lt_us <= 500000) {
            float dt = (float)(now - cs[s].lt_us) / 1e6f, tv[3], tw[3];
            for (int j = 0; j < 3; j++) tv[j] = (tp[0][j] - cs[s].lt_p[j]) / dt;
            coop_rot_delta(tr[0], cs[s].lt_r, tw);
            for (int j = 0; j < 3; j++) tw[j] /= dt;
            if (!cs[s].all && len3(tv) < CARRY_REST_MPS && len3(tw) < CARRY_REST_MPS && gap < CARRY_REST_M) atomic_fetch_add(&n_rest, 1);   // (at rest, in place)
            else {
                float v[3], w[3], pull[3];
                for (int j = 0; j < 3; j++) pull[j] = -off[j] * 5;
                float pl = len3(pull);
                if (pl > CARRY_PULL_MPS) for (int j = 0; j < 3; j++) pull[j] *= CARRY_PULL_MPS / pl;
                for (int j = 0; j < 3; j++) v[j] = tv[j] + pull[j], w[j] = tw[j] + turn[j] * 5;
                // A build that hangs in the air (its owner's is held by its rider's AI): the root's speed alone does not carry
                // it, for the glue shares it with every part that falls, so it hung where its pull held it: 2.4 m low in the
                // middle, put back 25 times in 11 s, in the play of 2026-11-27 (891bc8a30f631ce3 in build/sessions/
                // 20261127-151139, game 2, its 6 parts; check.py "carried": it shakes). So from CARRY_ALL_M low (one that rests on its
                // wheels is not low, and keeps them turning), until it is
                // within CARRY_ALL_OK_M again, every part glued to it has the one rigid motion: the
                // root's speed and turn, and its place about the root. Not each its own pull, which fights the glue.
                if (off[1] < -CARRY_ALL_M) cs[s].all = 1;
                else if (gap < CARRY_ALL_OK_M) cs[s].all = 0;
                for (int j = 0; cs[s].all && j < cs[s].nl && in_local(s, root); j++) {
                    uint64_t a = cs[s].local[j];
                    float q[3], S[9];
                    if (!a || a == root || !pose_of(a, q, S)) continue;
                    float d[3] = {q[0] - rp[0], q[1] - rp[1], q[2] - rp[2]};
                    float pv[3] = {v[0] + w[1] * d[2] - w[2] * d[1], v[1] + w[2] * d[0] - w[0] * d[2], v[2] + w[0] * d[1] - w[1] * d[0]};
                    if (coop_props_carry_speed(c, a, pv, w)) atomic_fetch_add(&n_all, 1);
                }
                if (coop_props_carry_speed(c, root, v, w)) {
                    atomic_fetch_add(&n_speed, 1);
                    if (gap > CARRY_SNAP_M) atomic_fetch_add(&n_far_speed, 1);
                }
            }
        }
        memcpy(cs[s].lt_p, tp[0], 12), memcpy(cs[s].lt_r, tr[0], 36), cs[s].lt_us = now;
    }
    static uint32_t said;
    if (fr - said >= 600) {
        said = fr | 1;
        if (atomic_load(&n_unheld)) rt_log("coop: en: carry: a copy's carried part found out of the held set at its next tick %llu times (en_carry_held_refill)", (unsigned long long)atomic_load(&n_unheld));
        if (atomic_load(&n_all)) rt_log("coop: en: carry: the root alone did not hold a build: its other parts moved with it %llu times", (unsigned long long)atomic_load(&n_all));
        if (atomic_load(&n_sent) || atomic_load(&n_taken))
            rt_log("coop: en: carry: %llu messages sent, %llu taken, %llu refused; the root moved by speed %llu times, left at rest %llu, the build put at once %llu (its parts given their owner's speed %llu), the root driven while farther than %.1f m %llu; %llu loose part puts; %llu parts found by name; %llu cached parts let go of (gone or another actor); parts destroyed: told %llu, applied here %llu, none of the key here %llu; a copy's game's destroy applied to a part held here %llu",
                   (unsigned long long)atomic_load(&n_sent), (unsigned long long)atomic_load(&n_taken), (unsigned long long)atomic_load(&n_bad),
                   (unsigned long long)atomic_load(&n_speed), (unsigned long long)atomic_load(&n_rest), (unsigned long long)atomic_load(&n_snap),
                   (unsigned long long)atomic_load(&n_put_still), (double)CARRY_SNAP_M, (unsigned long long)atomic_load(&n_far_speed),
                   (unsigned long long)atomic_load(&n_put), (unsigned long long)atomic_load(&n_byname), (unsigned long long)atomic_load(&n_drop),
                   (unsigned long long)atomic_load(&n_gone_told), (unsigned long long)atomic_load(&n_gone_applied), (unsigned long long)atomic_load(&n_gone_missing), (unsigned long long)atomic_load(&n_held_destroy));
    }
}
// ---- A part destroyed (bug-list item 6's last gap, parts-builder's hand-over) ----------------------------------------------
// What an enemy holds or drives is its enemy's, so a destroy notice of the object sync for a held part is not applied
// as a loose object's (coop_destroys.c destroy_apply): game 1's destroy of a Yiga vehicle's wing once took the life of
// game 2's own wing glued in its vehicle (the tester's play of 2026-11-22). A part destroyed in the game that runs the
// enemy is told by that enemy's carry instead: its key in the message's gone list for CARRY_GONE_NS, when it went with
// its life at 0, or while the enemy was within 60 m of that game's Link (a part unloaded far off is not told), and the
// copy's game destroys its own part of that key, once (en_carry_copy). A part destroyed in a copy's game, where the
// player there broke it, comes as that game's destroy notice to the game that runs the enemy, which applies it to its
// own part (coop_carry_held_run_here); its gone list then takes it to every other game. Counted in the carry's line.

int coop_carry_held_run_here(uint64_t a) {   // 1: a held part whose holder this game runs (its destroy is applied here)
    uint64_t h = coop_enemy_holder(a);
    EnCell *m = h ? en_cell_of(h) : NULL;
    int st = m ? atomic_load(&m->state) : EM_FREE;
    int here = st == EM_OWNED || st == EM_OWN;
    if (here) atomic_fetch_add(&n_held_destroy, 1);
    return here;
}
// ---- What the enemies carry, kept in the held set across its rebuild ------------------------------------------------------
// coop_enemy_held.c en_held_rebuild makes the held set anew four times a second (frame % 15 at phase 0) from the enemies'
// equipment slots, and swaps it in. What an enemy carries or drives is in no slot: it came back into the set only at this
// file's next en_held_add, which for a copy's parts is coop_enemy_carry_tick, in the object sync's tick after its reports
// (coop_players.c). So in every fifteenth frame a copy's carried part was nobody's to the object sync, and props_hold
// (coop_objects.c) put it at the last place the owner's game had reported for it as a loose object. In the enemy tour of
// 2026-12-18 (build/survey-2026-12-18/Bokoblin_Boss, game B) a Bokoblin_Guard_Middle's lifted BarrelBomb2, reported by
// game A as moved just before the lift, went 1.7 to 2.7 m down to that spot on the ground at frames 9196, 9211, 9226 and
// 9241, one past each rebuild, and this file put it back twice (2.08 m and 2.79 m off): six of the copy's eight jumps,
// most of its travel past its owner's (159%) [read: the record and both logs; that props_hold was the writer is inferred
// from the period, the spot and the order of the calls]. So every part this file holds goes into the new set before the
// swap: the owner's build, a copy's parts matched for its owner's message and its own rider's build, each still the
// actor it was.
void en_carry_held_refill(void) {
    uint32_t fr = coop_sess_frame_no();
    for (int s = 0; s < CARRY_SLOTS; s++) {
        if (!cs[s].gen || fr - cs[s].at > 30) continue;
        EnCell *em = &en_map[cs[s].cell];
        uint64_t enemy = atomic_load(&em->actor);
        if (enemy <= 1 || atomic_load(&em->gen) != cs[s].gen) continue;
        // (each list only in the role it is for: a hand-over changes the cell's state, not its generation, and leaves the
        // other role's list as it was. The owner's build while this game runs it; a copy's matched parts and its own
        // rider's build while it is a copy, as coop_enemy_carry_tick and en_carry_copy hold them; Codex's review)
        int st = atomic_load(&em->state), own = st == EM_OWNED || st == EM_OWN;
        for (int i = 0; own && i < cs[s].no && i < CARRY_HOLD; i++)
            if (cs[s].own[i] && coop_actor_live(cs[s].own[i]) && part_key(cs[s].own[i]) == cs[s].own_key[i]) en_held_add(cs[s].own[i], enemy);
        for (int i = 0; st == EM_COPY && cs[s].have_m && i < cs[s].n && i < CARRY_N; i++)
            if (cs[s].part[i] && part_live(cs[s].part[i], cs[s].pkey[i])) en_held_add(cs[s].part[i], enemy);
        for (int i = 0; st == EM_COPY && i < cs[s].nl && i < CARRY_HOLD; i++)
            if (cs[s].local[i] && coop_actor_live(cs[s].local[i])) en_held_add(cs[s].local[i], enemy);
    }
}
// The checker's record (coop_check.c): the build's first four parts in an order both games agree on
// (by name, then by place in the enemy's frame across and along: a run-time build's world keys differ between
// the games), their places less the enemy's, as this game has them; the count, 0 none. A copy's parts are those its
// owner's message matched here, else (no message yet) the build its own rider holds.
int coop_enemy_carry_probe(uint64_t enemy, int cell, float out[12]) {
    if (cell < 0 || cell >= EN_MAP_N) return 0;
    int s = slot_of(cell, 0);
    float P[3], R[9];
    if (s < 0 || !pose_of(enemy, P, R)) return 0;
    const uint64_t *src = cs[s].own;
    int n = cs[s].no;
    if (atomic_load(&en_map[cell].state) == EM_COPY) {
        src = cs[s].part, n = cs[s].have_m ? cs[s].n : 0;
        if (!n || !src[0]) src = cs[s].local, n = cs[s].nl;
    }
    if (!n) return 0;
    struct { uint32_t nh; float x, z; uint64_t a; } by[CARRY_HOLD];
    int k = 0;
    for (int i = 0; i < n && i < CARRY_HOLD; i++) {
        float p[3], S[9], lp[3], lr[9];
        if (!src[i] || !pose_of(src[i], p, S)) continue;
        to_local(P, R, p, S, lp, lr);
        by[k].a = src[i], by[k].nh = name_hash(src[i]), by[k].x = lp[0], by[k].z = lp[2], k++;
    }
    for (int i = 1; i < k; i++)
        for (int j = i; j > 0; j--) {
            int lt = by[j].nh != by[j - 1].nh ? by[j].nh < by[j - 1].nh : fabsf(by[j].x - by[j - 1].x) > 0.25f ? by[j].x < by[j - 1].x : by[j].z < by[j - 1].z;
            if (!lt) break;
            __typeof__(by[0]) t = by[j];
            by[j] = by[j - 1], by[j - 1] = t;
        }
    for (int i = 0; i < 4; i++) {
        float p[3] = {0, 0, 0}, S[9];
        if (i < k && pose_of(by[i].a, p, S)) for (int j = 0; j < 3; j++) out[i * 3 + j] = p[j] - P[j];
        else for (int j = 0; j < 3; j++) out[i * 3 + j] = 0;
    }
    return n;
}
