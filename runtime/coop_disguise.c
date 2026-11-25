// Co-op: a disguised Yiga revealed in another game is not also shown here in disguise (docs/coop/story-moments.md,
// "What a quest makes"; TOTK_COOP_STORY_DISGUISE, on unless 0).
//
// A disguised Yiga is an NPC (Npc_Assassin_*) that holds its enemy in an ActorHolder slot "Identity"
// (Enemy_Assassin_Junior), made as a member of the NPC's own event at its reveal (Npc_Assassin_001.bfevfl: the member
// NpcAssassin_Identity, EventMemberCreateMethod, Npc_Assassin_001_Appear) [read: the RomFS]. The reveal plays only in
// the game whose player talks to it; the enemy it makes is announced there (the spawn sync) and copied here, while this
// game's own NPC, whose story never revealed, stands beside the copy in disguise: two figures where the other game has
// one. So while an Enemy_Assassin_* that another game runs (an enemy sync copy, or one the spawn sync made here for
// another game) is within 3 m of this game's Npc_Assassin_*, that NPC is put out of sight and reach:
//   - not drawn: its model controller's "not drawn" byte [comps+0x280]+0x9d set, with 0x200 into +0xac (as a copy's
//     hidden mask is written, coop_enemy_copy.c);
//   - not talked to: its attention sender (the A-button target) switched off as the game's own
//     OneShotAttentionSenderChangeValid does it (its compute main+0xf54cd8): the sender [comps+0x130], bit 0 of its
//     +0x20 set and bit 0 of each of its clients' u16 +0x20 cleared (count +0x98, entries of 0x88 at +0xa0); on again by
//     clearing the bit and main+0xa657b4(sender) [read];
//   - not bumped into: its main body made static every tick (motion type 0, as a stand-in's: it does not fall) and every
//     contact pair of its bodies refused (coop_life.c coop_life_veto, its records given by coop_disguise_ghosts).
// It comes back as it was once no such copy is within 3 m and no Link, this one or a stand-in, is within 60 m (so it
// reappears unseen, as this player's story keeps it). Counted and logged by name.
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "cfg.h"
#include "coop_game.h"
#include "coop_net.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"

uint64_t coop_player_standin(int net_id);         // coop_players.c
int coop_enemy_is_copy(uint64_t actor);           // coop_enemy.c
int coop_spawn_made_for_other(uint64_t actor);    // coop_spawn_sync.c

static int disguise_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_STORY_DISGUISE"); on = !(e && *e == '0'); }
    return on;
}
#define HID_N 16
static struct { _Atomic uint64_t actor; uint8_t hm, att_was, body_type; char name[48]; } hid[HID_N];
static uint32_t n_hidden, n_shown;
#define NEAR_M 3.f
#define AWAY_M 60.f

static uint64_t comps(uint64_t a) { return a ? coop_rd_ptr(a + 0x228) : 0; }
static uint64_t main_body(uint64_t a) {
    uint64_t c = comps(a), phys = c ? coop_rd_ptr(c + 0x50) : 0, ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
    return ctl ? coop_rd_ptr(ctl + 0x150) : 0;
}
static int body_type(uint64_t body) {   // (as coop_enemy_copy.c body_type: 0 static, 1 keyframed, 2 dynamic)
    uint64_t flags = coop_rd_ptr(body + 0x68), req = coop_rd_ptr(body + 0x60);
    uint32_t rq = 0, rt = 0;
    if (req && coop_rd(req + 0xd4, &rq, 4) && (rq & 4) && coop_rd(req + 0x80, &rt, 4)) return rt > 2 ? 2 : (int)rt;
    return flags & 0x40 ? 0 : flags & 0x80 ? 1 : 2;
}
static void set_drawn(uint64_t a, uint8_t hm) {
    uint64_t g = coop_rd_ptr(comps(a) + 0x280);
    if (!g) return;
    memcpy((void *)(uintptr_t)(g + 0x9d), &hm, 1);
    __atomic_fetch_or((uint32_t *)(uintptr_t)(g + 0xac), 0x200u, __ATOMIC_SEQ_CST);
}
static int talk_off(uint64_t a) {   // 1 when this switched it off (it was on)
    uint64_t s = coop_rd_ptr(comps(a) + 0x130);
    uint32_t w = 0, n = 0;
    if (!s || !coop_rd(s + 0x20, &w, 4) || (w & 1)) return 0;
    __atomic_fetch_or((uint32_t *)(uintptr_t)(s + 0x20), 1u, __ATOMIC_SEQ_CST);
    uint64_t arr = coop_rd_ptr(s + 0xa0);
    if (!w && arr && coop_rd(s + 0x98, &n, 4) && n < 256)   // (as the node: its clients let go when it goes from on to off)
        for (uint32_t i = 0; i < n; i++) __atomic_fetch_and((uint16_t *)(uintptr_t)(arr + (uint64_t)i * 0x88 + 0x20), (uint16_t)~1u, __ATOMIC_SEQ_CST);
    return 1;
}
static void talk_on(Cpu *c, uint64_t a) {
    uint64_t s = coop_rd_ptr(comps(a) + 0x130);
    uint32_t w = 0;
    if (!s || !coop_rd(s + 0x20, &w, 4) || !(w & 1)) return;
    __atomic_fetch_and((uint32_t *)(uintptr_t)(s + 0x20), ~1u, __ATOMIC_SEQ_CST);
    if (w == 1) coop_guest_call(c, MOD_MAIN_BASE + 0xa657b4, s, 0, 0, 0);   // (as the node: on again only when nothing else held it off)
}
// (coop_life.c coop_life_veto_rebuild) the hidden NPCs, whose every contact pair is refused
int coop_disguise_ghosts(uint64_t *out, int max) {
    int n = 0;
    for (int i = 0; i < HID_N && n < max; i++) { uint64_t a = atomic_load(&hid[i].actor); if (a) out[n++] = a; }
    return n;
}
typedef struct { uint64_t yiga[32]; float yp[32][3]; int ny; uint64_t npc[64]; float np[64][3]; int nn; } Scan;
static void scan_fn(uint64_t a, void *arg) {
    Scan *s = arg;
    char nm[48];
    coop_actor_name(a, nm, sizeof nm);
    if (!strncmp(nm, "Enemy_Assassin_", 15) && s->ny < 32 && (coop_enemy_is_copy(a) || coop_spawn_made_for_other(a)) && coop_rd(a + COOP_ACTOR_POS, s->yp[s->ny], 12)) s->yiga[s->ny++] = a;
    else if (!strncmp(nm, "Npc_Assassin_", 13) && s->nn < 64 && coop_rd(a + COOP_ACTOR_POS, s->np[s->nn], 12)) s->npc[s->nn++] = a;
}
static float d2(const float a[3], const float b[3]) { float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2]; return x * x + y * y + z * z; }
void coop_disguise_tick(Cpu *c) {
    if (!disguise_on()) return;
    for (int i = 0; i < HID_N; i++) {   // every tick: a hidden one stays put (its main body static, as a stand-in's)
        uint64_t a = atomic_load(&hid[i].actor), b = main_body(a);
        if (b) coop_guest_call(c, MOD_MAIN_BASE + 0xae4300, b, 0, 0, 0);
    }
    static uint32_t tick;
    if (tick++ % 10) return;
    static Scan s;
    memset(&s, 0, sizeof s);
    void coop_actors_live(void (*fn)(uint64_t actor, void *arg), void *arg);   // coop_world.c
    coop_actors_live(scan_fn, &s);
    for (int k = 0; k < s.nn; k++) {   // hide each disguised NPC beside another game's revealed Yiga
        uint64_t a = s.npc[k];
        int near = 0, have = 0;
        for (int j = 0; j < s.ny && !near; j++) near = d2(s.np[k], s.yp[j]) < NEAR_M * NEAR_M;
        for (int i = 0; i < HID_N; i++) have |= atomic_load(&hid[i].actor) == a;
        if (!near || have) continue;
        int at = -1;
        for (int i = 0; i < HID_N && at < 0; i++) if (!atomic_load(&hid[i].actor)) at = i;
        if (at < 0) continue;
        uint64_t g = coop_rd_ptr(comps(a) + 0x280), b = main_body(a);
        hid[at].hm = 0;
        if (g) coop_rd(g + 0x9d, &hid[at].hm, 1);
        hid[at].body_type = (uint8_t)(b ? body_type(b) : 2);
        hid[at].att_was = (uint8_t)talk_off(a);
        coop_actor_name(a, hid[at].name, sizeof hid[at].name);
        set_drawn(a, 1);
        atomic_store(&hid[at].actor, a);
        n_hidden++;
        rt_log("coop: story: the disguised %s %llx stands within %.0f m of another game's revealed Yiga: hidden here (not drawn, not talked to, not touched; %u hidden, %u shown again so far)", hid[at].name, (unsigned long long)a, NEAR_M, n_hidden, n_shown);
    }
    float who[COOP_MAX_PLAYERS + 1][3];
    int nw = 0;
    uint64_t me = coop_player_actor();
    if (me && coop_rd(me + COOP_ACTOR_POS, who[nw], 12)) nw++;
    for (int id = 0; id < COOP_MAX_PLAYERS && nw <= COOP_MAX_PLAYERS; id++) { uint64_t sa = coop_player_standin(id); if (sa && coop_rd(sa + COOP_ACTOR_POS, who[nw], 12)) nw++; }
    for (int i = 0; i < HID_N; i++) {   // shown again once no such Yiga is near and no Link sees it
        uint64_t a = atomic_load(&hid[i].actor);
        if (!a) continue;
        int32_t st = 0;
        char nm[48];
        if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || strcmp(coop_actor_name(a, nm, sizeof nm), hid[i].name)) { atomic_store(&hid[i].actor, 0); continue; }   // (gone)
        float p[3];
        if (!coop_rd(a + COOP_ACTOR_POS, p, 12)) continue;
        int keep = 0;
        for (int j = 0; j < s.ny && !keep; j++) keep = d2(p, s.yp[j]) < NEAR_M * NEAR_M;
        for (int j = 0; j < nw && !keep; j++) keep = d2(p, who[j]) < AWAY_M * AWAY_M;
        if (keep) continue;
        atomic_store(&hid[i].actor, 0);
        uint64_t b = main_body(a);
        if (b) coop_guest_call(c, MOD_MAIN_BASE + 0xae4300, b, hid[i].body_type, 0, 0);
        if (hid[i].att_was) talk_on(c, a);
        set_drawn(a, hid[i].hm);
        n_shown++;
        rt_log("coop: story: the disguised %s %llx shown again (no revealed Yiga beside it, no Link within %.0f m; %u hidden, %u shown again so far)", hid[i].name, (unsigned long long)a, AWAY_M, n_hidden, n_shown);
    }
}
