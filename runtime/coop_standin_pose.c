// The players' body poses and the stand-in that shows them: moved out of coop_world.c as it was
// (docs/coop/enemy-sync.md B.28: the world file is taken apart so the older enemy sync in it can go). Nothing
// here is the enemy sync's.
#include <math.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "coop_far.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_notices.h"
#include "coop_world_int.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_players.h"
#include "coop_standin_pose.h"
#include "coop_world.h"

// ---- body poses: each player's body pose goes to the others as a POSE packet and is put on
// their copy of that player's Link right after main+0x283c750 (the world-matrix writer); that copy gets no input
// (coop_players.c), so it does nothing in this game (2026-11-05).
// Packet: u16 bone count, u16 0, then per bone 12 bytes: the rotation as the smallest three of its quaternion
// (3 x s16, the dropped component's index in the low 2 bits of the first) and the position in model space
// (3 x s16, 1/4096 m).
static int16_t coop_pose_q16(float v, float scale) {
    float x = v * scale;
    return (int16_t)(x > 32767 ? 32767 : x < -32767 ? -32767 : x);
}
// The body's input pose, as main+0x283c750 (x0 the pose, x1 the SkeletonObj it writes) takes it: u16 bone count at
// pose +0xa, [pose] the bones, 0x50 each: +0x00 scale (3 floats), +0x10 translation, +0x20 and +0x30 the first two
// rows of the rotation (the third is their cross product), +0x40 left alone (2026-11-05).
// Packet: u16 bones, u16 scaled count, then per bone 12 bytes: the rotation's smallest three quaternion components
// (3 x s16, the dropped one's index in the low 2 bits of the first) and the translation (3 x s16, 1/4096 m); then
// per bone whose scale is not 1: u16 index + 3 floats.
#define POSE_IN_STRIDE 0x50
// This Link's latest packed pose (from the hook, any thread) and the tick that sends it. pose_latest_gen counts the
// packs (pose_lock): the tick sends a pose only when it was packed since the last send. The tick (coop_tick, from
// GetNpadStates) runs twice a frame and the pack once (the model phase, slot 50), so it sent every pose twice, and
// the receiver kept the second as a new pose at a later arrival time (pose_hist_take): the stand-in held each pose
// for half its frame, and half the POSE bytes were repeats (survey records, 117 POSE datagrams/s at 59.9 fps).
static uint8_t pose_latest[COOP_POSE_MAX];
static _Atomic int pose_latest_len;
static uint32_t pose_latest_gen;
static PlatMutex pose_lock = PLAT_MUTEX_INIT;
// The co-op Links' body skeletons and their players' net ids, cached once a tick for the writer hook.
static _Atomic uint64_t puppet_skel[COOP_MAX_PLAYERS], puppet_pose[COOP_MAX_PLAYERS];
static _Atomic int puppet_id[COOP_MAX_PLAYERS], puppet_n;
// Proxy mode: the input pose object main+0x283c750 was last called with for a co-op Link's body skeleton (kept from
// before its update stopped; the proxy driver calls the writer with it). 0: not seen yet.
static _Atomic uint64_t my_body_skel;
static void coop_link_pose_wire_say(void);
void coop_puppet_tick(uint64_t me) {
    uint64_t s0 = me;
    for (int i = 0; i < 8 && s0; i++) s0 = coop_rd_ptr(s0 + coop_skel_path[i]);
    atomic_store(&my_body_skel, s0 && coop_is_skeleton(s0) ? s0 : 0);
    static uint8_t pkt[COOP_POSE_MAX];
    static uint32_t sent_gen;
    static uint64_t said_ns, sent_ns;
    static unsigned ticks, sends, keeps;
    // A keep-alive: the latest pose again when none was packed for 250 ms. A menu or a pause stops the model phase
    // (no pack) while GetNpadStates still ticks; with nothing sent, the other game's pose went past its 2 s age
    // (coop_standin_put_pose) and the stand-in fell back to its own clips. It also stands in for a lost pose.
    uint64_t now_ns = plat_now_ns();
    plat_mutex_lock(&pose_lock);
    int len = atomic_load(&pose_latest_len);
    uint32_t gen = pose_latest_gen;
    int fresh = len && gen != sent_gen, keep = len && !fresh && now_ns - sent_ns >= 250000000ull;
    if (fresh || keep) memcpy(pkt, pose_latest, len), sent_gen = gen;
    plat_mutex_unlock(&pose_lock);
    if (fresh || keep) coop_net_pose_send(pkt, len, keep), sent_ns = now_ns, sends++, keeps += keep;
    ticks++;
    {   // every 10 s: the ticks, the packs and the poses sent (each pack sent once, and the keep-alives)
        static uint32_t gen_said;
        uint64_t now = plat_now_ns();
        if (!said_ns) said_ns = now, gen_said = gen;
        else if (now - said_ns >= 10000000000ull) {
            rt_log("coop: pose: %u ticks, %u packed, %u sent (%u of them keep-alives) in %.1f s", ticks, gen - gen_said, sends, keeps, (now - said_ns) / 1e9);
            coop_link_pose_wire_say();
            said_ns = now, gen_said = gen, ticks = sends = keeps = 0;
        }
    }
    uint64_t acts[COOP_MAX_PLAYERS];
    int ids[COOP_MAX_PLAYERS], n = coop_player_actors(acts, ids, COOP_MAX_PLAYERS);
    for (int i = 0; i < n; i++) {
        uint64_t s = acts[i];
        for (int k = 0; k < 8 && s; k++) s = coop_rd_ptr(s + coop_skel_path[k]);
        uint64_t sk = s && coop_is_skeleton(s) ? s : 0;
        if (sk != atomic_load(&puppet_skel[i])) atomic_store(&puppet_pose[i], 0);
        atomic_store(&puppet_skel[i], sk), atomic_store(&puppet_id[i], ids[i]);
    }
    atomic_store(&puppet_n, n);
    static int said;
    if (len && n && !said++) rt_log("coop: puppet mode: poses go out (%d bytes) and onto %d co-op Link(s)", len, n);
}
// From the hook on main+0x283c750, before it runs (x0 the input pose, x1 the skeleton): this Link's pose is packed
// for the network; a co-op Link's gets its player's latest. Returns 1 when x1 was a co-op Link's.
int coop_puppet_is_co_skeleton(uint64_t skel) {
    int n = atomic_load_explicit(&puppet_n, memory_order_relaxed);
    for (int i = 0; skel && i < n; i++)
        if (skel == atomic_load_explicit(&puppet_skel[i], memory_order_relaxed)) return 1;
    return 0;
}
// TOTK_COOP_POSE_LOG=<s>: for 3 s from that world time, bones 0..3's translation in each pose sent and put on.
static void pose_log(const char *what, uint64_t pose) {
    static double at = -2;
    if (at == -2) { const char *e = cfg_get("TOTK_COOP_POSE_LOG"); at = e ? atof(e) : -1; }
    double s = frame_step_world_us() / 1e6;
    if (at < 0 || s < at || s > at + 3) return;
    uint64_t arr = coop_rd_ptr(pose);
    float f[4][20];
    if (!arr || !coop_rd(arr, f, sizeof f)) return;
    rt_log("coop: pose %s %.3f s: b0 %.3f %.3f %.3f  b1 %.3f %.3f %.3f  b2 %.3f %.3f %.3f  b3 %.3f %.3f %.3f", what, s,
           f[0][4], f[0][5], f[0][6], f[1][4], f[1][5], f[1][6], f[2][4], f[2][5], f[2][6], f[3][4], f[3][5], f[3][6]);
}
// Proxy mode: the last POSE_HIST poses received from each player, decoded, with their arrival times, so the proxy
// shows the pose from the same moment as its position (coop_players.c owner_smoothed: PUPPET_DELAY_MS
// behind), blended between the two poses around it. With the newest pose put on as it came, the pose ran
// about 40 ms ahead of the position and moved in 30 Hz steps (tools/coop/top_compare.py on tour.txt, 2026-11-05).
#define POSE_HIST 8
#define POSE_HIST_BONES 160
typedef struct { uint64_t ns; int n, records; float q[POSE_HIST_BONES][4], t[POSE_HIST_BONES][3], sc[POSE_HIST_BONES][3]; } PoseRec;
static struct { PoseRec r[POSE_HIST]; unsigned count; uint64_t last_ns; } pose_hist[COOP_MAX_PLAYERS + 1];   // by net id
static PlatMutex hist_lock = PLAT_MUTEX_INIT;
static int pose_decode(const uint8_t *in, int len, PoseRec *r) {
    uint16_t n = 0, nsc = 0;
    if (len < 4) return 0;
    memcpy(&n, in, 2), memcpy(&nsc, in + 2, 2);
    int records = n >> 15;   // top bit: the skeleton's final local records (coop_proxy_pack_mine), not the input
    n &= 0x7fff;
    // (set only for a good packet: a bad one changed the entry the blend still used; code review, 2026-11-06)
    if (n == 0 || n > POSE_HIST_BONES || 4 + n * POSE_BONE > len) return 0;
    r->records = records;
    for (int b = 0; b < n; b++) {
        int16_t v[6];
        memcpy(v, in + 4 + b * POSE_BONE, POSE_BONE);
        int big = v[0] & 3;
        float sum = 0;
        for (int k = 0, j = 0; k < 4; k++) if (k != big) { r->q[b][k] = v[j++] / 32767.0f; sum += r->q[b][k] * r->q[b][k]; }
        r->q[b][big] = sum < 1 ? sqrtf(1 - sum) : 0;
        r->t[b][0] = v[3] / 4096.0f, r->t[b][1] = v[4] / 4096.0f, r->t[b][2] = v[5] / 4096.0f;
        r->sc[b][0] = r->sc[b][1] = r->sc[b][2] = 1;
    }
    for (int k = 0; k < nsc; k++) {
        int at = 4 + n * POSE_BONE + k * 14;
        if (at + 14 > len) break;
        uint16_t bi = 0;
        memcpy(&bi, in + at, 2);
        float sc[3];
        memcpy(sc, in + at + 2, 12);
        if (bi < n && fabsf(sc[0]) <= 100 && fabsf(sc[1]) <= 100 && fabsf(sc[2]) <= 100) memcpy(r->sc[bi], sc, 12);   // (a NaN is not taken)
    }
    r->n = n;
    return 1;
}
#define PUPPET_DELAY_MS 60   // how long after its owner a stand-in is posed without frame stamps (coop_players.c: its place too)
// Writes player id's pose at (now - delay) into the input pose object (pose; skel 0), or straight into a body
// skeleton's local records (skel; pose 0; the packets carry records then); 0 when there is none (bone count
// differs, none yet).
static int pose_put_delayed(int id, uint64_t pose, uint64_t skel) {
    uint16_t have = 0;
    uint64_t arr = pose ? coop_rd_ptr(pose) : skel ? coop_rd_ptr(skel + 0x18) : 0;
    if (!arr || !coop_rd(pose ? pose + 0xa : skel + 0x48, &have, 2) || id < 1 || id > COOP_MAX_PLAYERS) return 0;
    static __thread PoseRec out;
    uint64_t t = plat_now_ns() - (uint64_t)PUPPET_DELAY_MS * 1000000ull;
    int ok = 0;
    plat_mutex_lock(&hist_lock);
    unsigned cnt = pose_hist[id].count, n = cnt < POSE_HIST ? cnt : POSE_HIST;
    const PoseRec *a = NULL, *b = NULL;
    if (n) {
        const PoseRec *newest = &pose_hist[id].r[(cnt - 1) % POSE_HIST];
        if (t >= newest->ns || n == 1) a = b = newest;
        else
            for (unsigned i = 1; i < n && !a; i++) {
                const PoseRec *pb = &pose_hist[id].r[(cnt - i) % POSE_HIST], *pa = &pose_hist[id].r[(cnt - i - 1) % POSE_HIST];
                if (pa->ns <= t) a = pa, b = pb;
            }
        if (!a) a = b = &pose_hist[id].r[(cnt - n) % POSE_HIST];   // older than all kept: the oldest
    }
    if (a && a->n == have && b->n == have && a->records == !pose && b->records == !pose) {
        float f = b->ns > a->ns && t > a->ns ? (float)((double)(t - a->ns) / (double)(b->ns - a->ns)) : 1;
        if (f > 1) f = 1;
        if (a == b) f = 0;
        for (int i = 0; i < have; i++) {
            float dot = 0, l = 0;
            for (int k = 0; k < 4; k++) dot += a->q[i][k] * b->q[i][k];
            float sg = dot < 0 ? -1.0f : 1.0f;
            for (int k = 0; k < 4; k++) out.q[i][k] = a->q[i][k] * (1 - f) + b->q[i][k] * sg * f, l += out.q[i][k] * out.q[i][k];
            l = sqrtf(l);
            for (int k = 0; k < 4; k++) out.q[i][k] = l > 0 ? out.q[i][k] / l : k == 3;
            for (int k = 0; k < 3; k++) out.t[i][k] = a->t[i][k] + (b->t[i][k] - a->t[i][k]) * f, out.sc[i][k] = f < 0.5f ? a->sc[i][k] : b->sc[i][k];
        }
        out.n = have, ok = 1;
    }
    plat_mutex_unlock(&hist_lock);
    if (!ok) return 0;
    for (int i = 0; i < out.n; i++) {
        float x = out.q[i][0], y = out.q[i][1], z = out.q[i][2], w = out.q[i][3];
        if (!pose) {   // a local record (0x60): scale +0x10, the rotation's columns at +0x20 / +0x30 / +0x40, translation +0x50
            float *rec = (float *)(uintptr_t)(arr + (uint64_t)i * 0x60);
            float R[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 2 * (x * y + z * w), 1 - 2 * (x * x + z * z),
                          2 * (y * z - x * w), 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)};
            for (int k = 0; k < 3; k++) rec[4 + k] = out.sc[i][k], rec[20 + k] = out.t[i][k];
            for (int c = 0; c < 3; c++) for (int k = 0; k < 3; k++) rec[8 + c * 4 + k] = R[k * 3 + c];
            uint32_t w0;   // (word 0's bits of what the build leaves out, the turn and place, or the scale: cleared as the game clears them
            memcpy(&w0, rec, 4), w0 &= 0xf0ffffffu, memcpy(rec, &w0, 4);   // when it sets a record by hand, main+0x289620: coop_enemy_pose.c BONE_STILL)
            continue;
        }
        float e[16] = {out.sc[i][0], out.sc[i][1], out.sc[i][2], 0, out.t[i][0], out.t[i][1], out.t[i][2], 0,
                       1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 0,
                       2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), 0};
        memcpy((void *)(uintptr_t)(arr + i * POSE_IN_STRIDE), e, sizeof e);
    }
    return 1;
}
// Proxy mode: a newly arrived pose from player id goes into its history.
static void pose_hist_take(int id, const uint8_t *in, int len, uint64_t age) {
    if (id < 1 || id > COOP_MAX_PLAYERS) return;
    uint64_t at = plat_now_ns() - age;
    plat_mutex_lock(&hist_lock);
    uint64_t last = pose_hist[id].last_ns;
    if (at > last + 1000000ull || at + 1000000ull < last) {   // not the packet already kept (arrival times differ)
        PoseRec *r = &pose_hist[id].r[pose_hist[id].count % POSE_HIST];
        if (pose_decode(in, len, r)) r->ns = at, pose_hist[id].count++, pose_hist[id].last_ns = at;
    }
    plat_mutex_unlock(&hist_lock);
}
// Proxy mode: this Link's body skeleton's local records (+0x18, 0x60 a bone) as they stand at the start of its
// update phase main+0x257310 (the last frame's, after its IK and helper-bone steps), packed for sending as a POSE
// packet with the bone count's top bit set. The writer's input (what puppet mode sends) misses those steps, and a
// proxy does not run them: 30 bones differed between the two even standing still (TOTK_COOP_TEST_IKDIFF, 2026-11-05).
// The final bone matrices (skeleton +0x20, 0x40 a bone: rows 0..2 the rotation of a row-vector matrix, row 3 the
// translation) also carry steps that write them after the local records are built: feet put on stairs, a hand put
// on a wall (the owner's body top 1.55 m on the stairs and 1.90 m at the shrine wall against its proxy's 1.60 m,
// tools/coop/top_compare.py, 2026-11-05). So the records sent are made from the final matrices: each bone's
// rotation and translation relative to its parent's final matrix. The parents are found once on this Link: for each
// bone, the earlier bone whose final matrix times this bone's record gives this bone's final matrix most closely.
// Column-form here: A[r][c] = m[c * 4 + r], t = m[12..14]; a record's rotation R[r][c] = rec[8 + c * 4 + r].
static int bone_parent[POSE_HIST_BONES], parents_n;   // parents_n: bones whose parent is known (0: not yet)
static void coop_pose_w_of(const float *m, float A[3][3], float t[3]) {
    for (int r = 0; r < 3; r++) { t[r] = m[12 + r]; for (int c = 0; c < 3; c++) A[r][c] = m[c * 4 + r]; }
}
static void r_of(const float *rec, float R[3][3]) {
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) R[r][c] = rec[8 + c * 4 + r];
}
static int coop_pose_inv3(const float a[3][3], float o[3][3]) {
    float d = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
              a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
    if (fabsf(d) < 1e-12f) return 0;
    float id = 1 / d;
    o[0][0] = (a[1][1] * a[2][2] - a[1][2] * a[2][1]) * id, o[0][1] = (a[0][2] * a[2][1] - a[0][1] * a[2][2]) * id, o[0][2] = (a[0][1] * a[1][2] - a[0][2] * a[1][1]) * id;
    o[1][0] = (a[1][2] * a[2][0] - a[1][0] * a[2][2]) * id, o[1][1] = (a[0][0] * a[2][2] - a[0][2] * a[2][0]) * id, o[1][2] = (a[0][2] * a[1][0] - a[0][0] * a[1][2]) * id;
    o[2][0] = (a[1][0] * a[2][1] - a[1][1] * a[2][0]) * id, o[2][1] = (a[0][1] * a[2][0] - a[0][0] * a[2][1]) * id, o[2][2] = (a[0][0] * a[1][1] - a[0][1] * a[1][0]) * id;
    return 1;
}
// How far bone i's final matrix is from parent p's final matrix times bone i's record (rotation and scale, translation).
static float coop_pose_fk_error(const float (*w)[16], const float (*rec)[24], int i, int p) {
    float Ap[3][3], tp[3], Ai[3][3], ti[3], R[3][3];
    coop_pose_w_of(w[p], Ap, tp), coop_pose_w_of(w[i], Ai, ti), r_of(rec[i], R);
    float e = 0;
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            float v = 0;
            for (int k = 0; k < 3; k++) v += Ap[r][k] * R[k][c];
            v *= rec[i][4 + c];
            e = fmaxf(e, fabsf(v - Ai[r][c]));
        }
        float tv = tp[r];
        for (int k = 0; k < 3; k++) tv += Ap[r][k] * rec[i][20 + k];
        e = fmaxf(e, fabsf(tv - ti[r]));
    }
    return e;
}
static void find_parents(int n, const float (*w)[16], const float (*rec)[24]) {
    int good = 0;
    float worst = 0;
    for (int i = 1; i < n; i++) {
        int best = 0;
        float be = 1e9f;
        for (int p = 0; p < i; p++) {
            float e = coop_pose_fk_error(w, rec, i, p);
            if (e < be) be = e, best = p;
        }
        bone_parent[i] = best;
        if (be < 2e-3f) good++;
        else if (be > worst) worst = be;
    }
    bone_parent[0] = -1;
    static int tries;
    // Kept once nearly all bones match (the rest are the ones later steps moved this frame); else tried again.
    if (good >= (n - 1) * 3 / 4 || ++tries > 600) parents_n = n;
    if (parents_n || tries % 120 == 1)
        rt_log("coop: proxy: bone parents %s: %d of %d bones match their parent within 2 mm (worst other %.3f)",
               parents_n ? "found" : "not yet", good, n - 1, worst);
}
void coop_proxy_pack_mine(uint64_t me) {
    uint64_t sk = me;
    for (int i = 0; i < 8 && sk; i++) sk = coop_rd_ptr(sk + coop_skel_path[i]);
    uint16_t n = 0;
    uint64_t recs = sk ? coop_rd_ptr(sk + 0x18) : 0;
    static float rec[POSE_HIST_BONES][24], w[POSE_HIST_BONES][16];
    static uint8_t out[COOP_POSE_MAX];
    uint64_t wm = sk ? coop_rd_ptr(sk + 0x20) : 0;
    if (!recs || !wm || !coop_rd(sk + 0x48, &n, 2) || n == 0 || n > POSE_HIST_BONES || 4 + n * POSE_BONE > COOP_POSE_MAX ||
        !coop_rd(recs, rec, (size_t)n * 0x60) || !coop_rd(wm, w, (size_t)n * 0x40))
        return;
    for (int i = 0; i < n; i++) {   // (a scale this game's build leaves out is none: it would be told, and drawn on the stand-in)
        uint32_t w0;
        memcpy(&w0, &rec[i][0], 4);
        if ((w0 & 0x03000000u) == 0x03000000u) rec[i][4] = rec[i][5] = rec[i][6] = 1;
    }
    if (parents_n != n) find_parents(n, (const float (*)[16])w, (const float (*)[24])rec);
    if (parents_n == n)   // each record from the final matrices: R = Ap^-1 Ai S^-1, t = Ap^-1 (ti - tp)
        for (int i = 1; i < n; i++) {
            float Ap[3][3], tp[3], Ai[3][3], ti[3], Ip[3][3];
            coop_pose_w_of(w[bone_parent[i]], Ap, tp), coop_pose_w_of(w[i], Ai, ti);
            if (!coop_pose_inv3(Ap, Ip)) continue;
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 3; c++) {
                    float v = 0;
                    for (int k = 0; k < 3; k++) v += Ip[r][k] * Ai[k][c];
                    float sc = rec[i][4 + c];
                    rec[i][8 + c * 4 + r] = fabsf(sc) > 1e-6f ? v / sc : v;
                }
            }
            for (int r = 0; r < 3; r++) {
                float v = 0;
                for (int k = 0; k < 3; k++) v += Ip[r][k] * (ti[k] - tp[k]);
                rec[i][20 + r] = v;
            }
        }
    int at = 4 + n * POSE_BONE, nsc = 0;
    for (int b = 0; b < n; b++) {
        const float *f = rec[b];
        // R (rows) from the record's columns
        float r00 = f[8], r01 = f[12], r02 = f[16], r10 = f[9], r11 = f[13], r12 = f[17], r20 = f[10], r21 = f[14], r22 = f[18];
        float q[4], trc = r00 + r11 + r22;
        if (trc > 0) { float s = sqrtf(trc + 1) * 2; q[3] = s / 4, q[0] = (r21 - r12) / s, q[1] = (r02 - r20) / s, q[2] = (r10 - r01) / s; }
        else if (r00 > r11 && r00 > r22) { float s = sqrtf(1 + r00 - r11 - r22) * 2; q[3] = (r21 - r12) / s, q[0] = s / 4, q[1] = (r01 + r10) / s, q[2] = (r02 + r20) / s; }
        else if (r11 > r22) { float s = sqrtf(1 + r11 - r00 - r22) * 2; q[3] = (r02 - r20) / s, q[0] = (r01 + r10) / s, q[1] = s / 4, q[2] = (r12 + r21) / s; }
        else { float s = sqrtf(1 + r22 - r00 - r11) * 2; q[3] = (r10 - r01) / s, q[0] = (r02 + r20) / s, q[1] = (r12 + r21) / s, q[2] = s / 4; }
        float len = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        int big = 0;
        for (int k = 0; k < 4; k++) { q[k] = len > 0 ? q[k] / len : (k == 3); if (fabsf(q[k]) > fabsf(q[big])) big = k; }
        float sign = q[big] < 0 ? -1.0f : 1.0f;
        int16_t v[6];
        for (int k = 0, j = 0; k < 4; k++) if (k != big) v[j++] = coop_pose_q16(q[k] * sign, 32767.0f);
        v[0] = (int16_t)((v[0] & ~3) | big);
        v[3] = coop_pose_q16(f[20], 4096), v[4] = coop_pose_q16(f[21], 4096), v[5] = coop_pose_q16(f[22], 4096);
        memcpy(out + 4 + b * POSE_BONE, v, POSE_BONE);
        if (fabsf(f[4] - 1) > 1e-3f || fabsf(f[5] - 1) > 1e-3f || fabsf(f[6] - 1) > 1e-3f) {
            if (at + 14 > COOP_POSE_MAX) return;
            uint16_t bi = (uint16_t)b;
            memcpy(out + at, &bi, 2), memcpy(out + at + 2, f + 4, 12), at += 14, nsc++;
        }
    }
    uint16_t hdr = (uint16_t)(n | 0x8000), ns = (uint16_t)nsc;
    memcpy(out, &hdr, 2), memcpy(out + 2, &ns, 2);
    plat_mutex_lock(&pose_lock);
    memcpy(pose_latest, out, at), atomic_store(&pose_latest_len, at), pose_latest_gen++;
    plat_mutex_unlock(&pose_lock);
}
// A PlayerPuppet stand-in, after its model phase (coop_players.c): its owner's final skeleton records (coop_proxy_pack_mine:
// from the final matrices, so after the owner's arm and hand corrections) at the delayed moment straight into the
// stand-in's body skeleton; the caller then pushes its model, which makes the world matrices from them and puts its
// items on their bones. The clips the stand-in plays (coop_anim_apply) leave every hold a little off and a two-handed
// weapon's left hand off its grip: those corrections are the Player's own, which the stand-in has not (the tester's
// session, 2026-11-08). 0: not done (no records from that player, or another bone count).
int coop_standin_put_pose(uint64_t skel, int id) {
    if (!skel || id < 1 || id > COOP_MAX_PLAYERS) return 0;
    static __thread uint8_t in[COOP_POSE_MAX];
    uint64_t age = 0;
    int len = coop_net_pose(id, in, sizeof in, &age);
    if (!len || age >= 2000000000ull) return 0;
    pose_hist_take(id, in, len, age);
    int ok = pose_put_delayed(id, 0, skel);
    static _Atomic int said, said_no;
    if (ok && atomic_fetch_add(&said, 1) == 0) rt_log("coop: stand-in: its owner's skeleton records go onto it");
    if (!ok && atomic_fetch_add(&said_no, 1) < 3) rt_log("coop: stand-in: its owner's records not put on (%d bytes)", len);
    return ok;
}
int coop_puppet_before_writer(uint64_t pose, uint64_t skel) {
    if (skel && skel == atomic_load_explicit(&my_body_skel, memory_order_relaxed)) return 0;   // (coop_proxy_pack_mine sends this Link's records)
    int n = atomic_load_explicit(&puppet_n, memory_order_relaxed);
    for (int i = 0; skel && i < n; i++) {
        if (skel != atomic_load_explicit(&puppet_skel[i], memory_order_relaxed)) continue;
        uint64_t was = atomic_exchange(&puppet_pose[i], pose);
        static _Atomic int said_obj;
        if (was != pose && atomic_fetch_add(&said_obj, 1) < 4) rt_log("coop: puppet: input pose object %llx for skeleton %llx", (unsigned long long)pose, (unsigned long long)skel);
        static __thread uint8_t in[COOP_POSE_MAX];
        uint64_t age = 0;
        int len = coop_net_pose(atomic_load(&puppet_id[i]), in, sizeof in, &age);
        int ok = 0;
        {   // the pose from the same moment as the stand-in's position
            if (len && age < 2000000000ull) pose_hist_take(atomic_load(&puppet_id[i]), in, len, age);
            ok = len && age < 2000000000ull && pose_put_delayed(atomic_load(&puppet_id[i]), pose, 0);
        }
        if (ok) pose_log("on", pose);
        static _Atomic int said_u, said_f;
        uint16_t have = 0, n2 = 0;
        coop_rd(pose + 0xa, &have, 2);
        if (len >= 2) memcpy(&n2, in, 2);
        if (ok && atomic_fetch_add(&said_u, 1) == 0) rt_log("coop: puppet: pose in (%d bytes, %u bones, %.0f ms old)", len, n2, age / 1e6);
        if (!ok && atomic_fetch_add(&said_f, 1) < 3) rt_log("coop: puppet: pose not put on (%d bytes, %u bones in it, %u here, %.0f ms old)", len, n2, have, age / 1e6);
        return 1;
    }
    return 0;
}

// ---- The Link's pose on the wire (net version 53) ---------------------------------------------------------------------
// The pose above (coop_proxy_pack_mine: u16 n | 0x8000, u16 scaled count, 12 bytes a bone, the scale list) took about
// 1550 bytes, 60 a second: 90 KB/s a game, half of all a game sent (the net read of 2026-11-25). On the wire it goes as
// the enemy poses do (coop_enemy_pose.c, "The pose on the wire"):
// - the rotation as the largest component's index and the other three at LP_B bits each (12: 0.7 mm at 2 m from the
//   root, against the translation's 1/4096 m);
// - a key pose carries every bone and becomes a reference: every LP_KEY_EVERY poses, at a new skeleton, and every
//   keep-alive (coop_puppet_tick: a menu sends only those, 4 a second, and each must stand alone); another pose names
//   a key and carries only the rotations and translations that differ from that key's;
// - the key a pose is told against is the newest the sender keeps that every other player holds. Each game's STATE
//   says, for each player, the newest key it holds of that player's and which of the 8 before it (NetState.pose_keys,
//   coop_link_pose_held), so a lost key costs only itself: with deltas told against the newest key sent, one lost key
//   refused the 5 poses after it, 1.4 to 1.8 % of the poses over 1.5 % loss, on top of the 1.5 % lost
//   (build\pose-wire-net, 2026-11-26). Until a key is held (a new stream, a round trip), the poses go as keys;
// - each side keeps LP_KEYS keys of a stream: a delta names a key about a round trip and a state's interval old (8:
//   a round trip up to about 0.7 s; 6 refused 0.6 % at 0.5 s, lp_test2.c).
// The state is the net thread's own (coop_link_pose_new at its start, freed at its end): a left session's thread may
// still run beside the new one's, and per-thread arrays would take its 300 KB in every thread of the game.
// Encoded and decoded in the net thread (coop_net.c), which sees every packet; the game polls only the latest, and would
// miss keys. The receiver turns the wire back into the pose above, so the history, the blend and the put are unchanged.
// Wire: u8 flags (bit 0 key, bit 1 an unkept key: whole, put on, not kept, id 0), u8 B, u16 key id, u16 n | 0x8000,
//   u16 scaled count, then
//   a key: n codes (bit packed, padded to a byte), n translations (3 x s16);
//   another: the rotation mask and the translation mask (n bits each, a set bit sent), the codes sent, the translations sent;
//   then the scale list as above (u16 index + 3 floats each).
#define LP_B 12
#define LP_KEY_EVERY 6
#define LP_KEYS 8   // (a report names the newest and the 8 before it)
#define LP_HDR 8
typedef struct { uint16_t id, n; int used; uint64_t code[POSE_HIST_BONES]; int16_t t[POSE_HIST_BONES][3]; } LinkKey;
struct LinkPoseWire {
    LinkKey tx[LP_KEYS];                          // the sender's last kept keys, newest first
    int tx_since;                                 // poses since the newest
    LinkKey rx[COOP_MAX_PLAYERS + 1][LP_KEYS];    // each player's kept keys, newest first
    uint32_t rx_gen[COOP_MAX_PLAYERS + 1];        // the player's presence number they were kept under (another: forgotten)
    uint64_t code[POSE_HIST_BONES];               // (scratch)
    int16_t tr[POSE_HIST_BONES][3];
};
LinkPoseWire *coop_link_pose_new(void) { return calloc(1, sizeof(LinkPoseWire)); }
void coop_link_pose_free(LinkPoseWire *w) { free(w); }
typedef struct { uint8_t *p; int cap, at; uint64_t acc; int nb; } LpW;
static void lpw_put(LpW *w, uint64_t v, int bits) {
    w->acc |= (v & ((1ull << bits) - 1)) << w->nb, w->nb += bits;
    for (; w->nb >= 8; w->nb -= 8, w->acc >>= 8, w->at++) if (w->at < w->cap) w->p[w->at] = (uint8_t)w->acc;
}
static void lpw_flush(LpW *w) { if (w->nb) lpw_put(w, 0, 8 - w->nb); }
typedef struct { const uint8_t *p; int len, at, bad; uint64_t acc; int nb; } LpR;
static uint64_t lpr_get(LpR *r, int bits) {
    while (r->nb < bits) {
        if (r->at < r->len) r->acc |= (uint64_t)r->p[r->at] << r->nb;
        else r->bad = 1;
        r->at++, r->nb += 8;
    }
    uint64_t v = r->acc & ((1ull << bits) - 1);
    r->acc >>= bits, r->nb -= bits;
    return v;
}
static void lp_bone_q(const uint8_t *b, float q[4], int16_t t[3]) {   // a 12-byte bone: its rotation and translation
    int16_t v[6];
    memcpy(v, b, 12);
    int big = v[0] & 3;
    float s = 0;
    for (int k = 0, j = 0; k < 4; k++) if (k != big) { q[k] = v[j++] / 32767.0f; s += q[k] * q[k]; }
    q[big] = s < 1 ? sqrtf(1 - s) : 0;
    t[0] = v[3], t[1] = v[4], t[2] = v[5];
}
static void lp_q_bone(const float qi[4], const int16_t t[3], uint8_t *b) {   // and back, as coop_proxy_pack_mine writes it
    float q[4], len = sqrtf(qi[0] * qi[0] + qi[1] * qi[1] + qi[2] * qi[2] + qi[3] * qi[3]);
    int big = 0;
    for (int k = 0; k < 4; k++) { q[k] = len > 0 ? qi[k] / len : (k == 3); if (fabsf(q[k]) > fabsf(q[big])) big = k; }
    float sign = q[big] < 0 ? -1.0f : 1.0f;
    int16_t v[6];
    for (int k = 0, j = 0; k < 4; k++) if (k != big) v[j++] = coop_pose_q16(q[k] * sign, 32767.0f);
    v[0] = (int16_t)((v[0] & ~3) | big);
    v[3] = t[0], v[4] = t[1], v[5] = t[2];
    memcpy(b, v, 12);
}
static uint64_t lp_code(const float q[4]) {   // the largest component's index, then the other three, LP_B bits each
    int big = 0;
    for (int k = 1; k < 4; k++) if (fabsf(q[k]) > fabsf(q[big])) big = k;
    float sg = q[big] < 0 ? -1.0f : 1.0f, mx = (float)((1u << LP_B) - 1);
    uint64_t code = (uint64_t)big;
    for (int k = 0; k < 4; k++) {
        if (k == big) continue;
        float u = (q[k] * sg * 1.41421356f + 1) * 0.5f * mx + 0.5f;
        code = code << LP_B | (uint64_t)(u < 0 ? 0 : u > mx ? mx : u);
    }
    return code;
}
static void lp_uncode(uint64_t code, float q[4]) {
    int big = (int)(code >> (3 * LP_B)) & 3, j = 2;
    float mx = (float)((1u << LP_B) - 1), s = 0;
    for (int k = 0; k < 4; k++) {
        if (k == big) continue;
        float c = ((float)((code >> (j-- * LP_B)) & ((1u << LP_B) - 1)) / mx * 2 - 1) * 0.70710678f;
        q[k] = c, s += c * c;
    }
    q[big] = s < 1 ? sqrtf(1 - s) : 0;
}
// (id newer than of, on the u16 ids' circle)
static int lp_newer(uint16_t id, uint16_t of) { return (int16_t)(uint16_t)(id - of) > 0; }
// Whether a player's report (NetState.pose_keys: the newest key held in the low 16 bits, 0 none; bit 16 + j: the key
// j + 1 before it held too) says it holds key id.
static int lp_report_holds(uint32_t rep, uint16_t id) {
    uint16_t newest = (uint16_t)rep, d = (uint16_t)(newest - id);
    if (!newest) return 0;
    return d == 0 || (d <= 8 && (rep >> (15 + d) & 1));
}
static uint16_t lp_tx_ids;
static _Atomic uint64_t n_lp_key, n_lp_delta, n_lp_refused, n_lp_bytes_in, n_lp_bytes_wire, n_lp_unheld;
// A pose as coop_proxy_pack_mine packed it (in, len) to the wire (out, max). force_key: a key whatever the count (a
// keep-alive). reps, nreps: the other players' reports of the keys they hold of this player's (none: no one to tell).
// 0: it does not read as one or does not fit (then nothing of the sender's changes).
int coop_link_pose_encode(LinkPoseWire *lw, const uint8_t *in, int len, uint8_t *out, int max, int force_key, const uint32_t *reps, int nreps) {
    uint16_t hdr = 0, nsc = 0;
    if (len < 4) return 0;
    memcpy(&hdr, in, 2), memcpy(&nsc, in + 2, 2);
    int n = hdr & 0x7fff, sc = 4 + n * 12;
    if (!n || n > POSE_HIST_BONES || sc + nsc * 14 > len || max < LP_HDR) return 0;
    uint64_t *code = lw->code;
    int16_t (*tr)[3] = lw->tr;
    LinkKey *lp_tx = lw->tx;
    for (int b = 0; b < n; b++) {
        float q[4];
        lp_bone_q(in + 4 + b * 12, q, tr[b]);
        code[b] = lp_code(q);
    }
    const LinkKey *ref = NULL;   // the newest key kept that every other player holds
    for (int j = 0; j < LP_KEYS && !ref; j++) {
        if (!lp_tx[j].used || lp_tx[j].n != n) continue;
        int all = 1;
        for (int i = 0; i < nreps && all; i++) all = lp_report_holds(reps[i], lp_tx[j].id);
        if (all) ref = &lp_tx[j];
    }
    // A kept key on the cadence (or the stream's first, or a new skeleton); a pose with no key held to tell it against,
    // or a keep-alive, goes whole as an unkept key (flags bit 1), which the receiver puts on and does not keep: when every
    // pose was made a kept key while none was held, a round trip of 12 poses or more put the key the reports named out
    // of the LP_KEYS kept before it came back, and every pose stayed a key (scratchpad lp_test2.c).
    int kept = !lp_tx[0].used || lp_tx[0].n != n || lw->tx_since + 1 >= LP_KEY_EVERY;
    int key = kept || force_key || !ref;
    if (!key && ref != &lp_tx[0]) atomic_fetch_add_explicit(&n_lp_unheld, 1, memory_order_relaxed);   // (told against an older key: the newest not yet held)
    uint16_t id = kept ? (uint16_t)(lp_tx_ids + 1) : key ? 0 : ref->id;
    if (kept && !id) id = 1;   // (0 is "none" in a report, and an unkept key's)
    out[0] = (uint8_t)(key | (key && !kept) << 1), out[1] = LP_B, memcpy(out + 2, &id, 2), memcpy(out + 4, &hdr, 2), memcpy(out + 6, &nsc, 2);
    int at = LP_HDR, mb = (n + 7) / 8, bits = 2 + 3 * LP_B;
    if (key) {
        LpW w = {out, max, at, 0, 0};
        for (int b = 0; b < n; b++) lpw_put(&w, code[b], bits);
        lpw_flush(&w), at = w.at;
        if (at + n * 6 > max) return 0;
        memcpy(out + at, tr, (size_t)n * 6), at += n * 6;
    } else {
        if (at + 2 * mb > max) return 0;
        uint8_t *rm = out + at, *tm = out + at + mb;
        memset(rm, 0, (size_t)(2 * mb)), at += 2 * mb;
        LpW w = {out, max, at, 0, 0};
        for (int b = 0; b < n; b++) if (code[b] != ref->code[b]) rm[b >> 3] |= (uint8_t)(1 << (b & 7)), lpw_put(&w, code[b], bits);
        lpw_flush(&w), at = w.at;
        for (int b = 0; b < n; b++)
            if (memcmp(tr[b], ref->t[b], 6)) {
                if (at + 6 > max) return 0;
                tm[b >> 3] |= (uint8_t)(1 << (b & 7)), memcpy(out + at, tr[b], 6), at += 6;
            }
    }
    if (at > max || at + nsc * 14 > max) return 0;
    memcpy(out + at, in + sc, (size_t)nsc * 14), at += nsc * 14;
    if (kept) {   // (kept only once the packet is whole: the review of f56cb7dac)
        memmove(&lp_tx[1], &lp_tx[0], sizeof lp_tx[0] * (LP_KEYS - 1));
        lp_tx[0].used = 1, lp_tx[0].n = (uint16_t)n, lp_tx[0].id = lp_tx_ids = id, lw->tx_since = 0;
        memcpy(lp_tx[0].code, code, sizeof code[0] * n), memcpy(lp_tx[0].t, tr, sizeof tr[0] * n);
    } else
        lw->tx_since++;
    atomic_fetch_add_explicit(key ? &n_lp_key : &n_lp_delta, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&n_lp_bytes_in, (uint64_t)(sc + nsc * 14), memory_order_relaxed);
    atomic_fetch_add_explicit(&n_lp_bytes_wire, (uint64_t)at, memory_order_relaxed);
    return at;
}
// This game's report of the keys it holds of player id's, for its own STATE (NetState.pose_keys): the newest, and bit
// 16 + j for the key j + 1 before it. 0: none.
uint32_t coop_link_pose_held(LinkPoseWire *lw, int id) {
    if (id < 1 || id > COOP_MAX_PLAYERS) return 0;
    LinkKey (*lp_rx)[LP_KEYS] = lw->rx;
    if (!lp_rx[id][0].used) return 0;
    uint16_t newest = lp_rx[id][0].id;
    uint32_t rep = newest;
    for (int j = 1; j < LP_KEYS; j++) {
        uint16_t d = (uint16_t)(newest - lp_rx[id][j].id);
        if (lp_rx[id][j].used && d >= 1 && d <= 8) rep |= 1u << (15 + d);
    }
    return rep;
}
// Player id's wire (in, len) back to the pose coop_proxy_pack_mine packs (out, max), every read bounded; gen: the
// player's presence number (coop_net.c presence_gen: a new one, a player gone and another in its id, forgets its keys).
// Its length; 0 it does not read as one, -1 its key is not held.
int coop_link_pose_decode(LinkPoseWire *lw, int id, uint32_t gen, const uint8_t *in, int len, uint8_t *out, int max) {
    if (id < 1 || id > COOP_MAX_PLAYERS || len < LP_HDR || in[1] != LP_B) return 0;
    if (lw->rx_gen[id] != gen) {
        for (int j = 0; j < LP_KEYS; j++) lw->rx[id][j].used = 0;
        lw->rx_gen[id] = gen;
    }
    uint16_t kid, hdr, nsc;
    memcpy(&kid, in + 2, 2), memcpy(&hdr, in + 4, 2), memcpy(&nsc, in + 6, 2);
    int key = in[0] & 1, n = hdr & 0x7fff, mb = (n + 7) / 8, bits = 2 + 3 * LP_B, at = LP_HDR;
    int unkept = key && (in[0] & 2);   // (an unkept key: put on, not kept; its id 0)
    if (!n || n > POSE_HIST_BONES || 4 + n * 12 + nsc * 14 > max || (!kid && !unkept)) return 0;
    LinkKey *ks = lw->rx[id], *k = NULL;
    for (int j = 0; j < LP_KEYS && !key; j++) if (ks[j].used && ks[j].id == kid && ks[j].n == n) k = &ks[j];
    if (!key && !k) { atomic_fetch_add_explicit(&n_lp_refused, 1, memory_order_relaxed); return -1; }
    uint64_t *code = lw->code;
    int16_t (*tr)[3] = lw->tr;
    if (key) {
        LpR r = {in, len, at, 0, 0, 0};
        for (int b = 0; b < n; b++) code[b] = lpr_get(&r, bits);
        if (r.bad) return 0;
        at += (n * bits + 7) / 8;
        if (at + n * 6 > len) return 0;
        memcpy(tr, in + at, (size_t)n * 6), at += n * 6;
    } else {
        if (at + 2 * mb > len) return 0;
        const uint8_t *rm = in + at, *tm = in + at + mb;
        at += 2 * mb;
        LpR r = {in, len, at, 0, 0, 0};
        int nr = 0;
        for (int b = 0; b < n; b++) code[b] = rm[b >> 3] & (1 << (b & 7)) ? (nr++, lpr_get(&r, bits)) : k->code[b];
        if (r.bad) return 0;
        at += (nr * bits + 7) / 8;
        for (int b = 0; b < n; b++) {
            if (!(tm[b >> 3] & (1 << (b & 7)))) { memcpy(tr[b], k->t[b], 6); continue; }
            if (at + 6 > len) return 0;
            memcpy(tr[b], in + at, 6), at += 6;
        }
    }
    if (at + nsc * 14 != len) return 0;
    memcpy(out, &hdr, 2), memcpy(out + 2, &nsc, 2);
    for (int b = 0; b < n; b++) {
        float q[4];
        lp_uncode(code[b], q);
        lp_q_bone(q, tr[b], out + 4 + b * 12);
    }
    memcpy(out + 4 + n * 12, in + at, (size_t)nsc * 14);
    if (key && !unkept) {   // (kept in order, newest first: a repeated key is not kept twice, and a late one does not put out a newer; the review of f56cb7dac)
        int held = 0, at_k = 0;
        for (int j = 0; j < LP_KEYS; j++) held |= ks[j].used && ks[j].id == kid;
        while (!held && at_k < LP_KEYS && ks[at_k].used && lp_newer(ks[at_k].id, kid)) at_k++;
        if (!held && at_k < LP_KEYS) {
            memmove(&ks[at_k + 1], &ks[at_k], sizeof ks[0] * (size_t)(LP_KEYS - 1 - at_k));
            ks[at_k].id = kid, ks[at_k].n = (uint16_t)n, ks[at_k].used = 1;
            memcpy(ks[at_k].code, code, sizeof code[0] * n), memcpy(ks[at_k].t, tr, sizeof tr[0] * n);
        }
    }
    return 4 + n * 12 + nsc * 14;
}
// (every 10 s, with the pose line: keys and deltas sent, deltas told against an older key as the newest was not yet held,
// poses refused for want of their key, bytes against the old form)
static void coop_link_pose_wire_say(void) {
    uint64_t bi = atomic_exchange(&n_lp_bytes_in, 0), bw = atomic_exchange(&n_lp_bytes_wire, 0);
    rt_log("coop: pose wire: %llu keys and %llu deltas sent (%llu against an older key), %llu refused for want of their key; %.0f %% of the old form's bytes",
           (unsigned long long)atomic_exchange(&n_lp_key, 0), (unsigned long long)atomic_exchange(&n_lp_delta, 0),
           (unsigned long long)atomic_exchange(&n_lp_unheld, 0), (unsigned long long)atomic_exchange(&n_lp_refused, 0),
           bi ? 100.0 * (double)bw / (double)bi : 0.0);
}
