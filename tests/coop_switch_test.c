// A host test of runtime/coop_switch.c's list of turns told by other players (tests/coop_units_check.py): a turn whose switch is
// not here holds up none behind it, and a newer word on one that waits takes its place.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include SRC

static uint64_t t_ns = 1000000000000ull;
static uint8_t act[2][0x400], bbo[2][0x10], vt[0x400];
static uint64_t set_n, set_bb, set_v;
static int here[2] = {0, 1};   // (which of the two switches stands here)
#define P(x) ((uint64_t)(uintptr_t)(x))
uint64_t plat_now_ns(void) { return t_ns; }
void plat_mutex_lock(PlatMutex *m) { (void)m; }
void plat_mutex_unlock(PlatMutex *m) { (void)m; }
void rt_log(const char *f, ...) { (void)f; }
int coop_rd(uint64_t a, void *out, size_t n) { if (a < 0x10000) return 0; memcpy(out, (void *)(uintptr_t)a, n); return 1; }
int coop_actor_gen_is(uint64_t a, uint32_t gen) { uint32_t g = 0; return coop_rd(a + 0x10, &g, 4) && g == gen; }   // (as coop_game.c)
uint64_t coop_rd_ptr(uint64_t a) { uint64_t v = 0; coop_rd(a, &v, 8); return v; }
const char *coop_actor_name(uint64_t a, char *b, size_t n) { (void)a; snprintf(b, n, "SwitchHit"); return b; }
uint16_t coop_map_here(void) { return 36; }
void coop_ground_tap(uint64_t node, uint64_t actor) { (void)node, (void)actor; }
void coop_plates_take(uint64_t hash) { (void)hash; }
int coop_net_id(void) { return 1; }
int coop_net_remote(int id, NetState *st, uint64_t *age) { (void)id; st->map = 36, *age = 0; return 1; }
void coop_net_hit_send(const void *d, int n) { (void)d, (void)n; }
uint64_t coop_actor_hash(uint64_t a) { return a == P(act[0]) ? 0x11 : 0x22; }
void coop_actors_all(void (*fn)(uint64_t, const char *, uint32_t, void *), void *arg) { for (int i = 0; i < 2; i++) if (here[i]) fn(P(act[i]), "SwitchHit", 0, arg); }
uint64_t coop_guest_call(Cpu *c, uint64_t f, uint64_t x0, uint64_t x1, uint64_t x2, uint64_t x3) {
    (void)c, (void)x1, (void)x3;
    if (f == 1) return 5;   // (the blackboard's index of "Active")
    set_n++, set_bb = x0, set_v = x2;
    return 0;
}
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static void frames(int n) {
    for (; n--; t_ns += 16666667) {
        coop_switch_phase0(NULL);
        for (int i = 0; i < SW_N; i++) if (sw[i].actor && !sw[i].bb) sw[i].bb = P(bbo[sw[i].actor == P(act[1])]) | 1;   // (its root's node seen)
    }
}
static void told(uint64_t h, int v) {
    SwPacket p = {.kind = SW_KIND, .map = 36, .n = 1};
    p.e[0].hash = h, p.e[0].v = (uint8_t)v;
    for (int k = 0; k < 3; k++) coop_switch_take(&p, (int)offsetof(SwPacket, e) + (int)sizeof p.e[0], 2);   // (a turn is told three times)
}
int main(void) {
    uint64_t v;
    int32_t st = 4;
    uint32_t g = 7;
#define PUT(m, off, val) (v = (val), memcpy((m) + (off), &v, 8))
    PUT(vt, FIND_VT, 1), PUT(vt, SET_BOOL_VT, 2);
    for (int i = 0; i < 2; i++) PUT(bbo[i], 0, P(vt)), memcpy(act[i] + COOP_ACTOR_STATE, &st, 4), memcpy(act[i] + 0x10, &g, 4);
    frames(70);
    told(0x11, 1), told(0x22, 1);
    frames(3);
    want(set_n == 1 && set_bb == P(bbo[1]) && set_v == 1, "a turn behind one whose switch is not here is done at once");
    told(0x11, 0);
    here[0] = 1, frames(70);
    want(set_n == 2 && set_bb == P(bbo[0]) && set_v == 0, "the one that waited is done as its switch comes, by the newest word, once");
    here[0] = 0, st = 11, memcpy(act[0] + COOP_ACTOR_STATE, &st, 4);
    for (int k = 0; k < 20; k++) told(0x100 + (uint64_t)k, 1);
    told(0x22, 0);
    frames(3);
    want(set_n == 2, "sixteen wait at most: a word past them is not done");
    frames(650);
    told(0x22, 0), frames(3);
    want(set_n == 3 && set_v == 0, "each is given up ten seconds on, and the list takes new ones");
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
