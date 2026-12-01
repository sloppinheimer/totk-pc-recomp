// Co-op: the contraption channel (docs/coop/entity-sync.md, sections 6.1, 10.6, 12 and 13). Incarnations, a
// reliable layer over the net layer's CTR packets, latest-only slots for streamed state, and the heartbeat (HB).
//
// It runs on the co-op poll (coop_spawn.c, "T2" in the plan), which also runs in menus and loads, and makes no guest
// calls. Everything here is behind one lock; callers on other threads only copy in or out.
//
// Packets: a 24-byte header (CtrHdr) and a payload. Each player is named by its incarnation, a random 64-bit value drawn
// whenever this game joins a session (and, later, at each save load); the relay id is only the route, since the relay
// hands a freed id to the next player who joins. A packet from a known relay id with another incarnation is a new
// player: everything kept for the old one is dropped.
//
// Reliable messages travel in streams, one per (sender, receiver, channel), with two channels: control and bulk, so
// control never waits behind bulk. A stream numbers its messages; the receiver keeps every message it acknowledges
// until it has handed it on in order, and acknowledges nothing it could not keep, so the sender sends it again. What a
// full inbox holds back is handed on at the next tick that finds room (hand_on_all).
// Unreliable messages (streamed state, HB, census) go to "latest per (sender, type, key)" slots instead of a queue;
// their key is the payload's first 8 bytes.
//
// A lost message (docs/coop/internet-play.md). A stream hands its messages on in order, so one lost message holds every
// later one on its stream until it comes again. Sent again only at its timeout (1.5 srtt + 4 rttvar), that was 330 to
// 760 ms at an 80 to 150 ms round trip with 1 % loss, in 40 to 50 % of the 5 s windows (build/inet-80, inet-150).
// So a control message (channel 0: the enemy sync's, claims, hits) of up to DUP_MAX bytes is sent again DUP_NS after
// its first send, and a third time 2 DUP_NS after it while its stream has at most DUP_FLIGHT in flight: a loss then
// costs nothing unless it takes every send. A real link loses in bursts, which take sends close together, so the copies
// are spread over a burst's length, not 10 ms apart as they were (a copy at the next tick, one or two packets later).
// tests/coop_ctr_loss_test.c case 7 measures it: both ends of this file over a 150 ms round trip losing 1 % in bursts,
// by packet (2 to 5 in a row) and by time (outages of 5 to 60 ms). Messages waiting over a round trip more than the
// one-way delay, out of 6000 lone ones every 50 ms and 6000 in bursts of 40 every 2 s, the mean of 10 seeds: with one
// copy at 10 ms while 16 or fewer were in flight (bursts sent once), lone 124 and 92, bursts 406 and 92; with these, lone
// 54 and 11, bursts 21 and 12. Its cost there: 13.8 KiB/s of reliable data against 8.2. A burst gets its one copy too:
// a lost message of a burst held all after it about 1.4 round trips; its third send it does not get, nor does the bulk
// channel any. The copies are no new tries: the round trip is still timed from the first send (a copy that alone
// arrived adds up to 2 DUP_NS to one sample), and the receiver drops the later ones as repeats, as it drops any, so an
// older build takes them as it did. An ACK is sent again once, ACK_AGAIN_NS after it, unless a newer one went meanwhile: a lost ACK
// of a stream that then goes quiet was answered only by the message's timeout and a repeat (build/inet-150f: the
// sender's longest wait for an ACK stayed near 500 ms with the copies on). Otherwise a message is also sent again as soon as an ACK shows a message sent after it arrived and it did not, and one round trip
// and a quarter have gone by since it was sent (the time its own ACK would have taken; the quarter for a path that
// reorders): about a round trip after the loss, not a timeout and a round trip. That send does not double the next
// timeout, as a timeout's does: the path is not slow, one packet was lost. And an ACK reports every message of the window
// (64) past the first missing one; it reported 32, so in a burst the 33rd to 63rd past a loss, already kept by the
// receiver, were sent again at the timeout (69 needless sends in one 5 s window of build/inet-80's game B).

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctr.h"
#include "coop_net.h"
#include "host.h"
#include "platform/platform.h"

int64_t frame_step_world_us(void);

typedef struct {
    char magic[4];       // "CTR1"
    uint8_t type, flags;   // flags: COOP_CTR_RELIABLE, COOP_CTR_SPEC, COOP_CTR_BULK
    uint16_t gen;          // the link's stream generation ("Streams started again", below); 0 from an older build
    uint64_t inc;        // the sender's incarnation
    uint16_t seq, ack;   // a reliable message's number in its stream; (ACK messages carry theirs in the payload)
    uint32_t ack_bits;
} CtrHdr;
_Static_assert(sizeof(CtrHdr) == 24, "CTR header size");

typedef struct {   // an ACK's payload: the stream's next expected number, which later ones arrived, the delay
    uint8_t chan, pad;
    uint16_t next;
    uint32_t bits;       // bit i: message next + 1 + i is kept
    uint32_t delay_us;   // from the newest arrival to this ACK
    uint32_t bits_hi;    // bit i: message next + 33 + i is kept (added 2026-11-25: an older build's ACK is the first 12
                         // bytes, read with this 0; an older build reads the first 12 of this one)
} CtrAck;
#define CTR_ACK_OLD 12   // (the ACK's length before bits_hi)
#define DUP_NS 20000000ull   // a control message's second send, 20 ms after its first, and its third, 40 ms ("A lost message")
#define DUP_MAX 256          // ... when it is no longer than this
#define DUP_FLIGHT 16        // ... and for the third, while its stream has no more than this in flight
#define ACK_AGAIN_NS 10000000ull   // an ACK's second send, 10 ms after it
_Static_assert(sizeof(CtrAck) == 16, "CTR ACK size");

#define WIN 64        // messages in flight per stream (and kept out of order per stream)
#define PENDING 128   // messages waiting for room in the window, per stream
#define INBOX 256     // reliable messages handed on in order, waiting for the game side
#define SLOTS 1024    // latest-only slots (the entity sync keeps one pose per island of each player: coop_ent_own.c)
#define PAYLOAD (COOP_CTR_MAX - (int)sizeof(CtrHdr))

typedef struct { uint16_t seq; uint8_t type, flags; int len, tries, early, dup; uint64_t sent_ns, first_ns; uint8_t d[PAYLOAD]; } OutMsg;   // (early: sends on a later one's ACK; dup: its copies looked at, 0 to 2; "A lost message")
typedef struct { uint8_t type, flags; int len; uint8_t d[PAYLOAD]; } PendMsg;
typedef struct {
    uint16_t next;                 // the number the next new message gets
    int n;                         // in flight (win holds them by seq % WIN)
    uint8_t used[WIN];
    OutMsg win[WIN];
    PendMsg pend[PENDING];
    int pend_head, pend_n;
    uint64_t taken_ns;             // when an ACK last took a message ("A lost message")
    uint16_t taken_seq;            // the greatest number an ACK took
    uint8_t any_taken;
} OutStream;
typedef struct {
    uint16_t next;                 // the next number to hand on
    uint8_t have[WIN];             // kept, by seq % WIN (seq in [next, next + WIN))
    struct { uint8_t type, flags; int len; uint8_t d[PAYLOAD]; } buf[WIN];
    int ack_owed;
    uint64_t last_arrival_ns;
    uint64_t ack_again_ns;         // when the last ACK goes again (0: not owed; "A lost message")
    uint64_t arr_ns[WIN];          // when each kept message arrived (the wait behind an earlier one, for the 5 s line)
} InStream;
typedef struct {
    uint64_t inc;                  // 0: not heard from yet
    uint32_t presence;             // coop_net_presence when last looked
    OutStream out[2];
    InStream in[2];
    double srtt, rttvar;           // seconds; srtt 0: no sample yet
    uint64_t hello_ns;             // HELLO_C sent to it (0 not yet)
    uint32_t resent, refused;      // counters for the log
    uint16_t gen;                  // the link's stream generation, kept across peer_reset ("Streams started again")
    uint64_t last_inc;             // the incarnation last heard on this id, kept across peer_reset
    uint64_t fresh_ns;             // a new incarnation first heard (generations meet at the greater, 2 s)
} Peer;

static PlatMutex lock = PLAT_MUTEX_INIT;
static Peer peers[COOP_MAX_PLAYERS + 1];   // by relay id
static uint64_t my_inc;
static uint32_t seen_session;
static struct { uint64_t inc; int id; uint8_t type, flags; int len; uint8_t d[PAYLOAD]; } inbox[INBOX];
static int inbox_head, inbox_n;
static struct { int id; uint8_t type; uint64_t key; uint64_t at_ns; int len; uint8_t d[PAYLOAD]; } slots[SLOTS];
// ---- A fair share for each player ------------------------------------------------------------------------------------
// The latest-only slots and the reliable inbox are every player's together, and with four or more one busy player could
// take them all: its streamed states pushed the others' out of the slots (the oldest went), and its reliable messages
// filled the inbox, where the others' then waited for a resend. Each player now has a floor of each, FAIR_SLOTS and
// FAIR_INBOX: one over its floor takes a free one only while the others' unfilled floors stay free, and a full store
// gives up a slot of the player most over its floor (its oldest), never one of a player under its floor. One player
// alone may use all of both, as before. Counted: slots taken from a player over its floor, messages held for another
// player's floor.
#define FAIR_SLOTS 96
#define FAIR_INBOX 24
static int slot_n[COOP_MAX_PLAYERS + 1], inbox_of[COOP_MAX_PLAYERS + 1];
static uint32_t stat_slot_fair, stat_inbox_fair;
static int fair_others(int id, const int *have, int floor) {   // (lock held) the room the other players here still have below their floor
    int room = 0;
    for (int i = 1; i <= COOP_MAX_PLAYERS; i++)
        if (i != id && peers[i].inc && have[i] < floor) room += floor - have[i];
    return room;
}
static struct { uint64_t inc; int id, joined; } events[64];
static int ev_head, ev_n;
static uint32_t stat_bad, stat_resent, stat_refused, stat_sent, stat_got, stat_restart, stat_stale, stat_slot_live_evict, stat_inbox_full, stat_gen_given, stat_bcast;
// (the streams' 5 s line, coop_ctr_tick: reliable messages given a number, the most in flight and the most waiting for
// the window in one stream, and the longest from a message's first send to its ACK, a lost one's wait included;
// reset at each line. docs/coop/internet-play.md: the queue's depth over a slow link)
static uint32_t win_msgs, win_most_flight, win_most_pend, win_most_resends, win_early, stat_early, win_dup, stat_dup, win_held;
static uint64_t win_most_held_ns;   // (the receiver's side: messages handed on later than they came, behind an earlier one, and the longest wait)
static uint64_t win_most_ack_ns;
static CoopCtrHb hb_mine;          // what this game's HB says beyond the clock (coop_ctr_hb_set)

static uint64_t mix64(uint64_t x) {   // splitmix64's finaliser
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}
static uint64_t draw_incarnation(void) {
    static uint64_t salt;
    uint64_t v = 0;
    while (!v) v = mix64(plat_unix_time_ns() ^ mix64(plat_now_ns() ^ ((uint64_t)plat_process_id() << 32) ^ ++salt));
    return v;
}

static void event(uint64_t inc, int id, int joined) {   // (lock held)
    if (ev_n == 64) ev_head = (ev_head + 1) % 64, ev_n--;   // (the oldest goes: a reader that never reads loses news)
    int at = (ev_head + ev_n++) % 64;
    events[at].inc = inc, events[at].id = id, events[at].joined = joined;
}

// ---- Streams started again ---------------------------------------------------------------------------------------------
// A player silent for 6 s is gone in this game (coop_net.c) and its streams go (presence_check, peer_reset), but the
// silence may be this game's view only: a one-way loss, or that game's states held up, while it heard this game all
// along and kept its streams. When its states came back, this game's streams began again at 0 and its stayed where they
// were: its reliable messages, numbered past this game's window, were refused for good, and this game's new ones, under
// the numbers it had handed on already, were taken there as repeats and dropped, both ways for the rest of the session
// [read: take_reliable, fill_window]. So each link has a generation, the same in both games: every packet carries it
// (CtrHdr.gen, two bytes that were padding), a game that lets a player's streams go adds one to it, and a game that hears
// a greater one from a player it knows starts its streams with that player again too, says that player left and came
// back (the readers above take it as a new player, as the other game does), and goes by the greater. A packet of a
// lower one was sent before that start and is dropped. A player first heard of (a new incarnation) takes the greater of
// the two at once, with nothing to start again. Counted: streams started again at a player's word, packets dropped as
// sent before a start. (Older builds send 0: not judged.)
static void peer_reset(int id) {   // (lock held) everything kept for that relay id goes
    slot_n[id] = 0;
    uint32_t presence = peers[id].presence;
    uint16_t gen = peers[id].gen;
    uint64_t last = peers[id].last_inc;
    memset(&peers[id], 0, sizeof peers[id]);
    uint16_t g2 = (uint16_t)(gen + 1);
    peers[id].presence = presence, peers[id].gen = g2 ? g2 : 1, peers[id].last_inc = last;
    for (int i = 0; i < SLOTS; i++)
        if (slots[i].id == id) slots[i].id = 0;
}
static void streams_restart(int id) {   // (lock held) a known player's streams begin again, as that player's did
    Peer *p = &peers[id];
    memset(p->out, 0, sizeof p->out), memset(p->in, 0, sizeof p->in);
}


static int slots_used(void) {   // (lock held for the count to be exact; read for the log)
    int n = 0;
    for (int i = 0; i < SLOTS; i++) n += slots[i].id != 0;
    return n;
}
static void raw_send(int to, const CtrHdr *h, const void *d, int len) {   // (lock held)
    uint8_t b[COOP_CTR_MAX];
    memcpy(b, h, sizeof *h);
    if (to >= 1 && to <= COOP_MAX_PLAYERS) {   // (the link's generation, whatever header was built: a resent message carries the newest)
        if (!peers[to].gen) peers[to].gen = 1;
        memcpy(b + offsetof(CtrHdr, gen), &peers[to].gen, 2);
    }
    if (len) memcpy(b + sizeof *h, d, len);
    if (coop_net_ctr_send(to, b, (int)sizeof *h + len)) stat_sent++;
}

static void header(CtrHdr *h, int type, int flags, uint16_t seq) {
    memset(h, 0, sizeof *h);
    memcpy(h->magic, "CTR1", 4), h->type = (uint8_t)type, h->flags = (uint8_t)flags, h->inc = my_inc, h->seq = seq;
}

static double rto_s(const Peer *p) {   // RTO = 1.5 SRTT + 4 RTTVAR, clamped to 80 ms .. 1 s (0.3 s before a sample)
    double r = p->srtt > 0 ? 1.5 * p->srtt + 4 * p->rttvar : 0.3;
    return r < 0.08 ? 0.08 : r > 1.0 ? 1.0 : r;
}

static void fill_window(int id, int ch) {   // (lock held) pending messages into the window, sent at once
    OutStream *o = &peers[id].out[ch];
    // Only while the slot of the next number is free: with message s lost and the ones after it acknowledged by the
    // ACK's bits, the count alone let number s + WIN go out into s's slot, s was never sent again, and the receiver,
    // still waiting for s, refused everything from then on (a two-game run through a relay losing 8 % of the packets,
    // 2026-11-16: one stream dead after a minute, "refused" rising by 30 a second).
    while (o->pend_n && o->n < WIN && !o->used[o->next % WIN]) {
        PendMsg *pm = &o->pend[o->pend_head];
        uint16_t seq = o->next++;
        OutMsg *m = &o->win[seq % WIN];
        o->used[seq % WIN] = 1, o->n++;
        m->seq = seq, m->type = pm->type, m->flags = pm->flags, m->len = pm->len, m->tries = 1, m->early = 0, m->dup = 0;
        memcpy(m->d, pm->d, pm->len);
        o->pend_head = (o->pend_head + 1) % PENDING, o->pend_n--;
        CtrHdr h;
        header(&h, m->type, m->flags, seq);
        m->sent_ns = m->first_ns = plat_now_ns();
        win_msgs++;
        if ((uint32_t)o->n > win_most_flight) win_most_flight = (uint32_t)o->n;
        raw_send(id, &h, m->d, m->len);
    }
}

static int queue_reliable(int id, int type, int flags, const void *d, int len) {   // (lock held)
    int ch = flags & COOP_CTR_BULK ? 1 : 0;
    OutStream *o = &peers[id].out[ch];
    if (o->pend_n == PENDING) return 0;
    PendMsg *pm = &o->pend[(o->pend_head + o->pend_n++) % PENDING];
    if ((uint32_t)o->pend_n > win_most_pend) win_most_pend = (uint32_t)o->pend_n;   // (before the window takes any: the most that came at once)
    pm->type = (uint8_t)type, pm->flags = (uint8_t)(flags | COOP_CTR_RELIABLE), pm->len = len;
    memcpy(pm->d, d, len);
    fill_window(id, ch);
    return 1;
}

int coop_ctr_send(int to, int type, int flags, const void *d, int len) {
    if (len < 0 || len > PAYLOAD || to < 0 || to > COOP_MAX_PLAYERS || type <= 0 || type > 255) return 0;
    int ok = 0;
    plat_mutex_lock(&lock);
    if (my_inc && coop_net_id()) {
        // (an unreliable one to everyone goes once, to relay id 0, which hands it to every other player [read: both relays,
        // runtime/coop_relay.c and server/coop_relay.py]: it went once per player, so a game's upload of streamed states
        // grew with the player count. Its header carries generation 0, not judged: a link's generation goes on its own
        // heartbeats, ACKs and reliable messages)
        int any = 0;
        for (int id = 1; id <= COOP_MAX_PLAYERS && !any; id++) any = id != coop_net_id() && coop_net_live(id);
        if (!to && !(flags & COOP_CTR_RELIABLE)) {
            if (any) {
                CtrHdr h;
                header(&h, type, flags, 0);
                raw_send(0, &h, d, len), ok = 1, stat_bcast++;
            }
        } else
        for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
            if ((to && id != to) || id == coop_net_id() || !coop_net_live(id)) continue;
            if (flags & COOP_CTR_RELIABLE) ok |= queue_reliable(id, type, flags, d, len);
            else {
                CtrHdr h;
                header(&h, type, flags, 0);
                raw_send(id, &h, d, len), ok = 1;
            }
        }
    }
    plat_mutex_unlock(&lock);
    return ok;
}

int coop_ctr_route(uint64_t inc) {
    int id = 0;
    plat_mutex_lock(&lock);
    for (int i = 1; i <= COOP_MAX_PLAYERS && !id; i++)
        if (inc && peers[i].inc == inc) id = i;
    plat_mutex_unlock(&lock);
    return id;
}

uint64_t coop_ctr_incarnation(int id) {
    if (id == coop_net_id()) return my_inc;
    if (id < 1 || id > COOP_MAX_PLAYERS) return 0;
    plat_mutex_lock(&lock);
    uint64_t inc = peers[id].inc;
    plat_mutex_unlock(&lock);
    return inc;
}

uint64_t coop_ctr_me(void) { return my_inc; }

int coop_ctr_recv(CoopCtrMsg *m) {
    plat_mutex_lock(&lock);
    int got = inbox_n > 0;
    if (got) {
        int at = inbox_head;
        m->from = inbox[at].inc, m->from_id = inbox[at].id, m->type = inbox[at].type, m->flags = inbox[at].flags;
        m->len = inbox[at].len, memcpy(m->d, inbox[at].d, inbox[at].len);
        if (inbox[at].id >= 1 && inbox[at].id <= COOP_MAX_PLAYERS && inbox_of[inbox[at].id] > 0) inbox_of[inbox[at].id]--;
        inbox_head = (inbox_head + 1) % INBOX, inbox_n--;
    }
    plat_mutex_unlock(&lock);
    return got;
}


// The latest-only slots of one type, one after another: *it starts at 0; 0 when there are no more.
int coop_ctr_slot_next(int type, int *it, CoopCtrMsg *m, uint64_t *age_ns) {
    int got = 0;
    plat_mutex_lock(&lock);
    for (int i = *it; i < SLOTS && !got; i++) {
        *it = i + 1;
        if (!slots[i].id || slots[i].type != type || slots[i].len > COOP_CTR_PAYLOAD) continue;
        m->from_id = slots[i].id, m->type = (uint8_t)type, m->flags = 0, m->len = slots[i].len;
        memcpy(m->d, slots[i].d, (size_t)slots[i].len);
        if (age_ns) *age_ns = plat_now_ns() - slots[i].at_ns;
        got = 1;
    }
    if (!got) *it = SLOTS;
    plat_mutex_unlock(&lock);
    if (got) m->from = coop_ctr_incarnation(m->from_id);
    return got;
}
int coop_ctr_latest(int from_id, int type, uint64_t key, void *out, int max, uint64_t *age_ns) {
    int n = 0;
    plat_mutex_lock(&lock);
    for (int i = 0; i < SLOTS; i++)
        if (slots[i].id == from_id && slots[i].type == type && slots[i].key == key && slots[i].len <= max) {
            n = slots[i].len, memcpy(out, slots[i].d, n);
            if (age_ns) *age_ns = plat_now_ns() - slots[i].at_ns;
            break;
        }
    plat_mutex_unlock(&lock);
    return n;
}

int coop_ctr_peer_event(uint64_t *inc, int *id, int *joined) {
    plat_mutex_lock(&lock);
    int got = ev_n > 0;
    if (got) *inc = events[ev_head].inc, *id = events[ev_head].id, *joined = events[ev_head].joined, ev_head = (ev_head + 1) % 64, ev_n--;
    plat_mutex_unlock(&lock);
    return got;
}

void coop_ctr_hb_set(const CoopCtrHb *hb) {
    plat_mutex_lock(&lock);
    hb_mine = *hb;
    plat_mutex_unlock(&lock);
}

// A peer's smoothed round trip and its variance, seconds (0: no sample yet): what a claim's hold is taken from.
int coop_ctr_rtt(int id, double *srtt, double *rttvar) {
    if (id < 1 || id > COOP_MAX_PLAYERS) return 0;
    plat_mutex_lock(&lock);
    double s = peers[id].srtt, v = peers[id].rttvar;
    plat_mutex_unlock(&lock);
    if (s <= 0) return 0;
    *srtt = s, *rttvar = v;
    return 1;
}
int coop_ctr_hb(int from_id, CoopCtrHb *out, uint64_t *age_ns) {
    uint8_t b[PAYLOAD];
    int n = coop_ctr_latest(from_id, COOP_CTR_HB, 0, b, sizeof b, age_ns);
    if (n < (int)sizeof *out) return 0;
    memcpy(out, b, sizeof *out);
    return 1;
}

// ---- receiving

static void take_ack(int id, const CtrAck *a) {   // (lock held)
    if (a->chan > 1) return;
    Peer *p = &peers[id];
    OutStream *o = &p->out[a->chan];
    uint64_t now = plat_now_ns();
    for (int k = 0; k < WIN; k++) {
        if (!o->used[k]) continue;
        OutMsg *m = &o->win[k];
        int16_t d = (int16_t)(m->seq - a->next);
        int acked = d < 0 || (d >= 1 && d <= 32 && (a->bits >> (d - 1) & 1)) || (d >= 33 && d <= 64 && (a->bits_hi >> (d - 33) & 1));
        if (!acked) continue;
        if (!o->any_taken || (int16_t)(m->seq - o->taken_seq) > 0) o->taken_seq = m->seq, o->any_taken = 1;
        o->taken_ns = now;
        if (now > m->first_ns && now - m->first_ns > win_most_ack_ns) win_most_ack_ns = now - m->first_ns;
        if ((uint32_t)(m->tries - 1) > win_most_resends) win_most_resends = (uint32_t)(m->tries - 1);
        if (m->tries == 1 && now > m->sent_ns) {   // (Karn: a sample only from a message sent once)
            double s = (now - m->sent_ns) / 1e9 - a->delay_us / 1e6;
            if (s < 0) s = 0;
            if (p->srtt <= 0) p->srtt = s, p->rttvar = s / 2;
            else {
                double e = s - p->srtt;
                p->rttvar += 0.25 * ((e < 0 ? -e : e) - p->rttvar);
                p->srtt += 0.125 * e;
            }
        }
        o->used[k] = 0, o->n--;
    }
    fill_window(id, a->chan);
}

// What stream ch of player id kept in order goes into the inbox, while it has room (and the others' floors: "A fair
// share"). Asked when a packet comes and at each tick: what a full inbox held back waited for the sender's next packet,
// and the last message before a quiet time for its resend (80 ms to 1 s) [read].
static void hand_on(int id, int ch, uint64_t now) {   // (lock held)
    InStream *in = &peers[id].in[ch];
    while (in->have[in->next % WIN] && inbox_n < INBOX &&
           (inbox_of[id] < FAIR_INBOX || inbox_n < INBOX - fair_others(id, inbox_of, FAIR_INBOX) || (stat_inbox_fair++, 0))) {
        int k = in->next % WIN;
        if (now - in->arr_ns[k] > 1000000ull) {   // (it waited here for an earlier one, or for room)
            win_held++;
            if (now - in->arr_ns[k] > win_most_held_ns) win_most_held_ns = now - in->arr_ns[k];
        }
        int at = (inbox_head + inbox_n++) % INBOX;
        inbox[at].inc = peers[id].inc, inbox[at].id = id, inbox[at].type = in->buf[k].type, inbox[at].flags = in->buf[k].flags;
        inbox[at].len = in->buf[k].len, memcpy(inbox[at].d, in->buf[k].d, in->buf[k].len);
        in->have[k] = 0, in->next++, inbox_of[id]++;
        in->ack_owed = 1;   // (next moved: its sender is told)
    }
}
static void hand_on_all(void) {   // (lock held) each tick, the starting player turned so that none is always first at the room
    static int first;
    uint64_t now = plat_now_ns();
    first = first % COOP_MAX_PLAYERS + 1;
    for (int n = 0; n < COOP_MAX_PLAYERS; n++) {
        int id = (first - 1 + n) % COOP_MAX_PLAYERS + 1;
        if (peers[id].inc) hand_on(id, 0, now), hand_on(id, 1, now);
    }
}

static void take_reliable(int id, const CtrHdr *h, const uint8_t *d, int len) {   // (lock held)
    int ch = h->flags & COOP_CTR_BULK ? 1 : 0;
    InStream *in = &peers[id].in[ch];
    int16_t ahead = (int16_t)(h->seq - in->next);
    in->last_arrival_ns = plat_now_ns();
    if (ahead < 0) { in->ack_owed = 1; return; }   // (handed on already: its ACK was lost)
    if (ahead >= WIN) { peers[id].refused++, stat_refused++; return; }   // (no room to keep it: no ACK, it comes again)
    int k = h->seq % WIN;
    if (!in->have[k]) {
        in->have[k] = 1, in->buf[k].type = h->type, in->buf[k].flags = h->flags, in->buf[k].len = len;
        memcpy(in->buf[k].d, d, len);
        in->arr_ns[k] = in->last_arrival_ns;
    }
    in->ack_owed = 1;
    hand_on(id, ch, in->last_arrival_ns);
    // (the inbox is every player's: full, the next message waits here until a tick finds room; counted,
    // since with more players than two it fills sooner)
    if (in->have[in->next % WIN] && inbox_n >= INBOX) stat_inbox_full++;
}

static void take_unreliable(int id, const CtrHdr *h, const uint8_t *d, int len) {   // (lock held)
    uint64_t key = 0;
    if (len >= 8) memcpy(&key, d, 8);
    int at = -1, nfree = 0, first_free = -1;
    for (int i = 0; i < SLOTS; i++) {
        if (slots[i].id == id && slots[i].type == h->type && slots[i].key == key) { at = i; break; }
        if (!slots[i].id) { nfree++; if (first_free < 0) first_free = i; }
    }
    if (at < 0) {
        // A new slot: a free one, unless this player is over its floor and the free ones are the others' floors'
        // ("A fair share"); else the oldest of this player's own when over its floor, or of the player most over its
        // floor. (Every player's streamed states share these slots: an enemy's state, its keys and pose parts, mounts,
        // the entity sync's poses. One under 2 s old given up was still being read: counted.)
        int over = slot_n[id] >= FAIR_SLOTS;
        if (first_free >= 0 && (!over || nfree > fair_others(id, slot_n, FAIR_SLOTS))) at = first_free;
        else {
            int from = id, most = slot_n[id] - FAIR_SLOTS;
            if (!over) {   // (under its floor: from the player most over its own)
                from = -1, most = 0;
                for (int i = 1; i <= COOP_MAX_PLAYERS; i++) if (slot_n[i] - FAIR_SLOTS > most) most = slot_n[i] - FAIR_SLOTS, from = i;
            }
            for (int i = 0; i < SLOTS; i++)
                if ((from < 0 ? slots[i].id != 0 : slots[i].id == from) && (at < 0 || slots[i].at_ns < slots[at].at_ns)) at = i;
            if (at < 0) return;   // (nothing to give up: dropped)
            if (slots[at].id != id) stat_slot_fair++;
            if (plat_now_ns() - slots[at].at_ns < 2000000000ull) stat_slot_live_evict++;
        }
        if (slots[at].id >= 1 && slots[at].id <= COOP_MAX_PLAYERS) slot_n[slots[at].id]--;
        slot_n[id]++;
    }
    slots[at].id = id, slots[at].type = h->type, slots[at].key = key, slots[at].at_ns = plat_now_ns(), slots[at].len = len;
    memcpy(slots[at].d, d, len);
}

static void receive(void) {   // (lock held)
    uint8_t b[COOP_CTR_MAX];
    int from, n;
    while ((n = coop_net_ctr_take(b, sizeof b, &from)) > 0) {
        CtrHdr h;
        if (n < (int)sizeof h || from < 1 || from > COOP_MAX_PLAYERS) { stat_bad++; continue; }
        memcpy(&h, b, sizeof h);
        if (memcmp(h.magic, "CTR1", 4) || !h.inc) { stat_bad++; continue; }
        stat_got++;
        if (h.inc != peers[from].inc) {   // a player not seen on this id yet, or a new one on a freed id
            if (peers[from].inc) {
                rt_log("coop: ctr: player %d is a new incarnation %016llx (was %016llx)", from, (unsigned long long)h.inc,
                       (unsigned long long)peers[from].inc);
                event(peers[from].inc, from, 0);
            } else
                rt_log("coop: ctr: player %d is incarnation %016llx", from, (unsigned long long)h.inc);
            // A new incarnation's streams start again. The first one heard of from a relay id keeps what was queued
            // to it already: hello() may have sent its HELLO as message 0 before any packet came back, and a reset sent
            // the next message as 0 again, which the peer then took as a repeat and dropped (review 1 finding 16).
            if (peers[from].inc) peer_reset(from);
            peers[from].inc = h.inc;
            event(h.inc, from, 1);
            // (the same player heard again after this game let it go: the greater, which is this game's, so its
            // packets of before are dropped and it starts again. A new incarnation: its own, as given (the lead's
            // review of f05ae750c: compared, a new game's first packets were dropped against this id's last), and for
            // 2 s the two games meet at the greater without dropping or starting again: both streams are new)
            if (h.gen && peers[from].last_inc == h.inc) {
                if (!peers[from].gen || (int16_t)(h.gen - peers[from].gen) > 0) peers[from].gen = h.gen;
            } else if (h.gen) peers[from].gen = h.gen, peers[from].fresh_ns = plat_now_ns(), stat_gen_given++;
            peers[from].last_inc = h.inc;
        }
        // (a packet of generation 0, an unreliable one to everyone or an older build's, is not judged: one sent before a
        // start may still be taken, which for a latest-only state is one stale update, overwritten by the next)
        if (h.gen && peers[from].gen && h.gen != peers[from].gen && peers[from].fresh_ns && plat_now_ns() - peers[from].fresh_ns < 2000000000ull) {
            if ((int16_t)(h.gen - peers[from].gen) > 0) peers[from].gen = h.gen;   // (both new to each other: the greater, nothing dropped)
        } else if (h.gen && peers[from].gen && h.gen != peers[from].gen) {   // ("Streams started again")
            if ((int16_t)(h.gen - peers[from].gen) < 0) { stat_stale++; continue; }   // (sent before a start: dropped)
            rt_log("coop: ctr: player %d (%016llx) started its streams with this game again (generation %u, was %u): this game's start again too",
                   from, (unsigned long long)h.inc, h.gen, peers[from].gen);
            event(h.inc, from, 0), streams_restart(from), event(h.inc, from, 1);
            peers[from].gen = h.gen, stat_restart++;
        }
        const uint8_t *d = b + sizeof h;
        int len = n - (int)sizeof h;
        if (h.type == COOP_CTR_ACK) {
            if (len >= CTR_ACK_OLD) {   // (an older build's ACK has no bits_hi: 0)
                CtrAck a;
                memset(&a, 0, sizeof a);
                memcpy(&a, d, len < (int)sizeof a ? (size_t)len : sizeof a);
                take_ack(from, &a);
            }
        } else if (h.flags & COOP_CTR_RELIABLE)
            take_reliable(from, &h, d, len);
        else
            take_unreliable(from, &h, d, len);
    }
}

static void send_acks(void) {   // (lock held) one ACK per stream that is owed one
    uint64_t now = plat_now_ns();
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++)
        for (int ch = 0; ch < 2; ch++) {
            InStream *in = &peers[id].in[ch];
            if (!peers[id].inc) continue;
            int again = !in->ack_owed && in->ack_again_ns && now >= in->ack_again_ns;   // ("A lost message": the last ACK once more)
            if (!in->ack_owed && !again) continue;
            CtrAck a = {(uint8_t)ch, 0, in->next, 0, (uint32_t)((now - in->last_arrival_ns) / 1000), 0};
            for (int i = 0; i + 1 < WIN; i++)   // (the whole window past next: "A lost message")
                if (in->have[(uint16_t)(in->next + 1 + i) % WIN]) {
                    if (i < 32) a.bits |= 1u << i;
                    else a.bits_hi |= 1u << (i - 32);
                }
            CtrHdr h;
            header(&h, COOP_CTR_ACK, 0, 0);
            raw_send(id, &h, &a, sizeof a);
            in->ack_owed = 0, in->ack_again_ns = again ? 0 : now + ACK_AGAIN_NS;
        }
}

static void resend(void) {   // (lock held) messages unacknowledged past their timeout, again
    uint64_t now = plat_now_ns();
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        Peer *p = &peers[id];
        double rto = rto_s(p);
        for (int ch = 0; ch < 2; ch++)
            for (int k = 0; k < WIN; k++) {
                OutMsg *m = &p->out[ch].win[k];
                if (!p->out[ch].used[k]) continue;
                if (m->dup < 2 && m->tries == 1 && now - m->sent_ns >= (m->dup + 1) * DUP_NS) {
                    // ("A lost message": a control message's copies, each looked at once, at DUP_NS and 2 DUP_NS after its
                    // first send; the third only while its stream has DUP_FLIGHT or fewer in flight. sent_ns and tries
                    // are left as they are)
                    int third = m->dup++;
                    if (ch == 0 && m->len <= DUP_MAX && (!third || p->out[ch].n <= DUP_FLIGHT)) {
                        CtrHdr h;
                        header(&h, m->type, m->flags, m->seq);
                        raw_send(id, &h, m->d, m->len);
                        stat_dup++, win_dup++;
                        continue;
                    }
                }
                // ("A lost message", above: one numbered before a message an ACK took after its latest send, and not
                // taken a round trip and a quarter after that send, is lost: sent again now, its timeout not doubled.
                // By number, not send time: a burst goes out in one tick)
                const OutStream *os = &p->out[ch];
                if (p->srtt > 0 && os->any_taken && (int16_t)(os->taken_seq - m->seq) > 0 && os->taken_ns > m->sent_ns) {
                    uint64_t q = (uint64_t)(p->srtt * 0.25e9), rtt = (uint64_t)(p->srtt * 1e9);
                    if (q < 2000000ull) q = 2000000ull;
                    if (now >= m->sent_ns + rtt + q) {
                        CtrHdr h;
                        header(&h, m->type, m->flags, m->seq);
                        m->sent_ns = now, m->tries++, m->early++;
                        raw_send(id, &h, m->d, m->len);
                        p->resent++, stat_resent++, stat_early++, win_early++;
                        continue;
                    }
                }
                int backs = m->tries - 1 - m->early;   // (a send on a later one's ACK does not double the timeout)
                double wait = rto * (double)(1 << (backs < 0 ? 0 : backs < 3 ? backs : 3));
                if (wait > 1.0) wait = 1.0;
                if ((now - m->sent_ns) / 1e9 < wait) continue;
                CtrHdr h;
                header(&h, m->type, m->flags, m->seq);
                m->sent_ns = now, m->tries++;
                raw_send(id, &h, m->d, m->len);
                p->resent++, stat_resent++;
            }
    }
}

// ---- the heartbeat: 30 a second, from this thread, so it goes on in menus and loads (plan 3.2, 5.8)

static void heartbeat(void) {   // (lock held)
    static uint64_t last_ns, clock_moved_ns;
    static int64_t last_world;
    uint64_t now = plat_now_ns();
    int64_t world = frame_step_world_us();
    if (world != last_world) last_world = world, clock_moved_ns = now;
    if (now - last_ns < 33000000ull) return;
    last_ns = now;
    CoopCtrHb hb = hb_mine;
    hb.key = 0, hb.world_us = world, hb.wall_ns = plat_unix_time_ns();
    if (now - clock_moved_ns > 300000000ull) hb.flags |= COOP_CTR_HB_PAUSED;   // (the world clock stood 0.3 s)
    { uint32_t coop_sess_caps(void); hb.flags |= coop_sess_caps(); }   // which syncs this game runs (coop_sess.c)
    CtrHdr h;
    header(&h, COOP_CTR_HB, 0, 0);
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++)
        if (id != coop_net_id() && coop_net_live(id)) raw_send(id, &h, &hb, sizeof hb);
}

// ---- the tick

static void session_check(void) {   // (lock held) a new session (or none): a new incarnation, everything reset
    uint32_t s = coop_net_session();
    if (s == seen_session) return;
    seen_session = s;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        if (peers[id].inc) event(peers[id].inc, id, 0);
        memset(&peers[id], 0, sizeof peers[id]);
    }
    memset(slots, 0, sizeof slots), memset(slot_n, 0, sizeof slot_n), memset(inbox_of, 0, sizeof inbox_of);
    inbox_n = 0;
    my_inc = coop_net_id() ? draw_incarnation() : 0;
    if (my_inc) rt_log("coop: ctr: this game is incarnation %016llx as player %d", (unsigned long long)my_inc, coop_net_id());
}

static void presence_check(void) {   // (lock held) a player gone (LEAVE, the relay's timeout): its streams go
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        uint32_t g = coop_net_presence(id);
        if (g == peers[id].presence) continue;
        peers[id].presence = g;
        if (!coop_net_live(id) && peers[id].inc) {
            rt_log("coop: ctr: player %d (%016llx) left", id, (unsigned long long)peers[id].inc);
            event(peers[id].inc, id, 0);
            peer_reset(id);
        }
    }
}

static void hello(void) {   // (lock held) HELLO_C to each player here, once: both learn each other's incarnation
    uint64_t now = plat_now_ns();
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        if (id == coop_net_id() || !coop_net_live(id) || peers[id].hello_ns) continue;
        peers[id].hello_ns = now;
        uint64_t me = my_inc;
        queue_reliable(id, COOP_CTR_HELLO, 0, &me, sizeof me);
    }
}

void coop_ctr_tick(void) {
    // (the session's end is seen first: after Leave, with networking off, the old players, their slots and inbox stayed
    // until the next join, and the entity sync took them as still here; code review, 2026-11-17)
    int on = coop_net_on();
    plat_mutex_lock(&lock);
    session_check();
    if (!on) { plat_mutex_unlock(&lock); return; }
    if (my_inc) {
        presence_check();
        hand_on_all();   // (before this tick's packets: what was read since the last tick made room)
        receive();
        hello();
        resend();
        send_acks();
        heartbeat();
    }
    plat_mutex_unlock(&lock);
    static uint64_t last_log;
    uint64_t now = plat_now_ns();
    if (my_inc && now - last_log > 5000000000ull) {   // drops and resends, when there were any
        last_log = now;
        static uint32_t od0, id0, rs0, rf0, bad0;
        uint32_t od, idr;
        coop_net_ctr_drops(&od, &idr);
        static uint32_t rt0, st0, ev0, ib0;
        if (od != od0 || idr != id0 || stat_resent != rs0 || stat_refused != rf0 || stat_bad != bad0 || stat_restart != rt0 || stat_stale != st0 || stat_slot_live_evict != ev0 || stat_inbox_full != ib0) {
            rt_log("coop: ctr: net drops out %u in %u, resent %u, refused %u, bad %u; %u packets sent, %u taken; streams started again at a player's word %u, packets from before a start dropped %u, new players' generations taken %u; latest-only slots in use %d of %d, a slot under 2 s old given to another %u; messages held for a full inbox %u; a fair share: slots taken from a player over its floor %u, messages held for another's floor %u; unreliable sends to everyone at once %u (all since the start)",
                   od, idr, stat_resent, stat_refused, stat_bad, stat_sent, stat_got, stat_restart, stat_stale, stat_gen_given, slots_used(), SLOTS, stat_slot_live_evict, stat_inbox_full, stat_slot_fair, stat_inbox_fair, stat_bcast);
            od0 = od, id0 = idr, rs0 = stat_resent, rf0 = stat_refused, bad0 = stat_bad, rt0 = stat_restart, st0 = stat_stale, ev0 = stat_slot_live_evict, ib0 = stat_inbox_full;
        }
        plat_mutex_lock(&lock);
        uint32_t wm = win_msgs, wf = win_most_flight, wp = win_most_pend, wr = win_most_resends, we = win_early, wd = win_dup, wh = win_held;
        uint64_t whn = win_most_held_ns;
        uint64_t wa = win_most_ack_ns;
        double srtt = 0;
        for (int id = 1; id <= COOP_MAX_PLAYERS; id++) if (peers[id].srtt > srtt) srtt = peers[id].srtt;
        win_msgs = win_most_flight = win_most_pend = win_most_resends = win_early = win_dup = win_held = 0, win_most_held_ns = 0, win_most_ack_ns = 0;
        plat_mutex_unlock(&lock);
        if (wm || wh)
            rt_log("coop: ctr: streams the last 5 s: %u reliable messages, at most %u in flight (of %d) and %u waiting for the window (of %d) in one stream, the longest first send to ACK %.0f ms, the most sends of one %u, %u sent again on a later one's ACK (%u since the start), %u copies sent; srtt %.0f ms; heard: %u held behind an earlier one, the longest %.0f ms",
                   wm, wf, WIN, wp, PENDING, wa / 1e6, wr + 1, we, stat_early, wd, srtt * 1e3, wh, whn / 1e6);
    }
}
