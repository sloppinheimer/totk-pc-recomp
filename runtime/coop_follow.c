// Co-op on one PC with one gamepad, follow mode (tools/coop/play_two.ps1 -Follow; docs/coop/follow-mode.md).
// With one pad moving both games, the two Links drifted apart within seconds: each game's camera stood at its own
// angle, so one push of the stick walked each Link its own way. TOTK_COOP_FOLLOW=<the leader's player name>, set in
// both games, keeps the other game (the follower) with the leader's:
//  - the camera: each frame the follower's free camera is turned by part of the yaw between the leader's camera and
//    its own (coop_follow_orbit_yaw, called at the free camera's final angles: mouse_direct.c orbit_angles). With the
//    two cameras at one yaw, the same stick moves both Links the same way, so the follower's Link walks, runs and
//    animates by its own input, as the leader's does.
//  - the Link: it walks SIDE_M to the leader's right (the side, picked from the leader's camera at a put and kept in
//    the world until the next, so turning the camera moves neither Link). What drift is left (frame timing, a stumble,
//    a press one game took and the other did not) is put right by a put (ForceSetMatrix) at that spot, at the
//    leader's facing, once it is over SIDE_CORR_M (CORR_M while the side is off). A gap over FAR_M (a fast travel, a
//    fall) is closed by a put onto the leader's own place, and the side waits until the leader walks SIDE_BACK_M on.
// Both cameras are read the same way: each game's own camera query, as coop_cam_pack sends it (NetState.cam_dirz),
// so whether the query's direction is the view's or its back cancels. The leader is predicted to this frame from its
// last two states (on one PC both games' frame stamps are the one performance counter, coop_sess_frame_ns).
// Nothing runs while the follower is in a menu or a load, while the pad moves only the game in focus (input.c,
// pad_focus_gate: the player moves one game on purpose), while either Link is in an event or rides, or while the
// leader's state is old or in another map. While the leader rides a horse or a Lynel the follower stands by (stand_by).
// While it follows, the follower's Link takes no hit (coop_follow_shields), and
// a camera far off the leader's is turned there in one step (SNAP_DEG). The leader only records and hides its
// follower's stand-in.
// Each game hides the other's stand-in while it stands within HIDE_M of its own Link (the side off: the two Links one
// place). Beside each other, both are shown (the tester, 2026-12-17: "see both links ... a bit off to the side").
// With TOTK_COOP_DEBUG=1 each game writes logs/follow.jsonl ten times a second (its Link, its camera as the
// PlayerCamera actor has it, the counts), which tools/coop/follow_check.py pairs between the two games.
// Unset, nothing here runs: play is as before.
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_state.h"
#include "coop_sess.h"
#include "host.h"
#include "input.h"
#include "input_map.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_follow.h"
#include "coop_life.h"
#include "coop_mount.h"
#include "coop_players.h"
#include "coop_world.h"

#define CORR_M 0.25f        // a follower's Link this far (level) from the leader's is put on it
#define CORR_UP_M 1.5f      // or this far above or below it
#define FAR_M 6.0f          // a gap this large is closed by a put too, with a pause after (a load may follow)
#define HIDE_M 0.4f         // the other's stand-in hidden while within this of this game's Link (one place; beside, the
                            // follower drifts up to SIDE_CORR_M off its spot, so as near as 0.5 m, and stays shown)
#define SIDE_M 1.5f         // the follower's Link stands this far to the leader's right
#define SIDE_CORR_M 1.0f    // and is put back there once this far (level) off that spot
#define SIDE_LIFT_M 0.6f    // put this far above the higher of the two Links' heights there (the spot's ground is not read:
                            // a slope rising 0.3 m across the 1.5 m put a Link in it, Codex's review of 2026-12-18)
#define SIDE_BACK_M 3.0f    // a side turned off (a long put, puts there that did not stay) waits until the leader is this far on
#define CAM_GAIN 0.5f       // the share of the camera's yaw error put right each frame
#define CAM_RATE_DEG_S 180.0f   // and at most this fast: a wrong sign or a bad state then turns it slowly, never spins it
                                // (the first run, turned 20 degrees a frame the wrong way, spun it 1200 degrees a second)
#define STATE_MAX_NS 500000000ull   // a leader's state older than this is not followed
#define SNAP_DEG 45.0f      // a camera this far off the leader's is turned there in one step (coop_follow_orbit_yaw)
#define SNAP_OK_DEG 12.0f   // a snap stayed when the error 60 ms after it is within this (a wrong-way one on 170 leaves 20)
// NetState flags in follow mode (coop_follow_pack): bit 19 this Link's reaction bit, bit 24 a life of 4 or more lost in
// the last second, bits 26..29 this game's camera mode (input.h INPUT_CAM_*; 1 the free camera). The camera mode is for
// the logs only and nothing acts on it: input_camera_context says 1 while the free camera's hook is not called at all
// (build/follow-hit-new3, game B's own lock-on, 1.8 s at 130 to 163 degrees off with mode 1).
#define FL_CAM_SHIFT 26
#define PI_F 3.14159265f

enum { ROLE_UNSET = -1, ROLE_OFF, ROLE_LEAD, ROLE_FOLLOW };
static int role = ROLE_UNSET;
static char lead_name[COOP_NAME_SIZE];
static int focus_only(void) { int input_pad_focus_only(void); return input_pad_focus_only(); }

static int follow_role(void) {
    if (role != ROLE_UNSET) return role;
    const char *v = cfg_get("TOTK_COOP_FOLLOW"), *me = cfg_get("TOTK_COOP_NAME");
    if (!v || !*v) return role = ROLE_OFF;
    snprintf(lead_name, sizeof lead_name, "%s", v);
    role = me && !strncmp(me, lead_name, 16) ? ROLE_LEAD : ROLE_FOLLOW;
    rt_log("coop: follow: this game %s (TOTK_COOP_FOLLOW=%s)", role == ROLE_LEAD ? "leads: the other game keeps with it" : "follows the leader", lead_name);
    return role;
}

static float wrap_deg(float a) { return remainderf(a, 360.0f); }
static int finite3(const float *v) { return isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]); }
// What another game sends, checked here (docs/coop/README.md rule 7): a place within the map (12000 x 10000 m, the
// sky and the Depths within a few km up and down) and a rotation whose rows are of unit length.
static int in_world(const float p[3]) { return finite3(p) && fabsf(p[0]) < 8000 && fabsf(p[1]) < 8000 && fabsf(p[2]) < 8000; }
static int rotation_ok(const float r[9]) {
    for (int i = 0; i < 3; i++) {
        if (!finite3(r + 3 * i)) return 0;
        float l = r[3 * i] * r[3 * i] + r[3 * i + 1] * r[3 * i + 1] + r[3 * i + 2] * r[3 * i + 2];
        if (l < 0.8f || l > 1.2f) return 0;
    }
    return 1;
}
// The yaw of a direction about +Y, in degrees: increasing as it turns left (counter-clockwise seen from above). The free
// camera's own yaw (mouse_direct.c orbit_angles) grows the other way: turned by +d, this yaw fell by d (the first run,
// build/follow-dry1, turned it by +error and spun the camera 20 degrees a frame). -1000 for a direction with no level part.
static float yaw_of(const float d[3]) {
    if (!finite3(d) || d[0] * d[0] + d[2] * d[2] < 0.04f) return -1000;
    return atan2f(-d[0], -d[2]) * 180.0f / PI_F;
}

static int zl_now(void);   // (ZL held now: the camera hooks read it at their own call)
// ---- what the camera hook takes (another thread: the camera's calc)
static PlatMutex cam_lk = PLAT_MUTEX_INIT;
static float cam_pend;        // degrees still to turn, as the last tick measured
static uint64_t cam_pend_ns;  // when (plat_now_ns), 0 none
static _Atomic uint32_t n_cam_fix;
static float cam_fixed_sum;   // under cam_lk: degrees turned (absolute), since the last report
static double cam_turned;     // under cam_lk: degrees turned (absolute) in all, for the record
// Under cam_lk: the next step may turn the whole error at once (set by the tick: SNAP_DEG or more off on two ticks in a
// row), and the last such snap's moment and size, which coop_follow_tick judges
static int cam_snap;
static uint64_t snap_ns;
static float snap_deg;
static uint32_t n_snaps;
// under cam_lk: the hook's calls that may turn the camera (the follow on, and no snap held back on purpose after one
// that did not stay), for the record: flat while this camera is not the free one, or the follow waits
static uint32_t n_hook;
static uint32_t n_free;   // under cam_lk: every call of the hook (the free camera's update ran), for the record
static uint32_t n_snap_ok, n_snap_bad;   // (the tick's thread) the snaps judged stayed and not, for the record
// (the tick's thread only) the leader's states in a row with the camera SNAP_DEG or more off (one counted per new state
// of the leader, frame_ns: a state read on two ticks is one sample), and the last state counted; the snaps that did not
// stay in a row, and none until then (plat_now_ns; written under cam_lk, which the hook reads it under). All 0 after a
// wait.
static int cam_big, snap_misses;
static uint64_t cam_big_f, no_snap_until;

// The camera's yaw error is put right by CAM_GAIN of it each step, at most CAM_RATE_DEG_S. An error of SNAP_DEG or more
// is turned in one step instead, and never swept. Such errors come from the game turning one camera by itself, not from
// the stick, which both games get alike. In the tester's camp fight (build/sessions/20261128-025952) game 1's camera
// turned 58 degrees in 0.2 s while game 2's went 105 degrees the other way with its pitch set to 0, ending 175 degrees
// apart; later game 2's camera stood 100 to 178 degrees off for 2 s with this hook not called (not the free camera).
// Each was swept back at the rate cap, a second across the view: the whip. That ZL did it (game 1 locking on to a
// Bokoblin, game 2 with no target setting its camera behind its Link, then locking on to another) is inferred: the
// session records no buttons; in the scripted hit test (build/follow-hit-old2) game 2's camera went its own way in the
// three of the script's ZL holds that fell after the camp noticed the Link, and at no hit outside them. A turn in one
// step is a cut, as the game's own camera reset is. The cap stays for errors below SNAP_DEG. While a snap is not allowed
// (the error not yet seen twice, or one that did not take: the tick's check) an error of SNAP_DEG or more is not turned.
float coop_follow_orbit_yaw(void) {
    if (role != ROLE_FOLLOW || zl_now()) return 0;
    float d = 0;
    plat_mutex_lock(&cam_lk);
    // (the camera's last step: the cap is CAM_RATE_DEG_S over the time since, 4 to 50 ms. Not reset by a pause: the
    // first step after one takes the 50 ms cap, 9 degrees, once)
    static uint64_t last_ns;
    uint64_t now = plat_now_ns();
    double dt = last_ns ? (double)(now - last_ns) / 1e9 : 1.0 / 60;
    last_ns = now;
    if (dt < 1.0 / 240) dt = 1.0 / 240;
    if (dt > 1.0 / 20) dt = 1.0 / 20;
    float cap = (float)(CAM_RATE_DEG_S * dt);
    n_free++;
    if (cam_pend_ns && now - cam_pend_ns < 150000000ull) {
        if (!(fabsf(cam_pend) >= SNAP_DEG && !cam_snap && now < no_snap_until)) n_hook++;
        d = -cam_pend * CAM_GAIN;   // (the free camera's yaw grows as it turns right: measured, follow-dry1)
        if (fabsf(cam_pend) >= SNAP_DEG) {
            if (cam_snap) d = -cam_pend, cam_snap = 0, snap_ns = now, snap_deg = fabsf(cam_pend), n_snaps++;
            else d = 0;
        } else {
            if (d > cap) d = cap;
            if (d < -cap) d = -cap;
        }
        cam_pend += d;
        cam_fixed_sum += fabsf(d), cam_turned += fabsf(d);
    }
    plat_mutex_unlock(&cam_lk);
    if (d) atomic_fetch_add(&n_cam_fix, 1);
    return d;
}

// ---- The camera's pitch (the tester, 2026-12-18: in follow mode game 2's camera looked nearly straight down at the
// Links while game 1's looked level; until then only the yaw was kept). The follower's free camera is tilted by
// CAM_GAIN of the pitch between the two cameras each step, at most PITCH_RATE_DEG_S. The pitch of each camera is read
// from the same camera query as its yaw (NetState.cam_dirz, its rise), so whether that direction is the view's or its
// back is one unknown, and which way the free camera's final pitch turns the view is another. Neither is read, so the
// follower finds their product by a probe (pitch_probe): it tilts one way for PROBE_NS and keeps that sense when the
// error shrank, else tries the other. A sense that leaves the error over PITCH_BAD_DEG for PITCH_BAD_NS is dropped and
// probed again. (A first build learned it from the hook's final pitch and the query moving together; Codex's review of
// 2026-12-18: two threads' samples a frame apart could vote the wrong way, and a camera standing still never learned.)
#define PITCH_RATE_DEG_S 90.0f
// Off since the tester's play of 2026-12-18 (02:4x, game 2's follow.jsonl): the probe kept a sense that turned game 2's
// camera away from game 1's, at the rate cap down to its -89 degree limit while game 1's stayed near -10, where its
// yaw reads none and the yaw follow stopped too ("the camera randomly going crazy"); a sense dropped was soon probed
// and kept wrong again. Until the pitch is read in one convention in both games, it is not followed.
#define PITCH_FOLLOW 0
#define ZL_HOLD_NS 300000000ull   // the camera left to this game's own lock-on while ZL is held and this long after
#define PROBE_NS 400000000ull     // a probe's length
#define PROBE_MIN_DEG 5.0f        // no probe for an error under this
#define PITCH_BAD_DEG 45.0f
#define PITCH_BAD_NS 1500000000ull
static float pitch_pend;         // under cam_lk: degrees of the free camera's pitch still to turn, as the last tick measured
static uint64_t pitch_pend_ns;   // under cam_lk: when (plat_now_ns), 0 none
static int pitch_sign;           // (the tick's thread) the sense the error is turned in, once found; 0 not yet
// ZL held now (read at the hook's own call too: the tick runs before the input poll, so its read is a poll old)
static int zl_now(void) { return (int)(input_buttons_last() >> B_ZL & 1); }
// pitch: the free camera's final pitch now; low, high its limits. Returns the degrees to add to it (0 none).
float coop_follow_orbit_pitch(float pitch, float low, float high) {
    if (role != ROLE_FOLLOW || !isfinite(pitch) || zl_now()) return 0;
    float d = 0;
    plat_mutex_lock(&cam_lk);
    static uint64_t last_ns;
    uint64_t now = plat_now_ns();
    double dt = last_ns ? (double)(now - last_ns) / 1e9 : 1.0 / 60;
    last_ns = now;
    if (dt < 1.0 / 240) dt = 1.0 / 240;
    if (dt > 1.0 / 20) dt = 1.0 / 20;
    float cap = (float)(PITCH_RATE_DEG_S * dt);
    if (pitch_pend_ns && now - pitch_pend_ns < 150000000ull) {
        d = pitch_pend * CAM_GAIN;
        if (d > cap) d = cap;
        if (d < -cap) d = -cap;
        if (pitch + d > high) d = high - pitch;   // (the camera's own limits: what is left past them is not turned)
        if (pitch + d < low) d = low - pitch;
        pitch_pend -= d;
    }
    plat_mutex_unlock(&cam_lk);
    return d;
}
// The rise of a direction, in degrees (-1000 none)
static float pitch_of(const float d[3]) {
    if (!finite3(d)) return -1000;
    float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (!(l > 0.5f && l < 2.0f)) return -1000;
    float y = d[1] / l;
    return asinf(y < -1 ? -1 : y > 1 ? 1 : y) * 180.0f / PI_F;
}
// The sense to turn the error in this tick (0: none), and pitch_sign once found. err: the leader's rise less this
// camera's, now.
static int pitch_probe(float err, uint64_t now) {
    static int trial;
    static float err0;
    static uint64_t trial_ns, bad_ns, no_probe_until;
    float a = fabsf(err);
    if (pitch_sign) {   // (a sense that leaves the error large: dropped, probed again)
        if (a <= PITCH_BAD_DEG) bad_ns = 0;
        else if (!bad_ns) bad_ns = now;
        else if (now - bad_ns > PITCH_BAD_NS) {
            rt_log("coop: follow: the camera's pitch stayed %.0f degrees off the leader's for %.1f s: its sense is probed again", a, (now - bad_ns) / 1e9);
            pitch_sign = 0, bad_ns = 0;
        }
        return pitch_sign;
    }
    if (!trial) {
        if (a < PROBE_MIN_DEG || now < no_probe_until) return 0;
        trial = 1, trial_ns = now, err0 = a;
    }
    if (now - trial_ns < PROBE_NS) return trial;
    if (a < err0 - 2.0f) {   // (the error shrank by more than the noise of two reads: this sense)
        pitch_sign = trial, trial = 0;
        rt_log("coop: follow: the camera's pitch: sense %+d found (the error %.0f -> %.0f degrees in %.1f s): kept at the leader's from now", pitch_sign, err0, a, PROBE_NS / 1e9);
        return pitch_sign;
    }
    if (trial == 1) { trial = -1, trial_ns = now, err0 = a; return trial; }
    trial = 0, no_probe_until = now + 2000000000ull;   // (neither: the camera may be held by something else; again in 2 s)
    return 0;
}

// ---- the stand-ins (coop_players.c standin_eaten_hide asks for each one, on the players tick)
// (no lock: my_pos is written by coop_follow_tick and read by standin_eaten_hide, both in coop_players_tick, one thread)
static float my_pos[3];
static int my_pos_ok;
// This game's Link in follow mode (0 otherwise): coop_life.c coop_life_veto keeps its bodies and the stand-ins' from
// colliding (the two Links stand as one; a stand-in held still there shoved this Link off every put)
// (0 in a load, and once the players tick has not set it for 0.3 s: the rebuild never walks an actor freed meanwhile)
static _Atomic uint64_t own_link, own_link_ns;
uint64_t coop_follow_link(void) {
    uint64_t at = atomic_load(&own_link_ns);
    return at && plat_now_ns() - at < 300000000ull ? atomic_load(&own_link) : 0;
}
int coop_follow_hides(int net_id, uint64_t standin) {
    if (follow_role() == ROLE_OFF || !my_pos_ok || !standin) return 0;
    if (coop_mount_rides(net_id)) return 0;   // (a rider on its mount is not this Link's place: shown)
    float p[3];
    if (!coop_rd(standin + COOP_ACTOR_POS, p, 12)) return 0;
    float dx = p[0] - my_pos[0], dy = p[1] - my_pos[1], dz = p[2] - my_pos[2];
    return dx * dx + dy * dy + dz * dz < HIDE_M * HIDE_M;
}

// ---- the follower's Link takes no hit and locks on to nothing while it follows. Both Links stand at one place, so an
// enemy's blow struck both, and each game threw its own Link its own way: in every camp fight recorded the two stood over
// 1 m apart for 15 to 48 % of the time, and in the walk, where nothing hits them, never (tools/coop/follow_together.py).
// The leader's Link is the one that is fought. Hits on this one are taken out of its own lists, as a stand-in's are
// (coop_contact.c contacts_filter, blasts_filter; the hit update's thread). Not while it waits (a menu, an event, F9).
// (Its pad's ZL was taken out too until 2026-12-18; now its camera is left alone while ZL is held: "ZL" in the tick.)
static _Atomic uint64_t following_ns;   // the last tick that followed (plat_now_ns), 0 none
int coop_follow_shields(void) {
    uint64_t at = atomic_load(&following_ns);
    return at && plat_now_ns() - at < 300000000ull;
}

// ---- The follower while the leader rides (stand_by, below): it stands where it is, its pad turned off but for the
// camera's stick and the menus' buttons (input.c poll_merged; the players tick sets it, the input poll reads it)
static _Atomic uint64_t standing_by_ns;
int coop_follow_stands_by(void) {
    uint64_t at = atomic_load(&standing_by_ns);
    return at && plat_now_ns() - at < 300000000ull;
}

// ---- this Link's hit reaction and this game's camera mode, sent to the other game (coop_players.c, before the state
// is published). A hit reaction: Player component ([comps+0x3a8]) word +0xad8 bit 0x20. The Player's reaction selector
// (SelectorPlayerSchedulerReaction, AI/Player.scheduler.module.ainb node 14) keeps the reaction it picked while the bit
// is set and picks None once it is clear (its slots 40 and 41, main+0x278562c / 0x27856e0: research
// enemy/gaps/R75-gloom-held-link.md, section 1), and the bit is set by twelve node enters (main+0x23fdd58, the eaten
// node's, 0x23fe2c8, 0x23fe7d8, 0x23feca0, 0x23fefd4, 0x23ff400, 0x23ffdb4, 0x2400064, 0x24003cc, 0x240097c, 0x2400b88,
// 0x2401344: the only stores of +0xad8 that set 0x20 in the lifted code; the selector has twelve reactions besides None,
// small, medium and huge hits, a guarded hit, a guard break, a hard landing among them) [read; that each enter is one
// reaction's is inferred from the count and from the eaten node's]. A shield raised without a hit leaves it clear
// (build/follow-hit-new4, the guard hold: 24 samples). Sent in follow mode only.
// The bit alone missed throws: in build/follow-hit-new1 game B's Link, hit twice with the bit clear, flew 12 m at up to
// 25 m/s. So a life lost counts too, for a second after it (the record's react: 1 the selector's bit, 8 a life lost),
// when it is 4 or more (a heart; a Bokoblin's club took 5 to 61, while burning and arrows took 1 or 2 a second without a
// throw, and in build/follow-hit-new2 a burn's losses kept the puts off 8 s). The Link's ragdoll state and its
// animation player's ragdoll flag (facts/enemies.md sections 8 and 5.5, read for enemies) were tried and never set at
// the Link in that run's throws, so they are not used.
// This Link's life as the pack last read it (once a frame; the record takes the mask the pack left), and when it last
// fell by 4 or more. Forgotten in a load, for another Link and at the follow's waits (life_forget): a save
// loaded with less life is no hit. (the players tick's thread)
static int life_was = -1;
static uint64_t life_lost_ns, life_me;
static void life_forget(void) { life_was = -1, life_lost_ns = 0; }
static int link_reacts(uint64_t me) {
    uint64_t k = coop_actor_comps(me), pc = k ? coop_rd_ptr(k + 0x3a8) : 0;
    uint32_t w = 0;
    int m = 0;
    if (pc && coop_rd(pc + 0xad8, &w, 4) && (w & 0x20)) m |= 1;
    uint64_t now = plat_now_ns();
    if (me != life_me || coop_sess_loading()) life_forget(), life_me = me;
    int l = coop_life_of(me);
    if (l >= 0 && life_was >= 0 && l <= life_was - 4) life_lost_ns = now;
    if (l >= 0) life_was = l;
    if (life_lost_ns && now - life_lost_ns < 1000000000ull) m |= 8;
    return m;
}
static int my_react, my_hands;   // (the players tick's thread) link_reacts and the gear in hand at this frame's pack, for the record
void coop_follow_pack(uint64_t me, NetState *st) {
    if (follow_role() == ROLE_OFF) return;
    my_react = link_reacts(me), my_hands = (int)(st->flags >> COOP_ST_HAND_SHIFT & 7);
    st->flags |= (uint32_t)(input_camera_context() & 15) << FL_CAM_SHIFT;
}

// ---- the record (TOTK_COOP_DEBUG=1): logs/follow.jsonl
static uint32_t n_puts, n_far;
static void record(uint64_t me, int on) {
    static FILE *f;
    static int failed;
    static uint64_t next_ns;
    if (failed || !coop_debug()) return;
    uint64_t now = plat_now_ns();
    if (now < next_ns) return;
    next_ns = now + 100000000ull;
    if (!f && !(f = fopen("logs/follow.jsonl", "w"))) { failed = 1; return; }
    float p[3], r[9], cp[3] = {0}, cr[9] = {0};
    plat_mutex_lock(&cam_lk);
    double turned = cam_turned;
    uint32_t snaps = n_snaps, hook = n_hook, free_calls = n_free;
    plat_mutex_unlock(&cam_lk);
    if (!coop_rd(me + COOP_ACTOR_POS, p, 12) || !coop_rd(me + COOP_ACTOR_ROT, r, 36)) return;
    uint64_t cam = coop_resident_named("PlayerCamera", NULL);
    int cam_ok = cam && coop_rd(cam + COOP_ACTOR_POS, cp, 12) && coop_rd(cam + COOP_ACTOR_ROT, cr, 36);
    // (the camera's back is its rotation's third column, as coop_players.c coop_name_tags reads it; Link's front its +Z)
    float back[3] = {cr[2], cr[5], cr[8]}, fwd[3] = {-back[0], -back[1], -back[2]}, face[3] = {r[2], r[5], r[8]};
    float cy = cam_ok ? yaw_of(fwd) : -1000, fy = yaw_of(face);
    float pitch = cam_ok ? asinf(fwd[1] < -1 ? -1 : fwd[1] > 1 ? 1 : fwd[1]) * 180.0f / PI_F : 0;
    fprintf(f, "{\"t\":%llu,\"w\":%lld,\"role\":\"%s\",\"on\":%d,\"pos\":[%.3f,%.3f,%.3f],\"face\":%.2f,\"cam\":%.2f,"
               "\"pitch\":%.2f,\"campos\":[%.3f,%.3f,%.3f],\"puts\":%u,\"far\":%u,\"camfix\":%u,\"camturn\":%.2f,\"veto\":%u,"
               "\"react\":%d,\"ctx\":%d,\"snaps\":%u,\"hook\":%u,\"hands\":%d,\"snapok\":%u,\"snapbad\":%u,\"free\":%u}\n",
            (unsigned long long)now, (long long)frame_step_world_us(), role == ROLE_LEAD ? "lead" : role == ROLE_FOLLOW ? "follow" : "off", on,
            p[0], p[1], p[2], fy, cy, pitch, cp[0], cp[1], cp[2], n_puts, n_far, atomic_load(&n_cam_fix), turned, coop_life_veto_follow_count(),
            my_react, input_camera_context(), snaps, hook, my_hands, n_snap_ok, n_snap_bad, free_calls);
    fflush(f);
}

// ---- the follower, on the players tick after this game's state is made (coop_players.c)
static void say(const char *why) {
    static const char *said;
    if (why == said) return;
    said = why;
    rt_log("coop: follow: %s", why);
}

// ---- the long put (a gap over FAR_M: a fast travel, a fall). After a travel this game may not have the ground there
// loaded yet, and a Link put there fell through it, or the game took the put back (coop_notices.c travel_keep, from the
// step 4a runs). So it is held as a travel's test put is: put again, at most once a second, while this Link stands more
// than 2 m (level) off the place, or more than FAR_SINK_M under it (fallen through), and given up after 10 s; it is
// done once this Link has stood there for 30 ticks in which the world clock moved (its height settled). It is put
// FAR_LIFT_M above the leader's place, so it lands rather than starting inside a slope. No other put while it holds.
// Each put again aims at the leader's place now, not where it stood at the first (it may have walked on since), and
// waits, as the first does, while the leader falls. A gate (a menu, a load, the long put's own load, a map change)
// pauses the hold rather than ending it: on the first tick after it, its clocks (the 10 s, the second between puts)
// move on by the wait's length and its count of standing ticks starts again, so a long load does not end it at once
// and a gate that comes and goes does not hold it off for ever; its aim is the leader's place then.
#define FAR_LIFT_M 0.3f
#define FAR_SINK_M 3.0f
#define LAND_VY 3.0f        // a long put waits while the leader moves up or down faster than this (still falling)
#define PUT_FAILS 3
#define PUT_SHOW_NS 150000000ull   // a small put not taken this long after it is a miss (it may show a tick or more later)
static struct { uint64_t made_ns, put_ns, cool_until, gated_ns; int64_t last_w; int near, puts, on; } far_hold;
static struct { int pending, fails, said, air, both; uint64_t put_ns; float to[3], from[3], v[2]; uint64_t backoff_ns; } small;   // (the last small put)
static uint64_t quiet_ns;   // this Link's speed samples starting before this (plat_now_ns) are not taken: a put may show then
// No small puts until then (plat_now_ns): 20 ms after a put, or a back-off's length after PUT_FAILS misses. A load or a
// gate ends it, as it drops the misses that began it (a back-off running when a load began held the puts up to 2 s
// after it).
static uint64_t hold_until;
// This Link's ragdoll: bit 0 of byte +0x138 of its controller's CharacterExternalPlayerRagdoll, found by its name as the
// Player's own nodes find it (main+0x24105f0: the holder [[[actor+0x228]+0x50]+0x20]+0x10, its list's count +0x50 and
// entries +0x58, an entry's name by its +0x10, its cast by its +0 with main+0x1bd2e5c's type) [read]. In a ragdoll the
// controller follows the ragdoll's bodies, and whether the put moves those is not read: 8 of 17 long puts after a hit
// were taken back, the Link pulled back the way it came (follow-mode.md, "The long put taken back after a hit"). So no
// long put while the bit is set, whatever made it (a fall, a blast: a follower takes no hit), RAGDOLL_MAX_NS at most.
// 0 also when it is not found. (the players tick's thread)
#define RAGDOLL_MAX_NS 15000000000ull
static int link_ragdoll(Cpu *c, uint64_t me) {
    uint64_t k = coop_actor_comps(me), a = k ? coop_rd_ptr(k + 0x50) : 0, b = a ? coop_rd_ptr(a + 0x20) : 0, h = b ? coop_rd_ptr(b + 0x10) : 0;
    uint32_t n = 0;
    uint64_t arr = h && coop_rd(h + 0x50, &n, 4) && n <= 64 ? coop_rd_ptr(h + 0x58) : 0;
    for (uint32_t i = 0; arr && i < n; i++) {
        uint64_t e = coop_rd_ptr(arr + 8ull * i), vt = e ? coop_rd_ptr(e) : 0, f0 = vt ? coop_rd_ptr(vt) : 0, f10 = vt ? coop_rd_ptr(vt + 0x10) : 0;
        char nm[32] = "";
        if (f0 <= MOD_MAIN_BASE || f10 <= MOD_MAIN_BASE) continue;
        uint64_t np = coop_guest_call(c, f10, e, 0, 0, 0);
        if (np <= 0x10000 || !coop_rd(np, nm, 31) || strcmp(nm, "CharacterExternalPlayerRagdoll")) continue;
        uint64_t ty = coop_guest_call(c, MOD_MAIN_BASE + 0x1bd2e5c, 0, 0, 0, 0), x = ty ? coop_guest_call(c, f0, e, ty, 0, 0) : 0;
        uint8_t w = 0;
        return x > 0x10000 && coop_rd(x + 0x138, &w, 1) && (w & 1);
    }
    return 0;
}
static uint64_t ragdoll_ns;   // since when a long put waits for it; 0 none
static int ragdoll_waits(Cpu *c, uint64_t me, uint64_t now) {
    if (!link_ragdoll(c, me)) {
        if (ragdoll_ns) rt_log("coop: follow: the long put waited %.1f s for this Link's ragdoll", (now - ragdoll_ns) / 1e9);
        ragdoll_ns = 0;
        return 0;
    }
    if (!ragdoll_ns) ragdoll_ns = now;
    return now - ragdoll_ns < RAGDOLL_MAX_NS;
}
// A travel of this game's own (a test put, a fast travel: over TRAVEL_M between two ticks, a load between them or not,
// with no put of ours in the 2 s before): its Link is not put back to where the leader stood before it. The leader's own
// travel of that moment may come later, its load longer: the stop tour put game 2 back twice, two loads and 20 s
// (build/sessions/20261127-151139). Until the leader's place jumps too, this Link stands within FAR_M of it, or
// TRAVEL_HOLD_NS passed (then the leader did not travel, and the follow goes on), no long put; none is held back when the
// leader's jump came within TRAVEL_HOLD_NS before.
#define TRAVEL_M 30.0f
#define TRAVEL_HOLD_NS 20000000000ull
static uint64_t our_put_ns, travel_ns, lead_jump_ns, trav_seen_ns;
static float trav_was[3], lead_was[3];
static void travel_note(const float p[3], const float l[3], int lead_ok, uint64_t now) {
    float d = 0, e = 0;
    for (int k = 0; k < 3; k++) d += (p[k] - trav_was[k]) * (p[k] - trav_was[k]), e += (l[k] - lead_was[k]) * (l[k] - lead_was[k]);
    if (lead_ok) {
        if ((lead_was[0] || lead_was[2]) && e > TRAVEL_M * TRAVEL_M) lead_jump_ns = now, travel_ns = 0;
        memcpy(lead_was, l, 12);
    }
    if (trav_seen_ns && d > TRAVEL_M * TRAVEL_M && now - our_put_ns > 2000000000ull && !far_hold.on) {
        travel_ns = lead_jump_ns && now - lead_jump_ns < TRAVEL_HOLD_NS ? 0 : now;
        rt_log("coop: follow: this Link travelled %.0f m by its own game: %s", sqrtf(d), travel_ns ? "no long put to where the leader stood before it" : "the leader travelled too");
    }
    memcpy(trav_was, p, 12), trav_seen_ns = now;
}
// The leader's place and rotation as a ForceSetMatrix matrix (rows: rotation, then the place), lifted by lift
static void put_matrix(float m[12], const float rot[9], const float at[3], float lift) {
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) m[r * 4 + k] = rot[r * 3 + k];
        m[r * 4 + 3] = at[r];
    }
    m[7] += lift;
}
static void put_link(Cpu *c, uint64_t me, const float rot[9], const float at[3], float lift) {
    // (ForceSetMatrix's transform setter copies the matrix into the body's request block at the call,
    // facts/engine.md 6.3 "Writing a body": a matrix rewritten at the next put changes no earlier one)
    _Alignas(16) float m[12];
    our_put_ns = plat_now_ns();
    put_matrix(m, rot, at, lift);
    coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, me, (uint64_t)(uintptr_t)m, 0, 0);
}
// ---- the side (SIDE_M to the leader's right). Its vector is picked at a put and kept in the world, so a camera turn
// moves neither Link. It is turned off (the follower stands on the leader, as before) by a long put, and by puts at the
// spot that did not stay (a wall, a ledge: the spot's ground is not read), until the leader has walked SIDE_BACK_M on
// from where that was, so a spot off a cliff is not tried again on every tick.
static struct { int on, from_ok, said, up; float v[2], from[3]; } side;   // (up: puts in a row for the height alone)
// The leader's right, level, SIDE_M long: from its camera's eye to its Link (the view's forward, whichever way the
// camera query's direction points), or the Link's own front (its rotation's third column) when the eye is not sent or
// stands over it. Right of a forward (x, z) is (-z, x): yaw_of's 0 faces -Z and grows turning left (measured, its
// comment), towards -X, so facing -Z the right is +X.
static int side_pick(const NetState *L) {
    float fx = 0, fz = 0, l = 0;
    if (L->cam_have & 1) fx = L->pos[0] - L->cam_pos[0], fz = L->pos[2] - L->cam_pos[2], l = sqrtf(fx * fx + fz * fz);
    if (!(l > 0.5f && l < 50.0f)) fx = L->rot[2], fz = L->rot[8], l = sqrtf(fx * fx + fz * fz);
    if (!(l > 0.1f && l < 50.0f)) return 0;
    side.v[0] = -fz / l * SIDE_M, side.v[1] = fx / l * SIDE_M;
    return 1;
}
static void side_off(const float at[3], const char *why) {
    if (side.on && side.said++ < 50) rt_log("coop: follow: the side is off (%s): this Link stands on the leader's until it walks %.0f m on", why, SIDE_BACK_M);
    side.on = 0, side.from_ok = 1, side.up = 0;
    memcpy(side.from, at, 12);
}
static void far_put(Cpu *c, uint64_t me, const float rot[9], const float at[3], uint64_t now) {
    far_hold.made_ns = far_hold.put_ns = now, far_hold.last_w = frame_step_world_us();
    far_hold.near = far_hold.puts = 0, far_hold.on = 1, far_hold.gated_ns = 0;
    small.pending = 0;
    put_link(c, me, rot, at, FAR_LIFT_M);
}
// want: the leader's place now; lead_vy its speed up or down
static void far_keep(Cpu *c, uint64_t me, const NetState *st, const float rot[9], const float want[3], float lead_vy, uint64_t now) {
    if (far_hold.gated_ns) {   // (the first tick after a gate: its clocks move on by the wait, its standing count starts again)
        uint64_t w = now - far_hold.gated_ns;
        far_hold.made_ns += w, far_hold.put_ns += w, far_hold.gated_ns = 0, far_hold.near = 0, far_hold.last_w = frame_step_world_us();
        rt_log("coop: follow: the long put's hold goes on after a wait of %.1f s", w / 1e9);
    }
    // (dy against the lifted place: from FAR_SINK_M under it to 2 m over it)
    float dx = st->pos[0] - want[0], dy = st->pos[1] - (want[1] + FAR_LIFT_M), dz = st->pos[2] - want[2];
    if (dx * dx + dz * dz < 4.0f && dy > -FAR_SINK_M && dy < 2.0f) {
        int64_t w = frame_step_world_us();
        if (w == far_hold.last_w) return;   // (the world stood this tick: a load; only ticks it moved count)
        far_hold.last_w = w;
        if (++far_hold.near < 30) return;
        rt_log("coop: follow: this Link stands where the long put took it, %.1f s after it (%d more puts)", (now - far_hold.made_ns) / 1e9, far_hold.puts);
        far_hold.on = 0;
        return;
    }
    far_hold.near = 0;
    if (now - far_hold.made_ns > 10000000000ull) {
        rt_log("coop: follow: this Link is still %.1f m off (%.1f up) 10 s after the long put (%d more puts): given up for 5 s",
               sqrtf(dx * dx + dz * dz), dy, far_hold.puts);
        far_hold.on = 0, far_hold.cool_until = now + 5000000000ull;
        return;
    }
    if (now - far_hold.put_ns < 1000000000ull) return;   // (a second for the last put, and the load it starts)
    if (fabsf(lead_vy) > LAND_VY) return;                // (the leader falls: put again once it lands)
    if (ragdoll_waits(c, me, now)) return;               // (this Link is its ragdoll's: it would be pulled back)
    if (!far_hold.puts++) rt_log("coop: follow: this Link is %.1f m off (%.1f up) a second after the long put: put again", sqrtf(dx * dx + dz * dz), dy);
    far_hold.put_ns = now;
    put_link(c, me, rot, want, FAR_LIFT_M);
}

// The leader rides a mount this game shows (the hand play of 2026-11-29: the follower was put on the leader's place, the
// copy's back, every 20 ms, stood on it there, and took the Lynel by touch 18 times). Nothing rides along: no put and no
// camera turn; the follower's Link sits on no mount (coop_mount.c, the ride hook), takes no hit and stands by. When the
// mount is BY_FAR_M away it is put on the mount's own trail, the newest place at least BY_NEAR_M behind it, so this window
// goes on showing the ride: the copy's root there, ground the mount stood on (noted at level speed only, so not in a
// jump). At most once a second. When the leader gets off, the follow goes on as before: a gap over FAR_M is one long put.
#define BY_FAR_M 20.0f
#define BY_NEAR_M 6.0f
#define TRAIL_N 64
static void stand_by(Cpu *c, uint64_t me, const NetState *st, uint64_t mount, uint64_t now) {
    static uint64_t tr_mount, put_ns, tr_ns;
    static float tr[TRAIL_N][3], prev[3];
    static uint32_t tr_n;
    float p[3];
    if (!coop_rd(mount + COOP_ACTOR_POS, p, 12) || !in_world(p)) return;
    if (tr_mount != mount || !tr_ns || now - tr_ns > 1000000000ull) tr_mount = mount, tr_n = 0, memcpy(prev, p, 12);
    float dt = tr_n || tr_ns ? (float)((now - tr_ns) / 1e9) : 0, vy = dt > 0.001f && dt < 0.2f ? (p[1] - prev[1]) / dt : 0;
    tr_ns = now, memcpy(prev, p, 12);
    const float *l = tr_n ? tr[(tr_n - 1) % TRAIL_N] : NULL;
    if (fabsf(vy) < LAND_VY && (!l || (p[0] - l[0]) * (p[0] - l[0]) + (p[2] - l[2]) * (p[2] - l[2]) > 1.0f)) memcpy(tr[tr_n++ % TRAIL_N], p, 12);
    float dx = p[0] - st->pos[0], dy = p[1] - st->pos[1], dz = p[2] - st->pos[2];
    if (dx * dx + dy * dy + dz * dz < BY_FAR_M * BY_FAR_M || now - put_ns < 1000000000ull || fabsf(vy) > LAND_VY) return;
    for (uint32_t k = 0; k < tr_n && k < TRAIL_N; k++) {
        const float *q = tr[(tr_n - 1 - k) % TRAIL_N];
        float ex = p[0] - q[0], ez = p[2] - q[2], d = sqrtf(ex * ex + ez * ez);
        if (d < BY_NEAR_M) continue;
        float rot[9] = {ez / d, 0, ex / d, 0, 1, 0, -ex / d, 0, ez / d};   // (upright, facing the mount: a Link's front is its +Z)
        put_ns = now;
        put_link(c, me, rot, q, FAR_LIFT_M);
        static int said;
        if (said++ < 50) rt_log("coop: follow: the leader's mount is %.0f m off: this Link put on its trail, %.1f m behind it", sqrtf(dx * dx + dy * dy + dz * dz), d);
        return;
    }
}

void coop_follow_tick(Cpu *c, uint64_t me, const NetState *st) {
    if (!me) {   // (no Link: a load. A put still pending is judged against nothing after it, as after a gate)
        atomic_store(&own_link, 0);
        life_forget();
        small.pending = 0, small.fails = 0, small.both = 0, small.backoff_ns = 0, hold_until = 0, quiet_ns = plat_now_ns() + PUT_SHOW_NS;
        if (far_hold.on && !far_hold.gated_ns) far_hold.gated_ns = plat_now_ns();   // (the long put's hold paused, as at a gate)
        return;
    }
    if (follow_role() == ROLE_OFF) {   // TOTK_COOP_TEST_FOLLOW_RECORD=1: the record alone (tools/coop/follow_test.ps1 -Off)
        static int rec_on = -1;
        if (rec_on < 0) { const char *e = cfg_get("TOTK_COOP_TEST_FOLLOW_RECORD"); rec_on = e && *e == '1'; }
        if (rec_on) record(me, 0);
        return;
    }
    memcpy(my_pos, st->pos, 12), my_pos_ok = finite3(st->pos);
    atomic_store(&own_link, coop_sess_loading() ? 0 : me), atomic_store(&own_link_ns, plat_now_ns());
    int on = 0;
    if (role == ROLE_FOLLOW) {
        static int lead_id;
        static NetState L;
        static struct { uint64_t f; float pos[3], yaw; int yaw_ok; } prev, last;   // the leader's last two states
        static uint32_t r_puts, r_far, r_blocked;
        static float worst, cam_err_worst, pitch_worst;
        static uint64_t report_ns;
        uint64_t age = 0, now = plat_now_ns();
        const char *why = NULL;
        if (!lead_id || !coop_net_remote(lead_id, &L, &age)) {   // (find the leader by its name)
            int ids[COOP_MAX_PLAYERS];
            char names[COOP_MAX_PLAYERS][COOP_NAME_SIZE];
            int n = coop_net_players(ids, names, COOP_MAX_PLAYERS);
            lead_id = 0;
            for (int i = 0; i < n; i++) if (!strncmp(names[i], lead_name, 16)) lead_id = ids[i];
            if (!lead_id || !coop_net_remote(lead_id, &L, &age)) why = "waits: the leader is not in the session";
        }
        if (!why && (age > STATE_MAX_NS || !L.frame_ns)) why = "waits: the leader's state is old";
        else if (!why && !in_world(L.pos)) why = "waits: the leader's place is not in the world";
        else if (!why && !rotation_ok(L.rot)) why = "waits: the leader's rotation is not one";
        else if (!why && L.map != st->map) why = "waits: the leader is in another map";
        else if (!why && (coop_sess_loading() || coop_runs_for_ms() < 0)) why = "waits: this game is in a menu or a load";
        else if (!why && focus_only()) why = "waits: the pad moves only the game in focus";
        else if (!why && (((L.flags | st->flags) >> COOP_ST_EVENT_SHIFT) & 3)) why = "waits: a Link is in an event";
        else if (!why && (L.ride_owner || st->ride_owner)) why = "waits: a Link rides";
        travel_note(st->pos, L.pos, !why, now);
        uint64_t mount = why ? 0 : coop_mount_rides(lead_id);
        // (half a second on: at a change of owner its rider is unstated for a frame or two, coop_mount_forget, and a put
        // then would take this Link onto the mount)
        static uint64_t mount_ns;
        if (mount) mount_ns = now;
        int by = !why && mount_ns && now - mount_ns < 500000000ull;
        atomic_store(&standing_by_ns, by ? now : 0);
        if (by) {
            why = "stands by: the leader rides a mount";
            if (mount) stand_by(c, me, st, mount, now);
        }
        if (!why) {
            on = 1;
            atomic_store(&following_ns, now);
            say("follows the leader");
            float ly = (L.cam_have & 1) ? yaw_of(L.cam_dirz) : -1000;
            if (L.frame_ns != last.f) prev = last, last.f = L.frame_ns, memcpy(last.pos, L.pos, 12), last.yaw = ly, last.yaw_ok = ly > -999;
            // The leader at this frame: its last state carried on at its velocity and turn rate (at most 0.15 s)
            uint64_t fnow = st->frame_ns ? st->frame_ns : coop_sess_frame_ns();
            double dt = fnow > last.f ? (double)(fnow - last.f) / 1e9 : 0, span = prev.f && last.f > prev.f ? (double)(last.f - prev.f) / 1e9 : 0;
            if (dt > 0.15) dt = 0.15;
            float want[3];
            memcpy(want, L.pos, 12);
            int moving = span > 0.005 && span < 0.2;
            for (int k = 0; k < 3 && moving; k++) want[k] += (float)((last.pos[k] - prev.pos[k]) / span * dt);
            if (!in_world(want)) memcpy(want, L.pos, 12);   // (a jump between two states: no carrying on)
            float dx = want[0] - st->pos[0], dy = want[1] - st->pos[1], dz = want[2] - st->pos[2], level = sqrtf(dx * dx + dz * dz);
            if (level > worst) worst = level;
            // The leader's fall speed (its last two states): a far put waits until the leader has landed
            float lead_vy = moving ? (float)((last.pos[1] - prev.pos[1]) / span) : 0;
            int far = level > FAR_M || fabsf(dy) > 4 * CORR_UP_M;
            if (!far) travel_ns = 0, ragdoll_ns = 0;
            // The spot beside the leader (the side): back on once the leader is SIDE_BACK_M from where it went off
            if (!side.on && !far_hold.on) {
                float bx = want[0] - side.from[0], bz = want[2] - side.from[2];
                if ((!side.from_ok || bx * bx + bz * bz > SIDE_BACK_M * SIDE_BACK_M) && side_pick(&L)) side.on = 1;
            }
            float spot[3] = {want[0], want[1], want[2]};
            if (side.on) spot[0] += side.v[0], spot[2] += side.v[1];
            float sx = spot[0] - st->pos[0], sz = spot[2] - st->pos[2], slevel = sqrtf(sx * sx + sz * sz);
            int off_spot = side.on ? (slevel > SIDE_CORR_M || fabsf(dy) > 2 * CORR_UP_M) : (level > CORR_M || fabsf(dy) > CORR_UP_M);
            if (far && travel_ns && now - travel_ns < TRAVEL_HOLD_NS) far = 2;   // (the leader's place is from before this game's own travel)
            // This Link's own speed (level, and up or down), from its places on the last two ticks (fresh), none (0) on
            // a tick without such a sample: while a put has not shown yet, and on the tick it showed on (its jump is no
            // speed of this Link's). A small put is made only on a tick with one, so it takes this Link's speed then.
            static float my_last[3], my_v[2], my_vy;
            static uint64_t my_last_ns;
            int fresh = my_last_ns && my_last_ns >= quiet_ns && !small.pending && now - my_last_ns > 5000000ull && now - my_last_ns < 200000000ull;
            if (!fresh) my_v[0] = my_v[1] = my_vy = 0;
            else {
                float it = 1.0f / (float)((now - my_last_ns) / 1e9);
                my_v[0] = (st->pos[0] - my_last[0]) * it, my_v[1] = (st->pos[2] - my_last[2]) * it, my_vy = (st->pos[1] - my_last[1]) * it;
                if (!(my_v[0] * my_v[0] + my_v[1] * my_v[1] < 1600)) my_v[0] = my_v[1] = 0;   // (over 40 m/s: no speed of its own)
                if (!(fabsf(my_vy) < 40)) my_vy = 40;
            }
            memcpy(my_last, st->pos, 12), my_last_ns = now;
            // A small put that did not take: by PUT_SHOW_NS after it, this Link not standing at where it was put carried
            // on by its own velocity at the put (a sprinting or gliding Link is a metre on in 0.15 s): taken once it
            // stands nearer that than its place before the put carried on alike, the height counted (the two are over
            // CORR_M apart level or CORR_UP_M up or down: a put is made only then), and within CORR_M of it, so its old
            // place never reads as a take; or once it stands within 0.2 m of the put's place itself. A put does not always show on the next tick: in build/follow-push2 a Link put while it stood
            // still stood where it was put 0.1 s later, yet the next tick read it 5 m off, three times, and the puts
            // backed off to 2 s while the gap grew to 8 m. So a put is pending until this Link stands at it (taken) or
            // PUT_SHOW_NS passed (a miss), and no other small put is made meanwhile. A miss: a body only this game has
            // stands there, or the game undid it. Its own speed, not the leader's: a Link held by a body has none of its
            // own. After PUT_FAILS misses in a row the puts back off (0.25 s doubling to 2 s), so this Link is not put
            // into it every 20 ms against its own input. A put made while this Link moved up or down faster than
            // LAND_VY is not judged: a Link in the air drifts off a put by its fall, not by a body (its own speed only:
            // a leader on a long fall, a climb or a lift leaves a blocked follower's puts judged).
            if (small.pending) {
                float el = (float)((now - small.put_ns) / 1e9), cx = small.v[0] * el, cz = small.v[1] * el;
                float ex = st->pos[0] - small.to[0] - cx, ez = st->pos[2] - small.to[2] - cz, ey = st->pos[1] - small.to[1];
                float fx = st->pos[0] - small.from[0] - cx, fz = st->pos[2] - small.from[2] - cz, fy = st->pos[1] - small.from[1];
                float e2 = ex * ex + ez * ez;
                // (with the height: a put for the height alone, a stair or a ledge, has its two places level apart by
                // less than CORR_M; and the plain disc around the put's place, no velocity: a Link that stopped or
                // turned after the put stands there. Its old place is never within the disc, CORR_M off level or
                // CORR_UP_M up or down, but carried on at its speed it may be: a Link the game put back, walking on,
                // would pass through the disc 33 ms after a put 0.3 m ahead of it at 3 m/s. So the disc is a take only
                // while this Link stands 0.2 m or more off its old place carried on, the height counted. Within both,
                // the tick tells a Link that took the put and stopped from one put back and walking on not at all:
                // it decides nothing, and a put whose 0.15 s end on such a tick is not judged, neither take nor miss)
                float dx0 = st->pos[0] - small.to[0], dz0 = st->pos[2] - small.to[2], f2 = fx * fx + fz * fz + fy * fy;
                int disc = dx0 * dx0 + dz0 * dz0 <= 0.2f * 0.2f && fabsf(ey) <= 0.5f * CORR_UP_M, both = disc && f2 < 0.2f * 0.2f;
                int took = (e2 + ey * ey < f2 && e2 <= CORR_M * CORR_M && fabsf(ey) < CORR_UP_M) || (disc && !both);
                if (took || now - small.put_ns > PUT_SHOW_NS) {
                    small.pending = 0, quiet_ns = now;
                    // (an end within 0.2 m of both decides nothing by itself; twice in a row it is a Link held partway, by a
                    // body only this game has, and counts as a miss: the puts pushed it into the body every 20 ms, no back-off)
                    int half = !took && both && ++small.both < 2;
                    if (took || !both) small.both = 0;
                    if (!small.air && took) small.fails = 0, small.backoff_ns = 0;
                    else if (!small.air && !half && ++small.fails >= PUT_FAILS && side.on) side_off(want, "it does not stay beside it"), small.fails = 0;
                    else if (!small.air && !half && small.fails >= PUT_FAILS) {
                        small.backoff_ns = small.backoff_ns ? (small.backoff_ns * 2 > 2000000000ull ? 2000000000ull : small.backoff_ns * 2) : 250000000ull;
                        hold_until = now + small.backoff_ns, r_blocked++;
                        if (small.backoff_ns >= 2000000000ull && !small.said++)
                            rt_log("coop: follow: this Link does not stay where it is put (%.2f m off %.2f s after): the puts wait 2 s between", sqrtf(ex * ex + ez * ez), el);
                    }
                }
            }
            if (far_hold.on) {
                int before = far_hold.puts;
                far_keep(c, me, st, L.rot, want, lead_vy, now);
                if (far_hold.puts != before) quiet_ns = now + PUT_SHOW_NS;
            } else if (far != 2 && now >= hold_until && now >= far_hold.cool_until && (far || off_spot) && !(far && fabsf(lead_vy) > LAND_VY) && (far || fresh) && !(far && ragdoll_waits(c, me, now))) {
                if (far) {
                    far_put(c, me, L.rot, want, now);
                    quiet_ns = now + PUT_SHOW_NS;
                    n_far++, r_far++;
                    side_off(want, "a long put");
                    rt_log("coop: follow: %.1f m from the leader's Link (%.1f up): moved onto it, held until it stands (world %.2f s)", level, dy, frame_step_world_us() / 1e6);
                } else {
                    // A put beside the leader for the height alone (level within SIDE_CORR_M) twice in a row: the spot is off a
                    // ledge, a put there in the air reads as taken, and this Link would fall and be put back on every tick
                    if (side.on && slevel <= SIDE_CORR_M && ++side.up >= 2) side_off(want, "it falls from the spot"), memcpy(spot, want, 12);
                    else if (side.on && slevel > SIDE_CORR_M) side.up = 0;
                    if (side.on && side_pick(&L)) {   // (picked again: the spot is the leader's right as the camera stands now)
                        spot[0] = want[0] + side.v[0], spot[2] = want[2] + side.v[1];
                        spot[1] = fmaxf(want[1], st->pos[1]) + SIDE_LIFT_M;
                    }
                    if (!in_world(spot)) memcpy(spot, want, 12);   // (the spot itself checked, not only the leader's place)
                    put_link(c, me, L.rot, spot, 0);
                    n_puts++, r_puts++, hold_until = now + 20000000ull;
                    small.pending = 1, small.put_ns = now, memcpy(small.v, my_v, 8), memcpy(small.to, spot, 12), memcpy(small.from, st->pos, 12);
                    small.air = fabsf(my_vy) > LAND_VY;
                }
            }
            // ZL (the tester, 2026-12-18: "follow mode doesn't copy ZL presses"). The follower's pad keeps ZL now, so its
            // Link shields, strafes and side-hops as the leader's does. Its lock-on aims its camera at a target of its
            // own (the two games' targets are not shared), and the follow swept that camera back while it was held, the
            // whip (above: "Hits"). So while ZL is held here and ZL_HOLD_NS after, neither the yaw nor the pitch is turned
            // and no snap is made or judged; then the follow takes the camera back as after any wait.
            static uint64_t zl_ns;
            if (zl_now()) zl_ns = now;
            int zl = zl_ns && now - zl_ns < ZL_HOLD_NS;
            if (zl) {
                plat_mutex_lock(&cam_lk);
                cam_pend_ns = 0, pitch_pend_ns = 0, cam_snap = 0, cam_big = 0, cam_big_f = 0, snap_ns = 0;
                plat_mutex_unlock(&cam_lk);
            }
            // The camera: the yaw between the leader's camera, carried on at its turn rate, and this game's
            float my = (st->cam_have & 1) ? yaw_of(st->cam_dirz) : -1000;
            static int said_cam;
            if (zl) {
            } else if (last.yaw_ok && my > -999) {
                float lyaw = last.yaw, lrate = 0;
                if (moving && prev.yaw_ok) {
                    float rate = wrap_deg(last.yaw - prev.yaw) / (float)span;
                    if (fabsf(rate) < 720) lyaw += rate * (float)dt, lrate = rate;
                }
                float err = wrap_deg(lyaw - my);
                if (fabsf(err) > cam_err_worst) cam_err_worst = fabsf(err);
                // The snap (coop_follow_orbit_yaw): allowed once the error was SNAP_DEG or more on two ticks in a row
                // (one bad read never turns the view). One that did not take (60 ms on, still over SNAP_OK_DEG off the
                // leader's yaw then: the game still moving that camera itself, as in its reset's blend, or the wrong way)
                // is tried again 0.25 s on;
                // after four in a row that did not take (a wrong sign would double the error each time) not for 5 s.
                // Meanwhile the error is not turned at all (coop_follow_orbit_yaw), never swept.
                static int n_snap_said;
                if (fabsf(err) < SNAP_DEG) cam_big = 0;
                else if (last.f != cam_big_f) cam_big++, cam_big_f = last.f;
                float took_deg = 0;
                int judged = 0;
                plat_mutex_lock(&cam_lk);
                if (snap_ns && now - snap_ns >= 60000000ull) {
                    // (stayed: within SNAP_OK_DEG, plus the leader's turn rate over the time since the snap's aim, the
                    // tick before it. err already carries the leader's yaw on at that rate, but the rate is the last two
                    // states' and lags a flick: the camera aimed at where the leader was going then, and a turn
                    // speeding up or stopping since leaves it off by up to that rate times the time. So the term is
                    // counted, capped at 200 degrees a second: a leader's cut of 100 degrees in 0.15 s reads as 667,
                    // which would allow 65 to 80 degrees and pass a snap still 40 to 60 off, so the back-off never
                    // came)
                    float tol = SNAP_OK_DEG + fminf(fabsf(lrate), 200.0f) * (float)((now - snap_ns) / 1e9 + 0.02);
                    judged = fabsf(err) > tol ? -1 : 1, took_deg = snap_deg, snap_ns = 0;
                    if (judged > 0) n_snap_ok++;
                    else n_snap_bad++;
                    if (judged > 0) snap_misses = 0;
                    else no_snap_until = now + (++snap_misses >= 4 ? (snap_misses = 0, 5000000000ull) : 250000000ull);
                }
                cam_snap = cam_big >= 2 && now >= no_snap_until && !snap_ns;
                cam_pend = err, cam_pend_ns = now;
                plat_mutex_unlock(&cam_lk);
                if (judged && n_snap_said++ < 100)
                    rt_log("coop: follow: the camera, %.0f degrees off the leader's, turned there in one step: %s (now %.1f off; this camera's mode %u, the leader's %u)",
                           took_deg, judged > 0 ? "it stays" : "it did not stay, tried again later", err, (st->flags >> FL_CAM_SHIFT) & 15, (L.flags >> FL_CAM_SHIFT) & 15);
            } else if (!said_cam++) rt_log("coop: follow: %s sends no camera direction: the cameras are not kept together", last.yaw_ok ? "this game" : "the leader");
            // The pitch: the leader's camera's rise against this one's, in the free camera's sense once learned
            {
                float mp = (st->cam_have & 1) ? pitch_of(st->cam_dirz) : -1000, lp = (L.cam_have & 1) ? pitch_of(L.cam_dirz) : -1000;
                if (PITCH_FOLLOW && !zl && mp > -999 && lp > -999) {
                    float perr = lp - mp;
                    int sense = pitch_probe(perr, now);
                    if (fabsf(perr) > pitch_worst) pitch_worst = fabsf(perr);
                    if (sense) {
                        plat_mutex_lock(&cam_lk);
                        pitch_pend = sense * perr, pitch_pend_ns = now;
                        plat_mutex_unlock(&cam_lk);
                    }
                }
            }
        } else {
            say(why);
            atomic_store(&following_ns, by ? now : 0);   // (standing by it takes no hit: coop_follow_shields)
            // (a put waiting for its check is judged against a target from before the wait: dropped, as are the
            // misses counted towards the back-off; a long put's hold is paused, started again after: far_keep)
            small.pending = 0, small.fails = 0, small.both = 0, small.backoff_ns = 0, hold_until = 0, quiet_ns = now + PUT_SHOW_NS;
            if (far_hold.on && !far_hold.gated_ns) far_hold.gated_ns = now;
            plat_mutex_lock(&cam_lk);
            cam_pend_ns = 0, cam_snap = 0, cam_big = 0, cam_big_f = 0, snap_ns = 0, snap_misses = 0, no_snap_until = 0, pitch_pend_ns = 0;
            plat_mutex_unlock(&cam_lk);
            life_forget();
        }
        if (now - report_ns > 5000000000ull) {   // (every 5 s while anything happened)
            if (report_ns && (r_puts || r_far || worst > 0))
                rt_log("coop: follow: the last 5 s: %u corrections (%u backed off: it did not stay) and %u long ones of this Link, the largest gap before one %.2f m; "
                       "the camera's largest yaw error %.1f degrees, turned %.1f degrees in all; its largest pitch error %.1f degrees%s; %u contacts of this Link with a stand-in refused so far",
                       r_puts, r_blocked, r_far, worst, cam_err_worst, cam_fixed_sum, pitch_worst, pitch_sign ? "" : " (not kept yet: its sense not learned)", coop_life_veto_follow_count());
            report_ns = now, r_puts = r_far = r_blocked = 0, worst = cam_err_worst = pitch_worst = 0;
            plat_mutex_lock(&cam_lk);
            cam_fixed_sum = 0;
            plat_mutex_unlock(&cam_lk);
        }
    } else on = 1;
    record(me, on);
}
