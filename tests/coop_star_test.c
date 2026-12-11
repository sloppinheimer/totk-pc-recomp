// A host test of runtime/coop_star.c with the game and the net stubbed (tests/coop_units_check.py builds and runs it; with
// an older coop_star.c as SRC it fails). This game is player 1, player 2 stands where a case puts them. It checks that
//  1. a fragment taken over from another game (no drop of this game's) and then picked up is gone, not made again;
//  2. a fragment made here and picked up before the mirror numbered it is gone, not made again;
//  3. one unloaded, taken over by nobody, is due again (what 1 and 2 must not stop);
//  4. a waiting star whose actor is gone while the game keeps its landing waits on, and gives the one who comes a
//     fragment; with no landing kept it is gone;
//  5. another session forgets what another game held, and keeps this game's own.
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifndef SRC
#define SRC "../runtime/coop_star.c"
#endif
#include SRC

static uint64_t t_ns = 1000000000ull;
static uint32_t session = 5;
static int my_id = 1, kept, p2_here = 1, n_create, n_clear;
static float kept_at[3], p2_at[3] = {5000, 0, 0};
static uint8_t link_mem[0x400], act[8][0x400], O_mem[0x40];
static char act_name[8][48];
static uint64_t A(int i) { return (uint64_t)(uintptr_t)act[i]; }
static uint64_t made_star;
uint64_t plat_now_ns(void) { return t_ns; }
void plat_mutex_lock(PlatMutex *m) { (void)m; }
void plat_mutex_unlock(PlatMutex *m) { (void)m; }
static int loud;
void rt_log(const char *fmt, ...) { va_list a; va_start(a, fmt); if (loud) vprintf(fmt, a), puts(""); va_end(a); }
int coop_rd(uint64_t a, void *out, size_t n) { if (a < 0x10000) return 0; memcpy(out, (void *)(uintptr_t)a, n); return 1; }
uint64_t coop_rd_ptr(uint64_t a) { uint64_t v = 0; coop_rd(a, &v, 8); return v; }
uint32_t coop_actor_id(uint64_t a) { uint32_t g = 0; return a && coop_rd(a + 0x10, &g, 4) ? g : 0; }
int coop_actor_live(uint64_t a) { int32_t st = 0; return a && coop_rd(a + 0x24, &st, 4) && st >= 2 && st <= 6; }
const char *coop_actor_name(uint64_t a, char *b, size_t n) {
    b[0] = 0;
    for (int i = 0; i < 8; i++) if (a == A(i)) snprintf(b, n, "%s", act_name[i]);
    return b;
}
static void actor(int i, const char *nm, uint32_t id, float x) {
    float p[3] = {x, 0, 0};
    int32_t st = 4;
    snprintf(act_name[i], 48, "%s", nm);
    memcpy(act[i] + 0x10, &id, 4), memcpy(act[i] + COOP_ACTOR_STATE, &st, 4), memcpy(act[i] + COOP_ACTOR_POS, p, 12);
}
static void ends(int i) { int32_t st = 8; memcpy(act[i] + COOP_ACTOR_STATE, &st, 4); }
int coop_away_has(uint32_t id) { (void)id; return 0; }
int coop_drop_taken(uint32_t n) { (void)n; return 0; }
uint64_t coop_claim(Cpu *c, uint8_t *h, uint8_t *l, uint64_t *r) { (void)c, (void)h, (void)l, (void)r; return A(5); }
void coop_deleted_here(uint64_t a) { (void)a; }
void coop_enemy_loot_note_drop(const char *nm, uint64_t d, const float at[3]) { (void)nm, (void)d, (void)at; }
int coop_fuse_mine(uint64_t a) { (void)a; return 0; }
uint64_t coop_guest_call(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    (void)c, (void)a0, (void)a2, (void)a3;
    if (fn - MOD_MAIN_BASE == 0xc193fc) { if (kept) memcpy((void *)(uintptr_t)a1, kept_at, 12); return (uint64_t)kept; }
    if (fn - MOD_MAIN_BASE == CLEAR_LANDING) n_clear++, kept = 0;
    return 0;
}
void coop_handle_release(Cpu *c, uint8_t *h) { (void)c, (void)h; }
int coop_handle_status(const uint8_t *h) { (void)h; return 3; }
uint64_t coop_left_world(void) { return 77; }
uint64_t coop_made_named(const char *nm) { return !strcmp(nm, COOP_STAR_NAME) ? made_star : 0; }
uint16_t coop_map_here(void) { return 0; }
uint64_t coop_mirror_named(const char *nm, const float p[3], float m) { (void)nm, (void)p, (void)m; return 0; }
int coop_net_id(void) { return my_id; }
int coop_net_on(void) { return 1; }
uint32_t coop_net_session(void) { return session; }
int coop_net_remote(int id, NetState *st, uint64_t *age) {
    if (id != 2 || !p2_here) return 0;
    memset(st, 0, sizeof *st), memcpy(st->pos, p2_at, 12), *age = 0;
    return 1;
}
int coop_obj_ident(uint64_t a, int *o, uint32_t *id) { (void)a, (void)o, (void)id; return 0; }
uint64_t coop_player_actor(void) { return (uint64_t)(uintptr_t)link_mem; }
int coop_request_create(Cpu *c, const char *nm, const float p[3], const float r[9], uint8_t *h) { (void)c, (void)nm, (void)p, (void)r, (void)h; n_create++; actor(5, FRAG_NAME, 500 + n_create, p[0]); return 1; }
int coop_sess_loading(void) { return 0; }
void en_send(int id, int type, const void *d, int len) { (void)id, (void)type, (void)d, (void)len; }
void en_send_all(int type, const void *d, int len) { (void)type, (void)d, (void)len; }
#ifndef OLD
#define deleted(a, r) coop_star_deleted(a, r, 0)
#else
#define deleted(a, r) ((void)0)
#endif
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static void me_at(float x) { float p[3] = {x, 0, 0}; memcpy(link_mem + COOP_ACTOR_POS, p, 12); }
static void run(double s) { for (int i = 0; i < (int)(s * 60); i++) { static Cpu cpu; t_ns += 16666667ull; coop_star_tick(&cpu); } }
static void clear(void) {
    memset(star, 0, sizeof star), memset(act, 0, sizeof act), memset(act_name, 0, sizeof act_name);
    made_star = 0, kept = 0, p2_here = 1, p2_at[0] = 5000, n_create = n_clear = 0, inbox_n = 0;
    memset(O_mem, 0, sizeof O_mem), coop_star_object((uint64_t)(uintptr_t)O_mem), me_at(0), run(0.2);
}
static void heard(int state, int holder, uint32_t n, uint32_t rev, float x) {
    MStar q = {.w = 99, .n = n, .rev = rev, .state = (uint8_t)state, .holder = (uint8_t)holder, .pos = {x, 0, 0}};
    CoopCtrMsg m = {0};
    m.type = ENM_STARFRAG, m.len = sizeof q, m.from_id = 2, memcpy(m.d, &q, sizeof q);
    coop_star_msg(&m);
}
static int state_of(uint64_t w, uint32_t n) { Star *s = find(w, n); return s ? s->m.state : 0; }
int main(int argc, char **argv) {
    (void)argv, loud = argc > 1;
    clear();
    heard(S_LIES, 2, 1, 1, 3), run(0.3);
    actor(1, FRAG_NAME, 101, 3), coop_star_taken_over(A(1));
    run(0.3), deleted(A(1), 0), ends(1), run(8);
    want(n_create == 0 && state_of(99, 1) == S_GONE, "taken over, then picked up: gone, not made again");
    clear();
    heard(S_DUE, 2, 2, 1, 3), run(3.2);
    want(n_create == 1 && state_of(99, 2) == S_LIES, "due, this Link beside it: made here");
    deleted(A(5), 0), ends(5), run(8);
    want(n_create == 1 && state_of(99, 2) == S_GONE, "picked up before it has a number: gone, not made again");
    clear();
    heard(S_LIES, 2, 3, 1, 3), run(0.3);
    actor(1, FRAG_NAME, 103, 3), coop_star_taken_over(A(1));
    run(0.3), deleted(A(1), 3), ends(1), me_at(900), run(5);
    want(state_of(99, 3) == S_DUE, "unloaded, taken over by nobody: due again");
    me_at(0), run(5);
    if (loud) printf("made %d, state %d; ", n_create, state_of(99, 3));
    want(n_create == 1, "and made for the one who comes back");
    for (int k = 0; k < 2; k++) {
        clear();
        actor(2, COOP_STAR_NAME, 200 + k, 800), made_star = A(2), O_mem[9] = 7, kept = 1, kept_at[0] = 800, run(0.3);
        Star *s = NULL;
        for (int i = 0; i < STAR_N; i++) if (star[i].m.state == S_WAITS) s = &star[i];
        want(s != NULL, "a landed star waits");
        if (!s) continue;
        ends(2), made_star = 0, kept = !k, run(8);
        want(k ? s->m.state == S_GONE : s->m.state == S_WAITS, k ? "its actor and its landing gone: gone" : "its actor gone, its landing kept: it waits on");
        if (k) continue;
        p2_at[0] = 805, run(0.5);
        want(s->m.state == S_DUE && s->m.holder == 2 && n_clear == 1, "and the player who comes to it gets the fragment");
    }
    clear();
    heard(S_LIES, 2, 8, 1, 4000), run(0.3);
    heard(S_LIES, 2, 9, 1, 3), run(0.3);
    actor(1, FRAG_NAME, 109, 3), coop_star_taken_over(A(1)), run(0.3);
    session++, my_id = 2, p2_here = 0, run(0.3);
    Star *own = find(99, 9);
    want(!find(99, 8), "another session: another game's fragment is forgotten");
    want(own && own->m.state == S_LIES && own->m.holder == 2, "this game's own is kept, under its new number");
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
