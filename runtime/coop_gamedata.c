// Co-op: the game data two players share. The story and the quests are each player's own (the tester, 2026-11-25): their
// saves' flags, numbers and states are not shared. What is shared here is a boss fight's phase flags, below ("One fight, not
// one story"); a found Korok has a path of its own (coop_korok.c). A shrine's
// Light of Blessing is got by each player at their own altar, a lightroot by each player's own event (coop_lightroot.c).
//
// Addresses (1.4.3 main; how each was found: docs/coop/facts/engine.md, section 10, and the hand-over note):
//   main+0xa72b00  GameDataMgr::calc (x0 = the manager): 1.2.1 main+0xee9704, the same code (the same offsets 0xd0c,
//                  0xce0, 0xd10, 0xcb8 and per-type queues); its one caller main+0xa72abc locks the manager's mutex
//                  (+0x70) around it and passes [main+0x3ad66b0], as 1.2.1's main+0xee96cc does.
//   main+0xc6a9f0  setEventBool (x0 = the bool table, manager +8; w1 value; x2 the key; w3 the name hash; w4): 1.2.1
//                  main+0x11616bc, the same direct write (+0x16 value, +0xc dirty, the hash onto the changed ring at
//                  table +0x40); its caller main+0xc6a930 is reached from main+0xc6a834, which looks up the same
//                  constant hash 0x2b05cbb9 as 1.2.1's caller of setEventBool. It writes the table directly, not through
//                  the queue, so its writes are taken in its own hook (coop_gamedata_event_bool).
//   main+0x9240d4  the bool queue push: q_claim / q_commit below do what it does.
//
// Game data manager layout (1.4.3, the same as 1.2.1; read in calc). Value type t (0 Bool, 1 BoolArray, 2 Int,
// 3 IntArray, 4 Float, 5 FloatArray, 6 Enum, ... 17 String64Array, in the game's order; Bool64bitKey apart) has a block
// at t * 0x60: +0x10 u32 entry count, +0x18 entries, +0x20 hash map ({u32 name hash, u32 index}, open addressing from
// hash % size, linear probe, 0 ends), +0x2c its size, +0x30 u32 queue capacity, +0x38 queue entries, +0x40 u32 queue
// word (bits 0..19 the slots claimed, 20..27 a commit counter, 28..31 a generation; calc clears the count and steps
// the generation when it has written the queue). Per type:
//   Bool    entries 0x18 bytes, the value the byte at +0x16;      queue 8 bytes {u8 value, u32 hash at +4}
//   Int, Float entries 0x28 bytes, Enum 0x38, the value the u32 at +0x1c. Bool64bitKey: +0xc58 u32 count, +0xc60 entries of
//   0x10 bytes {u64 key, u32 reset type, u8 value at +0xc}
// The hash in a queue entry and in the map is the name's MurmurHash3. (The other types' entries and the sharing of a
// whole save, out of the tree since 2026-11-30, are in this file's history.)
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "coop_game.h"
#include "coop_net.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"

// ---- the manager's per-type blocks
enum { VT_BOOL = 0, VT_INT = 2, VT_FLOAT = 4, VT_ENUM = 6 };
#define TB(t) ((uint32_t)(t) * 0x60u)
#define F_COUNT 0x10
#define F_ENT 0x18
#define F_MAP 0x20
#define F_MSIZE 0x2c
#define F_QCAP 0x30
#define F_QENT 0x38
#define F_QWORD 0x40
#define B_STRIDE 0x18
#define B_VALUE 0x16
#define N_VALUE 0x1c          // Int, Float, Enum: the value
#define K_COUNT 0xc58
#define K_ENTRIES 0xc60
#define K_STRIDE 0x10
#define K_VALUE 0xc

// ---- guest memory (guest addresses are host addresses; the game's own fields, valid while the manager lives)
static inline uint8_t g8(uint64_t a) { return *(volatile uint8_t *)(uintptr_t)a; }
static inline uint32_t g32(uint64_t a) { uint32_t v; memcpy(&v, (const void *)(uintptr_t)a, 4); return v; }
static inline uint64_t g64(uint64_t a) { uint64_t v; memcpy(&v, (const void *)(uintptr_t)a, 8); return v; }
static inline void p32(uint64_t a, uint32_t v) { memcpy((void *)(uintptr_t)a, &v, 4); }

// MurmurHash3 x86 32-bit, seed 0: the game's hash of game data names (and of an Enum's value names).
static uint32_t mm3(const char *s) {
    const uint8_t *p = (const uint8_t *)s;
    size_t len = strlen(s), n = len / 4;
    uint32_t h = 0, k;
    for (size_t i = 0; i < n; i++) {
        memcpy(&k, p + 4 * i, 4);
        k *= 0xcc9e2d51u, k = k << 15 | k >> 17, k *= 0x1b873593u;
        h ^= k, h = h << 13 | h >> 19, h = h * 5 + 0xe6546b64u;
    }
    k = 0;
    switch (len & 3) {
    case 3: k ^= (uint32_t)p[4 * n + 2] << 16; // fall through
    case 2: k ^= (uint32_t)p[4 * n + 1] << 8;  // fall through
    case 1: k ^= p[4 * n], k *= 0xcc9e2d51u, k = k << 15 | k >> 17, k *= 0x1b873593u, h ^= k;
    }
    h ^= (uint32_t)len;
    h ^= h >> 16, h *= 0x85ebca6bu, h ^= h >> 13, h *= 0xc2b2ae35u, h ^= h >> 16;
    return h;
}

// ---- the tables
// An entry's index in value type vt's table from its name hash, -1 when it has none.
static int64_t map_index(uint64_t gmd, int vt, uint32_t h) {
    uint64_t b = gmd + TB(vt), map = g64(b + F_MAP);
    uint32_t size = g32(b + F_MSIZE), count = g32(b + F_COUNT);
    if (!map || !size || !h) return -1;
    uint32_t start = h % size, i = start;
    do {
        uint32_t have = g32(map + (uint64_t)i * 8);
        if (have == h) { uint32_t idx = g32(map + (uint64_t)i * 8 + 4); return idx < count ? (int64_t)idx : -1; }
        if (!have) return -1;
        i = i + 1 >= size ? 0 : i + 1;
    } while (i != start);
    return -1;
}
static int bool_value(uint64_t gmd, int64_t idx) { return g8(g64(gmd + F_ENT) + (uint64_t)idx * B_STRIDE + B_VALUE); }

// A queue slot claimed as the game's push does (main+0x9240d4): raise the count, get the slot; the caller writes it and
// calls q_commit, which steps the commit counter. 0 when the queue is full (the rest waits for the next frame).
static uint64_t q_claim(uint64_t gmd, uint32_t word_off, uint32_t cap_off, uint32_t ent_off, uint32_t stride) {
    uint32_t *w = (uint32_t *)(uintptr_t)(gmd + word_off), cap = g32(gmd + cap_off);
    uint32_t old = __atomic_load_n(w, __ATOMIC_ACQUIRE), n;
    uint64_t ents = g64(gmd + ent_off);
    if (!ents) return 0;
    for (;;) {
        n = old & 0xfffff;
        if (n >= cap) return 0;
        if (__atomic_compare_exchange_n(w, &old, old + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
    }
    return ents + (uint64_t)n * stride;
}
static void q_commit(uint64_t gmd, uint32_t word_off) {
    uint32_t *w = (uint32_t *)(uintptr_t)(gmd + word_off);
    uint32_t cur = __atomic_load_n(w, __ATOMIC_ACQUIRE), nw;
    do nw = (cur & 0x0ff00000u) == 0x0ff00000u ? (cur & 0xf00fffffu) : cur + 0x100000u;
    while (!__atomic_compare_exchange_n(w, &cur, nw, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
}
#define Q_OF(vt) TB(vt) + F_QWORD, TB(vt) + F_QCAP, TB(vt) + F_QENT
static int push_bool(uint64_t gmd, uint8_t v, uint32_t h) {
    uint64_t e = q_claim(gmd, Q_OF(VT_BOOL), 8);
    if (!e) return 0;
    *(volatile uint8_t *)(uintptr_t)e = v;
    p32(e + 4, h);
    q_commit(gmd, TB(VT_BOOL) + F_QWORD);
    return 1;
}

// ---- One fight, not one story (the lead's go of 2026-11-25) -----------------------------------------------------------
// The tester's rule: the story is each player's own, but a fight two players are in together is one fight. A boss fight's
// phases are bool world flags its arena's logic and events set, and each gates placements of the arena (their Presence):
// the finale's waves (Set_Ganondorf_ArmyBattle_*: TriggerGameDataSetBoolTrue 'DefeatGanondorf_ArmyWave1' driven by an AND
// over the wave's enemies, under the MainChallenge step DefeatMonsterArmy), the next phase's EventRequestActor (Dm_GA_0030,
// 0032, 0028, MainChallenge_BeforeVSGanon, each placed under its wave's flag), walls, areas, rematch bosses [read: the 1.4.3
// Banc placements' Presence and the logic modules]. Each game set its own, so with two players in one fight the walls and
// the next phase could stand a phase apart. So the flags below are shared on their own,
// and only within the fight: a game sends one it sets (to true: a phase reached) while another player stands in its map
// (coop_notices.c's map field) within BOSS_NEAR_M of its Link, and takes one only while its own Link stands in the sender's
// map within BOSS_NEAR_M of the sender's Link, both as this game sees that player (its NetState: coop_players_near_sender
// and the map it states), never as the packet says (README rule 7). Outside a fight each game keeps its own:
// nothing here is caught up later. The list: the plain flags among the arenas' Presence flags (the finale in MinusField E-4,
// the Wind and Fire temples' bosses, the Fire and Water mid-bosses, the Spirit boss, the three maze bosses, the Korok
// forest's colosseum); the "_Exp" flags are expressions of story flags, never set, and so left out. A wave's flag follows
// its enemies' deaths, which the enemy sync carries, so both games mostly set it themselves within moments; the share
// covers the rest. The list holds some flags that stay set for good (the maze bosses' BossKilledOnce,
// SageOfSoul_DungeonBoss_Defeated, SageOfFire_Defeat_Boss, DefeatGanondorf_ArmyClear): deliberately (the lead, 2026-11-25),
// as with a Korok found, two players in one arena fought that boss together and both get its defeat, and only through the
// fight's gate above. The phase's cutscene is each game's own event (its EventRequestActor appears with the flag): counted
// here from the flag taken (or set) to an event's start in this game (coop_story.c's read).
#define BOSS_KIND 0x53534f42u   // "BOSS"
#define BOSS_NEAR_M 200.0f
static const char *const boss_names[] = {
    "DefeatGanondorf_ArmyWave1", "DefeatGanondorf_ArmyWave2", "DefeatGanondorf_ArmyWave3", "DefeatGanondorf_AppearGerudoBoss",
    "DefeatGanondorf_AppearGoronBoss", "DefeatGanondorf_AppearRitoBoss", "DefeatGanondorf_AppearZoraBoss", "DefeatGanondorf_AppearZonauBoss",
    "DefeatGanondorf_AppearBlackZelda", "DefeatGanondorf_ArmyClear", "DefeatGanondorf_ArmyGateOpen", "DefeatGanondorf_IsAppearPitArea",
    "DefeatGanondorf_SageDivide", "LargeDungeonWind_ApppearBoss", "LargeDungeonWind_Presence_Boss", "LargeDungeonFire_OpenBossDoor",
    "SageOfFire_Appear_Boss", "SageOfFire_Defeat_Boss", "SageOfFire_Presence_BossMiddle", "SageOfFire_Appear_BossMiddle",
    "SageOfFire_Defeat_BossMiddle", "SageOfFire_Presence_BossMiddle_AirPlane", "SageOfZora_BossInDemoTarVisible",
    "SageOfZora_InBattleLakeBoss", "SageOfZora_MiddleBossDelete", "SageOfZora_MidBossTeasureApeear", "SageOfSoul_DungeonBoss_Defeated",
    "Connect_AkkareMaze_BossKilledOnce", "Connect_GerudoMaze_BossKilledOnce", "Connect_TabantaMaze_BossKilledOnce",
    "ColosseumKorokForest_BossAppear",
};
#define BOSS_N ((int)(sizeof boss_names / sizeof *boss_names))
static uint32_t boss_hash[BOSS_N];
static _Atomic int boss_hash_ready;   // (set last, with release: a reader on another thread sees every hash once it reads 1)
typedef struct { uint32_t kind; uint16_t map, n; float pos[3]; uint32_t hash[8]; } BossPacket;   // the sender's map and Link place; flags set to true
static struct { uint32_t hash; uint64_t first_ns, next_ns; uint8_t left; } boss_out[16];
static struct { uint32_t hash; int from; } boss_in[16];
static int boss_in_n;
static PlatMutex boss_lock = PLAT_MUTEX_INIT;
static _Atomic uint32_t n_boss_sent, n_boss_taken, n_boss_same, n_boss_far_out, n_boss_far_in, n_boss_ev;
static _Atomic uint64_t boss_mark_ns;   // (the last flag taken or set here, from the setter's thread or calc's: an event start after it is counted as its phase's)
static _Atomic int boss_mark_taken;
static int boss_find(uint32_t h) {
    if (!atomic_load_explicit(&boss_hash_ready, memory_order_acquire)) {
        static PlatMutex once = PLAT_MUTEX_INIT;
        plat_mutex_lock(&once);
        if (!atomic_load_explicit(&boss_hash_ready, memory_order_relaxed)) {
            for (int i = 0; i < BOSS_N; i++) boss_hash[i] = mm3(boss_names[i]);
            atomic_store_explicit(&boss_hash_ready, 1, memory_order_release);
        }
        plat_mutex_unlock(&once);
    }
    for (int i = 0; i < BOSS_N; i++) if (boss_hash[i] == h) return i;
    return -1;
}
static int boss_me(uint16_t *map, float p[3]) {   // this game's map and Link place
    uint16_t coop_map_here(void);
    uint64_t me = coop_player_actor();
    *map = coop_map_here();
    return me && coop_rd(me + COOP_ACTOR_POS, p, 12);
}
static int boss_peer_near(void) {   // another player in this game's map within BOSS_NEAR_M of its Link
    uint16_t map;
    float p[3];
    if (!boss_me(&map, p)) return 0;
    int ids[COOP_MAX_PLAYERS];
    char names[COOP_MAX_PLAYERS][17];
    int n = coop_net_players(ids, names, COOP_MAX_PLAYERS);
    for (int i = 0; i < n; i++) {
        NetState st;
        uint64_t age = 0;
        if (ids[i] == coop_net_id() || !coop_net_remote(ids[i], &st, &age) || st.map != map) continue;
        float dx = st.pos[0] - p[0], dy = st.pos[1] - p[1], dz = st.pos[2] - p[2];
        if (dx * dx + dy * dy + dz * dz <= BOSS_NEAR_M * BOSS_NEAR_M) return 1;
    }
    return 0;
}
static void boss_note(uint32_t h, uint8_t v, uint64_t now) {   // this game set a listed flag
    int k = boss_find(h);
    if (k < 0 || v != 1) return;
    atomic_store(&boss_mark_taken, 0), atomic_store(&boss_mark_ns, now);
    if (!boss_peer_near()) { atomic_fetch_add(&n_boss_far_out, 1); return; }
    plat_mutex_lock(&boss_lock);
    int f = -1;
    for (int i = 0; i < 16 && f < 0; i++) if (boss_out[i].hash == h || !boss_out[i].left) f = i;
    if (f >= 0) boss_out[f].hash = h, boss_out[f].first_ns = boss_out[f].next_ns = now, boss_out[f].left = 3;
    plat_mutex_unlock(&boss_lock);
    rt_log("coop: boss: %s set in this game: told to the players in this fight", boss_names[k]);
}
static void boss_send(uint64_t now) {   // each flag sent three times, at once, 0.5 s and 2 s later (UDP)
    BossPacket p = {.kind = BOSS_KIND};
    if (!boss_me(&p.map, p.pos)) return;
    plat_mutex_lock(&boss_lock);
    for (int i = 0; i < 16 && p.n < 8; i++) {
        if (!boss_out[i].left || now < boss_out[i].next_ns) continue;
        p.hash[p.n++] = boss_out[i].hash;
        boss_out[i].left--, boss_out[i].next_ns = now + (boss_out[i].left == 2 ? 500000000ull : 1500000000ull);
    }
    plat_mutex_unlock(&boss_lock);
    if (p.n) coop_net_hit_send(&p, (int)offsetof(BossPacket, hash) + p.n * 4), atomic_fetch_add(&n_boss_sent, p.n);
}
int coop_gamedata_take(const void *data, int n, int from) {   // coop_hitchan.c's packet loop: 1 when it was a boss packet, or a lightroot's
    int coop_lightroot_take(const void *data, int n, int from);   // coop_lightroot.c
    if (coop_lightroot_take(data, n, from)) return 1;
    const BossPacket *p = data;
    if (n < (int)offsetof(BossPacket, hash) || p->kind != BOSS_KIND) return 0;
    if (p->n > 8 || n != (int)offsetof(BossPacket, hash) + p->n * 4 || from < 1 || from > COOP_MAX_PLAYERS || from == coop_net_id()) return 1;
    uint16_t map;
    float q[3];
    NetState st;
    uint64_t age = 0;
    int coop_players_near_sender(int from, const float p[3], float m);   // coop_players.c: this game's own view of that player
    if (!boss_me(&map, q) || !coop_net_remote(from, &st, &age) || st.map != map || !coop_players_near_sender(from, q, BOSS_NEAR_M)) {
        atomic_fetch_add(&n_boss_far_in, p->n);
        return 1;
    }
    plat_mutex_lock(&boss_lock);
    for (int i = 0; i < p->n && boss_in_n < 16; i++) if (boss_find(p->hash[i]) >= 0) boss_in[boss_in_n].hash = p->hash[i], boss_in[boss_in_n++].from = from;
    plat_mutex_unlock(&boss_lock);
    return 1;
}
// Test (TOTK_COOP_TEST_GAMEDATA=1; tools/coop/gamedata_check.py): every bool, number, state and flag key of this game's data,
// written to logs/gamedata-first.bin 12 s after its world's clock runs and to logs/gamedata-last.bin every 20 s after: records of
// {u32 type, u32 value, u64 the name's hash or the key}. Read only.
static void dump_test(uint64_t gmd, uint64_t me, uint64_t now) {
    static int on = -1, wrote;
    static uint64_t since, next;
    if (on < 0) on = cfg_get("TOTK_COOP_TEST_GAMEDATA") != NULL;
    if (!on || !gmd) return;
    int64_t wus = frame_step_world_us();   // (the save's world clock: its load has written what it writes by then)
    if (!me || wus < 0) since = 0;
    else if (!since) since = now, next = 0;
    if (!since || wus < 12000000 || now < next) return;
    next = now + 20000000000ull;
    FILE *f = fopen(wrote ? "logs/gamedata-last.bin" : "logs/gamedata-first.bin", "wb");
    if (!f) return;
    wrote = 1;
    static const struct { int vt; uint32_t stride; } T[4] = {{VT_BOOL, B_STRIDE}, {VT_INT, 0x28}, {VT_FLOAT, 0x28}, {VT_ENUM, 0x38}};
    struct { uint32_t type, value; uint64_t id; } r;
    uint32_t n = 0;
    for (int k = 0; k < 4; k++) {
        uint64_t b = gmd + TB(T[k].vt), map = g64(b + F_MAP), ents = g64(b + F_ENT);
        uint32_t size = g32(b + F_MSIZE), count = g32(b + F_COUNT);
        for (uint32_t i = 0; map && ents && i < size; i++) {
            uint32_t h = g32(map + (uint64_t)i * 8), idx = g32(map + (uint64_t)i * 8 + 4);
            if (!h || idx >= count) continue;
            uint64_t e = ents + (uint64_t)idx * T[k].stride;
            r.type = (uint32_t)T[k].vt, r.id = h, r.value = T[k].vt == VT_BOOL ? g8(e + B_VALUE) : g32(e + N_VALUE);
            n += (uint32_t)fwrite(&r, sizeof r, 1, f);
        }
    }
    uint64_t keys = g64(gmd + K_ENTRIES);
    for (uint32_t i = 0, kn = g32(gmd + K_COUNT); keys && i < kn; i++) {
        uint64_t e = keys + (uint64_t)i * K_STRIDE;
        r.type = 0x20, r.id = g64(e), r.value = g8(e + K_VALUE);
        n += (uint32_t)fwrite(&r, sizeof r, 1, f);
    }
    fclose(f);
    rt_log("coop: gamedata: test: %u entries written at %.1f s", n, (double)(now - since) / 1e9);
}

// GameDataMgr::calc's entry (coop_spawn.c coop_hook), its thread; x0 = the manager; me: this game's Link (0 outside the world).
void coop_gamedata_calc(uint64_t gmd, uint64_t me) {
    uint64_t now = plat_now_ns();
    dump_test(gmd, me, now);
    if (!gmd || !me) return;
    {   // (the pending requests of this game)
        uint64_t b = gmd + TB(VT_BOOL);
        uint32_t cap = g32(b + F_QCAP), n = g32(b + F_QWORD) & 0xfffff;
        uint64_t ents = g64(b + F_QENT);
        for (uint32_t i = 0; ents && i < n && i < cap; i++) {
            uint64_t e = ents + (uint64_t)i * 8;
            uint32_t h = g32(e + 4);
            if (!h) break;
            int64_t idx = boss_find(h) >= 0 ? map_index(gmd, VT_BOOL, h) : -1;
            if (idx >= 0 && bool_value(gmd, idx) != (g8(e) & 1)) boss_note(h, g8(e) & 1, now);
        }
    }
    plat_mutex_lock(&boss_lock);
    int done = 0;
    for (; done < boss_in_n; done++) {
        uint32_t h = boss_in[done].hash;
        int k = boss_find(h);
        int64_t idx = map_index(gmd, VT_BOOL, h);
        if (k < 0 || idx < 0) continue;
        if (bool_value(gmd, idx)) { atomic_fetch_add(&n_boss_same, 1); continue; }
        if (!push_bool(gmd, 1, h)) break;   // (the queue full: next frame)
        atomic_store(&boss_mark_taken, 1), atomic_store(&boss_mark_ns, now);
        uint32_t c = atomic_fetch_add(&n_boss_taken, 1) + 1;
        rt_log("coop: boss: player %d's %s taken here: this fight's next phase (%u taken)", boss_in[done].from, boss_names[k], c);
    }
    memmove(boss_in, boss_in + done, (size_t)(boss_in_n - done) * sizeof *boss_in), boss_in_n -= done;
    plat_mutex_unlock(&boss_lock);
    boss_send(now);
    {   // an event's start in this game after a phase flag: its delay from the flag (coop_story.c's read)
        int coop_story_event_name(char *name, int n);
        static char was[64];
        char ev[64];
        coop_story_event_name(ev, sizeof ev);
        uint64_t mark = atomic_load(&boss_mark_ns);
        if (ev[0] && strcmp(ev, was) && mark && now - mark < 30000000000ull) {
            uint32_t c = atomic_fetch_add(&n_boss_ev, 1) + 1;
            rt_log("coop: boss: event '%s' starts here %.1f s after a phase flag %s (%u such)", ev, (double)(now - mark) / 1e9,
                   atomic_load(&boss_mark_taken) ? "taken from another game" : "set by this game", c);
            atomic_store(&boss_mark_ns, 0);
        }
        snprintf(was, sizeof was, "%s", ev);
    }
    static uint64_t said;
    if ((atomic_load(&n_boss_sent) || atomic_load(&n_boss_taken) || atomic_load(&n_boss_far_in)) && now - said > 30000000000ull) {
        said = now;
        rt_log("coop: boss: phase flags sent %u, taken %u, already set here %u; not sent (no player in this fight) %u, not taken (this Link not in the sender's fight) %u; events after a phase flag %u",
               atomic_load(&n_boss_sent), atomic_load(&n_boss_taken), atomic_load(&n_boss_same), atomic_load(&n_boss_far_out),
               atomic_load(&n_boss_far_in), atomic_load(&n_boss_ev));
    }
}

// setEventBool's entry (main+0xc6a9f0, coop_spawn.c coop_hook): x0 the bool table (manager +8), w1 the value, x2 the
// key ({+0 a name map: +8 entries {u32 hash, u32 table hash}, +0x14 size; +0xc 1 for an array key}), w3 the name's
// hash. It writes the table directly (no queue): a boss fight's phase flag set by an event ("One fight, not one story").
int coop_gamedata_event_bool(Cpu *c, uint64_t addr) {
    (void)addr;
    uint32_t bh = (uint32_t)c->x[3];
    if (boss_find(bh) >= 0) boss_note(bh, (uint8_t)(c->x[1] & 1), plat_now_ns());
    return 0;
}
