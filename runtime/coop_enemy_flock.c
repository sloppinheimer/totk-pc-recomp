// Co-op: a swarm's members on a copy (a Keese swarm's bats, a Bee swarm's bees; PLAN.md "A copy's flock").
//
// A swarm's members are no actors. They are records of the swarm component S = [comps+0x498] (accessor main+0x194f87c):
// their count at S+0xf0, pointers to them at S+0xf8. A member m holds its world 3x4 matrix at m+0x18 (three rows of
// four floats, the translation the fourth of each: +0x24, +0x34, +0x44), its velocity at m+0x48, its goal in the swarm's
// frame, its fade at m+0x6c, its flags at m+0x70 (bit 0 off, 1 hidden, 2 fading in, 3 fading out) and its model
// instance M at m+0x10. Its update (its class's slot +0x20, main+0x1d69a34, which skips a member with bit 0) steers it
// to its goal, builds its matrix from its velocity and roll (main+0x1d69f6c), integrates it, runs the fade, and last
// (main+0x1d6910c) puts it on its model: M+0x1f8..+0x220 the matrix, M+0x228..+0x230 the fade times the swarm's
// scale, bit 0 of M+0x240, then main+0x24cc30(M), the model's own update [read: the decompiles].
//
// A copy runs none of it: its actor runs paused with only its animation driven, and the members' goals come from the
// swarm's nodes (patterns, movement modules) and their random draws, which no copy runs. In the tester's play of
// 2026-11-22 a copy's Keese swarm showed its bats in their start grid, wings out, still, while its owner's flew.
//
// The members' animation is no update of theirs either: the swarm's nodes ExecuteASPlayForSwarm and OneShotASPlayForSwarm
// play an animation command on each member's animation instance, held by the component A = [comps+0x1f0] (count
// A+0x20, the instances at A+0x28), through main+0x1b567b8(A, &command, ignore the same, slot, 0, 0, the rate in s0); an
// instance's current command in a slot is main+0x2ad40c(instance, slot) [read: the node's enter main+0x24fc838 and the
// play]. A copy runs no node, so its members were given no command: the bind pose the tester saw. main+0x24cc30, the
// member update's last call, only puts the matrix and scale on the model's parts and plays nothing.
//
// So the owner states each member as it is: its place in the swarm root's frame (the root's place, not its turn), its
// turn, fade, flags and model scale, and the swarm's live count (S+0x9c, which the kills lower), latest-only (ENM_FLOCK)
// every other frame. The copy's game keeps the two newest,
// takes the pair about the owner's instant it shows (the same T the copy's state is shown at), and before the copy's
// calc writes each member as the member's update would leave it, then does the update's last step: one writer, the
// copy's own update never runs. On by default since the play build of 2026-11-23 (TOTK_COOP_EN_FLOCK=0 turns it off).
// Run: passed the flock test at the tester's Keese place (build/survey-kpsw3 on the flock branch, 58.9 / 58.4 fps) and
// at the Aerocuda place (flock3); bee-flock's numbers passed; the review fixes since then were merged without a run.
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

#define FLOCK_KEY 0x666c6f6b00000000ull   // "flok": this message's latest-only key, beside the enemy's state key
#define FLOCK_N 60                         // members a message carries (18 bytes each, within one message)
#define FLOCK_PARTS 2                      // messages a swarm's members go in (a bird swarm has up to 100: research animals/B Q4)
#define FLOCK_SLOTS 16                     // swarm copies kept at once
#define FN_MODEL_UPDATE 0x24cc30           // a model instance's own update, as the member's update calls it last
#define FN_SWARM_AS_PLAY 0x1b567b8         // (A, &command, ignore the same, slot, 0, 0; s0 the rate): a command on every member's instance
#define FN_AS_COMMAND 0x2ad40c             // (instance, slot) -> its current command's name

typedef struct { int16_t p[3]; int16_t q[4]; uint8_t alpha, flags; uint16_t scale; } FMember;   // p in cm; q x y z w over 32767; scale over 4096
typedef struct { uint64_t key; Enid id; int64_t ns; float root[3]; uint8_t n, part, pad[2]; int32_t live; char cmd[32]; FMember m[FLOCK_N]; } MFlock;   // cmd: member 0's slot-0 command, "" none; part: its members from part * FLOCK_N

int flock_on(void) {   // (said once, so check.py judges the flocks only in a run with the carry on)
    static _Atomic int on = -1;
    int v = atomic_load(&on);
    if (v < 0) {
        const char *e = cfg_get("TOTK_COOP_EN_FLOCK");
        int want = !(e && *e == '0'), was = -1;
        if (atomic_compare_exchange_strong(&on, &was, want)) rt_log("coop: en: flock: the members' carry is %s (TOTK_COOP_EN_FLOCK)", want ? "on" : "off");
        v = atomic_load(&on);
    }
    return v;
}
// The swarm component's members: its count (0 none) and the address of its pointer table.
static int members_of(uint64_t actor, uint64_t *tab) {
    uint64_t s = coop_rd_ptr(en_comps(actor) + 0x498);
    int32_t n = 0;
    *tab = s ? coop_rd_ptr(s + 0xf8) : 0;
    if (!s || !*tab || !coop_rd(s + 0xf0, &n, 4) || n <= 0) return 0;
    return n > 255 ? 255 : n;
}
// The members' animation component's first instance (0 none), and its slot-0 command into out ("" none).
static uint64_t as_first(uint64_t actor, uint64_t *A) {
    int32_t n = 0;
    *A = coop_rd_ptr(en_comps(actor) + 0x1f0);
    uint64_t arr = *A ? coop_rd_ptr(*A + 0x28) : 0;
    return arr && coop_rd(*A + 0x20, &n, 4) && n > 0 ? coop_rd_ptr(arr) : 0;
}
static void as_command(Cpu *c, uint64_t inst, char out[32]) {
    out[0] = 0;
    uint64_t p = inst ? coop_guest_call(c, MOD_MAIN_BASE + FN_AS_COMMAND, inst, 0, 0, 0) : 0;
    if (p && coop_rd(p, out, 31)) out[31] = 0;
    else out[0] = 0;
    for (int i = 0; i < 31 && out[i]; i++) if ((unsigned char)out[i] < 0x20 || (unsigned char)out[i] > 0x7e) { out[0] = 0; break; }
}
uint64_t en_state_key(Enid id);   // coop_enemy_copy.c
static uint64_t flock_key(Enid id, int part) { return en_state_key(id) ^ FLOCK_KEY ^ ((uint64_t)part << 24); }   // (part 0: the key as before)
static int flock_send(Cpu *c, Enid id, uint64_t actor, uint64_t tab, int n, int part);
static int16_t q16(float x, float k) {
    float v = x * k;
    return (int16_t)(v > 32767.f ? 32767 : v < -32767.f ? -32767 : lrintf(v));
}

// The owner, at phase 0 for each enemy it runs: its members stated, every other frame; a swarm of more than FLOCK_N in
// two messages (part 1 under its own key). An animal's (a bird swarm, coop_mount.c) goes only when its STATE does
// (due: its tier in the animals' rates, coop_animal.c) and at most every other frame, and its bytes are charged to
// the animals' budget with its STATE's (the return: the bytes sent): sent as a Keese swarm's, every other frame in two
// messages of about 1.1 KB, one bird swarm would take 66 KB a second of the 80 KB budget [inferred: by the sizes].
static _Atomic uint64_t n_sent, n_taken, n_bad, n_put, n_rot_off, n_rot_back;
static uint32_t last_frame[EN_MAP_N];
// The swarm's own calc on a copy. The Gull node (ExecuteSwarmGullMove, its update main+0x2465ac0 at its class's slot +0xd0)
// is ticked only by the node tick main+0x1920 (its call through slot +0xd0 at main+0x1a3c) [read: Ghidra, the class's
// vtable main+0x37aeeb8], which the copy switch refuses for a switched-off copy (coop_enemy_copy.c en_copy_hook, case
// 0x1920, with the runners): a swarm copy, having no BSA, is switched off once its first 30 frames are up. The swarm
// component's calc main+0x1c14f3c is native and runs on a copy: the actor calc calls it unless actor+0x3fc & 0xc4 (the
// LOD pause, which the mod does not set on a copy), and by its rotate type S+0xa8 it rewrites each near member's turn
// after this file's writes (1: the actor's rotation rows into the member matrix; 2, 3: main+0x1d69334, main+0x1d695e8)
// [read: research animals/scratch-B f_01c14f3c.c, the lifted calc, at main+0x1c15040 and main+0x1c15170]. So on a copy
// the type is set to 0 (no rewrite) before its calc and kept here, and put back when this game runs the swarm again.
// (written at the copy's pre-calc and read at the owner's phase 0, so under rot_lock; kept with the swarm component it was
// taken from, and put back only on that one: the lead's review of f5f6f1a0c)
static int32_t rot_saved[EN_MAP_N];
static uint32_t rot_gen[EN_MAP_N];
static uint64_t rot_comp[EN_MAP_N];
static uint8_t rot_have[EN_MAP_N];
static atomic_flag rot_lock = ATOMIC_FLAG_INIT;
static void rot_take(void) { while (atomic_flag_test_and_set_explicit(&rot_lock, memory_order_acquire)) { } }
static void rot_give(void) { atomic_flag_clear_explicit(&rot_lock, memory_order_release); }
static void rot_back(uint64_t actor, int cell) {   // (the owner's pass: its own type again, if a copy here had it set to 0)
    if (cell < 0 || cell >= EN_MAP_N) return;
    uint64_t s = coop_rd_ptr(en_comps(actor) + 0x498);
    rot_take();
    if (rot_have[cell]) {
        int same = s && rot_comp[cell] == s && rot_gen[cell] == atomic_load(&en_map[cell].gen);
        int32_t v = rot_saved[cell];
        rot_have[cell] = 0;
        if (same) memcpy((void *)(uintptr_t)(s + 0xa8), &v, 4), atomic_fetch_add(&n_rot_back, 1);
    }
    rot_give();
}   // (an animal's swarm: the frame its members were last stated, by cell)
int en_flock_owner(Cpu *c, Enid id, uint64_t actor, int cell, int animal, int due) {
    uint32_t fr = coop_sess_frame_no();
    if (!flock_on()) return 0;
    rot_back(actor, cell);
    if (!animal && (fr & 1)) return 0;
    if (animal && (!due || cell < 0 || cell >= EN_MAP_N || fr - last_frame[cell] < 2)) return 0;
    uint64_t tab;
    int n = members_of(actor, &tab);
    if (!n) return 0;
    if (animal) last_frame[cell] = fr;
    int bytes = 0;
    for (int part = 0; part < FLOCK_PARTS && part * FLOCK_N < n; part++) bytes += flock_send(c, id, actor, tab, n, part);
    return bytes;
}
static int flock_send(Cpu *c, Enid id, uint64_t actor, uint64_t tab, int n, int part) {
    MFlock f;
    memset(&f, 0, offsetof(MFlock, m));
    float pose[7];
    en_pose_of(actor, pose);
    memcpy(f.root, pose, 12);
    { uint64_t A; as_command(c, as_first(actor, &A), f.cmd); }
    { uint64_t s = coop_rd_ptr(en_comps(actor) + 0x498); if (s) coop_rd(s + 0x9c, &f.live, 4); }   // (its live count: main+0x1c1595c lowers it at each kill)
    int k = 0;
    for (int i = part * FLOCK_N; i < n && k < FLOCK_N; i++) {
        uint64_t m = coop_rd_ptr(tab + (uint64_t)i * 8), M = m ? coop_rd_ptr(m + 0x10) : 0;
        float w[12], r[9], q[4], sc = 1.f, al = 0.f;
        uint8_t fl = 1;
        FMember *o = &f.m[k++];
        memset(o, 0, sizeof *o);
        if (!m || !coop_rd(m + 0x18, w, sizeof w) || !coop_rd(m + 0x6c, &al, 4) || !coop_rd(m + 0x70, &fl, 1)) { o->flags = 1; continue; }   // (none: stated off)
        if (M) coop_rd(M + 0x228, &sc, 4);
        for (int j = 0; j < 3; j++) r[j * 3] = w[j * 4], r[j * 3 + 1] = w[j * 4 + 1], r[j * 3 + 2] = w[j * 4 + 2];
        en_quat_of_rot(r, q);
        for (int j = 0; j < 3; j++) o->p[j] = q16(w[j * 4 + 3] - f.root[j], 100.f);
        for (int j = 0; j < 4; j++) o->q[j] = q16(q[j], 32767.f);
        o->alpha = (uint8_t)(al <= 0 ? 0 : al >= 1 ? 255 : lrintf(al * 255.f));
        o->flags = fl & 0x0f;
        float s4 = (isfinite(sc) ? sc : 1.f) * 4096.f;
        o->scale = (uint16_t)(s4 < 0 ? 0 : s4 > 65535.f ? 65535 : lrintf(s4));
    }
    f.key = flock_key(id, part), f.id = id, f.ns = (int64_t)coop_sess_frame_ns(), f.n = (uint8_t)k, f.part = (uint8_t)part;
    int len = (int)(offsetof(MFlock, m) + k * sizeof(FMember));
    if (!coop_ctr_send(0, ENM_FLOCK, 0, &f, len)) return 0;
    atomic_fetch_add(&n_sent, 1);
    return len;
}

// The copy's side: per swarm copy, its owner's two newest messages and the instant to show. Written in phase 0 only
// (en_flock_copy, under en_lock) and read in the copy's pre-calc (en_flock_write), which runs while phase 0 may hold
// the lock (new_copy_place in coop_enemy_copy.c says so), so by a seqlock as nc_seq there: a slot's seq is odd while it
// is written, and the reader takes its copy of the slot only if seq was even and unchanged across it.
typedef struct { int cell; uint32_t gen; MFlock a[FLOCK_PARTS], b[FLOCK_PARTS]; int have, have_p[FLOCK_PARTS]; uint32_t p_frame[FLOCK_PARTS]; int64_t T; uint32_t t_frame; } FSlot;
static FSlot fs[FLOCK_SLOTS];
static _Atomic uint32_t fs_seq[FLOCK_SLOTS];
static int slot_of(int cell, int make) {   // (phase 0 only)
    uint32_t gen = atomic_load(&en_map[cell].gen);
    int free = -1;
    for (int i = 0; i < FLOCK_SLOTS; i++) {
        if (fs[i].have && fs[i].cell == cell && fs[i].gen == gen) return i;
        if (free < 0 && (!fs[i].have || coop_sess_frame_no() - fs[i].t_frame > 600)) free = i;   // (unused for 10 s: let go)
    }
    if (!make || free < 0) return -1;
    atomic_fetch_add_explicit(&fs_seq[free], 1, memory_order_acq_rel);
    memset(&fs[free], 0, sizeof fs[free]);
    fs[free].cell = cell, fs[free].gen = gen, fs[free].have = 0;
    atomic_fetch_add_explicit(&fs_seq[free], 1, memory_order_acq_rel);
    return free;
}
// (the pre-calc's copy of that cell's slot for its life: its index; -1 none, or being written, asked again next frame)
static int slot_read(int cell, FSlot *out) {
    uint32_t gen = atomic_load(&en_map[cell].gen);
    for (int i = 0; i < FLOCK_SLOTS; i++) {
        uint32_t s0 = atomic_load_explicit(&fs_seq[i], memory_order_acquire);
        if ((s0 & 1) || fs[i].cell != cell || fs[i].gen != gen || !fs[i].have) continue;
        memcpy(out, &fs[i], sizeof *out);
        atomic_thread_fence(memory_order_acquire);   // (the plain reads above stay before the second look at the sequence)
        if (atomic_load_explicit(&fs_seq[i], memory_order_relaxed) != s0) return -1;
        return out->cell == cell && out->gen == gen && out->have ? i : -1;
    }
    return -1;
}
// The copy, at phase 0 (coop_enemy_copy.c pass 2, with its owner's T it shows this frame).
void en_flock_copy(int cell, Enid id, int owner_peer, int64_t T) {
    if (!flock_on() || cell < 0 || cell >= EN_MAP_N) return;
    for (int part = 0; part < FLOCK_PARTS; part++) {
        static _Thread_local MFlock f;
        uint64_t age = 0;
        int len = coop_ctr_latest(owner_peer, ENM_FLOCK, flock_key(id, part), &f, sizeof f, &age);
        if (len < (int)offsetof(MFlock, m) || age > 1000000000ull) {
            // (a part its owner no longer sends, its swarm down to FLOCK_N members or fewer: dropped after a second, so its
            // members are not held at an old place; the lead's review of 5e937e896)
            int s0 = part ? slot_of(cell, 0) : -1;
            if (s0 >= 0 && fs[s0].have_p[part] && coop_sess_frame_no() - fs[s0].p_frame[part] > 60) {
                atomic_fetch_add_explicit(&fs_seq[s0], 1, memory_order_acq_rel);
                fs[s0].have_p[part] = 0;
                atomic_fetch_add_explicit(&fs_seq[s0], 1, memory_order_acq_rel);
            }
            continue;
        }
        if (!enid_eq(f.id, id) || f.n > FLOCK_N || f.part != part || len != (int)(offsetof(MFlock, m) + f.n * sizeof(FMember))) { atomic_fetch_add(&n_bad, 1); continue; }
        int s = slot_of(cell, 1);
        if (s < 0) return;
        atomic_fetch_add_explicit(&fs_seq[s], 1, memory_order_acq_rel);
        if (!fs[s].have_p[part]) fs[s].a[part] = f, fs[s].b[part] = f, fs[s].have_p[part] = 1, atomic_fetch_add(&n_taken, 1);
        else if (f.ns > fs[s].b[part].ns) fs[s].a[part] = fs[s].b[part], fs[s].b[part] = f, atomic_fetch_add(&n_taken, 1);
        fs[s].have = 1, fs[s].T = T, fs[s].t_frame = fs[s].p_frame[part] = coop_sess_frame_no();
        atomic_fetch_add_explicit(&fs_seq[s], 1, memory_order_acq_rel);
    }
}
static void unq(const int16_t q[4], float out[4]) {
    float n = 0;
    for (int j = 0; j < 4; j++) out[j] = q[j] / 32767.f, n += out[j] * out[j];
    n = n > 1e-12f ? 1.f / sqrtf(n) : 1.f;
    for (int j = 0; j < 4; j++) out[j] *= n;
}
// The copy, before its calc (coop_enemy_copy.c, beside the other writes of its owner's state): each member as its
// owner's at T, then the member update's last step.
// The owner's command name is played only if it is a name: printable, not empty (as_command takes it so on the
// owner). Whether the copy's members have it is the play's own answer: main+0x1b567b8 returns 0 when a member's
// play fails (main+0x293501c, main+0x4dca24, main+0x2931e0c: "Command not found", after main+0x4e1bdc's second
// lookup main+0x4f6978, which takes a name the first does not) [read: the decompiles]. No lookup is made before it:
// the second lookup writes the instance's own record, so it cannot be asked on its own. A name refused so is not
// played again while the owner's command stays it; that failed play stops at its first member, as the game's own does.
static int cmd_ok(const char *n) {
    if (!n[0]) return 0;
    for (int i = 0; i < 31 && n[i]; i++) if ((unsigned char)n[i] < 0x20 || (unsigned char)n[i] > 0x7e) return 0;
    return 1;
}
// The copy's own, per swarm slot of fs (whose index phase 0 gives one swarm only): the command it last played and
// when, and the one name its members' play refused. Written by that swarm's pre-calc only, and reset when the slot
// serves another swarm (another cell, or another life of it).
static struct { int cell; uint32_t gen; char played[32], bad[32]; uint32_t at; } fw[FLOCK_SLOTS];
void en_flock_write(Cpu *c, uint64_t actor, int cell) {
    if (!flock_on() || cell < 0 || cell >= EN_MAP_N) return;
    static _Thread_local FSlot sl;   // (4 KB: kept off the stack)
    int s = slot_read(cell, &sl);
    if (s < 0 || coop_sess_frame_no() - sl.t_frame > 30) return;
    if (fw[s].cell != cell || fw[s].gen != sl.gen) memset(&fw[s], 0, sizeof fw[s]), fw[s].cell = cell, fw[s].gen = sl.gen;
    if (!sl.have_p[0]) return;
    const MFlock *b = &sl.b[0];
    uint64_t tab;
    int nall = members_of(actor, &tab), n = 0;
    float pose[7];
    en_pose_of(actor, pose);
    {   // its live count, as its owner's (with the members' flags below: the kills are its owner's)
        uint64_t sc = coop_rd_ptr(en_comps(actor) + 0x498);
        int32_t lv = b->live;
        if (sc && lv >= 0 && lv <= 255) memcpy((void *)(uintptr_t)(sc + 0x9c), &lv, 4);
        int32_t rt = 0;   // (its calc's turn rewrite off: above rot_back)
        if (sc && coop_rd(sc + 0xa8, &rt, 4) && rt) {
            uint32_t g = atomic_load(&en_map[cell].gen);
            rot_take();
            if (!rot_have[cell] || rot_gen[cell] != g || rot_comp[cell] != sc) rot_saved[cell] = rt, rot_gen[cell] = g, rot_comp[cell] = sc, rot_have[cell] = 1;
            int32_t z = 0;
            memcpy((void *)(uintptr_t)(sc + 0xa8), &z, 4);
            rot_give();
            atomic_fetch_add(&n_rot_off, 1);
        }
    }
    float u = 1.f;
    for (int part = 0; part < FLOCK_PARTS; part++) {
    if (!sl.have_p[part]) continue;
    const MFlock *pa = &sl.a[part], *pb = &sl.b[part];
    u = pb->ns > pa->ns ? (float)(sl.T - pa->ns) / (float)(pb->ns - pa->ns) : 1.f;
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    int np = pb->n < pa->n ? pb->n : pa->n, base = part * FLOCK_N;
    for (int k = 0; k < np && base + k < nall; k++) {
        int i = base + k;
        uint64_t m = coop_rd_ptr(tab + (uint64_t)i * 8), M = m ? coop_rd_ptr(m + 0x10) : 0;
        if (!m) continue;
        n++;
        const FMember *x = &pa->m[k], *y = &pb->m[k];
        float qa[4], qb[4], q[4], r[9], w[12], dot = 0, nq = 0;
        unq(x->q, qa), unq(y->q, qb);
        for (int j = 0; j < 4; j++) dot += qa[j] * qb[j];
        for (int j = 0; j < 4; j++) q[j] = qa[j] + ((dot < 0 ? -qb[j] : qb[j]) - qa[j]) * u, nq += q[j] * q[j];
        nq = nq > 1e-12f ? 1.f / sqrtf(nq) : 1.f;
        for (int j = 0; j < 4; j++) q[j] *= nq;
        en_rot_of_quat(q, r);
        for (int j = 0; j < 3; j++) {
            float rel = (x->p[j] + (y->p[j] - x->p[j]) * u) / 100.f;
            w[j * 4] = r[j * 3], w[j * 4 + 1] = r[j * 3 + 1], w[j * 4 + 2] = r[j * 3 + 2], w[j * 4 + 3] = pose[j] + rel;
        }
        float al = (x->alpha + (y->alpha - x->alpha) * u) / 255.f, sc = (x->scale + (y->scale - x->scale) * u) / 4096.f;
        uint8_t fl = 0;
        coop_rd(m + 0x70, &fl, 1);
        fl = (uint8_t)((fl & 0xf0) | (y->flags & 0x0f));
        memcpy((void *)(uintptr_t)(m + 0x18), w, sizeof w);
        memcpy((void *)(uintptr_t)(m + 0x6c), &al, 4);
        memcpy((void *)(uintptr_t)(m + 0x70), &fl, 1);
        if (!M || (y->flags & 1)) continue;   // (an off member: its model as it is)
        float s3[3] = {sc, sc, sc};
        uint8_t d = 0;
        memcpy((void *)(uintptr_t)(M + 0x1f8), w, sizeof w);
        memcpy((void *)(uintptr_t)(M + 0x228), s3, sizeof s3);
        coop_rd(M + 0x240, &d, 1), d |= 1;
        memcpy((void *)(uintptr_t)(M + 0x240), &d, 1);
        coop_guest_call(c, MOD_MAIN_BASE + FN_MODEL_UPDATE, M, 0, 0, 0);
        atomic_fetch_add(&n_put, 1);
    }
    }
    do {   // the members' command, as its owner's: played on all of them when this copy's first differs, once in 15 frames
        char *played = fw[s].played;
        uint64_t A, inst = as_first(actor, &A);
        char now[32], want[32];
        memcpy(want, b->cmd, 32), want[31] = 0;
        as_command(c, inst, now);
        if (inst && cmd_ok(want) && strncmp(now, want, 31) && strncmp(fw[s].bad, want, 31) && sl.t_frame - fw[s].at >= 15) {
            fw[s].at = sl.t_frame;
            memcpy(played, want, 32);
            const char *cp = played;
            uint32_t rate = 0x3f800000;   // (1.0: the nodes' PlayRate is not stated)
            int played_ok = 0;
            {   // (as the node calls it, main+0x24fc8b0: x0 A, x1 &command, w2 ignore the same, w3 the slot, w4 0, x5 0, the
                // play rate in s0. Passed in x0 at first, the rate was taken for A and game 2 crashed reading 0x3f800018.)
                uint64_t saved_x[31], sp0 = c->sp;
                __uint128_t v0 = c->v[0];
                memcpy(saved_x, c->x, sizeof saved_x);
                c->sp = (sp0 - 0x100) & ~0xfull;
                c->v[0] = rate;
                played_ok = (int)(rt_call(c, MOD_MAIN_BASE + FN_SWARM_AS_PLAY, 6, A, (uint64_t)(uintptr_t)&cp, (uint64_t)1, (uint64_t)0, (uint64_t)0, (uint64_t)0) & 1);
                c->v[0] = v0;
                c->sp = sp0;
                memcpy(c->x, saved_x, sizeof saved_x);
            }
            if (!played_ok) {   // (the play refused it: not played again while its owner's command stays it)
                memcpy(fw[s].bad, want, 32);
                static _Atomic int said_bad;
                if (atomic_fetch_add(&said_bad, 1) < 20) rt_log("coop: en: flock: the copy %llx's members' play refused %s, its owner's command: not played again while it stays", (unsigned long long)actor, want);
                break;
            }
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: flock: the copy %llx's members play %s, as its owner's (theirs was \"%s\")", (unsigned long long)actor, played, now);
        }
    } while (0);
    static uint32_t said_frame;
    uint32_t fr = coop_sess_frame_no();
    if (fr - said_frame >= 600 || !said_frame) {   // (every 10 s: what the flock carry did)
        said_frame = fr | 1;
        rt_log("coop: en: flock: %llu messages sent, %llu taken, %llu refused, %llu member puts; this copy %d members, its owner's %u, at %.2f between its two newest; the swarm calc's turn rewrite turned off on a copy %llu times, put back %llu",
               (unsigned long long)atomic_load(&n_sent), (unsigned long long)atomic_load(&n_taken), (unsigned long long)atomic_load(&n_bad),
               (unsigned long long)atomic_load(&n_put), n, b->n, u, (unsigned long long)atomic_load(&n_rot_off), (unsigned long long)atomic_load(&n_rot_back));
    }
}
// The checker's record (coop_check.c): the first four members' places in the swarm root's frame, as this game draws
// them now, and their animation command's hash; the count, 0 none.
int coop_enemy_flock_probe(Cpu *c, uint64_t actor, float out[12], uint32_t *cmd_hash) {
    if (!flock_on()) return 0;   // (the carry off: no record, and no guest call per swarm per frame)
    uint64_t tab;
    int n = members_of(actor, &tab);
    if (!n) return 0;
    float pose[7];
    en_pose_of(actor, pose);
    {   // (its members' slot-0 command, FNV-1a of the name, 0 none)
        uint64_t A;
        char cm[32];
        uint32_t h = 2166136261u;
        as_command(c, as_first(actor, &A), cm);
        for (const char *t = cm; *t; t++) h = (h ^ (uint8_t)*t) * 16777619u;
        *cmd_hash = cm[0] ? h : 0;
    }
    for (int i = 0; i < 4; i++) {
        uint64_t m = i < n ? coop_rd_ptr(tab + (uint64_t)i * 8) : 0;
        float t[3] = {0, 0, 0};
        if (m) coop_rd(m + 0x24, &t[0], 4), coop_rd(m + 0x34, &t[1], 4), coop_rd(m + 0x44, &t[2], 4);
        for (int j = 0; j < 3; j++) out[i * 3 + j] = m && isfinite(t[j]) ? t[j] - pose[j] : 0.f;
    }
    return n;
}
