// A host test of runtime/coop_enemy_hitfx.c (tests/coop_units_check.py): a shot's own post and its replay matched one for
// one by the projectile's record (read of the enemy's Shooter, its equipment's or a projectile's own), and whose blow a Hit on a Link is, from the struck Link's contact list.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "platform/platform.h"
#define coop_actor_comps game_comps   // (the header's own; the test's is below)
#include "coop_enemy_shot.h"
#undef coop_actor_comps
void plat_mutex_lock(PlatMutex *m) { (void)m; }
void plat_mutex_unlock(PlatMutex *m) { (void)m; }
// (an actor is a small number; its user is that number + 1000, an object fused to it that number + 1)
static uint8_t list[0x20], ents[8 * 0x1c0], sens[0x60], comps[0x430];
static uint64_t obj_of[8], enemy_by[8];
#define P(x) ((uint64_t)(uintptr_t)(x))
static int idx_of(uint64_t a) { return (int)((a - P(ents)) / 0x1c0); }
int coop_rd(uint64_t a, void *o, size_t n) { memcpy(o, (void *)(uintptr_t)a, n); return 1; }
uint64_t coop_rd_ptr(uint64_t a) { if (a < 100000) return a - 0x208; uint64_t v; memcpy(&v, (void *)(uintptr_t)a, 8); return v; }
uint64_t coop_actor_comps(uint64_t a) { return a == 5 ? P(comps) : a; }
static int in_list(uint64_t l) { return l >= P(ents) && l < P(ents) + sizeof ents; }
uint64_t coop_link_actor(uint64_t l) { return in_list(l) ? obj_of[idx_of(l)] : coop_rd_ptr(l + 8); }   // (another link: its actor at +8)
uint64_t coop_link_actor_live(uint64_t l) { return l < 100000 ? l - 0xb0 + 1 : coop_rd_ptr(l + 8); }
// (an actor with components: they are the actor itself, its Shooter at +0x448, its Shootable at +0x440. One slot of three records)
typedef struct { uint8_t c[0x450], s[0x30], slot[0x38], rec[3 * 0xf8], sb[0x80]; } Act;
static uint64_t held[2][EN_EQ_N];
uint64_t coop_eq_field(uint64_t a) { return a; }
uint64_t coop_gear_row_actor(uint64_t eq, int k) { (void)eq; return held[0][k]; }   // (0 too for a link left on another actor: coop_game.c)
uint64_t coop_gear_attachment(uint64_t w) { for (int k = 0; k < EN_EQ_N; k++) if (held[0][k] == w) return held[1][k]; return 0; }
static void put(uint8_t *at, uint64_t v) { memcpy(at, &v, 8); }
static void shooter(Act *a, uint32_t key) { int32_t one = 1, n = 3; put(a->c + 0x448, P(a->s)), put(a->s + 0x20, P(a->slot)), memcpy(a->s + 0x2c, &one, 4), memcpy(a->slot, &key, 4), memcpy(a->slot + 8, &n, 4), put(a->slot + 0x10, P(a->rec)); }
static void shot_by(Act *p, Act *by, int idx) { put(by->rec + idx * 0xf8 + 0x28, P(p)), put(p->c + 0x440, P(p->sb)), put(p->sb + 0x78, P(by)); }
static uint64_t user_of(uint64_t a) { return a ? a + 1000 : 0; }
static uint64_t blow_enemy(uint64_t en, uint64_t w) { (void)w; return enemy_by[idx_of(en)]; }
#include SRC
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static int note(uint64_t e, uint64_t l, EnShotPath p, int own, uint64_t ns) { shot_note(e, l, &p, own, ns); return 1; }
static int met(uint64_t e, uint64_t l, EnShotPath p, int own, uint64_t ns, uint64_t in) { return shot_met(e, l, &p, own, ns, in); }
static void contacts(int n) {
    int32_t cnt = n, cap = 8;
    uint64_t b = P(ents), l = P(list), o = P(sens);
    memset(ents, 0, sizeof ents);
    memcpy(list + 8, &cap, 4), memcpy(list + 0x10, &b, 8), memcpy(list + 0x18, &cnt, 4), memcpy(sens + 0x50, &l, 8), memcpy(comps + 0x428, &o, 8);
}
int main(void) {
    const uint64_t MS = 1000000, E = 77, L2 = 2, L3 = 3;
    note(E, L2, (EnShotPath){.key = 9, .idx = 0}, 1, 1000 * MS);   // (this game's own calc posted arrow 0 of a volley of three)
    want(met(E, L2, (EnShotPath){.key = 9, .idx = 1}, 1, 1100 * MS, 300 * MS) == 0, "another arrow of the volley: its replay is made");
    want(met(E, L3, (EnShotPath){.key = 9, .idx = 0}, 1, 1100 * MS, 300 * MS) == 0, "the same arrow on another stand-in: made");
    want(met(E, L2, (EnShotPath){.key = 9, .idx = 0}, 1, 1100 * MS, 300 * MS) == 1, "the arrow posted here already: dropped");
    want(met(E, L2, (EnShotPath){.key = 9, .idx = 0}, 1, 1110 * MS, 300 * MS) == 0, "and once only");
    note(E, L2, (EnShotPath){.key = 9, .idx = 0}, 0, 2000 * MS), note(E, L3, (EnShotPath){.key = 9, .idx = 1}, 0, 2000 * MS);   // (replays on two stand-ins)
    want(met(E, L2, (EnShotPath){.key = 9, .idx = 0}, 0, 2100 * MS, 250 * MS) == 1 && met(E, L3, (EnShotPath){.key = 9, .idx = 1}, 0, 2100 * MS, 250 * MS) == 1, "two stand-ins' own posts after their replays: neither made");
    note(E, L2, (EnShotPath){.key = 9, .idx = 0}, 0, 3000 * MS);
    want(met(E, L2, (EnShotPath){.key = 9, .idx = 0}, 0, 3300 * MS, 250 * MS) == 0, "an own post long after the replay: made");

    // two weapons, each with a Shooter of the same key, and what is fused to the first; a beam of the enemy's own that rains
    static Act en, w0, w1, f0, p0, p1, pf, beam, ice0, ice1, stray;
    EnShotPath a, b, f, i0, i1, none;
    shooter(&en, 7), shooter(&w0, 9), shooter(&w1, 9), shooter(&f0, 9), shooter(&beam, 8);
    held[0][0] = P(&w0), held[0][1] = P(&w1), held[1][0] = P(&f0);
    shot_by(&p0, &w0, 2), shot_by(&p1, &w1, 2), shot_by(&pf, &f0, 2), shot_by(&beam, &en, 1), shot_by(&ice0, &beam, 0), shot_by(&ice1, &beam, 1);
    want(coop_enemy_shot_path(P(&en), P(&p0), &a) && a.via == 1 && a.key == 9 && a.idx == 2 && !a.sub, "the first weapon's projectile: its record by its slot");
    want(coop_enemy_shot_path(P(&en), P(&p1), &b) && b.via == 2 && b.key == 9 && b.idx == 2, "the second weapon's: the same key and index, its own slot");
    want(coop_enemy_shot_path(P(&en), P(&pf), &f) && f.via == 0x81, "what is fused to the first: its own path");
    want(coop_enemy_shot_path(P(&en), P(&ice0), &i0) && coop_enemy_shot_path(P(&en), P(&ice1), &i1) && i0.sub && !i0.via && i0.pkey == 7 && i0.pidx == 1 && i0.key == 8 && !i0.idx && i1.idx == 1, "a beam's own shots: by the beam's record");
    want(!coop_enemy_shot_path(P(&en), P(&stray), &none) && !none.key && !none.via && !coop_enemy_shot_path(P(&en), 0, &none), "one in no record, or gone: not found");
    want(coop_enemy_shot_proj(P(&en), &a) == P(&p0) && coop_enemy_shot_proj(P(&en), &b) == P(&p1) && coop_enemy_shot_proj(P(&en), &f) == P(&pf) && coop_enemy_shot_proj(P(&en), &i1) == P(&ice1) && !coop_enemy_shot_proj(P(&en), &none), "and each path names its projectile back");
    want(path_ok(&a) && path_ok(&f) && path_ok(&i1) && path_ok(&none), "each path is taken from another game");
    EnShotPath x[] = {{.key = 9, .via = 0x80}, {.key = 9, .via = EN_EQ_N + 1}, {.key = 9, .idx = -1}, {.key = 9, .idx = 64}, {.key = 9, .sub = 2, .pkey = 1}, {.key = 9, .sub = 1}, {.key = 9, .pkey = 1}, {.via = 1}};
    int taken = 0;
    for (int i = 0; i < (int)(sizeof x / sizeof *x); i++) taken += path_ok(&x[i]);
    want(!taken, "a path no enemy can have is refused");
    note(E, L2, a, 1, 4000 * MS);   // (this game's own calc posted the first weapon's)
    want(!met(E, L2, b, 1, 4010 * MS, 300 * MS) && !met(E, L2, f, 1, 4010 * MS, 300 * MS) && !met(E, L3, a, 1, 4010 * MS, 300 * MS) && !met(E, L3, b, 1, 4010 * MS, 300 * MS), "another weapon's, or on another stand-in: its replay is made");
    want(met(E, L2, a, 1, 4010 * MS, 300 * MS) && !met(E, L2, a, 1, 4020 * MS, 300 * MS), "the first weapon's: dropped, once");
    note(E, L2, none, 1, 5000 * MS);   // (one whose record was not found)
    want(!met(E, L3, none, 1, 5010 * MS, 300 * MS), "not found, on another stand-in: made");
    want(met(E, L2, none, 1, 5010 * MS, 300 * MS) && !met(E, L2, none, 1, 5020 * MS, 300 * MS), "on the same one: dropped, and the next made");
    note(E, L2, none, 1, 6000 * MS), note(E, L2, a, 1, 6000 * MS);
    want(met(E, L2, a, 1, 6010 * MS, 300 * MS) && met(E, L2, b, 1, 6010 * MS, 300 * MS) && !met(E, L2, f, 1, 6010 * MS, 300 * MS), "found in one game alone: matched after the exact one, once");
    for (int k = 0; k < 2; k++) {   // (two posted here, b's replay not found and first: a's is dropped too, whichever was noted first)
        uint64_t t = (7000 + 1000 * (uint64_t)k) * MS;
        note(E, L2, k ? b : a, 1, t), note(E, L2, k ? a : b, 1, t);
        want(met(E, L2, none, 1, t + 10 * MS, 300 * MS) && met(E, L2, a, 1, t + 10 * MS, 300 * MS) && !met(E, L2, a, 1, t + 10 * MS, 300 * MS) && !met(E, L2, b, 1, t + 10 * MS, 300 * MS), "two hits, one of them not found and first: two dropped, no more");
    }
    for (int own = 0; own < 2; own++) {   // (a found here alone, b there alone)
        uint64_t t = (9000 + 1000 * (uint64_t)own) * MS;
        note(E, L2, a, own, t), note(E, L2, none, own, t);
        want(met(E, L2, none, own, t + 10 * MS, 250 * MS) && met(E, L2, b, own, t + 10 * MS, 250 * MS) && !met(E, L2, a, own, t + 10 * MS, 250 * MS), "two hits, each found in one game alone: both dropped, no more");
    }
    held[0][0] = 0;   // (the first weapon gone from its slot)
    want(!coop_enemy_shot_path(P(&en), P(&p0), &none) && !coop_enemy_shot_proj(P(&en), &a) && !coop_enemy_shot_proj(P(&en), &f), "a weapon no longer held: neither its records nor its fused thing's");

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
