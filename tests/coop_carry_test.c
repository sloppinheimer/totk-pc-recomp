// A host test of runtime/coop_enemy_carry.c carry_leave (tests/coop_units_check.py), taken out of it by name: what a copy has in its
// own hand, and an item it is about to lift, is not moved by its owner's places; what it never lifts, and any other build, is.
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define CARRY_KID_F 120
static struct { struct { int n; } m; uint64_t kid; uint32_t kid_at; } cs[2];
static uint64_t in_hand;
static const char *name = "Item_Meat_01";
static uint32_t n_said;
static uint64_t lifted_by(uint64_t e) { (void)e; return in_hand; }
const char *coop_actor_name(uint64_t a, char *b, size_t n) { (void)a; snprintf(b, n, "%s", name); return b; }
void rt_log(const char *f, ...) { (void)f, n_said++; }
static _Atomic uint32_t n_left;
#ifndef OLD
#include SRC
#else
static int carry_leave(int s, uint64_t e, uint64_t r, uint32_t f) { (void)s, (void)e, (void)r, (void)f; return 0; }
#endif
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
int main(void) {
    cs[0].m.n = 1;
    want(carry_leave(0, 1, 0x5000, 1000) == 1, "a meal its owner holds, not yet in the copy's hand: left for it to reach");
    in_hand = 0x5000;
    want(carry_leave(0, 1, 0x5000, 1030) == 1 && carry_leave(0, 1, 0x5000, 5000) == 1, "in its hand: left, however long");
    want(n_said == 1, "said once");
    in_hand = 0;
    want(carry_leave(0, 1, 0x5000, 5001) == 0, "out of its hand again: put as before");
    want(carry_leave(0, 1, 0x6000, 6000) == 1 && carry_leave(0, 1, 0x6000, 6119) == 1, "another meal: left again");
    want(carry_leave(0, 1, 0x6000, 6120) == 0, "never lifted: put as before two seconds on");
    name = "Barrel", cs[0].kid = 0;
    want(carry_leave(0, 1, 0x7000, 7000) == 0, "a barrel an Aerocuda holds: driven from the first frame");
    name = "Item_Meat_01", cs[0].m.n = 3, cs[0].kid = 0;
    want(carry_leave(0, 1, 0x7000, 7000) == 0, "a build of three parts: driven");
    want(carry_leave(0, 1, 0, 7000) == 0, "no part found: nothing");
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
