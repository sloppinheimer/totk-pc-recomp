// A host test of runtime/coop_ctr.c's stream generation ("Streams started again"), with the net layer stubbed: this
// game is player 1, and player 2's packets are made here by hand. It checks that
//  1. a player that starts its streams again (a greater generation) has this game's start again too: its message 0 is
//     handed on, the readers hear it leave and come back, and a packet of its old generation is dropped;
//  2. a player this game lets go of (6 s silent) and hears again under its old generation has its packets dropped
//     until it goes by this game's greater one, and this game's packets to it carry that one;
//  3. a new incarnation on that id is taken at its own generation: its first packets are handed on, not dropped.
// Build and run (MSYS2 UCRT64 clang): clang -std=gnu11 -I runtime tests/coop_ctr_gen_test.c -o build/coop_ctr_gen_test.exe
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../runtime/coop_ctr.c"

// ---- stubs ---------------------------------------------------------------------------------------------------------
static uint64_t t_ns = 1000000000ull;
uint64_t plat_now_ns(void) { return t_ns; }
uint64_t plat_unix_time_ns(void) { return t_ns; }
uint32_t plat_process_id(void) { return 1234; }
void plat_mutex_lock(PlatMutex *m) { (void)m; }
void plat_mutex_unlock(PlatMutex *m) { (void)m; }
int64_t frame_step_world_us(void) { return (int64_t)(t_ns / 1000); }
uint32_t coop_sess_caps(void) { return 0; }
void rt_log(const char *fmt, ...) { va_list a; va_start(a, fmt); printf("  log: "); vprintf(fmt, a); printf("\n"); va_end(a); }
const char *cfg_get(const char *k) { (void)k; return NULL; }

static int live2 = 1;
static uint32_t pres2 = 1;
int coop_net_on(void) { return 1; }
int coop_net_id(void) { return 1; }
uint32_t coop_net_session(void) { return 7; }
uint32_t coop_net_presence(int id) { return id == 2 ? pres2 : 0; }
int coop_net_live(int id) { return id == 2 && live2; }
void coop_net_ctr_drops(uint32_t *o, uint32_t *i) { *o = 0, *i = 0; }

static struct { uint8_t d[COOP_CTR_MAX]; int len; } q_in[256], q_out[512];
static int n_in, h_in, n_out;
int coop_net_ctr_send(int to, const void *data, int len) {
    (void)to;
    if (n_out < 512) memcpy(q_out[n_out].d, data, len), q_out[n_out++].len = len;
    return 1;
}
int coop_net_ctr_take(void *out, int max, int *from) {
    if (h_in >= n_in) return 0;
    int len = q_in[h_in].len < max ? q_in[h_in].len : max;
    memcpy(out, q_in[h_in].d, len), *from = 2, h_in++;
    return len;
}

// ---- player 2's packets --------------------------------------------------------------------------------------------
static uint64_t INC2 = 0x2222222222222222ull;
static void from2(int type, int reliable, uint16_t seq, uint16_t gen, uint32_t body) {
    CtrHdr h;
    memset(&h, 0, sizeof h);
    memcpy(h.magic, "CTR1", 4), h.type = (uint8_t)type, h.flags = reliable ? COOP_CTR_RELIABLE : 0, h.inc = INC2, h.seq = seq, h.gen = gen;
    memcpy(q_in[n_in].d, &h, sizeof h), memcpy(q_in[n_in].d + sizeof h, &body, 4), q_in[n_in++].len = (int)sizeof h + 4;
}
static void tick(void) { t_ns += 40000000ull; coop_ctr_tick(); }

static int fails;
#define CHECK(c, ...) do { if (c) printf("ok   "); else printf("FAIL "), fails++; printf(__VA_ARGS__); printf("\n"); } while (0)

static int drain(uint32_t *bodies, int max) {   // the messages handed on, their first 4 bytes
    CoopCtrMsg m;
    int n = 0;
    while (coop_ctr_recv(&m)) if (n < max) memcpy(&bodies[n++], m.d, 4);
    return n;
}
static int events_of(int joined) {
    uint64_t inc; int id, j, n = 0;
    while (coop_ctr_peer_event(&inc, &id, &j)) n += j == joined || joined < 0;
    return n;
}
static uint16_t last_out_gen(void) { CtrHdr h; memcpy(&h, q_out[n_out - 1].d, sizeof h); return h.gen; }

int main(void) {
    uint32_t b[256];
    tick();   // (a session: this game's incarnation; its HELLO to player 2)
    // Player 2 is heard at generation 1 and sends messages 0 to 69.
    for (uint16_t s = 0; s < 70; s++) from2(200, 1, s, 1, 1000 + s);
    tick();
    int n = drain(b, 256);
    CHECK(n == 70 && b[69] == 1069, "player 2's 70 messages handed on (%d)", n);
    events_of(-1);
    t_ns += 3000000000ull;   // (past the 2 s in which two new games meet at the greater generation: a start again comes after 6 s of silence)
    // 1. Player 2 starts its streams again (generation 2): message 0, then a straggler of generation 1, then message 1.
    from2(201, 1, 0, 2, 5000);
    from2(200, 1, 70, 1, 1070);
    from2(201, 1, 1, 2, 5001);
    tick();
    n = drain(b, 256);
    CHECK(n == 2 && b[0] == 5000 && b[1] == 5001, "after its start again, its messages 0 and 1 are handed on, the straggler not (%d: %u %u)", n, n > 0 ? b[0] : 0, n > 1 ? b[1] : 0);
    CHECK(stat_restart == 1 && stat_stale == 1, "counted: 1 start again, 1 packet from before it (%u, %u)", stat_restart, stat_stale);
    CHECK(events_of(0) == 1, "the readers hear it leave once (and come back)");
    CHECK(last_out_gen() == 2, "this game's packets to it carry generation 2 (%u)", last_out_gen());
    // 2. This game lets player 2 go (6 s silent here), then hears it again, still at generation 2.
    live2 = 0, pres2++;
    tick();
    live2 = 1, pres2++;
    tick();
    from2(201, 1, 2, 2, 5002);
    tick();
    n = drain(b, 256);
    CHECK(n == 0 && stat_stale == 2, "its old-generation message after this game let it go is dropped (%d handed on, %u dropped)", n, stat_stale);
    CHECK(last_out_gen() == 3, "this game's packets to it carry generation 3 (%u)", last_out_gen());
    // It goes by generation 3: its streams start at 0.
    from2(202, 1, 0, 3, 7000);
    tick();
    n = drain(b, 256);
    CHECK(n == 1 && b[0] == 7000, "its message 0 of generation 3 is handed on (%d)", n);
    CHECK(stat_restart == 1, "no start again of this game's for its own let-go (%u)", stat_restart);
    // 3. Another game joins on id 2 (a new incarnation), its generation 1 against this id's 3.
    INC2 = 0x3333333333333333ull;
    uint32_t stale0 = stat_stale;
    from2(203, 1, 0, 1, 9000);
    from2(203, 1, 1, 1, 9001);
    tick();
    n = drain(b, 256);
    CHECK(n == 2 && b[0] == 9000 && b[1] == 9001 && stat_stale == stale0, "a new player's first messages at generation 1 are handed on (%d, %u dropped)", n, stat_stale - stale0);
    CHECK(last_out_gen() == 1 && stat_restart == 1, "this game's packets to it carry its generation 1 (%u), no start again (%u)", last_out_gen(), stat_restart);
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
