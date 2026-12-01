// What a copy's graphs would have asked of other systems (docs/coop/enemy-sync.md B.17; research R16, R9).
//
// A copy's graphs do not run, so three things its AI nodes do reach nobody in the copy's game:
//
// 1. An effect or a sound a node starts by key (OneShotXLinkSearchAndEmit, calc main+0x25aafec: the node's actor is
//    [[[node+8]+8]+0x1f8], the key the string behind the cell at node+0x30, and two flag cells at node+0x40 and +0x48
//    say whether it goes to the effect user and to the sound user). The owner's game states actor, key and flags at the
//    node's entry; the copy's game makes the same emits on its own actor's users ([[comps+0x68]+0x70] the effect user,
//    +0x78 the sound user) by the calls the node itself ends in, main+0xa98cf8 and main+0xa98d00 (user, key, handle
//    out). Only what a NODE starts is stated: what an animation event starts happens on a copy by itself, and stated
//    too it would sound twice. Held effects (the Yiga's Sign and Vehicle_Magic, stopped by their node's leave) are made
//    by en_fx_precalc's held path; the node that places its emit at a position or a matrix (calc main+0x25216a4) is
//    stated with the place, and the copy's game puts its emit there by the node's own calls.
// 2. A Wizzrobe's magic weather: its always-running graph asks the weather manager every frame while its weather is on
//    (main+0x21cdf44(manager, type, reserve only, actor); the manager keeps the claim for four updates after the last
//    call and reads nothing of the actor). The owner's game notes the type at that call, STATE carries it, and the
//    copy's game makes the same call for its own actor at each of the copy's pre-calcs while it is stated.
// 3. A weapon picked up from the ground (main+0x1d71dfc(weapon link, picker, 1)): the copy is given the weapon by the
//    held-things rule, and the one lying on the ground in its game stayed. The owner's game states which object the
//    weapon was, by the object mirror's name for it, and the copy's game deletes its own actor of that object. A
//    weapon the mirror does not know (one placed on the map that nobody has moved) is told by its name and where it
//    lay, and found among every actor of the copy's game within 2.5 m of there.
#include <stdatomic.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

void coop_lock_wait(PlatMutex *m);                                       // coop_spawn.c
const char *coop_actor_name(uint64_t a, char *out, size_t n);
int coop_obj_ident(uint64_t a, int *owner, uint32_t *id);                // coop_players.c
uint64_t coop_obj_find(int owner, uint32_t id, const char *name);       // coop_players.c

typedef struct { Enid id; uint8_t elink, slink, mode, pad[5]; char key[48]; } MFx;   // mode: 0 a one-shot, 1 a held one starts, 2 it stops
// The same, of the node that places its emit (calc main+0x25216a4, below): ENM_FX at this length. at: 1 a position
// (pos, and aux the effect's second vector), 2 a matrix (mtx, its rows' translations the sound's place; aux as before).
typedef struct { MFx f; uint8_t at, pad2[3]; float pos[3], aux[3], mtx[12]; } MFxAt;
typedef struct { Enid id; int32_t obj_owner; uint32_t obj_id; float pos[3]; char name[48]; uint32_t arg, pad; } MPick;   // arg: the pick-up call's w2, for the copy's own (coop_enemy_copy.c "A dropped weapon, once")   // obj_owner -1: no object of the mirror's: the weapon lay at pos
void coop_actors_all(void (*fn)(uint64_t actor, const char *name, uint32_t key, void *arg), void *arg);   // coop_world.c
uint64_t coop_enemy_holder(uint64_t actor);                                                               // coop_enemy_copy.c

#define FXQ 32
#define FXQ_OLD 700u   // (frames; en_fx_phase0)
static int rag_msg(const CoopCtrMsg *m);   // (below, "A copy's RagdollReaction slot")
static int asb_msg(const CoopCtrMsg *m);   // (below, "An owner's AS slot frame stepping back")
static void en_jav_copy(Cpu *c, uint64_t actor, int want);   // (below: the perfect dodge's permission)
// A held effect on a copy (a Yiga footsoldier's Sign, Vehicle_Magic): the two handles its emits gave, kept until its
// owner's node leaves, when they are stopped by the node's own stop (main+0x6e34e8(the pair, -1: the resource's fade)).
// A slot is taken by compare-and-swap (copies' pre-calcs run on several threads at once, and two took one free slot),
// and phase 0 stops and frees one whose cell is no longer a copy (taken over or let go: it was kept, still running,
// and after eight no held effect showed; code review, 2026-11-17).
static struct { _Atomic int cell; char key[48]; _Alignas(16) uint8_t pair[16]; } held[8];
static struct { _Atomic int cell; uint8_t elink, slink, mode, at, late; char key[48]; uint32_t frame; float pos[3], aux[3], mtx[12]; } fxq[FXQ];       // emits waiting for their copy's pre-calc (cell + 1; 0 free); at, pos, aux, mtx: MFxAt's
static struct { _Atomic uint32_t frame; int32_t owner; uint32_t id; float pos[3]; char name[48]; Enid eid; uint64_t from; uint32_t arg; } pickq[8];         // ground weapons to delete here (eid, from: the picking enemy and its owner, its cell found when it is done)
static _Atomic uint32_t n_fx_sent, n_fx_made, n_wx, n_pick_sent, n_pick_done, n_fx_own;

// ---- A held effect of this game's own node, stopped when the enemy becomes a copy ----------------------------------
// A held emit's node keeps its effect's handle pair at node+0x20, and its leave is that pair's stop:
// main+0x24902e0 is main+0x6e34e8(node+0x20, -1) and nothing else [read: lifted]. When this game gives an enemy up, its
// AI stops by its runner entries being turned away (research R1 9), so no running node leaves, and an effect its own
// node held stayed on for good: the Frox's inhale in window 2 of the tester's play of 2026-11-22, its owner B when the
// inhale began at 46409.9 and A's from 46410.5 (frox-read-2026-11-23.md 2) [guess: that the inhale's look is such a
// held effect; not read]. So the owner notes each held emit's node at its enter, drops it at its leave, and phase 0
// makes the node's own leave call for each still noted of an enemy no longer this game's, the same actor's.
static struct { _Atomic int cell; uint32_t gen; uint64_t actor, node; } own_held[16];   // (cell + 1, 0 free, -1 being filled; gen: the actor's number, PLAN.md A9: another made at its address is not its holder)
static _Atomic uint32_t n_fx_switch_stop;
static void own_held_enter(int cell, uint64_t actor, uint64_t node) {
    uint32_t g = atomic_load_explicit(&en_map[cell].gen, memory_order_relaxed);
    for (int j = 0; j < 16; j++) if (atomic_load(&own_held[j].cell) == cell + 1 && own_held[j].node == node && own_held[j].gen == g) return;   // (entered again)
    for (int j = 0; j < 16; j++) {
        int z = 0;
        if (!atomic_compare_exchange_strong(&own_held[j].cell, &z, -1)) continue;
        own_held[j].actor = actor, own_held[j].node = node, own_held[j].gen = g;
        atomic_store(&own_held[j].cell, cell + 1);
        return;
    }
}
static void own_held_leave(int cell, uint64_t node) {
    for (int j = 0; j < 16; j++) {
        int w = cell + 1;
        if (own_held[j].node == node && atomic_compare_exchange_strong(&own_held[j].cell, &w, 0)) return;
    }
}

#define FX_LATE_NS 400000000ull   // (D29, en_fx_owned_late)
static _Atomic uint32_t fx_late_until, n_fx_late, n_fx_late_own;   // the frame until which one is kept; made here, made by its own graph
// What a copy's own node started (a copy that runs its owner's action, B.41): the stated emit of the same key is then
// not made a second time. One entry an emit, used up by the stated one it answers; an entry not asked for in three
// seconds is forgotten.
extern __thread uint64_t tl_act_actor;   // coop_enemy_act.c
static struct { _Atomic int cell; char key[48]; uint32_t frame; uint8_t held; } own_fx[24];   // cell + 1; 0 free, -1 being filled
static void own_add(int cell, const char *key, int held) {
    uint32_t frame = coop_sess_frame_no();
    for (int i = 0; i < 24; i++) {
        int cc = atomic_load(&own_fx[i].cell), z = cc;
        if (cc > 0 && frame - own_fx[i].frame <= 180) continue;
        if (cc < 0 || !atomic_compare_exchange_strong(&own_fx[i].cell, &z, -1)) continue;
        strncpy(own_fx[i].key, key, sizeof own_fx[i].key - 1), own_fx[i].key[sizeof own_fx[i].key - 1] = 0;
        own_fx[i].frame = frame, own_fx[i].held = (uint8_t)held;
        atomic_store(&own_fx[i].cell, cell);
        return;
    }
}
static int own_take(int cell, const char *key, int held) {
    uint32_t frame = coop_sess_frame_no();
    for (int i = 0; i < 24; i++) {
        int cc = cell;
        if (atomic_load(&own_fx[i].cell) != cell || own_fx[i].held != held || frame - own_fx[i].frame > 180 || strcmp(own_fx[i].key, key)) continue;
        if (atomic_compare_exchange_strong(&own_fx[i].cell, &cc, 0)) return 1;
    }
    return 0;
}
// The key of an emit node (the string behind the tagged cell).
static int node_key(uint64_t cellp, char *out, size_t n) {
    uint64_t kc = cellp & ~3ull, kp = kc ? coop_rd_ptr(kc) : 0;
    memset(out, 0, n);
    if (!kp || !coop_rd(kp, out, n - 1) || !out[0]) return 0;
    for (char *q = out; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
    return out[0] != 0;
}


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
int coop_enemy_roll_on(void) { return 1; }   // (its heartbeat's COOP_CTR_HB_ROLL: coop_sess.c coop_sess_caps)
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
    int coop_enemy_spawn_synced(const char *nm);   // coop_enemy.c
    int coop_players_obj_sent_name(const char *nm);   // coop_players.c: a name the object mirror sends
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
    void coop_enemy_loot_note_auto(const char *nm, const float at[3], uint64_t cell);   // coop_enemy_loot.c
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
int coop_sky_on(void) { return 1; }   // (its heartbeat's COOP_CTR_HB_SKY: coop_sess.c coop_sess_caps)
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
        void coop_enemy_loot_note_auto(const char *nm, const float at[3], uint64_t cell);   // coop_enemy_loot.c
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
int coop_star_on(void) { return 1; }   // (its heartbeat's COOP_CTR_HB_STAR: coop_sess.c coop_sess_caps)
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
    { void coop_star_object(uint64_t o); coop_star_object(c->x[0]); }   // (coop_star.c)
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
    void coop_enemy_loot_note_drop(const char *nm, uint64_t dropper, const float at[3]);   // coop_enemy_loot.c
    coop_enemy_loot_note_drop(nm, 0, p);
    atomic_fetch_add(&n_star_noted, 1);
    rt_log("coop: star: this game makes %s at %.1f %.1f %.1f: noted, sent to the others by the object mirror (%u stars, %u noted, %u forced tries, %u rolls held)", nm, p[0], p[1], p[2],
           k + 1, atomic_load(&n_star_noted),
           atomic_load(&n_star_forced), atomic_load(&n_star_held));
}

// From en_copy_hook, at the function's entry. Always 0: the function runs.
int en_fx_hook(Cpu *c, uint64_t off) {
    switch (off) {
    case 0x25aafec: {   // a node's emit by key
        uint64_t node = c->x[0], inst = node > 0x10000 ? coop_rd_ptr(node + 8) : 0, own = inst ? coop_rd_ptr(inst + 8) : 0, actor = own ? coop_rd_ptr(own + 0x1f8) : 0;
        EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
        if (m && actor == tl_act_actor) {   // a copy's own node, in the action it runs: noted
            char k0[48];
            if (node_key(coop_rd_ptr(node + 0x30), k0, sizeof k0)) own_add((int)(m - en_map) + 1, k0, 0), atomic_fetch_add(&n_fx_own, 1);
            return 0;
        }
        if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return 0;
        if (m->take_ns && en_now() - m->take_ns < 1000000000ull) { char k1[48]; if (node_key(coop_rd_ptr(node + 0x30), k1, sizeof k1)) own_add((int)(m - en_map) + 1, k1, 0); }   // (just taken over: its own start of a key, en_fx_owned_late)
        uint64_t kc = coop_rd_ptr(node + 0x30) & ~3ull, kp = kc ? coop_rd_ptr(kc) : 0, ec = coop_rd_ptr(node + 0x40), sc = coop_rd_ptr(node + 0x48);
        MFx f;
        memset(&f, 0, sizeof f);
        if (!kp || !coop_rd(kp, f.key, sizeof f.key - 1) || !f.key[0]) return 0;
        for (char *q = f.key; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
        if (ec) coop_rd(ec, &f.elink, 1);
        if (sc) coop_rd(sc, &f.slink, 1);
        coop_lock_wait(&en_lock);
        int16_t ei = atomic_load(&m->en);
        if (ei >= 0 && en_tab[ei].used && f.key[0]) {
            f.id = en_tab[ei].id;
            en_send_all(ENM_FX, &f, sizeof f);
            if (atomic_fetch_add(&n_fx_sent, 1) < 40) rt_log("coop: en: fx: %s's graph starts '%s' (effect %u, sound %u): told to its copies", en_tab[ei].name, f.key, f.elink, f.slink);
        }
        plat_mutex_unlock(&en_lock);
        return 0;
    }
    case 0x25216a4: {   // a node's emit by key at a place
        // (the calc of the node whose vtable is main+0x37e5010 [read]: its actor as the one above's, [[[node+8]+8]+0x1f8]
        // (main+0x9a89c4); its key the string behind the cell at +0x30, its effect and sound flags behind +0x40 and
        // +0x48, as above; then, the flag behind +0x20 set, the effect is put at the vector behind +0x50 with the one
        // behind +0x58 (main+0x24382c4) and the sound at the first (main+0x2b859c); or, the flag behind +0x28 set, the
        // effect at the matrix behind [[+0x60]] (main+0x18fd7bc, with +0x58's vector) and the sound at its rows'
        // translations. Master Kohga's car, Vehicle_Appear_Car and Vehicle_Disappear_Car, is made by it: the census
        // found them made by each owner and never by the copy (moves-sp2 Kohga, 10 and 8 under A, 6 and 8 under B).)
        uint64_t node = c->x[0], inst = node > 0x10000 ? coop_rd_ptr(node + 8) : 0, own = inst ? coop_rd_ptr(inst + 8) : 0, actor = own ? coop_rd_ptr(own + 0x1f8) : 0;
        EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
        if (m && actor == tl_act_actor) {   // a copy's own node, in the action it runs: noted, as above
            char k0[48];
            if (node_key(coop_rd_ptr(node + 0x30), k0, sizeof k0)) own_add((int)(m - en_map) + 1, k0, 0), atomic_fetch_add(&n_fx_own, 1);
            return 0;
        }
        if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return 0;
        if (m->take_ns && en_now() - m->take_ns < 1000000000ull) { char k1[48]; if (node_key(coop_rd_ptr(node + 0x30), k1, sizeof k1)) own_add((int)(m - en_map) + 1, k1, 0); }   // (just taken over: its own start of a key, en_fx_owned_late)
        uint64_t kc = coop_rd_ptr(node + 0x30) & ~3ull, kp = kc ? coop_rd_ptr(kc) : 0, ec = coop_rd_ptr(node + 0x40), sc = coop_rd_ptr(node + 0x48);
        uint64_t pc = coop_rd_ptr(node + 0x20), mc = coop_rd_ptr(node + 0x28);
        MFxAt f;
        memset(&f, 0, sizeof f);
        if (!kp || !coop_rd(kp, f.f.key, sizeof f.f.key - 1) || !f.f.key[0]) return 0;
        for (char *q = f.f.key; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
        if (ec) coop_rd(ec, &f.f.elink, 1);
        if (sc) coop_rd(sc, &f.f.slink, 1);
        uint8_t pf = 0, mf = 0;
        if (pc) coop_rd(pc, &pf, 1);
        if (mc) coop_rd(mc, &mf, 1);
        uint64_t aux = coop_rd_ptr(node + 0x58) & ~3ull;
        if (pf) {
            uint64_t pp = coop_rd_ptr(node + 0x50) & ~3ull;
            if (pp && coop_rd(pp, f.pos, 12) && aux && coop_rd(aux, f.aux, 12)) f.at = 1;
        }
        if (mf) {   // (the node puts the matrix after the position: the last one stands)
            uint64_t mp = coop_rd_ptr(node + 0x60), mx = mp ? coop_rd_ptr(mp) : 0;
            if (mx && coop_rd(mx, f.mtx, sizeof f.mtx) && aux && coop_rd(aux, f.aux, 12)) f.at = 2;
        }
        coop_lock_wait(&en_lock);
        int16_t ei = atomic_load(&m->en);
        if (ei >= 0 && en_tab[ei].used) {
            f.f.id = en_tab[ei].id;
            en_send_all(ENM_FX, &f, sizeof f);
            if (atomic_fetch_add(&n_fx_sent, 1) < 40) rt_log("coop: en: fx: %s's graph starts '%s' (effect %u, sound %u) at a %s: told to its copies", en_tab[ei].name, f.f.key, f.f.elink, f.f.slink, f.at == 2 ? "matrix" : f.at ? "position" : "place it could not read");
        }
        plat_mutex_unlock(&en_lock);
        return 0;
    }
    case 0x24901b0: case 0x24902e0: {   // a held emit's node enters (key cell +0x40, flags +0x50 and +0x58), and leaves
        uint64_t node = c->x[0], inst = node > 0x10000 ? coop_rd_ptr(node + 8) : 0, own = inst ? coop_rd_ptr(inst + 8) : 0, actor = own ? coop_rd_ptr(own + 0x1f8) : 0;
        EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
        if (m && actor == tl_act_actor) {   // a copy's own node, in the action it runs: its start is noted, its stop is its own
            char k0[48];
            if (off == 0x24901b0 && node_key(coop_rd_ptr(node + 0x40), k0, sizeof k0)) {
                own_add((int)(m - en_map) + 1, k0, 1), atomic_fetch_add(&n_fx_own, 1);
                rt_log("coop: en: fx: the copy %llx's own node starts the held '%s': the stated one is not made again", (unsigned long long)actor, k0);
            }
            return 0;
        }
        if (m && off == 0x24902e0) own_held_leave((int)(m - en_map), node);   // (its own leave: no longer held, whoever runs it)
        if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return 0;
        if (off == 0x24901b0) own_held_enter((int)(m - en_map), actor, node);   // (this game's own node holds it now)
        uint64_t kc = coop_rd_ptr(node + 0x40) & ~3ull, kp = kc ? coop_rd_ptr(kc) : 0, ec = coop_rd_ptr(node + 0x50), sc = coop_rd_ptr(node + 0x58);
        MFx f;
        memset(&f, 0, sizeof f);
        if (!kp || !coop_rd(kp, f.key, sizeof f.key - 1) || !f.key[0]) return 0;
        for (char *q = f.key; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
        if (ec) coop_rd(ec, &f.elink, 1);
        if (sc) coop_rd(sc, &f.slink, 1);
        f.mode = off == 0x24901b0 ? 1 : 2;
        coop_lock_wait(&en_lock);
        int16_t ei = atomic_load(&m->en);
        if (ei >= 0 && en_tab[ei].used && f.key[0]) {
            f.id = en_tab[ei].id;
            en_send_all(ENM_FX, &f, sizeof f);
            if (atomic_fetch_add(&n_fx_sent, 1) < 40) rt_log("coop: en: fx: %s's graph %s the held '%s': told to its copies", en_tab[ei].name, f.mode == 1 ? "starts" : "stops", f.key);
        }
        plat_mutex_unlock(&en_lock);
        return 0;
    }
    case 0x21cdf44: {   // (x0 the weather manager, w1 the type, w2 reserve only, x3 the asking actor)
        uint64_t actor = c->x[3];
        EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
        if (m && atomic_load_explicit(&m->state, memory_order_relaxed) == EM_OWNED && !(c->x[2] & 1)) m->wx_type = (uint8_t)(1 + (c->x[1] & 0x7f)), m->wx_frame = coop_sess_frame_no();
        return 0;
    }
    case 0x1d71dfc: {   // (x0 the weapon's link, x1 the picker)
        uint64_t picker = c->x[1], link = c->x[0] > 0x10000 ? coop_rd_ptr(c->x[0]) : 0, ref = link ? coop_rd_ptr(link + 8) : 0, w = ref ? coop_rd_ptr(ref + 0x40) : 0;
        EnCell *m = picker > 0x10000 ? en_cell_of(picker) : NULL;
        MPick p;
        memset(&p, 0, sizeof p);
        if (!m || !w || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return 0;
        // (a weapon the object mirror knows goes by its name there; one placed on the map that nobody has moved is the
        // same actor at the same place in every game, and goes by its actor's name and where it lay)
        if (!coop_obj_ident(w, &p.obj_owner, &p.obj_id)) p.obj_owner = -1, p.obj_id = 0;
        coop_rd(w + COOP_ACTOR_POS, p.pos, 12);
        coop_actor_name(w, p.name, sizeof p.name);
        p.arg = (uint32_t)c->x[2];
        coop_lock_wait(&en_lock);
        int16_t ei = atomic_load(&m->en);
        if (ei >= 0 && en_tab[ei].used) {
            p.id = en_tab[ei].id;
            en_send_all(ENM_PICK, &p, sizeof p);
            if (atomic_fetch_add(&n_pick_sent, 1) < 20) rt_log("coop: en: pick: %s picks up %s (object %d/%u): told, so the other games' own lying one goes", en_tab[ei].name, p.name, p.obj_owner, p.obj_id);
        }
        plat_mutex_unlock(&en_lock);
        return 0;
    }
    }
    return 0;
}

// ---- The perfect dodge's permission (the Flurry Rush; boss-fights.md gap 5, the lead's item, 2026-11-25) ----------------
// A Link's perfect dodge, and the Flurry Rush after it, takes an enemy that holds the just-avoid permission: its AI's
// node ExecuteRequestJustAvoidPermission (vtable main+0x37a1780, enter main+0x24312b0, leave main+0x2431300) asks
// the game-balance manager [main+0x3a64670] for it as its attack comes (main+0x1b868a8(client, {client, 1}): the
// manager main+0x4f1a84, 9 granted) and gives it back as the node leaves (main+0x1b868d0 -> main+0xb6ff4c), the client
// being the enemy's game-balance client [comps+0x268] (main+0xbad058); the Player's QueryIsGetJustAvoidData (calc
// main+0x267ef68) reads its just-avoid data through main+0x1b86918 [read]. That is the limiter's kind-1 list, which
// only Sage and Ganondorf nodes ask for; an ordinary enemy's rush entry is filled by the limiter's own update from the
// attacker's playing animation and AttackParam, which a copy plays (facts/enemies.md 7.7, facts/player.md "Perfect
// dodge and flurry rush") [read]. So it is Ganondorf's: his copy's AI does not run, never held the permission, and a
// Link could not flurry-rush him in a game that does not run him [inference: that the kind-1 entry is what lets the
// rush start on him, from the read above]. The grant (main+0x4f2a48, the limiter's kind-1 list at manager+0x31a8) sets
// bit 1 of the client's word +0x34, the give back (main+0xb28590) clears it, and the client's own unregister
// (main+0xb282d0, from its teardown main+0xb28220) gives back a permission still held while that bit is set; a new grant
// also drops the entries whose actor handle ([client+0x18]+0x10 against the entry's serial) is stale, clearing their
// bit [read]. So the game that runs an enemy states that bit of its client as it reads it (EnState.gb bit 2,
// coop_enemy_copy.c), the game's own record of the permission held: no table of ours, nothing left held when the
// enemy dies or unloads, no address reused. The copy's game asks the same permission for its copy while the bit is
// set and gives it back when it clears (en_jav_copy); once a frame, at phase 0 (en_jav_sweep), an entry whose actor is
// still live but no copy here any more is given back through its live client, and one whose actor is gone (or another
// in its memory), or whose client no longer has the bit, is only freed: the game's teardown or eviction gave it back,
// and its client may be freed memory, so no call is made with it. The slow of the Flurry Rush is coverage2's
// (ENM_SLOW); its blows are hits as any (coop_enemy_hit.c). What an enemy does when a rush names it (its side of the
// rush) is not read (facts/enemies.md, open questions). Counted.
static _Atomic uint32_t n_jav_copy_ask, n_jav_copy_granted, n_jav_copy_give, n_jav_copy_freed;
int en_jav_held(uint64_t client) {   // (the owner's state: this game's enemy's client holds it now, by the game's own bit)
    uint32_t w = 0;
    return client && coop_rd(client + 0x34, &w, 4) && (w & 2);
}
// The copy's side, at its fx apply (its own thread): its owner holds it (want), so this copy asks it; else gives it back.
// Copies' pre-calcs run on several threads at once, so the table is taken under jav_lk: a place is reserved (1 asking,
// 3 giving back) before the game's call, which is made outside the lock (it takes the game-balance manager's own lock
// and calls into it: not to be made under ours), and settled after it (2 held, 0 free). An entry being asked or given
// back is never taken by another thread, so no permission is given back twice or left held.
static struct { uint64_t actor, client; uint32_t gen; int st; } jav_copy[32];
static PlatMutex jav_lk = PLAT_MUTEX_INIT;
static void jav_call(Cpu *c, uint64_t fn, uint64_t client) {
    _Alignas(16) uint64_t rec[2] = {client, 1};
    coop_guest_call(c, MOD_MAIN_BASE + fn, client, (uint64_t)(uintptr_t)rec, 0, 0);
}
static void jav_give_all(Cpu *c, const int *give, int ngive) {   // (reserved at 3, outside the lock; then freed)
    for (int q = 0; q < ngive; q++) {
        int i = give[q];
        jav_call(c, 0x1b868d0, jav_copy[i].client);
        atomic_fetch_add(&n_jav_copy_give, 1);
        plat_mutex_lock(&jav_lk);
        jav_copy[i].st = 0, jav_copy[i].actor = 0;
        plat_mutex_unlock(&jav_lk);
    }
}
// Phase 0, every frame (coop_enemy.c coop_enemy_phase0, before en_lock): the held entries checked (above).
void en_jav_sweep(Cpu *c) {
    int give[32], ngive = 0;
    plat_mutex_lock(&jav_lk);
    for (int i = 0; i < 32; i++) {
        if (jav_copy[i].st != 2) continue;
        uint64_t a = jav_copy[i].actor;
        int alive = en_alive(a, jav_copy[i].gen);
        uint64_t cl = alive ? coop_rd_ptr(en_comps(a) + 0x268) : 0;
        if (!alive || cl != jav_copy[i].client || !en_jav_held(cl)) { jav_copy[i].st = 0, jav_copy[i].actor = 0, atomic_fetch_add(&n_jav_copy_freed, 1); continue; }
        EnCell *m = en_cell_of(a);
        if (!m || atomic_load(&m->state) != EM_COPY) jav_copy[i].st = 3, give[ngive++] = i;
    }
    plat_mutex_unlock(&jav_lk);
    jav_give_all(c, give, ngive);
}
static void en_jav_copy(Cpu *c, uint64_t actor, int want) {
    int give[1], ngive = 0;
    plat_mutex_lock(&jav_lk);
    int at = -1, fr0 = -1;
    uint32_t ag = 0;
    coop_rd(actor + 0x10, &ag, 4);
    for (int i = 0; i < 32 && at < 0; i++) {
        if (jav_copy[i].st && jav_copy[i].actor == actor && jav_copy[i].gen == ag) at = i;   // (its number too: PLAN.md A9; one of a gone actor is freed by en_jav_sweep)
        else if (!jav_copy[i].st && fr0 < 0) fr0 = i;
    }
    int ask = -1;
    if (!want && at >= 0 && jav_copy[at].st == 2) jav_copy[at].st = 3, give[ngive++] = at;
    else if (want && at < 0 && fr0 >= 0) jav_copy[fr0].st = 1, jav_copy[fr0].actor = actor, jav_copy[fr0].gen = ag, ask = fr0;
    plat_mutex_unlock(&jav_lk);
    jav_give_all(c, give, ngive);   // (this copy's own actor: live, its client its own)
    if (ask < 0) return;
    uint64_t cl = coop_rd_ptr(en_comps(actor) + 0x268);
    int ok = 0;
    if (cl && !en_jav_held(cl)) {   // (as the node's enter: not while its +0x34 bit 1 is set)
        _Alignas(16) uint64_t rec[2] = {cl, 1};
        atomic_fetch_add(&n_jav_copy_ask, 1);
        ok = (int)(coop_guest_call(c, MOD_MAIN_BASE + 0x1b868a8, cl, (uint64_t)(uintptr_t)rec, 0, 0) & 1);
    }
    uint32_t gen = 0;
    coop_rd(actor + 0x10, &gen, 4);
    plat_mutex_lock(&jav_lk);
    if (ok) jav_copy[ask].client = cl, jav_copy[ask].gen = gen, jav_copy[ask].st = 2;
    else jav_copy[ask].st = 0, jav_copy[ask].actor = 0;
    plat_mutex_unlock(&jav_lk);
    if (!ok) return;
    uint32_t k = atomic_fetch_add(&n_jav_copy_granted, 1);
    if (k < 20 || (k & 255) == 0)
        rt_log("coop: en: just-avoid: the copy %llx holds its owner's perfect-dodge permission here (asked %u, granted %u, given back %u, freed after the game gave it back %u)", (unsigned long long)actor,
               atomic_load(&n_jav_copy_ask), k + 1, atomic_load(&n_jav_copy_give), atomic_load(&n_jav_copy_freed));
}
// A message of this file's (from en_copy_msg). 1: it was one.
int en_fx_msg(const CoopCtrMsg *m) {
    uint64_t me = coop_ctr_me();
    { int coop_linkfx_msg(int from, int type, const void *d, int len); if (coop_linkfx_msg(m->from_id, m->type, m->d, m->len)) return 1; }   // coop_players.c: a Link's effects, for its stand-in
    { int coop_physfx_msg(const CoopCtrMsg *m); if (coop_physfx_msg(m)) return 1; }
    { int coop_korok_msg(const CoopCtrMsg *m); if (coop_korok_msg(m)) return 1; }
    { int coop_gone_msg(const CoopCtrMsg *m); if (coop_gone_msg(m)) return 1; }   // coop_players.c: the session's destroys, in a burst
    { int coop_sage_msg(const CoopCtrMsg *m); if (coop_sage_msg(m)) return 1; }
    { int coop_star_msg(const CoopCtrMsg *m); if (coop_star_msg(m)) return 1; }   // coop_star.c: a landed star or its fragment
    if (asb_msg(m)) return 1;   // (below: an owner's AS slot frame stepping back, for its copy)
    { int en_holdkid_msg(const CoopCtrMsg *m); if (en_holdkid_msg(m)) return 1; }   // coop_enemy_rel.c: an owner's holder child, for its copy
    { int en_zstuck_msg(const CoopCtrMsg *m); if (en_zstuck_msg(m)) return 1; }   // coop_enemy_zstuck.c: a Gibdo's stuck item, for its copy
    { int en_testshot_msg(const CoopCtrMsg *m); if (en_testshot_msg(m)) return 1; }   // coop_enemy_act.c: a tour step's pictures in both games (test only)
    if (rag_msg(m)) return 1;   // (below: an enemy's RagdollReaction slot, for its copy)   // coop_sage.c: another player's Sages, for their copies here   // coop_korok.c: a hidden Korok found in another game   // coop_enemy_physfx.c: an enemy's physics and contact effects, for its copy
    if (m->type == ENM_FX) {
        const MFx *f = (const MFx *)m->d;
        const MFxAt *fa = m->len == (int)sizeof(MFxAt) ? (const MFxAt *)m->d : NULL;   // (the placing node's)
        if ((m->len != (int)sizeof *f && !fa) || !memchr(f->key, 0, sizeof f->key)) return 1;
        for (int i = 0; i < EN_N; i++) {
            if (!en_tab[i].used || !enid_eq(en_tab[i].id, f->id) || en_tab[i].cell < 0) continue;
            // (also from the game this one has just offered the enemy to: at a change of owner the new owner's first
            // emits came before its claim, while this game still counted itself the owner, and were dropped; queued, they
            // are made once this game's actor is the copy, within their second. The King Gleeok's ice beam start, its
            // pre-burst and its voice were missing in game A just after A gave the Gleeok away, build/moves-gleeok2 at
            // 8299: the census's "made in game B only")
            int to_new_owner = en_tab[i].owner == me && en_tab[i].offered && (en_tab[i].offer_to == m->from || !en_tab[i].offer_to);   // (offer_to 0: offered to any game, a pause's hand-over)
            // (and from the game this one has just taken it from: its graph's last emits, en_fx_owned_late)
            int late = en_tab[i].owner == me && !to_new_owner && !f->mode && en_tab[i].take_ns && en_now() - en_tab[i].take_ns < FX_LATE_NS && en_tab[i].take_from == en_peer_id(m->from);
            if (en_tab[i].owner == me && !to_new_owner && !late) continue;
            if (to_new_owner) { static _Atomic int said_no; if (atomic_fetch_add(&said_no, 1) < 40) rt_log("coop: en: fx: '%.47s' from player %d, offered %s: kept for the copy this game's actor is about to be", f->key, en_peer_id(m->from), en_tab[i].name); }
            for (int k = 0; k < FXQ; k++) {
                int z = 0;
                if (!atomic_compare_exchange_strong(&fxq[k].cell, &z, -1)) continue;
                fxq[k].elink = f->elink, fxq[k].slink = f->slink, fxq[k].mode = f->mode, fxq[k].frame = coop_sess_frame_no();
                fxq[k].late = (uint8_t)late;
                if (late) {
                    static _Atomic int said_l;
                    atomic_store(&fx_late_until, coop_sess_frame_no() + 70);
                    if (atomic_fetch_add(&said_l, 1) < 40) rt_log("coop: en: fx: '%.47s' from player %d, %s's owner until now: kept for this game's own (%u made so far, %u its own graph's)", f->key, en_peer_id(m->from), en_tab[i].name, atomic_load(&n_fx_late), atomic_load(&n_fx_late_own));
                }
                memcpy(fxq[k].key, f->key, sizeof f->key);
                fxq[k].at = fa && fa->at <= 2 && !f->mode ? fa->at : 0;
                for (int j = 0; j < 12 && fxq[k].at; j++) if (!isfinite(fxq[k].at == 2 ? fa->mtx[j] : fa->pos[j % 3]) || !isfinite(fa->aux[j % 3])) fxq[k].at = 0;   // (a place that is none: made at the copy)
                if (fxq[k].at) memcpy(fxq[k].pos, fa->pos, sizeof fa->pos), memcpy(fxq[k].aux, fa->aux, sizeof fa->aux), memcpy(fxq[k].mtx, fa->mtx, sizeof fa->mtx);
                atomic_store(&fxq[k].cell, en_tab[i].cell + 1);
                break;
            }
        }
        return 1;
    }
    if (m->type == ENM_PICK) {
        const MPick *p = (const MPick *)m->d;
        if (m->len != (int)sizeof *p || !memchr(p->name, 0, sizeof p->name)) return 1;
        // Only from the game that runs that enemy, and only a weapon: the message deleted the first actor of any name
        // near any place, whoever sent it (an NPC, a stand-in, this Link; code review, 2026-11-17).
        if (strncmp(p->name, "Weapon_", 7) || !isfinite(p->pos[0]) || !isfinite(p->pos[1]) || !isfinite(p->pos[2])) return 1;
        int owned_by_sender = 0, cell = -1;
        for (int i = 0; i < EN_N && !owned_by_sender; i++)
            if ((owned_by_sender = en_tab[i].used && enid_eq(en_tab[i].id, p->id) && en_tab[i].owner == m->from)) cell = en_tab[i].cell;
        if (!owned_by_sender) return 1;
        // The copy is given the weapon at its gear follow's first look, not its third (coop_enemy_copy.c): its owner's
        // enemy holds it for sure. In the step 4a run a Bokoblin knocked down dropped its sword, picked it up again, and
        // B's copy got it 2 s after, at the checker's limit (check.txt's one FAIL): the three looks and the create.
        if (cell >= 0) atomic_store(&en_map[cell].eq_pick_frame, coop_sess_frame_no() | 1);
        for (int k = 0; k < 8; k++) {
            if (atomic_load(&pickq[k].frame)) continue;
            pickq[k].owner = p->obj_owner, pickq[k].id = p->obj_id, memcpy(pickq[k].pos, p->pos, 12), memcpy(pickq[k].name, p->name, sizeof p->name);
            pickq[k].eid = p->id, pickq[k].from = m->from, pickq[k].arg = p->arg;   // (by its id: its cell is found when the pick is done, as a cell may be bound again meanwhile)
            atomic_store(&pickq[k].frame, coop_sess_frame_no() | 1);
            break;
        }
        return 1;
    }
    return 0;
}

// The copy's pre-calc: the emits stated for it, its owner's swift-attack bit, and its owner's weather request. For a
// copy whose family's actions replace the emits (coop_enemy_act.c en_act_replaces, letter `f`, PLAN.md step 5) the
// stated emits, one-shot and held, are not made: each is logged and let go of. The swift bit and the weather stay.
// An effect user's readiness as searchAndEmit reads it (main+0x340980, its wrappers main+0xa98cf8 and main+0xa98d00):
// the guard main+0x4db630 refuses an emit while the byte +0x20 of the user's current buffer ([user+0x48 + 8 * (bit 0 of
// user+0x18)]) is 0, and searchAndEmit makes none while its user resource ([[[user+0x58]+0x18]+0x20 + 8 * index]) has
// +0xb0 at 0 [read]. -1: not read. A copy of an Ice Lizalfos played its owner's HornAttackSharp_A and _B and drew none
// of the key the ELink2 data ties to them (Horn_Attack_Ice, an action trigger of the slot AS[0], frames 12 to 28 and
// 38 to 50), nor a Molduga copy its swim, jump and land dust (the tester's plays, 2026-11-22; PLAN.md); which input of
// the copy's user is missing is not read, and these lines, with the replay's handle, place it.
static void xl_state(uint64_t eu, int *guard, int *res) {
    *guard = *res = -1;
    if (eu < 0x10000) return;
    uint32_t w18 = 0, ix = 0;
    uint8_t b = 0;
    if (coop_rd(eu + 0x18, &w18, 4)) { uint64_t g = coop_rd_ptr(eu + 0x48 + (uint64_t)(w18 & 1) * 8); if (g > 0x10000 && coop_rd(g + 0x20, &b, 1)) *guard = b; }
    uint64_t r58 = coop_rd_ptr(eu + 0x58), r = r58 > 0x10000 ? coop_rd_ptr(r58 + 0x18) : 0;
    if (r > 0x10000 && coop_rd(r + 0x18, &ix, 4)) { uint64_t ur = coop_rd_ptr(r + 0x20 + (ix > 1 ? 0 : (uint64_t)ix) * 8); if (ur > 0x10000 && coop_rd(ur + 0xb0, &b, 1)) *res = b; }
}
// An XLink user's action slots as its trigger pass holds them (Ghidra: the AS poll main+0x2b7ffcc reads each AS slot's
// command and frame and gives a changed name to main+0x2b7b308, an unchanged one's frame to main+0x2b7b374, on the
// effect user [xl+0x70] and the sound user [xl+0x78]; the record is [[U+0xb8 (+8 when U+0xb0 is 1)]+0x38][slot],
// main+0x288df0 puts the action matched in the user's own list at +0x30, 0 when the name is none of its actions, and
// the frame at +0x24; U+0xc8 is a mask of the slots whose action has triggers, main+0x2546ac). Written as
// "mask m: k:a/f ...", a slot's a 1 when it holds an action of the user's, f its frame, for the slots up to 12.
static void xl_slots(uint64_t U, char *out, size_t cap) {
    uint32_t ix = 0, cnt = 0, mask = 0;
    snprintf(out, cap, "-");
    if (U < 0x10000 || !coop_rd(U + 0xb0, &ix, 4) || !coop_rd(U + 0xc8, &mask, 4)) return;
    uint64_t cur = coop_rd_ptr(U + 0xb8 + (ix == 1 ? 8 : 0)), arr = cur > 0x10000 ? coop_rd_ptr(cur + 0x38) : 0;
    if (!arr || !coop_rd(cur + 0x30, &cnt, 4)) return;
    size_t o = (size_t)snprintf(out, cap, "mask %x n %u:", mask, cnt);
    for (uint32_t k = 0; k < cnt && k < 12 && o < cap; k++) {
        uint64_t rec = coop_rd_ptr(arr + 8ull * k), act = rec > 0x10000 ? coop_rd_ptr(rec + 0x30) : 0;
        int32_t fr = -1;
        if (rec > 0x10000) coop_rd(rec + 0x24, &fr, 4);
        uint32_t crc = 0;   // (the CRC32 of the name it was last given, main+0x288df0's +0x20)
        if (rec > 0x10000) coop_rd(rec + 0x20, &crc, 4);
        o += (size_t)snprintf(out + o, cap - o, " %u:%d/%d/%08x", k, act > 0x10000, fr, crc);
    }
}
// (whether an XLink user holds an action of its own in any slot this frame: xl_slots' "a", counted per frame)
static int xl_holds(uint64_t U) {
    uint32_t ix = 0, cnt = 0;
    if (U < 0x10000 || !coop_rd(U + 0xb0, &ix, 4)) return 0;
    uint64_t cur = coop_rd_ptr(U + 0xb8 + (ix == 1 ? 8 : 0)), arr = cur > 0x10000 ? coop_rd_ptr(cur + 0x38) : 0;
    if (!arr || !coop_rd(cur + 0x30, &cnt, 4)) return 0;
    for (uint32_t k = 0; k < cnt && k < 24; k++) { uint64_t rec = coop_rd_ptr(arr + 8ull * k); if (rec > 0x10000 && coop_rd_ptr(rec + 0x30) > 0x10000) return 1; }
    return 0;
}
static uint32_t hold_fr[4096], hold_e[4096], hold_s[4096];
static uint32_t horn_n[4096], horn_e[4096], horn_s[4096];   // (per cell: frames its AS slot 0 is named HornAttackSharp*, and of those, frames its effect / sound user's records hold that name's CRC)
static uint32_t name_crc(const char *p) {   // (CRC32 as main+0x288df0 takes it: reflected 0x04c11db7, start ~0, end ~)
    uint32_t c = 0xffffffffu;
    for (; *p; p++) { c ^= (uint8_t)*p; for (int k = 0; k < 8; k++) c = c & 1 ? (c >> 1) ^ 0xedb88320u : c >> 1; }
    return ~c;
}
static int xl_has_crc(uint64_t U, uint32_t crc) {
    uint32_t ix = 0, cnt = 0;
    if (U < 0x10000 || !coop_rd(U + 0xb0, &ix, 4)) return 0;
    uint64_t cur = coop_rd_ptr(U + 0xb8 + (ix == 1 ? 8 : 0)), arr = cur > 0x10000 ? coop_rd_ptr(cur + 0x38) : 0;
    if (!arr || !coop_rd(cur + 0x30, &cnt, 4)) return 0;
    for (uint32_t k = 0; k < cnt && k < 24; k++) { uint64_t rec = coop_rd_ptr(arr + 8ull * k); uint32_t c = 0; if (rec > 0x10000 && coop_rd(rec + 0x20, &c, 4) && c == crc) return 1; }
    return 0;
}   // (per cell since its last foot line: frames, frames its effect user held an action, its sound user)
// Its foot component, once in 2 s a cell, owner and copy alike: FootStep and Footprint are made only by the update of
// [comps+0x468] (main+0x3291a0, from the component dispatch main+0x194fd7c), which decides a step by its own foot test,
// not by a clip event, and a copy made none of either in the recorder's run (PLAN.md, the Ice Lizalfos's ice trail).
// The fields that update reads first: +0xb8 (0: it returns at once), +0xb9 (set each frame, a step counts only while
// set), +0x9c and +0xa8 (its times), and the word whose nonzero makes it return, [[F+0x18]+0x228]+0x68 then +200.
// The foot test's controller cc = [[comps+0x50]+0x20] (its +0x189 bit 2 sends the foot test away, main+0x3299a4) and
// the contact holder [K+0x30] (K = [[cc+0x10]+8]) whose contact data the controller step main+0x240440 copies into K's
// contact block [K+0x20], and from which its move state is chosen: it zeroes that data while the holder's +0x188 is 0
// and copies it only when its +0x190 or +0x191 and its +0x19c bit 5 are set [read]. Said for the Moblins taken back from
// a held copy that fell through their floor (build/floor-skips1: +0x189 0x70 standing, 0x24 on the copy, 0x30 then 0x20
// after the take): cc's vtable as a main+ offset names its class, and whether the holder is cc itself is printed.
// Log only.
int en_fx_cc_dump(uint64_t actor, char *out, int n) {
    uint64_t ph = coop_rd_ptr(en_comps(actor) + 0x50), cc = ph > 0x10000 ? coop_rd_ptr(ph + 0x20) : 0;
    uint64_t vt = cc > 0x10000 ? coop_rd_ptr(cc) : 0, cct = cc > 0x10000 ? coop_rd_ptr(cc + 0x10) : 0;
    uint64_t k = cct > 0x10000 ? coop_rd_ptr(cct + 8) : 0, h = k > 0x10000 ? coop_rd_ptr(k + 0x30) : 0;
    uint64_t hvt = h > 0x10000 ? coop_rd_ptr(h) : 0;
    uint8_t cb[10], hb[10];
    uint16_t c19c = 0, h19c = 0;
    memset(cb, 0xff, sizeof cb), memset(hb, 0xff, sizeof hb);
    if (cc > 0x10000) coop_rd(cc + 0x188, cb, sizeof cb), coop_rd(cc + 0x19c, &c19c, 2);
    if (h > 0x10000) coop_rd(h + 0x188, hb, sizeof hb), coop_rd(h + 0x19c, &h19c, 2);
    unsigned long long vo = vt > MOD_MAIN_BASE && vt - MOD_MAIN_BASE < 0x4000000 ? (unsigned long long)(vt - MOD_MAIN_BASE) : 0;
    unsigned long long ho = hvt > MOD_MAIN_BASE && hvt - MOD_MAIN_BASE < 0x4000000 ? (unsigned long long)(hvt - MOD_MAIN_BASE) : 0;
    return snprintf(out, (size_t)n,
                    "cc %llx vtable main+0x%llx +0x188.. %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x +0x19c %04x; K %llx, its +0x30 %llx%s vtable main+0x%llx +0x188.. %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x +0x19c %04x",
                    (unsigned long long)cc, vo, cb[0], cb[1], cb[2], cb[3], cb[4], cb[5], cb[6], cb[7], cb[8], cb[9], c19c, (unsigned long long)k, (unsigned long long)h,
                    h && h == cc ? " (cc itself)" : "", ho, hb[0], hb[1], hb[2], hb[3], hb[4], hb[5], hb[6], hb[7], hb[8], hb[9], h19c);
}
static void foot_say(uint64_t actor, int cell, const char *role) {
    static uint32_t said_at[4096];
    static _Atomic int n;
    uint32_t f = coop_sess_frame_no();
    if (said_at[cell] && f - said_at[cell] < 120) return;
    said_at[cell] = f | 1;
    uint64_t F = coop_rd_ptr(en_comps(actor) + 0x468);
    uint8_t b8 = 0xff, b9 = 0xff;
    float t9c = NAN, ta8 = NAN;
    int32_t w200 = -1;
    if (F > 0x10000) {
        coop_rd(F + 0xb8, &b8, 1), coop_rd(F + 0xb9, &b9, 1), coop_rd(F + 0x9c, &t9c, 4), coop_rd(F + 0xa8, &ta8, 4);
        uint64_t p = coop_rd_ptr(F + 0x18), q = p > 0x10000 ? coop_rd_ptr(p + 0x228) : 0, r = q > 0x10000 ? coop_rd_ptr(q + 0x68) : 0;
        if (r > 0x10000) coop_rd(r + 200, &w200, 4);
    }
    char nm[48], sl[2][300];
    uint64_t xl = coop_rd_ptr(en_comps(actor) + 0x68);
    for (int u = 0; u < 2; u++) xl_slots(xl ? coop_rd_ptr(xl + 0x70 + 8ull * u) : 0, sl[u], sizeof sl[u]);
    // (the controller the foot test reads, by its own path: cc = [[comps+0x50]+0x20], its +0x189; K = [[cc+0x10]+8];
    // the machine [K+0x40]: its index +0x50, its +0x58 byte, and the type (+8) of each of its three state objects from
    // +0x38. The foot test counts air time while the current object's type is 1; a copy's index matched its owner's
    // and still read air in build/survey-foot1)
    uint64_t ph = coop_rd_ptr(en_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
    uint64_t k = cct ? coop_rd_ptr(cct + 8) : 0, sm = k ? coop_rd_ptr(k + 0x40) : 0;
    uint32_t six = 9;
    int32_t ty[3] = {-1, -1, -1};
    uint8_t b58 = 0xff, b189 = 0xff;
    if (cc) coop_rd(cc + 0x189, &b189, 1);
    if (sm) {
        coop_rd(sm + 0x50, &six, 4), coop_rd(sm + 0x58, &b58, 1);
        for (int j = 0; j < 3; j++) { uint64_t so = coop_rd_ptr(sm + 0x38 + 8ull * j); if (so > 0x10000) coop_rd(so + 8, &ty[j], 4); }
    }
    // (the foot test's window inputs, per AS slot 0 to 2: [[AS+0x20] + 0x48 k] its frame +0xfc, byte +200 (bit 4: the
    // window test skipped), its event set +0x60 and that set's counts +0xa0 and +0x20 (main+0x3291a0's foot loop))
    char ws[160];
    {
        uint64_t ac = coop_rd_ptr(en_comps(actor) + 0x40), a1 = ac ? coop_rd_ptr(ac + 0x18) : 0, AS = a1 ? coop_rd_ptr(a1 + 0x18) : 0, tb = AS ? coop_rd_ptr(AS + 0x20) : 0;
        int32_t nsl = 0;
        size_t o = (size_t)snprintf(ws, sizeof ws, "-");
        if (tb && coop_rd(AS + 0x18, &nsl, 4)) {
            o = (size_t)snprintf(ws, sizeof ws, "n %d:", nsl);
            for (int k = 0; k < 3 && k < nsl && o < sizeof ws; k++) {
                uint64_t so = coop_rd_ptr(tb + 0x48ull * (uint64_t)k), ev = so ? coop_rd_ptr(so + 0x60) : 0;
                float fr = NAN;
                uint8_t f200 = 0xff;
                int32_t na0 = -1, n20 = -1;
                if (so) coop_rd(so + 0xfc, &fr, 4), coop_rd(so + 200, &f200, 1);
                if (ev) coop_rd(ev + 0xa0, &na0, 4), coop_rd(ev + 0x20, &n20, 4);
                o += (size_t)snprintf(ws + o, sizeof ws - o, " %d:%.1f/%02x/%d/%d", k, fr, f200, na0, n20);
            }
        }
    }
    // (its feet, the step's own edge [Ghidra main+0x3291a0]: the records [F+0x30] (count F+0x28), each +0x70 flags (bit 1
    // down; a step is a change of the down bit the frame computes), +0x74 the component time of its last change, and
    // +0x98..+0xa0 the place the foot-height path wrote this frame (NaN first: still NaN, that path did not run))
    char fs[200];
    {
        int32_t nf = 0;
        size_t o = (size_t)snprintf(fs, sizeof fs, "-");
        uint64_t fa = F > 0x10000 ? coop_rd_ptr(F + 0x30) : 0;
        if (fa && coop_rd(F + 0x28, &nf, 4)) {
            o = (size_t)snprintf(fs, sizeof fs, "n %d:", nf);
            for (int k = 0; k < nf && k < 4 && o < sizeof fs; k++) {
                uint64_t r = coop_rd_ptr(fa + 8ull * (uint64_t)k);
                uint32_t fl = 0;
                float t74 = NAN, pp[3] = {NAN, NAN, NAN};
                if (r) coop_rd(r + 0x70, &fl, 4), coop_rd(r + 0x74, &t74, 4), coop_rd(r + 0x98, pp, 12);
                o += (size_t)snprintf(fs + o, sizeof fs - o, " %d:%x/%.1f/%.2f,%.2f,%.2f", k, fl, t74, pp[0], pp[1], pp[2]);
            }
        }
    }
    // (the trigger pass's own gates per user [Ghidra main+0x390670]: it skips a user whose +0x18 has bit 1, or whose
    // +0x1c is not 0 without +0x18 bit 2, and needs +0x8c of the manager its +0x18 bit 0x800 picks ([main+0x395fb70]
    // with it, [main+0x3965640] without). A copy's sound user passed it in build/survey-foot1 and -foot5 (558 of 837
    // sounds) and its effect user made none (0 of 13))
    char ug[96];
    {
        uint32_t w[2][2] = {{0, 0}, {0, 0}};
        for (int u = 0; u < 2; u++) { uint64_t U = xl ? coop_rd_ptr(xl + 0x70 + 8ull * u) : 0; if (U > 0x10000) coop_rd(U + 0x18, w[u], 8); }
        uint64_t m1 = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x395fb70)), m0 = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x3965640));
        uint8_t g1 = 0xff, g0 = 0xff;
        if (m1 > 0x10000) coop_rd(m1 + 0x8c, &g1, 1);
        if (m0 > 0x10000) coop_rd(m0 + 0x8c, &g0, 1);
        snprintf(ug, sizeof ug, "effect %x/%x sound %x/%x managers +0x8c %d %d", w[0][0], w[0][1], w[1][0], w[1][1], g0, g1);
    }
    int en_act_cct_phases(void), en_act_cct_phase_any(void);   // coop_enemy_act.c
    char cd[400];
    en_fx_cc_dump(actor, cd, sizeof cd);
    if (atomic_fetch_add(&n, 1) < 3000) rt_log("coop: en: fx: foot: %s %llx (%s): component %llx +0xb8 %d +0xb9 %d +0x9c %.3f +0xa8 %.3f early-return word %d; controller %llx +0x189 %02x, machine %llx index %u +0x58 %d types %d %d %d (copies' writes asked so far %d, job phase hooks %d); AS slots (frame/+200/events +0xa0/+0x20) %s; feet (flags/last change/place) %s; users' +0x18/+0x1c %s; frames holding an action since the last line: effect user %u, sound user %u of %u; frames its AS slot 0 is named HornAttackSharp* %u, its effect user given that name %u, its sound user %u; effect user slots %s; sound user slots %s; contact: %s",
                                                 coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, role, (unsigned long long)F, b8, b9, t9c, ta8, w200,
                                                 (unsigned long long)cc, b189, (unsigned long long)sm, six, b58, ty[0], ty[1], ty[2], en_act_cct_phases(), en_act_cct_phase_any(), ws, fs, ug, hold_e[cell], hold_s[cell], hold_fr[cell], horn_n[cell], horn_e[cell], horn_s[cell], sl[0], sl[1], cd);
    hold_e[cell] = hold_s[cell] = hold_fr[cell] = horn_n[cell] = horn_e[cell] = horn_s[cell] = 0;
}
static void xl_say(uint64_t actor, EnCell *m, const char *role) {   // (once in 30 s a cell: its effect and sound users' readiness; and its foot line; only under TOTK_COOP_DEBUG=1, about 700 characters an enemy every 2 s)
    if (!coop_debug()) return;
    static uint32_t said_at[4096];
    int cell = (int)(m - en_map) & 4095;
    uint32_t f = coop_sess_frame_no();
    {   // (the per-frame count the foot line reports: build/survey-fx3 read a copy's effect user holding no action in any sampled line)
        uint64_t xq = coop_rd_ptr(en_comps(actor) + 0x68);
        hold_fr[cell]++;
        if (xq && xl_holds(coop_rd_ptr(xq + 0x70))) hold_e[cell]++;
        if (xq && xl_holds(coop_rd_ptr(xq + 0x78))) hold_s[cell]++;
        // (its AS slot 0's name as the AS poll main+0x2b7ffcc reads it, main+0x2ad40c: [[AS+0x20]]+0x10)
        uint64_t ac = coop_rd_ptr(en_comps(actor) + 0x40), a1 = ac ? coop_rd_ptr(ac + 0x18) : 0, AS = a1 ? coop_rd_ptr(a1 + 0x18) : 0;
        uint64_t s0 = AS ? coop_rd_ptr(coop_rd_ptr(AS + 0x20)) : 0, np = s0 ? coop_rd_ptr(s0 + 0x10) : 0;
        char nm0[40] = "";
        if (np) coop_rd(np, nm0, sizeof nm0 - 1);
        nm0[sizeof nm0 - 1] = 0;
        if (!strncmp(nm0, "HornAttackSharp", 15)) {
            uint32_t crc = name_crc(nm0);
            horn_n[cell]++;
            if (xq && xl_has_crc(coop_rd_ptr(xq + 0x70), crc)) horn_e[cell]++;
            if (xq && xl_has_crc(coop_rd_ptr(xq + 0x78), crc)) horn_s[cell]++;
        }
    }
    foot_say(actor, cell, role);
    if (said_at[cell] && f - said_at[cell] < 1800) return;
    said_at[cell] = f | 1;
    uint64_t xl = coop_rd_ptr(en_comps(actor) + 0x68), eu = xl ? coop_rd_ptr(xl + 0x70) : 0, su = xl ? coop_rd_ptr(xl + 0x78) : 0;
    int eg, er, sg, sr;
    xl_state(eu, &eg, &er), xl_state(su, &sg, &sr);
    char nm[48];
    static _Atomic int n;
    if (atomic_fetch_add(&n, 1) < 200) rt_log("coop: en: fx: users: %s %llx (%s): effect user %llx guard %d resource %d; sound user %llx guard %d resource %d",
                                                coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, role, (unsigned long long)eu, eg, er, (unsigned long long)su, sg, sr);
}
static void actxl_send(uint64_t actor, EnCell *m);   // (below, "A copy's Skl and Act slots")
static void matph_send(uint64_t actor, EnCell *m);   // (below, "A copy's material animations")
static void rag_send(uint64_t actor, EnCell *m);     // (below, "A copy's RagdollReaction slot")
static void asb_send(uint64_t actor, EnCell *m);     // (below, "An owner's AS slot frame stepping back")
static void asb_take(EnCell *m, uint8_t n[4]);       // (the same: how many step backs its owner told per slot)
static void xlreq_send(uint64_t actor, EnCell *m);   // (below, "A copy's request slots")
void en_fx_owned(uint64_t actor, EnCell *m) {
    void en_holdkid_owned(uint64_t actor, EnCell *m);   // coop_enemy_rel.c: its holder children made by its graph, told
    en_holdkid_owned(actor, m);
    void en_zstuck_owned(uint64_t actor, EnCell *m);   // coop_enemy_zstuck.c: a Gibdo's stuck items, told
    en_zstuck_owned(actor, m);
    xl_say(actor, m, "run here"), actxl_send(actor, m), rag_send(actor, m), asb_send(actor, m), xlreq_send(actor, m), matph_send(actor, m);
}   // (en_copy_precalc: the same line for an enemy run here)
// A copy's XLink users given its AS slots' commands and frames as an owner's are, by the game's own poll. The poll
// object (the class whose setup is main+0x2b7f83c and whose calc is main+0x2b7fec8) reads each AS slot's command name
// ([[AS+0x20] + 0x48 k] + 0x10, main+0x2ad40c) and frame, and gives a changed name to the effect and sound users
// (main+0x2b7b308) and an unchanged one's frame (main+0x2b7b374); there the users' action triggers start and end their
// effects (main+0x288df0). Its calc runs with the actor's AI, which a copy does not run, so a copy's users kept the names
// the AI had last given them (Run, AttackIce) while its clip played its owner's commands: an Ice Lizalfos copy played
// HornAttackSharp_A for 289 frames and its effect user held no action in 7,442 frames, its owner's in 698, and made no
// Horn_Attack_Ice (build/survey-fx5, -fx6; PLAN.md, "The copies' action-trigger effects"). The poll object is the AI
// action holder's listener: the setup writes poll + 0x10 at the holder's +0x58, the holder being main+0x2af5190(actor),
// [[[comps+0x48]+0x28]+8 + 8 [[comps+0x48]+0x10]]+0x18. Its AS part, main+0x2b7ffcc, is called once a frame for a copy;
// its Act part (the AI's own slots) is not.
// Each way out is counted (the lead's rule for a fix's second run), and the count line gives them.
// When the poll object is not found (a copy whose AI never set it up, the likely case: build/survey-fx8 saw no call),
// the poll's AS part is made here as main+0x2b7ffcc makes it [read]: for each AS slot k its command name (the slot
// object's +0x10, main+0x2ad40c) and its frame (+0xf8, main+0x2934a74, as an unsigned), given to main+0x2b7b308
// (xl, name, frame, index) when the name changed since the last frame, else main+0x2b7b374 (xl, frame, index). The
// index is the users' record whose slot definition (record +0x18, {name, first action, last action}, as main+0x288df0
// reads its +8 and +10) is named "AS[k]", in the effect user or else the sound user, found once per enemy.
static _Atomic uint32_t n_as_poll, n_asp[6];   // 0 no AI holder, 1 holder's listener not this actor's poll, 2 called the poll, 3 made here, 4 nothing to make, 5 a name changed
// (last: the name each slot was last given, by its text: the game's AS part compares the names with strcmp and gives
// the users a name only when its text changed; compared here by its pointer, a copy whose command's string moved with
// the same text was given it again, and each time its users started that action's triggers over: the copies' extra
// SknSmall, Vo_Jump, Throw, PlayPipe, dig and GrabAndShoot of build/moves-b1 and moves-b2, made in the copy's game only)
// The frame given is never one the users' trigger pass reads as a return, unless the clip returned [read: the trigger
// pass main+0x390670 and the naming main+0x288df0, 2026-11-25; the Gleeok's Tongue in build/moves-sp1 Bokoblin_D].
// - The pass keeps the frame it last saw at the record's +0x28; when the frame at +0x24 is below it, it takes the last
//   seen as -1 and fires every one-shot trigger of the action whose start is at or below the frame (start <= frame <
//   end), not only those at 0. So a frame one unit back mid-clip fires the whole clip's triggers up to there again.
//   The naming sets +0x24 and +0x28 both to the frame given and fires only the triggers that start exactly there.
// - A copy's slot played by slots_apply (coop_enemy_copy.c) has its new command's name at once but its frame (+0xf8,
//   which the AS update sets from the current controller's clock) still the old clip's until the next update, and this
//   runs after slots_apply in the same pre-calc. So the new name was given the old clip's frame, and the next frame's
//   move to the new clip's own frame crossed or went back over its triggers. In that run the Gleeok's copy made 127
//   Tongues against its owner's 107 (AS[2] Fly_Hover, frames 15 and 117): the copy's extras fell at its slot-0 clock
//   128 to 410, none at 20 to 110, in the seconds the copy's slots were played 1 to 7 times [seen: the frame records
//   and the motion lines; which slot was played is not recorded, the record carries slot 0 only: guess that it was
//   AS[2]]. And twice a catch-up wrote slot 0's clock 3 to 3.5 units back (path 2), each time with two Tongues in that
//   frame, the 15 and the 117 [seen]. Each enemy's copy has the same path; the Gleeok's long looping hover shows it.
// So a slot slots_apply played (as_stale) is given nothing until its animation has updated since (G+0xd8 moved, at
// most 30 frames after its last play), and an unchanged name's frame below the last given is held there, unless it is a
// loop's wrap or its owner's own record stepped back on that slot (asp's told: by ENM_ASBACK, "An owner's AS slot frame
// stepping back" below; it was the owner's clock falling under the same command, which a cross-fade does too). A wrap is told by the slot's current controller: the same
// one, its clock (ctx+0x68, which runs on past the loop: facts/enemies.md 5.2) not gone back. So a loop whose region
// starts late (100 to 60), or one past a clock written forward across its end, goes on; a clock written back, or
// another controller lower (a play's), is held. (A first rule, the frame in the lower half of the last given, held a
// late-starting loop for a whole lap: the reviewer, 2026-11-25.) Counted ("waited for their update", "frames held
// back").
// AS_FROM_START (coop_enemy.h): a new name's frame at or under it is a play from its start
// (told, told_at: its owner's step backs on slot k told by ENM_ASBACK and not used yet, and when the last came;
// pend_u, pend_at: the frame a step back of the copy's own was held at, and when, waiting ASB_WIN frames for its
// owner's word that may come after it)
// A command played for a frame or two (the Bokoblins' HornAttack, 0.02 s between HornAttackStart and HornAttackRise)
// was gone from the slot when the wait ended, so the copy's users were never given it and its frame-0 triggers
// (HornAttack, Vo_AttackRotate, AS[0]/HornAttack at 0) were its owner's alone: in beh-p4-unarmed-bokoblin the copy's
// AS played HornAttack (its "AS HornAttack" line, 17 ms) and its users went from HornAttackStart to HornAttackRise.
// So the first new name a waiting slot holds is kept (missp, missn), and when the wait ends on another name, it is
// given first, at 0, and the slot's own after it, as its owner's users were given both (counted, "commands given that
// had left their slot while it waited").
// (missp, missn: that name's pointer and text, 0 none)
// A command's last frames (survey's beh-e1c-shield-only, the Moriblin's step 32): a copy's slot changes command when its
// shown state does, and the shown clock is the newest state's run on by its rate, so the copy's last frame of a command
// can fall a fraction short of its owner's. Its owner's Run (8d57e66a, a 26-frame loop, Suck_Small at its frame 9) stood
// at clock 87.00 in its last frame and made Moriblin_Vo_Roar_Wait_Suck_Small there; the copy's stood at 86.99 (frame 8)
// and its next was the new command, so its users never passed frame 9. So when a slot's name changes, the old name's
// record is first moved on to its owner's last stated clock of that command (show_endc, kept from the states at the
// change: coop_enemy_copy.c), as a frame: the frame last given plus the clock the owner ran on past the copy's clock
// then, and only forward, at most AS_TAIL_MAX units, never past its owner's. The pass reads a moved frame only if no
// naming follows in the same pre-calc (a naming sets +0x24 and +0x28 both, above), so the new name is given at the next
// pre-calc (tail set); its play from its start is then named at 0 and moved, as any late play is. Counted ("old
// commands' last frames given", "already at their owner's", "not moved").
// The move is made only where the two clocks are one clock and a clock unit is a record frame (the lead's review of
// 919d5c124): the frame last given was given while the copy's current controller was the one its owner's last state of
// the command had current (its index, cur) and the shown state was of the same play (play_no) as that last state; its
// shown rate was 1 and its pace and time rate not stated or full; the frame moved to is within the clip, its slot's
// one active node's length over its speed (en_slot_clip_len, 0 in a cross-fade: no move); and no frame was held back
// since the last given (a held frame leaves lastf, lastclk and lastu where they were). Else nothing is moved.
#define AS_TAIL_MAX 8.f
// A command left and played again (the lead's trigger-pass read, 2026-11-26): an owner's slot that goes A, then B for a
// frame or two, then A again gives its users A, B and A, each a naming, so B's frame-0 triggers come by its naming and
// A's from 0 again by the next [read: the naming main+0x288df0 does nothing when the name is the action the record holds,
// and names a new one at the frame given, firing the triggers that start there; the pass main+0x390670 fires last seen <
// start <= frame < end]. On the copy both plays came while the slot waited (as_stale), so the wait ended on A, the name
// given last: B was dropped and A's new play, its frame below the last given, was held as a step back, with no word, as
// its owner's name never stepped back. Seen in four records, the copy's own slot showing B for a frame or two each time:
// the Moblin's NoWeaponAttack_B, Run, NoWeaponAttack_B (beh-night-moriblin-spear-hit step 30, no Moriblin_Vo_Attack at 20
// nor Moriblin_NoWeaponAttack); the Hinox's 7baf43ae, Move_Normal (Vo_Run1 at 0 by its naming), 7baf43ae (moves-oneframe
// Giant, 145676.65); the Lizalfos' SideStep, Run (Vo_PreAttack at 0), SideStep (Vo_Jump at 2: beh-night-lizalfos-one-hand
// steps 24, 114, 116). So such a wait's end is a name change: B is given at 0 and A named after it, from 0 when its play
// is from its start (counted, "commands played again"). Guarded.
// A step back on a command's last frame (the same read; the Hinox's 145722.21): the Hinox's Move_Normal, a 45-unit loop,
// made Vo_Run1 at 0 each lap from the pass, and its 20th wrap came on its last frame (clock 900.0), the next command's
// first frame following. The owner's users read the wrap (frame 44 to 0 under Move_Normal) and told it (ENM_ASBACK). The
// copy's slot crossed it too (900.36), but slots_apply played the next command in the same pre-calc, so the frame was
// never given, and the word found no step back ("no step back of its own", 1 in that run's copy game) [seen: the clip
// rows and that count; the word itself not, as the step-back lines stop at 30]. So a word still unused when the slot's
// name changes, for the name it leaves (its CRC against the record's +0x20) and from about the frame last given (its was
// within 2), gives the record its frame alone in that pre-calc, and the new name the next, as the tail of the last
// frames does (counted, "owner's step backs under a name the slot left"). A copy that wrapped on its own first holds a
// low frame, not the word's was, so nothing fires twice. Guarded as above.
// (lastf: the frame last given as read, a float; tail: the old name's last frames given this pre-calc, its new name next;
// lastci, lastocur, lastplay, lastok, lastlen: at the last frame given, the copy's current controller, the shown
// state's current controller and play, its rate being 1, and the clip's length; held: a frame held back since)
static struct { uint64_t actor; uint32_t gen; int8_t rec[4]; char last[4][40]; uint64_t lastp[4], lastctx[4]; int32_t lastu[4]; float lastclk[4], lastf[4], lastlen[4];
                uint8_t told[4], pend[4], tail[4], lastci[4], lastocur[4], lastok[4], held[4], lastnplay[4]; uint32_t told_at[4], pend_at[4], lastplay[4]; int32_t pend_u[4]; uint64_t missp[4]; char missn[4][40];
                int32_t told_fr[4], told_was[4]; uint32_t told_crc[4]; uint32_t renamed_at[4]; } asp[4096];   // (renamed_at: the frame "played again unseen" named the slot again)   // (told_*: the last word's frame, the frame before it, its name's CRC)
static _Atomic uint32_t n_as_same, n_as_wait, n_as_held, n_as_missed, n_as_missgone, n_as_tail, n_as_tail_at, n_as_tail_no;   // (a name of the same text at a new pointer, not given again: what the pointer test gave again)
// (the order of a step back and its owner's word, counted: the word first; the copy's step back first and given when
// the word came; a word that found no step back in ASB_WIN frames; a held step back no word came for)
static _Atomic uint32_t n_asb_first, n_asb_late, n_asb_unused, n_asb_nowords;
// (per copy's cell and slot: the last ENM_ASBACK word's frame, the frame before it and its name's CRC, set by asb_msg
// below with the count asb_in, and taken into asp's told_fr, told_was, told_crc with it)
static _Atomic int32_t asb_fr[4096][4], asb_was[4096][4];
static _Atomic uint32_t asb_crc[4096][4];
// (an owner's step back under a name the copy's slot left in the same pre-calc, given before the new name; and a command
// played again after another held for a frame or two while the slot waited: "A command left and played again" and
// "A step back on a command's last frame" below)
static _Atomic uint32_t n_as_gone_back, n_as_again, n_as_replay;
#define ASB_WIN 12   // (frames: the copy's delay is about 4 frames on a PC pair, the wire's one way under it; a word or a held step back waits this long for the other)
static int xl_slot_rec(uint64_t U, const char *want) {   // (the record index whose slot definition is named want, -1 none)
    uint32_t ix = 0, cnt = 0;
    if (U < 0x10000 || !coop_rd(U + 0xb0, &ix, 4)) return -1;
    uint64_t cur = coop_rd_ptr(U + 0xb8 + (ix == 1 ? 8 : 0)), arr = cur > 0x10000 ? coop_rd_ptr(cur + 0x38) : 0;
    if (!arr || !coop_rd(cur + 0x30, &cnt, 4)) return -1;
    for (uint32_t k = 0; k < cnt && k < 64; k++) {
        uint64_t rec = coop_rd_ptr(arr + 8ull * k), def = rec > 0x10000 ? coop_rd_ptr(rec + 0x18) : 0, np = def > 0x10000 ? coop_rd_ptr(def) : 0;
        char nm[8] = "";
        if (np > 0x10000 && coop_rd(np, nm, 7) && !strncmp(nm, want, 6)) return (int)k;
    }
    return -1;
}
static int xl_frame_ok(uint64_t actor, uint64_t xl, int r, int32_t last, uint8_t *yield, const char *slot);   // (below, "A copy's Skl and Act slots")
static uint64_t xl_rec(uint64_t U, int r);   // (below: a user's record r)
// (a record's frame found other than the one given it last, under the same name: another writer, "A copy's own AS
// bridge" below)
static _Atomic uint32_t n_as_other;
static _Atomic uint32_t n_asbr_copies, n_asbr_runs, n_asbr_put, n_asbr_named, n_asbr_busy, n_asbr_moved;   // (the copy's own AS bridge: called on a copy, run with its frames watched, frames it wrote put back, records it named, run unwatched as copy_as_make held the cell, records moved during it)
// (per cell: 1 copy_as_make gives the records, 2 the bridge hook watches them. copy_as_make is reached only from
// copy_as_poll in en_fx_precalc, at the actor's calc entry on the thread running its calc (coop_enemy.c
// coop_enemy_calc). The bridge hook is reached from the XLink component's update main+0x2526e4, through the component's
// own vtable, and from the node OneShotXLinkRequestChangeAction; neither's thread is read, and the listener's poll
// copy_as_poll calls (main+0x2b7ffcc) is not read for a path into the bridge. So neither side waits for the other:
// copy_as_make tries the cell once and skips this frame's give if the watch holds it (counted), and the hook runs the
// bridge unwatched if copy_as_make holds it (counted). The hook's hold is also marked per thread (asbr_hold), so a
// copy_as_make reached inside the bridge call on the hook's own thread skips at once without touching the cell; the
// lead's review, 2026-11-25)
static int as_name_reads(uint64_t p, const char *want) {   // (the guest's text at p still reads as want)
    // (read a byte at a time up to its end, as coop_rd is all or nothing and a short name near the end of a readable page
    // would fail as a whole)
    char got[40] = "";
    for (int b = 0; b < (int)sizeof got - 1; b++) {
        if (!coop_rd(p + (uint64_t)b, &got[b], 1)) return 0;
        if (!got[b]) break;
    }
    return !strcmp(got, want);
}
static _Atomic uint8_t asp_busy[4096];
static __thread int asbr_hold;   // (cell + 1 while this thread's bridge hook holds that cell)
static _Atomic uint32_t n_as_brheld, n_as_brself;   // (gives skipped: the cell held by the bridge's watch, of them on the watch's own thread)
// (each owner's step-back word a copy gives, said with its fall, the copy's last given and current frame, and the
// record's frame now, to read which fall it was given to: the lead's item of 2026-11-27, build/giantbone-replay2's copy
// firing a whole throw's six trigger-pass keys at once at 216124.48, 3.3 s into its owner's throw, its owner none.
// The first 60, then every 200th. Counted)
static _Atomic uint32_t n_asb_said, n_asb_wrap_said;   // (the words given; the wraps let through, apart so loops do not fill the first 60)
static void asb_say(uint64_t actor, int k, const char *how, const char *nm, int32_t fr, int32_t was, int32_t lu, int32_t u, uint64_t eu, uint64_t su, int r) {
    uint32_t q = atomic_fetch_add_explicit(fr < 0 && was < 0 ? &n_asb_wrap_said : &n_asb_said, 1, memory_order_relaxed);
    if (q >= 60 && (q + 1) % 200) return;
    int32_t rf = -1;
    uint64_t rec = r >= 0 ? xl_rec(eu ? eu : su, r) : 0;
    if (rec) coop_rd(rec + 0x24, &rf, 4);
    char an[48];
    rt_log("coop: en: fx: AS step back given: the copy %s %llx slot %d (%s): its owner's word %d -> %d; the frame last given %d, this one %d, the record's %d; %s (%u so far)",
           coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, k, nm, (int)was, (int)fr, (int)lu, (int)u, (int)rf, how, q + 1);
}
static _Atomic uint32_t n_as_over;
static uint32_t as_over[4096];   // (the frame a copy's AS frame was held at its owner's last clock: its Skl slots are not given then either)
static void copy_as_make(Cpu *c, uint64_t actor, EnCell *m, int cell) {
    uint64_t xl = coop_rd_ptr(en_comps(actor) + 0x68), eu = xl ? coop_rd_ptr(xl + 0x70) : 0, su = xl ? coop_rd_ptr(xl + 0x78) : 0;
    uint64_t ac = coop_rd_ptr(en_comps(actor) + 0x40), a1 = ac ? coop_rd_ptr(ac + 0x18) : 0, AS = a1 ? coop_rd_ptr(a1 + 0x18) : 0, tb = AS ? coop_rd_ptr(AS + 0x20) : 0;
    int32_t nsl = 0;
    if (!xl || !tb || !coop_rd(AS + 0x18, &nsl, 4) || nsl <= 0) { atomic_fetch_add_explicit(&n_asp[4], 1, memory_order_relaxed); return; }
    // (one try, never a wait: a cell the bridge's watch holds is given next frame, its frames put back by the watch)
    if (asbr_hold == cell + 1) { atomic_fetch_add_explicit(&n_as_brheld, 1, memory_order_relaxed), atomic_fetch_add_explicit(&n_as_brself, 1, memory_order_relaxed); return; }
    uint8_t z = 0;
    if (!atomic_compare_exchange_strong(&asp_busy[cell], &z, 1)) { atomic_fetch_add_explicit(&n_as_brheld, 1, memory_order_relaxed); return; }
    // (by the actor's generation as well as its address: a cell is found by the actor's address, and an actor made at a
    // freed one's address takes its cell. build/night-moves/Chuchu_Fire: B's copy of the Fire Chuchu was made at
    // 159158aa8, where an insect's copy had been, so its records and last names were the insect's, and its users were
    // given none of its owner's AS[0] commands (Walk, JumpAttack: 0 of its owner's 8 FireAttack, 0 of 7 VoNotice) while its
    // AppearLand came 33 times from the trigger pass; A's copy, at an address of its own, showed its owner's)
    uint32_t agen = atomic_load_explicit(&m->gen, memory_order_relaxed);
    if (asp[cell].actor != actor || asp[cell].gen != agen) {
        asp[cell].actor = actor, asp[cell].gen = agen;
        for (int k = 0; k < 4; k++) {
            char want[8];
            snprintf(want, sizeof want, "AS[%d]", k);
            int r = xl_slot_rec(eu, want);
            if (r < 0) r = xl_slot_rec(su, want);
            asp[cell].rec[k] = (int8_t)r, asp[cell].last[k][0] = 0, asp[cell].lastu[k] = 0, asp[cell].told[k] = asp[cell].pend[k] = asp[cell].tail[k] = 0, asp[cell].missp[k] = 0;
            asp[cell].lastclk[k] = -1.f, asp[cell].lastf[k] = 0, asp[cell].lastlen[k] = 0, asp[cell].lastok[k] = 0, asp[cell].held[k] = 0;
            asp[cell].lastctx[k] = 0, asp[cell].lastp[k] = 0, asp[cell].told_at[k] = asp[cell].pend_at[k] = 0, asp[cell].pend_u[k] = 0;   // (none of the old actor's)
            asp[cell].lastnplay[k] = m->as_nplay[k], asp[cell].renamed_at[k] = 0;
        }
    }
    // (slots slots_apply played: their frames are the old clips' until the animation updates, as_stale above)
    uint32_t fno = coop_sess_frame_no();
    uint8_t stale = 0;
    if (m->as_stale) {
        uint64_t d8 = 0;
        coop_rd(AS + 0xd8, &d8, 8);
        if (d8 != m->as_play_d8 || fno - m->as_play_at > 30) m->as_stale = 0;   // (from the last play: slots_apply sets as_play_at at each)
        else stale = m->as_stale;
    } else m->as_stale = 0;
    {   // (its owner's own step backs, ENM_ASBACK: counted per slot, each used once, each kept ASB_WIN frames)
        uint8_t told[4] = {0};
        asb_take(m, told);
        for (int k = 0; k < 4; k++) {
            if (told[k] && asp[cell].renamed_at[k] && fno - asp[cell].renamed_at[k] <= ASB_WIN) {
                // (its owner's word for a fall this game already gave as a new play, "played again unseen": taken in
                // here, as a word after the copy's own step back, and not given again)
                atomic_fetch_add_explicit(&n_asb_late, told[k], memory_order_relaxed);
                asp[cell].renamed_at[k] = 0, asp[cell].pend[k] = 0;
            } else if (told[k]) {
                asp[cell].told[k] = (uint8_t)(asp[cell].told[k] + told[k] > 4 ? 4 : asp[cell].told[k] + told[k]), asp[cell].told_at[k] = fno;
                asp[cell].told_fr[k] = atomic_load(&asb_fr[cell][k]), asp[cell].told_was[k] = atomic_load(&asb_was[cell][k]), asp[cell].told_crc[k] = atomic_load(&asb_crc[cell][k]);
            }
            else if (asp[cell].told[k] && fno - asp[cell].told_at[k] > ASB_WIN) atomic_fetch_add_explicit(&n_asb_unused, asp[cell].told[k], memory_order_relaxed), asp[cell].told[k] = 0;
            if (asp[cell].pend[k] && fno - asp[cell].pend_at[k] > ASB_WIN) atomic_fetch_add_explicit(&n_asb_nowords, 1, memory_order_relaxed), asp[cell].pend[k] = 0;
        }
    }
    // (the commands its shown slots last left and their owner's last clocks, read as one with the show: "A command's last
    // frames" above)
    // (and the shown slots' current controller, play and rate, kept at each frame given)
    uint32_t ecmd[4] = {0}, efr[4] = {0}, eplay[4] = {0}, splay[4] = {0};
    float ec[4] = {-1.f, -1.f, -1.f, -1.f};
    uint8_t ecur[4] = {0xff, 0xff, 0xff, 0xff}, scur[4] = {0xff, 0xff, 0xff, 0xff}, sok[4] = {0};
    for (int tries = 0; tries < 4; tries++) {
        uint32_t s0 = atomic_load_explicit(&m->seq, memory_order_acquire);
        if (s0 & 1) continue;
        memcpy(ecmd, m->show_endcmd, sizeof ecmd), memcpy(efr, m->show_endfr, sizeof efr), memcpy(ec, m->show_endc, sizeof ec);
        memcpy(eplay, m->show_endplay, sizeof eplay), memcpy(ecur, m->show_endcur, sizeof ecur);
        for (int k = 0; k < 4; k++) {
            const EnSlot *o = &m->show_slot[k];
            scur[k] = k < m->show_nslot ? o->cur : 0xff, splay[k] = o->play_no;
            sok[k] = k < m->show_nslot && fabsf(o->rate - 1.f) < 1e-3f && (!o->pace || o->pace == 255) && (!o->trate || o->trate == 255);
        }
        if (atomic_load_explicit(&m->seq, memory_order_acquire) == s0) break;
        memset(ecmd, 0, sizeof ecmd), memset(sok, 0, sizeof sok);
    }
    int made = 0;
    for (int k = 0; k < 4 && k < nsl; k++) {
        int r = asp[cell].rec[k];
        uint64_t so = r >= 0 ? coop_rd_ptr(tb + 0x48ull * (uint64_t)k) : 0, name = so ? coop_rd_ptr(so + 0x10) : 0;
        float fr = 0;
        if (!so || !name || !coop_rd(so + 0xf8, &fr, 4) || !isfinite(fr)) continue;
        uint64_t u = (uint64_t)(fr > 0 ? (uint32_t)fr : 0u);
        char nt[40] = "";
        if (!coop_rd(name, nt, sizeof nt - 1)) continue;
        if (asp[cell].last[k][0] && !strcmp(nt, asp[cell].last[k])) {   // (read back: the frame given last still there)
            for (int w = 0; w < 2; w++) {
                uint64_t rec = xl_rec(w ? su : eu, r);
                int32_t rf = 0;
                if (rec && coop_rd(rec + 0x24, &rf, 4) && rf != asp[cell].lastu[k]) { atomic_fetch_add_explicit(&n_as_other, 1, memory_order_relaxed); break; }
            }
        }
        if (stale >> k & 1) {
            if (strcmp(nt, asp[cell].last[k]) && !asp[cell].missp[k]) asp[cell].missp[k] = name, memcpy(asp[cell].missn[k], nt, sizeof nt);   // (the first new name it waited on)
            atomic_fetch_add_explicit(&n_as_wait, 1, memory_order_relaxed);
            continue;
        }
        uint64_t cx = coop_rd_ptr(so + 0x50), ctx = 0;   // (its current controller and clock, as coop_enemy_copy.c anim_ctx reads them)
        uint8_t ci = 0xff;
        float clk = -1;
        if (cx && coop_rd(cx + 0x95, &ci, 1) && ci < 8) ctx = coop_rd_ptr(cx + 0x28 + 8ull * ci);
        if (!ctx || !coop_rd(ctx + 0x68, &clk, 4) || !isfinite(clk)) ctx = 0, clk = -1;
        // (and never past its owner's last clock of a command the show has left: the copy's own step of the frame before this
        // pre-calc's play takes it up to a frame further, and a trigger its owner never came to fired there: the Guard
        // Lizalfos' roar at its Wait's 30, its owner's last clock 29.5, the copy's 30.001 (build/rune2-1201/Lizalfos,
        // 929126e4b6467c12 in B, 38044.647); a Moriblin's the same way, PLAN.md D85)
        {
            uint32_t en_cmd_hash(const char *s);   // coop_enemy_copy.c
            float over = ctx && ecmd[k] && ec[k] >= 0 && ecur[k] == ci && fno - efr[k] <= 2 ? clk - ec[k] : 0.f;
            if (over > 0 && over <= AS_TAIL_MAX && !strcmp(nt, asp[cell].last[k]) && en_cmd_hash(nt) == ecmd[k]) {
                float to = fr - over + 1e-3f;
                uint32_t uc = to > 0 ? (uint32_t)to : 0u;
                if (uc < u && (int32_t)uc >= asp[cell].lastu[k]) {
                    u = uc, fr = fr - over, clk = ec[k], as_over[cell] = fno ? fno : 1;
                    uint32_t q = atomic_fetch_add_explicit(&n_as_over, 1, memory_order_relaxed);
                    char an[48];
                    if (q < 20 || !((q + 1) % 500))
                        rt_log("coop: en: fx: the copy %s %llx: its slot %d's %s %.2f past its owner's last clock: its users given frame %u (%u so far)", coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, k, nt, over, (unsigned)u, q + 1);
                }
            }
        }
        // (the wait ended on the name given last, another command held between: "A command left and played again". Only
        // while the kept name still reads as kept, as it is given first: else naming the same name again would be nothing)
        int again = asp[cell].missp[k] && asp[cell].last[k][0] && !strcmp(nt, asp[cell].last[k]) && strcmp(asp[cell].missn[k], nt)
                    && as_name_reads(asp[cell].missp[k], asp[cell].missn[k]);
        if (again || strcmp(nt, asp[cell].last[k])) {
            if (!again && asp[cell].told[k] && asp[cell].last[k][0] && !asp[cell].tail[k]) {
                // (its owner's step back under the name it leaves, which the copy's slot never showed: "A step back on a
                // command's last frame". Given alone this pre-calc, the new name at the next, as the tail below)
                int32_t tf = asp[cell].told_fr[k], tw = asp[cell].told_was[k], lu = asp[cell].lastu[k];
                int crc_ok = 0;
                for (int w = 0; w < 2 && !crc_ok; w++) {
                    uint64_t rec = xl_rec(w ? eu : su, r);
                    uint32_t rc = 0;
                    crc_ok = rec && coop_rd(rec + 0x20, &rc, 4) && rc == asp[cell].told_crc[k];
                }
                uint8_t yield = 0;
                if (crc_ok && tf >= 0 && tf < lu && abs(lu - tw) <= 2 && xl_frame_ok(actor, xl, r, lu, &yield, "AS")) {
                    asb_say(actor, k, "under the name the slot left, given its frame alone", asp[cell].last[k], tf, tw, lu, (int32_t)u, eu, su, r);
                    coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b374, xl, (uint64_t)(uint32_t)tf, (uint64_t)(uint32_t)r, 0);
                    asp[cell].told[k]--, asp[cell].pend[k] = 0;
                    asp[cell].lastu[k] = tf, asp[cell].lastf[k] = (float)tf, asp[cell].tail[k] = 1, asp[cell].held[k] = 1;   // (held: its clock is not the frame's, so no last frames after it)
                    atomic_fetch_add_explicit(&n_as_gone_back, 1, memory_order_relaxed);
                    m->show_endcmd[k] = 0;   // (the old name's last frames are its owner's step back)
                    made = 1;
                    continue;
                }
            }
            {   // (the old name's last frames first, up to its owner's: "A command's last frames")
                uint32_t en_cmd_hash(const char *s);   // coop_enemy_copy.c
                int mine = asp[cell].last[k][0] && ecmd[k] && ec[k] >= 0 && asp[cell].lastclk[k] >= 0 && fno - efr[k] < 30 && en_cmd_hash(asp[cell].last[k]) == ecmd[k];
                // (one clock, a unit a frame: the same controller and play at the last frame given, rate 1, no hold since)
                int same = mine && ecur[k] < 8 && asp[cell].lastci[k] == ecur[k] && asp[cell].lastocur[k] == ecur[k] && asp[cell].lastplay[k] == eplay[k] && asp[cell].lastok[k] && !asp[cell].held[k];
                float d = same ? ec[k] - asp[cell].lastclk[k] : 0.f, to_f = asp[cell].lastf[k] + d + 1e-3f, len = asp[cell].lastlen[k];
                if (len > 0 && to_f >= len) to_f = len - 1e-3f;   // (within the clip: a frame its owner wrapped past is not given)
                int32_t to = (int32_t)to_f;
                uint8_t yield = 0;
                if (!asp[cell].tail[k] && same && len > 0 && d > 0 && d <= AS_TAIL_MAX && to > asp[cell].lastu[k] && xl_frame_ok(actor, xl, r, asp[cell].lastu[k], &yield, "AS")) {
                    coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b374, xl, (uint64_t)(uint32_t)to, (uint64_t)(uint32_t)r, 0);
                    asp[cell].lastu[k] = to, asp[cell].lastf[k] = (float)to, asp[cell].tail[k] = 1;
                    atomic_fetch_add_explicit(&n_as_tail, 1, memory_order_relaxed);
                    m->show_endcmd[k] = 0;   // (used)
                    made = 1;
                    continue;
                }
                if (!asp[cell].tail[k] && mine) atomic_fetch_add_explicit(same && len > 0 && d <= 0 ? &n_as_tail_at : &n_as_tail_no, 1, memory_order_relaxed);
                if (mine) m->show_endcmd[k] = 0;   // (used: one name change takes it once)
                asp[cell].tail[k] = 0;
            }
            // (a play from its start, given a frame or more late (the wait above; a play retried 12 frames on): named at
            // 0 and moved to its frame, so the pass fires its triggers from 0 to there, those at 0 by the naming, as its
            // owner's did; one resumed mid-clip is named at its frame)
            // (the move after it fires 0 < start <= u, as the pass reads the frame named against the frame moved to
            // [read: main+0x390670, last seen < start <= frame < end]; moved only while the record still holds the 0
            // named, xl_frame_ok)
            int from0 = u <= AS_FROM_START;
            if (asp[cell].missp[k] && strcmp(asp[cell].missn[k], nt) && strcmp(asp[cell].missn[k], asp[cell].last[k])) {
                // (a command that left its slot while it waited: given at 0 first, its frame-0 triggers by the naming.
                // The pointer kept is the slot's name as the AS gave it, held up to 30 frames (as_stale's cap); where
                // those names live and how long is not read, so its text is read again and the name given only while it
                // still reads as kept; else dropped, counted. The naming main+0x2b7b308 takes the name by pointer, so a
                // copy of the text here, outside the guest's memory, would not do)
                if (as_name_reads(asp[cell].missp[k], asp[cell].missn[k])) {
                    coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b308, xl, asp[cell].missp[k], 0, (uint64_t)(uint32_t)r);
                    atomic_fetch_add_explicit(&n_as_missed, 1, memory_order_relaxed);
                } else atomic_fetch_add_explicit(&n_as_missgone, 1, memory_order_relaxed);
            }
            asp[cell].missp[k] = 0;
            coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b308, xl, name, from0 ? 0 : u, (uint64_t)(uint32_t)r);
            uint8_t yield = 0;
            if (from0 && u && xl_frame_ok(actor, xl, r, 0, &yield, "AS")) coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b374, xl, u, (uint64_t)(uint32_t)r, 0);
            memcpy(asp[cell].last[k], nt, sizeof nt), atomic_fetch_add_explicit(again ? &n_as_again : &n_asp[5], 1, memory_order_relaxed);
            asp[cell].pend[k] = 0;   // (a new name: a step back held under the old one is not given)
        } else {
            asp[cell].missp[k] = 0;   // (the wait ended on the name given last with nothing else held between, or unguarded)
            int back = (int32_t)u < asp[cell].lastu[k], owners = asp[cell].told[k] > 0;
            // A command played again unseen (the lead's Stalnox item, 2026-11-27): the Stalnox body threw twice in a row,
            // its owner's slot 0 going ThrowLiftedObject, 6203d5e4 for one frame, ThrowLiftedObject again from 0, and its
            // copy's slot followed, but its users were never given the frame between, so the second throw read as a step
            // back under the same name and was held at the first throw's last frame: none of its six trigger-pass keys
            // (Throw_front at 15, Vo_PreSmall, Throw_rear and Vo_Throw at 50, ...) came on the copy, in build/night-moves
            // Giant_Bone step 7 and the parts builder's rib-arm2 steps 3, 5, 7 and 14. Over the night's 127 records such
            // replays (X, another command for at most 0.05 s, X again) had 68 % of their owners' trigger-pass keys on the
            // copy against 95 % for other plays (horses left out): the Stalnox 4 of 50, a Golem 1 of 10, a Lizalfos_Guard
            // 1 of 10, an Armor_Dark Bokoblin 16 of 61 [read: the records' frame rows and emits, scratchpad replay_scan.py].
            // So a step back to a play's start under the same name, after slots_apply played that slot since the frame
            // given last (as_nplay), is a new play: the record's action is ended (main+0x2b93fc on each user holding the
            // slot at that record, as main+0x253998 ends an Act record before naming the same action again) and named at
            // 0, then moved to its frame, so its triggers come from its start as its owner's did. Counted.
            // (only with no word of its owner's for this slot: a step back its owner told (ENM_ASBACK) is given as before,
            // by the move below, the pass firing its triggers from the frame it falls to, so the play is not named twice;
            // a word that comes after this is taken in by renamed_at, counted, and not given again. The lead's review of
            // 59b81278d)
            // (with the previous-action Act word, f1784a9d7, the plays between come, and what is left is the same command
            // played again from its start with nothing between: build/giantbone-asb2, owner A's ThrowLiftedObject 149.5
            // to 0.0 at 2727, no word, 0 of 6 keys on B's copy. as_nplay counts that play too: coop_enemy_copy.c
            // slots_apply's again_start)
            uint8_t np = m->as_nplay[k];
            int renamed = 0;
            if (back && !owners && np != asp[cell].lastnplay[k] && u <= AS_FROM_START) {
                char want[8];
                snprintf(want, sizeof want, "AS[%d]", k);
                if (eu && xl_slot_rec(eu, want) == r) coop_guest_call(c, MOD_MAIN_BASE + 0x2b93fc, eu + 0xb0, (uint64_t)(uint32_t)r, 0, 0);
                if (su && xl_slot_rec(su, want) == r) coop_guest_call(c, MOD_MAIN_BASE + 0x2b93fc, su + 0xb0, (uint64_t)(uint32_t)r, 0, 0);
                coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b308, xl, name, 0, (uint64_t)(uint32_t)r);
                uint8_t yield = 0;   // (then moved to its frame while the record still holds the 0 named, as the from0 path)
                if (u && xl_frame_ok(actor, xl, r, 0, &yield, "AS")) coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b374, xl, u, (uint64_t)(uint32_t)r, 0);
                uint32_t q = atomic_fetch_add_explicit(&n_as_replay, 1, memory_order_relaxed);
                if (q < 20 || !((q + 1) % 500)) {
                    char an[48];
                    rt_log("coop: en: fx: the copy %s %llx: its slot %d played %s again from its start (frame %u, the last given %d): its users' record ended and named again (%u so far)",
                           coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, k, nt, (unsigned)u, (int)asp[cell].lastu[k], q + 1);
                }
                asp[cell].renamed_at[k] = fno ? fno : 1;   // (a word for this fall within ASB_WIN is taken in: asb_take's use above)
                back = 0, renamed = 1;
            }
            int wrap = ctx && ctx == asp[cell].lastctx[k] && clk >= asp[cell].lastclk[k];
            if (back && !wrap && !owners) {   // (held at the last frame given until the clip passes it)
                atomic_fetch_add_explicit(&n_as_held, 1, memory_order_relaxed);
                asp[cell].held[k] = 1;   // (its last frame given is from before the hold: no command's last frames after it)
                if (!asp[cell].pend[k]) asp[cell].pend[k] = 1, asp[cell].pend_u[k] = (int32_t)u, asp[cell].pend_at[k] = fno;   // (kept for its owner's word)
                asp[cell].lastp[k] = name;
                continue;
            }
            if (back && owners) {   // (the word came first, or while the step back was still held)
                asb_say(actor, k, "the word first: the copy's own step back let through", nt, asp[cell].told_fr[k], asp[cell].told_was[k], asp[cell].lastu[k], (int32_t)u, eu, su, r);
                asp[cell].told[k]--, asp[cell].pend[k] = 0;
                atomic_fetch_add_explicit(&n_asb_first, 1, memory_order_relaxed);
            } else if (!back && owners && asp[cell].pend[k]) {
                asb_say(actor, k, "the copy's own first, held, given its held frame", nt, asp[cell].told_fr[k], asp[cell].told_was[k], asp[cell].lastu[k], asp[cell].pend_u[k], eu, su, r);
                // (the copy's step back came first and its hold ended before the word: the users are given it now, the
                // frame it was held at and nothing more in this pre-calc, so the pass reads it below the frame it last saw
                // and fires again from there, as its owner's did; the next pre-calc moves on from it. The move writes
                // +0x24 only and the pass reads it once [read: main+0x34dd1c; main+0x390670], so a second move here
                // would hide it)
                coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b374, xl, (uint64_t)(uint32_t)asp[cell].pend_u[k], (uint64_t)(uint32_t)r, 0);
                asp[cell].told[k]--, asp[cell].pend[k] = 0;
                atomic_fetch_add_explicit(&n_asb_late, 1, memory_order_relaxed);
                asp[cell].held[k] = 1;   // (a frame given back from a hold: its clock is not the frame's, so no last frames after it)
                asp[cell].lastu[k] = asp[cell].pend_u[k], asp[cell].lastf[k] = (float)asp[cell].pend_u[k], asp[cell].lastctx[k] = ctx, asp[cell].lastclk[k] = clk, asp[cell].lastp[k] = name;
                made = 1;
                continue;
            }
            if (back && !owners) asb_say(actor, k, "no word: let through as its loop's wrap", nt, -1, -1, asp[cell].lastu[k], (int32_t)u, eu, su, r);
            if (name != asp[cell].lastp[k] && asp[cell].lastp[k]) atomic_fetch_add_explicit(&n_as_same, 1, memory_order_relaxed);
            if (!renamed) coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b374, xl, u, (uint64_t)(uint32_t)r, 0);
        }
        asp[cell].lastci[k] = ci, asp[cell].lastocur[k] = scur[k], asp[cell].lastplay[k] = splay[k], asp[cell].lastok[k] = sok[k], asp[cell].held[k] = 0;
        asp[cell].lastnplay[k] = m->as_nplay[k];   // (the plays up to this frame given: "A command played again unseen")
        { float en_slot_clip_len(uint64_t actor, int slot); asp[cell].lastlen[k] = en_slot_clip_len(actor, k); }   // coop_enemy_copy.c
        asp[cell].lastu[k] = (int32_t)u, asp[cell].lastf[k] = fr > 0 ? fr : 0, asp[cell].lastctx[k] = ctx, asp[cell].lastclk[k] = clk;   // (not while held: the wrap test reads the controller's clock against the frame given last)
        asp[cell].lastp[k] = name;
        made = 1;
    }
    atomic_fetch_add_explicit(&n_asp[made ? 3 : 4], 1, memory_order_relaxed);
    atomic_store(&asp_busy[cell], 0);
}
// ---- A copy's Skl and Act slots (the lead's moves-b1 list, 2026-11-24; docs/coop/enemy-sync.md "The copies' slots") ----
// The XLink users' action triggers hang on named slots: AS[k] (the AS's commands, given above), Skl[k] (the skeleton's
// clips) and Act (the AI's actions) [read: the actors' SLink2 and ELink2 users, with a reader of the users' slot,
// action and trigger tables: the Bokoblin boss's Horn_Necklace on Skl[0] Order_NearAttack_Loop, the Bone Moblin head's
// Head_Bite0..2 on Act Wait, a Treant's GetUp and Water_InOut on Act Dive and GetUp, the Stal Bokoblin's roars on AS[0],
// Skl[0] and Act Wait]. The game's poll calc, main+0x2b7fec8, gives the users all three: its part main+0x2b80194 reads
// each Skl slot's clip and frame (the actor's animation slots main+0x2af5268, the clip's resource name through
// main+0x2be374 +0x40) and names a changed one (main+0x2b7b308) or moves an unchanged one's frame (main+0x2b7b374).
// An owner's users are named otherwise: the XLink component's own update, main+0x2526e4, names each slot group from the
// actor's components (the AS's, the Skl clips', the ragdoll's, the lift's, the ground's, the equip's), and its part
// main+0x253998 names the Act group (its first slot at the component's +0x20, +0x21 slots) from the AI component
// [comps+0x158]: the action object [AI+0x1f0] (one per slot, up to 5), its action +0x28 (+0x4c when +0x28 is 0x11c),
// its name the table of 284 at main+0x36370b8 (None, Walk, ... Wait, InterruptThrown ...), its frame +0x60, named
// when its action changes or its frame goes back, else only its frame moved (main+0x2546ac on each user) [read]. The
// poll's listener main+0x2b808f4 is not on that path: in c15a04b1's tours it was never called, and in build/xl-setcount
// (a count of these calls by caller, the Bone Moblin place) no call of main+0x2b7b308 or main+0x28e8618 named an Act record in
// either game while the owner's head made Head_Bite (Act Wait) 8 times [seen].
// A copy runs no AI and no poll, so its users never heard a Skl clip or an Act name, and the owner's game alone made
// those triggers' effects (the Bone Moblin head's bites, a Treant's GetUp, a lifted Bokoblin's v_lifted on Act
// InterruptThrown and InterruptStruggle in survey-builder's moves-moriblin3).
// - Skl: once a frame a copy's Skl slots are read and named by main+0x2b80194 itself, given a poll of our own that holds
//   only what that part reads (+0x80 the actor, +0x60 the Skl slot count, +0x68 its last clip per slot, and the index
//   of the users' "Skl[0]" record at +0x28, +0x38 and +0x50 summed) [read: f_7002b80194]. Its clips are its owner's,
//   played by the pose stream, so its users hear what its owner's hear.
// - Act: the owner's game reads its AI's first action object as main+0x253998 does (the action's name, its frame, a
//   serial moved where that part names it) and states it to the other games (ENM_ACTXL, latest-only, on a change and
//   once a second); a copy's game names the users' "Act" record on a new serial (main+0x2b7b308, at the frame its owner
//   named; the same action again ended first, main+0x2b93fc, as main+0x253998 does) and moves its frame by its owner's AI frame's step each pre-calc (main+0x2b7b374; MActXl, below).
// Each is counted. The Act part: counted in the owner's and the copy's game over the seconds one runs the enemy and the
// other shows it, the Stal
// Bokoblins' Roar_Blow_Allways (Act Wait) came 43 and 20, 30 and 15 times in build/act-stal, where coverage2's run had
// about 340 by the owner and 8 to 16 on the copy; the Treants' GetUp and Water_InOut 2 and 2, 1 and 1 in
// build/act-treant. A copy's own XLink component's Act part (main+0x253998) ran only a few times in build/act2-stal (3
// of a copy's against 5021 of the owned enemies'), but in build/moves-r1 it wrote copies' idle AI frames over the
// carried ones (20 and 21 "frame is ..., not the ... last written" lines, the Construct Senior's SpinAttack triggers 64
// by its owner, 0 on its copy), so it is refused on a copy where its group has one slot (en_actpart_hook, below).
uint64_t en_state_key(Enid id);   // coop_enemy_copy.c: the latest-only key of an enemy's messages
// The Act record's frame is the AI action's own frame (+0x60, main+0x253998 writes (int) of it less 1, at least 0), which
// moves by the game's step, not by one a pre-calc: in build/moves-sp2 (Zonau_Robot_S, the spawn tour) the owner's sound
// user's Act record (slot 0) held SpinAttack at 45, 105, 165 in its 2 s foot lines while its copy's, moved by one a
// pre-calc, read 87, 207, 327 [read]. So a frame-timed Act trigger (the Construct's ZonauPower_S_02 at 54 and 68, the
// Flux Construct's JumpAttack_Impact at 45) came at another time on a copy. The owner states the frame it names (as
// main+0x253998 computes it, at the send) and its AI frame's own step per pre-calc (the last move it read within one
// action, kept across actions; 0 before any); the copy names its record at that frame and moves it by that step.
// The action before it, too (pserial, pframe, paction; pserial 0: none): the word is latest-only and the copy looks every
// 6 frames, so an action its owner's AI held for a frame or two was overwritten by the next before it was read, and its
// frame-0 triggers never came on the copy. In build/night-moves/Zonau_Robot_Lookout_S the Lookout's attack loop went
// through Act Turn for 1 to 2 frames every 0.78 s (its AS Turn, 13f2879a, then 5fbc7c88), and Turn's Run at frame 0
// (the SLink user's Act/Turn) came 18 times by its owner from 175592 to 175605.5 and 4 on its copy, about the share of
// looks that fall inside 2 frames of 6. The copy names a previous action it has not named first, at its own frame, then
// the current one, as its owner's users were named both. Two or more missed between looks: only the last before the
// current is given.
typedef struct { uint64_t key; Enid id; uint32_t epoch, serial, frame; float step; char slot[8], action[40]; uint32_t pserial, pframe; char paction[40]; } MActXl;
// (the key changed with the step: the word without it has the same size, 88 bytes, so an older build's would be read with
// its slot's bytes as the step; under another key the two never meet. The commit review of 24afd860b. Changed again with
// the previous action: an older build's word, shorter, is refused by its size, and under its own key never read)
#define ACTXL_KEY 0x4143544e00000000ull
#define ACTXL_FRAME_MAX 100000u   // (an AI action's frame told by another game: above it the word is refused)
// (cframe: the frame the current action was named at when noted; pserial, pframe, paction: the action before it)
static struct { uint64_t actor; uint32_t gen, serial, sent_at, cframe, pserial, pframe; float step; char slot[8], action[40], paction[40]; } act_own[4096];   // (the owner's, for its actor and generation)
static struct { uint64_t actor; uint32_t gen, serial, look; float frame, step; int32_t wrote; uint8_t hold, yield; int8_t rec, skl_rec, nskl; uint32_t skl_last[4]; char action[40]; } act_copy[4096];   // (the copy's; wrote: the frame this game wrote last, which xl_frame_ok checks)
// The owner's newest Act action as this game's copy last heard it (any ENM_ACTXL word, the once-a-second repeats too), by
// cell, actor and generation, with the time the word reached this game (the transport's own age of the stored word, not
// when this game polled it: the latest slot keeps a word however old, so a poll's time would make an owner that stopped
// telling, or went silent, look just heard). Written on the copy's own pre-calc (only a word of the current owner's
// epoch is taken) and let go at a take-over's judge or a new enemy on the cell. It outlives the action layer's queues, which a stop, a silence
// or a take-over lets go, and it is carried for every enemy, where ENM_ACT requests are not (the Flux Construct's are
// not told).
static struct { uint64_t actor, at_ns; uint32_t gen; char action[40]; } act_heard[4096];
#define ACT_HEARD_MAX_NS 2500000000ull   // (2.5 s: the word comes once a second while the action holds, at once on a change)
// At a take-over: whether its old owner was in an interrupt by its newest Act action, 1 an interrupt (its name an
// interrupt-attribute verb's: every "Interrupt..." and GuardKeep, the attributes of build/re/enemy/verbs/
// action_verbs_ids.tsv), 0 another action, -1 none for this actor and generation that reached this game within
// ACT_HEARD_MAX_NS. nm gets the name. The word is then let go: the next owner's are its own.
int en_fx_owner_act_interrupt(uint64_t actor, int cell0, char *nm, size_t n) {
    if (nm && n) nm[0] = 0;
    if (cell0 < 0 || cell0 >= 4096) return -1;
    int16_t i = atomic_load(&en_map[cell0].en);
    int r = -1;
    if (i >= 0 && i < EN_N && en_tab[i].used && act_heard[cell0].actor == actor && act_heard[cell0].gen == en_tab[i].gen &&
        act_heard[cell0].action[0] && plat_now_ns() - act_heard[cell0].at_ns <= ACT_HEARD_MAX_NS) {
        if (nm && n) snprintf(nm, n, "%s", act_heard[cell0].action);
        r = !strncmp(act_heard[cell0].action, "Interrupt", 9) || !strcmp(act_heard[cell0].action, "GuardKeep");
    }
    memset(&act_heard[cell0], 0, sizeof act_heard[cell0]);
    return r;
}
static _Atomic uint32_t n_skl, n_act_noted, n_act_sent, n_act_applied, n_act_reentered, n_act_resync, n_act_held, n_act_prev;
// Whether a copy's carried slot may be moved on: its record's frame is still the one written last. Each user's trigger
// pass (main+0x390670) keeps the frame it last saw at the record's +0x28 and fires an action's triggers again when the
// frame at +0x24 goes back below it. A copy's record had a second writer: the copy's own XLink component, whose Act
// part (main+0x253998) writes its idle AI action's frame to +0x24 when it runs, and whose RagdollReaction part
// (main+0x254d10, through main+0x1b945ac) its own count [read; that they run on a given copy is not seen; the second is
// refused now, en_rag_hook]. The two writes took turns, the frame went back every few frames, and the Yiga
// Blademaster's Act/BasicAttack trigger at frame 0 made Vo_MagicStart 666 times in the copy's game against its owner's
// 12 (moves-sp2 Zonau_Robot_S, the copy in B, every 2 to 3 frames through the owner's 4.4 s attack; all from the trigger
// pass's call at main+0x3916e0). So a frame found other than the one written last is left to that writer from then on
// (counted), until the slot is named again.
static _Atomic uint32_t n_frame_yield;
// Only a record that holds one of its user's actions (+0x30) is read. Naming a record with a name none of its user's
// actions has clears +0x30 and leaves its frame (+0x24, +0x28) as it was; one that matches sets both to the frame
// given [read: main+0x288df0]. The effect user's record was read first, and where its user had fewer actions on the
// slot than the sound user its frame stayed at the last one it held, so the copy's slot was left to "the game's own
// writer" at its first move and stood at the frame it was named at: the young Frox's Act/JumpAttack (its SLink user's
// JumpAttack at 35, Land at 10, Vo_JumpAttack at 15; its ELink user's Act has none of them) came on none of the
// copies in build/night-moves/Mogurudo_Baby, 0 of 15 moves shown, every "frame is N, not the 0 last written" line
// read just after a naming at 0. Now the frame is judged on the records that hold an action, both users.
static int xl_frame_ok(uint64_t actor, uint64_t xl, int r, int32_t last, uint8_t *yield, const char *slot) {
    if (*yield || r < 0) return 0;
    uint64_t eu = coop_rd_ptr(xl + 0x70), su = coop_rd_ptr(xl + 0x78);
    uint32_t ix = 0, cnt = 0;
    int32_t now = 0;
    int off = 0;
    for (int u = 0; u < 2 && !off; u++) {   // (the record r of each user, as xl_slots reads them)
        uint64_t U = u ? su : eu;
        if (U < 0x10000 || !coop_rd(U + 0xb0, &ix, 4)) continue;
        uint64_t cur = coop_rd_ptr(U + 0xb8 + (ix == 1 ? 8 : 0)), arr = cur > 0x10000 ? coop_rd_ptr(cur + 0x38) : 0;
        uint64_t rec = arr && coop_rd(cur + 0x30, &cnt, 4) && (uint32_t)r < cnt ? coop_rd_ptr(arr + 8ull * (uint32_t)r) : 0;
        if (rec < 0x10000 || !coop_rd_ptr(rec + 0x30)) continue;   // (no record, or none of its user's actions held: its frame is not moved by a naming)
        if (coop_rd(rec + 0x24, &now, 4) && now != last) off = 1;
    }
    if (off) {
        *yield = 1;
        uint32_t k = atomic_fetch_add_explicit(&n_frame_yield, 1, memory_order_relaxed);
        char nm[48];
        if (k < 20 || !((k + 1) % 500))
            rt_log("coop: en: fx: the copy %s %llx: its %s slot's frame is %d, not the %d last written: left to the game's own writer until the slot is named again (%u so far)",
                   coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, slot, now, last, k + 1);
        return 0;
    }
    return 1;
}
static int skl_count(uint64_t eu, uint64_t su, int *first) {   // (the users' Skl[0..3] records: the first's index and how many follow it)
    int n = 0;
    *first = -1;
    for (int k = 0; k < 4; k++) {
        char want[8];
        snprintf(want, sizeof want, "Skl[%d]", k);
        int r = xl_slot_rec(eu, want);
        if (r < 0) r = xl_slot_rec(su, want);
        if (r < 0) break;
        if (k == 0) *first = r;
        else if (r != *first + k) break;   // (the part names slot k at index base + k)
        n++;
    }
    return n;
}
#define FN_ACT_NAMES 0x36370b8   // (the AI's action names, 284 pointers: main+0x253998)
static struct { uint32_t act; float frame; } act_last[4096];   // (the owner's: its AI's action and frame at its last read)
static int act_say(int kind, uint64_t actor);   // (below)
static void act_read(uint64_t actor, int cell) {   // (the owner's pre-calc: its AI's first action, as main+0x253998 reads it)
    uint64_t ai = coop_rd_ptr(en_comps(actor) + 0x158), o = ai ? coop_rd_ptr(ai + 0x1f0) : 0;
    uint32_t act = 0;
    float f = 0;
    if (!o || !coop_rd(o + 0x28, &act, 4) || !coop_rd(o + 0x60, &f, 4)) {
        if (act_say(3, actor)) { char nm[48]; rt_log("coop: en: fx: %s %llx (run here): no AI action to read (AI component %llx, its first action %llx)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, (unsigned long long)ai, (unsigned long long)o); }
        return;
    }
    if (act == 0x11c && !coop_rd(o + 0x4c, &act, 4)) return;
    int fresh = act != act_last[cell].act || f < act_last[cell].frame || !act_own[cell].serial;
    if (!fresh && f > act_last[cell].frame && f - act_last[cell].frame < 8.0f) {   // (its own step, one action's)
        if (act_own[cell].step <= 0.0f) act_own[cell].sent_at = 0;   // (the first step known: told now, not at the second's resend, as the first word carried none)
        act_own[cell].step = f - act_last[cell].frame;
    }
    act_last[cell].act = act, act_last[cell].frame = f;
    if (!fresh) return;
    char an[40] = "";
    uint64_t np = act < 0x11c ? coop_rd_ptr(MOD_MAIN_BASE + FN_ACT_NAMES + 8ull * act) : 0;
    if (!np || !coop_rd(np, an, sizeof an - 1) || !an[0]) return;
    if (act_own[cell].serial && act_own[cell].action[0])   // (the action it leaves: told with the next, MActXl)
        act_own[cell].pserial = act_own[cell].serial, act_own[cell].pframe = act_own[cell].cframe, memcpy(act_own[cell].paction, act_own[cell].action, sizeof act_own[cell].paction);
    memcpy(act_own[cell].slot, "Act", 4), memcpy(act_own[cell].action, an, sizeof an);
    {   int fi = (int)f; act_own[cell].cframe = (uint32_t)(fi < 2 ? 0 : fi - 1); }   // (as the send's frame: main+0x253998's)
    act_own[cell].serial++, act_own[cell].sent_at = 0;
    atomic_fetch_add_explicit(&n_act_noted, 1, memory_order_relaxed);
}
// (the Act lines' first three of each kind for each actor name: the run-wide first 20 were all of the enemies that
// came first, and build/act3-mbone's Bone Moblin heads, which their owner's game alone gave Head_Bite, said nothing)
static int act_say(int kind, uint64_t actor) {
    static struct { uint32_t h; uint8_t n[4]; } tab[128];
    static PlatMutex lk = PLAT_MUTEX_INIT;
    char nm[48];
    uint32_t h = 2166136261u;
    for (const char *q = coop_actor_name(actor, nm, sizeof nm); q && *q; q++) h = (h ^ (uint8_t)*q) * 16777619u;
    int say = 0;
    plat_mutex_lock(&lk);
    for (int i = 0; i < 128; i++) {
        if (tab[i].h && tab[i].h != h) continue;
        tab[i].h = h;
        if (tab[i].n[kind & 3] < 3) tab[i].n[kind & 3]++, say = 1;
        break;
    }
    plat_mutex_unlock(&lk);
    return say;
}
static void actxl_send(uint64_t actor, EnCell *m) {   // (the owner's pre-calc: a new action at once, else once a second)
    int cell = (int)(m - en_map) & 4095;
    uint32_t fr = coop_sess_frame_no();
    int16_t i = atomic_load(&m->en);
    if (i < 0 || i >= EN_N || !en_tab[i].used) return;
    if (act_own[cell].actor != actor || act_own[cell].gen != en_tab[i].gen) {   // (a new enemy on this cell: not its last one's action)
        memset(&act_own[cell], 0, sizeof act_own[cell]), memset(&act_last[cell], 0, sizeof act_last[cell]);
        act_own[cell].actor = actor, act_own[cell].gen = en_tab[i].gen;
    }
    act_read(actor, cell);
    if (!act_own[cell].serial || (act_own[cell].sent_at && fr - act_own[cell].sent_at < 60)) return;
    MActXl q = {0};
    q.id = en_tab[i].id, q.epoch = en_tab[i].epoch, q.key = en_state_key(q.id) ^ ACTXL_KEY, q.serial = act_own[cell].serial;
    {   // (the frame main+0x253998 names: (int) of the AI frame less 1, at least 0, read this pre-calc)
        int fi = (int)act_last[cell].frame;
        q.frame = (uint32_t)(fi < 2 ? 0 : fi - 1), q.step = act_own[cell].step;
    }
    memcpy(q.slot, act_own[cell].slot, sizeof q.slot), memcpy(q.action, act_own[cell].action, sizeof q.action);
    q.pserial = act_own[cell].pserial, q.pframe = act_own[cell].pframe, memcpy(q.paction, act_own[cell].paction, sizeof q.paction);
    int ids[COOP_MAX_PLAYERS];
    char names[COOP_MAX_PLAYERS][17];
    int n = coop_net_players(ids, names, COOP_MAX_PLAYERS);
    for (int k = 0; k < n; k++) if (ids[k] > 0) coop_ctr_send(ids[k], ENM_ACTXL, 0, &q, sizeof q);
    uint32_t ns = atomic_fetch_add_explicit(&n_act_sent, 1, memory_order_relaxed);
    char nm[48];
    if (ns < 20 || !((ns + 1) % 600) || act_say(0, actor))
        rt_log("coop: en: fx: %s %llx (run here): its AI's %s action %s told to its copies (%u told, %u actions noted)", coop_actor_name(actor, nm, sizeof nm),
               (unsigned long long)actor, q.slot, q.action, ns + 1, atomic_load(&n_act_noted));
    act_own[cell].sent_at = fr ? fr : 1;
}
static void copy_skl_act(Cpu *c, uint64_t actor, EnCell *m, int cell) {   // (the copy's pre-calc, after its AS slots)
    uint64_t xl = coop_rd_ptr(en_comps(actor) + 0x68), eu = xl ? coop_rd_ptr(xl + 0x70) : 0, su = xl ? coop_rd_ptr(xl + 0x78) : 0;
    if (!xl) return;
    uint32_t agen = atomic_load_explicit(&m->gen, memory_order_relaxed);   // (a new actor at a freed one's address: copy_as_make)
    if (act_copy[cell].actor != actor || act_copy[cell].gen != agen) {
        memset(&act_copy[cell], 0, sizeof act_copy[cell]);
        act_copy[cell].actor = actor, act_copy[cell].gen = agen;
        int first;
        act_copy[cell].nskl = (int8_t)skl_count(eu, su, &first), act_copy[cell].skl_rec = (int8_t)first;
        act_copy[cell].rec = -1, act_copy[cell].wrote = -1;   // (wrote: the frame this game last wrote, -1 none)
    }
    uint32_t fno = coop_sess_frame_no();
    if (act_copy[cell].nskl > 0 && as_over[cell] != (fno ? fno : 1)) {
        _Alignas(16) uint8_t fp[0x90] = {0};   // (our poll: what main+0x2b80194 reads of one, above)
        uint32_t base = (uint32_t)act_copy[cell].skl_rec, cnt = (uint32_t)act_copy[cell].nskl;
        uint64_t last = (uint64_t)(uintptr_t)act_copy[cell].skl_last;
        memcpy(fp + 0x28, &base, 4), memcpy(fp + 0x60, &cnt, 4), memcpy(fp + 0x68, &last, 8), memcpy(fp + 0x80, &actor, 8);
        coop_guest_call(c, MOD_MAIN_BASE + 0x2b80194, (uint64_t)(uintptr_t)fp, 0, 0, 0);
        uint32_t k = atomic_fetch_add_explicit(&n_skl, 1, memory_order_relaxed);
        if (k < 3 || !((k + 1) % 0x4000)) rt_log("coop: en: fx: a copy's XLink users given its Skl slots (%u so far)", k + 1);
    }
    int16_t i = atomic_load(&m->en);
    if (i < 0 || i >= EN_N || !en_tab[i].used) return;
    uint32_t fr = coop_sess_frame_no();
    if (fr - act_copy[cell].look >= 6) {   // (the owner's latest word, every 6 frames: the transport's latest slot takes its lock)
        act_copy[cell].look = fr;
        int owner = en_peer_id(en_tab[i].owner);
        MActXl q;
        uint64_t age = ~0ull;
        int got = owner > 0 && coop_ctr_latest(owner, ENM_ACTXL, en_state_key(en_tab[i].id) ^ ACTXL_KEY, &q, sizeof q, &age) == (int)sizeof q &&
                  q.epoch == en_tab[i].epoch && enid_eq(q.id, en_tab[i].id) && q.frame <= ACTXL_FRAME_MAX;
        if (got && q.step >= 0.05f && q.step < 8.0f) act_copy[cell].step = q.step;   // (its owner's AI frame's step, from any word)
        if (act_heard[cell].actor != actor || act_heard[cell].gen != en_tab[i].gen)
            memset(&act_heard[cell], 0, sizeof act_heard[cell]);   // (a new enemy on the cell: not its last one's word)
        if (got && age != ~0ull) {   // (its owner's newest Act action and when it reached this game, for a take-over's judge: en_fx_owner_act_interrupt)
            q.action[sizeof q.action - 1] = 0;
            act_heard[cell].actor = actor, act_heard[cell].gen = en_tab[i].gen;
            act_heard[cell].at_ns = plat_now_ns() - age;
            snprintf(act_heard[cell].action, sizeof act_heard[cell].action, "%s", q.action);
        }
        if (got && q.serial == act_copy[cell].serial && act_copy[cell].rec >= 0 && act_copy[cell].action[0] && act_copy[cell].step > 0.0f) {
            // (the same action told again, once a second: its frame then, plus its steps since this game heard it at
            // about 60 pre-calcs a second, against the copy's. Behind by more than 3 steps: moved forward to it (the
            // triggers between come as they are crossed). Ahead: held one pre-calc a look, never moved back, as a frame
            // lower than the record's last is the action gone back to the trigger pass, which stops its fired events.)
            uint64_t af = age / 16666667ull;
            if (af > 120) af = 120;   // (a word kept over 2 s: its frame not run further than that)
            float want = (float)q.frame + act_copy[cell].step * (float)af, slack = 3.0f * act_copy[cell].step;
            if (want > act_copy[cell].frame + slack) act_copy[cell].frame = want - act_copy[cell].step, atomic_fetch_add_explicit(&n_act_resync, 1, memory_order_relaxed);
            else if (act_copy[cell].frame > want + slack) act_copy[cell].hold = 1, atomic_fetch_add_explicit(&n_act_held, 1, memory_order_relaxed);
        }
        if (got && q.serial != act_copy[cell].serial) {
            q.slot[sizeof q.slot - 1] = 0, q.action[sizeof q.action - 1] = 0;
            int r = xl_slot_rec(eu, q.slot);
            if (r < 0) r = xl_slot_rec(su, q.slot);
            uint32_t had = act_copy[cell].serial;
            act_copy[cell].serial = q.serial;
            q.paction[sizeof q.paction - 1] = 0;
            // (the action before it, which this game has not named: given first, at its own frame (MActXl). Only once
            // a word has been heard here (had): a copy's first word names its current action alone, as before)
            if (r >= 0 && had && q.pserial && (int32_t)(q.pserial - had) > 0 && q.pserial != q.serial && q.paction[0] && q.pframe <= ACTXL_FRAME_MAX) {
                if (act_copy[cell].rec == r && !strcmp(act_copy[cell].action, q.paction)) {   // (the same action again: ended first, as below)
                    if (eu && xl_slot_rec(eu, q.slot) == r) coop_guest_call(c, MOD_MAIN_BASE + 0x2b93fc, eu + 0xb0, (uint64_t)(uint32_t)r, 0, 0);
                    if (su && xl_slot_rec(su, q.slot) == r) coop_guest_call(c, MOD_MAIN_BASE + 0x2b93fc, su + 0xb0, (uint64_t)(uint32_t)r, 0, 0);
                }
                memcpy(act_copy[cell].action, q.paction, sizeof act_copy[cell].action);
                act_copy[cell].rec = (int8_t)r;
                coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b308, xl, (uint64_t)(uintptr_t)act_copy[cell].action, q.pframe, (uint64_t)(uint32_t)r);
                uint32_t k = atomic_fetch_add_explicit(&n_act_prev, 1, memory_order_relaxed);
                char nm[48];
                if (k < 20 || !((k + 1) % 600))
                    rt_log("coop: en: fx: the copy %s %llx: its owner's %s action %s, left before this game heard it, given to its XLink users at frame %u before %s (%u so given)", coop_actor_name(actor, nm, sizeof nm),
                           (unsigned long long)actor, q.slot, q.paction, q.pframe, q.action, k + 1);
            }
            if (r >= 0) {
                // (the same action again, its owner's frame gone back: main+0x253998 first ends the record's action
                // (main+0x2b93fc on each user's +0xb0: main+0x2b9544 stops its held events and clears the record's
                // action, +0x30) and then names it, so its frame-0 triggers come again; naming alone is nothing when
                // the record holds that action already (main+0x288df0) [read]. The Construct Lookout's Run (Act Walk,
                // Run, Turn, WalkBackwards, all Run at frame 0, named from main+0x2890c0) came 20 more by its owner in
                // build/moves-sp2.)
                if (act_copy[cell].rec == r && !strcmp(act_copy[cell].action, q.action)) {
                    // (only on a user that holds that slot at that record, as main+0x253998 ends it only on the users its
                    // slot masks name (+0x34, +0x38): main+0x2b93fc ends record 0 for an index past a user's records)
                    if (eu && xl_slot_rec(eu, q.slot) == r) coop_guest_call(c, MOD_MAIN_BASE + 0x2b93fc, eu + 0xb0, (uint64_t)(uint32_t)r, 0, 0);
                    if (su && xl_slot_rec(su, q.slot) == r) coop_guest_call(c, MOD_MAIN_BASE + 0x2b93fc, su + 0xb0, (uint64_t)(uint32_t)r, 0, 0);
                    atomic_fetch_add_explicit(&n_act_reentered, 1, memory_order_relaxed);
                }
                memcpy(act_copy[cell].action, q.action, sizeof q.action);   // (kept here: the users are given this name)
                // (named at its owner's frame when it was told, not that plus its time on the way: a trigger at an
                // action's frame 0 alone, the Stal Bokoblins' Roar_Blow_Allways on Act Wait 0..0, fires only for a
                // record named at 0, and the copies named theirs at 1 to 5, the 6-frame look and the wire's delay,
                // and made about a third of their owners' in build/act-stal and act2-stal. Its effects come that
                // late, as its other slots' do.)
                act_copy[cell].rec = (int8_t)r, act_copy[cell].frame = (float)q.frame, act_copy[cell].wrote = (int32_t)q.frame, act_copy[cell].yield = 0;
                (void)age;
                coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b308, xl, (uint64_t)(uintptr_t)act_copy[cell].action, q.frame, (uint64_t)(uint32_t)r);
                uint32_t k = atomic_fetch_add_explicit(&n_act_applied, 1, memory_order_relaxed);
                char nm[48];
                if (k < 20 || !((k + 1) % 600) || act_say(1, actor))
                    rt_log("coop: en: fx: the copy %s %llx: its owner's %s action %s given to its XLink users at frame %u, moved %.2f a pre-calc (%u given, %u of them the same action again, ended first; frames moved up to the owner's %u times, held %u times)", coop_actor_name(actor, nm, sizeof nm),
                           (unsigned long long)actor, q.slot, q.action, q.frame, act_copy[cell].step > 0.0f ? act_copy[cell].step : 1.0f, k + 1, atomic_load(&n_act_reentered),
                           atomic_load(&n_act_resync), atomic_load(&n_act_held));
                return;
            }
            if (act_say(2, actor)) {
                char nm[48];
                rt_log("coop: en: fx: the copy %s %llx: its owner's %s action %s has no record of that slot in its users (effect user %llx, sound user %llx)", coop_actor_name(actor, nm, sizeof nm),
                       (unsigned long long)actor, q.slot, q.action, (unsigned long long)eu, (unsigned long long)su);
            }
        }
    }
    // (moved by its owner's step, one a pre-calc before any is heard; held a pre-calc when ahead of its owner; left to
    // another writer once the record's frame is found other than the one written last, xl_frame_ok. It is checked
    // against wrote, not frame: a resync above moves frame without a write)
    if (act_copy[cell].rec >= 0 && act_copy[cell].action[0] && xl_frame_ok(actor, xl, act_copy[cell].rec, act_copy[cell].wrote, &act_copy[cell].yield, "Act")) {
        if (act_copy[cell].hold) act_copy[cell].hold = 0;   // (ahead of its owner: this pre-calc's step left out)
        else act_copy[cell].frame += act_copy[cell].step > 0.0f ? act_copy[cell].step : 1.0f;
        act_copy[cell].wrote = (int32_t)act_copy[cell].frame;
        coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b374, xl, (uint64_t)(uint32_t)act_copy[cell].wrote, (uint64_t)(uint32_t)act_copy[cell].rec, 0);
    }
}
// ---- A copy's material animations (ENM_MATPH; the lead's Zonai items, 2026-11-26) ----------------------------------
// The XLink poll's part main+0x2b80360 names and moves the users' Mat slots (their index after the AS and Skl groups)
// from the model's animation player: main+0x2be374 (the actor's [+0x228]+8 model unit, its +0x28) +0x40, its material
// animations' count the u16 at +0xfa, their entries at +0x50 (0x20 bytes each, +0x48 of them at most), each one's
// animation id at +0 (its name by main+0x2836f8c) and its frame the float at [[[[entry+0x10]]+8]]; a changed id is named
// (main+0x2b7b308), an unchanged one's frame moved (main+0x2b7b374) [read: Ghidra; main+0x1b5707c reads the same frame
// for its query]. That float is the animation's own frame, which its player steps and wraps at the loop's end [guess:
// the chain has the shape of an animation object's frame-control pointer at +8; no symbol names it]. Each game plays a
// copy's material animations on its own clock, so a looping one runs at its own phase: the Zonai constructs'
// Mat[0]/StringLoop (its frame-0 PowerStedy, ZonauPower_Steady) wrapped 1.8 s from its owner's on a Flux Construct and
// about 10 s on a Zonai Golem in build/night-moves/Zonau_Robot and Zonau_Golem, the copies' glow pulsing apart with it.
// Each game keeps, per entry, its frame's rate (frames a second, from its steps between pre-calcs) and its loop length,
// known once two wraps in a row gave the same length (a wrap from frame f0 to f1 after dt is a loop of f0 + rate*dt - f1
// frames: a one-shot restarted midway under its id gives another length, which forgets it). Both games keep this
// (mat_track), so the record's "mph" carries each entry's id, frame, rate and loop for check.py's mph judge.
// The owner tells each entry's id, frame, rate and loop with its frame's stamp every 10 frames; the copy's game, on an
// entry of the same id, moves the frame to its owner's at the time this game shows that owner at (coop_enemy_shot.c
// en_shot_T_of, the time its actions and poses are shown at: the frame told plus its rate times that time less the
// stamp) when it is more than 0.1 s behind, through the loop's end when it is ahead by more and the loop is known (one
// wrap, as its own would make). With no loop known it is only moved forward: a frame lower than the record's last is
// the action gone back to the trigger pass, which fires the slot's frame-0 triggers again.
// Where it is moved (PLAN.md D84): that float is an output. Each AS update the slot setter (main+0x441970) puts the material
// node's frame into it, so a frame written there was gone by the next: of a copy's four Constructs in build/rune2-1201/
// Zonau_Robot_D none was moved in 90 s, 19 to 95 frames behind its owner, but for the seconds its game stood in a menu,
// and those were taken back as it ran again (A's 187.8 at 39029, 128.5 at 39030). So the node's own time is put there
// (coop_enemy_copy.c en_mat_node), and the loop is the node's length, known at once.
// On by default since build/matph-zr (Zonau_Robot_D, 2026-11-26): the four Construct copies owned in A at -0.14 to
// -0.27 s from their owner's glow phase over 35 pairs each, against +4.63 to +4.69 s without it (build/zr-fan).
#define MATPH_N 4
#define MATPH_KEY 0x4d41545000000000ull
typedef struct { uint64_t key; Enid id; uint32_t epoch; uint8_t n, pad[3]; int64_t ns; uint32_t mid[MATPH_N]; float frame[MATPH_N], rate[MATPH_N], loop[MATPH_N]; } MMatPh;
static struct { uint64_t actor; uint32_t gen; uint64_t ns; uint32_t mid[MATPH_N]; float last[MATPH_N], rate[MATPH_N], cand[MATPH_N], loop[MATPH_N]; uint8_t n; } mat_trk[4096];
static struct { uint64_t actor; uint32_t sent_at; } mat_own[4096];
static struct { uint64_t actor; uint32_t look; } mat_copy[4096];
static _Atomic uint32_t n_mat_sent, n_mat_moved, n_mat_wrapped, n_mat_other, n_mat_nonode, n_mat_loops, n_mat_forgot;
static int mat_entries(uint64_t actor, uint64_t *arr) {   // (the player's material animations: their count, their entries)
    uint64_t c8 = en_comps(actor) ? coop_rd_ptr(en_comps(actor) + 8) : 0, vt = c8 ? coop_rd_ptr(c8) : 0;
    // (main+0x2be374 returns the unit's +0x28 when its +0xf0 virtual is the plain one, main+0xb2d7c0; any other is not read)
    if (!vt || coop_rd_ptr(vt + 0xf0) != MOD_MAIN_BASE + 0xb2d7c0) return 0;
    uint64_t u = coop_rd_ptr(c8 + 0x28), p = u ? coop_rd_ptr(u + 0x40) : 0;
    uint16_t n = 0;
    uint32_t cap = 0;
    if (!p || !coop_rd(p + 0xfa, &n, 2) || !coop_rd(p + 0x48, &cap, 4)) return 0;
    *arr = coop_rd_ptr(p + 0x50);
    int k = n < cap ? n : (int)cap;
    return *arr ? (k < MATPH_N ? k : MATPH_N) : 0;
}
static uint64_t mat_frame_at(uint64_t entry) {   // (the float's address, [[[[entry+0x10]]+8]]; 0 not read)
    uint64_t a = coop_rd_ptr(entry + 0x10), b = a ? coop_rd_ptr(a) : 0, c = b ? coop_rd_ptr(b) : 0;
    uint64_t f = c ? coop_rd_ptr(c + 8) : 0;
    return f > 0x10000 ? f : 0;
}
static int mat_read(uint64_t arr, int k, uint32_t *id, float *f, uint64_t *fa) {
    *fa = mat_frame_at(arr + 0x20ull * (uint64_t)k);
    return coop_rd(arr + 0x20ull * (uint64_t)k, id, 4) && *fa && coop_rd(*fa, f, 4) && isfinite(*f);
}
// Once a pre-calc, owner's and copy's (its own frames, before any move): each entry's rate and loop.
static void mat_track(uint64_t actor, int cell, uint32_t gen) {
    uint64_t now = coop_sess_frame_ns();
    if (mat_trk[cell].actor != actor || mat_trk[cell].gen != gen)
        memset(&mat_trk[cell], 0, sizeof mat_trk[cell]), mat_trk[cell].actor = actor, mat_trk[cell].gen = gen;
    if (now == mat_trk[cell].ns) return;
    double dt = mat_trk[cell].ns ? (double)(now - mat_trk[cell].ns) / 1e9 : 0.0;
    uint64_t arr = 0, fa;
    int n = mat_entries(actor, &arr);
    for (int k = 0; k < n; k++) {
        uint32_t id = 0;
        float f = 0, *rt = &mat_trk[cell].rate[k], *cd = &mat_trk[cell].cand[k], *lp = &mat_trk[cell].loop[k];
        if (!mat_read(arr, k, &id, &f, &fa)) { n = k; break; }
        float last = mat_trk[cell].last[k];
        if (k >= mat_trk[cell].n || id != mat_trk[cell].mid[k]) *rt = 0, *cd = 0, *lp = 0;
        else if (dt > 0.0 && dt <= 0.2) {
            float step = *rt * (float)dt;
            if (f > last && f - last < 8.0f) *rt = (f - last) / (float)dt;
            else if (f < last && *rt > 0.0f && f <= step + 0.5f) {   // (a wrap to the start: the loop it closes)
                float L = last + step - f, tol = step > 1.0f ? step : 1.0f;
                if (L > 1.0f && *cd > 0.0f && fabsf(L - *cd) <= tol) {
                    if (*lp <= 0.0f) atomic_fetch_add_explicit(&n_mat_loops, 1, memory_order_relaxed);
                    *lp = L;
                } else if (*lp > 0.0f) *lp = 0, atomic_fetch_add_explicit(&n_mat_forgot, 1, memory_order_relaxed);
                *cd = L;
            } else if (f < last) {   // (gone back by more than a wrap: a restart, no loop told)
                if (*lp > 0.0f) atomic_fetch_add_explicit(&n_mat_forgot, 1, memory_order_relaxed);
                *cd = 0, *lp = 0;
            }
        }
        mat_trk[cell].mid[k] = id, mat_trk[cell].last[k] = f;
    }
    mat_trk[cell].n = (uint8_t)n, mat_trk[cell].ns = now;
}
// For coop_check.c (reads only): each entry's id, frame, and its game's rate and loop (0: not known).
int en_read_mat(uint64_t actor, const EnCell *m, uint32_t id[MATPH_N], float fr[MATPH_N], float rate[MATPH_N], float loop[MATPH_N]) {
    uint64_t arr = 0, fa;
    int n = mat_entries(actor, &arr), cell = m ? (int)(m - en_map) & 4095 : -1;
    int known = cell >= 0 && mat_trk[cell].actor == actor;
    for (int k = 0; k < n; k++) {
        id[k] = 0, fr[k] = 0, rate[k] = 0, loop[k] = 0;
        if (!mat_read(arr, k, &id[k], &fr[k], &fa)) return k;
        if (known && k < mat_trk[cell].n && mat_trk[cell].mid[k] == id[k]) rate[k] = mat_trk[cell].rate[k], loop[k] = mat_trk[cell].loop[k];
    }
    return n;
}
static void matph_send(uint64_t actor, EnCell *m) {   // (the owner's pre-calc)
    int cell = (int)(m - en_map) & 4095;
    int16_t i = atomic_load(&m->en);
    if (i < 0 || i >= EN_N || !en_tab[i].used) return;
    mat_track(actor, cell, en_tab[i].gen);
    uint32_t fr = coop_sess_frame_no();
    if (mat_own[cell].actor == actor && fr - mat_own[cell].sent_at < 10) return;
    uint64_t arr = 0, fa;
    int n = mat_entries(actor, &arr);
    MMatPh q = {0};
    for (int k = 0; k < n; k++) {
        if (!mat_read(arr, k, &q.mid[k], &q.frame[k], &fa)) { n = k; break; }
        if (k < mat_trk[cell].n && mat_trk[cell].mid[k] == q.mid[k]) q.rate[k] = mat_trk[cell].rate[k], q.loop[k] = mat_trk[cell].loop[k];
    }
    if (!n) return;
    q.id = en_tab[i].id, q.epoch = en_tab[i].epoch, q.key = en_state_key(q.id) ^ MATPH_KEY, q.n = (uint8_t)n, q.ns = (int64_t)coop_sess_frame_ns();
    int ids[COOP_MAX_PLAYERS];
    char names[COOP_MAX_PLAYERS][17];
    int np = coop_net_players(ids, names, COOP_MAX_PLAYERS);
    for (int k = 0; k < np; k++) if (ids[k] > 0) coop_ctr_send(ids[k], ENM_MATPH, 0, &q, sizeof q);
    mat_own[cell].actor = actor, mat_own[cell].sent_at = fr;
    uint32_t ns = atomic_fetch_add_explicit(&n_mat_sent, 1, memory_order_relaxed);
    if (ns < 3 || !((ns + 1) % 20000)) { char nm[48]; rt_log("coop: en: fx: %s %llx (run here): its %d material animations told to its copies (%u told; copies moved to it %u times, %u through the loop's end, %u entries of another id, %u with no node of their own step; %u loops known, %u forgotten)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, n, ns + 1, atomic_load(&n_mat_moved), atomic_load(&n_mat_wrapped), atomic_load(&n_mat_other), atomic_load(&n_mat_nonode), atomic_load(&n_mat_loops), atomic_load(&n_mat_forgot)); }
}
static void copy_matph(uint64_t actor, EnCell *m, int cell) {   // (the copy's pre-calc)
    int16_t i = atomic_load(&m->en);
    if (i < 0 || i >= EN_N || !en_tab[i].used) return;
    mat_track(actor, cell, en_tab[i].gen);
    uint32_t fr = coop_sess_frame_no();
    if (mat_copy[cell].actor == actor && fr - mat_copy[cell].look < 6) return;   // (every 6 frames: the latest slot takes its lock)
    mat_copy[cell].actor = actor, mat_copy[cell].look = fr;
    int owner = en_peer_id(en_tab[i].owner);
    MMatPh q;
    uint64_t age = ~0ull;
    if (owner <= 0 || coop_ctr_latest(owner, ENM_MATPH, en_state_key(en_tab[i].id) ^ MATPH_KEY, &q, sizeof q, &age) != (int)sizeof q
        || q.epoch != en_tab[i].epoch || !enid_eq(q.id, en_tab[i].id) || q.n > MATPH_N) return;
    if (age / 16666667ull > 30) return;   // (a word over half a second old here: its owner gone quiet, not run on)
    int64_t en_shot_T_of(int id);   // coop_enemy_shot.c: the time on the owner's clock this game shows it at, 0 not known
    int64_t T = en_shot_T_of(owner);
    if (!T || !q.ns) return;
    float dt = (float)((double)(T - q.ns) / 1e9);   // (the owner's word's age at the time shown: its flight and its wait)
    if (dt < -0.5f || dt > 0.5f) return;
    uint64_t arr = 0, fa;
    int n = mat_entries(actor, &arr);
    // (each copy entry takes its owner's entry of the same id, wherever it stands in the owner's list: the two lists can
    // hold their entries in another order or one more, as build/beh-night-zonaurobot-shield-flame's Flux Construct at
    // 193719.0, the owner A's [589824, none] against its copy's [393216, 589824] [inferred: the copy still playing a Mat
    // action its owner had left]. Taken by place, that game counted 11 entries of another id and moved none. 0xffffffff,
    // no animation, is never matched)
    uint8_t used = 0;
    for (int k = 0; k < n; k++) {
        uint32_t id = 0;
        float cur = 0;
        if (!mat_read(arr, k, &id, &cur, &fa) || id == 0xffffffffu) continue;
        int j = 0;
        while (j < q.n && (q.mid[j] != id || (used >> j & 1))) j++;
        if (j >= q.n) { atomic_fetch_add_explicit(&n_mat_other, 1, memory_order_relaxed); continue; }
        used |= (uint8_t)(1u << j);
        float rt = q.rate[j], L = 0, t = 0;
        int loops = 0;
        uint64_t en_mat_node(uint64_t actor, int k, uint32_t id, float *t, float *len, int *loops);   // coop_enemy_copy.c
        void en_mat_node_put(uint64_t nd, float t, float nt, float len);
        uint64_t nd = en_mat_node(actor, k, id, &t, &L, &loops);
        if (!nd) { atomic_fetch_add_explicit(&n_mat_nonode, 1, memory_order_relaxed); continue; }
        if (!(rt > 0.0f && rt < 480.0f) || !isfinite(q.frame[j]) || !(L > 1.0f)) continue;
        cur = t;
        float want = q.frame[j] + rt * dt, slack = 0.1f * rt, d;
        if (loops) {
            want = fmodf(want, L);
            if (want < 0.0f) want += L;
            d = fmodf(want - cur, L);
            if (d < 0.0f) d += L;
            if (d <= slack || d >= L - slack) continue;   // (in step, or a little ahead: left)
            if (want < cur) atomic_fetch_add_explicit(&n_mat_wrapped, 1, memory_order_relaxed);
        } else if (want < 0.0f || want >= L || (d = want - cur) <= slack) continue;   // (one that does not loop: only moved forward)
        en_mat_node_put(nd, t, want, loops ? L : 1e9f);
        atomic_fetch_add_explicit(&n_mat_moved, 1, memory_order_relaxed);
    }
}
// ---- A copy's request slots (the lead's item of 2026-11-26: the heron's Feather, build/beh-live-two-hand and beh-live-bow) ----
// A heron's ELink user (Animal_Heron_B, read in ELink2/elink2.Product.140.belnk) has one slot, メインステート
// (MainState), with three actions: 空中死亡 (death in the air) and 通常死亡 (death) make Feather and Feather_NoSpeed, and
// 逃走 (flight) makes Feather from frame 0. Its owner's game made it from the naming (main+0x288df0, the emit's caller
// main+0x2890c0) and its copy's game never did: each heron's effects found fell to 83-89 %, one Feather short.
// The XLink component (the actor's components +0x298, main+0x194fa44) names that slot only on request: its setter
// main+0x1b95a58 takes {slot name, action name}, looks the slot up among the component's slots +0x28.. (+0x29 of them;
// names at +0x68, +0x60 of them), and when the action is another one, sets the slot's entry ([+0x48][k]) +0xc, its frame
// counter, to 0 and +0x10 to the action's name, and names the users' record k at frame 0 (main+0x1b94504). The
// component's update (main+0x2526e4) then moves that slot's frame by one an update [read]. The callers seen are the
// AI's actions, through the request object at +0x58 of the action's owner (main+0x2262f9c and main+0x23428f0 ask
// メインステート for オン, オフ, 静止, 移動); 逃走 is in no AI, Logic or animal pack file nor in the program, so who
// asks it is not read [inferred: an AI action, as a copy runs none]. A copy's component never hears the request, and
// a frame-0 trigger needs the naming itself.
// The setter does nothing else: its slot loop, the two writes and main+0x1b94504, which names record k on each user its
// slot masks (+0x34, +0x38) name, through main+0x2546ac and main+0x288df0 (the XLink naming and its one-shots) [read:
// f_7001b95a58]. It starts no AI. Any actor's request slots are carried, enemies' as well: a trigger on such a slot
// made by its owner alone is one of these.
// So the owner's game reads each request slot's entry at its pre-calc (up to 4: the action name at +0x10 and the frame at
// +0xc) and states a changed action at once, and the same word 10 and 30 frames on in case one is lost, never while the
// slot stands (ENM_XLREQ, latest-only, one key per slot; a copy made later hears none until the next change);
// the copy's game calls the same setter on its copy's component with that slot's own name and the owner's action, so
// the game's own code names it at frame 0 and moves its frame as the owner's does. The same action told again is
// nothing (the setter's own test), as on the owner. The action names are kept for good in a pool of their own (the
// component keeps the pointer it is given). Its effects come by the word's delay, as the Act slot's do. Counted.
#define XL_COMP_OFF 0x298       // (the actor's components: its XLink component, main+0x194fa44)
#define FN_XLREQ_SET 0x1b95a58  // (component, {slot name, action name}): main+0x1b95a58
#define XLREQ_KEY 0x584c524500000000ull
#define XLREQ_N 4               // (request slots carried per enemy)
typedef struct { uint64_t key; Enid id; uint32_t epoch, serial; int32_t frame; uint8_t k, pad[3]; char slot[24], action[48]; } MXlReq;
static struct { uint64_t actor; uint32_t gen; uint64_t act[XLREQ_N]; uint32_t serial[XLREQ_N], sent_at[XLREQ_N]; char name[XLREQ_N][48]; } xr_own[4096];
// (the copy's: the enemy it was kept for (actor, generation, id, epoch: a hand-over's new owner counts its serials
// from 1 again), the serial taken per slot, and whether a slot's first word was seen yet)
static struct { uint64_t actor; uint32_t gen, epoch; Enid id; uint32_t look, serial[XLREQ_N]; uint8_t seen[XLREQ_N]; } xr_copy[4096];
static _Atomic uint32_t n_xr_noted, n_xr_sent, n_xr_bad, n_xr_applied, n_xr_slotdiff, n_xr_full, n_xr_empty, n_xr_base;
// (a first word is a change to ask only when it is fresh: its owner's slot frame when it was sent plus its age here
// within XLREQ_FRESH frames. The owner tells a change at its frame 0 to 2 and again 10 and 30 frames on; an older one
// is the owner's standing action, which a copy made later, or one just handed over, takes as it is and does not ask:
// its owner's game made that action's triggers long before this copy was there)
#define XLREQ_FRESH 45
// (the actor's XLink component and its request slots: the first index and how many, up to XLREQ_N; 0 none. Its +0x70
// is the actor and its +0x80 the users' holder the rest of this file reads, else it is not taken)
static uint64_t xlreq_comp(uint64_t actor, int *first, int *n) {
    uint64_t comps = en_comps(actor), comp = comps ? coop_rd_ptr(comps + XL_COMP_OFF) : 0;
    int8_t f = 0;
    uint8_t cnt = 0;
    uint32_t nsl = 0;
    if (comp < 0x10000 || coop_rd_ptr(comp + 0x70) != actor || coop_rd_ptr(comp + 0x80) != coop_rd_ptr(comps + 0x68) ||
        !coop_rd(comp + 0x28, &f, 1) || !coop_rd(comp + 0x29, &cnt, 1) || !coop_rd(comp + 0x60, &nsl, 4) || f < 0 || !cnt || (uint32_t)f + cnt > nsl)
        return 0;
    *first = f, *n = cnt > XLREQ_N ? XLREQ_N : cnt;
    return comp;
}
static int xlreq_text(uint64_t p, char *out, int max) {   // (a name the game holds: 1 when it ends within max and has no control byte)
    if (p < 0x10000 || !coop_rd(p, out, (size_t)max - 1)) return 0;
    out[max - 1] = 0;
    for (int i = 0; i < max - 1; i++) { if (!out[i]) return 1; if ((uint8_t)out[i] < 0x20) return 0; }
    return 0;
}
static int xlreq_slot(uint64_t comp, int k, char *out, int max) { uint64_t t = coop_rd_ptr(comp + 0x68); return t && xlreq_text(coop_rd_ptr(t + 8ull * (uint32_t)k), out, max); }
static int xlreq_say(int kind, uint64_t actor) {   // (the first three of each kind for each actor name, as the Act lines)
    static struct { uint32_t h; uint8_t n[2]; } tab[128];
    static PlatMutex lk = PLAT_MUTEX_INIT;
    char nm[48];
    uint32_t h = 2166136261u;
    for (const char *q = coop_actor_name(actor, nm, sizeof nm); q && *q; q++) h = (h ^ (uint8_t)*q) * 16777619u;
    int say = 0;
    plat_mutex_lock(&lk);
    for (int i = 0; i < 128; i++) {
        if (tab[i].h && tab[i].h != h) continue;
        tab[i].h = h;
        if (tab[i].n[kind & 1] < 3) tab[i].n[kind & 1]++, say = 1;
        break;
    }
    plat_mutex_unlock(&lk);
    return say;
}
static void xlreq_send(uint64_t actor, EnCell *m) {   // (the owner's pre-calc)
    int cell = (int)(m - en_map) & 4095;
    int16_t i = atomic_load(&m->en);
    if (i < 0 || i >= EN_N || !en_tab[i].used) return;
    int first = 0, n = 0;
    uint64_t comp = xlreq_comp(actor, &first, &n), ents = comp ? coop_rd_ptr(comp + 0x48) : 0;
    if (!ents) return;
    if (xr_own[cell].actor != actor || xr_own[cell].gen != en_tab[i].gen) {   // (a new enemy on this cell: none of its last one's words)
        memset(&xr_own[cell], 0, sizeof xr_own[cell]);
        xr_own[cell].actor = actor, xr_own[cell].gen = en_tab[i].gen;
    }
    uint32_t fr = coop_sess_frame_no();
    for (int j = 0; j < n; j++) {
        int k = first + j;
        uint64_t e = coop_rd_ptr(ents + 8ull * (uint32_t)k), ap = e ? coop_rd_ptr(e + 0x10) : 0;
        if (!e || !ap) continue;   // (never asked: nothing to tell)
        if (ap != xr_own[cell].act[j]) {
            char an[48];
            if (!xlreq_text(ap, an, sizeof an)) { atomic_fetch_add_explicit(&n_xr_bad, 1, memory_order_relaxed); continue; }   // (read again next pre-calc: the pointer is kept only once its name is read)
            xr_own[cell].act[j] = ap;
            if (!strcmp(an, xr_own[cell].name[j]) && xr_own[cell].serial[j]) continue;   // (the same name at another pointer: no new request)
            memcpy(xr_own[cell].name[j], an, sizeof an);
            xr_own[cell].serial[j]++, xr_own[cell].sent_at[j] = 0;
            atomic_fetch_add_explicit(&n_xr_noted, 1, memory_order_relaxed);
        }
        // (told at the change, and the same word again 10 and 30 frames on, then not: a lost word costs no request, and
        // nothing is sent while the slot stands. sent_at counts the sends of this serial in its top byte)
        uint32_t sends = xr_own[cell].sent_at[j] >> 24, at = xr_own[cell].sent_at[j] & 0xffffff;
        if (!xr_own[cell].serial[j] || sends >= 3 || (sends && ((fr - at) & 0xffffff) < (sends == 1 ? 10u : 30u))) continue;
        MXlReq q;
        memset(&q, 0, sizeof q);
        q.id = en_tab[i].id, q.epoch = en_tab[i].epoch, q.serial = xr_own[cell].serial[j], q.k = (uint8_t)k;
        q.key = en_state_key(q.id) ^ XLREQ_KEY ^ (uint64_t)j;
        coop_rd(e + 0xc, &q.frame, 4);
        memcpy(q.action, xr_own[cell].name[j], sizeof q.action);
        if (!xlreq_slot(comp, k, q.slot, sizeof q.slot)) continue;
        int ids[COOP_MAX_PLAYERS];
        char names[COOP_MAX_PLAYERS][17];
        int np = coop_net_players(ids, names, COOP_MAX_PLAYERS);
        for (int p = 0; p < np; p++) if (ids[p] > 0) coop_ctr_send(ids[p], ENM_XLREQ, 0, &q, sizeof q);
        uint32_t ns = atomic_fetch_add_explicit(&n_xr_sent, 1, memory_order_relaxed);
        char nm[48];
        if (!sends && (ns < 20 || xlreq_say(0, actor)))
            rt_log("coop: en: fx: %s %llx (run here): its request slot %d %s holds %s at frame %d, told to its copies (%u sent, %u changes noted, %u names not read)", coop_actor_name(actor, nm, sizeof nm),
                   (unsigned long long)actor, k, q.slot, q.action, q.frame, ns + 1, atomic_load(&n_xr_noted), atomic_load(&n_xr_bad));
        if (!sends) at = fr;   // (the change's frame: the repeats are timed from it)
        xr_own[cell].sent_at[j] = ((sends + 1) << 24) | (at & 0xffffff);
    }
}
// (an action name kept for good: the component keeps the pointer it is given. 256 names in all, and at most
// XLREQ_PEER_N added by any one player, so one game's stream of distinct names cannot take the others' room)
#define XLREQ_PEER_N 48
static const char *xlreq_pool(const char *s, int peer) {
    static char pool[256][48];
    static int used, by[COOP_MAX_PLAYERS + 1];
    static PlatMutex lk = PLAT_MUTEX_INIT;
    const char *r = NULL;
    int p = peer > 0 && peer <= COOP_MAX_PLAYERS ? peer : 0;
    plat_mutex_lock(&lk);
    for (int i = 0; i < used && !r; i++) if (!strcmp(pool[i], s)) r = pool[i];
    if (!r && used < 256 && by[p] < XLREQ_PEER_N) { snprintf(pool[used], sizeof pool[used], "%s", s); r = pool[used++], by[p]++; }
    plat_mutex_unlock(&lk);
    return r;
}
static void copy_xlreq(Cpu *c, uint64_t actor, EnCell *m, int cell) {   // (the copy's pre-calc)
    int16_t i = atomic_load(&m->en);
    if (i < 0 || i >= EN_N || !en_tab[i].used) return;
    if (xr_copy[cell].actor != actor || xr_copy[cell].gen != en_tab[i].gen || !enid_eq(xr_copy[cell].id, en_tab[i].id) || xr_copy[cell].epoch != en_tab[i].epoch) {
        memset(&xr_copy[cell], 0, sizeof xr_copy[cell]);   // (another enemy, or a hand-over: its words start again)
        xr_copy[cell].actor = actor, xr_copy[cell].gen = en_tab[i].gen, xr_copy[cell].id = en_tab[i].id, xr_copy[cell].epoch = en_tab[i].epoch;
    }
    uint32_t fr = coop_sess_frame_no();
    if (fr - xr_copy[cell].look < 6) return;   // (its owner's latest words, every 6 frames, as the Act slot's)
    xr_copy[cell].look = fr;
    int first = 0, n = 0, owner = en_peer_id(en_tab[i].owner);
    uint64_t comp = owner > 0 ? xlreq_comp(actor, &first, &n) : 0;
    if (!comp) return;
    for (int j = 0; j < n; j++) {
        MXlReq q;
        uint64_t age = 0;
        if (coop_ctr_latest(owner, ENM_XLREQ, en_state_key(en_tab[i].id) ^ XLREQ_KEY ^ (uint64_t)j, &q, sizeof q, &age) != (int)sizeof q ||
            q.epoch != en_tab[i].epoch || !enid_eq(q.id, en_tab[i].id) || q.serial == xr_copy[cell].serial[j])
            continue;
        xr_copy[cell].serial[j] = q.serial;
        q.slot[sizeof q.slot - 1] = 0, q.action[sizeof q.action - 1] = 0;
        int k = first + j;
        if (!xr_copy[cell].seen[j]) {   // (its first word: asked only when fresh, XLREQ_FRESH)
            xr_copy[cell].seen[j] = 1;
            uint64_t af = age / 16666667ull;
            if (q.frame < 0 || (uint64_t)q.frame + af > XLREQ_FRESH) {
                uint32_t kb = atomic_fetch_add_explicit(&n_xr_base, 1, memory_order_relaxed);
                char nm[48];
                if (kb < 20 || xlreq_say(1, actor))
                    rt_log("coop: en: fx: the copy %s %llx: its owner's request slot %d %s holds %s since its frame %d (%llu frames ago here): taken as it stands, not asked (%u so taken)",
                           coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, k, q.slot, q.action, q.frame, (unsigned long long)af, kb + 1);
                continue;
            }
        }
        char mine[24];
        uint64_t t = coop_rd_ptr(comp + 0x68), sp = t ? coop_rd_ptr(t + 8ull * (uint32_t)k) : 0;
        if (q.k != k || !xlreq_text(sp, mine, sizeof mine) || strcmp(mine, q.slot)) { atomic_fetch_add_explicit(&n_xr_slotdiff, 1, memory_order_relaxed); continue; }   // (another slot here: not given)
        if (!q.action[0]) { atomic_fetch_add_explicit(&n_xr_empty, 1, memory_order_relaxed); continue; }
        const char *an = xlreq_pool(q.action, owner);
        if (!an) { atomic_fetch_add_explicit(&n_xr_full, 1, memory_order_relaxed); continue; }
        _Alignas(16) uint64_t pair[2] = {sp, (uint64_t)(uintptr_t)an};   // (the slot's own name, as the setter compares it first)
        __uint128_t v[2];
        memcpy(v, c->v, sizeof v);
        coop_guest_call(c, MOD_MAIN_BASE + FN_XLREQ_SET, comp, (uint64_t)(uintptr_t)pair, 0, 0);
        memcpy(c->v, v, sizeof v);
        uint32_t ka = atomic_fetch_add_explicit(&n_xr_applied, 1, memory_order_relaxed);
        char nm[48];
        if (ka < 20 || !((ka + 1) % 600) || xlreq_say(1, actor))
            rt_log("coop: en: fx: the copy %s %llx: its owner's request slot %d %s action %s (its frame %d there) asked of its XLink component (%u asked, %u for another slot, %u empty, %u not kept: the pool full)",
                   coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, k, q.slot, q.action, q.frame, ka + 1, atomic_load(&n_xr_slotdiff),
                   atomic_load(&n_xr_empty), atomic_load(&n_xr_full));
    }
}
// ---- A copy's RagdollReaction slot (the lead's list after the spawn tours, 2026-11-25) -----------------------------
// The damage voices of many families hang on the XLink users' slot RagdollReaction [read: the SLink2 users' slot, action
// and trigger tables]: a Bokoblin's Vo_SmallDamage on HeadSmallDamage and HeadSmallDamage_WhileAttacking (and on Act
// Interrupt*), a Lizalfos's, a Yiga's and the Constructs' Vo_Damage_S on 追撃 and 反応なし. The XLink component's update
// (main+0x2526e4, its part main+0x254d10) names that slot from the actor's ragdoll controller: the reaction at the
// controller's +0x18 by its own name table (main+0x29c2278), or "no action", through main+0x1b94504 on both users.
// A copy is not hit (its owner's game takes the blow), so its controller never reacts and its users never heard the
// name: in the spawn tours the owners made Vo_SmallDamage 4 to 13 times a run and their copies none (moves-sp1
// Bokoblin_D, moves-sp2 Bokoblin_Archer; the owner's every one from main+0x288df0, the slot's naming).
// - The owner's pre-calc reads its users' RagdollReaction record (main+0x288df0 keeps the CRC32 of the name it was last
//   given at +0x20, the user's own action that name matched at +0x30, its name at that action's +0, and its frame at
//   +0x24) and tells each change (ENM_RAGXL, reliable, one a change): a start with the action's name, when the name is
//   one of a user's actions, else an end. The game names an action again only when it changes, so each start is one
//   firing of its triggers.
// - The copy's game names its own record (main+0x2b7b308, the frame 0, where these triggers sit) at its next pre-calc
//   and moves its frame by one each pre-calc while it holds it; an end names "no action", as the game's own does. A
//   start of the name the record already holds is named "no action" first, so it fires again, as the owner's did.
// - The copy's own naming of that slot is refused (en_rag_hook, at main+0x254d10's entry: its whole RagdollReaction
//   part, for a copy only), as coop_enemy_physfx.c refuses a ridden mount's own emits: a copy that shows a blow in its
//   own game (a hit reaction from coop_enemy_hitfx.c) would otherwise name its own reaction and play its voice beside
//   its owner's, which this carry plays. The part's last write, the FullDynamic byte at [component+0x258]+0x51, is not
//   made on a copy either [read: main+0x254d10; what reads that byte is not read].
// - One message a change, at most one an enemy a frame: the owner reads its record once a pre-calc, so a start and an
//   end within one frame are one sample, and a reaction makes two messages, its start and its end (the lead asked,
//   2026-11-25).
// - The record is looked up again every RAG_RETRY frames while not found: users still without their slots at an
//   enemy's first pre-calc would have had no record for its whole life (the reviewer's point, 2026-11-25).
// - An end is read from the record's action: the naming main+0x288df0 clears +0x30 when the name is none of the
//   user's actions ("no action") [read], so an ended reaction reads as an end, not as its old name again.
// - A start without a name is refused (counted), and an end always finds room: with the queue full it takes the place
//   of that enemy's own start still waiting, else of the oldest start waiting (whose voice is lost, counted as full),
//   so a dropped end never leaves a copy holding its reaction, its frame moved, until the next start. Counted in the
// "ragdoll reaction" lines.
#define RAG_RETRY 30
typedef struct { Enid id; uint32_t seq; uint8_t start, pad[3]; int32_t frame; char action[40]; } MRagXl;
static struct { uint64_t actor; uint32_t gen, crc, seq, tried; int32_t fr; int8_t rec; uint8_t rose; } rag_own[4096];   // (the owner's: its record's last name and frame)
static struct { uint64_t actor; uint32_t gen, named, frame, tried; int8_t rec; uint8_t held, yield; char action[40]; } rag_copy[4096];   // (the copy's: the name this carry gave its record)
static struct { _Atomic int cell; uint32_t frame; MRagXl q; } ragq[32];   // (told, waiting for the copy's pre-calc: cell + 1, 0 free, -1 being filled or taken)
static _Atomic uint32_t n_rag_sent, n_rag_taken, n_rag_named, n_rag_ended, n_rag_again, n_rag_own, n_rag_stale, n_rag_full, n_rag_norec, n_rag_noname, n_rag_endput;
static const char rag_none[] = "no action";
static uint64_t xl_rec(uint64_t U, int r) {   // (a user's record r, as xl_slots reads them; 0 none)
    uint32_t ix = 0, cnt = 0;
    if (U < 0x10000 || r < 0 || !coop_rd(U + 0xb0, &ix, 4)) return 0;
    uint64_t cur = coop_rd_ptr(U + 0xb8 + (ix == 1 ? 8 : 0)), arr = cur > 0x10000 ? coop_rd_ptr(cur + 0x38) : 0;
    if (!arr || !coop_rd(cur + 0x30, &cnt, 4) || (uint32_t)r >= cnt) return 0;
    uint64_t rec = coop_rd_ptr(arr + 8ull * (uint32_t)r);
    return rec > 0x10000 ? rec : 0;
}
static int rag_rec(uint64_t eu, uint64_t su) {
    int r = xl_slot_rec(eu, "RagdollReaction");
    return r >= 0 ? r : xl_slot_rec(su, "RagdollReaction");
}
static void rag_line(const char *what, const char *name, uint64_t actor, const char *action) {
    uint32_t k = atomic_load(&n_rag_sent) + atomic_load(&n_rag_named);
    static _Atomic uint32_t said;
    uint32_t s = atomic_fetch_add(&said, 1);
    if (s < 40 || !((s + 1) % 200))
        rt_log("coop: en: fx: ragdoll reaction: %s %llx %s '%s' (told %u, taken %u, named %u, ended %u, named again %u, copies' own namings refused %u, stale %u, queue full %u, ends put in a start's place %u, no record %u, starts without a name %u; %u)", name, (unsigned long long)actor, what, action,
               atomic_load(&n_rag_sent), atomic_load(&n_rag_taken), atomic_load(&n_rag_named), atomic_load(&n_rag_ended), atomic_load(&n_rag_again), atomic_load(&n_rag_own), atomic_load(&n_rag_stale),
               atomic_load(&n_rag_full), atomic_load(&n_rag_endput), atomic_load(&n_rag_norec), atomic_load(&n_rag_noname), k);
}
static void rag_send(uint64_t actor, EnCell *m) {   // (the owner's pre-calc)
    int cell = (int)(m - en_map) & 4095;
    int16_t i = atomic_load(&m->en);
    if (i < 0 || i >= EN_N || !en_tab[i].used) return;
    uint64_t xl = coop_rd_ptr(en_comps(actor) + 0x68), eu = xl ? coop_rd_ptr(xl + 0x70) : 0, su = xl ? coop_rd_ptr(xl + 0x78) : 0;
    if (!xl) return;
    uint32_t fno = coop_sess_frame_no();
    int fresh = rag_own[cell].actor != actor || rag_own[cell].gen != en_tab[i].gen;
    if (fresh || (rag_own[cell].rec < 0 && fno - rag_own[cell].tried >= RAG_RETRY)) {   // (a new enemy on this cell, or its record not found yet: its name now is not a change)
        if (fresh) memset(&rag_own[cell], 0, sizeof rag_own[cell]);
        rag_own[cell].actor = actor, rag_own[cell].gen = en_tab[i].gen, rag_own[cell].rec = (int8_t)rag_rec(eu, su), rag_own[cell].tried = fno;
        uint64_t r0 = xl_rec(su, rag_own[cell].rec);
        if (!r0) r0 = xl_rec(eu, rag_own[cell].rec);
        if (r0) coop_rd(r0 + 0x20, &rag_own[cell].crc, 4);
        return;
    }
    if (rag_own[cell].rec < 0) return;
    uint64_t rs = xl_rec(su, rag_own[cell].rec), re = xl_rec(eu, rag_own[cell].rec);
    uint32_t crc = 0;
    if (!(rs && coop_rd(rs + 0x20, &crc, 4)) && !(re && coop_rd(re + 0x20, &crc, 4))) return;
    uint64_t act = rs ? coop_rd_ptr(rs + 0x30) : 0, rec = rs;
    if (act < 0x10000) act = re ? coop_rd_ptr(re + 0x30) : 0, rec = re;
    int32_t fr = 0;
    if (!rec || !coop_rd(rec + 0x24, &fr, 4)) fr = 0;
    // (the same reaction named again: a flinch begun while the record still held the last one's name, before its end
    // was read. The naming main+0x288df0 sets the record's frame to the one given and fires the one-shots starting
    // there [read], so the owner's triggers at frame 0 fire again while the name, and so its CRC, stays: the Lookout
    // Construct's owner in the re-tour (moves-r1, game A) flinched 12 times and told 10 starts, its copy's voices 4
    // short. A frame that steps back under the same name, with an action, is told as a start again; the copy's game
    // names "no action" first and then the name, as it does for a start of the name it already holds)
    // (once a fall: a frame that steps back again before it has risen is the same reaction's. The Construct of build/rune2-1201/
    // Zonau_Robot_D was struck eleven times in three seconds in A, its effects once a blow, and its copy named the reaction in
    // two frames running at eight of them, 39060.842 and 39060.859 the first, its owner having told it twice: its log's
    // "told 3" and "told 4")
    int again = crc == rag_own[cell].crc && act > 0x10000 && fr < rag_own[cell].fr && rag_own[cell].rose;
    if (crc != rag_own[cell].crc || again) rag_own[cell].rose = 0;
    else if (fr > rag_own[cell].fr) rag_own[cell].rose = 1;
    rag_own[cell].fr = fr;
    if (crc == rag_own[cell].crc && !again) return;
    rag_own[cell].crc = crc;
    MRagXl q;
    memset(&q, 0, sizeof q);
    uint64_t np = act > 0x10000 ? coop_rd_ptr(act) : 0;
    if (np > 0x10000 && coop_rd(np, q.action, sizeof q.action - 1)) {
        q.action[sizeof q.action - 1] = 0;
        for (char *p = q.action; *p; p++) if ((uint8_t)*p < 0x20) { *p = 0; break; }   // (the names are UTF-8: 追撃, 反応なし)
        q.start = q.action[0] != 0;
        coop_rd(rec + 0x24, &q.frame, 4);
    }
    q.id = en_tab[i].id, q.seq = ++rag_own[cell].seq;
    coop_lock_wait(&en_lock);   // (an actor's update thread: the outbox is the co-op tick's)
    en_send_all(ENM_RAGXL, &q, sizeof q);
    plat_mutex_unlock(&en_lock);
    atomic_fetch_add(&n_rag_sent, 1);
    char nm[48];
    rag_line(q.start ? "(run here) tells its reaction" : "(run here) tells its reaction's end", coop_actor_name(actor, nm, sizeof nm), actor, q.start ? q.action : rag_none);
}
static int rag_msg(const CoopCtrMsg *m) {   // (the enemy reader, the net thread) 1: it was one
    if (m->type != ENM_RAGXL) return 0;
    const MRagXl *q = (const MRagXl *)m->d;
    if (m->len != (int)sizeof *q || !memchr(q->action, 0, sizeof q->action)) return 1;
    uint32_t now = coop_sess_frame_no();
    for (int k = 0; k < 32; k++) {   // (one its copy never took in 120 frames: freed)
        int c = atomic_load(&ragq[k].cell);
        if (c > 0 && now - ragq[k].frame > 120 && atomic_compare_exchange_strong(&ragq[k].cell, &c, 0)) atomic_fetch_add(&n_rag_stale, 1);
    }
    uint64_t me = coop_ctr_me();
    for (int i = 0; i < EN_N; i++) {
        if (!en_tab[i].used || !enid_eq(en_tab[i].id, q->id) || en_tab[i].owner == me || en_tab[i].owner != m->from || en_tab[i].cell < 0 || en_tab[i].cell >= EN_MAP_N) continue;
        int put = 0, mine = en_tab[i].cell + 1;
        for (int k = 0; k < 32 && !put; k++) {
            int z = 0;
            if (!atomic_compare_exchange_strong(&ragq[k].cell, &z, -1)) continue;
            ragq[k].q = *q, ragq[k].frame = now;
            atomic_store(&ragq[k].cell, mine);
            put = 1;
        }
        // (full: an end takes the place of this enemy's own start still waiting, else of the oldest start waiting; a
        // place is taken from -1 only by the one who claimed it, so a copy's pre-calc taking it meanwhile is not torn)
        for (int pass = 0; pass < 2 && !put && !q->start; pass++) {
            int best = -1;
            for (int k = 0; k < 32; k++) {
                int ck = atomic_load(&ragq[k].cell);
                if (ck <= 0 || !ragq[k].q.start || (pass == 0 && ck != mine)) continue;
                if (best < 0 || (int32_t)(ragq[k].frame - ragq[best].frame) < 0) best = k;
            }
            if (best < 0) continue;
            int ck = atomic_load(&ragq[best].cell);
            if (ck <= 0 || !atomic_compare_exchange_strong(&ragq[best].cell, &ck, -1)) continue;
            if (ck != mine) atomic_fetch_add(&n_rag_full, 1);   // (another enemy's start, lost)
            ragq[best].q = *q, ragq[best].frame = now;
            atomic_store(&ragq[best].cell, mine);
            put = 1, atomic_fetch_add(&n_rag_endput, 1);
        }
        atomic_fetch_add(put ? &n_rag_taken : &n_rag_full, 1);
        break;
    }
    return 1;
}
// ---- A copy's LiftableState slot, named by its owner's Liftable (survey's build/beh-p4-unarmed-bokoblin) ----
// The XLink component's update main+0x2526e4 names its "LiftableState" slot (its index at +0x24, the part on with +0x18
// bit 0x800, set up by main+0xa5aef0 for an actor with a Liftable, [comps+0x300]) from that actor's own Liftable: its
// state +0x34 when +0x30 bit 0 is set, else 9, taken as 0 (OnGround); on a change it names the slot with the state's
// name, [[main+0x39655f0] + 0x58 + 8 * state] (6 Thrown), through main+0x1b94504(xl, name, 0, slot) (its call returns at
// main+0x253890) and counts from 0 again, else it writes the count (+0xc of the slot's entry, then one more) through
// main+0x1b945ac(xl, count, slot) (returning at main+0x2530a4) [read]. A thrown Bokoblin's v_Attack_l_a is that slot's
// trigger, LiftableState/Thrown at frame 5 [read: the SLink2 data]. A copy is thrown only in its owner's game: its own
// Liftable stayed off, its slot was never named Thrown, and every throw's v_Attack_l_a was its owner's alone (seven in
// beh-p4-unarmed-bokoblin; the Vo_Fall of its AS Fall was shown). So on a copy those two calls name the slot by its
// owner's stated Liftable (EnState.lift, en_copy_phase0's show_lift; off is 0) and count from the naming as the game
// does; the copy's own Liftable no longer names it.
// Every state is named, not Thrown alone, as the part names each. In the ELink2 and SLink2 data (read 2026-11-25, every
// user's slots, actions and triggers listed) two SLink users have a LiftableState slot, Enemy_Bokoblin_Armor_Junior's
// and one whose name is not known, each with one action, Thrown, and one trigger, v_Attack_l_a at frame 5; no ELink user
// has the slot. So a state other than Thrown plays nothing there. The namings are counted by state, on enemies this game
// runs for all (EM_OWNED) and on copies, so a run's two games can be set side by side (tools/coop/session_features.py);
// they are namings, not triggers fired.
// (lx_cell: per map cell, its actor and generation, so a new actor or one made again in the same cell starts over)
static __thread int lx_inside;
static struct { uint64_t actor; uint32_t gen; int8_t st; uint32_t n; } lx_cell[4096];
static _Atomic uint32_t n_lx_named, n_lx_moved, n_lx_own_st[10], n_lx_copy_st[10];
static void lx_counts(void) {   // (once in 30 s when one changed)
    static _Atomic uint32_t last_f, last_sum;
    uint32_t f = coop_sess_frame_no(), lf = atomic_load(&last_f);
    if (f - lf < 1800 || !atomic_compare_exchange_strong(&last_f, &lf, f)) return;
    uint32_t o[10], k[10], sum = atomic_load(&n_lx_moved);
    for (int i = 0; i < 10; i++) o[i] = atomic_load(&n_lx_own_st[i]), k[i] = atomic_load(&n_lx_copy_st[i]), sum += o[i] + k[i];
    if (sum == atomic_exchange(&last_sum, sum)) return;
    rt_log("coop: en: lift: LiftableState slots named by state 0 to 8: on enemies run here %u %u %u %u %u %u %u %u %u; on copies, by their owners' %u %u %u %u %u %u %u %u %u; copies' frames moved %u, in all",
           o[0], o[1], o[2], o[3], o[4], o[5], o[6], o[7], o[8], k[0], k[1], k[2], k[3], k[4], k[5], k[6], k[7], k[8], atomic_load(&n_lx_moved));
}
// From en_copy_hook at main+0x1b94504 (name 1) or main+0x1b945ac (name 0): x0 the XLink component, its actor at +0x70.
// 1: done here, the game's call skipped.
int en_liftxl_hook(Cpu *c, int name) {
    uint64_t ret = c->x[30] - MOD_MAIN_BASE;
    if (ret != (name ? 0x253890ull : 0x2530a4ull) || lx_inside) return 0;
    uint64_t xl = c->x[0], actor = xl > 0x10000 ? coop_rd_ptr(xl + 0x70) : 0;
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m) return 0;
    lx_counts();
    uint64_t tb = coop_rd_ptr(MOD_MAIN_BASE + 0x39655f0);
    int ms = atomic_load_explicit(&m->state, memory_order_relaxed);
    if (ms != EM_COPY) {   // (an enemy run here for all: the game's naming, counted by its state)
        for (int i = 0; name && tb && ms == EM_OWNED && i < 9; i++)
            if (coop_rd_ptr(tb + 0x58 + 8ull * (uint32_t)i) == c->x[1]) { atomic_fetch_add_explicit(&n_lx_own_st[i], 1, memory_order_relaxed); break; }
        return 0;
    }
    int cell = (int)(m - en_map) & 4095;
    uint32_t gen = atomic_load_explicit(&m->gen, memory_order_relaxed);
    uint64_t slot = name ? c->x[3] : c->x[2];
    int want = (m->show_lift & 0x80) ? (m->show_lift & 0x7f) : 0;
    if (want >= 9) want = 0;   // (as the part takes 9, a Liftable off)
    if (lx_cell[cell].actor != actor || lx_cell[cell].gen != gen) lx_cell[cell].actor = actor, lx_cell[cell].gen = gen, lx_cell[cell].st = -1, lx_cell[cell].n = 0;
    uint64_t np = tb ? coop_rd_ptr(tb + 0x58 + 8ull * (uint32_t)want) : 0;
    if (want != lx_cell[cell].st) {
        if (!np) return 0;
        lx_cell[cell].st = (int8_t)want, lx_cell[cell].n = 0;
        atomic_fetch_add_explicit(&n_lx_copy_st[want], 1, memory_order_relaxed);
        uint32_t k = atomic_fetch_add_explicit(&n_lx_named, 1, memory_order_relaxed);
        if (k < 30 || !((k + 1) % 200)) {
            char nm[48], sn[24] = "?";
            coop_rd(np, sn, sizeof sn - 1);
            rt_log("coop: en: lift: the copy %s %llx's LiftableState slot named %s, its owner's Liftable state %d (named %u, frames moved %u)", coop_actor_name(actor, nm, sizeof nm),
                   (unsigned long long)actor, sn, want, k + 1, atomic_load(&n_lx_moved));
        }
        if (name) { c->x[1] = np, c->x[2] = 0; return 0; }   // (the game's own naming, with its owner's name)
        lx_inside = 1;
        coop_guest_call(c, MOD_MAIN_BASE + 0x1b94504, xl, np, 0, slot);
        lx_inside = 0;
        return 1;
    }
    uint32_t fr = lx_cell[cell].n++;   // (as the part's count: 0 the update after the naming, then one more each)
    atomic_fetch_add_explicit(&n_lx_moved, 1, memory_order_relaxed);
    if (!name) { c->x[1] = fr; return 0; }
    lx_inside = 1;   // (the copy's own Liftable changed, its owner's did not: its frame moved, not named)
    coop_guest_call(c, MOD_MAIN_BASE + 0x1b945ac, xl, fr, slot, 0);
    lx_inside = 0;
    return 1;
}
// From en_copy_hook at main+0x254d10's entry: x0 is the XLink component's RagdollReaction part (its slot masks at
// +0x34 and +0x38, its records at +0x48), its actor at +0x70 (main+0x254d10 reads +0x70's +0x228, the actor's component
// table) [read]. The part returns nothing. 1: refused, a copy's.
int en_rag_hook(Cpu *c) {
    uint64_t actor = c->x[0] > 0x10000 ? coop_rd_ptr(c->x[0] + 0x70) : 0;
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY) return 0;
    uint32_t k = atomic_fetch_add_explicit(&n_rag_own, 1, memory_order_relaxed);
    if (k < 5 || !((k + 1) % 20000)) { char nm[48]; rt_log("coop: en: fx: ragdoll reaction: the copy %s %llx: its own naming of the slot refused, its owner's carried (%u so far)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, k + 1); }
    return 1;
}
// ---- A copy's speed on its XLink users (a Molduga's Move, an Evermean's in water) -------------------------------------
// The XLink component X = [comps+0x70] (vtable main+0x36745b8, its actor at +0x70, its users' holder at +0x80) sets its
// users' speed properties at the head of its update (main+0x2526e4 -> main+0x25db04) from the actor's velocity (the
// effect user's from actor+0x320, the sound user's from +0x338, both times a 30th): the speed's handle at X+0x88, the
// horizontal's at +0x8c, the vertical's at +0x90, each {index s16, flags u16: 1 the effect user has it, 2 the sound
// user}; a value is at [user+0x98] + 4 x index and its changed bit in the two words at user+0x88 [read]. A copy's body is
// put, not moved, so its velocity is 0 and a trigger on its speed never ran: a Molduga's Move, the sand along its body
// as long as it swims (the effect's on horizontal > 0, the sound's on speed > 0.2 a frame), and an Evermean's Move_Water
// and Water_Move (horizontal >= 0.0375). No other enemy's users have a trigger on a speed [read: every Enemy_ and Miasma
// user's property triggers in ELink2 and SLink2], so these two kinds alone are given theirs: the speed their owner's
// game states (EnSnap.vel), smoothed over about a tenth of a second, as that is each frame's change of place and would
// cross the Evermean's limit to and fro; under 0.1 m/s it is 0. Given at the parts main+0x253998 and main+0x254d10, which
// the update comes to after its own writing and before the trigger pass. So the copy's own game makes the effect where its
// owner's does, with the body, ends it, makes it for a copy first shown while it runs, and goes on with it at a change
// of owner (the new owner's own velocity then holds it). Seen: 24 made by the owner and 2 on the copy, and the tester's
// three marks of the bare body (build/play-20261130-six). Not given: the state property (X+0xe4), whose one value (stiff)
// ends a Molduga's Move on its owner.
static _Atomic uint32_t n_spd, n_spd_on;
void en_speed_give(uint64_t x, uint64_t actor) {
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY) return;
    static struct { uint64_t actor; uint32_t gen, frame; float v[3]; uint8_t kind, moving; } sg[4096];
    int cell = (int)(m - en_map) & 4095;
    uint32_t gen = atomic_load_explicit(&m->gen, memory_order_relaxed), f = coop_sess_frame_no();
    if (sg[cell].actor != actor || sg[cell].gen != gen) {
        char nm[48] = "";
        coop_actor_name(actor, nm, sizeof nm);
        memset(&sg[cell], 0, sizeof sg[cell]);
        sg[cell].actor = actor, sg[cell].gen = gen, sg[cell].kind = !strncmp(nm, "Enemy_Sandworm", 14) || !strncmp(nm, "Enemy_Treant", 12);
    }
    if (!sg[cell].kind) return;
    if (sg[cell].frame != f) {   // (once a frame)
        for (int k = 0; k < 3; k++) sg[cell].v[k] += ((isfinite(m->show_vel[k]) && m->show_on && !m->show_hold ? m->show_vel[k] : 0) - sg[cell].v[k]) * 0.16f;   // (held, its owner's states not coming: it stands, and show_vel is the last one's)
        sg[cell].frame = f;
    }
    float hv = sqrtf(sg[cell].v[0] * sg[cell].v[0] + sg[cell].v[2] * sg[cell].v[2]), sv = sqrtf(hv * hv + sg[cell].v[1] * sg[cell].v[1]);
    float val[3] = {sv < 0.1f ? 0 : sv / 30.f, hv < 0.1f ? 0 : hv / 30.f, sg[cell].v[1] / 30.f};
    uint64_t users = coop_rd_ptr(x + 0x80), u[2] = {users ? coop_rd_ptr(users + 0x70) : 0, users ? coop_rd_ptr(users + 0x78) : 0};
    static const uint32_t at[3] = {0x88, 0x8c, 0x90};
    int gave = 0;
    for (int p = 0; p < 3; p++) {
        struct { int16_t i; uint16_t fl; } h = {-1, 0};
        if (!coop_rd(x + at[p], &h, 4) || h.i < 0 || h.i > 127) continue;
        for (int w = 0; w < 2; w++) {
            uint64_t vals = (h.fl >> w & 1) && u[w] ? coop_rd_ptr(u[w] + 0x98) : 0, bits = 0, ba = u[w] + 0x88 + 8ull * (uint64_t)(h.i >> 6);
            float was = 0;
            if (!vals || !coop_rd(vals + 4ull * (uint64_t)h.i, &was, 4) || !coop_rd(ba, &bits, 8)) continue;
            gave = 1;
            if (was == val[p]) continue;
            memcpy((void *)(uintptr_t)(vals + 4ull * (uint64_t)h.i), &val[p], 4);
            bits |= 1ull << (h.i & 63);
            memcpy((void *)(uintptr_t)ba, &bits, 8);
        }
    }
    if (!gave) return;
    atomic_fetch_add_explicit(&n_spd, 1, memory_order_relaxed);
    if (sg[cell].moving != (hv >= 0.1f)) {
        sg[cell].moving = hv >= 0.1f;
        uint32_t k = sg[cell].moving ? atomic_fetch_add_explicit(&n_spd_on, 1, memory_order_relaxed) : 0;
        char nm[48];
        if (sg[cell].moving && (k < 10 || !((k + 1) % 50))) rt_log("coop: en: fx: speed: the copy %s %llx's XLink users given its owner's speed, %.1f m/s (%u times from standing so far, %u frames)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, sv, k + 1, atomic_load(&n_spd));
    }
}
// From en_copy_hook at main+0x253998's entry: the Act part. x0 is the object main+0x2526e4 updates and hands it: its
// Act group's first slot at +0x20 and slot count at +0x21, its slot masks at +0x34 and +0x38, its record cache at
// +0x48, and at +0x80 the object holding the users (their effect user at +0x70, sound user +0x78); the actor is at
// x0+0x70, read so at the caller main+0x2526e4 (x1 the AI component: [[x0+0x70]+0x228]+0x158) [read]. For each of its
// +0x21 slots the part takes the AI's action object [AI+0x1f0 + 8k] (up to 5), names and ends the users' record of that
// slot (main+0x2546ac, main+0x2b93fc) and writes the cache's +0x10, +0xc and the record's +0x24. On a copy it named the
// users' Act record from the copy's own idle AI and wrote that AI's frame into it: in build/moves-r1 (Zonau_Robot_S,
// the re-tour) each copy's record read 41, 55 or 63 the pre-calc after this game had named it at its owner's 0 ("its
// Act slot's frame is 41, not the 0 last written"), xl_frame_ok left the slot to that writer, and the owner's
// frame-timed Act triggers never came: the Construct Senior's SpinAttack ZonauPower_S_02 (frames 54 and 68) 64 by its
// owner and 0 on its copy. ACTXL (above) carries the AI's first action object alone, so the part is refused on a copy
// only where the group has that one slot (+0x21 == 1), as the RagdollReaction part is (en_rag_hook). Where it has more
// it runs as before, its other slots its own and its first left to xl_frame_ok: the SLink2 users with more than one
// Act slot are the Gleeoks' (Enemy_Drake, _Ice, _Electric, _Mix: Act, ActSp, ActSp2, ActSp3, ActSub) and the Queen
// Gibdo's (Enemy_DungeonBoss_Gerudo: Act, ActSub); no ELink2 user has more than one [read: every user's slot table,
// 1662 and 1730 users]. It returns nothing. 1: refused.
static _Atomic uint32_t n_actpart_own, n_actpart_many;
// (test: which way each side's users hear their AS slots. The XLink component's update main+0x2526e4 names the AS
// records itself, from each slot's playing node, only when its +0x18 has bits 13 and 14 (main+0x252790: renamed when
// the node's id changes, by the node's name from the anim's name table, else the node's own frame written) [read:
// main+0x252a40 to main+0x252bf0, main+0x2531e0]; a copy's are named by copy_as_poll from the slot's command name and
// clock. In build/moves-r1 (Zonau_Robot_S) the copy's SpearSpinAttackWalk triggers (Mvmt_ML, ZonauPower_MS, a loop
// each 0.466 s) began 0.38 s before its owner's and ran a loop longer, Mvmt_ML 74 and ZonauPower_MS 64 more on the copy,
// all from the trigger pass (main+0x3916e0), while those made at naming (main+0x2890c0) matched in count. If the
// owner's are named by node and the copy's by command [inferred, not seen], that is the shift. Said here for the first
// three of each name and role: the component's +0x18 and whether both bits are set.)
static void xlc_say(uint64_t comp, uint64_t actor, EnCell *m) {
    static struct { uint32_t h; uint8_t n[2]; } tab[128];
    static PlatMutex lk = PLAT_MUTEX_INIT;
    char nm[48];
    uint32_t h = 2166136261u, fl = 0;
    int copy = atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY, say = 0;
    for (const char *q = coop_actor_name(actor, nm, sizeof nm); q && *q; q++) h = (h ^ (uint8_t)*q) * 16777619u;
    plat_mutex_lock(&lk);
    for (int i = 0; i < 128; i++) {
        if (tab[i].h && tab[i].h != h) continue;
        tab[i].h = h;
        if (tab[i].n[copy] < 3) tab[i].n[copy]++, say = 1;
        break;
    }
    plat_mutex_unlock(&lk);
    if (say && coop_rd(comp + 0x18, &fl, 4))
        rt_log("coop: en: fx: AS naming: %s %llx (%s): its XLink component's +0x18 %08x: %s", nm, (unsigned long long)actor, copy ? "copy" : "run here", fl,
               (fl & 0x6000) == 0x6000 ? "it names its AS slots by node itself" : "it does not name its AS slots");
}
int en_actpart_hook(Cpu *c) {
    uint64_t actor = c->x[0] > 0x10000 ? coop_rd_ptr(c->x[0] + 0x70) : 0;
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    {   // (the probe hashes a name under a lock: once per actor in each cell and role, not at every enemy's part every
        // frame. The cell keeps the actor it last probed, as coop_enemy.c near_link_note does, since a cell is a hash
        // slot that later actors of other names take; a lost write between threads costs one more probe)
        static uint64_t said_xlc[EN_MAP_N][2];
        int ci = m ? (int)(m - en_map) : -1;
        int r = m && atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY;
        if (ci >= 0 && ci < EN_MAP_N && said_xlc[ci][r] != actor) said_xlc[ci][r] = actor, xlc_say(c->x[0], actor, m);
    }
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY) return 0;
    // (the part's slots past the first, base +0x20 plus 1 to +0x21 less 1, are named or moved only on a user whose slot
    // mask (+0x34 the effect user's, +0x38 the sound user's) has that slot's bit [read: main+0x253998]. A group of two
    // whose second slot no user has names nothing more than ACTXL carries, and run, its first slot wrote the copy's own
    // idle AI frame over the carried one every frame: the Bokoblins' Act parts have two slots, every one of their copies'
    // carried Act frames was left to that writer in beh-p4-unarmed-bokoblin (19 of B's 20 "left to the game's own
    // writer" lines, Guard Juniors), and a trigger past frame 0, a thrown Bokoblin's Vo_SmallDamage on
    // Act/InterruptThrownToOnGround at frame 11, waited on that idle frame. So it is refused there too)
    uint8_t nslots = 0;
    int8_t base = 0;
    uint32_t mk34 = 0, mk38 = 0, more = 0;
    int rd = coop_rd(c->x[0] + 0x21, &nslots, 1) && coop_rd(c->x[0] + 0x20, &base, 1) && coop_rd(c->x[0] + 0x34, &mk34, 4) && coop_rd(c->x[0] + 0x38, &mk38, 4);
    for (int i = 1; rd && i < nslots; i++) {
        int s = base + i;
        if (s >= 0 && s < 32 && ((mk34 | mk38) >> s & 1)) more++;
    }
    if (!rd || !nslots || more) {   // (another Act slot a user has, which ACTXL does not carry: run, above)
        uint32_t k = atomic_fetch_add_explicit(&n_actpart_many, 1, memory_order_relaxed);
        if (k < 5 || !((k + 1) % 20000)) { char nm[48]; rt_log("coop: en: fx: act: the copy %s %llx: its Act part has %u slots, %u past the first on a user: run, its own (%u so far)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, nslots, more, k + 1); }
        return 0;
    }
    uint32_t k = atomic_fetch_add_explicit(&n_actpart_own, 1, memory_order_relaxed);
    if (k < 5 || !((k + 1) % 20000)) { char nm[48]; rt_log("coop: en: fx: act: the copy %s %llx: its own naming of the Act slot refused, its owner's carried (its part's slots %u; %u so far; %u of parts with more slots on a user run)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, nslots, k + 1, atomic_load(&n_actpart_many)); }
    return 1;
}
static void copy_rag(Cpu *c, uint64_t actor, int cell) {   // (the copy's pre-calc; cell 0-based)
    uint64_t xl = coop_rd_ptr(en_comps(actor) + 0x68), eu = xl ? coop_rd_ptr(xl + 0x70) : 0, su = xl ? coop_rd_ptr(xl + 0x78) : 0;
    if (!xl) return;
    uint32_t fno = coop_sess_frame_no();
    // (by the actor's generation too, as copy_as_make: build/zstuck-drop4's copy Gibdo in B was made at a freed Heron
    // copy's address, kept its records, and showed 0 of 3 moves, GillMove_WaitStand 0 of 28)
    uint32_t agen = atomic_load_explicit(&en_map[cell].gen, memory_order_relaxed);
    if (rag_copy[cell].actor != actor || rag_copy[cell].gen != agen) {
        memset(&rag_copy[cell], 0, sizeof rag_copy[cell]);
        rag_copy[cell].actor = actor, rag_copy[cell].gen = agen, rag_copy[cell].rec = (int8_t)rag_rec(eu, su), rag_copy[cell].tried = fno;
    } else if (rag_copy[cell].rec < 0 && fno - rag_copy[cell].tried >= RAG_RETRY)   // (its users' slots not there yet when first looked)
        rag_copy[cell].rec = (int8_t)rag_rec(eu, su), rag_copy[cell].tried = fno;
    int r = rag_copy[cell].rec;
    for (;;) {   // (what its owner told, in the order told)
        int best = -1;
        for (int k = 0; k < 32; k++)
            if (atomic_load_explicit(&ragq[k].cell, memory_order_acquire) == cell + 1 && (best < 0 || (int32_t)(ragq[k].q.seq - ragq[best].q.seq) < 0)) best = k;
        if (best < 0) break;
        int mine = cell + 1;
        if (!atomic_compare_exchange_strong(&ragq[best].cell, &mine, -1)) continue;   // (claimed before it is read: rag_msg may put an end in a start's place)
        MRagXl q = ragq[best].q;
        atomic_store(&ragq[best].cell, 0);
        char nm[48];
        if (r < 0) { atomic_fetch_add(&n_rag_norec, 1); continue; }
        if (q.start && !q.action[0]) { atomic_fetch_add(&n_rag_noname, 1); continue; }
        uint64_t rec = xl_rec(su, r);
        if (!rec) rec = xl_rec(eu, r);
        uint32_t cur = 0;
        if (rec) coop_rd(rec + 0x20, &cur, 4);
        if (q.start) {
            uint32_t want = name_crc(q.action);
            if (cur == want) coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b308, xl, (uint64_t)(uintptr_t)rag_none, 0, (uint64_t)(uint32_t)r), atomic_fetch_add(&n_rag_again, 1);
            memcpy(rag_copy[cell].action, q.action, sizeof q.action);   // (kept: the users are given this name)
            coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b308, xl, (uint64_t)(uintptr_t)rag_copy[cell].action, 0, (uint64_t)(uint32_t)r);
            rag_copy[cell].named = want, rag_copy[cell].frame = 0, rag_copy[cell].held = 1, rag_copy[cell].yield = 0;
            atomic_fetch_add(&n_rag_named, 1);
            rag_line("(copy) given its owner's reaction", coop_actor_name(actor, nm, sizeof nm), actor, q.action);
        } else if (rag_copy[cell].held) {
            if (cur == rag_copy[cell].named) coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b308, xl, (uint64_t)(uintptr_t)rag_none, 0, (uint64_t)(uint32_t)r);
            rag_copy[cell].held = 0, rag_copy[cell].named = 0;
            atomic_fetch_add(&n_rag_ended, 1);
        }
    }
    if (rag_copy[cell].held && xl_frame_ok(actor, xl, r, (int32_t)rag_copy[cell].frame, &rag_copy[cell].yield, "RagdollReaction"))
        coop_guest_call(c, MOD_MAIN_BASE + 0x2b7b374, xl, ++rag_copy[cell].frame, (uint64_t)(uint32_t)r, 0);
}
// ---- An owner's AS slot frame stepping back (ENM_ASBACK; the re-tour's Hinox, build/moves-r1 in survey's worktree) ----
// The users' trigger pass main+0x390670 fires an action's one-shots again when the record's frame (+0x24) is below the
// one it last saw (+0x28) [read]. A copy's step back under the same name was let through when its owner's slot clock
// fell under the same command (slots_apply's again, which set as_back), a guess at the owner's own step back. A Hinox's
// Move_Normal cross-fades its walk and run controllers under one command: its owner's clock fell, its owner's XLink
// frame did not, and the copy's game made Vo_Run1, Vo_PreSmall and Yodare 9 to 29 times more than the owner's, every one
// from the trigger pass (the emits' caller 0x3916e0), none from a naming [seen].
// The owner's real step back is told instead: at its pre-calc each of its AS[k] records (k under 4) is read, and a frame
// below the one read last under the same name (+0x20, the CRC of the name last given) with an action (+0x30) is told
// (ENM_ASBACK, reliable). The copy's game counts it on that slot (asb_take, the next pre-calc of the copy on that cell
// with that enemy; two on one slot stay two) and copy_as_make lets one step back of the copy's own on that slot through
// for each, within ASB_WIN frames; slots_apply no longer guesses it. Either may come first: a step back of the copy's
// held before its word is kept ASB_WIN frames, and given then when the word comes after its hold ended (the
// reviewer's point, 2026-11-25); both orders, a word with no step back and a step back with no word are counted on
// the "given its AS slots" line. The slot index and frame are bounded before use.
typedef struct { Enid id; uint32_t seq; uint8_t k, pad[3]; int32_t frame, was; uint32_t crc; } MAsBack;   // (crc: the record's +0x20, the CRC of the name it stepped back under)
static struct { uint64_t actor; uint32_t gen, tried, seq; uint32_t crc[4]; int32_t fr[4]; int8_t rec[4]; } asb_own[4096];
static _Atomic uint8_t asb_in[4096][4];          // (per copy's cell and slot: the step backs told and not taken; two on one slot stay two)
static _Atomic uint64_t asb_ida[4096];           // (the enemy they were told for: id.a, and id.b below)
static _Atomic uint32_t asb_idb[4096];
static _Atomic uint32_t n_asb_sent, n_asb_taken, n_asb_used, n_asb_bad, n_asb_other;
static void asb_send(uint64_t actor, EnCell *m) {   // (the owner's pre-calc)
    int cell = (int)(m - en_map) & 4095;
    int16_t i = atomic_load(&m->en);
    if (i < 0 || i >= EN_N || !en_tab[i].used) return;
    uint64_t xl = coop_rd_ptr(en_comps(actor) + 0x68), eu = xl ? coop_rd_ptr(xl + 0x70) : 0, su = xl ? coop_rd_ptr(xl + 0x78) : 0;
    if (!xl) return;
    uint32_t fno = coop_sess_frame_no();
    int fresh = asb_own[cell].actor != actor || asb_own[cell].gen != en_tab[i].gen;
    int missing = 0;
    for (int k = 0; k < 4 && !fresh; k++) missing |= asb_own[cell].rec[k] < 0;
    if (fresh || (missing && fno - asb_own[cell].tried >= RAG_RETRY)) {   // (its records found, or looked for again: their frames now are not a step)
        if (fresh) memset(&asb_own[cell], 0, sizeof asb_own[cell]), memset(asb_own[cell].rec, -1, sizeof asb_own[cell].rec);
        asb_own[cell].actor = actor, asb_own[cell].gen = en_tab[i].gen, asb_own[cell].tried = fno;
        for (int k = 0; k < 4; k++) {
            if (asb_own[cell].rec[k] >= 0) continue;   // (only the slots not found yet: a found one keeps its frame, so a step back now is told; the reviewer, 2026-11-25)
            char want[8];
            snprintf(want, sizeof want, "AS[%d]", k);
            int r = xl_slot_rec(eu, want);
            if (r < 0) r = xl_slot_rec(su, want);
            asb_own[cell].rec[k] = (int8_t)r, asb_own[cell].crc[k] = 0, asb_own[cell].fr[k] = -1;
        }
    }
    for (int k = 0; k < 4; k++) {
        int r = asb_own[cell].rec[k];
        if (r < 0) continue;
        uint64_t rec = xl_rec(su, r);
        if (!rec) rec = xl_rec(eu, r);
        uint32_t crc = 0;
        int32_t fr = 0;
        if (!rec || !coop_rd(rec + 0x20, &crc, 4) || !coop_rd(rec + 0x24, &fr, 4)) continue;
        uint64_t act = coop_rd_ptr(rec + 0x30);
        int back = crc == asb_own[cell].crc[k] && act > 0x10000 && asb_own[cell].fr[k] >= 0 && fr < asb_own[cell].fr[k];
        int32_t was = asb_own[cell].fr[k];
        asb_own[cell].crc[k] = crc, asb_own[cell].fr[k] = fr;
        if (!back) continue;
        MAsBack q;
        memset(&q, 0, sizeof q);
        q.id = en_tab[i].id, q.seq = ++asb_own[cell].seq, q.k = (uint8_t)k, q.frame = fr, q.was = was, q.crc = crc;
        coop_lock_wait(&en_lock);   // (an actor's update thread: the outbox is the co-op tick's)
        en_send_all(ENM_ASBACK, &q, sizeof q);
        plat_mutex_unlock(&en_lock);
        uint32_t s = atomic_fetch_add(&n_asb_sent, 1);
        if (s < 30 || !((s + 1) % 200)) {
            char nm[48];
            rt_log("coop: en: fx: AS step back: %s %llx (run here) tells its AS[%d] frame %d -> %d under the same name (told %u, taken %u, let through on copies %u, refused %u, for another enemy %u)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, k, was, fr,
                   s + 1, atomic_load(&n_asb_taken), atomic_load(&n_asb_used), atomic_load(&n_asb_bad), atomic_load(&n_asb_other));
        }
    }
}
static int asb_msg(const CoopCtrMsg *m) {   // (the enemy reader, the net thread) 1: it was one
    if (m->type != ENM_ASBACK) return 0;
    const MAsBack *q = (const MAsBack *)m->d;
    if (m->len != (int)sizeof *q) return 1;
    if (q->k >= 4 || q->frame < 0 || q->frame > 1000000 || q->was < q->frame || q->was > 1000000) { atomic_fetch_add(&n_asb_bad, 1); return 1; }   // (bounded before use)
    uint64_t me = coop_ctr_me();
    for (int i = 0; i < EN_N; i++) {
        if (!en_tab[i].used || !enid_eq(en_tab[i].id, q->id) || en_tab[i].owner == me || en_tab[i].owner != m->from || en_tab[i].cell < 0 || en_tab[i].cell >= EN_MAP_N) continue;
        int c = en_tab[i].cell & 4095;
        if (atomic_load(&asb_ida[c]) != q->id.a || atomic_load(&asb_idb[c]) != q->id.b) for (int k = 0; k < 4; k++) atomic_store(&asb_in[c][k], 0);   // (another enemy's on this cell: not kept)
        atomic_store(&asb_ida[c], q->id.a), atomic_store(&asb_idb[c], q->id.b);
        atomic_store(&asb_fr[c][q->k], q->frame), atomic_store(&asb_was[c][q->k], q->was), atomic_store(&asb_crc[c][q->k], q->crc);   // (the last word's, kept with its count)
        if (atomic_load(&asb_in[c][q->k]) < 8) atomic_fetch_add(&asb_in[c][q->k], 1);
        atomic_fetch_add(&n_asb_taken, 1);
        break;
    }
    return 1;
}
static void asb_take(EnCell *m, uint8_t n[4]) {   // (the copy's pre-calc: the step backs told for the enemy now on this cell)
    int c = (int)(m - en_map) & 4095, any = 0;
    for (int k = 0; k < 4; k++) any |= (n[k] = atomic_exchange(&asb_in[c][k], 0)) != 0;
    if (!any) return;
    int16_t ei = atomic_load(&m->en);
    if (ei < 0 || ei >= EN_N || !en_tab[ei].used || en_tab[ei].id.a != atomic_load(&asb_ida[c]) || en_tab[ei].id.b != atomic_load(&asb_idb[c])) {
        atomic_fetch_add(&n_asb_other, 1);
        memset(n, 0, 4);
        return;
    }
    atomic_fetch_add(&n_asb_used, (uint32_t)(n[0] + n[1] + n[2] + n[3]));
}
static void copy_as_poll(Cpu *c, uint64_t actor, EnCell *m, int cell) {
    uint64_t ai = coop_rd_ptr(en_comps(actor) + 0x48), lst = ai ? coop_rd_ptr(ai + 0x28) : 0;
    uint32_t ix = 0, n = 0;
    __uint128_t v[2];
    memcpy(v, c->v, sizeof v);   // (the calls below leave their results in v0 and v1; the calc's own are put back)
    if (!(lst && coop_rd(ai + 0x10, &ix, 4) && coop_rd(lst, &n, 4) && ix < n)) {
        atomic_fetch_add_explicit(&n_asp[0], 1, memory_order_relaxed);
        copy_as_make(c, actor, m, cell);
    } else {
        uint64_t arr = coop_rd_ptr(lst + 8), e = arr ? coop_rd_ptr(arr + 8ull * ix) : 0, holder = e ? coop_rd_ptr(e + 0x18) : 0;
        uint64_t l = holder ? coop_rd_ptr(holder + 0x58) : 0, poll = l > 0x10010 ? l - 0x10 : 0;
        uint64_t pa = poll ? coop_rd_ptr(poll + 0x80) : 0;
        if (!poll || pa != actor) {   // (the listener is a poll of this actor: its +0x80, as the setup reads it)
            atomic_fetch_add_explicit(&n_asp[1], 1, memory_order_relaxed);
            copy_as_make(c, actor, m, cell);
        } else {
            coop_guest_call(c, MOD_MAIN_BASE + 0x2b7ffcc, poll, 0, 0, 0);
            atomic_fetch_add_explicit(&n_asp[2], 1, memory_order_relaxed);
        }
    }
    memcpy(c->v, v, sizeof v);
    uint32_t k = atomic_fetch_add_explicit(&n_as_poll, 1, memory_order_relaxed);
    if (k < 3 || (k & 0x3fff) == 0)
        rt_log("coop: en: fx: a copy's XLink users given its AS slots (%u so far): no AI holder %u, its listener not this actor's poll %u, the poll called %u, made here %u, nothing to make %u, names changed %u, played again unseen (named again) %u, the same text at a new pointer (not given again) %u; slots played here that waited for their update %u, frames held back %u; its owner's step backs (ENM_ASBACK) taken %u: the word before the copy's own %u, after it and given then %u, no step back of its own in %d frames %u, a held step back no word came for %u; "
               "a record's frame found other than the one given last %u; the copy's own AS bridge called on a copy %u times, run with its frames watched %u, frames it wrote put back %u, records it named %u, run unwatched as the records were being given %u, records moved during it (not written) %u; records held by the bridge's watch: skipped %u (on the watch's own thread %u); commands given that had left their slot while it waited %u, dropped as their name no longer read as kept %u; old commands' last frames given up to their owner's %u, already at their owner's %u, not moved (another controller or play, a rate not 1, a hold, no single clip, or past the cap) %u; "
               "commands played again after another held while the slot waited (both given) %u; its owner's step backs under a name the slot left (given before the new name) %u",
               k + 1, n_asp[0], n_asp[1], n_asp[2], n_asp[3], n_asp[4], n_asp[5], atomic_load(&n_as_replay), atomic_load(&n_as_same), atomic_load(&n_as_wait), atomic_load(&n_as_held),
               atomic_load(&n_asb_used), atomic_load(&n_asb_first), atomic_load(&n_asb_late), ASB_WIN, atomic_load(&n_asb_unused), atomic_load(&n_asb_nowords),
               atomic_load(&n_as_other), atomic_load(&n_asbr_copies), atomic_load(&n_asbr_runs), atomic_load(&n_asbr_put), atomic_load(&n_asbr_named), atomic_load(&n_asbr_busy), atomic_load(&n_asbr_moved), atomic_load(&n_as_brheld), atomic_load(&n_as_brself), atomic_load(&n_as_missed), atomic_load(&n_as_missgone), atomic_load(&n_as_tail), atomic_load(&n_as_tail_at), atomic_load(&n_as_tail_no),
               atomic_load(&n_as_again), atomic_load(&n_as_gone_back));
}
// ---- A copy's own AS bridge (main+0x253cb0; survey's build/moves-r3, Bokoblin_D and Bokoblin_Archer) ----
// The XLink component's update main+0x2526e4 runs on copies too: its RagdollReaction part, refused on copies
// (en_rag_hook), was refused 20000 times in game B's copies in moves-r3 [seen]. Its AS part, the bridge main+0x253cb0,
// gives each AS[k] record (k from the component's +0x2a, +0x2b of them) the slot's frame, (int) of the slot's +0xf8, as
// a plain write of +0x24 when the slot's command is not new (the slot entry's +200 bit 5, or the component's +0x1c bit 2
// flag; from main+0x2526e4 the names are not compared), else names it (main+0x2546ac) [read]. The trigger pass
// (main+0x390670) reads that write like any other: a frame under the one it last saw fires the action's start
// triggers again [read]. So a copy's AS records had two writers. While copy_as_make waits for a slot slots_apply played
// (as_stale: the slot's name is the new command's at once, its frame the old clip's until the AS updates), the bridge
// wrote the new clip's first frames under the old action still named in the record, and the pass fired that action's
// frame-0 triggers again, in the copy's game only: every HornAttackStart into HornAttack of the Bokoblins' copies
// (HornAttackStart and Vo_HornAttack_Pre_01, 13 and 4 more on the copies of Bokoblin_D and Bokoblin_Archer, each
// 1.43 s after its paired naming, at its owner's change to HornAttack), and their PunchVoice (NoWeaponAttack) and
// v_PreAttack_l_0 (JumpAttackStart), all from the pass (0x3916e0), none of them its owner's [seen: the emits, the clips
// and the AS names in the frame records; that the bridge's frame write is the writer is a guess: the read-back count
// below says it]. Their frame-3 and later triggers (pawing, Vo_HornAttack_Pre_02) did not come again: the frames
// written were 0 to 2, the new clip's first ones.
// So the bridge runs on a copy as before (its other slot group, from +0x2c, is left as it was), and the frames it wrote
// on the records copy_as_make gives are put back, so copy_as_make is their one writer (counted; a record the bridge
// named is counted and left). copy_as_make also reads each record back before it gives it a frame and counts one not
// at the frame it gave last ("a record's frame found other than the one given last").
static __thread int asbr_inside;
// From en_copy_hook at main+0x253cb0's entry: x0 the XLink component (its actor at +0x70, the users' holder at +0x80,
// as main+0x253cb0 reads them), x1 the AS, w2 0 from main+0x2526e4. The node
// OneShotXLinkRequestChangeAction (main+0x25aae54) and the model phase's modifier (main+0x34526c, w2 1: w2 is not read here) pass the same: the actor's XLink component (main+0x194fa44, null
// tested before the call) with its +0x70 the actor it reads [read]. The actor is read by coop_rd and looked up by
// en_cell_of, a table search that reads no game memory, so a call on any other actor (a Link's bridge) is left at once.
// 1: run here, its frames on copy_as_make's records put back.
int en_asbridge_hook(Cpu *c) {
    if (asbr_inside) return 0;
    uint64_t comp = c->x[0], actor = comp > 0x10000 ? coop_rd_ptr(comp + 0x70) : 0;
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY) return 0;
    atomic_fetch_add_explicit(&n_asbr_copies, 1, memory_order_relaxed);   // (called on a copy at all: before the tests below)
    int cell = (int)(m - en_map) & 4095;
    uint64_t xl = coop_rd_ptr(comp + 0x80);
    uint8_t z = 0;
    if (!atomic_compare_exchange_strong(&asp_busy[cell], &z, 2)) { atomic_fetch_add_explicit(&n_asbr_busy, 1, memory_order_relaxed); return 0; }   // (copy_as_make gives them now: left to run as before, counted)
    // (and of this actor's generation: a new actor at a freed one's address before copy_as_make took its records holds
    // the old one's, copy_as_make's own test; the lead's review of 856918cfe)
    if (asp[cell].actor != actor || asp[cell].gen != atomic_load_explicit(&m->gen, memory_order_relaxed) || !xl || xl != coop_rd_ptr(en_comps(actor) + 0x68)) { atomic_store(&asp_busy[cell], 0); return 0; }   // (records not taken by copy_as_make yet, or another holder: left)
    asbr_hold = cell + 1;
    uint64_t U[2] = {coop_rd_ptr(xl + 0x70), coop_rd_ptr(xl + 0x78)}, rec[4][2] = {{0}}, act[4][2] = {{0}};
    int32_t fr[4][2] = {{0}}, seen[4][2] = {{0}};   // (+0x24 the frame, +0x28 the frame the pass saw last, which a naming sets too)
    for (int k = 0; k < 4; k++)
        for (int w = 0; w < 2; w++) {
            rec[k][w] = asp[cell].rec[k] >= 0 ? xl_rec(U[w], asp[cell].rec[k]) : 0;
            if (rec[k][w] && (!coop_rd(rec[k][w] + 0x24, &fr[k][w], 4) || !coop_rd(rec[k][w] + 0x28, &seen[k][w], 4) || !coop_rd(rec[k][w] + 0x30, &act[k][w], 8))) rec[k][w] = 0;
        }
    asbr_inside = 1, c->pc = MOD_MAIN_BASE + 0x253cb0;
    rt_dispatch(c);
    asbr_inside = 0;
    atomic_fetch_add_explicit(&n_asbr_runs, 1, memory_order_relaxed);
    // (the records found again after the call: one the bridge or a naming moved or rebuilt, its user's array no longer
    // holding it at that place, is not written; the reviewer, 2026-11-25)
    uint64_t U2[2] = {coop_rd_ptr(xl + 0x70), coop_rd_ptr(xl + 0x78)};
    for (int k = 0; k < 4; k++)
        for (int w = 0; w < 2; w++) {
            if (!rec[k][w]) continue;
            if (U2[w] != U[w] || xl_rec(U2[w], asp[cell].rec[k]) != rec[k][w]) { atomic_fetch_add_explicit(&n_asbr_moved, 1, memory_order_relaxed); continue; }
            int32_t f = 0, s = 0;
            uint64_t a = 0;
            if (!coop_rd(rec[k][w] + 0x24, &f, 4) || !coop_rd(rec[k][w] + 0x28, &s, 4) || !coop_rd(rec[k][w] + 0x30, &a, 8)) continue;
            // (named by it, a new action or the same one again (+0x28 set with the frame): left, as putting +0x24 back
            // under the new +0x28 would be a step back of its own)
            if (a != act[k][w] || s != seen[k][w]) { atomic_fetch_add_explicit(&n_asbr_named, 1, memory_order_relaxed); continue; }
            if (f != fr[k][w]) *(int32_t *)(uintptr_t)(rec[k][w] + 0x24) = fr[k][w], atomic_fetch_add_explicit(&n_asbr_put, 1, memory_order_relaxed);   // (read just above: the record is there)
        }
    asbr_hold = 0;
    atomic_store(&asp_busy[cell], 0);   // (held through the call: copy_as_make wrote nothing meanwhile, so fr is still its frame)
    return 1;
}
// One told one-shot emit made on this game's actor (fxq k): the copy's, and the new owner's of its old owner's last.
static void fx_make_once(Cpu *c, uint64_t actor, int k, char *key, uint64_t eu, uint64_t su, const char *who, const char *why) {
    static __thread _Alignas(16) uint8_t handle[16];
    // (each handle read back: one the emit left as set here was not made, the user refusing it or finding no key)
    static const uint8_t blank[16] = {0xff, 0, 0xff, 0xff};
    int e_made = -1, s_made = -1;
    // (a placing node's emit is put where its owner's was, by the node's own calls: the effect at the position
    // with its second vector (main+0x24382c4) or at the matrix (main+0x18fd7bc), the sound at the position or
    // the matrix's translations (main+0x2b859c); case 0x25216a4 above)
    static __thread _Alignas(16) float at_pos[4], at_aux[4], at_mtx[12];
    if (fxq[k].at) {
        memcpy(at_aux, fxq[k].aux, 12), memcpy(at_mtx, fxq[k].mtx, sizeof at_mtx);
        if (fxq[k].at == 2) at_pos[0] = at_mtx[3], at_pos[1] = at_mtx[7], at_pos[2] = at_mtx[11];
        else memcpy(at_pos, fxq[k].pos, 12);
    }
    if (fxq[k].elink && eu) {
        memset(handle, 0, sizeof handle), handle[0] = 0xff, handle[2] = handle[3] = 0xff;
        coop_guest_call(c, MOD_MAIN_BASE + 0xa98cf8, eu, (uint64_t)(uintptr_t)key, (uint64_t)(uintptr_t)handle, 0);
        e_made = memcmp(handle, blank, 16) != 0;
        if (e_made && fxq[k].at == 1) coop_guest_call(c, MOD_MAIN_BASE + 0x24382c4, (uint64_t)(uintptr_t)handle, (uint64_t)(uintptr_t)at_pos, (uint64_t)(uintptr_t)at_aux, 0);
        if (e_made && fxq[k].at == 2) coop_guest_call(c, MOD_MAIN_BASE + 0x18fd7bc, (uint64_t)(uintptr_t)handle, (uint64_t)(uintptr_t)at_mtx, (uint64_t)(uintptr_t)at_aux, 0);
    }
    if (fxq[k].slink && su) {
        memset(handle, 0, sizeof handle), handle[0] = 0xff, handle[2] = handle[3] = 0xff;
        coop_guest_call(c, MOD_MAIN_BASE + 0xa98d00, su, (uint64_t)(uintptr_t)key, (uint64_t)(uintptr_t)handle, 0);
        s_made = memcmp(handle, blank, 16) != 0;
        if (s_made && fxq[k].at) coop_guest_call(c, MOD_MAIN_BASE + 0x2b859c, (uint64_t)(uintptr_t)handle, (uint64_t)(uintptr_t)at_pos, 0, 0);
    }
    if (atomic_fetch_add(&n_fx_made, 1) < 40) rt_log("coop: en: fx: the %s %llx starts '%s' (effect %d, sound %d: 1 made, 0 not, -1 not asked), %s", who, (unsigned long long)actor, key, e_made, s_made, why);
}
// D29: an emit its old owner's graph made in its last frames before a change of owner reaches this game after it took
// the enemy over, when no copy is left to make it (King Gleeok's pre-burst, build/moves-gleeok2 at 8330). Kept (en_fx_msg)
// when it comes from the game it was taken from within FX_LATE_NS of the take, and made in this game's own calc of the
// enemy, unless its own graph, going on from its old owner's step, started that key itself (noted as a copy's own nodes
// are, within the 6 frames it waits). A held one is not: its leave would come from no node here.
void en_fx_owned_late(Cpu *c, uint64_t actor, EnCell *m) {
    if ((int32_t)(atomic_load_explicit(&fx_late_until, memory_order_relaxed) - coop_sess_frame_no()) <= 0) return;
    static __thread _Alignas(16) char key[48];
    int cell = (int)(m - en_map) + 1;
    uint32_t frame = coop_sess_frame_no();
    for (int k = 0; k < FXQ; k++) {
        if (atomic_load_explicit(&fxq[k].cell, memory_order_relaxed) != cell || !fxq[k].late) continue;
        memcpy(key, fxq[k].key, sizeof key);
        if (own_take(cell, key, 0)) { atomic_fetch_add(&n_fx_late_own, 1), fxq[k].late = 0, atomic_store(&fxq[k].cell, 0); continue; }
        if (frame - fxq[k].frame < 6) continue;
        uint64_t xl = coop_rd_ptr(en_comps(actor) + 0x68), eu = xl ? coop_rd_ptr(xl + 0x70) : 0, su = xl ? coop_rd_ptr(xl + 0x78) : 0;
        if (frame - fxq[k].frame < 60) {
            fx_make_once(c, actor, k, key, eu, su, "enemy taken over", "its old owner's last");
            atomic_fetch_add(&n_fx_late, 1);
        }
        fxq[k].late = 0, atomic_store(&fxq[k].cell, 0);
    }
}
void en_fx_precalc(Cpu *c, uint64_t actor, EnCell *m) {
    static __thread _Alignas(16) char key[48];
    int cell = (int)(m - en_map) + 1;
    uint32_t frame = coop_sess_frame_no();
    { void en_holdkid_copy(Cpu *c, uint64_t actor, EnCell *m); __uint128_t v[2]; memcpy(v, c->v, sizeof v); en_holdkid_copy(c, actor, m); memcpy(c->v, v, sizeof v); }   // coop_enemy_rel.c: its owner's holder children (the calc's v0 and v1 put back)
    { void en_zstuck_copy(Cpu *c, uint64_t actor, EnCell *m); void en_zstuck_sweep(Cpu *c); __uint128_t v[2]; memcpy(v, c->v, sizeof v); en_zstuck_copy(c, actor, m); en_zstuck_sweep(c); memcpy(c->v, v, sizeof v); }   // coop_enemy_zstuck.c: its owner's stuck items (a Gibdo), and those of Gibdos gone here
    copy_as_poll(c, actor, m, (cell - 1) & 4095);
    { __uint128_t v[2]; memcpy(v, c->v, sizeof v); copy_skl_act(c, actor, m, (cell - 1) & 4095); copy_rag(c, actor, (cell - 1) & 4095); copy_xlreq(c, actor, m, (cell - 1) & 4095); memcpy(c->v, v, sizeof v); }   // (its Skl, Act, RagdollReaction and request slots, above; the calc's v0 and v1 put back)
    copy_matph(actor, m, (cell - 1) & 4095);   // (its material animations' phase, its owner's)
    xl_say(actor, m, "copy");
    int en_act_replaces(uint64_t actor, char what);   // coop_enemy_act.c
    int replaced = en_act_replaces(actor, 'f');
    // The copy's own node has started a held effect that the stated start had already started here (the node came
    // later than the wait below): the stated one is stopped, the node's own stays and is stopped by its leave.
    for (int j = 0; j < 8; j++) {
        if (held[j].cell != cell || !own_take(cell, held[j].key, 1)) continue;
        coop_guest_call(c, MOD_MAIN_BASE + 0x6e34e8, (uint64_t)(uintptr_t)held[j].pair, (uint64_t)(uint32_t)-1, 0, 0);
        held[j].cell = 0;
        rt_log("coop: en: fx: the copy %llx's own node holds '%s' now: the one started for its owner's is stopped", (unsigned long long)actor, held[j].key);
    }
    for (int k = 0; k < FXQ; k++) {
        if (atomic_load_explicit(&fxq[k].cell, memory_order_relaxed) != cell) continue;
        if (replaced) {   // (none was expected: a run that logs this line had an emit by key the gate dropped)
            // (one too old to be made, the age the code below makes one at, is let go of unsaid: the cell may have
            // been another actor's when it was told, as the code below would have let it go of too)
            static _Atomic int said;
            if (frame - fxq[k].frame < (fxq[k].mode ? 600u : 60u) && atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: fx: step 5: the copy %llx's owner's graph %s '%.47s', not made here: its family's copies run their owner's actions", (unsigned long long)actor, fxq[k].mode == 2 ? "stopped the held" : fxq[k].mode ? "started the held" : "started", fxq[k].key);
            atomic_store(&fxq[k].cell, 0);
            continue;
        }
        uint64_t xl = coop_rd_ptr(en_comps(actor) + 0x68), eu = xl ? coop_rd_ptr(xl + 0x70) : 0, su = xl ? coop_rd_ptr(xl + 0x78) : 0;
        memcpy(key, fxq[k].key, sizeof key);
        // A copy that runs its owner's action (B.41): what its own node started is not made again. Its node may come
        // a few frames after the stated emit (the action is made at the time this game shows its owner at), so a start
        // with no such node yet waits up to a third of a second for one.
        int en_act_has(int cell);   // coop_enemy_act.c
        if (fxq[k].mode != 2 && own_take(cell, key, fxq[k].mode == 1)) { atomic_store(&fxq[k].cell, 0); continue; }
        if (fxq[k].mode != 2 && en_act_has(cell) && frame - fxq[k].frame < 20) continue;
        if (fxq[k].mode && frame - fxq[k].frame < 600) {   // a held one: its handles are kept, or it is stopped
            int h = -1, fr = -1;
            for (int j = 0; j < 8; j++) if (held[j].cell == cell && !strcmp(held[j].key, key)) h = j;
            for (int j = 0; j < 8 && fxq[k].mode == 1 && h < 0 && fr < 0; j++) { int z = 0; if (atomic_compare_exchange_strong(&held[j].cell, &z, -1)) fr = j; }
            if (fxq[k].mode == 1 && h < 0 && fr >= 0) {
                memset(held[fr].pair, 0, 16), held[fr].pair[0] = held[fr].pair[8] = 0xff, held[fr].pair[2] = held[fr].pair[3] = held[fr].pair[10] = held[fr].pair[11] = 0xff;
                if (fxq[k].elink && eu) coop_guest_call(c, MOD_MAIN_BASE + 0xa98cf8, eu, (uint64_t)(uintptr_t)key, (uint64_t)(uintptr_t)held[fr].pair, 0);
                if (fxq[k].slink && su) coop_guest_call(c, MOD_MAIN_BASE + 0xa98d00, su, (uint64_t)(uintptr_t)key, (uint64_t)(uintptr_t)(held[fr].pair + 8), 0);
                held[fr].cell = cell, memcpy(held[fr].key, key, sizeof key);
                rt_log("coop: en: fx: the copy %llx starts the held '%s', as its owner's graph did", (unsigned long long)actor, key);
            } else if (fxq[k].mode == 2 && h >= 0) {
                coop_guest_call(c, MOD_MAIN_BASE + 0x6e34e8, (uint64_t)(uintptr_t)held[h].pair, (uint64_t)(uint32_t)-1, 0, 0);
                held[h].cell = 0;
                rt_log("coop: en: fx: the copy %llx stops the held '%s', as its owner's graph did", (unsigned long long)actor, key);
            }
        } else if (frame - fxq[k].frame < 60) {
            fx_make_once(c, actor, k, key, eu, su, "copy", "as its owner's graph did");
        }
        atomic_store(&fxq[k].cell, 0);
    }
    en_jav_copy(c, actor, (m->show_gb & 0x84) == 0x84);   // (its owner's perfect-dodge permission, gb bit 2: below)
    if (m->show_gb & 0x80) {   // the swift-attack bit as its owner's graph has it (B.31)
        uint64_t cl = coop_rd_ptr(en_comps(actor) + 0x268);
        uint32_t w34 = 0;
        if (cl && coop_rd(cl + 0x34, &w34, 4)) {
            uint32_t to = (w34 & ~0x80u) | (uint32_t)(m->show_gb & 1) << 7;
            if (to != w34) {
                memcpy((void *)(uintptr_t)(cl + 0x34), &to, 4);
                static _Atomic int said;
                if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: swift: the copy %llx's attack is %s, as its owner's", (unsigned long long)actor, m->show_gb & 1 ? "a swift one" : "no longer a swift one");
            }
        }
    }
    if (m->show_wx) {
        uint64_t mgr = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x395dc20));
        if (mgr) coop_guest_call(c, MOD_MAIN_BASE + 0x21cdf44, mgr, (uint64_t)(m->show_wx - 1), 0, actor);
        if (mgr && !(atomic_fetch_add(&n_wx, 1) % 600)) rt_log("coop: en: fx: the copy %llx asks the weather its owner's Wizzrobe asks (type %u)", (unsigned long long)actor, m->show_wx - 1);
    }
}

static void pick_find(uint64_t actor, const char *name, uint32_t key, void *arg) {
    struct { const char *name; const float *pos; uint64_t hit; } *q = arg;
    float p[3];
    (void)key;
    uint64_t coop_enemy_hand_holder(uint64_t actor);   // coop_enemy_copy.c (a weapon just let go of is still on its enemy's Shooter's list)
    if (q->hit || strcmp(name, q->name) || coop_enemy_hand_holder(actor) || !coop_rd(actor + COOP_ACTOR_POS, p, 12)) return;
    float dx = p[0] - q->pos[0], dy = p[1] - q->pos[1], dz = p[2] - q->pos[2];
    if (dx * dx + dy * dy + dz * dz < 2.5f * 2.5f) q->hit = actor;
}
// Whether an actor is held: in a slot of the equipment user of this game's Link or of a stand-in, or by an enemy
// (coop_enemy_holder). A weapon held is never "the lying one" a pick message names. In the fifth step 4a run the message
// named a weapon by its key (its name and where it was first seen, half a metre: coop_players.c coop_obj_find), and in B
// that key found B's own Link's Weapon_Sword_168: B's gear went to none right after the delete, and A's stand-in of
// it was emptied. [guess: both Links carry that sword from the camp save's one starting spot, so its key is the same]
static int held_by_anyone(uint64_t a) {
    uint64_t coop_enemy_hand_holder(uint64_t actor);   // coop_enemy_copy.c (in a hand, not only on a Shooter's list)
    if (coop_enemy_hand_holder(a)) return 1;
    int coop_player_actors(uint64_t *actors, int *net_ids, int max);   // coop_players.c
    uint64_t who[9];
    int ids[8], n = coop_player_actors(who, ids, 8);
    uint64_t me = coop_player_actor();
    if (me) who[n++] = me;
    for (int i = 0; i < n; i++) {
        uint64_t eu = who[i] ? coop_rd_ptr(en_comps(who[i]) + 0x230) : 0;
        for (int s = 0; eu && s < EN_EQ_N; s++) {
            uint64_t ref = coop_rd_ptr(eu + 0x20 + (uint64_t)s * 0x18 + 8);
            if (ref && coop_rd_ptr(ref + 0x40) == a) return 1;
        }
    }
    return 0;
}
// (coop_enemy_copy.c "A dropped weapon, once") the copy of the enemy that picked it up takes this game's own, by the
// game's call in its pre-calc; 0 when there is no copy of it here
static int pick_own(int cell, uint64_t a, uint32_t arg) {
    if (cell < 0 || cell >= EN_MAP_N) return 0;
    EnCell *m = &en_map[cell];
    if (atomic_load(&m->state) != EM_COPY || atomic_load(&m->actor) <= 1) return 0;
    atomic_store(&m->pick_arg, arg);   // (before the actor: the pre-calc takes the actor, then its arg)
    atomic_store(&m->pick_actor, a);
    return 1;
}
// Phase 0: a weapon another game's enemy picked up is taken off this game's ground.
void en_fx_phase0(Cpu *c) {
    for (int j = 0; j < 16; j++) {   // held effects of this game's own nodes, of enemies no longer this game's: the node's own leave
        int cell = atomic_load(&own_held[j].cell);
        if (cell <= 0) continue;
        EnCell *m = &en_map[cell - 1];
        int same = atomic_load(&m->actor) == own_held[j].actor && atomic_load(&m->gen) == own_held[j].gen;
        if (atomic_load(&m->state) == EM_OWNED && same) continue;
        uint64_t node = own_held[j].node;
        int w = cell;
        if (!atomic_compare_exchange_strong(&own_held[j].cell, &w, 0)) continue;
        if (same && node > 0x10000) {   // (the same actor still there: its graph's node lives)
            coop_guest_call(c, MOD_MAIN_BASE + 0x6e34e8, node + 0x20, (uint64_t)(uint32_t)-1, 0, 0);
            uint32_t k = atomic_fetch_add(&n_fx_switch_stop, 1);
            if (k < 40) rt_log("coop: en: fx: %llx is no longer this game's: the held effect its own node %llx started is stopped by that node's leave (%u so far)", (unsigned long long)own_held[j].actor, (unsigned long long)node, k + 1);
        }
    }
    for (int j = 0; j < 8; j++) {   // held effects of cells no longer a copy: stopped (the actor still there) and freed
        int cell = atomic_load(&held[j].cell);
        if (cell <= 0) continue;
        EnCell *m = &en_map[cell - 1];
        if (atomic_load(&m->state) == EM_COPY) continue;
        if (atomic_load(&m->actor) > 1) coop_guest_call(c, MOD_MAIN_BASE + 0x6e34e8, (uint64_t)(uintptr_t)held[j].pair, (uint64_t)(uint32_t)-1, 0, 0);
        atomic_store(&held[j].cell, 0);
    }
    uint32_t frame = coop_sess_frame_no();
    // A told effect no calc takes any more: its enemy was unloaded, or left its cell, before its next calc. Nothing else frees
    // its place, and with all FXQ held so no told effect is made again in this session (found by a review, 2026-11-30; not
    // seen in a record). FXQ_OLD is past every age the calcs above make one at (600 a held one, 60 the others), so a calc that
    // has such a one in its hands only lets it go. Claimed first (-1), its age looked at again: a place freed and given to
    // another in between is put back as it was.
    for (int k = 0; k < FXQ; k++) {
        int w = atomic_load(&fxq[k].cell);
        // (signed, and the frame now: one told after this function read the frame is newer than it, and no age of it is old)
        if (w <= 0 || (int32_t)(coop_sess_frame_no() - fxq[k].frame) <= (int32_t)FXQ_OLD || !atomic_compare_exchange_strong(&fxq[k].cell, &w, -1)) continue;
        int old = (int32_t)(coop_sess_frame_no() - fxq[k].frame) > (int32_t)FXQ_OLD;
        if (old) fxq[k].late = 0;
        atomic_store(&fxq[k].cell, old ? 0 : w);
        static _Atomic uint32_t n_old;
        uint32_t q = old ? atomic_fetch_add(&n_old, 1) + 1 : 0;
        if (q && (q <= 20 || !(q & (q - 1)))) rt_log("coop: en: fx: a told '%.47s' no calc took in %u frames is let go, its place free again (%u so far)", fxq[k].key, (unsigned)FXQ_OLD, q);
    }
    for (int k = 0; k < 8; k++) {
        uint32_t f = atomic_load(&pickq[k].frame);
        if (!f) continue;
        uint64_t a = pickq[k].owner >= 0 ? coop_obj_find(pickq[k].owner, pickq[k].id, pickq[k].name) : 0;
        int pcell = -1;   // (the picking enemy's cell now, while that enemy is still its sender's: the review of the drops)
        for (int i = 0; i < EN_N && pcell < 0; i++) if (en_tab[i].used && enid_eq(en_tab[i].id, pickq[k].eid) && en_tab[i].owner == pickq[k].from) pcell = en_tab[i].cell >= 0 ? en_tab[i].cell : -2;
        if (pcell == -2) pcell = -1;
        // (by name and place also when the object is not found, only as drops are the owner's:
        // otherwise any unheld weapon of that name within 2.5 m, this Link's drop or a map weapon, would be deleted)
        if (pickq[k].owner < 0 || !a) {   // by name and place, among every actor of the game (an object never sent before its pick-up too: the copy's own drop)
            struct { const char *name; const float *pos; uint64_t hit; } q = {pickq[k].name, pickq[k].pos, 0};
            coop_actors_all(pick_find, &q);
            a = q.hit;
        }
        int32_t st = 0;
        if (a && held_by_anyone(a)) {   // (not a lying one: left, and the message is used up)
            static _Atomic int said_held;
            if (atomic_fetch_add(&said_held, 1) < 20) rt_log("coop: en: pick: this game's %s (object %d/%u) is held here: not deleted (another game's enemy picked up its own)", pickq[k].name, pickq[k].owner, pickq[k].id);
            atomic_store(&pickq[k].frame, 0);
        } else if (a && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6 && pick_own(pcell, a, pickq[k].arg)) {
            atomic_fetch_add(&n_pick_done, 1);
            rt_log("coop: en: pick: this game's %s (object %d/%u) is the copy's to pick up: its owner's enemy picked it up", pickq[k].name, pickq[k].owner, pickq[k].id);
            atomic_store(&pickq[k].frame, 0);
        } else if (a && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6) {
            void coop_deleted_here(uint64_t a);   // coop_players.c: this code's delete, not told to the others as destroyed
            coop_deleted_here(a);
            uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, 0, 0, 0);
            atomic_fetch_add(&n_pick_done, 1);
            rt_log("coop: en: pick: this game's %s (object %d/%u) is deleted: another game's enemy picked it up (the answer %llu)", pickq[k].name, pickq[k].owner, pickq[k].id, (unsigned long long)(r & 1));
            atomic_store(&pickq[k].frame, 0);
        } else if (frame - f > 90) {   // (not here, or gone already: said, so a lying one left behind shows in the log)
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: en: pick: no %s of this game's to delete (object %d/%u, %s): another game's enemy picked it up", pickq[k].name, pickq[k].owner, pickq[k].id, pickq[k].owner >= 0 ? "no ready copy of the object here" : "none ready within 2.5 m of where it lay");
            atomic_store(&pickq[k].frame, 0);
        }
    }
}
