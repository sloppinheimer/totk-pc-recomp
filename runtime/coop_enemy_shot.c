// Co-op: the enemy sync's shots (docs/coop/enemy-sync.md section A; research notes R6 and R6b).
//
// An enemy does not create a projectile when it shoots. Its Shooter component ([[actor+0x228]+0x448]) makes its
// projectiles in advance (a Fire Wizzrobe's fireballs, an Octorok's rock, a quiver of arrows), keeps a record of
// 0xf8 bytes for each, and a shot is two calls on a record: PREPARE main+0x1bf9af8(S, R, index, Q), which wakes the
// reserved projectile at a pose and sets the record to state 1, and SHOOT main+0x1bfbc44(S, R, Q, &velocity, flag,
// &target), which fills the record and sets it to state 2; the projectile's own component polls its record and does
// the rest (launch, flight, end, back to the reserve). Q is the request block an AI node builds on its stack
// (0x1980 bytes: a vtable of game functions, a table of 32 string parameters, then plain numbers).
//
// A copy's graphs do not run, so a copy never prepares and never shoots [measured: none of the three entries is
// reached on a copy], but every game's copy has the same Shooter with the same records and reserved projectiles. So
// the game that runs the enemy states each prepare and each shoot with the request block it was made with, and a
// copy makes the same call on its own record of the same key and index, at the time T it shows that owner at. The
// request block is sent with its runs of zeros squeezed out; pointers into the block itself are moved to where the
// block is rebuilt. The one pointer out of it is a prepare's Q+8: the name of the shooter's bone the prepared projectile
// is held at (the node's TrackBoneName, put there by its virtual +0x118, main+0x24521f8 for ExecuteShooterPrepare). The
// prepare starts the projectile at the shooter's place when that name is not empty, and the record keeps the pointer
// (R+0x50) for as long as the projectile is held. So the name is stated whole and the copy's block points at this
// game's own text of it (bone_text). (The first version took it for a flag byte and gave the copy one byte: its record
// named no bone, the stone a Bokoblin's copy was about to throw was not held in its hand and fell for the second
// before the throw, eight metres, and only the owner's game saw it fly: a play session, 2026-11-17.)
//
// Not here: a mirrored projectile's damage is the game's own (it hurts this game's Link as the owner's would; what
// else it touches is not yet filtered), and its chemistry is the element sync's to switch off.
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "coop_math.h"
#include "cfg.h"
#include "coop_enemy.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "coop_check.h"
#include "coop_ctn.h"
#include "coop_ctr.h"
#include "coop_dragon.h"
#include "coop_enemy_act.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_hit.h"
#include "coop_enemy_rel.h"
#include "coop_enemy_shot.h"
#include "coop_game.h"
#include "coop_players.h"
#include "coop_objects.h"
#include "coop_spawn.h"
#include "coop_enemy_held.h"

#define Q_SZ 0x1980
static void rec_say(int copy, const char *what, uint64_t r);   // ("The rest of a shot's record", below)
static void held_vel_say(int copy, uint64_t r, int cleared);   // ("A held throw leaves its hand still", below)
#define FN_PREPARE 0x1bf9af8
#define FN_SHOOT 0x1bfbc44
#define BONE_SZ 48

typedef struct {
    _Atomic int state;            // 0 free, 1 being filled, 2 waiting (captured here, or taken from the owner), 3 due on the copy, 4 being made by en_shot_owned_precalc, which alone frees it then (SHOT_MAKING)
    uint8_t kind;                 // 1 prepare, 2 shoot
    uint8_t flag;                 // the shoot's flag argument
    char bone[BONE_SZ];           // a prepare's track bone name (what Q+8 points to)
    uint8_t via;                  // whose Shooter: 0 the enemy's own; 1 + k what its equipment slot k holds; 0x80 | (1 + k) what is fused to that
    uint8_t dragon;               // capture: 1 + the sky dragon's index (coop_dragon.c) when a dragon shot it, 0 an enemy
    uint32_t key; int32_t idx;    // the record: its slot's key hash and its index in the slot
    uint32_t index_arg;           // prepare's third argument
    uint64_t actor, q_addr;       // capture: the enemy; where the block stood in the owner's game
    Enid id; int64_t ns;
    int cell, tries, eu_tries;    // copy: the cell it is due on; prepares the game refused; frames its EU prepare waited
    uint8_t fruit;                // a prepare: its owner's equipment user woke the arrow's fruit with it (en_eu_prep_hook)
    uint8_t res_asked;            // copy: its Shooter's slot was grown for it to its owner's count (slot_grow)
    uint8_t want;                 // the owner's slot of the record: its records in use (+0x34) after the call, 0 not stated
    uint8_t ans;                  // capture: the call's answer, bit 0 (on the stated line, for tools/coop/shot_replay.py)
    uint8_t lie_tries;            // copy: frames its prepare waited for its record's lying projectile to sleep (lie_sleep)
    uint64_t taken_ns;            // copy: when it was taken from the owner
    uint64_t stood_ns, seen_ns;   // copy: how long it has waited while this game's world stood, and phase 0's last look (phase 0's alone: "A shot due while the world stands")
    uint64_t due_ns;              // copy: when it came due (phase 0); a shoot over a second past it is never made (en_shot_precalc)
    uint8_t seen_st;              // copy: the world stood at phase 0's last look (its interval to the next counts as stood)
    uint64_t fa_pick;             // copy: a fused fruit's shot: the arrow's fruit its first try took (fruit_of_arrow), kept for its retries
    float va[3], vb[3];
    float start[3];               // a held projectile's shoot: where its owner's body stood as it was shot (shot_start); 0 0 0 none
    uint8_t tgt;                  // the record's target (rec_target) as a player: 0 none, 1 + that player's net id, 0xff another actor
    uint8_t bare;                 // a shoot: its owner's record was not prepared before it (state +0xdf not 1), a shot with no prepare
    uint16_t seq;                 // its number among its enemy's stated shots in its owner's game
    uint8_t sub;                  // a shot of a projectile's own Shooter: that projectile is record pkey/pidx of via's Shooter
    uint32_t pkey; int32_t pidx;
    uint8_t end_hold;             // copy: a shoot dropped by phase 0 ("A shot due while the world stands"): its pre-calc ends the hold (drop_unhold), then frees it
    uint8_t own;                  // due on this game's own enemy: a prepare its old owner made as it let the enemy go ("A prepare at a hand-over")
    uint8_t early;                // copy: its sender neither ran the enemy as it came nor just before, or the enemy was not known here ("Whose shot it is")
    int from;                     // the game that stated it (its net id; 0 one captured here)
    uint8_t restate;              // copy: a prepare its owner stated again for a record it still holds ("A copy's held projectiles in step")
    uint32_t epoch;               // a restatement: its enemy's ownership as it came
    _Atomic uint8_t ended;        // a restatement: its owner's sleep of the record came after it: not made
    uint8_t q[Q_SZ];
} Shot;
// The shots waiting: those captured here until they are stated (the next phase 0), and those taken from an owner until
// this game shows that owner at their time (and an arrow's equipment-user prepare up to 30 frames more). 16 were too
// few: three Stal archers taken over at once readied their bows, a prepare and a sleep a record at a time, about 180
// prepares a second, and the copy's game found no free slot for 135 of the owner's first 373 (survey-builder's move
// tour, build/moves-b1, Bokoblin_Bone: 79 NormalArrows woken in the owner's game only). A slot is 6.6 KB.
#define SHOT_N 128
#define SHOT_MAKING 4
static Shot shots[SHOT_N];
static void shot_start(uint64_t r, float out[3]);   // (below: where a held projectile's body stands)
static _Atomic uint32_t n_res_bound, n_res_late, n_res_made, n_res_refused, n_res_none;   // (the copy's prepares: "A record keeps its projectile")
static _Atomic uint32_t n_grow_bind, n_grow_replay, n_grow_direct, n_grow_bad, n_grow_more, n_cnt_sent, n_cnt_taken, n_cnt_foreign;   // ("A copy's pool in step")
static _Atomic uint32_t n_cap, n_sent, n_big, n_taken, n_done, n_miss, n_eu_refused, n_eu_made, n_eu_bare, n_full_cap, n_full_take, n_shoot_req, n_shoot_req_ok, n_shoot_req_none;
static _Atomic uint32_t n_tgt_given, n_tgt_had, n_tgt_miss, n_tgt_other, n_tgt_refused, n_tgt_cleared, n_tgt_waited, n_shs_waited, n_sub;
static _Atomic uint32_t n_stood_drop, n_late_drop;   // (copies' shots dropped after waiting through a stand: en_shot_precalc)
static _Atomic uint32_t n_dr_cap, n_dr_refused, n_dr_done, n_dr_miss;   // (the sky dragons' shots: en_shot_dragon_hook, en_shot_dragon_replay)

// (sub: 1 for a shot of a projectile's own Shooter, that projectile the one of record pkey/pidx of the Shooter via names:
// "A projectile's own shots")
typedef struct { Enid id; int64_t ns; uint32_t key; int32_t idx; uint32_t index_arg; uint8_t kind, fruit, flag, via; uint64_t q_addr; float va[3], vb[3], start[3]; uint16_t len; uint8_t tgt, bare; uint16_t seq; uint8_t want, sub; uint32_t pkey; int32_t pidx; char bone[BONE_SZ]; uint8_t z[1020]; } MShot;
_Static_assert(sizeof(MShot) <= COOP_CTR_PAYLOAD, "a shot fits one transport payload");
// A Shooter's sleep (fn main+0x1bfa698, 0x1bfa87c, 0x1bfa4e0: "A Shooter put to sleep" below), or its slot's records in
// use (fn main+0x1bfd6a8: a1 the slot key, a2 the count; "A copy's pool in step").
typedef struct { Enid id; uint32_t fn, a1, a2; uint8_t via, pad; uint16_t seq; int64_t ns; } MShs;

// ---- A shot's target ------------------------------------------------------------------------------------------------
// A shot record holds a link to its target at R+0x38. The game's links, read [Ghidra 2026-11-24, main+0x1b0614,
// main+0x14f334, main+0x1aff9c]: +8 the target's reference (also the lock its assign takes), whose +0x40 is the actor and
// +0x48 its id; +0x10 the id, -1 when empty; +0x14 to +0x16 flags. The +0 word is not read. An actor's reference is at
// actor+0x1a8. main+0x14f334(link, actor, flag) links to an actor: it releases the link's old target, then sets +8 to
// actor+0x1a8 and +0x10 to the actor's id (actor+0x10), and refuses an actor going away (state 7 to 11).
// main+0x1aff9c(link) releases a link and sets its id to -1. The assign main+0x1b0614(dst, src, flag) does the same from
// another link.
// The game fills a record's target before the shoot, and the projectile takes it with the record:
//   - the shoot at a linked target, main+0x1bfbb28 (OneShotShooterShootFromTarget's, through main+0x1bfbf4c), assigns
//     it (main+0x1b0614(R+0x38, the target's link, 0)) and then calls the shoot, FN_SHOOT;
//   - the prepare, FN_PREPARE, fills it from the shooter's own target list by the block's index (Q+0x1964).
// So a copy's replayed shoot made no target: it replays FN_SHOOT alone, and its prepare reads the copy's target list,
// which its stopped brain does not keep. A projectile that follows its target then had none. The King Gleeok's huge
// ice beam (Drake_Burst_Beam_Large_Ice) rains its Drake_Icicles around the place of its link's actor. Its ice node
// (ExecuteDrakeBurstBeamLargeIce, update main+0x2290108) ends the beam (main+0x1bf6c7c) when that link holds no live
// actor. The tester's play of 2026-11-24 showed pillars in the owner's window and none in the other.
// [guess: that the link the ice node reads, the beam's Shootable +0x90, is the record's target. Its +0x248 is the record
// copied at the shoot (main+0x1bf7410). The other link it could be, the shooter, the copy had.]
// So the owner states the target with each shot, as a player, and the copy links its record to its own actor of that
// player before its shoot and after its prepare:
//   - a player whose actor is not here yet: the shoot waits for it, up to TGT_WAIT frames, then goes without;
//   - no target stated (0): a target the copy's reused record still holds from before is released;
//   - a target that is no player (0xff): left as the copy's own.
#define TGT_WAIT 3
static uint64_t rec_target(uint64_t r) {   // the actor a record's target link names, 0 none
    return coop_link_actor(r + 0x38);
}
static uint64_t rec_proj(uint64_t r) {   // a record's projectile (its link at R+0x20)
    uint64_t pref = r ? coop_rd_ptr(r + 0x28) : 0;
    return pref ? coop_rd_ptr(pref + 0x40) : 0;
}
static uint8_t tgt_who(uint64_t ta) {
    if (!ta) return 0;
    if (ta == coop_player_actor()) return (uint8_t)(1 + coop_net_id());
    for (int id = 0; id < 32; id++) if (coop_player_standin(id) == ta) return (uint8_t)(1 + id);
    return 0xff;
}
// 1: the record names this game's actor of the stated player; 0: not (none or no player stated, refused, or given up);
// -1: the player's actor is not here yet (asked again next frame unless last_try).
static int tgt_give(Cpu *c, uint64_t r, uint8_t who, int last_try) {
    if (!r) return 0;
    if (!who) {   // (none stated: a target left from the record's last use is let go)
        int32_t id = -1;
        if (coop_rd(r + 0x48, &id, 4) && id != -1) coop_guest_call(c, MOD_MAIN_BASE + COOP_LINK_FREE, r + 0x38, 0, 0, 0), atomic_fetch_add(&n_tgt_cleared, 1);
        return 0;
    }
    if (who == 0xff) { atomic_fetch_add(&n_tgt_other, 1); return 0; }
    uint64_t want = who - 1 == coop_net_id() ? coop_player_actor() : coop_player_standin(who - 1);
    if (!want || !coop_rd_ptr(want + 0x1a8)) {
        if (!last_try) return -1;
        atomic_fetch_add(&n_tgt_miss, 1);
        return 0;
    }
    if (rec_target(r) == want) { atomic_fetch_add(&n_tgt_had, 1); return 1; }
    coop_guest_call(c, MOD_MAIN_BASE + 0x14f334, r + 0x38, want, 0, 0);
    int ok = rec_target(r) == want;
    atomic_fetch_add(ok ? &n_tgt_given : &n_tgt_refused, 1);
    static _Atomic int said;
    char nm[48];
    if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: en: shot: the copy's record %llx is given its owner's target, player %d (%s): %s", (unsigned long long)r, who - 1, coop_actor_name(want, nm, sizeof nm), ok ? "linked" : "NOT linked");
    return ok;
}

// This game's text of a bone name, for record r's prepare (sender: whose word it is). The prepare puts the pointer in the
// record (R+0x50), where the shoot (main+0x1bfbc44) and the one-shot sleep (main+0x1bfa7a8) do not write, and the shoot's
// record copy (main+0x1bf7410) takes it along [read]. The projectile's held state copies the text to its bind as it begins
// (main+0x1d30aa8), so the text has to be right while the record is held; whether the game reads it after that is not
// read. So a row is never freed, only used again, and stays text with an end whoever still points at it: its last byte is
// always 0. One row a record and name. With none unused, the row longest unused whose record no longer holds by it goes
// (BONE_NEW old at least, as its prepare may still be on its way, or its record prepared by another name since); with all
// held, the oldest of the sender with the most rows, so one that fills the table loses its own: that record's projectile
// may then be bound to a wrong bone, or none. Never refused, as a record whose actor is gone may look held for good: a
// table of 64 names kept for the session was filled for good by any 64 names a sender made up (the review of 6c7355b8).
#define BONE_N 256
#define BONE_NEW SEC
static struct { uint64_t rec, ns; int from; char s[BONE_SZ]; } bone_tab[BONE_N];   // (ns 0: never used)
static PlatMutex bone_lk = PLAT_MUTEX_INIT;
static const char *bone_text(const char *s, uint64_t r, int sender) {
    plat_mutex_lock(&bone_lk);
    uint64_t now = en_now();
    int at = -1, spent = -1, n[COOP_MAX_PLAYERS + 1] = {0}, most = 0;
    if (!coop_net_valid_id(sender)) sender = 0;
    for (int i = 0; i < BONE_N && at < 0; i++)
        if (!bone_tab[i].ns || (bone_tab[i].rec == r && !strcmp(bone_tab[i].s, s))) at = i;   // (the unused rows are the last ones)
    for (int i = 0; i < BONE_N && at < 0; i++) {
        uint8_t rs = 0;
        int named = coop_rd_ptr(bone_tab[i].rec + 0x50) == (uint64_t)(uintptr_t)bone_tab[i].s;
        int held = named && coop_rd(bone_tab[i].rec + 0xdf, &rs, 1) && rs == 1;
        if (!held && (now - bone_tab[i].ns >= BONE_NEW || (bone_tab[i].rec == r && !named)) && (spent < 0 || bone_tab[i].ns < bone_tab[spent].ns)) spent = i;
        if (++n[bone_tab[i].from] > n[most]) most = bone_tab[i].from;
    }
    if (at < 0) at = spent;
    if (at < 0)
        for (int i = 0; i < BONE_N; i++) if (bone_tab[i].from == most && (at < 0 || bone_tab[i].ns < bone_tab[at].ns)) at = i;
    if (!bone_tab[at].ns || strcmp(bone_tab[at].s, s)) strncpy(bone_tab[at].s, s, BONE_SZ - 1);
    bone_tab[at].rec = r, bone_tab[at].ns = now, bone_tab[at].from = sender;
    plat_mutex_unlock(&bone_lk);
    return bone_tab[at].s;
}

static Shot *shot_take(void) {
    for (int i = 0; i < SHOT_N; i++) { int f = 0; if (atomic_compare_exchange_strong(&shots[i].state, &f, 1)) return shots[i].sub = 0, shots[i].pkey = 0, shots[i].pidx = 0, shots[i].end_hold = 0, shots[i].own = 0, shots[i].from = 0, shots[i].restate = 0, atomic_store(&shots[i].ended, 0), &shots[i]; }
    return NULL;
}
// The record's slot key and index in a Shooter's first table (S+0x20, count S+0x2c, 0x38 a slot: +0 key, +8 record
// count, +0x10 the records).
static int rec_where(uint64_t s, uint64_t r, uint32_t *key, int32_t *idx) {
    uint64_t tab = coop_rd_ptr(s + 0x20);
    int32_t n = 0;
    if (!tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 64) return 0;
    for (int i = 0; i < n; i++) {
        uint64_t arr = coop_rd_ptr(tab + (uint64_t)i * 0x38 + 0x10);
        int32_t cnt = 0;
        if (!arr || !coop_rd(tab + (uint64_t)i * 0x38 + 8, &cnt, 4) || cnt <= 0 || cnt > 64) continue;
        if (r >= arr && r < arr + (uint64_t)cnt * 0xf8 && !((r - arr) % 0xf8)) return coop_rd(tab + (uint64_t)i * 0x38, key, 4), *idx = (int32_t)((r - arr) / 0xf8), 1;
    }
    return 0;
}
static uint64_t rec_at(uint64_t s, uint32_t key, int32_t idx) {
    uint64_t tab = coop_rd_ptr(s + 0x20);
    int32_t n = 0;
    if (!tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 64) return 0;
    for (int i = 0; i < n; i++) {
        uint32_t k = 0;
        int32_t cnt = 0;
        uint64_t arr = coop_rd_ptr(tab + (uint64_t)i * 0x38 + 0x10);
        if (arr && coop_rd(tab + (uint64_t)i * 0x38, &k, 4) && k == key && coop_rd(tab + (uint64_t)i * 0x38 + 8, &cnt, 4) && idx >= 0 && idx < cnt) return arr + (uint64_t)idx * 0xf8;
    }
    return 0;
}

// ---- A copy's pool in step with its owner's ------------------------------------------------------------------------
// A Shooter slot's byte at +0x34 is how many of its records are in use: the Shooter's loop main+0x1bf7fe0 walks records
// 0 to min(+0x34, +8) [read], +8 being the slot's record count. The request main+0x1bfd6a8(S, key, n) raises it by n,
// capped at +8; on the slot's first use (+0x24 still -1) it first counts one more and sets +0x24 to that count less 1,
// so a first request adds n + 1 [read: its disassembly; it writes nothing else]. The owner's graph asks it as it plays,
// a copy's graph never runs, so a copy's pool lagged its owner's: game A's Stalnox had 2 Ribs in use where B's had 3,
// B threw its third, and A, asked by the old copies' ask (n 0xff, the slot to its capacity), made a fourth that B never
// had (survey-builder's build/moves-ribs1). So the owner states its slot's count with each shot it states (MShot.want)
// and in ENM_SHS (fn main+0x1bfd6a8: a1 the key, a2 the count) on each change and every 5 s, and the copy's slot is
// grown to that count, never shrunk: at its bind, from the last ENM_SHS (en_shs_precalc), and at each replay. A record
// below the count the copy's game already had is not made again by any request [read: the request only raises +0x34].
static uint64_t slot_of(uint64_t s, uint32_t key) {   // the slot of that key in the Shooter's first table, 0 none
    uint64_t tab = s ? coop_rd_ptr(s + 0x20) : 0;
    int32_t n = 0;
    if (!tab || !key || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 64) return 0;
    for (int i = 0; i < n; i++) {
        uint32_t k = 0;
        if (coop_rd(tab + (uint64_t)i * 0x38, &k, 4) && k == key) return tab + (uint64_t)i * 0x38;
    }
    return 0;
}
static int slot_used(uint64_t s, uint32_t key) {   // the slot's records in use (+0x34), 0 none or no slot
    uint64_t sl = slot_of(s, key);
    uint8_t u = 0;
    return sl && coop_rd(sl + 0x34, &u, 1) ? u : 0;
}
// The copy's slot of that key grown to want records in use (at most its +8). 1 grown, 0 not (already there, no slot).
// The request where it lands there. It cannot in one case: the slot's first use (+0x24 still -1) and want one above the
// count. There the request sets +0x24 to min(+0x34 + 1, +8) - 1 and +0x34 to that count + 1, then adds n, and n 0 does
// nothing, so every call lands at least two above [read: main+0x1bfd6a8, 0x1bfd6f4 to 0x1bfd764]. There the request's own
// two writes are made here as it makes them: the int32 +0x24 (its cursor) set to the old count, the byte +0x34 to want.
// It writes nothing else.
static int slot_grow(Cpu *c, uint64_t s, uint32_t key, int want, int at_bind, uint64_t actor) {
    uint64_t sl = slot_of(s, key);
    uint8_t own = 0;
    int32_t cap = 0, cur = -1;
    if (!sl || !coop_rd(sl + 0x34, &own, 1) || !coop_rd(sl + 8, &cap, 4) || !coop_rd(sl + 0x24, &cur, 4) || cap <= 0 || cap > 64) return 0;
    if (want > cap) want = cap;
    if (want <= own) return 0;
    int n = want - own - (cur == -1), direct = n < 1;
    if (!direct) coop_guest_call(c, MOD_MAIN_BASE + 0x1bfd6a8, s, (uint64_t)key, (uint64_t)(uint8_t)n, 0);
    else ST32(sl + 0x24, (uint32_t)own), ST8(sl + 0x34, (uint8_t)want), atomic_fetch_add(&n_grow_direct, 1);
    uint8_t now = 0;
    int32_t cur2 = 0;
    coop_rd(sl + 0x34, &now, 1), coop_rd(sl + 0x24, &cur2, 4);
    if (now != want) atomic_fetch_add(&n_grow_bad, 1);
    atomic_fetch_add(at_bind ? &n_grow_bind : &n_grow_replay, 1);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 40)
        rt_log("coop: en: shot: pool: the copy %llx's slot %08x grown to its owner's %d records in use (%s): %d -> %d of %d, cursor %d -> %d%s", (unsigned long long)actor, key, want, at_bind ? "its owner's statement" : "a replayed shot",
               (int)own, (int)now, (int)cap, (int)cur, (int)cur2, direct ? ", the request's writes made here (its first use, one short)" : "");
    return 1;
}
// (copy) per cell, the owner's last stated counts by slot key (ENM_SHS fn main+0x1bfd6a8); (owner) what was last stated
#define CNT_K 4
static struct { Enid id; uint32_t key[CNT_K]; uint8_t want[CNT_K]; } cnt_in[EN_MAP_N], cnt_out[EN_MAP_N];   // (for the enemy id: a cell another enemy comes to starts empty)
static uint32_t cnt_out_frame[EN_MAP_N];
static void watch_add(uint64_t r, uint32_t key, int copy);
static const char *block_here(const Shot *h, uint8_t *q, uint64_t r, int *co_out);   // (below: the owner's request block rebuilt here)
static void jw_add(uint64_t enemy, uint64_t r, uint32_t key, int32_t idx, int copy, unsigned no);
static void bf_add(uint64_t proj, uint64_t shooter, int copy, const char *bone);   // ("A held shot's bone follow", below)
// An enemy's equipment: what slot k holds, and what is fused to it (the link at +0xb0 of the weapon's [comps+0x208]).
static uint64_t held_of(uint64_t enemy, int k, int fused) {
    uint64_t eu = coop_eq_field(enemy), ref = eu ? coop_rd_ptr(eu + 0x20 + (uint64_t)k * 0x18 + 8) : 0, w = ref ? coop_rd_ptr(ref + 0x40) : 0;
    if (!fused || !w) return w;
    uint64_t wc = coop_rd_ptr(coop_actor_comps(w) + 0x208), aref = wc ? coop_rd_ptr(wc + 0xb0 + 8) : 0;
    return aref ? coop_rd_ptr(aref + 0x40) : 0;
}
// The actor whose Shooter a stated shot is for, on this game's actor of that enemy (0: it holds no such thing here).
static uint64_t via_actor(uint64_t enemy, uint8_t via) {
    if (!via) return enemy;
    int k = (via & 0x7f) - 1;
    return k >= 0 && k < EN_EQ_N ? held_of(enemy, k, via & 0x80) : 0;
}

// ---- A projectile's own shots ------------------------------------------------------------------------------------------
// Some projectiles shoot too, with a Shooter of their own: the King Gleeok's huge ice beam rains its Drake_Icicles, a
// Mucktorok's beams theirs. Before, each game's projectile made its own once it had its owner's target,
// so the two games' rains fell apart, and where the copy's projectile had no such target its shots were left to the
// object sync. Now they are the parent's owner's, as its own shots are: the owner
// states each of them with the record whose projectile shot it (pkey/pidx of the Shooter via names, sub 1), the copy
// makes it on its own projectile of that record, and a copy's projectile's own calls are refused (en_shot_copy_hook),
// each kind counted. The bytes a second they take are logged with the shot counts.
static _Atomic uint32_t n_sub_stated, n_sub_unparented, n_sub_done, n_sub_noproj, n_sub_refused;
static _Atomic uint64_t n_sub_bytes;
static uint64_t sub_sec, sub_sec_b, sub_peak, sub_first_ns, sub_last_ns;   // (shot_state, phase 0)
// The record of enemy's own Shooter, or of the Shooter of what it holds or has fused, whose projectile is proj: 1 found,
// with its Shooter's via and its key and index.
static int sub_parent(uint64_t enemy, uint64_t proj, uint8_t *via, uint32_t *key, int32_t *idx) {
    if (proj < 0x10000) return 0;
    for (int v = 0; v <= 2 * EN_EQ_N; v++) {
        uint8_t vv = v == 0 ? 0 : v <= EN_EQ_N ? (uint8_t)v : (uint8_t)(0x80 | (v - EN_EQ_N));
        uint64_t of = via_actor(enemy, vv), s = of ? coop_rd_ptr(coop_actor_comps(of) + 0x448) : 0, tab = s ? coop_rd_ptr(s + 0x20) : 0;
        int32_t n = 0;
        if (!tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 64) continue;
        for (int i = 0; i < n; i++) {
            uint64_t arr = coop_rd_ptr(tab + (uint64_t)i * 0x38 + 0x10);
            int32_t cnt = 0;
            if (!arr || !coop_rd(tab + (uint64_t)i * 0x38 + 8, &cnt, 4) || cnt <= 0 || cnt > 64) continue;
            for (int j = 0; j < cnt; j++) {
                uint64_t ref = coop_rd_ptr(arr + (uint64_t)j * 0xf8 + 0x28);
                if (ref && coop_rd_ptr(ref + 0x40) == proj) return *via = vv, coop_rd(tab + (uint64_t)i * 0x38, key, 4), *idx = j, 1;
            }
        }
    }
    return 0;
}

// For a shot's hit reaction (coop_enemy_hitfx.c): which record of which Shooter has this projectile, the same in every game, and
// the projectile this game has in such a record. Read only, and no lock: the enemy is the caller's. (By the links' ids, as a
// record's old reference may be another actor's now.)
static int proj_rec(uint64_t of, uint64_t proj, uint32_t *key, int32_t *idx) {   // (the record of that actor's own Shooter)
    uint64_t s = of ? coop_rd_ptr(coop_actor_comps(of) + 0x448) : 0, tab = s ? coop_rd_ptr(s + 0x20) : 0;
    int32_t n = 0;
    if (!proj || !tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 64) return 0;
    for (int i = 0; i < n; i++) {
        uint64_t sl = tab + (uint64_t)i * 0x38, arr = coop_rd_ptr(sl + 0x10);
        int32_t cnt = 0;
        if (!arr || !coop_rd(sl + 8, &cnt, 4) || cnt <= 0 || cnt > 64) continue;
        for (int k = 0; k < cnt; k++)
            if (coop_link_actor(arr + (uint64_t)k * 0xf8 + 0x20) == proj) return *idx = k, coop_rd(sl, key, 4) && *key;
    }
    return 0;
}
// (via_actor by the links' ids: a slot emptied keeps its reference, which may be another actor's now, coop_gear_row_actor)
static uint64_t via_live(uint64_t enemy, uint8_t via) {
    if (!via) return enemy;
    int k = (via & 0x7f) - 1;
    uint64_t w = k >= 0 && k < EN_EQ_N ? coop_gear_row_actor(coop_eq_field(enemy), k) : 0;
    return w && (via & 0x80) ? coop_gear_attachment(w) : w;
}
static int proj_rec_held(uint64_t enemy, uint64_t proj, uint8_t *via, uint32_t *key, int32_t *idx) {   // (of the enemy's, or of what it holds or has fused)
    for (int v = 0; v <= 2 * EN_EQ_N; v++) {
        *via = v <= EN_EQ_N ? (uint8_t)v : (uint8_t)(0x80 | (v - EN_EQ_N));
        if (proj_rec(via_live(enemy, *via), proj, key, idx)) return 1;
    }
    return 0;
}
int coop_enemy_shot_path(uint64_t enemy, uint64_t proj, EnShotPath *p) {
    memset(p, 0, sizeof *p);
    if (!proj) return 0;
    if (proj_rec_held(enemy, proj, &p->via, &p->key, &p->idx)) return 1;
    // (a projectile's own shot: its shooter, the link at +0x70 of its Shootable component, is a record's projectile)
    uint64_t sb = coop_rd_ptr(coop_actor_comps(proj) + 0x440), parent = sb ? coop_link_actor(sb + 0x70) : 0;
    if (parent && proj_rec_held(enemy, parent, &p->via, &p->pkey, &p->pidx) && proj_rec(parent, proj, &p->key, &p->idx)) return p->sub = 1;
    memset(p, 0, sizeof *p);
    return 0;
}
uint64_t coop_enemy_shot_proj(uint64_t enemy, const EnShotPath *p) {
    uint64_t of = p->key ? via_live(enemy, p->via) : 0;
    for (int up = p->sub != 0; of && up >= 0; up--) {   // (the parent's record first, then its own)
        uint64_t s = coop_rd_ptr(coop_actor_comps(of) + 0x448), r = s ? rec_at(s, up ? p->pkey : p->key, up ? p->pidx : p->idx) : 0;
        of = r ? coop_link_actor_live(r + 0x20) : 0;
    }
    return of;
}

// A copy's beam rains nothing of its own (history/PLAN.md D42). Refusing its calls is not all: the beam's AI still runs its node.
//   - The King Gleeok's ice beam (ExecuteDrakeBurstBeamLargeIce, vtable main+0x375e7d8) marks the ground (Fall_Point, by
//     main+0x2292464) where it would have rained, whether or not its prepare was made (main+0x22903c4), so the copy's
//     marks stood where no pillar falls and none where one does.
//   - Before its prepare the game may put the pool's oldest projectile to sleep for it (main+0x1bf988c), and the electric
//     beam (vtable main+0x375e6b8, update main+0x228e6bc) puts all its lightnings to sleep as it starts each twelve
//     (main+0x1bfa4e0): its owner's, shown here, at this game's own moments [all read].
// So the node's wait for its next shot (+0x28, the electric's +0x38, in 30ths of a second) is kept from running out while
// the beam is a copy's. The node is found at a refused call: its caller keeps it in x19, which is on the guest stack by
// then; the class and the actor are checked at each use. That first call's mark is kept out by the list's own limit
// (+0x84 put at its count, +0x80), given back at the next pre-calc. The marks are made by the replay, at the owner's
// place: the request's FallPos cell (type 5, its three floats at +0x98), 45 of those units long as the node's own
// (main+0x2292614), and the sleep before each twelve as a shot comes over 2 s after the last (the node waits 250 units).
#define RAIN_N 8
#define RAIN_ELEC 0x9b378be6u   // (the electric beam's lightnings: the record name its node gives)
static const struct { uint32_t vt, wait; } rain_class[2] = {{0x375e7d8, 0x28}, {0x375e6b8, 0x38}};
static struct { uint64_t node, proj; int64_t shot_ns; int cell, kind; int32_t cap; } rain[RAIN_N];   // (shot_ns: its owner's last shot's, the session's clock)
static struct { _Alignas(16) uint8_t pair[16]; uint64_t until; } rain_mark[32];
static _Atomic int rain_lk, rain_any;   // (the lock of both tables: an enemy's pre-calc and its beam's AI run on several threads)
static void rain_lock(void) { while (atomic_exchange_explicit(&rain_lk, 1, memory_order_acquire)) {} }
static void rain_unlock(void) { atomic_store_explicit(&rain_lk, 0, memory_order_release); }
static int rain_is(uint64_t node, uint64_t proj, int kind) {
    uint64_t a = node > 0x10000 && coop_rd_ptr(node) == MOD_MAIN_BASE + rain_class[kind].vt ? coop_rd_ptr(node + 8) : 0, b = a ? coop_rd_ptr(a + 8) : 0;
    return b && coop_rd_ptr(b + 0x1f8) == proj;
}
static void rain_call(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    uint64_t x[31], sp = c->sp, pc = c->pc;
    memcpy(x, c->x, sizeof x);
    coop_guest_call(c, MOD_MAIN_BASE + fn, a0, a1, a2, a3);
    memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
}
// (a refused call of a copy's projectile's Shooter)
static void rain_refused(Cpu *c, uint64_t proj, int cell, int prepare) {
    char nm[48];
    coop_actor_name(proj, nm, sizeof nm);
    int kind = !strcmp(nm, "Drake_Burst_Beam_Large_Ice") ? 0 : !strcmp(nm, "Drake_Burst_Beam_Large_Electric") ? 1 : -1;
    if (kind < 0) return;
    int at = -1;
    rain_lock();
    for (int i = 0; i < RAIN_N && at < 0; i++) if (rain[i].node && rain[i].proj == proj && rain[i].kind == kind && rain_is(rain[i].node, proj, kind)) at = i;
    if (at < 0) {
        static __thread uint64_t st[0x80];
        uint64_t node = 0;
        for (int j = 19; j <= 28 && !node; j++) if (c->x[j] > 0x100000 && !(c->x[j] & 7) && rain_is(c->x[j], proj, kind)) node = c->x[j];
        for (int k = 0; k < 0x600 && !node && coop_rd(c->sp + (uint64_t)k * 8, st, sizeof st); k += 0x80)   // (a Shooter's prepare keeps a block of 0x1980 bytes there)
            for (int j = 0; j < 0x80 && !node; j++) if (st[j] > 0x100000 && !(st[j] & 7) && rain_is(st[j], proj, kind)) node = st[j];
        for (int i = 0; node && i < RAIN_N && at < 0; i++) if (!rain[i].node || !rain_is(rain[i].node, rain[i].proj, rain[i].kind)) at = i;
        if (at >= 0) rain[at].node = node, rain[at].proj = proj, rain[at].kind = kind, rain[at].shot_ns = (int64_t)coop_sess_frame_ns(), rain[at].cap = 0;
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 12) rt_log("coop: en: shot: the copy's %s %llx would rain its own: its node %s", nm, (unsigned long long)proj, at >= 0 ? "held" : node ? "found, no slot" : "not found on the stack");
    }
    if (at >= 0) {
        int32_t lim[2];
        rain[at].cell = cell;
        atomic_store(&rain_any, 1);
        if (!kind && prepare && !rain[at].cap && coop_rd(rain[at].node + 0x80, lim, 8) && lim[0] >= 0 && lim[0] < lim[1])
            rain[at].cap = lim[1], atomic_store((_Atomic int32_t *)(uintptr_t)(rain[at].node + 0x84), lim[0]);
    }
    rain_unlock();
}
// (each copy's pre-calc: its beams' nodes held, the marks ended at their time)
static void rain_precalc(Cpu *c, int cell) {
    if (!atomic_load_explicit(&rain_any, memory_order_relaxed)) return;
    static __thread _Alignas(16) uint8_t end[32][16];
    int n = 0;
    uint64_t now = en_now();
    rain_lock();
    for (int i = 0; i < RAIN_N; i++) {
        uint64_t node = rain[i].node;
        if (!node || rain[i].cell != cell) continue;
        if (!rain_is(node, rain[i].proj, rain[i].kind)) { rain[i].node = 0; continue; }
        if (rain[i].cap) atomic_store((_Atomic int32_t *)(uintptr_t)(node + 0x84), rain[i].cap), rain[i].cap = 0;
        float wait = 30.0f;
        uint32_t w;
        memcpy(&w, &wait, 4);
        atomic_store((_Atomic uint32_t *)(uintptr_t)(node + rain_class[rain[i].kind].wait), w);
    }
    for (int i = 0; i < 32; i++) if (rain_mark[i].until && now > rain_mark[i].until) memcpy(end[n++], rain_mark[i].pair, 16), rain_mark[i].until = 0;
    rain_unlock();
    for (int k = 0; k < n; k++) rain_call(c, 0x6e34e8, (uint64_t)(uintptr_t)end[k], (uint64_t)(uint32_t)-1, 0, 0);
}
// (this game runs the enemy now: the mark list's limit given back, where no copy's pre-calc came between)
// (proj 0: every beam of that cell's enemy, at its take-over: a beam that shoots no more would keep the limit)
static void rain_owned(uint64_t proj, int cell) {
    if (!atomic_load_explicit(&rain_any, memory_order_relaxed)) return;
    rain_lock();
    for (int i = 0; i < RAIN_N; i++)
        if (rain[i].node && (proj ? rain[i].proj == proj : rain[i].cell == cell) && rain[i].cap && rain_is(rain[i].node, rain[i].proj, rain[i].kind)) atomic_store((_Atomic int32_t *)(uintptr_t)(rain[i].node + 0x84), rain[i].cap), rain[i].cap = 0;
    rain_unlock();
}
// (before the replay's prepare of a projectile's own shot: the electric beam's lightnings of its last twelve put away)
// (by the time its owner made the shot, so one tried again, or a twelve that comes late in pieces, is not taken for a new)
static void rain_before(Cpu *c, uint64_t proj, uint64_t s, uint32_t key, int cell, int64_t ns) {
    int first = 0;
    if (key != RAIN_ELEC) return;
    rain_lock();
    for (int i = 0; i < RAIN_N; i++)
        if (rain[i].node && rain[i].cell == cell && rain[i].proj == proj && rain[i].kind == 1 && ns > rain[i].shot_ns) first = ns - rain[i].shot_ns > 2 * (int64_t)SEC, rain[i].shot_ns = ns;
    rain_unlock();
    if (first) rain_call(c, 0x1bfa4e0, s, key, 0, 0);
}
// (after it: the ice beam's mark, at its owner's place)
static void rain_after(Cpu *c, uint64_t proj, const uint8_t *q, int co) {
    char nm[48];
    int32_t n = 0, at = -1;
    if (!co || strcmp(coop_actor_name(proj, nm, sizeof nm), "Drake_Burst_Beam_Large_Ice")) return;
    memcpy(&n, q + co - 8, 4);
    static __thread _Alignas(16) float pos[4];
    static __thread _Alignas(16) uint8_t pair[16];
    static __thread const char *key;
    for (int k = 0; k < n && k < 32 && at < 0; k++) {
        uint32_t type = 0;
        memcpy(&type, q + co + k * 0xc8, 4);
        if (type == 5 && !strncmp((const char *)q + co + k * 0xc8 + 0x14, "FallPos", 8)) at = k, memcpy(pos, q + co + k * 0xc8 + 0x98, 12);
    }
    uint64_t user = at >= 0 && isfinite(pos[0]) && isfinite(pos[1]) && isfinite(pos[2]) ? coop_rd_ptr(coop_actor_comps(proj) + 0x68) : 0;
    if (!user) return;
    static const uint8_t empty[16] = {0xff, 0, 0xff, 0xff, 0, 0, 0, 0, 0xff, 0, 0xff, 0xff, 0, 0, 0, 0};   // (two handles as main+0x2292614 starts them)
    memcpy(pair, empty, 16), pos[3] = 0, key = "Fall_Point";
    rain_call(c, 0x6d24a4, user, (uint64_t)(uintptr_t)&key, (uint64_t)(uintptr_t)pair, 2);
    rain_call(c, 0x6d2354, (uint64_t)(uintptr_t)pair, (uint64_t)(uintptr_t)pos, 0, 0);
    int slot = -1;
    rain_lock();
    for (int i = 0; i < 32 && slot < 0; i++) if (!rain_mark[i].until) slot = i;
    if (slot >= 0) memcpy(rain_mark[slot].pair, pair, 16), rain_mark[slot].until = en_now() + 1500000000ull, atomic_store(&rain_any, 1);
    rain_unlock();
    if (slot < 0) rain_call(c, 0x6e34e8, (uint64_t)(uintptr_t)pair, (uint64_t)(uint32_t)-1, 0, 0);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 12) rt_log("coop: en: shot: the copy's ice beam %llx: its owner's mark at %.2f %.2f %.2f%s", (unsigned long long)proj, pos[0], pos[1], pos[2], slot < 0 ? " (no slot: ended)" : "");
}

// Where a request block's 32 parameter cells start (0: the block is not laid out as known). The list header sits at Q+8 in
// a shoot's block and at Q+0x18 in a prepare's; its pointer to the cells points just past itself.
static int cells_at(const uint8_t *q, uint64_t q_addr, int kind) {
    int hdr = kind == 2 ? 8 : 0x18;
    uint64_t cp;
    int32_t cnt;
    memcpy(&cp, q + hdr + 8, 8), memcpy(&cnt, q + hdr + 0x10, 4);
    return cp == q_addr + (uint64_t)hdr + 0x18 && cnt >= 0 && cnt <= 32 ? hdr + 0x18 : 0;
}

// 1: the game's call reads the block's parameters. A prepare always does; a shoot only with bit 3 of Q+0x1939 set
// (main+0x1bfbc44), so without it the header may be stack leftovers [read, Ghidra 2026-12-18].
static int params_read(const Shot *h) { return h->kind != 2 || (h->q[0x1939] & 8); }

// A text cell: type 1, whose value at +0x98 points to its text. The actor create of a prepare copies that text
// (main+0xa6d7f0, the create's parameter loop over the block's cells up to their count, calls main+0x187db28, which
// copies the text the cell points to) [read, Ghidra 2026-11-19]. The pointer is into the owner's memory: an electric
// Chuchu's prepare names its XLinkKey ('Attack') so, and in the third survey's Zombie_Boss run game B's copy was given
// A's address of the text and crashed reading it (FATAL in main+0x187db28 at A's 0x362dfd578, which A's log named a
// FOREIGN ADDRESS of cell 1 'XLinkKey' type 1 at +0x98). So the owner puts each such text in the block, in the cells
// past the count, which the create does not read, one text a cell at its +0x18 (the copy's rebuild writes +8 to +0x14
// of every cell), and points the cell there; the copy's rebuilt block then points into itself like every other pointer
// into the block. Of the cells the survey logged, only these held an address; the
// other foreign words were numbers (type 3 floats, type 4) or past the cells [seen: the FOREIGN ADDRESS lines of the
// survey and overnight logs kept on 2026-11-19, each place logged once a session and 24 places at most].
#define TEXT_CELL 1
#define TEXT_SZ 0x40
static int in_image(uint64_t v) {   // (in one of the game's modules, the same in every game; not the gaps between them)
    return (v >= MOD_MAIN_BASE && v < MOD_MAIN_BASE + MOD_MAIN_SIZE) || (v >= MOD_SUBSDK0_BASE && v < MOD_SUBSDK0_BASE + MOD_SUBSDK0_SIZE) || (v >= MOD_SDK_BASE && v < MOD_SDK_BASE + MOD_SDK_SIZE);
}
// The owner: each text cell's text moved into the block (h->q, this game's copy of it). 0 when a text did not fit (logged).
static int texts_inline(Shot *h, int co, int cnt, const char *who) {
    int next = cnt, ok = 1;
    for (int k = 0; k < cnt; k++) {
        uint8_t *cell = h->q + co + k * 0xc8;
        uint32_t type = 0;
        uint64_t vp = 0;
        memcpy(&type, cell, 4), memcpy(&vp, cell + 0x98, 8);
        if (type != TEXT_CELL || !vp || (vp >= h->q_addr && vp < h->q_addr + Q_SZ) || in_image(vp)) continue;
        char t[TEXT_SZ] = "";
        int n = 0;
        while (n < TEXT_SZ - 1 && coop_rd(vp + (uint64_t)n, &t[n], 1) && t[n]) n++;
        t[n] = 0;
        if (next >= 32) {
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 10) rt_log("coop: en: shot: a request block of %s has no room for cell %d's text: its copies make no such call", who, k);
            ok = 0;
            continue;
        }
        int at = co + next++ * 0xc8 + 0x18;
        memcpy(h->q + at, t, (size_t)n + 1);
        vp = h->q_addr + (uint64_t)at;
        memcpy(cell + 0x98, &vp, 8);
        static _Atomic int said_t;
        if (atomic_fetch_add(&said_t, 1) < 10) rt_log("coop: en: shot: a request block of %s: cell %d's text '%s' goes with it", who, k, t);
    }
    return ok;
}
// The copy: each text cell of the rebuilt block (q, standing at here) points to a text that ends, in the block or in the
// game's image. -1 when all is well, else the first cell that does not.
static int texts_foreign(const uint8_t *q, uint64_t here, int co) {
    int32_t cnt = 0;
    if (!co) return -1;
    memcpy(&cnt, q + co - 8, 4);
    for (int k = 0; k < cnt && k < 32; k++) {
        uint32_t type = 0;
        uint64_t vp = 0;
        memcpy(&type, q + co + k * 0xc8, 4), memcpy(&vp, q + co + k * 0xc8 + 0x98, 8);
        if (type != TEXT_CELL || !vp) continue;
        if (vp >= here && vp < here + Q_SZ) {
            if (!memchr(q + (vp - here), 0, (size_t)(here + Q_SZ - vp))) return k;
            continue;
        }
        int n = 0;
        char ch = 1;
        while (n < 1024 && in_image(vp + (uint64_t)n) && coop_rd(vp + (uint64_t)n, &ch, 1) && ch) n++;
        if (ch || n >= 1024) return k;
    }
    return -1;
}

// The net for the mistake of the track bone's name: any other word of a captured block that is an address of this
// game's memory (not into the block, not into the game's image) reaches a copy's game as it is, where it names
// something else. Six of the cells' value types (1, 6, 9, 0xd, 0xe, 0x14) hold eight bytes that may be such an
// address; what each holds was not read. Each place is logged once with what the address names here, so a next case
// is seen in a log and not in a play session.
static void foreign_note(const Shot *h, int co, const char *who) {
    static _Atomic uint32_t seen[24];
    // (a cell's value itself, of the five types whose value is not read: its own net, by type and name. The one below logs
    // each place once, so a place taken first by what lies past a value hid it; history/PLAN.md D139)
    static _Atomic uint32_t seen5[32];
    int32_t cnt5 = 0;
    if (co) memcpy(&cnt5, h->q + co - 8, 4);
    for (int ci = 0; co && ci < cnt5 && ci < 32; ci++) {
        uint32_t type = 0, hn = COOP_FNV_SEED;
        uint64_t v = 0;
        uint8_t t[8];
        char name[0x80] = "";
        memcpy(&type, h->q + co + ci * 0xc8, 4), memcpy(&v, h->q + co + ci * 0xc8 + 0x98, 8), memcpy(name, h->q + co + ci * 0xc8 + 0x14, 0x7f);
        if (type != 6 && type != 9 && type != 0xd && type != 0xe && type != 0x14) continue;
        hn = coop_fnv1a_str(hn, name);
        int addr = v >= 0x10000 && !(v >= h->q_addr && v < h->q_addr + Q_SZ) && !(v >= MOD_MAIN_BASE && v < MOD_MAIN_BASE + 0x8000000ull) && plat_mem_read(v, t, 8);
        uint32_t tag = (hn ^ type * 2654435761u ^ (addr ? 0x5bd1e995u : 0)) | 1;
        for (int i = 0; i < 32; i++) {
            uint32_t have = atomic_load(&seen5[i]);
            if (have == tag) break;
            if (have || !atomic_compare_exchange_strong(&seen5[i], &have, tag)) continue;
            rt_log("coop: en: shot: a %s block of %s: cell %d '%s' of type %u holds %llx: %s", h->kind == 2 ? "shoot" : "prepare", who, ci, name, type, (unsigned long long)v, addr ? "AN ADDRESS of this game" : "no address");
            break;
        }
    }
    for (int k = 8; k + 8 <= Q_SZ; k += 8) {
        uint64_t v;
        uint8_t t[25] = {0};
        memcpy(&v, h->q + k, 8);
        if ((k == 8 && h->kind == 1) || v < 0x10000 || (v >= h->q_addr && v < h->q_addr + Q_SZ) || (v >= MOD_MAIN_BASE && v < MOD_MAIN_BASE + 0x8000000ull) || !plat_mem_read(v, t, 24)) continue;
        uint32_t tag = (uint32_t)h->kind << 16 | (uint32_t)k;
        int isnew = 0;
        for (int i = 0; i < 24 && !isnew; i++) {
            uint32_t have = atomic_load(&seen[i]);
            if (have == tag) break;
            if (!have) { if (atomic_compare_exchange_strong(&seen[i], &have, tag)) isnew = 1; else if (have == tag) break; }
        }
        if (!isnew) continue;
        int ci = co && k >= co && k < co + 32 * 0xc8 ? (k - co) / 0xc8 : -1;
        uint32_t type = 0;
        char name[0x80] = "";
        if (ci >= 0) memcpy(&type, h->q + co + ci * 0xc8, 4), memcpy(name, h->q + co + ci * 0xc8 + 0x14, 0x7f);
        for (int i = 0; i < 24; i++) if (t[i] && (t[i] < 0x20 || t[i] >= 0x7f)) t[i] = '.';
        rt_log("coop: en: shot: FOREIGN ADDRESS in a %s block of %s at +%#x: %llx (cell %d '%s' type %u, +%#x in it); it names here '%s': a copy's game gets the address as it is",
               h->kind == 2 ? "shoot" : "prepare", who, k, (unsigned long long)v, ci, name, type, ci >= 0 ? (k - co) % 0xc8 : 0, (const char *)t);
    }
}

// The same net for the small requests the sync states as bytes (an action request, a node's arm request, a throw's):
// the first 2000 of them are looked through, each place logged once. `skip` is an offset known to be a pointer and
// handled (-1: none).
void en_foreign_scan(const char *what, const uint8_t *p, int n, int skip) {
    static _Atomic uint32_t seen[32], calls;
    if (atomic_load_explicit(&calls, memory_order_relaxed) > 2000) return;
    atomic_fetch_add(&calls, 1);
    uint32_t hw = COOP_FNV_SEED;
    hw = coop_fnv1a_str(hw, what);
    for (int k = 0; k + 8 <= n; k += 8) {
        uint64_t v;
        uint8_t t[25] = {0};
        memcpy(&v, p + k, 8);
        if (k == skip || v < 0x10000 || (v >= MOD_MAIN_BASE && v < MOD_MAIN_BASE + 0x8000000ull) || !plat_mem_read(v, t, 24)) continue;
        uint32_t tag = (hw + (uint32_t)k * 2654435761u) | 1;
        int isnew = 0;
        for (int i = 0; i < 32 && !isnew; i++) {
            uint32_t have = atomic_load(&seen[i]);
            if (have == tag) break;
            if (!have) { if (atomic_compare_exchange_strong(&seen[i], &have, tag)) isnew = 1; else if (have == tag) break; }
        }
        if (!isnew) continue;
        for (int i = 0; i < 24; i++) if (t[i] && (t[i] < 0x20 || t[i] >= 0x7f)) t[i] = '.';
        rt_log("coop: en: FOREIGN ADDRESS in %s at +%#x: %llx; it names here '%s': a copy's game gets the address as it is", what, k, (unsigned long long)v, (const char *)t);
    }
}

// ---- An arrow's attachment (the tester's Talus play on 0c71f55f: a Bokoblin_Guard_Middle's arrows glowed electric in
// the game that ran it and were plain in the other; research enemy/gaps/R46-enemy-arrow-element.md) [read there] --------
// The arrow is always NormalArrow; the element is a second actor, an ElectricalFruit from the enemy's placement key
// EquipmentUser_Attachment_Arrow, held ready in the equipment user's link EU+0x15c0 (EU = [comps+0x230]; main+0xc48d68
// asks for it). The EU's arrow prepare main+0x1b75888 runs the Shooter's prepare and, only when that took, wakes the
// held fruit (main+0x9d5414) and asks for the next one; EU+0x4600 bit 33 (set by the owner's utility graph,
// OneShotInvalidateArrowAttachment) drops it instead. The fruit fuses itself to the arrow in its own attachment update.
// No random roll. A copy's shot replay calls the bare prepare main+0x1bf9af8, so its arrow is never given its fruit.
// Stated here so far (the record and check.py; the copy's wake is NOT done, see history/PLAN.md): the owner logs, at each
// arrow it shoots, the fruit its EU's link holds then (the one its prepare woke) and bit 33, and the copy, at each shoot
// it replays, what its own link holds. check.py pairs them.
static const char *eu_ready(uint64_t actor, char *nm, int n, int *b33) {
    uint64_t eu = coop_eq_field(actor), a = eu ? coop_link_actor(eu + 0x15c0) : 0, w = 0;   // (its target link)
    *b33 = eu && coop_rd(eu + 0x4600, &w, 8) ? (int)(w >> 33 & 1) : -1;
    if (!a) return "-";
    return coop_actor_name(a, nm, n);
}
// (said at the shoot, with what the link held just before it: after the EU's prepare the fruit it woke is in EU+0x15c0
// until the shoot drops it, R46 1.3; at the inner prepare the link is still empty, the ready one in its handle)
static void arrow_say(EnCell *m, uint32_t key, int32_t idx, int copy, const char *att, int b33) {
    int16_t ei = atomic_load(&m->en);
    // (each game's first ARROW_SAY_N, every one under TOTK_COOP_DEBUG; tools/coop/check.py shots_judged counts them, an
    // owner's against its copy's. At 400 both games of build/night-moves/Bokoblin_D stopped partway through their 500
    // and more shots, each at its own point, and the counts read as lost shots that were all made (shot_replay.py): so
    // the stop is said, and check.py leaves the count of a game that said it unjudged)
    enum { ARROW_SAY_N = 4000 };
    static _Atomic int said;
    if (ei < 0) return;
    int k = atomic_fetch_add(&said, 1);
    if (k == ARROW_SAY_N && !coop_debug()) rt_log("coop: en: shot: arrow: lines stop here, %d logged (TOTK_COOP_DEBUG=1 for every one)", ARROW_SAY_N);
    if (k >= ARROW_SAY_N && !coop_debug()) return;
    if (!copy)
        rt_log("coop: en: shot: arrow: %s %016llx (run here) shoots %08x/%d with %s (EU+0x4600 bit 33 %d)", en_tab[ei].name, (unsigned long long)en_tab[ei].id.a, key, (int)idx, att, b33);
    else
        rt_log("coop: en: shot: arrow: the copy %s %016llx shoots %08x/%d with %s", en_tab[ei].name, (unsigned long long)en_tab[ei].id.a, key, (int)idx, att);
}
// ---- The fruit on an arrow (research enemy/gaps/R61-archer-fruit-at-shoot.md, R46) ----------------------------------
// The equipment user's arrow prepare main+0x1b75888(EU) refuses when a record of its arrow key (EU+0x3ef8) is already
// prepared or held (main+0x1bfb2bc), else builds a prepare block (block+0x14 the record index, -1 to pick one) and runs
// the Shooter's prepare main+0x1bf8df4 (which, given an index, prepares that record, main+0x1bf92cc, else picks one;
// both reach the prepare our shot sync captures, main+0x1bf9af8), keeps the index at EU+0x3efc, moves a ready fruit
// request (EU+0x15d8, state 3) into the link EU+0x15c0 unless EU+0x4600 bit 33 drops it, wakes the fruit
// (main+0x9d5414) and asks for the next one (main+0xc48d68) [read: the function and its callees]. An enemy's
// own per-frame update (main+0x1b6e898) calls it, behind the gate main+0x1b7be9c (no equipment create in
// flight, the weapon at EU+0x68 not mid-request, EU+0x4600 bit 45 clear) and the bow drawn (main+0x3e322c(EU, 3)) [read,
// R61 4]; and that update runs on a copy too, so a copy prepared records of its own and woke its own fruit (16 of 25
// copy arrows at the Boss camp made a field, one where its owner's had none), while our read at the shoot found every
// owner's link empty (23 of its 25 arrows made a field, all logged "with -") [seen, R61].
// So (a NEW HOOK on main+0x1b75888, a hook-list change): the game that runs the enemy runs it, then reads the link and
// marks the prepare captured inside it (tl_cap) as woken with a fruit (MShot.fruit) and notes the fruit for the record's
// shoot line; a copy's own call is refused (0: main+0x1b6e898 ignores the answer. Of its three other callers the AI node's main+0x22287a4 and
// the tail call main+0x1d02910 pass it on or drop it, and the AI node's main+0x25254d0 takes 0 as its failure, as a refusal of the
// game's own: a copy's nodes decide nothing; tools/coop/callers.py) unless our replay makes it; and the
// replay of a prepare with a fruit calls it in place of the bare prepare when the game's own conditions hold, with the
// owner's record index given to the Shooter's prepare inside it (en_eu_force, from the v3 hook on main+0x1bf8df4) and
// bit 33 cleared, so the copy's own reserved fruit is woken for the same record; otherwise the bare prepare, as before.
// [guess: that the woken fruit is the one that ends on the arrow (R61);
// a game-data int the per-frame update also tests, not read, is not tested here]
#define FN_EU_PREP 0x1b75888
static __thread int tl_in_eu, tl_eu_ours;
static __thread Shot *tl_cap;
static __thread uint64_t tl_force_s;
static __thread int32_t tl_force_idx;
// A woken fruit is its enemy's, in each game its own: the object mirror's destroy watch saw a game's fruit burst and the
// other game set off its own fruit of the same key, five times in the first repro with copies carrying fruit
// ("player 1 destroyed ElectricalFruit ...: set off here too") [seen]. So each fruit woken here, owner's or copy's, is
// kept 20 s in a small set the mirror asks (coop_enemy_arrow_fruit, coop_destroys.c dwatch_fn and destroy_apply).
static _Atomic uint64_t fr_set[64], fr_ns[64], fr_by[64];
static _Atomic uint8_t fr_used[64], fr_fly[64];   // (its own shot replayed on it; its arrow shot: fruit_of_arrow, fruit_flies)   // (fr_by: the enemy whose arrow carries it: coop_enemy_fruit_maker)
static _Atomic uint32_t fr_n;
static uint32_t fr_key[64]; static int32_t fr_idx[64]; static _Atomic uint8_t fr_say[64];   // (the arrow's record; 1 new to charge_rec, 2 watched by it: "An arrow's charge")
static void fruit_mark(uint64_t actor, uint32_t key, int32_t idx) {
    uint64_t eu = coop_eq_field(actor), a = eu ? coop_link_actor(eu + 0x15c0) : 0;   // (its target link)
    if (a < 0x10000) return;
    en_held_add(a, actor);                               // fruit the object sync met first went out as this game's made one, and
                                                         // the owner's game showed a second beside its archer: build/rune2-1201/Lizalfos, 38046.26)
    uint32_t k = atomic_fetch_add(&fr_n, 1) % 64;
    atomic_store(&fr_say[k], 0), fr_key[k] = key, fr_idx[k] = idx;
    atomic_store(&fr_used[k], 0), atomic_store(&fr_fly[k], 0), atomic_store(&fr_by[k], actor), atomic_store(&fr_ns[k], plat_now_ns()), atomic_store(&fr_set[k], a);
    atomic_store(&fr_say[k], 1);
}
int coop_enemy_arrow_fruit(uint64_t a) {
    uint64_t now = plat_now_ns();
    for (int k = 0; k < 64; k++) if (atomic_load_explicit(&fr_set[k], memory_order_relaxed) == a && now - atomic_load_explicit(&fr_ns[k], memory_order_relaxed) < 20000000000ull) return 1;
    return 0;
}
// The enemy whose arrow carries the fruit a (0 none): a fruit's own shot, its field at the arrow's landing, has no enemy
// for its shooter, and its use line ("u", coop_check.c coop_check_shot_use) named no maker. In
// build/beh-night-bokoblin-one-hand-chase game A's copy's FireFruit, its arrow shot late as A's world stood, burst 9 m
// from its owner's: "maker not known", so the uses could not pair the two by their maker.
uint64_t coop_enemy_fruit_maker(uint64_t a) {
    uint64_t now = plat_now_ns();
    for (int k = 0; k < 64; k++)
        if (atomic_load_explicit(&fr_set[k], memory_order_relaxed) == a && now - atomic_load_explicit(&fr_ns[k], memory_order_relaxed) < 20000000000ull) return atomic_load_explicit(&fr_by[k], memory_order_relaxed);
    return 0;
}
// A copy's fused fruit, for its owner's fruit's own shot (its field, where its arrow landed): the shot names its fruit as
// the material fused to the enemy's equipment slot (via 0x80 | slot + 1), which in the owner's game is still the fruit
// of the arrow in flight when it bursts. On the copy, by then, the slot may hold the next arrow's fruit or none: in
// build/night-moves/Bokoblin_Bone game B's copies replayed 2 of 57 such shots on "no such record here" (150927.1) or
// on a record that shot nothing (150972.8), and its own fruit burst by itself 2 m off, or not at all (the uses: "woken
// in game A with none in game B"); one-hand-chase the same. So the oldest live fruit this copy's own arrow prepares
// woke (fruit_mark) whose Shooter has the record, its shot not yet replayed on it; 0 none. *kk: its row, which the
// caller marks used (fr_used) once its shoot is made, not before: a shoot not made (a text cell still the owner's,
// block_here) leaves the fruit for the next.
static uint64_t fruit_of_arrow(uint64_t actor, uint32_t key, int32_t idx, int *kk, uint64_t prev) {
    uint64_t now = plat_now_ns(), best = 0, bns = ~0ull;
    int bk = -1;
    // (prev: the fruit this shot's first try took. A retry keeps it while it still qualifies, not the oldest then: the
    // lead's review of f01c4375a, a retry re-picking another fruit)
    for (int k = 0; k < 64; k++) {
        uint64_t a = atomic_load(&fr_set[k]), ns = atomic_load(&fr_ns[k]);
        int32_t st = 0;
        if (a < 0x10000 || atomic_load(&fr_by[k]) != actor || !atomic_load(&fr_fly[k]) || atomic_load(&fr_used[k]) || now - ns > 20000000000ull || (ns >= bns && a != prev)) continue;
        if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 5) continue;
        uint64_t fs = coop_rd_ptr(coop_actor_comps(a) + 0x448);
        if (!fs || !rec_at(fs, key, idx)) continue;
        if (prev && a == prev) { best = a, bk = k; break; }
        best = a, bns = ns, bk = k;
    }
    *kk = bk;
    return best;
}
// (the copy's arrow shoot: the fruit its last arrow prepare woke flies with it from now. Only those are fruit_of_arrow's:
// the next arrow's fruit, still at the bow, is never set off for the one in flight)
static void fruit_flies(uint64_t actor) {
    uint64_t bns = 0;
    int bk = -1;
    for (int k = 0; k < 64; k++) {
        uint64_t ns = atomic_load(&fr_ns[k]);
        if (atomic_load(&fr_set[k]) >= 0x10000 && atomic_load(&fr_by[k]) == actor && !atomic_load(&fr_fly[k]) && ns > bns) bns = ns, bk = k;
    }
    if (bk >= 0) atomic_store(&fr_fly[bk], 1);
}
static _Atomic uint32_t n_fruit_arrow;   // (fused-fruit shots replayed on the copy's arrow's fruit, not its slot's)
static PlatMutex fn_lk = PLAT_MUTEX_INIT;
static struct { uint32_t key; int32_t idx; char name[32]; } fn_tab[EN_MAP_N][2];   // (per cell: the fruit noted at a record's prepare)
static void fruit_note(EnCell *m, uint32_t key, int32_t idx, const char *name) {
    int cell = en_cell(m);
    plat_mutex_lock(&fn_lk);
    int k = fn_tab[cell][0].key == key && fn_tab[cell][0].idx == idx ? 0 : fn_tab[cell][1].key == key && fn_tab[cell][1].idx == idx ? 1 : -1;
    if (k < 0) fn_tab[cell][1] = fn_tab[cell][0], k = 0;
    fn_tab[cell][k].key = key, fn_tab[cell][k].idx = idx;
    snprintf(fn_tab[cell][k].name, sizeof fn_tab[cell][k].name, "%s", name);
    plat_mutex_unlock(&fn_lk);
}
static void fruit_noted(EnCell *m, uint32_t key, int32_t idx, char *out, int n) {
    int cell = en_cell(m);
    snprintf(out, (size_t)n, "-");
    plat_mutex_lock(&fn_lk);
    for (int k = 0; k < 2; k++) if (fn_tab[cell][k].key == key && fn_tab[cell][k].idx == idx && fn_tab[cell][k].name[0]) { snprintf(out, (size_t)n, "%s", fn_tab[cell][k].name); fn_tab[cell][k].key = 0; break; }
    plat_mutex_unlock(&fn_lk);
}
// (the v3 hook on main+0x1bf8df4, coop_life.c) the copy's replay of an EU prepare: the owner's record index
void en_eu_force(Cpu *c) {
    if (!tl_force_s || c->x[0] != tl_force_s || c->x[1] < 0x10000 || tl_force_idx < 0) return;
    memcpy((void *)(uintptr_t)(c->x[1] + 0x14), &tl_force_idx, 4);
}
// (en_copy_hook, main+0x1b75888 at its entry; off: the actor is a copy here) 1: run or refused here
int en_eu_prep_hook(Cpu *c, EnCell *m, int off) {
    static __thread int deep;
    uint64_t eu = c->x[0], actor = eu > 0x10000 ? coop_rd_ptr(eu + 0x18) : 0;
    if (deep || !m || atomic_load_explicit(&m->actor, memory_order_relaxed) != actor) return 0;
    static _Atomic int said;
    if (off) {   // (a copy's own: its arrows and fruit are its owner's, made by the shot replay)
        if (tl_eu_ours) return 0;
        atomic_fetch_add(&n_eu_refused, 1);
        if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: en: shot: fruit: the copy %llx's own arrow prepare refused (its owner's comes by the shot replay)", (unsigned long long)actor);
        c->x[0] = 0;
        return 1;
    }
    if (atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return 0;
    deep = 1, tl_in_eu = 1, tl_cap = NULL, c->pc = MOD_MAIN_BASE + FN_EU_PREP;
    rt_dispatch(c);
    deep = 0, tl_in_eu = 0;
    uint64_t ret = c->x[0];
    char nm[48];
    int b33 = -1;
    const char *f = eu_ready(actor, nm, sizeof nm, &b33);
    uint32_t key = 0;
    int32_t idx = -1;
    coop_rd(eu + 0x3ef8, &key, 4), coop_rd(eu + 0x3efc, &idx, 4);
    int fr = (ret & 1) && strcmp(f, "-");
    if (tl_cap) tl_cap->fruit = (uint8_t)fr;
    if (ret & 1) fruit_note(m, key, idx, f);
    if (fr) fruit_mark(actor, key, idx);
    if ((ret & 1) && atomic_fetch_add(&said, 1) < 60)
        rt_log("coop: en: shot: fruit: %llx (run here) prepares %08x/%d with %s (bit 33 %d)%s", (unsigned long long)actor, key, (int)idx, f, b33, tl_cap ? "" : "; no prepare captured inside it");
    tl_cap = NULL;
    c->x[0] = ret;
    return 1;
}
// (the copy's replay of a prepare whose owner woke a fruit) 1 made by the EU prepare (*ret its answer), 2 wait a frame,
// 0 not made (the bare prepare follows)
static _Atomic uint32_t n_eu_stale;
static int eu_prep_copy(Cpu *c, uint64_t actor, EnCell *m, uint64_t s, Shot *h, uint64_t *ret) {
    uint64_t eu = coop_eq_field(actor);
    uint32_t key = 0;
    static _Atomic int said;
    if (!eu || !coop_rd_ptr(eu + 0x1620) || !coop_rd(eu + 0x3ef8, &key, 4) || key != h->key) return 0;
    if (coop_guest_call(c, MOD_MAIN_BASE + 0x1bfb2bc, s, (uint64_t)h->key, 0, 0) & 1) {   // (a record of the key still prepared or held)
        // After 5 frames: another record of the key still prepared here (state byte +0xdf 1) is one its owner has put
        // away. An archer nocks one arrow at a time, and the owner's next prepare comes after it slept or shot the
        // last; so the copy's is put to sleep as the owner's was (main+0x1bfa698(S, key, index)), and the prepare is
        // tried again. Before, the copy waited 30 frames and fell back to the bare prepare, and the arrow's fused fruit
        // was its owner's only: 65 such prepares in a Stal camp (net-builder's tour, build/moves-net1, Bokoblin_Bone),
        // 52 at survey-builder's Lizalfos place (build/moves-b2, ElectricalFruit). A record in flight (state 2) is let be.
        // A record is prepared as the game's own test reads it (main+0x1bfb340, which the call above runs on the key's
        // records): its +0xde is 1, or its +0xe0 is set and its +0xdf is 1. Only +0xdf was read here, so a record
        // prepared by +0xde was never put to sleep: in internet-play's inet-150g camp the copy of A's archer waited on
        // one for 14 of its 16 shots, its states by +0xdf all 0 or 2, and shot each as a bare arrow, no fruit.
        if (h->eu_tries == 5) {
            uint64_t tab = coop_rd_ptr(s + 0x20);
            int32_t n = 0, put = 0;
            char st[64] = "";
            if (tab && coop_rd(s + 0x2c, &n, 4) && n > 0 && n <= 64)
                for (int i = 0; i < n; i++) {
                    uint32_t k = 0;
                    int32_t cnt = 0;
                    uint64_t arr = coop_rd_ptr(tab + (uint64_t)i * 0x38 + 0x10);
                    if (!arr || !coop_rd(tab + (uint64_t)i * 0x38, &k, 4) || k != h->key || !coop_rd(tab + (uint64_t)i * 0x38 + 8, &cnt, 4) || cnt <= 0 || cnt > 64) continue;
                    for (int j = 0; j < cnt; j++) {
                        uint8_t rb[3] = {0};   // (+0xde, +0xdf, +0xe0)
                        coop_rd(arr + (uint64_t)j * 0xf8 + 0xde, rb, 3);
                        int prep = rb[0] == 1 || (rb[2] && rb[1] == 1);
                        if (j < 16) { size_t l = strlen(st); snprintf(st + l, sizeof st - l, "%u%u ", rb[0] > 9 ? 9 : rb[0], rb[1] > 9 ? 9 : rb[1]); }
                        if (prep && j != h->idx) coop_guest_call(c, MOD_MAIN_BASE + 0x1bfa698, s, (uint64_t)h->key, (uint64_t)(uint32_t)j, 0), put++;
                    }
                }
            atomic_fetch_add(&n_eu_stale, (uint32_t)put);
            static _Atomic int said3;
            if (atomic_fetch_add(&said3, 1) < 20)
                rt_log("coop: en: shot: fruit: the copy %llx's arrow %08x/%d waits on a prepared record: its records' states (+0xde +0xdf) %s; %d other prepared put to sleep as its owner's were", (unsigned long long)actor, h->key, (int)h->idx, st, put);
        }
        if (h->eu_tries++ < 30) return 2;
        if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: en: shot: fruit: the copy %llx's arrow %08x/%d: a record still prepared after 30 frames: the bare prepare, no fruit", (unsigned long long)actor, h->key, (int)h->idx);
        return 0;
    }
    if (!(coop_guest_call(c, MOD_MAIN_BASE + 0x1b7be9c, eu, 0, 0, 0) & 1) || !(coop_guest_call(c, MOD_MAIN_BASE + 0x3e322c, eu, 3, 0, 0) & 1)) {
        if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: en: shot: fruit: the copy %llx's arrow %08x/%d: its equipment user not ready (the gate or the drawn bow): the bare prepare, its owner's fruit not woken", (unsigned long long)actor, h->key, (int)h->idx);
        return 0;
    }
    uint64_t w = 0;
    if (coop_rd(eu + 0x4600, &w, 8) && (w >> 33 & 1)) w &= ~(1ull << 33), memcpy((void *)(uintptr_t)(eu + 0x4600), &w, 8);
    tl_eu_ours = 1, tl_force_s = s, tl_force_idx = h->idx;
    *ret = coop_guest_call(c, MOD_MAIN_BASE + FN_EU_PREP, eu, 0, 0, 0);
    tl_eu_ours = 0, tl_force_s = 0;
    int32_t got = -1;
    coop_rd(eu + 0x3efc, &got, 4);
    char nm[48];
    int b33 = -1;
    const char *f = eu_ready(actor, nm, sizeof nm, &b33);
    if (*ret & 1) fruit_note(m, h->key, got, f);
    if ((*ret & 1) && strcmp(f, "-")) fruit_mark(actor, h->key, got);
    if (atomic_fetch_add(&said, 1) < 60)
        rt_log("coop: en: shot: fruit: the copy %llx prepares %08x/%d by its equipment user (its owner's %d): %s, with %s", (unsigned long long)actor, h->key, (int)got, (int)h->idx, (*ret & 1) ? "made" : "refused", f);
    if ((*ret & 1) && got != h->idx) {   // (made, but another record: not prepared again by the bare prepare, which would leave two)
        static _Atomic int said2;
        if (atomic_fetch_add(&said2, 1) < 200) rt_log("coop: en: shot: fruit: the copy %llx's EU prepare made record %d, not its owner's %d: no bare prepare after it", (unsigned long long)actor, (int)got, (int)h->idx);
    }
    if (*ret & 1) atomic_fetch_add(&n_eu_made, 1);
    return (*ret & 1) ? 1 : 0;
}
// ---- A shot's number: a copy's sleeps and shots in its owner's order ---------------------------------------------------
// The owner numbers each enemy's stated shots (own_seq, by its cell here) and each sleep carries the number of the last
// shot before it. A Lynel's fire breath, each frame while it charges, puts its Shooter to sleep (main+0x1bfa87c) and
// then prepares the next LynelFlame of three records (03c4c622/0 to /2), so one flame stays prepared [read: the owner's
// own calls in order, net-builder's build/moves-net9 game A]. The copy made the frame's prepare first and the sleep
// after it (en_shot_precalc before en_shs_precalc, and a sleep waited for every shot of its frame time), and so put to
// sleep the flame its owner keeps: its flames woke and slept in turns its owner's did not (LynelFlame woken 5 and 6
// times in one game only, build/moves-net7 and moves-net8, 7 in moves-net9). Now a sleep numbered s is made once shot
// s and every one before it are made or dropped (and its owner's time has come, as a shot's), and before shot s + 1,
// which makes the sleeps before it first (shs_make), and the copy makes its shots by their numbers (en_shot_precalc).
// A sleep from an owner this game has had no shot from yet goes by its time and the shots it holds, as before (counted).
// (The first form of this, 7b1d4ec0, took the cause for a sleep that came before its prepare's message; its wait held
// no sleep in moves-net9.) The shots line counts, in each frame of a shooting enemy, how many of its records are
// prepared, in its owner's game and on its copy (prep_hist): the two should match. The copy keeps per enemy and sender the highest number taken (cseq, by the entry in
// en_tab and the player: an old owner's late shot moves no number of the new one's; a player that claims the enemy
// again begins anew, as it may count from another cell: en_shot_claimed; written by en_shot_msg on the net tick under en_lock, read by shs_make on the copy's own update thread, so
// under cseq_lk, a lock that guards nothing else). A sleep numbered s is due once shot s has been taken and no shot of
// that enemy numbered s or below is still waiting here (shots[], state 2 or 3): made, or dropped. (The first form kept
// the highest number made, which a later shot made before an earlier one's retry moved past it: the lead's review.)
static uint16_t own_seq[EN_MAP_N];
static struct { Enid id; uint64_t owner; uint16_t taken; } cseq[EN_N][COOP_MAX_PLAYERS + 1];   // (owner: the sender's incarnation, CoopCtrMsg.from)
static PlatMutex cseq_lk = PLAT_MUTEX_INIT;
static _Atomic uint32_t n_shs_seq_waited, n_shs_seq_none, n_shs_passed;
static void cseq_taken(Enid id, uint64_t owner, uint16_t seq) {   // (the net tick, under en_lock)
    En *f = en_find(id);
    int p = en_peer_id(owner);
    if (!f || !p) return;
    int i = (int)(f - en_tab);
    plat_mutex_lock(&cseq_lk);
    if (cseq[i][p].owner != owner || !enid_eq(cseq[i][p].id, id)) cseq[i][p].id = id, cseq[i][p].owner = owner, cseq[i][p].taken = seq;
    else if ((int16_t)(seq - cseq[i][p].taken) > 0) cseq[i][p].taken = seq;
    plat_mutex_unlock(&cseq_lk);
}
// 1: that enemy's highest number taken from this owner, in *taken (ei: its entry, the cell's en)
static int cseq_get(int ei, Enid id, uint64_t owner, uint16_t *taken) {
    int p = en_peer_id(owner);
    if (ei < 0 || ei >= EN_N || !p) return 0;
    plat_mutex_lock(&cseq_lk);
    int ok = enid_eq(cseq[ei][p].id, id) && cseq[ei][p].owner == owner;
    if (ok) *taken = cseq[ei][p].taken;
    plat_mutex_unlock(&cseq_lk);
    return ok;
}
// 1: a shot of this enemy numbered at most seq by that sender is still waiting here (taken, not yet made or dropped)
static int seq_due(Enid id, int from, uint16_t seq) {
    for (int i = 0; i < SHOT_N; i++) {
        int st = atomic_load_explicit(&shots[i].state, memory_order_acquire);
        if ((st == 2 || st == 3) && !shots[i].actor && !shots[i].restate && shots[i].from == from && enid_eq(shots[i].id, id) && (int16_t)(shots[i].seq - seq) <= 0) return 1;
    }
    return 0;
}
static _Atomic uint32_t n_shs_before, n_prep_hist[2][3];   // (prep_hist: [owner, copy][0, 1, 2 or more prepared])
static uint32_t copy_prep_frame[EN_MAP_N];
static int shs_make(Cpu *c, uint64_t actor, EnCell *m, const Shot *before);
static void shs_own_over(int cell);   // ("A copy's own sleep", below)                 // (the copy's last replayed prepare, by its cell)
static struct { int cell; uint32_t frame; } own_shooting[16];   // (enemies run here that prepared in the last second)
static void prep_hist(uint64_t actor, int copy) {   // its own Shooter's prepared records now (state +0xdf 1)
    uint64_t s = actor ? coop_rd_ptr(coop_actor_comps(actor) + 0x448) : 0, tab = s ? coop_rd_ptr(s + 0x20) : 0;
    int32_t n = 0, got = 0;
    if (!tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 64) return;
    for (int k = 0; k < n; k++) {
        int32_t cnt = 0;
        uint64_t arr = coop_rd_ptr(tab + (uint64_t)k * 0x38 + 0x10);
        if (!arr || !coop_rd(tab + (uint64_t)k * 0x38 + 8, &cnt, 4) || cnt <= 0 || cnt > 64) continue;
        for (int32_t j = 0; j < cnt; j++) { uint8_t st = 0; if (coop_rd(arr + (uint64_t)j * 0xf8 + 0xdf, &st, 1) && st == 1) got++; }
    }
    atomic_fetch_add(&n_prep_hist[copy][got > 2 ? 2 : got], 1);
}

// ---- A copy's own shot ------------------------------------------------------------------------------------------------
// A copy's prepares and shoots on its own Shooter, or on the Shooter of what it holds or has fused, are its owner's,
// replayed by en_shot_precalc. Its own game code makes none: its AI is switched off, and a call that still comes (a
// held item's own node, an animation's event) is refused here, as the copy's own arrow prepare already is (en_eu_prep_hook).
// An Electric Wizzrobe's thunder is shot by the Shooter of the ore fused to its rod (Item_Ore_D): in the copy's game
// each thunder shot put two of the pool's thunders to flight and to sleep, the replayed record's and the next one,
// where its owner's game had one, and the next shot woke that second one again (ThunderRodLv1Thunder woken 6 and 2
// times in one game only in survey-builder's move tour, build/moves-b4; 4 and 6 in net-builder's build/moves-net3, both
// with the ExpandThunderRodBallElectricWaterField doubled in the copy's game). Each refused call is counted, and the
// first callers are logged by their return address. A projectile's
// own Shooter (a beam's icicles) is refused here ("A projectile's own shots").
static __thread int tl_replay;
static _Atomic uint32_t n_copy_own, n_copy_own_let, n_copy_shs, n_copy_shs_let, n_copy_shs_late, n_copy_shs_over;   // (n_copy_shs: a copy's own sleeps, en_shs_hook)
int en_shot_copy_hook(Cpu *c, uint64_t off, EnCell *m) {
    if (tl_replay || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY) return 0;
    uint64_t s = c->x[0], shooter = coop_rd_ptr(s + 0x18), actor = atomic_load(&m->actor);
    int mine = shooter == actor;
    for (int k = 0; !mine && k < EN_EQ_N; k++) mine = held_of(actor, k, 0) == shooter || held_of(actor, k, 1) == shooter;
    if (!mine) {   // (its projectile's own: its owner's come by the replay, "A projectile's own shots")
        uint8_t pv = 0; uint32_t pk = 0; int32_t pi = 0;
        if (sub_parent(actor, shooter, &pv, &pk, &pi)) {
            uint32_t k = atomic_fetch_add(&n_sub_refused, 1);
            rain_refused(c, shooter, en_cell(m), off == FN_PREPARE);   // ("A copy's beam rains nothing of its own")
            char an[48], sn[48];
            if (k < 8) rt_log("coop: en: shot: the copy %s %llx's projectile %s (record %08x/%d, shooter %u) %s on its own Shooter: refused (its owner's comes by the shot replay)",
                              coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, coop_actor_name(shooter, sn, sizeof sn), pk, (int)pi, pv, off == FN_SHOOT ? "shoots" : "prepares");
            c->x[0] = 0;
            return 1;
        }
    }
    if (!mine) { atomic_fetch_add(&n_copy_own_let, 1); return 0; }
    atomic_fetch_add(&n_copy_own, 1);
    {   // (the first callers, each return address once)
        static _Atomic uint64_t seen[12];
        static _Atomic int said;
        uint64_t lr = c->x[30] - MOD_MAIN_BASE, tag = lr << 1 | (off == FN_SHOOT);
        int was = 0, at;
        for (int k = 0; k < 12; k++) was |= atomic_load_explicit(&seen[k], memory_order_relaxed) == tag;
        if (!was && (at = atomic_fetch_add(&said, 1)) < 12) {
            atomic_store(&seen[at], tag);
            uint32_t key = 0;
            int32_t idx = -1;
            rec_where(s, c->x[1], &key, &idx);
            char an[48], sn[48];
            rt_log("coop: en: shot: the copy %s %llx's own %s on %s's Shooter, record %08x/%d, from main+%#llx: %s",
                   coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, off == FN_SHOOT ? "shoot" : "prepare", coop_actor_name(shooter, sn, sizeof sn),
                   key, (int)idx, (unsigned long long)lr, "refused (its owner's comes by the shot replay)");
        }
    }
    c->x[0] = 0;   // (a prepare answers "not made"; a shoot answers nothing)
    return 1;
}

// ---- The owner: a prepare or a shoot of an enemy this game runs is made, then captured ---------------------------------
// From en_copy_hook, at the function's entry. 1: the function was run here.
int en_shot_hook(Cpu *c, uint64_t off, EnCell *m) {
    static __thread int deep;
    // (tl_replay: this file's own call on an enemy run here, en_shot_owned_precalc's, its old owner's prepare: not stated again)
    if (deep || tl_replay || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return 0;
    uint64_t s = c->x[0], r = c->x[1], q = off == FN_SHOOT ? c->x[2] : c->x[3], shooter = coop_rd_ptr(s + 0x18), actor = atomic_load(&m->actor);
    uint8_t via = 0;   // (the Shooter of the enemy itself, or of something it holds: a fire rod's flame is its ruby's shot)
    for (int k = 0; shooter != actor && !via && k < EN_EQ_N; k++) via = held_of(actor, k, 0) == shooter ? (uint8_t)(1 + k) : held_of(actor, k, 1) == shooter ? (uint8_t)(0x80 | (1 + k)) : 0;
    uint8_t sub = 0;
    uint32_t pkey = 0;
    int32_t pidx = 0;
    // A shot of a projectile's own Shooter: the projectile is in the held set under this enemy (held_shooter), so its
    // calls are routed here. Stated with its parent record ("A projectile's own shots").
    if (shooter != actor && !via) {
        if (sub_parent(actor, shooter, &via, &pkey, &pidx)) sub = 1, rain_owned(shooter, -1);
        else {   // (no record of the enemy's names it: not stated, as below; each projectile's name logged once, the first 8)
            atomic_fetch_add(&n_sub_unparented, 1);
            static _Atomic uint64_t useen[8];
            static _Atomic int usaid;
            int was = 0, at;
            for (int k = 0; k < 8; k++) was |= atomic_load_explicit(&useen[k], memory_order_relaxed) == shooter;
            if (!was && (at = atomic_fetch_add(&usaid, 1)) < 8) {
                atomic_store(&useen[at], shooter);
                char an[48], sn[48];
                rt_log("coop: en: shot: %s's held %s %s with its own Shooter but is no record's projectile of the enemy or what it holds: not stated", coop_actor_name(actor, an, sizeof an), coop_actor_name(shooter, sn, sizeof sn), off == FN_SHOOT ? "shoots" : "prepares");
            }
        }
    }
    if (shooter != actor && !via && !sub) {
        // Not stated: the copy's own projectile makes its own, once it
        // has its target (rec_target's notes). Counted, and each projectile's name logged once.
        atomic_fetch_add(&n_sub, 1);
        static _Atomic uint64_t seen[8];
        static _Atomic int said;
        int was = 0, at;
        for (int k = 0; k < 8; k++) was |= atomic_load_explicit(&seen[k], memory_order_relaxed) == shooter;
        if (!was && (at = atomic_fetch_add(&said, 1)) < 8) {
            atomic_store(&seen[at], shooter);
            char an[48], sn[48];
            rt_log("coop: en: shot: %s's projectile %s %s with its own Shooter: not stated (the copy's projectile makes its own)", coop_actor_name(actor, an, sizeof an), coop_actor_name(shooter, sn, sizeof sn), off == FN_SHOOT ? "shoots" : "prepares");
        }
        return 0;
    }
    if (!sub) atomic_store_explicit(off == FN_SHOOT ? &m->fire_frame : &m->prep_frame, coop_sess_frame_no(), memory_order_relaxed);   // (an aimed shot under way: coop_enemy.c handover; a projectile's own shots are none)
    uint8_t tgt = off == FN_SHOOT ? tgt_who(rec_target(r)) : 0;   // (a shoot's target is in the record before the call; a prepare's after it)
    uint8_t rst = 1;
    if (off == FN_SHOOT && r > 0x10000) coop_rd(r + 0xdf, &rst, 1);   // (the record's state before the shoot: 1 prepared)
    uint32_t index_arg = (uint32_t)c->x[2];
    float va[3] = {0}, vb[3] = {0};
    uint8_t flag = (uint8_t)c->x[4];
    if (off == FN_SHOOT) coop_rd(c->x[3], va, 12), coop_rd(c->x[5], vb, 12);
    Shot *h = q > 0x10000 ? shot_take() : NULL;
    if (q > 0x10000 && !h) atomic_fetch_add(&n_full_cap, 1);   // (no free slot: made here, not stated)
    if (h && !coop_rd(q, h->q, Q_SZ)) atomic_store(&h->state, 0), h = NULL;   // (the block as the caller built it: the call may change it)
    if (h) {   // (a prepare's track bone name, read a byte at a time: it may end at the edge of what can be read)
        uint64_t fp = 0;
        memset(h->bone, 0, BONE_SZ);
        if (off != FN_SHOOT) { memcpy(&fp, h->q + 8, 8); for (int k = 0; fp && k < BONE_SZ - 1 && coop_rd(fp + (uint64_t)k, &h->bone[k], 1) && h->bone[k]; k++) {} }
        h->bone[BONE_SZ - 1] = 0;
    }
    char att[48] = "-";
    int b33 = -1;
    if (off == FN_SHOOT && !via && !sub) {   // (the fruit its equipment user woke at this record's prepare: fruit_noted; the link is empty by the shoot)
        char nm[48];
        uint32_t k0 = 0; int32_t i0 = 0;
        eu_ready(actor, nm, sizeof nm, &b33);
        if (rec_where(s, r, &k0, &i0)) fruit_noted(m, k0, i0, att, sizeof att);
    }
    float start0[3] = {0};
    if (off == FN_SHOOT && !sub && r > 0x10000) shot_start(r, start0);   // ("Where a held throw starts")
    if (off == FN_SHOOT && !sub && r > 0x10000) held_vel_say(0, r, 0);   // ("A held throw leaves its hand still": the owner's, to compare)
    deep = 1, c->pc = MOD_MAIN_BASE + off;
    rt_dispatch(c);
    deep = 0;
    if (off != FN_SHOOT) tgt = tgt_who(rec_target(r));
    if (off != FN_SHOOT && (c->x[0] & 1) && h && h->bone[0]) bf_add(rec_proj(r), coop_rd_ptr(s + 0x18), 0, h->bone);   // ("A held shot's bone follow")
    {
        static _Atomic int said;
        float rv[12] = {0};
        uint8_t rb[8] = {0};
        coop_rd(r + 0x7c, rv, sizeof rv), coop_rd(r + 0xd8, rb, 8);
        if (atomic_fetch_add(&said, 1) < 16)
            rt_log("coop: en: shot: this game's %s (shooter %u) answered %llx; given %.2f %.2f %.2f flag %u target %.2f %.2f %.2f; record +0x7c: %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f; +0xd8: %02x %02x %02x %02x %02x %02x %02x %02x",
                   off == FN_SHOOT ? "shoot" : "prepare", via, (unsigned long long)c->x[0], va[0], va[1], va[2], flag, vb[0], vb[1], vb[2], rv[0], rv[1], rv[2], rv[3], rv[4], rv[5], rv[6], rv[7], rv[8], rv[9], rv[10], rv[11],
                   rb[0], rb[1], rb[2], rb[3], rb[4], rb[5], rb[6], rb[7]);
    }
    rec_say(0, off == FN_SHOOT ? "shoot" : "prepare", r);
    if (off == FN_SHOOT) { uint32_t k0 = 0; int32_t i0 = 0; if (rec_where(s, r, &k0, &i0)) { watch_add(r, k0, 0); if (!h) jw_add(atomic_load(&m->actor), r, k0, i0, 0, 0); } }   // (a stated one's samples are asked for below, with its number)
    if (off != FN_SHOOT && (c->x[0] & 1)) { uint64_t pref = coop_rd_ptr(r + 0x28); en_reserve_prepared(pref ? coop_rd_ptr(pref + 0x40) : 0); }   // (a child another game still runs, woken here for its next use)
    if (!h) return 1;
    if (!(off == FN_SHOOT || (c->x[0] & 1)) || !rec_where(s, r, &h->key, &h->idx)) { atomic_store(&h->state, 0); return 1; }   // (a prepare the game refused is not stated)
    h->kind = off == FN_SHOOT ? 2 : 1, h->flag = flag, h->index_arg = index_arg, h->actor = actor, h->via = via, h->q_addr = q, h->ns = (int64_t)coop_sess_frame_ns();
    h->ans = (uint8_t)(c->x[0] & 1);
    h->fruit = 0, h->tgt = tgt, h->bare = off == FN_SHOOT && rst != 1, h->dragon = 0, h->want = (uint8_t)slot_used(s, h->key);
    h->seq = ++own_seq[en_cell(m)];   // (its number: a copy makes its sleeps and shots in this order)
    if (h->kind == 2) jw_add(atomic_load(&m->actor), r, h->key, h->idx, 0, h->seq);   // (its samples carry its number: tools/coop/shot_replay.py ties them to this shot)
    h->sub = sub, h->pkey = pkey, h->pidx = pidx;
    if (sub) atomic_fetch_add(&n_sub_stated, 1);
    if (h->kind == 1 && !sub) {   // (prep_hist: counted in each frame for a second from now)
        int ci = en_cell(m), at = -1;
        for (int k = 0; k < 16 && at < 0; k++) if (own_shooting[k].cell == ci + 1) at = k;
        for (int k = 0; k < 16 && at < 0; k++) if (!own_shooting[k].cell || coop_sess_frame_no() - own_shooting[k].frame > 60) at = k;
        if (at >= 0) own_shooting[at].cell = ci + 1, own_shooting[at].frame = coop_sess_frame_no();
    }
    if (h->kind == 1 && tl_in_eu && !sub) tl_cap = h;   // (made inside the equipment user's arrow prepare: en_eu_prep_hook marks its fruit)
    if (h->kind == 2 && !via && !sub) arrow_say(m, h->key, h->idx, 0, att, b33);
    memcpy(h->va, va, 12), memcpy(h->vb, vb, 12), memcpy(h->start, start0, 12);
    h->cell = -1;
    atomic_fetch_add(&n_cap, 1);
    atomic_store(&h->state, 2);
    return 1;
}

// ---- The sky dragons' shots (docs/coop/dragons.md, piece 2) -----------------------------------------------------------
// A dragon is no entry of the enemy table and every game runs its AI (coop_dragon.c), whose only work is to shoot: its
// graph (AI/Enemy_Dragon_*.root.ainb, the module DragonShootBullet.module) prepares a fireball (ExecuteShooterPrepare-
// WithTarget, the target slot 0: this game's Link) and shoots it (OneShotShooterShoot), through the same two calls as an
// enemy's [read: the module's nodes]. So the game that runs a dragon makes them and states them as an enemy's shots,
// with the dragon's id (EN_DRAGON_A, EN_DRAGON_B); a game whose dragon follows another game's does not make its own
// (the call refused, as a copy's refused calls in coop_enemy_act.c answer 0: no record prepared) and makes the owner's
// on its own Shooter, [[dragon+0x228]+0x448], at the time it shows that owner at, in the dragon's own calc
// (en_shot_dragon_replay, from coop_dragon.c coop_dragon_precalc at its component update's entry). A dragon no other game runs keeps its own shots.
static __thread int tl_dragon_replay;   // (this game's replay of an owner's call: let through)
int en_shot_dragon_hook(Cpu *c, uint64_t off, uint64_t actor) {
    static __thread int deep;
    int i = deep || tl_dragon_replay ? -1 : coop_dragon_index(actor);
    if (i < 0 || (off != FN_PREPARE && off != FN_SHOOT)) return 0;
    uint64_t s = c->x[0];
    if (coop_rd_ptr(s + 0x18) != actor) return 0;   // (the dragon's own Shooter only)
    // A follower's prepare is refused, not answered as done [read: the node's prepare step main+0x2451bec asks the
    // Shooter's prepare main+0x1bf8df4 only while its own index (+0x20) is unset, and keeps it unset on a -1, with no
    // failure: the node waits and asks again each frame; main+0x1bf9348 asks this call of each ready record in turn, and
    // a refused one moves it to the next]. So the follower's AI waits in its prepare, holding no record, while the owner's
    // prepares and shoots are made on its Shooter (en_shot_dragon_replay); a "done" with no record prepared would give
    // the node an index it then shoots and lets go of, one the replay may hold. When this game takes the dragon over, the
    // node's next ask is let through. Its cost: one refused call per ready record a frame (counted).
    if (!coop_dragon_runs_here(i)) {
        if (!coop_dragon_copy_peer(i)) return 0;   // (no other game's dragon to follow: its own)
        atomic_fetch_add(&n_dr_refused, 1);
        c->x[0] = 0;
        return 1;
    }
    uint64_t r = c->x[1], q = off == FN_SHOOT ? c->x[2] : c->x[3];
    uint32_t index_arg = (uint32_t)c->x[2];
    float va[3] = {0}, vb[3] = {0};
    uint8_t flag = (uint8_t)c->x[4];
    if (off == FN_SHOOT) coop_rd(c->x[3], va, 12), coop_rd(c->x[5], vb, 12);
    Shot *h = q > 0x10000 ? shot_take() : NULL;
    if (h && !coop_rd(q, h->q, Q_SZ)) atomic_store(&h->state, 0), h = NULL;
    if (h) {
        uint64_t fp = 0;
        memset(h->bone, 0, BONE_SZ);
        if (off != FN_SHOOT) { memcpy(&fp, h->q + 8, 8); for (int k = 0; fp && k < BONE_SZ - 1 && coop_rd(fp + (uint64_t)k, &h->bone[k], 1) && h->bone[k]; k++) {} }
        h->bone[BONE_SZ - 1] = 0;
    }
    deep = 1, c->pc = MOD_MAIN_BASE + off;
    rt_dispatch(c);
    deep = 0;
    if (!h) return 1;
    if (!(off == FN_SHOOT || (c->x[0] & 1)) || !rec_where(s, r, &h->key, &h->idx)) { atomic_store(&h->state, 0); return 1; }
    h->kind = off == FN_SHOOT ? 2 : 1, h->flag = flag, h->index_arg = index_arg, h->actor = actor, h->via = 0, h->fruit = 0, h->dragon = (uint8_t)(1 + i);
    h->ans = 1;   // (a dragon's is judged by coop_dragon.c's own lines, not the shot replay)
    h->q_addr = q, h->ns = (int64_t)coop_sess_frame_ns(), h->cell = -1;
    memcpy(h->va, va, 12), memcpy(h->vb, vb, 12), memset(h->start, 0, 12);
    atomic_fetch_add(&n_dr_cap, 1);
    atomic_store(&h->state, 2);
    return 1;
}
// In the dragon's calc (coop_dragon.c coop_dragon_precalc): the owner's due shots made on this game's dragon i, a prepare before a
// shoot of its record; a prepare whose fireball is not ready is asked for (main+0x1bfd6a8, as an enemy copy's) and
// tried again for up to 150 frames.
void en_shot_dragon_replay(Cpu *c, int di, uint64_t actor) {
    uint64_t s = actor ? coop_rd_ptr(coop_actor_comps(actor) + 0x448) : 0;
    for (int pass = 1; pass <= 2; pass++)
        for (int i = 0; i < SHOT_N; i++) {
            Shot *h = &shots[i];
            if (atomic_load_explicit(&h->state, memory_order_relaxed) != 3 || h->cell != -2 - di || h->kind != pass) continue;
            if (pass == 2) {
                int waits = 0;
                for (int k = 0; k < SHOT_N; k++) waits |= k != i && atomic_load_explicit(&shots[k].state, memory_order_relaxed) == 3 && shots[k].cell == h->cell && shots[k].kind == 1 && shots[k].key == h->key && shots[k].idx == h->idx;
                if (waits) continue;
            }
            uint64_t r = s && coop_rd_ptr(s + 0x18) == actor ? rec_at(s, h->key, h->idx) : 0;
            if (!r) { atomic_fetch_add(&n_dr_miss, 1), atomic_store(&h->state, 0); continue; }
            static __thread _Alignas(16) uint8_t q[Q_SZ];
            static __thread _Alignas(16) float va[4], vb[4];
            int co = 0;
            if (block_here(h, q, r, &co)) { atomic_fetch_add(&n_dr_miss, 1), atomic_store(&h->state, 0); continue; }
            uint64_t here = (uint64_t)(uintptr_t)q, ret = 0;
            memcpy(va, h->va, 12), memcpy(vb, h->vb, 12);
            // (all registers put back after: the update runs next with its own arguments, its float ones in v0-v7, as
            // coop_enemy_fx.c copy_as_poll keeps v0 and v1; the lead's review)
            uint64_t x[31], sp = c->sp, pc = c->pc, nzcv = c->nzcv;
            static __thread __uint128_t v[32];
            memcpy(x, c->x, sizeof x), memcpy(v, c->v, sizeof v);
            tl_dragon_replay = 1;
            if (h->kind == 1) ret = rt_call(c, MOD_MAIN_BASE + FN_PREPARE, 4, s, r, (uint64_t)h->index_arg, here);
            else ret = rt_call(c, MOD_MAIN_BASE + FN_SHOOT, 6, s, r, here, (uint64_t)(uintptr_t)va, (uint64_t)h->flag, (uint64_t)(uintptr_t)vb);
            if (h->kind == 1 && !(ret & 1) && h->tries < 150) {
                if (!h->tries++) rt_call(c, MOD_MAIN_BASE + 0x1bfd6a8, 4, s, (uint64_t)h->key, (uint64_t)0xff, (uint64_t)1);
                tl_dragon_replay = 0;
                memcpy(c->x, x, sizeof x), memcpy(c->v, v, sizeof v), c->sp = sp, c->pc = pc, c->nzcv = nzcv;
                continue;
            }
            tl_dragon_replay = 0;
            memcpy(c->x, x, sizeof x), memcpy(c->v, v, sizeof v), c->sp = sp, c->pc = pc, c->nzcv = nzcv;
            if (atomic_fetch_add(&n_dr_done, 1) < 12)
                rt_log("coop: dragon: shot: %llx %s its fireball %08x/%d as its owner's did (the call answered %llx)", (unsigned long long)actor, h->kind == 2 ? "shoots" : "prepares", h->key, h->idx, (unsigned long long)ret);
            atomic_store(&h->state, 0);
        }
}
// The dragons' shot counts since the last call (coop_dragon.c's line): captured here, this game's own refused, the
// owners' made here, dropped.
void en_shot_dragon_counts(uint32_t out[4]) {
    out[0] = atomic_exchange(&n_dr_cap, 0), out[1] = atomic_exchange(&n_dr_refused, 0), out[2] = atomic_exchange(&n_dr_done, 0), out[3] = atomic_exchange(&n_dr_miss, 0);
}

static struct { _Atomic uint64_t proj; uint64_t rec; uint32_t frame, key; uint8_t copy; } watch[8];
static void watch_add(uint64_t r, uint32_t key, int copy) {
    static _Atomic int n;
    uint64_t ref = coop_rd_ptr(r + 0x28), proj = ref ? coop_rd_ptr(ref + 0x40) : 0;
    if (!proj || atomic_fetch_add(&n, 1) >= 24) return;
    for (int i = 0; i < 8; i++) { uint64_t z = 0; if (atomic_compare_exchange_strong(&watch[i].proj, &z, 1)) { watch[i].frame = coop_sess_frame_no(), watch[i].rec = r, watch[i].key = key, watch[i].copy = (uint8_t)copy; atomic_store(&watch[i].proj, proj); return; } }
}
static void watch_phase0(void) {
    uint32_t frame = coop_sess_frame_no();
    for (int i = 0; i < 8; i++) {
        uint64_t p = atomic_load(&watch[i].proj);
        uint32_t d = frame - watch[i].frame;
        if (p <= 1) continue;
        if (d <= 6 || d == 10 || d == 30 || d == 60) {
            float q[3] = {0};
            int32_t st = -1;
            uint8_t hm = 0;
            char nm[40] = "";
            uint64_t gmc = coop_rd_ptr(coop_actor_comps(p) + 0x280);
            coop_rd(p + COOP_ACTOR_POS, q, 12), coop_rd(p + COOP_ACTOR_STATE, &st, 4);
            if (gmc) coop_rd(gmc + 0x9b, &hm, 1);
            uint64_t sc = coop_rd_ptr(coop_actor_comps(p) + 0x440), lk[3] = {0};
            uint32_t scst = 0, sc340 = 0;
            uint8_t rdf = 0xff, rde = 0xff;
            float aim[3] = {0};
            if (sc) coop_rd(sc + 0x70, lk, sizeof lk), coop_rd(sc + 0x24, &scst, 4), coop_rd(sc + 0x340, &sc340, 4), coop_rd(sc + 0x100, aim, 12);
            coop_rd(watch[i].rec + 0xdf, &rdf, 1), coop_rd(watch[i].rec + 0xde, &rde, 1);
            // (its main body's linear velocity, as SetLinearVelocity main+0x567750 reads it: the body
            // [[[actor+0x228]+0x50]+0x20]+0x150 (main+0x98b050), its velocity at +0xf8, or at +0x44 of its pending
            // motion [+0x60] while that has bit 7 of +0xd4 [read: Ghidra]. A thrown rock's copy falls 1.5 m a frame
            // more than its owner's from the same SHOOT (moves-r1 Giant): a velocity off its owner's from frame 1 is
            // a launch that differs; its owner's velocity with the extra fall in the place is its place moved after)
            float bv[3] = {0};
            uint64_t body = coop_main_body(p);
            if (body) {
                uint64_t mo = coop_rd_ptr(body + 0x60);
                uint32_t mf = 0;
                if (mo && coop_rd(mo + 0xd4, &mf, 4) && (mf & 0x80)) coop_rd(mo + 0x44, bv, 12);
                else coop_rd(body + 0xf8, bv, 12);
            }
            rt_log("coop: en: shot: flight of %s %08x (%s) +%u frames: at %.2f %.2f %.2f, actor state %d, hidden mask %02x; its component state %u, flags %x, shooter link %llx %llx %llx; record state %u kind %u; aim %.2f %.2f %.2f; body velocity %.2f %.2f %.2f", coop_actor_name(p, nm, sizeof nm), watch[i].key, watch[i].copy ? "copy" : "run here", d, q[0], q[1], q[2], (int)st, hm,
                   scst, sc340, (unsigned long long)lk[0], (unsigned long long)lk[1], (unsigned long long)lk[2], rdf, rde, aim[0], aim[1], aim[2], bv[0], bv[1], bv[2]);
        }
        if (d > 60) atomic_store(&watch[i].proj, 0);
    }
}

// The rest of a shot's record that SHOOT (main+0x1bfbc44) writes and the lines above leave out, in the game that runs the
// enemy and on its copy: +0x58 to +0x7b (9 floats from the request's +0x1940, by main+0x1bfd0d4 when its +0x193b bit 2
// is set), +0xb8 to +0xc7 and +0xc8 (from +0x193c, bit 0) [read: Ghidra]. A thrown rock's copy (the move tour, moves-r1
// Giant and Zonau_Robot_S) flies its owner's x and z steps with a steady extra fall, 1.5 m a frame for the Hinox's and
// 0.28 for the Construct's, from the same velocity and +0x7c to +0xab in both games; whether the difference is in these
// fields or after the shoot is not read, and this line answers it.
static _Atomic int rec_said[2];
// ---- A held throw leaves its hand still -----------------------------------------------------------------------------
// A thrown rock's copy left its shooter's hand with its owner's x and z speed and 16.9 m/s less upward, every throw of
// build/beh-moblin-two-hand (the Bokoblins' 2aa831cf, after holds of 34 and 35 frames alike): the SHOOT was given the
// owner's velocity and the record read the same in both games ("the copy's shoot: given ...", rec_say), and the owner's
// rock left at that velocity less a frame's fall. So the copy's held body had a speed of its own at the shoot, which the
// launch kept, while its owner's held one stood still [guess: the owner's hold keeps its body at rest through its graph,
// which a copy does not run; not read]. The copy's projectile still held at its record's bone (R+0x50 set) has its
// main body's velocity cleared just before the replayed SHOOT, and both games log that body's velocity there (the first
// 16 each), which says whether it was the hold.
static int body_vel(uint64_t body, float v[3]) {   // (its velocity as SetLinearVelocity reads it: the flight lines' note)
    uint64_t mo = coop_rd_ptr(body + 0x60);
    uint32_t mf = 0;
    if (mo && coop_rd(mo + 0xd4, &mf, 4) && (mf & 0x80)) return coop_rd(mo + 0x44, v, 12);
    return coop_rd(body + 0xf8, v, 12);
}
static _Atomic uint32_t n_held_still, n_held_moving;
static void held_vel_say(int copy, uint64_t r, int cleared) {
    static _Atomic int said[2];
    uint64_t p = rec_proj(r), b = coop_main_body(p), bone = r ? coop_rd_ptr(r + 0x50) : 0;
    float v[3] = {0};
    if (!b || !body_vel(b, v)) return;
    float s = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (copy) atomic_fetch_add(s > 0.5f ? &n_held_moving : &n_held_still, 1);
    if (atomic_fetch_add(&said[copy], 1) < 16)
        rt_log("coop: en: shot: %s shoot: its projectile's body before it moves at %.2f %.2f %.2f (%.2f m/s), held at a bone %d%s (copies' held bodies at a shoot: %u moving, %u still)",
               copy ? "the copy's" : "this game's", v[0], v[1], v[2], s, bone != 0, cleared ? "; cleared" : "", atomic_load(&n_held_moving), atomic_load(&n_held_still));
}
static void held_clear(Cpu *c, uint64_t r) {   // (the copy's, before its replayed SHOOT)
    uint64_t p = rec_proj(r), b = coop_main_body(p);
    int held = r && coop_rd_ptr(r + 0x50) && p && coop_actor_live(p) && b;
    held_vel_say(1, r, held);
    if (!held) return;
    static _Alignas(16) const float zero[4] = {0};
    coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, b, (uint64_t)(uintptr_t)zero, 0, 0);
}
// ---- Where a held throw starts (history/PLAN.md E27) ---------------------------------------------------------------------------
// A held rock's body moves with the hand by its velocity, so as it is shot it stands a physics step behind its actor, and
// its launch takes the actor's place as the start (main+0x1d2df0c, component +0x100) but leaves the body where it is: over
// 578 shots of the kept records an owner's held one was 0.54 to 0.87 m from its launch place a frame on, a copy's 0.00 to
// 0.02, its body being set to the hand. Half a metre at 29 m/s, and the two hit different things: the rocks of
// build/bomb1130 end up to 5.0 m apart. So the owner states where its body stood, and the copy's is put there after its
// shoot, its turn as it is (SetTransform main+0x25a450, queued with the velocity the shoot asked; the flush applies both).
#define START_MAX_M 3.0f
static _Atomic uint32_t n_start_given, n_start_far;
static void shot_start(uint64_t r, float out[3]) {   // (the owner, at its shoot's entry) 0 0 0: not a held one
    uint64_t p = r && coop_rd_ptr(r + 0x50) ? rec_proj(r) : 0, b = coop_main_body(p);
    float m[12];
    memset(out, 0, 12);
    if (!b || !coop_rd(b + 0x98, m, sizeof m) || !isfinite(m[3]) || !isfinite(m[7]) || !isfinite(m[11])) return;
    out[0] = m[3], out[1] = m[7], out[2] = m[11];
}
static void start_give(Cpu *c, uint64_t r, const float at[3]) {   // (the copy, after its replayed shoot)
    uint64_t p = rec_proj(r), b = coop_main_body(p);
    _Alignas(16) float m[12];
    if (!(at[0] || at[1] || at[2]) || !isfinite(at[0]) || !isfinite(at[1]) || !isfinite(at[2]) || !b || !coop_rd(b + 0x98, m, sizeof m)) return;
    float dx = at[0] - m[3], dy = at[1] - m[7], dz = at[2] - m[11], d = sqrtf(dx * dx + dy * dy + dz * dz);
    if (!(d <= START_MAX_M)) { atomic_fetch_add(&n_start_far, 1); return; }
    m[3] = at[0], m[7] = at[1], m[11] = at[2];
    static __thread _Alignas(16) float v0[4], v1[4];   // (the shoot's velocity, asked again should the transform take it away)
    int have = body_vel(b, v0);
    coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_TRANSFORM, b, (uint64_t)(uintptr_t)m, 0, 0);
    if (have && body_vel(b, v1) && (fabsf(v0[0] - v1[0]) > 0.01f || fabsf(v0[1] - v1[1]) > 0.01f || fabsf(v0[2] - v1[2]) > 0.01f)) coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, b, (uint64_t)(uintptr_t)v0, 0, 0);
    uint32_t n = atomic_fetch_add(&n_start_given, 1) + 1;
    if (n <= 40 || !(n % 200)) rt_log("coop: en: shot: a copy's held projectile %llx started where its owner's body stood, %.2f m from where its own was (%u given, %u more than %.0f m off and not)", (unsigned long long)p, d, n, atomic_load(&n_start_far), START_MAX_M);
}
static void rec_say(int copy, const char *what, uint64_t r) {
    float a[9] = {0}, b[5] = {0};
    if (!r || atomic_fetch_add(&rec_said[copy], 1) >= 16 || !coop_rd(r + 0x58, a, sizeof a) || !coop_rd(r + 0xb8, b, sizeof b)) return;
    rt_log("coop: en: shot: %s %s, the rest of its record: +0x58 %.3f %.3f %.3f | %.3f %.3f %.3f | %.3f %.3f %.3f; +0xb8 %.3f %.3f %.3f %.3f; +0xc8 %.3f",
           copy ? "the copy's" : "this game's", what, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], b[0], b[1], b[2], b[3], b[4]);
}

// ---- Phase 0: captures go out; what was taken becomes due at T -----------------------------------------------------------
static int64_t peer_T[COOP_MAX_PLAYERS + 1];
void en_shot_T(int id, int64_t t) { if (coop_net_valid_id(id)) peer_T[id] = t; }   // from en_copy_phase0, once a frame
int64_t en_shot_T_of(int id) { return coop_net_valid_id(id) ? peer_T[id] : 0; }   // (0: not known)

// The checker's shot samples: every shot of an enemy, in the game that runs it and on its copy, its projectile's place
// and its aim point (the shootable component [comps+0x440], +0x100, as the flight lines read it) 1, 3, 10, 30, 60 and 90
// frames after its shoot (coop_check.c coop_check_shot; check.py shot-aim). Sixteen at once.
static struct { _Atomic uint64_t proj; uint64_t enemy; uint32_t frame, key; int32_t idx; uint8_t copy; uint16_t no; } jw[16];   // (no: its shot's number, 0 a shot not stated)
static void jw_add(uint64_t enemy, uint64_t r, uint32_t key, int32_t idx, int copy, unsigned no) {
    uint64_t ref = coop_rd_ptr(r + 0x28), proj = ref ? coop_rd_ptr(ref + 0x40) : 0;
    if (!proj || !enemy) return;
    for (int i = 0; i < 16; i++) {
        uint64_t z = 0;
        if (!atomic_compare_exchange_strong(&jw[i].proj, &z, 1)) continue;
        jw[i].enemy = enemy, jw[i].frame = coop_sess_frame_no(), jw[i].key = key, jw[i].idx = idx, jw[i].copy = (uint8_t)copy, jw[i].no = (uint16_t)no;
        atomic_store(&jw[i].proj, proj);
        return;
    }
}
static void jw_phase0(void) {
    uint32_t frame = coop_sess_frame_no();
    for (int i = 0; i < 16; i++) {
        uint64_t p = atomic_load(&jw[i].proj);
        if (p <= 1) continue;
        uint32_t d = frame - jw[i].frame;
        if (d == 1 || d == 3 || d == 10 || d == 30 || d == 60 || d == 90) {   // (3: a second place before a spit that hits at once is gone, shot_replay.py motion)
            float q[3] = {0, 0, 0}, aim[3] = {0, 0, 0};
            int32_t st = 0;
            uint64_t sc = coop_rd_ptr(coop_actor_comps(p) + 0x440);
            if (coop_rd(p + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 5 && coop_rd(p + COOP_ACTOR_POS, q, 12) && sc && coop_rd(sc + 0x100, aim, 12))
            {
                float vel[3] = {NAN, NAN, NAN};
                uint64_t b = coop_main_body(p);
                if (b && !body_vel(b, vel)) vel[0] = vel[1] = vel[2] = NAN;
                coop_check_shot(jw[i].enemy, jw[i].key, jw[i].idx, jw[i].copy, jw[i].no, (int)d, q, aim, vel);
            }
        }
        if (d >= 90) atomic_store(&jw[i].proj, 0);
    }
}

static void aim_owner_scan(void);   // ("A held shot's aim", below)
#define FN_CHARGE 0x1b7b808
static void charge_owner_scan(void);   // ("An arrow's charge", below, these five)
static void charge_rec(void);
static void charge_take(const MShs *q, const CoopCtrMsg *m);
static void charge_precalc(Cpu *c, uint64_t actor, EnCell *m);
static void charge_drop(Cpu *c, uint64_t actor, const char *why);
// ---- A held shot's bone follow, for the record (parts-hang, 2026-11-25; the King Gleeok's beams at the root) -------------
// A prepare with a track bone wakes its projectile at the shooter's root (main+0x1bf9af8: the place is the shooter's +0x2b4
// when the block names a bone) [read]. The projectile's own Shootable state change binds its follower B ([proj+0x228]+0x18)
// to the shooter's bone: main+0x1d30aa8, from the state's enter, links B+0x70 to the shooter, copies the bone name to
// B+0x88, sets B+0x38 to -1 and its offset at B+0x40, only while the component's shooter link holds and B+0x70 is not
// linked yet [read: a reader's Ghidra pass]. In the copy's game the Gleeok's small beams stayed at the root for every
// pulse while the owner's went to the head within 3 frames (moves-gleeok4). Whether the copy's bind is skipped, or made and
// then follows a stale pose, is not read: so each game records, 4 frames after each prepare with a bone, its projectile's
// parent (whom B is linked to), B+0x38, whether B+0x88 names a bone and its distance from its shooter's root, owner and
// copy alike (counted). The parent is [B+0x78]+0x40 while [B+0x78]+0x48 is B's id at B+0x80 (main+0x24c6c4 reads it so,
// and coop_enemy_pose.c wp_expect); the first version read [[B+0x70]+0x40], which named "another actor" for every arrow,
// owner's and copy's alike (build/survey-2026-12-18/Bokoblin_Boss).
#define BF_N 32
static struct { _Atomic uint64_t proj; uint64_t shooter; uint32_t frame; uint8_t copy; char bone[24]; } bfq[BF_N];
static _Atomic uint32_t n_bf[2][3];   // [owner, copy][linked to its shooter, to another, not linked]
static void bf_add(uint64_t proj, uint64_t shooter, int copy, const char *bone) {
    if (!proj || !shooter) return;
    for (int i = 0; i < BF_N; i++) {
        uint64_t z = 0;
        if (!atomic_compare_exchange_strong(&bfq[i].proj, &z, 1)) continue;
        bfq[i].shooter = shooter, bfq[i].frame = coop_sess_frame_no(), bfq[i].copy = (uint8_t)copy;
        snprintf(bfq[i].bone, sizeof bfq[i].bone, "%s", bone);
        atomic_store(&bfq[i].proj, proj);
        return;
    }
}
static void bf_phase0(void) {
    uint32_t fr = coop_sess_frame_no();
    for (int i = 0; i < BF_N; i++) {
        uint64_t p = atomic_load(&bfq[i].proj);
        if (p < 2 || fr - bfq[i].frame < 4) continue;
        uint64_t b = coop_rd_ptr(coop_actor_comps(p) + 0x18), to = b ? coop_link_actor(b + 0x70) : 0, nm = b ? coop_rd_ptr(b + 0x88) : 0;
        int32_t bi = 0, st = 0;
        float pp[3] = {0}, sp[3] = {0};
        char c0 = 0;
        if (b) coop_rd(b + 0x38, &bi, 4);
        if (nm) coop_rd(nm, &c0, 1);
        coop_rd(p + COOP_ACTOR_STATE, &st, 4), coop_rd(p + COOP_ACTOR_POS, pp, 12), coop_rd(bfq[i].shooter + COOP_ACTOR_POS, sp, 12);
        float d = coop_dist3(pp, sp);
        int w = !to ? 2 : to == bfq[i].shooter ? 0 : 1, cp = bfq[i].copy;
        uint32_t n = atomic_fetch_add(&n_bf[cp][w], 1);
        static _Atomic int said;
        char pn[40];
        if (atomic_fetch_add(&said, 1) < 40 || !((n + 1) % 200))
            rt_log("coop: en: shot: bone follow: %s %s %llx (bone %s), 4 frames after its prepare: its follower %llx %s, %s, bone index %d, state %d, %.2f m from its shooter's root (%s: %u to its shooter, %u to another, %u not linked)",
                   cp ? "the copy's" : "the owner's", coop_actor_name(p, pn, sizeof pn), (unsigned long long)p, bfq[i].bone[0] ? bfq[i].bone : "-", (unsigned long long)b,
                   w == 0 ? "linked to its shooter" : w == 1 ? "linked to another actor" : "not linked", c0 ? "naming a bone" : "naming no bone", (int)bi, (int)st, d, cp ? "copies" : "owners",
                   atomic_load(&n_bf[cp][0]), atomic_load(&n_bf[cp][1]), atomic_load(&n_bf[cp][2]));
        atomic_store(&bfq[i].proj, 0);
    }
}
// ---- A copy's held arrow found at its bone before its shoot (the enemy tour of 2026-12-18, Bokoblin_Boss) ----------------
// Game A's copy of a Bokoblin shot arrow 669e0164/10 from its feet, 24 degrees off its owner's: its bind had no bone index
// ("bone index -1, 0.00 m from its shooter's root") 4 frames after the prepare, and the shoot came about 47 frames later.
// 14 of its 16 copy arrows were found at the hand; the other one was prepared and shot in the same frame after A's menu
// pause, so its arrow never passed through its held state. Across the kept records a copy's held arrow had no index in 46
// of 1039 bone-follow lines; an owner's arrow none while still held (its 5 were after the shot, state 6).
// What fills the index [read]: each model phase main+0x257310 runs the bind's +0xe8, main+0x25cf88(B, out matrix, out
// scale, the projectile, its parent), once main+0x24c6c4 gives it the parent: B's link at B+0x70 (the parent's state 4 or
// 5, and a check of the frame's job order [guess: that it orders the parent first; not read]). 25cf88 takes the parent's
// model ([[parent+0x228]+8], its vtable +0xf0, or its +0x28) and, while B+0x38 (unit, s16) or B+0x3a (bone, s16) is -1
// and B+0x88 names a bone, looks the name up with main+0x7f4e90(B+0x10, model, &B+0x88), which registers B in the
// model's list (model+0x1a0 under the mutex at +0x1b8) and writes unit | bone << 16 to B+0x38 (a Bokoblin's Weapon_L:
// 0xe0000). Then the parent's final of that bone times B's offset at B+0x40, by B's mode at +0x1a0, is the projectile's
// place; with B+0x88 empty it is the parent's root, and with the bone unfound there is none. The flight state's enter
// (main+0x1d2df0c, a frame or two after the SHOOT: the copy's /8 was in its component state 0 one frame after, 2 the
// next) takes actor+0x2b4 as the launch start (Shootable+0x100) and only then drops the bind (main+0x954074) [read]. So an
// arrow bound with an empty name is held at its shooter's root to the end and launched from there, its body wherever it
// is put: /10's body was put 1.55 m off at its shoot ("started where its owner's body stood") and the shot still went off
// [inferred: that /10's bind was linked with no name is what fits 0.00 m; which gate failed is not read, and the
// bone-follow line above now says whether B names a bone and whom it follows].
// So at the copy's replayed SHOOT of its equipment user's arrow (the record's key is EU+0x3ef8: other shooters' binds,
// a Water Lizalfos's Chin, a Gibdo's Root, have no index in their owners' games too, and are left alone) whose B has no
// index and follows its shooter or no one: when B names no bone or another one, it is named, and given the record's
// offset, as main+0x1d30aa8 does (the rows R+0x58, +0x64, +0x70, three floats each, the column R+0x94, +0x98, +0x9c;
// 1d30aa8 keeps B's own offset when main+0x1d20f94's answer names something, which is not read here); then 25cf88 is
// called with the shooter as its parent (x0..x4, its answer in w0 bit 0; nothing through x8 [read: its disassembly]),
// which looks the bone up. Found, and within BIND_MAX_M of the shooter, the arrow's body is put at the hand (SetTransform,
// its turn kept): a linked bind's follow holds the arrow there itself from the next model phase, and an unlinked one's
// arrow takes its place from its body (main+0x257310 copies the body into actor+0x2b4, facts/engine.md). Not found: said,
// and the shot goes as before; the name and offset written stay, as the game's own bind would have written them.
#define FN_BIND_PLACE 0x25cf88
#define BIND_MAX_M 4.0f
static _Atomic uint32_t n_bind_had, n_bind_found, n_bind_named, n_bind_not;
static void bind_fix(Cpu *c, uint64_t r, uint32_t key, uint64_t shooter) {
    uint64_t eu = shooter ? coop_eq_field(shooter) : 0, name = r ? coop_rd_ptr(r + 0x50) : 0, p = r ? coop_link_actor_live(r + 0x20) : 0;
    uint64_t b = p ? coop_rd_ptr(coop_actor_comps(p) + 0x18) : 0;
    uint32_t ek = 0;
    char want[BONE_SZ] = {0}, have[BONE_SZ] = {0};
    int16_t ui = -1, bi = -1;
    if (!eu || !coop_rd(eu + 0x3ef8, &ek, 4) || ek != key || !name || !b) return;
    int k = 0;
    while (k < BONE_SZ - 1 && coop_rd(name + (uint64_t)k, &want[k], 1) && want[k]) k++;
    if (!k || k == BONE_SZ - 1 || want[k] || !coop_rd(b + 0x38, &ui, 2) || !coop_rd(b + 0x3a, &bi, 2)) return;   // (a name unread or too long: left)
    if (ui != -1 && bi != -1) { atomic_fetch_add(&n_bind_had, 1); return; }
    static _Atomic int said;
    char pn[40];
    uint64_t vt = coop_rd_ptr(b), buf = coop_rd_ptr(b + 0x88), par = coop_link_actor(b + 0x70);
    int32_t cap = 0;
    const char *why = NULL;
    if (par && par != shooter) why = "its bind follows another actor";
    else if (!vt || coop_rd_ptr(vt + 0xe8) != MOD_MAIN_BASE + FN_BIND_PLACE) why = "its bind is of another kind";
    else if (!buf || !coop_rd(b + 0x90, &cap, 4) || cap <= k || cap > 0x1000) why = "its bind has no room for the name";
    int named = 0;
    if (!why) {
        int j = 0, rd = 1;
        while (j < k + 1 && (rd = coop_rd(buf + (uint64_t)j, &have[j], 1)) && have[j]) j++;
        have[j < BONE_SZ ? j : BONE_SZ - 1] = 0;   // (its first k + 1 bytes: a longer name differs at k)
        if (!rd) why = "its bind's name unread";
        else if (strcmp(have, want)) {   // (the bind for this hold was never made: named, and given the record's offset, as 1d30aa8 does)
            float rt[9], col[3];
            if (!coop_rd(r + 0x58, rt, sizeof rt) || !coop_rd(r + 0x94, col, sizeof col)) why = "its record's offset unread";
            else {
                float off[12] = {rt[0], rt[1], rt[2], col[0], rt[3], rt[4], rt[5], col[1], rt[6], rt[7], rt[8], col[2]};
                if (!mem_guest_write(buf, want, (uint64_t)k + 1) || !mem_guest_write(b + 0x40, off, sizeof off)) why = "its bind not written";
                else named = 1, atomic_fetch_add(&n_bind_named, 1);
            }
        }
    }
    static __thread _Alignas(16) float m[12], sc[4];
    uint64_t ret = 0;
    if (!why) {
        memset(m, 0, sizeof m), memset(sc, 0, sizeof sc);
        ret = coop_guest_call5(c, MOD_MAIN_BASE + FN_BIND_PLACE, b, (uint64_t)(uintptr_t)m, (uint64_t)(uintptr_t)sc, p, shooter);
        if (!coop_rd(b + 0x38, &ui, 2) || !coop_rd(b + 0x3a, &bi, 2) || ui == -1 || bi == -1) why = "the bone not found in its shooter's model";
        else if (!(ret & 1)) why = "its place not given";
    }
    float sp[3] = {0}, at[3] = {m[3], m[7], m[11]};
    if (!why && (!isfinite(at[0]) || !isfinite(at[1]) || !isfinite(at[2]) || !coop_rd(shooter + COOP_ACTOR_POS, sp, 12) || !(coop_dist3(at, sp) <= BIND_MAX_M))) why = "its place far from its shooter";
    if (!why && coop_link_actor_live(r + 0x20) != p) why = "its record's arrow changed";
    if (why) {
        uint32_t n = atomic_fetch_add(&n_bind_not, 1) + 1;
        if (atomic_fetch_add(&said, 1) < 24 || !(n % 100))
            rt_log("coop: en: shot: bind: the copy's held %s %llx (bone %s) had no bone index at its shoot and was not found at its hand: %s%s (found %u, not %u, had one %u)", coop_actor_name(p, pn, sizeof pn),
                   (unsigned long long)p, want, why, named ? "; named here" : "", atomic_load(&n_bind_found), n, atomic_load(&n_bind_had));
        return;
    }
    uint64_t body = coop_main_body(p);
    static __thread _Alignas(16) float bm[12];
    if (body && coop_rd(body + 0x98, bm, sizeof bm)) { bm[3] = at[0], bm[7] = at[1], bm[11] = at[2]; coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_TRANSFORM, body, (uint64_t)(uintptr_t)bm, 0, 0); }
    uint32_t n = atomic_fetch_add(&n_bind_found, 1) + 1;
    if (atomic_fetch_add(&said, 1) < 24 || !(n % 100))
        rt_log("coop: en: shot: bind: the copy's held %s %llx (bone %s) had no bone index at its shoot: %sfound, unit %d bone %d, %s, put at its hand %.2f m from its shooter's root (found %u, not %u, had one %u)", coop_actor_name(p, pn, sizeof pn),
               (unsigned long long)p, want, named ? "named here and " : "", (int)ui, (int)bi, par ? "following its shooter" : "following no one", coop_dist3(at, sp), n, atomic_load(&n_bind_not), atomic_load(&n_bind_had));
}
// A shot as its message: its request block with its runs of zeros squeezed. Its bytes (offsetof z + ms.len), or -1 when
// the block does not fit. here: the block is this game's own as its caller built it, and is tidied in place first (cells
// past the count and name tails zeroed, texts moved into the cells past the count). One taken from another game was, and
// is packed as it is: tidied twice it would lose those texts (Codex's review of f0d4ccd4).
static int shot_pack(Shot *h, Enid id, MShot *mp, const char *name, int here) {
    MShot *const ms = mp;
    memset(ms, 0, offsetof(MShot, z));
    ms->id = id, ms->ns = h->ns, ms->key = h->key, ms->idx = h->idx, ms->index_arg = h->index_arg, ms->kind = h->kind, ms->fruit = h->fruit, ms->flag = h->flag, ms->via = h->via, ms->q_addr = h->q_addr, ms->tgt = h->tgt, ms->bare = h->bare, ms->seq = h->seq, ms->want = h->want, ms->sub = h->sub, ms->pkey = h->pkey, ms->pidx = h->pidx;
    memcpy(ms->va, h->va, 12), memcpy(ms->vb, h->vb, 12), memcpy(ms->start, h->start, 12), memcpy(ms->bone, h->bone, BONE_SZ);
    // The block's named parameters: a list header (capacity u32, pointer to the cells, count i32) at Q+8 in a
    // shoot's block and at Q+0x18 in a prepare's, then 32 cells of 0xc8 bytes (type u32 +0, pointer to the name
    // +8, the name's capacity 0x80 +0x10, the name +0x14, the value +0x98..0xc8). A shoot's are its InitPos,
    // Velocity, Range, MotionProperty and Level. Cells past the count and each name's bytes after its end are
    // stack leftovers: zeroed, or nothing squeezes. A cell's pointer to its own name and its capacity are
    // the same in every block: left out, and written again where the block is rebuilt. (The first version
    // took a shoot's cells to start at Q+0x30 as a prepare's do and zeroed each next cell's type and name
    // pointer: a copy's rod got its flame's Range and no Velocity, and the flame ended where it began.)
    int co = here ? cells_at(h->q, h->q_addr, h->kind) : 0, cnt = 0;
    if (here && !co && params_read(h)) {
        static _Atomic uint32_t n_lay;
        uint32_t ln = atomic_fetch_add(&n_lay, 1) + 1;
        if (ln <= 5 || !(ln % 100)) rt_log("coop: en: shot: a %s block of %s is NOT LAID OUT as known: its copies refuse it (%u so far)", h->kind == 2 ? "shoot" : "prepare", name, ln);
    }
    if (co) memcpy(&cnt, h->q + co - 8, 4);
    for (int k = 0; co && k < 32; k++) {
        uint8_t *cell = h->q + co + k * 0xc8, *text = cell + 0x14;
        if (k >= cnt) { memset(cell, 0, 0xc8); continue; }
        size_t len = strnlen((const char *)text, 0x80);
        memset(text + len, 0, 0x80 - len);
        memset(cell + 4, 0, 4), memset(cell + 0x94, 0, 4);   // (padding)
        uint64_t tp;
        uint32_t cap;
        memcpy(&tp, cell + 8, 8), memcpy(&cap, cell + 0x10, 4);
        if (tp == h->q_addr + (uint64_t)co + (uint64_t)k * 0xc8 + 0x14 && cap == 0x80) memset(cell + 8, 0, 12);
    }
    if (co) texts_inline(h, co, cnt, name);
    if (here) foreign_note(h, co, name);
    // the block with its runs of zeros squeezed: (count of zeros u16, count of bytes u16, the bytes) ...
    int n = 0, at = 0;
    while (at < Q_SZ) {
        int z = 0, lit = 0;
        while (at + z < Q_SZ && !h->q[at + z]) z++;
        at += z;
        while (at + lit < Q_SZ && !(h->q[at + lit] == 0 && at + lit + 8 <= Q_SZ && !memcmp(h->q + at + lit, "\0\0\0\0\0\0\0\0", 8))) lit++;
        if (n + 4 + lit > (int)sizeof ms->z) return -1;
        ms->z[n] = (uint8_t)z, ms->z[n + 1] = (uint8_t)(z >> 8), ms->z[n + 2] = (uint8_t)lit, ms->z[n + 3] = (uint8_t)(lit >> 8);
        memcpy(ms->z + n + 4, h->q + at, (size_t)lit);
        n += 4 + lit, at += lit;
    }
    ms->len = (uint16_t)n;
    return (int)offsetof(MShot, z) + n;
}
// ("A copy's held projectiles in step", below)
static void hc_put(const MShot *ms, int bytes, uint64_t actor);   // (the prepare kept for its record)
static void hc_keep(Shot *h, uint64_t actor, int here);                     // (the same, of a prepare not stated by this game)
static void hs_owner_scan(void);
static _Atomic uint32_t hs_rev;   // (goes up with each shot, sleep and held statement taken: hs_precalc's decision holds while it stands)
static int restate_due(uint64_t actor, EnCell *m, Shot *h, int self);
static void hs_take(const MShs *q, const CoopCtrMsg *m);
static void hs_precalc(Cpu *c, uint64_t actor, EnCell *m);
#define HS_FN 0x1bfb2bc   // (ENM_SHS fn of a held-state statement: the game's test of a key's records prepared or held, as a mark only)
static _Atomic uint32_t n_hs_sent, n_hs_taken, n_hs_refused, n_hs_full, n_hs_restated, n_hs_noblock, n_hs_kept, n_hs_rs_taken, n_hs_rs_made, n_hs_rs_had, n_hs_rs_busy, n_hs_rs_other, n_hs_slept;
// A shot captured here, stated to every other game (phase 0).
static void shot_state(Shot *h, Enid id, const char *name) {
    static MShot ms;
    int bytes = shot_pack(h, id, &ms, name, 1), ok = bytes > 0, n = ok ? ms.len : 0;
    if (ok) en_send_all(ENM_PROJ, &ms, bytes), atomic_fetch_add(&n_sent, 1);
    if (ok && h->kind == 1 && !h->sub && !h->dragon) hc_put(&ms, bytes, h->actor);
    if (ok && h->sub) {   // (phase 0: the bytes, the busiest second's and the span from the first to the last)
        uint64_t b = (uint64_t)offsetof(MShot, z) + (uint64_t)n, t = en_now();
        atomic_fetch_add(&n_sub_bytes, b);
        if (t / SEC != sub_sec) sub_sec = t / SEC, sub_sec_b = 0;
        if ((sub_sec_b += b) > sub_peak) sub_peak = sub_sec_b;
        if (!sub_first_ns) sub_first_ns = t;
        sub_last_ns = t;
    }
    else if (!ok && atomic_fetch_add(&n_big, 1) < 5) rt_log("coop: en: shot: a request block of %s does not fit a message: not stated", name);
    // (the else once followed the sub test alone, so every stated shot that was not a sub's was logged as not stated)
    if (ok) {   // (each enemy's first stated shot named once, so a copy's game that drops them names the shooter: Gloom b4,
                // 120 shots dropped in the copy's game for want of a copy, the shooter never named)
        static Enid named[32];
        static int nnamed;
        int seen = 0;
        for (int k = 0; k < nnamed; k++) seen |= enid_eq(named[k], id);
        if (!seen && nnamed < 32) {
            named[nnamed++] = id;
            rt_log("coop: en: shot: %s %016llx/%08x states its first shot, projectile %08x (shooters named so far: %d)", name,
                   (unsigned long long)id.a, id.b, h->key, nnamed);
        }
    }
    // Every one under TOTK_COOP_DEBUG (the first 12 otherwise): tools/coop/shot_replay.py pairs it with its copy's line by
    // the enemy's id, the record and the shot's number, and judges it by the enemy's place against the copy's game's
    // Link (its audit.jsonl), both on this PC's counter, which TOTK_COOP_TEST_CLOCK's skew leaves alone.
    if (ok && (coop_debug() || atomic_load(&n_sent) <= 12)) {
        float p[3] = {0};
        if (h->actor) coop_rd(h->actor + COOP_ACTOR_POS, p, 12);
        rt_log("coop: en: shot: %s %016llx %s its projectile %08x/%d (shooter %u, number %u, pc %.3f, at %.2f %.2f): stated (%d bytes; answered %u)", name, (unsigned long long)id.a, h->kind == 2 ? "shoots" : "prepares", h->key, h->idx, h->via,
               (unsigned)h->seq, coop_sess_frame_pc_ns() / 1e9, p[0], p[2], n, (unsigned)h->ans);
    }
}
// (owner, phase 0 under the enemy lock) each enemy run here: its Shooter's slots in use, stated on a change and every 5 s
// to its copies ("A copy's pool in step"). Once in 10 frames.
static void cnt_owner_scan(void) {
    uint64_t me = coop_ctr_me();
    uint32_t fr = coop_sess_frame_no();
    static uint32_t last;
    if (fr - last < 10) return;
    last = fr;
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->owner != me || e->life != EN_LIVE || e->cell < 0 || e->cell >= EN_MAP_N || !e->actor || !coop_actor_is(e->actor, e->gen)) continue;
        uint64_t s = coop_rd_ptr(coop_actor_comps(e->actor) + 0x448), tab = s ? coop_rd_ptr(s + 0x20) : 0;
        int32_t n = 0;
        if (!tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 64) continue;
        if (!enid_eq(cnt_out[e->cell].id, e->id)) memset(&cnt_out[e->cell], 0, sizeof cnt_out[e->cell]), cnt_out[e->cell].id = e->id, cnt_out_frame[e->cell] = fr - 300;
        int refresh = fr - cnt_out_frame[e->cell] >= 300, put = 0;
        for (int k = 0; k < n; k++) {
            uint32_t key = 0;
            uint8_t u = 0;
            if (!coop_rd(tab + (uint64_t)k * 0x38, &key, 4) || !key || !coop_rd(tab + (uint64_t)k * 0x38 + 0x34, &u, 1) || !u) continue;
            int j = -1, fr0 = -1;
            for (int q = 0; q < CNT_K && j < 0; q++) if (cnt_out[e->cell].key[q] == key) j = q; else if (fr0 < 0 && !cnt_out[e->cell].key[q]) fr0 = q;
            if (j < 0 && fr0 < 0) { atomic_fetch_add(&n_grow_more, 1); continue; }
            if (j < 0) j = fr0, cnt_out[e->cell].key[j] = key, cnt_out[e->cell].want[j] = 0;
            if (!refresh && cnt_out[e->cell].want[j] == u) continue;
            cnt_out[e->cell].want[j] = u, put = 1;
            MShs q;
            memset(&q, 0, sizeof q);
            q.id = e->id, q.fn = 0x1bfd6a8, q.a1 = key, q.a2 = u, q.ns = (int64_t)coop_sess_frame_ns();
            en_send_all(ENM_SHS, &q, sizeof q);
            atomic_fetch_add(&n_cnt_sent, 1);
        }
        if (refresh || put) cnt_out_frame[e->cell] = fr;
    }
}
// ---- A recalled projectile (the lead, 2026-11-25; with coverage2's coop_rewound_here) -----------------------------------
// Recall on an enemy's thrown rock or shot runs only in the game of the Link that casts it: there it rewinds that game's
// own projectile of the enemy's Shooter record (its own reserve, the copy's replayed shot or this game's own enemy's),
// while every other game's projectile of the same record flew on toward the stand-in. So the caster's game states the
// rewound projectile's record and pose (ENM_RECALL, latest-only, every other frame) while it is rewound
// (coop_rewound_here: [[proj+0x228]+0x480]+0x150 bit 3, the generic rewind query's bit) and for 3 s after while it
// flies back, then once as ended; every other game drives its own projectile of that record to that pose with the
// object mirror's put (coop_players.c coop_recall_follow, force_to). The recalled projectile's hit on its own enemy is
// this Link's blow in the caster's game, and the following games' driven one takes no hit of its own
// (coop_contact.c contacts_filter, coop_enemy_recalled_here and coop_enemy_recall_followed). Counted.
// [not read: that bit 3 is set on a pooled enemy projectile under Recall; the first "recall:" line will show it]
static struct { uint64_t proj, rec; uint32_t gen; Enid id; uint32_t skey; int32_t idx; uint64_t rew_ns; uint32_t seq; } rcl;   // (this game's own recall, phase 0's; rec its record, gen its +0x10)
static _Atomic uint64_t rcl_here_proj, rcl_here_until;   // (for the contact filter: the projectile this Link recalled, and until when)
static _Atomic uint32_t rcl_here_gen;
static _Atomic uint32_t n_rcl_found, n_rcl_sent, n_rcl_followed, n_rcl_missing;
int coop_enemy_recalled_here(uint64_t a) { return a && atomic_load(&rcl_here_proj) == a && en_now() < atomic_load(&rcl_here_until) && coop_actor_gen_is(a, atomic_load(&rcl_here_gen)); }
static void rcl_send(uint64_t p, int phase) {
    MRecall q;
    memset(&q, 0, sizeof q);
    q.key = RECALL_KEY, q.id = rcl.id, q.skey = rcl.skey, q.idx = rcl.idx, q.phase = (uint8_t)phase, q.seq = ++rcl.seq;
    if (p) coop_rd(p + COOP_ACTOR_POS, q.pos, 12), coop_rd(p + COOP_ACTOR_ROT, q.rot, 36);
    coop_ctr_send(0, ENM_RECALL, 0, &q, sizeof q);
    atomic_fetch_add(&n_rcl_sent, 1);
}
static void rcl_phase0(void) {   // (phase 0, under the enemy lock)
    uint32_t fr = coop_sess_frame_no();
    uint64_t now = en_now();
    if (rcl.proj) {
        // (still that actor, by its +0x10, and still its record's projectile: the pool reuses an actor for another shot,
        // and another's hits are not this Link's blows)
        int alive = coop_actor_gen_is(rcl.proj, rcl.gen) && rec_proj(rcl.rec) == rcl.proj && coop_actor_live(rcl.proj);
        if (alive && coop_rewound_here(rcl.proj)) rcl.rew_ns = now;
        if (alive && now - rcl.rew_ns < 3 * SEC) {
            atomic_store(&rcl_here_gen, rcl.gen), atomic_store(&rcl_here_proj, rcl.proj), atomic_store(&rcl_here_until, now + SEC / 2);
            if (!(fr & 1)) rcl_send(rcl.proj, now == rcl.rew_ns ? 1 : 2);
            return;
        }
        rcl_send(0, 3);
        atomic_store(&rcl_here_until, 0);
        rt_log("coop: en: recall: %08x/%d of enemy %016llx: its recall here ended (%u stated so far)", rcl.skey, (int)rcl.idx, (unsigned long long)rcl.id.a, atomic_load(&n_rcl_sent));
        rcl.proj = 0;
    }
    if (fr % 6) return;   // (looked for every 6 frames while none is recalled)
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->cell < 0 || !e->actor || !coop_actor_is(e->actor, e->gen)) continue;
        uint64_t s = coop_rd_ptr(coop_actor_comps(e->actor) + 0x448), tab = s ? coop_rd_ptr(s + 0x20) : 0;
        int32_t n = 0;
        if (!tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 64) continue;
        for (int k = 0; k < n; k++) {
            uint64_t arr = coop_rd_ptr(tab + (uint64_t)k * 0x38 + 0x10);
            uint32_t key = 0;
            int32_t cnt = 0;
            if (!arr || !coop_rd(tab + (uint64_t)k * 0x38, &key, 4) || !coop_rd(tab + (uint64_t)k * 0x38 + 8, &cnt, 4) || cnt <= 0 || cnt > 64) continue;
            for (int j = 0; j < cnt; j++) {
                uint64_t p = rec_proj(arr + (uint64_t)j * 0xf8);
                if (!p || !coop_rewound_here(p)) continue;
                rcl.proj = p, rcl.rec = arr + (uint64_t)j * 0xf8, rcl.gen = 0, rcl.id = e->id, rcl.skey = key, rcl.idx = j, rcl.rew_ns = now;
                coop_rd(p + 0x10, &rcl.gen, 4);
                uint32_t nf = atomic_fetch_add(&n_rcl_found, 1) + 1;
                char pn[48];
                rt_log("coop: en: recall: this Link rewinds %s %llx, %s's projectile %08x/%d: stated to the others (%u recalls)", coop_actor_name(p, pn, sizeof pn), (unsigned long long)p, e->name, key, j, nf);
                return;
            }
        }
    }
}
// (coop_players.c coop_recall_follow) this game's projectile of that enemy's record, alive, 0 none; under the lock
static uint64_t coop_enemy_record_proj(Enid id, uint32_t skey, int32_t idx) {
    uint64_t p = 0;
    coop_lock_wait(&en_lock);
    for (int i = 0; i < EN_N && !p; i++) {
        En *e = &en_tab[i];
        if (!e->used || !enid_eq(e->id, id) || e->cell < 0 || !coop_actor_is(e->actor, e->gen)) continue;
        uint64_t s = coop_rd_ptr(coop_actor_comps(e->actor) + 0x448), r = s ? rec_at(s, skey, idx) : 0;
        p = r ? rec_proj(r) : 0;
        if (p && !(coop_actor_live(p))) p = 0;
    }
    plat_mutex_unlock(&en_lock);
    if (p) atomic_fetch_add(&n_rcl_followed, 1);
    else atomic_fetch_add(&n_rcl_missing, 1);
    return p;
}
// Each other player's latest ENM_RECALL: while it rewinds an enemy's projectile or it flies back after (phase 1, 2; at
// most 0.3 s old), this game's own projectile of that enemy's record is driven to its pose as a placed object another
// player moves is (coop_players.c coop_players_follow_pose), from within 60 m of that player's Link. A projectile so
// driven takes no hit of its own (coop_enemy_recall_followed): the caster's game counts the recalled one's. (coop_players.c
// tick, with the game's thread's Cpu)
// (the projectiles driven here, by actor and its +0x10, one per sender: searched by pointer, so two never share a mark)
static struct { _Atomic uint64_t proj; _Atomic uint32_t gen; _Atomic uint64_t until; } rcl_fol[9];
static _Atomic uint32_t n_rcl_released;
int coop_enemy_recall_followed(uint64_t a) {
    uint64_t now = en_now();
    for (int i = 1; i <= 8; i++) if (a && atomic_load(&rcl_fol[i].proj) == a && now < atomic_load(&rcl_fol[i].until) && coop_actor_gen_is(a, atomic_load(&rcl_fol[i].gen))) return 1;
    return 0;
}
// (a followed projectile whose statements stopped: let go here, its driven mark cleared and its forced velocity zeroed,
// so it finishes its own flight from where it was put; counted)
static void rcl_release(Cpu *c, int id, const char *why) {
    uint64_t p = atomic_load(&rcl_fol[id].proj);
    if (!p) return;
    if (coop_actor_gen_is(p, atomic_load(&rcl_fol[id].gen))) coop_players_follow_release(c, p);
    atomic_store(&rcl_fol[id].proj, 0), atomic_store(&rcl_fol[id].until, 0);
    uint32_t n = atomic_fetch_add(&n_rcl_released, 1) + 1;
    if (n <= 20 || !(n % 50)) rt_log("coop: en: recall: player %d's recalled projectile %llx let go here: %s (%u let go so far)", id, (unsigned long long)p, why, n);
}
void coop_recall_follow(Cpu *c) {
    static uint32_t last_seq[9];
    for (int id = 1; id <= 8; id++) {
        MRecall q;
        uint64_t age = ~0ull;
        int got = coop_ctr_latest(id, ENM_RECALL, RECALL_KEY, &q, sizeof q, &age) == (int)sizeof q;
        if (!got || age > 300000000ull) { rcl_release(c, id, "its statements stopped"); continue; }
        if (q.phase == 3) { rcl_release(c, id, "its recall ended"); continue; }
        if (q.seq == last_seq[id] || (q.phase != 1 && q.phase != 2)) continue;
        last_seq[id] = q.seq;
        int ok = 1;
        for (int k = 0; k < 3; k++) ok &= isfinite(q.pos[k]);
        for (int k = 0; k < 9; k++) ok &= isfinite(q.rot[k]);
        if (!ok || !coop_players_near_sender(id, q.pos, 60.0f)) { rcl_release(c, id, ok ? "its caster is over 60 m off" : "a pose that is no number"); continue; }
        {   // (a rotation whose rows are unit and at right angles, or not followed: coop_quat_of_rot's quaternion is then of unit length)
            float d0 = q.rot[0] * q.rot[0] + q.rot[1] * q.rot[1] + q.rot[2] * q.rot[2], d1 = q.rot[3] * q.rot[3] + q.rot[4] * q.rot[4] + q.rot[5] * q.rot[5];
            float d2 = q.rot[6] * q.rot[6] + q.rot[7] * q.rot[7] + q.rot[8] * q.rot[8], x01 = q.rot[0] * q.rot[3] + q.rot[1] * q.rot[4] + q.rot[2] * q.rot[5];
            if (fabsf(d0 - 1) > 0.05f || fabsf(d1 - 1) > 0.05f || fabsf(d2 - 1) > 0.05f || fabsf(x01) > 0.05f) { rcl_release(c, id, "a rotation that is not one"); continue; }
        }
        uint64_t p = coop_enemy_record_proj(q.id, q.skey, q.idx);
        if (!p) { rcl_release(c, id, "no projectile of its record here"); continue; }
        if (atomic_load(&rcl_fol[id].proj) && atomic_load(&rcl_fol[id].proj) != p) rcl_release(c, id, "another projectile of its now");
        coop_players_follow_pose(c, p, q.pos, q.rot);
        uint32_t g = 0;
        coop_rd(p + 0x10, &g, 4);
        atomic_store(&rcl_fol[id].gen, g), atomic_store(&rcl_fol[id].proj, p), atomic_store(&rcl_fol[id].until, en_now() + SEC / 2);
        static int said;
        if (said++ < 20) rt_log("coop: en: recall: player %d rewinds %08x/%d of enemy %016llx: this game's %llx follows it (phase %u; %u followed, %u with none here)", id, q.skey, (int)q.idx,
                                (unsigned long long)q.id.a, (unsigned long long)p, q.phase, atomic_load(&n_rcl_followed), atomic_load(&n_rcl_missing));
    }
}
// What ends a hold, as other games state it of the enemies they run, kept OWN_END_KEEP, longer than any due shot waits,
// for "A prepare at a hand-over" (en_shot_owned_precalc). A sleep goes out at once and the prepare it ends at the next
// phase 0, so it can come first, and the enemy may become this game's between the two; a shoot of an enemy run here is
// freed (en_shot_phase0) long before a prepare that waits for its enemy's calc. The newest of each kind is kept: a
// record's sleep (main+0x1bfa698), a name's (main+0x1bfa4e0: key), all (main+0x1bfa87c), and a record's shoot. A sleep
// carries the number of the last shot before it, so it ends the prepares numbered at most that; a shoot those before it.
// Written on the net tick, read by phase 0 and the enemy's own thread, under own_end_lk, the time read under it too (a
// time read before it can be older than one written while it was waited for). One pushed out before its time leaves no
// prepare sure, so none is made until it would have gone.
#define OWN_END_N 256
#define OWN_END_KEEP (4 * SEC)
static struct { uint64_t ns; Enid id; int from; uint32_t fn, key; int32_t idx; uint8_t via; uint16_t seq; } own_end[OWN_END_N];   // (ns 0: free)
static uint64_t own_end_lost;   // (when one was last pushed out before its time)
static PlatMutex own_end_lk = PLAT_MUTEX_INIT;
static _Atomic uint32_t n_own_prep, n_own_prep_not;
static void own_end_put(Enid id, uint64_t from, uint32_t fn, uint32_t key, int32_t idx, uint8_t via, uint16_t seq) {   // (the net tick, under en_lock)
    En *e = en_find(id);
    int fid = en_peer_id(from), at = -1, old = 0;
    if (!e || !fid || !(e->owner == from || (e->owner == coop_ctr_me() && e->take_from == fid))) return;   // (from the game that runs the enemy, or the one this game took it from: README rule 7)
    if (fn == 0x1bfa87c) key = 0;
    if (fn == 0x1bfa87c || fn == 0x1bfa4e0) idx = -1;
    plat_mutex_lock(&own_end_lk);
    uint64_t now = en_now();
    for (int i = 0; i < OWN_END_N && at < 0; i++) {
        if (own_end[i].ns && own_end[i].from == fid && own_end[i].fn == fn && own_end[i].key == key && own_end[i].idx == idx && own_end[i].via == via && enid_eq(own_end[i].id, id)) at = i;
        else if (own_end[i].ns < own_end[old].ns) old = i;
    }
    if (at < 0) {
        at = old;
        if (own_end[at].ns && now - own_end[at].ns < OWN_END_KEEP) own_end_lost = now;
    }
    own_end[at].ns = now, own_end[at].id = id, own_end[at].from = fid, own_end[at].fn = fn, own_end[at].key = key, own_end[at].idx = idx, own_end[at].via = via, own_end[at].seq = seq;
    plat_mutex_unlock(&own_end_lk);
}
static int own_ended(const Shot *h) {   // 1: its old owner ended that prepare's hold, or may have
    plat_mutex_lock(&own_end_lk);
    uint64_t now = en_now();
    int hit = (own_end_lost && now - own_end_lost < OWN_END_KEEP) || now - h->taken_ns > 3 * SEC;   // (and one so old, after a stall, that what ended it may be gone from here)
    for (int i = 0; i < OWN_END_N && !hit; i++) {
        if (!own_end[i].ns || now - own_end[i].ns >= OWN_END_KEEP || own_end[i].from != h->from || own_end[i].via != h->via || !enid_eq(own_end[i].id, h->id)) continue;
        uint32_t fn = own_end[i].fn;
        int16_t d = (int16_t)(own_end[i].seq - h->seq);
        hit = (fn == FN_SHOOT ? d > 0 : d >= 0) && (fn == 0x1bfa87c || (own_end[i].key == h->key && (fn == 0x1bfa4e0 || own_end[i].idx == h->idx)));
    }
    plat_mutex_unlock(&own_end_lk);
    return hit;
}
// ---- Whose shot it is --------------------------------------------------------------------------------------------------
// A shot is made on a copy only on the word of the game that runs the enemy (README rule 7), or of one that ran it until
// up to OWNER_LATE before the shot came: the old owner shoots until the new one's claim reaches it, so its shot can come
// after that claim here. So each entry keeps, by player, when that player last claimed the enemy or was seen to stop
// running it (looked at every phase 0, as each shot comes, and at each claim). A claim counts even when a later owner's
// overtook it and en_apply_owner refused it: a game's claim and shots are one ordered stream (coop_enemy.c en_send), so
// an owner never seen running the enemy here has still claimed it before its shot. A shot of any other game
// waits up to a second for its claim, then is dropped, and is no part of the enemy's numbers (cseq) until it is taken; one
// of an enemy not known here goes at the next phase 0. EARLY_N of both wait for a sender at most. A prepare
// stated again is its owner's only (restate), and a dragon's is checked as it comes (en_shot_msg).
#define OWNER_LATE (2 * SEC)
#define EARLY_N 32
static struct { Enid id; uint64_t owner, ran_ns[COOP_MAX_PLAYERS + 1]; uint32_t claim[COOP_MAX_PLAYERS + 1]; } shot_own[EN_N];   // (by the entry in en_tab; under en_lock)
static _Atomic uint32_t n_not_owner;
static void shot_own_see(const En *e) {
    int i = (int)(e - en_tab);
    if (!enid_eq(shot_own[i].id, e->id)) memset(&shot_own[i], 0, sizeof shot_own[i]), shot_own[i].id = e->id, shot_own[i].owner = e->owner;
    if (shot_own[i].owner == e->owner) return;
    shot_own[i].ran_ns[en_peer_id(shot_own[i].owner)] = en_now(), shot_own[i].owner = e->owner;   // (0: one that left, never asked for)
}
void en_shot_claimed(Enid id, int from, uint32_t epoch) {   // (the net tick, under en_lock: that player's claim has come, taken or not)
    En *e = en_find(id);
    if (!e) return;
    shot_own_see(e);
    int i = (int)(e - en_tab);
    shot_own[i].ran_ns[from] = en_now();
    if (shot_own[i].claim[from] == epoch) return;   // (stated again)
    shot_own[i].claim[from] = epoch;
    plat_mutex_lock(&cseq_lk);
    cseq[i][from].owner = 0;   // (its numbers begin anew)
    plat_mutex_unlock(&cseq_lk);
}
static int shot_owner_ok(int from, uint64_t taken_ns, const En *e) {
    shot_own_see(e);
    if (!from) return 0;
    uint64_t ran = shot_own[e - en_tab].ran_ns[from];
    return from == en_peer_id(e->owner) || (ran && taken_ns < ran + OWNER_LATE);
}
void en_shot_phase0(void) {
    uint64_t me = coop_ctr_me();
    for (int i = 0; i < EN_N; i++) if (en_tab[i].used) shot_own_see(&en_tab[i]);   // ("Whose shot it is")
    cct_vt_report();   // (the character controllers' vtables and the take-overs with none, every 30 s: coop_enemy_copy.c)
    for (int k = 0; k < 16; k++) {   // (prep_hist: the enemies run here that prepared in the last second, their frame done)
        if (!own_shooting[k].cell) continue;
        if (coop_sess_frame_no() - own_shooting[k].frame > 60) { own_shooting[k].cell = 0; continue; }
        EnCell *om = &en_map[own_shooting[k].cell - 1];
        if (atomic_load_explicit(&om->state, memory_order_relaxed) == EM_OWNED) prep_hist(atomic_load(&om->actor), 0);
    }
    watch_phase0();
    jw_phase0();
    aim_owner_scan();
    cnt_owner_scan();
    bf_phase0();
    charge_owner_scan(), charge_rec();   // ("An arrow's charge")
    rcl_phase0();   // ("A recalled projectile")   // (its held shots' aims to its copies: "A held shot's aim" below; under the enemy lock already)
    for (int i = 0; i < SHOT_N; i++) {
        Shot *h = &shots[i];
        if (atomic_load(&h->state) == 3 && h->id.b == EN_DRAGON_B) {   // (a dragon's, due on this game's dragon: en_shot_dragon_replay)
            if (!coop_dragon_copy_peer((int)(h->id.a & 0xff)) || en_now() - h->taken_ns > 3 * SEC) atomic_store(&h->state, 0), atomic_fetch_add(&n_dr_miss, 1);
            continue;
        }
        {   // (a copy's shot waiting, taken or due: how long of its wait this game's world stood, once a frame)
            int st = atomic_load(&h->state);
            if ((st == 2 || st == 3) && !h->actor) {
                uint64_t now = en_now();
                int standing = coop_runs_for_ms() < 0;
                // (the interval since the last look is stood when the world stood then or stands now: a stand that ends
                // between two looks counts to its end, the lead's review of f01c4375a)
                if (h->seen_ns && (standing || h->seen_st)) h->stood_ns += now - h->seen_ns;
                h->seen_ns = now, h->seen_st = (uint8_t)standing;
            }
        }
        if (atomic_load(&h->state) == 3) {
            // A shot due on a copy is freed only by that copy's pre-calc; a copy taken over, let go, unloaded or dead
            // never ran it, and after 16 such shots no shot was captured or taken in any game for the session, while a
            // stale one could fire on another copy that came to the same cell (code review, 2026-11-17). Freed here
            // (phase 0, outside the actor update the pre-calcs run in) once over 3 s old or no longer its copy's.
            En *e = en_find(h->id);
            // ("A shot due while the world stands", en_shot_precalc: its copy holds it while the world stands. Dropped here,
            // and named, only while the world stands now and stood for most of the shot's wait: a shoot over a second old,
            // a prepare past the 3 s any due shot is kept. A shot that waited for anything else, in a world that ran, is a
            // miss as before, never excused by a stand it did not wait through: the lead's review of 631283642)
            uint64_t wait = en_now() - h->taken_ns;
            // (an own one, "A prepare at a hand-over", is due on this game's own enemy, and only while it still runs it)
            int mine = e && (h->own ? e->owner == me : e->owner != me) && e->cell == h->cell;
            if (mine && !h->own && !h->end_hold && !h->restate && coop_runs_for_ms() < 0 && h->stood_ns * 2 > wait && wait > (h->kind == 2 ? SEC : 3 * SEC)) {
                atomic_fetch_add(&n_stood_drop, 1);
                if (coop_debug() || atomic_load(&n_stood_drop) <= 12)
                    rt_log("coop: en: shot: the copy %llx's %s of %08x/%d dropped: due while this game's world stood, %.2f s of its %.2f s wait, the world standing for %.2f s now (enemy %016llx, number %u, pc %.3f)",
                           (unsigned long long)atomic_load(&en_map[h->cell].actor), h->kind == 2 ? "shoot" : "prepare", h->key, h->idx, (double)h->stood_ns / 1e9, (double)wait / 1e9,
                           coop_stood_for_ms() / 1e3, (unsigned long long)h->id.a, (unsigned)h->seq, coop_sess_frame_pc_ns() / 1e9);
                if (h->kind == 2) { h->end_hold = 1; continue; }   // (its copy's pre-calc ends what its prepare holds, then frees it: drop_unhold)
                atomic_store(&h->state, 0);
                continue;
            }
            int due = 3;   // (not one its maker has claimed since: that one frees it)
            if ((!mine || wait > 3 * SEC) && atomic_compare_exchange_strong(&h->state, &due, 0)) atomic_fetch_add(h->restate ? &n_hs_rs_other : &n_miss, 1);
            continue;
        }
        if (atomic_load(&h->state) != 2) continue;
        if (h->actor && h->dragon) {   // a dragon this game runs (en_shot_dragon_hook): stated to everyone
            static const char *const dn[3] = { "Enemy_Dragon_Fire", "Enemy_Dragon_Ice", "Enemy_Dragon_Electric" };
            Enid id = { EN_DRAGON_A(h->dragon - 1), EN_DRAGON_B, 0 };
            shot_state(h, id, h->dragon <= 3 ? dn[h->dragon - 1] : "a dragon");
            atomic_store(&h->state, 0);
            continue;
        }
        if (!h->actor && h->id.b == EN_DRAGON_B) {   // taken from a dragon's owner: due when this game shows it at the shot's time
            int di = (int)(h->id.a & 0xff), pid = (h->id.a & ~0xffull) == EN_DRAGON_A(0) ? coop_dragon_copy_peer(di) : 0;
            if (!pid) { if (en_now() - h->taken_ns > 2 * SEC) atomic_store(&h->state, 0), atomic_fetch_add(&n_dr_miss, 1); continue; }
            if (peer_T[pid] && peer_T[pid] < h->ns && en_now() - h->taken_ns < SEC) continue;
            h->cell = -2 - di;
            atomic_store(&h->state, 3);
            continue;
        }
        if (h->actor) {   // captured here: stated to everyone
            EnCell *m = en_cell_of(h->actor);
            int16_t ei = m ? atomic_load(&m->en) : -1;
            if (ei >= 0 && en_tab[ei].used && en_tab[ei].owner == me) shot_state(h, en_tab[ei].id, en_tab[ei].name);
            atomic_store(&h->state, 0);
            continue;
        }
        // taken from the owner: due when this game shows that owner at the shot's time (or a second late at most)
        En *e = en_find(h->id);
        int id = e ? en_peer_id(e->owner) : 0;
        // (one of an enemy this game runs waits only for the word of its new owner, which may be a few frames behind it: an
        // archer given to this game as it shot and back 1.3 s on had its old arrow shot by its copy then, from where it
        // stood by that time: build/rune2-1201/Golem_Fort, A's shot at 38224.910, B's at 38226.220)
        // A prepare at a hand-over: one its old owner made as it let the enemy go comes to the game that took it, which
        // runs the enemy and so made no copy's prepare of it. Dropped as "run here", it left the two games' Shooters
        // apart: the old owner's game, a copy now, held the projectile in its hand, the new owner's did not, and when the
        // old owner took the enemy back and threw it, the other game's replayed shoot found its record not prepared and
        // threw nothing (build/survey-2026-12-18/Giant_Bone: game A's Stalnox prepared Rib da4a268c/2, number 5, at
        // 12617.725 in the frame it became a copy; B, its owner from 12617.732, dropped it; A held that rib to its throw,
        // number 9 at 12655.09, which B's copy replayed on an unprepared record: "it does not fly", "held projectiles
        // matched in 62 %"). So the new owner makes it on its own Shooter (en_shot_owned_precalc), the previous owner's
        // word only (README rule 7: the game it took the enemy from, take_from), within a second of the take, its own
        // Shooter's or a held thing's (not a fused fruit's, not a projectile's own shot).
        if (h->restate && (!e || e->owner == me || e->cell < 0 || en_peer_id(e->owner) != h->from)) {   // (only its owner's, on a copy here: freed, no miss)
            atomic_fetch_add(&n_hs_rs_other, 1), atomic_store(&h->state, 0);
            continue;
        }
        if (e && e->owner == me && e->cell >= 0 && h->kind == 1 && !h->sub && !h->fruit && !(h->via & 0x80) && h->id.b != EN_DRAGON_B && h->from &&
            h->from == e->take_from && e->take_ns && (h->taken_ns > e->take_ns ? h->taken_ns - e->take_ns : e->take_ns - h->taken_ns) < SEC) {
            if (own_ended(h)) { atomic_fetch_add(&n_own_prep_not, 1), atomic_store(&h->state, 0); continue; }   // (its old owner's sleep of it came first)
            h->cell = e->cell, h->own = 1, h->due_ns = en_now();
            atomic_store(&h->state, 3);
            continue;
        }
        if (!e || e->owner == me || e->cell < 0) {
            if (!e || en_now() - h->taken_ns > (e->owner == me ? SEC / 3 : 2 * SEC)) {
                atomic_store(&h->state, 0), atomic_fetch_add(&n_miss, 1);
                static Enid missed[32];   // (each enemy whose shots find no copy here named once: its owner's log names it, "states its first shot")
                static uint32_t missed_n[32];
                static int nmissed;
                int k = 0;
                while (k < nmissed && !enid_eq(missed[k], h->id)) k++;
                if (k == nmissed && nmissed < 32) missed[nmissed++] = h->id, missed_n[k] = 0;
                if (k < nmissed && (missed_n[k]++ == 0 || missed_n[k] % 100 == 0))
                    rt_log("coop: en: shot: %016llx/%08x's shot (projectile %08x) dropped: %s here (%u of its shots so far)", (unsigned long long)h->id.a,
                           h->id.b, h->key, !e ? "no copy of it" : e->owner == me ? "run here" : "its copy not placed", missed_n[k]);
            }
            continue;
        }
        if (!shot_owner_ok(h->from, h->taken_ns, e)) {   // ("Whose shot it is": it waits for its sender's claim)
            if (en_now() - h->taken_ns < SEC) continue;
            uint32_t n = atomic_fetch_add(&n_not_owner, 1) + 1;
            atomic_store(&h->state, 0), atomic_fetch_add(&n_miss, 1);
            if (n <= 20 || !(n % 100))
                rt_log("coop: en: shot: player %d's %s of %016llx/%08x (projectile %08x) dropped: player %d runs that enemy (%u so far)", h->from, h->kind == 2 ? "shoot" : "prepare", (unsigned long long)h->id.a, h->id.b, h->key, id, n);
            continue;
        }
        if (h->early) { h->early = 0; if (h->from == id && !h->restate) cseq_taken(h->id, e->owner, h->seq); }   // (its sender's claim has come)
        if (id && peer_T[id] && peer_T[id] < h->ns && en_now() - h->taken_ns < SEC) continue;
        h->cell = e->cell, h->due_ns = en_now();
        atomic_store(&h->state, 3);
    }
    hs_owner_scan();   // (after this frame's shots are stated: "A copy's held projectiles in step")
    static uint64_t said, said_res, said_sub, sub_sum_then;
    uint64_t now = en_now();
    {   // (a projectile's own shots: every 2 s while any count moved)
        uint64_t sum = atomic_load(&n_sub_bytes) + atomic_load(&n_sub_stated) + atomic_load(&n_sub_done) + atomic_load(&n_sub_refused) + atomic_load(&n_sub_unparented) + atomic_load(&n_sub_noproj);
        if (now - said_sub >= 2 * SEC && sum != sub_sum_then) {
            uint64_t b = atomic_load(&n_sub_bytes), span = sub_last_ns - sub_first_ns;
            rt_log("coop: en: shots: a projectile's own: %u stated, %llu bytes, %llu in the busiest second, %llu a second from the first to the last (%llu ms); %u with no record of the enemy's found (not stated); on copies %u made, %u with no awake projectile of the record here, %u of the copy's own refused",
                   atomic_load(&n_sub_stated), (unsigned long long)b, (unsigned long long)sub_peak, (unsigned long long)(span >= SEC ? b * SEC / span : b), (unsigned long long)(span / 1000000), atomic_load(&n_sub_unparented), atomic_load(&n_sub_done), atomic_load(&n_sub_noproj), atomic_load(&n_sub_refused));
            said_sub = now, sub_sum_then = sum;
        }
    }
    if (now - said_res >= 10 * SEC && atomic_load(&n_taken)) {
        said_res = now;
        rt_log("coop: en: shots: reserves: %u copies' prepares woke their record's own projectile, %u of them after waiting; %u grew their slot for it (their record had none); %u refused with their own projectile there, %u with none",
               atomic_load(&n_res_bound), atomic_load(&n_res_late), atomic_load(&n_res_made), atomic_load(&n_res_refused), atomic_load(&n_res_none));
        rt_log("coop: en: shots: pools: %u slots grown at their owner's statement, %u at a replayed shot (%u by the request's writes made here, %u not at the count after); %u counts stated, %u taken, %u statements past %d slots of an enemy, %u refused (not from the enemy's owner)",
               atomic_load(&n_grow_bind), atomic_load(&n_grow_replay), atomic_load(&n_grow_direct), atomic_load(&n_grow_bad), atomic_load(&n_cnt_sent), atomic_load(&n_cnt_taken), atomic_load(&n_grow_more), CNT_K, atomic_load(&n_cnt_foreign));
    }
    if (now - said >= 10 * SEC && (atomic_load(&n_cap) || atomic_load(&n_taken) || atomic_load(&n_hs_sent) || atomic_load(&n_hs_taken))) {
        said = now;
        if (atomic_load(&n_hs_sent) || atomic_load(&n_hs_taken))
            rt_log("coop: en: shots: held states: %u stated, %u prepares of held records stated again (%u held with none kept, %u kept); %u statements taken, %u refused, %u with no room; on copies %u held records put to sleep (their owner's not held), %u prepared from a statement again, %u of those not needed (held here already), %u passed over (a shot or sleep still due, or a later shot taken), %u dropped (not its owner's, no such record, or too old)",
                   atomic_load(&n_hs_sent), atomic_load(&n_hs_restated), atomic_load(&n_hs_noblock), atomic_load(&n_hs_kept), atomic_load(&n_hs_taken), atomic_load(&n_hs_refused), atomic_load(&n_hs_full),
                   atomic_load(&n_hs_slept), atomic_load(&n_hs_rs_made), atomic_load(&n_hs_rs_had), atomic_load(&n_hs_rs_busy), atomic_load(&n_hs_rs_other));
        rt_log("coop: en: shots: %u of this game's enemies captured, %u stated, %u too big, %u not stated (no free slot); %u taken from owners, %u made on copies, %u dropped (no copy here), %u not taken (no free slot); fruit: %u copies' own arrow prepares refused, %u replays by the equipment user, %u by the bare prepare, %u stale prepared records put to sleep; targets: %u given on copies, %u had it, %u refused, %u not found here, %u no player, %u let go, %u shoots waited; %u sleep frames waited for their owner's order, %u more for the shots before them, %u not held (no shot of that owner yet), %u made before their next shot, %u shots made with a sleep before them still held; records prepared in a frame of a shooting enemy, 0/1/2+: its owner's %u/%u/%u, its copy's %u/%u/%u; shoots with no projectile here: %u asked for one, %u then had it, %u still none; %u shots of a projectile's own Shooter not stated; copies' own calls on their Shooters: %u refused, %u of a projectile's own let be; copies' own sleeps: %u refused, %u of a projectile's own let be, %u made late (nothing of its owner's in 2 s), %u overtaken by its owner's",
               atomic_load(&n_cap), atomic_load(&n_sent), atomic_load(&n_big), atomic_load(&n_full_cap), atomic_load(&n_taken), atomic_load(&n_done), atomic_load(&n_miss), atomic_load(&n_full_take), atomic_load(&n_eu_refused), atomic_load(&n_eu_made), atomic_load(&n_eu_bare), atomic_load(&n_eu_stale),
               atomic_load(&n_tgt_given), atomic_load(&n_tgt_had), atomic_load(&n_tgt_refused), atomic_load(&n_tgt_miss), atomic_load(&n_tgt_other), atomic_load(&n_tgt_cleared), atomic_load(&n_tgt_waited), atomic_load(&n_shs_waited), atomic_load(&n_shs_seq_waited), atomic_load(&n_shs_seq_none), atomic_load(&n_shs_before), atomic_load(&n_shs_passed), atomic_load(&n_prep_hist[0][0]), atomic_load(&n_prep_hist[0][1]), atomic_load(&n_prep_hist[0][2]), atomic_load(&n_prep_hist[1][0]), atomic_load(&n_prep_hist[1][1]), atomic_load(&n_prep_hist[1][2]), atomic_load(&n_shoot_req), atomic_load(&n_shoot_req_ok), atomic_load(&n_shoot_req_none), atomic_load(&n_sub), atomic_load(&n_copy_own), atomic_load(&n_copy_own_let), atomic_load(&n_copy_shs), atomic_load(&n_copy_shs_let), atomic_load(&n_copy_shs_late), atomic_load(&n_copy_shs_over));
    }
}

int en_shot_msg(const CoopCtrMsg *m, int from) {
    if (m->type != ENM_PROJ) return 0;
    const MShot *ms = (const MShot *)m->d;
    if (m->len < (int)offsetof(MShot, z) || ms->len > sizeof ms->z || m->len != (int)offsetof(MShot, z) + ms->len || ms->kind < 1 || ms->kind > 3) return 1;
    // (kind 3: a prepare stated again for a record its owner still holds, of the enemy's own Shooter only: "A copy's held
    // projectiles in step". Older games refuse it by its kind)
    if (ms->kind == 3 && (ms->via || ms->sub || ms->id.b == EN_DRAGON_B)) { atomic_fetch_add(&n_hs_refused, 1); return 1; }
    if (ms->kind == 2 && ms->sub != 1 && ms->id.b != EN_DRAGON_B) own_end_put(ms->id, m->from, FN_SHOOT, ms->key, ms->idx, ms->via, ms->seq);   // (it ends its record's hold: "A prepare at a hand-over"; before a slot is asked for, as none may be free)
    const En *se = ms->id.b != EN_DRAGON_B ? en_find(ms->id) : NULL;
    int early = ms->id.b != EN_DRAGON_B && (!se || !shot_owner_ok(from, en_now(), se)), waiting = 0;   // ("Whose shot it is")
    for (int i = 0; i < SHOT_N && early; i++) waiting += atomic_load(&shots[i].state) == 2 && !shots[i].actor && shots[i].early && shots[i].from == from;
    if (waiting >= EARLY_N) { atomic_fetch_add(&n_not_owner, 1); return 1; }
    Shot *h = shot_take();
    if (!h) { atomic_fetch_add(&n_full_take, 1); return 1; }   // (no free slot: counted apart from a shot with no copy here)
    memset(h->q, 0, Q_SZ);
    int at = 0, n = 0, ok = 1;
    while (n + 4 <= ms->len && ok) {
        int z = ms->z[n] | ms->z[n + 1] << 8, lit = ms->z[n + 2] | ms->z[n + 3] << 8;
        if (at + z + lit > Q_SZ || n + 4 + lit > ms->len) { ok = 0; break; }
        memcpy(h->q + at + z, ms->z + n + 4, (size_t)lit);
        at += z + lit, n += 4 + lit;
    }
    if (!ok) { atomic_store(&h->state, 0); return 1; }
    if (ms->id.b == EN_DRAGON_B) {   // (a sky dragon's: only from the game this game's dragon follows now, its owner; the lead's review)
        if ((ms->id.a & ~0xffull) != EN_DRAGON_A(0) || (ms->id.a & 0xff) >= 4 || coop_dragon_copy_peer((int)(ms->id.a & 0xff)) != from) {
            atomic_store(&h->state, 0), atomic_fetch_add(&n_dr_miss, 1);
            return 1;
        }
    }
    h->restate = ms->kind == 3;
    h->actor = 0, h->id = ms->id, h->ns = ms->ns, h->key = ms->key, h->idx = ms->idx, h->index_arg = ms->index_arg, h->kind = h->restate ? 1 : ms->kind, h->fruit = h->restate ? 0 : ms->fruit, h->flag = ms->flag, h->via = ms->via, h->q_addr = ms->q_addr, h->tgt = ms->tgt, h->bare = ms->bare, h->seq = ms->seq, h->want = ms->want, h->sub = ms->sub == 1, h->pkey = ms->pkey, h->pidx = ms->pidx;
    if (ms->id.b != EN_DRAGON_B && !h->restate && !early) cseq_taken(ms->id, m->from, ms->seq);   // (a restatement is no shot of its own)
    if (h->restate) { En *re = en_find(ms->id); h->epoch = re ? re->epoch : 0; atomic_fetch_add(&n_hs_rs_taken, 1); }
    memcpy(h->va, ms->va, 12), memcpy(h->vb, ms->vb, 12), memcpy(h->start, ms->start, 12), memcpy(h->bone, ms->bone, BONE_SZ), h->bone[BONE_SZ - 1] = 0;
    h->from = from, h->early = (uint8_t)early;
    h->cell = -1, h->tries = 0, h->eu_tries = 0, h->taken_ns = en_now(), h->dragon = 0, h->res_asked = 0, h->lie_tries = 0, h->stood_ns = 0, h->seen_ns = 0, h->due_ns = 0, h->seen_st = 0, h->fa_pick = 0;
    atomic_fetch_add(&n_taken, 1);
    atomic_store(&h->state, 2);
    atomic_fetch_add(&hs_rev, 1);   // (after it can be seen waiting: hs_precalc)
    return 1;
}

// 1: the vtable of one of the game's shoot requests. They are one family: each class's type check (slot 0) ends at the
// parent type main+0x186fba8 and shares slot 2, main+0x186f1e8, which only five tables hold; the one left out here,
// main+0x361e9f8, is the parent's own, its methods unfilled [read, Ghidra 2026-12-18].
static int shoot_table(uint64_t vt) {
    return vt == MOD_MAIN_BASE + 0x361e9a8 || vt == MOD_MAIN_BASE + 0x3672380 || vt == MOD_MAIN_BASE + 0x3672538 || vt == MOD_MAIN_BASE + 0x3672590;
}
// The owner's request block rebuilt in q, for this game's call on record r. NULL when it is ready, else why the call is not made.
// Pointers into the block go where the block is now. What the game follows is written here or checked, never taken from
// the message (README rule 7) [read, Ghidra 2026-12-18: main+0x1bf9af8, main+0x1bfbc44, and main+0xc37960, which copies the
// parameters]:
//   - the parameters' header (capacity, pointer, count) and each cell's name pointer and capacity: the copy writes a 0 at
//     the pointer + the capacity - 1 of each cell. A block not laid out as known is refused (cells_at answers 0). A shoot
//     whose flags say it has no parameters gets an empty header;
//   - a prepare's Q+8, the track bone's name, read whatever it holds: this game's text of it, kept for record r (bone_text);
//   - a shoot's Q+0, its vtable, called at +0 and +0x30: refused unless it is one of the game's own (shoot_table);
//   - the text cells: texts_foreign.
// Cell types 6, 9, 0xd, 0xe and 0x14 hold eight bytes not known to be an address or not: passed on as they are.
static const char *block_here(const Shot *h, uint8_t *q, uint64_t r, int *co_out) {
    *co_out = 0;
    if (h->q_addr < 0x10000 || h->q_addr >> 47 || (h->q_addr & 7)) return "its block stood at no possible address";
    int hdr = h->kind == 2 ? 8 : 0x18, co = cells_at(h->q, h->q_addr, h->kind), rd = params_read(h);
    if (!co && rd) return "its block is not laid out as known";
    memcpy(q, h->q, Q_SZ);
    uint64_t here = (uint64_t)(uintptr_t)q;
    for (int k = 0; k + 8 <= Q_SZ; k += 8) {
        uint64_t v;
        memcpy(&v, q + k, 8);
        if (v >= h->q_addr && v < h->q_addr + Q_SZ) v = v - h->q_addr + here, memcpy(q + k, &v, 8);
    }
    uint32_t cap = 0x20, ncap = 0x80;
    int32_t cnt = 0;
    uint64_t cells = here + (uint64_t)hdr + 0x18;
    if (co) memcpy(&cnt, h->q + hdr + 0x10, 4);   // (0 to 32: cells_at)
    memcpy(q + hdr, &cap, 4), memcpy(q + hdr + 8, &cells, 8), memcpy(q + hdr + 0x10, &cnt, 4);
    for (int k = 0; k < cnt; k++) {
        uint8_t *cell = q + co + k * 0xc8;
        uint64_t tp = (uint64_t)(uintptr_t)(cell + 0x14);
        memcpy(cell + 8, &tp, 8), memcpy(cell + 0x10, &ncap, 4), cell[0x14 + 0x7f] = 0;
    }
    if (texts_foreign(q, here, co) >= 0) return "a text cell points into its owner's memory";
    if (h->kind == 2) {
        uint64_t vt;
        memcpy(&vt, q, 8);
        if (!shoot_table(vt)) return "its block is none of the game's shoot requests";
    } else {   // (last: only a block that is made takes a row for its bone's name)
        uint64_t bone = (uint64_t)(uintptr_t)bone_text(h->bone, r, h->from);
        memcpy(q + 8, &bone, 8);
    }
    *co_out = co;
    return NULL;
}
// ---- A copy's projectile left lying (survey's beh-live-bow Bokoblin, 2026-11-26) ---------------------------------------
// The game's prepare (main+0x1bf9af8) wakes its record's projectile at the hand only when that actor is asleep (state 3
// or 6: main+0x2ae6b74, then main+0x2ba758(actor, pose, 5)); an awake one is left where it is and the record is marked
// prepared all the same (answer 1) [read]. A shot's flight can end differently in the two games: an arrow that strikes a
// Link sleeps at once in that Link's game and flies on past its stand-in in the other, to lie in the ground awake. When
// the owner prepares that record again, its own projectile is asleep and wakes in the hand, while the copy's still lies:
// in that run game A ran the Bokoblin, shot record 669e0164/6 at 137779.5 (B's Link was struck in B, its arrow asleep
// there), gave the Bokoblin to B at 788.6, and at B's prepare of /6 (801.3) A's copy prepared an arrow 40.1 m off ("bone
// follow ... bone index -1"), which A's replayed shoot at 804.0 launched from where it lay ("shot-aim ... its start 39.69
// m from its owner's"). So before the copy's prepare, a record's projectile that is awake, not prepared (+0xdf not 1), no
// enemy's part (those the relation keys have their own sleep and wake: coop_enemy_copy.c part_sleep_follow) and more
// than LIE_M from its shooter (one in hand is 1.5 m from its root) is put to sleep for the reason the prepare wakes, 5
// (main+0x55251c(actor, 5): a request, made at the actor's next steps), and the prepare waits for it to read asleep, up
// to LIE_WAIT frames, then is made as before. The lying arrow goes from the copy's game, as its owner's went from its.
// A record shot and not back (+0xdf 2) however near: a Construct's copy's rock lay 3.5 m from it, was prepared there and
// thrown from the ground while its owner's was in the hand (build/rune2-1201/Zonau_Robot_S, A 39291.72 at 3625.15 1295.78
// -520.06, B's 39291.65 at 3621.75 1297.17 -521.03). Counted. The sleep lasts a frame, shorter than the checker's look at
// pooled actors, so it is told to the census (coop_census_slept) and the prepare's wake is recorded as the owner's is.
#define LIE_M 5.0f
#define LIE_WAIT 10
static _Atomic uint32_t n_lie_slept, n_lie_late;
static int lie_sleep(Cpu *c, uint64_t shooter, uint64_t r, Shot *h) {   // 1: wait a frame
    uint64_t rp = rec_proj(r);
    int32_t st = 0;
    if (!rp || !coop_rd(rp + COOP_ACTOR_STATE, &st, 4)) return 0;
    if (COOP_STATE_ASLEEP(st)) {
        if (h->lie_tries) {
            float lay[3];   // (asleep a frame or so before the prepare wakes it: the census' look would miss it, coop_check.c coop_census_slept)
            if (coop_rd(rp + COOP_ACTOR_POS, lay, 12)) coop_census_slept(rp, lay);
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: en: shot: the copy's %08x/%d: its lying projectile %llx asleep after %u frames: prepared at the hand", h->key, h->idx, (unsigned long long)rp, h->lie_tries);
        }
        return 0;
    }
    if (st < 2 || st > 5) return 0;
    uint8_t rs = 0;
    if (!coop_rd(r + 0xdf, &rs, 1) || rs == 1 || coop_enemy_rel_key(rp)) return 0;
    float a[3], b[3];
    if (!shooter || !coop_rd(rp + COOP_ACTOR_POS, a, 12) || !coop_rd(shooter + COOP_ACTOR_POS, b, 12)) return 0;
    float d = coop_dist3(a, b);
    if (!(d > LIE_M) && rs != 2) return 0;   // (rs 2: shot and not back yet, so never the one in the hand)
    if (h->lie_tries >= LIE_WAIT) {
        uint32_t n = atomic_fetch_add(&n_lie_late, 1) + 1;
        if (n <= 20) rt_log("coop: en: shot: the copy's %08x/%d: its lying projectile %llx still awake (state %d) %u frames after its sleep was asked: prepared as it is (%u so far)", h->key, h->idx, (unsigned long long)rp, st, h->lie_tries, n);
        return 0;
    }
    if (!h->lie_tries++) {
        coop_guest_call(c, MOD_MAIN_BASE + 0x55251c, rp, 5, 0, 0);
        uint32_t n = atomic_fetch_add(&n_lie_slept, 1) + 1;
        char pn[40];
        if (n <= 40 || !(n % 200)) rt_log("coop: en: shot: the copy's %08x/%d: its record's %s %llx lies awake (state %d, record state %u) %.1f m from its shooter: put to sleep for its prepare (%u so far)", h->key, h->idx,
                                         coop_actor_name(rp, pn, sizeof pn), (unsigned long long)rp, st, rs, d, n);
    }
    return 1;
}

// ---- A dropped shoot ends its hold (build/survey-2026-12-18/Giant_Bone, the Stalnox's chin) -----------------------------
// A shoot the copy does not make (due while its world stood, over a second past due, or its block refused by block_here:
// en_shot_phase0 and en_shot_precalc) left its record as its prepare had: state +0xdf 1, its projectile held at its
// shooter's bone for good,
// while its owner's flew, landed and went to sleep. There game B stood from about 12661.7 to 12668.0 as game A's Stalnox
// threw its chin (90b932f4/0, number 11, shot at 12662.22); B dropped the shoot at 12663.5; the chin, a part the
// relation keys, was placed at its owner's place by the copy's state while B stood, pulled back to the hand by its bone
// follow when B ran again (12668.00), and put to sleep there as its owner's slept (12668.10), 10.75 m from it for the
// rest of the record. So the record's prepared shot is put to sleep by the game's one-shot sleep, main+0x1bfa698(S, name
// hash, index), as en_shot_end_held's is: nothing flies late (the shot is still not made), and the projectile leaves the
// hand. A part asleep here while its owner's is awake is woken a second on and shown at its owner's place
// (coop_enemy_copy.c part_wake_follow); an arrow or a rock goes back to its pool. Only for a shoot of the enemy's own
// Shooter or of a held thing's (not a fused fruit's, not a projectile's own), on a record prepared here, and only for a
// shoot stated by the game that runs the enemy now (a shoot of an earlier owner's could name a record its new owner has
// prepared since: the review of dfb64c17). Its own prepare still waiting goes with it (a prepare is kept 3 s through a
// stand, a shoot 1 s: made after the shoot's drop it would hold the projectile again; the same review). Counted.
static _Atomic uint32_t n_unhold, n_unhold_prep;
static void drop_unhold(Cpu *c, uint64_t actor, EnCell *m, Shot *h) {
    if (h->kind != 2) return;
    for (int k = 0; k < SHOT_N; k++) {   // (its record's prepares its sender stated before it, not yet made here: not made at all; another game's numbers are its own)
        Shot *p = &shots[k];
        int st = atomic_load_explicit(&p->state, memory_order_acquire);
        if (p == h || (st != 2 && st != 3) || p->actor || p->own || p->from != h->from || p->kind != 1 || !enid_eq(p->id, h->id) || p->key != h->key || p->idx != h->idx || p->via != h->via ||
            p->sub != h->sub || (h->sub && (p->pkey != h->pkey || p->pidx != h->pidx)) || (int16_t)(p->seq - h->seq) >= 0)
            continue;
        if (atomic_compare_exchange_strong(&p->state, &st, 0)) atomic_fetch_add(&n_unhold_prep, 1);
    }
    if (h->sub || (h->via & 0x80) || h->id.b == EN_DRAGON_B) return;
    int16_t ei = atomic_load(&m->en);
    if (ei < 0 || !en_tab[ei].used || !enid_eq(en_tab[ei].id, h->id) || !h->from || h->from != en_peer_id(en_tab[ei].owner)) return;
    uint64_t of = via_actor(actor, h->via), s = of ? coop_rd_ptr(coop_actor_comps(of) + 0x448) : 0, r = s ? rec_at(s, h->key, h->idx) : 0;
    uint8_t rs = 0;
    if (!r || !coop_rd(r + 0xdf, &rs, 1) || rs != 1) return;
    uint64_t x[31], sp = c->sp, pc = c->pc;
    memcpy(x, c->x, sizeof x);
    int was = tl_replay;
    tl_replay = 1;   // (this file's own sleep, as the replay's: en_shs_hook lets it through on a copy)
    coop_guest_call(c, MOD_MAIN_BASE + 0x1bfa698, s, (uint64_t)h->key, (uint64_t)(uint32_t)h->idx, 0);
    tl_replay = was;
    memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
    uint8_t after = 0;
    coop_rd(r + 0xdf, &after, 1);
    uint32_t n = atomic_fetch_add(&n_unhold, 1) + 1;
    if (n <= 20 || coop_debug())
        rt_log("coop: en: shot: the copy %llx's dropped shoot of %08x/%d: its prepared projectile %llx put to sleep, record state 1 -> %u (enemy %016llx, number %u; %u so far, %u prepares not made with them)", (unsigned long long)actor, h->key, h->idx,
               (unsigned long long)rec_proj(r), after, (unsigned long long)h->id.a, (unsigned)h->seq, n, atomic_load(&n_unhold_prep));
}

// ---- A prepare at a hand-over, made by the game that took the enemy (en_shot_phase0 says why) ---------------------------
// On the enemy's own thread, before its calc, as a copy's replay is: on a record not prepared here (+0xdf not 1) whose
// projectile is asleep (one awake is in use here: left), with its owner's request block as a copy's prepare gets it, and
// its bone kept for the record's bone follow. Not stated to the other games: its old owner's game made it itself
// (tl_replay, en_shot_hook). Made OWN_WAIT after it came, and not at all once its old owner shot that record or put it to
// sleep after it (own_ended): only a hold still on at the hand-over is made (the review of dfb64c17). The slot is claimed
// first (SHOT_MAKING), so no other thread frees it while its block is read; a sleep that comes meanwhile is found by the
// last look before the call. One that comes after the call is not made here. Its reserve child is told it was prepared,
// as every prepare's is (en_reserve_prepared). Counted: made, refused or not tried.
#define OWN_WAIT (SEC / 5)
void en_shot_owned_precalc(Cpu *c, uint64_t actor, EnCell *m) {
    int cell = en_cell(m);
    for (int i = 0; i < SHOT_N; i++) {
        Shot *h = &shots[i];
        if (atomic_load_explicit(&h->state, memory_order_acquire) != 3 || !h->own || h->cell != cell) continue;
        if (en_now() - h->taken_ns < OWN_WAIT) continue;
        int due = 3;
        if (!atomic_compare_exchange_strong(&h->state, &due, SHOT_MAKING)) continue;
        if (!h->own || h->cell != cell) { due = SHOT_MAKING, atomic_compare_exchange_strong(&h->state, &due, 3); continue; }   // (the slot was used again since the look)
        if (own_ended(h)) {
            atomic_fetch_add(&n_own_prep_not, 1);
            atomic_store(&h->state, 0);
            continue;
        }
        uint64_t of = via_actor(actor, h->via), s = of ? coop_rd_ptr(coop_actor_comps(of) + 0x448) : 0, r = s ? rec_at(s, h->key, h->idx) : 0, rp = r ? rec_proj(r) : 0;
        uint8_t rs = 0xff;
        int32_t ps = -1;
        uint64_t ret = 0;
        const char *why = !r ? "no such record here" : !coop_rd(r + 0xdf, &rs, 1) || rs == 1 ? "its record prepared here already" :
                          !rp || !coop_rd(rp + COOP_ACTOR_STATE, &ps, 4) || !COOP_STATE_ASLEEP(ps) ? "its projectile not asleep here" : NULL;
        static __thread _Alignas(16) uint8_t q[Q_SZ];
        int co = 0;
        if (!why) why = block_here(h, q, r, &co);
        if (!why && own_ended(h)) why = "its old owner ended it meanwhile";
        if (!why) {
            uint64_t x[31], sp = c->sp, pc = c->pc;
            memcpy(x, c->x, sizeof x);
            int was = tl_replay;
            tl_replay = 1;
            ret = rt_call(c, MOD_MAIN_BASE + FN_PREPARE, 4, s, r, (uint64_t)h->index_arg, (uint64_t)(uintptr_t)q);
            tl_replay = was;
            memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
            if (ret & 1) { uint64_t pref = coop_rd_ptr(r + 0x28); en_reserve_prepared(pref ? coop_rd_ptr(pref + 0x40) : 0); }   // (its child woken for its next use)
            if ((ret & 1) && h->bone[0]) bf_add(rec_proj(r), coop_rd_ptr(s + 0x18), 0, h->bone);
            if ((ret & 1) && !h->via) hc_keep(h, actor, 0);   // (this game runs it: stated again while it holds it, "A copy's held projectiles in step")
            if (!(ret & 1)) why = "the call refused";
        }
        uint32_t n = atomic_fetch_add(why ? &n_own_prep_not : &n_own_prep, 1) + 1;
        if (n <= 20 || coop_debug())
            rt_log("coop: en: shot: %llx (run here) prepares its old owner's %08x/%d, made by player %d as it let it go: %s (enemy %016llx, number %u; %u made, %u not)", (unsigned long long)actor, h->key, h->idx, h->from,
                   why ? why : "made", (unsigned long long)h->id.a, (unsigned)h->seq, atomic_load(&n_own_prep), atomic_load(&n_own_prep_not));
        atomic_store(&h->state, 0);
    }
}

// ---- The copy's own thread: the stated call on its own record ---------------------------------------------------------------
void en_shot_precalc(Cpu *c, uint64_t actor, EnCell *m) {
    int cell = en_cell(m);
    tl_replay = 1;   // (its calls are its owner's, replayed: en_shot_copy_hook lets them through)
    // In its owner's order: the due shots of this copy by their number, lowest first, each once a frame (one still being
    // tried stays due and is passed over until the next). Before, all its prepares went before all its shoots, each by
    // its slot: a frame with shoot 5, a sleep after it and prepare 6 was made as prepare 6, shoot 5, the sleep (the lead's
    // review of c5f1b5648).
    uint8_t seen[SHOT_N] = {0};
    for (;;) {
            int i = -1;
            for (int k = 0; k < SHOT_N; k++) {
                if (seen[k] || atomic_load_explicit(&shots[k].state, memory_order_acquire) != 3 || shots[k].cell != cell || shots[k].own) continue;
                int16_t d = i < 0 ? -1 : (int16_t)(shots[k].seq - shots[i].seq);
                if (d < 0 || (d == 0 && shots[k].kind < shots[i].kind)) i = k;
            }
            if (i < 0) break;
            seen[i] = 1;
            Shot *h = &shots[i];
            if (h->end_hold) {   // (dropped by phase 0 as due while the world stood: its hold ended, drop_unhold)
                drop_unhold(c, actor, m, h);
                atomic_store(&h->state, 0);
                continue;
            }
            // A shot due while the world stands. A game in a menu or a load (its clock and its Link still) still runs its
            // copies' pre-calcs, but not its projectiles: a copy's prepare then answered 1 and its projectile stayed asleep
            // at its shooter's root, and its shoot moved nothing (build/nb-water: B's copy of A's first water spit,
            // 148722.4, B's world standing from 148721.2 to 148723.5 after a put, the spit asleep for good;
            // beh-night-lizalfos-one-hand-low: A's copy of B's first spit, 146926.1, woke 1.2 s late as A's world ran
            // again). So it waits here while the world stands. Phase 0 drops and names one that waited out most of its
            // time in the stand while the world still stands: a shoot once over a second old (the most a due shot is ever
            // late: its "a second late at most"), its owner's shot long over, as a copy's place is set to its owner's now
            // and not walked through what it missed; a prepare only past the 3 s any due shot is kept, else made late
            // when the world runs: its record's projectile is held from then as its owner's is, and its owner's sleep
            // after the shot puts it away (beh-moblin-two-hand: a bow's prepare 1.7 s old and its shoot 0.5 s old as
            // game A ran again; dropping the prepare would have left the fresh shoot nothing to shoot). Its line names
            // it for tools/coop/shot_replay.py, which takes it only where its game's own record shows the stand.
            if (coop_runs_for_ms() < 0) continue;
            if (h->restate && !restate_due(actor, m, h, i)) { atomic_store(&h->state, 0); continue; }   // ("A copy's held projectiles in step")
            // (and a shoot over a second past due is never made, in a world that ran or one that stood: its owner's shot
            // long over. Named as a stand's only where the world stood for most of its wait, its last interval included;
            // else it is a miss, said so. The lead's review of f01c4375a: one that waited 1.5 s in a running world, then
            // a menu, fired 2.5 s late)
            if (h->kind == 2 && h->due_ns && en_now() - h->due_ns > SEC) {
                uint64_t wait = en_now() - h->taken_ns;
                int by_stand = h->stood_ns * 2 > wait;
                if (by_stand) atomic_fetch_add(&n_stood_drop, 1);
                else atomic_fetch_add(&n_late_drop, 1);
                if (coop_debug() || atomic_load(&n_stood_drop) + atomic_load(&n_late_drop) <= 24) {
                    if (by_stand)
                        rt_log("coop: en: shot: the copy %llx's shoot of %08x/%d dropped: due while this game's world stood, %.2f s of its %.2f s wait, the world running again for %.2f s (enemy %016llx, number %u, pc %.3f)",
                               (unsigned long long)actor, h->key, h->idx, (double)h->stood_ns / 1e9, (double)wait / 1e9, coop_runs_for_ms() / 1e3, (unsigned long long)h->id.a, (unsigned)h->seq, coop_sess_frame_pc_ns() / 1e9);
                    else
                        rt_log("coop: en: shot: the copy %llx's shoot of %08x/%d not made: %.2f s past due, a miss (%.2f s of its %.2f s wait in a stand) (enemy %016llx, number %u, pc %.3f)",
                               (unsigned long long)actor, h->key, h->idx, (double)(en_now() - h->due_ns) / 1e9, (double)h->stood_ns / 1e9, (double)wait / 1e9, (unsigned long long)h->id.a, (unsigned)h->seq, coop_sess_frame_pc_ns() / 1e9);
                }
                drop_unhold(c, actor, m, h);
                atomic_store(&h->state, 0);
                continue;
            }
            if (h->kind == 2) {   // (a shoot waits for an earlier prepare of its record that is still being tried)
                int waits = 0;
                for (int k = 0; k < SHOT_N; k++) waits |= k != i && atomic_load_explicit(&shots[k].state, memory_order_relaxed) == 3 && shots[k].cell == cell && !shots[k].own && shots[k].kind == 1 && shots[k].key == h->key && shots[k].idx == h->idx &&
                                 shots[k].via == h->via && shots[k].sub == h->sub && (!h->sub || (shots[k].pkey == h->pkey && shots[k].pidx == h->pidx)) && (int16_t)(shots[k].seq - h->seq) < 0;
                if (waits) continue;
            }
            if (h->id.b != EN_DRAGON_B && shs_make(c, actor, m, h)) atomic_fetch_add(&n_shs_passed, 1);   // (its owner's sleeps before this shot first: "A shot's number")
            if (h->kind == 1) copy_prep_frame[cell] = coop_sess_frame_no();
            if (!h->restate) shs_own_over(cell);   // (its owner's shot: a refused sleep of its own before it is not made later)
            uint64_t of = via_actor(actor, h->via), s = of ? coop_rd_ptr(coop_actor_comps(of) + 0x448) : 0;
            if (h->sub) {   // (a projectile's own shot: on this game's projectile of the parent record, while it is awake)
                uint64_t pj = s ? rec_proj(rec_at(s, h->pkey, h->pidx)) : 0;
                s = pj && coop_actor_live(pj) ? coop_rd_ptr(coop_actor_comps(pj) + 0x448) : 0;
                if (!s) {   // (its parent's prepare or shoot still to be made here: it waits for it, up to 150 frames)
                    int waits = 0;
                    for (int k = 0; k < SHOT_N && !waits; k++) {
                        int st = atomic_load_explicit(&shots[k].state, memory_order_relaxed);
                        waits = k != i && (st == 2 || st == 3) && !shots[k].actor && !shots[k].sub && enid_eq(shots[k].id, h->id) && shots[k].via == h->via && shots[k].key == h->pkey && shots[k].idx == h->pidx;
                    }
                    if (waits && h->tries++ < 150) continue;
                    atomic_fetch_add(&n_sub_noproj, 1);
                }
            }
            uint64_t r = s ? rec_at(s, h->key, h->idx) : 0;
            int fa_k = -1;   // (fruit_of_arrow's row, used up once this shoot is made)
            if ((h->via & 0x80) && !h->sub) {   // (a fused fruit's own shot: on the fruit of the copy's arrow in flight, its prepare and its shoot alike: fruit_of_arrow)
                uint64_t fa = fruit_of_arrow(actor, h->key, h->idx, &fa_k, h->fa_pick);
                if (fa) h->fa_pick = fa;
                if (fa && fa != of) {
                    int had = r != 0;
                    uint64_t was = of;
                    s = coop_rd_ptr(coop_actor_comps(fa) + 0x448), r = rec_at(s, h->key, h->idx), of = fa;   // (of: the shooter lie_sleep measures from)
                    if (atomic_fetch_add(&n_fruit_arrow, 1) < 20)
                        rt_log("coop: en: shot: the copy %llx's %s of %08x/%d (fused, slot %d): made on its arrow's fruit %llx, not its slot's %llx (%s)", (unsigned long long)actor, h->kind == 2 ? "shoot" : "prepare",
                               h->key, h->idx, (h->via & 0x7f) - 1, (unsigned long long)fa, (unsigned long long)was, had ? "which has the record" : "no such record there");
                }
            }
            static __thread _Alignas(16) uint8_t q[Q_SZ];
            static __thread _Alignas(16) float va[4], vb[4];
            uint64_t ret = 0;
            if (r) {
                {   // (the record's projectile is this copy's from now, for whoever asks: coop_enemy_shot_mirror)
                    uint64_t pref = coop_rd_ptr(r + 0x28);
                    en_held_add(pref ? coop_rd_ptr(pref + 0x40) : 0, actor);
                }
                uint64_t here = (uint64_t)(uintptr_t)q;
                int co = 0;
                {   // (a block this game's call could crash on: not made)
                    const char *bad = block_here(h, q, r, &co);
                    if (bad) {
                        static _Atomic int said;
                        if (atomic_fetch_add(&said, 1) < 10)
                            rt_log("coop: en: shot: the copy %llx's %s of %08x/%d: %s: not made", (unsigned long long)actor, h->kind == 2 ? "shoot" : "prepare", h->key, h->idx, bad);
                        atomic_fetch_add(h->restate ? &n_hs_rs_other : &n_miss, 1);
                        drop_unhold(c, actor, m, h);   // (a shoot: what its prepare holds is let go, as a dropped one's is)
                        atomic_store(&h->state, 0);
                        continue;
                    }
                }
                memcpy(va, h->va, 12), memcpy(vb, h->vb, 12);
                uint64_t x[31], sp = c->sp, pc = c->pc;
                memcpy(x, c->x, sizeof x);
                if (h->kind == 1 && !h->sub && lie_sleep(c, of, r, h)) { memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc; continue; }   // (its record's projectile left lying: above)
                char att[48] = "-";
                int b33 = -1;
                if (h->kind == 2 && !h->via && !h->sub) { char nm[48]; eu_ready(actor, nm, sizeof nm, &b33); fruit_noted(m, h->key, h->idx, att, sizeof att); }   // (the fruit its own EU prepare woke for this record)
                int eu_done = 0;
                if (h->kind == 1 && h->fruit && !h->via && !h->sub) {   // (its owner's woke a fruit: the equipment user's own prepare, which wakes the copy's)
                    int w = eu_prep_copy(c, actor, m, s, h, &ret);
                    if (w == 2) { memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc; continue; }   // (a record of the key still prepared: tried again next frame)
                    eu_done = w == 1;
                    if (!eu_done) atomic_fetch_add(&n_eu_bare, 1);
                }
                if (eu_done) {}
                else if (h->kind == 1) {
                    uint64_t pj = h->sub ? coop_rd_ptr(s + 0x18) : 0;
                    if (h->sub) rain_before(c, pj, s, h->key, cell, h->ns);   // ("A copy's beam rains nothing of its own")
                    ret = rt_call(c, MOD_MAIN_BASE + FN_PREPARE, 4, s, r, (uint64_t)h->index_arg, here);
                    if (h->sub && (ret & 1)) rain_after(c, pj, q, co);
                }
                else {   // (the target first, as the game's shoot at a target assigns it before its shoot: rec_target's notes)
                    int tg = tgt_give(c, r, h->tgt, h->tries >= TGT_WAIT);
                    if (tg < 0) {   // (the player's actor is not here yet: the shoot waits a frame for it)
                        if (!h->tries++) atomic_fetch_add(&n_tgt_waited, 1);
                        memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
                        continue;
                    }
                    {   // A shoot whose record has no projectile here: made on request first, as a refused prepare's is
                        // (below). Some shots are shot with no prepare: an Ice Lizalfos's breath shoots its ice balls
                        // record by record (785be7ce/0 to /5), and the owner's graph asks main+0x1bfd6a8 for more balls,
                        // which a copy's never does. A record past the balls the copy's pool had made shot nothing, and
                        // the ball showed in the owner's game only (5 Lizalfos_IceBall and 6 ExpandIceField woken in
                        // one game in survey-builder's move tour, build/moves-b2). Asked once, then tried up to 30 frames.
                        // Only for a shoot its owner made with no prepare (h->bare: the owner's record was not prepared
                        // before it): a prepared shot's projectile came by its prepare, and its shoot is not held back.
                        // (asked as "A copy's pool in step": grown to its owner's count, at least to this record, never past it)
                        uint64_t pj = rec_proj(r);
                        int32_t ps = 0;
                        if (h->bare && !(pj && coop_rd(pj + COOP_ACTOR_STATE, &ps, 4) && COOP_STATE_LIVE(ps)) && h->eu_tries < 30) {
                            int w = h->want > h->idx ? h->want : h->idx + 1;
                            if (slot_grow(c, s, h->key, w, 0, actor)) atomic_fetch_add(&n_shoot_req, 1);
                            h->eu_tries++;
                            memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
                            continue;
                        }
                        if (h->bare && h->eu_tries) atomic_fetch_add(pj && COOP_STATE_LIVE(ps) ? &n_shoot_req_ok : &n_shoot_req_none, 1);
                    }
                    if (!h->sub) bind_fix(c, r, h->key, coop_rd_ptr(s + 0x18));   // ("A copy's held arrow found at its bone before its shoot")
                    if (!h->sub) held_clear(c, r);   // ("A held throw leaves its hand still")
                    ret = rt_call(c, MOD_MAIN_BASE + FN_SHOOT, 6, s, r, here, (uint64_t)(uintptr_t)va, (uint64_t)h->flag, (uint64_t)(uintptr_t)vb);
                    if (!h->sub) start_give(c, r, h->start);   // ("Where a held throw starts")
                    if (fa_k >= 0) atomic_store(&fr_used[fa_k], 1);   // (its fruit's shot made: fruit_of_arrow passes it over from now)
                }
                if (h->kind == 1 && (ret & 1)) tgt_give(c, r, h->tgt, 1);   // (after the prepare, which filled it from the copy's own list)
                // A record keeps its projectile for good (its link at R+0x20, which the prepare wakes, and by which the
                // relation keys a reserve: coop_enemy_rel.c walk_shooter, the record's index its index), so the copy's
                // prepare of its owner's record wakes the same reserve, by its relation key, while the copy's Shooter
                // has the records its owner's has. A record the copy's game made more of than its owner's did breaks
                // that for every pooled shot after it, so one is asked for only when the record has no live projectile
                // of its own, for an enemy's part (res_cnt: bound, made, refused).
                uint64_t rp = h->kind == 1 ? rec_proj(r) : 0;
                int32_t rps = 0;
                // (an enemy's part the relation keys: a Stalnox's bones, a Talus's arms. Arrows, rocks and bullets are no
                // relation's, and are asked for as before: an arrow left lying stays its record's while its owner's
                // graph asks for the next)
                int bound = rp && coop_rd(rp + COOP_ACTOR_STATE, &rps, 4) && COOP_STATE_LIVE(rps) && coop_enemy_rel_key(rp);   // (rps: the log line below)
                if (h->kind == 1 && (ret & 1)) atomic_fetch_add(h->tries && !h->res_asked ? &n_res_late : &n_res_bound, 1);
                if (h->kind == 1 && !(ret & 1) && h->tries < 150) {
                    // Refused: the record's projectile is not there to wake. Arrows and thrown things are made on request
                    // (main+0x1bfd6a8, which an archer's graph asks all the time and a copy's never): the copy's slot is
                    // grown to its owner's count ("A copy's pool in step"), at least to this record, and the prepare is
                    // tried again for up to 150 frames (the first arrow of a copy came after more than 45). Tried on every
                    // try, not only the first (the lead's review): a part that dies while the prepare waits leaves the
                    // slot as it is, and a grow already made is not made again. Never past the owner's count: the old ask
                    // (n 0xff, the slot to its capacity) made a fourth Rib its owner never had (build/moves-ribs1, game A).
                    h->tries++;
                    if (!bound && slot_grow(c, s, h->key, h->want > h->idx ? h->want : h->idx + 1, 0, actor)) h->res_asked = 1, atomic_fetch_add(&n_res_made, 1);
                    memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
                    continue;
                }
                if (h->kind == 1 && !(ret & 1)) {   // (given up: its own projectile never woke)
                    uint32_t sm = 0;
                    if (bound) coop_rd(rp + 0x28, &sm, 4);
                    atomic_fetch_add(bound ? &n_res_refused : &n_res_none, 1);
                    static _Atomic int said_rr;
                    char pn[40] = "";
                    if (atomic_fetch_add(&said_rr, 1) < 20)
                        rt_log("coop: en: shot: the copy %llx's prepare of %08x/%d refused for %d frames: %s %s %llx, state %d, sleep reasons %03x", (unsigned long long)actor, h->key, h->idx, h->tries,
                               bound ? "its record's own projectile" : "no projectile of its record, its slot grown to its owner's count:", bound ? coop_actor_name(rp, pn, sizeof pn) : "-", (unsigned long long)rp, rps, sm & 0x7ff);
                }
                memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
                if (h->kind == 2 && !h->via && !h->sub) arrow_say(m, h->key, h->idx, 1, att, b33), fruit_flies(actor);
                if (h->sub) atomic_fetch_add(&n_sub_done, 1);
                if (h->kind == 2) watch_add(r, h->key, 1), jw_add(actor, r, h->key, h->idx, 1, h->seq);
                if (h->kind == 1 && (ret & 1)) { uint64_t pref = coop_rd_ptr(r + 0x28); en_reserve_prepared(pref ? coop_rd_ptr(pref + 0x40) : 0); }   // (its child woken for its next use)
                if (h->kind == 1 && (ret & 1) && h->bone[0]) bf_add(rec_proj(r), coop_rd_ptr(s + 0x18), 1, h->bone);   // ("A held shot's bone follow")
                if (h->kind == 1 && (ret & 1) && !h->sub && !h->via) hc_keep(h, actor, 0);   // (kept: stated again should this game run the enemy)
                if (h->restate) {
                    uint32_t n = (ret & 1) ? atomic_fetch_add(&n_hs_rs_made, 1) + 1 : 0;
                    char pn[40];
                    if ((ret & 1) && (n <= 20 || coop_debug()))
                        rt_log("coop: en: shot: held: the copy %llx holds %08x/%d as its owner does, by its owner's prepare stated again: %s %llx (enemy %016llx, number %u; %u so far)", (unsigned long long)actor, h->key, h->idx,
                               coop_actor_name(rec_proj(r), pn, sizeof pn), (unsigned long long)rec_proj(r), (unsigned long long)h->id.a, (unsigned)h->seq, n);
                    atomic_store(&h->state, 0);
                    continue;
                }
                atomic_fetch_add(&n_done, 1);
            } else atomic_fetch_add(&n_miss, 1);
            if (r && atomic_load(&n_done) <= 16) {
                float rv[12] = {0};
                uint8_t rb[8] = {0};
                coop_rd(r + 0x7c, rv, sizeof rv), coop_rd(r + 0xd8, rb, 8);
                rt_log("coop: en: shot: the copy's %s: given %.2f %.2f %.2f flag %u target %.2f %.2f %.2f; record +0x7c: %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f; +0xd8: %02x %02x %02x %02x %02x %02x %02x %02x",
                       h->kind == 2 ? "shoot" : "prepare", h->va[0], h->va[1], h->va[2], h->flag, h->vb[0], h->vb[1], h->vb[2], rv[0], rv[1], rv[2], rv[3], rv[4], rv[5], rv[6], rv[7], rv[8], rv[9], rv[10], rv[11],
                       rb[0], rb[1], rb[2], rb[3], rb[4], rb[5], rb[6], rb[7]);
                rec_say(1, h->kind == 2 ? "shoot" : "prepare", r);
            }
            // (every one under TOTK_COOP_DEBUG, the first 12 otherwise; its enemy, number and time pair it with its owner's
            // stated line in tools/coop/shot_replay.py)
            if (coop_debug() || atomic_load(&n_done) + atomic_load(&n_miss) <= 12)
                rt_log("coop: en: shot: the copy %llx %s its projectile %08x/%d as its owner's did: %s (the call answered %llx; enemy %016llx, number %u, pc %.3f)", (unsigned long long)actor, h->kind == 2 ? "shoots" : "prepares", h->key, h->idx,
                       r ? "made" : "no such record here", (unsigned long long)ret, (unsigned long long)h->id.a, (unsigned)h->seq, coop_sess_frame_pc_ns() / 1e9);
            if (r && h->kind == 1 && atomic_load(&n_done) <= 12) rt_log("coop: en: shot: (held at the bone '%s')", h->bone);
            if (r && h->tries) rt_log("coop: en: shot: (the projectile was asked for first: %d frames)", h->tries);
            atomic_store(&h->state, 0);
        }
    tl_replay = 0;
}

// For the element sync: whether a projectile actor is a copy's (its shooter, the link at +0x70 of the projectile's
// Shootable component [[proj+0x228]+0x440], is an enemy another game runs). Such a projectile is shown here and
// decides nothing: what the owner's real one lights or freezes is stated by the game that runs the enemy.
int coop_enemy_shot_mirror(uint64_t proj) {
    // (first by the set of ready projectiles: one a copy's rod shoots by itself has no shooter link at all)
    {
        uint64_t h0 = coop_enemy_holder(proj);
        static _Atomic int said0;
        char pn[40] = "";
        if (h0 && atomic_fetch_add(&said0, 1) < 6) rt_log("coop: en: shot: mirror asked of %s (%llx): it is a ready projectile of %llx (role %d)", coop_actor_name(proj, pn, sizeof pn), (unsigned long long)proj, (unsigned long long)h0, coop_enemy_role(h0));
        if (h0) return coop_enemy_role(h0) == 2;
    }
    uint64_t sc = proj > 0x10000 ? coop_rd_ptr(coop_actor_comps(proj) + 0x440) : 0, ref = sc ? coop_rd_ptr(sc + 0x78) : 0, shooter = ref ? coop_rd_ptr(ref + 0x40) : 0;
    // (the shooter can be what the enemy holds: a fire rod's flame is shot by the ruby fused to the rod)
    {   // (test) the first shooters asked about that are no enemy: who they are and whether a holder is known
        static _Atomic int said;
        char pn[40] = "", sn[40] = "";
        if (atomic_fetch_add(&said, 1) < 8)
            rt_log("coop: en: shot: mirror asked of %s (%llx): its shooter %llx %s, holder %llx", coop_actor_name(proj, pn, sizeof pn), (unsigned long long)proj, (unsigned long long)shooter, coop_actor_name(shooter, sn, sizeof sn), (unsigned long long)coop_enemy_holder(shooter));
    }
    if (shooter && !coop_enemy_role(shooter)) { uint64_t h = coop_enemy_holder(shooter); if (h) shooter = h; }
    return shooter && coop_enemy_role(shooter) == 2;
}

// ---- A Shooter put to sleep (docs/coop/enemy-sync.md B.36; research R19, the shooter-state nodes) -----------------------
// Besides prepare and shoot, the nodes of an enemy's graph put its Shooter's shots to sleep: a prepared arrow put away
// when an archer gives up its shot (OneShotEquipmentUserCancelShooter, OneShotShooterRequestSleep, the "drop prepared"
// nodes when the shot is no longer in the hand), all shots of a name (main+0x1bfa4e0), every prepared one
// (main+0x1bfa87c). A copy's graph does not run, so the shot its copy prepared from its owner's request stayed nocked.
// The three entries take the Shooter and plain numbers (main+0x1bfa698(S, name hash, index), main+0x1bfa4e0(S, name
// hash, force), main+0x1bfa87c(S)), so the game that runs the enemy tells each call and the copy's game makes it on
// its own Shooter before the copy's calc.
// In its owner's order: each sleep carries its owner's frame time, as a shot does, and the copy makes it once it shows
// that owner at that time, and after every shot of the same enemy stated as made no later (shots go before sleeps in the
// copy's frame: coop_enemy_copy.c, en_shot_precalc then en_shs_precalc). Before, a sleep went out at once and was made on
// arrival, while the prepare before it was stated a phase later and made when due: the copy put the Shooter to sleep
// and then prepared, so its last prepared projectile stayed awake. A Lynel's fire breath prepares a LynelFlame and puts
// the Shooter to sleep again (main+0x1bfa87c) while it charges: the copy's game showed 5 flames woken that its owner's
// never did (survey-builder's Lynel move tour, build/moves-lynel2).
#define SHSQ 16
static struct { _Atomic int cell; uint32_t fn, a1, a2; uint8_t via; uint32_t frame; int64_t ns; Enid id; int owner; uint64_t from; uint16_t seq; } shsq[SHSQ];   // cell + 1; 0 free, -1 being filled
// A copy's own sleep of all its Shooter's shots. The sleep (main+0x1bfa87c) is also
// called by two AI nodes' leave functions (main+0x2560878, main+0x2379fb0, each through a table [read: their only
// callers]), so a copy whose own node ends puts its Shooter to sleep in its own game, out of its owner's order: its
// owner's own sleep comes by the replay above. A Lynel's last flame on its copy was put to sleep, woken by the owner's
// prepare before its own sleep, and put to sleep again (LynelFlame woken once in game B only, the copy's game,
// net-builder's build/moves-net10). Refused there as its own prepares and shoots are (en_shot_copy_hook), the first
// callers logged by their return address; a projectile's own Shooter is let be. Only main+0x1bfa87c, the one read as
// the cause: the record sleeps (main+0x1bfa698, main+0x1bfa4e0) are let through, among them en_shot_end_held's, which
// ends a held beam in the game that has just become its copy (the King Gleeok's beams stuck on, the tester's play; the
// lead's review of f05ae750c: the first form refused all three). A refused sleep that no owner's sleep or shot of
// that enemy follows within 2 s is made after all (en_shs_precalc): a lost or dropped statement leaves no Shooter awake
// for good. Counted: refused, of a projectile's own let be, made late, overtaken by the owner's.
static struct { uint64_t s; uint32_t frame; } shs_own_held[EN_MAP_N];   // (a copy's refused sleep-all, by its cell: its Shooter, the frame)
static void shs_own_over(int cell) {   // (an owner's sleep or shot of this enemy came: the refused one is not made)
    if (cell >= 0 && cell < EN_MAP_N && shs_own_held[cell].s) shs_own_held[cell].s = 0, atomic_fetch_add(&n_copy_shs_over, 1);
}
static int shs_copy_own(Cpu *c, uint64_t off, EnCell *m, uint64_t shooter) {
    if (tl_replay || off != 0x1bfa87c) return 0;
    uint64_t actor = atomic_load(&m->actor);
    int mine = shooter == actor;
    for (int k = 0; !mine && k < EN_EQ_N; k++) mine = held_of(actor, k, 0) == shooter || held_of(actor, k, 1) == shooter;
    if (!mine) { atomic_fetch_add(&n_copy_shs_let, 1); return 0; }
    atomic_fetch_add(&n_copy_shs, 1);
    {   // (the first callers, each return address once)
        static _Atomic uint64_t seen[12];
        static _Atomic int said;
        uint64_t lr = c->x[30] - MOD_MAIN_BASE;
        int was = 0, at;
        for (int k = 0; k < 12; k++) was |= atomic_load_explicit(&seen[k], memory_order_relaxed) == lr;
        if (!was && (at = atomic_fetch_add(&said, 1)) < 12) {
            atomic_store(&seen[at], lr);
            char an[48], sn[48];
            rt_log("coop: en: shot: the copy %s %llx's own sleep (main+%#llx) on %s's Shooter, from main+%#llx: %s", coop_actor_name(actor, an, sizeof an), (unsigned long long)actor,
                   (unsigned long long)off, coop_actor_name(shooter, sn, sizeof sn), (unsigned long long)lr, "refused (its owner's comes by the replay)");
        }
    }
    {   // (held: made after all if nothing of its owner's follows in 2 s)
        int cell = en_cell(m);
        if (!shs_own_held[cell].s) shs_own_held[cell].s = c->x[0], shs_own_held[cell].frame = coop_sess_frame_no();
    }
    c->x[0] = 0;
    return 1;
}
int en_shs_hook(Cpu *c, uint64_t off) {
    uint64_t s = c->x[0], shooter = s > 0x10000 ? coop_rd_ptr(s + 0x18) : 0;
    EnCell *m = shooter > 0x10000 ? en_cell_of(shooter) : NULL;
    if (!m && shooter > 0x10000) { uint64_t h = coop_enemy_holder(shooter); m = h ? en_cell_of(h) : NULL; }
    if (m && atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY) return shs_copy_own(c, off, m, shooter);
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return 0;
    uint64_t actor = atomic_load(&m->actor);
    MShs q;
    memset(&q, 0, sizeof q);
    for (int k = 0; shooter != actor && !q.via && k < EN_EQ_N; k++) q.via = held_of(actor, k, 0) == shooter ? (uint8_t)(1 + k) : held_of(actor, k, 1) == shooter ? (uint8_t)(0x80 | (1 + k)) : 0;
    if (shooter != actor && !q.via) return 0;
    q.fn = (uint32_t)off, q.a1 = off == 0x1bfa87c ? 0 : (uint32_t)c->x[1], q.a2 = off == 0x1bfa87c ? 0 : (uint32_t)c->x[2], q.ns = (int64_t)coop_sess_frame_ns();
    coop_lock_wait(&en_lock);
    int16_t ei = atomic_load(&m->en);
    if (ei >= 0 && en_tab[ei].used) {
        q.id = en_tab[ei].id, q.seq = own_seq[en_cell(m)];   // (the last shot it made before this sleep)
        en_send_all(ENM_SHS, &q, sizeof q);
        static _Atomic int said;
        // (every one under TOTK_COOP_DEBUG, the first 30 otherwise: tools/coop/shot_replay.py pairs it with its copy's by
        // the enemy, the call and its arguments and the shot number before it, and judges it by the enemy's place)
        if (atomic_fetch_add(&said, 1) < 30 || coop_debug()) {
            float p[3] = {0};
            coop_rd(actor + COOP_ACTOR_POS, p, 12);
            rt_log("coop: en: shot: %s %016llx puts its Shooter's shots to sleep (main+%#x, %08x, %u; number %u, pc %.3f, at %.2f %.2f): told to its copies", en_tab[ei].name, (unsigned long long)en_tab[ei].id.a, q.fn, q.a1, q.a2,
                   (unsigned)q.seq, coop_sess_frame_pc_ns() / 1e9, p[0], p[2]);
        }
    }
    plat_mutex_unlock(&en_lock);
    return 0;
}
int en_shs_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_SHS) return 0;
    const MShs *q = (const MShs *)m->d;
    uint64_t me = coop_ctr_me();
    if (m->len == (int)sizeof *q && q->fn == FN_CHARGE) { charge_take(q, m); return 1; }   // (an enemy's bow charge: "An arrow's charge")
    if (m->len == (int)sizeof *q && q->fn == HS_FN) { hs_take(q, m); return 1; }   // (its Shooter's held records: "A copy's held projectiles in step")
    if (m->len != (int)sizeof *q || (q->fn != 0x1bfa698 && q->fn != 0x1bfa87c && q->fn != 0x1bfa4e0 && q->fn != 0x1bfd6a8)) return 1;
    if (q->fn == 0x1bfd6a8) {   // (a slot's records in use: kept by cell, applied by en_shs_precalc, not queued)
        if (!q->a1 || !q->a2 || q->a2 > 64) return 1;
        for (int i = 0; i < EN_N; i++) {
            if (!en_tab[i].used || !enid_eq(en_tab[i].id, q->id) || en_tab[i].owner == me || en_tab[i].cell < 0 || en_tab[i].cell >= EN_MAP_N) continue;
            if (en_tab[i].owner != m->from) { atomic_fetch_add(&n_cnt_foreign, 1); break; }   // (only the enemy's owner states its counts: README rule 7)
            int cl = en_tab[i].cell, j = -1, fr0 = -1;
            if (!enid_eq(cnt_in[cl].id, q->id)) memset(&cnt_in[cl], 0, sizeof cnt_in[cl]), cnt_in[cl].id = q->id;
            for (int k = 0; k < CNT_K && j < 0; k++) if (cnt_in[cl].key[k] == q->a1) j = k; else if (fr0 < 0 && !cnt_in[cl].key[k]) fr0 = k;
            if (j < 0) j = fr0;
            if (j < 0) { atomic_fetch_add(&n_grow_more, 1); break; }
            cnt_in[cl].want[j] = (uint8_t)q->a2, cnt_in[cl].key[j] = q->a1;
            atomic_fetch_add(&n_cnt_taken, 1);
            break;
        }
        return 1;
    }
    atomic_fetch_add(&hs_rev, 1);
    for (int k = 0; k < SHOT_N; k++) {   // (a restated prepare still waiting, through a stand, that this later sleep of the same game's ends: not made after it; marked, its copy's thread frees it)
        Shot *h = &shots[k];
        int st = atomic_load_explicit(&h->state, memory_order_acquire);
        if ((st == 2 || st == 3) && h->restate && h->from == en_peer_id(m->from) && q->ns >= h->ns && enid_eq(h->id, q->id) && q->via == h->via && (q->fn == 0x1bfa87c || (q->a1 == h->key && (q->fn == 0x1bfa4e0 || (int32_t)q->a2 == h->idx)))) atomic_store(&h->ended, 1);
    }
    own_end_put(q->id, m->from, q->fn, q->a1, (int32_t)q->a2, q->via, q->seq);   // ("A prepare at a hand-over")
    for (int k = 0; k < SHSQ; k++) {   // (one older than 240 frames was never made: its copy went; freed, as shots[] is)
        int c = atomic_load(&shsq[k].cell);
        if (c > 0 && coop_sess_frame_no() - shsq[k].frame > 240) atomic_compare_exchange_strong(&shsq[k].cell, &c, 0);
    }
    for (int i = 0; i < EN_N; i++) {
        if (!en_tab[i].used || !enid_eq(en_tab[i].id, q->id) || en_tab[i].owner == me || en_tab[i].cell < 0) continue;
        for (int k = 0; k < SHSQ; k++) {
            int z = 0;
            if (!atomic_compare_exchange_strong(&shsq[k].cell, &z, -1)) continue;
            shsq[k].fn = q->fn, shsq[k].a1 = q->a1, shsq[k].a2 = q->a2, shsq[k].via = q->via, shsq[k].frame = coop_sess_frame_no();
            shsq[k].ns = q->ns, shsq[k].id = q->id, shsq[k].owner = en_peer_id(en_tab[i].owner), shsq[k].from = m->from, shsq[k].seq = q->seq;
            atomic_store(&shsq[k].cell, en_tab[i].cell + 1);
            break;
        }
    }
    return 1;
}
// The copy's sleeps of this enemy that are due (before NULL), or only those before that shot of it (made by
// en_shot_precalc just before that shot). Answers how many of those before it are still held: that shot is made
// anyway (an arrow's first prepare is tried for up to 150 frames, and the shots after it are not held so long), counted.
static int shs_make(Cpu *c, uint64_t actor, EnCell *m, const Shot *before) {
    int cell = en_cell(m) + 1, ei = atomic_load(&m->en), held = 0;
    for (int k = 0; k < SHSQ; k++) {
        if (atomic_load_explicit(&shsq[k].cell, memory_order_acquire) != cell) continue;
        uint16_t taken = 0;
        int known = cseq_get(ei, shsq[k].id, shsq[k].from, &taken);
        int from = en_peer_id(shsq[k].from);
        // (not one before that shot: by their numbers; of two games', across a hand-over, the
        // earlier owner's sleep goes first: neither their numbers nor their clocks compare)
        if (before && (before->from == from ? !known || (int16_t)(before->seq - shsq[k].seq) <= 0 : ei < 0 || shsq[k].from == en_tab[ei].owner)) continue;
        if (coop_sess_frame_no() - shsq[k].frame < 60) {   // (in its owner's order, a second late at most)
            int id = shsq[k].owner, wait = coop_net_valid_id(id) && peer_T[id] && peer_T[id] < shsq[k].ns;
            if (wait) { atomic_fetch_add(&n_shs_waited, 1); held++; continue; }
            if (known) {   // (after the shot it names, and every one before it: "A shot's number")
                if ((int16_t)(shsq[k].seq - taken) > 0 || seq_due(shsq[k].id, from, shsq[k].seq)) { atomic_fetch_add(&n_shs_seq_waited, 1); held++; continue; }
            } else {
                if (shsq[k].seq) atomic_fetch_add(&n_shs_seq_none, 1), shsq[k].seq = 0;
                for (int i = 0; i < SHOT_N && !wait; i++) {
                    int st = atomic_load_explicit(&shots[i].state, memory_order_relaxed);
                    wait = (st == 2 || st == 3) && !shots[i].actor && shots[i].from == from && enid_eq(shots[i].id, shsq[k].id) && shots[i].ns <= shsq[k].ns;
                }
                if (wait) { atomic_fetch_add(&n_shs_waited, 1); held++; continue; }
            }
        }
        uint64_t of = via_actor(actor, shsq[k].via), s = of ? coop_rd_ptr(coop_actor_comps(of) + 0x448) : 0;
        if (s && coop_sess_frame_no() - shsq[k].frame < 120) {
            int was = tl_replay;
            tl_replay = 1;   // (its owner's sleep, replayed: en_shs_hook lets it through)
            coop_guest_call(c, MOD_MAIN_BASE + shsq[k].fn, s, shsq[k].a1, shsq[k].a2, 0);
            tl_replay = was;
            shs_own_over(cell - 1);
            if (before) atomic_fetch_add(&n_shs_before, 1);
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 30 || coop_debug())
                rt_log("coop: en: shot: the copy %llx puts its Shooter's shots to sleep as its owner's did (main+%#x, %08x, %u; enemy %016llx, number %u, pc %.3f)%s", (unsigned long long)actor, shsq[k].fn, shsq[k].a1, shsq[k].a2,
                       (unsigned long long)shsq[k].id.a, (unsigned)shsq[k].seq, coop_sess_frame_pc_ns() / 1e9, before ? ", before its next shot" : "");
        }
        atomic_store(&shsq[k].cell, 0);
    }
    return before ? held : 0;
}
void en_shs_precalc(Cpu *c, uint64_t actor, EnCell *m) {
    shs_make(c, actor, m, NULL);
    hs_precalc(c, actor, m);   // ("A copy's held projectiles in step": after its owner's shots and sleeps of the frame)
    charge_precalc(c, actor, m);   // ("An arrow's charge": after the frame's shots, which en_shot_precalc made)
    {   // (its owner's stated slot counts: "A copy's pool in step". Its own Shooter's; an equipment's is grown at its replays)
        int cl = en_cell(m);
        int16_t ei = atomic_load(&m->en);
        uint64_t s = 0;
        if (ei < 0 || !en_tab[ei].used || !enid_eq(en_tab[ei].id, cnt_in[cl].id)) goto cnt_done;   // (statements of another enemy that had the cell)
        for (int k = 0; k < CNT_K; k++) {
            if (!cnt_in[cl].key[k] || !cnt_in[cl].want[k]) continue;
            if (!s && !(s = coop_rd_ptr(coop_actor_comps(actor) + 0x448))) break;
            slot_grow(c, s, cnt_in[cl].key[k], cnt_in[cl].want[k], 1, actor);
        }
    }
cnt_done:
    {   // A copy's own sleep-all refused 2 s ago, with no owner's sleep or shot of this enemy since: made now
        int cell = en_cell(m);
        uint64_t s = shs_own_held[cell].s;
        uint32_t age = coop_sess_frame_no() - shs_own_held[cell].frame;
        if (s && age >= 120) {
            shs_own_held[cell].s = 0;
            // (still its own Shooter or a held thing's, and not one left from an earlier time as a copy)
            int mine = s == coop_rd_ptr(coop_actor_comps(actor) + 0x448);
            for (int k = 0; !mine && k < EN_EQ_N; k++)
                for (int f = 0; f < 2 && !mine; f++) { uint64_t h = held_of(actor, k, f); mine = h && s == coop_rd_ptr(coop_actor_comps(h) + 0x448); }
            if (mine && age < 240) {
                int was = tl_replay;
                tl_replay = 1;
                coop_guest_call(c, MOD_MAIN_BASE + 0x1bfa87c, s, 0, 0, 0);
                tl_replay = was;
                atomic_fetch_add(&n_copy_shs_late, 1);
                static _Atomic int said;
                if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: en: shot: the copy %llx's own sleep, refused 2 s ago with nothing of its owner's since, made now (%u so far)", (unsigned long long)actor, atomic_load(&n_copy_shs_late));
            }
        }
    }
    if (coop_sess_frame_no() - copy_prep_frame[en_cell(m)] < 60) prep_hist(actor, 1);
}

// ---- A copy's held projectiles in step (the enemy tour of 2026-12-18) ---------------------------------------------------
// A copy's Shooter records change only through its owner's stated prepares, shoots and sleeps, so a statement that never
// landed here leaves a record apart for good: a copy made after its owner prepared, a hand-over, a stand. In
// build/survey-2026-12-18/DungeonBoss_Underground game B's Mucktorok held its shark and fin from before 14066; game A's
// copy, made at 14070, never had those prepares and held nothing for the 24 s until A took the enemy over at 14095, while
// its owner held both ("its held projectiles matched in 82 % of 91 s ... unmatched 16 s running"). So:
//   - the owner states, for each slot of its enemy's own Shooter, which of the records in use (the first 32) are held
//     (state byte +0xdf 1, as the record's own line reads it): ENM_SHS fn HS_FN, a1 the key, a2 the mask, pad the records
//     stated, seq its last stated shot. On a change, and every second, after the frame's shots are stated (hs_owner_scan);
//   - it keeps the last prepare of each record of that Shooter, as it made it: on its own AI's, before any game ran
//     the enemy too (en_shot_early_hook), or on another game's word (hc),
//     and states it again once a second (ENM_PROJ kind 3, with its own frame time and its last shot's number) for each
//     record held there over HS_HOLD frames (8 a scan);
//   - the copy makes such a prepare as one taken (en_shot_precalc, with every guard a prepare has) only on a record not
//     held here, from the enemy's owner, while no shot or sleep of the enemy is still due here and no later shot has
//     been taken (restate_due);
//   - and puts a record held here to sleep (the one-shot sleep main+0x1bfa698, as drop_unhold does) when its owner's
//     last statement says it is not held, once that statement is due (this game shows its owner at its time, and has
//     made every shot and sleep before it) and the two have differed for HS_GRACE while the world ran (hs_precalc).
// Left out: the equipment user's arrow key (EU+0x3ef8: its prepare wakes the arrow's fruit, and it puts stale records to
// sleep itself, eu_prep_copy), what the enemy holds or has fused, a projectile's own Shooter, the sky dragons. Older
// games refuse both statements (an fn they do not know, a kind over 2): no new message, no net version change. Its cost:
// a small statement a second per slot in use of an enemy run here, and a prepare of 100 to 600 bytes a second per
// record held a second. Counted.
#define HS_GRACE (SEC / 2)
#define HS_HOLD 60
#define HC_N 128
static struct { uint64_t actor; uint32_t gen, key; int32_t idx; int bytes; MShot ms; } hc[HC_N];   // (by this game's actor: a prepare made before the enemy was claimed has no id yet)
static uint32_t hc_next;
static PlatMutex hc_lk = PLAT_MUTEX_INIT;
static uint32_t arrow_key(uint64_t actor) {   // (its equipment user's arrow key, 0 none)
    uint64_t eu = actor ? coop_eq_field(actor) : 0;
    uint32_t k = 0;
    if (eu) coop_rd(eu + 0x3ef8, &k, 4);
    return k;
}
static void hc_put(const MShot *ms, int bytes, uint64_t actor) {
    uint32_t gen = 0;
    if (ms->kind != 1 || ms->sub || ms->via || bytes <= (int)offsetof(MShot, z) || bytes > (int)sizeof(MShot) || !actor || !coop_rd(actor + 0x10, &gen, 4) || ms->key == arrow_key(actor)) return;
    plat_mutex_lock(&hc_lk);
    int at = -1, fz = -1;
    for (int i = 0; i < HC_N && at < 0; i++) {
        if (hc[i].bytes && hc[i].actor == actor && hc[i].gen == gen && hc[i].key == ms->key && hc[i].idx == ms->idx) at = i;
        else if (fz < 0 && (!hc[i].bytes || !coop_actor_is(hc[i].actor, hc[i].gen))) fz = i;   // (free, or its actor gone)
    }
    if (at < 0) at = fz >= 0 ? fz : (int)(hc_next++ % HC_N);
    hc[at].actor = actor, hc[at].gen = gen, hc[at].key = ms->key, hc[at].idx = ms->idx, hc[at].bytes = bytes;
    memcpy(&hc[at].ms, ms, (size_t)bytes);
    plat_mutex_unlock(&hc_lk);
    atomic_fetch_add(&n_hs_kept, 1);
}
static int hc_get(uint64_t actor, uint32_t gen, uint32_t key, int32_t idx, MShot *out) {   // its bytes, 0 none kept
    int b = 0;
    plat_mutex_lock(&hc_lk);
    for (int i = 0; i < HC_N && !b; i++)
        if (hc[i].bytes && hc[i].actor == actor && hc[i].gen == gen && hc[i].key == key && hc[i].idx == idx) b = hc[i].bytes, memcpy(out, &hc[i].ms, (size_t)b);
    plat_mutex_unlock(&hc_lk);
    return b;
}
static void hc_keep(Shot *h, uint64_t actor, int here) {   // (here: this game's own prepare; else one made on another game's word)
    static __thread MShot ms;
    int b = shot_pack(h, h->id, &ms, "an enemy no game runs yet", here);
    if (b > 0) hc_put(&ms, b, actor);
}
// A prepare of an enemy no game runs yet (its cell new, held or the game's own), or made while no session is on or this
// game loads: made as the game asked and kept, not stated. The Mucktorok's two were made so: game B stated its first shot,
// number 1, at 14077.6, eleven seconds after its record showed both held, its claim at 14066.01. 1: the function was run here.
int en_shot_early_hook(Cpu *c, uint64_t off) {
    static __thread int deep;
    if (deep || tl_replay || off != FN_PREPARE) return 0;
    uint64_t s = c->x[0], r = c->x[1], q = c->x[3], actor = s > 0x10000 ? coop_rd_ptr(s + 0x18) : 0, fp = 0;
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    int st = m ? atomic_load_explicit(&m->state, memory_order_relaxed) : EM_FREE;
    if (st != EM_NEW && st != EM_HELD && st != EM_OWN) return 0;
    static __thread Shot h;
    memset(&h, 0, sizeof h);
    int got = q > 0x10000 && coop_rd(q, h.q, Q_SZ);   // (the block as its caller built it, and its bone's name: en_shot_hook)
    h.index_arg = (uint32_t)c->x[2];
    if (got) { memcpy(&fp, h.q + 8, 8); for (int k = 0; fp && k < BONE_SZ - 1 && coop_rd(fp + (uint64_t)k, &h.bone[k], 1) && h.bone[k]; k++) {} }
    h.bone[BONE_SZ - 1] = 0;
    deep = 1, c->pc = MOD_MAIN_BASE + off;
    rt_dispatch(c);
    deep = 0;
    if (!got || !(c->x[0] & 1) || !rec_where(s, r, &h.key, &h.idx)) return 1;
    h.kind = 1, h.q_addr = q;   // (its target and count are read as it is stated: hs_owner_scan)
    hc_keep(&h, actor, 1);
    return 1;
}
// (owner, phase 0 under the enemy lock, after the frame's shots are stated) once in 10 frames
#define HS_OUT_N 256
static struct { int cell; Enid id; uint32_t key, mask, told, rtold; uint8_t n; uint32_t since[32]; } hs_out[HS_OUT_N];   // (cell + 1, 0 free)
static void hs_owner_scan(void) {
    uint64_t me = coop_ctr_me();
    uint32_t fr = coop_sess_frame_no();
    static uint32_t last;
    static MShot rm;
    if (fr - last < 10) return;
    last = fr;
    int restated = 0;
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->owner != me || e->life != EN_LIVE || e->cell < 0 || e->cell >= EN_MAP_N || !e->actor || !coop_actor_is(e->actor, e->gen)) continue;
        uint64_t s = coop_rd_ptr(coop_actor_comps(e->actor) + 0x448), tab = s ? coop_rd_ptr(s + 0x20) : 0;
        int32_t n = 0;
        if (!tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 64) continue;
        uint32_t ak = arrow_key(e->actor);
        for (int k = 0; k < n; k++) {
            uint64_t sl = tab + (uint64_t)k * 0x38, arr = coop_rd_ptr(sl + 0x10);
            uint32_t key = 0;
            int32_t cnt = 0;
            uint8_t u = 0;
            if (!arr || !coop_rd(sl, &key, 4) || !key || key == ak || !coop_rd(sl + 8, &cnt, 4) || cnt <= 0 || cnt > 64 || !coop_rd(sl + 0x34, &u, 1) || !u) continue;
            int rn = u < cnt ? u : cnt;
            if (rn > 32) rn = 32;
            uint32_t mask = 0;
            for (int j = 0; j < rn; j++) {
                uint8_t rs = 0;
                if (coop_rd(arr + (uint64_t)j * 0xf8 + 0xdf, &rs, 1) && rs == 1) mask |= 1u << j;
            }
            int at = -1, fz = -1, fresh = 0;
            for (int q = 0; q < HS_OUT_N && at < 0; q++) {
                if (hs_out[q].cell == e->cell + 1 && hs_out[q].key == key && enid_eq(hs_out[q].id, e->id)) at = q;
                else if (fz < 0 && (!hs_out[q].cell || fr - hs_out[q].told > 300)) fz = q;
            }
            if (at < 0) {
                if (fz < 0) { atomic_fetch_add(&n_hs_full, 1); continue; }
                at = fz, fresh = 1;
                memset(&hs_out[at], 0, sizeof hs_out[at]);
                hs_out[at].cell = e->cell + 1, hs_out[at].id = e->id, hs_out[at].key = key, hs_out[at].rtold = fr;
            }
            for (int j = 0; j < 32; j++) {
                uint32_t b = 1u << j;
                if (!(mask & b)) hs_out[at].since[j] = 0;
                else if (fresh || !(hs_out[at].mask & b)) hs_out[at].since[j] = fr;
            }
            int changed = fresh || mask != hs_out[at].mask || rn != hs_out[at].n;
            if (!changed && fr - hs_out[at].told < 60) continue;
            hs_out[at].mask = mask, hs_out[at].n = (uint8_t)rn, hs_out[at].told = fr;
            MShs q;
            memset(&q, 0, sizeof q);
            q.id = e->id, q.fn = HS_FN, q.a1 = key, q.a2 = mask, q.via = 0, q.pad = (uint8_t)rn, q.seq = own_seq[e->cell], q.ns = (int64_t)coop_sess_frame_ns();
            en_send_all(ENM_SHS, &q, sizeof q);
            uint32_t ns = atomic_fetch_add(&n_hs_sent, 1) + 1;
            if (changed && (ns <= 30 || coop_debug())) rt_log("coop: en: shot: held: %s %016llx (run here) holds %08x mask %08x of %d records (number %u): told to its copies", e->name, (unsigned long long)e->id.a, key, mask, rn, (unsigned)q.seq);
            if (restated >= 8 || fr - hs_out[at].rtold < 60) continue;   // (its held records' prepares again: once a second)
            hs_out[at].rtold = fr;
            for (int j = 0; j < rn && restated < 8; j++) {
                if (!(mask >> j & 1) || fr - hs_out[at].since[j] < HS_HOLD) continue;
                int b = hc_get(e->actor, e->gen, key, j, &rm);
                if (!b) { atomic_fetch_add(&n_hs_noblock, 1); continue; }
                rm.id = e->id, rm.tgt = tgt_who(rec_target(arr + (uint64_t)j * 0xf8)), rm.want = u, rm.kind = 3, rm.fruit = 0, rm.ns = (int64_t)coop_sess_frame_ns(), rm.seq = own_seq[e->cell];
                en_send_all(ENM_PROJ, &rm, b);
                restated++;
                atomic_fetch_add(&n_hs_restated, 1);
            }
        }
    }
}
// (a copy's game, the net tick under the enemy lock) the owner's statement, kept by cell and key
#define HS_IN_N 128
static struct { _Atomic int cell; Enid id; uint64_t from; int owner; uint32_t key, mask, frame, epoch, gen; uint8_t n; uint16_t seq; int64_t ns; uint64_t since[32]; } hs_in[HS_IN_N];   // (cell + 1, 0 free)
static PlatMutex hs_lk = PLAT_MUTEX_INIT;
static void hs_take(const MShs *q, const CoopCtrMsg *m) {
    if (!q->a1 || !q->pad || q->pad > 32 || q->via || (q->pad < 32 && (q->a2 >> q->pad))) { atomic_fetch_add(&n_hs_refused, 1); return; }
    uint64_t me = coop_ctr_me();
    uint32_t fr = coop_sess_frame_no();
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || !enid_eq(e->id, q->id) || e->owner == me || e->cell < 0 || e->cell >= EN_MAP_N) continue;
        if (e->owner != m->from) { atomic_fetch_add(&n_hs_refused, 1); break; }   // (only the enemy's owner states what it holds: README rule 7)
        plat_mutex_lock(&hs_lk);
        int at = -1, fz = -1;
        for (int k = 0; k < HS_IN_N && at < 0; k++) {
            if (hs_in[k].cell == e->cell + 1 && hs_in[k].key == q->a1) at = k;
            else if (fz < 0 && (!hs_in[k].cell || fr - hs_in[k].frame > 300)) fz = k;
        }
        if (at >= 0 && (!enid_eq(hs_in[at].id, q->id) || hs_in[at].from != m->from || hs_in[at].epoch != e->epoch || hs_in[at].gen != e->gen)) memset(hs_in[at].since, 0, sizeof hs_in[at].since);   // (another enemy that had the cell, another ownership, an owner's second one too, or another actor)
        if (at < 0 && fz >= 0) at = fz, memset(&hs_in[at], 0, sizeof hs_in[at]);
        if (at >= 0) {
            hs_in[at].id = q->id, hs_in[at].from = m->from, hs_in[at].owner = en_peer_id(e->owner), hs_in[at].key = q->a1, hs_in[at].mask = q->a2, hs_in[at].n = q->pad;
            hs_in[at].seq = q->seq, hs_in[at].ns = q->ns, hs_in[at].frame = fr, hs_in[at].epoch = e->epoch, hs_in[at].gen = e->gen, hs_in[at].cell = e->cell + 1;
            atomic_fetch_add(&hs_rev, 1);
            atomic_fetch_add(&n_hs_taken, 1);
        } else atomic_fetch_add(&n_hs_full, 1);
        plat_mutex_unlock(&hs_lk);
        break;
    }
}
// 1: a shot or a sleep of this enemy is still due here (not counting the restatement self, a shots[] index, -1 none)
static int hs_busy(Enid id, int cell, int self) {
    for (int i = 0; i < SHOT_N; i++) {
        int st = atomic_load_explicit(&shots[i].state, memory_order_acquire);
        if (i != self && (st == 2 || st == 3) && !shots[i].actor && !shots[i].restate && enid_eq(shots[i].id, id)) return 1;
    }
    for (int k = 0; k < SHSQ; k++) if (atomic_load_explicit(&shsq[k].cell, memory_order_acquire) == cell + 1) return 1;
    return 0;
}
// (the copy's own thread, before its calc) a restatement made only where it is wanted: 1 make it
static int restate_due(uint64_t actor, EnCell *m, Shot *h, int self) {
    int16_t ei = atomic_load(&m->en);
    if (ei < 0 || !en_tab[ei].used || !enid_eq(en_tab[ei].id, h->id) || en_peer_id(en_tab[ei].owner) != h->from || en_tab[ei].epoch != h->epoch || h->via || h->sub || atomic_load(&h->ended)) { atomic_fetch_add(&n_hs_rs_other, 1); return 0; }
    uint64_t s = coop_rd_ptr(coop_actor_comps(actor) + 0x448), r = s ? rec_at(s, h->key, h->idx) : 0;
    uint8_t rs = 0;
    if (!r || h->key == arrow_key(actor) || !coop_rd(r + 0xdf, &rs, 1)) { atomic_fetch_add(&n_hs_rs_other, 1); return 0; }
    if (rs == 1) { atomic_fetch_add(&n_hs_rs_had, 1); return 0; }   // (held here already: the usual case)
    uint64_t p = rec_proj(r);   // (an enemy's part awake here, a Stalnox's rib lying: the prepare would mark its record and leave it there, lie_sleep's note; left until it sleeps)
    int32_t ps = 0;
    if (p && coop_rd(p + COOP_ACTOR_STATE, &ps, 4) && COOP_STATE_LIVE(ps) && !COOP_STATE_ASLEEP(ps) && coop_enemy_rel_key(p)) { atomic_fetch_add(&n_hs_rs_busy, 1); return 0; }
    uint16_t taken = 0;
    if (hs_busy(h->id, en_cell(m), self) || (cseq_get(ei, h->id, en_tab[ei].owner, &taken) && (int16_t)(taken - h->seq) > 0)) { atomic_fetch_add(&n_hs_rs_busy, 1); return 0; }
    int held = 0;   // (its owner's newest statement, at the restatement's time or later, still holds the record)
    plat_mutex_lock(&hs_lk);
    for (int k = 0; k < HS_IN_N && !held; k++)
        held = hs_in[k].cell == en_cell(m) + 1 && hs_in[k].key == h->key && enid_eq(hs_in[k].id, h->id) && hs_in[k].from == en_tab[ei].owner && hs_in[k].epoch == h->epoch && hs_in[k].gen == en_tab[ei].gen && hs_in[k].ns >= h->ns && h->idx >= 0 && h->idx < hs_in[k].n && (hs_in[k].mask >> h->idx & 1);
    plat_mutex_unlock(&hs_lk);
    if (!held) { atomic_fetch_add(&n_hs_rs_other, 1); return 0; }
    return 1;
}
// (the copy's own thread, before its calc, after its owner's shots and sleeps of the frame)
static void hs_precalc(Cpu *c, uint64_t actor, EnCell *m) {
    int cell = en_cell(m), any = 0;
    for (int k = 0; k < HS_IN_N && !any; k++) any = hs_in[k].cell == cell + 1;   // (a look without the lock: most copies have none)
    int16_t ei = atomic_load(&m->en);
    if (!any || ei < 0 || !en_tab[ei].used) return;
    if (coop_runs_for_ms() < 0) {   // (the grace begins again when the world runs: what waited through the stand is made first)
        plat_mutex_lock(&hs_lk);
        for (int k = 0; k < HS_IN_N; k++) if (hs_in[k].cell == cell + 1) memset(hs_in[k].since, 0, sizeof hs_in[k].since);
        plat_mutex_unlock(&hs_lk);
        return;
    }
    Enid id = en_tab[ei].id;
    uint64_t s = coop_rd_ptr(coop_actor_comps(actor) + 0x448), now = en_now();
    uint32_t fr = coop_sess_frame_no(), ak = arrow_key(actor);
    uint64_t ow = en_tab[ei].owner;
    uint32_t rev = atomic_load(&hs_rev), ep = en_tab[ei].epoch, gen = en_tab[ei].gen;   // (before the look at what waits: a message taken since undoes the decision)
    int busy = hs_busy(id, cell, -1), nt = 0;
    struct { uint32_t key; int32_t idx; } todo[8];
    plat_mutex_lock(&hs_lk);
    for (int k = 0; k < HS_IN_N; k++) {
        if (hs_in[k].cell != cell + 1) continue;
        if (!enid_eq(hs_in[k].id, id) || hs_in[k].from != ow || hs_in[k].epoch != ep || hs_in[k].gen != gen || fr - hs_in[k].frame > 300) { hs_in[k].cell = 0; continue; }   // (another enemy's, another owner's, or old)
        int oid = hs_in[k].owner;
        uint16_t taken = 0;
        if (busy || fr - hs_in[k].frame > 90 || !s || hs_in[k].key == ak) continue;   // (not due yet, or no longer said)
        if (coop_net_valid_id(oid) && peer_T[oid] && peer_T[oid] < hs_in[k].ns) continue;
        if (cseq_get(ei, id, hs_in[k].from, &taken) && (int16_t)(taken - hs_in[k].seq) > 0) continue;   // (a later shot of its owner's taken: this statement is past)
        for (int j = 0; j < hs_in[k].n && j < 32; j++) {
            uint64_t r = rec_at(s, hs_in[k].key, j);
            uint8_t rs = 0;
            int here = r && coop_rd(r + 0xdf, &rs, 1) && rs == 1, there = (int)(hs_in[k].mask >> j & 1);
            if (!here || there) { hs_in[k].since[j] = 0; continue; }
            if (!hs_in[k].since[j]) hs_in[k].since[j] = now;
            else if (now - hs_in[k].since[j] >= HS_GRACE && nt < 8) todo[nt].key = hs_in[k].key, todo[nt].idx = j, nt++, hs_in[k].since[j] = now;   // (not made after all: the grace again)
        }
    }
    plat_mutex_unlock(&hs_lk);
    for (int t = 0; t < nt; t++) {
        uint64_t r = rec_at(s, todo[t].key, todo[t].idx), p = rec_proj(r);
        uint8_t before = 0, after = 0;
        if (atomic_load(&hs_rev) != rev || en_tab[ei].epoch != ep || en_tab[ei].owner != ow || en_tab[ei].gen != gen || !enid_eq(en_tab[ei].id, id) || atomic_load(&m->state) != EM_COPY) break;   // (a shot, a sleep, a statement or an owner came meanwhile)
        if (!r || !coop_rd(r + 0xdf, &before, 1) || before != 1) continue;
        uint64_t x[31], sp = c->sp, pc = c->pc;
        memcpy(x, c->x, sizeof x);
        int was = tl_replay;
        tl_replay = 1;   // (this file's own sleep, as the replay's: en_shs_hook lets it through on a copy)
        coop_guest_call(c, MOD_MAIN_BASE + 0x1bfa698, s, (uint64_t)todo[t].key, (uint64_t)(uint32_t)todo[t].idx, 0);
        tl_replay = was;
        memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
        coop_rd(r + 0xdf, &after, 1);
        uint32_t n = atomic_fetch_add(&n_hs_slept, 1) + 1;
        char pn[40];
        if (n <= 20 || coop_debug())
            rt_log("coop: en: shot: held: the copy %llx held %08x/%d (%s %llx), which its owner does not: put to sleep, record state 1 -> %u (enemy %016llx; %u so far)", (unsigned long long)actor, todo[t].key, (int)todo[t].idx,
                   coop_actor_name(p, pn, sizeof pn), (unsigned long long)p, after, (unsigned long long)id.a, n);
    }
}

// ---- An arrow's charge (the tester's play of 2026-11-29: a Lizalfos's shock arrow sparked as it aimed in the game that
// ran it, and its copy's was a plain fruit) ------------------------------------------------------------------------------
// What starts the sparks [read: Ghidra, the lifted C, the RomFS graphs]. The equipment user keeps how far the bow is
// drawn, EU+0x3f00 (0 to 1). On an enemy only AI nodes write it: OneShotEquipmentUserSetBowChargeRate (main+0x25298a0),
// ExecuteEquipmentUserSetBowChargeRate (main+0x22d65d4; Common.action.setbowchargeratesyncas follows ArrowDraw's frame
// with it) and ActorCommonActionSetbowchargeRatioModule (main+0x21d860c), through the setter main+0x1b7b808(s0 the rate,
// x0 the EU). The setter also sets, in EU+0x4600, bit 7 when the rate leaves 0 and bit 8 when it goes from between 0 and
// 1 to 1; the EU's update main+0x27f500 clears both in the actor's model phase. While an arrow is on the bow its
// Shootable (main+0x1d1f7bc) copies the three to the arrow's blackboard (main+0x1d20508): ShootableArrow_ChargeRate,
// _IsChargeEnterFrame and _IsChargeCompleteFrame. The fruit on it reads them there: its Attachment's update
// (main+0x1b231ac, C = [comps+0x120]) emits the XLink key ArrowCharge on the enter frame (handle C+0x528), on the
// complete frame ends that and emits ArrowCharge_Complete (C+0x538), and ends both at a rate of 0; and the fruit's graph
// plays the command On in place of Wait while the rate is over 0 (QueryIsAttachedArrowCharging, main+0x2672e90). A
// copy's graphs do not run, so its EU stayed at 0: its fruit was on its arrow and was never told to spark. Every fruit
// and jelly a placement puts on an enemy's arrows has the two keys in its ELink user (BombFruit only the second).
//
// So the game that runs an enemy states its EU's rate, read at phase 0 after its AI ran, with what made it: the draws
// counted (each time the rate left 0) and how far this one got (0 not drawn, 1 drawn, 2 drawn past 1). It goes as ENM_SHS
// with fn the setter (a1 the rate's bits, a2 the count | stage << 16, seq its last stated shot), reliable, when the count
// or the stage changes, when the rate moved by 0.1, and every half second while drawn. The copy gives its own EU the rate
// by the game's setter before its calc, at the time it shows that owner at and after the shots the owner had made by
// then, so the two frame bits, the arrow and the fruit are the game's own from there. Only the enter frame starts the
// sparks, so a draw waits for the copy's fruit to be on its arrow, 45 frames at most; a draw whose end was not seen is
// ended for a frame before the next begins. Nothing is struck by it: the field at the arrow's landing is the fruit's own
// shot, as before.
//
// The rate goes back to 0 when its owner's does (the shot, a draw given up, its action ended by a blow or its death),
// with no word for 2 s, and in both games at a change of owner (charge_drop, from en_shot_end_held), as the new owner
// starts the action again. Three Bokoblin kinds run their actions on their copies (coop_enemy_act.c): a draw the copy's
// own node has begun is left to it until the owner's is over (own).
// No new hook and no new message number; a game without this refuses the fn (en_shs_msg).
#define CH_N 32
#define CH_IN 32
#define CH_STALE 120
typedef struct { int64_t ns; float r; uint16_t n, seq; uint8_t st; uint32_t frame; } ChIn;
static struct {
    _Atomic int cell;      // cell + 1; 0 free
    Enid id; uint64_t from; int owner;
    ChIn in[CH_IN]; uint32_t rd, wr;   // taken, not yet due
    uint32_t last;         // the frame the last word came
    ChIn now; uint8_t have;            // the word followed (its frame: when this draw's first was taken up)
    uint16_t n; uint8_t drawn, full, own;   // what this game's EU was given: draw n begun, its complete frame made; own: begun by its own node
    float wrote;
} chq[CH_N];
static PlatMutex ch_lk = PLAT_MUTEX_INIT;   // (chq's cells, rings and words; the rest is the copy's own thread's)
static _Atomic uint32_t n_ch_sent, n_ch_taken, n_ch_drawn, n_ch_full, n_ch_late, n_ch_drop;
static float charge_of(uint64_t actor) {   // (its EU's rate; 0 none)
    uint64_t eu = actor > 0x10000 ? coop_eq_field(actor) : 0;
    float r = 0;
    return eu && coop_rd(eu + 0x3f00, &r, 4) && isfinite(r) && r > 0 && r <= 1000 ? r : 0;
}
// (owner, phase 0 under the enemy lock)
static void charge_owner_scan(void) {
    static struct { Enid id; float r, told_r; uint16_t n; uint8_t st, have; uint32_t told; } out[EN_N];
    uint64_t me = coop_ctr_me();
    uint32_t fr = coop_sess_frame_no();
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->owner != me || e->cell < 0 || e->cell >= EN_MAP_N) { out[i].have = 0; continue; }
        int live = e->life == EN_LIVE && e->actor && coop_actor_is(e->actor, e->gen);
        float r = live ? charge_of(e->actor) : 0;
        if (!out[i].have || !enid_eq(out[i].id, e->id)) memset(&out[i], 0, sizeof out[i]), out[i].id = e->id, out[i].have = 1, out[i].n = (uint16_t)fr;   // (its count begins anew each time this game runs it)
        int was = out[i].st;
        uint16_t n0 = out[i].n;
        if (r <= 0) out[i].st = 0;
        else if (out[i].r <= 0) out[i].n++, out[i].st = 1;
        else if (out[i].r < 1 && r >= 1) out[i].st = 2;
        out[i].r = r;
        float d = r - out[i].told_r;
        if (out[i].st == was && out[i].n == n0 && !(out[i].st && (d >= 0.1f || d <= -0.1f || fr - out[i].told >= 30))) continue;
        out[i].told = fr, out[i].told_r = r;
        MShs q;
        memset(&q, 0, sizeof q);
        q.id = e->id, q.fn = FN_CHARGE, memcpy(&q.a1, &r, 4), q.a2 = (uint32_t)out[i].n | (uint32_t)out[i].st << 16, q.seq = own_seq[e->cell], q.ns = (int64_t)coop_sess_frame_ns();
        en_send_all(ENM_SHS, &q, sizeof q);
        atomic_fetch_add(&n_ch_sent, 1);
        static _Atomic int said;
        if (out[i].st != was && atomic_fetch_add(&said, 1) < 40)
            rt_log("coop: en: shot: charge: %s %016llx (run here) draw %u stage %u, rate %.2f: told to its copies", e->name, (unsigned long long)e->id.a, (unsigned)out[i].n, (unsigned)out[i].st, r);
    }
}
// (a word of the owner's, from en_shs_msg under the enemy lock)
static void charge_take(const MShs *q, const CoopCtrMsg *m) {
    float r;
    memcpy(&r, &q->a1, 4);
    uint32_t st = q->a2 >> 16;
    if (!isfinite(r) || r < 0 || r > 1000 || st > 2 || (st != 0) != (r > 0)) return;
    uint64_t me = coop_ctr_me();
    uint32_t fr = coop_sess_frame_no();
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || !enid_eq(e->id, q->id) || e->owner == me || e->cell < 0 || e->cell >= EN_MAP_N) continue;
        if (e->owner != m->from) break;   // (only the game that runs it draws its bow: README rule 7)
        plat_mutex_lock(&ch_lk);
        int k = -1, z = -1;
        for (int j = 0; j < CH_N && k < 0; j++) {
            int cl = atomic_load(&chq[j].cell);
            if (cl == e->cell + 1) k = j;
            else if (z < 0 && (!cl || fr - chq[j].last > 4 * CH_STALE)) z = j;
        }
        if (k >= 0 && !enid_eq(chq[k].id, q->id)) z = k, k = -1;   // (words of another enemy that had the cell)
        if (k >= 0 && chq[k].from != m->from)   // (a new owner's first: the old one's are dropped; a draw of its begun here is ended before the next, as chq.drawn and n say)
            chq[k].from = m->from, chq[k].owner = en_peer_id(e->owner), chq[k].rd = chq[k].wr = 0, chq[k].have = 0, chq[k].own = 0;
        if (k < 0 && st && z >= 0) {
            k = z;
            atomic_store(&chq[k].cell, 0);
            memset(chq[k].in, 0, sizeof chq[k].in), memset(&chq[k].now, 0, sizeof chq[k].now);
            chq[k].id = q->id, chq[k].from = m->from, chq[k].owner = en_peer_id(e->owner), chq[k].rd = chq[k].wr = 0;
            chq[k].have = chq[k].drawn = chq[k].full = chq[k].own = 0, chq[k].wrote = 0;
        }
        if (k >= 0) {
            if (chq[k].wr - chq[k].rd >= CH_IN) chq[k].rd++;   // (full: the oldest goes; the newest says where it stands)
            chq[k].in[chq[k].wr++ % CH_IN] = (ChIn){ .ns = q->ns, .r = r, .n = (uint16_t)q->a2, .seq = q->seq, .st = (uint8_t)st, .frame = fr };
            chq[k].last = fr;
            atomic_store(&chq[k].cell, e->cell + 1);
            atomic_fetch_add(&n_ch_taken, 1);
        }
        plat_mutex_unlock(&ch_lk);
        break;
    }
}
static void charge_set(Cpu *c, uint64_t eu, float r) {   // main+0x1b7b808(s0 the rate, x0 the EU): it calls nothing
    __uint128_t v0 = c->v[0];
    uint64_t pc = c->pc;
    uint32_t bits;
    memcpy(&bits, &r, 4);
    c->v[0] = bits;
    coop_guest_call(c, MOD_MAIN_BASE + FN_CHARGE, eu, 0, 0, 0);
    c->v[0] = v0, c->pc = pc;
}
// 1: nothing to wait for. The copy's last woken fruit not yet shot is on its arrow (its Attachment's state 4 and bit 1 of
// C+0x428, as QueryAttachedToarrow main+0x25dcce0 reads it), or it has none and no arrow prepare of its is still to be made
static int charge_fruit_ready(uint64_t actor, Enid id) {
    uint64_t bns = 0, a = 0, now = plat_now_ns();
    for (int k = 0; k < 64; k++) {
        uint64_t ns = atomic_load(&fr_ns[k]);
        if (atomic_load(&fr_by[k]) != actor || atomic_load(&fr_fly[k]) || now - ns > 20000000000ull || ns <= bns) continue;
        bns = ns, a = atomic_load(&fr_set[k]);
    }
    int32_t st = 0, cs = 0;
    uint32_t cf = 0;
    if (a > 0x10000 && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 5) {
        uint64_t C = coop_rd_ptr(coop_actor_comps(a) + 0x120);
        return !C || !coop_rd(C + 0x420, &cs, 4) || !coop_rd(C + 0x428, &cf, 4) || (cs == 4 && (cf & 2));
    }
    for (int i = 0; i < SHOT_N; i++) {
        int s = atomic_load_explicit(&shots[i].state, memory_order_acquire);
        if ((s == 2 || s == 3) && !shots[i].actor && shots[i].kind == 1 && !shots[i].via && !shots[i].sub && !shots[i].restate && enid_eq(shots[i].id, id)) return 0;
    }
    return 1;
}
// (the copy's own thread, before its calc)
static void charge_precalc(Cpu *c, uint64_t actor, EnCell *m) {
    int cell = en_cell(m) + 1, k = -1;
    for (int j = 0; j < CH_N && k < 0; j++) if (atomic_load_explicit(&chq[j].cell, memory_order_acquire) == cell) k = j;
    if (k < 0 || coop_runs_for_ms() < 0) return;   // (while the world stands its projectiles do not run either)
    uint32_t fr = coop_sess_frame_no();
    int16_t ei = atomic_load(&m->en);
    plat_mutex_lock(&ch_lk);
    if (atomic_load(&chq[k].cell) != cell || ei < 0 || !en_tab[ei].used || !enid_eq(en_tab[ei].id, chq[k].id)) {
        if (atomic_load(&chq[k].cell) == cell) atomic_store(&chq[k].cell, 0);   // (words of another enemy that had the cell)
        plat_mutex_unlock(&ch_lk);
        return;
    }
    while (chq[k].rd != chq[k].wr) {   // (in its owner's order, a second late at most)
        ChIn *q = &chq[k].in[chq[k].rd % CH_IN];
        uint16_t taken = 0;
        int id = chq[k].owner;
        if (fr - q->frame < 60) {
            if (coop_net_valid_id(id) && peer_T[id] && peer_T[id] < q->ns) break;
            if (cseq_get(ei, chq[k].id, chq[k].from, &taken) && ((int16_t)(q->seq - taken) > 0 || seq_due(chq[k].id, en_peer_id(chq[k].from), q->seq))) break;   // (after the shots before it: the 0 a shot brings comes after that shot)
        }
        int fresh = !chq[k].have || chq[k].now.n != q->n;
        uint32_t f0 = chq[k].now.frame;
        chq[k].now = *q, chq[k].have = 1, chq[k].rd++;
        chq[k].now.frame = fresh ? fr : f0;
        if (fresh) break;   // (a new draw is begun before anything after it is taken up)
    }
    ChIn w = chq[k].now;
    Enid eid = chq[k].id;
    int have = chq[k].have, more = chq[k].rd != chq[k].wr, stale = fr - chq[k].last > CH_STALE;
    plat_mutex_unlock(&ch_lk);
    if (!have) return;
    if (stale) w.st = 0, w.r = 0;
    uint64_t eu = coop_eq_field(actor);
    if (!eu) return;
    float cur = charge_of(actor);
    if (!w.st) {
        if (cur > 0) charge_set(c, eu, 0);
        chq[k].drawn = chq[k].full = chq[k].own = 0, chq[k].wrote = 0;
        if (!more) {   // (let go, unless a word came meanwhile)
            plat_mutex_lock(&ch_lk);
            if (atomic_load(&chq[k].cell) == cell && chq[k].rd == chq[k].wr) atomic_store(&chq[k].cell, 0);
            plat_mutex_unlock(&ch_lk);
        }
        return;
    }
    if (!held_of(actor, 3, 0)) return;   // (the nodes' own test: a bow in the hand)
    if (!chq[k].drawn || chq[k].n != w.n) {
        if (chq[k].drawn && !chq[k].own && cur > 0) { charge_set(c, eu, 0); chq[k].drawn = 0; return; }   // (the last draw's end was not seen)
        if (cur > 0) { chq[k].drawn = 1, chq[k].full = 0, chq[k].n = w.n, chq[k].own = 1; return; }
        int ready = charge_fruit_ready(actor, eid);
        if (!ready) {
            if (fr - w.frame < 45) return;
            atomic_fetch_add(&n_ch_late, 1);
        }
        float r0 = w.st == 2 ? 0.02f : w.r;   // (past 1 already: begun below it, so that the complete frame follows)
        charge_set(c, eu, r0);
        chq[k].drawn = 1, chq[k].full = chq[k].own = 0, chq[k].n = w.n, chq[k].wrote = r0;
        atomic_fetch_add(&n_ch_drawn, 1);
        static _Atomic int said;
        char nm[48];
        if (atomic_fetch_add(&said, 1) < 40)
            rt_log("coop: en: shot: charge: the copy %s %016llx's draw %u begun at %.2f, %u frames after its word came due (its fruit %s)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)eid.a, (unsigned)w.n, r0,
                   (unsigned)(fr - w.frame), ready ? "on its arrow, or it has none" : "not on its arrow");
        return;
    }
    if (chq[k].own) return;
    if (w.st == 2 && !chq[k].full) {
        float r1 = w.r < 1 ? 1.f : w.r;
        if (cur <= 0 || cur >= 1) charge_set(c, eu, 0.02f);
        charge_set(c, eu, r1);
        chq[k].full = 1, chq[k].wrote = r1;
        atomic_fetch_add(&n_ch_full, 1);
    } else if (w.r != chq[k].wrote) charge_set(c, eu, w.r), chq[k].wrote = w.r;
}
// (a change of owner, in both games: the copy taken over, and the enemy become a copy)
static void charge_drop(Cpu *c, uint64_t actor, const char *why) {
    uint64_t eu = actor ? coop_eq_field(actor) : 0;
    float r = eu ? charge_of(actor) : 0;
    if (r <= 0) return;
    charge_set(c, eu, 0);
    uint32_t n = atomic_fetch_add(&n_ch_drop, 1);
    char nm[48];
    if (n < 20) rt_log("coop: en: shot: charge: %s %llx %s: its bow's draw (%.2f) ended", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, why, r);
}
// For the record (check.jsonl "ac", coop_check.c coop_check_charge; tools/coop/check.py charges_judged): what each game's
// own fruit emitted, read from its Attachment's handles, not from what was told. A handle (an ELink's at +0, an SLink's
// at +8: pool byte, index s16 at +2, -1 none, serial u32 at +4) stands while its pool's event of that index has the
// serial at +0x20 [read: main+0xb9b684]. "fruit" at its wake, "on" and "full" when a handle of ArrowCharge or of
// ArrowCharge_Complete takes a new serial that stands, "off" when ArrowCharge stands no more.
static int handle_live(uint64_t h, uint32_t *ser) {
    uint8_t b[8];
    int16_t ix;
    *ser = 0;
    if (!coop_rd(h, b, 8)) return 0;
    memcpy(&ix, b + 2, 2), memcpy(ser, b + 4, 4);
    if (ix < 0 || b[0] > 1) return 0;
    uint64_t bases = coop_rd_ptr(MOD_MAIN_BASE + 0x395f388), sizes = coop_rd_ptr(MOD_MAIN_BASE + 0x395f390), base = bases ? coop_rd_ptr(bases + 8u * b[0]) : 0;
    int64_t sz = 0;
    uint32_t v = 0;
    if (!base || !sizes || !coop_rd(sizes + 8u * b[0], &sz, 8) || sz <= 0 || sz > 0x10000) return 0;
    return coop_rd(base + (uint64_t)ix * (uint64_t)sz + 0x20, &v, 4) && v == *ser;
}
static void charge_rec(void) {
    static struct { uint64_t a; uint32_t ser[4]; uint8_t on; } seen[64];
    uint64_t now = plat_now_ns();
    for (int k = 0; k < 64; k++) {
        uint8_t w = atomic_load(&fr_say[k]);
        if (!w) continue;
        uint64_t a = atomic_load(&fr_set[k]), by = atomic_load(&fr_by[k]), age = now - atomic_load(&fr_ns[k]), C = coop_rd_ptr(coop_actor_comps(a) + 0x120);
        int32_t st = 0;
        int gone = age > 20 * SEC || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 5 || !C || coop_rd_ptr(C + 0x18) != a;
        EnCell *m = en_cell_of(by);
        int copy = m && atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY;
        float rate = charge_of(by);
        if (w == 1 || seen[k].a != a) {
            if (gone && age < SEC) continue;   // (still waking)
            atomic_store(&fr_say[k], gone ? 0 : 2);
            if (gone) continue;
            memset(&seen[k], 0, sizeof seen[k]), seen[k].a = a;
            for (int j = 0; j < 4; j++) handle_live(C + 0x528 + 8u * (uint32_t)j, &seen[k].ser[j]);   // (its last use's serials: it is a pool's)
            coop_check_charge(by, a, fr_key[k], fr_idx[k], copy, "fruit", rate);
            continue;
        }
        int on = 0, full = 0, live = 0;
        for (int j = 0; j < 4 && !gone; j++) {
            uint32_t ser;
            if (!handle_live(C + 0x528 + 8u * (uint32_t)j, &ser)) continue;
            if (ser != seen[k].ser[j]) { if (j < 2) on = 1; else full = 1; }
            seen[k].ser[j] = ser;
            live |= j < 2;
        }
        if (on) seen[k].on = 1, coop_check_charge(by, a, fr_key[k], fr_idx[k], copy, "on", rate);
        if (full) coop_check_charge(by, a, fr_key[k], fr_idx[k], copy, "full", rate);
        if (seen[k].on && !live) seen[k].on = 0, coop_check_charge(by, a, fr_key[k], fr_idx[k], copy, "off", rate);
        if (gone) atomic_store(&fr_say[k], 0), seen[k].a = 0;
    }
    static uint32_t said;
    if (coop_sess_frame_no() - said >= 600 && (atomic_load(&n_ch_sent) || atomic_load(&n_ch_taken))) {
        said = coop_sess_frame_no();
        rt_log("coop: en: shots: charge: %u words sent, %u taken; on copies %u draws begun (%u with the fruit not yet on its arrow), %u past 1; %u ended at a change of owner",
               atomic_load(&n_ch_sent), atomic_load(&n_ch_taken), atomic_load(&n_ch_drawn), atomic_load(&n_ch_late), atomic_load(&n_ch_full), atomic_load(&n_ch_drop));
    }
}

// ---- For the record: the projectiles an enemy's Shooter holds or has shot (the Mucktorok's shark: history/PLAN.md "The tester's
// Mucktorok") ------------------------------------------------------------------------------------------------------------
// Every record of the Shooter's first table whose state byte (+0xdf, the flight log's "record state": 1 prepared, 2 shot)
// is set, with its projectile ([[record+0x28]+0x40]) alive (state 2..6): the projectile's actor name, the record's state,
// its place and its model's hidden mask. Its own Shooter only, not what its equipment holds. The number written, at most max.
int coop_enemy_shots_held(uint64_t enemy, char names[][40], uint8_t st[], float pos[][3], uint8_t hid[], int max) {
    uint64_t s = enemy > 0x10000 ? coop_rd_ptr(coop_actor_comps(enemy) + 0x448) : 0, tab = s ? coop_rd_ptr(s + 0x20) : 0;
    int32_t n = 0;
    int out = 0;
    if (!tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 64) return 0;
    for (int i = 0; i < n && out < max; i++) {
        uint64_t arr = coop_rd_ptr(tab + (uint64_t)i * 0x38 + 0x10);
        int32_t cnt = 0;
        if (!arr || !coop_rd(tab + (uint64_t)i * 0x38 + 8, &cnt, 4) || cnt <= 0 || cnt > 64) continue;
        for (int k = 0; k < cnt && out < max; k++) {
            uint64_t r = arr + (uint64_t)k * 0xf8, ref = coop_rd_ptr(r + 0x28), p = ref ? coop_rd_ptr(ref + 0x40) : 0;
            uint8_t rs = 0;
            if (!coop_rd(r + 0xdf, &rs, 1) || !rs || !p || !coop_actor_live(p)) continue;
            uint64_t gmc = coop_rd_ptr(coop_actor_comps(p) + 0x280);
            hid[out] = 0;
            if (gmc) coop_rd(gmc + 0x9d, &hid[out], 1);
            pos[out][0] = pos[out][1] = pos[out][2] = 0;
            coop_rd(p + COOP_ACTOR_POS, pos[out], 12);
            coop_actor_name(p, names[out], 40);
            st[out] = rs;
            out++;
        }
    }
    return out;
}
// The live projectile of the enemy's own Shooter whose actor name is exactly name (a record prepared or shot): 1 found
int coop_enemy_shots_held_actor(uint64_t enemy, const char *name, uint64_t *out) {
    uint64_t s = enemy > 0x10000 ? coop_rd_ptr(coop_actor_comps(enemy) + 0x448) : 0, tab = s ? coop_rd_ptr(s + 0x20) : 0;
    int32_t n = 0;
    if (!tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 64) return 0;
    for (int i = 0; i < n; i++) {
        uint64_t arr = coop_rd_ptr(tab + (uint64_t)i * 0x38 + 0x10);
        int32_t cnt = 0;
        if (!arr || !coop_rd(tab + (uint64_t)i * 0x38 + 8, &cnt, 4) || cnt <= 0 || cnt > 64) continue;
        for (int k = 0; k < cnt; k++) {
            uint64_t r = arr + (uint64_t)k * 0xf8, ref = coop_rd_ptr(r + 0x28), p = ref ? coop_rd_ptr(ref + 0x40) : 0;
            uint8_t rs = 0;
            char nm[48];
            if (!coop_rd(r + 0xdf, &rs, 1) || !rs || !p || !coop_actor_live(p)) continue;
            if (strcmp(coop_actor_name(p, nm, sizeof nm), name)) continue;
            *out = p;
            return 1;
        }
    }
    return 0;
}
// ---- A held shot's aim (the tester's King Gleeok fight, 2026-11-22; history/PLAN.md "A held beam aimed as its owner's") ----------
// While a beam is held, its graph moves the shot's aim every frame with ExecuteShooterUpdateTargetPos: main+0x1bfa320(S,
// &name hash, index, &place) finds the record of that name and index in the Shooter's table (S+0x20, 0x38 a slot, records
// of 0xf8), writes the place to the record's +0xac and sets bit 0x40 of its +0xd9 [read: Ghidra]. A copy's graph does
// not run, so its record kept none of its owner's aims, and the copy's Gleeok beams went up while its owner's went down
// at the Links (that fight's mark 12). So the game that runs an enemy reads, at phase 0, each record of its own
// Shooter that is shot (state +0xdf 2) with that bit set, and tells its aim to its copies at most once every three frames
// a record and at once when it moved over 0.5 m; a copy's game makes the call itself on its own Shooter's record before
// each calc while they come (the newest kept; let go half a second after the last). Read rather than hooked: a new entry
// hook changes the header every generated function folds its test from. The census finds the node in the Gleeok's, the
// Gerudo boss's and the Electric Like Like's graphs (research R19). Only the enemy's own Shooter (not one its equipment
// holds).
typedef struct { Enid id; uint32_t key; int32_t idx; float p[3]; uint8_t pad[4]; } MAim;
#define AIMQ 24
static struct { _Atomic int cell; uint32_t key, frame; int32_t idx; float p[3]; } aimq[AIMQ];   // cell + 1; 0 free, -1 being written
static struct { uint64_t s; uint32_t key, frame; int32_t idx; float p[3]; } aim_told[32];
// (phase 0, under the enemy lock: en_shot_phase0, from coop_enemy.c coop_enemy_phase0)
static void aim_count(int owner, uint64_t s, uint32_t key, int32_t idx, const float p[3], uint32_t fr);
static _Atomic uint32_t aim_beam_n[4];   // per second: into the beam's own record when it is another, the same record, the beam's lookup empty, no beam
static void aim_owner_scan(void) {
    uint64_t me = coop_ctr_me();
    uint32_t fr = coop_sess_frame_no();
    // (cost: once every 3 frames, the rate the aims are told at, and an enemy whose last walk found no held shot only
    // every 15th; the walk reads each record of each slot of its Shooter, and a camp of archers made it a part of the
    // phase's time)
    static uint32_t held_seen[EN_N];   // the frame + 1 its last walk found a held shot, 0 none
    if (fr % 3) return;
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->owner != me || e->cell < 0) continue;
        if (!held_seen[i] && (fr + (uint32_t)i) % 15 >= 3) continue;
        if (held_seen[i] && fr - (held_seen[i] - 1) > 90) held_seen[i] = 0;
        uint64_t actor = e->actor, s = actor ? coop_rd_ptr(coop_actor_comps(actor) + 0x448) : 0, tab = s ? coop_rd_ptr(s + 0x20) : 0;
        int32_t n = 0;
        if (!tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 64) continue;
        for (int k = 0; k < n; k++) {
            uint32_t key = 0;
            int32_t cnt = 0;
            uint64_t arr = coop_rd_ptr(tab + (uint64_t)k * 0x38 + 0x10);
            if (!arr || !coop_rd(tab + (uint64_t)k * 0x38, &key, 4) || !key || !coop_rd(tab + (uint64_t)k * 0x38 + 8, &cnt, 4) || cnt <= 0 || cnt > 64) continue;
            for (int32_t idx = 0; idx < cnt; idx++) {
                uint64_t r = arr + (uint64_t)idx * 0xf8;
                uint8_t st = 0, fl = 0;
                float p[3];
                if (!coop_rd(r + 0xdf, &st, 1) || st != 2 || !coop_rd(r + 0xd9, &fl, 1) || !(fl & 0x40) || !coop_rd(r + 0xac, p, 12)) continue;
                held_seen[i] = fr + 1;
                int at = -1, old = 0, tell = 0;
                for (int j = 0; j < 32; j++) {
                    if (aim_told[j].s == s && aim_told[j].key == key && aim_told[j].idx == idx) { at = j; break; }
                    if (fr - aim_told[j].frame > fr - aim_told[old].frame) old = j;
                }
                aim_count(1, s, key, idx, p, fr);
                if (at < 0) at = old, aim_told[at].s = s, aim_told[at].key = key, aim_told[at].idx = idx, tell = 1;
                float dx = p[0] - aim_told[at].p[0], dy = p[1] - aim_told[at].p[1], dz = p[2] - aim_told[at].p[2];
                if (!tell && fr - aim_told[at].frame < 3 && dx * dx + dy * dy + dz * dz <= 0.25f) continue;
                aim_told[at].frame = fr, memcpy(aim_told[at].p, p, 12);
                MAim q;
                memset(&q, 0, sizeof q);
                q.id = e->id, q.key = key, q.idx = idx, memcpy(q.p, p, 12);
                en_send_all(ENM_AIM, &q, sizeof q);
                static _Atomic int said;
                if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: en: shot: aim: %s's held shot %08x/%d aims at %.2f %.2f %.2f: told to its copies", e->name, key, (int)idx, p[0], p[1], p[2]);
            }
        }
    }
}
int en_aim_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_AIM) return 0;
    const MAim *q = (const MAim *)m->d;
    uint64_t me = coop_ctr_me();
    if (m->len != (int)sizeof *q || !isfinite(q->p[0]) || !isfinite(q->p[1]) || !isfinite(q->p[2]) || q->idx < 0 || q->idx >= 64) return 1;
    uint32_t fr = coop_sess_frame_no();
    for (int i = 0; i < EN_N; i++) {
        if (!en_tab[i].used || !enid_eq(en_tab[i].id, q->id) || en_tab[i].owner == me || en_tab[i].cell < 0) continue;
        if (en_tab[i].owner != m->from) break;   // (only its owner aims it: an aim from another game is dropped)
        int want = en_tab[i].cell + 1, at = -1;
        for (int k = 0; k < AIMQ && at < 0; k++) {   // (the same record's slot, else a free or stale one)
            int c = atomic_load(&aimq[k].cell);
            if (c == want && aimq[k].key == q->key && aimq[k].idx == q->idx && atomic_compare_exchange_strong(&aimq[k].cell, &c, -1)) at = k;
        }
        for (int k = 0; k < AIMQ && at < 0; k++) {
            int c = atomic_load(&aimq[k].cell);
            if ((c == 0 || (c > 0 && fr - aimq[k].frame > 30)) && atomic_compare_exchange_strong(&aimq[k].cell, &c, -1)) at = k;
        }
        if (at < 0) return 1;
        aimq[at].key = q->key, aimq[at].idx = q->idx, aimq[at].frame = fr, memcpy(aimq[at].p, q->p, 12);
        atomic_store(&aimq[at].cell, want);
        break;
    }
    return 1;
}
// (the log's, once a second: how many aims the copy's game wrote, and what its beam made of the last. The beam's update,
// main+0x1d30ebc, finds its record by the shootable's lookup main+0x1bf6488, which comes back empty where the table
// slot's +0x24 holds the record's index (main+0x1bfd18c), while main+0x1bfa320 writes the record whatever that word says;
// then it turns the beam's Y axis toward R+0xac (main+0x1d31e20). So the line gives the slot's +0x24 against the index
// and the angle between the beam's Y axis and the way to the aim: under 10 degrees, it follows its owner's aim.)
static void aim_count(int owner, uint64_t s, uint32_t key, int32_t idx, const float p[3], uint32_t fr) {
    static uint32_t n[2], last_fr[2];
    n[owner]++;
    if (fr - last_fr[owner] < 60) return;
    uint32_t got = n[owner];
    n[owner] = 0, last_fr[owner] = fr;
    uint64_t tab = coop_rd_ptr(s + 0x20), slot = 0, rec = 0;
    int32_t cap = 0, cnt = 0, w24 = -1;
    if (tab && coop_rd(s + 0x2c, &cap, 4) && cap > 0 && cap <= 64)
        for (int k = 0; k < cap && !slot; k++) {
            uint32_t h = 0;
            if (coop_rd(tab + (uint64_t)k * 0x38, &h, 4) && h == key) slot = tab + (uint64_t)k * 0x38;
        }
    if (slot) coop_rd(slot + 0x24, &w24, 4), coop_rd(slot + 8, &cnt, 4);
    if (slot && idx >= 0 && idx < cnt) rec = coop_rd_ptr(slot + 0x10) + (uint64_t)idx * 0xf8;
    uint64_t ref = rec ? coop_rd_ptr(rec + 0x28) : 0, beam = ref ? coop_rd_ptr(ref + 0x40) : 0;
    float bp[3] = {0}, y[3] = {0}, deg = -1;
    uint8_t st = 0, fl = 0;
    if (rec) coop_rd(rec + 0xdf, &st, 1), coop_rd(rec + 0xd9, &fl, 1);
    if (beam && coop_rd(beam + 0x2b4, bp, 12) && coop_rd(beam + 0x2c4, &y[0], 4) && coop_rd(beam + 0x2d0, &y[1], 4) && coop_rd(beam + 0x2dc, &y[2], 4)) {
        float d[3] = {p[0] - bp[0], p[1] - bp[1], p[2] - bp[2]}, dl = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), yl = sqrtf(y[0] * y[0] + y[1] * y[1] + y[2] * y[2]);
        if (dl > 0.01f && yl > 0.01f) {
            float cs = (d[0] * y[0] + d[1] * y[1] + d[2] * y[2]) / (dl * yl);
            deg = acosf(cs < -1 ? -1 : cs > 1 ? 1 : cs) * 57.2958f;
        }
    }
    static _Atomic int said;
    char bn[48];
    if (!owner) {
        uint32_t b0 = atomic_exchange(&aim_beam_n[0], 0), b1 = atomic_exchange(&aim_beam_n[1], 0), b2 = atomic_exchange(&aim_beam_n[2], 0), b3 = atomic_exchange(&aim_beam_n[3], 0);
        static _Atomic int said_b;
        if (atomic_fetch_add(&said_b, 1) < 120)
            rt_log("coop: en: shot: aim: the copy's beams in the last second: %u aims put into the beam's own record (another than the owner's index's), %u where it is that same record, %u where the beam's lookup found none, %u with no beam", b0, b1, b2, b3);
    }
    if (atomic_fetch_add(&said, 1) < 120)
        rt_log("coop: en: shot: aim: %s: %u %s in the last second; held shot %08x/%d: its slot's +0x24 %d (the beam's lookup empty where it equals the index), record state %u flags %02x; beam %s %llx at %.2f %.2f %.2f, its Y axis %.0f degrees from the way to the aim",
               owner ? "the owner (control)" : "the copy", got, owner ? "aims read" : "writes", key, (int)idx, (int)w24, st, fl, beam ? coop_actor_name(beam, bn, sizeof bn) : "-", (unsigned long long)beam, bp[0], bp[1], bp[2], deg);
}
static void aim_beam_write(Cpu *c, uint64_t s, uint32_t key, int32_t idx, const float p[3]) {
    uint64_t tab = coop_rd_ptr(s + 0x20), rec = 0;
    int32_t cap = 0;
    if (tab && coop_rd(s + 0x2c, &cap, 4) && cap > 0 && cap <= 64)
        for (int k = 0; k < cap && !rec; k++) {
            uint32_t h = 0;
            int32_t cnt = 0;
            if (coop_rd(tab + (uint64_t)k * 0x38, &h, 4) && h == key && coop_rd(tab + (uint64_t)k * 0x38 + 8, &cnt, 4) && idx >= 0 && idx < cnt)
                rec = coop_rd_ptr(tab + (uint64_t)k * 0x38 + 0x10) + (uint64_t)idx * 0xf8;
        }
    uint64_t ref = rec ? coop_rd_ptr(rec + 0x28) : 0, beam = ref ? coop_rd_ptr(ref + 0x40) : 0, sc = beam ? coop_rd_ptr(coop_actor_comps(beam) + 0x440) : 0;
    if (!sc) { atomic_fetch_add(&aim_beam_n[3], 1); return; }
    uint64_t x[31], sp = c->sp, pc = c->pc;
    memcpy(x, c->x, sizeof x);
    uint64_t own = coop_guest_call(c, MOD_MAIN_BASE + 0x1bf6488, sc, 0, 0, 0);
    memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
    if (!own || own < 0x10000) { atomic_fetch_add(&aim_beam_n[2], 1); return; }
    if (own == rec) { atomic_fetch_add(&aim_beam_n[1], 1); return; }
    uint8_t fl = 0;
    coop_rd(own + 0xd9, &fl, 1);
    fl |= 0x40;
    memcpy((void *)(uintptr_t)(own + 0xac), p, 12);
    memcpy((void *)(uintptr_t)(own + 0xd9), &fl, 1);
    atomic_fetch_add(&aim_beam_n[0], 1);
}
void en_aim_precalc(Cpu *c, uint64_t actor, EnCell *m) {
    int cell = en_cell(m) + 1;
    uint32_t fr = coop_sess_frame_no();
    rain_precalc(c, cell - 1);   // ("A copy's beam rains nothing of its own")
    for (int k = 0; k < AIMQ; k++) {
        if (atomic_load_explicit(&aimq[k].cell, memory_order_acquire) != cell) continue;
        if (fr - aimq[k].frame > 30) { int c0 = cell; atomic_compare_exchange_strong(&aimq[k].cell, &c0, 0); continue; }   // (its owner stopped moving it)
        uint64_t of = via_actor(actor, 0), s = of ? coop_rd_ptr(coop_actor_comps(of) + 0x448) : 0;
        if (!s) continue;
        static __thread uint32_t key;
        static __thread _Alignas(16) float p[4];
        key = aimq[k].key, memcpy(p, aimq[k].p, 12), p[3] = 0;
        int32_t idx = aimq[k].idx;
        if (atomic_load_explicit(&aimq[k].cell, memory_order_acquire) != cell) continue;   // (rewritten meanwhile: the next frame's)
        {   // (the index within this Shooter's slot of that name, before the game's call writes the record it names)
            uint64_t tab = coop_rd_ptr(s + 0x20);
            int32_t cap = 0, cnt = -1;
            if (tab && coop_rd(s + 0x2c, &cap, 4) && cap > 0 && cap <= 64)
                for (int j = 0; j < cap && cnt < 0; j++) {
                    uint32_t h = 0;
                    if (coop_rd(tab + (uint64_t)j * 0x38, &h, 4) && h == key && !coop_rd(tab + (uint64_t)j * 0x38 + 8, &cnt, 4)) cnt = -1;
                }
            if (idx < 0 || cnt <= 0 || idx >= cnt) continue;
        }
        uint64_t x[31], sp = c->sp, pc = c->pc;
        memcpy(x, c->x, sizeof x);
        coop_guest_call(c, MOD_MAIN_BASE + 0x1bfa320, s, (uint64_t)(uintptr_t)&key, (uint64_t)(uint32_t)idx, (uint64_t)(uintptr_t)p);
        memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
        // The record the beam itself reads. The beam's update (main+0x1d30ebc) finds its record by its own shootable's
        // lookup, main+0x1bf6488(SC): the shooter its link names (SC+0x70), the name hash SC+0x128 and its own index
        // (main+0x1bf6fa4), through main+0x1bfd18c, which gives none where the table slot's +0x24 holds that index;
        // the call above writes the owner's record of the owner's index whatever that word says [read: Ghidra]. The
        // copy's beams pointed up while the aims were written (build/survey-parts). So the aim is also put into the
        // record the beam's own lookup returns, as main+0x1bfa320 writes one: +0xac..0xb4 and bit 0x40 of +0xd9.
        // Counted by outcome in the per-second line (aim_count).
        aim_beam_write(c, s, key, idx, p);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: en: shot: aim: the copy %llx's held shot %08x/%d aimed at its owner's %.2f %.2f %.2f", (unsigned long long)actor, key, (int)idx, p[0], p[1], p[2]);
        aim_count(0, s, key, idx, p, fr);
    }
}

// ---- A held shot at a change of owner (the tester's King Gleeok fight, 2026-11-22: "the beams seem to get stuck on
// forever", the Gleeok changing hands about 23 times in ten minutes) ------------------------------------------------------
// A held beam is a Shooter shot whose aim its action moves every frame (bit 0x40 of the record's +0xd9, "A held shot's
// aim") and whose end is that action's own sleep of the shot (main+0x1bfa698 and its kin, told to copies by
// en_shs_hook). At a change of owner neither game's action reaches that end: the game that gives the enemy away stops
// its AI where it stood (its graphs turned away), and the game that takes it over starts its brain's verb afresh (the
// scheduler's stop and start), so a beam shot before the change, the old owner's own or the new owner's replayed one,
// is held by no action in either game and stays. So at each change, in both games, each shot record of the enemy's own
// Shooter with its aim held (state +0xdf 2, +0xd9 bit 0x40) is put to sleep by the game's one-shot sleep,
// main+0x1bfa698(S, name hash, index). In the game that takes the enemy over the call goes through en_shs_hook and is
// told to the copies too. A shot in flight whose aim no action holds (an arrow, a rock) is left to land. Returns how
// many it put to sleep.
int en_shot_end_held(Cpu *c, uint64_t actor, const char *why) {
    charge_drop(c, actor, why);   // ("An arrow's charge")
    if (!actor) return 0;
    { EnCell *rm = en_cell_of(actor); if (rm) rain_owned(0, en_cell(rm)); }   // ("A copy's beam rains nothing of its own": its limit given back)
    uint64_t s = coop_rd_ptr(coop_actor_comps(actor) + 0x448), tab = s ? coop_rd_ptr(s + 0x20) : 0;
    int32_t n = 0, ended = 0;
    if (!tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 64) return 0;
    for (int k = 0; k < n; k++) {
        uint32_t key = 0;
        int32_t cnt = 0;
        uint64_t arr = coop_rd_ptr(tab + (uint64_t)k * 0x38 + 0x10);
        if (!arr || !coop_rd(tab + (uint64_t)k * 0x38, &key, 4) || !key || !coop_rd(tab + (uint64_t)k * 0x38 + 8, &cnt, 4) || cnt <= 0 || cnt > 64) continue;
        for (int32_t idx = 0; idx < cnt; idx++) {
            uint64_t r = arr + (uint64_t)idx * 0xf8;
            uint8_t st = 0, fl = 0;
            if (!coop_rd(r + 0xdf, &st, 1) || st != 2 || !coop_rd(r + 0xd9, &fl, 1) || !(fl & 0x40)) continue;
            uint64_t x[31], sp = c->sp, pc = c->pc;
            memcpy(x, c->x, sizeof x);
            int was = tl_replay;
            tl_replay = 1;   // (this file's own sleep, as the replay's: en_shs_hook lets it through on a copy)
            coop_guest_call(c, MOD_MAIN_BASE + 0x1bfa698, s, (uint64_t)key, (uint64_t)(uint32_t)idx, 0);
            tl_replay = was;
            memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
            ended++;
            static _Atomic int said;
            char nm[48];
            if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: shot: %s %llx %s: its held shot %08x/%d put to sleep", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, why, key, (int)idx);
        }
    }
    return ended;
}

// ---- A Flux Construct's block shots (move-tour-findings.md b17; the lead, 2026-11-25) -----------------------------------
// The construct's blocks are its holder parts (slots CoreBlock and Block 1 to 26, main+0x1c34fc4), and its AI nodes
// fire them: on its block-master component (main+0x1952f98, [comps+0x528]) PrepareShootBlocks (main+0x1c3af24(comp,
// n)), ShootBlock (main+0x1c3b584(comp, &target, n): the slot's live block is let go, main+0x1c38e20 mode 9, and
// launched at the target, main+0x567750), MultiShotBlock (main+0x1c3b9f0(comp, &target, n)), SideShotBlocks
// (main+0x1c3bda8(s0, comp, &target, n)), FallShootRemainingBlocks (main+0x1c3c334(comp, n)), and the flying form's
// UFORegenerateShootBlock (main+0x1c3c808(comp, n, flag)), which gives five slots a block again [read: the nodes
// main+0x25ace68, 0x25ad524, 0x25acc7c, 0x25ad714, 0x25acabc, 0x249b3b8]. A copy runs none of its nodes, so its blocks
// never flew: in the move tour's b17 (Zonau_BlockMaster_S) each UFOShot of the owner made 5 blocks and took 5 away
// about a second later, 26 made in A, which ran it from 53410, and none in B, the copy's game; the owner's notices of
// its blocks' going were answered "not here". So (NEW HOOKS on those six, a hook-list change) the game that runs the
// construct makes each call as its AI asked and sends it with its arguments (ENM_FLUXSHOT, reliable), and each copy
// makes the same call on its own component before its calc, in order: its own blocks fly from its own body at the
// owner's target. A copy's own call is refused (its nodes do not run; counted). Before each call, the owner's and the
// replay, the construct's blocks are held (coop_enemy_held.c en_held_keep_blocks), so a block's blow is its
// construct's to the contact rules. Refused on a copy: no block-master component here, a slot list that is empty, or,
// for a single shot, no slot of the shot's id in its list (the id from the table main+0x2d08b6c, as main+0x1c3b584
// looks it up); or the call came more than 4 s ago. Taken only from the construct's owner (README rule 7), and only with
// values the game's own calls take [read]: Prepare, Fall and Regenerate a count 0 to 5 (2 to 5 index the five-slot rows
// of main+0x2d08cb4, 0 and 1 the fixed slots 1, 5, 3, 6, 14) and Regenerate a flag of bit 0 alone; Shoot an index 0 to 9
// into main+0x2d08b6c; MultiShot a row 0 or 1 (it reads index row * 5 + 0..4); Side a row 2 to 5 (row - 2 indexes
// main+0x2d08cb4 and turns the shot); a target and the side shot's float finite and the target within 100 km. Each of
// the six is void and clamps its own index, and its callers read no answer (the nodes above; PrepareShootBlocks' node
// ends in it), so a refused call leaves x0 as the game's own early return does, the component. Counted: sent, taken,
// made, refused (no slot here), bad values, from another game.
typedef struct { Enid id; uint32_t fn; int32_t a, b; float f, pos[3]; uint32_t seq; } MFlux;
#define FX_PREP 0x1c3af24
#define FX_SHOOT 0x1c3b584
#define FX_MULTI 0x1c3b9f0
#define FX_SIDE 0x1c3bda8
#define FX_FALL 0x1c3c334
#define FX_REGEN 0x1c3c808
#define FXQ 64
static struct { _Atomic int cell; MFlux q; uint32_t frame; } fxq[FXQ];   // (cell + 1 when set, -1 while being written)
static _Atomic uint32_t n_fx_sent, n_fx_taken, n_fx_made, n_fx_refused, n_fx_stale, n_fx_own, n_fx_nopos, n_fx_full, n_fx_bad, n_fx_foreign;
static uint32_t fx_seq[EN_MAP_N];
static __thread int tl_flux;
static int fx_has_pos(uint32_t fn) { return fn == FX_SHOOT || fn == FX_MULTI || fn == FX_SIDE; }
static int fx_fin(float v, float lim) { return v == v && v <= lim && v >= -lim; }   // (finite and within lim)
// The values the game's own call takes (above); anything else is refused, sending or taking.
static int fx_valid(const MFlux *q) {
    switch (q->fn) {
    case FX_PREP: case FX_FALL: if (q->a < 0 || q->a > 5 || q->b) return 0; break;
    case FX_REGEN: if (q->a < 0 || q->a > 5 || (q->b & ~1)) return 0; break;
    case FX_SHOOT: if (q->a < 0 || q->a > 9) return 0; break;
    case FX_MULTI: if (q->a < 0 || q->a > 1) return 0; break;
    case FX_SIDE: if (q->a < 2 || q->a > 5 || !fx_fin(q->f, 1e3f)) return 0; break;
    default: return 0;
    }
    if (q->fn != FX_SIDE && q->f != 0.0f) return 0;
    for (int i = 0; i < 3; i++) if (!fx_fin(q->pos[i], fx_has_pos(q->fn) ? 1e5f : 0.0f)) return 0;
    return 1;
}
static const char *fx_name(uint32_t fn) {
    return fn == FX_PREP ? "prepare" : fn == FX_SHOOT ? "shoot" : fn == FX_MULTI ? "multi-shot" : fn == FX_SIDE ? "side shot" : fn == FX_FALL ? "fall shot" : "regenerate";
}
static void fx_line(const char *what, const char *name, const MFlux *q) {
    uint32_t n = atomic_load(&n_fx_sent) + atomic_load(&n_fx_taken);
    static _Atomic uint32_t said;
    uint32_t k = atomic_fetch_add(&said, 1);
    if (k < 30 || !((k + 1) % 100))
        rt_log("coop: en: flux: %s %s %s (main+%#x, %d %d, target %.1f %.1f %.1f) (sent %u, taken %u, made %u, refused %u, stale %u; a copy's own refused %u, no target %u, queue full %u, bad values %u, from another game %u; %u)", name, what, fx_name(q->fn), q->fn, q->a, q->b,
               q->pos[0], q->pos[1], q->pos[2], atomic_load(&n_fx_sent), atomic_load(&n_fx_taken), atomic_load(&n_fx_made), atomic_load(&n_fx_refused), atomic_load(&n_fx_stale), atomic_load(&n_fx_own),
               atomic_load(&n_fx_nopos), atomic_load(&n_fx_full), atomic_load(&n_fx_bad), atomic_load(&n_fx_foreign), n);
}
// (en_copy_hook, at the entry of the six) 1: refused here
int en_flux_hook(Cpu *c, uint64_t off) {
    uint64_t comp = c->x[0], actor = comp > 0x10000 ? coop_rd_ptr(comp + 0x18) : 0;
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m) return 0;
    int st = atomic_load_explicit(&m->state, memory_order_relaxed);
    if (st == EM_COPY) {
        if (tl_flux) return 0;   // (en_flux_precalc's replay)
        atomic_fetch_add(&n_fx_own, 1);
        c->x[0] = comp;   // (the game's own early return leaves its first argument there; no caller reads it)
        return 1;
    }
    if (st != EM_OWNED) return 0;
    MFlux q;
    memset(&q, 0, sizeof q);
    q.fn = (uint32_t)off;
    if (fx_has_pos(q.fn)) {
        if (!c->x[1] || !coop_rd(c->x[1], q.pos, 12)) { atomic_fetch_add(&n_fx_nopos, 1); return 0; }
        q.a = (int32_t)c->x[2];
        if (q.fn == FX_SIDE) memcpy(&q.f, &c->v[0], 4);
    } else q.a = (int32_t)c->x[1], q.b = q.fn == FX_REGEN ? (int32_t)(c->x[2] & 1) : 0;   // (Regenerate tests bit 0 alone)
    en_held_keep_blocks(actor);
    if (!fx_valid(&q)) { atomic_fetch_add(&n_fx_bad, 1); return 0; }   // (the game makes it here; not sent)
    coop_lock_wait(&en_lock);   // (an AI thread: the table and the outbox are the co-op tick's)
    int16_t ei = atomic_load(&m->en);
    if (ei >= 0 && en_tab[ei].used) {
        q.id = en_tab[ei].id, q.seq = ++fx_seq[en_cell(m)];
        en_send_all(ENM_FLUXSHOT, &q, sizeof q);
        atomic_fetch_add(&n_fx_sent, 1);
        fx_line("makes", en_tab[ei].name, &q);
    }
    plat_mutex_unlock(&en_lock);
    return 0;
}
// (the enemy reader, the net thread) queued for the copy of that enemy here
int en_flux_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_FLUXSHOT) return 0;
    const MFlux *q = (const MFlux *)m->d;
    if (m->len != (int)sizeof *q) return 1;
    if (!fx_valid(q)) { atomic_fetch_add(&n_fx_bad, 1); return 1; }
    uint32_t now = coop_sess_frame_no();
    for (int k = 0; k < FXQ; k++) {   // (one older than 240 frames was never made: its copy stopped; freed, as en_shs_msg frees)
        int c = atomic_load(&fxq[k].cell);
        if (c > 0 && now - fxq[k].frame > 240 && atomic_compare_exchange_strong(&fxq[k].cell, &c, 0)) atomic_fetch_add(&n_fx_stale, 1);
    }
    uint64_t me = coop_ctr_me();
    for (int i = 0; i < EN_N; i++) {
        if (!en_tab[i].used || !enid_eq(en_tab[i].id, q->id) || en_tab[i].owner == me || en_tab[i].cell < 0 || en_tab[i].cell >= EN_MAP_N) continue;
        if (en_tab[i].owner != m->from) { atomic_fetch_add(&n_fx_foreign, 1); break; }   // (only the construct's owner fires it: README rule 7)
        int put = 0;
        for (int k = 0; k < FXQ && !put; k++) {
            int z = 0;
            if (!atomic_compare_exchange_strong(&fxq[k].cell, &z, -1)) continue;
            fxq[k].q = *q, fxq[k].frame = coop_sess_frame_no();
            atomic_store(&fxq[k].cell, en_tab[i].cell + 1);
            put = 1;
        }
        if (put) atomic_fetch_add(&n_fx_taken, 1);
        else atomic_fetch_add(&n_fx_full, 1);
        break;
    }
    return 1;
}
static int fx_slot_here(uint64_t comp, uint32_t fn, int32_t a) {   // the component has slots, and for a single shot one of the shot's id
    uint64_t ring = coop_rd_ptr(comp + 0x80);
    int32_t cap = 0, start = 0, cnt = 0;
    if (!ring || !coop_rd(comp + 0x88, &cap, 4) || !coop_rd(comp + 0x8c, &start, 4) || !coop_rd(comp + 0x90, &cnt, 4) || cnt <= 0 || cap <= 0 || cnt > 256) return 0;
    if (fn != FX_SHOOT) return 1;
    int32_t want = 0;
    if (!coop_rd(MOD_MAIN_BASE + 0x2d08b6c + 4ull * (uint32_t)((uint32_t)a > 9 ? 0 : a), &want, 4)) return 0;
    for (int k = 0; k < cnt; k++) {
        int32_t i = start + k, v = 0;
        if (i >= cap) i -= cap;
        if (coop_rd(ring + 4ull * (uint32_t)i, &v, 4) && v == want) return 1;
    }
    return 0;
}
// A regenerate is half of its node's work. The UFO form's regenerate node (enter main+0x249b3b8, update main+0x249b400)
// keeps the count it was given at node+0x20 and its flag byte at [node+0x28], calls main+0x1c3c808 once as it enters,
// which discards each of those slots' fallen blocks (it attaches the block back, sets the block's own blackboard bool
// IsDisconnectFromParent and lets the slot's link go, main+0x1c3c9e0 and main+0x1c39bb8), and then calls
// main+0x1c3cb04(component, the count, the flag) at each of its updates until it answers true, which gives each of
// those slots its block again (main+0x1c3cfb8 per slot, which tests the block's IsRelated) [read: the lifted node and
// Ghidra]. The copy was given the first call alone, so its slots were emptied and never filled: in build/moves-r1
// (Zonau_BlockMaster_S, the re-tour on main bebe77623) the owner's every regenerate made 5 blocks at the UFO and took the
// 5 fallen ones away 1.4 s later, while the copy, from its take-over at 87293, made none and took away none after
// 87296, its fallen blocks left strewn on the ground (the tester's "VERY desynced"; B's picture at 125004 against A's).
// So the copy runs the node's update after a replayed regenerate: main+0x1c3cb04 with the same count and flag at each
// pre-calc until it answers true, for at most FX_REFILL_MAX pre-calcs, ended by the next regenerate (which starts its
// own). Its three float arguments the node does not set (it passes whatever its float registers hold; only a block in
// state 6 reads them, main+0x1c3d798): 0 here [guess: their meaning not read]. Counted.
// And the blocks it waits for are made here (history/PLAN.md D74). Its step main+0x1c3cfb8 asks the slot's entry whether its child lives
// (vtable +0x30, main+0x4a246c) and answers false with none; it makes none. The owner's are made within 0.1 s of the regenerate
// (five mk lines a tenth of a second after each of four, build/night-moves/Zonau_BlockMaster_D, the create node never run for
// them), by its holder's own update [inferred], which a copy's reduced calc does not run: the copy made none and each refill stood
// 600 pre-calcs ("stopped unfinished", 4 of 4). So each empty entry of the slots the refill goes through (the component's ring of
// slot numbers +0x80, +0x88, +0x8c, +0x90; the numbers of main+0x2d08bb8 with the flag, else main+0x2d08cb4's five for the count)
// is asked as the create node asks one: +0x38 (no live child and no create under way: main+0x1b12484), then +0x40 (main+0xd17b38),
// three times 30 pre-calcs apart at most. The entries are the holder's under two keys, index 0 the first (main+0x1c34fc4).
#define FX_REFILL 0x1c3cb04
#define FX_REFILL_MAX 600
// The refill puts blocks into the construct's slots and launches none: the slots' blocks are the construct's to the
// contact rules at each rebuild of the held set (coop_enemy_held.c held_rebuild, held_blocks), and the 3 s keep that
// precedes each replayed call (en_held_keep_blocks) is for a block that leaves its slot within the rebuild's quarter
// second [read]. So no keep is needed before each refill step; one is made as a refill ends, so the blocks it put in
// are the construct's at once rather than at the next rebuild.
static struct { uint64_t actor; Enid id; int32_t n, flag; uint32_t frames, start; uint8_t on; } fx_refill[EN_MAP_N];   // (start: the session frame of its regenerate)
static _Atomic uint32_t n_fx_refill_start, n_fx_refill_done, n_fx_refill_timeout, n_fx_made_block;
static void fx_refill_make(Cpu *c, uint64_t actor, uint64_t comp, int32_t n, int32_t flag) {
    uint64_t ring = coop_rd_ptr(comp + 0x80);
    int32_t cap = 0, start = 0, cnt = 0, want[16] = {0};
    flag &= 1;
    int nw = flag ? 16 : 5;
    if (!ring || !coop_rd(comp + 0x88, &cap, 4) || !coop_rd(comp + 0x8c, &start, 4) || !coop_rd(comp + 0x90, &cnt, 4) || cnt <= 0 || cap <= 0 || cnt > 256) return;
    if (flag ? !coop_rd(MOD_MAIN_BASE + 0x2d08bb8, want, 64)
             : !coop_rd(MOD_MAIN_BASE + 0x2d08cb4 + 0x14ull * (uint32_t)(n >= 2 && n < 6 ? n - 2 : 0), want, 20)) return;   // (0 and 1 too: 1, 5, 3, 6, 14, the first row)
    uint64_t ta = tl_act_actor;
    tl_act_actor = 0;
    for (int k = 0; k < nw; k++)
        for (int s = 0; s < cnt; s++) {
            int32_t i = start + s, v = 0;
            if (i >= cap) i -= cap;
            if (!coop_rd(ring + 4ull * (uint32_t)i, &v, 4) || v != want[k]) continue;
            uint64_t e = coop_guest_call(c, MOD_MAIN_BASE + 0x1c34fc4, comp, (uint64_t)(uint32_t)s, 0, 0), vt = e > 0x10000 ? coop_rd_ptr(e) : 0;
            uint64_t f38 = vt ? coop_rd_ptr(vt + 0x38) : 0, f40 = vt ? coop_rd_ptr(vt + 0x40) : 0;
            if (f38 < MOD_MAIN_BASE || f38 >= MOD_MAIN_BASE + 0x2c00000 || f40 < MOD_MAIN_BASE || f40 >= MOD_MAIN_BASE + 0x2c00000) break;
            if ((coop_guest_call(c, f38, e, 0, 0, 0) & 1) && (coop_guest_call(c, f40, e, actor, 0, 0) & 1)) atomic_fetch_add(&n_fx_made_block, 1);
            break;
        }
    tl_act_actor = ta;
}
static void fx_refill_tick(Cpu *c, uint64_t actor, EnCell *m, int cell, const char *nm) {
    if (!fx_refill[cell].on) return;
    uint64_t comp = coop_rd_ptr(coop_actor_comps(actor) + 0x528);
    int16_t ei = atomic_load(&m->en);
    // (another enemy on the cell, by its actor or its id as the calls below are checked, or a refill left from before
    // this copy ran as its owner a while: dropped)
    if (!comp || fx_refill[cell].actor != actor || ei < 0 || !en_tab[ei].used || !enid_eq(en_tab[ei].id, fx_refill[cell].id) ||
        coop_sess_frame_no() - fx_refill[cell].start > 2 * FX_REFILL_MAX) { fx_refill[cell].on = 0; return; }
    __uint128_t v[3] = {c->v[0], c->v[1], c->v[2]};
    memset(&c->v[0], 0, sizeof c->v[0] * 3);
    int was = tl_flux;
    tl_flux = 1;
    if (fx_refill[cell].frames % 30 == 5 && fx_refill[cell].frames < 90) fx_refill_make(c, actor, comp, fx_refill[cell].n, fx_refill[cell].flag);
    uint64_t done = coop_guest_call(c, MOD_MAIN_BASE + FX_REFILL, comp, (uint64_t)(uint32_t)fx_refill[cell].n, (uint64_t)(uint32_t)fx_refill[cell].flag, 0) & 1;
    tl_flux = was;
    c->v[0] = v[0], c->v[1] = v[1], c->v[2] = v[2];
    fx_refill[cell].frames++;
    if (!done && fx_refill[cell].frames < FX_REFILL_MAX) return;
    fx_refill[cell].on = 0;
    en_held_keep_blocks(actor);   // (above: its blocks the construct's at once)
    uint32_t k = atomic_fetch_add(done ? &n_fx_refill_done : &n_fx_refill_timeout, 1) + 1;
    static _Atomic uint32_t said;
    if (atomic_fetch_add(&said, 1) < 40 || !(k % 100))
        rt_log("coop: en: flux: the copy %s %llx: its regenerate's refill (count %d, flag %d) %s after %u pre-calcs (%u started, %u done, %u stopped at %d; %u blocks asked for, in all)", nm, (unsigned long long)actor, fx_refill[cell].n,
               fx_refill[cell].flag, done ? "done" : "stopped unfinished", fx_refill[cell].frames, atomic_load(&n_fx_refill_start), atomic_load(&n_fx_refill_done), atomic_load(&n_fx_refill_timeout), FX_REFILL_MAX, atomic_load(&n_fx_made_block));
}
// (the copy's pre-calc) its owner's calls, oldest first
void en_flux_precalc(Cpu *c, uint64_t actor, EnCell *m) {
    int cell = en_cell(m) + 1;
    {   // (the refill of a regenerate made earlier, before this frame's calls: a new regenerate below starts its own)
        int16_t ei = atomic_load(&m->en);
        fx_refill_tick(c, actor, m, cell - 1, ei >= 0 && en_tab[ei].used ? en_tab[ei].name : "?");
    }
    for (int round = 0; round < FXQ; round++) {
        int best = -1;
        for (int k = 0; k < FXQ; k++)
            if (atomic_load(&fxq[k].cell) == cell && (best < 0 || (int32_t)(fxq[k].q.seq - fxq[best].q.seq) < 0)) best = k;
        if (best < 0) return;
        MFlux q = fxq[best].q;
        uint32_t age = coop_sess_frame_no() - fxq[best].frame;
        atomic_store(&fxq[best].cell, 0);
        int16_t ei = atomic_load(&m->en);
        char nm[48];
        snprintf(nm, sizeof nm, "%s", ei >= 0 && en_tab[ei].used ? en_tab[ei].name : "?");
        if (ei < 0 || !en_tab[ei].used || !enid_eq(en_tab[ei].id, q.id)) continue;   // (another enemy's, which had the cell)
        if (age > 240) { atomic_fetch_add(&n_fx_stale, 1); fx_line("its owner's, too old: left", nm, &q); continue; }
        if (!fx_valid(&q)) { atomic_fetch_add(&n_fx_bad, 1); continue; }   // (checked on taking; again where it is made)
        uint64_t comp = coop_rd_ptr(coop_actor_comps(actor) + 0x528);
        if (!comp || !fx_slot_here(comp, q.fn, q.a)) { atomic_fetch_add(&n_fx_refused, 1); fx_line("its owner's, no such slot here: refused", nm, &q); continue; }
        static __thread float tgt[4];
        memcpy(tgt, q.pos, 12);
        en_held_keep_blocks(actor);
        int was = tl_flux;
        tl_flux = 1;
        if (q.fn == FX_SIDE) {
            __uint128_t v0 = c->v[0];
            memset(&c->v[0], 0, sizeof c->v[0]);
            memcpy(&c->v[0], &q.f, 4);
            coop_guest_call(c, MOD_MAIN_BASE + q.fn, comp, (uint64_t)(uintptr_t)tgt, (uint64_t)(uint32_t)q.a, 0);
            c->v[0] = v0;
        } else if (fx_has_pos(q.fn)) coop_guest_call(c, MOD_MAIN_BASE + q.fn, comp, (uint64_t)(uintptr_t)tgt, (uint64_t)(uint32_t)q.a, 0);
        else coop_guest_call(c, MOD_MAIN_BASE + q.fn, comp, (uint64_t)(uint32_t)q.a, (uint64_t)(uint32_t)q.b, 0);
        tl_flux = was;
        atomic_fetch_add(&n_fx_made, 1);
        fx_line("its owner's, made on the copy:", nm, &q);
        if (q.fn == FX_REGEN) {   // (its node's update next: the refill, above)
            fx_refill[cell - 1].actor = actor, fx_refill[cell - 1].id = q.id, fx_refill[cell - 1].n = q.a, fx_refill[cell - 1].flag = q.b, fx_refill[cell - 1].frames = 0, fx_refill[cell - 1].start = coop_sess_frame_no(), fx_refill[cell - 1].on = 1;
            atomic_fetch_add(&n_fx_refill_start, 1);
        }
    }
}
