// A host test of runtime/coop_korok.c with the game and the net stubbed (tests/coop_units_check.py builds and runs it; with
// an older coop_korok.c as SRC it fails). One hidden Korok, its logic and its blackboard made here; this game is player 1,
// its Link beside it. It checks that
//  1. its find is told to the others, once, also after a travel's load;
//  2. after a save was loaded in which it is hidden again, its next find is told again;
//  3. another player's find of it makes its event come here (IsChecked set), the Korok loaded or not at the time;
//  4. not after this game loaded a save meanwhile;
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
uint32_t en_bb_hash(const char *s) { uint32_t h = 5381; while (*s) h = h * 33 + (uint8_t)*s++; return h << 4; }
uint64_t en_hash_of(uint64_t a) { return a == P(act) ? 0x1234567890abcdefull : 0; }
uint64_t plat_now_ns(void) { return t_ns; }
void plat_mutex_lock(PlatMutex *m) { (void)m; }
void plat_mutex_unlock(PlatMutex *m) { (void)m; }
void rt_log(const char *fmt, ...) { va_list a; va_start(a, fmt); if (loud) vprintf(fmt, a), puts(""); va_end(a); }
const char *cfg_get(const char *k) { (void)k; return NULL; }
int64_t frame_step_world_us(void) { return (int64_t)(t_ns / 1000); }
int coop_rd(uint64_t a, void *out, size_t n) { if (a < 0x10000) return 0; memcpy(out, (void *)(uintptr_t)a, n); return 1; }
uint64_t coop_rd_ptr(uint64_t a) { uint64_t v = 0; coop_rd(a, &v, 8); return v; }
const char *coop_actor_name(uint64_t a, char *b, size_t n) { (void)a; snprintf(b, n, "Npc_HiddenKorokGround"); return b; }
void coop_actors_recent_st(int lo, void (*fn)(uint64_t, const char *, uint32_t, int, void *), void *arg) { (void)lo; if (loaded) fn(P(act), "Npc_HiddenKorokGround", 0, 4, arg); }
uint64_t coop_guest_call(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    (void)c, (void)a0, (void)a3;
    if (fn - MOD_MAIN_BASE == BB_SET_BOOL) vals[a1] = *(uint8_t *)(uintptr_t)a2, sets++;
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
static int bad;
static void want_ok(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static void build(void) {
    int32_t st = 4, size = 4, count = 2;
    float p[3] = {1, 0, 0};
    memcpy(act + COOP_ACTOR_STATE, &st, 4), memcpy(act + COOP_ACTOR_POS, p, 12), memcpy(link_mem + COOP_ACTOR_POS, p, 12);
    put8(act, 0x228, P(comps)), put8(comps, 0xd0, P(L_mem)), put8(comps, 0, P(c0)), put8(comps, 0x88, P(member));
    put8(L_mem, 0x20, P(L_mem)), put8(L_mem, 0x28, P(d_mem)), put8(d_mem, 8, P(d8_mem)), put8(d8_mem, 0x20, P(&nd[0]));
    // (a chain: the search goes right for a greater id, so the ids ascend)
    struct { uint32_t id; uint64_t *v; uint8_t type; } n[3] = {{en_bb_hash("Appear") ^ 7, &v_appear, 7}, {en_bb_hash("Hide") ^ 7, &v_hide, 7}, {en_bb_hash("Found"), &v_found, 0}};
    for (int i = 0; i < 3; i++) for (int j = i + 1; j < 3; j++) if (n[j].id < n[i].id) { typeof(n[0]) t = n[i]; n[i] = n[j], n[j] = t; }
    for (int i = 0; i < 3; i++) nd[i].id = n[i].id, nd[i].val = P(n[i].v), nd[i].type = n[i].type, nd[i].right = i < 2 ? P(&nd[i + 1]) : 0;
    put8(c0, 0x10, P(bb)), put8(bb, 0x198 + 0x30, P(tab)), put8(bb, 0x198 + 8, P(vals));
    memcpy(bb + 0x198 + 0x3c, &size, 4), memcpy(bb + 0x198, &count, 4);
    uint32_t h = en_bb_hash("IsChecked");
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
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
