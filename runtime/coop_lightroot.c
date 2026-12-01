// Co-op: a lightroot two players stand at is lit for both, by each game's own event (the tester, 2026-11-30: "Only if
// there"; docs/coop/puzzles-and-shrines.md "Shrines and lightroots, two players"). No game data is written from another
// game's word: a save gets what its own event writes.
//
// What the game does [read: Pack/Actor/FldObj_MinusFieldCheckPoint_A_01 AI/MinusFieldCheckPoint.root and .event.root,
// Logic/Set_MinusFieldCheckPoint_A_01, Event/EventFlow/DmF_SY_CheckPoint]: the Link's press at the root reserves the action
// Boot (19) on the root's AttentionSender; its brain sees that (ReservedDoActionOnceOrManyTimes), sets its logic plug OnState,
// and the event actor placed with it asks for DmF_SY_CheckPoint. That event writes ArrivalPointState.<this root> = Open, the
// foliage flag, the light, the map's mask and the save's reward. An open root offers no press (OneShotAttentionSenderChangeValid).
//
// So:
// - This game's player lights a root: told to the others (its placement hash, three times: UDP), once.
// - Told of one: this game's own root gets what the Link's press would give it, the game's own receive of that message,
//   main+0x1b28234(AttentionSender, {+4 id 0x9ab0000 | action, +0x10 who: none}), that component's own virtual +0x90 [read: it keeps the id at +0xb8 and sets
//   +0xb4, which main+0x1b283cc, the brain's question, reads]. Only when this player was there as it happened: in the sender's
//   map, both Links within ROOT_AT_M of it by this game's own view, the root loaded and still offering its press. Else nothing,
//   and nothing is kept for later: no list, no catch-up at a join or a load. While this player is in an event or a menu, it
//   waits up to 15 s.
// ROOT_AT_M: the light's own radius [read: MinusFieldCheckPoint's LightObjectParam, EnvMaskRadius 30]. A player
// farther off sees their own root dark until they light it: decided so ("only if there").
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "coop_game.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"

#define ROOT_KIND 0x544f4f52u   // "ROOT"
#define ROOT_AT_M 30.0f
#define ROOT_NAME "FldObj_MinusFieldCheckPoint_A_"
#define ROOT_EVENT "DmF_SY_CheckPoint"
#define MSG_DOACTION 0x9ab0000u
#define DOACTION_BOOT 19u
#define SENDER_VT 0x366d528
#define SENDER_TAKE 0x1b28234
#define SENDER_RESERVED 0xb4
#define SENDER_ID 0xb8

typedef struct { uint32_t kind; uint16_t map, pad; uint64_t hash; } RootPacket;
uint64_t en_hash_of(uint64_t actor);   // coop_enemy.c: the placement hash
static struct { uint64_t actor, hash; uint32_t gen; } root[8];
static int roots;
static struct { uint64_t hash, next_ns; int left; } out;   // (one Link lights one at a time)
static struct { uint64_t hash, ns; int from; } in[4];
static PlatMutex in_lock = PLAT_MUTEX_INIT;
static struct { uint64_t hash, ns; } done[8];   // (the last ones answered here: the other two packets of one telling are not answered again)
static int ndone;
static uint64_t mine[16], asked[16];   // (the last ones told, and asked here on another's word; since the last load)
static int nmine, nasked;
static _Atomic uint32_t n_told, n_heard, n_asked, n_far, n_lit, n_gone, n_busy, n_began;

static int has(const uint64_t *v, uint64_t h) { for (int i = 0; i < 16; i++) if (v[i] == h) return 1; return 0; }
static void scan_one(uint64_t a, const char *nm, uint32_t key, int st, void *arg) {
    (void)key, (void)st, (void)arg;
    uint32_t g = 0;
    uint64_t h = roots < 8 && !strncmp(nm, ROOT_NAME, sizeof ROOT_NAME - 1) && coop_rd(a + 0x10, &g, 4) ? en_hash_of(a) : 0;
    if (h) root[roots].actor = a, root[roots].hash = h, root[roots].gen = g, roots++;
}
static uint64_t root_live(int i) {   // root i's actor, still that one
    int32_t st = 0;
    uint32_t g = 0;
    uint64_t a = root[i].actor;
    return coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6 && coop_rd(a + 0x10, &g, 4) && g == root[i].gen && en_hash_of(a) == root[i].hash ? a : 0;
}
static uint64_t sender_of(uint64_t a) {   // its AttentionSender (class main+0x366d528), whose +0x18 is the actor
    uint64_t t = coop_rd_ptr(a + 0x228), s = t ? coop_rd_ptr(t + 0x130) : 0;
    return s && coop_rd_ptr(s) == MOD_MAIN_BASE + SENDER_VT && coop_rd_ptr(s + 0x18) == a ? s : 0;
}
static float at_m(uint64_t a, const float p[3]) {
    float q[3];
    return coop_rd(a + COOP_ACTOR_POS, q, 12) ? sqrtf((p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2])) : 1e9f;
}

int coop_lightroot_take(const void *data, int n, int from) {   // the HIT channel's packets: 1 when it was this file's
    RootPacket p;
    if (n != (int)sizeof p) return 0;
    memcpy(&p, data, sizeof p);
    if (p.kind != ROOT_KIND) return 0;
    uint64_t now = plat_now_ns();
    if (!p.hash || from < 1 || from > COOP_MAX_PLAYERS || from == coop_net_id()) return 1;
    plat_mutex_lock(&in_lock);
    int f = -1, have = 0;
    for (int i = 0; i < 4; i++) {
        have |= in[i].hash == p.hash;
    }
    for (int i = 0; i < 8; i++) have |= done[i].hash == p.hash && now - done[i].ns < 5000000000ull;   // (three packets, 0.6 s from first to last)
    for (int i = 0; i < 4; i++) {
        if (f < 0 && !in[i].hash) f = i;
    }
    if (!have && f >= 0) in[f].hash = p.hash, in[f].from = from, in[f].ns = now;
    plat_mutex_unlock(&in_lock);
    return 1;
}

// One told of: 1 done with (asked, or not this player's), 0 to be looked at again
static int ask(Cpu *c, uint64_t hash, int from, uint64_t since, uint64_t *judged, const float p[3], uint64_t now) {
    uint16_t coop_map_here(void);
    int coop_players_near_sender(int from, const float p[3], float m);
    NetState st;
    uint64_t age = 0, a = 0;
    float q[3];
    if (has(asked, hash) || has(mine, hash)) return 1;   // (the second of the three packets; or this player lights it too, now)
    for (int i = 0; i < roots; i++) if (root[i].hash == hash) a = root_live(i);
    if (!a || !coop_rd(a + COOP_ACTOR_POS, q, 12)) { atomic_fetch_add(&n_gone, 1); return 1; }
    if (*judged != hash) {   // ("there as it happened": judged once, when it is told; then it only waits for this player to be free)
        if (!coop_net_remote(from, &st, &age) || st.map != coop_map_here() || at_m(a, p) > ROOT_AT_M || !coop_players_near_sender(from, q, ROOT_AT_M)) {
            uint32_t k = atomic_fetch_add(&n_far, 1);
            if (k < 20) rt_log("coop: root: player %d lights %016llx; this Link is %.0f m from it: not there, nothing here", from, (unsigned long long)hash, at_m(a, p));
            return 1;
        }
        *judged = hash;
    }
    int coop_story_event_playing(void), coop_runs_for_ms(void);
    if (coop_story_event_playing() || coop_runs_for_ms() < 1000) {
        if (now - since < 15000000000ull) return 0;
        atomic_fetch_add(&n_busy, 1);
        return 1;
    }
    uint64_t s = sender_of(a);
    uint32_t w = 1;
    if (!s || !coop_rd(s + 0x20, &w, 4) || w) { atomic_fetch_add(&n_lit, 1); return 1; }   // (no press offered: lit here already, or being lit)
    static _Alignas(16) struct { uint32_t a, id; uint64_t b, who, c; } msg;
    memset(&msg, 0, sizeof msg);
    msg.id = MSG_DOACTION | DOACTION_BOOT;
    coop_guest_call(c, MOD_MAIN_BASE + SENDER_TAKE, s, (uint64_t)(uintptr_t)&msg, 0, 0);
    asked[nasked++ % 16] = hash;
    uint32_t k = atomic_fetch_add(&n_asked, 1) + 1, id = 0;
    uint8_t res = 0;
    coop_rd(s + SENDER_RESERVED, &res, 1), coop_rd(s + SENDER_ID, &id, 4);
    rt_log("coop: root: player %d lights %016llx, %.0f m from this Link: its own event is asked here (%u so far; reserved %u, %08x)", from, (unsigned long long)hash, at_m(a, p), k, res, id);
    return 1;
}

// Actor phase 0 (coop_ent.c coop_ent_phase0), before the actors' calcs
void coop_lightroot_phase0(Cpu *c) {
    static uint32_t tick;
    static char was[64];
    static uint64_t judged[4];
    char ev[64] = "";
    uint64_t me = coop_player_actor(), now = plat_now_ns();
    float p[3];
    uint16_t coop_map_here(void);
    int coop_story_event_name(char *name, int n);
    if (!coop_net_on() || !me || coop_sess_loading() || !coop_rd(me + COOP_ACTOR_POS, p, 12)) {
        out.left = 0, roots = 0, nmine = nasked = 0, was[0] = 0;
        memset(mine, 0, sizeof mine), memset(asked, 0, sizeof asked);
        plat_mutex_lock(&in_lock);
        memset(in, 0, sizeof in), memset(done, 0, sizeof done);
        plat_mutex_unlock(&in_lock);
        return;
    }
    if (tick++ % 10 == 0) {
        void coop_actors_recent_st(int lo, void (*fn)(uint64_t, const char *, uint32_t, int, void *), void *arg);   // coop_world.c
        roots = 0;
        coop_actors_recent_st(2, scan_one, NULL);
    }
    coop_story_event_name(ev, sizeof ev);
    int begins = !strcmp(ev, ROOT_EVENT) && strcmp(was, ROOT_EVENT);
    memcpy(was, ev, sizeof was);
    for (int i = 0; i < roots; i++) {
        uint64_t a = root_live(i), s = a ? sender_of(a) : 0;
        uint8_t res = 0;
        uint32_t id = 0;
        if (!s || at_m(a, p) > ROOT_AT_M) continue;
        coop_rd(s + SENDER_RESERVED, &res, 1), coop_rd(s + SENDER_ID, &id, 4);
        int boots = begins || (res && id == (MSG_DOACTION | DOACTION_BOOT));
        if (boots && has(asked, root[i].hash)) {   // (asked on another's word: not told back; its mark taken off, as main+0x1b28470 does)
            if (!begins) continue;
            uint8_t zero = 0;
            uint32_t none = 0xffffffffu, base = MSG_DOACTION;
            memcpy((void *)(uintptr_t)(s + SENDER_RESERVED), &zero, 1), memcpy((void *)(uintptr_t)(s + 0xb0), &none, 4), memcpy((void *)(uintptr_t)(s + SENDER_ID), &base, 4);
            rt_log("coop: root: the event of %016llx begins here (%u so far)", (unsigned long long)root[i].hash, atomic_fetch_add(&n_began, 1) + 1);
            continue;
        }
        if (!boots || has(mine, root[i].hash)) continue;
        mine[nmine++ % 16] = root[i].hash;
        out.hash = root[i].hash, out.left = 3, out.next_ns = now;
        rt_log("coop: root: this player lights %016llx (%s): told (%u so far)", (unsigned long long)root[i].hash, begins ? "its event" : "its press", atomic_fetch_add(&n_told, 1) + 1);
    }
    if (out.left && now >= out.next_ns) {
        RootPacket pk = {.kind = ROOT_KIND, .map = coop_map_here(), .hash = out.hash};
        coop_net_hit_send(&pk, (int)sizeof pk);
        out.left--, out.next_ns = now + 300000000ull;
    }
    for (int i = 0; i < 4; i++) {
        plat_mutex_lock(&in_lock);
        uint64_t h = in[i].hash, since = in[i].ns;
        int from = in[i].from;
        plat_mutex_unlock(&in_lock);
        if (!h) judged[i] = 0;
        if (!h || !ask(c, h, from, since, &judged[i], p, now)) continue;
        atomic_fetch_add(&n_heard, 1);
        judged[i] = 0;
        plat_mutex_lock(&in_lock);
        in[i].hash = 0, done[ndone].hash = h, done[ndone].ns = now, ndone = (ndone + 1) % 8;
        plat_mutex_unlock(&in_lock);
    }
    static uint64_t said;
    if ((atomic_load(&n_told) || atomic_load(&n_heard)) && now - said > 30000000000ull) {
        said = now;
        rt_log("coop: root: told %u, heard %u; asked here %u (its event began %u), this player not there %u, lit or no press here %u, not loaded here %u, busy over 15 s %u",
               atomic_load(&n_told), atomic_load(&n_heard), atomic_load(&n_asked), atomic_load(&n_began), atomic_load(&n_far), atomic_load(&n_lit), atomic_load(&n_gone), atomic_load(&n_busy));
    }
}
