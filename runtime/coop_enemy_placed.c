// Co-op: a placed enemy one game skips by its own world flags is shown there as the other game's copy
// (TOTK_COOP_EN_PLACED_COPY, on unless 0; docs/coop/enemy-sync.md).
//
// A map placement can wait on a world flag (its Presence: FlagName, IsNegation). Two games whose flags differ (two
// players at different story progress, or the Yiga disguise levels) place different enemies at one spot: in survey-
// builder's move tour (build/moves-b8-Lizalfos_PopUp in the step2-refusals worktree) only game A placed the Yiga
// Blademaster of the Gerudo Canyon road trap (C-6_Static RoadTrapAssassin1, three alternatives on DisguiseAssassinLv1,
// Lv4A and Lv4B), and game B had no copy of it: the spawn sync announces run-time actors only, and the enemy sync binds
// a copy only to an actor that appears.
//
// What the game does [read: Ghidra, 2026-11-25]. A placement record P (in its map unit's page; P+0x88 its hash, P+0x14
// bit 3 that it has one) stays in its page while its unit is loaded, made or not.
//   - The map-unit service main+0x65b710 asks main+0x66aa70(P, 0) on each pass, for every P with no actor (P+0x20 0),
//     whether to make it: the placement's time and weather conditions, then its Presence (P+0x14 bit 2; the flag's hash
//     at P+0xc; the getter [main+0x395f8b0] when P+0x14 bit 0, else [main+0x395fd20], called (manager [[main+0x395dff0]],
//     &value byte, hash), bit 0 of its answer "found"; P+0x14 bit 1 IsNegation): absent sets P+0x98 bit 1 and answers 0;
//     then the saved flag under the hash (P+0x98 bit 0, the placement gone for good). On 1, and with
//     (P+0x98 & 0x840401) == 0, the service makes the actor (main+0x5993d0), with the placement's hash.
//   - Every actor's delete check main+0x9550f0 re-judges its placement's Presence with main+0x639f90(P) (the same test;
//     absent sets P+0x98 bit 1) and, with bit 1 set, deletes the actor with reason 10. So an actor made against its flag
//     would be deleted on its next check: the copy is kept through that function too.
//   - The presence turning true takes P+0x98 bit 1 off and calls main+0x2b04908(P) when the other state bits
//     (0x800783) were only that bit, and main+0x2b049d4(P, &0) when it was set (present_now, below, makes the same).
// So for a placement whose hash is a live enemy another game runs and states (its entry here, owned by that game, of
// this life), and whose Presence is absent in this game:
//   - the service's ask is answered as the game would answer it with no Presence: the original is run on a copy of P
//     (0x100 bytes, the page's stride) whose P+0x14 bit 2 is cleared, so its conditions and its saved flag decide and P
//     itself is not written; on yes the game's own turn-to-present is made on P (present_now). Made, its actor carries the
//     hash, and the enemy sync binds it as that entry's copy (coop_enemy.c cell_resolve), as any copy;
//   - the delete check's re-judge (only that caller: main+0x9550f0's call, return address main+0x9559d0) is answered
//     present without running it: present_now on P. So it is not deleted for its flag;
// P itself is written only as the game writes it there (bit 1 of P+0x98 by an atomic and, the two calls), on the thread
// that runs the game's own call: the service's ask, or the actor's own delete check.
// [guess: that main+0x66aa70 reads its placement only through its argument, so a copy of it answers as P would; read
// over its decompile, no use of the address but field reads, local_a8 = param_1 read again at +0x98]
//   - it is never owned by this game (coop_enemy.c take: an enemy this game would not place is not its own); when the
//     entry ends (its owner lets it go or leaves, or another life starts) the hash leaves the set, and the game's own
//     next re-judge deletes it for its flag.
// A placement whose Presence is present here is the game's own as before. Not covered: a placement saved as gone here
// (P+0x98 bit 0: a defeated enemy at other progress), counted as refused; one skipped by its conditions alone, left as
// it is; placements of units this game has not loaded.
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_game.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

void rt_dispatch(Cpu *c);
#define FN_ASK 0x66aa70

int en_placed_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_PLACED_COPY"); on = !(e && *e == '0'); }
    return on;
}

// The hashes of the placed enemies other games run and state here. Phase 0 writes buffer (seq + 1) & 1 and then bumps
// seq; a reader reads buffer seq & 1 and reads again (counted) when seq moved by 2 or more meanwhile, which means the
// buffer it read may have been written under it.
#define WANT_N 1024
static uint64_t want[2][WANT_N];
static _Atomic uint32_t want_seq;
static _Atomic uint32_t n_want_retry, n_want_gave_up;
static int want_has(uint64_t h) {
    if (!h || h == ~0ull) return 0;
    for (int tries = 0; tries < 4; tries++) {
        uint32_t s0 = atomic_load_explicit(&want_seq, memory_order_acquire);
        const uint64_t *t = want[s0 & 1];
        int found = 0;
        for (uint32_t k = 0, i = (uint32_t)(h * 0x9e3779b97f4a7c15ull >> 54); k < WANT_N; k++, i = (i + 1) & (WANT_N - 1)) {
            uint64_t v = __atomic_load_n(&t[i], __ATOMIC_RELAXED);
            if (v == h) { found = 1; break; }
            if (!v) break;
        }
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&want_seq, memory_order_relaxed) == s0) return found;   // (any rebuild meanwhile: read again)
        atomic_fetch_add(&n_want_retry, 1);
    }
    atomic_fetch_add(&n_want_gave_up, 1);
    return 0;
}
// The hashes whose actor this game made against its own Presence (for the take guard and the counts).
#define FORCED_N 256
static _Atomic uint64_t forced[FORCED_N];
static int forced_at(uint64_t h) {
    for (int k = 0; k < FORCED_N; k++) if (atomic_load_explicit(&forced[k], memory_order_relaxed) == h) return k;
    return -1;
}
static int forced_add(uint64_t h) {   // 1 marked (or already), 0 the table is full
    if (forced_at(h) >= 0) return 1;
    for (int k = 0; k < FORCED_N; k++) { uint64_t z = 0; if (atomic_compare_exchange_strong(&forced[k], &z, h)) return 1; }
    return 0;
}
static void forced_drop(uint64_t h) { int k = forced_at(h); if (k >= 0) atomic_store(&forced[k], 0); }
// The marks of the last 5 s whose entry ended: until the game's own re-judge has deleted the actor, it is not taken
// either (its owner's leaving would have it taken here as "its owner left" in the frame between). Phase 0 only.
#define ENDED_N 32
static struct { uint64_t h, ns; } ended[ENDED_N];
// (coop_enemy.c take, phase 0) 1: this game would not place that enemy; it is shown here as another game's and never
// owned here
int en_placed_forced(uint64_t hash) {
    if (!en_placed_on() || !hash) return 0;
    if (forced_at(hash) >= 0) return 1;
    uint64_t now = coop_sess_frame_ns();
    for (int k = 0; k < ENDED_N; k++) if (ended[k].h == hash && now - ended[k].ns < 5000000000ull) return 1;
    return 0;
}

static _Atomic uint32_t n_made, n_refused, n_kept, n_back, n_unknown, n_guard, n_cond, n_masked, n_full;
// The game is called with coop_guest_call, which keeps every register (rt_call writes x0 to x(n-1) and puts back only
// x30 and pc: absent_here's getter call once left x0 the getter's answer and x1 its byte's address, the lead's review of
// daeb4ca19); the argument registers are kept besides, for the ask's run on the copy, which sets x0 itself.
typedef struct { uint64_t x[8]; } ArgRegs;
static void args_keep(const Cpu *c, ArgRegs *a) { memcpy(a->x, c->x, sizeof a->x); }
static int args_back(Cpu *c, const ArgRegs *a) { memcpy(c->x, a->x, sizeof a->x); return 0; }
void en_placed_guarded(void) { atomic_fetch_add(&n_guard, 1); }

static int map_hash(uint64_t P, uint64_t *h) {   // the placement's hash, when it came from the map (the game's own guard)
    uint32_t f = 0;
    return P > 0x10000 && coop_rd(P + 0x14, &f, 4) && (f & 8) && coop_rd(P + 0x88, h, 8) && *h && *h != ~0ull;
}
// 1: the placement's Presence says absent in this game; 0 present or none; -1 not known (its flag not found)
static int absent_here(Cpu *c, uint64_t P) {
    uint32_t f = 0, flag = 0;
    if (!coop_rd(P + 0x14, &f, 4) || !(f & 4) || !coop_rd(P + 0xc, &flag, 4) || !flag) return 0;
    uint64_t g = coop_rd_ptr(MOD_MAIN_BASE + (f & 1 ? 0x395f8b0 : 0x395fd20)), mp = coop_rd_ptr(MOD_MAIN_BASE + 0x395dff0), mgr = mp ? coop_rd_ptr(mp) : 0;
    if (!g || !mgr) return -1;
    static __thread _Alignas(16) uint8_t val[16];
    val[0] = 0;
    if (!(coop_guest_call(c, g, mgr, (uint64_t)(uintptr_t)val, (uint64_t)flag, 0) & 1)) return -1;
    int absent = val[0] == 0;
    if (f & 2) absent = !absent;
    return absent;
}
// The Presence's turn to true, as the game makes it (main+0x66aa70, main+0x639f90: bit 1 off, then its two calls).
static void present_now(Cpu *c, uint64_t P) {
    uint32_t old = __atomic_fetch_and((uint32_t *)(uintptr_t)(P + 0x98), ~2u, __ATOMIC_SEQ_CST);
    if ((old & 0x800783) == 2) coop_guest_call(c, MOD_MAIN_BASE + 0x2b04908, P, 0, 0, 0);
    if (old & 2) {
        static __thread _Alignas(16) int32_t zero[4];
        zero[0] = 0;
        coop_guest_call(c, MOD_MAIN_BASE + 0x2b049d4, P, (uint64_t)(uintptr_t)zero, 0, 0);
    }
}
static void say(Cpu *c, uint64_t P, uint64_t h, const char *what) {
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) >= 40) return;
    char nm[64] = "";
    uint64_t s = coop_rd_ptr(P + 0xf8);   // (the record's name string, when set)
    for (int k = 0; s && k < 63 && coop_rd(s + (uint64_t)k, &nm[k], 1) && nm[k]; k++) {}
    nm[63] = 0;
    (void)c;
    rt_log("coop: en: placed: %016llx %s: %s (made %u, refused %u, by conditions %u, create-mask set %u, marks full %u, kept %u, its own again %u, flag not found %u, takes refused %u, set reads again %u, given up %u)", (unsigned long long)h, nm[0] ? nm : "-", what,
           atomic_load(&n_made), atomic_load(&n_refused), atomic_load(&n_cond), atomic_load(&n_masked), atomic_load(&n_full), atomic_load(&n_kept), atomic_load(&n_back), atomic_load(&n_unknown), atomic_load(&n_guard),
           atomic_load(&n_want_retry), atomic_load(&n_want_gave_up));
}

// main+0x66aa70(P, w1): whether the map-unit service makes P. 1: answered here (x0 the answer).
// [read: Ghidra 2026-11-25, its decompile whole] It uses its argument's address only for field reads (local_a8 = P, read
// again at +0x98) and passes it on only to main+0x38e30 (the "switched off" notice: reads +0x88, +0xa8 and calls the
// object at +0x80, none of P's address), main+0x2b04908 and main+0x2b049d4 (the Presence's turn to true: under bit 2,
// which the copy has cleared, so not reached for it), and P+0x40, the place, to the field's virtual +0x290 (a read of
// three floats). main+0x38e30 hands nothing of its argument's address on: it calls main+0x3c7a34(listener, the hash, 0)
// and main+0x3c7ce8(listener entry, +0xa8 >> 48, 1) per listener, main+0x39638(table, &a stack copy of the hash, 0), and
// the +0x80 object's virtual +0x38 as (that object, 0) [read: its decompile whole], so no callee can keep the copy's
// address. So the copy answers as P would; on a copy found saved as gone, its "switched off" notice is made once
// more by the game's own ask on P right after, as the game makes it on every pass.
static int ask_on_p(Cpu *c, const ArgRegs *a) { return args_back(c, a); }   // (the game's own ask on P, its own arguments back)
int en_placed_ask_hook(Cpu *c) {
    static __thread int deep;
    static __thread _Alignas(16) uint8_t pc_[0x100];
    ArgRegs a;
    args_keep(c, &a);
    uint64_t P = a.x[0], h = 0;
    if (deep || !en_placed_on() || !map_hash(P, &h) || !want_has(h)) return 0;
    int ab = absent_here(c, P);
    if (ab < 0) { atomic_fetch_add(&n_unknown, 1); return ask_on_p(c, &a); }
    if (!ab) { forced_drop(h); return ask_on_p(c, &a); }   // (present here: the game's own placement as before)
    if (!coop_rd(P, pc_, sizeof pc_)) return ask_on_p(c, &a);
    uint32_t f14;
    memcpy(&f14, pc_ + 0x14, 4), f14 &= ~4u, memcpy(pc_ + 0x14, &f14, 4);   // (its Presence left out, on the copy)
    args_back(c, &a);
    c->x[0] = (uint64_t)(uintptr_t)pc_;
    deep = 1, c->pc = MOD_MAIN_BASE + FN_ASK;
    rt_dispatch(c);
    deep = 0;
    if (!(c->x[0] & 1)) {   // (no for the copy too: the game's own ask on P, which answers as it always did)
        uint32_t st = 0;
        memcpy(&st, pc_ + 0x98, 4);
        if (st & 1) { static _Atomic int once; atomic_fetch_add(&n_refused, 1); if (!atomic_exchange(&once, 1)) say(c, P, h, "absent here by its flag and saved as gone here: not placed"); }
        else atomic_fetch_add(&n_cond, 1);   // (its time or weather conditions: left as they are)
        return ask_on_p(c, &a);
    }
    int was = forced_at(h) >= 0;
    if (!forced_add(h)) {   // (no room to mark it, so nothing would keep it or keep it from being owned: not placed)
        static _Atomic int once;
        atomic_fetch_add(&n_full, 1);
        if (!atomic_exchange(&once, 1)) say(c, P, h, "the marks are full: left to the game's own ask");
        return ask_on_p(c, &a);
    }
    present_now(c, P);
    uint32_t st = 0;
    coop_rd(P + 0x98, &st, 4);
    if (st & 0x840401) {   // (another of the bits that stop the service's make: counted, the read's (b))
        static _Atomic int once;
        atomic_fetch_add(&n_masked, 1);
        if (!atomic_exchange(&once, 1)) say(c, P, h, "placed for the other game's enemy, but its record holds another bit that stops the make");
    }
    if (!was) atomic_fetch_add(&n_made, 1), say(c, P, h, "absent here by its flag, placed for the other game's enemy (its copy)");
    c->x[0] = 1;
    return 1;
}
// main+0x639f90(P): an actor's placement's Presence judged again; answered here only for its delete check's call
// (main+0x9550f0, which reads P+0x98 bit 1 just after it and deletes with reason 10 when set). [read: Ghidra 2026-11-25]
// main+0x9550f0 calls it as a statement, `if (*(int *)(P + 0xc) != 0) FUN_7100639f90(P);`, and reads only P+0x98 after
// it: its answer is not read. 1: answered here.
#define REJUDGE_RET 0x9559d0
int en_placed_rejudge_hook(Cpu *c) {
    ArgRegs a;
    args_keep(c, &a);
    uint64_t P = a.x[0], h = 0;
    if (!en_placed_on() || c->x[30] != MOD_MAIN_BASE + REJUDGE_RET || !map_hash(P, &h) || forced_at(h) < 0) return 0;
    if (!want_has(h)) return 0;   // (its entry ended: the game's own judge, which deletes it for its flag)
    int ab = absent_here(c, P);
    if (ab <= 0) {   // (present here now, or not known: the game's own)
        if (!ab) forced_drop(h), atomic_fetch_add(&n_back, 1), say(c, P, h, "its flag says present here now: the game's own placement");
        return args_back(c, &a);
    }
    present_now(c, P);
    c->x[0] = 0;
    uint32_t k = atomic_fetch_add(&n_kept, 1);
    if (!k || !((k + 1) % 6000)) say(c, P, h, "kept against its flag (the other game's enemy)");
    return 1;
}

// (phase 0, under en_lock) the set of placed enemies other games run and state here, of this life
void en_placed_phase0(void) {
    if (!en_placed_on()) return;
    uint64_t me = coop_ctr_me();
    uint32_t seq = atomic_load_explicit(&want_seq, memory_order_relaxed);
    uint64_t *t = want[(seq + 1) & 1];
    for (int k = 0; k < WANT_N; k++) __atomic_store_n(&t[k], 0, __ATOMIC_RELAXED);
    int n = 0;
    for (int i = 0; i < EN_N && n < WANT_N / 2; i++) {
        const En *e = &en_tab[i];
        if (!e->used || e->id.b == EN_RT || e->id.b != en_life_no() || e->life != EN_LIVE || !e->owner || e->owner == me || !e->have_decl) continue;
        int id = en_peer_id(e->owner);
        if (!id || coop_sess_peer(id) == COOP_SESS_GONE) continue;
        uint64_t h = e->id.a;
        for (uint32_t k = 0, j = (uint32_t)(h * 0x9e3779b97f4a7c15ull >> 54); k < WANT_N; k++, j = (j + 1) & (WANT_N - 1))
            if (!t[j]) { __atomic_store_n(&t[j], h, __ATOMIC_RELAXED), n++; break; } else if (t[j] == h) break;
    }
    atomic_store_explicit(&want_seq, seq + 1, memory_order_release);
    for (int k = 0; k < FORCED_N; k++) {   // (an entry ended: its forced mark goes, and the game's next re-judge deletes the actor)
        uint64_t h = atomic_load_explicit(&forced[k], memory_order_relaxed);
        if (!h || want_has(h)) continue;
        atomic_store(&forced[k], 0);
        int at = 0;
        for (int j = 1; j < ENDED_N; j++) if (ended[j].ns < ended[at].ns) at = j;
        ended[at].h = h, ended[at].ns = coop_sess_frame_ns();
    }
}
