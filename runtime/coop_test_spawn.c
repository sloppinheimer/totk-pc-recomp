// Co-op test spawn: TOTK_COOP_TEST_SPAWN and TOTK_COOP_SPAWN_FILE ask the game's actor manager for an actor 2 m in
// front of Link (docs/coop/facts/engine.md, coop_ActorMgr_requestCreateActor), from coop_tick on the game thread that
// polls the gamepad (ov_input.c npad_states), whose Cpu rt_call needs.

#include <stdint.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "coop_math.h"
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
#include "coop_autobuild.h"
#include "coop_check.h"
#include "coop_contact.h"
#include "coop_ctn.h"
#include "coop_elem.h"
#include "coop_enemy.h"
#include "coop_enemy_act.h"
#include "coop_enemy_act_test.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_fx.h"
#include "coop_enemy_hooks.h"
#include "coop_enemy_loot.h"
#include "coop_enemy_physfx.h"
#include "coop_enemy_pose.h"
#include "coop_enemy_swarm.h"
#include "coop_ent.h"
#include "coop_ent_hooks.h"
#include "coop_ent_id.h"
#include "coop_gamedata.h"
#include "coop_ground.h"
#include "coop_life.h"
#include "coop_loadwatch.h"
#include "coop_markers.h"
#include "coop_players.h"
#include "coop_sage.h"
#include "coop_sess.h"
#include "coop_spawn.h"
#include "coop_spawn_sync.h"
#include "coop_standin_anim.h"
#include "coop_standin_pose.h"
#include "coop_trace.h"
#include "coop_watch_win.h"
#include "coop_world.h"
#include "coop_test_spawn.h"

#define SCENE_SLOT 0x3add238      // [main+] -> +0x1e8 scene (runtime/frame_rate.c player_pos)
#define CLAIM_ACTOR 0x1877160     // (handle, link out, 1, 0): what the AI node calls once the handle reads 3
#define ACTOR_NAME 0x218
#define ACTOR_POS 0x2b4
#define ACTOR_ROT 0x2c0
static const char *names[2] = {"Item_Fruit_A", "Npc_Kokiri007"};   // [1]: TOTK_COOP_TEST_SPAWN can change it
// The handle the manager fills when the actor exists; it keeps the address, so it outlives the call.
static _Alignas(16) uint8_t handles[2][0x40];
static _Alignas(16) uint8_t links[2][0x40];
// The move tour's ask for a fresh test spawn (coop_enemy_act_test.c moves_step, its enemy dead): asked and made counts
static _Atomic int test_respawn_ask, test_respawned;
void coop_test_spawn_again(void) { atomic_fetch_add(&test_respawn_ask, 1); }
static uint64_t foe;   // the actor TOTK_COOP_TEST_SPAWN made (slot 1), for foe_log   // the actor link the claim fills (the node keeps it at node+0x28)
static int last_status[2] = {-1, -1};


// Logs the resident actor list (scene component 13): per entry its name (+0x20), id (+0x10), the reference object (+8:
// +0x40 actor, +0x48 id) and that actor's state (+0x24: under 2 not ready, 7..11 going away) and name.
static void dump_resident(const char *tag) {
    uint64_t module = coop_rd_ptr(MOD_MAIN_BASE + SCENE_SLOT), scene = module ? coop_rd_ptr(module + 0x1e8) : 0;
    int32_t count = 0;
    if (!scene || !coop_rd(scene + 0x50, &count, 4) || count < 14) return;
    uint64_t comps = coop_rd_ptr(scene + 0x58), resident = comps ? coop_rd_ptr(comps + 13 * 8) : 0;
    if (!resident || !coop_rd(resident + 0x20, &count, 4) || count < 0 || count > 64) return;
    uint64_t entries = coop_rd_ptr(resident + 0x28);
    rt_log("coop: resident actors %s: %d", tag, count);
    for (int i = 0; entries && i < count; i++) {
        uint64_t e = entries + (uint64_t)i * 0x70, ref = coop_rd_ptr(e + 8), nm = coop_rd_ptr(e + 0x20), actor = 0, an = 0;
        int32_t id = 0, ref_id = 0, state = -1;
        char name[40] = "", aname[40] = "";
        if (nm) coop_rd(nm, name, sizeof name - 1);
        coop_rd(e + 0x10, &id, 4);
        if (ref) { actor = coop_rd_ptr(ref + 0x40); coop_rd(ref + 0x48, &ref_id, 4); }
        if (actor) { coop_rd(actor + 0x24, &state, 4); if ((an = coop_rd_ptr(actor + ACTOR_NAME))) coop_rd(an, aname, sizeof aname - 1); }
        rt_log("coop:   [%d] %s id %d ref %llx (id %d) actor %llx state %d '%s'", i, name, id, (unsigned long long)ref,
               ref_id, (unsigned long long)actor, state, aname);
    }
}
static void foe_log(void) {
    static int on = -1;
    if (on < 0) on = cfg_get("TOTK_COOP_TEST_FOELOG") != NULL;
    static uint64_t last_us;
    int64_t us = frame_step_world_us();
    if (!on || !foe || us < 0 || (uint64_t)us < last_us + 1000000) return;
    last_us = (uint64_t)us;
    static const uint16_t off[6] = {0x24, 0x58, 0x60, 0x64, 0x70, 0x84};
    uint32_t w[6] = {0};
    uint64_t aw = coop_rd_ptr(coop_rd_ptr(foe + 0x228) + 0x158);
    for (int i = 0; aw && i < 6; i++) coop_rd(aw + off[i], &w[i], 4);
    uint32_t verb = 0;
    float home[3] = {0};
    if (aw) coop_rd(aw + 0x58, &verb, 4);
    coop_rd(foe + 0x284, home, 12);
    float fp[3], mp[3], ps[COOP_MAX_PLAYERS][3], rs[COOP_MAX_PLAYERS][9];
    uint64_t me = coop_player_actor(), acts[COOP_MAX_PLAYERS];
    int ids[COOP_MAX_PLAYERS], n = coop_player_places(ps, rs, ids, acts, COOP_MAX_PLAYERS);
    const float *sp = ps[0];   // the owner's reported place (the stand-in's actor position stays where it was made)
    if (!coop_rd(foe + ACTOR_POS, fp, 12)) { rt_log("coop: test: foe gone"); foe = 0; return; }
    float dme = -1, dst = -1;
    if (me && coop_rd(me + ACTOR_POS, mp, 12)) dme = sqrtf((fp[0] - mp[0]) * (fp[0] - mp[0]) + (fp[1] - mp[1]) * (fp[1] - mp[1]) + (fp[2] - mp[2]) * (fp[2] - mp[2]));
    if (n > 0) dst = sqrtf((fp[0] - sp[0]) * (fp[0] - sp[0]) + (fp[1] - sp[1]) * (fp[1] - sp[1]) + (fp[2] - sp[2]) * (fp[2] - sp[2]));
    char nm[48];
    float ap[3] = {0};   // the stand-in's own actor position: not its owner's place in the first test (enemies may sense it there)
    if (n > 0 && acts[0]) coop_rd(acts[0] + ACTOR_POS, ap, 12);
    rt_log("coop: test: foe %s at %.1f %.1f %.1f (world %.0f s): awareness %x %x %x %x %x %x; %.1f m from this Link, "
           "%.1f m from player %d's stand-in (its actor position %.1f %.1f %.1f); brain verb %u, home %.1f %.1f %.1f",
           coop_actor_name(foe, nm, sizeof nm), fp[0], fp[1], fp[2], us / 1e6, w[0], w[1], w[2], w[3], w[4], w[5], dme, dst, n > 0 ? ids[0] : 0,
           ap[0], ap[1], ap[2], verb, home[0], home[1], home[2]);
}
static void spawn(Cpu *c, int k) {
    if (k == 2) dump_resident("before the Player request");
    uint64_t actor = coop_player_actor();
    float pos[3], rot[9];
    if (!actor || !coop_rd(actor + ACTOR_POS, pos, sizeof pos) || !coop_rd(actor + ACTOR_ROT, rot, sizeof rot) ||
        (pos[0] == 0 && pos[1] == 0 && pos[2] == 0)) {
        rt_log("coop: spawn %s: no player in the world yet", names[k]);
        return;
    }
    uint64_t mgr = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + COOP_ACTOR_MGR_SLOT));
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
            if (acts[0]) coop_rd(acts[0] + ACTOR_POS, ap, 12);
            rt_log("coop: spawn: the stand-in's actor position reads %.1f %.1f %.1f", ap[0], ap[1], ap[2]);
            memcpy(rot, sr, sizeof rot);
            at[0] = sp[0] + 3 * sr[2], at[1] = sp[1] + 0.5f, at[2] = sp[2] + 3 * sr[8];
            back = 1;
            rt_log("coop: spawn %s 3 m in front of player %d's stand-in at %.1f %.1f %.1f", names[k], ids[0], sp[0], sp[1], sp[2]);
        } else if (e && !strncmp(e, "enemyat,", 8)) {   // =enemyat,<prefix>,<side>[,<command>]: at that enemy and beside it (coop_enemy_act.c)
            char px[48] = "", cm[24] = "";
            float sd = 3;
            sscanf(e + 8, "%47[^,],%f,%23s", px, &sd, cm);
            if (!coop_enemy_spawn_at(px, sd, cm, 0, at)) { rt_log("coop: spawn %s: no place at the %s yet", names[k], px); return; }
            rt_log("coop: spawn %s at the %s this game runs, at %.1f %.1f %.1f", names[k], px, at[0], at[1], at[2]);
        } else if (e && !strncmp(e, "enemy,", 6)) {   // =enemy,<prefix>,<d>[,<command>]: ahead of that enemy (coop_enemy_act.c)
            char px[48] = "", cm[24] = "";
            float d = 5;
            sscanf(e + 6, "%47[^,],%f,%23s", px, &d, cm);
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
    if (coop_rd_ptr((uint64_t)(uintptr_t)handles[k])) coop_handle_release(c, handles[k]);   // (an earlier request's: its record freed, coop_game.h)
    memset(handles[k], 0, sizeof handles[k]);
    uint64_t ok = coop_request_create(c, nm_ask, at, rot, handles[k]);
    if (k == 1 && (ok & 1)) { int i = atomic_load(&coop_test_spawn_n); if (i < 8) memcpy(coop_test_spawn_pt[i], at, 12), atomic_store(&coop_test_spawn_n, i + 1); }
    rt_log("coop: spawn %s at %.1f %.1f %.1f (Link %.1f %.1f %.1f, facing %.2f %.2f): request %s", names[k], at[0],
           at[1], at[2], pos[0], pos[1], pos[2], rot[2], rot[8], ok & 1 ? "queued" : "refused");
    last_status[k] = -1;
}

// Test (TOTK_COOP_TEST_FOELOG=1): every second, the enemy TOTK_COOP_TEST_SPAWN made: its awareness words (component
// +0x158, the words coop_world.c AWARE_OFF sends: 0xc182 unaware, 0xc082 aware in the first), its distance to this
// PC's Link and to the first other player's stand-in, and the life of both (a stand-in fought by it loses life
// only in its owner's game: contacts_filter), so a test can tell whom it noticed and went for; and its brain verb
// ([BSA+0x58], BSA = component +0x158) and its home pose (actor+0x284, the place QueryEnemyGetHomeOrNestPosition-
// AndRotation main+0x262f020 returns for an actor with no nest; research R23): why a test-spawned Bokoblin leaves
// after about 5 s (PLAN.md step 0). coop_life.c logs its delete and death requests (coop_spawn_test_foe).
uint64_t coop_spawn_test_foe(void) { return foe; }   // (any thread: a stale value only names an actor that is gone)

// Each poll (coop_tick): the test spawn's settings, its claim and its status.
void coop_test_spawn_tick(Cpu *c) {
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
                ahead_ready = coop_enemy_spawn_at(px, sd, cm, 1, tmp);
            } else if (k == 1 && sa && !strncmp(sa, "enemy,", 6)) {
                char px[48] = "", cm[24] = "";
                float d = 5, tmp[3];
                sscanf(sa + 6, "%47[^,],%f,%23s", px, &d, cm);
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
            if (k == 1 && path && *path && !(++tick % 15) && !coop_rd_ptr((uint64_t)(uintptr_t)handles[1])) {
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
        if (!coop_rd_ptr((uint64_t)(uintptr_t)handles[k])) continue;
        int st = coop_handle_status((const uint8_t *)handles[k]);
        if (st != last_status[k]) rt_log("coop: %s handle status %d", names[k], st);
        last_status[k] = st;
        if (st == 4) {   // the game would not make it: the request's record freed, so the next spawn can ask again
            coop_handle_release(c, handles[k]);
            memset(handles[k], 0, sizeof handles[k]);
            continue;
        }
        if (st == 3) {
            memset(links[k], 0, sizeof links[k]);
            uint64_t got = coop_guest_call(c, MOD_MAIN_BASE + CLAIM_ACTOR, (uint64_t)(uintptr_t)handles[k],
                                      (uint64_t)(uintptr_t)links[k], 1, 0);
            uint64_t l[2], name = 0;
            memcpy(l, links[k], sizeof l);
            char text[32] = "";
            if (l[0] && (name = coop_rd_ptr(l[0] + ACTOR_NAME))) coop_rd(name, text, sizeof text - 1);
            rt_log("coop: %s claimed: %s; link %016llx %016llx (name at link[0] '%s')", names[k],
                   got & 1 ? "ok" : "failed", (unsigned long long)l[0], (unsigned long long)l[1], text);
            if (k == 1 && (got & 1) && l[1]) foe = coop_rd_ptr(l[1] + 0x40);
            // A Zonai device a test spawn made (the behaviour tour's "<enemy>+SpObj_X~dx,dz", a Captain Construct's
            // device to pick up) is given an identity as one this player put out, so the object mirror sends it to the
            // other games. Made by this code, its create was ours (coop_game.c request_create sets coop_ent_creating), so
            // the entity sync minted none and it was in this game only: the night's Captain Construct beam and cannon
            // setups had the device, its shots and its branch in game A only, while B's copy played the pick-up.
            uint64_t made = (got & 1) && l[1] ? coop_rd_ptr(l[1] + 0x40) : 0;   // (the actor, as coop_game.c coop_claim reads it)
            char mn[48] = "";
            if (made) coop_actor_name(made, mn, sizeof mn);
            if (made && !strncmp(mn, "SpObj_", 6) && !strstr(mn, "Capsule")) {
                coop_ent_test_mint(made);
                rt_log("coop: %s: a device the test spawn made, given an identity here for the other games", names[k]);
            }
        }
    }
}
