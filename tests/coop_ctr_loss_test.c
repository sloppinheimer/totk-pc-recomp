// A host test of runtime/coop_ctr.c's "A lost message", with the net layer stubbed: this game is player 1 and sends
// player 2 reliable messages; player 2's ACKs are made here by hand. It checks that
//  1. a message lost in a burst is sent again on the ACK that shows later ones arrived, a round trip and a quarter
//     after its send, well before its timeout, and nothing else is sent again;
//  2. messages 33 to 63 past the lost one, reported by the ACK's second word, are taken and never sent again;
//  3. that early send leaves the timeout undoubled: with no ACK after it, the message goes again one timeout later;
//  4. an older build's 12-byte ACK is still taken;
//  5. a lone control message is sent twice, DUP_NS apart, and its round trip still timed from its first send;
//  6. a message heard is answered by an ACK and the same ACK again DUP_NS later, and no more.
// Build and run (MSYS2 UCRT64 clang): clang -std=gnu11 -I runtime tests/coop_ctr_loss_test.c -o build/coop_ctr_loss_test.exe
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

int coop_net_on(void) { return 1; }
int coop_net_id(void) { return 1; }
uint32_t coop_net_session(void) { return 7; }
uint32_t coop_net_presence(int id) { return id == 2 ? 1 : 0; }
int coop_net_live(int id) { return id == 2; }
void coop_net_ctr_drops(uint32_t *o, uint32_t *i) { *o = 0, *i = 0; }

static struct { uint8_t d[COOP_CTR_MAX]; int len; } q_in[256];
static int n_in, h_in;
static uint16_t out_seq[4096];   // (the reliable messages of type 150 this game sent, by their number, in order)
static int n_out, n_acks;
int coop_net_ctr_send(int to, const void *data, int len) {
    (void)to;
    CtrHdr h;
    if (len < (int)sizeof h) return 1;
    memcpy(&h, data, sizeof h);
    if (h.type == 150 && n_out < 4096) out_seq[n_out++] = h.seq;
    n_acks += h.type == COOP_CTR_ACK;
    return 1;
}
int coop_net_ctr_take(void *out, int max, int *from) {
    if (h_in >= n_in) return 0;
    int len = q_in[h_in].len < max ? q_in[h_in].len : max;
    memcpy(out, q_in[h_in].d, len), *from = 2, h_in++;
    return len;
}

// ---- player 2's packets --------------------------------------------------------------------------------------------
static const uint64_t INC2 = 0x2222222222222222ull;
static void from2(int type, const void *body, int len) {
    CtrHdr h;
    memset(&h, 0, sizeof h);
    memcpy(h.magic, "CTR1", 4), h.type = (uint8_t)type, h.inc = INC2, h.gen = 1;
    memcpy(q_in[n_in].d, &h, sizeof h), memcpy(q_in[n_in].d + sizeof h, body, len), q_in[n_in++].len = (int)sizeof h + len;
}
static void ack2(uint16_t next, uint64_t kept, int len) {   // (kept bit i: message next + 1 + i)
    CtrAck a = {0, 0, next, (uint32_t)kept, 0, (uint32_t)(kept >> 32)};
    from2(COOP_CTR_ACK, &a, len);
}
static void step(uint64_t ms) { t_ns += ms * 1000000ull; coop_ctr_tick(); }

static int fails;
#define CHECK(c, ...) do { if (c) printf("ok   "); else printf("FAIL "), fails++; printf(__VA_ARGS__); printf("\n"); } while (0)
static int sends_of(uint16_t seq, int from) { int n = 0; for (int i = from; i < n_out; i++) n += out_seq[i] == seq; return n; }

int main(void) {
    uint64_t hb = 0;
    step(1);                     // (a session: this game's incarnation)
    from2(COOP_CTR_HB, &hb, 8);   // (player 2 heard: its incarnation known, this game's HELLO to it as message 0)
    step(1);
    step(150);
    ack2(1, 0, sizeof(CtrAck));   // (HELLO taken: a round trip of about 150 ms)
    step(1);
    CHECK(peers[2].srtt > 0.12 && peers[2].srtt < 0.2, "a round trip sample of about 150 ms (%.0f ms)", peers[2].srtt * 1e3);
    double rto = rto_s(&peers[2]);
    printf("     rto %.0f ms\n", rto * 1e3);

    // 1 and 2. A burst of 50 messages (numbers 1 to 50); number 1 is lost, 2 to 50 arrive.
    for (uint32_t i = 0; i < 50; i++) coop_ctr_send(2, 150, COOP_CTR_RELIABLE, &i, 4);
    step(1);
    int at = n_out;
    CHECK(at == 50, "50 sent (%d)", at);
    step(150);   // (the ACK of 2 to 50, a round trip after the send: under a round trip and a quarter, not yet)
    ack2(1, (1ull << 49) - 1, sizeof(CtrAck));
    step(1);
    CHECK(sends_of(1, at) == 0, "number 1 not yet sent again, under a round trip and a quarter (%d)", sends_of(1, at));
    CHECK(peers[2].out[0].n == 1, "2 to 50 taken, numbers 34 to 50 by the ACK's second word: 1 left in flight (%d)", peers[2].out[0].n);
    step(40);    // (past a round trip and a quarter: no further ACK needed)
    CHECK(sends_of(1, at) == 1 && n_out - at == 1, "number 1 sent again, as an ACK took later ones, and nothing else (%d of number 1, %d in all)", sends_of(1, at), n_out - at);
    CHECK(t_ns - peers[2].out[0].win[1 % WIN].first_ns < (uint64_t)(rto * 1e9), "that send came before its timeout (%.0f ms after its first, timeout %.0f)",
          (t_ns - peers[2].out[0].win[1 % WIN].first_ns) / 1e6, rto * 1e3);
    CHECK(stat_early == 1, "counted as sent on a later one's ACK (%u)", stat_early);

    // 3. That send is lost too and no ACK comes: it goes again one (undoubled) timeout later.
    int at2 = n_out;
    double rto2 = rto_s(&peers[2]);
    step((uint64_t)(rto2 * 1e3) - 20);
    CHECK(sends_of(1, at2) == 0, "not again before its timeout (%d)", sends_of(1, at2));
    step(40);
    CHECK(sends_of(1, at2) == 1 && n_out - at2 == 1, "again at its timeout, %.0f ms, not twice that; nothing else (%d)", rto2 * 1e3, n_out - at2);

    // 4. An older build's ACK (12 bytes, no second word) takes it.
    ack2(51, 0, CTR_ACK_OLD);
    step(1);
    CHECK(peers[2].out[0].n == 0, "a 12-byte ACK taken: nothing in flight (%d)", peers[2].out[0].n);
    step(2000);
    CHECK(n_out == at2 + 1, "nothing sent again after it (%d)", n_out - at2 - 1);

    // 5. A lone control message: sent twice, DUP_NS apart; its ACK a round trip after the first send.
    uint32_t one = 7, dup0 = stat_dup;
    int at3 = n_out;
    coop_ctr_send(2, 150, COOP_CTR_RELIABLE, &one, 4);
    step(1);
    step(DUP_NS / 1000000ull);
    CHECK(sends_of(51, at3) == 2, "a lone message sent twice (%d)", sends_of(51, at3));
    double s0 = peers[2].srtt;
    step(140);
    ack2(52, 0, sizeof(CtrAck));
    step(1);
    CHECK(peers[2].srtt > s0 - 0.01 && peers[2].srtt < 0.2, "its round trip timed from the first send (srtt %.0f ms, was %.0f)", peers[2].srtt * 1e3, s0 * 1e3);
    CHECK(sends_of(51, at3) == 2 && stat_dup - dup0 == 1, "no further send of it (%d), counted once (%u)", sends_of(51, at3), stat_dup - dup0);

    // 6. Player 2 sends this game a reliable message: one ACK now, the same again DUP_NS later, then none.
    CtrHdr rh;
    memset(&rh, 0, sizeof rh);
    memcpy(rh.magic, "CTR1", 4), rh.type = 160, rh.flags = COOP_CTR_RELIABLE, rh.inc = INC2, rh.gen = 1, rh.seq = 0;
    memcpy(q_in[n_in].d, &rh, sizeof rh), memcpy(q_in[n_in].d + sizeof rh, &one, 4), q_in[n_in++].len = (int)sizeof rh + 4;
    int a0 = n_acks;
    step(1);
    CHECK(n_acks - a0 == 1, "one ACK at once (%d)", n_acks - a0);
    step(DUP_NS / 1000000ull);
    CHECK(n_acks - a0 == 2, "the same ACK again DUP_NS later (%d)", n_acks - a0);
    step(200);
    CHECK(n_acks - a0 == 2, "and no more (%d)", n_acks - a0);
    { CoopCtrMsg m; int got = 0; while (coop_ctr_recv(&m)) got += m.type == 160; CHECK(got == 1, "the message handed on once (%d)", got); }

    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
