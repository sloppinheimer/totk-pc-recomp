// Co-op: what stands on what: a rider on a moving enemy, what this Link stands on or climbs, two enemies that touch, and a take-over that throws no one.

#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "coop_math.h"
#include "cfg.h"
#include "coop_enemy.h"
#include "coop_net.h"
#include "coop_state.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "coop_ctr.h"
#include "coop_dragon.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_hit.h"
#include "coop_enemy_zstuck.h"
#include "coop_ent.h"
#include "coop_game.h"
#include "coop_life.h"
#include "coop_mount.h"
#include "coop_notices.h"
#include "coop_players.h"
#include "coop_world.h"
#include "coop_enemy_ride.h"

// ---- A rider on a moving enemy (the tester's fort Talus play on 0c71f55f: the lookout Bokoblins looked perched or
// floating on the copy) [read: research enemy/gaps/R48-rider-support-body.md unless marked] ----------------------------
// The deck an enemy stands on is a body of the enemy under it: a fort Talus's RigidBody_Fort, a kinematic body that
// follows its Fort bone, to which its two boards are fixed. A copy rider was put in world coordinates by its own
// interpolation while its platform's copy trailed on its own (1.5 to 2.0 m against the copy's boards in a turn). No
// field holds "the body I stand on"; the character controller's contact list does (Ctl = [[[E+0x228]+0x50]+0x20],
// P = [[Ctl+0x10]+8], X = [[P+0x18]+0x148]), walked as the game's own node main+0x26dc5ec walks it: the iterator from
// main+0x525574(it, X), an array of 16-byte entries (the contact, then a flag byte; skipped when the contact's u16
// +0x4c has bit 2 or the flags bit 1) or an intrusive list (kept when (+0x4c & 0x84) == 0x80), each entry's other body
// main+0x297eb8c(entry), the body's actor [[body+0x110]+0x18] [read: decompiled here]. So the game that runs a rider
// states the listed enemy whose body it touches (the one whose contact normal is most upward), that body's index k in
// the platform's bodies (coop_life.c coop_life_bodies, built from the same data in both games [guess: the same order]), and
// its place and turn in that body's frame (its pose +0x98, 3x4 rows); the copy's game puts the copy at its own copy
// platform's body k times that, whatever its role there, at the same T. The body's pose read in phase 0 is the end of
// the previous frame [guess], a frame behind the deck. No platform here, or one that would move the rider more than 20 m
// from its world place: the world place, as before, logged. Read every third frame for an enemy run here within 60 m
// of a Link, the support held 0.3 s after its contact was last seen.
// [guess: whether an enemy's controller runs the ground carry extension; the normal's sign (either taken)]
#define RIDE_HOLD_NS 300000000ull
static PlatMutex bc_lk = PLAT_MUTEX_INIT;
static struct { uint64_t actor; uint32_t gen, frame; int n; uint64_t b[64]; } bcache[16];   // (by the actor's number too: another made at a freed one's address had its bodies for up to a second, history/PLAN.md A8)
static int bodies_cached(Cpu *c, uint64_t a, uint64_t *out, int max) {   // (an actor's bodies, read again each second)
    uint32_t fr = coop_sess_frame_no();
    int k = -1, old = 0;
    uint32_t ag = 0;
    coop_rd(a + 0x10, &ag, 4);
    plat_mutex_lock(&bc_lk);
    for (int i = 0; i < 16; i++) {
        if (bcache[i].actor == a) { k = i; break; }
        if (fr - bcache[i].frame > fr - bcache[old].frame) old = i;
    }
    int fresh = k >= 0 && bcache[k].gen == ag && fr - bcache[k].frame < 60;
    plat_mutex_unlock(&bc_lk);
    if (!fresh && c) {
        uint64_t b[64];
        int n = coop_life_bodies(c, a, b, 64);
        plat_mutex_lock(&bc_lk);
        if (k < 0) k = old;
        bcache[k].actor = a, bcache[k].gen = ag, bcache[k].frame = fr, bcache[k].n = n;
        memcpy(bcache[k].b, b, sizeof(uint64_t) * (size_t)n);
        plat_mutex_unlock(&bc_lk);
    }
    if (k < 0) return 0;
    plat_mutex_lock(&bc_lk);
    int n = bcache[k].actor == a && bcache[k].gen == ag ? bcache[k].n : 0;
    if (n > max) n = max;
    memcpy(out, bcache[k].b, sizeof(uint64_t) * (size_t)n);
    plat_mutex_unlock(&bc_lk);
    return n;
}
// A platform's deck as it is drawn this frame, for the game that puts a rider on it or holds a board to it (research
// enemy/gaps/R57-deck-pose-frame-order.md 3). Read in phase 0, a deck's pose is the target its last slot 50 set, the
// bone pose of the frame before, in either order of the physics step against our phase 0 and the slot-50 pass, when it
// is read as the game reads a body's next pose (main+0xa14d78: the matrix at [[body+0x60]+8] while that block's +0xd4
// bit 6 is set, a pending set transform; otherwise +0x98, the body's last transform) [read]; bare +0x98 lags one frame
// or two. A copy's deck is teleported to its bone each slot 50 with no velocity (its root is put, which sets Ctl+0x188
// bit 0; the warp handler main+0x269b88 sets each tracked body's transform) [read, R57 3.3], so the frame left is taken
// from this game's own two samples: p + (p - p_prev), R R_prev^T R, when the last sample is from the frame before and
// the deck moved under 2 m in it. In the fort Talus repro the deck rose and fell about 7 m against the Talus's root in
// a second, a frame of it 0.15 m at 45 fps, and the copy's riders were 0.27 to 0.30 m off in those seconds. 1: read;
// pn, rn the next pose (where the deck
// was drawn last frame), pe, re this frame's.
static int body_next(uint64_t body, float p[3], float r[9]) {
    uint64_t req = coop_rd_ptr(body + 0x60);
    uint32_t fl = 0;
    float m[12];
    if (!req || !coop_rd(req + 0xd4, &fl, 4) || !(fl >> 6 & 1) || !coop_rd(req + 8, m, sizeof m)) return coop_body_pose(body, p, r);
    for (int i = 0; i < 12; i++) if (!isfinite(m[i])) return coop_body_pose(body, p, r);
    for (int i = 0; i < 3; i++) { p[i] = m[i * 4 + 3]; for (int j = 0; j < 3; j++) r[i * 3 + j] = m[i * 4 + j]; }
    return 1;
}
static PlatMutex dk_lk = PLAT_MUTEX_INIT;
static struct { uint64_t body; uint32_t fr, fr0; float p[3], r[9], p0[3], r0[9]; } dk[32];
static int deck_now(uint64_t body, float pe[3], float re[9], float pn[3], float rn[9]) {
    uint32_t fr = coop_sess_frame_no();
    float p[3], r[9];
    int k = -1, old = 0;
    plat_mutex_lock(&dk_lk);
    for (int i = 0; i < 32 && k < 0; i++) {
        if (dk[i].body == body) k = i;
        else if (fr - dk[i].fr > fr - dk[old].fr) old = i;
    }
    if (k < 0) k = old, memset(&dk[k], 0, sizeof dk[k]), dk[k].body = body;
    if (dk[k].fr != fr || !dk[k].fr) {
        if (!body_next(body, p, r)) { plat_mutex_unlock(&dk_lk); return 0; }
        if (dk[k].fr && dk[k].fr == fr - 1) dk[k].fr0 = dk[k].fr, memcpy(dk[k].p0, dk[k].p, 12), memcpy(dk[k].r0, dk[k].r, 36);
        else dk[k].fr0 = 0;
        dk[k].fr = fr | (fr ? 0 : 1), memcpy(dk[k].p, p, 12), memcpy(dk[k].r, r, 36);
    }
    memcpy(pn, dk[k].p, 12), memcpy(rn, dk[k].r, 36), memcpy(pe, pn, 12), memcpy(re, rn, 36);
    float d2 = 0;
    for (int j = 0; j < 3; j++) d2 += (dk[k].p[j] - dk[k].p0[j]) * (dk[k].p[j] - dk[k].p0[j]);
    if (dk[k].fr0 && dk[k].fr0 == dk[k].fr - 1 && d2 < 2.f * 2.f) {
        float t[9], u[9], q[4];
        const float *R = dk[k].r, *R0 = dk[k].r0;
        for (int j = 0; j < 3; j++) pe[j] = 2 * dk[k].p[j] - dk[k].p0[j];
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) t[i * 3 + j] = R[i * 3 + 0] * R0[j * 3 + 0] + R[i * 3 + 1] * R0[j * 3 + 1] + R[i * 3 + 2] * R0[j * 3 + 2];   // R R0^T
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) u[i * 3 + j] = t[i * 3 + 0] * R[0 * 3 + j] + t[i * 3 + 1] * R[1 * 3 + j] + t[i * 3 + 2] * R[2 * 3 + j];   // (R R0^T) R
        coop_quat_of_rot(u, q), coop_rot_of_quat(q, re);   // (made a rotation again)
    }
    plat_mutex_unlock(&dk_lk);
    return 1;
}
static uint64_t body_actor(uint64_t body) { return body ? coop_link_actor(coop_rd_ptr(body + 0x110) + 0x18) : 0; }
// (the owner) the listed enemy whose body enemy E stands on: its actor and that body, 0 none
// dragons: also a sky dragon (coop_dragon.c), which is no listed enemy, for this Link's own touch only (docs/coop/dragons.md:
// the game whose Link stands on one runs it).
static uint64_t support_of(Cpu *c, uint64_t E, uint64_t *body_out, int dragons) {
    uint64_t ctl = coop_rd_ptr(coop_rd_ptr(coop_actor_comps(E) + 0x50) + 0x20), h = ctl ? coop_rd_ptr(ctl + 0x10) : 0, P = h ? coop_rd_ptr(h + 8) : 0;
    // (the contact list by the game's own getter, main+0x298f9cc(P), as the node gets it; its iterator main+0x525574(X)
    // writes its result through x8, the node's sp+0x18 [read: the lifted call site in f_70026dc5ec])
    uint64_t X = P ? coop_guest_call(c, MOD_MAIN_BASE + 0x298f9cc, P, 0, 0, 0) : 0;
    if (X < 0x10000) return 0;
    static __thread _Alignas(16) uint8_t it[0x60];
    memset(it, 0, sizeof it);
    uint64_t x8 = c->x[8];
    c->x[8] = (uint64_t)(uintptr_t)it;
    coop_guest_call(c, MOD_MAIN_BASE + 0x525574, X, 0, 0, 0);
    c->x[8] = x8;
    int32_t mode = 0, linkoff = 0;
    uint8_t m9c = 0;
    uint32_t end = 0, idx = 0;
    coop_rd(X + 0x98, &mode, 4), coop_rd(X + 0x9c, &m9c, 1);
    int list = it[0x40] != 0;
    if (mode == 2 && !m9c) coop_rd(X + 0xc, &end, 4); else if (mode != 2) coop_rd(X + 8, &end, 4);
    uint64_t base, cur, lend, head = 0;
    memcpy(&idx, it, 4), memcpy(&base, it + 8, 8), memcpy(&cur, it + 0x20, 8), memcpy(&linkoff, it + 0x28, 4), memcpy(&lend, it + 0x30, 8);
    if (list) { int32_t lo = 0; coop_rd(X + 0x74, &lo, 4); head = X - (uint64_t)(int64_t)lo + 0x60; }
    uint64_t best = 0, best_body = 0;
    float best_ny = -1;
    for (int guard = 0; guard < 32; guard++) {
        uint64_t ent;
        if (!list) { if (idx >= end || !base) break; ent = base + (uint64_t)idx * 0x10; }
        else { if (!cur || cur == head || cur == lend) break; ent = cur; }
        uint64_t body = coop_guest_call(c, MOD_MAIN_BASE + 0x297eb8c, ent, 0, 0, 0), a = body_actor(body), ct = coop_rd_ptr(ent);
        float nrm[3] = {0};
        if (a && a != E && (dragons == 2 || en_cell_of(a) || (dragons && coop_dragon_is(a))) && ct && coop_rd(ct + 0x0c, nrm, 12) && isfinite(nrm[1]) && fabsf(nrm[1]) > best_ny) best_ny = fabsf(nrm[1]), best = a, best_body = body;
        if (!list) {   // (the next entry kept: as the node's loop skips)
            for (idx++; idx < end; idx++) {
                uint64_t e2 = base + (uint64_t)idx * 0x10, c2 = coop_rd_ptr(e2);
                uint16_t f4c = 0;
                uint8_t fl = 0;
                coop_rd(e2 + 8, &fl, 1);
                if (!(c2 && coop_rd(c2 + 0x4c, &f4c, 2) && (f4c & 4)) && !(fl & 2)) break;
            }
        } else {
            for (int g2 = 0; g2 < 64; g2++) {
                cur = coop_rd_ptr(cur + (uint64_t)(int64_t)linkoff + 8) - (uint64_t)(int64_t)linkoff;
                if (!cur || cur == lend || cur == head) break;
                uint64_t c2 = coop_rd_ptr(cur);
                uint16_t f4c = 0;
                uint8_t fl = 0;
                coop_rd(cur + 8, &fl, 1);
                if (c2 && coop_rd(c2 + 0x4c, &f4c, 2) && (f4c & 0x84) == 0x80 && !(fl & 2)) break;
            }
        }
    }
    if (best_ny < 0.5f) return 0;   // (a wall, not a floor)
    *body_out = best_body;
    return best;
}
// What this Link stands on, of any kind (support_of with dragons 2: every actor, not only enemies and dragons), for
// coop_players.c's lift ride (coop_story.c, "Lifts"). Read by en_touch_scan at phase 0, where the contact list is read
// for the touch, and only while the tick has asked in the last second (a lift near); the tick gets the latest, 0 when
// none was read in the last 0.2 s.
static _Atomic uint64_t sup_any, sup_any_ns, sup_any_want_ns;
uint64_t en_support_any(void) {
    uint64_t now = plat_now_ns();
    atomic_store(&sup_any_want_ns, now);
    return now - atomic_load(&sup_any_ns) < 200000000ull ? atomic_load(&sup_any) : 0;
}
// ---- What this Link stands on or climbs (history/PLAN.md "A Link flung off the fort Talus at a take-over", design (a)) ------
// The game whose Link stands on or climbs an enemy runs it (coop_enemy.c own_pass, en_touched_here): only that game has
// its Link's controller and the enemy's bodies in one physics world, and a copy's bodies are teleported each frame, so
// they carry no one. Standing: the listed enemy whose body this Link's controller touches with the most upward normal
// (support_of, as an enemy rider's, research R48; R75 3: the Player's controller is the same chain). Climbing: the
// game's own test, bit 22 (Climb) of the Player's action-verb attributes, as the enemies' node QueryIsTargetClimb reads
// it (main+0x1b083e8: BSA = [[A+0x228]+0x158], the five slots' verbs u32 [BSA+0x84 + 4i], each verb's row
// u64 [BSA+0x4e0 + v*0x10 + 8], v over 0x11b taken as 0), set exactly for the verbs 69 DashUp, 70 Climb and 71
// ClimbLadder; and then the actor the climb extension holds, link [K+0x1958] of the controller's extension K whose
// vtable is main+0x36cebd8 (CharacterExternalPlayerClimb), set each climb update from that frame's hit body and not
// cleared when the climb ends (research R75 "Climbing now"; a ladder, 71, keeps the last wall's link: not read then).
// [guess: that the cached verbs are this frame's or the last; R75]
#define CLIMB_K_VT 0x36cebd8
#define TW_NS 2000000000ull   // (how long a take-over's warp watch lasts: "A take-over throws no one", below)
#define TW_LOG_NS 500000000ull   // (and how long the frames after it are logged for what this Link touches)
static uint64_t link_climbed(uint64_t A, uint32_t *verb) {   // the listed enemy actor this Link climbs, 0 none
    uint64_t bsa = en_bsa(A);
    uint32_t v[5];
    if (!bsa || !coop_rd(bsa + 0x84, v, sizeof v)) return 0;
    uint64_t w = 0;
    int wall = 0;
    for (int i = 0; i < 5; i++) {
        uint64_t row = 0;
        coop_rd(bsa + 0x4e0 + (uint64_t)(v[i] <= 0x11b ? v[i] : 0) * 0x10 + 8, &row, 8);
        w |= row;
        if (v[i] == 69 || v[i] == 70) wall = 1, *verb = v[i];
    }
    int climbing = (w >> 22 & 1) && wall;
    uint64_t ctl = coop_rd_ptr(coop_rd_ptr(coop_actor_comps(A) + 0x50) + 0x20), C = ctl ? coop_rd_ptr(ctl + 0x10) : 0;
    int32_t n = 0;
    uint64_t arr = C ? coop_rd_ptr(C + 0x58) : 0, a = 0;
    if (arr && coop_rd(C + 0x50, &n, 4) && n > 0 && n <= 64)
        for (int i = 0; i < n; i++) {
            uint64_t K = coop_rd_ptr(arr + (uint64_t)i * 8);
            if (K && coop_rd_ptr(K) == MOD_MAIN_BASE + CLIMB_K_VT) { a = coop_link_actor(coop_rd_ptr(K + 0x1958)); break; }
        }
    {   // (each climb's start and end: the verbs and the link then, to see that the cached verbs leave the climb when it
        // ends and the link is not read after; the review of daf0e272, item 4)
        static int was;
        static _Atomic int said;
        if (climbing != was && atomic_fetch_add(&said, 1) < 80)
            rt_log("coop: en: touch: this Link's climb %s: verbs %u %u %u %u %u, the climb's link %llx%s", climbing ? "begins" : "ends", v[0], v[1], v[2], v[3], v[4],
                   (unsigned long long)a, a && en_cell_of(a) ? " (a listed enemy)" : "");
        was = climbing;
    }
    if (!climbing) return 0;
    return a && a != A && en_cell_of(a) ? a : 0;
}
static uint64_t tch_body;   // (phase 0) the body of tch_raw this Link stands on, 0 a climb or none
static uint64_t tch_raw, tch_last_ns, tch_run_ns, tch_run_last;   // (phase 0, under the enemy lock) the actor, when last; the current unbroken contact's start and last frame
static int tch_climb;
// Once a phase 0, before the ownership pass (coop_enemy.c coop_enemy_phase0): what this Link touches now, held 1 s.
void en_touch_scan(Cpu *c, uint64_t now) {
    uint64_t A = coop_player_actor(), body = 0, a = 0;
    {   // A load, a warp (this Link 10 m or more from its last place in one pass) or this Link's death ends the touch at
        // once; a menu keeps it, as a ridden mount (the lead's decision (i), 2026-11-23: the enemy stands in the other
        // games while this one sits in its menu, logged by coop_enemy.c's menu hold)
        static float last[3];
        static int have_last;
        float p[3];
        int jump = 0;
        if (A && coop_rd(A + COOP_ACTOR_POS, p, 12)) {
            if (have_last) jump = coop_dist2(p, last) >= 100.0f;
            memcpy(last, p, 12), have_last = 1;
        }
        const char *why = !A || coop_sess_loading() ? "a load" : jump ? "a warp" : coop_life_of(A) == 0 ? "this Link's death" : NULL;
        if (why) {
            if (tch_raw) {
                static _Atomic int said_end;
                if (atomic_fetch_add(&said_end, 1) < 40) rt_log("coop: en: touch: this Link is off %llx at once (%s)", (unsigned long long)tch_raw, why);
            }
            tch_raw = 0, tch_run_ns = 0;
            return;
        }
        if (tch_raw && coop_stood_for_ms() >= 0) { tch_last_ns = now; return; }   // (a menu: the touch is held as it was)
    }
    uint32_t verb = 0;
    int climb = 0;
    if (A) {
        uint64_t x[31], sp = c->sp, pc = c->pc;
        memcpy(x, c->x, sizeof x);
        if ((a = link_climbed(A, &verb)) != 0) climb = 1;
        else a = support_of(c, A, &body, 1);
        if (plat_now_ns() - atomic_load(&sup_any_want_ns) < 1000000000ull) {   // (a lift near: what it stands on, of any kind)
            uint64_t b2 = 0;
            atomic_store(&sup_any, climb ? 0 : support_of(c, A, &b2, 2)), atomic_store(&sup_any_ns, plat_now_ns());
        }
        memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
    }
    if (a) {
        if (a != tch_raw || now - tch_last_ns >= SEC) {
            static _Atomic int said;
            char nm[48];
            if (atomic_fetch_add(&said, 1) < 60)
                rt_log("coop: en: touch: this Link %s %s %llx%s", climb ? "climbs" : "stands on", coop_actor_name(a, nm, sizeof nm), (unsigned long long)a,
                       climb ? (verb == 69 ? " (verb 69 DashUp)" : " (verb 70 Climb)") : "");
        }
        // (the claim counts from the start of the current unbroken contact, a gap of one frame allowed: a landing
        // that jumps off at once claims nothing; the review of daf0e272)
        uint64_t gap = (uint64_t)frame_step_now_us() * 2500;   // (a frame's gap at this game's own step, 2.5 steps: the review of c83f5203)
        if (gap < 40000000ull) gap = 40000000ull;
        if (a != tch_raw || !tch_run_ns || now - tch_run_last > gap) tch_run_ns = now;
        tch_run_last = now;
        tch_raw = a, tch_last_ns = now, tch_climb = climb, tch_body = climb ? 0 : body;
        // (the frames after a take-over of what this Link touches: its speed and the climb's state, for the pass
        // condition; the enemy's own speed beside it, its main body's)
        EnCell *m = en_cell_of(a);
        if (m && m->tw_left && now - m->tw_t0_ns < TW_LOG_NS) {
            float lv[3] = {0}, ev[3] = {0};
            uint64_t lb = coop_main_body(A), eb = coop_main_body(a);
            if (lb) coop_rd(lb + 0xf8, lv, 12);
            if (eb) coop_rd(eb + 0xf8, ev, 12);
            // (and its place in the frame of the body it stands on: carried, it stays put there; thrown, it leaves)
            float lp[3] = {0}, bp[3], br[9], q[3] = {0};
            int inb = body && coop_rd(A + COOP_ACTOR_POS, lp, 12) && coop_body_pose(body, bp, br);
            if (inb) {
                float d[3] = {lp[0] - bp[0], lp[1] - bp[1], lp[2] - bp[2]};
                for (int j = 0; j < 3; j++) q[j] = br[0 * 3 + j] * d[0] + br[1 * 3 + j] * d[1] + br[2 * 3 + j] * d[2];
            }
            static _Atomic int said_v;
            if (atomic_fetch_add(&said_v, 1) < 600)
                rt_log("coop: en: touch: frame %u after the take-over of %llx: this Link's velocity %.2f %.2f %.2f (%.2f m/s), the enemy's %.2f %.2f %.2f, %s; in its body's frame %s%.2f %.2f %.2f",
                       (unsigned)(coop_sess_frame_no() - m->tw_frame0), (unsigned long long)a, lv[0], lv[1], lv[2], sqrtf(lv[0] * lv[0] + lv[1] * lv[1] + lv[2] * lv[2]),
                       ev[0], ev[1], ev[2], climb ? "climbing" : "standing", inb ? "" : "(none) ", q[0], q[1], q[2]);
        }
    } else if (tch_raw && now - tch_last_ns >= SEC) {
        static _Atomic int said_off;
        if (atomic_fetch_add(&said_off, 1) < 60) rt_log("coop: en: touch: this Link is off %llx (1 s since its last contact)", (unsigned long long)tch_raw);
        tch_raw = 0;
    }
}
// The body of the actor this Link stands on now: 0 none, a climb, or no contact in this unbroken run (the same gap of a
// frame as en_touch_raw's run, not its 1 s hold: a ride held a second after the Link left stated an offset of tens of
// metres; the lead's review). The sky dragons' rider (coop_dragon.c coop_dragon_ride_here).
uint64_t en_touch_body(uint64_t now) {
    uint64_t gap = (uint64_t)frame_step_now_us() * 2500;
    if (gap < 40000000ull) gap = 40000000ull;
    return tch_raw && tch_run_last == tch_last_ns && now - tch_run_last <= gap ? tch_body : 0;
}
// The actor this Link touched in the last second (0 none), whether by a climb, and its current unbroken contact's
// start (0 when this Link does not touch it now: the 1 s hold alone).
uint64_t en_touch_raw(uint64_t now, uint64_t *run_ns, int *climb) {
    if (!tch_raw || now - tch_last_ns >= SEC) return 0;
    uint64_t gap = (uint64_t)frame_step_now_us() * 2500;
    if (gap < 40000000ull) gap = 40000000ull;
    if (run_ns) *run_ns = tch_run_last == tch_last_ns && now - tch_run_last <= gap ? tch_run_ns : 0;
    if (climb) *climb = tch_climb;
    return tch_raw;
}
// (the record, once a second in both games: a rider's place in its platform's body k frame, for check.py "riders")
void en_rider_say(Cpu *c, En *e, uint64_t plat, int k, Enid pid, int copy) {
    uint64_t b[64];
    int n = plat ? bodies_cached(c, plat, b, 64) : 0;
    float bp[3], br[9], ep[3], lp[3];
    if (k < 0 || k >= n || !coop_body_pose(b[k], bp, br) || !coop_rd(e->actor + COOP_ACTOR_POS, ep, 12)) return;
    float d[3] = {ep[0] - bp[0], ep[1] - bp[1], ep[2] - bp[2]};
    for (int j = 0; j < 3; j++) lp[j] = br[0 * 3 + j] * d[0] + br[1 * 3 + j] * d[1] + br[2 * 3 + j] * d[2];
    // (the copy: where its last put left it on the deck it was drawn on, taken in en_rider_copy before this frame's put;
    // read here, after the put, it would be this frame's place against last frame's deck)
    if (copy && e->cp_have) memcpy(lp, e->cp_lp, 12);
    float ap[3], ar[9], bl[3] = {0, 0, 0};   // (and the body's place in its platform's own root frame: the same body in both games, or not)
    if (coop_rd(plat + COOP_ACTOR_POS, ap, 12) && coop_rd(plat + COOP_ACTOR_ROT, ar, 36)) {
        float e2[3] = {bp[0] - ap[0], bp[1] - ap[1], bp[2] - ap[2]};
        for (int j = 0; j < 3; j++) bl[j] = ar[0 * 3 + j] * e2[0] + ar[1 * 3 + j] * e2[1] + ar[2 * 3 + j] * e2[2];
    }
    // (and the body's turn against its platform's root, as its up and forward axes in the root's frame: in the fort run
    // build/talus-on6 the lookouts' copies stood a steady 1.5 m forward of their owners in the Talus's frame, the
    // Talus's root and yaw matched, the place on the deck matched: a deck pitched about 13 degrees would give that at
    // their 6.7 m above it [guess, which this line tests])
    float bu[3] = {0, 0, 0}, bf[3] = {0, 0, 0};
    if (coop_rd(plat + COOP_ACTOR_ROT, ar, 36))
        for (int j = 0; j < 3; j++) {
            bu[j] = ar[0 * 3 + j] * br[0 * 3 + 1] + ar[1 * 3 + j] * br[1 * 3 + 1] + ar[2 * 3 + j] * br[2 * 3 + 1];
            bf[j] = ar[0 * 3 + j] * br[0 * 3 + 2] + ar[1 * 3 + j] * br[1 * 3 + 2] + ar[2 * 3 + j] * br[2 * 3 + 2];
        }
    rt_log("coop: en: rider: %s %016llx (%s) on %016llx body %d at %.3f %.3f %.3f in its frame; the body at %.2f %.2f %.2f in the platform's, its up %.3f %.3f %.3f, forward %.3f %.3f %.3f", e->name, (unsigned long long)e->id.a, copy ? "copy" : "run here", (unsigned long long)pid.a, k, lp[0], lp[1], lp[2], bl[0], bl[1], bl[2], bu[0], bu[1], bu[2], bf[0], bf[1], bf[2]);
}
// (on since its fifth repro at the fort Talus passed, 2026-11-20: riders within 0.03 m over 99 to 102 seconds; the
// first failed in the seconds after an owner change.)
// ---- Two enemies that touch are not each other's deck ----------------------------------------------------------------
// support_of takes the contact with the most upright normal, by its size alone (the normal's sign is not read: the
// game's own node that walks the same contact list, main+0x26dc5ec, reads no normal; its test main+0x26dc9b0 is an
// angle to the contacted actor's place [read]). So an enemy touching another one above it took that one as its deck. In
// the survey's cave run (build/gate6, Zombie_Boss) a Moth Gibdo and an Electric Chuchu stood 0.3 m apart, both run by
// A, and each was stated on the other's body 0; in B each copy was put on the other's body as that body stood, carried
// a frame ahead by its motion (deck_now), so each put moved the other's deck: the two swung 3.6 m apart and back every
// frame for 20 frames (B's frames 5278 to 5298, its log's "rider: ... is put on body 0 of its platform"), the stutter
// over 1.5x of both copies. A deck is under its rider: the rider's root (its feet) not below its deck's root; and two
// enemies are never each other's: in the game that runs the rider (en_rider_owner) and in the copy's (en_rider_copy, where
// the two may be run by different games).
// ---- A horse is no deck ----------------------------------------------------------------------------------------------
// A horse's root is at its hooves, so whatever stands on the ground against it passes the test above, and what sits on
// one is seated by coop_mount.c, not put on a body. In the survey of 2026-12-18 (Bokoblin_D) a skeleton horse ridden at
// a gallop brushed two enemies, each stated on it while its contact was held: Enemy_Bokoblin_Middle 2c740deb552b416d, on
// the ground beside it, on body 1 at 1.31 -0.08 0.94, and Enemy_Bokoblin_Bone_Junior_AllDay 3524ff392aea3115, seated on
// another horse, on body 2 at 0.44 1.71 2.20. That body of the copy horse was not where its owner's was: game B put the
// Middle 3 m up and off, and in turn back near its place, each frame from 15030.42 to 15030.57, the horse's root within
// 0.05 m all the while (its stutter 39x) [read: B's log and record; why the body went to and fro is not read]. So no
// horse is a deck, whichever body is touched: not stated by the game that runs the rider, nor taken where another game
// states one, for the copy's place or for the ownership's "A rider goes with its platform" (README rule 7).
// The enemy a rider stands on, by id (0 none): the game that runs it, the support it holds (en_rider_owner); a copy here,
// its owner's newest state, if it came within 0.5 s. For coop_enemy.c own_pass, "A rider goes with its platform", at
// phase 0 under the enemy lock, the same thread and lock as the writers of sup_* (en_rider_owner) and st[] (pass 1).
int en_rider_platform(const En *p, Enid *pid) {
    EnCell *pm = p->actor ? en_cell_of(p->actor) : NULL;
    int st = pm ? atomic_load_explicit(&pm->state, memory_order_relaxed) : -1;
    if (st == EM_OWNED) {
        if (!p->sup_actor || en_now() - p->sup_ns > RIDE_HOLD_NS) return 0;
        *pid = p->sup_id;
        return 1;
    }
    if (st != EM_COPY || !p->snap_w || en_now() - p->st_new_ns > RIDE_HOLD_NS + 200000000ull) return 0;   // (its owner silent: no support kept)
    const EnState *x = &p->st[(p->snap_w - 1) % EN_SNAP_N];
    if (!x->sup_on) return 0;
    const En *pl = en_find(x->sup_id);
    if (pl && coop_is_horse_name(pl->name)) return 0;   // ("A horse is no deck")
    *pid = x->sup_id;
    return 1;
}
// (does enemy p stand on enemy e? The game that runs p: the support it holds; a copy of p here: its newest state)
static int stands_on(const En *p, const En *e) {
    EnCell *pm = p->actor ? en_cell_of(p->actor) : NULL;
    int st = pm ? atomic_load_explicit(&pm->state, memory_order_relaxed) : -1;
    if (st == EM_OWNED) return p->sup_actor && p->sup_actor == e->actor && en_now() - p->sup_ns <= RIDE_HOLD_NS;
    if (st != EM_COPY || !p->snap_w) return 0;
    const EnState *x = &p->st[(p->snap_w - 1) % EN_SNAP_N];
    return x->sup_on && enid_eq(x->sup_id, e->id);
}
void en_rider_owner(Cpu *c, En *e, EnState *s, uint32_t frame) {
    {   // (not while it is in a ragdoll or lifted: it is off its deck then, its place its bones', and its support goes at
        // once, as research R48 recipe 1 says; in the fort Talus repro of 2026-11-20 a lookout knocked into a full
        // ragdoll was still stated on its deck)
        uint64_t rg = coop_rd_ptr(coop_actor_comps(e->actor) + 0x3e8);
        int32_t rs = 0;
        if ((rg && coop_rd(rg + 0x20, &rs, 4) && rs) || s->rag || (s->lift & 0x80 && (s->lift & 0x7f))) { s->sup_on = 0, e->sup_actor = 0; return; }
    }
    if ((frame + (uint32_t)e->cell) % 3 == 0) {
        uint64_t body = 0, A = support_of(c, e->actor, &body, 0);
        int k = -1;
        if (A) {
            uint64_t b[64];
            int n = bodies_cached(c, A, b, 64);
            for (int i = 0; i < n && k < 0; i++) if (b[i] == body) k = i;
        }
        EnCell *pm = A ? en_cell_of(A) : NULL;
        int16_t pe = pm ? atomic_load(&pm->en) : (int16_t)-1;
        float ey[3], ay[3];
        int under = k >= 0 && pe >= 0 && coop_rd(e->actor + COOP_ACTOR_POS, ey, 12) && coop_rd(A + COOP_ACTOR_POS, ay, 12) && ey[1] >= ay[1];
        int found = k >= 0 && k < 128 && pe >= 0 && en_tab[pe].used && !coop_is_horse_name(en_tab[pe].name);   // ("A horse is no deck")
        if (found && under && !stands_on(&en_tab[pe], e)) e->sup_actor = A, e->sup_k = (int8_t)k, e->sup_id = en_tab[pe].id, e->sup_ns = en_now();
        else if (found && A == e->sup_actor) e->sup_actor = 0;   // (its deck no more: above it, or standing on it)
    }
    s->sup_on = 0;
    if (!e->sup_actor || en_now() - e->sup_ns > RIDE_HOLD_NS) { e->sup_actor = 0; return; }
    uint64_t b[64];
    int n = bodies_cached(c, e->sup_actor, b, 64);
    float bp[3], br[9], ep[3], er[9];
    if (e->sup_k >= n || !coop_body_pose(b[e->sup_k], bp, br) || !coop_rd(e->actor + COOP_ACTOR_POS, ep, 12) || !coop_rd(e->actor + COOP_ACTOR_ROT, er, 36)) return;
    float d[3] = {ep[0] - bp[0], ep[1] - bp[1], ep[2] - bp[2]}, lr[9];
    for (int j = 0; j < 3; j++) s->sp[j] = br[0 * 3 + j] * d[0] + br[1 * 3 + j] * d[1] + br[2 * 3 + j] * d[2];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) lr[i * 3 + j] = br[0 * 3 + i] * er[0 * 3 + j] + br[1 * 3 + i] * er[1 * 3 + j] + br[2 * 3 + i] * er[2 * 3 + j];
    coop_quat_of_rot(lr, s->sq);
    s->sup_id = e->sup_id, s->sup_k = e->sup_k, s->sup_on = 1;
}
// (the copy's game, pass 2) the copy's place on its own platform's body, 0 not
int en_rider_copy(Cpu *c, En *e, const EnState *a, const EnState *b, double t, float pos[3], float quat[4]) {
    const EnState *x = a ? a : b;
    if (!x || !x->sup_on || x->sup_k < 0 || x->rag) return 0;   // (a ragdoll's place is its bones', coop_enemy_pose.c)
    for (int k = 0; k < 4; k++) if (!isfinite(x->sq[k]) || (k < 3 && (!isfinite(x->sp[k]) || fabsf(x->sp[k]) > 100.f))) return 0;   // (another game's numbers)
    float lp[3], lq[4];
    if (a && b && b->sup_on && enid_eq(a->sup_id, b->sup_id) && a->sup_k == b->sup_k) {
        for (int k = 0; k < 3; k++) lp[k] = a->sp[k] + (b->sp[k] - a->sp[k]) * (float)t;
        coop_quat_nlerp(a->sq, b->sq, (float)t, lq);
    } else memcpy(lp, x->sp, 12), memcpy(lq, x->sq, 16);
    uint64_t A = 0;
    int pi = -1;
    for (int i = 0; i < EN_N && !A; i++) if (en_tab[i].used && en_tab[i].cell >= 0 && enid_eq(en_tab[i].id, x->sup_id)) A = en_tab[i].actor, pi = i;
    uint64_t bl[64];
    int n = A ? bodies_cached(c, A, bl, 64) : 0, why = !A ? 1 : x->sup_k >= n ? 2 : 0;
    if (!why && stands_on(&en_tab[pi], e)) why = 5;   // (each on the other: "Two enemies that touch are not each other's deck")
    if (!why && coop_is_horse_name(en_tab[pi].name)) why = 6;   // ("A horse is no deck")
    float bp[3], br[9], lr[9], w[9], at[3], np[3], nr[9];
    if (!why && !deck_now(bl[x->sup_k], bp, br, np, nr)) why = 3;
    if (!why) {   // (the measure, for the record line: the copy where last frame's put left it, on the deck as last drawn)
        float ep[3];
        e->cp_have = 0;
        if (e->cp_actor == A && e->cp_k == x->sup_k && coop_rd(e->actor + COOP_ACTOR_POS, ep, 12)) {
            float d[3] = {ep[0] - np[0], ep[1] - np[1], ep[2] - np[2]};
            for (int j = 0; j < 3; j++) e->cp_lp[j] = nr[0 * 3 + j] * d[0] + nr[1 * 3 + j] * d[1] + nr[2 * 3 + j] * d[2];
            e->cp_have = 1;
        }
    }
    if (!why) {
        coop_rot_of_quat(lq, lr);
        for (int i = 0; i < 3; i++) {
            at[i] = bp[i] + br[i * 3 + 0] * lp[0] + br[i * 3 + 1] * lp[1] + br[i * 3 + 2] * lp[2];
            for (int j = 0; j < 3; j++) w[i * 3 + j] = br[i * 3 + 0] * lr[0 * 3 + j] + br[i * 3 + 1] * lr[1 * 3 + j] + br[i * 3 + 2] * lr[2 * 3 + j];
        }
        float dd = coop_dist2(at, pos);
        if (!(dd <= 20.f * 20.f)) why = 4;
    }
    if (why) {
        e->cp_actor = 0, e->cp_have = 0;
        if (!e->said_ride++) rt_log("coop: en: rider: the copy %s %016llx is put by the world: %s", e->name, (unsigned long long)e->id.a,
                                    why == 1 ? "its platform has no actor here" : why == 2 ? "its platform's body is not here" : why == 3 ? "its platform's body has no pose" : why == 5 ? "its platform is stated on it" : why == 6 ? "its platform is a horse" : "its platform's body is over 20 m from its place");
        return 0;
    }
    memcpy(pos, at, 12), coop_quat_of_rot(w, quat);
    e->cp_actor = A, e->cp_k = x->sup_k;   // (the record line: where the copy stands on it)
    if (!e->said_ride++) rt_log("coop: en: rider: the copy %s %016llx is put on body %d of its platform %016llx, at %.2f %.2f %.2f in its frame", e->name, (unsigned long long)e->id.a, (int)x->sup_k, (unsigned long long)x->sup_id.a, lp[0], lp[1], lp[2]);
    return 1;
}
// (the boards of a fort Talus, coop_objects.c fix_report and fix_receive) the frame they are fixed in: the Talus's
// RigidBody_Fort, to which both boards' Fixed constraints bind them (research R48 0.1). Its controller entity
// Golem_Fort_Body lists ten tracked units with Fort last (R48 0.1, read in the data), and the body list here
// (coop_life.c coop_life_bodies, 26 bodies for a fort Talus, built from the same data in both games) has it as body 10
// [seen: every lookout's support was body 10, about 2.9 m above the Talus's root, in both games of the fort repros of
// 2026-11-20, while the kinematic body nearest each board, as first written, was body 1 for one board and body 5 for
// the other, limb bodies; guess: that body 10 is RigidBody_Fort, the body the lookouts stand on].
// Read from the bodies cached here (each game, either role: coop_enemy_fort_bodies); 0: none (the actor's frame).
#define FORT_DECK 10
int coop_enemy_deck_frame(uint64_t talus, const float near[3], float p[3], float r[9]) {
    (void)near;
    uint64_t b[64];
    int n = bodies_cached(NULL, talus, b, 64), ok = n > FORT_DECK && coop_body_type(b[FORT_DECK]) == 1 && coop_body_pose(b[FORT_DECK], p, r);
    static _Atomic int said;
    if (n && atomic_fetch_add(&said, 1) < 4)
        rt_log("coop: en: rider: the deck of %llx is its body %d of %d: %s", (unsigned long long)talus, FORT_DECK, n,
               ok ? "kinematic, used" : n <= FORT_DECK ? "too few bodies, not used" : "not kinematic or no pose, not used");
    return ok ? 1 : 0;
}
void coop_enemy_fort_bodies(Cpu *c, uint64_t talus) { uint64_t bb[64]; bodies_cached(c, talus, bb, 64); }
// (the copy's game, a board held: its deck as drawn this frame, pe re, and as drawn last frame, pn rn: deck_now) 1 found
int coop_enemy_deck_frame_now(uint64_t talus, float pe[3], float re[9], float pn[3], float rn[9]) {
    uint64_t b[64];
    int n = bodies_cached(NULL, talus, b, 64);
    return n > FORT_DECK && coop_body_type(b[FORT_DECK]) == 1 && deck_now(b[FORT_DECK], pe, re, pn, rn);
}   // (either role: its boards' frame)
// ---- A take-over throws no one (history/PLAN.md "A Link flung off the fort Talus at a take-over", design (b); research R76) ---
// A copy is put each frame, and its calc's own warp block (main+0x426c60, after its animation and ragdoll drive) warps
// its tracked bodies; the new owner's slot 50 then drives them by velocity, (next - curr) / dt (main+0x25fd6c ->
// main+0x40e490, R57 0.3), from the copy's last pose to its own bone pose. In the Talus play that first step crossed the
// difference between the stream's LargeDamageEnd and the new owner's Turn, its brain restarted at the take-over, and
// threw the Link standing on it at 156 m/s. So on the new owner's first own frame, and on each frame of its first 2 s in
// which slot 0's clip changes (a restart's cut), the game's own warp mark main+0x2962ee0(Ctl) is set at the entry of
// main+0x257310, which slot 50 calls at main+0x245654 after the calc and before the model push: it sets Ctl+0x188 bits 0
// and 1 and the ragdoll's or the controller's warp mark, nothing else; slot 50 then skips the tracking (bit 0) and
// main+0x269b88 teleports each tracked body to its bone's world matrix of this frame with zero velocity (main+0x2a61c4,
// WarpMode 0, which every rigid body unit of the 306 Enemy packs has) [read, R76]. The frame warped carries no rider
// (a teleport moves nothing with it), and a dynamic body in its sets is put in place, at velocity 0, for that frame [read,
// R76]. Not read: whether actor+0x5ad bit 1 skips main+0x257310 on a first own frame (the line below says each warp
// that was made). Not while this game's Link stands on or climbs the enemy (below). (TW_NS above, with the touch scan
// that logs those frames)
static _Atomic uint64_t tw_until;   // (when no cell has a watch left: the hook returns at once then)
void en_take_warp_arm(EnCell *m) {   // (armed with the warp off too: the frames after a take-over are logged for the flip)
    uint64_t t = plat_now_ns();
    m->tw_left = 1, m->tw_first = 1, m->tw_clip = 0, m->tw_t0_ns = t, m->tw_frame0 = coop_sess_frame_no();
    atomic_store(&tw_until, t + TW_NS + SEC);
}
// (the entry of main+0x257310, x0 the actor, every actor's model phase: coop_spawn.c)
void en_take_warp_hook(Cpu *c) {
    uint64_t t = plat_now_ns();
    if (t > atomic_load_explicit(&tw_until, memory_order_relaxed)) return;
    uint64_t actor = c->x[0];
    EnCell *m = actor > 1 ? en_cell_of(actor) : NULL;
    if (!m || !m->tw_left) return;
    if (atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED || t - m->tw_t0_ns >= TW_NS) { m->tw_left = 0; return; }   // (its own 2 s, whatever other cells armed since: the review of c83f5203)
    char cmd[EN_SLOT_N][40];
    float clk[EN_SLOT_N];
    int ns = en_read_anim(actor, cmd, clk);
    uint32_t h = ns ? coop_fnv_name(cmd[0]) : 0;
    int first = m->tw_first, cut = !first && h && m->tw_clip && h != m->tw_clip;
    unsigned since = coop_sess_frame_no() - (uint32_t)m->tw_frame0;
    if (h) m->tw_clip = h;
    m->tw_first = 0;
    if (t - m->tw_t0_ns >= TW_NS) m->tw_left = 0;
    if (!first && !cut) return;
    // (not while this game's Link stands on or climbs it: the warp teleports the tracked bodies and carries no rider, so
    // a Link on the deck would be left where the deck was, the fling's shape again; the lead's review of 77816a86. The
    // take-over's clip start puts the new owner's first own pose at its old owner's, so the step left to the velocity
    // drive is small [guess: not measured since the clip start])
    {
        int16_t ei = atomic_load(&m->en);
        if (ei >= 0 && en_tab[ei].used && en_touched_here(&en_tab[ei])) {
            static _Atomic int said_t;
            if (atomic_fetch_add(&said_t, 1) < 60) rt_log("coop: en: take: %llx's warp skipped: this game's Link stands on or climbs it (%s, frame %u after its take-over)", (unsigned long long)actor, first ? "its first own frame" : "its clip changed", since);
            return;
        }
    }
    uint64_t ctl = coop_rd_ptr(coop_rd_ptr(coop_actor_comps(actor) + 0x50) + 0x20), mb = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
    if (!ctl) return;
    if (mb && coop_body_type(mb) == 0) {   // ("A static body at a take-over")
        static _Atomic int said_s;
        char nm[48];
        if (atomic_fetch_add(&said_s, 1) < 60) rt_log("coop: en: take: %s %llx's warp skipped: its main body is static (%s, frame %u after its take-over, slot 0 %s)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, first ? "its first own frame" : "its clip changed", since, ns ? cmd[0] : "-");
        return;
    }
    // (with v0 to v7: the hooked main+0x257310, run after this, takes its step in s0 [read: 0x257344, fmov s12, s0], and
    // a guest call keeps x0 to x30 alone; history/PLAN.md A11. Of the 230 hooked functions 15 take a float so, and this is the one
    // hook of the enemy files that calls the game first and then lets the function run)
    uint64_t x[31], sp = c->sp, pc = c->pc;
    __uint128_t v[8];
    memcpy(x, c->x, sizeof x), memcpy(v, c->v, sizeof v);
    coop_guest_call(c, MOD_MAIN_BASE + 0x2962ee0, ctl, 0, 0, 0);
    memcpy(c->x, x, sizeof x), memcpy(c->v, v, sizeof v), c->sp = sp, c->pc = pc;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 120)
        rt_log("coop: en: take: %llx's tracked bodies teleported to its own pose, %s, frame %u after its take-over (slot 0 %s)",
               (unsigned long long)actor, first ? "its first own frame" : "its clip changed", since, ns ? cmd[0] : "-");
}

