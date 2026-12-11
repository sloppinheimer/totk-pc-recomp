// A host test of runtime/coop_enemy_loot.c "A thrown thing breaks once" (tests/coop_units_check.py): what an enemy's copy throws
// breaks here when its owner's does, or a second after it would have with no word of that; never an explosive.
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "coop_math.h"
#define MOD_MAIN_BASE 0x7000000000ull
#define COOP_ACTOR_POS 0x40
#define COOP_ACTOR_STATE 0x24
#define COOP_REQUEST_DEATH 0x1953184   // (as coop_game.h)
static int refuse;
#define REFUSE refuse
static int held;
int coop_held_here(uint64_t a) { (void)a; return held; }
int coop_contraption_follower(uint64_t a) { (void)a; return 0; }
int coop_ctn_part(uint64_t a) { (void)a; return 0; }
int coop_fuse_shown_att(uint64_t a) { (void)a; return 0; }
int coop_link_lift_holds(uint64_t a) { (void)a; return 0; }
typedef struct { int x; } Cpu;
static uint32_t fr = 1000;
static int deaths, kind_of;
static uint8_t act[0x80];
uint32_t coop_sess_frame_no(void) { return fr; }
static int is_still(uint64_t a, uint32_t id) { (void)a; return id == 7; }
int coop_rd(uint64_t a, void *o, int n) { memcpy(o, (void *)(uintptr_t)a, (size_t)n); return 1; }
uint64_t coop_guest_call(Cpu *c, uint64_t f, uint64_t a, uint64_t k, uint64_t y, uint64_t z) { (void)c, (void)a, (void)y, (void)z; if (f == MOD_MAIN_BASE + 0x1953184) deaths++, kind_of = (int)k; return !REFUSE; }
void rt_log(const char *f, ...) { (void)f; }
static _Atomic uint32_t n_hold, n_hold_word, n_hold_late;
#ifndef OLD
#include SRC
#else
static struct { _Atomic uint64_t actor; _Atomic uint32_t id; uint32_t frame, still; _Atomic uint32_t asked, done; uint32_t kind; char name[48]; } thrown[16];
int coop_enemy_loot_thrown_hold(uint64_t a, uint32_t k) { (void)a, (void)k; return 0; }
void coop_enemy_loot_thrown_tick(Cpu *c) { (void)c; }
int coop_enemy_loot_thrown_spent(uint64_t a) { (void)a; return 0; }
int coop_enemy_loot_thrown_word(Cpu *c, const char *n, const float p[3]) { (void)c, (void)n, (void)p; return 0; }
#endif
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static void threw(const char *n) {
    atomic_store(&thrown[0].actor, (uint64_t)(uintptr_t)act), atomic_store(&thrown[0].id, 7), thrown[0].frame = fr;
    atomic_store(&thrown[0].asked, 0), atomic_store(&thrown[0].done, 0), strcpy(thrown[0].name, n), deaths = 0;
}
int main(void) {
    Cpu c;
    uint64_t a = (uint64_t)(uintptr_t)act;
    float at[3] = {100, 0, 0}, near[3] = {110, 0, 0}, far[3] = {300, 0, 0};
    int32_t st = 4;
    memcpy(act + COOP_ACTOR_STATE, &st, 4), memcpy(act + COOP_ACTOR_POS, at, 12);
    threw("Trunk");
    want(coop_enemy_loot_thrown_spent(a) == 0, "in flight: its blow is one");
    fr += 5;
    want(coop_enemy_loot_thrown_hold(a, 16) == 1, "it would break five frames after the throw: held");
    want(coop_enemy_loot_thrown_spent(a) == 1, "held: its blows are none");
    fr += 40;
    want(coop_enemy_loot_thrown_hold(a, 16) == 1, "asked again: held");
    want(coop_enemy_loot_thrown_word(&c, "Trunk", near) == 1 && deaths == 1 && kind_of == 16, "its owner's broke: it breaks");
    want(coop_enemy_loot_thrown_hold(a, 16) == 0, "and that death is let through");
    want(coop_enemy_loot_thrown_word(&c, "Trunk", near) == 0 && deaths <= 1, "told twice: once");
    threw("Trunk");
    want(coop_enemy_loot_thrown_word(&c, "Trunk", far) == 0 && !deaths, "another far off broke: not this one");
    want(coop_enemy_loot_thrown_word(&c, "Barrel", near) == 0, "another thing broke: not this one");
    want(coop_enemy_loot_thrown_word(&c, "Trunk", near) == 1 && deaths == 1, "its owner's broke first: it breaks then");
    threw("Trunk");
    coop_enemy_loot_thrown_hold(a, 8);
    fr += 70;
    want(coop_enemy_loot_thrown_hold(a, 8) == 0, "no word for a second: it breaks by itself");
    coop_enemy_loot_thrown_tick(&c);
    want(deaths == 1 && kind_of == 8, "its graph asks once: the co-op tick asks for it, with no session too");
    threw("Trunk"), refuse = 1, coop_enemy_loot_thrown_hold(a, 8);
    coop_enemy_loot_thrown_word(&c, "Trunk", near), coop_enemy_loot_thrown_tick(&c);
    want(deaths == 1, "an end that is not taken");
    fr += 31, coop_enemy_loot_thrown_tick(&c), refuse = 0, fr += 31, coop_enemy_loot_thrown_tick(&c);
    want(deaths == 3, "... is asked for again, until it is");
    fr += 300;
    want(coop_enemy_loot_thrown_spent(a) == 0, "its blows are its own again after the 300 frames it can last");
    threw("Trunk"), refuse = 1, coop_enemy_loot_thrown_word(&c, "Trunk", near);
    fr += 31, held = 1, coop_enemy_loot_thrown_tick(&c), fr += 31, coop_enemy_loot_thrown_tick(&c);
    want(deaths == 1, "an end declined, and this Link took it up: theirs, not asked for again");
    refuse = held = 0;
    threw("BarrelBomb2");
    want(coop_enemy_loot_thrown_hold(a, 16) == 0, "an explosive: never held");
    want(coop_enemy_loot_thrown_hold(a + 8, 16) == 0, "what no copy threw: never held");
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
