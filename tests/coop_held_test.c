// A host test of runtime/coop_enemy_shot.c's "A copy's held projectiles in step" (tests/coop_units_check.py), its functions
// taken out by name, the game's Shooter a table in this test's memory: the owner states what it holds and, after a
// second, its kept prepare again; the copy lets that prepare be made only where its record is not held and nothing of its
// owner's is still due; and a record held on the copy alone is put to sleep after the grace, on its owner's word only.
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint64_t x[31], sp, pc; } Cpu;
typedef struct { uint64_t a; uint32_t b, c; } Enid;
typedef struct { _Atomic int16_t en; _Atomic int state; } EnCell;
#define EM_COPY 5
#define COOP_ACTOR_STATE 0x24
#define COOP_STATE_LIVE(st) ((st) >= 2 && (st) <= 6)
#define COOP_STATE_ASLEEP(st) ((st) == 3 || (st) == 6)
typedef struct { int used, life, cell; uint64_t owner, actor; uint32_t gen, epoch; Enid id; char name[8]; } En;
typedef struct { uint64_t from; } CoopCtrMsg;
typedef struct { uint8_t kind, sub, via, fruit, tgt, want; Enid id; uint32_t key; int32_t idx; uint16_t seq, len; int64_t ns; uint8_t z[64]; } MShot;
typedef struct { Enid id; uint32_t fn, a1, a2; uint8_t via, pad; uint16_t seq; int64_t ns; } MShs;
typedef struct { _Atomic int state; _Atomic uint8_t ended; uint32_t epoch; int64_t ns; uint8_t restate, via, sub; uint64_t actor; Enid id; int from; uint32_t key; int32_t idx; uint16_t seq; } Shot;
#define EN_N 2
#define EN_MAP_N 4
#define EN_LIVE 1
#define SHOT_N 4
#define SHSQ 16
#define SEC 1000000000ull
#define MOD_MAIN_BASE 0ull
#define HS_FN 0x1bfb2bc
enum { ENM_SHS = 1, ENM_PROJ };
typedef int PlatMutex;
#define PLAT_MUTEX_INIT 0
static void plat_mutex_lock(PlatMutex *m) { (void)m; }
static En en_tab[EN_N];
static int take_over_at_unlock;
static void plat_mutex_unlock(PlatMutex *m) { (void)m; if (take_over_at_unlock) en_tab[0].owner = 4; }
static EnCell cellv = { .state = EM_COPY };
static _Atomic uint32_t hs_rev;
static Shot shots[SHOT_N];
static struct { _Atomic int cell; } shsq[SHSQ];
static uint16_t own_seq[EN_MAP_N], tk;
static int known, tl_replay, slept, runs = 1, n_shs, n_proj;
static int64_t peer_T[9];
static uint64_t me, now_ns = SEC;
static uint32_t frame = 1000, arrow;
static MShs last_shs;
static MShot last_proj;
static _Atomic uint32_t n_hs_sent, n_hs_taken, n_hs_refused, n_hs_full, n_hs_restated, n_hs_noblock, n_hs_kept, n_hs_rs_had, n_hs_rs_busy, n_hs_rs_other, n_hs_slept;
// the Shooter: its table's one slot (0x38 bytes), two records of 0xf8
static _Alignas(16) uint8_t actor_m[2][64], shooter[64], slot[0x38], recs[2][0xf8];
#define ADDR(p) ((uint64_t)(uintptr_t)(p))
static int coop_rd(uint64_t a, void *o, size_t n) { if (!a) return 0; memcpy(o, (void *)(uintptr_t)a, n); return 1; }
static uint64_t coop_rd_ptr(uint64_t a) { uint64_t v = 0; if (a == 0x1000 + 0x448) return ADDR(shooter); coop_rd(a, &v, 8); return v; }
static uint64_t coop_actor_comps(uint64_t a) { (void)a; return 0x1000; }
static int coop_actor_is(uint64_t a, uint32_t g) { uint32_t v; memcpy(&v, (void *)(uintptr_t)(a + 0x10), 4); return v == g; }
static uint8_t tgt_who(uint64_t a) { (void)a; return 2; }
static uint64_t rec_target(uint64_t r) { return r; }
static uint32_t arrow_key(uint64_t a) { (void)a; return arrow; }
static uint64_t coop_ctr_me(void) { return me; }
static uint32_t coop_sess_frame_no(void) { return frame; }
static uint64_t coop_sess_frame_ns(void) { return now_ns; }
static uint64_t en_now(void) { return now_ns; }
static int64_t coop_runs_for_ms(void) { return runs ? 5 : -5; }
static int coop_debug(void) { return 0; }
static int coop_net_valid_id(int i) { return i > 0 && i < 9; }
static int en_peer_id(uint64_t inc) { return (int)inc; }
static int enid_eq(Enid a, Enid b) { return a.a == b.a && a.b == b.b; }
static int en_cell(const EnCell *m) { (void)m; return 0; }
static void en_send_all(int t, const void *d, int n) { if (t == ENM_SHS) memcpy(&last_shs, d, (size_t)n), n_shs++; else memcpy(&last_proj, d, (size_t)n), n_proj++; }
static int cseq_get(int ei, Enid id, uint64_t o, uint16_t *t) { (void)ei, (void)id, (void)o; if (known) *t = tk; return known; }
static uint64_t rec_at(uint64_t s, uint32_t key, int32_t i) { (void)s; return key == 7 && i >= 0 && i < 2 ? ADDR(recs[i]) : 0; }
static uint64_t part;
static uint8_t part_m[64];
static uint64_t rec_proj(uint64_t r) { (void)r; return part; }
static uint64_t coop_enemy_rel_key(uint64_t p) { return p; }
static const char *coop_actor_name(uint64_t a, char *b, size_t n) { (void)a; snprintf(b, n, "x"); return b; }
static uint64_t coop_guest_call(Cpu *c, uint64_t f, uint64_t s, uint64_t k, uint64_t i, uint64_t z) { (void)c, (void)s, (void)z; if (f == 0x1bfa698 && k == 7) recs[i][0xdf] = 0, slept++; return 0; }
#define rt_log(...) ((void)0)
#include SRC
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static void step(uint32_t f) { frame += f, now_ns += f * (SEC / 60); }
int main(void) {
    Cpu c = {0};
    uint64_t a = ADDR(slot), b = ADDR(recs);
    int32_t one = 1, two = 2;
    uint32_t key = 7, gen = 9;
    memcpy(shooter + 0x20, &a, 8), memcpy(shooter + 0x2c, &one, 4);
    memcpy(slot, &key, 4), memcpy(slot + 8, &two, 4), memcpy(slot + 0x10, &b, 8), slot[0x34] = 2;
    memcpy(actor_m[0] + 0x10, &gen, 4);
    uint64_t act = ADDR(actor_m[0]);
    en_tab[0] = (En){ .used = 1, .life = EN_LIVE, .cell = 0, .owner = 1, .actor = act, .gen = gen, .epoch = 1, .id = {77, 1, 0} };
    // The owner (game 1): a prepare made and kept before the enemy had an id, held since
    me = 1, own_seq[0] = 4, recs[0][0xdf] = 1;
    MShot k = { .kind = 1, .key = 7, .idx = 0, .fruit = 1, .len = 4 };
    hc_put(&k, (int)offsetof(MShot, z) + 4, act);
    hs_owner_scan();
    want(n_shs == 1 && last_shs.a1 == 7 && last_shs.a2 == 1 && last_shs.pad == 2 && last_shs.seq == 4, "the owner states the record it holds");
    want(n_proj == 0, "and not its prepare again at once");
    step(30), hs_owner_scan();
    want(n_shs == 1, "nothing more while nothing changed within the second");
    step(30), hs_owner_scan();
    want(n_shs == 2 && n_proj == 1 && last_proj.kind == 3 && last_proj.id.a == 77 && last_proj.seq == 4 && !last_proj.fruit, "a second on, again, with the prepare kept before the claim, under its id now");
    // The copy (game 2)
    CoopCtrMsg from1 = {1}, from3 = {3};
    me = 2;
    recs[0][0xdf] = 0;
    Shot *h = &shots[0];
    hs_take(&last_shs, &from1);
    *h = (Shot){ .state = 3, .restate = 1, .epoch = 1, .ns = last_proj.ns, .id = {77, 1, 0}, .from = 1, .key = 7, .idx = 0, .seq = 4 };
    want(restate_due(act, &cellv, h, 0) == 1, "a copy made late (no shot taken yet) makes the prepare");
    int32_t ps = 4;
    memcpy(part_m + 0x24, &ps, 4), part = ADDR(part_m);
    want(!restate_due(act, &cellv, h, 0), "not while the record's part lies awake");
    ps = 3, memcpy(part_m + 0x24, &ps, 4);
    want(restate_due(act, &cellv, h, 0) == 1, "where it sleeps, the prepare wakes it");
    h->ended = 1;
    want(!restate_due(act, &cellv, h, 0), "not after its owner's sleep of the record came");
    h->ended = 0, en_tab[0].epoch = 3;
    want(!restate_due(act, &cellv, h, 0), "not one of an earlier ownership");
    en_tab[0].epoch = 1, en_tab[0].gen = 10;
    want(!restate_due(act, &cellv, h, 0), "not on a statement about the cell's earlier actor");
    en_tab[0].gen = gen;
    MShs none = last_shs;
    none.a2 = 0, hs_take(&none, &from1);
    want(!restate_due(act, &cellv, h, 0), "not where its owner's newest statement holds it no more");
    hs_take(&last_shs, &from1);
    part = 0, recs[0][0xdf] = 1;
    want(!restate_due(act, &cellv, h, 0), "not where the record is held already");
    recs[0][0xdf] = 0, shots[1] = (Shot){ .state = 2, .id = {77, 1, 0}, .seq = 5 };
    want(!restate_due(act, &cellv, h, 0), "not while a shot of its owner's is still due");
    shots[1].state = 0, known = 1, tk = 5;
    want(!restate_due(act, &cellv, h, 0), "not once a later shot was taken");
    known = 0, h->from = 3;
    want(!restate_due(act, &cellv, h, 0), "not from a game that does not run the enemy");
    h->state = 0;
    // a record held on the copy alone
    memset(hs_in, 0, sizeof hs_in);
    recs[0][0xdf] = 1, recs[1][0xdf] = 1;
    hs_take(&last_shs, &from3), hs_precalc(&c, act, &cellv), step(40), hs_precalc(&c, act, &cellv);
    want(!slept && n_hs_refused == 1, "another game's statement is refused");
    hs_take(&last_shs, &from1), peer_T[1] = last_shs.ns - 1;
    hs_precalc(&c, act, &cellv), step(40), hs_precalc(&c, act, &cellv);
    want(!slept, "nothing before this game shows its owner at the statement's time");
    peer_T[1] = last_shs.ns, hs_take(&last_shs, &from1), hs_precalc(&c, act, &cellv);
    want(!slept, "nothing within the grace");
    runs = 0, step(40), hs_precalc(&c, act, &cellv);
    want(!slept, "nothing while the world stands");
    runs = 1, hs_take(&last_shs, &from1), hs_precalc(&c, act, &cellv), step(40), take_over_at_unlock = 1, hs_precalc(&c, act, &cellv);
    want(!slept, "nothing when the owner changes, its epoch the same, as it decides");
    take_over_at_unlock = 0, en_tab[0].owner = 1, runs = 0, hs_precalc(&c, act, &cellv);
    runs = 1, hs_take(&last_shs, &from1), hs_precalc(&c, act, &cellv);
    want(!slept, "nor the moment it runs again: the grace begins anew");
    step(40), hs_precalc(&c, act, &cellv);
    want(slept == 1 && recs[1][0xdf] == 0 && recs[0][0xdf] == 1, "after it the one its owner does not hold sleeps, the other stays");
    recs[1][0xdf] = 1, hs_take(&last_shs, &from1), hs_precalc(&c, act, &cellv), step(40), en_tab[0].epoch = 3, hs_precalc(&c, act, &cellv);
    hs_take(&last_shs, &from1), hs_precalc(&c, act, &cellv);
    want(slept == 1, "an earlier ownership's word and grace are gone with it");
    arrow = 7, hs_take(&last_shs, &from1), hs_precalc(&c, act, &cellv), step(40), hs_precalc(&c, act, &cellv);
    want(slept == 1, "an arrow is left to its equipment user");
    arrow = 0, last_shs.a2 = 8, hs_take(&last_shs, &from1);
    want(n_hs_refused == 2, "a mask past the records stated is refused");
    return bad;
}
