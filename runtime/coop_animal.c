// Co-op animals: how often the game that runs a horse or an animal states it (docs/coop/history/PLAN.md "Animals: one world",
// the design's item 6 and the lead's rule of 2026-11-23; docs/coop/enemy-sync.md "Horses and land animals").
//
// A horse or an animal is an entry of the enemy sync (coop_mount.c), whose STATE goes every frame while a Link is
// within 40 m or the enemy moved (coop_enemy_copy.c en_copy_phase0). A STATE is about 220 bytes (the median of the
// "en: sent" lines, build/gate-c2 and rider3) and an animal's MOUNT goes with it, so 99 placed animals within 40 m of
// a Link (the densest place, research horses/H1) would be over 2 MB/s. So an animal's STATE goes by its distance to
// the nearest Link of another game across the ground, the one that sees its copy:
//   within 45 m every frame, within 60 m every third frame, within 120 m every twelfth, else once a second;
// one standing still beyond 40 m once a second, after one state at its stop (coop_an_due); and for the 3 frames after
// a change, as an enemy's (send_burst).
// (The PLAN's design had every frame within 20 m and every third within 50 m. In the first judged wolf run the copies
// 20 to 40 m from their game's Link, stated every third frame, had their clips held or jumped in 5 to 7 % of their
// steps and their command the same in 71 to 93 % of their frames: between two sparse states a copy's clip runs on at
// its pace and is caught up when the next comes. An enemy is stated every frame within 40 m, and the copies a player
// looks at are within it: build/survey-animals Animals_Wolves, 2026-11-23, the lead's word.)
// All the animals' sends share one budget, 80 KB/s. Once a frame the owned animals are
// put in order: first the kept ones, which never drop (within 40 m, aiming at a Link: its brain's target names a
// player, or in a battle verb: EnemyDiscovered 6, Hunt 10, LandBattle 12, GiveOrders 22, research animals/C's enum;
// or ridden; a near one standing idle at every third frame), then the rest nearest first. Each one's cost at its tier (the bytes it sent per send lately and its
// MOUNT, times its sends a second) is added up; one past the budget drops tiers until it fits, down to once a second.
// So the budget cuts the farthest first, and the kept ones stay at their tier even past it. The enemies' sends are not
// charged to it. With TOTK_COOP_DEBUG=1 each game logs, once a second, its animals' bytes and every animal's tier
// (check.py reads both).
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coop_math.h"
#include "cfg.h"
#include "coop_enemy.h"
#include "coop_enemy_hit.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_animal.h"
#include "coop_ctr.h"
#include "coop_enemy_copy.h"
#include "coop_mount.h"
#include "coop_players.h"
#include "coop_spawn_sync.h"


static const uint8_t period[4] = {1, 3, 12, 0};       // frames between sends by tier (0: once a second)
// (every frame to 45 m, not 40: the distance was 3D to the other Link's reported place (across the ground since
// 2026-12-18, nearest_sq), and a copy is judged and seen within 40 m of it on the ground, so a deer running outward was on every third frame while still judged, its copy's
// acceleration spiking at 39 to 42 m: two fleeing deer's stutter fails in the fourth deer run,
// build/survey-animals-r4-Animals_Deer)
static const float tier_m[3] = {45.f, 60.f, 120.f};   // a tier's outer distance
static uint8_t tier[EN_N], base_t[EN_N], kept[EN_N], idle_near[EN_N], flee_half[EN_N];   // (idle_near: within 40 m, put to every third frame by the idle rule; flee_half: the 30 Hz test below)
static float dist_m[EN_N];
static float est[EN_N];                               // the entry's bytes per STATE lately (0: none sent yet)
static float est_flock[EN_N];                         // a bird swarm's members' bytes sent with its STATE lately (coop_an_flock_sent)
static uint32_t sec_states, sec_bytes, sec_down, sec_half;
// Per entry over the last second: its worst (highest) tier, its base tier then, whether it was kept, and its nearest.
static uint8_t s_tier[EN_N], s_base[EN_N], s_kept[EN_N], s_seen[EN_N];
static float s_dist[EN_N];

#define AN_BUDGET_BPS (80u * 1024u)   // the animals' send budget, bytes a second

// Kept at its tier whatever the budget: aiming at a Link, in a battle verb, or ridden.
static int keep_of(const En *e) {
    uint8_t v = e->cur.verb;
    return e->cur.tgt != 0 || v == 6 || v == 10 || v == 12 || v == 22 || coop_mount_keep(e);
}

typedef struct { int16_t i; uint8_t keep; float d; } Rank;
static int by_rank(const void *a, const void *b) {
    const Rank *x = a, *y = b;
    if (x->keep != y->keep) return x->keep ? -1 : 1;
    return x->d < y->d ? -1 : x->d > y->d;
}
static double cost_of(int i, int t, double mb) {
    // (a MOUNT is a horse's or an animal's alone, at most every third and sixth frame: coop_mount.c. Charged with every STATE
    // of an insect, which sends none, eleven flies under 45 m were planned at 95 KB and sent 45, and the next one, over 45 m
    // and so not kept, went once a second: its copy stood and jumped 0.57 m, build/run2-1130/Treant_D be51ba28, 36225 to 36231)
    // (one a player or an enemy rides sends it with every STATE, coop_mount_owner: an enemy's was charged at 20 a second, 6 KB
    // a second short of what a horse at every frame sends)
    double per = (est[i] > 0 ? est[i] : 220.f) + est_flock[i];
    int p = t == 0 && flee_half[i] ? 2 : period[t], k = en_tab[i].kind;
    double rate = p ? 60.0 / p : 1.0, most = k == KIND_HORSE ? 20 : k == KIND_ANIMAL ? 10 : 0;
    return per * rate + mb * (rate < most || (most > 0 && (coop_mount_has_rider(i) || coop_mount_enemy_rider(i))) ? rate : most);
}
// Once a frame, before the owner's pass (en_copy_phase0, under en_lock): each owned animal's tier.
static void left_phase0(void);
static void catch_phase0(void);
static void orphans(void);
// The Links' places as phase 0 last read them (this game's and the others'), for the insects' admission
// (coop_an_near_link, any thread): a torn read gives a place a frame old.
static float link_pts[COOP_MAX_PLAYERS + 1][3];
// The squared distance from p to the nearest of n places across the ground (1e30 none): the metric of an animal's
// shown range (its row's DisplayRadiusDistanceType, EuclideanXZ for every Animal_ row [read: docs/coop/facts/engine.md
// 4.3]), by which the other game has its copy at all. Measured in 3D, a squirrel 143 m below both Links on their sky
// island, 23 to 44 m from them across the ground, went once a second (tier 3 "@163" in its owner's tiers lines); its
// copy, shown and judged there, held each state a second, its clip stood up to 42 frames while its owner's ran and ran
// 13 units past its owner's end, lag 390 ms (build/survey-2026-12-18/Zonau_Robot, Animal_Squirrel_A db4dad02).
static float nearest_sq(const float (*pts)[3], int n, const float p[3]) {
    float best = 1e30f;
    for (int k = 0; k < n; k++) {
        float dx = pts[k][0] - p[0], dz = pts[k][2] - p[2], q = dx * dx + dz * dz;
        if (q < best) best = q;
    }
    return best;
}
static _Atomic int link_n;
static _Atomic uint32_t n_ins_far, n_ins_in;
int coop_an_near_link(const float p[3], float r) {
    int n = atomic_load_explicit(&link_n, memory_order_acquire);
    for (int k = 0; k < n && k <= COOP_MAX_PLAYERS; k++) {
        float dx = link_pts[k][0] - p[0], dy = link_pts[k][1] - p[1], dz = link_pts[k][2] - p[2];
        if (dx * dx + dy * dy + dz * dz <= r * r) return 1;
    }
    return 0;
}
void coop_an_insect_seen(int in) { atomic_fetch_add_explicit(in ? &n_ins_in : &n_ins_far, 1, memory_order_relaxed); }   // (coop_enemy.c)
void coop_an_plan(void) {
    {   // (the Links' places for the insects' admission)
        float lp2[COOP_MAX_PLAYERS + 1][3];
        int n = coop_player_positions(lp2, COOP_MAX_PLAYERS);
        uint64_t link = coop_player_actor();
        if (n < 0) n = 0;
        if (link && coop_rd(link + COOP_ACTOR_POS, lp2[n], 12)) n++;
        memcpy(link_pts, lp2, sizeof lp2);
        atomic_store_explicit(&link_n, n, memory_order_release);
    }
    left_phase0();   // (an animal its own AI deleted here: ENM_AN_LEFT, below)
    catch_phase0();  // (a copy this game's Link caught: ENM_AN_CATCH, below)
    { static uint32_t last; uint32_t f = coop_sess_frame_no(); if (f - last >= 60) last = f, orphans(); }   // (once a second: below)
    float lp[COOP_MAX_PLAYERS][3];
    int nl = coop_player_positions(lp, COOP_MAX_PLAYERS);   // (the other games' Links only)
    uint64_t me = coop_ctr_me();
    static Rank r[EN_N];
    int n = 0;
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->owner != me || e->cell < 0 || !en_kind_animal(e->kind)) continue;
        float d = sqrtf(nearest_sq(lp, nl, e->pose));
        int t = 3;
        for (int j = 0; j < 3; j++) if (d < tier_m[j]) { t = j; break; }
        // (one a player's Link rides goes every frame however far the other Links are: its rider's stand-in sits on its
        // copy's seat bone in every other game, and that stand-in comes every frame. B's horse ridden 96 to 147 m from
        // A's Link went every twelfth frame, then once a second, and A's copy held a state 1.7 m behind and stood while
        // its owner ran on, up to 10 m off, its rider with it (build/survey-horse-mount4, 69019 to 69028; the path's
        // p95 0.20 m of build/survey-horse-mount3 the same: every third and twelfth frame at 45 to 104 m). coop_mount.c coop_mount_has_rider)
        if (coop_mount_has_rider(i)) t = 0;
        // (one an enemy rides goes at least every third frame: its rider, stated by the enemy sync near every frame at
        // any distance, sits on the copy's seat in the other game. A Stal horse ridden 120 to 135 m from the other Link
        // went once a second, its copy held a state up to 1 s old and was 8.96 m off its owner for 76 s while its Stal
        // Bokoblin rider's copy took 50 states a second (build/night-moves/Bokoblin_D, GameRomHorseBone_AllDay 264c4195,
        // "3/3k@120" in its owner's tiers). Not every frame: four ridden horses at every frame would pass the budget.)
        if (t > 1 && coop_mount_enemy_rider(i)) t = 1;
        int busy = keep_of(e), keep = t == 0 || busy;
        // (a near one standing idle: brain verb None 0, Wait 1, Eat 9 or Wander 18 (research animals/C's enum), no
        // target, under 0.3 m/s: every third frame, still kept. A standing clip runs on smoothly between its states,
        // and a command change sends at once (send_burst). One that walks, flees, fights or is ridden keeps every
        // frame: the copies stated every third frame within 40 m stuttered while they moved, the first judged wolf run.
        // The lead's word of 2026-11-23: a kept animal's 11 KB/s was too much)
        idle_near[i] = 0, flee_half[i] = 0;
        // (30 Hz: a near one that only moves, no target, no battle verb, not
        // ridden, goes every second frame, its copy carrying on along its velocity between them (coop_enemy_copy.c, the
        // animals' carry). The lead's second pass of the bytes, 2026-11-23: the six fleeing deer of game B were still
        // 47 KB/s at every frame, build/survey-animals-r8-Animals_Deer. Judged at the deer place before it was made the
        // default, build/survey-animals-r10-Animals_Deer against r9b: about 30 states a second for each fleeing deer
        // in place of 60, its busiest second 6.8 KB an animal in place of 12.4; lag fitted at 82 to 83 ms (84 to 88
        // at every frame), stutter 0.42x to 1.03x, gait alike 96 %)
        if (t == 0 && !busy) flee_half[i] = 1;
        if (t == 0 && !busy) {
            uint8_t v = e->cur.verb;
            const float *vel = e->cur.s.vel;
            if ((v == 0 || v == 1 || v == 9 || v == 18) && vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2] < 0.09f) t = 1, idle_near[i] = 1, flee_half[i] = 0;
        }
        r[n].i = (int16_t)i, r[n].keep = (uint8_t)keep, r[n].d = d, n++;
        base_t[i] = (uint8_t)t, kept[i] = (uint8_t)keep, dist_m[i] = d;
    }
    qsort(r, (size_t)n, sizeof *r, by_rank);
    double used = 0, budget = AN_BUDGET_BPS, mb = coop_mount_msg_bytes();
    for (int k = 0; k < n; k++) {
        int i = r[k].i, t = base_t[i];
        double cost = cost_of(i, t, mb);
        // (one that moves over 1 m/s goes no lower than every twelfth frame, 0.2 s, which its copy's carry covers: cut to
        // once a second, a deer fleeing at 11 m/s past 40 m of the other Link left its copy holding a state up to 2 s
        // old, 22 m off, while five kept deer filled the budget, build/survey-animals-Animals_Deer)
        const float *vel = en_tab[i].cur.s.vel;
        int floor_t = vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2] > 1.f ? 2 : 3;
        if (!r[k].keep)
            while (used + cost > budget && t < floor_t) t++, cost = cost_of(i, t, mb);
        used += cost, tier[i] = (uint8_t)t;
        if (t != base_t[i]) sec_down++;
        // (the worst frame's base, distance and kept flag together: ORed over the second, an idle one kept at one frame
        // read as a kept one dropped at the next, when it walked and was not, build/survey-animals-Animals_Deer)
        if (!s_seen[i] || t > s_tier[i]) s_tier[i] = (uint8_t)t, s_base[i] = base_t[i], s_dist[i] = dist_m[i], s_kept[i] = kept[i];
        s_seen[i] = 1;
    }
}
// The last STATE sent of each owned animal: what its copy runs on from (coop_an_sent; run_off).
static float sent_pos[EN_N][3], sent_vel[EN_N][3];
static int64_t sent_st_ns[EN_N];
static uint8_t dr_now[EN_N];   // (this frame's send is run_off's (1) or a stop's (2): counted in the second's line)
static uint8_t dr_sec[EN_N];   // (each animal's run_off sends this second, against RUNOFF_PER_S)
// A stop's state goes again on the tier's next frames: STATE is sent unreliable, and once one with a velocity of about 0
// is sent the stop test below (the last velocity sent still moving) no longer holds, so a lost stop left the copy on its
// last moving state, run on 0.25 s and then held, until the once-a-second state (a review of 2026-12-18). stop_left:
// how many more standing states of the stop go, set by coop_an_sent when a standing state follows a moving one, by
// whichever rule sent it, and spent by each standing state sent after.
#define STOP_AGAIN 2
static uint8_t stop_left[EN_N];
static uint32_t sec_dr, sec_dr_held, sec_stop;
// At most this many run_off sends of one animal a second, and none once the animals' bytes this second (sec_bytes,
// each send's own and its MOUNT's) are at the budget the tiers were planned to (AN_BUDGET_BPS): the tiers' plan charges
// each animal its tier's period only, and a send this rule adds comes on top. Replayed on the move tour records of
// 2026-11-26 (build/night-moves, every owned animal of both games, per frame, coop_an_due's rule), the rule added 0 to
// 30 % to the animals' states (Bokoblin A 23.6 to 28.0 a second, Lizalfos A 26.9 to 33.1) and no animal went over its
// tier's rate by more than 3 a second; the cap bounds the cases the records did not have: a carried animal, a flock's
// turn, a velocity of 0 while it moves (each frame off by over 5 cm). Counted in the second's line as held.
#define RUNOFF_PER_S 10
// How far the copy's run-on may stray before its owner states it again. 10 cm left two of the night records' insect
// copies at 1.46 and 1.47 times their owners' acceleration
// against the 1.5 the checker allows, 5 cm at 1.32 and 1.43 (the records' run-ons put back to their owners' path
// within it, judged by check.py).
#define RUN_OFF_M 0.05f
// Whether the copy's place now, by its own rule from the last state sent (coop_enemy_copy.c pass 2: on along that
// state's velocity while it is over 0.1 m/s, for up to 0.25 s, then held at the state's place), is over RUN_OFF_M
// from this frame's.
static int run_off(const En *e, int i) {
    float lim = RUN_OFF_M;
    double g = (double)(e->cur.s.ns - sent_st_ns[i]) / 1e9;
    const float *p = sent_pos[i], *v = sent_vel[i];
    float sp2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2], q2 = 0;
    int on = g > 0 && g <= 0.25 && sp2 > 0.01f;
    for (int k = 0; k < 3; k++) {
        float d = e->cur.s.pos[k] - (p[k] + (on ? v[k] * (float)g : 0.f));
        q2 += d * d;
    }
    return q2 > lim * lim;
}
// Whether an owned animal's STATE goes this frame (in place of the enemies' rule). d2: how far it moved since its last
// read (squared): one standing beyond 40 m goes once a second.
int coop_an_due(const En *e, uint32_t frame, uint64_t now, float d2) {
    int i = (int)(e - en_tab);
    if (e->send_burst || !e->sent_ns || now - e->sent_ns >= SEC) return 1;
    uint8_t t = tier[i] & 3, p = t == 0 && flee_half[i] ? 2 : period[t];
    // The copy's own guess off: stated as soon as what its copy shows from the last state sent, run on along that state's
    // velocity for up to 0.25 s and held at its place after (coop_enemy_copy.c pass 2, the animals' carry), is more than
    // RUN_OFF_M from where it is now. Between two states 3 or 12 frames apart, or across a stop the rule below skips,
    // the copy ran on along a velocity its owner had left and was put back when the next state came: an Insect_H's hop
    // stated every twelfth frame 60 m from the other Link ran on upward 0.28 m past its top and dropped back in one frame,
    // and all of the top 20 acceleration spikes of its copy ended such a run-on (build/beh-night-golem-arm-bomb,
    // a4e5a691 run by A, stutter 2.19x; d980f5c3 run by B 1.54x, e1de3b2f in beh-night-bokoblin-shield-only 1.92x).
    // One state at each turn or stop: the copy's place stays within that distance of its owner's path, whatever the
    // tier. Not beyond 120 m of every other Link or when the budget put it to once a second (tier 3).
    if (t < 3 && sent_st_ns[i] && run_off(e, i)) {
        if (dr_sec[i] < RUNOFF_PER_S && sec_bytes < AN_BUDGET_BPS) return dr_sec[i]++, dr_now[i] = 1, 1;
        sec_dr_held++;
    }
    dr_now[i] = 0;
    // Its stop, stated once: one that stands while the last state sent still moved (over 0.1 m/s, the copy's own test)
    // keeps its tier's next frame, which the standing rule below skipped, and goes there with its velocity of about 0:
    // within 2 frames at every third frame, 11 at every twelfth (0.18 s), before its copy's hold at 0.25 s. Without it
    // nothing went until a second after the last state, and the copy, its newest state still moving, ran on along that
    // velocity for 0.25 s, then held its place and its clips (coop_enemy_copy.c pass 2, "hold") while its owner's clip
    // ran on, and caught up at the next state. A fish darts a few centimetres and rests, under RUN_OFF_M; in the enemy
    // tour's Gloom places it swam about the 45 m line (41 to 50 m from the copy's Link in the seconds its copy held, by
    // the record's once-a-second places; tier 1 in its owner's "an: tiers" lines): its copy's swim clip stood 0.3 to
    // 0.75 s after each dart and jumped about 20 units, and its place stepped back from the run-on at each hold, about
    // half its acceleration's squared sum (build/survey-2026-12-18 Gloom, Gloom-hands, Gloom-hold: Animal_Fish_L and
    // Animal_Fish_A, phase p95 0.18 to 0.60 s, stutter up to 1.82x; 1.02 to 1.19x without the samples within 50 ms of
    // a hold's start). The wolf of the sixth wolf run (below) was the same fault, mended for a near idle one alone.
    // Only on the tier's own frames, which its cost already counts, and not from run_off's cap: one its game moves in
    // steps (one frame in 3 to 7) stands between them, and a stop at each such frame used up the cap that the run-offs
    // of a real stop then needed (the review of 2026-12-18). And on the STOP_AGAIN tier frames after it while it still
    // stands (stop_left), on the same frames and from the same cost.
    int stop = 0;
    if (t && t < 3 && d2 <= 1e-6f && sent_st_ns[i]) {
        const float *sv = sent_vel[i], *v = e->cur.s.vel;
        stop = (sv[0] * sv[0] + sv[1] * sv[1] + sv[2] * sv[2] > 0.01f || stop_left[i]) && v[0] * v[0] + v[1] * v[1] + v[2] * v[2] <= 0.01f;
    }
    // (one standing still goes once a second only by its distance: a near one put to every third frame by the idle rule
    // goes every third frame. With both, a wolf that stopped near the other Link went once a second, and its copy, its
    // last state still moving, held its clip 0.7 s while its owner's Wait ran on: 41 of the 60 held or jumped steps of
    // one wolf's copy in the sixth wolf run, build/survey-animals-w6)
    if (t && d2 <= 1e-6f && !idle_near[i] && !stop) return 0;
    int go = p && !((frame + (uint32_t)i) % p);
    if (go && stop && !idle_near[i]) dr_now[i] = 2;
    return go;
}
// What one send of an animal's STATE cost (its MOUNT is counted by coop_mount.c).
void coop_an_sent(const En *e, uint32_t bytes) {
    int i = (int)(e - en_tab);
    est[i] = est[i] > 0 ? 0.9f * est[i] + 0.1f * (float)bytes : (float)bytes;
    sec_states++, sec_bytes += bytes, sec_half += flee_half[i], sec_dr += dr_now[i] == 1, sec_stop += dr_now[i] == 2, dr_now[i] = 0;
    {   // (a stop's repeats: stop_left)
        const float *sv = sent_vel[i], *v = e->cur.s.vel;
        int was = sent_st_ns[i] && sv[0] * sv[0] + sv[1] * sv[1] + sv[2] * sv[2] > 0.01f, still = v[0] * v[0] + v[1] * v[1] + v[2] * v[2] <= 0.01f;
        stop_left[i] = !still ? 0 : was ? STOP_AGAIN : stop_left[i] ? (uint8_t)(stop_left[i] - 1) : 0;
    }
    memcpy(sent_pos[i], e->cur.s.pos, 12), memcpy(sent_vel[i], e->cur.s.vel, 12), sent_st_ns[i] = e->cur.s.ns;   // (what the copy now runs on from: run_off)
}
void coop_an_mount_sent(uint32_t bytes) { sec_bytes += bytes; }
// A bird swarm's members, sent with its STATE (coop_enemy_flock.c en_flock_owner): charged beside it, so its tier's cost
// counts both.
void coop_an_flock_sent(const En *e, uint32_t bytes) {
    int i = (int)(e - en_tab);
    if (i < 0 || i >= EN_N) return;
    est_flock[i] = est_flock[i] > 0 ? 0.9f * est_flock[i] + 0.1f * (float)bytes : (float)bytes;
    sec_bytes += bytes;
}
void coop_an_forget(int i) { if (i >= 0 && i < EN_N) est[i] = 0, est_flock[i] = 0, tier[i] = 0, s_seen[i] = 0, sent_st_ns[i] = 0, dr_now[i] = 0, dr_sec[i] = 0, stop_left[i] = 0; }   // (leave[] is checked by id and epoch)
// Once a second, the record (with TOTK_COOP_DEBUG=1): the animals' bytes against the budget, and each animal's worst
// tier in the second with its base tier, its distance then and "k" when kept (check.py: a kept or near one never
// dropped). The tiers go 40 to a line, by the entry's state key.
static _Atomic uint32_t drv_n[5];   // (coop_an_driver_hook: not run, run for an event, run as named, every call, passed as no copy of a stated command)
static _Atomic uint32_t n_catch_seen, n_catch_sent, n_catch_ended, n_catch_late, n_caught_own, n_horse_left, n_terror, n_terror_noem;
static uint32_t down10, states10, bytes10;   // (the budget's drops and the animals' sends over the last ten seconds: "an: small")
void coop_an_second(void) {
    down10 += sec_down, states10 += sec_states, bytes10 += sec_bytes;
    {   // (the catches of birds and fish, and how many of them the table holds now)
        uint32_t a = atomic_exchange(&n_catch_seen, 0), b = atomic_exchange(&n_catch_sent, 0), c = atomic_exchange(&n_catch_ended, 0),
                 d = atomic_exchange(&n_catch_late, 0), o = atomic_exchange(&n_caught_own, 0);
        if (a || b || c || d || o)
            rt_log("coop: an: catch: %u of a copy here (%u told its owner), %u of this game's own animals (its death goes as any), %u ended here at another game's word, %u words late (not run here now)", a, b, o, c, d);
        uint32_t tr = atomic_exchange(&n_terror, 0), tn = atomic_exchange(&n_terror_noem, 0);
        int at_other = 0, at_me = 0;   // (the animals this game runs whose target slot names a player: its stand-in, or this Link)
        {
            uint64_t me = coop_ctr_me();
            uint8_t mine = (uint8_t)(1 + coop_net_id());
            for (int i = 0; i < EN_N; i++) {
                const En *e = &en_tab[i];
                if (!e->used || e->owner != me || !en_kind_animal(e->kind) || !e->cur.tgt || e->cur.tgt == 0xff) continue;
                if (e->cur.tgt == mine) at_me++; else at_other++;
            }
        }
        if (tr || tn || at_other) rt_log("coop: an: terror: %u given off by the other players' stand-ins in the last second, %u not (no emitter); animals run here targeting another player's stand-in now %d, this game's Link %d", tr, tn, at_other, at_me);
        uint32_t hl = atomic_exchange(&n_horse_left, 0);
        if (hl) rt_log("coop: an: left: %u horses the owned-horse manager removed here (a stable's register-and-leave, a put-away), ended in every game", hl);
        static uint32_t quiet;
        if (quiet++ % 10 == 0) {
            int own = 0, copy = 0;
            uint64_t me = coop_ctr_me();
            for (int i = 0; i < EN_N; i++)
                if (en_tab[i].used && en_tab[i].kind == KIND_SMALL) { if (en_tab[i].owner == me) own++; else copy++; }
            rt_log("coop: an: small: %d birds, fish, insects and bird swarms run here, %d copies of another game's (table %d entries); all animals over 10 s: %u states, %u KB a second of the %u KB budget, %u frames of one dropped a tier by it; insects: %u taken in near a Link, %u asks far from every Link (asked again in half a second)",
                   own, copy, EN_N, states10, bytes10 / 10240u, AN_BUDGET_BPS / 1024u, down10, atomic_exchange(&n_ins_in, 0), atomic_exchange(&n_ins_far, 0));
            down10 = states10 = bytes10 = 0;
        }
    }
    {   // (how often the quadruped copies' driver test acted, by reason: a fix's own count, the test-run rules' rule 10)
        uint32_t k0 = atomic_exchange(&drv_n[0], 0), k1 = atomic_exchange(&drv_n[1], 0), k2 = atomic_exchange(&drv_n[2], 0), k3 = atomic_exchange(&drv_n[3], 0), k4 = atomic_exchange(&drv_n[4], 0);
        static uint32_t quiet;
        if ((k3 || quiet++ % 10 == 0) && coop_debug())
            rt_log("coop: an: driver: %u calls in the last second: %u not run (its name not its owner's command), %u run for an event, %u run as its name is its owner's, %u run as no copy with a stated command", k3, k0, k1, k2, k4);
    }
    if (coop_debug()) {
        int n = 0;
        for (int i = 0; i < EN_N; i++) n += s_seen[i];
        if (n || sec_states)
            rt_log("coop: an: sent: %u states, %u bytes with their MOUNTs in the last second (to each peer); budget %u; %d animals run here, %u frames of one dropped a tier, %u states at 30 Hz (moving, no target), %u as the copy's run-on strayed (run_off; %u frames of one held by its cap or the budget), %u at a stop (its last state moving)",
                   sec_states, sec_bytes, AN_BUDGET_BPS, n, sec_down, sec_half, sec_dr, sec_dr_held, sec_stop);
        char line[1400];
        int lo = 0, in_line = 0;
        for (int i = 0; i <= EN_N; i++) {
            if (i < EN_N && s_seen[i] && en_tab[i].used) {
                lo += snprintf(line + lo, sizeof line - lo, " %016llx:%u/%u%s@%.0f", (unsigned long long)en_state_key(en_tab[i].id), s_tier[i], s_base[i],
                               s_kept[i] ? "k" : "", s_dist[i] < 1e6f ? s_dist[i] : 1e6f);
                in_line++;
            }
            if (in_line && (in_line == 40 || i == EN_N)) rt_log("coop: an: tiers (worst/base, k kept, @ metres to another Link):%s", line), lo = 0, in_line = 0;
        }
    }
    memset(s_seen, 0, sizeof s_seen), memset(s_kept, 0, sizeof s_kept);
    sec_states = sec_bytes = sec_down = sec_half = sec_dr = sec_dr_held = sec_stop = 0;
    memset(dr_sec, 0, sizeof dr_sec);
}

// ---- Leaving without dying (message 104, ENM_AN_LEFT; history/PLAN.md "Animals: one world", design item 3) ----------------------
// A fled animal is destroyed by its own AI, not unloaded: at the end of its escape time the node
// OneShotGenericDeleteThisActor asks main+0x63b6b0(actor, 0) (return main+0x2534c7c, its fade form; main+0x2534c98
// without), and the far form OneShotGenericFarDeleteThisActor asks reason 3 (returns main+0x2534d34, 0x2534d50), which
// leaves the actor a pre-actor (a Kokko's InterruptDie, a domestic animal's last resort) [read: research animals/C 1a,
// 1b]. Before this, the game that ran it offered the entry ("this game's actor is gone"), another game took it over,
// and that game's animal stood on alone until its own AI deleted it too: a rupee rabbit missing in one game for 3 s, 7 m
// from its Link (build/survey-animals, Animals_Wolves, 2026-11-23). Now the owner's game ends the entry:
// - reason 0, a placed animal: tombed for the life, as a death is, so no game's placement makes it again;
// - any: ENM_AN_LEFT to every game, whose copy is put away (deleted, its placement's dead call only for a placed one
//   left with reason 0), and the entry is freed everywhere with no rest record, so no game claims it again.
// Only the game that runs the animal states it (checked where it is received: coop_an_msg).
#define AN_LEFT_Q 16
// (a place's actor with its delete's reason in the top byte, one word: kept apart, a reader between the two stores took
// the reason of the place's delete before, history/PLAN.md A3. A guest address stays under 2^56)
#define LEFT_OF(actor, why) ((actor) | (uint64_t)((why) & 0xff) << 56)
static _Atomic uint64_t left_q[AN_LEFT_Q];
// (coop_life.c, the delete request and its deferring form, any thread) 1: it was an AI node's own delete of an
// animal: noted for phase 0; the delete goes on.

int coop_an_ai_delete(uint64_t actor, uint64_t reason, uint64_t ret_off) {
    if (actor <= 0x10000) return 0;
    // A horse the owned-horse manager removes, by its delete of reason 8: a wild horse registered and left at a stable
    // (IsLeaveRegisterHorse), the owned horse put away when another is taken out or entrusted [read: research side notes
    // horse-register-coat.md: main+0x63baa8(actor, 8) after main+0x1fbd6e8, main+0x1fbdb90, main+0x1fbf424 through
    // main+0x2ae6d8c]. Gone in this game for good, it is ended in every game as an AI delete is (ENM_AN_LEFT), with no
    // tomb; before, the other game took the entry over and its copy stood on at the stable.
    if (reason == 8) return 0;   // (a horse's: coop_an_horse_delete, with its caller's caller)
    // (and a bird's take-off: the flee module ExecuteBirdFleeModule deletes the bird itself, main+0x2239d54 calling
    // main+0x63b6b0(actor, 0) at main+0x2239e74 [read: Ghidra; research animals/B Q1, Q5])
    if (ret_off != 0x2534c7c && ret_off != 0x2534c98 && ret_off != 0x2534d34 && ret_off != 0x2534d50 && ret_off != 0x2239e78) return 0;
    EnCell *m = en_cell_of(actor);
    // (not a horse: the four AI-node deletes are not read to spare a horse the player has registered, called or ridden, so
    // a horse goes by the enemy sync's own end, never by ENM_AN_LEFT; the lead's review of 2026-11-23)
    if (!m || (m->kind != KIND_ANIMAL && m->kind != KIND_SMALL) || atomic_load(&m->state) != EM_OWNED) return 0;
    for (int i = 0; i < AN_LEFT_Q; i++) {
        uint64_t z = 0;
        if (atomic_compare_exchange_strong(&left_q[i], &z, LEFT_OF(actor, reason))) return 1;
    }
    return 0;
}
typedef struct { Enid id; uint32_t epoch; uint8_t reason, pad[3]; } MAnLeft;
// The owner's side, in two steps. The node's delete fades the actor out first (main+0x63b6b0 defers it while the fade
// runs, research animals/C 1a), and the deer goes on running while it fades: sent at the request, its copy stood at its
// last place while its owner ran on, every fleeing deer's error p95 over 0.3 m in the third deer run
// (build/survey-animals-r3-Animals_Deer). So the request marks the entry as leaving (leave[], no offer of it is made:
// coop_an_leaving, coop_enemy.c own_pass), its STATE goes on, and ENM_AN_LEFT goes once its actor is gone here (its
// cell let go), or 5 s after the request at most.
static struct { Enid id; uint32_t epoch; uint8_t reason, on; uint64_t ns; } leave[EN_N];
int coop_an_leaving(const En *e) {
    int i = (int)(e - en_tab);
    return i >= 0 && i < EN_N && leave[i].on && enid_eq(leave[i].id, e->id) && leave[i].epoch == e->epoch;
}
// Phase 0, under en_lock (coop_an_plan).
static void left_phase0(void) {
    uint64_t me = coop_ctr_me(), now = plat_now_ns();
    for (int q = 0; q < AN_LEFT_Q; q++) {   // (1) the AI's delete: the entry is leaving
        uint64_t a = atomic_exchange(&left_q[q], 0), why = a >> 56;
        a &= ~(0xffull << 56);
        if (!a) continue;
        EnCell *m = en_cell_of(a);
        int16_t ei = m ? atomic_load(&m->en) : (int16_t)-1;
        if (ei < 0) continue;
        En *e = &en_tab[ei];
        if (!e->used || e->owner != me || e->actor != a || !en_kind_animal(e->kind) || e->life != EN_LIVE || coop_an_leaving(e)) continue;
        leave[ei].id = e->id, leave[ei].epoch = e->epoch, leave[ei].reason = (uint8_t)why, leave[ei].on = 1, leave[ei].ns = now;
        rt_log("coop: an: left: %s %016llx/%u epoch %u (run here) asked deleted by its own AI (reason %u): stated until its actor is gone", e->name,
               (unsigned long long)e->id.a, e->id.b, e->epoch, (unsigned)why);
    }
    for (int i = 0; i < EN_N; i++) {   // (2) gone: ended in every game
        En *e = &en_tab[i];
        if (!leave[i].on) continue;
        if (!e->used || !enid_eq(e->id, leave[i].id) || e->epoch != leave[i].epoch || e->owner != me) { leave[i].on = 0; continue; }
        if (e->cell >= 0 && now - leave[i].ns < 5000000000ull) continue;
        MAnLeft l;
        memset(&l, 0, sizeof l);
        l.id = e->id, l.epoch = e->epoch, l.reason = leave[i].reason;
        if (!l.reason) en_tomb_entry(e->id);
        en_send_all(ENM_AN_LEFT, &l, sizeof l);
        rt_log("coop: an: left: %s %016llx/%u epoch %u (run here) %s: ended in every game, %s", e->name, (unsigned long long)e->id.a, e->id.b, e->epoch,
               e->cell < 0 ? "its actor is gone" : "still here 5 s after its AI's delete", !l.reason && e->id.b != EN_RT ? "its placement tombed" : "no tomb");
        if (e->cell >= 0) en_hit_put_away(&en_map[e->cell], 1);   // (not claimed again here)
        leave[i].on = 0;
        en_entry_free(e);
    }
}
// (coop_enemy.c own_pass, "Gone near this game's Link") an enemy of this game's whose actor went away near this
// game's Link: ended in every game as an animal its AI deleted is, reason 4 (no tomb: the game may place it again)
void coop_an_end_near(En *e, float d) {
    static uint32_t n;
    MAnLeft l;
    memset(&l, 0, sizeof l);
    l.id = e->id, l.epoch = e->epoch, l.reason = 4;
    en_send_all(ENM_AN_LEFT, &l, sizeof l);
    n++;
    if (n <= 40 || !(n % 100))
        rt_log("coop: en: own: %s %016llx/%u epoch %u (run here): its actor went away %.0f m from this game's Link, the world running: ended in every game, not offered (%u so far)",
               e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, d, n);
    en_entry_free(e);
}
// A reliable message of another game (coop_enemy.c's reader). 1: it was this file's.
// A horse the owned-horse manager deletes with reason 8 (above coop_an_ai_delete), only from the manager's own code:
// main+0x1fbd000..0x1fc3000 holds every function of it the readers named (the register's commit main+0x1fbd6e8, the
// take-out main+0x1fbdb90, main+0x1fbeb60, the entrust main+0x1fbf424, the whistle main+0x1fc04c0, the last-ridden
// record main+0x1fc0998, the record write main+0x1fc2a40) [inferred: the range from those addresses], called directly
// or through the handle's delete main+0x2ae6d8c (its call returns at main+0x2ae6d9c). Any other delete of reason 8 (an
// unload, another manager's) is refused here and counted (the lead's review of b0704a548).
static _Atomic uint32_t n_horse8_refused;
int coop_an_horse_delete(uint64_t actor, uint64_t ret_off, uint64_t ret2_off) {
    if (actor <= 0x10000) return 0;
    EnCell *hm = en_cell_of(actor);
    if (!hm || hm->kind != KIND_HORSE || atomic_load(&hm->state) != EM_OWNED) return 0;
    uint64_t site = ret_off == 0x2ae6d9c ? ret2_off : ret_off;
    if (site < 0x1fbd000 || site >= 0x1fc3000) {
        uint32_t k = atomic_fetch_add(&n_horse8_refused, 1) + 1;
        if (k <= 20) rt_log("coop: an: left: a horse's delete of reason 8 from main+%#llx (<- main+%#llx), not the owned-horse manager's: not ended in every game (%u so far)",
                            (unsigned long long)ret_off, (unsigned long long)ret2_off, k);
        return 0;
    }
    for (int i = 0; i < AN_LEFT_Q; i++) {
        uint64_t z = 0;
        if (atomic_compare_exchange_strong(&left_q[i], &z, LEFT_OF(actor, 2))) { atomic_fetch_add(&n_horse_left, 1); return 1; }
    }
    return 0;
}
static int catch_msg(const CoopCtrMsg *msg);
int coop_an_msg(const CoopCtrMsg *msg, int from) {
    (void)from;
    if (msg->type == ENM_AN_CATCH) return catch_msg(msg);
    if (msg->type != ENM_AN_LEFT) return 0;
    const MAnLeft *l = (const MAnLeft *)msg->d;
    if (msg->len != (int)sizeof *l || l->reason > 4) return 1;   // (4: an enemy gone near its owner's Link, coop_an_end_near)
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        // (only the game that runs it says so, of its own epoch, and only of a horse or an animal: README rule 7)
        if (!e->used || !enid_eq(e->id, l->id) || e->owner != msg->from || e->epoch != l->epoch || (!en_kind_animal(e->kind) && l->reason != 4)) continue;
        if (!l->reason) en_tomb_entry(e->id);
        if (e->cell >= 0) en_hit_put_away(&en_map[e->cell], 0);   // (en_hit_precalc: deleted; its placement's dead call only when tombed)
        rt_log("coop: an: left: %s %016llx/%u epoch %u: its owner's AI deleted it (reason %u): this game's copy is put away", e->name,
               (unsigned long long)e->id.a, e->id.b, e->epoch, (unsigned)l->reason);
        int cell = e->cell;
        en_entry_free(e);
        // (its cell kept a copy of no entry until the put-away in its next pre-calc (coop_enemy_hit.c en_hit_end_hold),
        // as a copy ended by its owner's death is: freed, it was this game's own at once and its AI ran a frame before
        // the delete, and the copy moved off its owner's last place, up to 1 m in a frame: five fleeing deer's copies'
        // stutter fails in the second deer run, build/survey-animals-r2-Animals_Deer)
        en_hit_hold_freed(cell);
    }
    return 1;
}

// ---- Animals notice both players: the stand-ins give off terror (history/PLAN.md "Animals: one world", design 8's option) ----
// An animal notices a threat only by the perception's Terror records: its escape target (slot 4) is the Terror record its
// UpdateTarget module ranks first, a prey's filter taking every one and a predator's every one but a predator's, and a
// wolf's or bear's battle target (slot 0) is that record copied over [read: research animals/C 2a]. Link's terror is
// given off by Player code, main+0x4c2bb0 calling the producer main+0x4cac5c(E + 0x20, &event) with E = [[actor+0x228]
// +0x378] its emitter and the event {u16 0x200, f32 level, s32 -1, the place 0 (its own), flags 0} [read: the lifted
// call at main+0x4c4d64; the same event at main+0x1c98b78 and main+0x239a9b8]; the producer pushes it into the
// perception manager's ring with no resident test. A stand-in has no Player component, so it never gave off any: in
// the game that runs an animal, the other player was not there for it (a wolf pack fought only that game's Link; a deer
// did not flee the other player walking up). So in phase 0, each other player's stand-in here gives off terror as Link
// does, level 1 (as the constant emitters, main+0x1c98b78), every other frame; a wolf in this game then turns on the
// stand-in, its copy in that player's game plays the attack, and the blow lands there as a copy's armed blows do.
// On by default since 2026-11-25: the wolf place's run of that day
// (build/survey-terror in this worktree, both games 59.8 and 59.9 fps) gave off 30 a second in each game with no crash
// and no stand-in without an emitter. Counted, with the animals this game runs whose target names another player.

void coop_an_standin_terror(Cpu *c) {
    if (coop_sess_frame_no() & 1) return;
    int me = coop_net_id();
    uint64_t x[31], sp = c->sp, pc = c->pc, nzcv = c->nzcv;
    static __thread __uint128_t v[32];
    int saved = 0;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        if (id == me) continue;
        uint64_t a = coop_player_standin(id), t = coop_actor_comps(a), em = t ? coop_rd_ptr(t + 0x378) : 0;
        if (!a) continue;
        if (!em || !coop_rd_ptr(em + 0x20)) { atomic_fetch_add(&n_terror_noem, 1); continue; }   // (no emitter, or no object in it)
        if (!saved) memcpy(x, c->x, sizeof x), memcpy(v, c->v, sizeof v), saved = 1;
        static __thread _Alignas(16) uint8_t ev[32];
        float one = 1.f;
        int32_t m1 = -1;
        uint16_t kind = 0x200;
        memset(ev, 0, sizeof ev);
        memcpy(ev, &kind, 2), memcpy(ev + 4, &one, 4), memcpy(ev + 8, &m1, 4);
        coop_guest_call(c, MOD_MAIN_BASE + 0x4cac5c, em + 0x20, (uint64_t)(uintptr_t)ev, 0, 0);
        atomic_fetch_add(&n_terror, 1);
    }
    if (saved) memcpy(c->x, x, sizeof x), memcpy(c->v, v, sizeof v), c->sp = sp, c->pc = pc, c->nzcv = nzcv;
}

// ---- A catch on a copy (message 114, ENM_AN_CATCH; history/PLAN.md "Animals: one world", design item 4) -----------------------
// A bird or fish caught goes into the picker's pouch and asks its death with cause 7, PickedUp (main+0x1bd7ce4 ->
// main+0x1b4b738(D, 7, 0, 0): no drop, its respawn flag cleared) [read: research animals/B Q3]. On a copy the pouch
// add runs, but its death component refuses the request (coop_enemy_hit.c en_hit_precalc sets D+0x2c's 0x81 on a copy),
// so the copy stood on and could be caught again. So at that request (coop_life.c, the death component's entry, cause 7)
// the catcher's game keeps its catch, puts its copy away (deleted at its next pre-calc, as an ENM_AN_LEFT's copy is),
// frees the entry here, and tells the game that runs it, which ends its own as its AI's delete does (leave[], reason 0:
// tombed for the life if placed, ENM_AN_LEFT to every other game once its actor is gone). A catch of this game's own
// animal is the game's own death, sent to the copies by the enemy sync as any death (cause 7 drops nothing). Both
// players catching one fish within one network delay each keep one (counted as late at the owner; not prevented).
#define AN_CATCH_Q 16
static _Atomic uint64_t catch_q[AN_CATCH_Q];
typedef struct { Enid id; uint32_t epoch; } MAnCatch;
// (coop_life.c, at the death component's entry, the game's thread) a death request of cause 7 on actor a: noted when a
// is a bird or fish copy here. The request goes on (refused by the copy's death component, as before).
void coop_an_caught(uint64_t a) {
    if (a <= 0x10000) return;
    EnCell *m = en_cell_of(a);
    if (!m || m->kind != KIND_SMALL) return;
    int st = atomic_load(&m->state);
    if (st == EM_OWNED) { atomic_fetch_add(&n_caught_own, 1); return; }
    if (st != EM_COPY) return;
    for (int i = 0; i < AN_CATCH_Q; i++) if (atomic_load(&catch_q[i]) == a) return;   // (asked again before phase 0)
    for (int i = 0; i < AN_CATCH_Q; i++) {
        uint64_t z = 0;
        if (atomic_compare_exchange_strong(&catch_q[i], &z, a)) { atomic_fetch_add(&n_catch_seen, 1); return; }
    }
}
// Phase 0, under en_lock (coop_an_plan).
static void catch_phase0(void) {
    uint64_t me = coop_ctr_me();
    for (int q = 0; q < AN_CATCH_Q; q++) {
        uint64_t a = atomic_exchange(&catch_q[q], 0);
        if (!a) continue;
        EnCell *m = en_cell_of(a);
        int16_t ei = m ? atomic_load(&m->en) : (int16_t)-1;
        if (ei < 0) continue;
        En *e = &en_tab[ei];
        if (!e->used || e->owner == me || e->actor != a || e->kind != KIND_SMALL) continue;
        MAnCatch k;
        memset(&k, 0, sizeof k);
        k.id = e->id, k.epoch = e->epoch;
        int to = en_peer_id(e->owner);   // (the owner is an incarnation; en_send takes the player's id: the lead's review of a34829098)
        if (to) en_send(to, ENM_AN_CATCH, &k, sizeof k), atomic_fetch_add(&n_catch_sent, 1);
        rt_log("coop: an: catch: %s %016llx/%u epoch %u (a copy here) caught by this game's Link: kept here, %s %d, this copy put away",
               e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, to ? "told its owner, player" : "its owner not here now, not told: player", to);
        en_tomb_entry(e->id);   // (not made again here this life)
        en_hit_put_away(m, 0);   // (en_hit_precalc: deleted)
        en_entry_free(e);
    }
}
// The owner's side: its animal of that id and epoch ended as its AI's delete ends one (left_phase0).
static int catch_msg(const CoopCtrMsg *msg) {
    const MAnCatch *k = (const MAnCatch *)msg->d;
    if (msg->len != (int)sizeof *k) return 1;
    uint64_t me = coop_ctr_me();
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || !enid_eq(e->id, k->id) || e->epoch != k->epoch || e->kind != KIND_SMALL) continue;
        if (e->owner != me || e->life != EN_LIVE || e->cell < 0 || leave[i].on) break;
        leave[i].id = e->id, leave[i].epoch = e->epoch, leave[i].reason = 0, leave[i].on = 1, leave[i].ns = plat_now_ns();
        EnCell *m = &en_map[e->cell];
        en_hit_put_away(m, 0);   // (deleted at its next pre-calc here; left_phase0 then ends it everywhere)
        atomic_fetch_add(&n_catch_ended, 1);
        rt_log("coop: an: catch: %s %016llx/%u epoch %u (run here) caught in player %d's game: put away here, ended in every game once gone", e->name,
               (unsigned long long)e->id.a, e->id.b, e->epoch, en_peer_id(msg->from));
        return 1;
    }
    atomic_fetch_add(&n_catch_late, 1);
    return 1;
}

// ---- A quadruped's copy: the Quadruped component's own command driver, run only where it plays its owner's command ------
// The component's driver, main+0x4be790 (x0 the component's state QS = Q+0x20, x1 the actor), runs in every actor calc
// (main+0x41bb20 -> main+0x4910c0 at 0x421b34 -> 0x4913bc) with no AI in the chain, so on a copy too. It owns slot
// [Q+0x74] (slot 0) and, unless an event is asked or in play (Q+0x6c, Q+0x68; 0x38 none), plays its own name there over
// any other command, or, counting itself ridden, resets its gear words through main+0xb003b4 (research
// animals/quadruped-slot-reader.md section 3) [read]. Its name (main+0x1974e50) [read]: while its gear (QS+4) is not 0,
// "Move_" and its type (QS+0) from Normal, Escape, Attack, Ridden, EscapeEx, AttackEx (main+0x36359b8); with gear 0
// the string [QS+0x18] points at. A copy's slot 0 plays its owner's command (coop_enemy_copy.c slots_apply), which a
// node may have played on the owner and so is not the driver's: the ridden horse's copy had its slot 0 emptied by its
// calc in 90 % of its frames (build/survey-animals-r5-Animals_Horse; at each onset of the seventh horse run the driver's
// reset showed, build/survey-animals-r7-Animals_Horse). So on any quadruped's copy the driver runs where an event is
// asked or in play (it plays the carried event) or where its own name is the owner's stated slot-0 command (the wolves'
// and deer's gaits: their copies' command was the same in every frame, build/survey-animals-r7/r8-Animals_Deer), and
// returns at once elsewhere, as its own first test does when Q+0xac bit 3 is set (the registers as they came; it answers
// nothing). That covers a ridden horse, deer, bear or Lynel, and an eat or death clip, by the same test. Counted by
// reason once a second ("an: driver"). On by default since 2026-11-25: it was off because it
// never acted on a deer copy (their calcs are held by the pause mask), and the move tour's Stal horses showed the
// fault it is for, each copy's slot 0 empty while its owner played Move_Ridden, and its rein and spur effects
// (ReinBridle, SpursWeak, TopGear) hundreds fewer than its owner's [inferred: played by that clip]
// (build/moves-b10-Bokoblin_Bone_D in the step2-refusals worktree).
// (drv_n, above coop_an_second: 0 not run, its name not its owner's command; 1 run for an event; 2 run, its name its owner's)
int coop_an_driver_hook(Cpu *c) {
    atomic_fetch_add_explicit(&drv_n[3], 1, memory_order_relaxed);   // (every call, before any test: a 0 here means the hook is not reached)
    uint64_t qs = c->x[0];
    EnCell *m = c->x[1] > 0x10000 ? en_cell_of(c->x[1]) : NULL;
    // (every return 0 runs the driver; only return 1, below, skips it. Each early way out is counted as "passed")
    if (!m || !qs || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY || !m->show_nslot) { atomic_fetch_add_explicit(&drv_n[4], 1, memory_order_relaxed); return 0; }
    uint32_t want = m->show_slot[0].cmd;   // (its owner's stated slot-0 command, the name's hash; 0 none stated)
    if (!want) { atomic_fetch_add_explicit(&drv_n[4], 1, memory_order_relaxed); return 0; }
    uint32_t type = 0, gear = 0, ev_in = 0x38, ev_ask = 0x38;
    if (!coop_rd(qs, &type, 4) || !coop_rd(qs + 4, &gear, 4)) { atomic_fetch_add_explicit(&drv_n[4], 1, memory_order_relaxed); return 0; }
    coop_rd(qs + 0x48, &ev_in, 4), coop_rd(qs + 0x4c, &ev_ask, 4);
    if (ev_in != 0x38 || ev_ask != 0x38) { atomic_fetch_add_explicit(&drv_n[1], 1, memory_order_relaxed); return 0; }
    static const char *const types[6] = {"Normal", "Escape", "Attack", "Ridden", "EscapeEx", "AttackEx"};
    char nm[64] = "";
    if (gear) snprintf(nm, sizeof nm, "Move_%s", type < 6 ? types[type] : "");
    else {
        uint64_t p = coop_rd_ptr(qs + 0x18);
        if (p && coop_rd(p, nm, sizeof nm - 1)) nm[sizeof nm - 1] = 0; else nm[0] = 0;
        for (char *k = nm; *k; k++) if (*k < 0x20 || *k >= 0x7f) { *k = 0; break; }
    }
    if (nm[0] && coop_fnv_name(nm) == want) { atomic_fetch_add_explicit(&drv_n[2], 1, memory_order_relaxed); return 0; }
    atomic_fetch_add_explicit(&drv_n[0], 1, memory_order_relaxed);
    return 1;
}

// ---- An area-made animal another game made, kept here: ended when no Link is within its own range ----------------------
// An animal an area sequence made (SeqExecuteRequestCreateActorAutoPlacement -> main+0xa80f28) is removed by its own far
// unload: main+0x265928 answers "far" when every observer point is beyond its range, whose base is [R+0xac] + [R+0xa8]
// (DisplayRadius and DeleteRadiusOffset; R = [[[actor+0x370]+0x18]+200]; 80 + 10 m for wolves) [read: Ghidra,
// research animals/A-one-roll.md]. The spawn sync makes it in the other games too, and when its maker's actor goes while
// another game runs it alive, the others keep theirs and the maker makes it again only when its Link comes near
// (coop_spawn_sync.c, coop_enemy.c remake_pass). The one kept is no longer its sequence's, and the far test answers "not
// far" at once for an actor whose +0x440 bit 21 is clear, which was not read for one the spawn sync made [inferred]: so
// nothing might end it (history/PLAN.md "Area-made animals under the one roll", the lead's word of 2026-11-23). So once a second the
// game that runs such an animal (made at run time, its spawn-sync key; not made here) ends it in every game when no
// game's Link is within that base range: it is marked leaving (no offer), put away here by the put-away delete
// (coop_enemy_hit.c en_hit_precalc), and ENM_AN_LEFT, reason 3 as the far unload's, puts the copies away. The range's
// size and per-name additions in main+0x265928 are not applied: the base alone, which they only widen [read]. Counted
// in the log ("an: orphan").
static void orphans(void) {
    int nl = atomic_load_explicit(&link_n, memory_order_relaxed);   // (every game's Links, coop_an_plan read them this frame)
    uint64_t me = coop_ctr_me(), now = plat_now_ns();
    if (nl <= 0) return;
    static uint32_t ended;
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->owner != me || e->cell < 0 || (e->kind != KIND_ANIMAL && e->kind != KIND_SMALL) || e->id.b != EN_RT || e->life != EN_LIVE || leave[i].on) continue;
        if (coop_spawn_made_here((uint32_t)e->id.a)) continue;   // (its own sequence and far unload end it here)
        uint64_t a = e->actor;
        float range, pos[3];
        if (!coop_actor_delete_range(a, &range) || !coop_rd(a + COOP_ACTOR_POS, pos, 12)) continue;
        // (across the ground, the far test's metric for every animal: its row's DisplayRadiusDistanceType default,
        // EuclideanXZ [read: docs/coop/facts/engine.md 4.3]; in 3D a fox on a cliff 76 m above the Links would be ended
        // while their games keep it)
        float near = 1e30f;
        for (int k = 0; k < nl; k++) {
            float h = coop_dist_kind(1, link_pts[k], pos);
            if (h * h < near) near = h * h;
        }
        if (near <= range * range) continue;
        leave[i].id = e->id, leave[i].epoch = e->epoch, leave[i].reason = 3, leave[i].on = 1, leave[i].ns = now;
        EnCell *m = &en_map[e->cell];
        en_hit_put_away(m, 0);   // (deleted at its next pre-calc here)
        ended++;
        rt_log("coop: an: orphan: %s %016llx/%u (run here, made in another game): no Link within its range %.0f m (the nearest %.0f m): ended in every game (%u so far)",
               e->name, (unsigned long long)e->id.a, e->id.b, range, sqrtf(near), ended);
    }
}
