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
// [ref+0x40] while [ref+0x48] is that serial [read: main+0xd344a0]. A slot holds the Sage itself (Npc_*_Sage,
// in its own temple's story) or the avatar the pouch's vow summons, Sage_Soul_* [read, 2026-12-01: its pack has the Sage's own
// model, its skill's nodes (ExecuteTulinSageSkillWind) and, Mineru's, the construct's RidableParam; main+0xc6c700, the summon,
// makes it by that name]: either is sent by its form (SageOne.soul; the Sage_Soul_* ones were left out until then, so no
// summoned Sage was ever shown), and never a copy of another player's. A Sage is sent while it is live (state 2..6), within SAGE_NEAR_M of this Link and drawn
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
// - This game's Link cannot use a copy (a Sage's skill, Yunobo's ride, Mineru's construct) [read, 2026-11-30]: every action
//   button's choice is the Player's action pick, main+0x4b32b0 and on (the one writer of the Player work's +0x118c), which
//   takes its target from main+0x5e2d54 on the Link's interaction component I = [comps+0x128]: I's lists ([I+0x30], [I+0x28]
//   entries; [I+0x60], [I+0x58]) hold pointers to pointers to what is in reach, each with its actor at +8 and what it offers
//   at +0x34, and an entry that offers 0 is passed over. So what a copy in those lists offers is written 0 (no_offer),
//   counted with what it was: a copy whose offer comes back every tick would be seen there.
// - An avatar's SageSoul component (vtable main+0x367c1d8, calc main+0x1b3954) has a walk of its own for when the actor is
//   culled: it hides it and moves it after this game's Link, and shows it again by an answer of its AI's (main+0x1bf0e1c, +0x74
//   bit 0). With +0x74's bit 6 (hidden already) and bit 4 (its test main+0x1b45cc: no walk) set it does neither: set on a
//   copy at each calc (soul_still) [read].
// - None is made, and those there are deleted, while this game loads or plays an event (a scene could take one for its own).
// Not read: whether the copy's own animation graph writes its slots between two
// plays (counted: "slots rewritten").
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

static const char *const soul_name[SAGE_N] = {"Sage_Soul_Rito", "Sage_Soul_Goron", "Sage_Soul_Zora", "Sage_Soul_Gerudo", "Sage_Soul_Zonau"};
static const char *form_name(int k, int soul) { return soul ? soul_name[k] : sage_name[k]; }
typedef struct { uint8_t idx, soul, pad[2]; float pos[3], q[4]; CoopAnim anim[SAGE_ANIM]; } SageOne;
// kind 1, the state of one Sage, latest-only: the channel keeps the newest per (sender, type, the payload's first 8
// bytes), so those bytes are SAGE_KEY(idx), the same for every state of that Sage (coop_ctr.c take_unreliable)
#define SAGE_KEY(k) (0x5347410000000001ull | (uint64_t)(k) << 8)   // (kind 1 in the first byte, the index in the second)
typedef struct { uint64_t key; uint32_t seq, pad; uint64_t frame_ns; SageOne s; } MSage;
typedef struct { uint8_t kind, idx, fx, mode; uint32_t ev; char key[48]; } MSageFx;   // kind 2: an effect (fx 1) or sound (fx 2) of Sage idx made (mode 1) or ended (2)

static int sages_on(void) { return coop_net_on() && coop_net_id() > 0; }
static void mat_q(const float r[9], float q[4]);
static void q_mat(const float q[4], float r[9]);
void sfx_owner_users(const uint64_t *mine);
static void sfx_copy_users(int id, int k, uint64_t actor);
static void sfx_tick(Cpu *c);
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
static char own_why[SAGE_N][64];   // (what each slot held and why it was or was not sent: owner_say)
static void owner_say(uint64_t mgr) {   // (the line when it changed, at most every 10 s: why no state goes out)
    static char last[SAGE_N * 64 + 32];
    static uint64_t said_ns;
    char now_s[SAGE_N * 64 + 32];
    int o = snprintf(now_s, sizeof now_s, "%s", mgr ? "" : "no follower manager found");
    for (int k = 0; mgr && k < SAGE_N; k++) o += snprintf(now_s + o, sizeof now_s - (size_t)o, "%s%d %s", k ? "; " : "", k, own_why[k]);
    uint64_t now = plat_now_ns();
    if (strcmp(now_s, last) && now - said_ns >= 10000000000ull) {
        said_ns = now, snprintf(last, sizeof last, "%s", now_s);
        rt_log("coop: sage: this game's follower slots: %s", now_s);
    }
}
static void owner_tick(Cpu *c, uint64_t me, uint64_t mgr) {
    static uint32_t seq;
    float lp[3];
    owner_say(mgr);
    if (!mgr || !me || !coop_rd(me + COOP_ACTOR_POS, lp, 12)) return;
    uint64_t mine[SAGE_N] = {0}, fns = coop_sess_frame_ns();
    for (int k = 0; k < SAGE_N; k++) {
        uint64_t a = slot_actor(mgr, k), gmc = a ? coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x280) : 0;
        float p[3], r[9];
        uint8_t hidden = 0;
        char nm[48];
        snprintf(own_why[k], sizeof own_why[k], "empty");
        if (!a) continue;
        if (coop_sage_is_copy(a)) { snprintf(own_why[k], sizeof own_why[k], "a copy"); continue; }
        int soul = !strcmp(coop_actor_name(a, nm, sizeof nm), soul_name[k]);
        if (!soul && strcmp(nm, sage_name[k])) { snprintf(own_why[k], sizeof own_why[k], "%s: not a Sage", nm); continue; }
        if (!coop_rd(a + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_ROT, r, 36) || (gmc && coop_rd(gmc + 0x9b, &hidden, 1) && hidden)) { snprintf(own_why[k], sizeof own_why[k], "%s: hidden", nm); continue; }
        float dx = p[0] - lp[0], dy = p[1] - lp[1], dz = p[2] - lp[2];
        if (dx * dx + dy * dy + dz * dz > SAGE_NEAR_M * SAGE_NEAR_M || !isfinite(p[0])) { snprintf(own_why[k], sizeof own_why[k], "%s: far", nm); continue; }
        snprintf(own_why[k], sizeof own_why[k], "%s: sent", nm);
        mine[k] = a;
        MSage m;
        memset(&m, 0, sizeof m);
        m.key = SAGE_KEY(k), m.seq = ++seq, m.frame_ns = fns;
        SageOne *o = &m.s;
        o->idx = (uint8_t)k, o->soul = (uint8_t)soul, memcpy(o->pos, p, 12), mat_q(r, o->q);
        CoopAnim all[COOP_ANIM_SLOTS];
        void coop_anim_pack_k(uint64_t actor, CoopAnim *out, int k);
        coop_anim_pack_k(a, all, k + 1);
        memcpy(o->anim, all, sizeof o->anim);
        if (coop_ctr_send(0, ENM_SAGE, 0, &m, (int)sizeof m)) atomic_fetch_add(&n_bytes, (uint64_t)sizeof m), atomic_fetch_add(&n_states, 1);
    }
    sfx_owner_users(mine);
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
    uint32_t gen, last_seq;
    uint16_t played[SAGE_ANIM];
    uint8_t soul;           // (tick) the form asked for: a summoned avatar's
} SageCopy;
static SageCopy sc[COOP_MAX_PLAYERS + 1][SAGE_N];
static PlatMutex lk = PLAT_MUTEX_INIT;
static _Atomic int n_copies;   // (copies made here now: the hooks' quick no)
static _Atomic uint32_t n_heard, n_bad, n_made, n_deleted, n_remade, n_refused_follow, n_turned, n_emptied, n_nobrain, n_node, n_in_slot, n_rewritten, n_offer;

int coop_sage_msg(const CoopCtrMsg *msg) {   // (en_fx_msg, the net thread: a reliable one, kind 2) 1: it was one
    if (msg->type != ENM_SAGE) return 0;
    if (!sages_on()) return 1;
    if (msg->len >= 1 && msg->d[0] == 2) { int sfx_msg(int id, const void *d, int len); return sfx_msg(msg->from_id, msg->d, msg->len); }
    atomic_fetch_add(&n_bad, 1);
    return 1;
}
// Each player's Sage states, from their latest-only slots (coop_ctr_latest), on the tick: a new one (another seq) kept
// as the newest. Checked where it is received (docs/coop/README.md rule 7): its key and index the slot's, its place and
// turn finite and within the world, each slot's frame and rate finite and in range and its clip a plausible index.
static void states_take(void) {
    uint64_t now = plat_now_ns();
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++)
        for (int k = 0; k < SAGE_N; k++) {
            MSage m;
            uint64_t age = 0;
            if (coop_ctr_latest(id, ENM_SAGE, SAGE_KEY(k), &m, (int)sizeof m, &age) != (int)sizeof m) continue;
            SageCopy *s = &sc[id][k];
            if (m.seq == s->last_seq) continue;
            s->last_seq = m.seq;
            const SageOne *o = &m.s;
            int ok = o->idx == k && o->soul <= 1;
            for (int q = 0; q < 3 && ok; q++) ok = isfinite(o->pos[q]) && fabsf(o->pos[q]) < 100000.f;
            for (int q = 0; q < 4 && ok; q++) ok = isfinite(o->q[q]) && fabsf(o->q[q]) <= 1.01f;
            for (int q = 0; q < SAGE_ANIM && ok; q++) {
                const CoopAnim *a = &o->anim[q];
                ok = a->idx == 0xffff || (a->idx < 0x4000 && isfinite(a->frame) && a->frame >= 0 && a->frame < 100000.f && isfinite(a->rate) && fabsf(a->rate) <= 600.f);
            }
            if (!ok) { atomic_fetch_add(&n_bad, 1); continue; }
            plat_mutex_lock(&lk);
            s->st[1] = s->st[0], s->f_ns[1] = s->f_ns[0];
            s->st[0] = *o, s->f_ns[0] = m.frame_ns, s->heard_ns = now - age;
            s->nst = s->nst < 2 ? s->nst + 1 : 2;
            atomic_store(&s->seq, m.seq ? m.seq : 1);
            plat_mutex_unlock(&lk);
            atomic_fetch_add(&n_heard, 1);
        }
}
int coop_sage_is_copy(uint64_t actor) {
    if (!actor || !atomic_load_explicit(&n_copies, memory_order_relaxed)) return 0;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++)
        for (int k = 0; k < SAGE_N; k++) if (atomic_load_explicit(&sc[id][k].actor, memory_order_relaxed) == actor) return 1;
    return 0;
}
static void sfx_stop_copy(Cpu *c, int id, int k);
static void copy_drop(Cpu *c, SageCopy *s, const char *why, int id, int k) {
    uint64_t a = atomic_load(&s->actor);
    if (a) sfx_stop_copy(c, id, k);   // (its held effects stopped while its users are still there)
    if (s->have == 1) {   // (asked for: an actor already made is claimed, so it is deleted below and left nowhere thinking; a pending one cancelled)
        uint64_t ref = 0, got = coop_handle_status(s->handle) == 3 ? coop_claim(c, s->handle, s->link, &ref) : 0;
        if (!got) coop_handle_release(c, s->handle);
        if (got && !a) a = got, atomic_store(&s->actor, a), atomic_fetch_add(&n_copies, 1), coop_rd(a + 0x10, &s->gen, 4);
    }
    if (a) {
        uint32_t g = 0;
        if (coop_rd(a + 0x10, &g, 4) && g == s->gen) coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, COOP_DELETE_REASON, 0, 0);
        atomic_store(&s->actor, 0), atomic_fetch_sub(&n_copies, 1), atomic_fetch_add(&n_deleted, 1), sfx_copy_users(id, k, 0);
        rt_log("coop: sage: player %d's %s copy deleted here (%s)", id, form_name(k, s->soul), why);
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
// What a copy offers this game's Link, in the lists its action pick reads: none (the file's head).
static void no_offer(uint64_t me) {
    uint64_t I = me && atomic_load(&n_copies) ? coop_rd_ptr(coop_rd_ptr(me + 0x228) + 0x128) : 0;
    static const struct { int n, arr; } lists[2] = {{0x28, 0x30}, {0x58, 0x60}};
    for (int l = 0; I && l < 2; l++) {
        int32_t n = 0;
        uint64_t arr = coop_rd_ptr(I + (uint64_t)lists[l].arr);
        if (!arr || !coop_rd(I + (uint64_t)lists[l].n, &n, 4)) continue;
        for (int i = 0; i < n && i < 128; i++) {
            uint64_t e = coop_rd_ptr(arr + 8ull * (uint64_t)i), o = e ? coop_rd_ptr(e) : 0, a = o ? coop_rd_ptr(o + 8) : 0;
            uint32_t id = 0, none = 0;
            if (!a || !coop_sage_is_copy(a) || !coop_rd(o + 0x34, &id, 4) || !id) continue;
            mem_guest_write(o + 0x34, &none, 4);
            uint32_t k = atomic_fetch_add(&n_offer, 1);
            char nm[48];
            if (k < 20 || !(k & (k + 1))) rt_log("coop: sage: %s %llx, a copy here, offered this Link interaction %u: none now (%u so far)", coop_actor_name(a, nm, sizeof nm), (unsigned long long)a, id, k + 1);
        }
    }
}
static void viewer_tick(Cpu *c, uint64_t me, uint64_t mgr) {
    states_take();
    no_offer(me);
    uint64_t now = plat_now_ns();
    int coop_player_unshown(int net_id);
    float lp[3];
    int have_lp = me && coop_rd(me + COOP_ACTOR_POS, lp, 12);
    int coop_story_event_playing(void), busy = coop_sess_loading() ? 1 : coop_story_event_playing() ? 2 : 0;   // coop_story.c
    if (mgr && atomic_load(&n_copies))   // (a copy in this game's own follower slot: registered after all; counted, deleted)
        for (int k = 0; k < SAGE_N; k++) {
            uint64_t a = slot_actor(mgr, k);
            if (!a || !coop_sage_is_copy(a)) continue;
            uint32_t q = atomic_fetch_add(&n_in_slot, 1);
            char nm[48];
            rt_log("coop: sage: a copy (%s %llx) holds this game's follower slot %d: deleted (%u so far)", coop_actor_name(a, nm, sizeof nm), (unsigned long long)a, k, q + 1);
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
            const char *why = busy ? (busy == 1 ? "this game loads" : "this game plays an event") : now - heard > SAGE_GONE_NS ? "its owner states it no more" : coop_player_unshown(id) ? "its player's stand-in is not shown here" :
                              dx * dx + dy * dy + dz * dz > (SAGE_NEAR_M + 20) * (SAGE_NEAR_M + 20) ? "far from this Link" : NULL;
            if (!why && s->have && s->soul != st.soul) why = "its owner's is of the other form now";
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
                s->soul = st.soul;
                if (coop_request_create(c, form_name(k, s->soul), st.pos, r, s->handle)) s->have = 1;
                else s->retry_ns = now + SAGE_RETRY_NS;
                continue;
            }
            uint64_t a = atomic_load(&s->actor);
            if (s->have == 1) {
                // (marked a copy as soon as its request's record holds the actor, [*handle+8], before it is handed over
                // and before any calc of it: its brain and its registration are refused from the start)
                uint64_t rec = coop_rd_ptr((uint64_t)(uintptr_t)s->handle), ra = rec ? coop_rd_ptr(rec + 8) : 0;
                if (ra && !a) a = ra, coop_rd(a + 0x10, &s->gen, 4), atomic_store(&s->actor, a), atomic_fetch_add(&n_copies, 1);
                int hs = coop_handle_status(s->handle);
                if (hs != 3) { if (hs == 4) copy_drop(c, s, "its create failed", id, k), s->retry_ns = now + SAGE_RETRY_NS; continue; }
                uint64_t ref = 0, got = coop_claim(c, s->handle, s->link, &ref);
                if (!got || (a && got != a)) {   // (none, or another than the record's: let go of, asked for again later)
                    if (got && !a) a = got, atomic_store(&s->actor, a), atomic_fetch_add(&n_copies, 1), coop_rd(a + 0x10, &s->gen, 4);
                    s->have = 2, copy_drop(c, s, "its claim gave another actor", id, k), s->retry_ns = now + SAGE_RETRY_NS;
                    continue;
                }
                if (!a) a = got, coop_rd(a + 0x10, &s->gen, 4), atomic_store(&s->actor, a), atomic_fetch_add(&n_copies, 1);
                memset(s->played, 0xff, sizeof s->played);
                s->have = 2;
                uint32_t n = atomic_fetch_add(&n_made, 1);
                rt_log("coop: sage: player %d's %s made here as a copy, at %.1f %.1f %.1f (%u made; it never thinks: its brain emptied at each calc, its runners and its follower registration refused)",
                       id, form_name(k, s->soul), st.pos[0], st.pos[1], st.pos[2], n + 1);
            }
            int32_t ast = 0;
            uint32_t g = 0;
            if (!coop_rd(a + COOP_ACTOR_STATE, &ast, 4) || ast < 2 || ast > 6 || !coop_rd(a + 0x10, &g, 4) || g != s->gen) {   // (gone here: asked for again after SAGE_RETRY_NS)
                sfx_stop_copy(c, id, k);
                atomic_store(&s->actor, 0), atomic_fetch_sub(&n_copies, 1), s->have = 0, s->retry_ns = now + SAGE_RETRY_NS;
                atomic_fetch_add(&n_remade, 1), sfx_copy_users(id, k, 0);
                continue;
            }
            {   // (its slots as this tick finds them: one whose clip is not what was played on it last is counted)
                int coop_anim_slots(uint64_t actor, uint16_t *idx, float *w, int max);
                uint16_t ix[SAGE_ANIM];
                float wt[SAGE_ANIM];
                int ns = coop_anim_slots(a, ix, wt, SAGE_ANIM);
                for (int i = 0; i < ns; i++) if (s->played[i] != 0xffff && ix[i] != s->played[i]) atomic_fetch_add(&n_rewritten, 1);
            }
            sfx_copy_users(id, k, a);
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
#define SOUL_VT 0x367c1d8   // the SageSoul component's
static void soul_still(uint64_t actor) {   // (the file's head)
    static _Atomic int at;   // (where the component stands in a component table: the same for every actor)
    uint64_t t = coop_rd_ptr(actor + 0x228);
    int o = atomic_load_explicit(&at, memory_order_relaxed);
    for (int i = 8; t && !o && i < 0x500; i += 8) {
        uint64_t q = coop_rd_ptr(t + (uint64_t)i);
        if (q > 0x10000 && coop_rd_ptr(q) == MOD_MAIN_BASE + SOUL_VT && coop_rd_ptr(q + 0x18) == actor) atomic_store(&at, i), o = i;
    }
    uint64_t q = t && o ? coop_rd_ptr(t + (uint64_t)o) : 0;
    uint8_t b = 0;
    if (q < 0x10000 || coop_rd_ptr(q) != MOD_MAIN_BASE + SOUL_VT || coop_rd_ptr(q + 0x18) != actor || !coop_rd(q + 0x74, &b, 1)) {
        static _Atomic uint32_t missed;
        uint32_t k = atomic_fetch_add(&missed, 1);
        if (k < 3 || !(k & (k + 1))) rt_log("coop: sage: the copy %llx: no SageSoul component found: its own walk is not off (%u so far)", (unsigned long long)actor, k + 1);
        return;
    }
    if ((b & 0x50) == 0x50) return;
    b |= 0x50, memcpy((void *)(uintptr_t)(q + 0x74), &b, 1);
}
int coop_sage_calc(Cpu *c, uint64_t actor) {
    (void)c;
    if (!coop_sage_is_copy(actor)) return 0;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++)
        for (int k = 0; k < SAGE_N; k++) if (atomic_load_explicit(&sc[id][k].actor, memory_order_relaxed) == actor && sc[id][k].soul) soul_still(actor);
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
    if (!atomic_load_explicit(&n_copies, memory_order_relaxed)) return 0;
    uint64_t node = c->x[0], ctl = node > 0x10000 ? coop_rd_ptr(coop_rd_ptr(node + 8) + 8) : 0, a = ctl ? coop_rd_ptr(ctl + 0x1f8) : 0;
    if (!coop_sage_is_copy(a)) return 0;
    uint32_t f = 0;
    if (coop_rd(node + 0x18, &f, 4)) f |= 0xc0000000u, memcpy((void *)(uintptr_t)(node + 0x18), &f, 4);
    uint32_t k = atomic_fetch_add(&n_refused_follow, 1);
    char nm[48];
    if (k < 20) rt_log("coop: sage: %s %llx, a copy here: its follower registration refused (%u so far)", coop_actor_name(a, nm, sizeof nm), (unsigned long long)a, k + 1);
    return 1;
}


// ---- A Sage's effects and sounds, carried to its copies ---------------------------------------------------------------
// A copy never thinks, so it makes none of what its owner's Sage's abilities make (sages.md: Tulin's gust, Yunobo's
// charge and blast, Riju's charge, Sidon's water are nodes of the Sage's own brain). As for a Link and its stand-in
// (coop_players.c, "A Link's effects and sounds, carried to its stand-in"): every effect and sound made on one of this
// game's Sage avatars' users, at the one place an XLink event is set up (main+0x340b94, x0 the user, x1 the call-table
// entry whose first word is the key), is told by key (ENM_SAGE kind 2, reliable), and one still alive after its make (its
// handle names a live event, as main+0x7c44f8 checks it) is told again when it ends. The copy's game makes it on the
// copy's user of the same kind (main+0xa98cf8, main+0xa98d00) and stops it at its end, after SFX_HELD_MAX_NS, or when
// the copy goes (main+0x6e34e8, the pair: the effect's handle at +0, the sound's at +8). One source per effect: the
// copy's own emits (its animation's triggers) are refused. A told key is made by the by-key emit, which looks it up in
// the copy's own XLink resources alone (nothing by that key: no handle, counted), so a peer can name only what that
// Sage's own XLink holds; the key's bytes are checked printable and ended. Not carried: where an effect is placed after its emit; the
// actors an ability makes (Yunobo's ExpandField_GoronSage is no effect: not shown in the other game). Counted.
#define SFX_OUT 256
#define SFX_LIVE 128
#define SFX_IN 512
#define SFX_HELD 128
#define SFX_HELD_MAX_NS 30000000000ull
static _Atomic uint64_t sfx_eu[SAGE_N], sfx_su[SAGE_N];                                          // this game's avatars' users (the owner)
static _Atomic uint64_t sfx_ceu[COOP_MAX_PLAYERS + 1][SAGE_N], sfx_csu[COOP_MAX_PLAYERS + 1][SAGE_N];   // the copies' users here
static _Atomic int sfx_any;
static PlatMutex sfx_lk = PLAT_MUTEX_INIT;
static MSageFx sfx_out[SFX_OUT];
static int sfx_out_n;
static struct { uint32_t ev; uint8_t idx, fx, used; uint8_t h[8]; char key[48]; } sfx_live[SFX_LIVE];
static struct { int from; MSageFx m; } sfx_in[SFX_IN];
static _Atomic uint32_t sfx_in_w, sfx_in_r, sfx_ev;
static struct { int from; uint8_t idx; uint32_t ev; uint64_t actor, ns; _Alignas(16) uint8_t h[16]; } sfx_held[SFX_HELD];
static _Atomic uint32_t n_sfx_sent, n_sfx_made, n_sfx_ended, n_sfx_refused, n_sfx_drop, n_sfx_bad, n_sfx_unmade, n_sfx_aged;
static __thread int sfx_inside;
static int sfx_users(uint64_t actor, uint64_t *eu, uint64_t *su) {
    uint64_t xl = actor ? coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x68) : 0;
    *eu = xl ? coop_rd_ptr(xl + 0x70) : 0, *su = xl ? coop_rd_ptr(xl + 0x78) : 0;
    return xl != 0;
}
static int sfx_alive(const uint8_t h[8]) {
    int8_t pool = (int8_t)h[0];
    int16_t ix;
    int32_t gen;
    memcpy(&ix, h + 2, 2), memcpy(&gen, h + 4, 4);
    if (ix < 0 || pool < 0 || pool > 15) return 0;
    uint64_t bases = coop_rd_ptr(MOD_MAIN_BASE + 0x395f388), strides = coop_rd_ptr(MOD_MAIN_BASE + 0x395f390);
    uint64_t b = bases ? coop_rd_ptr(bases + 8ull * (uint64_t)pool) : 0, st = strides ? coop_rd_ptr(strides + 8ull * (uint64_t)pool) : 0;
    int32_t g = 0;
    return b && st && coop_rd(b + st * (uint64_t)ix + 0x20, &g, 4) && g == gen;
}
static void sfx_refresh_any(void) {
    int any = 0;
    for (int k = 0; k < SAGE_N; k++) any |= atomic_load(&sfx_eu[k]) || atomic_load(&sfx_su[k]);
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) for (int k = 0; k < SAGE_N; k++) any |= atomic_load(&sfx_ceu[id][k]) || atomic_load(&sfx_csu[id][k]);
    atomic_store(&sfx_any, any);
}
void sfx_owner_users(const uint64_t *mine) {   // (owner_tick: this game's avatars sent this round, 0 none)
    for (int k = 0; k < SAGE_N; k++) {
        uint64_t eu = 0, su = 0;
        if (mine && mine[k]) sfx_users(mine[k], &eu, &su);
        atomic_store(&sfx_eu[k], eu), atomic_store(&sfx_su[k], su);
    }
    sfx_refresh_any();
}
static void sfx_copy_users(int id, int k, uint64_t actor) {   // (viewer_tick: a copy here, 0 none)
    uint64_t eu = 0, su = 0;
    if (actor) sfx_users(actor, &eu, &su);
    if (atomic_load(&sfx_ceu[id][k]) != eu || atomic_load(&sfx_csu[id][k]) != su) atomic_store(&sfx_ceu[id][k], eu), atomic_store(&sfx_csu[id][k], su), sfx_refresh_any();
}
// From coop_spawn.c at main+0x340b94's entry. 1: handled here (the emit made and told, or refused); 0: run on.
int coop_sage_emit(Cpu *c) {
    if (sfx_inside || !atomic_load_explicit(&sfx_any, memory_order_relaxed)) return 0;
    uint64_t u = c->x[0];
    if (u < 0x10000) return 0;
    int idx = -1, fx = 0;
    for (int k = 0; k < SAGE_N && idx < 0; k++)
        if (u == atomic_load_explicit(&sfx_eu[k], memory_order_relaxed)) idx = k, fx = 1;
        else if (u == atomic_load_explicit(&sfx_su[k], memory_order_relaxed)) idx = k, fx = 2;
    if (idx < 0) {   // (a copy's own: refused, its owner's carried)
        for (int id = 1; id <= COOP_MAX_PLAYERS; id++)
            for (int k = 0; k < SAGE_N; k++)
                if (u == atomic_load_explicit(&sfx_ceu[id][k], memory_order_relaxed) || u == atomic_load_explicit(&sfx_csu[id][k], memory_order_relaxed)) {
                    static const uint8_t inv[8] = {0xff, 0, 0xff, 0xff, 0, 0, 0, 0};   // (its caller's handle names no event, as coop_enemy_physfx.c's refusal leaves it)
                    if (c->x[2] > 0x10000) mem_guest_write(c->x[2], inv, sizeof inv);
                    atomic_fetch_add_explicit(&n_sfx_refused, 1, memory_order_relaxed);
                    return 1;
                }
        return 0;
    }
    char key[48] = "";
    uint64_t entry = c->x[1] > 0x10000 ? coop_rd_ptr(c->x[1]) : 0, kp = entry > 0x10000 ? coop_rd_ptr(entry) : 0;
    if (kp > 0x10000) coop_rd(kp, key, sizeof key - 1);
    key[sizeof key - 1] = 0;
    for (char *q = key; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
    if (!key[0]) return 0;
    uint64_t hp = c->x[2];
    sfx_inside = 1, c->pc = MOD_MAIN_BASE + 0x340b94;
    rt_dispatch(c);
    sfx_inside = 0;
    uint8_t h[8] = {0};
    uint32_t ev = atomic_fetch_add_explicit(&sfx_ev, 1, memory_order_relaxed) + 1;
    int live = hp > 0x10000 && coop_rd(hp, h, 8) && sfx_alive(h);
    plat_mutex_lock(&sfx_lk);
    if (sfx_out_n < SFX_OUT) {
        MSageFx *m = &sfx_out[sfx_out_n++];
        memset(m, 0, sizeof *m);
        m->kind = 2, m->idx = (uint8_t)idx, m->fx = (uint8_t)fx, m->mode = 1, m->ev = ev;
        snprintf(m->key, sizeof m->key, "%s", key);
        for (int j = 0; live && j < SFX_LIVE; j++)
            if (!sfx_live[j].used) { sfx_live[j].used = 1, sfx_live[j].ev = ev, sfx_live[j].idx = (uint8_t)idx, sfx_live[j].fx = (uint8_t)fx, memcpy(sfx_live[j].h, h, 8), snprintf(sfx_live[j].key, sizeof sfx_live[j].key, "%s", key); break; }
    } else atomic_fetch_add_explicit(&n_sfx_drop, 1, memory_order_relaxed);
    plat_mutex_unlock(&sfx_lk);
    return 1;
}
int sfx_msg(int id, const void *d, int len) {   // (the net thread: kept for the tick) 1
    const MSageFx *m = d;
    if (len != (int)sizeof *m || m->idx >= SAGE_N || (m->fx != 1 && m->fx != 2) || (m->mode != 1 && m->mode != 2) || !memchr(m->key, 0, sizeof m->key)) { atomic_fetch_add(&n_sfx_bad, 1); return 1; }
    for (const char *q = m->key; *q; q++) if (*q < 0x21 || *q > 0x7e) { atomic_fetch_add(&n_sfx_bad, 1); return 1; }   // (printable, no spaces: a key's own)
    uint32_t w = atomic_load(&sfx_in_w);
    if (w - atomic_load(&sfx_in_r) >= SFX_IN) { atomic_fetch_add(&n_sfx_drop, 1); return 1; }
    sfx_in[w % SFX_IN].from = id, sfx_in[w % SFX_IN].m = *m;
    atomic_store(&sfx_in_w, w + 1);
    return 1;
}
static void sfx_stop(Cpu *c, int j) {
    uint32_t g = 0;
    (void)g;
    if (sfx_held[j].actor) coop_guest_call(c, MOD_MAIN_BASE + 0x6e34e8, (uint64_t)(uintptr_t)sfx_held[j].h, (uint64_t)(uint32_t)-1, 0, 0);
    sfx_held[j].actor = 0, sfx_held[j].ev = 0;
}
static void sfx_stop_copy(Cpu *c, int id, int k) {   // (a copy going: its held ones stopped)
    for (int j = 0; j < SFX_HELD; j++) if (sfx_held[j].actor && sfx_held[j].from == id && sfx_held[j].idx == k) sfx_stop(c, j);
}
// The tick: this game's held ones that ended, told after the makes; the other games' told ones made or stopped here.
static void sfx_tick(Cpu *c) {
    static MSageFx out[SFX_OUT + SFX_LIVE];
    int n = 0;
    plat_mutex_lock(&sfx_lk);
    memcpy(out, sfx_out, sizeof *out * (size_t)sfx_out_n), n = sfx_out_n, sfx_out_n = 0;   // (the makes first: an end never before its make)
    for (int j = 0; j < SFX_LIVE; j++) if (sfx_live[j].used && !sfx_alive(sfx_live[j].h)) {
        MSageFx *m = &out[n++];
        memset(m, 0, sizeof *m);
        m->kind = 2, m->idx = sfx_live[j].idx, m->fx = sfx_live[j].fx, m->mode = 2, m->ev = sfx_live[j].ev;
        snprintf(m->key, sizeof m->key, "%s", sfx_live[j].key);
        sfx_live[j].used = 0;
    }
    plat_mutex_unlock(&sfx_lk);
    for (int k = 0; k < n; k++) en_send_all(ENM_SAGE, &out[k], (int)sizeof out[k]);
    if (n) atomic_fetch_add(&n_sfx_sent, (uint32_t)n), atomic_fetch_add(&n_bytes, (uint64_t)n * sizeof(MSageFx));
    uint64_t now = plat_now_ns();
    for (int j = 0; j < SFX_HELD; j++) if (sfx_held[j].actor) {   // (its copy gone or another, or held too long: stopped)
        uint64_t a = atomic_load(&sc[sfx_held[j].from][sfx_held[j].idx].actor);
        if (!sfx_alive(sfx_held[j].h) && !sfx_alive(sfx_held[j].h + 8)) sfx_held[j].actor = 0, sfx_held[j].ev = 0;   // (ended by itself)
        else if (a != sfx_held[j].actor) sfx_stop(c, j);   // (its copy gone or another: stopped by its handles, which the stop checks first)
        else if (now - sfx_held[j].ns > SFX_HELD_MAX_NS) sfx_stop(c, j), atomic_fetch_add(&n_sfx_aged, 1);
    }
    static _Alignas(16) char key[48];
    while (atomic_load(&sfx_in_r) != atomic_load(&sfx_in_w)) {
        uint32_t r = atomic_load(&sfx_in_r);
        int from = sfx_in[r % SFX_IN].from;
        MSageFx m = sfx_in[r % SFX_IN].m;
        atomic_store(&sfx_in_r, r + 1);
        if (from < 1 || from > COOP_MAX_PLAYERS) continue;
        if (m.mode == 2) {
            for (int j = 0; j < SFX_HELD; j++) if (sfx_held[j].actor && sfx_held[j].from == from && sfx_held[j].idx == m.idx && sfx_held[j].ev == m.ev) { sfx_stop(c, j), atomic_fetch_add(&n_sfx_ended, 1); break; }
            continue;
        }
        uint64_t a = atomic_load(&sc[from][m.idx].actor), eu = 0, su = 0;
        if (!a || !sfx_users(a, &eu, &su) || !(m.fx == 1 ? eu : su)) { atomic_fetch_add(&n_sfx_unmade, 1); continue; }
        int j = 0;
        while (j < SFX_HELD && sfx_held[j].actor) j++;
        if (j == SFX_HELD) {   // (none free: the oldest stopped)
            uint64_t old = ~0ull;
            for (int q = 0; q < SFX_HELD; q++) if (sfx_held[q].ns < old) old = sfx_held[q].ns, j = q;
            sfx_stop(c, j);
        }
        memset(sfx_held[j].h, 0, sizeof sfx_held[j].h);
        sfx_held[j].h[0] = sfx_held[j].h[8] = 0xff, sfx_held[j].h[2] = sfx_held[j].h[3] = sfx_held[j].h[10] = sfx_held[j].h[11] = 0xff;   // (both halves blank, index -1)
        snprintf(key, sizeof key, "%s", m.key);
        extern __thread int coop_check_quiet;
        sfx_inside = 1, coop_check_quiet = 1;
        coop_guest_call(c, MOD_MAIN_BASE + (m.fx == 1 ? 0xa98cf8 : 0xa98d00), m.fx == 1 ? eu : su, (uint64_t)(uintptr_t)key, (uint64_t)(uintptr_t)(sfx_held[j].h + (m.fx == 1 ? 0 : 8)), 0);
        sfx_inside = 0, coop_check_quiet = 0;
        int16_t hix;
        memcpy(&hix, sfx_held[j].h + (m.fx == 1 ? 2 : 10), 2);
        if (hix < 0) { atomic_fetch_add(&n_sfx_unmade, 1); continue; }   // (a one-shot gone at once, or nothing by that key)
        sfx_held[j].from = from, sfx_held[j].idx = m.idx, sfx_held[j].ev = m.ev, sfx_held[j].actor = a, sfx_held[j].ns = now;
        atomic_fetch_add(&n_sfx_made, 1);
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

// ---- The test hook: TOTK_COOP_TEST_SAGE=<name> (the lead's item, 2026-11-25) ------------------------------------------
// Summons that Sage in this game as the pouch's Summon does, so a scripted pair can test the copies without the tester.
// The pouch's item action (main+0x2173d18, cases 0xf..0x18: summon and dismiss for each Sage) takes the companion
// manager, the scene's component 0x12 (main+0x89f9b0(scene module, 0x12), cast by its vtable's first function with the
// type object main+0xc1eb14 returns), then for Sage k: main+0x1fa1e20(manager, k) (marks it, +0x160 bit k),
// main+0xc6c700(manager, k, 1) (creates Sage_Soul_<k> by the Link with "IsCreateFromMenu", or, when one is there
// already, has the follower manager take it: main+0x1fa0f40) and main+0x1fa1c60(manager, k, 1) (the game data
// PlayerStatus.Companion.<Wind|Fire|Water|Electric|Soul>.IsSummon set) [read]. The rest of that case (the pouch's own
// menu state and UI) is the pouch's, not done here. k is the follower slot's index (sage_name): 0 Tulin (Wind), 1 Yunobo
// (Fire), 2 Sidon (Water), 3 Riju (Electric), 4 Mineru (Soul). The value is a name ("Tulin", "Wind", "Npc_Tulin_Sage"),
// an index, or "all". Once, TEST_SAGE_AFTER_S after this game's Link is first seen (below: the avatar's request, the
// autosave and the slots' log). What has to hold for the game is not checked here: the save's
// vows (the camp profile holds all five) [inference: c6c700 checks no vow; the pouch shows the action only when held].
#define TEST_SAGE_AFTER_S 8
static int test_sage_mask(void) {
    static int m = -1;
    if (m >= 0) return m;
    const char *e = cfg_get("TOTK_COOP_TEST_SAGE");
    static const char *const alt[SAGE_N][2] = {{"Tulin", "Wind"}, {"Yunobo", "Fire"}, {"Sidon", "Water"}, {"Riju", "Electric"}, {"Mineru", "Soul"}};
    m = 0;
    if (!e || !*e) return m;
    if (!strcmp(e, "all")) return m = (1 << SAGE_N) - 1;
    for (int k = 0; k < SAGE_N; k++)
        if (strstr(e, alt[k][0]) || strstr(e, alt[k][1]) || strstr(e, sage_name[k]) || (e[0] == '0' + k && !e[1])) m |= 1 << k;
    if (!m) rt_log("coop: sage: test: TOTK_COOP_TEST_SAGE=%s names no Sage (Tulin, Yunobo, Sidon, Riju, Mineru, an index 0-4, or all)", e);
    return m;
}
// What makes an avatar (sages.md, "The summon test hook"): the follower manager's slot k is made into its avatar
// (DynamicGenerateSage) when the Companion member 0xcb7e9f49 of that Sage reads true and the slot holds no live actor,
// by main+0xd30e78 at scene setup (while manager+0xf40 bit 5, the level's IsEnableChallengeFollower, is set) and by
// the follower manager's own virtual main+0x1a02a0 (which also reads +0x27c+0x120k bit 0 and the global bool
// 0x4ad84dbc) [read]. The pouch's Summon does not set that member; the one setter found is main+0x1f986dc(follower
// manager, e), which the event node ExecuteWaitForDynamicSagePresence calls, e mapped to the slot by the table at
// main+0x2d137fc ({2, 2, 1, 3, 0, 4}) [read]. So the test also calls it after the summon: test scaffolding, not what
// the pouch does. TOTK_COOP_TEST_SAGE_SAVE=1 then asks the game's autosave as the node OneShotAutoSaveMgrRequestAutoSave
// does (scene component 10, cast with the type main+0xc1e348 returns; main+0x1f8ed24(manager, 4), whose gate
// main+0x513ab8 is not read), 16 s after the summon: the first summon of a Sage shows a message ("...'s vow has granted you the
// power to summon his avatar") that waits for A, with the vow's spirit beside the Link (run sage-setup's pictures), so a later pair can load a save whose Sage is out. TOTK_COOP_TEST_SAGE_LOG=1 (or a
// summon) logs each slot's state at the Link's first tick, at the summon and TEST_SAGE_AFTER_S later (sage_diag).
static uint64_t sage_gmd(void) { return coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x395dff0)); }
static uint64_t scene_comp(Cpu *c, int idx, uint64_t type_fn) {   // (a scene component cast by its vtable's first function)
    uint64_t module = coop_rd_ptr(MOD_MAIN_BASE + COOP_SCENE_SLOT);
    uint64_t comp = module ? coop_guest_call(c, MOD_MAIN_BASE + 0x89f9b0, module, (uint64_t)idx, 0, 0) : 0;
    uint64_t type = coop_guest_call(c, MOD_MAIN_BASE + type_fn, 0, 0, 0, 0);
    uint64_t fn = comp > 0x10000 ? coop_rd_ptr(coop_rd_ptr(comp)) : 0;
    uint64_t m = fn >= MOD_MAIN_BASE && fn - MOD_MAIN_BASE < 0x10000000ull && type ? coop_guest_call(c, fn, comp, type, 0, 0) : 0;
    return m > 0x10000 ? m : 0;
}
static void sage_diag(Cpu *c, const char *when) {
    uint64_t fm = follow_mgr(c), cm = scene_comp(c, 0x12, 0xc1eb14), gmd = sage_gmd();
    static _Alignas(16) uint8_t out[16];
    int glob = -1;
    if (gmd) { out[0] = 0; glob = coop_guest_call(c, MOD_MAIN_BASE + 0x478c0, gmd, (uint64_t)(uintptr_t)out, 0x4ad84dbc, 0) & 1 ? out[0] : -1; }
    uint16_t f40 = 0;
    if (fm) coop_rd(fm + 0xf40, &f40, 2);
    char line[512];
    int o = snprintf(line, sizeof line, "coop: sage: test: slots %s: follower manager %llx (+0xf40 bit 5 %d), global 0x4ad84dbc %d;", when,
                     (unsigned long long)fm, fm ? (f40 >> 5 & 1) : -1, glob);
    for (int k = 0; k < SAGE_N; k++) {
        int want = -1, summ = -1, b27c = -1;
        if (fm && gmd) { out[0] = 0; want = coop_guest_call(c, MOD_MAIN_BASE + 0x1b02f8, gmd, (uint64_t)(uintptr_t)out, fm + 0x1e0 + 0x120ull * (uint64_t)k, 0xcb7e9f49) & 1 ? out[0] : -1; }
        if (cm) summ = (int)(coop_guest_call(c, MOD_MAIN_BASE + 0x1fa1d38, cm, (uint64_t)k, 0, 0) & 1);
        uint8_t b = 0;
        if (fm && coop_rd(fm + 0x27c + 0x120ull * (uint64_t)k, &b, 1)) b27c = b & 1;
        uint64_t a = fm ? slot_actor(fm, k) : 0;
        char nm[48] = "nothing";
        if (a) coop_actor_name(a, nm, sizeof nm);
        o += snprintf(line + o, sizeof line - (size_t)o, " %d: 0xcb7e9f49 %d, IsSummon %d, +0x27c bit 0 %d, holds %s;", k, want, summ, b27c, nm);
        if (o >= (int)sizeof line) break;
    }
    rt_log("%s", line);
}
static void test_sage_tick(Cpu *c, uint64_t me) {
    int mask = test_sage_mask();
    static int logs = -1, save = -1;
    if (logs < 0) { const char *e = cfg_get("TOTK_COOP_TEST_SAGE_LOG"); logs = (e && *e == '1') || mask; e = cfg_get("TOTK_COOP_TEST_SAGE_SAVE"); save = e && *e == '1'; }
    static uint64_t seen_ns;
    static int step;
    if (!logs || step >= 5 || !me) return;
    uint64_t now = plat_now_ns();
    if (!seen_ns) { seen_ns = now; sage_diag(c, "at this Link's first tick"); step = 1; return; }
    if (now - seen_ns < (uint64_t)TEST_SAGE_AFTER_S * (uint64_t)step * 1000000000ull) return;
    if (step == 1) {   // (the summon, as the pouch's, then the avatar's request)
        step = 2;
        uint64_t cm = mask ? scene_comp(c, 0x12, 0xc1eb14) : 0, fm = mask ? follow_mgr(c) : 0;
        if (mask && !cm) rt_log("coop: sage: test: no companion manager: nothing summoned");
        static const uint64_t e_of[SAGE_N] = {4, 2, 0, 3, 5};   // (the event's index for each slot: main+0x2d137fc maps it back)
        for (int k = 0; cm && k < SAGE_N; k++)
            if (mask >> k & 1) {
                coop_guest_call(c, MOD_MAIN_BASE + 0x1fa1e20, cm, (uint64_t)k, 0, 0);
                coop_guest_call(c, MOD_MAIN_BASE + 0xc6c700, cm, (uint64_t)k, 1, 0);
                coop_guest_call(c, MOD_MAIN_BASE + 0x1fa1c60, cm, (uint64_t)k, 1, 0);
                int was = fm ? (int)(coop_guest_call(c, MOD_MAIN_BASE + 0x1f986dc, fm, e_of[k], 0, 0) & 1) : -1;
                rt_log("coop: sage: test: %s summoned as the pouch's Summon does (companion manager %llx, slot %d), then its avatar asked as the event node does (follower manager %llx; it was asked before: %d)",
                       sage_name[k], (unsigned long long)cm, k, (unsigned long long)fm, was);
            }
        sage_diag(c, mask ? "at the summon" : "8 s in");
        return;
    }
    if (step == 2) {
        step = 3;
        sage_diag(c, mask ? "8 s after the summon" : "16 s in");
        return;
    }
    if (step == 3) {   // (the autosave after the first summon's message, which waits for A: the script presses it)
        step = 4;
        sage_diag(c, mask ? "16 s after the summon" : "24 s in");
        if (save && mask) {
            uint64_t am = scene_comp(c, 10, 0xc1e348);
            if (am) coop_guest_call(c, MOD_MAIN_BASE + 0x1f8ed24, am, 4, 0, 0);
            rt_log("coop: sage: test: the autosave asked (autosave manager %llx)", (unsigned long long)am);
        }
        return;
    }
    step = 5;
    sage_diag(c, mask ? "24 s after the summon" : "32 s in");
}

// The audit's line (coop_players.c audit_write, the players' tick): this game's Sages out (id 0; "vow" 1: a slot's actor that is none), and the copies here.
void coop_sage_audit(FILE *f, Cpu *c) {
    uint64_t mgr = sages_on() && !coop_sess_loading() ? follow_mgr(c) : 0;
    int n = 0;
    fputs(",\"sages\":[", f);
    for (int k = 0; mgr && k < SAGE_N; k++) {
        uint64_t a = slot_actor(mgr, k), gmc = a ? coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x280) : 0;
        char nm[48] = "";
        float p[3];
        uint8_t hid = 0;
        if (!a || coop_sage_is_copy(a) || !coop_rd(a + COOP_ACTOR_POS, p, 12) || !isfinite(p[0])) continue;
        coop_actor_name(a, nm, sizeof nm);
        if (gmc) coop_rd(gmc + 0x9b, &hid, 1);
        fprintf(f, "%s{\"of\":0,\"k\":%d,\"vow\":%d,\"hid\":%d,\"p\":[%.2f,%.2f,%.2f]}", n++ ? "," : "", k, strcmp(nm, sage_name[k]) && strcmp(nm, soul_name[k]) ? 1 : 0, hid != 0, p[0], p[1], p[2]);
    }
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++)
        for (int k = 0; k < SAGE_N; k++) {
            uint64_t a = atomic_load(&sc[id][k].actor);
            float p[3];
            if (a && sc[id][k].have == 2 && coop_rd(a + COOP_ACTOR_POS, p, 12) && isfinite(p[0]))
                fprintf(f, "%s{\"of\":%d,\"k\":%d,\"p\":[%.2f,%.2f,%.2f]}", n++ ? "," : "", id, k, p[0], p[1], p[2]);
        }
    fputc(']', f);
}

// ---- The tick (coop_players.c, the players' tick) ---------------------------------------------------------------------
void coop_sage_tick(Cpu *c, uint64_t me) {
    test_sage_tick(c, me);
    if (!sages_on()) return;
    static uint32_t last_fr;
    uint32_t fr = coop_sess_frame_no();
    uint64_t mgr = 0;
    if (fr - last_fr >= SAGE_EVERY) {
        last_fr = fr, mgr = coop_sess_loading() ? 0 : follow_mgr(c);
        if (mgr) owner_tick(c, me, mgr); else owner_say(0), sfx_owner_users(NULL);
    }
    viewer_tick(c, me, mgr);
    sfx_tick(c);
    static uint64_t said_ns, last_bytes;
    uint64_t now = plat_now_ns();
    if (now - said_ns >= 10000000000ull) {
        uint64_t b = atomic_load(&n_bytes);
        double s = said_ns ? (double)(now - said_ns) / 1e9 : 10.0;
        if (b != last_bytes || atomic_load(&n_heard))
            rt_log("coop: sage: %.0f bytes a second sent (%llu states); heard %u, refused as bad %u; copies here %d (made %u, deleted %u, gone and made again %u); runner calls turned away %u, nodes refused %u, brains emptied %u (record not found %u), follower registrations refused %u, copies found in a follower slot %u, offers taken back %u; slots rewritten between plays %u; effects and sounds told %u, made on copies %u (ended %u, aged %u, left no handle %u), copies' own refused %u, dropped %u, bad %u",
                   (double)(b - last_bytes) / s, (unsigned long long)atomic_load(&n_states), atomic_load(&n_heard), atomic_load(&n_bad), atomic_load(&n_copies),
                   atomic_load(&n_made), atomic_load(&n_deleted), atomic_load(&n_remade), atomic_load(&n_turned), atomic_load(&n_node), atomic_load(&n_emptied),
                   atomic_load(&n_nobrain), atomic_load(&n_refused_follow), atomic_load(&n_in_slot), atomic_load(&n_offer), atomic_load(&n_rewritten),
                   atomic_load(&n_sfx_sent), atomic_load(&n_sfx_made), atomic_load(&n_sfx_ended), atomic_load(&n_sfx_aged), atomic_load(&n_sfx_unmade), atomic_load(&n_sfx_refused),
                   atomic_load(&n_sfx_drop), atomic_load(&n_sfx_bad));
        said_ns = now, last_bytes = b;
    }
}
