// Co-op: a swarm's members on a copy (a Keese swarm's bats, a Bee swarm's bees; PLAN.md "A copy's flock").
//
// A swarm's members are no actors. They are records of the swarm component S = [comps+0x498] (accessor main+0x194f87c):
// their count at S+0xf0, pointers to them at S+0xf8. A member m holds its world 3x4 matrix at m+0x18 (three rows of
// four floats, the translation the fourth of each: +0x24, +0x34, +0x44), its velocity at m+0x48, its goal in the swarm's
// frame, its fade at m+0x6c, its flags at m+0x70 (bit 0 off, 1 hidden, 2 fading in, 3 fading out) and its model
// instance M at m+0x10. Its update (its class's slot +0x20, main+0x1d69a34, which skips a member with bit 0) steers it
// to its goal, builds its matrix from its velocity and roll (main+0x1d69f6c), integrates it, runs the fade, and last
// (main+0x1d6910c) puts it on its model: M+0x1f8..+0x220 the matrix, M+0x228..+0x230 the fade times the swarm's
// scale, bit 0 of M+0x240, then main+0x24cc30(M), the model's own update [read: the decompiles].
//
// A copy runs none of it: its actor runs paused with only its animation driven, and the members' goals come from the
// swarm's nodes (patterns, movement modules) and their random draws, which no copy runs. In the tester's play of
// 2026-11-22 a copy's Keese swarm showed its bats in their start grid, wings out, still, while its owner's flew.
//
// So the owner states each member as it is: its place in the swarm root's frame (the root's place, not its turn), its
// turn, fade, flags and model scale, latest-only (ENM_FLOCK) every other frame. The copy's game keeps the two newest,
// takes the pair about the owner's instant it shows (the same T the copy's state is shown at), and before the copy's
// calc writes each member as the member's update would leave it, then does the update's last step: one writer, the
// copy's own update never runs. Off by default: TOTK_COOP_EN_FLOCK=1 turns it on (not run yet).
#include <math.h>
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

#define FLOCK_KEY 0x666c6f6b00000000ull   // "flok": this message's latest-only key, beside the enemy's state key
#define FLOCK_N 60                         // members a message carries (18 bytes each, within one message)
#define FLOCK_SLOTS 16                     // swarm copies kept at once
#define FN_MODEL_UPDATE 0x24cc30           // a model instance's own update, as the member's update calls it last

typedef struct { int16_t p[3]; int16_t q[4]; uint8_t alpha, flags; uint16_t scale; } FMember;   // p in cm; q x y z w over 32767; scale over 4096
typedef struct { uint64_t key; Enid id; int64_t ns; float root[3]; uint8_t n, pad[3]; FMember m[FLOCK_N]; } MFlock;

int flock_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_FLOCK"); on = e && *e == '1'; }
    return on;
}
// The swarm component's members: its count (0 none) and the address of its pointer table.
static int members_of(uint64_t actor, uint64_t *tab) {
    uint64_t s = coop_rd_ptr(en_comps(actor) + 0x498);
    int32_t n = 0;
    *tab = s ? coop_rd_ptr(s + 0xf8) : 0;
    if (!s || !*tab || !coop_rd(s + 0xf0, &n, 4) || n <= 0) return 0;
    return n > 255 ? 255 : n;
}
static int16_t q16(float x, float k) {
    float v = x * k;
    return (int16_t)(v > 32767.f ? 32767 : v < -32767.f ? -32767 : lrintf(v));
}

// The owner, at phase 0 for each enemy it runs: its members stated, every other frame.
static _Atomic uint64_t n_sent, n_taken, n_bad, n_put;
void en_flock_owner(Enid id, uint64_t actor) {
    if (!flock_on() || (coop_sess_frame_no() & 1)) return;
    uint64_t tab;
    int n = members_of(actor, &tab);
    if (!n) return;
    MFlock f;
    memset(&f, 0, offsetof(MFlock, m));
    float pose[7];
    en_pose_of(actor, pose);
    memcpy(f.root, pose, 12);
    int k = 0;
    for (int i = 0; i < n && k < FLOCK_N; i++) {
        uint64_t m = coop_rd_ptr(tab + (uint64_t)i * 8), M = m ? coop_rd_ptr(m + 0x10) : 0;
        float w[12], r[9], q[4], sc = 1.f, al = 0.f;
        uint8_t fl = 1;
        FMember *o = &f.m[k++];
        memset(o, 0, sizeof *o);
        if (!m || !coop_rd(m + 0x18, w, sizeof w) || !coop_rd(m + 0x6c, &al, 4) || !coop_rd(m + 0x70, &fl, 1)) { o->flags = 1; continue; }   // (none: stated off)
        if (M) coop_rd(M + 0x228, &sc, 4);
        for (int j = 0; j < 3; j++) r[j * 3] = w[j * 4], r[j * 3 + 1] = w[j * 4 + 1], r[j * 3 + 2] = w[j * 4 + 2];
        en_quat_of_rot(r, q);
        for (int j = 0; j < 3; j++) o->p[j] = q16(w[j * 4 + 3] - f.root[j], 100.f);
        for (int j = 0; j < 4; j++) o->q[j] = q16(q[j], 32767.f);
        o->alpha = (uint8_t)(al <= 0 ? 0 : al >= 1 ? 255 : lrintf(al * 255.f));
        o->flags = fl & 0x0f;
        float s4 = (isfinite(sc) ? sc : 1.f) * 4096.f;
        o->scale = (uint16_t)(s4 < 0 ? 0 : s4 > 65535.f ? 65535 : lrintf(s4));
    }
    uint64_t en_state_key(Enid id);   // coop_enemy_copy.c
    f.key = en_state_key(id) ^ FLOCK_KEY, f.id = id, f.ns = (int64_t)coop_sess_frame_ns(), f.n = (uint8_t)k;
    if (coop_ctr_send(0, ENM_FLOCK, 0, &f, (int)(offsetof(MFlock, m) + k * sizeof(FMember)))) atomic_fetch_add(&n_sent, 1);
}

// The copy's side: per swarm copy, its owner's two newest messages and the instant to show.
static struct { int cell; uint32_t gen; MFlock a, b; int have; int64_t T; uint32_t t_frame; } fs[FLOCK_SLOTS];
static int slot_of(int cell, int make) {
    uint32_t gen = atomic_load(&en_map[cell].gen);
    int free = -1;
    for (int i = 0; i < FLOCK_SLOTS; i++) {
        if (fs[i].have && fs[i].cell == cell && fs[i].gen == gen) return i;
        if (free < 0 && (!fs[i].have || coop_sess_frame_no() - fs[i].t_frame > 600)) free = i;   // (unused for 10 s: let go)
    }
    if (!make || free < 0) return -1;
    memset(&fs[free], 0, sizeof fs[free]);
    fs[free].cell = cell, fs[free].gen = gen, fs[free].have = 0;
    return free;
}
// The copy, at phase 0 (coop_enemy_copy.c pass 2, with its owner's T it shows this frame).
void en_flock_copy(int cell, Enid id, int owner_peer, int64_t T) {
    if (!flock_on() || cell < 0 || cell >= EN_MAP_N) return;
    MFlock f;
    uint64_t age = 0;
    uint64_t en_state_key(Enid id);
    int len = coop_ctr_latest(owner_peer, ENM_FLOCK, en_state_key(id) ^ FLOCK_KEY, &f, sizeof f, &age);
    if (len < (int)offsetof(MFlock, m) || age > 1000000000ull) return;
    if (!enid_eq(f.id, id) || f.n > FLOCK_N || len != (int)(offsetof(MFlock, m) + f.n * sizeof(FMember))) { atomic_fetch_add(&n_bad, 1); return; }
    int s = slot_of(cell, 1);
    if (s < 0) return;
    if (!fs[s].have) fs[s].a = f, fs[s].b = f, fs[s].have = 1, atomic_fetch_add(&n_taken, 1);
    else if (f.ns > fs[s].b.ns) fs[s].a = fs[s].b, fs[s].b = f, atomic_fetch_add(&n_taken, 1);
    fs[s].T = T, fs[s].t_frame = coop_sess_frame_no();
}
static void unq(const int16_t q[4], float out[4]) {
    float n = 0;
    for (int j = 0; j < 4; j++) out[j] = q[j] / 32767.f, n += out[j] * out[j];
    n = n > 1e-12f ? 1.f / sqrtf(n) : 1.f;
    for (int j = 0; j < 4; j++) out[j] *= n;
}
// The copy, before its calc (coop_enemy_copy.c, beside the other writes of its owner's state): each member as its
// owner's at T, then the member update's last step.
void en_flock_write(Cpu *c, uint64_t actor, int cell) {
    if (!flock_on() || cell < 0 || cell >= EN_MAP_N) return;
    int s = slot_of(cell, 0);
    if (s < 0 || !fs[s].have || coop_sess_frame_no() - fs[s].t_frame > 30) return;
    const MFlock *a = &fs[s].a, *b = &fs[s].b;
    float u = b->ns > a->ns ? (float)(fs[s].T - a->ns) / (float)(b->ns - a->ns) : 1.f;
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    uint64_t tab;
    int n = members_of(actor, &tab);
    if (n > b->n) n = b->n;
    if (n > a->n) n = a->n;
    float pose[7];
    en_pose_of(actor, pose);
    for (int i = 0; i < n; i++) {
        uint64_t m = coop_rd_ptr(tab + (uint64_t)i * 8), M = m ? coop_rd_ptr(m + 0x10) : 0;
        if (!m) continue;
        const FMember *x = &a->m[i], *y = &b->m[i];
        float qa[4], qb[4], q[4], r[9], w[12], dot = 0, nq = 0;
        unq(x->q, qa), unq(y->q, qb);
        for (int j = 0; j < 4; j++) dot += qa[j] * qb[j];
        for (int j = 0; j < 4; j++) q[j] = qa[j] + ((dot < 0 ? -qb[j] : qb[j]) - qa[j]) * u, nq += q[j] * q[j];
        nq = nq > 1e-12f ? 1.f / sqrtf(nq) : 1.f;
        for (int j = 0; j < 4; j++) q[j] *= nq;
        en_rot_of_quat(q, r);
        for (int j = 0; j < 3; j++) {
            float rel = (x->p[j] + (y->p[j] - x->p[j]) * u) / 100.f;
            w[j * 4] = r[j * 3], w[j * 4 + 1] = r[j * 3 + 1], w[j * 4 + 2] = r[j * 3 + 2], w[j * 4 + 3] = pose[j] + rel;
        }
        float al = (x->alpha + (y->alpha - x->alpha) * u) / 255.f, sc = (x->scale + (y->scale - x->scale) * u) / 4096.f;
        uint8_t fl = 0;
        coop_rd(m + 0x70, &fl, 1);
        fl = (uint8_t)((fl & 0xf0) | (y->flags & 0x0f));
        memcpy((void *)(uintptr_t)(m + 0x18), w, sizeof w);
        memcpy((void *)(uintptr_t)(m + 0x6c), &al, 4);
        memcpy((void *)(uintptr_t)(m + 0x70), &fl, 1);
        if (!M || (y->flags & 1)) continue;   // (an off member: its model as it is)
        float s3[3] = {sc, sc, sc};
        uint8_t d = 0;
        memcpy((void *)(uintptr_t)(M + 0x1f8), w, sizeof w);
        memcpy((void *)(uintptr_t)(M + 0x228), s3, sizeof s3);
        coop_rd(M + 0x240, &d, 1), d |= 1;
        memcpy((void *)(uintptr_t)(M + 0x240), &d, 1);
        coop_guest_call(c, MOD_MAIN_BASE + FN_MODEL_UPDATE, M, 0, 0, 0);
        atomic_fetch_add(&n_put, 1);
    }
    static uint32_t said_frame;
    uint32_t fr = coop_sess_frame_no();
    if (fr - said_frame >= 600 || !said_frame) {   // (every 10 s: what the flock carry did)
        said_frame = fr | 1;
        rt_log("coop: en: flock: %llu messages sent, %llu taken, %llu refused, %llu member puts; this copy %d members, its owner's %u, at %.2f between its two newest",
               (unsigned long long)atomic_load(&n_sent), (unsigned long long)atomic_load(&n_taken), (unsigned long long)atomic_load(&n_bad),
               (unsigned long long)atomic_load(&n_put), n, b->n, u);
    }
}
// The checker's record (coop_check.c): the first four members' places in the swarm root's frame, as this game draws
// them now; the count, 0 none.
int coop_enemy_flock_probe(uint64_t actor, float out[12]) {
    uint64_t tab;
    int n = members_of(actor, &tab);
    if (!n) return 0;
    float pose[7];
    en_pose_of(actor, pose);
    for (int i = 0; i < 4; i++) {
        uint64_t m = i < n ? coop_rd_ptr(tab + (uint64_t)i * 8) : 0;
        float t[3] = {0, 0, 0};
        if (m) coop_rd(m + 0x24, &t[0], 4), coop_rd(m + 0x34, &t[1], 4), coop_rd(m + 0x44, &t[2], 4);
        for (int j = 0; j < 3; j++) out[i * 3 + j] = m && isfinite(t[j]) ? t[j] - pose[j] : 0.f;
    }
    return n;
}
