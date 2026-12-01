// Story moments (docs/coop/story-moments.md). Each player follows their own story, and the other games are told only
// what kind of event this Link is in, so its stand-in looks right there: hidden through a cutscene, which the viewer
// does not see and which may move the Link anywhere.
//
// The event manager E = [main+0x3ada558] (the same singleton as [[main+0x395dff8]]) [read]:
// - E+0x58 is the playing event's context P, 0 when no event plays. QueryIsPlayingMainEvent (vtable main+0x388ea38,
//   calc main+0x2686e10) answers [E+0x58] != 0 [read, the lifted C].
// - The playing entry is [[P+0xeb8] + 8 * [P+0xf18]], valid while [P+0xeb0] > [P+0xf18]. main+0x2b3b15c returns its
//   name, a string object at entry+8 (char * at +0, length at +8) [read]. The AI node at main+0x2015e8c (vtable
//   main+0x37044a8, parameters IsIncludeRequest, IsIncludePrepare, IsPlayingMainEvent, EventType) reads its EventType
//   from entry+0x254 [read]; what those numbers mean is not read.
// - The kind is taken from the name, as the event flows are named in Event/EventFlow (1,883 files of 1.4.3): "Dm",
//   "DmT", "DmF" (513) are the cutscenes (DmF_SY_WarpOut and DmF_SY_WarpIn, a travel's, among them), "Npc" and "NPC"
//   (763) the talks, the rest the other events (objects, shops, mini-games). That the playing entry's name is its
//   flow's name is inferred from main+0x2b3b15c's use; the log line names each one, so a play shows it. The plays have
//   (2026-11-30): 'Npc_HiddenKorokGround_D_T' is no flow and no entry of one but a row of RSDB/EventSetting, so the name is the
//   row's (a row names its flow and entry; a cutscene's has its flow's name).
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "coop_game.h"
#include "coop_net.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"

enum { EV_NONE, EV_TALK, EV_DEMO, EV_OTHER };
static const char *const ev_kinds[] = {"none", "a talk", "a cutscene", "another event"};

// The temple bosses' arena events, which are cutscenes too though not "Dm" flows (parts-builder's boss read, gap 7, in
// docs/coop/boss-fights.md): "BossBattle_Common", whose entries Boss_<X>_TransformBoss, Boss_<X>_Uncleared_TransformBoss,
// Boss_<X>_Underground_TransformBoss and PhantomGanon_TransformBoss play a boss's phase change through the Dm_* demos,
// and each Sage's "SageOf<X>_BossAppear", the boss's entrance: an event camera, the Link warped to an anchor and played
// by the event [read: the flows' strings in Event/EventFlow, 1.4.3]. Taken by those entries' names only: the flow
// BossBattle_Common also holds BossBattle_CommonA and _CommonB and is marked WithPlayableEvent, so its name alone could
// hide the stand-in through a fight (the lead's review). The playing entry's name is the row's (above), and the rows of these
// have the entries' names: every row of RSDB/EventSetting whose flow is BossBattle_Common but its two playable ones, the
// Seized Construct's being named Enemy_DungeonBoss_Zonau, and the BossAppear rows, the pyramid's named SageOfGerudo_PyramidBossAppear
// and ...Again [read: the 7,263 rows, 2026-12-01]. Counted once per event ("arena cutscenes").
static _Atomic uint32_t n_arena;
static int arena_demo(const char *name) {
    size_t l = strlen(name);
    return (l > 14 && !strcmp(name + l - 14, "_TransformBoss")) ||
           !strcmp(name, "Enemy_DungeonBoss_Zonau") || !strcmp(name, "Enemy_DungeonBoss_Zonau_Uncleared") ||
           (!strncmp(name, "SageOf", 6) && strstr(name, "BossAppear") != NULL);
}
// (any thread) 1 while this game plays an event (a cutscene, a talk, a quest's), the event manager's +0x58 (above)
int coop_story_event_playing(void) {
    uint64_t E = coop_rd_ptr(MOD_MAIN_BASE + 0x3ada558);
    return E && coop_rd_ptr(E + 0x58) != 0;
}
static int event_now(char *name, int n) {   // this game's playing event: its kind, and its name in name
    if (n > 0) name[0] = 0;
    uint64_t E = coop_rd_ptr(MOD_MAIN_BASE + 0x3ada558), P = E ? coop_rd_ptr(E + 0x58) : 0;
    if (!P) return EV_NONE;
    uint64_t arr = coop_rd_ptr(P + 0xeb8), ent = 0, s = 0;
    int32_t cnt = 0, len = 0;
    uint32_t idx = 0;
    if (arr && coop_rd(P + 0xeb0, &cnt, 4) && cnt > 0 && coop_rd(P + 0xf18, &idx, 4) && idx < (uint32_t)cnt) ent = coop_rd_ptr(arr + 8ull * idx);
    if (ent && (s = coop_rd_ptr(ent + 8)) != 0 && coop_rd(ent + 0x10, &len, 4) && len > 0 && n > 1) {
        int k = len < n - 1 ? len : n - 1;
        if (!coop_rd(s, name, (size_t)k)) k = 0;
        name[k] = 0;
        for (char *q = name; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
    }
    if (!strncmp(name, "Dm", 2)) return EV_DEMO;
    if (arena_demo(name)) return EV_DEMO;
    if (!strncmp(name, "Npc", 3) || !strncmp(name, "NPC", 3)) return EV_TALK;
    return EV_OTHER;
}

// This game's playing event's name ("" none), for coop_korok.c's count of how long a discovery event waited.
int coop_story_event_name(char *name, int n) { return event_now(name, n); }

// The owner's side, once a state: the kind for NetState flags bits 17..18. While in an event it also counts the
// states whose sent clips did not move for a second (every weighted slot's clip and frame as a second before): if
// the talks' clips do not go through the model's animation player (coop_standin_anim.c coop_anim_pack), this count
// grows through them, and the stand-in shows a held pose there (story-moments.md, "What to read next" 2).
static _Atomic uint32_t n_states, n_held, n_changes, n_kind[4];
int coop_story_owner(const CoopAnim *anim) {
    static char name[64], last[64];
    static int last_kind = -1;
    int kind = event_now(name, sizeof name);
    if (kind != last_kind || strcmp(name, last)) {
        if (arena_demo(name)) atomic_fetch_add_explicit(&n_arena, 1, memory_order_relaxed);   // (once per event)
        uint32_t k = atomic_fetch_add(&n_changes, 1);
        if (k < 200) rt_log("coop: story: this Link's event: %s%s%s%s (%u changes; states in an event %u, with clips held a second %u; arena cutscenes %u)", ev_kinds[kind], name[0] ? " '" : "", name, name[0] ? "'" : "",
                            k + 1, atomic_load(&n_states), atomic_load(&n_held), atomic_load(&n_arena));
        last_kind = kind, snprintf(last, sizeof last, "%s", name);
    }
    atomic_fetch_add(&n_kind[kind], 1);
    static uint16_t ref_idx[COOP_ANIM_SLOTS];
    static float ref_f[COOP_ANIM_SLOTS];
    static uint64_t ref_ns;
    uint64_t now = plat_now_ns();
    if (kind != EV_NONE) {
        atomic_fetch_add(&n_states, 1);
        int same = 1;
        for (int i = 0; i < COOP_ANIM_SLOTS && same; i++)
            if (anim[i].idx != 0xffff && anim[i].weight) same = anim[i].idx == ref_idx[i] && anim[i].frame == ref_f[i];
        if (!same || !ref_ns) {
            for (int i = 0; i < COOP_ANIM_SLOTS; i++) ref_idx[i] = anim[i].idx, ref_f[i] = anim[i].frame;
            ref_ns = now;
        } else if (now - ref_ns > 1000000000ull) atomic_fetch_add(&n_held, 1);
    } else ref_ns = 0;
    return kind;
}

// The viewer's side: a stand-in whose owner is in a cutscene is hidden (coop_players.c standin_eaten_hide). Counted.
static _Atomic uint32_t n_hide_changes;
void coop_story_hidden(int slot, int was, int now) {
    if (was == now) return;
    uint32_t k = atomic_fetch_add(&n_hide_changes, 1);
    if (k < 100) rt_log("coop: story: slot %d's stand-in %s (%u changes)", slot, now ? "hidden: its owner is in a cutscene" : "shown: its owner's cutscene ended", k + 1);
}

// ---- Lifts (story-moments.md, "Riding an elevator"). A placed lift the game moves is no object of the sync's: each
// game moves its own, and a Link on one was sent at its world place alone, so another game drew its stand-in at that
// height whatever its own lift did. A Link on a lift now states its place in the lift's frame (NetState.ride_owner
// COOP_RIDE_LIFT, ride_id COOP_OBJ_KEYED | the lift's placement hash folded to 31 bits, the hash read as en_hash_of
// reads it, [[actor+0x370]+0x88], the same in every game) and the other games put its stand-in on their own lift
// where that lift is within LIFT_APART_M of the owner's place (both lifts at one height: no sink, no float between
// them); where it is not (only the owner called it), the stand-in keeps its owner's world place, as before. Which
// actors are lifts: the 1.4.3 actor list's (story-moments.md 4), their far models left out. Their footprint is not
// read: a Link within LIFT_REACH_M across and 0 to LIFT_TOP_M above a lift's origin, whose floor contact is that lift
// (coop_enemy_copy.c en_support_any, the Player controller's contact list the touch scan reads), steps on it; once on,
// it stays while within those bounds (coop_players.c ride_carry). The viewer goes onto its lift within LIFT_APART_M
// of the owner's place and off beyond LIFT_LEAVE_M, or after LIFT_LEAVE_NS beyond LIFT_APART_M, so a lift a little
// behind its owner's does not move the stand-in between the two every few frames (the lead's review); each switch is
// counted. The cached lifts are checked for their generation and name before use (a freed actor's memory reused).
#include "coop_world_int.h"
uint64_t en_hash_of(uint64_t actor);   // coop_enemy.c
#define LIFT_REACH_M 4.0f
#define LIFT_TOP_M 3.0f
#define LIFT_APART_M 1.5f
#define LIFT_LEAVE_M 3.0f
#define LIFT_LEAVE_NS 500000000ull
static int is_lift(const char *nm) {
    static const char *const pre[] = {"Obj_Zonau_DeepElevator_", "MinusObj_Zonau_DeepElevatorBase_", "Obj_GerdoElevatorStep_", "FldObj_HugeMazeElevator_",
                                      "DgnObj_ElectricElevator_", "DgnObj_Small_Lift_"};
    if (strstr(nm, "_Far")) return 0;
    for (unsigned i = 0; i < sizeof pre / sizeof *pre; i++) if (!strncmp(nm, pre[i], strlen(pre[i]))) return 1;
    return strstr(nm, "RailLift") != NULL;
}
uint32_t coop_lift_id(uint64_t a) {
    uint64_t h = en_hash_of(a);
    uint32_t f = (uint32_t)(h ^ (h >> 32)) & ~COOP_OBJ_KEYED;
    return h ? COOP_OBJ_KEYED | (f ? f : 1) : 0;
}
typedef struct { uint64_t a[16]; uint32_t gen[16]; char nm[16][48]; int n; float at[3]; uint32_t want; uint64_t found; } LiftScan;
static void lift_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    (void)key;
    LiftScan *ls = arg;
    float p[3];
    if (!is_lift(nm) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    float dx = p[0] - ls->at[0], dy = p[1] - ls->at[1], dz = p[2] - ls->at[2];
    if (dx * dx + dy * dy + dz * dz > 100.0f * 100.0f) return;
    if (ls->want) { if (!ls->found && coop_lift_id(a) == ls->want) ls->found = a; return; }
    if (ls->n < 16 && coop_rd(a + 0x10, &ls->gen[ls->n], 4)) snprintf(ls->nm[ls->n], sizeof ls->nm[0], "%s", nm), ls->a[ls->n++] = a;
}
// The lifts within 100 m of p, found again at most every 30 calls (the actor list is long). Live ones only.
int coop_lifts_near(const float p[3], uint64_t *out, int max) {
    static LiftScan ls;
    static int calls;
    if (calls++ % 30 == 0) { void coop_actors_recent(void (*fn)(uint64_t, const char *, uint32_t, void *), void *arg); memset(&ls, 0, sizeof ls), memcpy(ls.at, p, 12); coop_actors_recent(lift_fn, &ls); }   // (the shared look: coop_world.c)
    int n = 0;
    for (int i = 0; i < ls.n && n < max; i++) {   // (live, and still that actor: its generation and name)
        int32_t st = 0;
        uint32_t g = 0;
        char nm[48];
        if (!coop_rd(ls.a[i] + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || !coop_rd(ls.a[i] + 0x10, &g, 4) || g != ls.gen[i]) continue;
        if (strcmp(coop_actor_name(ls.a[i], nm, sizeof nm), ls.nm[i])) continue;
        out[n++] = ls.a[i];
    }
    return n;
}
float coop_lift_reach(void) { return LIFT_REACH_M; }
float coop_lift_top(void) { return LIFT_TOP_M; }
// This game's lift of that id within 100 m of near, 0 none.
uint64_t coop_lift_find(uint32_t id, const float near[3]) {
    LiftScan ls;
    memset(&ls, 0, sizeof ls), memcpy(ls.at, near, 12), ls.want = id;
    coop_actors_all(lift_fn, &ls);
    return ls.found;
}
// The sender's test of a near lift: whether this Link's floor contact is that lift (counted).
static _Atomic uint32_t n_lift_contact, n_lift_nocontact;
void coop_lift_contact(int on_it) { atomic_fetch_add(on_it ? &n_lift_contact : &n_lift_nocontact, 1); }
// The viewer's choice at each placement: its own lift (1) or its owner's world place (0), with the hysteresis above.
static _Atomic uint32_t n_lift_rode, n_lift_apart, n_lift_switch;
int coop_lift_ride_ok(int slot, uint32_t id, const float on_lift[3], const float owner_at[3]) {
    static struct { uint32_t id; int on; uint64_t apart_ns; } st[COOP_MAX_PLAYERS];
    if (slot < 0 || slot >= COOP_MAX_PLAYERS) return 0;
    float dx = on_lift[0] - owner_at[0], dy = on_lift[1] - owner_at[1], dz = on_lift[2] - owner_at[2], d = sqrtf(dx * dx + dy * dy + dz * dz);
    uint64_t now = plat_now_ns();
    if (st[slot].id != id) st[slot].id = id, st[slot].on = 0, st[slot].apart_ns = 0;
    int was = st[slot].on;
    if (!was) st[slot].on = d <= LIFT_APART_M;
    else if (d > LIFT_LEAVE_M) st[slot].on = 0;
    else if (d > LIFT_APART_M) { if (!st[slot].apart_ns) st[slot].apart_ns = now; else if (now - st[slot].apart_ns > LIFT_LEAVE_NS) st[slot].on = 0; }
    else st[slot].apart_ns = 0;
    if (!st[slot].on) st[slot].apart_ns = 0;
    int ok = st[slot].on;
    atomic_fetch_add(ok ? &n_lift_rode : &n_lift_apart, 1);
    if (ok != was) {
        uint32_t k = atomic_fetch_add(&n_lift_switch, 1);
        if (k < 40 || (k & 255) == 0)
            rt_log("coop: story: slot %d on a lift: %s (%.2f m apart; switches %u; placements on this game's lift %u, at its owner's place %u; this Link's lift tests by floor contact: on it %u, not %u)", slot,
                   ok ? "placed on this game's lift" : "this game's lift elsewhere: placed at its owner's place", d, k + 1, atomic_load(&n_lift_rode), atomic_load(&n_lift_apart),
                   atomic_load(&n_lift_contact), atomic_load(&n_lift_nocontact));
    }
    return ok;
}
