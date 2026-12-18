// A host test of runtime/coop_enemy_hitfx.c (tests/coop_units_check.py): a shot's own post and its replay matched one for
// one by the projectile's record, and whose blow a Hit on a Link is, from the struck Link's contact list.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "platform/platform.h"
void plat_mutex_lock(PlatMutex *m) { (void)m; }
void plat_mutex_unlock(PlatMutex *m) { (void)m; }
// (an actor is a small number; its user is that number + 1000, an object fused to it that number + 1)
static uint8_t list[0x20], ents[8 * 0x1c0], sens[0x60], comps[0x430];
static uint64_t obj_of[8], enemy_by[8];
#define P(x) ((uint64_t)(uintptr_t)(x))
static int idx_of(uint64_t a) { return (int)((a - P(ents)) / 0x1c0); }
int coop_rd(uint64_t a, void *o, int n) { memcpy(o, (void *)(uintptr_t)a, (size_t)n); return 1; }
uint64_t coop_rd_ptr(uint64_t a) { if (a < 100000) return a - 0x208; uint64_t v; memcpy(&v, (void *)(uintptr_t)a, 8); return v; }
uint64_t coop_actor_comps(uint64_t a) { return a == 5 ? P(comps) : a; }
uint64_t coop_link_actor(uint64_t l) { return obj_of[idx_of(l)]; }
uint64_t coop_link_actor_live(uint64_t l) { return l - 0xb0 + 1; }
static uint64_t user_of(uint64_t a) { return a ? a + 1000 : 0; }
static uint64_t blow_enemy(uint64_t en, uint64_t w) { (void)w; return enemy_by[idx_of(en)]; }
#include SRC
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static void contacts(int n) {
    int32_t cnt = n, cap = 8;
    uint64_t b = P(ents), l = P(list), o = P(sens);
    memset(ents, 0, sizeof ents);
    memcpy(list + 8, &cap, 4), memcpy(list + 0x10, &b, 8), memcpy(list + 0x18, &cnt, 4), memcpy(sens + 0x50, &l, 8), memcpy(comps + 0x428, &o, 8);
}
int main(void) {
    const uint64_t MS = 1000000, E = 77, L2 = 2, L3 = 3;
    shot_note(E, L2, 9, 0, 1, 1000 * MS);   // (this game's own calc posted arrow 0 of a volley of three)
    want(shot_met(E, L2, 9, 1, 1, 1100 * MS, 300 * MS) == 0, "another arrow of the volley: its replay is made");
    want(shot_met(E, L3, 9, 0, 1, 1100 * MS, 300 * MS) == 0, "the same arrow on another stand-in: made");
    want(shot_met(E, L2, 9, 0, 1, 1100 * MS, 300 * MS) == 1, "the arrow posted here already: dropped");
    want(shot_met(E, L2, 9, 0, 1, 1110 * MS, 300 * MS) == 0, "and once only");
    shot_note(E, L2, 9, 0, 0, 2000 * MS), shot_note(E, L3, 9, 1, 0, 2000 * MS);   // (replays on two stand-ins)
    want(shot_met(E, L2, 9, 0, 0, 2100 * MS, 250 * MS) == 1 && shot_met(E, L3, 9, 1, 0, 2100 * MS, 250 * MS) == 1, "two stand-ins' own posts after their replays: neither made");
    shot_note(E, L2, 9, 0, 0, 3000 * MS);
    want(shot_met(E, L2, 9, 0, 0, 3300 * MS, 250 * MS) == 0, "an own post long after the replay: made");

    uint64_t o;
    uint8_t one = 1, two = 2;
    contacts(1), obj_of[0] = 20, enemy_by[0] = E;
    want(enemy_of_blow(5, 1020, &o) == E && o == 20, "an arrow's user as the source: its enemy");
    want(enemy_of_blow(5, 1021, &o) == 0, "what is fused to it, without the entry's bit: not the source");
    ents[0x94] = one;
    want(enemy_of_blow(5, 1021, &o) == E, "and with the bit: its enemy");
    want(enemy_of_blow(5, 1500, &o) == 0 && !o, "a source in no entry: nobody's");
    ents[0x0a] = two;
    want(enemy_of_blow(5, 1020, &o) == 0, "an entry the game leaves out: nobody's");
    contacts(1), obj_of[0] = 0;
    want(enemy_of_blow(5, 1500, &o) == 0, "a gone arrow's entry beside a world object's source: nobody's");
    want(enemy_of_blow(5, 0, &o) == E && !o, "a gone arrow's entry and no source: its enemy");
    contacts(2), obj_of[1] = 0, enemy_by[1] = 0;
    want(enemy_of_blow(5, 0, &o) == 0, "two entries with no source, one no enemy's: nobody's");
    printf("%s\n", bad ? "some cases FAIL" : "all cases pass");
    return bad;
}
