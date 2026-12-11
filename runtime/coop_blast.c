// Co-op: blasts (bombs, explosive barrels and their kind) made in every game as in the one they went off in (moved
// from coop_players.c).

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "coop_math.h"
#include "cfg.h"
#include "coop_sess.h"
#include "coop_chars.h"
#include "coop_ctn.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_far.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_state.h"
#include "coop_notices.h"
#include "host.h"
#include "input.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_check.h"
#include "coop_chest.h"
#include "coop_disguise.h"
#include "coop_dragon.h"
#include "coop_elem.h"
#include "coop_enemy_carry.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_fx.h"
#include "coop_enemy_loot.h"
#include "coop_enemy_rel.h"
#include "coop_enemy_shot.h"
#include "coop_enemy_swarm.h"
#include "coop_enemy_zstuck.h"
#include "coop_ent.h"
#include "coop_ent_bench.h"
#include "coop_ent_fuse.h"
#include "coop_ent_id.h"
#include "coop_ent_log.h"
#include "coop_follow.h"
#include "coop_korok.h"
#include "coop_markers.h"
#include "coop_mount.h"
#include "coop_plates.h"
#include "coop_players.h"
#include "coop_standin_fx.h"
#include "coop_relay.h"
#include "coop_sage.h"
#include "coop_spawn.h"
#include "coop_standin_anim.h"
#include "coop_standin_pose.h"
#include "coop_star.h"
#include "coop_story.h"
#include "coop_watch_win.h"
#include "coop_world.h"
#include "coop_blast.h"
#include "coop_enemy_held.h"

// ---- A blast made here (the lead, 2026-11-23: every blast in every game) -------------------------------------------------
// An explosive made by name at a place, claimed, and set off after a delay as a copy is (copy_set_off: its life taken,
// or the death of kind 16): for a made object another game killed of which this game holds no copy (destroy_apply's made-object part's
// "no copy of it here"), and for the test TOTK_COOP_TEST_BOMB. The detonate call main+0x1b34b0c(chemical component,
// flag, element index, place) sets off an actor's own explosive elements only [read], so a blast with no actor is
// made with its actor. With `made`, the actor is also taken as this Link's made object (as obj_take_over takes one),
// so the other games make their copy of it and its death is told to them (coop_players_death_seen): the test of the
// whole path. One at a time per slot; a request not claimed in 3 s is released.
#define BMK_N 4
static struct { _Alignas(16) uint8_t handle[0x40], link[0x40]; int state, frames, delay, made; uint64_t actor; uint32_t gen; char name[48]; float pos[3]; } bmk[BMK_N];
// Whether a blast's source actor goes off here on another game's word, so that game decides what the blast breaks
// (coop_contact.c blasts_filter, the lead, 2026-11-25). That covers four cases:
//   - a copy of another player's object, or a placed one held at another game's report (coop_players_others_object);
//   - one set off here by another game's destroy notice (dkilled: placed_set_off, copy_set_off's deletes);
//   - one made here to go off for another game's (bmk with made 0);
//   - an enemy copy's mirrored shot (coop_enemy_shot.c).
// This game's own blasts (its made objects, the placed explosives its own world set off) are not among them.
int coop_players_blast_others(uint64_t src) {   // (the hit update's thread: reads only)
    if (!src) return 0;
    if (coop_players_others_object(src) || coop_dkilled_has(src) || coop_enemy_shot_mirror(src)) return 1;
    for (int k = 0; k < BMK_N; k++) if (bmk[k].actor == src && !bmk[k].made) return 1;
    return 0;
}
// One made here to go off for another game's is none of this Link's: taken as made within 6 m of it, its death was told, and the
// other game would set off another. By the actor, or, not claimed yet, by its name within 1 m of where it was asked.
int blast_theirs(uint64_t a, const char *nm, const float p[3]) {
    float q[3];
    if (!p) { if (!coop_rd(a + COOP_ACTOR_POS, q, 12)) return 0; p = q; }
    for (int k = 0; k < BMK_N; k++) {
        if (bmk[k].made || !bmk[k].name[0]) continue;
        if (bmk[k].actor == a && bmk[k].gen == coop_actor_id(a)) return 1;   // (the actor itself: a later one at its address is this Link's own)
        float x = p[0] - bmk[k].pos[0], y = p[1] - bmk[k].pos[1], z = p[2] - bmk[k].pos[2];
        if (bmk[k].state == 1 && !strcmp(bmk[k].name, nm) && x * x + y * y + z * z < 1) return 1;
    }
    return 0;
}
int blast_make(Cpu *c, const char *name, const float pos[3], int made, int delay) {
    int k = -1;
    for (int i = 0; i < BMK_N && k < 0; i++) if (!bmk[i].state) k = i;
    if (k < 0) return 0;
    static const float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    memset(&bmk[k], 0, sizeof bmk[k]);
    if (!coop_request_create(c, name, pos, rot, bmk[k].handle)) return 0;
    bmk[k].state = 1, bmk[k].made = made, bmk[k].delay = delay;
    snprintf(bmk[k].name, sizeof bmk[k].name, "%s", name), memcpy(bmk[k].pos, pos, 12);
    return 1;
}
void blast_tick(Cpu *c) {
    for (int k = 0; k < BMK_N; k++) {
        if (!bmk[k].state) continue;
        bmk[k].frames++;
        if (bmk[k].state == 1) {
            int st = coop_handle_status(bmk[k].handle);
            if (st == 3) {
                uint64_t ref = 0;
                bmk[k].actor = coop_claim(c, bmk[k].handle, bmk[k].link, &ref);
                if (!bmk[k].actor) {   // (claimed nothing: the request released, as every handle not claimed is, coop_game.h)
                    rt_log("coop: blast: %s at %.1f %.1f %.1f: its claim gave no actor; released", bmk[k].name, bmk[k].pos[0], bmk[k].pos[1], bmk[k].pos[2]);
                    coop_handle_release(c, bmk[k].handle), bmk[k].state = 0;
                    continue;
                }
                bmk[k].state = 2, bmk[k].frames = 0, bmk[k].gen = coop_actor_id(bmk[k].actor);
                // (a Zonai device: an entity of the device sync, as one this player put out from a capsule; the sync
                // makes its copies and sends its death, coop_ctn.c deaths_put. A create of this code's own gets no
                // identity otherwise: coop_ent_id.c coop_ent_create_hook, "ours")
                if (!strncmp(bmk[k].name, "SpObj_", 6)) { coop_ent_test_mint(bmk[k].actor); }
                if (bmk[k].made) coop_players_made_object(bmk[k].actor, bmk[k].name, bmk[k].pos);   // (this Link's made object, as obj_take_over makes one)
                rt_log("coop: blast: %s made at %.1f %.1f %.1f%s; set off in %d frames", bmk[k].name, bmk[k].pos[0], bmk[k].pos[1], bmk[k].pos[2],
                       bmk[k].made ? " as this Link's made object" : "", bmk[k].delay);
            } else if (st == 4 || bmk[k].frames > 180) {
                rt_log("coop: blast: %s at %.1f %.1f %.1f not made (request status %d after %d frames)", bmk[k].name, bmk[k].pos[0], bmk[k].pos[1], bmk[k].pos[2], st, bmk[k].frames);
                coop_handle_release(c, bmk[k].handle), bmk[k].state = 0;
            }
            continue;
        }
        if (bmk[k].frames < bmk[k].delay) continue;
        int32_t ast = 0;
        if (!coop_rd(bmk[k].actor + COOP_ACTOR_STATE, &ast, 4)) ast = 99;   // (unreadable: gone, never asked to delete)
        int live = COOP_STATE_LIVE(ast);
        if (!live && ast < 7 && bmk[k].frames < bmk[k].delay + 180) continue;   // (not in the world yet: waited for)
        if (!live) {   // (still not live 3 s after its time, and not going away by itself: deleted, never left unexploded)
            if (ast < 7) coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, bmk[k].actor, COOP_DELETE_REASON, 0, 0);   // (made at run time: no placement to keep gone)
            rt_log("coop: blast: %s not live %d frames after its time (state %d): %s", bmk[k].name, bmk[k].frames - bmk[k].delay, ast, ast < 7 ? "deleted" : "gone by itself");
            bmk[k].state = 0;
            continue;
        }
        {
            int life = coop_life_of(bmk[k].actor);
            // (a Zonai device goes off by the death of kind 8, exploded, the one its fuse asks and the device sync
            // sends to its copies: research notes sync-v3/m2/p5/rocket-timebomb)
            if (!strncmp(bmk[k].name, "SpObj_", 6)) life = -8, coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DEATH, bmk[k].actor, 8, 0, 0);
            else if (!strcmp(bmk[k].name, CANNON_BALL)) {   // (coop_objects.c, own_ball)
                static const float none[3] = {NAN, NAN, NAN};
                uint64_t t = coop_actor_comps(bmk[k].actor), ch = t ? coop_rd_ptr(t + 0x180) : 0;
                if (ch) coop_guest_call(c, MOD_MAIN_BASE + 0x1b34b0c, ch, 2, 0xffffffffull, (uint64_t)(uintptr_t)none);
            } else if (life >= 0) coop_set_life(bmk[k].actor, 0);
            else coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DEATH, bmk[k].actor, 16, 0, 0);
            rt_log("coop: blast: %s set off (life %d)", bmk[k].name, life);
        }
        bmk[k].state = 0;
    }
}
// Test (TOTK_COOP_TEST_BOMB=<at s>,<name>[,<prefix>[,<part>[,own]]]; with <part>, 0.8 m above the nearest actor of that name within
// 8 m of the enemy (a Talus's ore, Enemy_Golem_WeakPoint), set off 0.2 s later; with own, an enemy this game runs): from that world second, <name> (BombFruit) is made 1.5 m above
// the nearest enemy whose name begins with the prefix (Enemy_ without it) that this game holds a copy of, another game
// running it (within 25 m; asked again each tick for 60 s till one is), taken as this Link's made object, and set off 1.5 s later: the other games make its copy, its death is told
// to them, and their copy goes off where this one did (destroy_apply's made-object part). Once.
static struct { const char *name; float p[3], at[3], best; } bomb_part;
static void bomb_part_fn(uint64_t a, void *arg) {
    (void)arg;
    char nm[48];
    float q[3];
    if (strcmp(coop_actor_name(a, nm, sizeof nm), bomb_part.name) || !coop_rd(a + COOP_ACTOR_POS, q, 12)) return;
    float x = q[0] - bomb_part.p[0], y = q[1] - bomb_part.p[1], z = q[2] - bomb_part.p[2], d = x * x + y * y + z * z;
    if (d < bomb_part.best) bomb_part.best = d, memcpy(bomb_part.at, q, 12);
}
void bomb_test(Cpu *c) {
    static int parsed, done, own;
    static double at_s = -1;
    static char name[48], pfx[128], part[48], whose[8];
    if (!parsed) {
        parsed = 1;
        const char *v = cfg_get("TOTK_COOP_TEST_BOMB");
        if (v && sscanf(v, "%lf,%47[^,],%127[^,],%47[^,],%7s", &at_s, name, pfx, part, whose) < 2) at_s = -1;
        own = !strcmp(whose, "own");
    }
    if (done || at_s < 0 || frame_step_world_us() / 1e6 < at_s) return;
    done = 1;
    uint64_t me = coop_player_actor();
    float mp[3], ep[3];
    uint64_t list[64];
    int n = me && coop_rd(me + COOP_ACTOR_POS, mp, 12) ? coop_enemy_list_named(pfx[0] ? pfx : "Enemy_", list, 64) : 0;
    float best = 25.0f * 25.0f;
    int found = 0;
    for (int i = 0; i < n; i++) {   // (the nearest copy: an enemy another game runs)
        float q[3];
        if ((coop_enemy_is_copy(list[i]) != 0) == own || !coop_rd(list[i] + COOP_ACTOR_POS, q, 12)) continue;
        float d = (q[0] - mp[0]) * (q[0] - mp[0]) + (q[2] - mp[2]) * (q[2] - mp[2]);
        if (d < best) best = d, memcpy(ep, q, 12), found = 1;
    }
    if (!found) {   // (asked again each tick for 60 s: the other game may not have taken one over yet)
        static int said;
        if (frame_step_world_us() / 1e6 < at_s + 60) done = 0;
        if (!done ? !said++ : 1) rt_log("coop: test: bomb: no copy of an enemy within 25 m of this Link: none made%s", done ? " (given up after 60 s)" : " yet");
        return;
    }
    int delay = 90;
    if (part[0]) {
        bomb_part.name = part, bomb_part.best = 64.0f, memcpy(bomb_part.p, ep, 12);
        coop_actors_live(bomb_part_fn, NULL);
        if (bomb_part.best >= 64.0f) { rt_log("coop: test: bomb: no %s within 8 m of it: none made", part); return; }
        memcpy(ep, bomb_part.at, 12), ep[1] += 0.8f, delay = 12;
    } else ep[1] += 1.5f;
    rt_log("coop: test: bomb: %s asked %s the nearest enemy%s, at %.2f %.2f %.2f, t %.2f", name, part[0] ? "0.8 m above the part of" : "1.5 m above", own ? " run here" : "", ep[0], ep[1], ep[2], plat_now_ns() / 1e9);
    // (a Zonai device, SpObj_: left to the device sync, coop_ctn.c, which sends it and its death; the rest as this
    // Link's made object)
    blast_make(c, name, ep, strncmp(name, "SpObj_", 6) != 0, delay);
}
// Test (TOTK_COOP_TEST_HOLD=<at s>,<pouch name>): at that world second, the material of that name (BombFruit, the Bomb
// Flower) is held from the pouch as the inventory's "Hold" holds it, so an input script can throw it with R: the real
// throw of the blasts' pass (the lead, 2026-11-23). The inventory's Hold (main+0x1fe843c) finds each chosen
// material's index in category 5, the materials, by name (main+0x20abdb8: pouch, &index, &name pointer, 5) and adds
// it to the held list with main+0x20b0040 (pouch, 5, index, 1), which fills the resident CarryBox
// (main+0x20b01b4) [read]; the pouch is [[main+0x39601e8]]. The box filled, the Player does not lift it by itself
// (build/throw-test2: "taken", and no hold): the Player node whose enter is main+0x23ddb24 does, through
// main+0x23ddbb0: when main+0x459460() says the CarryBox holds something, the lift at once main+0x1ba75d0(lifter,
// main+0x4cf044() the CarryBox's resident record, [main+0x395db70], 0) [read]. So once the box says so (its materials
// made, within 3 s) this test asks the same lift, as that node would. Once.
static _Atomic int hold_wait;   // Player calcs left to lift the filled box in (hold_test sets it)
// The resident CarryBox's state (+0x24: 4 awake, 6 or 3 asleep) and its sleep reasons (+0x28 bits 0..10, 0 none).
// The Hold's own fill wakes it: main+0x1b60ec4 ends with main+0x1b5c7c0, which for a box asleep (6 or 3) and not
// flagged at +0x5ac bit 0 clears its sleep reason 3 (main+0x1b5c89c -> main+0x2ba758 -> main+0x9d5414, which wakes the
// actor through its vtable +0xf8 once no reason is left) [read]. The state is logged at the hold and at the lift.
static void carrybox_state(Cpu *c, int32_t *st, uint32_t *why) {
    uint64_t rec = coop_guest_call(c, MOD_MAIN_BASE + 0x4cf044, 0, 0, 0, 0), ref = rec ? coop_rd_ptr(rec + 8) : 0, box = ref ? coop_rd_ptr(ref + 0x40) : 0;
    *st = -1, *why = 0;
    if (box) coop_rd(box + COOP_ACTOR_STATE, st, 4), coop_rd(box + 0x28, why, 4);
    *why &= 0x7ff;
}
// The lift step of TOTK_COOP_TEST_HOLD, at the entry of this Link's own calc (coop_spawn.c coop_hook, COOP_ACTOR_CALC): the
// thread and phase where the Player's node main+0x23ddbb0 asks it. main+0x459460 says 0 off the thread at
// [main+0x3add238]+0x428 while that object's +0x468 bit 5 is set [read], and asked from the input poll (coop_tick) it
// said 0 on all 90 frames of build/throw-test3: the poll runs while the actors' calc does, on another thread
// [inference]. Asked here as the game asks it.
void coop_players_hold_calc(Cpu *c, uint64_t actor) {
    if (atomic_load_explicit(&hold_wait, memory_order_relaxed) <= 0 || actor != coop_player_actor()) return;
    int wait = atomic_fetch_sub(&hold_wait, 1) - 1;
    {   // (the box filled: lifted as the Player's node lifts it, once it holds something)
        if (!(coop_guest_call(c, MOD_MAIN_BASE + 0x459460, 0, 0, 0, 0) & 1)) {
            if (!wait) {   // (what the box is: its resident record's actor, its state, its container's counts)
                uint64_t rec = coop_guest_call(c, MOD_MAIN_BASE + 0x4cf044, 0, 0, 0, 0), ref = rec ? coop_rd_ptr(rec + 8) : 0;
                uint64_t box = ref ? coop_rd_ptr(ref + 0x40) : 0, bc = coop_actor_comps(box), dac = bc ? coop_rd_ptr(bc + 0x200) : 0;
                int32_t bst = -1, slotted = -1, n = -1, rs = -1, hs = -1;
                uint8_t fl = 0;
                if (rec) coop_rd(rec + 0x10, &rs, 4);
                if (ref) coop_rd(ref + 0x48, &hs, 4);
                if (box) coop_rd(box + COOP_ACTOR_STATE, &bst, 4);
                if (dac) coop_rd(dac + 0x28, &slotted, 4), coop_rd(dac + 0x40, &n, 4), coop_rd(dac + 0xc5c, &fl, 1);
                rt_log("coop: test: hold: the CarryBox held nothing in 90 of this Link's calcs: not lifted (record %llx serial %d/%d, box %llx state %d, container %llx: %d slotted of %d, flags %02x)",
                       (unsigned long long)rec, rs, hs, (unsigned long long)box, bst, (unsigned long long)dac, slotted, n, fl);
            }
            return;
        }
        atomic_store(&hold_wait, 0);
        uint64_t me = coop_player_actor(), comps = coop_actor_comps(me), lifter = comps ? coop_rd_ptr(comps + 0x308) : 0;
        uint64_t rec = coop_guest_call(c, MOD_MAIN_BASE + 0x4cf044, 0, 0, 0, 0);
        uint64_t ok = lifter && rec ? coop_guest_call(c, MOD_MAIN_BASE + 0x1ba75d0, lifter, rec, coop_rd_ptr(MOD_MAIN_BASE + 0x395db70), 0) & 1 : 0;
        int32_t bst;
        uint32_t why;
        carrybox_state(c, &bst, &why);
        rt_log("coop: test: hold: the CarryBox holds it (state %d, sleep reasons %03x) after %d calcs: lifted at once %s (lifter %llx, from this Link's calc)",
               bst, why, 90 - wait, ok ? "asked" : "refused", (unsigned long long)lifter);
    }
}
void hold_test(Cpu *c) {
    static int parsed, done;
    static double at_s = -1;
    static char name[48];
    static uint64_t name_ptr;
    static int32_t idx;
    if (!parsed) {
        parsed = 1;
        const char *v = cfg_get("TOTK_COOP_TEST_HOLD");
        if (v && sscanf(v, "%lf,%47s", &at_s, name) < 2) at_s = -1;
    }
    if (done || at_s < 0 || frame_step_world_us() / 1e6 < at_s) return;
    done = 1;
    uint64_t pouch = coop_rd_ptr(MOD_MAIN_BASE + COOP_PLAYER_EQ_GLOBAL);
    pouch = pouch ? coop_rd_ptr(pouch) : 0;
    if (!pouch) { rt_log("coop: test: hold: no pouch object"); return; }
    name_ptr = (uint64_t)(uintptr_t)name, idx = -1;
    uint64_t found = coop_guest_call(c, MOD_MAIN_BASE + 0x20abdb8, pouch, (uint64_t)(uintptr_t)&idx, (uint64_t)(uintptr_t)&name_ptr, 5) & 1;
    if (!found) { rt_log("coop: test: hold: %s is not in the pouch's materials", name); return; }
    uint64_t held = coop_guest_call(c, MOD_MAIN_BASE + 0x20b0040, pouch, 5, (uint32_t)idx, 1) & 1;
    rt_log("coop: test: hold: %s (material %d) held from the pouch: %s", name, idx, held ? "taken" : "refused (the held list full, or the box not filled)");
    int32_t bst;
    uint32_t why;
    carrybox_state(c, &bst, &why);
    // (what decided the fill: main+0x20b0040 fills the resident CarryBox only when not ([G+0x658] bit 24 and
    // [G+0x6e4] == 6), G = [main+0x3a82e70], the UI's object by its other readers; and it always fills the actor linked
    // at [[pouch+0x1ab8]+0x30] (main+0x20c2c70) [read]. throw-test6: the CarryBox got no entry)
    uint64_t g = coop_rd_ptr(MOD_MAIN_BASE + 0x3a82e70), other = coop_rd_ptr(pouch + 0x1ab8);
    uint64_t g658 = 0;
    int32_t g6e4 = -1;
    if (g) coop_rd(g + 0x658, &g658, 8), coop_rd(g + 0x6e4, &g6e4, 4);
    uint64_t oref = other ? coop_rd_ptr(other + 0x30 + 8) : 0, oact = oref ? coop_rd_ptr(oref + 0x40) : 0;
    char onm[48] = "";
    if (oact) coop_actor_name(oact, onm, sizeof onm);
    rt_log("coop: test: hold: the CarryBox after the fill: state %d, sleep reasons %03x; the UI's +0x658 bit 24 %d, +0x6e4 %d (the fill skipped when both); the other holder %s %llx",
           bst, why, (int)(g658 >> 24 & 1), g6e4, onm[0] ? onm : "(none)", (unsigned long long)oact);
    if (held) atomic_store(&hold_wait, 90);
}
