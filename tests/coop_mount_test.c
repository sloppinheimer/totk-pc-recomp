// A host test of runtime/coop_mount.c's MOUNT of an enemy rider over a lossy channel (tests/coop_units_check.py): the
// owner's coop_mount_owner and the copy's mount_take_in, taken out by name, with the game and the net stubbed. Entry 0 is
// the owner's, entry 1 the same enemy as the copy's game has it. A lost "rides nothing" must be said again, and a late one
// must not take the copy off, nor one read first after a change of owner.
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { int x; } Cpu;
typedef struct { uint64_t a; uint32_t b, zero; } Enid;
typedef struct { int used, cell, kind; uint64_t actor; uint32_t epoch; Enid id; char name[24]; } En;
#define EN_N 4
#define EN_MAP_N 4
#define SEC 1000000000ull
#define GAIT_N 12
#define KIND_HORSE 200
#define KIND_ANIMAL 201
#define COOP_MAX_PLAYERS 8
#define ENM_MOUNT 70
// (as runtime/coop_mount.c lays it out)
typedef struct {
    uint64_t key; Enid id; uint32_t epoch;
    uint8_t rider, rseat, rtype, ngait;
    float roff[3];
    uint16_t sunit, sbone;
    int16_t rq[4];
    float gait[GAIT_N];
    uint32_t tack[3];
    uint32_t serial;
    Enid ride; uint8_t ride_seat, ride_type, pad[2];
} MMount;
typedef struct { _Atomic uint32_t seq; MMount m; uint64_t ride_actor; uint8_t on; } MCell;
static MCell mc[EN_MAP_N];
static En en_tab[EN_N];
static MMount mt[EN_N];
static uint8_t mt_have[EN_N], mt_sent_ride[EN_N], mt_fresh[EN_N];
static uint64_t mt_ns[EN_N];
static _Atomic uint32_t n_fresh_sent, mring_n[EN_N];
static _Atomic uint32_t n_forget_ride;
static uint64_t now_ns = 100 * SEC, rides_on, copy_seat;   // (copy_seat: what the copy, actor 101, sits on in its game)
static int rider_unread;             // (the copy's rider cannot be read for now)
static int n_sent, lose, has_slot;   // lose: the sends still to be lost
static MMount slot, last;            // the copy's latest-only slot, and the owner's last send
static uint64_t slot_ns;
static int enid_eq(Enid x, Enid y) { return x.a == y.a && x.b == y.b; }
static uint64_t en_now(void) { return now_ns; }
static void tnames_seed(void) {}
static int kind_is_mount(int k) { return k == KIND_HORSE || k == KIND_ANIMAL; }
static int seatable_enemy(const char *n) { return !strncmp(n, "Enemy_Lynel", 11); }
static uint64_t coop_rider_of(uint64_t a) { return a; }
static void coop_an_forget(int i) { (void)i; }
static uint64_t coop_rider_mount(uint64_t r, uint32_t *s, uint32_t *t) { if (r == 101) return rider_unread ? 0 : copy_seat; if (rides_on) *s = 0, *t = 1; return rides_on; }
static uint64_t en_state_key(Enid id) { return id.a; }
static int16_t en_of_actor(uint64_t a) { return a == 300 ? 2 : -1; }   // (300: the horse, entry 2; 900: a Yiga's vehicle, no entry)
static En *en_find(Enid id) { return id.a == en_tab[2].id.a ? &en_tab[2] : NULL; }
static void en_pose_of(uint64_t a, float *p) { (void)a; memset(p, 0, 28); }
static uint8_t sitter_of(uint64_t a, float *o, const float *p) { (void)a, (void)o, (void)p; return 0; }
static void lynel_rodeo(Cpu *c, const En *e, uint8_t r) { (void)c, (void)e, (void)r; }
static int coop_net_id(void) { return 1; }
static uint64_t coop_player_actor(void) { return 0; }
static int seat_rel(uint64_t l, uint64_t a, uint16_t *u, uint16_t *b, float *o, int16_t *q) { (void)l, (void)a, (void)u, (void)b, (void)o, (void)q; return 0; }
static const char *const *gait_names(int k, const char *n, int *c) { (void)k, (void)n; *c = 0; return NULL; }
static int coop_mount_gait_read(Cpu *c, uint64_t a, const char *n, float *g) { (void)c, (void)a, (void)n, (void)g; return 0; }
static int horse_own(const En *e) { (void)e; return 0; }
static void tack_read(uint64_t a, uint32_t *t) { (void)a; memset(t, 0, 12); }
static void coop_an_mount_sent(uint32_t n) { (void)n; }
static void mring_put(int i, const En *e, const MMount *m) { (void)i, (void)e, (void)m; }
static void arrive(const MMount *m) { slot = *m, slot_ns = now_ns, has_slot = 1; }   // (as coop_ctr.c: the last to come stands)
static int coop_ctr_send(int to, int t, int f, const void *d, int n) { (void)to, (void)t, (void)f; memcpy(&last, d, (size_t)n), n_sent++; if (lose) lose--; else arrive(&last); return 1; }
static uint64_t peer_inc = 7;
static uint64_t coop_ctr_incarnation(int id) { (void)id; return peer_inc; }
static int coop_ctr_latest(int from, int t, uint64_t k, void *o, int max, uint64_t *age) { (void)from, (void)t, (void)k, (void)max; if (!has_slot) return 0; memcpy(o, &slot, sizeof slot), *age = now_ns - slot_ns; return (int)sizeof slot; }
#define rt_log(...) ((void)0)
#include SRC
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static int seated(void) { return mc[1].on && (mc[1].m.ride.a || (mc[1].m.pad[1] & MOUNT_RIDES_UNSYNCED)); }
// (the copy's phase 0 and its pre-calc, coop_mount_precalc_ride: told that its owner's rides nothing it gets off, and a Yiga's
// vehicle is not mounted again)
static void take(void) { mount_take_in(&en_tab[1], 1); if (mc[1].on && !seated()) copy_seat = 0; }
static void frames(int n) { static Cpu c; while (n--) now_ns += SEC / 60, coop_mount_owner(&c, &en_tab[0], 1), take(); }
static void fresh(uint64_t id) {   // another enemy in both entries, its owner new (coop_mount_forget)
    for (int i = 0; i < 2; i++) en_tab[i] = (En){ .used = 1, .cell = i, .actor = 100 + (uint64_t)i, .epoch = 1, .id = {id, 1}, .name = "Enemy_Assassin" }, coop_mount_forget(i, i);
    copy_seat = 0, has_slot = 0, lose = 0, rides_on = 0, n_sent = 0;
}
static void dismount(uint64_t on, uint64_t id, const char *who) {
    char s[160];
    fresh(id), rides_on = on, frames(30);
    snprintf(s, sizeof s, "%s: the copy is told it rides", who), want(seated(), s);
    rides_on = 0, lose = 1, frames(10);
    snprintf(s, sizeof s, "%s: its get-off lost once reaches the copy in 10 frames", who), want(!seated(), s);
    rides_on = on, frames(30), rides_on = 0, lose = 6, frames(60);
    snprintf(s, sizeof s, "%s: all the quick ones lost, the copy still has it riding", who), want(seated(), s);
    frames(90);
    snprintf(s, sizeof s, "%s: two refreshes tell it", who), want(!seated(), s);
    n_sent = 0, frames(600);
    snprintf(s, sizeof s, "%s: at rest about one a second (%d in 10 s)", who, n_sent), want(n_sent >= 9 && n_sent <= 10, s);
}
int main(void) {
    en_tab[2] = (En){ .used = 1, .cell = 2, .actor = 300, .epoch = 1, .id = {55, 1}, .name = "GameRomHorse00" };
    want(sizeof(MMount) == 144, "the message is the size it was before the serial");
    dismount(900, 11, "on its own vehicle");
    dismount(300, 12, "on a horse");
    fresh(13), lose = 1, frames(30);
    want(mc[1].on && !seated(), "a new owner's first word lost, the copy hears it rides nothing");
    frames(420), n_sent = 0, frames(600);
    want(!n_sent, "one that never rode says no more after that");
    // late packets
    fresh(14), rides_on = 900, frames(5), rides_on = 0, frames(1);
    MMount off = last;
    rides_on = 900, frames(5);
    arrive(&off), mount_take_in(&en_tab[1], 1);
    want(seated(), "a 'rides nothing' come after a newer 'rides' leaves the copy seated");
    for (int k = 0; k < 200; k++) now_ns += SEC / 60, slot_ns = now_ns - SEC, mount_take_in(&en_tab[1], 1);
    want(seated(), "nor is it taken by being read again for 3 s");
    frames(5), rides_on = 0, lose = 1, frames(1), off = last, rides_on = 900, lose = 1, frames(1);
    MMount on = last;
    arrive(&on), arrive(&off), mount_take_in(&en_tab[1], 1);
    want(seated(), "nor one that came over a newer 'rides' before either was read");
    frames(5), on = last, rides_on = 0, frames(10), arrive(&on), mount_take_in(&en_tab[1], 1);
    want(!seated(), "a late 'rides' does not seat it again");
    // the owner's game started again: its count begins anew
    on.serial = 1, peer_inc = 8, arrive(&on), mount_take_in(&en_tab[1], 1);
    want(seated(), "a game started again is heard, its count at 1");
    // a later owner that heard only the get-off
    fresh(15), rides_on = 900, frames(5), rides_on = 0, frames(60);
    MMount told = last;
    fresh(15), memset(rode, 0, sizeof rode), arrive(&told), mount_take_in(&en_tab[1], 1);
    rode[0] = rode[1], has_slot = 0, mc[1].on = 0, lose = 6, frames(90);
    want(mc[1].on && !seated(), "a later owner that heard only the get-off says it again, its first six lost");
    fresh(16), frames(420), n_sent = 0, frames(600);
    want(!n_sent, "another enemy in the same slot is not taken for it");
    // a change of owner, the copy left seated until its new owner says: rode, as this game heard it ride before; heard 0, it did not
    for (int heard = 1; heard >= 0; heard--) {
        const char *k = heard ? "heard riding before" : "never heard riding";
        char s[160];
        fresh(17 + (uint64_t)heard), rides_on = 900, copy_seat = 900, frames(5);
        coop_mount_forget(0, 0), coop_mount_forget(1, 1), has_slot = 0;
        if (!heard) memset(rode, 0, sizeof rode);
        rides_on = 0, lose = 1, frames(1), off = last, rides_on = 900, lose = 1, frames(1), on = last;
        arrive(&off), take();
        snprintf(s, sizeof s, "a new owner's stale 'rides nothing' read first, %s: the copy stays seated", k), want(copy_seat == 900, s);
        for (int j = 0; j < 100; j++) now_ns += SEC / 60, take();
        snprintf(s, sizeof s, "and read again for 1.7 s, %s: still seated", k), want(copy_seat == 900, s);
        arrive(&on), take(), arrive(&off), take();
        snprintf(s, sizeof s, "its 'rides' heard, then the stale one again, %s: seated", k), want(copy_seat == 900 && seated(), s);
        frames(5), rides_on = 0, frames(10);
        snprintf(s, sizeof s, "its real get-off after that, %s: the copy gets off", k), want(!copy_seat && !seated(), s);
        // (its get-off before its new owner's first word: that one is told again)
        fresh(19 + (uint64_t)heard), rides_on = 900, copy_seat = 900, frames(5);
        coop_mount_forget(0, 0), coop_mount_forget(1, 1), has_slot = 0;
        if (!heard) memset(rode, 0, sizeof rode);
        rides_on = 0, lose = 2, frames(20);
        snprintf(s, sizeof s, "a real get-off as a new owner's first word, two lost, %s: the copy gets off", k), want(mc[1].on && !copy_seat && !seated(), s);
    }
    // the copy sits, but neither game heard it ride: all the new owner's quick ones lost but the last
    fresh(22), copy_seat = 900, lose = 5, frames(21);
    want(copy_seat == 900 && has_slot, "a new owner that never heard it ride, its sixth get-off the first to come: not yet off");
    frames(70);
    want(!copy_seat && mc[1].on, "and the next takes it off");
    // one held, then the rider unread for a moment; and one with no count
    fresh(23), copy_seat = 900, frames(1);
    rider_unread = 1, take(), rider_unread = 0, take();
    want(copy_seat == 900 && !mc[1].on, "a held get-off read again while the rider cannot be read: still held");
    off = last, off.serial = 0, arrive(&off), take();
    want(copy_seat == 900 && !mc[1].on, "a get-off with no count: not taken");
    frames(10);
    want(!copy_seat, "and the owner's next one is");
    // two that came in the wrong order are not two in a row
    fresh(21), rides_on = 900, copy_seat = 900, frames(5);
    coop_mount_forget(0, 0), coop_mount_forget(1, 1), has_slot = 0;
    rides_on = 0, lose = 2, frames(1), off = last, frames(4);
    MMount off2 = last;
    want(off2.serial > off.serial, "(two get-offs of the new owner's)");
    arrive(&off2), take(), arrive(&off), take();
    want(copy_seat == 900, "the older of two get-offs read second: not yet off");
    return bad;
}
