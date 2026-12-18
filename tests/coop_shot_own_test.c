// A host test of runtime/coop_enemy_shot.c's prepare at a hand-over and its rebuilt request block (tests/coop_units_check.py),
// the real functions taken out by name: a malformed block reaches no call, in a prepare or a shoot; the old owner's sleep ends
// a prepare that comes after it, by record, by name or all; and a sleep that comes while the slot is being made stops
// the call and leaves the slot to its maker. One thread: the sleep is sent from inside the maker's own look at the record.
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint64_t x[31], sp, pc; } Cpu;
typedef struct { uint64_t a; uint32_t b, c; } Enid;
typedef struct { _Atomic int state; } EnCell;
typedef struct { int used, cell, take_from; uint32_t epoch; uint64_t owner; Enid id; } En;
#define Q_SZ 0x1980
#define BONE_SZ 48
typedef struct {
    _Atomic int state; uint8_t kind, via, sub, own, restate, end_hold; char bone[BONE_SZ]; uint32_t key; int32_t idx; uint32_t index_arg, pkey; int32_t pidx;
    uint64_t actor, q_addr, taken_ns; Enid id; int64_t ns; int cell, from; uint16_t seq; _Atomic uint8_t ended; uint8_t q[Q_SZ];
    uint8_t flag, dragon, fruit, res_asked, want, lie_tries, seen_st, tgt, bare; int tries, eu_tries; uint32_t epoch; uint64_t stood_ns, seen_ns, due_ns, fa_pick; float va[3], vb[3], start[3];
} Shot;
typedef struct { int type, len; uint64_t from; uint8_t d[2048]; } CoopCtrMsg;
typedef struct { Enid id; int64_t ns; uint32_t key; int32_t idx; uint32_t index_arg; uint8_t kind, fruit, flag, via; uint64_t q_addr; float va[3], vb[3], start[3]; uint16_t len; uint8_t tgt, bare; uint16_t seq; uint8_t want, sub; uint32_t pkey; int32_t pidx; char bone[BONE_SZ]; uint8_t z[1020]; } MShot;
typedef struct { Enid id; uint32_t fn, a1, a2; uint8_t via, pad; uint16_t seq; int64_t ns; } MShs;
#define EN_N 2
#define EN_MAP_N 4
#define CNT_K 4
#define SHOT_N 8
#define SEC 1000000000ull
#define ENM_SHS 64
#define ENM_PROJ 80
#define EN_DRAGON_B 0x80000002u
#define EN_DRAGON_A(i) (0x4452414730000000ull | (uint64_t)(i))
#define FN_CHARGE 0x1b7b808
#define HS_FN 0x1bfb2bc
#define FN_PREPARE 0x1bf9af8
#define FN_SHOOT 0x1bfbc44
#define TABLE 0x3672380   // (a shoot request's vtable)
#define COOP_ACTOR_STATE 0x24
#define COOP_STATE_ASLEEP(st) ((st) == 3 || (st) == 6)
#define ADDR(p) ((uint64_t)(uintptr_t)(p))
static _Alignas(16) uint8_t img[0x3680000];   // (main's image: a text at +0x200)
#define MOD_MAIN_BASE ADDR(img)
#define MOD_MAIN_SIZE sizeof img
#define MOD_SUBSDK0_BASE 1ull
#define MOD_SUBSDK0_SIZE 0ull
#define MOD_SDK_BASE 1ull
#define MOD_SDK_SIZE 0ull
typedef int PlatMutex;
#define PLAT_MUTEX_INIT 0
static void (*at_lock)(void);   // (what another thread does while this one waits for a lock)
static void plat_mutex_lock(PlatMutex *m) { (void)m; if (at_lock) { void (*f)(void) = at_lock; at_lock = NULL; f(); } }
static void plat_mutex_unlock(PlatMutex *m) { (void)m; }
static En en_tab[EN_N];
static Shot shots[SHOT_N];
static struct { Enid id; uint32_t key[CNT_K]; uint8_t want[CNT_K]; } cnt_in[EN_MAP_N];
static _Atomic uint32_t n_hs_refused, n_hs_rs_taken, n_full_take, n_dr_miss, n_taken;
static _Atomic uint32_t hs_rev, n_cnt_foreign, n_cnt_taken, n_grow_more;
static _Atomic uint32_t n_own_prep, n_own_prep_not;
static __thread int tl_replay;
static uint64_t now_ns = 100 * SEC;
static uint32_t frame = 1000;
static _Alignas(16) uint8_t rec[0xf8], proj[64];
static int calls;
static void (*at_look)(void);
#define FOREIGN 0x362dfd578ull   // (an address of another game's memory: nothing is there here)
static int coop_rd(uint64_t a, void *o, size_t n) { if (a < 0x10000 || a >> 32 == 3) return 0; memcpy(o, (void *)(uintptr_t)a, n); return 1; }
static uint64_t coop_rd_ptr(uint64_t a) { return a == 0x1000 + 0x448 ? 0x2000 : 0; }
static uint64_t coop_actor_comps(uint64_t a) { (void)a; return 0x1000; }
static uint64_t via_actor(uint64_t a, uint8_t v) { (void)v; return a; }
static uint64_t rec_at(uint64_t s, uint32_t key, int32_t i) { (void)s, (void)key, (void)i; if (at_look) { void (*f)(void) = at_look; at_look = NULL; f(); } return ADDR(rec); }
static uint64_t rec_proj(uint64_t r) { (void)r; return ADDR(proj); }
static uint64_t coop_ctr_me(void) { return 2; }
static uint32_t coop_sess_frame_no(void) { return frame; }
static uint64_t en_now(void) { return now_ns; }
static int coop_debug(void) { return 0; }
static int en_peer_id(uint64_t inc) { return (int)inc; }
static int enid_eq(Enid a, Enid b) { return a.a == b.a && a.b == b.b; }
static En *en_find(Enid id) { return enid_eq(en_tab[0].id, id) ? &en_tab[0] : NULL; }
static int en_cell(const EnCell *m) { (void)m; return 0; }
static void cseq_taken(Enid id, uint64_t o, uint16_t seq) { (void)id, (void)o, (void)seq; }
static int coop_dragon_copy_peer(int i) { (void)i; return 0; }
static void charge_take(const MShs *q, const CoopCtrMsg *m) { (void)q, (void)m; }
static void hs_take(const MShs *q, const CoopCtrMsg *m) { (void)q, (void)m; }
static void en_reserve_prepared(uint64_t a) { (void)a; }
static void bf_add(uint64_t p, uint64_t s, int c, const char *b) { (void)p, (void)s, (void)c, (void)b; }
static void hc_keep(Shot *h, uint64_t a, int here) { (void)h, (void)a, (void)here; }
static uint64_t rt_call(Cpu *c, uint64_t fn, int n, ...) { (void)c, (void)n; if (fn == MOD_MAIN_BASE + FN_PREPARE) calls++; return 1; }
#define rt_log(...) ((void)0)
#include SRC
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
#define QA 0x300001000ull
static _Alignas(16) uint8_t q[Q_SZ];
static int co;
static void put64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }
static uint64_t get64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static int ready(Shot *h) {
#ifdef OLD
    return block_here(h, q, &co) < 0;
#else
    return !block_here(h, q, &co);
#endif
}
static void block(Shot *h, int kind) {   // (a whole block of one float and one text parameter, the text in it)
    int hdr = kind == 2 ? 8 : 0x18, c0 = hdr + 0x18;
    memset(h, 0, sizeof *h);
    h->kind = (uint8_t)kind, h->q_addr = QA, h->key = 7, h->idx = 1, h->seq = 5, h->from = 1, h->id = (Enid){77, 1, 0}, h->taken_ns = now_ns;
    strcpy(h->bone, "Weapon_R");
    put32(h->q + hdr, 0x20), put64(h->q + hdr + 8, QA + (uint64_t)c0), put32(h->q + hdr + 0x10, 2);
    put32(h->q + c0, 3), strcpy((char *)h->q + c0 + 0x14, "Range");
    put32(h->q + c0 + 0xc8, 1), strcpy((char *)h->q + c0 + 0xc8 + 0x14, "XLinkKey");
    put64(h->q + c0 + 0xc8 + 0x98, QA + (uint64_t)c0 + 2 * 0xc8 + 0x18), strcpy((char *)h->q + c0 + 2 * 0xc8 + 0x18, "Attack");
    if (kind == 2) put64(h->q, MOD_MAIN_BASE + TABLE), h->q[0x1939] = 8;
    else put64(h->q + 8, FOREIGN);
}
static void sleep_from(uint32_t fn, uint32_t a1, uint32_t a2, uint16_t seq, uint64_t from) {
    static CoopCtrMsg m;
    MShs s = { .id = {77, 1, 0}, .fn = fn, .a1 = a1, .a2 = a2, .seq = seq };
    m.type = ENM_SHS, m.len = (int)sizeof s, m.from = from, memcpy(m.d, &s, sizeof s);
    en_shs_msg(&m);
}
static EnCell cellv;
static Cpu cpu;
static int made(void) {   // (the prepare's wait over: whether its call was made)
    int was = calls;
    now_ns += SEC / 4, frame += 15;
    en_shot_owned_precalc(&cpu, 0x5000, &cellv);
    return calls - was;
}
static void own(void) { block(&shots[0], 1), shots[0].own = 1, shots[0].state = 3; }
static int st_after, took_it;
static void cancel_now(void) {
    sleep_from(0x1bfa698, 7, 1, 5, 1), st_after = shots[0].state;
    Shot *t = shot_take();
    took_it = t == &shots[0];
    if (t) t->state = 0;
}
static void shoot_msg(uint16_t seq) {
    static CoopCtrMsg m;
    MShot s = { .id = {77, 1, 0}, .kind = 2, .key = 7, .idx = 1, .seq = seq };
    m.type = ENM_PROJ, m.len = (int)offsetof(MShot, z), m.from = 1, memcpy(m.d, &s, offsetof(MShot, z));
    en_shot_msg(&m, 1);
}
static void sleep_late(void) { now_ns += 1000, sleep_from(0x1bfa698, 7, 1, 5, 1); }
int main(void) {
    static Shot h;
    strcpy((char *)img + 0x200, "Text");
    // the block
    block(&h, 1);
    want(ready(&h) && co == 0x30 && get64(q + 0x20) == ADDR(q) + 0x30, "a whole prepare is ready, its cells in this game's block");
    want(!strcmp((char *)(uintptr_t)get64(q + 8), "Weapon_R") && !strcmp((char *)(uintptr_t)get64(q + 0x30 + 0xc8 + 0x98), "Attack"), "with its bone and its text");
    block(&h, 1), put64(h.q + 0x30 + 0xc8 + 0x98, MOD_MAIN_BASE + 0x200);
    want(ready(&h), "a text in the game's image is let be");
    block(&h, 1), put64(h.q + 0x20, FOREIGN);
    want(!ready(&h), "a prepare whose parameters lie elsewhere is refused");
    block(&h, 1), put32(h.q + 0x28, 33);
    want(!ready(&h), "one of 33 parameters is refused");
    block(&h, 1), put32(h.q + 0x28, (uint32_t)-1);
    want(!ready(&h), "one of -1 parameters is refused");
    block(&h, 1), h.q_addr = 0, put64(h.q + 0x20, 0x30);
    want(!ready(&h), "one that stood at address 0 is refused");
    block(&h, 1), put64(h.q + 0x30 + 8, FOREIGN), put32(h.q + 0x30 + 0x10, 0x7fffffff), memset(h.q + 0x30 + 0x14, 'x', 0x80);
    want(ready(&h) && get64(q + 0x38) == ADDR(q) + 0x44 && *(uint32_t *)(q + 0x40) == 0x80 && !q[0x30 + 0x93], "a parameter's name pointer, capacity and end are this game's, whatever came");
    block(&h, 1), put32(h.q + 0x18, 0xffffffff);
    want(ready(&h) && *(uint32_t *)(q + 0x18) == 0x20, "and so is the capacity");
    block(&h, 1), put64(h.q + 8, 0);
    want(ready(&h) && get64(q + 8), "a prepare with no bone pointer is given one that reads");
    block(&h, 1), put64(h.q + 0x30 + 0xc8 + 0x98, FOREIGN);
    want(!ready(&h), "a text in the owner's memory is refused");
    block(&h, 1), put64(h.q + 0x30 + 0xc8 + 0x98, QA + Q_SZ - 8), memset(h.q + Q_SZ - 8, 'x', 8);
    want(!ready(&h), "a text that runs past the block is refused");
    block(&h, 2);
    want(ready(&h) && co == 0x20, "a whole shoot is ready");
    block(&h, 2), put64(h.q + 0x10, FOREIGN);
    want(!ready(&h), "a shoot whose parameters lie elsewhere is refused");
    h.q[0x1939] = 0;
    want(ready(&h) && !co && get64(q + 0x10) == ADDR(q) + 0x20 && !*(uint32_t *)(q + 0x18), "but made with none where its flags say it has none");
    block(&h, 2), put64(h.q, FOREIGN);
    want(!ready(&h), "a shoot whose table lies elsewhere is refused");
    put64(img + 0x100, MOD_MAIN_BASE + 0x40), put64(img + 0x130, MOD_MAIN_BASE + 0x44);
    block(&h, 2), put64(h.q, MOD_MAIN_BASE + 0x100);
    want(!ready(&h), "and one whose table is the game's but no shoot request's");
    // the hand-over: enemy 77 taken from game 1 by this game, 2
    en_tab[0] = (En){ .used = 1, .cell = 0, .owner = 2, .take_from = 1, .id = {77, 1, 0} };
    int32_t ps = 3;
    memcpy(proj + COOP_ACTOR_STATE, &ps, 4);
    own();
    want(made() == 1 && !shots[0].state, "the old owner's prepare is made and its slot freed");
    own(), put64(shots[0].q + 0x20, FOREIGN);
    want(!made() && !shots[0].state, "a malformed one is not, and its slot is freed");
    static const struct { uint32_t fn, a1, a2; const char *what; } k[] = {
        {0x1bfa698, 7, 1, "a sleep of its record before the prepare ends it"}, {0x1bfa4e0, 7, 0, "and one of its name"}, {0x1bfa87c, 0, 0, "and one of all"} };
    for (int i = 0; i < 3; i++) now_ns += 10 * SEC, sleep_from(k[i].fn, k[i].a1, k[i].a2, 5, 1), own(), want(!made() && !shots[0].state, k[i].what);
    now_ns += 10 * SEC, en_tab[0].owner = 1, sleep_from(0x1bfa698, 7, 1, 5, 1), en_tab[0].owner = 2, own();
    want(!made(), "one that came before this game took the enemy ends it too");
    now_ns += 10 * SEC, sleep_from(0x1bfa698, 7, 0, 5, 1), sleep_from(0x1bfa4e0, 8, 0, 5, 1), own();
    want(made() == 1, "a sleep of another record or name does not");
    now_ns += 10 * SEC, sleep_from(0x1bfa87c, 0, 0, 4, 1), own();
    want(made() == 1, "nor one made before the prepare");
    now_ns += 10 * SEC, sleep_from(0x1bfa87c, 0, 0, 5, 3), own();
    want(made() == 1, "nor one from a game that did not run it");
    now_ns += 10 * SEC, own(), sleep_from(0x1bfa87c, 0, 0, 6, 1);
    want(!made() && !shots[0].state, "a sleep after the prepare came, before it is made, ends it");
#ifndef OLD
    now_ns += 10 * SEC;
    for (uint32_t i = 0; i < OWN_END_N; i++) sleep_from(0x1bfa4e0, 100 + i, 0, 1, 1);
    own();
    want(made() == 1, "the sleeps kept, full, lose none");
    now_ns += 10 * SEC;
    for (uint32_t i = 0; i <= OWN_END_N; i++) sleep_from(0x1bfa4e0, 100 + i, 0, 1, 1);
    own();
    want(!made(), "with one lost no prepare is sure: not made");
    now_ns += 10 * SEC, own();
    want(made() == 1, "until it would have gone");
    now_ns += 10 * SEC, own(), at_lock = sleep_late;
    want(!made(), "a sleep taken while the maker waits for the lock ends it");
    Enid id = {77, 1, 0};
    now_ns += 10 * SEC, own(), own_end_put(id, 1, FN_SHOOT, 7, 1, 0, 6), now_ns += 2 * SEC;
    want(!made(), "its old owner's later shoot ends it, long after the shoot's own slot is freed");
    now_ns += 10 * SEC, own();
    for (int i = 1; i < SHOT_N; i++) shots[i].state = 2, shots[i].actor = 1;
    shoot_msg(6);
    for (int i = 1; i < SHOT_N; i++) shots[i].state = 0, shots[i].actor = 0;
    want(n_full_take == 1 && !made(), "and one that came with no slot free for it");
    now_ns += 10 * SEC, own(), sleep_from(0x1bfa698, 7, 1, 5, 1), now_ns += 5 * SEC;
    want(!made(), "a prepare older than what is kept of its end, after a stall, is not made");
    now_ns += 10 * SEC, own_end_put(id, 1, FN_SHOOT, 7, 1, 0, 4), own();
    want(made() == 1, "an earlier shoot of the record does not");
    // (last: the names are kept for good)
    for (int i = 0; i < 100; i++) block(&h, 1), snprintf(h.bone, sizeof h.bone, "Bad_%d", i), put64(h.q + 0x30 + 0xc8 + 0x98, FOREIGN), ready(&h);
    block(&h, 1), strcpy(h.bone, "Weapon_L");
    want(ready(&h) && !strcmp((char *)(uintptr_t)get64(q + 8), "Weapon_L"), "refused blocks take no room for their bones' names");
    for (int i = 0; i < 100; i++) block(&h, 1), snprintf(h.bone, sizeof h.bone, "Bone_%d", i), ready(&h);
    want(!ready(&h), "and with no room left a new name is refused, not emptied");
#endif
    now_ns += 10 * SEC, own(), at_look = cancel_now;
    want(!made(), "a sleep while the prepare is being made stops its call");
    want(st_after && !took_it, "its slot still its maker's then, and taken by no other");
    want(!shots[0].state, "and freed by it");
    return bad;
}
