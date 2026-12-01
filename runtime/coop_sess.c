// Co-op: session state the syncs share (docs/coop/enemy-sync.md sections 1, 6.4 and 16.2).
//
// - The frame stamp: once a frame at phase 0 (GameDataMgr::calc, outside the parallel actor update), the game's own
//   step for that frame added to the last one and pulled toward the performance counter (coop_sess_phase0). Every
//   state read and every capture of that frame carries it. One clock for every game on a PC, never stopped by a menu
//   and never shortened by a hitch, which the game's world clock is.
// - Paused and loading, for this game; running, paused, loading or gone, for a peer, from its heartbeat.
// - The hold of a claim: how long to wait for a rival's claim, from the transport's round trips.
// - The clock estimate per peer: how far that peer's frame stamps are from this game's, and the time T at which its
//   states are shown.
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctr.h"
#include "coop_game.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"

int coop_ctr_rtt(int id, double *srtt, double *rttvar);          // coop_ctr.c

static _Atomic uint64_t frame_ns, phase0_at;
static _Atomic uint32_t frame_no, run_no;

// ---- The clock estimate (S 6.4) --------------------------------------------------------------------------------------
#define MS 1000000ll
typedef struct {
    int have;                 // an estimate exists
    int64_t est;              // this game's stamp - the peer's stamp, ns
    int64_t bucket[10];       // the smallest sample of each of the last ten seconds (INT64_MAX: none)
    uint64_t bucket_at;       // the second (of this game's stamp) bucket[0] is for
    int64_t dev[128];         // sample - estimate, the last ones
    uint64_t dev_at[128];
    uint32_t dev_w;
    int64_t delay;            // ns
    uint32_t teleports;       // times the estimate was set at once: every copy of that peer takes its next pose as one
    int64_t t;                // T as shown: it goes on with this game's stamp, the estimate's and the delay's moves eased in
    uint64_t t_at;            // this game's stamp when t was last stepped
    uint32_t t_tele;          // the teleports t was last set at
    int t_have;
} Clock;
static Clock clocks[COOP_MAX_PLAYERS + 1];

static void clock_sample(Clock *k, uint64_t now, int64_t sample) {
    uint64_t sec = now / 1000000000ull;
    if (!k->bucket_at) { for (int i = 0; i < 10; i++) k->bucket[i] = INT64_MAX; k->bucket_at = sec; }
    while (k->bucket_at < sec) {   // a new second: the buckets move on
        memmove(&k->bucket[1], &k->bucket[0], 9 * sizeof k->bucket[0]);
        k->bucket[0] = INT64_MAX, k->bucket_at++;
        if (sec - k->bucket_at > 10) k->bucket_at = sec;
    }
    if (sample < k->bucket[0]) k->bucket[0] = sample;
    if (!k->have) k->have = 1, k->est = sample, k->delay = 50 * MS, k->teleports++;
    k->dev[k->dev_w % 128] = sample - k->est, k->dev_at[k->dev_w % 128] = now, k->dev_w++;
}
// Once a frame: the estimate moves toward the smallest sample of the last 3 s by at most 2 ms, or is set at once when
// it has been more than 250 ms off for a second; the delay follows the 95th percentile of the last 2 s of deviations plus two state
// intervals, between 50 and 150 ms, by at most 1 ms. Returns T on the peer's clock (eased, below), 0 with no estimate.
static int64_t clock_step(Clock *k, uint64_t now, uint64_t interval) {
    if (!k->have) return 0;
    // The target is the smallest sample of the last 3 s (a rise of the offset, as a hitch of this game's or a longer
    // route gives, is followed after that long; the delay covers up to 150 ms of it meanwhile). A rise or a fall of
    // over 250 ms that has lasted a whole second is taken at once.
    int64_t target = INT64_MAX, fast = k->bucket[1] != INT64_MAX ? (k->bucket[0] < k->bucket[1] ? k->bucket[0] : k->bucket[1]) : INT64_MAX;
    for (int i = 0; i < 3; i++) if (k->bucket[i] < target) target = k->bucket[i];
    if (fast != INT64_MAX && (fast - k->est > 250 * MS || fast - k->est < -250 * MS)) k->est = fast, k->teleports++;
    else if (target != INT64_MAX) {
        int64_t d = target - k->est;
        k->est += d > 2 * MS ? 2 * MS : d < -2 * MS ? -2 * MS : d;
    }
    int64_t v[128];
    int n = 0;
    for (uint32_t i = 0; i < 128 && i < k->dev_w; i++) {
        uint32_t at = (k->dev_w - 1 - i) % 128;
        if (now - k->dev_at[at] > 2000000000ull) break;
        v[n++] = k->dev[at];
    }
    int64_t want = k->delay;
    if (n >= 8) {
        for (int i = 1; i < n; i++) { int64_t x = v[i]; int j = i; while (j > 0 && v[j - 1] > x) v[j] = v[j - 1], j--; v[j] = x; }
        want = v[(n * 95) / 100 < n ? (n * 95) / 100 : n - 1] + 2 * (int64_t)interval;
    }
    if (want < 50 * MS) want = 50 * MS;
    if (want > 150 * MS) want = 150 * MS;
    k->delay += want - k->delay > MS ? MS : want - k->delay < -MS ? -MS : want - k->delay;
    // T as shown goes on by this game's stamp step, and the estimate's and the delay's own moves reach it at most
    // 0.25 ms a frame (an estimate set at once, a teleport, or T 100 ms off, is taken at once). A copy's place is put at
    // T each frame, its clips are steered toward their clocks at T (slots_apply: cut to the band at once when ahead, at
    // most 10 % faster when behind), so every move of T beyond the stamp's step left the clips behind the place. With
    // the paced frame stamp the clock samples spread wider (each stamp is up to 28 ms behind its own counter), the
    // delay rode between 50 and 73 ms at up to 1 ms a frame, and in the fifth survey's west run every copy in A of
    // game B's enemies kept its clip 1 to 2.5 units behind its place, its phase p95 0.08 to 0.108 s against 0.02 to 0.06
    // with the counter's stamp [read: the records and the logs' delay lines, PLAN.md "Survey"].
    int64_t raw = (int64_t)now - k->est - k->delay;
    if (!k->t_have || k->t_tele != k->teleports || now < k->t_at) k->t = raw, k->t_have = 1;
    else {
        k->t += (int64_t)(now - k->t_at);
        int64_t d = raw - k->t;
        if (d > 100 * MS || d < -100 * MS) k->t = raw, k->teleports++;   // (its copies take the next pose as a jump)
        else k->t += d > MS / 4 ? MS / 4 : d < -MS / 4 ? -MS / 4 : d;
    }
    k->t_at = now, k->t_tele = k->teleports;
    return k->t;
}

// ---- This game ------------------------------------------------------------------------------------------------------
// The stamp goes on by the game's step for the frame (frame_step_now_us: what frame_rate.c gives the game, the mean of
// the last five display intervals), not by the counter's time since the last phase 0. The game moves everything by
// that step, so an enemy moves the same distance every frame whatever the frame took; stamped with the counter, the
// owner's states put that even motion at uneven times, and a copy placed at the counter's T moved by each frame's own
// time against a world moved by the game's step: in the third survey's records (one line a frame) a running Wizzrobe
// went 0.10 m every frame in its owner's game while its copy went 0.14 to 0.18 m after a 24 to 31 ms frame and 0.06 m
// after the 9 to 12 ms one that followed [read: the records, PLAN.md "Survey"]. One step a phase 0: the first version
// added the game clock's change since the last phase 0, and the present that adds to that clock runs on its own
// thread, so a phase 0 now and then saw two presents' steps and the next none: stamps 34 ms then 0.6 ms apart, 513
// times in game B and 278 in A of the fourth survey's Bokoblin run, and copies that stepped twice and stood [read:
// the records]. The stamp is pulled toward the counter by a sixteenth of the difference, at most 1 ms a frame, and set
// to it when 100 ms off (a hitch longer than the step allows, a load).
// Test (TOTK_COOP_TEST_CLOCK=<offset ms>,<ppm>): this game's counter as another PC's would read, for the stamp alone:
// that many ms ahead, and running that many millionths fast from the counter's zero, so the skew at any moment of the
// PC's counter follows from the setting alone (check.py takes it out of the probe's cross-game values). A positive
// offset only, so a counter read soon after boot stays positive. Two games on one PC share one counter, so nothing that compares
// another game's stamps with this one's (S 6.4: every enemy stream goes through its peer's T) was ever run against a
// counter of its own. The checker's record and the flip test stay on the PC's counter (coop_sess_frame_pc_ns), so
// check.py pairs the two games and both flip together. Set for one game of a pair (survey.ps1 -ClockB).
static _Atomic int64_t skew_ns;   // stamp - the PC's counter, as last stepped (0 off)
static int64_t clock_skew(uint64_t now) {
    static int on = -1;
    static double off_ns, ppm;
    if (on < 0) {
        const char *e = cfg_get("TOTK_COOP_TEST_CLOCK");
        double o = 0, p = 0;
        on = e && *e && sscanf(e, "%lf,%lf", &o, &p) >= 1 && o >= 0 && o <= 1e9 && p >= -1e4 && p <= 1e4 && (o > 0 || p != 0);
        if (on) off_ns = o * 1e6, ppm = p;
        if (e) rt_log("coop: test: clock: TOTK_COOP_TEST_CLOCK=%s: %s", e, on ? "this game's stamp skewed" : "not <offset ms 0 to 1e9>,<ppm -1e4 to 1e4>: off");
    }
    return on ? (int64_t)(off_ns + (double)now * ppm * 1e-6) : 0;
}
void coop_sess_phase0(void) {
    uint64_t pc = plat_now_ns(), step = frame_step_now_us();
    int64_t sk = clock_skew(pc);
    uint64_t now = pc + (uint64_t)sk;   // (the counter the stamp follows: the PC's own, or the skewed one under test)
    static uint64_t stamp;
    if (!stamp || !step || step > 250000) stamp = now;
    else {
        stamp += step * 1000;
        int64_t off = (int64_t)(now - stamp);
        if (off > 100000000 || off < -100000000) stamp = now;
        else stamp += (uint64_t)(off / 16 > 1000000 ? 1000000 : off / 16 < -1000000 ? -1000000 : off / 16);
    }
    atomic_store(&skew_ns, sk);
    atomic_store(&frame_ns, stamp), atomic_store(&phase0_at, pc), atomic_fetch_add(&frame_no, 1);
    int coop_runs_for_ms(void);   // coop_players.c: -1 while this game's clock and Link stand (a menu)
    if (coop_runs_for_ms() >= 0) atomic_fetch_add(&run_no, 1);
}
uint64_t coop_sess_frame_ns(void) { return atomic_load(&frame_ns); }
uint64_t coop_sess_frame_pc_ns(void) { return atomic_load(&frame_ns) - (uint64_t)atomic_load(&skew_ns); }
uint32_t coop_sess_frame_no(void) { return atomic_load(&frame_no); }
uint32_t coop_sess_run_no(void) { return atomic_load(&run_no); }
int coop_sess_paused(void) { return plat_now_ns() - atomic_load(&phase0_at) > 300000000ull; }
int coop_sess_loading(void) {   // the game's teardown flag (as coop_ent.c ent_loading reads it), or no Link yet
    uint64_t mgr = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + COOP_ACTOR_MGR_SLOT));
    uint8_t b = 0;
    if (mgr && coop_rd(mgr + 0xe1, &b, 1) && (b & 2)) return 1;
    return !coop_player_actor();
}

// Test (TOTK_COOP_TEST_SCRIPT_SYNC=1, tools/coop/follow_test.ps1's walk): the input script's timed lines ("@<ms>",
// input.c script_apply_to) start in step in both games of a pair on one PC. Each game's world clock starts at its own
// load's end, and the two loads end seconds apart (build/follow-push5: B's walk 4 s behind A's). Their clock is the world
// clock less its value at a moment both games pick alike: the first whole 2 s of the PC's counter (plat_now_ns, which
// two games on one PC share) 0.5 s or more after this game saw itself and every other game in the world (the
// heartbeats, COOP_SESS_RUNS; their loading and paused flags are set at every poll, in loads too, by coop_ent.c
// coop_ent_net, from two tests:
// the teardown flag or no Link, and no phase 0 for 300 ms). Both see that within about a heartbeat (33 ms), so both pick the same moment unless a
// 2 s mark falls in between: each logs its moment, and tools/coop/follow_check.py voids a run whose two differ. Until
// that moment the timed lines wait. Two PCs' counters are apart: not for a pair on two PCs.
static int script_sync_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_TEST_SCRIPT_SYNC"); on = e && *e == '1'; }
    return on;
}
static _Atomic uint64_t script_zero_pc;   // that moment (plat_now_ns), 0 not yet picked
static void script_sync_tick(void) {   // (the net tick)
    static int said;
    uint64_t now = plat_now_ns();
    int64_t w = frame_step_world_us();
    int peers = 0, all = w >= 0 && !coop_sess_loading() && !coop_sess_paused();
    for (int id = 1; id <= COOP_MAX_PLAYERS && all; id++) {
        if (!coop_ctr_incarnation(id) || coop_ctr_incarnation(id) == coop_ctr_me()) continue;
        peers++;
        if (coop_sess_peer(id) != COOP_SESS_RUNS) all = 0;
    }
    if (all && peers) {
        uint64_t z = (now + 500000000ull + 1999999999ull) / 2000000000ull * 2000000000ull;
        atomic_store(&script_zero_pc, z);
        rt_log("coop: test: script clock: the timed lines start at the counter's %.3f s (every game in the world at %.3f s)", z / 1e9, now / 1e9);
    } else if (w > 30000000 && !said++)
        rt_log("coop: test: script clock: %s after 30 s of world time: the timed lines have not started", peers ? "another game is not in the world" : "no other game");
}
// (input.c script_apply_to, on the input's own thread) the timed lines' clock, given the world clock w: w itself
// without the test, -1 (waiting) before the moment, and from it w less the world clock at the moment.
int64_t coop_test_script_us(int64_t w) {
    if (!script_sync_on()) return w;
    static _Atomic int64_t w_zero = INT64_MIN;
    uint64_t z = atomic_load(&script_zero_pc), now = plat_now_ns();
    if (!z || now < z || w < 0) return -1;
    int64_t b = atomic_load(&w_zero);
    if (b == INT64_MIN) {   // (the first poll at or after it: the world clock then less the time since the moment)
        b = w - (int64_t)((now - z) / 1000);
        atomic_store(&w_zero, b);
        rt_log("coop: test: script clock: zero at world %.3f s (the counter's %.3f s)", b / 1e6, z / 1e9);
    }
    return w - b;
}

// A save's load, which a travel's load is not [read: SeqExecuteLoadSaveData (vtable main+0x36dd320) and main+0x1f8efa0 ask the
// save component M, the 11th of [[[main+0x395dc70]]+0x1e8]'s list (count +0x50, array +0x58); its loader L = [M+0x140] has the
// state at +8 (main+0x881e1c: 1, 2 the file's size, 3, 4 its read, 5, 6 the game data's take of it, 7 done, 8 failed) and the
// file's type at +0xc (0 the game's own data; 2 a caption, 6 another). Done: bit 0 of M+0x14c, L+8 back to 0 (main+0x880824)].
// So: L at 3 to 6 with type 0, then no more and the bit set. Asked each net tick, which goes on through a load.
static _Atomic uint32_t saves_loaded;
uint32_t coop_sess_saves_loaded(void) { return atomic_load_explicit(&saves_loaded, memory_order_relaxed); }
static void saves_watch(void) {
    static int reading, said;
    static uint64_t from_ns;
    uint64_t S = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x395dc70)), list = S ? coop_rd_ptr(S + 0x1e8) : 0, arr = list ? coop_rd_ptr(list + 0x58) : 0;
    int32_t n = 0, st = 0, type = -1;
    uint32_t w = 0;
    uint64_t M = arr && coop_rd(list + 0x50, &n, 4) && n >= 11 ? coop_rd_ptr(arr + 0x50) : 0, L = M ? coop_rd_ptr(M + 0x140) : 0;
    int ok = L && coop_rd(L + 8, &st, 4) && coop_rd(L + 0xc, &type, 4) && coop_rd(M + 0x14c, &w, 4);
    if (ok && said != 1) said = 1, rt_log("coop: sess: the save's loader is read (state %d, type %d): a loaded save is seen", st, type);
    if (!from_ns) from_ns = plat_now_ns();
    if (!ok && !said && plat_now_ns() - from_ns > 60000000000ull)
        said = 2, rt_log("coop: sess: the save's loader is NOT read (%s): no loaded save is seen, so the Koroks' finds, the map and the travel notices keep what was before it",
                         !arr ? "no list" : !M ? "no component 11" : "not its fields");
    if (!ok) return;
    if (st >= 3 && st <= 6 && type == 0) { reading = 1; return; }
    if (!reading || (st >= 1 && st <= 8)) return;
    reading = 0;
    if (w & 1) rt_log("coop: sess: a save was loaded (%u so far)", atomic_fetch_add(&saves_loaded, 1) + 1);
}
// The net tick. (This game's paused and loading flags are stated by the entity sync, coop_ent.c coop_ent_net.)
void coop_sess_net(void) {
    saves_watch();
    if (!coop_ctr_me()) return;
    if (script_sync_on() && !atomic_load(&script_zero_pc)) script_sync_tick();
}

// ---- Peers ----------------------------------------------------------------------------------------------------------
int coop_sess_peer(int id) {
    CoopCtrHb hb;
    uint64_t age = 0;
    if (!coop_ctr_incarnation(id)) return COOP_SESS_GONE;
    if (!coop_ctr_hb(id, &hb, &age)) return COOP_SESS_SILENT;
    if (age > 3000000000ull) return COOP_SESS_GONE;
    if (hb.flags & COOP_CTR_HB_LOADING) return COOP_SESS_LOADING;
    if ((hb.flags & COOP_CTR_HB_PAUSED) || age > 1000000000ull) return COOP_SESS_PAUSED;
    return COOP_SESS_RUNS;
}
// The hold of a claim (S 4.2): the greatest, over peers that run, of (smoothed round trip + 4 x its variance) + 0.1 s,
// a peer with no sample counting 0.2 s, at most 0.4 s; 0 alone.
double coop_sess_hold_s(void) {
    double h = 0;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        if (coop_sess_peer(id) != COOP_SESS_RUNS || coop_ctr_incarnation(id) == coop_ctr_me()) continue;
        double srtt = 0, var = 0, x = coop_ctr_rtt(id, &srtt, &var) ? srtt + 4 * var + 0.1 : 0.2;
        if (x > h) h = x;
    }
    return h > 0.4 ? 0.4 : h;
}

// ---- The clock, per peer (called at phase 0 only) --------------------------------------------------------------------
void coop_sess_clock_sample(int id, int64_t peer_stamp_ns) {
    if (id < 1 || id > COOP_MAX_PLAYERS) return;
    {   // a new player on this id (or the same one joined again): its clock starts afresh, not from the one before's
        // offset, which held its copies 1 to 3 s far from every state (code review, 2026-11-17)
        static uint64_t inc_of[COOP_MAX_PLAYERS + 1];
        uint64_t inc = coop_ctr_incarnation(id);
        if (inc != inc_of[id]) inc_of[id] = inc, memset(&clocks[id], 0, sizeof clocks[id]);
    }
    uint64_t now = atomic_load(&frame_ns);
    clock_sample(&clocks[id], now, (int64_t)now - peer_stamp_ns);
}
// Stepped once a frame: a second call in the same frame (the stand-ins' pass after the enemy sync's, coop_players.c
// coop_players_phase0) gets the T the first one stepped to, so each sync that shows a peer shows it at one T.
int coop_sess_clock(int id, uint64_t interval_ns, int64_t *t_ns, int64_t *delay_ns, uint32_t *teleports) {
    if (id < 1 || id > COOP_MAX_PLAYERS || !clocks[id].have) return 0;
    static uint64_t stepped_at[COOP_MAX_PLAYERS + 1];
    uint64_t now = atomic_load(&frame_ns);
    int64_t t = clocks[id].t;
    if (stepped_at[id] != now || !clocks[id].t_have) t = clock_step(&clocks[id], now, interval_ns), stepped_at[id] = now;
    if (t_ns) *t_ns = t;
    if (delay_ns) *delay_ns = clocks[id].delay;
    if (teleports) *teleports = clocks[id].teleports;
    return 1;
}

// Which syncs this game runs, in its heartbeat's flags (S 13): two games that differ say so and neither syncs enemies.
uint32_t coop_sess_caps(void) {
    int coop_enemy_world_stands(void);   // (a menu in which phase 0 still runs: seen by the enemies not thinking)
    int coop_enemy_roll_on(void);   // coop_enemy_fx.c: the one roll (another game holds its members for this one only when this is set)
    int coop_sky_on(void);   // coop_enemy_fx.c: the sky drops (another game holds its own for this one only when this is set)
    int coop_storm_on(void);   // coop_elem.c: the storm rolled once (another game holds its storm strikes for this one only when this is set: this game syncs storms and its own weather is a thunderstorm)
    int coop_star_on(void);   // coop_enemy_fx.c: the shooting stars (the same)
    uint16_t coop_map_here(void);   // coop_notices.c: the map this Link is in, in bits 16 to 31 (COOP_CTR_HB_MAP_SHIFT)
    return COOP_CTR_HB_ENEMY | (coop_enemy_world_stands() ? COOP_CTR_HB_PAUSED : 0) | (coop_enemy_roll_on() ? COOP_CTR_HB_ROLL : 0) | (coop_sky_on() ? COOP_CTR_HB_SKY : 0) | (coop_storm_on() ? COOP_CTR_HB_STORM : 0) | (coop_star_on() ? COOP_CTR_HB_STAR : 0) |
           (uint32_t)coop_map_here() << COOP_CTR_HB_MAP_SHIFT;
}

// TOTK_COOP_DEBUG=1: the session's records (the sync audit, the entity sync's record) and the periodic measurement
// lines tests and reports read. Off for play, so a session does not measure itself every frame.
int coop_debug(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_DEBUG"); on = e && *e == '1'; }
    return on;
}
