// A ragdoll's pose on a copy (docs/coop/enemy-sync.md B.7; research R12).
//
// A copy shows its owner's enemy by the root's place and the animation commands; a ragdoll is neither: its bones are
// driven by physics bodies in the game that runs the enemy. The copy's own ragdoll is not started (it would fight the
// static body and the written root, and two games' ragdolls part at the first bounce). While the owner's enemy is in
// any ragdoll state (its ragdoll component's state [[comps+0x3e8]+0x20]: 3 full, 2 partial: a flinch, 1 recovering), the owner's
// game sends the skeleton's local records as they stand after the enemy's model phase, every other frame, latest
// only; the copy's game writes the two newest, blended, over its own skeleton right after the actor's model phase
// (main+0x245030) and pushes the model, as the stand-ins' poses are put. A copy with no pose newer than 0.3 s shows
// its own animation again. A pose goes in parts of POSE_PART bytes (89 bones each), one latest-only message a part,
// and the copy takes it once every part of the same pose has come: one message of 1100 bytes, the transport's
// datagram, held 89 bones, and a Lynel's or a Hinox's skeleton has more, so their poses were never sent and the other
// game showed a dead Hinox kneeling in its Die clip while its owner's lay in its ragdoll (the tester's Hinox play on
// 0c71f55f; no "en: pose:" line in either game, while a Lizalfos's in the same build were sent and put).
//
// The records are read after the owner's own model phase (the phase reads the ragdoll's bodies back into the pose,
// main+0x2752c8, and turns the pose into the records, main+0x289620), with the actor's place and turn of the same
// instant: bone 0's record is from the actor's matrix. The copy writes the records, sets the model's matrix from its
// own actor (it was found stale on a copy), marks the model changed (bit 0 of model+0x240: without it the push keeps
// the old final matrices) and pushes (research R12b). The actor's place and turn from the packet are NOT written
// (TOTK_COOP_EN_TEST_POSEROOT=1 writes them): the copy's root stays the stated one.
// Measured in two games (TOTK_COOP_EN_TEST_POSE=1: three bones' places from bone 0, per pose, in both): 2.3 cm
// median, 50 cm at worst (the copy's stated turn is a little behind the pose's); bone 0 moves 7 cm by the put.
// TOTK_COOP_EN_POSE=0 turns it off.
#include <math.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "cfg.h"
#include "coop_enemy.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

void rt_dispatch(Cpu *c);
uint64_t en_state_key(Enid id);   // coop_enemy_copy.c: the latest-only key of an enemy's messages
// Test (TOTK_COOP_EN_TEST_POSE=1): three bones' places from the actor's, in the game that runs the ragdoll at each pose
// it sends and in the copy's game at the start of the copy's next calc after a pose was put, with the pose's number:
// the two agree when what was put is what the copy's skeleton holds for the frame's picture.
static int coop_enemy_bone_world(uint64_t a, int bone, float out[3]);
static int pose_test(void) {
    static int v = -1;
    if (v < 0) v = cfg_get("TOTK_COOP_EN_TEST_POSE") != NULL;
    return v;
}
static void pose_say(const char *who, uint64_t actor, uint32_t seq, EnCell *m) {
    static _Atomic int said;
    float b[3][3] = {{0}};
    if (!pose_test() || atomic_fetch_add(&said, 1) >= 400) return;
    coop_enemy_bone_world(actor, 5, b[0]), coop_enemy_bone_world(actor, 20, b[1]), coop_enemy_bone_world(actor, 40, b[2]);
    int16_t ei = atomic_load(&m->en);
    seq = (seq & 0xffff) | (uint32_t)(ei >= 0 ? (uint32_t)(en_tab[ei].id.a * 2654435761u) & 0x7fff0000u : 0);   // (the pose's number with its enemy's name in the high half)
    rt_log("coop: en: pose: test: %s pose %u: bone 5 at %.3f %.3f %.3f, bone 20 at %.3f %.3f %.3f, bone 40 at %.3f %.3f %.3f", who, seq, b[0][0], b[0][1], b[0][2], b[1][0], b[1][1], b[1][2], b[2][0], b[2][1], b[2][2]);
}
static _Atomic uint32_t put_seq[4096];   // per cell: the number of the pose last put on the copy (0 none)
#define POSE_PART 1100   // bytes of a pose in one message
#define POSE_PARTS 4     // parts at most: PUP_BONES bones
#define POSE_MAX (POSE_PART * POSE_PARTS)

// ---- The skeleton and the small math the bones need (the same as coop_world.c's, which the stand-ins' poses use) -------
#define POSE_BONE 12
#define PUP_BONES 330
static int16_t q16(float v, float scale) {
    float x = v * scale;
    return (int16_t)(x > 32767 ? 32767 : x < -32767 ? -32767 : x);
}

static void mat_quat(const float r[9], float q[4]) {   // rows; q x y z w
    float trc = r[0] + r[4] + r[8];
    if (trc > 0) { float s = sqrtf(trc + 1) * 2; q[3] = s / 4, q[0] = (r[7] - r[5]) / s, q[1] = (r[2] - r[6]) / s, q[2] = (r[3] - r[1]) / s; }
    else if (r[0] > r[4] && r[0] > r[8]) { float s = sqrtf(1 + r[0] - r[4] - r[8]) * 2; q[3] = (r[7] - r[5]) / s, q[0] = s / 4, q[1] = (r[1] + r[3]) / s, q[2] = (r[2] + r[6]) / s; }
    else if (r[4] > r[8]) { float s = sqrtf(1 + r[4] - r[0] - r[8]) * 2; q[3] = (r[2] - r[6]) / s, q[0] = (r[1] + r[3]) / s, q[1] = s / 4, q[2] = (r[5] + r[7]) / s; }
    else { float s = sqrtf(1 + r[8] - r[0] - r[4]) * 2; q[3] = (r[3] - r[1]) / s, q[0] = (r[2] + r[6]) / s, q[1] = (r[5] + r[7]) / s, q[2] = s / 4; }
}

static void quat_mat(const float q[4], float r[9]) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    r[0] = 1 - 2 * (y * y + z * z), r[1] = 2 * (x * y - z * w), r[2] = 2 * (x * z + y * w);
    r[3] = 2 * (x * y + z * w), r[4] = 1 - 2 * (x * x + z * z), r[5] = 2 * (y * z - x * w);
    r[6] = 2 * (x * z - y * w), r[7] = 2 * (y * z + x * w), r[8] = 1 - 2 * (x * x + y * y);
}

static void qblend(const float a[4], const float b[4], float f, float out[4]) {
    float dot = 0, l = 0;
    for (int k = 0; k < 4; k++) dot += a[k] * b[k];
    float sg = dot < 0 ? -1.0f : 1.0f;
    for (int k = 0; k < 4; k++) out[k] = a[k] * (1 - f) + b[k] * sg * f, l += out[k] * out[k];
    l = sqrtf(l);
    for (int k = 0; k < 4; k++) out[k] = l > 0 ? out[k] / l : k == 3;
}

static int is_skeleton(uint64_t s) {
    uint64_t w[0xd];
    uint16_t n = 0;
    if (!coop_rd(s, w, sizeof w) || !coop_rd(s + 0x48, &n, 2)) return 0;
    // (from 4 bones: the arrays' sizes and the shared pointer decide; with 20 the drawn-pose probe saw none of a Keese's
    // frames in the family repro of 2026-11-21 [seen; guess: its skeleton has fewer bones])
    return n >= 4 && n <= 600 && w[4] && w[4] == w[0xc] && (w[3] - w[4] == (uint64_t)n * 0x40 || w[0xb] - w[4] == (uint64_t)n * 0x40);
}

static uint64_t enemy_model(uint64_t a) { return coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x8) + 0x28); }
// An actor's body skeleton from its model: model +0x18 +0 +0x58 +0xb0.
static uint64_t enemy_skeleton(uint64_t a) {
    static const uint32_t path[4] = {0x18, 0, 0x58, 0xb0};
    uint64_t sk = enemy_model(a);
    for (int i = 0; i < 4 && sk; i++) sk = coop_rd_ptr(sk + path[i]);
    return sk && is_skeleton(sk) ? sk : 0;
}

// ---- An enemy's bones, packed and put -------------------------------------------------------------------------------------
// The skeleton's local records as epose_pack sends them: u16 bones, then 12 bytes a bone (the rotation's smallest three
// quaternion components and the translation in 1/512 m, POSE_TSCALE). 0: no skeleton, or it does not fit.
// (1/512 m, +-64 m: a Molduga's Skl_Root stands 8 to 30 m from Root, its sand offset in it [seen: b3dd753b's records],
// which 1/4096 m, +-8 m, clamped: its streamed copy stood 0.2 m off at every bone)
#define POSE_TSCALE 512.0f
// u16 bones, the actor's place (3 floats) and turn (a quaternion), then its model's matrix against the actor: the place
// in the actor's frame (3 floats) and the turn (a quaternion), model+0x1f8 as the owner's model phase left it
#define POSE_ROOT 58
#define POSE_SCALE_E 8   // a scaled bone after the bones: u16 bone, three int16 scales at 1/4096
// ---- Test: one option on and off by turns in one run (TOTK_COOP_EN_TEST_FLIP=<prepush|scale>,<s>) -------------------
// One run per setting could not decide a few percent: the Lynel's streamed frames over 0.15 m went from 33 % to 72 %
// between two runs that changed nothing it used (build/survey-prepush, build/survey-scale, 2026-11-21). With this, the
// option is on in the odd windows of <s> seconds of the session clock (coop_sess_frame_ns, the clock both games stamp
// their states with) and off in the even ones, in both games at once; each frame line says which (coop_check.c "fo"), so
// check.py judges the same enemies in the same fight on and off. The option's own setting is then not read.
enum { FLIP_NONE, FLIP_PREPUSH, FLIP_SCALE, FLIP_MODELROOT, FLIP_PICKPLACE, FLIP_EASE, FLIP_PACK, FLIP_RAGT, FLIP_PICKHYST, FLIP_RESUME, FLIP_SPAN, FLIP_HOEASE, FLIP_POSEALL, FLIP_BUDGET, FLIP_HOLD, FLIP_STPACK, FLIP_ARMS, FLIP_RANGE, FLIP_KEYACK, FLIP_PLACE, FLIP_TAKESTATE, FLIP_RIDEPOSE };
static int flip_which(double *period) {
    static int which = -1;
    static double per = 10;
    if (which < 0) {
        const char *e = cfg_get("TOTK_COOP_EN_TEST_FLIP");
        char nm[16] = "";
        double p = 0;
        which = FLIP_NONE;
        if (e && sscanf(e, "%15[^,],%lf", nm, &p) == 2 && p >= 1) {
            which = !strcmp(nm, "prepush") ? FLIP_PREPUSH : !strcmp(nm, "scale") ? FLIP_SCALE : !strcmp(nm, "modelroot") ? FLIP_MODELROOT : !strcmp(nm, "pickplace") ? FLIP_PICKPLACE : !strcmp(nm, "ease") ? FLIP_EASE : !strcmp(nm, "pack") ? FLIP_PACK : !strcmp(nm, "ragt") ? FLIP_RAGT : !strcmp(nm, "pickhyst") ? FLIP_PICKHYST : !strcmp(nm, "resume") ? FLIP_RESUME : !strcmp(nm, "span") ? FLIP_SPAN : !strcmp(nm, "hoease") ? FLIP_HOEASE : !strcmp(nm, "poseall") ? FLIP_POSEALL : !strcmp(nm, "budget") ? FLIP_BUDGET : !strcmp(nm, "hold") ? FLIP_HOLD : !strcmp(nm, "state") ? FLIP_STPACK : !strcmp(nm, "arms") ? FLIP_ARMS : !strcmp(nm, "range") ? FLIP_RANGE : !strcmp(nm, "keyack") ? FLIP_KEYACK : !strcmp(nm, "place") ? FLIP_PLACE : !strcmp(nm, "takestate") ? FLIP_TAKESTATE : !strcmp(nm, "ridepose") ? FLIP_RIDEPOSE : FLIP_NONE;
            per = p;
        }
        if (e) rt_log("coop: test: flip: TOTK_COOP_EN_TEST_FLIP=%s: %s", e, which == FLIP_NONE ? "not <prepush|scale|modelroot|pickplace|ease|pack|ragt|pickhyst|resume|span|hoease|poseall|budget|hold|state|arms|range|keyack|place|takestate|ridepose>,<seconds>: off" : "on");
    }
    if (period) *period = per;
    return which;
}
// (the stream's own work, thread time summed over the threads that do it, for the frame-time question: the Bokoblin camp
// at 51.9 and 52.9 fps with the stream's settings, 2026-11-22. Read with each flip window and in the 5 s pose line)
enum { TM_PICK, TM_PACK, TM_SEND, TM_RECV, TM_PUT, TM_PROBE, TM_N };
static _Atomic uint64_t tm_ns[TM_N];
static const char *const tm_name[TM_N] = {"pick", "pack and encode", "send", "receive and decode", "put", "probe (test)"};
// (the owner's LOD hold for another player's view, flipped: coop_enemy_copy.c en_copy_precalc; -1 not this flip, else
// whether the hold is on now)
int coop_enemy_flip_state(void);
int coop_enemy_flip_hold(void) { return flip_which(NULL) == FLIP_HOLD ? coop_enemy_flip_state() : -1; }
int coop_enemy_flip_stpack(void) { return flip_which(NULL) == FLIP_STPACK ? coop_enemy_flip_state() : -1; }
// (the node arms' stream, TOTK_COOP_EN_TEST_FLIP=arms,<s>: -1 not this flip, else whether it is on now; coop_enemy_arm.c
// arms_stream_on)
int en_flip_arms(void) { return flip_which(NULL) == FLIP_ARMS ? coop_enemy_flip_state() : -1; }
// (a ridden mount's pose stream, TOTK_COOP_EN_TEST_FLIP=ridepose,<s>: -1 not this flip, else whether it is on now;
// coop_mount.c coop_mount_player_ridden)
int coop_enemy_flip_ridepose(void) { return flip_which(NULL) == FLIP_RIDEPOSE ? coop_enemy_flip_state() : -1; }   // (the enemy state's wire: coop_enemy_copy.c st_pack_on)
// (-1: no flip test; else whether its option is on now)
int coop_enemy_flip_state(void) {
    double per;
    if (flip_which(&per) == FLIP_NONE) return -1;
    return (int)((uint64_t)(coop_sess_frame_pc_ns() / 1e9 / per) & 1);   // (the PC's counter: both games turn together under TOTK_COOP_TEST_CLOCK)
}
// (the take-over's resume, TOTK_COOP_EN_TAKE_RESUME=1, or by the flip test's turns with TOTK_COOP_EN_TEST_FLIP=resume:
// coop_enemy_copy.c, "The take-over resumes the owner's step")
int coop_enemy_resume_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_TAKE_RESUME"); on = e && *e == '1'; }
    return flip_which(NULL) == FLIP_RESUME ? coop_enemy_flip_state() : on;
}
// (the old owner's ease, on by default since 2026-11-26 (TOTK_COOP_EN_HO_EASE=0: off), or by the flip test's turns with
// TOTK_COOP_EN_TEST_FLIP=hoease: coop_enemy_copy.c, "The old owner's ease". The lead's decision after night-moves' Lynel
// and Sandworm: the old owner's view stepped back 1.30 and 1.48 m onto its new owner's start, the ease off)
// (the new owner's controller given the place it is drawn at before its first calc, TOTK_COOP_EN_TAKE_PLACE=1, or by the
// flip test's turns with TOTK_COOP_EN_TEST_FLIP=place: coop_enemy_copy.c, "The controller's place at a take-over")
int coop_enemy_place_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_TAKE_PLACE"); on = e && *e == '1'; }
    return flip_which(NULL) == FLIP_PLACE ? coop_enemy_flip_state() : on;
}
// (the new owner's controller given its owner's move state and velocity before its place, TOTK_COOP_EN_TAKE_STATE, on
// by default, or by the flip test's turns with TOTK_COOP_EN_TEST_FLIP=takestate: coop_enemy_copy.c, "The controller's
// place at a take-over")
int coop_enemy_takestate_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_TAKE_STATE"); on = !(e && *e == '0'); }
    return flip_which(NULL) == FLIP_TAKESTATE ? coop_enemy_flip_state() : on;
}
int coop_enemy_hoease_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_HO_EASE"); on = !(e && *e == '0'); }
    return flip_which(NULL) == FLIP_HOEASE ? coop_enemy_flip_state() : on;
}
// TOTK_COOP_EN_POSE_MODELROOT=1: a streamed copy's model matrix is its own actor's times its owner's model against its
// owner's actor, instead of its own actor's alone. In the owner's game the model phase sets model+0x1f8 from the main
// body (main+0x257310 at 0x245654, R69 3), and finals built from the stream's records on the actor's matrix missed the
// owner's drawn ones from bone 0 on, 0.1 to 0.18 m there and up to 0.6 m down the chain, while built on the owner's
// own matrix they matched to 0.000 m (the rebuild test, build/survey-rebuild2, 2026-11-21): a Lynel's body turns off
// its actor's turn, which the copy drew as its actor's.
static int modelroot_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_MODELROOT"); on = e && *e == '1'; }
    return flip_which(NULL) == FLIP_MODELROOT ? coop_enemy_flip_state() : on;
}
// TOTK_COOP_EN_POSE_EASE=1: a streamed copy whose pose goes stale (its T over 33 ms past the newest it holds, or none
// taken in 0.3 s) eases from the stream's pose to its own clips' over 8 frames, and back over 8 when poses come again,
// instead of drawing the newest pose however old it is and then its own all at once (PLAN.md, "the stale pose eased";
// build/survey-flip-mroot2's copy in B drew a pose 151 ms to 1.9 s old by its T). The weight starts at 0, so a stream
// starting eases in too. en_pose_phase steps it, coop_enemy_bones_put blends by it.
static int ease_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_EASE"); on = e && *e == '1'; }
    return flip_which(NULL) == FLIP_EASE ? coop_enemy_flip_state() : on;
}
static __thread float put_w = 1;   // (the stream's share in the put now: 1 its pose alone, 0 the copy's own)
// TOTK_COOP_EN_POSE_RAGT (on by default; 0 off): a streamed copy (pose_stream_in) shows the two poses around its T while its
// owner states a ragdoll too, as it does at any other time. The ragdoll's branch shows its two newest poses by arrival,
// one interval late, while the copy's root stands at its T, 70 to 80 ms behind: in the tester's Lynel play
// (build/sessions/20261122-083744) the copy in A's streamed frames over 0.15 m were 41.6 % of the 413 put by that branch,
// in the Lynel's flinches (a partial ragdoll, state 2), against 2.0 % of its 1,972 blended at T. A copy not streamed
// keeps the ragdoll's branch.
static int ragt_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_RAGT"); on = !(e && *e == '0'); }
    return flip_which(NULL) == FLIP_RAGT ? coop_enemy_flip_state() : on;
}
// (while easing, the copy's own side of the blend for the bones its owner's looks turn: the looks' rotations, as the
// branch without the stream puts them over its own clip (look_put), not its clip's alone; a Lynel's first eased frame
// after its own clips stepped 0.7 to 1.0 m, the looks dropped at once [inference: PLAN.md, the ease's exit])
static __thread uint8_t ease_lk_on[PUP_BONES];
static __thread float ease_lk_q[PUP_BONES][4];
static float ease_w[4096];         // (per cell, the stream's share; stepped by 1/8 a frame)
static struct { uint32_t frame; float w; } ease_dbg[4096];   // (test: the last share put, for the probe)
// The bones' scale streamed too (coop_enemy_bones_pack, _put). TOTK_COOP_EN_POSE_SCALE=1 for every streamed enemy (it
// was worse in its one survey run), 0 for none; unset, for the Gloom Hands' swarm and hands alone (a hand animates its
// bones' scale up to 0.67 off 1, build/gate-a-scale; PLAN.md "The Gloom Hands" step 5 makes it their default)
static int scale_on(void) {   // (2: the Gloom's alone)
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_SCALE"); on = e && *e == '1' ? 1 : e && *e == '0' ? 0 : 2; }
    return flip_which(NULL) == FLIP_SCALE ? coop_enemy_flip_state() : on;
}
static int scale_for(uint64_t a) {
    int on = scale_on();
    if (on != 2) return on;
    // (the name's first 6 bytes alone: a read of 47 from a short name at a page's end would fail, the lead's review)
    uint64_t np = a ? coop_rd_ptr(a + COOP_ACTOR_NAME) : 0;
    char nm[6];
    return np && coop_rd(np, nm, sizeof nm) && !memcmp(nm, "Miasma", 6);
}
// (a pose's scaled bones, read: each bone's scale, 1 where it is not listed; 0 when the list does not fit the pose)
static int scale_read(const uint8_t *p, int n, float (*sc)[3]) {
    for (int b = 0; b < n; b++) sc[b][0] = sc[b][1] = sc[b][2] = 1;
    int at = POSE_ROOT + n * POSE_BONE;
    uint16_t cnt = 0;
    if (at + 2 > POSE_MAX) return 0;
    memcpy(&cnt, p + at, 2);
    if (at + 2 + cnt * POSE_SCALE_E > POSE_MAX) return 0;
    for (int k = 0; k < cnt; k++) {
        uint16_t bi;
        int16_t v[3];
        memcpy(&bi, p + at + 2 + k * POSE_SCALE_E, 2), memcpy(v, p + at + 2 + k * POSE_SCALE_E + 2, 6);
        if (bi < n) for (int j = 0; j < 3; j++) sc[bi][j] = v[j] / 4096.0f;
    }
    return 1;
}
static int coop_enemy_bones_pack(uint64_t a, uint8_t *out, int max) {
    uint64_t sk = enemy_skeleton(a), recs = sk ? coop_rd_ptr(sk + 0x18) : 0;
    uint16_t n = 0;
    static __thread float rec[PUP_BONES][24];
    // (the records themselves: a ragdoll's bodies are read back into the pose in the actor's model phase, main+0x2752c8
    // inside main+0x245030, and main+0x289620 turns the pose into these records; research R12b. Read after that phase.)
    if (!recs || !coop_rd(sk + 0x48, &n, 2) || n == 0 || n > PUP_BONES || POSE_ROOT + n * POSE_BONE > max || !coop_rd(recs, rec, (size_t)n * 0x60)) return 0;
    memcpy(out, &n, 2);
    {   // (bone 0's record is from the actor's matrix: the pose is whole only with the actor's place and turn of the instant)
        float rp[3] = {0}, rr[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, rq[4];
        coop_rd(a + COOP_ACTOR_POS, rp, 12), coop_rd(a + COOP_ACTOR_ROT, rr, 36);
        mat_quat(rr, rq);
        memcpy(out + 2, rp, 12), memcpy(out + 14, rq, 16);
        float mm[12], rel[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, rt[3] = {0, 0, 0}, rlq[4];
        uint64_t model = enemy_model(a);
        if (model && coop_rd(model + 0x1f8, mm, sizeof mm)) {   // (rel = RA^T RM; rt = RA^T (tM - tA); the rows of model+0x1f8 hold the place in their fourth column)
            for (int i = 0; i < 3; i++) {
                for (int j = 0; j < 3; j++) rel[i * 3 + j] = rr[0 * 3 + i] * mm[0 * 4 + j] + rr[1 * 3 + i] * mm[1 * 4 + j] + rr[2 * 3 + i] * mm[2 * 4 + j];
                rt[i] = rr[0 * 3 + i] * (mm[3] - rp[0]) + rr[1 * 3 + i] * (mm[7] - rp[1]) + rr[2 * 3 + i] * (mm[11] - rp[2]);
            }
        }
        mat_quat(rel, rlq);
        memcpy(out + 30, rt, 12), memcpy(out + 42, rlq, 16);   // (bytes 30..41 and 42..57: POSE_ROOT 58)
        static _Atomic int said;   // (test: the model's matrix against the actor's, as the owner packs them; TOTK_COOP_EN_POSE_MODELROOT's first runs)
        if (modelroot_on() && atomic_fetch_add(&said, 1) < 8)
            rt_log("coop: en: pose: model root (owner) %llx: actor at %.2f %.2f %.2f rows %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f; model at %.2f %.2f %.2f rows %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f; sent place %.2f %.2f %.2f",
                   (unsigned long long)a, rp[0], rp[1], rp[2], rr[0], rr[1], rr[2], rr[3], rr[4], rr[5], rr[6], rr[7], rr[8], mm[3], mm[7], mm[11], mm[0], mm[1], mm[2], mm[4], mm[5], mm[6], mm[8], mm[9], mm[10], rt[0], rt[1], rt[2]);
    }
    for (int b = 0; b < n; b++) {
        const float *f = rec[b];
        float R[9] = {f[8], f[12], f[16], f[9], f[13], f[17], f[10], f[14], f[18]}, q[4];
        mat_quat(R, q);
        float len = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        int big = 0;
        for (int k = 0; k < 4; k++) { q[k] = len > 0 ? q[k] / len : (k == 3); if (fabsf(q[k]) > fabsf(q[big])) big = k; }
        float sign = q[big] < 0 ? -1.0f : 1.0f;
        int16_t v[6];
        for (int k = 0, j = 0; k < 4; k++) if (k != big) v[j++] = q16(q[k] * sign, 32767.0f);
        v[0] = (int16_t)((v[0] & ~3) | big);
        v[3] = q16(f[20], POSE_TSCALE), v[4] = q16(f[21], POSE_TSCALE), v[5] = q16(f[22], POSE_TSCALE);
        memcpy(out + POSE_ROOT + b * POSE_BONE, v, POSE_BONE);
    }
    // (then the bones whose scale is not 1, TOTK_COOP_EN_POSE_SCALE=1: u16 count, then u16 bone and the three scale floats
    // 4..6 of its record at 1/4096 in int16; a count of 0 with it off. The Bokoblin and Moblin skeletons animate scale up
    // to 0.30 off 1 in both games' records, which the copy's own clips gave it [seen: the skeleton lines,
    // build/survey-prepush, 2026-11-21]; most bones stay at 1, so only those are sent)
    int at = POSE_ROOT + n * POSE_BONE, cnt = 0, cap = (max - at - 2) / POSE_SCALE_E;
    if (at + 2 > max) return 0;   // (no room for the count: integer division would not show it)
    int scl = scale_for(a);   // (once a pose: its name read, not once a bone)
    for (int b = 0; b < n && scl && cnt < cap; b++) {
        const float *f = rec[b];
        if (fabsf(f[4] - 1) <= 0.002f && fabsf(f[5] - 1) <= 0.002f && fabsf(f[6] - 1) <= 0.002f) continue;
        uint16_t bi = (uint16_t)b;
        int16_t v[3] = {q16(f[4], 4096.0f), q16(f[5], 4096.0f), q16(f[6], 4096.0f)};
        memcpy(out + at + 2 + cnt * POSE_SCALE_E, &bi, 2), memcpy(out + at + 2 + cnt * POSE_SCALE_E + 2, v, 6);
        cnt++;
    }
    uint16_t c16 = (uint16_t)cnt;
    memcpy(out + at, &c16, 2);
    return at + 2 + cnt * POSE_SCALE_E;
}
static void bone_unpack(const uint8_t *in, float q[4], float t[3]) {
    int16_t v[6];
    memcpy(v, in, POSE_BONE);
    int big = v[0] & 3;
    float s = 0;
    for (int k = 0, j = 0; k < 4; k++)
        if (k != big) {
            q[k] = (float)(j ? v[j] : (int16_t)(v[0] & ~3)) / 32767.0f;
            s += q[k] * q[k], j++;
        }
    q[big] = s < 1 ? sqrtf(1 - s) : 0;
    for (int k = 0; k < 3; k++) t[k] = (float)v[3 + k] / POSE_TSCALE;
}
// Two packed poses blended (f from the first to the second) and written over the actor's skeleton, then, with push, the
// model's push (main+0x24cc30), as the stand-ins' poses are put; without it the records are left for the push the model
// phase is about to make (en_pose_push). 0: the skeleton here has another number of bones.
static int bones_put_impl(Cpu *c, uint64_t a, const uint8_t *pa, const uint8_t *pb, float f, int push);
static int coop_enemy_bones_put(Cpu *c, uint64_t a, const uint8_t *pa, const uint8_t *pb, float f, int push) {   // (timed: TM_PUT, the push's own work included when push)
    uint64_t t0 = plat_now_ns();
    int r = bones_put_impl(c, a, pa, pb, f, push);
    atomic_fetch_add(&tm_ns[TM_PUT], plat_now_ns() - t0);
    return r;
}
// A mount a player rides is put on its owner's model matrix against its actor, as TOTK_COOP_EN_POSE_MODELROOT puts every
// streamed copy: a horse's body leaves its actor in a jump, so its streamed bones drawn on the copy's actor stood off it,
// and the rider's stand-in on its seat bone 2.5 m up in its mount's root frame where its owner's Link was 1.0 m
// (build/survey-horse-mount3, 66579.8). coop_mount.c coop_mount_player_ridden.
static int mroot_for(uint64_t a) {
    if (modelroot_on()) return 1;
    int coop_mount_player_ridden(int i);
    EnCell *m = a > 0x10000 ? en_cell_of(a) : NULL;
    int16_t ei = m ? atomic_load_explicit(&m->en, memory_order_relaxed) : (int16_t)-1;
    return ei >= 0 && coop_mount_player_ridden(ei);
}
static int bones_put_impl(Cpu *c, uint64_t a, const uint8_t *pa, const uint8_t *pb, float f, int push) {
    uint64_t sk = enemy_skeleton(a), recs = sk ? coop_rd_ptr(sk + 0x18) : 0, model = enemy_model(a);
    uint16_t have = 0, na = 0, nb = 0;
    memcpy(&na, pa, 2), memcpy(&nb, pb, 2);
    // (a pose holds at most (POSE_MAX - 30) / 12 bones: a count above it, from another game, read past the buffers)
    if (!recs || !coop_rd(sk + 0x48, &have, 2) || have != na || na != nb || na > (POSE_MAX - POSE_ROOT) / POSE_BONE) return 0;
    static __thread float sca[PUP_BONES][3], scb[PUP_BONES][3];
    int scl = scale_for(a) && na <= PUP_BONES && scale_read(pa, na, sca) && scale_read(pb, na, scb);
    for (int b = 0; b < na; b++) {
        float qa[4], qb[4], q[4], ta[3], tb[3], R[9];
        bone_unpack(pa + POSE_ROOT + b * POSE_BONE, qa, ta), bone_unpack(pb + POSE_ROOT + b * POSE_BONE, qb, tb);
        qblend(qa, qb, f, q);
        float *rec = (float *)(uintptr_t)(recs + (uint64_t)b * 0x60);
        float tt[3];
        for (int k = 0; k < 3; k++) tt[k] = ta[k] + (tb[k] - ta[k]) * f;
        if (put_w < 1) {   // (eased: the copy's own record, as its clips sampled it, weighted by 1 - put_w)
            float Ro[9], qo[4], qm[4];
            for (int cl = 0; cl < 3; cl++) for (int k = 0; k < 3; k++) Ro[k * 3 + cl] = rec[8 + cl * 4 + k];
            mat_quat(Ro, qo);
            if (b < PUP_BONES && ease_lk_on[b]) memcpy(qo, ease_lk_q[b], sizeof qo);   // (its owner's look there, as drawn without the stream)
            qblend(qo, q, put_w, qm), memcpy(q, qm, sizeof q);
            for (int k = 0; k < 3; k++) tt[k] = rec[20 + k] + (tt[k] - rec[20 + k]) * put_w;
        }
        quat_mat(q, R);
        for (int k = 0; k < 3; k++) rec[20 + k] = tt[k];
        for (int cl = 0; cl < 3; cl++) for (int k = 0; k < 3; k++) rec[8 + cl * 4 + k] = R[k * 3 + cl];
        if (scl) for (int k = 0; k < 3; k++) rec[4 + k] = sca[b][k] + (scb[b][k] - sca[b][k]) * f;   // (the owner's scale; 1 where it sent none)
    }
    {   // the actor and its model stand where the owner's stood at the pose's instant
        float pA[3], pB[3], qA[4], qB[4], pos[3], q[4], rot[9];
        _Alignas(16) float m[12];
        memcpy(pA, pa + 2, 12), memcpy(qA, pa + 14, 16), memcpy(pB, pb + 2, 12), memcpy(qB, pb + 14, 16);
        for (int k = 0; k < 3; k++) pos[k] = pA[k] + (pB[k] - pA[k]) * f;
        qblend(qA, qB, f, q), quat_mat(q, rot);
        for (int r = 0; r < 3; r++) {
            for (int k = 0; k < 3; k++) m[r * 4 + k] = rot[r * 3 + k];
            m[r * 4 + 3] = pos[r];
        }
        // NOT written (TOTK_COOP_EN_TEST_POSEROOT=1 writes them): with the actor and the model's matrix written from
        // the packet, the other player saw a ragdolled copy soar into the sky (a play test, 2026-11-16), while the
        // bones from bone 0 agreed to 0.2 cm: the model's matrix is not simply the actor's place and turn here. The
        // copy's root stays the stated one; what the model's matrix holds against the packet is logged.
        static int root = -1;
        if (root < 0) root = cfg_get("TOTK_COOP_EN_TEST_POSEROOT") != NULL;
        if (!root && model) {   // the model's matrix is this copy's own actor's, as it stands now (it was found stale: 5.5 m from the actor)
            float ap[3] = {0}, ar[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            _Alignas(16) float am[12];
            coop_rd(a + COOP_ACTOR_POS, ap, 12), coop_rd(a + COOP_ACTOR_ROT, ar, 36);
            float R2[9], t2[3];
            memcpy(R2, ar, sizeof R2), memcpy(t2, ap, sizeof t2);
            if (mroot_for(a)) {   // (times the owner's model against its actor, blended: TOTK_COOP_EN_POSE_MODELROOT, or a ridden mount)
                float tA[3], tB[3], qa2[4], qb2[4], qr[4], Rr[9], tr[3];
                memcpy(tA, pa + 30, 12), memcpy(qa2, pa + 42, 16), memcpy(tB, pb + 30, 12), memcpy(qb2, pb + 42, 16);
                for (int k = 0; k < 3; k++) tr[k] = tA[k] + (tB[k] - tA[k]) * f;
                qblend(qa2, qb2, f, qr), quat_mat(qr, Rr);
                for (int i = 0; i < 3; i++) {
                    for (int j = 0; j < 3; j++) R2[i * 3 + j] = ar[i * 3 + 0] * Rr[0 * 3 + j] + ar[i * 3 + 1] * Rr[1 * 3 + j] + ar[i * 3 + 2] * Rr[2 * 3 + j];
                    t2[i] = ap[i] + ar[i * 3 + 0] * tr[0] + ar[i * 3 + 1] * tr[1] + ar[i * 3 + 2] * tr[2];
                }
            }
            if (put_w < 1) {   // (eased: toward the model matrix its own phase set from its body this frame, which its own
                // clips draw on; eased from its actor's matrix instead, the first eased frame after its own clips stepped
                // a median 0.7 to 1.0 m in the probe's frame, against 0.12 m at the ease's other turns: build/flip-ease)
                float cur[12], Ro[9], to[3], qo[4], qs[4], qm[4];
                memcpy(Ro, ar, sizeof Ro), memcpy(to, ap, sizeof to);
                if (coop_rd(model + 0x1f8, cur, sizeof cur))
                    for (int r = 0; r < 3; r++) { for (int k = 0; k < 3; k++) Ro[r * 3 + k] = cur[r * 4 + k]; to[r] = cur[r * 4 + 3]; }
                mat_quat(Ro, qo), mat_quat(R2, qs), qblend(qo, qs, put_w, qm), quat_mat(qm, R2);
                for (int k = 0; k < 3; k++) t2[k] = to[k] + (t2[k] - to[k]) * put_w;
            }
            for (int r = 0; r < 3; r++) {
                for (int k = 0; k < 3; k++) am[r * 4 + k] = R2[r * 3 + k];
                am[r * 4 + 3] = t2[r];
            }
            {
                static _Atomic int said2;   // (test: what the copy's model matrix was before and is made)
                float was[12];
                if (modelroot_on() && coop_rd(model + 0x1f8, was, sizeof was) && atomic_fetch_add(&said2, 1) < 8)
                    rt_log("coop: en: pose: model root (copy) %llx: actor at %.2f %.2f %.2f; the model was at %.2f %.2f %.2f rows %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f, now at %.2f %.2f %.2f rows %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f",
                           (unsigned long long)a, ap[0], ap[1], ap[2], was[3], was[7], was[11], was[0], was[1], was[2], was[4], was[5], was[6], was[8], was[9], was[10],
                           am[3], am[7], am[11], am[0], am[1], am[2], am[4], am[5], am[6], am[8], am[9], am[10]);
            }
            memcpy((void *)(uintptr_t)(model + 0x1f8), am, sizeof am);
        }
        float own[12] = {0};
        if (model) coop_rd(model + 0x1f8, own, sizeof own);
        static _Atomic int said;
        if (model && atomic_fetch_add(&said, 1) % 30 == 0 && atomic_load(&said) < 1200)
            rt_log("coop: en: pose: root: the copy's model matrix holds %.2f %.2f %.2f (rows %.2f %.2f %.2f | %.2f %.2f %.2f), its owner's actor was at %.2f %.2f %.2f (rows %.2f %.2f %.2f | %.2f %.2f %.2f)",
                   own[3], own[7], own[11], own[0], own[1], own[2], own[4], own[5], own[6], pos[0], pos[1], pos[2], m[0], m[1], m[2], m[4], m[5], m[6]);
        if (root) {
            memcpy((void *)(uintptr_t)(a + COOP_ACTOR_POS), pos, 12), memcpy((void *)(uintptr_t)(a + COOP_ACTOR_ROT), rot, 36);
            if (model) memcpy((void *)(uintptr_t)(model + 0x1f8), m, sizeof m);
        }
    }
    // (the push builds the final matrices only for a model marked changed: bit 0 of model+0x240, which the actor's own
    // phase has just cleared; without it the copy kept its own animation's finals. Research R12b 3.A.)
    if (!push) {
        if (model) ST8(model + 0x240, LD8(model + 0x240) | 1);
        return 1;
    }
    float f0[16] = {0}, f1[16] = {0};   // (bone 0's final matrix before and after: how far the put moved the whole model)
    uint64_t wmx = coop_rd_ptr(sk + 0x20);
    if (wmx) coop_rd(wmx, f0, sizeof f0);
    if (model) ST8(model + 0x240, LD8(model + 0x240) | 1), coop_guest_call(c, MOD_MAIN_BASE + 0x24cc30, model, 0, 0, 0);
    if (wmx) coop_rd(wmx, f1, sizeof f1);
    {
        static _Atomic int said;
        float d = sqrtf((f1[12] - f0[12]) * (f1[12] - f0[12]) + (f1[13] - f0[13]) * (f1[13] - f0[13]) + (f1[14] - f0[14]) * (f1[14] - f0[14]));
        if ((d > 2.0f || atomic_load(&said) % 20 == 0) && atomic_fetch_add(&said, 1) < 400) rt_log("coop: en: pose: put: bone 0 moved %.2f m by the put (from %.2f %.2f %.2f to %.2f %.2f %.2f)", d, f0[12], f0[13], f0[14], f1[12], f1[13], f1[14]);
        else atomic_fetch_add(&said, 0);
    }
    return 1;
}
// The drawn pose, for the mismatch checker (the hand play's cause E: the reports compared what is sent, not what is
// drawn; PLAN.md "The hand play's shared causes"): with TOTK_COOP_EN_TEST_POSE=1, three bones of every enemy near a
// Link each frame, in both games: bones n/4, n/2 and 3n/4 of its skeleton (the same skeleton in both games), each from
// bone 0 by the skeleton's world matrices (their origin is each game's own: only differences compare), turned into the
// actor's root frame (so the root's own turn is left to the root's checks), and its view class in this game (the LOD
// component's +0xad, the best over this game's cameras: 3 visible, 2 occluded, 1 outside; research enemy/gaps/R51): a
// skeleton this game does not draw is not posed, its bones stand (the first repro's copy, asleep, 11 m off its owner's
// at one clock), so check.py compares only frames drawn in both games. coop_check.c writes them into the frame line;
// check.py compares owner and copy at the copy's lag. 0: none (no skeleton, or the setting off).
// (test) per cell, a streamed pose's last put: its frame, T against the two poses' stamps (ms) and the blend
// (T_ns: the owner's moment the copy's root shows, pose_T; D_ns: the moment of the pose it drew, its two stamps blended
// by the put's share; both on the session clock, for the probe's 21st and 22nd values. t_ns: coop_enemy_pose_shown_at's)
static struct { uint32_t frame; float ta_ms, span_ms, f; int64_t t_ns, T_ns, D_ns; } put_dbg[4096];
// (test) the owner's instant a streamed copy's last put shows, by the session clock its frame lines are stamped on,
// in seconds; -1 none in the last 2 frames or not a blend of two stamped poses. For a check of the drawn pose against
// its owner's own frames at that instant, apart from which frames the two games happen to share
double coop_enemy_pose_shown_at(uint64_t a) {
    EnCell *m = pose_test() ? en_cell_of(a) : NULL;
    const typeof(put_dbg[0]) *d = m ? &put_dbg[(m - en_map) & 4095] : NULL;
    return d && d->frame && d->t_ns > 0 && coop_sess_frame_no() - d->frame <= 2 ? (double)d->t_ns / 1e9 : -1;
}
static struct { uint32_t frame; uint16_t n; float gap; } trk_diag[4096];   // (set by trk_judge, below)
// The probe's three bones (n/4, n/2, 3n/4 of the skeleton, each from bone 0 by its finals, turned into the actor's root
// frame), and bone 0's final and the actor's rows for the probe's other values. 0: none read.
static int probe3_of(uint64_t a, uint64_t sk, float out[9], float m0[16], float r[9]);
static int probe3(uint64_t a, float out[9], float m0[16], float r[9]) { return probe3_of(a, enemy_skeleton(a), out, m0, r); }
static int probe3_of(uint64_t a, uint64_t sk, float out[9], float m0[16], float r[9]) {   // (sk: a's skeleton, enemy_skeleton)
    uint64_t wmx = sk ? coop_rd_ptr(sk + 0x20) : 0;
    uint16_t n = 0;
    float m[16];
    if (!wmx || !coop_rd(sk + 0x48, &n, 2) || n < 4 || n > 1024 || !coop_rd(wmx, m0, 64) || !coop_rd(a + COOP_ACTOR_ROT, r, 36)) return 0;
    const int bones[3] = {n / 4, n / 2, 3 * n / 4};
    for (int k = 0; k < 3; k++) {
        if (!coop_rd(wmx + (uint64_t)bones[k] * 0x40, m, sizeof m)) return 0;
        float d[3] = {m[12] - m0[12], m[13] - m0[13], m[14] - m0[14]};
        for (int j = 0; j < 3; j++) {
            out[k * 3 + j] = r[0 * 3 + j] * d[0] + r[1 * 3 + j] * d[1] + r[2 * 3 + j] * d[2];
            if (!isfinite(out[k * 3 + j])) return 0;
        }
    }
    return 1;
}
// Any actor's probe bones, as probe3 reads them, without the pose test's gate, and its skeleton's bone count in *nb:
// the mismatch checker's Link rows (coop_check.c links_line), this game's Link and each stand-in. The model is found by
// the path coop_standin_anim.c anim_player_of takes for both: the players' census reads this game's Link's animation
// slots through it ([[[Link+0x228]+8]+0x28]+0x40), and every kept record carries the Link's own clips. The steps from the
// model to its skeleton (enemy_skeleton) are the model's own, read on enemies only; is_skeleton refuses a wrong one, and
// the count it read for each is logged once (coop_check.c links_line). 0: none read.
int coop_actor_bones3(uint64_t a, float out[9], int *nb) {
    float m0[16], r[9];
    uint64_t sk = enemy_skeleton(a);
    uint16_t n = 0;
    *nb = 0;
    if (!sk || !coop_rd(sk + 0x48, &n, 2) || !probe3_of(a, sk, out, m0, r)) return 0;
    *nb = n;
    return 1;
}
// (test) per cell, an owned enemy's probe bones as they stood right after its own model phase, where the stream samples
// its pose (en_pose_phase): the probe sets them beside the bones it reads at the frame line, so a stage that writes the
// owner's bones after the sample shows as a gap. The constructs' deaths: their copies drew a fall of their own while put
// on every frame (PLAN.md "The tester's construct deaths", the measure's b)
static struct { uint32_t frame; float b[9]; } own_smp[4096];
static void own_sample(uint64_t a, EnCell *m) {
    float b[9], m0[16], r[9];
    if (!pose_test() || !probe3(a, b, m0, r)) return;
    own_smp[(m - en_map) & 4095].frame = coop_sess_frame_no();
    memcpy(own_smp[(m - en_map) & 4095].b, b, sizeof b);
}
static int pose_probe_impl(uint64_t a, float out[24]);
int coop_enemy_pose_probe(uint64_t a, float out[24]) {   // (timed: TM_PROBE)
    if (!pose_test()) return 0;
    uint64_t t0 = plat_now_ns();
    int r = pose_probe_impl(a, out);
    atomic_fetch_add(&tm_ns[TM_PROBE], plat_now_ns() - t0);
    return r;
}
static int pose_probe_impl(uint64_t a, float out[24]) {
    float m0[16], r[9];
    if (!probe3(a, out, m0, r)) return 0;
    out[22] = out[23] = -1;
    {   // (an owned enemy: the largest of the three bones' gaps between its sample after its model phase and now, and the
        // frames since that sample; -1 none within 2 frames or not this game's own)
        EnCell *mc = en_cell_of(a);
        const typeof(own_smp[0]) *o = mc ? &own_smp[(mc - en_map) & 4095] : NULL;
        uint32_t fr = coop_sess_frame_no();
        if (o && atomic_load_explicit(&mc->state, memory_order_relaxed) == EM_OWNED && o->frame && fr - o->frame <= 2) {
            float g = 0;
            for (int k = 0; k < 3; k++) {
                float dx = out[k * 3] - o->b[k * 3], dy = out[k * 3 + 1] - o->b[k * 3 + 1], dz = out[k * 3 + 2] - o->b[k * 3 + 2], d = sqrtf(dx * dx + dy * dy + dz * dz);
                if (d > g) g = d;
            }
            out[22] = g, out[23] = (float)(fr - o->frame);
        }
    }
    uint64_t lod = coop_rd_ptr(en_comps(a) + 0xb0);
    uint8_t view = 0;
    if (lod) coop_rd(lod + 0xad, &view, 1);
    out[9] = view;
    {   // (a streamed pose: T from the older pose's stamp, the two stamps' span, the blend, frames since the put; -1 none)
        EnCell *m = en_cell_of(a);
        const typeof(put_dbg[0]) *d = m ? &put_dbg[(m - en_map) & 4095] : NULL;
        int ok = d && d->frame && coop_sess_frame_no() - d->frame < 600;
        out[10] = ok ? d->ta_ms : -1, out[11] = ok ? d->span_ms : -1, out[12] = ok ? d->f : -1, out[13] = ok ? (float)(coop_sess_frame_no() - d->frame) : -1;
        // (the root's moment and the drawn pose's, in ms before this frame line's time, coop_sess_frame_ns, which is this
        // game's stamp while the moments are its owner's: on one PC one counter, under TOTK_COOP_TEST_CLOCK apart by the
        // two games' skews, which check.py takes out (clock_skews). check.py
        // pairs a streamed frame with its owner's pose at the root's moment; -1 none. A Moblin's bones move 160 mm a
        // frame, and the checker's whole-frame pairing at a fitted lag read 0.311 m where the pose blended at that
        // moment read 0.158 m: PLAN.md, the Moblin's FAIL)
        int64_t now = (int64_t)coop_sess_frame_ns();
        out[20] = ok && d->T_ns ? (float)((double)(now - d->T_ns) / 1e6) : -1, out[21] = ok && d->D_ns ? (float)((double)(now - d->D_ns) / 1e6) : -1;
        // (the shapes' bone targets in its last phase with the stream put before its push: how many were read, and the
        // largest gap between a target's bone at the read and as drawn; -1 none in the last 2 frames)
        const typeof(trk_diag[0]) *t = m ? &trk_diag[(m - en_map) & 4095] : NULL;
        int tk = t && t->frame && coop_sess_frame_no() - t->frame <= 2;
        out[14] = tk ? t->n : -1, out[15] = tk ? t->gap : -1;
        // (the ease's share of the stream in its last put, TOTK_COOP_EN_POSE_EASE; -1 none in the last 2 frames)
        const typeof(ease_dbg[0]) *ed = m ? &ease_dbg[(m - en_map) & 4095] : NULL;
        out[19] = ed && ed->frame && coop_sess_frame_no() - ed->frame <= 2 ? ed->w : -1;
    }
    {   // (bone 0 against its own model, in the actor's root frame: where the body stands on its model, apart from the
        // bones' shape (0..8, from bone 0) and from where the model itself is put (the root's checks). The finals are
        // from the root unit's grid origin when its +0x2fc bit 8 is set (unit+0x2e0..0x2e8), as main+0x469ba0's bone
        // getter adds back [read: R69 1]; the model's matrix (model+0x1f8, rows with the place in their fourth column)
        // is in the world.)
        uint64_t model = enemy_model(a), tab = model ? coop_rd_ptr(model + 0x28) : 0, up = tab ? coop_rd_ptr(tab) : 0, unit = up ? coop_rd_ptr(up) : 0;
        float mm[12], g[3] = {0, 0, 0}, d[3];
        uint32_t uf = 0;
        if (unit && coop_rd(unit + 0x2fc, &uf, 4) && (uf & 0x100)) coop_rd(unit + 0x2e0, g, 12);
        out[16] = out[17] = out[18] = 0;
        if (model && coop_rd(model + 0x1f8, mm, sizeof mm)) {
            d[0] = m0[12] + g[0] - mm[3], d[1] = m0[13] + g[1] - mm[7], d[2] = m0[14] + g[2] - mm[11];
            for (int j = 0; j < 3; j++) out[16 + j] = r[0 * 3 + j] * d[0] + r[1 * 3 + j] * d[1] + r[2 * 3 + j] * d[2];
            for (int j = 16; j < 19; j++) if (!isfinite(out[j])) out[j] = 0;
        }
    }
    return 3;
}
// (test: where a bone is, from the actor's place, by the skeleton's world matrices; coop_enemy_pose.c lays the two games' side by side)
static int coop_enemy_bone_world(uint64_t a, int bone, float out[3]) {
    uint64_t sk = enemy_skeleton(a), wmx = sk ? coop_rd_ptr(sk + 0x20) : 0;
    uint16_t n = 0;
    float m[16], p[3];
    if (!wmx || !coop_rd(sk + 0x48, &n, 2) || bone >= n || !coop_rd(wmx + (uint64_t)bone * 0x40, m, sizeof m) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return 0;
    (void)p;
    float m0[16];   // (from bone 0: the finals are from an origin of each game's own, so only differences compare)
    if (!coop_rd(wmx, m0, sizeof m0)) return 0;
    out[0] = m[12] - m0[12], out[1] = m[13] - m0[13], out[2] = m[14] - m0[14];
    return 1;
}

// (test, coop_enemy_act.c's eat probe) the bone of actor a whose world place is nearest p, and how near; b0w bone 0's
// world place. The finals are from the root unit's grid origin when its +0x2fc bit 8 is set (unit+0x2e0), else taken
// as world places [guess: the grid read of coop_enemy_pose_probe; bone 0 against the actor's place shows it]. -1: none.
int coop_enemy_nearest_bone(uint64_t a, const float p[3], float *dist, float b0w[3]) {
    uint64_t sk = enemy_skeleton(a), fins = sk ? coop_rd_ptr(sk + 0x20) : 0, model = enemy_model(a);
    uint64_t tab = model ? coop_rd_ptr(model + 0x28) : 0, up = tab ? coop_rd_ptr(tab) : 0, unit = up ? coop_rd_ptr(up) : 0;
    uint16_t n = 0;
    uint32_t uf = 0;
    float g[3] = {0, 0, 0}, m[16];
    if (!fins || !coop_rd(sk + 0x48, &n, 2) || n == 0 || n > 1024) return -1;
    if (unit && coop_rd(unit + 0x2fc, &uf, 4) && (uf & 0x100)) coop_rd(unit + 0x2e0, g, 12);
    int best = -1;
    float bd = 1e30f;
    for (int b = 0; b < n; b++) {
        if (!coop_rd(fins + (uint64_t)b * 0x40, m, sizeof m)) break;
        float w[3] = {m[12] + g[0], m[13] + g[1], m[14] + g[2]};
        if (b == 0) memcpy(b0w, w, 12);
        float d = sqrtf((w[0] - p[0]) * (w[0] - p[0]) + (w[1] - p[1]) * (w[1] - p[1]) + (w[2] - p[2]) * (w[2] - p[2]));
        if (d < bd) bd = d, best = b;
    }
    *dist = best >= 0 ? bd : -1;
    return best;
}
// (test, the weapon's check) a bone's final in unit unit_ix of actor a's model as three rows of four (each column of the
// final an axis, the place in the fourth), the unit's grid origin added; 0: none
static int coop_enemy_frame_of(uint64_t a, int bone, int unit_ix, float out[12]) {
    uint64_t model = enemy_model(a), tab = model ? coop_rd_ptr(model + 0x28) : 0, up = tab ? coop_rd_ptr(tab + (uint64_t)unit_ix * 8) : 0, unit = up ? coop_rd_ptr(up) : 0;
    uint64_t sk = unit ? coop_rd_ptr(unit + 0x110) : 0, fins = sk ? coop_rd_ptr(sk + 0x20) : 0;
    uint16_t n = 0;
    uint32_t uf = 0;
    float g[3] = {0, 0, 0}, m[16];
    if (!fins || !coop_rd(sk + 0x48, &n, 2) || bone < 0 || bone >= n || !coop_rd(fins + (uint64_t)bone * 0x40, m, sizeof m)) return 0;
    if (coop_rd(unit + 0x2fc, &uf, 4) && (uf & 0x100)) coop_rd(unit + 0x2e0, g, 12);
    for (int r = 0; r < 3; r++) out[r * 4 + 0] = m[0 + r], out[r * 4 + 1] = m[4 + r], out[r * 4 + 2] = m[8 + r], out[r * 4 + 3] = m[12 + r] + g[r];
    return 1;
}
// A bone's world matrix as its model draws it now (the final, with the finals' grid origin), by unit and bone index:
// the read the game's ModelBind makes of a mount's seat bone (main+0x25cf88, research animals/D-rider-attach 1.2).
// out: three rows of rotation and place. 0: none.
int coop_enemy_bone_matrix(uint64_t a, int unit_ix, int bone, float out[12]) { return coop_enemy_frame_of(a, bone, unit_ix, out); }
// (test, coop_enemy_act.c's eat probe) a bone's world place and its own x axis: the final's place, the finals' grid
// origin added as coop_enemy_nearest_bone does, and its first column (the finals hold the place in floats 12 to 14, so
// each column is an axis). 0: no such bone.
int coop_enemy_bone_frame(uint64_t a, int bone, float pos[3], float xaxis[3]) {
    uint64_t sk = enemy_skeleton(a), fins = sk ? coop_rd_ptr(sk + 0x20) : 0, model = enemy_model(a);
    uint64_t tab = model ? coop_rd_ptr(model + 0x28) : 0, up = tab ? coop_rd_ptr(tab) : 0, unit = up ? coop_rd_ptr(up) : 0;
    uint16_t n = 0;
    uint32_t uf = 0;
    float g[3] = {0, 0, 0}, m[16];
    if (!fins || !coop_rd(sk + 0x48, &n, 2) || bone < 0 || bone >= n || !coop_rd(fins + (uint64_t)bone * 0x40, m, sizeof m)) return 0;
    if (unit && coop_rd(unit + 0x2fc, &uf, 4) && (uf & 0x100)) coop_rd(unit + 0x2e0, g, 12);
    for (int k = 0; k < 3; k++) pos[k] = m[12 + k] + g[k], xaxis[k] = m[k];
    return 1;
}
// (test, coop_enemy_act.c's spawn ahead) the place of actor a's bone furthest along its facing (its local +Z, the
// rotation's column 2: for a Molduga in its rush, its head), the finals' grid origin added as coop_enemy_nearest_bone
// does. 0: no skeleton.
int coop_enemy_front_point(uint64_t a, float out[3]) {
    uint64_t sk = enemy_skeleton(a), fins = sk ? coop_rd_ptr(sk + 0x20) : 0, model = enemy_model(a);
    uint64_t tab = model ? coop_rd_ptr(model + 0x28) : 0, up = tab ? coop_rd_ptr(tab) : 0, unit = up ? coop_rd_ptr(up) : 0;
    uint16_t n = 0;
    uint32_t uf = 0;
    float g[3] = {0, 0, 0}, m[16], p[3], r[9];
    if (!fins || !coop_rd(sk + 0x48, &n, 2) || n == 0 || n > 1024 || !coop_rd(a + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_ROT, r, 36)) return 0;
    if (unit && coop_rd(unit + 0x2fc, &uf, 4) && (uf & 0x100)) coop_rd(unit + 0x2e0, g, 12);
    float best = -1e30f;
    int got = 0;
    for (int b = 0; b < n; b++) {
        if (!coop_rd(fins + (uint64_t)b * 0x40, m, sizeof m)) break;
        float w[3] = {m[12] + g[0], m[13] + g[1], m[14] + g[2]};
        float f = (w[0] - p[0]) * r[2] + (w[1] - p[1]) * r[5] + (w[2] - p[2]) * r[8];
        if (f > best) best = f, memcpy(out, w, 12), got = 1;
    }
    return got;
}
// (the mismatch checker's record, coop_check.c: what is drawn, PLAN.md "The hand play's shared causes", cause E) bones 5,
// 20 and 40 from bone 0 (as pose_say: each game's finals have an origin of its own, so only differences compare), and
// bone 0's final place, in its model's space: the body's offset from its model, which a Molduga's sand offset moves
// (research enemy/moves Molduga.md, Q1). (The survey's talus-throw run read bone 0's final less the model's matrix place
// as minus the actor's world place in both games: the finals are in the model's space.) Returns how many bones were read.
int coop_enemy_drawn(uint64_t a, float br[3][3], float b0off[3]) {
    static const int bones[3] = {5, 20, 40};
    int n = 0;
    for (int k = 0; k < 3; k++) if (coop_enemy_bone_world(a, bones[k], br[k])) n = k + 1; else break;
    uint64_t sk = enemy_skeleton(a), wmx = sk ? coop_rd_ptr(sk + 0x20) : 0;
    float m0[16];
    b0off[0] = b0off[1] = b0off[2] = 0;
    if (wmx && coop_rd(wmx, m0, sizeof m0)) b0off[0] = m0[12], b0off[1] = m0[13], b0off[2] = m0[14];
    return n;
}
_Static_assert(POSE_ROOT + PUP_BONES * POSE_BONE + 2 <= POSE_MAX, "a pose of PUP_BONES bones and its scale count fit its parts");
// ---- The pose on the wire (TOTK_COOP_EN_POSE_PACK, on by default; PLAN.md "The pose stream's packet") ------------------
// coop_enemy_bones_pack's pose, 12 bytes a bone, took 30 KB/s a Bokoblin and 45 a Lynel, 182 KB/s at the Bokoblin_Boss
// camp (build/gate-three). Only the wire changes: the owner packs each pose as before, encodes it here for the send, and
// the copy decodes what it takes back into that same pose, so the ring, the blend around T, the ragdoll's branch and
// the put read what they always read.
// - The rotation: the smallest three components at B bits each (they lie within +-1/sqrt 2) and the largest's index,
//   2 + 3B bits a bone, B from 10 to 15 by the skeleton's reach from bone 0 as the owner drew it (pose_bits: the
//   step times the reach about 2 mm, the translation's own 1/512 m step).
// - The translation, at 1/512 m as before, only for a bone whose translation is not its key pose's; most bones only
//   rotate. A rotation whose code is its key pose's is left out too.
// - A key pose carries every bone and becomes the reference: every POSE_KEY_EVERY poses, and at a new stream, a new
//   skeleton or the format turned on. It goes under its own latest-only keys (part k + POSE_KEY_PART), so the poses after
//   it cannot overwrite it before the copy reads it: the slots are polled, and a frame of the copy's over 33 ms skips a
//   pose with nothing lost. Every other pose names its key (the owner's frame number when it was made); the copy keeps
//   its two last keys and refuses a pose whose key it does not hold (counted), so a lost key costs at most the poses
//   until the next, POSE_KEY_EVERY / 30 s, and never a wrong pose.
// - The root's 56 bytes (the actor's place and turn, the model's matrix against it) and the message's stamp go as they
//   are. The first u16 carries the bone count with PK_FLAG, so either format is read by its own tag: the flip test sends
//   the old one in its off windows, and poses in flight cross its turns.
// Wire: u16 n | PK_FLAG, the root (bytes 2..57), u8 B | PK_KEY, u16 the key's id, then
//   a key pose: n codes (bit packed, padded to a byte), n translations (three int16);
//   another: the rotation mask and the translation mask (n bits each, a set bit sent), the codes sent (bit packed),
//   the translations sent;
//   then the scale list, as coop_enemy_bones_pack writes it.
#define PK_FLAG 0x8000
#define PK_KEY 0x80
#define PK_UNKEPT 0x40   // (a key pose its owner does not keep, so no delta names it: the copy takes it as a pose only)
#define POSE_UNKEPT_PART 32   // (an unkept key pose's part k goes under part key k + 32, apart from the kept ones')
#define POSE_KEY_ANSWER_NS 600000000ull   // (a new stream's poses go as keys until an answer names one, this long at most)
#define POSE_RESUME_NS 500000000ull   // (a stream the pick left this long begins anew when taken again: its copies' answers are stale)
#define PK_HDR 61
#define POSE_KEY_EVERY 6   // poses from one key to the next: 0.2 s at 30 a second
#define POSE_KEY_PART 16   // a key pose's part k goes under part key k + 16
#define KEY_HELD 4         // keys each side keeps of a stream: a delta may name a key a round trip old (en_kack_ref)
typedef struct {   // a key pose: the codes and translations the poses after it are told against
    uint16_t id, n;
    uint8_t B, used;
    int peer;   // (the copy's: the relay id of the game that sent it)
    uint64_t code[PUP_BONES];
    int16_t t[PUP_BONES][3];
} PoseKey;
static int pack_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_PACK"); on = !(e && *e == '0'); }
    return flip_which(NULL) == FLIP_PACK ? coop_enemy_flip_state() : on;
}
typedef struct { uint8_t *p; int cap, at; uint64_t acc; int nb; } BitW;
static void bw_put(BitW *w, uint64_t v, int bits) {   // (bits <= 47: with up to 7 held, 54 fit the accumulator)
    w->acc |= (v & ((1ull << bits) - 1)) << w->nb, w->nb += bits;
    for (; w->nb >= 8; w->nb -= 8, w->acc >>= 8, w->at++) if (w->at < w->cap) w->p[w->at] = (uint8_t)w->acc;
}
static void bw_flush(BitW *w) { if (w->nb) bw_put(w, 0, 8 - w->nb); }
typedef struct { const uint8_t *p; int len, at, bad; uint64_t acc; int nb; } BitR;
static uint64_t br_get(BitR *r, int bits) {
    while (r->nb < bits) {
        if (r->at < r->len) r->acc |= (uint64_t)r->p[r->at] << r->nb;
        else r->bad = 1;
        r->at++, r->nb += 8;
    }
    uint64_t v = r->acc & ((1ull << bits) - 1);
    r->acc >>= bits, r->nb -= bits;
    return v;
}
static uint64_t rot_code(const float q[4], int B) {   // the largest component's index, then the other three, B bits each
    int big = 0;
    for (int k = 1; k < 4; k++) if (fabsf(q[k]) > fabsf(q[big])) big = k;
    float sg = q[big] < 0 ? -1.0f : 1.0f, mx = (float)((1u << B) - 1);
    uint64_t code = (uint64_t)big;
    for (int k = 0; k < 4; k++) {
        if (k == big) continue;
        float u = (q[k] * sg * 1.41421356f + 1) * 0.5f * mx + 0.5f;
        code = code << B | (uint64_t)(u < 0 ? 0 : u > mx ? mx : u);
    }
    return code;
}
static void code_rot(uint64_t code, int B, float q[4]) {
    int big = (int)(code >> (3 * B)) & 3, j = 2;
    float mx = (float)((1u << B) - 1), s = 0;
    for (int k = 0; k < 4; k++) {
        if (k == big) continue;
        float c = ((float)((code >> (j-- * B)) & ((1u << B) - 1)) / mx * 2 - 1) * 0.70710678f;
        q[k] = c, s += c * c;
    }
    q[big] = s < 1 ? sqrtf(1 - s) : 0;
}
static void bone_pack12(const float qi[4], const int16_t t[3], uint8_t *out) {   // as coop_enemy_bones_pack writes a bone
    float q[4], len = sqrtf(qi[0] * qi[0] + qi[1] * qi[1] + qi[2] * qi[2] + qi[3] * qi[3]);
    int big = 0;
    for (int k = 0; k < 4; k++) { q[k] = len > 0 ? qi[k] / len : (k == 3); if (fabsf(q[k]) > fabsf(q[big])) big = k; }
    float sign = q[big] < 0 ? -1.0f : 1.0f;
    int16_t v[6];
    for (int k = 0, j = 0; k < 4; k++) if (k != big) v[j++] = q16(q[k] * sign, 32767.0f);
    v[0] = (int16_t)((v[0] & ~3) | big);
    v[3] = t[0], v[4] = t[1], v[5] = t[2];
    memcpy(out, v, POSE_BONE);
}
// (the owner, the bits for a key: the skeleton's reach from bone 0 in its drawn finals, [sk+0x20] + bone * 0x40, the
// place at floats 12..14; TOTK_COOP_EN_POSE_QBITS=<10..15> sets them, for a test)
static int pose_bits(uint64_t a) {
    static int fixed = -1;
    if (fixed < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_QBITS"); fixed = e ? atoi(e) : 0; if (fixed && (fixed < 10 || fixed > 15)) fixed = 0; }
    if (fixed) return fixed;
    static __thread float fin[PUP_BONES][16];
    uint64_t sk = enemy_skeleton(a), fins = sk ? coop_rd_ptr(sk + 0x20) : 0;
    uint16_t n = 0;
    if (!fins || !coop_rd(sk + 0x48, &n, 2) || !n || n > PUP_BONES || !coop_rd(fins, fin, (size_t)n * 0x40)) return 15;
    float reach = 0;
    for (int b = 1; b < n; b++) {
        float dx = fin[b][12] - fin[0][12], dy = fin[b][13] - fin[0][13], dz = fin[b][14] - fin[0][14], d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d > reach && d < 200) reach = d;
    }
    int B = 10;
    while (B < 15 && (float)(1u << B) < 707.1f * reach) B++;   // (1.414 / 2^B the step, times the reach, 2 mm)
    return B;
}
// (the counts of the poses sent, for the pose line (count set): keys and their bits summed; the others, their bones, and
// the rotations and translations they sent)
static _Atomic uint64_t n_pk_key, n_pk_delta, n_pk_bones, n_pk_rot, n_pk_tr, n_pk_bits;
// A pose as coop_enemy_bones_pack wrote it (in, len) to the wire: a key pose (key set: k is made from it, at B bits, with
// id) or one told against k; count: a pose sent, counted for the pose line. 0: it does not fit, or the pose is not whole.
static int pose_encode(const uint8_t *in, int len, PoseKey *k, int key, int B, uint16_t id, uint8_t *out, int max, int count) {
    uint16_t n = 0, cnt = 0;
    memcpy(&n, in, 2);
    if (!n || n > PUP_BONES || len < POSE_ROOT + n * POSE_BONE + 2) return 0;
    memcpy(&cnt, in + POSE_ROOT + n * POSE_BONE, 2);
    int sc_len = 2 + cnt * POSE_SCALE_E;
    if (POSE_ROOT + n * POSE_BONE + sc_len > len) return 0;
    if (!key && (!k->used || k->n != n)) return 0;
    static __thread uint64_t code[PUP_BONES];
    static __thread int16_t tr[PUP_BONES][3];
    if (key) k->used = 0, k->B = (uint8_t)B, k->id = id, k->n = n;   // (whole again only once it is written)
    B = k->B;
    for (int b = 0; b < n; b++) {
        float q[4], t[3];
        int16_t v[6];
        bone_unpack(in + POSE_ROOT + b * POSE_BONE, q, t);
        memcpy(v, in + POSE_ROOT + b * POSE_BONE, POSE_BONE);
        code[b] = rot_code(q, B), tr[b][0] = v[3], tr[b][1] = v[4], tr[b][2] = v[5];
    }
    uint16_t n16 = (uint16_t)(n | PK_FLAG);
    if (max < PK_HDR) return 0;
    memcpy(out, &n16, 2), memcpy(out + 2, in + 2, POSE_ROOT - 2);
    out[58] = (uint8_t)(B | (key ? PK_KEY : 0)), memcpy(out + 59, &k->id, 2);
    int at = PK_HDR, nr = 0, nt = 0, mb = (n + 7) / 8;
    if (key) {
        BitW w = {out, max, at, 0, 0};
        for (int b = 0; b < n; b++) bw_put(&w, code[b], 2 + 3 * B);
        bw_flush(&w), at = w.at;
        if (at + n * 6 > max) return 0;
        memcpy(out + at, tr, (size_t)n * 6), at += n * 6;
        memcpy(k->code, code, sizeof code[0] * n), memcpy(k->t, tr, sizeof tr[0] * n), k->used = 1;
        nr = nt = n;
    } else {
        if (at + 2 * mb > max) return 0;
        uint8_t *rm = out + at, *tm = out + at + mb;
        memset(rm, 0, (size_t)(2 * mb)), at += 2 * mb;
        BitW w = {out, max, at, 0, 0};
        for (int b = 0; b < n; b++) if (code[b] != k->code[b]) rm[b >> 3] |= (uint8_t)(1 << (b & 7)), bw_put(&w, code[b], 2 + 3 * B), nr++;
        bw_flush(&w), at = w.at;
        for (int b = 0; b < n; b++)
            if (memcmp(tr[b], k->t[b], 6)) {
                if (at + 6 > max) return 0;
                tm[b >> 3] |= (uint8_t)(1 << (b & 7)), memcpy(out + at, tr[b], 6), at += 6, nt++;
            }
    }
    if (at + sc_len > max) return 0;
    memcpy(out + at, in + POSE_ROOT + n * POSE_BONE, (size_t)sc_len), at += sc_len;
    if (count && key) atomic_fetch_add(&n_pk_key, 1), atomic_fetch_add(&n_pk_bits, B);
    if (count && !key) atomic_fetch_add(&n_pk_delta, 1), atomic_fetch_add(&n_pk_bones, n), atomic_fetch_add(&n_pk_rot, nr), atomic_fetch_add(&n_pk_tr, nt);
    return at;
}
// The wire (in, len) back to coop_enemy_bones_pack's pose (out, max), from another game: every read bounded. A key pose
// is returned in *kout too (kout->used set), for the copy to keep. Its length; 0 the pose is not whole or does not fit,
// -1 its key is not held.
static int pose_decode(const uint8_t *in, int len, uint8_t *out, int max, const PoseKey *keys, int nkeys, int peer, PoseKey *kout) {
    uint16_t n16 = 0, id = 0, cnt = 0;
    if (len < PK_HDR) return 0;
    memcpy(&n16, in, 2), memcpy(&id, in + 59, 2);
    int n = n16 & ~PK_FLAG, B = in[58] & 15, key = (in[58] & PK_KEY) != 0, mb = (n + 7) / 8;
    if (!(n16 & PK_FLAG) || !n || n > PUP_BONES || B < 10 || B > 15 || POSE_ROOT + n * POSE_BONE + 2 > max) return 0;
    const PoseKey *k = NULL;
    for (int j = 0; j < nkeys && !key; j++)
        if (keys[j].used && keys[j].peer == peer && keys[j].id == id && keys[j].n == n && keys[j].B == B) k = &keys[j];
    if (!key && !k) return -1;
    uint16_t n_out = (uint16_t)n;
    memcpy(out, &n_out, 2), memcpy(out + 2, in + 2, POSE_ROOT - 2);
    int at = PK_HDR;
    static __thread uint64_t code[PUP_BONES];
    static __thread int16_t tr[PUP_BONES][3];
    if (key) {
        BitR r = {in, len, at, 0, 0, 0};
        for (int b = 0; b < n; b++) code[b] = br_get(&r, 2 + 3 * B);
        if (r.bad) return 0;
        at += (n * (2 + 3 * B) + 7) / 8;
        if (at + n * 6 > len) return 0;
        memcpy(tr, in + at, (size_t)n * 6), at += n * 6;
    } else {
        if (at + 2 * mb > len) return 0;
        const uint8_t *rm = in + at, *tm = in + at + mb;
        at += 2 * mb;
        BitR r = {in, len, at, 0, 0, 0};
        int nr = 0;
        for (int b = 0; b < n; b++) code[b] = rm[b >> 3] & (1 << (b & 7)) ? (nr++, br_get(&r, 2 + 3 * B)) : k->code[b];
        if (r.bad) return 0;
        at += (nr * (2 + 3 * B) + 7) / 8;
        for (int b = 0; b < n; b++) {
            if (!(tm[b >> 3] & (1 << (b & 7)))) { memcpy(tr[b], k->t[b], 6); continue; }
            if (at + 6 > len) return 0;
            memcpy(tr[b], in + at, 6), at += 6;
        }
    }
    if (at + 2 > len) return 0;
    memcpy(&cnt, in + at, 2);
    int sc_len = 2 + cnt * POSE_SCALE_E, o = POSE_ROOT + n * POSE_BONE;
    if (at + sc_len > len || o + sc_len > max) return 0;
    for (int b = 0; b < n; b++) {
        float q[4];
        code_rot(code[b], B, q);
        bone_pack12(q, tr[b], out + POSE_ROOT + b * POSE_BONE);
    }
    memcpy(out + o, in + at, (size_t)sc_len);
    if (key && kout) {
        kout->id = id, kout->n = (uint16_t)n, kout->B = (uint8_t)B, kout->peer = peer, kout->used = 1;
        memcpy(kout->code, code, sizeof code[0] * n), memcpy(kout->t, tr, sizeof tr[0] * n);
    }
    return o + sc_len;
}

// (the poses one game holds, its own enemies' to send and its copies' taken, one slot an enemy: 8 starved a camp both games
// stream, up to TOTK_COOP_EN_POSE_ALL_N out and as many in, and a slot is freed only 90 frames after its last use: in
// build/gate-three most frames a copy went unstreamed were within 40 m and the budget, with no put for 11 to over 60
// frames, 2026-11-21)
#define POSE_SLOTS 64   // (32 with six picked; the byte budget streams up to 32 a game, each side its own and its copies)
#define POSE_KEY 0x706f7365ull
// One part: the pose's whole length (len), this part's place in it (off) and length (plen); the latest-only key of
// part k is the pose's key with k in its top byte, so the parts do not take each other's place.
// ns: the owner's frame stamp of the pose (coop_sess_frame_ns, the clock its states' s.ns are on), so the copy shows the
// pose of its owner's instant T, as it shows the states (en_pose_T).
typedef struct { uint64_t key; int64_t ns; Enid id; uint32_t seq; uint16_t len, off, plen; uint8_t part, nparts; uint8_t d[POSE_PART]; } MPose;
#define POSE_RING 6   // poses a copy keeps: a state's delay (50 to 80 ms) is three to five poses at 30 a second
_Static_assert(sizeof(MPose) <= COOP_CTR_PAYLOAD, "a pose's part fits one transport payload");
static uint64_t part_key(Enid id, int k) { return (en_state_key(id) ^ POSE_KEY) ^ ((uint64_t)k << 56); }
typedef struct {
    int cell;                       // -1 free
    uint32_t frame;                 // last use
    Enid out_id;                    // the owner's side: the pose to send
    uint32_t out_seq;
    uint16_t out_len;
    uint8_t out[POSE_MAX];
    int out_new, said_big;
    uint8_t wire[POSE_MAX];         // the owner's: the pose as sent (pose_encode, or out itself with the old format)
    uint16_t wire_len;
    uint8_t wire_key, tx_on;        // (a key pose, sent under its own keys; the last pose sent in the new format)
    int tx_since;                   // (poses since the last key)
    PoseKey tx_key[KEY_HELD];       // the owner's last keys, tx_key[tx_new] the newest; the copy's last, newest first
    uint8_t tx_new;                 // (a delta is told against the newest one its copies hold: en_kack_ref)
    uint8_t tx_kept_since;          // (poses since the last kept key: while a new stream waits for an answer, one key in
                                    // POSE_KEY_EVERY is kept, so the kept span a round trip; the others go PK_UNKEPT)
    uint64_t tx_on_ns;              // (when this stream began: its keys go on until answered, POSE_KEY_ANSWER_NS at most)
    uint64_t tx_last_ns;            // (its last pose encoded: a stream that comes back after POSE_RESUME_NS begins anew)
    PoseKey rx_key[KEY_HELD];
    uint32_t rx_refused;            // (the copy's: the number of the last pose refused for want of its key, and that key's id)
    uint16_t rx_refused_key;
    uint8_t in[POSE_RING][POSE_MAX];   // the copy's side: the newest poses, their owner's stamps, when the newest came
    int64_t in_t[POSE_RING];
    uint64_t in_ns[POSE_RING], in_last;
    uint32_t in_seq;
    int in_n;                       // poses taken (the ring holds the last POSE_RING)
} PoseSlot;
static _Atomic int64_t pose_T[4096];   // per cell: the owner's instant its copy shows this frame (coop_enemy_copy.c pass 2)
void en_pose_T(int cell, int64_t T) { atomic_store_explicit(&pose_T[cell & 4095], T, memory_order_relaxed); }
int64_t en_pose_T_of(int cell) { return cell >= 0 ? atomic_load_explicit(&pose_T[cell & 4095], memory_order_relaxed) : 0; }   // (coop_mount.c seat_mount)
static PoseSlot slots[POSE_SLOTS];
static PlatMutex pose_lk = PLAT_MUTEX_INIT;
static int pose_init;
static _Atomic uint32_t n_sent, n_taken, n_put, n_miss, n_lk_sent, n_lk_put, n_lk_pre, n_trk_cleared;   // (n_lk_pre: of n_lk_put, those put at the entry of the phase's own push: look_pre_on)
static _Atomic uint32_t trk_n[7];   // (the copies' trackers: en_track_hook)
static _Atomic uint32_t bb_n[3];   // (bone-bound WarpMode 0 bodies of shown copies seen; of those carried, given a target; put: bone_bodies)
static _Atomic uint64_t n_prepush, n_prepush_missed;   // (streamed puts made before the phase's own push, and those whose phase made none: en_pose_push)
// (why a pose was not sent or not taken: no slot to keep it in, its latest message older than 0.3 s, its parts from two
// poses, the same pose again: counted for the line once in 5 s)
static _Atomic uint64_t n_tx_noslot, n_rx_old, n_rx_parts, n_rx_noslot, n_rx_same;
// (test, TOTK_COOP_EN_TEST_POSE=1: per enemy this game runs, in the last 5 s, the frames the pick chose it, the frames its
// model phase ran while chosen, and the poses sent for it: whether an enemy the pick chose went unsent because its own
// game did not run its model phase, cause C, or for another reason)
static _Atomic uint16_t pk_frames[4096], pk_phase[4096], pk_sent[4096];
// (test, the same: per copy, what the receive found for it each phase 0 (no message under its key, its latest older than
// 0.3 s, parts of two poses, the same pose again, taken) and its puts, by the receive's cell and by its actor's: whether a
// copy whose owner sends it takes nothing, or takes and is not put; the Ice Lizalfos in build/gate-pickonce was sent 150
// poses in 5 s for 25 s, and its copy was never put)
enum { RX_NONE, RX_OLD, RX_PARTS, RX_SAME, RX_TAKEN, RX_N };
static _Atomic uint16_t rx_cnt[4096][RX_N], rx_put[4096], rx_rag[4096];   // (rx_rag: puts by the ragdoll's branch, by arrival)
// (test: a streamed copy's held weapon, its placement and blow sensor against its holder's hand; en_pose_weapon_hook)
static struct { _Atomic uint64_t weapon; uint64_t holder; uint32_t put_frame, put_seq; } wp_tab[16];
static _Atomic uint32_t wp_seq;
static struct { uint32_t n, same_after, same_before, earlier, n_gap, n_over, s_n, s_over; float gmax, smax; } wp_st;
static PlatMutex wp_lk = PLAT_MUTEX_INIT;
static uint64_t pose_bytes;   // (phase 0 only) the bytes of poses sent, for its line once in 5 s
static float pose_est_b[4096];   // (owner, per cell: its recent bytes a pose on the wire, headers included, a running average; 0 not sent yet)
static uint32_t pose_sent_b[4096];   // (owner, per cell: the bytes sent since the last pick, for its measured rate)
static uint64_t pose_bytes_old;   // (phase 0 only) the bytes the same poses would have taken in the old format
// (the copy's side of the wire: key poses kept, key poses put in the ring, poses refused for want of their key, poses
// that did not decode)
static _Atomic uint64_t n_rx_keys, n_rx_keyput, n_rx_nokey, n_rx_bad;
static _Atomic uint64_t n_tx_keydrop;   // (test: key poses not sent, TOTK_COOP_EN_TEST_KEYDROP)
static _Atomic uint64_t n_tx_older;     // (poses told against an older key than the newest, as their copies held no newer)
static _Atomic uint64_t n_tx_waited, n_rx_unkept;   // (key poses sent as a new stream waited for an answer; unkept ones taken)

static PoseSlot *slot_of(int cell, int make) {   // (under pose_lk)
    uint32_t frame = coop_sess_frame_no();
    PoseSlot *fr = NULL;
    if (!pose_init) {
        for (int i = 0; i < POSE_SLOTS; i++) slots[i].cell = -1;
        pose_init = 1;
    }
    for (int i = 0; i < POSE_SLOTS; i++) {
        if (slots[i].cell == cell) { slots[i].frame = frame; return &slots[i]; }
        if (slots[i].cell >= 0 && frame - slots[i].frame > 90) slots[i].cell = -1;
        if (slots[i].cell < 0 && !fr) fr = &slots[i];
    }
    if (!make || !fr) return NULL;
    memset(fr, 0, sizeof *fr);
    fr->cell = cell, fr->frame = frame;
    return fr;
}
#define POSE_RUNON_NS 50000000ll   // (a streamed copy's pose runs on past its newest this long at most)
static _Atomic uint64_t n_runon;    // (streamed puts run on past the newest pose)
static int runon_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_RUNON"); v = !(e && *e == '0'); }
    return v;
}
static int pose_off(void) {
    static int v = -1;
    if (v < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE"); v = e && *e == '0'; }
    return v;
}

// Whether this frame's poses are sent: when waiting one more frame would leave more than TOTK_COOP_EN_POSE_SPAN_MS (36)
// between two poses, by the session clock. At 60 frames a second that is every other frame, a pose each 33 ms, as the
// fixed rule (frame number odd or even) was; at 45 it is every frame, 22 ms, where the fixed rule gave 44. Why: a copy
// blends the two poses around its instant per bone, and a dive's body wave is not a straight line over 40 ms. At 45
// frames a second the Molduga's dive read p95 0.27 m against its owner's, 0.010 m on the frames that fell on a pose and
// up to 0.32 m between two, where at 60 it read 0.072 [seen: build/mold-bb2 against build/mold-base, check of the dives
// by blend weight, 2026-11-22]. 0: the fixed rule. Every enemy's poses go out in the same frames, so this is decided once
// a frame. TOTK_COOP_EN_TEST_FLIP=span,<s>: 17 ms (every frame) in the flip's on windows, 36 off, so one run judges a
// pose every frame against every other at 60 frames a second, where the dive read p95 0.017 m on a pose's frames and
// 0.16 m between two [seen: build/mold-res, the owner's frames at the instant the copy shows].
static double flip_span_ms(double own) {
    return flip_which(NULL) == FLIP_SPAN ? (coop_enemy_flip_state() ? 17.0 : 36.0) : own;
}
static int pose_send_frame(void) {
    static double span0 = -1;
    if (span0 < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_SPAN_MS"); span0 = e ? atof(e) : 36.0; if (span0 < 0) span0 = 0; }
    double span = flip_span_ms(span0);
    if (span == 0) return !(coop_sess_frame_no() & 1);
    static atomic_flag lk = ATOMIC_FLAG_INIT;
    static uint32_t fno = ~0u;
    static int send;
    static uint64_t prev_ns, last_ns;
    uint32_t f = coop_sess_frame_no();
    while (atomic_flag_test_and_set_explicit(&lk, memory_order_acquire)) {}
    if (f != fno) {
        uint64_t now = coop_sess_frame_ns();
        uint64_t dt = prev_ns && now > prev_ns && now - prev_ns < 100000000ull ? now - prev_ns : 16666667ull;
        send = !last_ns || now < last_ns || (double)(now - last_ns + dt) > span * 1e6;
        if (send) last_ns = now;
        prev_ns = now, fno = f;
    }
    int r = send;
    atomic_flag_clear_explicit(&lk, memory_order_release);
    return r;
}

// ---- A kind whose whole pose is always sent: the Molduga (cause A; research enemy/moves Molduga.md round 6) ----------
// Its copy drew its clip's pose, the owner's Skl_Root record over it (bone_req_put), and still stood up to 4.95 m apart
// at its rear body in the lunge (Turn, SwimFast, JumpAttack), with the same command and clock and at the copy's lag
// [seen: b3dd753b's Sandworm repro, check.py's drawn-pose tail]. Nothing but the clips poses those bones on the owner
// (no ragdoll, look, constraint or ASB bone node; the owner's rear curve is the same to 0.1 m in each phase of every run
// [read and seen: round 6]); the copy samples its clips differently, at a command's blend-in, a clock a little behind
// and on coming back into view. So its owner's pose itself is sent, as a ragdoll's is (every other frame, every bone's
// record after the model phase), and put over the copy's after its model phase. TOTK_COOP_EN_POSE_STREAM=0 turns it off.
static int pose_stream_molduga(EnCell *m) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_STREAM"); on = !(e && *e == '0'); }
    int16_t ei = m ? atomic_load_explicit(&m->en, memory_order_relaxed) : -1;
    // (and the Gloom Hands' swarm and hands: their copies are drawn from their owner's pose, the hands' bones with their
    // scale, PLAN.md "The Gloom Hands" gate A, which passed with the stream on; step 5 makes it their default)
    // (and a horse or an animal a player's Link sits on: coop_mount.c coop_mount_player_ridden says why)
    int coop_mount_player_ridden(int i);
    return on && ei >= 0 && ei < EN_N && en_tab[ei].used && (!strncmp(en_tab[ei].name, "Enemy_Sandworm", 14) || !strncmp(en_tab[ei].name, "Miasma", 6) || coop_mount_player_ridden(ei));
}
// ---- Every family's pose, for the enemies another player sees (PLAN.md "The owner's pose for every family") ---------
// The survey gate of 2026-11-21 failed drawn-pose in every family whose copy samples its own clips and passed it where
// the owner's pose is streamed (the Molduga). OFF by default (TOTK_COOP_EN_POSE_ALL=1): the owner streams, as the
// Molduga's, the enemies it runs within POSE_ALL_M of another player's stand-in here, the nearest first, at most
// TOTK_COOP_EN_POSE_ALL_N of them (6); chosen twice a second at phase 0. A copy puts any fresh pose it is sent. The clip
// sync is left as it is: the copy's clips still play its owner's commands and clocks, so its events, arming, effects and
// sensors come from them; the stream sets only what is drawn, after the model phase. A pose not fresh (none in 0.3 s)
// leaves the copy its own clip's pose.
// (100 m, toward what a player sees, the byte budget capping what is sent nearest first: at 40 m a Lynel 54 m from the
// other player's Link, plainly in sight, drew its own clips, 248 frames at p95 0.92 m in survey-builder's run on 26640262;
// TOTK_COOP_EN_TEST_FLIP=range,<s> flips it against the old 40 and 45 m. The owner's LOD hold keeps its own 40 and 45 m)
#define POSE_ALL_M 100.0f
#define POSE_ALL_M_OLD 40.0f
// (an enemy streamed is dropped only past POSE_ALL_DROP_M, TOTK_COOP_EN_POSE_PICKHYST=0 at 40 m as before: in the tester's
// Lynel play (build/sessions/20261122-083744) the pick dropped the Lynel at 40.0 m as its flinch ended, and its copy drew
// its newest pose 250 ms stale, 1.44 m off its owner, then its own clip, 0.45 m off. TOTK_COOP_EN_POSE_ALL_M=<m> sets the
// choosing range for a test, the drop range 5 m past it)
#define POSE_ALL_DROP_M 110.0f
#define POSE_ALL_DROP_M_OLD 45.0f
static int pickhyst_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_PICKHYST"); on = !(e && *e == '0'); }
    return flip_which(NULL) == FLIP_PICKHYST ? coop_enemy_flip_state() : on;
}
static int pose_all_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_ALL"); on = e && *e == '1'; }
    return flip_which(NULL) == FLIP_POSEALL ? coop_enemy_flip_state() : on;   // (the flip test: the whole stream on and off by turns, for its frame time)
}
static _Atomic uint8_t pose_pick[4096];   // (owner) per cell: chosen for the stream this half second
int coop_player_actors(uint64_t *actors, int *net_ids, int max);   // coop_players.c
int coop_player_places(float (*pos)[3], float (*rot)[9], int *ids, uint64_t *actors, int max);   // coop_players.c
// (test, TOTK_COOP_EN_TEST_POSE=1: per enemy this game runs, its pick decisions in the last 5 s: chosen; within 40 m but
// past the budget (counted as within 40 m and not chosen); beyond 40 m, with the nearest distance seen; not live, no cell
// or no actor; no other player's place to measure from. Logged with the pick's counts, en_pose_phase0)
enum { PW_CHOSEN, PW_NEAR, PW_FAR, PW_UNLIVE, PW_NOPLACE, PW_N };
static uint16_t pw_cnt[4096][PW_N];
static float pw_dmin[4096];
static void pick_why(int cell, int why, float d) {
    if (!pose_test() || cell < 0) return;
    pw_cnt[cell & 4095][why]++;
    if (why == PW_FAR && (!pw_dmin[cell & 4095] || d < pw_dmin[cell & 4095])) pw_dmin[cell & 4095] = d;
}
static void pose_all_pick(void) {   // (phase 0, the enemy sync's lock held) the owned enemies nearest another player
    // (how many, and how many bytes: up to n_max (32) nearest first within the budget of TOTK_COOP_EN_POSE_ALL_KBS, 180 KB/s,
    // each enemy at its own recent bytes a pose times 30, one not sent yet at 500 bytes; the flip test's off windows,
    // TOTK_COOP_EN_TEST_FLIP=budget, six and no budget, as before. In camps of 10 to 19 the copies past six drew their own
    // clips, a Boss_Middle at p95 1.59 m (survey-builder's gate batch 1, 2026-11-22))
    static int n_cap = -1;
    static float kbs = -1;
    if (n_cap < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_ALL_N"); n_cap = e ? atoi(e) : 32; if (n_cap < 0) n_cap = 0; if (n_cap > 32) n_cap = 32; }
    if (kbs < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_ALL_KBS"); kbs = e ? (float)atof(e) : 180.f; if (!(kbs >= 0)) kbs = 180.f; }
    int old_pick = flip_which(NULL) == FLIP_BUDGET && !coop_enemy_flip_state();
    int n_max = old_pick ? 6 : n_cap;
    float budget = old_pick ? 1e30f : kbs * 1024.f;
    // (the other players' places as they report them, not their stand-ins' actor positions: a stand-in's actor field
    // is placed only when its own update runs (coop_players.c coop_player_places), so it stays put for about a second
    // after its player's warp. Outside that, the line below read it within 1.6 m of the place in build/gate-pick)
    uint64_t acts[COOP_MAX_PLAYERS];
    int ids[COOP_MAX_PLAYERS];
    float lp[COOP_MAX_PLAYERS][3], lr[COOP_MAX_PLAYERS][9];
    int nl = coop_player_places(lp, lr, ids, acts, COOP_MAX_PLAYERS);
    float lplace[COOP_MAX_PLAYERS][3];
    memcpy(lplace, lp, sizeof lplace);
    if (flip_which(NULL) == FLIP_PICKPLACE && !coop_enemy_flip_state()) {   // (the flip test's off windows: the old measure, the actor fields)
        int na = 0;
        for (int i = 0; i < nl; i++) if (acts[i] && coop_rd(acts[i] + COOP_ACTOR_POS, lp[na], 12)) na++;
        nl = na;
    }
    {   // (how far the stand-in's actor field stood from its player's place, the largest of the last 10 s: the old measure's error)
        static float worst;
        static uint32_t said_frame;
        for (int i = 0; i < nl; i++) {
            float ap[3];
            if (acts[i] && coop_rd(acts[i] + COOP_ACTOR_POS, ap, 12)) {
                float d = sqrtf((ap[0] - lplace[i][0]) * (ap[0] - lplace[i][0]) + (ap[2] - lplace[i][2]) * (ap[2] - lplace[i][2]));
                if (d > worst) worst = d;
            }
        }
        uint32_t fr = coop_sess_frame_no();
        if (fr - said_frame >= 600) {
            if (said_frame) rt_log("coop: en: pose: pick: the other players' stand-ins' actor fields stood up to %.1f m from their reported places in the last 10 s (the pick measures from the reported places)", worst);
            said_frame = fr, worst = 0;
        }
    }
    static float pick_m = -1;
    if (pick_m < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_ALL_M"); pick_m = e ? (float)atof(e) : POSE_ALL_M; if (!(pick_m > 0)) pick_m = POSE_ALL_M; }
    float drop_m = pick_m + (POSE_ALL_DROP_M - POSE_ALL_M);
    float pick_use = pick_m;
    if (flip_which(NULL) == FLIP_RANGE && !coop_enemy_flip_state()) pick_use = POSE_ALL_M_OLD, drop_m = POSE_ALL_DROP_M_OLD;   // (the flip's off windows: the old range)
    static float d_at[4096];   // (test: each enemy's distance at this pick, for the pick's changes below)
    struct { float d; int cell; } best[33];   // (kept sorted, nearest first: a nearer one goes in, the farthest out)
    float spent = 0;
    static uint32_t pk_own_from[4096], pk_seen[4096], pk_round;
    static uint8_t pk_was_own[4096];
    pk_round++;
    int nb = 0;
    uint64_t me = coop_ctr_me();
    for (int i = 0; i < EN_N && n_max; i++) {
        En *e = &en_tab[i];
        float p[3];
        if (!e->used || e->owner != me) continue;
        int pc = e->cell >= 0 ? e->cell & 4095 : -1;
        // (a dying enemy stays in the pick while its actor lives: its death clip is drawn, and its copy's own sampling of
        // that clip is not its owner's. A Talus dropped at its death played it alone for 2.2 s, until its ragdoll's
        // poses came, 1.165 m p95 against its owner: the tester's Talus play, build/sessions/20261122-181507, game B.
        // TOTK_COOP_EN_TEST_SKIP=Y drops it at its death as before)
        int live = e->life == EN_LIVE || (e->life == EN_DYING && !en_test_skip('Y') && en_alive(e->actor, e->gen));
        if (!live || e->cell < 0 || !e->actor || !coop_rd(e->actor + COOP_ACTOR_POS, p, 12)) { if (pc >= 0) pick_why(pc, PW_UNLIVE, 0); continue; }
        if (!nl) { pick_why(pc, PW_NOPLACE, 0); continue; }
        float d = 1e30f;
        for (int k = 0; k < nl; k++) { float dx = p[0] - lp[k][0], dz = p[2] - lp[k][2], dd = sqrtf(dx * dx + dz * dz); if (dd < d) d = dd; }
        d_at[pc] = d;
        // (streamed now: kept to the drop range; and one this game has just begun to run, its first second, as the hold's
        // band does: survey-builder's build/gate3/Horablin, a Guard_Middle taken over 43 m from the other player stood 11 s)
        if (!pk_was_own[pc]) pk_own_from[pc] = coop_sess_frame_no();
        pk_seen[pc] = pk_round;
        int fresh_own = coop_sess_frame_no() - pk_own_from[pc] < 60;
        float lim = pickhyst_on() && (atomic_load_explicit(&pose_pick[pc], memory_order_relaxed) || fresh_own) ? drop_m : pick_use;
        if (d > lim) { pick_why(pc, PW_FAR, d); continue; }
        pick_why(pc, PW_NEAR, d);   // (within the 40 m: chosen, or past the budget, settled below)
        if (nb == n_max && d >= best[nb - 1].d) continue;
        int at = nb < n_max ? nb++ : nb - 1;
        best[at].d = d, best[at].cell = e->cell;
        for (int k = at; k > 0 && best[k].d < best[k - 1].d; k--) { typeof(best[0]) t = best[k]; best[k] = best[k - 1], best[k - 1] = t; }
    }
    {   // (the budget: the nearest first, while their bytes a second fit. Each is charged what it sent since the last pick, a
        // second's worth, when it was streamed then, else its bytes a pose times 30; and first, what the enemies not picked
        // sent, a ragdoll's pose going out whatever the pick. Charged at its bytes a pose times 30 alone, refreshed twice a
        // second, the Bokoblin camp ran at a peak of 197.7 KB/s against the 180 (build/holdflip, 2026-11-22))
        static uint64_t last_ns;
        uint64_t now_ns = plat_now_ns();
        double secs = last_ns ? (double)(now_ns - last_ns) / 1e9 : 0;
        last_ns = now_ns;
        static float rate[4096];
        for (int i = 0; i < 4096; i++) {
            rate[i] = secs > 0.2 && pose_sent_b[i] ? (float)(pose_sent_b[i] / secs) : 0;
            pose_sent_b[i] = 0;
        }
        for (int i = 0; i < 4096; i++) if (rate[i] > 0 && !atomic_load_explicit(&pose_pick[i], memory_order_relaxed)) spent += rate[i];   // (sent though not picked: ragdolls)
        int keep = 0;
        for (int k = 0; k < nb; k++) {
            int c = best[k].cell & 4095;
            float e = pose_est_b[c], est = (e > 0 ? e : 500.f) * 30.f, bps = rate[c] > est ? rate[c] : est;
            if (keep && spent + bps > budget) break;   // (the nearest one always goes)
            spent += bps, keep++;
        }
        // (those past the budget were counted within 40 m above, and are not chosen)
        nb = keep;
    }
    for (int i = 0; i < 4096; i++) pk_was_own[i] = pk_seen[i] == pk_round;   // (run here, live, at this pick: its first second counts from the next that finds it)
    static uint8_t was[4096];
    for (int i = 0; i < 4096; i++) was[i] = atomic_load_explicit(&pose_pick[i], memory_order_relaxed), atomic_store_explicit(&pose_pick[i], 0, memory_order_relaxed);
    for (int k = 0; k < nb; k++) atomic_store_explicit(&pose_pick[best[k].cell & 4095], 1, memory_order_relaxed), pick_why(best[k].cell & 4095, PW_CHOSEN, best[k].d);
    if (pose_test()) {   // (test: each enemy chosen or dropped, with its distance and the session clock, for the margin's check)
        static uint32_t said_ch;
        for (int i = 0; i < 4096 && said_ch < 2000; i++) {
            uint8_t now_p = atomic_load_explicit(&pose_pick[i], memory_order_relaxed);
            if (now_p == was[i]) continue;
            uint64_t a = atomic_load_explicit(&en_map[i].actor, memory_order_relaxed);
            char nm[48] = "?";
            if (a > 0x10000) coop_actor_name(a, nm, sizeof nm);
            said_ch++;
            rt_log("coop: en: pose: pick: %s (cell %d) %s at %.1f m, %.2f s (session clock); ranges %.1f and %.1f m, the margin %s", nm, i, now_p ? "chosen" : "dropped", d_at[i], coop_sess_frame_ns() / 1e9, pick_use, drop_m, pickhyst_on() ? "on" : "off");
        }
    }
    static uint32_t said;
    if (nb && (said++ < 20 || (pose_test() && said % 20 == 0))) rt_log("coop: en: pose: %d enemies chosen for the stream (the nearest %.1f m, the farthest %.1f m from another player), %.1f KB/s estimated against a budget of %.0f%s", nb, best[0].d, best[nb - 1].d, spent / 1024.f, old_pick ? 0.f : kbs, old_pick ? " (the old pick: six, no budget)" : "");
}
// (the owner) whether this enemy's pose is sent: the Molduga always, another when chosen (pose_all_pick)
static int pose_stream(EnCell *m) {
    return pose_stream_molduga(m) || (pose_all_on() && m && atomic_load_explicit(&pose_pick[(m - en_map) & 4095], memory_order_relaxed));
}
// (a copy) whether a pose it is sent is put: the Molduga's, or any with TOTK_COOP_EN_POSE_ALL=1
static int pose_stream_in(EnCell *m) { return pose_stream_molduga(m) || (pose_all_on() && m); }
// The owner's enemy, after its model phase: its bones kept for phase 0 to send while it is a ragdoll, or always for a
// kind whose pose is streamed (pose_stream).
static int prepush_on(void);   // (the streamed pose before the phase's own push: below, en_pose_push)
static void skel_traits_say(const char *who, uint64_t actor, uint64_t sk);
// ---- Keys the copies hold (PLAN.md "The fix: deltas told against a key the copy holds") -----------------------------
// Each copy tells its owner's game, latest-only (ENM_KACK), the pose and state keys it holds of each enemy that game
// runs, 30 times a second. The owner tells a delta against the newest of its kept keys that every player answering for
// that enemy holds, so a key lost, late or overwritten on the way costs no delta; with no answer under KACK_FRESH_NS (a
// new copy, a game of an older build), against its newest key, as before. The pose's kept keys and the state's are
// KEY_HELD on both sides, as the key a delta names is a round trip old over a slow link.
#define KACK_KEY 0x6b61636b00000000ull   // ("kack"; its part in the low byte)
#define KACK_FRESH_NS 500000000ull
#define KACK_PARTS 4
enum { KACK_POSE, KACK_STATE };
_Static_assert(KACK_STATE == 1, "coop_enemy_copy.c KACK_STATE_KIND names the state's kind as 1");
typedef struct { uint64_t a; uint32_t b, st_epoch; uint16_t pose[KEY_HELD], st[KEY_HELD]; uint8_t npose, nst, pad[6]; } KAckE;
#define KACK_E ((COOP_CTR_PAYLOAD - 16) / (int)sizeof(KAckE))
typedef struct { uint64_t key; uint16_t n; uint8_t part, nparts; uint32_t pad; KAckE e[KACK_E]; } KAckMsg;
_Static_assert(sizeof(KAckMsg) <= COOP_CTR_PAYLOAD, "an answer's part fits one transport payload");
// (the owner's: per enemy it runs, by en_tab index, each other player's last answer for it)
typedef struct { int peer; uint64_t ns; uint32_t st_epoch; uint16_t pose[KEY_HELD], st[KEY_HELD]; uint8_t npose, nst; } KAckHeld;
static KAckHeld kack[EN_N][COOP_MAX_PLAYERS];
static _Atomic uint64_t kack_bytes, n_kack_none;   // (answers' bytes sent; deltas told against the newest key, as no kept key was held by every answer)
int en_st_held(int ix, int peer, uint16_t *ids, uint32_t *epoch);   // (coop_enemy_copy.c: the state keys a copy holds)
void en_st_counts(uint64_t *taken, uint64_t *refused);              // (coop_enemy_copy.c: states taken off the wire, and refused)
static int kack_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_KEY_ACK"); on = !(e && *e == '0'); }
    return flip_which(NULL) == FLIP_KEYACK ? coop_enemy_flip_state() : on;
}
// Which of the owner's kept keys to tell a delta against, ids[j] and ok[j] its j-th newest (epoch: the state's, which
// the answer must name): j; -1 no answer for it, -2 answers, none holding a kept key: both its newest, as before. A key
// is not forced by the answers: over a link slower than the kept keys' span the forced keys fed themselves (each a new
// newest no answer named yet).
static int kack_ref_locked(int ei, int kind, const uint16_t *ids, const uint8_t *ok, uint32_t epoch) {
    if (ei < 0 || ei >= EN_N || !kack_on()) return -1;
    uint64_t now = plat_now_ns();
    uint32_t okm = 0;
    int any = 0;
    for (int j = 0; j < KEY_HELD; j++) if (ok[j]) okm |= 1u << j;
    for (int p = 0; p < COOP_MAX_PLAYERS; p++) {
        const KAckHeld *k = &kack[ei][p];
        if (!k->peer || now - k->ns > KACK_FRESH_NS || (kind == KACK_STATE && k->st_epoch != epoch)) continue;
        const uint16_t *h = kind == KACK_POSE ? k->pose : k->st;
        int nh = kind == KACK_POSE ? k->npose : k->nst;
        uint32_t m = 0;
        for (int j = 0; j < KEY_HELD; j++) for (int q = 0; q < nh && q < KEY_HELD; q++) if (h[q] == ids[j]) m |= 1u << j;
        okm &= m, any = 1;
    }
    if (!any) return -1;
    for (int j = 0; j < KEY_HELD; j++) if (okm >> j & 1) return j;
    atomic_fetch_add(&n_kack_none, 1);
    return -2;
}
int en_kack_on(void) { return kack_on(); }
// (an owner's delta told against its newest key for want of an answer: what each other player last answered for that
// enemy, its age and the state keys it named, for the state wire's line; coop_enemy_copy.c st_send)
int en_kack_say(int ei, uint32_t epoch, char *out, int max) {
    int at = 0;
    uint64_t now = plat_now_ns();
    out[0] = 0;
    plat_mutex_lock(&pose_lk);
    for (int p = 0; ei >= 0 && ei < EN_N && p < COOP_MAX_PLAYERS && at < max - 64; p++) {
        const KAckHeld *k = &kack[ei][p];
        if (!k->peer) continue;
        at += snprintf(out + at, (size_t)(max - at), "%splayer %d %.0f ms ago, epoch %u%s:", at ? "; " : "", k->peer, (double)(now - k->ns) / 1e6,
                       k->st_epoch, k->st_epoch == epoch ? "" : " (not this one)");
        for (int q = 0; q < k->nst && q < KEY_HELD && at < max - 8; q++) at += snprintf(out + at, (size_t)(max - at), " %04x", k->st[q]);
    }
    plat_mutex_unlock(&pose_lk);
    if (!at) snprintf(out, (size_t)max, "no answer from anyone");
    return at;
}   // (coop_enemy_copy.c st_send: an epoch's keys go on until answered)
int en_kack_ref(int ei, int kind, const uint16_t *ids, const uint8_t *ok, uint32_t epoch) {   // (coop_enemy_copy.c st_send)
    plat_mutex_lock(&pose_lk);
    int r = kack_ref_locked(ei, kind, ids, ok, epoch);
    plat_mutex_unlock(&pose_lk);
    return r;
}
static PoseSlot *slot_peek(int cell) {   // (under pose_lk: a cell's slot, without keeping it in use)
    for (int i = 0; pose_init && i < POSE_SLOTS; i++) if (slots[i].cell == cell) return &slots[i];
    return NULL;
}
static void kack_poll(uint64_t me) {   // (the owner's side, phase 0 under pose_lk: each other player's latest answers)
    int ids[COOP_MAX_PLAYERS];
    char names[COOP_MAX_PLAYERS][17];
    int np = coop_net_players(ids, names, COOP_MAX_PLAYERS);
    uint64_t now = plat_now_ns();
    static KAckMsg m;
    for (int i = 0; i < np; i++) {
        if (ids[i] <= 0) continue;
        for (int part = 0; part < KACK_PARTS; part++) {
            uint64_t age = 0;
            int l = coop_ctr_latest(ids[i], ENM_KACK, KACK_KEY | (uint64_t)part, &m, sizeof m, &age);
            if (l < 16 || age > KACK_FRESH_NS || m.part != part || m.n > KACK_E || l < 16 + m.n * (int)sizeof(KAckE)) break;
            for (int q = 0; q < m.n; q++) {
                const KAckE *x = &m.e[q];
                for (int ei = 0; ei < EN_N; ei++) {
                    if (!en_tab[ei].used || en_tab[ei].owner != me || en_tab[ei].id.a != x->a || en_tab[ei].id.b != x->b) continue;
                    int p = -1, old = 0;
                    for (int k = 0; k < COOP_MAX_PLAYERS; k++) {
                        if (kack[ei][k].peer == ids[i]) { p = k; break; }
                        if (kack[ei][k].ns < kack[ei][old].ns) old = k;
                    }
                    if (p < 0) p = old;
                    KAckHeld *h = &kack[ei][p];
                    h->peer = ids[i], h->ns = now - age, h->st_epoch = x->st_epoch;
                    h->npose = x->npose < KEY_HELD ? x->npose : KEY_HELD, h->nst = x->nst < KEY_HELD ? x->nst : KEY_HELD;
                    memcpy(h->pose, x->pose, sizeof x->pose), memcpy(h->st, x->st, sizeof x->st);
                    break;
                }
            }
            if (part + 1 >= m.nparts) break;
        }
    }
}
static void kack_send(uint64_t me) {   // (the copy's side, phase 0 under pose_lk: the keys held of every copy, to all)
    static KAckE all[KACK_PARTS * KACK_E];
    static KAckMsg m;
    int na = 0;
    for (int i = 0; i < EN_N && na < KACK_PARTS * KACK_E; i++) {
        const En *e = &en_tab[i];
        if (!e->used || !e->owner || e->owner == me || e->life == EN_UNSYNCED) continue;
        int id = en_peer_id(e->owner);
        if (!id) continue;
        KAckE x;
        memset(&x, 0, sizeof x);
        x.a = e->id.a, x.b = e->id.b;
        PoseSlot *s = e->cell >= 0 ? slot_peek(e->cell) : NULL;
        for (int j = 0; s && j < KEY_HELD; j++) if (s->rx_key[j].used && s->rx_key[j].peer == id) x.pose[x.npose++] = s->rx_key[j].id;
        x.nst = (uint8_t)en_st_held(i, id, x.st, &x.st_epoch);
        if (x.npose || x.nst) all[na++] = x;
    }
    int nparts = (na + KACK_E - 1) / KACK_E;
    for (int part = 0; part < nparts; part++) {
        int n = na - part * KACK_E < KACK_E ? na - part * KACK_E : KACK_E;
        m.key = KACK_KEY | (uint64_t)part, m.n = (uint16_t)n, m.part = (uint8_t)part, m.nparts = (uint8_t)nparts, m.pad = 0;
        memcpy(m.e, all + part * KACK_E, sizeof m.e[0] * (size_t)n);
        int len = 16 + n * (int)sizeof(KAckE);
        if (coop_ctr_send(0, ENM_KACK, 0, &m, len)) atomic_fetch_add(&kack_bytes, (uint64_t)len);
    }
}

void en_pose_precalc(uint64_t actor, EnCell *m) {
    uint64_t rg = coop_rd_ptr(en_comps(actor) + 0x3e8);
    int32_t rs = 0;
    int16_t ei = atomic_load(&m->en);
    // (a pose each 33 ms or so, pose_send_frame: sent every frame at 60 frames a second, the Molduga's copy still stood
    // one frame off its root in a dive, its pose best matched 63 ms back against its root's 80 ms [seen: the Sandworm
    // repro's put record, 2026-11-21, before the model root and the pre-push], so the doubled stream is not kept there)
    if (pose_off() || ei < 0 || !pose_send_frame() || (!pose_stream(m) && (!rg || !coop_rd(rg + 0x20, &rs, 4) || !rs))) return;
    {   // (test: TOTK_COOP_EN_TEST_DROP=<s>: no pose sent for 1 s in every <s> s of the session clock, the gaps the ease is for)
        static double drop = -1;
        if (drop < 0) { const char *e = cfg_get("TOTK_COOP_EN_TEST_DROP"); drop = e ? atof(e) : 0; }
        if (drop >= 2 && fmod(coop_sess_frame_ns() / 1e9, drop) < 1.0) return;
    }
    // (called after the actor's model phase: the bodies have just been read back into the records)
    uint64_t tm0 = plat_now_ns();
    plat_mutex_lock(&pose_lk);
    PoseSlot *s = slot_of((int)(m - en_map), 1);
    if (!s) atomic_fetch_add(&n_tx_noslot, 1);
    if (s) {
        int len = coop_enemy_bones_pack(actor, s->out, sizeof s->out);
        if (len) s->out_id = en_tab[ei].id, s->out_seq++, s->out_len = (uint16_t)len, s->out_new = 1;
        if (len) {   // (the wire: a key every POSE_KEY_EVERY poses, at a new stream (the slot made again: tx_on 0), a new
            // skeleton or the format turned back on; else told against the last key; the old format when it is off)
            int wl = 0, key = 0, unkept = 0;
            uint16_t nb = 0;
            memcpy(&nb, s->out, 2);
            if (pack_on()) {
                // (a stream the pick took again after a gap begins anew, a key and the wait for an answer: its slot here
                // lived through the gap, so its copies' last answers were seconds old and its deltas went against a new
                // key nobody had named; at the camp over 100,20,1 every refused pose with the answers on came so,
                // build/kack-camp2)
                uint64_t tnow = plat_now_ns();
                if (s->tx_on && tnow - s->tx_last_ns > POSE_RESUME_NS) s->tx_on = 0;
                s->tx_last_ns = tnow;
                PoseKey *ref = &s->tx_key[s->tx_new % KEY_HELD];
                key = !s->tx_on || !ref->used || ref->n != nb || s->tx_since >= POSE_KEY_EVERY;
                if (!key) {   // (told against the newest key its copies say they hold; none answering, the newest)
                    uint16_t ids[KEY_HELD];
                    uint8_t ok[KEY_HELD];
                    for (int j = 0; j < KEY_HELD; j++) {
                        const PoseKey *q = &s->tx_key[(s->tx_new + KEY_HELD - j) % KEY_HELD];
                        ids[j] = q->id, ok[j] = q->used && q->n == nb;
                    }
                    int r = kack_ref_locked(ei, KACK_POSE, ids, ok, 0);
                    if (r < 0 && kack_on()) {   // (said once a second a cell: the answers it had, to place the copies' refusals)
                        static uint64_t said_ns[4096];
                        static uint32_t n_since[4096];
                        int c = (int)(m - en_map) & 4095;
                        uint64_t t = plat_now_ns();
                        n_since[c]++;
                        if (t - said_ns[c] > 1000000000ull) {
                            char why[200];
                            int at = 0;
                            why[0] = 0;
                            for (int p = 0; p < COOP_MAX_PLAYERS && at < (int)sizeof why - 64; p++) {
                                const KAckHeld *k = &kack[ei][p];
                                if (!k->peer) continue;
                                at += snprintf(why + at, sizeof why - (size_t)at, "%splayer %d %.0f ms ago:", at ? "; " : "", k->peer, (double)(t - k->ns) / 1e6);
                                for (int q = 0; q < k->npose && q < KEY_HELD; q++) at += snprintf(why + at, sizeof why - (size_t)at, " %04x", k->pose[q]);
                            }
                            rt_log("coop: en: pose: wire: %s (run here, cell %d) %u poses since its key, %u told against its newest key %04x for want of an answer naming a kept one (%s)",
                                   en_tab[ei].name, c, (unsigned)s->tx_since, n_since[c], ref->id, at ? why : "no answer from anyone");
                            said_ns[c] = t, n_since[c] = 0;
                        }
                    }
                    if (r > 0) ref = &s->tx_key[(s->tx_new + KEY_HELD - r) % KEY_HELD], atomic_fetch_add(&n_tx_older, 1);
                    // (a new stream's first round trip: no answer names one of its keys yet, so a delta would be told against
                    // a key sent a pose or two before, and one lost or late cost the poses after it: at the camp the copies
                    // refused poses only in streams the pick had taken again, build/kack-camp-refuse. Keys go on until one
                    // is named, POSE_KEY_ANSWER_NS at most; one in POSE_KEY_EVERY of them kept)
                    if (r < 0 && kack_on() && plat_now_ns() - s->tx_on_ns < POSE_KEY_ANSWER_NS) {
                        key = 1, unkept = s->tx_kept_since < POSE_KEY_EVERY;
                        atomic_fetch_add(&n_tx_waited, 1);
                    }
                }
                static __thread PoseKey unkept_key;
                if (key && unkept) ref = &unkept_key, s->tx_kept_since++;
                else if (key) s->tx_new = (uint8_t)((s->tx_new + 1) % KEY_HELD), ref = &s->tx_key[s->tx_new], s->tx_kept_since = 1;
                else s->tx_kept_since++;
                if (!s->tx_on) s->tx_on_ns = plat_now_ns();
                wl = pose_encode(s->out, len, ref, key, key ? pose_bits(actor) : 0, (uint16_t)coop_sess_frame_no(), s->wire, sizeof s->wire, 1);
                if (wl > 0 && unkept) s->wire[58] |= PK_UNKEPT;
            }
            if (wl > 0) s->wire_len = (uint16_t)wl, s->wire_key = (uint8_t)(key ? (unkept ? 2 : 1) : 0), s->tx_since = key && !unkept ? 1 : s->tx_since + 1, s->tx_on = 1;
            else memcpy(s->wire, s->out, (size_t)len), s->wire_len = (uint16_t)len, s->wire_key = 0, s->tx_on = 0;
        }
        if (len && pose_test()) atomic_fetch_add(&pk_sent[(m - en_map) & 4095], 1);
        if (len) pose_say("sent", actor, s->out_seq, m);
        if (len && prepush_on()) {   // (R69 5's suspects in the game that runs it, against its copy's: en_pose_push)
            static _Atomic uint8_t said[4096];
            if (atomic_load(&said[(m - en_map) & 4095]) < 2 && atomic_fetch_add(&said[(m - en_map) & 4095], 1) < 2) skel_traits_say("owner", actor, enemy_skeleton(actor));
        }
        if (!len && !s->said_big) {   // (once per enemy and ragdoll slot: check.py fails on this line)
            uint64_t sk = enemy_skeleton(actor);
            uint16_t n = 0;
            if (sk) coop_rd(sk + 0x48, &n, 2);
            s->said_big = 1;
            // (0 bones: no skeleton read at all, a part such as a Hinox's rib or a Talus's arm, nothing a pose could carry;
            // the line said "at most 330" for those too, and the checker counted them as skeletons too large)
            if (n) rt_log("coop: en: pose: %s's skeleton of %u bones is not sent (at most %d bones a pose)", en_tab[ei].name, (unsigned)n, PUP_BONES);
            else rt_log("coop: en: pose: %s has no skeleton read (0 bones): no pose to send", en_tab[ei].name);
        }
    }
    plat_mutex_unlock(&pose_lk);
    atomic_fetch_add(&tm_ns[TM_PACK], plat_now_ns() - tm0);
}

// ---- Test: each pose's checksum where it is sent, taken and blended (TOTK_COOP_EN_TEST_POSE=1; PLAN.md "Stal heads and a
// Stal body's collapse" 2): a Stal copy in its owner's full ragdoll draws a bad pose on one frame in two while its owner's
// records are its drawn pose, so the owner says each pose it sends of an enemy in a full ragdoll (its number, stamp and
// the pose's checksum, before the wire's encoding), the copy each it takes, and each frame's put the stamps and
// checksums of the two it blends. Read with TOTK_COOP_EN_POSE_PACK=0, where the copy's pose is the owner's byte for byte.
static uint32_t pose_csum(const uint8_t *p, int len) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < len; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}
static int pose_len_of(const uint8_t *p) {   // (a whole pose in the old format: its root and bones)
    uint16_t n = 0;
    memcpy(&n, p, 2);
    n &= (uint16_t)~PK_FLAG;
    return n && n <= PUP_BONES ? POSE_ROOT + n * POSE_BONE : 0;
}
static int rag_full(uint64_t actor) {
    uint64_t rg = actor ? coop_rd_ptr(en_comps(actor) + 0x3e8) : 0;
    int32_t rs = 0;
    return rg && coop_rd(rg + 0x20, &rs, 4) && rs == 3;
}
static _Atomic int csum_said;
// (a copy) every part of one pose from its owner's game, its parts under part keys kb + k: part 0 says how many there are
// and the length; each other part of the same pose's number, at its place, no older than max_age; another game's
// packet: checked. 1 whole (in out, with its number, stamp, length and age), 0 none, -1 too old, -2 its parts of two
// poses or not whole.
static int pose_gather(int id, Enid eid, int kb, uint8_t *out, uint32_t *seq, int64_t *ns, uint16_t *total, uint64_t *age, uint64_t max_age) {
    static MPose in;
    int len = coop_ctr_latest(id, ENM_POSE, part_key(eid, kb), &in, sizeof in, age);
    if (len < (int)offsetof(MPose, d) + 30 || !enid_eq(in.id, eid)) return 0;
    if (*age > max_age) return -1;
    uint16_t t = in.len;
    int np = in.nparts, plen0 = in.plen;
    if (!np || np > POSE_PARTS || t > POSE_MAX || t < POSE_ROOT || in.off || plen0 != len - (int)offsetof(MPose, d) || (np == 1 ? plen0 != t : plen0 != POSE_PART)) return -2;
    *seq = in.seq, *ns = in.ns, *total = t;
    memcpy(out, in.d, (size_t)plen0);
    for (int k = 1; k < np; k++) {
        uint64_t ak = 0;
        int l = coop_ctr_latest(id, ENM_POSE, part_key(eid, kb + k), &in, sizeof in, &ak), want = t - k * POSE_PART < POSE_PART ? t - k * POSE_PART : POSE_PART;
        if (!(l == (int)offsetof(MPose, d) + want && enid_eq(in.id, eid) && in.seq == *seq && in.part == k && in.off == k * POSE_PART && in.plen == want && in.len == t && ak <= max_age)) return -2;
        memcpy(out + k * POSE_PART, in.d, (size_t)want);
    }
    return 1;
}
// (a copy) the bones a pose says it holds are in it, and its root is a place and a turn
static int pose_whole(const uint8_t *p, uint16_t total) {
    uint16_t nbones = 0;
    float root[7];
    if (total < POSE_ROOT) return 0;
    memcpy(&nbones, p, 2), memcpy(root, p + 2, sizeof root);
    int ok = total >= POSE_ROOT + nbones * POSE_BONE;
    for (int k = 0; k < 7; k++) ok &= isfinite(root[k]) && fabsf(root[k]) < 1e5f;
    return ok;
}
// Phase 0: this game's ragdolls' poses go out; the newest pose of each copy whose owner states a ragdoll is taken.
void en_pose_phase0(void) {
    uint64_t me = coop_ctr_me(), now = plat_now_ns();
    if (pose_off()) return;
    {   // (twice a second: 30 frames or more since the last pick, so a frame number that steps past a multiple of 30 does not
        // skip one; and at once when the enemies this game runs change, as at a pause's hand-over, where a take-over's
        // new owner waited up to 30 frames to stream what it took while the old one stopped at once: the pauses'
        // hand-overs held most of the unstreamed copy frames left in build/flip-pick)
        static uint32_t last_pick, own_sig;
        uint32_t fr = coop_sess_frame_no(), sig = 0;
        if (pose_all_on()) {
            uint64_t me2 = coop_ctr_me();
            for (int i = 0; i < EN_N; i++) if (en_tab[i].used && en_tab[i].owner == me2 && en_tab[i].cell >= 0) sig = sig * 31u + (uint32_t)en_tab[i].cell + 1u;
        }
        if (pose_all_on() && (fr - last_pick >= 30 || sig != own_sig)) {
            static uint32_t said;
            if (sig != own_sig && fr - last_pick < 30 && said++ < 40) rt_log("coop: en: pose: pick: the enemies run here changed: picked at once, %u frames after the last", fr - last_pick);
            uint64_t t0 = plat_now_ns();
            last_pick = fr, own_sig = sig, pose_all_pick();
            atomic_fetch_add(&tm_ns[TM_PICK], plat_now_ns() - t0);
        }
    }
    if (pose_all_on() && pose_test()) {   // (the pick's own count, and once in 5 s the line per enemy it chose)
        for (int i = 0; i < 4096; i++) if (atomic_load_explicit(&pose_pick[i], memory_order_relaxed)) atomic_fetch_add(&pk_frames[i], 1);
        static uint32_t said_frame;
        uint32_t fr = coop_sess_frame_no();
        if (fr - said_frame >= 300) {
            said_frame = fr;
            char line[900];
            int l = 0, nl = 0;
            for (int i = 0; i < 4096 && l < (int)sizeof line - 80; i++) {
                uint16_t pf = atomic_exchange(&pk_frames[i], 0), ph = atomic_exchange(&pk_phase[i], 0), sn = atomic_exchange(&pk_sent[i], 0);
                if (!pf) continue;
                uint64_t a = atomic_load_explicit(&en_map[i].actor, memory_order_relaxed);
                char nm[48] = "?";
                if (a > 0x10000) coop_actor_name(a, nm, sizeof nm);
                l += snprintf(line + l, sizeof line - (size_t)l, "%s %s chosen %u, phase %u, sent %u", nl++ ? ";" : "", nm + (strncmp(nm, "Enemy_", 6) ? 0 : 6), pf, ph, sn);
            }
            // (the pick's decisions per enemy, the same 5 s: picks made, chosen, within 40 m and not chosen, beyond 40 m
            // and the nearest it came, not live, no place to measure from)
            char dl[1200];
            int dn = 0, dlen = 0;
            for (int i = 0; i < 4096 && dlen < (int)sizeof dl - 120; i++) {
                uint16_t *c = pw_cnt[i];
                int tot = c[PW_CHOSEN] + c[PW_FAR] + c[PW_UNLIVE] + c[PW_NOPLACE] + (c[PW_NEAR] - c[PW_CHOSEN]);
                if (!tot) continue;
                uint64_t a = atomic_load_explicit(&en_map[i].actor, memory_order_relaxed);
                char nm[48] = "?";
                if (a > 0x10000) coop_actor_name(a, nm, sizeof nm);
                dlen += snprintf(dl + dlen, sizeof dl - (size_t)dlen, "%s %s: chosen %u, within 40 m not chosen %u, beyond %u (nearest %.1f m), not live %u, no place %u", dn++ ? ";" : "",
                                 nm + (strncmp(nm, "Enemy_", 6) ? 0 : 6), c[PW_CHOSEN], c[PW_NEAR] - c[PW_CHOSEN], c[PW_FAR], pw_dmin[i], c[PW_UNLIVE], c[PW_NOPLACE]);
                memset(c, 0, sizeof pw_cnt[0]), pw_dmin[i] = 0;
            }
            if (dn) rt_log("coop: en: pose: pick: the last 5 s, decisions per enemy run here:%s", dl);
            // (the copies here, the same 5 s: what the receive found under each one's key, by its table entry's cell,
            // and the puts made on it, by its actor's cell; a copy whose entry and actor are in two cells shows its takes
            // and its puts on two lines)
            char rl[1400];
            int rn = 0, rlen = 0;
            for (int i = 0; i < 4096 && rlen < (int)sizeof rl - 140; i++) {
                uint16_t c0 = atomic_exchange(&rx_cnt[i][RX_NONE], 0), c1 = atomic_exchange(&rx_cnt[i][RX_OLD], 0), c2 = atomic_exchange(&rx_cnt[i][RX_PARTS], 0),
                         c3 = atomic_exchange(&rx_cnt[i][RX_SAME], 0), c4 = atomic_exchange(&rx_cnt[i][RX_TAKEN], 0), pu = atomic_exchange(&rx_put[i], 0), pr = atomic_exchange(&rx_rag[i], 0);
                if (!(c0 | c1 | c2 | c3 | c4 | pu)) continue;
                uint64_t a = atomic_load_explicit(&en_map[i].actor, memory_order_relaxed);
                char nm[48] = "?";
                if (a > 0x10000) coop_actor_name(a, nm, sizeof nm);
                rlen += snprintf(rl + rlen, sizeof rl - (size_t)rlen, "%s %s (cell %d): no message %u, old %u, parts %u, same %u, taken %u; put %u, %u of them as a ragdoll's", rn++ ? ";" : "",
                                 nm + (strncmp(nm, "Enemy_", 6) ? 0 : 6), i, c0, c1, c2, c3, c4, pu, pr);
            }
            if (rn) rt_log("coop: en: pose: receive: the last 5 s, per copy here:%s", rl);
            plat_mutex_lock(&wp_lk);
            if (wp_st.n || wp_st.s_n)
                rt_log("coop: en: pose: weapon: the last 5 s, held weapons of streamed copies placed %u times: after their holder's put in the same frame %u, before it %u, in another frame %u; their place against the hand times the bind: %u measured, %u over 0.05 m, the largest %.3f m; their blow sensors: %u, %u over 0.05 m, the largest %.3f m",
                       wp_st.n, wp_st.same_after, wp_st.same_before, wp_st.earlier, wp_st.n_gap, wp_st.n_over, wp_st.gmax, wp_st.s_n, wp_st.s_over, wp_st.smax);
            memset(&wp_st, 0, sizeof wp_st);
            plat_mutex_unlock(&wp_lk);
            if (nl) rt_log("coop: en: pose: pick: the last 5 s, frames each enemy was chosen, its model phase ran while chosen, and poses sent:%s", line);
        }
    }
    {   // (the flip test's windows, as they turn)
        static int was = -2;
        int st = coop_enemy_flip_state();
        int w = flip_which(NULL);
        static uint64_t wb, wo, wns;   // (the bytes sent and the old format's, at the window's start)
        {   // (every flip: this game's frames in the window ending, their mean time and those over 33 ms, and the stream's own
            // work a frame by part; the frames timed from one phase 0 to the next)
            static uint64_t last_f, wf_n, wf_sum, wf_over, wtm[TM_N], wbytes, w_pt, w_pr, w_st, w_sr;   // (w_*: the poses and states taken and refused, at the window's start)
            if (last_f) { uint64_t dt = now - last_f; wf_n++, wf_sum += dt, wf_over += dt > 33300000ull; }
            last_f = now;
            if (st != was && st >= 0 && was >= 0 && wf_n) {
                char tl[300];
                int tlen = 0;
                for (int k = 0; k < TM_N; k++) {
                    uint64_t v = atomic_load(&tm_ns[k]);
                    tlen += snprintf(tl + tlen, sizeof tl - (size_t)tlen, "%s %s %.3f", k ? "," : "", tm_name[k], (double)(v - wtm[k]) / 1e6 / (double)wf_n);
                    wtm[k] = v;
                }
                uint64_t st_t = 0, st_r = 0, p_t = atomic_load(&n_taken), p_r = atomic_load(&n_rx_nokey);
                en_st_counts(&st_t, &st_r);
                rt_log("coop: test: flip: window %s ended: %llu frames, mean %.2f ms (%.1f fps), %llu over 33 ms; %.1f KB/s of poses sent; the stream's work, ms of thread time a frame:%s; refused for want of their key: poses %llu of %llu taken, states %llu of %llu",
                       was ? "on" : "off", (unsigned long long)wf_n, (double)wf_sum / 1e6 / (double)wf_n, 1e9 * (double)wf_n / (double)wf_sum, (unsigned long long)wf_over,
                       (double)(pose_bytes - wbytes) / 1024.0 / ((double)wf_sum / 1e9), tl, (unsigned long long)(p_r - w_pr), (unsigned long long)(p_t - w_pt),
                       (unsigned long long)(st_r - w_sr), (unsigned long long)(st_t - w_st));
                w_pt = p_t, w_pr = p_r, w_st = st_t, w_sr = st_r;
                wbytes = pose_bytes;
                wf_n = wf_sum = wf_over = 0;
            } else if (st != was) {
                for (int k = 0; k < TM_N; k++) wtm[k] = atomic_load(&tm_ns[k]);
                wbytes = pose_bytes, w_pt = atomic_load(&n_taken), w_pr = atomic_load(&n_rx_nokey), en_st_counts(&w_st, &w_sr);
            }
        }
        if (st != was && st >= 0 && w == FLIP_PACK && was >= 0 && wns) {
            double sec = (double)(now - wns) / 1e9;
            rt_log("coop: test: flip: pack window %s ended: %.1f KB/s of poses sent, %.1f KB/s as the old format, over %.1f s", was ? "on" : "off", (double)(pose_bytes - wb) / 1024.0 / sec, (double)(pose_bytes_old - wo) / 1024.0 / sec, sec);
        }
        if (st != was && st >= 0) wb = pose_bytes, wo = pose_bytes_old, wns = now;
        if (st != was && st >= 0) rt_log("coop: test: flip: %s %s at %.1f s (session clock)", w == FLIP_PREPUSH ? "prepush" : w == FLIP_SCALE ? "scale" : w == FLIP_MODELROOT ? "modelroot" : w == FLIP_PICKPLACE ? "pickplace" : w == FLIP_PACK ? "pack" : w == FLIP_RAGT ? "ragt" : w == FLIP_PICKHYST ? "pickhyst" : w == FLIP_RESUME ? "resume" : w == FLIP_SPAN ? "span" : w == FLIP_HOEASE ? "hoease" : w == FLIP_POSEALL ? "poseall" : w == FLIP_BUDGET ? "budget" : w == FLIP_HOLD ? "hold" : w == FLIP_STPACK ? "state" : w == FLIP_ARMS ? "arms" : w == FLIP_RANGE ? "range" : w == FLIP_KEYACK ? "keyack" : w == FLIP_PLACE ? "place" : w == FLIP_TAKESTATE ? "takestate" : "ease", st ? "on" : "off", coop_sess_frame_ns() / 1e9);
        was = st;
    }
    uint64_t tm_s0 = plat_now_ns();
    plat_mutex_lock(&pose_lk);
    for (int i = 0; pose_init && i < POSE_SLOTS; i++)
        if (slots[i].cell >= 0 && slots[i].out_new) {
            PoseSlot *s = &slots[i];
            static MPose out;
            s->out_new = 0;
            int np = (s->wire_len + POSE_PART - 1) / POSE_PART, kb = s->wire_key == 2 ? POSE_UNKEPT_PART : s->wire_key ? POSE_KEY_PART : 0;
            {   // (test: TOTK_COOP_EN_TEST_KEYDROP=<n>: every n-th key pose is not sent, as a lost one: the copy refuses
                // the poses told against it until the next key, pose_decode)
                static int kd = -1;
                static uint32_t nkeys;
                if (kd < 0) { const char *e = cfg_get("TOTK_COOP_EN_TEST_KEYDROP"); kd = e ? atoi(e) : 0; }
                if (kd >= 2 && s->wire_key == 1 && ++nkeys % (uint32_t)kd == 0) { atomic_fetch_add(&n_tx_keydrop, 1); np = 0; }
            }
            for (int k = 0; k < np; k++) {
                int off = k * POSE_PART, pl = s->wire_len - off < POSE_PART ? s->wire_len - off : POSE_PART;
                memset(&out, 0, offsetof(MPose, d));
                // (stamped now, at the phase 0 after its model phase: a state stamped at a phase 0 holds the place the
                // calc before it left, so the pose of that calc goes with this stamp; stamped at its own frame's phase 0,
                // the copy's pose stood one frame ahead of its root, best matched 50 ms back against the root's 70 ms
                // [seen: the Sandworm repro, 2026-11-21])
                out.key = part_key(s->out_id, kb + k), out.ns = (int64_t)coop_sess_frame_ns(), out.id = s->out_id, out.seq = s->out_seq, out.len = s->wire_len;
                if (k == 0 && pose_test() && rag_full(atomic_load_explicit(&en_map[s->cell & 4095].actor, memory_order_relaxed)) && atomic_fetch_add(&csum_said, 1) < 6000) {
                    int ol = pose_len_of(s->out);
                    rt_log("coop: en: pose: csum: sent %016llx seq %u ns %lld frame %u csum %08x len %d (by en_pose_precalc, the one sender)", (unsigned long long)s->out_id.a, s->out_seq, (long long)out.ns, coop_sess_frame_no(), ol ? pose_csum(s->out, ol) : 0, ol);
                }
                out.off = (uint16_t)off, out.plen = (uint16_t)pl, out.part = (uint8_t)k, out.nparts = (uint8_t)np;
                memcpy(out.d, s->wire + off, (size_t)pl);
                coop_ctr_send(0, ENM_POSE, 0, &out, (int)offsetof(MPose, d) + pl);
                pose_bytes += (uint64_t)offsetof(MPose, d) + (uint64_t)pl;
            }
            {   // (this enemy's bytes a pose, for the pick's budget)
                float b = (float)(s->wire_len + np * (int)offsetof(MPose, d));
                float *e = &pose_est_b[s->cell & 4095];
                *e = *e > 0 ? *e * 0.8f + b * 0.2f : b;
                pose_sent_b[s->cell & 4095] += (uint32_t)b;
            }
            {   // (what the old format would have sent for the same pose: its parts and their headers)
                int op = (s->out_len + POSE_PART - 1) / POSE_PART;
                pose_bytes_old += (uint64_t)s->out_len + (uint64_t)op * offsetof(MPose, d);
            }
            atomic_fetch_add(&n_sent, 1);
        }
    uint64_t tm_s1 = plat_now_ns();
    atomic_fetch_add(&tm_ns[TM_SEND], tm_s1 - tm_s0);
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->owner == me || !e->owner || e->cell < 0 || e->life == EN_UNSYNCED) continue;
        uint8_t rag = en_map[e->cell].show_rag;
        if (!rag && !pose_stream_in(&en_map[e->cell])) continue;
        int id = en_peer_id(e->owner);
        static uint8_t wire[POSE_MAX], whole[POSE_MAX], kwhole[POSE_MAX];
        static PoseKey knew;
        uint64_t age = 0, kage = 0;
        uint32_t seq = 0, kseq = 0;
        int64_t pt = 0, kpt = 0;
        uint16_t wl = 0;
        if (!id) continue;
        int rc = e->cell & 4095;
        // (its key pose first, under its own keys: kept when it is not one held, so the pose after it, read next, can be
        // told against it; put in the ring after that pose, when it is the newer)
        int klen = 0;
        if (pose_gather(id, e->id, POSE_KEY_PART, wire, &kseq, &kpt, &wl, &kage, 2000000000ull) == 1 && (wire[1] & (PK_FLAG >> 8)) && wl > 58 && (wire[58] & PK_KEY)) {
            uint16_t kid = 0;
            memcpy(&kid, wire + 59, 2);
            PoseSlot *s = slot_of(e->cell, 1);
            int held = 0;
            for (int j = 0; s && j < KEY_HELD; j++) if (s->rx_key[j].used && s->rx_key[j].peer == id && s->rx_key[j].id == kid) held = 1;
            if (s && !held && !(wire[58] & PK_UNKEPT)) {
                knew.used = 0;
                klen = pose_decode(wire, wl, kwhole, sizeof kwhole, NULL, 0, id, &knew);
                if (klen > 0 && knew.used) {
                    memmove(&s->rx_key[1], &s->rx_key[0], sizeof s->rx_key[0] * (KEY_HELD - 1)), s->rx_key[0] = knew, atomic_fetch_add(&n_rx_keys, 1);
                    // (the refused pose's own key, late: it may decode now; another key does not help it, and trying it
                    // again counted it twice, build/pack-keydrop2)
                    if (s->rx_refused && s->rx_refused_key == knew.id) s->rx_refused = 0;
                } else klen = 0, atomic_fetch_add(&n_rx_bad, 1);
            }
        }
        int got = pose_gather(id, e->id, 0, wire, &seq, &pt, &wl, &age, 300000000ull);
        if (got == -1) atomic_fetch_add(&n_rx_old, 1), atomic_fetch_add(&rx_cnt[rc][RX_OLD], 1);
        if (got == 0) atomic_fetch_add(&rx_cnt[rc][RX_NONE], 1);
        if (got == -2) atomic_fetch_add(&n_rx_parts, 1), atomic_fetch_add(&rx_cnt[rc][RX_PARTS], 1);
        PoseSlot *s = got == 1 || klen > 0 ? slot_of(e->cell, 1) : NULL;
        if ((got == 1 || klen > 0) && !s) { atomic_fetch_add(&n_rx_noslot, 1); continue; }
        uint16_t total = 0;
        // (the same pose again, before it is decoded: the slot holds a pose about two frames, so a refusal decoded every
        // frame was counted about twice a pose, build/pack-keydrop)
        if (got == 1 && s->in_n && s->in_seq == seq) atomic_fetch_add(&n_rx_same, 1), atomic_fetch_add(&rx_cnt[rc][RX_SAME], 1), got = 0;
        if (got == 1 && s->rx_refused == seq) got = 0;   // (refused already: its key has not come since)
        if (got == 1) {
            if (wire[1] & (PK_FLAG >> 8)) {   // (the new format, told against a key this copy holds: pose_encode)
                int dl = pose_decode(wire, wl, whole, sizeof whole, s->rx_key, KEY_HELD, id, NULL);
                if (dl == -1) {
                    atomic_fetch_add(&n_rx_nokey, 1), s->rx_refused = seq, memcpy(&s->rx_refused_key, wire + 59, 2);
                    static _Atomic uint32_t said;
                    if (atomic_fetch_add(&said, 1) < 300) {   // (each refused pose: the key it named, the keys held, how new the stream is here)
                        char held[80];
                        int at = 0;
                        held[0] = 0;
                        for (int j = 0; j < KEY_HELD && at < (int)sizeof held - 24; j++)
                            if (s->rx_key[j].used) at += snprintf(held + at, sizeof held - (size_t)at, " %04x%s", s->rx_key[j].id, s->rx_key[j].peer == id ? "" : "(another player's)");
                        rt_log("coop: en: pose: wire: %s (copy, cell %d) pose %u refused: it names key %04x, held:%s; %d poses taken in this slot, its newest %.0f ms ago; this message %.0f ms old",
                               e->name, e->cell, seq, s->rx_refused_key, at ? held : " none", s->in_n, s->in_n ? (double)(now - s->in_last) / 1e6 : -1.0, (double)age / 1e6);
                    }
                }
                else if (dl <= 0) atomic_fetch_add(&n_rx_bad, 1);
                total = dl > 0 ? (uint16_t)dl : 0;
            } else memcpy(whole, wire, wl), total = wl;
        }
        if (total && pose_whole(whole, total)) {
            int w = s->in_n % POSE_RING;
            memcpy(s->in[w], whole, total), s->in_t[w] = pt, s->in_ns[w] = s->in_last = now, s->in_seq = seq;
            s->in_n++;
            if (pose_test() && rag && atomic_fetch_add(&csum_said, 1) < 6000) {
                int ol = pose_len_of(whole);
                rt_log("coop: en: pose: csum: taken %016llx seq %u ns %lld frame %u csum %08x len %d into %d", (unsigned long long)e->id.a, seq, (long long)pt, coop_sess_frame_no(), ol ? pose_csum(whole, ol) : 0, ol, w % POSE_RING);
            }
            atomic_fetch_add(&n_taken, 1), atomic_fetch_add(&rx_cnt[rc][RX_TAKEN], 1);
        }
        if (klen > 0 && kage <= 300000000ull && pose_whole(kwhole, (uint16_t)klen)) {   // (the key pose itself, when newer than every pose held)
            int newer = 1, n = s->in_n < POSE_RING ? s->in_n : POSE_RING;
            for (int k = 0; k < n; k++) if (s->in_t[k] >= kpt) newer = 0;
            if (newer) {
                int w = s->in_n % POSE_RING;
                memcpy(s->in[w], kwhole, (size_t)klen), s->in_t[w] = kpt, s->in_ns[w] = s->in_last = now;
                s->in_n++;
                atomic_fetch_add(&n_taken, 1), atomic_fetch_add(&n_rx_keyput, 1), atomic_fetch_add(&rx_cnt[rc][RX_TAKEN], 1);
            }
        }
        {   // (an unkept key pose, under its own part keys: a pose only, put in the ring when newer than every pose held)
            static uint8_t uwire[POSE_MAX], uwhole[POSE_MAX];
            uint32_t useq = 0;
            int64_t upt = 0;
            uint16_t uwl = 0;
            uint64_t uage = 0;
            if (pose_gather(id, e->id, POSE_UNKEPT_PART, uwire, &useq, &upt, &uwl, &uage, 300000000ull) == 1 && (uwire[1] & (PK_FLAG >> 8)) && uwl > 58
                && (uwire[58] & PK_KEY) && (uwire[58] & PK_UNKEPT)) {
                PoseSlot *us = s ? s : slot_of(e->cell, 1);
                int n = us ? (us->in_n < POSE_RING ? us->in_n : POSE_RING) : 0, newer = us != NULL;
                for (int k = 0; k < n; k++) if (us->in_t[k] >= upt) newer = 0;
                int ul = newer ? pose_decode(uwire, uwl, uwhole, sizeof uwhole, NULL, 0, id, NULL) : 0;
                if (ul > 0 && pose_whole(uwhole, (uint16_t)ul)) {
                    int w = us->in_n % POSE_RING;
                    memcpy(us->in[w], uwhole, (size_t)ul), us->in_t[w] = upt, us->in_ns[w] = us->in_last = now, us->in_seq = useq;
                    us->in_n++;
                    atomic_fetch_add(&n_taken, 1), atomic_fetch_add(&n_rx_unkept, 1), atomic_fetch_add(&rx_cnt[rc][RX_TAKEN], 1);
                } else if (newer && ul <= 0) atomic_fetch_add(&n_rx_bad, 1);
            }
        }
    }
    kack_poll(me);
    if (!(coop_sess_frame_no() & 1)) kack_send(me);
    plat_mutex_unlock(&pose_lk);
    atomic_fetch_add(&tm_ns[TM_RECV], plat_now_ns() - tm_s1);
    {   // (TOTK_COOP_DEBUG=1: once a second, the frames and the stream's own work by part, thread time a frame, so a play's
        // slow seconds split into the stream's share and the rest: in the tester's Moblin play both games fell to 18 to 20
        // fps at seven deaths, with seven ragdolls streamed, and nothing logged split it, build/sessions/20261122-192216)
        static uint64_t sec_at, sec_fr0, sec_tm[TM_N];
        uint64_t pc = plat_now_ns();
        uint32_t fno = coop_sess_frame_no();
        if (coop_debug() && pc - sec_at >= 1000000000ull) {
            if (sec_at && fno > sec_fr0) {
                char tl[300];
                int tlen = 0;
                for (int k = 0; k < TM_N; k++) {
                    uint64_t v = atomic_load(&tm_ns[k]);
                    tlen += snprintf(tl + tlen, sizeof tl - (size_t)tlen, "%s %s %.3f", k ? "," : "", tm_name[k], (double)(v - sec_tm[k]) / 1e6 / (double)(fno - sec_fr0));
                }
                rt_log("coop: en: pose: work: %u frames in %.2f s; the stream's work, ms of thread time a frame:%s; %u ragdoll (or streamed) poses sent so far, %u put",
                       (unsigned)(fno - sec_fr0), (double)(pc - sec_at) / 1e9, tl, atomic_load(&n_sent), atomic_load(&n_put));
            }
            for (int k = 0; k < TM_N; k++) sec_tm[k] = atomic_load(&tm_ns[k]);
            sec_at = pc, sec_fr0 = fno;
        }
    }
    static uint64_t said_ns, bytes_was, old_was;
    if (now - said_ns > 5000000000ull && (atomic_load(&n_sent) || atomic_load(&n_taken) || atomic_load(&n_lk_sent) || atomic_load(&n_lk_put) || atomic_load(&n_trk_cleared))) {
        double span = said_ns ? (double)(now - said_ns) / 1e9 : 5.0;
        said_ns = now;
        rt_log("coop: en: pose: %u ragdoll (or streamed) poses sent, %u taken, %u put on copies, %u not put (another number of bones); %u states with looks sent, %u looks put on copies (%u at the phase's own push), %u copy tracker runs with untouched bodies let track; %.1f KB/s of poses sent in the last %.0f s; %llu streamed puts before the phase's own push, %llu after it (the phase made none); not sent for want of a slot %llu; not taken: older than 0.3 s %llu, parts of two poses %llu, no slot %llu, the same pose again %llu",
               atomic_load(&n_sent), atomic_load(&n_taken), atomic_load(&n_put), atomic_load(&n_miss), atomic_load(&n_lk_sent), atomic_load(&n_lk_put), atomic_load(&n_lk_pre), atomic_load(&n_trk_cleared), (double)(pose_bytes - bytes_was) / 1024.0 / span, span,
               (unsigned long long)atomic_load(&n_prepush), (unsigned long long)atomic_load(&n_prepush_missed), (unsigned long long)atomic_load(&n_tx_noslot),
               (unsigned long long)atomic_load(&n_rx_old), (unsigned long long)atomic_load(&n_rx_parts), (unsigned long long)atomic_load(&n_rx_noslot), (unsigned long long)atomic_load(&n_rx_same));
        rt_log("coop: en: bonebody: bone-bound WarpMode 0 bodies of shown copies seen %u; of them carried by the warp and given their bone's target %u, put there %u", atomic_load(&bb_n[0]), atomic_load(&bb_n[1]), atomic_load(&bb_n[2]));
        rt_log("coop: en: track: the trackers' calls %u, in a copy's phase %u; their bodies %u, %u with the skip flag, %u of those untouched and marked; of those flagged, %u of the 0x10 kind, %u with +0x68 bit 11",
               atomic_load(&trk_n[0]), atomic_load(&trk_n[1]), atomic_load(&trk_n[2]), atomic_load(&trk_n[3]), atomic_load(&trk_n[4]), atomic_load(&trk_n[5]), atomic_load(&trk_n[6]));
        {   // (the wire: the old format's bytes for the same poses; keys and others, their bones, what the others sent)
            uint64_t nk = atomic_exchange(&n_pk_key, 0), nd = atomic_exchange(&n_pk_delta, 0), nbn = atomic_exchange(&n_pk_bones, 0), nr = atomic_exchange(&n_pk_rot, 0),
                     nt = atomic_exchange(&n_pk_tr, 0), nbits = atomic_exchange(&n_pk_bits, 0);
            rt_log("coop: en: pose: wire: %.1f KB/s sent, %.1f KB/s as the old format would have sent the same poses, in the last %.0f s; %llu key poses (rotation bits %.1f on average), %llu others, their bones %llu, of them rotations sent %llu, translations sent %llu; taken: keys kept %llu, key poses put in the ring %llu, poses refused for want of their key %llu, poses not decoded %llu; key poses dropped by the test %llu; told against an older key %llu, told against the newest as no kept key was held by all %llu, the copies' answers %.1f KB/s; keys as a new stream waited %llu, unkept keys taken %llu; streamed puts run on past the newest pose %llu",
                   (double)(pose_bytes - bytes_was) / 1024.0 / span, (double)(pose_bytes_old - old_was) / 1024.0 / span, span, (unsigned long long)nk, nk ? (double)nbits / (double)nk : 0.0,
                   (unsigned long long)nd, (unsigned long long)nbn, (unsigned long long)nr, (unsigned long long)nt,
                   (unsigned long long)atomic_load(&n_rx_keys), (unsigned long long)atomic_load(&n_rx_keyput), (unsigned long long)atomic_load(&n_rx_nokey), (unsigned long long)atomic_load(&n_rx_bad), (unsigned long long)atomic_load(&n_tx_keydrop),
                   (unsigned long long)atomic_load(&n_tx_older), (unsigned long long)atomic_load(&n_kack_none), (double)atomic_exchange(&kack_bytes, 0) / 1024.0 / span,
                   (unsigned long long)atomic_load(&n_tx_waited), (unsigned long long)atomic_load(&n_rx_unkept), (unsigned long long)atomic_load(&n_runon));
        }
        bytes_was = pose_bytes, old_was = pose_bytes_old;
    }
}

// A copy's bone modifier's requests, applied after its model phase (PLAN.md "The hand play's shared causes", cause A: the
// Molduga). Its sand unit, let run on the copy (coop_enemy_copy.c "Values its owner's AI sets"), makes its bone request
// as its owner's does, yet the survey's Sandworm run drew the copy's bones 8 m above its owner's: the requests are
// applied only from the calc's full body, by the physics pre-update from animation main+0x34aa60 -> main+0x434fb0 ->
// main+0x450564 -> main+0x450d8c, which walks the bone modifier M's list (M = [[[[comps+0x50]+0x20]+0x158]+0x148], the
// first node [M+0x50], its record [node+0x10], the count [M+0x58]) and calls main+0x295d83c(M, rec), which writes the
// request's matrix (rec+0x34) over bone rec+0x2c by main+0x4bdfb0 [read: research enemy/moves Molduga.md round 3], and a
// copy runs the reduced body or the 0xc4 pause masks, where none of it is reached [inferred]. So for a copy whose kind
// has such a unit, after its model phase each record is applied by main+0x295d83c and the model pushed, as a ragdoll
// pose is put. A record that multiplies (rec+0x68 = 1) is applied only in a frame its animation updated (its G+0xd8
// count moved), so it is never applied twice over one pose. The first node only (the Molduga's list holds one; a longer
// list is logged and its others not applied: the node's next link is not read). The order against the bone-tracking
// parts and attack sensors that read the bones is not read.
// OFF by default (TOTK_COOP_EN_BONE_REQ=1 turns it on): in the survey's Sandworm run with it on, the requests were applied
// about once a frame and the copy's sand offset was its owner's, yet its bones stood 8 m above its owner's in most
// seconds of the record (115 s held), once matching; why the write does not hold to the draw is not read.
static int bm_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_BONE_REQ"); on = e && *e == '1'; }
    return on;
}
static void bm_apply(Cpu *c, uint64_t actor, EnCell *m) {
    if (!bm_on()) return;
    uint64_t M = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(en_comps(actor) + 0x50) + 0x20) + 0x158) + 0x148);
    uint32_t n = 0;
    if (!M || !coop_rd(M + 0x58, &n, 4) || !n) return;
    uint64_t node = coop_rd_ptr(M + 0x50), rec = node ? coop_rd_ptr(node + 0x10) : 0;
    uint8_t space = 0;
    if (!rec || !coop_rd(rec + 0x68, &space, 1)) return;
    uint64_t g = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(en_comps(actor) + 0x40) + 0x18) + 0x18), d8 = 0;
    if (space == 1) {
        if (!g || !coop_rd(g + 0xd8, &d8, 8) || d8 == m->bm_d8) return;
        m->bm_d8 = d8;
    }
    coop_guest_call(c, MOD_MAIN_BASE + 0x295d83c, M, rec, 0, 0);
    uint64_t model = enemy_model(actor);
    if (model) ST8(model + 0x240, LD8(model + 0x240) | 1), coop_guest_call(c, MOD_MAIN_BASE + 0x24cc30, model, 0, 0, 0);
    atomic_fetch_add_explicit(&m->bm_applied, 1, memory_order_relaxed);
    static _Atomic int said;
    if (n > 1 && atomic_fetch_add(&said, 1) < 10) rt_log("coop: en: unit: the copy %llx's bone modifier holds %u requests: the first applied, the others not", (unsigned long long)actor, n);
}
// ---- A bone a request moves (the Molduga, cause A; research enemy/moves Molduga.md round 4). The bone modifier's
// requests are written into the physics side's pose [M+0x10], and the game's own route to the model is its pose binder
// X = [[CS+0x158]+0x150]: pull the animation's pose into it (main+0x47b1c0), apply the requests, push it back into the
// model's bone records (main+0x289620), all inside the calc's full body, which a copy's reduced body never reaches; the
// model phase's main+0x24cc30 then makes the finals from the model's records [read]. So applying the request on the copy
// (bm_apply) changed only the physics pose, and the copy drew its clip's pose 8 m high. What is drawn is the record, so
// the owner's own record of the bone the request moves (the body record of the request's pose bone: req_body_record) is
// stated as its model phase left it, and the copy's game writes it over its copy's record of that bone after its model
// phase and pushes the model, as a ragdoll's pose is put (coop_enemy_bones_put). The owner's ~70 ms old, as the
// copy's root is. Floats 8 to 23 of the 0x60-byte record (its rotation columns and translation, as the put writes them).
// ON by default (TOTK_COOP_EN_BONE_REC=0 turns it off), since b3dd753b's Sandworm repro: the drawn pose from p50 8.01 and
// p95 8.76 m to p50 0.11 and p95 1.19 m, still over the 0.15 m gate. Before: in the survey's Sandworm run (GPU-contended, 2026-11-20) the record was put
// about once a frame and drawn-pose still failed at 9.8 m; what the binder's push writes into the record, and where the
// sand offset lives in what is drawn, is not read. Round 5 of that read: the run had written body record rec+0x2c, a
// pose-skeleton bone number, so another bone; the 8 m is in Skl_Root's local translation (floats 20 to 22).
int en_bone_rec_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_BONE_REC"); on = !(e && *e == '0'); }
    return on;
}
// The request's bone (rec+0x2c) is a bone of the pose skeleton Q = [[M+0x10]+8], resolved by name, not a body record
// number: the pose bone maps to (unit, record) at [Q+0x10] + 4 * bone, the unit's skeleton [[[[Q+0x28]+0x28]+unit*8]]+0x110,
// as the looks map theirs (look_find) [read: research enemy/moves Molduga.md round 5]. For the Molduga the request is
// Skl_Root, body bone 3 under Root: read as the body's record number, an earlier try moved another bone (bone 0 agreed
// and the bones under Skl_Root stood 8 m off whatever was written). The body record found, or -1.
static int req_body_record(uint64_t actor, uint64_t sk, int16_t *pose_bone) {
    uint64_t M = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(en_comps(actor) + 0x50) + 0x20) + 0x158) + 0x148);
    uint32_t n = 0;
    if (!M || !coop_rd(M + 0x58, &n, 4) || !n) return -1;
    uint64_t node = coop_rd_ptr(M + 0x50), rec = node ? coop_rd_ptr(node + 0x10) : 0;
    uint64_t Q = coop_rd_ptr(coop_rd_ptr(M + 0x10) + 8), map = Q ? coop_rd_ptr(Q + 0x10) : 0, units = Q ? coop_rd_ptr(coop_rd_ptr(Q + 0x28) + 0x28) : 0;
    int16_t pb = -1, ub[2] = {-1, -1};
    int32_t qn = 0;
    uint16_t nbones = 0;
    if (!rec || !map || !units || !coop_rd(rec + 0x2c, &pb, 2) || !coop_rd(Q + 8, &qn, 4) || pb < 0 || pb >= qn || qn > 2048 ||
        !coop_rd(map + (uint64_t)pb * 4, ub, 4) || ub[0] < 0 || ub[0] > 15 || ub[1] < 0 || !coop_rd(sk + 0x48, &nbones, 2) || ub[1] >= nbones)
        return -1;
    uint64_t uo = coop_rd_ptr(coop_rd_ptr(units + (uint64_t)ub[0] * 8)), so = uo ? coop_rd_ptr(uo + 0x110) : 0;
    if (so != sk) return -1;   // (another unit's skeleton: not the body's)
    *pose_bone = pb;
    return ub[1];
}
int en_bone_req_read(uint64_t actor, float out[16]) {   // the body record of the request's bone, -1 none
    uint64_t sk = enemy_skeleton(actor), recs = sk ? coop_rd_ptr(sk + 0x18) : 0;
    int16_t pb = -1;
    int r = recs ? req_body_record(actor, sk, &pb) : -1;
    if (r < 0 || !coop_rd(recs + (uint64_t)r * 0x60 + 8 * 4, out, 16 * 4)) return -1;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) % 600 == 0 && atomic_load(&said) < 6000)
        rt_log("coop: en: unit: %llx (run here): its request's pose bone %d is body record %d, its translation %.2f %.2f %.2f", (unsigned long long)actor, pb, r, out[12], out[13], out[14]);
    return r;
}
// The copy writes the owner's record by body record number (the same model in both games), clears the record's first
// word's bits 24 to 27 as the game's push main+0x289620 does (their meaning is not read), and pushes the model
// [read: research enemy/moves Molduga.md R5.2]. Once a second it logs its own request's mapping and the bone modifier's
// gates on the copy (M+0x20 bit 0, S+0x158 bit 6, S+0x160 bit 5; R5.3): a gate that fails there is why the copy's game
// does not apply its own request, which would make this write unneeded.
static void bone_req_put(Cpu *c, uint64_t actor, EnCell *m) {
    if (!en_bone_rec_on()) return;
    int16_t bone = m->show_brn;
    uint64_t sk = enemy_skeleton(actor), recs = sk ? coop_rd_ptr(sk + 0x18) : 0, model = enemy_model(actor);
    uint16_t nb = 0;
    if (bone < 0 || !recs || !model || !coop_rd(sk + 0x48, &nb, 2) || bone >= nb) return;
    for (int k = 0; k < 16; k++) if (!isfinite(m->show_brv[k])) return;
    if (fabsf(m->show_brv[0]) + fabsf(m->show_brv[1]) + fabsf(m->show_brv[2]) < 0.5f) return;   // (no rotation column: a state never filled)
    uint64_t r = recs + (uint64_t)bone * 0x60;
    static _Atomic uint64_t said_ns;
    uint64_t now = plat_now_ns(), was = atomic_load_explicit(&said_ns, memory_order_relaxed);
    if (now - was > 1000000000ull && atomic_compare_exchange_strong(&said_ns, &was, now)) {
        uint64_t S = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(en_comps(actor) + 0x50) + 0x20) + 0x158), M = S ? coop_rd_ptr(S + 0x148) : 0;
        uint32_t m20 = 0, s158 = 0, s160 = 0;
        if (M) coop_rd(M + 0x20, &m20, 4);
        if (S) coop_rd(S + 0x158, &s158, 4), coop_rd(S + 0x160, &s160, 4);
        int16_t pb = -1;
        int own = req_body_record(actor, sk, &pb);
        float t[3] = {0};
        coop_rd(r + 20 * 4, t, sizeof t);
        rt_log("coop: en: unit: the copy %llx: its own request's pose bone %d is body record %d; the owner's record %d written, its translation %.2f %.2f %.2f over %.2f %.2f %.2f; gates M+0x20 bit0 %u, S+0x158 bit6 %u, S+0x160 bit5 %u",
               (unsigned long long)actor, pb, own, bone, m->show_brv[12], m->show_brv[13], m->show_brv[14], t[0], t[1], t[2], m20 & 1, (s158 >> 6) & 1, (s160 >> 5) & 1);
    }
    memcpy((void *)(uintptr_t)(r + 8 * 4), m->show_brv, 16 * 4);
    ST32(r, LD32(r) & 0xf0ffffffu);
    ST8(model + 0x240, LD8(model + 0x240) | 1), coop_guest_call(c, MOD_MAIN_BASE + 0x24cc30, model, 0, 0, 0);
    atomic_fetch_add_explicit(&m->bm_applied, 1, memory_order_relaxed);
}
// ---- An owner's looks, on its copies (the Hinox's upper-body twist: research enemy/gaps/R54, R56) ---------------------
// A copy runs its own look controllers (LookIK: a Hinox's Head, Waist and Eyeball, which its battle verb's start procs
// switch on) on its own target slots, which its owner's game does not state: in the Giant repro the copy's Spine_1 turned
// toward this game's own Link up to its 30-degree limit whoever owned it, the other game's never, and the hand and head
// were 3.4 to 3.9 m apart at p95 (R53, R54). So the owner's game sends what its looks left on the bones they turn, and
// the copy's game writes that over its own after its model phase: whatever its own looks aimed at, it shows its owner's.
// The bones [read: R56 1]: the look set S = [[[[actor+0x228]+0x50]+0x20]+0x158] lists its controllers ([S+8] of them
// at [S+0x10], each C = [entry+0x10]); a controller's solvers K = [[[C+0x68]+k*8]] ([C+0x60]); a solver's driven bones,
// [K+0xb8] entries of 0x48 bytes at [K+0xc0], each with its pose bone at +0x34; the pose skeleton Q = [[K+0x18]+8] maps a
// pose bone to (unit, record) at [Q+0x10] + 4 * bone, and the unit's skeleton is [[[[Q+0x28]+0x28]+unit*8]]+0x110]:
// only the body skeleton's records (enemy_skeleton) are taken. Found once per actor (again each second until found).
// When [read: R56 2]: the looks write the pose inside the model phase, main+0x245030 (0x34526c -> ... -> 0x485f34), and
// the phase then turns the pose into the records (0x289620) and those into the final matrices (0x24cc30): read after
// the phase, a record holds the clip's pose times the look. The owner sends the records' rotations (EnState lkq) each
// state; the copy blends its two states at its T and writes the rotations at the entry of its phase's own push, so the
// bodies tracking its bones follow them (look_pre_on); after the phase, with a push of its own, only when the phase made
// none (not over a ragdoll's pose, which carries these bones already).
// TOTK_COOP_EN_LOOK=0 turns it off in both roles. [guess: that the two games' look bones are found in the same order;
// the copy writes by record number, and the owner's numbers are checked against its own skeleton's size]
static int look_off(void) {
    static int v = -1;
    if (v < 0) { const char *e = cfg_get("TOTK_COOP_EN_LOOK"); v = e && *e == '0'; }
    return v;
}
typedef struct { uint64_t actor; uint32_t tried; int n; uint8_t b[EN_LK_N]; } LookBones;
static LookBones lk_bones[4096];   // (per cell: the owner's own actor's look bones)
static struct { uint64_t ns; int n; uint8_t b[EN_LK_N]; int16_t q[EN_LK_N][4]; } lk_out[4096];   // (owner: after its phase)
static struct { uint64_t ns; int n; uint8_t b[EN_LK_N]; float q[EN_LK_N][4]; } lk_in[4096];      // (copy: its owner's at T)
static PlatMutex lk_lk = PLAT_MUTEX_INIT;

static int look_find(uint64_t a, uint8_t out[EN_LK_N]) {   // the body skeleton's records the actor's looks turn; 0 none
    uint64_t sk = enemy_skeleton(a), S = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x50) + 0x20) + 0x158), arr;
    int32_t nc = 0;
    uint16_t nbones = 0;
    int n = 0;
    if (!sk || !S || !coop_rd(sk + 0x48, &nbones, 2) || !coop_rd(S + 8, &nc, 4) || nc <= 0 || nc > 16 || !(arr = coop_rd_ptr(S + 0x10))) return 0;
    for (int i = 0; i < nc; i++) {
        uint64_t C = coop_rd_ptr(coop_rd_ptr(arr + (uint64_t)i * 8) + 0x10), karr = C ? coop_rd_ptr(C + 0x68) : 0;
        int32_t nk = 0;
        if (!karr || !coop_rd(C + 0x60, &nk, 4) || nk <= 0 || nk > 8) continue;
        for (int k = 0; k < nk; k++) {
            uint64_t K = coop_rd_ptr(coop_rd_ptr(karr + (uint64_t)k * 8)), ents = K ? coop_rd_ptr(K + 0xc0) : 0, pose = K ? coop_rd_ptr(K + 0x18) : 0;
            uint64_t Q = pose ? coop_rd_ptr(pose + 8) : 0, map = Q ? coop_rd_ptr(Q + 0x10) : 0, units = Q ? coop_rd_ptr(coop_rd_ptr(Q + 0x28) + 0x28) : 0;
            int32_t nb = 0, qn = 0;
            if (!ents || !map || !units || !coop_rd(K + 0xb8, &nb, 4) || nb <= 0 || nb > 16 || !coop_rd(Q + 8, &qn, 4) || qn <= 0 || qn > 2048) continue;
            for (int j = 0; j < nb; j++) {
                int16_t pb = -1, ub[2] = {-1, -1};
                if (!coop_rd(ents + (uint64_t)j * 0x48 + 0x34, &pb, 2) || pb < 0 || pb >= qn || !coop_rd(map + (uint64_t)pb * 4, ub, 4) || ub[0] < 0 || ub[0] > 15 || ub[1] < 0) continue;
                uint64_t uo = coop_rd_ptr(coop_rd_ptr(units + (uint64_t)ub[0] * 8)), so = uo ? coop_rd_ptr(uo + 0x110) : 0;
                if (so != sk || ub[1] >= nbones || ub[1] > 255) continue;   // (another unit's skeleton: not the body's)
                int dup = 0;
                for (int x = 0; x < n; x++) dup |= out[x] == (uint8_t)ub[1];
                if (!dup && n < EN_LK_N) out[n++] = (uint8_t)ub[1];
            }
        }
    }
    return n;
}
static void look_read(uint64_t a, EnCell *m) {   // (owner, after its phase) its look bones' rotations kept to state
    int cell = (int)(m - en_map);
    LookBones *L = &lk_bones[cell & 4095];
    uint32_t fr = coop_sess_frame_no();
    if (L->actor != a) memset(L, 0, sizeof *L), L->actor = a;
    if (!L->n && (!L->tried || fr - L->tried > 60)) {
        L->tried = fr | 1, L->n = look_find(a, L->b);
        static _Atomic int said;
        char nm[48];
        if (L->n && atomic_fetch_add(&said, 1) < 24)
            rt_log("coop: en: look: %s %llx (run here): %d bones its looks turn, records %d %d %d %d %d %d", coop_actor_name(a, nm, sizeof nm), (unsigned long long)a, L->n,
                   L->b[0], L->n > 1 ? L->b[1] : -1, L->n > 2 ? L->b[2] : -1, L->n > 3 ? L->b[3] : -1, L->n > 4 ? L->b[4] : -1, L->n > 5 ? L->b[5] : -1);
    }
    uint64_t sk = L->n ? enemy_skeleton(a) : 0, recs = sk ? coop_rd_ptr(sk + 0x18) : 0;
    if (!recs) return;
    int16_t q16v[EN_LK_N][4];
    for (int j = 0; j < L->n; j++) {
        float f[24], q[4];
        if (!coop_rd(recs + (uint64_t)L->b[j] * 0x60, f, sizeof f)) return;
        float R[9] = {f[8], f[12], f[16], f[9], f[13], f[17], f[10], f[14], f[18]};
        mat_quat(R, q);
        float len = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        if (!(len > 0.5f && len < 2.f)) return;
        for (int k = 0; k < 4; k++) q16v[j][k] = q16(q[k] / len, 32767.0f);
    }
    plat_mutex_lock(&lk_lk);
    lk_out[cell & 4095].ns = plat_now_ns(), lk_out[cell & 4095].n = L->n;
    memcpy(lk_out[cell & 4095].b, L->b, sizeof L->b), memcpy(lk_out[cell & 4095].q, q16v, sizeof q16v);
    plat_mutex_unlock(&lk_lk);
}
// (the owner's state) its looks' bones as its last phase left them, within 0.2 s; the count, 0 none
int coop_enemy_look_get(int cell, uint8_t b[EN_LK_N], int16_t q[EN_LK_N][4]) {
    int n = 0;
    if (look_off() || cell < 0) return 0;
    plat_mutex_lock(&lk_lk);
    if (lk_out[cell & 4095].n && plat_now_ns() - lk_out[cell & 4095].ns < 200000000ull)
        n = lk_out[cell & 4095].n, memcpy(b, lk_out[cell & 4095].b, EN_LK_N), memcpy(q, lk_out[cell & 4095].q, sizeof(int16_t) * EN_LK_N * 4);
    plat_mutex_unlock(&lk_lk);
    if (n) atomic_fetch_add(&n_lk_sent, 1);
    return n;
}
// (the copy, at its T) its owner's looks, the two states blended where both state the same bones
void coop_enemy_look_set(int cell, const EnState *a, const EnState *b, float f) {
    if (look_off() || cell < 0 || !a) return;
    int n = a->lkn <= EN_LK_N ? a->lkn : 0;
    int both = b && b->lkn == a->lkn && !memcmp(a->lkb, b->lkb, (size_t)n);
    float q[EN_LK_N][4];
    if (!(f >= 0)) f = 0;
    if (f > 1) f = 1;
    for (int j = 0; j < n; j++) {
        float qa[4], qb[4];
        for (int k = 0; k < 4; k++) qa[k] = a->lkq[j][k] / 32767.0f, qb[k] = both ? b->lkq[j][k] / 32767.0f : qa[k];
        qblend(qa, qb, both ? f : 0, q[j]);
    }
    plat_mutex_lock(&lk_lk);
    lk_in[cell & 4095].n = n, lk_in[cell & 4095].ns = plat_now_ns();
    memcpy(lk_in[cell & 4095].b, a->lkb, EN_LK_N), memcpy(lk_in[cell & 4095].q, q, sizeof q);
    plat_mutex_unlock(&lk_lk);
}
// (the copy, after its phase) its owner's looks written over its own; 1 done
// (the owner's look rotations written into the copy's records, no push; 0 nothing written)
static int look_write(uint64_t a, EnCell *m) {
    int cell = (int)(m - en_map), n = 0;
    uint8_t b[EN_LK_N];
    float q[EN_LK_N][4];
    plat_mutex_lock(&lk_lk);
    if (lk_in[cell & 4095].n && plat_now_ns() - lk_in[cell & 4095].ns < 300000000ull)
        n = lk_in[cell & 4095].n, memcpy(b, lk_in[cell & 4095].b, sizeof b), memcpy(q, lk_in[cell & 4095].q, sizeof q);
    plat_mutex_unlock(&lk_lk);
    uint64_t sk = n ? enemy_skeleton(a) : 0, recs = sk ? coop_rd_ptr(sk + 0x18) : 0, model = enemy_model(a);
    uint16_t have = 0;
    if (!recs || !model || !coop_rd(sk + 0x48, &have, 2)) return 0;
    for (int j = 0; j < n; j++) {
        float len = sqrtf(q[j][0] * q[j][0] + q[j][1] * q[j][1] + q[j][2] * q[j][2] + q[j][3] * q[j][3]), R[9], u[4];
        if (b[j] >= have || !(len > 0.5f && len < 2.f)) continue;   // (another game's numbers: checked)
        for (int k = 0; k < 4; k++) u[k] = q[j][k] / len;
        quat_mat(u, R);
        float *rec = (float *)(uintptr_t)(recs + (uint64_t)b[j] * 0x60);
        for (int cl = 0; cl < 3; cl++) for (int k = 0; k < 3; k++) rec[8 + cl * 4 + k] = R[k * 3 + cl];
    }
    atomic_fetch_add(&n_lk_put, 1);
    return 1;
}
// (after the phase: written, then a push of its own; the way before look_pre_on, and its fallback)
static int look_put(Cpu *c, uint64_t a, EnCell *m) {
    uint64_t model = enemy_model(a);
    if (!model || !look_write(a, m)) return 0;
    ST8(model + 0x240, LD8(model + 0x240) | 1), coop_guest_call(c, MOD_MAIN_BASE + 0x24cc30, model, 0, 0, 0);
    return 1;
}
// The looks go in at the entry of the phase's own push (en_pose_push), as a streamed pose does: put after the phase,
// they were drawn, but the bodies tracking the bones after that push (main+0x29ac838, main+0x29ad5a4, R69 1 and 3)
// had taken the copy's own unturned pose. The fort Talus's LookIK turns Spine_1, which its fort body RigidBody_Fort
// rides: the owner's fort body turned 12 to 30 degrees against its root, every copy's under 2, and the lookouts and
// boards on it stood 2 to 4 m off (build/talus-on10, PLAN.md "talus-on10"). TOTK_COOP_EN_LOOK_PREPUSH=0 the old way.
static int look_pre_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = cfg_get("TOTK_COOP_EN_LOOK_PREPUSH"); v = !(e && *e == '0'); }
    return v;
}
static __thread struct { uint64_t actor, model; EnCell *m; int done; } lkp;
static _Atomic uint32_t lk_n[4096][3];   // (per cell, since its last motion line: the looks put at the push, after the phase, none fresh)
// (the copy's motion line, once a second: its looks' counts, then cleared)
void coop_enemy_look_counts(int cell, uint32_t out[3]) {
    for (int i = 0; i < 3; i++) out[i] = cell >= 0 ? atomic_exchange(&lk_n[cell & 4095][i], 0) : 0;
}   // (the copy whose phase this thread runs, its looks due at its push)

static int pose_fresh(EnCell *m, uint64_t now) {   // a pose of its owner's taken under 0.3 s ago
    plat_mutex_lock(&pose_lk);
    PoseSlot *s = pose_init ? slot_of((int)(m - en_map), 0) : NULL;
    int ok = s && s->in_n && now - s->in_last < 300000000ull;
    plat_mutex_unlock(&pose_lk);
    return ok;
}
// (test, TOTK_COOP_EN_TEST_POSE=1) Where a copy's drawn bones come from: per cell, this frame's entries into its model
// phase (all, and those this hook ran and put over), the last frame a pose or a record was put, and bone 5 from bone 0
// (world axes, coop_enemy_drawn's measure) right after that put. coop_check.c's once-a-second line carries them, to
// tell a put that something later in the frame undid from a put that did not happen.
typedef struct { uint32_t frame, calls, wrapped, put_frame; float put5[3]; } PhaseDiag;
static PhaseDiag phase_diag[4096];
static void diag_enter(EnCell *m) {
    if (!m || !pose_test()) return;
    PhaseDiag *d = &phase_diag[(m - en_map) & 4095];
    uint32_t fr = coop_sess_frame_no();
    if (d->frame != fr) d->frame = fr, d->calls = d->wrapped = 0;
    d->calls++;
}
static void diag_put(uint64_t actor, EnCell *m) {
    if (!m || !pose_test()) return;
    PhaseDiag *d = &phase_diag[(m - en_map) & 4095];
    d->wrapped++, d->put_frame = coop_sess_frame_no();
    if (!coop_enemy_bone_world(actor, 5, d->put5)) d->put5[0] = d->put5[1] = d->put5[2] = 0;
}
int coop_enemy_phase_diag(uint64_t a, uint32_t out[4], float put5[3], float r3[3]) {
    EnCell *m = a > 0x10000 ? en_cell_of(a) : NULL;
    if (!m || !pose_test()) return 0;
    const PhaseDiag *d = &phase_diag[(m - en_map) & 4095];
    out[0] = d->frame, out[1] = d->calls, out[2] = d->wrapped, out[3] = d->put_frame;
    memcpy(put5, d->put5, 12);
    uint64_t sk = enemy_skeleton(a), recs = sk ? coop_rd_ptr(sk + 0x18) : 0;
    uint16_t nb = 0;
    r3[0] = r3[1] = r3[2] = 0;
    if (recs && coop_rd(sk + 0x48, &nb, 2) && nb > 3) coop_rd(recs + 3 * 0x60 + 20 * 4, r3, 12);
    return 1;
}
// ---- Test: the actor method that copies the physics to the actor and rebuilds the pose (TOTK_COOP_EN_TEST_POSE=1) ------
// The question (PLAN.md "Stal heads and a Stal body's collapse" 2): on a streamed copy in its owner's ragdoll, one frame in
// two is drawn 1.3 to 4 m off its owner, the frames between within 0.1 m, with the put on every frame and one model phase
// a frame. main+0x2afa920, an actor method (its vtable slot at main+0x39465b0), calls main+0x257310 and then
// main+0x290b90 on [comps+0x50], which reads the ragdoll's bodies back into the pose (main+0x2752c8, skipped when the
// first ragdoll object's +0x10 has bit 11 or its +0x16 is 0xffff) and rebuilds it [read]. Does it run on exactly the bad
// frames, and does its rebuild move the copy's bones (from its own clip, or from its ragdoll's bodies)? So on a copy that
// is streamed (a pose put on it in the last 2 frames) it runs as the game runs it, and a line says per run (at most 600):
// the frame, the actor's +0x3fc & 0xc4 (the LOD pause mask), the copy's ragdoll state, its slot 0 clip and clock, the
// ragdoll object's skip bits, and how far bones 5, 20 and 40 moved in the call.
int en_pose_phys_hook(Cpu *c) {
    static __thread int deep;
    static _Atomic uint32_t n_all, n_enemy, n_copy, n_strm;
    static _Atomic uint64_t said_ns;
    uint64_t a = c->x[0];
    if (deep || !pose_test()) return 0;
    atomic_fetch_add(&n_all, 1);
    {   // (how often it runs, every 10 s: on any actor, on an enemy the sync knows, on a copy, on a streamed copy)
        uint64_t now = plat_now_ns(), was = atomic_load(&said_ns);
        if (now - was > 10000000000ull && atomic_compare_exchange_strong(&said_ns, &was, now))
            rt_log("coop: en: pose: test: phys: main+0x2afa920 ran %u times, %u on known enemies, %u on copies, %u on streamed copies", atomic_load(&n_all), atomic_load(&n_enemy), atomic_load(&n_copy), atomic_load(&n_strm));
    }
    EnCell *m = a > 0x10000 ? en_cell_of(a) : NULL;
    if (!m) return 0;
    atomic_fetch_add(&n_enemy, 1);
    if (atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY) return 0;
    atomic_fetch_add(&n_copy, 1);
    const typeof(put_dbg[0]) *d = &put_dbg[(m - en_map) & 4095];
    uint32_t fr = coop_sess_frame_no();
    if (!d->frame || fr - d->frame > 2) return 0;
    atomic_fetch_add(&n_strm, 1);
    static _Atomic int said;
    if (atomic_load(&said) >= 600) return 0;
    float before[3][3] = {{0}}, after[3][3] = {{0}};
    static const int bones[3] = {5, 20, 40};
    for (int k = 0; k < 3; k++) coop_enemy_bone_world(a, bones[k], before[k]);
    uint64_t comps = en_comps(a), rag = comps ? coop_rd_ptr(comps + 0x3e8) : 0, mc = comps ? coop_rd_ptr(comps + 0x50) : 0;
    int32_t rs = -1, cnt = 0;
    uint32_t w10 = 0, fl = 0;
    uint16_t h16 = 0;
    if (rag) coop_rd(rag + 0x20, &rs, 4);
    coop_rd(a + 0x3fc, &fl, 4);
    uint64_t obj = 0;
    if (mc && coop_rd(mc + 0xd0, &cnt, 4) && cnt >= 1) { uint64_t p = coop_rd_ptr(mc + 0xd8), q = p ? coop_rd_ptr(p) : 0; obj = q ? coop_rd_ptr(q) : 0; }
    if (obj) coop_rd(obj + 0x10, &w10, 4), coop_rd(obj + 0x16, &h16, 2);
    deep = 1, c->pc = MOD_MAIN_BASE + 0x2afa920;
    rt_dispatch(c);
    deep = 0;
    float mv = 0;
    for (int k = 0; k < 3; k++) {
        coop_enemy_bone_world(a, bones[k], after[k]);
        float dx = after[k][0] - before[k][0], dy = after[k][1] - before[k][1], dz = after[k][2] - before[k][2], dd = sqrtf(dx * dx + dy * dy + dz * dz);
        if (dd > mv) mv = dd;
    }
    char cmd[EN_SLOT_N][40];
    float clk[EN_SLOT_N];
    int ns = en_read_anim(a, cmd, clk);
    if (atomic_fetch_add(&said, 1) < 600)
        rt_log("coop: en: pose: test: phys: frame %u copy %llx: mask %02x, ragdoll state %d, slot 0 %s %.1f, readback object %llx +0x10 %08x (bit 11 %u) +0x16 %04x, its last put frame %u, bones moved %.3f m in the call",
               fr, (unsigned long long)a, fl & 0xc4, rs, ns > 0 ? cmd[0] : "-", ns > 0 ? clk[0] : -1.f, (unsigned long long)obj, w10, (w10 >> 11) & 1, h16, d->frame, mv);
    return 1;
}

// ---- The streamed pose as the copy's pose for everything (research enemy/gaps R69) ----------------------------------------
// Inside the model phase main+0x245030 its own push main+0x24cc30 (called at 0x245964, returning to 0x245968) builds the
// finals from the records, and after it the equipment pass (main+0x2837c0), the rigid bodies' bone tracking
// (main+0x29ac838, main+0x29ad5a4) and the sensors' (main+0x24fee0, or on a put copy the warp main+0x267504 ->
// main+0x2a4148) aim at those finals, each through main+0x469ba0 [read: R69 1 and 3]. Put after the phase, the stream
// was drawn but its blows, bodies and held weapon followed the copy's own clips: the stream's records go in at the
// entry of that push instead (TOTK_COOP_EN_POSE_PREPUSH=1), so everything after it in the phase follows the owner's pose
// in the same frame, and no second push is made. A phase that skips its push (no model, or R69 4's gate) leaves the
// put to the old way, after the phase, counted as missed.
static int prepush_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_POSE_PREPUSH"); on = e && *e == '1'; }
    return flip_which(NULL) == FLIP_PREPUSH ? coop_enemy_flip_state() : on;
}
// (the thread running a streamed copy's phase: the pose its push takes; the targets its trackers read after that push)
static __thread struct { uint64_t actor, model; const uint8_t *pa, *pb; float f; EnCell *m; int done; } pre;
#define TRK_N 48
static __thread struct { uint64_t model; int n; struct { uint64_t fin; float t[3]; } tg[TRK_N]; } trk;
// (trk_diag, per cell: the last frame its targets were judged, how many, and the largest gap between a target's bone at
// the tracker's read and as the phase left it, which is what is drawn; for the per-frame record, coop_enemy_pose_probe)
static void skel_traits_say(const char *who, uint64_t actor, uint64_t sk);
// (the entry of main+0x24cc30, the model's push) the streamed pose written into the records before the phase's own push
int en_pose_push(Cpu *c) {
    if (lkp.model && !lkp.done && c->x[0] == lkp.model && c->x[30] == MOD_MAIN_BASE + 0x245968) {
        uint8_t was = LD8(lkp.model + 0x240);
        lkp.done = look_write(lkp.actor, lkp.m) ? 1 : -1;   // (-1: nothing to write; the after-phase way is not tried again)
        // (the push builds the finals only for a model marked changed, bit 0 of model+0x240, as coop_enemy_bones_put
        // marks it for a streamed pose)
        if (lkp.done > 0) ST8(lkp.model + 0x240, was | 1);
        static _Atomic int said;
        if (lkp.done > 0 && atomic_fetch_add(&said, 1) < 8) {   // (once an actor or so: the model's mark and the controller set's warp bits at this push)
            uint64_t ctl = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(lkp.actor + 0x228) + 0x50) + 0x20);
            uint32_t f188 = 0;
            char nm[48];
            if (ctl) coop_rd(ctl + 0x188, &f188, 4);
            rt_log("coop: en: look: %s %llx (copy): its looks put at the phase's own push; the model was marked changed %d, its controller set's warp bits +0x188 & 3 = %u",
                   coop_actor_name(lkp.actor, nm, sizeof nm), (unsigned long long)lkp.actor, was & 1, f188 & 3);
        }
        return 0;   // (the push runs as the game's, from records that carry the owner's looks)
    }
    if (!pre.model || pre.done || c->x[0] != pre.model || c->x[30] != MOD_MAIN_BASE + 0x245968) return 0;
    if (!coop_enemy_bones_put(c, pre.actor, pre.pa, pre.pb, pre.f, 0)) { pre.model = 0; return 0; }   // (another number of bones: the old way's count)
    pre.done = 1, trk.model = pre.model, trk.n = 0;
    {
        static _Atomic uint8_t said[4096];
        int cell = (int)(pre.m - en_map) & 4095;
        if (atomic_load(&said[cell]) < 2 && atomic_fetch_add(&said[cell], 1) < 2) {
            skel_traits_say("copy", pre.actor, enemy_skeleton(pre.actor));
            // (R70's open guess: whether the put bits 0 and 1 of Ctl+0x188 are clear by the phase, the calc's warp having
            // run; Ctl = [[actor+0x228]+0x50]+0x20)
            uint64_t ctl = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(pre.actor + 0x228) + 0x50) + 0x20);
            uint32_t f188 = 0;
            if (ctl) coop_rd(ctl + 0x188, &f188, 4);
            rt_log("coop: en: pose: the copy %llx's controller set %llx holds +0x188 & 0x403 = %#x at its push", (unsigned long long)pre.actor, (unsigned long long)ctl, f188 & 0x403);
        }
    }
    return 0;   // (the push runs as the game's, from the stream's records)
}
// (the entry of main+0x24fee0, a sensor set's entry aimed at its bone, from the model phase's sensor loop: x30
// main+0x247040 or main+0x2470b0, x0 the sensor's body, x2 its unit record, s16 +4 the model's unit and +6 the bone, u16
// +0 bit 3 no bone, x4 the model, x5 the controller set; it reads the bone's final itself [read: research enemy/gaps R70
// 2, 3]) inside a streamed copy's phase, after the push: where its bone stood. On a copy the calc's own warp
// (main+0x267504 at 0x4273a4) has cleared the put bit before the phase, so the sensors come here, not through the phase's
// warp; a hook on main+0x469ba0 read none (build/survey-prepush, 2026-11-21) [read: R70 1].
// ---- Test: a streamed copy's held weapon on its hand (TOTK_COOP_EN_TEST_POSE=1; research enemy/gaps R71, "The held
// weapon on the hand") ----------------------------------------------------------------------------------------------
// A held weapon is placed in its own model phase: main+0x257310 calls its ModelBind's (comps+0x18) vfunc +0xe8, which
// reads the holder's bone final, [[unit+0x110]+0x20] + bone*0x40 (the unit s16 at bind+0x38, the bone at +0x3a), times
// the bind's local matrix at +0x40 (three rows of four, the place in the fourth column), by its mode at +0x1a0, and
// writes the weapon's actor matrix and model matrix from it [read: R71]. Measured here: which ran first in a frame, the
// holder's streamed put or the weapon's placement; the weapon's place after it against the holder's final as drawn times
// the local matrix; and the weapon's blow sensor's target against the same. Pass: within 0.05 m, the same frame.
static int coop_enemy_frame_of(uint64_t a, int bone, int unit_ix, float out[12]);
// (the holder's streamed put done: its weapon noted with the put's frame and order)
static void wp_note(uint64_t holder) {
    uint64_t coop_eq_weapon(uint64_t actor);   // coop_players.c
    uint64_t w = coop_eq_weapon(holder);
    if (!w) return;
    int k = -1, fr = -1;
    for (int i = 0; i < 16 && k < 0; i++) { uint64_t x = atomic_load(&wp_tab[i].weapon); if (x == w) k = i; else if (!x && fr < 0) fr = i; }
    if (k < 0) k = fr;
    if (k < 0) return;
    wp_tab[k].holder = holder, wp_tab[k].put_frame = coop_sess_frame_no(), wp_tab[k].put_seq = atomic_fetch_add(&wp_seq, 1) + 1;
    atomic_store(&wp_tab[k].weapon, w);
}
static int wp_find(uint64_t w) { for (int i = 0; i < 16; i++) if (atomic_load_explicit(&wp_tab[i].weapon, memory_order_relaxed) == w) return i; return -1; }
// (an entry still this test's: its holder holds this weapon now and was put within the last 2 frames, so it is still a
// streamed copy. The table is keyed by the weapon's address and was never let go of: after the camp's weapons changed
// hands, a weapon still bound but no longer its recorded holder's held one, a new one at a freed one's address or one
// bound to another enemy, was measured against the old holder's hand, 45 to 55 m off in build/lan-m1 (PLAN.md, "The
// pose stream over an internet link"). Else the entry goes, said with why.)
static int wp_valid(int k, uint64_t w) {
    uint64_t coop_eq_weapon(uint64_t actor);   // coop_players.c
    uint64_t holder = wp_tab[k].holder, held = coop_eq_weapon(holder);
    uint32_t ago = coop_sess_frame_no() - wp_tab[k].put_frame;
    if (held == w && ago <= 2) return 1;
    uint64_t z = w;
    if (!atomic_compare_exchange_strong(&wp_tab[k].weapon, &z, 0)) return 0;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 24) {
        char nm[48], hnm[48], why[96];
        if (held == w) snprintf(why, sizeof why, "still holds it but is no longer streamed");
        else if (held) snprintf(why, sizeof why, "holds %s %llx instead", coop_actor_name(held, hnm, sizeof hnm), (unsigned long long)held);
        else snprintf(why, sizeof why, "holds no weapon");
        rt_log("coop: en: pose: weapon: %s %llx no longer measured: its recorded holder %llx %s (its last put %u frames ago)",
               coop_actor_name(w, nm, sizeof nm), (unsigned long long)w, (unsigned long long)holder, why, ago);
    }
    return 0;
}
// (the place a bound weapon should have: its holder's bone final as drawn now, times the bind's local matrix)
static int wp_expect(uint64_t w, uint64_t holder, float out[3], int *mode, int *bone) {
    uint64_t bind = coop_rd_ptr(coop_rd_ptr(w + 0x228) + 0x18);
    int32_t pid = -1, md = -1;
    int16_t ui = -1, bi = -1;
    float L[12], F[12];
    if (!bind || !coop_rd(bind + 0x80, &pid, 4) || pid == -1 || !coop_rd(bind + 0x1a0, &md, 4) || !coop_rd(bind + 0x38, &ui, 2) || !coop_rd(bind + 0x3a, &bi, 2) || !coop_rd(bind + 0x40, L, sizeof L)) return 0;
    *mode = md, *bone = bi;
    if (bi < 0 || ui < 0 || !coop_enemy_frame_of(holder, bi, ui, F)) return 0;
    // (F: the final's rotation rows and place as the model matrix holds them; L likewise: place = F.R * L.t + F.t)
    for (int r = 0; r < 3; r++) out[r] = F[r * 4 + 0] * L[3] + F[r * 4 + 1] * L[7] + F[r * 4 + 2] * L[11] + F[r * 4 + 3];
    return 1;
}
// (the entry of main+0x257310, x0 the actor: for a weapon held by a streamed copy, the placement run here, then measured)
int en_pose_weapon_hook(Cpu *c, uint64_t addr) {
    static __thread int deep;
    if (deep || !pose_test()) return 0;
    uint64_t w = c->x[0];
    int k = wp_find(w);
    if (k < 0 || !wp_valid(k, w)) return 0;
    uint32_t fr = coop_sess_frame_no(), seq = atomic_fetch_add(&wp_seq, 1) + 1;
    deep = 1, c->pc = addr;
    rt_dispatch(c);
    deep = 0;
    float e[3], wp[3];
    int md = -1, bn = -1, ok = wp_expect(w, wp_tab[k].holder, e, &md, &bn) && coop_rd(w + COOP_ACTOR_POS, wp, 12);
    plat_mutex_lock(&wp_lk);
    wp_st.n++;
    if (wp_tab[k].put_frame == fr) (wp_tab[k].put_seq < seq ? wp_st.same_after++ : wp_st.same_before++);
    else wp_st.earlier++;
    if (ok) {
        float g = sqrtf((wp[0] - e[0]) * (wp[0] - e[0]) + (wp[1] - e[1]) * (wp[1] - e[1]) + (wp[2] - e[2]) * (wp[2] - e[2]));
        wp_st.n_gap++, wp_st.n_over += g > 0.05f;
        if (g > wp_st.gmax) wp_st.gmax = g;
    }
    plat_mutex_unlock(&wp_lk);
    if (ok) {   // (the first gaps over 0.05 m, with whose they are)
        float g = sqrtf((wp[0] - e[0]) * (wp[0] - e[0]) + (wp[1] - e[1]) * (wp[1] - e[1]) + (wp[2] - e[2]) * (wp[2] - e[2]));
        static _Atomic int said_gap;
        if (g > 0.05f && atomic_fetch_add(&said_gap, 1) < 12) {
            uint64_t bind = coop_rd_ptr(coop_rd_ptr(w + 0x228) + 0x18);
            int32_t pid = -1;
            char nm[48];
            if (bind) coop_rd(bind + 0x80, &pid, 4);
            rt_log("coop: en: pose: weapon: %s %llx placed %.3f m from its holder %llx's hand times the bind (its bind's parent id %d, mode %d, bone %d): at %.2f %.2f %.2f, the hand times the bind at %.2f %.2f %.2f",
                   coop_actor_name(w, nm, sizeof nm), (unsigned long long)w, g, (unsigned long long)wp_tab[k].holder, pid, md, bn, wp[0], wp[1], wp[2], e[0], e[1], e[2]);
        }
    }
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 6) {
        uint64_t bind = coop_rd_ptr(coop_rd_ptr(w + 0x228) + 0x18);
        int32_t pid = -1;
        uint8_t f1a4 = 0;
        char bname[40] = "", nm[48];
        uint64_t bs = bind ? coop_rd_ptr(bind + 0x88) : 0;
        if (bind) coop_rd(bind + 0x80, &pid, 4), coop_rd(bind + 0x1a4, &f1a4, 1);
        if (bs) coop_rd(bs, bname, sizeof bname - 1);
        bname[sizeof bname - 1] = 0;
        rt_log("coop: en: pose: weapon: %s %llx held by the copy %llx: its bind's parent id %d, mode %d, +0x1a4 %#x, bone %d '%s'; placed %s its holder's put (frames %u, %u); its place %s",
               coop_actor_name(w, nm, sizeof nm), (unsigned long long)w, (unsigned long long)wp_tab[k].holder, pid, md, f1a4, bn, bname,
               wp_tab[k].put_frame == fr ? (wp_tab[k].put_seq < seq ? "after" : "before") : "in another frame than", wp_tab[k].put_frame, fr,
               ok ? "measured" : "not measured (no bound bone)");
    }
    return 1;
}
int en_pose_target(Cpu *c) {
    uint64_t ra = c->x[30] - MOD_MAIN_BASE;
    if (!trk.model && pose_test() && (ra == 0x247040 || ra == 0x2470b0 || ra == 0x2a1040 || ra == 0x2a10b0)) {
        // (the weapon's own phase: its blow sensor's target, x3, against its holder's bone final times the bind)
        for (int k = 0; k < 16; k++) {
            uint64_t w = atomic_load_explicit(&wp_tab[k].weapon, memory_order_relaxed);
            if (!w || c->x[4] != enemy_model(w)) continue;
            if (!wp_valid(k, w)) break;
            uint16_t fl = 0;
            int32_t kind = -1;
            float m[12], e[3];
            int md, bn;
            if (!c->x[2] || !coop_rd(c->x[2], &fl, 2) || !coop_rd(c->x[2] + 0x10, &kind, 4) || !c->x[3] || !coop_rd(c->x[3], m, sizeof m) || !wp_expect(w, wp_tab[k].holder, e, &md, &bn)) break;
            float g = sqrtf((m[3] - e[0]) * (m[3] - e[0]) + (m[7] - e[1]) * (m[7] - e[1]) + (m[11] - e[2]) * (m[11] - e[2]));
            plat_mutex_lock(&wp_lk);
            wp_st.s_n++, wp_st.s_over += g > 0.05f;
            if (g > wp_st.smax) wp_st.smax = g;
            plat_mutex_unlock(&wp_lk);
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 6) rt_log("coop: en: pose: weapon sensor: record flags %#x (bit 3 no bone: %d), its mode %d; its target %.2f %.2f %.2f, the hand times the bind %.2f %.2f %.2f: %.3f m", fl, (fl >> 3) & 1, kind, m[3], m[7], m[11], e[0], e[1], e[2], g);
            break;
        }
        return 0;
    }
    // (and from main+0x2a0e40, the trackers' twin, which the phase calls instead at 0x24944c for an actor with a
    // FittingModelToSlope component, components +0x248: the Lynel, the Hinox and the Lizalfos aim their sensors from
    // there, x30 main+0x2a1040 and 0x2a10b0, the same registers [read: research enemy/gaps R71])
    if (!trk.model || (ra != 0x247040 && ra != 0x2470b0 && ra != 0x2a1040 && ra != 0x2a10b0) || c->x[4] != trk.model || trk.n >= TRK_N || !c->x[2]) return 0;
    int16_t ui = -1;
    uint16_t bi = 0xffff, fl = 0;
    if (!coop_rd(c->x[2], &fl, 2) || (fl & 8) || !coop_rd(c->x[2] + 4, &ui, 2) || !coop_rd(c->x[2] + 6, &bi, 2) || ui < 0 || bi == 0xffff) return 0;
    uint64_t tab = coop_rd_ptr(trk.model + 0x28), up = tab ? coop_rd_ptr(tab + (uint64_t)ui * 8) : 0, unit = up ? coop_rd_ptr(up) : 0;
    uint64_t sk = unit ? coop_rd_ptr(unit + 0x110) : 0, fins = sk ? coop_rd_ptr(sk + 0x20) : 0;
    uint16_t nb = 0;
    if (!fins || !coop_rd(sk + 0x48, &nb, 2) || bi >= nb) return 0;
    uint64_t fin = fins + (uint64_t)bi * 0x40;
    if (!coop_rd(fin + 12 * 4, trk.tg[trk.n].t, 12)) return 0;
    trk.tg[trk.n++].fin = fin;
    return 0;
}
static void trk_judge(EnCell *m) {
    uint64_t model = trk.model;
    trk.model = 0;
    if (!model || !m) return;
    float gap = 0;
    for (int k = 0; k < trk.n; k++) {
        float t[3];
        if (!coop_rd(trk.tg[k].fin + 12 * 4, t, 12)) continue;
        float d = sqrtf((t[0] - trk.tg[k].t[0]) * (t[0] - trk.tg[k].t[0]) + (t[1] - trk.tg[k].t[1]) * (t[1] - trk.tg[k].t[1]) + (t[2] - trk.tg[k].t[2]) * (t[2] - trk.tg[k].t[2]));
        if (d > gap) gap = d;
    }
    int cell = (int)(m - en_map) & 4095;
    trk_diag[cell].frame = coop_sess_frame_no(), trk_diag[cell].n = (uint16_t)trk.n, trk_diag[cell].gap = gap;
}
// (R69 5's suspects, as one line per skeleton: what of the records the stream does not carry, in the game that runs it
// and in its copy's) bones whose record word 0 has both bits 0x0c000000 (built as their parent's final), the build kind
// [sk+9] & 3, the callback's bone s16 [sk+0x4a] and object [sk+0x50], and the scale (floats 4..6) furthest from 1
static void skel_traits_say(const char *who, uint64_t actor, uint64_t sk) {
    uint64_t recs = sk ? coop_rd_ptr(sk + 0x18) : 0, cb = 0;
    uint16_t n = 0;
    int16_t cbb = -1;
    uint8_t kind = 0;
    static __thread uint32_t w[PUP_BONES * 24];
    if (!recs || !coop_rd(sk + 0x48, &n, 2) || n == 0 || n > PUP_BONES || !coop_rd(recs, w, (size_t)n * 0x60)) return;
    coop_rd(sk + 9, &kind, 1), coop_rd(sk + 0x4a, &cbb, 2), cb = coop_rd_ptr(sk + 0x50);
    int nf = 0;
    char first[64] = "";
    float sc = 0;
    for (int b = 0; b < n; b++) {
        if ((w[b * 24] & 0x0c000000u) == 0x0c000000u && nf++ < 8) snprintf(first + strlen(first), sizeof first - strlen(first), " %d", b);
        for (int k = 4; k < 7; k++) { float v; memcpy(&v, &w[b * 24 + k], 4); if (fabsf(v - 1) > sc) sc = fabsf(v - 1); }
    }
    char nm[48];
    rt_log("coop: en: pose: skeleton (%s) %s %llx: %u bones, %d built as their parent's final (record bits 0x0c000000:%s), build kind %u, callback bone %d object %llx, scale off 1 by up to %.3f",
           who, coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, n, nf, nf ? first : " none", kind & 3, cbb, (unsigned long long)cb, sc);
    {   // (the model's units: the table at model+0x28 the bone getter takes a unit from, and the count at model+0x30 the push
        // walks [read: R69 1, 5]; each unit's skeleton [unit+0x110] and its bones, and which is the one the stream writes:
        // a second unit with bones of its own would be drawn from its own clips)
        uint64_t model = enemy_model(actor), tab = model ? coop_rd_ptr(model + 0x28) : 0;
        int32_t nu = 0;
        if (model) coop_rd(model + 0x30, &nu, 4);
        char ul[256] = "";
        int ulen = 0;
        for (int i = 0; i < nu && i < 8 && tab && ulen < (int)sizeof ul - 48; i++) {
            uint64_t up = coop_rd_ptr(tab + (uint64_t)i * 8), unit = up ? coop_rd_ptr(up) : 0, usk = unit ? coop_rd_ptr(unit + 0x110) : 0;
            uint16_t ub = 0;
            if (usk) coop_rd(usk + 0x48, &ub, 2);
            ulen += snprintf(ul + ulen, sizeof ul - (size_t)ulen, " %d: %u bones%s;", i, ub, usk == sk ? " (the stream's)" : "");
        }
        rt_log("coop: en: pose: skeleton (%s) %llx: its model has %d units:%s", who, (unsigned long long)actor, nu, nu ? ul : " none read");
    }
}

// ---- Test: the owner's drawn finals against finals built from the records the stream sends (TOTK_COOP_EN_TEST_REBUILD=1)
// The streamed Lynel's copy stays 0.2 to 0.7 m off its owner in its bones from bone 0 with the stream put every frame,
// bone 0 exactly on its model, and the streamed unit the one that fails (build/survey-scale, -flip-prepush). If the
// owner draws something its records do not hold (a stage after its push that writes finals: R69 2 has the equipment
// pass main+0x2837c0 writing some), finals built from those records differ from what it draws. In the owner's game,
// right after its model phase, every 30 frames per streamed enemy: its unit-0 finals are kept, its push main+0x24cc30
// builds them again from the records as they stand (those the stream packs, before their 1/32767 and 1/512 m steps),
// the two are compared bone by bone (the place of each final), and the drawn finals are written back.
static int rebuild_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_TEST_REBUILD"); on = e && *e == '1'; }
    return on;
}
// Three kinds, each logged with its own word: "owner" builds from the owner's records as they stand; "sent" from the
// records the copy receives, the owner's pose packed and unpacked as the stream does (coop_enemy_bones_pack, _put),
// the owner's own records put back after; "copy" from a streamed copy's records as they stand after its put. The first
// read 0.000 m at every bone of every Lynel and Bokoblin, the finals cleared before the push (build/survey-rebuild).
static void rebuild_test(Cpu *c, uint64_t actor, EnCell *m, int kind) {
    if (!rebuild_on() || !m) return;
    static uint32_t last[3][4096];
    int cell = (int)(m - en_map) & 4095;
    uint32_t fr = coop_sess_frame_no();
    // (every frame for the owner's own while its ragdoll is full: the every-30 sample saw one parity of frames only, and a
    // Stal copy is drawn off its owner on one frame in two in a ragdoll; PLAN.md "Stal heads and a Stal body's collapse")
    int32_t rs = 0;
    uint64_t rg = kind == 0 ? coop_rd_ptr(en_comps(actor) + 0x3e8) : 0;
    int every = rg && coop_rd(rg + 0x20, &rs, 4) && rs == 3;
    // (and every frame of every kind while the enemy is dying: a construct's copy drew a fall of its own through its
    // death while put on every frame, and its owner's pieces lay where physics put them; do its owner's records hold
    // what it draws? PLAN.md "The tester's construct deaths", the measure's a and c)
    int16_t ei = atomic_load(&m->en);
    int dying = ei >= 0 && ei < EN_N && en_tab[ei].used && en_tab[ei].life == EN_DYING;
    every |= dying;
    if (!every && fr - last[kind][cell] < 30) return;
    last[kind][cell] = fr;
    uint64_t sk = enemy_skeleton(actor), fins = sk ? coop_rd_ptr(sk + 0x20) : 0, recs = sk ? coop_rd_ptr(sk + 0x18) : 0, model = enemy_model(actor);
    uint16_t n = 0;
    static __thread float drawn[PUP_BONES][16], built[PUP_BONES][16], raw[PUP_BONES][24];
    static __thread uint8_t pk[POSE_MAX];
    int rq_bits = 0;   // (the rotation bits of the wire, kind "sent" with the new format; 0 the old)
    float mraw[12];
    if (!fins || !recs || !model || !coop_rd(sk + 0x48, &n, 2) || n < 4 || n > PUP_BONES || !coop_rd(fins, drawn, (size_t)n * 0x40)) return;
    if (kind == 1) {   // (the records as the copy gets them: packed, then put as the stream puts them)
        int pl = 0;
        if (!coop_rd(recs, raw, (size_t)n * 0x60) || !coop_rd(model + 0x1f8, mraw, sizeof mraw) || !(pl = coop_enemy_bones_pack(actor, pk, sizeof pk))) return;
        if (pack_on()) {   // (and through the wire as a key pose carries it: the rotations at its bits, pose_encode)
            static __thread PoseKey tk, rk;
            static __thread uint8_t wire[POSE_MAX];
            int wl = pose_encode(pk, pl, &tk, 1, pose_bits(actor), 1, wire, sizeof wire, 0);
            rk.used = 0;
            if (wl <= 0 || pose_decode(wire, wl, pk, sizeof pk, NULL, 0, 0, &rk) <= 0) return;
            rq_bits = rk.B;
        }
        coop_enemy_bones_put(c, actor, pk, pk, 1, 0);
    }
    // (the finals cleared first, so a push that did not build them shows as a gap of the whole pose, not as a match:
    // the first version of this test read 0.000 m at every bone of every enemy, which a skipped push would also give)
    memset((void *)(uintptr_t)fins, 0, (size_t)n * 0x40);
    ST8(model + 0x240, LD8(model + 0x240) | 1);
    coop_guest_call(c, MOD_MAIN_BASE + 0x24cc30, model, 0, 0, 0);
    int ok = coop_rd(fins, built, (size_t)n * 0x40);
    memcpy((void *)(uintptr_t)fins, drawn, (size_t)n * 0x40);   // (the drawn finals back: the test changes nothing drawn)
    if (kind == 1) memcpy((void *)(uintptr_t)recs, raw, (size_t)n * 0x60), memcpy((void *)(uintptr_t)(model + 0x1f8), mraw, sizeof mraw);   // (and the owner's own records and model matrix, which the put wrote)
    if (!ok) return;
    float mx = 0;
    int mb = -1, nover = 0;
    char over[160] = "";
    int ol = 0;
    for (int b = 0; b < n; b++) {
        float d = sqrtf((drawn[b][12] - built[b][12]) * (drawn[b][12] - built[b][12]) + (drawn[b][13] - built[b][13]) * (drawn[b][13] - built[b][13]) + (drawn[b][14] - built[b][14]) * (drawn[b][14] - built[b][14]));
        if (d > mx) mx = d, mb = b;
        if (d > 0.01f) {
            nover++;
            if (ol < (int)sizeof over - 24) ol += snprintf(over + ol, sizeof over - (size_t)ol, " %d (%.2f)", b, d);
        }
    }
    float pg[3];
    for (int k = 0; k < 3; k++) {
        int b = (k + 1) * n / 4;
        pg[k] = sqrtf((drawn[b][12] - built[b][12]) * (drawn[b][12] - built[b][12]) + (drawn[b][13] - built[b][13]) * (drawn[b][13] - built[b][13]) + (drawn[b][14] - built[b][14]) * (drawn[b][14] - built[b][14]));
    }
    static _Atomic int said[3];
    static const char *const kn[3] = {"owner", "sent", "copy"};
    char nm[48];
    static _Atomic int said_rag, said_die;
    if (dying && atomic_fetch_add(&said_die, 1) < 1500) {
        // (and the records' word 0 as they stand: how many bones carry the bits 0x0c000000, built from their parent's
        // final, which the stream does not write, and bone n/2's word; a death that switched its pieces' records to
        // another build would show here, the copy's words staying its own)
        int nbits = 0;
        uint32_t w_mid = 0;
        if (coop_rd(recs, raw, (size_t)n * 0x60))
            for (int b = 0; b < n; b++) {
                uint32_t w;
                memcpy(&w, &raw[b][0], 4);
                if (w & 0x0c000000u) nbits++;
                if (b == n / 2) w_mid = w;
            }
        rt_log("coop: en: pose: rebuild test (%s, dying, frame %u): %s %llx: largest %.3f m at bone %d, %d of %u bones over 1 cm; the probe's bones %d %d %d: %.3f %.3f %.3f m; records with bits 0x0c000000 %d, bone %d's word 0 %08x",
               kn[kind], fr, coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, mx, mb, nover, n, n / 4, n / 2, 3 * n / 4, pg[0], pg[1], pg[2], nbits, n / 2, w_mid);
    }
    else if (every && !dying && atomic_fetch_add(&said_rag, 1) < 600)
        rt_log("coop: en: pose: rebuild test (owner, ragdoll full, frame %u): %s %llx: largest %.3f m at bone %d, %d of %u bones over 1 cm", fr, coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, mx, mb, nover, n);
    else if (!every && atomic_fetch_add(&said[kind], 1) < 80)
        rt_log("coop: en: pose: rebuild test (%s): %s %llx: its drawn finals against finals built from %s records: largest %.3f m at bone %d, %d of %u bones over 1 cm:%s; the probe's bones %d %d %d: %.3f %.3f %.3f m; rotation bits %d",
               kn[kind], coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, kind == 1 ? "the stream's" : "its", mx, mb, nover, n, nover ? over : " none", n / 4, n / 2, 3 * n / 4, pg[0], pg[1], pg[2], rq_bits);
    // (the whole record of bone n/2 in the owner's game and in its copy's: the stream writes only floats 8..10, 12..14,
    // 16..18 and 20..22, so a field the build reads among the others stays the copy's own)
    static _Atomic int said_rec[3];
    float rr[24];
    if (kind != 1 && atomic_fetch_add(&said_rec[kind], 1) < 12 && coop_rd(recs + (uint64_t)(n / 2) * 0x60, rr, sizeof rr)) {
        char line[600];
        int l = 0;
        uint32_t w0;
        memcpy(&w0, &rr[0], 4);
        l += snprintf(line + l, sizeof line - (size_t)l, "word 0 %08x;", w0);
        for (int k = 1; k < 24 && l < (int)sizeof line - 16; k++) l += snprintf(line + l, sizeof line - (size_t)l, " %.4f", rr[k]);
        rt_log("coop: en: pose: rebuild test (%s): %s bone %d's record: %s", kn[kind], nm, n / 2, line);
    }
}

// The actor's model phase (main+0x245030, x0 the actor): for a copy with a fresh pose the phase runs, then the pose
// goes over what it made. 1: the phase was run here.
static int en_pose_phase_in(Cpu *c, uint64_t addr);
// ---- A copy's tracked bodies follow its bones, touched or not ------------------------------------------------------
// The model phase's rigid-body trackers (main+0x29ac838 over an entity set's bodies, main+0x29ad5a4 one body of the
// [Ctl+0x160]+8 list) skip a body whose unit's flags (u16 +0) have bit 5 set while the body's +0x11c, low 26 bits, is 0
// (its contacts [guess]) [read: lifted, L_70029ac91c to L_70029ac970, and L_70029ad640 to L_70029ad6a4; the second
// read of +0x11c in each is the same test with a pending request's masks]. The fort Talus's fort body RigidBody_Fort is
// such a one (IsSkipTrackingWhenNoHit, research R48 1). In its owner's game its lookouts stand on it and it is tracked;
// on a copy they are put, not standing, so with no Link on it it was never tracked: its deck kept its root's turn while
// the owner's turned 14 to 34 degrees with its look (build/talus-on15; in talus-on12 B's Link stood on it, and it
// turned). A copy shows its owner's pose, so its bodies go where its bones are, touched or not: inside a shown copy's
// phase, each such body of the trackers' with +0x11c 0 has bit 0 of it set for the tracker's run and cleared after,
// both by compare-and-swap, so a contact the physics writes meanwhile is kept. The body's field, not the unit's: the
// units come from the resource's parameters (research R76 3) and may be shared by every actor of a kind, whose trackers
// run on other threads. TOTK_COOP_EN_TRACK_COPY=0 the game's own rule.
static __thread uint64_t tl_copy_phase;   // (the copy whose model phase this thread runs, 0 none)
static int track_copy_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = cfg_get("TOTK_COOP_EN_TRACK_COPY"); v = !(e && *e == '0'); }
    return v;
}
static int skips_untouched(uint64_t unit) { uint16_t f = 0; return unit && coop_rd(unit, &f, 2) && (f & 0x20); }
// (what the copies' trackers met, for the pose line: calls, calls in a copy's phase, bodies, bodies with the skip flag,
// those whose +0x11c was 0 (marked), and those the tracker's other skip tests would stop: [+0x140]+8 & 0x3f == 0x10,
// +0x68 bit 11 [read: L_70029ac93c to L_70029ac960])
static void trk_say_body(uint64_t actor, uint64_t body, uint64_t unit) {   // (the fort Talus's bodies once, their fields)
    static _Atomic int said;
    char nm[48];
    if (atomic_load(&said) >= 40 || strncmp(coop_actor_name(actor, nm, sizeof nm), "Enemy_Golem_Fort", 16)) return;
    atomic_fetch_add(&said, 1);
    uint16_t f = 0; uint32_t h = 0, t = 0; uint64_t q = 0, p140 = 0;
    coop_rd(unit, &f, 2), coop_rd(body + 0x11c, &h, 4), coop_rd(body + 0x68, &q, 8);
    if ((p140 = coop_rd_ptr(body + 0x140))) coop_rd(p140 + 8, &t, 4);
    rt_log("coop: en: track: %s copy %llx body %llx: unit flags %04x (skip if untouched %d), +0x11c %08x, [+0x140]+8 & 0x3f %u, +0x68 bit 11 %d", nm, (unsigned long long)actor, (unsigned long long)body, f, (f >> 5) & 1, h, t & 0x3f, (int)((q >> 11) & 1));
}
// (the entry of main+0x29ac838 or main+0x29ad5a4) 1: run here, its untouched bodies marked touched for the run
int en_track_hook(Cpu *c, uint64_t off) {
    static __thread int deep;
    atomic_fetch_add_explicit(&trk_n[0], 1, memory_order_relaxed);
    if (deep || !tl_copy_phase || !track_copy_on()) return 0;
    atomic_fetch_add_explicit(&trk_n[1], 1, memory_order_relaxed);
    uint64_t b[64];
    int n = 0;
    if (off == 0x29ad5a4) {
        if (c->x[0]) atomic_fetch_add_explicit(&trk_n[2], 1, memory_order_relaxed), trk_say_body(tl_copy_phase, c->x[0], c->x[2]);
        if (c->x[0] && skips_untouched(c->x[2])) b[n++] = c->x[0];   // (its body, x0, and that body's unit, x2)
    } else {
        // (an entity set, x0: its bodies' records 0x18 apart at [+0x18], [+0x10] of them, the body at +8; its units
        // 0x18 apart at [+0x28], [+0x20] of them, the record's index or 0 past them, as the tracker takes them)
        uint64_t set = c->x[0], recs = set ? coop_rd_ptr(set + 0x18) : 0, units = set ? coop_rd_ptr(set + 0x28) : 0;
        uint32_t nb = 0, nu = 0;
        if (recs && units && coop_rd(set + 0x10, &nb, 4) && coop_rd(set + 0x20, &nu, 4) && nb && nb <= 64)
            for (uint32_t i = 0; i < nb; i++) {
                uint64_t body = coop_rd_ptr(recs + (uint64_t)i * 0x18 + 8), unit = units + (uint64_t)(i < nu ? i : 0) * 0x18;
                if (body) atomic_fetch_add_explicit(&trk_n[2], 1, memory_order_relaxed), trk_say_body(tl_copy_phase, body, unit);
                if (body && skips_untouched(unit)) b[n++] = body;
            }
    }
    uint64_t marked = 0;   // (bit i: body i's +0x11c was 0 and is marked here)
    atomic_fetch_add_explicit(&trk_n[3], (uint32_t)n, memory_order_relaxed);
    for (int i = 0; i < n; i++) {
        uint32_t t = 0; uint64_t q = 0, p140 = coop_rd_ptr(b[i] + 0x140);
        if (p140 && coop_rd(p140 + 8, &t, 4) && (t & 0x3f) == 0x10) atomic_fetch_add_explicit(&trk_n[5], 1, memory_order_relaxed);
        if (coop_rd(b[i] + 0x68, &q, 8) && (q >> 11 & 1)) atomic_fetch_add_explicit(&trk_n[6], 1, memory_order_relaxed);
        uint32_t *f = (uint32_t *)(uintptr_t)(b[i] + 0x11c), was = __atomic_load_n(f, __ATOMIC_ACQUIRE);
        if (!(was & 0x3ffffff) && __atomic_compare_exchange_n(f, &was, was | 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) marked |= 1ull << i;
    }
    deep = 1, c->pc = MOD_MAIN_BASE + off;
    rt_dispatch(c);
    deep = 0;
    for (int i = 0; i < n; i++)
        if (marked >> i & 1) {
            uint32_t *f = (uint32_t *)(uintptr_t)(b[i] + 0x11c), want = __atomic_load_n(f, __ATOMIC_ACQUIRE);
            if ((want & 0x3ffffff) == 1) __atomic_compare_exchange_n(f, &want, want & ~1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);   // (only our mark alone)
        }
    if (marked) atomic_fetch_add(&n_trk_cleared, 1);
    atomic_fetch_add_explicit(&trk_n[4], (uint32_t)__builtin_popcountll(marked), memory_order_relaxed);
    return 1;
}
// ---- A copy's bone-bound bodies that the warp carries with its root are put at their bones -------------------------
// A shown copy's phase runs no rigid-body tracker (build/talus-dry1: 0 calls in any copy's phase; its put's
// ForceSetMatrix leaves Ctl+0x188 bit 0, and the phase's gate L_700024a19c skips both trackers). Its warp
// main+0x269b88 places the bodies instead, each through main+0x2a61c4 [read]:
//   - a keyframed body with WarpMode (unit +0x10) 0 goes to its bone's target (main+0x469ba0, then SetTransform
//     main+0x25a450 and main+0x40e490 with zero vectors). +0x68 bit 23 only adds a warning on the way;
//   - a dynamic body (+0x68 bits 6 and 7 clear, or pending dynamic: +0x60's request with +0xd4 bit 2 and +0x80 2), or
//     a keyframed or static one with WarpMode 1, is carried by the main body's move, qB qA^-1 times its pose, and not
//     put at its bone.
// The fort Talus's copy kept its deck on its root's turn while the owner's turned 14 to 34 degrees (talus-on15,
// talus-on16): its fort body takes a carried branch on the copy [guess: dynamic, as its unit is WarpMode 0 by research
// R76's census; which branch is not read, as no run is allowed: the tester's "Park it for hand play"]. So after a
// shown copy's phase, each tracked body bound to a bone (unit +4 or +6 not 0xffff) with WarpMode 0 that the warp
// would carry (not keyframed nor static) is given the keyframed branch's own sequence: qB from the main body's pose
// (main+0x2922e4, as main+0x269b88 makes it from its record's second matrix), the bone's target from main+0x469ba0
// with the body's pose as its start, SetTransform, zero velocities. Not for a copy shown in a ragdoll pose. A keyframed
// body is the game's. Once a second the fort Talus's copy's bodies are logged: the branch inputs, whether this acted,
// and the angle between the body and its bone's target before (coop: en: bonebody:). TOTK_COOP_EN_BONE_BODY=0 the
// game's own placing.
static int bone_body_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = cfg_get("TOTK_COOP_EN_BONE_BODY"); v = !(e && *e == '0'); }
    return v;
}
static uint64_t guest_call5(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4) {
    uint64_t saved_x[31], sp0 = c->sp;
    memcpy(saved_x, c->x, sizeof saved_x);
    c->sp = (sp0 - 0x100) & ~0xfull;
    uint64_t r = rt_call(c, fn, 5, a0, a1, a2, a3, a4);
    c->sp = sp0;
    memcpy(c->x, saved_x, sizeof saved_x);
    return r;
}
static float mat_angle_deg(const float a[12], const float b[12]) {   // (two 3x4 row matrices: the angle between their turns)
    float t = 0;
    for (int r = 0; r < 3; r++) for (int k = 0; k < 3; k++) t += a[r * 4 + k] * b[r * 4 + k];
    float x = (t - 1) / 2;
    x = x > 1 ? 1 : x < -1 ? -1 : x;
    return acosf(x) * 57.29578f;
}
// (only for the Talus kinds, the bodies the reading covered (Enemy_Golem: their fort and arm units are WarpMode 0,
// R76, and the fort's deck is the one read): not a behaviour change for enemies it was not read for, nor a cost per
// frame for them; the kind read once per cell and actor. The lead's review of 77816a86)
static struct { uint64_t actor; uint32_t gen; int8_t kind; } bb_cell[4096];   // (kind: 1 a Talus, 2 a fort Talus, -1 neither)
static void bone_bodies(Cpu *c, uint64_t actor, EnCell *m) {
    if (!bone_body_on() || m->show_rag) return;
    int cell = (int)(m - en_map) & 4095;
    uint32_t agen = atomic_load_explicit(&m->gen, memory_order_relaxed);   // (by generation too: an actor made at a freed one's address takes its cell)
    if (bb_cell[cell].actor != actor || bb_cell[cell].gen != agen) {
        char kn[48];
        const char *s = coop_actor_name(actor, kn, sizeof kn);
        bb_cell[cell].actor = actor, bb_cell[cell].gen = agen, bb_cell[cell].kind = !strncmp(s, "Enemy_Golem_Fort", 16) ? 2 : !strncmp(s, "Enemy_Golem", 11) ? 1 : -1;
    }
    if (bb_cell[cell].kind < 0) return;
    uint64_t ctl = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x50) + 0x20), model = enemy_model(actor);
    uint64_t mainb = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
    _Alignas(16) float mb[12];
    if (!ctl || !model || !mainb || !coop_rd(mainb + 0x98, mb, sizeof mb)) return;
    _Alignas(16) uint8_t qb[64];   // (the QuatN main+0x2922e4 makes; 64 bytes is more than it writes [guess: its size not read])
    memset(qb, 0, sizeof qb);
    coop_guest_call(c, MOD_MAIN_BASE + 0x2922e4, (uint64_t)(uintptr_t)qb, (uint64_t)(uintptr_t)mb, 0, 0);
    uint64_t zv = coop_rd_ptr(MOD_MAIN_BASE + 0x395dab0);   // (the zero vector the keyframed branch passes, [main+0x395dab0])
    int fort = bb_cell[cell].kind == 2;
    static _Atomic uint64_t said_ns;
    uint64_t now = plat_now_ns();
    int say = fort && now - atomic_load(&said_ns) >= 1000000000ull;
    if (say) atomic_store(&said_ns, now);
    char nm[48];
    if (say) coop_actor_name(actor, nm, sizeof nm);
    // (the bodies: the entity sets [Ctl+0x20] ([Ctl+0x18] of them), each set [entry+8] with its records 0x18 apart at
    // [+0x18] ([+0x10]), the body at +8, and its units 0x18 apart at [+0x28] ([+0x20]), as main+0x29ac838 reads them)
    int32_t ns = 0;
    uint64_t sets = coop_rd_ptr(ctl + 0x20);
    if (!sets || !coop_rd(ctl + 0x18, &ns, 4) || ns <= 0 || ns > 16) return;
    for (int si = 0; si < ns; si++) {
        uint64_t set = coop_rd_ptr(coop_rd_ptr(sets + (uint64_t)si * 8) + 8), recs = set ? coop_rd_ptr(set + 0x18) : 0, units = set ? coop_rd_ptr(set + 0x28) : 0;
        uint32_t nb = 0, nu = 0;
        if (!recs || !units || !coop_rd(set + 0x10, &nb, 4) || !coop_rd(set + 0x20, &nu, 4) || !nb || nb > 64) continue;
        for (uint32_t i = 0; i < nb; i++) {
            uint64_t body = coop_rd_ptr(recs + (uint64_t)i * 0x18 + 8), unit = units + (uint64_t)(i < nu ? i : 0) * 0x18;
            int16_t bo[2] = {-1, -1};
            uint32_t wm = 9, req = 0, rmt = 0;
            uint64_t f68 = 0, pend = 0;
            if (!body || body == mainb || !coop_rd(unit + 4, bo, 4) || !coop_rd(unit + 0x10, &wm, 4) || !coop_rd(body + 0x68, &f68, 8)) continue;
            if (wm != 0 || (bo[0] == -1 && bo[1] == -1)) continue;
            atomic_fetch_add_explicit(&bb_n[0], 1, memory_order_relaxed);
            if ((pend = coop_rd_ptr(body + 0x60))) coop_rd(pend + 0xd4, &req, 4), coop_rd(pend + 0x80, &rmt, 4);
            int keyf = (int)((f68 >> 7) & 1), stat = (int)((f68 >> 6) & 1), pdyn = pend && (req & 4) && rmt == 2;
            int carried = pdyn || (!keyf && !stat);
            _Alignas(16) float cur[12], out[12];
            if (!coop_rd(body + 0x98, cur, sizeof cur)) continue;
            memcpy(out, cur, sizeof out);
            int ok = carried || say ? (int)(guest_call5(c, MOD_MAIN_BASE + 0x469ba0, (uint64_t)(uintptr_t)out, unit, (uint64_t)(uintptr_t)qb, model, ctl) & 1) : 0;
            float before = ok ? mat_angle_deg(cur, out) : -1;
            int acted = 0;
            if (carried && ok) {
                atomic_fetch_add_explicit(&bb_n[1], 1, memory_order_relaxed);
                coop_guest_call(c, MOD_MAIN_BASE + 0x25a450, body, (uint64_t)(uintptr_t)out, 0, 0);
                coop_guest_call(c, MOD_MAIN_BASE + 0x40e490, body, zv, zv, 0);
                atomic_fetch_add_explicit(&bb_n[2], 1, memory_order_relaxed), acted = 1;
            }
            if (say)
                rt_log("coop: en: bonebody: %s copy %llx set %d body %u: +0x68 keyframed %d static %d bit 23 %d, pending dynamic %d, WarpMode %u, bones %d %d; %s; the body %.1f degrees from its bone's target",
                       nm, (unsigned long long)actor, si, i, keyf, stat, (int)((f68 >> 23) & 1), pdyn, wm, bo[0], bo[1],
                       acted ? "carried by the warp, put at its bone here" : carried ? "carried by the warp, its target not had" : "keyframed or static: the game's", (double)before);
        }
    }
}

// ---- A death's pieces made dynamic (the tester's play, 2026-11-25: a Construct does not fall apart on the copy) -----------
// The Constructs' death module (ZonauCommon.die.module) runs OneShotRRCRqeustAddEntityDynamicBody, main+0x2571558: it
// takes an entry from the ragdoll component's free list ([comps+0x3e8]+0x1b0) and puts it on its request list (count
// +0x1a0, capacity +0x1a4, pointers +0x1a8): an entity number (its input, 3 or 5 in the data) and a vector [read]. The
// enemy's model phase main+0x245030 drains that list on its main path (actor+0x3fc's bits 0x3 and 0xc4 clear):
// main+0x1bdda08(component, entry) for each, then every entry back on the free list and the count 0 [read: the lifted
// f_7000245030; that a copy's phase takes that path is a guess: its bones are built on it]. main+0x1bdda08 finds the physics
// entity of that number (main+0x1b94030 on [[actor+0x228]+0x50]+0x20), makes each of its bodies dynamic
// (main+0xaa5494) and gives each a velocity of the vector's length, turned by a random angle (main+0x44be18,
// main+0x953eac) [read]: the pieces fly off and fall where physics puts them, differently each death. The ragdoll state
// (+0x20) stays 0, so the pose stream's ragdoll branch never sees it. A copy runs none of its AI's nodes, so its list
// stays empty and its pieces stay on the Die clip: the copy "falls its own way, the same each time" (work-log.md, "The
// tester's construct deaths").
// The owner's real event goes to the copy, and the copy plays its own: at the owner's model phase entry, before the
// phase drains it, each entry on the list is told (ENM_DYNBODY, reliable); at the copy's model phase entry its game puts
// the same entries on the copy's own list, as the node does, and the copy's own phase makes its own pieces dynamic with
// the same vector. Not streamed: the pieces are physics bodies the owner's bone records do not hold (the stream put on
// every frame of the 2026-11-22 deaths, and the copy's pieces still followed its clip) [guess: where the drawn pieces
// come from is not read], and their random spread differs between any two deaths, the owner's own included.
// Generic: any enemy whose AI puts an entry on that list (R19: the soldier and captain Constructs, families F04, F31,
// F52, F95, and CDungeon_Practice, F57). TOTK_COOP_EN_DYNBODY=0: off.
typedef struct { uint32_t ent; float v[3]; } DynbEntry;
typedef struct { Enid id; uint32_t seq; uint8_t n, pad[3]; DynbEntry e[4]; } MDynb;
static struct { _Atomic int cell; uint32_t frame; MDynb q; } dynbq[16];   // (told, waiting for the copy's phase: cell + 1, 0 free, -1 being filled or taken)
static uint32_t dynb_seq[4096];
static _Atomic uint32_t n_dynb_sent, n_dynb_taken, n_dynb_put, n_dynb_full, n_dynb_stale, n_dynb_norag, n_dynb_bad;
#define DYNB_MAX_V 100.0f   // (m/s: a piece's speed at most; the data's vectors are not read [guess: a few m/s])
static int dynb_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_DYNBODY"); on = !(e && *e == '0'); }
    return on;
}
static void dynb_line(const char *what, uint64_t actor, const MDynb *q) {
    static _Atomic uint32_t said;
    uint32_t s = atomic_fetch_add(&said, 1);
    if (s >= 40 && (s + 1) % 100) return;
    char nm[48];
    rt_log("coop: en: dynbody: %s %llx %s: %u entries, the first entity %u, vector %.2f %.2f %.2f (told %u, taken %u, put on copies %u, queue full %u, stale %u, no ragdoll component %u, refused: an entity not the copy's or a vector out of bounds %u)",
           coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, what, q->n, q->n ? q->e[0].ent : 0, q->n ? q->e[0].v[0] : 0, q->n ? q->e[0].v[1] : 0, q->n ? q->e[0].v[2] : 0,
           atomic_load(&n_dynb_sent), atomic_load(&n_dynb_taken), atomic_load(&n_dynb_put), atomic_load(&n_dynb_full), atomic_load(&n_dynb_stale), atomic_load(&n_dynb_norag), atomic_load(&n_dynb_bad));
}
// (the list as last told, per cell: the drain sits on the phase's main path, after the tests of actor+0x3fc's bits 0x3
// and 0xc4 [read: f_7000245030 to L_700024661c], so a phase that skips it leaves the same entries for the next; they are
// told once. The list empty at an entry clears it, so a later request is told even in a reused entry)
// (all DYNB_SENT entries that are told are compared, not the first four only: the reviewer's point, 2026-11-25)
#define DYNB_SENT 16
static struct { int32_t n; uint64_t p[DYNB_SENT]; DynbEntry e[DYNB_SENT]; } dynb_last[4096];
static void dynb_own(uint64_t actor, EnCell *m) {   // (the owner's model phase entry, before the phase drains the list)
    uint64_t rg = coop_rd_ptr(en_comps(actor) + 0x3e8), arr = rg ? coop_rd_ptr(rg + 0x1a8) : 0;
    int32_t n = 0;
    int cl = (int)(m - en_map) & 4095;
    if (!arr || !coop_rd(rg + 0x1a0, &n, 4) || n <= 0 || n > 64) { dynb_last[cl].n = 0; return; }
    {
        int same = dynb_last[cl].n == n;
        uint64_t p[DYNB_SENT] = {0};
        DynbEntry e[DYNB_SENT];
        memset(e, 0, sizeof e);
        for (int k = 0; k < n && k < DYNB_SENT; k++) {
            p[k] = coop_rd_ptr(arr + 8ull * (uint32_t)k);
            if (p[k] > 0x10000) coop_rd(p[k], &e[k], sizeof e[k]);
        }
        same = same && !memcmp(p, dynb_last[cl].p, sizeof p) && !memcmp(e, dynb_last[cl].e, sizeof e);
        dynb_last[cl].n = n, memcpy(dynb_last[cl].p, p, sizeof p), memcpy(dynb_last[cl].e, e, sizeof e);
        if (same) return;
    }
    int16_t i = atomic_load(&m->en);
    if (i < 0 || i >= EN_N || !en_tab[i].used) return;
    void coop_lock_wait(PlatMutex *mx);   // coop_spawn.c
    for (int k0 = 0; k0 < n && k0 < DYNB_SENT; k0 += 4) {
        MDynb q;
        memset(&q, 0, sizeof q);
        for (int k = k0; k < n && k < k0 + 4; k++) {
            uint64_t ep = coop_rd_ptr(arr + 8ull * (uint32_t)k);
            if (ep > 0x10000 && coop_rd(ep, &q.e[q.n], sizeof q.e[0])) q.n++;
        }
        if (!q.n) continue;
        q.id = en_tab[i].id, q.seq = ++dynb_seq[(m - en_map) & 4095];
        coop_lock_wait(&en_lock);   // (an actor's update thread: the outbox is the co-op tick's)
        en_send_all(ENM_DYNBODY, &q, sizeof q);
        plat_mutex_unlock(&en_lock);
        atomic_fetch_add(&n_dynb_sent, 1);
        dynb_line("(run here) tells its pieces made dynamic", actor, &q);
    }
}
int en_dynb_msg(const CoopCtrMsg *m) {   // (the enemy reader, the net thread; coop_enemy_copy.c) 1: it was one
    if (m->type != ENM_DYNBODY) return 0;
    const MDynb *q = (const MDynb *)m->d;
    if (m->len != (int)sizeof *q || q->n == 0 || q->n > 4) return 1;
    uint32_t now = coop_sess_frame_no();
    for (int k = 0; k < 16; k++) {   // (one its copy never took in 300 frames: freed)
        int c = atomic_load(&dynbq[k].cell);
        if (c > 0 && now - dynbq[k].frame > 300 && atomic_compare_exchange_strong(&dynbq[k].cell, &c, 0)) atomic_fetch_add(&n_dynb_stale, 1);
    }
    uint64_t me = coop_ctr_me();
    for (int i = 0; i < EN_N; i++) {
        if (!en_tab[i].used || !enid_eq(en_tab[i].id, q->id) || en_tab[i].owner == me || en_tab[i].owner != m->from || en_tab[i].cell < 0 || en_tab[i].cell >= EN_MAP_N) continue;
        int put = 0;
        for (int k = 0; k < 16 && !put; k++) {
            int z = 0;
            if (!atomic_compare_exchange_strong(&dynbq[k].cell, &z, -1)) continue;
            dynbq[k].q = *q, dynbq[k].frame = now;
            atomic_store(&dynbq[k].cell, en_tab[i].cell + 1);
            put = 1;
        }
        atomic_fetch_add(put ? &n_dynb_taken : &n_dynb_full, 1);
        break;
    }
    return 1;
}
static void dynb_copy(uint64_t actor, EnCell *m) {   // (the copy's model phase entry: its owner's entries on its own list)
    int cell = (int)(m - en_map);
    for (int k = 0; k < 16; k++) {
        int mine = cell + 1;
        if (atomic_load_explicit(&dynbq[k].cell, memory_order_acquire) != mine || !atomic_compare_exchange_strong(&dynbq[k].cell, &mine, -1)) continue;
        MDynb q = dynbq[k].q;
        atomic_store(&dynbq[k].cell, 0);
        // (the cell's enemy now must be the one told: a cell freed and reused within the queue's 300 frames would take
        // another enemy's word; dropped, counted stale. The reviewer's point, 2026-11-25)
        int16_t ei = atomic_load(&m->en);
        if (ei < 0 || ei >= EN_N || !en_tab[ei].used || !enid_eq(en_tab[ei].id, q.id)) { atomic_fetch_add(&n_dynb_stale, 1); continue; }
        uint64_t rg = coop_rd_ptr(en_comps(actor) + 0x3e8);
        if (!rg) { atomic_fetch_add(&n_dynb_norag, 1); continue; }
        int put = 0;
        uint64_t ctl = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x50) + 0x20), sets = ctl ? coop_rd_ptr(ctl + 0x20) : 0;
        int32_t nsets = 0;
        if (!sets || !coop_rd(ctl + 0x18, &nsets, 4) || nsets <= 0 || nsets > 64) nsets = 0;
        for (int j = 0; j < q.n; j++) {   // (as main+0x2571558 does: an entry off the free list, filled, on the list)
            // (only an entity the copy's own physics has: main+0x1b94030 matches the number against the first word of
            // each of its entity sets, [ctl+0x20] ([ctl+0x18] of them) [read]; and a vector finite and under DYNB_MAX_V,
            // the bodies' speed. One that fails is not put, counted)
            float vl = sqrtf(q.e[j].v[0] * q.e[j].v[0] + q.e[j].v[1] * q.e[j].v[1] + q.e[j].v[2] * q.e[j].v[2]);
            int known = 0;
            for (int k2 = 0; k2 < nsets && !known; k2++) {
                uint64_t sp = coop_rd_ptr(sets + 8ull * (uint32_t)k2);
                uint32_t sid = 0;
                known = sp > 0x10000 && coop_rd(sp, &sid, 4) && sid == q.e[j].ent;
            }
            if (!known || !isfinite(vl) || vl > DYNB_MAX_V) { atomic_fetch_add(&n_dynb_bad, 1); continue; }
            int32_t n = 0, cap = 0;
            uint64_t arr = coop_rd_ptr(rg + 0x1a8), fe = coop_rd_ptr(rg + 0x1b0);
            if (!arr || fe < 0x10000 || !coop_rd(rg + 0x1a0, &n, 4) || !coop_rd(rg + 0x1a4, &cap, 4) || n < 0 || n >= cap) break;
            uint64_t next = coop_rd_ptr(fe);
            memcpy((void *)(uintptr_t)(rg + 0x1b0), &next, 8);
            memcpy((void *)(uintptr_t)fe, &q.e[j], sizeof q.e[j]);
            memcpy((void *)(uintptr_t)(arr + 8ull * (uint32_t)n), &fe, 8);
            n++, memcpy((void *)(uintptr_t)(rg + 0x1a0), &n, 4);
            put++;
        }
        atomic_fetch_add(&n_dynb_put, (uint32_t)put);
        dynb_line(put == q.n ? "(copy) given its owner's pieces made dynamic" : "(copy) given its owner's pieces made dynamic, its list full", actor, &q);
    }
}

// The model phase (main+0x245030, x0 the actor). A shown copy's runs with tl_copy_phase set, here if no one below runs it.
// Each enemy's first entry of a frame (not the phase's own re-entries below) carries its death's pieces first: "A
// death's pieces made dynamic".
static int en_pose_phase_run(Cpu *c, uint64_t addr);
int en_pose_phase(Cpu *c, uint64_t addr) {
    static __thread int db_deep;
    if (db_deep || tl_copy_phase || addr != MOD_MAIN_BASE + 0x245030 || !coop_enemy_new() || !dynb_on()) return en_pose_phase_run(c, addr);
    uint64_t actor = c->x[0];
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    int st = m ? atomic_load_explicit(&m->state, memory_order_relaxed) : EM_FREE;
    if (st == EM_OWNED) dynb_own(actor, m);
    else if (st == EM_COPY) dynb_copy(actor, m);
    db_deep = 1;
    int r = en_pose_phase_run(c, addr);
    db_deep = 0;
    return r;
}
static int en_pose_phase_run(Cpu *c, uint64_t addr) {
    if (tl_copy_phase || addr != MOD_MAIN_BASE + 0x245030 || !coop_enemy_new()) return en_pose_phase_in(c, addr);
    uint64_t actor = c->x[0];
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY || !track_copy_on()) return en_pose_phase_in(c, addr);
    tl_copy_phase = actor;
    int r = en_pose_phase_in(c, addr);
    if (!r) { c->pc = addr; rt_dispatch(c); r = 1; }   // (the phase as the game runs it, inside the copy's mark)
    tl_copy_phase = 0;
    { uint64_t r0 = c->x[0]; bone_bodies(c, actor, m); c->x[0] = r0; }   // (after its warp placed its bodies: "A copy's bone-bound bodies")
    return r;
}
static int en_pose_phase_in(Cpu *c, uint64_t addr) {
    static __thread int deep;
    static __thread uint8_t pa[POSE_MAX], pb[POSE_MAX];
    if (deep || addr != MOD_MAIN_BASE + 0x245030 || !coop_enemy_new() || pose_off()) return 0;
    uint64_t actor = c->x[0], now = plat_now_ns();
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    diag_enter(m);
    if (m && atomic_load_explicit(&m->state, memory_order_relaxed) == EM_OWNED) {   // this game's own: the phase, then its bones are kept to send
        uint64_t rg = coop_rd_ptr(en_comps(actor) + 0x3e8);
        int32_t rs = 0;
        int rag = (rg && coop_rd(rg + 0x20, &rs, 4) && rs) || pose_stream(m);
        if (pose_test() && pose_stream(m)) atomic_fetch_add(&pk_phase[(m - en_map) & 4095], 1);
        if (!rag && look_off()) return 0;
        deep = 1, c->pc = addr;
        rt_dispatch(c);
        deep = 0;
        uint64_t r0 = c->x[0];
        own_sample(actor, m);   // (test: its bones at the stream's sample, for the probe)
        if (rag) en_pose_precalc(actor, m);
        if (rag && pose_stream(m)) rebuild_test(c, actor, m, 0), rebuild_test(c, actor, m, 1);
        if (!look_off()) look_read(actor, m);
        c->x[0] = r0;
        return 1;
    }
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY) return 0;
    int ecell = (int)(m - en_map) & 4095;
    int strm = (!m->show_rag || ragt_on()) && pose_stream_in(m) && (pose_fresh(m, now) || (ease_on() && ease_w[ecell] > 0));   // (its owner's whole pose came: put as a ragdoll's; or it is easing off it)
    int fresh_in = strm && pose_fresh(m, now);
    if (!m->show_rag && !strm) {   // (no ragdoll pose: its owner's looks, when stated; and a request's bone, when on: bone_rec_on)
        int cell = (int)(m - en_map), fresh = 0;
        // (the request applied needs its kind's unit let run, TOTK_COOP_EN_BB_UNIT; the owner's record of its bone does not:
        // it is put whenever the owner stated one)
        int unit = atomic_load_explicit(&m->unit_ctrl, memory_order_relaxed) && bm_on(), brec = en_bone_rec_on() && m->show_brn >= 0;
        if (!look_off()) {
            plat_mutex_lock(&lk_lk);
            fresh = lk_in[cell & 4095].n && now - lk_in[cell & 4095].ns < 300000000ull;
            plat_mutex_unlock(&lk_lk);
        }
        if (!fresh && !unit && !brec) { atomic_fetch_add(&lk_n[cell & 4095][2], 1); return 0; }
        if (fresh && look_pre_on()) lkp.actor = actor, lkp.model = enemy_model(actor), lkp.m = m, lkp.done = 0;
        // (the model marked changed before its phase, so the phase's push runs and takes the looks: its gate,
        // L_7000245928 in main+0x245030, skips the push when model+0x240 bit 0 is clear and no unit is marked, which a
        // copy whose own clip moved nothing that frame was, and its tracked bodies kept older finals. In the fort run
        // build/talus-on12 a third of the Talus copy's frames in its attack had no push, and its deck lagged its owner's
        // by about a second. Nothing in the phase clears the bit before that gate [read])
        if (lkp.model) ST8(lkp.model + 0x240, LD8(lkp.model + 0x240) | 1);
        deep = 1, c->pc = addr;
        rt_dispatch(c);
        deep = 0;
        uint64_t r0 = c->x[0];
        int lk_done = lkp.model ? lkp.done : 0;
        lkp.model = 0;
        if (lk_done > 0) atomic_fetch_add(&n_lk_pre, 1);
        atomic_fetch_add(&lk_n[cell & 4095][!fresh ? 2 : lk_done > 0 ? 0 : 1], 1);   // (its looks: at the push, after the phase, none fresh)
        if (unit) bm_apply(c, actor, m);
        if (brec) bone_req_put(c, actor, m);
        if (brec || unit) diag_put(actor, m);
        if (fresh && !lk_done) look_put(c, actor, m);   // (the phase made no push of its own: written after it, as before)
        c->x[0] = r0;
        return 1;
    }
    float f = 1;
    int have = 0;
    uint32_t seq = 0;
    plat_mutex_lock(&pose_lk);
    PoseSlot *s = pose_init ? slot_of((int)(m - en_map), 0) : NULL;
    if (s && s->in_n && now - s->in_last < 300000000ull && !strm) {
        // (a ragdoll's: its two newest, shown one interval late, so it is always between two, as since the ragdoll put
        // was measured at 2.3 cm [enemy-sync.md "Ragdoll"])
        int ib = (s->in_n - 1) % POSE_RING, ia = s->in_n > 1 ? (s->in_n - 2) % POSE_RING : ib;
        uint64_t span = s->in_ns[ib] - s->in_ns[ia];
        memcpy(pa, s->in[ia], POSE_MAX), memcpy(pb, s->in[ib], POSE_MAX);
        f = span ? (float)((double)(now - s->in_ns[ib]) / (double)span) : 1;
        if (f > 1) f = 1;
        have = 1, seq = s->in_seq;
        // (test: stamped as the streamed put is, T against the older pose marked -2, so the probe does not read a copy
        // put by this branch as unstreamed: the Ice Lizalfos' copy in build/rx-liz was put every frame for 23 s while the
        // probe read no put, its owner's ragdoll stated for part of it)
        if (pose_test()) {
            typeof(put_dbg[0]) *d = &put_dbg[(m - en_map) & 4095];
            d->frame = coop_sess_frame_no(), d->ta_ms = -2, d->span_ms = (float)((double)span / 1e6), d->f = f, d->t_ns = 0;
            d->T_ns = atomic_load_explicit(&pose_T[(m - en_map) & 4095], memory_order_relaxed), d->D_ns = s->in_t[ia] + (int64_t)((double)(s->in_t[ib] - s->in_t[ia]) * f);
            atomic_fetch_add(&rx_rag[(m - en_map) & 4095], 1);
        }
    } else if (s && s->in_n && (now - s->in_last < 300000000ull || (strm && ease_on() && ease_w[ecell] > 0))) {
        // (a streamed kind's: the two poses around the owner's instant T its copy shows, as the states are blended; past
        // the newest, the newest; before the oldest kept, the oldest. Shown by arrival, as a ragdoll's, the Molduga's
        // copy stood a steady 0.2 to 0.3 m off its owner at its lag [seen: the Sandworm repros, 2026-11-21])
        int64_t T = atomic_load_explicit(&pose_T[(m - en_map) & 4095], memory_order_relaxed);
        int n = s->in_n < POSE_RING ? s->in_n : POSE_RING, ia = -1, ib = -1, io = -1, inw = -1;
        for (int k = 0; k < n; k++) {
            int64_t t = s->in_t[k];
            if (t <= T && (ia < 0 || t > s->in_t[ia])) ia = k;
            if (t > T && (ib < 0 || t < s->in_t[ib])) ib = k;
            if (io < 0 || t < s->in_t[io]) io = k;
            if (inw < 0 || t > s->in_t[inw]) inw = k;
        }
        // Past the newest pose, its motion runs on from the two newest, as the root runs on at its stated pace past the
        // newest state, for at most POSE_RUNON_NS. Held at the newest, a copy whose owner's frames went to 40 ms drew
        // each pose up to 40 ms late and then jumped to the next, bone 5 of a Talus 0.2 to 1.3 m off frame by frame
        // while its root ran on (the tester's Talus play, game B's first second as owner at about 25 fps,
        // build/sessions/20261122-181507: A's motion line "19 run on at a stated pace"). TOTK_COOP_EN_POSE_RUNON=0: held.
        float f_max = 1;
        if (T && ia >= 0 && ib < 0 && runon_on()) {   // (a ragdoll's too: a thrown body goes on as it went)
            int i2 = -1;
            for (int k = 0; k < n; k++) if (k != inw && s->in_t[k] < s->in_t[inw] && (i2 < 0 || s->in_t[k] > s->in_t[i2])) i2 = k;
            int64_t sp = i2 >= 0 ? s->in_t[inw] - s->in_t[i2] : 0;
            if (sp > 0 && sp <= 80000000) ia = i2, ib = inw, f_max = 1.f + (float)((double)POSE_RUNON_NS / (double)sp), atomic_fetch_add(&n_runon, 1);
            else ia = ib = inw;
        } else if (!T || (ia >= 0 && ib < 0)) ia = ib = inw;
        else if (ia < 0) ia = ib = io;
        memcpy(pa, s->in[ia], POSE_MAX), memcpy(pb, s->in[ib], POSE_MAX);
        f = ib != ia && s->in_t[ib] > s->in_t[ia] ? (float)((double)(T - s->in_t[ia]) / (double)(s->in_t[ib] - s->in_t[ia])) : 1;
        if (pose_test() && m->show_rag && atomic_fetch_add(&csum_said, 1) < 6000) {
            int la = pose_len_of(pa), lb = pose_len_of(pb);
            int16_t ei = atomic_load(&m->en);
            rt_log("coop: en: pose: csum: put %016llx frame %u T %lld a %d ns %lld csum %08x b %d ns %lld csum %08x f %.2f (blend at T)", ei >= 0 ? (unsigned long long)en_tab[ei].id.a : 0ull, coop_sess_frame_no(), (long long)T,
                   ia, (long long)s->in_t[ia], la ? pose_csum(pa, la) : 0, ib, (long long)s->in_t[ib], lb ? pose_csum(pb, lb) : 0, f);
        }
        if (f > f_max) f = f_max;
        if (f < 0) f = 0;
        if (ease_on()) {   // (the stream's share steps toward 1 while its pose holds T, toward 0 while it is stale)
            double stale_ms = T > s->in_t[inw] ? (double)(T - s->in_t[inw]) / 1e6 : 0;
            // (never off a ragdoll's: its own clips cannot be its owner's thrown body. Eased onto its own death clip while
            // its owner's ragdoll flew metres, a Bokoblin copy drew 1.8 to 4.5 m off it, its stream 60 to 100 ms stale as
            // both games fell to 18 to 20 fps at seven deaths; the tester's Moblin play, build/sessions/20261122-192216)
            float want = (fresh_in && stale_ms <= 33.0) || (m->show_rag && fresh_in) ? 1.f : 0.f, w = ease_w[ecell];
            // (held where it stands once there: stepped down when want and w were both 1, the share went 1 and 0.875 frame by
            // frame, and every streamed copy drew 12 % of its own clip every other frame; a Molduga, its own sand offset
            // metres off, stood 1.0 m off its owner in half its frames, survey-builder's build/gate5/Sandworm, 2026-11-22)
            w = want > w ? (w + 0.125f > 1 ? 1 : w + 0.125f) : want < w ? (w - 0.125f < 0 ? 0 : w - 0.125f) : w;
            ease_w[ecell] = w;
            if (w <= 0) { plat_mutex_unlock(&pose_lk); return 0; }   // (its own clips alone: the phase as the game runs it)
            put_w = w;
            if (pose_test()) ease_dbg[ecell].frame = coop_sess_frame_no(), ease_dbg[ecell].w = w;
            memset(ease_lk_on, 0, sizeof ease_lk_on);
            if (w < 1 && !look_off()) {   // (the owner's looks, fresh as look_put takes them)
                plat_mutex_lock(&lk_lk);
                int ln = lk_in[ecell].n && plat_now_ns() - lk_in[ecell].ns < 300000000ull ? lk_in[ecell].n : 0;
                for (int j = 0; j < ln && j < EN_LK_N; j++) {
                    uint8_t bj = lk_in[ecell].b[j];
                    const float *qq = lk_in[ecell].q[j];
                    float len = sqrtf(qq[0] * qq[0] + qq[1] * qq[1] + qq[2] * qq[2] + qq[3] * qq[3]);
                    if (!(len > 0.5f && len < 2.f)) continue;   // (bj is a byte: always under PUP_BONES)
                    for (int k = 0; k < 4; k++) ease_lk_q[bj][k] = qq[k] / len;
                    ease_lk_on[bj] = 1;
                }
                plat_mutex_unlock(&lk_lk);
            }
        }
        if (pose_test()) {
            typeof(put_dbg[0]) *d = &put_dbg[(m - en_map) & 4095];
            d->frame = coop_sess_frame_no(), d->ta_ms = (float)((double)(T - s->in_t[ia]) / 1e6), d->span_ms = (float)((double)(s->in_t[ib] - s->in_t[ia]) / 1e6), d->f = f, d->t_ns = T;
            d->T_ns = T, d->D_ns = s->in_t[ia] + (int64_t)((double)(s->in_t[ib] - s->in_t[ia]) * f);
            if (m->show_rag) d->span_ms = -1 - d->span_ms;   // (a ragdoll stated, blended at T all the same: TOTK_COOP_EN_POSE_RAGT; -1 - span)
        }
        have = 1, seq = s->in_seq;
    }
    plat_mutex_unlock(&pose_lk);
    if (!have) return 0;
    int pre_on = strm && prepush_on();
    if (pre_on) pre.actor = actor, pre.model = enemy_model(actor), pre.pa = pa, pre.pb = pb, pre.f = f, pre.m = m, pre.done = 0, trk.model = 0;
    // (the put after the phase, measured too, TOTK_COOP_EN_TEST_POSE=1: the sensors aim at the copy's own finals in the
    // phase, and what is drawn is the stream put after it; the gap between them is what the pre-push removes)
    else if (strm && pose_test()) trk.model = enemy_model(actor), trk.n = 0;
    deep = 1, c->pc = addr;
    rt_dispatch(c);
    deep = 0;
    uint64_t r0 = c->x[0];
    int done = pre_on && pre.done;
    pre.model = 0;
    if (pose_test()) atomic_fetch_add(&rx_put[(m - en_map) & 4095], 1);
    if (done) atomic_fetch_add(&n_put, 1), atomic_fetch_add(&n_prepush, 1), atomic_store(&put_seq[(m - en_map) & 4095], f >= 1 ? seq : 0), diag_put(actor, m);
    else if (coop_enemy_bones_put(c, actor, pa, pb, f, 1)) atomic_fetch_add(&n_put, 1), atomic_fetch_add(&n_prepush_missed, pre_on ? 1 : 0), atomic_store(&put_seq[(m - en_map) & 4095], f >= 1 ? seq : 0), diag_put(actor, m);
    else atomic_fetch_add(&n_miss, 1);
    put_w = 1;   // (the ease's share is this copy's alone)
    if (pose_test() && have) wp_note(actor);   // (test: its held weapon, to be measured in its own placement)
    trk_judge(m);   // (after the put: the targets read in the phase against the bones as drawn; nothing when not armed)
    if (strm) rebuild_test(c, actor, m, 2);   // (test: what the copy draws against its records after the put)
    if (pose_test() && m->show_rag) {   // (test: the probe's bones at the end of this phase, its owner in a ragdoll; the
        // per-frame line reads the same probe at the next phase 0: equal, nothing wrote them between; apart, something
        // did. PLAN.md "Stal heads and a Stal body's collapse" 2)
        static _Atomic int said;
        float pb_[24];
        if (atomic_fetch_add(&said, 1) < 3000 && coop_enemy_pose_probe(actor, pb_) == 3)
            rt_log("coop: en: pose: test: phase end: frame %u copy %llx: %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f (put f %.2f, %s)", coop_sess_frame_no(), (unsigned long long)actor,
                   pb_[0], pb_[1], pb_[2], pb_[3], pb_[4], pb_[5], pb_[6], pb_[7], pb_[8], f, done ? "pre-push" : "after the phase");
    }
    c->x[0] = r0;
    return 1;
}


// (test) The copy's calc start: what its skeleton holds after the last frame's put.
void en_pose_copy_precalc(uint64_t actor, EnCell *m) {
    uint32_t seq = pose_test() ? atomic_exchange(&put_seq[(m - en_map) & 4095], 0) : 0;
    if (seq) pose_say("shown", actor, seq, m);
}
