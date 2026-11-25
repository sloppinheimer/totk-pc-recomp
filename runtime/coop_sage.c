// The Sages seen from the other game (docs/coop/sages.md). Each player's Sages follow them in their own game; the other
// games show each of them as a copy: the same avatar, made by name, that never thinks, shown at its owner's place at
// the owner's time T (as the stand-in is) and playing its owner's animation. A Sage copy belongs to the player whose
// Sage it is, always: it is no entry of the enemy sync (no EnCell, no en_tab row), so it is never handed over, rolled
// or counted as an enemy, and the census leaves it out (coop_check.c census_frame).
//
// The owner's side, every SAGE_EVERY frames: the follower manager's five slots (sages.md, "Can an avatar be held"),
// the manager taken as main+0xd3438c takes it: the scene [[main+0x3add238]+0x1e8], its component 0x16
// ([[scene+0x58]+0xb0], present when the scene has more than 0x16), cast by its vtable's first function with the type
// object [main+0x3963328] [read]. Slot k at manager+0x1c8+0x120*k is a handle {+8 reference, +0x10 serial}: the actor
// [ref+0x40] while [ref+0x48] is that serial [read: main+0xd344a0]. A slot may hold the Sage's vow (Sage_Soul_*)
// instead of its avatar (main+0xd344a0 puts both in one slot), so only an actor of the avatar's name is sent, and never
// a copy of another player's. A Sage is sent while it is live (state 2..6), within SAGE_NEAR_M of this Link and drawn
// (its model controller's hidden byte [comps+0x280]+0x9b clear): its index, place, turn, the frame stamp and SAGE_ANIM
// animation slots (coop_standin_anim.c coop_anim_pack_k), unreliable and latest-only (ENM_SAGE). There are five slots,
// so at most five a player. Its place is read on the players' tick with that frame's stamp, not at phase 0 as the
// Link's is: a frame off at times (coop_players.c, "The stand-ins' clock").
//
// The viewer's side, on the tick: a Sage stated by a player whose stand-in is shown here (not in another map, not in a
// cutscene: coop_players.c coop_player_unshown) and within SAGE_NEAR_M + 20 of this Link is asked for by name at its
// place (coop_request_create, as the game's own Sage create does but for its create reason, "DynamicGenerateSage",
// main+0xd31040, which this leaves empty); made, it is put at its owner's place at that owner's T between the two
// newest states (COOP_FORCE_MATRIX) and its owner's slots are played on it (coop_anim_apply, as on a stand-in). It is
// deleted when its owner has stated it no more for SAGE_GONE_NS, when its stand-in is not shown, or when it is far.
// A copy gone here or a request that failed is asked for again only after SAGE_RETRY_NS (counted), so a game that
// takes it away again and again does not make one every tick.
//
// It never thinks, from its first calc on [read: sages.md]: its brain registers it with this game's follower manager by
// name (OneShotAddFollowPlayer, main+0xd3438c), and a second avatar in a Sage's slot gets one of the two deleted, so a
// copy of the other player's Tulin would take this player's Tulin's place, or delete it.
// - At each calc's entry (coop_enemy.c coop_enemy_calc) its interrupt graph's runner is emptied as the enemy copies'
//   is (coop_enemy_copy.c four_writes), with no warm-up: an enemy copy keeps one because it may become its game's own
//   again, a Sage copy never does. Only when the runner record's actor ([ctrl+0x1f8]) is the copy: the offsets were
//   read for enemies (counted when not found).
// - Its behaviour-graph runners and action request are turned away (coop_enemy_copy.c en_copy_hook), and a node of its
//   own that ticks anyway is refused and counted (coop_sage_node_tick, the node tick main+0x1920).
// - OneShotAddFollowPlayer's calc refuses it (coop_sage_follow_hook), leaving the node's result as its failed path
//   does (+0x18 |= 0xc0000000) [read: main+0xd3438c]. Counted; and a copy found in this game's follower slot anyway is
//   counted, logged and deleted.
// Not read: whether this game's Link can use a copy (a Sage's skill prompt, Yunobo's ride, mounting Mineru's construct)
// through the copy's own components (sages.md); whether the copy's own animation graph writes its slots between two
// plays (counted: "slots rewritten").
// TOTK_COOP_SAGES=0: none of it.
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"

#define SAGE_N 5
#define SAGE_ANIM 7                          // (TotK Online sends seven slots to a stand-in; read for behaviour only)
#define SAGE_EVERY 6                         // (frames between two states: 10 a second at 60)
#define SAGE_NEAR_M 80.0f
#define SAGE_GONE_NS 2000000000ull
#define SAGE_RETRY_NS 2000000000ull
static const char *const sage_name[SAGE_N] = {"Npc_Tulin_Sage", "Npc_Goron_Yunbo_Sage", "Npc_Zora_Prince_Sage", "Npc_Gerudo_Queen_Young", "Npc_RaumiGolem_Sage"};

typedef struct { uint8_t idx, pad[3]; float pos[3], q[4]; CoopAnim anim[SAGE_ANIM]; } SageOne;
typedef struct { uint32_t seq; uint8_t n, pad[3]; uint64_t frame_ns; SageOne s[SAGE_N]; } MSage;   // n of s are sent

static int sages_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = cfg_get("TOTK_COOP_SAGES"); v = !(e && *e == '0'); }
    return v;
}
static void mat_q(const float r[9], float q[4]);
static void q_mat(const float q[4], float r[9]);
int coop_sage_is_copy(uint64_t actor);

// ---- The follower manager --------------------------------------------------------------------------------------------
static uint64_t follow_mgr(Cpu *c) {
    uint64_t module = coop_rd_ptr(MOD_MAIN_BASE + COOP_SCENE_SLOT), scene = module ? coop_rd_ptr(module + 0x1e8) : 0;
    int32_t ncomp = 0;
    if (!scene || !coop_rd(scene + 0x50, &ncomp, 4) || ncomp <= 0x16) return 0;
    uint64_t arr = coop_rd_ptr(scene + 0x58), comp = arr ? coop_rd_ptr(arr + 0xb0) : 0;
    uint64_t type = coop_rd_ptr(MOD_MAIN_BASE + 0x3963328), fn = comp ? coop_rd_ptr(coop_rd_ptr(comp)) : 0;
    if (!comp || !type || !coop_rd_ptr(type) || fn < MOD_MAIN_BASE || fn - MOD_MAIN_BASE >= 0x10000000ull) return 0;   // (its type object made: the game has asked it once)
    uint64_t m = coop_guest_call(c, fn, comp, type, 0, 0);
    return m > 0x10000 ? m : 0;
}
static uint64_t slot_actor(uint64_t mgr, int k) {
    uint64_t h = mgr + 0x1c8 + 0x120ull * (uint64_t)k, ref = coop_rd_ptr(h + 8);
    int32_t ser = -1, rs = 0, st = 0;
    if (!ref || !coop_rd(h + 0x10, &ser, 4) || ser == -1 || !coop_rd(ref + 0x48, &rs, 4) || rs != ser) return 0;
    uint64_t a = coop_rd_ptr(ref + 0x40);
    return a && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6 ? a : 0;
}

// ---- The owner's side ------------------------------------------------------------------------------------------------
static _Atomic uint64_t n_bytes, n_states;
static void owner_tick(Cpu *c, uint64_t me, uint64_t mgr) {
    static uint32_t seq;
    float lp[3];
    if (!mgr || !me || !coop_rd(me + COOP_ACTOR_POS, lp, 12)) return;
    MSage m;
    memset(&m, 0, sizeof m);
    m.frame_ns = coop_sess_frame_ns();
    for (int k = 0; k < SAGE_N; k++) {
        uint64_t a = slot_actor(mgr, k), gmc = a ? coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x280) : 0;
        float p[3], r[9];
        uint8_t hidden = 0;
        char nm[48];
        if (!a || coop_sage_is_copy(a) || strcmp(coop_actor_name(a, nm, sizeof nm), sage_name[k])) continue;   // (the avatar only: not its vow, not a copy)
        if (!coop_rd(a + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_ROT, r, 36) || (gmc && coop_rd(gmc + 0x9b, &hidden, 1) && hidden)) continue;
        float dx = p[0] - lp[0], dy = p[1] - lp[1], dz = p[2] - lp[2];
        if (dx * dx + dy * dy + dz * dz > SAGE_NEAR_M * SAGE_NEAR_M || !isfinite(p[0])) continue;
        SageOne *o = &m.s[m.n++];
        o->idx = (uint8_t)k, memcpy(o->pos, p, 12), mat_q(r, o->q);
        CoopAnim all[COOP_ANIM_SLOTS];
        void coop_anim_pack_k(uint64_t actor, CoopAnim *out, int k);
        coop_anim_pack_k(a, all, k + 1);
        memcpy(o->anim, all, sizeof o->anim);
    }
    m.seq = ++seq;
    int len = (int)(offsetof(MSage, s) + (size_t)m.n * sizeof(SageOne));
    if (m.n && coop_ctr_send(0, ENM_SAGE, 0, &m, len)) atomic_fetch_add(&n_bytes, (uint64_t)len), atomic_fetch_add(&n_states, 1);
}

// ---- The viewer's side -----------------------------------------------------------------------------------------------
// (one per player and Sage: its owner's two newest states, heard on the net thread under lk, and its copy here, the tick's)
typedef struct {
    _Atomic uint32_t seq;   // the newest state's (0 none)
    SageOne st[2];          // [0] the newest, [1] the one before
    uint64_t f_ns[2], heard_ns;
    int nst;
    int have;               // (tick) 1 asked for, 2 made
    uint64_t retry_ns;      // (tick) not asked for again before this
    _Alignas(16) uint8_t handle[0x40], link[0x40];
    _Atomic uint64_t actor; // the copy here, 0 none (read by the hooks on any thread)
    uint32_t gen;
    uint16_t played[SAGE_ANIM];
} SageCopy;
static SageCopy sc[COOP_MAX_PLAYERS + 1][SAGE_N];
static PlatMutex lk = PLAT_MUTEX_INIT;
static _Atomic int n_copies;   // (copies made here now: the hooks' quick no)
static _Atomic uint32_t n_heard, n_bad, n_made, n_deleted, n_remade, n_refused_follow, n_turned, n_emptied, n_nobrain, n_node, n_in_slot, n_rewritten;

int coop_sage_msg(const CoopCtrMsg *msg) {   // (en_fx_msg, the net thread) 1: it was one
    if (msg->type != ENM_SAGE) return 0;
    if (!sages_on()) return 1;
    const MSage *m = (const MSage *)msg->d;
    int id = msg->from_id;
    // (checked where it is received, docs/coop/README.md rule 7: the sender a player, the count within the bytes; each
    // index one of the five, each place and turn finite and within the world, each slot's frame and rate finite and in
    // range and its clip a plausible index; a bad one is dropped whole)
    if (id < 1 || id > COOP_MAX_PLAYERS || msg->len < (int)offsetof(MSage, s) || m->n > SAGE_N ||
        msg->len < (int)(offsetof(MSage, s) + (size_t)m->n * sizeof(SageOne))) { atomic_fetch_add(&n_bad, 1); return 1; }
    uint64_t now = plat_now_ns();
    for (int i = 0; i < m->n; i++) {
        const SageOne *o = &m->s[i];
        int ok = o->idx < SAGE_N;
        for (int k = 0; k < 3 && ok; k++) ok = isfinite(o->pos[k]) && fabsf(o->pos[k]) < 100000.f;
        for (int k = 0; k < 4 && ok; k++) ok = isfinite(o->q[k]) && fabsf(o->q[k]) <= 1.01f;
        for (int k = 0; k < SAGE_ANIM && ok; k++) {
            const CoopAnim *a = &o->anim[k];
            ok = a->idx == 0xffff || (a->idx < 0x4000 && isfinite(a->frame) && a->frame >= 0 && a->frame < 100000.f && isfinite(a->rate) && fabsf(a->rate) <= 600.f);
        }
        if (!ok) { atomic_fetch_add(&n_bad, 1); continue; }
        SageCopy *s = &sc[id][o->idx];
        plat_mutex_lock(&lk);
        s->st[1] = s->st[0], s->f_ns[1] = s->f_ns[0];
        s->st[0] = *o, s->f_ns[0] = m->frame_ns, s->heard_ns = now;
        s->nst = s->nst < 2 ? s->nst + 1 : 2;
        atomic_store(&s->seq, m->seq ? m->seq : 1);
        plat_mutex_unlock(&lk);
        atomic_fetch_add(&n_heard, 1);
    }
    return 1;
}
int coop_sage_is_copy(uint64_t actor) {
    if (!actor || !atomic_load_explicit(&n_copies, memory_order_relaxed)) return 0;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++)
        for (int k = 0; k < SAGE_N; k++) if (atomic_load_explicit(&sc[id][k].actor, memory_order_relaxed) == actor) return 1;
    return 0;
}
static void copy_drop(Cpu *c, SageCopy *s, const char *why, int id, int k) {
    uint64_t a = atomic_load(&s->actor);
    if (s->have == 1) coop_handle_release(c, s->handle);
    if (a) {
        uint32_t g = 0;
        if (coop_rd(a + 0x10, &g, 4) && g == s->gen) coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, COOP_DELETE_REASON, 0, 0);
        atomic_store(&s->actor, 0), atomic_fetch_sub(&n_copies, 1), atomic_fetch_add(&n_deleted, 1);
        rt_log("coop: sage: player %d's %s copy deleted here (%s)", id, sage_name[k], why);
    }
    s->have = 0;
}
static void place_at_t(SageCopy *s, int id, SageOne *out) {   // (its owner's place at that owner's T, between its two newest states)
    int64_t coop_player_t_ns(int net_id);
    int64_t T = coop_player_t_ns(id);
    plat_mutex_lock(&lk);
    *out = s->st[0];
    if (T > 0 && s->nst == 2 && s->f_ns[0] > s->f_ns[1] && s->f_ns[1] && (uint64_t)T < s->f_ns[0]) {
        float f = (uint64_t)T <= s->f_ns[1] ? 0.f : (float)((double)((uint64_t)T - s->f_ns[1]) / (double)(s->f_ns[0] - s->f_ns[1]));
        const SageOne *a = &s->st[1], *b = &s->st[0];
        float dot = 0, l = 0;
        for (int k = 0; k < 4; k++) dot += a->q[k] * b->q[k];
        float sg = dot < 0 ? -1.f : 1.f;
        for (int k = 0; k < 3; k++) out->pos[k] = a->pos[k] + (b->pos[k] - a->pos[k]) * f;
        for (int k = 0; k < 4; k++) out->q[k] = a->q[k] * (1 - f) + b->q[k] * sg * f, l += out->q[k] * out->q[k];
        l = sqrtf(l);
        for (int k = 0; k < 4; k++) out->q[k] = l > 0 ? out->q[k] / l : k == 3;
        if (f < 0.5f) memcpy(out->anim, a->anim, sizeof out->anim);
    }
    plat_mutex_unlock(&lk);
}
static void viewer_tick(Cpu *c, uint64_t me, uint64_t mgr) {
    uint64_t now = plat_now_ns();
    int coop_player_unshown(int net_id);
    float lp[3];
    int have_lp = me && coop_rd(me + COOP_ACTOR_POS, lp, 12);
    if (mgr && atomic_load(&n_copies))   // (a copy in this game's own follower slot: registered after all; counted, deleted)
        for (int k = 0; k < SAGE_N; k++) {
            uint64_t a = slot_actor(mgr, k);
            if (!a || !coop_sage_is_copy(a)) continue;
            uint32_t q = atomic_fetch_add(&n_in_slot, 1);
            rt_log("coop: sage: a copy (%s %llx) holds this game's follower slot %d: deleted (%u so far)", sage_name[k], (unsigned long long)a, k, q + 1);
            for (int id = 1; id <= COOP_MAX_PLAYERS; id++) for (int j = 0; j < SAGE_N; j++) if (atomic_load(&sc[id][j].actor) == a) copy_drop(c, &sc[id][j], "found in this game's follower slot", id, j);
        }
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++)
        for (int k = 0; k < SAGE_N; k++) {
            SageCopy *s = &sc[id][k];
            uint32_t seq = atomic_load(&s->seq);
            if (!seq && !s->have) continue;
            SageOne st;
            place_at_t(s, id, &st);
            plat_mutex_lock(&lk);
            uint64_t heard = s->heard_ns;
            plat_mutex_unlock(&lk);
            float dx = have_lp ? st.pos[0] - lp[0] : 0, dy = have_lp ? st.pos[1] - lp[1] : 0, dz = have_lp ? st.pos[2] - lp[2] : 0;
            const char *why = now - heard > SAGE_GONE_NS ? "its owner states it no more" : coop_player_unshown(id) ? "its player's stand-in is not shown here" :
                              dx * dx + dy * dy + dz * dz > (SAGE_NEAR_M + 20) * (SAGE_NEAR_M + 20) ? "far from this Link" : NULL;
            if (why) {
                if (s->have) copy_drop(c, s, why, id, k);
                if (now - heard > SAGE_GONE_NS) atomic_store(&s->seq, 0);
                continue;
            }
            float r[9];
            q_mat(st.q, r);
            if (!s->have) {
                if (now < s->retry_ns) continue;
                memset(s->handle, 0, sizeof s->handle), memset(s->link, 0, sizeof s->link);
                if (coop_request_create(c, sage_name[k], st.pos, r, s->handle)) s->have = 1;
                else s->retry_ns = now + SAGE_RETRY_NS;
                continue;
            }
            uint64_t a = atomic_load(&s->actor);
            if (s->have == 1) {
                int hs = coop_handle_status(s->handle);
                if (hs != 3) { if (hs == 4) coop_handle_release(c, s->handle), s->have = 0, s->retry_ns = now + SAGE_RETRY_NS; continue; }
                uint64_t ref = 0;
                a = coop_claim(c, s->handle, s->link, &ref);
                if (!a) { coop_handle_release(c, s->handle), s->have = 0, s->retry_ns = now + SAGE_RETRY_NS; continue; }
                coop_rd(a + 0x10, &s->gen, 4);
                memset(s->played, 0xff, sizeof s->played);
                atomic_store(&s->actor, a), atomic_fetch_add(&n_copies, 1), s->have = 2;
                uint32_t n = atomic_fetch_add(&n_made, 1);
                rt_log("coop: sage: player %d's %s made here as a copy, at %.1f %.1f %.1f (%u made; it never thinks: its brain emptied at each calc, its runners and its follower registration refused)",
                       id, sage_name[k], st.pos[0], st.pos[1], st.pos[2], n + 1);
            }
            int32_t ast = 0;
            uint32_t g = 0;
            if (!coop_rd(a + COOP_ACTOR_STATE, &ast, 4) || ast < 2 || ast > 6 || !coop_rd(a + 0x10, &g, 4) || g != s->gen) {   // (gone here: asked for again after SAGE_RETRY_NS)
                atomic_store(&s->actor, 0), atomic_fetch_sub(&n_copies, 1), s->have = 0, s->retry_ns = now + SAGE_RETRY_NS;
                atomic_fetch_add(&n_remade, 1);
                continue;
            }
            {   // (its slots as this tick finds them: one whose clip is not what was played on it last is counted)
                int coop_anim_slots(uint64_t actor, uint16_t *idx, float *w, int max);
                uint16_t ix[SAGE_ANIM];
                float wt[SAGE_ANIM];
                int ns = coop_anim_slots(a, ix, wt, SAGE_ANIM);
                for (int i = 0; i < ns; i++) if (s->played[i] != 0xffff && ix[i] != s->played[i]) atomic_fetch_add(&n_rewritten, 1);
            }
            _Alignas(16) float mtx[12];
            for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) mtx[i * 4 + j] = r[i * 3 + j]; mtx[i * 4 + 3] = st.pos[i]; }
            coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, a, (uint64_t)(uintptr_t)mtx, 0, 0);
            CoopAnim all[COOP_ANIM_SLOTS];
            for (int i = 0; i < COOP_ANIM_SLOTS; i++) all[i] = i < SAGE_ANIM ? st.anim[i] : (CoopAnim){.idx = 0xffff};
            for (int i = 0; i < SAGE_ANIM; i++) s->played[i] = st.anim[i].idx;
            void coop_anim_apply(Cpu *c, uint64_t standin, const CoopAnim *in, int64_t age_ns);
            coop_anim_apply(c, a, all, (int64_t)(now - heard));
        }
}

// ---- Its brain off ---------------------------------------------------------------------------------------------------
// At each calc's entry of a Sage copy (coop_enemy.c coop_enemy_calc, its own thread): its interrupt graph's runner
// emptied as coop_enemy_copy.c four_writes empties an enemy copy's (the root index, the pending root, the queue count
// and the run bit), from the first calc, when the runner record's actor is the copy. 1: it was one.
int coop_sage_calc(Cpu *c, uint64_t actor) {
    (void)c;
    if (!coop_sage_is_copy(actor)) return 0;
    uint64_t bsa = en_bsa(actor), rec = bsa ? coop_rd_ptr(bsa + 0x2618) : 0, ctrl = rec ? coop_rd_ptr(rec + 0x18) : 0;
    uint64_t inst = ctrl ? coop_rd_ptr(coop_rd_ptr(ctrl + 0x20)) : 0;
    if (!ctrl || !inst || coop_rd_ptr(ctrl + 0x1f8) != actor) { atomic_fetch_add_explicit(&n_nobrain, 1, memory_order_relaxed); return 1; }
    int32_t m1 = -1;
    int16_t s1 = -1;
    uint32_t zero = 0;
    uint16_t w = 0;
    memcpy((void *)(uintptr_t)(ctrl + 0x19c), &m1, 4);
    memcpy((void *)(uintptr_t)(inst + 0xde), &s1, 2);
    memcpy((void *)(uintptr_t)(inst + 0x90), &zero, 4);
    if (coop_rd(inst + 0xd8, &w, 2)) w &= (uint16_t)~1u, memcpy((void *)(uintptr_t)(inst + 0xd8), &w, 2);
    atomic_fetch_add_explicit(&n_emptied, 1, memory_order_relaxed);
    return 1;
}
// A runner or action request of a Sage copy (coop_enemy_copy.c en_copy_hook): turned away, counted.
void coop_sage_turned(void) { atomic_fetch_add_explicit(&n_turned, 1, memory_order_relaxed); }
// A node's tick (main+0x1920, x0 the node; coop_enemy_copy.c en_copy_hook): one of a Sage copy's refused, counted. Hot:
// nothing read while no copy is made here.
int coop_sage_node_tick(uint64_t node) {
    if (!atomic_load_explicit(&n_copies, memory_order_relaxed) || node < 0x10000) return 0;
    uint64_t ctl = coop_rd_ptr(coop_rd_ptr(node + 8) + 8), a = ctl ? coop_rd_ptr(ctl + 0x1f8) : 0;
    if (!coop_sage_is_copy(a)) return 0;
    uint32_t k = atomic_fetch_add_explicit(&n_node, 1, memory_order_relaxed);
    if (k < 10) rt_log("coop: sage: a node of the copy %llx ticked: refused (%u so far)", (unsigned long long)a, k + 1);
    return 1;
}
// OneShotAddFollowPlayer's calc (main+0xd3438c, x0 the node): a Sage copy is not registered with this game's follower
// manager; the node's result as its failed path leaves it.
int coop_sage_follow_hook(Cpu *c) {
    uint64_t node = c->x[0], ctl = node > 0x10000 ? coop_rd_ptr(coop_rd_ptr(node + 8) + 8) : 0, a = ctl ? coop_rd_ptr(ctl + 0x1f8) : 0;
    if (!coop_sage_is_copy(a)) return 0;
    uint32_t f = 0;
    if (coop_rd(node + 0x18, &f, 4)) f |= 0xc0000000u, memcpy((void *)(uintptr_t)(node + 0x18), &f, 4);
    uint32_t k = atomic_fetch_add(&n_refused_follow, 1);
    char nm[48];
    if (k < 20) rt_log("coop: sage: %s %llx, a copy here: its follower registration refused (%u so far)", coop_actor_name(a, nm, sizeof nm), (unsigned long long)a, k + 1);
    return 1;
}

// ---- The tick (coop_players.c, the players' tick) ---------------------------------------------------------------------
void coop_sage_tick(Cpu *c, uint64_t me) {
    if (!sages_on()) return;
    static uint32_t last_fr;
    uint32_t fr = coop_sess_frame_no();
    uint64_t mgr = 0;
    if (fr - last_fr >= SAGE_EVERY) last_fr = fr, mgr = follow_mgr(c), owner_tick(c, me, mgr);
    viewer_tick(c, me, mgr);
    static uint64_t said_ns, last_bytes;
    uint64_t now = plat_now_ns();
    if (now - said_ns >= 10000000000ull) {
        uint64_t b = atomic_load(&n_bytes);
        double s = said_ns ? (double)(now - said_ns) / 1e9 : 10.0;
        if (b != last_bytes || atomic_load(&n_heard))
            rt_log("coop: sage: %.0f bytes a second sent (%llu states); heard %u, refused as bad %u; copies here %d (made %u, deleted %u, gone and made again %u); runner calls turned away %u, nodes refused %u, brains emptied %u (record not found %u), follower registrations refused %u, copies found in a follower slot %u; slots rewritten between plays %u",
                   (double)(b - last_bytes) / s, (unsigned long long)atomic_load(&n_states), atomic_load(&n_heard), atomic_load(&n_bad), atomic_load(&n_copies),
                   atomic_load(&n_made), atomic_load(&n_deleted), atomic_load(&n_remade), atomic_load(&n_turned), atomic_load(&n_node), atomic_load(&n_emptied),
                   atomic_load(&n_nobrain), atomic_load(&n_refused_follow), atomic_load(&n_in_slot), atomic_load(&n_rewritten));
        said_ns = now, last_bytes = b;
    }
}

static void mat_q(const float r[9], float q[4]) {   // (as coop_players.c mat_quat)
    float t = r[0] + r[4] + r[8];
    if (t > 0) { float s = sqrtf(t + 1) * 2; q[3] = 0.25f * s, q[0] = (r[7] - r[5]) / s, q[1] = (r[2] - r[6]) / s, q[2] = (r[3] - r[1]) / s; }
    else if (r[0] > r[4] && r[0] > r[8]) { float s = sqrtf(1 + r[0] - r[4] - r[8]) * 2; q[3] = (r[7] - r[5]) / s, q[0] = 0.25f * s, q[1] = (r[1] + r[3]) / s, q[2] = (r[2] + r[6]) / s; }
    else if (r[4] > r[8]) { float s = sqrtf(1 + r[4] - r[0] - r[8]) * 2; q[3] = (r[2] - r[6]) / s, q[0] = (r[1] + r[3]) / s, q[1] = 0.25f * s, q[2] = (r[5] + r[7]) / s; }
    else { float s = sqrtf(1 + r[8] - r[0] - r[4]) * 2; q[3] = (r[3] - r[1]) / s, q[0] = (r[2] + r[6]) / s, q[1] = (r[5] + r[7]) / s, q[2] = 0.25f * s; }
}
static void q_mat(const float q[4], float r[9]) {   // (as coop_players.c quat_mat)
    float x = q[0], y = q[1], z = q[2], w = q[3], n = sqrtf(x * x + y * y + z * z + w * w);
    if (!(n > 0)) n = 1, x = y = z = 0, w = 1;
    x /= n, y /= n, z /= n, w /= n;
    r[0] = 1 - 2 * (y * y + z * z), r[1] = 2 * (x * y - z * w), r[2] = 2 * (x * z + y * w);
    r[3] = 2 * (x * y + z * w), r[4] = 1 - 2 * (x * x + z * z), r[5] = 2 * (y * z - x * w);
    r[6] = 2 * (x * z - y * w), r[7] = 2 * (y * z + x * w), r[8] = 1 - 2 * (x * x + y * y);
}
