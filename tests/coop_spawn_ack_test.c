// A host test of runtime/coop_spawn_sync.c spawn_take, sp_send and sp_acked (tests/coop_units_check.py): a SPAWN is
// answered once it is taken, not when it is refused for now, and an older word of a key never undoes a newer one.
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "coop_game.h"
#include "coop_math.h"
#include "coop_net.h"
#include "coop_spawn_sync.h"
#include "coop_state.h"
#define KEYED_N 128
static struct { _Atomic uint64_t actor; _Atomic uint32_t key; uint32_t nh; _Atomic uint32_t id, used; } keyed[KEYED_N];
static struct { uint32_t key; char name[48]; float pos[3]; int state; uint64_t actor, ns; int from; uint8_t gone; _Alignas(16) uint8_t link[0x40]; } made[32];
static struct { uint32_t key; uint64_t ns; char name[48]; uint8_t gone; } let_go[64];
static _Atomic uint32_t test_foe_key;
static uint32_t make_look;
static uint64_t now_ns = 10000000000ull;
static uint32_t t_sess = 1, t_pres = 1, t_id;   // (t_id: the id of the actor at the address)
static uint64_t t_there;                        // the address an actor in state 3 is at
static float sender[3];          // the sender's last place here
static int far_off, can_make = 1, live = 1, n_made;
static float made_at[3];
static SpawnPacket out[256];     // what was sent
static int n_out;
void rt_log(const char *f, ...) {}
#define plat_now_ns() now_ns
#define coop_guest_call(...) ((void)0)
static uint32_t t_flags;   // (its +0x28)
static int coop_rd_t(uint64_t a, void *p, int n) { memset(p, 0, n); if (t_there && a == t_there + 0x28) return *(uint32_t *)p = t_flags, 1; return t_there && a == t_there + COOP_ACTOR_STATE ? *(int32_t *)p = 3, 1 : 0; }
#define coop_rd(a, p, n) coop_rd_t(a, p, n)
#define coop_player_actor() 1
static int id_other(uint32_t kept, uint64_t a) { return kept && t_id && kept != t_id; }
#define coop_actor_live(a) live
#define coop_world_spawn_key(a) (live ? 0x55u : 0u)
#define coop_enemy_spawn_synced(n) 1
#define coop_net_session() t_sess
#define coop_net_presence(id) t_pres
#define coop_net_hit_send(p, n) (out[n_out++ % 256] = *(const SpawnPacket *)(p))
#define coop_net_players(ids, names, n) ((ids)[0] = 2, 1)
#define look_keep(k, l) ((void)0)
#define made_link_say(k, w) ((void)0)
#define asleep_far(sp, from) far_off
static int remote(NetState *st, uint64_t *age) { memset(st, 0, sizeof *st), memcpy(st->pos, sender, 12), *age = 0; return 1; }
#define coop_net_remote(id, st, age) remote(st, age)
static int entry_drop(_Atomic uint64_t *actor, _Atomic uint32_t *used, uint64_t a) { return 0; }
static void made_held_drop(int k, uint64_t a) {}
static int spawn_make(Cpu *c, uint32_t key, const char *name, const float pos[3], const float rot[9], int from, const char *why, int remake) {
    if (can_make) n_made++, memcpy(made_at, pos, 12);
    return can_make;
}
#include SRC
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what), bad |= !ok; }
static SpawnPacket word(uint32_t key, uint32_t rev, uint32_t kind, float x) {
    SpawnPacket p = {.key = key, .to = rev, .kind = kind, .name = "Animal_Heron_A", .pos = {x, 0, 0}};
    return p;
}
static int take(SpawnPacket p) {   // 1: answered, with its kind, place and revision
    int n = n_out;
    spawn_take(NULL, &p, 2);
    const SpawnPacket *a = &out[n % 256];
    return n_out == n + 1 && a->kind == SPAWN_ACK && a->key == p.key && a->to == p.kind && a->pad == p.to && a->pos[0] == p.pos[0];
}
static float held(uint32_t key) {   // the place it is kept for later at, -1 none
    for (int k = 0; k < ASLEEP_N; k++) if (asleep[k].used && asleep[k].sp.key == key) return asleep[k].sp.pos[0];
    return -1;
}
int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    far_off = 1;
    want(take(word(1, 10, SPAWN_KIND, 100)) && held(1) == 100, "kept for later: answered");
    want(!take(word(1, 12, SPAWN_KIND, 2800)) && held(1) == 100, "2.8 km from its sender's place here (a warp): refused for now, not answered");
    sender[0] = 2800;
    want(take(word(1, 12, SPAWN_KIND, 2800)) && held(1) == 2800, "... sent again once that place is known: kept at the new place, answered");
    sender[0] = 0;
    want(take(word(1, 10, SPAWN_KIND, 100)) && held(1) == 2800, "the older SPAWN late: answered, the new place stays");
    want(take(word(1, 12, SPAWN_KIND, 2800)), "the same again: answered, wherever its sender is");
    want(take(word(1, 11, SPAWN_GONE, 0)) && held(1) == 2800, "an older GONE: answered, nothing let go of");
    want(take(word(1, 13, SPAWN_GONE, 0)) && held(1) == -1, "a newer GONE: let go of");
    sender[0] = 2800;
    want(take(word(1, 12, SPAWN_KIND, 2800)) && held(1) == -1, "the SPAWN before that GONE, late: not kept again");
    want(take(word(1, 14, SPAWN_KIND, 2800)) && held(1) == 2800, "made again after its GONE: taken");
    t_pres++;
    want(take(word(1, 12, SPAWN_KIND, 2850)) && held(1) == 2800, "its presence changed (its first STATE): the older one still is");
    want(take(word(1, 0x80000000u, SPAWN_KIND, 2900)) && held(1) == 2900, "another run of its game, its count elsewhere: taken");
    want(take(word(1, 0x100, SPAWN_KIND, 2950)) && held(1) == 2950, "... and one whose count is far below: taken");
    far_off = 0, can_make = 0, now_ns += 1000000000ull, asleep_tick(NULL, now_ns);
    want(held(1) == 2950, "near a Link now, no slot to make it in: still kept");
    can_make = 1, now_ns += 1000000000ull, asleep_tick(NULL, now_ns);
    want(held(1) == -1 && n_made == 1 && made_at[0] == 2950, "... made there once there is one");

    far_off = 0, sender[0] = 0;
    can_make = 0;
    want(!take(word(2, 20, SPAWN_KIND, 10)), "no slot to make it in: not answered");
    can_make = 1, n_made = 0;
    want(take(word(2, 20, SPAWN_KIND, 10)) && n_made == 1, "... sent again: made, answered");
    want(take(word(2, 19, SPAWN_KIND, 50)) && n_made == 1 && made_at[0] == 10, "an older place near a Link: not made");
    want(take(word(3, 0, SPAWN_KIND, 10)) && take(word(3, 0, SPAWN_KIND, 20)) && made_at[0] == 20, "without a revision: taken as it comes");
    now_ns += 2000000000ull;
    int n = 0;
    for (int i = 0; i < 40; i++) n += take(word(100 + i, 30 + i, SPAWN_KIND, 10));
    want(n == 32 && !take(word(139, 69, SPAWN_KIND, 10)), "past 32 in a second: not answered");
    now_ns += 2000000000ull;
    want(take(word(139, 69, SPAWN_KIND, 10)), "... answered when sent again after it");
    SpawnPacket nan = word(4, 80, SPAWN_KIND, NAN);
    n = n_out, spawn_take(NULL, &nan, 2);
    want(n_out == n, "a place that is no number: refused, not answered");
    keyed[0].key = 0x55, atomic_store(&keyed[0].actor, 0x1000);
    live = 0;
    want(!take(word(0x55, 90, SPAWN_KIND, 10)), "an entry whose actor went: not answered");
    live = 1;
    want(take(word(0x55, 90, SPAWN_KIND, 10)), "its enemy here: answered");
    for (uint32_t i = 0; i < REV_IN_N; i++) rev_note(0x1000 + i, 1000 + i, 3);
    rev_note(0x9999, 2000, 3);
    want(rev_cmp(0x1000, 1, 3) == 1 && rev_cmp(0x1001, 1, 3) == -1 && rev_cmp(0x9999, 2000, 3) == 0, "a full table: the oldest word's place is taken");

    // a place held for later, and a newer SPAWN of its key near a Link
    far_off = 1, take(word(9, 200, SPAWN_KIND, 10)), far_off = 0, can_make = 0;
    want(!take(word(9, 201, SPAWN_KIND, 40)) && held(9) == 10, "no slot for the newer one: the held one stays, not answered");
    can_make = 1;
    want(take(word(9, 201, SPAWN_KIND, 40)) && held(9) == -1 && made_at[0] == 40, "... made when sent again: the held one let go of");
    // a copy being made whose GONE came
    made[4].state = 1, made[4].key = 8, made[4].from = 2, made[4].gone = 1;
    n = n_out;
    SpawnPacket w3 = word(8, 5, SPAWN_KIND, 10), badw = word(8, 100, SPAWN_KIND, NAN), off = word(8, 100, SPAWN_KIND, 9000);
    spawn_take(NULL, &w3, 3), spawn_take(NULL, &badw, 2), spawn_take(NULL, &off, 2);
    want(made[4].gone && n_out == n, "another player's SPAWN, one with no number, one too far: still to be deleted, none answered");
    want(take(word(8, 100, SPAWN_KIND, 10)) && !made[4].gone, "its maker's SPAWN taken: kept");
    // a copy that went, another actor at its address
    made[4].state = 2, made[4].actor = t_there = 0x2000, memcpy(made[4].link + 0x10, &(uint32_t){77}, 4);
    t_id = 77;
    want(made_here(4, 8), "the copy its claim's link names: here");
    t_flags = 1u << 17;
    want(!made_here(4, 8), "... its delete taken, still in state 3: not here");
    t_flags = 0, t_id = 78;
    want(!made_here(4, 8), "another actor at its address: not it");

    // the sender's side
    SpawnPacket a = word(7, 0, SPAWN_KIND, 1), b = word(7, 0, SPAWN_KIND, 2);
    n_out = 0;
    sp_send(&a), sp_send(&b);
    want(out[0].to && out[1].to == out[0].to + 1, "each word has a higher revision");
    SpawnPacket ack = {.key = 7, .to = SPAWN_KIND, .kind = SPAWN_ACK, .pad = out[0].to, .pos = {2}};
    sp_acked(&ack, 2);
    want(!sp_out[0].acked, "the answer to the older word: not the newer one's");
    now_ns += 300000000ull, sp_resend();
    want(n_out == 3 && out[2].to == out[1].to && out[2].pos[0] == 2, "sent again under its own revision");
    ack.pad = out[1].to, sp_acked(&ack, 2), sp_resend();
    want(!sp_out[0].used, "its own answer ends it");
    sp_send(&a), n_out = 0;
    for (int i = 0; i < 100; i++) now_ns += 250000000ull, sp_resend();
    want(n_out == 4 && !sp_out[0].used, "never answered: five sends in all, then let go");
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
