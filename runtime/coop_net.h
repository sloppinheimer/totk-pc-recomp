// Co-op networking (coop_net.c): this player's state out, the other players' states in.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define COOP_MAX_PLAYERS 8
#define COOP_NET_VERSION 63   // packet header version: games and relays of another version ignore each other
                              // (29: CTR packets, routed by header byte 7; 31: HELLO carries the session code;
                              // 32: NetState without the fields nothing read; 51: STATE packed, the gear part
                              // only on a change and once a second, only the used animation slots and masks;
                              // 52: the Link's POSE keyed, deltas against a key pose; 53: each STATE says
                              // which of the others' pose keys it holds, the deltas told against those;
                              // 56: the fused materials' names whole (COOP_FUSE_NAME), an object with what is fused
                              // to it and its lives, eight objects to a packet; 60: bundles of arrows sent as made
                              // objects, and the Link's Ultrahand beam, ENM_BEAM; 63: a SPAWN, a
                              // GONE and their answer name their sender's run, SpawnPacket.inc)
// The packet header (COOP_PKT_HEADER bytes): "TKCO", COOP_NET_VERSION, kind, the sender's id, the addressee (0 all).
// The relay (coop_relay.c, server/coop_relay.py) reads it and the kinds below; server/coop_relay.py keeps its own copy.
enum { COOP_PKT_HELLO = 1, COOP_PKT_WELCOME = 2, COOP_PKT_STATE = 3, COOP_PKT_LEAVE = 4, COOP_PKT_BYE = 5, COOP_PKT_WORLD = 6,
       COOP_PKT_HIT = 7, COOP_PKT_POSE = 8, COOP_PKT_OBJS = 9, COOP_PKT_EPOSE = 10, COOP_PKT_CTR = 11, COOP_PKT_HEADER = 8 };
// A player the relay has not heard from in this long has left (server/coop_relay.py TIMEOUT too); a game gives the
// relay one second more before it calls a player gone itself.
#define COOP_RELAY_SILENCE_NS 5000000000ull
#define COOP_PEER_SILENCE_NS (COOP_RELAY_SILENCE_NS + 1000000000ull)
// A player's state (coop_net_remote) heard within this tells where that player is now: an older one may be from before
// a warp or a load, and decides nothing about its place or its world.
#define COOP_STATE_FRESH_NS 2000000000ull
#define COOP_CODE_LEN 8       // the host's session code (coop_relay.c), at most this many characters
#define COOP_NAME_SIZE 17     // a player's name: HELLO's 16 bytes and a NUL
#define COOP_HELLO_NAME (COOP_NAME_SIZE - 1)   // HELLO's name bytes; the code follows them
#define COOP_HELLO_LEN (COOP_HELLO_NAME + COOP_CODE_LEN)   // HELLO's payload: the name, then the code
#define COOP_WELCOME_ENTRY (1 + COOP_HELLO_NAME)   // WELCOME's entry per other player: its id byte, then its name
// The packet header, written by the game and its relay alike, and the test that a packet is of this protocol.
static inline void coop_pkt_header(uint8_t *p, int kind, int id) {
    memcpy(p, "TKCO", 4), p[4] = COOP_NET_VERSION, p[5] = (uint8_t)kind, p[6] = (uint8_t)id, p[7] = 0;
}
static inline int coop_pkt_ours(const uint8_t *b, int n) { return n >= COOP_PKT_HEADER && !memcmp(b, "TKCO", 4) && b[4] == COOP_NET_VERSION; }
static inline char coop_code_upper(char c) { return (char)(c >= 'a' && c <= 'z' ? c - 32 : c); }   // a session code's letters, upper case
void coop_name_clean(char *s, int n);   // control bytes of a name from the network become '?'

typedef struct NetState NetState;   // (coop_state.h)
int coop_net_on(void);                                         // starts the thread once; 1 when networking is on
int coop_net_id(void);                                         // this player's id, 0 before the relay answered
// A message's sender is another player of the session: a player id in range, not this game's own (rule 7's first
// part; each receiver goes on to check what the sender may say).
static inline int coop_net_valid_id(int id) { return id >= 1 && id <= COOP_MAX_PLAYERS; }   // a player id in range
static inline int coop_net_from_other(int from) { return coop_net_valid_id(from) && from != coop_net_id(); }
int coop_net_lowest(int (*in_scope)(int id, void *u), void *u);
void coop_net_publish(const NetState *st);                     // this player's latest state
int coop_net_remote(int id, NetState *out, uint64_t *age_ns);  // player id's latest state; 0 if not here

// The skeleton pose (POSE packets, coop_standin_pose.c packs and applies them): at most COOP_POSE_MAX bytes.
#define COOP_POSE_MAX 4000
void coop_net_pose_send(const void *data, int len, int key);   // key: it goes as a key pose (a keep-alive)
int coop_net_pose(int id, void *out, int max, uint64_t *age_ns);   // the latest from player id; its length (0 none)
// World objects (OBJS packets, coop_objects.c): a u16 count, a u16 kind (COOP_OBJS_*), then that many CoopObj. Queued both ways.
void coop_net_objs_send(const void *data, int len);
int coop_net_objs_take(void *out, int max, int *from);             // the oldest received; its length, 0 when none
#define COOP_HIT_MAX 1024   // a hit on a Link carries the hit as delivered and its damage record's changed words
void coop_net_hit_send(const void *data, int len);                 // up to COOP_HIT_MAX bytes
int coop_net_hit_take(void *out, int max, int *from);              // the oldest hit received; 0 when none

// Contraption traffic (CTR packets, coop_ctr.c): each one to one player (to = its id) or to every other (to = 0); the
// relay routes it by header byte 7. Queued both ways, COOP_CTR_QUEUE deep; a full queue drops the packet and counts it
// (coop_net_ctr_drops). At most COOP_CTR_MAX bytes each.
#define COOP_CTR_MAX 1200
#define COOP_CTR_QUEUE 256
int coop_net_ctr_send(int to, const void *data, int len);          // 1 queued, 0 dropped (full, too big, not joined)
int coop_net_ctr_take(void *out, int max, int *from);              // the oldest received; its length, 0 none
void coop_net_ctr_drops(uint32_t *out_dropped, uint32_t *in_dropped);
// Changes of who is here, for layers that keep per-player state: coop_net_session changes whenever this game's id
// changes (a join, a new WELCOME with another id, the session ending), coop_net_presence(id) whenever player id comes
// or goes (its first state, LEAVE, the session ending).
uint32_t coop_net_session(void);
uint32_t coop_net_presence(int id);
int coop_net_live(int id);                                         // player id is here (heard, not left)

// Joining and leaving while the game runs (the menu's Co-op tab; TOTK_COOP_RELAY joins at start).
void coop_net_join(const char *relay, const char *name);   // relay: host[:port], 41900 by default
void coop_net_leave(void);
const char *coop_net_target(void);                         // the relay joined or being joined, "" none
const char *coop_net_error(void);                          // why the last join failed, "" none
int coop_net_players(int *ids, char (*names)[COOP_NAME_SIZE], int max);   // the other players here

#define COOP_PORT 41900


// ---- declared here by their owner, coop_net.c
// bytes and datagrams sent and received since the line before, by kind
void coop_net_rate_audit(FILE *f);

#ifdef __cplusplus
}
#endif
