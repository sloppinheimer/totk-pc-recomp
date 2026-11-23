// Co-op: a blow's spark and hit sound in the other game (PLAN.md step 3 part 8, "A Link's hit effects in the other
// game"; research R35).
//
// The spark and the hit sound of a blow are one "Hit" request (type 0xfd30db51) to the game's reaction system,
// main+0x2b4f008(manager+0x30, request), posted by the struck body's own calc for each entry of its received-hit list
// (main+0x1b90cb4, then main+0x1b91844, which picks the reaction type and fills the request). The request, 0x148 bytes:
// +0x00 place, +0x0c normal, +0x18 a second vector, +0x28 the source's user and +0x30 the target's (each
// [[comps+0x80]+0x20] of an actor), +0x38 the type, +0x3c flags, +0x40 the mask of set properties, +0x48 the
// properties [read: R35 1.2]. The other game throws its stand-in's contact away (contacts_filter), so it posts none:
// the other player neither sees the spark nor hears the hit. After the post the requester calls main+0x1b946f4 on the
// struck actor's [comps+0x298] with the reaction type, which only records that type in that component's table (its
// own state, carried with it) [read: the decompile], so the other game needs the request alone.
//
// So a hook at the request sends each "Hit" request whose source is this game's Link and whose target is an enemy of
// the sync here (owner or copy), or whose target is this game's Link and whose source is such an enemy: the request
// with its users cleared and its place less the struck actor's, reliably (ENM_HITFX). The other game posts it to its
// own reaction manager with its own users (the sender's stand-in and its own actor of that enemy), at its struck
// actor's place, at its next phase 0. Its own posts are marked and not sent again. Off by default:
// TOTK_COOP_EN_HITFX=1 turns it on (not run yet).
//
// The tester then saw the other game's spark on most blows, missing only sometimes (the owner's window, on the other
// Link's blows): the owner's own calc posts the reaction for a blow sent whole, which is added to its received-hit
// list (in tonight's logs every one of game 1's blows 27 to 42 on game 2's Lynel was "added to its hits" and "took"
// life). So this replay, posting every request, would double the spark wherever one plays; it stays off. The hook
// records every "Hit" request on an enemy of the sync whenever the checker records, setting or not: "G" this game's
// Link struck it (or it struck this Link), "T" this game's own calc posted one for a stand-in's blow (or an enemy's on
// a stand-in), "S" this file posted one. check.py pairs each "G" with the other game's "T" or "S": a blow with none
// lacked its spark there, one with two had it twice.
//
// The first record (build/survey-hitfx0, the Lynel, 59.8 fps): an enemy's blow on the other game's Link had its spark
// in this game in 1 of 4 (game A, the Lynel's owner in one of them and its copy in the others): this game posts one only
// when its own enemy's attack happens to touch its stand-in, whose contacts are otherwise thrown away by design, and an
// owner's "its blow on another player landed" posts none [seen: A's log at 65398, B's "G1" records]. That is a path no
// calc here reaches, so with the setting on only those (kind 1) are sent: a Link's blow on an enemy (kind 0) keeps its
// spark from the owner's own calc, which adds the blow sent whole to its hits. A replay is not posted when this game's
// own calc posted one for that enemy on a stand-in in the last 0.3 s (the attack touched the stand-in here too).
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

#define FN_REACT_POST 0x2b4f008    // (manager+0x30, request): a reaction request, queued
#define REACT_MGR 0x395f518        // the reaction manager's pointer
#define HIT_TYPE 0xfd30db51u       // "Hit"
#define REQ_SZ 0x148

int coop_enemy_key(uint64_t actor, uint64_t *a, uint32_t *b);   // coop_enemy.c
typedef struct { Enid id; uint8_t kind, pad[3]; float rel[3]; uint8_t req[REQ_SZ]; } MHitFx;   // kind 0 a Link struck the enemy, 1 the enemy struck a Link

int hitfx_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_HITFX"); on = e && *e == '1'; }
    return on;
}
static uint64_t user_of(uint64_t a) {
    uint64_t k = en_comps(a), u = k ? coop_rd_ptr(k + 0x80) : 0;
    return u ? coop_rd_ptr(u + 0x20) : 0;
}
static uint64_t enemy_of_user(uint64_t user) {   // the sync's enemy actor here whose user that is, 0 none
    if (!user) return 0;
    for (int i = 0; i < EN_MAP_N; i++) {
        uint64_t a = atomic_load_explicit(&en_map[i].actor, memory_order_relaxed);
        if (a > 1 && user_of(a) == user) return a;
    }
    return 0;
}
static uint64_t enemy_of_id(Enid id) {
    for (int i = 0; i < EN_MAP_N; i++) {
        uint64_t a = atomic_load_explicit(&en_map[i].actor, memory_order_relaxed), ka = 0;
        uint32_t kb = 0;
        if (a > 1 && coop_enemy_key(a, &ka, &kb) && ka == id.a && kb == id.b) return a;
    }
    return 0;
}
static uint32_t sig_of(const uint8_t *req) {   // FNV-1a of the type, flags, property mask and properties: a guard tells from a hit
    uint32_t h = 2166136261u;
    for (int i = 0x38; i < REQ_SZ; i++) h = (h ^ req[i]) * 16777619u;
    return h;
}
void coop_check_reaction(uint64_t actor, const char *key);   // coop_check.c: an "r" event
static __thread int posting;
static _Atomic uint64_t n_sent, n_got, n_posted, n_none, n_own;
#define OWN_N 16
static struct { _Atomic uint64_t enemy, ns; } own_t1[OWN_N];   // (an enemy's blow on a stand-in this game's own calc posted, and when)

// The hook at main+0x2b4f008's entry (coop_enemy_hooks.c): x0 the manager+0x30, x1 the request. 0: run it.
int en_hitfx_hook(Cpu *c) {
    uint8_t req[REQ_SZ];
    uint32_t ty = 0;
    if (!c->x[1] || !coop_rd(c->x[1] + 0x38, &ty, 4) || ty != HIT_TYPE || !coop_rd(c->x[1], req, sizeof req)) return 0;
    uint64_t src = 0, tgt = 0, me = coop_player_actor(), mu = me ? user_of(me) : 0;
    memcpy(&src, req + 0x28, 8), memcpy(&tgt, req + 0x30, 8);
    int kind = -1;
    uint64_t e = 0;
    // (a Link's own blow: its source this Link's user, or its weapon's, bow's or shield's. build/survey-hitfx0 had no
    // "G0" in either game for 11 landed blows while the other game recorded its "T0"s: the blow's attacker, whose user
    // fills the source (main+0x1b92340, R35), is the weapon [guess: from that run and R35's attacker link])
    uint64_t coop_link_gear(uint64_t actor, int kind);   // coop_players.c
    int mine_src = mu && src && src == mu;
    for (int g = 0; !mine_src && mu && src && g < 3; g++) { uint64_t w = coop_link_gear(me, g); mine_src = w && user_of(w) == src; }
    if (mine_src && (e = enemy_of_user(tgt))) kind = 0;
    else if (mu && tgt == mu && (e = enemy_of_user(src))) kind = 1;
    if (kind < 0) {   // (not this game's Link: a stand-in's blow on an enemy, an enemy's on a stand-in, or this file's post)
        uint64_t t = enemy_of_user(tgt), s = t ? 0 : enemy_of_user(src);
        if (t || s) {
            char k[40];
            snprintf(k, sizeof k, "%c%d:%08x", posting ? 'S' : 'T', t ? 0 : 1, sig_of(req));
            coop_check_reaction(t ? t : s, k);
            if (s && !posting) {   // (this game's own post of an enemy's blow on a stand-in: a replay of it is not posted too)
                uint32_t h = (uint32_t)(s >> 4) % OWN_N;
                atomic_store(&own_t1[h].enemy, s), atomic_store(&own_t1[h].ns, en_now());
            }
        }
        return 0;
    }
    char k[40];
    snprintf(k, sizeof k, "G%d:%08x", kind, sig_of(req));
    coop_check_reaction(e, k);
    if (posting || !hitfx_on() || kind != 1) return 0;   // (only an enemy's blow on this Link: see the head of this file)
    MHitFx m;
    memset(&m, 0, sizeof m);
    uint64_t ka = 0;
    uint32_t kb = 0;
    if (!coop_enemy_key(e, &ka, &kb)) return 0;
    m.id.a = ka, m.id.b = kb, m.kind = (uint8_t)kind;
    float at[3] = {0, 0, 0}, p[3];
    coop_rd((kind == 0 ? e : me) + COOP_ACTOR_POS, at, 12);
    memcpy(p, req, 12);
    for (int j = 0; j < 3; j++) m.rel[j] = p[j] - at[j];
    memcpy(m.req, req, REQ_SZ);
    memset(m.req + 0x28, 0, 16);
    if (coop_ctr_send(0, ENM_HITFX, COOP_CTR_RELIABLE, &m, (int)sizeof m)) atomic_fetch_add(&n_sent, 1);
    return 0;
}

// Received (coop_enemy_copy.c en_copy_msg): kept for the next phase 0, which posts them.
#define HQ_N 64
static struct { MHitFx m; int from; } hq[HQ_N];
static _Atomic uint32_t hq_w, hq_r;
int en_hitfx_msg(const CoopCtrMsg *msg, int from) {
    if (msg->type != ENM_HITFX) return 0;
    if (!hitfx_on() || msg->len != (int)sizeof(MHitFx)) return 1;
    uint32_t w = atomic_load(&hq_w);
    if (w - atomic_load(&hq_r) >= HQ_N) return 1;   // (full: dropped)
    memcpy(&hq[w % HQ_N].m, msg->d, sizeof(MHitFx)), hq[w % HQ_N].from = from;
    atomic_store(&hq_w, w + 1);
    atomic_fetch_add(&n_got, 1);
    return 1;
}
uint64_t coop_player_standin(int net_id);   // coop_players.c
// At phase 0 (coop_enemy_copy.c en_copy_phase0): each received request posted here with this game's users.
void en_hitfx_phase0(Cpu *c) {
    if (!hitfx_on()) return;
    uint64_t mgr = coop_rd_ptr(MOD_MAIN_BASE + REACT_MGR);
    uint32_t r = atomic_load(&hq_r), w = atomic_load(&hq_w);
    for (; r != w; r++) {
        const MHitFx *m = &hq[r % HQ_N].m;
        uint64_t e = enemy_of_id(m->id), s = coop_player_standin(hq[r % HQ_N].from), eu = e ? user_of(e) : 0, su = s ? user_of(s) : 0;
        if (!mgr || !eu || !su) { atomic_fetch_add(&n_none, 1); continue; }
        uint32_t h = (uint32_t)(e >> 4) % OWN_N;
        int ok = m->kind == 1;   // (another game's kind 0: its owner's calc posts those; and the place within 20 m of its stand-in)
        for (int j = 0; j < 3; j++) ok &= isfinite(m->rel[j]) && fabsf(m->rel[j]) < 20.f;
        if (!ok) { atomic_fetch_add(&n_none, 1); continue; }
        if (atomic_load(&own_t1[h].enemy) == e && en_now() - atomic_load(&own_t1[h].ns) < 300000000ull) { atomic_fetch_add(&n_own, 1); continue; }
        static _Alignas(16) uint8_t req[REQ_SZ];
        float at[3] = {0, 0, 0}, p[3];
        memcpy(req, m->req, REQ_SZ);
        coop_rd((m->kind == 0 ? e : s) + COOP_ACTOR_POS, at, 12);
        for (int j = 0; j < 3; j++) p[j] = at[j] + m->rel[j];
        memcpy(req, p, 12);
        uint64_t su_src = m->kind == 0 ? su : eu, su_tgt = m->kind == 0 ? eu : su;
        memcpy(req + 0x28, &su_src, 8), memcpy(req + 0x30, &su_tgt, 8);
        posting = 1;
        coop_guest_call(c, MOD_MAIN_BASE + FN_REACT_POST, mgr + 0x30, (uint64_t)(uintptr_t)req, 0, 0);
        posting = 0;
        atomic_fetch_add(&n_posted, 1);
    }
    atomic_store(&hq_r, r);
    static uint32_t said;
    uint32_t fr = coop_sess_frame_no();
    if (fr - said >= 600 && (atomic_load(&n_sent) || atomic_load(&n_got))) {
        said = fr | 1;
        rt_log("coop: en: hit fx: %llu requests sent, %llu taken, %llu posted here, %llu with no enemy or stand-in here, %llu posted by this game's own calc already",
               (unsigned long long)atomic_load(&n_sent), (unsigned long long)atomic_load(&n_got), (unsigned long long)atomic_load(&n_posted),
               (unsigned long long)atomic_load(&n_none), (unsigned long long)atomic_load(&n_own));
    }
}
