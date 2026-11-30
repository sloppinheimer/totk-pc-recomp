// Co-op: a copy's action module kept at its owner's step (PLAN.md step 6.3, item 8; research enemy/gaps R74).
//
// A copy the action layer runs (coop_enemy_act.c) runs its owner's action on its own graph, and that graph's
// Element_Sequential nodes move from one child to the next on the copy's own frames: when its own child finishes (its
// own clip's end, its own queries). So its module can run a child ahead of its owner's, or behind. In PLAN step 6.3's
// Chuchu place an Ice Chuchu copy's basic attack went from its crouch through the jump and the in-air wait at once and
// armed its tackle 0.55 s before its owner did (its controller held its owner's ground state at T when its in-air
// query asked), and at the Chuchu_Ice place a copy never reached its tackle in two of its owner's six attacks.
//
// So the owner states, for each enemy it runs whose copies run its actions, every Element_Sequential its graphs update:
// the node (its file and index), its running child's slot, the slot before it and the stamp of the change. The copy,
// at each update of the same node, compares its own running child with its owner's at T, the owner's instant it shows:
//   - its owner's is further on: it moves one child on, by the call the node's own update makes to do so
//     (main+0x244be0(node, slot, 0): leaves the old child, makes and enters the new one) [read: R74 1];
//   - its own child has finished (its result Success or Failure) and its owner's is not further on: the update is run
//     with flag bit 13 set, under which it does not move on, and bit 27 (IsUpdateNextInFrame) clear, without which
//     the node tick would run the finished child again in the same pass for ever [read: R74 1, 4]. Both are put back
//     as they were at the node's next update, whoever runs it then.
// The node's update itself always runs. Where its owner does not run the node at T, or its owner's statements stopped
// coming, the copy's node runs as the game's own. A hold that lasts SEQ_HOLD_MAX_NS lets go, said in the log.
//
// The node object (R74 5): +0 its vtable, Element_Sequential's at main+0x3923910; +8 its graph instance, whose +8 holds
// a pointer whose +0x1f8 is the actor [read: R74 5; logged at the first nodes seen]; +0x18 the flags and result (bits
// 30-31: 0 none, 1 busy, 2 success, 3 failure); +0x1c the node's index in its file; +0x1e the running child's slot,
// 0xff none. Its file's name: raw = [[[node+8]+0x10]+0x10], the name at raw + s32[raw+0x24] + s32[raw+8].
// TOTK_COOP_EN_SEQ=1 turns this on (off by default until judged; PLAN step 6.3 item 8).
//
// A take-over resumes its old owner's steps (the lead's word of 2026-11-24, after the Gloom hands' census in
// survey-builder's moves-b4): the take-over stops and starts the new owner's scheduler (coop_enemy_copy.c, R52 layer 3),
// so every Sequential of the graphs it runs again starts at its first child, whatever child its old owner was on. A
// Gloom hand's MiasmaTentacle_Battle.actionseq root is a SelectorBoolTrigger (update main+0x2752fb0: its only state the
// running child, +0x1e; with none it picks Triggered, +0x38, while its input *[+0x30] is true, as its old owner's had),
// whose Triggered child, node 5, is a Sequential: [0] node 48, the appear (BSA verb 129 till AS event 6), [1] node 7.
// So the new owner's five hands played their Appear again at the take-over (24291.6 s there, none in the old owner's)
// [read: the graph; seen: the census]. So, on by default (TOTK_COOP_EN_TAKE_SEQ=0 off):
//   - the owner states the Sequentials of every enemy it runs, whatever TOTK_COOP_EN_SEQ says, on a change of step and
//     once a second besides (the second tells a step that still holds from statements that stopped); not while its
//     world stands, when its graphs stop updating and would read as left: the menu's take-over comes after 750 ms of
//     that (coop_enemy.c STAND_OFFER_MS);
//   - for TAKE_FRAMES after this game's take-over restart (en_seq_take_arm), each Sequential of the enemy at its first
//     update moves once to the child its old owner stated at the last T this game showed as its copy, by the node's own
//     call (main+0x244be0(node, slot, 0)). Only from a statement whose stamp is within TAKE_STALE_NS of that T; and a
//     node of a stated file whose index was not stated, or a stated slot the node has no child for, is skipped.
//     Counted per family and graph file: resumed, the same already, skipped as stale, skipped for a file or index
//     mismatch.
//   - Not a paint: the utility graphs of a Pebblit and a Talus paint the model with the ground's texture in a Sequential's
//     first child, once, and that is this game's own model, which its old owner's step says nothing of. Resumed at its
//     last child, the new owner never painted it (GolemLittle.utility node 1, child 0 -> 2, build/play-20261130-pebblit;
//     its node 3 had never run in the snapshot of build/play-20261130-pebblit3). Those two graphs start at their start.
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_game.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

#define SEQ_VT 0x3923910           // Element_Sequential's vtable (main+)
#define FN_SET_CHILD 0x244be0      // (node, slot, flags): the node's running child set; flags 0 leaves, makes and enters
#define SEQ_N 8
#define SEQ_KEY 0x7365717300000000ull
#define SEQ_KEEP_NS 300000000ll     // an ended node is still stated this long
#define SEQ_LEAD_NS 100000000ll     // a node on as of the newest statement counts on this long past it
#define SEQ_HALF_NS 8333333ll       // half a frame
#define SEQ_STALE_NS 500000000ll    // no statement this recent about T: the copy's node runs as the game's own
#define SEQ_HOLD_MAX_NS 2000000000ll
#define FL_NOADV (1u << 13)
#define FL_AGAIN (1u << 27)

typedef struct { uint32_t file; uint16_t node; uint8_t slot, prev, on, pad[7]; int64_t since_ns, last_ns; } SeqRun;
typedef struct { uint64_t key; Enid id; int64_t ns; uint8_t n, pad[7]; SeqRun r[SEQ_N]; } MSeqS;
_Static_assert(sizeof(MSeqS) <= COOP_CTR_PAYLOAD, "the stated steps fit one payload");

uint64_t en_state_key(Enid id);   // coop_enemy_copy.c
int en_act_runs(uint64_t actor);  // coop_enemy_act.c

static int seq_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_SEQ"); on = e && *e == '1'; }
    return on;
}
static int take_on(void) {   // (a take-over resumes its old owner's steps: above)
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_TAKE_SEQ"); on = !(e && *e == '0'); }
    return on && coop_enemy_new();
}
#define TAKE_FRAMES 60
#define TAKE_STALE_NS 1500000000ll   // (a statement older than this at the last T shown: stale; the owner states at least once a second)
// TOTK_COOP_EN_SEQ_STATE=all: the owner states the Sequentials of every enemy it runs, not only of those the layer
// runs (a take-over may land any enemy's action at its old owner's step: en_seq_owner_step); the copies still hold
// and move on only for the layer's.
static int state_all(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_SEQ_STATE"); on = e && !strcmp(e, "all"); }
    return on;
}

// Per cell: whether its actor's name is one the layer runs (en_act_runs reads the name: cached by actor).
static struct { _Atomic uint64_t actor; _Atomic int listed; } listed_of[4096];
static int listed(int cell, uint64_t actor) {
    if (atomic_load_explicit(&listed_of[cell].actor, memory_order_acquire) != actor) {
        int l = en_act_runs(actor);
        atomic_store_explicit(&listed_of[cell].listed, l, memory_order_relaxed);
        atomic_store_explicit(&listed_of[cell].actor, actor, memory_order_release);
        return l;
    }
    return atomic_load_explicit(&listed_of[cell].listed, memory_order_relaxed);
}

// A node's file, as a hash of its name; cached by the file's raw pointer.
static struct { _Atomic uint64_t raw; _Atomic uint32_t h; } file_cache[256];
static uint32_t file_of(uint64_t node, char *name, int nn) {
    uint64_t inst = coop_rd_ptr(node + 8), r1 = inst ? coop_rd_ptr(inst + 0x10) : 0, raw = r1 ? coop_rd_ptr(r1 + 0x10) : 0;
    if (!raw) return 0;
    unsigned k = (unsigned)(raw >> 4) & 255;
    if (!name && atomic_load_explicit(&file_cache[k].raw, memory_order_acquire) == raw) return atomic_load_explicit(&file_cache[k].h, memory_order_relaxed);
    int32_t a = 0, b = 0;
    if (!coop_rd(raw + 0x24, &a, 4) || !coop_rd(raw + 8, &b, 4)) return 0;
    uint64_t p = raw + (uint64_t)(int64_t)a + (uint64_t)(int64_t)b;
    uint32_t h = 2166136261u;
    char buf[96];
    int i = 0;
    for (; i < (int)sizeof buf - 1; i++) {
        char ch = 0;
        if (!coop_rd(p + (uint64_t)i, &ch, 1) || !ch) break;
        buf[i] = ch, h = (h ^ (uint8_t)ch) * 16777619u;
    }
    buf[i] = 0;
    if (name && nn > 0) { strncpy(name, buf, (size_t)nn - 1); name[nn - 1] = 0; }
    atomic_store_explicit(&file_cache[k].h, h, memory_order_relaxed);
    atomic_store_explicit(&file_cache[k].raw, raw, memory_order_release);
    return h;
}

// ---- The owner: each node's running child, seen at its updates, stamped at phase 0 ----
static PlatMutex own_lk = PLAT_MUTEX_INIT;
static struct { uint8_t used[SEQ_N], chg[SEQ_N]; uint32_t frame[SEQ_N]; SeqRun r[SEQ_N]; } seq_own[4096];   // own_lk
static _Atomic uint32_t n_sent, n_bad, n_adv, n_hold, n_letgo, n_loop;

static void own_note(int cell, uint32_t file, uint16_t node, uint8_t slot) {
    uint32_t f = coop_sess_frame_no();
    plat_mutex_lock(&own_lk);
    int k = -1, free_k = -1;
    for (int i = 0; i < SEQ_N; i++) {
        if (seq_own[cell].used[i] && seq_own[cell].r[i].file == file && seq_own[cell].r[i].node == node) { k = i; break; }
        if (!seq_own[cell].used[i]) { if (free_k < 0) free_k = i; }
        else if (!seq_own[cell].r[i].on && (free_k < 0 || (seq_own[cell].used[free_k] && seq_own[cell].r[i].last_ns < seq_own[cell].r[free_k].last_ns))) free_k = i;
    }
    if (k < 0 && free_k >= 0) {
        k = free_k, seq_own[cell].used[k] = 1;
        memset(&seq_own[cell].r[k], 0, sizeof seq_own[cell].r[k]);
        seq_own[cell].r[k].file = file, seq_own[cell].r[k].node = node, seq_own[cell].r[k].slot = 0xff, seq_own[cell].r[k].prev = 0xff;
    }
    if (k >= 0) {
        SeqRun *r = &seq_own[cell].r[k];
        if (r->slot != slot) r->prev = r->slot, r->slot = slot, seq_own[cell].chg[k] = 1;
        seq_own[cell].frame[k] = f;
    }
    plat_mutex_unlock(&own_lk);
}

// The owner, at phase 0 for each enemy it runs (coop_enemy_copy.c, beside en_arm_stream_owner): stepped and stated.
void en_seq_stream_owner(int cell, Enid id) {
    if (cell < 0 || cell >= 4096 || (!seq_on() && !take_on())) return;
    int coop_stood_for_ms(void);   // coop_players.c
    if (coop_stood_for_ms() >= 0) return;   // (its world stands: its graphs stop updating; its last statement holds, above)
    uint32_t f = coop_sess_frame_no();
    int64_t S = (int64_t)coop_sess_frame_ns();
    static uint32_t sent_at[4096];
    MSeqS ms;
    int changed = 0, n = 0;
    plat_mutex_lock(&own_lk);
    for (int i = 0; i < SEQ_N; i++) {
        if (!seq_own[cell].used[i]) continue;
        SeqRun *r = &seq_own[cell].r[i];
        if (f - seq_own[cell].frame[i] <= 1) {   // (updated in the calc since the last phase 0)
            if (!r->on) r->on = 1, changed = 1;
            if (seq_own[cell].chg[i]) r->since_ns = S, seq_own[cell].chg[i] = 0, changed = 1;
            r->last_ns = S;
        } else if (r->on) r->on = 0, changed = 1;
        else if (S - r->last_ns > SEQ_KEEP_NS) { seq_own[cell].used[i] = 0; continue; }
        ms.r[n++] = *r;
    }
    plat_mutex_unlock(&own_lk);
    if (!n || !(changed || (seq_on() ? !(f & 1) : f - sent_at[cell] >= 60))) return;
    sent_at[cell] = f;
    memset(&ms, 0, offsetof(MSeqS, r));
    ms.key = en_state_key(id) ^ SEQ_KEY, ms.id = id, ms.ns = S, ms.n = (uint8_t)n;
    int len = (int)(offsetof(MSeqS, r) + n * sizeof(SeqRun));
    coop_ctr_send(0, ENM_SEQS, 0, &ms, len);
    atomic_fetch_add(&n_sent, 1);
    {   // (what the statements add: bytes a second, logged every 10 s while any are sent)
        static _Atomic uint64_t bytes, t0;
        static _Atomic uint32_t msgs;
        uint64_t now = plat_now_ns(), z = 0;
        atomic_compare_exchange_strong(&t0, &z, now);
        atomic_fetch_add(&bytes, (uint64_t)len), atomic_fetch_add(&msgs, 1);
        uint64_t s0 = atomic_load(&t0);
        if (now - s0 >= 10000000000ull && atomic_compare_exchange_strong(&t0, &s0, now)) {
            uint64_t b = atomic_exchange(&bytes, 0);
            uint32_t k = atomic_exchange(&msgs, 0);
            rt_log("coop: en: seq: the Sequentials' statements: %.0f bytes a second over the last %.1f s (%u messages, payload only)", b / ((now - s0) / 1e9), (now - s0) / 1e9, k);
        }
    }
}

// ---- The copy: its owner's newest statement and the T it shows, read at phase 0, used at its nodes' updates ----
static struct { _Atomic uint32_t frame, ver; int64_t T, ns; int n; SeqRun r[SEQ_N]; } seq_copy[4096];   // (ver odd while written: a read across a write is dropped)
// A cell bound to another actor (coop_enemy.c, the cell's reset) keeps nothing of the last one's steps.
void en_seq_cell_reset(int cell) {
    if (cell < 0 || cell >= 4096) return;
    atomic_fetch_add(&seq_copy[cell].ver, 1);
    seq_copy[cell].n = -1;
    atomic_store(&seq_copy[cell].frame, 0);
    atomic_fetch_add(&seq_copy[cell].ver, 1);
    plat_mutex_lock(&own_lk);
    memset(&seq_own[cell], 0, sizeof seq_own[cell]);
    plat_mutex_unlock(&own_lk);
}

// The copy, at phase 0 (coop_enemy_copy.c pass 2, beside en_arm_stream_copy, with its owner's T this frame).
void en_seq_stream_copy(int cell, Enid id, int owner_peer, int64_t T) {
    if (cell < 0 || cell >= 4096 || (!seq_on() && !take_on())) return;
    MSeqS ms;
    uint64_t age = 0;
    int len = coop_ctr_latest(owner_peer, ENM_SEQS, en_state_key(id) ^ SEQ_KEY, &ms, sizeof ms, &age);
    atomic_fetch_add_explicit(&seq_copy[cell].ver, 1, memory_order_acq_rel);   // (odd: being written)
    seq_copy[cell].n = -1;   // (none to go by: the node runs as the game's own)
    if (len >= (int)offsetof(MSeqS, r) && age <= 3000000000ull && enid_eq(ms.id, id) && ms.n <= SEQ_N && len == (int)(offsetof(MSeqS, r) + ms.n * sizeof(SeqRun))) {
        seq_copy[cell].n = ms.n, seq_copy[cell].ns = ms.ns;
        memcpy(seq_copy[cell].r, ms.r, ms.n * sizeof(SeqRun));
    } else if (len > 0) atomic_fetch_add(&n_bad, 1);
    seq_copy[cell].T = T;
    atomic_store_explicit(&seq_copy[cell].frame, coop_sess_frame_no(), memory_order_release);
    atomic_fetch_add_explicit(&seq_copy[cell].ver, 1, memory_order_acq_rel);   // (even: whole again)
}

// Its owner's running child of this node at T: 0..0xfe a slot, -1 its owner had not entered it yet (or not the one
// after), -2 run as the game's own (its owner not in this node at T, or nothing to go by).
static int owner_at_ex(int cell, uint32_t file, uint16_t node, int fresh) {
    uint32_t v0 = atomic_load_explicit(&seq_copy[cell].ver, memory_order_acquire);
    if (v0 & 1) return -2;   // (being written at this moment: the game's own, this once)
    uint32_t fr = atomic_load_explicit(&seq_copy[cell].frame, memory_order_acquire);
    int n = seq_copy[cell].n;
    if (!fr || (fresh && coop_sess_frame_no() - fr > 2) || n < 0 || n > SEQ_N) return -2;
    int64_t T = seq_copy[cell].T, ns = seq_copy[cell].ns;
    SeqRun r = {0};
    int found = 0;
    for (int i = 0; i < n && !found; i++) if (seq_copy[cell].r[i].file == file && seq_copy[cell].r[i].node == node) r = seq_copy[cell].r[i], found = 1;
    atomic_thread_fence(memory_order_acquire);   // (the reads above before the second count: the review)
    if (atomic_load_explicit(&seq_copy[cell].ver, memory_order_relaxed) != v0) return -2;   // (written meanwhile: dropped)
    if (T - ns > SEQ_STALE_NS) return -2;   // (its statements stopped well before T)
    if (!found) return -2;   // (its owner does not run this node)
    int64_t end = r.on ? r.last_ns + SEQ_LEAD_NS : r.last_ns + SEQ_HALF_NS;
    if (T >= end) return -2;   // (its owner had left this node by T)
    if (T >= r.since_ns - SEQ_HALF_NS) return r.slot == 0xff ? -2 : r.slot;
    return r.prev == 0xff ? -1 : r.prev;
}
static int owner_at(int cell, uint32_t file, uint16_t node) { return owner_at_ex(cell, file, node, 1); }

// For a take-over (any code that makes this game the owner of a copy it showed): its old owner's running child of the
// node (file: the FNV-1a hash of its AINB file's name, as file_of reads it; node: its index, node+0x1c) at the T this
// game last showed, from the statement read at phase 0. 0..0xfe a slot; -1 its owner had not reached the slot it
// states; -2 its owner was not in that node at T, or no statement to go by (TOTK_COOP_EN_SEQ off, or none within
// 0.5 s of T).
static int owner_at(int cell, uint32_t file, uint16_t node);
int en_seq_owner_step(int cell, uint32_t file, uint16_t node) { return cell >= 0 && cell < 4096 ? owner_at(cell, file, node) : -2; }
// The same from the last statement this game read as a copy, however long ago, with that frame's T: after a take-over
// the cell is no longer read as a copy's, so en_seq_owner_step turns -2 within 2 frames while this one keeps the old
// owner's step at the last T this game showed. *T_out, when given, gets that T (0 when none was read).
int en_seq_last_step(int cell, uint32_t file, uint16_t node, int64_t *T_out) {
    if (cell < 0 || cell >= 4096) { if (T_out) *T_out = 0; return -2; }
    if (T_out) *T_out = atomic_load_explicit(&seq_copy[cell].frame, memory_order_acquire) ? seq_copy[cell].T : 0;
    return owner_at_ex(cell, file, node, 0);
}
// The hash file_of gives a node's file, for callers holding a node (en_seq_owner_step's file).
uint32_t en_seq_file_of(uint64_t node) { return node > 0x10000 ? file_of(node, NULL, 0) : 0; }

// ---- The take-over (above, "A take-over resumes its old owner's steps") ----
static struct { uint32_t until; uint8_t n; struct { uint32_t file; uint16_t node; } done[24]; } take[4096];
static _Atomic uint32_t n_take_arm;
// (coop_enemy_copy.c, at this game's take-over restart of the enemy's scheduler)
// take[] is written by the actor threads that update the enemy's nodes, so it is read and written under own_lk.
void en_seq_take_arm(int cell) {
    if (cell < 0 || cell >= 4096 || !take_on()) return;
    plat_mutex_lock(&own_lk);
    take[cell].until = coop_sess_frame_no() + TAKE_FRAMES, take[cell].n = 0;
    plat_mutex_unlock(&own_lk);
    atomic_fetch_add(&n_take_arm, 1);
}
// Counts per family (the actor's name) and graph file.
typedef struct { char fam[40], file[64]; uint32_t fh, resumed, same, stale, mismatch, none, range, unentered; } TakeRow;
static TakeRow take_rows[64];
static PlatMutex take_lk = PLAT_MUTEX_INIT;
static void take_count(uint64_t actor, uint64_t node, uint32_t fh, int what, int idx, int from, int to) {
    char fam[48] = "", fn[96] = "";
    coop_actor_name(actor, fam, sizeof fam);
    plat_mutex_lock(&take_lk);
    TakeRow *r = NULL;
    for (int i = 0; i < 64 && !r; i++) {
        if (!take_rows[i].fh) { r = &take_rows[i]; r->fh = fh; strncpy(r->fam, fam, sizeof r->fam - 1); file_of(node, fn, sizeof fn); strncpy(r->file, fn, sizeof r->file - 1); }
        else if (take_rows[i].fh == fh && !strncmp(take_rows[i].fam, fam, sizeof take_rows[i].fam - 1)) r = &take_rows[i];
    }
    uint32_t k = 0;
    if (r) k = ++*(what == 0 ? &r->resumed : what == 1 ? &r->same : what == 2 ? &r->stale : what == 3 ? &r->mismatch :
                   what == 5 ? &r->range : what == 6 ? &r->unentered : &r->none);
    TakeRow row = r ? *r : (TakeRow){0};
    plat_mutex_unlock(&take_lk);
    static const char *nm[] = {"resumed", "already there", "stale, skipped", "file or index mismatch, skipped", "not stated",
                               "stated child past the node's children, refused", "not entered here, skipped"};
    if (r && (k <= 3 || !(k % 50)))
        rt_log("coop: en: seq: take-over: %s %llx node %u of %s: %s (child %d -> %d); this family and graph: %u resumed, %u already there, %u stale, %u mismatched, %u not stated, %u past the children, %u not entered",
               fam, (unsigned long long)actor, idx, row.file, nm[what], from, to, row.resumed, row.same, row.stale, row.mismatch, row.none, row.range, row.unentered);
}
static int child_result(uint64_t node, int slot);   // (below)
static int child_count(uint64_t node);              // (below)
static uint32_t name_hash(const char *s) {   // (file_of's, of a name)
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return h;
}
static int paint_graph(uint32_t file) {   // ("Not a paint", above)
    return file == name_hash("GolemLittle.utility.root") || file == name_hash("Golem.utility.nocalcskip.root");
}
// (an owned node's update in its take-over's window: 1 when it was moved)
static int take_step(Cpu *c, int cell, uint64_t actor, uint64_t node, uint32_t file, uint16_t idx, uint8_t slot) {
    if (!take_on() || paint_graph(file)) return 0;
    {   // (each node once per take-over: its place in done[] taken under the lock, so two threads cannot both take it)
        int mine = 0;
        plat_mutex_lock(&own_lk);
        if ((int32_t)(take[cell].until - coop_sess_frame_no()) >= 0 && take[cell].n < 24) {
            int seen = 0;
            for (int i = 0; i < take[cell].n && !seen; i++) seen = take[cell].done[i].file == file && take[cell].done[i].node == idx;
            if (!seen) take[cell].done[take[cell].n].file = file, take[cell].done[take[cell].n].node = idx, take[cell].n++, mine = 1;
        }
        plat_mutex_unlock(&own_lk);
        if (!mine) return 0;
    }
    // (not entered here: its Enter starts it at its first child, as the copy path leaves such a node in en_seq_hook)
    if (slot == 0xff) { take_count(actor, node, file, 6, idx, -1, -1); return 0; }
    if (!atomic_load_explicit(&seq_copy[cell].frame, memory_order_acquire) || seq_copy[cell].n <= 0) { take_count(actor, node, file, 4, idx, slot, -1); return 0; }
    int64_t T = seq_copy[cell].T, ns = seq_copy[cell].ns;
    int n = seq_copy[cell].n, any_file = 0;
    SeqRun r = {0};
    int found = 0;
    for (int i = 0; i < n && i < SEQ_N; i++) {
        if (seq_copy[cell].r[i].file != file) continue;
        any_file = 1;
        if (seq_copy[cell].r[i].node == idx) r = seq_copy[cell].r[i], found = 1;
    }
    if (!found) { take_count(actor, node, file, any_file ? 3 : 4, idx, slot, -1); return 0; }
    if (T - ns > TAKE_STALE_NS || !r.on) { take_count(actor, node, file, 2, idx, slot, -1); return 0; }
    int j = T >= r.since_ns - SEQ_HALF_NS ? (r.slot == 0xff ? -1 : r.slot) : (r.prev == 0xff ? -1 : r.prev);
    if (j < 0) { take_count(actor, node, file, 4, idx, slot, -1); return 0; }
    // (j is the other game's number, up to 0xfe: checked against this node's own child count before any read by it)
    int nc = child_count(node);
    if (nc < 0 || j >= nc) { take_count(actor, node, file, 5, idx, slot, j); return 0; }
    if (child_result(node, j) < 0) { take_count(actor, node, file, 3, idx, slot, j); return 0; }   // (no child in that slot, read as child_result reads one)
    if (slot == j) { take_count(actor, node, file, 1, idx, slot, j); return 0; }
    coop_guest_call(c, MOD_MAIN_BASE + FN_SET_CHILD, node, (uint64_t)j, 0, 0);
    take_count(actor, node, file, 0, idx, slot, j);
    return 1;
}

// The nodes a copy holds: the flags put on each at its update, put back at its next (any role), and since when it is
// held. A place is taken only while its node is held and given up as soon as it is not, so the table holds the nodes
// held at once, not every node ever held. Its original flags are kept from the first update of a hold to its end and
// put back at every update, however many frames the graph skipped (a hit-stop, a stagger, a slow update rate), and at
// the end of the hold; never the flags this hold set, which the node would then keep for good (the review of the
// ENM_SEQS commits). A node is put back only while it is still a Sequential of the same actor (its memory may be
// another's once it is freed). Found by a scan of all places, so a place given up breaks no search.
#define HELD_N 64
#define HELD_MASK (FL_NOADV | FL_AGAIN)
static struct { _Atomic uint64_t node; uint64_t actor; uint32_t orig; int64_t since; uint32_t frame_in, n_in; } held[HELD_N];   // (orig: the node's own bits, 0x80000000 set when kept)
static uint64_t node_actor(uint64_t node) {
    uint64_t inst = coop_rd_ptr(node + 8), ip = inst ? coop_rd_ptr(inst + 8) : 0;
    return ip ? coop_rd_ptr(ip + 0x1f8) : 0;
}
static void held_put_back(int k, uint64_t node) {   // (the node's own bits back, if it is still that actor's Sequential)
    uint32_t fl = 0;
    if (!(held[k].orig & 0x80000000u) || node < 0x10000 || coop_rd_ptr(node) != MOD_MAIN_BASE + SEQ_VT || node_actor(node) != held[k].actor ||
        !coop_rd(node + 0x18, &fl, 4)) return;
    fl = (fl & ~HELD_MASK) | (held[k].orig & HELD_MASK);
    memcpy((void *)(uintptr_t)(node + 0x18), &fl, 4);
}
static int held_find(uint64_t node) {
    for (int k = 0; k < HELD_N; k++) if (atomic_load_explicit(&held[k].node, memory_order_relaxed) == node) return k;
    return -1;
}
static int held_take(uint64_t node) {
    int k = held_find(node);
    if (k >= 0) return k;
    uint32_t f = coop_sess_frame_no();
    for (k = 0; k < HELD_N; k++) {
        // (a free place, or one whose node has had no update for 120 frames: its copy gone mid-hold, say; that node gets
        // its own bits back first, if it is still there)
        uint64_t z = atomic_load_explicit(&held[k].node, memory_order_relaxed);
        if ((z == 0 || f - held[k].frame_in > 120) && atomic_compare_exchange_strong(&held[k].node, &z, node)) {
            if (z) held_put_back(k, z);
            held[k].orig = 0, held[k].actor = 0, held[k].since = 0, held[k].frame_in = 0, held[k].n_in = 0;
            return k;
        }
    }
    return -1;
}
static void held_give_up(int k) {   // (at the end of a hold: the node's own bits back, then the place freed)
    if (k < 0) return;
    held_put_back(k, atomic_load_explicit(&held[k].node, memory_order_relaxed));
    held[k].orig = 0, held[k].since = 0, atomic_store_explicit(&held[k].node, 0, memory_order_relaxed);
}
// The node's definition ("body" in research enemy/gaps/R74-sequential-child-advance.md, main+0xa82ffc step 3) and its
// graph's raw base: 0 when either cannot be read.
static uint64_t node_def(uint64_t node, uint64_t *base_out) {
    uint64_t inst = coop_rd_ptr(node + 8), g = inst ? coop_rd_ptr(inst + 0x10) : 0;
    if (!g) return 0;
    uint64_t defs = coop_rd_ptr(g + 0x48), base = coop_rd_ptr(g + 0x10);
    uint16_t idx = 0;
    int32_t off = 0;
    if (!defs || !base || !coop_rd(node + 0x1c, &idx, 2) || !coop_rd(defs + (uint64_t)idx * 0x3c + 0x14, &off, 4)) return 0;
    if (base_out) *base_out = base;
    return base + (uint64_t)(int64_t)off;
}
// The node's child count, u8 [body+0x94], as the game's own update (its last-child test) and main+0x244be0 (its
// "slot >= child count" refusal) read it (R74). -1 when it cannot be read.
static int child_count(uint64_t node) {
    uint64_t def = node_def(node, NULL);
    uint8_t n = 0;
    return def && coop_rd(def + 0x94, &n, 1) ? n : -1;
}
// The running child's result, read as the node's update reads it (R74; the lifted main+0xa82ffc's first lines). -1 for
// a slot outside the node's children, which is never read.
static int child_result(uint64_t node, int slot) {
    uint64_t inst = coop_rd_ptr(node + 8), base = 0, def = node_def(node, &base);
    int32_t o2 = 0;
    uint8_t first = 0, nc = 0;
    int16_t ci = 0;
    if (!def || slot < 0 || !coop_rd(def + 0x94, &nc, 1) || slot >= nc) return -1;
    if (!coop_rd(def + 0x95, &first, 1) || !coop_rd(def + ((uint64_t)first + (uint64_t)slot) * 4 + 0xa4, &o2, 4) || !coop_rd(base + (uint64_t)(int64_t)o2, &ci, 2) || ci < 0) return -1;
    uint32_t cnt = 0;
    coop_rd(inst + 0x60, &cnt, 4);
    uint64_t tab = coop_rd_ptr(inst + 0x68), child = tab ? coop_rd_ptr(tab + 8ull * (cnt > (uint32_t)ci ? (uint32_t)ci : 0)) : 0;
    uint32_t fl = 0;
    if (!child || !coop_rd(child + 0x18, &fl, 4)) return -1;
    return (int)(fl >> 30 & 3);
}

// The Sequential's update entry (main+0xa82ffc, x0 the node), every Element_Sequential of every graph: hot. 0: it runs.
int en_seq_hook(Cpu *c) {
    if (!seq_on() && !take_on()) return 0;
    uint64_t node = c->x[0];
    if (node < 0x10000 || coop_rd_ptr(node) != MOD_MAIN_BASE + SEQ_VT) return 0;
    uint32_t fl = 0, f = coop_sess_frame_no();
    if (!coop_rd(node + 0x18, &fl, 4)) return 0;
    int h = held_find(node);
    if (h >= 0 && (held[h].orig & 0x80000000u)) {   // (its own bits back at each update of a hold, whatever its age; set again below if it stays held)
        held_put_back(h, node);
        coop_rd(node + 0x18, &fl, 4);
    }
    uint64_t inst = coop_rd_ptr(node + 8), ip = inst ? coop_rd_ptr(inst + 8) : 0, actor = ip ? coop_rd_ptr(ip + 0x1f8) : 0;
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    int st = m ? atomic_load_explicit(&m->state, memory_order_relaxed) : 0, cell = m ? (int)(m - en_map) & 4095 : 0;
    if (!m || (st != EM_OWNED && st != EM_COPY) || (st == EM_COPY && !seq_on()) || !(listed(cell, actor) || (st == EM_OWNED && (state_all() || take_on())))) { held_give_up(h); return 0; }
    uint8_t slot = 0xff;
    uint16_t idx = 0;
    coop_rd(node + 0x1e, &slot, 1), coop_rd(node + 0x1c, &idx, 2);
    {   // (log: the first nodes seen, their file and actor, to confirm the actor path)
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 12) {
            char fn[96], an[48];
            file_of(node, fn, sizeof fn);
            rt_log("coop: en: seq: %s %llx (%s) node %u of %s, running child %d", coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, st == EM_COPY ? "a copy" : "run here", idx, fn, slot == 0xff ? -1 : slot);
        }
    }
    uint32_t file = file_of(node, NULL, 0);
    if (!file) { held_give_up(h); return 0; }
    if (st == EM_OWNED) {
        held_give_up(h);
        if (take_step(c, cell, actor, node, file, idx, slot)) coop_rd(node + 0x1e, &slot, 1);
        own_note(cell, file, idx, slot);
        return 0;
    }
    int j = slot == 0xff ? -2 : owner_at(cell, file, idx);   // (not entered: its Enter starts it at its first child, as the owner's)
    if (j == -2) { held_give_up(h); return 0; }
    if (j > slot) {   // its owner is further on: one child on, as the node's own update moves
        held_give_up(h);
        coop_guest_call(c, MOD_MAIN_BASE + FN_SET_CHILD, node, (uint64_t)slot + 1, 0, 0);
        uint32_t k = atomic_fetch_add(&n_adv, 1);
        if (k < 30 || k % 200 == 0) rt_log("coop: en: seq: the copy %llx's node %u: child %d -> %d, its owner's at %d (%u so far)", (unsigned long long)actor, idx, slot, slot + 1, j, k + 1);
        return 0;
    }
    int res = child_result(node, slot);
    if (res != 2 && res != 3) { held_give_up(h); return 0; }   // (its child still runs: nothing to hold)
    if (h < 0 && (h = held_take(node)) < 0) return 0;   // (no free place: the game's own, this once)
    if (held[h].frame_in != f) held[h].frame_in = f, held[h].n_in = 0;
    if (++held[h].n_in > 8) {   // (the loop guard: a node updated many times in one frame is left to the game)
        if (atomic_fetch_add(&n_loop, 1) < 4) rt_log("coop: en: seq: the copy %llx's node %u updated over 8 times in one frame: left to the game", (unsigned long long)actor, idx);
        held_give_up(h);
        return 0;
    }
    int64_t now = (int64_t)coop_sess_frame_ns();
    if (!held[h].since) held[h].since = now;
    if (now - held[h].since > SEQ_HOLD_MAX_NS) {
        if (atomic_fetch_add(&n_letgo, 1) < 20) rt_log("coop: en: seq: the copy %llx's node %u held at child %d for 2 s, its owner's at %d: let go", (unsigned long long)actor, idx, slot, j);
        held_give_up(h);
        return 0;
    }
    if (!(held[h].orig & 0x80000000u)) held[h].orig = (fl & HELD_MASK) | 0x80000000u, held[h].actor = actor;   // (the node's own, at the hold's first update only)
    uint32_t nf = (fl | FL_NOADV) & ~FL_AGAIN;
    memcpy((void *)(uintptr_t)(node + 0x18), &nf, 4);
    uint32_t k = atomic_fetch_add(&n_hold, 1);
    if (k < 30 || k % 500 == 0) rt_log("coop: en: seq: the copy %llx's node %u: child %d done (%d), its owner's at %d: held (%u held updates so far)", (unsigned long long)actor, idx, slot, res, j, k + 1);
    return 0;
}

// The 5 s line under TOTK_COOP_DEBUG (coop_enemy.c out_flush).
void en_seq_counts(char *out, int n) {
    snprintf(out, (size_t)n, "seq: %u stated, %u bad, %u moved on, %u held updates, %u let go, %u loops", atomic_load(&n_sent), atomic_load(&n_bad), atomic_load(&n_adv), atomic_load(&n_hold), atomic_load(&n_letgo), atomic_load(&n_loop));
}
