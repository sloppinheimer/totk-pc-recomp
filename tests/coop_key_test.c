// A host test of runtime/coop_world.c's keys (tests/coop_units_check.py): a placed thing has one key wherever it is and whichever way it
// is asked (the walk of every actor, one actor), two of a name side by side have two, and one made at run time goes by its name and
// where it was first seen.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define COOP_ACTOR_POS 0x40
#define COOP_ACTOR_NAME 0x18
#define COOP_ACTOR_STATE 0x24
#define PLACE_HASH_PTR 0x370
#define PLACE_HASH 0x88
static uint8_t act[0x400], rec[0x100], pool[0x60 * 8192];
static char name[64] = "Kibako_Contain_01";
static int have_home;
static float home_[3];
int coop_rd(uint64_t a, void *o, int n) {
    if (a < 0x10000) return 0;
    memcpy(o, (void *)(uintptr_t)a, (size_t)n);
    return 1;
}
uint64_t coop_rd_ptr(uint64_t a) { uint64_t v = 0; coop_rd(a, &v, 8); return v; }
uint64_t coop_actor_hash(uint64_t a) { uint64_t p = coop_rd_ptr(a + 0x370), h = 0; if (!p || !coop_rd(p + 0x88, &h, 8) || h == ~0ull) return 0; return h; }
uint64_t coop_resident_named(const char *n, uint64_t *ref) { (void)n; *ref = (uint64_t)(uintptr_t)pool; return 1; }
static int seen_home(uint64_t a, float o[3]) { (void)a; memcpy(o, home_, 12); return have_home; }
#include "coop_math.h"
#include SRC
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static uint32_t walked;
static void got(uint64_t a, const char *n, uint32_t key, int st, void *arg) { (void)n, (void)st, (void)arg; if (a == (uint64_t)(uintptr_t)act) walked = key; }
static void at(float x) { float p[3] = {x, 0, 0}; memcpy(act + COOP_ACTOR_POS, p, 12); }
static void placed(uint64_t h) { memcpy(rec + PLACE_HASH, &h, 8); }
static uint32_t one(void) { return coop_actor_world_key((uint64_t)(uintptr_t)act); }
static uint32_t walk(void) { walked = 0; acts_walk(1, got, NULL); return walked; }
int main(void) {
    uint64_t v;
    int32_t st = 4;
    v = (uint64_t)(uintptr_t)name, memcpy(act + COOP_ACTOR_NAME, &v, 8);
    v = (uint64_t)(uintptr_t)rec, memcpy(act + PLACE_HASH_PTR, &v, 8);
    memcpy(act + COOP_ACTOR_STATE, &st, 4);
    v = (uint64_t)(uintptr_t)act, memcpy(pool + 0x40, &v, 8);
    placed(0xb2ba682785030a5ull), at(10);
    uint32_t k = one();
    want(k && walk() == k, "one actor's key is the walk's");
    at(14);
    want(one() == k && walk() == k, "moved, and let go of by the seen table: its key stays");
    have_home = 1, home_[0] = 10;
    want(one() == k && walk() == k, "seen again where it was: the same");
    have_home = 0, at(10), placed(0xb2ba682785030a6ull);
    want(one() != k && walk() == one(), "another placement of its name at that place: another key");
    placed(~0ull), at(10);
    uint32_t r = one();
    want(r && r == coop_world_enemy_key(name, (float[3]){10, 0, 0}) && walk() == r, "made at run time: its name and place, as before");
    have_home = 1, home_[0] = 3;
    want(one() == coop_world_enemy_key(name, home_), "... where it was first seen, when that is known");
    have_home = 0, strcpy(name, "Obj_AVeryLongNameOfAThingThatIsOverFortyChars_A"), at(10);
    want(one() && one() == walk(), "a name over forty letters: one key, both ways");
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
