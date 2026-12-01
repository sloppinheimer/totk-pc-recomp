// A host test of runtime/coop_ctr.c's fair share ("A fair share for each player") and its one send to everyone, with the
// net layer stubbed: this game is player 1, and the other players' packets are made here by hand. Each case begins a new
// session (a new coop_net_session: everything kept is reset). It checks:
//  1. player 2 streaming more keys than the slots hold does not push out player 3's (under its floor);
//  2. a player first heard once the slots are full takes slots from the player most over its floor (eviction, counted);
//  3. one player alone may use every slot;
//  4. with eight players, each of seven others keeps its streamed keys beside one that streams 1500;
//  5. player 2's reliable messages filling the inbox leave room for player 3's (its floor);
//  6. an unreliable message to everyone goes as one packet to relay id 0, a reliable one once per player (seven).
//  7. what a full inbox held back is handed on at the next tick, with no packet from its sender.
// Build and run (MSYS2 UCRT64 clang): clang -std=gnu11 -I runtime tests/coop_ctr_fair_test.c -o build/coop_ctr_fair_test.exe
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../runtime/coop_ctr.c"

static uint64_t t_ns = 1000000000ull;
uint64_t plat_now_ns(void) { return t_ns; }
uint64_t plat_unix_time_ns(void) { return t_ns; }
uint32_t plat_process_id(void) { return 1234; }
void plat_mutex_lock(PlatMutex *m) { (void)m; }
void plat_mutex_unlock(PlatMutex *m) { (void)m; }
int64_t frame_step_world_us(void) { return (int64_t)(t_ns / 1000); }
uint32_t coop_sess_caps(void) { return 0; }
void rt_log(const char *fmt, ...) { (void)fmt; }
const char *cfg_get(const char *k) { (void)k; return NULL; }
static uint32_t live_mask, session = 7;   // (bit id: player id is here)
int coop_net_on(void) { return 1; }
int coop_net_id(void) { return 1; }
uint32_t coop_net_session(void) { return session; }
uint32_t coop_net_presence(int id) { (void)id; return 1; }
int coop_net_live(int id) { return id >= 1 && id <= COOP_MAX_PLAYERS && (live_mask >> id & 1); }
void coop_net_ctr_drops(uint32_t *o, uint32_t *i) { *o = 0, *i = 0; }

static struct { uint8_t d[COOP_CTR_MAX]; int len, from; } q_in[4096];
static int n_in, h_in, sends_to[COOP_MAX_PLAYERS + 1];
int coop_net_ctr_send(int to, const void *data, int len) { (void)data, (void)len; if (to >= 0 && to <= COOP_MAX_PLAYERS) sends_to[to]++; return 1; }
int coop_net_ctr_take(void *out, int max, int *from) {
    if (h_in >= n_in) return 0;
    int len = q_in[h_in].len < max ? q_in[h_in].len : max;
    memcpy(out, q_in[h_in].d, len), *from = q_in[h_in].from, h_in++;
    return len;
}
static void from_p(int id, int type, int reliable, uint16_t seq, uint64_t key) {
    CtrHdr h;
    memset(&h, 0, sizeof h);
    memcpy(h.magic, "CTR1", 4), h.type = (uint8_t)type, h.flags = reliable ? COOP_CTR_RELIABLE : 0, h.inc = 0x1111111111111111ull * (uint64_t)id, h.seq = seq, h.gen = 1;
    memcpy(q_in[n_in].d, &h, sizeof h), memcpy(q_in[n_in].d + sizeof h, &key, 8), q_in[n_in].len = (int)sizeof h + 8, q_in[n_in++].from = id;
}
static void tick(void) { t_ns += 1000000ull; coop_ctr_tick(); }   // (1 ms a tick: no resends in these few ticks)
static void flush(void) { tick(); n_in = h_in = 0; }
static void new_session(uint32_t live) {   // (everything kept goes; the players in live are heard once each)
    live_mask = live, session++;
    tick();
    for (int id = 2; id <= COOP_MAX_PLAYERS; id++) if (live >> id & 1) from_p(id, 200, 1, 0, 0);
    flush();
    CoopCtrMsg m;
    while (coop_ctr_recv(&m)) {}
}
static void stream(int id, uint64_t base, int n) {   // (n keys of player id, 500 a tick)
    for (int i = 0; i < n; i++) {
        from_p(id, 201, 0, 0, base + (uint64_t)i);
        if (n_in == 500) t_ns += 10000000ull, flush();
    }
    t_ns += 10000000ull, flush();
}
static int kept(int id, uint64_t base, int n) {
    uint8_t buf[PAYLOAD];
    int k = 0;
    for (int i = 0; i < n; i++) k += coop_ctr_latest(id, 201, base + (uint64_t)i, buf, sizeof buf, NULL) > 0;
    return k;
}

static int fails;
#define CHECK(c, ...) do { if (c) printf("ok   "); else printf("FAIL "), fails++; printf(__VA_ARGS__); putchar('\n'); } while (0)

int main(void) {
    // 1. Two others: player 3's 50 keys, then player 2's 1500.
    new_session(1u << 2 | 1u << 3);
    stream(3, 0x3000, 50), stream(2, 0x20000, 1500);
    CHECK(kept(3, 0x3000, 50) == 50, "player 3's 50 keys kept beside player 2's 1500 (%d; player 2 holds %d of %d)", kept(3, 0x3000, 50), slot_n[2], SLOTS);
    // 2. Player 4 first heard with the slots full: its keys come from player 2's, the one most over its floor.
    new_session(1u << 2 | 1u << 3);
    stream(3, 0x3000, 50), stream(2, 0x20000, 1500);
    int n2 = slot_n[2];
    uint32_t fair0 = stat_slot_fair;
    live_mask |= 1u << 4;
    stream(4, 0x4000, 60);
    CHECK(kept(4, 0x4000, 60) == 60 && kept(3, 0x3000, 50) == 50, "player 4, new with the slots full, keeps its 60 keys and player 3 its 50 (%d, %d)", kept(4, 0x4000, 60), kept(3, 0x3000, 50));
    CHECK(slot_n[2] < n2 && stat_slot_fair - fair0 >= 1, "they came from player 2's (held %d, now %d; %u slots taken from a player over its floor)", n2, slot_n[2], stat_slot_fair - fair0);
    // 3. One other alone: every slot is its.
    new_session(1u << 2);
    stream(2, 0x20000, 1500);
    CHECK(slot_n[2] == SLOTS, "player 2 alone holds every slot (%d of %d)", slot_n[2], SLOTS);
    // 4. Eight players: seven others, one streaming 1500.
    uint32_t all = 0;
    for (int id = 2; id <= 8; id++) all |= 1u << id;
    new_session(all);
    for (int id = 3; id <= 8; id++) stream(id, 0x1000u * (uint64_t)id, 60);
    stream(2, 0x20000, 1500);
    int k_all = 0;
    for (int id = 3; id <= 8; id++) k_all += kept(id, 0x1000u * (uint64_t)id, 60);
    CHECK(k_all == 6 * 60, "with eight players, the six quiet ones keep all their keys beside one streaming 1500 (%d of %d; player 2 holds %d)", k_all, 6 * 60, slot_n[2]);
    // 5. The inbox: player 2's reliable messages beside player 3's, nothing read.
    new_session(1u << 2 | 1u << 3);
    for (uint16_t s = 1; s <= 63; s++) from_p(2, 202, 1, s, s);
    flush();
    for (int round = 0; round < 6; round++) {   // (the window slides as the inbox takes them)
        for (uint16_t s = 0; s < 64; s++) from_p(2, 202, 1, (uint16_t)(64 + round * 64 + s), 1000 + s);
        flush();
    }
    for (uint16_t s = 1; s <= 10; s++) from_p(3, 203, 1, s, 3000 + s);
    flush();
    CoopCtrMsg m;
    int got2 = 0, got3 = 0;
    while (coop_ctr_recv(&m)) got2 += m.from_id == 2 && m.type == 202, got3 += m.from_id == 3 && m.type == 203;
    CHECK(got3 == 10 && got2 < INBOX && stat_inbox_fair > 0, "player 3's 10 reliable messages in the inbox beside player 2's %d of %d (%d; held for another's floor %u)", got2, INBOX, got3, stat_inbox_fair);
    // 7. What that full inbox left kept in order is handed on at the next tick, with no packet from its sender.
    flush();
    int got7 = 0;
    while (coop_ctr_recv(&m)) got7 += m.from_id == 2 && m.type == 202;
    CHECK(got7 > 0, "what waited for room is handed on at the next tick, no packet coming (%d of player 2's)", got7);
    // 6. To everyone, with eight players.
    new_session(all);
    memset(sends_to, 0, sizeof sends_to);
    uint64_t key = 0x77;
    coop_ctr_send(0, 210, 0, &key, 8);
    int per = 0;
    for (int id = 2; id <= 8; id++) per += sends_to[id];
    CHECK(sends_to[0] == 1 && per == 0, "an unreliable message to everyone: one packet to relay id 0 (%d, %d to players)", sends_to[0], per);
    memset(sends_to, 0, sizeof sends_to);
    coop_ctr_send(0, 211, COOP_CTR_RELIABLE, &key, 8);
    per = 0;
    for (int id = 2; id <= 8; id++) per += sends_to[id] == 1;
    CHECK(sends_to[0] == 0 && per == 7, "a reliable one to everyone: once per player (%d to id 0, %d of 7 players once)", sends_to[0], per);
    if (fails) printf("%d FAILED\n", fails);
    else printf("all passed\n");
    return fails != 0;
}
