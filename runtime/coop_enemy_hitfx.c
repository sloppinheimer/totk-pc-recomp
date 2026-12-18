// Co-op: a blow's spark and hit sound in the other game (history/PLAN.md step 3 part 8, "A Link's hit effects in the other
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
//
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
// calc here reaches, so with the setting on those (kind 1) are sent. A Link's blow (kind 0) on an enemy its own game
// runs is the same path the other way (build/survey-bur3: game A's blows on its own Lizalfos had their spark in B, the
// copy's game, in 2 of 5), so it is sent too, and so is a blow on a copy: sent whole, its owner's calc adds it to its
// hits but posted the reaction for 1 of 18 in build/perf-camp9 (survey-builder's worktree). A replay is not posted when this game's own calc posted one of that kind for that enemy and a
// stand-in in the last 0.3 s (the blow touched the stand-in here too).
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "coop_math.h"
#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_contact.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_held.h"
#include "coop_enemy_shot.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_check.h"
#include "coop_enemy_hitfx.h"
#include "coop_game.h"
#include "coop_players.h"
#include "coop_objects.h"
#include "coop_world.h"

#define FN_REACT_POST 0x2b4f008    // (manager+0x30, request): a reaction request, queued
#define HIT_TYPE 0xfd30db51u       // "Hit"
#define REQ_SZ 0x148

// kind 0 a Link struck the enemy, 1 the enemy struck a Link; shot 1 (kind 1): by a projectile, or by what is fused to a weapon
// (enemy_of_blow), path the projectile's record, its key 0 when none was found
typedef struct { Enid id; uint8_t kind, shot, pad[2]; EnShotPath path; float rel[3]; uint8_t req[REQ_SZ]; } MHitFx;

static uint64_t user_of(uint64_t a) {
    uint64_t k = coop_actor_comps(a), u = k ? coop_rd_ptr(k + 0x80) : 0;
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
// the sync's enemy actor here that holds the thing whose user that is, 0 none. An armed enemy's blow on a Link names its
// weapon as the source, as a Link's own does (mine_src below): in the enemy tour of 2026-12-18 the contacts of
// a body (type 1) had their "G1" in 234 of 236 blows, and those of a held sword, two-handed weapon or spear (types 2 to
// 4) in 17 of 136, so the other game showed no spark for them [read: the "h" and "r" events; the source
// is the striking object's user, main+0x1b91768: "A shot's hit on a Link", below].
static uint64_t enemy_of_gear(uint64_t user) {
    if (!user) return 0;
    for (int i = 0; i < EN_MAP_N; i++) {
        uint64_t a = atomic_load_explicit(&en_map[i].actor, memory_order_relaxed), eu = a > 1 ? coop_eq_field(a) : 0;
        for (int k = 0; eu && k < EN_EQ_N; k++) {
            uint64_t h = en_equip_held(eu, k);
            if (h && user_of(h) == user) return a;
        }
    }
    return 0;
}
// ---- A shot's hit on a Link -----------------------------------------------------------------------------------------
// The request's source is never the attacker: main+0x1b92340 takes it, for a contact, from main+0x1b91768(entry): what is
// fused to the striking object (the link at [[comps+0x208]+0xb0]) while the entry's byte +0x94 has bit 0 and that link
// holds, else the striking object (the link at entry +0x60) [read]. Its user is the request's, 0 when it has none. So an
// arrow's, a rock's or a beam's blow names the projectile's user, which is no enemy's and in no hand: the enemy tour
// of 2026-12-18 has 302 blows by shots on a Link and no reaction event for any (17 Hits of a NormalArrow on an enemy named
// the arrow in the same logs).
// The requester (main+0x41bb20, the struck body's own calc) goes through the list [[comps+0x428]+0x50] of the struck actor
// (count +0x18, entries of 0x1c0 bytes from +0x10, those whose byte +0x0a is 2 left out) and posts from inside that loop
// [read], so the entry is still there when the hook runs: the enemy is the one its attacker, holder or shooter names.
// Whether a copy's shot leaves a contact in a stand-in's list, and so makes its spark here already, is not read. The requester
// reads that list for a stand-in too: the "T1" events are an enemy's body blows on one. So such a shot is looked for the
// same way here and counts as this game's own post: the replay is then dropped, or that post not made when the replay came
// first, as for a body's blow.
static uint64_t blow_enemy(uint64_t entry, uint64_t w) {
    uint64_t by = coop_contact_attacker(entry), h, me = coop_player_actor();
    if (by && by == me) return 0;
    for (int id = 1; by && id <= COOP_MAX_PLAYERS; id++) if (coop_player_standin(id) == by) return 0;   // (a Link's own)
    if (by && coop_enemy_role(by)) return by;
    if (by && (h = coop_enemy_holder(by)) && coop_enemy_role(h)) return h;
    if (w && coop_enemy_role(w)) return w;
    if (w && (h = coop_enemy_holder(w)) && coop_enemy_role(h)) return h;
    return w ? coop_shooting_enemy(w) : 0;
}
// The enemy whose blow on the Link actor struck the Hit request from source user src is, 0 none; *obj its striking object. Each
// entry whose source that can be is asked, and all must name one enemy: another's, or no enemy's, beside it leaves it
// unsaid, and nothing is sent. An entry whose striking object is gone since can only be one of a request with no source.
static uint64_t enemy_of_blow(uint64_t struck, uint64_t src, uint64_t *obj) {
    uint64_t k = coop_actor_comps(struck), o = k ? coop_rd_ptr(k + 0x428) : 0, l = o ? coop_rd_ptr(o + 0x50) : 0, base, e = 0;
    int32_t cnt = 0, cap = 0;
    *obj = 0;
    if (!l || !coop_rd(l + 0x18, &cnt, 4) || cnt <= 0 || !coop_rd(l + 8, &cap, 4) || cap <= 0 || !(base = coop_rd_ptr(l + 0x10))) return 0;
    if (cnt > cap) cnt = cap;
    for (int i = 0; i < cnt && i < 64; i++) {
        uint64_t en = base + (uint64_t)i * 0x1c0, w = coop_link_actor(en + 0x60), x;
        uint8_t out = 0, b94 = 0;
        if (!coop_rd(en + 0x0a, &out, 1) || out == 2 || !coop_rd(en + 0x94, &b94, 1)) continue;
        uint64_t wc = w && (b94 & 1) ? coop_rd_ptr(coop_actor_comps(w) + 0x208) : 0, att = wc ? coop_link_actor_live(wc + 0xb0) : 0;
        // (the object itself too when something is fused to it: the reaction types 0x21 to 0x23 name it, main+0x1b92340)
        if (w ? user_of(w) != src && !(att && user_of(att) == src) : src != 0) continue;
        if (!(x = blow_enemy(en, w)) || (e && x != e)) return *obj = 0, 0;
        if (!*obj) *obj = w;
        e = x;
    }
    return e;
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
    return coop_fnv1a(COOP_FNV_SEED, req + 0x38, REQ_SZ - 0x38);
}
static __thread int posting;
static __thread uint64_t post_en;   // (the enemy whose blow is being posted: its source may be its projectile's user)
static _Atomic uint64_t n_sent, n_got, n_posted, n_none, n_own;
#define OWN_N 16
static struct { _Atomic uint64_t enemy, ns; } own_t[2][OWN_N];   // (by kind: a stand-in's blow on an enemy, an enemy's on a stand-in, this game's own calc posted, and when)

// And the other way round: this game's own post for a blow of an enemy on a stand-in, after that blow's replay was posted here.
// A swing that strikes both Links: its own hit-stop in this game (a tenth for 0.1 s, as it struck this Link) keeps the enemy's
// attack from the other Link's stand-in past HOLD_NS, and the spark played twice, 39 ms apart (build/run3-1201/Treant_D, B, S1 at
// 37581.166 and T1 at 37581.205; the owner's G1 at 37581.029). So that own post is not made within REP_NS of the replay. The
// post's answer is read by nobody [read: main+0x1b91ca8 overwrites x0, main+0x2b4f008 sets none].
#define REP_NS 250000000ull
static struct { _Atomic uint64_t enemy, tgt, ns; } rep_t[OWN_N];   // (a replay of an enemy's blow on a stand-in posted here: that enemy, the stand-in's user, when)
static _Atomic uint64_t n_rep;
static int replayed(uint64_t e, uint64_t tgt) {
    uint32_t h = (uint32_t)(e >> 4) % OWN_N;
    if (atomic_load(&rep_t[h].enemy) != e || atomic_load(&rep_t[h].tgt) != tgt || en_now() - atomic_load(&rep_t[h].ns) >= REP_NS) return 0;
    atomic_store(&rep_t[h].enemy, 0);   // (one for one: a second blow's is made)
    return 1;
}
// A shot's two posts in this game, its own calc's and the replay, are matched by the projectile's record (its whole path: two
// weapons' Shooters may have the same key and index), not by the enemy alone as a body's blow is: of a Lynel's volley this
// game's own calc may post one arrow's and not the others', and those others' replays are to be made. One for one, for one
// stand-in; own: 1 this game's own calc posted it, 0 the replay. A shot whose record was not found (key 0) is matched with
// any of that enemy's on that stand-in, its own record's being looked for first: a record may be found in one game and gone
// in the other, and one for one it hides at most one other hit.
#define SHOT_HN 64
static PlatMutex shot_hlk = PLAT_MUTEX_INIT;
static struct { uint64_t enemy, tgt, ns; EnShotPath path; int own, spent; } shot_h[SHOT_HN];   // (spent: 1 matched, 2 by one not found, so that its own may still come)
static uint32_t shot_hw;
static int path_same(const EnShotPath *a, const EnShotPath *b) {
    return a->key == b->key && a->idx == b->idx && a->via == b->via && a->sub == b->sub && a->pkey == b->pkey && a->pidx == b->pidx;
}
// (another game's path, README rule 7: a slot the enemy can have, indexes a Shooter can have, and nothing where none is stated)
static int path_ok(const EnShotPath *p) {
    if (p->sub > 1 || p->via == 0x80 || (p->via & 0x7f) > EN_EQ_N || p->idx < 0 || p->idx >= 64 || p->pidx < 0 || p->pidx >= 64) return 0;
    if (!p->key && (p->idx || p->via || p->sub)) return 0;
    return p->sub ? p->pkey != 0 : !p->pkey && !p->pidx;
}
static void shot_note(uint64_t e, uint64_t tgt, const EnShotPath *p, int own, uint64_t now) {
    plat_mutex_lock(&shot_hlk);
    uint32_t i = shot_hw++ % SHOT_HN;
    shot_h[i].enemy = e, shot_h[i].tgt = tgt, shot_h[i].ns = now, shot_h[i].path = *p, shot_h[i].own = own, shot_h[i].spent = 0;
    plat_mutex_unlock(&shot_hlk);
}
static int shot_met(uint64_t e, uint64_t tgt, const EnShotPath *p, int own, uint64_t now, uint64_t within) {   // 1: such a post was noted, now spent
    int same = -1, was = -1, none = -1, other = -1;
    plat_mutex_lock(&shot_hlk);
    for (int i = 0; i < SHOT_HN; i++) {
        if (shot_h[i].enemy != e || shot_h[i].tgt != tgt || shot_h[i].own != own || now - shot_h[i].ns >= within) continue;
        int eq = path_same(&shot_h[i].path, p);
        if (shot_h[i].spent) { if (eq && shot_h[i].spent == 2) was = i; }
        else if (eq) same = i;
        else if (!shot_h[i].path.key) none = i;
        else other = i;
    }
    // (its own; else one not found; else, when its own was spent on one not found, another's, which that one is then taken to
    // have been. One not found takes a found one's first: that can be moved so, and those not found are left to any)
    int at = !p->key ? (other >= 0 ? other : same) : same >= 0 ? same : none >= 0 ? none : was >= 0 ? other : -1;
    if (at >= 0) shot_h[at].spent = at == other ? 2 : 1;
    if (at >= 0 && at != same && was >= 0) shot_h[was].spent = 1;
    plat_mutex_unlock(&shot_hlk);
    return at >= 0;
}
// The hook at main+0x2b4f008's entry (coop_enemy_hooks.c): x0 the manager+0x30, x1 the request. 0: run it.
static _Atomic uint64_t post_x0;   // (the x0 the game's own "Hit" posts pass: its reaction manager +0x30)
// Which enemy this game's Link struck, and when, by the struck actor's received-hit list (coop_contact.c
// coop_hit_update, before the stand-in's contacts are taken out): an entry whose attacker (coop_contact_attacker) is this
// Link. A shot's or a shockwave's reaction request names a source that
// is neither this Link's user nor its gear's: the game fills it from the victim's Life record or the entry's link
// through main+0x1b91768 [read], and in build/survey-hitfx6 to hx-look no user of the striking object or of the
// entry's two links matched it (the links are actor links resolved by main+0x1afbe4 from their holder at +8, the
// striking object +0x68 and the attacker +0x80: the earlier read at +0x70 and +0x88 was wrong). So the hook takes a
// Hit on an enemy this Link struck in the last 0.1 s, from a source that is no stand-in's nor its gear's, as this
// Link's own blow (A's Earthwake hit at 2321.12 in build/survey-hx-look had no spark in B).
#define STRK_N 16
static struct { _Atomic uint64_t victim, ns; } strk[STRK_N];
static _Atomic uint32_t strk_w;
static void pend_match(uint64_t victim);
void en_hitfx_strikers(uint64_t dc) {
    uint64_t me = coop_world_me, v = coop_rd_ptr(dc + 0x198), o = coop_rd_ptr(dc + 0x1910), l = o ? coop_rd_ptr(o + 0x50) : 0, base;
    int32_t cnt = 0, cap = 0;
    if (!me || !v || !l || !coop_rd(l + 0x18, &cnt, 4) || cnt <= 0 || !coop_rd(l + 8, &cap, 4) || cap <= 0) return;
    if (cnt > cap) cnt = cap;
    if (cnt > 64 || !(base = coop_rd_ptr(l + 0x10))) return;
    for (int k = 0; k < cnt; k++) {
        if (coop_contact_attacker(base + (uint64_t)k * 0x1c0) != me) continue;
        uint32_t i = atomic_fetch_add(&strk_w, 1) % STRK_N;
        atomic_store(&strk[i].victim, v), atomic_store(&strk[i].ns, en_now());
        pend_match(v);
        break;
    }
}
typedef struct { uint64_t user, a; char nm[48]; } WhoScan;
static void who_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    WhoScan *w = arg;
    (void)key;
    if (!w->a && user_of(a) == w->user) w->a = a, snprintf(w->nm, sizeof w->nm, "%s", nm ? nm : "?");
}
static int struck_by_me(uint64_t victim) {   // (this Link struck that actor in the last 0.1 s)
    for (int i = 0; i < STRK_N; i++)
        if (atomic_load(&strk[i].victim) == victim && en_now() - atomic_load(&strk[i].ns) < 100000000ull) return 1;
    return 0;
}
static double strike_age_ms(uint64_t victim) {   // (the newest note of this Link's strike on that actor: its age in ms, -1 none)
    uint64_t best = 0;
    for (int i = 0; i < STRK_N; i++)
        if (atomic_load(&strk[i].victim) == victim) { uint64_t t = atomic_load(&strk[i].ns); if (t > best) best = t; }
    return best ? (double)(en_now() - best) / 1e6 : -1.0;
}
static uint64_t link_of_user(uint64_t user) {   // this Link or a stand-in of that user, 0 neither
    uint64_t co[COOP_MAX_PLAYERS], me = coop_player_actor();
    int ids[COOP_MAX_PLAYERS], k = coop_player_actors(co, ids, COOP_MAX_PLAYERS);
    if (!user) return 0;
    if (me && user_of(me) == user) return me;
    for (int i = 0; i < k; i++) if (co[i] && user_of(co[i]) == user) return co[i];
    return 0;
}
static int standin_src(uint64_t src) {   // (the source is another player's stand-in or its gear)
    uint64_t co[COOP_MAX_PLAYERS];
    int ids[COOP_MAX_PLAYERS], k = coop_player_actors(co, ids, COOP_MAX_PLAYERS);
    for (int i = 0; i < k; i++) {
        if (!co[i]) continue;
        if (user_of(co[i]) == src) return 1;
        for (int g = 0; g < 3; g++) { uint64_t w = coop_link_gear(co[i], g); if (w && user_of(w) == src) return 1; }
    }
    return 0;
}
// The request sent: an enemy's blow on this Link, and this Link's blow on an enemy, whichever game runs it.
static void send_fx(uint64_t e, int kind, const uint8_t *req, uint64_t me, const EnShotPath *shot) {   // (shot: the projectile's record when a shot struck, NULL when none did)
    // (this Link's blow on a copy here too: its owner's calc was to post the reaction for the blow sent whole, but in
    // survey-builder's camp runs on main 0c7186cb (build/perf-camp9, perf-camp10) game A, the owner, posted one for 1
    // of B's 18 blows on its enemies, and B sent none of them: 4 of 18 and 0 of 14 shown. The owner drops the replay
    // when its own calc posted one for that enemy in the 0.3 s before, as for any other)
    MHitFx m;
    memset(&m, 0, sizeof m);
    uint64_t ka = 0;
    uint32_t kb = 0;
    if (!coop_enemy_key(e, &ka, &kb)) return;
    m.id.a = ka, m.id.b = kb, m.kind = (uint8_t)kind;
    if (shot) m.shot = 1, m.path = *shot;
    float at[3] = {0, 0, 0}, p[3];
    coop_rd((kind == 0 ? e : me) + COOP_ACTOR_POS, at, 12);
    memcpy(p, req, 12);
    for (int j = 0; j < 3; j++) m.rel[j] = p[j] - at[j];
    memcpy(m.req, req, REQ_SZ);
    memset(m.req + 0x28, 0, 16);
    if (coop_ctr_send(0, ENM_HITFX, COOP_CTR_RELIABLE, &m, (int)sizeof m)) atomic_fetch_add(&n_sent, 1);
}
// A Hit on an enemy from a source not known as this Link's and no stand-in's, with no note yet that this Link struck it,
// waits up to PEND_NS for one: the victim's hit list is read where its damage update starts (coop_contact.c
// coop_hit_update, en_hitfx_strikers), and whether that comes before the reaction request of the same blow
// (main+0x2b4f008, which thirteen functions call) was not settled by the read. A shot or a shockwave whose Hit came
// first found no note and was lost: B showed 7 of A's 10 blows in build/survey-hitfx9, the three lost A's shots, and
// the tester saw the Lynel's sparks missing at random in window 2. Matched later, it is sent then and counted
// ("late"); one never matched goes with nothing sent and is counted too.
#define PEND_N 16
#define PEND_NS 150000000ull
static PlatMutex pend_lk = PLAT_MUTEX_INIT;
static struct { uint64_t victim, me, ns; uint8_t req[REQ_SZ]; } pend[PEND_N];
static uint32_t n_pend, n_late, n_lost;
static void pend_add(uint64_t victim, const uint8_t *req, uint64_t me) {
    uint64_t now = en_now();
    int k = -1;
    plat_mutex_lock(&pend_lk);
    for (int i = 0; i < PEND_N; i++) {
        if (pend[i].victim && now - pend[i].ns >= PEND_NS) pend[i].victim = 0, n_lost++;   // (not matched in time)
        if (k < 0 && !pend[i].victim) k = i;
    }
    if (k >= 0) pend[k].victim = victim, pend[k].me = me, pend[k].ns = now, memcpy(pend[k].req, req, REQ_SZ), n_pend++;
    plat_mutex_unlock(&pend_lk);
}
static void pend_match(uint64_t victim) {   // (en_hitfx_strikers, this Link's strike on it just noted)
    static uint8_t req[REQ_SZ];   // (under pend_lk)
    uint64_t now = en_now();
    plat_mutex_lock(&pend_lk);
    for (int i = 0; i < PEND_N; i++) {
        if (pend[i].victim != victim) continue;
        int fresh = now - pend[i].ns < PEND_NS;
        uint64_t me = pend[i].me;
        pend[i].victim = 0;
        if (!fresh) { n_lost++; continue; }
        memcpy(req, pend[i].req, REQ_SZ), n_late++;
        static int said;
        if (said++ < 40) rt_log("coop: en: hit fx: a Hit on %llx with no strike note yet taken as this Link's %.0f ms later, when its hit list named this Link (late %u, lost %u of %u held)",
                                (unsigned long long)victim, (double)(now - pend[i].ns) / 1e6, n_late, n_lost, n_pend);
        send_fx(victim, 0, req, me, NULL);
    }
    plat_mutex_unlock(&pend_lk);
}
int en_hitfx_hook(Cpu *c) {
    uint8_t req[REQ_SZ];
    uint32_t ty = 0;
    if (!c->x[1] || !coop_rd(c->x[1] + 0x38, &ty, 4) || ty != HIT_TYPE || !coop_rd(c->x[1], req, sizeof req)) return 0;
    if (!posting && c->x[0]) atomic_store(&post_x0, c->x[0]);   // (only that this game has posted one: en_hitfx_phase0)
    uint64_t src = 0, tgt = 0, me = coop_player_actor(), mu = me ? user_of(me) : 0;
    memcpy(&src, req + 0x28, 8), memcpy(&tgt, req + 0x30, 8);
    // (the enemies of the target's and the source's users, each looked up once: a scan of the sync's cells)
    uint64_t et = enemy_of_user(tgt), es = et ? 0 : enemy_of_user(src);
    uint64_t obj = 0, struck_link = !et && !es && !posting ? link_of_user(tgt) : 0;
    if (posting && !et && !es) es = post_en;
    if (struck_link && src) es = enemy_of_gear(src);
    EnShotPath path = {0};
    int shot = 0;
    if (struck_link && !es && (es = enemy_of_blow(struck_link, src, &obj))) {   // (a shot's, or what is fused to a weapon)
        shot = 1, coop_enemy_shot_path(es, obj, &path);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 60) {
            char en[48], on[48];
            rt_log("coop: en: hit fx: a Hit on %s from source user %llx is %s %llx's, struck with %s (%s %08x/%d, shooter %u, parent %08x/%d)", struck_link == me ? "this Link" : "a stand-in", (unsigned long long)src,
                   coop_actor_name(es, en, sizeof en), (unsigned long long)es, obj ? coop_actor_name(obj, on, sizeof on) : "a thing gone", path.key ? "its projectile" : "no record's projectile", path.key, path.idx, path.via, path.pkey, path.pidx);
        }
    }
    if (struck_link && !es) {   // (from something else, a world object: not sent; said, to read which)
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 40) {
            WhoScan ws = {src, 0, ""};
            if (src) coop_actors_all(who_fn, &ws);
            rt_log("coop: en: hit fx: a Hit on %s from source user %llx, no enemy's of the sync, nor what one holds or shot (%s %llx): %s", struck_link == me ? "this Link" : "a stand-in", (unsigned long long)src,
                   ws.a ? ws.nm : src ? "no actor found" : "no source", (unsigned long long)ws.a, struck_link == me ? "not sent" : "not counted as this game's own");
        }
    }
    int kind = -1;
    uint64_t e = 0;
    // (a Link's own blow: its source this Link's user, or its weapon's, bow's or shield's. build/survey-hitfx0 had no
    // "G0" in either game for 11 landed blows while the other game recorded its "T0"s: the blow's attacker, whose user
    // fills the source (main+0x1b92340, R35), is the weapon [guess: from that run and R35's attacker link])
    int mine_src = mu && src && src == mu, struck = 0;
    for (int g = 0; !mine_src && mu && src && g < 3; g++) { uint64_t w = coop_link_gear(me, g); mine_src = w && user_of(w) == src; }
    // (a shot or a shockwave this Link struck with: a Hit on an enemy it struck, from no stand-in. A shockwave's Hit can
    // carry no source user at all: build/survey-hitfx9 game A's three hit-stop-L1 "T0" blows said neither line below)
    if (!mine_src && mu && et && (struck = struck_by_me(et)) != 0) {
        mine_src = !(src && standin_src(src));
        if (mine_src) {   // (each such match said, with its source's actor by name, so a run shows none was another's or an element's hit)
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 200) {
                WhoScan ws = {src, 0, ""};
                if (src) coop_actors_all(who_fn, &ws);   // (no source: no actor to name)
                char en[48];
                rt_log("coop: en: hit fx: a Hit on %s %llx from source user %llx (%s %llx) taken as this Link's: this Link struck it in the last 0.1 s; properties %08x",
                       coop_actor_name(et, en, sizeof en), (unsigned long long)et, (unsigned long long)src, ws.a ? ws.nm : src ? "no actor found" : "no source", (unsigned long long)ws.a, sig_of(req));
            }
        }
    }
    // (a Hit on an enemy with no note yet that this Link struck it, whose source is this Link's own shot (one of its
    // arrows, coop_objects.c coop_link_arrow_user) or no source at all (a shockwave: build/survey-hitfx9's three missed
    // blows were this Link's, by the hit-stop, with none): held for the strike's note, pend_match. Not a Hit from any
    // other source (fire, a bomb, an enemy on an enemy), which a strike by this Link in the next 150 ms would have taken
    // for its own [the lead's review of a4802320]. That a fire's or a bomb's Hit names a source user is a guess)
    if (!mine_src && mu && !posting && et && !struck && (!src || coop_link_arrow_user(src))) pend_add(et, req, me);
    else if (!mine_src && mu && !posting && et) {   // (a source not known as this Link's on an enemy: said, to read which it is)
        static int said;
        if (said++ < 40) {
            WhoScan ws = {src, 0, ""};
            if (src) coop_actors_all(who_fn, &ws);   // (whose user it is, by name)
            rt_log("coop: en: hit fx: a Hit on an enemy from source user %llx, not this Link's (%llx) nor this Link's strike on it in the last 0.1 s; the source user's actor: %s %llx; this Link's newest strike on it %.0f ms ago (-1 none)",
                   (unsigned long long)src, (unsigned long long)mu, ws.a ? ws.nm : "none found", (unsigned long long)ws.a, strike_age_ms(et));
        }
    }
    if (mine_src && et) e = et, kind = 0;
    else if (mu && tgt == mu && es) e = es, kind = 1;
    if (kind < 0) {   // (not this game's Link: a stand-in's blow on an enemy, an enemy's on a stand-in, or this file's post)
        if (!posting && es && !et && (shot ? shot_met(es, tgt, &path, 0, en_now(), REP_NS) : replayed(es, tgt))) {
            uint64_t q = atomic_fetch_add(&n_rep, 1) + 1;
            if (q <= 20 || !(q % 200)) rt_log("coop: en: hit fx: this game's own post of the enemy %llx's blow on a stand-in not made: that blow's replay was posted here already (%llu so far)", (unsigned long long)es, (unsigned long long)q);
            return 1;
        }
        if (et || es) {
            char k[40];
            snprintf(k, sizeof k, "%c%d:%08x", posting ? 'S' : 'T', et ? 0 : 1, sig_of(req));
            coop_check_reaction(et ? et : es, k);
            if (!posting && shot) shot_note(es, tgt, &path, 1, en_now());
            else if (!posting) {   // (this game's own post for a stand-in's blow or an enemy's on a stand-in: no replay of it too)
                uint64_t x = et ? et : es;
                uint32_t h = (uint32_t)(x >> 4) % OWN_N;
                atomic_store(&own_t[et ? 0 : 1][h].enemy, x), atomic_store(&own_t[et ? 0 : 1][h].ns, en_now());
            }
        }
        return 0;
    }
    char k[40];
    snprintf(k, sizeof k, "G%d:%08x", kind, sig_of(req));
    coop_check_reaction(e, k);
    // (an enemy's blow on this Link, and this Link's blow on an enemy, whichever game runs it: see the head)
    if (!posting) send_fx(e, kind, req, me, kind == 1 && shot ? &path : NULL);
    return 0;
}

// Received (coop_enemy_copy.c en_copy_msg): kept for the next phase 0, which posts them.
#define HQ_N 64
#define HOLD_NS 120000000ull
static struct { MHitFx m; int from; uint64_t at; } hq[HQ_N];   // (at: when it came, en_now)
static _Atomic uint32_t hq_w, hq_r;
// A peer's request as the game's own Hit requests are (R35 1.2, read: the type at +0x38; the u16 flags at +0x3c 0xc00,
// with 0x100 for reaction types 2 and 5; the normal at +0x0c and a second vector at +0x18; the two users the only
// pointers, at +0x28 and +0x30, which the post writes with this game's own; the rest u32 property values). Anything
// else is not posted, so an odd or stale packet cannot drive the reaction system's parser [the lead's review].
static int req_ok(const MHitFx *m) {
    uint32_t ty;
    uint16_t fl;
    float v[6];
    memcpy(&ty, m->req + 0x38, 4), memcpy(&fl, m->req + 0x3c, 2), memcpy(v, m->req + 0x0c, 24);
    if (ty != HIT_TYPE || (fl & (uint16_t)~0x100u) != 0xc00 || m->kind > 1 || m->shot > m->kind || !path_ok(&m->path) || (m->path.key && !m->shot)) return 0;
    for (int j = 0; j < 6; j++) if (!isfinite(v[j]) || fabsf(v[j]) > (j < 3 ? 2.f : 1e5f)) return 0;
    for (int j = 0; j < 3; j++) if (!isfinite(m->rel[j]) || fabsf(m->rel[j]) >= 20.f) return 0;
    return 1;
}
static _Atomic uint64_t n_bad;
int en_hitfx_msg(const CoopCtrMsg *msg, int from) {
    if (msg->type != ENM_HITFX) return 0;
    if (msg->len != (int)sizeof(MHitFx)) return 1;
    if (!req_ok((const MHitFx *)msg->d)) {
        const MHitFx *b = (const MHitFx *)msg->d;
        uint32_t ty;
        uint16_t fl;
        memcpy(&ty, b->req + 0x38, 4), memcpy(&fl, b->req + 0x3c, 2);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: en: hit fx: player %d's request refused: type %08x flags %04x kind %u, or a shot's record or a vector not finite or out of range", from, ty, fl, b->kind);
        atomic_fetch_add(&n_bad, 1);
        return 1;
    }
    uint32_t w = atomic_load(&hq_w);
    if (w - atomic_load(&hq_r) >= HQ_N) return 1;   // (full: dropped)
    memcpy(&hq[w % HQ_N].m, msg->d, sizeof(MHitFx)), hq[w % HQ_N].from = from, hq[w % HQ_N].at = en_now();
    atomic_store(&hq_w, w + 1);
    atomic_fetch_add(&n_got, 1);
    return 1;
}
// Whether a user can be a Hit's source: the bits the game tests before it makes a reaction, users' words +0x24 and +0x2c at the
// type's bit, main+0x3a5e348's low five (main+0x1b91844 tests its own source so, after its post) [read].
static int src_ok(uint64_t u) {
    uint32_t bit = 0, a = 0, b = 0;
    return u && coop_rd(MOD_MAIN_BASE + 0x3a5e348, &bit, 4) && coop_rd(u + 0x24, &a, 4) && coop_rd(u + 0x2c, &b, 4) && ((a & b) >> (bit & 31) & 1);
}
// At phase 0 (coop_enemy_copy.c en_copy_phase0): each received request posted here with this game's users.
void en_hitfx_phase0(Cpu *c) {
    // (posted where the game's own posts go, the x0 it passed them. main+0x395f518 is a pointer slot: the poster
    // main+0x1b91844 loads it and then the manager through it, x0 = [[main+0x395f518]] + 0x30 [ghidra: 0x1b91c64 to
    // 0x1b91ca8]. Read once, as this file did, the post went to the slot's neighbour in main's data, and
    // build/survey-hitfx1's first replay crashed game A in main+0x7c574c reading through garbage. None is posted
    // before the game posted one itself; until then the slot read twice, as the poster reads it: build/survey-hitfx5's one
    // missed blow was a replay that came before this game had posted any)
    // (read at each phase 0, as the poster reads it, never kept: a load or a change of area may free the manager the
    // game's last post went to [the lead's review]. The x0 of that post says only that this game has posted one)
    uint64_t x0 = atomic_load(&post_x0), mgr = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x395f518));
    if (x0 && mgr && mgr + 0x30 != x0) {
        static int said;
        if (said++ < 10) rt_log("coop: en: hit fx: the reaction manager is %llx now, the game's last post went to %llx: posted to the one read now", (unsigned long long)(mgr + 0x30), (unsigned long long)x0);
    }
    uint32_t r = atomic_load(&hq_r), w = atomic_load(&hq_w);
    // (each held HOLD_NS after it came before it is posted, so this game's own post for the same blow, when its own
    // calc makes one, comes first and the replay is dropped: in build/survey-hitfx3 one replay came 19 ms after the
    // blow and this game's own post 57 ms after it, and the blow's spark played twice)
    for (; r != w && en_now() - hq[r % HQ_N].at >= HOLD_NS; r++) {
        const MHitFx *m = &hq[r % HQ_N].m;
        uint64_t e = enemy_of_id(m->id), s = coop_player_standin(hq[r % HQ_N].from), eu = e ? user_of(e) : 0, su = s ? user_of(s) : 0;
        if (!mgr || !eu || !su) {
            static int said;
            if (said++ < 20) rt_log("coop: en: hit fx: a kind %d request from player %d not posted: %s", m->kind, hq[r % HQ_N].from,
                                    !mgr ? "no reaction manager" : !e ? "no actor of its enemy here" : !eu ? "its enemy has no user" : !s ? "no stand-in of that player" : "the stand-in has no user");
            atomic_fetch_add(&n_none, 1);
            continue;
        }
        uint32_t h = (uint32_t)(e >> 4) % OWN_N;
        EnCell *ce = en_cell_of(e);   // (kind 0 from either game: a copy here or this game's own enemy; the place within 20 m)
        int ok = m->kind == 1 || (m->kind == 0 && ce);
        for (int j = 0; j < 3; j++) ok &= isfinite(m->rel[j]) && fabsf(m->rel[j]) < 20.f;
        if (!ok) { atomic_fetch_add(&n_none, 1); continue; }
        int shot = m->shot;
        if (shot && shot_met(e, su, &m->path, 1, en_now(), 300000000ull)) { atomic_fetch_add(&n_own, 1); continue; }
        if (!shot && atomic_load(&own_t[m->kind][h].enemy) == e && en_now() - atomic_load(&own_t[m->kind][h].ns) < 300000000ull) { atomic_fetch_add(&n_own, 1); continue; }
        static _Alignas(16) uint8_t req[REQ_SZ];
        float at[3] = {0, 0, 0}, p[3];
        memcpy(req, m->req, REQ_SZ);
        coop_rd((m->kind == 0 ? e : s) + COOP_ACTOR_POS, at, 12);
        for (int j = 0; j < 3; j++) p[j] = at[j] + m->rel[j];
        memcpy(req, p, 12);
        uint64_t su_src = m->kind == 0 ? su : eu, su_tgt = m->kind == 0 ? eu : su;
        if (shot) {   // (from this game's own projectile of that record when it can be a source, else from the enemy)
            uint64_t p = coop_enemy_shot_proj(e, &m->path), pu = p ? user_of(p) : 0;
            int own = src_ok(pu);
            static _Atomic int said;
            if (own) su_src = pu;
            if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: hit fx: player %d's Link struck by projectile %08x/%d (shooter %u, parent %08x/%d) of the enemy %llx: posted from %s", hq[r % HQ_N].from, m->path.key, m->path.idx, m->path.via, m->path.pkey, m->path.pidx, (unsigned long long)e, own ? "that projectile here" : p ? "the enemy (the projectile's user takes no part)" : "the enemy (no such projectile here)");
        }
        memcpy(req + 0x28, &su_src, 8), memcpy(req + 0x30, &su_tgt, 8);
        posting = 1, post_en = m->kind == 1 ? e : 0;
        coop_guest_call(c, MOD_MAIN_BASE + FN_REACT_POST, mgr + 0x30, (uint64_t)(uintptr_t)req, 0, 0);
        posting = 0, post_en = 0;
        if (shot) shot_note(e, su, &m->path, 0, en_now());
        else if (m->kind == 1) atomic_store(&rep_t[h].ns, en_now()), atomic_store(&rep_t[h].tgt, su), atomic_store(&rep_t[h].enemy, e);
        atomic_fetch_add(&n_posted, 1);
    }
    atomic_store(&hq_r, r);
    static uint32_t said;
    uint32_t fr = coop_sess_frame_no();
    if (fr - said >= 600 && (atomic_load(&n_sent) || atomic_load(&n_got))) {
        said = fr | 1;
        rt_log("coop: en: hit fx: %llu requests sent, %llu taken, %llu posted here, %llu with no enemy or stand-in here, %llu posted by this game's own calc already, %llu refused as not a Hit request's",
               (unsigned long long)atomic_load(&n_sent), (unsigned long long)atomic_load(&n_got), (unsigned long long)atomic_load(&n_posted),
               (unsigned long long)atomic_load(&n_none), (unsigned long long)atomic_load(&n_own), (unsigned long long)atomic_load(&n_bad));
    }
}
