// A host test of runtime/coop_korok.c with the game and the net stubbed (tests/coop_units_check.py builds and runs it; with
// an older coop_korok.c as SRC it fails). One hidden Korok, its logic and its blackboard made here; this game is player 1,
// its Link beside it. It checks that
//  1. its find is told to the others, once, also after a travel's load;
//  2. after a save was loaded in which it is hidden again, its next find is told again;
//  3. another player's find of it makes its event come here (IsChecked set), the Korok loaded or not at the time;
//  4. not after this game loaded a save meanwhile;
//  7. another game's clear of a carry pair lets this player clear it by a talk with this game's own friend, and no other's;
//  6. a rock that also stands elsewhere is a Korok's by the records of its map unit's page (W21);
//  5. what another player found without this player is forgotten with their session, and named anew is kept.
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifndef SRC
#define SRC "../runtime/coop_korok.c"
#endif
#include SRC

typedef struct { uint64_t left, right; uint8_t pad[8]; uint32_t id, p1; uint8_t p2[8]; uint64_t val; uint8_t p3[8]; uint8_t type; } Node;
static uint8_t act[0x400], comps[0x200], L_mem[0x200], d_mem[0x40], d8_mem[0x40], c0[0x40], bb[0x400], member[0x40], link_mem[0x400];
static struct { uint32_t hash; int32_t index; } tab[4];
static uint8_t vals[8];
static uint64_t v_appear, v_hide, v_found;
static Node nd[3];
static uint64_t t_ns = 1000000000ull;
static uint32_t session = 5, saves = 1;
static int loading, loaded = 1, tells, sets, loud;
#define P(x) ((uint64_t)(uintptr_t)(x))
static void put8(uint8_t *m, int off, uint64_t v) { memcpy(m + off, &v, 8); }
uint32_t coop_murmur3(const char *s) { uint32_t h = 5381; while (*s) h = h * 33 + (uint8_t)*s++; return h << 4; }
static uint32_t rock_id_now(void);
static uint64_t fr_addr(void);
uint64_t coop_actor_hash(uint64_t a) { return a == fr_addr() ? 0x9999ull : a == P(act) ? 0x1234567890abcdefull : 0x7000ull + rock_id_now(); }
uint64_t plat_now_ns(void) { return t_ns; }
void plat_mutex_lock(PlatMutex *m) { (void)m; }
void plat_mutex_unlock(PlatMutex *m) { (void)m; }
void rt_log(const char *fmt, ...) { va_list a; va_start(a, fmt); if (loud) vprintf(fmt, a), puts(""); va_end(a); }
const char *cfg_get(const char *k) { (void)k; return NULL; }
int64_t frame_step_world_us(void) { return (int64_t)(t_ns / 1000); }
static uint64_t link_mgr_at(void);
int coop_rd(uint64_t a, void *out, size_t n) { if (a == MOD_MAIN_BASE + 0x395dfe8) { uint64_t v = link_mgr_at(); memcpy(out, &v, n); return 1; } if (a < 0x10000 || (a >= MOD_MAIN_BASE && a < MOD_MAIN_BASE + 0x4000000)) return 0; memcpy(out, (void *)(uintptr_t)a, n); return 1; }
uint64_t coop_rd_ptr(uint64_t a) { uint64_t v = 0; coop_rd(a, &v, 8); return v; }
int coop_obj_ident(uint64_t a, int *o, uint32_t *i) { (void)a, (void)o, (void)i; return 0; }
const char *coop_actor_name(uint64_t a, char *b, size_t n) { (void)a; snprintf(b, n, "Npc_HiddenKorokGround"); return b; }
// (a carry pair's friend, its record with links to its passenger's and its keeper's records, and the keeper, loaded)
static int friend_on;
static uint8_t fr[0x400], fr_comps[0x400], fr_c0[0x40], fr_bb[0x400], fr_rec[0x100], pa_rec[0x100], ke_rec[0x100], ke[0x400], ke_comps[0x400], ke_L[0x200], ke_d[0x40], ke_d8[0x40], pa_info[0x60], ke_info[0x60];
static uint8_t links[0x100], link_tab[0x40], fr_vals[8];
static uint64_t link_mgr_p, link_mgr[0x50], ke_val;
static struct { uint32_t hash; int32_t index; } fr_tab[4];
static Node ke_nd;
#define PASS_HASH 0x77665544332211ull
#define RN 64
static uint8_t page[(RN + 8) * 0x100], infos[3][0x40], rock_act[0x400];
static int rocks_on;
void coop_actors_recent_st(int lo, void (*fn)(uint64_t, const char *, uint32_t, int, void *), void *arg) {
    (void)lo;
    if (loaded) fn(P(act), "Npc_HiddenKorokGround", 0, 4, arg);
    if (rocks_on) fn(P(rock_act), "Obj_LiftRockWhite_A_01", 0, 4, arg);
    if (friend_on) fn(P(fr), "KorokCarry_Destination", 0, 4, arg);
}
static void page_make(float korok_at) {   // (records 4 to 4 + RN: the rock's in the middle, a Korok's beside it that far off, 0 none)
    memset(page, 0, sizeof page);
    snprintf((char *)infos[0] + 0x14, 24, "Obj_LiftRockWhite_A_01"), snprintf((char *)infos[1] + 0x14, 24, "Npc_HiddenKorokGround"), snprintf((char *)infos[2] + 0x14, 24, "Obj_TreeApple_A_L_01");
    for (int i = 4; i < 4 + RN; i++) {
        float q[3] = {0, 0, 100};
        int k = i == 4 + RN / 2 ? 0 : i == 8 && korok_at ? 1 : 2;
        if (k == 1) q[0] = korok_at;
        put8(page, i * 0x100 + 0x18, P(infos[k])), memcpy(page + i * 0x100 + 0x40, q, 12);
    }
}
static uint32_t rock_id = 50;
static uint32_t rock_id_now(void) { return rock_id; }
static void rock_make(float korok_at) {
    float q[3] = {0, 0, 100};
    int32_t st = 4;
    page_make(korok_at);
    rock_id++;
    memcpy(rock_act + 0x10, &rock_id, 4), memcpy(rock_act + COOP_ACTOR_STATE, &st, 4), memcpy(rock_act + COOP_ACTOR_POS, q, 12);
    put8(rock_act, 0x370, P(page + (4 + RN / 2) * 0x100));
}
uint64_t coop_guest_call(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    (void)c, (void)a0, (void)a3;
    if (fn - MOD_MAIN_BASE == COOP_BB_SET_BOOL && a0 == P(fr_bb)) fr_vals[a1] = *(uint8_t *)(uintptr_t)a2;
    else if (fn - MOD_MAIN_BASE == COOP_BB_SET_BOOL) vals[a1] = *(uint8_t *)(uintptr_t)a2, sets++;
    return 0;
}
uint16_t coop_map_here(void) { return 0; }
int coop_net_id(void) { return 1; }
uint32_t coop_net_session(void) { return session; }
uint32_t coop_sess_saves_loaded(void) { return saves; }
uint64_t coop_player_actor(void) { return P(link_mem); }
int coop_sess_loading(void) { return loading; }
int coop_story_event_name(char *b, int n) { (void)n; b[0] = 0; return 0; }
void en_send(int id, int type, const void *d, int len) { (void)id, (void)type, (void)d, (void)len; }
void en_send_all(int type, const void *d, int len) { (void)d, (void)len; if (type == ENM_KOROK) tells++; }
static uint64_t fr_addr(void) { return P(fr); }
static uint64_t link_mgr_at(void) { return P(&link_mgr_p); }
static void friend_build(void) {
    int32_t st = 4, one = 1;
    uint32_t end = 0x7fffffff, i0 = 2, i1 = 5, cnt = 8, id = 900;
    struct { uint32_t next, pad; uint64_t whose, rec, pad2; } e = {i1, 0, 42, P(pa_rec), 0};
    memcpy(links + 0x20 * 2, &e, sizeof e), e.next = end, e.rec = P(ke_rec), memcpy(links + 0x20 * 5, &e, sizeof e);
    put8(link_tab, 0x28, P(links)), memcpy(link_tab + 0x20, &cnt, 4), link_mgr[0x240 / 8] = P(link_tab), link_mgr_p = P(link_mgr);
    snprintf((char *)pa_info + 0x14, 48, "KorokCarryPassenger_Pair"), snprintf((char *)ke_info + 0x14, 48, "KorokCarryProgressKeeper");
    put8(pa_rec, 0x18, P(pa_info)), put8(ke_rec, 0x18, P(ke_info)), put8(pa_rec, 0x88, PASS_HASH), put8(ke_rec, 0x20, P(ke) | 1);
    memcpy(fr_rec + 0xf0, &i0, 4), put8(fr, 0x370, P(fr_rec)), memcpy(fr + COOP_ACTOR_STATE, &st, 4), memcpy(fr + 0x10, &id, 4), memcpy(ke + COOP_ACTOR_STATE, &st, 4);
    put8(fr, 0x228, P(fr_comps)), put8(fr_comps, 0, P(fr_c0)), put8(fr_c0, 0x10, P(fr_bb));
    fr_tab[coop_murmur3("IsInClearDist") % 4].hash = coop_murmur3("IsInClearDist"), fr_tab[coop_murmur3("IsInClearDist") % 4].index = 0;
    int32_t four = 4;
    put8(fr_bb, COOP_BB_BOOLS + 8, P(fr_vals)), put8(fr_bb, COOP_BB_BOOLS + 0x30, P(fr_tab)), memcpy(fr_bb + COOP_BB_BOOLS + 0x3c, &four, 4), memcpy(fr_bb + COOP_BB_BOOLS, &one, 4);
    put8(ke, 0x228, P(ke_comps)), put8(ke_comps, 0xd0, P(ke_L)), put8(ke_L, 0x20, 1), put8(ke_L, 0x28, P(ke_d)), put8(ke_d, 8, P(ke_d8)), put8(ke_d8, 0x20, P(&ke_nd));
    ke_nd.id = coop_murmur3("IsClear") ^ 7, ke_nd.type = 7, ke_nd.val = P(&ke_val) | 2;
}
static int bad;
static void want_ok(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static void build(void) {
    int32_t st = 4, size = 4, count = 2;
    float p[3] = {1, 0, 0};
    memcpy(act + COOP_ACTOR_STATE, &st, 4), memcpy(act + COOP_ACTOR_POS, p, 12), memcpy(link_mem + COOP_ACTOR_POS, p, 12);
    put8(act, 0x228, P(comps)), put8(comps, 0xd0, P(L_mem)), put8(comps, 0, P(c0)), put8(comps, 0x88, P(member));
    put8(L_mem, 0x20, P(L_mem)), put8(L_mem, 0x28, P(d_mem)), put8(d_mem, 8, P(d8_mem)), put8(d8_mem, 0x20, P(&nd[0]));
    // (a chain: the search goes right for a greater id, so the ids ascend)
    struct { uint32_t id; uint64_t *v; uint8_t type; } n[3] = {{coop_murmur3("Appear") ^ 7, &v_appear, 7}, {coop_murmur3("Hide") ^ 7, &v_hide, 7}, {coop_murmur3("Found"), &v_found, 0}};
    for (int i = 0; i < 3; i++) for (int j = i + 1; j < 3; j++) if (n[j].id < n[i].id) { typeof(n[0]) t = n[i]; n[i] = n[j], n[j] = t; }
    for (int i = 0; i < 3; i++) nd[i].id = n[i].id, nd[i].val = P(n[i].v), nd[i].type = n[i].type, nd[i].right = i < 2 ? P(&nd[i + 1]) : 0;
    put8(c0, 0x10, P(bb)), put8(bb, 0x198 + 0x30, P(tab)), put8(bb, 0x198 + 8, P(vals));
    memcpy(bb + 0x198 + 0x3c, &size, 4), memcpy(bb + 0x198, &count, 4);
    uint32_t h = coop_murmur3("IsChecked");
    tab[h % 4].hash = h, tab[h % 4].index = 1;
}
static void run(double s) { for (int i = 0; i < (int)(s * 60); i++) { static Cpu cpu; t_ns += 16666667ull; en_korok_phase0(&cpu); } }
static void hidden(void) { v_appear = 0, v_hide = 1, v_found = 0, vals[1] = 0; }
static void found(void) { v_found = 1; run(0.6); v_appear = 1, v_hide = 0, v_found = 0; run(0.6); }
static void load_save(int real) { loading = 1, loaded = 0; run(0.5); if (real) saves++; run(0.5); loading = 0, loaded = 1; }
static void heard(int kind) {
    MKorok k = {.hash = 0x1234567890abcdefull, .player = 2, .kind = (uint8_t)kind, .pos = {1, 0, 0}};
    CoopCtrMsg m = {0};
    m.type = ENM_KOROK, m.len = sizeof k, m.from_id = 2, memcpy(m.d, &k, sizeof k);
    coop_korok_msg(&m);
}
static int left_here(void) { int n = 0; for (int i = 0; i < LEFT_N; i++) n += left[i].hash != 0; return n; }
static void carry_heard(uint64_t h) {
    MKorok m = {.hash = h, .player = 2, .kind = KIND_CARRY, .map = 0};
    m.pos[0] = 1;
    CoopCtrMsg c;
    memset(&c, 0, sizeof c);
    c.type = ENM_KOROK, c.len = sizeof m, c.from_id = 2, memcpy((void *)c.d, &m, sizeof m);
    coop_korok_msg(&c);
}
int main(int argc, char **argv) {
    (void)argv, loud = argc > 1;
    build(), hidden(), run(4);
    found();
    want_ok(tells == 1, "a find is told to the others");
    load_save(0), run(4);
    want_ok(tells == 1, "a travel's load: not told again");
    load_save(1), hidden(), run(4), found();
    want_ok(tells == 2, "a save in which it is hidden again: its next find is told again");
    load_save(1), hidden(), run(4), sets = 0, heard(0), run(1);
    want_ok(sets > 0, "another player's find, this one beside it: its own event is asked for here");
    load_save(1), hidden(), run(4), sets = 0, loaded = 0, heard(0), run(3), loaded = 1, run(4);
    want_ok(sets > 0, "the same, the Korok loaded only later");
    load_save(1), hidden(), run(4), sets = 0, loaded = 0, heard(0), run(1), load_save(1), hidden(), loaded = 1, run(6);
    want_ok(sets == 0, "the same, and a save loaded before it came: nothing");
    load_save(1), hidden(), run(4), heard(2), run(1);
    want_ok(left_here() == 1 && coop_korok_left("KorokStatue", (float[3]){2, 0, 0}, 0), "found before this player came: left to them");
    session++, run(1);
    want_ok(left_here() == 0 && !coop_korok_left("KorokStatue", (float[3]){2, 0, 0}, 0), "another session: forgotten");
    heard(2), run(1);
    want_ok(left_here() == 1, "named anew there: kept");
    float at[3] = {0, 0, 100};
    session++, loaded = 0, rocks_on = 1;
    rock_make(60), run(1);
    want_ok(coop_korok_left("Obj_LiftRockWhite_A_01", at, 0), "a rock 100 m off, a Korok 60 m from it: not taken");
    rock_make(400), run(1);
    want_ok(!coop_korok_left("Obj_LiftRockWhite_A_01", at, 0), "a rock 100 m off, its unit's Koroks all elsewhere: taken");
    rock_make(0), run(1);
    want_ok(coop_korok_left("Obj_LiftRockWhite_A_01", at, 0), "a rock 100 m off, no Korok found in its unit: kept for one's");
    // a carry pair: this player waits at the friend, its passenger not loaded
    session++, loaded = 0, rocks_on = 0, friend_on = 1, friend_build(), run(20);
    tells = 0, carry_heard(PASS_HASH + 1), run(4);
    want_ok(fr_vals[0] == 0, "another pair cleared in another game: this friend is left");
    carry_heard(PASS_HASH), run(4);
    want_ok(fr_vals[0] == 1, "its own: a talk with the friend will clear it here (IsInClearDist set)");
    fr_vals[0] = 0, run(4);
    want_ok(fr_vals[0] == 1, "taken back by the game: set again");
    ke_val = 1, run(4), fr_vals[0] = 0, run(4);
    want_ok(fr_vals[0] == 0 && tells == 0, "cleared here by the talk (its keeper): no more set, nor told back");
    ke_val = 0, session++, run(20), fr_vals[0] = 0, run(4);
    want_ok(fr_vals[0] == 0, "another session: forgotten");
    tells = 0, ke_val = 1, run(4);
    want_ok(tells == 1, "this game's own clear, its passenger not loaded: told");
    friend_on = 0, run(4), session++, tells = 0, friend_on = 1, ke_val = 0, run(1), ke_val = 1, run(8);
    want_ok(tells == 0, "a pair that reads clear a moment after it loaded: not told");
    ke_val = 0, session++, run(20), fr_vals[0] = 0, link_tab[0x20] = 2, carry_heard(PASS_HASH), run(4);
    want_ok(fr_vals[0] == 0, "a list past its table's end is not followed");
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
