// The co-op hook dispatcher (coop_hook) and per-poll tick (coop_tick), and the test spawn: TOTK_COOP_TEST_SPAWN and
// TOTK_COOP_SPAWN_FILE ask the game's actor manager for an actor 2 m in front of Link (docs/coop/facts/engine.md,
// coop_ActorMgr_requestCreateActor). Runs on the game thread that polls the gamepad (ov_input.c npad_states), whose
// Cpu rt_call needs.

#include <stdint.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "coop_chars.h"
#include "coop_ctr.h"
#include "coop_game.h"
#include "coop_net.h"
#include "host.h"
#include "input.h"
#include "layout.h"
#include "patches.h"
#include "platform/platform.h"

#define SCENE_SLOT 0x3add238      // [main+] -> +0x1e8 scene (runtime/frame_rate.c player_pos)
#define ACTOR_MGR_SLOT 0x395e008  // [[main+]] = the actor manager the AI node passes as x0
#define REQUEST_CREATE 0x599670   // coop_ActorMgr_requestCreateActor
#define CLAIM_ACTOR 0x1877160     // (handle, link out, 1, 0): what the AI node calls once the handle reads 3
#define SET_DEPENDENCY 0x5b811c   // (actor system, parent, child): queues a parent -> child update dependency
#define ACTOR_SYSTEM_SLOT 0x3ad6d80   // [main+] = the actor system SET_DEPENDENCY takes
#define INPUT_MGR_SLOT 0x3960150      // [[main+]] = the game's controller manager; getController main+0x37ccc0
#define EDGE_TABLE_SLOT 0x395da68     // [[main+]] +0x2f0 count, +0x2f8 edges {parent, child} (16 bytes each)
#define ACTOR_NAME 0x218
#define ACTOR_POS 0x2b4
#define ACTOR_ROT 0x2c0

static const char *names[2] = {"Item_Fruit_A", "Npc_Kokiri007"};   // [1]: TOTK_COOP_TEST_SPAWN can change it
// The handle the manager fills when the actor exists; it keeps the address, so it outlives the call.
static _Alignas(16) uint8_t handles[2][0x40];
static _Alignas(16) uint8_t links[2][0x40];
// The move tour's ask for a fresh test spawn (coop_enemy_act.c moves_step, its enemy dead): asked and made counts
static _Atomic int test_respawn_ask, test_respawned;
void coop_test_spawn_again(void) { atomic_fetch_add(&test_respawn_ask, 1); }
static uint64_t foe;   // the actor TOTK_COOP_TEST_SPAWN made (slot 1), for foe_log   // the actor link the claim fills (the node keeps it at node+0x28)
static int last_status[2] = {-1, -1};
int coop_watch_arm(uint64_t addr, uint64_t len);   // coop_watch_win.c
void coop_watch_disarm(void);
static uint64_t player_actor_cached;    // this PC's Link, refreshed by coop_tick for the calc wrapper
static _Atomic uint64_t copy_dst[16];   // input objects the input copy (coop_hook) has written to

// The helpers this file had copies of are coop_game.c's (one copy each; code review, 2026-11-17).
#define rd coop_rd
#define rd_ptr coop_rd_ptr
#define player_actor coop_player_actor
#define guest_call coop_guest_call
#define actor_name coop_actor_name
#define resident_named coop_resident_named



// Logs the resident actor list (scene component 13): per entry its name (+0x20), id (+0x10), the reference object (+8:
// +0x40 actor, +0x48 id) and that actor's state (+0x24: under 2 not ready, 7..11 going away) and name.
static void dump_resident(const char *tag) {
    uint64_t module = rd_ptr(MOD_MAIN_BASE + SCENE_SLOT), scene = module ? rd_ptr(module + 0x1e8) : 0;
    int32_t count = 0;
    if (!scene || !rd(scene + 0x50, &count, 4) || count < 14) return;
    uint64_t comps = rd_ptr(scene + 0x58), resident = comps ? rd_ptr(comps + 13 * 8) : 0;
    if (!resident || !rd(resident + 0x20, &count, 4) || count < 0 || count > 64) return;
    uint64_t entries = rd_ptr(resident + 0x28);
    rt_log("coop: resident actors %s: %d", tag, count);
    for (int i = 0; entries && i < count; i++) {
        uint64_t e = entries + (uint64_t)i * 0x70, ref = rd_ptr(e + 8), nm = rd_ptr(e + 0x20), actor = 0, an = 0;
        int32_t id = 0, ref_id = 0, state = -1;
        char name[40] = "", aname[40] = "";
        if (nm) rd(nm, name, sizeof name - 1);
        rd(e + 0x10, &id, 4);
        if (ref) { actor = rd_ptr(ref + 0x40); rd(ref + 0x48, &ref_id, 4); }
        if (actor) { rd(actor + 0x24, &state, 4); if ((an = rd_ptr(actor + ACTOR_NAME))) rd(an, aname, sizeof aname - 1); }
        rt_log("coop:   [%d] %s id %d ref %llx (id %d) actor %llx state %d '%s'", i, name, id, (unsigned long long)ref,
               ref_id, (unsigned long long)actor, state, aname);
    }
}










int coop_player_actors(uint64_t *actors, int *net_ids, int max);   // coop_players.c
int coop_player_places(float (*pos)[3], float (*rot)[9], int *ids, uint64_t *actors, int max);   // coop_players.c
// Test (TOTK_COOP_TEST_FOELOG=1): every second, the enemy TOTK_COOP_TEST_SPAWN made: its awareness words (component
// +0x158, the words coop_world.c AWARE_OFF sends: 0xc182 unaware, 0xc082 aware in the first), its distance to this
// PC's Link and to the first other player's stand-in, and the life of both (a stand-in fought by it loses life
// only in its owner's game: contacts_filter), so a test can tell whom it noticed and went for; and its brain verb
// ([BSA+0x58], BSA = component +0x158) and its home pose (actor+0x284, the place QueryEnemyGetHomeOrNestPosition-
// AndRotation main+0x262f020 returns for an actor with no nest; research R23): why a test-spawned Bokoblin leaves
// after about 5 s (PLAN.md step 0). coop_life.c logs its delete and death requests (coop_spawn_test_foe).
uint64_t coop_spawn_test_foe(void) { return foe; }   // (any thread: a stale value only names an actor that is gone)
static void foe_log(void) {
    static int on = -1;
    if (on < 0) on = cfg_get("TOTK_COOP_TEST_FOELOG") != NULL;
    static uint64_t last_us;
    int64_t us = frame_step_world_us();
    if (!on || !foe || us < 0 || (uint64_t)us < last_us + 1000000) return;
    last_us = (uint64_t)us;
    static const uint16_t off[6] = {0x24, 0x58, 0x60, 0x64, 0x70, 0x84};
    uint32_t w[6] = {0};
    uint64_t aw = rd_ptr(rd_ptr(foe + 0x228) + 0x158);
    for (int i = 0; aw && i < 6; i++) rd(aw + off[i], &w[i], 4);
    uint32_t verb = 0;
    float home[3] = {0};
    if (aw) rd(aw + 0x58, &verb, 4);
    rd(foe + 0x284, home, 12);
    float fp[3], mp[3], ps[COOP_MAX_PLAYERS][3], rs[COOP_MAX_PLAYERS][9];
    uint64_t me = player_actor(), acts[COOP_MAX_PLAYERS];
    int ids[COOP_MAX_PLAYERS], n = coop_player_places(ps, rs, ids, acts, COOP_MAX_PLAYERS);
    const float *sp = ps[0];   // the owner's reported place (the stand-in's actor position stays where it was made)
    if (!rd(foe + ACTOR_POS, fp, 12)) { rt_log("coop: test: foe gone"); foe = 0; return; }
    float dme = -1, dst = -1;
    if (me && rd(me + ACTOR_POS, mp, 12)) dme = sqrtf((fp[0] - mp[0]) * (fp[0] - mp[0]) + (fp[1] - mp[1]) * (fp[1] - mp[1]) + (fp[2] - mp[2]) * (fp[2] - mp[2]));
    if (n > 0) dst = sqrtf((fp[0] - sp[0]) * (fp[0] - sp[0]) + (fp[1] - sp[1]) * (fp[1] - sp[1]) + (fp[2] - sp[2]) * (fp[2] - sp[2]));
    char nm[48];
    float ap[3] = {0};   // the stand-in's own actor position: not its owner's place in the first test (enemies may sense it there)
    if (n > 0 && acts[0]) rd(acts[0] + ACTOR_POS, ap, 12);
    rt_log("coop: test: foe %s at %.1f %.1f %.1f (world %.0f s): awareness %x %x %x %x %x %x; %.1f m from this Link, "
           "%.1f m from player %d's stand-in (its actor position %.1f %.1f %.1f); brain verb %u, home %.1f %.1f %.1f",
           actor_name(foe, nm, sizeof nm), fp[0], fp[1], fp[2], us / 1e6, w[0], w[1], w[2], w[3], w[4], w[5], dme, dst, n > 0 ? ids[0] : 0,
           ap[0], ap[1], ap[2], verb, home[0], home[1], home[2]);
}
static void spawn(Cpu *c, int k) {
    if (k == 2) dump_resident("before the Player request");
    uint64_t actor = player_actor();
    float pos[3], rot[9];
    if (!actor || !rd(actor + ACTOR_POS, pos, sizeof pos) || !rd(actor + ACTOR_ROT, rot, sizeof rot) ||
        (pos[0] == 0 && pos[1] == 0 && pos[2] == 0)) {
        rt_log("coop: spawn %s: no player in the world yet", names[k]);
        return;
    }
    uint64_t mgr = rd_ptr(rd_ptr(MOD_MAIN_BASE + ACTOR_MGR_SLOT));
    if (!mgr) {
        rt_log("coop: spawn %s: no actor manager", names[k]);
        return;
    }
    // Guess: the rotation is row-major (MacNativeGames force_at) and Link faces his local +Z, column 2.
    float at[3] = {pos[0] + 2 * rot[2], pos[1] + 0.5f, pos[2] + 2 * rot[8]};
    {   // TOTK_COOP_TEST_SPAWN_AT=x,y,z: at that world place instead (the same enemy in two games: its key is its place);
        // x,y,z,1: and facing the other way from the Link (towards it, when placed in front of it).
        // =standin: 3 m in front of the first other player's stand-in instead, facing it (an enemy next to that
        // player only, in the game that does not own them; tools/coop/standin_foe_3rd.txt). =self: 3 m in front of
        // this PC's Link, facing it: the same place against this game's own player, the control for =standin
        const char *e = k == 1 ? cfg_get("TOTK_COOP_TEST_SPAWN_AT") : NULL;
        float q[3];
        int back = 0;
        if (e && !strcmp(e, "standin")) {
            uint64_t acts[COOP_MAX_PLAYERS];
            int ids[COOP_MAX_PLAYERS];
            float ps[COOP_MAX_PLAYERS][3], rs[COOP_MAX_PLAYERS][9], ap[3] = {0};
            if (coop_player_places(ps, rs, ids, acts, COOP_MAX_PLAYERS) < 1) {
                rt_log("coop: spawn %s: no stand-in to put it beside", names[k]);
                return;
            }
            const float *sp = ps[0], *sr = rs[0];   // the owner's place: the stand-in's actor position is not it
            if (acts[0]) rd(acts[0] + ACTOR_POS, ap, 12);
            rt_log("coop: spawn: the stand-in's actor position reads %.1f %.1f %.1f", ap[0], ap[1], ap[2]);
            memcpy(rot, sr, sizeof rot);
            at[0] = sp[0] + 3 * sr[2], at[1] = sp[1] + 0.5f, at[2] = sp[2] + 3 * sr[8];
            back = 1;
            rt_log("coop: spawn %s 3 m in front of player %d's stand-in at %.1f %.1f %.1f", names[k], ids[0], sp[0], sp[1], sp[2]);
        } else if (e && !strncmp(e, "enemyat,", 8)) {   // =enemyat,<prefix>,<side>[,<command>]: at that enemy and beside it (coop_enemy_act.c)
            char px[48] = "", cm[24] = "";
            float sd = 3;
            sscanf(e + 8, "%47[^,],%f,%23s", px, &sd, cm);
            int coop_enemy_spawn_at(const char *prefix, float side, const char *cmd, int peek, float at[3]);
            if (!coop_enemy_spawn_at(px, sd, cm, 0, at)) { rt_log("coop: spawn %s: no place at the %s yet", names[k], px); return; }
            rt_log("coop: spawn %s at the %s this game runs, at %.1f %.1f %.1f", names[k], px, at[0], at[1], at[2]);
        } else if (e && !strncmp(e, "enemy,", 6)) {   // =enemy,<prefix>,<d>[,<command>]: ahead of that enemy (coop_enemy_act.c)
            char px[48] = "", cm[24] = "";
            float d = 5;
            sscanf(e + 6, "%47[^,],%f,%23s", px, &d, cm);
            int coop_enemy_spawn_ahead(const char *prefix, float d, const char *cmd, float at[3]);
            if (!coop_enemy_spawn_ahead(px, d, cm, at)) { rt_log("coop: spawn %s: no %s run here ahead of which to put it", names[k], px); return; }
            rt_log("coop: spawn %s %.1f m ahead of the front of the %s this game runs%s%s", names[k], d, px, cm[0] ? ", in its " : "", cm);
        } else if (e && !strncmp(e, "side,", 5)) {
            // =side,<d>: d m to this Link's left and right in turn, at its feet's height plus 0.4 m (the molduga-bomb
            // special's cannonballs, NoGravity, so they stay where they are made; research enemy/moves Molduga.md, "The
            // eat, second reading"); rot is row-major with the Link's local +X in column 0
            static int side;
            float d = (float)atof(e + 5), sg = (side++ & 1) ? -1.0f : 1.0f;
            at[0] = pos[0] + sg * d * rot[0], at[1] = pos[1] + 0.4f, at[2] = pos[2] + sg * d * rot[6];
            rt_log("coop: spawn %s %.1f m to this Link's %s at %.1f %.1f %.1f", names[k], d, sg > 0 ? "right" : "left", pos[0], pos[1], pos[2]);
        } else if (e && !strcmp(e, "self")) {
            at[0] = pos[0] + 3 * rot[2], at[1] = pos[1] + 0.5f, at[2] = pos[2] + 3 * rot[8];
            back = 1;
            rt_log("coop: spawn %s 3 m in front of this Link at %.1f %.1f %.1f", names[k], pos[0], pos[1], pos[2]);
        } else if (e && sscanf(e, "%f,%f,%f,%d", &q[0], &q[1], &q[2], &back) >= 3) {
            memcpy(at, q, sizeof at);
            // (a fresh one for the move tour, coop_test_spawn_again: 1.5 m further along x each time, so its place, its
            // key in both games, is not the dead one's)
            at[0] += 1.5f * (float)atomic_load(&test_respawned);
        }
        if (back == 1)
            for (int r = 0; r < 3; r++) rot[r * 3 + 0] = -rot[r * 3 + 0], rot[r * 3 + 2] = -rot[r * 3 + 2];
    }

    // (a name "<actor>~dx,dz": that far along world x and z from the place above, and the actor's name alone asked for:
    // the behaviour tour's partner, object or food beside its enemy, survey.ps1 -Behaviours; TOTK_COOP_TEST_SPAWN's
    // name1+name2@t makes them one after the other at one place otherwise)
    char bare[64];
    const char *nm_ask = names[k], *tl = strchr(names[k], '~');
    if (tl) {
        float ox = 0, oz = 0;
        sscanf(tl + 1, "%f,%f", &ox, &oz);
        snprintf(bare, sizeof bare, "%.*s", (int)(tl - names[k]), names[k]);
        nm_ask = bare, at[0] += ox, at[2] += oz;
    }
    // The game's create request as coop_game.c makes it for every co-op create (it marks the request as the co-op's own,
    // coop_ent_creating, so the entity sync does not take a test spawn for another game's object).
    if (rd_ptr((uint64_t)(uintptr_t)handles[k])) coop_handle_release(c, handles[k]);   // (an earlier request's: its record freed, coop_game.h)
    memset(handles[k], 0, sizeof handles[k]);
    uint64_t ok = coop_request_create(c, nm_ask, at, rot, handles[k]);
    if (k == 1 && (ok & 1)) { extern float coop_test_spawn_pt[8][3]; extern _Atomic int coop_test_spawn_n; int i = atomic_load(&coop_test_spawn_n); if (i < 8) memcpy(coop_test_spawn_pt[i], at, 12), atomic_store(&coop_test_spawn_n, i + 1); }
    rt_log("coop: spawn %s at %.1f %.1f %.1f (Link %.1f %.1f %.1f, facing %.2f %.2f): request %s", names[k], at[0],
           at[1], at[2], pos[0], pos[1], pos[2], rot[2], rot[8], ok & 1 ? "queued" : "refused");
    last_status[k] = -1;
}

// The handle's status (low 16 bits of the word it points to): 0 none, 3 created and waiting to be claimed, 4 failed.
static int handle_status(int k) {
    uint64_t w = rd_ptr((uint64_t)(uintptr_t)handles[k]);
    uint32_t st = 0;
    return w && rd(w, &st, 4) ? (int)(st & 0xffff) : 0;
}

// Once per call site of the gamepad read: the guest call chain (x30, then the frame-pointer chain from x29), as main+
// offsets, to find the code that hands controller input to the Player.
static void log_callers(Cpu *c) {
    static uint64_t seen[8];
    uint64_t ra = c->x[30];
    for (int i = 0; i < 8; i++) {
        if (seen[i] == ra) return;
        if (!seen[i]) { seen[i] = ra; break; }
        if (i == 7) return;
    }
    char line[512];
    int n = snprintf(line, sizeof line, "coop: gamepad read from main+%llx", (unsigned long long)(ra - MOD_MAIN_BASE));
    uint64_t fp = c->x[29];
    for (int d = 0; d < 10 && fp && n < (int)sizeof line - 32; d++) {
        uint64_t next = rd_ptr(fp), ret = rd_ptr(fp + 8);
        if (!ret) break;
        n += snprintf(line + n, sizeof line - n, " <- main+%llx", (unsigned long long)(ret - MOD_MAIN_BASE));
        if (next <= fp) break;
        fp = next;
    }
    rt_log("%s", line);
}


// TOTK_COOP_PROF=3: every function entered on a thread inside a co-op Link's calc, with a sample x0, for finding
// what such a calc changes outside its own actor (HUD prompts). Reported every 10 s with the x0s that a global of
// main holds (a singleton), and cleared.
int coop_in_remote_calc(void);   // coop_players.c
int coop_players_phase(Cpu *c, uint64_t addr);   // coop_players.c: another update phase of a co-op Link
int coop_is_coop_life(uint64_t comp);   // coop_world.c: a co-op Link's life component
int coop_puppet_before_writer(uint64_t pose, uint64_t skel);   // coop_world.c: pose out / a player's pose in
void coop_trace_tick(uint64_t me);   // coop_trace.c
void coop_actor_seen(uint64_t actor);   // coop_world.c
static int prof3;
// TOTK_COOP_PROF=4: inside an enemy's calc (enemy_calc), the functions entered with x0 = this PC's Link or its reference
// object, with their call site: where enemy AI uses the player it fetched.
static int prof4;
static int prof7;   // TOTK_COOP_PROF=7, below coop_fn_hit
static __thread uint64_t enemy_calc;
static uint64_t prof4_ref;
static struct { _Atomic uint64_t fn; _Atomic uint32_t hits; uint64_t x0, lr; } p3[8192];
static void p3_hit(uint64_t addr, uint64_t lr, uint64_t x0) {
    uint32_t h = (uint32_t)((addr >> 2) * 2654435761u) & 8191;
    for (int k = 0; k < 64; k++, h = (h + 1) & 8191) {
        uint64_t have = atomic_load_explicit(&p3[h].fn, memory_order_relaxed);
        if (!have && atomic_compare_exchange_strong(&p3[h].fn, &have, addr)) { p3[h].x0 = x0, p3[h].lr = lr; have = addr; }
        if (have == addr) { atomic_fetch_add_explicit(&p3[h].hits, 1, memory_order_relaxed); return; }
    }
}
static int u64cmp(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}
static void p3_report(void) {
    // Pointers main's writable data holds, and what they point at (one more level: [[main+x]] singletons).
    // Pairs {value, where}: where is the main offset of the global, with bit 63 set for one level down ([[main+x]]).
    static uint64_t *held;
    static size_t nheld;
    uint64_t lo = MOD_MAIN_BASE + 0x357dee8, hi = MOD_MAIN_BASE + 0x3adefd0;
    if (!held) held = malloc(((hi - lo) / 8) * 4 * sizeof *held);
    nheld = 0;
    for (uint64_t a = lo; held && a < hi; a += 8) {
        uint64_t q = 0;
        if (!rd(a, &q, 8) || q < 0x10000 || (q >> 40) > 0x80) continue;
        held[2 * nheld] = q, held[2 * nheld + 1] = a - MOD_MAIN_BASE, nheld++;
        uint64_t q2 = 0;
        if (rd(q, &q2, 8) && q2 > 0x10000 && (q2 >> 40) <= 0x80)
            held[2 * nheld] = q2, held[2 * nheld + 1] = (a - MOD_MAIN_BASE) | (1ull << 63), nheld++;
    }
    if (held) qsort(held, nheld, 2 * sizeof *held, u64cmp);
    char d[160], e[160];
    int n = 0, g = 0;
    for (int i = 0; i < 8192; i++) {
        uint64_t fn = atomic_load(&p3[i].fn);
        if (!fn) continue;
        n++;
        const uint64_t *hit = held ? bsearch(&p3[i].x0, held, nheld, 2 * sizeof *held, u64cmp) : NULL;
        int global = hit != NULL;
        char where[48] = "";
        if (hit) snprintf(where, sizeof where, (hit[1] >> 63) ? "[[main+%#llx]]" : "[main+%#llx]", (unsigned long long)(hit[1] & ~(1ull << 63)));
        if (prof7) {
            uint32_t slot = (uint32_t)(p3[i].x0 >> 32), off = (uint32_t)p3[i].x0;
            char what[48];
            if (slot == 0xffff) snprintf(what, sizeof what, "co-op Link+%#x", off);
            else snprintf(what, sizeof what, "component +%#x, +%#x", slot, off);
            rt_log("coop: prof7 %6u x %s, x0 %s, from %s", atomic_load(&p3[i].hits), ldr_describe(fn, d, sizeof d), what,
                   ldr_describe(p3[i].lr, e, sizeof e));
            atomic_store(&p3[i].hits, 0), atomic_store(&p3[i].fn, 0);
            continue;
        }
        if (prof4) {
            rt_log("coop: prof4 %6u x %s, x0 %s, from %s", atomic_load(&p3[i].hits), ldr_describe(fn, d, sizeof d),
                   p3[i].x0 == prof4_ref ? "Link's reference" : "Link", ldr_describe(p3[i].lr, e, sizeof e));
            if (p3[i].x0 != prof4_ref) rt_log("coop: prof4   (x0 = Link+%#llx)", (unsigned long long)(p3[i].x0 - player_actor_cached));
            atomic_store(&p3[i].hits, 0), atomic_store(&p3[i].fn, 0);
            continue;
        }
        // The control-guide (HUD prompt) code around its table loader main+0xd81910 and stack main+0xd82334.
        int guide = fn >= MOD_MAIN_BASE + 0xd78000 && fn < MOD_MAIN_BASE + 0xd8a000;
        if (guide)
            rt_log("coop: prof3 guide %6u x %s, x0 %llx, from %s", atomic_load(&p3[i].hits), ldr_describe(fn, d, sizeof d),
                   (unsigned long long)p3[i].x0, ldr_describe(p3[i].lr, e, sizeof e));
        if (global) {
            g++;
            rt_log("coop: prof3 %6u x %s, x0 %llx (held by a global %s), from %s", atomic_load(&p3[i].hits),
                   ldr_describe(fn, d, sizeof d), (unsigned long long)p3[i].x0, where, ldr_describe(p3[i].lr, e, sizeof e));
        }
        atomic_store(&p3[i].hits, 0), atomic_store(&p3[i].fn, 0);
    }
    rt_log("coop: prof3: %d functions in co-op Link calcs, %d with a global's object", n, g);
}

// TOTK_COOP_PROF=6: every function entered for the first time once the world has run TOTK_COOP_PROF_AFTER seconds
// (default 20), logged with its world time, caller and whether a co-op Link's calc is running on that thread: what
// a moment (a tip opening, a Game Over) runs that nothing ran before.
static int prof6;
static double prof6_after = 20;
static _Atomic uint64_t p6[1 << 18];
static void p6_hit(uint64_t addr, uint64_t lr) {
    uint32_t h = (uint32_t)((addr >> 2) * 2654435761u) & ((1 << 18) - 1);
    for (int k = 0; k < 256; k++, h = (h + 1) & ((1 << 18) - 1)) {
        uint64_t have = atomic_load_explicit(&p6[h], memory_order_relaxed);
        if (have == addr) return;
        if (!have && atomic_compare_exchange_strong(&p6[h], &have, addr)) {
            double s = frame_step_world_us() / 1e6;
            if (s >= prof6_after) {
                char d[160], e[160];
                rt_log("coop: prof6 new %.2f s: %s from %s%s", s, ldr_describe(addr, d, sizeof d), ldr_describe(lr, e, sizeof e),
                       coop_in_remote_calc() ? " (co-op Link calc)" : "");
            }
            return;
        }
        if (have == addr) return;
    }
}

// TOTK_COOP_PROF=7: functions entered OUTSIDE a co-op Link's calc with x0 = that Link (its first 0x4000 bytes) or
// one of its components (table [actor+0x228], their first 0x400 bytes): the other phases of its update (AI, AS,
// physics, ragdoll) that the calc flag does not cover. Reported every 10 s with p3_report's table.
static uint64_t p7_lo[COOP_MAX_PLAYERS * 160], p7_hi[COOP_MAX_PLAYERS * 160];
static uint32_t p7_slot[COOP_MAX_PLAYERS * 160];   // 0xffff the actor itself, else its component table offset
static _Atomic int p7_n;
int coop_player_actors(uint64_t *actors, int *net_ids, int max);   // coop_players.c
static void p7_refresh(void) {
    uint64_t acts[COOP_MAX_PLAYERS];
    int ids[COOP_MAX_PLAYERS], n = coop_player_actors(acts, ids, COOP_MAX_PLAYERS), k = 0;
    atomic_store(&p7_n, 0);
    for (int i = 0; i < n; i++) {
        p7_lo[k] = acts[i], p7_hi[k] = acts[i] + 0x4000, p7_slot[k] = 0xffff, k++;
        uint64_t t = rd_ptr(acts[i] + 0x228);
        for (int j = 0; t && j < 150; j++) {
            uint64_t comp = rd_ptr(t + j * 8);
            if (comp > 0x100000000ull && comp < 0x8000000000ull) p7_lo[k] = comp, p7_hi[k] = comp + 0x400, p7_slot[k] = j * 8, k++;
        }
    }
    atomic_store(&p7_n, k);
}

// TOTK_COOP_PROF=8 (with TOTK_COOP_TRACE=calc, which tracks whose calc a thread runs): every function entered inside
// this PC's Link's calc with a name-like string in x1..x3 (a char pointer, or a string object's +0 / +8 pointer to
// one), kept as distinct (function, string) pairs and reported every 10 s by function, most strings first: where
// the Player starts animations (AS) by name, for a proxy that replays them (docs/coop/facts/engine.md, section 7.4).
static int prof8;
static struct { _Atomic uint64_t fn; uint32_t hash, hits; char s[40]; } p8[8192];
static __thread uint64_t calc_actor;   // the Player whose ACTOR_CALC this thread runs (TOTK_COOP_TRACE set)
static int name_like(uint64_t p, char out[40]) {
    if (p < 0x100000000ull || p >= 0x8000000000ull) return 0;
    char b[40];
    if (!rd(p, b, sizeof b)) return 0;
    int n = 0;
    while (n < 39 && ((b[n] >= 'A' && b[n] <= 'Z') || (b[n] >= 'a' && b[n] <= 'z') || (b[n] >= '0' && b[n] <= '9') || b[n] == '_')) n++;
    if (n < 3 || n >= 39 || b[n] != 0) return 0;
    memcpy(out, b, n + 1);
    return 1;
}
// TOTK_COOP_PROF=9: every call of main+0x4dcc1c (x0 an AS manager, x1 the AS name as a string object, x2 the
// request: +0x28 slot, +0x34 blend time) inside this PC's Link's calc, logged with the world time.
static int prof9;
void coop_fn_args(uint64_t addr, Cpu *c) {
    if (prof9 && addr == MOD_MAIN_BASE + 0x4dcc1c && calc_actor && calc_actor == player_actor_cached) {
        char nm[40] = "?";
        if (!name_like(rd_ptr(c->x[1]), nm)) name_like(c->x[1], nm);
        int32_t slot = -1;
        float blend = 0;
        rd(c->x[2] + 0x28, &slot, 4), rd(c->x[2] + 0x34, &blend, 4);
        rt_log("coop: as %.3f %s slot %d blend %.2f mgr %llx (actor+%#llx)", frame_step_world_us() / 1e6, nm, slot, blend,
               (unsigned long long)c->x[0], (unsigned long long)(c->x[0] - calc_actor));
    }
    if (!prof8 || !calc_actor || calc_actor != player_actor_cached) return;
    for (int r = 1; r <= 3; r++) {
        char nm[40];
        uint64_t p = c->x[r];
        if (!name_like(p, nm) && !name_like(rd_ptr(p), nm) && !name_like(rd_ptr(p + 8), nm)) continue;
        uint32_t h = 2166136261u;
        for (const char *q = nm; *q; q++) h = (h ^ (uint8_t)*q) * 16777619u;
        h ^= (uint32_t)r;
        uint32_t i = (uint32_t)(((addr * 0x9e3779b97f4a7c15ull) >> 40) ^ h) & 8191;
        for (int k = 0; k < 64; k++, i = (i + 1) & 8191) {
            uint64_t have = atomic_load_explicit(&p8[i].fn, memory_order_relaxed);
            if (have == addr && p8[i].hash == h) { p8[i].hits++; break; }
            if (!have && atomic_compare_exchange_strong(&p8[i].fn, &have, addr)) {
                p8[i].hash = h, p8[i].hits = 1;
                snprintf(p8[i].s, sizeof p8[i].s, "x%d:%s", r, nm);
                break;
            }
        }
    }
}
static void p8_report(void) {
    static uint64_t fns[512];
    static int cnt[512];
    int nf = 0;
    for (int i = 0; i < 8192; i++) {
        uint64_t f = atomic_load(&p8[i].fn);
        if (!f) continue;
        int k = 0;
        while (k < nf && fns[k] != f) k++;
        if (k == nf && nf < 512) fns[nf] = f, cnt[nf++] = 0;
        if (k < nf) cnt[k]++;
    }
    for (int shown = 0; shown < 25; shown++) {
        int best = -1;
        for (int k = 0; k < nf; k++) if (cnt[k] > 0 && (best < 0 || cnt[k] > cnt[best])) best = k;
        if (best < 0 || cnt[best] < 3) break;
        char line[700], d[160];
        int m = snprintf(line, sizeof line, "coop: prof8 %s: %d strings:", ldr_describe(fns[best], d, sizeof d), cnt[best]);
        for (int i = 0; i < 8192 && m < 650; i++)
            if (atomic_load(&p8[i].fn) == fns[best]) m += snprintf(line + m, sizeof line - m, " %s(%u)", p8[i].s, p8[i].hits);
        rt_log("%s", line);
        cnt[best] = -cnt[best];
    }
}
void coop_fn_hit(uint64_t addr, uint64_t lr, uint64_t x0) {
    if (prof6) { p6_hit(addr, lr); return; }
    if (prof7) {
        if (coop_in_remote_calc() || !x0) return;
        int n = atomic_load_explicit(&p7_n, memory_order_relaxed);
        for (int i = 0; i < n; i++)
            if (x0 >= p7_lo[i] && x0 < p7_hi[i]) { p3_hit(addr, lr, ((uint64_t)p7_slot[i] << 32) | (x0 - p7_lo[i])); return; }
        return;
    }
    if (prof3 && coop_in_remote_calc()) p3_hit(addr, lr, x0);
    static _Atomic uint64_t enemy_fns;
    if (prof4 && enemy_calc) {
        atomic_fetch_add_explicit(&enemy_fns, 1, memory_order_relaxed);
        uint64_t me = player_actor_cached;
        if (x0 && ((x0 >= me && x0 < me + 0x4000) || x0 == prof4_ref)) p3_hit(addr, lr, x0);
    }
    if (prof4 && !(atomic_load(&enemy_fns) & 0xfffff)) {
        static _Atomic uint64_t said;
        if (atomic_fetch_add(&said, 1) < 8) rt_log("coop: prof4: %llu function entries inside enemy calcs so far",
                                                     (unsigned long long)atomic_load(&enemy_fns));
    }
}


// ---- entry hooks (cpu.h COOP_HOOKED)
#define INPUT_COPY 0x37d330   // (input object, controller): the per-frame update (main+0x37c944) fills its consumers

#define ACTOR_CALC 0x41bb20   // per-actor update from the actor job (main+0x2f175c), x0 = actor (profiler, 2026-11-03)
static __thread int in_calc;      // this thread runs ACTOR_CALC through the wrapper
static uint8_t neutral[0x200];    // the input object while nothing is held: coop_tick takes it 3 s into the world
static _Atomic int neutral_ok;

int coop_players_calc(Cpu *c, uint64_t addr);    // coop_players.c
void coop_ctl_enter(void);                       // the controller lock (below)
void coop_ctl_leave(void);
int coop_puppet_place(Cpu *c, uint64_t addr);   // coop_players.c: a puppet put at its owner after its physics step
void coop_players_tick(Cpu *c);
int coop_players_gear(Cpu *c, uint64_t addr);
extern __thread uint64_t tl_act_actor;          // coop_enemy_act.c: the copy whose action request the mod is making
int en_act_refuse(Cpu *c, uint64_t off);         // coop_enemy_act.c: an engine call that action ends in, refused

int coop_watch_counts(void) { return 1; }   // (coop_watch_win.c: every fault counts)


static int calc_wrap(Cpu *c, uint64_t addr) {
    uint64_t actor = c->x[0];
    (void)in_calc;
    // This PC's Link: its update takes the controller lock (above), so no co-op Link's controller is in the manager
    // while it reads it. Only while there are co-op Links.
    static __thread int in_mine;
    int coop_players_any(void);   // coop_players.c
    if (!in_mine && actor && actor == player_actor_cached && coop_players_any()) {
        coop_ctl_enter();
        in_mine = 1;
        c->pc = addr;
        rt_dispatch(c);
        in_mine = 0;
        coop_ctl_leave();
        return 1;
    }
    return coop_players_calc(c, addr);   // a stand-in (coop_players.c): run with an empty controller
}

// requestCreateActor calls (TOTK_COOP_TRACE=create): the actor name and whose calc it ran in (calc_actor: the actor
// whose ACTOR_CALC encloses the call on this thread, tracked for Players only).
static int create_trace(Cpu *c) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_TRACE"); on = e && strstr(e, "create"); }
    if (!on) return 0;
    char nm[64] = "", who[40] = "";
    uint64_t np = rd_ptr(c->x[1]);
    if (np) rd(np, nm, sizeof nm - 1);
    uint64_t one = player_actor_cached;
    // The guest frame chain of gear creates (x29 links), to find where the item name comes from.
    if (!strncmp(nm, "Weapon_", 7) || !strncmp(nm, "Armor_", 6)) {
        char line[512];
        int n = snprintf(line, sizeof line, "coop: create '%s' chain: x0..x3 %llx %llx %llx %llx; ", nm, (unsigned long long)c->x[19],
                         (unsigned long long)c->x[20], (unsigned long long)c->x[21], (unsigned long long)c->x[22]);
        uint64_t fp = c->x[29];
        for (int d = 0; d < 9 && fp && n < (int)sizeof line - 40; d++) {
            uint64_t next = rd_ptr(fp), ret = rd_ptr(fp + 8);
            if (!ret) break;
            n += snprintf(line + n, sizeof line - n, " <- main+%llx", (unsigned long long)(ret - MOD_MAIN_BASE));
            if (next <= fp) break;
            fp = next;
        }
        rt_log("%s", line);
    }
    rt_log("coop: create '%s' inside %s (lr main+%llx)", nm,
           !calc_actor ? "no Player calc" : calc_actor == one ? "Link#1's calc" : "another Player's calc",
           (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
    (void)who;
    return 0;
}

// main+0x916860 (x0 an Ultrahand part of a Player): draws the Ultrahand beam into one global pool of segments
// ([main+0x395f6f8]: +0x1f0 count, +0x1f4 capacity, +0x1f8 the used list, +0x200 the free list), first putting every
// used segment back on the free list. With a co-op Link there are two Players, and both ran it at once on two worker
// threads while a player held something with Ultrahand: the free list broke (a read of -1 in main+0x19164e0, the
// push; both games of a play session, 2026-11-05). One thread at a time runs it now.
static PlatMutex beam_lock = PLAT_MUTEX_INIT;
static _Atomic int beam_waits;
// A lock held across a game call is waited for with this thread's virtual core given up: the holder can give its
// core up inside the call (kern_checkpoint), and a waiter holding one on the host lock could leave it none (code
// review, 2026-11-06).
void coop_lock_wait(PlatMutex *m) {
    if (plat_mutex_trylock(m)) return;
    int away = kern_core_away();
    plat_mutex_lock(m);
    kern_core_back(&away);
}
// The input manager's controller ([mgr+0xa0]) is swapped for a co-op Link's around its update
// (coop_players_calc); this PC's Link's update and the co-op Links' run on worker threads, so they take turns: two
// at once could leave the manager on a co-op Link's controller, or let this PC's Link read one (code review).
// Taken again on a thread that holds it (one update inside another's), it only counts.
static PlatMutex coop_ctl_lock = PLAT_MUTEX_INIT;
static __thread int ctl_depth;
void coop_ctl_enter(void) {
    if (!ctl_depth++) coop_lock_wait(&coop_ctl_lock);
}
void coop_ctl_leave(void) {
    if (!--ctl_depth) plat_mutex_unlock(&coop_ctl_lock);
}
// When this Link last held something with Ultrahand: the beam's part object (x0) +0x18 is 5 while it holds, 3 while it
// aims (main+0x916860). coop_players.c: an autobuilt copy that comes apart is passed on to its owner only then.
_Atomic int64_t coop_ultrahand_hold_us;
static int beam_hook(Cpu *c, uint64_t addr) {
    static __thread int inside;
    if (inside) return 0;
    {
        int32_t st = 0;
        if (rd(c->x[0] + 0x18, &st, 4) && st == 5) atomic_store(&coop_ultrahand_hold_us, frame_step_world_us());
    }
    if (!plat_mutex_trylock(&beam_lock)) {
        if (atomic_fetch_add(&beam_waits, 1) < 5) rt_log("coop: the Ultrahand beam was drawn by two threads at once; one waits");
        coop_lock_wait(&beam_lock);
    }
    inside = 1;
    c->pc = addr;
    rt_dispatch(c);
    inside = 0;
    plat_mutex_unlock(&beam_lock);
    return 1;
}
int coop_hook(Cpu *c, uint64_t addr) {
    // an effect or a sound started by key (ELink main+0xa98cf8, SLink main+0xa98d00), hot: the mismatch checker's record
    if (addr == MOD_MAIN_BASE + 0xa98cf8 || addr == MOD_MAIN_BASE + 0xa98d00) {
        void coop_check_emit(Cpu *c, int sound);   // coop_check.c
        coop_check_emit(c, addr == MOD_MAIN_BASE + 0xa98d00);
        return 0;
    }
    if (addr == MOD_MAIN_BASE + 0x340b94) {   // every XLink event made, by any path, hot: the record's "y" and "t" (coop_check.c)
        {   // (the checker's own run of this emit: every hook below ran already. Taken once, so an emit the body makes runs its hooks)
            extern __thread int coop_check_emit_redo;
            if (coop_check_emit_redo) { coop_check_emit_redo = 0; return 0; }
        }
        { int coop_sage_emit(Cpu *c); if (coop_sage_emit(c)) return 1; }   // coop_sage.c: this game's Sages' carried to their copies, a copy's own refused
        { int coop_linkfx_emit(Cpu *c); if (coop_linkfx_emit(c)) return 1; }   // coop_players.c: this Link's carried to its stand-ins, a stand-in's own refused
        { int coop_physfx_emit(Cpu *c); if (coop_physfx_emit(c)) return 1; }   // coop_enemy_physfx.c: an enemy's physics and contact effects carried to its copies, a copy's own refused
        int coop_check_emit_made(Cpu *c);
        return coop_check_emit_made(c);   // (1: it ran the emit itself, a held one's, to read its event: coop_check.c)
    }
    if (addr == MOD_MAIN_BASE + 0x3aab38) {   // an XLink event freed, hot: the record's "q", a held effect's end (coop_check.c)
        void coop_check_emit_end(Cpu *c);
        coop_check_emit_end(c);
        return 0;
    }
    if (addr == MOD_MAIN_BASE + 0x40a240) {   // the body-pair collision predicate (hot): stand-ins off contraptions (coop_life.c)
        int coop_life_veto(Cpu *c);
        return coop_life_veto(c);
    }
    if (COOP_HOOKED_EN(addr)) {   // the enemy sync's hooks (coop_enemy_hooks.c); the node tick among them is hot
        int coop_enemy_hook(Cpu *c, uint64_t off);
        return coop_enemy_hook(c, addr - MOD_MAIN_BASE);
    }
    if (COOP_HOOKED_EL(addr)) { int coop_elem_hook(Cpu *c, uint64_t off); return coop_elem_hook(c, addr - MOD_MAIN_BASE); }   // the element sync (coop_elem.c)
    if (addr == MOD_MAIN_BASE + 0x41bb20 || addr == MOD_MAIN_BASE + 0x50ad74) {   // the actor's calc and the action request: seen by the enemy sync first (coop_enemy_hooks.c)
        int coop_enemy_shared(Cpu *c, uint64_t off);
        if (coop_enemy_shared(c, addr - MOD_MAIN_BASE)) return 1;
    }
    {   // the entity sync (coop_ent_id.c): where the game marks an actor created (hot: first), the synchronous create, the
        // seat claim, the glue manager's list add and the cap's kill
        uint64_t off = addr - MOD_MAIN_BASE;
        if (off == 0x54cb00 || off == 0xa1bc30 || off == 0x502e60 || off == 0x191642c || off == 0x190d924) {
            int coop_ent_hook(Cpu *c, uint64_t addr);
            return coop_ent_hook(c, addr);
        }
        if (off == 0x1c0b83c) {   // an Ultrahand takes hold (x0 the SPR): noted, the function runs as it is
            void coop_ent_grab_seen(uint64_t spr, uint64_t holder);
            coop_ent_grab_seen(c->x[0], 0);
        }
    }
    if (addr == MOD_MAIN_BASE + 0x916860) return beam_hook(c, addr);
    if (addr == MOD_MAIN_BASE + 0x567750 || addr == MOD_MAIN_BASE + 0x25a1f0 || addr == MOD_MAIN_BASE + 0x40e490 ||
        addr == MOD_MAIN_BASE + 0x44be18 || addr == MOD_MAIN_BASE + 0x29ae114 || addr == MOD_MAIN_BASE + 0x29ae7a8 ||
        addr == MOD_MAIN_BASE + 0x29ae7fc || addr == MOD_MAIN_BASE + 0x29a4afc || addr == MOD_MAIN_BASE + 0x25a450) {
        int coop_g1(Cpu *c, uint64_t off);   // G1: writes kept off contraptions another game runs (coop_autobuild.c)
        if (coop_g1(c, addr - MOD_MAIN_BASE)) return 1;
    }
    if (COOP_HOOKED_V3(addr)) {   // contraption sync v3 (coop_life.c)
        int coop_life_v3(Cpu *c, uint64_t off);
        return coop_life_v3(c, addr - MOD_MAIN_BASE);
    }
    // actor lifetime (coop_life.c): the delete and death requests, BondMaker, and the confirm's Zonaite charge
    if (addr == MOD_MAIN_BASE + 0x63baa8 || addr == MOD_MAIN_BASE + 0x63b6b0 || addr == MOD_MAIN_BASE + 0x1953184 ||
        addr == MOD_MAIN_BASE + 0x1b4b738 || addr == MOD_MAIN_BASE + 0x1916830 || addr == MOD_MAIN_BASE + 0x209b754 ||
        addr == MOD_MAIN_BASE + 0x2995024 || addr == MOD_MAIN_BASE + 0x2995068 || addr == MOD_MAIN_BASE + 0x2999fe8 ||
        addr == MOD_MAIN_BASE + 0x18ac48 || addr == MOD_MAIN_BASE + 0x8aaab0 || addr == MOD_MAIN_BASE + 0x1c042bc ||
        addr == MOD_MAIN_BASE + 0x1cf54d4 || addr == MOD_MAIN_BASE + 0x190f034 ||
        addr == MOD_MAIN_BASE + 0x1c0c9b0) {
        int coop_life_hook(Cpu *c, uint64_t addr);
        return coop_life_hook(c, addr);
    }
    // entity-sync.md Phase 0 tests (coop_autobuild.c coop_phase0_hook): a fan's push, the velocity and impulse
    // writes it makes, the on/off node's calc and setter and the two gauge charges
    // contraption copies (coop_autobuild.c, TOTK_COOP_CONTRAPTION): the device switch update, the device force nodes and
    // the body setters they use
    if (addr == MOD_MAIN_BASE + 0x4a3500 || addr == MOD_MAIN_BASE + 0x25a1f0 || addr == MOD_MAIN_BASE + 0x24343f4 || addr == MOD_MAIN_BASE + 0x22fc5f8 || addr == MOD_MAIN_BASE + 0x2458320 || addr == MOD_MAIN_BASE + 0x222d694 || addr == MOD_MAIN_BASE + 0x221cd04 || addr == MOD_MAIN_BASE + 0x230a3fc || addr == MOD_MAIN_BASE + 0x24730dc || addr == MOD_MAIN_BASE + 0x221a7dc || addr == MOD_MAIN_BASE + 0x221420c || addr == MOD_MAIN_BASE + 0x2251440 || addr == MOD_MAIN_BASE + 0x225c52c || addr == MOD_MAIN_BASE + 0x226abd4 || addr == MOD_MAIN_BASE + 0x29ae7a8 || addr == MOD_MAIN_BASE + 0x29ae7fc || addr == MOD_MAIN_BASE + 0x29a4afc) {
        int coop_phase0_hook(Cpu *c, uint64_t addr);
        return coop_phase0_hook(c, addr);
    }
    if (addr == MOD_MAIN_BASE + 0x2487104 || addr == MOD_MAIN_BASE + 0x567750 || addr == MOD_MAIN_BASE + 0x29ae114 ||
        addr == MOD_MAIN_BASE + 0x1fa4ca8 || addr == MOD_MAIN_BASE + 0x1fa4ed4 || addr == MOD_MAIN_BASE + 0x9f9088 ||
        addr == MOD_MAIN_BASE + 0x9fad68) { int coop_phase0_hook(Cpu *c, uint64_t addr); return coop_phase0_hook(c, addr); }
    // Shared world progress (coop_gamedata.c, TOTK_COOP_SHARE_WORLD=1): GameDataMgr::calc (main+0xa72b00, x0 the
    // manager) and setEventBool (main+0xc6a9f0).
    if (addr == MOD_MAIN_BASE + 0xa72b00) {
        { void coop_sess_phase0(void); coop_sess_phase0(); }   // the frame stamp (coop_sess.c), before every sync's pass
        { void coop_check_frame(Cpu *c); coop_check_frame(c); }   // the mismatch checker's frame line, at that stamp (coop_check.c)
        {   // and its gait reads (coop_check.c), guest calls: the registers kept as for the enemy pass below
            void coop_check_gait0(Cpu *c);
            uint64_t x[31], sp = c->sp, pc = c->pc;
            memcpy(x, c->x, sizeof x);
            coop_check_gait0(c);
            memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
        }
        { void coop_swarm_held_phase0(Cpu *c); coop_swarm_held_phase0(c); }   // a Link held by a hand's owner's word: its release (coop_enemy_swarm.c, gate D)
        {   // the enemy sync's pass (coop_enemy.c)
            void coop_enemy_phase0(Cpu *c);
            uint64_t x[31], sp = c->sp, pc = c->pc;
            memcpy(x, c->x, sizeof x);
            coop_enemy_phase0(c);
            memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
        }
        { void coop_players_phase0(void); coop_players_phase0(); }   // this Link's place and the stand-ins' T (coop_players.c)
        { void coop_elem_phase0(Cpu *c); coop_elem_phase0(c); }   // the element sync's pass (coop_elem.c)
        // the contraption sync's pass, which needs every actor link to resolve: GameDataMgr::calc runs each frame at
        // actor phase 0, outside the parallel actor update
        static int seq = -1;
        int coop_ctn_core(void);   // coop_ctn.c: on unless TOTK_COOP_CONTRAPTION=0
        if (seq < 0) seq = coop_ctn_core();
        if (seq) {
            void coop_ent_seq_calc(Cpu *c);   // coop_ent_hooks.c
            uint64_t x[31], sp = c->sp, pc = c->pc;
            memcpy(x, c->x, sizeof x);
            coop_ent_seq_calc(c);
            memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
        }
        void coop_gamedata_calc(uint64_t gmd, uint64_t me);
        coop_gamedata_calc(c->x[0], player_actor_cached);
        return 0;
    }
    if (addr == MOD_MAIN_BASE + 0xc6a9f0) { int coop_gamedata_event_bool(Cpu *c, uint64_t addr); return coop_gamedata_event_bool(c, addr); }
    // Ultrahand glue (coop_glue.c): doScotch main+0x1d66e34 (a bond made: captured), a bond's break main+0x1c0bb54
    // Autobuild research (coop_autobuild.c, TOTK_COOP_TEST_ABLOG): the autobuild device class's constructor
    // main+0x6898dc, createScotch main+0x1c0b94c, the glue step main+0x1c0ba8c and its end main+0x1d61a6c, and the
    // component call that gives a device its contraption's group, main+0x1d93978.
    if (addr == MOD_MAIN_BASE + 0x6898dc || addr == MOD_MAIN_BASE + 0x1c0b94c || addr == MOD_MAIN_BASE + 0x1d61a6c || addr == MOD_MAIN_BASE + 0x1c0ba8c ||
        addr == MOD_MAIN_BASE + 0x1d93978) { int coop_autobuild_hook(Cpu *c, uint64_t addr); return coop_autobuild_hook(c, addr); }
    // rotating ground (coop_world.c): the Rotate logic and AI nodes' updates and enters, their turn helper, the turn
    // set, and the blackboard byte read the logic node takes its switch from
    if (addr == MOD_MAIN_BASE + 0x1cf0260 || addr == MOD_MAIN_BASE + 0x1cf0160 || addr == MOD_MAIN_BASE + 0x2329170 || addr == MOD_MAIN_BASE + 0x2329078 ||
        addr == MOD_MAIN_BASE + 0x298a20c || addr == MOD_MAIN_BASE + 0x2988330 || addr == MOD_MAIN_BASE + 0x1b13c9c ||
        addr == MOD_MAIN_BASE + 0x2329edc || addr == MOD_MAIN_BASE + 0x1cf0668) {   // (and the WaveLoop AI and logic nodes' updates)
        int coop_ground_hook(Cpu *c, uint64_t off);
        return coop_ground_hook(c, addr - MOD_MAIN_BASE);
    }
    if (addr == MOD_MAIN_BASE + 0x45a460) {
        // A held item's component placing it (x0 the component, x1 points to its holder). Before it reads the holder's
        // in-hand byte (EquipmentUser +0x4620) it follows eq+0x1620, an object every EquipmentUser shares, and with that
        // object's +0x2cc set asks game data (key 0x90b81999, by slot) for this game's player's own item in that slot;
        // with none it never reads the byte, and a PlayerPuppet stand-in's sword stayed on its back in its owner's
        // swings while this game's Link had no weapon (play test, 2026-11-07: equipped, the stand-in held it). For a
        // stand-in's item the call runs with the stand-in's eq+0x1620 on a copy of that object with +0x2f4 bit 0 set
        // (its chain ends there) and +0x2cc clear (no game data asked), so it goes to the byte. A copy, not 0: another
        // thread read the field during the call and crashed on 0 (main+0xc9ad84, 2026-11-07). TOTK_COOP_STANDIN_HELDFIX=0:
        // not.
        static int fix = -1;
        if (fix < 0) { const char *e = cfg_get("TOTK_COOP_STANDIN_HELDFIX"); fix = !(e && *e == '0'); }
        static __thread int inside_held;
        if (fix && !inside_held && c->x[1]) {
            uint64_t holder = coop_rd_ptr(c->x[1]);
            char hn[16] = "";
            if (holder && coop_char_is_standin(coop_actor_name(holder, hn, sizeof hn))) {
                uint64_t eq = coop_rd_ptr(coop_rd_ptr(holder + 0x228) + 0x230);
                // (one copy a stand-in, put in by the first of its items' calls and taken out by the last: with one a
                // thread, two of its items placed at once could save and put back each other's copy for good)
                static struct { uint64_t eq, saved; int n; _Alignas(16) uint8_t copy[0x800]; } held_c[16];
                static PlatMutex held_lk = PLAT_MUTEX_INIT;
                int at = -1;
                plat_mutex_lock(&held_lk);
                for (int i = 0; i < 16 && at < 0; i++) if (held_c[i].n && held_c[i].eq == eq) at = i;
                if (at >= 0) held_c[at].n++;
                else {
                    for (int i = 0; i < 16 && at < 0; i++) if (!held_c[i].n) at = i;
                    uint64_t saved = eq ? coop_rd_ptr(eq + 0x1620) : 0;
                    if (at >= 0 && saved && coop_rd(saved, held_c[at].copy, sizeof held_c[at].copy)) {
                        held_c[at].copy[0x2f4] |= 1, held_c[at].copy[0x2cc] = 0;
                        held_c[at].eq = eq, held_c[at].saved = saved, held_c[at].n = 1;
                        ST64(eq + 0x1620, (uint64_t)(uintptr_t)held_c[at].copy);
                    } else at = -1;
                }
                plat_mutex_unlock(&held_lk);
                if (at >= 0) {
                    inside_held = 1;
                    c->pc = addr;
                    rt_dispatch(c);
                    inside_held = 0;
                    plat_mutex_lock(&held_lk);
                    if (!--held_c[at].n) ST64(eq + 0x1620, held_c[at].saved);
                    plat_mutex_unlock(&held_lk);
                    return 1;
                }
            }
        }
        return 0;
    }
    // the SwordBlur component's update (coop_world.c): a stand-in's runs with its owner's WeaponBlur event
    if (addr == MOD_MAIN_BASE + 0x275954) { int coop_blur_hook(Cpu *c, uint64_t addr); return coop_blur_hook(c, addr); }
    if (addr == MOD_MAIN_BASE + 0x300a30) { void coop_hit_update(Cpu *c); coop_hit_update(c); return 0; }        // coop_world.c
    if (addr == MOD_MAIN_BASE + 0x50ad74) return 0;   // (an action request: the enemy sync saw it first, above)
    if (addr == MOD_MAIN_BASE + 0x96c1ac) { void coop_markers_screen(uint64_t); coop_markers_screen(c->x[0]); return 0; }   // coop_markers.c: the AppMap screen's set-up
    // main+0x1d1fc70 (x0 an actor link): the 1.4.3 copy of the function TotK Online makes return 1 for PlayerPuppet
    // (1.2.1 main+0x1736dec; the same code, matched by hand 2026-11-07; read for behaviour only). It is bow code, not
    // a target check: its one caller is main+0x1d1f9e8, in the function that loads "IsAdditionalArrowBow", and it
    // looks the actor's name up in a table ([main+0x39601e8], main+0xd62b58). So a sword fight never calls it;
    // enemies find the stand-in through its perception emitter (tools/coop/make_puppet_pack.py EMITTER).
    if (addr == MOD_MAIN_BASE + 0x1d1fc70) {
        uint64_t ref = rd_ptr(c->x[0] + 8), a = ref ? rd_ptr(ref + 0x40) : 0;
        uint64_t q = c->x[1] ? rd_ptr(c->x[1] + 0x18) : 0, b = q ? rd_ptr(q + 0x18) : 0;
        char n1[16] = "", n2[16] = "";
        if (a) actor_name(a, n1, sizeof n1);
        if (b) actor_name(b, n2, sizeof n2);
        if (!coop_char_is_standin(n1) && !coop_char_is_standin(n2)) return 0;
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 5)
            rt_log("coop: stand-in: the game asks whether it is a player (from main+%#llx; %s): yes", (unsigned long long)(c->x[30] - MOD_MAIN_BASE),
                   coop_char_is_standin(n1) ? "the link" : "the query");
        c->x[0] = 1;
        return 1;
    }
    // ActorCreateInfo::getActor (main+0x50d6bc) from the create queue (returning to main+0x898420): an actor the game
    // hands over; run here, then its result goes to the spawn sync (coop_world.c coop_actor_created)
    // (the create queues that hand actors over this way in 1.4.3, each "status 3, getActor(handle, 0, 0), handle
    // cleared" as 1.2.1's main+0xcd7d40: main+0x50d364 (the async create manager's, most of them), 0x61a8b4,
    // 0x6609b4, 0x89841c; TOTK_COOP_TEST_GETACTOR counted the sites, 2026-11-07)
    uint64_t qlr = c->x[30] - MOD_MAIN_BASE;
    if (addr == MOD_MAIN_BASE + 0x50d6bc && (qlr == 0x50d368 || qlr == 0x61a8b8 || qlr == 0x6609b8 || qlr == 0x898420)) {
        static __thread int inside;
        if (inside) return 0;
        inside = 1;
        c->pc = addr;
        rt_dispatch(c);
        inside = 0;
        void coop_actor_created(uint64_t a);
        coop_actor_created(c->x[0]);
        return 1;
    }
    if (addr == MOD_MAIN_BASE + 0x599670) {   // the create request: the entity sync runs it inside its hook (its inner entry first)
        if (tl_act_actor && en_act_refuse(c, 0x599670)) return 1;   // (under a copy's action: no actor made, coop_enemy_act.c)
        // (the loot note on the outer entry only: the entity hook runs the request again through rt_dispatch, whose
        // entry comes back here, and each drop item was noted twice; code review, 2026-11-17)
        static __thread int depth;
        if (!depth) { void coop_enemy_loot_create(Cpu *c); coop_enemy_loot_create(c); }   // coop_enemy_loot.c: an item of a dying enemy's drop
        if (!depth) { void coop_enemy_roll_create(Cpu *c); coop_enemy_roll_create(c); }   // coop_enemy_fx.c: an item this game's auto placement makes
        if (!depth) { void coop_sky_create(Cpu *c); coop_sky_create(c); }   // coop_enemy_fx.c: a block this game's sky drops make
        if (!depth) { void coop_star_create(Cpu *c); coop_star_create(c); }   // coop_enemy_fx.c: a shooting star this game's world makes
        int coop_ent_hook(Cpu *c, uint64_t addr);
        depth++;
        int ran = coop_ent_hook(c, addr);
        depth--;
        if (ran) return 1;
        return create_trace(c);
    }
    // HUD control guide (bottom-right prompts such as "Dive R"): main+0x2192c50 (type) shows one, main+0x4cb540 (type)
    // hides one, on the one CtrlGuide screen. Every Player's calc calls them; a co-op Link's must not change this
    // PC's HUD, so they do nothing inside one (2026-11-04).
    // An actor's other per-frame update phases besides ACTOR_CALC (its vtable holds main+0x41bb20, main+0x245030,
    // main+0x194fd7c; the actor job also runs main+0x2f9910): a co-op Link's run as its calc (TOTK_COOP_PROF=7 found
    // them: its ragdoll and tips ran there, outside the calc flag) (2026-11-04).
    if (addr == MOD_MAIN_BASE + 0x245030 || addr == MOD_MAIN_BASE + 0x2f9910 || addr == MOD_MAIN_BASE + 0x194fd7c) {
        if (addr == MOD_MAIN_BASE + 0x2f9910 && c->x[0] > 0x10000) {   // coop_enemy_act.c: a copy's components (its foot steps) see its owner's move state
            void en_act_cct_phase_seen(void), en_act_cct_phase(uint64_t actor);
            uint64_t a20 = coop_rd_ptr(c->x[0] + 0x20);   // (the job's actor: f_70002f9910 loads it from x0 + 0x20)
            en_act_cct_phase_seen(), en_act_cct_phase(c->x[0]);
            if (a20 > 0x10000 && a20 != c->x[0]) en_act_cct_phase(a20);
            void en_act_job_phase(uint64_t actor);   // (its landing and its speed, as its foot component reads them)
            en_act_job_phase(c->x[0]);
            if (a20 > 0x10000 && a20 != c->x[0]) en_act_job_phase(a20);
        }
        { int en_cond_phase(Cpu *c, uint64_t addr); if (en_cond_phase(c, addr)) return 1; }   // coop_enemy_copy.c: a copy's Condition slots take its owner's touch bits around the phase
        { int en_pose_phase(Cpu *c, uint64_t addr); if (en_pose_phase(c, addr)) return 1; }   // coop_enemy_pose.c: a copy shown in its owner's ragdoll pose
        return coop_players_phase(c, addr);
    }
    // Puppet mode: main+0x283c750 (x0 the input pose, x1 the SkeletonObj) builds a body's local matrices. This
    // Link's input goes out; a co-op Link's is replaced by its player's before it runs (2026-11-05).
    if (addr == MOD_MAIN_BASE + 0x283c750) {
        // This Link's pose is packed here (before writer returns 0 for it). For a co-op Link's skeleton the call runs
        // as usual first, then once more with its player's pose put into the input: written before the first run
        // it did not show (2026-11-05).
        static __thread int in4;
        if (in4) return 0;
        int coop_puppet_is_co_skeleton(uint64_t skel);   // coop_world.c
        if (!coop_puppet_is_co_skeleton(c->x[1])) { coop_puppet_before_writer(c->x[0], c->x[1]); return 0; }
        static __thread Cpu saved;
        saved = *c;
        in4 = 1;
        c->pc = addr;
        rt_dispatch(c);
        static __thread Cpu after;
        after = *c;
        *c = saved;
        if (coop_puppet_before_writer(c->x[0], c->x[1])) {
            c->pc = addr;
            rt_dispatch(c);
            static _Atomic int said_p;
            if (atomic_fetch_add(&said_p, 1) == 0) rt_log("coop: puppet mode: a player's pose went onto their co-op Link (second run)");
        } else *c = after;
        in4 = 0;
        return 1;
    }
    if (addr == MOD_MAIN_BASE + 0x2192c50 || addr == MOD_MAIN_BASE + 0x4cb540) return coop_in_remote_calc();
    // The ability screen effects ([main+0x3a5e878], the manager at its +0x3a8 ability): main+0x2056f3c starts one,
    // main+0x205719c ends it ("UltraHand_End", "ReverseRecorder_End"...), main+0x2057384 focus on/off. A co-op Link's
    // Ultrahand tinted this game's world red (tools/coop/tour2.txt) (2026-11-04).
    if ((addr == MOD_MAIN_BASE + 0x2056f3c || addr == MOD_MAIN_BASE + 0x205719c || addr == MOD_MAIN_BASE + 0x2057384) &&
        coop_in_remote_calc()) {
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 6) rt_log("coop: a co-op Link's ability screen effect main+%#llx skipped", (unsigned long long)(addr - MOD_MAIN_BASE));
        return 1;
    }
    // main+0x4400b0 (life component): its per-frame update applies damage to the life at [comp+0x1830] +8. A co-op
    // Link's life is its own game's: here it takes no damage, so it cannot die here and bring this game's Game Over
    // (its fall killed it here too) (2026-11-04). The life is lifted for the call and put back (healing kept).
    if (addr == MOD_MAIN_BASE + 0x4400b0 && coop_is_coop_life(c->x[0])) {
        // A co-op Link's life update does not run at all: any change it made to the life showed on this game's hearts
        // as a fill (the tester's capture and session, 2026-11-06); its life is its owner's, set from the owner's
        // reports.
        uint64_t p = rd_ptr(c->x[0] + 0x1830);
        uint32_t before = 0;
        return p && rd(p + 8, &before, 4);
    }
    // main+0x207ea50 (instant tips manager, tip id) queues an instant tip ("To shield surf...") and records the action
    // (main+0x207eba0). A co-op Link's actions call it from its calc; its own game shows the tip (2026-11-04).
    if (addr == MOD_MAIN_BASE + 0x207ea50 && coop_in_remote_calc()) {
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 8) rt_log("coop: a co-op Link's instant tip %llu not queued", (unsigned long long)(uint32_t)c->x[1]);
        return 1;
    }
    // main+0x923d20 (game data, 1, &key, value) sets a game-data enum. A Player's calc records its actions in this
    // game's data with it (main+0x207eba0: the last action, e.g. a shield surf), and the instant tips show from those
    // ("To shield surf..."). A co-op Link's actions are its own player's, so nothing is written inside one (2026-11-04).
    if (addr == MOD_MAIN_BASE + 0x923d20) {   // TOTK_COOP_TRACE=gdata: every write, with its time, key, value, caller
        static int tr = -1;
        if (tr < 0) { const char *e = cfg_get("TOTK_COOP_TRACE"); tr = e && strstr(e, "gdata"); }
        if (tr) {
            uint32_t key = 0;
            rd(c->x[2], &key, 4);
            char from[96];
            rt_log("coop: gdata %.2f s: enum %08x = %llu from %s%s", frame_step_world_us() / 1e6, key,
                   (unsigned long long)(uint32_t)c->x[3], ldr_describe(c->x[30], from, sizeof from),
                   coop_in_remote_calc() ? " (in a co-op Link's calc)" : "");
        }
    }
    // All the game-data setters a co-op Link's update calls (the action tour, TOTK_COOP_PROF=3 with the game-data
    // manager [[main+0x395dff0]] as x0; the ones that return nothing and take a value, 2026-11-04): main+0x170210,
    // 0x16fdcc (from the player's state code main+0x281d40 / 0x282a0c), 0x170490, 0x282280 (main+0x281d28),
    // 0x2aabf84 (main+0x21919b0), 0x923d20. The getters it calls (main+0x1b02f8, 0x19f9d4, 0x735698, 0x980288,
    // 0x9eee70, 0x16fac0, 0x6e76d0, 0x2aab9b4, 0x282ed8, and the key lookups 0x4561c, 0x478c0, 0x3cffe8) still run.
    // The abilities tour (tools/coop/tour2.txt) added main+0x16ee70 (mgr, value, key hash) and 0x31d824 (value, mgr,
    // key hash).
    if ((addr == MOD_MAIN_BASE + 0x923d20 || addr == MOD_MAIN_BASE + 0x170210 || addr == MOD_MAIN_BASE + 0x16fdcc ||
         addr == MOD_MAIN_BASE + 0x170490 || addr == MOD_MAIN_BASE + 0x282280 || addr == MOD_MAIN_BASE + 0x2aabf84 ||
         addr == MOD_MAIN_BASE + 0x16ee70 || addr == MOD_MAIN_BASE + 0x31d824) &&
        coop_in_remote_calc()) {
        static _Atomic int skipped;
        char from[96];
        if (atomic_fetch_add(&skipped, 1) < 12)
            rt_log("coop: a co-op Link's game-data write main+%#llx skipped (from %s)", (unsigned long long)(addr - MOD_MAIN_BASE),
                   ldr_describe(c->x[30], from, sizeof from));
        return 1;
    }
    if (addr == MOD_MAIN_BASE + 0xc4961c || addr == MOD_MAIN_BASE + 0xaf100c) {
        // (under a copy's action, refused at the entry, before the create writes the slot's bookkeeping: coop_enemy_act.c)
        if (tl_act_actor && en_act_refuse(c, addr - MOD_MAIN_BASE)) return 1;
        return coop_players_gear(c, addr);
    }
    if (addr == MOD_MAIN_BASE + ACTOR_CALC) {
        coop_actor_seen(c->x[0]);   // every live actor passes here each frame (coop_world.c)
        { void coop_players_hold_calc(Cpu *c, uint64_t actor); coop_players_hold_calc(c, c->x[0]); }   // (test: TOTK_COOP_TEST_HOLD's lift, coop_players.c)
    if (prof4 && !enemy_calc && c->x[0]) {   // an enemy's calc, bracketed for the profiler
        char en[16];
        actor_name(c->x[0], en, sizeof en);
        static _Atomic int shown;
        if (!strncmp(en, "Enemy_", 6) && atomic_fetch_add(&shown, 1) < 6) rt_log("coop: prof4: bracketing the calc of '%s' (profiler %d)", en, g_fnprof);
        if (!strncmp(en, "Enemy_", 6)) {
            enemy_calc = c->x[0];
            c->pc = addr;
            rt_dispatch(c);
            enemy_calc = 0;
            return 1;
        }
    }
        // Track which Player's calc this thread runs, for the create trace.
        char nm[16];
        uint64_t a = c->x[0];
        // (getenv once: it ran for every actor's update every frame, on every thread, code review 2026-11-06)
        static int trace_on = -1;
        if (trace_on < 0) trace_on = cfg_get("TOTK_COOP_TRACE") != NULL;
        if (trace_on && !calc_actor && a && !strcmp(actor_name(a, nm, sizeof nm), "Player")) {
            calc_actor = a;
            int r = calc_wrap(c, addr);
            if (!r) { c->pc = addr; static __thread int deep; if (!deep) { deep = 1; rt_dispatch(c); deep = 0; r = 1; } }
            calc_actor = 0;
            return r;
        }
        return calc_wrap(c, addr);
    }
    if (addr == MOD_MAIN_BASE + 0x257310) { void en_take_warp_hook(Cpu *c); en_take_warp_hook(c); }   // (a new owner's first frames: its tracked bodies warped, coop_enemy_copy.c "A take-over throws no one")
    if (addr == MOD_MAIN_BASE + 0x257310) { int en_pose_weapon_hook(Cpu *c, uint64_t addr); if (en_pose_weapon_hook(c, addr)) return 1; }   // (test: a streamed copy's held weapon, coop_enemy_pose.c)
    if (addr == MOD_MAIN_BASE + 0x257310 && coop_puppet_place(c, addr)) return 1;   // coop_players.c: puppet mode
    if (addr == MOD_MAIN_BASE + INPUT_COPY) {
        uint64_t dst = c->x[0];
        for (int i = 0; i < 16; i++) {
            uint64_t have = atomic_load_explicit(&copy_dst[i], memory_order_relaxed);
            if (have == dst) return 0;
            if (!have && atomic_compare_exchange_strong(&copy_dst[i], &have, dst)) {
                rt_log("coop: input copy into %llx (controller %llx, from main+%llx)", (unsigned long long)dst,
                       (unsigned long long)c->x[1], (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
                return 0;
            }
        }
        return 0;
    }
    return 0;
}

void coop_tick(struct Cpu *c) {
    static int trace_on = -1;   // (getenv once)
    if (trace_on < 0) trace_on = cfg_get("TOTK_COOP_TRACE") != NULL;
    if (trace_on) log_callers(c);
    player_actor_cached = player_actor();
    coop_trace_tick(player_actor_cached);   // coop_trace.c: TOTK_COOP_TRACE_AT
    if (prof4) resident_named("Player", &prof4_ref);
    // Once: main's .data/.bss words holding the input object the copy fills (copy_dst[0]) or its owner (dst - 0x198),
    // so the generated C can be searched for the code that loads them.
    static int globals_done;
    uint64_t dst0 = atomic_load(&copy_dst[0]);
    if (dst0 && !globals_done) {
        globals_done = 1;
        static uint64_t page[0x1000 / 8];
        int found = 0;
        for (uint64_t a = MOD_MAIN_BASE + 0x3569000; a < MOD_MAIN_BASE + 0x3adf000 && found < 16; a += 0x1000) {
            if (!rd(a, page, sizeof page)) continue;
            for (int i = 0; i < 0x1000 / 8; i++)
                if (page[i] == dst0 || page[i] == dst0 - 0x198) {
                    rt_log("coop: main+%llx holds the input %s", (unsigned long long)(a + i * 8 - MOD_MAIN_BASE),
                           page[i] == dst0 ? "object" : "owner (object - 0x198)");
                    found++;
                }
        }
        rt_log("coop: input object %llx: %d global slots", (unsigned long long)dst0, found);
    }
    // TOTK_COOP_WATCH=1: once in the world, watch the input object (copy_dst[0], 0x200 bytes) for 90 polls, then the
    // index-0 controller (0x200 bytes) for 90 polls, and log which game functions touched each.
    static int watch_phase, watch_left;
    if (!watch_phase) { const char *e = cfg_get("TOTK_COOP_WATCH"); watch_phase = e && *e >= '1' && *e <= '5' ? 1 : -1; }
    if (watch_phase > 0 && frame_step_world_us() > 3000000) {
        if (watch_left && !--watch_left) { coop_watch_disarm(); watch_phase++; }
        if (!watch_left && watch_phase <= 2) {
            uint64_t mgr = rd_ptr(rd_ptr(MOD_MAIN_BASE + INPUT_MGR_SLOT));
            // TOTK_COOP_WATCH=1: the input object, then controller 0; =2: controller 1, then controller 0 (vtables logged)
            const char *mode = cfg_get("TOTK_COOP_WATCH");
            int first = mode && *mode == '2';
            uint64_t target = watch_phase == 1 ? (first ? (mgr ? rd_ptr(mgr + 0xf0) : 0) : atomic_load(&copy_dst[0]))
                                               : mgr ? rd_ptr(mgr + 0xa0) : 0;
            if (mode && *mode == '5') {   // =5: Link#1's actor +0x200 (position +0x2b4), then +0x400, camera faults only
                uint64_t one = resident_named("Player", NULL);
                target = one + (watch_phase == 1 ? 0x200 : 0x400);
            } else
            if (mode && (*mode == '3' || *mode == '4')) {   // =3: Link#1's resident reference object, then Link#1's
                                                              // actor head; =4: the same, faults inside PlayerCamera only
                uint64_t ref1 = 0, one = resident_named("Player", &ref1);
                target = watch_phase == 1 ? ref1 : one;
            }
            rt_log("coop: watch phase %d: %s, vtable main+%llx", watch_phase,
                   watch_phase == 1 ? (first ? "controller 1" : "input object") : "controller 0",
                   (unsigned long long)(rd_ptr(target) - MOD_MAIN_BASE));
            if (target && coop_watch_arm(target, 0x200)) watch_left = 90;
            else watch_phase++;
        }
    }
    static int prof_phase;
    if (!prof_phase) {
        const char *e = cfg_get("TOTK_COOP_PROF");
        prof_phase = 1;
        if (e && *e == '3') prof3 = 1, g_fnprof = 1;
    if (e && *e == '4') prof3 = prof4 = 1;   // the profiler from the world on (loading is too slow under it)
        if (e && *e == '7') prof7 = prof3 = 1, g_fnprof = 1;
        if (e && *e == '8') prof8 = 1;
        if (e && *e == '9') prof9 = 1;
        if (e && *e == '6') {
            const char *a = cfg_get("TOTK_COOP_PROF_AFTER");
            prof6 = 1, g_fnprof = 1;
            if (a) prof6_after = atof(a);
        }
        rt_log("coop: TOTK_COOP_PROF=%s", e ? e : "(unset)");
    }
    static int player_trace = -1;   // TOTK_COOP_TRACE=player: the callers of the named lookup for "Player", every 10 s
    if (player_trace < 0) { const char *e = cfg_get("TOTK_COOP_TRACE"); player_trace = e && strstr(e, "player"); }
    if (player_trace) {
        static int t2;
        if (++t2 % 300 == 0) {
            char d[160];
            int n = 0;
            for (int i = 0; i < 8192; i++) {
                uint64_t fn = atomic_load(&p3[i].fn);
                if (!fn) continue;
                rt_log("coop: \"Player\" looked up %u x from %s", atomic_load(&p3[i].hits), ldr_describe(fn, d, sizeof d));
                atomic_store(&p3[i].hits, 0), atomic_store(&p3[i].fn, 0), n++;
            }
            rt_log("coop: \"Player\" lookups: %d callers in 10 s", n);
        }
    }
    if (prof6) g_fnprof = 1;
    if (prof9 && frame_step_world_us() > 0) g_fnprof = 1;
    if (prof8 && frame_step_world_us() > 0) {   // from the world on (loading is too slow under the profiler)
        static int t8;
        g_fnprof = 1;
        if (++t8 % 300 == 0) p8_report();
    }
    if (prof7) p7_refresh();   // resolution.c switches it off once the render size is set
    if (prof3) {   // reported every 10 s (coop_tick runs at 30 Hz)
        static int t;
        if (!prof4 || frame_step_world_us() > 0) g_fnprof = 1;   // resolution.c switches it off once the render size is set
        if (++t % 300 == 0) p3_report();
    }
    if (!atomic_load(&neutral_ok) && atomic_load(&copy_dst[0]) && frame_step_world_us() > 3000000 &&
        rd(atomic_load(&copy_dst[0]), neutral, sizeof neutral)) {
        atomic_store(&neutral_ok, 1);
        rt_log("coop: idle input snapshot taken");
    }
    // TOTK_COOP_CTRLDUMP=1: every 20 polls in the world, the 32-bit words of controllers 0 and 1 that are nonzero
    // floats in (-2, 2) other than 1.0, to find the sticks and which Npad feeds controller 1.
    static int ctrldump = -1, cd_ticks;
    if (ctrldump < 0) { const char *e = cfg_get("TOTK_COOP_CTRLDUMP"); ctrldump = e ? atoi(e) : 0; }
    // =2: every 4 polls, each 32-bit word of controller 0 that differs from its value at 3 s into the world.
    static uint32_t base[0x200 / 4];
    static int base_ok;
    if (ctrldump == 2 && frame_step_world_us() > 3000000) {
        uint64_t mgr = rd_ptr(rd_ptr(MOD_MAIN_BASE + INPUT_MGR_SLOT)), ctl = mgr ? rd_ptr(mgr + 0xa0) : 0;
        uint32_t w[0x200 / 4];
        if (ctl && rd(ctl, w, sizeof w)) {
            if (!base_ok) { memcpy(base, w, sizeof w); base_ok = 1; }
            else if (++cd_ticks % 4 == 0) {
                char line[1024];
                int n = snprintf(line, sizeof line, "coop: t=%.2f ctrl0 diff", frame_step_world_us() / 1e6), any = 0;
                for (int i = 2; i < 0x200 / 4 && n < (int)sizeof line - 40; i++)
                    if (w[i] != base[i]) { n += snprintf(line + n, sizeof line - n, " +%#x=%08x", i * 4, w[i]); any = 1; }
                if (any) rt_log("%s", line);
            }
        }
    }
    if (ctrldump == 1 && frame_step_world_us() > 0 && ++cd_ticks % 20 == 0) {
        uint64_t mgr = rd_ptr(rd_ptr(MOD_MAIN_BASE + INPUT_MGR_SLOT));
        for (int k = 0; mgr && k < 2; k++) {
            uint64_t ctl = rd_ptr(mgr + (k ? 0xf0 : 0xa0));
            uint32_t w[0x200 / 4];
            if (!ctl || !rd(ctl, w, sizeof w)) continue;
            char line[1024];
            int n = snprintf(line, sizeof line, "coop: t=%.1f ctrl%d", frame_step_world_us() / 1e6, k);
            for (int i = 2; i < 0x200 / 4 && n < (int)sizeof line - 40; i++) {
                float f;
                memcpy(&f, &w[i], 4);
                if (w[i] && f > -2 && f < 2 && f != 1.0f && (f > 0.05f || f < -0.05f))
                    n += snprintf(line + n, sizeof line - n, " +%#x=%.2f", i * 4, f);
            }
            rt_log("%s", line);
        }
    }
    // TOTK_COOP_CTRLDUMP=3: once, 3 s into the world, every 32-bit word where controllers 0 and 1 differ (0x400 bytes).
    if (ctrldump == 3 && frame_step_world_us() > 3000000) {
        ctrldump = 0;
        uint64_t mgr = rd_ptr(rd_ptr(MOD_MAIN_BASE + INPUT_MGR_SLOT));
        uint32_t a0[0x400 / 4], a1[0x400 / 4];
        if (mgr && rd(rd_ptr(mgr + 0xa0), a0, sizeof a0) && rd(rd_ptr(mgr + 0xf0), a1, sizeof a1)) {
            char line[2048];
            int n = snprintf(line, sizeof line, "coop: ctrl0 vs ctrl1:");
            for (int i = 0; i < 0x400 / 4 && n < (int)sizeof line - 40; i++)
                if (a0[i] != a1[i]) n += snprintf(line + n, sizeof line - n, " +%#x %08x/%08x", i * 4, a0[i], a1[i]);
            rt_log("%s", line);
        }
    }
    coop_ctr_tick();   // the contraption channel (coop_ctr.c): before the players, so their pass sees this poll's messages
    { void coop_sess_net(void); coop_sess_net(); }   // session state (coop_sess.c)
    { void coop_enemy_net(void); coop_enemy_net(); }   // the enemy sync's net half (coop_enemy.c)
    { void coop_ent_net(void); coop_ent_net(); }   // the entity sync's net half: heartbeat flags, the pause queue (coop_ent_own.c)
    void coop_loadwatch_tick(void);   // coop_loadwatch.c
    coop_loadwatch_tick();
    coop_players_tick(c);
    foe_log();
    for (int k = 0; k < 2; k++) {
        // Test: TOTK_COOP_TEST_SPAWN=<actor>@<s> spawns that actor in slot 1 that many seconds into the world.
        static int test_spawned;
        const char *ts = cfg_get("TOTK_COOP_TEST_SPAWN");
        const char *at = ts ? strchr(ts, '@') : NULL;
        // name@t spawns one actor at t world seconds; name1+name2+...@t one after the other, 4 s apart (a test of
        // several actors in one run: the character sets, tools/coop/charmod.py).
        static int test_next;
        int ahead_ready = 1;
        {   // (=enemy,...: the spawn waits for its enemy's moment, the next spawn 4 s after it; only once the spawn's own
            // time has come, as =enemyat fixes its places at the first moment it is asked: asked from the start, it fixed
            // them at the Molduga's first eat 30 s before the balls were made, 30 m from where it then was, build/survey-force12)
            const char *sa = cfg_get("TOTK_COOP_TEST_SPAWN_AT");
            if (k == 1 && at && frame_step_world_us() / 1e6 < atof(at + 1)) ahead_ready = 0;
            else if (k == 1 && sa && !strncmp(sa, "enemyat,", 8)) {
                char px[48] = "", cm[24] = "";
                float sd = 3, tmp[3];
                sscanf(sa + 8, "%47[^,],%f,%23s", px, &sd, cm);
                int coop_enemy_spawn_at(const char *prefix, float side, const char *cmd, int peek, float at[3]);
                ahead_ready = coop_enemy_spawn_at(px, sd, cm, 1, tmp);
            } else if (k == 1 && sa && !strncmp(sa, "enemy,", 6)) {
                char px[48] = "", cm[24] = "";
                float d = 5, tmp[3];
                sscanf(sa + 6, "%47[^,],%f,%23s", px, &d, cm);
                int coop_enemy_spawn_ahead(const char *prefix, float d, const char *cmd, float at[3]);
                ahead_ready = coop_enemy_spawn_ahead(px, d, cm, tmp);
            }
        }
        static double test_after;
        const char *tg = cfg_get("TOTK_COOP_TEST_SPAWN_GAP");
        if (k == 1 && at && test_spawned && atomic_load(&test_respawn_ask) > atomic_load(&test_respawned)) {
            // (the move tour's enemy died: the last name made again, coop_test_spawn_again)
            int n = atomic_fetch_add(&test_respawned, 1) + 1;
            rt_log("coop: test spawn again (%d) for the move tour: %s", n, names[1]);
            last_status[1] = -1;
            spawn(c, 1);
        }
        if (k == 1 && at && !test_spawned && ahead_ready && frame_step_world_us() / 1e6 >= atof(at + 1) + (tg ? 0.0 : 4.0 * test_next) && frame_step_world_us() / 1e6 >= test_after) {
            {   // (TOTK_COOP_TEST_SPAWN_GAP=<s>: the time between one test spawn and the next, 4 s unless set; the first
                // of a fixed set waits for its moment, the rest follow at this gap)
                const char *gp = cfg_get("TOTK_COOP_TEST_SPAWN_GAP");
                double gap = gp ? atof(gp) : 4.0;
                test_after = frame_step_world_us() / 1e6 + (gap > 0.05 ? gap : 0.05);
            }
            static char nm[64];
            const char *p = ts;
            for (int i = 0; i < test_next && p && p < at; i++) p = strchr(p, '+'), p = p && p < at ? p + 1 : NULL;
            if (!p || p >= at) test_spawned = 1;
            else {
                const char *e = strchr(p, '+');
                if (!e || e > at) e = at;
                snprintf(nm, sizeof nm, "%.*s", (int)(e - p), p);
                names[1] = nm, test_next++;
                last_status[1] = -1;
                rt_log("coop: test spawn %d: %s", test_next, nm);
                spawn(c, 1);
                if (e == at) test_spawned = 1;
            }
        }
        {   // TOTK_COOP_SPAWN_FILE=<path>: an actor made beside this Link while the game runs, asked for from outside
            // it (tools/coop/spawn.ps1). The file holds one line, "<number> <actor name>"; four times a second it is
            // read, and a number greater than the last one seen makes that actor, once the slot's last one is done.
            static const char *path;
            static int read;
            static unsigned seen, tick;
            static char nm[64];
            if (!read) path = cfg_get("TOTK_COOP_SPAWN_FILE"), read = 1;
            if (k == 1 && path && *path && !(++tick % 15) && !rd_ptr((uint64_t)(uintptr_t)handles[1])) {
                FILE *f = fopen(path, "r");
                unsigned seq = 0;
                char want[64] = "";
                if (f) {
                    if (fscanf(f, "%u %63s", &seq, want) == 2 && seq > seen && want[0]) {
                        seen = seq;
                        snprintf(nm, sizeof nm, "%s", want);
                        names[1] = nm, last_status[1] = -1;
                        rt_log("coop: spawn file: request %u: %s", seq, nm);
                        spawn(c, 1);
                    }
                    fclose(f);
                }
            }
        }
        if (!rd_ptr((uint64_t)(uintptr_t)handles[k])) continue;
        int st = handle_status(k);
        if (st != last_status[k]) rt_log("coop: %s handle status %d", names[k], st);
        last_status[k] = st;
        if (st == 4) {   // the game would not make it: the request's record freed, so the next spawn can ask again
            coop_handle_release(c, handles[k]);
            memset(handles[k], 0, sizeof handles[k]);
            continue;
        }
        if (st == 3) {
            memset(links[k], 0, sizeof links[k]);
            uint64_t got = guest_call(c, MOD_MAIN_BASE + CLAIM_ACTOR, (uint64_t)(uintptr_t)handles[k],
                                      (uint64_t)(uintptr_t)links[k], 1, 0);
            uint64_t l[2], name = 0;
            memcpy(l, links[k], sizeof l);
            char text[32] = "";
            if (l[0] && (name = rd_ptr(l[0] + ACTOR_NAME))) rd(name, text, sizeof text - 1);
            rt_log("coop: %s claimed: %s; link %016llx %016llx (name at link[0] '%s')", names[k],
                   got & 1 ? "ok" : "failed", (unsigned long long)l[0], (unsigned long long)l[1], text);
            if (k == 1 && (got & 1) && l[1]) foe = rd_ptr(l[1] + 0x40);
            // A Zonai device a test spawn made (the behaviour tour's "<enemy>+SpObj_X~dx,dz", a Captain Construct's
            // device to pick up) is given an identity as one this player put out, so the object mirror sends it to the
            // other games. Made by this code, its create was ours (coop_game.c request_create sets coop_ent_creating), so
            // the entity sync minted none and it was in this game only: the night's Captain Construct beam and cannon
            // setups had the device, its shots and its branch in game A only, while B's copy played the pick-up.
            uint64_t made = (got & 1) && l[1] ? rd_ptr(l[1] + 0x40) : 0;   // (the actor, as coop_game.c coop_claim reads it)
            char mn[48] = "";
            if (made) actor_name(made, mn, sizeof mn);
            if (made && !strncmp(mn, "SpObj_", 6) && !strstr(mn, "Capsule")) {
                void coop_ent_test_mint(uint64_t actor);   // coop_ent_id.c
                coop_ent_test_mint(made);
                rt_log("coop: %s: a device the test spawn made, given an identity here for the other games", names[k]);
            }
        }
    }
}
