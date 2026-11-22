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
#include "coop_net.h"
#include "host.h"
#include "platform/platform.h"

enum { HELLO = 1, WELCOME = 2, STATE = 3, LEAVE = 4, BYE = 5, WORLD = 6, HIT = 7, POSE = 8, OBJS = 9, EPOSE = 10, CTR = 11,
       VERSION = COOP_NET_VERSION, HEADER = 8 };

static PlatMutex lock = PLAT_MUTEX_INIT;
static NetState mine;                 // lock
static int mine_set;                  // lock
static struct { NetState st; uint64_t at_ns; int live; char name[17]; } others[COOP_MAX_PLAYERS + 1];   // lock; by id
static _Atomic int my_id;            // 0 until WELCOME
static int started;                   // the settings were looked at (TOTK_COOP_RELAY joins at start)
static _Atomic int net_gen;          // a new value stops the running network thread (atomics: a C11 data race otherwise)
static volatile int net_active;       // a network thread runs (joined or joining)
static char target[256], my_name[17];   // the relay host[:port], this player's name; set before a thread starts
static char my_code[COOP_CODE_LEN + 1];  // the host's session code typed after the address ("" none): sent in HELLO
static char last_error[160];           // why the last join failed ("" none)
// HIT packets both ways, queued (coop_world.c hands them to their syncs). Kinds 6 (WORLD) and 10 (EPOSE) were the
// older enemy sync's; a packet of either is dropped.
// The skeleton pose (coop_world.c packs it): this player's latest out, each other player's latest in.
static uint8_t pose_out[COOP_POSE_MAX];   // lock
static int pose_out_len, pose_out_new;   // lock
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
    if (!live) others[id].name[0] = 0;   // (a new player given this id was shown with the one before's name)
}

static void header(uint8_t *p, int kind) { memcpy(p, "TKCO", 4), p[4] = VERSION, p[5] = (uint8_t)kind, p[6] = (uint8_t)my_id, p[7] = 0; }
// HELLO: this player's name (16 bytes) and the host's session code (COOP_CODE_LEN bytes), each NUL padded.
static void hello(uint8_t *p, const char *name) {
    header(p, HELLO);
    memset(p + HEADER, 0, COOP_HELLO_LEN);
    snprintf((char *)p + HEADER, 16, "%s", name ? name : "Player");
    memcpy(p + HEADER + 16, my_code, strlen(my_code));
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
    if (!ok) st->flags &= ~(1u << 11), memset(st->shield_pos, 0, sizeof st->shield_pos), memset(st->shield_q, 0, sizeof st->shield_q);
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
    if (st->world_us < -1 || st->world_us > (int64_t)1 << 50) st->world_us = -1;
    for (int k = 0; k < 6; k++) st->gear[k][31] = 0;
    for (int k = 0; k < 3; k++) st->fuse[k][31] = 0;
    st->character[sizeof st->character - 1] = 0;
    return 1;
}

// ---- Test: an internet link simulated on this game's sends (TOTK_COOP_TEST_NET=<delay ms>,<jitter ms>,<loss %>) ----
// Every test ran both games on one PC, where a packet reaches the other game in well under a millisecond and none is
// lost. With this set, every packet this game sends (to the relay, so to every other game) is held for <delay> ms plus
// a jitter drawn evenly from -<jitter> to +<jitter> ms, or dropped with a chance of <loss> percent, before it goes out.
// Set in both games, each direction gets it once: 100,20,1 is a 200 ms round trip. Packets leave in the order they
// were sent (a release never comes before the one before it): the receive keeps the latest state and the transport's
// latest-only slots keep whatever came last, so a real path's rare reordering is not modelled. A release happens at the
// network thread's next pass, which waits on a receive of at most 4 ms. Unset: no queue is made and every send goes out
// at once. The queue's 1,024 packets hold over a second of this game's traffic at its busiest (about 200 packets a
// second); a packet that finds it full is counted as lost.
#define SIM_Q 1024
typedef struct { uint64_t due, at; int len; uint8_t d[8192]; } SimPkt;
typedef struct {
    SimPkt *q;                         // NULL: off
    int head, n, peak;
    uint64_t delay_ns, jitter_ns, last_due, rng, said_ns;
    double loss;                       // 0..1
    uint64_t sent, lost, full, added_ns;   // (the last 5 s, for the log line)
} NetSim;
static uint64_t sim_rand(NetSim *k) {   // splitmix64
    uint64_t z = (k->rng += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull, z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}
static void sim_init(NetSim *k, const char *name) {
    memset(k, 0, sizeof *k);
    const char *e = cfg_get("TOTK_COOP_TEST_NET");
    if (!e || !*e) return;
    double d = 0, j = 0, l = 0;
    if (sscanf(e, "%lf,%lf,%lf", &d, &j, &l) < 1 || !(d >= 0 && d <= 2000 && j >= 0 && j <= 1000 && l >= 0 && l <= 100)) {
        rt_log("coop net: test: TOTK_COOP_TEST_NET=%s is not <delay ms>,<jitter ms>,<loss %%> (delay to 2000, jitter to 1000, loss to 100): off", e);
        return;
    }
    if (d == 0 && j == 0 && l == 0) { rt_log("coop net: test: simulated link 0,0,0: off"); return; }
    k->q = malloc(sizeof(SimPkt) * SIM_Q);
    if (!k->q) { rt_log("coop net: test: no memory for the simulated link: off"); return; }
    k->delay_ns = (uint64_t)(d * 1e6), k->jitter_ns = (uint64_t)(j * 1e6), k->loss = l / 100.0;
    k->rng = plat_now_ns() ^ ((uint64_t)(uintptr_t)k << 17);
    for (const char *c = name ? name : ""; *c; c++) k->rng = k->rng * 31 + (uint8_t)*c;
    k->said_ns = plat_now_ns();
    rt_log("coop net: test: simulated link on this game's sends: delay %.0f ms, jitter +-%.0f ms, loss %.2f %% (order kept; seed %016llx)",
           d, j, l, (unsigned long long)k->rng);
}
static void net_send(NetSim *k, Sock s, const uint8_t *p, int len, const struct addrinfo *to) {
    if (!k->q) { sendto(s, (const char *)p, len, 0, to->ai_addr, (int)to->ai_addrlen); return; }
    if (len <= 0 || len > (int)sizeof k->q[0].d) return;
    if (k->loss > 0 && (double)(sim_rand(k) >> 11) * (1.0 / 9007199254740992.0) < k->loss) { k->lost++; return; }
    if (k->n == SIM_Q) { k->lost++, k->full++; return; }
    uint64_t now = plat_now_ns();
    int64_t add = (int64_t)k->delay_ns;
    if (k->jitter_ns) add += (int64_t)(sim_rand(k) % (2 * k->jitter_ns + 1)) - (int64_t)k->jitter_ns;
    uint64_t due = now + (uint64_t)(add > 0 ? add : 0);
    if (due < k->last_due) due = k->last_due;   // (order kept)
    k->last_due = due;
    SimPkt *q = &k->q[(k->head + k->n++) % SIM_Q];
    q->due = due, q->at = now, q->len = len, memcpy(q->d, p, (size_t)len);
    if (k->n > k->peak) k->peak = k->n;
}
// The packets due now go out (each pass of the network thread, before its receive), and the 5 s line.
static void sim_flush(NetSim *k, Sock s, const struct addrinfo *to) {
    if (!k->q) return;
    uint64_t now = plat_now_ns();
    while (k->n && k->q[k->head].due <= now) {
        sendto(s, (const char *)k->q[k->head].d, k->q[k->head].len, 0, to->ai_addr, (int)to->ai_addrlen);
        k->added_ns += now - k->q[k->head].at, k->head = (k->head + 1) % SIM_Q, k->n--, k->sent++;
    }
    if (now - k->said_ns >= 5000000000ull) {
        rt_log("coop net: test: link, the last 5 s: %llu packets sent, %llu lost (%llu of them the queue full), held %.1f ms on average, the queue's peak %d",
               (unsigned long long)k->sent, (unsigned long long)k->lost, (unsigned long long)k->full,
               k->sent ? (double)k->added_ns / 1e6 / (double)k->sent : 0.0, k->peak);
        k->said_ns = now, k->sent = k->lost = k->full = k->added_ns = 0, k->peak = k->n;
    }
}

static void net_thread(void *arg) {
    int gen = (int)(intptr_t)arg;
    const char *name = my_name;
    char host[256];
    snprintf(host, sizeof host, "%s", target);
    const char *port = "41900";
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
    rt_log("coop net: relay %s:%s, name \"%s\"", host, port, name ? name : "Player");
    uint64_t last_hello = 0, last_state = 0, seq = 0, beat = 0, started_ns = plat_now_ns(), heard_ns = 0;
    int joined = 0;   // a WELCOME came: say bye on leaving
    uint8_t buf[8192];
    NetSim sim;   // (per thread: a left session's thread may still run beside the new one's)
    sim_init(&sim, name);
    while (net_gen == gen) {
        sim_flush(&sim, s, res);   // (here, before the receive and the continues after it)
        uint64_t now = plat_now_ns();
        if (!my_id && now - last_hello > 1000000000ull) {
            last_hello = now;
            hello(buf, name);
            net_send(&sim, s, buf, HEADER + COOP_HELLO_LEN, res);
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
                header(buf, STATE);
                memcpy(buf + HEADER, &st, sizeof st);
                net_send(&sim, s, buf, HEADER + (int)sizeof st, res);
            }
            // Once a second (every 60th pass), state or none: keep the relay's seat. (Counted by the states sent, it
            // went once and never again while there was no state, and the relay let the seat go, code review.)
            if (++beat % 60 == 0) {
                hello(buf, name);
                net_send(&sim, s, buf, HEADER + COOP_HELLO_LEN, res);
            }
        }
        if (my_id) {   // queued hits, as they come
            uint8_t w[HEADER + COOP_HIT_MAX];
            int nh = 0;
            static __thread struct { uint8_t d[COOP_HIT_MAX]; int len; } hits[HITQ];   // (per thread: a left session's thread may still run beside the new one's)
            plat_mutex_lock(&lock);
            for (int i = 0; i < hit_out_n; i++) memcpy(hits[i].d, hit_out[i].d, hit_out[i].len), hits[i].len = hit_out[i].len;
            nh = hit_out_n, hit_out_n = 0;
            plat_mutex_unlock(&lock);
            uint8_t pp[HEADER + COOP_POSE_MAX];
            int pl = 0;
            plat_mutex_lock(&lock);
            if (pose_out_new) memcpy(pp + HEADER, pose_out, pose_out_len), pl = pose_out_len, pose_out_new = 0;
            plat_mutex_unlock(&lock);
            if (pl) header(pp, POSE), net_send(&sim, s, pp, HEADER + pl, res);
            {   // world objects: every queued packet
                static __thread uint8_t ob[HEADER + COOP_OBJS_PACKET_MAX];
                for (;;) {
                    int ol = 0;
                    plat_mutex_lock(&lock);
                    if (objs_out_n) {
                        memcpy(ob + HEADER, objs_out[0].d, objs_out[0].len), ol = objs_out[0].len;
                        memmove(objs_out, objs_out + 1, (size_t)(objs_out_n - 1) * sizeof objs_out[0]), objs_out_n--;
                    }
                    plat_mutex_unlock(&lock);
                    if (!ol) break;
                    header(ob, OBJS), net_send(&sim, s, ob, HEADER + ol, res);
                }
            }
            for (int i = 0; i < nh; i++) {
                header(w, HIT);
                memcpy(w + HEADER, hits[i].d, hits[i].len);
                net_send(&sim, s, w, HEADER + hits[i].len, res);
            }
            {   // contraption traffic: every queued packet, each to its destination (header byte 7)
                static __thread uint8_t cp[HEADER + COOP_CTR_MAX];
                for (;;) {
                    int cl = 0, to = 0;
                    plat_mutex_lock(&lock);
                    if (ctr_out_n) {
                        cl = ctr_out[ctr_out_head].len, to = ctr_out[ctr_out_head].peer;
                        memcpy(cp + HEADER, ctr_out[ctr_out_head].d, cl);
                        ctr_out_head = (ctr_out_head + 1) % COOP_CTR_QUEUE, ctr_out_n--;
                    }
                    plat_mutex_unlock(&lock);
                    if (!cl) break;
                    header(cp, CTR), cp[7] = (uint8_t)to;
                    net_send(&sim, s, cp, HEADER + cl, res);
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
        if ((joined && t_now - heard_ns > 6000000000ull) || (!joined && t_now - started_ns > 15000000000ull)) {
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
                if (others[i].live && tn - others[i].at_ns > 6000000000ull) rt_log("coop net: player %d silent for 6 s: gone", i), set_live(i, 0);
            plat_mutex_unlock(&lock);
        }
        if (n < HEADER || memcmp(buf, "TKCO", 4) || buf[4] != VERSION) continue;
        heard_ns = plat_now_ns();
        int kind = buf[5], id = buf[6];
        if (kind == WELCOME) {
            if (id < 1 || id > COOP_MAX_PLAYERS) continue;
            if (net_gen != gen) break;   // (a left session's thread does not set the new one's id)
            if (my_id != id) rt_log(my_id ? "coop net: the relay now calls this game player %d (was %d)" : "coop net: joined as player %d", id, my_id);
            joined = 1;
            set_my_id(id);
            uint32_t seated = 0;   // the relay's list of everyone else seated now
            for (int off = HEADER; off + 17 <= n; off += 17) {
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
        } else if (kind == STATE && id >= 1 && id <= COOP_MAX_PLAYERS && n >= HEADER + (int)sizeof(NetState)) {
            NetState in;
            memcpy(&in, buf + HEADER, sizeof in);
            if (!state_clean(&in)) {
                static int said;
                if (said++ < 5) rt_log("coop net: a state of player %d with a place or rotation that is not a number was dropped", id);
                continue;
            }
            plat_mutex_lock(&lock);
            if (net_gen != gen) { plat_mutex_unlock(&lock); break; }   // (a left session's thread writes nothing)
            if (!others[id].live) rt_log("coop net: player %d is here", id);
            others[id].st = in;
            others[id].at_ns = plat_now_ns();
            set_live(id, 1);
            plat_mutex_unlock(&lock);
        } else if (kind == POSE && id >= 1 && id <= COOP_MAX_PLAYERS && n - HEADER <= COOP_POSE_MAX) {
            plat_mutex_lock(&lock);
            if (net_gen != gen) { plat_mutex_unlock(&lock); break; }   // (a left session's thread writes nothing)
            memcpy(pose_in[id].d, buf + HEADER, n - HEADER), pose_in[id].len = n - HEADER, pose_in[id].at_ns = plat_now_ns();
            plat_mutex_unlock(&lock);
        } else if (kind == OBJS && id >= 1 && id <= COOP_MAX_PLAYERS && n - HEADER <= COOP_OBJS_PACKET_MAX) {
            plat_mutex_lock(&lock);
            if (net_gen != gen) { plat_mutex_unlock(&lock); break; }   // (a left session's thread writes nothing)
            if (objs_in_n < OBJQ) memcpy(objs_in[objs_in_n].d, buf + HEADER, n - HEADER), objs_in[objs_in_n].len = n - HEADER,
                                  objs_in[objs_in_n].from = id, objs_in_n++;
            plat_mutex_unlock(&lock);
        } else if (kind == HIT && id >= 1 && id <= COOP_MAX_PLAYERS && n - HEADER <= COOP_HIT_MAX) {
            plat_mutex_lock(&lock);
            if (net_gen != gen) { plat_mutex_unlock(&lock); break; }   // (a left session's thread writes nothing)
            if (hit_in_n < HITQ) memcpy(hit_in[hit_in_n].d, buf + HEADER, n - HEADER), hit_in[hit_in_n].len = n - HEADER,
                                 hit_in[hit_in_n].from = id, hit_in_n++;
            plat_mutex_unlock(&lock);
        } else if (kind == CTR && id >= 1 && id <= COOP_MAX_PLAYERS && n > HEADER && n - HEADER <= COOP_CTR_MAX) {
            plat_mutex_lock(&lock);
            if (net_gen != gen) { plat_mutex_unlock(&lock); break; }   // (a left session's thread writes nothing)
            if (ctr_in_n < COOP_CTR_QUEUE) {
                int at = (ctr_in_head + ctr_in_n++) % COOP_CTR_QUEUE;
                memcpy(ctr_in[at].d, buf + HEADER, n - HEADER), ctr_in[at].len = n - HEADER, ctr_in[at].peer = id;
            } else
                ctr_in_dropped++;
            plat_mutex_unlock(&lock);
        } else if (kind == LEAVE && id >= 1 && id <= COOP_MAX_PLAYERS) {
            plat_mutex_lock(&lock);
            if (net_gen != gen) { plat_mutex_unlock(&lock); break; }   // (a left session's thread writes nothing)
            if (others[id].live) rt_log("coop net: player %d left", id);
            set_live(id, 0);
            plat_mutex_unlock(&lock);
        }
    }
    // Left (coop_net_leave, or a new join): say bye so the others drop this player at once (not held by the simulated
    // link: the thread ends here).
    if (joined) {
        header(buf, BYE);
        sendto(s, (const char *)buf, HEADER, 0, res->ai_addr, (int)res->ai_addrlen);
    }
    closesocket(s);
    freeaddrinfo(res);
    free(sim.q);   // (packets still held are dropped with the session)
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
    pose_out_new = 0;
    for (int i = 0; i <= COOP_MAX_PLAYERS; i++) pose_in[i].len = 0, pose_in[i].at_ns = 0, others[i].name[0] = 0;
    plat_mutex_unlock(&lock);
}

void coop_net_join(const char *relay, const char *name) {
    coop_net_leave();
    started = 1;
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
int coop_net_players(int *ids, char (*names)[17], int max) {
    int n = 0;
    plat_mutex_lock(&lock);
    for (int i = 1; i <= COOP_MAX_PLAYERS && n < max; i++)
        if (others[i].live && i != my_id) ids[n] = i, memcpy(names[n], others[i].name, 17), names[n][16] = 0, n++;
    plat_mutex_unlock(&lock);
    return n;
}

int coop_net_id(void) { return my_id; }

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

void coop_net_pose_send(const void *data, int len) {
    if (len <= 0 || len > COOP_POSE_MAX) return;
    plat_mutex_lock(&lock);
    memcpy(pose_out, data, len), pose_out_len = len, pose_out_new = 1;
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
