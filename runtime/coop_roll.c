// What the world rolls around each player, made once for players together: the sequence auto-placement's members
// (one roll), the sky drops and the shooting stars (docs/coop/one-roll.md, docs/coop/sky-drops.md). Each game rolls
// around its own Link; where two Links stand together, the lower player id's game rolls and the others hold theirs,
// and the object mirror gives them its copies. The landed star and its fragment are coop_star.c's.

#include <stdatomic.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "coop_math.h"
#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "coop_enemy_loot.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_players.h"
#include "coop_star.h"
#include "coop_roll.h"

// ---- One roll for the players together (docs/coop/one-roll.md "The one roll by the member's own radius, and the rolled items
// announced"; research animals/A-one-roll.md Q2, Q5) ------------------------------------------------------------------
// Each game's sequence auto-placement (SeqExecuteRequestCreateActorAutoPlacement) rolls around its own player: the push
// main+0xa80f28 queues a record (a name, a count, a point anywhere in the 3x3 of 200 m cells around the manager's
// tracked place), and the executor makes the record's members one per call, only while the tracked place is within
// the record's rec+0x14 metres (xz) of its point (main+0x5399d0 at 0x539b2c) [read]. So two games whose players stand
// together both filled the ground between them, and the spawn sync and the object mirror gave each game the other's
// too: two packs, two swords, where the players saw one place (research R5 Q1; the tester's wolves in one game only;
// the census's Weapon_Sword_044 at the Octarock place, game A's only, build/survey-census2).
// Now, before each member, the confirm step main+0x53c7f0 (x0 the controller M; the record M+0x88 + [M+0x62]*0x98, its
// name pointer at +0, its point at +0x70, +0x80, +0x90, its radius at +0x14 [read: 0x53c5ec, 0x53c79c]) is not run
// here for a member whose record's point is within that record's radius (xz) of a lower-id player's Link whose game
// runs, and within ROLL_DY of it in height: that game makes its own members inside that very radius of its Link, so
// there its roll is the only one, and outside it this game's. The executor then makes no member and no slot: M+8,
// which it reads after the call (0x538100), stays 0, and it steps on to the next record (0x538dac) [read]. Held are
// only the names another game gets (roll_kind): an actor the spawn sync announces, or an item the object mirror
// announces, noted at its create below; birds, fish and insects have no channel and stay each game's own. A held
// record is offered again every frame (A (b) 10): it is counted once. (The first one-roll, 6b97c8a4 to 8e87aa71, held
// a whole push for a lower-id Link within 100 m and was off by default: the push's point can be 300 m off, and its 50 m
// was the test of a locator point only, main+0x2d026d0.) On by default.
#define ROLL_DY 150.0f   // (my margin, not a game value: a Link in the Depths or on a sky island rolls its own)
static int roll_name(uint64_t np, char *nm, size_t n) {   // (a name's first 24 bytes at once, the rest after, so a short name at a page's end is not missed)
    nm[0] = 0;
    if (np < 0x10000 || n < 32 || !coop_rd(np, nm, 24)) return 0;
    nm[24] = 0;
    if (strlen(nm) == 24 && !coop_rd(np + 24, nm + 24, n - 25)) nm[24] = 0;
    nm[n - 1] = 0;
    return nm[0] != 0;
}
// 1: an actor the spawn sync announces; 2: an item the object mirror announces; 0: each game's own
static int roll_kind(const char *nm) {
    if (coop_enemy_spawn_synced(nm)) return 1;
    // (items by name only: the material graph makes Item_Fruit_K, Item_Fruit_L, Weapon_Sword_044, Weapon_Sword_167 and
    // Obj_RockParts_C_L_01, the ecosystem tables more of these kinds [read: a byte search of the 36 AutoPlacement graphs];
    // anything else, such as the creator volumes' RockBall, a rolling body two games would both drive, stays each
    // game's own)
    if (strncmp(nm, "Item_", 5) && strncmp(nm, "Weapon_", 7) && strncmp(nm, "Obj_", 4)) return 0;
    return coop_players_obj_sent_name(nm) ? 2 : 0;
}
// The 200 m cell of a place, as the manager counts them (main+0xa80f28: x from -5000 and z from -4000, capped at 0x31 and
// 0x27 [read: research animals/A-one-roll.md Q2])
static void roll_cell(const float p[3], int *cx, int *cz) {
    int x = (int)floorf((p[0] + 5000.0f) / 200.0f), z = (int)floorf((p[2] + 4000.0f) / 200.0f);
    *cx = x < 0 ? 0 : x > 0x31 ? 0x31 : x, *cz = z < 0 ? 0 : z > 0x27 ? 0x27 : z;
}
// The lower-id player whose game would roll a member at p, so this game makes none there: its Link (as this game shows it)
// within r (xz) and ROLL_DY (y) of p, and p in the 3x3 cells around that Link's, where alone its push queues records
// (the lead's review of 48cd9d5e4: a radius reaches past the window, and outside it that game has no record to make
// members of); its game running (coop_sess_peer RUNS: not loading, and its world clock moving, so no menu or pause and
// a stand-in place at most a second old: coop_sess.c); and its heartbeat saying it holds and announces too
// (COOP_CTR_HB_ROLL: a game with the one roll off, or of an older build, rolls its own and announces no items, so this
// game holding for it would leave the place empty). 0 none.
static int roll_lower(const float p[3], float r, float *d_out) {
    float them[COOP_MAX_PLAYERS][3];
    int ids[COOP_MAX_PLAYERS], me = coop_net_id(), pcx, pcz;
    if (me <= 0) return 0;
    roll_cell(p, &pcx, &pcz);
    int n = coop_player_positions_ids(them, ids, COOP_MAX_PLAYERS);
    for (int i = 0; i < n; i++) {
        float dx = them[i][0] - p[0], dz = them[i][2] - p[2];
        int lcx, lcz;
        roll_cell(them[i], &lcx, &lcz);
        CoopCtrHb hb;
        uint64_t age = 0;
        if (ids[i] > 0 && ids[i] < me && dx * dx + dz * dz < r * r && fabsf(them[i][1] - p[1]) < ROLL_DY && abs(pcx - lcx) <= 1 && abs(pcz - lcz) <= 1 &&
            coop_sess_peer(ids[i]) == COOP_SESS_RUNS && coop_ctr_hb(ids[i], &hb, &age) && (hb.flags & COOP_CTR_HB_ROLL)) {
            *d_out = sqrtf(dx * dx + dz * dz);
            return ids[i];
        }
    }
    return 0;
}
// The confirm step main+0x53c7f0 (x0 the controller). 1: not run (no member made now).
int en_roll_confirm(Cpu *c) {
    uint64_t M = c->x[0];
    int16_t i = -1;
    if (M < 0x10000 || !coop_rd(M + 0x62, &i, 2) || i < 0 || i >= 0x100) return 0;
    uint64_t rec = M + 0x88 + (uint64_t)i * 0x98;
    char nm[64];
    float r = 0, p[3], d = 0;
    if (!roll_name(coop_rd_ptr(rec), nm, sizeof nm) || !coop_rd(rec + 0x14, &r, 4) || !coop_rd(rec + 0x70, &p[0], 4) ||
        !coop_rd(rec + 0x80, &p[1], 4) || !coop_rd(rec + 0x90, &p[2], 4) || !(r > 0 && r < 1000))
        return 0;
    int kind = roll_kind(nm), to = kind ? roll_lower(p, r, &d) : 0;
    if (!to) return 0;
    // (counted once per record: a held one comes back every frame; its key the controller, the index and the point)
    static _Atomic uint64_t seen[64];
    static _Atomic unsigned seen_i;
    static _Atomic uint32_t n_held, n_tries;
    uint32_t pb;
    memcpy(&pb, &p[0], 4);
    uint64_t key = (M * 0x9e3779b97f4a7c15ull) ^ ((uint64_t)(uint16_t)i << 32) ^ pb;
    atomic_fetch_add(&n_tries, 1);
    for (int k = 0; k < 64; k++) if (atomic_load_explicit(&seen[k], memory_order_relaxed) == key) return 1;
    atomic_store(&seen[atomic_fetch_add(&seen_i, 1) % 64], key);
    uint32_t h = atomic_fetch_add(&n_held, 1);
    if (h < 40 || !((h + 1) % 100))
        rt_log("coop: en: roll: this game's auto placement does not make its %s at %.0f %.0f %.0f: player %d's Link is %.0f m off, within the record's %.0f m, and its game rolls there (%s; %u records held, %u asks)",
               nm, p[0], p[1], p[2], to, d, r, kind == 1 ? "the spawn sync's" : "the object mirror's", h + 1, atomic_load(&n_tries));
    return 1;
}
// The create request main+0x599670, its outer entry (coop_spawn.c): the executor's create of a member (x30 main+0x538ca8,
// its one create call; x1 &name, x3 the slot's handle cell slot+0x28, the slot's place at slot+0x38, +0x3c, +0x40
// written before the call [read: 0x538c20..0x538ca4]) of an item the object mirror sends is noted for the mirror, as a
// drop is (coop_enemy_loot.c "Items this game's auto placement made"), with the handle cell: the request writes the pool
// record it made there, and the game's actor carries that record at +0x1b8 (coop_ent_id.c), which ties the note to
// its actor at the hand-over whatever the item did since. Only an item within ROLL_REACH_M of a Link (this one or a
// co-op one) is noted: one farther is not sent while it is, and a note for it would only take room (the lead's review
// of 48cd9d5e4). The reach is the manager's window, not the mirror's 100 m for drops: another game holds its own member
// within the record's radius of this game's Link, 180 m for the swords, animals and squirrels of build/roll-items (360 m
// for a Treant dummy), and an item of this game's noted only within 100 m was held there and never sent when a Link
// came near (that run's Weapon_Sword_044, held in B 108 m from A's Link, made in A 4054 255 -2942 and not noted).
#define ROLL_REACH_M 300.0f
void coop_enemy_roll_create(Cpu *c) {
    if (c->x[30] != MOD_MAIN_BASE + 0x538ca8) return;
    char nm[64];
    float p[3];
    uint64_t slot = c->x[3] - 0x28;
    if (c->x[3] < 0x10000 || !roll_name(coop_rd_ptr(c->x[1]), nm, sizeof nm) || roll_kind(nm) != 2 || !coop_rd(slot + 0x38, p, 12)) return;
    float best = 1e18f, q[3], them[COOP_MAX_PLAYERS][3];
    int ids[COOP_MAX_PLAYERS], n = coop_player_positions_ids(them, ids, COOP_MAX_PLAYERS);
    uint64_t me = coop_player_actor();
    for (int i = -1; i < n; i++) {   // (this Link, then the co-op ones)
        if (i < 0 && !(me && coop_rd(me + COOP_ACTOR_POS, q, 12))) continue;
        const float *t = i < 0 ? q : them[i];
        float dx = t[0] - p[0], dy = t[1] - p[1], dz = t[2] - p[2];
        if (dx * dx + dy * dy + dz * dz < best) best = dx * dx + dy * dy + dz * dz;
    }
    if (best > ROLL_REACH_M * ROLL_REACH_M) {
        static _Atomic uint32_t n_far;
        uint32_t k = atomic_fetch_add(&n_far, 1);
        if (k < 20 || !((k + 1) % 100))
            rt_log("coop: en: roll: this game's auto placement makes %s at %.0f %.0f %.0f, over %.0f m from every Link: not noted, not sent while it is (%u so far)", nm, p[0], p[1], p[2], ROLL_REACH_M, k + 1);
        return;
    }
    coop_enemy_loot_note_auto(nm, p, c->x[3]);
}

// ---- The sky drops (docs/coop/sky-drops.md) ----------------------------------------------------------------------------
// A scene manager, JunkBoxMgr (its update main+0xd58560, its object 0x470 bytes made by main+0xcd9a34), drops a mossy
// Zonai block, Obj_SkyFallenBox_A_01, _A_02 or _A_03, from the sky near the Link: its parameters
// (Game/JunkBoxMgrParam/Base) put it SpawnDistance 150 m (DistanceRandomRange 30, SpawnDirAngleRange 45) from the Link
// and SpawnHeight 600 m up, and the fall mode (Game/JunkBoxMgrFallModeParam: Often 45 s and at most 4, Sometimes 80 s
// and 3, Rarely 240 s and 1) sets how often [read: the RomFS]. The update counts a timer at mgr+0x40 down (the helper
// main+0x21ad30 on mgr+0x40; that it counts down is inferred, its body not read through) and, once it is at most
// 1.2e-7, runs the branch L_7000d588e0, which resets it to 30 and is the only way to the pick and the create: the name
// is drawn by main+0xd595b4 (one draw of the game's random against the table, written into the holder mgr+0x3b8) and
// made by the create request main+0x599670 from main+0xd59350 (x1 the holder: its name pointer at +0; x2 the create
// argument, the place at +0, its flags +0x90 = 1, place only; x3 the slot's handle cell) [read: the lifted
// f_7000d58560]. So each game dropped its own blocks on its own clock around its own Link: in the tester's play a block
// fell in game 2 beside the ruins, and game 1 showed nothing there, then game 1 its own landing and game 2 a block still
// in the air (build/sessions/20261128-025952, marks 1 and 2).
// Now, as the one roll does for an auto placement's member:
// 1. The hold: at the update's entry, while a lower-id player's Link whose game runs and drops sky blocks for the others
//    (COOP_CTR_HB_SKY) stands within SKY_SHARE_M (xz) and ROLL_DY (y) of this game's Link, the timer is kept at 1 s or
//    more, so this game's manager never reaches its drop: that game's drops land within about 180 m of its Link, and
//    this game gets them. The timer is the manager's own gate; nothing of its slots is touched. Out of that reach each
//    game drops its own, and the others get them as below.
// 2. The announce: at the create (x30 main+0xd59350) the block's name and place are noted as an auto-placed item is
//    (coop_enemy_loot_note_auto, with the slot's handle cell: bound to its actor by its pool record when the game marks
//    it created), and the object mirror sends it, within SKY_SEND_M of a Link (coop_players.c), as this game's made
//    object; the other games make it there and drive it to its owner's pose as it falls and lands.
// The drop itself is a state machine past that expiry [read: the lifted f_7000d58560 and main+0x1fafedc..0x1fb0378]: the
// expiry picks the name and sets the state mgr+0x18 to 0; state 0 waits mgr+0x34 (a timer in game time) and then sets
// mgr+0x45c and the state 1; state 1 goes on only with +0x45c and +0x460 set, +0x45f clear (both written from the player
// by main+0x7216f0, with the place at +0x464) and main+0x1fafe7c false, to state 2; state 2 makes the block once
// main+0x1fafedc (an area query), main+0x1faff80 (the place), main+0x1fb01d4 (a cast 500 m up), main+0x1fb02dc (the ground
// there) and main+0x1fb0378 (the bank test: the ground's slope) agree. Else it picks again. Test hook
// TOTK_COOP_TEST_SKYDROP=<s>: from the save's world second s on (the clock
// TOTK_COOP_TEST_TRAVEL reads), the timer and the wait of state 0 are set to 0, again every 3 s until the manager makes a block (at most 20 tries), so a test need not wait minutes for the fall mode's own timer. A forced try is held like
// the game's own expiry, so a test that forces both games shows the hold too.
#define SKY_SHARE_M 400.0f
static _Atomic uint32_t n_sky_hold, n_sky_held_upd, n_sky_made, n_sky_noted, n_sky_forced, n_sky_starved, n_sky_sent_back;
// The hold's guard, in held manager updates, not wall time (a menu or a load stops the updates, so it never counts toward
// it; the lead's review of 557ecb0cc): 600 s at 60 updates a second, 2.5 times Rarely's 240 s, the longest fall mode with
// drops. The manager updates about once a frame (build/sky-sync4 B: 1268 held updates in 25 world seconds).
#define SKY_STARVE_UPD 36000u
static _Atomic uint32_t sky_held_since;   // (held updates since the mirror last made another game's block here, or the hold began)
void coop_sky_copy_came(void) { atomic_store(&sky_held_since, 0); }   // (coop_players.c, at the mirror's copy of one)
// The lower-id player whose game drops for this one: its Link within SKY_SHARE_M (xz) and ROLL_DY (y) of this Link,
// its game running, and its heartbeat saying it drops for the others. 0 none.
static int sky_lower(const float me[3], float *d_out) {
    float them[COOP_MAX_PLAYERS][3];
    int ids[COOP_MAX_PLAYERS], my = coop_net_id();
    if (my <= 0) return 0;
    int n = coop_player_positions_ids(them, ids, COOP_MAX_PLAYERS);
    for (int i = 0; i < n; i++) {
        float dx = them[i][0] - me[0], dz = them[i][2] - me[2];
        CoopCtrHb hb;
        uint64_t age = 0;
        if (ids[i] > 0 && ids[i] < my && dx * dx + dz * dz < SKY_SHARE_M * SKY_SHARE_M && fabsf(them[i][1] - me[1]) < ROLL_DY &&
            coop_sess_peer(ids[i]) == COOP_SESS_RUNS && coop_ctr_hb(ids[i], &hb, &age) && age < 1000000000ull &&
            !(hb.flags & (COOP_CTR_HB_LOADING | COOP_CTR_HB_PAUSED)) && (hb.flags & COOP_CTR_HB_SKY)) {
            // (RUNS already means a heartbeat under a second old, not loading and not paused, coop_sess.c coop_sess_peer;
            // the same tests are made here in so many words, the lead's review of 557ecb0cc)
            *d_out = sqrtf(dx * dx + dz * dz);
            return ids[i];
        }
    }
    return 0;
}
// The test hook's state: the session-run time it starts at (ms; 0 off), tries made, and whether a block came.
static int64_t sky_test_ms = -1;
static uint32_t sky_test_tries, sky_test_last_ms;
static _Atomic int sky_test_done;
// JunkBoxMgr's update, main+0xd58560, at its entry (x0 the manager). Always 0: the update runs.
int coop_sky_mgr_hook(Cpu *c) {
    uint64_t mgr = c->x[0];
    if (mgr < 0x10000) return 0;
    float t = 0;
    if (!coop_rd(mgr + 0x40, &t, 4) || !isfinite(t)) return 0;
    if (sky_test_ms < 0) {
        const char *v = cfg_get("TOTK_COOP_TEST_SKYDROP");
        sky_test_ms = v && *v ? (int64_t)(atof(v) * 1000.0) : 0;
        if (sky_test_ms > 0) rt_log("coop: sky: test: the manager's timer is set to 0 from world second %.0f on, until it drops a block", sky_test_ms / 1000.0);
    }
    int64_t wus = frame_step_world_us(), run = wus < 0 ? -1 : wus / 1000;   // (the save's world time, as TOTK_COOP_TEST_TRAVEL's)
    static int64_t said_st;
    if (sky_test_ms > 0 && run >= 0 && run - said_st >= 3000) {   // (the test's look at the drop's state machine: docs/coop/sky-drops.md)
        said_st = run;
        uint32_t s3[3] = {0};
        float t34 = 0, at[3] = {0};
        uint8_t g8[8] = {0};
        coop_rd(mgr + 0x18, s3, 12), coop_rd(mgr + 0x34, &t34, 4), coop_rd(mgr + 0x45c, g8, 8), coop_rd(mgr + 0x464, at, 12);
        rt_log("coop: sky: test: state %u, tries %u of %u, timers %.2f %.2f, bytes +0x45c..0x463 %02x %02x %02x %02x %02x %02x %02x %02x, place %.1f %.1f %.1f",
               s3[0], s3[1], s3[2], t, t34, g8[0], g8[1], g8[2], g8[3], g8[4], g8[5], g8[6], g8[7], at[0], at[1], at[2]);
    }
    if (sky_test_ms > 0 && !atomic_load(&sky_test_done) && run >= 0 && run >= sky_test_ms && LD8(mgr + 0x45f)) {
        // (a test travel leaves +0x45f set, from the player by main+0x7216f0, and state 1 then never goes on: build/sky-drop6;
        // what the player's bit is, is not read. Cleared at each update until the test's block is made, in the forcing
        // game only: the drop still takes the game's own state 1, place tests and create)
        static int said45f;
        if (!said45f++) rt_log("coop: sky: test: the manager's +0x45f (set from the player) cleared until the test's block is made");
        ST8(mgr + 0x45f, 0);
    }
    if (sky_test_ms > 0 && !atomic_load(&sky_test_done) && run >= 0 && run >= sky_test_ms && sky_test_tries < 20 && (uint32_t)run - sky_test_last_ms >= 3000) {
        sky_test_tries++, sky_test_last_ms = (uint32_t)run;
        atomic_fetch_add(&n_sky_forced, 1);
        uint8_t g8[8] = {0};   // (the update's gates: +0x45d must be set or it returns at once; +0x45e, +0x461 choose the branch)
        coop_rd(mgr + 0x45c, g8, 8);
        rt_log("coop: sky: test: try %u: the manager %llx's timer %.2f set to 0 (its bytes +0x45c..0x463: %02x %02x %02x %02x %02x %02x %02x %02x)", sky_test_tries,
               (unsigned long long)mgr, t, g8[0], g8[1], g8[2], g8[3], g8[4], g8[5], g8[6], g8[7]);
        ST32(mgr + 0x40, 0u);
        ST32(mgr + 0x34, 0u);   // (and the wait of state 0, which counts in game time and stood still after a test's travel: build/sky-drop6)
        t = 0;   // (then held as any expiry is: in a game the hold covers, the try makes nothing, which is what the test asks)
    }
    uint64_t me_a = coop_player_actor();
    float me[3], d = 0;
    if (!me_a || !coop_rd(me_a + COOP_ACTOR_POS, me, 12)) return 0;
    int to = sky_lower(me, &d);
    if (!to) { atomic_store(&sky_held_since, 0); return 0; }   // (not held: the guard's count starts again at the next hold)
    // The guard (the lead's ask, 2026-11-28): a hold may never leave this game with no blocks. If no other game's block
    // came here by the mirror in SKY_STARVE_UPD held updates (its announce or the copy failing, the other game's fall
    // mode None, or its manager held by something of its own), this game drops its own again until one comes.
    if (atomic_fetch_add(&sky_held_since, 1) >= SKY_STARVE_UPD) {
        uint32_t s = atomic_fetch_add(&n_sky_starved, 1);
        if (s < 5 || !((s + 1) % 1000))
            rt_log("coop: sky: no other game's block came here in %u updates of holding for player %d: this game drops its own until one comes (%u updates)", SKY_STARVE_UPD, to, s + 1);
        return 0;
    }
    atomic_fetch_add(&n_sky_held_upd, 1);
    // (and a drop armed before the hold began, waiting in state 0 on mgr+0x34: kept from going on too. In build/sky-sync4
    // game B, held 1268 updates, still dropped its own block, armed earlier, once the test's forcing ended that wait)
    float t34 = 0, one1 = 1.0f;
    uint32_t st0 = 0;
    if (coop_rd(mgr + 0x18, &st0, 4) && st0 == 0 && coop_rd(mgr + 0x34, &t34, 4) && isfinite(t34) && t34 < 1.0f) {
        uint32_t w1;
        memcpy(&w1, &one1, 4);
        ST32(mgr + 0x34, w1);
    }
    // (a drop already in state 1 or 2 when the hold begins: sent back by the update's own fall-back, the pick again and
    // state 0 (L_7000d590d4), which state 0's hold above then keeps. State 1 takes it when +0x45c is clear (0xd59024);
    // state 2 when its tries +0x1c have reached their count +0x20 (0xd590c0) [read: the lifted f_7000d58560]. Nothing is
    // made, and the manager's own re-pick sets the rest; the lead's review of 557ecb0cc)
    if (st0 == 1) {
        ST8(mgr + 0x45c, 0);
        atomic_fetch_add(&n_sky_sent_back, 1);
    } else if (st0 == 2) {
        uint32_t cnt = 0;
        if (coop_rd(mgr + 0x20, &cnt, 4)) ST32(mgr + 0x1c, cnt);
        atomic_fetch_add(&n_sky_sent_back, 1);
    }
    if (t >= 1.0f) return 0;
    uint32_t h = atomic_fetch_add(&n_sky_hold, 1);
    if (h < 3 || !((h + 1) % 200))
        rt_log("coop: sky: this game's sky drop is held: player %d's Link is %.0f m off, within %.0f m, and its game drops for both (its timer %.2f kept at 1; %u holds)",
               to, d, SKY_SHARE_M, t, h + 1);
    float one = 1.0f;
    uint32_t w;
    memcpy(&w, &one, 4);
    ST32(mgr + 0x40, w);
    return 0;
}
// The create request's outer entry (coop_spawn.c) from JunkBoxMgr (x30 main+0xd59350): the block noted for the mirror.
void coop_sky_create(Cpu *c) {
    if (c->x[30] != MOD_MAIN_BASE + 0xd59350) return;
    char nm[64];
    float p[3];
    uint32_t k = atomic_fetch_add(&n_sky_made, 1);
    if (sky_test_ms > 0) atomic_store(&sky_test_done, 1);
    if (!roll_name(coop_rd_ptr(c->x[1]), nm, sizeof nm) || !coop_rd(c->x[2], p, 12) || !isfinite(p[0])) {
        rt_log("coop: sky: the manager asks for a block, and its name or place could not be read (%u so far)", k + 1);
        return;
    }
    int sent = c->x[3] > 0x10000 && !strncmp(nm, "Obj_SkyFallenBox", 16);
    if (sent) {
        coop_enemy_loot_note_auto(nm, p, c->x[3]);
        atomic_fetch_add(&n_sky_noted, 1);
    }
    rt_log("coop: sky: this game drops %s at %.1f %.1f %.1f: %s (%u drops, %u noted, %u forced tries, %u updates held, %u holds, %u armed drops sent back)", nm, p[0], p[1], p[2],
           sent ? "noted, sent to the others by the object mirror" : "not sent (not a sky block's name)",
           k + 1, atomic_load(&n_sky_noted), atomic_load(&n_sky_forced), atomic_load(&n_sky_held_upd), atomic_load(&n_sky_hold), atomic_load(&n_sky_sent_back));
}

// ---- The shooting stars (docs/coop/sky-drops.md, "Shooting stars") -----------------------------------------------------
// The world's star object ([world]+0x230) runs main+0x62a574 (its roll: one draw of the game's random, main+0xc8b920,
// against a time window of the day, main+0x21c28ac with the time from main+0x21c0b20), which on a hit calls the place
// chooser main+0x21c29c8(star object): a game-state test and the Link's place inside the map's bounds, a random place
// around the Link, and then the create main+0x21c2754(star object, place), which asks requestCreateActor for the world
// parameters' ShootingStarActor (FldObj_ShootingStar, the field +0xb8 the parser main+0x745584 fills) at that place, with
// no handle (its call returns to main+0x21c2850) [read: the lifted f_700062a574, f_70021c29c8, f_70021c2754]. The star's
// own AI node ExecuteShootingStar (main+0x2454f04) flies it, lands it, keeps its landing place in game data (main+0x21c2cf0;
// main+0xc193ac makes a pending star again from there after a load) and asks its death; its death drops Item_Ore_J, the
// Star Fragment (its drop table FldObj_ShootingStar_Normal, 100 %) [read: the romfs]. So each game rolled its own star
// around its own Link. Now, as the sky blocks:
// 1. The hold: the place chooser is not run in a game while a lower-id player's Link that drops stars for both
//    (COOP_CTR_HB_STAR) stands within STAR_SHARE_M (xz) and its game runs: that is the chooser's own way of making no
//    star this time (it returns with nothing made when the Link is outside the map's bounds). The guard: after
//    STAR_STARVE_US of held game time with no other game's star come by the mirror, this game rolls its own again.
// 2. The announce: at the create the star is noted by its name and place (coop_enemy_loot_note_drop), so the object mirror
//    sends it (within SKY_SEND_M, coop_players.c) and the other game makes and drives its copy.
// 3. The fragment: the owner's star's death drop is noted as any drop (coop_enemy_loot.c, main+0x1c78060) and sent; a
//    copy's death drop is refused there, so the other game has the owner's fragment only (en_loot_hook).
// 4. The landed star, its tower of light and the fragment, for whoever comes to them: coop_star.c.
// Test hook TOTK_COOP_TEST_STAR=<s>: from the save's world second s on, the roll's
// object is given the place chooser at once (the game's own place, tests and create; the roll itself skipped), again
// every 3 s until a star is made (at most 20 tries).
#define STAR_SHARE_M 600.0f   // (the chooser's random place reaches some hundreds of metres from the Link: my margin)
// The guard, in held game time (the save's world clock, frame_step_world_us, which stands in a menu or a load, so those
// never count; the lead's review): 900 s held with no other game's star come. Counted in held rolls before, the test's
// forced tries opened it 9 s after the copy came (build/star-sync2).
#define STAR_STARVE_US 900000000ll
static _Atomic uint32_t n_star_made, n_star_noted, n_star_held, n_star_forced;
static _Atomic int64_t star_held_since = -1;   // (world us the hold began or the mirror last made another game's star here; -1 not held)
void coop_star_copy_came(void) {   // (coop_players.c, at the mirror's copy of one)
    int64_t w = frame_step_world_us();
    if (w >= 0) atomic_store(&star_held_since, w);
}
static int star_lower(float *d_out) {
    uint64_t me_a = coop_player_actor();
    float me[3], them[COOP_MAX_PLAYERS][3];
    int ids[COOP_MAX_PLAYERS], my = coop_net_id();
    if (my <= 0 || !me_a || !coop_rd(me_a + COOP_ACTOR_POS, me, 12)) return 0;
    int n = coop_player_positions_ids(them, ids, COOP_MAX_PLAYERS);
    for (int i = 0; i < n; i++) {
        float dx = them[i][0] - me[0], dz = them[i][2] - me[2];
        CoopCtrHb hb;
        uint64_t age = 0;
        if (ids[i] > 0 && ids[i] < my && dx * dx + dz * dz < STAR_SHARE_M * STAR_SHARE_M && coop_sess_peer(ids[i]) == COOP_SESS_RUNS &&
            coop_ctr_hb(ids[i], &hb, &age) && age < 1000000000ull && !(hb.flags & (COOP_CTR_HB_LOADING | COOP_CTR_HB_PAUSED)) &&
            (hb.flags & COOP_CTR_HB_STAR)) {
            *d_out = sqrtf(dx * dx + dz * dz);
            return ids[i];
        }
    }
    return 0;
}
static int64_t star_test_ms = -1;
static uint32_t star_test_tries;
static int64_t star_test_last = -100000;
static _Atomic int star_test_done;
// The roll main+0x62a574 (x0 the star object), at its entry. Always 0: the roll runs. The test hook only.
int coop_star_roll_hook(Cpu *c) {
    coop_star_object(c->x[0]);   // (coop_star.c)
    if (star_test_ms < 0) {
        const char *v = cfg_get("TOTK_COOP_TEST_STAR");
        star_test_ms = v && *v ? (int64_t)(atof(v) * 1000.0) : 0;
        if (star_test_ms > 0) rt_log("coop: star: test: the place chooser is given the star object from world second %.0f on, until a star is made", star_test_ms / 1000.0);
    }
    if (star_test_ms <= 0 || atomic_load(&star_test_done) || star_test_tries >= 20 || c->x[0] < 0x10000) return 0;
    int64_t wus = frame_step_world_us(), run = wus < 0 ? -1 : wus / 1000;
    if (run < star_test_ms || run - star_test_last < 3000) return 0;
    star_test_last = run, star_test_tries++;
    atomic_fetch_add(&n_star_forced, 1);
    rt_log("coop: star: test: try %u: the place chooser main+0x21c29c8 given the star object %llx", star_test_tries, (unsigned long long)c->x[0]);
    coop_guest_call(c, MOD_MAIN_BASE + 0x21c29c8, c->x[0], 0, 0, 0);
    return 0;
}
// The place chooser main+0x21c29c8, at its entry. 1: not run here (held for a lower-id game's star).
int coop_star_choose_hook(Cpu *c) {
    float d = 0;
    int to = star_lower(&d);
    // (one line a hold, at its start, and one at its end with its count: the lead's review of d0b018f00)
    static _Atomic uint32_t holding, in_hold;
    if (!to) {
        atomic_store(&star_held_since, -1);
        if (atomic_exchange(&holding, 0)) rt_log("coop: star: this game's hold ended after %u held rolls", atomic_exchange(&in_hold, 0));
        return 0;
    }
    int64_t now = frame_step_world_us(), since = atomic_load(&star_held_since);
    if (since < 0 && now >= 0) atomic_store(&star_held_since, since = now);
    if (since >= 0 && now - since > STAR_STARVE_US) {
        if (atomic_exchange(&holding, 2) != 2)   // (said once, until the hold ends or another game's star comes)
            rt_log("coop: star: no other game's star came here in %.0f s of held game time for player %d: this game rolls its own until one comes", (now - since) / 1e6, to);
        return 0;
    }
    if (atomic_load(&holding) == 2) atomic_store(&holding, 1);   // (a star came since: holding again)
    uint32_t h = atomic_fetch_add(&n_star_held, 1);
    atomic_fetch_add(&in_hold, 1);
    if (!atomic_exchange(&holding, 1))
        rt_log("coop: star: this game's star is held: player %d's Link is %.0f m off, within %.0f m, and its game drops stars for both (%u held in all)", to, d, STAR_SHARE_M, h + 1);
    return 1;
}
// The create request's outer entry (coop_spawn.c) from the star's create (x30 main+0x21c2850): the star noted for the mirror.
void coop_star_create(Cpu *c) {
    if (c->x[30] != MOD_MAIN_BASE + 0x21c2850) return;
    char nm[64];
    float p[3];
    uint32_t k = atomic_fetch_add(&n_star_made, 1);
    atomic_store(&star_test_done, 1);
    if (!roll_name(coop_rd_ptr(c->x[1]), nm, sizeof nm) || !coop_rd(c->x[2], p, 12) || !isfinite(p[0])) {
        rt_log("coop: star: the world makes a star, and its name or place could not be read (%u so far)", k + 1);
        return;
    }
    coop_enemy_loot_note_drop(nm, 0, p);
    atomic_fetch_add(&n_star_noted, 1);
    rt_log("coop: star: this game makes %s at %.1f %.1f %.1f: noted, sent to the others by the object mirror (%u stars, %u noted, %u forced tries, %u rolls held)", nm, p[0], p[1], p[2],
           k + 1, atomic_load(&n_star_noted),
           atomic_load(&n_star_forced), atomic_load(&n_star_held));
}
