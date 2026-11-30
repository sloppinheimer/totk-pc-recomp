// Co-op: a hidden Korok one player finds is found, with its seed, for a player who was there ("Only if there", the tester,
// 2026-11-30; docs/coop/puzzles-and-shrines.md "Koroks, only if there").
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
// - The brain (AI/HiddenKorok.brain.root.ainb) [read, 2026-11-30]: each time it runs it sets the logic outputs Appear and Hide
//   from the save's IsAppearKorok (or its own Appear), ExecuteLogicSetContraryBool main+0x2367670. Appear true: it stands there
//   found, and asks for no event whatever Found and IsChecked say. Appear false: it asks for the event while Found OR IsChecked
//   (SimpleRequestEventWithArg: only with the event member's request state, [comps+0x88]+0x24, at 0). It runs in the PreCalc
//   job, which the actor's LODParam lets run every 64 frames, and only in an actor that is calculated (within 70 m of the Link).
//   An output's id in the definitions' tree is its name's hash ^ 7, its node of type 7, its value's pointer tagged: read by the
//   input's id (main+0x5806a8) neither is there, and until 2026-11-30 every Korok read "no such plug". So the run korok1 wrote
//   IsChecked on a Korok its save had found already (the camp save holds Obj_ProofKorok, the gift for all of them), and no event
//   came in either game.
// - This game's Korok found: its Appear turns true, its Found while it reads hidden (the puzzle solved here), or its IsChecked
//   (looked at). Its placement hash goes to the others (ENM_KOROK, reliable), once.
// - Another game's Korok found, with this player there (within THERE_M of it, in its map, as it was heard: coop_korok_msg):
//   this game writes IsChecked on its own Korok of that placement through the game's bool setter (main+0xb37cc0, as
//   coop_chest.c sets IsOpened), so its own brain asks for its own discovery event: this player sees the Korok come out and
//   gets the seed, saved in this player's own save by this game. Set only while its brain says it is hidden (Hide true, Appear
//   false) and the actor is calculated (state 4), and again each look until the event is asked for. So one not loaded here, or
//   over about 70 m off, asleep, waits: its event comes when this player is near enough for the Korok to run, as a solver is. No
//   event asked for within ASK_S of that: it is asked for once by name, as the brain's node does (main+0x2b231cc, the event
//   member's request, its own actor the starter). One already appeared here is left. A Korok set so is not told back.
// - Not there: nothing, now or later. A player who joins, comes back or loads again gets no Korok either (the burst,
//   coop_enemy.c burst, names those found before only as not theirs).
// - A Korok found without this player stays to be found here, with its puzzle not done here by the others: what another
//   game says of a puzzle's things is not taken while this player is farther than TAKE_M (a rock's, TAKE_ROCK_M) from them,
//   which is always within THERE_M of their Korok, nor, once the Korok was found without this player, at all, until this game finds it (coop_korok_left, asked by coop_players.c). Nor are its
//   things in the log of what the session destroyed (coop_korok_piece): they come back by the game's own rule.
// - THERE_M [read: RSDB/ActorInfo and the Banc files of 1.4.3]: a hidden Korok is loaded within 170 m, its areas and answer
//   checks within 180 m, so beyond 200 m this game can find none by what its stand-ins, objects or copies do; and the
//   farthest a solver stands is a balloon's 76 m from its Korok and the 120 m it is told from. The parts of a puzzle lie
//   within 116 m of its Korok (PART_M), but a flower chase's (161 m), which keeps nothing, and a race's start.
//
// A logic plug's id is murmur3_32 of its name [seen: the inputs Found, Run and EmmitEffect are found by it].
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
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
#define EVMEMBER 0x88            // a component of the actor's: its event member (+0x24 the request's state: 0 none, 1 asked for)
#define REQ_BY_NAME 0x2b231cc    // (event member, &its name's char *): the event asked for, its actor the starter
#define ASK_S 3
#define KOROK_EVENT "DmF_SY_HideCharaDiscovery"
#define TOLD_N 2048            // placements found elsewhere, and those sent, kept for the session (908 Koroks in all)
#define THERE_M 200.0f           // a player this near a Korok as it is found was there (the head of this file)
#define PART_M 130.0f            // a puzzle's things, from its Korok
#define TAKE_M 120.0f            // a Korok's thing is taken from another game only with this player this near it (it lies
                                 // within 76 m of its Korok, so this player is within THERE_M of that: never one not there)
#define TAKE_ROCK_M 84.0f        // and a loose or rolling rock, which lies within 116 m of its Korok
#define SPOT_M 12.0f             // and any placed thing or food this near it (a roof over the statue, an offering on the plate)
#define LEFT_N 512               // Koroks found without this player, kept for the session (a ring)
#define SETTLE_NS 2000000000ull  // a Korok counts as found here only after reading not-found this long since it loaded

// ENM_KOROK: the Korok's placement hash, its finder, the map and the place it was found at. kind 0 a hidden Korok found now,
// 1 a carry pair's passenger delivered now, 2 one of either found before its receiver came (KIND_BEFORE: never the receiver's)
typedef struct { uint64_t hash; uint8_t player, kind; uint16_t map; float pos[3]; } MKorok;
_Static_assert(sizeof(MKorok) == 24, "the wire's");
#define KIND_CARRY 1
#define KIND_BEFORE 2
#define KIND_BEFORE_CARRY 3

uint32_t en_bb_hash(const char *name);   // coop_enemy_copy.c: murmur3_32


static _Atomic uint32_t n_sent, n_set, n_already, n_waiting, n_told, n_dropped, n_by_checked, n_by_appear, n_by_found, n_unread, n_early, n_full, n_refused;
static _Atomic uint32_t n_ev_seen, n_ev_never, ev_wait_sum_ms, ev_wait_max_ms;   // (the discovery event's waits here)
static _Atomic uint32_t n_by_name, n_not_there, n_before_sent, n_before_heard, n_left_back, n_left_moves, n_settle_wait;
static _Atomic uint32_t n_no_checked;   // (looks a heard Korok had no IsChecked)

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

// An output of the actor's logic (Appear, Hide): 1, 0, -1 not readable, PLUG_NONE. (The definitions' tree by id ^ 7, as
// main+0x2367670 writes it: a node of type 7 at +0x38, its value at [+0x28] without the two tag bits.)
static int plug_out(uint64_t actor, uint32_t id) {
    uint64_t t = actor ? coop_rd_ptr(actor + 0x228) : 0, L = t ? coop_rd_ptr(t + 0xd0) : 0, nd = 0;
    uint8_t mode = 1, b = 0;
    if (!L || !coop_rd_ptr(L + 0x20) || !coop_rd(L + 0x30, &mode, 1) || mode) return -1;
    uint64_t d = coop_rd_ptr(L + 0x28), d8 = d ? coop_rd_ptr(d + 8) : 0, root = d8 ? coop_rd_ptr(d8 + 0x20) : 0;
    int f = root ? tree_find(root, id ^ 7, &nd) : -1;
    if (f == 0) return PLUG_NONE;
    if (f != 1 || !coop_rd(nd + 0x38, &b, 1)) return -1;
    if (b != 7) return PLUG_NONE;
    uint64_t vp = coop_rd_ptr(nd + 0x28) & ~3ull;
    return vp && coop_rd(vp, &b, 1) ? b != 0 : -1;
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
static struct { uint64_t actor, hash; uint32_t gen; int8_t appear, checked, hide, found, st, req; } kr[KN];
static int nkr;
static uint64_t told[TOLD_N];   // placements found in another game (set here, or waiting to be)
static uint8_t told_done[TOLD_N];
static uint64_t told_set_ns[TOLD_N];   // (when this game wrote its IsChecked: the discovery event's wait counted from it)
static int ntold;
static uint64_t sent_h[TOLD_N];
static int nsent;
static int has(const uint64_t *v, int n, uint64_t h) { for (int i = 0; i < n; i++) if (v[i] == h) return 1; return 0; }

// ---- where this player is, what was found here, and what was found without this player ----
// (lk: the net thread judges "there" by the last sample, the co-op tick asks coop_korok_left and coop_korok_piece)
static PlatMutex lk = PLAT_MUTEX_INIT;
static struct { float p[3]; uint16_t map; uint8_t have; } me_at;              // this Link, each frame that runs (a menu or a load keeps the last)
static struct { uint64_t hash; float p[3]; uint16_t map; uint8_t carry, set; uint64_t ns; } fh[TOLD_N];   // found here in this session (set: by another's word)
static int nfh;
static struct { uint64_t hash; float p[3]; uint16_t map; uint8_t carry, from; } left[LEFT_N];             // found by another, this player not there
static int left_next;
static struct { float p[3]; uint64_t hash; uint8_t found; int8_t a, c, h, f, st, req; } kr_at[KN];                          // the hidden Koroks loaded here (the last scan's)
static int nkr_at;
static float far3(const float *a, const float *b) { return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])); }
static void found_here(uint64_t h, const float p[3], uint16_t map, int carry, int set) {   // (and it is this player's now: no longer left)
    plat_mutex_lock(&lk);
    int k = 0;
    while (k < nfh && fh[k].hash != h) k++;
    if (k == nfh && nfh < TOLD_N) fh[nfh].hash = h, memcpy(fh[nfh].p, p, 12), fh[nfh].map = map, fh[nfh].carry = (uint8_t)carry, fh[nfh].set = (uint8_t)set, fh[nfh++].ns = plat_now_ns();
    for (int i = 0; i < LEFT_N; i++) if (left[i].hash == h) left[i].hash = 0, atomic_fetch_add(&n_left_back, 1);
    plat_mutex_unlock(&lk);
}
static void left_add(uint64_t h, const float p[3], uint16_t map, int carry, int from) {
    plat_mutex_lock(&lk);
    int known = 0;
    for (int i = 0; i < nfh && !known; i++) known = fh[i].hash == h;
    for (int i = 0; i < LEFT_N && !known; i++) known = left[i].hash == h;
    if (!known) left[left_next].hash = h, memcpy(left[left_next].p, p, 12), left[left_next].map = map, left[left_next].carry = (uint8_t)carry, left[left_next].from = (uint8_t)from, left_next = (left_next + 1) % LEFT_N;
    plat_mutex_unlock(&lk);
}
// What a puzzle is made of, by name [read: the Banc AiGroups' references of the 84 HiddenKorok and KorokCarry logics]: all
// that name a Korok; and three kinds that also stand elsewhere, a Korok's within PART_M of one.
static int piece_name(const char *nm) {   // 1 a Korok's always, 2 a Korok's near one
    if (strstr(nm, "Korok")) return 1;
    return !strncmp(nm, "Obj_LiftRock", 12) || !strncmp(nm, "FldObj_PushRock_A_M", 19) || !strncmp(nm, "AsbObj_HyliaWoodRuinShelter", 27) ? 2 : 0;
}
// Which of the three kinds that also stand elsewhere (piece_name 2) is a Korok's [read: 293 of the surface's 847 are in a Korok's
// AiGroup and lie within PART_M of it; of the other 554, 4 do]. A placement's record P stays in its map unit's page while the unit is
// loaded, made or not, 0x100 after the one before it (coop_enemy_placed.c): so the records before and after the thing's own are
// looked through for a hidden Korok's (its name at [P+0x18]+0x14, its place at P+0x40) within PART_M. None of it, in a page that has
// Koroks: no Korok's. A page in which none was found says nothing (-1): the thing is kept for a Korok's, as before. Once a thing,
// one a look at most (a unit's page is some thousands of records).
#define ROCK_N 256
#define PAGE_N 24000
static struct { uint64_t actor, hash; uint32_t gen; int8_t piece; uint8_t seen; float p[3]; } rock[ROCK_N];   // (lk) piece: 1, 0, -1 not known, -2 not looked at yet
static struct { uint64_t hash; int8_t piece; } rock_was[ROCK_N];
static int rock_was_n;
static uint32_t n_rock_free, n_rock_piece, n_rock_unknown;
static int place_at(uint64_t r, char nm[16], float p[3]) {
    uint64_t info = coop_rd_ptr(r + 0x18);
    if (info < 0x10000 || !coop_rd(info + 0x14, nm, 16) || !coop_rd(r + 0x40, p, 12)) return 0;
    return nm[0] >= 'A' && nm[0] <= 'Z' && isfinite(p[0]) && fabsf(p[0]) < 20000.0f && isfinite(p[2]) && fabsf(p[2]) < 20000.0f;
}
static int rock_piece(uint64_t a, const float at[3], int *walked, int *koroks) {
    uint64_t P = coop_rd_ptr(a + 0x370);
    char nm[16];
    float p[3];
    *walked = *koroks = 0;
    if (!P || !place_at(P, nm, p)) return -1;
    for (int d = -1; d <= 1; d += 2)
        for (int k = 1, miss = 0; k < PAGE_N && miss < 4; k++) {
            if (!place_at(P + (uint64_t)(int64_t)(d * k * 0x100), nm, p)) { miss++; continue; }
            miss = 0, ++*walked;
            if (memcmp(nm, "Npc_HiddenKorok", 15)) continue;
            ++*koroks;
            if (far3(p, at) <= PART_M) return 1;
        }
    return *koroks ? 0 : -1;
}
static void rock_seen(uint64_t a, uint32_t gen, const char *nm) {   // (scan_one)
    float p[3];
    int f = -1;
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12) || !isfinite(p[0])) return;
    plat_mutex_lock(&lk);
    for (int i = 0; i < ROCK_N && f < 0; i++) if (rock[i].actor == a && rock[i].gen == gen) f = i;
    for (int i = 0; i < ROCK_N && f < 0; i++) if (!rock[i].actor) f = i, rock[i].actor = a, rock[i].gen = gen, rock[i].hash = en_hash_of(a), rock[i].piece = -2;
    if (f >= 0) rock[f].seen = 2, memcpy(rock[f].p, p, 12);
    plat_mutex_unlock(&lk);
    (void)nm;
}
static void rocks_tick(void) {   // (each look, after the scan)
    int due = -1;
    plat_mutex_lock(&lk);
    for (int i = 0; i < ROCK_N; i++) {
        if (!rock[i].actor) continue;
        if (!rock[i].seen) { rock[i].actor = 0; continue; }
        rock[i].seen--;
        if (rock[i].piece != -2) continue;
        if (!rock[i].hash) rock[i].piece = -1;
        for (int k = 0; k < ROCK_N && rock[i].piece == -2; k++) if (rock_was[k].hash == rock[i].hash) rock[i].piece = rock_was[k].piece;
        if (rock[i].piece == -2 && due < 0) due = i;
    }
    plat_mutex_unlock(&lk);
    if (due < 0) return;
    int walked, koroks, v = rock_piece(rock[due].actor, rock[due].p, &walked, &koroks);   // (the table is this thread's to write)
    char nm[48];
    plat_mutex_lock(&lk);
    rock[due].piece = (int8_t)v;
    rock_was[rock_was_n % ROCK_N].hash = rock[due].hash, rock_was[rock_was_n++ % ROCK_N].piece = (int8_t)v;
    plat_mutex_unlock(&lk);
    uint32_t n = ++*(v == 1 ? &n_rock_piece : v ? &n_rock_unknown : &n_rock_free);
    if (n <= 20 || n % 100 == 0)
        rt_log("coop: korok: %s %016llx is %s (%d records of its unit looked through, %d of them Koroks; %u a Korok's, %u not, %u not known so far)", coop_actor_name(rock[due].actor, nm, sizeof nm),
               (unsigned long long)rock[due].hash, v == 1 ? "a Korok's" : v ? "not known to be one's" : "no Korok's", walked, koroks, n_rock_piece, n_rock_free, n_rock_unknown);
}
static int rock_free(uint64_t a, const float p[3]) {   // (lk held) 1: no Korok's. By its actor, else the one nearest that place, within 5 m
    int b = -1;
    float bd = 5.0f;
    for (int i = 0; i < ROCK_N; i++) {
        if (!rock[i].actor) continue;
        if (a && rock[i].actor == a) return rock[i].piece == 0;
        float d = far3(rock[i].p, p);
        if (!a && d < bd) bd = d, b = i;
    }
    return b >= 0 && rock[b].piece == 0;
}
// 1: a thing at that place is part of a Korok's puzzle: never in the session's log of what was destroyed (coop_players.c)
int coop_korok_piece(const char *nm, const float p[3]) {
    int k = piece_name(nm), near = k == 1;
    if (k != 2) return near;
    plat_mutex_lock(&lk);
    for (int i = 0; i < nkr_at && !near; i++) near = !kr_at[i].found && far3(kr_at[i].p, p) <= PART_M;
    for (int i = 0; i < LEFT_N && !near; i++) near = left[i].hash && !left[i].carry && left[i].map == me_at.map && far3(left[i].p, p) <= PART_M;
    plat_mutex_unlock(&lk);
    return near;
}
// 1: what another game says of this thing (moved, broken, glued, offered) is not taken here: it is part of a Korok's puzzle
// this player is not at (TAKE_M), or of one found without this player and not found here yet. kind 0 a placed thing, 1 one made in
// play (only food at the spot of one found without this player, its offering). Any thread.
int coop_korok_left_of(uint64_t actor, const char *nm, const float p[3], int made) {   // (actor: this game's own of it, 0 not at hand)
    int k = piece_name(nm), no = 0;
    if (made && strncmp(nm, "Item_", 5) && k != 1) return 0;
    plat_mutex_lock(&lk);
    uint16_t map = me_at.map;
    for (int i = 0; i < LEFT_N && !no; i++) {
        if (!left[i].hash || left[i].map != map) continue;
        float d = far3(left[i].p, p);
        no = left[i].carry ? d <= PART_M && !strncmp(nm, "KorokCarry", 10) : (d <= SPOT_M && strncmp(nm, "Obj_Tree", 8)) || (d <= PART_M && k && !made);
    }
    if (!no && k && !made && me_at.have && !(k == 2 && rock_free(actor, p))) no = !(far3(me_at.p, p) <= (k == 1 ? TAKE_M : TAKE_ROCK_M));
    if (no) atomic_fetch_add_explicit(&n_left_moves, 1, memory_order_relaxed);
    plat_mutex_unlock(&lk);
    return no;
}
int coop_korok_left(const char *nm, const float p[3], int made) { return coop_korok_left_of(0, nm, p, made); }
static int korok_event_plays(void) {
    int coop_story_event_name(char *name, int n);   // coop_story.c
    char ev[64];
    coop_story_event_name(ev, sizeof ev);
    return !strncmp(ev, KOROK_EVENT, sizeof KOROK_EVENT - 1);
}
// The audit's record (coop_players.c audit_write; korok_check.py): the hidden Koroks loaded here, those found here this
// session (set: by another's word), and those found without this player.
void coop_korok_audit(FILE *f) {
    plat_mutex_lock(&lk);
    fprintf(f, ",\"koroks\":{\"map\":%d,\"load\":%d,\"ev\":%u,\"play\":%d,\"found\":[", me_at.map, coop_sess_loading() != 0, atomic_load(&n_ev_seen), korok_event_plays());
    for (int i = 0; i < nfh; i++) fprintf(f, "%s{\"h\":\"%016llx\",\"set\":%d,\"carry\":%d,\"p\":[%.1f,%.1f,%.1f]}", i ? "," : "", (unsigned long long)fh[i].hash, fh[i].set, fh[i].carry, fh[i].p[0], fh[i].p[1], fh[i].p[2]);
    fputs("],\"here\":[", f);
    for (int i = 0; i < nkr_at; i++) fprintf(f, "%s{\"h\":\"%016llx\",\"a\":%d,\"c\":%d,\"hide\":%d,\"f\":%d,\"st\":%d,\"req\":%d}", i ? "," : "", (unsigned long long)kr_at[i].hash, kr_at[i].a, kr_at[i].c, kr_at[i].h, kr_at[i].f, kr_at[i].st, kr_at[i].req);
    fputs("],\"left\":[", f);
    for (int i = 0, n = 0; i < LEFT_N; i++) if (left[i].hash) fprintf(f, "%s{\"h\":\"%016llx\",\"of\":%d}", n++ ? "," : "", (unsigned long long)left[i].hash, left[i].from);
    fputs("]}", f);
    plat_mutex_unlock(&lk);
}

#define KC 32                  // carry pairs' passengers noted here at once (carry_phase, below)
#define CARRY_WAIT_NS 15000000000ull
static struct { uint64_t actor, hash; int8_t prog, clear; float pos[3]; } kc[KC];
static int nkc;
static struct { uint64_t actor, hash; } kd[KC];   // this game's own friends (KorokCarry_Destination), hash their passenger's placement
static int nkd;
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
    if (!strcmp(nm, "KorokCarry_Destination")) {
        int32_t dst = 0;
        if (nkd < KC && coop_rd(a + COOP_ACTOR_STATE, &dst, 4) && dst >= 1 && dst <= 6 && en_hash_of(a)) kd[nkd].actor = a, kd[nkd++].hash = 0;
        return;
    }
    if (piece_name(nm) == 2) {
        int32_t rst = 0;
        uint32_t rg = 0;
        if (coop_rd(a + COOP_ACTOR_STATE, &rst, 4) && rst >= 1 && rst <= 6 && coop_rd(a + 0x10, &rg, 4)) rock_seen(a, rg, nm);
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
    nkr = 0, nkc = 0, nkd = 0;
    coop_actors_recent_st(1, scan_one, NULL);
}

// ---- the carry pairs (docs/coop/puzzles-and-shrines.md "Carry pairs") ----
// A pair is a passenger Korok (KorokCarryPassenger_Pair, placed) that a player brings to its friend (KorokCarry_Destination).
// [read 2026-11-30: the packs' AI, the flows KorokCarryPassenger_Pair and KorokCarry_Destination, KorokCarry_EventStarter.event.root]
// - A talk clears it, no touch: the player talks to either of the two (events KorokCarryPassenger_Pair_D_T and
//   KorokCarry_Destination_D_T, one name for every talk with them) while the one talked to reads IsInClearDist. The passenger's own AI
//   keeps that in both (main+0x2352790), once the player has talked with it: set within 10 m of the point 4 m in front of the friend, taken back past 13 m, the friend's
//   by the messages 0x52790007 and 8 (main+0x2351440).
// - The flow then sends 0x52790001 to the pair's KorokCarryProgressKeeper, which writes the save and sets its logic's output IsClear
//   (main+0x2351914, main+0x23519c0), and to the passenger, if it is there; nothing waits for it. Then it gives the seed. The actors
//   are found by the links of the placement record of the one talked to (main+0x253f4b0: the record's +0xf0).
// - Another game's passenger shown here has no placement and no calc after its first ticks (coop_players.c copy_place), so it never
//   tells this game's friend that it stands there. A player who waits at the friend, their own passenger unloaded, could talk to it
//   and get nothing.
// So a clear heard from another game whose player this one was with sets IsInClearDist on this game's own friend of that pair (by the
// friend's link to the passenger's placement, so no other friend's), until the pair is clear here: they talk to it and get theirs, by
// the game's own event. Where their own passenger is loaded and they have talked with it (IsAlreadyGetGoalPos), the mirror brings it
// (by its key) and its AI does that by itself. A clear here is the keeper's IsClear turning 1, or the passenger's blackboard IsClear, 3 s or more after the pair
// was first seen (a loaded save's clear is none).
#define KEEPER_IS_CLEAR "IsClear"
#define CARRY_LOAD_NS 3000000000ull
static struct { uint64_t hash, heard_ns; uint8_t done, said; uint32_t sets; } ctold[64];
static int nctold;
static _Atomic uint32_t n_carry_start, n_carry_clear, n_carry_sent, n_carry_heard, n_carry_both, n_carry_not, n_carry_set;
static int bb_bool(uint64_t a, const char *key) {   // an actor's blackboard bool by name: 1, 0, -1 none or not readable
    uint64_t bb = actor_bb(a);
    int ix = checked_index(bb, en_bb_hash(key));
    uint64_t vals = ix >= 0 ? coop_rd_ptr(bb + BB_BOOLS + 8) : 0;
    uint8_t b = 0;
    if (!vals || !coop_rd(vals + (uint64_t)ix, &b, 1)) return -1;
    return b != 0;
}
// The placement record linked to P, by its actor's name (main+0x253f4b0): P+0xf0 an index in the table [[[main+0x395dfe8]]+0x240],
// entries of 0x20 at +0x28, +0x20 their count: the next's index, at +8 whose list it is, at +0x10 the linked record.
static uint64_t link_to(uint64_t P, const char *name) {
    uint64_t V = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x395dfe8)), T = V ? coop_rd_ptr(V + 0x240) : 0, arr = T ? coop_rd_ptr(T + 0x28) : 0, whose = 0;
    uint32_t i = 0x7fffffff, count = 0;
    if (!P || !arr || !coop_rd(P + 0xf0, &i, 4) || !coop_rd(T + 0x20, &count, 4)) return 0;
    for (int n = 0; n < 32 && i < count; n++) {
        struct { uint32_t next, pad; uint64_t whose, rec, pad2; } e;
        char nm[48] = "";
        if (!coop_rd(arr + 0x20ull * i, &e, sizeof e) || (n && e.whose != whose)) return 0;
        whose = e.whose;
        uint64_t info = e.rec ? coop_rd_ptr(e.rec + 0x18) : 0;
        for (int k = 0; info && k < (int)sizeof nm - 1 && coop_rd(info + 0x14 + (uint64_t)k, &nm[k], 1) && nm[k]; k++) nm[k + 1] = 0;
        if (info && !strcmp(nm, name)) return e.rec;
        i = e.next;
    }
    return 0;
}
static int keeper_clear(uint64_t P) {   // the pair's keeper's IsClear, from the record of either of the two: 1, 0, -1 no keeper here
    uint64_t K = link_to(P, "KorokCarryProgressKeeper"), a = K ? coop_rd_ptr(K + 0x20) & ~3ull : 0;
    int32_t st = 0;
    if (a < 0x10000 || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 1 || st > 6) return -1;
    int v = plug_out(a, en_bb_hash(KEEPER_IS_CLEAR));
    return v < 0 ? -1 : v;
}
static void carry_phase(Cpu *c, uint64_t now_ns) {
    static struct { uint64_t hash, since; int8_t prog, clear; } prev[KC * 2], now[KC * 2];
    static int nprev;
    char nm[48];
    int nn = 0;
    for (int i = 0; i < nkc + nkd; i++) {
        int friend = i >= nkc;
        uint64_t a = friend ? kd[i - nkc].actor : kc[i].actor, P = coop_rd_ptr(a + 0x370), h = friend ? 0 : kc[i].hash;
        uint64_t L = friend ? link_to(P, "KorokCarryPassenger_Pair") : 0;
        float pos[3] = {0};
        if (L) coop_rd(L + 0x88, &h, 8);
        if (friend) kd[i - nkc].hash = h;
        int have = 0;
        for (int k = 0; k < nn && !have; k++) have = now[k].hash == h;
        if (!h || have) continue;   // (the passenger's own row first)
        int pr = friend ? -1 : bb_bool(a, "IsInProgress"), cl = keeper_clear(P);
        if (!friend && cl != 1 && bb_bool(a, "IsClear") >= cl) cl = bb_bool(a, "IsClear");
        coop_rd(a + COOP_ACTOR_POS, pos, 12);
        if (!friend) kc[i].prog = (int8_t)pr, kc[i].clear = (int8_t)cl, memcpy(kc[i].pos, pos, 12);
        int wp = -2, wc = -2;
        uint64_t since = now_ns;
        for (int k = 0; k < nprev; k++) if (prev[k].hash == h) wp = prev[k].prog, wc = prev[k].clear, since = prev[k].since;
        now[nn].hash = h, now[nn].since = since, now[nn].prog = (int8_t)pr, now[nn++].clear = (int8_t)cl;
        if (pr == 1 && wp == 0) {
            uint32_t n = atomic_fetch_add(&n_carry_start, 1) + 1;
            rt_log("coop: korok: carry: %s %016llx is carried here, at %.1f %.1f %.1f (%u so far)", coop_actor_name(a, nm, sizeof nm), (unsigned long long)h, pos[0], pos[1], pos[2], n);
        }
        if (cl == 1 && wc == 0 && now_ns - since >= CARRY_LOAD_NS) {
            uint16_t coop_map_here(void);   // coop_notices.c
            int ti = -1;
            for (int k = 0; k < nctold; k++) if (ctold[k].hash == h) ti = k;
            found_here(h, pos, coop_map_here(), 1, ti >= 0);
            uint32_t n = atomic_fetch_add(&n_carry_clear, 1) + 1;
            rt_log("coop: korok: carry: %s %016llx cleared here at %.1f %.1f %.1f%s (%u so far)", coop_actor_name(a, nm, sizeof nm), (unsigned long long)h, pos[0], pos[1], pos[2],
                   ti >= 0 ? ", after another game's clear of it" : "", n);
            if (ti >= 0 && !ctold[ti].done) atomic_fetch_add(&n_carry_both, 1);
            if (ti < 0) {   // (this game's own clear: told, once; a clear that followed another's is not told back)
                MKorok m = {.hash = h, .player = (uint8_t)coop_net_id(), .kind = KIND_CARRY, .map = coop_map_here()};
                memcpy(m.pos, pos, 12);
                void en_send_all(int type, const void *d, int len);   // coop_enemy.c
                en_send_all(ENM_KOROK, &m, (int)sizeof m);
                atomic_fetch_add(&n_carry_sent, 1);
                if (nctold < 64) memset(&ctold[nctold], 0, sizeof ctold[0]), ctold[nctold].hash = h, ctold[nctold++].done = 1;   // (its own: never waited on)
            }
        }
        for (int k = 0; k < nctold; k++) if (ctold[k].hash == h && cl == 1) ctold[k].done = 1;
    }
    for (int k = 0; k < nctold; k++) {   // (another game's clear, this player there: this game's own friend lets this player clear it)
        if (ctold[k].done || !ctold[k].heard_ns) continue;
        for (int i = 0; i < nkd; i++) {
            uint64_t bb = actor_bb(kd[i].actor);
            int ix = checked_index(bb, en_bb_hash("IsInClearDist"));
            if (kd[i].hash != ctold[k].hash || ix < 0 || bb_bool(kd[i].actor, "IsInClearDist") != 0) continue;
            static _Alignas(16) uint8_t one;
            one = 1;
            coop_guest_call(c, MOD_MAIN_BASE + BB_SET_BOOL, bb, (uint64_t)ix, (uint64_t)(uintptr_t)&one, 0);
            uint32_t n = atomic_fetch_add(&n_carry_set, 1) + 1;
            if (!ctold[k].sets++) rt_log("coop: korok: carry: %016llx cleared in another game: this game's friend of it (%016llx) has its passenger here (IsInClearDist now %d; %u set): a talk clears it here too",
                                         (unsigned long long)ctold[k].hash, (unsigned long long)en_hash_of(kd[i].actor), bb_bool(kd[i].actor, "IsInClearDist"), n);
        }
        if (ctold[k].said || now_ns - ctold[k].heard_ns < CARRY_WAIT_NS) continue;
        ctold[k].said = 1;
        int here = 0, fr = 0;
        for (int i = 0; i < nkc; i++) here |= kc[i].hash == ctold[k].hash;
        for (int i = 0; i < nkd; i++) fr |= kd[i].hash == ctold[k].hash;
        uint32_t n = atomic_fetch_add(&n_carry_not, 1) + 1;
        rt_log("coop: korok: carry: %016llx cleared in another game, not here within %.0f s (its passenger %s, its friend %s; set %u times; %u such): it waits for this player's talk",
               (unsigned long long)ctold[k].hash, CARRY_WAIT_NS / 1e9, here ? "is here" : "is not loaded here", fr ? "is here" : "is not here", ctold[k].sets, n);
    }
    memcpy(prev, now, sizeof prev[0] * (size_t)nn), nprev = nn;
}

// ---- heard: another game's Korok found ----
static _Atomic uint32_t in_w, in_r;
static struct { MKorok k; uint8_t there; } in_q[256];   // (a burst names each Korok found before in a message of its own)
int coop_korok_msg(const CoopCtrMsg *m) {   // (en_fx_msg, the net thread)
    if (m->type != ENM_KOROK) return 0;
    if (m->len != (int)sizeof(MKorok)) return 1;
    MKorok k;
    memcpy(&k, m->d, sizeof k);
    {   // (from another player here, and the player it names: a message of this game's own, or naming another, is dropped)
        int me = coop_net_id();
        if (m->from_id < 1 || m->from_id > COOP_MAX_PLAYERS || m->from_id == me || k.player != m->from_id || !k.hash || k.kind > KIND_BEFORE_CARRY ||
            !isfinite(k.pos[0]) || !isfinite(k.pos[1]) || !isfinite(k.pos[2])) { atomic_fetch_add(&n_refused, 1); return 1; }
    }
    // (judged as it is heard, by where this player was in the last frame that ran: in a menu they are still there; in a load
    // they were nowhere, whatever place they load into)
    int there = 0;
    if (k.kind <= KIND_CARRY && !coop_sess_loading()) {
        plat_mutex_lock(&lk);
        there = me_at.have && me_at.map == k.map && far3(me_at.p, k.pos) <= THERE_M;
        plat_mutex_unlock(&lk);
    }
    uint32_t w = atomic_load(&in_w);
    if (w - atomic_load(&in_r) >= 256) { atomic_fetch_add(&n_dropped, 1); return 1; }
    in_q[w % 256].k = k, in_q[w % 256].there = (uint8_t)there;
    atomic_store(&in_w, w + 1);
    return 1;
}

// To a player who joins, comes back or loads again (coop_enemy.c burst): every Korok found here in this session, as not
// theirs, so that what this game then shows of its solved puzzle is not done in theirs.
void coop_korok_burst(int id) {
    void en_send(int id, int type, const void *d, int len);   // coop_enemy.c
    static MKorok out[TOLD_N];
    int n = 0;
    plat_mutex_lock(&lk);
    for (int i = 0; i < nfh; i++) {
        out[n].hash = fh[i].hash, out[n].player = (uint8_t)coop_net_id(), out[n].kind = fh[i].carry ? KIND_BEFORE_CARRY : KIND_BEFORE, out[n].map = fh[i].map;
        memcpy(out[n++].pos, fh[i].p, 12);
    }
    plat_mutex_unlock(&lk);
    for (int i = 0; i < n; i++) en_send(id, ENM_KOROK, &out[i], (int)sizeof out[i]);
    if (!n) return;
    atomic_fetch_add(&n_before_sent, (uint32_t)n);
    rt_log("coop: korok: %d found here before player %d came: named to them, not theirs", n, id);
}

// One look at a Korok whose event this game wants: 1 once it is asked for (or plays), or the Korok has appeared. IsChecked is
// set at each look while the brain says hidden and nothing is asked for; ASK_S after the first set, the event is asked for by
// name, once. (Found true: its own puzzle is solved here, so the brain asks by itself and nothing is written.)
typedef struct { uint64_t hash, set_ns; uint8_t asked; } Want;
static Want want[TOLD_N];   // (told[]'s)
static int want_look(Cpu *c, Want *w, int i, uint64_t now_ns) {
    uint64_t a = kr[i].actor, t = coop_rd_ptr(a + 0x228), E = t ? coop_rd_ptr(t + EVMEMBER) : 0;
    if (kr[i].req == 1 && !w->set_ns) w->set_ns = now_ns | 1;   // (its own brain has asked already)
    if (kr[i].appear == 1 || kr[i].req == 1) return 1;
    if (kr[i].st != 4 || kr[i].hide != 1 || kr[i].appear != 0 || korok_event_plays()) return 0;
    if (kr[i].found != 1) {
        uint64_t bb = actor_bb(a);
        int ix = checked_index(bb, en_bb_hash("IsChecked"));
        static uint8_t one = 1;
        if (ix < 0) return 0;
        coop_guest_call(c, MOD_MAIN_BASE + BB_SET_BOOL, bb, (uint64_t)ix, (uint64_t)(uintptr_t)&one, 0);
    }
    if (!w->set_ns) w->set_ns = now_ns | 1;
    if (!w->asked && E && (int64_t)(now_ns - w->set_ns) > ASK_S * 1000000000ll) {
        static const char name[] = KOROK_EVENT;
        static const char *str = name;   // (a sead::SafeString: its pointer)
        uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + REQ_BY_NAME, E, (uint64_t)(uintptr_t)&str, 0, 0);
        w->asked = 1;
        uint32_t n = atomic_fetch_add(&n_by_name, 1) + 1;
        rt_log("coop: korok: %016llx's event not asked for by its brain in %d s: asked for by name, answer %llu (%u such)", (unsigned long long)w->hash, ASK_S, (unsigned long long)(r & 1), n);
    }
    return 0;
}
// Test (TOTK_COOP_TEST_KOROK=<s>[,<s>...]; tools/coop/korok_test.ps1): at each of those world seconds the nearest hidden
// Korok within 60 m of this Link that its brain says is hidden is made to come out by its own event (want_look), as if this
// player had looked at it: for a run whose script did not solve it. Logged.
static void korok_test(Cpu *c, uint64_t now_ns) {
    static const char *v;
    static int read, next;
    static Want w;
    if (!read) read = 1, v = cfg_get("TOTK_COOP_TEST_KOROK");
    if (!v || !*v) return;
    float at[3];
    plat_mutex_lock(&lk);
    memcpy(at, me_at.p, 12);
    plat_mutex_unlock(&lk);
    const char *q = v;
    for (int i = 0; i < next && q; i++) q = strchr(q, ','), q = q ? q + 1 : NULL;
    if (q && frame_step_world_us() >= (int64_t)(atof(q) * 1e6)) {
        next++;
        int b = -1;
        float bd = 60.0f, p[3];
        for (int i = 0; i < nkr; i++)
            if (kr[i].hide == 1 && kr[i].req != 1 && coop_rd(kr[i].actor + COOP_ACTOR_POS, p, 12) && far3(p, at) < bd) bd = far3(p, at), b = i;
        memset(&w, 0, sizeof w);
        if (b < 0) rt_log("coop: test: korok: none hidden within 60 m of this Link at %.1f %.1f %.1f (%d loaded): solved by the script, or found in this save", at[0], at[1], at[2], nkr);
        else w.hash = kr[b].hash, rt_log("coop: test: korok: %016llx, %.1f m off, is still hidden: its event asked for here", (unsigned long long)w.hash, bd);
    }
    for (int i = 0; i < nkr && w.hash; i++) if (kr[i].hash == w.hash && want_look(c, &w, i, now_ns)) w.hash = 0;
}

// What stands here of a carry pair, once a world second while the test runs (a game that only waits sets it with a second that
// never comes): every KorokCarry actor within 60 m of this Link, its own or another game's shown here, where, in what state, and
// its blackboard's two bools; so a pair that is not cleared here says which of its parts was not there, or was not told.
static struct { float at[3]; int n; } cl_look;
static void carry_look_fn(uint64_t a, const char *nm, uint32_t key, int st, void *arg) {
    (void)key, (void)arg;
    float p[3];
    int own = 0;
    uint32_t id = 0;
    int coop_obj_ident(uint64_t a, int *owner, uint32_t *id);   // coop_players.c
    int keeper = !strcmp(nm, "KorokCarryProgressKeeper");
    if (strncmp(nm, "KorokCarry", 10) || cl_look.n >= 24 || !coop_rd(a + COOP_ACTOR_POS, p, 12) || (!keeper && far3(p, cl_look.at) > 60.0f)) return;
    if (keeper) {
        cl_look.n++;
        rt_log("coop: test: carry: look %.1f s: %s %016llx at %.1f %.1f %.1f: its IsClear %d", frame_step_world_us() / 1e6, nm, (unsigned long long)en_hash_of(a), p[0], p[1], p[2], plug_out(a, en_bb_hash(KEEPER_IS_CLEAR)));
        return;
    }
    cl_look.n++;
    int known = coop_obj_ident(a, &own, &id), copy = known && own != coop_net_id();   // (the mirror's, still warming up or on the move too)
    rt_log("coop: test: carry: look %.1f s: %s %016llx%s state %d at %.2f %.2f %.2f, %.1f m from this Link, object %d/%08x, IsInProgress %d, IsClear %d, IsInClearDist %d, its pair's keeper %d", frame_step_world_us() / 1e6, nm,
           (unsigned long long)en_hash_of(a), copy ? " ANOTHER GAME'S, shown here," : "", st, p[0], p[1], p[2], far3(p, cl_look.at), known ? own : 0, id, bb_bool(a, "IsInProgress"), bb_bool(a, "IsClear"), bb_bool(a, "IsInClearDist"), keeper_clear(coop_rd_ptr(a + 0x370)));
}
static void carry_look(void) {
    static int64_t next;
    int64_t now = frame_step_world_us();
    if (now < next) return;
    next = now + 1000000;
    plat_mutex_lock(&lk);
    memcpy(cl_look.at, me_at.p, 12);
    plat_mutex_unlock(&lk);
    void coop_actors_recent_st(int lo, void (*fn)(uint64_t, const char *, uint32_t, int, void *), void *arg);   // coop_world.c
    cl_look.n = 0;
    coop_actors_recent_st(1, carry_look_fn, NULL);
    if (!cl_look.n) rt_log("coop: test: carry: look %.1f s: nothing of a carry pair within 60 m of this Link", now / 1e6);
}

// Test (TOTK_COOP_TEST_CARRY=<s>; tools/coop/carry_test.ps1): for 45 s from that world second on, this game's own friend of a carry
// pair nearest to this Link reads IsInClearDist, as if its passenger had been brought to it: a talk with it then clears the pair.
static void carry_test(Cpu *c) {
    static double s = -1;
    static int state;   // 0 waits, 1 holds it, 2 done
    static uint64_t a, hash;
    if (s < 0) {
        const char *v = cfg_get("TOTK_COOP_TEST_CARRY");
        s = v ? strtod(v, NULL) : 0;
    }
    if (s <= 0) return;
    carry_look();
    double now = frame_step_world_us() / 1e6;
    if (state == 2 || now < s) return;
    if (!state) {
        float best = 60.0f, at[3], p[3];
        plat_mutex_lock(&lk);
        memcpy(at, me_at.p, 12);
        plat_mutex_unlock(&lk);
        for (int i = 0; i < nkd; i++) if (coop_rd(kd[i].actor + COOP_ACTOR_POS, p, 12) && far3(p, at) < best) best = far3(p, at), a = kd[i].actor, hash = en_hash_of(a);
        rt_log("coop: test: carry: the friend %016llx, %.1f m from this Link, reads IsInClearDist from now on (%d loaded, its pair's keeper reads clear %d)", (unsigned long long)hash,
               a ? best : -1.0f, nkd, a ? keeper_clear(coop_rd_ptr(a + 0x370)) : -1);
        state = a ? 1 : 2;
    }
    if (state == 1) {
        int here = 0;
        for (int i = 0; i < nkd; i++) here |= kd[i].actor == a && en_hash_of(a) == hash;
        uint64_t bb = here ? actor_bb(a) : 0;
        int ix = bb ? checked_index(bb, en_bb_hash("IsInClearDist")) : -1;
        if (now > s + 45 || !here) { state = 2; return; }
        static _Alignas(16) uint8_t one;
        one = 1;
        if (ix >= 0 && bb_bool(a, "IsInClearDist") == 0) coop_guest_call(c, MOD_MAIN_BASE + BB_SET_BOOL, bb, (uint64_t)ix, (uint64_t)(uintptr_t)&one, 0);
    }
}

// Phase 0, every 15 frames (coop_enemy_copy.c en_copy_phase0)
void en_korok_phase0(Cpu *c) {
    static uint32_t tick;
    {   // (where this player is: kept through a menu or a load)
        uint16_t coop_map_here(void);   // coop_notices.c
        uint64_t me = coop_player_actor();
        float p[3];
        if (me && !coop_sess_loading() && coop_rd(me + COOP_ACTOR_POS, p, 12) && isfinite(p[0]) && isfinite(p[1]) && isfinite(p[2])) {
            uint16_t map = coop_map_here();
            plat_mutex_lock(&lk);
            memcpy(me_at.p, p, 12), me_at.map = map, me_at.have = 1;
            plat_mutex_unlock(&lk);
        }
    }
    for (uint32_t r = atomic_load(&in_r), w = atomic_load(&in_w); r != w; r++) {   // (the heard ones first)
        MKorok k = in_q[r % 256].k;
        int there = in_q[r % 256].there, carry = k.kind == KIND_CARRY || k.kind == KIND_BEFORE_CARRY;
        atomic_store(&in_r, r + 1);
        if (k.kind >= KIND_BEFORE) {   // (found before this player came: not theirs)
            atomic_fetch_add(&n_before_heard, 1);
            if (!has(told, ntold, k.hash)) left_add(k.hash, k.pos, k.map, carry, k.player);
            continue;
        }
        if (carry) atomic_fetch_add(&n_carry_heard, 1);
        else atomic_fetch_add(&n_told, 1);
        if (!there && !has(told, ntold, k.hash)) {
            uint32_t n = atomic_fetch_add(&n_not_there, 1) + 1;
            if (n <= 40 || n % 50 == 0)
                rt_log("coop: korok: %016llx %s by player %d at %.1f %.1f %.1f, this player not there (%.0f m off): not found here, nor later (%u so far)", (unsigned long long)k.hash,
                       carry ? "brought to its friend" : "found", k.player, k.pos[0], k.pos[1], k.pos[2], me_at.have && me_at.map == k.map ? far3(me_at.p, k.pos) : -1.0f, n);
            left_add(k.hash, k.pos, k.map, carry, k.player);
            continue;
        }
        if (carry) {   // (a carry pair cleared in another game with this player there: waited on in carry_phase)
            int seen = 0;
            for (int j = 0; j < nctold && !seen; j++) seen = ctold[j].hash == k.hash;
            if (!seen && nctold < 64) memset(&ctold[nctold], 0, sizeof ctold[0]), ctold[nctold].hash = k.hash, ctold[nctold++].heard_ns = plat_now_ns() | 1;
            continue;
        }
        if (!has(told, ntold, k.hash)) {
            if (ntold < TOLD_N) told[ntold] = k.hash, told_done[ntold] = 0, ntold++;
            else atomic_fetch_add(&n_full, 1);
        }
    }
    static int nprev;
    {   // (another save: what was found, told and waited for was another time's. It is found again, told again, and nobody gets an event
        // for a find of the time before. What others found without this player stays theirs. Another session: what its players told
        // goes; those of the new one name theirs, coop_korok_burst)
        uint32_t coop_net_session(void);   // coop_net.c
        static uint32_t saves, sess;
        int save = saves != coop_sess_saves_loaded(), other = sess != coop_net_session();
        if ((save && saves) || (other && sess)) {
            int ns = nsent, nt = ntold, nf = nfh, nl = 0;
            ntold = nctold = nprev = 0;
            memset(want, 0, sizeof want), memset(told_done, 0, sizeof told_done), memset(told_set_ns, 0, sizeof told_set_ns);
            plat_mutex_lock(&lk);
            if (save) nsent = nfh = 0;
            for (int i = 0; i < LEFT_N && other; i++) nl += left[i].hash != 0, left[i].hash = 0;
            plat_mutex_unlock(&lk);
            rt_log("coop: korok: %s: %d heard, %d told and %d found here before, %d found without this player, forgotten", save ? "another save" : "another session", nt, save ? ns : 0, save ? nf : 0, nl);
        }
        saves = coop_sess_saves_loaded(), sess = coop_net_session();
    }
    carry_test(c);
    if (++tick % 15) return;
    static uint64_t prev_h[KN];
    static int8_t prev_a[KN], prev_c[KN];
    static int8_t prev_f[KN];
    static uint64_t prev_z[KN];   // (since when its brain has said hidden, in every look; 0: not)
    uint64_t now_ns = plat_now_ns(), zs[KN];
    scan();
    rocks_tick();
    carry_phase(c, now_ns);
    uint16_t coop_map_here(void);   // coop_notices.c
    static uint32_t id_found, id_appear;
    if (!id_appear) id_found = en_bb_hash("Found"), id_appear = en_bb_hash("Appear");
    static int said_plugs;
    char nm[48];
    for (int i = 0; i < nkr; i++) {
        uint64_t a = kr[i].actor, h = kr[i].hash;
        int ap = plug_out(a, id_appear), hd = plug_out(a, en_bb_hash("Hide")), fo = plug_bool(a, id_found), ck = is_checked(a);
        int32_t st = -1, rq = -1;
        uint64_t tc = coop_rd_ptr(a + 0x228), E = tc ? coop_rd_ptr(tc + EVMEMBER) : 0;
        coop_rd(a + COOP_ACTOR_STATE, &st, 4);
        if (E) coop_rd(E + 0x24, &rq, 4);
        kr[i].appear = (int8_t)ap, kr[i].checked = (int8_t)ck, kr[i].hide = (int8_t)hd, kr[i].found = (int8_t)fo, kr[i].st = (int8_t)st, kr[i].req = (int8_t)rq;
        if (hd < 0 || ap < 0) atomic_fetch_add(&n_unread, 1);
        if (!said_plugs && ap >= 0) {
            said_plugs = 1;
            rt_log("coop: korok: plugs: Found reads %d, Run %d, EmmitEffect %d; the outputs Appear %d, Hide %d; IsChecked %d; state %d, its event's request %d, on %s %016llx (-1: not readable, -3: no such plug)",
                   fo, plug_bool(a, en_bb_hash("Run")), plug_bool(a, en_bb_hash("EmmitEffect")), ap, hd, ck, st, rq, coop_actor_name(a, nm, sizeof nm), (unsigned long long)h);
        }
        int was = -2, wasc = -2, wasf = -2;
        uint64_t wasz = 0;
        for (int k = 0; k < nprev; k++) if (prev_h[k] == h) was = prev_a[k], wasc = prev_c[k], wasf = prev_f[k], wasz = prev_z[k];
        if (ap == 1) {   // (found in this save, whenever: not one of those left to this player)
            plat_mutex_lock(&lk);
            for (int k = 0; k < LEFT_N; k++) if (left[k].hash == h) left[k].hash = 0, atomic_fetch_add(&n_left_back, 1);
            plat_mutex_unlock(&lk);
        }
        zs[i] = hd == 1 && ap == 0 && ck != 1 && fo != 1 ? (wasz ? wasz : now_ns) : 0;   // (since when its brain has said hidden, in every look, its puzzle not solved)
        int ti = -1;
        for (int k = 0; k < ntold; k++) if (told[k] == h) ti = k;
        // (found here: its Appear, its Found or its IsChecked turned true since the last look, while its brain said hidden. A
        // Korok this file set from another game's word is in told[], so its own turn is never sent back)
        int by_ck = ck == 1 && wasc == 0, by_fo = fo == 1 && wasf == 0 && ap == 0, by_ap = ap == 1 && was == 0;
        // (and only one its brain said was hidden for SETTLE_NS before: one found long ago streams in with Appear 0 and takes it
        // from the save's IsAppearKorok when its brain first runs, which is no find; the lead's review of f019f0d2a)
        if ((by_ck || by_fo || by_ap) && ti < 0 && !has(sent_h, nsent, h) && (!wasz || now_ns - wasz < SETTLE_NS)) {
            uint32_t n = atomic_fetch_add(&n_early, 1) + 1;
            if (n <= 20 || n % 100 == 0)
                rt_log("coop: korok: %s %016llx turned found %.1f s after it loaded: taken as its saved state, not told (%u so far)",
                       coop_actor_name(a, nm, sizeof nm), (unsigned long long)h, wasz ? (double)(now_ns - wasz) / 1e9 : 0.0, n);
            by_ck = by_fo = by_ap = 0;
        }
        if ((by_ck || by_fo || by_ap) && ti < 0 && !has(sent_h, nsent, h) && nsent >= TOLD_N) atomic_fetch_add(&n_full, 1);
        if ((by_ck || by_fo || by_ap) && ti < 0 && !has(sent_h, nsent, h) && nsent < TOLD_N) {
            MKorok m = {.hash = h, .player = (uint8_t)coop_net_id(), .map = coop_map_here()};
            coop_rd(a + COOP_ACTOR_POS, m.pos, 12);
            found_here(h, m.pos, m.map, 0, 0);
            void en_send_all(int type, const void *d, int len);   // coop_enemy.c
            en_send_all(ENM_KOROK, &m, (int)sizeof m);
            sent_h[nsent++] = h;
            uint32_t n = atomic_fetch_add(&n_sent, 1) + 1;
            if (by_ck) atomic_fetch_add(&n_by_checked, 1);
            if (by_ap) atomic_fetch_add(&n_by_appear, 1);
            if (by_fo) atomic_fetch_add(&n_by_found, 1);
            rt_log("coop: korok: %s %016llx found here (%s): told to the others (%u so far)", coop_actor_name(a, nm, sizeof nm),
                   (unsigned long long)h, by_fo ? "its puzzle solved" : by_ck ? "looked at" : "appeared", n);
        }
        if (ti >= 0 && !told_done[ti]) {   // (found in another game, this player there: its own event here)
            float kp[3] = {0};
            coop_rd(a + COOP_ACTOR_POS, kp, 12);
            if (ap == 1) {
                told_done[ti] = 1;
                if (!want[ti].set_ns && !(was == 0 && wasz)) { atomic_fetch_add(&n_already, 1); continue; }   // (it had appeared here before: found in this save)
                found_here(h, kp, coop_map_here(), 0, 1);
                rt_log("coop: korok: %s %016llx came out here by its own event, %.1f s after it was asked for", coop_actor_name(a, nm, sizeof nm), (unsigned long long)h, want[ti].set_ns ? (double)(now_ns - want[ti].set_ns) / 1e9 : 0.0);
                continue;
            }
            if (ck == PLUG_NONE) { atomic_fetch_add(&n_no_checked, 1); continue; }   // (no IsChecked to set: nothing this file can do; counted every scan)
            if (!want[ti].set_ns && (!zs[i] || now_ns - zs[i] < SETTLE_NS) && fo != 1) { atomic_fetch_add(&n_settle_wait, 1); continue; }   // (asleep, or its brain has not said hidden for SETTLE_NS yet)
            int first = !want[ti].set_ns;
            want[ti].hash = h;
            want_look(c, &want[ti], i, now_ns);
            if (first && want[ti].set_ns) {
                told_set_ns[ti] = now_ns;
                uint32_t n = atomic_fetch_add(&n_set, 1) + 1;
                rt_log("coop: korok: %s %016llx found in another game: %s here (%u so far)", coop_actor_name(a, nm, sizeof nm), (unsigned long long)h,
                       fo == 1 ? "its puzzle is solved too, so its own event comes" : "its IsChecked set, so its own event comes", n);
            }
        }
    }
    korok_test(c, now_ns);
    // The discovery event's wait in this game, from its IsChecked written to the event playing [read: the game brings
    // a player into an event itself when it can: Player.action.root's InterruptWaitForEventStart, and the pre-event
    // pose by what the player does, Player.scheduler.reactionpreevent (Wait, Ride, Swim, Crouch, Manipulate ...); so no
    // gate here, the wait only counted]. One wait at a time: the oldest set and not yet seen.
    {
        int playing = korok_event_plays();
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
    plat_mutex_lock(&lk);
    nkr_at = 0;
    for (int i = 0; i < nkr && i < KN; i++)
        if (coop_rd(kr[i].actor + COOP_ACTOR_POS, kr_at[nkr_at].p, 12)) kr_at[nkr_at].hash = kr[i].hash, kr_at[nkr_at].a = kr[i].appear, kr_at[nkr_at].c = kr[i].checked, kr_at[nkr_at].h = kr[i].hide, kr_at[nkr_at].f = kr[i].found, kr_at[nkr_at].st = kr[i].st, kr_at[nkr_at].req = kr[i].req, kr_at[nkr_at++].found = kr[i].appear == 1;
    plat_mutex_unlock(&lk);
    nprev = 0;
    for (int i = 0; i < nkr && i < KN; i++) prev_h[nprev] = kr[i].hash, prev_c[nprev] = kr[i].checked, prev_f[nprev] = kr[i].found, prev_z[nprev] = zs[i], prev_a[nprev++] = kr[i].appear;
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
    if ((atomic_load(&n_sent) || atomic_load(&n_told) || atomic_load(&n_before_heard) || atomic_load(&n_before_sent) || atomic_load(&n_left_moves)) && now - said_ns > 30000000000ull) {
        said_ns = now;
        rt_log("coop: korok: %u found here and told (%u looked at, %u appeared, %u by their puzzle); %u heard from another game, %u of them with this player not there, %u set here, %u appeared here already, %u not loaded here yet; %u dropped (queue full); %u turned found within 2 s of loading (not told); %u past the 2048 kept; %u messages refused (sender); discovery events played %u (wait %.1f s on average, %.1f s at most), not within 120 s %u; found before a player came: %u named to them, %u heard here; found here after being left %u, words on a puzzle's things not taken %u; scans a heard Korok waited to settle %u; looks its outputs were not readable %u, looks with no IsChecked %u; events asked for by name %u",
               atomic_load(&n_sent), atomic_load(&n_by_checked), atomic_load(&n_by_appear), atomic_load(&n_by_found), atomic_load(&n_told), atomic_load(&n_not_there), atomic_load(&n_set), atomic_load(&n_already), wait, atomic_load(&n_dropped), atomic_load(&n_early), atomic_load(&n_full), atomic_load(&n_refused), atomic_load(&n_ev_seen),
               atomic_load(&n_ev_seen) ? atomic_load(&ev_wait_sum_ms) / 1000.0 / atomic_load(&n_ev_seen) : 0.0, atomic_load(&ev_wait_max_ms) / 1000.0, atomic_load(&n_ev_never),
               atomic_load(&n_before_sent), atomic_load(&n_before_heard), atomic_load(&n_left_back), atomic_load(&n_left_moves), atomic_load(&n_settle_wait), atomic_load(&n_unread), atomic_load(&n_no_checked), atomic_load(&n_by_name));
    }
}
