// A host test of runtime/coop_ctr.c's "A lost message", with the net layer stubbed: this game is player 1 and sends
// player 2 reliable messages; player 2's ACKs are made here by hand. It checks that
//  1. a burst's messages each get one copy, DUP_NS after their first send, and no third with more than DUP_FLIGHT in
//     flight; a message lost in it is sent again on the ACK that shows later ones arrived, a round trip and a quarter
//     after its send, well before its timeout, and nothing else is sent again;
//  2. messages 33 to 63 past the lost one, reported by the ACK's second word, are taken and never sent again;
//  3. that early send leaves the timeout undoubled: with no ACK after it, the message goes again one timeout later;
//  4. an older build's 12-byte ACK is still taken;
//  5. a lone control message is sent three times, DUP_NS apart, and its round trip still timed from its first send;
//  6. a message heard is answered by an ACK and the same ACK again ACK_AGAIN_NS later, and no more;
//  7. over a link that loses packets in bursts (sim_run, below), how many messages wait over a round trip: printed, and
//     held under limits that the rule before these copies (one copy at 10 ms, none for a burst) failed by far.
// Build and run (MSYS2 UCRT64 clang): clang -std=gnu11 -I runtime tests/coop_ctr_loss_test.c -o build/coop_ctr_loss_test.exe
#include <stdarg.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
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
static int sim;   // (case 7: player 3 is this game itself over a simulated link, sim_run)
uint32_t coop_net_presence(int id) { return id == 2 || (id == 3 && sim) ? 1 : 0; }
int coop_net_live(int id) { return id == 2 || (id == 3 && sim); }
void coop_net_ctr_drops(uint32_t *o, uint32_t *i) { *o = 0, *i = 0; }

static struct { uint8_t d[COOP_CTR_MAX]; int len; } q_in[256];
static int n_in, h_in;
static uint16_t out_seq[4096];   // (the reliable messages of type 150 this game sent, by their number, in order)
static int n_out, n_acks;
static void link_put(const void *data, int len);
int coop_net_ctr_send(int to, const void *data, int len) {
    if (to == 3) { link_put(data, len); return 1; }
    CtrHdr h;
    if (len < (int)sizeof h) return 1;
    memcpy(&h, data, sizeof h);
    if (h.type == 150 && n_out < 4096) out_seq[n_out++] = h.seq;
    n_acks += h.type == COOP_CTR_ACK;
    return 1;
}
static int link_take(void *out, int max);
int coop_net_ctr_take(void *out, int max, int *from) {
    if (sim) { int n = link_take(out, max); if (n) *from = 3; return n; }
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

// ---- 7: the link (sim_run) -----------------------------------------------------------------------------------------
// Player 3 is this game itself: what it sends to 3 comes back as 3's, after a one-way delay of SIM_OW_MS plus up to
// SIM_JIT_MS of jitter (so packets may pass each other), unless lost. Its messages arrive in its own in-stream from 3 and
// that stream's ACKs come back to its out-stream: both ends are coop_ctr.c. Data goes one way, ACKs the other; a
// heartbeat counts in both, as each game sends one. Two loss models, each about 1 % in each direction:
//  - by packet (Gilbert-Elliott): a packet in the good state starts a burst with probability SIM_P, and the burst loses
//    it and the next 1 to 4 packets of that direction;
//  - by time: outages of 5 to 60 ms, starting at random, lose every packet of that direction sent during them.
// Loss draws come from their own generator, so every build meets the same losses for a seed.
#define SIM_OW_MS 75
#define SIM_JIT_MS 20
#define SIM_P 0.0029
#define SIM_OUT_RATE 0.31   // (outages a second per direction: 0.31 x 32.5 ms is 1 %)
#define SIM_TICK_MS 16
static uint64_t rng_j, rng_l;
static double rnd(uint64_t *r) { *r ^= *r << 13, *r ^= *r >> 7, *r ^= *r << 17; return (*r >> 11) * (1.0 / 9007199254740992.0); }
static struct { uint64_t at; int len; uint8_t d[COOP_CTR_MAX]; } lq[8192];
static int lq_n, sim_model;
static int burst_left[2];
static uint64_t out_from[2], out_to[2];   // (by time: the current or next outage of each direction)
static uint32_t lk_sent[2], lk_lost[2];
static uint64_t lk_bytes;
static int lost_in(int dir) {   // (one packet of that direction: 1 lost)
    lk_sent[dir]++;
    int lost = 0;
    if (sim_model == 0) {
        if (burst_left[dir] > 0) burst_left[dir]--, lost = 1;
        else if (rnd(&rng_l) < SIM_P) burst_left[dir] = 1 + (int)(rnd(&rng_l) * 4), lost = 1;
    } else {
        while (t_ns >= out_to[dir]) {
            out_from[dir] = out_to[dir] + (uint64_t)(-log(1 - rnd(&rng_l)) / SIM_OUT_RATE * 1e9);
            out_to[dir] = out_from[dir] + (uint64_t)((5 + rnd(&rng_l) * 55) * 1e6);
        }
        lost = t_ns >= out_from[dir];
    }
    lk_lost[dir] += lost;
    return lost;
}
#define SIM_N 40000
static int sim_first_ok[SIM_N], sim_sends[SIM_N];   // (a message's first send or its copy got through)
static uint64_t sim_first_ns[SIM_N];
static void link_put(const void *data, int len) {
    CtrHdr h;
    memcpy(&h, data, sizeof h);
    int lost;
    if (h.type == COOP_CTR_ACK) lost = lost_in(1);
    else if (h.type == COOP_CTR_HB) { lost = lost_in(0); lost_in(1); }
    else lost = lost_in(0);
    if (h.type == 150) {
        uint32_t i;
        memcpy(&i, (const uint8_t *)data + sizeof h, 4);
        lk_bytes += (uint64_t)len;
        if (i < SIM_N) {   // (its first send, or its copy: a send within 40 ms of the first)
            if (!sim_sends[i]++) sim_first_ns[i] = t_ns;
            if (!lost && t_ns - sim_first_ns[i] <= 40000000ull) sim_first_ok[i] = 1;
        }
    }
    if (lost || lq_n == 8192) return;
    h.inc = 0x3333333333333333ull;   // (as player 3)
    lq[lq_n].at = t_ns + (uint64_t)((SIM_OW_MS + rnd(&rng_j) * SIM_JIT_MS) * 1e6), lq[lq_n].len = len;
    memcpy(lq[lq_n].d, data, len), memcpy(lq[lq_n].d, &h, sizeof h);
    lq_n++;
}
static int link_take(void *out, int max) {
    int best = -1;
    for (int i = 0; i < lq_n; i++) if (lq[i].at <= t_ns && (best < 0 || lq[i].at < lq[best].at)) best = i;
    if (best < 0) return 0;
    int len = lq[best].len < max ? lq[best].len : max;
    memcpy(out, lq[best].d, len);
    lq[best] = lq[--lq_n];
    return len;
}
// The traffic: a lone control message every 50 ms (the enemy sync's claims and hits), and every 2 s a burst of 40 at
// once (a full statement), 120 bytes each as a declaration is, for SIM_S seconds. Each message's wait: from its send to
// its hand-on, less the one-way delay. One that waited over a round trip more is either lost itself (neither its first
// send nor its copy came through) or held behind an earlier one.
#define SIM_S 300
#define SIM_LEN 120
static uint64_t sim_sent[SIM_N];
static uint8_t sim_burst[SIM_N];
static int sim_wait_ms[SIM_N];
typedef struct { int n, over_rtt, lost_self; double p99, max; } SimStat;
static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
static SimStat sim_stat(int burst, int n) {
    static int w[SIM_N];
    SimStat r = {0};
    for (int i = 0; i < n; i++)
        if (sim_burst[i] == burst && sim_wait_ms[i] >= 0) {
            int x = sim_wait_ms[i] - SIM_OW_MS;
            w[r.n++] = x;
            if (x > 2 * SIM_OW_MS) r.over_rtt++, r.lost_self += !sim_first_ok[i];
        }
    if (!r.n) return r;
    qsort(w, r.n, sizeof *w, cmp_int);
    r.p99 = w[(int)(r.n * 0.99)], r.max = w[r.n - 1];
    return r;
}
typedef struct { SimStat lone, burst; double loss, kb; int all; } SimRun;
static SimRun sim_run(int model, uint64_t seed) {
    sim = 1, sim_model = model;
    rng_j = 0x9e3779b97f4a7c15ull ^ seed * 0x2545f4914f6cdd1dull, rng_l = 0xd1b54a32d192ed03ull ^ seed * 0x9e3779b97f4a7c15ull;
    for (int k = 0; k < 64; k++) rnd(&rng_j), rnd(&rng_l);
    memset(lk_sent, 0, sizeof lk_sent), memset(lk_lost, 0, sizeof lk_lost), memset(burst_left, 0, sizeof burst_left), lk_bytes = 0;
    out_from[0] = out_from[1] = out_to[0] = out_to[1] = t_ns;
    memset(sim_first_ok, 0, sizeof sim_first_ok), memset(sim_sends, 0, sizeof sim_sends);
    int n = 0;
    for (int i = 0; i < SIM_N; i++) sim_wait_ms[i] = -1;
    uint8_t body[SIM_LEN] = {0};
    uint32_t base = 0;   // (the messages of this run are numbered from 0 in their first 4 bytes; earlier runs' are drained)
    uint64_t t0 = t_ns;
    for (int tick = 0; (t_ns - t0) < (uint64_t)(SIM_S + 3) * 1000000000ull; tick++) {
        uint64_t el = t_ns - t0;
        if (el < (uint64_t)SIM_S * 1000000000ull && n < SIM_N - 50) {
            int k = tick * SIM_TICK_MS;
            int lone = k / 50 != (k - SIM_TICK_MS) / 50, burst = k / 2000 != (k - SIM_TICK_MS) / 2000;
            for (int b = 0; b < lone + (burst ? 40 : 0); b++) {
                uint32_t i = base + (uint32_t)n;
                memcpy(body, &i, 4);
                sim_sent[n] = t_ns, sim_burst[n] = b >= lone, n++;
                coop_ctr_send(3, 150, COOP_CTR_RELIABLE, body, SIM_LEN);
            }
        }
        step(SIM_TICK_MS);
        CoopCtrMsg m;
        while (coop_ctr_recv(&m))
            if (m.from_id == 3 && m.type == 150) {
                uint32_t i;
                memcpy(&i, m.d, 4);
                if (i < (uint32_t)n && sim_wait_ms[i] < 0) sim_wait_ms[i] = (int)((t_ns - sim_sent[i]) / 1000000);
            }
    }
    SimRun r;
    r.all = 1;
    for (int i = 0; i < n; i++) r.all &= sim_wait_ms[i] >= 0;
    r.loss = 100.0 * (lk_lost[0] + lk_lost[1]) / (lk_sent[0] + lk_sent[1]), r.kb = lk_bytes / 1024.0 / SIM_S;
    r.lone = sim_stat(0, n), r.burst = sim_stat(1, n);
    sim = 0;
    return r;
}
#define SIM_SEEDS 10
static void sim_report(int model, SimRun *sum) {   // (the mean over SIM_SEEDS seeds, and each figure's range)
    double a[8][SIM_SEEDS];
    int all = 1;
    for (int s = 0; s < SIM_SEEDS; s++) {
        SimRun r = sim_run(model, (uint64_t)s + 1);
        all &= r.all;
        double v[8] = {r.lone.over_rtt, r.lone.lost_self, r.lone.p99, r.burst.over_rtt, r.burst.lost_self, r.burst.p99, r.kb, r.loss};
        for (int k = 0; k < 8; k++) a[k][s] = v[k];
    }
    double mean[8], lo[8], hi[8];
    for (int k = 0; k < 8; k++) {
        mean[k] = 0, lo[k] = 1e9, hi[k] = -1e9;
        for (int s = 0; s < SIM_SEEDS; s++) mean[k] += a[k][s] / SIM_SEEDS, lo[k] = a[k][s] < lo[k] ? a[k][s] : lo[k], hi[k] = a[k][s] > hi[k] ? a[k][s] : hi[k];
    }
    printf("     %s, %.2f %% lost; data sent %.1f KiB/s\n", model ? "outages of 5 to 60 ms" : "bursts of 2 to 5 packets", mean[7], mean[6]);
    printf("       lone (6000 a run):   over a round trip %.0f (%.0f to %.0f), lost itself %.0f; p99 %.0f ms (%.0f to %.0f)\n", mean[0], lo[0], hi[0], mean[1], mean[2], lo[2], hi[2]);
    printf("       burst (6000 a run):  over a round trip %.0f (%.0f to %.0f), lost itself %.0f; p99 %.0f ms (%.0f to %.0f)\n", mean[3], lo[3], hi[3], mean[4], mean[5], lo[5], hi[5]);
    CHECK(all, "every message handed on, every seed");
    sum->lone.over_rtt = (int)mean[0], sum->lone.p99 = mean[2], sum->burst.over_rtt = (int)mean[3], sum->burst.p99 = mean[5], sum->kb = mean[6];
}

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
    CHECK(n_out == 50, "50 sent (%d)", n_out);
    step(DUP_NS / 1000000ull);
    CHECK(n_out == 100 && sends_of(1, 50) == 1, "each copied once, DUP_NS later (%d sends, %d of number 1)", n_out, sends_of(1, 50));
    int at = n_out;
    step(150 - DUP_NS / 1000000ull);   // (the ACK of 2 to 50, a round trip after the send: under a round trip and a quarter, not yet)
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

    // 5. A lone control message: sent three times, DUP_NS apart; its ACK a round trip after the first send.
    uint32_t one = 7, dup0 = stat_dup;
    int at3 = n_out;
    coop_ctr_send(2, 150, COOP_CTR_RELIABLE, &one, 4);
    step(1);
    step(DUP_NS / 1000000ull);
    CHECK(sends_of(51, at3) == 2, "a lone message sent again DUP_NS later (%d)", sends_of(51, at3));
    step(DUP_NS / 1000000ull);
    CHECK(sends_of(51, at3) == 3, "and a third time DUP_NS after that (%d)", sends_of(51, at3));
    double s0 = peers[2].srtt;
    step(120);
    ack2(52, 0, sizeof(CtrAck));
    step(1);
    CHECK(peers[2].srtt > s0 - 0.01 && peers[2].srtt < 0.2, "its round trip timed from the first send (srtt %.0f ms, was %.0f)", peers[2].srtt * 1e3, s0 * 1e3);
    CHECK(sends_of(51, at3) == 3 && stat_dup - dup0 == 2, "no further send of it (%d), two copies counted (%u)", sends_of(51, at3), stat_dup - dup0);

    // 6. Player 2 sends this game a reliable message: one ACK now, the same again ACK_AGAIN_NS later, then none.
    CtrHdr rh;
    memset(&rh, 0, sizeof rh);
    memcpy(rh.magic, "CTR1", 4), rh.type = 160, rh.flags = COOP_CTR_RELIABLE, rh.inc = INC2, rh.gen = 1, rh.seq = 0;
    memcpy(q_in[n_in].d, &rh, sizeof rh), memcpy(q_in[n_in].d + sizeof rh, &one, 4), q_in[n_in++].len = (int)sizeof rh + 4;
    int a0 = n_acks;
    step(1);
    CHECK(n_acks - a0 == 1, "one ACK at once (%d)", n_acks - a0);
    step(ACK_AGAIN_NS / 1000000ull);
    CHECK(n_acks - a0 == 2, "the same ACK again ACK_AGAIN_NS later (%d)", n_acks - a0);
    step(200);
    CHECK(n_acks - a0 == 2, "and no more (%d)", n_acks - a0);
    { CoopCtrMsg m; int got = 0; while (coop_ctr_recv(&m)) got += m.type == 160; CHECK(got == 1, "the message handed on once (%d)", got); }

    // 7. Over a link losing about 1 % of packets in bursts, 150 ms round trip.
    printf("7. a %d ms round trip, %d ms jitter, %d s, %d seeds\n", 2 * SIM_OW_MS, SIM_JIT_MS, SIM_S, SIM_SEEDS);
    SimRun by_pkt, by_time;
    sim_report(0, &by_pkt);
    sim_report(1, &by_time);
    // (the means of 10 seeds with these copies: lone 54 and 11, bursts 21 and 12; with one copy at 10 ms and none for a
    // burst: lone 124 and 92, bursts 406 and 92)
    CHECK(by_pkt.lone.over_rtt <= 75 && by_pkt.burst.over_rtt <= 60, "bursts of packets: lone messages over a round trip %d (at most 75), burst messages %d (at most 60)",
          by_pkt.lone.over_rtt, by_pkt.burst.over_rtt);
    CHECK(by_time.lone.over_rtt <= 30 && by_time.burst.over_rtt <= 40, "outages: lone messages over a round trip %d (at most 30), burst messages %d (at most 40)",
          by_time.lone.over_rtt, by_time.burst.over_rtt);

    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
