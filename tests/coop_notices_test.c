// A host test of runtime/coop_notices.c coop_notices_tick (tests/coop_units_check.py), taken out of it by name, the rest stubbed:
// the map this Link is in is read with the notices off too; a shrine is known by its own name; and what a loaded save changes.
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int x; } Cpu;
typedef struct { float p[3]; char label[40]; char name[64]; uint8_t travel; } Place;
#define MOD_MAIN_BASE 0ull
#define COOP_SCENE_SLOT 0x3add238
#define COOP_ACTOR_POS 0x100
#define TRAVEL_POINT_M 12.f
#define TRAVEL_NEAR_M 1000.f
#define SHRINE_ENTRY_M 60.f
#define COOP_TRAVEL_KIND 1
static struct { struct { uint32_t kind, seq; uint8_t near; float pos[3]; char label[40]; } p; int left; int64_t next_us; } out;
static int64_t now_us = 1000000;
static int on, in_shrine, sent;
static uint32_t saves_n;
static char own[32] = "", stage[32] = "MainField", last_label[40];
static uint8_t me_[0x200], scene[0x100], list[0x100], comp6[0x100], module[0x300];
#define P(x) ((uint64_t)(uintptr_t)(x))
static _Atomic uint16_t my_map;
static _Atomic uint32_t n_temple_in, n_temple_lost, n_map_changes;
#define TEMPLE_LOST_US 2000000
#define IN_SHRINE_STAND_US 500000
#define SHRINE_WAIT_US 3000000
#define TRAVEL_JUMP_M 250.0f
#define TRAVEL_SETTLE_US 1500000
uint32_t coop_sess_saves_loaded(void) { return saves_n; }
int coop_sess_loading(void) { return 0; }
int coop_notices_on(void) { return on; }
int coop_net_id(void) { return 1; }
static uint32_t told_seq;   // (a travel is told by its repeats of one number: counted once each)
void coop_net_hit_send(const void *d, int n) {
    (void)n, (void)d;
    if (!sent || out.p.seq != told_seq) sent++, told_seq = out.p.seq;
    snprintf(last_label, sizeof last_label, "%s", out.p.label);
}
int64_t frame_step_world_us(void) { return now_us; }
void rt_log(const char *f, ...) { (void)f; }
int coop_rd(uint64_t a, void *o, size_t n) {
    if (a == COOP_SCENE_SLOT) { uint64_t v = P(module); memcpy(o, &v, n); return 1; }
    if (a < 0x10000) return 0;
    memcpy(o, (void *)(uintptr_t)a, n);
    return 1;
}
uint64_t coop_rd_ptr(uint64_t a) { uint64_t v = 0; coop_rd(a, &v, 8); return v; }
int coop_life_of(uint64_t a) { (void)a; return 100; }
static void travel_test(Cpu *c, uint64_t me, int64_t n) { (void)c, (void)me, (void)n; }
static void travel_file(Cpu *c, uint64_t me, int64_t n) { (void)c, (void)me, (void)n; }
static void strike_test(Cpu *c, uint64_t me, int64_t n) { (void)c, (void)me, (void)n; }
static void aim_test(uint64_t me, int64_t n) { (void)me, (void)n; }
static void places_thread(void *a) { (void)a; }
static void places_up(void) {}
void plat_thread_spawn(void (*f)(void *), void *a, const char *n, int k) { (void)f, (void)a, (void)n, (void)k; }
static int banc_name(Cpu *c, char *o, int cap) { (void)c; snprintf(o, (size_t)cap, "%s", stage); return 1; }
static uint16_t temple_map(const char *b) { return strncmp(b, "LargeDungeon", 12) ? 0 : 0xff01; }
static int in_small_dungeon(Cpu *c) { (void)c; return in_shrine; }
static float dist2(const float a[3], const float b[3]) { float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2]; return x * x + y * y + z * z; }
static const Place place_ = {{2000, 0, 0}, "LookoutLanding", "", 1}, shrine_ = {{0, 0, 0}, "Dungeon007", "", 1};
static const Place *nearest(const float p[3], int t, float r) { (void)t; return dist2(p, place_.p) < r * r ? &place_ : NULL; }
static const Place *nearest_shrine(const float p[3], float r) { return dist2(p, shrine_.p) < r * r ? &shrine_ : NULL; }
static int is_shrine(const Place *pl) { return pl && !strncmp(pl->label, "Dungeon", 7); }
#include SRC

static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static void at(float x, float z) { float p[3] = {x, 0, z}; memcpy(me_ + COOP_ACTOR_POS, p, 12); }
static void secs(double s) { Cpu c; for (int n = (int)(s * 60); n-- > 0; now_us += 16667) coop_notices_tick(&c, P(me_)); }
static void name(const char *s) { snprintf(own, sizeof own, "%s", s); }
int main(void) {
    uint64_t v;
    int32_t cap = (int32_t)sizeof own;
#define PUT(m, off, val) (v = (val), memcpy((m) + (off), &v, 8))
    PUT(module, 0x1e8, P(scene)), PUT(scene, 0x58, P(list)), PUT(list, 0x30, P(comp6)), PUT(comp6, 0x20, P(own)), memcpy(comp6 + 0x28, &cap, 4);
    on = 0, at(5, 5), secs(3);
    want(my_map == 0, "in the world");
    in_shrine = 1, secs(2);
    want(my_map == 8, "notices off, in by the shrine's place: its number");
    in_shrine = 0, secs(2);
    want(my_map == 0 && sent == 0, "out again, and nothing told with the notices off");
    in_shrine = 1, name("Banc/SmallDungeon/Dungeon118"), secs(2);
    want(my_map == 119, "by its own name, whatever shrine this Link stood at");
    in_shrine = 0, name(""), secs(2);
    stage[0] = 'L', snprintf(stage, sizeof stage, "LargeDungeonFire"), secs(3);
    want(my_map == 0xff01, "a temple's own stage, the notices off");
    snprintf(stage, sizeof stage, "MainField"), secs(3);
    on = 1, at(3000, 3000), secs(8), sent = 0;
    at(2000, 5), secs(8);
    want(sent == 1 && !strcmp(last_label, "LookoutLanding"), "a travel is told");
    at(3000, 3000), secs(8), sent = 0, at(2000, 5), secs(0.5), saves_n++, secs(8);
    want(sent == 0, "a save loaded: the jump is no travel");
    saves_n++, in_shrine = 1, at(0, 40), name("Banc/SmallDungeon/Dungeon035"), secs(0.2);
    want(my_map == 0, "a save loaded in a shrine: the world until the game's answer has stood");
    secs(2);
    want(my_map == 36 && sent == 0, "then that shrine, by its own name, and no entry is told");
    saves_n++, in_shrine = 0, at(3000, 3000), name(""), secs(0.1);
    want(my_map == 0, "a save loaded in the world: not the old shrine for a moment");
    secs(8);
    want(my_map == 0 && sent == 0, "and nothing is told of it");
    sent = 0, at(2000, 5), secs(8);
    want(sent == 1, "the next travel is told");
    at(5, 5), secs(8), in_shrine = 1, secs(2), saves_n++, secs(0.2), secs(2);
    want(my_map == 8, "its own name not read: a save loaded in a shrine leaves it in the one it was in");
    saves_n++, in_shrine = 0, secs(2);
    want(my_map == 0, "and loaded in the world: in none");
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
