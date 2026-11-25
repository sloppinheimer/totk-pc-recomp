// Co-op: a hidden Korok found in one game is found in the others too (docs/coop/puzzles-and-shrines.md, "G").
//
// What the game does [read: Pack/Actor/Npc_HiddenKorok{Ground,Fly} AI/HiddenKorok.brain.root.ainb, its globals at the
// AINB header +0x20, and Event/EventFlow/DmF_SY_HideCharaDiscovery]:
// - Every puzzle kind's logic graph (Logic/HiddenKorok_<Kind>) ends in HiddenKorok_Base, whose ActorLogicHiddenKorok
//   node takes "Found" when the puzzle is solved. The Korok's brain then asks for the discovery event
//   DmF_SY_HideCharaDiscovery: its request's IsRequest is Found OR the blackboard bool IsChecked (global bool #2).
// - The event is the reward: EventTriggerAppearHiddenKorok, EventTriggerSetAppearOwnGameData (the save's IsAppearKorok)
//   and GetPouchContent Obj_KorokNuts (the seed). After it the brain sets the Korok's logic plug "Appear" (from the
//   save's IsAppearKorok or its own Appear global; ExecuteLogicSetContraryBool Appear / Hide).
//
// So:
// - This game's Korok found: its blackboard IsChecked or its logic plug Appear turns true (Appear read as the game's own
//   lookup main+0x5806a8 reads a logic component's bools; which of the two the game moves on a find is not read, so either
//   counts and the log says which). Its placement hash goes to the others (ENM_KOROK, reliable), once.
// - Another game's Korok found (the reward "both", the tester's choice of 2026-11-25): this game writes IsChecked on
//   its own Korok of that placement through the game's bool setter (main+0xb37cc0, as coop_chest.c sets IsOpened), so
//   its own brain asks for its own discovery event: this player sees the Korok come out and gets the seed, saved in
//   this player's own save by this game. A Korok not loaded here waits, and is set when it loads; one already appeared
//   here is left. A Korok set so is not told back (its Appear then turns true here too).
// - TOTK_COOP_KOROK_REWARD=solver: nothing is sent or set; each player finds each Korok in their own world. A reveal
//   without the event and the seed would need the AI's own Appear global, which no blackboard reaches.
// TOTK_COOP_KOROK=0 turns it all off.
// - A player who joins late, comes back, or loads again (the enemy sync's burst, coop_enemy.c burst) is sent every Korok
//   found here and every one heard of in the session (a list, kind 2 of ENM_KOROK, its sender's own number in it: a find
//   relayed for a player gone since is still taken), so its game sets its own and gives that player the seed and the
//   event for each found before it came. An older build drops the list (its length is not MKorok's).
// - A Korok heard of is set only once it has read not-found for SETTLE_NS since it loaded, as a find here is told: one
//   found long ago in this player's own save streams in reading not-found for a few frames, and set then it played the
//   discovery event and gave the seed again. Counted ("waited to settle").
//
// [estimate] A logic plug's id is taken as murmur3_32 of its name, as the blackboard keys are (coop_ctn.c): the first
// Korok seen logs the ids and what each reads, so a session's log confirms it ("coop: korok: plugs").
#include <stdatomic.h>
#include <stdint.h>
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

#define BB_BOOLS 0x198
#define BB_SET_BOOL 0xb37cc0   // the game's blackboard bool setter (bb, index, &value): coop_chest.c
#define KN 128                 // Koroks noted here at once
#define TOLD_N 2048            // placements found elsewhere, and those sent, kept for the session (908 Koroks in all; room
                               // for one sender's junk up to its cap, PER_SENDER, beside the real ones)
#define PER_SENDER 1008        // hashes one player's catch-up lists may add here in a session (the game's seeds, about 1,008)
#define INL_N 8192             // the lists' ring: seven senders' full lists at once
#define SETTLE_NS 2000000000ull  // a Korok counts as found here only after reading not-found this long since it loaded
#define PLUG_GONE_NS 5000000000ull   // Appear unreadable in every scan this long since it loaded: taken as a plug the Korok has not

typedef struct { uint64_t hash; uint8_t player, kind, pad[6]; } MKorok;   // ENM_KOROK; kind 0 a hidden Korok, 1 a carry pair's passenger (in former padding)
#define KIND_CARRY 1
#define KIND_LIST 2   // (a catch-up list: an MKorok with hash 0, kind 2, pad[2..5] the count n, then n placement hashes)
#define LIST_MAX 120  // (hashes in one list message)

uint32_t en_bb_hash(const char *name);   // coop_enemy_copy.c: murmur3_32

static int on(void) {
    static int v = -1;
    if (v < 0) { const char *e = cfg_get("TOTK_COOP_KOROK"); v = !(e && *e == '0'); }
    return v;
}
static int reward_both(void) {
    static int v = -1;
    if (v < 0) { const char *e = cfg_get("TOTK_COOP_KOROK_REWARD"); v = !(e && !strcmp(e, "solver")); }
    return v;
}

static _Atomic uint32_t n_sent, n_set, n_already, n_waiting, n_told, n_dropped, n_by_checked, n_by_appear, n_early, n_full, n_refused;
static _Atomic uint32_t n_ev_seen, n_ev_never, ev_wait_sum_ms, ev_wait_max_ms;   // (the discovery event's waits here)
static _Atomic uint32_t n_list_sent, n_list_hashes_sent, n_list_heard, n_list_hashes_heard, n_list_new, n_settle_wait, n_list_capped, n_list_unrelayed;
static _Atomic uint32_t n_appear_gone, n_no_checked;   // (scans a heard Korok's Appear was taken as none by PLUG_GONE_NS; scans one had no IsChecked)

// ---- a logic component's bool, by plug id: main+0x5806a8 read as plain reads, without its "not found" log ----
// (L = [[actor+0x228]+0xd0]; three trees of nodes {+0 left, +8 right, +0x18 u32 id}: L+0x120 the set values (+0x1c set,
// +0x1d value); then, when L+0x30 is 0, the definition's at [[L+0x28]+8]+0x20 (+0x38 a flag that reads false, +0x28 a
// pointer to the value); else L+0x80 (+0x1c the value). -1: none found or not readable; PLUG_NONE: the definitions'
// tree, every plug the actor's logic has, read to its end without that id: the actor has no such plug. The game's own
// read, main+0x5806a8, ends there too in that mode: false, with no other place looked in and no log.)
#define PLUG_NONE (-3)   // (-2 is a Korok's "not in the last scan", kr[] and was/wasc)
static int tree_find(uint64_t root, uint32_t id, uint64_t *node) {   // (1 found, 0 the tree read to its end without it, -1 a read failed)
    for (int n = 0; root && n < 64; n++) {
        uint32_t k = 0;
        if (!coop_rd(root + 0x18, &k, 4)) return -1;
        if (k == id) { *node = root; return 1; }
        root = coop_rd_ptr(root + (k < id ? 8 : 0));
    }
    return root ? -1 : 0;
}
static int plug_bool(uint64_t actor, uint32_t id) {
    uint64_t t = actor ? coop_rd_ptr(actor + 0x228) : 0, L = t ? coop_rd_ptr(t + 0xd0) : 0, nd = 0;
    uint8_t b = 0, b2 = 0;
    if (!L || !coop_rd_ptr(L + 0x20)) return -1;
    if (tree_find(coop_rd_ptr(L + 0x120), id, &nd) == 1 && coop_rd(nd + 0x1c, &b, 1)) {
        if (b) return coop_rd(nd + 0x1d, &b2, 1) ? b2 != 0 : -1;
    }
    uint8_t mode = 0;
    coop_rd(L + 0x30, &mode, 1);
    if (!mode) {
        uint64_t d = coop_rd_ptr(L + 0x28), d8 = d ? coop_rd_ptr(d + 8) : 0, root = d8 ? coop_rd_ptr(d8 + 0x20) : 0;
        int f = root ? tree_find(root, id, &nd) : -1;
        if (f == 0) return PLUG_NONE;
        if (f == 1) {
            if (coop_rd(nd + 0x38, &b, 1) && b) return 0;
            uint64_t vp = coop_rd_ptr(nd + 0x28);
            return vp && coop_rd(vp, &b2, 1) ? b2 != 0 : -1;
        }
    } else if (tree_find(coop_rd_ptr(L + 0x80), id, &nd) == 1 && coop_rd(nd + 0x1c, &b2, 1)) return b2 != 0;
    return -1;
}

// ---- the actor's blackboard bool IsChecked ----
// (the bool's index; -1 not readable, PLUG_NONE the table read and no such key in it: the blackboard has no such bool)
static int checked_index(uint64_t bb, uint32_t h) {
    uint64_t tab = bb ? coop_rd_ptr(bb + BB_BOOLS + 0x30) : 0;
    int32_t size = 0, count = 0;
    if (!tab || !coop_rd(bb + BB_BOOLS + 0x3c, &size, 4) || !coop_rd(bb + BB_BOOLS, &count, 4) || size <= 0 || size > 4096) return -1;
    uint32_t at = h % (uint32_t)size;
    for (int i = 0; i < size; i++, at = (at + 1) % (uint32_t)size) {
        struct { uint32_t hash; int32_t index; } e;
        if (!coop_rd(tab + 8 * (uint64_t)at, &e, 8)) return -1;
        if (!e.hash) return PLUG_NONE;
        if (e.hash == h) return e.index >= 0 && e.index < count ? e.index : -1;
    }
    return PLUG_NONE;
}
static uint64_t actor_bb(uint64_t a) {
    uint64_t t = a ? coop_rd_ptr(a + 0x228) : 0, c0 = t ? coop_rd_ptr(t) : 0;
    return c0 ? coop_rd_ptr(c0 + 0x10) : 0;
}
static int is_checked(uint64_t a) {   // 1 set, 0 not, -1 not readable, PLUG_NONE no such bool (values at +0x198 +8: coop_chest.c is_opened)
    uint64_t bb = actor_bb(a);
    int ix = checked_index(bb, en_bb_hash("IsChecked"));
    if (ix == PLUG_NONE) return PLUG_NONE;
    uint64_t vals = ix >= 0 ? coop_rd_ptr(bb + BB_BOOLS + 8) : 0;
    uint8_t b = 0;
    if (!vals || !coop_rd(vals + (uint64_t)ix, &b, 1)) return -1;
    return b != 0;
}

// ---- the Koroks here: every hidden Korok actor, by its placement hash ----
static struct { uint64_t actor, hash; uint32_t gen; int8_t appear, checked; } kr[KN];
static int nkr;
static uint64_t told[TOLD_N];   // placements found in another game (set here, or waiting to be)
static uint8_t told_done[TOLD_N];
static uint64_t told_set_ns[TOLD_N];   // (when this game wrote its IsChecked: the discovery event's wait counted from it)
static int ntold;
static uint64_t sent_h[TOLD_N];
static int nsent;
static int has(const uint64_t *v, int n, uint64_t h) { for (int i = 0; i < n; i++) if (v[i] == h) return 1; return 0; }

#define KC 32                  // carry pairs' passengers noted here at once (carry_phase, below)
#define CARRY_WAIT_NS 15000000000ull
static struct { uint64_t actor, hash; int8_t prog, clear; float pos[3]; } kc[KC];
static int nkc;
// (from the shared look of every actor, coop_world.c coop_actors_recent_st, at most 10 frames old: it walked the pool
// itself every 15 frames before; its state read again here)
static void scan_one(uint64_t a, const char *nm, uint32_t key, int st0, void *arg) {
    (void)key, (void)st0, (void)arg;
    if (!strncmp(nm, "KorokCarryPassenger_Pair", 24)) {   // (a carry pair's passenger: carry_phase)
        int32_t cst = 0;
        uint64_t ch = coop_rd(a + COOP_ACTOR_STATE, &cst, 4) && cst >= 1 && cst <= 6 ? en_hash_of(a) : 0;
        if (ch && nkc < KC) kc[nkc].actor = a, kc[nkc].hash = ch, kc[nkc].prog = kc[nkc].clear = -2, nkc++;
        return;
    }
    if (nkr >= KN || strncmp(nm, "Npc_HiddenKorok", 15)) return;
    int32_t st = 0;
    uint32_t g = 0;
    if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 1 || st > 6 || !coop_rd(a + 0x10, &g, 4)) return;
    uint64_t h = en_hash_of(a);
    if (!h) return;
    kr[nkr].actor = a, kr[nkr].hash = h, kr[nkr].gen = g, kr[nkr].appear = -2, kr[nkr].checked = -2, nkr++;
}
static void scan(void) {   // (every hidden Korok actor live here, its own state 1 to 6: a hidden one stands at state 1)
    void coop_actors_recent_st(int lo, void (*fn)(uint64_t, const char *, uint32_t, int, void *), void *arg);   // coop_world.c
    nkr = 0, nkc = 0;
    coop_actors_recent_st(1, scan_one, NULL);
}

// ---- the carry pairs (docs/coop/puzzles-and-shrines.md "Carry pairs") ----
// A pair is a passenger Korok (KorokCarryPassenger_Pair, placed) that a player carries on its back or a contraption to
// its friend (KorokCarry_Destination). [read: their packs' AI, Logic/KorokCarry_Pair_*] The friend clears the pair by a
// physics contact (HoldSendMessageToKorokCarryBySensorHitInfo, a message to the passenger, whose
// ExecuteKorokCarryStartReceiver then runs KorokCarryProcessWhenClear and the pair's event with its seed); the
// pair's ProgressKeeper writes the save's KorokCarryProgress[its instance id] = Clear. The carried passenger is a placed
// object a Link moves, which the object mirror carries to the other games by its key (coop_players.c prop_fn, "touched"),
// so the other game's own passenger follows the carrier's stand-in and reaches its own friend, whose contact clears that
// game's own pair: the reward in both, by each game's own event [estimate: read, not run]. This watch shows whether it
// does: each game's passengers' blackboard IsInProgress and IsClear by placement hash, a clear told to the others (kind
// KIND_CARRY), and the other game's own clear of that pair counted, or its absence after CARRY_WAIT_NS.
static struct { uint64_t hash, heard_ns; uint8_t done; } ctold[64];
static int nctold;
static _Atomic uint32_t n_carry_start, n_carry_clear, n_carry_sent, n_carry_heard, n_carry_both, n_carry_not;
static int bb_bool(uint64_t a, const char *key) {   // an actor's blackboard bool by name: 1, 0, -1 none or not readable
    uint64_t bb = actor_bb(a);
    int ix = checked_index(bb, en_bb_hash(key));
    uint64_t vals = ix >= 0 ? coop_rd_ptr(bb + BB_BOOLS + 8) : 0;
    uint8_t b = 0;
    if (!vals || !coop_rd(vals + (uint64_t)ix, &b, 1)) return -1;
    return b != 0;
}
static void carry_phase(uint64_t now_ns) {
    static struct { uint64_t hash; int8_t prog, clear; } prev[KC];
    static int nprev;
    char nm[48];
    for (int i = 0; i < nkc; i++) {
        uint64_t a = kc[i].actor, h = kc[i].hash;
        int pr = bb_bool(a, "IsInProgress"), cl = bb_bool(a, "IsClear");
        kc[i].prog = (int8_t)pr, kc[i].clear = (int8_t)cl;
        coop_rd(a + COOP_ACTOR_POS, kc[i].pos, 12);
        int wp = -2, wc = -2;
        for (int k = 0; k < nprev; k++) if (prev[k].hash == h) wp = prev[k].prog, wc = prev[k].clear;
        if (pr == 1 && wp == 0) {
            uint32_t n = atomic_fetch_add(&n_carry_start, 1) + 1;
            rt_log("coop: korok: carry: %s %016llx is carried here, at %.1f %.1f %.1f (%u so far)", coop_actor_name(a, nm, sizeof nm), (unsigned long long)h,
                   kc[i].pos[0], kc[i].pos[1], kc[i].pos[2], n);
        }
        if (cl == 1 && wc == 0) {
            uint32_t n = atomic_fetch_add(&n_carry_clear, 1) + 1;
            int ti = -1;
            for (int k = 0; k < nctold; k++) if (ctold[k].hash == h) ti = k;
            rt_log("coop: korok: carry: %s %016llx cleared here at %.1f %.1f %.1f%s (%u so far)", coop_actor_name(a, nm, sizeof nm), (unsigned long long)h,
                   kc[i].pos[0], kc[i].pos[1], kc[i].pos[2], ti >= 0 ? ", after another game's clear of it" : "", n);
            if (ti >= 0 && !ctold[ti].done) ctold[ti].done = 1, atomic_fetch_add(&n_carry_both, 1);
            if (ti < 0 && reward_both()) {   // (this game's own clear: told, once; a clear that followed another's is not told back)
                MKorok m = {.hash = h, .player = (uint8_t)coop_net_id(), .kind = KIND_CARRY};
                void en_send_all(int type, const void *d, int len);   // coop_enemy.c
                en_send_all(ENM_KOROK, &m, (int)sizeof m);
                atomic_fetch_add(&n_carry_sent, 1);
                if (nctold < 64) ctold[nctold].hash = h, ctold[nctold].heard_ns = 0, ctold[nctold++].done = 1;   // (its own: never waited on)
            }
        }
    }
    for (int k = 0; k < nctold; k++) {   // (another game's clear: this game's own pair cleared too, or not, within CARRY_WAIT_NS)
        if (ctold[k].done || !ctold[k].heard_ns || now_ns - ctold[k].heard_ns < CARRY_WAIT_NS) continue;
        ctold[k].done = 1;
        int here = -1;
        for (int i = 0; i < nkc; i++) if (kc[i].hash == ctold[k].hash) here = i;
        uint32_t n = atomic_fetch_add(&n_carry_not, 1) + 1;
        rt_log("coop: korok: carry: %016llx cleared in another game, not here within %.0f s (%s; %u such)", (unsigned long long)ctold[k].hash, CARRY_WAIT_NS / 1e9,
               here < 0 ? "its passenger is not loaded here" : kc[here].clear == 1 ? "it reads clear now" : "its passenger stands here, not delivered", n);
    }
    nprev = 0;
    for (int i = 0; i < nkc && i < KC; i++) prev[nprev].hash = kc[i].hash, prev[nprev].prog = kc[i].prog, prev[nprev++].clear = kc[i].clear;
}

// ---- heard: another game's Korok found ----
static _Atomic uint32_t in_w, in_r;
static MKorok in_q[32];
static _Atomic uint32_t inl_w, inl_r;   // (the catch-up lists' hashes and their senders: up to INL_N waiting)
static struct { uint64_t hash; uint8_t from; } inl_q[INL_N];
static uint32_t list_added[COOP_MAX_PLAYERS + 1];   // (phase 0: hashes each sender's lists added to told[], capped at PER_SENDER)
int coop_korok_msg(const CoopCtrMsg *m) {   // (en_fx_msg, the net thread)
    if (m->type != ENM_KOROK) return 0;
    if (on() && reward_both() && m->len > (int)sizeof(MKorok)) {   // (a catch-up list)
        MKorok h;
        uint32_t n = 0;
        memcpy(&h, m->d, sizeof h), memcpy(&n, h.pad + 2, 4);
        if (m->from_id < 1 || m->from_id > COOP_MAX_PLAYERS || h.hash || h.kind != KIND_LIST || h.player != m->from_id || m->from_id == coop_net_id() ||
            n > LIST_MAX || m->len != (int)(sizeof(MKorok) + n * 8)) { atomic_fetch_add(&n_refused, 1); return 1; }
        atomic_fetch_add(&n_list_heard, 1);
        for (uint32_t i = 0; i < n; i++) {
            uint32_t w = atomic_load(&inl_w);
            if (w - atomic_load(&inl_r) >= INL_N) { atomic_fetch_add(&n_dropped, n - i); break; }
            memcpy(&inl_q[w % INL_N].hash, m->d + sizeof(MKorok) + 8 * i, 8), inl_q[w % INL_N].from = (uint8_t)m->from_id;
            atomic_store(&inl_w, w + 1);
            atomic_fetch_add(&n_list_hashes_heard, 1);
        }
        return 1;
    }
    if (!on() || !reward_both() || m->len != (int)sizeof(MKorok)) return 1;
    {   // (from another player here, and the player it names: a message of this game's own, or naming another, is dropped)
        MKorok k;
        memcpy(&k, m->d, sizeof k);
        int me = coop_net_id();
        if (m->from_id < 1 || m->from_id > COOP_MAX_PLAYERS || m->from_id == me || k.player != m->from_id || !k.hash) { atomic_fetch_add(&n_refused, 1); return 1; }
    }
    uint32_t w = atomic_load(&in_w);
    if (w - atomic_load(&in_r) >= 32) { atomic_fetch_add(&n_dropped, 1); return 1; }
    memcpy(&in_q[w % 32], m->d, sizeof(MKorok));
    atomic_store(&in_w, w + 1);
    return 1;
}

// The catch-up list to player id (coop_enemy.c burst, phase 0 as en_korok_phase0): every Korok found here and every one
// heard of, LIST_MAX to a message, this game's own number in each.
void coop_korok_burst(int id) {
    if (!on() || !reward_both() || (!nsent && !ntold)) return;
    void en_send(int id, int type, const void *d, int len);   // coop_enemy.c
    static uint8_t buf[sizeof(MKorok) + LIST_MAX * 8];
    uint32_t n = 0, total = 0;
    for (int i = 0; i <= nsent + ntold; i++) {
        uint64_t h = i < nsent ? sent_h[i] : i < nsent + ntold ? told[i - nsent] : 0;
        // (a heard one is relayed only once this game has seen a Korok of that placement, set or already found: a hash
        // that names no Korok, sent by a broken or modified game, goes no further than this game)
        if (h && i >= nsent && i < nsent + ntold && !told_done[i - nsent]) { atomic_fetch_add(&n_list_unrelayed, 1); h = 0; }
        if (h && !(i >= nsent && has(sent_h, nsent, h))) memcpy(buf + sizeof(MKorok) + 8 * n, &h, 8), n++, total++;
        if (n == LIST_MAX || (i == nsent + ntold && n)) {
            MKorok hd;
            memset(&hd, 0, sizeof hd);
            hd.player = (uint8_t)coop_net_id(), hd.kind = KIND_LIST, memcpy(hd.pad + 2, &n, 4);
            memcpy(buf, &hd, sizeof hd);
            en_send(id, ENM_KOROK, buf, (int)(sizeof(MKorok) + n * 8));
            atomic_fetch_add(&n_list_sent, 1);
            n = 0;
        }
    }
    atomic_fetch_add(&n_list_hashes_sent, total);
    rt_log("coop: korok: catch-up to player %d: %u Koroks (%d found here, %d heard of)", id, total, nsent, ntold);
}

// Phase 0, every 15 frames (coop_enemy_copy.c en_copy_phase0)
void en_korok_phase0(Cpu *c) {
    if (!on() || !reward_both()) return;
    static uint32_t tick;
    for (uint32_t r = atomic_load(&in_r), w = atomic_load(&in_w); r != w; r++) {   // (the heard ones first)
        MKorok k = in_q[r % 32];
        atomic_store(&in_r, r + 1);
        if (k.kind == KIND_CARRY) {   // (a carry pair cleared in another game: waited on in carry_phase)
            int seen = 0;
            for (int j = 0; j < nctold && !seen; j++) seen = ctold[j].hash == k.hash;
            atomic_fetch_add(&n_carry_heard, 1);
            if (!seen && nctold < 64) ctold[nctold].hash = k.hash, ctold[nctold].heard_ns = plat_now_ns() | 1, ctold[nctold++].done = 0;
            continue;
        }
        if (k.kind) continue;   // (a kind this build does not know)
        if (!has(told, ntold, k.hash)) {
            if (ntold < TOLD_N) told[ntold] = k.hash, told_done[ntold] = 0, ntold++, atomic_fetch_add(&n_told, 1);
            else atomic_fetch_add(&n_full, 1);
        }
    }
    for (uint32_t r = atomic_load(&inl_r), w = atomic_load(&inl_w); r != w; r++) {   // (the catch-up lists' hashes)
        uint64_t h = inl_q[r % INL_N].hash;
        int from = inl_q[r % INL_N].from;
        atomic_store(&inl_r, r + 1);
        if (!h || has(told, ntold, h) || has(sent_h, nsent, h)) continue;   // (known already, or found here)
        if (from < 1 || from > COOP_MAX_PLAYERS || list_added[from] >= PER_SENDER) { atomic_fetch_add(&n_list_capped, 1); continue; }   // (one sender's junk fills no more)
        if (ntold < TOLD_N) told[ntold] = h, told_done[ntold] = 0, ntold++, list_added[from]++, atomic_fetch_add(&n_list_new, 1);
        else atomic_fetch_add(&n_full, 1);
    }
    if (++tick % 15) return;
    static uint64_t prev_h[KN];
    static int8_t prev_a[KN], prev_c[KN];
    static uint64_t prev_z[KN];   // (since when it has read not-found, Appear and IsChecked both not true, in every scan; 0: not)
    static uint64_t prev_z0[KN];  // (since when both have read 0, readable and not found, in every scan: a heard Korok's settle)
    static uint64_t prev_m1[KN];  // (since when Appear has read -1 in every scan since it loaded; ~0: it has read something else)
    uint64_t now_ns = plat_now_ns(), zs[KN], zs0[KN], m1[KN];
    static int nprev;
    scan();
    carry_phase(now_ns);
    static uint32_t id_found, id_appear;
    if (!id_appear) id_found = en_bb_hash("Found"), id_appear = en_bb_hash("Appear");
    static int said_plugs;
    char nm[48];
    for (int i = 0; i < nkr; i++) {
        uint64_t a = kr[i].actor, h = kr[i].hash;
        int ap = plug_bool(a, id_appear), ck = is_checked(a);
        kr[i].appear = (int8_t)ap, kr[i].checked = (int8_t)ck;
        if (!said_plugs) {
            said_plugs = 1;
            rt_log("coop: korok: plugs (murmur3 ids): Found %08x reads %d, Appear %08x reads %d, Run reads %d, EmmitEffect reads %d, on %s %016llx (-1: not readable, -3: no such plug)",
                   id_found, plug_bool(a, id_found), id_appear, ap, plug_bool(a, en_bb_hash("Run")), plug_bool(a, en_bb_hash("EmmitEffect")),
                   coop_actor_name(a, nm, sizeof nm), (unsigned long long)h);
        }
        int was = -2, wasc = -2;
        uint64_t wasz = 0, wasz0 = 0, wasm1 = 0;
        for (int k = 0; k < nprev; k++) if (prev_h[k] == h) was = prev_a[k], wasc = prev_c[k], wasz = prev_z[k], wasz0 = prev_z0[k], wasm1 = prev_m1[k];
        zs[i] = ap != 1 && ck != 1 ? (wasz ? wasz : now_ns) : 0;
        // (the settle runs on the plugs the Korok has: one it has not (PLUG_NONE: its logic's definitions read without it;
        // or Appear unreadable, -1, in every scan since it loaded, for PLUG_GONE_NS: not told apart from not loaded yet,
        // so taken as none) is left out; one it has must read 0, and an unreadable read, -1, starts the settle again: a
        // save still streaming in. The lead's review of 3157fc6e4: a kind with no Appear plug was never set here)
        m1[i] = ap != -1 ? ~0ull : wasm1 == ~0ull ? ~0ull : wasm1 ? wasm1 : now_ns;
        int ap_none = ap == PLUG_NONE || (m1[i] != ~0ull && now_ns - m1[i] >= PLUG_GONE_NS);
        if (ap_none && ap != PLUG_NONE) atomic_fetch_add(&n_appear_gone, 1);   // (taken as none by the wait: counted every scan)
        zs0[i] = (ap == 0 || ap_none) && ck == 0 ? (wasz0 ? wasz0 : now_ns) : 0;
        int ti = -1;
        for (int k = 0; k < ntold; k++) if (told[k] == h) ti = k;
        // (found here: its blackboard IsChecked or its logic plug Appear turned true since the last look, both read twice a
        // second; which of the two is the game's own sign of a find is not read, so either counts, and each is counted. A
        // Korok this file set from another game's word is in told[], so its own turn is never sent back)
        int by_ck = ck == 1 && wasc == 0, by_ap = ap == 1 && was == 0;
        // (and only one that read not-found for SETTLE_NS since it loaded: a Korok found long ago can stream in with Appear
        // 0 and take it from the save's IsAppearKorok a few frames later, which is no find; the lead's review of f019f0d2a)
        if ((by_ck || by_ap) && ti < 0 && (!wasz || now_ns - wasz < SETTLE_NS)) {
            uint32_t n = atomic_fetch_add(&n_early, 1) + 1;
            if (n <= 20 || n % 100 == 0)
                rt_log("coop: korok: %s %016llx turned found %.1f s after it loaded: taken as its saved state, not told (%u so far)",
                       coop_actor_name(a, nm, sizeof nm), (unsigned long long)h, wasz ? (double)(now_ns - wasz) / 1e9 : 0.0, n);
            by_ck = by_ap = 0;
        }
        if ((by_ck || by_ap) && ti < 0 && !has(sent_h, nsent, h) && nsent >= TOLD_N) atomic_fetch_add(&n_full, 1);
        if ((by_ck || by_ap) && ti < 0 && !has(sent_h, nsent, h) && nsent < TOLD_N) {
            MKorok m = {.hash = h, .player = (uint8_t)coop_net_id()};
            void en_send_all(int type, const void *d, int len);   // coop_enemy.c
            en_send_all(ENM_KOROK, &m, (int)sizeof m);
            sent_h[nsent++] = h;
            uint32_t n = atomic_fetch_add(&n_sent, 1) + 1;
            if (by_ck) atomic_fetch_add(&n_by_checked, 1);
            if (by_ap) atomic_fetch_add(&n_by_appear, 1);
            rt_log("coop: korok: %s %016llx found here (%s%s): told to the others (%u so far)", coop_actor_name(a, nm, sizeof nm),
                   (unsigned long long)h, by_ck ? "IsChecked" : "", by_ck && by_ap ? " and Appear" : by_ap ? "Appear" : "", n);
        }
        if (ti >= 0 && !told_done[ti]) {   // (found in another game: its own event here, by IsChecked)
            if (ap == 1 || ck == 1) { told_done[ti] = 1; atomic_fetch_add(&n_already, 1); continue; }   // (found here already: appeared, or checked)
            if (ck == PLUG_NONE) { atomic_fetch_add(&n_no_checked, 1); continue; }   // (no IsChecked to set: nothing this file can do; counted every scan)
            if (!zs0[i] || now_ns - zs0[i] < SETTLE_NS) { atomic_fetch_add(&n_settle_wait, 1); continue; }   // (its plugs read 0 for SETTLE_NS since it loaded: its saved state may still come)
            told_done[ti] = 1;
            uint64_t bb = actor_bb(a);
            int ix = checked_index(bb, en_bb_hash("IsChecked"));
            static uint8_t one = 1;
            if (ix < 0) { told_done[ti] = 0; continue; }   // (its blackboard not readable now: asked again)
            coop_guest_call(c, MOD_MAIN_BASE + BB_SET_BOOL, bb, (uint64_t)ix, (uint64_t)(uintptr_t)&one, 0);
            told_set_ns[ti] = now_ns;
            uint32_t n = atomic_fetch_add(&n_set, 1) + 1;
            rt_log("coop: korok: %s %016llx found in another game: its IsChecked set here, so its own discovery event comes (%u so far)",
                   coop_actor_name(a, nm, sizeof nm), (unsigned long long)h, n);
        }
    }
    // The discovery event's wait in this game, from its IsChecked written to the event playing [read: the game brings
    // a player into an event itself when it can: Player.action.root's InterruptWaitForEventStart, and the pre-event
    // pose by what the player does, Player.scheduler.reactionpreevent (Wait, Ride, Swim, Crouch, Manipulate ...); so no
    // gate here, the wait only counted]. One wait at a time: the oldest set and not yet seen.
    {
        int coop_story_event_name(char *name, int n);   // coop_story.c
        char ev[64];
        coop_story_event_name(ev, sizeof ev);
        int playing = !strcmp(ev, "DmF_SY_HideCharaDiscovery");
        for (int k = 0; k < ntold; k++) {
            if (!told_set_ns[k]) continue;
            double w = (double)(now_ns - told_set_ns[k]) / 1e9;
            if (playing) {
                told_set_ns[k] = 0;
                uint32_t n = atomic_fetch_add(&n_ev_seen, 1) + 1;
                if (w * 1000 > atomic_load(&ev_wait_max_ms)) atomic_store(&ev_wait_max_ms, (uint32_t)(w * 1000));
                atomic_fetch_add(&ev_wait_sum_ms, (uint32_t)(w * 1000));
                rt_log("coop: korok: %016llx's discovery event plays here %.1f s after its IsChecked was set (%u such)", (unsigned long long)told[k], w, n);
            } else if (w > 120) {
                told_set_ns[k] = 0;
                uint32_t n = atomic_fetch_add(&n_ev_never, 1) + 1;
                rt_log("coop: korok: %016llx's discovery event did not play here within 120 s of its IsChecked (%u such)", (unsigned long long)told[k], n);
            }
            break;
        }
    }
    nprev = 0;
    for (int i = 0; i < nkr && i < KN; i++) prev_h[nprev] = kr[i].hash, prev_c[nprev] = kr[i].checked, prev_z[nprev] = zs[i], prev_z0[nprev] = zs0[i], prev_m1[nprev] = m1[i], prev_a[nprev++] = kr[i].appear;
    uint32_t wait = 0;
    for (int k = 0; k < ntold; k++) wait += !told_done[k];
    atomic_store(&n_waiting, wait);
    static uint64_t said_ns, said_carry_ns;
    uint64_t now = plat_now_ns();
    if ((atomic_load(&n_carry_start) || atomic_load(&n_carry_heard)) && now - said_carry_ns > 30000000000ull) {
        said_carry_ns = now;
        rt_log("coop: korok: carry: %u carried here, %u cleared here (%u told), %u clears heard from another game, %u of them cleared here too, %u not within %.0f s",
               atomic_load(&n_carry_start), atomic_load(&n_carry_clear), atomic_load(&n_carry_sent), atomic_load(&n_carry_heard), atomic_load(&n_carry_both),
               atomic_load(&n_carry_not), CARRY_WAIT_NS / 1e9);
    }
    if ((atomic_load(&n_sent) || atomic_load(&n_told) || atomic_load(&n_list_heard) || atomic_load(&n_list_sent)) && now - said_ns > 30000000000ull) {
        said_ns = now;
        rt_log("coop: korok: %u found here and told (%u by IsChecked, %u by Appear); %u heard from another game, %u of them set here, %u appeared here already, %u not loaded here yet; %u dropped (queue full); %u turned found within 2 s of loading (not told); %u past the 2048 kept; %u messages refused (sender); discovery events played %u (wait %.1f s on average, %.1f s at most), not within 120 s %u; catch-up lists: %u sent (%u Koroks), %u heard (%u Koroks, %u new here); scans a heard Korok waited to settle %u; list hashes past a sender's cap %u, heard ones not relayed (not seen here) %u; scans Appear unreadable past 5 s, taken as none %u, scans with no IsChecked %u",
               atomic_load(&n_sent), atomic_load(&n_by_checked), atomic_load(&n_by_appear), atomic_load(&n_told), atomic_load(&n_set), atomic_load(&n_already), wait, atomic_load(&n_dropped), atomic_load(&n_early), atomic_load(&n_full), atomic_load(&n_refused), atomic_load(&n_ev_seen),
               atomic_load(&n_ev_seen) ? atomic_load(&ev_wait_sum_ms) / 1000.0 / atomic_load(&n_ev_seen) : 0.0, atomic_load(&ev_wait_max_ms) / 1000.0, atomic_load(&n_ev_never),
               atomic_load(&n_list_sent), atomic_load(&n_list_hashes_sent), atomic_load(&n_list_heard), atomic_load(&n_list_hashes_heard), atomic_load(&n_list_new), atomic_load(&n_settle_wait), atomic_load(&n_list_capped), atomic_load(&n_list_unrelayed), atomic_load(&n_appear_gone), atomic_load(&n_no_checked));
    }
}
