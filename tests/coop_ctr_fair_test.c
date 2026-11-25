// A host test of runtime/coop_ctr.c's fair share ("A fair share for each player") and its one send to everyone, with the
// net layer stubbed: this game is player 1, players 2 and 3 are here, and their packets are made here by hand. It checks
//  1. player 2 streaming more keys than the latest-only slots hold does not push out player 3's (under its floor);
//  2. player 2's reliable messages filling the inbox leave room for player 3's (its floor);
//  3. an unreliable message to everyone goes as one packet to relay id 0, a reliable one once per player.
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
int coop_net_on(void) { return 1; }
int coop_net_id(void) { return 1; }
uint32_t coop_net_session(void) { return 7; }
uint32_t coop_net_presence(int id) { (void)id; return 1; }
int coop_net_live(int id) { return id == 2 || id == 3; }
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

static int fails;
#define CHECK(c, ...) do { if (c) printf("ok   "); else printf("FAIL "), fails++; printf(__VA_ARGS__); putchar('\n'); } while (0)

int main(void) {
    tick();
    from_p(2, 200, 1, 0, 0), from_p(3, 200, 1, 0, 0);   // (both heard: their incarnations)
    tick();
    CoopCtrMsg m;
    while (coop_ctr_recv(&m)) {}
    // 1. Player 3 streams 50 keys, then player 2 streams 1500 more (in batches, each taken in its tick).
    for (uint64_t k = 0; k < 50; k++) from_p(3, 201, 0, 0, 0x3000 + k);
    tick();
    for (int b = 0; b < 3; b++) {
        n_in = h_in = 0;
        for (uint64_t k = 0; k < 500; k++) from_p(2, 201, 0, 0, 0x20000 + (uint64_t)b * 500 + k);
        t_ns += 10000000ull, tick();
    }
    int kept3 = 0;
    uint8_t buf[PAYLOAD];
    for (uint64_t k = 0; k < 50; k++) kept3 += coop_ctr_latest(3, 201, 0x3000 + k, buf, sizeof buf, NULL) > 0;
    CHECK(kept3 == 50, "player 3's 50 streamed keys all kept while player 2 streamed 1500 (%d kept; %d of player 2's in %d slots)", kept3, slot_n[2], SLOTS);
    CHECK(stat_slot_fair > 0 || slot_n[2] + slot_n[3] <= SLOTS, "counted: slots taken from a player over its floor (%u)", stat_slot_fair);
    // 2. Player 2 sends 400 reliable messages (only 64 can be in flight: its window), player 3 sends 10; nothing read yet.
    n_in = h_in = 0;
    for (uint16_t s = 1; s <= 63; s++) from_p(2, 202, 1, s, s);
    tick();
    for (int round = 0; round < 6; round++) {   // (the window slides as the inbox takes them: 4 more windows' worth)
        n_in = h_in = 0;
        for (uint16_t s = 0; s < 64; s++) from_p(2, 202, 1, (uint16_t)(64 + round * 64 + s), 1000 + s);
        tick();
    }
    n_in = h_in = 0;
    for (uint16_t s = 1; s <= 10; s++) from_p(3, 203, 1, s, 3000 + s);
    tick();
    int got2 = 0, got3 = 0;
    while (coop_ctr_recv(&m)) got2 += m.from_id == 2 && m.type == 202, got3 += m.from_id == 3 && m.type == 203;
    CHECK(got3 == 10, "player 3's 10 reliable messages are in the inbox beside player 2's %d (%d)", got2, got3);
    CHECK(got2 < INBOX, "player 2 alone did not fill the inbox (%d of %d)", got2, INBOX);
    // 3. One unreliable message to everyone, and one reliable.
    memset(sends_to, 0, sizeof sends_to);
    uint64_t key = 0x77;
    coop_ctr_send(0, 210, 0, &key, 8);
    CHECK(sends_to[0] == 1 && sends_to[2] == 0 && sends_to[3] == 0, "an unreliable message to everyone: one packet to relay id 0 (%d, %d, %d)", sends_to[0], sends_to[2], sends_to[3]);
    memset(sends_to, 0, sizeof sends_to);
    coop_ctr_send(0, 211, COOP_CTR_RELIABLE, &key, 8);
    CHECK(sends_to[0] == 0 && sends_to[2] == 1 && sends_to[3] == 1, "a reliable one: once per player (%d, %d, %d)", sends_to[0], sends_to[2], sends_to[3]);
    if (fails) printf("%d FAILED\n", fails);
    else printf("all passed\n");
    return fails != 0;
}
