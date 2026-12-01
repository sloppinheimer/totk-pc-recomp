// Co-op: the sky dragons' flight, one dragon each in every game (docs/coop/dragons.md, piece 1).
//
// What the game does [read: docs/coop/dragons.md and the decompiles named there]. Each of the four dragons is
// one placed actor (Enemy_Dragon_Fire, _Ice, _Electric, _Light_001) on its rail. Its Dragon component, [actor+0x228] +
// 0x1e0 (main+0x1951660 reads it there; comp+0x18 is its actor), moves it in its own calc (main+0x4ed370 ->
// main+0x502288): in mode 1 (comp+0xf8, set by main+0xc3c9e0) its rail mover M = [comp+0x40] advances (main+0x5ed20c,
// main+0x5edb58) and the dragon's body is put at the mover's pose. The mover: M+0x4c bit 0 it runs; M+0x28 its rail
// follower F (F+0 flags, bit 0 backwards; F+4 = M+0x2c the rail parameter t, a float whose whole part is the point
// index; F+8 = M+0x30 the rail: +0x10 its point count, +0x40 closed, +0x41 enabled); M+0x20 the game-data flag of the
// rail's IsEnabledGameDataFlagName (main+0xcda7dc), 0 none; [M+0x18] its pose block P (P+0x24 the place, P+0x30 the
// speed in metres a second). Each update advances t by the speed over the rail's tangent, at most one point a frame,
// wrapping on a closed rail (main+0x5ee7bc), and, near the rail, puts the pose at the rail's place and tangent at t;
// farther, it steers toward that place (main+0x1c6d264). The place is the game's own in each game, from its own save
// (DragonMgrParam IsWritePosToGameData), so each game had its own dragons, apart.
//
// What this file does. The game whose Link is nearest a dragon runs it (its owner); every game that has the dragon
// loaded sends its Link's distance to it, and the owner its rail state, ten times a second (ENM_DRAGON, latest-only).
// A game that does not run it keeps its own dragon flying by its own mover and only trims its rail parameter toward the
// owner's, predicted to the owner's present (its clock, coop_sess_clock): at most a fifth of the frame's own advance
// each frame, so the dragon (and a Link standing on it) is never moved at once while this game's Link is near. Far off
// the owner's (more than two seconds of flight) and with this game's Link more than 300 m away, t is put at the
// owner's: the mover's own steer brings the dragon back onto the rail there. Only t is written (4 bytes, the mover's
// own field): its speed, the pose and the spine are its own update's.
//
// The Light Dragon (Enemy_Dragon_Light_001, since 2026-11-25): its mover's rail is one of five, each with a game-data
// flag (IsEnabled_*Rail_For_DragonLight) that each game's own quest sets, and every tenth frame the mover takes the
// nearest enabled one (main+0x5ed5b0). So each game states its rail's flag hash (M+0x20, the same in every game), and a
// game follows the owner only on the same rail; on another (the two players' quests apart) its dragon flies its own,
// counted. The Master Sword on its head and its events are each game's own (the tester's rule of 2026-11-25: each
// player follows the story in their own game); Enemy_Dragon_Light_002, the event's dragon (category System, no parts,
// placed once: research enemy/gaps/R3-data), is not taken. Its free flight (mode 2) is left as for the others.
// Left out on purpose, each counted: a dragon in mode 2 (a free flight) or with its mover off in either game; a rail
// whose point count, closed flag, direction or flag differ from the owner's. The parts and the back items: dr_items
// below. On by default (the lead's word, 2026-11-25: the tester's play judges it by its counts).
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

#define DR_N 4                                   // Fire, Ice, Electric, Light
#define DR_KEY 0x4452414730000000ull             // "DRAG0" | its index: the latest-only slot's key
#define DR_COMP 0x1e0                            // the Dragon component in the actor's component table
#define DR_FAR_LINK 300.f                        // a put at once only with this game's Link farther than this
#define DR_HYST 50.f                             // another game takes a dragon over when its Link is this much nearer
static const char *const dr_name[DR_N] = { "Enemy_Dragon_Fire", "Enemy_Dragon_Ice", "Enemy_Dragon_Electric", "Enemy_Dragon_Light_001" };

#define DR_RATE_MAX 50.f   // points a second: no dragon's rail is flown faster (its own rate is held to it too)
#define DR_SLOTS 128   // (a ride id's slot is 8 bits)
typedef struct {
    uint64_t key;          // DR_KEY | index (the slot)
    uint64_t inc;          // the sender's incarnation (coop_ctr_me)
    int64_t ns;            // the sender's frame stamp (coop_sess_frame_ns) of this state
    float dist;            // the sender's Link to the dragon, metres (1e9: no Link)
    float t, rate;         // its rail parameter and its rate (points a second), when it runs it
    uint16_t count;        // its rail's point count
    uint8_t closed, back;  // its rail closed; its follower backwards (F+0 bit 0)
    uint8_t mode, runs;    // the component's mode; 1 the mover runs (M+0x4c bit 0)
    uint8_t owns, rider;   // 1 the sender runs this dragon; 1 the sender's Link stands on it
    uint16_t drops;        // the parts its own dragon has dropped in this session (dr_items)
    uint16_t hold_min;     // the minutes its dragon's next part is held off for, on the sender's clock
    uint16_t bind;         // the back items the sender's Link took from its dragon this session (bit k: point Item_0k+1)
    uint8_t bind_ok, pad;  // 1 (a state with the items)
    uint32_t rail;         // its rail's game-data flag hash (M+0x20; 0 a rail with none): the Light Dragon's five rails told apart
    uint32_t pad2;
} MDragon;

typedef struct {
    uint64_t actor;        // this game's dragon (0 none loaded)
    uint64_t owner;        // the incarnation that runs it, as this game decided (0 none yet)
    float t_prev; int64_t ns_prev; float rate;   // this game's own last t, its frame and its rate (for its own sends)
    uint32_t say;          // its lines so far
    _Atomic int follow_id; // the relay id of the game whose dragon this one follows now, 0 none (the shots ask it)
    int nb; uint64_t body[DR_SLOTS];   // its bodies by slot, 0 an empty one (coop_life.c coop_life_entity_bodies), read again each second at phase 0
    int said_nb;                       // (the slot count last logged)
    uint32_t pose_frame[DR_SLOTS]; float pose_prev[DR_SLOTS][3], pose_now[DR_SLOTS][3];   // (a body's place this frame and the last: its lead)
    // Its parts and back items (dr_items, on the dragon's thread; dr_items_decide at phase 0). The words between the two
    // are atomic: what this game's dragon shows, and what phase 0 asks the dragon's thread to do.
    uint32_t tm_min; int tm_have; uint32_t tm_wrote;   // (dragon's thread) its next-drop time as last seen; the minute this file wrote
    uint32_t hold_to, hold_len; uint64_t tm_actor;      // (dragon's thread) the minute this file held it off to and for how long, kept through a reload; the actor whose timer it is (its address and its number)
    uint32_t note_frame;                                // (dragon's thread) the frame a part's drop was last noted
    uint16_t bind_last; int bind_last_ok;               // (dragon's thread) the present mask last seen, and whether this file changed it since
    _Atomic uint32_t drops, hold_min;                   // what it shows: its own drops, the minutes its next is held off
    _Atomic uint32_t want_hold, want_hold_sn;           // phase 0's word: hold the next drop off for want_hold minutes (a new serial each time)
    uint32_t done_hold_sn;                              // (dragon's thread)
    _Atomic uint32_t taken_here, taken_there;           // the back items this game's Link took this session, and the other games' (kept)
    uint32_t bind_at[12]; uint16_t bind_false;          // (dragon's thread) when this Link took it; its Bool since seen false
    uint8_t bind_true[12];                              // ... and how often in a row it read true after that
    uint16_t seen_bind[COOP_MAX_PLAYERS + 1], kept_bind;   // (phase 0) each peer's taken points as last stated, kept when it has gone; what a game before this one in its slot had taken
    uint16_t seen_drops[COOP_MAX_PLAYERS + 1];          // (phase 0) each peer's last drop count
    uint8_t seen_have[COOP_MAX_PLAYERS + 1];
    uint64_t seen_inc[COOP_MAX_PLAYERS + 1];            // (phase 0) the incarnation whose count it is: another in that slot starts again
} Dr;
static Dr dr[DR_N];
static _Atomic uint32_t n_sent, n_taken, n_trim, n_put, n_skip_mode, n_skip_rail, n_owner, n_bad;

// For the shots (coop_enemy_shot.c): which dragon a is (-1 none); whether this game runs dragon i; the game it
// follows (0 none). Read from the actors' threads: words written at phase 0.
int coop_dragon_index(uint64_t a) {
    for (int i = 0; a && i < DR_N; i++) if (dr[i].actor == a) return i;
    return -1;
}
int coop_dragon_runs_here(int i) { return i >= 0 && i < DR_N && (!dr[i].owner || dr[i].owner == coop_ctr_me()); }
int coop_dragon_copy_peer(int i) { return i >= 0 && i < DR_N ? atomic_load(&dr[i].follow_id) : 0; }
// Whether a is one of this game's dragons (coop_enemy_copy.c support_of: what this Link stands on).
int coop_dragon_is(uint64_t a) {
    for (int i = 0; a && i < DR_N; i++) if (dr[i].actor == a) return 1;
    return 0;
}

// This game's dragon i: found again once a second from the live enemies (coop_world.c), each checked by its
// component's own actor.
static void find_dragons(void) {
    extern uint64_t coop_world_enemies[512];
    extern int coop_world_n_enemies;
    uint64_t found[DR_N] = {0};
    int n = coop_world_n_enemies;
    if (n > 512) n = 512;
    for (int k = 0; k < n; k++) {
        uint64_t a = coop_world_enemies[k];
        char nm[48];
        int32_t st = 0;
        if (!a || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) continue;
        coop_actor_name(a, nm, sizeof nm);
        for (int i = 0; i < DR_N; i++)
            if (!strcmp(nm, dr_name[i])) {
                uint64_t comp = coop_rd_ptr(en_comps(a) + DR_COMP);
                if (comp && coop_rd_ptr(comp + 0x18) == a) found[i] = a;
            }
    }
    for (int i = 0; i < DR_N; i++) {
        if (found[i] != dr[i].actor && coop_debug())
            rt_log("coop: dragon: %s %s (%llx)", dr_name[i], found[i] ? "here" : "gone here", (unsigned long long)found[i]);
        if (found[i] != dr[i].actor) dr[i].actor = found[i], dr[i].ns_prev = 0;
    }
}

// Its mover's state now. 0: not readable (no actor, no component, no mover, no rail).
typedef struct { uint64_t M; float t, speed, pos[3]; uint32_t rflag; uint16_t count; uint8_t closed, back, mode, runs, flagged; } DrNow;
static int dragon_now(uint64_t a, DrNow *o) {
    memset(o, 0, sizeof *o);
    uint64_t comp = a ? coop_rd_ptr(en_comps(a) + DR_COMP) : 0;
    if (!comp || coop_rd_ptr(comp + 0x18) != a) return 0;
    int32_t mode = 0;
    uint8_t fl = 0, f0 = 0, closed = 0, enabled = 0;
    uint32_t cnt = 0, flag = 0;
    uint64_t M = coop_rd_ptr(comp + 0x40), P = M ? coop_rd_ptr(M + 0x18) : 0, rail = M ? coop_rd_ptr(M + 0x30) : 0;
    if (!M || !P || !rail || !coop_rd(comp + 0xf8, &mode, 4) || !coop_rd(M + 0x4c, &fl, 1) || !coop_rd(M + 0x28, &f0, 1) ||
        !coop_rd(M + 0x2c, &o->t, 4) || !coop_rd(M + 0x20, &flag, 4) || !coop_rd(P + 0x30, &o->speed, 4) || !coop_rd(P + 0x24, o->pos, 12) ||
        !coop_rd(rail + 0x10, &cnt, 4) || !coop_rd(rail + 0x40, &closed, 1) || !coop_rd(rail + 0x41, &enabled, 1) || !enabled || !cnt || cnt > 4096 ||
        !isfinite(o->t))
        return 0;
    o->M = M, o->count = (uint16_t)cnt, o->closed = closed != 0, o->back = f0 & 1, o->mode = (uint8_t)(mode & 0xff), o->runs = fl & 1, o->flagged = flag != 0, o->rflag = flag;
    return 1;
}

// t put on a closed rail of count points: in [0, count). (fmodf, not a loop: a huge t from a packet or a frame would
// loop for ever on phase 0; the lead's review.)
static float rail_wrap(float t, int count) {
    if (count <= 0 || !isfinite(t)) return 0;
    float w = fmodf(t, (float)count);
    if (w < 0) w += (float)count;
    return w >= (float)count ? 0 : w;
}
// The step from a to b on the rail, in points: on a closed rail the shorter way round.
static float rail_step(float a, float b, int count, int closed) {
    float d = b - a;
    if (closed && count > 0) {
        d = rail_wrap(d, count);
        if (d > count * 0.5f) d -= (float)count;
    }
    return d;
}

static float link_dist(uint64_t a) {
    uint64_t me = coop_player_actor();
    float p[3], q[3];
    if (!me || !a || !coop_rd(me + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_POS, q, 12)) return 1e9f;
    float dx = p[0] - q[0], dy = p[1] - q[1], dz = p[2] - q[2];
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

// The record of a dragon's body slots (TOTK_COOP_DEBUG=1, when their count changes): the count, the empty slots, and
// each slot's distance from slot 0 in tenths of a metre, so two games' lines show whether their slots are the same
// bodies (a different order shows as different distances; the spine's bend moves them a little).
static int body_pose_rd(uint64_t body, float p[3], float r[9]);
static void body_list_say(int i) {
    char line[900];
    int at = snprintf(line, sizeof line, "coop: dragon: %s bodies: %d slots; empty:", dr_name[i], dr[i].nb);
    for (int k = 0; k < dr[i].nb && at < (int)sizeof line - 8; k++) if (!dr[i].body[k]) at += snprintf(line + at, sizeof line - (size_t)at, " %d", k);
    at += snprintf(line + at, sizeof line - (size_t)at, "; from slot 0 (dm):");
    float p0[3], r0[9], p[3], r[9];
    int have0 = body_pose_rd(dr[i].body[0], p0, r0);
    for (int k = 0; k < dr[i].nb && at < (int)sizeof line - 8; k++) {
        float d = -1;
        if (have0 && body_pose_rd(dr[i].body[k], p, r)) d = sqrtf((p[0] - p0[0]) * (p[0] - p0[0]) + (p[1] - p0[1]) * (p[1] - p0[1]) + (p[2] - p0[2]) * (p[2] - p0[2]));
        at += snprintf(line + at, sizeof line - (size_t)at, " %d", d < 0 ? -1 : (int)(d * 10.f + 0.5f));
    }
    rt_log("%s", line);
}

// ---- Its parts and its back items, one world (docs/coop/dragons.md, design 5) -------------------------------------
// What the game does [read]. The Dragon component's update (main+0x4ed370) runs its drop module DM = [comp+0x48]
// (main+0x4f32ac -> main+0x4f33b8, skipped while comp+0x19c2 is set) with the Link's distance:
//  - A part (main+0x1c6a7c0): within 300 m, when its next-drop time has come (DM+0x28 {u32 minute, i32 second} on the
//    game's clock, [[main+0x3a83968]+0xd0] vcall +0x30, in minutes; remaining = the minute - now), a hit on the dragon
//    by this game's Link (main+0x1c6b0dc: the sensor's hit list, an attacker of type 6, or of type 12 whose shooter is
//    6) drops one: its kind by the hit body's material (1 Fang, 2 Claw, 3 Horn, else 4 Scale: the strings at
//    main+0x36833d0), made by the holder at the hit place, and the next-drop time set ahead by the param's interval and
//    written to the save (GameDataHashNextItemDropTime). Dragon_IsDropItemProhibit is only "that time has not come".
//  - The back items (main+0x1c6ab44): twelve points (Item_01..12), each a progress-save Bool behind the struct
//    BindPointRespawnGameDataHash (DM+0x32f0; members the points' bone hashes, default true). Within 80 m, on coming
//    in range (DM+0x99 0) the Bools are read into DM+0x9a; a point there whose item is not made yet is made (DM+0x9c
//    made, DM+0x9e asked; slots at DM+0xb8, 0x18 bytes, +8 the holder's object, vcall +0x38 "gone", +0x68 let go);
//    a made item that went (picked up) clears its point and writes its Bool false (main+0x1c6bc38). Out of range every
//    item is let go. Nothing puts a Bool back while in range [read: no other writer in the module]. Its reset type 0x150
//    (bits 4, 6, 8) is not the Blood Moon's (bit 3) [read: docs/coop/facts/engine.md]; what asks for bit 8 is not read.
// What this file does (the lead's rule, 2026-11-24: no game writes another player's save):
//  - Parts: a part drops in the game whose own Link's hit makes one, by that game's own next-drop time [read: the
//    other games' stand-ins have no hits there, and no other game's timer is asked]. It is noted as a drop
//    (coop_enemy_loot.c coop_enemy_loot_note_drop: the name by the kind, the hit place), so the object mirror makes
//    it this game's made object and announces it: the others make a copy of it. Each game states how many it has
//    dropped and the minutes its next is held off; a game that sees another's count rise holds its own next drop off
//    as long (DM+0x28 set to its own clock's now plus those minutes: the timer in memory, not its save), so a hit in
//    the other game within that time drops nothing (refused, counted). Two hits in two games within one state's time
//    (0.1 s) each drop one: counted as a double.
//  - Back items: hidden until the taker's own save has the point again, never written. Each game states the points its own Link took in this
//    session (the module's own pickup, which writes its own save's Bool as the game does); every game keeps the union
//    of all the games' takes and shows those points empty: a made item there is let go (the module's own let-go) and
//    its point's bit cleared in DM+0x9a only. The module reads DM+0x9a again from the save's Bools only on coming in
//    range (DM+0x99 0) [read: main+0x1c6ab44, not each frame], so that read is done here first, once in ten frames
//    while out of range or entering: DM+0x9a set to the Bools (main+0x1c6bb74) less the taken points and DM+0x99 to
//    1, and the module makes only the rest. Out of range the module clears DM+0x99 again and lets its items go.
//    The bound items are no objects of the mirror's (coop_dragon_bind_name, coop_players.c prop_skip): each game has
//    its own twelve.
#define DM_MOD 0x48
#define DM_TIMER 0x28
#define DM_HOLDOFF 0x19c2    // (comp+) the module skipped
#define FN_PART_HIT 0x1c6b0dc
#define FN_BIND_HAS 0x1c6bb74
#define CLOCK_G 0x3a83968
#define BIND_N 12
static const char *const part_name[DR_N][5] = {   // by kind: 1 Fang, 2 Claw, 3 Horn, 4 Scale (each pack's ActorHolderParam)
    {"", "Item_Enemy_47", "Item_Enemy_39", "Item_Enemy_211", "Item_Enemy_38"},
    {"", "Item_Enemy_51", "Item_Enemy_50", "Item_Enemy_212", "Item_Enemy_49"},
    {"", "Item_Enemy_55", "Item_Enemy_54", "Item_Enemy_213", "Item_Enemy_53"},
    {"", "Item_Enemy_160", "Item_Enemy_159", "Item_Enemy_214", "Item_Enemy_158"}};   // (the Light Dragon's: research enemy/gaps/R3-data q1_child_actors.tsv)
static const char *const bind_name[DR_N] = {"Item_Enemy_228", "Item_Enemy_229", "Item_Enemy_230", "Item_Enemy_231"};
static _Atomic uint32_t n_part_own, n_part_noted, n_part_refused, n_part_held, n_part_twice, n_bind_mine, n_bind_off, n_bind_masked;
static _Atomic uint32_t peer_drop_frame;   // (the frame another game's drop was last seen: one here within a second is a double)

// A name that is one of the dragons' back items (the object mirror sends none: each game has its own twelve).
int coop_dragon_bind_name(const char *nm) {
    if (!nm || strncmp(nm, "Item_Enemy_2", 12)) return 0;
    for (int i = 0; i < DR_N; i++) if (!strcmp(nm, bind_name[i])) return 1;
    return 0;
}

// Phase 0: what the peers' states ask of this game's dragon i: another's drop to hold this game's next off for, and
// the back items another game's Link took (kept for the session, also after that game has gone).
static void dr_items_decide(int i, const MDragon *got, const uint8_t *ok) {
    Dr *d = &dr[i];
    uint32_t frame = coop_sess_frame_no();
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        if (!ok[id]) continue;
        const MDragon *m = &got[id];
        // (a player who left and another, or the same one after a restart, in that slot: its count is not the last one's,
        // so its first state only records it; the lead's review of a34829098)
        if (d->seen_inc[id] != m->inc) d->seen_have[id] = 0, d->seen_inc[id] = m->inc, d->kept_bind |= d->seen_bind[id], d->seen_bind[id] = 0;
        if (d->seen_have[id] && m->drops != d->seen_drops[id] && m->hold_min) {   // another game dropped one: hold this game's next off as long
            // (at most a day: a hold is no longer than the param's interval, and a number from a packet holds nothing longer)
            atomic_store(&d->want_hold, m->hold_min > 1440 ? 1440u : m->hold_min), atomic_fetch_add(&d->want_hold_sn, 1);
            atomic_store(&peer_drop_frame, frame ? frame : 1);
            atomic_fetch_add(&n_part_held, 1);
        }
        d->seen_drops[id] = m->drops, d->seen_have[id] = 1;
        // (a point a player no longer states as taken is theirs again: their save's own reset put it back, "back_again")
        if (m->bind_ok) d->seen_bind[id] = (uint16_t)(m->bind & 0xfff);
    }
    uint32_t all = d->kept_bind;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) all |= d->seen_bind[id];
    atomic_store(&d->taken_there, all);
}

// What is left of a hold of len minutes, to the minute `to`, at the minute now.
static uint32_t dr_hold_left(uint32_t to, uint32_t len, uint32_t now) { return to <= now ? 0 : to - now > len ? len : to - now; }

// At the entry of the dragon's component update, on its thread, before its drop module runs (coop_dragon_precalc).
// Every register is put back after: the update runs next.
static void dr_items(Cpu *c, int i, uint64_t comp, uint64_t a) {
    Dr *d = &dr[i];
    uint64_t DM = coop_rd_ptr(comp + DM_MOD), g = coop_rd_ptr(MOD_MAIN_BASE + CLOCK_G), ck = g ? coop_rd_ptr(g + 0xd0) : 0;
    uint64_t ckf = ck ? coop_rd_ptr(coop_rd_ptr(ck) + 0x30) : 0;
    uint8_t off = 1;
    if (!DM || !ckf || !coop_rd(comp + DM_HOLDOFF, &off, 1) || off) return;
    uint64_t x[31], sp = c->sp, pc = c->pc, nzcv = c->nzcv;
    static __thread __uint128_t v[32];
    memcpy(x, c->x, sizeof x), memcpy(v, c->v, sizeof v);
    uint32_t frame = coop_sess_frame_no(), now = (uint32_t)coop_guest_call(c, ckf, ck, 0, 0, 0), tm = 0;
    // The parts: an own drop shows as its next-drop time moved on (not by this file).
    if (coop_rd(DM + DM_TIMER, &tm, 4)) {
        // (a new actor, a save loaded or the dragon come back: its timer is its save's own, so what it shows is no drop, and the
        // hold is put on it again for what is left of it, never for longer than it was: the loaded clock may be an earlier one)
        uint32_t aid = 0;
        coop_rd(a + 0x10, &aid, 4);
        if (d->tm_actor != (a ^ (uint64_t)aid << 40)) {
            d->tm_actor = a ^ (uint64_t)aid << 40, d->tm_have = 0;
            uint32_t left = dr_hold_left(d->hold_to, d->hold_len, now);
            if (left && (tm <= now || tm - now < left)) {
                uint32_t to = now + left;
                int32_t s0 = 0;
                memcpy((void *)(uintptr_t)(DM + DM_TIMER), &to, 4), memcpy((void *)(uintptr_t)(DM + DM_TIMER + 4), &s0, 4);
                d->tm_wrote = tm = to, d->hold_to = to, d->hold_len = left;
                if (d->say++ < 16) rt_log("coop: dragon: %s: made anew here: its next part is held off for the %u minutes left of another game's drop", dr_name[i], left);
            }
        }
        if (d->tm_have && tm != d->tm_min && tm != d->tm_wrote && tm > now) {
            atomic_fetch_add(&d->drops, 1), atomic_fetch_add(&n_part_own, 1);
            uint32_t pf = atomic_load(&peer_drop_frame);
            if (pf && frame - pf < 60) atomic_fetch_add(&n_part_twice, 1);   // (another game's within a second: two parts for one hit)
        }
        uint32_t sn = atomic_load(&d->want_hold_sn), want = atomic_load(&d->want_hold);
        if (sn != d->done_hold_sn) {
            d->done_hold_sn = sn;
            if (want && (tm <= now || tm - now < want)) {   // (held off as long as the other game's, never shortened)
                uint32_t to = now + want;
                int32_t s0 = 0;
                memcpy((void *)(uintptr_t)(DM + DM_TIMER), &to, 4), memcpy((void *)(uintptr_t)(DM + DM_TIMER + 4), &s0, 4);
                d->tm_wrote = tm = to, d->hold_to = to, d->hold_len = want;
            }
        }
        d->tm_min = tm, d->tm_have = 1;
        atomic_store(&d->hold_min, tm > now ? tm - now : 0);
        // A hit by this Link now: its part is made in this update when its time has come (noted before, as the hit is read
        // here: main+0x1c6b0dc only reads the hit list), else refused by the hold. Once in two seconds at most.
        if (frame - d->note_frame > 120 && (tm <= now || tm == d->tm_wrote)) {
            float buf[32] = {0};
            int32_t kind = 0;
            // (main+0x1c6b0dc writes floats 0 to 16 of its out (68 bytes) and kind, and only reads x3 when it is not 0 [read:
    // Ghidra, 2026-11-25]: buf's 32 floats hold it)
    uint64_t hit = coop_guest_call(c, MOD_MAIN_BASE + FN_PART_HIT, DM, (uint64_t)(uintptr_t)buf, (uint64_t)(uintptr_t)&kind, 0) & 1;
            if (hit && kind >= 1 && kind <= 4 && isfinite(buf[0]) && isfinite(buf[1]) && isfinite(buf[2]) && link_dist(a) <= 300.f) {
                d->note_frame = frame ? frame : 1;
                if (tm > now) atomic_fetch_add(&n_part_refused, 1);   // (held off by another game's drop)
                else {
                    void coop_enemy_loot_note_drop(const char *nm, uint64_t dropper, const float at[3]);   // coop_enemy_loot.c
                    coop_enemy_loot_note_drop(part_name[i][kind], a, buf);
                    atomic_fetch_add(&n_part_noted, 1);
                }
            }
        }
    }
    // The back items: what this game's own Link took, and the session's taken points hidden here.
    uint8_t inr = 0;
    uint16_t av = 0, made = 0, asked = 0;
    uint32_t nslot = 0;
    uint64_t slots = coop_rd_ptr(DM + 0xb8);
    uint16_t hide = (uint16_t)((atomic_load(&d->taken_here) | atomic_load(&d->taken_there)) & 0xfff);
    if (!coop_rd(DM + 0x99, &inr, 1) || !coop_rd(DM + 0xb0, &nslot, 4) || !slots || nslot < BIND_N) inr = 0;
    else if (!inr) {   // (out of range or coming in: the module's read of the Bools done here, less the taken points)
        static __thread uint32_t mask_frame[DR_N];
        if (hide && frame - mask_frame[i] >= 10) {
            mask_frame[i] = frame;
            uint16_t m = 0, keep = 0;
            for (int k = 0; k < BIND_N; k++)
                if (!(hide >> k & 1) && (coop_guest_call(c, MOD_MAIN_BASE + FN_BIND_HAS, DM, (uint64_t)k, 0, 0) & 1)) m |= (uint16_t)(1u << k);
            uint8_t one = 1;
            coop_rd(DM + 0x9a, &keep, 2);
            keep = (uint16_t)((keep & 0xf000) | m);
            memcpy((void *)(uintptr_t)(DM + 0x9a), &keep, 2), memcpy((void *)(uintptr_t)(DM + 0x99), &one, 1);
            atomic_fetch_add(&n_bind_masked, 1);
        }
    } else if (coop_rd(DM + 0x9a, &av, 2) && coop_rd(DM + 0x9c, &made, 2) && coop_rd(DM + 0x9e, &asked, 2)) {
        uint16_t av12 = av & 0xfff;
        if (d->bind_last_ok)
            for (int k = 0; k < BIND_N; k++)
                if ((d->bind_last >> k & 1) && !(av12 >> k & 1)) atomic_fetch_or(&d->taken_here, 1u << k), d->bind_at[k] = frame, d->bind_false &= (uint16_t)~(1u << k), atomic_fetch_add(&n_bind_mine, 1);   // (this Link's pickup)
        uint16_t rm = (uint16_t)(av12 & hide);
        for (int k = 0; k < BIND_N && rm; k++) {
            if (!(rm >> k & 1)) continue;
            uint64_t s = slots + (uint64_t)k * 0x18, o = coop_rd_ptr(s + 8);
            if (o && ((made | asked) >> k & 1)) {   // (its item let go as the module lets them all go out of range)
                uint64_t vt = coop_rd_ptr(o), f_gone = vt ? coop_rd_ptr(vt + 0x38) : 0, f_go = vt ? coop_rd_ptr(vt + 0x68) : 0;
                if (!f_gone || !f_go) continue;   // (not the holder's object: left alone)
                if (!(coop_guest_call(c, f_gone, o, 0, 0, 0) & 1)) coop_guest_call(c, f_go, o, 0, 0, 0);
                uint64_t z = 0;
                memcpy((void *)(uintptr_t)(s + 8), &z, 8);
            }
            made &= (uint16_t)~(1u << k), asked &= (uint16_t)~(1u << k), av &= (uint16_t)~(1u << k);   // (its point emptied here only: its Bool untouched)
            memcpy((void *)(uintptr_t)(DM + 0x9c), &made, 2), memcpy((void *)(uintptr_t)(DM + 0x9e), &asked, 2), memcpy((void *)(uintptr_t)(DM + 0x9a), &av, 2);
            atomic_fetch_add(&n_bind_off, 1);
        }
        d->bind_last = av & 0xfff, d->bind_last_ok = 1;
    }
    if (!inr) d->bind_last_ok = 0;
    // What this Link took is there again once its own save says so: its Bool, false since the pickup, reads true (a reset of its
    // save, or a save from before the pickup loaded), ten seconds long: a Bool that can't be read answers false
    // (main+0x1c6bb74: main+0x1b02f8's success and the value), and one between a load's default and its save's is true for a moment.
    // Until 2026-12-01 a taken point stayed hidden for the whole session.
    if (atomic_load(&d->taken_here) && frame % 60 == (uint32_t)i)
        for (int k = 0; k < BIND_N; k++) {
            if (!(atomic_load(&d->taken_here) >> k & 1) || frame - d->bind_at[k] < 60) continue;
            int has = coop_guest_call(c, MOD_MAIN_BASE + FN_BIND_HAS, DM, (uint64_t)k, 0, 0) & 1;
            if (!has) d->bind_false |= (uint16_t)(1u << k), d->bind_true[k] = 0;
            else if ((d->bind_false >> k & 1) && ++d->bind_true[k] >= 10) {
                d->bind_true[k] = 0;
                atomic_fetch_and(&d->taken_here, ~(1u << k)), d->bind_false &= (uint16_t)~(1u << k);
                if (d->say++ < 16) rt_log("coop: dragon: %s: back item %d is there again by this save's own word", dr_name[i], k + 1);
            }
        }
    memcpy(c->x, x, sizeof x), memcpy(c->v, v, sizeof v), c->sp = sp, c->pc = pc, c->nzcv = nzcv;
}

// Once a frame, in the copies' pass of the enemy sync (coop_enemy_copy.c en_copy_phase0, after the peers' clocks are
// set): T[id] is the time on peer id's clock its states are shown at now and delay[id] how far behind its present
// that is.
void coop_dragon_frame(Cpu *c, const int64_t *T, const int64_t *delay, const int *have_t) {
    (void)c;
    uint32_t frame = coop_sess_frame_no();
    static uint32_t last_find;
    if (frame - last_find >= 60 || !last_find) {
        last_find = frame ? frame : 1, find_dragons();
        int coop_life_entity_bodies(Cpu *c, uint64_t actor, uint64_t *out, int max);   // coop_life.c: in an order every game has the same
        for (int i = 0; i < DR_N; i++) {
            dr[i].nb = dr[i].actor && c ? coop_life_entity_bodies(c, dr[i].actor, dr[i].body, DR_SLOTS) : 0;
            if (dr[i].nb && dr[i].nb != dr[i].said_nb && coop_debug()) body_list_say(i);   // (to lay the two games' lists side by side)
            dr[i].said_nb = dr[i].nb;
        }
    }
    uint64_t me = coop_ctr_me();
    int64_t now = (int64_t)coop_sess_frame_ns();
    for (int i = 0; i < DR_N; i++) {
        Dr *d = &dr[i];
        if (!d->actor) { atomic_store(&d->follow_id, 0); continue; }
        DrNow cur;
        int ok = dragon_now(d->actor, &cur);   // (0: its mover not readable now; the owner and follow_id are still kept, the state not sent or trimmed)
        // (this game's own rate, from its last frame: what it states when it runs the dragon)
        if (!ok) d->ns_prev = 0;
        else if (d->ns_prev && now > d->ns_prev) {
            float r = rail_step(d->t_prev, cur.t, cur.count, cur.closed) * 1e9f / (float)(now - d->ns_prev);
            if (isfinite(r) && fabsf(r) < DR_RATE_MAX) d->rate = d->rate == 0 ? r : 0.8f * d->rate + 0.2f * r;
        }
        if (ok) d->t_prev = cur.t, d->ns_prev = now;
        float mine = link_dist(d->actor);
        uint64_t en_touch_raw(uint64_t now, uint64_t *run_ns, int *climb);   // coop_enemy_copy.c: what this Link touched in the last second
        int on = en_touch_raw(en_now(), NULL, NULL) == d->actor;

        // The others' word on this dragon: their distances and the owner's state.
        MDragon best, got[COOP_MAX_PLAYERS + 1];
        uint8_t got_ok[COOP_MAX_PLAYERS + 1] = {0};
        int have_best = 0, best_id = 0;
        float others_min = 1e9f;
        uint64_t others_min_inc = 0, rider_inc = 0;
        for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
            MDragon m;
            uint64_t age = 0;
            int len = coop_ctr_latest(id, ENM_DRAGON, DR_KEY | (uint64_t)i, &m, sizeof m, &age);
            if (len != (int)sizeof m || age > 1500000000ull || m.inc == me) continue;
            // (a state off its own rail or faster than a dragon flies is no state: DR_RATE_MAX, the own rate's limit too)
            if (m.key != (DR_KEY | (uint64_t)i) || !isfinite(m.dist) || !isfinite(m.t) || !isfinite(m.rate) || !m.count || m.count > 4096 ||
                m.t < 0 || m.t >= (float)m.count || fabsf(m.rate) > DR_RATE_MAX) { atomic_fetch_add(&n_bad, 1); continue; }
            got[id] = m, got_ok[id] = 1;
            if (m.dist < others_min || (m.dist == others_min && m.inc < others_min_inc)) others_min = m.dist, others_min_inc = m.inc;
            if (m.rider && (!rider_inc || m.inc < rider_inc)) rider_inc = m.inc;
            if (m.owns) best = m, have_best = 1, best_id = id;
        }
        // Who runs it: the game whose Link is nearest; the owner keeps it until another's Link is DR_HYST nearer; two
        // that both claim it (crossed messages) leave it to the lower incarnation.
        uint64_t was = d->owner;
        if (!d->owner) d->owner = mine <= others_min ? me : others_min_inc;
        else if (d->owner == me) { if (others_min + DR_HYST < mine) d->owner = others_min_inc; }
        else {
            if (!have_best) d->owner = mine <= others_min ? me : others_min_inc;   // (its owner stopped stating it)
            else if (mine + DR_HYST < best.dist) d->owner = me;
            else d->owner = best.inc;
        }
        if (d->owner == me && have_best && best.inc < me) d->owner = best.inc;
        // A dragon a Link stands on stays in that Link's game, and with Links of two games on it in the game that had
        // it (the lead's rule, 2026-11-24, as a climbed Talus stays: coop_enemy.c en_touched_here): the owner keeps it
        // while its Link is on it; else a game whose Link is on it takes it.
        if (was == me && on) d->owner = me;
        else if (was && was != me && have_best && best.inc == was && best.rider) d->owner = was;
        else if (on && !(rider_inc && rider_inc == was)) d->owner = me;
        else if (rider_inc && !on) d->owner = rider_inc;
        if (d->owner != was) {
            atomic_fetch_add(&n_owner, 1);
            if (coop_debug()) rt_log("coop: dragon: %s run by %s now (this Link %.0f m%s, the nearest other %.0f m%s)", dr_name[i], d->owner == me ? "this game" : "another game", mine,
                                     on ? ", on it" : "", others_min, rider_inc ? ", another game's Link on it" : "");
        }

        // This game's word: every sixth frame (ten times a second), its distance, and its state when it runs it.
        if (frame % 6 == (uint32_t)i % 6) {
            MDragon m;
            memset(&m, 0, sizeof m);
            m.key = DR_KEY | (uint64_t)i, m.inc = me, m.ns = now, m.dist = mine, m.owns = d->owner == me, m.rider = (uint8_t)on;
            if (ok) m.t = cur.t, m.rate = d->rate, m.count = cur.count, m.closed = cur.closed, m.back = cur.back, m.mode = cur.mode, m.runs = cur.runs, m.rail = cur.rflag;
            else m.count = 1;   // (no state to give: mode 0, which a copy does not follow; a count of 1 keeps it a valid message)
            uint32_t hm = atomic_load(&d->hold_min);
            m.drops = (uint16_t)atomic_load(&d->drops), m.hold_min = (uint16_t)(hm > 0xffff ? 0xffff : hm);
            m.bind = (uint16_t)(atomic_load(&d->taken_here) & 0xfff), m.bind_ok = 1;
            if (coop_ctr_send(0, ENM_DRAGON, 0, &m, sizeof m)) atomic_fetch_add(&n_sent, 1);
        }
        atomic_store(&d->follow_id, d->owner != me && have_best && best.inc == d->owner ? best_id : 0);
        dr_items_decide(i, got, got_ok);
        if (d->owner == me || !have_best || best.inc != d->owner || !ok) continue;

        // A copy: trim its t toward the owner's at the owner's present.
        atomic_fetch_add(&n_taken, 1);
        if (best.mode != 1 || cur.mode != 1 || !best.runs || !cur.runs) { atomic_fetch_add(&n_skip_mode, 1); continue; }
        if (best.count != cur.count || best.closed != cur.closed || best.back != cur.back || best.rail != cur.rflag) {
            atomic_fetch_add(&n_skip_rail, 1);
            if (d->say++ < 4) rt_log("coop: dragon: %s: its rail here (%u points, closed %u, backwards %u, flag %08x) is not the owner's (%u, %u, %u, %08x): left as it is",
                                     dr_name[i], cur.count, cur.closed, cur.back, cur.rflag, best.count, best.closed, best.back, best.rail);
            continue;
        }
        if (!have_t[best_id]) continue;
        int64_t owner_now = T[best_id] + delay[best_id];
        float ahead = (float)(owner_now - best.ns) / 1e9f;
        if (ahead < 0) ahead = 0;
        if (ahead > 1.0f) ahead = 1.0f;
        float want = best.t + best.rate * ahead;
        if (cur.closed) want = rail_wrap(want, cur.count);
        else if (want < 0 || want > cur.count - 1) continue;
        float err = rail_step(cur.t, want, cur.count, cur.closed), step = fabsf(d->rate) / 60.f;
        float far_pts = 2.f * fabsf(best.rate) + 0.05f;
        float next = cur.t;
        if (fabsf(err) > far_pts && mine > DR_FAR_LINK) next = want, atomic_fetch_add(&n_put, 1);
        else {
            float lim = 0.2f * step + 1e-5f;
            next = cur.t + (err > lim ? lim : err < -lim ? -lim : err);
            if (cur.closed) next = rail_wrap(next, cur.count);
            atomic_fetch_add(&n_trim, 1);
        }
        if (next != cur.t && isfinite(next)) memcpy((void *)(uintptr_t)(cur.M + 0x2c), &next, 4);
        if (d->say < 8 && fabsf(err) > far_pts) {
            d->say++;
            rt_log("coop: dragon: %s: %.2f points off its owner's (%.2f a second); %s", dr_name[i], err, best.rate,
                   mine > DR_FAR_LINK ? "put at its owner's (this Link far)" : "trimmed (this Link near)");
        }
    }
}

// At the entry of a dragon's Dragon component update (main+0x4ed370, x0 the component; its actor at +0x18), in the
// dragon's own calc, on the thread that runs it: the owner's due shots made on this game's dragon before its own AI and
// mover run, as an enemy copy's are made in its pre-calc (coop_enemy_shot.c en_shot_precalc), so its Shooter is
// touched by one thread at a time (the lead's review: not at phase 0, which was not read never to overlap the actors'
// calcs). The registers are left as they came: the update runs next.
void coop_dragon_precalc(Cpu *c) {
    uint64_t comp = c->x[0], a = comp > 0x10000 ? coop_rd_ptr(comp + 0x18) : 0;
    int i = a ? coop_dragon_index(a) : -1;
    if (i < 0 || coop_rd_ptr(en_comps(a) + DR_COMP) != comp) return;
    dr_items(c, i, comp, a);   // (every game: its parts and back items, before its drop module runs)
    if (!atomic_load(&dr[i].follow_id)) return;
    void en_shot_dragon_replay(Cpu *c, int di, uint64_t actor);   // coop_enemy_shot.c
    en_shot_dragon_replay(c, i, a);
}
// ---- A Link on a dragon's back, as the other games see it (docs/coop/dragons.md, design 4) ----------------------------
// The Link stands on one of the dragon's bodies (the touch scan's support body: coop_enemy_copy.c en_touch_body); its
// players' state then names the dragon and that body, ride_id = (1 + the dragon's index) << 8 | the body's index k in
// coop_life.c coop_life_entity_bodies' list (arrays in the pack's order only: the same in every game), with its place in that
// body's frame (coop_players.c ride_carry). Another game puts its stand-in on body k of its own dragon (ride_place), so
// it rides where it stands on the owner's dragon though both are 80 ms apart in their states. The dragon's own body
// carries the Link in its own game: nothing is forced there.
static int body_pose_rd(uint64_t body, float p[3], float r[9]) {   // its last transform (+0x98, 3x4 rows)
    float m[12];
    if (!body || !coop_rd(body + 0x98, m, sizeof m)) return 0;
    for (int i = 0; i < 12; i++) if (!isfinite(m[i])) return 0;
    for (int i = 0; i < 3; i++) { p[i] = m[i * 4 + 3]; for (int j = 0; j < 3; j++) r[i * 3 + j] = m[i * 4 + j]; }
    return 1;
}
static _Atomic uint32_t n_ride_sent, n_ride_put, n_ride_miss, n_ride_nobody;
// This Link on a dragon's body: its ride id, and the body's place and turn. 0: not on one.
int coop_dragon_ride_here(uint32_t *id, float p[3], float r[9]) {
    uint64_t en_touch_raw(uint64_t now, uint64_t *run_ns, int *climb), en_touch_body(uint64_t now);   // coop_enemy_copy.c
    uint64_t now = en_now(), a = en_touch_raw(now, NULL, NULL), b = a ? en_touch_body(now) : 0;
    int i = a && b ? coop_dragon_index(a) : -1;
    if (i < 0) return 0;
    for (int k = 0; k < dr[i].nb && k < DR_SLOTS; k++)
        if (dr[i].body[k] == b && body_pose_rd(b, p, r)) { *id = (uint32_t)(i + 1) << 8 | (uint32_t)k; atomic_fetch_add(&n_ride_sent, 1); return 1; }
    atomic_fetch_add(&n_ride_nobody, 1);   // (on the dragon, by a body not in the list: not stated)
    return 0;
}
// Body k of this game's dragon named by a ride id, where it is drawn now: its last place plus its travel of the last
// frame (read in the frame before the physics step moves it, as a ridden part is in coop_players.c ride_place). 0:
// no such dragon or body here.
int coop_dragon_body_pose(uint32_t id, float p[3], float r[9]) {
    int i = (int)(id >> 8) - 1, k = (int)(id & 0xff);
    if (i < 0 || i >= DR_N || k >= dr[i].nb || !dr[i].actor || !dr[i].body[k] || !body_pose_rd(dr[i].body[k], p, r)) { atomic_fetch_add(&n_ride_miss, 1); return 0; }
    uint32_t fr = coop_sess_frame_no();
    if (dr[i].pose_frame[k] != fr) {
        int fresh = dr[i].pose_frame[k] + 1 == fr;
        memcpy(dr[i].pose_prev[k], fresh ? dr[i].pose_now[k] : p, 12), memcpy(dr[i].pose_now[k], p, 12), dr[i].pose_frame[k] = fr;
    }
    for (int j = 0; j < 3; j++) {
        float d = dr[i].pose_now[k][j] - dr[i].pose_prev[k][j];
        if (fabsf(d) < 2.f) p[j] += d;   // (a jump of a put at once is not led)
    }
    atomic_fetch_add(&n_ride_put, 1);
    return 1;
}
// Once a second with the records (TOTK_COOP_DEBUG=1): how often it acted (the test-run rules' rule 10).
void coop_dragon_second(void) {
    if (!coop_debug()) return;
    uint32_t s = atomic_exchange(&n_sent, 0), tk = atomic_exchange(&n_taken, 0), tr = atomic_exchange(&n_trim, 0), pu = atomic_exchange(&n_put, 0),
             sm = atomic_exchange(&n_skip_mode, 0), sr = atomic_exchange(&n_skip_rail, 0), ow = atomic_exchange(&n_owner, 0), bad = atomic_exchange(&n_bad, 0);
    int here = 0;
    for (int i = 0; i < DR_N; i++) here += dr[i].actor != 0;
    uint32_t sh[4];
    void en_shot_dragon_counts(uint32_t out[4]);   // coop_enemy_shot.c
    en_shot_dragon_counts(sh);
    uint32_t rs = atomic_exchange(&n_ride_sent, 0), rp = atomic_exchange(&n_ride_put, 0), rm = atomic_exchange(&n_ride_miss, 0), rn = atomic_exchange(&n_ride_nobody, 0);
    if (rs || rp || rm || rn) rt_log("coop: dragon: ride: %u frames this Link stood on a dragon's body (stated), %u on one not in the list (not stated), %u frames a stand-in put on one here, %u not found here", rs, rn, rp, rm);
    uint32_t po = atomic_exchange(&n_part_own, 0), pn = atomic_exchange(&n_part_noted, 0), pr = atomic_exchange(&n_part_refused, 0), ph = atomic_exchange(&n_part_held, 0),
             p2 = atomic_exchange(&n_part_twice, 0), bm = atomic_exchange(&n_bind_mine, 0), bo = atomic_exchange(&n_bind_off, 0), bk = atomic_exchange(&n_bind_masked, 0);
    if (po || pn || pr || ph || p2 || bm || bo || bk)
        rt_log("coop: dragon: items: parts: %u made here, %u announced (noted as drops), %u refused (held off by another game's drop), %u holds taken from another's, %u within a second of another's (two for one hit); back items: %u taken by this Link, %u hidden here (taken this session), %u reads of the save's Bools masked",
               po, pn, pr, ph, p2, bm, bo, bk);
    if (here || s || tk || sh[0] || sh[1] || sh[2] || sh[3])
        rt_log("coop: dragon: %d here; %u states sent, %u frames following another game's (%u trimmed, %u put at once, %u not: a mode or mover off, %u not: another rail), %u owner changes, %u refused; shots: %u of this game's stated, %u of its own refused (it follows), %u of the owners' made here, %u dropped",
               here, s, tk, tr, pu, sm, sr, ow, bad, sh[0], sh[1], sh[2], sh[3]);
}
