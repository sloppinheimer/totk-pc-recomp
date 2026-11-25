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
// Left out on purpose, each counted: the Light Dragon (five rails switched by quest flags, its events; piece 1 takes
// the three with one rail and no rail flag); a dragon in mode 2 (a free flight) or with its mover off in either game; a
// rail whose point count, closed flag or direction differ from the owner's. Not synced yet (the later pieces): the
// parts and drops, the bind items. Off by default; TOTK_COOP_DRAGONS=1 on.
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

#define DR_N 3                                   // Fire, Ice, Electric (the Light Dragon: piece 2)
#define DR_KEY 0x4452414730000000ull             // "DRAG0" | its index: the latest-only slot's key
#define DR_COMP 0x1e0                            // the Dragon component in the actor's component table
#define DR_FAR_LINK 300.f                        // a put at once only with this game's Link farther than this
#define DR_HYST 50.f                             // another game takes a dragon over when its Link is this much nearer
static const char *const dr_name[DR_N] = { "Enemy_Dragon_Fire", "Enemy_Dragon_Ice", "Enemy_Dragon_Electric" };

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
} Dr;
static Dr dr[DR_N];
static int dragons_on(void);
static _Atomic uint32_t n_sent, n_taken, n_trim, n_put, n_skip_mode, n_skip_rail, n_owner, n_bad;

// For the shots (coop_enemy_shot.c): which dragon a is (-1 none); whether this game runs dragon i; the game it
// follows (0 none). Read from the actors' threads: words written at phase 0.
int coop_dragon_index(uint64_t a) {
    for (int i = 0; a && i < DR_N; i++) if (dr[i].actor == a) return i;
    return -1;
}
int coop_dragon_runs_here(int i) { return i >= 0 && i < DR_N && (!dr[i].owner || dr[i].owner == coop_ctr_me()); }
int coop_dragon_copy_peer(int i) { return i >= 0 && i < DR_N && dragons_on() ? atomic_load(&dr[i].follow_id) : 0; }
// Whether a is one of this game's dragons (coop_enemy_copy.c support_of: what this Link stands on).
int coop_dragon_is(uint64_t a) {
    for (int i = 0; a && i < DR_N; i++) if (dr[i].actor == a) return 1;
    return 0;
}
static int dragons_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_DRAGONS"); on = e && *e == '1'; }   // (off by default until a run near a dragon has judged it)
    return on;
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
typedef struct { uint64_t M; float t, speed, pos[3]; uint16_t count; uint8_t closed, back, mode, runs, flagged; } DrNow;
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
    o->M = M, o->count = (uint16_t)cnt, o->closed = closed != 0, o->back = f0 & 1, o->mode = (uint8_t)(mode & 0xff), o->runs = fl & 1, o->flagged = flag != 0;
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

// Once a frame, in the copies' pass of the enemy sync (coop_enemy_copy.c en_copy_phase0, after the peers' clocks are
// set): T[id] is the time on peer id's clock its states are shown at now and delay[id] how far behind its present
// that is.
void coop_dragon_frame(Cpu *c, const int64_t *T, const int64_t *delay, const int *have_t) {
    (void)c;
    if (!dragons_on()) return;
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
        MDragon best;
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
            if (ok) m.t = cur.t, m.rate = d->rate, m.count = cur.count, m.closed = cur.closed, m.back = cur.back, m.mode = cur.mode, m.runs = cur.runs;
            else m.count = 1;   // (no state to give: mode 0, which a copy does not follow; a count of 1 keeps it a valid message)
            if (coop_ctr_send(0, ENM_DRAGON, 0, &m, sizeof m)) atomic_fetch_add(&n_sent, 1);
        }
        atomic_store(&d->follow_id, d->owner != me && have_best && best.inc == d->owner ? best_id : 0);
        if (d->owner == me || !have_best || best.inc != d->owner || !ok) continue;

        // A copy: trim its t toward the owner's at the owner's present.
        atomic_fetch_add(&n_taken, 1);
        if (best.mode != 1 || cur.mode != 1 || !best.runs || !cur.runs || cur.flagged) { atomic_fetch_add(&n_skip_mode, 1); continue; }
        if (best.count != cur.count || best.closed != cur.closed || best.back != cur.back) {
            atomic_fetch_add(&n_skip_rail, 1);
            if (d->say++ < 4) rt_log("coop: dragon: %s: its rail here (%u points, closed %u, backwards %u) is not the owner's (%u, %u, %u): left as it is",
                                     dr_name[i], cur.count, cur.closed, cur.back, best.count, best.closed, best.back);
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
    if (!dragons_on()) return;
    uint64_t comp = c->x[0], a = comp > 0x10000 ? coop_rd_ptr(comp + 0x18) : 0;
    int i = a ? coop_dragon_index(a) : -1;
    if (i < 0 || coop_rd_ptr(en_comps(a) + DR_COMP) != comp || !atomic_load(&dr[i].follow_id)) return;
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
    if (!dragons_on()) return 0;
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
    if (!dragons_on() || i < 0 || i >= DR_N || k >= dr[i].nb || !dr[i].actor || !dr[i].body[k] || !body_pose_rd(dr[i].body[k], p, r)) { atomic_fetch_add(&n_ride_miss, 1); return 0; }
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
    if (!dragons_on() || !coop_debug()) return;
    uint32_t s = atomic_exchange(&n_sent, 0), tk = atomic_exchange(&n_taken, 0), tr = atomic_exchange(&n_trim, 0), pu = atomic_exchange(&n_put, 0),
             sm = atomic_exchange(&n_skip_mode, 0), sr = atomic_exchange(&n_skip_rail, 0), ow = atomic_exchange(&n_owner, 0), bad = atomic_exchange(&n_bad, 0);
    int here = 0;
    for (int i = 0; i < DR_N; i++) here += dr[i].actor != 0;
    uint32_t sh[4];
    void en_shot_dragon_counts(uint32_t out[4]);   // coop_enemy_shot.c
    en_shot_dragon_counts(sh);
    uint32_t rs = atomic_exchange(&n_ride_sent, 0), rp = atomic_exchange(&n_ride_put, 0), rm = atomic_exchange(&n_ride_miss, 0), rn = atomic_exchange(&n_ride_nobody, 0);
    if (rs || rp || rm || rn) rt_log("coop: dragon: ride: %u frames this Link stood on a dragon's body (stated), %u on one not in the list (not stated), %u frames a stand-in put on one here, %u not found here", rs, rn, rp, rm);
    if (here || s || tk || sh[0] || sh[1] || sh[2] || sh[3])
        rt_log("coop: dragon: %d here; %u states sent, %u frames following another game's (%u trimmed, %u put at once, %u not: a mode or mover off, %u not: another rail), %u owner changes, %u refused; shots: %u of this game's stated, %u of its own refused (it follows), %u of the owners' made here, %u dropped",
               here, s, tk, tr, pu, sm, sr, ow, bad, sh[0], sh[1], sh[2], sh[3]);
}
