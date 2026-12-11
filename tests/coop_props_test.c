// A host test of runtime/coop_players.c "Two games and one placed thing" and coop_game.c coop_link_lifts, taken out of it by name
// (tests/coop_units_check.py): of two games that state one thing the one in which it moves has it; a thing at rest is let go of for
// the Link beside it alone; one whose mover's game has no word of it any more is stated by the game that still has it; and what a
// Link's hands hold is found where the game keeps it.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { float pos[3]; } NetState;
#define PROPS_N 4
#define COOP_ACTOR_POS 0x40
static struct { uint64_t actor; uint32_t key, id, gen; int seen, moved, born, made, touched, far, adopted, clash, clash_last, near_me, said, loot, drop, said_why, fuse_wait; float last[3]; char name[48]; } props[PROPS_N];
static struct { uint64_t actor; uint32_t gen; int until; } driven[64];
static struct { uint32_t key, gen; uint64_t actor; char name[48]; float pos[3], q[4], rep[3]; int last, from, rep_from, changed, rest; } key_found[4];
static int prop_tick = 1000, my_id = 1, body = 2, heard = 1;
static float others = 1e6f, sender_near;
static uint8_t link[0x400], thing[0x400], comps[0x400], lifter[0x400], ref[0x100];
int coop_rd(uint64_t a, void *o, int n) { if (a < 0x10000) return 0; memcpy(o, (void *)(uintptr_t)a, (size_t)n); return 1; }
uint64_t coop_rd_ptr(uint64_t a) { uint64_t v = 0; coop_rd(a, &v, 8); return v; }
static uint64_t coop_actor_comps(uint64_t a) { return a ? coop_rd_ptr(a + 0x228) : 0; }   // (as coop_game.h)
static uint64_t coop_link_actor(uint64_t l) {   // (as coop_game.c)
    uint64_t r = l ? coop_rd_ptr(l + 8) : 0;
    uint32_t id = ~0u, rid = 0;
    return r && coop_rd(l + 0x10, &id, 4) && id != ~0u && coop_rd(r + 0x48, &rid, 4) && rid == id ? coop_rd_ptr(r + 0x40) : 0;
}
uint64_t coop_player_actor(void) { return (uint64_t)(uintptr_t)link; }
int coop_net_id(void) { return my_id; }
int coop_net_remote(int id, NetState *s, uint64_t *age) { (void)id, (void)s; *age = heard ? 0 : 5000000000ull; return 1; }
static uint32_t coop_actor_id(uint64_t a) { (void)a; return 7; }
static int prop_is(int e, uint64_t a) { return a && props[e].actor == a && props[e].gen == coop_actor_id(a); }
static uint64_t coop_main_body(uint64_t a) { return a; }
int coop_body_type(uint64_t b) { (void)b; return body; }
static int put_item(const char *n) { return !strncmp(n, "Item_", 5); }
static int tree_whole(const char *n) { return !strncmp(n, "Obj_Tree", 8); }
static int prop_skip_base(const char *n) { (void)n; return 0; }
static int fuse_busy(uint64_t a) { (void)a; return 0; }
static float near2_net(const float *q) { (void)q; return others; }
static int coop_players_near_sender(int from, const float p[3], float m) { (void)from, (void)p, (void)m; return sender_near > 0; }
int coop_actor_placed(uint64_t a) { (void)a; return 1; }
int coop_enemy_holds(uint64_t a) { (void)a; return 0; }
void rt_log(const char *f, ...) { (void)f; }
#ifndef OLD
#include SRC
#else
static int key_reported(int k, int f, const float p[3]) { return 0; }
static int key_yields(uint64_t a, int t, int from) { return !(my_id < from); }
static int key_rests(int k, uint64_t a, const float p[3]) { return 0; }
static void key_adopt(int k) {}
static uint64_t coop_link_lifts(void) {
    int32_t serial = -1, have = 0;
    uint64_t h = (uint64_t)(uintptr_t)lifter + 0xc8, r = coop_rd_ptr(h + 8);
    if (!r || !coop_rd(h + 0x10, &serial, 4) || serial == -1 || !coop_rd(r + 0x48, &have, 4) || have != serial) return 0;
    return coop_rd_ptr(r + 0x40);
}
#endif
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static void put64(uint8_t *at, uint64_t v) { memcpy(at, &v, 8); }
int main(void) {
    uint64_t a = (uint64_t)(uintptr_t)thing;
    float p[3] = {10, 0, 0}, q[3] = {10, 0, 0.5f};
    key_found[0].actor = a, key_found[0].gen = 7, key_found[0].from = 2, strcpy(key_found[0].name, "Barrel"), key_found[0].key = 5;
    memcpy(thing + COOP_ACTOR_POS, p, 12);
#ifndef KEY_S
#define KEY_S 60
#endif
    props[0].actor = a, props[0].gen = 7, props[0].touched = 1, props[0].moved = 500;
    want(!key_reported(0, 2, p), "first told: at rest");
    prop_tick += 1;
    want(key_reported(0, 2, q), "its place changed: it moves there");
    want(key_yields(a, 1, 2), "this game's player 1 moved it and left it, player 2 lifts it: theirs now");
    props[0].touched = 1, props[0].moved = prop_tick - 5;
    want(!key_yields(a, 1, 2), "both move it: the lower number");
    my_id = 2;
    want(!key_yields(a, 0, 1), "it moves here, at rest there: this game's, its number the higher");
    props[0].moved = 500;
    want(!key_yields(a, 0, 1), "at rest in both: the other's number is lower, and may have kept it for this player: not at once");
    int yields = 0;
    for (int i = 0; i < KEY_S; i++) prop_tick++, yields = key_yields(a, 0, 1);
    want(yields, "... after a second the lower number has it");
    props[0].touched = 1, props[0].moved = prop_tick - 5 * KEY_S, props[0].adopted = prop_tick - 30, my_id = 1;
    want(key_yields(a, 0, 2), "kept here in a stall of its mover's, who states it again: theirs, the higher number too");
    props[0].touched = 1, props[0].adopted = prop_tick - 20 * KEY_S, props[0].moved = prop_tick - 5 * KEY_S;
    want(!key_yields(a, 0, 2), "kept for long: this game's as any");
    my_id = 2, props[0].adopted = 0;
    props[0].actor = 0;
    prop_tick += 2 * KEY_S;
    memcpy(link + COOP_ACTOR_POS, p, 12);
    key_reported(0, 2, p);
    want(!key_rests(0, a, p), "at rest there for a moment: held");
    prop_tick += 301;
    want(!key_reported(0, 2, p) && key_rests(0, a, p), "at rest for long, this Link beside it: let go, so it can be pushed");
    others = 4;
    want(!key_rests(0, a, p), "the other Link beside it too: held");
    others = 1e6f, body = 1;
    want(!key_rests(0, a, p), "a door's body: held");
    body = 2;
    float far[3] = {11, 0, 0};
    want(!key_rests(0, a, far), "a metre off where it is told: held");
    key_found[0].last = 9, sender_near = 1;
    key_adopt(0);
    want(!props[0].touched || !props[0].actor, "its mover stands by it: not taken (picked up, broken: told otherwise)");
    key_found[0].last = 9, sender_near = 0;
    key_adopt(0);
    want(props[0].actor == a && props[0].touched && props[0].key == 5 && !key_found[0].last, "its mover went away: stated from here");
    memset(props, 0, sizeof props), key_found[0].last = 9, sender_near = 1, heard = 0;
    key_adopt(0);
    want(props[0].actor == a && props[0].touched, "its mover loads a save beside it: stated from here");
    memset(props, 0, sizeof props), heard = 1, sender_near = 0, strcpy(key_found[0].name, "Item_Fruit_A");
    key_adopt(0);
    want(!props[0].actor, "an apple: each player's own");
    // The lifter's held actor: the ActorLink main+0x43da30 is given with lifter + 0xc8 (its reference at +0x10 of that, its id at +0x18).
    int32_t two = 2, id = 77;
    put64(link + 0x228, (uint64_t)(uintptr_t)comps), put64(comps + 0x308, (uint64_t)(uintptr_t)lifter);
    memcpy(lifter + 0x98, &two, 4), put64(lifter + 0xc8 + 0x10, (uint64_t)(uintptr_t)ref), memcpy(lifter + 0xc8 + 0x18, &id, 4);
    put64(ref + 0x40, a), memcpy(ref + 0x48, &id, 4);
    want(coop_link_lifts() == a, "what this Link's hands hold");
    id = 78, memcpy(ref + 0x48, &id, 4);
    want(coop_link_lifts() == 0, "another actor in that reference's place: nothing");
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
