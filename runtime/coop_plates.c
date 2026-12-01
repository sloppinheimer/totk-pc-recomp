// Co-op: whether another player's stand-in presses a floor plate here (docs/coop/puzzles-and-shrines.md, "Floor plates").
//
// A floor plate (an actor whose name has "SwitchStep": DgnObj_SwitchStepOnce_*, FldObj_SwitchStep_Cave, ...) is a
// Dynamic button body on the GroundObject layer (Ptm_DgnObjStaticDynamicSwitch_01_Button, SwitchStep_Body_1) on a
// slider; its On or Off is the button's travel [read: research zonai/gear-physics body_layers table; coverage2's read
// of the switch]. A stand-in's main body is made static every tick and put at its owner's place (coop_players.c),
// where its owner's Link stands on the pressed button in its own game; so here it overlaps
// the raised button, which the solver can only push down [read: docs/coop/puzzles-and-shrines.md, "Floor plates"; not seen].
// This watch says so in the next play: once a second, for each plate near a stand-in or this Link, the button's height
// against its rest height (its highest while no Link or stand-in is within 3 m), and for a stand-in standing on it (its
// place within 1 m across and 0 to 1.5 m above the button) whether the plate is On: its button within 15 cm of its lowest
// (SelectorSwitchStepOnOff main+0x279c76c, DistanceThreshold 0.15 in every plate's graph), so down by the travel less that:
// 0.36 m of travel, 1.30 m for a large plate (SliderLimitMin of SwitchStep and SwitchStepL). Logged by the
// plate's name and the stand-in's player: pressed once per plate per stand-in, "should be down but is not" at most once
// per plate a minute. Counted.
//
// What presses a plate in one game presses it in the others in that shrine (2026-12-01): the selector that turns a plate On
// reads its slider's travel and nothing else (SelectorSwitchStepOnOff, main+0x279c76c), so whatever holds the button down is
// a press. A game whose button is down of itself (a Link, a box, a stand-in: as deep
// as the plate is On, on_depth) says so five times a second (the hit switches' packet, coop_switch.c); the others push
// their own button down (its body's velocity, against a motor of force 80 to 90) while that word is fresh. A game that has
// pushed a button says nothing of it until it has come up of itself (a button pushed down may stay there: it is the other's press
// still), or its own Link stands on it (a small one), which it then does not push but judge: so no two games hold a plate down for each
// other after the Link that pressed it has left. A pushed button that sleeps is woken: the flush (main+0x182eb0) hands the velocity to the
// world's main+0x11c96ec with activation 0, which wakes the body before it writes; the setter itself only queues, so the tick may call it [read].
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

uint64_t coop_player_standin(int net_id);                           // coop_players.c
int coop_life_bodies(Cpu *c, uint64_t actor, uint64_t *out, int max);   // coop_life.c

#define PLATE_N 64
#define PLATE_HOLD 700000000ull    // a press heard holds the button so long
uint64_t en_hash_of(uint64_t actor);                                // coop_enemy.c: the placement hash
static struct { uint64_t hash, ns; } heard[16];                     // (the net thread's; hk)
static PlatMutex hk = PLAT_MUTEX_INIT;
static uint32_t n_told, n_pushed;
static struct { uint64_t hash, actor; uint32_t gen; uint8_t pushing, pushed; } more[64];   // (plates[]'s, beside it; pushed: not come up since)
void coop_plates_take(uint64_t hash) {   // (coop_switch.c: another game in this map says that plate is down there)
    uint64_t now = plat_now_ns();
    int f = -1;
    plat_mutex_lock(&hk);
    for (int i = 0; i < 16 && f < 0; i++) if (heard[i].hash == hash) f = i;
    for (int i = 0; i < 16 && f < 0; i++) if (now - heard[i].ns > PLATE_HOLD) f = i;
    if (f >= 0) heard[f].hash = hash, heard[f].ns = now;
    plat_mutex_unlock(&hk);
}
static struct { uint64_t actor; float rest; int have_rest; uint64_t up_said_ns; uint32_t down_said; char name[48]; } plates[PLATE_N];
static uint32_t n_on, n_down, n_up;
typedef struct { uint64_t found[PLATE_N]; int n; float who[COOP_MAX_PLAYERS + 1][3]; int nw; } Scan;
// Every actor pack with a "SwitchSlider" and SelectorSwitchStepOnOff (by name; counted in the packs, 1.4.3).
static int is_plate(const char *n) {
    return strstr(n, "SwitchStep") || strstr(n, "SteppingSwitch") || !strncmp(n, "FldObj_AncientPillarSwitch", 26) || !strcmp(n, "SkyObj_Structure_Parts_Variant_B_85");
}
static float on_depth(const char *n) {   // how far down the button is when the plate is On
    int large = strstr(n, "SwitchStepL") || strstr(n, "SwitchStepOnce_B") || strstr(n, "SwitchStepOnce_A_L") || !strcmp(n, "SkyObj_Structure_Parts_Variant_B_85");
    return (large ? 1.30f : 0.36f) - 0.15f;
}
static void scan_fn(uint64_t a, void *arg) {
    Scan *s = arg;
    char nm[48];
    if (s->n >= PLATE_N || !is_plate(coop_actor_name(a, nm, sizeof nm))) return;
    float p[3];
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    for (int i = 0; i < s->nw; i++) {
        float dx = p[0] - s->who[i][0], dz = p[2] - s->who[i][2];
        if (dx * dx + dz * dz < 30.f * 30.f) { s->found[s->n++] = a; return; }
    }
}
static int is_dynamic(uint64_t body) {   // (as coop_enemy_copy.c body_type reads it: neither static 0x40 nor keyframed 0x80)
    uint64_t f = coop_rd_ptr(body + 0x68);
    return body && !(f & 0x40) && !(f & 0x80);
}
static uint64_t button_body;   // (button_at's last)
static int button_at(Cpu *c, uint64_t plate, float out[3]) {   // its first dynamic body's place (its 3x4 pose at +0x98)
    uint64_t b[32];
    int nb = coop_life_bodies(c, plate, b, 32);
    for (int i = 0; i < nb; i++) {
        float m[12];
        if (!b[i] || !is_dynamic(b[i]) || !coop_rd(b[i] + 0x98, m, sizeof m)) continue;
        out[0] = m[3], out[1] = m[7], out[2] = m[11], button_body = b[i];
        return 1;
    }
    return 0;
}
static void plates_share(Cpu *c, uint64_t now) {   // each tick: the presses heard pushed; ten times a second, those here judged and told
    static uint64_t last_judge, last_sent;
    uint64_t h[8];
    int n = 0, judge = now - last_judge >= 100000000ull, send = now - last_sent >= 200000000ull;
    if (judge) last_judge = now;
    float lp[3] = {0};
    uint64_t me = coop_player_actor();
    int have_lp = me && coop_rd(me + COOP_ACTOR_POS, lp, 12);
    for (int i = 0; i < PLATE_N; i++) {
        uint64_t a = plates[i].actor;
        int32_t st = 0;
        uint32_t g = 0;
        float bp[3];
        if (!a || !more[i].hash || !plates[i].have_rest) continue;
        int push = 0;
        plat_mutex_lock(&hk);
        for (int k = 0; k < 16 && !push; k++) push = heard[k].hash == more[i].hash && now - heard[k].ns < PLATE_HOLD;
        plat_mutex_unlock(&hk);
        if (!push && !judge) { more[i].pushing = 0; continue; }
        if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || !coop_rd(a + 0x10, &g, 4) || g != more[i].gen || a != more[i].actor || !button_at(c, a, bp)) continue;
        float deep = on_depth(plates[i].name), dx = lp[0] - bp[0], dz = lp[2] - bp[2], dy = lp[1] - bp[1];
        int mine = have_lp && deep < 1 && dx * dx + dz * dz < 1 && dy > -0.3f && dy < 1.5f;   // (this Link stands on it; a large one is pushed all the same, as a Link may be too light for it)
        if (push && !mine) {
            _Alignas(16) float v[4] = {0, -3.0f, 0, 0};
            coop_guest_call(c, MOD_MAIN_BASE + 0x567750, button_body, (uint64_t)(uintptr_t)v, 0, 0);   // SetLinearVelocity
            more[i].pushed = 1;
            if (!more[i].pushing && n_pushed++ < 60) rt_log("coop: plate: %s %016llx is down in another game: pushed down here too (from %.1f cm; %u so far)", plates[i].name, (unsigned long long)more[i].hash, (plates[i].rest - bp[1]) * 100.f, n_pushed);
            more[i].pushing = 1;
            continue;
        }
        more[i].pushing = 0;
        int down = plates[i].rest - bp[1] >= deep;
        if (!down) more[i].pushed = 0;
        if (!send || !down || (more[i].pushed && !mine) || n >= 8) continue;
        h[n++] = more[i].hash;
    }
    if (!judge || !send) return;
    last_sent = now;
    if (!n) return;
    void coop_switch_plates_send(const uint64_t *hash, int n);   // coop_switch.c
    coop_switch_plates_send(h, n);
    if (n_told++ < 20) rt_log("coop: plate: %d plate(s) down here: told to the players in this map (%u such)", n, n_told);
}
void coop_plates_tick(Cpu *c) {
    static uint64_t last;
    uint64_t now = plat_now_ns();
    plates_share(c, now);
    if (now - last < 1000000000ull) return;
    last = now;
    static Scan s;
    memset(&s, 0, sizeof s);
    int who_id[COOP_MAX_PLAYERS + 1];
    uint64_t me = coop_player_actor();
    if (me && coop_rd(me + COOP_ACTOR_POS, s.who[s.nw], 12)) who_id[s.nw++] = -1;
    for (int id = 0; id <= COOP_MAX_PLAYERS && s.nw <= COOP_MAX_PLAYERS; id++) {
        uint64_t a = coop_player_standin(id);
        if (a && coop_rd(a + COOP_ACTOR_POS, s.who[s.nw], 12)) who_id[s.nw++] = id;
    }
    for (int i = 0; i < PLATE_N; i++) {   // (a plate gone, unloaded or another actor at its address, let go of)
        int32_t st = 0;
        char nm[48];
        if (plates[i].actor && (!coop_rd(plates[i].actor + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || strcmp(coop_actor_name(plates[i].actor, nm, sizeof nm), plates[i].name)))
            plates[i].actor = 0;
    }
    if (s.nw <= 1) return;   // (no stand-in here)
    void coop_actors_live(void (*fn)(uint64_t actor, void *arg), void *arg);   // coop_world.c
    coop_actors_live(scan_fn, &s);
    for (int k = 0; k < s.n; k++) {
        uint64_t a = s.found[k];
        float bp[3];
        if (!button_at(c, a, bp)) continue;
        int pi = -1;
        for (int i = 0; i < PLATE_N && pi < 0; i++) if (plates[i].actor == a) pi = i;
        for (int i = 0; i < PLATE_N && pi < 0; i++) if (!plates[i].actor) pi = i, memset(&plates[i], 0, sizeof plates[i]), plates[i].actor = a, coop_actor_name(a, plates[i].name, sizeof plates[i].name);
        if (pi < 0) continue;
        {
            uint32_t g = 0;
            coop_rd(a + 0x10, &g, 4);
            if (!more[pi].hash || more[pi].gen != g || more[pi].actor != a) memset(&more[pi], 0, sizeof more[pi]), more[pi].hash = en_hash_of(a), more[pi].gen = g, more[pi].actor = a;
        }
        int near = 0, on_by = -2;
        for (int i = 0; i < s.nw; i++) {
            float dx = s.who[i][0] - bp[0], dz = s.who[i][2] - bp[2], dy = s.who[i][1] - bp[1];
            if (dx * dx + dz * dz < 9.f) near = 1;
            if (who_id[i] >= 0 && dx * dx + dz * dz < 1.f && dy > -0.3f && dy < 1.5f) on_by = who_id[i];
        }
        if (!near && !more[pi].pushing && (!plates[pi].have_rest || bp[1] > plates[pi].rest)) plates[pi].rest = bp[1], plates[pi].have_rest = 1;
        if (on_by < 0 || !plates[pi].have_rest) continue;
        n_on++;
        float depth = plates[pi].rest - bp[1];
        if (depth >= on_depth(plates[pi].name)) {
            n_down++;
            if (!(plates[pi].down_said & (1u << (on_by & 31))))
                plates[pi].down_said |= 1u << (on_by & 31),
                rt_log("coop: plate: %s %llx pressed by player %d's stand-in here: its button %.1f cm down (%u seconds a stand-in stood on a plate, %u down, %u up)", plates[pi].name, (unsigned long long)a, on_by, depth * 100.f, n_on, n_down, n_up);
        } else {
            n_up++;
            if (now - plates[pi].up_said_ns > 60000000000ull)
                plates[pi].up_said_ns = now,
                rt_log("coop: plate: %s %llx: player %d's stand-in stands on it here but its button is not down (%.1f cm; %u seconds a stand-in stood on a plate, %u down, %u up)", plates[pi].name, (unsigned long long)a, on_by, depth * 100.f, n_on, n_down, n_up);
        }
    }
}
