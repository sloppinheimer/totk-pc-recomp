// Co-op networking: one UDP socket to the relay (server/coop_relay.py), on a thread of its own so no game thread ever
// waits on the network. TOTK_COOP_RELAY=<host>[:<port>] turns it on (port 41900 by default), TOTK_COOP_NAME names
// this player. The game side (coop_spawn.c) publishes this player's state with coop_net_publish and reads the other
// players' latest states with coop_net_remote; both only copy under a lock.

#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include "coop_standin_pose.h"
typedef SOCKET Sock;
#define SOCK_BAD INVALID_SOCKET
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
typedef int Sock;
#define SOCK_BAD (-1)
#define closesocket close
#endif

#include "cfg.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_state.h"
#include "host.h"
#include "platform/platform.h"

static PlatMutex lock = PLAT_MUTEX_INIT;
static NetState mine;                 // lock
static int mine_set;                  // lock
// gear, gear_have: the gear part of the player's last state that carried one (state_unpack); a state without it takes
// this one, and a player is not shown before its first (its character, "" Link, would make a Link stand-in first).
static struct { NetState st; uint64_t at_ns; int live; char name[COOP_NAME_SIZE]; uint8_t gear[COOP_STATE_GEAR]; int gear_have; } others[COOP_MAX_PLAYERS + 1];   // lock; by id
static _Atomic int my_id;            // 0 until WELCOME
static int started;                   // the settings were looked at (TOTK_COOP_RELAY joins at start)
static _Atomic int net_gen;          // a new value stops the running network thread (atomics: a C11 data race otherwise)
static volatile int net_active;       // a network thread runs (joined or joining)
static char target[256], my_name[COOP_NAME_SIZE];   // the relay host[:port], this player's name; set before a thread starts
static char my_code[COOP_CODE_LEN + 1];  // the host's session code typed after the address ("" none): sent in HELLO
static char last_error[160];           // why the last join failed ("" none)
// HIT packets both ways, queued (coop_world.c hands them to their syncs). Kinds 6 (WORLD) and 10 (EPOSE) were the
// older enemy sync's; a packet of either is dropped.
// The skeleton pose (coop_world.c packs it): this player's latest out, each other player's latest in.
static uint8_t pose_out[COOP_POSE_MAX];   // lock
static int pose_out_len, pose_out_new, pose_out_key;   // lock (pose_out_key: the pose waiting goes as a key, a keep-alive)
static struct { uint8_t d[COOP_POSE_MAX]; int len; uint64_t at_ns; } pose_in[COOP_MAX_PLAYERS + 1];   // lock; by id
#define OBJQ 64   // world-object packets, queued both ways
static struct { uint8_t d[COOP_OBJS_PACKET_MAX]; int len, from; } objs_out[OBJQ], objs_in[OBJQ];   // lock
static int objs_out_n, objs_in_n;   // lock
#define HITQ 64
static struct { uint8_t d[COOP_HIT_MAX]; int len, from; } hit_out[HITQ], hit_in[HITQ];   // lock
static int hit_out_n, hit_in_n;   // lock
// Contraption traffic (coop_ctr.c): FIFO rings both ways; out entries carry the destination (0 everyone).
static struct { uint8_t d[COOP_CTR_MAX]; int len, peer; } ctr_out[COOP_CTR_QUEUE], ctr_in[COOP_CTR_QUEUE];   // lock
static int ctr_out_head, ctr_out_n, ctr_in_head, ctr_in_n;   // lock
static uint32_t ctr_out_dropped, ctr_in_dropped;              // lock
// Who is here: bumped on changes (coop_net_session, coop_net_presence).
static _Atomic uint32_t session_gen;
static uint32_t presence_gen[COOP_MAX_PLAYERS + 1];          // lock
static void set_my_id(int id) {
    if (my_id != id) my_id = id, session_gen++;
}
static void set_live(int id, int live) {   // (lock held)
    if (others[id].live == live) return;
    others[id].live = live, presence_gen[id]++;
    if (!live) others[id].name[0] = 0, others[id].gear_have = 0;   // (a new player given this id was shown with the one before's name, or would be with its gear)
}

static void header(uint8_t *p, int kind) { memcpy(p, "TKCO", 4), p[4] = COOP_NET_VERSION, p[5] = (uint8_t)kind, p[6] = (uint8_t)my_id, p[7] = 0; }
// HELLO: this player's name (16 bytes) and the host's session code (COOP_CODE_LEN bytes), each NUL padded.
static void hello(uint8_t *p, const char *name) {
    header(p, COOP_PKT_HELLO);
    memset(p + COOP_PKT_HEADER, 0, COOP_HELLO_LEN);
    snprintf((char *)p + COOP_PKT_HEADER, 16, "%s", name ? name : "Player");
    memcpy(p + COOP_PKT_HEADER + 16, my_code, strlen(my_code));
}

// The same address and port (IPv4 or IPv6).
static int same_addr(const struct sockaddr_storage *a, socklen_t alen, const struct sockaddr *b, int blen) {
    if (a->ss_family != b->sa_family) return 0;
    if (a->ss_family == AF_INET && alen >= (socklen_t)sizeof(struct sockaddr_in) && blen >= (int)sizeof(struct sockaddr_in)) {
        const struct sockaddr_in *x = (const void *)a, *y = (const void *)b;
        return x->sin_port == y->sin_port && x->sin_addr.s_addr == y->sin_addr.s_addr;
    }
    if (a->ss_family == AF_INET6 && alen >= (socklen_t)sizeof(struct sockaddr_in6) && blen >= (int)sizeof(struct sockaddr_in6)) {
        const struct sockaddr_in6 *x = (const void *)a, *y = (const void *)b;
        return x->sin6_port == y->sin6_port && !memcmp(&x->sin6_addr, &y->sin6_addr, sizeof x->sin6_addr);
    }
    return 0;
}

// A player's state as it comes from the network, made safe to use before anything reads it: another player's game
// may be modified or broken, and before this every reader took the floats, strings and offsets as sent (a time of day
// of +Inf hung the game in coop_players.c set_day_seconds; NaN places went into the stand-in's matrix). 0: drop it.
static int state_clean(NetState *st) {
    for (int i = 0; i < 3; i++) if (!isfinite(st->pos[i]) || fabsf(st->pos[i]) > 1e5f) return 0;
    for (int i = 0; i < 9; i++) if (!isfinite(st->rot[i]) || fabsf(st->rot[i]) > 1e3f) return 0;   // (an actor's matrix may carry its scale)
    if (!isfinite(st->day_seconds) || st->day_seconds < 0 || st->day_seconds > 86400.0f) st->day_seconds = -1;
    int ok = 1;
    for (int i = 0; i < 3; i++) ok &= isfinite(st->shield_pos[i]) && fabsf(st->shield_pos[i]) < 100.0f;
    for (int i = 0; i < 4; i++) ok &= isfinite(st->shield_q[i]) && fabsf(st->shield_q[i]) <= 1.01f;
    if (!ok) st->flags &= ~COOP_ST_SHIELD_PLACED, memset(st->shield_pos, 0, sizeof st->shield_pos), memset(st->shield_q, 0, sizeof st->shield_q);
    ok = 1;
    for (int i = 0; i < 3; i++) ok &= isfinite(st->shield_fuse_scale[i]) && st->shield_fuse_scale[i] >= 0.01f && st->shield_fuse_scale[i] <= 10.0f;
    if (!ok) memset(st->shield_fuse_scale, 0, sizeof st->shield_fuse_scale);
    for (int i = 0; i < 3; i++) if (!isfinite(st->ride_off[i])) memset(st->ride_off, 0, sizeof st->ride_off), st->ride_owner = 0;
    for (int i = 0; i < COOP_ANIM_SLOTS; i++) {
        CoopAnim *a = &st->anim[i];
        if (!isfinite(a->frame) || !isfinite(a->rate) || fabsf(a->frame) > 1e6f || fabsf(a->rate) > 1e3f) a->idx = 0xffff;
        if (a->bind & 7) a->bind = 0;
    }
    for (int i = 0; i < COOP_ANIM_MASKS; i++) {
        CoopMask *m = &st->mask[i];
        if ((m->off & 7) || m->off >= 0x800 || m->nb > 16 || m->nw > 16) memset(m, 0, sizeof *m);
    }
    if (!isfinite(st->blur_frame) || !isfinite(st->blur_start) || !isfinite(st->blur_param)) st->blur_on = 0, st->blur_frame = st->blur_start = st->blur_param = 0;
    // (what goes on to the game's own calls: the shockwave's place and size, the weather's fades, this player's camera)
    ok = isfinite(st->wave_scale) && fabsf(st->wave_scale) <= 1e3f;
    for (int i = 0; i < 3; i++) ok &= isfinite(st->wave_pos[i]) && fabsf(st->wave_pos[i]) <= 1e5f;
    int part = !ok;
    if (!ok) memcpy(st->wave_pos, st->pos, sizeof st->wave_pos), st->wave_scale = 0;
    part |= !isfinite(st->wx_fade) || !isfinite(st->wx_rain) || !isfinite(st->wx_a_fade) || !isfinite(st->wx_l_fade);
    if (part) { { static _Atomic uint32_t n_part; uint32_t k_ = atomic_fetch_add(&n_part, 1) + 1; if (k_ <= 10 || !(k_ % 100)) rt_log("coop net: a state's shockwave or weather with a number that is none is left out (%u so far)", k_); } }
    if (!isfinite(st->wx_fade) || !isfinite(st->wx_rain)) st->wx_have = 0, st->wx_fade = st->wx_rain = -1;
    if (!isfinite(st->wx_a_fade)) st->wx_a_from = st->wx_a_to = -1, st->wx_a_fade = -1;
    if (!isfinite(st->wx_l_fade)) st->wx_l_from = st->wx_l_to = -1, st->wx_l_fade = -1;
    for (int i = 0; i < 3; i++) {
        if (!isfinite(st->cam_pos[i]) || fabsf(st->cam_pos[i]) > 1e5f || !isfinite(st->cam_dirz[i]) || fabsf(st->cam_dirz[i]) > 1e3f) st->cam_have &= ~1u;
        for (int k = 0; k < 3; k++) if (!isfinite(st->cam_look[i][k]) || fabsf(st->cam_look[i][k]) > 1e3f) st->cam_have &= ~2u;
    }
    if (st->world_us < -1 || st->world_us > (int64_t)1 << 50) st->world_us = -1;
    for (int k = 0; k < 6; k++) st->gear[k][31] = 0;
    for (int k = 0; k < 3; k++) st->fuse[k][COOP_FUSE_NAME - 1] = 0;
    st->character[sizeof st->character - 1] = 0;
    return 1;
}

// The STATE packet (net version 51; coop_state.h, "The STATE packet"). A state was 1208 bytes sent whole every 16 ms:
// its gear part (names, fuses, character, dyes, 372 bytes) changes only on an equip, and of its 16 animation slots
// and 4 masks (608 bytes) a few are used (the net read of 2026-11-25: 72 KB/s a game, a quarter of all it sent).
// Packs st into out (room for sizeof(NetState) + 4); with_gear: the gear part goes too. Returns the length.
// The longest: 1304 bytes and the header's 8, 1312 (940 without the gear part), against 8192 in every buffer it meets (this
// thread's and netsim's, the two relays') and 1472 that one Ethernet frame carries. COOP_CTR_MAX's 1200 is the CTR queue's.
#define STATE_WORST (4 + COOP_STATE_CORE + COOP_STATE_GEAR + sizeof(CoopAnim) * COOP_ANIM_SLOTS + sizeof(CoopMask) * COOP_ANIM_MASKS)
_Static_assert(COOP_PKT_HEADER + STATE_WORST <= 1472, "a STATE packet goes in one Ethernet frame");
_Static_assert(STATE_WORST <= sizeof(NetState) + 4, "state_pack's room");
static int state_pack(const NetState *st, uint8_t *out, int with_gear) {
    uint16_t used = 0;
    int nm = 0, at = 4;
    for (int i = 0; i < COOP_ANIM_SLOTS; i++) if (st->anim[i].idx != 0xffff) used |= (uint16_t)(1u << i);
    while (nm < COOP_ANIM_MASKS && st->mask[nm].off) nm++;   // (coop_anim_masks_pack fills the first ones and zeroes the rest)
    out[0] = with_gear ? 1 : 0, memcpy(out + 1, &used, 2), out[3] = (uint8_t)nm;
    memcpy(out + at, st, COOP_STATE_CORE), at += (int)COOP_STATE_CORE;
    if (with_gear) memcpy(out + at, st->gear, COOP_STATE_GEAR), at += (int)COOP_STATE_GEAR;
    for (int i = 0; i < COOP_ANIM_SLOTS; i++) if (used >> i & 1) memcpy(out + at, &st->anim[i], sizeof st->anim[i]), at += (int)sizeof st->anim[i];
    for (int k = 0; k < nm; k++) {
        const CoopMask *m = &st->mask[k];
        int nb = m->nb > 16 ? 16 : m->nb, nw = m->nw > 16 ? 16 : m->nw;
        memcpy(out + at, m, 8), out[at + 4] = (uint8_t)nb, out[at + 5] = (uint8_t)nw, at += 8;
        memcpy(out + at, m->b, (size_t)nb), at += nb;
        memcpy(out + at, m->w, 4 * (size_t)nw), at += 4 * nw;
    }
    return at;
}
// The other way: st filled (slots not sent: idx 0xffff; masks not sent: zero), *gear 1 when the gear part came.
// 0: a packet too short or longer than its parts say.
static int state_unpack(const uint8_t *in, int len, NetState *st, int *gear) {
    if (len < 4 + (int)COOP_STATE_CORE) return 0;
    uint16_t used;
    memcpy(&used, in + 1, 2);
    int nm = in[3], at = 4;
    *gear = in[0] & 1;
    if (nm > COOP_ANIM_MASKS) return 0;
    memset(st, 0, sizeof *st);
    memcpy(st, in + at, COOP_STATE_CORE), at += (int)COOP_STATE_CORE;
    if (*gear) {
        if (at + (int)COOP_STATE_GEAR > len) return 0;
        memcpy(st->gear, in + at, COOP_STATE_GEAR), at += (int)COOP_STATE_GEAR;
    }
    for (int i = 0; i < COOP_ANIM_SLOTS; i++) {
        st->anim[i].idx = 0xffff;
        if (!(used >> i & 1)) continue;
        if (at + (int)sizeof st->anim[i] > len) return 0;
        memcpy(&st->anim[i], in + at, sizeof st->anim[i]), at += (int)sizeof st->anim[i];
    }
    for (int k = 0; k < nm; k++) {
        CoopMask *m = &st->mask[k];
        if (at + 8 > len) return 0;
        memcpy(m, in + at, 8), at += 8;
        if (m->nb > 16 || m->nw > 16 || at + m->nb + 4 * m->nw > len) return 0;
        memcpy(m->b, in + at, m->nb), at += m->nb;
        memcpy(m->w, in + at, 4 * (size_t)m->nw), at += 4 * m->nw;
    }
    return at == len;
}

// ---- A test link (TOTK_COOP_TEST_NET=<delay ms>,<jitter ms>,<loss %>; tools/coop/survey.ps1 -Net): every datagram
// this game sends goes out late, by the delay plus a jitter drawn evenly from -jitter to +jitter, or not at all, one in
// a hundred per loss percent. Every test ran both games on this PC through a relay on it, where nothing is late or
// lost; set in both games, each direction has that one-way delay and loss, as an internet link would (the relay adds
// nothing). Order is kept: a datagram never goes before one sent earlier (one path; a delay drawn shorter waits for
// the one before). A full queue (NETSIM_N datagrams in flight) drops what comes, counted. Sent by this thread only,
// each thread with its own queue (a left session's thread may still run beside the new one). Off: sendto as before.
#define NETSIM_N 2048
#define NETSIM_MAX 8192
typedef struct { uint64_t due; int len; uint8_t d[NETSIM_MAX]; } SimPkt;
typedef struct {
    int on;
    double delay_ms, jit_ms, loss_pct;
    SimPkt *q;
    int head, n, n_max;
    uint64_t last_due, said_ns;
    uint32_t rng, sent, lost, full;
    double late_sum;
} NetSim;
static void netsim_init(NetSim *m) {
    memset(m, 0, sizeof *m);
    const char *v = cfg_get("TOTK_COOP_TEST_NET");
    if (!v || !*v) return;
    double d = 0, j = 0, l = 0;
    if (sscanf(v, "%lf,%lf,%lf", &d, &j, &l) < 1 || !(d >= 0) || !(j >= 0) || !(l >= 0) || d > 5000 || j > d || l > 100) {
        rt_log("coop net: test link: TOTK_COOP_TEST_NET=%s not taken (<delay ms>,<jitter ms up to the delay>,<loss %%>)", v);
        return;
    }
    m->q = malloc(sizeof(SimPkt) * NETSIM_N);
    if (!m->q) return;
    m->on = 1, m->delay_ms = d, m->jit_ms = j, m->loss_pct = l;
    m->rng = (uint32_t)(plat_now_ns() ^ (uint64_t)(uintptr_t)m) | 1;
    rt_log("coop net: test link: every datagram sent %.0f ms late, +-%.0f ms, %.1f %% lost (TOTK_COOP_TEST_NET)", d, j, l);
}
static uint32_t netsim_rnd(NetSim *m) { uint32_t x = m->rng; x ^= x << 13, x ^= x >> 17, x ^= x << 5; return m->rng = x; }
static void netsim_flush(NetSim *m, Sock s, const struct addrinfo *res) {
    if (!m->on) return;
    uint64_t now = plat_now_ns();
    while (m->n && m->q[m->head].due <= now) {
        SimPkt *k = &m->q[m->head];
        sendto(s, (const char *)k->d, k->len, 0, res->ai_addr, (int)res->ai_addrlen);
        m->late_sum += (double)(now - k->due) / 1e6;
        m->head = (m->head + 1) % NETSIM_N, m->n--;
    }
    if (now - m->said_ns >= 10000000000ull) {
        if (m->said_ns)
            rt_log("coop net: test link: in 10 s %u datagrams sent, %u lost, %u dropped for a full queue, at most %d in flight, %.1f ms past due on average",
                   m->sent, m->lost, m->full, m->n_max, m->sent ? m->late_sum / m->sent : 0.0);
        m->said_ns = now, m->sent = m->lost = m->full = 0, m->n_max = 0, m->late_sum = 0;
    }
}
// The send and receive rates for the audit (coop_net_rate_audit, logs/audit.jsonl's "net"): bytes and datagrams, each
// way, by kind (a CTR packet by its CtrHdr type, byte 4 of its payload: an enemy sync message's ENM number). Bytes are
// the UDP payload as the game hands it to the socket (or to the test link, whatever it then loses or delays); each
// datagram costs 28 bytes more of IPv4 and UDP headers on the wire. Counted always (relaxed adds on the net thread),
// written only while the audit writes.
#define NR_KEYS 512
static _Atomic uint64_t nr_b[2][NR_KEYS], nr_n[2][NR_KEYS];   // [0 sent, 1 received][the kind, or 256 + the CTR type]
static void nr_count(int dir, const uint8_t *p, int len) {
    if (len < COOP_PKT_HEADER) return;
    int k = p[5] == COOP_PKT_CTR && len > COOP_PKT_HEADER + 4 ? 256 + p[COOP_PKT_HEADER + 4] : p[5];
    atomic_fetch_add_explicit(&nr_b[dir][k], (uint64_t)len, memory_order_relaxed);
    atomic_fetch_add_explicit(&nr_n[dir][k], 1, memory_order_relaxed);
}
// ,"net":{"dt":s,"tx":[bytes,datagrams],"rx":[...],"txk":[["kind",datagrams,bytes],...],"rxk":[...]}: since the last
// call (the audit's line before; dt 0 on the first, which counts from the start), the six largest kinds by bytes each way
void coop_net_rate_audit(FILE *f) {
    static uint64_t prev_b[2][NR_KEYS], prev_n[2][NR_KEYS], prev_ns;
    static const char *kn[12] = {"0", "hello", "welcome", "state", "leave", "bye", "world", "hit", "pose", "objs", "epose", "ctr"};
    uint64_t now = plat_now_ns();
    fprintf(f, ",\"net\":{\"dt\":%.3f", prev_ns ? (now - prev_ns) / 1e9 : 0.0);
    prev_ns = now;
    for (int dir = 0; dir < 2; dir++) {
        uint64_t db[NR_KEYS], dn[NR_KEYS], tb = 0, tn = 0;
        for (int k = 0; k < NR_KEYS; k++) {
            uint64_t b = atomic_load_explicit(&nr_b[dir][k], memory_order_relaxed), n = atomic_load_explicit(&nr_n[dir][k], memory_order_relaxed);
            db[k] = b - prev_b[dir][k], dn[k] = n - prev_n[dir][k], prev_b[dir][k] = b, prev_n[dir][k] = n;
            tb += db[k], tn += dn[k];
        }
        fprintf(f, ",\"%s\":[%llu,%llu],\"%sk\":[", dir ? "rx" : "tx", (unsigned long long)tb, (unsigned long long)tn, dir ? "rx" : "tx");
        for (int m = 0; m < 6; m++) {
            int best = -1;
            for (int k = 0; k < NR_KEYS; k++)
                if (db[k] && (best < 0 || db[k] > db[best])) best = k;
            if (best < 0) break;
            char nm[16];
            if (best >= 256) snprintf(nm, sizeof nm, "ctr%d", best - 256);
            else if (best < 12) snprintf(nm, sizeof nm, "%s", kn[best]);
            else snprintf(nm, sizeof nm, "k%d", best);
            fprintf(f, "%s[\"%s\",%llu,%llu]", m ? "," : "", nm, (unsigned long long)dn[best], (unsigned long long)db[best]);
            db[best] = 0;
        }
        fputc(']', f);
    }
    fputc('}', f);
}

static void net_send(NetSim *m, Sock s, const uint8_t *p, int len, const struct addrinfo *res) {
    nr_count(0, p, len);
    if (!m->on) { sendto(s, (const char *)p, len, 0, res->ai_addr, (int)res->ai_addrlen); return; }
    if (m->loss_pct > 0 && netsim_rnd(m) % 100000u < (uint32_t)(m->loss_pct * 1000)) { m->lost++; return; }
    if (m->n >= NETSIM_N || len > NETSIM_MAX || len < 0) { m->full++; return; }
    uint64_t now = plat_now_ns();
    double late = m->delay_ms + (m->jit_ms > 0 ? ((double)netsim_rnd(m) / 4294967296.0 * 2 - 1) * m->jit_ms : 0);
    uint64_t due = now + (uint64_t)(late > 0 ? late * 1e6 : 0);
    if (due < m->last_due) due = m->last_due;
    m->last_due = due;
    SimPkt *k = &m->q[(m->head + m->n) % NETSIM_N];
    k->due = due, k->len = len, memcpy(k->d, p, (size_t)len);
    if (++m->n > m->n_max) m->n_max = m->n;
    m->sent++;
}

static void net_thread(void *arg) {
    int gen = (int)(intptr_t)arg;
    const char *name = my_name;
    char host[256];
    snprintf(host, sizeof host, "%s", target);
    char port_dflt[8];
    snprintf(port_dflt, sizeof port_dflt, "%d", COOP_PORT);
    const char *port = port_dflt;
    char *colon = strrchr(host, ':');
    if (colon) *colon = 0, port = colon + 1;
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_family = AF_INET, hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, port, &hints, &res) || !res) {
        rt_log("coop net: cannot resolve the relay %s:%s; co-op networking off", host, port);
        snprintf(last_error, sizeof last_error, "cannot find %s", host);
        if (net_gen == gen) net_active = 0;
        return;
    }
    Sock s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == SOCK_BAD) {
        rt_log("coop net: no socket; co-op networking off");
        snprintf(last_error, sizeof last_error, "no network socket");
        if (net_gen == gen) net_active = 0;
        freeaddrinfo(res);
        return;
    }
#ifdef _WIN32
    // The state goes out every frame (16 ms, as TotK Online sends its stand-in's pose: read for behaviour only), so the
    // receive waits at most 4 ms. Every 33 ms with 10 ms waits it went about 24 times a second with gaps to 80 ms,
    // and the stand-ins moved and animated in steps.
    DWORD tmo = 4;
#else
    struct timeval tmo = {0, 4000};
#endif
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tmo, sizeof tmo);
    int rcvbuf = 1 << 20;   // enemy poses come in bursts of up to a dozen packets a frame (coop_world.c)
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, (const char *)&rcvbuf, sizeof rcvbuf);
    rt_log("coop net: relay %s:%s, name \"%s\", net version %d", host, port, name ? name : "Player", COOP_NET_VERSION);   // (run_pair.ps1 reads the version: a game and a relay of two versions never join)
    NetSim sim;   // (TOTK_COOP_TEST_NET: this thread's late sends; off unless set)
    netsim_init(&sim);
    uint64_t last_hello = 0, last_state = 0, seq = 0, beat = 0, started_ns = plat_now_ns(), heard_ns = 0;
    static __thread uint8_t gear_sent[COOP_STATE_GEAR];   // (state_pack: the gear part last sent, the states it goes in yet, when it last went)
    int gear_left = 0;
    uint64_t gear_ns = 0;
    memset(gear_sent, 0, sizeof gear_sent);
    LinkPoseWire *lw = coop_link_pose_new();   // (this thread's pose keys: a new session's first pose is a key)
    if (!lw) {   // (as the other early exits: the menu says why, and no longer shows "joining"; the review of 1b64c7348)
        rt_log("coop net: no memory for the pose keys; co-op networking off");
        snprintf(last_error, sizeof last_error, "no memory for the network");
        if (net_gen == gen) net_active = 0;
        closesocket(s), freeaddrinfo(res), free(sim.q);
        return;
    }
    int joined = 0;   // a WELCOME came: say bye on leaving
    uint8_t buf[8192];
    while (net_gen == gen) {
        netsim_flush(&sim, s, res);
        uint64_t now = plat_now_ns();
        if (!my_id && now - last_hello > 1000000000ull) {
            last_hello = now;
            hello(buf, name);
            net_send(&sim, s, buf, COOP_PKT_HEADER + COOP_HELLO_LEN, res);
        }
        if (my_id && now - last_state >= 16000000ull) {
            last_state = now;
            NetState st;
            plat_mutex_lock(&lock);
            int have = mine_set;
            st = mine;
            plat_mutex_unlock(&lock);
            if (have) {
                st.seq = (uint32_t)++seq;
                // The gear part: when it changed, in the 5 states after (a lost one is covered within 80 ms), and once
                // a second (a new player, or one that missed all five).
                int with_gear = memcmp(st.gear, gear_sent, COOP_STATE_GEAR) != 0;
                if (with_gear) memcpy(gear_sent, st.gear, COOP_STATE_GEAR), gear_left = 5;
                if (gear_left > 0) with_gear = 1, gear_left--;
                if (now - gear_ns >= 1000000000ull) with_gear = 1;
                if (with_gear) gear_ns = now;
                for (int i = 1; i <= COOP_MAX_PLAYERS; i++) st.pose_keys[i - 1] = coop_link_pose_held(lw, i);   // (the net thread's: it decodes the poses)
                header(buf, COOP_PKT_STATE);
                int len = state_pack(&st, buf + COOP_PKT_HEADER, with_gear);
                net_send(&sim, s, buf, COOP_PKT_HEADER + len, res);
            }
            // Once a second (every 60th pass), state or none: keep the relay's seat. (Counted by the states sent, it
            // went once and never again while there was no state, and the relay let the seat go, code review.)
            if (++beat % 60 == 0) {
                hello(buf, name);
                net_send(&sim, s, buf, COOP_PKT_HEADER + COOP_HELLO_LEN, res);
            }
        }
        if (my_id) {   // queued hits, as they come
            uint8_t w[COOP_PKT_HEADER + COOP_HIT_MAX];
            int nh = 0;
            static __thread struct { uint8_t d[COOP_HIT_MAX]; int len; } hits[HITQ];   // (per thread: a left session's thread may still run beside the new one's)
            plat_mutex_lock(&lock);
            for (int i = 0; i < hit_out_n; i++) memcpy(hits[i].d, hit_out[i].d, hit_out[i].len), hits[i].len = hit_out[i].len;
            nh = hit_out_n, hit_out_n = 0;
            plat_mutex_unlock(&lock);
            uint8_t pp[COOP_PKT_HEADER + COOP_POSE_MAX];
            int pl = 0;
            plat_mutex_lock(&lock);
            int pkey = 0, nreps = 0;
            uint32_t reps[COOP_MAX_PLAYERS];   // (the other players' reports of the keys they hold of this player's)
            if (pose_out_new) memcpy(pp + COOP_PKT_HEADER, pose_out, pose_out_len), pl = pose_out_len, pkey = pose_out_key, pose_out_new = pose_out_key = 0;
            int me = my_id;   // (read once: coop_net_leave sets it to 0 before it takes the lock, and pose_keys[-1] read cam_have; the review of 1b64c7348)
            for (int i = 1; pl && me >= 1 && me <= COOP_MAX_PLAYERS && i <= COOP_MAX_PLAYERS; i++) if (i != me && others[i].live) reps[nreps++] = others[i].st.pose_keys[me - 1];
            plat_mutex_unlock(&lock);
            if (pl) {   // (the wire form: coop_link_pose_encode; a pose that does not read as one is not sent)
                static __thread uint8_t pw[COOP_PKT_HEADER + COOP_POSE_MAX];
                int wl = coop_link_pose_encode(lw, pp + COOP_PKT_HEADER, pl, pw + COOP_PKT_HEADER, COOP_POSE_MAX, pkey, reps, nreps);
                if (wl > 0) header(pw, COOP_PKT_POSE), net_send(&sim, s, pw, COOP_PKT_HEADER + wl, res);
            }
            {   // world objects: every queued packet
                static __thread uint8_t ob[COOP_PKT_HEADER + COOP_OBJS_PACKET_MAX];
                for (;;) {
                    int ol = 0;
                    plat_mutex_lock(&lock);
                    if (objs_out_n) {
                        memcpy(ob + COOP_PKT_HEADER, objs_out[0].d, objs_out[0].len), ol = objs_out[0].len;
                        memmove(objs_out, objs_out + 1, (size_t)(objs_out_n - 1) * sizeof objs_out[0]), objs_out_n--;
                    }
                    plat_mutex_unlock(&lock);
                    if (!ol) break;
                    header(ob, COOP_PKT_OBJS), net_send(&sim, s, ob, COOP_PKT_HEADER + ol, res);
                }
            }
            for (int i = 0; i < nh; i++) {
                header(w, COOP_PKT_HIT);
                memcpy(w + COOP_PKT_HEADER, hits[i].d, hits[i].len);
                net_send(&sim, s, w, COOP_PKT_HEADER + hits[i].len, res);
            }
            {   // contraption traffic: every queued packet, each to its destination (header byte 7)
                static __thread uint8_t cp[COOP_PKT_HEADER + COOP_CTR_MAX];
                for (;;) {
                    int cl = 0, to = 0;
                    plat_mutex_lock(&lock);
                    if (ctr_out_n) {
                        cl = ctr_out[ctr_out_head].len, to = ctr_out[ctr_out_head].peer;
                        memcpy(cp + COOP_PKT_HEADER, ctr_out[ctr_out_head].d, cl);
                        ctr_out_head = (ctr_out_head + 1) % COOP_CTR_QUEUE, ctr_out_n--;
                    }
                    plat_mutex_unlock(&lock);
                    if (!cl) break;
                    header(cp, COOP_PKT_CTR), cp[7] = (uint8_t)to;
                    net_send(&sim, s, cp, COOP_PKT_HEADER + cl, res);
                }
            }
        }
        struct sockaddr_storage from;
        socklen_t from_len = sizeof from;
        int n = (int)recvfrom(s, (char *)buf, sizeof buf, 0, (struct sockaddr *)&from, &from_len);
        // Only the relay's: any datagram that read as ours was taken, from anyone who could reach this port, and
        // could set this player's id or feed states, objects and hits (code review, 2026-11-06).
        if (n >= 0 && !same_addr(&from, from_len, res->ai_addr, (int)res->ai_addrlen)) continue;
        // The relay went quiet (the host left, or the network dropped) or never answered: end here and say why.
        uint64_t t_now = plat_now_ns();
        if ((joined && t_now - heard_ns > COOP_PEER_SILENCE_NS) || (!joined && t_now - started_ns > 15000000000ull)) {
            if (net_gen != gen) break;   // (left already: the new session's error stays)
            snprintf(last_error, sizeof last_error, joined ? "the session ended (the host left or cannot be reached)"
                                                           : "no answer from %s (check the address and the session code after it)", host);
            rt_log("coop net: %s", last_error);
            if (net_gen == gen) {
                net_active = 0, set_my_id(0);
                plat_mutex_lock(&lock);
                for (int i = 0; i <= COOP_MAX_PLAYERS; i++) set_live(i, 0);
                plat_mutex_unlock(&lock);
            }
            joined = 0;
            break;
        }
        if (net_gen != gen) break;
        {   // a player not heard for 6 s has gone (as the relay's own 5 s), whether or not its LEAVE came
            uint64_t tn = plat_now_ns();
            plat_mutex_lock(&lock);
            for (int i = 1; i <= COOP_MAX_PLAYERS; i++)
                if (others[i].live && tn - others[i].at_ns > COOP_PEER_SILENCE_NS) rt_log("coop net: player %d silent for 6 s: gone", i), set_live(i, 0);
            plat_mutex_unlock(&lock);
        }
        if (n < COOP_PKT_HEADER || memcmp(buf, "TKCO", 4) || buf[4] != COOP_NET_VERSION) continue;
        nr_count(1, buf, n);
        heard_ns = plat_now_ns();
        int kind = buf[5], id = buf[6];
        if (kind == COOP_PKT_WELCOME) {
            if (id < 1 || id > COOP_MAX_PLAYERS) continue;
            if (net_gen != gen) break;   // (a left session's thread does not set the new one's id)
            if (my_id != id) rt_log(my_id ? "coop net: the relay now calls this game player %d (was %d)" : "coop net: joined as player %d", id, my_id);
            joined = 1;
            set_my_id(id);
            uint32_t seated = 0;   // the relay's list of everyone else seated now
            for (int off = COOP_PKT_HEADER; off + 17 <= n; off += 17) {
                int other = buf[off];
                if (other < 1 || other > COOP_MAX_PLAYERS) continue;
                seated |= 1u << other;
                plat_mutex_lock(&lock);
            if (net_gen != gen) { plat_mutex_unlock(&lock); break; }   // (a left session's thread writes nothing)
                memcpy(others[other].name, buf + off + 1, 16);
                coop_name_clean(others[other].name, 16);
                plat_mutex_unlock(&lock);
            }
            // A player the relay no longer seats has left, though its LEAVE (sent once) was lost: it stayed here, a
            // frozen stand-in and a name, for the rest of the session (code review, 2026-11-17).
            plat_mutex_lock(&lock);
            if (net_gen != gen) { plat_mutex_unlock(&lock); break; }   // (a left session's thread writes nothing)
            for (int i = 1; i <= COOP_MAX_PLAYERS; i++)
                if (i != id && others[i].live && !(seated >> i & 1)) rt_log("coop net: player %d is no longer seated: gone", i), set_live(i, 0);
            plat_mutex_unlock(&lock);
        } else if (kind == COOP_PKT_STATE && id >= 1 && id <= COOP_MAX_PLAYERS) {
            NetState in;
            int with_gear = 0;
            if (!state_unpack(buf + COOP_PKT_HEADER, n - COOP_PKT_HEADER, &in, &with_gear)) {
                static int said;
                if (said++ < 5) rt_log("coop net: a state of player %d of %d bytes that does not read as one was dropped", id, n - COOP_PKT_HEADER);
                continue;
            }
            plat_mutex_lock(&lock);
            if (net_gen != gen) { plat_mutex_unlock(&lock); break; }   // (a left session's thread writes nothing)
            if (!with_gear) {
                if (!others[id].gear_have) { plat_mutex_unlock(&lock); continue; }   // (no gear yet: not shown before it comes)
                memcpy(in.gear, others[id].gear, COOP_STATE_GEAR);
            }
            if (!state_clean(&in)) {
                plat_mutex_unlock(&lock);
                static int said;
                if (said++ < 5) rt_log("coop net: a state of player %d with a place or rotation that is not a number was dropped", id);
                continue;
            }
            if (with_gear) memcpy(others[id].gear, in.gear, COOP_STATE_GEAR), others[id].gear_have = 1;
            if (!others[id].live) rt_log("coop net: player %d is here", id);
            others[id].st = in;
            others[id].at_ns = plat_now_ns();
            set_live(id, 1);
            plat_mutex_unlock(&lock);
        } else if (kind == COOP_PKT_POSE && id >= 1 && id <= COOP_MAX_PLAYERS && n - COOP_PKT_HEADER <= COOP_POSE_MAX) {
            static __thread uint8_t pd[COOP_POSE_MAX];   // (back to the pose coop_proxy_pack_mine packs; a delta whose key is not held is dropped)
            plat_mutex_lock(&lock);
            uint32_t pgen = presence_gen[id];
            plat_mutex_unlock(&lock);
            int dl = coop_link_pose_decode(lw, id, pgen, buf + COOP_PKT_HEADER, n - COOP_PKT_HEADER, pd, sizeof pd);
            if (dl <= 0) continue;
            plat_mutex_lock(&lock);
            if (net_gen != gen) { plat_mutex_unlock(&lock); break; }   // (a left session's thread writes nothing)
            memcpy(pose_in[id].d, pd, (size_t)dl), pose_in[id].len = dl, pose_in[id].at_ns = plat_now_ns();
            plat_mutex_unlock(&lock);
        } else if (kind == COOP_PKT_OBJS && id >= 1 && id <= COOP_MAX_PLAYERS && n - COOP_PKT_HEADER <= COOP_OBJS_PACKET_MAX) {
            plat_mutex_lock(&lock);
            if (net_gen != gen) { plat_mutex_unlock(&lock); break; }   // (a left session's thread writes nothing)
            if (objs_in_n < OBJQ) memcpy(objs_in[objs_in_n].d, buf + COOP_PKT_HEADER, n - COOP_PKT_HEADER), objs_in[objs_in_n].len = n - COOP_PKT_HEADER,
                                  objs_in[objs_in_n].from = id, objs_in_n++;
            plat_mutex_unlock(&lock);
        } else if (kind == COOP_PKT_HIT && id >= 1 && id <= COOP_MAX_PLAYERS && n - COOP_PKT_HEADER <= COOP_HIT_MAX) {
            plat_mutex_lock(&lock);
            if (net_gen != gen) { plat_mutex_unlock(&lock); break; }   // (a left session's thread writes nothing)
            if (hit_in_n < HITQ) memcpy(hit_in[hit_in_n].d, buf + COOP_PKT_HEADER, n - COOP_PKT_HEADER), hit_in[hit_in_n].len = n - COOP_PKT_HEADER,
                                 hit_in[hit_in_n].from = id, hit_in_n++;
            plat_mutex_unlock(&lock);
        } else if (kind == COOP_PKT_CTR && id >= 1 && id <= COOP_MAX_PLAYERS && n > COOP_PKT_HEADER && n - COOP_PKT_HEADER <= COOP_CTR_MAX) {
            plat_mutex_lock(&lock);
            if (net_gen != gen) { plat_mutex_unlock(&lock); break; }   // (a left session's thread writes nothing)
            if (ctr_in_n < COOP_CTR_QUEUE) {
                int at = (ctr_in_head + ctr_in_n++) % COOP_CTR_QUEUE;
                memcpy(ctr_in[at].d, buf + COOP_PKT_HEADER, n - COOP_PKT_HEADER), ctr_in[at].len = n - COOP_PKT_HEADER, ctr_in[at].peer = id;
            } else
                ctr_in_dropped++;
            plat_mutex_unlock(&lock);
        } else if (kind == COOP_PKT_LEAVE && id >= 1 && id <= COOP_MAX_PLAYERS) {
            plat_mutex_lock(&lock);
            if (net_gen != gen) { plat_mutex_unlock(&lock); break; }   // (a left session's thread writes nothing)
            if (others[id].live) rt_log("coop net: player %d left", id);
            set_live(id, 0);
            plat_mutex_unlock(&lock);
        }
    }
    // Left (coop_net_leave, or a new join): say bye so the others drop this player at once.
    if (joined) {
        header(buf, COOP_PKT_BYE);
        sendto(s, (const char *)buf, COOP_PKT_HEADER, 0, res->ai_addr, (int)res->ai_addrlen);
    }
    closesocket(s);
    freeaddrinfo(res);
    free(sim.q);   // (what was still in flight is lost, as on a link that closes)
    coop_link_pose_free(lw);
    rt_log("coop net: left %s", host);
}

void coop_net_leave(void) {
    net_gen++;
    net_active = 0;
    set_my_id(0);
    plat_mutex_lock(&lock);
    for (int i = 0; i <= COOP_MAX_PLAYERS; i++) set_live(i, 0);
    mine_set = 0, hit_out_n = hit_in_n = 0, objs_out_n = objs_in_n = 0;
    ctr_out_n = ctr_in_n = 0;
    // (and what was waiting to go or came for the last session: its pose went first in the next one, code review
    // 2026-11-06)
    pose_out_new = pose_out_key = 0;
    for (int i = 0; i <= COOP_MAX_PLAYERS; i++) pose_in[i].len = 0, pose_in[i].at_ns = 0, others[i].name[0] = 0;
    plat_mutex_unlock(&lock);
}

void coop_net_join(const char *relay, const char *name) {
    coop_net_leave();
    started = 1;
    // (the hooks' addresses and what the syncs read are 1.4.3's; every co-op layer waits for a session, so with none the
    // game runs as alone: coop_spawn.c coop_hook and coop_tick do nothing either)
    if (!coop_game_supported()) {
        snprintf(last_error, sizeof last_error, "co-op needs game version 1.4.3 (this is %d.%d.%d)", rt_game_version / 100, rt_game_version / 10 % 10, rt_game_version % 10);
        rt_log("coop net: %s", last_error);
        return;
    }
    // "host[:port] CODE": the address, then (after a space) the host's session code
    snprintf(target, sizeof target, "%s", relay);
    my_code[0] = 0;
    char *sp = strpbrk(target, " 	");
    if (sp) {
        *sp = 0;
        const char *c = sp + 1;
        while (*c == ' ' || *c == '	') c++;
        int k = 0;
        for (; c[k] && c[k] != ' ' && k < COOP_CODE_LEN; k++) my_code[k] = (char)(c[k] >= 'a' && c[k] <= 'z' ? c[k] - 32 : c[k]);
        my_code[k] = 0;
    }
    snprintf(my_name, sizeof my_name, "%s", name && *name ? name : "Player");
    last_error[0] = 0;
    net_active = 1;
    plat_thread_spawn(net_thread, (void *)(intptr_t)++net_gen, "coop-net", 0);
}

int coop_net_on(void) {
    if (!started) {   // TOTK_COOP_RELAY (the test scripts, play_two.ps1): join at start
        started = 1;
        const char *relay = cfg_get("TOTK_COOP_RELAY");
        if (relay && *relay) coop_net_join(relay, cfg_get("TOTK_COOP_NAME"));
    }
    return net_active;
}

const char *coop_net_target(void) { return net_active ? target : ""; }
const char *coop_net_error(void) { return last_error; }

// The other players here: their ids and names, up to max; returns how many.
int coop_net_players(int *ids, char (*names)[COOP_NAME_SIZE], int max) {
    int n = 0;
    plat_mutex_lock(&lock);
    for (int i = 1; i <= COOP_MAX_PLAYERS && n < max; i++)
        if (others[i].live && i != my_id) ids[n] = i, memcpy(names[n], others[i].name, COOP_NAME_SIZE), names[n][COOP_NAME_SIZE - 1] = 0, n++;
    plat_mutex_unlock(&lock);
    return n;
}

int coop_net_id(void) { return my_id; }

// The lowest player id among this game's own (when it has one) and the other players in_scope says yes to: the one
// game that decides for a group (who rolls a storm, who hosts a map's ground). The scope is the caller's: live, on
// one map, fresh.
int coop_net_lowest(int (*in_scope)(int id, void *u), void *u) {
    int low = my_id;
    for (int i = 1; i <= COOP_MAX_PLAYERS && (!low || i < low); i++)
        if (i != my_id && in_scope(i, u)) low = i;
    return low;
}

void coop_net_publish(const NetState *st) {
    plat_mutex_lock(&lock);
    mine = *st;
    mine_set = 1;
    plat_mutex_unlock(&lock);
}

int coop_net_remote(int id, NetState *out, uint64_t *age_ns) {
    if (id < 1 || id > COOP_MAX_PLAYERS || id == my_id) return 0;
    plat_mutex_lock(&lock);
    int live = others[id].live;
    if (live) {
        *out = others[id].st;
        *age_ns = plat_now_ns() - others[id].at_ns;
    }
    plat_mutex_unlock(&lock);
    return live;
}

void coop_net_pose_send(const void *data, int len, int key) {
    if (len <= 0 || len > COOP_POSE_MAX) return;
    plat_mutex_lock(&lock);
    memcpy(pose_out, data, len), pose_out_len = len, pose_out_new = 1, pose_out_key = key;
    plat_mutex_unlock(&lock);
}

int coop_net_pose(int id, void *out, int max, uint64_t *age_ns) {
    if (id < 1 || id > COOP_MAX_PLAYERS) return 0;
    plat_mutex_lock(&lock);
    int n = pose_in[id].len <= max ? pose_in[id].len : 0;
    if (n) memcpy(out, pose_in[id].d, n), *age_ns = plat_now_ns() - pose_in[id].at_ns;
    plat_mutex_unlock(&lock);
    return n;
}

void coop_net_objs_send(const void *data, int len) {
    if (len <= 0 || len > COOP_OBJS_PACKET_MAX) return;
    plat_mutex_lock(&lock);
    if (objs_out_n < OBJQ) memcpy(objs_out[objs_out_n].d, data, len), objs_out[objs_out_n].len = len, objs_out_n++;
    plat_mutex_unlock(&lock);
}

int coop_net_objs_take(void *out, int max, int *from) {
    plat_mutex_lock(&lock);
    int n = 0;
    if (objs_in_n) {
        n = objs_in[0].len <= max ? objs_in[0].len : 0;
        if (n) memcpy(out, objs_in[0].d, n);
        *from = objs_in[0].from;
        memmove(objs_in, objs_in + 1, (size_t)(objs_in_n - 1) * sizeof objs_in[0]), objs_in_n--;
        if (!n) n = -1;
    }
    plat_mutex_unlock(&lock);
    return n;
}

void coop_net_hit_send(const void *data, int len) {
    if (len < 0 || len > COOP_HIT_MAX) return;
    plat_mutex_lock(&lock);
    if (hit_out_n < HITQ) memcpy(hit_out[hit_out_n].d, data, len), hit_out[hit_out_n].len = len, hit_out_n++;
    plat_mutex_unlock(&lock);
}

int coop_net_hit_take(void *out, int max, int *from) {
    plat_mutex_lock(&lock);
    int n = 0;
    if (hit_in_n) {
        n = hit_in[0].len <= max ? hit_in[0].len : 0;
        memcpy(out, hit_in[0].d, n), *from = hit_in[0].from;
        memmove(hit_in, hit_in + 1, (size_t)(hit_in_n - 1) * sizeof hit_in[0]), hit_in_n--;
        if (!n) n = -1;   // dropped (too big): keep the caller looping
    }
    plat_mutex_unlock(&lock);
    return n;
}

int coop_net_ctr_send(int to, const void *data, int len) {
    if (len <= 0 || len > COOP_CTR_MAX || to < 0 || to > COOP_MAX_PLAYERS || !my_id) return 0;
    plat_mutex_lock(&lock);
    int ok = ctr_out_n < COOP_CTR_QUEUE;
    if (ok) {
        int at = (ctr_out_head + ctr_out_n++) % COOP_CTR_QUEUE;
        memcpy(ctr_out[at].d, data, len), ctr_out[at].len = len, ctr_out[at].peer = to;
    } else
        ctr_out_dropped++;
    plat_mutex_unlock(&lock);
    return ok;
}

int coop_net_ctr_take(void *out, int max, int *from) {
    plat_mutex_lock(&lock);
    int n = 0;
    while (ctr_in_n && !n) {   // (one too big for the caller is dropped and counted, never handed on cut)
        int at = ctr_in_head;
        ctr_in_head = (ctr_in_head + 1) % COOP_CTR_QUEUE, ctr_in_n--;
        if (ctr_in[at].len > max) { ctr_in_dropped++; continue; }
        n = ctr_in[at].len, memcpy(out, ctr_in[at].d, n), *from = ctr_in[at].peer;
    }
    plat_mutex_unlock(&lock);
    return n;
}

void coop_net_ctr_drops(uint32_t *out_dropped, uint32_t *in_dropped) {
    plat_mutex_lock(&lock);
    *out_dropped = ctr_out_dropped, *in_dropped = ctr_in_dropped;
    plat_mutex_unlock(&lock);
}

uint32_t coop_net_session(void) { return session_gen; }

uint32_t coop_net_presence(int id) {
    if (id < 1 || id > COOP_MAX_PLAYERS) return 0;
    plat_mutex_lock(&lock);
    uint32_t g = presence_gen[id];
    plat_mutex_unlock(&lock);
    return g;
}

int coop_net_live(int id) {
    if (id < 1 || id > COOP_MAX_PLAYERS || id == my_id) return 0;
    plat_mutex_lock(&lock);
    int live = others[id].live;
    plat_mutex_unlock(&lock);
    return live;
}

// A name from the network shown or logged here: control bytes become '?', and it ends at n bytes.
void coop_name_clean(char *s, int n) {
    for (int i = 0; i < n && s[i]; i++)
        if ((unsigned char)s[i] < 0x20 || s[i] == 0x7f) s[i] = '?';
}
