// Co-op: an attack armed by an AI node, on a copy (docs/coop/enemy-sync.md B.35; research R20, the SensorHit
// component).
//
// An enemy's attack is not a held flag. The arm call main+0x1bf20cc(SensorHit component, request) is made again every
// frame while the attack is on, and the component's calc drops the armed bits each frame. Two things make the call:
// the animation (main+0x42ec98, inside the actor's calc, from the clip's AtCollision events), which also runs on a
// copy because the clip does; and nodes of the AI graph (ExecuteSensorHitSetupAttack and about twenty other callers),
// which a copy does not run. Seventeen actors are armed by nodes only (the plain, fire and ice Chuchus, a dungeon
// boss, the Keese swarms): their copies never hit; thirty-four more are armed by both, and the copy lacked what the
// graph adds.
//
// The request is 0x24 bytes with no pointer in it (+0 power-set id, +4 attack type, +8 power add, +0xc rate, +0x10
// the mask of sensor sets, +0x18 the layer-kind mask, +0x1c the layer, +0x20 a flag), so it is the same data in every
// game. The game that runs the enemy tells each node-route call; the copy's game makes the same call once a frame,
// before the copy's calc, for as long as the calls keep coming, and stops when they stop: the attack then ends by
// itself, as it does where the enemy runs.
//
// Two held values of the same component are stated with the enemy (EnState.arm): the attack layer override (byte
// +0x23, 0x16 none), a plain byte the arm call reads; and "hit-receive sensors off" for the node's reason (bit 0 of
// the reasons word +0x26), put on and off at its edges with the game's own two calls.
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

void coop_lock_wait(PlatMutex *m);   // coop_spawn.c

#define FN_ARM 0x1bf20cc
// (en_arm_hook's refusal of a copy part's own flight arm: per cell, its refusal run and the frame an owner's arm was
// last made on it, en_arm_precalc)
#define PART_RUN_GAP 10
#define PART_RUN_LEAD 30
// (per cell, under part_lk, tagged with the actor and generation that made it: a cell given to another actor starts
// clean, its old flight judged first. last 0: no flight open. made: the frame an owner's arm was last made on that
// actor here, made_gen its generation. closed: the last frame the previous flight on the cell took, its last refusal
// or the owner's arm it took if later: only an arm made after it counts for the next flight, so one owner's arm stands
// for one flight (the lead's review of c26b7b66a: a Rib armed to frame 100 and thrown again from 115 with no owner's
// arm read "armed", 100 + PART_RUN_LEAD being past 115). got_made: the owner's arm the open flight took)
static struct { uint64_t actor, made_actor; uint32_t gen, first, last, made, made_gen, closed, got_made; uint8_t got, said_act; } part_run[4096];
static PlatMutex part_lk = PLAT_MUTEX_INIT;
static _Atomic uint32_t n_part_own, n_part_runs, n_part_silent, n_part_open, n_part_in_act;
static void part_close_nl(int c4, const char *why) {   // (judge its open flight: under part_lk)
    if (!part_run[c4].last) return;
    uint32_t r = atomic_fetch_add(&n_part_runs, 1) + 1, s = atomic_load(&n_part_silent);
    if (!part_run[c4].got) s = atomic_fetch_add(&n_part_silent, 1) + 1;
    atomic_fetch_sub(&n_part_open, 1);
    if (r <= 40 || !(r % 100) || !part_run[c4].got) {
        char took[64] = "";
        if (part_run[c4].got)   // (the owner's arm it took, and that arm's frame against the flight's first refusal: negative, before it)
            snprintf(took, sizeof took, ", its owner's arm at frame %u (%+d frames from its first)", part_run[c4].got_made, (int)(part_run[c4].got_made - part_run[c4].first));
        rt_log("coop: en: arm: the copy part %llx's flight ended (%s) after %u frames (from frame %u), %s%s (flights ended %u, of them %u with no owner's arm made on the copy; %u open)", (unsigned long long)part_run[c4].actor, why,
               part_run[c4].last - part_run[c4].first + 1, part_run[c4].first, part_run[c4].got ? "armed by its owner's" : "SILENT: no owner's arm made on it", took, r, s, atomic_load(&n_part_open));
    }
    part_run[c4].closed = part_run[c4].got && part_run[c4].got_made > part_run[c4].last ? part_run[c4].got_made : part_run[c4].last;
    part_run[c4].last = 0, part_run[c4].got = 0, part_run[c4].got_made = 0;
}
// (coop_enemy.c, a cell given to an actor; coop_enemy_copy.c, a copy that thinks again: its open flight judged and the
// cell's stamps let go)
void en_arm_cell_reset(int cell) {
    int c4 = cell & 4095;
    plat_mutex_lock(&part_lk);
    part_close_nl(c4, "its cell let go");
    part_run[c4].actor = part_run[c4].made_actor = 0, part_run[c4].gen = 0, part_run[c4].made = 0, part_run[c4].made_gen = 0, part_run[c4].closed = 0, part_run[c4].said_act = 0;
    plat_mutex_unlock(&part_lk);
}
// (once a frame, from en_arm_precalc: flights with no refusal in PART_RUN_GAP frames judged; and any open at the
// session's end, coop_enemy_arm_flush)
static void part_sweep(uint32_t fr, int all) {
    if (!atomic_load(&n_part_open)) return;
    plat_mutex_lock(&part_lk);
    for (int c4 = 0; c4 < 4096; c4++)
        if (part_run[c4].last && (all || fr - part_run[c4].last > PART_RUN_GAP)) part_close_nl(c4, all ? "the session's end" : "no refusal since");
    plat_mutex_unlock(&part_lk);
}
void coop_enemy_arm_flush(void) { part_sweep(0, 1); }
// (en_arm_precalc: an owner's arm made on this copy now)
static void part_made(int c4, uint64_t actor, uint32_t gen, uint32_t fr) {
    plat_mutex_lock(&part_lk);
    part_run[c4].made = fr, part_run[c4].made_actor = actor, part_run[c4].made_gen = gen;
    plat_mutex_unlock(&part_lk);
}
#define ARM_SZ 0x24
#define ARM_FRAMES 4   // a request not told again in this many frames is no longer made (the owner's node stopped)
#define ARMQ 48

typedef struct { Enid id; uint8_t p[ARM_SZ]; } MArm;
static struct { _Atomic int cell; uint8_t p[ARM_SZ]; _Atomic uint32_t frame; } armq[ARMQ];   // cell + 1; 0 free, -1 being filled
static _Atomic int n_told, n_made;
static int arms_stream_on(void);                      // ("The node arms streamed", below)
static void arms_note(int cell, const uint8_t *p);

static int arm_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_ARM"); on = !(e && *e == '0'); }
    return on;
}

// The arm call's entry (x0 the SensorHit component, x1 the request). In the game that runs the enemy a call that is
// not the animation's is told to the others. 0: the call goes on.
int en_arm_hook(Cpu *c, uint64_t off) {
    (void)off;
    uint64_t lr = c->x[30] - MOD_MAIN_BASE;
    if (lr >= 0x42ec98 && lr < 0x42f550) {   // the animation's: a copy's own clip makes it
        // (counted, for both kinds of enemy: whether a copy's clip does arm its attack is what a play session put in doubt)
        static _Atomic uint32_t n_own, n_copy, n_log;
        uint64_t ac0 = c->x[0], a0 = ac0 > 0x10000 ? coop_rd_ptr(ac0 + 0x18) : 0;
        EnCell *m0 = a0 > 0x10000 ? en_cell_of(a0) : NULL;
        int st0 = m0 ? atomic_load_explicit(&m0->state, memory_order_relaxed) : 0;
        if (st0 == EM_OWNED) atomic_fetch_add(&n_own, 1), atomic_store_explicit(&m0->atk_frame, coop_sess_frame_no(), memory_order_relaxed);   // (an attack under way: coop_enemy.c handover)
        else if (st0 == EM_COPY) atomic_fetch_add(&n_copy, 1);
        if (st0 == EM_OWNED || st0 == EM_COPY) {
            uint32_t k = atomic_fetch_add(&n_log, 1);
            if (k < 6 || k % 200 == 0) {
                char nm[48];
                rt_log("coop: en: arm: the animation arms an attack of %s %llx (%s); so far %u calls for enemies run here, %u for copies", coop_actor_name(a0, nm, sizeof nm), (unsigned long long)a0, st0 == EM_COPY ? "a copy" : "run here", atomic_load(&n_own), atomic_load(&n_copy));
            }
        }
        return 0;
    }
    {   // (a node's arm of an enemy run here: an attack under way, coop_enemy.c handover)
        uint64_t ac1 = c->x[0], a1 = ac1 > 0x10000 ? coop_rd_ptr(ac1 + 0x18) : 0;
        EnCell *m1 = a1 > 0x10000 ? en_cell_of(a1) : NULL;
        if (m1 && atomic_load_explicit(&m1->state, memory_order_relaxed) == EM_OWNED) atomic_store_explicit(&m1->atk_frame, coop_sess_frame_no(), memory_order_relaxed);
    }
    if (!arm_on()) return 0;
    uint64_t ac = c->x[0], actor = ac > 0x10000 ? coop_rd_ptr(ac + 0x18) : 0;
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    // A thrown part's own flight state arms it: the state update main+0x1d2e0e8 (a vtable entry of seven classes)
    // calls main+0x1d1e498 each frame while its part's attack-in-flight flag holds, and that ends in this call, which
    // returns to main+0x1d2e170, where x0 is not read [read: Ghidra]. The state ends at its landing check
    // (main+0x194f69c, main+0x194fcec). A copy's part, its body following its owner's place, runs the same state, and
    // its landing check ends it late: in build/night-moves Giant_Bone, the Stalnox's Ribs a8a1a775 and f8cde686, run
    // by A, flew the same path in both games and landed together, but A's stayed armed 0.90 s and B's copies 2.17 s,
    // from the same start (156052.94 and 156052.99), so 55 to 58 % of each copy's armed frames had no owner's arming.
    // The owner's call from here is told to the copy, as any call not from a clip is (below), so the copy's own is
    // refused, and the copy's part is armed from its owner's flight alone. Counted.
    // The parts seen arming from here: a Stalnox's Rib, Chin and Arm_L and a Talus's four arms (the saved night-moves
    // and beh-night logs' "own node arms" lines, sampled). Each is in the enemy table where its owner runs it (its arm
    // call there goes out as its owner's, below: night-moves Giant_Bone A's "(run here) at its node's arm call" lines
    // for the Rib and Chin, and B's "the copy ... arms the attack its owner states" for a Rib). Not refused where the
    // copy takes no owner's arm (en_arm_precalc's queue 0 or -1: the copy runs its owner's action this frame, or its
    // family's actions replace the queue): its own arm is all it would have there (the lead's review of 515124f88).
    // Counted too, per flight (a run of refusals with no gap over PART_RUN_GAP frames): one in which no owner's arm was
    // made on the copy, from PART_RUN_LEAD frames before its first refusal, is "silent", so a run tells a copy armed
    // by its owner from one never armed.
    if (m && lr == 0x1d2e170 && atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY && !m->act_run) {
        int en_act_replaces(uint64_t actor, char what);   // coop_enemy_act.c
        if (!en_act_replaces(actor, 'a')) {
            int c4 = (int)(m - en_map) & 4095;
            uint32_t fr = coop_sess_frame_no(), gen = atomic_load_explicit(&m->gen, memory_order_relaxed), k = atomic_fetch_add(&n_part_own, 1) + 1;
            plat_mutex_lock(&part_lk);
            if (part_run[c4].actor != actor || part_run[c4].gen != gen) {   // (another actor on the cell: its flight judged, its stamps not this one's)
                part_close_nl(c4, "another actor on its cell");
                if (part_run[c4].made_actor != actor || part_run[c4].made_gen != gen) part_run[c4].made = 0;
                part_run[c4].actor = actor, part_run[c4].gen = gen, part_run[c4].closed = 0, part_run[c4].said_act = 0;
            }
            if (part_run[c4].last && fr - part_run[c4].last > PART_RUN_GAP) part_close_nl(c4, "a new flight");
            if (!part_run[c4].last) part_run[c4].first = fr, part_run[c4].got = 0, atomic_fetch_add(&n_part_open, 1);
            part_run[c4].last = fr;
            // (an owner's arm made on this actor from PART_RUN_LEAD frames before the flight's first refusal, and after
            // the previous flight on the cell closed: one arm stands for one flight)
            if (!part_run[c4].got && part_run[c4].made && part_run[c4].made_actor == actor && part_run[c4].made_gen == gen &&
                part_run[c4].made > part_run[c4].closed && part_run[c4].made + PART_RUN_LEAD >= part_run[c4].first)
                part_run[c4].got = 1, part_run[c4].got_made = part_run[c4].made;
            // (a refusal under en_act_precalc's node ticks, where act_run is not yet this frame's: en_copy_precalc clears
            // it first. No path to this arm from those ticks was found (the lead's review of c26b7b66a); logged once per
            // cell, so a record with none settles it)
            extern __thread uint64_t tl_act_actor;   // coop_enemy_act.c
            int in_act = tl_act_actor == actor && !part_run[c4].said_act;
            if (in_act) part_run[c4].said_act = 1;
            plat_mutex_unlock(&part_lk);
            if (in_act) {
                char nm[48];
                rt_log("coop: en: arm: the copy %s %llx: its own flight arm refused under its owner's action's node ticks (en_act_precalc), act_run not yet set this frame (%u cells so far)", coop_actor_name(actor, nm, sizeof nm),
                       (unsigned long long)actor, atomic_fetch_add(&n_part_in_act, 1) + 1);
            }
            if (k <= 5 || !(k % 300)) {
                char nm[48];
                rt_log("coop: en: arm: the copy %s %llx: its own flight state's arm refused, its owner's told one stands (%u so far; flights ended %u, of them %u with no owner's arm made on the copy; %u open)", coop_actor_name(actor, nm, sizeof nm),
                       (unsigned long long)actor, k, atomic_load(&n_part_runs), atomic_load(&n_part_silent), atomic_load(&n_part_open));
            }
            return 1;
        }
    }
    if (m && atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY) {   // (a copy arming by a node of its own: the action layer's, B.38)
        static _Atomic int said;
        uint32_t type = 0;
        coop_rd(c->x[1] + 4, &type, 4);
        if (atomic_fetch_add(&said, 1) % 40 == 0) {
            uint8_t b[8] = {0}, q[ARM_SZ] = {0};
            char hex[ARM_SZ * 2 + 1];
            coop_rd(ac + 0x20, b, 8), coop_rd(c->x[1], q, ARM_SZ);
            for (int i = 0; i < ARM_SZ; i++) snprintf(hex + i * 2, 3, "%02x", q[i]);
            rt_log("coop: en: arm: the copy %llx's own node arms an attack (type %u, from main+%#llx; %d so far): its component before: armed %02x, last frame %02x, flags %02x, layer %02x, +0x24 %02x %02x, tg-off %02x%02x; request %s", (unsigned long long)actor, type, (unsigned long long)lr, atomic_load(&said), b[0], b[1], b[2], b[3], b[4], b[5], b[7], b[6], hex);
        }
    }
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return 0;
    MArm a;
    memset(&a, 0, sizeof a);
    if (!coop_rd(c->x[1], a.p, ARM_SZ)) return 0;
    { void en_foreign_scan(const char *what, const uint8_t *p, int n, int skip); en_foreign_scan("a node's arm request", a.p, ARM_SZ, -1); }   // coop_enemy_shot.c
    {   // (log: the component's bits in the game that runs it, at the node's arm call)
        uint8_t b[8] = {0};
        static _Atomic int said;
        if (coop_rd(ac + 0x20, b, 8) && atomic_fetch_add(&said, 1) % 30 == 0) {
            float p[3] = {0}, lp[3] = {0};
            uint64_t link = coop_player_actor();
            coop_rd(actor + COOP_ACTOR_POS, p, 12);
            if (link) coop_rd(link + COOP_ACTOR_POS, lp, 12);
            char hex[ARM_SZ * 2 + 1];
            for (int i = 0; i < ARM_SZ; i++) snprintf(hex + i * 2, 3, "%02x", a.p[i]);
            rt_log("coop: en: arm: %llx (run here) at its node's arm call: armed now %02x, last frame %02x, flags %02x, layer %02x, +0x24 %02x %02x, tg-off %02x%02x; it is at %.2f %.2f %.2f, this Link at %.2f %.2f %.2f; request %s", (unsigned long long)actor, b[0], b[1], b[2], b[3], b[4], b[5], b[7], b[6], p[0], p[1], p[2], lp[0], lp[1], lp[2], hex);
        }
    }
    if (arms_stream_on()) {   // (stated latest-only at phase 0 instead: "The node arms streamed")
        arms_note((int)(m - en_map) & 4095, a.p);
        atomic_fetch_add(&n_told, 1);
        return 0;
    }
    coop_lock_wait(&en_lock);
    int16_t ei = atomic_load(&m->en);
    if (ei >= 0 && en_tab[ei].used) {
        a.id = en_tab[ei].id;
        en_send_all(ENM_ARM, &a, sizeof a);
        if (atomic_fetch_add(&n_told, 1) % 600 == 0) {
            uint32_t type = 0;
            memcpy(&type, a.p + 4, 4);
            rt_log("coop: en: arm: %s's graph arms an attack (type %u, from main+%#llx): told to its copies (%d so far)", en_tab[ei].name, type, (unsigned long long)lr, atomic_load(&n_told));
        }
    }
    plat_mutex_unlock(&en_lock);
    return 0;
}

// ---- The node arms streamed (TOTK_COOP_EN_ARM_STREAM, on by default; TOTK_COOP_EN_TEST_FLIP=arms,<s> by turns) ----
// A node arms its attack by calling again every frame, so the copy is told every frame. Told as reliable messages
// (ENM_ARM above), one each frame for each armed request, they filled the enemies' one reliable stream to each player.
// That stream keeps 64 messages in flight, so at a 200 ms round trip it carries about 300 a second, and a camp of
// armed Bokoblins asked for more (PLAN.md, "The pose stream over an internet link"; build/net-100b): its queue held
// seconds of backlog, a claim behind it came 10 s late and both games ran the Boss Bokoblin for those 10 s, and 541
// messages were dropped with the queue full. A lost packet also held the stream until it was sent again, about 0.35
// s, and a copy's arming stopped after ARM_FRAMES without a message: the Lynel's copies armed in 79 and 82 % of their
// owner's armed frames, against 100 % on one PC.
// So the owner states them instead, latest-only: one message per enemy every second frame while any is on and for
// 0.3 s after the last ends, at once at each start or end. Each request comes with the owner's frame stamp of the
// first frame of its unbroken run (since) and of its last frame on (last). The copy makes a request while its T, the
// owner's instant it shows (coop_sess.c), is inside that run: arming at the moment its clip and pose show, as the
// owner armed, whatever the packets' delay, jitter or a lost one. A stamp is the phase 0 after the calc that made
// the call, as a state's is (coop_enemy_pose.c, the pose's stamp).
#define ARMS_N 4
#define ARMS_KEY 0x61726d7300000000ull
#define ARMS_KEEP_NS 300000000ll   // an ended run is still stated this long
#define ARMS_LEAD_NS 100000000ll   // a run on as of the newest message counts on this long past it (stated every 33 ms; a lost statement leaves 66 ms, jitter more)
#define ARMS_HALF_NS 8333333ll     // half a frame either side of a run's stamps
typedef struct { uint8_t p[ARM_SZ]; uint8_t on, pad[3]; int64_t since_ns, last_ns; } ArmRun;
typedef struct { uint64_t key; Enid id; int64_t ns; uint8_t n, pad[7]; ArmRun r[ARMS_N]; } MArmS;
_Static_assert(sizeof(MArmS) <= COOP_CTR_PAYLOAD, "the node arms fit one payload");
static PlatMutex arms_lk = PLAT_MUTEX_INIT;
static struct { uint8_t used[ARMS_N]; uint32_t frame[ARMS_N]; ArmRun r[ARMS_N]; } arms_own[4096];   // arms_lk; by cell
static struct { _Atomic uint32_t frame; int n; uint8_t p[ARMS_N][ARM_SZ]; } arms_copy[4096];       // by cell: to make this frame
static _Atomic uint32_t n_arms_sent, n_arms_made, n_arms_bad;

int en_flip_arms(void);   // coop_enemy_pose.c
uint64_t en_state_key(Enid id);   // coop_enemy_copy.c: the latest-only key of an enemy's messages
static int arms_stream_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_ARM_STREAM"); on = !(e && *e == '0'); }
    int f = en_flip_arms();
    return f >= 0 ? f : on;
}
// The owner, at the node's arm call (calc threads): the request is on in this frame.
static void arms_note(int cell, const uint8_t *p) {
    uint32_t f = coop_sess_frame_no();
    plat_mutex_lock(&arms_lk);
    // (the run this call goes on: one on, or called in the frame before and not yet stepped; a call after its run
    // ended starts a new run in a place of its own, so the ended one is still stated for the copy, whose T may still
    // be inside it; a free place first, else the ended run that ended longest ago)
    int k = -1, free_k = -1;
    for (int i = 0; i < ARMS_N; i++) {
        int u = arms_own[cell].used[i];
        if (u && (arms_own[cell].r[i].on || f - arms_own[cell].frame[i] <= 1) && !memcmp(arms_own[cell].r[i].p, p, ARM_SZ)) { k = i; break; }
        if (!u) { if (free_k < 0 || arms_own[cell].used[free_k]) free_k = i; }
        else if (!arms_own[cell].r[i].on && (free_k < 0 || (arms_own[cell].used[free_k] && arms_own[cell].r[i].last_ns < arms_own[cell].r[free_k].last_ns))) free_k = i;
    }
    if (k < 0 && free_k >= 0) {
        k = free_k, arms_own[cell].used[k] = 1;
        memset(&arms_own[cell].r[k], 0, sizeof arms_own[cell].r[k]);
        memcpy(arms_own[cell].r[k].p, p, ARM_SZ);
    }
    if (k >= 0) arms_own[cell].frame[k] = f;
    plat_mutex_unlock(&arms_lk);
}
// The owner, at phase 0 for each enemy it runs (coop_enemy_copy.c, after its state): the runs stepped and stated.
void en_arm_stream_owner(int cell, Enid id) {
    if (cell < 0 || cell >= 4096) return;
    uint32_t f = coop_sess_frame_no();
    int64_t S = (int64_t)coop_sess_frame_ns();
    MArmS ms;
    int changed = 0, n = 0;
    plat_mutex_lock(&arms_lk);
    for (int i = 0; i < ARMS_N; i++) {
        if (!arms_own[cell].used[i]) continue;
        ArmRun *r = &arms_own[cell].r[i];
        if (f - arms_own[cell].frame[i] <= 1) {   // (called in the calc since the last phase 0)
            if (!r->on) r->on = 1, r->since_ns = S, changed = 1;
            r->last_ns = S;
        } else if (r->on) r->on = 0, changed = 1;
        else if (S - r->last_ns > ARMS_KEEP_NS) { arms_own[cell].used[i] = 0; continue; }
        ms.r[n++] = *r;
    }
    plat_mutex_unlock(&arms_lk);
    if (!n || !(changed || !(f & 1))) return;
    memset(&ms, 0, offsetof(MArmS, r));
    ms.key = en_state_key(id) ^ ARMS_KEY, ms.id = id, ms.ns = S, ms.n = (uint8_t)n;
    coop_ctr_send(0, ENM_ARMS, 0, &ms, (int)(offsetof(MArmS, r) + n * sizeof(ArmRun)));
    atomic_fetch_add(&n_arms_sent, 1);
}
// The copy, at phase 0 (coop_enemy_copy.c pass 2, with the owner's T it shows this frame): which of its owner's
// stated runs hold T, for en_arm_precalc to make in this frame's calc. Only its owner's message is read, and only one
// that names this enemy, fits its length and has stamps about T.
void en_arm_stream_copy(int cell, Enid id, int owner_peer, int64_t T) {
    if (cell < 0 || cell >= 4096) return;
    MArmS ms;
    uint64_t age = 0;
    int len = coop_ctr_latest(owner_peer, ENM_ARMS, en_state_key(id) ^ ARMS_KEY, &ms, sizeof ms, &age), n = 0;
    if (len < (int)offsetof(MArmS, r) || age > 1000000000ull) return;
    if (!enid_eq(ms.id, id) || ms.n > ARMS_N || len != (int)(offsetof(MArmS, r) + ms.n * sizeof(ArmRun)) || ms.ns - T > 10000000000ll || T - ms.ns > 10000000000ll) {
        atomic_fetch_add(&n_arms_bad, 1);
        return;
    }
    for (int i = 0; i < ms.n && n < ARMS_N; i++) {
        const ArmRun *r = &ms.r[i];
        if (r->since_ns > r->last_ns || r->last_ns > ms.ns) { atomic_fetch_add(&n_arms_bad, 1); continue; }
        int64_t end = r->on ? r->last_ns + ARMS_LEAD_NS : r->last_ns + ARMS_HALF_NS;
        if (T >= r->since_ns - ARMS_HALF_NS && T < end) memcpy(arms_copy[cell].p[n++], r->p, ARM_SZ);
    }
    arms_copy[cell].n = n;
    atomic_store_explicit(&arms_copy[cell].frame, coop_sess_frame_no(), memory_order_release);
}

// A message of this file's (from en_copy_msg). 1: it was one.
int en_arm_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_ARM) return 0;
    const MArm *a = (const MArm *)m->d;
    uint64_t me = coop_ctr_me();
    uint32_t frame = coop_sess_frame_no();
    if (m->len != (int)sizeof *a) return 1;
    for (int i = 0; i < EN_N; i++) {
        if (!en_tab[i].used || !enid_eq(en_tab[i].id, a->id) || en_tab[i].owner == me || en_tab[i].cell < 0) continue;
        int cell = en_tab[i].cell + 1, f = -1;
        for (int k = 0; k < ARMQ; k++) {   // the same request again: it stays on
            if (atomic_load(&armq[k].cell) == cell && !memcmp(armq[k].p, a->p, ARM_SZ)) { atomic_store(&armq[k].frame, frame); return 1; }
            if (f < 0 && (!atomic_load(&armq[k].cell) || frame - atomic_load(&armq[k].frame) > 60)) f = k;
        }
        if (f < 0) return 1;
        atomic_store(&armq[f].cell, -1);
        memcpy(armq[f].p, a->p, ARM_SZ), atomic_store(&armq[f].frame, frame);
        atomic_store(&armq[f].cell, cell);
    }
    return 1;
}

// The copy's pre-calc: the two held values of its SensorHit component, and with queue 1 its owner's node-armed attacks
// made here (0: not this frame, the copy runs its owner's action; -1: never for this copy, its family's actions
// replace the queue, PLAN.md step 5, and each told request is logged and let go of). The held values are written whether or not the copy runs its owner's action: for a Bokoblin the node
// that sets the layer (OneShotSensorHitRequestChangeAtLayer) is only in Enemycommon.brain.confusionbattle, a brain
// graph a copy never runs (research R19's node table), so with the layer on nothing else would write it. Until PLAN.md
// step 5 the whole of this was left out while a copy ran an action; TOTK_COOP_EN_TEST_SKIP=l leaves the held values out
// again then.
void en_arm_precalc(Cpu *c, uint64_t actor, EnCell *m, int queue) {
    static __thread _Alignas(16) uint8_t p[ARM_SZ + 12];
    if (!arm_on()) return;
    {   // (once a frame: the copy parts' flights with no refusal in PART_RUN_GAP frames judged, en_arm_hook)
        static _Atomic uint32_t swept;
        uint32_t fr = coop_sess_frame_no(), was = atomic_load(&swept);
        if (was != fr && atomic_compare_exchange_strong(&swept, &was, fr)) part_sweep(fr, 0);
    }
    uint64_t ac = coop_rd_ptr(en_comps(actor) + 0x428);
    if (!ac) return;
    if ((m->show_arm[1] & 0x80) && !(m->act_run && en_test_skip('l'))) {
        uint8_t layer = m->show_arm[0], own = 0;
        if (coop_rd(ac + 0x23, &own, 1) && own != layer) {
            memcpy((void *)(uintptr_t)(ac + 0x23), &layer, 1);
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: arm: the copy %llx's attack layer %#x -> %#x, as its owner's", (unsigned long long)actor, own, layer);
        }
        uint16_t mask = 0;
        int want = m->show_arm[1] & 1;
        if (coop_rd(ac + 0x26, &mask, 2) && want != (mask & 1)) {   // the node's reason bit, at its edge, with the calls the node makes
            uint16_t to = want ? (uint16_t)(mask | 1) : (uint16_t)(mask & ~1u);
            memcpy((void *)(uintptr_t)(ac + 0x26), &to, 2);
            if (want && !mask) coop_guest_call(c, MOD_MAIN_BASE + 0x4e0edc, ac, 0, 0, 0);
            if (!want && !to) coop_guest_call(c, MOD_MAIN_BASE + 0x4f2384, ac, 0, 0, 0);
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: arm: the copy %llx's hit-receive sensors are %s, as its owner's", (unsigned long long)actor, want ? "off" : "on again");
        }
    }
    if (!queue) return;
    int cell = (int)(m - en_map) + 1;
    uint32_t frame = coop_sess_frame_no();
    {   // its owner's stated runs that hold its T this frame (en_arm_stream_copy, at this frame's phase 0)
        int c4 = (cell - 1) & 4095;
        if (atomic_load_explicit(&arms_copy[c4].frame, memory_order_acquire) == frame)
            for (int k = 0; k < arms_copy[c4].n; k++) {
                if (queue < 0) {   // (as below: its family's actions replace the queue, and the request is let go of)
                    static _Atomic int said;
                    uint32_t type = 0;
                    memcpy(&type, arms_copy[c4].p[k] + 4, 4);
                    if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: arm: step 5: the copy %llx's owner's graph armed an attack (type %u, stated), not made here: its family's copies run their owner's actions", (unsigned long long)actor, type);
                    continue;
                }
                memcpy(p, arms_copy[c4].p[k], ARM_SZ);
                coop_guest_call(c, MOD_MAIN_BASE + FN_ARM, ac, (uint64_t)(uintptr_t)p, 0, 0);
                part_made(c4, actor, atomic_load_explicit(&m->gen, memory_order_relaxed), frame);   // (en_arm_hook's silent-flight count)
                if (atomic_fetch_add(&n_arms_made, 1) % 600 == 0) {
                    uint32_t type = 0;
                    memcpy(&type, p + 4, 4);
                    rt_log("coop: en: arm: the copy %llx arms the attack its owner states (type %u, at its T; %u made so far, %u statements sent here, %u not taken: not this enemy's, too long or stamps out of order)",
                           (unsigned long long)actor, type, atomic_load(&n_arms_made), atomic_load(&n_arms_sent), atomic_load(&n_arms_bad));
                }
            }
    }
    for (int k = 0; k < ARMQ; k++) {
        if (atomic_load_explicit(&armq[k].cell, memory_order_relaxed) != cell) continue;
        if (queue < 0) {   // (none was expected: a run that logs this line had a node-armed attack the gate dropped)
            uint32_t type = 0;
            memcpy(&type, armq[k].p + 4, 4);
            atomic_store(&armq[k].cell, 0);
            static _Atomic int said;   // (one no longer told, which the code below would have let go of, unsaid)
            if (frame - atomic_load(&armq[k].frame) <= ARM_FRAMES && atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: arm: step 5: the copy %llx's owner's graph armed an attack (type %u), not made here: its family's copies run their owner's actions (TOTK_COOP_EN_KEEP=a makes it)", (unsigned long long)actor, type);
            continue;
        }
        if (frame - atomic_load(&armq[k].frame) > ARM_FRAMES) { atomic_store(&armq[k].cell, 0); continue; }
        memcpy(p, armq[k].p, ARM_SZ);
        coop_guest_call(c, MOD_MAIN_BASE + FN_ARM, ac, (uint64_t)(uintptr_t)p, 0, 0);
        part_made((cell - 1) & 4095, actor, atomic_load_explicit(&m->gen, memory_order_relaxed), frame);   // (en_arm_hook's silent-flight count)
        if (atomic_fetch_add(&n_made, 1) % 600 == 0) {
            uint32_t type = 0;
            memcpy(&type, p + 4, 4);
            rt_log("coop: en: arm: the copy %llx arms the attack its owner's graph arms (type %u; %d so far)", (unsigned long long)actor, type, atomic_load(&n_made));
        }
    }
}

// The owner's two held values, for STATE (0x80 in the second: stated).
void en_arm_read(uint64_t actor, uint8_t out[2]) {
    uint64_t ac = coop_rd_ptr(en_comps(actor) + 0x428);
    uint16_t mask = 0;
    out[0] = 0x16, out[1] = 0;
    if (ac && coop_rd(ac + 0x23, &out[0], 1) && coop_rd(ac + 0x26, &mask, 2)) out[1] = (uint8_t)(0x80 | (mask & 1));
}

// ---- A sweep-out request (an Evermean's swing push: research enemy/gaps/R64-as-bool-and-sweepout.md 2, R20 2) ---------
// A sweep-out record of the component [comps+0x4a0] (a table of named sets, the key the name's hash) turns some of the
// enemy's own bodies to no-hit for a while, and once asked to end, while something overlaps them, sends each overlapping
// actor a message with a horizontal vector away from the enemy, then puts the collision back [read, R64]. Only AI nodes
// ask for it (an Evermean's BasicAttack: OneShotSweepOutRequestStartNoHit, SweepOutAndEnd, TryRequest...IfNoHit), so a
// copy, which runs no AI, kept its bodies' full collision through the lunge and pushed nothing out after it. The request
// functions take (component, u32 *hash) and OR one request bit into the record [read, R64]: main+0x1c18260 bit 1
// (StartNoHit), main+0x1c182cc bit 2, main+0x1c17980 bit 4 (SweepOutAndEnd), main+0x1c18338 bit 4 if its state is 1 or 2,
// main+0x1c183b8 bit 8 (force end). So (NEW HOOKS on the five, a hook-list change): the game that runs an enemy tells
// each call {enemy, the set's hash, which request}; the copy's game makes the same call, once, on its own component
// before the copy's calc. Its own sweep-out then runs on its own overlaps, so the other player's Link is pushed in that
// player's game, where a copy's blows on a Link are made too (enemy-sync.md 4 and 5). The record's state is not sent:
// when it ends depends on each game's own overlaps. The requests are edges, sent reliably and in order (en_send_all), and
// made in the order they came. The owner also states which of its sets are on (not state 0: EnState swh), and a set on
// in the copy that its owner's has not had on for SW_GRACE_NS, or still on when the copy is taken over or stops being a
// copy, is ended with the game's own force end (main+0x1c183b8): a lost or late end never leaves a copy's bodies no-hit,
// and a set its owner holds on for long (the brain's AntiOverlap) is not ended early (a first guard, ending any set after
// 3 s, ended that one 11 times in a minute while its owner's stayed on [seen]). A hash the copy's table does not hold is not asked (another game's number).
// Only for the Evermean (Enemy_Treant) so far, the one family tested; 225 sweep-out node instances are in the AI pack
// (R19), and the action-layer Bokoblins' copies run their own action graphs. TOTK_COOP_EN_SWEEP=0 turns it off.
static const uint32_t sw_fn[5] = {0x1c18260, 0x1c182cc, 0x1c17980, 0x1c18338, 0x1c183b8};
typedef struct { Enid id; uint32_t hash; uint8_t which, pad[3]; } MSweep;
#define SWQ 64
#define SW_GRACE_NS 500000000ull   // (a set on in a copy and not on in its owner's for this long is ended here)
static struct { _Atomic int cell; uint32_t hash, seq; uint8_t which; } swq[SWQ];   // cell + 1; 0 free, -1 being filled
static _Atomic uint32_t sw_seq;
static struct { uint64_t actor; uint32_t gen, hash[4]; uint64_t ns[4], off_ns[4]; int8_t st[4]; } sw_open[4096];   // (per copy: the sets it started, when, since when its owner's is off, their state last seen)
static _Atomic int n_sw_told, n_sw_made, n_sw_drop, n_sw_forced, n_sw_unknown;
static __thread int tl_sw_ours;
static int sweep_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_SWEEP"); on = !(e && *e == '0'); }
    return on;
}
int en_sweep_hook(Cpu *c, uint64_t off) {
    if (!sweep_on() || tl_sw_ours) return 0;
    int which = -1;
    for (int k = 0; k < 5; k++) if (sw_fn[k] == (uint32_t)off) which = k;
    uint64_t comp = c->x[0], actor = comp > 0x10000 ? coop_rd_ptr(comp + 0x18) : 0;
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    uint32_t hash = 0;
    if (which < 0 || !m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED || !coop_rd(c->x[1], &hash, 4) || !hash) return 0;
    {   // (the Evermean only, so far)
        int16_t e0 = atomic_load(&m->en);
        if (e0 < 0 || strncmp(en_tab[e0].name, "Enemy_Treant", 12)) return 0;
    }
    MSweep w;
    memset(&w, 0, sizeof w);
    w.hash = hash, w.which = (uint8_t)which;
    coop_lock_wait(&en_lock);
    int16_t ei = atomic_load(&m->en);
    if (ei >= 0 && en_tab[ei].used) {
        w.id = en_tab[ei].id;
        en_send_all(ENM_SWEEP, &w, sizeof w);
        if (atomic_fetch_add(&n_sw_told, 1) < 60)
            rt_log("coop: en: sweep: %s %016llx (run here) asks its sweep-out %08x for request %d (main+%#llx), from main+%#llx: told to its copies", en_tab[ei].name, (unsigned long long)en_tab[ei].id.a, hash, which,
                   (unsigned long long)off, (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
    }
    plat_mutex_unlock(&en_lock);
    return 0;
}
int en_sweep_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_SWEEP) return 0;
    const MSweep *w = (const MSweep *)m->d;
    uint64_t me = coop_ctr_me();
    if (m->len != (int)sizeof *w || w->which >= 5 || !w->hash) return 1;
    for (int i = 0; i < EN_N; i++) {
        if (!en_tab[i].used || !enid_eq(en_tab[i].id, w->id) || en_tab[i].owner == me || en_tab[i].cell < 0) continue;
        int put = 0;
        for (int k = 0; k < SWQ && !put; k++) {
            int z = 0;
            if (!atomic_compare_exchange_strong(&swq[k].cell, &z, -1)) continue;
            swq[k].hash = w->hash, swq[k].which = w->which, swq[k].seq = atomic_fetch_add(&sw_seq, 1);
            atomic_store(&swq[k].cell, en_tab[i].cell + 1);
            put = 1;
        }
        if (!put) atomic_fetch_add(&n_sw_drop, 1);
    }
    return 1;
}
// (a record of the copy's sweep-out table by its hash: the table at +0x28, capacity +0x34, records of 0x58 keyed at +0;
// state +0x3d, request bits +0x3b [read: R20 2]) 0: none
static uint64_t sw_rec(uint64_t comp, uint32_t h) {
    uint64_t arr = comp ? coop_rd_ptr(comp + 0x28) : 0;
    uint32_t cap = 0;
    if (!arr || !coop_rd(comp + 0x34, &cap, 4) || !cap || cap >= 4096) return 0;
    for (uint32_t j = 0, at = h % cap; j < cap; j++, at = (at + 1) % cap) {
        uint32_t key = 0;
        if (!coop_rd(arr + (uint64_t)at * 0x58, &key, 4) || !key) return 0;
        if (key == h) return arr + (uint64_t)at * 0x58;
    }
    return 0;
}
static void sw_force_end(Cpu *c, uint64_t actor, uint64_t comp, int cell, int k, const char *why) {
    static __thread uint32_t h;
    h = sw_open[cell].hash[k];
    tl_sw_ours = 1;
    coop_guest_call(c, MOD_MAIN_BASE + sw_fn[4], comp, (uint64_t)(uintptr_t)&h, 0, 0);
    tl_sw_ours = 0;
    sw_open[cell].hash[k] = 0;
    atomic_fetch_add(&n_sw_forced, 1);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: sweep: the copy %llx's sweep-out %08x ended here (%s)", (unsigned long long)actor, h, why);
}
// (the enemy's cell, whenever its pre-calc runs, any role) a set its copy started and left open is ended: at once when it
// is no longer a copy here, after SW_HOLD_NS while it is
void en_sweep_guard(Cpu *c, uint64_t actor, EnCell *m) {
    int cell = (int)(m - en_map) & 4095;
    uint32_t agen = atomic_load_explicit(&m->gen, memory_order_relaxed);   // (by generation too: an actor made at a freed one's address takes its cell)
    if (sw_open[cell].actor != actor || sw_open[cell].gen != agen) { memset(&sw_open[cell], 0, sizeof sw_open[cell]); sw_open[cell].actor = actor, sw_open[cell].gen = agen; return; }
    uint64_t comp = coop_rd_ptr(en_comps(actor) + 0x4a0), now = plat_now_ns();
    int copy = atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY;
    for (int k = 0; comp && k < 4; k++) {
        if (!sw_open[cell].hash[k]) continue;
        uint64_t r = sw_rec(comp, sw_open[cell].hash[k]);
        uint8_t st = 0;
        if (r) coop_rd(r + 0x3d, &st, 1);
        if (r && (int8_t)st != sw_open[cell].st[k]) {   // (each change of its state: 0 off, then the no-hit and push-out states)
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 120) rt_log("coop: en: sweep: the copy %llx's sweep-out %08x: state %d -> %d", (unsigned long long)actor, sw_open[cell].hash[k], sw_open[cell].st[k], (int)st);
            sw_open[cell].st[k] = (int8_t)st;
        }
        if (r && st == 0 && now - sw_open[cell].ns[k] > 100000000ull) { sw_open[cell].hash[k] = 0; continue; }   // (ended by itself)
        if (!copy) { sw_force_end(c, actor, comp, cell, k, "no longer a copy here"); continue; }
        int on = 0;   // (its owner's set on, as last stated)
        for (int j = 0; (m->show_swn & 0x80) && j < (m->show_swn & 7) && j < 4; j++) on |= m->show_swh[j] == sw_open[cell].hash[k];
        if (on || !(m->show_swn & 0x80)) sw_open[cell].off_ns[k] = 0;
        else if (!sw_open[cell].off_ns[k]) sw_open[cell].off_ns[k] = now;
        else if (now - sw_open[cell].off_ns[k] > SW_GRACE_NS) sw_force_end(c, actor, comp, cell, k, "its owner's off for 0.5 s");
    }
}
// The copy's pre-calc: its owner's requests, each made once, in the order they came
void en_sweep_precalc(Cpu *c, uint64_t actor, EnCell *m) {
    if (!sweep_on()) return;
    int cell = (int)(m - en_map) + 1, c4 = (int)(m - en_map) & 4095;
    uint64_t comp = coop_rd_ptr(en_comps(actor) + 0x4a0);
    for (;;) {   // (oldest first)
        int best = -1;
        for (int k = 0; k < SWQ; k++)
            if (atomic_load_explicit(&swq[k].cell, memory_order_acquire) == cell && (best < 0 || (int32_t)(swq[k].seq - swq[best].seq) < 0)) best = k;
        if (best < 0) break;
        static __thread uint32_t h;
        h = swq[best].hash;
        int which = swq[best].which;
        atomic_store(&swq[best].cell, 0);
        if (!comp || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY) { atomic_fetch_add(&n_sw_drop, 1); continue; }
        uint64_t r = sw_rec(comp, h);
        if (!r) { atomic_fetch_add(&n_sw_unknown, 1); continue; }   // (a set this copy has not: another game's number)
        tl_sw_ours = 1;
        coop_guest_call(c, MOD_MAIN_BASE + sw_fn[which], comp, (uint64_t)(uintptr_t)&h, 0, 0);
        tl_sw_ours = 0;
        uint8_t st = 0xff, bits = 0;
        coop_rd(r + 0x3d, &st, 1), coop_rd(r + 0x3b, &bits, 1);
        {   // (a start opens the set for en_sweep_guard; an end keeps it watched until it is off)
            int k = -1, fr = -1;
            for (int j = 0; j < 4 && k < 0; j++) { if (sw_open[c4].hash[j] == h) k = j; else if (fr < 0 && !sw_open[c4].hash[j]) fr = j; }
            if (k < 0) k = fr;
            if (k >= 0) {
                if (k == fr) sw_open[c4].st[k] = (int8_t)st;
                sw_open[c4].hash[k] = h, sw_open[c4].ns[k] = plat_now_ns(), sw_open[c4].off_ns[k] = 0;
            }
        }
        if (atomic_fetch_add(&n_sw_made, 1) < 60)
            rt_log("coop: en: sweep: the copy %llx makes its owner's request %d of its sweep-out %08x: its record's state %d, requests %02x", (unsigned long long)actor, which, h, st == 0xff ? -1 : (int)st, bits);
    }
    static uint64_t said_ns;
    uint64_t now = plat_now_ns();
    if (now - said_ns > 10000000000ull && (atomic_load(&n_sw_told) || atomic_load(&n_sw_made))) {
        said_ns = now;
        rt_log("coop: en: sweep: %d requests told to copies, %d made on copies, %d dropped (queue full or no copy), %d of a set the copy has not, %d sets ended here",
               atomic_load(&n_sw_told), atomic_load(&n_sw_made), atomic_load(&n_sw_drop), atomic_load(&n_sw_unknown), atomic_load(&n_sw_forced));
    }
}

// (the owner's state) its sweep-out sets that are on, up to four (the Evermean only, as the requests)
void en_sweep_state(uint64_t actor, const char *name, EnState *s) {
    s->swn = 0;
    if (!sweep_on() || strncmp(name, "Enemy_Treant", 12)) return;
    uint64_t comp = coop_rd_ptr(en_comps(actor) + 0x4a0), arr = comp ? coop_rd_ptr(comp + 0x28) : 0;
    uint32_t cap = 0;
    if (!arr || !coop_rd(comp + 0x34, &cap, 4) || !cap || cap >= 4096) return;
    int n = 0;
    for (uint32_t j = 0; j < cap && n < 4; j++) {
        uint32_t key = 0;
        uint8_t st = 0;
        if (!coop_rd(arr + (uint64_t)j * 0x58, &key, 4) || !key || !coop_rd(arr + (uint64_t)j * 0x58 + 0x3d, &st, 1) || !st) continue;
        s->swh[n++] = key;
    }
    s->swn = (uint8_t)(0x80 | n);
}
