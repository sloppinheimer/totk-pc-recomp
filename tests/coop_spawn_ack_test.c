// A host test of runtime/coop_spawn_sync.c spawn_take, spawn_make, keyed_set, sp_send and sp_acked
// (tests/coop_units_check.py): a SPAWN is answered once it is taken, not when it is refused for now or its enemy here could
// not be given its key, an older word of a key never undoes a newer one, nor a word of its sender's run before anything.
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
static struct { uint32_t key; char name[48]; float pos[3]; int state; uint64_t actor, ns; int from; uint8_t gone; int slot; uint32_t sess, pres; _Alignas(16) uint8_t handle[0x40], link[0x40]; } made[32];
static struct { uint32_t key; uint64_t ns; char name[48]; uint8_t gone; } let_go[64];
static _Atomic uint32_t test_foe_key;
static uint32_t make_look;
static uint64_t now_ns = 10000000000ull;
static uint32_t t_sess = 1, t_pres = 1, t_id;   // (t_id: the id of the actor at the address)
static uint64_t t_there;                        // the address an actor in state 3 is at
static uint64_t t_run = 0xb1, t_me = 0xa1;      // the run in the sender's seat, and this game's
static uint64_t t_own;                          // this game's own enemy at 0 0 0, of the name word() gives, 0 none
static float sender[3];          // the sender's last place here
static int far_off, can_make = 1, live = 1, n_made;
static float made_at[3];
static SpawnPacket out[256];     // what was sent
static int n_out;
void rt_log(const char *f, ...) {}
#define plat_now_ns() now_ns
#define coop_guest_call(...) ((void)0)
static uint32_t t_flags;   // (its +0x28)
static int coop_rd_t(uint64_t a, void *p, int n) {
    memset(p, 0, n);
    if (t_own && a == t_own + COOP_ACTOR_STATE) return *(int32_t *)p = 3, 1;
    if (t_own && a == t_own + COOP_ACTOR_POS) return 1;
    if (t_there && a == t_there + 0x28) return *(uint32_t *)p = t_flags, 1; return t_there && a == t_there + COOP_ACTOR_STATE ? *(int32_t *)p = 3, 1 : 0;
}
#define coop_rd(a, p, n) coop_rd_t(a, p, n)
#define coop_player_actor() 1
static int id_other(uint32_t kept, uint64_t a) { return kept && t_id && kept != t_id; }
#define coop_actor_live(a) live
static void (*t_between)(void);   // what the other thread does while keyed_give fills its entry
static uint32_t name_hash(void) { void (*f)(void) = t_between; t_between = NULL; if (f) f(); return 1; }
#define coop_world_name_hash(a) name_hash()
#define coop_ctr_me() t_me
#define coop_ctr_incarnation(id) t_run
// what spawn_make asks of the rest: one enemy in this game's list (t_own), no Talus, no relation, no mount
typedef struct { const char *name; uint32_t key; uint64_t found; } ArmFind;
static uint64_t arm_find_fn;
#define coop_actors_all(f, u) ((void)0)
#define remake_stale(c, k, n, p) ((void)0)
#define coop_enemy_rel_child(k) 0ull
#define en_is_miasma(n) 0
#define en_talus_arm(n) 0
#define en_talus_body(n) 0
#define arm_held_add(k, n, t) ((void)0)
#define arm_held_release(k) ((void)0)
#define part_of_copy(a) 0
#define coop_mount_copy_rider_of(a) 0
#define coop_world_enemy_n() (t_own ? 1 : 0)
#define coop_world_enemy_at(i) t_own
#define coop_actor_name(a, b, n) (snprintf(b, n, "Animal_Heron_A"), (b))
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
static void made_held_drop(int k, uint64_t a) {}
static int horse_create(Cpu *c, const char *name, const float *pos, const float *rot, uint8_t *handle) {
    if (can_make) n_made++, memcpy(made_at, pos, 12), handle[0] = 1;
    return can_make;
}
#include SRC
static void other_keys(void) { atomic_store(&keyed[0].key, 0x99), atomic_store(&keyed[0].actor, 0x3000); }   // (the actor at 0x3000, under another key)
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what), bad |= !ok; }
static SpawnPacket word(uint32_t key, uint32_t rev, uint32_t kind, float x) {
    SpawnPacket p = {.inc = t_run, .key = key, .to = rev, .kind = kind, .name = "Animal_Heron_A", .pos = {x, 0, 0}};
    return p;
}
static void made_go(void) {   // (the copies asked for so far made and let go of since, their keys with them)
    for (int k = 0; k < 32; k++) if (made[k].state == 1 && made[k].handle[0]) keyed_unreserve(made[k].slot), made[k].slot = 0, made[k].state = 0, made[k].handle[0] = 0;
}
static int take(SpawnPacket p) {   // 1: answered, with its kind, place, revision and run
    int n = n_out;
    spawn_take(NULL, &p, 2), made_go();
    const SpawnPacket *a = &out[n % 256];
    return n_out == n + 1 && a->kind == SPAWN_ACK && a->key == p.key && a->to == p.kind && a->pad == p.to && a->of == p.inc && a->inc == t_me && a->pos[0] == p.pos[0];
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
    SpawnPacket old_gone = word(1, 15, SPAWN_GONE, 0), old_spawn = word(1, 16, SPAWN_KIND, 2800);   // (of this run, late)
    t_run = 0;
    SpawnPacket first = word(1, 1, SPAWN_KIND, 2950), first_gone = word(1, 2, SPAWN_GONE, 0);
    first.inc = first_gone.inc = 0xb2;
    n_out = 0, spawn_take(NULL, &first, 2), spawn_take(NULL, &first_gone, 2);
    want(n_out == 0 && held(1) == 2800, "a run not known yet: its SPAWN and GONE refused, not answered");
    SpawnPacket left = word(50, 17, SPAWN_KIND, 2800);
    left.inc = t_run = 0xb1, take(left), t_run = 0, left.kind = SPAWN_GONE, left.to = 18;
    want(held(50) == 2800 && take(left) && held(50) == -1, "a GONE read after its sender left: taken for what that run made");
    t_run = 0xb2;
    want(take(word(1, 1, SPAWN_KIND, 2950)) && held(1) == 2950, "another run of its game, its count from 1 again: taken");
    n_out = 0, spawn_take(NULL, &old_gone, 2), spawn_take(NULL, &old_spawn, 2);
    want(n_out == 0 && held(1) == 2950, "a GONE and a SPAWN of the run before, late: refused, the new run's stays");
    t_run = 0xb1, spawn_take(NULL, &old_gone, 2), t_run = 0xb2;
    want(n_out == 0 && held(1) == 2950, "... nor is that GONE taken while a late packet has the channel name that run again");
    want(take(word(1, 2, SPAWN_KIND, 2960)) && held(1) == 2960 && take(word(1, 1, SPAWN_GONE, 0)) && held(1) == 2960, "... and the new run's own words still go by their count");
    want(take(word(1, 3, SPAWN_KIND, 2950)) && held(1) == 2950, "... (put back)");
    far_off = 0, can_make = 0, now_ns += 1000000000ull, asleep_tick(NULL, now_ns);
    want(held(1) == 2950, "near a Link now, no slot to make it in: still kept");
    can_make = 1, now_ns += 1000000000ull, asleep_tick(NULL, now_ns), made_go();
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
    keyed_set(0x1000, 0x55);
    live = 0;
    want(!take(word(0x55, 90, SPAWN_KIND, 10)), "an entry whose actor went: not answered");
    live = 1;
    want(take(word(0x55, 90, SPAWN_KIND, 10)), "its enemy here: answered");
    for (uint32_t i = 0; i < REV_IN_N; i++) rev_note(0x1000 + i, 1000 + i, 3, 7);
    rev_note(0x9999, 2000, 3, 7);
    want(rev_cmp(0x1000, 1, 3, 7) == 1 && rev_cmp(0x1001, 1, 3, 7) == -1 && rev_cmp(0x9999, 2000, 3, 7) == 0 && rev_cmp(0x9999, 1, 3, 8) == 1, "a full table: the oldest word's place is taken");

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

    made[4].state = 0, t_there = 0;

    // every entry of the key table taken (one is, by 0x1000)
    now_ns += 2000000000ull;
    for (uint32_t i = 1; i < KEYED_N; i++) keyed_set(0x100000 + i * 0x1000, 0x7000 + i);
    t_own = 0x3000, t_id = 0, n_made = 0;
    want(!take(word(10, 300, SPAWN_KIND, 1)) && !coop_world_spawn_key(t_own) && !n_made, "this game's own one there, no room for its key: not answered, none made");
    want(keyed_give(t_own, 0x7001, 0x101000, 0) && coop_world_spawn_key(t_own) == 0x7001 && !coop_world_spawn_key(0x101000), "a key handed over: in the entry of the one that had it, though full");
    want(keyed_give(0x101000, 0x7001, t_own, 0) && !coop_world_spawn_key(t_own), "... (and back)");
    uint64_t first_a = atomic_load(&keyed[0].actor);
    uint32_t first_k = atomic_load(&keyed[0].key);
    t_between = other_keys;
    want(!keyed_give(t_own, 0x7001, 0x101000, 0) && coop_world_spawn_key(t_own) == 0x99 && coop_world_spawn_key(0x101000) == 0x7001, "the other thread keys it meanwhile: not handed over, the one that had the key keeps it");
    atomic_store(&keyed[0].key, first_k), atomic_store(&keyed[0].actor, first_a);
    want(!take(word(11, 301, SPAWN_KIND, 200)) && !n_made, "none of its own there: no copy asked for that could not be keyed, not answered");
    // one entry free, two copies asked for
    keyed_drop(0x101000), t_own = 0;
    SpawnPacket c1 = word(12, 302, SPAWN_KIND, 200), c2 = word(13, 303, SPAWN_KIND, 300);
    n_out = 0, spawn_take(NULL, &c1, 2), spawn_take(NULL, &c2, 2);
    want(n_made == 1 && n_out == 1 && out[0].key == 12, "one entry free, two copies asked for: the first has it kept, the second is not answered");
    want(!keyed_set(0x7000, 99), "... and no other takes it meanwhile");
    int mk = 0;
    while (made[mk].key != 12 || made[mk].state != 1) mk++;
    want(keyed_give(0x5000, 12, 0, made[mk].slot) && coop_world_spawn_key(0x5000) == 12, "... the first keyed at its claim");
    made[mk].state = 0, made[mk].slot = 0, keyed_drop(0x5000);
    can_make = 0;
    want(!take(word(13, 303, SPAWN_KIND, 300)) && keyed_set(0x7000, 99), "a create refused: its entry is free again");
    can_make = 1, keyed_drop(0x7000), t_own = 0x3000, n_made = 0;
    want(take(word(10, 300, SPAWN_KIND, 1)) && coop_world_spawn_key(t_own) == 10 && !n_made, "the SPAWN sent again, room now: its own one has the key, answered");
    t_own = 0;

    // the sender's side
    SpawnPacket a = word(7, 0, SPAWN_KIND, 1), b = word(7, 0, SPAWN_KIND, 2);
    n_out = 0;
    sp_send(&a), sp_send(&b);
    want(out[0].to && out[1].to == out[0].to + 1, "each word has a higher revision");
    SpawnPacket ack = {.of = t_me, .key = 7, .to = SPAWN_KIND, .kind = SPAWN_ACK, .pad = out[0].to, .pos = {2}};
    sp_acked(&ack, 2);
    want(!sp_out[0].acked, "the answer to the older word: not the newer one's");
    now_ns += 300000000ull, sp_resend();
    want(n_out == 3 && out[2].to == out[1].to && out[2].pos[0] == 2, "sent again under its own revision");
    want(out[0].inc == 0xa1 && out[2].inc == 0xa1, "each names this game's run");
    ack.pad = out[1].to, ack.of = 0xa0, sp_acked(&ack, 2);
    want(!sp_out[0].acked, "an answer to this seat's run before, of the same revision: not its own");
    ack.of = t_me, sp_acked(&ack, 2), sp_resend();
    want(!sp_out[0].used, "its own answer ends it");
    sp_send(&a), n_out = 0;
    for (int i = 0; i < 100; i++) now_ns += 250000000ull, sp_resend();
    want(n_out == 4 && !sp_out[0].used, "never answered: five sends in all, then let go");
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
