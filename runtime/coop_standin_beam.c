// Co-op: a Link's Ultrahand beam, drawn at its stand-in in the other games (ENM_BEAM).
//
// What the game draws [read 2026-12-18, Ghidra; docs/coop/facts/player.md 8, "Ultrahand's beam"]: the Ultrahand
// part's draw main+0x916860 (x0 the part, x1 {dt, +8 the Link}) runs for this game's Link only (a stand-in has no
// part). While the part's state (+0x18) is 3 (the hand flies to part +0x298) or 5 (it holds the actor linked at
// +0xf8) it makes the beam from three effects, emitted by index on one actor per game (the link at
// [[main+0x3a4f4c0]+0x9dc0], through main+0x21d4b88: its XLink holder comps+0x68, effect and sound in one handle pair):
// 9 UltraHand_PlayerConnection (a straight cord from the hand, matrix columns: the side axis, the hand-to-end direction
// times the length, their cross product), 17 UltraHand_PlayerConnectionTop (at the end, state 5 only) and up to 20 of
// 18 UltraHand_FollowDust, one a metre along a quadratic curve from the hand through hand*0.75 + end*0.25 + 1.5 *
// clamp(VX, -1, 1) * side to the end. Seven named floats on that actor's effect user shape the cord: its length,
// its bend VX, VY, VZ (in the cord's own frame), a near-the-limit rate and two fade rates (main+0x21d4ed4 ->
// main+0x6e3efc; the user keeps one value per name, so two cords on that actor share them). The three segments of
// the curve the draw pushes into the global pool at [main+0x395f6f8]+0x1f0 are ray-cast there and are not the beam.
//
// So:
// - This game (beam_hook in coop_spawn.c, after its own Link's draw, under the beam's lock): when the pool holds the
//   three segments the draw just pushed, their first point is the hand and their last the end; both are kept in this
//   Link's frame (its rotation and place, actor +0x2c0 and +0x2b4), with the seven floats as the draw left them. Phase
//   0 sends them, latest-only, every frame while the beam shows and for half a second after.
// - The other games (coop_players_tick, under the beam's lock, as the draw is): the hand and end are put in the
//   stand-in's frame, and the three effects made, placed and ended by the draw's own steps, in handles of this file's
//   own. The seven floats are written only while this game's Link draws no beam of its own: its draw sets them every
//   frame, and its own beam wins.
// The held object's green glow is not carried: what draws it was not found (facts/player.md 8).
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_enm.h"
#include "coop_game.h"
#include "coop_players.h"
#include "coop_sess.h"
#include "coop_spawn.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_standin_beam.h"

#define BEAM_MGR_VAR 0x3a4f4c0     // the global whose +0x9dc0 links the actor the Ultrahand effects are made on
#define BEAM_FX_LINK 0x9dc0
#define BEAM_POOL_SLOT 0x395f6f8   // [[main+slot]]: +0x1f0 the segment count, +0x1f8 the used list (0x18 bytes each)
#define BEAM_EMIT 0x21d4b88        // (x8 the handle pair it fills, w1 the index): an Ultrahand effect made by its index
#define BEAM_SET_MTX 0x28e33e8     // (handle pair, 3x4 rows): its matrix
#define BEAM_SET_POS 0x6d2354      // (handle pair, place)
#define BEAM_SET_FLOAT 0x6e3efc    // (s0 value, XLink holder, &name): a named float on the holder's users
#define FX_CONN 9
#define FX_TOP 17
#define FX_DUST 18
#define DUST_N 20
#define NPAR 7
// The seven names, in main (the draw's own strings): the cord's length, its bend VX, VY, VZ, the near-the-limit rate,
// the cord's transparency rate and its draw rate.
static const uint32_t par_name_off[NPAR] = {0x2cc1d4b, 0x2bfb435, 0x2ca160c, 0x2c675f3, 0x2cb1cc7, 0x2c6f6da, 0x2c57460};
#define PAR_LEN 0
#define PAR_VX 1

typedef struct {
    uint64_t key;           // BEAM_KEY (the latest-only slot)
    int64_t ns;             // the sender's frame stamp
    uint8_t state, pad[7];  // 3 aiming, 5 holding, 0 none
    float hand[3], end[3];  // in the sender's Link's frame
    float par[NPAR];
} MBeam;
#define BEAM_KEY 0x4d414542ull   // "BEAM"

// ---- This game's Link ------------------------------------------------------------------------------------------------
static PlatMutex mine_lk = PLAT_MUTEX_INIT;
static MBeam mine;                // under mine_lk: the last draw's beam
static _Atomic uint64_t mine_ns;  // the PC's counter when this Link's draw last showed a beam
static _Atomic uint32_t n_sent, n_drawn, n_bad, n_parsless;
static uint64_t par_holder;       // (the holder the indexes below were found on; under mine_lk)
static int par_ix[NPAR];

// The actor the Ultrahand effects are made on, and its XLink holder (comps+0x68); 0 none.
static uint64_t fx_holder(void) {
    uint64_t g = coop_rd_ptr(MOD_MAIN_BASE + BEAM_MGR_VAR), a = g ? coop_link_actor(g + BEAM_FX_LINK) : 0;
    uint64_t k = a ? coop_actor_comps(a) : 0;
    return k ? coop_rd_ptr(k + 0x68) : 0;
}
// A named float's index on a holder (its names at [holder+0x60]: count +0x18, the strings' objects at [+0x20], each
// with its characters at +8), as main+0x6e3fd4 finds it; -1 none.
static int par_index(uint64_t holder, const char *want) {
    uint64_t t = coop_rd_ptr(holder + 0x60), arr = t ? coop_rd_ptr(t + 0x20) : 0;
    int32_t n = 0;
    if (!arr || !coop_rd(t + 0x18, &n, 4) || n <= 0 || n > 256) return -1;
    for (int i = 0; i < n; i++) {
        char s[48] = "";
        uint64_t e = coop_rd_ptr(arr + 8ull * (uint64_t)i), p = e ? coop_rd_ptr(e + 8) : 0;
        if (p && coop_rd(p, s, sizeof s - 1) && !strcmp(s, want)) return i;
    }
    return -1;
}
static void to_local(const float pos[3], const float r[9], const float w[3], float l[3]) {   // l = R^T (w - pos)
    float d[3] = {w[0] - pos[0], w[1] - pos[1], w[2] - pos[2]};
    for (int j = 0; j < 3; j++) l[j] = r[j] * d[0] + r[3 + j] * d[1] + r[6 + j] * d[2];
}
static void to_world(const float pos[3], const float r[9], const float l[3], float w[3]) {   // w = pos + R l
    for (int j = 0; j < 3; j++) w[j] = pos[j] + r[3 * j] * l[0] + r[3 * j + 1] * l[1] + r[3 * j + 2] * l[2];
}
// From coop_spawn.c beam_hook, after the draw ran, under the beam's lock: part and ctx are the draw's x0 and x1.
void coop_beam_drawn(uint64_t part, uint64_t ctx) {
    uint64_t me = coop_player_actor();
    if (!me || !ctx || coop_rd_ptr(ctx + 8) != me) return;
    int32_t st = 0, cnt = 0;
    uint64_t pool = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + BEAM_POOL_SLOT)), used = pool ? coop_rd_ptr(pool + 0x1f8) : 0;
    float a[6], b[6], pos[3], r[9];
    MBeam m;
    memset(&m, 0, sizeof m);
    m.key = BEAM_KEY;
    if (coop_rd(part + 0x18, &st, 4) && (st == 3 || st == 5) && used && coop_rd(pool + 0x1f0, &cnt, 4) && cnt == 3 &&
        coop_rd(coop_rd_ptr(used), a, 24) && coop_rd(coop_rd_ptr(used + 16), b, 24) &&
        coop_rd(me + COOP_ACTOR_POS, pos, 12) && coop_rd(me + COOP_ACTOR_ROT, r, 36)) {
        m.state = (uint8_t)st;
        to_local(pos, r, a, m.hand), to_local(pos, r, b + 3, m.end);
    }
    uint64_t h = m.state ? fx_holder() : 0, eu = h ? coop_rd_ptr(h + 0x70) : 0, vals = eu ? coop_rd_ptr(eu + 0x98) : 0;
    plat_mutex_lock(&mine_lk);
    if (h && h != par_holder) {
        par_holder = h;
        for (int k = 0; k < NPAR; k++) {
            char nm[48] = "";
            coop_rd(MOD_MAIN_BASE + par_name_off[k], nm, sizeof nm - 1);
            par_ix[k] = par_index(h, nm);
        }
    }
    int got = 0;
    for (int k = 0; k < NPAR && vals; k++) got += par_ix[k] >= 0 && coop_rd(vals + 4ull * (uint64_t)par_ix[k], &m.par[k], 4);
    if (m.state && got != NPAR) atomic_fetch_add_explicit(&n_parsless, 1, memory_order_relaxed);
    if (m.state && got != NPAR) m.par[PAR_LEN] = NAN;   // (told as none: the other game keeps its own)
    mine = m;
    plat_mutex_unlock(&mine_lk);
    if (m.state) atomic_store(&mine_ns, plat_now_ns());
}
// Phase 0 (coop_players_phase0): this Link's beam sent while it shows and for half a second after.
void coop_beam_owner_tick(void) {
    MBeam m;
    plat_mutex_lock(&mine_lk);
    m = mine;
    plat_mutex_unlock(&mine_lk);
    uint64_t now = plat_now_ns(), at = atomic_load(&mine_ns);
    if (!m.state && (!at || now - at > 500000000ull)) return;
    if (m.state && now - at > 200000000ull) m.state = 0;   // (no draw for 0.2 s: a load or a menu; told as none)
    m.ns = (int64_t)coop_sess_frame_ns();
    if (coop_ctr_send(0, ENM_BEAM, 0, &m, sizeof m)) {
        uint32_t k = atomic_fetch_add_explicit(&n_sent, 1, memory_order_relaxed);
        if (k < 3 || (k & 4095) == 0) rt_log("coop: beam: this Link's Ultrahand beam told to the other games (%u so far; %u of its draws had no cord floats)", k + 1, atomic_load(&n_parsless));
    }
}

// ---- The stand-ins ---------------------------------------------------------------------------------------------------
typedef struct { _Alignas(16) uint8_t conn[16], top[16], dust[DUST_N][16]; int on; } BeamFx;
static BeamFx fx[COOP_MAX_PLAYERS];

static int fx_live(const uint8_t h[16]) { return coop_fx_alive(h) || coop_fx_alive(h + 8); }
static void fx_end(Cpu *c, uint8_t h[16]) {
    if (fx_live(h)) coop_fx_stop(c, (uint64_t)(uintptr_t)h);
    coop_fx_pair_blank(h);
}
static void fx_end_all(Cpu *c, BeamFx *f) {
    fx_end(c, f->conn), fx_end(c, f->top);
    for (int k = 0; k < DUST_N; k++) fx_end(c, f->dust[k]);
    f->on = 0;
}
// The emit takes the effect's index in w1 and writes the handle pair through x8, the result register [read: its code,
// main+0x21d4b9c "mov x21, x8" and the cmp of w20 = w1 against 0x2c]. Passing the pair in x0 left x8 at 0, and the
// emit's first store wrote address 0 (the crash of 2026-12-18 in the play of the merged build).
static void fx_make(Cpu *c, uint8_t h[16], int index) {
    if (fx_live(h)) return;
    uint64_t x8 = c->x[8];
    c->x[8] = (uint64_t)(uintptr_t)h;
    coop_guest_call(c, MOD_MAIN_BASE + BEAM_EMIT, 0, (uint64_t)index, 0, 0);
    c->x[8] = x8;
}
static float norm3(float v[3]) {
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l >= 1.1920929e-07f) v[0] /= l, v[1] /= l, v[2] /= l;
    return l;
}
static void cross3(const float a[3], const float b[3], float o[3]) {
    o[0] = a[1] * b[2] - a[2] * b[1], o[1] = a[2] * b[0] - a[0] * b[2], o[2] = a[0] * b[1] - a[1] * b[0];
}
static void bez(const float p0[3], const float c1[3], const float p2[3], float t, float o[3]) {
    float u = 1 - t;
    for (int j = 0; j < 3; j++) o[j] = p0[j] * u * u + c1[j] * 2 * t * u + p2[j] * t * t;
}
static float clamp01(float t) { return t < 0 ? 0 : t > 1 ? 1 : t; }
// A 3x4 matrix (rows) from three columns and a place.
static void mtx_of(float m[12], const float c0[3], const float c1[3], const float c2[3], const float p[3]) {
    for (int j = 0; j < 3; j++) m[4 * j] = c0[j], m[4 * j + 1] = c1[j], m[4 * j + 2] = c2[j], m[4 * j + 3] = p[j];
}
static int finite_n(const float *v, int n, float lim) {
    for (int j = 0; j < n; j++) if (!isfinite(v[j]) || fabsf(v[j]) > lim) return 0;
    return 1;
}
// What was received, checked (rule 7): its length, its state, and numbers finite and in reach (the hand within 3 m of
// the Link, the end within 100 m of it, the floats within 1000).
static int beam_ok(const MBeam *m, int len) {
    if (len != (int)sizeof *m || m->key != BEAM_KEY || (m->state != 0 && m->state != 3 && m->state != 5)) return 0;
    if (!m->state) return 1;
    if (!finite_n(m->hand, 3, 3.f) || !finite_n(m->end, 3, 100.f)) return 0;
    return isnan(m->par[PAR_LEN]) || finite_n(m->par, NPAR, 1000.f);
}
// One stand-in's beam, drawn by the draw's steps (main+0x916860) at its hand and end.
static void beam_draw(Cpu *c, BeamFx *f, uint64_t sa, const MBeam *m, int set_par) {
    float sp[3], sr[9], h[3], e[3];
    if (!coop_rd(sa + COOP_ACTOR_POS, sp, 12) || !coop_rd(sa + COOP_ACTOR_ROT, sr, 36) || !finite_n(sp, 3, 1e6f) || !finite_n(sr, 9, 2.f)) { fx_end_all(c, f); return; }
    to_world(sp, sr, m->hand, h), to_world(sp, sr, m->end, e);
    float d[3] = {e[0] - h[0], e[1] - h[1], e[2] - h[2]};
    float len = norm3(d);
    if (len < 1.1920929e-07f) d[0] = 0, d[1] = 0, d[2] = 1;
    float side[3] = {-d[2], 0, d[0]};
    if (norm3(side) < 1.1920929e-07f) side[0] = 1, side[1] = 0, side[2] = 0;
    if (set_par && !isnan(m->par[PAR_LEN])) {   // (the cord's floats on the effects' actor: only while this game's Link draws none)
        static uint64_t names[NPAR];
        uint64_t holder = fx_holder();
        for (int k = 0; k < NPAR && holder; k++) {
            names[k] = MOD_MAIN_BASE + par_name_off[k];
            float v = k == PAR_LEN ? len : m->par[k];
            coop_guest_call6f(c, MOD_MAIN_BASE + BEAM_SET_FLOAT, v, 0, holder, (uint64_t)(uintptr_t)&names[k], 0, 0, 0, 0);
        }
    }
    static __thread _Alignas(16) float mt[12], pt[4];
    {   // the cord: from the hand, its second column the direction times the length
        float dl[3] = {d[0] * len, d[1] * len, d[2] * len}, c2[3];
        cross3(side, d, c2);
        mtx_of(mt, side, dl, c2, h);
        fx_make(c, f->conn, FX_CONN);
        coop_guest_call(c, MOD_MAIN_BASE + BEAM_SET_MTX, (uint64_t)(uintptr_t)f->conn, (uint64_t)(uintptr_t)mt, 0, 0);
    }
    if (m->state == 5) {   // the end's glow, held only
        memcpy(pt, e, 12), pt[3] = 0;
        fx_make(c, f->top, FX_TOP);
        coop_guest_call(c, MOD_MAIN_BASE + BEAM_SET_POS, (uint64_t)(uintptr_t)f->top, (uint64_t)(uintptr_t)pt, 0, 0);
    } else fx_end(c, f->top);
    // the dust, one a metre along the curve (its middle point bent by the cord's VX along the side axis)
    float vx = isnan(m->par[PAR_LEN]) ? 0 : fmaxf(-1.f, fminf(1.f, m->par[PAR_VX])), mid[3];
    for (int j = 0; j < 3; j++) mid[j] = h[j] * 0.75f + e[j] * 0.25f + vx * side[j] * 1.5f;
    int n = len >= 1.f ? (int)fminf(floorf(len), (float)DUST_N) : 0;
    float inv = len > 1.1920929e-07f ? 1.f / len : 1.f, prev[3] = {h[0], h[1], h[2]};
    for (int k = 0; k < n; k++) {
        float p0[3], p1[3], dd[3], sd[3], c1[3];
        bez(h, mid, e, clamp01((float)(k + 1) * inv), p0), bez(h, mid, e, clamp01((float)(k + 2) * inv), p1);
        for (int j = 0; j < 3; j++) dd[j] = p1[j] - prev[j];
        if (norm3(dd) < 1.1920929e-07f) dd[0] = 0, dd[1] = 0, dd[2] = 1;
        sd[0] = dd[2], sd[1] = 0, sd[2] = -dd[0];
        if (norm3(sd) < 1.1920929e-07f) sd[0] = 1, sd[1] = 0, sd[2] = 0;
        cross3(dd, sd, c1);
        mtx_of(mt, sd, c1, dd, p0);
        fx_make(c, f->dust[k], FX_DUST);
        coop_guest_call(c, MOD_MAIN_BASE + BEAM_SET_MTX, (uint64_t)(uintptr_t)f->dust[k], (uint64_t)(uintptr_t)mt, 0, 0);
        memcpy(prev, p0, 12);
    }
    for (int k = n; k < DUST_N; k++) fx_end(c, f->dust[k]);
    f->on = 1;
}
// Each tick of the players (coop_players_tick): every stand-in's owner's beam, made, placed or ended; the beam of a
// stand-in gone, ended (its effects are on the effects' actor, not on the stand-in, so nothing else ends them).
void coop_beam_standins_tick(Cpu *c) {
    static __thread _Alignas(16) MBeam m;
    int want[COOP_MAX_PLAYERS] = {0};
    MBeam got[COOP_MAX_PLAYERS];
    uint64_t actor[COOP_MAX_PLAYERS] = {0};
    // (the newest frame stamp taken from each sender, per incarnation: the latest-only slot keeps what arrived last, so
    // a late packet would otherwise bring back an ended beam or end a newer one)
    static uint64_t inc_of[COOP_MAX_PLAYERS + 1];
    static int64_t newest[COOP_MAX_PLAYERS + 1];
    static MBeam last[COOP_MAX_PLAYERS + 1];
    // (when the report drawn was taken, by this PC's counter: it ends 0.3 s after, whatever arrives later. An older or a
    // repeated packet refreshed the slot's age while the report drawn stayed the old one, so an ended beam could be
    // drawn again: Codex's review of 2026-12-18)
    static uint64_t taken_ns[COOP_MAX_PLAYERS + 1];
    uint64_t now_ns = plat_now_ns();
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        uint64_t inc = coop_ctr_incarnation(id);
        if (inc != inc_of[id]) inc_of[id] = inc, newest[id] = 0, taken_ns[id] = 0, memset(&last[id], 0, sizeof last[id]);
        int si = coop_players_standin_of(id);
        if (si < 0 || si >= COOP_MAX_PLAYERS || coop_player_unshown(id)) continue;   // (its owner in another map or a cutscene: nothing drawn)
        uint64_t age = 0;
        int len = coop_ctr_latest(id, ENM_BEAM, BEAM_KEY, &m, sizeof m, &age);
        if (len <= 0 || age > 300000000ull) continue;   // (none, or 0.3 s old: no beam)
        if (!beam_ok(&m, len)) {
            uint32_t k = atomic_fetch_add_explicit(&n_bad, 1, memory_order_relaxed);
            if (k < 5) rt_log("coop: beam: player %d's beam refused: its length, state or numbers are out of range", id);
            continue;
        }
        if (m.ns > newest[id]) newest[id] = m.ns, last[id] = m, taken_ns[id] = now_ns;   // (an older or the same one: the newer one stands, its time unchanged)
        if (!last[id].state || now_ns - taken_ns[id] > 300000000ull) continue;
        want[si] = 1, got[si] = last[id], actor[si] = coop_players_standin_live(si);
    }
    int any = 0;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) any |= want[i] || fx[i].on;
    if (!any) return;
    coop_beam_lock();   // (the draw makes and places the same actor's effects on a worker thread)
    // (this game's Link's draw sets the cord's floats every frame while its beam shows: then they are left to it; read
    // under the lock, so a draw that ended while this waited for it counts)
    uint64_t at = atomic_load(&mine_ns);
    int set_par = !at || plat_now_ns() - at > 200000000ull;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        if (want[i] && actor[i]) {
            beam_draw(c, &fx[i], actor[i], &got[i], set_par);
            set_par = 0;   // (one beam's floats: the first stand-in's)
            uint32_t k = atomic_fetch_add_explicit(&n_drawn, 1, memory_order_relaxed);
            if (k < 3 || (k & 4095) == 0) rt_log("coop: beam: a stand-in's Ultrahand beam drawn (%u ticks so far; %u refused)", k + 1, atomic_load(&n_bad));
        } else if (fx[i].on) fx_end_all(c, &fx[i]);
    }
    coop_beam_unlock();
}
