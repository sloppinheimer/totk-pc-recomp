// Co-op: the enemy sync's copies (docs/coop/enemy-sync.md sections 5 to 7).
//
// A copy is this game's own actor of an enemy another game runs. It does not think: the entries of its graph runners
// are turned away (en_copy_hook) and the runner its calc holds inline is emptied before every calc (the four writes).
// Its main body is static and it is put, before every calc, at the pose its owner stated for the time T this game
// shows that owner at; its animation slots are given the owner's commands by the game's own play request and their
// clocks are kept at the owner's. A held actor (new, or in the hold of this game's claim) is switched off the same
// way and stands where it was.
//
// The owner states an enemy as a whole value (STATE, unreliable, the latest per enemy): place, rotation, velocity,
// life points, and per animation slot the command's name hash, rate and the clocks of its blend controllers, read at
// phase 0. Nothing is sent as an event: a copy plays a command when the slot's stated command differs from its own,
// so a lost state costs a frame and no more. Command names travel once per name and peer (NAME, reliable).
//
// The record (once a second, and ten times a second per enemy for the report): see en_copy_phase0.
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_enemy.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

#define SEC 1000000000ull
#define FN_MOTION_TYPE 0xae4300     // (body, 0 static | 1 keyframed | 2 dynamic)
#define FN_PICK 0x1068608           // (an animation's random selector's pick: "A random pick")
static int pick_hook(Cpu *c);
#define FN_PLAY 0x4dc628            // (request, mode)

static int is_off(int st) { return st == EM_NEW || st == EM_HELD || st == EM_COPY; }

// ---- Command names ----------------------------------------------------------------------------------------------------
#define NAME_N 1024
typedef struct { _Atomic uint32_t hash; char name[40]; } Name;
static Name names[NAME_N];            // strings live for the session: the game keeps the pointer a play request gives
typedef struct { uint32_t hash; char name[40]; } MName;

static uint32_t fnv_str(const char *s) {
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return h ? h : 1;
}
uint32_t en_cmd_hash(const char *s) { return fnv_str(s); }   // (an AS command's name as EnSlot.cmd hashes it: coop_enemy_fx.c copy_as_make)
static const char *name_of(uint32_t hash) {
    for (uint32_t i = hash % NAME_N, k = 0; k < NAME_N; k++, i = (i + 1) % NAME_N) {
        uint32_t h = atomic_load_explicit(&names[i].hash, memory_order_acquire);
        if (h == hash) return names[i].name;
        if (!h) return NULL;
    }
    return NULL;
}
// 1: the name is new here. (Phase 0 and the net tick add, both under en_lock; update threads only read.)
static int name_add(uint32_t hash, const char *s) {
    for (uint32_t i = hash % NAME_N, k = 0; k < NAME_N; k++, i = (i + 1) % NAME_N) {
        uint32_t h = atomic_load(&names[i].hash);
        if (h == hash) return 0;
        if (h) continue;
        snprintf(names[i].name, sizeof names[i].name, "%s", s);
        atomic_store_explicit(&names[i].hash, hash, memory_order_release);
        return 1;
    }
    return 0;
}
void en_copy_burst(int id) {
    for (int i = 0; i < NAME_N; i++) {
        MName m;
        if (!(m.hash = atomic_load(&names[i].hash))) continue;
        memcpy(m.name, names[i].name, sizeof m.name);
        en_send(id, ENM_PLAY, &m, sizeof m);
    }
}
// An enemy this game runs let go of, or threw, what its slot held: told at once, so its copies let go at once.
typedef struct { Enid id; uint32_t slot; uint32_t thrown; uint64_t x3, x4; uint8_t req[0x30]; } MEquip;
void en_equip_event(uint64_t holder, int slot, int thrown, const uint8_t req[0x30], uint64_t x3, uint64_t x4) {
    EnCell *m = en_cell_of(holder);
    int16_t ei = m ? atomic_load(&m->en) : -1;
    if (ei < 0 || slot < 0 || slot >= EN_EQ_N) return;
    MEquip q;
    memset(&q, 0, sizeof q);
    q.id = en_tab[ei].id, q.slot = (uint32_t)slot, q.thrown = (uint32_t)thrown, q.x3 = x3, q.x4 = x4;
    if (req) memcpy(q.req, req, 0x30);
    if (req && thrown) { void en_foreign_scan(const char *what, const uint8_t *p, int n, int skip); en_foreign_scan("a throw's request", q.req, 0x30, -1); }   // coop_enemy_shot.c
    en_send_all(ENM_EQUIP, &q, sizeof q);
}
// The attention sender's client reason bytes ([[comps+0x130]]+0x24..0x64, one byte a client type: a client with a
// reason is not offered). They decide which prompts the player's game shows on this enemy: the two Sneakstrike
// clients, lock-on, auto-aim. They are written by graph nodes (the utility graph's stealth module, an interrupt node),
// so a copy kept the loaded zeros: every client offered at all times, and a Sneakstrike prompt on an enemy in battle
// (research R4 1.3). The owner states the 0x40 bytes when they change and a copy's are kept the same.
typedef struct { Enid id; uint8_t b[0x40]; } MAttn;
static uint64_t attn_sender(uint64_t actor) { return coop_rd_ptr(en_comps(actor) + 0x130); }   // (the component itself: its bytes at +0x24 are the reason masks)
static void attn_owner(En *e) {
    uint64_t s = attn_sender(e->actor);
    uint8_t b[0x40];
    if (!s) { static _Atomic int said0; if (atomic_fetch_add(&said0, 1) < 3) rt_log("coop: en: attention: %s has no attention sender at [[comps+0x130]]", e->name); return; }
    if (!coop_rd(s + 0x24, b, sizeof b) || (e->attn_have && !memcmp(b, e->attn, sizeof b))) return;
    {
        static _Atomic int said;
        int nz = 0;
        for (int k = 0; k < 0x40; k++) nz += b[k] != 0;
        if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: attention: %s %016llx (run here) states its client reasons: %d set (Sneakstrike awake %02x asleep %02x, lock-on %02x)", e->name, (unsigned long long)e->id.a, nz, b[0x2c], b[0x2d], b[0]);
    }
    memcpy(e->attn, b, sizeof b), e->attn_have = 1;
    MAttn m;
    m.id = e->id, memcpy(m.b, b, sizeof b);
    en_send_all(ENM_ATTN, &m, sizeof m);
}
// A copy's reasons are changed by the game's own setter (main+0x4e603c(sender, reason bit, client type, 1 offered | 0
// not), which also marks the clients' records), a few a frame, from the copy's pre-calc.
static void attn_copy(Cpu *c, uint64_t actor, En *e) {
    uint64_t s = e->attn_have ? attn_sender(actor) : 0;
    uint8_t b[0x40];
    int calls = 0;
    if (!s || !coop_rd(s + 0x24, b, sizeof b) || !memcmp(b, e->attn, sizeof b)) return;
    for (int t = 1; t < 0x40 && calls < 6; t++)
        for (int r = 0; r < 8 && calls < 6; r++)
            if ((b[t] ^ e->attn[t]) >> r & 1) coop_guest_call(c, MOD_MAIN_BASE + 0x4e603c, s, (uint64_t)r, (uint64_t)t, (uint64_t)!(e->attn[t] >> r & 1)), calls++;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: attention: the copy of %s %016llx is given its owner's client reasons, %d changes now (Sneakstrike awake %02x asleep %02x)", e->name, (unsigned long long)e->id.a, calls, e->attn[0x2c], e->attn[0x2d]);
}
static int swarm_msg(const CoopCtrMsg *m);   // (below: a Gloom Hands swarm's hand died)
int en_copy_msg(const CoopCtrMsg *m, int from) {
    if (swarm_msg(m)) return 1;   // (a Gloom Hands swarm's hand died: above)
    { int en_hitfx_msg(const CoopCtrMsg *m, int from); if (en_hitfx_msg(m, from)) return 1; }   // coop_enemy_hitfx.c: a blow's hit reaction
    { int en_fx_msg(const CoopCtrMsg *m); if (en_fx_msg(m)) return 1; }   // coop_enemy_fx.c
    { int en_arm_msg(const CoopCtrMsg *m); if (en_arm_msg(m)) return 1; }   // coop_enemy_arm.c
    { int en_sweep_msg(const CoopCtrMsg *m); if (en_sweep_msg(m)) return 1; }   // coop_enemy_arm.c: a sweep-out request
    { int en_act_msg(const CoopCtrMsg *m); if (en_act_msg(m)) return 1; }   // coop_enemy_act.c
    { int en_shs_msg(const CoopCtrMsg *m); if (en_shs_msg(m)) return 1; }   // coop_enemy_shot.c
    { int en_aim_msg(const CoopCtrMsg *m); if (en_aim_msg(m)) return 1; }   // coop_enemy_shot.c: a held shot's aim
    { int en_flux_msg(const CoopCtrMsg *m); if (en_flux_msg(m)) return 1; }   // coop_enemy_shot.c: a Flux Construct's block shot
    { int en_dynb_msg(const CoopCtrMsg *m); if (en_dynb_msg(m)) return 1; }   // coop_enemy_pose.c: a death's pieces made dynamic
    if (m->type == ENM_ATTN) {
        const MAttn *q = (const MAttn *)m->d;
        if (m->len != (int)sizeof *q) return 1;
        for (int i = 0; i < EN_N; i++)
            if (en_tab[i].used && enid_eq(en_tab[i].id, q->id) && en_tab[i].owner == m->from) memcpy(en_tab[i].attn, q->b, sizeof q->b), en_tab[i].attn_have = 1;
        return 1;
    }
    if (m->type == ENM_EQUIP) {
        const MEquip *q = (const MEquip *)m->d;
        if (m->len != (int)sizeof *q || q->slot >= EN_EQ_N) return 1;
        for (int i = 0; i < EN_N; i++)
            if (en_tab[i].used && enid_eq(en_tab[i].id, q->id) && en_tab[i].cell >= 0 && en_tab[i].owner == m->from)   // (its owner's word only)
            {
                EnCell *cm = &en_map[en_tab[i].cell];
                // (a throw is made by the copy itself, with the request its owner's enemy threw with: what flies here
                // is this game's own, and it is this game's Link it can hurt. A drop: the copy lets go at once.)
                {   // (one at a time: a second one while the first waits is not made)
                    if (!atomic_load_explicit(&cm->throw_due, memory_order_acquire))
                        memcpy(cm->throw_req, q->req, 0x30), cm->throw_x3 = q->x3, cm->throw_x4 = q->x4, cm->throw_slot = (uint8_t)q->slot,
                        cm->throw_drop = !q->thrown, atomic_store_explicit(&cm->throw_due, 1, memory_order_release);
                    else if (!q->thrown) atomic_fetch_or(&cm->eq_drop, (uint8_t)(1u << q->slot));
                }
                // (which path asked a copy to let go: this message, or the compare below; PLAN.md step 6.1's cliff run
                // had a copy let go of its sword at a hand-over while its new owner held one, and the log did not say)
                static _Atomic int said;
                if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: equip: %s %016llx: its owner %016llx says its enemy %s slot %u", en_tab[i].name, (unsigned long long)en_tab[i].id.a, (unsigned long long)m->from, q->thrown ? "threw what it held in" : "let go of what it held in", q->slot);
            }
        return 1;
    }
    if (m->type != ENM_PLAY) return 0;
    const MName *n = (const MName *)m->d;
    // (the name must hash to what it is given for: the first pair heard for a hash stays for the session, as the game
    // keeps the string's address, so a wrong pair from another game would have named every play and equipment of it)
    if (m->len == (int)sizeof *n && n->hash && memchr(n->name, 0, sizeof n->name) && fnv_str(n->name) == n->hash) name_add(n->hash, n->name);
    return 1;
}

// ---- The animation player of an actor ---------------------------------------------------------------------------------
static uint64_t anim_g(uint64_t a) { return coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(en_comps(a) + 0x40) + 0x18) + 0x18); }
static int anim_count(uint64_t g) {
    int32_t n = 0;
    return g && coop_rd(g + 0x18, &n, 4) && n > 0 ? (n > EN_SLOT_N ? EN_SLOT_N : n) : 0;
}
static uint64_t anim_slot(uint64_t g, int i) { return coop_rd_ptr(coop_rd_ptr(g + 0x20) + (uint64_t)i * 0x48); }
// (the frame record's "ct", coop_check.c: a copy's AS_update count, G+0xd8 (every run, ours too: clip_drive), slot 0's
// rate, S+0xd0, as its last catch-up left it, and G+0x126; 0 none)
int coop_enemy_clip_trace(uint64_t a, uint32_t *d8, float *rate, uint8_t *g126) {
    uint64_t g = anim_g(a), s = g ? anim_slot(g, 0) : 0, v = 0;
    *d8 = 0, *rate = -1, *g126 = 0;
    if (!g || !coop_rd(g + 0xd8, &v, 8)) return 0;
    coop_rd(g + 0x126, g126, 1);   // (bits 1 and 2: AS_update returns at once: clip_drive)
    *d8 = (uint32_t)v;
    if (s) coop_rd(s + 0xd0, rate, 4);
    return 1;
}
static void anim_cmd(uint64_t s, char *out, size_t n) {
    uint64_t p = s ? coop_rd_ptr(s + 0x10) : 0;
    out[0] = 0;
    if (!p || !coop_rd(p, out, n - 1)) { out[0] = 0; return; }
    out[n - 1] = 0;
    for (char *q = out; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
}
static uint64_t anim_ctx(uint64_t s, int *cur) {
    uint64_t x = s ? coop_rd_ptr(s + 0x50) : 0;
    uint8_t k = 0xff;
    if (!x || !coop_rd(x + 0x95, &k, 1) || k >= EN_CTRL_N) return 0;
    if (cur) *cur = k;
    return coop_rd_ptr(x + 0x28 + 8ull * k);
}
// ---- The drawn clip nodes ---------------------------------------------------------------------------------------------
// What the model draws is each active clip node's own time, not the slot's controller clock (research enemy/gaps/R53 1,
// the cheap step main+0x348680 [read]): the step moves each node's +4 by the slot rate x dt x the node's speed and puts
// that time through the clip's curve into the frame the model shows; the controller clock goes on beside it. A copy
// steered only that clock, and moved nodes with it only at a written jump (nodes_follow), so a node that ran at another
// time than the clock, an arm layer or the command a cross-fade leaves, drew a pose its owner never showed at that
// command and clock. The survey gate's first batch on main d4018200 [seen: its records, build/gate/b1 in the survey's
// worktree]: of the copies' drawn-pose frames over 0.15 m, 95 % were at the same command and clock as their owner's,
// and only 18 to 41 % of those matched any owner frame of that command within 0.4 s (those within a frame); the rest a
// pose the owner never drew, its right hand worst (bone n/4, Finger_A_1_R in a Bokoblin's 76 bones, in 55 to 77 % of
// them), one yaw fitting 1 to 5 %, twice as many in a command's first 0.3 s as after its first second, and the copy's
// weapon and hold state its owner's in all but 0.2 %. So the owner states its slots' active nodes (index, own time,
// length; slot 0's first, EN_ND_N in all) and the copy, before its AS update, compares each of its own active nodes of
// the same slot and index with its owner's time at T: the stated time plus the node's speed x (the slot's clock at T less
// the clock stated with it), wrapped by its length when it loops. Putting every node over a
// quarter unit off there each frame and steering the slot's catch-up by them drew a copy worse, 1,586 frames
// off became 3,096, and is out; the clock is steered, and nodes_follow moves its nodes. Only a slot whose nodes stood
// ND_PUT_U units or more off their owner's for ND_PUT_FR frames running is put there (PLAN.md O16): what a copy's clip arms
// comes at its nodes' times (facts/enemies.md 5.3), and the windows of nodes_follow miss some. A command its game played
// while it stood left the copy of a Treant_E 44.5 units behind for its whole clip, its clock its owner's all the while,
// and it armed at clock 92.5 what its owner armed at 48, 1.4 s late, and struck a Link (build/night-moves/Treant_D B,
// 201307.33); 734 copies of 316 logs since 2026-11-26 stood more than 5 units off for two motion lines or more. At most
// ND_PUTS times in one command: a node its own graph puts back each frame (a synchronised one) is left to it. Paired by the
// node's definition, not its record: a node that enters takes the lowest free record of its slot's fixed pool (the clip node's enter main+0x8e0fe4 scans S+0x178 for the first record with flag bit
// 0 clear and puts its index in the instance's +0x96, which the clip calc copies into the entry's +0x1a [read]), so in a
// cross-fade the records hang on what played before; the entry's instance (+0x20) holds its definition at +0 (the
// instance's init main+0x57c2c4 [read]), whose u16 at +0xa is its index in the ASB's node table (main+0x46ddf0 [read by
// the reader, research enemy/gaps/R65-data/index-assignment.md]). The n-th active node of a definition in a slot pairs
// with its owner's n-th (one command replayed in a fade has two), and the length must match. Compared, not written: the controllers'
// weights (ctx+0x6c, a controller present in both games) and slot 0's own fade (S+0x180, stepped by S+0x188 x dt in the
// cheap step main+0x348680 while S+0x18c is under 1 [read]), whose setting is not read; the motion line gives how far
// the copy's are off (check.py and en_report.py read none of it: for a reader).
// (the active node list [G+0xf8], as nodes_shift reads it) its count and array, 0 none
static uint32_t node_list(uint64_t g, uint64_t *arr) {
    uint8_t mode = 0;
    uint64_t lst = g ? coop_rd_ptr(g + 0xf8) : 0;
    uint32_t n = 0;
    *arr = 0;
    if (!lst || !coop_rd(g + 0x150, &mode, 1)) return 0;
    *arr = mode ? coop_rd_ptr(lst + 0x18) : coop_rd_ptr(lst + 8);
    if (!coop_rd(lst + (mode ? 0x10 : 0), &n, 4) || !*arr || n > 256) return 0;
    return n;
}
// (an entry of that list) its node record, slot and definition index; 0 not an active one or no definition read
static uint64_t node_rec(uint64_t g, uint64_t e, int *slot, int *def) {
    uint16_t ef = 0, dx = 0xffff;
    int16_t ix = -1;
    int8_t sl = -1;
    if (!e || !coop_rd(e + 0x18, &ef, 2) || !(ef & 0x40) || !coop_rd(e + 0x1a, &ix, 2) || ix < 0 || !coop_rd(e + 0x1c, &sl, 1) || sl < 0 || sl >= EN_SLOT_N) return 0;
    uint64_t S = anim_slot(g, sl), nodes = S ? coop_rd_ptr(S + 0x178) : 0, inst = coop_rd_ptr(e + 0x20), dp = inst ? coop_rd_ptr(inst) : 0;
    uint32_t cnt = 0;
    if (!nodes || !coop_rd(S + 0x170, &cnt, 4) || (uint32_t)ix >= cnt || !dp || !coop_rd(dp + 0xa, &dx, 2) || dx == 0xffff) return 0;
    *slot = sl, *def = dx;
    return nodes + (uint64_t)ix * 0x44;
}
// The clip node that plays the model's material animation k of id `id` (coop_enemy_fx.c, "A copy's material animations"): the
// list [G+0xf8] has the material nodes' entries at +0x18, their count at +0x10, beside the body's (+8, +0), and the slot
// setter (main+0x441970) puts each one's frame (entry +0x10) into the animation's own, entry +0x1d the animation's index,
// entry +0 the id's upper half; an entry's record is as a body node's (node_rec). So in every mode of G+0x150, which the setter
// does not look at [read: its material loop, main+0x441f74]; the byte picks the list the cheap step steps (main+0x3486c8), and
// is given as the animation is made (main+0x7f3610). 0: none, or none its own step moves.
uint64_t en_mat_node(uint64_t actor, int k, uint32_t id, float *t, float *len, int *loops) {
    uint64_t g = anim_g(actor), lst = g ? coop_rd_ptr(g + 0xf8) : 0, arr = lst ? coop_rd_ptr(lst + 0x18) : 0;
    uint32_t n = 0;
    if (!arr || !coop_rd(lst + 0x10, &n, 4) || n > 64) return 0;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t e = coop_rd_ptr(arr + 8ull * i);
        uint16_t an = 0;
        uint8_t at = 0xff;
        uint32_t nf = 0;
        float f = 0;
        int sl = -1, ix = -1;
        uint64_t nd = node_rec(g, e, &sl, &ix);
        if (!nd || !coop_rd(e, &an, 2) || an != id >> 16 || !coop_rd(e + 0x1d, &at, 1) || at != k) continue;
        if (!coop_rd(nd, &nf, 4) || (nf & 0x808) || !coop_rd(nd + 4, t, 4) || !coop_rd(nd + 0x14, len, 4) || !coop_rd(e + 0x10, &f, 4)) return 0;
        if (!isfinite(*t) || !isfinite(f) || fabsf(*t - f) > 1.5f) return 0;   // (its curve is not one frame a unit: its frames are not its time)
        *loops = (nf & 2) && *len > 0;
        return nd;
    }
    return 0;
}
static float node_wrap(float t, float len, int loops) {
    if (!(len > 0)) return t;
    if (loops) { t = fmodf(t, len); return t < 0 ? t + len : t; }
    return t < 0 ? 0 : t > len ? len : t;
}
// (a copy's slot's clip length in clock units, its one active node's length over its speed (nodes_shift's fields: +0xc
// the speed, +0x14 the length); 0 when the slot has no active node or more than one, a cross-fade's: coop_enemy_fx.c
// copy_as_make, "A command's last frames")
float en_slot_clip_len(uint64_t actor, int slot) {
    uint64_t g = anim_g(actor), arr = 0;
    uint32_t n = node_list(g, &arr);
    float len = 0;
    int found = 0;
    for (uint32_t k = 0; k < n; k++) {
        int sl = -1, def = -1;
        uint64_t nd = node_rec(g, coop_rd_ptr(arr + 8ull * k), &sl, &def);
        if (!nd || sl != slot) continue;
        float sp = 0, l = 0;
        if (++found > 1 || !coop_rd(nd + 0xc, &sp, 4) || !coop_rd(nd + 0x14, &l, 4) || !(sp > 0) || !(l > 0)) return 0;
        len = l / sp;
    }
    return found == 1 && isfinite(len) ? len : 0;
}
static void nodes_read(uint64_t g, EnState *st) {   // (the owner) its slots' active nodes, slot 0's first, and slot 0's fade
    uint64_t arr = 0;
    uint32_t n = node_list(g, &arr);
    uint64_t S0 = anim_slot(g, 0);
    st->ndn = 0, st->fd[0] = st->fd[1] = -1;
    if (S0) coop_rd(S0 + 0x180, &st->fd[0], 4), coop_rd(S0 + 0x188, &st->fd[1], 4);
    for (int pass = 0; pass < 2; pass++)
        for (uint32_t k = 0; k < n && st->ndn < EN_ND_N; k++) {
            int sl = -1, ix = -1;
            uint64_t nd = node_rec(g, coop_rd_ptr(arr + 8ull * k), &sl, &ix);
            uint32_t nf = 0;
            float t = 0, len = 0;
            if (!nd || (pass == 0) != (sl == 0) || !coop_rd(nd, &nf, 4) || (nf & 0x808) || !coop_rd(nd + 4, &t, 4) || !coop_rd(nd + 0x14, &len, 4) || !isfinite(t)) continue;
            EnNode *o = &st->nd[st->ndn++];
            o->def = (uint16_t)ix, o->slot = (uint8_t)sl, o->fl = (uint8_t)((nf & 2) ? 1 : 0), o->t = t, o->len = len;
        }
}
// (the copy, before its calc) slot `slot`'s active nodes against its owner's at T. clock: the slot's clock at T; rate:
// the rate its calc will step it at. Each paired node's error is in clock units (the node's own over its speed), against
// where its step would put it; with put, each paired node over a quarter unit off is put at its owner's time (its time
// before the step one step behind, its time played moved with it). Returns how many paired; *med their median error.
// A node under a blender (the AS node of type 6, which is always synchronised) does not step by its own +4: the blender
// keeps a phase of its own (its context's +0xb4, main+0x20c06c, stepped by its clips' +0x30) and hands it down, and a clip
// given one sets +4 from it (main+0x57a408, the context's +0xb0; main+0x57b4c4) [read]. So a time written there was gone at
// the next update: an Evermean's NoWeaponAttack, two clips blended, was put +27.5 four times in game B and stood 27.5 behind
// after each, and its arm came at clock 77 for its owner's 48, 0.73 s late, on a Link (build/run1b-1130/Treant_D, 33743.8,
// PLAN.md O16). The game has the way back: a node with flag bit 7 states its own time, (+4 less +0x10) over its length, when
// its blender asks (main+0x5fbe98, which clears the bit), and the blender takes the mean of what is stated as its phase;
// the cheap step sets it on every node whose time it puts back (main+0x348680) [read]. So each node written gets it.
#define ND_STATED 0x80u
static void node_stated(uint64_t nd) { __atomic_fetch_or((uint32_t *)(uintptr_t)nd, ND_STATED, __ATOMIC_SEQ_CST); }
// (a material's node put at time nt: its time before the step and its time played moved with it, as a body node's are)
void en_mat_node_put(uint64_t nd, float t, float nt, float len) {
    float tb = 0, np = 0, d = nt - t;
    if (d < -len / 2) d += len; else if (d > len / 2) d -= len;
    if (!coop_rd(nd + 8, &tb, 4) || !coop_rd(nd + 0x20, &np, 4)) return;
    tb = tb + d > 0 ? tb + d : 0, np = np + d > 0 ? np + d : 0;
    memcpy((void *)(uintptr_t)(nd + 4), &nt, 4), memcpy((void *)(uintptr_t)(nd + 8), &tb, 4), memcpy((void *)(uintptr_t)(nd + 0x20), &np, 4);
    node_stated(nd);
}
#define ND_PUT_U 3.f
#define ND_PUT_FR 10
#define ND_PUTS 4
static _Atomic uint32_t n_nd_put, n_nd_gave;   // (slots whose nodes were put at their owner's; those off again after ND_PUTS)
// slow: its owner's time rate. In a slow motion a node ahead of its owner's is not stepped (flag bit 3, which the node's next
// step takes off without stepping it: main+0x349444, main+0x57a408 [read]) until its owner's is there: half a unit ahead, a frame
// at full speed, is ten frames at a tenth, and a Moblin's copy took its attack off six frames before its owner did (clock 20.55
// for 21.3, build/run2-1130/Bokoblin, 36007.346). Not put back, which would raise what it had just raised.
// A node given its time (by its blender's phase: its instance's +0xa0 bit 7) is stepped by nothing that takes the bit off: left.
static int node_given(uint64_t e) {
    uint64_t inst = e ? coop_rd_ptr(e + 0x20) : 0;
    uint32_t f = 0;
    return !inst || !coop_rd(inst + 0xa0, &f, 4) || (f & 0x80);
}
static void nodes_meet(uint64_t actor, EnCell *m, uint64_t g, int slot, uint32_t cmd, float clock, float rate, float slow) {
    uint64_t arr = 0;
    int off = 0, put = 0, moved = 0;
    float worst = 0;
    if (m->nd_cmd[slot] != cmd) m->nd_cmd[slot] = cmd, m->nd_off[slot] = m->nd_puts[slot] = 0;
    put = m->nd_off[slot] >= ND_PUT_FR && m->nd_puts[slot] < ND_PUTS;
    uint32_t n = node_list(g, &arr);
    float dc = clock - m->show_ndc[slot < EN_SLOT_N ? slot : 0];
    for (uint32_t k = 0; k < n; k++) {
        int sl = -1, ix = -1;
        uint64_t nd = node_rec(g, coop_rd_ptr(arr + 8ull * k), &sl, &ix);
        if (!nd || sl != slot) continue;
        uint32_t nf = 0;
        float t = 0, sp = 0, len = 0;
        if (!coop_rd(nd, &nf, 4) || (nf & 0x808) || !coop_rd(nd + 4, &t, 4) || !coop_rd(nd + 0xc, &sp, 4) || !coop_rd(nd + 0x14, &len, 4) ||
            !(sp > 0) || !isfinite(t)) continue;
        int nth = 0;   // (this is the nth active node of its definition in the slot, counted in the list's order)
        for (uint32_t q = 0; q < k; q++) {   // (stepped nodes only, as the owner states them)
            int s2 = -1, d2 = -1;
            uint32_t f2 = 0;
            uint64_t r2 = node_rec(g, coop_rd_ptr(arr + 8ull * q), &s2, &d2);
            if (r2 && s2 == slot && d2 == ix && coop_rd(r2, &f2, 4) && !(f2 & 0x808)) nth++;
        }
        const EnNode *o = NULL;
        for (int j = 0; j < m->show_ndn && j < EN_ND_N && !o; j++)
            if (m->show_nd[j].slot == slot && m->show_nd[j].def == ix && nth-- == 0) o = &m->show_nd[j];
        if (!o || fabsf(o->len - len) > 0.01f) { atomic_fetch_add_explicit(&m->n_nd_miss, 1, memory_order_relaxed); continue; }
        float step = sp * 0.5f * rate;   // (what this calc's step adds: half a 30th per 60th of a second, as for the clock)
        float want = node_wrap(o->t + sp * dc, len, o->fl & 1), err = want - (t + step);
        if ((o->fl & 1) && len > 0) { err = fmodf(err, len); if (err > len / 2) err -= len; else if (err < -len / 2) err += len; }
        float eu = err / sp;
        atomic_fetch_add_explicit(&m->n_nd_pair, 1, memory_order_relaxed);
        if (fabsf(eu) <= 0.5f) atomic_fetch_add_explicit(&m->n_nd_in, 1, memory_order_relaxed);
        if (fabsf(eu) > m->nd_err_max) m->nd_err_max = fabsf(eu);
        if (slow < 0.5f && eu < -0.5f * step / sp && eu > -1.5f && !(nf & 0xfd000) && !node_given(coop_rd_ptr(arr + 8ull * k))) __atomic_fetch_or((uint32_t *)(uintptr_t)nd, 8u, __ATOMIC_SEQ_CST);
        if (fabsf(eu) < ND_PUT_U) continue;
        off = 1;
        float nt = t + err, tb = 0, np = 0;
        int loops = (nf & 2) && len > 0;
        if (loops) nt = node_wrap(nt, len, 1);
        if (!put || nt < 0 || (!loops && len > 0 && nt >= len) || !coop_rd(nd + 8, &tb, 4) || !coop_rd(nd + 0x20, &np, 4)) continue;   // (its owner's at the clip's end: the end's own handling is not ours to write)
        tb = tb + err > 0 ? tb + err : 0, np = np + err > 0 ? np + err : 0;
        memcpy((void *)(uintptr_t)(nd + 4), &nt, 4), memcpy((void *)(uintptr_t)(nd + 8), &tb, 4), memcpy((void *)(uintptr_t)(nd + 0x20), &np, 4);
        node_stated(nd);
        moved++, worst = fabsf(eu) > fabsf(worst) ? eu : worst;
    }
    if (put && off) {
        m->nd_off[slot] = 0, m->nd_puts[slot] = (uint8_t)(m->nd_puts[slot] + (moved > 0));
        uint32_t n2 = moved ? atomic_fetch_add(&n_nd_put, 1) + 1 : 0;
        if (moved && m->nd_puts[slot] == ND_PUTS) atomic_fetch_add(&n_nd_gave, 1);
        if (moved && (n2 <= 60 || !(n2 % 200)))
            rt_log("coop: en: clip: the copy %llx's slot %d: %d clip node%s put at its owner's, %+.1f units, after %d frames off (%u such, %u slots given up after %d)", (unsigned long long)actor, slot, moved,
                   moved == 1 ? "" : "s", (double)worst, ND_PUT_FR, n2, atomic_load(&n_nd_gave), ND_PUTS);
    } else if (!off) m->nd_off[slot] = 0;
    else if (m->nd_off[slot] < 255) m->nd_off[slot]++;
}
// ---- An enemy's element generators (the survey gate's batch 4, its ice Chuchu) -----------------------------------------
// An element enemy's touch gives a Link its element: contacts of type 10 (fire), 11 (ice) or 12 (electric) at power 0
// and level 0, many a second, from its fire or ice Chuchu, electric Chuchu, Keese, Wizzrobe or Gibdo [seen: every such
// contact line in the gate's records]. A Link is touched in its own game by the copy there, as for every blow of an
// enemy on a Link (the owner's game has only its stand-in, which takes no contact: contacts_filter). What its body
// gives is its Chemical's generators: AI nodes switch them (OneShotChemicalSwitchGenerator, main+0x250efb0, calls
// main+0x1b2fcfc(Chemical, enable, index -1 all) on [comps+0x180], which sets bit 0 of [element+0x298]+0x50 for each
// element of the Chemical's list, count +0x50, first +0x48, the entries' offset +0x54, and marks it +0x94 |= 2
// [read]), in standup, die and the brain (research R62 3), and a copy, which runs no AI, kept what its standup left. In
// the gate's Chuchu record A's copy of B's ice Chuchu froze A's Link 613 times while B's had no attack armed [seen;
// whether B's generator was off then is not recorded]. So the game that runs it states which generators are on, and
// the copy's game switches its own to match, by the same call, before the copy's calc. The Condition slots' switch
// (OneShotEnemyAllChemicalSwitch, main+0x25224dc) only sets request bytes (+0x54 on, +0x55 off, from -1 to 0 [read]),
// whose resulting state is not read: not stated. The whole of it is out: the Chuchu test run of
// 2026-11-21 read every Chuchu's and Keese's generator bit 0 in every second, owner and copy, so this bit is not what
// gates a touch, or not what this reads [seen].
// (an actor's Chemical) its elements' enabled bits, bit k the k-th, up to 7; -1 none. *cnt: how many it walked (the
// game's call takes an index under the list's count only: past it, it reads through a null node)
static int chg_bits_n(uint64_t actor, uint64_t *chem, int *cnt);
static int chg_bits(uint64_t actor, uint64_t *chem) { int n; return chg_bits_n(actor, chem, &n); }
static int chg_bits_n(uint64_t actor, uint64_t *chem, int *cnt) {
    uint64_t ch = coop_rd_ptr(en_comps(actor) + 0x180), head = ch + 0x40, it = ch ? coop_rd_ptr(ch + 0x48) : 0;
    uint32_t n = 0;
    int32_t off = 0;
    *chem = ch, *cnt = 0;
    if (!ch || !coop_rd(ch + 0x50, &n, 4) || !n || n > 64 || !coop_rd(ch + 0x54, &off, 4)) return -1;
    int bits = 0;
    for (uint32_t k = 0; k < n && k < 7 && it && it != head; k++, (*cnt)++) {
        uint64_t node = it - (uint64_t)(int64_t)off, el = coop_rd_ptr(node + 0x10), g = el ? coop_rd_ptr(el + 0x298) : 0;
        uint8_t b = 0;
        if (!g || !coop_rd(g + 0x50, &b, 1)) return -1;
        bits |= (b & 1) << k;
        it = coop_rd_ptr(it + 8);
    }
    return bits;
}
int coop_enemy_chg_bits(uint64_t actor) { uint64_t ch; return chg_bits(actor, &ch); }   // (coop_check.c's record, either role)
// ---- The Gloom Hands' swarm wakes its hands in the copy's game too (research enemy/gaps/R74-gloom-hands.md, round 3) ----
// A MiasmaSwarm keeps its hands asleep in its kernel's state 6 and wakes them as it leaves it: the kernel ([comps+0x340],
// its own component) runs a table of 12 states, and main+0x1bba104(kernel+0x250, n) runs the old state's leave, the new
// state's enter, then stores n; state 6's enter sets each held hand's sleep bit (main+0x55251c), its leave
// (main+0x1bb4d70) clears it (main+0x9d5414) [read]. The swarm's AI asks those changes, and a copy runs no AI, so in the
// stage 1 run (build/run-gloom1) the copy's game never had a hand awake [seen: no live hand there]. So the game that runs
// the swarm states its kernel's state (EnState kst, + 1), and the copy's game makes each change of it through
// main+0x1bba104 on its own kernel, so each state's leave and enter run there as in the owner's, its own hands sleeping
// and waking with them. Not into or out of states 7 and 8, the stuck timer's give-up endings (main+0x1bbb964), whose
// modules are the AI's (they drop and delete) [read: R74 round 2 4; what each other state does is not read]. In stage
// 1's run the copy's kernel stood at state 0 while its owner's went 6, 2: a rule keyed on state 6 alone would not have
// woken anything there [seen]. Its hands are its own actors with their own AI
// (each game's hands grab and let go its own Link).
// Test (TOTK_COOP_TEST_GLOOM_KILL=<s>; survey_places.ps1's special "gloom-spring"): that long after the game that runs a
// swarm first states it, each of its hands has its life set to 0, so its swarm springs out (all hands gone) and the copy's
// follow of state 5 is seen. The life: the hand's life component [comps+0x2f8], its value at [L+0x1830]+8 [guess: R74
// round 5 names it as the Player's; that a hand dies of it natively is not read].
static void swarm_kill_test(uint64_t actor) {
    static int at = -2;
    static uint64_t first_ns;
    static int done;
    if (at == -2) { const char *v = cfg_get("TOTK_COOP_TEST_GLOOM_KILL"); at = v ? atoi(v) : -1; }
    if (at < 0 || done) return;
    uint64_t now = plat_now_ns();
    if (!first_ns) first_ns = now;
    if (now - first_ns < (uint64_t)at * 1000000000ull) return;
    int coop_swarm_hands(uint64_t comps, uint64_t *out, int max);   // coop_check.c
    uint64_t hands[16];
    int n = coop_swarm_hands(en_comps(actor), hands, 16), k = 0;
    for (int i = 0; i < n; i++) {
        uint64_t L = coop_rd_ptr(en_comps(hands[i]) + 0x2f8), v = L ? coop_rd_ptr(L + 0x1830) : 0;
        uint32_t life = 0;
        if (v && coop_rd(v + 8, &life, 4)) ST32(v + 8, 0), k++;
    }
    done = 1;
    rt_log("coop: swarm: test: the swarm %llx's %d hands given life 0 (%d of %d had a life value)", (unsigned long long)actor, n, k, n);
}
// ---- A swarm's hands die in every game (PLAN.md "The Gloom Hands", stage 3; ENM_SWARM) ---------------------------------
// Each game has the swarm's hands as its own actors (its holder's "MiasmaTentacle" entries, in the holder's order, the same
// in every game [guess: the same placement's data]), and each game's Link strikes its own. So a hand's death is told: the
// game that runs the swarm, when one of its hands dies, tells every game (kind 1), which gives its own hand of that index
// life 0; a copy's game, when one of its hands dies where its owner's was not told dead, tells the owner (kind 2), which
// kills its own and then tells every game. A kind 1 is taken only from the swarm's owner, a kind 2 only by the owner, the
// index below 16. Dead: the hand's life value 0, its life component [comps+0x2f8], value [L+0x1830]+8 [guess, R74 round
// 5], counted only once it was seen above 0. A hand that lives again (its swarm re-makes it; not read) is seen alive and
// may die again.
typedef struct { Enid id; uint32_t epoch; uint8_t kind, idx, pad[2]; } MSwarm;
static int sw_hand_life(uint64_t hand, uint32_t *life) {
    uint64_t L = coop_rd_ptr(en_comps(hand) + 0x2f8), v = L ? coop_rd_ptr(L + 0x1830) : 0;
    return v && coop_rd(v + 8, life, 4);
}
static void sw_hand_kill(uint64_t hand) {
    uint64_t L = coop_rd_ptr(en_comps(hand) + 0x2f8), v = L ? coop_rd_ptr(L + 0x1830) : 0;
    uint32_t life = 0;
    if (v && coop_rd(v + 8, &life, 4) && life) ST32(v + 8, 0);
}
int coop_swarm_hands(uint64_t comps, uint64_t *out, int max);   // coop_check.c
static void swarm_hands_phase0(void) {   // (phase 0, the enemy sync's lock held)
    uint64_t me = coop_ctr_me();
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->cell < 0 || !e->owner || strncmp(e->name, "MiasmaSwarm", 11) || !en_alive(e->actor, e->gen)) continue;
        uint64_t hands[16];
        int n = coop_swarm_hands(en_comps(e->actor), hands, 16);
        for (int k = 0; k < n; k++) {
            uint32_t life = 0;
            if (en_cell_of(hands[k]) || !sw_hand_life(hands[k], &life)) continue;   // (a hand the enemy sync holds: its death is the sync's, gate A)
            uint16_t bit = (uint16_t)(1u << k);
            if (life) { e->sw_seen |= bit, e->sw_dead &= (uint16_t)~bit, e->sw_told &= (uint16_t)~bit, e->sw_ack &= (uint16_t)~bit; continue; }
            if (!(e->sw_seen & bit)) continue;
            // (a copy's game sends its kind 2 again once a second until its owner's kind 1 for that hand comes: one sent
            // as the owner changed went to the game that no longer runs it)
            uint32_t fr = coop_sess_frame_no();
            if ((e->sw_dead & bit) && e->owner != me && (e->sw_told & bit) && !(e->sw_ack & bit) && fr - e->sw_resend >= 60) {
                MSwarm m = {e->id, e->epoch, 2, (uint8_t)k, {0}};
                en_send(en_peer_id(e->owner), ENM_SWARM, &m, sizeof m), e->sw_resend = fr;
            }
            if (e->sw_dead & bit) continue;
            e->sw_dead |= bit;
            if (e->sw_told & bit) continue;   // (its death came by word: not told back)
            MSwarm m = {e->id, e->epoch, (uint8_t)(e->owner == me ? 1 : 2), (uint8_t)k, {0}};
            if (e->owner == me) en_send_all(ENM_SWARM, &m, sizeof m);
            else en_send(en_peer_id(e->owner), ENM_SWARM, &m, sizeof m), e->sw_resend = fr;
            e->sw_told |= bit;
            float hp[3] = {0}, sp[3] = {0};
            coop_rd(hands[k] + COOP_ACTOR_POS, hp, 12), coop_rd(e->actor + COOP_ACTOR_POS, sp, 12);
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: swarm: %s %016llx's hand %d (%+.1f %+.1f %+.1f m from its swarm) died here: told %s", e->name, (unsigned long long)e->id.a, k, hp[0] - sp[0], hp[1] - sp[1], hp[2] - sp[2], e->owner == me ? "every game" : "its owner");
        }
    }
}
static int swarm_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_SWARM) return 0;
    const MSwarm *q = (const MSwarm *)m->d;
    if (m->len != (int)sizeof *q || q->idx >= 16 || (q->kind != 1 && q->kind != 2)) return 1;
    uint64_t me = coop_ctr_me();
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || !enid_eq(e->id, q->id) || e->cell < 0 || strncmp(e->name, "MiasmaSwarm", 11) || !en_alive(e->actor, e->gen)) continue;
        if (q->kind == 1 ? e->owner != m->from : e->owner != me) return 1;   // (a death from its owner; a death asked of the owner only)
        uint64_t hands[16];
        int n = coop_swarm_hands(en_comps(e->actor), hands, 16);
        if (q->idx >= n) return 1;
        if (en_cell_of(hands[q->idx])) return 1;   // (a hand the enemy sync holds: its death is the sync's; a life written on a copy is taken for a blow)
        uint16_t bit = (uint16_t)(1u << q->idx);
        e->sw_told |= bit;   // (killed by word: phase 0 does not tell it back, unless this game runs it and the word was a copy's)
        if (q->kind == 1) e->sw_ack |= bit;   // (its owner's word: a copy's kind 2 for it is not sent again)
        if (q->kind == 2) {
            if (e->sw_dead & bit) { MSwarm r = {e->id, e->epoch, 1, q->idx, {0}}; en_send_all(ENM_SWARM, &r, sizeof r); return 1; }   // (already dead here: its word again)
            e->sw_told &= (uint16_t)~bit;   // (the owner tells every game of its own hand's death in phase 0)
        }
        float hp[3] = {0}, sp[3] = {0};
        coop_rd(hands[q->idx] + COOP_ACTOR_POS, hp, 12), coop_rd(e->actor + COOP_ACTOR_POS, sp, 12);
        sw_hand_kill(hands[q->idx]);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: swarm: %s %016llx's hand %d (%+.1f %+.1f %+.1f m from its swarm) given life 0: %s", e->name, (unsigned long long)e->id.a, q->idx, hp[0] - sp[0], hp[1] - sp[1], hp[2] - sp[2], q->kind == 1 ? "its owner's died" : "it died in a copy's game");
        return 1;
    }
    return 1;
}
static int8_t swarm_state_of(uint64_t actor, const char *name) {   // (the owner: its kernel's state + 1; 0 not a swarm)
    if (strncmp(name, "MiasmaSwarm", 11)) return 0;
    swarm_kill_test(actor);
    uint64_t k = coop_rd_ptr(en_comps(actor) + 0x340);
    int32_t st = -1;
    return k && coop_rd(k + 0x250, &st, 4) && st >= 0 && st < 12 ? (int8_t)(st + 1) : 0;
}
// The body and form with the state (stage 2; research R74 round 5, read): the owner's AI swaps its body where it changes
// state, and a copy runs no AI, so the copy takes them from the state it follows. At the spring-out (state 5) the owner
// sets BodyType 0, "Ganondorf", and resets its BSA form; back to the swarm (state 6) BodyType 1, "Swarm", and the form
// "Swarm" [read: the graphs; that only these two states carry the swaps is not read]. The body: main+0x1bb9974(kernel,
// BodyType), the controller's matter body, kernel+0x134, a no-op when it matches. The form: main+0x88d524(BSA+0x1a88,
// &key, reset), which keeps the key's pointer (so a static one), then for a change clears BSA+0x24 bit 0x4000, for a
// reset calls main+0x88d794(BSA) and sets it (ChangeForm main+0xd1417c, ResetForm main+0x2502b40) [read]. The model's
// visibility, ForceNoHit and perception, other nodes of that step, are not made here.
static const char *const sw_key_swarm = "Swarm", *const sw_key_default = "cReservedDefaultFormChangeKey";
static void swarm_body(Cpu *c, uint64_t actor, EnCell *m, uint64_t k, int st) {
    // (the Phantom Ganon body from the owner's state 5 to its state 6; the form the body's: "Swarm" with the swarm body,
    // the reset one with the Ganon body. Each made only when it differs, and tried again at most once in 30 frames: a
    // call that did not take is not made every frame. The form is keyed on the form itself, not only on a body swap: a
    // copy that starts in state 6 with the swarm body kept its default form in the stage 1 run)
    if (st == 5) m->sw_ganon = 1;
    else if (st == 6) m->sw_ganon = 0;
    uint32_t fr = coop_sess_frame_no();
    if (fr - m->sw_try < 30) return;
    int want_body = m->sw_ganon ? 0 : 1;
    int32_t body = -1;
    uint64_t bsa = en_bsa(actor), fp = bsa ? coop_rd_ptr(bsa + 0x2628) : 0;
    char form[16] = "";
    if (fp) coop_rd(fp, form, sizeof form - 1);
    int form_ok = want_body ? !strcmp(form, "Swarm") : strcmp(form, "Swarm") != 0;
    if (!coop_rd(k + 0x134, &body, 4) || (body == want_body && (form_ok || !bsa))) return;
    m->sw_try = fr;
    if (body != want_body) coop_guest_call(c, MOD_MAIN_BASE + 0x1bb9974, k, (uint64_t)want_body, 0, 0);
    if (bsa && !form_ok) {
        if (want_body == 1) {   // (ChangeForm, main+0xd1417c)
            coop_guest_call(c, MOD_MAIN_BASE + 0x88d524, bsa + 0x1a88, (uint64_t)(uintptr_t)&sw_key_swarm, 0, 0);
            ST32(bsa + 0x24, LD32(bsa + 0x24) & ~0x4000u);
        } else if (!(LD32(bsa + 0x24) & 0x4000u)) {   // (ResetForm, main+0x2502b40: only while its bit is clear, as there)
            coop_guest_call(c, MOD_MAIN_BASE + 0x88d524, bsa + 0x1a88, (uint64_t)(uintptr_t)&sw_key_default, 1, 0);
            coop_guest_call(c, MOD_MAIN_BASE + 0x88d794, bsa, 0, 0, 0);
            ST32(bsa + 0x24, LD32(bsa + 0x24) | 0x4000u);
        }
    }
    int32_t now = -1;
    char form2[16] = "";
    coop_rd(k + 0x134, &now, 4);
    fp = bsa ? coop_rd_ptr(bsa + 0x2628) : 0;
    if (fp) coop_rd(fp, form2, sizeof form2 - 1);
    if (m->kst_said < 30) m->kst_said++, rt_log("coop: swarm: the copy %llx's body from %d to %d (now %d), its form from \"%.12s\" to \"%.12s\", with its owner's state %d", (unsigned long long)actor, body, want_body, now, form, form2, st);
}
// ---- A copy hand's link to its swarm (PLAN.md "The Gloom Hands", gate D; research R74 rounds 2, 3, 6) ----------------
// A hand's actions read its TentacleInfo, an actor-blackboard pointer (key 0x231c4a98) to its swarm kernel's slot that
// names it, which its brain's OneShotMiasmaTentacleInitialize sets (main+0x25447d4) and a copy, whose brain never runs,
// never has; one of its actions run by the act layer without it read through a null at node+0x50 and crashed both games
// (main+0x2375b00, build/gate-a). So before a copy hand's action is run, its TentacleInfo is set as the node sets it: the
// slot of its own game's swarm kernel whose +0x18 is the hand (count kernel+0x748, the slots behind [kernel+0x750], 0x58
// each), stored by the blackboard's own setter main+0x2371a44(blackboard, index, &value). The blackboard is
// main+0x9f7a78(hand); the key's index is found as main+0x26b4908 finds it: open addressing over the {hash, index}
// table at [bb+0x2b8], count at bb+0x2c4, from hash % count; the value's array is [bb+0x290], the index under bb+0x288.
// [guess: that the Initialize node's other two steps, the hand's link to its swarm and its controller unit's mode 2, are
// not needed for its actions; the act layer's run says]
static int sw_tinfo_index(uint64_t bb) {
    uint64_t tab = coop_rd_ptr(bb + 0x2b8);
    uint32_t cnt = 0;
    if (!tab || !coop_rd(bb + 0x2c4, &cnt, 4) || !cnt || cnt > 4096) return -1;
    uint32_t start = 0x231c4a98u % cnt, k = start;
    do {
        uint32_t h = 0, ix = 0;
        if (!coop_rd(tab + (uint64_t)k * 8, &h, 4) || !h) return -1;
        if (h == 0x231c4a98u) { coop_rd(tab + (uint64_t)k * 8 + 4, &ix, 4); return (int32_t)ix; }
        k = k + 1 < cnt ? k + 1 : 0;
    } while (k != start);
    return -1;
}
static void hand_tinfo(Cpu *c, uint64_t hand, EnCell *m) {   // (a MiasmaTentacle in the sync, copy or owned, before its calc)
    uint64_t bb = coop_guest_call(c, MOD_MAIN_BASE + 0x9f7a78, hand, 0, 0, 0);
    int ix = bb > 0x10000 ? sw_tinfo_index(bb) : -1;
    int32_t n = 0;
    uint64_t vals = bb > 0x10000 ? coop_rd_ptr(bb + 0x290) : 0;
    static _Atomic int said_why;
    if (ix < 0 || !vals || !coop_rd(bb + 0x288, &n, 4) || ix >= n) {   // (no such key: said, a few times)
        if (atomic_fetch_add(&said_why, 1) < 6) rt_log("coop: swarm: hand %llx: no TentacleInfo key on its blackboard (blackboard %llx, index %d, values %llx, count %d)", (unsigned long long)hand, (unsigned long long)bb, ix, (unsigned long long)vals, n);
        return;
    }
    if (coop_rd_ptr(vals + (uint64_t)ix * 8)) return;   // (set already)
    uint64_t slot = 0;
    for (int i = 0; i < EN_N && !slot; i++) {   // (its own game's swarm whose kernel's slot names it)
        En *e = &en_tab[i];
        if (!e->used || e->cell < 0 || strncmp(e->name, "MiasmaSwarm", 11) || !en_alive(e->actor, e->gen)) continue;
        uint64_t k = coop_rd_ptr(en_comps(e->actor) + 0x340), arr = k ? coop_rd_ptr(k + 0x750) : 0;
        uint32_t ns = 0;
        if (!arr || !coop_rd(k + 0x748, &ns, 4) || ns > 16) continue;
        for (uint32_t s = 0; s < ns && !slot; s++) if (coop_rd_ptr(arr + (uint64_t)s * 0x58 + 0x18) == hand) slot = arr + (uint64_t)s * 0x58;
    }
    if (!slot) {
        if (atomic_fetch_add(&said_why, 1) < 6) rt_log("coop: swarm: hand %llx: no TentacleInfo, and no swarm kernel slot here names it", (unsigned long long)hand);
        return;
    }
    static _Alignas(16) uint64_t val;
    val = slot;
    coop_guest_call(c, MOD_MAIN_BASE + 0x2371a44, bb, (uint64_t)ix, (uint64_t)(uintptr_t)&val, 0);
    int ok = coop_rd_ptr(vals + (uint64_t)ix * 8) == slot;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: swarm: the hand %llx's TentacleInfo (%s) set to its swarm's slot %llx: %s", (unsigned long long)hand,
                                                atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY ? "a copy" : "run here", (unsigned long long)slot, ok ? "taken" : "refused");
}
static void swarm_follow(Cpu *c, uint64_t actor, EnCell *m) {   // (the copy, before its calc)
    if (!m->show_kst) return;
    int want = m->show_kst - 1;
    uint64_t k = coop_rd_ptr(en_comps(actor) + 0x340);
    int32_t st = -1;
    if (!k || !coop_rd(k + 0x250, &st, 4) || st < 0 || st >= 12 || st == 7 || st == 8 || want == 7 || want == 8) return;
    uint64_t x[31], sp = c->sp, pc = c->pc, lr = c->x[30];
    memcpy(x, c->x, sizeof x);
    swarm_body(c, actor, m, k, want);
    if (st == want) { memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc, c->x[30] = lr; return; }
    coop_guest_call(c, MOD_MAIN_BASE + 0x1bba104, k + 0x250, (uint64_t)want, 0, 0);
    memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc, c->x[30] = lr;
    int32_t now = -1;
    coop_rd(k + 0x250, &now, 4);
    if (m->kst_said < 20) m->kst_said++, rt_log("coop: swarm: the copy %llx's kernel from state %d to its owner's %d (now %d): its hands %s", (unsigned long long)actor, st, want, now, want == 6 ? "put to sleep" : st == 6 ? "woken" : "as they were");
}
// ---- An element enemy's touch (research enemy/gaps/R68-element-touch-gate.md) ---------------------------------------
// A fire, ice or electric enemy's touch on a Link (contact type 10, 11 or 12, power 0) is an attack its own Condition
// component arms. Its update main+0x269400, called from the model phase main+0x245030, walks the Condition slots
// ([comps+0x1a8], count +0x140, 0x100 bytes each from [+0x148]). For a slot whose static parameter names an element
// with a touch, it arms when that element's state bit in the slot's word +0x2c is on: bit 0 (burning) for fire, bit 7
// for ice, bit 6 for electric. The arm goes through main+0x1c4dee0 -> main+0x1bf327c, into the SensorHit's slot 2, on
// the sensor "Condition", "Condition2" or "Condition3". When the bit is off, main+0x2762cc disarms [read, R68 2].
// The slot update main+0x322450 sets those bits from the switch bytes the AI's OneShotEnemyAllChemicalSwitch writes
// (+0x54, +0x55), or from the slot's element when neither is set [read]. A copy runs no AI, so its bits follow its own
// elements, and its touch can come when its owner's does not, or fail to come when it does.
// So the game that runs an enemy states each slot's three bits (EnState cdw). In the copy's game, around the copy's
// model phase, the copy's bits are set to its owner's, so its Condition update arms and disarms as its owner's did. They
// are put back after, so the copy's own slot update never sees them and switches nothing in its elements:
// main+0x322450 calls main+0x1b2ff18 into the element when its ice bit changes [read]. That update's one caller,
// main+0x2ff5d0, is called from the job phase main+0x2f9910 and the phases main+0x194fd7c and main+0x1951200, not from
// the model phase [read: their callers; an indirect call from the model phase is not ruled out]. The chemical update
// main+0x255160 runs in the same phase, after the Condition update, and reads the frozen bit, which is not written
// here (elements/E2 1); what else it reads of the word is not read. On by default since 2026-11-24: with it off,
// pose-pack's build/phx-b4 had an Ice Chuchu's copy touch B's Link 40 times in 0.1 s while
// its owner's ice bit was off, and with it on, in build/run-cond-chuchu and parts-hang's build/survey-cond2 (both under
// the 58 fps rule, so not judged), at the Chuchu places 193 copy touches came while the owner's bit was on and 1 while it
// was off (a Zonau_Golem_Dark's, not a Chuchu's), the armed slots alike in 738 of 743 seconds, and no game died.
// Test (TOTK_COOP_EN_TEST_COND_OFF=<s>,<d>[,<name prefix>]): that long after this game first stated such an enemy (name
// prefix, default Enemy_Chuchu), it states that enemy's touch bits all off for d seconds, so the copy's touches stop
// for that window while its owner's go on; logged at both edges.
static uint64_t cnd_slots(uint64_t actor, uint32_t *n) {   // (the slots, *n their count up to 8; 0 none)
    uint64_t t = coop_rd_ptr(actor + 0x228), cc = t ? coop_rd_ptr(t + 0x1a8) : 0, sl = cc ? coop_rd_ptr(cc + 0x148) : 0;
    *n = 0;
    if (!sl || !coop_rd(cc + 0x140, n, 4) || !*n) return 0;
    if (*n > 8) *n = 8;
    return sl;
}
// (an actor's touch bits: 0x80000000 | its slot count << 24 | for slot i, at bit 3i: 1 fire (+0x2c bit 0), 2 ice
// (bit 7), 4 electric (bit 6); 0 none. Either role: the copy's are its own, read outside its model phase)
static uint32_t cnd_bits(uint64_t actor) {
    uint32_t n = 0, w = 0, out = 0;
    uint64_t sl = cnd_slots(actor, &n);
    if (!sl) return 0;
    for (uint32_t i = 0; i < n; i++)
        if (coop_rd(sl + i * 0x100 + 0x2c, &w, 4)) out |= ((w & 1) | (w >> 6 & 2) | (w >> 4 & 4)) << (3 * i);
    return 0x80000000u | n << 24 | out;
}
uint32_t coop_enemy_cnd_bits(uint64_t actor) { return cnd_bits(actor); }   // (coop_check.c's record)
// (an actor's slots armed by its Condition update: bit i when slot i's word +0x24 has 0x200, which main+0x269400 sets
// when main+0x1c4dee0 armed, and clears with bits 8 to 11 each update [read]; 0x80000000 | count << 24; 0 none)
static uint32_t cnd_armed(uint64_t actor) {
    uint32_t n = 0, w = 0, out = 0;
    uint64_t sl = cnd_slots(actor, &n);
    if (!sl) return 0;
    for (uint32_t i = 0; i < n; i++) if (coop_rd(sl + i * 0x100 + 0x24, &w, 4) && (w & 0x200)) out |= 1u << i;
    return 0x80000000u | n << 24 | out;
}
uint32_t coop_enemy_cnd_armed(uint64_t actor) { return cnd_armed(actor); }   // (coop_check.c's record)
static void cnd_of(uint64_t actor, const char *name, EnState *s) {   // (the owner)
    s->cdw = cnd_bits(actor);
    static int at = -2, dur, phase;
    static char pre[40];
    static uint64_t first_ns, who;
    if (at == -2) {
        const char *v = cfg_get("TOTK_COOP_EN_TEST_COND_OFF");
        at = v ? atoi(v) : -1;
        const char *k = v ? strchr(v, ',') : NULL, *k2 = k ? strchr(k + 1, ',') : NULL;
        dur = k ? atoi(k + 1) : 5;
        snprintf(pre, sizeof pre, "%s", k2 ? k2 + 1 : "Enemy_Chuchu");
    }
    if (at < 0 || !s->cdw || phase == 2 || strncmp(name, pre, strlen(pre)) || (who && who != actor)) return;
    uint64_t now = plat_now_ns();
    if (!first_ns) first_ns = now, who = actor;
    if (now - first_ns < (uint64_t)at * 1000000000ull) return;
    if (now - first_ns >= (uint64_t)(at + dur) * 1000000000ull) {
        phase = 2;
        rt_log("coop: en: test: %s %llx's touch bits stated as they are again", name, (unsigned long long)actor);
        return;
    }
    if (!phase) phase = 1, rt_log("coop: en: test: %s %llx's touch bits stated off for %d s (they are %06x)", name, (unsigned long long)actor, dur, s->cdw & 0xffffff);
    s->cdw &= 0xff000000u;
}
static _Atomic uint32_t n_cnd_phase, n_cnd_set;   // (copies' model phases run with their owner's bits, and slot words changed, since the summary)
// The model phase of a copy whose owner stated its touch bits (coop_spawn.c, before the pose's phase hook): its slots
// take the owner's three bits, the phase runs with the rest of its hooks, then each slot gets its own bits back, unless
// the game changed those bits during the phase (then the game's stand). 1: the phase was run here.
int en_cond_phase(Cpu *c, uint64_t addr) {
    static __thread int deep;
    if (deep || addr != MOD_MAIN_BASE + 0x245030) return 0;
    uint64_t actor = c->x[0];
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY) return 0;
    uint64_t t0 = plat_now_ns();   // (this path's own time, the phase it runs aside: the "en: cond:" line's ms)
    uint32_t want = m->show_cdw, n = 0;
    uint64_t sl = (want & 0x80000000u) ? cnd_slots(actor, &n) : 0;
    if (!sl) return 0;
    uint32_t own = want >> 24 & 0xf, k = n < own ? n : own, saved[8], put[8];
    int changed = 0;
    for (uint32_t i = 0; i < k; i++) {
        uint64_t a = sl + i * 0x100 + 0x2c;
        uint32_t w = 0, b = want >> (3 * i) & 7;
        if (!coop_rd(a, &w, 4)) { k = i; break; }
        saved[i] = w, put[i] = (w & ~0xc1u) | (b & 1) | (b & 2) << 6 | (b & 4) << 4;
        if (put[i] != w) memcpy((void *)(uintptr_t)a, &put[i], 4), changed++;
    }
    uint64_t t1 = plat_now_ns();
    deep = 1, c->pc = addr;
    rt_dispatch(c);
    deep = 0;
    uint64_t t2 = plat_now_ns(), r0 = c->x[0];
    for (uint32_t i = 0; i < k; i++) {
        uint64_t a = sl + i * 0x100 + 0x2c;
        uint32_t w = 0;
        if (coop_rd(a, &w, 4) && (w & 0xc1u) == (put[i] & 0xc1u) && put[i] != saved[i]) {
            w = (w & ~0xc1u) | (saved[i] & 0xc1u);
            memcpy((void *)(uintptr_t)a, &w, 4);
        }
    }
    atomic_fetch_add_explicit(&n_cnd_phase, 1, memory_order_relaxed);
    if (changed) atomic_fetch_add_explicit(&n_cnd_set, (uint32_t)changed, memory_order_relaxed);
    static _Atomic uint64_t own_ns, phase_ns;   // (this path's own time and the phases it ran, since the last line)
    static _Atomic uint64_t said_ns;   // (once in 10 s)
    static _Atomic uint32_t said_fr;
    uint64_t now = plat_now_ns();
    atomic_fetch_add_explicit(&own_ns, (t1 - t0) + (now - t2), memory_order_relaxed);
    atomic_fetch_add_explicit(&phase_ns, t2 - t1, memory_order_relaxed);
    uint64_t was = atomic_load_explicit(&said_ns, memory_order_relaxed);
    if (now - was > 10000000000ull && atomic_compare_exchange_strong(&said_ns, &was, now)) {
        uint32_t fr = coop_sess_frame_no(), f0 = atomic_exchange(&said_fr, fr), nf = was && fr > f0 ? fr - f0 : 0;
        double ms = atomic_exchange(&own_ns, 0) / 1e6, pms = atomic_exchange(&phase_ns, 0) / 1e6;
        rt_log("coop: en: cond: %u copies' model phases with their owner's touch bits, %u slot words changed for them, in 10 s; "
               "this path's own time %.3f ms (%.4f ms a frame over %u frames), the phases it ran %.3f ms",
               atomic_exchange(&n_cnd_phase, 0), atomic_exchange(&n_cnd_set, 0), ms, nf ? ms / nf : 0.0, nf, pms);
    }
    c->x[0] = r0;
    return 1;
}
static void slots_read(uint64_t actor, EnState *st, int learn) {
    uint64_t g = anim_g(actor);
    int n = anim_count(g);
    st->nslot = (uint8_t)n;
    for (int i = 0; i < n; i++) {
        EnSlot *o = &st->sl[i];
        uint64_t s = anim_slot(g, i), x = s ? coop_rd_ptr(s + 0x50) : 0;
        char cmd[40];
        memset(o, 0, sizeof *o);
        anim_cmd(s, cmd, sizeof cmd);
        if (!cmd[0]) continue;
        o->cmd = fnv_str(cmd);
        if (learn && name_add(o->cmd, cmd)) { MName m; memset(&m, 0, sizeof m); m.hash = o->cmd, snprintf(m.name, sizeof m.name, "%s", cmd); en_send_all(ENM_PLAY, &m, sizeof m); }
        coop_rd(s + 0xd0, &o->rate, 4);
        uint8_t k = 0;
        if (!x || !coop_rd(x + 0x95, &k, 1) || k >= EN_CTRL_N) continue;
        o->cur = k, o->n = EN_CTRL_N;
        for (int j = 0; j < EN_CTRL_N; j++) {
            uint64_t ctx = coop_rd_ptr(x + 0x28 + 8ull * j);
            if (ctx) coop_rd(ctx + 0x68, &o->c[j].clock, 4), coop_rd(ctx + 0x6c, &o->c[j].weight, 4);
        }
    }
    nodes_read(g, st);
}

// How fast this game moved each slot's clock, against the rate it states (EnSlot.pace), for a copy that runs the clip
// on between two states a second apart (en_copy_phase0, no state after T). The owner's game may step a far enemy's
// clip on some frames only (its own LOD), its stated rate staying 1: in the seventh survey's Keese run game A stated a
// hovering Keese once a second (B's Link 40.01 m from it, 1 cm past the 40 m within which a state goes every frame,
// A's 44.8 m), its Hover clock moving 15 units a second at rate 1, and B's copy,
// run on at the stated rate, went 15 units ahead in each second and was written back at each state, phase p95 0.304 s
// [read: both records and B's motion lines, "1 states taken" in each of those seconds]. Each frame's step of the clock
// (the same command and controller, frame after frame) is averaged against the rate's step over 16 frames; a step back
// (a loop or a restart) or one over four times the rate's (a write) is not counted. Stated after 8 such frames, and a
// state is sent when it is first known or moves by a tenth, so a copy stated once a second has it from a command's
// first 0.15 s, not from its next second. Replayed on that Keese's record, its copy's phase p95 over those 4 s would be
// 0.023 s (0.067 s stated after 20 frames, 0.400 s with no state sent for it), against 0.467 s at the stated rate
// [read: the scratch replay of A's frame lines, its states once a second as sent].
// The actor's time rate against real time is stated in each slot's trate and the pace is measured against it, so a copy
// plays its owner's slow motion from the frame it starts to the frame it ends (the pace alone caught it after 8 to 16
// frames, smoothed), and the pace keeps saying only how its owner's game stepped the clip (its LOD). [read: the per-actor
// frame driver main+0x2f1554] Each actor has a time layer (u32 actor+0x530, or its vtable +0x1b8); G = [[main+0x395da70]]
// holds 16 layer rates at G+0xb0 (stride 8) and a game speed at G+0x130. The driver writes layer[k] / layer[0] to
// actor+0x280 and runs the actor's whole calc (vtable +0x188: its AI, its moves, its animation) with the frame's step
// times that, the thread's step being G+0x10 x layer[k] x G+0x130. A world slow (bow, flurry rush: the causes at
// main+0x362dd98, HitStop, Guard, Bow, Scope, PreAvoid, Avoid, AvoidAttack, EventSlow1..4) lowers layer 0, and an enemy in
// layer 0 reads actor+0x280 = 1: so the rate against real time is actor+0x280 x layer[0] x the game speed.
static _Atomic uint32_t n_slow_stated, n_slow_played;   // (states with an owner's slowed enemy; copies' slots played slowed by it)
// An actor's time rate against real time (slots_pace's read: actor+0x280 x layer 0's rate x the game speed), 1 when not read.
static float en_abs_rate(uint64_t actor) {
    uint64_t gp = coop_rd_ptr(MOD_MAIN_BASE + 0x395da70), G = gp ? coop_rd_ptr(gp) : 0;
    float tr = 1, l0 = 1, sp = 1;
    if (!coop_rd(actor + 0x280, &tr, 4) || !isfinite(tr) || tr < 0 || tr > 4) tr = 1;
    if (G && coop_rd(G + 0xb0, &l0, 4) && coop_rd(G + 0x130, &sp, 4) && isfinite(l0) && isfinite(sp) && l0 >= 0 && l0 <= 4 && sp >= 0 && sp <= 4) tr *= l0 * sp;
    return tr;
}
static void slow_say(void) {   // (the 30 s line of both sides)
    static _Atomic uint64_t said_ns;
    uint64_t now = plat_now_ns(), was = atomic_load(&said_ns);
    if ((atomic_load(&n_slow_stated) || atomic_load(&n_slow_played)) && now - was > 30000000000ull && atomic_compare_exchange_strong(&said_ns, &was, now))
        rt_log("coop: en: slow: %u states of this game's slowed enemies (time rate under 1), %u frames a copy here played its owner's slow motion",
               atomic_load(&n_slow_stated), atomic_load(&n_slow_played));
}
static void slots_pace(En *e, EnState *s, double dt, uint32_t frame) {
    int next = e->pace_frame + 1 == frame;
    e->pace_frame = frame;
    float tr = en_abs_rate(e->actor);
    {   // (and the asked slow its calc now runs at: en_slow_calc scales the step, actor+0x280 does not show it)
        EnCell *mc = en_cell_of(e->actor);
        if (mc && mc->slow_role == 2 && mc->slow_applied && frame - mc->slow_applied <= 2 && mc->slow_factor > 0 && mc->slow_factor < 1) tr *= mc->slow_factor;
    }
    uint8_t trb = (uint8_t)(1 + (tr > 1 ? 1 : tr) * 254 + 0.5f);
    if (trb && trb < 250) atomic_fetch_add(&n_slow_stated, 1);
    if ((trb > e->trate_said ? trb - e->trate_said : e->trate_said - trb) > 25 && !e->send_burst) e->send_burst = 1;   // (a slow begun or ended: sent now)
    e->trate_said = trb;
    slow_say();
    for (int k = 0; k < EN_SLOT_N; k++) {
        EnSlot *o = &s->sl[k];
        o->trate = trb;
        if (k >= s->nslot || !o->cmd || !(o->rate > 0) || o->cur >= EN_CTRL_N) { e->pace_cmd[k] = 0; continue; }
        float clk = o->c[o->cur].clock, want = (float)(o->rate * (tr > 1 ? 1 : tr) * dt * 30.0);
        if (!next || o->cmd != e->pace_cmd[k] || o->cur != e->pace_cur[k] || !(dt > 0.001 && dt < 0.1)) {
            e->pace_cmd[k] = o->cmd, e->pace_cur[k] = o->cur, e->pace_clk[k] = clk, e->pace_got[k] = e->pace_want[k] = 0, e->pace_n[k] = 0, e->pace_said[k] = 0;
            continue;
        }
        float step = clk - e->pace_clk[k];
        e->pace_clk[k] = clk;
        if (step >= 0 && step <= 4 * want + 0.05f) {
            e->pace_got[k] += (step - e->pace_got[k]) / 16, e->pace_want[k] += (want - e->pace_want[k]) / 16;
            if (e->pace_n[k] < 255) e->pace_n[k]++;
        }
        if (e->pace_n[k] >= 8 && e->pace_want[k] > 0) {
            float part = e->pace_got[k] / e->pace_want[k];
            o->pace = (uint8_t)(1 + (part < 0 ? 0 : part > 1 ? 1 : part) * 254 + 0.5f);
            if (!e->pace_said[k] || (o->pace > e->pace_said[k] ? o->pace - e->pace_said[k] : e->pace_said[k] - o->pace) > 25) {
                e->pace_said[k] = o->pace;
                if (!e->send_burst) e->send_burst = 1;
            }
        }
    }
}

// What each equipment slot of an actor holds, as the hash of the held actor's name (0: nothing). The equipment user
// is [comps+0x230]; its slot links are 0x18 apart from +0x20, each an actor link (+8 the reference object, whose
// +0x40 is the actor; +0x10 the actor's id).
// Nor one going away (state 7 to 11), as the game's own test of a slot link has it (main+0x1b2f20, read in Ghidra
// 2026-11-19): in PLAN step 6.1's second west run a dying Middle's copy was asked to delete its sword when its owner's
// Die let go of its own (the delete answered 1), and a second on this game still read the copy holding it, a 2 s
// "equip" difference [guess: the sword was then going away; the per-second equip line now gives its state].
static uint64_t equip_held(uint64_t eu, int s) {   // the actor a slot holds, 0 none (its link's id must be the actor's)
    uint64_t ref = eu ? coop_rd_ptr(eu + 0x20 + (uint64_t)s * 0x18 + 8) : 0, held = ref ? coop_rd_ptr(ref + 0x40) : 0;
    uint32_t id = 0, gen = 0;
    int32_t st = -1;
    if (!held || !coop_rd(eu + 0x20 + (uint64_t)s * 0x18 + 0x10, &id, 4) || !coop_rd(held + 0x10, &gen, 4) || id != gen) return 0;
    if (!coop_rd(held + COOP_ACTOR_STATE, &st, 4) || (st >= 7 && st <= 11)) return 0;
    return held;
}
// What an enemy wears, gone by a blow (an Octorok's grass or rock, a Bokoblin's or Lizalfos's horn, a Hinox's greave):
// the placed objects' destroy notice (coop_players.c destroy_watch) keyed it by each game's own world key, which is not
// the same in two games for an object its enemy made: in build/survey-octa3 B's Link broke the grass on B's copy of an
// Octorok ("OctObj_Grass_05 (key 0264155b) was destroyed here"), A answered "not here", and A's own broke under
// 65360ff5, which B had not either; A's enemy wore it 2 s after B's had none. It is told by its enemy's identity (the
// enemy sync's, the same in every game) and its slot instead. These two are read without the sync's lock, as
// coop_enemy_key reads a cell's identity.
int coop_enemy_worn_list(uint64_t *obj, uint64_t *ha, uint8_t *rt, uint8_t *slot, int max) {   // what each enemy here wears now
    int n = 0;
    for (int i = 0; i < EN_MAP_N && n < max; i++) {
        EnCell *m = &en_map[i];
        uint64_t a = atomic_load_explicit(&m->actor, memory_order_relaxed), eu;
        if (a <= 1 || !m->hash || !(eu = coop_rd_ptr(en_comps(a) + 0x230))) continue;
        for (int k = 0; k < EN_EQ_N && n < max; k++) {
            uint64_t h = equip_held(eu, k);
            if (h) obj[n] = h, ha[n] = m->hash, rt[n] = m->rt, slot[n] = (uint8_t)k, n++;
        }
    }
    return n;
}
// Whether an object noted worn in that enemy's slot went as a destroy of what it wore: 1 its enemy here is alive (state
// 2 to 6, its life over 0) and that slot still links that object, as the object goes; 2 its enemy is alive and the slot
// no longer links it (it left the slot first: knocked out of a hand, picked up, dropped); 0 its enemy is gone, going or
// dead (what it wore goes with it, or drops at its death). Only 1 is told: a drop or a death is another event, which the
// equipment state and the death sync carry. The slot's link is read raw here, without equip_held's test of the
// object's own state, which the destroy has already moved on.
int coop_enemy_worn_went(uint64_t ha, int rt, int slot, uint64_t obj) {
    if (!ha || slot < 0 || slot >= EN_EQ_N) return 0;
    for (int i = 0; i < EN_MAP_N; i++) {
        EnCell *m = &en_map[i];
        uint64_t a = atomic_load_explicit(&m->actor, memory_order_relaxed);
        int32_t st = 0;
        if (a <= 1 || m->hash != ha || !m->rt != !rt) continue;
        if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || en_hp_of(a) <= 0) return 0;
        uint64_t eu = coop_rd_ptr(en_comps(a) + 0x230), ref = eu ? coop_rd_ptr(eu + 0x20 + (uint64_t)slot * 0x18 + 8) : 0;
        return ref && coop_rd_ptr(ref + 0x40) == obj ? 1 : 2;
    }
    return 0;
}
// This game's enemy of that identity and what its slot holds now (0 none); runs_here 1 when this game runs the enemy
uint64_t coop_enemy_worn_held(uint64_t ha, int rt, int slot, uint64_t *enemy, int *runs_here) {
    *enemy = 0, *runs_here = 0;
    if (!ha || slot < 0 || slot >= EN_EQ_N) return 0;
    for (int i = 0; i < EN_MAP_N; i++) {
        EnCell *m = &en_map[i];
        uint64_t a = atomic_load_explicit(&m->actor, memory_order_relaxed);
        if (a <= 1 || m->hash != ha || !m->rt != !rt) continue;
        *enemy = a, *runs_here = atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY;
        return equip_held(coop_rd_ptr(en_comps(a) + 0x230), slot);
    }
    return 0;
}
// An equipment create's own bookkeeping in the equipment user, per kind (the create's second argument: eq_kind),
// read in Ghidra:
// - the create (main+0xaf100c) first releases the kind's pending pool record at +0x1430[kind], then on success sets
//   bit kind of +0x43a4, +0x43a8[kind] = 1 and +0x43ac[kind] = its fourth argument, and keeps the new record there;
// - the equipment user's update (main+0x619fa0) turns state 1 into 2 when the record's status is 3 (made), or into 3
//   when it is 4 (failed; +0x4600 bit 45 is set then, not at the create);
// - when the holder's state (+0x24) is 4, main+0x4997c0, called at the update's end, takes each kind in state 2 out of
//   its record (main+0x4d2cbc), sets the state to 0x2_0000_0000 and equips the actor (main+0x4f3834), or deletes it
//   when the equip refuses.
// So a create is in flight while the bit is set and the state is 1 or 2, and a second create cancels the first.
// A slot's create kind. The equip step main+0x4997c0 reads each kind's state at +0x43ac + kind * 8 and equips into the
// slot of its call (main+0x4f3834's third argument): slots 0 to 7 from kinds 0, 1, 2, 7, 8, 12, 13, 14 [read: its eight
// calls]. The static equipment node (OneShotEquipmentUserRequestCreateStaticEquipmentFromBB, main+0x2526aa4) makes its
// kind from its slot parameter 1 to 7 by the table at main+0x2d09558 (main+0x1c93c60), the same kinds. So an Octorok's
// hiding grass (OctObj_Grass_05, _07, _08), its AI's slot 7, is kind 14: the copy had -1 there and never made it, though
// it saw its owner's (13 "this game's copy nothing" lines on slot 7, and none on slots 1, 2, 5, 6, in the 222 logs of
// 2026-11-24's runs from 17:00; survey-mark1's Snow Octorok hid again in a new grass in A alone). So slot 7 is given, and
// only an Octorok's thing (eq_slot_takes). The slots 1, 2, 5 and 6 are not: no log ever showed a copy without one. They
// hold a Gloom swarm's own weapons (1, 2), a Guard's pipe (5) and a Hinox's greaves (5, 6), all made by each game's own
// enemy; a greave a Link broke here would be made again before its owner's broke, and slot 5's name is now and then
// another actor's, as the slot still names a gone one's memory (NormalArrow, Weapon_Bow_004, Weapon_Shield_004 and an
// insect on Guards in the kept logs), which a copy would be given [seen: every "slot N holds" line of the kept runs].
static const int8_t eq_kind[EN_EQ_N] = {0, -1, -1, 7, 8, -1, -1, 14};
static int eq_kind_of(int k) { return k < 0 || k >= EN_EQ_N ? -1 : eq_kind[k]; }
static int eq_slot_takes(int k, const char *name) { return k != 7 || !strncmp(name, "OctObj_", 7); }
typedef struct { uint8_t bit, red; uint32_t st, w3; uint64_t rec; uint16_t rst; int32_t hst; } EqCreate;
static int eq_create_state(uint64_t actor, int kind, EqCreate *s) {
    memset(s, 0, sizeof *s), s->hst = -1;
    uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230);
    uint32_t bits = 0, rs = 0;
    uint8_t b3fc = 0;
    if (!eu || kind < 0 || kind > 0x13 || !coop_rd(eu + 0x43a4, &bits, 4) || !coop_rd(eu + 0x43a8 + (uint64_t)kind * 8, &s->st, 4)) return 0;
    coop_rd(eu + 0x43ac + (uint64_t)kind * 8, &s->w3, 4);
    s->bit = (uint8_t)(bits >> kind & 1);
    s->rec = coop_rd_ptr(eu + 0x1430 + (uint64_t)kind * 8);
    if (s->rec && coop_rd(s->rec, &rs, 4)) s->rst = (uint16_t)rs;
    coop_rd(actor + COOP_ACTOR_STATE, &s->hst, 4);
    if (coop_rd(actor + 0x3fc, &b3fc, 1)) s->red = b3fc & 3;   // (the calc's reduced body: clip_drive)
    return 1;
}
static int eq_create_pending(const EqCreate *s) { return s->bit && (s->st == 1 || s->st == 2); }
static void eq_create_text(const EqCreate *s, char *b, size_t n) {
    snprintf(b, n, "pending bit %u, state %u (w3 %u), record %s status %u, the copy's state %d, %s body", s->bit, s->st, s->w3, s->rec ? "set" : "none", s->rst, s->hst, s->red ? "reduced" : "full");
}
static void equip_read(uint64_t actor, uint32_t eq[EN_EQ_N], int learn) {
    uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230);
    for (int s = 0; s < EN_EQ_N; s++) {
        eq[s] = 0;
        uint64_t held = equip_held(eu, s);
        if (!held) continue;
        char nm[40] = "";
        coop_actor_name(held, nm, sizeof nm);
        if (!nm[0]) continue;
        eq[s] = fnv_str(nm);
        if (learn && name_add(eq[s], nm)) { MName m; memset(&m, 0, sizeof m); m.hash = eq[s], snprintf(m.name, sizeof m.name, "%s", nm); en_send_all(ENM_PLAY, &m, sizeof m); }
    }
}
// The same, with what is fused to each held thing (the link at +0xb0 of its [comps+0x208]) and the slot's state byte
// ([equipment user+0x4620+slot]: 2 drawn, 4 put away; research R13 section 3). No attachment is read for the bow
// (slot 3): while an enemy nocks an arrow (ArrowReload, ArrowDraw) that link gives the arrow its prepare made, which a
// copy, whose prepare is refused or replayed apart, never has; stated, it made the copy let go of its bow to make it
// again "with the attachment", which failed and left the bow gone in one game for good (research R30 1). A bow takes
// no fused material in the enemies' placements (research G8 3.1).
static void equip_read_more(uint64_t actor, uint32_t att[EN_EQ_N], uint8_t eqs[EN_EQ_N], int learn) {
    uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230);
    for (int s = 0; s < EN_EQ_N; s++) {
        att[s] = 0, eqs[s] = 0;
        uint64_t ref = eu ? coop_rd_ptr(eu + 0x20 + (uint64_t)s * 0x18 + 8) : 0, held = ref ? coop_rd_ptr(ref + 0x40) : 0;
        if (!held) continue;
        coop_rd(eu + 0x4620 + (uint64_t)s, &eqs[s], 1);
        eqs[s] &= 0x3f;
        {   // whether what the slot holds is shown (B.34): the slot's visible byte (+0x570 + slot * 0x100 + 0xf4), which the
            // nodes EquipmentUserRequestSetVisible set through main+0xced8c0 with bit 0x200 of the slot's command word
            // (+0xf0); in the top two bits: 0x40 stated, 0x80 shown
            uint8_t vb = 0;
            if (coop_rd(eu + 0x570 + (uint64_t)s * 0x100 + 0xf4, &vb, 1)) eqs[s] |= (uint8_t)(0x40 | (vb ? 0x80 : 0));
        }
        uint64_t wc = coop_rd_ptr(en_comps(held) + 0x208), aref = wc ? coop_rd_ptr(wc + 0xb0 + 8) : 0, a = aref ? coop_rd_ptr(aref + 0x40) : 0;
        int32_t ast = 0;
        char nm[40] = "";
        if (s == 3 || !a || !coop_rd(a + COOP_ACTOR_STATE, &ast, 4) || ast < 2 || ast > 6) continue;
        coop_actor_name(a, nm, sizeof nm);
        if (!nm[0]) continue;
        att[s] = fnv_str(nm);
        if (learn && name_add(att[s], nm)) { MName m; memset(&m, 0, sizeof m); m.hash = att[s], snprintf(m.name, sizeof m.name, "%s", nm); en_send_all(ENM_PLAY, &m, sizeof m); }
    }
}

// For the mismatch checker (coop_check.c), of any actor, owned, copy or neither: each animation slot's command and
// the clock of its current blend controller, and each equipment slot's held thing, state byte (2 drawn, 4 put away)
// and visible byte (B.34: +0x570 + slot * 0x100 + 0xf4; -1 for a slot that holds nothing). The same reads as
// slots_read, equip_read and equip_read_more, without telling other games any name. Returns the slot count.
int en_read_anim(uint64_t actor, char cmd[EN_SLOT_N][40], float clock[EN_SLOT_N]) {
    uint64_t g = anim_g(actor);
    int n = anim_count(g);
    for (int i = 0; i < EN_SLOT_N; i++) {
        cmd[i][0] = 0, clock[i] = 0;
        if (i >= n) continue;
        uint64_t s = anim_slot(g, i), ctx = anim_ctx(s, NULL);
        anim_cmd(s, cmd[i], 40);
        if (ctx) coop_rd(ctx + 0x68, &clock[i], 4);
    }
    return n;
}
void en_read_equip(uint64_t actor, char held[EN_EQ_N][40], uint8_t eqs[EN_EQ_N], int8_t shown[EN_EQ_N]) {
    uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230);
    for (int s = 0; s < EN_EQ_N; s++) {
        uint64_t h = equip_held(eu, s);
        uint8_t vb = 0;
        held[s][0] = 0, eqs[s] = 0, shown[s] = -1;
        if (!h) continue;
        coop_actor_name(h, held[s], 40);
        coop_rd(eu + 0x4620 + (uint64_t)s, &eqs[s], 1);
        eqs[s] &= 0x3f;
        if (coop_rd(eu + 0x570 + (uint64_t)s * 0x100 + 0xf4, &vb, 1)) shown[s] = vb ? 1 : 0;
    }
}

// ---- An enemy's AI memory (enemy-sync.md B.2) --------------------------------------------------------------------------
// What a graph keeps in the actor's blackboard and acts on later belongs to the enemy, not to the game that ran it: a
// Wizzrobe's IsMagicWeather is set by its weather action and, while it is set, the graph that always runs asks for the
// weather and shoots a fireball at intervals (research R8c). It stayed in the game that had run the summon: the rain
// stopped when the other game took the Wizzrobe over and began again when it came back (a play session, 2026-11-16).
// The bools below travel in STATE as bits (0x80: stated at all; bit k: key k is true; a key the actor's blackboard does
// not have reads false) and a copy's own blackboard is given them, so a game that takes the enemy over finds them.
// The blackboard ([[[actor+0x228]+0]+0x10]): its bools' section at +0x198 (count +0, values +8, a table of {u32 hash,
// s32 index} at +0x30 of the size at +0x3c; keys are murmur3_32 of the name: coop_ctn.c bb_index), a lock byte per
// bool at [+0x1e0] and a change counter per bool at [+0x1f0], as the game's own setter writes them
// (ExecuteBlackboardSetBool, main+0x740b68, its actor case: a locked bool is left, the counter goes up by one).
static const char *const mem_keys[] = {"IsMagicWeather", "IsShootMagicObj"};
#define MEM_N ((int)(sizeof mem_keys / sizeof *mem_keys))
static uint32_t murmur3(const char *s) {
    uint32_t h = 0, k, n = (uint32_t)strlen(s), i = 0;
    for (; i + 4 <= n; i += 4) {
        memcpy(&k, s + i, 4);
        k *= 0xcc9e2d51u, k = k << 15 | k >> 17, k *= 0x1b873593u;
        h ^= k, h = h << 13 | h >> 19, h = h * 5 + 0xe6546b64u;
    }
    k = 0;
    switch (n & 3) {
    case 3: k ^= (uint32_t)(uint8_t)s[i + 2] << 16;   // fallthrough
    case 2: k ^= (uint32_t)(uint8_t)s[i + 1] << 8;    // fallthrough
    case 1: k ^= (uint8_t)s[i], k *= 0xcc9e2d51u, k = k << 15 | k >> 17, k *= 0x1b873593u, h ^= k;
    }
    h ^= n, h ^= h >> 16, h *= 0x85ebca6bu, h ^= h >> 13, h *= 0xc2b2ae35u, h ^= h >> 16;
    return h;
}
static int mem_index(uint64_t bb, int key) {
    static uint32_t hash[MEM_N];
    if (!hash[key]) hash[key] = murmur3(mem_keys[key]);
    uint64_t tab = bb ? coop_rd_ptr(bb + 0x198 + 0x30) : 0;
    int32_t size = 0, count = 0;
    if (!tab || !coop_rd(bb + 0x198 + 0x3c, &size, 4) || !coop_rd(bb + 0x198, &count, 4) || size <= 0 || size > 4096) return -1;
    uint32_t at = hash[key] % (uint32_t)size;
    for (int i = 0; i < size; i++, at = (at + 1) % (uint32_t)size) {
        struct { uint32_t hash; int32_t index; } e;
        if (!coop_rd(tab + 8 * (uint64_t)at, &e, 8) || !e.hash) return -1;
        if (e.hash == hash[key]) return e.index >= 0 && e.index < count ? e.index : -1;
    }
    return -1;
}
static uint64_t mem_bb(uint64_t actor) {
    uint64_t c0 = coop_rd_ptr(en_comps(actor));
    return c0 ? coop_rd_ptr(c0 + 0x10) : 0;
}
// A Horriblin's way of moving (the eleventh survey's Horablin FAIL; research enemy/moves Horriblin-hang-arming). Its
// animation tree picks the clip of a command by the animation blackboard's int HorablinMovingType: 0 the clips on the
// ground (MeleeWeaponAttack's Attack_Lsword, armed at clock 38 to 43 as TwoHandWeaponBasic, type 17), other values the
// ceiling and creeping ones (the upside-down jab, ThrustWeaponBasic, type 20, at 19 to 24) [read]. Only an AI node writes
// it, OneShotHorablinChangeMoveType (main+0x25394a8): [[G+0x40]] vt+0x30(G+0x40, &name, v), with the form it sets beside
// it, the default for 0, "Hanging" for 1, "Creeping" for 2, "HangingUpsideDown" for 3 [read]. A copy runs no AI, so its
// value stayed the one its own AI last set when its game ran the enemy, and in every failing attack that game had last run
// it on the ceiling: the copy armed the jab's window 0.57 s before its owner armed the sword's [seen: the arm records of
// two runs]. So the game that runs a Horriblin states the value (EnState.mv, read back from the form the same node sets),
// and the copy's game gives it to its copy with the node's own setter before its clips are played, and to an enemy it
// takes over (mv_write). Not read: whether the tree reads it only as a command starts or every frame.
//
// ---- The form and the senses at a take-over (the tester's Hinox play of 2026-11-30: taken over in its fight, it sat) ----
// A brain's start does more than ask an idle verb. Before that ask it puts the enemy into the form it idles in, and for
// three kinds shuts its senses: the Hinox's ForestGiant.SelectIdleBrainVerb is one sequence of "sight scale 0", "form
// Sleep" and "verb Sleep"; a Stalnox's the same; CheckIsTransitionToSleep in 18 brains is "form Sleep", "verb Sleep"; a
// Lizalfos's start puts Mimic or WallMimic, a Captain Construct's SleepMode or SearchMode [read: the graphs]. The hold
// turned only the verb away, so a Hinox taken over in its fight was left in verb 12 in the form Sleep, where its root runs
// the get-up module in the place of the fight's. A blow there asks verb 36 (the node EnemyCommonChangeBrainReturnDamage,
// main+0x24f03c8), whose sequence in that form is the waking one: SleepEnd, Notice [seen: the start's sequence entered
// before the ask turned away, "asleep 01" of its attention after, the clips; its owner never asked 36 in 237 s of fight.
// Likely: that the form was Sleep, which no record of that play says; it is logged since]. And a copy keeps the form and
// senses it had when its game last ran it, so a Hinox woken under the other game and taken back was asleep here the same
// way [read].
// So the game that runs an enemy states its form and whether its sight and hearing are open (EnState mv): for every
// enemy but a Horriblin 0x40 | 0x20 senses shut | the form's number (coop_enemy_act.c en_form_index; 31 not listed); for
// a Horriblin 0x80 | 4 in the form Sleep | its way of moving, which says its other forms. A take-over gives the enemy
// both before its first own calc (form_take), and where the hold turns the start's verb away, what that start put is put back: a form
// only a start or a sleep puts (idle_form), and senses shut that its owner's are not. An ask of the owner's own verb is
// not turned away, so a sleeper taken over stays asleep.
// The senses: [comps+0x380] + 0x40 + 8 k, k 1 sight and 2 hearing: +0x30 bit 1 enabled (OneShotPerceptionSetEnableSense,
// main+0x2552344, which calls vt+0x38 after), bit 4 and the float +0x24 its scale (main+0x1bc6cfc; reset main+0x1bc6d38)
// [read]. Scale 0 is put by those three starts alone; sight is disabled by a Hinox's sleep and crouch and a Gibdo's sleep
// [read: every graph].
int en_form_text(uint64_t actor, char out[32]);            // coop_enemy_act.c, as the next three
int en_form_index(const char *f);
const char *en_form_name(int i);
void en_form_give(Cpu *c, uint64_t actor, const char *want);
static uint64_t sense_of(uint64_t actor, int k) {
    uint64_t pc = coop_rd_ptr(en_comps(actor) + 0x380);
    return pc ? coop_rd_ptr(pc + 0x40 + 8 * (uint64_t)k) : 0;
}
static int sense_shut(uint64_t sense, int *off, int *zero) {
    uint16_t f = 0;
    float sc = 1;
    *off = *zero = 0;
    if (!sense || !coop_rd(sense + 0x30, &f, 2) || !coop_rd(sense + 0x24, &sc, 4)) return 0;
    *off = !(f & 2), *zero = (f & 0x10) && sc == 0;
    return *off || *zero;
}
static int senses_shut(uint64_t actor) {
    int a, b;
    for (int k = 1; k <= 2; k++) if (sense_shut(sense_of(actor, k), &a, &b)) return 1;
    return 0;
}
static int senses_open(Cpu *c, uint64_t actor) {
    int done = 0;
    for (int k = 1; k <= 2; k++) {
        uint64_t s = sense_of(actor, k);
        int off, zero;
        if (!sense_shut(s, &off, &zero)) continue;
        if (zero) coop_guest_call(c, MOD_MAIN_BASE + 0x1bc6d38, coop_rd_ptr(en_comps(actor) + 0x380), (uint64_t)k, 0, 0), done = 1;
        uint64_t fn = off ? coop_rd_ptr(coop_rd_ptr(s) + 0x38) : 0;
        if (fn) {
            uint16_t f = 0;
            coop_rd(s + 0x30, &f, 2);
            f |= 2;
            memcpy((void *)(uintptr_t)(s + 0x30), &f, 2);
            coop_guest_call(c, fn, s, 0, 0, 0), done = 1;
        }
    }
    return done;
}
static int idle_form(const char *f) {   // (the forms only a brain's start, or its own sleep or search, puts)
    return !strcmp(f, "Sleep") || !strcmp(f, "Mimic") || !strcmp(f, "WallMimic") || !strcmp(f, "SleepMode") || !strcmp(f, "SearchMode");
}
static uint8_t mv_of(uint64_t actor, const char *name) {
    char f[32];
    if (!en_form_text(actor, f)) return 0;
    if (!strncmp(name, "Enemy_Horablin", 14)) {
        uint8_t v = !strcmp(f, "Hanging") ? 1 : !strcmp(f, "Creeping") ? 2 : !strcmp(f, "HangingUpsideDown") ? 3 : !strcmp(f, "Sleep") ? 4 : 0;
        return (uint8_t)(0x80 | v);
    }
    return (uint8_t)(0x40 | (senses_shut(actor) ? 0x20 : 0) | en_form_index(f));
}
// The form its owner stated, NULL where it stated none this gives (a Horriblin's hanging forms come with its way of moving).
static const char *mv_form(uint8_t mv) {
    if (mv & 0x80) return (mv & 7) == 4 ? "Sleep" : (mv & 7) == 0 ? "" : NULL;
    return mv & 0x40 ? en_form_name(mv & 0x1f) : NULL;
}
// before: a take-over, its owner's form and senses given before its brain runs. Else: what its brain's start put, whose
// verb the hold turned away, put back.
static void form_take(Cpu *c, uint64_t actor, EnCell *m, int before) {
    const char *want = mv_form(m->show_mv);
    char was[32], now[32], an[48] = "";
    if (!en_form_text(actor, was)) return;
    // (at a take-over the default and the idle forms only, or any in an idle one's place: a reaction's or a ride's form
    // belongs to what its action or its seat does, which the brain enters afresh)
    if (want && strcmp(was, want) && ((idle_form(was) && !idle_form(want)) || (before && (!*want || idle_form(want))))) en_form_give(c, actor, want);
    int shut = senses_shut(actor), opened = 0;
    if (shut && ((m->show_mv & 0x80) || ((m->show_mv & 0x40) && !(m->show_mv & 0x20)))) opened = senses_open(c, actor);
    en_form_text(actor, now);
    static _Atomic int said;
    if ((before || strcmp(was, now) || opened) && atomic_fetch_add(&said, 1) < 400)
        rt_log("coop: en: form: %s %llx %s: form '%s' -> '%s' (its owner's '%s'), senses %s%s (stated %02x)", coop_actor_name(actor, an, sizeof an), (unsigned long long)actor,
               before ? "taken over" : "its start turned away", was, now, want ? want : "?", shut ? "shut" : "open", opened ? ", opened" : "", m->show_mv);
}
// ---- A quadruped's gear and turn (the tester's Hinox play on 0c71f55f: "right window, walking", the copy slid) -------
// Read by a research reader (research enemy/gaps/R45-move-blend-input.md) [read unless marked]: a Hinox's (and a Lynel's)
// Move_Normal is no blend on a speed. Its root node picks by the animation blackboard's int RequestGear (1 the walk, 2
// the run) and, inside, blends its left, straight and right curve clips by the float StickX (-1 to 1). StickX is the
// quadruped component's curve rate (Q = [comps+0x3e0], Q+0xe4), written to the blackboard only by the AI nodes
// ExecuteQuadrupedUpdateASInput*; the gear fields Q+0x20 (type), +0x24 (gear), +0x28, +0x2c (the request; 6 and 5
// none) and the float +0x30 are filled by ExecuteQuadrupedRequestGear. A copy runs no AI, so both kept the values its
// own AI last wrote, and its clip (the same command, the same clock) played another stride than its owner's. So the
// game that runs a quadruped states its RequestGear and StickX (blackboard getters by name, vt+0x168 an int, vt+0x170 a
// float) and the five gear fields; the copy's game writes them before each calc of the copy, every frame (its own
// component writes after its update): RequestGear by the int setter by name (vt+0x30, as mv_write), StickX by the float
// setter by name (vt+0xa8, the value in s0; facts/enemies.md 5.4) and into Q+0xe4, the gear fields plainly, so a copy
// taken over also starts from its owner's gear. Only for the Hinox and Lynel families, whose graphs have the keys
// (Bokoblins and Moriblins do not). [guess: the native writer of RequestGear for a Hinox is not read; that the setters
// are safe on a copy each frame; what Move_Normal shows for another gear (node 66)]
// (and horses and animals, PLAN.md "Animals: one world": their copies' AI writes no gear either; one with no Quadruped
// component, a bird or a fish, has none to state)
static int gear_family(const char *name) {
    return !strncmp(name, "Enemy_Giant", 11) || !strncmp(name, "Enemy_Lynel", 11) || !strncmp(name, "Animal_", 7) || !strncmp(name, "GameRomHorse", 12);
}
static uint64_t anim_bb(uint64_t actor) {
    uint64_t g = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(en_comps(actor) + 0x40) + 0x18) + 0x18);
    return g ? coop_rd_ptr(g + 0x40) : 0;
}
// (the owner, phase 0)
static void gear_of(Cpu *c, uint64_t actor, const char *name, EnState *s) {
    s->gon = 0, s->qev = 0;
    uint64_t q = coop_rd_ptr(en_comps(actor) + 0x3e0), b = anim_bb(actor);
    if (!gear_family(name) || !q || !b) return;
    uint64_t vt = coop_rd_ptr(b), get_i = vt ? coop_rd_ptr(vt + 0x168) : 0, get_f = vt ? coop_rd_ptr(vt + 0x170) : 0;
    if (!get_i || !get_f) return;
    static __thread const char *nm;
    nm = "RequestGear";
    uint32_t rg = (uint32_t)coop_guest_call(c, get_i, b, (uint64_t)(uintptr_t)&nm, 0, 0);
    nm = "StickX";
    __uint128_t v0 = c->v[0];
    coop_guest_call(c, get_f, b, (uint64_t)(uintptr_t)&nm, 0, 0);
    uint32_t bits = (uint32_t)c->v[0];
    c->v[0] = v0;
    float sx;
    memcpy(&sx, &bits, 4);
    for (int k = 0; k < 4; k++) if (!coop_rd(q + 0x20 + 4 * (uint64_t)k, &s->gq[k], 1)) return;   // (the gear type, gear, requested type and gear: one byte at each of +0x20, +0x24, +0x28, +0x2c)
    if (!coop_rd(q + 0x30, &s->g30, 4) || !isfinite(sx) || !isfinite(s->g30)) return;
    s->rgear = (uint8_t)(rg < 0xff ? rg : 0xff), s->stx = sx > 1.f ? 1.f : sx < -1.f ? -1.f : sx, s->gon = 1;
    // A horse's or an animal's Quadruped event (Q+0x6c, 0x38 none): a wolf's battle actions play no command; their
    // node ExecuteQuadrupedRequestEvent (calc main+0x2421074) asks main+0x1bdb640(Q, type), which stores the type at
    // Q+0x6c when its priority (the event table at main+0x3635600, AttackFront first) allows, and the component plays
    // that event's command (Roar, BattleTurn, Hit_BackStep); OneShotQuadrupedResetEvent (main+0x2561f60) ends it
    // through main+0x1bdb6e0 [read]. A copy runs no node, so its event stayed none and its component played its gear's
    // command: in the second judged wolf run the copies stood in Wait at clock 0 for 9 to 13 s while their owners
    // fought, and in the third the copies of one game showed their owner's command in 72 to 86 % of frames
    // (build/survey-animals-w2, -w3, 2026-11-23). Stated for every actor gear_of reads, by its Quadruped component, not
    // by kind: of the RomFS's actors, 30 animals, all 37 horses and every Lynel (QuadrupedCommon.action.turn.module)
    // reach a graph that asks one; no other enemy, the Hinox none [read: research animals/scratch-E/qev_scan.py, every
    // AI graph that asks a Quadruped event and every actor whose AI reaches one]. One that never asks keeps 0x38, and
    // its copy is asked nothing.
    // Q+0x6c is the request, which the component takes within the frame: phase 0 read 0x38 there in every frame of the
    // fourth wolf run, and no copy was asked an event (build/survey-animals-w4). The reset (main+0x1bdb6e0 ->
    // main+0x19749d8) writes 0x38 to both Q+0x68 and Q+0x6c, so the event in play is Q+0x68 [read; that the component
    // moves the request there is inferred], and that is what is stated.
    {
        uint32_t ev = 0x38;
        s->qev = coop_rd(q + 0x68, &ev, 4) && ev <= 0x38 ? (uint8_t)ev : 0;
    }
}
// An animal's STATE rates and budget: coop_animal.c (coop_an_plan, coop_an_due), called from en_copy_phase0.
// A quadruped's gait as its game has it, for the checker's record (coop_check.c, PLAN.md "Animals: one world"): its
// Quadruped component's current gear (Q+0x24) and its animation blackboard's RequestGear and StickX, read as gear_of
// reads them, for any actor with both, an owner's, a copy's or one no sync takes. 0: it has none. From phase 0 only
// (coop_check.c coop_check_gait0): the reads are calls through the actor's blackboard.
int coop_enemy_gait(Cpu *c, uint64_t actor, int *gear, int *req, float *stx) {
    uint64_t q = coop_rd_ptr(en_comps(actor) + 0x3e0), b = q ? anim_bb(actor) : 0;
    if (!q || !b) return 0;
    uint64_t vt = coop_rd_ptr(b), get_i = vt ? coop_rd_ptr(vt + 0x168) : 0, get_f = vt ? coop_rd_ptr(vt + 0x170) : 0;
    uint8_t g = 0;
    if (!get_i || !get_f || !coop_rd(q + 0x24, &g, 1)) return 0;
    static __thread const char *nm;
    nm = "RequestGear";
    uint32_t rg = (uint32_t)coop_guest_call(c, get_i, b, (uint64_t)(uintptr_t)&nm, 0, 0);
    nm = "StickX";
    __uint128_t v0 = c->v[0];
    coop_guest_call(c, get_f, b, (uint64_t)(uintptr_t)&nm, 0, 0);
    uint32_t bits = (uint32_t)c->v[0];
    c->v[0] = v0;
    float sx;
    memcpy(&sx, &bits, 4);
    *gear = g, *req = (int)rg, *stx = isfinite(sx) ? sx : 0;
    return 1;
}
// (the copy, before its calc: every frame)
static void gear_write(Cpu *c, uint64_t actor, EnCell *m) {
    if (!m->show_gon) return;
    uint64_t q = coop_rd_ptr(en_comps(actor) + 0x3e0), b = anim_bb(actor);
    if (!q || !b) return;
    uint64_t vt = coop_rd_ptr(b), set_i = vt ? coop_rd_ptr(vt + 0x30) : 0, set_f = vt ? coop_rd_ptr(vt + 0xa8) : 0;
    if (!set_i || !set_f) return;
    static __thread const char *nm;
    nm = "RequestGear";
    coop_guest_call(c, set_i, b, (uint64_t)(uintptr_t)&nm, m->show_rgear, 0);
    nm = "StickX";
    __uint128_t v0 = c->v[0];
    uint32_t bits;
    memcpy(&bits, &m->show_stx, 4);
    c->v[0] = bits;
    coop_guest_call(c, set_f, b, (uint64_t)(uintptr_t)&nm, 0, 0);
    // UserSpeed, the current gear as a float: the component writes it from its own Q+0x24 after the AS update of each calc
    // (main+0x491ec8, the key's id Q+0x138, not while Q+0x68 is 1 [read: R45]), so the next AS update of a copy, whose
    // component puts its gear back to 0, read 0. A Lynel's Move_Normal picks by it as RequestGear becomes 3: under a half it
    // plays Move_Gear_0To3 first, the set-off from a stand, with no roar in it [read: the ASB's node 248]. So as its owner
    // slowed from 4 to 3 the copy set off from a stand, 1.5 s each time: pose1130/Lynel, 68346.9, "its owner's word 14 -> 0;
    // the frame last given 45", "gear 0/0 (its owner's 0/3)", two Vo_Roar_Move and their steps missing (PLAN.md D77).
    int32_t us = -1;
    uint32_t ev = 0x38;
    if (coop_rd(q + 0x138, &us, 4) && us >= 0 && coop_rd(q + 0x68, &ev, 4) && ev != 1) {
        float g = (float)m->show_gq[1];
        nm = "UserSpeed";
        memcpy(&bits, &g, 4);
        c->v[0] = bits;
        coop_guest_call(c, set_f, b, (uint64_t)(uintptr_t)&nm, 0, 0);
    }
    c->v[0] = v0;
    memcpy((void *)(uintptr_t)(q + 0xe4), &m->show_stx, 4);
    for (int k = 0; k < 4; k++) memcpy((void *)(uintptr_t)(q + 0x20 + 4 * (uint64_t)k), &m->show_gq[k], 1);
    // (its owner's Quadruped event, asked of the copy by the game's own request main+0x1bdb640 when it changes, as the
    // owner's node asked it: the request keeps the game's priority rule; gear_of says why. Another game's number:
    // under 0x38, the table's size, is an event; 0x38 none)
    // (and when its owner's event ends while the copy's still plays, the copy's is ended by the game's own reset,
    // main+0x1bdb6e0(Q), as the owner's OneShotQuadrupedResetEvent ended it)
    if (m->show_qev && m->show_qev != m->qev_asked) {
        uint32_t mine = 0x38;
        coop_rd(q + 0x68, &mine, 4);
        uint64_t ok = 0;
        if (m->show_qev < 0x38) ok = coop_guest_call(c, MOD_MAIN_BASE + 0x1bdb640, q, m->show_qev, 0, 0), m->qev_frame = coop_sess_frame_no();
        else if (mine != 0x38) ok = coop_guest_call(c, MOD_MAIN_BASE + 0x1bdb6e0, q, 0, 0, 0);
        static _Atomic int said;
        if (coop_debug() && atomic_fetch_add(&said, 1) < 80)
            rt_log("coop: en: gear: the copy %llx is given its owner's Quadruped event %u (its own %u): %s answered %llu", (unsigned long long)actor, m->show_qev, mine,
                   m->show_qev < 0x38 ? "the request" : mine != 0x38 ? "the reset" : "nothing to do,", (unsigned long long)(ok & 1));
        m->qev_asked = m->show_qev;
    }
    memcpy((void *)(uintptr_t)(q + 0x30), &m->show_g30, 4);
    m->gear_wrote = 1, m->gear_wrote_rg = m->show_rgear, m->gear_wrote_stx = m->show_stx;
}
// ---- Animation-blackboard floats an AI node writes (the families not yet played: research enemy/gaps/R62-untested-
// families.md; R50 3's per-family list) ---------------------------------------------------------------------------------
// Unbound AS keys (flag 00) that only an AI node writes, so a copy keeps its own last value while its owner's changes:
// - Evermean: AttackDirectionAngle, set every frame by Treant.action.BasicAttack and read by a float blender: the
//   swing's direction [read, R62]; its drawn pose in the family repro of 2026-11-21 was p95 0.52 to 2.78 m, nearly all
//   in one command, 2b00ed36, on bone n/4 [seen].
// Kept by the key test (kc_note): with nothing written the copy's AttackDirectionAngle was not its owner's on 89 to 97 % of
// its frames; written, on 6 to 12 in 5,100 to 7,600, none written back [seen]. The captain's WeaponRangeRate (set by
// thrustattack, read by five float blenders) never differed (0 of 9,500 frames): left out.
// The owner reads each by the AS blackboard's float getter by name (vt+0x170, the value in s0) and the copy's game sets
// it by the setter by name (vt+0xa8, the value in s0) before its clips, every frame, as gear_write does StickX. [guess:
// that a node-written key's setter is safe on a copy each frame]
typedef struct { const char *prefix, *key; int is_int; } AkKey;   // (is_int: 0 a float, 1 an int, 2 a bool)
static const AkKey ak_keys[] = {   // (each key read in the ASB its actors name: R50-data and R62-data asb_bb.txt; RollRate left out, its reader not found)
    {"Enemy_Treant_Broadleaf", "AttackDirectionAngle", 0},
    // (the cause-A table's stale AS keys of the families played, all unbound, flag 00 [read: asb_bb.txt], kept by the key
    // test: not written, the copy's value was not its owner's on 59 to 69 % of its frames (a Lizalfos Middle or Ice; a Guard
    // or Fire 0 %), 93 to 100 % (a Moblin Middle; a Dark or a Lookout 0 %), 59 to 100 % (NextDrawnWeaponType), 99 to 100 %
    // (GroundNormal); written, 0 to 6 frames in 1,700 to 5,000, GroundNormal 39 to 45 % as its owner's changes each frame,
    // 1 to 14 frames in 3,400 after this game's write with its owner's unchanged [seen: the key repros of 2026-11-21]. Left
    // out, never different: the Horriblin's SubsTgHitHeight, the Lizalfos's ShieldEquip, the fort Talus's HasFort and
    // IsSomeoneOnFort.)
    {"Enemy_Lizalfos", "SubsTgHitHeight", 0},
    {"Enemy_Moriblin", "SubsTgHitHeight", 0},
    {"Enemy_Lynel", "NextDrawnWeaponType", 1},
    {"Enemy_Lynel", "GroundNormal", 0},
};
#define AK_N ((int)(sizeof ak_keys / sizeof *ak_keys))
static void ak_of(Cpu *c, uint64_t actor, const char *name, EnState *s) {   // (the owner) its kind's floats
    s->akm = 0;
    uint64_t b = 0, get_f = 0, get_i = 0, get_b = 0;
    for (int i = 0, k = 0; i < AK_N && k < EN_AK_N; i++) {
        if (strncmp(name, ak_keys[i].prefix, strlen(ak_keys[i].prefix))) continue;
        if (!b) { b = anim_bb(actor); uint64_t vt = b ? coop_rd_ptr(b) : 0; get_f = vt ? coop_rd_ptr(vt + 0x170) : 0; get_i = vt ? coop_rd_ptr(vt + 0x168) : 0; get_b = vt ? coop_rd_ptr(vt + 0x178) : 0; if (!get_f || !get_i || !get_b) return; }
        static __thread const char *nm;
        nm = ak_keys[i].key;
        float f;
        if (ak_keys[i].is_int == 2) f = (uint8_t)coop_guest_call(c, get_b, b, (uint64_t)(uintptr_t)&nm, 0, 0) ? 1.f : 0.f;   // (the bool getter by name, vt+0x178: research R64 1)
        else if (ak_keys[i].is_int) f = (float)(int32_t)(uint32_t)coop_guest_call(c, get_i, b, (uint64_t)(uintptr_t)&nm, 0, 0);
        else {
            __uint128_t v0 = c->v[0];
            coop_guest_call(c, get_f, b, (uint64_t)(uintptr_t)&nm, 0, 0);
            uint32_t bits = (uint32_t)c->v[0];
            c->v[0] = v0;
            memcpy(&f, &bits, 4);
        }
        if (isfinite(f) && fabsf(f) < 1e6f) s->akv[k] = f, s->akm |= (uint8_t)(1u << k);
        k++;
    }
}
static int keys_nowrite(void);
static void kc_note(EnCell *m, int k, const char *name, float own, float st, int wrote);
static void kc_flush(EnCell *m, uint64_t actor);
static void ak_write(Cpu *c, uint64_t actor, EnCell *m) {   // (the copy, before its clips: every frame) its owner's floats
    kc_flush(m, actor);
    if (!m->show_akm) return;
    char name[48];
    coop_actor_name(actor, name, sizeof name);
    uint64_t b = 0, set_f = 0, get_f = 0, set_i = 0, get_i = 0, set_b = 0, get_b = 0;
    for (int i = 0, k = 0; i < AK_N && k < EN_AK_N; i++) {
        if (strncmp(name, ak_keys[i].prefix, strlen(ak_keys[i].prefix))) continue;
        int kk = k++;
        float f = m->show_akv[kk];
        if (!(m->show_akm >> kk & 1) || !isfinite(f) || !(fabsf(f) < 1e6f)) continue;   // (another game's number: checked)
        if (!b) {
            b = anim_bb(actor);
            uint64_t vt = b ? coop_rd_ptr(b) : 0;
            set_f = vt ? coop_rd_ptr(vt + 0xa8) : 0, get_f = vt ? coop_rd_ptr(vt + 0x170) : 0, set_i = vt ? coop_rd_ptr(vt + 0x30) : 0, get_i = vt ? coop_rd_ptr(vt + 0x168) : 0;
            set_b = vt ? coop_rd_ptr(vt + 0xb0) : 0, get_b = vt ? coop_rd_ptr(vt + 0x178) : 0;
            if (!set_f || !get_f || !set_i || !get_i || !set_b || !get_b) return;
        }
        static __thread const char *nm;
        nm = ak_keys[i].key;
        float own;
        if (ak_keys[i].is_int == 2) {   // (a bool: the getter by name vt+0x178 and the setter vt+0xb0, w2 the value: research R64 1)
            own = (uint8_t)coop_guest_call(c, get_b, b, (uint64_t)(uintptr_t)&nm, 0, 0) ? 1.f : 0.f;
            kc_note(m, EN_BK_N + kk, ak_keys[i].key, own, f != 0 ? 1.f : 0.f, !keys_nowrite());
            if (!keys_nowrite() && (own != 0) != (f != 0)) coop_guest_call(c, set_b, b, (uint64_t)(uintptr_t)&nm, f != 0, 0);
            continue;
        }
        if (ak_keys[i].is_int) {   // (an int: the getter and setter by name, vt+0x168 and vt+0x30, as RequestGear's)
            own = (float)(int32_t)(uint32_t)coop_guest_call(c, get_i, b, (uint64_t)(uintptr_t)&nm, 0, 0);
            kc_note(m, EN_BK_N + kk, ak_keys[i].key, own, f, !keys_nowrite());
            if (!keys_nowrite()) coop_guest_call(c, set_i, b, (uint64_t)(uintptr_t)&nm, (uint64_t)(uint32_t)(int32_t)f, 0);
            continue;
        }
        __uint128_t v0 = c->v[0];
        coop_guest_call(c, get_f, b, (uint64_t)(uintptr_t)&nm, 0, 0);   // (its own, for the test: kc_note)
        uint32_t ob = (uint32_t)c->v[0];
        memcpy(&own, &ob, 4);
        c->v[0] = v0;
        kc_note(m, EN_BK_N + kk, ak_keys[i].key, own, f, !keys_nowrite());
        if (keys_nowrite()) continue;
        uint32_t bits;
        memcpy(&bits, &f, 4);
        c->v[0] = bits;
        coop_guest_call(c, set_f, b, (uint64_t)(uintptr_t)&nm, 0, 0);
        c->v[0] = v0;
    }
}
static void mv_write(Cpu *c, uint64_t actor, EnCell *m, const char *why) {
    uint8_t want = m->show_mv;
    if (!(want & 0x80) || m->mv_done == want) return;
    uint64_t g = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(en_comps(actor) + 0x40) + 0x18) + 0x18), b = g ? coop_rd_ptr(g + 0x40) : 0;
    uint64_t set = b ? coop_rd_ptr(coop_rd_ptr(b) + 0x30) : 0;
    if (!set) return;
    static __thread const char *nm;
    nm = "HorablinMovingType";
    coop_guest_call(c, set, b, (uint64_t)(uintptr_t)&nm, (uint64_t)(want & 3), 0);   // (4: asleep, on the ground)
    m->mv_done = want;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: move type: %llx given its owner's HorablinMovingType %u (%s)", (unsigned long long)actor, (unsigned)(want & 3), why);
}
// ---- What an enemy's model shows of its parts (the tester's Talus and Stalkoblin plays, 2026-11-20: a Talus bare of
// its arms in one game and armed in the other; a Stalkoblin's head off in one game and on in the other). A Talus's arm
// on its body is its own model's material, Mt_Rock_R or Mt_Rock_L, and its _Seal form, which the AI node
// Golem.OneshotPhysicsSetArmVisibility turns at a throw and at RepairArm_R/L; a Stal body's head is its material Mt_Head,
// which its separation turns off and its carry graph on again [read: research enemy/moves Talus-arms.md and
// parts-and-rain.md]. A copy runs no AI node, so its body kept what its own game last set. So the game that runs the
// enemy states which of its kind's part materials its model shows, read from the model's visibility bits, and the
// copy's game sets its copy's the same with the model's own setter before the copy's clips are played: the model unit
// U = [[[h+0x28]+index*8]], h from main+0xba8854 (the material node main+0x2545c10 loads it so; a first try with one
// load less found no material in the survey's talus-throw run), a material's index by name main+0x2843cc8(U, &name)
// (-1 none), its bit at [U+0xe8] (bit index&31 of word index>>5), and the unit's virtual +0x1c8(U, index, visible)
// (main+0x284444c) sets it and rebuilds the shapes drawn, as the node calls it [read: their code]. Unit 0 for both [read for the Talus's node
// (ModelAccessIndex 0); guess for the Stal body, whose BodyModelUnitAccessIndex default is not read: a name not found
// there is not stated, and the copy is left as it is]. The Stal body's eye and horn are materials of its own too, Mt_Eye
// and Mt_Horn (BoneEnemyParam's EyeMaterialName and HornMaterialName; their defaults, which no Stal actor's parameter
// file overrides, set by main+0x1dc8b20 [read]), which the same nodes hide with Mt_Head: the copy kept them shown, and
// the tester saw a Stal's eyes and horn floating where its head had been (the Stal play, 2026-11-22). The horn's unit
// is HornModelUnitAccessIndex, whose default is not read: looked up in unit 0 as the others, and a material of the list
// not found there is left out alone (bits 4..6 of the statement say which of the second to fourth were found; the first
// must be). Not done here: the arm's rigid bodies.
// (the _Seal forms the node also names are not found by those names in the Junior's or the Fort's unit 0: the
// survey's talus-throw run, "part materials" lines; with them in the list nothing was stated)
// (each list ends with 0; MAT_N at most. A list of more than four is a wide one: see mat_read)
#define MAT_N 7
static const char *const mat_talus[MAT_N + 1] = {"Mt_Rock_R", "Mt_Rock_L", 0};
static const char *const mat_stal[MAT_N + 1] = {"Mt_Head", "Mt_Eye", "Mt_Horn", 0};
// The Stalnox is a bone enemy whose "head" is its eye: its BoneEnemyParam (Enemy_Giant_Bone) names HeadMaterialName
// Mt_Eye, HeadActorLinkKey "Eye" (its holder slot, the child Enemy_Giant_Bone_Eye(_AllDay)) and HeadBoneName Eyeball
// [read: the actor pack]. So its eye is its Mt_Eye and its holder slot Eye, as a Stal's head is its Mt_Head and its slot
// BoneHead (stal_head_follow). In the tester's Stalnox play (2026-11-22) the owner's eye lay on the ground while its copy
// still showed it in its head, and no eye on the ground. Its parts (the eye, Rib, Chin, Arm_L) are not bodies.
// The bones it tears off itself to throw are materials of its body too: its prepare graph
// (StalForestGiant.action.prepareweapon) hides Mt_Rib_1 to Mt_Rib_4, Mt_Chin or Mt_Arm_L with OneShotSetMaterialVisible
// as the Shooter's prepare wakes that part, and its carry graph shows them again [read: the graph's names]. The copy's
// body kept every bone its owner tore off (the tester, window 2, the same play). Seven materials: a wide list.
static const char *const mat_stalnox[MAT_N + 1] = {"Mt_Eye", "Mt_Rib_1", "Mt_Rib_2", "Mt_Rib_3", "Mt_Rib_4", "Mt_Chin", "Mt_Arm_L", 0};
static int mat_wide(const char *const *k) { return k[0] && k[1] && k[2] && k[3] && k[4]; }
static const char *const *mat_kind(const char *n) {
    if (!strncmp(n, "Enemy_Golem", 11) && strncmp(n, "Enemy_Golem_Little", 18) && !strstr(n, "_Arm_") && !strstr(n, "WeakPoint")) return mat_talus;
    if (!strcmp(n, "Enemy_Giant_Bone") || !strcmp(n, "Enemy_Giant_Bone_AllDay")) return mat_stalnox;
    if (!strncmp(n, "Enemy_Giant_Bone", 16)) return NULL;   // (its eye, Rib, Chin, Arm_L)
    if (strstr(n, "_Bone_") && !strstr(n, "_Head")) return mat_stal;
    return NULL;
}
static int mat_look(Cpu *c, uint64_t actor, EnCell *m, const char *const *k) {   // this actor's material indices, once (1: any found)
    uint64_t h = coop_guest_call(c, MOD_MAIN_BASE + 0xba8854, actor, 0, 0, 0), arr = h ? coop_rd_ptr(h + 0x28) : 0, u0 = arr ? coop_rd_ptr(arr) : 0, U = u0 ? coop_rd_ptr(u0) : 0;
    if (m->mat_looked && m->mat_unit == U) return U != 0;
    m->mat_looked = 1, m->mat_unit = U;
    int any = 0;
    for (int i = 0; i < MAT_N; i++) m->mat_idx[i] = -1;
    for (int i = 0; i < MAT_N && k[i]; i++) {
        if (!U || !coop_rd_ptr(U + 0xd8)) continue;
        static __thread const char *nm;
        nm = k[i];
        int32_t ix = (int32_t)(uint32_t)coop_guest_call(c, MOD_MAIN_BASE + 0x2843cc8, U, (uint64_t)(uintptr_t)&nm, 0, 0);
        if (ix >= 0 && ix < 4096) m->mat_idx[i] = (int16_t)ix, any = 1;
    }
    char an[48], ls[256];
    int lo = 0;
    for (int i = 0; i < MAT_N && k[i] && lo < (int)sizeof ls - 40; i++) lo += snprintf(ls + lo, sizeof ls - lo, "%s%s %d", i ? ", " : "", k[i], m->mat_idx[i]);
    ls[lo] = 0;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 20)
        rt_log("coop: en: part materials: %s %llx: unit %llx, %s", coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, (unsigned long long)U, ls);
    return any;
}
static int mat_bit(uint64_t U, int ix) {
    uint64_t bits = coop_rd_ptr(U + 0xe8);
    uint32_t w = 0;
    if (!bits || ix < 0 || !coop_rd(bits + (uint64_t)(ix >> 5) * 4, &w, 4)) return -1;
    return (int)(w >> (ix & 31) & 1);
}
// (the game that runs it, phase 0) 0x80 | its part materials shown (bit k) | which of the second to fourth were found
// (bit 3 + k, k 1..3); 0 not a kind with them, or its first material not found. A wide list (more than four, the
// Stalnox's seven) has no found bits: bit k is material k shown, and one not found is stated shown (the copy's
// writer leaves alone a material it does not find itself; mat_write).
static uint8_t mat_read(Cpu *c, uint64_t actor, const char *name, EnCell *m) {
    const char *const *k = mat_kind(name);
    if (!k || !mat_look(c, actor, m, k)) return 0;
    uint8_t v = 0x80;
    if (mat_wide(k)) {
        for (int i = 0; i < MAT_N && k[i]; i++) {
            int b = m->mat_idx[i] >= 0 ? mat_bit(m->mat_unit, m->mat_idx[i]) : -1;
            if (b < 0 && !i) return 0;   // (its first not found: not stated)
            v |= (uint8_t)((b != 0) << i);   // (not found: stated shown)
        }
        return v;
    }
    for (int i = 0; i < 4; i++) {
        if (!k[i]) continue;
        int b = m->mat_idx[i] >= 0 ? mat_bit(m->mat_unit, m->mat_idx[i]) : -1;
        if (b < 0) {
            if (!i) return 0;   // (its first not found: not stated)
            continue;           // (another not found: that one left out, its found bit clear)
        }
        v |= (uint8_t)(b << i);
        if (i) v |= (uint8_t)(1u << (3 + i));
    }
    return v;
}
// (the mismatch checker's record "mats", coop_check.c) what this actor's model shows of its part materials, from the
// indices looked up before (no call): bit k shown, bit 8 + k that material found; -1 not looked up
int coop_enemy_mat_shown(const EnCell *m) {
    if (!m || !m->mat_looked || !m->mat_unit) return -1;
    int v = 0;
    for (int i = 0; i < MAT_N; i++) {
        int b = m->mat_idx[i] >= 0 ? mat_bit(m->mat_unit, m->mat_idx[i]) : -1;
        if (b >= 0) v |= b << i | 1 << (8 + i);
    }
    return v;
}
// (the copy, its pre-calc) its owner's part materials, by the model's own setter, those that differ
// ---- The AI's hide (the Chuchu's spring-out, the Aerocuda's perch; research enemy/gaps R62, R64 1) -------------------
// The node OneShotModelSetVisible (class vtable main+0x37f7c80, calc main+0x2545e18) sets bit 23 of the actor's +0x444
// when its input IsVisible is nonzero and clears it when zero [read: research enemy/gaps R64 1.1]; the input is the byte
// that [node+0x20] points to, not a byte of the node. Read as the byte at node+0x20 itself (the low byte of that
// pointer) until 2026-11-22, each node instance stated a fixed and arbitrary value: a Talus arm's owner logged "asks to
// be drawn" as its graph's Prepare hid it and "hidden" as its flight showed it, and its copies drew the held arm and
// hid the thrown one, while every enemy on screen read bit 23 set in both games (the parts-hang builder's talus-throw
// run, PLAN.md "The survey's forced moves"). A copy, running no node, never has it asked: a Chuchu hidden in the ground
// for its spring-out stood drawn in the other game. The owner keeps the last request (the node's tick, main+0x1920,
// sees the node in x0; its actor [[[node+8]+8]+0x1f8]) and states it as bit 1 of EnState.hide, a show as bit 2, and a
// copy does to its own drawn bit what the node does, once at each new request. Until 2026-11-29 a hide went into the model
// controller's "not drawn" byte +0x9d instead (show_hide bit 0's), which is depth and shadow only (R7b): a buried
// Lizalfos's copy drew a shadow with no body, its owner neither (build/play-20261129-shadow). The bit holds on a copy.
// An actor is drawn when the word's bits 16 to 24 are all set and 12 to 15 clear (main+0x6562d4, which applies the model
// controller, submits the model and then updates what the equipment user holds (main+0x31f548); some forty other places
// ask the same) [read], so a cleared bit 23 takes body and shadow, and what it holds shows as in the owner's game, whose
// node writes nothing else. Its writers are AI nodes (this one, ExecuteModelSetVisible main+0x237da30, the Mucktorok fin's and the backseat
// Korok's, the parasail action's), the Mucktorok shark's module (main+0x21f8200), a component callback no code calls
// directly (main+0x1b82f28) and the setters' fallback for an actor with no model controller (main+0x253341c, 0xbb0bec,
// 0x1cf5848); the LOD manager is not one (the "14 functions" of R62 were those holding the mask for any word) [read: the
// lifted code]. Copies that came to have it cleared kept it so in every one of 168 samples, 34 s on end, with players near
// and their own games running (build/survey-bur1) [seen]. A Talus arm is prepared hidden in both games (the copy's own game
// cleared its bit at its prepare: "own mask 00 bit 1", then "bit 0", in build/moves-talus1 B), its owner's flight
// asks it drawn, and the copy's arm stood undrawn for 49 s while its owner's lay drawn (survey's Talus run on
// 612e2a2bf). The copy's own node running clears what was applied, and its owner's request is applied again at the
// next state. At a take-over the new owner's request is its old owner's (coop_enemy.c, the change of owner), not the
// one its own AI made when it last ran it (that game stated "hidden" for a thrown arm its old owner had shown). A copy
// this code hid (ai_bit), or that this game's own AI had hidden when it gave the enemy away, is drawn again when its owner
// states neither request and its own bit set, and when it stops being a copy without its owner's AI hiding it.
static void ai_hide_seen(uint64_t node) {   // (a node's tick, any thread) the request of an enemy this game runs
    uint64_t ctrl = coop_rd_ptr(coop_rd_ptr(node + 8) + 8), a = ctrl ? coop_rd_ptr(ctrl + 0x1f8) : 0;
    EnCell *m = a > 0x10000 ? en_cell_of(a) : NULL;
    uint8_t v = 0;
    uint64_t in = coop_rd_ptr(node + 0x20);   // (a pointer to the IsVisible input's value: R64 1.1)
    if (m && atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY) {   // (the copy's own node: its owner's request is applied again after it)
        uint8_t app = atomic_exchange(&m->ai_vis_app, 0);
        static _Atomic int said_c;
        char cn[48];
        int got = in && coop_rd(in, &v, 1);
        if (got) m->ai_bit = !(v & 1);
        if (got && atomic_fetch_add(&said_c, 1) < 40)
            rt_log("coop: en: ai hide: the copy %s %llx's own node asks it %s (its owner's request %02x, applied again at its next state)", coop_actor_name(a, cn, sizeof cn), (unsigned long long)a, v & 1 ? "drawn" : "hidden", app);
        return;
    }
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED || !in || !coop_rd(in, &v, 1)) return;
    uint8_t want = (uint8_t)(0x80 | (v & 1)), was = atomic_exchange(&m->ai_vis, want);
    static _Atomic int said;
    char an[48];
    if (was != want && atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: ai hide: %s %llx (run here) asks to be %s", coop_actor_name(a, an, sizeof an), (unsigned long long)a, v & 1 ? "drawn" : "hidden");
}
// The node's calc itself (main+0x2545e18, x0 the node), for a node run by an ActionSeq's runner, not by the node tick
// main+0x1920: the Gloom swarm's MiasmaSwarm_Follow.actionseq node 3 cleared bit 23 so in build/mg-proof (2545.67 s)
// with no "ai hide" line, and its copy stood drawn 236 s while its owner was not (research enemy/gaps R76 round 2).
void en_ai_hide_calc(uint64_t node) { if (node > 0x10000) ai_hide_seen(node); }
// ---- No-hit and perception (the lead's word, 2026-11-23; research enemy/gaps R76 round 2) ----------------------------------
// Two AI nodes switch them, and a copy runs neither: OneshotChangeForceNoHitMode (calc main+0xf58014; IsNoHit the byte
// [node+0x30] points to) puts every body of the actor in or out of no-hit by main+0x3cc9b4([comps+0x258], reason 0, on, 1)
// [read]; OneShotPerceptionSetEnableOrDisable (calc main+0xf6f240; IsEnable at [node+0x30]) turns perception by
// main+0x43abbc([comps+0x378]+0x20, [main+0x396c950], IsEnable) and bit 0 of the u16 [comps+0x380]+0x34 [read]. The
// owner keeps the last of each (its calc's entry, any enemy of the sync) and states it in EnState.ndpad[0] and [1]
// (0x80 | the value; 0 none: the pad's bytes, no change of size); the copy's pre-calc applies it, as the node would, when
// it differs from what was last applied. ForceNoHit is in 52 enemy families' graphs (research R19's census,
// classes_all.tsv: Bokoblins, Keese, Lynels, Zonai constructs, Wizzrobes, Gleeok, Chuchus, Moblins, Lizalfos, the temple
// bosses, Hinoxes, Stal enemies, Ganondorf, Phantom Ganon, the Molduga among them); OneShotPerceptionSetEnableOrDisable
// is in none of the census's enemy graphs and in the Gloom swarm's (R76).
// ForceNoHit has four more inputs, bytes as IsNoHit's, at [node+0x20], +0x28, +0x38 and +0x40: the entity bodies, the sensor
// bodies, IgnoreCharactorCtrl and IgnoreExternal. Only with both kinds and no IgnoreCharactorCtrl does it make the call above,
// which takes the character controllers' bodies too; else it walks the kinds it was given and leaves those out [read: main+0xf58014].
// A temple boss's warp (DungeonBossBase.action.warp) ignores the controllers, so it stands on the floor all the while. The
// copy's call took them, and a game that took such a boss over before its owner's "can be hit" came ran it with a controller
// that meets no floor: the Queen Gibdo's fall at a take-over (build/moves-b14). So the four go with the value, bits 1 to 4 of
// ndpad[0], and the copy runs the node's own calc on a node of its own (as copy_sees does).
#define NH_OTHER (1u << 1 | 1u << 2)   // (what a node that names no kind apart has: both kinds, nothing ignored)
void en_nohit_calc(uint64_t node, int perception) {   // (the calc's entry, any thread)
    if (node <= 0x10000) return;
    uint64_t ctrl = coop_rd_ptr(coop_rd_ptr(node + 8) + 8), a = ctrl ? coop_rd_ptr(ctrl + 0x1f8) : 0, in = coop_rd_ptr(node + 0x30);
    EnCell *m = a > 0x10000 ? en_cell_of(a) : NULL;
    uint8_t v = 0;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED || !in || !coop_rd(in, &v, 1)) return;
    uint8_t want = (uint8_t)(0x80 | (v & 1));
    if (!perception) {
        static const uint8_t at[4] = {0x20, 0x28, 0x38, 0x40};
        for (int k = 0; k < 4; k++) {
            uint8_t b = 0;
            uint64_t q = coop_rd_ptr(node + at[k]);
            if (q && coop_rd(q, &b, 1) ? b != 0 : (NH_OTHER >> (k + 1) & 1) != 0) want |= (uint8_t)(1u << (k + 1));
        }
    }
    uint8_t was = atomic_exchange(perception ? &m->ai_percept : &m->ai_nohit, want);
    static _Atomic int said;
    char an[48];
    if (was != want && atomic_fetch_add(&said, 1) < 80)
        rt_log("coop: en: %s: %s %llx (run here) %s", perception ? "perception" : "no-hit", coop_actor_name(a, an, sizeof an), (unsigned long long)a,
               perception ? (v & 1 ? "on" : "off") : (v & 1 ? "no-hit" : "can be hit"));
}
// ---- Any player's camera (the Mucktorok's idle when no Link looks at it; research enemy/gaps R81, R82 A) ---------------
// QueryUserPerceptionIsInsideSphere (its plain class, vtable main+0x38d9330) asks whether its actor's own sphere is inside
// this game's camera view: its calc main+0xabf024(node) tests the sphere against the camera block at [[main+0x395e090]]
// +0x42e0..0x44a4 and writes the answer to the byte at [node+0x20] & ~3 [read: Ghidra]. A Mucktorok circles until it is
// true (shark_preparatory), and so the boss went idle for two minutes when its owner's camera did not see it though the
// other player's might; Keese and Wizzrobes returning home, an Octorok's approach, the Aerocuda, the cave boss and the
// Stal giant's eye ask the same [read: R82, the graphs]. In co-op the rule is any player's camera: the copy's game runs the
// same test on its copy with a node of its own (the class, the chain to the actor, a result byte) four times a second
// and says it to the owner (ENM_SEEN, latest-only, on a change and once a second); the owner's calc, when its own camera
// says no, takes yes from a copy's game that said so within 1.5 s. Each answer it changes is counted in the log.
#define SEEN_KEY 0x5345454e00000000ull
uint64_t en_state_key(Enid id);   // (below: the latest-only key of an enemy's messages)
#define QUERY_INSIDE_VT 0x38d9330
typedef struct { uint64_t key; Enid id; uint32_t epoch; uint8_t seen, pad[3]; } MSeen;
static int any_view_kind(const char *nm) {
    static const char *const pre[] = { "Enemy_DungeonBoss_Zora", "Enemy_Keese", "Enemy_Wizzrobe", "Enemy_Octarock", "Enemy_Toby",
                                       "Enemy_CaveMaster", "Enemy_Giant_Bone" };
    for (size_t i = 0; i < sizeof pre / sizeof *pre; i++) if (!strncmp(nm, pre[i], strlen(pre[i]))) return 1;
    return 0;
}
static __thread int tl_view_in;   // (this thread is inside the calc on behalf of the hook or a copy's test)
static int copy_sees(Cpu *c, uint64_t actor) {   // (the copy's game) its copy inside this game's camera view
    static __thread uint64_t fk[0x40], p1[4], p2[0x48];
    static __thread uint32_t res;
    memset(fk, 0, sizeof fk), memset(p1, 0, sizeof p1), memset(p2, 0, sizeof p2), res = 0;
    fk[0] = MOD_MAIN_BASE + QUERY_INSIDE_VT;
    fk[1] = (uint64_t)(uintptr_t)p1, p1[1] = (uint64_t)(uintptr_t)p2, p2[0x1f8 / 8] = actor;
    fk[0x20 / 8] = (uint64_t)(uintptr_t)&res;
    uint64_t pc0 = c->pc;
    tl_view_in = 1;
    coop_guest_call(c, MOD_MAIN_BASE + 0xabf024, (uint64_t)(uintptr_t)fk, 0, 0, 0);
    tl_view_in = 0;
    c->pc = pc0;
    return (res & 0xff) != 0;
}
static void seen_tick(Cpu *c, uint64_t actor, EnCell *m) {   // (the copy, its pre-calc)
    if ((coop_sess_frame_no() + (uint32_t)(m - en_map)) % 15) return;
    char nm[48];
    if (!any_view_kind(coop_actor_name(actor, nm, sizeof nm))) return;
    int16_t i = atomic_load(&m->en);
    if (i < 0 || i >= EN_N || !en_tab[i].used) return;
    int owner = en_peer_id(en_tab[i].owner), s = copy_sees(c, actor);
    if (owner <= 0) return;
    uint32_t fr = coop_sess_frame_no();
    if (s == m->seen_sent && fr - m->seen_frame < 60) return;
    MSeen q = {0};
    q.id = en_tab[i].id, q.epoch = en_tab[i].epoch, q.key = en_state_key(q.id) ^ SEEN_KEY, q.seen = (uint8_t)s;
    coop_ctr_send(owner, ENM_SEEN, 0, &q, sizeof q);
    {   // (how often it acts: the play log's count, sends and the yes among them)
        static _Atomic uint32_t n_sent, n_yes;
        uint32_t ns = atomic_fetch_add(&n_sent, 1), ny = s ? atomic_fetch_add(&n_yes, 1) + 1 : atomic_load(&n_yes);
        if (ns < 20 || !((ns + 1) % 300))
            rt_log("coop: en: view: the copy %s %llx is %s this game's camera: told to player %d (%u told, %u of them in view)", nm, (unsigned long long)actor, s ? "in" : "out of", owner, ns + 1, ny);
    }
    m->seen_sent = (uint8_t)s, m->seen_frame = fr;
}
// ---- A place in any player's view (QueryUserPerceptionIsInsideSphereAnyPos; two-player-fight.md section 11) -------------
// The AnyPos class (vtable main+0x38d9460) runs the same calc (its execute, main+0x272cb80, is a jump to main+0xabf024),
// but its sphere (main+0x272cb84) is centred on its Vector input [node+0x28 & ~3], not on its actor [read: the machine
// code]. The Octorok's spring-out asks it of the place it would come up at, from the camera it answers (the camera
// queries above) and its answer feeds the spring-out's delete condition [read: the graph]. A copy's game cannot answer
// a place (seen_tick tests its copy's own sphere), so for an enemy run here the calc, when this game's camera says no,
// asks each other player's camera as that player's state sent it (coop_cam_pack: under 1 s old, in this game's map): the
// place is put where it would be in this game's camera's frame were it at that place in the other camera's frame
// (the other camera's view rows and eye, then this camera's view matrix, block +0x4380, inverted), and the game's own
// calc runs on a node of its own with that place. So the view volume is this game's (its field of view and near and far
// planes), the camera the other player's. Yes from one of them is the answer. Counted.
#define QUERY_INSIDE_ANYPOS_VT 0x38d9460
_Atomic uint32_t en_view_place_asked, en_view_place_yes;
static int view_place(Cpu *c, uint64_t node) {
    uint64_t ctrl = coop_rd_ptr(coop_rd_ptr(node + 8) + 8), a = ctrl ? coop_rd_ptr(ctrl + 0x1f8) : 0;
    uint64_t out = coop_rd_ptr(node + 0x20) & ~3ull, in = coop_rd_ptr(node + 0x28) & ~3ull;
    EnCell *m = a > 0x10000 ? en_cell_of(a) : NULL;
    char nm[48];
    if (!m || !out || !in || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return 0;
    if (!any_view_kind(coop_actor_name(a, nm, sizeof nm))) return 0;
    uint64_t pc0 = c->pc;
    tl_view_in = 1;
    coop_guest_call(c, MOD_MAIN_BASE + 0xabf024, node, 0, 0, 0);   // (its own camera first, as the game asks it)
    tl_view_in = 0;
    c->pc = pc0;
    uint8_t own = 0;
    float p[3], mv[3][4];
    uint64_t blk = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x395e090));
    if (!coop_rd(out, &own, 1) || own || !coop_rd(in, p, 12) || !blk || !coop_rd(blk + 0x4380, mv, sizeof mv)) return 1;
    atomic_fetch_add(&en_view_place_asked, 1);
    float pos[COOP_MAX_PLAYERS][3];
    int ids[COOP_MAX_PLAYERS], n = coop_player_positions_ids(pos, ids, COOP_MAX_PLAYERS);
    uint16_t coop_map_here(void);
    static __thread NetState st;
    static __thread _Alignas(16) uint64_t fk[8];
    static __thread _Alignas(16) float q[4];
    static __thread _Alignas(16) uint32_t res;
    for (int k = 0; k < n; k++) {
        uint64_t age = 0;
        if (ids[k] <= 0 || ids[k] == coop_net_id() || !coop_net_remote(ids[k], &st, &age) || age > SEC || st.map != coop_map_here() ||
            (st.cam_have & 3) != 3) continue;
        // (the other camera's view space: rows X, Y, Z are cam_look 1, 2, 0, the direction query's order; then back out
        // through this camera's view matrix: p' = R^T (v - t))
        const float *ax[3] = {st.cam_look[1], st.cam_look[2], st.cam_look[0]};
        float d[3] = {p[0] - st.cam_pos[0], p[1] - st.cam_pos[1], p[2] - st.cam_pos[2]}, v[3];
        for (int r = 0; r < 3; r++) v[r] = ax[r][0] * d[0] + ax[r][1] * d[1] + ax[r][2] * d[2] - mv[r][3];
        for (int r = 0; r < 3; r++) q[r] = mv[0][r] * v[0] + mv[1][r] * v[1] + mv[2][r] * v[2];
        if (!isfinite(q[0]) || !isfinite(q[1]) || !isfinite(q[2])) continue;
        memset(fk, 0, sizeof fk), res = 0;
        coop_rd(node, fk, 0x20);   // (its class and its actor's chain, as the calc reads them)
        fk[4] = (uint64_t)(uintptr_t)&res, fk[5] = (uint64_t)(uintptr_t)q;
        tl_view_in = 1;
        coop_guest_call(c, MOD_MAIN_BASE + 0xabf024, (uint64_t)(uintptr_t)fk, 0, 0, 0);
        tl_view_in = 0;
        c->pc = pc0;
        if (!(res & 0xff)) continue;
        uint8_t one = 1;
        memcpy((void *)(uintptr_t)out, &one, 1);
        uint32_t ny = atomic_fetch_add(&en_view_place_yes, 1);
        if (ny < 30)
            rt_log("coop: en: view: %s %llx (run here) asks whether a place is in view: player %d's camera sees it, not this game's", nm,
                   (unsigned long long)a, ids[k]);
        break;
    }
    return 1;
}
// (the owner: the calc's entry) 1: answered here
int en_view_calc(Cpu *c) {
    uint64_t node = c->x[0];
    if (tl_view_in || node <= 0x10000) return 0;
    if (coop_rd_ptr(node) == MOD_MAIN_BASE + QUERY_INSIDE_ANYPOS_VT) return view_place(c, node);
    if (coop_rd_ptr(node) != MOD_MAIN_BASE + QUERY_INSIDE_VT) return 0;
    uint64_t ctrl = coop_rd_ptr(coop_rd_ptr(node + 8) + 8), a = ctrl ? coop_rd_ptr(ctrl + 0x1f8) : 0, out = coop_rd_ptr(node + 0x20) & ~3ull;
    EnCell *m = a > 0x10000 ? en_cell_of(a) : NULL;
    if (!m || !out || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return 0;
    int16_t i = atomic_load(&m->en);
    if (i < 0 || i >= EN_N || !en_tab[i].used) return 0;
    Enid id = en_tab[i].id;
    uint32_t ep = en_tab[i].epoch;
    // (the calc reads only the node's class, its actor's chain [[[node+8]+8]+0x1f8] by main+0xb58158 and the result
    // pointer [node+0x20]: f_7000abf024, f_700272ca78 [read]; coop_guest_call keeps the registers and sp, pc kept here)
    uint64_t pc0 = c->pc;
    tl_view_in = 1;
    coop_guest_call(c, MOD_MAIN_BASE + 0xabf024, node, 0, 0, 0);   // (its own camera first, as the game asks it)
    tl_view_in = 0;
    c->pc = pc0;
    uint8_t own = 0;
    {   // (how often an owned enemy asks it, and how often its own camera says yes: the OR's count alone does not say the
        // query was asked at all; build/cov-view's ORs were 0)
        static _Atomic uint32_t n_ask, n_own;
        uint32_t na = atomic_fetch_add(&n_ask, 1), no = (coop_rd(out, &own, 1) && own) ? atomic_fetch_add(&n_own, 1) + 1 : atomic_load(&n_own);
        char an[48];
        if (na < 10 || !((na + 1) % 600))
            rt_log("coop: en: view: %s %llx (run here) asks whether it is in view (%u asked, %u of them yes by this game's camera)", coop_actor_name(a, an, sizeof an), (unsigned long long)a, na + 1, no);
    }
    if (!coop_rd(out, &own, 1) || own) return 1;
    // (the peers' answers looked up once every 6 frames an enemy, not every frame: the players' list takes a lock and each
    // latest slot the transport's; the lead's review)
    uint32_t fr = coop_sess_frame_no();
    if (m->seen_or_frame && fr - m->seen_or_frame < 6) {
        if (m->seen_or) { uint8_t one = 1; memcpy((void *)(uintptr_t)out, &one, 1); }
        return 1;
    }
    m->seen_or_frame = fr ? fr : 1, m->seen_or = 0;
    float pos[COOP_MAX_PLAYERS][3];
    int ids[COOP_MAX_PLAYERS], n = coop_player_positions_ids(pos, ids, COOP_MAX_PLAYERS);
    for (int k = 0; k < n; k++) {
        MSeen q;
        uint64_t age = ~0ull;
        if (ids[k] <= 0 || coop_ctr_latest(ids[k], ENM_SEEN, en_state_key(id) ^ SEEN_KEY, &q, sizeof q, &age) != (int)sizeof q) continue;
        if (!q.seen || q.epoch != ep || !enid_eq(q.id, id) || age > 1500000000ull) continue;
        uint8_t one = 1;
        memcpy((void *)(uintptr_t)out, &one, 1);
        m->seen_or = 1;
        static _Atomic uint32_t n_or;
        uint32_t nn = atomic_fetch_add(&n_or, 1);
        char an[48];
        if (nn < 40 || !((nn + 1) % 300))
            rt_log("coop: en: view: %s %llx (run here) is seen by player %d's camera, not this game's: the query answers yes (%u so far)", coop_actor_name(a, an, sizeof an), (unsigned long long)a, ids[k], nn + 1);
        break;
    }
    return 1;
}
// ---- A slow asked of the owner (the lead's go of 2026-11-25) -----------------------------------------------------------
// A slow belongs to a game: one player's flurry rush or bow aim slows that game's world (layer 0) and so its copies, and
// the owner's game ran its own enemy at its own pace and stated it, so the copy kept moving and attacking at its owner's
// speed through the rush. So the slow travels with the enemy: the copy's game says its copy's rate against real time while
// that is under SLOW_ASK_BELOW (ENM_SLOW, latest-only, every 6 frames; a last one at 1 when it ends), and the owner's
// calc, while a game within SLOW_ASK_M of the enemy asked within SLOW_HOLD_NS, runs its enemy at the lower of its own rate
// and the asked one: the step the per-actor frame driver hands the calc (main+0x2f1554 calls the actor's vtable +0x188,
// main+0x41bb20, with x1 its own stack copy {step x rate, second step x rate, the frame record}) scaled by asked / own,
// so its AI, moves and animation slow together [read: the driver]. The owner then states that enemy slowed (trate), and
// every game shows it slowed, the asker's too. Accepted (the lead): the owner's player sees that enemy slowed while the
// other player's stand-in rushes it. An ask held longer than SLOW_MAX_NS without a break is not applied any more (counted).
#define SLOW_KEY 0x534c4f5700000000ull
#define SLOW_ASK_BELOW 0.9f
#define SLOW_ASK_M 50.0f
#define SLOW_HOLD_NS 300000000ull
#define SLOW_MAX_NS 15000000000ull
typedef struct { uint64_t key; Enid id; uint32_t epoch; float rate; } MSlow;
static _Atomic uint32_t n_slow_asks, n_slow_applied, n_slow_far, n_slow_long, n_slow_bad, n_slow_alt, n_slow_notstack;
// (the slow fields of a cell serve its copy and its owner: a cell that changes role starts them afresh)
static void slow_role(EnCell *m, int owner) {
    uint8_t r = (uint8_t)(1 + (owner != 0));
    if (m->slow_role == r) return;
    m->slow_role = r, m->slow_rate = 0, m->slow_frame = 0, m->slow_since = 0, m->slow_factor = 1, m->slow_applied = 0;
}
static void slow_ask_say(void) {
    static _Atomic uint64_t said_ns;
    uint64_t now = plat_now_ns(), was = atomic_load(&said_ns);
    if ((atomic_load(&n_slow_asks) || atomic_load(&n_slow_applied)) && now - was > 30000000000ull && atomic_compare_exchange_strong(&said_ns, &was, now))
        rt_log("coop: en: slow: asks sent %u; frames an owned enemy ran at another game's asked slow %u; asks refused: lookups from farther than 50 m %u, frames of an ask held past 15 s %u, rates outside 0.02..1 %u; calcs not scaled: its own step path (actor+0x5ac bit 0) %u, a step record not on the call's stack %u",
               atomic_load(&n_slow_asks), atomic_load(&n_slow_applied), atomic_load(&n_slow_far), atomic_load(&n_slow_long), atomic_load(&n_slow_bad),
               atomic_load(&n_slow_alt), atomic_load(&n_slow_notstack));
}
static void slow_tick(uint64_t actor, EnCell *m) {   // (the copy, its pre-calc)
    slow_role(m, 0);
    uint32_t fr = coop_sess_frame_no();
    float r = en_abs_rate(actor);
    int slowed = r < SLOW_ASK_BELOW, was = m->slow_rate > 0 && m->slow_rate < SLOW_ASK_BELOW;
    if (!slowed && !was) return;
    if (slowed && was && fr - m->slow_frame < 6) return;
    int16_t i = atomic_load(&m->en);
    if (i < 0 || i >= EN_N || !en_tab[i].used) return;
    int owner = en_peer_id(en_tab[i].owner);
    if (owner <= 0) return;
    MSlow q = {0};
    q.id = en_tab[i].id, q.epoch = en_tab[i].epoch, q.key = en_state_key(q.id) ^ SLOW_KEY, q.rate = slowed ? r : 1.0f;
    coop_ctr_send(owner, ENM_SLOW, 0, &q, sizeof q);
    uint32_t n = atomic_fetch_add(&n_slow_asks, 1) + 1;
    if (!was || !slowed) {
        char nm[48];
        rt_log("coop: en: slow: the copy %s %llx %s here (rate %.2f): told to player %d (%u asks)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor,
               slowed ? "slowed" : "no longer slowed", r, owner, n);
    }
    m->slow_rate = slowed ? r : 1.0f, m->slow_frame = fr;
    slow_ask_say();
}
// (the owner: the calc's entry, x1 the driver's step copy) its step scaled to an asked slow
void en_slow_calc(Cpu *c, uint64_t actor, EnCell *m) {
    if (atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return;
    slow_role(m, 1);
    int16_t i = atomic_load(&m->en);
    if (i < 0 || i >= EN_N || !en_tab[i].used) return;
    uint32_t fr = coop_sess_frame_no();
    uint64_t now = plat_now_ns();
    if (!m->slow_frame || fr - m->slow_frame >= 6) {   // (the peers' asks looked up every 6 frames an enemy: the latest slots take a lock)
        m->slow_frame = fr ? fr : 1;
        Enid id = en_tab[i].id;
        uint32_t ep = en_tab[i].epoch;
        float best = 1.0f, p[3];
        if (!coop_rd(actor + COOP_ACTOR_POS, p, 12)) return;
        float pos[COOP_MAX_PLAYERS][3];
        int ids[COOP_MAX_PLAYERS], n = coop_player_positions_ids(pos, ids, COOP_MAX_PLAYERS);
        for (int k = 0; k < n; k++) {
            MSlow q;
            uint64_t age = ~0ull;
            if (ids[k] <= 0 || coop_ctr_latest(ids[k], ENM_SLOW, en_state_key(id) ^ SLOW_KEY, &q, sizeof q, &age) != (int)sizeof q) continue;
            if (q.epoch != ep || !enid_eq(q.id, id) || age > SLOW_HOLD_NS) continue;
            if (!isfinite(q.rate) || q.rate < 0.02f || q.rate > 1.0f) { atomic_fetch_add(&n_slow_bad, 1); continue; }   // (a rate a game can have: README rule 7)
            if (q.rate >= SLOW_ASK_BELOW) continue;
            float dx = pos[k][0] - p[0], dy = pos[k][1] - p[1], dz = pos[k][2] - p[2];
            if (dx * dx + dy * dy + dz * dz > SLOW_ASK_M * SLOW_ASK_M) { atomic_fetch_add(&n_slow_far, 1); continue; }
            if (q.rate < best) best = q.rate;
        }
        if (best < SLOW_ASK_BELOW && !(m->slow_rate < SLOW_ASK_BELOW)) m->slow_since = (uint32_t)(now / 1000000);   // (ms: an ask's start)
        m->slow_rate = best < 0.02f ? 0.02f : best;
    }
    if (!(m->slow_rate < SLOW_ASK_BELOW)) return;
    if ((uint32_t)(now / 1000000) - m->slow_since > SLOW_MAX_NS / 1000000) { atomic_fetch_add(&n_slow_long, 1); return; }
    float own = en_abs_rate(actor);
    if (!(own > 0.01f) || m->slow_rate >= own * 0.98f) return;
    float s = m->slow_rate / own, st[2];
    uint64_t at = c->x[1];
    // (the calc reads its step from x1's record, [x1] and [x1+4], unless actor+0x5ac bit 0, where it takes its own path
    // (L_700041dea8 in the lifted calc) [read: our lifted main+0x41bb20]. The record is the driver's own for this one
    // actor [read: main+0x2f1554]: it reads the frame's shared step record (param+0x18) and builds a local
    // {step x rate, second step x rate, the frame record's pointer} on its own stack for each actor, then calls the actor's
    // vtable +0x188 with that local's address; so a scale here changes this one call's steps and never the shared
    // record, and nothing compounds. Any other caller of the slot is unread: a record not on this call's stack (above
    // sp, within 64 KB, the caller's frame) is left alone, counted)
    uint32_t f5ac = 0;
    if (coop_rd(actor + 0x5ac, &f5ac, 4) && (f5ac & 1)) { atomic_fetch_add(&n_slow_alt, 1); return; }
    if (!(at >= c->sp && at < c->sp + 0x10000)) { atomic_fetch_add(&n_slow_notstack, 1); return; }
    if (!coop_rd(at, st, 8) || !isfinite(st[0]) || !isfinite(st[1]) || !(st[0] > 0 && st[0] < 0.2f) || st[1] < 0 || st[1] > 10) return;
    st[0] *= s, st[1] *= s;
    memcpy((void *)(uintptr_t)at, st, 8);
    m->slow_factor = s, m->slow_applied = coop_sess_frame_no();
    atomic_fetch_add(&n_slow_applied, 1);
    slow_ask_say();
}
// ---- The shark's sleep and bind (the Mucktorok; research enemy/gaps R80, R82) ------------------------------------------
// Two of the boss's nodes act on its shark by message: OneShotDungeonBossZoraSharkModelBindClear (main+0x251f2d4, message
// 0x6c280005, applied at once: main+0x954074 clears the shark's ModelBind [comps+0x18]) and OneShotDungeonBossZoraSharkSleep
// (main+0x251f698, 0x6c280001, applied at the shark module's next update: its +0x444 bit 16, the drawn bit, cleared and its
// Shootable [comps+0x440] slept by main+0x1bf6840) [read: Ghidra, R82 B3; R80 had the two names swapped]. A copy's boss
// sends neither. So the owner states what its shark is in now, as a state, not an event (a lost state is mended by the
// next): bit 0 asleep (its Shootable's state 0), bit 1 its bind cleared (the ModelBind's link +0x70 empty). The copy's game
// applies each on its change from 0 to 1 to its own boss's shark. What undoes them (a rebind, a wake) was not found [R82],
// so a bit going back to 0 is not applied; it is logged while the copy's shark still is asleep or unbound, so a stuck one
// shows in the tester's log. A bit is stated only once its game, since it runs the boss, has seen its shark without it
// (shark_stated): a game that takes the boss over may have its shark asleep and unbound from before, not yet readied, and
// its old owner, told so, cleared a good bind. Nothing binds again but a prepare that wakes it, so the shark swam off in
// a straight line from a boss that stood (night-moves/DungeonBoss_Underground, PLAN.md D7: B takes over at 174065.40, its
// prepare at 174065.43, A's log "its model bind cleared, as its owner's" before 174065.56, A's shark 22 m off at 174069 and
// 246 m at 174085; and as A, its own lost so, takes over at 174084, B's bind is cleared in its turn).
static uint64_t link_actor(uint64_t link);   // (below)
static uint64_t shark_of(uint64_t boss) {   // (the boss's Shooter's live Enemy_DungeonBoss_Zora_Bullet_Shark, not its fin) 0 none
    int coop_enemy_shots_held_actor(uint64_t enemy, const char *name, uint64_t *out);   // coop_enemy_shot.c
    uint64_t a = 0;
    return coop_enemy_shots_held_actor(boss, "Enemy_DungeonBoss_Zora_Bullet_Shark", &a) ? a : 0;
}
static uint8_t shark_state(uint64_t shark) {
    uint64_t k = en_comps(shark), sh = k ? coop_rd_ptr(k + 0x440) : 0, mb = k ? coop_rd_ptr(k + 0x18) : 0;
    uint32_t f20 = 0;
    int32_t st = 6;
    if (!k) return 0;
    if (sh && coop_rd(sh + 0x20, &f20, 4) && (f20 & 1)) coop_rd(sh + 0x24, &st, 4);   // (state: +0x24 while +0x20 bit 0, else 6)
    return (uint8_t)(0x80 | (st == 0) | (mb && !link_actor(mb + 0x70)) << 1);
}
static uint8_t shark_stated(uint64_t shark, EnCell *m, uint32_t epoch) {   // (the owner's, as it states)
    static struct { uint64_t actor; uint32_t epoch; uint8_t off; } seen[4096];
    int k = (int)(m - en_map) & 4095;
    uint8_t v = shark_state(shark);
    if (seen[k].actor != shark || seen[k].epoch != epoch) seen[k].actor = shark, seen[k].epoch = epoch, seen[k].off = 0;
    seen[k].off |= ~v & 3;
    return (uint8_t)(v & (0x80 | seen[k].off));
}
static void shark_apply(Cpu *c, uint64_t actor, EnCell *m) {   // (the copy, its pre-calc)
    if (!(m->show_shark & 0x80)) return;
    uint64_t sh = shark_of(actor);
    if (!sh) return;
    if (sh != m->shark_actor) m->shark_actor = sh, m->shark_app = 0;   // (another shark: none of its states applied here yet)
    // (shark_app: bits 0 and 1 its owner's last stated bits, bits 2 and 3 the ones applied here and still seen on this
    // game's shark)
    uint8_t want = m->show_shark & 3, had = m->shark_app & 3, now = shark_state(sh) & 3, mine = (m->shark_app >> 2) & now & 3;
    static _Atomic uint32_t n_act, n_stuck;
    uint64_t k = en_comps(sh);
    if ((want & 2) && !(had & 2) && !(now & 2)) {   // (its bind cleared, as the message's handler does)
        uint64_t mb = k ? coop_rd_ptr(k + 0x18) : 0;
        if (mb) coop_guest_call(c, MOD_MAIN_BASE + 0x954074, mb, 0, 0, 0);
        mine |= 2;
        uint32_t nn = atomic_fetch_add(&n_act, 1);
        if (nn < 40 || !((nn + 1) % 100)) rt_log("coop: en: shark: the copy %llx's shark %llx: its model bind cleared, as its owner's (%u so far)", (unsigned long long)actor, (unsigned long long)sh, nn + 1);
    }
    if ((want & 1) && !(had & 1) && !(now & 1)) {   // (asleep: its drawn bit off and its Shootable slept, as the module does)
        uint64_t shoot = k ? coop_rd_ptr(k + 0x440) : 0;
        __atomic_fetch_and((uint32_t *)(uintptr_t)(sh + 0x444), ~0x10000u, __ATOMIC_SEQ_CST);
        if (shoot) coop_guest_call(c, MOD_MAIN_BASE + 0x1bf6840, shoot, 0, 0, 0);
        mine |= 1;
        uint32_t nn = atomic_fetch_add(&n_act, 1);
        if (nn < 40 || !((nn + 1) % 100)) rt_log("coop: en: shark: the copy %llx's shark %llx: asleep, as its owner's (%u so far)", (unsigned long long)actor, (unsigned long long)sh, nn + 1);
    }
    if ((mine & ~want) && !(coop_sess_frame_no() % 60)) {   // (its owner's woke or bound again; this one did not: not undone here)
        uint32_t nn = atomic_fetch_add(&n_stuck, 1);
        if (nn < 40 || !((nn + 1) % 100)) rt_log("coop: en: shark: the copy %llx's shark %llx is still %s while its owner's is not (no undo known; %u so far)", (unsigned long long)actor, (unsigned long long)sh, (mine & ~want & 1) ? "asleep" : "unbound", nn + 1);
    }
    m->shark_app = (uint8_t)(want | mine << 2);
}
static void nohit_apply(Cpu *c, uint64_t actor, EnCell *m) {   // (the copy, its pre-calc)
    uint64_t k = en_comps(actor);
    if (!k) return;
    static int said;   // (each apply logged, so a run shows the copy's side of each owner "no-hit" / "perception" line)
    char an[48];
    if ((m->show_nohit & 0x80) && m->show_nohit != m->nohit_app) {
        uint64_t C = coop_rd_ptr(k + 0x258);
        if (C) {
            static __thread uint64_t nk[0x10], p1[4], p2[0x48];
            static __thread uint8_t in[5];
            memset(nk, 0, sizeof nk), memset(p1, 0, sizeof p1), memset(p2, 0, sizeof p2);
            nk[1] = (uint64_t)(uintptr_t)p1, p1[1] = (uint64_t)(uintptr_t)p2, p2[0x1f8 / 8] = actor;
            for (int i = 0; i < 5; i++) {   // (its inputs: +0x20, +0x28, +0x30 the value, +0x38, +0x40)
                in[i] = i == 2 ? m->show_nohit & 1 : m->show_nohit >> (i < 2 ? i + 1 : i) & 1;
                nk[4 + i] = (uint64_t)(uintptr_t)&in[i];
            }
            coop_guest_call(c, MOD_MAIN_BASE + 0xf58014, (uint64_t)(uintptr_t)nk, 0, 0, 0);
        }
        m->nohit_app = m->show_nohit;
        if (said++ < 80)
            rt_log("coop: en: no-hit: %s %llx (a copy) put %s as its owner's AI asked%s", coop_actor_name(actor, an, sizeof an), (unsigned long long)actor,
                   m->show_nohit & 1 ? "in no-hit" : "out of no-hit", C ? "" : " (no body set at [comps+0x258]: nothing done)");
    }
    if ((m->show_percept & 0x80) && m->show_percept != m->percept_app) {
        uint64_t p1 = coop_rd_ptr(k + 0x378), p2 = coop_rd_ptr(k + 0x380), key = coop_rd_ptr(MOD_MAIN_BASE + 0x396c950);
        uint8_t on = m->show_percept & 1;
        if (p1) coop_guest_call(c, MOD_MAIN_BASE + 0x43abbc, p1 + 0x20, key, on, 0);
        uint16_t w = 0;
        int wrote = p2 && coop_rd(p2 + 0x34, &w, 2);
        if (wrote) ST16(p2 + 0x34, on ? (w | 1) : (w & ~1));
        m->percept_app = m->show_percept;
        uint16_t w2 = 0;
        if (wrote) coop_rd(p2 + 0x34, &w2, 2);
        if (said++ < 80)
            rt_log("coop: en: perception: %s %llx (a copy) %s as its owner's AI asked (sensor %s, flag word %s%x)", coop_actor_name(actor, an, sizeof an),
                   (unsigned long long)actor, on ? "on" : "off", p1 ? "set" : "none", wrote ? "now " : "none ", (unsigned)w2);
    }
}
static uint8_t ai_hidden(EnCell *m) { return (atomic_load_explicit(&m->ai_vis, memory_order_relaxed) & 0x81) == 0x80; }
static uint8_t ai_shown(EnCell *m) { return (atomic_load_explicit(&m->ai_vis, memory_order_relaxed) & 0x81) == 0x81; }
int coop_enemy_ai_hidden(EnCell *m) { return atomic_load_explicit(&m->state, memory_order_relaxed) == EM_OWNED ? ai_hidden(m) : atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY && m->ai_bit; }   // (coop_check.c: its AI's hide, the owner's or as its copy shows it)

// ---- A hidden life gauge (the tester's play of 2026-11-29, marks 7 to 9) ---------------------------------------------
// An AI takes an enemy's life gauge off the screen by ExecuteLifeSetPreventGaugeRequest, which sets bit 0 of the
// battle-info component's word ([comps+0x140]+0x40) at its Enter and each Update and clears it at its Leave (main+0x235835c,
// 0x23583ac, 0x2358420); the component's update main+0x4f8328 makes flag 0x4000 of +0x38 of it, and its refresh
// main+0x1b28bf0 hands that flag to the gauge's listener (main+0x4f9404) [read]. The only other writer found is another AI
// module (the prepare-appearance one, main+0xcab540), so a written bit holds, unlike the flags of +0x38. A copy runs no such node: a buried Lizalfos's copy had 0x1080 there against its
// owner's 0x1081 and showed its gauge over nothing. The word is stated already (EnState.binfo2); a copy's bit 0 is set
// while its owner's is, and cleared only where this code set it or this game's own AI had when it gave the enemy away.
// Other graphs with the node (asleep Pebblits, Taluses and Evermeans, most families' death) follow the same way.
static void gauge_apply(uint64_t actor, EnCell *m, int leave) {   // (the copy, its pre-calc; leave: a copy no longer)
    uint64_t bi = coop_rd_ptr(en_comps(actor) + 0x140);
    uint16_t w = 0, *pw = (uint16_t *)(uintptr_t)(bi + 0x40);
    if (!bi || !coop_rd(bi + 0x40, &w, 2)) return;
    if (m->gauge_seed) m->gauge_seed = 0, m->gauge_set = w & 1;   // (this game's own AI ran it until now)
    if (!leave && !m->show_bhave) return;
    int want = !leave && m->show_gauge;
    if (want && !(w & 1)) __atomic_fetch_or(pw, 1, __ATOMIC_SEQ_CST), m->gauge_set = 1;
    else if (!want && m->gauge_set) __atomic_fetch_and(pw, (uint16_t)~1, __ATOMIC_SEQ_CST), m->gauge_set = 0;
    else return;
    static _Atomic int said;
    char an[48];
    if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: gauge: the copy %s %llx's life gauge %s%s", coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, want ? "held off the screen, as its owner's" : "let be shown again", leave ? " (a copy no longer)" : "");
}
// ---- The Aerocuda's hit bodies (research enemy/gaps R62, R64 2) ----------------------------------------------------------
// Its graph adds and removes the bodies TgtArm, TgtTail and TgtArmWait of its sensor controller Tgt by whether it stands
// on the ground (main+0x255c3e8 -> main+0x4ed2c4, main+0xf7285c -> main+0x1cb230) [read]; a copy runs no node and keeps
// the last set, so the other player's arrows struck a body its owner had taken away, or passed one it had put back. Bit
// 10 of the u64 at body+0x68 is "in the world" (set by main+0x188500, cleared by main+0x184e3c) [read: R64 2.3]. The
// owner states the three bits (EnState.hitb, 0x80 | TgtArm | TgtTail << 1 | TgtArmWait << 2); the copy asks the add or
// the remove of each body whose bit differs, at most once in 3 frames (a request is one record, the last asked wins, and
// one already in or out stops at the world's own test [read: R64 2.4]). The bodies are found as the graph's query finds
// them: main+0xb58168(actor, &controller, &body), and main+0xb5825c for a sensor controller [read: R64 2.2].
static uint64_t hb_body(Cpu *c, uint64_t actor, EnCell *m, int k) {
    static const char *const names[3] = {"TgtArm", "TgtTail", "TgtArmWait"};
    if (m->hb_actor != actor) memset(m->hb_body, 0, sizeof m->hb_body), memset(m->hb_frame, 0, sizeof m->hb_frame), m->hb_looked = 0, m->hb_actor = actor;
    if (!m->hb_body[k] && !(m->hb_looked & (1 << k))) {
        const char *pc = "Tgt", *pb = names[k];
        uint64_t b = coop_guest_call(c, MOD_MAIN_BASE + 0xb58168, actor, (uint64_t)(uintptr_t)&pc, (uint64_t)(uintptr_t)&pb, 0);
        if (!b) b = coop_guest_call(c, MOD_MAIN_BASE + 0xb5825c, actor, (uint64_t)(uintptr_t)&pc, (uint64_t)(uintptr_t)&pb, 0);
        m->hb_body[k] = b, m->hb_looked |= (uint8_t)(1 << k);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: hit bodies: %llx's Tgt %s is %llx", (unsigned long long)actor, names[k], (unsigned long long)b);
    }
    return m->hb_body[k];
}
// ---- Marbled Gohma's legs (docs/coop/boss-fights.md gap 4) -------------------------------------------------------------
// Yunobo's charge breaks a leg. ExecuteDungeonBossGoronMetaAI (update main+0x229b390) looks in its hit list for an entry with
// bit 2 of +0x1b2 whose body (+0x58) is in a contact collection TgtLeg<Left|Right><Front|Back>[Root] (main+0x229c1d8; its Tgt
// bodies TgtLeg..._4, and _3 and _2), and breaks that
// leg (main+0x229bee8): it clears the leg's bit of the actor blackboard's U8 LegFlag (bits 1 to 4: left front, right front, right
// back, left back) and counts LegNum down; in stages 4, 3, 2 main+0x229ba74(node, leg, stage) sets the animation
// blackboard's IsBroken<leg><stage>, which shows it, puts that stage's Tgt body in no-hit and stops that foot's IK. Getting
// its legs back clears all twelve bools, the no-hit (main+0x1b85e24([comps+0x258], 0, 0, 1)) and the IK (main+0x1c013c8) [read].
// A copy runs no MetaAI, so its legs stayed whole. The owner states the broken ones (EnState.hitb, 0x80 | a bit a leg: the
// Aerocuda's byte, no other enemy's); the copy makes the same calls, with a node of its own (they take the actor from it).
// And a charge on a copy goes to the owner whole, its leg with it (coop_contact.c, coop_enemy_hit.c coop_blow_out).
static int gohma(const char *nm) { return !strncmp(nm, "Enemy_DungeonBoss_Goron", 23) && !strstr(nm, "WeakPoint"); }
static const char *const gohma_tgt[12] = {"TgtLegLeftFront_4", "TgtLegLeftFront_3", "TgtLegLeftFront_2", "TgtLegRightFront_4", "TgtLegRightFront_3", "TgtLegRightFront_2",
                                          "TgtLegRightBack_4", "TgtLegRightBack_3", "TgtLegRightBack_2", "TgtLegLeftBack_4", "TgtLegLeftBack_3", "TgtLegLeftBack_2"};
static struct { _Atomic uint64_t actor; uint64_t body[12]; uint32_t frame; } gohma_body[4];   // (the copies' Tgt leg bodies, found in their own calc)
uint64_t coop_gohma_body(Cpu *c, uint64_t actor, int i) {
    const char *pc = "Tgt", *pb = gohma_tgt[i % 12];
    uint64_t b = coop_guest_call(c, MOD_MAIN_BASE + 0xb58168, actor, (uint64_t)(uintptr_t)&pc, (uint64_t)(uintptr_t)&pb, 0);
    return b ? b : coop_guest_call(c, MOD_MAIN_BASE + 0xb5825c, actor, (uint64_t)(uintptr_t)&pc, (uint64_t)(uintptr_t)&pb, 0);
}
int coop_gohma_leg(uint64_t actor, uint64_t body) {   // (a copy's hit list) which of its leg bodies that is, -1 none
    for (int k = 0; k < 4; k++)
        if (atomic_load(&gohma_body[k].actor) == actor) for (int i = 0; i < 12; i++) if (body && gohma_body[k].body[i] == body) return i;
    return -1;
}
static uint8_t gohma_read(Cpu *c, uint64_t actor) {   // (the owner) 0x80 | its broken legs
    uint64_t bb = mem_bb(actor), vals;
    if (!bb) return 0;
    const char *key = "LegNum";
    int32_t ix = (int32_t)coop_guest_call(c, MOD_MAIN_BASE + 0xce0858, bb, (uint64_t)(uintptr_t)&key, 0, 0);   // (its index among the S32s, as the node asks it)
    int32_t n = 4;
    if (ix < 0 || !(vals = coop_rd_ptr(bb + 0xb0)) || !coop_rd(vals + 4ull * (uint64_t)ix, &n, 4)) return 0;
    uint8_t f = (uint8_t)coop_guest_call(c, MOD_MAIN_BASE + 0x229c5e0, bb, 0, 0, 0);   // (LegFlag)
    if (!f && n) return 0x80;   // (its AI has not begun)
    return (uint8_t)(0x80 | (~f >> 1 & 0xf));
}
static void gohma_write(Cpu *c, uint64_t actor, EnCell *m, const char *name) {   // (the copy, its pre-calc) its owner's legs
    uint8_t want = m->show_hitb;
    uint32_t fr = coop_sess_frame_no();
    int g = -1;
    for (int k = 0; k < 4 && g < 0; k++) if (atomic_load(&gohma_body[k].actor) == actor) g = k;
    for (int k = 0; k < 4 && g < 0; k++) if (!atomic_load(&gohma_body[k].actor) || fr - gohma_body[k].frame > 600) g = k;
    if (g >= 0) {
        if (atomic_load(&gohma_body[g].actor) != actor) {
            atomic_store(&gohma_body[g].actor, 0);
            for (int i = 0; i < 12; i++) gohma_body[g].body[i] = coop_gohma_body(c, actor, i);
            atomic_store(&gohma_body[g].actor, actor);
            int nb = 0;
            for (int i = 0; i < 12; i++) nb += gohma_body[g].body[i] != 0;
            rt_log("coop: en: legs: the copy %s %llx: %d of its 12 leg bodies found", name, (unsigned long long)actor, nb);
        }
        gohma_body[g].frame = fr;
    }
    if (m->hb_actor != actor) m->hb_actor = actor, m->hb_looked = 0;   // (hb_looked: the legs shown broken here)
    uint8_t is = m->hb_looked & 0xf, w = want & 0xf;
    uint64_t comps = en_comps(actor), as1 = comps ? coop_rd_ptr(comps + 0x40) : 0, as2 = as1 ? coop_rd_ptr(as1 + 0x18) : 0, as = as2 ? coop_rd_ptr(as2 + 0x18) : 0;
    uint64_t abb = as ? coop_rd_ptr(as + 0x40) : 0;   // (main+0x2b08888's, and its +0x40: where main+0x229ba74 sets the bools)
    if (!(want & 0x80) || is == w || !abb) return;
    static __thread uint64_t nk[0x10], p1[4], p2[0x48];
    if (w & ~is) {
        memset(nk, 0, sizeof nk), memset(p1, 0, sizeof p1), memset(p2, 0, sizeof p2);
        nk[1] = (uint64_t)(uintptr_t)p1, p1[1] = (uint64_t)(uintptr_t)p2, p2[0x1f8 / 8] = actor;
        for (int l = 0; l < 4; l++)
            if ((w & ~is) >> l & 1)
                for (uint64_t stage = 4; stage >= 2; stage--) coop_guest_call(c, MOD_MAIN_BASE + 0x229ba74, (uint64_t)(uintptr_t)nk, (uint64_t)(l + 1), stage, 0);
    } else if (!w) {   // (all of them back: a leg alone never is)
        uint64_t vt = coop_rd_ptr(abb), set = vt ? coop_rd_ptr(vt + 0xb0) : 0, nh = coop_rd_ptr(comps + 0x258), ik = coop_guest_call(c, MOD_MAIN_BASE + 0x19511d0, actor, 0, 0, 0);
        for (uint64_t o = 0x375f808; set && o <= 0x375f860; o += 8) coop_guest_call(c, set, abb, MOD_MAIN_BASE + o, 0, 0);   // (the twelve names, as the node passes them)
        if (nh) coop_guest_call(c, MOD_MAIN_BASE + 0x1b85e24, nh, 0, 0, 1);
        for (uint64_t k = 0; ik && k < 4; k++) coop_guest_call(c, MOD_MAIN_BASE + 0x1c013c8, ik, k, 1, 0);
    } else return;
    m->hb_looked = w;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: legs: the copy %s %llx's broken legs %x -> %x, as its owner's", name, (unsigned long long)actor, is, w);
}
static uint8_t hitb_read(Cpu *c, uint64_t actor, EnCell *m, const char *name) {   // (the owner) 0x80 | the bodies in the world, 0 none found
    if (gohma(name)) return gohma_read(c, actor);
    if (strncmp(name, "Enemy_Toby", 10)) return 0;
    uint8_t v = 0x80, any = 0;
    for (int k = 0; k < 3; k++) {
        uint64_t b = hb_body(c, actor, m, k), fl = 0;
        if (!b || !coop_rd(b + 0x68, &fl, 8)) continue;
        any = 1;
        if (fl >> 10 & 1) v |= (uint8_t)(1 << k);
    }
    return any ? v : 0;
}
static void hitb_write(Cpu *c, uint64_t actor, EnCell *m, const char *name) {   // (the copy, its pre-calc) its owner's bodies
    uint8_t want = m->show_hitb;
    if (gohma(name)) { gohma_write(c, actor, m, name); return; }
    if (!(want & 0x80) || strncmp(name, "Enemy_Toby", 10)) return;
    uint32_t fr = coop_sess_frame_no();
    for (int k = 0; k < 3; k++) {
        uint64_t b = hb_body(c, actor, m, k), fl = 0;
        if (!b || !coop_rd(b + 0x68, &fl, 8) || (int)(fl >> 10 & 1) == (want >> k & 1) || fr - m->hb_frame[k] < 3) continue;
        m->hb_frame[k] = fr;
        coop_guest_call(c, MOD_MAIN_BASE + (want >> k & 1 ? 0x4ed2c4 : 0x1cb230), b, 0, 0, 0);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: hit bodies: the copy %llx's body %d %s, as its owner's", (unsigned long long)actor, k, want >> k & 1 ? "added" : "removed");
    }
}
// ---- A buried enemy (the tester's plays of 2026-11-22, 18:09, and 2026-11-29, 22:59) -----------------------------------
// A buried Lizalfos's graphs take it out of reach while it hides and give it back as it appears: its Tgt sensor
// (OneShotPhysicsRequestRemove/AddControllerSensor, executes main+0x255a3d0 / main+0x255a0a4: the sensor unit by name,
// main+0xc0d798 on its physics [[comps+0x50]+0x20], then for each entry main+0x852ba4(body, entry) or
// main+0xaa5494(body, entry, 0); a body in the world has bit 10 of body+0x68, as the Aerocuda's), its Tg sensor
// (OneShotSensorHitToggleTgSensor, main+0xf7deb8: T = [comps+0x428], T+0x26 bit 0 set while off; from 0 to off it calls
// main+0x4e0edc(T), back to 0 main+0x4f2384(T)) and its lock-on (OneShotAttentionSenderChangeValid, main+0xf54cd8:
// S = [comps+0x130], S+0x20 bit 0 set while invalid; switched off, each of its S+0x98 records at [S+0xa0] + 0x88 i has
// bit 0 of +0x20 cleared; valid again, main+0xa657b4(S)) [read: the decompiles]. A copy runs no node: B's copy of A's
// buried Lizalfos stood touchable in B's own Link (2026-11-22), and the other player's blows on a buried copy made its
// owner play its flinch for a second each, seen as a Lizalfos coming and going (2026-11-29). The owner states the three
// (EnState.bur); the copy's game switches off what its owner's has off, as those nodes do, and puts back only what this
// code switched off, or what this game's own AI had switched off when it gave the enemy away or before its actor's
// warm-up ended (bur_seed), one change in 3 frames at most. At a take-over all of it is put back at once (bur_release): the new owner's AI takes it again if it
// hides. Which enemies: of every enemy's graphs, three remove the Tgt sensor [read: all 1.4.3 packs],
// Lizalfos.action.appear and the Hide and Disappear of the two Gerudo Canyon pop-ups' action graphs, and all of them make
// the lock-on invalid in the same Enter. So the Lizalfos are stated and no other, the Tgt sensor as out only with the
// lock-on invalid: a body out of the world for another reason (far, asleep) is never mirrored. Not the Bone Lizalfos,
// whose broken body's sensors are their own matter. The sensors' layer mask (OneShotChangeAllSensorLayerMask,
// Lizalfos.action.appear only) is not carried: it goes through a table (main+0x29b9cf0 -> main+0x98af30) and no field
// gives back the value asked; with the Tgt sensor out of the world no blow finds it, whatever its layer.
static int bur_kind(const char *nm) { return !strncmp(nm, "Enemy_Lizalfos_", 15) && strncmp(nm + 15, "Bone", 4); }
static uint64_t bur_unit(Cpu *c, uint64_t actor, EnCell *m, int again) {   // its Tgt sensor unit (entries at [+0x18], count +0x10), 0 none; again: looked up afresh
    if (m->bur_actor != actor) m->bur_actor = actor, m->bur_unit = 0, m->bur_set = 0, m->bur_frame = 0;
    if (m->bur_unit && !again) return m->bur_unit > 1 ? m->bur_unit : 0;
    uint64_t t = en_comps(actor), ph = t ? coop_rd_ptr(t + 0x50) : 0, phys = ph ? coop_rd_ptr(ph + 0x20) : 0;
    const char *nm = "Tgt";
    const char *const *pn = &nm;   // (the name input is a pointer to a pointer to the string, as the node's own input)
    uint64_t u = phys ? coop_guest_call(c, MOD_MAIN_BASE + 0xc0d798, phys, (uint64_t)(uintptr_t)&pn, 0, 0) : 0;
    m->bur_unit = u ? u : 1;   // (1: looked, none)
    return u;
}
static int bur_tgt_in(uint64_t u) {   // 1 a body of it in the world, 0 all out, -1 none
    int32_t n = 0;
    uint64_t es = u ? coop_rd_ptr(u + 0x18) : 0;
    int r = -1;
    if (!es || !coop_rd(u + 0x10, &n, 4)) return -1;
    for (int32_t i = 0; i < n && i < 16; i++) {
        uint64_t body = coop_rd_ptr(es + (uint64_t)i * 0x18 + 8), fl = 0;
        if (!body || !coop_rd(body + 0x68, &fl, 8)) continue;
        if (fl >> 10 & 1) return 1;
        r = 0;
    }
    return r;
}
static void bur_tgt_put(Cpu *c, uint64_t u, int in) {   // (as the nodes: each of its entries asked into or out of the world)
    int32_t n = 0;
    uint64_t es = coop_rd_ptr(u + 0x18);
    coop_rd(u + 0x10, &n, 4);
    for (int32_t i = 0; es && i < n && i < 16; i++) {
        uint64_t e = es + (uint64_t)i * 0x18, body = coop_rd_ptr(e + 8);
        if (!body) continue;
        if (in) coop_guest_call(c, MOD_MAIN_BASE + 0xaa5494, body, e, 0, 0);
        else coop_guest_call(c, MOD_MAIN_BASE + 0x852ba4, body, e, 0, 0);
    }
}
static int bur_tg_put(Cpu *c, uint64_t tg, int on) {   // its Tg sensor; 1 changed
    uint16_t w = 0;
    if (!coop_rd(tg + 0x26, &w, 2) || (w & 1) == !on) return 0;
    uint16_t nw = (uint16_t)(on ? w & ~1 : w | 1);
    memcpy((void *)(uintptr_t)(tg + 0x26), &nw, 2);
    if (on ? !nw : !w) coop_guest_call(c, MOD_MAIN_BASE + (on ? 0x4f2384 : 0x4e0edc), tg, 0, 0, 0);
    return 1;
}
static int bur_at_put(Cpu *c, uint64_t at, int valid) {   // its lock-on; 1 changed
    uint32_t w = 0;
    if (!coop_rd(at + 0x20, &w, 4) || (int)(w & 1) == !valid) return 0;
    uint32_t nw = valid ? w & ~1u : w | 1;
    memcpy((void *)(uintptr_t)(at + 0x20), &nw, 4);
    if (valid && !nw) coop_guest_call(c, MOD_MAIN_BASE + 0xa657b4, at, 0, 0, 0);
    if (!valid && !w) {   // (as the node: each record's +0x20 bit 0 cleared)
        uint32_t n = 0;
        uint64_t rs = coop_rd_ptr(at + 0xa0);
        coop_rd(at + 0x98, &n, 4);
        for (uint32_t i = 0; rs && i < n && i < 64; i++) {
            uint16_t h = 0;
            uint64_t r = rs + (uint64_t)i * 0x88 + 0x20;
            if (coop_rd(r, &h, 2)) h = (uint16_t)(h & ~1), memcpy((void *)(uintptr_t)r, &h, 2);
        }
    }
    return 1;
}
static uint8_t bur_read(Cpu *c, uint64_t actor, EnCell *m, const char *name) {   // (the owner) 0x80 | Tgt in | Tg on << 1 | lock-on valid << 2, 0 none found
    if (!bur_kind(name)) return 0;
    uint64_t t = en_comps(actor), tg = t ? coop_rd_ptr(t + 0x428) : 0, at = t ? coop_rd_ptr(t + 0x130) : 0;
    int in = bur_tgt_in(bur_unit(c, actor, m, 0));
    uint16_t tw = 0;
    uint32_t aw = 0;
    int tg_ok = tg && coop_rd(tg + 0x26, &tw, 2), at_ok = at && coop_rd(at + 0x20, &aw, 4);
    if (in < 0 && !tg_ok && !at_ok) return 0;
    int tgt_in = in != 0 || !at_ok || !(aw & 1);
    return (uint8_t)(0x80 | tgt_in | (tg_ok ? !(tw & 1) : 1) << 1 | (at_ok ? !(aw & 1) : 1) << 2);
}
static void bur_write(Cpu *c, uint64_t actor, EnCell *m, const char *name) {   // (the copy, its pre-calc)
    uint8_t want = m->show_bur;
    if (!bur_kind(name) || (!(want & 0x80) && !m->bur_seed)) return;
    uint32_t fr = coop_sess_frame_no();
    uint64_t t = en_comps(actor), u = bur_unit(c, actor, m, 0), tg = t ? coop_rd_ptr(t + 0x428) : 0, at = t ? coop_rd_ptr(t + 0x130) : 0;
    int in = bur_tgt_in(u);
    if (m->bur_seed) {   // (this game ran it until now: what its own AI left off is this code's to put back, as its new owner states)
        uint16_t tw = 0;
        uint32_t aw = 0;
        m->bur_seed = 0;
        if (tg && coop_rd(tg + 0x26, &tw, 2) && (tw & 1)) m->bur_set |= 2;
        if (at && coop_rd(at + 0x20, &aw, 4) && (aw & 1)) m->bur_set |= in == 0 ? 5 : 4;
    }
    if (!(want & 0x80) || fr - m->bur_frame < 3) return;
    const char *what = NULL;
    if (in >= 0 && ((!(want & 1) && in) || ((want & 1) && !in && (m->bur_set & 1)))) {   // its Tgt bodies out, or back in
        u = bur_unit(c, actor, m, 1);
        if (u) bur_tgt_put(c, u, want & 1);
        if (want & 1) m->bur_set &= (uint8_t)~1, what = "its Tgt sensor back in the world";
        else m->bur_set |= 1, what = "its Tgt sensor out of the world";
    } else if (tg && !(want & 2) && bur_tg_put(c, tg, 0)) m->bur_set |= 2, what = "its Tg sensor off";
    else if (tg && (want & 2) && (m->bur_set & 2)) what = bur_tg_put(c, tg, 1) ? "its Tg sensor back on" : NULL, m->bur_set &= (uint8_t)~2;
    else if (at && !(want & 4) && bur_at_put(c, at, 0)) m->bur_set |= 4, what = "its lock-on invalid";
    else if (at && (want & 4) && (m->bur_set & 4)) what = bur_at_put(c, at, 1) ? "its lock-on valid again" : NULL, m->bur_set &= (uint8_t)~4;
    if (!what) return;
    m->bur_frame = fr;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: buried: the copy %s %llx: %s, as its owner's (stated %02x)", name, (unsigned long long)actor, what, want);
}
static void bur_release(Cpu *c, uint64_t actor, EnCell *m) {   // (a copy no longer: what this code switched off is put back, all at once)
    uint8_t set = m->bur_actor == actor ? m->bur_set : 0;
    m->bur_set = m->bur_seed = 0;
    if (!set) return;
    uint64_t t = en_comps(actor), tg = t ? coop_rd_ptr(t + 0x428) : 0, at = t ? coop_rd_ptr(t + 0x130) : 0;
    if (set & 1) { uint64_t u = bur_unit(c, actor, m, 1); if (u) bur_tgt_put(c, u, 1); }   // (asked whatever its bodies read: a removal may be pending)
    if ((set & 2) && tg) bur_tg_put(c, tg, 1);
    if ((set & 4) && at) bur_at_put(c, at, 1);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: buried: %llx is a copy no longer: put back what was off on it as its owner's (%x: 1 Tgt, 2 Tg, 4 lock-on)", (unsigned long long)actor, set);
}
// ---- A captain's device (research enemy/gaps R62 Constructs 3) ---------------------------------------------------------
// A captain construct switches the Zonai device fused to its weapon (a flamethrower, a fan) by its nodes
// OneShotSendMessageSpecialPartsControlOn/Off, which post the device's on and off messages (0x6b510000 / 0x6b510001)
// [read: R62]; a copy runs no node, so the device fused to the copy's weapon stayed as it was.
// The owner states its device's on state, the device's own blackboard bool SpecialParts_IsOn (coop_ctn.c part_on), in
// EnState.devon (0x80 | on; 0 no device); the copy's game, when its own device differs, sends that device the same
// message the builds' devices are switched with (coop_ctn.c dev_msg), at most once in 15 frames. The device is the
// attachment of the weapon in slot 0, a Zonai device (SpObj_*: a fused rock has no on or off). The message goes as the
// captain's own node sends it (research enemy/gaps R66): from the copy enemy's queue, to the id word of its weapon's
// attachment link [D+0x10]; sent as the builds' devices are (from the device's queue to [D+0x380], another word: 0x3b7
// against 0x15b8 for one flamethrower [seen]) none took. ON by default: in the repro
// at the Chuchu place (build/survey-cap5) the copy's fused flamethrower followed its owner's off, off, on, off, off at
// the first try each; the first on, 3 s after its fuse, took none of three. At most 6 tries per change, then none.
static uint64_t slot0_device(uint64_t actor) {   // the attachment of the weapon in slot 0, 0 none
    uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230), ref = eu ? coop_rd_ptr(eu + 0x20 + 8) : 0, w = ref ? coop_rd_ptr(ref + 0x40) : 0;
    uint64_t wc = w ? coop_rd_ptr(en_comps(w) + 0x208) : 0, aref = wc ? coop_rd_ptr(wc + 0xb0 + 8) : 0, d = aref ? coop_rd_ptr(aref + 0x40) : 0;
    char dn[48] = "";
    return d && !strncmp(coop_actor_name(d, dn, sizeof dn), "SpObj_", 6) ? d : 0;   // (a Zonai device: a fused rock has no on or off)
}
int coop_ctn_dev_on(uint64_t a);   // coop_ctn.c
void coop_ctn_dev_switch_from(Cpu *c, uint64_t holder, uint64_t d, int on, char *why, size_t n);
// ---- The Seized Construct's devices (docs/coop/boss-fights.md gap 4), and Kohga's golem's, built the same --------------
// Its arms are weapons in five equipment slots (0, 1, 5, 4, 6), and ExecuteDungeonBossZonauScrabildCreate (main+0x22b4abc)
// fits them with its ActorHolder's children [read]: it takes the slot name's first free entry (main+0x1b1171c(holder,
// &name)), wakes it at that weapon's place (the entry's vtable +0x18 (entry, &block, body)) and asks its attachment to fit
// itself (main+0x1b74824(equipment user, [child+0x380], slot), message 0x75e9000e); the child's own update does the rest,
// as for a captain's. OneShotEquipmentUserRequestDetachWait takes one off (main+0x4f5b50(equipment user, &1, slot, 1)), and
// ...RequestActivateWait / ...ResetActivateWaitRequest fire it (main+0x1b6f608(equipment user, &1 or &0, slot): the slot's
// byte eu+0x570 + slot * 0x100 + 0xf5) [read]. A copy runs none of them. Its arms were let go of and made again with the
// device by name, twice at most (the attachment rule of the equipment follow), and nothing fired. So its owner's word,
// which device each slot has (EnState.att) and which slots are fired (EnState.devon, 0x80 | a bit for each of the five),
// is carried out on the copy by those calls, with its own holder's children.
static const uint8_t bg_slot[5] = {0, 1, 5, 4, 6};
static int boss_gear(const char *name) { return !strncmp(name, "Enemy_DungeonBoss_Zonau", 23) || !strncmp(name, "Enemy_Kohga_Golem", 17); }
static uint64_t bg_link(uint64_t link) {   // an ActorLink's actor, alive (as link_actor, below)
    uint64_t ref = link ? coop_rd_ptr(link + 8) : 0;
    uint32_t id = ~0u, rid = 0;
    return ref && coop_rd(link + 0x10, &id, 4) && id != ~0u && coop_rd(ref + 0x48, &rid, 4) && rid == id ? coop_rd_ptr(ref + 0x40) : 0;
}
static uint8_t boss_gear_read(uint64_t actor) {   // (the owner)
    uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230);
    uint8_t out = 0x80, b = 0;
    if (!eu) return 0;
    for (int i = 0; i < 5; i++) if (coop_rd(eu + 0x570 + bg_slot[i] * 0x100ull + 0xf5, &b, 1) && b) out |= (uint8_t)(1 << i);
    return out;
}
static void boss_gear_write(Cpu *c, uint64_t actor, EnCell *m, const char *name) {   // (the copy, its pre-calc)
    static struct { _Atomic uint64_t actor; _Atomic uint32_t seen; uint32_t want[5], frame[5]; uint8_t tries[5]; } st[8];
    static const struct { const char *dev, *slot; } kinds[] = {{"SpObj_Cannon_A_01", "Cannon"}, {"SpObj_ElectricBoxGenerator", "ElectricRod"},
                                                              {"SpObj_Rocket_A_01", "Rocket"}, {"SpObj_WindGenerator_A_01", "WindGenerator"}};
    uint64_t t = en_comps(actor), eu = coop_rd_ptr(t + 0x230), holder = coop_rd_ptr(t + 0xc8);
    if (!(m->show_devon & 0x80) || !boss_gear(name) || !eu || !holder) return;
    uint32_t fr = coop_sess_frame_no();
    int x = -1;   // (its row: each copy's calc runs on its own thread, so a row is claimed; one unused for 10 s is free)
    for (int i = 0; i < 8 && x < 0; i++) if (atomic_load(&st[i].actor) == actor) x = i;
    for (int i = 0; i < 8 && x < 0; i++) {
        uint64_t was = atomic_load(&st[i].actor);
        if ((!was || fr - atomic_load(&st[i].seen) > 600) && atomic_compare_exchange_strong(&st[i].actor, &was, actor))
            x = i, memset(st[x].want, 0, sizeof st[x].want), memset(st[x].frame, 0, sizeof st[x].frame), memset(st[x].tries, 0, sizeof st[x].tries);
    }
    if (x < 0) return;
    atomic_store(&st[x].seen, fr);
    static __thread _Alignas(16) uint8_t arg[16], blk[0x50];
    static _Atomic int said;
    for (int i = 0; i < 5; i++) {
        uint64_t k = bg_slot[i], w = bg_link(eu + 0x20 + k * 0x18), wc = w ? coop_rd_ptr(en_comps(w) + 0x208) : 0;
        uint64_t d = wc ? bg_link(wc + 0xb0) : 0;
        uint32_t want = m->eq_att[k];
        char dn[48] = "";
        if (!wc) continue;
        if (want != st[x].want[i]) st[x].want[i] = want, st[x].tries[i] = 0;
        if (d) {   // fired as its owner's is
            uint8_t b = 0, on = m->show_devon >> i & 1;
            if (coop_rd(eu + 0x570 + k * 0x100 + 0xf5, &b, 1) && !b == !!on) arg[0] = on, coop_guest_call(c, MOD_MAIN_BASE + 0x1b6f608, eu, (uint64_t)(uintptr_t)arg, k, 0);
        }
        if (d ? want == fnv_str(coop_actor_name(d, dn, sizeof dn)) : !want) continue;
        if (st[x].tries[i] >= 5 || (st[x].tries[i] && fr - st[x].frame[i] < 40)) continue;
        if (d) {   // (another than its owner's, or none there)
            if (strncmp(dn, "SpObj_", 6)) continue;
            st[x].frame[i] = fr, st[x].tries[i]++, arg[0] = 1;
            coop_guest_call(c, MOD_MAIN_BASE + 0x4f5b50, eu, (uint64_t)(uintptr_t)arg, k, 1);
            if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: gear: the copy %s %llx's slot %d: its %s taken off, as its owner's (try %u)", name, (unsigned long long)actor, (int)k, dn, st[x].tries[i]);
            continue;
        }
        const char *slot = NULL;
        for (unsigned j = 0; j < sizeof kinds / sizeof *kinds; j++) if (fnv_str(kinds[j].dev) == want) slot = kinds[j].slot;
        if (!slot) continue;
        st[x].frame[i] = fr, st[x].tries[i]++;
        uint64_t ent = coop_guest_call(c, MOD_MAIN_BASE + 0x1b1171c, holder, (uint64_t)(uintptr_t)&slot, 0, 0), vt = ent ? coop_rd_ptr(ent) : 0, wk = vt ? coop_rd_ptr(vt + 0x18) : 0;
        float p[3];
        int woke = 0;
        uint64_t kid = 0;
        uint32_t box = 0;
        if (wk && coop_rd(w + COOP_ACTOR_POS, p, 12)) {
            memset(blk, 0, sizeof blk), memcpy(blk, p, 12), blk[0x48] = 1;   // (the place alone, as the node gives it)
            woke = coop_guest_call(c, wk, ent, (uint64_t)(uintptr_t)blk, actor, 0) & 1;
            kid = woke ? bg_link(ent + 0x28) : 0;
            if (kid && coop_rd(kid + 0x380, &box, 4)) coop_guest_call(c, MOD_MAIN_BASE + 0x1b74824, eu, box, k, 0);
        }
        if (atomic_fetch_add(&said, 1) < 60)
            rt_log("coop: en: gear: the copy %s %llx's slot %d: a %s asked of its holder for it, as its owner's has: %s (try %u)", name, (unsigned long long)actor, (int)k, slot,
                   kid ? "woken and told to fit itself" : woke ? "woken, its actor not found" : ent ? "refused" : "none free", st[x].tries[i]);
        return;   // (one a calc, as its message leaves from one place in the equipment user)
    }
}
static uint8_t devon_read(uint64_t actor, const char *name) {   // (the owner)
    if (boss_gear(name)) return boss_gear_read(actor);
    if (strncmp(name, "Enemy_Zonau_Golem", 17)) return 0;
    uint64_t d = slot0_device(actor);
    return d ? (uint8_t)(0x80 | (coop_ctn_dev_on(d) ? 1 : 0)) : 0;
}
static void devon_write(Cpu *c, uint64_t actor, EnCell *m, const char *name) {   // (the copy, its pre-calc)
    uint8_t want = m->show_devon;
    {   // Test (TOTK_COOP_EN_TEST_DEVON=<s>): from that long after the first copy's write, each copy's fused device is
        // asked on as if its owner had stated it so: whether the message takes on a fused device, without waiting for a
        // captain to use its own.
        static int at = -1;
        static uint64_t t0;
        if (at < 0) { const char *v = cfg_get("TOTK_COOP_EN_TEST_DEVON"); at = v ? atoi(v) : 0; }
        if (at && !t0) t0 = plat_now_ns();
        if (at && plat_now_ns() - t0 >= (uint64_t)at * 1000000000ull) want = 0x81;
    }
    if (!(want & 0x80) || strncmp(name, "Enemy_Zonau_Golem", 17)) return;
    uint64_t d = slot0_device(actor);
    uint32_t fr = coop_sess_frame_no();
    if (want != m->devon_want) m->devon_want = want, m->devon_tries = 0;
    if (d && coop_ctn_dev_on(d) == (want & 1) && m->devon_tries && m->devon_tries <= 6) {   // (it took: said once)
        static _Atomic int said_ok;
        if (atomic_fetch_add(&said_ok, 1) < 60) rt_log("coop: en: device: the copy %llx's device is %s now, as its owner's, after %u tries", (unsigned long long)actor, want & 1 ? "on" : "off", m->devon_tries);
        m->devon_tries = 7;
    }
    if (!d || coop_ctn_dev_on(d) == (want & 1) || fr - m->devon_frame < 15 || m->devon_tries >= 6) return;
    m->devon_frame = fr, m->devon_tries++;
    char why[200] = "";
    coop_ctn_dev_switch_from(c, actor, d, want & 1, why, sizeof why);   // (as the captain's own node sends it: research R66)
    static _Atomic int said;
    char dn[48];
    if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: device: the copy %llx's %s %llx asked %s, as its owner's (try %u; %s)", (unsigned long long)actor, coop_actor_name(d, dn, sizeof dn), (unsigned long long)d, want & 1 ? "on" : "off", m->devon_tries, why);
}
static void mat_write(Cpu *c, uint64_t actor, EnCell *m, const char *name) {
    uint8_t want = m->show_mat;
    const char *const *k = (want & 0x80) ? mat_kind(name) : NULL;
    if (!k || !mat_look(c, actor, m, k)) return;
    int wide = mat_wide(k);
    for (int i = 0; i < (wide ? MAT_N : 4) && k[i]; i++) {
        if (m->mat_idx[i] < 0 || (!wide && i && !(want >> (3 + i) & 1))) continue;   // (one its owner did not find: left as it is)
        int is = mat_bit(m->mat_unit, m->mat_idx[i]), w = want >> i & 1;
        if (is < 0 || is == w) continue;
        uint64_t set = coop_rd_ptr(coop_rd_ptr(m->mat_unit) + 0x1c8);   // (the unit's own setter, as the node calls it)
        if (!set) continue;
        coop_guest_call(c, set, m->mat_unit, (uint64_t)(uint32_t)m->mat_idx[i], (uint64_t)w, 0);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: part materials: the copy %s %llx's %s %s, as its owner's", name, (unsigned long long)actor, k[i], w ? "shown" : "hidden");
    }
}
// ---- A Stal head (PLAN.md "Stal heads and a Stal body's collapse" 1; research enemy/moves parts-and-rain.md 1) -----------
// Each game has its own head from the body's load, asleep in the body's BoneHead holder slot. The owner's separation
// wakes it (OneShotActorHolderTryCancelSleepActor: main+0x24f39b8 calls main+0x1b11a5c(holder, &key, &block), the block
// the head's place +0, a 3x3 rotation +0xc, a velocity +0x30, a parameter block +0x40 or 0, and the byte 7 at +0x48)
// and its carry back puts it to sleep (main+0x55251c(head, 0)) [read]. A copy runs neither node, and its head, asleep,
// runs no calc, so the enemy sync never bound it to its owner's head: in the survey's gate a head knocked off in one game
// was in that game only, 52 s ("has no actor here: made again here", which made nothing: the spawn sync counted the
// sleeping head as there) [seen]. So the copy body follows its owner's body: with the head stated off (its Mt_Head,
// mat_write above) while its owner's head lives, this game's own head is woken by the same call, at this body's place,
// and is then bound as the copy of its owner's head by its key; with the head stated on again, a copy head awake is put
// back to sleep. The wake does not drop the slot's link, so the head stays the body's. A Stalnox's eye is its head
// (mat_stalnox): its Mt_Eye and its slot Eye.
static void stal_head_follow(Cpu *c, uint64_t body, EnCell *m, const char *name) {
    const char *const *kind = (m->show_mat & 0x80) ? mat_kind(name) : NULL;
    if (kind != mat_stal && kind != mat_stalnox) return;
    // (a Stal's head in its holder slot BoneHead, a Stalnox's eye in its slot Eye: mat_stalnox)
    const char *slot = kind == mat_stalnox ? "Eye" : "BoneHead";
    uint64_t coop_enemy_rel_holder_child(uint64_t parent, const char *kname, uint32_t *key);   // coop_enemy_rel.c
    int coop_enemy_rt_shown_elsewhere(uint32_t key);                                         // coop_enemy.c
    uint32_t key = 0;
    uint64_t head = coop_enemy_rel_holder_child(body, slot, &key);
    int32_t st = 0;
    static uint8_t said[4096];   // (per cell: why a head off in its owner's game was not woken here, said once)
    uint8_t *sd = &said[(m - en_map) & 4095];
    if (!head || !key || !coop_rd(head + COOP_ACTOR_STATE, &st, 4)) {
        if (!(m->show_mat & 1) && !(*sd & 1)) *sd |= 1, rt_log("coop: en: stal head: the copy %s %llx's head is off in its owner's game; this game's own head is not found in its %s slot", name, (unsigned long long)body, slot);
        return;
    }
    // (asleep: the holder's own test of a slot's actor takes state 6 or 3, main+0x1b129f0; research parts-and-rain.md 1)
    int asleep = st == 6 || st == 3;
    static uint32_t tried[4096];   // (per cell, its own pre-calc thread: the frame of the last call, so a refused one is not made every frame)
    uint32_t fr = coop_sess_frame_no(), *t = &tried[(m - en_map) & 4095];
    if (*t && fr - *t < 60) return;
    char hn[48];
    if (!(m->show_mat & 1) && asleep) {
        int kept = coop_enemy_rt_shown_elsewhere(key);
        if (kept != 1) {   // (its owner's head is shown: a live or dying entry another game runs; 2, the lock busy, waits)
            if (!kept && !(*sd & 2)) *sd |= 2, rt_log("coop: en: stal head: the copy %s %llx's head is off in its owner's game; no live or dying entry of its head %08x run by another game: not woken", name, (unsigned long long)body, key);
            return;
        }
        uint64_t holder = coop_rd_ptr(en_comps(body) + 0xc8);
        float p[3];
        if (!holder || !coop_rd(body + COOP_ACTOR_POS, p, 12)) return;
        static __thread const char *kp;
        static __thread _Alignas(16) uint8_t blk[0x50];
        kp = slot;
        memset(blk, 0, sizeof blk);
        p[1] += 1.0f;   // (about where a body's head stands; its owner's place comes with the first state it is shown)
        memcpy(blk, p, 12);
        float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        memcpy(blk + 0xc, rot, 36);
        blk[0x48] = 7;
        *t = fr;
        uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + 0x1b11a5c, holder, (uint64_t)(uintptr_t)&kp, (uint64_t)(uintptr_t)blk, 0);
        // (refused: which step. The wake finds the slot's first entry whose own test, its vtable +0x10, takes it as asleep
        // (main+0x1b1171c), then asks that entry to wake, its vtable +0x18 [read]. Game A refused one head 677 times in
        // build/moves-b10-Bokoblin_Bone_D, a line each, with neither step named. The entry's wake (main+0x1b12a84, the
        // holder entry vtable at main+0x366bb40) takes only an actor in state 6 or 3 and then calls main+0x9d5414(actor,
        // 1, block), which refuses when actor+0x28 has bit 17 set, its state is outside 1 to 6, or, asleep (state 6),
        // when reason 0 is not among its reasons or another reason stays [read]. So the whole word is logged: reasons
        // bits 0 to 10, bit 17, and the pending sleep and wake flags 0x80000 and 0x100000 that main+0x55251c and
        // main+0x9d5414 set. In b10 the refusals began 5 lines after part_sleep_follow put that copy head to sleep while
        // its body showed it off, the rule fight its "left awake" case has ended since 65afd7e58)
        static _Atomic uint32_t n_ref, n_ref_none;
        const char *why = "woken";
        uint32_t sm = 0;
        if (!r) {
            uint64_t ent = coop_guest_call(c, MOD_MAIN_BASE + 0x1b1171c, holder, (uint64_t)(uintptr_t)&kp, 0, 0);
            coop_rd(head + 0x28, &sm, 4);
            why = ent ? "refused by the slot's entry's wake (its +0x18)" : "refused: no entry of the slot takes itself as asleep (their +0x10)";
            if (!ent) atomic_fetch_add(&n_ref_none, 1);
        }
        uint32_t nr = r ? 0 : atomic_fetch_add(&n_ref, 1);
        if (r || nr < 10 || !((nr + 1) % 100))
            rt_log("coop: en: stal head: the copy %s %llx's head is off in its owner's game: wakes this game's own head %s %llx (%08x, state %d, sleep word %08x): %s (refusals %u, %u of them no sleeping entry)", name,
                   (unsigned long long)body, coop_actor_name(head, hn, sizeof hn), (unsigned long long)head, key, (int)st, sm, why, r ? atomic_load(&n_ref) : nr + 1, atomic_load(&n_ref_none));
    } else if (!(m->show_mat & 1) && !asleep && !(*sd & 4)) {
        *sd |= 4;
        rt_log("coop: en: stal head: the copy %s %llx's head is off in its owner's game; this game's own head %llx is awake already (state %d)", name, (unsigned long long)body, (unsigned long long)head, st);
    } else if ((m->show_mat & 1) && !asleep && st >= 2 && st <= 5) {
        EnCell *hm = en_cell_of(head);
        if (!hm || atomic_load(&hm->state) != EM_COPY) return;   // (a head this game runs carries itself back)
        *t = fr;
        coop_guest_call(c, MOD_MAIN_BASE + 0x55251c, head, 0, 0, 0);
        rt_log("coop: en: stal head: the copy %s %llx's head is on in its owner's game: puts this game's own head %s %llx back to sleep", name,
               (unsigned long long)body, coop_actor_name(head, hn, sizeof hn), (unsigned long long)head);
    }
}

// ---- A holder child its owner's AI woke: a Keese swarm's first fallen bodies, a Wizzrobe's summons ----------------------
// (the lead, 2026-11-22, PLAN.md "A swarm's member deaths"; 2026-11-26, a Wizzrobe's summons in one game only)
// An enemy's ActorHolder makes its children asleep, in every game, keyed alike by their relation: a Keese swarm's ten
// Keese_Cadaver bodies with itself, a Wizzrobe's Keese and Chuchu at its holder create (OneShotActorHolderTryRequest-
// CreateActor, facts/enemies.md "The ActorHolder component"), each game's own [seen: build/night-moves/Wizzrobe, the
// Keese made in state 3 in both games, "mk" rows, rel key 15810009 in both]. The owner's nodes wake them, a swarm's kill
// nodes its bodies as its first fallen, a Wizzrobe's summon its Keese or Chuchu: the holder's wake main+0x1b11a5c(holder,
// &slot name, &block) wakes the slot's first sleeping child in index order (main+0x1b1171c tries each entry's +0x10)
// [read: Ghidra]. A copy's nodes do not run, so its own children slept while its owner's fell or flew ("missing: in A
// only", build/survey-flock2; a summoned Keese in A only 72 s, its copy in B in state 3 all that time, and a Chuchu in B
// only 23 s, build/night-moves/Wizzrobe and beh-night-wizzrobe-summon). So, as a Stal head (stal_head_follow), a copy
// wakes its own child of a key whose owner's child runs live in another game (a live entry of that key, not a dying
// one), by the same wake, at its owner's child's place; the copy's child is then bound as the copy of its owner's by
// its key, and placed by its owner's state, and put back to sleep as its owner's sleeps (part_sleep_follow). Any holder slot but a Stal's
// BoneHead and a Stalnox's Eye, which stal_head_follow wakes by its body's material, and "WeakPoint", a Talus's or a
// Molduga's weak point, which is no holder slot. So today a Wizzrobe's Keese and Chuchu, and a Keese swarm's
// Keese_AllDays members besides its bodies [seen: the "en: rel:" lines of the saved runs; an Evermean's Real is its
// Dummy's, which the enemy sync does not run]. Only a Keese's or a Chuchu's kind (Enemy_Keese*, Enemy_Chuchu*), the
// kinds a summoner or a swarm holds, so no other part a holder may hold is woken by this (the lead's review). The wake is
// asked of that child's own entry, its vtable +0x18 (entry, block, parent), the call the holder's wake makes on the slot's
// first sleeping entry (main+0x1b11a5c) [read: Ghidra]: the holder's wake itself took index 0 whatever the owner's woke,
// a false summon where a slot holds several (the lead's review). And only while its owner's latest state says its child
// is awake, read off the entry (coop_enemy.c coop_enemy_rt_awake_elsewhere): a child asleep here has no cell to carry
// that state until it wakes; that state no more than 0.5 s old, and an entry its owner has not stated yet waited for
// 2 s on the entry itself and then woken (coop_enemy_rt_awake_elsewhere). Later children, made new into a slot while the first still live, carry a key of their
// own and come by the spawn sync (coop_enemy_rel.c rel_put).
static void holder_kid_follow(Cpu *c, uint64_t body, EnCell *m, const char *name) {
    static uint32_t tried[4096];
    uint32_t fr = coop_sess_frame_no(), *t = &tried[(m - en_map) & 4095];
    if (*t && fr - *t < 30) return;
    int coop_enemy_rel_holder_children(uint64_t parent, const char *kname, uint64_t *out, uint32_t *keys, uint32_t *idx, char (*kn)[32], int max);   // coop_enemy_rel.c
    int coop_enemy_rt_awake_elsewhere(uint32_t key);   // coop_enemy.c
    uint64_t coop_enemy_rel_holder_entry(uint64_t parent, const char *kname, uint32_t idx, uint64_t child);   // coop_enemy_rel.c
    uint64_t ch[16];
    uint32_t keys[16], ix[16];
    char kn[16][32];
    int n = coop_enemy_rel_holder_children(body, NULL, ch, keys, ix, kn, 16);
    for (int i = 0; i < n; i++) {
        int32_t st = 0;
        // (stal_head_follow's; and a Talus's or Molduga's weak point, keyed under "WeakPoint" from its WeakPointUser, no holder slot)
        if (!strcmp(kn[i], "BoneHead") || !strcmp(kn[i], "Eye") || !strcmp(kn[i], "WeakPoint")) continue;
        char cn[48];
        coop_actor_name(ch[i], cn, sizeof cn);
        if (strncmp(cn, "Enemy_Keese", 11) && strncmp(cn, "Enemy_Chuchu", 12)) continue;   // (a summon's or a swarm's kind only: above)
        // (its owner's child live and stated awake: one stated asleep would be put back to sleep here by part_sleep_follow,
        // a wake and a sleep each second)
        if (!coop_rd(ch[i] + COOP_ACTOR_STATE, &st, 4) || (st != 6 && st != 3)) continue;
        if (coop_enemy_rt_awake_elsewhere(keys[i]) != 1) continue;
        uint64_t ent = coop_enemy_rel_holder_entry(body, kn[i], ix[i], ch[i]), vt = ent ? coop_rd_ptr(ent) : 0, wk = vt ? coop_rd_ptr(vt + 0x18) : 0;
        uint64_t holder = coop_rd_ptr(en_comps(body) + 0xc8), hp = holder ? coop_rd_ptr(holder + 0x18) : 0;   // (the holder's parent, as its own wake passes it)
        float p[3];
        if (!wk || !hp || !coop_rd(body + COOP_ACTOR_POS, p, 12)) continue;
        // (woken where its owner's body is stated, not at the swarm: the game's own wake puts it where the block says, and
        // at the copy swarm's place two of three bodies lay 9 and 13 m from their owners', build/survey-swarm5)
        int coop_enemy_rt_place(uint32_t key, float out[3]);   // coop_enemy.c
        int at_owner = coop_enemy_rt_place(keys[i], p);
        static __thread _Alignas(16) uint8_t blk[0x50];
        memset(blk, 0, sizeof blk);
        memcpy(blk, p, 12);
        float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        memcpy(blk + 0xc, rot, 36);
        blk[0x48] = 7;
        *t = fr;
        uint64_t x[31], sp = c->sp, pc = c->pc;
        memcpy(x, c->x, sizeof x);
        uint64_t r = coop_guest_call(c, wk, ent, (uint64_t)(uintptr_t)blk, hp, 0) & 1;
        memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
        int32_t st2 = 0;
        coop_rd(ch[i] + COOP_ACTOR_STATE, &st2, 4);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 40)
            rt_log("coop: en: holder wake: the copy %s %llx's child %08x (slot %s, index %u) runs in its owner's game: this game's own woken %s %.1f %.1f %.1f: %s, and that child is %s now (state %d)",
                   name, (unsigned long long)body, keys[i], kn[i], ix[i], at_owner ? "at its owner's place" : "at its parent (its owner's place not known)", p[0], p[1], p[2],
                   r ? "yes" : "refused", st2 == 6 || st2 == 3 ? "still asleep" : "awake", (int)st2);
        return;   // (one a pass: the next in 30 frames)
    }
}
// ---- A thrown part back to sleep as its owner's goes (the tester's Stalnox play, 2026-11-22) ---------------------------
// A Stalnox's bones (Enemy_Giant_Bone_Rib, _Chin, _Arm_L) are its Shooter's reserve children: woken at its prepare,
// thrown, and asleep again a few seconds after landing, as a Talus's arm is [seen: the owner's records, state 4 to 6
// about 5 s after the throw]. The copy's part, woken by the replayed prepare, lay on the ground awake 8 to 20 s longer
// (the checker's part-place on that play's records: a Rib 25 s, a Chin 8 s), since nothing stated its owner's sleep
// and its own landing does not run as its owner's. So the owner states whether its actor sleeps (EnState.slp), and a
// copy that is a child of an enemy by the relation (coop_enemy_rel.c) is put to sleep by the same call a Stal head's
// carry back makes (main+0x55251c(actor, 0)) when its owner's is asleep and it is awake. Its wake stays the replayed
// prepare's, or for a head or the Stalnox's eye stal_head_follow's. Once a second at most per cell.
// The reason it sleeps for is its waker's: an actor's sleep is a mask of reasons (bits 0 to 10 of actor+0x28), the sleep
// call main+0x55251c(actor, k) sets bit k, the wake main+0x9d5414(actor, mask) clears the bits given and wakes it only
// once none is left [read]. A Shooter's prepare wakes its record's projectile for reason 5 alone (main+0x1bf9af8 ->
// main+0x2ba758(actor, pose, 5)) and is refused while any other bit stays [read], so a reserve is put to sleep for reason
// 5, as its owner's Shooter leaves its own (its prepare would be refused there too otherwise), and a holder's child for
// reason 0, as the carry back does. The first form gave every part reason 0: a Rib's copy put to sleep so was never woken
// again by its next replayed prepare (answered 0), the copy's game asked its Shooter for another (main+0x1bfd6a8) and
// made a fourth Rib its owner never had, and the owner's next throws flew in its game only (survey-builder's
// build/moves-b7-Giant_Bone: Ribs a8a1a775 and f8cde686 at 32480 and 32490 asleep in game B, Rib 48fa2597 made in B).
// A part this game has just woken is left awake for PART_WOKE_GRACE frames: the replayed prepare wakes it as its owner's
// did, but the owner's state that comes with it can still be the one from before that prepare (the state's delay is 50 to
// 90 ms), and it said asleep. In build/moves-r2 (Golem_D, the re-tour) a Talus's thrown arms were woken by the copy's
// replayed prepare at 88943.7 and put back to sleep in the same moment ("awake while its owner's sleeps: put to sleep
// (reason 5)"); part_wake_follow's wake a second later found another reason holding them, and the replayed throw at
// 88945.1 was made on sleeping arms, so game A showed no arm thrown while game B's flew (the arms 3 to 20 m apart while
// one slept, then asleep 17 m apart). Counted ("just woken here").
// What tells the wake is the part's own state as this game sees it, not when its calc runs: a sleeping actor has no calc,
// so the part cannot see itself asleep, and its parent's pre-calc does (part_wake_follow walks its Shooter's records each
// frame it runs and reads each record's projectile's state), stamping part_asleep_at[cell] with the frame while it reads
// it asleep (state 3 or 6). A part read asleep within PART_WOKE_GRACE frames was just woken: the last stamp is from the
// frame of its wake or the one before, wherever in the frame the replayed prepare wakes it, and its first calc follows
// its parent's (its update dependency, research enemy/moves Talus-arms.md section 4). A first try took a wake as
// the first calc after a gap of more than 4 frames, which a part calced less often (a throttled far actor, a slow frame,
// a game in its menu while the frame number runs on) would have read at every call and never slept (the lead's review).
// Any wake here is given the grace, whatever woke the part (the replayed prepare, part_wake_follow's own wake, or another
// of this game's): a part read asleep and then awake within PART_WOKE_GRACE frames is not put to sleep in that time.
// Only a copy's part whose parent is a copy here is stamped: part_wake_follow runs in en_copy_precalc's copy branch, and
// reads the records of that parent's Shooter alone; a part of another parent is never given the grace.
// Threads: both run at an actor's calc entry on that actor's own thread (coop_enemy.c coop_enemy_calc, main+0x41bb20):
// the stamp on the parent's, the test on the part's, which can be two threads at once. The stamp is a frame and an actor,
// two atomics: the writer clears the frame before it writes another actor to the cell, and the reader reads the frame,
// the actor, then the frame again and takes the stamp only when both frames are the same and not 0, so a cell taken
// over by another actor is never read with the frame of the one before (the lead's review). tried[] below is the part's
// own cell's, written by its calc alone.
#define PART_WOKE_GRACE 60
static _Atomic uint32_t n_part_grace;
static _Atomic uint32_t part_asleep_at[4096];
static _Atomic uint64_t part_asleep_actor[4096];
static void part_sleep_follow(Cpu *c, uint64_t actor, EnCell *m, const char *name) {
    int cell = (int)(m - en_map) & 4095;
    uint32_t fr = coop_sess_frame_no();
    if ((m->show_slp & 0x81) != 0x81) return;
    int coop_enemy_rel_parent(uint64_t child, uint64_t *pa, uint32_t *pb);   // coop_enemy_rel.c
    uint64_t pa = 0;
    uint32_t pb = 0;
    int32_t st = 0;
    if (!coop_rd(actor + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 5 || !coop_enemy_rel_parent(actor, &pa, &pb)) return;
    uint32_t sa = atomic_load(&part_asleep_at[cell]);   // (the frame, the actor, the frame again: above)
    uint64_t sw = atomic_load(&part_asleep_actor[cell]);
    if (sa && atomic_load(&part_asleep_at[cell]) == sa && sw == actor && fr - sa < PART_WOKE_GRACE) {   // (just woken here: above)
        uint32_t k = atomic_fetch_add(&n_part_grace, 1);
        if (k < 20 || !((k + 1) % 200)) rt_log("coop: en: part: the copy %s %llx was read asleep here %u frames ago and is awake while its owner's state says asleep: left awake for now, as that state may be from before its owner's own wake (%u so far)", name, (unsigned long long)actor, fr - sa, k + 1);
        return;
    }
    static uint32_t tried[4096];
    uint32_t *t = &tried[cell];
    if (*t && fr - *t < 60) return;
    {   // A Stal's head or a Stalnox's eye follows its body's statement alone (stal_head_follow): while the body here is a
        // copy whose owner shows the head off, the head is left awake, whatever its own entry's owner states. The two
        // rules fought when the head's entry was run by the game that did not run its body: stal_head_follow woke the
        // copy head, this put it back to sleep a frame later because the other game's head slept, 64 wakes of one head in
        // game B (build/moves-b10-Bokoblin_Bone_D, the Stal and its horse changing owner 159 and 148 times).
        uint64_t coop_enemy_rel_holder_parent(uint64_t child, char *kn, size_t n);   // coop_enemy_rel.c
        char kn[32] = "";
        uint64_t body = coop_enemy_rel_holder_parent(actor, kn, sizeof kn);
        EnCell *bm = body && (!strcmp(kn, "BoneHead") || !strcmp(kn, "Eye")) ? en_cell_of(body) : NULL;
        char bn[48];
        // (only while stal_head_follow follows that body: its setting on and its kind one it follows, mat_stal or mat_stalnox)
        const char *const *bk = bm ? mat_kind(coop_actor_name(body, bn, sizeof bn)) : NULL;
        if (bm && (bk == mat_stal || bk == mat_stalnox) && atomic_load(&bm->state) == EM_COPY && (bm->show_mat & 0x81) == 0x80) {
            static _Atomic uint32_t n_left;
            uint32_t nl = atomic_fetch_add(&n_left, 1);
            if (nl < 10 || !((nl + 1) % 100)) rt_log("coop: en: part: the copy %s %llx is awake while its owner's sleeps, but its body %llx shows its %s off: left awake (%u so far)", name, (unsigned long long)actor, (unsigned long long)body, kn, nl + 1);
            *t = fr;
            return;
        }
    }
    *t = fr;
    int coop_enemy_rel_reserve(uint64_t child);   // coop_enemy_rel.c
    int why = coop_enemy_rel_reserve(actor) ? 5 : 0;
    coop_guest_call(c, MOD_MAIN_BASE + 0x55251c, actor, (uint64_t)why, 0, 0);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: part: the copy %s %llx is awake while its owner's sleeps: put to sleep (reason %d, %s)", name, (unsigned long long)actor, why, why ? "a Shooter's reserve" : "a holder's child");
}

// ---- A reserve part awake as its owner's is (the Mucktorok's shark, docs/coop/boss-fights.md gap 6) ------------------
// part_sleep_follow puts a copy's part to sleep as its owner's goes; its wake was left to the replayed prepare. A part
// its owner's game woke before this game had the copy, or by a call the shot replay does not carry, stays asleep here
// for good: survey-builder's move tour (build/moves-b13-DungeonBoss_Underground in the step2-refusals worktree) had the
// Mucktorok's Enemy_DungeonBoss_Zora_Bullet_Shark and _SharkFin awake (state 4) in the owner's game, held on its boss
// (0 m), and asleep (state 3) in the copy's game wherever they were left, 6 to 25 m from the boss, in every second game
// A was the copy, and 0 m apart again in the seconds both were awake; A's log has no prepare of them stated. A sleeping
// actor has no calc, so its own pre-calc cannot wake it: the boss copy's pre-calc, on its actor's thread, walks its
// Shooter's records ([comps+0x448]: slots of 0x38 at +0x20, count +0x2c, records of 0xf8 at +0x10, count +8; a record's
// projectile the link at +0x28), and a record's projectile that is a copy here whose owner states it awake (EnState slp
// 0x80) for a second while it sleeps here is woken by the game's wake for a Shooter reserve's reason, main+0x9d5414(actor,
// 1 << 5) (part_sleep_follow's notes), once a second at most. Then it is shown at its owner's place as any copy.
// Counted: woken, and still asleep after (another reason holds it).
static void part_wake_follow(Cpu *c, uint64_t boss) {
    uint64_t s = coop_rd_ptr(en_comps(boss) + 0x448), tab = s ? coop_rd_ptr(s + 0x20) : 0;
    int32_t n = 0;
    if (!tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 64) return;
    static uint32_t awake_since[4096], tried[4096];
    static _Atomic uint32_t n_woken, n_still;
    uint32_t fr = coop_sess_frame_no();
    for (int i = 0; i < n; i++) {
        uint64_t arr = coop_rd_ptr(tab + (uint64_t)i * 0x38 + 0x10);
        int32_t cnt = 0;
        if (!arr || !coop_rd(tab + (uint64_t)i * 0x38 + 8, &cnt, 4) || cnt <= 0 || cnt > 64) continue;
        for (int32_t j = 0; j < cnt; j++) {
            uint64_t ref = coop_rd_ptr(arr + (uint64_t)j * 0xf8 + 0x28), p = ref ? coop_rd_ptr(ref + 0x40) : 0;
            EnCell *pm = p > 0x10000 ? en_cell_of(p) : NULL;
            if (!pm || atomic_load_explicit(&pm->state, memory_order_relaxed) != EM_COPY) continue;
            int k = (int)(pm - en_map) & 4095;
            int32_t st = 0;
            int asleep = coop_rd(p + COOP_ACTOR_STATE, &st, 4) && (st == 3 || st == 6);
            if (asleep) {   // (read asleep this frame: part_sleep_follow's stamp)
                if (atomic_load(&part_asleep_actor[k]) != p) atomic_store(&part_asleep_at[k], 0), atomic_store(&part_asleep_actor[k], p);
                atomic_store(&part_asleep_at[k], fr ? fr : 1);   // (seq_cst throughout: the reader's order above holds)
            }
            if ((pm->show_slp & 0x81) != 0x80 || !asleep) { awake_since[k] = 0; continue; }
            if (!awake_since[k]) { awake_since[k] = fr; continue; }   // (its owner's awake while it sleeps here: for a second first)
            if (fr - awake_since[k] < 60 || (tried[k] && fr - tried[k] < 60)) continue;
            tried[k] = fr;
            coop_guest_call(c, MOD_MAIN_BASE + 0x9d5414, p, 1u << 5, 0, 0);
            int32_t st2 = 0;
            coop_rd(p + COOP_ACTOR_STATE, &st2, 4);
            int still = st2 == 3 || st2 == 6;
            uint32_t nn = atomic_fetch_add(still ? &n_still : &n_woken, 1);
            char pn[48], bn[48];
            if (nn < 20 || !((nn + 1) % 100))
                rt_log("coop: en: part: the copy %s %llx (record %d/%d of %s %llx's Shooter) asleep while its owner's is awake: woken (reason 5): %s (%u woken, %u still asleep so far)",
                       coop_actor_name(p, pn, sizeof pn), (unsigned long long)p, i, (int)j, coop_actor_name(boss, bn, sizeof bn), (unsigned long long)boss,
                       still ? "still asleep, another reason holds it" : "awake", atomic_load(&n_woken), atomic_load(&n_still));
        }
    }
}

// ---- Values its owner's AI sets, which a unit that only applies them reads (PLAN.md "The hand play's shared causes",
// cause A: the Molduga, research enemy/moves Molduga.md rounds 1 and 2). A Molduga's depth under the sand is a bone
// offset: its unit Sandworm.utility.nocalcskip (unit 7 of the brain's units, [[[BSA+0x1e0]+8]+0x38]) eases the actor
// blackboard's CurrentSandOffset toward TargetSandOffset (at TargetSandOffsetSpeed while SpeedUpdate) and its
// ExecutePhysicsBoneMatrixControl moves Skl_Root by it, and the same unit's ExecuteSandWormHeightField puts its sand
// collision behind it; its wake is the TerrainDeform component, which runs on a copy too, from TerrainUpdateType,
// IsValidTerrainDeformBasePos and TerrainDeformBasePos, which only its decision unit (utility, unit 6) writes [read].
// A copy ran none of its units (the runner main+0x50b404 and the node tick main+0x1920 are turned away for it), so it
// stood about 8 m higher, through the sand, and its wake and collision stayed where its game last put them [inferred].
// So the owner states those values (EnState.bbv: floats, bools and an int as they are, the wake's base place from the
// actor's root), the copy's game writes them into its copy's blackboard before its calc by the game's own setters
// (floats main+0xc3e260, bools main+0xb37cc0, vec3 main+0x2bda14, all (bb, index, &value); the int as a bare store
// minding its lock byte and bumping its change counter, as the game's sections hold them) [read], and lets that one unit
// run on the copy: its runner and its nodes' ticks, by the unit's controller, [unit+0x18], with "nocalcskip" in the
// unit's graph path at [unit+0x28] as the check [read; the path measured for a Bokoblin only]. Its decision unit stays
// turned away.
#define BBT_F32 0
#define BBT_BOOL 1
#define BBT_S32 2
#define BBT_VEC3 3   // (a place, stated from the actor's root)
#define BBT_STRIX 4  // (a string of a known list, stated as its index there: bk_keys' SharkASName)
typedef struct { uint32_t hash; uint8_t type; } BbKey;
typedef struct { const char *prefix; int unit; const char *unit_word; BbKey keys[8]; int nkeys; } BbKind;
static const BbKind bb_kinds[] = {
    {"Enemy_Sandworm", 7, "nocalcskip",
     {{0xb9dca720u, BBT_F32}, {0x8cb3cfe4u, BBT_F32}, {0x5ce9f5f1u, BBT_F32}, {0x8d5cacc4u, BBT_BOOL},   // CurrentSandOffset, TargetSandOffset, TargetSandOffsetSpeed, SpeedUpdate
      {0x8b010ee9u, BBT_S32}, {0xd5b6f3d3u, BBT_BOOL}, {0x2d501c36u, BBT_VEC3}}, 7},                    // TerrainUpdateType, IsValidTerrainDeformBasePos, TerrainDeformBasePos
};
static const BbKind *bb_kind(const char *n) {
    if (!n) return NULL;
    for (size_t i = 0; i < sizeof bb_kinds / sizeof *bb_kinds; i++) if (!strncmp(n, bb_kinds[i].prefix, strlen(bb_kinds[i].prefix))) return &bb_kinds[i];
    return NULL;
}
static uint32_t bb_sec(int t) { return t == BBT_F32 ? 0x120 : t == BBT_BOOL ? 0x198 : t == BBT_S32 ? 0xa8 : 0x210; }
static int bb_size(int t) { return t == BBT_BOOL ? 1 : t == BBT_VEC3 ? 12 : 4; }
static int bb_idx(uint64_t bb, uint32_t sec, uint32_t hash) {
    uint64_t tab = bb ? coop_rd_ptr(bb + sec + 0x30) : 0;
    int32_t size = 0, count = 0;
    if (!tab || !coop_rd(bb + sec + 0x3c, &size, 4) || !coop_rd(bb + sec, &count, 4) || size <= 0 || size > 4096) return -1;
    uint32_t at = hash % (uint32_t)size;
    for (int i = 0; i < size; i++, at = (at + 1) % (uint32_t)size) {
        struct { uint32_t hash; int32_t index; } e;
        if (!coop_rd(tab + 8 * (uint64_t)at, &e, 8) || !e.hash) return -1;
        if (e.hash == hash) return e.index >= 0 && e.index < count ? e.index : -1;
    }
    return -1;
}
// (for coop_enemy_mode.c: the same blackboard reads)
uint32_t en_bb_hash(const char *name) { return murmur3(name); }
int en_bb_idx(uint64_t bb, uint32_t sec, uint32_t hash) { return bb_idx(bb, sec, hash); }
uint64_t en_bb_of(uint64_t actor) { return mem_bb(actor); }
// Bound keys (the Boss Bokoblin camp, research enemy/gaps/R60-anim-branch-sources.md 1; the families not yet played,
// R62-untested-families.md 0). An AS key flagged 0x80 | k is bound to the k-th file of its ASB; where that file is an
// actor BlackboardParamTable the AS reads the actor blackboard's value of the same name through its link table, on
// every read [read, R60 1], and only the enemy's own brain or Main graph sets it, which a copy runs neither of. Its
// selectors read it in the 0x8 form, once, as a command's tree is entered [read, R60 for the Boss; R62 for
// IsCrawlMoving and ZonauGolemForm]. So for each kind's list below the owner states the values (EnState bkv, bit k
// of bkm), and the copy's game stores them into its own actor blackboard before its clips each frame and at a
// take-over, as the bare store minding the lock and bumping the change counter, in the key's own section (S32 at +0xa8,
// bools at +0x198; vals [+8], locks [+0x48], counts [+0x58] of the section, as mem_write and bb_write store).
// - Boss Bokoblin: ReservedBossOrderType (S32; 1 Defense, 2 NearAttack, 3 FarAttack, read by UseHorn and DrawHorn's
//   selectors): the copy showed the branch its own game last chose, the horn hand 2.3 to 2.9 m off at p50; with it
//   stated, Boss_Middle's drawn pose p95 4.23 and 4.39 m to 0.70 and 0.54 m [seen]. A first try set the order object
//   main+0x1c85c0c's +8, a separate field (BossOrderData), and did not answer.
// - Gibdo: EnemyDefenseIsTargetNear (bool, 7 selector reads; set by Zombie.brain.common) [read, R62].
// Kept by the key test (kc_note, below): with nothing written, the copy's own value was not its owner's on 53 to 66 % of
// its frames (ReservedBossOrderType), 10 to 11 % (EnemyDefenseIsTargetNear), 5 to 100 % (ZonauGolemForm, a Dark captain
// 91 to 100 %); written, on 0 to 4 frames in 2,700 to 10,000, none after this game's write with its owner's unchanged
// [seen: the key repros of 2026-11-21]. IsCrawlMoving never differed (0 of 19,500 frames): left out.
// - Captain construct: ZonauGolemForm (S32, 20 int-selector reads; set by OneShotZonauGolemChangeForm) [read, R62].
// The test of a stated key (the lead's per-key gate; run spread does not judge it, PLAN.md "The families not yet
// played"): in the copy's game, each listed key's own value before the write against its owner's stated one, every
// frame, counted and said once a second per copy and key ("en: key: ... "): frames compared; frames its value was not
// its owner's; of those, frames this game had written its owner's value the frame before and its owner's had not
// changed since, so something on the copy wrote it back. TOTK_COOP_EN_TEST_KEYS_NOWRITE=1 compares without writing:
// a key that never differs then has no fault to fix. check.py keys_judged sums them.
#define KC_N 12   // (at least EN_BK_N + EN_AK_N: the bound keys first, the animation keys after)
_Static_assert(KC_N >= EN_BK_N + EN_AK_N, "a key count for every stated key");
static struct { uint64_t actor; uint32_t gen; uint64_t sec; const char *name[KC_N]; uint16_t n[KC_N], d[KC_N], back[KC_N]; float own[KC_N], st[KC_N], last_st[KC_N]; uint8_t wrote[KC_N]; } kc[4096];
static int keys_nowrite(void) {
    static int v = -1;
    if (v < 0) { const char *e = cfg_get("TOTK_COOP_EN_TEST_KEYS_NOWRITE"); v = e && *e == '1'; }
    return v;
}
static void kc_flush(EnCell *m, uint64_t actor) {   // (once a second, a copy's counts said)
    int cell = (int)(m - en_map) & 4095;
    uint64_t sec = plat_now_ns() / 1000000000ull;
    uint32_t agen = atomic_load_explicit(&m->gen, memory_order_relaxed);   // (by generation too: an actor made at a freed one's address takes its cell)
    if (kc[cell].actor != actor || kc[cell].gen != agen) { memset(&kc[cell], 0, sizeof kc[cell]); kc[cell].actor = actor, kc[cell].gen = agen, kc[cell].sec = sec; return; }
    if (kc[cell].sec == sec) return;
    kc[cell].sec = sec;
    int16_t ei = atomic_load(&m->en);
    char nm[48];
    coop_actor_name(actor, nm, sizeof nm);
    for (int k = 0; k < KC_N; k++) {
        if (!kc[cell].n[k]) continue;
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 3000)
            rt_log("coop: en: key: %s %016llx (copy) %s: %u frames, %u its own value not its owner's (%u after this game's write, its owner's unchanged); its own %.3f, its owner's %.3f; %s", nm,
                   ei >= 0 ? (unsigned long long)en_tab[ei].id.a : 0ull, kc[cell].name[k] ? kc[cell].name[k] : "?", kc[cell].n[k], kc[cell].d[k], kc[cell].back[k], kc[cell].own[k], kc[cell].st[k], keys_nowrite() ? "not written (test)" : "written");
        kc[cell].n[k] = kc[cell].d[k] = kc[cell].back[k] = 0;
    }
}
static void kc_note(EnCell *m, int k, const char *name, float own, float st, int wrote) {
    int cell = (int)(m - en_map) & 4095;
    if (k < 0 || k >= KC_N) return;
    float tol = 1e-3f * (fabsf(st) > 1.f ? fabsf(st) : 1.f);
    int diff = !(fabsf(own - st) <= tol);
    kc[cell].name[k] = name, kc[cell].n[k]++;
    if (diff) {
        kc[cell].d[k]++;
        if (kc[cell].wrote[k] && fabsf(kc[cell].last_st[k] - st) <= tol) kc[cell].back[k]++;
    }
    kc[cell].own[k] = own, kc[cell].st[k] = st, kc[cell].last_st[k] = st, kc[cell].wrote[k] = (uint8_t)wrote;
}
typedef struct { const char *prefix, *key; int type; } BkKey;
// ---- The Mucktorok's shark clip (the tester's play item 2, 2026-11-22; research enemy/gaps R80) ----------------------
// Its shark is an actor of its own (Enemy_DungeonBoss_Zora_Bullet_Shark and _SharkFin, readied by the boss's Shooter at
// its bone Root with the parent-child dependency, which the shot replay carries), and the shark's native root module
// (main+0x21f7a78 to 0x21f7b94; the fin's main+0x22bad24) plays every frame the clip named by the string SharkASName of
// its parent boss's actor blackboard. Only the boss's AI writes it: OneShotDungeonBossZoraSharkAsPlay's calc
// main+0x251ef4c finds the slot by main+0x251f05c(T, &name) (a name search over the char* at [T+8], T+0 their count) and
// sets it with main+0x196d460(T, slot, &text), T = the actor blackboard ([[comps+0]+0x10], mem_bb) [read: Ghidra]. A copy
// runs no AI, so its boss's string stayed empty and its shark played nothing: in the tester's game 1 the whole shark lay
// on the arena floor, unanimated, where its owner's swam in the muck, and fired none of the beams its clips' events fire
// (one game's Mucktorok shooting, the other's idle). The text is one of the boss's graphs' ASName inputs, 26 names and
// range_attack's blackboard-bound TarSharkBeam [read: every SharkAsPlay node of both Zora packs]: stated as its index in
// that list, written on the copy with the game's own setter. A name outside the list is logged and not stated.
static const char *const shark_as[] = {
    "", "DemoSharkSwim", "SharkStart", "SharkSwim", "SharkTurn", "SharkWaveJumpAir", "SharkWaveJumpEnd", "SharkWaveJumpStart",
    "TarAttackAirRaidEnd", "TarAttackAirRaidShotLoop", "TarAttackAirRaidStart", "TarCancelledAirEnd", "TarCancelledAirLoop",
    "TarCancelledAirStart", "TarDamageTurn", "TarDamageTurnAirEnd", "TarDamageTurnAirLoop", "TarDamageTurnAirStart",
    "TarNotice", "TarSharkRush", "TarSharkRushSwim", "TarSharkRushWait", "TarSharkTurn", "Tar_Cancelled_End",
    "Tar_Cancelled_Loop", "Tar_Cancelled_Start", "TarSharkBeam" };
#define SHARK_AS_N ((int)(sizeof shark_as / sizeof *shark_as))
static int strix_slot(uint64_t T, const char *key) {   // (main+0x251f05c's search, read here)
    int32_t n = 0;
    uint64_t names = T ? coop_rd_ptr(T + 8) : 0;
    if (!names || !coop_rd(T, &n, 4) || n <= 0 || n > 512) return -1;
    size_t kl = strlen(key);
    for (int i = 0; i < n; i++) {
        uint64_t p = coop_rd_ptr(names + 8ull * (uint64_t)i);
        char b[40];
        if (p && kl < sizeof b && coop_rd(p, b, kl + 1) && !memcmp(b, key, kl + 1)) return i;
    }
    return -1;
}
static int strix_of(uint64_t T, int slot) {   // (its text's index in shark_as) -1 not read, -2 not in the list
    uint64_t vals = coop_rd_ptr(T + 0x18), p = vals ? coop_rd_ptr(vals + 8ull * (uint64_t)slot) : 0;
    char b[32] = "";
    if (!vals) return -1;
    if (p) {   // (8 bytes at a time: a short name at a page's end is read)
        for (int o = 0; o < (int)sizeof b - 1; o += 8) {
            if (!coop_rd(p + (uint64_t)o, b + o, 8)) { if (!o) return -1; break; }
            if (memchr(b + o, 0, 8)) break;
        }
        b[sizeof b - 1] = 0;
    }
    for (int i = 0; i < SHARK_AS_N; i++) if (!strcmp(b, shark_as[i])) return i;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 10) rt_log("coop: en: bound key: SharkASName '%s' is not in the list: not stated", b);
    return -2;
}
static const BkKey bk_keys[] = {
    // (the Mucktorok's shark reads these three of its boss's every frame [read: research enemy/gaps R82 B3]: the clip, the
    // fin's drawn state, which sets the shark's drawn bit, and the splash wait)
    {"Enemy_DungeonBoss_Zora", "SharkASName", BBT_STRIX},
    {"Enemy_DungeonBoss_Zora", "DungeonBossZoraSharkFinVisibleState", BBT_S32},
    {"Enemy_DungeonBoss_Zora", "DungeonBoss_Zora_IsWaitSplashDelivery", BBT_BOOL},
    // (Marbled Gohma's legs left, and which went first and last: its MetaAI's enter counts from the first at a take-over)
    {"Enemy_DungeonBoss_Goron", "LegNum", BBT_S32},
    {"Enemy_DungeonBoss_Goron", "LastBrokenLeg", BBT_S32},
    {"Enemy_DungeonBoss_Goron", "FirstBrokenLeg", BBT_S32},
    {"Enemy_Bokoblin_Boss", "ReservedBossOrderType", BBT_S32},
    {"Enemy_Zombie", "EnemyDefenseIsTargetNear", BBT_BOOL},
    {"Enemy_Zonau_Golem", "ZonauGolemForm", BBT_S32},
    // (the Zonai constructs' fan laser: their ELink and SLink users' property trigger IsFanLaserOn makes Sensor and
    // SearchFanLaserStart (and its loop) [read: the users' property tables, Enemy_Zonau_Robot_* and Enemy_Zonau_Golem_*],
    // and it reads this actor-blackboard bool of the EnemyLaserUser table [read: research enemy/gaps R59-data keys.tsv],
    // which only their AI sets; a copy runs no AI, so build/night-moves/Zonau_Robot's step 1 had the owner B's Sensor and
    // SearchFanLaserStart at 160168.19 and none on A's copy, every one from the property pass (the emits' caller
    // main+0x3921f8 in main+0x390670, its second trigger call, made once per entry into the condition))
    {"Enemy_Zonau_Golem", "IsFanLaserOn", BBT_BOOL},
    {"Enemy_Zonau_Robot", "IsFanLaserOn", BBT_BOOL},
    // (the Gleeok's IsFlying, its FlyingUser key: its brain's wait is Drake_Wait_Flying or Drake_Wait_Ground by it, and a
    // copy's AI never sets it, so a take-over in flight restarted its AI with the copy's False and it stood on air in
    // its ground wait, the tester's play of 2026-11-22: survey builder's take-over-mode note, research R59 a T key)
    {"Enemy_Drake", "IsFlying", BBT_BOOL},
    // (a Like Like's confusion: its users' property trigger IsConfusePresentation (the key Confusion, both users) reads
    // this actor-blackboard bool [read: the ELink and SLink users' property tables], which only its AI sets (the
    // ControlConfusePresentaition module's ExecuteBlackboardSetBool while it is confused [read: its graph]); a copy runs
    // no AI, so Confusion came 4 by the owner and 0 on the copy at each of the three Like Like places of survey-builder's
    // move tour, build/moves-b7-LikeLike*, over the seconds one game ran it and the other showed it)
    {"Enemy_LikeLike", "IsConfusePresentation", BBT_BOOL},
    // (the Flux Construct's block-held bools, its SLink user's local properties (Enemy_Zonau_BlockMaster_Junior), on which
    // its Skl[0] Attack_UFO_* triggers' conditions stand (UFOShot_Block_Stanby five times on Attack_UFO_Start, UFO_Shot
    // on each shot) [read: the SLink2 user's slot, trigger and condition tables]. Its own component sets them from its
    // block slots: main+0x1c33934's part main+0x1c33fac (the hands, at the hash table main+0x2d08bb0) and main+0x1c34010
    // (the feet, main+0x2d08ba8), only when its slot flags (+0x51a against +0x51c) change, through main+0x1876208
    // [read: Ghidra]; no AI graph names them. In build/moves-sp2 (Zonau_BlockMaster_S) its owner made
    // UFOShot_Block_Stanby 25 and UFO_Shot 28, its copy 5 and 17. That the copy's values were not its owner's is not
    // seen [guess]: the key test below counts it.)
    {"Enemy_Zonau_BlockMaster", "IsExistHandBlockL", BBT_BOOL},
    {"Enemy_Zonau_BlockMaster", "IsExistHandBlockR", BBT_BOOL},
    {"Enemy_Zonau_BlockMaster", "IsExistFootBlockL", BBT_BOOL},
    {"Enemy_Zonau_BlockMaster", "IsExistFootBlockR", BBT_BOOL},
    // (research R59's actor-blackboard keys that steer a new owner's first decisions after a take-over, in every family:
    // node memory a copy's AI never reads, so stated for the take-over. Kept by the key test: not written, the copy's value
    // was not its owner's on 61 % of its frames (IsReturnedHome: Bokoblins, Lizalfos, Lynel, Moblin up to 100 %), 16 %
    // (PathFindingResultToTargetMain, 4 to 65 % by enemy), 0.1 % (TemporaryReturnState, one Moblin 11 %) [seen: five
    // places, 2026-11-21]. Left out, never different in about 88,000 frames each: IsEndConfuseBattle,
    // IsContactConfusionInInterrupt, IsUnReachableToTarget, IsDirectChangeToSleep, IsEndReturnFromDamage; and the Talus's
    // HasRightArm, HasLeftArm and IsFort, not found in the Golem_Junior's actor blackboard there.)
    {"Enemy_", "IsReturnedHome", BBT_BOOL},
    {"Enemy_", "TemporaryReturnState", BBT_S32},
    {"Enemy_", "PathFindingResultToTargetMain", BBT_S32},
};
#define BK_N ((int)(sizeof bk_keys / sizeof *bk_keys))
static uint32_t bk_hash(int i) {
    static uint32_t h[BK_N];
    if (!h[i]) h[i] = murmur3(bk_keys[i].key);
    return h[i];
}
// (the key's cell: its section's values, locks and counts, and its index) 0: none
static int bk_cell(uint64_t bb, int i, uint64_t *vals, uint64_t *locks, uint64_t *counts, int *ix) {
    uint32_t sec = bb_sec(bk_keys[i].type);
    *ix = bb ? bb_idx(bb, sec, bk_hash(i)) : -1;
    *vals = *ix >= 0 ? coop_rd_ptr(bb + sec + 8) : 0;
    if (!*vals) return 0;
    *locks = coop_rd_ptr(bb + sec + 0x48), *counts = coop_rd_ptr(bb + sec + 0x58);
    return 1;
}
static void bk_of(uint64_t actor, const char *name, EnState *s) {   // (the owner) its kind's values
    s->bkm = 0;
    uint64_t bb = 0;
    for (int i = 0, k = 0; i < BK_N && k < EN_BK_N; i++) {
        if (strncmp(name, bk_keys[i].prefix, strlen(bk_keys[i].prefix))) continue;
        if (!bb && !(bb = mem_bb(actor))) return;
        if (bk_keys[i].type == BBT_STRIX) {
            int sl = strix_slot(bb, bk_keys[i].key), v = sl >= 0 ? strix_of(bb, sl) : -1;
            if (v >= 0) s->bkv[k] = (int8_t)v, s->bkm |= (uint8_t)(1u << k);
            k++;
            continue;
        }
        uint64_t vals, locks, counts;
        int ix;
        int32_t v = 0;
        uint8_t b = 0;
        if (bk_cell(bb, i, &vals, &locks, &counts, &ix)) {
            if (bk_keys[i].type == BBT_S32 ? coop_rd(vals + 4ull * (uint64_t)ix, &v, 4) && v >= -128 && v <= 127 : coop_rd(vals + (uint64_t)ix, &b, 1))
                s->bkv[k] = (int8_t)(bk_keys[i].type == BBT_S32 ? v : !!b), s->bkm |= (uint8_t)(1u << k);
        }
        k++;
    }
}
static void bk_write(Cpu *c, uint64_t actor, EnCell *m, const char *why) {   // (the copy, and a take-over) its owner's values
    (void)c;
    kc_flush(m, actor);
    if (!m->show_bkm) return;
    char name[48];
    coop_actor_name(actor, name, sizeof name);
    uint64_t bb = mem_bb(actor);
    for (int i = 0, k = 0; bb && i < BK_N && k < EN_BK_N; i++) {
        if (strncmp(name, bk_keys[i].prefix, strlen(bk_keys[i].prefix))) continue;
        int kk = k++;
        if (!(m->show_bkm >> kk & 1)) continue;
        if (bk_keys[i].type == BBT_STRIX) {
            int sl = strix_slot(bb, bk_keys[i].key), is = sl >= 0 ? strix_of(bb, sl) : -1, w = m->show_bkv[kk];
            if (sl < 0 || w < 0 || w >= SHARK_AS_N) continue;
            kc_note(m, kk, bk_keys[i].key, (float)is, (float)w, !keys_nowrite());
            if (keys_nowrite() || is == w) continue;
            uint64_t text = (uint64_t)(uintptr_t)shark_as[w];   // (static: the setter may keep the pointer)
            coop_guest_call(c, MOD_MAIN_BASE + 0x196d460, bb, (uint64_t)sl, (uint64_t)(uintptr_t)&text, 0);
            static _Atomic uint32_t n_set;
            uint32_t nn = atomic_fetch_add(&n_set, 1);
            if (nn < 40 || !((nn + 1) % 200))
                rt_log("coop: en: bound key: %llx (%s) SharkASName '%s' -> '%s', its owner's (%u so far)", (unsigned long long)actor, why, is >= 0 ? shark_as[is] : "?", shark_as[w], nn + 1);
            continue;
        }
        uint64_t vals, locks, counts;
        int ix;
        uint8_t lock = 0, cn = 0;
        if (!bk_cell(bb, i, &vals, &locks, &counts, &ix)) continue;
        int32_t is = 0, w = m->show_bkv[kk];
        uint8_t ib = 0;
        if (bk_keys[i].type == BBT_S32 ? !coop_rd(vals + 4ull * (uint64_t)ix, &is, 4) : !coop_rd(vals + (uint64_t)ix, &ib, 1)) continue;
        if (bk_keys[i].type != BBT_S32) is = !!ib, w = !!w;
        int locked = locks && coop_rd(locks + (uint64_t)ix, &lock, 1) && (lock & 1);
        kc_note(m, kk, bk_keys[i].key, (float)is, (float)w, !keys_nowrite() && !locked);
        if (keys_nowrite() || locked || is == w) continue;
        if (bk_keys[i].type == BBT_S32) memcpy((void *)(uintptr_t)(vals + 4ull * (uint64_t)ix), &w, 4);
        else { uint8_t wb = (uint8_t)w; memcpy((void *)(uintptr_t)(vals + (uint64_t)ix), &wb, 1); }
        if (counts && coop_rd(counts + (uint64_t)ix, &cn, 1)) cn++, memcpy((void *)(uintptr_t)(counts + (uint64_t)ix), &cn, 1);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: bound key: %llx (%s) %s %d -> %d, its owner's", (unsigned long long)actor, why, bk_keys[i].key, (int)is, (int)w);
    }
}
// (the owner, phase 0) its kind's values; the mask of those found
static uint8_t bb_read(uint64_t actor, const char *name, float out[8][3]) {
    const BbKind *k = bb_kind(name);
    uint64_t bb = k ? mem_bb(actor) : 0;
    float rp[3];
    if (!bb || !coop_rd(actor + COOP_ACTOR_POS, rp, 12)) return 0;
    uint8_t mask = 0;
    for (int i = 0; i < k->nkeys; i++) {
        const BbKey *key = &k->keys[i];
        uint32_t sec = bb_sec(key->type);
        int ix = bb_idx(bb, sec, key->hash);
        uint64_t vals = ix >= 0 ? coop_rd_ptr(bb + sec + 8) : 0;
        out[i][0] = out[i][1] = out[i][2] = 0;
        if (!vals) continue;
        uint8_t raw[12] = {0};
        if (!coop_rd(vals + (uint64_t)ix * bb_size(key->type), raw, bb_size(key->type))) continue;
        if (key->type == BBT_BOOL) out[i][0] = raw[0] ? 1.0f : 0.0f;
        else if (key->type == BBT_S32) { int32_t v; memcpy(&v, raw, 4); out[i][0] = (float)v; }
        else if (key->type == BBT_F32) memcpy(out[i], raw, 4);
        else { memcpy(out[i], raw, 12); for (int a = 0; a < 3; a++) out[i][a] -= rp[a]; }
        mask |= (uint8_t)(1u << i);
    }
    {   // (every 2 s, the owner's side of the copy's "unit" line: its bone modifier's request count and its offset)
        static uint32_t last;
        uint32_t fr = coop_sess_frame_no();
        if (fr - last >= 120 && (mask & 1)) {
            last = fr;
            uint64_t M = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(en_comps(actor) + 0x50) + 0x20) + 0x158) + 0x148);
            uint32_t n = 0;
            if (M) coop_rd(M + 0x58, &n, 4);
            static int said;
            if (said++ < 40) rt_log("coop: en: unit: %s %llx (run here): bone modifier %llx requests %u; its CurrentSandOffset %.2f", name, (unsigned long long)actor, (unsigned long long)M, n, out[0][0]);
        }
    }
    return mask;
}
// (test, the mismatch checker's frame record, coop_check.c coop_check_frame) the values bb_read states, read without its log, in the game that
// runs the enemy and in its copy's alike: the Molduga's sand offset, its wake's type, valid flag and base place (from
// the actor's root); 0 when the kind has none
int coop_enemy_bb_peek(uint64_t actor, float out[9]) {
    char nm[48];
    const BbKind *k = bb_kind(coop_actor_name(actor, nm, sizeof nm));
    uint64_t bb = k ? mem_bb(actor) : 0;
    float rp[3];
    if (!bb || !coop_rd(actor + COOP_ACTOR_POS, rp, 12)) return 0;
    int n = 0;
    for (int i = 0; i < k->nkeys && n < 9; i++) {
        const BbKey *key = &k->keys[i];
        uint32_t sec = bb_sec(key->type);
        int ix = bb_idx(bb, sec, key->hash);
        uint64_t vals = ix >= 0 ? coop_rd_ptr(bb + sec + 8) : 0;
        uint8_t raw[12] = {0};
        float v[3] = {0, 0, 0};
        if (vals && coop_rd(vals + (uint64_t)ix * bb_size(key->type), raw, bb_size(key->type))) {
            if (key->type == BBT_BOOL) v[0] = raw[0] ? 1.0f : 0.0f;
            else if (key->type == BBT_S32) { int32_t x; memcpy(&x, raw, 4); v[0] = (float)x; }
            else if (key->type == BBT_F32) memcpy(v, raw, 4);
            else { memcpy(v, raw, 12); for (int a = 0; a < 3; a++) v[a] -= rp[a]; }
        }
        int w = key->type == BBT_VEC3 ? 3 : 1;
        for (int a = 0; a < w && n < 9; a++) out[n++] = v[a];
    }
    return n;
}
// (the copy, its pre-calc) its owner's values into its blackboard; and the controller of the unit let run
static void bb_write(Cpu *c, uint64_t actor, EnCell *m, const char *name) {
    const BbKind *k = bb_kind(name);
    if (!k) { atomic_store(&m->unit_ctrl, 0); return; }
    {   // (the unit: [[[BSA+0x1e0]+8]+8k], its controller +0x18, its graph path +0x28)
        uint64_t bsa = en_bsa(actor), ua = bsa ? coop_rd_ptr(bsa + 0x1e0) : 0, arr = ua ? coop_rd_ptr(ua + 8) : 0, unit = 0, ctrl = 0;
        uint32_t n = 0;
        if (arr && coop_rd(ua, &n, 4) && n > (uint32_t)k->unit) unit = coop_rd_ptr(arr + 8ull * (uint64_t)k->unit);
        char path[96] = "";
        uint64_t pp = unit ? coop_rd_ptr(unit + 0x28) : 0;
        if (pp) coop_rd(pp, path, sizeof path - 1);
        ctrl = unit && strstr(path, k->unit_word) ? coop_rd_ptr(unit + 0x18) : 0;
        if (atomic_exchange(&m->unit_ctrl, ctrl) != ctrl) {
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 20)
                rt_log("coop: en: unit: the copy %s %llx's unit %d (%s) %s, controller %llx", name, (unsigned long long)actor, k->unit, path[0] ? path : "?", ctrl ? "let run" : "not found: none let run", (unsigned long long)ctrl);
        }
    }
    uint8_t want = m->show_bbn;
    uint64_t bb = want ? mem_bb(actor) : 0;
    float rp[3];
    {   // (every 2 s: what got through and what it did: the runner's and nodes' calls, the bone modifier's request count
        // [M+0x58], M = [[[[comps+0x50]+0x20]+0x158]+0x148], and the blackboard's CurrentSandOffset here against its owner's)
        static __thread uint32_t last;
        uint32_t fr = coop_sess_frame_no();
        if (fr - last >= 120) {
            last = fr;
            uint64_t M = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(en_comps(actor) + 0x50) + 0x20) + 0x158) + 0x148);
            uint32_t n = 0;
            if (M) coop_rd(M + 0x58, &n, 4);
            float cur = -999;
            int ix = bb ? bb_idx(bb, 0x120, k->keys[0].hash) : -1;
            uint64_t vals = ix >= 0 ? coop_rd_ptr(bb + 0x120 + 8) : 0;
            if (vals) coop_rd(vals + 4ull * (uint64_t)ix, &cur, 4);
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 40)
                rt_log("coop: en: unit: the copy %s %llx: runner %u and node %u calls let through in 2 s; bone modifier %llx requests %u, its owner's record of their bone put %u times; its CurrentSandOffset %.2f, its owner's %.2f (stated %02x)", name,
                       (unsigned long long)actor, atomic_exchange(&m->unit_runs, 0), atomic_exchange(&m->unit_ticks, 0), (unsigned long long)M, n, atomic_exchange(&m->bm_applied, 0), cur, (want & 1) ? m->show_bbv[0][0] : -999.0f, want);
        }
    }
    if (!bb || !coop_rd(actor + COOP_ACTOR_POS, rp, 12)) return;
    for (int i = 0; i < k->nkeys; i++) {
        if (!(want >> i & 1)) continue;
        const BbKey *key = &k->keys[i];
        uint32_t sec = bb_sec(key->type);
        int ix = bb_idx(bb, sec, key->hash);
        uint64_t vals = ix >= 0 ? coop_rd_ptr(bb + sec + 8) : 0;
        if (!vals) continue;
        static __thread _Alignas(16) float arg[4];
        static __thread uint8_t barg;
        const float *v = m->show_bbv[i];
        if (key->type == BBT_F32) arg[0] = v[0], coop_guest_call(c, MOD_MAIN_BASE + 0xc3e260, bb, (uint64_t)ix, (uint64_t)(uintptr_t)arg, 0);
        else if (key->type == BBT_VEC3) {
            for (int a = 0; a < 3; a++) arg[a] = v[a] + rp[a];
            coop_guest_call(c, MOD_MAIN_BASE + 0x2bda14, bb, (uint64_t)ix, (uint64_t)(uintptr_t)arg, 0);
        } else if (key->type == BBT_BOOL) {
            uint8_t is = 0;
            barg = v[0] != 0;
            if (coop_rd(vals + (uint64_t)ix, &is, 1) && !!is != barg) coop_guest_call(c, MOD_MAIN_BASE + 0xb37cc0, bb, (uint64_t)ix, (uint64_t)(uintptr_t)&barg, 0);
        } else {   // (an int: the bare store, minding the lock and bumping the counter, as mem_write does the bools)
            int32_t is = 0, w = (int32_t)v[0];
            uint64_t locks = coop_rd_ptr(bb + sec + 0x48), counts = coop_rd_ptr(bb + sec + 0x58);
            uint8_t lock = 0, cn = 0;
            if (!coop_rd(vals + 4ull * (uint64_t)ix, &is, 4) || is == w || (locks && coop_rd(locks + (uint64_t)ix, &lock, 1) && (lock & 1))) continue;
            memcpy((void *)(uintptr_t)(vals + 4ull * (uint64_t)ix), &w, 4);
            if (counts && coop_rd(counts + (uint64_t)ix, &cn, 1)) cn++, memcpy((void *)(uintptr_t)(counts + (uint64_t)ix), &cn, 1);
        }
    }
}
// ---- A placed device a construct fuses to its weapon (the eleventh survey's Chuchu and Zonau_Golem audits: the
// owner's captain carried the placed flamethrower, its copy carried a new one made by name or none, and the copy's game
// kept its own placed one lying where it was). Read by a research reader (research enemy/moves captain-attach.md,
// sections 1 to 7) [read unless marked]: the captain fuses the placed device itself, not a new one. The device's own
// update (main+0x473ac0, a state machine at [[D+0x228]+0x120]+0x420) goes to state 2 (main+0x1b22a7c), then 3, which
// calls main+0x4fd1bc(C, W), C = [[D+0x228]+0x120]: that sets C+0x2f0 to the weapon W, C+0x320 to its holder and the
// state to 4, and queues message 0x75e90007 to the holder; the holder's equipment user then records it, and the weapon's
// own update writes its attachment link ([[W+0x228]+0x208]+0xb0) a frame or two later (main+0x456674). So the game that
// runs the construct states which object of the mirror is fused to its slot-0 weapon (EnState.ato, ati: coop_obj_ident,
// as the pick-up's message names its weapon), and the copy's game, when its copy holds the same weapon with nothing fused,
// finds its own actor of that object (coop_obj_find, in phase 0) and makes the same call, main+0x4fd1bc(C, W), in the
// copy's pre-calc, after the checks the reader read: the device awake (state 2 to 6), its +0x28 bits 17 and 21 clear,
// C's state not 2 to 4, no one holding it (main+0x1b22a04(C) answers 0), the weapon's component there with its link
// empty. [likely: that the call is safe outside the device's own update; the reader names a race with that update on
// C's fields.] ON by default since the Zonau_Golem repro of 2026-11-21 (one pair alone at 59 fps): the Dark captain's copy
// was given this game's own flamethrower by the device's fuse call at the first try (its state 0 -> 4), with no finding
// on it. Then, a second on, whether the weapon's link
// gives that device: three tries 2 s apart, then the by-name remake below takes over again, logged.
static uint64_t link_actor(uint64_t link) {   // (an ActorLink: +8 its reference, the actor [ref+0x40] while [ref+0x48] is the link's id +0x10)
    uint64_t ref = link ? coop_rd_ptr(link + 8) : 0;
    uint32_t id = ~0u, rid = 0;
    if (!ref || !coop_rd(link + 0x10, &id, 4) || id == ~0u || !coop_rd(ref + 0x48, &rid, 4) || rid != id) return 0;
    return coop_rd_ptr(ref + 0x40);
}
static uint64_t slot0_weapon(uint64_t actor) {
    uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230);
    return eu ? link_actor(eu + 0x20) : 0;
}
// (the owner, phase 0) what the mirror calls the thing fused to slot 0's weapon
static void att_owner_read(uint64_t actor, int32_t *ato, uint32_t *ati) {
    *ato = 0, *ati = 0;
    uint64_t w = slot0_weapon(actor), wc = w ? coop_rd_ptr(en_comps(w) + 0x208) : 0, a = wc ? link_actor(wc + 0xb0) : 0;
    char nm[48];
    if (!a || strncmp(coop_actor_name(a, nm, sizeof nm), "SpObj_", 6)) return;   // (a placed Zonai device only)
    int coop_obj_ident(uint64_t a, int *owner, uint32_t *id);   // coop_players.c
    int o = 0;
    uint32_t id = 0;
    if (coop_obj_ident(a, &o, &id)) *ato = o, *ati = id;
}
// (the copy, phase 0) this game's own actor of the device its owner's weapon has fused, when the copy's has none
static void att_phase0(EnCell *m, uint64_t actor, const EnState *sl) {
    if (m->att_gave_up || !sl->ati) { atomic_store(&m->att_dev, 0); return; }
    uint64_t w = slot0_weapon(actor), wc = w ? coop_rd_ptr(en_comps(w) + 0x208) : 0;
    if (!wc || link_actor(wc + 0xb0)) { atomic_store(&m->att_dev, 0); return; }   // (no weapon, or something fused already)
    uint64_t coop_obj_find(int owner, uint32_t id, const char *name);   // coop_players.c
    const char *an = sl->att[0] ? name_of(sl->att[0]) : NULL;
    uint64_t d = an ? coop_obj_find(sl->ato, sl->ati, an) : 0;
    atomic_store(&m->att_dev, d);
    static int said;
    if (!d && said++ < 20) rt_log("coop: en: attach: the copy %llx's weapon: its owner's has %s (object %d/%08x) fused, none of it found here", (unsigned long long)actor, an ? an : "?", sl->ato, sl->ati);
}
// (the copy, its pre-calc) the device's own fuse call on this game's device and the copy's weapon
static void att_precalc(Cpu *c, uint64_t actor, EnCell *m) {
    uint64_t d = atomic_load(&m->att_dev);
    uint32_t fr = coop_sess_frame_no();
    if (!d || m->att_gave_up) return;
    uint64_t w = slot0_weapon(actor), wc = w ? coop_rd_ptr(en_comps(w) + 0x208) : 0;
    if (m->att_tries && !m->att_checked && fr - m->att_frame >= 60) {   // (a second after the call: the weapon's link?)
        m->att_checked = 1;
        uint64_t got = wc ? link_actor(wc + 0xb0) : 0;
        rt_log("coop: en: attach: the copy %llx's weapon after the fuse call: its link gives %s", (unsigned long long)actor, got == d ? "the device (fused)" : got ? "another actor" : "nothing");
        if (got == d) { atomic_store(&m->att_dev, 0); return; }
        if (m->att_tries >= 3) {
            m->att_gave_up = 1;
            rt_log("coop: en: attach: the copy %llx: three fuse calls left the weapon without the device: the remake by name takes over", (unsigned long long)actor);
            return;
        }
    }
    if (m->att_tries && fr - m->att_frame < 120) return;
    int32_t st = 0;
    uint32_t f28 = 0;
    uint64_t cmp = coop_rd_ptr(en_comps(d) + 0x120);
    int32_t cs = -1;
    if (!wc || link_actor(wc + 0xb0) || !coop_rd(d + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || !coop_rd(d + 0x28, &f28, 4) || (f28 & (1u << 17 | 1u << 21)) ||
        !cmp || !coop_rd(cmp + 0x420, &cs, 4) || (cs >= 2 && cs <= 4) || (coop_guest_call(c, MOD_MAIN_BASE + 0x1b22a04, cmp, 0, 0, 0) & 1)) {
        static int said;
        if (said++ < 20) rt_log("coop: en: attach: the copy %llx: not fused now (device state %d, flags %08x, its component %llx in state %d)", (unsigned long long)actor, (int)st, f28, (unsigned long long)cmp, (int)cs);
        m->att_frame = fr, m->att_tries++, m->att_checked = 1;
        if (m->att_tries >= 3) m->att_gave_up = 1;
        return;
    }
    coop_guest_call(c, MOD_MAIN_BASE + 0x4fd1bc, cmp, w, 0, 0);
    int32_t cs2 = -1;
    coop_rd(cmp + 0x420, &cs2, 4);
    m->att_frame = fr, m->att_tries++, m->att_checked = 0;
    char dn[48];
    rt_log("coop: en: attach: the copy %llx's weapon %llx given this game's %s %llx by the device's fuse call (try %u): its state %d -> %d", (unsigned long long)actor,
           (unsigned long long)w, coop_actor_name(d, dn, sizeof dn), (unsigned long long)d, m->att_tries, (int)cs, (int)cs2);
}
static uint8_t mem_read(uint64_t actor) {
    uint64_t bb = mem_bb(actor), vals = bb ? coop_rd_ptr(bb + 0x198 + 8) : 0;
    uint8_t out = 0x80;
    for (int k = 0; vals && k < MEM_N; k++) {
        int i = mem_index(bb, k);
        uint8_t b = 0;
        if (i >= 0 && coop_rd(vals + (uint64_t)i, &b, 1) && b) out |= (uint8_t)(1 << k);
    }
    return out;
}
static void mem_write(uint64_t actor, uint8_t want, const char *name) {
    uint64_t bb = mem_bb(actor), vals = bb ? coop_rd_ptr(bb + 0x198 + 8) : 0, locks = bb ? coop_rd_ptr(bb + 0x1e0) : 0, counts = bb ? coop_rd_ptr(bb + 0x1f0) : 0;
    if (!(want & 0x80) || !vals) return;
    for (int k = 0; k < MEM_N; k++) {
        int i = mem_index(bb, k);
        uint8_t b = 0, lock = 0, cn = 0, v = want >> k & 1;
        if (i < 0 || !coop_rd(vals + (uint64_t)i, &b, 1) || !!b == v) continue;
        if (locks && coop_rd(locks + (uint64_t)i, &lock, 1) && (lock & 1)) continue;
        memcpy((void *)(uintptr_t)(vals + (uint64_t)i), &v, 1);
        if (counts && coop_rd(counts + (uint64_t)i, &cn, 1)) cn++, memcpy((void *)(uintptr_t)(counts + (uint64_t)i), &cn, 1);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: memory: the copy of %s is given %s = %u, as its owner's has it", name, mem_keys[k], v);
    }
}

// ---- An enemy's brain at a change of owner (enemy-sync.md B.6; research R10) ------------------------------------------
// A copy's brain graph never started, so at its first tick as this game's own its root Enter picks an idle verb, the
// idle module notices the player afresh (the Find clip) and everything that is cleared outside battle is cleared (a
// Wizzrobe's IsMagicWeather). The owner states the brain verb ([BSA+0x58], BSA = [comps+0x158]) and whom target slot 0
// names, as a player (0 no one, 1 + that player's net id, 0xff some other actor); the game that takes the enemy over
// fills its own slot 0 with its actor of that player (main+0xa70a1c(slot, link, options), as the game's modules fill a
// slot from an actor link), clears slot 6 (the noticed one), asks the verb with force (main+0xad9844(BSA, verb, 1)),
// and for a few frames turns away what the brain's start would undo: another verb asked by a graph, and the reset of
// the target slots (main+0x24f0a9c). The target holder is [comps+0x4b0], slot k at +0x28 + k*0xe8: its actor link at
// +8 (reference +0x10, id +0x18), +0x84 the emitter id, +0xe2 the kind (2: an actor).
#define FN_BRAIN_VERB 0xad9844
#define FN_SLOT_FILL 0xa70a1c
#define FN_SLOT_CLEAR 0x83be9c
#define FN_TARGETS_RESET 0x24f0a9c
#define BRAIN_GRACE 4
// The brain's start does not always come in those first frames: in three of four runs it came seconds later (when the
// action in hand ended), after the hold, and the Wizzrobe went to verb 18, then 6, with a Find clip. So after the
// strict frames the hold goes on in a narrow form (its verb and target no longer put back each frame) until the start
// has been seen and turned away once, 20 s at most.
// In both forms only what the brain's own start asks is turned away, told by when it is asked, not by its verb or its
// force. The start is the root node's Enter part: a brain's root (inst+0x18, inst the first of the brain's unit, unit
// 5 of BSA+0x1e0, as main+0xa12a48 walks it) is an Element_SplitTiming (vtable main+0x3923b30), whose enter
// main+0x1066cfc sets the byte at +0x23 to 8, enters its Enter child, leaves it, and only then sets bit 0x10 and enters
// its Update child, all in the one call; a Stack and the setters in it run in that call too (main+0x279c260,
// main+0xad97c4) [read]. Every idle pick and target reset of a root's Enter chain is asked with the byte at 8. A module
// of the brain's verb asks with it past 8, also in the tick of the start, and that ask is the game's: it goes through
// and ends the hold. 617 of the 618 setter nodes of the AI pack ask once and mark themselves done [read], so one turned
// away is never asked again: a Blue Bokoblin taken over in its notice (verb 6) kept it for 387 s and more, and was still
// in it 428 s after the other game took it back and its forced 12 was turned away; a Lynel mounted stayed in LandBattle,
// its Rodeo (26, forced, asked once by the root's Update) turned away [seen: the hand play of 2026-11-29]. The Wizzrobe
// the hold was made for: its root is a SplitTiming, and no node of its LandBattle asks an idle verb, so the 18 that undid
// its fights was the start's [read]. A start may ask with force (the Zonau_Golem's idle pick), so force does not tell
// them apart. Of the 23 of the 65 enemy brains whose root is no SplitTiming, 20 ask nothing at their start [read: every root
// graph, 2026-11-30]: the Talus, Gleeok, Like Likes, cave master, sea and stone Octoroks, bone heads and bosses, whose root
// enters the module of the verb they hold. The forest, snow and sand Octoroks do: a Sequential of their root, child 0 the
// idle pick and child 1 the verb's part. FN_SET_CHILD writes its running child (+0x1e) before it enters it, so their start is
// the time that byte reads 0. (An Octorok in its fight asked 18 and its targets' reset there at a take-over, build/night-moves
// Octarock [seen].)
#define BRAIN_HOLD 600
#define SPLIT_TIMING_VT 0x3923b30
#define SEQUENTIAL_VT 0x3923910
static int brain_starting(uint64_t bsa) {   // (inside the brain's root's Enter part, on this thread)
    uint64_t un = coop_rd_ptr(bsa + 0x1e0), arr = un ? coop_rd_ptr(un + 8) : 0, unit = arr ? coop_rd_ptr(arr + 5 * 8) : 0;
    uint64_t ctrl = unit ? coop_rd_ptr(unit + 0x18) : 0, list = ctrl ? coop_rd_ptr(ctrl + 0x20) : 0, inst = list ? coop_rd_ptr(list) : 0;
    uint64_t root = inst ? coop_rd_ptr(inst + 0x18) : 0;
    uint8_t part = 0;
    if (!root) return 0;
    if (coop_rd_ptr(root) == MOD_MAIN_BASE + SPLIT_TIMING_VT) return coop_rd(root + 0x23, &part, 1) && part == 8;
    static const struct { const char *file; uint16_t node; } seq[] = {{"Octarock.brain.root", 9}, {"Octarock_Snow.brain.root", 12}, {"Octarock_Sand.brain.root", 4}};
    uint32_t en_seq_file_of(uint64_t node);   // coop_enemy_seq.c: a node's file, the FNV-1a of its name
    uint32_t file = en_seq_file_of(root), n = 0;
    uint64_t tab = coop_rd_ptr(inst + 0x68);
    coop_rd(inst + 0x60, &n, 4);
    for (size_t k = 0; file && tab && k < sizeof seq / sizeof seq[0]; k++) {
        uint32_t h = 2166136261u;
        for (const char *p = seq[k].file; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
        if (h != file) continue;
        uint64_t nd = seq[k].node < n ? coop_rd_ptr(tab + 8ull * seq[k].node) : 0;
        uint8_t slot = 0xff;
        return nd && coop_rd_ptr(nd) == MOD_MAIN_BASE + SEQUENTIAL_VT && coop_rd(nd + 0x1e, &slot, 1) && slot == 0;
    }
    return 0;
}
// (the asks and resets of held brains by what became of them, numbered: tools/coop/held_asks.py counts them, and a gap
// in the numbers shows it what the cap cut)
#define HELD_SAY 3000
static _Atomic uint32_t n_held_asks;
static __thread uint64_t tl_grace_bsa;   // the brain of the actor whose calc this thread is in, while it is held
static __thread uint64_t tl_grace_actor; // that actor
static __thread uint8_t tl_grace_verb;
static __thread int tl_grace_narrow;     // the narrow form of the hold
static __thread EnCell *tl_grace_cell;
static __thread int tl_brain_mine;       // inside this file's own call of the verb request
static __thread int tl_brain_same;       // brain_hold asks the verb with force even when the brain already holds it (a take-over)
uint64_t coop_player_standin(int net_id);   // coop_players.c
static uint64_t brain_bsa(uint64_t actor) { return coop_rd_ptr(en_comps(actor) + 0x158); }

// ---- The ground's texture on a Talus (the tester's plays of 2026-11-20 and 2026-11-30: brown in the game that ran it,
// gray and mossy in the other) ------------------------------------------------------------------------------------------
// A Talus is painted with the texture of the ground it lies on, by one node run once. ExecuteModelMimicGolem (update
// main+0x237d2c8; node 4 of Golem.utility.nocalcskip, unit 7, and node 3 of GolemLittle.utility, unit 6) waits until the
// actor's ground component ([comps+0x518]) has ground (+0xb0 bit 2), takes the terrain texture's number under it (byte
// +0xd9, 0xff none) and calls main+0x1ee4518(s0 the number, mgr, U, material) for Mt_Rock, Mt_Rock_L and Mt_Rock_R (mgr =
// [[[main+0x395dc78]]+0x120], U the model unit): the six shader parameters p_texture_array_index0..5 become the number's
// place in the game's texture array (the table [[mgr+0x198]+8], where there is one). Its two outputs go to the actor's
// blackboard: TerrainMaterial the texture's number, TerrainTextureIndex the terrain's kind, which is also given to the
// XLink users as the property TextureType (OneshotXLinkSetPropertyS32, calc main+0xf8defc). A Fire or an Ice Talus does
// not run it (its ChemicalType). A Pebblit then sets every material so (main+0x1ee44a4). A thrown arm is given both
// numbers by its prepare (Enemy_Golem_TerrainMaterial, Enemy_Golem_TerrainTextureIndex in the block's cells) and its
// graph paints every material with them while it is asleep or prepared [read: Ghidra, the graphs, every Golem pack].
// A copy runs none of these graphs, so it keeps its model's own texture until this game runs it: the one the tester saw
// turn brown as they jumped on it.
//
// So the game that runs one states what it was painted with (EnState tex: 0 nothing, else the texture's number | (1 + the
// terrain's kind) << 8), and the copy's game paints its copy by the game's own calls, with the blackboard's two numbers
// and the XLink property. The number is stated, not the array's place: the table is each game's own. An arm's copy paints
// itself from its own blackboard too, which the replayed prepare fills. A game that takes one over keeps what its old
// owner stated (tex_keep): its own graph starts there, reads the ground under it then, and paints it anew, which the old
// owner's graph never did again; the kept one is painted back whenever the model shows another, and onto a model
// its own graph never painted: a take-over's resumed Sequential skipped the paint (coop_enemy_seq.c, "Not a paint"), and
// a Pebblit taken over in its sleep stood gray for four minutes (build/play-20261130-pebblit2; live, 4 where its old
// owner's was 59). One whose old owner's word was never heard is painted by its own graph alone, as in single play.
// What a model shows is read from the model, not from a call made: the parameter's value, as the unit's getter (vt+0x120,
// main+0x151d08) reads it.
#define TEX_P0 "p_texture_array_index0"
#define FN_TEX_MAT 0x1ee4518
#define FN_TEX_ALL 0x1ee44a4
#define FN_XL_S32 0xf8defc
#define VT_MIMIC_GOLEM 0x3781790
// 1 a Talus's body, 2 one of its arms, 3 a Pebblit; 0 none of them
static int tex_kind(const char *n) {
    if (strncmp(n, "Enemy_Golem", 11) || strstr(n, "WeakPoint")) return 0;
    return strstr(n, "_Arm_") ? 2 : !strncmp(n, "Enemy_Golem_Little", 18) ? 3 : 1;
}
static uint64_t tex_mgr(void) {
    uint64_t g = coop_rd_ptr(MOD_MAIN_BASE + 0x395dc78), o = g ? coop_rd_ptr(g) : 0;
    return o ? coop_rd_ptr(o + 0x120) : 0;
}
// The table from a texture's number to its place in the array: its length (256 where it is not stated), 0 no table.
static uint64_t tex_table(int *n) {
    uint64_t mg = tex_mgr(), t = mg ? coop_rd_ptr(mg + 0x198) : 0, arr = t ? coop_rd_ptr(t + 8) : 0;
    int32_t c = 0;
    *n = arr ? coop_rd(t, &c, 4) && c > 0 && c <= 256 ? c : 256 : 0;
    return arr;
}
static int tex_place(int num, float *out) {   // a number's place, as main+0x1ee4518 looks it up
    int n;
    uint64_t arr = tex_table(&n);
    int32_t v = num;
    if (arr && (num >= n || !coop_rd(arr + 4ull * (uint64_t)num, &v, 4))) return 0;
    *out = (float)v;
    return 1;
}
static int tex_number(float place) {   // and back: the first number with that place, -1 none
    int n;
    uint64_t arr = tex_table(&n);
    int32_t t[256];
    if (!(place >= 0 && place < 65536.f) || place != (float)(int)place) return -1;
    if (!arr) return place < 256.f ? (int)place : -1;
    if (!coop_rd(arr, t, 4 * (size_t)n)) return -1;
    for (int i = 0; i < n; i++) if (t[i] == (int)place) return i;
    return -1;
}
// The model unit and the materials that have the parameter (a Talus's three by name, else the first one found): looked up
// again when the unit is another one.
static int tex_look(Cpu *c, uint64_t actor, EnCell *m, int kind) {
    uint64_t h = coop_guest_call(c, MOD_MAIN_BASE + 0xba8854, actor, 0, 0, 0), arr = h ? coop_rd_ptr(h + 0x28) : 0, u0 = arr ? coop_rd_ptr(arr) : 0, U = u0 ? coop_rd_ptr(u0) : 0, vt = U ? coop_rd_ptr(U) : 0;
    if (!vt || !coop_rd_ptr(U + 0x120)) return 0;
    if (m->tex_unit == U && m->tex_actor == actor) return m->tex_mat[0] >= 0;
    static const char *const mats[3] = {"Mt_Rock", "Mt_Rock_L", "Mt_Rock_R"};
    static __thread const char *nm;
    int n = (int)(uint32_t)coop_guest_call(c, coop_rd_ptr(vt + 0xc8), U, 0, 0, 0);
    if (n < 0 || n > 64) n = 0;
    for (int k = 0; k < 3; k++) m->tex_mat[k] = m->tex_par[k] = -1;
    for (int k = 0, at = 0; k < (kind == 1 ? 3 : n) && at < 3; k++) {
        int ix = k;
        if (kind == 1) nm = mats[k], ix = (int32_t)(uint32_t)coop_guest_call(c, coop_rd_ptr(vt + 0xd0), U, (uint64_t)(uintptr_t)&nm, 0, 0);
        if (ix < 0 || ix >= n) continue;
        nm = TEX_P0;
        int p = (int32_t)(uint32_t)coop_guest_call(c, coop_rd_ptr(vt + 0xe0), U, (uint64_t)(uint32_t)ix, (uint64_t)(uintptr_t)&nm, 0);
        if (p < 0 || p > 4095) continue;
        m->tex_mat[at] = (int16_t)ix, m->tex_par[at] = (int16_t)p, at++;
    }
    m->tex_unit = U, m->tex_actor = actor;
    static _Atomic int said;
    char an[48];
    if (atomic_fetch_add(&said, 1) < 60)
        rt_log("coop: en: tex: %s %llx: unit %llx, %d materials, those with the parameter %d %d %d", coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, (unsigned long long)U, n, m->tex_mat[0], m->tex_mat[1], m->tex_mat[2]);
    return m->tex_mat[0] >= 0;
}
static int tex_shown(const EnCell *m, int k, float *out) {   // what material k of those shows (no call: the getter's reads)
    if (k < 0 || k > 2 || !m->tex_unit || m->tex_mat[k] < 0) return 0;
    uint64_t mats = coop_rd_ptr(m->tex_unit + 0x120), e = mats ? mats + 0x80ull * (uint64_t)m->tex_mat[k] : 0;
    uint64_t r = e ? coop_rd_ptr(e) : 0, vals = e ? coop_rd_ptr(e + 0x48) : 0, a = r ? coop_rd_ptr(r + 0x10) : 0, b = a ? coop_rd_ptr(a) : 0, defs = b ? coop_rd_ptr(b + 0x20) : 0;
    uint16_t off = 0;
    return defs && vals && coop_rd(defs + 0x18ull * (uint64_t)m->tex_par[k] + 0x10, &off, 2) && coop_rd(vals + off, out, 4);
}
// (the mismatch checker's record "tx", coop_check.c) how many of its materials have a texture, and of each the value its
// model shows and the texture's number that is in this game's table (-1 none). Nothing for an enemy not looked up.
int coop_enemy_tex_shown(const EnCell *m, float place[3], int num[3]) {
    int n = 0;
    for (; m && n < 3 && tex_shown(m, n, &place[n]); n++) num[n] = tex_number(place[n]);
    return n;
}
static int tex_bb(uint64_t actor, int kind, int which, uint64_t *cell, uint64_t *lock, uint64_t *count, int32_t *v) {   // its blackboard's number (which 0) or kind (1)
    static const char *const keys[2][2] = {{"TerrainMaterial", "TerrainTextureIndex"}, {"Enemy_Golem_TerrainMaterial", "Enemy_Golem_TerrainTextureIndex"}};
    uint64_t bb = mem_bb(actor), sec = bb_sec(BBT_S32);
    int ix = bb ? bb_idx(bb, (uint32_t)sec, murmur3(keys[kind == 2][which])) : -1;
    uint64_t vals = ix >= 0 ? coop_rd_ptr(bb + sec + 8) : 0, lk = ix >= 0 ? coop_rd_ptr(bb + sec + 0x48) : 0, cn = ix >= 0 ? coop_rd_ptr(bb + sec + 0x58) : 0;
    *cell = vals ? vals + 4ull * (uint64_t)ix : 0, *lock = lk ? lk + (uint64_t)ix : 0, *count = cn ? cn + (uint64_t)ix : 0;
    return *cell && coop_rd(*cell, v, 4);
}
// A Pebblit's blackboard has neither key [read: its pack]: the node's own two outputs (node+0x20 the kind, +0x28 the
// number, each a pointer with flags in its low two bits), where its model shows that number.
static int tex_node(uint64_t actor, int32_t *num, int32_t *kind) {
    uint64_t un = coop_rd_ptr(brain_bsa(actor) + 0x1e0), arr = un ? coop_rd_ptr(un + 8) : 0, unit = arr ? coop_rd_ptr(arr + 6 * 8) : 0;
    uint64_t ctrl = unit ? coop_rd_ptr(unit + 0x18) : 0, list = ctrl ? coop_rd_ptr(ctrl + 0x20) : 0, inst = list ? coop_rd_ptr(list) : 0, tab = inst ? coop_rd_ptr(inst + 0x68) : 0;
    uint32_t n = 0;
    if (!tab || !coop_rd(inst + 0x60, &n, 4) || n <= 3) return 0;
    uint64_t nd = coop_rd_ptr(tab + 8ull * 3);
    if (!nd || coop_rd_ptr(nd) != MOD_MAIN_BASE + VT_MIMIC_GOLEM) return 0;
    uint64_t pk = coop_rd_ptr(nd + 0x20) & ~3ull, pn = coop_rd_ptr(nd + 0x28) & ~3ull;
    return pk && pn && coop_rd(pk, kind, 4) && coop_rd(pn, num, 4);
}
static uint16_t tex_word(int32_t num, int32_t kind) { return num < 0 || num > 254 || kind < 0 || kind > 253 ? 0 : (uint16_t)(num | (1 + kind) << 8); }
// (the game that runs it, phase 0) what it was painted with
static uint16_t tex_of(Cpu *c, uint64_t actor, const char *name, EnCell *m) {
    int k = tex_kind(name);
    int32_t st = 0;
    if (!k || !coop_rd(actor + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 5 || !tex_look(c, actor, m, k)) return 0;   // (an arm asleep in its reserve states nothing)
    if (m->tex_keep) return m->tex_keep;
    uint64_t a, b, d;
    int32_t num = -1, kind = -1;
    float at = -1, sh = -2;
    if (k == 3) return tex_node(actor, &num, &kind) && num >= 0 && num <= 254 && tex_place(num, &at) && tex_shown(m, 0, &sh) && at == sh ? tex_word(num, kind) : 0;
    if (!tex_bb(actor, k, 0, &a, &b, &d, &num) || !tex_bb(actor, k, 1, &a, &b, &d, &kind)) return 0;
    return tex_word(num, kind);
}
// (its own thread, before its calc) painted with that word, by the calls its own graph makes, when its model shows another
static void tex_paint(Cpu *c, uint64_t actor, EnCell *m, const char *name, uint16_t w, const char *why) {
    int k = tex_kind(name), num = w & 0xff, kind = (w >> 8) - 1;
    float at = 0, sh = 0;
    uint64_t mgr = tex_mgr();
    if (!w || kind < 0 || !mgr || !tex_look(c, actor, m, k) || !tex_place(num, &at)) return;
    int off = 0, n = 0;
    float first = -1;
    for (; n < 3 && tex_shown(m, n, &sh); n++) { if (!n) first = sh; if (sh != at) off = 1; }
    for (int i = 0; i < 2; i++) {   // (its blackboard's two numbers, as its graph's setter writes one: a locked key is left)
        uint64_t cell, lock, count;
        int32_t is = 0, want = i ? kind : num;
        uint8_t lk = 0, cn = 0;
        if (!tex_bb(actor, k, i, &cell, &lock, &count, &is) || is == want || (lock && coop_rd(lock, &lk, 1) && (lk & 1))) continue;
        memcpy((void *)(uintptr_t)cell, &want, 4);
        if (count && coop_rd(count, &cn, 1)) cn++, memcpy((void *)(uintptr_t)count, &cn, 1);
    }
    if (!n || (!off && m->tex_put == w)) return;
    m->tex_put = w;
    if (off) {
        __uint128_t v0 = c->v[0];
        float f = (float)num;
        uint32_t bits;
        memcpy(&bits, &f, 4);
        for (int i = 0; i < (k == 1 ? n : 1); i++) {
            c->v[0] = bits;
            if (k == 1) coop_guest_call(c, MOD_MAIN_BASE + FN_TEX_MAT, mgr, m->tex_unit, (uint64_t)(uint32_t)m->tex_mat[i], 0);
            else coop_guest_call(c, MOD_MAIN_BASE + FN_TEX_ALL, mgr, m->tex_unit, 0, 0);
        }
        c->v[0] = v0;
    }
    {   // (the node OneshotXLinkSetPropertyS32's calc, of a node with that actor, key and value: it reads nothing else of it)
        static __thread uint64_t node[8], inst[2], ip[0x40];
        static __thread int32_t val;
        static const char key[] = "\xe3\x83\x86\xe3\x82\xaf\xe3\x82\xb9\xe3\x83\x81\xe3\x83\xa3\xe3\x82\xbf\xe3\x82\xa4\xe3\x83\x97";   // ("TextureType", as the graphs name it)
        static __thread const char *kp;
        kp = key, val = kind;
        memset(node, 0, sizeof node);
        ip[0x1f8 / 8] = actor, inst[1] = (uint64_t)(uintptr_t)ip, node[1] = (uint64_t)(uintptr_t)inst;
        node[4] = (uint64_t)(uintptr_t)&kp, node[6] = (uint64_t)(uintptr_t)&val;
        coop_guest_call(c, MOD_MAIN_BASE + FN_XL_S32, (uint64_t)(uintptr_t)node, 0, 0, 0);
    }
    float now = -1;
    tex_shown(m, 0, &now);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 200)
        rt_log("coop: en: tex: %s %llx (%s): texture %d, kind %d: its model showed %.0f, shows %.0f (the place of that texture here %.0f)", name, (unsigned long long)actor, why, num, kind, first, now, at);
}
// Every frame until a copy was given what its owner states, then each 8th; each frame for one taken over, whose own graph
// paints it anew at a moment this does not know.
static void tex_step(Cpu *c, uint64_t actor, EnCell *m, int copy) {
    char nm[48];
    int k = tex_kind(coop_actor_name(actor, nm, sizeof nm));
    uint16_t w = k ? copy ? m->show_tex : m->tex_keep : 0;
    if (k && copy && (!m->tex_unit || !((coop_sess_frame_no() + (uint32_t)(m - en_map)) & 7))) tex_look(c, actor, m, k);   // (for the record, painted or not)
    if (k == 2 && copy && !w) {   // (an arm just prepared: its own blackboard, before its owner's state comes)
        uint64_t a, b, d;
        int32_t num = -1, kind = -1;
        if (tex_bb(actor, k, 0, &a, &b, &d, &num) && tex_bb(actor, k, 1, &a, &b, &d, &kind)) w = tex_word(num, kind);
    }
    if (w && (!copy || m->tex_put != w || !((coop_sess_frame_no() + (uint32_t)(m - en_map)) & 7))) tex_paint(c, actor, m, nm, w, copy ? "a copy, its owner's" : "run here, kept from its old owner");
}


// ---- The take-over resumes the owner's step (cause D, every family; research enemy/gaps/R73) -------------------------
// An enemy's brain verb runs a container of action sequences (S = BSA+0x1a88, the scheduler; its running record
// [S+0xb80], a 0x120-byte sequence object whose +0x118 (s8) is its index in the container and +0x11a the brain verb it
// belongs to). The take-over stops and starts this game's scheduler (R52 layer 3, below), and the next tick picks the
// verb's record through main+0x46f770(S, ctx, start), always with start 0 on that path [read: R73 2]. For a container
// whose steps run one after the other (PlaySequentially: the Molduga's EnemyDiscovered, [0] Turn then SwimFast, [1]
// Jump, [2] Stop) that is its first step, whatever step its owner was on: taken over mid-leap, the Molduga turned and
// its controller took it down to the sand at 82 to 200 m/s (build/mold-bb2, 2026-11-22). So the owner states the index
// (EnState.sidx), and at a take-over the new owner gives the picker that start once, after its owner's controller move
// state and velocity are written (cct_write: what sets the fall's speed is native and not read, R73's addendum; with
// the owner's the controller does not start from a copy's standstill). The record's own graph starts at its root, so
// its local state restarts [read: R73 3]. For a container that tests conditions the scan starts there, so it moves on,
// never back. It had a setting, off, until 2026-11-30.
static int8_t sidx_of(uint64_t actor) {
    uint64_t bsa = brain_bsa(actor), rec = bsa ? coop_rd_ptr(bsa + 0x1a88 + 0xb80) : 0;
    uint32_t vb = 0;
    uint8_t rv = 0;
    int8_t ix = -1;
    if (!rec || !coop_rd(bsa + 0x58, &vb, 4) || !coop_rd(rec + 0x11a, &rv, 1) || rv != (uint8_t)vb || !coop_rd(rec + 0x118, &ix, 1)) return -1;
    return ix;
}
// Its character controller's gravity, by the controller's own getter: K = [cct wrapper+8] (the chain of
// coop_enemy_act.c en_act_cct_read), its vtable +0x1f8 returning the vector's address, which the node
// QueryPhysicsCctGetGravity reads (main+0x26daf74); OneShotPhysicsCctSetGravity gives a new one to +0x200 (main+0x2554e30)
// [read]. The address is asked once per controller and kept. 1: read.
static uint64_t cct_k(uint64_t actor) {
    uint64_t ph = coop_rd_ptr(en_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
    return cct ? coop_rd_ptr(cct + 8) : 0;
}
// (K's vtable, before its slots +0xc0, +0x1f8 and +0x200 are called: one of the character controllers' vtables listed
// here, as main offsets; another is not called, and said once. The game's own nodes call the slots through the same
// chain with no test of their own (main+0x26daf74 [read]); this guards against the chain reaching another object. While
// the list is empty, every vtable seen is said once and let through.)
// main+0x392b7d8: the one vtable every Bokoblin camp enemy's K had in both games (build/hard1, 2026-11-22); in the data
// it starts after the two zero words that end the one before it, its +0xc0 (main+0x27820) takes the matrix to its own
// +0x248, its +0x1f8 (main+0x298f418) returns [K+0x20]+0x238, and its +0x200 (main+0x298f424) is a function [read].
// The list is whole as far as read and seen (2026-11-25): the getter and setter at +0x1f8 and +0x200 (main+0x298f418,
// main+0x298f424) are referenced from this one vtable only, none of its own methods (its +0x8, +0x20 and others) from any
// other, and in 355 game logs of the tours and surveys (every family they ran) no other character controller's vtable was
// ever seen here, where each new one is said once, listed or not [read: Ghidra's references; seen: the logs]. So every
// enemy with a character controller has this class; an enemy without one (its shape is not a character controller's:
// en_act_cct_read) is given no move state or place at a take-over, counted by name below (cct_none_note).
// Each vtable is counted as seen and as let through, in a line every 30 s (cct_vt_report).
static const uint32_t cct_vt_known[] = { 0x392b7d8 };
static _Atomic uint64_t cct_vt_seen[16];
static _Atomic uint32_t cct_vt_n[16], cct_vt_okn[16];
static int cct_vt_ok(uint64_t vt, const char *what) {
    uint32_t off = vt > MOD_MAIN_BASE && vt - MOD_MAIN_BASE < 0x4000000 ? (uint32_t)(vt - MOD_MAIN_BASE) : 0;
    int listed = 0, any = 0;
    for (size_t i = 0; i < sizeof cct_vt_known / sizeof *cct_vt_known; i++) any |= cct_vt_known[i] != 0, listed |= off && cct_vt_known[i] == off;
    int ok = listed || !any;
    for (int i = 0; i < 16; i++) {
        uint64_t s = atomic_load(&cct_vt_seen[i]);
        if (s == vt) { atomic_fetch_add(&cct_vt_n[i], 1); if (ok) atomic_fetch_add(&cct_vt_okn[i], 1); break; }
        if (!s && atomic_compare_exchange_strong(&cct_vt_seen[i], &s, vt)) {
            atomic_fetch_add(&cct_vt_n[i], 1);
            if (ok) atomic_fetch_add(&cct_vt_okn[i], 1);
            rt_log("coop: en: cct: a character controller's vtable %llx (main+0x%x) at its %s: %s", (unsigned long long)vt, off, what,
                   listed ? "known" : any ? "NOT known: its slots not called" : "seen (no list yet): called");
            break;
        }
        if (s == vt) break;
    }
    return ok;
}
// (an enemy taken over with no character controller's shape: by name, the first 16 names, counted)
static struct { char nm[40]; _Atomic uint32_t n; } cct_none[16];
static void cct_none_note(uint64_t actor) {
    char nm[40];
    coop_actor_name(actor, nm, sizeof nm);
    for (int i = 0; i < 16; i++) {
        if (!cct_none[i].nm[0]) { snprintf(cct_none[i].nm, sizeof cct_none[i].nm, "%s", nm); atomic_fetch_add(&cct_none[i].n, 1); return; }
        if (!strcmp(cct_none[i].nm, nm)) { atomic_fetch_add(&cct_none[i].n, 1); return; }
    }
}
void cct_vt_report(void) {   // (phase 0, from the shots line's beat: every 30 s)
    static uint64_t last;
    uint64_t now = plat_now_ns();
    if (now - last < 30000000000ull) return;
    last = now;
    char b[600];
    int k = 0;
    for (int i = 0; i < 16 && k < (int)sizeof b - 80; i++) {
        uint64_t v = atomic_load(&cct_vt_seen[i]);
        if (v) k += snprintf(b + k, sizeof b - k, "%smain+0x%llx seen %u, let through %u", k ? "; " : "", (unsigned long long)(v - MOD_MAIN_BASE), atomic_load(&cct_vt_n[i]), atomic_load(&cct_vt_okn[i]));
    }
    char nb[600];
    int j = 0;
    for (int i = 0; i < 16 && cct_none[i].nm[0] && j < (int)sizeof nb - 60; i++) j += snprintf(nb + j, sizeof nb - j, "%s%s %u", j ? ", " : "", cct_none[i].nm, atomic_load(&cct_none[i].n));
    if (k || j) rt_log("coop: en: cct: controllers' vtables: %s; taken over with no character controller (no move state or place given): %s", k ? b : "none seen", j ? nb : "none");
}
// ---- The controller's state at a take-over ---------------------------------------------------------------------------
// A copy's actor and body are put where its owner's stream says, but its character controller keeps a place of its own
// (its body made static, its state the air's). Taken over, the new owner's first calc started from that: a Talus that
// stood still dipped 1.01 m in its first own frame and its controller pushed it back up at 60 m/s the next, 0.17 m
// aside; its old owner's copy showed both (the survey's gate batch 4). Its place is not what it lacks: every put of a
// copy gives it, ForceSetMatrix (main+0x45ce70) calling K's vtable +0xc0 with the put's matrix where the controller's
// body is the main body [read 2026-11-30], and giving it once more before the first calc did that again and cleared its
// ground contact once more. What it lacks is its owner's state. So the
// controller is given its owner's move state and velocity. They came only in resume_arm: placed while still in the
// copy's air state, an
// enemy taken over mid-move stepped about 1 m in its first own calc (survey build/gate6: a Chuchu_Electric in its Jump 0.97 m, its controller at vy -6.62; a
// Zonau_Golem_Dark in AttackBeamSwingB 0.99 m, (-0.8, -17, -57) m/s, its controller then vy -16.12, the speed that closes
// a 1 m gap in a frame), while every take-over placed in the ground's or the hover's state stood (PLAN.md, "The
// take-over pops"). The controller's block around both writes is logged for the first take-overs from the air's
// state (its data D = [K+0x18]: the matrix at D+0xa0, rows of four, and the vectors at D+0xf8 and D+0x104; R73).
static uint64_t cct_k(uint64_t actor);
// (No take-over writes the owner's controller gravity: no enemy family's graphs hold OneShotPhysicsCctSetGravity, the
// only one-shot that sets it, and the only gravity node, the Stal families' ExecuteBoneEnemyCommonUpdateCCGravityScale,
// is an Execute node of their smash module [read: research enemy/gaps/R19-data/nodes_all_families.tsv]. The write
// built for it was removed as code that never acts; the gravity is read and stated only for
// the resume's air write.)
static int cct_gravity(Cpu *c, uint64_t actor, float g[3]);
static void cct_say(const char *when, uint64_t actor) {
    uint64_t k = cct_k(actor), d = k ? coop_rd_ptr(k + 0x18) : 0;
    float mx[12] = {0}, v1[3] = {0}, v2[3] = {0};
    uint8_t ci = 0;
    float v[3];
    int en_act_cct_read(uint64_t actor, uint8_t *idx, float vel[3]);   // coop_enemy_act.c
    if (!d || !en_act_cct_read(actor, &ci, v) || !coop_rd(d + 0xa0, mx, sizeof mx) || !coop_rd(d + 0xf8, v1, 12) || !coop_rd(d + 0x104, v2, 12)) return;
    int en_act_cct_rot(uint64_t actor);   // coop_enemy_act.c
    rt_log("coop: en: place: %llx %s: move state %u, rotate type %d; D+0xa0 rows %.2f %.2f %.2f %.2f | %.2f %.2f %.2f %.2f | %.2f %.2f %.2f %.2f; D+0xf8 %.2f %.2f %.2f; D+0x104 %.2f %.2f %.2f",
           (unsigned long long)actor, when, ci & 3, en_act_cct_rot(actor), mx[0], mx[1], mx[2], mx[3], mx[4], mx[5], mx[6], mx[7], mx[8], mx[9], mx[10], mx[11], v1[0], v1[1], v1[2], v2[0], v2[1], v2[2]);
}
static void cct_place(Cpu *c, uint64_t actor, EnCell *m) {
    int en_act_cct_read(uint64_t actor, uint8_t *idx, float vel[3]);   // coop_enemy_act.c
    uint8_t ci = 0;
    float v[3];
    int say = 0;
    { uint8_t c0 = 0; float v0[3]; if (!en_act_cct_read(actor, &c0, v0)) cct_none_note(actor); }   // (counted by name: cct_vt_report)
    // (its owner's move state and velocity; the controller's state and rotate type are the owner's mode as much as its
    // keys are)
    if (en_act_cct_read(actor, &ci, v)) {
        static _Atomic int said_air;
        say = (ci & 3) == 1 && atomic_fetch_add(&said_air, 1) < 24;
        if (say) cct_say("taken over from the air's state, before its owner's state", actor);
        void en_act_cct_put(Cpu *c, uint64_t actor, EnCell *m);   // coop_enemy_act.c
        int en_act_cct_rot(uint64_t actor);   // coop_enemy_act.c
        int free_in = (m->show_cct & 0x83) == 0x82, rt0 = en_act_cct_rot(actor);
        en_act_cct_put(c, actor, m);
        if (say) cct_say("given its owner's state and velocity", actor);
        if (free_in) {   // (into its owner's Free: the cling given, and the controller's move up direction, not given, said)
            uint64_t k = cct_k(actor), vt = k ? coop_rd_ptr(k) : 0, get = vt && cct_vt_ok(vt, "up direction") ? coop_rd_ptr(vt + 0x50) : 0;
            float up[3] = {0, 0, 0}, rm[9] = {0};
            uint64_t at = 0;
            if (get) {
                uint64_t x[31], sp = c->sp, pc = c->pc;
                memcpy(x, c->x, sizeof x);
                at = coop_guest_call(c, get, k, 0, 0, 0);
                memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
            }
            if (at) coop_rd(at, up, 12);
            coop_rd(actor + COOP_ACTOR_ROT, rm, 36);
            uint8_t c2 = 0;
            float v2[3];
            en_act_cct_read(actor, &c2, v2);
            static _Atomic int said_free;
            int en_act_cct_rot_dump(uint64_t actor, char *out, int n);   // coop_enemy_act.c
            char rb[200];
            en_act_cct_rot_dump(actor, rb, sizeof rb);
            if (atomic_fetch_add(&said_free, 1) < 40)
                rt_log("coop: en: place: %llx taken over into its owner's Free (stated %02x): move state %u now, rotate type %d -> %d; its move up direction %.2f %.2f %.2f, its drawn up axis %.2f %.2f %.2f; rotate block +0x30.. %s",
                       (unsigned long long)actor, m->show_cct, c2 & 3, rt0, en_act_cct_rot(actor), up[0], up[1], up[2], rm[1], rm[4], rm[7], rb);
        }
    }
}
// (asked each time, not kept: it is called from phase 0 under the enemy lock, for the owner's state, and from an
// actor's own calc thread, leap_write, without it; and a controller freed and another made at its address kept the
// old answer)
static int cct_gravity(Cpu *c, uint64_t actor, float g[3]) {
    int en_act_cct_read(uint64_t actor, uint8_t *idx, float vel[3]);   // coop_enemy_act.c
    uint8_t ci = 0;
    float v[3];
    if (!en_act_cct_read(actor, &ci, v)) return 0;   // (a character controller's shape: its state machine and velocity block, a move state 0 to 2)
    uint64_t k = cct_k(actor), vt = k ? coop_rd_ptr(k) : 0, fn = vt && cct_vt_ok(vt, "gravity") ? coop_rd_ptr(vt + 0x1f8) : 0;
    if (!fn) return 0;
    uint64_t x[31], sp = c->sp, pc = c->pc;
    memcpy(x, c->x, sizeof x);
    uint64_t at = coop_guest_call(c, fn, k, 0, 0, 0);
    memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
    return at && coop_rd(at, g, 12) && isfinite(g[0]) && isfinite(g[1]) && isfinite(g[2]);
}
// (taken over in the air, the frames after its first tick: the jump its action entered afresh in that tick launched or
// fell from where its copy was, research R73 addenda 2 and 3, so its owner's gravity goes back through the controller's
// setter and its owner's velocity after it; the jump's own steps follow the velocity, R73 addendum 3. Three frames.)
static void leap_write(Cpu *c, uint64_t actor, EnCell *m) {
    uint32_t f = coop_sess_frame_no();
    if (f < m->lp_frame) return;
    m->lp_left--;
    uint64_t k = cct_k(actor), vt = k ? coop_rd_ptr(k) : 0, set = vt && cct_vt_ok(vt, "gravity setter") ? coop_rd_ptr(vt + 0x200) : 0;
    float g0[3] = {0, 0, 0}, v0[3] = {0, 0, 0};
    uint8_t ci = 0;
    int en_act_cct_read(uint64_t actor, uint8_t *idx, float vel[3]);   // coop_enemy_act.c
    cct_gravity(c, actor, g0), en_act_cct_read(actor, &ci, v0);
    if (set && (m->show_cct & 0x20)) {   // (not with a state that does not say it read the gravity: its 0 0 0 would stay)
        _Alignas(16) float gv[4] = {m->show_cgrav[0], m->show_cgrav[1], m->show_cgrav[2], 0};
        uint64_t x[31], sp = c->sp, pc = c->pc;
        memcpy(x, c->x, sizeof x);
        coop_guest_call(c, set, k, (uint64_t)(uintptr_t)gv, 0, 0);
        memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
    }
    void en_act_cct_put(Cpu *c, uint64_t actor, EnCell *m);   // coop_enemy_act.c
    en_act_cct_put(c, actor, m);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 60)
        rt_log("coop: en: resume: %llx after its first tick: its controller's gravity %.2f %.2f %.2f and velocity y %.2f (move state %u) given its owner's %.2f %.2f %.2f and %.2f",
               (unsigned long long)actor, g0[0], g0[1], g0[2], v0[1], ci & 3, m->show_cgrav[0], m->show_cgrav[1], m->show_cgrav[2], m->show_cvel[1]);
}
// (an entry per enemy, at its place in en_tab: a camp taken over at once has each its own, and no two calc threads one)
static struct { _Atomic uint64_t sched; int8_t idx; uint8_t verb; uint32_t until; uint64_t actor; } resume_tab[EN_N];
static void resume_arm(Cpu *c, uint64_t actor, EnCell *m, uint64_t bsa) {
    void en_act_cct_put(Cpu *c, uint64_t actor, EnCell *m);   // coop_enemy_act.c
    int8_t ix = m->show_sidx;
    uint32_t vb = 0;
    m->lp_left = 0;   // (nothing left of a take-over before this one)
    if (!bsa || !coop_rd(bsa + 0x58, &vb, 4)) return;
    en_act_cct_put(c, actor, m);
    if ((m->show_cct & 0xb3) == 0xa1)   // (its owner's in the air, its body not static: written again after the first tick, below)
        m->lp_frame = coop_sess_frame_no() + 1, m->lp_left = 3;
    else if ((m->show_cct & 0x80) && (m->show_cct & 3) != 0) {   // (in the air or jumping by its owner's statement, and not written: why)
        static _Atomic int said_air;
        if (atomic_fetch_add(&said_air, 1) < 40)
            rt_log("coop: en: resume: %llx taken over with its owner's controller in move state %u (stated %02x), its gravity stated %.2f %.2f %.2f, its velocity y %.2f: not written after the first tick",
                   (unsigned long long)actor, m->show_cct & 3, m->show_cct, m->show_cgrav[0], m->show_cgrav[1], m->show_cgrav[2], m->show_cvel[1]);
    }
    if (ix <= 0 || vb != m->show_verb) {   // (its owner on its first step, none, or another verb: the restart's pick is already that)
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: resume: %llx taken over: its owner's step %d of verb %u, this brain's verb %u: nothing to resume", (unsigned long long)actor, ix, m->show_verb, vb);
        return;
    }
    int k = atomic_load_explicit(&m->en, memory_order_relaxed);
    if (k < 0 || k >= EN_N) return;
    // (an older entry of the same scheduler, a take-over before this one not yet picked or expired, goes: the hook takes
    // the first entry of its scheduler, which would be the older start)
    for (int i = 0; i < EN_N; i++) if (atomic_load_explicit(&resume_tab[i].sched, memory_order_relaxed) == bsa + 0x1a88) atomic_store(&resume_tab[i].sched, 0);
    resume_tab[k].idx = ix, resume_tab[k].verb = (uint8_t)vb, resume_tab[k].until = coop_sess_frame_no() + 30, resume_tab[k].actor = actor;
    atomic_store(&resume_tab[k].sched, bsa + 0x1a88);
}
// The picker's entry (main+0x46f770; x0 the scheduler, x2 the start index): an armed scheduler's first pick from 0
// starts at its owner's index instead, when that index is within the container of the verb it is armed for.
int en_take_resume_hook(Cpu *c) {
    { int moves_seq_pick(Cpu *c); if (moves_seq_pick(c)) return 1; }   // (the move tour's sequence, coop_enemy_act.c)
    uint64_t sched = c->x[0];
    if ((uint32_t)c->x[2] != 0) return 0;   // (w2: an int)
    for (int i = 0; i < EN_N; i++) {
        if (atomic_load_explicit(&resume_tab[i].sched, memory_order_relaxed) != sched) continue;
        uint64_t bsa = sched - 0x1a88;
        uint32_t vb = 0, n = 0;
        int late = coop_sess_frame_no() > resume_tab[i].until;
        // (a pick under another verb is not this one's: kept armed for the pick under its owner's verb, till too late.
        // A Bokoblin_Guard_Middle's new owner first picked with its brain's verb still 0, which spent the resume before
        // its owner's verb came: "verb 0, NOT its owner's, step 5 of 0" (the survey's gate batch 3, the Horablin place))
        if (!late && coop_rd(bsa + 0x58, &vb, 4) && vb != resume_tab[i].verb) break;
        int ok = !late && vb == resume_tab[i].verb && vb < 0x3a;
        uint64_t cont = ok ? coop_rd_ptr(sched + 0x58 + (uint64_t)vb * 0x30 + 0x20) : 0;
        ok = ok && cont && coop_rd(cont + 0x10, &n, 4) && resume_tab[i].idx < (int)n;
        if (ok) c->x[2] = (uint32_t)resume_tab[i].idx;
        static _Atomic int said;
        if (late) coop_rd(bsa + 0x58, &vb, 4);
        if (atomic_fetch_add(&said, 1) < 60) {
            if (late)   // (no pick under its owner's verb in the 30 frames: its brain held another, so the restart's pick stood)
                rt_log("coop: en: resume: %llx's resume expired: no pick under its owner's verb %u in 30 frames after its take-over (its brain's verb %u)", (unsigned long long)resume_tab[i].actor, resume_tab[i].verb, vb);
            else
                rt_log("coop: en: resume: %llx's first pick after its take-over: verb %u, %s step %d of %u", (unsigned long long)resume_tab[i].actor, vb, ok ? "its owner's" : "NOT its owner's (the container changed):", resume_tab[i].idx, n);
        }
        atomic_store(&resume_tab[i].sched, 0);
        break;
    }
    return 0;
}
static uint64_t brain_slot(uint64_t actor, int k) {
    uint64_t holder = coop_rd_ptr(en_comps(actor) + 0x4b0);
    return holder ? holder + 0x28 + (uint64_t)k * 0xe8 : 0;
}
static uint64_t brain_slot_actor(uint64_t slot) {
    uint8_t kind = 0;
    uint64_t ref;
    if (!slot || !coop_rd(slot + 0xe2, &kind, 1) || kind != 2 || !(ref = coop_rd_ptr(slot + 0x10))) return 0;
    return coop_rd_ptr(ref + 0x40);
}
static uint8_t brain_who(uint64_t ta) {   // (an actor as a player: 0 no one, 1 + that player's net id, 0xff some other actor)
    if (!ta) return 0;
    if (ta == coop_player_actor()) return (uint8_t)(1 + coop_net_id());
    for (int id = 0; id < 32; id++) if (coop_player_standin(id) == ta) return (uint8_t)(1 + id);
    return 0xff;
}
static void brain_read(uint64_t actor, uint8_t *verb, uint8_t *tgt) {
    uint64_t bsa = brain_bsa(actor), ta = brain_slot_actor(brain_slot(actor, 0));
    uint32_t v = 0;
    if (bsa) coop_rd(bsa + 0x58, &v, 4);
    *verb = v < 0xff ? (uint8_t)v : 0, *tgt = brain_who(ta);
}
// (test, the record's "tg" block, coop_check.c) Whom the enemy's brain names: its battle target (slot 0) and its noticed
// one (slot 6, noticed_hold's), each a player's net id as the record's "L<id>" names it, -1 no one, -2 some other actor.
// The behaviour matrix's nearer row judges a target change by these, not by the facing the pose sync carries
// whatever the slot holds (the lead's review of db445d9f7, 2026-11-26). 0 when it names no one in either.
int coop_enemy_target_players(uint64_t actor, int *tgt, int *ntc) {
    uint8_t v = 0, t = 0, n = brain_who(brain_slot_actor(brain_slot(actor, 6)));
    brain_read(actor, &v, &t);
    *tgt = t == 0 ? -1 : t == 0xff ? -2 : t - 1;
    *ntc = n == 0 ? -1 : n == 0xff ? -2 : n - 1;
    return t || n;
}
// An actor's link reference: the object the game's actor links point at ([ref+0x40] the actor, [ref+0x48] its id, which
// is the u32 at actor+0x10). The actor keeps a pointer to it; found by its content, once per call.
static uint64_t brain_ref_of(uint64_t actor) {
    uint32_t id = 0, rid = 0;
    if (!coop_rd(actor + 0x10, &id, 4)) return 0;
    for (int o = 0; o < 0x400; o += 8) {
        uint64_t p = coop_rd_ptr(actor + (uint64_t)o);
        if (p > 0x10000 && p != actor && coop_rd_ptr(p + 0x40) == actor && coop_rd(p + 0x48, &rid, 4) && rid == id) return p;
    }
    return 0;
}
static uint64_t inline_inst(uint64_t actor, uint64_t *ctrl_out);
// A copy's target holder's slot 6, the one its enemy noticed, names this game's actor of the player its owner's names.
// The battle-info component ([comps+0x140]) builds its flags afresh each frame (main+0x4f8328) and sets "Targeting"
// (+0x38 bit 0x100) when slot 0 holds an actor or, otherwise, when slot 6 holds anything; the presentation's start and
// end (main+0x4f8f90; a Molduga's: TargetingOrConfusing and InRange, main+0x4faf4c) are judged in the same call and
// set 0x400, which puts the boss bar up and takes the battle music. A Molduga fights from slot 6 with slot 0 empty
// (the tester's play, 2026-11-22: game A, running it after a take-over, flags 0x20 -> 0x520 with "slot 0: -"), and a
// copy, which runs no perception of its owner's player, had flags 0x20 against its owner's 0x520: no bar, no music.
// A copy that had run the enemy before kept its slot 6 and showed 0x520. Given at a change only; a stated "no one"
// after a player clears the slot (main+0x83be9c), once, so the copy's own perception keeps what it notices itself.
static void noticed_hold(Cpu *c, uint64_t actor, EnCell *m) {
    uint8_t n = m->show_ntc;
    if (n == m->ntc_done || !m->graph_started || n == 0xff) return;
    uint64_t holder = coop_rd_ptr(en_comps(actor) + 0x4b0), slot6 = brain_slot(actor, 6);
    if (!holder || !slot6) return;
    char an[48] = "", tn[48] = "";
    if (!n) {
        coop_guest_call(c, MOD_MAIN_BASE + FN_SLOT_CLEAR, holder, 6, 0, 0);
        m->ntc_done = 0;
        rt_log("coop: en: noticed: the copy %s %llx's slot 6 cleared: its owner's names no one now", coop_actor_name(actor, an, sizeof an), (unsigned long long)actor);
        return;
    }
    uint64_t want = n - 1 == coop_net_id() ? coop_player_actor() : coop_player_standin(n - 1), ref = want ? brain_ref_of(want) : 0;
    if (!want || !ref) return;   // (asked again next frame: the stand-in may not be made yet)
    if (brain_slot_actor(slot6) != want) {
        static __thread _Alignas(16) uint64_t link[4];
        static __thread _Alignas(16) uint8_t opts[16];
        uint32_t id = 0;
        coop_rd(want + 0x10, &id, 4);
        memset(link, 0, sizeof link), memset(opts, 0, sizeof opts);
        link[0] = coop_rd_ptr(slot6 + 8), link[1] = ref, memcpy(&link[2], &id, 4), opts[1] = 1;
        coop_guest_call(c, MOD_MAIN_BASE + FN_SLOT_FILL, slot6, (uint64_t)(uintptr_t)link, (uint64_t)(uintptr_t)opts, 0);
    }
    int ok = brain_slot_actor(slot6) == want;
    m->ntc_done = n;   // (one try a change: a refused fill is logged, not asked every frame)
    uint32_t f = 0;
    uint64_t bi = coop_rd_ptr(en_comps(actor) + 0x140);
    if (bi) coop_rd(bi + 0x38, &f, 4);
    rt_log("coop: en: noticed: the copy %s %llx's slot 6 %s %s, as its owner's names (its battle flags %08x before this frame's build)",
           coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, ok ? "given" : "NOT given", coop_actor_name(want, tn, sizeof tn), f);
}
static void slot_give(Cpu *c, uint64_t slot, uint64_t want) {   // a target slot filled with an actor, as the game's modules fill one
    static __thread _Alignas(16) uint64_t link[4];
    static __thread _Alignas(16) uint8_t opts[16];
    uint64_t ref = want ? brain_ref_of(want) : 0;
    uint32_t id = 0;
    if (!ref || !coop_rd(want + 0x10, &id, 4)) return;
    memset(link, 0, sizeof link), memset(opts, 0, sizeof opts);
    link[0] = coop_rd_ptr(slot + 8), link[1] = ref, memcpy(&link[2], &id, 4), opts[1] = 1;
    coop_guest_call(c, MOD_MAIN_BASE + FN_SLOT_FILL, slot, (uint64_t)(uintptr_t)link, (uint64_t)(uintptr_t)opts, 0);
}
// EnemyDiscovered (verb 6) reads whom the enemy noticed, slot 6, once, as its module is entered; with none it ends: a
// Molduga's (Sandworm.brain.EnemyDiscovered, node 13) resets the target slots (main+0x24f0a80) and gives up (verb 29),
// the other families' asks an idle verb. A Molduga fights in that verb by its ear, from slot 6 with slot 0 empty, and
// there slot 6 is a place, not an actor (node 23 writes the heard place into it each update), so its owner states no
// one in it and the copy's is cleared. Taken over in its leap, it gave the fight up in the air and swam off (t 60125.27
// of build/play-20261130-molduga, 60782 of -molduga-six) [read: the graph; seen: the held asks]. So a new owner whose
// slot 6 is empty in that verb names in it whom its old owner fought (slot 0), or, with no one there, this game's Link:
// the module then enters, and the ones it hears from here are this game's. With its owner's naming some other actor (0xff:
// an NPC, an animal, a Sage, which has no number to be told by) nothing is given: it noticed neither player.
static void discovered_give(Cpu *c, uint64_t actor, EnCell *m) {
    uint64_t s6 = brain_slot(actor, 6), want = 0;
    uint8_t kind = 0;
    if (m->show_verb != 6 || m->show_ntc == 0xff || !s6 || !coop_rd(s6 + 0xe2, &kind, 1) || kind) return;
    if (m->show_tgt && m->show_tgt != 0xff) want = m->show_tgt - 1 == coop_net_id() ? coop_player_actor() : coop_player_standin(m->show_tgt - 1);
    if (!want) want = coop_player_actor();
    if (!want) return;
    uint64_t x[31], sp = c->sp, pc = c->pc;
    memcpy(x, c->x, sizeof x);
    slot_give(c, s6, want);
    memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
    char an[48] = "", tn[48] = "";
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 60)
        rt_log("coop: en: noticed: %s %llx taken over in verb 6 with no one in its slot 6: %s %s", coop_actor_name(actor, an, sizeof an), (unsigned long long)actor,
               brain_slot_actor(s6) == want ? "given" : "NOT given", coop_actor_name(want, tn, sizeof tn));
}
static void brain_hold(Cpu *c, uint64_t actor, EnCell *m, const char *when);

// ---- One owner, two targets (docs/coop/two-player-fight.md section 5) -------------
// The game that runs an enemy knows the other player only as the stand-in, which its perception never senses (the Player's
// emitter is resident): its battle switch (SwitchBattleTargetIfNeeded) only ever sees this game's Link as a candidate
// and takes slot 0 back to it whenever the Link is no farther than slot 0's kept place and either that is beyond 15 m or
// the Link is within 20 degrees of its facing (main+0x1865f9c), so a stand-in held there did not stay. So on the owner,
// while slot 0 names a player, the mod chooses between this game's Link and each other player's stand-in: the nearer,
// changed only when the other is nearer by TWO_MARGIN_M and the last change is 3 s old (B.22's number), or at once when
// the chosen one is gone. The choice is written into slot 0 as a take-over's is (brain_hold: main+0xa70a1c), and the
// battle switch's one door, the adopter main+0x1866bf4 (every switch of slot 0 in battle goes through it: it writes slot 0
// from the parked entry's link through main+0x1859ce0), refuses a player that is not the choice (en_two_adopt_hook: it
// returns 3, "not usable", without the write). An enemy that fights no player (0 or another actor in slot 0) is the
// game's own business. The copies need nothing: STATE names the player, and a copy's slot 0 there is that player's Link.
// Two players within TWO_SIDE_M of each other are one place to an enemy (follow mode holds both Links there), so the
// choice is the game's own then: whom slot 0 names is the choice, a blow of the other moves nothing, and the game's
// switch between the two is taken. With a stand-in in slot 0 the game's switch parks this game's Link, and a parked one
// asks the running action sequence to end (BSA+0x21), so a choice held against it there would only cut the enemy's
// moves short (two-player-fight.md section 12).
#define TWO_MARGIN_M 4.0f
#define TWO_SIDE_M 2.0f
#define TWO_WRITE_FRAMES 30   // (slot 0 is written for the owner's choice or a put-back no more often than this, the two together)
_Atomic uint32_t en_two_taken;   // (the game's switches taken, the two players standing together)
_Atomic uint32_t en_two_changes, en_two_refused, en_two_held, en_two_written, en_two_noticed, en_two_calls, en_two_calls_player, en_two_struck, en_two_struck_held, en_two_struck_back;
// The struck turn (two-player-fight.md section 6, "the struck flinch"): a blow of another player's on an enemy run here
// reaches it whole (coop_enemy_hit.c "Blows whole": its own calculator and reaction selector take it, both attacker
// handles the striker's stand-in), so its flinch, knock-back and damage are its own [read: work-log.md, "the whole blows'
// flinches are the game's own"; seen: the Hinox play's blows added and taken]. But with one owner and two targets the
// enemy kept fighting the player the choice named, the nearer one, and the adopter refused the game's own turn to the
// striker, where a game alone turns a struck enemy on its attacker. Only the struck hand-over (coop_enemy.c, an offer to
// the striker's game while this game's Link is out of the fight) made it turn, at the price of an owner change. So a
// blow of another player's, newer than the last one weighed, makes that player the choice (held 3 s like any choice,
// then nearness again). And the same for this game's own Link: its blow on an enemy run here (the contact filter,
// coop_contact.c, which sees each contact whose attacker is this Link) is noted with its time, and the freshest blow of
// either player wins the choice, each blow weighed once, so an enemy no longer keeps its back to this game's Link
// while it strikes it. Counted.
// (a contact waits in several hit updates: a blow is one attack id; a contact with no id is one blow per half second)
void coop_enemy_two_own_blow(uint64_t actor, uint32_t aid) {
    EnCell *m = actor > 1 ? en_cell_of(actor) : NULL;
    if (!m) return;
    int st = atomic_load_explicit(&m->state, memory_order_relaxed);
    if (st == EM_FREE || st == EM_COPY || st == EM_NEW) return;   // (run here only: coop_enemy.c coop_enemy_role)
    uint64_t now = en_now(), last = atomic_load(&m->two_own_ns);
    if (aid ? aid == atomic_load(&m->two_own_aid) && now - last < 5 * SEC : now - last < SEC / 2) return;
    atomic_store(&m->two_own_aid, aid), atomic_store(&m->two_own_ns, now);
}   // (counted: changes of choice, refusals at the adopter, offers held back, writes of slot 0, enemies noticed by the other player only)
static uint64_t two_actor(uint8_t who) {   // (1 + net id: this game's Link, or that player's stand-in)
    if (!who || who == 0xff) return 0;
    return who - 1 == coop_net_id() ? coop_player_actor() : coop_player_standin(who - 1);
}
// (two players whose actors stand within TWO_SIDE_M of each other here: above)
static int two_side(uint8_t a, uint8_t b) {
    uint64_t pa = a != b ? two_actor(a) : 0, pb = pa ? two_actor(b) : 0;
    float p[3], q[3];
    if (!pb || !coop_rd(pa + COOP_ACTOR_POS, p, 12) || !coop_rd(pb + COOP_ACTOR_POS, q, 12)) return 0;
    float dx = p[0] - q[0], dy = p[1] - q[1], dz = p[2] - q[2];
    return dx * dx + dy * dy + dz * dz <= TWO_SIDE_M * TWO_SIDE_M;
}
// (the choice is cleared at every way out that does not end on a choice: an enemy that fights no player, a place not
// read, no player with an actor here; and at every bind, coop_enemy.c bind, so a choice from an earlier time as owner
// never comes back to refuse a fresh fight at the adopter)
int en_idle_here(uint64_t actor) {   // (an enemy run here that has noticed nobody: no target, nothing investigated; coop_enemy.c handover)
    uint64_t s0 = brain_slot(actor, 0), s6 = brain_slot(actor, 6);
    return s0 && s6 && !brain_slot_actor(s0) && !brain_slot_actor(s6);
}
static void two_choose(Cpu *c, uint64_t actor, EnCell *m) {
    uint8_t cur = brain_who(brain_slot_actor(brain_slot(actor, 0)));
    uint64_t now = en_now();
    uint32_t fr = coop_sess_frame_no();
    if (!cur || cur == 0xff) atomic_store(&m->two_choice, 0);   // (it fights no player: the game's own, unless the notice below)
    if (!cur) {
        // (noticed by the other player only: the stand-ins give off terror, and an idle enemy's terror notice,
        // ByAffiliationList state 8 (main+0x2748fcc), writes the source into slot 6 and asks brain verb 0x35,
        // UnidentifiedTerrorDiscovered, but never slot 0; the game's EnemyDiscovered takes slot 6 into slot 0 only by its id
        // in the sight list, where a stand-in never is (two-player-fight.md section 8). So with slot 0 empty, the verb 0x35
        // and slot 6 another player's stand-in, that stand-in is taken as the battle target by the same choice and write.
        // The verb is left to the game: whether its 0x35 graph then fights is not known yet)
        uint32_t v = 0;
        uint64_t bsa = brain_bsa(actor);
        uint8_t n6 = brain_who(brain_slot_actor(brain_slot(actor, 6)));
        if (bsa) coop_rd(bsa + 0x58, &v, 4);
        if (v == 0x35 && n6 && n6 != 0xff && n6 - 1 != coop_net_id()) {
            if (fr - m->two_note_frame < 30) return;   // (tried once a second at most, on its own clock: brain_hold logs each try)
            m->two_note_frame = fr;
            uint8_t gv = m->grace_verb, gt = m->grace_tgt;
            m->grace_verb = 0, m->grace_tgt = n6;
            brain_hold(c, actor, m, "noticed by the other player only");
            m->grace_verb = gv, m->grace_tgt = gt;
            if (brain_who(brain_slot_actor(brain_slot(actor, 0))) == n6) {
                atomic_store(&m->two_choice, n6), m->two_since_ns = now;
                atomic_fetch_add(&en_two_noticed, 1);
                static _Atomic int said;
                char an[48] = "";
                if (atomic_fetch_add(&said, 1) < 40)
                    rt_log("coop: en: two: %s %llx noticed by the other player only (verb 0x35, slot 6 player %u's stand-in): taken as its battle target",
                           coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, n6 - 1);
            }
            return;
        }
    }
    if (!cur || cur == 0xff) return;   // (cleared above)
    float ep[3];
    if (!coop_rd(actor + COOP_ACTOR_POS, ep, 12)) { atomic_store(&m->two_choice, 0); return; }
    uint8_t ch = atomic_load(&m->two_choice), best = 0;
    if (!ch) ch = cur, m->two_since_ns = now, atomic_store(&m->two_choice, ch);   // (its fight's first player: the game's)
    if (ch != cur && two_side(ch, cur)) ch = cur, m->two_since_ns = now, atomic_store(&m->two_choice, ch);   // (they stand together: the game's own)
    {   // (the freshest blow of either player: that player is the choice: above)
        int16_t ei = atomic_load(&m->en);
        const En *se = ei >= 0 && ei < EN_N && en_tab[ei].used ? &en_tab[ei] : NULL;
        uint64_t hn = se ? se->hit_by_ns : 0, on = atomic_load(&m->two_own_ns);
        int hb = se ? se->hit_by : -1, me = coop_net_id();
        if (!(hn && hb >= 0 && hb != me && hb < 32)) hn = 0;
        if (!(me >= 0 && me < 32)) on = 0;
        uint64_t bn = on > hn ? on : hn;   // (the later of the two)
        int by = on > hn ? me : hb;
        if (bn && bn > m->two_struck_ns && now >= bn && now - bn < 5 * SEC) {
            uint8_t w = (uint8_t)(1 + by);
            m->two_struck_ns = bn;   // (each blow weighed once)
            if (w != ch && two_actor(w) && !two_side(w, ch)) {
                static _Atomic int said;
                char an[48] = "";
                if (atomic_fetch_add(&said, 1) < 60)
                    rt_log("coop: en: two: %s %llx struck by player %d%s: turns from player %u to its striker", coop_actor_name(actor, an, sizeof an),
                           (unsigned long long)actor, by, by == me ? " (this game's Link)" : "", ch - 1);
                ch = w, m->two_since_ns = now, atomic_store(&m->two_choice, ch);
                atomic_fetch_add(by == me ? &en_two_struck_back : &en_two_struck, 1);
            }
        }
    }
    float bd = 1e30f, cd = 1e30f;
    for (int id = 0; id <= COOP_MAX_PLAYERS && id < 32; id++) {   // (net ids are 1 to COOP_MAX_PLAYERS)
        uint64_t a = two_actor((uint8_t)(1 + id));
        float p[3];
        if (!a || !coop_rd(a + COOP_ACTOR_POS, p, 12)) continue;
        float d = sqrtf((p[0] - ep[0]) * (p[0] - ep[0]) + (p[1] - ep[1]) * (p[1] - ep[1]) + (p[2] - ep[2]) * (p[2] - ep[2]));
        if (d < bd) bd = d, best = (uint8_t)(1 + id);
        if (1 + id == ch) cd = d;
    }
    if (!best) { atomic_store(&m->two_choice, 0); return; }   // (no player has an actor here now: no vanished player is held)
    int gone = cd >= 1e29f;   // (the chosen player has no actor here now: a stand-in not made, or gone)
    if (best && best != ch && (gone || (bd + TWO_MARGIN_M < cd && now - m->two_since_ns >= 3 * SEC))) {
        static _Atomic int said;
        char an[48] = "";
        if (atomic_fetch_add(&said, 1) < 60)
            rt_log("coop: en: two: %s %llx turns from player %u to player %u (%.1f m against %.1f m%s)", coop_actor_name(actor, an, sizeof an),
                   (unsigned long long)actor, ch - 1, best - 1, bd, cd < 1e29f ? cd : -1.f, gone ? ", the other gone" : "");
        ch = best, m->two_since_ns = now, atomic_store(&m->two_choice, ch);
        atomic_fetch_add(&en_two_changes, 1);
    }
    if (ch != cur && fr - m->two_try_frame >= TWO_WRITE_FRAMES) {   // (slot 0 names another player than the choice: the choice written, as a take-over's;
        // not tried again for TWO_WRITE_FRAMES, so a fill that keeps failing is not tried and logged every frame; counted
        // as a write only when slot 0 then names the choice)
        m->two_try_frame = fr;
        uint8_t gv = m->grace_verb, gt = m->grace_tgt;
        m->grace_verb = 0, m->grace_tgt = ch;
        brain_hold(c, actor, m, "the owner's choice");
        m->grace_verb = gv, m->grace_tgt = gt;
        if (brain_who(brain_slot_actor(brain_slot(actor, 0))) == ch) atomic_fetch_add(&en_two_written, 1);
    }
}
// The battle switch's adopter, main+0x1866bf4(module, args, entry, opts), at its entry: [args + 0x10] the enemy; the parked
// entry is as a target slot's head: the actor's serial at +0, its link at +8, so the link's reference is at +0x10 and its
// id at +0x18 ([reference+0x40] the actor, [reference+0x48] its id) [read: main+0x1859ce0 hands it whole to main+0x1d6fd50,
// which takes the link from +8]. Until 2026-11-30 the reference was read at +8, the link's vtable: no parked actor was ever
// known as a player, so nothing was refused, and slot 0 was written back and forth up to 31 times a second in a fight with
// both Links at one place [seen: the hand plays of 2026-11-29, the adopter's calls and our writes rising together].
// A player that is not the owner's choice is not adopted: nothing is written to slot 0, the entry is taken off the parked
// list as the adopter's own last step does (opts: byte 0 set, the key at +4; main+0x1859d98), and 2 is returned, the
// result of an update that switched nothing. 3 (as was returned) fails the module, and an entry left parked keeps
// asking the action sequence to end (main+0x1865a64). Together (two_side) the switch is taken and becomes the choice.
int en_two_adopt_hook(Cpu *c) {
    uint64_t actor = 0;
    if (!coop_rd(c->x[1] + 0x10, &actor, 8) || !actor) return 0;
    EnCell *m = en_cell_of(actor);
    if (!m) return 0;
    atomic_fetch_add(&en_two_calls, 1);   // (every call of the adopter on an enemy the mod knows: whether the door is reached at all)
    if (atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return 0;
    uint64_t ref = coop_rd_ptr(c->x[2] + 0x10);
    uint32_t id = 0, rid = 1;
    uint64_t ea = ref && coop_rd(c->x[2] + 0x18, &id, 4) && coop_rd(ref + 0x48, &rid, 4) && id == rid ? coop_rd_ptr(ref + 0x40) : 0;
    uint8_t who = brain_who(ea);
    if (!who || who == 0xff) return 0;   // (another actor: the game's switch goes on)
    atomic_fetch_add(&en_two_calls_player, 1);   // (and on one run here whose parked actor is a player)
    uint8_t ch = atomic_load(&m->two_choice);
    // (refused only while the choice is a player with an actor here now and slot 0 names a player: an enemy with slot 0
    // empty or on another actor takes whoever the game gives it, its own Link included, and the choice is made afresh)
    uint8_t s0 = brain_who(brain_slot_actor(brain_slot(actor, 0)));
    if (!ch || who == ch || !s0 || s0 == 0xff || !two_actor(ch)) return 0;
    int side = two_side(who, ch);
    uint8_t key_on = 0;
    uint32_t key = 0;
    if (coop_rd(c->x[3], &key_on, 1) && key_on) key_on = (uint8_t)coop_rd(c->x[3] + 4, &key, 4);
    static _Atomic int said[2];
    if (atomic_fetch_add(&said[side], 1) < 40) {
        // (what parked it: the module's tracker code at +0x420 (9 and 10 its nearness rule, 1 and 2 the last attacker, 5 to 8
        // the target judged bad), its step at +0x421, and, of the class EnemyCommonCommon's (vtable main+0x361e1f0), the
        // code at +0x870 of its handler main+0x18642c8 (2: the target has no game-balance record, as no stand-in has))
        char an[48] = "";
        uint8_t code = 0, step = 0, code2 = 0;
        coop_rd(c->x[0] + 0x420, &code, 1), coop_rd(c->x[0] + 0x421, &step, 1);
        int common = coop_rd_ptr(c->x[0]) == MOD_MAIN_BASE + 0x361e1f0 && coop_rd(c->x[0] + 0x870, &code2, 1);
        rt_log("coop: en: two: %s %llx: the game's switch to player %u %s (the owner's choice is player %u): code %u, step %u, handler %d, key %d, from main+%#llx",
               coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, who - 1, side ? "taken, the two stand together" : "refused at its adopter", ch - 1,
               code, step, common ? code2 : -1, key_on ? (int)key : -1, (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
    }
    if (side) {   // (the choice first: the owner's statement must not take it for a flicker, B.22)
        atomic_store(&m->two_choice, who), m->two_since_ns = en_now();
        atomic_fetch_add(&en_two_taken, 1);
        return 0;
    }
    if (key_on) {
        static __thread _Alignas(16) uint64_t un[2];
        un[0] = key, un[1] = actor;
        coop_guest_call(c, MOD_MAIN_BASE + 0x1859d98, (uint64_t)(uintptr_t)un, 0, 0, 0);
    }
    c->x[0] = 2;
    atomic_fetch_add(&en_two_refused, 1);
    return 1;
}

// The resident player's place (two-player-fight.md section 6, "nodes that read the resident player"). The AI query
// QueryGetResidentPlayerPos (main+0x2661614) takes this game's ResidentActorMgr's last entry (main+0x1fc9f6c), that is
// this game's Link, and writes its place (actor +0x2b4) to its output [node+0x20 & ~3] and true to its bool [node+0x28,
// main+0xaecd98] [read: Ghidra 2026-11-25]. Of all enemy graphs it is in two death modules: Chuchu.die.impl (15 Chuchu
// actors: their elemental burst takes 4 within 10 m of that place, 8 beyond) and the Frox's interruptdie (3 actors)
// [read: the enemy census, research enemy/tools census.pkl]. With two players an enemy fighting the other player still
// measured to this game's Link. So for an enemy run here whose choice (or, with none, slot 0) is another player whose
// stand-in is here, the query answers with that stand-in's place; anything else is the game's own. Counted.
_Atomic uint32_t en_two_ppos_asked, en_two_ppos_other;
#define FN_NODE_SET_VEC3 0xaece30  // (an AI node's vec3 output: [out & ~3] = the vector)
#define FN_NODE_SET_BOOL 0xaecd98  // (an AI node's bool output: the call the query makes with node+0x28)
// The player an enemy run here fights, for the queries that read this game's Link or camera: its choice, or with none
// slot 0's player, when that is another player whose stand-in is here (1 + its id); 0 when it is this game's Link or
// no player. *actor is the node's actor when that is an enemy run here, else 0. The node's actor is read as
// main+0x6bc918 reads it ([[[node+8]+8]+0x1f8]) but guarded: these queries are generic classes other graphs reach too.
static uint8_t two_node_other(uint64_t node, uint64_t *actor) {
    uint64_t ctrl = node > 0x10000 ? coop_rd_ptr(coop_rd_ptr(node + 8) + 8) : 0, a = ctrl ? coop_rd_ptr(ctrl + 0x1f8) : 0;
    EnCell *m = a > 0x10000 ? en_cell_of(a) : NULL;
    *actor = 0;
    if (!m) return 0;
    int st = atomic_load_explicit(&m->state, memory_order_relaxed);
    if (st == EM_FREE || st == EM_COPY || st == EM_NEW) return 0;   // (run here only)
    *actor = a;
    uint8_t who = atomic_load(&m->two_choice);
    if (!who || who == 0xff || !two_actor(who)) who = brain_who(brain_slot_actor(brain_slot(a, 0)));
    if (!who || who == 0xff || who - 1 == coop_net_id() || !two_actor(who)) return 0;   // (no player, or this game's Link: the game's own)
    return who;
}
int en_two_ppos_hook(Cpu *c) {
    uint64_t node = c->x[0], actor = 0;
    uint8_t who = two_node_other(node, &actor);
    if (!actor) return 0;
    atomic_fetch_add(&en_two_ppos_asked, 1);
    if (!who) return 0;
    uint64_t sa = two_actor(who), out = 0;
    float p[3], was[3];
    if (!sa || !coop_rd(node + 0x20, &out, 8) || !(out &= ~3ull) || !coop_rd(out, was, 12) || !coop_rd(sa + COOP_ACTOR_POS, p, 12)) return 0;
    memcpy((void *)(uintptr_t)out, p, 12);
    coop_guest_call(c, MOD_MAIN_BASE + FN_NODE_SET_BOOL, node + 0x28, 1, 0, 0);
    atomic_fetch_add(&en_two_ppos_other, 1);
    static _Atomic int said;
    char an[48] = "";
    if (atomic_fetch_add(&said, 1) < 30)
        rt_log("coop: en: two: %s %llx asked the resident player's place: answered with player %u's (its choice), not this game's Link's",
               coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, who - 1);
    return 1;
}

// A Lynel's move to the front of its target (SelectorMoveToCameraFrontXZ, vtable main+0x38ef118, 34 placements; PLAN.md
// D118). Its place is in front of this game's camera, and it counts as arrived only in this game's view, while its target's
// kind byte (the slot's +0x93) is the Player's 6: main+0x277682c and main+0x2776edc both ask main+0x2777214 first. For any
// other target the game has its own way: in front of where the target faces (the slot's +0x64, main+0x27773ec), no view
// asked [read: Ghidra]. A stand-in's kind is 6 too [seen: 3901 of 3902 lines of the plays], so a Lynel fighting the other
// player circled to the front of this game's camera. Its tick is run here with that slot's kind 0: the other Link's front.
// The slot is read by this actor's own AI alone, on this thread.
static __thread uint64_t tl_front_node;
static int two_front_tick(Cpu *c) {
    uint64_t node = c->x[0], actor = 0;
    if (tl_front_node == node) return 0;
    uint8_t who = two_node_other(node, &actor), kind = 0;
    uint32_t idx = 0;
    if (!who || !coop_rd(coop_rd_ptr(node + 0xa0) & ~3ull, &idx, 4) || idx > 0x11) return 0;
    uint64_t sl = brain_slot(actor, (int)idx), ta = brain_slot_actor(sl);
    if (!ta || ta != two_actor(who) || !coop_rd(sl + 0x93, &kind, 1) || kind != 6) return 0;
    static _Atomic int said;
    char an[48] = "";
    if (atomic_fetch_add(&said, 1) < 20)
        rt_log("coop: en: two: %s %llx moves to the front of player %u, not of this game's camera", coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, who - 1);
    *(volatile uint8_t *)(uintptr_t)(sl + 0x93) = 0;
    uint64_t was = tl_front_node;
    tl_front_node = node, c->pc = MOD_MAIN_BASE + 0x1920;
    rt_dispatch(c);
    tl_front_node = was;
    if (brain_slot_actor(sl) == ta && coop_rd(sl + 0x93, &kind, 1) && !kind) *(volatile uint8_t *)(uintptr_t)(sl + 0x93) = 6;
    return 1;
}

// The camera (two-player-fight.md section 11). Two AI queries read this game's camera:
// - QueryCameraGetGameCameraWorldPosition (main+0x2603630) takes the camera block at [[main+0x395e090]]: its Position
//   output [node+0x20] is the place its view matrix (+0x4380, 3x4) puts the eye at, its DIrZ [node+0x28] the vector at
//   +0x43d0, its bool [node+0x30] true [read: Ghidra 2026-11-25]. In enemy graphs it is the Octorok's spring-out
//   (OctarockBase_SpringOutPrepare: the Octorok comes up within 30 m of that place, turned by DIrZ's XZ) [read: the graph].
// - QueryCameraGetCameraWorldDirectionVector (main+0x260327c) finds the "3D" camera through [[main+0x395eea8]]+0x28 and
//   writes three rows of its matrix (obj +0x28, +0x8, +0x18) to [node+0x20], [node+0x28], [node+0x30], after clearing
//   its bool [node+0x38], which it sets once the camera is found [read: the machine code]. LookVector is the first: the
//   Wizzrobe's nocalcskip utility (inverted, a place before the camera) and a Hinox module (its dot with the line from
//   slot 0's place to its bone: "is it looked at") read it [read: the graphs].
// With two players an enemy run here fighting the other player still met this game's camera. So each game sends what
// both queries answer for its own camera (coop_cam_pack: the game's own two queries run on nodes of its own, in the
// state sent 30 times a second), and for an enemy run here whose choice (or slot 0) is another player whose stand-in
// is here, the queries answer with that player's camera, if its state is under a second old and in this game's map;
// anything else is the game's own. Not answered: the Lynel's move to the camera's front (its selector reads the block
// inline, with the view frustum) and the view tests (QueryUserPerceptionIsInsideSphere*). Counted.
_Atomic uint32_t en_two_cam_asked, en_two_cam_other;
#define CAM_POS_QUERY 0x2603630
#define CAM_DIR_QUERY 0x260327c
static __thread int tl_cam_own;   // (this thread runs the queries for coop_cam_pack: the hooks let them be)
void coop_cam_pack(Cpu *c, NetState *st) {
    static __thread _Alignas(16) uint64_t fk[8];
    static __thread _Alignas(16) float v[5][4];
    static __thread _Alignas(16) uint32_t ok[2];   // (the bool setter writes a byte at its pointer & ~3)
    uint64_t pc0 = c->pc, blk = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x395e090));
    uint64_t mgr = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x395eea8));
    tl_cam_own = 1;
    if (blk) {   // (Position, DIrZ, the bool: plain pointers, so the outputs' change mark is not touched)
        memset(fk, 0, sizeof fk), memset(v, 0, sizeof v), ok[0] = 0;
        fk[4] = (uint64_t)(uintptr_t)v[0], fk[5] = (uint64_t)(uintptr_t)v[1], fk[6] = (uint64_t)(uintptr_t)&ok[0];
        coop_guest_call(c, MOD_MAIN_BASE + CAM_POS_QUERY, (uint64_t)(uintptr_t)fk, 0, 0, 0);
        if (ok[0]) memcpy(st->cam_pos, v[0], 12), memcpy(st->cam_dirz, v[1], 12), st->cam_have |= 1;
    }
    if (mgr && coop_rd_ptr(mgr + 0x28)) {   // (the three vectors, then the bool at +0x38)
        memset(fk, 0, sizeof fk), memset(v, 0, sizeof v), ok[1] = 0;
        fk[4] = (uint64_t)(uintptr_t)v[2], fk[5] = (uint64_t)(uintptr_t)v[3], fk[6] = (uint64_t)(uintptr_t)v[4], fk[7] = (uint64_t)(uintptr_t)&ok[1];
        coop_guest_call(c, MOD_MAIN_BASE + CAM_DIR_QUERY, (uint64_t)(uintptr_t)fk, 0, 0, 0);
        if (ok[1]) for (int k = 0; k < 3; k++) memcpy(st->cam_look[k], v[2 + k], 12);
        if (ok[1]) st->cam_have |= 2;
    }
    tl_cam_own = 0;
    c->pc = pc0;
}
// (another player's camera as it sent it: its cam_have bits, 0 when old, in another map or not sent)
static uint32_t cam_of(uint8_t who, NetState *st) {
    uint64_t age = 0;
    uint16_t coop_map_here(void);
    if (!coop_net_remote(who - 1, st, &age) || age > SEC || st->map != coop_map_here()) return 0;
    return st->cam_have;
}
static int cam_answer(Cpu *c, int dir) {
    if (tl_cam_own) return 0;
    uint64_t node = c->x[0], actor = 0;
    uint8_t who = two_node_other(node, &actor);
    if (!actor) return 0;
    atomic_fetch_add(&en_two_cam_asked, 1);
    static __thread NetState st;
    static __thread _Alignas(16) float v[4];
    if (!who || !(cam_of(who, &st) & (dir ? 2u : 1u))) return 0;
    if (dir) {
        coop_guest_call(c, MOD_MAIN_BASE + FN_NODE_SET_BOOL, node + 0x38, 0, 0, 0);
        for (int k = 0; k < 3; k++) {
            memcpy(v, st.cam_look[k], 12);
            coop_guest_call(c, MOD_MAIN_BASE + FN_NODE_SET_VEC3, node + 0x20 + 8 * (uint64_t)k, (uint64_t)(uintptr_t)v, 0, 0);
        }
        coop_guest_call(c, MOD_MAIN_BASE + FN_NODE_SET_BOOL, node + 0x38, 1, 0, 0);
    } else {
        memcpy(v, st.cam_pos, 12);
        coop_guest_call(c, MOD_MAIN_BASE + FN_NODE_SET_VEC3, node + 0x20, (uint64_t)(uintptr_t)v, 0, 0);
        memcpy(v, st.cam_dirz, 12);
        coop_guest_call(c, MOD_MAIN_BASE + FN_NODE_SET_VEC3, node + 0x28, (uint64_t)(uintptr_t)v, 0, 0);
        coop_guest_call(c, MOD_MAIN_BASE + FN_NODE_SET_BOOL, node + 0x30, 1, 0, 0);
    }
    atomic_fetch_add(&en_two_cam_other, 1);
    static _Atomic int said;
    char an[48] = "";
    if (atomic_fetch_add(&said, 1) < 30)
        rt_log("coop: en: two: %s %llx asked the camera's %s: answered with player %u's camera (its choice), not this game's",
               coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, dir ? "direction" : "place", who - 1);
    return 1;
}
int en_two_campos_hook(Cpu *c) { return cam_answer(c, 0); }
int en_two_camdir_hook(Cpu *c) { return cam_answer(c, 1); }

static void brain_hold(Cpu *c, uint64_t actor, EnCell *m, const char *when) {
    // Nothing is asked of a brain whose graph has not started (B.37). A verb asked with force of an actor made a moment
    // before ran a node of a graph that was not there: the game died in the node's tick (main+0x1920, reading 0x1f),
    // twice in a play session, each time right after this call on a new Yiga (2026-11-17). The graph is looked at
    // again here, so an actor that was slow to start is held once it has.
    if (!m->graph_started) {
        uint64_t ctrl, inst = inline_inst(actor, &ctrl);
        uint32_t q = 0;
        uint16_t bits = 0;
        if (inst) coop_rd(inst + 0x90, &q, 4), coop_rd(inst + 0xd8, &bits, 2);
        if (!inst || !(q || bits)) return;
        m->graph_started = 1;
    }
    uint64_t bsa = brain_bsa(actor), slot0 = brain_slot(actor, 0), holder = coop_rd_ptr(en_comps(actor) + 0x4b0);
    uint64_t want = !m->grace_tgt || m->grace_tgt == 0xff ? 0 : m->grace_tgt - 1 == coop_net_id() ? coop_player_actor() : coop_player_standin(m->grace_tgt - 1);
    uint32_t v = 0;
    int filled = 0, asked = 0;
    if (!bsa || !slot0) return;
    // (in a take-over's first frames its slot 0 that its own game turned to another player is put back once, no more often
    // than any other write of it: the hold wrote it in each of its BRAIN_GRACE frames and the game's battle switch took it
    // back each time, five changes of player in 0.1 s: build/run1b-1130/Bokoblin, B, 33562.39. B.22's put-back goes on from there)
    if (want && !strcmp(when, "held") && brain_slot_actor(slot0) != want) {
        uint8_t who = brain_who(brain_slot_actor(slot0));
        uint32_t fr = coop_sess_frame_no();
        if (who && who != 0xff && m->two_try_frame && fr - m->two_try_frame < TWO_WRITE_FRAMES) want = 0;
        else m->two_try_frame = fr;
    }
    if (want && brain_slot_actor(slot0) != want) {
        static __thread _Alignas(16) uint64_t link[4];
        static __thread _Alignas(16) uint8_t opts[16];
        uint64_t ref = brain_ref_of(want);
        uint32_t id = 0;
        coop_rd(want + 0x10, &id, 4);
        if (ref) {
            memset(link, 0, sizeof link), memset(opts, 0, sizeof opts);
            link[0] = coop_rd_ptr(slot0 + 8), link[1] = ref, memcpy(&link[2], &id, 4), opts[1] = 1;
            coop_guest_call(c, MOD_MAIN_BASE + FN_SLOT_FILL, slot0, (uint64_t)(uintptr_t)link, (uint64_t)(uintptr_t)opts, 0);
            filled = brain_slot_actor(slot0) == want ? 1 : -1;
            if (filled == 1) coop_guest_call(c, MOD_MAIN_BASE + FN_SLOT_CLEAR, holder, 6, 0, 0);   // (only with a change of slot 0)
        } else filled = -2;
    }
    coop_rd(bsa + 0x58, &v, 4);
    if (m->grace_verb && (v != m->grace_verb || tl_brain_same)) {
        uint32_t zero = 0;
        tl_brain_mine = 1;
        coop_guest_call(c, MOD_MAIN_BASE + FN_BRAIN_VERB, bsa, m->grace_verb, 1, 0);
        tl_brain_mine = 0;
        memcpy((void *)(uintptr_t)(bsa + 0x5c), &zero, 4);
        asked = 1;
        if (!strcmp(when, "a copy")) m->verb_forced = 1;   // (asked of a copy, whose scheduler is turned away: the take-over asks again)
    }
    if (filled || asked) {
        char an[48] = "", tn[48] = "";
        uint8_t kind = 0;
        uint32_t em = 0, now_v = 0;
        coop_rd(slot0 + 0xe2, &kind, 1), coop_rd(slot0 + 0x84, &em, 4), coop_rd(bsa + 0x58, &now_v, 4);
        rt_log("coop: en: brain: %s %llx %s: verb %u -> %u (its owner's %u)%s; target slot 0 %s %s (kind %u, emitter %d)", coop_actor_name(actor, an, sizeof an), (unsigned long long)actor, when, v, now_v, m->grace_verb,
               asked ? ", asked with force" : "", filled == 1 ? "filled with" : filled == -1 ? "NOT filled with" : filled == -2 ? "not filled (no link reference found) with" : "is",
               want ? coop_actor_name(want, tn, sizeof tn) : "no one", kind, (int)em);
    }
}

// ---- What enemies hold ---------------------------------------------------------------------------------------------------
// Every actor an enemy of a listed kind holds here, and what is fused to it (a held weapon's attachment: the link at
// +0xb0 of the weapon's component [[w+0x228]+0x208]), as a set the object mirror asks (coop_players.c prop_fn): such an
// actor belongs to its enemy and is no loose object. A Fire Wizzrobe's rod carries a ruby (Item_Ore_B) fused to it; the
// mirror sent the ruby as an object of its own, and the other game showed a second gem floating beside the copy's rod
// that did not vanish when the Wizzrobe did (a play session, 2026-11-16). Rebuilt by phase 0 four times a second.
#define HELD_N 1024
static _Atomic uint64_t held_set[2][HELD_N], held_by[2][HELD_N];   // the held actor, and the enemy that holds it
static _Atomic int held_cur;
// Writers come from the co-op tick (held_rebuild) and from AI threads (en_held_add for a shot or a construct's blocks,
// held_keep_one): two putting into one free slot at once could pair one's actor with the other's holder. So every put,
// the table's clearing and the block keep below are taken under held_mx; readers take none (a put stores its holder
// before its actor).
static PlatMutex held_mx = PLAT_MUTEX_INIT;
static void held_put_nl(_Atomic uint64_t *t, _Atomic uint64_t *by, uint64_t a, uint64_t holder) {
    for (uint32_t h = (uint32_t)((a >> 4) * 2654435761u) % HELD_N, k = 0; k < 32; k++, h = (h + 1) % HELD_N) {
        uint64_t v = atomic_load_explicit(&t[h], memory_order_relaxed);
        if (v == a) return;
        if (!v) { atomic_store_explicit(&by[h], holder, memory_order_relaxed); atomic_store_explicit(&t[h], a, memory_order_release); return; }
    }
}
static void held_put(_Atomic uint64_t *t, _Atomic uint64_t *by, uint64_t a, uint64_t holder) {
    plat_mutex_lock(&held_mx);
    held_put_nl(t, by, a, holder);
    plat_mutex_unlock(&held_mx);
}
// An actor known this moment to be an enemy's (a projectile a copy is about to shoot): into the set now, not at the
// next rebuild a quarter of a second on. (Both tables: a rebuild in between keeps it.)
void en_held_add(uint64_t actor, uint64_t holder) {
    if (actor < 0x10000) return;
    plat_mutex_lock(&held_mx);
    held_put_nl(held_set[0], held_by[0], actor, holder), held_put_nl(held_set[1], held_by[1], actor, holder);
    plat_mutex_unlock(&held_mx);
}
// A Flux Construct's blocks are its own: its holder slots CoreBlock and Block (main+0x1c34fc4 asks the block-master
// component [comps+0x528] (main+0x1952f98) for them by main+0x4fc4d8, a tree from component+0x28 laid out as an
// ActorHolder's: node +0 and +8 its sides, +0x18 its key, +0x28 the count, +0x30 the entries) [read]. An entry of the
// holder entry class (vtable main+0x366bb40) names its actor by the link at entry+0x28, which its own test (vtable
// +0x30, main+0x1967668 -> main+0x1b2f20) reads as an actor link [read]; an entry of another class is left out. In the
// held set the contact rules take a block for its construct's: a copy's block on this game's Link is the copy's blow
// (its outcome told to its owner, coop_enemy_hit.c coop_enemy_outcome), and on a placed breakable it is taken out
// (coop_contact.c, "A copy's blow on a placed world object"), as a copy's shot is. Whether a launched block stays in its
// slot until it goes is not read, so each block a shot is about to launch is also kept 3 s (en_held_keep_blocks), by
// its address and its id (actor+0x10, as coop_enemy_in_hand reads it): an address freed and reused for another actor
// within the 3 s is not taken for the construct's.
static void held_blocks(_Atomic uint64_t *t, _Atomic uint64_t *by, uint64_t a, void (*each)(uint64_t block, uint64_t holder)) {
    uint64_t bm = coop_rd_ptr(en_comps(a) + 0x528), root = bm ? coop_rd_ptr(bm + 0x28) : 0, stack[32];
    int sp = 0, visited = 0;
    if (root) stack[sp++] = root;
    while (sp && visited++ < 32) {
        uint64_t n = stack[--sp], l = coop_rd_ptr(n), r = coop_rd_ptr(n + 8), kp = coop_rd_ptr(n + 0x18), arr = coop_rd_ptr(n + 0x30);
        if (l && sp < 32) stack[sp++] = l;
        if (r && sp < 32) stack[sp++] = r;
        char kn[12] = "";
        uint32_t cnt = 0;
        if (!kp || !coop_rd(kp, kn, sizeof kn - 1) || (strcmp(kn, "Block") && strcmp(kn, "CoreBlock")) || !arr || !coop_rd(n + 0x28, &cnt, 4) || cnt > 64) continue;
        for (uint32_t i = 0; i < cnt; i++) {
            uint64_t e = coop_rd_ptr(arr + 8ull * i), ref = e ? coop_rd_ptr(e + 0x30) : 0, blk = 0;
            uint32_t id = ~0u, rid = 0;
            int32_t st = 0;
            if (!e || coop_rd_ptr(e) != MOD_MAIN_BASE + 0x366bb40 || !ref || !coop_rd(e + 0x38, &id, 4) || id == ~0u || !coop_rd(ref + 0x48, &rid, 4) || rid != id) continue;
            if (!(blk = coop_rd_ptr(ref + 0x40)) || blk == a || !coop_rd(blk + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) continue;
            if (t) held_put(t, by, blk, a);
            if (each) each(blk, a);
        }
    }
}
#define HKEEP_N 64
static struct { uint64_t actor, holder; uint32_t gen, frame; } hkeep[HKEEP_N];   // (under held_mx)
static uint32_t hkeep_w;
static void held_keep_one(uint64_t blk, uint64_t holder) {
    uint32_t gen = 0;
    if (!coop_rd(blk + 0x10, &gen, 4)) return;
    plat_mutex_lock(&held_mx);
    int i = 0;
    while (i < HKEEP_N && !(hkeep[i].actor == blk && hkeep[i].gen == gen)) i++;
    if (i == HKEEP_N) i = (int)(hkeep_w++ % HKEEP_N);
    hkeep[i].actor = blk, hkeep[i].gen = gen, hkeep[i].holder = holder, hkeep[i].frame = coop_sess_frame_no();
    held_put_nl(held_set[0], held_by[0], blk, holder), held_put_nl(held_set[1], held_by[1], blk, holder);
    plat_mutex_unlock(&held_mx);
}
// (coop_enemy_shot.c "A Flux Construct's block shots": before a shot runs, on the owner and on the copy) every block of
// the construct is held now and kept 3 s, flying or not
void en_held_keep_blocks(uint64_t construct) { held_blocks(NULL, NULL, construct, held_keep_one); }
// The construct whose block an actor is (0: none): a block kept since a shot (the same address and id) or one in a slot
// of the construct the held set names for it. Only a block, not anything an enemy holds: coop_contact.c asks this for a
// contact's attacker, and an enemy's slot can keep naming a weapon this game's Link has since taken up.
uint64_t coop_enemy_holder(uint64_t actor);   // (below)
static __thread uint64_t tl_blk_want;
static __thread int tl_blk_found;
static void held_block_is(uint64_t blk, uint64_t holder) { (void)holder; if (blk == tl_blk_want) tl_blk_found = 1; }
uint64_t coop_enemy_block_holder(uint64_t actor) {
    if (actor < 0x10000) return 0;
    uint64_t h = coop_enemy_holder(actor);
    if (h < 0x10000) return 0;
    uint32_t gen = 0;
    int kept = 0;
    if (coop_rd(actor + 0x10, &gen, 4)) {
        plat_mutex_lock(&held_mx);
        for (int i = 0; i < HKEEP_N && !kept; i++) kept = hkeep[i].actor == actor && hkeep[i].gen == gen && hkeep[i].holder == h && coop_sess_frame_no() - hkeep[i].frame < 180;
        plat_mutex_unlock(&held_mx);
    }
    if (kept) return h;
    tl_blk_want = actor, tl_blk_found = 0;
    held_blocks(NULL, NULL, h, held_block_is);
    return tl_blk_found ? h : 0;
}
// The enemy that holds an actor, or holds what it is fused to (0: none).
uint64_t coop_enemy_holder(uint64_t actor) {
    if (actor < 0x10000) return 0;
    int cur = atomic_load_explicit(&held_cur, memory_order_acquire);
    for (uint32_t h = (uint32_t)((actor >> 4) * 2654435761u) % HELD_N, k = 0; k < 32; k++, h = (h + 1) % HELD_N) {
        uint64_t v = atomic_load_explicit(&held_set[cur][h], memory_order_relaxed);
        if (v == actor) return atomic_load_explicit(&held_by[cur][h], memory_order_relaxed);
        if (!v) return 0;
    }
    return 0;
}
// Whether an actor is in an enemy's hand: in one of the equipment user's slots ([comps+0x230], the link at +0x20 +
// slot * 0x18 + 8) of the enemy that holds it or of the given enemy, or fused to what is in one, read as held_rebuild
// reads them. The held set (coop_enemy_holder) also has the projectiles an enemy's Shooter keeps ready, which are in
// no slot: an arrow a Bokoblin shot has its holder, and is not in its hand. The given enemy is asked as well because
// the held set is rebuilt four times a second, and a weapon just taken up may not be in it yet.
int coop_enemy_in_hand(uint64_t actor, uint64_t enemy) {
    if (actor < 0x10000) return 0;
    uint64_t who[2] = {coop_enemy_holder(actor), enemy};
    for (int i = 0; i < 2; i++) {
        uint64_t eu = who[i] > 1 ? coop_rd_ptr(en_comps(who[i]) + 0x230) : 0;
        // (a slot's link counts only while its id is its actor's, as equip_held reads it: after a let-go the copy's slot
        // link still named the dropped sword under another id, and that sword lying on the ground was taken for one in a
        // hand, build/survey-droppick3: "in another hand here", and a second made by name; the fused part's link likewise)
        for (int s = 0; eu && s < EN_EQ_N; s++) {
            uint64_t w = equip_held(eu, s);
            if (!w) continue;
            if (w == actor) return 1;
            uint64_t wc = coop_rd_ptr(en_comps(w) + 0x208), aref = wc ? coop_rd_ptr(wc + 0xb0 + 8) : 0;
            uint32_t lid = 0, aid = 0;
            if (aref && coop_rd_ptr(aref + 0x40) == actor && coop_rd(wc + 0xb0 + 0x10, &lid, 4) && coop_rd(actor + 0x10, &aid, 4) && lid == aid) return 1;
        }
    }
    return 0;
}
int coop_enemy_holds(uint64_t actor) {
    if (actor < 0x10000) return 0;
    _Atomic uint64_t *t = held_set[atomic_load_explicit(&held_cur, memory_order_acquire)];
    for (uint32_t h = (uint32_t)((actor >> 4) * 2654435761u) % HELD_N, k = 0; k < 32; k++, h = (h + 1) % HELD_N) {
        uint64_t v = atomic_load_explicit(&t[h], memory_order_relaxed);
        if (v == actor) return 1;
        if (!v) return 0;
    }
    return 0;
}
// Whether an enemy of a listed kind that this game has had for under 3 s stands within m of p: what is made beside it
// then is most likely its equipment on the way into its hand (the object mirror waits for it; coop_players.c prop_fn).
// The young enemies' places are gathered once a frame (per thread), not walked for each object asked: coop_players.c
// prop_fn asks for every object it scans, and the walk of every cell was the co-op code's top function in the camp's
// profile (build/perf-camp6, about 0.1 ms a frame).
int coop_enemy_young_near(const float p[3], float m) {
    uint32_t frame = coop_sess_frame_no();
    static __thread uint32_t at_frame = UINT32_MAX;
    static __thread float young[32][3];
    static __thread int n_young;
    if (at_frame != frame) {
        at_frame = frame, n_young = 0;
        for (int i = 0; i < EN_MAP_N && n_young < 32; i++) {
            uint64_t a = atomic_load_explicit(&en_map[i].actor, memory_order_relaxed);
            if (a > 1 && frame - en_map[i].born_frame <= 180 && coop_rd(a + COOP_ACTOR_POS, young[n_young], 12)) n_young++;
        }
    }
    for (int k = 0; k < n_young; k++) {
        const float *q = young[k];
        if ((p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]) < m * m) return 1;
    }
    return 0;
}
// (test) Whether the actor name nm matches the n characters at pat, one entry of a '|'-separated list: its prefix, or,
// with a '$' as its last character, that exact name. The tests' lists took prefixes only, and "Enemy_Golem" took a
// placed Enemy_Golem_Fort_A as well as the setup's Talus (build/beh-night-golem-arm-throw): survey.ps1 now names the
// setup's toured enemy exactly
int coop_test_name_match(const char *nm, const char *pat, size_t n) {
    if (!n) return 0;
    if (pat[n - 1] == '$') return strlen(nm) == n - 1 && !strncmp(nm, pat, n - 1);
    return !strncmp(nm, pat, n);
}
// (test, TOTK_COOP_TEST_STRIKE, coop_notices.c) The live enemy this game has an actor of, of a listed kind, its name
// beginning with one of the '|'-separated prefixes (or equal to one ending in '$'), standing no more than max_up above p, nearest p horizontally within
// max_m, with life left: its actor, and its place in out; 0 none. *above (when given) is set when one nearer stood
// higher than that, and holds how far above the nearest such one stood.
uint64_t coop_enemy_nearest_named(const float p[3], const char *prefixes, float max_m, float max_up, float out[3], float *above) {
    if (!prefixes || !*prefixes) return 0;
    uint64_t best = 0;
    float bd = max_m * max_m, high_d = max_m * max_m;
    if (above) *above = 0;
    for (int i = 0; i < EN_MAP_N; i++) {
        uint64_t a = atomic_load_explicit(&en_map[i].actor, memory_order_relaxed);
        float q[3];
        int32_t st = 0;
        char nm[48];
        if (a <= 1 || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || !coop_rd(a + COOP_ACTOR_POS, q, 12)) continue;
        float d = (q[0] - p[0]) * (q[0] - p[0]) + (q[2] - p[2]) * (q[2] - p[2]);
        if (d >= bd || en_hp_of(a) <= 0) continue;
        int high = q[1] - p[1] > max_up;
        if (high && d >= high_d) continue;
        coop_actor_name(a, nm, sizeof nm);
        int ok = 0;
        for (const char *s = prefixes; *s && !ok;) {
            const char *e = strchr(s, '|');
            size_t n = e ? (size_t)(e - s) : strlen(s);
            ok = coop_test_name_match(nm, s, n);
            s = e ? e + 1 : s + n;
        }
        if (!ok) continue;
        {   // (TOTK_COOP_TEST_STRIKE_AWAKE=1: not one whose slot 0 plays a Sleep or Hide clip. A buried Pebblit can be
            // neither struck nor lifted: in the lift pass over the test link every put chose one in SleepForward_A, and
            // no press of the 18 started a lift, build/lift-pass/net. =2: only one whose slot 0 plays Lifted, a
            // Pebblit held or just put down by the other player: the tester's case, PLAN.md "A Link's lift of a copy
            // enemy")
            static int awake = -1;
            if (awake < 0) { const char *v = cfg_get("TOTK_COOP_TEST_STRIKE_AWAKE"); awake = v && (*v == '1' || *v == '2') ? *v - '0' : 0; }
            char cmd[EN_SLOT_N][40];
            float clk[EN_SLOT_N];
            int read = awake && en_read_anim(a, cmd, clk);
            if (awake == 1 && read && (!strncmp(cmd[0], "Sleep", 5) || !strncmp(cmd[0], "Hide", 4))) continue;
            if (awake == 2 && !(read && !strcmp(cmd[0], "Lifted"))) continue;
        }
        if (high) {   // (too high to reach: noted, and the next nearest one is looked for)
            high_d = d;
            if (above) *above = q[1] - p[1];
            continue;
        }
        best = a, bd = d, memcpy(out, q, 12);
    }
    if (above && best && high_d >= bd) *above = 0;   // (said only when a higher one was nearer than the one found)
    return best;
}
// Every live enemy actor this game has of a listed kind whose name begins with prefix (for coop_players.c, the objects
// fixed to an enemy): up to max, their count.
int coop_enemy_list_named(const char *prefix, uint64_t *out, int max) {
    int n = 0;
    size_t pl = prefix ? strlen(prefix) : 0;
    if (!pl) return 0;
    for (int i = 0; i < EN_MAP_N && n < max; i++) {
        uint64_t a = atomic_load_explicit(&en_map[i].actor, memory_order_relaxed);
        int32_t st = 0;
        char nm[48];
        if (a <= 1 || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) continue;
        if (!strncmp(coop_actor_name(a, nm, sizeof nm), prefix, pl)) out[n++] = a;
    }
    return n;
}
// The projectiles an actor's Shooter component keeps ready ([comps+0x448]: slots of 0x38 at +0x20, count +0x2c, each
// with a count at +8 and records of 0xf8 at +0x10; a record's projectile is the link at +0x20) belong to the enemy
// that actor is or is held by: a flame from a rod's ruby has no link back to anyone in a copy's game.
// So do the projectiles of such a projectile's own Shooter, one level down, when
// that projectile's last shot has a player for its target in this game (coop_enemy_shot.c en_shot_sub_ok: the owner's
// stated one, a copy's linked one), or whatever its target, which makes them the owner's alone
// (coop_enemy_shot.c "A projectile's own shots"); never under a record's projectile that is an enemy of its own (a
// Stalnox's bone), whose Shooter is its own. The King Gleeok's huge beams keep their Drake_Icicles and Drake_Lightnings so, and
// each game's beam then makes its own. Held, they are not taken by the object sync (coop_enemy_holds): before, window
// 1's lightnings were sent as made objects, and with window 2's beam making its own, window 2 would show both and send
// its own back. A beam with no such target here leaves its shots to the object sync, as before.
int en_shot_sub_ok(uint64_t proj);   // coop_enemy_shot.c
                                     // held whatever its target ("A projectile's own shots")
static void held_shooter_at(_Atomic uint64_t *t, _Atomic uint64_t *by, uint64_t of, uint64_t holder, int depth);
static void held_shooter(_Atomic uint64_t *t, _Atomic uint64_t *by, uint64_t of, uint64_t holder) { held_shooter_at(t, by, of, holder, 0); }
static void held_shooter_at(_Atomic uint64_t *t, _Atomic uint64_t *by, uint64_t of, uint64_t holder, int depth) {
    uint64_t s = coop_rd_ptr(en_comps(of) + 0x448), tab = s ? coop_rd_ptr(s + 0x20) : 0;
    int32_t n = 0;
    if (!tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 32) return;
    for (int i = 0; i < n; i++) {
        uint64_t arr = coop_rd_ptr(tab + (uint64_t)i * 0x38 + 0x10);
        int32_t cnt = 0;
        if (!arr || !coop_rd(tab + (uint64_t)i * 0x38 + 8, &cnt, 4) || cnt <= 0 || cnt > 32) continue;
        for (int k = 0; k < cnt; k++) {
            uint64_t ref = coop_rd_ptr(arr + (uint64_t)k * 0xf8 + 0x28), proj = ref ? coop_rd_ptr(ref + 0x40) : 0;
            if (proj > 0x10000) held_put(t, by, proj, holder);
            if (proj > 0x10000 && !depth && !en_cell_of(proj)) held_shooter_at(t, by, proj, holder, 1);
        }
    }
}
static void test_flame(uint64_t a, void *arg) {   // (test) every live FireRodLv1Fire is asked about
    int coop_enemy_shot_mirror(uint64_t proj);
    char nm[40] = "";
    (void)arg;
    if (!strcmp(coop_actor_name(a, nm, sizeof nm), "FireRodLv1Fire")) coop_enemy_shot_mirror(a);
}
static void held_rebuild(void) {
    if (cfg_get("TOTK_COOP_EN_TEST_GMC")) coop_actors_live(test_flame, NULL);
    int to = !atomic_load(&held_cur);
    _Atomic uint64_t *t = held_set[to], *by = held_by[to];
    static int said;
    plat_mutex_lock(&held_mx);
    for (int i = 0; i < HELD_N; i++) atomic_store_explicit(&t[i], 0, memory_order_relaxed);
    plat_mutex_unlock(&held_mx);
    // What a Link holds is that Link's, whatever an enemy's slot still names: an enemy's slot can name the weapon it
    // dropped after a player took it up (the tester's play of 2026-11-22: player 1's Weapon_Sword_070 was held here as an
    // enemy's, and coop_contact.c took every sword blow of player 1's on a copy out as that enemy's). This game's Link and
    // the stand-ins, slots 0 to 2 (coop_players.c coop_link_held).
    uint64_t lh[3 * (1 + COOP_MAX_PLAYERS)];
    int nlh = 0;
    {
        uint64_t coop_link_held(uint64_t actor, int k);   // coop_players.c
        int coop_player_actors(uint64_t *actors, int *net_ids, int max);   // coop_players.c
        uint64_t co[COOP_MAX_PLAYERS], me = coop_player_actor();
        int ids[COOP_MAX_PLAYERS], nco = coop_player_actors(co, ids, COOP_MAX_PLAYERS);
        for (int j = -1; j < nco; j++) {
            uint64_t L = j < 0 ? me : co[j];
            for (int k = 0; L && k < 3; k++) { uint64_t h = coop_link_held(L, k); if (h) lh[nlh++] = h; }
        }
    }
    for (int i = 0; i < EN_MAP_N; i++) {
        uint64_t a = atomic_load(&en_map[i].actor), eu;
        if (a > 1) {   // (test) an enemy whose name starts with TOTK_COOP_EN_TEST_GMC: its equipment user's first slot links, once
            static uint64_t did;
            const char *want = cfg_get("TOTK_COOP_EN_TEST_GMC");
            char nm[48] = "";
            if (want && did != a && !strncmp(coop_actor_name(a, nm, sizeof nm), want, strlen(want))) {
                uint64_t e0 = coop_rd_ptr(en_comps(a) + 0x230), w[9] = {0};
                did = a;
                if (e0) coop_rd(e0 + 0x20, w, sizeof w);
                rt_log("coop: en: equip: %s equipment user %llx; +0x20: %llx %llx %llx | %llx %llx %llx | %llx %llx %llx", nm, (unsigned long long)e0, (unsigned long long)w[0], (unsigned long long)w[1], (unsigned long long)w[2],
                       (unsigned long long)w[3], (unsigned long long)w[4], (unsigned long long)w[5], (unsigned long long)w[6], (unsigned long long)w[7], (unsigned long long)w[8]);
            }
        }
        if (a > 1) held_shooter(t, by, a, a);
        if (a > 1) held_blocks(t, by, a, NULL);   // (a Flux Construct's blocks: above)
        if (a <= 1 || !(eu = coop_rd_ptr(en_comps(a) + 0x230))) continue;
        // (test, TOTK_COOP_EN_TEST_HELD=1: every copy's slots name this game's Link's slot-0 weapon too, as an enemy's
        // slot named the weapon a player took up after it dropped it, the tester's play of 2026-11-22; =2 the same, put
        // in the table past the Link test above, so coop_contact.c's own test is the only one left: tools/coop/held_test.ps1)
        static int th = -1;
        if (th < 0) { const char *v = cfg_get("TOTK_COOP_EN_TEST_HELD"); th = v && (*v == '1' || *v == '2') ? *v - '0' : 0; }
        int tslot = th && atomic_load_explicit(&en_map[i].state, memory_order_relaxed) == EM_COPY;
        for (int s = 0; s < EN_EQ_N + tslot; s++) {
            uint64_t coop_link_held(uint64_t actor, int k);   // coop_players.c
            uint64_t ref = s < EN_EQ_N ? coop_rd_ptr(eu + 0x20 + (uint64_t)s * 0x18 + 8) : 0, w = s < EN_EQ_N ? (ref ? coop_rd_ptr(ref + 0x40) : 0) : coop_link_held(coop_player_actor(), 0);
            int32_t ws = 0;
            // (a live actor; the link's id word is not compared: a Wizzrobe's rod did not pass that test and its ruby was
            // then nobody's)
            if (!w || !coop_rd(w + COOP_ACTOR_STATE, &ws, 4) || ws < 2 || ws > 6) continue;
            // (but still the slot's own thing: the link's id word is the actor's generation, or the actor has an
            // equipment component ([comps+0x208], which every held thing seen has: the grass, the rod). A link left on a
            // reused record named another actor made there: in build/survey-grass1 an Octorok's slot 7, after its grass
            // went, named an Animal_Heron_A made 60 m off at that moment, with no component; read as held, it went into
            // the held table and the contact rules as the Octorok's)
            if (s < EN_EQ_N) {
                uint32_t lid = 0, wg = 0;
                int same = coop_rd(eu + 0x20 + (uint64_t)s * 0x18 + 0x10, &lid, 4) && coop_rd(w + 0x10, &wg, 4) && lid == wg;
                if (!same && !coop_rd_ptr(en_comps(w) + 0x208)) {
                    static _Atomic uint32_t n_stale;
                    uint32_t k0 = atomic_fetch_add(&n_stale, 1);
                    char en[48], wn[40];
                    if (k0 < 20 || !((k0 + 1) % 100))
                        rt_log("coop: en: equip: %s slot %d names %s (%llx), not its own (another generation, no equipment component): left out (%u so far)",
                               coop_actor_name(a, en, sizeof en), s, coop_actor_name(w, wn, sizeof wn), (unsigned long long)w, k0 + 1);
                    continue;
                }
            }
            int lk = 0;
            for (int j = 0; j < nlh && !lk && !(s == EN_EQ_N && th == 2); j++) lk = lh[j] == w;
            if (lk) {
                static _Atomic int said_lk;
                char en[48], wn[40];
                if (atomic_fetch_add(&said_lk, 1) < 20) rt_log("coop: en: equip: %s slot %d still names %s (%llx), which a Link holds: not the enemy's", coop_actor_name(a, en, sizeof en), s, coop_actor_name(w, wn, sizeof wn), (unsigned long long)w);
                continue;
            }
            held_put(t, by, w, a);
            held_shooter(t, by, w, a);
            if (coop_debug()) {   // (record, TOTK_COOP_DEBUG=1) each held actor once: what it is and what its attachment link reads
                static uint64_t seen[64];
                static int nseen;
                int was = 0;
                for (int k = 0; k < nseen; k++) was |= seen[k] == w;
                if (!was && nseen < 64) {
                    uint64_t wc0 = coop_rd_ptr(en_comps(w) + 0x208);
                    char wn[40] = "", en[48] = "";
                    seen[nseen++] = w;
                    rt_log("coop: en: equip: %s slot %d holds %s (%llx); its component +0x208 is %llx, link at +0xb0: %llx %llx %llx", coop_actor_name(a, en, sizeof en), s, coop_actor_name(w, wn, sizeof wn),
                           (unsigned long long)w, (unsigned long long)wc0, (unsigned long long)(wc0 ? coop_rd_ptr(wc0 + 0xb0) : 0), (unsigned long long)(wc0 ? coop_rd_ptr(wc0 + 0xb8) : 0), (unsigned long long)(wc0 ? coop_rd_ptr(wc0 + 0xc0) : 0));
                }
            }
            uint64_t wc = coop_rd_ptr(en_comps(w) + 0x208), aref = wc ? coop_rd_ptr(wc + 0xb0 + 8) : 0, att = aref ? coop_rd_ptr(aref + 0x40) : 0;
            int32_t as = 0;
            if (coop_debug()) {   // (record) each weapon's attachment once: the actor the link gives, its name and state
                static uint64_t seen[64];
                static int nseen;
                int was = 0;
                for (int k = 0; k < nseen; k++) was |= seen[k] == w;
                if (!was && nseen < 64) {
                    char an[40] = "", wn[40] = "";
                    int32_t st = -1;
                    seen[nseen++] = w;
                    if (att) coop_rd(att + COOP_ACTOR_STATE, &st, 4);
                    rt_log("coop: en: equip: %s (%llx): its attachment link gives %llx %s, state %d", coop_actor_name(w, wn, sizeof wn), (unsigned long long)w, (unsigned long long)att, att ? coop_actor_name(att, an, sizeof an) : "-", (int)st);
                }
            }
            if (!att || !coop_rd(att + COOP_ACTOR_STATE, &as, 4) || as < 2 || as > 6) continue;
            held_put(t, by, att, a);
            held_shooter(t, by, att, a);
            if (said < 6) {
                char wn[40] = "", an[40] = "", en[48] = "";
                said++;
                rt_log("coop: en: equip: %s holds %s with %s fused to it: both are its own, not loose objects", coop_actor_name(a, en, sizeof en), coop_actor_name(w, wn, sizeof wn), coop_actor_name(att, an, sizeof an));
            }
        }
    }
    plat_mutex_lock(&held_mx);
    for (int i = 0; i < HKEEP_N; i++) {   // (the blocks a shot launched lately, while still the same actor: en_held_keep_blocks)
        uint32_t gen = 0;
        if (hkeep[i].actor && coop_sess_frame_no() - hkeep[i].frame < 180 && coop_rd(hkeep[i].actor + 0x10, &gen, 4) && gen == hkeep[i].gen)
            held_put_nl(t, by, hkeep[i].actor, hkeep[i].holder);
    }
    plat_mutex_unlock(&held_mx);
    atomic_store_explicit(&held_cur, to, memory_order_release);
}

// ---- The switch (S 5) --------------------------------------------------------------------------------------------------
static __thread uint64_t tl_off_actor;   // the switched-off actor whose calc this thread entered last (the leak net)

extern __thread uint64_t tl_act_actor;   // coop_enemy_act.c: the copy whose action request the mod is making
// The AI's own draw or put-away of an enemy run here (PLAN.md step 6.2): main+0x4f59ec(equipment user, slot, 1 draw |
// 2 put away) called from OneShotEquipmentUserRequestChangeState's call (it returns to main+0x25260ac). The slot's
// state byte that call writes (+0x4620 + slot) holds only for a moment (facts/enemies.md 10.1), so a stated byte seldom
// shows it: the copy's replay judged by it made none of 26 in the survey's Lizalfos run. So the call itself is stated,
// two bits per slot in one word (EnState.dp): bit 2k turned at each draw or put-away of slot k, bit 2k + 1 set when it
// was a draw. The copy makes one call for each slot whose bits changed (en_copy_precalc). Until the fifth survey the
// word held only the last call, a sequence with its slot and mode, and an AI that drew two slots in one frame had one of
// them lost: at each take-over of the Lynel its new owner's AI drew slots 0 and 4 within 3 microseconds, and the copy
// drew only slot 4 (both games' records). The word is stated until the next change, so a state the copy never showed
// loses nothing; a draw and a put-away of one slot between two shown states leave the copy with the last. Draws made
// elsewhere (the equipment user's own at a load, from main+0x4f40b0 and 0x4f4038) each game makes for itself, and the
// sync's replay is not one.
//
// Two more words are kept, of every enemy here. dp_here turns at every call of the draw in this game, whoever made it
// (the AI's node, the load's, the sync's replay), so it says the last draw or put-away each slot had here; a copy's
// first state compares its owner's word with it (en_copy_precalc). And a copy's own dp_word turns at each replay call,
// so that after a take-over the word it states says the draws it showed as a copy too: without that, an enemy that
// drew as an owner, put away as a copy and was taken over again would state the old draw.
static void dp_turn(_Atomic uint16_t *w, uint32_t slot, uint32_t mode) {
    uint16_t v = atomic_load_explicit(w, memory_order_relaxed), nv;
    do nv = (uint16_t)(((v ^ (1u << 2 * slot)) & ~(2u << 2 * slot)) | (mode == 1 ? 2u << 2 * slot : 0));
    while (!atomic_compare_exchange_weak_explicit(w, &v, nv, memory_order_relaxed, memory_order_relaxed));   // (another slot's call on another thread is kept)
}
void en_dp_owner(Cpu *c) {
    extern __thread int coop_check_by_sync;   // coop_check.c
    uint32_t slot = (uint32_t)c->x[1], mode = (uint32_t)c->x[2];
    if ((mode != 1 && mode != 2) || slot >= EN_EQ_N) return;
    uint64_t a = c->x[0] > 0x10000 ? coop_rd_ptr(c->x[0] + 0x18) : 0;
    EnCell *m = a > 0x10000 ? en_cell_of(a) : NULL;
    if (!m) return;
    dp_turn(&m->dp_here, slot, mode);
    int st = atomic_load_explicit(&m->state, memory_order_relaxed);
    if (coop_check_by_sync) { if (st == EM_COPY) dp_turn(&m->dp_word, slot, mode); return; }
    if (c->x[30] - MOD_MAIN_BASE != 0x25260ac || (st != EM_OWNED && st != EM_HELD)) return;
    dp_turn(&m->dp_word, slot, mode);
}
#define FN_LIFT_CHECK 0x1ba6dec   // (Lifter) the check before every lift: (lifter, &body, reference, by purpose) -> bool
#define FN_LIFT_REQ 0x1ba7388     // (Lifter) request lifting: (lifter, flags) -> bool; no check before it (research R49)
// A lift of a copy body whose setup was let through, waiting for the body's take-over (research enemy/gaps/R49): the
// lifter, the body, when. The lift request main+0x1ba7388, which the Link's node (ExecutePlayerLift, via main+0x23f47f8)
// and the Lift module's node (OneShotLifterRequestLifting, main+0x254146c) call at the pick-up's trigger, makes no check:
// a body still a copy then was lifted anyway, in one game, while its owner ran it in the other (step 6.2's plateau run).
// So the request is refused while its lifter's recorded body is still a copy here; the refusal cancels cleanly (the
// node fails, its leave calls the setup cancel main+0x1ba722c, which puts the lifter back to phase 0) [read, R49 2].
static PlatMutex lift_lk = PLAT_MUTEX_INIT;
static struct { uint64_t lifter, body, ns; } lift_rec[8];
static void lift_rec_drop(uint64_t lifter) {
    plat_mutex_lock(&lift_lk);
    for (int i = 0; i < 8; i++) if (lift_rec[i].lifter == lifter) lift_rec[i].lifter = 0;
    plat_mutex_unlock(&lift_lk);
}
// ---- The Link's lift held for its take-over (the tester at the Pebblits, 2026-11-22: a press that does nothing and a
// second that works is not a lift). The Link's node ExecutePlayerLift asks the request lifting from its update,
// main+0x23f45b0 [read: its code], in its phase 0 (node+0x20) on the frame its Player's word P+0xad8 has bit 0x100, the
// pick-up's event, 8 frames (133 ms) after the setup [seen, R49]; a false answer fails the node (node+0x24 = 1) at
// once. The owner's offer and this game's take take a round trip and the ticks between: about 150 ms on one PC [seen],
// 250 to 300 ms over a link of 100 ms each way (TOTK_COOP_TEST_NET=100,20,1) [guess, from the code]. So while that
// request is due, the lifter is in its phase 1 (the setup made), the Link's lift action (action state 0x2a) still runs
// and the recorded body is still a copy here, the update is not run: the bit stays set, and the next frame asks again.
// Each frame of the hold is one the node would have spent in the same phase; the Link's own clip plays on. The hold
// ends when the body is this game's (the update runs and the request goes on), or after LIFT_HOLD_MS
// (400, two round trips of that link; at most 800: the action runs about 0.85 s past the request [seen, the
// owner's own lift: Liftable 2 to 3]), or when the action ends; then the update runs and the request is refused as
// before (FN_LIFT_REQ below). R49 section 2, "Holding instead of refusing". Every field is read as the node's own
// getters read it: the actor [[[node+8]+8]+0x1f8] (main+0x6bc918), its Player component [[actor+0x228]+0x3a8]
// (main+0xbd3698), its lifter [[actor+0x228]+0x308] (main+0x194fcd4), and the action state of slot 0 (main+0xb1fee0:
// [[[[P+0x18]+0x228]+0x158]+0x1f0], its +0x28, or +0x4c when +0x28 is 0x11c) [read].
#define FN_PLIFT_UPD 0x23f45b0
static uint64_t hold_lifter, hold_body, hold_rec_ns, hold_since, hold_given_up;   // (under lift_lk; one Link here)
#define LIFT_HOLD_MS 400
static int player_action_is(uint64_t P, int want) {
    uint64_t pa = coop_rd_ptr(P + 0x18), comps = pa ? coop_rd_ptr(pa + 0x228) : 0, as = comps ? coop_rd_ptr(comps + 0x158) : 0;
    uint64_t s = as ? coop_rd_ptr(as + 0x1f0) : 0;
    int32_t id = 0, alt = 0;
    if (!s || !coop_rd(s + 0x28, &id, 4)) return 0;
    if (id == 0x11c && coop_rd(s + 0x4c, &alt, 4)) id = alt;
    return id == want;
}
static int lift_hold(Cpu *c) {
    uint64_t node = c->x[0], me = coop_player_actor();
    uint64_t actor = node > 0x10000 ? coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(node + 8) + 8) + 0x1f8) : 0;
    int32_t nph = -1;
    if (!me || actor != me || !coop_rd(node + 0x20, &nph, 4) || nph != 0) return 0;
    uint64_t comps = coop_rd_ptr(actor + 0x228), P = comps ? coop_rd_ptr(comps + 0x3a8) : 0, lifter = comps ? coop_rd_ptr(comps + 0x308) : 0;
    uint8_t due = 0;
    if (!P || !lifter || !coop_rd(P + 0xad9, &due, 1) || !(due & 1)) return 0;   // (the request is not due this frame)
    uint64_t body = 0, rns = 0, now = en_now();
    int32_t lph = -1;
    coop_rd(lifter + 0x98, &lph, 4);
    plat_mutex_lock(&lift_lk);
    for (int i = 0; i < 8; i++)
        if (lift_rec[i].lifter == lifter && now - lift_rec[i].ns <= 2 * SEC) body = lift_rec[i].body, rns = lift_rec[i].ns;
    plat_mutex_unlock(&lift_lk);
    EnCell *mb = body ? en_cell_of(body) : NULL;   // (outside lift_lk: no other lock is taken under it)
    int copy = mb && atomic_load_explicit(&mb->state, memory_order_relaxed) == EM_COPY;
    // (its owner's own lifter holds it: the owner keeps it ("kept (it is lifted, carried or thrown here)", coop_enemy.c
    // ENM_LIFT), which this game sees in the owner's stated Liftable, EnState.lift: no take comes, the hold ends)
    int owner_lifts = copy && (mb->show_lift & 0x80) && (mb->show_lift & 0x7f) != 0;
    int acting = player_action_is(P, 0x2a);
    plat_mutex_lock(&lift_lk);
    int held_this = hold_lifter == lifter && hold_body == body && hold_rec_ns == rns;
    const char *end = NULL;
    int hold = 0;
    if (!body || rns == hold_given_up) end = held_this ? "its record is gone" : NULL;
    else if (!copy) end = held_this ? "the body is this game's: the request goes on" : NULL;
    else if (owner_lifts) end = held_this ? "its owner's lifter holds it: refused at its request" : NULL;
    else if (lph != 1) end = held_this ? "the lifter left its setup" : NULL;
    else if (!acting) end = held_this ? "the Link's lift action ended: refused at its request" : NULL;
    else {
        if (!held_this) hold_lifter = lifter, hold_body = body, hold_rec_ns = rns, hold_since = now;
        if (now - hold_since > (uint64_t)LIFT_HOLD_MS * 1000000ull) end = "held its longest: refused at its request", hold_given_up = rns;
        else hold = 1;
    }
    uint64_t since = hold_since, setup = rns;
    if (!hold && held_this) hold_lifter = 0;
    plat_mutex_unlock(&lift_lk);
    char bn[48];
    static _Atomic int said;
    if (hold && !held_this && atomic_fetch_add(&said, 1) < 40)
        rt_log("coop: en: lift: this Link's lift of the copy %s %llx held at its request (%.0f ms after its setup), for its take-over",
               coop_actor_name(body, bn, sizeof bn), (unsigned long long)body, (double)(now - setup) / 1e6);
    if (end && atomic_fetch_add(&said, 1) < 40)
        rt_log("coop: en: lift: this Link's lift of %s %llx held %.0f ms (%.0f ms after its setup): %s", coop_actor_name(body, bn, sizeof bn), (unsigned long long)body,
               (double)(now - since) / 1e6, (double)(now - setup) / 1e6, end);
    // (the update is void [read: main+0x23f45b0]; w0 at its own return varies with its path, and where its phase 0 waits
    // with the action still on it returns main+0xb1fee0's true. A held frame returns the same)
    if (hold) c->x[0] = 1;
    return hold;
}

// ---- A copy in a story event (docs/coop/boss-fights.md; the finale read of 2026-11-25) --------------------------------
// An actor's event graph is its EventPerformer component's, [comps+0x90] (its param's EventUniqueAin, as
// Ganondorf_Miasma's Ganondorf_Miasma.event.root.ain), and QueryEventPerformerIsEventPerformer reads it as "[comps+0x90]
// and u16 [c90+0x84] bit 0" [read: the node's compute, main+0x2636690]. The runner main+0x42e0c8, at its head, finds an
// actor whose c90 has +0x84 bit 0, and with the global [[main+0x395dff8]]+0x58 set and +0x84 bit 1 it runs the event
// controller [c90+0x48] by main+0x4720a8(c90, 0) and main+0x2beb80(ctrl) [read: research enemy/gaps/G1-runners.md 1.5,
// which took it for a dormant leftover; it is the cutscene path]. en_copy_hook turns 0x42e0c8 and 0x2beb80 away for every
// copy and its 0x1920 case refuses the node ticks, so a copy played none of its event's actions (its timeline clips,
// warps, model binds, going offstage) in a game playing a boss's entrance or transform: it stood where its owner's state
// put it. So while a copy performs (c90 set, +0x84 bits 0 and 1), the runners of its event controller and that
// controller's node ticks pass; its pre-calc does not put it at its owner's place, play its owner's clips or hold its
// brain, and its body takes its own motion type back; after the event it is eased onto its owner's stream (ho_ease).
// What its event would do to the shared world stays its owner's: a death request (main+0x1953184, the death component's
// main+0x1b4b738), the drop now and reserve, and placementSetDead made under that run are refused with the answers the
// game gives for "nothing done" (as a copy's action's are, coop_enemy_act.c en_act_refuse), counted and logged by name.
// It performs only while this game plays an event: the event manager [main+0x3ada558] (the singleton [[main+0x395dff8]])
// holds the playing event's context at +0x58, 0 when none plays (QueryIsPlayingMainEvent; coop_story.c event_now) [read
// there]; and for EV_CAP at most at a time, then it follows its owner again until it stops performing (counted): the
// c90 bits alone, with no bound, could hold a copy for good were they left set outside an event (the lead's review).
// Each performing copy logs its tests once. Nothing on the wire: each game plays its own event.
__thread uint64_t tl_ev_actor;   // (the copy whose event controller runs now, for en_event_refuse)
static _Atomic uint32_t n_ev_frames, n_ev_runs, n_ev_ticks, n_ev_resumes, n_ev_refused, n_ev_let, n_ev_cap;
#define EV_CAP (300u * 60u)   // frames: a cutscene longer than five minutes is not waited for
static uint64_t ev_c90(uint64_t actor) { return actor > 0x10000 ? coop_rd_ptr(en_comps(actor) + 0x90) : 0; }
// 1: it performs in this game's event now (the c90 bits); its tests logged once per actor
static int ev_performing(uint64_t actor) {
    uint64_t c90 = ev_c90(actor);
    uint16_t b = 0;
    if (!c90 || !coop_rd(c90 + 0x84, &b, 2)) return 0;
    uint64_t E = coop_rd_ptr(MOD_MAIN_BASE + 0x3ada558), P = E ? coop_rd_ptr(E + 0x58) : 0;
    int perf = (b & 3) == 3 && P;
    if ((b & 3) == 3) {
        static _Atomic uint64_t seen[32];
        static _Atomic int said;
        int was = 0, at;
        for (int k = 0; k < 32; k++) was |= atomic_load_explicit(&seen[k], memory_order_relaxed) == actor;
        if (!was && (at = atomic_fetch_add(&said, 1)) < 32) {
            atomic_store(&seen[at], actor);
            char nm[48];
            rt_log("coop: en: event: the copy %s %llx's EventPerformer %llx has +0x84 %04x (bits 0 and 1 set), and this game %s (the event manager's +0x58 %llx): %s; its event controller %llx",
                   coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, (unsigned long long)c90, b, P ? "plays an event" : "plays NO event", (unsigned long long)P,
                   P ? "it performs" : "it follows its owner", (unsigned long long)coop_rd_ptr(c90 + 0x48));
        }
    }
    return perf;
}
// (en_copy_hook, a runner entry for a copy, new or held actor) 1: its event controller's run, let through
static int ev_runner_pass(Cpu *c, uint64_t off, uint64_t actor, EnCell *m) {
    if (m->ev_perf == 2 || (off != 0x42e0c8 && off != 0x2beb80 && off != 0x50b404)) return 0;
    uint64_t c90 = ev_c90(actor);
    if (!c90 || c->x[0] != coop_rd_ptr(c90 + 0x48) || !ev_performing(actor)) return 0;
    atomic_fetch_add(&n_ev_runs, 1);
    return 1;
}
// (the coop_life.c and en_copy_hook entries of the functions below) 1: refused, the answer set
int en_event_refuse(Cpu *c, uint64_t off) {
    uint64_t me = tl_ev_actor;
    if (!me) return 0;
    const char *what = off == 0x1953184 ? "the death request (by actor)" : off == 0x1b4b738 ? "the death request" : off == 0x1b55b48 ? "the drop now" :
                       off == 0x1b55bb4 ? "the drop reserve" : off == 0x195321c ? "placementSetDead" : NULL;
    if (!what) return 0;
    // (the actor the call is about: the death request and placementSetDead take it in x0, the death component and the
    // two drops their component, whose +0x18 is it [read: main+0x1b55b48 and 0x1b55bb4 read the actor at +0x18]; one
    // about another actor, a cutscene's own kill or drop of something else, goes on)
    uint64_t about = off == 0x1953184 || off == 0x195321c ? c->x[0] : coop_rd_ptr(c->x[0] + 0x18);
    if (about != me) {
        uint32_t kl = atomic_fetch_add(&n_ev_let, 1);
        char an[48], bn[48];
        if (kl < 20) rt_log("coop: en: event: the copy %s %llx's event asked %s about %s %llx, another actor: let through (%u so far)", coop_actor_name(me, an, sizeof an), (unsigned long long)me, what,
                            about > 0x10000 ? coop_actor_name(about, bn, sizeof bn) : "?", (unsigned long long)about, kl + 1);
        return 0;
    }
    uint32_t k = atomic_fetch_add(&n_ev_refused, 1);
    char nm[48];
    if (k < 40 || !((k + 1) % 100))
        rt_log("coop: en: event: the copy %s %llx's event asked %s (main+%#llx, from main+%#llx): refused, its owner's decides (%u so far)", coop_actor_name(me, nm, sizeof nm), (unsigned long long)me, what,
               (unsigned long long)off, (unsigned long long)(c->x[30] - MOD_MAIN_BASE), k + 1);
    if (off == 0x1953184 || off == 0x1b4b738) c->x[0] = 1;   // ("started", as en_act_refuse answers)
    else if (off == 0x1b55bb4) c->x[0] = 0;
    return 1;
}
static void ev_counts_say(const char *what, uint64_t actor) {
    static _Atomic int said;
    char nm[48];
    if (atomic_fetch_add(&said, 1) < 40)
        rt_log("coop: en: event: the copy %s %llx %s (%u frames performing, %u event runs and %u ticks let through, %u resumes, %u given up at five minutes, %u deaths and drops of itself refused, %u of others let through so far)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, what,
               atomic_load(&n_ev_frames), atomic_load(&n_ev_runs), atomic_load(&n_ev_ticks), atomic_load(&n_ev_resumes), atomic_load(&n_ev_cap), atomic_load(&n_ev_refused), atomic_load(&n_ev_let));
}
// (en_copy_hook, in a warm-up) 1: the runners pass again, its interrupt graph not started by frame WARM_FB
#define WARM_FB 10
static int warm_fallback(EnCell *m) {
    if (atomic_load_explicit(&m->warm_fb, memory_order_relaxed)) return 1;
    if (coop_sess_frame_no() - m->born_frame < WARM_FB) return 0;
    uint8_t z = 0;
    if (atomic_compare_exchange_strong(&m->warm_fb, &z, 1)) {
        static _Atomic uint32_t n_fb;
        static _Atomic int said;
        uint32_t k = atomic_fetch_add(&n_fb, 1);
        uint64_t a = atomic_load_explicit(&m->actor, memory_order_relaxed);
        char nm[48];
        if (atomic_fetch_add(&said, 1) < 40 || !((k + 1) % 100))
            rt_log("coop: en: warm: inert fallback, kind %s: %llx's interrupt graph had not started by frame %d of its warm-up (%u runner entries turned away): its runners pass again until it has (%u so far)",
                   coop_actor_name(a, nm, sizeof nm), (unsigned long long)a, WARM_FB, atomic_load_explicit(&m->warm_turned, memory_order_relaxed), k + 1);
    }
    return 1;
}
int en_copy_hook(Cpu *c, uint64_t off) {
    if (!atomic_load_explicit(&en_active, memory_order_relaxed)) return 0;
    if (tl_ev_actor && en_event_refuse(c, off)) return 1;   // (a drop or placementSetDead asked by a copy's story event: "A copy in a story event")
    if (off == FN_PLIFT_UPD) return lift_hold(c);   // (the Link's lift held for its take-over: above)
    if (off == FN_LIFT_REQ) {
        uint64_t lifter = c->x[0], body = 0, ns = 0, now = en_now();
        plat_mutex_lock(&lift_lk);
        for (int i = 0; i < 8; i++)
            if (lift_rec[i].lifter == lifter) {
                if (now - lift_rec[i].ns <= 2 * SEC) body = lift_rec[i].body, ns = lift_rec[i].ns;
                lift_rec[i].lifter = 0;   // (used up here, refused or let run)
            }
        plat_mutex_unlock(&lift_lk);
        if (!body) return 0;
        EnCell *mb = en_cell_of(body);
        int32_t phase = -1;
        coop_rd(lifter + 0x98, &phase, 4);
        int copy = mb && atomic_load_explicit(&mb->state, memory_order_relaxed) == EM_COPY;
        uint64_t la = coop_rd_ptr(lifter + 0x18);
        char bn[48], ln[48];
        static _Atomic int said;
        // (any phase: a lifter that left its setup with the body still a copy is refused too, as a copy is never lifted
        // here; the request's false fails the Link's node, whose leave cancels what is left of the setup [read, R49 2])
        if (copy) {
            atomic_store(&mb->lift_ask_ns, now);   // (asked again: the next press finds it this game's)
            if (atomic_fetch_add(&said, 1) < 40)
                rt_log("coop: en: lift: the lifting of the copy %s %llx by %s %llx refused at its request (still a copy here %.0f ms after its setup; lifter phase %d; flags %llx), from main+%#llx",
                       coop_actor_name(body, bn, sizeof bn), (unsigned long long)body, la ? coop_actor_name(la, ln, sizeof ln) : "?", (unsigned long long)la,
                       (double)(now - ns) / 1e6, (int)phase, (unsigned long long)c->x[1], (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
            c->x[0] = 0;
            return 1;
        }
        static _Atomic int said_go;
        if (atomic_fetch_add(&said_go, 1) < 40)
            rt_log("coop: en: lift: the lifting of %s %llx by %s %llx goes on: the body %s here %.0f ms after its setup", coop_actor_name(body, bn, sizeof bn), (unsigned long long)body,
                   la ? coop_actor_name(la, ln, sizeof ln) : "?", (unsigned long long)la, "is this game's", (double)(now - ns) / 1e6);
        return 0;
    }
    if (off == FN_LIFT_CHECK) {
        lift_rec_drop(c->x[0]);   // (a let-through that failed or was cancelled leaves no refusal for this lifter's next lift)
        // No lifter of this game lifts an enemy that is a copy here (PLAN.md step 6.2). main+0x1ba6dec(lifter, &body,
        // reference, by purpose) is the check every lift entry makes first (the lift request main+0x1ba6a20, the lift
        // at once main+0x1ba75d0, the setups main+0x1ba70c0 and main+0x1ba6bb4); answering false, none writes
        // anything, as when the body cannot be lifted [read]. The body (*x1, read by the check and never written by
        // it) belongs to its owner's game, which never lifted it: in step 6.2's plateau run game B's own Moblin lifted
        // its copy of a Middle game A ran, held it 6 m up and 15 m off its owner's place for 4 s and threw it, while
        // A's Middle stood on the ground [seen]. Nor does a lifter that is a copy here lift anything: its lift is its
        // owner's (in step 6.2's seniors run B's copy of a Moriblin_Senior reached the check seven times through the
        // setup by key, main+0x1ba6bb4, from main+0x1ba6cc0 [seen]). A lift within one game, both run there, is left to
        // the game. (The lifter's actor: [lifter+0x18], research enemy/gaps/R20-lifter-state.)
        uint64_t body = c->x[1] > 0x10000 ? coop_rd_ptr(c->x[1]) : 0, la = c->x[0] > 0x10000 ? coop_rd_ptr(c->x[0] + 0x18) : 0;
        EnCell *mb = body > 0x10000 ? en_cell_of(body) : NULL, *ml = la > 0x10000 ? en_cell_of(la) : NULL;
        int body_copy = mb && atomic_load_explicit(&mb->state, memory_order_relaxed) == EM_COPY;
        int lifter_copy = ml && atomic_load_explicit(&ml->state, memory_order_relaxed) == EM_COPY;
        if (!body_copy && !lifter_copy) return 0;
        {   // (a copy's own meal, made on it by its owner's word: coop_enemy_rel.c)
            int en_holdkid_own(uint64_t actor, uint64_t body);
            if (lifter_copy && !body_copy && en_holdkid_own(la, body)) {
                static _Atomic uint32_t said_m;
                if (atomic_fetch_add(&said_m, 1) < 40) {
                    char an[48];
                    rt_log("coop: en: lift: the copy %s %llx lifts its own holder child %llx: let through", coop_actor_name(la, an, sizeof an), (unsigned long long)la, (unsigned long long)body);
                }
                return 0;
            }
        }
        // A copy body lifted by a lifter this game runs: the body's owner is asked for it (coop_enemy.c own_pass sends
        // ENM_LIFT, the owner offers it here as a hand-over does, PLAN.md 6.2's design item), and the lift waits for it.
        // The setup (main+0x1ba70c0, by key main+0x1ba6bb4: the check returns to +0x40 and +0x10c) is let through: the
        // Bokoblin lift module asks the setup on Enter and the lift itself (OneShotLifterRequestLifting, main+0x1ba6a20)
        // at its pickup clip's trigger, 0.46 to 0.53 s later in step 6.2's runs (the body's Liftable 1 to 2, seen), time
        // for the owner's offer and this game's take; if the body is still a copy then, the lift is refused at the
        // request (FN_LIFT_REQ, above: that node calls main+0x1ba7388, which makes no check of its own, not
        // main+0x1ba6a20, as this comment first said; research R49) and the module's failure branch cancels the setup
        // (OneShotLifterTryRequestSetupLiftCancel, node 14) [read: the graph, Bokoblin.action.lift.module]. The lift at once (main+0x1ba75d0) has no setup before it: refused,
        // asked all the same.
        int setup = c->x[30] - MOD_MAIN_BASE == 0x1ba7100 || c->x[30] - MOD_MAIN_BASE == 0x1ba6cc0;
        // (only for a lifter this game runs: an enemy's lifter, EM_OWNED. The Lift module's setups sit in the Lift
        // action alone, so each is a lift attempt: the kept logs' refusals, up to 24 in one Moriblin_Bone run, were all
        // the setup by key, main+0x1ba6cc0, of an owned Moblin at a copy Bokoblin, retried after each refusal [read])
        // (or this game's own Link: the tester at the Pebblits, "the player that does not own the Pebblit cannot pick it
        // up"; its node ExecutePlayerLift asks the setup by key at its enter, main+0x23f43dc, and the request 8 frames on
        // [read and seen, R49]. A stand-in is not this game's lifter.)
        int lifter_owned = (ml && atomic_load_explicit(&ml->state, memory_order_relaxed) == EM_OWNED) || (la && la == coop_player_actor());
        int ask = body_copy && lifter_owned;
        if (ask) atomic_store(&mb->lift_ask_ns, en_now());
        if (ask && setup) {   // (the request after this setup is refused while the body is still a copy: FN_LIFT_REQ)
            plat_mutex_lock(&lift_lk);
            int k = 0;
            for (int i = 0; i < 8; i++) if (!lift_rec[i].lifter || en_now() - lift_rec[i].ns > 2 * SEC) { k = i; break; }
            lift_rec[k].lifter = c->x[0], lift_rec[k].body = body, lift_rec[k].ns = en_now();
            plat_mutex_unlock(&lift_lk);
        }
        static _Atomic int said;
        char bn[48], ln[48];
        if (ask && setup) {
            if (atomic_fetch_add(&said, 1) < 40)
                rt_log("coop: en: lift: the setup of the lift of the copy %s %llx by %s %llx let through, its owner asked for it, from main+%#llx",
                       coop_actor_name(body, bn, sizeof bn), (unsigned long long)body, la > 0x10000 ? coop_actor_name(la, ln, sizeof ln) : "?", (unsigned long long)la,
                       (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
            return 0;
        }
        if (atomic_fetch_add(&said, 1) < 40)
            rt_log("coop: en: lift: the lift of %s%s %llx by %s%s %llx refused (%s), from main+%#llx",
                   body_copy ? "the copy " : "", body > 0x10000 ? coop_actor_name(body, bn, sizeof bn) : "?", (unsigned long long)body,
                   lifter_copy ? "the copy " : "", la > 0x10000 ? coop_actor_name(la, ln, sizeof ln) : "?", (unsigned long long)la,
                   ask ? "its owner's game runs the body; asked for it" : body_copy ? "its owner's game runs the body" : "the lifter's owner's game lifts",
                   (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
        c->x[0] = 0;
        return 1;
    }
    if (tl_act_actor) {   // a copy runs its owner's action (B.38): this one call tree goes through the switch, whole
        extern __thread uint32_t tl_act_ticks, tl_act_runs, tl_act_other;   // (counted for the prototype's log)
        extern __thread uint64_t tl_act_lr;
        int en_act_refuse(Cpu *c, uint64_t off);   // (an engine function an action ends in: skipped with the game's own "nothing done")
        if (en_act_refuse(c, off)) return 1;
        if (off == 0x1920) {   // a node of the copy's action (its actor, [[[node+8]+8]+0x1f8], the marked one): counted, denied by class
            uint64_t ctrl = coop_rd_ptr(coop_rd_ptr(c->x[0] + 8) + 8);
            if (ctrl && coop_rd_ptr(ctrl + 0x1f8) == tl_act_actor) { int en_act_tick_seen(uint64_t node); tl_act_ticks++; return en_act_tick_seen(c->x[0]); }
            // (another actor's node under the mark, were one calc ever run inside another's: not the copy's, judged below)
        }
        if (off == 0x50ad74 && coop_rd_ptr(c->x[0] + 0x18) == tl_act_actor) return 0;
        if (off == 0x50b404 && c->x[30] - MOD_MAIN_BASE == 0x50afe4 && coop_rd_ptr(c->x[0] + 0x1f8) == tl_act_actor) { tl_act_runs++; return 0; }
        if (off == 0x50b404 || off == 0x50ad74 || off == 0x2beb80 || off == 0x44ff30 || off == 0x42e0c8) tl_act_other++, tl_act_lr = (c->x[30] - MOD_MAIN_BASE) | off << 32;
        if (off == FN_PLAY && coop_rd_ptr(c->x[0]) == tl_act_actor) {
            // A play asked by a node of the copy's action (the request's actor at +0): the copy's slots play what its
            // owner states (slots_apply), so this one is answered "played" and not made (B.41).
            c->x[0] = 1;
            return 1;
        }
    } else if (off == 0x50ad74) {   // (of an enemy this game runs: the test's rewrite of its own request, then told)
        void en_test_verb_req(Cpu *c), en_act_owner(Cpu *c);
        en_test_verb_req(c), en_act_owner(c);
    }
    uint64_t actor;
    switch (off) {
    case 0x50b404: case 0x2beb80: case 0x42e0c8: actor = coop_rd_ptr(c->x[0] + 0x1f8); break;
    case 0x44ff30: actor = coop_rd_ptr(c->x[0] + 0xb70); break;
    case 0x50ad74: actor = coop_rd_ptr(c->x[0] + 0x18); break;
    case 0x1920: {   // a node's tick: none may run for a switched-off actor
        uint64_t nvt = c->x[0] > 0x10000 ? coop_rd_ptr(c->x[0]) : 0;
        if (nvt == MOD_MAIN_BASE + 0x38ef118 && two_front_tick(c)) return 1;   // (SelectorMoveToCameraFrontXZ: a Lynel's, above)
        if (nvt == MOD_MAIN_BASE + 0x37f7c80) ai_hide_seen(c->x[0]);   // (OneShotModelSetVisible: "The AI's hide")
        extern _Atomic int coop_zstuck_any;   // coop_enemy_zstuck.c: a Gibdo known here
        if (atomic_load_explicit(&coop_zstuck_any, memory_order_relaxed) && c->x[0] > 0x10000 && coop_rd_ptr(c->x[0]) == MOD_MAIN_BASE + 0x37ba848) { void en_zstuck_tick(Cpu *c, uint64_t node); __uint128_t v[2]; memcpy(v, c->v, sizeof v); en_zstuck_tick(c, c->x[0]); memcpy(c->v, v, sizeof v); }   // (ExecuteZombieStuckWeapon: a Gibdo's stuck items, coop_enemy_zstuck.c)
        { int coop_sage_node_tick(uint64_t node); if (coop_sage_node_tick(c->x[0])) return 1; }   // (a node of a Sage copy: refused, coop_sage.c; nothing read while none is made)
        if (!tl_off_actor) return 0;
        uint64_t ctrl = coop_rd_ptr(coop_rd_ptr(c->x[0] + 8) + 8);
        actor = ctrl ? coop_rd_ptr(ctrl + 0x1f8) : 0;
        if (actor != tl_off_actor) return 0;
        if (tl_ev_actor == actor && ctrl && ev_c90(actor) && ctrl == coop_rd_ptr(ev_c90(actor) + 0x48)) { atomic_fetch_add(&n_ev_ticks, 1); return 0; }   // (a node of its event controller: "A copy in a story event")
        EnCell *m = en_cell_of(actor);
        if (!m || !is_off(atomic_load(&m->state)) || !m->sw_on) return 0;
        if (ctrl && atomic_load_explicit(&m->unit_ctrl, memory_order_relaxed) == ctrl) { atomic_fetch_add_explicit(&m->unit_ticks, 1, memory_order_relaxed); return 0; }   // (a node of its kind's applying unit)
        if (atomic_fetch_add(&m->leaks, 1) < 3)
            rt_log("coop: en: leak: a node of %llx ticked with the switch on (from main+%#llx)", (unsigned long long)actor, (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
        return 1;
    }
    case 0x1bf9af8: case 0x1bfbc44: case 0x1bfbaa4: case 0x1bf8f74: case 0x1bfbb28: case 0x1bfd6a8: case 0xa9c250: {
        // The Shooter component (x0 = S, its owning actor at S+0x18; for main+0xa9c250 x0 is a shot record and w1 its new
        // state): prepare, shoot and request entries, logged for the enemies this sync knows, with what the game that
        // runs the enemy and a copy each do.
        if (off == 0x1bfbc44) { void coop_check_shot_use(uint64_t S, uint64_t r); coop_check_shot_use(c->x[0], c->x[1]); }   // (the uses' census: every shoot, coop_check.c)
        if (off == 0x1bf9af8 || off == 0x1bfbc44) {   // of an enemy this game runs: made here, captured and stated (coop_enemy_shot.c)
            uint64_t a0 = coop_rd_ptr(c->x[0] + 0x18);
            EnCell *m0 = a0 > 0x10000 ? en_cell_of(a0) : NULL;
            if (!m0 && a0 > 0x10000) {   // (the Shooter of a thing an enemy holds)
                uint64_t h0 = coop_enemy_holder(a0);
                m0 = h0 ? en_cell_of(h0) : NULL;
                if (m0 && c->x[1] > 0x10000) {   // (what it shoots is that enemy's too, in either game: held_shooter_at)
                    uint64_t pref = coop_rd_ptr(c->x[1] + 0x28);
                    en_held_add(pref ? coop_rd_ptr(pref + 0x40) : 0, h0);
                }
            }
            if (m0 && en_shot_hook(c, off, m0)) return 1;
            int en_shot_copy_hook(Cpu *c, uint64_t off, EnCell *m);   // (of a copy here: its own call refused, coop_enemy_shot.c)
            if (m0 && en_shot_copy_hook(c, off, m0)) return 1;
            if (!m0 && a0 > 0x10000) { int en_shot_dragon_hook(Cpu *c, uint64_t off, uint64_t actor); if (en_shot_dragon_hook(c, off, a0)) return 1; }   // (a sky dragon's: coop_enemy_shot.c)
        }
        static int on = -1;
        static _Atomic int said;
        if (on < 0) on = cfg_get("TOTK_COOP_EN_TEST_SHOTS") != NULL;
        if (!on || off == 0xa9c250) return 0;
        uint64_t a = coop_rd_ptr(c->x[0] + 0x18);
        EnCell *m = a > 0x10000 ? en_cell_of(a) : NULL;
        {   // (every caller, for the first calls: which actors use these at all)
            static _Atomic int any;
            char an[48] = "?";
            if (atomic_fetch_add(&any, 1) < 40) rt_log("coop: en: shot: (any) main+%#llx x0 %llx, [x0+0x18] %llx %s, from main+%#llx", (unsigned long long)off, (unsigned long long)c->x[0], (unsigned long long)a, a > 0x10000 ? coop_actor_name(a, an, sizeof an) : "-", (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
        }
        if (!m || atomic_fetch_add(&said, 1) >= 400) return 0;
        uint64_t rec = c->x[1], q = off == 0x1bfbc44 ? c->x[2] : c->x[1];
        uint32_t key = 0, idx = 0, flags = 0;
        float v[12] = {0};
        uint8_t st = 0;
        if (q > 0x10000) coop_rd(q + 0x1928, &key, 4), coop_rd(q + 0x192c, &idx, 4), coop_rd(q + 0x1938, &flags, 4), coop_rd(q + 0x1930, v, sizeof v);
        if (off == 0x1bfbc44 && rec > 0x10000) coop_rd(rec + 0xdf, &st, 1);
        rt_log("coop: en: shot: main+%#llx on %llx (cell state %d) from main+%#llx: x1 %llx x2 %llx x3 %llx; request key %08x index %d flags %x; vectors %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f; record state %u",
               (unsigned long long)off, (unsigned long long)a, (int)atomic_load(&m->state), (unsigned long long)(c->x[30] - MOD_MAIN_BASE), (unsigned long long)c->x[1], (unsigned long long)c->x[2], (unsigned long long)c->x[3],
               key, (int)idx, flags, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11], st);
        return 0;
    }
    case 0x1bf20cc: { int en_arm_hook(Cpu *c, uint64_t off); return en_arm_hook(c, off); }   // coop_enemy_arm.c
    case 0x1c18260: case 0x1c182cc: case 0x1c17980: case 0x1c18338: case 0x1c183b8: { int en_sweep_hook(Cpu *c, uint64_t off); return en_sweep_hook(c, off); }   // coop_enemy_arm.c: a sweep-out request
    case FN_PICK: return pick_hook(c);   // an animation's random pick ("A random pick")
    case 0x1b75888: {   // the equipment user's arrow prepare (coop_enemy_shot.c, "The fruit on an arrow")
        uint64_t a0 = c->x[0] > 0x10000 ? coop_rd_ptr(c->x[0] + 0x18) : 0;
        EnCell *m0 = a0 > 0x10000 ? en_cell_of(a0) : NULL;
        int en_eu_prep_hook(Cpu *c, EnCell *m, int off);
        return m0 ? en_eu_prep_hook(c, m0, is_off(atomic_load_explicit(&m0->state, memory_order_relaxed))) : 0;
    }
    case 0x1c3af24: case 0x1c3b584: case 0x1c3b9f0: case 0x1c3bda8: case 0x1c3c334: case 0x1c3c808: { int en_flux_hook(Cpu *c, uint64_t off); return en_flux_hook(c, off); }   // coop_enemy_shot.c: a Flux Construct's block shots
    case 0x1bfa698: case 0x1bfa87c: case 0x1bfa4e0: { int en_shs_hook(Cpu *c, uint64_t off); return en_shs_hook(c, off); }   // coop_enemy_shot.c: a Shooter put to sleep
    case 0x254d10: { int en_rag_hook(Cpu *c); void en_speed_give(uint64_t x, uint64_t actor); if (c->x[0] > 0x10000) en_speed_give(c->x[0], coop_rd_ptr(c->x[0] + 0x70)); return en_rag_hook(c); }   // coop_enemy_fx.c: a copy's own RagdollReaction naming refused
    case 0x253cb0: { int en_asbridge_hook(Cpu *c); return en_asbridge_hook(c); }   // coop_enemy_fx.c: a copy's own AS bridge's frames put back
    case 0x253998: { int en_actpart_hook(Cpu *c); void en_speed_give(uint64_t x, uint64_t actor); if (c->x[0] > 0x10000) en_speed_give(c->x[0], coop_rd_ptr(c->x[0] + 0x70)); return en_actpart_hook(c); }   // coop_enemy_fx.c: a copy's own Act naming refused
    case 0x1b94504: { int en_liftxl_hook(Cpu *c, int name); return en_liftxl_hook(c, 1); }   // coop_enemy_fx.c: a copy's LiftableState named by its owner's Liftable
    case 0x1b945ac: { int en_liftxl_hook(Cpu *c, int name); return en_liftxl_hook(c, 0); }   // coop_enemy_fx.c: and its frame
    case 0x24f40d0: { int en_holdkid_hook(Cpu *c, int del); return en_holdkid_hook(c, 0); }   // coop_enemy_rel.c: an owner's holder child made, carried
    case 0x24f30fc: { int en_holdkid_hook(Cpu *c, int del); return en_holdkid_hook(c, 1); }   // coop_enemy_rel.c: and its delete
    case 0x25aafec: case 0x25216a4: case 0x21cdf44: case 0x1d71dfc: case 0x24901b0: case 0x24902e0: { int en_fx_hook(Cpu *c, uint64_t off); return en_fx_hook(c, off); }   // coop_enemy_fx.c
    case 0x53c7f0: { int en_roll_confirm(Cpu *c); return en_roll_confirm(c); }   // the auto placement's confirm of a member: the one roll (coop_enemy_fx.c)
    case 0xd7ff68: { int coop_mount_herd_hook(Cpu *c); return coop_mount_herd_hook(c); }   // a wild herd is made in one game (coop_mount.c)
    case 0x21cd650: { void en_moon_local(void); en_moon_local(); return 0; }   // the blood moon begins here (coop_enemy.c)
    case 0x1c78060: case 0x1b738e4: case 0x1b73be4: case 0xb28394: { int en_loot_hook(Cpu *c, uint64_t off); return en_loot_hook(c, off); }   // coop_enemy_loot.c
    case FN_BRAIN_VERB: {   // (x0 the brain, w1 the verb, w2 bit 0 force): a held brain's own start is turned away (brain_starting)
        if (tl_brain_mine || !tl_grace_bsa || c->x[0] != tl_grace_bsa) return 0;
        uint32_t v = (uint32_t)c->x[1], cur = 0, n = atomic_fetch_add(&n_held_asks, 1);
        int same = v == tl_grace_verb, drop = !same && brain_starting(tl_grace_bsa);
        char an[48] = "", form[32] = "";
        coop_rd(tl_grace_bsa + 0x58, &cur, 4);
        en_form_text(tl_grace_actor, form);
        if (n < HELD_SAY)
            rt_log("coop: en: held: ask %u: %s %llx in verb %u asks verb %u (force %llu) from main+%#llx: %s; form '%s', senses %s", n + 1, coop_actor_name(tl_grace_actor, an, sizeof an), (unsigned long long)tl_grace_actor, cur, v,
                   (unsigned long long)(c->x[2] & 1), (unsigned long long)(c->x[30] - MOD_MAIN_BASE), same ? "its owner's" : drop ? "turned away, its brain's own start" : "let through, its hold over", form, senses_shut(tl_grace_actor) ? "shut" : "open");
        if (same) return 0;
        EnCell *hm = en_cell_of(tl_grace_actor);
        if (drop) {
            if (hm) form_take(c, tl_grace_actor, hm, 0), hm->start_frame = coop_sess_frame_no();   // (what the start put on the way to this ask; what it puts after it: at the next pre-calc)
            if (tl_grace_narrow && hm) hm->hold_frame = coop_sess_frame_no() + 2;   // (the start has come: its other nodes run in this tick and the next)
            c->x[0] = 0;
            return 1;
        }
        // (the hold's frames end too: the next pre-calc would ask the old verb with force again)
        if (hm) {
            if (!tl_grace_narrow) hm->brain_log_frame = coop_sess_frame_no();
            hm->grace_frame = hm->hold_frame = 0;
        }
        tl_grace_bsa = 0, tl_grace_actor = 0, tl_grace_narrow = 0, tl_grace_cell = NULL;
        return 0;
    }
    case FN_TARGETS_RESET: {   // the reset of the target slots of a held brain's actor (x0 points at the actor): the start's is turned away
        // Keyed on the call's own actor: the mark stays set after the held actor's calc, through the calcs of every
        // actor this sync does not map, until the next mapped enemy's, and their resets are their own.
        if (!tl_grace_bsa || coop_rd_ptr(c->x[0]) != tl_grace_actor) return 0;
        uint32_t n = atomic_fetch_add(&n_held_asks, 1);
        int drop = brain_starting(tl_grace_bsa);
        char an[48] = "";
        if (n < HELD_SAY)
            rt_log("coop: en: held: ask %u: %s %llx's target slots' reset (from main+%#llx): %s", n + 1, coop_actor_name(tl_grace_actor, an, sizeof an), (unsigned long long)tl_grace_actor,
                   (unsigned long long)(c->x[30] - MOD_MAIN_BASE), drop ? "turned away, its brain's own start" : "let through");
        if (!drop) return 0;
        if (tl_grace_narrow && tl_grace_cell) tl_grace_cell->hold_frame = coop_sess_frame_no() + 2;
        return 1;
    }
    case 0xbb0dd0: {   // the model controller's show/hide (x0 the controller, w1 visible, w2 the reason): logged for known enemies
        static _Atomic int said;
        uint64_t a = coop_rd_ptr(c->x[0] + 0x18);
        EnCell *m = a > 0x10000 ? en_cell_of(a) : NULL;
        if (m && atomic_fetch_add(&said, 1) < 60)
            rt_log("coop: en: hide: main+0xbb0dd0 on %llx (cell state %d): visible %llu, reason %llu, from main+%#llx", (unsigned long long)a, (int)atomic_load(&m->state), (unsigned long long)(c->x[1] & 1), (unsigned long long)c->x[2], (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
        return 0;
    }
    case 0x1bddcb0: {   // a ragdoll start (x0 the component, x1 the request): logged for the enemies this sync knows
        uint64_t a = coop_rd_ptr(c->x[0] + 0x18);
        EnCell *m = a > 0x10000 ? en_cell_of(a) : NULL;
        // A COPY starts no ragdoll of its own, partial or full: its main body is static
        // and its root is written, and a partial ragdoll started on it (the flinch this sync used to ask for, or the one
        // its own damage step asks when this game's player strikes it) threw the model into the sky until it ended, when
        // it snapped back (a tester watching the runs, 2026-11-16; with the flinch request off, no more). What the
        // owner's enemy's ragdoll looks like, flinch included, comes as bones (coop_enemy_pose.c).
        if (m && atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY) {
            static _Atomic int said_c;
            if (atomic_fetch_add(&said_c, 1) < 20) rt_log("coop: en: rag: a ragdoll start on the copy %llx turned away (from main+%#llx): its owner's comes as bones", (unsigned long long)a, (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
            c->x[0] = 0;
            return 1;
        }
        static _Atomic int said;
        uint8_t rq[0x40] = {0};
        if (!m || !coop_rd(c->x[1], rq, sizeof rq) || atomic_fetch_add(&said, 1) >= 60) return 0;
        char hex[0x40 * 2 + 20];
        for (int i = 0; i < 0x40; i++) snprintf(hex + i * 2 + i / 8, 4, "%02x%s", rq[i], (i & 7) == 7 ? " " : "");
        rt_log("coop: en: rag: start asked of %llx (cell state %d) from main+%#llx: %s", (unsigned long long)a, (int)atomic_load(&m->state), (unsigned long long)(c->x[30] - MOD_MAIN_BASE), hex);
        return 0;
    }
    default: return 0;
    }
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m) {   // (a Sage copy, no actor of this sync's: every runner and its action request turned away, coop_sage.c)
        int coop_sage_is_copy(uint64_t actor);
        void coop_sage_turned(void);
        if (!coop_sage_is_copy(actor)) return 0;
        coop_sage_turned();
        if (off == 0x50ad74) c->x[0] = 2;   // what a caller of a request without a slot gets
        return 1;
    }
    if (off == 0x50b404 && c->x[0] && atomic_load_explicit(&m->unit_ctrl, memory_order_relaxed) == c->x[0]) { atomic_fetch_add_explicit(&m->unit_runs, 1, memory_order_relaxed); return 0; }   // (its kind's applying unit: "Values its owner's AI sets")
    // (not marked run by the two graphs the game ticks for an enemy whose calc it skips: the calc's paused path enters its
    // NoCalcSkipUtility (the return main+0x429490) and slot 51 its PostSensorUtility (main+0x19508ec), where no brain, action
    // or Utility graph runs. A Lynel, Hinox, Talus or Gleeok has them and read as run for ever: skipped by its owner's LOD, out of
    // its camera's view past 50 m, it stood still and was offered to nobody (PLAN.md D117). Run, one is marked by its Utility)
    if (!(off == 0x50b404 && (c->x[30] == MOD_MAIN_BASE + 0x429490 || c->x[30] == MOD_MAIN_BASE + 0x19508ec)))
        atomic_store_explicit(&m->run_frame, coop_sess_frame_no(), memory_order_relaxed);
    if (tl_ev_actor && tl_ev_actor == actor && (off == 0x42e0c8 || off == 0x2beb80 || off == 0x50b404) && ev_c90(actor) && c->x[0] == coop_rd_ptr(ev_c90(actor) + 0x48))
        return 0;   // (inside its own event controller's run, that controller only: "A copy in a story event")
    if (is_off(atomic_load_explicit(&m->state, memory_order_relaxed)) && ev_runner_pass(c, off, actor, m)) {   // (its event controller: run, marked)
        uint64_t prev = tl_ev_actor;
        tl_ev_actor = actor, c->pc = MOD_MAIN_BASE + off;
        rt_dispatch(c);
        tl_ev_actor = prev;
        return 1;
    }
    // A new actor not this game's own (new, held, or a copy) is turned away from its first calc. Its warm-up (the
    // calc's "A new actor thinks until its interrupt graph has started") waits only for that interrupt graph, which its
    // calc starts inline: the brain calc's inline body (research enemy/gaps/R1-copy-switch.md, the calc entered at
    // main+0x41c6b8) calls the root start main+0x57f92c at main+0x41de18 on the root index [ctrl+0x19c], and
    // main+0x565f74 then main+0x57f92c at main+0x41f6b8 and main+0x41f6d0 on the pending root (i16)[inst+0xde] [read:
    // the bl words at those addresses, 2026-11-25; Ghidra has no function over them, so its xrefs to the two list only
    // the runners below, main+0x2beb80, 0x50b404 and 0x42e0c8, which start their own graphs' roots the same way]. So not
    // through these runners; letting them through as well let a copy act on its own in its first frames: a Sage copy's
    // brain registered it as this player's follower (sages.md, the add-follower node main+0xd3438c), and the census left
    // a copy's first second out for its effects. Should a kind's interrupt graph start through a runner after all, it
    // would never start here, and a dying copy of it would not die (3dc00666d's Lizalfos): so an actor whose interrupt
    // graph has not started by frame WARM_FB of its warm-up has its runners let through again until it starts, as before
    // this change, counted and logged by its name ("inert fallback").
    if (!is_off(atomic_load_explicit(&m->state, memory_order_relaxed)) ||
        (!atomic_load_explicit(&m->warm, memory_order_relaxed) && (warm_fallback(m)))) {
        atomic_fetch_add_explicit(&m->passed, 1, memory_order_relaxed);
        return 0;
    }
    if (!atomic_load_explicit(&m->warm, memory_order_relaxed)) atomic_fetch_add_explicit(&m->warm_turned, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&m->turned, 1, memory_order_relaxed);
    if (off == 0x50ad74) c->x[0] = 2;   // what a caller of a request without a slot gets
    return 1;
}

static uint64_t inline_inst(uint64_t actor, uint64_t *ctrl_out) {
    uint64_t bsa = en_bsa(actor), rec = bsa ? coop_rd_ptr(bsa + 0x2618) : 0, ctrl = rec ? coop_rd_ptr(rec + 0x18) : 0;
    *ctrl_out = ctrl;
    return ctrl ? coop_rd_ptr(coop_rd_ptr(ctrl + 0x20)) : 0;
}
static void four_writes(uint64_t actor, EnCell *m) {
    uint64_t ctrl, inst = inline_inst(actor, &ctrl);
    if (!ctrl || !inst) return;
    // (all four are kept: on enemies that had run for a while the root index and the pending root read -1 already,
    // but a young actor's can still name the root its interrupt graph has to start)
    if (!m->sw_saved) {
        m->sw_saved = 1, m->sw_root = -1, m->sw_pend = -1;
        coop_rd(inst + 0x90, &m->sw_qcount, 4), coop_rd(inst + 0xd8, &m->sw_bits, 2), coop_rd(ctrl + 0x19c, &m->sw_root, 4), coop_rd(inst + 0xde, &m->sw_pend, 2);
    }
    int32_t m1 = -1;
    int16_t s1 = -1;
    uint32_t zero = 0;
    uint16_t w = 0;
    memcpy((void *)(uintptr_t)(ctrl + 0x19c), &m1, 4);
    memcpy((void *)(uintptr_t)(inst + 0xde), &s1, 2);
    memcpy((void *)(uintptr_t)(inst + 0x90), &zero, 4);
    coop_rd(inst + 0xd8, &w, 2);
    w &= (uint16_t)~1u;
    memcpy((void *)(uintptr_t)(inst + 0xd8), &w, 2);
}
static uint64_t main_body(uint64_t actor) {
    uint64_t phys = coop_rd_ptr(en_comps(actor) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
    return ctl ? coop_rd_ptr(ctl + 0x150) : 0;
}
// A static body at a take-over (the tester's play of 2026-11-30: four Pebblits never woke, the Link 1.1 m from one; they
// woke on 2026-11-20) [read in Ghidra, and the four controllers read live: state 1, the state before it 0, no contact,
// body static]. A sleeping Pebblit's graphs (GolemLittle.action.Sleep, .brain.sleep) make its main body static while its
// controller is on the ground (QueryPhysicsCctIsOnGround: move state 0), and look for a target only while it is. The
// state follows the controller's own contact, D+0x20 (D = [K+0x20]), in the result pass main+0x240440: 1 is the
// ground's, 0 the air's. A settled body's contacts are not looked for again (main+0x2415f4 returns at once while bit 15
// of body+0x68 is clear), so a static body keeps the contact it had, and a lost one never comes back: in the air for
// good, never awake. Each put loses it (the controller's +0xc0 calls +0x248, which runs main+0x298e584: D+0x20 = 0), and
// the warp of "A take-over throws no one" ends in that call (main+0x269b88). So:
// - the warp is not made while the main body is static, or about to be: en_take_warp_hook. (A static body is moved by
//   nothing, so the throw the warp prevents cannot come of the main body; a keyframed part of a static one is not warped.)
// - the copy of one its owner's game has static (EnState.cct bit 0x10) is taken over in the air's state, whatever its
//   owner's: en_act_cct_put. Its own contact was lost with every put, so the ground's state stated alone let its graph
//   make it static that frame, without a contact. In the air and dynamic it lands by itself first.
// - a body that was static when it was made a copy goes back dynamic, body_own: its own graph makes it static again when
//   it sleeps on, and nothing gives it its type back when it has woken in the other game meanwhile (the node that does
//   is the Sleep action's Leave, which this game then never runs).
// Pebblits alone wait for the ground to wake (a Gibdo's sleep asks it for its slope fit, its body dynamic); an Evermean's WasteTime and an Octorok's utility make a body static
// too (the graphs), and their waking asks for no ground.
static int body_type(uint64_t body) {   // 0 static, 1 keyframed, 2 dynamic, as main+0xae4300 reads it
    uint64_t flags = coop_rd_ptr(body + 0x68), req = coop_rd_ptr(body + 0x60);
    uint32_t rq = 0, rt = 0;
    if (req && coop_rd(req + 0xd4, &rq, 4) && (rq & 4) && coop_rd(req + 0x80, &rt, 4)) return rt > 2 ? 2 : (int)rt;
    return flags & 0x40 ? 0 : flags & 0x80 ? 1 : 2;
}
static int body_own(const EnCell *m) { return m->body_type0 > 1 ? m->body_type0 - 1 : 2; }   // (its own type from before it was made static here; a static one dynamic: above)
// ---- A rider on a moving enemy (the tester's fort Talus play on 0c71f55f: the lookout Bokoblins looked perched or
// floating on the copy) [read: research enemy/gaps/R48-rider-support-body.md unless marked] ----------------------------
// The deck an enemy stands on is a body of the enemy under it: a fort Talus's RigidBody_Fort, a kinematic body that
// follows its Fort bone, to which its two boards are fixed. A copy rider was put in world coordinates by its own
// interpolation while its platform's copy trailed on its own (1.5 to 2.0 m against the copy's boards in a turn). No
// field holds "the body I stand on"; the character controller's contact list does (Ctl = [[[E+0x228]+0x50]+0x20],
// P = [[Ctl+0x10]+8], X = [[P+0x18]+0x148]), walked as the game's own node main+0x26dc5ec walks it: the iterator from
// main+0x525574(it, X), an array of 16-byte entries (the contact, then a flag byte; skipped when the contact's u16
// +0x4c has bit 2 or the flags bit 1) or an intrusive list (kept when (+0x4c & 0x84) == 0x80), each entry's other body
// main+0x297eb8c(entry), the body's actor [[body+0x110]+0x18] [read: decompiled here]. So the game that runs a rider
// states the listed enemy whose body it touches (the one whose contact normal is most upward), that body's index k in
// the platform's bodies (coop_life.c all_bodies, built from the same data in both games [guess: the same order]), and
// its place and turn in that body's frame (its pose +0x98, 3x4 rows); the copy's game puts the copy at its own copy
// platform's body k times that, whatever its role there, at the same T. The body's pose read in phase 0 is the end of
// the previous frame [guess], a frame behind the deck. No platform here, or one that would move the rider more than 20 m
// from its world place: the world place, as before, logged. Read every third frame for an enemy run here within 60 m
// of a Link, the support held 0.3 s after its contact was last seen.
// [guess: whether an enemy's controller runs the ground carry extension; the normal's sign (either taken)]
#define RIDE_HOLD_NS 300000000ull
static void quat_slerp(const float a[4], const float b[4], float t, float out[4]);   // (below)
static PlatMutex bc_lk = PLAT_MUTEX_INIT;
static struct { uint64_t actor; uint32_t gen, frame; int n; uint64_t b[64]; } bcache[16];   // (by the actor's number too: another made at a freed one's address had its bodies for up to a second, PLAN.md A8)
static int bodies_cached(Cpu *c, uint64_t a, uint64_t *out, int max) {   // (an actor's bodies, read again each second)
    int coop_life_bodies(Cpu *c, uint64_t actor, uint64_t *out, int max);   // coop_life.c
    uint32_t fr = coop_sess_frame_no();
    int k = -1, old = 0;
    uint32_t ag = 0;
    coop_rd(a + 0x10, &ag, 4);
    plat_mutex_lock(&bc_lk);
    for (int i = 0; i < 16; i++) {
        if (bcache[i].actor == a) { k = i; break; }
        if (fr - bcache[i].frame > fr - bcache[old].frame) old = i;
    }
    int fresh = k >= 0 && bcache[k].gen == ag && fr - bcache[k].frame < 60;
    plat_mutex_unlock(&bc_lk);
    if (!fresh && c) {
        uint64_t b[64];
        int n = coop_life_bodies(c, a, b, 64);
        plat_mutex_lock(&bc_lk);
        if (k < 0) k = old;
        bcache[k].actor = a, bcache[k].gen = ag, bcache[k].frame = fr, bcache[k].n = n;
        memcpy(bcache[k].b, b, sizeof(uint64_t) * (size_t)n);
        plat_mutex_unlock(&bc_lk);
    }
    if (k < 0) return 0;
    plat_mutex_lock(&bc_lk);
    int n = bcache[k].actor == a && bcache[k].gen == ag ? bcache[k].n : 0;
    if (n > max) n = max;
    memcpy(out, bcache[k].b, sizeof(uint64_t) * (size_t)n);
    plat_mutex_unlock(&bc_lk);
    return n;
}
static int body_pose(uint64_t body, float p[3], float r[9]) {   // a body's last transform (+0x98, 3x4 rows)
    float m[12];
    if (!body || !coop_rd(body + 0x98, m, sizeof m)) return 0;
    for (int i = 0; i < 12; i++) if (!isfinite(m[i])) return 0;
    for (int i = 0; i < 3; i++) { p[i] = m[i * 4 + 3]; for (int j = 0; j < 3; j++) r[i * 3 + j] = m[i * 4 + j]; }
    return 1;
}
// A platform's deck as it is drawn this frame, for the game that puts a rider on it or holds a board to it (research
// enemy/gaps/R57-deck-pose-frame-order.md 3). Read in phase 0, a deck's pose is the target its last slot 50 set, the
// bone pose of the frame before, in either order of the physics step against our phase 0 and the slot-50 pass, when it
// is read as the game reads a body's next pose (main+0xa14d78: the matrix at [[body+0x60]+8] while that block's +0xd4
// bit 6 is set, a pending set transform; otherwise +0x98, the body's last transform) [read]; bare +0x98 lags one frame
// or two. A copy's deck is teleported to its bone each slot 50 with no velocity (its root is put, which sets Ctl+0x188
// bit 0; the warp handler main+0x269b88 sets each tracked body's transform) [read, R57 3.3], so the frame left is taken
// from this game's own two samples: p + (p - p_prev), R R_prev^T R, when the last sample is from the frame before and
// the deck moved under 2 m in it. In the fort Talus repro the deck rose and fell about 7 m against the Talus's root in
// a second, a frame of it 0.15 m at 45 fps, and the copy's riders were 0.27 to 0.30 m off in those seconds. 1: read;
// pn, rn the next pose (where the deck
// was drawn last frame), pe, re this frame's.
static int body_next(uint64_t body, float p[3], float r[9]) {
    uint64_t req = coop_rd_ptr(body + 0x60);
    uint32_t fl = 0;
    float m[12];
    if (!req || !coop_rd(req + 0xd4, &fl, 4) || !(fl >> 6 & 1) || !coop_rd(req + 8, m, sizeof m)) return body_pose(body, p, r);
    for (int i = 0; i < 12; i++) if (!isfinite(m[i])) return body_pose(body, p, r);
    for (int i = 0; i < 3; i++) { p[i] = m[i * 4 + 3]; for (int j = 0; j < 3; j++) r[i * 3 + j] = m[i * 4 + j]; }
    return 1;
}
static PlatMutex dk_lk = PLAT_MUTEX_INIT;
static struct { uint64_t body; uint32_t fr, fr0; float p[3], r[9], p0[3], r0[9]; } dk[32];
static int deck_now(uint64_t body, float pe[3], float re[9], float pn[3], float rn[9]) {
    uint32_t fr = coop_sess_frame_no();
    float p[3], r[9];
    int k = -1, old = 0;
    plat_mutex_lock(&dk_lk);
    for (int i = 0; i < 32 && k < 0; i++) {
        if (dk[i].body == body) k = i;
        else if (fr - dk[i].fr > fr - dk[old].fr) old = i;
    }
    if (k < 0) k = old, memset(&dk[k], 0, sizeof dk[k]), dk[k].body = body;
    if (dk[k].fr != fr || !dk[k].fr) {
        if (!body_next(body, p, r)) { plat_mutex_unlock(&dk_lk); return 0; }
        if (dk[k].fr && dk[k].fr == fr - 1) dk[k].fr0 = dk[k].fr, memcpy(dk[k].p0, dk[k].p, 12), memcpy(dk[k].r0, dk[k].r, 36);
        else dk[k].fr0 = 0;
        dk[k].fr = fr | (fr ? 0 : 1), memcpy(dk[k].p, p, 12), memcpy(dk[k].r, r, 36);
    }
    memcpy(pn, dk[k].p, 12), memcpy(rn, dk[k].r, 36), memcpy(pe, pn, 12), memcpy(re, rn, 36);
    float d2 = 0;
    for (int j = 0; j < 3; j++) d2 += (dk[k].p[j] - dk[k].p0[j]) * (dk[k].p[j] - dk[k].p0[j]);
    if (dk[k].fr0 && dk[k].fr0 == dk[k].fr - 1 && d2 < 2.f * 2.f) {
        float t[9], u[9], q[4];
        const float *R = dk[k].r, *R0 = dk[k].r0;
        for (int j = 0; j < 3; j++) pe[j] = 2 * dk[k].p[j] - dk[k].p0[j];
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) t[i * 3 + j] = R[i * 3 + 0] * R0[j * 3 + 0] + R[i * 3 + 1] * R0[j * 3 + 1] + R[i * 3 + 2] * R0[j * 3 + 2];   // R R0^T
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) u[i * 3 + j] = t[i * 3 + 0] * R[0 * 3 + j] + t[i * 3 + 1] * R[1 * 3 + j] + t[i * 3 + 2] * R[2 * 3 + j];   // (R R0^T) R
        en_quat_of_rot(u, q), en_rot_of_quat(q, re);   // (made a rotation again)
    }
    plat_mutex_unlock(&dk_lk);
    return 1;
}
static uint64_t body_actor(uint64_t body) { return body ? link_actor(coop_rd_ptr(body + 0x110) + 0x18) : 0; }
// (the owner) the listed enemy whose body enemy E stands on: its actor and that body, 0 none
// dragons: also a sky dragon (coop_dragon.c), which is no listed enemy, for this Link's own touch only (docs/coop/dragons.md:
// the game whose Link stands on one runs it).
static uint64_t support_of(Cpu *c, uint64_t E, uint64_t *body_out, int dragons) {
    int coop_dragon_is(uint64_t a);   // coop_dragon.c
    uint64_t ctl = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(E + 0x228) + 0x50) + 0x20), h = ctl ? coop_rd_ptr(ctl + 0x10) : 0, P = h ? coop_rd_ptr(h + 8) : 0;
    // (the contact list by the game's own getter, main+0x298f9cc(P), as the node gets it; its iterator main+0x525574(X)
    // writes its result through x8, the node's sp+0x18 [read: the lifted call site in f_70026dc5ec])
    uint64_t X = P ? coop_guest_call(c, MOD_MAIN_BASE + 0x298f9cc, P, 0, 0, 0) : 0;
    if (X < 0x10000) return 0;
    static __thread _Alignas(16) uint8_t it[0x60];
    memset(it, 0, sizeof it);
    uint64_t x8 = c->x[8];
    c->x[8] = (uint64_t)(uintptr_t)it;
    coop_guest_call(c, MOD_MAIN_BASE + 0x525574, X, 0, 0, 0);
    c->x[8] = x8;
    int32_t mode = 0, linkoff = 0;
    uint8_t m9c = 0;
    uint32_t end = 0, idx = 0;
    coop_rd(X + 0x98, &mode, 4), coop_rd(X + 0x9c, &m9c, 1);
    int list = it[0x40] != 0;
    if (mode == 2 && !m9c) coop_rd(X + 0xc, &end, 4); else if (mode != 2) coop_rd(X + 8, &end, 4);
    uint64_t base, cur, lend, head = 0;
    memcpy(&idx, it, 4), memcpy(&base, it + 8, 8), memcpy(&cur, it + 0x20, 8), memcpy(&linkoff, it + 0x28, 4), memcpy(&lend, it + 0x30, 8);
    if (list) { int32_t lo = 0; coop_rd(X + 0x74, &lo, 4); head = X - (uint64_t)(int64_t)lo + 0x60; }
    uint64_t best = 0, best_body = 0;
    float best_ny = -1;
    for (int guard = 0; guard < 32; guard++) {
        uint64_t ent;
        if (!list) { if (idx >= end || !base) break; ent = base + (uint64_t)idx * 0x10; }
        else { if (!cur || cur == head || cur == lend) break; ent = cur; }
        uint64_t body = coop_guest_call(c, MOD_MAIN_BASE + 0x297eb8c, ent, 0, 0, 0), a = body_actor(body), ct = coop_rd_ptr(ent);
        float nrm[3] = {0};
        if (a && a != E && (dragons == 2 || en_cell_of(a) || (dragons && coop_dragon_is(a))) && ct && coop_rd(ct + 0x0c, nrm, 12) && isfinite(nrm[1]) && fabsf(nrm[1]) > best_ny) best_ny = fabsf(nrm[1]), best = a, best_body = body;
        if (!list) {   // (the next entry kept: as the node's loop skips)
            for (idx++; idx < end; idx++) {
                uint64_t e2 = base + (uint64_t)idx * 0x10, c2 = coop_rd_ptr(e2);
                uint16_t f4c = 0;
                uint8_t fl = 0;
                coop_rd(e2 + 8, &fl, 1);
                if (!(c2 && coop_rd(c2 + 0x4c, &f4c, 2) && (f4c & 4)) && !(fl & 2)) break;
            }
        } else {
            for (int g2 = 0; g2 < 64; g2++) {
                cur = coop_rd_ptr(cur + (uint64_t)(int64_t)linkoff + 8) - (uint64_t)(int64_t)linkoff;
                if (!cur || cur == lend || cur == head) break;
                uint64_t c2 = coop_rd_ptr(cur);
                uint16_t f4c = 0;
                uint8_t fl = 0;
                coop_rd(cur + 8, &fl, 1);
                if (c2 && coop_rd(c2 + 0x4c, &f4c, 2) && (f4c & 0x84) == 0x80 && !(fl & 2)) break;
            }
        }
    }
    if (best_ny < 0.5f) return 0;   // (a wall, not a floor)
    *body_out = best_body;
    return best;
}
// What this Link stands on, of any kind (support_of with dragons 2: every actor, not only enemies and dragons), for
// coop_players.c's lift ride (coop_story.c, "Lifts"). Read by en_touch_scan at phase 0, where the contact list is read
// for the touch, and only while the tick has asked in the last second (a lift near); the tick gets the latest, 0 when
// none was read in the last 0.2 s.
static _Atomic uint64_t sup_any, sup_any_ns, sup_any_want_ns;
uint64_t en_support_any(void) {
    uint64_t now = plat_now_ns();
    atomic_store(&sup_any_want_ns, now);
    return now - atomic_load(&sup_any_ns) < 200000000ull ? atomic_load(&sup_any) : 0;
}
// ---- What this Link stands on or climbs (PLAN.md "A Link flung off the fort Talus at a take-over", design (a)) ------
// The game whose Link stands on or climbs an enemy runs it (coop_enemy.c own_pass, en_touched_here): only that game has
// its Link's controller and the enemy's bodies in one physics world, and a copy's bodies are teleported each frame, so
// they carry no one. Standing: the listed enemy whose body this Link's controller touches with the most upward normal
// (support_of, as an enemy rider's, research R48; R75 3: the Player's controller is the same chain). Climbing: the
// game's own test, bit 22 (Climb) of the Player's action-verb attributes, as the enemies' node QueryIsTargetClimb reads
// it (main+0x1b083e8: BSA = [[A+0x228]+0x158], the five slots' verbs u32 [BSA+0x84 + 4i], each verb's row
// u64 [BSA+0x4e0 + v*0x10 + 8], v over 0x11b taken as 0), set exactly for the verbs 69 DashUp, 70 Climb and 71
// ClimbLadder; and then the actor the climb extension holds, link [K+0x1958] of the controller's extension K whose
// vtable is main+0x36cebd8 (CharacterExternalPlayerClimb), set each climb update from that frame's hit body and not
// cleared when the climb ends (research R75 "Climbing now"; a ladder, 71, keeps the last wall's link: not read then).
// [guess: that the cached verbs are this frame's or the last; R75]
#define CLIMB_K_VT 0x36cebd8
#define TW_NS 2000000000ull   // (how long a take-over's warp watch lasts: "A take-over throws no one", below)
#define TW_LOG_NS 500000000ull   // (and how long the frames after it are logged for what this Link touches)
static uint64_t link_climbed(uint64_t A, uint32_t *verb) {   // the listed enemy actor this Link climbs, 0 none
    uint64_t bsa = coop_rd_ptr(coop_rd_ptr(A + 0x228) + 0x158);
    uint32_t v[5];
    if (!bsa || !coop_rd(bsa + 0x84, v, sizeof v)) return 0;
    uint64_t w = 0;
    int wall = 0;
    for (int i = 0; i < 5; i++) {
        uint64_t row = 0;
        coop_rd(bsa + 0x4e0 + (uint64_t)(v[i] <= 0x11b ? v[i] : 0) * 0x10 + 8, &row, 8);
        w |= row;
        if (v[i] == 69 || v[i] == 70) wall = 1, *verb = v[i];
    }
    int climbing = (w >> 22 & 1) && wall;
    uint64_t ctl = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(A + 0x228) + 0x50) + 0x20), C = ctl ? coop_rd_ptr(ctl + 0x10) : 0;
    int32_t n = 0;
    uint64_t arr = C ? coop_rd_ptr(C + 0x58) : 0, a = 0;
    if (arr && coop_rd(C + 0x50, &n, 4) && n > 0 && n <= 64)
        for (int i = 0; i < n; i++) {
            uint64_t K = coop_rd_ptr(arr + (uint64_t)i * 8);
            if (K && coop_rd_ptr(K) == MOD_MAIN_BASE + CLIMB_K_VT) { a = link_actor(coop_rd_ptr(K + 0x1958)); break; }
        }
    {   // (each climb's start and end: the verbs and the link then, to see that the cached verbs leave the climb when it
        // ends and the link is not read after; the review of daf0e272, item 4)
        static int was;
        static _Atomic int said;
        if (climbing != was && atomic_fetch_add(&said, 1) < 80)
            rt_log("coop: en: touch: this Link's climb %s: verbs %u %u %u %u %u, the climb's link %llx%s", climbing ? "begins" : "ends", v[0], v[1], v[2], v[3], v[4],
                   (unsigned long long)a, a && en_cell_of(a) ? " (a listed enemy)" : "");
        was = climbing;
    }
    if (!climbing) return 0;
    return a && a != A && en_cell_of(a) ? a : 0;
}
static uint64_t tch_body;   // (phase 0) the body of tch_raw this Link stands on, 0 a climb or none
static uint64_t tch_raw, tch_last_ns, tch_run_ns, tch_run_last;   // (phase 0, under the enemy lock) the actor, when last; the current unbroken contact's start and last frame
static int tch_climb;
// Once a phase 0, before the ownership pass (coop_enemy.c coop_enemy_phase0): what this Link touches now, held 1 s.
void en_touch_scan(Cpu *c, uint64_t now) {
    uint64_t A = coop_player_actor(), body = 0, a = 0;
    {   // A load, a warp (this Link 10 m or more from its last place in one pass) or this Link's death ends the touch at
        // once; a menu keeps it, as a ridden mount (the lead's decision (i), 2026-11-23: the enemy stands in the other
        // games while this one sits in its menu, logged by coop_enemy.c's menu hold)
        static float last[3];
        static int have_last;
        float p[3];
        int coop_life_of(uint64_t a);   // coop_world.c
        int jump = 0;
        if (A && coop_rd(A + COOP_ACTOR_POS, p, 12)) {
            if (have_last) jump = (p[0] - last[0]) * (p[0] - last[0]) + (p[1] - last[1]) * (p[1] - last[1]) + (p[2] - last[2]) * (p[2] - last[2]) >= 100.0f;
            memcpy(last, p, 12), have_last = 1;
        }
        const char *why = !A || coop_sess_loading() ? "a load" : jump ? "a warp" : coop_life_of(A) == 0 ? "this Link's death" : NULL;
        if (why) {
            if (tch_raw) {
                static _Atomic int said_end;
                if (atomic_fetch_add(&said_end, 1) < 40) rt_log("coop: en: touch: this Link is off %llx at once (%s)", (unsigned long long)tch_raw, why);
            }
            tch_raw = 0, tch_run_ns = 0;
            return;
        }
        int coop_stood_for_ms(void);   // coop_players.c
        if (tch_raw && coop_stood_for_ms() >= 0) { tch_last_ns = now; return; }   // (a menu: the touch is held as it was)
    }
    uint32_t verb = 0;
    int climb = 0;
    if (A) {
        uint64_t x[31], sp = c->sp, pc = c->pc;
        memcpy(x, c->x, sizeof x);
        if ((a = link_climbed(A, &verb)) != 0) climb = 1;
        else a = support_of(c, A, &body, 1);
        if (plat_now_ns() - atomic_load(&sup_any_want_ns) < 1000000000ull) {   // (a lift near: what it stands on, of any kind)
            uint64_t b2 = 0;
            atomic_store(&sup_any, climb ? 0 : support_of(c, A, &b2, 2)), atomic_store(&sup_any_ns, plat_now_ns());
        }
        memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
    }
    if (a) {
        if (a != tch_raw || now - tch_last_ns >= SEC) {
            static _Atomic int said;
            char nm[48];
            if (atomic_fetch_add(&said, 1) < 60)
                rt_log("coop: en: touch: this Link %s %s %llx%s", climb ? "climbs" : "stands on", coop_actor_name(a, nm, sizeof nm), (unsigned long long)a,
                       climb ? (verb == 69 ? " (verb 69 DashUp)" : " (verb 70 Climb)") : "");
        }
        // (the claim counts from the start of the current unbroken contact, a gap of one frame allowed: a landing
        // that jumps off at once claims nothing; the review of daf0e272)
        uint64_t gap = (uint64_t)frame_step_now_us() * 2500;   // (a frame's gap at this game's own step, 2.5 steps: the review of c83f5203)
        if (gap < 40000000ull) gap = 40000000ull;
        if (a != tch_raw || !tch_run_ns || now - tch_run_last > gap) tch_run_ns = now;
        tch_run_last = now;
        tch_raw = a, tch_last_ns = now, tch_climb = climb, tch_body = climb ? 0 : body;
        // (the frames after a take-over of what this Link touches: its speed and the climb's state, for the pass
        // condition; the enemy's own speed beside it, its main body's)
        EnCell *m = en_cell_of(a);
        if (m && m->tw_left && now - m->tw_t0_ns < TW_LOG_NS) {
            float lv[3] = {0}, ev[3] = {0};
            uint64_t lb = main_body(A), eb = main_body(a);
            if (lb) coop_rd(lb + 0xf8, lv, 12);
            if (eb) coop_rd(eb + 0xf8, ev, 12);
            // (and its place in the frame of the body it stands on: carried, it stays put there; thrown, it leaves)
            float lp[3] = {0}, bp[3], br[9], q[3] = {0};
            int inb = body && coop_rd(A + COOP_ACTOR_POS, lp, 12) && body_pose(body, bp, br);
            if (inb) {
                float d[3] = {lp[0] - bp[0], lp[1] - bp[1], lp[2] - bp[2]};
                for (int j = 0; j < 3; j++) q[j] = br[0 * 3 + j] * d[0] + br[1 * 3 + j] * d[1] + br[2 * 3 + j] * d[2];
            }
            static _Atomic int said_v;
            if (atomic_fetch_add(&said_v, 1) < 600)
                rt_log("coop: en: touch: frame %u after the take-over of %llx: this Link's velocity %.2f %.2f %.2f (%.2f m/s), the enemy's %.2f %.2f %.2f, %s; in its body's frame %s%.2f %.2f %.2f",
                       (unsigned)(coop_sess_frame_no() - m->tw_frame0), (unsigned long long)a, lv[0], lv[1], lv[2], sqrtf(lv[0] * lv[0] + lv[1] * lv[1] + lv[2] * lv[2]),
                       ev[0], ev[1], ev[2], climb ? "climbing" : "standing", inb ? "" : "(none) ", q[0], q[1], q[2]);
        }
    } else if (tch_raw && now - tch_last_ns >= SEC) {
        static _Atomic int said_off;
        if (atomic_fetch_add(&said_off, 1) < 60) rt_log("coop: en: touch: this Link is off %llx (1 s since its last contact)", (unsigned long long)tch_raw);
        tch_raw = 0;
    }
}
// The body of the actor this Link stands on now: 0 none, a climb, or no contact in this unbroken run (the same gap of a
// frame as en_touch_raw's run, not its 1 s hold: a ride held a second after the Link left stated an offset of tens of
// metres; the lead's review). The sky dragons' rider (coop_dragon.c coop_dragon_ride_here).
uint64_t en_touch_body(uint64_t now) {
    uint64_t gap = (uint64_t)frame_step_now_us() * 2500;
    if (gap < 40000000ull) gap = 40000000ull;
    return tch_raw && tch_run_last == tch_last_ns && now - tch_run_last <= gap ? tch_body : 0;
}
// The actor this Link touched in the last second (0 none), whether by a climb, and its current unbroken contact's
// start (0 when this Link does not touch it now: the 1 s hold alone).
uint64_t en_touch_raw(uint64_t now, uint64_t *run_ns, int *climb) {
    if (!tch_raw || now - tch_last_ns >= SEC) return 0;
    uint64_t gap = (uint64_t)frame_step_now_us() * 2500;
    if (gap < 40000000ull) gap = 40000000ull;
    if (run_ns) *run_ns = tch_run_last == tch_last_ns && now - tch_run_last <= gap ? tch_run_ns : 0;
    if (climb) *climb = tch_climb;
    return tch_raw;
}
// (the record, once a second in both games: a rider's place in its platform's body k frame, for check.py "riders")
static void rider_say(Cpu *c, En *e, uint64_t plat, int k, Enid pid, int copy) {
    uint64_t b[64];
    int n = plat ? bodies_cached(c, plat, b, 64) : 0;
    float bp[3], br[9], ep[3], lp[3];
    if (k < 0 || k >= n || !body_pose(b[k], bp, br) || !coop_rd(e->actor + COOP_ACTOR_POS, ep, 12)) return;
    float d[3] = {ep[0] - bp[0], ep[1] - bp[1], ep[2] - bp[2]};
    for (int j = 0; j < 3; j++) lp[j] = br[0 * 3 + j] * d[0] + br[1 * 3 + j] * d[1] + br[2 * 3 + j] * d[2];
    // (the copy: where its last put left it on the deck it was drawn on, taken in rider_copy before this frame's put;
    // read here, after the put, it would be this frame's place against last frame's deck)
    if (copy && e->cp_have) memcpy(lp, e->cp_lp, 12);
    float ap[3], ar[9], bl[3] = {0, 0, 0};   // (and the body's place in its platform's own root frame: the same body in both games, or not)
    if (coop_rd(plat + COOP_ACTOR_POS, ap, 12) && coop_rd(plat + COOP_ACTOR_ROT, ar, 36)) {
        float e2[3] = {bp[0] - ap[0], bp[1] - ap[1], bp[2] - ap[2]};
        for (int j = 0; j < 3; j++) bl[j] = ar[0 * 3 + j] * e2[0] + ar[1 * 3 + j] * e2[1] + ar[2 * 3 + j] * e2[2];
    }
    // (and the body's turn against its platform's root, as its up and forward axes in the root's frame: in the fort run
    // build/talus-on6 the lookouts' copies stood a steady 1.5 m forward of their owners in the Talus's frame, the
    // Talus's root and yaw matched, the place on the deck matched: a deck pitched about 13 degrees would give that at
    // their 6.7 m above it [guess, which this line tests])
    float bu[3] = {0, 0, 0}, bf[3] = {0, 0, 0};
    if (coop_rd(plat + COOP_ACTOR_ROT, ar, 36))
        for (int j = 0; j < 3; j++) {
            bu[j] = ar[0 * 3 + j] * br[0 * 3 + 1] + ar[1 * 3 + j] * br[1 * 3 + 1] + ar[2 * 3 + j] * br[2 * 3 + 1];
            bf[j] = ar[0 * 3 + j] * br[0 * 3 + 2] + ar[1 * 3 + j] * br[1 * 3 + 2] + ar[2 * 3 + j] * br[2 * 3 + 2];
        }
    rt_log("coop: en: rider: %s %016llx (%s) on %016llx body %d at %.3f %.3f %.3f in its frame; the body at %.2f %.2f %.2f in the platform's, its up %.3f %.3f %.3f, forward %.3f %.3f %.3f", e->name, (unsigned long long)e->id.a, copy ? "copy" : "run here", (unsigned long long)pid.a, k, lp[0], lp[1], lp[2], bl[0], bl[1], bl[2], bu[0], bu[1], bu[2], bf[0], bf[1], bf[2]);
}
// (on since its fifth repro at the fort Talus passed, 2026-11-20: riders within 0.03 m over 99 to 102 seconds; the
// first failed in the seconds after an owner change.)
// ---- Two enemies that touch are not each other's deck ----------------------------------------------------------------
// support_of takes the contact with the most upright normal, by its size alone (the normal's sign is not read: the
// game's own node that walks the same contact list, main+0x26dc5ec, reads no normal; its test main+0x26dc9b0 is an
// angle to the contacted actor's place [read]). So an enemy touching another one above it took that one as its deck. In
// the survey's cave run (build/gate6, Zombie_Boss) a Moth Gibdo and an Electric Chuchu stood 0.3 m apart, both run by
// A, and each was stated on the other's body 0; in B each copy was put on the other's body as that body stood, carried
// a frame ahead by its motion (deck_now), so each put moved the other's deck: the two swung 3.6 m apart and back every
// frame for 20 frames (B's frames 5278 to 5298, its log's "rider: ... is put on body 0 of its platform"), the stutter
// over 1.5x of both copies. A deck is under its rider: the rider's root (its feet) not below its deck's root; and two
// enemies are never each other's: in the game that runs the rider (rider_owner) and in the copy's (rider_copy, where
// the two may be run by different games).
// The enemy a rider stands on, by id (0 none): the game that runs it, the support it holds (rider_owner); a copy here,
// its owner's newest state, if it came within 0.5 s. For coop_enemy.c own_pass, "A rider goes with its platform", at
// phase 0 under the enemy lock, the same thread and lock as the writers of sup_* (rider_owner) and st[] (pass 1).
int en_rider_platform(const En *p, Enid *pid) {
    EnCell *pm = p->actor ? en_cell_of(p->actor) : NULL;
    int st = pm ? atomic_load_explicit(&pm->state, memory_order_relaxed) : -1;
    if (st == EM_OWNED) {
        if (!p->sup_actor || en_now() - p->sup_ns > RIDE_HOLD_NS) return 0;
        *pid = p->sup_id;
        return 1;
    }
    if (st != EM_COPY || !p->snap_w || en_now() - p->st_new_ns > RIDE_HOLD_NS + 200000000ull) return 0;   // (its owner silent: no support kept)
    const EnState *x = &p->st[(p->snap_w - 1) % EN_SNAP_N];
    if (!x->sup_on) return 0;
    *pid = x->sup_id;
    return 1;
}
// (does enemy p stand on enemy e? The game that runs p: the support it holds; a copy of p here: its newest state)
static int stands_on(const En *p, const En *e) {
    EnCell *pm = p->actor ? en_cell_of(p->actor) : NULL;
    int st = pm ? atomic_load_explicit(&pm->state, memory_order_relaxed) : -1;
    if (st == EM_OWNED) return p->sup_actor && p->sup_actor == e->actor && en_now() - p->sup_ns <= RIDE_HOLD_NS;
    if (st != EM_COPY || !p->snap_w) return 0;
    const EnState *x = &p->st[(p->snap_w - 1) % EN_SNAP_N];
    return x->sup_on && enid_eq(x->sup_id, e->id);
}
static void rider_owner(Cpu *c, En *e, EnState *s, uint32_t frame) {
    {   // (not while it is in a ragdoll or lifted: it is off its deck then, its place its bones', and its support goes at
        // once, as research R48 recipe 1 says; in the fort Talus repro of 2026-11-20 a lookout knocked into a full
        // ragdoll was still stated on its deck)
        uint64_t rg = coop_rd_ptr(en_comps(e->actor) + 0x3e8);
        int32_t rs = 0;
        if ((rg && coop_rd(rg + 0x20, &rs, 4) && rs) || s->rag || (s->lift & 0x80 && (s->lift & 0x7f))) { s->sup_on = 0, e->sup_actor = 0; return; }
    }
    if ((frame + (uint32_t)e->cell) % 3 == 0) {
        uint64_t body = 0, A = support_of(c, e->actor, &body, 0);
        int k = -1;
        if (A) {
            uint64_t b[64];
            int n = bodies_cached(c, A, b, 64);
            for (int i = 0; i < n && k < 0; i++) if (b[i] == body) k = i;
        }
        EnCell *pm = A ? en_cell_of(A) : NULL;
        int16_t pe = pm ? atomic_load(&pm->en) : (int16_t)-1;
        float ey[3], ay[3];
        int under = k >= 0 && pe >= 0 && coop_rd(e->actor + COOP_ACTOR_POS, ey, 12) && coop_rd(A + COOP_ACTOR_POS, ay, 12) && ey[1] >= ay[1];
        int found = k >= 0 && k < 128 && pe >= 0 && en_tab[pe].used;
        if (found && under && !stands_on(&en_tab[pe], e)) e->sup_actor = A, e->sup_k = (int8_t)k, e->sup_id = en_tab[pe].id, e->sup_ns = en_now();
        else if (found && A == e->sup_actor) e->sup_actor = 0;   // (its deck no more: above it, or standing on it)
    }
    s->sup_on = 0;
    if (!e->sup_actor || en_now() - e->sup_ns > RIDE_HOLD_NS) { e->sup_actor = 0; return; }
    uint64_t b[64];
    int n = bodies_cached(c, e->sup_actor, b, 64);
    float bp[3], br[9], ep[3], er[9];
    if (e->sup_k >= n || !body_pose(b[e->sup_k], bp, br) || !coop_rd(e->actor + COOP_ACTOR_POS, ep, 12) || !coop_rd(e->actor + COOP_ACTOR_ROT, er, 36)) return;
    float d[3] = {ep[0] - bp[0], ep[1] - bp[1], ep[2] - bp[2]}, lr[9];
    for (int j = 0; j < 3; j++) s->sp[j] = br[0 * 3 + j] * d[0] + br[1 * 3 + j] * d[1] + br[2 * 3 + j] * d[2];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) lr[i * 3 + j] = br[0 * 3 + i] * er[0 * 3 + j] + br[1 * 3 + i] * er[1 * 3 + j] + br[2 * 3 + i] * er[2 * 3 + j];
    en_quat_of_rot(lr, s->sq);
    s->sup_id = e->sup_id, s->sup_k = e->sup_k, s->sup_on = 1;
}
// (the copy's game, pass 2) the copy's place on its own platform's body, 0 not
static int rider_copy(Cpu *c, En *e, const EnState *a, const EnState *b, double t, float pos[3], float quat[4]) {
    const EnState *x = a ? a : b;
    if (!x || !x->sup_on || x->sup_k < 0 || x->rag) return 0;   // (a ragdoll's place is its bones', coop_enemy_pose.c)
    for (int k = 0; k < 4; k++) if (!isfinite(x->sq[k]) || (k < 3 && (!isfinite(x->sp[k]) || fabsf(x->sp[k]) > 100.f))) return 0;   // (another game's numbers)
    float lp[3], lq[4];
    if (a && b && b->sup_on && enid_eq(a->sup_id, b->sup_id) && a->sup_k == b->sup_k) {
        for (int k = 0; k < 3; k++) lp[k] = a->sp[k] + (b->sp[k] - a->sp[k]) * (float)t;
        quat_slerp(a->sq, b->sq, (float)t, lq);
    } else memcpy(lp, x->sp, 12), memcpy(lq, x->sq, 16);
    uint64_t A = 0;
    int pi = -1;
    for (int i = 0; i < EN_N && !A; i++) if (en_tab[i].used && en_tab[i].cell >= 0 && enid_eq(en_tab[i].id, x->sup_id)) A = en_tab[i].actor, pi = i;
    uint64_t bl[64];
    int n = A ? bodies_cached(c, A, bl, 64) : 0, why = !A ? 1 : x->sup_k >= n ? 2 : 0;
    if (!why && stands_on(&en_tab[pi], e)) why = 5;   // (each on the other: "Two enemies that touch are not each other's deck")
    float bp[3], br[9], lr[9], w[9], at[3], np[3], nr[9];
    if (!why && !deck_now(bl[x->sup_k], bp, br, np, nr)) why = 3;
    if (!why) {   // (the measure, for the record line: the copy where last frame's put left it, on the deck as last drawn)
        float ep[3];
        e->cp_have = 0;
        if (e->cp_actor == A && e->cp_k == x->sup_k && coop_rd(e->actor + COOP_ACTOR_POS, ep, 12)) {
            float d[3] = {ep[0] - np[0], ep[1] - np[1], ep[2] - np[2]};
            for (int j = 0; j < 3; j++) e->cp_lp[j] = nr[0 * 3 + j] * d[0] + nr[1 * 3 + j] * d[1] + nr[2 * 3 + j] * d[2];
            e->cp_have = 1;
        }
    }
    if (!why) {
        en_rot_of_quat(lq, lr);
        for (int i = 0; i < 3; i++) {
            at[i] = bp[i] + br[i * 3 + 0] * lp[0] + br[i * 3 + 1] * lp[1] + br[i * 3 + 2] * lp[2];
            for (int j = 0; j < 3; j++) w[i * 3 + j] = br[i * 3 + 0] * lr[0 * 3 + j] + br[i * 3 + 1] * lr[1 * 3 + j] + br[i * 3 + 2] * lr[2 * 3 + j];
        }
        float dd = (at[0] - pos[0]) * (at[0] - pos[0]) + (at[1] - pos[1]) * (at[1] - pos[1]) + (at[2] - pos[2]) * (at[2] - pos[2]);
        if (!(dd <= 20.f * 20.f)) why = 4;
    }
    if (why) {
        e->cp_actor = 0, e->cp_have = 0;
        if (!e->said_ride++) rt_log("coop: en: rider: the copy %s %016llx is put by the world: %s", e->name, (unsigned long long)e->id.a,
                                    why == 1 ? "its platform has no actor here" : why == 2 ? "its platform's body is not here" : why == 3 ? "its platform's body has no pose" : why == 5 ? "its platform is stated on it" : "its platform's body is over 20 m from its place");
        return 0;
    }
    memcpy(pos, at, 12), en_quat_of_rot(w, quat);
    e->cp_actor = A, e->cp_k = x->sup_k;   // (the record line: where the copy stands on it)
    if (!e->said_ride++) rt_log("coop: en: rider: the copy %s %016llx is put on body %d of its platform %016llx, at %.2f %.2f %.2f in its frame", e->name, (unsigned long long)e->id.a, (int)x->sup_k, (unsigned long long)x->sup_id.a, lp[0], lp[1], lp[2]);
    return 1;
}
// (the boards of a fort Talus, coop_players.c fix_report and fix_receive) the frame they are fixed in: the Talus's
// RigidBody_Fort, to which both boards' Fixed constraints bind them (research R48 0.1). Its controller entity
// Golem_Fort_Body lists ten tracked units with Fort last (R48 0.1, read in the data), and the body list here
// (coop_life.c all_bodies, 26 bodies for a fort Talus, built from the same data in both games) has it as body 10
// [seen: every lookout's support was body 10, about 2.9 m above the Talus's root, in both games of the fort repros of
// 2026-11-20, while the kinematic body nearest each board, as first written, was body 1 for one board and body 5 for
// the other, limb bodies; guess: that body 10 is RigidBody_Fort, the body the lookouts stand on].
// Read from the bodies cached here (each game, either role: coop_enemy_fort_bodies); 0: none (the actor's frame).
#define FORT_DECK 10
void coop_enemy_fort_bodies(Cpu *c, uint64_t talus);
int coop_enemy_deck_frame(uint64_t talus, const float near[3], float p[3], float r[9]) {
    (void)near;
    uint64_t b[64];
    int n = bodies_cached(NULL, talus, b, 64), ok = n > FORT_DECK && body_type(b[FORT_DECK]) == 1 && body_pose(b[FORT_DECK], p, r);
    static _Atomic int said;
    if (n && atomic_fetch_add(&said, 1) < 4)
        rt_log("coop: en: rider: the deck of %llx is its body %d of %d: %s", (unsigned long long)talus, FORT_DECK, n,
               ok ? "kinematic, used" : n <= FORT_DECK ? "too few bodies, not used" : "not kinematic or no pose, not used");
    return ok ? 1 : 0;
}
void coop_enemy_fort_bodies(Cpu *c, uint64_t talus) { uint64_t bb[64]; bodies_cached(c, talus, bb, 64); }
int coop_enemy_body_type(uint64_t body) { return body ? body_type(body) : -1; }   // (coop_players.c, a held board)
// (the copy's game, a board held: its deck as drawn this frame, pe re, and as drawn last frame, pn rn: deck_now) 1 found
int coop_enemy_deck_frame_now(uint64_t talus, float pe[3], float re[9], float pn[3], float rn[9]) {
    uint64_t b[64];
    int n = bodies_cached(NULL, talus, b, 64);
    return n > FORT_DECK && body_type(b[FORT_DECK]) == 1 && deck_now(b[FORT_DECK], pe, re, pn, rn);
}   // (either role: its boards' frame)
// ---- A take-over throws no one (PLAN.md "A Link flung off the fort Talus at a take-over", design (b); research R76) ---
// A copy is put each frame, and its calc's own warp block (main+0x426c60, after its animation and ragdoll drive) warps
// its tracked bodies; the new owner's slot 50 then drives them by velocity, (next - curr) / dt (main+0x25fd6c ->
// main+0x40e490, R57 0.3), from the copy's last pose to its own bone pose. In the Talus play that first step crossed the
// difference between the stream's LargeDamageEnd and the new owner's Turn, its brain restarted at the take-over, and
// threw the Link standing on it at 156 m/s. So on the new owner's first own frame, and on each frame of its first 2 s in
// which slot 0's clip changes (a restart's cut), the game's own warp mark main+0x2962ee0(Ctl) is set at the entry of
// main+0x257310, which slot 50 calls at main+0x245654 after the calc and before the model push: it sets Ctl+0x188 bits 0
// and 1 and the ragdoll's or the controller's warp mark, nothing else; slot 50 then skips the tracking (bit 0) and
// main+0x269b88 teleports each tracked body to its bone's world matrix of this frame with zero velocity (main+0x2a61c4,
// WarpMode 0, which every rigid body unit of the 306 Enemy packs has) [read, R76]. The frame warped carries no rider
// (a teleport moves nothing with it), and a dynamic body in its sets is put in place, at velocity 0, for that frame [read,
// R76]. Not read: whether actor+0x5ad bit 1 skips main+0x257310 on a first own frame (the line below says each warp
// that was made). Not while this game's Link stands on or climbs the enemy (below). (TW_NS above, with the touch scan
// that logs those frames)
static _Atomic uint64_t tw_until;   // (when no cell has a watch left: the hook returns at once then)
void en_take_warp_arm(EnCell *m) {   // (armed with the warp off too: the frames after a take-over are logged for the flip)
    uint64_t t = plat_now_ns();
    m->tw_left = 1, m->tw_first = 1, m->tw_clip = 0, m->tw_t0_ns = t, m->tw_frame0 = coop_sess_frame_no();
    atomic_store(&tw_until, t + TW_NS + SEC);
}
static uint32_t clip_hash(const char *s) {
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return h ? h : 1;
}
// (the entry of main+0x257310, x0 the actor, every actor's model phase: coop_spawn.c)
void en_take_warp_hook(Cpu *c) {
    uint64_t t = plat_now_ns();
    if (t > atomic_load_explicit(&tw_until, memory_order_relaxed)) return;
    uint64_t actor = c->x[0];
    EnCell *m = actor > 1 ? en_cell_of(actor) : NULL;
    if (!m || !m->tw_left) return;
    if (atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED || t - m->tw_t0_ns >= TW_NS) { m->tw_left = 0; return; }   // (its own 2 s, whatever other cells armed since: the review of c83f5203)
    char cmd[EN_SLOT_N][40];
    float clk[EN_SLOT_N];
    int ns = en_read_anim(actor, cmd, clk);
    uint32_t h = ns ? clip_hash(cmd[0]) : 0;
    int first = m->tw_first, cut = !first && h && m->tw_clip && h != m->tw_clip;
    unsigned since = coop_sess_frame_no() - (uint32_t)m->tw_frame0;
    if (h) m->tw_clip = h;
    m->tw_first = 0;
    if (t - m->tw_t0_ns >= TW_NS) m->tw_left = 0;
    if (!first && !cut) return;
    // (not while this game's Link stands on or climbs it: the warp teleports the tracked bodies and carries no rider, so
    // a Link on the deck would be left where the deck was, the fling's shape again; the lead's review of 77816a86. The
    // take-over's clip start puts the new owner's first own pose at its old owner's, so the step left to the velocity
    // drive is small [guess: not measured since the clip start])
    {
        int en_touched_here(const En *e);   // coop_enemy.c
        int16_t ei = atomic_load(&m->en);
        if (ei >= 0 && en_tab[ei].used && en_touched_here(&en_tab[ei])) {
            static _Atomic int said_t;
            if (atomic_fetch_add(&said_t, 1) < 60) rt_log("coop: en: take: %llx's warp skipped: this game's Link stands on or climbs it (%s, frame %u after its take-over)", (unsigned long long)actor, first ? "its first own frame" : "its clip changed", since);
            return;
        }
    }
    uint64_t ctl = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x50) + 0x20), mb = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
    if (!ctl) return;
    if (mb && body_type(mb) == 0) {   // ("A static body at a take-over")
        static _Atomic int said_s;
        char nm[48];
        if (atomic_fetch_add(&said_s, 1) < 60) rt_log("coop: en: take: %s %llx's warp skipped: its main body is static (%s, frame %u after its take-over, slot 0 %s)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, first ? "its first own frame" : "its clip changed", since, ns ? cmd[0] : "-");
        return;
    }
    // (with v0 to v7: the hooked main+0x257310, run after this, takes its step in s0 [read: 0x257344, fmov s12, s0], and
    // a guest call keeps x0 to x30 alone; PLAN.md A11. Of the 230 hooked functions 15 take a float so, and this is the one
    // hook of the enemy files that calls the game first and then lets the function run)
    uint64_t x[31], sp = c->sp, pc = c->pc;
    __uint128_t v[8];
    memcpy(x, c->x, sizeof x), memcpy(v, c->v, sizeof v);
    coop_guest_call(c, MOD_MAIN_BASE + 0x2962ee0, ctl, 0, 0, 0);
    memcpy(c->x, x, sizeof x), memcpy(c->v, v, sizeof v), c->sp = sp, c->pc = pc;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 120)
        rt_log("coop: en: take: %llx's tracked bodies teleported to its own pose, %s, frame %u after its take-over (slot 0 %s)",
               (unsigned long long)actor, first ? "its first own frame" : "its clip changed", since, ns ? cmd[0] : "-");
}

// ---- The old owner's ease (cause D; PLAN.md "The take-over resumes the owner's step") ---------------------------------
// A copy shows its owner of about 80 ms before (its lag). So when another game takes an enemy over, this game, which
// ran it, goes from its own place to the stream's, its new owner's of 80 ms before: back by 80 ms of motion, and held
// while the new owner's first states come. The Molduga taken over mid-leap stepped back 1.7 m at 21 m/s and held 3
// frames (build/mold-act, 318.235; check.py's stutter 4.78x). The new owner's simulation stays the truth; here, in the
// old owner's game alone and as drawn only, the copy keeps its last own place's offset from the stream's first place
// and lets it go over HO_EASE_FRAMES, so it slows instead of stepping back. On by default,
// over the copy's own delay, 6 frames (it was 12 while off by default): night-moves' Lynel, Sandworm (Molduga) and Toby
// (Aerocuda) stepped back 1.30, 1.48 and 1.85 m in one frame onto their new owners' starts, as one game must when the
// new owner starts where it drew its copy; eased, the gap goes 0.22 to 0.31 m a frame (the lead's decision, 2026-11-26).
#define HO_EASE_FRAMES 6
static void qmul(const float a[4], const float b[4], float o[4]) {   // x, y, z, w
    o[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    o[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    o[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    o[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
}
// tele: the owner's state is a teleport or warp (show_teleport bit 1); the copy then goes there at once, as its owner's
// enemy did, and any ease armed or under way is dropped.
static void ho_ease(uint64_t actor, EnCell *m, float pos[3], float quat[4], int tele) {
    uint32_t f = coop_sess_frame_no();
    if (tele && (m->ho_arm || m->ho_on)) {
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: ease: %llx: its owner's state is a teleport, put there, not eased", (unsigned long long)actor);
        m->ho_arm = 0, m->ho_on = 0, m->ev_ease = 0;
        return;
    }
    if (m->ho_arm) {
        m->ho_arm = 0, m->ho_on = 0;
        float p0[3], r0[9], q0[4], qi[4] = {-quat[0], -quat[1], -quat[2], quat[3]};
        m->ev_ease = 0;
        if (coop_rd(actor + COOP_ACTOR_POS, p0, 12) && coop_rd(actor + COOP_ACTOR_ROT, r0, 36)) {
            en_quat_of_rot(r0, q0);
            for (int k = 0; k < 3; k++) m->ho_dp[k] = p0[k] - pos[k];
            qmul(q0, qi, m->ho_dq);   // (its last own turn = ho_dq times the stream's first)
            if (m->ho_dq[3] < 0) for (int k = 0; k < 4; k++) m->ho_dq[k] = -m->ho_dq[k];
            float d = sqrtf(m->ho_dp[0] * m->ho_dp[0] + m->ho_dp[1] * m->ho_dp[1] + m->ho_dp[2] * m->ho_dp[2]);
            if (d < 30.f) m->ho_on = 1, m->ho_frame = f;
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: ease: %llx taken over by another game: its last own place %.2f m from the stream's first, %s", (unsigned long long)actor, d, m->ho_on ? "eased" : "too far, not eased");
        }
    }
    if (!m->ho_on) return;
    uint32_t k = f - m->ho_frame;
    if (k >= HO_EASE_FRAMES) { m->ho_on = 0; return; }
    float w = 1.0f - (float)k / HO_EASE_FRAMES, dq[4], qo[4];
    for (int j = 0; j < 3; j++) pos[j] += m->ho_dp[j] * w;
    for (int j = 0; j < 3; j++) dq[j] = m->ho_dq[j] * w;
    dq[3] = 1.0f - w + m->ho_dq[3] * w;   // (identity to the offset, normalised: a short turn)
    float n = sqrtf(dq[0] * dq[0] + dq[1] * dq[1] + dq[2] * dq[2] + dq[3] * dq[3]);
    if (n > 1e-6f) for (int j = 0; j < 4; j++) dq[j] /= n;
    qmul(dq, quat, qo);
    memcpy(quat, qo, 16);
}

// A placed enemy's new actor, in its first pre-calc (its cell new, EM_NEW), when another game runs its placement's
// entry: put at that entry's place and turn at its owner's T before its first calc and draw. The game made it at its own
// placement and drew that frame there, and phase 0 binds it as a copy only on the next: a Lynel copy stood 1.12 m off
// its moving owner for that frame (build/kack-refuse2), a Chuchu 1.03 m above its owner's stated place (net-builder's
// build/chu-act). The places are made in phase 0 under en_lock (nc_publish) and read here without it, by a seqlock: the
// pre-calc runs while phase 0 may hold the lock, and a try of the lock lost the put (the lead's review of 35c84507).
// An entry is put only as cell_resolve would bind it: this life (id.b), no live actor of it bound already, the same
// name, its owner's newest state under 1 s old. The put is the teleport put() makes (main+0x45ce70, read: with no
// physics component or no body record it writes only the actor's two transforms; with them, the body's own setter).
#define NC_N 128
static uint32_t nb_n;   // (pass 1's reads of entries whose actor has not appeared, and their time, for the once-a-second line)
static uint64_t nb_ns;
typedef struct { uint64_t a; uint32_t b; char name[48]; float pos[3], quat[4]; } NcPlace;
static NcPlace nc_tab[NC_N];
static int nc_n;
static _Atomic uint32_t nc_seq;   // (odd while written)
static void nc_publish(const int64_t *T, const int *have_t, uint64_t me) {   // (phase 0, under en_lock, after the clocks)
    atomic_fetch_add_explicit(&nc_seq, 1, memory_order_acq_rel);
    int n = 0;
    for (int i = 0; i < EN_N && n < NC_N; i++) {
        const En *e = &en_tab[i];
        if (!e->used || !e->owner || e->owner == me || e->life != EN_LIVE || !e->snap_w || e->id.b == EN_RT || e->id.b != en_life_no()) continue;
        if (e->cell >= 0 && en_alive(e->actor, e->gen)) continue;   // (a live actor of it bound already: a second one is the game's own)
        int id = en_peer_id(e->owner);
        if (id <= 0 || id > COOP_MAX_PLAYERS || !have_t[id]) continue;
        uint32_t cnt = e->snap_w < EN_SNAP_N ? e->snap_w : EN_SNAP_N;
        const EnState *nw = &e->st[(e->snap_w - 1) % EN_SNAP_N], *a = NULL, *b = NULL;
        if (T[id] - nw->s.ns > (int64_t)SEC) continue;   // (its owner's newest state over 1 s old: not known well enough)
        for (uint32_t k = 0; k < cnt; k++) {   // (newest first, as pass 2)
            const EnState *st = &e->st[(e->snap_w - 1 - k) % EN_SNAP_N];
            if (st->s.ns > T[id]) b = st; else { a = st; break; }
        }
        NcPlace *p = &nc_tab[n++];
        p->a = e->id.a, p->b = e->id.b;
        snprintf(p->name, sizeof p->name, "%s", e->name);
        if (a && b && b->s.ns > a->s.ns && b->s.ns - a->s.ns < (int64_t)(SEC / 2)) {
            float t = (float)((double)(T[id] - a->s.ns) / (double)(b->s.ns - a->s.ns));
            for (int k = 0; k < 3; k++) p->pos[k] = a->s.pos[k] + (b->s.pos[k] - a->s.pos[k]) * t;
            quat_slerp(a->s.quat, b->s.quat, t, p->quat);
        } else {
            const EnState *st = a ? a : b;
            memcpy(p->pos, st->s.pos, 12), memcpy(p->quat, st->s.quat, 16);
        }
    }
    nc_n = n;
    atomic_fetch_add_explicit(&nc_seq, 1, memory_order_acq_rel);
}
// (its place: 1 found, 0 none for it, -1 the table was being written: asked again next frame)
static int new_copy_place(uint64_t actor, float pos[3], float quat[4]) {
    uint64_t h = en_hash_of(actor);
    if (!h) return 0;
    char nm[48];
    coop_actor_name(actor, nm, sizeof nm);
    uint32_t s0 = atomic_load_explicit(&nc_seq, memory_order_acquire);
    if (s0 & 1) return -1;
    int found = 0, n = nc_n < NC_N ? nc_n : NC_N;
    for (int i = 0; i < n && !found; i++)
        if (nc_tab[i].a == h && !strncmp(nc_tab[i].name, nm, sizeof nm)) memcpy(pos, nc_tab[i].pos, 12), memcpy(quat, nc_tab[i].quat, 16), found = 1;
    atomic_thread_fence(memory_order_acquire);   // (the table's plain reads above stay before the second look at the sequence: a seqlock's reader)
    if (atomic_load_explicit(&nc_seq, memory_order_relaxed) != s0) return -1;
    return found;
}
static void put(Cpu *c, uint64_t actor, const float pos[3], const float quat[4]);
static void new_copy_put(Cpu *c, uint64_t actor, EnCell *m) {   // (en_copy_precalc: a new cell's pre-calcs until its put or no entry)
    if (m->new_put) return;
    float p[3], q[4], was[3] = {0, 0, 0};
    int r = new_copy_place(actor, p, q);
    if (r < 0) return;   // (asked again next frame)
    m->new_put = 1;
    if (!r) return;
    coop_rd(actor + COOP_ACTOR_POS, was, 12);
    put(c, actor, p, q);
    static _Atomic uint32_t said;
    if (atomic_fetch_add(&said, 1) < 60) {
        char nm[48];
        rt_log("coop: en: place: %s %llx new, another game's: put at its owner's place before its first calc, %.2f m from where the game made it",
               coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, sqrtf((p[0] - was[0]) * (p[0] - was[0]) + (p[1] - was[1]) * (p[1] - was[1]) + (p[2] - was[2]) * (p[2] - was[2])));
    }
}
static void put(Cpu *c, uint64_t actor, const float pos[3], const float quat[4]) {
    float r[9];
    en_rot_of_quat(quat, r);
    _Alignas(16) float m12[12] = { r[0], r[1], r[2], pos[0], r[3], r[4], r[5], pos[1], r[6], r[7], r[8], pos[2] };
    coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, actor, (uint64_t)(uintptr_t)m12, 0, 0);
    // The call moves the body. The actor's own place follows its body only while its move control runs, which the
    // switch turns away (two-game run: the bodies of the camp's copies were at the pose asked, their actors where
    // they had stood). So the actor's two transforms are written as the call writes them for an actor with no body.
    memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_POS), pos, 12), memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_ROT), r, 36);
    memcpy((void *)(uintptr_t)(actor + 0x2f0), pos, 12), memcpy((void *)(uintptr_t)(actor + 0x2fc), r, 36);
}

// A slot's clip nodes moved with its clock (PLAN.md step 6.2, a new owner's first seconds). Writing a slot's clock
// (ctx+0x68) does not move its events, which follow each clip node's own time (facts/enemies.md 5.3, measured): a copy
// started late and caught up by a written clock arms its attack late by that much, counted from its own start. In the
// step 6.2 runs that was a fresh copy that took its owner's clip at clock 28.5 and armed the clip's 14 to 21 window
// 0.47 s later (the moblin run's Moblin), and a copy that began a clip while its game stood and armed it 1.7 s after
// its owner had (west round 1), each a blow or an arming its owner never made. The node records [read: the cheap step
// main+0x348680]: the active nodes listed at [G+0xf8] (count +0, pointers +8; +0x10 and +0x18 when G+0x150 is not 0),
// each entry +0x18 bit 6 active, +0x1a the node's index, +0x1c its slot; the node a 0x44-byte record at [S+0x178]
// (count S+0x170), S the slot ([[G+0x20] + slot * 0x48]): +0 flags (bit 3 or 11: not stepped), +4 its time, +8 its
// time before the step, +0xc its speed, +0x14 its length, +0x20 the time it has played (held at +0x24, where +4 goes to
// +0x28). Each active node of the slot is moved by the clock's jump times its speed: +4, +8 and +0x20 together, as
// the step would have moved them. Not a node that is not stepped, nor one the move would put outside its length (a loop
// or an end the step handles its own way, not read here). Which time the nodes' own updates raise the events from is
// not read [guess: +8 to +4, the step's span].
// Back as well as on (the fifth survey's arming, read in its records): a clock written back left the nodes ahead of it.
// At a hand-over the old owner, now a copy, ran ahead of its new owner by the delay: the Moriblin_Middle's clock in game
// A went from 14.50 back to 11.87 at 82259.72 and A armed its swing at clock 25.36 to 27.86, its owner B at 28.37 to
// 31.37, 37 ms before its owner instead of 70 ms after; the Zombie Junior's copies did the same at 84103.5 (B, clock
// 50.09 against its owner's 55) and 84176.1 (A, 51.99). A looping clip whose owner wrapped its clock to 0 before the copy
// did had its clock written back across the whole clip and its node left at its end: the Golem Junior's copy in B ran
// its clip 4156ff05 through the window 40 to 50 with no arming, twice, after the wraps at 83241.5 and 83246.9, and armed
// again once a new play began it [read: the clocks and armings; that the node held at its end raised nothing is a
// guess]. Moved back, a node's time before the step and its time played are not taken below 0.
static int nodes_shift(uint64_t g, int slot, float jump, float clock) {
    uint8_t mode = 0;
    uint64_t lst = coop_rd_ptr(g + 0xf8);
    if (!lst || !coop_rd(g + 0x150, &mode, 1)) return 0;
    uint32_t n = 0;
    uint64_t arr = mode ? coop_rd_ptr(lst + 0x18) : coop_rd_ptr(lst + 8);
    if (!coop_rd(lst + (mode ? 0x10 : 0), &n, 4) || !arr || n > 256) return 0;
    uint64_t S = anim_slot(g, slot), nodes = S ? coop_rd_ptr(S + 0x178) : 0;
    uint32_t cnt = 0;
    if (!nodes || !coop_rd(S + 0x170, &cnt, 4)) return 0;
    int moved = 0;
    for (uint32_t k = 0; k < n; k++) {
        uint64_t e = coop_rd_ptr(arr + 8ull * k);
        uint16_t ef = 0;
        int16_t idx = -1;
        int8_t sl = -1;
        if (!e || !coop_rd(e + 0x18, &ef, 2) || !(ef & 0x40) || !coop_rd(e + 0x1a, &idx, 2) || idx < 0 || !coop_rd(e + 0x1c, &sl, 1) || sl != slot || (uint32_t)idx >= cnt) continue;
        uint64_t nd = nodes + (uint64_t)idx * 0x44;
        uint32_t nf = 0;
        float t = 0, tb = 0, sp = 0, len = 0, played = 0;
        if (isnan(jump) && coop_rd(nd, &nf, 4) && coop_rd(nd + 4, &t, 4) && coop_rd(nd + 0xc, &sp, 4) && coop_rd(nd + 0x14, &len, 4)) {   // (a node behind its clock by ND_PUT_U or more that this follow leaves: which test leaves it, PLAN.md O16)
            float dd = clock * sp - t;
            const char *why = (nf & 0x808) ? "not stepped" : !(sp > 0) || !isfinite(t) ? "no speed" : (nf & 2) ? NULL : len > 0 && t + dd >= len ? "past its length" : NULL;
            static _Atomic int said;
            if (why && isfinite(dd) && dd > 3.f * (sp > 0 ? sp : 1) && atomic_fetch_add(&said, 1) < 60)
                rt_log("coop: en: clip: a copy's slot %d after a play: a node %.1f behind its clock (%.1f, its time %.2f, speed %.2f, length %.2f, flags %x) is left: %s", slot, dd, clock, t, sp, len, nf, why);
        }
        if (!coop_rd(nd, &nf, 4) || (nf & 0x808) || !coop_rd(nd + 4, &t, 4) || !coop_rd(nd + 8, &tb, 4) || !coop_rd(nd + 0xc, &sp, 4) ||
            !coop_rd(nd + 0x14, &len, 4) || !coop_rd(nd + 0x20, &played, 4) || !(sp > 0) || !isfinite(t)) continue;
        float d = isnan(jump) ? clock * sp - t : jump * sp;   // (NAN: after a play, the node made at the update is put at the clock)
        if (isnan(jump) && (nf & 2) && len > 0 && fabsf(d) >= len) {   // (a looping node whose clock lapped, by its phase: a whole
            d = fmodf(d, len);                      // lap's d moved +8 and +0x20 a lap though +4 came back where it was; within
            if (d > len / 2) d -= len; else if (d < -len / 2) d += len;   // a lap, as before: the lead's review)
        }
        if (isnan(jump) && d < 3.f) continue;   // (already with its clock, or ahead: left alone)
        float nt = t + d;
        if ((nf & 2) && len > 0) nt = node_wrap(nt, len, 1);   // (a looping node wraps by whole lengths, as the step does: R53 1; the shift was dropped whole before)
        if (!(d > 0 || d < 0) || (len > 0 && nt >= len) || nt < 0) continue;
        float ntb = tb + d > 0 ? tb + d : 0, np = played + d > 0 ? played + d : 0;
        memcpy((void *)(uintptr_t)(nd + 4), &nt, 4), memcpy((void *)(uintptr_t)(nd + 8), &ntb, 4), memcpy((void *)(uintptr_t)(nd + 0x20), &np, 4);
        node_stated(nd);
        moved++;
    }
    return moved;
}
static void nodes_follow(uint64_t actor, EnCell *m, uint64_t g, int slot, float jump, float clock) {
    int moved = nodes_shift(g, slot, jump, clock);
    static _Atomic int said;   // (the first 6 of each copy, 400 in all: the first survey's 60 in all were used up by one copy)
    if (moved && m->node_said < 6 && atomic_fetch_add(&said, 1) < 400)
        m->node_said++, rt_log("coop: en: clip: the copy %llx's slot %d: %d clip node%s moved with its clock (%s, %+.1f to %.1f)", (unsigned long long)actor, slot, moved,
                               moved == 1 ? "" : "s", isnan(jump) ? "after a play" : "a written clock", isnan(jump) ? 0.0 : (double)jump, clock);
}

// (record, TOTK_COOP_DEBUG=1: a horse copy's slot 0 found empty at phase 0, after its calc, where the phase before found a
// command: what it read then and now. The ridden horse's copy had its slot 0 command emptied by its own calc in 90 % of
// its frames (build/survey-animals-r5-Animals_Horse; research animals/ridden-horse-slot.md). Only main+0xb00abc empties a
// slot's command, called by a slot's stop (main+0xb008e8), the slots' copy at an animation-set switch (main+0x2934d00)
// and a full reset (main+0x9dcc50) [read: research animals/quadruped-slot-reader.md]. The two suspects' fields: the
// Quadruped component's own driver (main+0x4be790: Q+0x20..0x2c, Q+0x74/0x78 its slots, Q+0xac, Q+0x220, its name at
// [Q+0x38]) and the set switch (G+0x60 the set object M: M+8 its count, M+0x18 its current; the component at comps+0xf8,
// +0x164 and +0x168), with [[comps+0x88]+0x18]'s four rider links. 40 onsets at most.)
static void slot_empty_say(uint64_t actor, Enid id, int cell) {
    typedef struct { uint64_t g, s0, m, m18, lk[4]; uint32_t q20, q24, q28, q2c, q68, q6c, q74, q78, qac, q220, f164, f168; char cmd[32], qn[24]; uint8_t have; } Snap;
    static Snap was[EN_MAP_N];
    static _Atomic int said;
    if (cell < 0 || cell >= EN_MAP_N) return;
    Snap n;
    memset(&n, 0, sizeof n);
    uint64_t comps = en_comps(actor), q = comps ? coop_rd_ptr(comps + 0x3e0) : 0, c88 = comps ? coop_rd_ptr(comps + 0x88) : 0, rl = c88 ? coop_rd_ptr(c88 + 0x18) : 0;
    uint64_t cf8 = comps ? coop_rd_ptr(comps + 0xf8) : 0;
    n.g = anim_g(actor), n.s0 = n.g ? anim_slot(n.g, 0) : 0, n.m = n.g ? coop_rd_ptr(n.g + 0x60) : 0, n.m18 = n.m ? coop_rd_ptr(n.m + 0x18) : 0;
    anim_cmd(n.s0, n.cmd, sizeof n.cmd);
    if (q) {
        coop_rd(q + 0x20, &n.q20, 4), coop_rd(q + 0x24, &n.q24, 4), coop_rd(q + 0x28, &n.q28, 4), coop_rd(q + 0x2c, &n.q2c, 4), coop_rd(q + 0x68, &n.q68, 4), coop_rd(q + 0x6c, &n.q6c, 4);
        coop_rd(q + 0x74, &n.q74, 4), coop_rd(q + 0x78, &n.q78, 4), coop_rd(q + 0xac, &n.qac, 4), coop_rd(q + 0x220, &n.q220, 4);
        uint64_t qp = coop_rd_ptr(q + 0x38);   // (a pointer to the name: main+0x1974e50 copies the string it points at)
        if (!qp || !coop_rd(qp, n.qn, sizeof n.qn - 1)) n.qn[0] = 0;
        for (char *k = n.qn; *k; k++) if (*k < 0x20 || *k >= 0x7f) { *k = 0; break; }
    }
    if (rl) for (int k = 0; k < 4; k++) n.lk[k] = coop_rd_ptr(rl + 0x10 + 0x38 * (uint64_t)k);
    if (cf8) coop_rd(cf8 + 0x164, &n.f164, 4), coop_rd(cf8 + 0x168, &n.f168, 4);
    n.have = 1;
    Snap *w = &was[cell];
    if (w->have && w->cmd[0] && !n.cmd[0] && atomic_fetch_add(&said, 1) < 40) {
        for (int k = 0; k < 2; k++) {
            const Snap *x = k ? &n : w;
            rt_log("coop: en: slot empty: %016llx %llx %s: G %llx S0 %llx \"%s\"; G+0x60 %llx its +0x18 %llx; Q+0x20 %x +0x24 %x +0x28 %x +0x2c %x +0x68 %x +0x6c %x +0x74 %x +0x78 %x +0xac %x +0x220 %x name \"%s\"; rider links %llx %llx %llx %llx; comps+0xf8 +0x164 %x +0x168 %x",
                   (unsigned long long)id.a, (unsigned long long)actor, k ? "now" : "the phase before", (unsigned long long)x->g, (unsigned long long)x->s0, x->cmd,
                   (unsigned long long)x->m, (unsigned long long)x->m18, x->q20, x->q24, x->q28, x->q2c, x->q68, x->q6c, x->q74, x->q78, x->qac, x->q220, x->qn,
                   (unsigned long long)x->lk[0], (unsigned long long)x->lk[1], (unsigned long long)x->lk[2], (unsigned long long)x->lk[3], x->f164, x->f168);
        }
    }
    *w = n;
}
// ---- A horse copy's slot 0 through its model phase -------------------------------------------------------------------
// The actor's model phase (main+0x245030) calls FittingModelToSlope, main+0x2a1ba4(S = [comps+0x248]), at 0x246978
// (research enemy/gaps/R72-slope-fit.md). In its shared tail (L_70002a2110), on an actor with a horse component
// (comps+0x2d0) whose character controller cc = [[comps+0x50]+0x20] has +0x188 bit 10 (+0x189 bit 2) set, block
// L_70002a22d0 zeroes the fit's pitch and roll (S+0x54, S+0x58) and its state (S+0x1d0 to S+0x20f, S+0x254), stops
// slot 0 (main+0xb008e8(G, 0) at 0x2a2318, G = [[[comps+0x40]+0x18]+0x18]), resets the horse's event words
// (main+0x1bdb6e0([comps+0x3e0])), marks G's slots (main+0xcfb604(G, 1)), and goes on to the matrix rebuild
// main+0x2a36c0(S) as the path without the bit does [read: lifted f_70002a1ba4]. The bit is set on a copy [R72: held at
// the push]. So on every horse copy the stop emptied slot 0 in each model phase, after slots_apply had played its
// owner's command before the calc (build/horse-slot1, a record of the callers of main+0xb00abc, the only writer of a
// slot's command "", made for that run (68e49f0b0) and taken out again: every horse copy's slot 0 emptied from
// main+0xb00990 <- 0x2a231c <- 0x24697c; research animals/ridden-horse-slot.md); its clip played in 0 to 25 % of its
// ridden frames against its owner's 100 %.
// The stop alone is skipped: on a horse copy whose owner states a slot-0 command, the fit runs with the bit as it is,
// and the entry hook of main+0xb008e8 refuses the one call from 0x2a2318 inside it, for that copy's G and slot 0
// (en_horse_stop_hook). The rest of the block runs. (4befc4252 ran the whole fit with the bit cleared instead: slot 0
// kept its command, but the block's zeroing was skipped too, so the copy's own slope fit tilted its model by its own
// eased pitch, and its seated rider, about 2 m above the pivot, swung up to 1.6 m a frame against its horse: in
// build/horse-carry2 game B, p3524's offset from its horse went 0.32, 0.83, 0.44, 0.20, -0.02, -1.44 m along x in six
// frames while the horse moved 0.2 m a frame, and its owner's held 0.22 m; the rider's tilt from upright read 37 to
// 40 degrees on the two jump frames there and 10 to 21 on the others, its owner's 11 to 20 [seen]; that the tilt is the
// fit's is [inferred] from the block it skipped.)
static _Atomic uint32_t n_horse_mp, n_horse_stop, n_horse_noread;   // (noread: a horse copy with its owner's command whose generation read failed or was not its cell's, or whose G read failed: its stop ran)
static __thread uint64_t horse_fit_g;   // (inside a horse copy's fit: the G whose slot-0 stop from 0x2a2318 is refused)
static int horse_noread(uint64_t actor, const char *what) {   // (counted and said: the old empty slot 0 comes back for that frame)
    uint32_t k = atomic_fetch_add_explicit(&n_horse_noread, 1, memory_order_relaxed);
    if (k < 4 || k % 600 == 0) rt_log("coop: en: horse: the copy %llx's fit runs its slot-0 stop: %s did not read as its cell's (%u so far)", (unsigned long long)actor, what, k + 1);
    return 0;
}
int en_horse_model_hook(Cpu *c) {
    if (horse_fit_g) return 0;
    uint64_t actor = c->x[0] > 0x10000 ? coop_rd_ptr(c->x[0] + 0x18) : 0;
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    uint32_t gen = 0;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY || !m->show_nslot || !m->show_slot[0].cmd) return 0;
    uint64_t comps = en_comps(actor);
    if (!comps || !coop_rd_ptr(comps + 0x2d0)) return 0;   // (a horse, by the function's own test)
    if (!coop_rd(actor + 0x10, &gen, 4) || gen != atomic_load_explicit(&m->gen, memory_order_relaxed)) return horse_noread(actor, "its generation");
    uint64_t a1 = coop_rd_ptr(comps + 0x40), a2 = a1 > 0x10000 ? coop_rd_ptr(a1 + 0x18) : 0, g = a2 > 0x10000 ? coop_rd_ptr(a2 + 0x18) : 0;
    if (g <= 0x10000) return horse_noread(actor, "its animation player G");
    horse_fit_g = g, c->pc = MOD_MAIN_BASE + 0x2a1ba4;
    rt_dispatch(c);
    horse_fit_g = 0;
    uint32_t k = atomic_fetch_add_explicit(&n_horse_mp, 1, memory_order_relaxed);
    if (k % 3600 == 0) rt_log("coop: en: horse: %u horse copies' model phases run with their slot-0 stop refused, %u stops refused; %u not taken for a failed read", k + 1, atomic_load(&n_horse_stop), atomic_load(&n_horse_noread));
    return 1;
}
// main+0xb008e8's entry: inside a horse copy's fit (above), the slot-0 stop of block L_70002a22d0 (its return address
// 0x2a231c, x0 the copy's G, w1 0) is not run. Its answer is not read there. Every other call runs.
int en_horse_stop_hook(Cpu *c) {
    if (!horse_fit_g || c->x[30] != MOD_MAIN_BASE + 0x2a231c || c->x[0] != horse_fit_g || (uint32_t)c->x[1] != 0) return 0;
    uint32_t k = atomic_fetch_add_explicit(&n_horse_stop, 1, memory_order_relaxed);
    if (k == 0) rt_log("coop: en: horse: a horse copy's slot-0 stop in its fit (main+0xb008e8 from 0x2a2318, G %llx) is refused, so its slot 0 keeps its owner's command", (unsigned long long)c->x[0]);
    return 1;
}
// (slot 0's path through the catch-up below, for the frame record's "ct" (coop_check.c): what held or jumped a copy's
// clip in a frame, against its AS_update count there)
enum { CT_NONE = 0, CT_BAND, CT_WRITE, CT_CUT, CT_BEHIND, CT_HOLD, CT_PLAYED, CT_NOCTX };
// The stated slots on this game's actor (S 7.3). Before its calc, so a command asked now shows this frame.
// A play's nodes in a copy whose own AS stood (moves-r2 Golem_Fort_D and Golem_D, the step2-refusals worktree's
// build/moves-r2). A play's clip nodes are made at the slot's next AS update, and the 3 frames of node_due put them at
// the clock then. A copy whose own game stands (a menu: A's scripted pause, 105 frames with G+0xd8 unmoved) makes no
// update, while slots_apply goes on writing its clock to its owner's; its node was made at the first update after, at
// its start, the window long gone, and drew its clip that far behind its clock for the rest of the command. The Fort
// Talus's copy in A played RepairArm_R at 89384.0 in such a stand: from the resume at 89385.68 its node stood 50.0
// units behind (the motion line: 61 paired, none within half a unit), its body's bones 2.3 to 3.0 m off its owner's
// and its attached left arm 2.4 to 3.6 m, until RepairArm_L began at 89388.4; B's copy, after B's stand, 10 units
// behind through Run. In Golem_D the play was the game's own, A's AI's as owner just before its stand made it a copy
// (Turn at clock 0.0 from 88988.0): no node_due at all, and its node stood 11.5 units behind for 26 s of Turn. So the
// window is also counted in AS updates (NODE_UPDATES after the count at the play), and opened at a copy's first update
// after a gap of AS_GAP_FRAMES or more with none that its own game's world stood through, whoever played what its
// slots hold. Its follow runs only once the
// count has moved past the mark: before that the slot holds only the nodes it had (the old command's, which a follow
// would drag to the new clock for the whole stand), and the gap is measured only against a count this copy period read.
// A looping node whose clock lapped is moved by its phase against the clock, not by whole laps (nodes_shift). A non-looping node the clock
// has passed the length of in the stand is not moved: it plays from its start until its owner's next command.
#define NODE_UPDATES 3
#define AS_GAP_FRAMES 6
#define SLOT0_EMPTY_STATES 2   // (an owner's slot 0 stated empty in this many of its states running is stopped on its copy, slots_apply)
#define SLOT0_GAP_FRAMES 30    // (0.5 s without the test starts its run afresh: a calc that skips frames (LOD, ev_perf) still counts; the lead's read)
static _Atomic uint32_t n_s0_stopped, n_s0_refused;   // (copies' slot 0 stopped as their owner's was empty; stops that did not take)
static void s0_clear(EnCell *m) { m->s0_sns = 0, m->s0_frame = m->s0_try = m->s0_done = 0, m->s0_n = 0; }   // ("An owner's empty slot 0": a run starts afresh)
// (sns: the owner's stamp of the shown state the slots are from, 0 none: a take-over's start)
typedef struct { uint32_t pcmd, key; uint16_t cseq; uint8_t pfr; float sclk[EN_SLOT_N]; } C0Carry;   // (slot 0's carry as the shown slots were taken: "A command of a frame"; and each slot's stated clock, show_ndc, for the fall test)
static _Atomic uint32_t n_c0_carry, n_c0_play, n_c0_fail;   // (carries seen, played, plays that did not take)
static void slots_apply(Cpu *c, uint64_t actor, EnCell *m, const EnSlot *want, int nwant, int hold, int64_t sns, uint32_t frame, const C0Carry *c0) {
    uint64_t g = anim_g(actor);
    int n = anim_count(g);
    memset(m->rate_cmd, 0, sizeof m->rate_cmd);
    uint64_t d8w = 0;
    int have_d8 = g && coop_rd(g + 0xd8, &d8w, 8);
    uint32_t d8 = (uint32_t)d8w;
    if (have_d8 && atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY) {
        // (a gap only against a count read in this copy period, slots_apply having run on the cell the frame before:
        // its first call after a stretch as owner, or after none at all, only takes the count, which may be in a stand)
        // (and only a gap this game's world stood through, AS_GAP_FRAMES of its frames or more with coop_sess_run_no
        // unmoved: a copy calc'd each frame whose AS update the game skips for long, its world running, reopened the
        // window at every update and dragged a fading node of a slot not stated to the new clock; the lead's review)
        uint32_t run = coop_sess_run_no();
        if (!m->sa_frame || frame - m->sa_frame > 1) m->as_d8 = d8, m->as_frame = frame, m->as_run = run;
        else if (d8 != m->as_d8) {
            uint32_t gap = frame - m->as_frame, ran = run - m->as_run;
            if (gap >= AS_GAP_FRAMES && (ran >= gap ? 0 : gap - ran) >= AS_GAP_FRAMES)   // (the first update after a stand: the nodes it made)
                for (int k = 0; k < EN_SLOT_N; k++) m->node_d8[k] = d8 - 1, m->node_d8_on |= (uint8_t)(1u << k);
            m->as_d8 = d8, m->as_frame = frame, m->as_run = run;
        }
        m->sa_frame = frame;
    }
    for (int i = 0; i < n && i < nwant; i++) {
        const EnSlot *o = &want[i];
        uint64_t s = anim_slot(g, i);
        // A command of a frame (the lead's item, 2026-11-27): the Stalnox's owner went from one command to the next
        // through 6203d5e4 for a single frame, and its copy's slot 0 ran the old command straight into the new one, in 8
        // of owner A's 20 such frames in build/giantbone-replay3 and 2 of 22 in giantbone-asb2 (scratchpad mid_cmd.py).
        // Two ways lose it: the copy's read of its owner's states is latest-only, a state a pass finds overwritten by the
        // next never kept (replay3's copy took 53 of the 61 states a second its owner sent, a state lost in every one
        // of its 232 seconds), and pass 2 shows the newest state at or before T, one of two states between two of T's
        // steps never shown (asb2's two misses came in seconds with no state lost). So the owner carries a command that
        // lasted EN_PCMD_FR frames or fewer in its states for EN_PCMD_KEEP frames after it ended (EnState pcmd0, with
        // its slot-0 changes counted, cseq0), and a copy whose slot 0 last took the change before it plays it for this
        // frame first, the new command at the next: as its owner did, a frame later. Keyed on the changes this slot took,
        // not on the state picked, so a carry seen again is never played twice. Not under hold, in a hand-over's window,
        // at a take-over's start or at a Quadruped event's frame, nor at the first frame of a copy period (its count is
        // taken then), nor past three changes. Only on a copy (EM_COPY) and from pass 2's state (c0, taken with the
        // shown slots under their sequence): never at a take-over's start (c0 NULL), whose actor is this game's from
        // that frame. Its count starts afresh at a change of owner or epoch (another owner's count). A play that does not
        // take does not hold the real command back (slot_try left clear). Counted.
        static __thread EnSlot inj;
        if (i == 0 && c0 && atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY) {
            uint16_t cs = c0->cseq;
            if (frame - m->c0_frame > 1 || c0->key != m->c0_key) m->c0_ok = 0;   // (a copy period's first call, one after a stand, or another owner's or epoch's count: taken only)
            m->c0_frame = frame, m->c0_key = c0->key;
            int ahead = (int16_t)(cs - m->c0_seen);
            if (m->c0_ok && ahead > 1 && c0->pcmd && c0->pfr) atomic_fetch_add_explicit(&n_c0_carry, 1, memory_order_relaxed);
            char now_cmd[40];
            anim_cmd(s, now_cmd, sizeof now_cmd);
            if (m->c0_ok && ahead > 1 && ahead <= 3 && c0->pcmd && c0->pfr && o->cmd && c0->pcmd != o->cmd
                && fnv_str(now_cmd) != c0->pcmd && name_of(c0->pcmd) && !hold && !m->give_on && !m->take_slots && m->qev_frame != frame) {
                inj = *o, inj.cmd = c0->pcmd;
                for (int j = 0; j < EN_CTRL_N; j++) inj.c[j].clock = 0;
                o = &inj;
                uint32_t q = atomic_fetch_add_explicit(&n_c0_play, 1, memory_order_relaxed) + 1;
                if (q <= 40 || !(q % 200))
                    rt_log("coop: en: clip: the copy %llx's slot 0: its owner's %s of %u frame(s), never taken here (its change %u, this slot's last %u), played for a frame before %s (%u played, %u carries seen, %u plays not taken)",
                           (unsigned long long)actor, name_of(c0->pcmd), c0->pfr, (unsigned)(uint16_t)(cs - 1), (unsigned)m->c0_seen, name_of(want[0].cmd) ? name_of(want[0].cmd) : "?", q, atomic_load(&n_c0_carry), atomic_load(&n_c0_fail));
            }
            m->c0_seen = cs, m->c0_ok = 1;
        }
        if (i == 0) {
            // An owner's empty slot 0 (the checks builder's overrun list, build/night-moves; move-tour-findings.md "A copy's
            // clip past its owner's empty slot 0"): an enemy owner's own slot 0 can hold no command for 2 to 3 s between
            // two AI commands (Lizalfos_PopUp's Run, none 3 s, AttackTail), its body still meanwhile (its bones 0.005 m in
            // 3 s), while the copy, whose slot 0 was never emptied here, ran its clip on in place until the owner's next
            // command (bones 0.2 to 1.5 m a second). Who empties the owner's is not read (only main+0xb00abc writes a
            // slot's command "": research animals/quadruped-slot-reader.md 00). So the copy's slot 0 is stopped by the
            // stop slots 1 and up use below, once SLOT0_EMPTY_STATES of its owner's states running, as shown (by their
            // owner's stamps, not this game's frames), stated it empty: a command changing through an empty moment is not
            // taken. Only on a copy (EM_COPY: a take-over's start runs this on its new owner), only enemies (a horse's slot
            // 0 is the animal builder's), not under hold. A run starts afresh when slot 0 is stated full, at a hold, when
            // SLOT0_GAP_FRAMES passed without this test (its calc skipped long, owned, no slots), and at a release. A stop that did not
            // take is asked again 12 frames on (its own wait: a play's is slot_try); one that took is not asked again
            // while the slot reads the command it stopped (its fade). (A review of the first version, the lead's, 2026-11-26.)
            // Seen in the tester's play of 2026-11-30 (build/play-20261130-six): one stop in each game, an Electric Chuchu's
            // Wait, taken at once, none asked again.
            int cp = atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY;
            if (!cp || !s || o->cmd || hold || !sns || (m->s0_frame && frame - m->s0_frame > SLOT0_GAP_FRAMES)) s0_clear(m);
            if (cp && s && !o->cmd && !hold && sns) {
                m->s0_frame = frame ? frame : 1;
                if (sns != m->s0_sns) m->s0_sns = sns, m->s0_n = (uint8_t)(m->s0_n < 255 ? m->s0_n + 1 : 255);
                char cmd[40], an[48] = "";
                anim_cmd(s, cmd, sizeof cmd);
                uint32_t ch = cmd[0] ? fnv_str(cmd) : 0;
                if (ch != m->s0_done) m->s0_done = 0;   // (another command since the stop that took: asked again)
                int due = ch && !m->s0_done && m->s0_n >= SLOT0_EMPTY_STATES && (!m->s0_try || frame - m->s0_try >= 12);
                if (due) coop_actor_name(actor, an, sizeof an);
                if (due && !strncmp(an, "Enemy_", 6)) {
                    __uint128_t v0 = c->v[0];
                    float blend = 1.f;
                    uint32_t bits;
                    memcpy(&bits, &blend, 4);
                    c->v[0] = bits;
                    uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + 0x2934934, g, 0, 1, 0);
                    c->v[0] = v0;
                    if (r & 1) m->s0_done = ch, m->s0_try = 0;
                    else m->s0_try = frame ? frame : 1;
                    atomic_fetch_add_explicit(r & 1 ? &n_s0_stopped : &n_s0_refused, 1, memory_order_relaxed);
                    static _Atomic int said;
                    if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: clip: the copy %llx (%s, state %d)'s slot 0: its owner's empty in %u states, %s stopped here (answered %llu; %u stopped, %u not taken so far)", (unsigned long long)actor, an, (int)atomic_load_explicit(&m->state, memory_order_relaxed), m->s0_n, cmd, (unsigned long long)(r & 1), atomic_load(&n_s0_stopped), atomic_load(&n_s0_refused));
                }
                continue;
            }
        }
        if (s && !o->cmd && i > 0 && !hold) {
            // A slot its owner emptied is emptied here too (PLAN.md step 6.2, the surveys' Zonau_Golem runs): an AI node
            // removes a partial slot, and a copy runs no AI, so the clip in it played on. The constructs' eye material
            // (slot 4) read Mat_EyeOff on a copy to clock 1166 while its owner's slot had been empty since its first
            // second, and it stayed so in the game that then took the enemy over. The game's slot removal
            // main+0x2934934(s0 blend, x0 the animation player G, w1 the slot, w2 1), as the AI's node calls it
            // (main+0x24dfb84, blend 1.0) [read in Ghidra: it ends in main+0x0b008e8, which ends the slot's clip and
            // answers 1 when it did]. Only slots 1 and up (slot 0 always plays the body's command), only once the owner
            // stated it empty in two shown states running (a command changing through an empty frame is not taken),
            // and, when the removal did not take, asked again 12 frames on at the soonest.
            char cmd[40];
            anim_cmd(s, cmd, sizeof cmd);
            int twice = m->was_cmd[i] == 0;
            m->was_cmd[i] = 0;
            if (cmd[0] && twice && frame - m->slot_try[i] >= 12) {
                __uint128_t v0 = c->v[0];
                float blend = 1.f;
                uint32_t bits;
                memcpy(&bits, &blend, 4);
                c->v[0] = bits;
                uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + 0x2934934, g, (uint64_t)i, 1, 0);
                c->v[0] = v0;
                if (!(r & 1)) m->slot_try[i] = frame;   // (as a play: only one that did not take waits)
                static _Atomic int said;
                if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: clip: the copy %llx's slot %d: its owner's is empty, %s removed here (answered %llu)", (unsigned long long)actor, i, cmd, (unsigned long long)(r & 1));
            }
            continue;
        }
        if (!s || !o->cmd) continue;
        m->rate_cmd[i] = o->cmd, m->rate_own[i] = o->rate;   // (what slots_release puts back when this game takes it over)
        {   // (a rate the ahead-bend below cut to 0 is not left in the slot by a frame that skips its write: a play not
            // taken yet or no clip context would keep the clip stopped; the stated rate is put back first, and the bend,
            // when it applies, writes its own after; a review, 2026-11-17)
            float now = -1;
            if (o->rate > 0 && coop_rd(s + 0xd0, &now, 4) && now == 0) memcpy((void *)(uintptr_t)(s + 0xd0), &o->rate, 4);
        }
        char cmd[40];
        anim_cmd(s, cmd, sizeof cmd);
        int played = 0;
        // A new play of the command the slot already has (PLAN.md step 6.2, the fifth survey's Talus): the owner's clock
        // falling more than 6 units (0.2 s) under the same command, which a clip's own run never does (a controller's
        // clock runs on to 1e6, facts/enemies.md 5.2: a Lynel's Move_Normal read 189.5). The Talus's slam ran three
        // times under one command, its owner's clock 0 to 158.5 each time; the copy armed the first pass and none of
        // the next two, in both such runs, while every first pass armed. With the same command no play was asked: its
        // clock was written back and its clip nodes, which a written clock does not move back (nodes_follow), stayed at
        // the clip's end, so its AtCollision events never came again. So the play is asked again, as a new play of the
        // same name (the request's ignore_same 0), and taken as any play: the clock put at the owner's, the nodes after
        // it. [guess: the owner's AI asked a new play there; what it asked was not read. A replay of a slot whose owner
        // only cross-faded to another controller of the same command at a lower clock would restart a clip the owner's
        // did not; not seen.] Not under hold, nor at the first state a copy takes (was_cmd 0: a take-over's or a new
        // copy's).
        float owc = o->cur < EN_CTRL_N ? o->c[o->cur].clock : 0, owas = m->was_clk[i];
        // A stall run on (the lead's item, 2026-11-27): the fall is its owner's stated clock against the one it stated
        // before (show_ndc, the state's own clock before pass 2 runs it on to T), not the shown clock, which pass 2 runs on
        // at the rate past the newest state when none comes after T. In build/giantbone-c0carry1 owner A's states for
        // ThrowLiftedObject went 24.35 and, 355 ms later, 26.85; B's copy ran its shown clock on to 37.0 meanwhile, and the
        // next state's 29.3 read as a fall of 7.7: a new play, and the trigger pass fired Throw_front,
        // Giant_Bone_BoneUniversal_Medium and Vo_PreSmall (their start at or under 29) a second time (B at 6143.64); the
        // same in giantbone-replay2 at 216124.48, all six keys. A play its owner's AI made again falls in what it states
        // (149.5 to 0.0, 89 to 0, 172 to 0). Not the stamp: pass 2's "played it again between two states" shows the later
        // state's clock under the earlier's stamp. A take-over's start (c0 NULL) has no stated clocks: the shown ones.
        float sc = c0 ? c0->sclk[i] : owc, swas = c0 ? m->was_sclk[i] : owas;
        // (and a fall of any size over a unit to a play's first two frames, in what its owner stated: its AI played it again
        // before 6 units had run (whatever controller: one that starts at its first frames is a play from the start [guess: a cross-fade by phase starts elsewhere]). A Middle's SmallDamage, at 1.77 when a second blow played it from 0 again, stood on the copy
        // at 2.45 for three frames and went on from there: build/pose58d/Bokoblin, 14760.36, PLAN.md E40)
        int again = !hold && cmd[0] && fnv_str(cmd) == o->cmd && m->was_cmd[i] == o->cmd && (sc < swas - 6.f || (c0 && sc <= 1.f && sc < swas - 1.f));
        int again_start = again && sc <= AS_FROM_START;   // (this fall to its play's start: copy_as_make's "played again unseen", as_nplay below)
        // The first state after a hand-over (the lead's decision of 2026-11-25): a copy that this game ran until the
        // change has no owner's clock before it to see a fall against, so a new owner that started the command again
        // from 0 read as one the copy was ahead of by its lag, and the catch-up bent the copy's rate to 0 until the new
        // owner's clock passed its own. Insect_H effb34b6 in the survey's build/beh-e1b-two-hand: game A parked it (the
        // reduced body, no AS_update) at clock 2.658 of 0bd501c0 and offered it; B took it and its AI played the command
        // from 0, and A's copy stood at 2.658 for 14 frames ("bent behind", rate 0) before it moved at 0.2 to 0.6 a frame.
        // So in the first state of each slot within GIVE_FRAMES of the change, the same command with the owner's clock
        // under this actor's own by GIVE_FALL (its clip stood at the change, as its new owner's copy then showed exactly
        // that clock) or by 6 units (it moved: the new owner trails it by up to twice the delay, 4 units at 30 a second,
        // the fall above) is a new play, asked as that one is. Not past the window, so the lag test elsewhere is as it was.
        #define GIVE_FRAMES 30
        #define GIVE_FALL 1.f
        if (!again && !hold && m->give_on && !m->was_cmd[i] && frame - m->give_frame < GIVE_FRAMES && cmd[0] && fnv_str(cmd) == o->cmd) {
            int gc = 0;
            uint64_t gx = anim_ctx(s, &gc);
            float mine = 0;
            if (gx && coop_rd(gx + 0x68, &mine, 4) && isfinite(mine) && owc < mine - (m->give_still ? GIVE_FALL : 6.f)) {
                again = 1, owas = mine;
                static _Atomic uint32_t n_give;
                uint32_t k = atomic_fetch_add(&n_give, 1) + 1;
                if (k <= 40 || !(k % 200))
                    rt_log("coop: en: clip: the copy %llx's slot %d: its new owner plays %s from %.1f, under this game's own %.1f at the hand-over (its clip %s then): played again here (%u so far)",
                           (unsigned long long)actor, i, cmd, owc, mine, m->give_still ? "stood" : "moved", k);
            }
        }
        // (and a fall of more than GIVE_FALL after the owner's stated clock stood STOOD_NS under one command: a clip that
        // stood, its own game's LOD having parked it, cannot be cross-fading to a lower clock, so its owner's AI played it
        // again. Insect_H effb34b6 again: its new owner B parked it too, its stated Wait standing at 2.66 from 100809.5
        // to 100811.47, then B's AI played Wait from 0; the fall of 2.66, under 6, read as a copy ahead, and A's copy
        // stood at 2.658 for 14 frames as the catch-up waited at rate 0. A crossfade of a moving clip keeps the 6 above)
        #define STOOD_NS 250000000ull
        uint64_t wns = en_now();
        if (!again && !hold && cmd[0] && fnv_str(cmd) == o->cmd && m->was_cmd[i] == o->cmd && m->was_moved_ns[i] && wns - m->was_moved_ns[i] >= STOOD_NS
            && owc < owas - GIVE_FALL) {
            again = 1;
            static _Atomic uint32_t n_stood;
            uint32_t k = atomic_fetch_add(&n_stood, 1) + 1;
            if (k <= 40 || !(k % 200))
                rt_log("coop: en: clip: the copy %llx's slot %d: its owner's %s stood at %.1f for %.2f s and now plays from %.1f: played again here (%u so far)",
                       (unsigned long long)actor, i, cmd, owas, (double)(wns - m->was_moved_ns[i]) / 1e9, owc, k);
        }
        if (m->was_cmd[i] != o->cmd || fabsf(owc - m->was_clk[i]) > 1e-3 || !m->was_moved_ns[i]) m->was_moved_ns[i] = wns;
        if (m->give_on && frame - m->give_frame >= GIVE_FRAMES) m->give_on = 0;
        m->was_cmd[i] = o->cmd, m->was_clk[i] = owc, m->was_sclk[i] = sc;
        if (again) {
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: clip: the copy %llx's slot %d: its owner played %s again (its clock %.1f, was %.1f; shown %.1f, was %.1f): played again here", (unsigned long long)actor, i, cmd, sc, swas, owc, owas);   // (its stated clocks, the fall test's; the shown ones, the hand-over's and the stood clip's)
        }
        if (again || fnv_str(cmd) != o->cmd || !cmd[0]) {
            // A command this actor did not take the last time is asked again 5 times a second at most. Only a play that
            // did not take starts that wait: a command that follows another within 200 ms (Turn, then Attack) plays at
            // once. When every play was limited, such a copy started its attack 12 frames late, and the clock jump
            // that caught it up does not move the clip's events, so it armed that much late (facts/enemies.md 5.3).
            const char *nm = name_of(o->cmd);
            if (!nm || frame - m->slot_try[i] < 12) continue;
            // (slot 0 of a copy given a Quadruped event in this frame (gear_write): its component starts that event's
            // command in the calc that follows, from 0, as its owner's did. A play here as well started it twice, and the
            // step between was held: in the fifth wolf run the copies' reaction commands (Notice, EscapeTurn, Listen,
            // Move_Escape) held or jumped in 34 of 1115 steps against their owners' 3, build/survey-animals-w5)
            if (!i && m->qev_frame == frame) continue;
            static __thread _Alignas(16) uint8_t req[0x60];
            uint64_t np = (uint64_t)(uintptr_t)nm;
            uint32_t slot = (uint32_t)i;
            float m1 = -1.f;
            memset(req, 0, sizeof req);
            memcpy(req, &actor, 8), memcpy(req + 8, &np, 8), memcpy(req + 0x10, &slot, 4), memcpy(req + 0x14, &o->rate, 4);
            memcpy(req + 0x18, &m1, 4), memcpy(req + 0x1c, &m1, 4);
            uint64_t pr = coop_guest_call(c, MOD_MAIN_BASE + FN_PLAY, (uint64_t)(uintptr_t)req, 0, 0, 0);
            atomic_fetch_add_explicit(&m->n_play, 1, memory_order_relaxed);
            played = 1;
            if (i < 4) {   // (for the XLink users' AS[i] record: its frame is the old clip's until the next update, coop_enemy_fx.c copy_as_make)
                uint64_t d8 = 0;
                coop_rd(g + 0xd8, &d8, 8);
                m->as_play_d8 = d8, m->as_play_at = frame, m->as_stale |= (uint8_t)(1u << i);
                // (a step back on its XLink users is let through when its owner's own was told, ENM_ASBACK
                // (coop_enemy_fx.c "An owner's AS slot frame stepping back"), not on this clock's fall: a Hinox's
                // walk and run cross-fades fell under one command with no step back in its owner's game)
            }
            anim_cmd(s, cmd, sizeof cmd);   // (the play changes the slot's command at once: facts/enemies.md 5.1)
            m->nd_cmd[i] = 0;   // (nodes_meet: its puts are counted by the play, not the command: a command played again and again, an Evermean's WaitTremble, had used its four up, build/run2-1130/Treant_D b327bc0d)
            // (a play that took, for copy_as_make's "played again unseen": on a change of command, or the same command
            // again after its owner's clock fell to its play's start (again_start, at or under AS_FROM_START). Not the
            // other plays of the same command again above: a fall that ends far from the start (a cross-fade's: the
            // Stalnox's ThrowLiftedObject 146.3 to 126.0, build/giantbone-asb2 B at 2761), a hand-over's first state, a
            // clip that stood; their step back is its owner's word's to give (ENM_ASBACK), or none. A fall to the start
            // is its owner's AI playing it anew: the Stalnox's ThrowLiftedObject 149.5 to 0.0 there at 2727, its owner
            // naming its record again with no step back, so no word, and the copy's step back to 0 was held at the old
            // throw's last frame, none of the new throw's six keys on the copy. The lead's reviews of 59b81278d and of
            // build/giantbone-asb2)
            if (i < 4 && (!again || again_start) && fnv_str(cmd) == o->cmd) m->as_nplay[i]++;
            if (fnv_str(cmd) != o->cmd) {
                m->slot_try[i] = frame;
                if (o == &inj) m->slot_try[i] = 0, atomic_fetch_add_explicit(&n_c0_fail, 1, memory_order_relaxed);   // (a carry's play: the real command not held back, "A command of a frame")
                // (a play that did not take, with what the call answered and what the slot then holds: a wolf's copy
                // stood in Wait at clock 0 while its owner played Roar, BattleTurn and Hit_BackStep, asked again every
                // 12 frames, build/survey-animals-w2, 2026-11-23; with TOTK_COOP_DEBUG=1, 80 lines at most)
                static _Atomic int said;
                if (coop_debug() && atomic_fetch_add(&said, 1) < 80)
                    rt_log("coop: en: play: the copy %llx's slot %d: %s asked at rate %.2f, the call answered %llu, the slot holds %s", (unsigned long long)actor, i, nm,
                           o->rate, (unsigned long long)pr, cmd[0] ? cmd : "-");
            }
        }
        int cur = 0;
        uint64_t ctx = anim_ctx(s, &cur);
        if (!i) m->ct_path = CT_NOCTX, m->ct_e = 0, m->ct_frame = frame;
        if (!ctx || o->cur >= EN_CTRL_N) continue;
        float local = 0, rate = o->rate * (o->pace ? (o->pace - 1) / 254.f : 1.f), wantc = o->c[o->cur].clock;   // (the rate its owner's game plays it at: pass 2 above)
        coop_rd(ctx + 0x68, &local, 4);
        // Its owner's slow motion (trate; the attacker's and the struck one's after a blow): the copy's slot plays at the rate
        // its owner's does, in the step its own calc will make (en_abs_rate, its game's own slow), and the band it may stand
        // ahead in shrinks with it. The band alone let it stand half a unit ahead all through, ten frames of a clip slowed
        // to a tenth: a Junior's copy armed 0.03 s before its owner, 0.12 s before the moment it shows, and five copies' clips
        // ran 0.4 to 0.8 units past their owners' ends (build/run1b-1130/Bokoblin, 33538 to 33544, PLAN.md E40).
        float slow = o->trate && o->trate < 250 ? (o->trate - 1) / 254.f : 1.f, own = slow < 1 ? en_abs_rate(actor) : 1.f;
        if (!(own > 0.01f)) own = 0.01f; else if (own > 1) own = 1;
        if (slow < 1) rate *= slow < own ? slow / own : 1.f;
        int stated = 0;   // (its owner stated this slot's nodes)
        for (int j = 0; j < m->show_ndn && j < EN_ND_N; j++) stated |= m->show_nd[j].slot == i;
        int due_u = 0;   // (the window in AS updates: a play's or a gap's, from the update after its mark)
        if (have_d8 && (m->node_d8_on >> i & 1)) {
            uint32_t u = d8 - m->node_d8[i];
            if (u >= NODE_UPDATES) m->node_d8_on &= (uint8_t)~(1u << i);
            else due_u = u >= 1;
        }
        if (((int32_t)(m->node_due[i] - frame) > 0 || due_u) && !played) nodes_follow(actor, m, g, i, NAN, local);   // (the play's nodes, made at the update since)
        // A far enemy whose owner's clock stands (stated under a tenth of its rate): its game leaves it to the cheap step, which
        // moves the clip's nodes, what is drawn, for an actor on its own screen, and the clock not; with the clock the copy's
        // nodes stood too, its rate written 0, and a Moblin 97 m off stood frozen on one screen while it moved on the other (build/
        // run1b-1130/Treant_D, fe54aa2cba892542: A's copy's bones the same at 33780, 33781 and 33782, and moving again once no game ran it).
        // Beyond every Link's reach the clip runs at the stated rate in each game's own cheap step, its phase its own
        // (stated once a second it could not be followed); the clock alone is kept the owner's.
        int ei = atomic_load_explicit(&m->en, memory_order_relaxed);
        if (m->clip_far && !played && !hold && o->pace && o->pace < 26 && o->rate > 0 && ei >= 0 && ei < EN_N && !en_kind_animal(en_tab[ei].kind)) {
            if (fabsf(wantc - local) > 1.5f) {
                memcpy((void *)(uintptr_t)(ctx + 0x68), &wantc, 4);
                __atomic_fetch_or((uint32_t *)(uintptr_t)(ctx + 0xa0), 0x400u, __ATOMIC_SEQ_CST);
            }
            memcpy((void *)(uintptr_t)(s + 0xd0), &o->rate, 4);
            m->nd_off[i] = 0;
            static _Atomic uint32_t n_far;
            uint32_t nf = atomic_fetch_add_explicit(&n_far, 1, memory_order_relaxed) + 1;
            if (nf == 1 || !(nf % 20000)) rt_log("coop: en: clip: far: the copy %llx's slot %d left to this game's own cheap step at rate %.2f, its owner's clock standing (%u frames so far)", (unsigned long long)actor, i, o->rate, nf);
            continue;
        }
        float band = 0.5f * slow, e = wantc - (local + 0.5f * rate * own);   // (the calc that follows advances the clock by half a 30th per 60th of a second)
        if (stated && !hold) nodes_meet(actor, m, g, i, o->cmd, wantc, rate * own, slow);   // (compared, for the motion line; put at its owner's when they stand off)
        else m->nd_off[i] = 0;
        if (!i) m->ct_e = e, m->ct_path = played ? CT_PLAYED : hold ? CT_HOLD : e > 1.5f || e < -3.f ? CT_WRITE : e < -band && rate > 0 ? CT_CUT : e > 0.5f || e < -band ? CT_BEHIND : CT_BAND;
        if (hold) {   // no state after T: place and clip stand together
            __atomic_fetch_or((uint32_t *)(uintptr_t)(ctx + 0xa0), 0x400u, __ATOMIC_SEQ_CST);
            continue;
        }
        // (written at 1.5 units behind, 3 ahead: a copy whose game's pause mask holds its animation (gate C, clip_drive)
        // steps its clip on only some frames, and a catch-up of at most 10 % cannot make up a frame with no step; it fell
        // behind to the write and again, a sawtooth up to 3 units deep: in the sixth survey's west run the copies in A of
        // three Juniors run by B stood at their clock on every second or third frame, 31 to 50 of 61 a second, and were
        // written every 0.2 to 0.3 s, their phase p95 0.101 to 0.106 s. Replayed from their records with the write at 1.5
        // units it comes to 0.044 to 0.047 s, with about twice the writes, each at most half as deep, the nodes moved with
        // each [read: the records; the replay is the scratch script catchup.py, at 3 units within 15 % of the measured])
        if (played || e > 1.5f || e < -3.f) {
            memcpy((void *)(uintptr_t)(ctx + 0x68), &wantc, 4);
            __atomic_fetch_or((uint32_t *)(uintptr_t)(ctx + 0xa0), 0x400u, __ATOMIC_SEQ_CST);
            if (!played) atomic_fetch_add_explicit(&m->n_hard, 1, memory_order_relaxed);
            // (its clip nodes with it: at once for a jump of the clip in hand, and for 3 frames after a play, whose
            // nodes the next update makes; back as well as on: nodes_shift)
            if (played) {
                m->node_due[i] = frame + 3;
                if (have_d8) m->node_d8[i] = d8, m->node_d8_on |= (uint8_t)(1u << i);   // (and from the update it makes, however late)
            }
            else if (wantc != local) nodes_follow(actor, m, g, i, wantc - local, wantc);
        } else if (e < -band && rate > 0) {
            // Ahead of its owner: the next calc's step (half a 30th times the rate per 60th of a second) is cut so the
            // clock lands at the edge of the half-unit band, never run backwards. So when the owner's clip stands (the
            // game's hit-stop of about 0.1 s after another player's blow), the copy's stands with it; bent by 10 % at
            // most, it ran on and armed its swing 43 ms before its owner (step 3's third gate run, research R34 4). That
            // a slot rate of 0 holds the clip for that calc is assumed from this file's use of +0xd0 as the clock's
            // step, not measured.
            float r2 = rate + 2.f * (e + band) / own;
            rate = r2 > 0 ? r2 : 0;
            atomic_fetch_add_explicit(&m->n_soft, 1, memory_order_relaxed);
        } else if (slow < 1 && e > band && rate > 0) {   // (behind in a slow motion: caught up in it, no faster than the clip's own rate, as a tenth of a tenth would not)
            float r2 = rate + 2.f * (e - band) / own, most = o->rate * (o->pace ? (o->pace - 1) / 254.f : 1.f);
            rate = r2 < most ? r2 : most > rate ? most : rate;
            atomic_fetch_add_explicit(&m->n_soft, 1, memory_order_relaxed);
        } else if (e > 0.5f || e < -0.5f) {   // (behind: caught up by 10 % at most)
            float k = e / 30.f;
            rate *= 1.f + (k > 0.1f ? 0.1f : k < -0.1f ? -0.1f : k);
            atomic_fetch_add_explicit(&m->n_soft, 1, memory_order_relaxed);
        }
        if (!i && o->n) {   // (its controllers' weights and its fade against its owner's: compared, not written)
            uint64_t x = coop_rd_ptr(s + 0x50);
            for (int j = 0; x && j < EN_CTRL_N; j++) {
                uint64_t cj = coop_rd_ptr(x + 0x28 + 8ull * j);
                float w = 0;
                if (!cj || !(o->c[j].clock != 0 || o->c[j].weight != 0)) continue;   // (a controller its owner's slot has: a missing one is stated 0)
                if (coop_rd(cj + 0x6c, &w, 4) && isfinite(w) && fabsf(w - o->c[j].weight) > m->w_err_max) m->w_err_max = fabsf(w - o->c[j].weight);
            }
            float f = -1;
            if (m->show_fd >= 0 && coop_rd(s + 0x180, &f, 4) && isfinite(f) && fabsf(f - m->show_fd) > m->fd_err_max) m->fd_err_max = fabsf(f - m->show_fd);
        }
        memcpy((void *)(uintptr_t)(s + 0xd0), &rate, 4);
    }
}

// The slot rates a copy's catch-up left, put back when this game's actor stops being a copy (PLAN.md step 4a item 9).
// slots_apply writes its bent rate into the slot (S+0xd0) and leaves it there: cut to 0 while the owner's clip stands
// (its game in a menu: its states still come, at one clock), up to 10 % off while it catches up. Only a play that takes
// writes S+0xd0 again (facts/enemies.md 5.1), and a play of the command the slot already has, asked with ignore_same as
// the game's modules ask it, does nothing (that the AI's run node asks so is a guess: its Run did not restart). So a
// copy taken over at a pause ran its Run clip at rate 0 until its AI changed command: in the tester's replay
// (build/play5) three Bokoblins in B moved at 7.6 to 7.8 m/s for 2.1 to 2.9 s with their clock standing, each with no
// held frame and 18 to 20 rates bent in the second before the take; the fourth, whose last copy frames were held (the
// held path puts the stated rate back first), played on at 30 units a second.
// Each slot that still plays the command slots_apply last stated gets that command's stated rate; a slot at exactly 0
// with any other command, or whose owner stated 0, gets 1.0, the rate the game's modules play at. The no-advance flag the held path sets
// (ctx+0xa0 bit 10) is used up by the update of the frame it was set in (facts/enemies.md 5.2), so nothing is left of
// it here.
static void slots_release(uint64_t actor, EnCell *m) {
    uint64_t g = anim_g(actor);
    int n = anim_count(g);
    for (int i = 0; i < n && i < EN_SLOT_N; i++) {
        uint64_t s = anim_slot(g, i);
        float now = -1, back = -1;
        char cmd[40];
        if (!s || !coop_rd(s + 0xd0, &now, 4)) continue;
        anim_cmd(s, cmd, sizeof cmd);
        if (!cmd[0]) continue;
        // (an owner's reversed clip, a stated rate under 0, is put back as stated; only a rate of exactly 0, which a
        // copy's slot gets from the ahead-bend or from its owner's own 0, is taken for one left standing; a review)
        if (m->rate_cmd[i] && fnv_str(cmd) == m->rate_cmd[i] && isfinite(m->rate_own[i]) && m->rate_own[i] != 0) back = m->rate_own[i];
        else if (now == 0) back = 1.f;
        if (back < 0 || now == back) continue;
        memcpy((void *)(uintptr_t)(s + 0xd0), &back, 4);
        int cur = 0;
        float clk = -1;
        uint64_t ctx = anim_ctx(s, &cur);
        if (ctx) coop_rd(ctx + 0x68, &clk, 4);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 200)
            rt_log("coop: en: switch: %llx thinks again: slot %d (%s at clock %.2f) plays at rate %.2f again (%s), it was %.2f as the copy's catch-up left it",
                   (unsigned long long)actor, i, cmd, clk, back, back == m->rate_own[i] && m->rate_cmd[i] ? "its owner's" : "the game's own", now);
    }
    memset(m->rate_cmd, 0, sizeof m->rate_cmd);
    memset(m->was_cmd, 0, sizeof m->was_cmd);   // (a copy again later takes its first state's clocks afresh)
    memset(m->was_moved_ns, 0, sizeof m->was_moved_ns);
    s0_clear(m);   // ("An owner's empty slot 0": a copy's run is not its new owner's)
}

// ---- A copy's clip kept playing near a Link (PLAN.md step 3 part 7; research R32) ------------------------------------
// Far copies (about 20 m and more from their game's Link) stopped advancing their clips between the clocks
// slots_apply writes, so a clip's events, the attack arm among them, never came (research R31 2). The calc is entered
// every frame; inside it AS_update (main+0x432fa0, x0 the animation player G, s0 the step) is skipped by one of four
// gates: a global flag with AC+0x9c bit 0 and G+0x124 bit 12, the IsAS pause mask (actor+0x3fc bit 18), the 0xc4 pause
// masks without the exemption of [comps+0x88]+0x20 bit 4, or a missing AC, [AC+0x18] or G (research R32 3.1); and,
// before all of them, the reduced body below. For a copy in the reduced body within CLIP_NEAR_M (horizontal) of any
// Link shown in this game, the mod makes the call itself, with the step the calc would give it: the calc's dt times
// AC+0x98 (main+0x41ca18..0x41ca30; AC = [comps+0x40], G = [[AC+0x18]+0x18]). AS_update adds 1 to G+0xd8 on every
// run (read in Ghidra); the record line below counts the runs with it.
// AS_update returns at once when G+0x126 & 6 (bits 17 and 18 of +0x124), so that case is left alone. A clip whose
// step is 0 inside AS_update ([G+0x38]+0x190 bit 1, research R32 case E) is not helped by this.
//
// The calc's dt, read in the lifted calc (f_700041bb20): its second argument x1 points at the step record; it takes
// [x1+4] as the step it stores at sp+0x2f8 (the one multiplied by AC+0x98), or [[main+0x395da70]+0x10] when actor+0x5ac
// bit 0 is set. Called at the calc's entry, before any guest call of en_copy_precalc, x1 is still that pointer. [guess:
// the calc's other path, when actor+0x5b4 differs from the frame counter (main+0x41c798), was not followed to its
// AS_update; the same step is used.]
//
// Which copies (research R33, step 3's first gate run): the calc tests actor+0x3fc & 3 at its entry and, when either
// bit is set, takes a reduced body at main+0x41cab0 (main+0x41bb84..0x41bb90, read in Ghidra) that reaches neither
// AS_update nor the arm poll main+0x42ec98, which is the only route a Bokoblin's clip-event attacks arm by. Every
// owner-armed frame whose copy missed the arm in that run fell in seconds with bit 0 set; copies in the full body armed
// 96 %. So the mod acts exactly in that state, read at the entry: one AS_update, then the arm poll as the full body
// makes it (main+0x421a64..0x421a7c: x0 = [comps+0x428], the SensorHit component, when its byte +0x22 has bit 1; x1
// the step record, which the poll does not read). The game's own body does neither in that frame, so nothing runs
// twice, and a hit-stop or other pause mask (gates B and C) is left to the game. [guess: the full body also skips the
// poll when [sp+0x148] bit 0 is set; what that bit is was not read.] What sets bits 0 and 1 is not read (R33).
// Gate C as well (PLAN.md step 6.1, the third west run): the 0xc4 pause masks, without the exemption of
// [comps+0x88]+0x20 bit 4, send the calc down main+0x41d000 (sets BSA+0x74 to 2, skips AS_update and the slots'
// per-frame clear; research R32 3.1). In that run game A's copies near both Links spent 324 copy-seconds so, at a
// median 4 AS_update runs a second against 23 for its unmasked ones (52 to 55 in the step 4a runs, where every copy
// so held was a far one), their clips fell behind, slots_apply bent their rate up to catch up, and each rare update
// stepped the clip about three times its owner's in the same frame: the checker's stutter, phase and arming fails of
// copies in A. Which named mask it was is not read [guess: this game's battle LOD manager parking enemies beyond the
// ones it fights itself, which a copy's game decides by its own Link, not by its owner's]. A mask that has held under
// CLIP_MASK_NS (0.25 s) is left to the game, as before: a hit-stop holds about 0.1 s (research R37 1) and is this game's
// own. Past that, a near copy is driven as in the reduced body: AS_update in a frame the game made none, then the arm
// poll. [guess: whether the gate C path reaches the game's own arm poll (main+0x421a7c) is not read; if it does, the
// poll runs twice in that frame, which the record line's counts show next to the copy's arming in check.py]
// The hold is timed by the PC clock, not frames: in the fourth west run, timed by frames with a hold begun anew after a
// gap of 2 frames, it never reached its 15 while the per-second lines read the mask on A's copies for 395
// copy-seconds; why is not known (the line now counts the calc entries and those that read the mask).
#define CLIP_MASK_NS 250000000ull     // held this long, a mask is driven through
#define CLIP_MASK_GAP_NS 100000000ull // ... and a hold not read for this long begins anew (a hit-stop after a gap)
#define CLIP_NEAR_M EN_SEEN_M   // (coop_enemy.h: one reach for the four rules that keep an enemy whole near a player)
// The players' places (the other players' first, then this game's Link), read once a frame per calc thread: a calc
// thread runs many copies' calcs a frame. *nst: how many of them are another player's. The others' are their reported
// places (coop_players.c coop_player_places), not their stand-ins' actor fields: what decides here is whether that
// player sees the enemy in its own game, and a stand-in's field is placed only when its own update runs, so it stood at
// the old place for about a second after its player's warp in build/gate-pick (2026-11-21).
static int clip_links(float lp[][3], int *nst) {
    static __thread uint32_t at = ~0u;
    static __thread int n, ns;
    static __thread float pos[COOP_MAX_PLAYERS + 1][3];
    uint32_t fr = coop_sess_frame_no();
    if (fr != at) {
        int coop_player_places(float (*pos)[3], float (*rot)[9], int *ids, uint64_t *actors, int max);   // coop_players.c
        uint64_t acts[COOP_MAX_PLAYERS], link = coop_player_actor();
        float rots[COOP_MAX_PLAYERS][9];
        int ids[COOP_MAX_PLAYERS];
        n = ns = coop_player_places(pos, rots, ids, acts, COOP_MAX_PLAYERS);
        if (link && coop_rd(link + COOP_ACTOR_POS, pos[n], 12)) n++;
        at = fr;
    }
    memcpy(lp, pos, sizeof(float) * 3 * (size_t)n);
    *nst = ns;
    return n;
}
// An enemy this game runs, too (own 1; the tester's Boss Bokoblin camp play on 0c71f55f, "stuttering really badly ...
// when one player's camera is facing away and the other is looking"; research enemy/gaps/R47-view-lod-animation.md): the
// owner's game thins the animation of an enemy it does not attend to by the same gates. Its pre-calc (main+0x2e27b0,
// vtable +0x180) sets a named mask (key 0x69eb5887, main+0x2e90e0) from its LOD component's +0xbc, whose bit 4 carries
// 0x40, gate C [read]; who writes LOD+0xbc, and whether by its camera, is not read. Thinned, the owner's slot-0 clock
// stepped one frame in 3 to 7, half a unit each, the clip at 0.13 to 0.35 of its speed, in 437 and 746 owner-seconds of
// that play, 136 of 447 of them with the other player's Link within 20 m; its copy showed that slow clip faithfully, 62 %
// of its frames holding and the catch-up bending the rest [seen, R47]. So an enemy this game runs within CLIP_NEAR_M of
// another player's stand-in (whom that player sees in the other game) is driven as a copy is, by this game's own AS
// update in a frame its game makes none: each player sees it at its own speed. One near this game's own Link only is
// left to the game, which thins it as it would alone. The arm poll is made for an owner only in the reduced body, which
// skips it (gate C's path reaches its own: R47).
// The frame rule (both roles; R47): the update is made in a frame whose entry finds the reduced body or a held gate C,
// when the previous calc made none (G+0xd8 unmoved since the last entry) or the previous entry found the full body (the
// game made that one, and makes none in this): with "unmoved" alone, the first masked frame after a full one was lost, and
// the driven copies came to 46 to 48 updates a second [seen, R47].
static void clip_drive(Cpu *c, uint64_t actor, EnCell *m, int own) {
    uint64_t dtp = c->x[1];
    // Whether the game's AS_update ran for this copy since the previous entry (G+0xd8 counts every run, ours included,
    // and clip_d8 is read after our own call): step 3's fourth gate run showed the game running AS_update 24 to 42
    // times a second for a copy whose every calc took the reduced body, by a path R33's walk did not find, so a call
    // of ours each frame stepped the clip twice in those frames and the copy ran ahead of its owner. Ours now only
    // fills a frame the game left without one.
    uint64_t g0 = anim_g(actor), d80 = 0;
    int missed = 0;
    if (g0 && coop_rd(g0 + 0xd8, &d80, 8)) {
        if (!m->clip_have) m->clip_mark = d80;   // (the record line counts from here: not the seconds it was not a copy)
        missed = m->clip_have && d80 == m->clip_d8, m->clip_d8 = d80, m->clip_have = 1;
    }
    else m->clip_have = 0;
    uint32_t a3fc = 0;
    m->clip_far = 0;
    if (!coop_rd(actor + 0x3fc, &a3fc, 4)) return;
    int red = a3fc & 3, maskc = 0;
    if (!red && (a3fc & 0xc4) && !(a3fc >> 18 & 1)) {   // (gate C, and not gate B's IsAS mask, which is left to the game)
        uint64_t cc = en_comps(actor), c88 = cc ? coop_rd_ptr(cc + 0x88) : 0;
        uint16_t c20 = 0;
        maskc = !(c88 && coop_rd(c88 + 0x20, &c20, 2) && (c20 >> 4 & 1));
    }
    // (the hold counts from when it was first read, 0 standing for none; one read again after CLIP_MASK_GAP_NS without
    // a reading begins anew, so a hit-stop after a gap is not read as a long hold; the commit review of b38df479)
    uint32_t cfr = coop_sess_frame_no();
    uint64_t cns = en_now();
    atomic_fetch_add_explicit(&m->clip_calls, 1, memory_order_relaxed);
    if (maskc) atomic_fetch_add_explicit(&m->clip_seen_c, 1, memory_order_relaxed);
    // (an unmasked reading between masked ones does not end the hold: if the mask is read on some entries and not
    // others, only a gap of CLIP_MASK_GAP_NS without one does)
    if (maskc && (!m->clip_c_since || cns - m->clip_c_last > CLIP_MASK_GAP_NS)) m->clip_c_since = cns;
    if (maskc) m->clip_c_last = cns;
    if (own && maskc) {   // (an owner: only the thinning mask R47 read, 0x40 kept at LOD+0xb8; another pause of its own game is its own)
        uint64_t lod = coop_rd_ptr(en_comps(actor) + 0xb0);
        uint32_t b8 = 0;
        if (!lod || !coop_rd(lod + 0xb8, &b8, 4) || !(b8 & 0x40)) maskc = 0;
    }
    // (an owner's clip left still by its own game: the reduced body or its LOD's thinning mask, and no AS_update since the
    // last entry. Any other entry marks it live, as does our own update below; coop_enemy.c an_still reads how long it
    // has been still: Insect_H 378e9738 run by B in build/beh-p4-unarmed-bokoblin read so on 60 of 60 entries a second,
    // 0 updates, and stood)
    if (own && (!(red || maskc) || !missed)) atomic_store_explicit(&m->own_live_ns, cns, memory_order_relaxed);
    // (a copy's entry with no mask read inside a hold, within CLIP_MASK_GAP_NS of the last masked one, is driven as the
    // masked ones are: in animal-builder's Night wolf run (build/survey-animals-r4-Animals_Wolves_Night, game A, a copy of
    // Animal_Wolf_A) the mask was read on every other calc entry, the game made no AS_update in the entries between
    // either ("AS_update runs 30 (30 of them ours) ... of 60 calc entries, 30 reading it"), and the clip stood one frame
    // in two: most of its 8 % held steps. The "missed" test still leaves a frame the game updated to the game. Not for an
    // owner, whose unmasked entries are its own game's)
    int in_hold = !own && m->clip_c_since && cns - m->clip_c_last <= CLIP_MASK_GAP_NS;
    int gate = red || ((maskc || in_hold) && cns - m->clip_c_since >= CLIP_MASK_NS), was_full = !m->clip_gate_prev;
    m->clip_gate_prev = (uint8_t)gate;
    if (!gate) return;   // (the full body, or a short mask: the game's)
    missed |= was_full && m->clip_have;   // (the game made the last frame's update, and makes none in this one)
    atomic_fetch_add_explicit(red ? &m->clip_red : &m->clip_maskc, 1, memory_order_relaxed);
    {   // near a Link shown here: this game's or another player's stand-in (an owner: a stand-in only)
        float p[3], lp[COOP_MAX_PLAYERS + 1][3];
        int nst = 0, n = clip_links(lp, &nst), near = 0;
        if (own) n = nst;
        if (!coop_rd(actor + COOP_ACTOR_POS, p, 12)) return;
        for (int i = 0; i < n && !near; i++)
            if ((p[0] - lp[i][0]) * (p[0] - lp[i][0]) + (p[2] - lp[i][2]) * (p[2] - lp[i][2]) <= CLIP_NEAR_M * CLIP_NEAR_M) near = 1;
        if (!near) { m->clip_far = !own && red; return; }
    }
    // The update, when it can be made: AS_update needs the player and a sane step, and returns at once when
    // G+0x126 & 6. The arm poll below does not depend on it: it reads the slots' hold events as they stand.
    uint64_t comps = en_comps(actor), ac = comps ? coop_rd_ptr(comps + 0x40) : 0, g = anim_g(actor);
    uint8_t g126 = 0;
    uint32_t f5ac = 0;
    float dt = -1, rate = 0, step = -1;
    if (ac && g && coop_rd(g + 0x126, &g126, 1) && !(g126 & 6) && coop_rd(ac + 0x98, &rate, 4)) {
        coop_rd(actor + 0x5ac, &f5ac, 4);
        if (f5ac & 1) {
            uint64_t gp = coop_rd_ptr(MOD_MAIN_BASE + 0x395da70);
            if (!gp || !coop_rd(gp + 0x10, &dt, 4)) dt = -1;
        } else if (dtp < 0x10000 || !coop_rd(dtp + 4, &dt, 4)) dt = -1;
        step = dt * rate;
    }
    __uint128_t v[8];
    memcpy(v, c->v, sizeof v);
    // (at most once a frame per copy: a second calc entry in one frame would read the count unmoved again)
    if (missed && m->clip_our_frame != cfr && dt >= 0.f && isfinite(step) && step >= 0.f && step <= 1.f) {
        m->clip_our_frame = cfr;
        uint32_t bits;
        memcpy(&bits, &step, 4);
        c->v[0] = bits;
        coop_guest_call(c, MOD_MAIN_BASE + 0x432fa0, g, 0, 0, 0);
        atomic_fetch_add_explicit(&m->clip_ours, 1, memory_order_relaxed);
        coop_rd(g + 0xd8, &m->clip_d8, 8);   // (our own run is not the game's)
        if (own) atomic_store_explicit(&m->own_live_ns, cns, memory_order_relaxed);   // (driven here: it moves)
    }
    // The game's cheap animation step main+0x348680 (called for an on-screen actor from main+0x64f0b4) advances the clip
    // nodes' own times without raising events or counting G+0xd8, so the next entry read "missed" and our AS_update
    // stepped the node times, and the events, a second time: the Dark Bokoblin's copy armed at about twice its clock
    // (research R36 1). That function runs the full AS_update itself while the s16 G+0xe0 is above 0, which AS_update
    // counts down (main+0x432fe0): set to 1, its next call makes the full update (events raised, G+0xd8 counted) and
    // ours stays out; off screen nothing calls it, and ours fills the frame. Written in every frame this code acts, not
    // only after its own AS_update: a write is used up by the next update, and written only after ours the driven
    // copies' events still ran about 1.5x their clock (research R37 3). Only from 0: a negative value is left as the
    // game set it. [guess: G+0xe0's other writers and readers were not searched. If forcing the full path doubles a
    // counted update, the clip line shows more than 60 AS_update runs a second.]
    int16_t e0 = 0, e0in = 0;
    if (g && coop_rd(g + 0xe0, &e0in, 2)) {
        e0 = e0in;
        if (e0 == 0) { e0 = 1; memcpy((void *)(uintptr_t)(g + 0xe0), &e0, 2); }
    }
    uint64_t sh = comps ? coop_rd_ptr(comps + 0x428) : 0;
    uint8_t s22 = 0;
    if (sh && (!own || red) && m->clip_poll_frame != cfr && coop_rd(sh + 0x22, &s22, 1) && (s22 & 2)) {
        m->clip_poll_frame = cfr;
        coop_guest_call(c, MOD_MAIN_BASE + 0x42ec98, sh, dtp, 0, 0);
        atomic_fetch_add_explicit(&m->clip_polls, 1, memory_order_relaxed);
    }
    memcpy(c->v, v, sizeof v);
}

// ---- A copy's lifter lets go of what it held in this game (PLAN.md step 6.1's plateau run) ---------------------------
// A Moblin lifts a Bokoblin through its Lifter ([comps+0x308]; facts/enemies.md 10.5): the Lifter's phase +0x98 (2
// lifting, 3 holding) and the held reference +0xc8, and on the held actor its Liftable's state and a physics constraint
// to the lifter's body (research enemy/gaps/R20-lifter-state). Only the game that runs the lifter lifts: a copy's
// pick-up and throw are refused. But a lift made while this game ran the lifter outlives the hand-over that makes it
// a copy. In the plateau run game B's Moblin had lifted a Bokoblin Middle when B's pause handed both to A; A's own
// actors were not lifted, A's Middle went on fighting, and B's copy of it stayed in B's Moblin's hand: 49 to 58 frames
// a second not where its owner's states put it for 3 s, up to 10 m off its owner [read: the motion lines and both
// games' records]. So a copy's lifter found holding (phase 2 or 3, a valid reference) is asked to let it fall, once a
// second while it holds, the game's own request main+0x1ba756c(lifter) (the node TryRequestFall's): it writes release mode 4
// (+0x174) and notifies [read]. What consumes the request, ends the constraint and puts the phase back to 0 is not read
// (R20 6.2) [guess: the held actor's Liftable states, which run in its own calc]; the log line gives the phase, the
// reference and the mode before and after, and the next frames' Liftable state lines of the held copy show whether it
// let go. Not covered: an enemy this game still runs, held by a lifter that became a copy (it is let fall too, and its
// owner's game then has it on the ground), and a throw in flight at a hand-over (the thrown actor's Liftable state,
// logged below, is all this gives).
#define FN_LIFT_FALL 0x1ba756c
#define FN_LIFT_UNARM 0x1ba5718   // (Liftable) the thrown attack off, its thrown state's leave's call
static void lift_let_go(Cpu *c, uint64_t actor, EnCell *m) {
    uint64_t cc = en_comps(actor), lf = cc ? coop_rd_ptr(cc + 0x308) : 0, lb = cc ? coop_rd_ptr(cc + 0x300) : 0;
    if (lb) {   // (the copy's own Liftable state, at each change: a held or thrown copy's, against its owner's clip)
        uint8_t on = 0;
        int32_t ls = -1;
        if (coop_rd(lb + 0x30, &on, 1) && (on & 1)) coop_rd(lb + 0x34, &ls, 4);
        if (ls != m->lift_st) {
            static _Atomic int said;
            char nm[48];
            if (m->lift_st != -1 || ls != 0)
                if (atomic_fetch_add(&said, 1) < 200)
                    rt_log("coop: en: lift: the copy %s %llx: its Liftable state %d -> %d (2 to 4 bound, 6 thrown)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, (int)m->lift_st, (int)ls);
            m->lift_st = (int16_t)ls;
        }
        // The thrown attack (PLAN.md step 6.2). The Liftable's thrown state arms it once, at its start
        // (main+0x1cdf8d0 calls main+0x1ba5550, which arms it unless +0x114 is set: main+0x1ba555c writes attack
        // type 0x17 into the body slot of the actor's SensorHit through the slot writer, not the arm call the
        // checker's record hooks, which is why 6.1's thrown blows read "armed in neither game"), and only
        // that state's own end takes it off (its leave, main+0x1ce00dc, calls main+0x1ba5718 when +0x130, the throw
        // kind the lifter's release gave it, is set: that sets the slot's +0x18c to 0) [read]. Its update
        // (main+0x1cdfac4) marks the state done when the body's physics reports a contact [read; that this is the
        // landing that ends the state is inferred]. A copy whose game threw it before a
        // hand-over keeps the state: its interrupt graph follows its new owner's, which was never thrown, and
        // [guess] the rigid-body mode that interrupt's enter set goes with it, so no landing is ever found and the body
        // strikes that game's Link seconds after it lies still (step 6.1's plateau run: 2.3 s and 6 s). A copy's own
        // lifter does not throw (its throw is refused under a copy's action and not replayed), but a lifter this game
        // runs did lift and throw a copy before en_copy_hook's lift check refused that (step 6.2's plateau run, in
        // both games [seen]). So when its owner states a Liftable that is not thrown, the copy's thrown attack is
        // ended once, by the game's own main+0x1ba5718, as that state's end would; the state itself is left to the
        // game. Seen working in step 6.2's plateau run: in A and in B a copy thrown by the other's owned Moblin had it
        // ended in the frame its state reached 6, its owner's state 0.
        // (lift_end: bit 0 the attack ended, bit 1 the line saying it was left; a run then tells the two apart)
        if (ls != 6) m->lift_end = 0;
        else if (!(m->lift_end & 1) && !((m->show_lift & 0x80) && (m->show_lift & 0x7f) != 6)) {
            if (!(m->lift_end & 2)) {
                m->lift_end |= 2;
                static _Atomic int said;
                char nm[48];
                if (atomic_fetch_add(&said, 1) < 60)
                    rt_log("coop: en: lift: the copy %s %llx is thrown in this game (its Liftable state 6) and its owner's Liftable is %s: its thrown attack left as it is",
                           coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, m->show_lift ? "thrown too" : "not stated");
            }
        } else if (!(m->lift_end & 1)) {
            m->lift_end |= 1;
            int32_t g114 = -1, kind = -1;
            coop_rd(lb + 0x114, &g114, 4), coop_rd(lb + 0x130, &kind, 4);
            coop_guest_call(c, MOD_MAIN_BASE + FN_LIFT_UNARM, lb, 0, 0, 0);
            static _Atomic int said;
            char nm[48];
            if (atomic_fetch_add(&said, 1) < 60)
                rt_log("coop: en: lift: the copy %s %llx is thrown in this game (its Liftable state 6) and its owner's Liftable is in state %d: its thrown attack ended, as the thrown state's end ends it (throw kind %d, +0x114 %d)",
                       coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, (int)(m->show_lift & 0x7f), (int)kind, (int)g114);
        }
    }
    if (!lf) return;
    int32_t ph = 0;
    uint64_t ref = 0;
    if (!coop_rd(lf + 0x98, &ph, 4) || (ph & ~1) != 2 || !coop_rd(lf + 0xc8, &ref, 8) || !ref) return;
    // (asked again once a second while it still holds the same reference, so a request that did not take is not the
    // last word; the commit review of 75991dcb)
    uint32_t fr = coop_sess_frame_no();
    {   // (its own meal, which its owner holds too and whose lift was let through: kept. It was let fall in the next pass,
        // and lay loose for its 10 s: build/run1b-1130/Bokoblin, B, "lifts its own holder child 15f106b10: let through" and
        // then "held something in this game", PLAN.md D14. The held actor: the link's holder +0xd8, its +0x40)
        int en_holdkid_own(uint64_t actor, uint64_t body);   // coop_enemy_rel.c
        uint64_t h = coop_rd_ptr(lf + 0xd8), held = h > 0x10000 ? coop_rd_ptr(h + 0x40) : 0;
        int32_t lid = -1, hid = 0;
        if (held && coop_rd(lf + 0xe0, &lid, 4) && coop_rd(h + 0x48, &hid, 4) && lid == hid && en_holdkid_own(actor, held)) return;
    }
    if (ref == m->lift_let && fr - m->lift_frame < 60) return;
    m->lift_let = ref, m->lift_frame = fr;
    int32_t mode0 = 0, mode1 = 0, ph1 = 0;
    coop_rd(lf + 0x174, &mode0, 4);
    uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + FN_LIFT_FALL, lf, 0, 0, 0);
    coop_rd(lf + 0x174, &mode1, 4), coop_rd(lf + 0x98, &ph1, 4);
    static _Atomic int said;
    char nm[48];
    if (atomic_fetch_add(&said, 1) < 60)
        rt_log("coop: en: lift: the copy %s %llx held something in this game (lifter phase %d, reference %016llx): asked to let it fall, answered %llu; release mode %d -> %d, phase now %d",
               coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, (int)ph, (unsigned long long)ref, (unsigned long long)(r & 1), (int)mode0, (int)mode1, (int)ph1);
}

// The owner's LOD held for another player's view (the hand play's cause C; research enemy/gaps/R51-lod-viewer.md): the
// LOD manager (main+0x63de50) marks an enemy past its near area to skip its calc when no viewer of this game sees it, and
// its viewers are this game's own cameras, never the other player's. Any bit of LOD+0x90 keeps the LOD out of that skip
// pass, so it is not thinned (its calc, AI, sensors and clip all run): the game's own "keep this actor updated" hold,
// set by main+0x4e6a4c(LOD, n) as bit n+3 and cleared by main+0x2b244fc(LOD, n), both atomic and called from component
// updates [read there]. So an enemy this game runs within CLIP_NEAR_M of another player's stand-in is held with a reason
// number the game passes nowhere (LOD_HOLD_N, 0x10: the game's immediates are 1 to 0xf [read], three calls pass a
// register [guess that none is 0x10]), and let go when no stand-in is near or this game stops running it. Takes effect at
// the manager's next update. clip_drive's owner branch stays as the fallback (it acts only when a gate still holds).
// [guess: the reach (EN_SEEN_M, 40 m before 2026-11-25), until the copy's game reports its own view of the copy; the
// cost: one full calc a frame per held enemy.]
#define LOD_HOLD_N 0x10
#define LOD_FAR_M EN_SEEN_FAR_M   // (a hold is let go past this: CLIP_NEAR_M to it is the band that keeps it from flickering [guess: 5 m])
static void lod_hold(Cpu *c, uint64_t actor, EnCell *m, int want) {
    uint64_t lod = coop_rd_ptr(en_comps(actor) + 0xb0);
    if (!lod || want == m->lod_held) return;
    coop_guest_call(c, MOD_MAIN_BASE + (want ? 0x4e6a4c : 0x2b244fc), lod, LOD_HOLD_N, 0, 0);
    m->lod_held = (uint8_t)want;
    static _Atomic int said;
    int copy = atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY;
    if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: lod: %llx %s (LOD+0x90 bit %d)", (unsigned long long)actor, !want ? "let go" : copy ? "a copy held: this game's Link is near" : "held for another player's view: a stand-in is near", LOD_HOLD_N + 3);
}
// ---- A random pick (the Hinox's WaitChance, research enemy/gaps/R58-hand-pose-sources.md, R60-anim-branch-sources.md) --
// An animation's random selector (node type 14: the Hinox's WaitChance root, 0.5 and 0.5 between Wait_Chance_Loop and
// Wait_Chance_Hungry_Loop; a Bokoblin's sixteen in BeLazy, the Boss's six) draws its child once, as its tree is entered,
// by weight from the game's global xorshift: main+0x1068608(node, slot S, controller set X, out byte), its vt+0xf0,
// which returns the child and sets the out byte to whether it equals (i8)[X+0x94]; the entry keeps it at X+0xa4 [read,
// R60 2.2]. So each game drew its own: in the Giant repro the copy's hand was 0 m off at the loop's ends and up to 3.2 m
// mid-loop [seen, R58]. So (a NEW HOOK, a hook-list change) the game that runs an enemy keeps, for each (slot, node
// index node+0xa), its latest pick, and states them (EnState pk); the copy's game, at its own pick of the same slot and
// node, returns its owner's child (and sets the out byte as the game does), and draws its own only when none is stated.
// The pick is called through that vtable slot only [read, R60]; for every actor with an animation, so it is taken only
// for a slot of an enemy this sync knows: the copy's, in its pre-calc on this thread (tl_pick_actor: its plays are made
// there, slots_apply), and the owner's by its slots' pointers, mapped each frame as its state is built (pk_map: in the
// first Giant repro no owner's pick came in its calc's thread mark, only the copy's) [seen]. [guess: that a node
// entered under more than one parent, as in
// BeLazy, picks alike each time; the latest pick per node is stated, not their order]
// The copy picks up a weapon lying in this game ("A dropped weapon, once") by the game's call main+0x1d71dfc(&link, picker,
// w2): its first argument points at a pointer to an actor link, as the game's own pick-up nodes pass, not at the actor's
// reference object. A link is {+0 its class, +8 the reference object, +0x10 the actor's id, +0x14 flags}; the call reads
// [link+8]+0x48 against link+0x10 (main+0x1afbe4) and copies the link into the slot's (main+0x1b0614 takes a link whose
// +0x14 is 0 into any slot) [read: Ghidra]. Given the reference itself, it read a null at +0x48 and game A stopped
// (build/survey-droppick). The class is the game's stack link's, [main+0x395d8d0]+0x10 = main+0x361dc28. The link is this
// thread's and never destroyed: the slot's copy takes its own hold.
static int pick_lying(Cpu *c, uint64_t picker, uint64_t weapon, uint32_t w2) {
    uint64_t coop_actor_refobj(uint64_t a);   // coop_enemy_hit.c
    uint64_t ref = coop_actor_refobj(weapon);
    uint32_t id = 0;
    if (!ref || !coop_rd(ref + 0x48, &id, 4) || id == 0xffffffffu) return 0;
    static __thread _Alignas(16) uint64_t link[4];
    static __thread uint64_t plink;
    link[0] = MOD_MAIN_BASE + 0x361dc28, link[1] = ref, link[2] = id, link[3] = 0;
    plink = (uint64_t)(uintptr_t)link;
    uint64_t x[31], sp = c->sp, pc = c->pc;
    memcpy(x, c->x, sizeof x);
    uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + 0x1d71dfc, (uint64_t)(uintptr_t)&plink, picker, (uint64_t)w2, 0);
    memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
    char pn[40] = "";
    rt_log("coop: en: equip: the copy %llx picks up this game's own %s %llx, as its owner's enemy did (the call answered %llu)", (unsigned long long)picker,
           coop_actor_name(weapon, pn, sizeof pn), (unsigned long long)weapon, (unsigned long long)(r & 1));
    return (int)(r & 1);
}
static __thread uint64_t tl_pick_actor;
static __thread EnCell *tl_pick_m;
static PlatMutex pk_lk = PLAT_MUTEX_INIT;
static struct { uint64_t actor; uint32_t gen; uint8_t n, seq; EnPick p[EN_PK_N]; } pk_own[4096];   // (the owner's: per cell, its actor's)
static struct { uint64_t actor; uint32_t gen; uint8_t used[EN_PK_N]; uint16_t node[EN_PK_N]; uint8_t slot[EN_PK_N]; } pk_took[4096];   // (the copy's: the pick counts it took per slot and node)
static struct { uint64_t S; uint32_t frame; int16_t cell; int8_t slot; } pk_map[512];   // (an owned enemy's animation slot -> its cell)
static int pk_map_find(uint64_t S, int *slot) {   // (under pk_lk) the cell, -1 none
    uint32_t fr = coop_sess_frame_no();
    for (int i = 0, at = (int)((S >> 4) & 511); i < 512; i++, at = (at + 1) & 511) {
        if (!pk_map[at].S) return -1;
        if (pk_map[at].S == S) { if (fr - pk_map[at].frame > 30) return -1; *slot = pk_map[at].slot; return pk_map[at].cell; }
    }
    return -1;
}
static void pk_map_add(uint64_t actor, int cell) {   // (under pk_lk)
    uint32_t fr = coop_sess_frame_no();
    uint64_t g = anim_g(actor);
    int n = anim_count(g);
    for (int i = 0; i < n && i < EN_SLOT_N; i++) {
        uint64_t S = anim_slot(g, i);
        if (!S) continue;
        int at = (int)((S >> 4) & 511), k = -1;
        for (int j = 0; j < 512 && k < 0; j++, at = (at + 1) & 511)
            if (!pk_map[at].S || pk_map[at].S == S || fr - pk_map[at].frame > 30) k = at;
        if (k < 0) return;
        pk_map[k].S = S, pk_map[k].frame = fr, pk_map[k].cell = (int16_t)cell, pk_map[k].slot = (int8_t)i;
    }
}
static int pick_hook(Cpu *c) {
    static __thread int deep;
    uint64_t actor = tl_pick_actor, S = c->x[1];
    EnCell *m = tl_pick_m;
    if (deep) return 0;
    int slot = -1;
    if (actor && m && atomic_load_explicit(&m->actor, memory_order_relaxed) == actor) {   // (in the copy's pre-calc on this thread)
        uint64_t g = anim_g(actor);
        int n = anim_count(g);
        for (int i = 0; i < n && i < EN_SLOT_N && slot < 0; i++) if (anim_slot(g, i) == S) slot = i;
    }
    if (slot < 0) {   // (an owned enemy's slot, by its pointer)
        plat_mutex_lock(&pk_lk);
        int cl = pk_map_find(S, &slot);
        plat_mutex_unlock(&pk_lk);
        if (cl < 0) return 0;
        m = &en_map[cl], actor = atomic_load_explicit(&m->actor, memory_order_relaxed);
        if (!actor || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return 0;
    }
    uint16_t node = 0;
    uint8_t nchild = 0;   // (the node's child count, [[node+0x18]+0x1c] as the pick reads it [read: f_7001068608])
    uint64_t body = coop_rd_ptr(c->x[0] + 0x18);
    if (slot < 0 || !coop_rd(c->x[0] + 0xa, &node, 2) || !body || !coop_rd(body + 0x1c, &nchild, 1) || !nchild) return 0;
    int st = atomic_load_explicit(&m->state, memory_order_relaxed), cell = (int)(m - en_map) & 4095;
    if (st == EM_OWNED) {   // (its own draw, kept to state)
        deep = 1, c->pc = MOD_MAIN_BASE + FN_PICK;
        rt_dispatch(c);
        deep = 0;
        int child = (int)(uint32_t)c->x[0];
        if (child < 0 || child >= nchild) return 1;
        plat_mutex_lock(&pk_lk);
        // (a new enemy in the cell: by its generation too, as an actor made at a freed one's address takes its cell)
        uint32_t agen = atomic_load_explicit(&m->gen, memory_order_relaxed);
        if (pk_own[cell].actor != actor || pk_own[cell].gen != agen) memset(&pk_own[cell], 0, sizeof pk_own[cell]), pk_own[cell].actor = actor, pk_own[cell].gen = agen;
        int k = -1;
        for (int i = 0; i < pk_own[cell].n && k < 0; i++) if (pk_own[cell].p[i].slot == slot && pk_own[cell].p[i].node == node) k = i;
        if (k < 0) {
            if (pk_own[cell].n < EN_PK_N) k = pk_own[cell].n++;
            else memmove(pk_own[cell].p, pk_own[cell].p + 1, sizeof(EnPick) * (EN_PK_N - 1)), k = EN_PK_N - 1;
        }
        uint8_t seq = ++pk_own[cell].seq ? pk_own[cell].seq : ++pk_own[cell].seq;   // (never 0: 0 is "none taken" on the copy)
        pk_own[cell].p[k].slot = (uint8_t)slot, pk_own[cell].p[k].node = node, pk_own[cell].p[k].child = (uint8_t)child, pk_own[cell].p[k].seq = seq;
        plat_mutex_unlock(&pk_lk);
        static _Atomic int said_own;
        if (atomic_fetch_add(&said_own, 1) < 60) rt_log("coop: en: pick: %llx (run here) slot %d node %u picks child %d (pick %u)", (unsigned long long)actor, slot, (unsigned)node, child, (unsigned)seq);
        return 1;
    }
    if (st != EM_COPY) return 0;
    int child = -1;
    uint8_t seq = 0;
    for (int i = 0; i < m->show_pkn && i < EN_PK_N && child < 0; i++) if (m->show_pk[i].slot == slot && m->show_pk[i].node == node) child = m->show_pk[i].child, seq = m->show_pk[i].seq;
    static _Atomic int said;
    if (child < 0 || child >= nchild) {   // (none stated, or another game's number past this node's children)
        if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: pick: the copy %llx's slot %d node %u picks its own (%s)", (unsigned long long)actor, slot, (unsigned)node, child < 0 ? "none stated" : "its owner's child past its count");
        return 0;
    }
    {   // (a pick its owner made once is taken once: a later entry of this copy before its owner's next pick of the node
        // is stated draws its own, logged, rather than take the earlier one)
        int k = -1, fr = -1;
        plat_mutex_lock(&pk_lk);
        uint32_t agen = atomic_load_explicit(&m->gen, memory_order_relaxed);   // (a new enemy at a freed one's address: pk_own above)
        if (pk_took[cell].actor != actor || pk_took[cell].gen != agen) memset(&pk_took[cell], 0, sizeof pk_took[cell]), pk_took[cell].actor = actor, pk_took[cell].gen = agen;
        for (int i = 0; i < EN_PK_N && k < 0; i++) { if (pk_took[cell].used[i] && pk_took[cell].slot[i] == slot && pk_took[cell].node[i] == node) k = i; else if (fr < 0 && !pk_took[cell].used[i]) fr = i; }
        int stale = k >= 0 && pk_took[cell].used[k] == seq;
        if (!stale) {
            if (k < 0) k = fr >= 0 ? fr : 0;
            pk_took[cell].used[k] = seq, pk_took[cell].slot[k] = (uint8_t)slot, pk_took[cell].node[k] = node;
        }
        plat_mutex_unlock(&pk_lk);
        if (stale) {
            if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: pick: the copy %llx's slot %d node %u picks its own (its owner's pick %u taken already)", (unsigned long long)actor, slot, (unsigned)node, (unsigned)seq);
            return 0;
        }
    }
    int8_t cur = -1;
    uint8_t same;
    coop_rd(c->x[2] + 0x94, &cur, 1);
    same = cur == child;
    if (c->x[3] > 0x10000) memcpy((void *)(uintptr_t)c->x[3], &same, 1);
    c->x[0] = (uint64_t)(uint32_t)child;
    if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: pick: the copy %llx's slot %d node %u takes its owner's child %d (pick %u)", (unsigned long long)actor, slot, (unsigned)node, child, (unsigned)seq);
    return 1;
}
static void pick_state(uint64_t actor, int cell, EnState *s) {   // (the owner's state) its latest picks; its slots mapped
    s->pkn = 0;
    if (cell < 0) return;
    plat_mutex_lock(&pk_lk);
    pk_map_add(actor, cell);
    // (none of this enemy's yet: another actor's, or one made at this address before, whose picks pick_hook clears only at
    // the new one's first; its generation is the cell's, as pick_hook's test. The lead's review of 45cf47095)
    if (pk_own[cell & 4095].actor != actor || pk_own[cell & 4095].gen != atomic_load_explicit(&en_map[cell & 4095].gen, memory_order_relaxed)) { plat_mutex_unlock(&pk_lk); return; }
    s->pkn = pk_own[cell & 4095].n;
    memcpy(s->pk, pk_own[cell & 4095].p, sizeof s->pk);
    plat_mutex_unlock(&pk_lk);
}
// ---- A copy part at its owner's place in its warm-up (survey-builder's beh-t2b-arm-bomb-far, 2026-11-25) --------------
// A new cell's actor thinks through its warm-up (en_copy_precalc: until its interrupt graph has started, 30 frames at
// most), and its copy branch, which puts it at its owner's place, does not run then. A Talus's arm is a cell of its own
// only from the first calc of its actor awake: game A sat in its menu from about 120083.5 to 85.1 while its owner's
// Talus prepared and threw both right arms, the copy Talus's replayed prepare and shoot woke and threw A's own arms in
// the menu, and their cells were made at 85.23, after it. Their graphs had not started by frame 10, so the whole flight
// left (to their landing at 85.41) was their own, from the Talus's hand: Upper_Arm_R's copy 12.3 m from its owner's at
// its first frame and 8.2 m when it landed, then 6.7 m for the 17 s it lay (the checker's error p95). So a copy that is
// a holder or reserve child (coop_enemy_rel.c), with its owner's state shown, is put at its owner's place in each pre-calc
// of its warm-up as after it; its thinking is left as it was. Not other enemies: their own walk would fight a put in
// every frame of it. Counted.
static _Atomic uint32_t n_warm_put;
static void warm_part_put(Cpu *c, uint64_t actor, EnCell *m) {
    int32_t ast = 0;
    if (!coop_rd(actor + COOP_ACTOR_STATE, &ast, 4) || ast < 2 || ast > 5) return;   // (awake: a sleeping actor has no calc)
    float pos[3], quat[4];
    int on = 0;
    for (int tries = 0; tries < 4 && !on; tries++) {
        uint32_t s0 = atomic_load_explicit(&m->seq, memory_order_acquire);
        if (s0 & 1) continue;
        on = m->show_on;
        memcpy(pos, m->show_pos, 12), memcpy(quat, m->show_quat, 16);
        if (atomic_load_explicit(&m->seq, memory_order_acquire) != s0) on = 0;
    }
    if (!on) return;
    int coop_enemy_rel_parent(uint64_t child, uint64_t *pa, uint32_t *pb);   // coop_enemy_rel.c
    uint64_t pa = 0;
    uint32_t pb = 0;
    if (!coop_enemy_rel_parent(actor, &pa, &pb)) return;
    float was[3] = {0, 0, 0};
    coop_rd(actor + COOP_ACTOR_POS, was, 12);
    put(c, actor, pos, quat);
    uint32_t n = atomic_fetch_add(&n_warm_put, 1) + 1;
    if (n <= 40 || !(n % 200)) {
        char nm[48];
        float d = sqrtf((pos[0] - was[0]) * (pos[0] - was[0]) + (pos[1] - was[1]) * (pos[1] - was[1]) + (pos[2] - was[2]) * (pos[2] - was[2]));
        rt_log("coop: en: warm: the copy part %s %llx put at its owner's place in its warm-up (frame %u), %.2f m from its own (%u so far)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor,
               coop_sess_frame_no() - m->born_frame, d, n);
    }
}
static uint32_t lod_own_from[4096];   // (per cell: the frame this game began to run it, for the hold's band at a change of owner)
static uint8_t lod_was_own[4096];
void en_copy_precalc(Cpu *c, uint64_t actor, EnCell *m) {
    tl_pick_actor = actor, tl_pick_m = m;
    // (whether it runs its owner's action this frame: set again below, after the early returns; a frame that returns
    // first does not run it, and a value left from an earlier frame let coop_enemy_arm.c en_arm_hook's refusal through,
    // the lead's review of 3233332ca)
    m->act_run = 0;
    {
        char hn[24];
        // (a hand's link to its swarm, owned or copy: an owned hand the sync stopped and let think again ran its actions
        // without it too, its own Initialize not run again: build/gate-a's third run, the owner's game)
        if (!strncmp(coop_actor_name(actor, hn, sizeof hn), "MiasmaTentacle", 14)) {
            void coop_swarm_hand_tick(Cpu *c, uint64_t hand, EnCell *m);   // coop_enemy_swarm.c
            hand_tinfo(c, actor, m), coop_swarm_hand_tick(c, actor, m);   // (and a hold of a stand-in let go once it ends)
        }
        else if (atomic_load_explicit(&m->state, memory_order_relaxed) == EM_COPY) swarm_follow(c, actor, m);   // (a Gloom Hands swarm's sleep and wake: above)
    }
    { void en_sweep_guard(Cpu *c, uint64_t actor, EnCell *m); en_sweep_guard(c, actor, m); }   // (a copy's sweep-out left open is ended: coop_enemy_arm.c)   // (a random pick in this calc is this enemy's: pick_hook)
    int st = atomic_load_explicit(&m->state, memory_order_relaxed);
    if (st == EM_NEW) new_copy_put(c, actor, m);   // (a placed enemy another game runs: at its owner's place from its first draw)
    if (st == EM_OWNED && m->lp_left) leap_write(c, actor, m);
    if (st == EM_OWNED) m->eq_seen = 0xff;   // (what it holds is this game's own doing: no start's difference as a copy later)
    if (st == EM_OWNED) { void en_fx_owned_late(Cpu *c, uint64_t actor, EnCell *m); __uint128_t v[2]; memcpy(v, c->v, sizeof v); en_fx_owned_late(c, actor, m); memcpy(c->v, v, sizeof v); }   // (its old owner's last emits: coop_enemy_fx.c)
    if (st == EM_OWNED) { void en_fx_owned(uint64_t actor, EnCell *m); en_fx_owned(actor, m); }   // (coop_enemy_fx.c: its effect users' readiness, beside its copies')
    if (st == EM_OWNED && m->tk_probe) {   // (test, TOTK_COOP_EN_TEST_POSE=1: the new owner's first frames, before each calc)
        // (a new owner's first own frames moved off its old owner's motion: a Talus 1.0 m back, a Lizalfos 3.3 m down in
        // one frame, the survey's gate batches 2 and 4; its actor, its body and its controller, to tell which moved it)
        m->tk_probe--;
        float ap[3] = {0, 0, 0}, bp[3] = {0, 0, 0}, br[9], cv[3] = {0, 0, 0};
        uint8_t ci = 0;
        uint64_t body = main_body(actor);
        int en_act_cct_read(uint64_t actor, uint8_t *idx, float vel[3]);   // coop_enemy_act.c
        coop_rd(actor + COOP_ACTOR_POS, ap, 12);
        int hb = body && body_pose(body, bp, br);
        en_act_cct_read(actor, &ci, cv);
        static _Atomic int said_tk;
        if (atomic_fetch_add(&said_tk, 1) < 240)
            rt_log("coop: en: take: %llx frame %u after its take-over: actor %.3f %.3f %.3f, body %s%.3f %.3f %.3f, controller state %u vy %.2f, its owner's last stated place %.3f %.3f %.3f",
                   (unsigned long long)actor, 6u - m->tk_probe, ap[0], ap[1], ap[2], hb ? "" : "(none) ", bp[0], bp[1], bp[2], ci & 3, cv[1], m->show_pos[0], m->show_pos[1], m->show_pos[2]);
    }
    {   // (the owner's LOD held while another player's stand-in is near; let go otherwise and in every other role)
        int want = 0;
        if (st == EM_OWNED) {
            float p[3], lp[COOP_MAX_PLAYERS + 1][3];
            int nst = 0;
            clip_links(lp, &nst);
            // (held within CLIP_NEAR_M, let go past LOD_FAR_M: at one edge the hold was set and let go again and again as
            // the stand-in stood 40.1 to 43.3 m off, and the owner slowed each time; research R55. And to LOD_FAR_M for its
            // first second as this game's: the band carries across a change of owner. A game that took an enemy over at
            // 43 m from the other player's stand-in held nothing, its camera did not see it, and it stood 11 s, its copy
            // in the other game too (survey-builder's build/gate3/Horablin, 2026-11-22))
            int cix = (int)(m - en_map) & 4095;
            uint32_t frn = coop_sess_frame_no();
            if (!lod_was_own[cix]) lod_own_from[cix] = frn;
            lod_was_own[cix] = 1;
            float reach = m->lod_held || frn - lod_own_from[cix] < 60 ? LOD_FAR_M : CLIP_NEAR_M;
            if (coop_rd(actor + COOP_ACTOR_POS, p, 12))
                for (int i = 0; i < nst && !want; i++) want = (p[0] - lp[i][0]) * (p[0] - lp[i][0]) + (p[2] - lp[i][2]) * (p[2] - lp[i][2]) <= reach * reach;
        }
        // A copy is held too, within CLIP_NEAR_M of this game's own Link (let go past LOD_FAR_M), as its owner is held
        // within that of this player's stand-in in the owner's game: not held, the LOD manager thinned a copy past its near
        // area to one calc in four or five frames, drawn or not, and its clip stood three or four frames and jumped two
        // units, while its owner, held, stepped every frame. In the tester's play of 2026-11-22 (the lead's live
        // checker run) every family's copies held or jumped 2 to 10 times their owners' share; within 20 m of a Link 1
        // to 7 % of their steps, from 20 to 40 m 11 to 47 % (a Keese_Electric copy 47 %, a Golem_Little 42 %, a
        // Zombie_Boss_Junior 33 %), and drawn copies' holds came as runs of three or four frames then a step of 2.0 to
        // 2.5 units.
        if (st == EM_COPY) {
            float p[3], lp[COOP_MAX_PLAYERS + 1][3];
            int nst = 0, nl = clip_links(lp, &nst);
            float reach = m->lod_held ? LOD_FAR_M : CLIP_NEAR_M;
            if (coop_rd(actor + COOP_ACTOR_POS, p, 12))
                for (int i = nst; i < nl && !want; i++) want = (p[0] - lp[i][0]) * (p[0] - lp[i][0]) + (p[2] - lp[i][2]) * (p[2] - lp[i][2]) <= reach * reach;
        }
        if (st != EM_OWNED) lod_was_own[(m - en_map) & 4095] = 0;   // (its first second as this game's begins again when it is next)
        if (want != m->lod_held) {
            uint64_t x1 = c->x[1];   // (clip_drive reads the calc's own x1 after this)
            lod_hold(c, actor, m, want);
            c->x[1] = x1;
        }
    }
    if (st == EM_COPY) { void en_act_cct_phase(uint64_t actor); en_act_cct_phase(actor); }   // (its owner's move state, at its calc as well as at its component phase: coop_enemy_act.c)
    if (st == EM_COPY) clip_drive(c, actor, m, 0), lift_let_go(c, actor, m);   // (clip_drive first: it reads the calc's own x1)
    else {   // (an enemy this game runs: driven too when another player's stand-in is near, clip_drive; its calc entries counted there)
        if (st == EM_OWNED) clip_drive(c, actor, m, 1);
        else m->clip_have = 0, m->clip_c_since = 0, m->clip_gate_prev = 0;
        m->lift_let = 0, m->lift_st = -1, m->lift_end = 0, m->dp_seen = 0, m->dp_have = 0, m->dp_mark = atomic_load_explicit(&m->seq, memory_order_relaxed);   // (a copy again later starts its counts afresh, the record line's among them)
    }
    int off = is_off(st) && atomic_load_explicit(&en_active, memory_order_relaxed);
    if (!atomic_load_explicit(&m->warm, memory_order_relaxed)) {
        // A new actor thinks until its interrupt graph has started (its instance has a queue count or a bit word), at
        // most 30 frames. Switched off from its first frame, what was saved of that graph was nothing, and the nothing
        // was put back when the actor was let think: it then never ran an interrupt action again, and a spawned
        // Lizalfos at 0 life went on fighting with no death (a play session and its scripted repeats, 2026-11-16).
        uint64_t ctrl, inst = inline_inst(actor, &ctrl);
        uint32_t q = 0;
        uint16_t bits = 0;
        if (inst) coop_rd(inst + 0x90, &q, 4), coop_rd(inst + 0xd8, &bits, 2);
        if ((inst && (q || bits)) || coop_sess_frame_no() - m->born_frame >= 30) {
            // (Whether its graph had started is kept: a brain whose graph has not is asked nothing, B.37.)
            m->graph_started = inst && (q || bits);
            {   // (the warm-up's counts: its interrupt graph started at frame N or not by 30, runner entries turned away in it)
                static _Atomic uint32_t n_started, n_not, n_frames, n_turned;
                static _Atomic int said_w;
                uint32_t wf = coop_sess_frame_no() - m->born_frame, wt = atomic_load_explicit(&m->warm_turned, memory_order_relaxed);
                uint32_t k = atomic_fetch_add(m->graph_started ? &n_started : &n_not, 1);
                atomic_fetch_add(&n_frames, wf), atomic_fetch_add(&n_turned, wt);
                char wn[48];
                if (atomic_fetch_add(&said_w, 1) < 40 || !((k + 1) % 200))
                    rt_log("coop: en: warm: %s %llx (%s) left its warm-up at frame %u: its interrupt graph %s; %u runner entries turned away in it%s (all so far: %u started, %u not by 30 frames, %u frames, %u entries turned)",
                           coop_actor_name(actor, wn, sizeof wn), (unsigned long long)actor, st == EM_COPY ? "a copy" : st == EM_OWNED ? "this game's" : "new or held", wf,
                           m->graph_started ? "started" : "had not started", wt, "",
                           atomic_load(&n_started), atomic_load(&n_not), atomic_load(&n_frames), atomic_load(&n_turned));
            }
            if (!m->graph_started) {
                static _Atomic int said;
                char nm[48];
                if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: en: brain: %s %llx is switched off before its graph started (30 frames): its brain is asked nothing until it has", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor);
            }
            atomic_store(&m->warm, 1);
            m->bur_seed = m->gauge_seed = 1;   // (it thought until now, as a copy's actor too: "A buried enemy", "A hidden life gauge")
        } else off = 0;
    }
    tl_off_actor = off ? actor : 0;
    tl_grace_bsa = 0, tl_grace_actor = 0, tl_grace_narrow = 0, tl_grace_cell = NULL;
    if (off) m->grace_frame = m->hold_frame = 0;
    if (!off && m->grace_frame) {
        uint32_t frame = coop_sess_frame_no();
        if ((int32_t)(m->grace_frame - frame) > 0) {
            brain_hold(c, actor, m, "held");
            tl_grace_bsa = brain_bsa(actor), tl_grace_actor = actor, tl_grace_verb = m->grace_verb;
        } else m->grace_frame = 0, m->brain_log_frame = frame, m->hold_frame = frame + BRAIN_HOLD;
    }
    if (!off && !m->grace_frame && m->hold_frame) {
        uint32_t frame = coop_sess_frame_no();
        if ((int32_t)(m->hold_frame - frame) > 0) tl_grace_bsa = brain_bsa(actor), tl_grace_actor = actor, tl_grace_verb = m->grace_verb, tl_grace_narrow = 1, tl_grace_cell = m;
        else {
            m->hold_frame = 0;
            rt_log("coop: en: brain: %llx is let go, %u frames after its take-over: its own from here", (unsigned long long)actor, frame - m->brain_log_frame);
        }
    }
    if (off) m->start_frame = 0;
    if (m->start_frame && coop_sess_frame_no() != m->start_frame) {   // (what a start turned away put after its ask: a Captain Construct's form, and the key beside it)
        uint32_t v = 0;
        m->start_frame = 0;
        if (coop_rd(brain_bsa(actor) + 0x58, &v, 4) && v == m->grace_verb) form_take(c, actor, m, 0), bk_write(c, actor, m, "its start turned away");
    }
    if (!off && m->brain_log_frame && !m->grace_frame) {   // the record: once a second for 10 s after a take-over
        uint32_t frame = coop_sess_frame_no(), d = frame - m->brain_log_frame;
        if (d > 600) m->brain_log_frame = 0;
        else if (d && !(d % 30)) {
            uint8_t v, t;
            brain_read(actor, &v, &t);
            uint64_t s0 = brain_slot(actor, 0), ta = brain_slot_actor(s0);
            float since = -1, tp[3] = {0}, ep[3] = {0}, cp[3] = {0};
            uint32_t em = 0, fl = 0;
            uint8_t k93 = 0, ke2 = 0;
            char tn[48] = "", form[32] = "";
            en_form_text(actor, form);
            if (s0) coop_rd(s0 + 0x80, &since, 4), coop_rd(s0 + 0x84, &em, 4), coop_rd(s0 + 0x90, &fl, 4), coop_rd(s0 + 0x93, &k93, 1), coop_rd(s0 + 0xe2, &ke2, 1), coop_rd(s0 + 0x20, cp, 12);
            if (ta) coop_rd(ta + COOP_ACTOR_POS, tp, 12);
            coop_rd(actor + COOP_ACTOR_POS, ep, 12);
            rt_log("coop: en: brain: %llx %u s after its take-over: verb %u, target %u (0 no one, 1 + player, 255 another actor); memory %02x; slot 0: %s, not seen for %.2f s, emitter %d, flags %08x, kinds %u %u, %.1f m away, its kept place %.1f m from the target; form '%s', senses %s",
                   (unsigned long long)actor, d / 30, v, t, mem_read(actor), ta ? coop_actor_name(ta, tn, sizeof tn) : "-", since, (int)em, fl, k93, ke2,
                   ta ? sqrtf((tp[0] - ep[0]) * (tp[0] - ep[0]) + (tp[1] - ep[1]) * (tp[1] - ep[1]) + (tp[2] - ep[2]) * (tp[2] - ep[2])) : -1.0f,
                   ta ? sqrtf((tp[0] - cp[0]) * (tp[0] - cp[0]) + (tp[1] - cp[1]) * (tp[1] - cp[1]) + (tp[2] - cp[2]) * (tp[2] - cp[2])) : -1.0f, form, senses_shut(actor) ? "shut" : "open");
        }
    }
    if (!off && !m->sw_on && st == EM_OWNED) { void en_test_drop(Cpu *c, uint64_t actor); en_test_drop(c, actor); }   // (the move tour's disarm, test only: "A dropped weapon, once")
    if (!off && st == EM_COPY && !atomic_load_explicit(&m->warm, memory_order_relaxed)) warm_part_put(c, actor, m);   // (a part in its warm-up: above)
    if (!off && !m->sw_on) {
        {   // (its target put back to the player it had: B.22)
            uint8_t back = atomic_exchange(&m->tgt_back, 0);
            uint32_t bfr = coop_sess_frame_no();
            if (back && st == EM_OWNED && bfr - m->two_try_frame >= TWO_WRITE_FRAMES) {   // (with two_choose's writes; phase 0 asks again while it lasts)
                uint8_t gv = m->grace_verb;
                m->two_try_frame = bfr, m->grace_verb = 0, m->grace_tgt = back;
                brain_hold(c, actor, m, "its target put back");
                m->grace_verb = gv;
            }
        }
        if (m->ai_bit && !is_off(st)) {   // (hidden here as a copy that got no calc: its AI's hide has no one else to end it, "The AI's hide")
            m->ai_bit = 0;
            if (st != EM_OWNED || !ai_hidden(m)) __atomic_fetch_or((uint32_t *)(uintptr_t)(actor + 0x444), 0x800000u, __ATOMIC_SEQ_CST);
        }
        if (st == EM_OWNED) two_choose(c, actor, m);   // (one owner, two targets: above)
        if (st == EM_OWNED && m->tex_keep) tex_step(c, actor, m, 0);   // (the ground's texture on a Talus taken over)
        else atomic_store(&m->two_choice, 0);   // (a choice is the owner's only, and none is kept past a change of role)
        en_hit_precalc(c, actor, m, 0);
        return;
    }
    int32_t ast = 0;
    if (!coop_rd(actor + COOP_ACTOR_STATE, &ast, 4) || ast < 2 || ast > 6) return;
    uint64_t x[31], sp = c->sp, pc = c->pc, body = main_body(actor);
    memcpy(x, c->x, sizeof x);
    if (!off) {   // it thinks again (S 4.8): the interrupt graph gets back what the writes took, the body moves again
        // (a take-over's controller and contact holder before the take's own writes, and again after them below: the
        // held-copy take-overs that fell through their floor, coop_enemy_fx.c en_fx_cc_dump. Log only, 60 take-overs of a
        // copy this game showed (take_slots: coop_enemy.c, set at the change of owner), within 2 s of it, each take once:
        // the take it was said for is kept by cell, so the cap counts take-overs, not passes)
        static _Atomic int said_cc;
        static uint64_t cc_said_take[4096];
        int cc_cell = (int)(m - en_map) & 4095;
        int cc_say = st == EM_OWNED && m->take_slots && m->take_ns && en_now() - m->take_ns < 2000000000ull && cc_said_take[cc_cell] != m->take_ns;
        if (cc_say) cc_said_take[cc_cell] = m->take_ns, cc_say = atomic_fetch_add(&said_cc, 1) < 60;
        if (cc_say) {
            int en_fx_cc_dump(uint64_t actor, char *out, int n);   // coop_enemy_fx.c
            char cd[400];
            en_fx_cc_dump(actor, cd, sizeof cd);
            rt_log("coop: en: take: %llx's contact before the take's writes: %s", (unsigned long long)actor, cd);
        }
        uint64_t ctrl, inst = inline_inst(actor, &ctrl);
        if (inst && m->sw_saved) {
            memcpy((void *)(uintptr_t)(inst + 0x90), &m->sw_qcount, 4), memcpy((void *)(uintptr_t)(inst + 0xd8), &m->sw_bits, 2);
            memcpy((void *)(uintptr_t)(ctrl + 0x19c), &m->sw_root, 4), memcpy((void *)(uintptr_t)(inst + 0xde), &m->sw_pend, 2);
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 12) rt_log("coop: en: switch: %llx thinks again: its interrupt graph gets back queue count %u, bits %x, root %d, pending root %d", (unsigned long long)actor, m->sw_qcount, m->sw_bits, (int)m->sw_root, (int)m->sw_pend);
        }
        en_hit_leave(actor, m);
        { void en_arm_cell_reset(int cell); en_arm_cell_reset((int)(m - en_map)); }   // (its open flight as a copy part judged: coop_enemy_arm.c)
        // A take-over starts from its old owner's last stated clips and clocks, put on its slots before its first own calc
        // as a copy's are each frame (slots_apply), whatever this game's copy last showed. A copy far from this game's
        // Link gets no calc (the fort Talus run, build/talus-on6: A's copy had 0 calc entries a second at 270 m and held
        // SleepForward_A at 69.97 while its owner stood up, turned and waited), and the take-over that came 0.1 s after
        // A's Link landed on it started from that lying pose: its tracked bodies crossed the gap in its first own
        // frames, the tester's fling's shape.
        {
            static __thread EnSlot tslot[EN_SLOT_N];
            int ton = 0, tn = 0;
            for (int tries = 0; st == EM_OWNED && tries < 4; tries++) {
                uint32_t s0 = atomic_load_explicit(&m->seq, memory_order_acquire);
                if (s0 & 1) continue;
                ton = m->take_slots, tn = m->show_nslot;   // (show_on is cleared at the change of owner: take_slots keeps it, coop_enemy.c)
                memcpy(tslot, m->show_slot, sizeof tslot);
                if (atomic_load_explicit(&m->seq, memory_order_acquire) == s0) break;
                ton = 0;
            }
            m->take_slots = 0;
            // (only on a first own calc within 0.5 s of the change of owner: one later starts from clips its old owner
            // has since left; the lead's review of 77816a86)
            if (ton && tn > 0 && en_now() - m->take_ns > 500000000ull) {
                static _Atomic int said_old;
                if (atomic_fetch_add(&said_old, 1) < 20) rt_log("coop: en: take: %llx's first own calc came %.2f s after its take-over: its old owner's clips not applied", (unsigned long long)actor, (double)(en_now() - m->take_ns) / 1e9);
                ton = 0;
            }
            if (ton && tn > 0) {
                slots_apply(c, actor, m, tslot, tn, 0, 0, coop_sess_frame_no(), NULL);   // (no carry at a take-over's start)
                static _Atomic int said_tc;
                if (atomic_fetch_add(&said_tc, 1) < 60)
                    rt_log("coop: en: take: %llx starts from its old owner's stated clips (slot 0 %08x at %.2f)", (unsigned long long)actor, (unsigned)tslot[0].cmd, tslot[0].c[tslot[0].cur < EN_CTRL_N ? tslot[0].cur : 0].clock);
            }
        }
        slots_release(actor, m);   // (its clips at their own rates again, before its first calc as this game's own)
        { void en_act_leave(Cpu *c, uint64_t actor, EnCell *m); en_act_leave(c, actor, m); }   // (its slots 1 to 4 left with None: coop_enemy_act.c)
        // (its body back to its own type, as it was before it was made static, not dynamic always: a clinging enemy's
        // body may hold its own type on the wall or ceiling, and the Horriblins and the wall Like Like dropped 1.7 to
        // 4 m at their release from the load hold, nothing else written, PLAN.md "A clinging enemy at its first claim")
        if (body && m->body_static) {
            int to = body_own(m);
            coop_guest_call(c, MOD_MAIN_BASE + FN_MOTION_TYPE, body, (uint64_t)to, 0, 0);
            static _Atomic int said_bt;
            char bn[48];
            if (to != 2 && atomic_fetch_add(&said_bt, 1) < 40) rt_log("coop: en: switch: %s %llx: its body back to its own motion type %d (not dynamic)", coop_actor_name(actor, bn, sizeof bn), (unsigned long long)actor, to);
        }
        if (st == EM_OWNED) cct_place(c, actor, m);   // (its controller given its owner's state, before its first calc as this game's: "The controller's state at a take-over")
        if (st == EM_OWNED) { void en_take_warp_arm(EnCell *m); en_take_warp_arm(m); }   // ("A take-over throws no one")
        if (st == EM_OWNED) { int en_shot_end_held(Cpu *c, uint64_t actor, const char *why); en_shot_end_held(c, actor, "taken over: its action starts afresh"); }   // (coop_enemy_shot.c, "A held shot at a change of owner")
        // (not of one taken over in its death, its owner gone: no brain of a dying enemy is started again, coop_enemy_hit.c)
        if (st == EM_OWNED && m->show_verb && !atomic_load_explicit(&m->orphan_frame, memory_order_relaxed)) {   // this game runs it from here: its brain goes on where its owner's was
            m->grace_verb = m->show_verb, m->grace_tgt = m->show_tgt, m->grace_frame = coop_sess_frame_no() + BRAIN_GRACE;
            mem_write(actor, m->show_mem, "the enemy taken over");
            discovered_give(c, actor, m);
            m->start_frame = 0;
            form_take(c, actor, m, 1);   // ("The form and the senses at a take-over")
            mv_write(c, actor, m, "the enemy taken over");
            bk_write(c, actor, m, "the enemy taken over");
            en_mode_write(actor, atomic_load(&m->en), "the enemy taken over");   // (its owner's mode: coop_enemy_mode.c)
            // The verb is asked with force even when the brain already holds it (the tester's Lynel play on 0c71f55f;
            // research enemy/gaps/R43-lynel-takeover-stall.md). A verb asked of a copy reaches its brain (BSA+0x58)
            // while this game's scheduler is turned away, and the scheduler's action-sequence tick (main+0x46edd4)
            // changes its running record only on the brain's change flag (BSA+0x24 bit 2) or once that record stops
            // reporting "running" [read, R43 2]. At the take-over the brain held its owner's verb already, so nothing
            // was asked and no flag was set: the record of the verb the copy's game last ran itself stayed in charge,
            // and the Lynel stood for 8 to 25 s with Move_Normal running and no new clip; in all 12 of the play's
            // take-overs, each that stood came after a verb forced on that game's copy since its scheduler last ran a
            // record of its own, and each without one went on at once [seen, R43 3]. Asked with force, the same verb
            // sets the flag (main+0xad9844; research R10 1c [read there, not again]), so this game's first tick as the
            // owner starts the owner's verb's sequences afresh, as its own game would at a verb change.
            // [likely: who clears bit 2 on a copy is not read, R43 2; the line below gives BSA+0x24 before and after
            // the call and the scheduler's running record, which settle it.]
            uint64_t bsa = brain_bsa(actor), sched = bsa ? bsa + 0x1a88 : 0, rec = sched ? coop_rd_ptr(sched + 0xb80) : 0;
            uint32_t f24a = 0, f24b = 0, vb = 0;
            uint8_t st6a8 = 0, rv = 0, rs = 0;
            if (bsa) coop_rd(bsa + 0x24, &f24a, 4), coop_rd(bsa + 0x58, &vb, 4), coop_rd(bsa + 0x26a8, &st6a8, 1), coop_rd(sched + 0xc26, &rs, 1);
            if (rec) coop_rd(rec + 0x11a, &rv, 1);
            // (only after a verb forced on the copy since this game last ran it, as R43's take-overs that stood: the
            // others went on at once, and their running record is this game's own)
            int forced = m->verb_forced, restarted = 0;
            // The scheduler's own stop, then start (research enemy/gaps/R52-ai-restart.md, layer 3; the hand play's cause
            // D: a take-over as the game's own restart, not one more restore): main+0xafb858(BSA+0x1a88) leaves and nulls
            // the running record and clears the status bytes BSA+0x26a8..+0x26ac, and main+0xa12ba4(BSA+0x1a88) starts
            // it again, so the next action-sequence tick (main+0x46edd4), finding no record, enters the brain's verb's
            // container afresh whatever the change flag says, and the record's start re-roots the interrupt graph
            // [read there]. It replaces R43's same-verb force (kept only as the fallback below) and makes the root
            // restore above moot. At every take-over with the graph started and no interrupt action under way (BSA+0x26a8
            // 0: a stop mid-interrupt would leave it half run [guess]): first made only after a verb forced on the copy
            // (R43 3), the Lynel-handover repro then stood 11.4 s after a take-over with none forced, its owner running
            // its animation at 61 a second at 0.00 m/s with the scheduler's record of the brain's own verb 12, status
            // 17, and the change flag clear [seen]: a record that runs and never moves on, whatever its verb. The
            // container's Leave and Enter run again and the move control plans anew [read there].
            // (one more restart, never one fewer: this game's BSA+0x26a8 on a copy is left from when this game last ran
            // the enemy, so a 1 may be stale. A Flux Construct taken back with it at 1 from an InterruptSmash of its own
            // here, which its owner had long left, was never restarted and stood in that reaction the whole tour,
            // build/night-moves/Zonau_BlockMaster_D. When its owner's newest Act action, heard within 2.5 s, is no
            // interrupt (coop_enemy_fx.c en_fx_owner_act_interrupt), it is restarted all the same; a 0 restarts as before,
            // whatever the owner says, since a copy seldom sets the byte (act_call asks a told request without its
            // interrupt bit) and a take-over with none restarted brings back the stall above.)
            char oan[40] = "";
            int oin = -2;
            {   // (asked at every take-over, which lets the old owner's word go, so a later take never judges by it)
                int en_fx_owner_act_interrupt(uint64_t actor, int cell0, char *nm, size_t n);
                int o = en_fx_owner_act_interrupt(actor, (int)(m - en_map), oan, sizeof oan);
                if (bsa && st6a8 != 0) oin = o;
                else oan[0] = 0;
            }
            int stale = oin == 0;
            {
                static _Atomic int said_d;
                if (bsa && st6a8 != 0 && atomic_fetch_add(&said_d, 1) < 60)
                    rt_log("coop: en: brain: %llx take-over with this game's BSA+0x26a8 at %u: %s (its owner's newest Act action %s)", (unsigned long long)actor, st6a8,
                           !m->graph_started ? "not restarted, its graph not started" : stale ? "restarted, the byte stale" : oin == 1 ? "not restarted, its owner in an interrupt" :
                           "not restarted, its owner's word not heard", oan[0] ? oan : "-");
            }
            if (bsa && m->graph_started && (st6a8 == 0 || stale)) {   // (every take-over: the repro's stall came after one with no verb forced, see below)
                coop_guest_call(c, MOD_MAIN_BASE + 0xafb858, bsa + 0x1a88, 0, 0, 0);
                coop_guest_call(c, MOD_MAIN_BASE + 0xa12ba4, bsa + 0x1a88, 0, 0, 0);
                restarted = 1;
            }
            tl_brain_same = forced && !restarted;   // (the fallback: mid-interrupt, the same verb asked with force)
            int tl_brain_same_was = tl_brain_same;
            brain_hold(c, actor, m, "taken over");
            tl_brain_same = 0, m->verb_forced = 0;
            if (restarted) resume_arm(c, actor, m, bsa);
            if (restarted) { void en_seq_take_arm(int cell); en_seq_take_arm((int)(m - en_map) & 4095); }   // (its Sequentials resume their old owner's steps: coop_enemy_seq.c)
            { static int tp = -1; if (tp < 0) tp = cfg_get("TOTK_COOP_EN_TEST_POSE") != NULL; if (tp) m->tk_probe = 6; }   // (test: the first frames' log above)
            if (bsa) coop_rd(bsa + 0x24, &f24b, 4);
            static _Atomic int said_t;
            if (atomic_fetch_add(&said_t, 1) < 60)
                rt_log("coop: en: brain: %llx taken over: verb %u (its owner's %u)%s, BSA+0x24 %08x -> %08x, +0x26a8 %u; the scheduler's running record %llx of verb %u, its status %u",
                       (unsigned long long)actor, vb, m->show_verb, restarted ? ", its scheduler stopped and started again" : forced && tl_brain_same_was ? ", a verb forced on the copy since: asked again" : "", f24a, f24b, st6a8, (unsigned long long)rec, rv, rs);
            tl_grace_bsa = brain_bsa(actor), tl_grace_actor = actor, tl_grace_verb = m->grace_verb;
        }
        if (cc_say) {   // (and after them: its body's type, the controller's state and place, and the brain's restart)
            int en_fx_cc_dump(uint64_t actor, char *out, int n);   // coop_enemy_fx.c
            char cd[400];
            en_fx_cc_dump(actor, cd, sizeof cd);
            rt_log("coop: en: take: %llx's contact after the take's writes: %s", (unsigned long long)actor, cd);
        }
        {   // It is drawn again, with what it holds: the game that takes an enemy over when its owner left or paused may get
            // it unseen, and its own graphs would not know to show it.
            uint64_t who[1 + EN_EQ_N * 2], eu = coop_rd_ptr(en_comps(actor) + 0x230);
            int nw = 0;
            uint8_t zero = 0;
            who[nw++] = actor;
            for (int k = 0; eu && k < EN_EQ_N; k++) {
                uint64_t ref = coop_rd_ptr(eu + 0x20 + (uint64_t)k * 0x18 + 8), w = ref ? coop_rd_ptr(ref + 0x40) : 0;
                if (!w) continue;
                who[nw++] = w;
                uint64_t wc = coop_rd_ptr(en_comps(w) + 0x208), aref = wc ? coop_rd_ptr(wc + 0xb0 + 8) : 0, att = aref ? coop_rd_ptr(aref + 0x40) : 0;
                if (att) who[nw++] = att;
            }
            for (int k = 0; k < nw; k++) {
                uint64_t gmc = coop_rd_ptr(en_comps(who[k]) + 0x280);
                uint8_t hm = 0;
                if (!gmc || !coop_rd(gmc + 0x9d, &hm, 1) || !hm) continue;
                memcpy((void *)(uintptr_t)(gmc + 0x9d), &zero, 1);
                __atomic_fetch_or((uint32_t *)(uintptr_t)(gmc + 0xac), 0x200u, __ATOMIC_SEQ_CST);
            }
            // (its AI had hidden it: it stays hidden as its AI's own node left it, by bit 23, until its AI shows it; or shown.
            // The bit was set here until this, drawing a hidden one; its request is taken at the change of owner, coop_enemy.c)
            uint32_t *dw = (uint32_t *)(uintptr_t)(actor + 0x444);
            if (st == EM_OWNED && ai_hidden(m)) __atomic_fetch_and(dw, ~0x800000u, __ATOMIC_SEQ_CST);
            else if (ai_shown(m) || m->ai_bit) __atomic_fetch_or(dw, 0x800000u, __ATOMIC_SEQ_CST);
            m->ai_bit = 0;
        }
        bur_release(c, actor, m);   // ("A buried enemy")
        gauge_apply(actor, m, 1);   // ("A hidden life gauge")
        if (st == EM_OWNED && m->show_tex) m->tex_keep = m->show_tex, m->tex_put = 0;   // ("The ground's texture on a Talus")
        m->sw_on = m->sw_saved = m->body_static = m->pinned = m->body_type0 = 0;
        memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
        return;
    }
    { void en_pose_copy_precalc(uint64_t actor, EnCell *m); en_pose_copy_precalc(actor, m); }   // (test: coop_enemy_pose.c)
    if (m->end_hold && atomic_load(&m->en) < 0) { void en_hit_end_hold(Cpu *c, uint64_t actor, EnCell *m); en_hit_end_hold(c, actor, m); }   // (ended as its owner did: its death's signal, coop_enemy_hit.c)
    if (!m->sw_on && st == EM_COPY) { int en_shot_end_held(Cpu *c, uint64_t actor, const char *why); en_shot_end_held(c, actor, "become a copy: its own action stops"); }   // (coop_enemy_shot.c, "A held shot at a change of owner")
    m->sw_on = 1;
    if (st == EM_COPY) m->tex_keep = 0;
    four_writes(actor, m);
    int perf_now = ev_performing(actor);
    if (perf_now && m->ev_perf == 1 && coop_sess_frame_no() - m->ev_since > EV_CAP) {   // (performed EV_CAP: its owner's again until it stops)
        m->ev_perf = 2, m->ev_ease = 1, m->ho_arm = 1;
        atomic_fetch_add(&n_ev_cap, 1);
        ev_counts_say("performed five minutes: follows its owner again until its event ends", actor);
    }
    if (perf_now && m->ev_perf != 2) {   // its game's event drives it: not its owner's place, clips or brain ("A copy in a story event")
        if (!m->ev_perf) {
            m->ev_perf = 1, m->ev_since = coop_sess_frame_no();
            if (body && m->body_static) coop_guest_call(c, MOD_MAIN_BASE + FN_MOTION_TYPE, body, (uint64_t)body_own(m), 0, 0), m->body_static = 0;
            ev_counts_say("plays its part in this game's event: its owner's state waits", actor);
        }
        atomic_fetch_add(&n_ev_frames, 1);
        memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
        return;
    }
    if (m->ev_perf == 1) m->ev_perf = 0, m->ev_ease = 1, m->ho_arm = 1, atomic_fetch_add(&n_ev_resumes, 1), ev_counts_say("left its event: eased onto its owner's stream", actor);
    else if (m->ev_perf == 2 && !perf_now) m->ev_perf = 0;   // (its capped event over)
    // A copy holds its owner's brain verb and battle target all the time, not only when it is taken over (B.21): the verb
    // asked with force runs the game's own procedures for it (in battle: the head's look-at at target slot 0), and slot
    // 0 names this game's actor of the player its owner's enemy fights. Only at a change.
    if (m->show_verb) m->grace_verb = m->show_verb, m->grace_tgt = m->show_tgt, brain_hold(c, actor, m, "a copy");
    noticed_hold(c, actor, m);
    if (body && !m->body_static) m->body_type0 = (uint8_t)(body_type(body) + 1), coop_guest_call(c, MOD_MAIN_BASE + FN_MOTION_TYPE, body, 0, 0, 0), m->body_static = 1;
    // What to show: phase 0 wrote it whole under the sequence.
    float pos[3], quat[4];
    static __thread EnSlot slot[EN_SLOT_N];
    int on = 0, nslot = 0, hold = 0, tele = 0;
    int64_t sns = 0;
    C0Carry c0 = {0};
    for (int tries = 0; tries < 4; tries++) {
        uint32_t s0 = atomic_load_explicit(&m->seq, memory_order_acquire);
        if (s0 & 1) continue;
        on = m->show_on, nslot = m->show_nslot, hold = m->show_hold, tele = m->show_teleport, sns = m->show_sns;
        memcpy(pos, m->show_pos, 12), memcpy(quat, m->show_quat, 16), memcpy(slot, m->show_slot, sizeof slot);
        c0.pcmd = m->show_pcmd0, c0.key = m->show_c0key, c0.cseq = m->show_cseq0, c0.pfr = m->show_pfr0;   // (with the slots: slots_apply's carry)
        memcpy(c0.sclk, m->show_ndc, sizeof c0.sclk);   // (and their stated clocks: slots_apply's fall test)
        if (atomic_load_explicit(&m->seq, memory_order_acquire) == s0) break;
        on = 0;
    }
    if (st == EM_COPY && on) {
        if (m->pinned == 2) {   // was it where it was put a frame ago?
            float p[3];
            if (coop_rd(actor + COOP_ACTOR_POS, p, 12)) {
                float dx = p[0] - m->pin[0], dy = p[1] - m->pin[1], dz = p[2] - m->pin[2];
                if (dx * dx + dy * dy + dz * dz > 0.05f * 0.05f) {
                    atomic_fetch_add_explicit(&m->n_off, 1, memory_order_relaxed);
                    // (something made it move again)
                    if (body && body_type(body) != 0) coop_guest_call(c, MOD_MAIN_BASE + FN_MOTION_TYPE, body, 0, 0, 0);
                }
            }
        }
        if (!coop_mount_precalc_ride(c, actor, m)) {   // (a rider seated on a horse here is placed by its seat: coop_mount.c)
            ho_ease(actor, m, pos, quat, tele & 2);
            put(c, actor, pos, quat);
            memcpy(m->pin, pos, 12), memcpy(m->pin + 3, quat, 16), m->pinned = 2;
        } else m->pinned = 0;
        mv_write(c, actor, m, "the copy, before its clips");   // (its owner's way of moving first: it picks the clip a command plays)
        tex_step(c, actor, m, 1);   // (the ground's texture on a Talus)
        { char an[48]; coop_actor_name(actor, an, sizeof an); mat_write(c, actor, m, an); stal_head_follow(c, actor, m, an); holder_kid_follow(c, actor, m, an); part_sleep_follow(c, actor, m, an); part_wake_follow(c, actor); bb_write(c, actor, m, an); hitb_write(c, actor, m, an); bur_write(c, actor, m, an); devon_write(c, actor, m, an); boss_gear_write(c, actor, m, an); { void en_flock_write(Cpu *c, uint64_t actor, int cell); en_flock_write(c, actor, (int)(m - en_map)); } }   // (its owner's part materials, an arm or a head; and the values its kind's applying unit reads)
        { void en_hsm_copy(uint64_t actor, EnCell *m); en_hsm_copy(actor, m); }   // (its owner's head-shot mask: coop_enemy_hit.c)
        gear_write(c, actor, m);   // (a quadruped's gear and turn, before its clips)
        nohit_apply(c, actor, m);  // (its owner's AI's no-hit and perception)
        gauge_apply(actor, m, 0);  // ("A hidden life gauge")
        shark_apply(c, actor, m);  // (a Mucktorok's shark asleep or unbound as its owner's)
        seen_tick(c, actor, m);    // (this game's camera seeing it, to its owner: "Any player's camera")
        slow_tick(actor, m);       // (this game's slow motion on it, to its owner: "A slow asked of the owner")
        bk_write(c, actor, m, "the copy, before its clips");   // (its owner's bound keys: the branches its tree takes)
        ak_write(c, actor, m);   // (its owner's node-written animation floats: a swing's direction, a thrust's reach)
        slots_apply(c, actor, m, slot, nslot, hold, sns, coop_sess_frame_no(), &c0);
        coop_mount_precalc(c, actor, m);
        for (int k = 0; k < EN_EQ_N; k++) {
            // What the owner's enemy holds and the copy does not (a weapon fetched again, one picked up) the copy is given by
            // the game's own equipment create, called as coop_players.c give_gear calls it for a stand-in: in the hand,
            // default life, no fused attachment. At most one create in two seconds.
            uint32_t want = atomic_exchange_explicit(&m->eq_make[k], 0, memory_order_relaxed);
            const char *wn = want ? name_of(want) : NULL;
            // (what an enemy can hold: never a player, a character, another enemy or a chest, whatever name the owner states)
            static const char *const no_eq[] = {"Player", "Npc", "Enemy_", "Animal_", "Horse_", "TBox_", "Dgn", "Miasma", "Armor_"};
            for (size_t j = 0; wn && j < sizeof no_eq / sizeof *no_eq; j++) if (!strncmp(wn, no_eq[j], strlen(no_eq[j]))) wn = NULL;
            if (wn && !eq_slot_takes(k, wn)) wn = NULL;   // (slot 7: an Octorok's thing)
            uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230);
            uint32_t fr = coop_sess_frame_no();
            // The create's second argument is an equipment kind, not the holder's slot: the game's own node
            // OneShotEquipAndAttachmentByLevelSensor passes 8 for a shield and 7 for a bow (main+0x25237d8, 0x25238d4),
            // the stand-in's gear the same table (coop_players.c coop_gear_slot), and 0 for a weapon. Asked by slot (4,
            // 3), a create was accepted and never filled the slot: the Guard's bow and the Dark's shield of steps 2 and 3
            // (research R36 2). Slots with no kind read are not made.
            // (eq_kind: all eight written, since a missing one would read 0, a weapon)
            int kind = eq_kind_of(k);
            // ("A dropped weapon, once") the copy's own weapon of that name, which it let go of by its owner's word and which
            // lies here in no hand, is picked up rather than a second made by name: its owner's enemy took its own back
            // before this game had its ENM_PICK (build/survey-droppick: a Bokoblin's let-go, its pick-up 2.5 s on, this
            // slot check first, and a second Weapon_Sword_108 made in game A)
            if (wn && k == 0 && m->own_drop && fr - m->own_drop_frame < 1200) {
                uint64_t od = m->own_drop;
                int32_t os = 0;
                char on[48] = "";
                // (alive and still the same actor: in build/survey-droppick4 game A the drop's address held a MergedActorD100
                // by then, "another name", and a sword was made by name while the copy held nothing)
                uint32_t oid = 0;
                int live = coop_rd(od + COOP_ACTOR_STATE, &os, 4) && os >= 2 && os <= 6 && coop_rd(od + 0x10, &oid, 4) && oid == m->own_drop_id;
                int mine = live && equip_held(eu, 0) == od, held_now = live && !mine && coop_enemy_in_hand(od, 0);
                int same = live && !strcmp(coop_actor_name(od, on, sizeof on), wn);
                // (kept while the copy's own slot 0 still holds it, its let-go not done; tried once otherwise)
                if (!mine) m->own_drop = 0;
                if (live && !mine && !held_now && same && pick_lying(c, actor, od, 1)) {
                    void coop_enemy_drop_count(int k);
                    coop_enemy_drop_count(3);
                    m->eq_made_frame = fr;
                    continue;
                }
                static _Atomic int said_od;
                if (atomic_fetch_add(&said_od, 1) < 30)
                    rt_log("coop: en: equip: the copy %llx's own dropped %s %llx not picked up for its owner's %s: %s", (unsigned long long)actor, on[0] ? on : "?", (unsigned long long)od, wn,
                           !live ? "gone" : mine ? "still held in the copy's slot 0" : held_now ? "in another hand here" : !same ? "another name" : "the pick-up refused");
                if (mine) continue;
            }
            // (nor while a pick-up its owner's game told is waiting: the block below picks up the weapon lying here. In one net
            // tick the ENM_PICK receive sets eq_pick_frame, the equipment follow (every 16 frames an enemy, en_copy_phase0)
            // then asks this slot check because of it, and en_fx_phase0 names the weapon (pick_actor) last; this pre-calc
            // runs on the actor's thread, during the tick as well, so it may see the ask before the weapon is named. For
            // 10 frames after a told pick-up the ask is dropped; the follow's next look, 16 frames on at most, asks again only
            // while the copy still holds nothing, and then a weapon not found here is made by name. With the create first a
            // copy took a second sword by name and then the lying one: build/survey-droppick, eight times in game A;
            // build/survey-droppick2, waiting for pick_actor alone, 24 times in game B)
            uint32_t pkf = atomic_load_explicit(&m->eq_pick_frame, memory_order_relaxed);
            if (wn && (atomic_load_explicit(&m->pick_actor, memory_order_relaxed) || (pkf && fr - pkf < 10))) continue;
            // (and, after the copy let go of its own by its owner's word, for 60 frames from the first ask since, unless a
            // pick-up was told meanwhile: its owner's enemy holding a weapon again reached this game before the ENM_PICK that
            // says which lying one it took (build/survey-droppick3, game A: the copy 15d98f560 given Weapon_Sword_103 by name,
            // the pick-up told 49 lines on, the picked sword out of the slot again as the create came through, the slot empty
            // a second on and a third sword made). A weapon fetched again, with no pick-up, is made a second later.)
            if (wn && k == 0 && m->own_drop_frame && fr - m->own_drop_frame < 1200 && !(pkf && (int32_t)(pkf - m->own_drop_frame) > 0)) {
                if ((int32_t)(m->own_ask_frame - m->own_drop_frame) <= 0) m->own_ask_frame = fr | 1;
                if (fr - m->own_ask_frame < 60) continue;
            }
            // (and never into a slot that holds something now, read as the follow reads it: an ask from before a pick-up
            // just made)
            if (wn && equip_held(eu, k)) continue;
            if (!wn || !eu || kind < 0 || fr - m->eq_made_frame < 120 || m->eq_tries[k] >= 2) continue;
            // Not again while this code's last create for the slot is in flight (eq_create_state), for up to 10 s: a
            // create first cancels the kind's pending record, and in the step 4a runs every second create of a
            // Bokoblin's sword cancelled the first 2 s on, so the slot filled only 1 to 3 s after the second.
            EqCreate was;
            int known = eq_create_state(actor, kind, &was);
            if (known && eq_create_pending(&was) && (atomic_load(&m->eq_pend) >> k & 1) && fr - m->eq_try_frame[k] < 600) continue;
            m->eq_made_frame = fr, m->eq_tries[k]++, m->eq_try_frame[k] = fr;
            if (m->eq_tries[k] == 1) m->eq_first_frame[k] = fr;
            for (int j = 0; j < 2; j++) {
                uint8_t *st = m->eq_str[j];
                memset(st, 0, 0x60);
                const char *an = m->eq_att[k] ? name_of(m->eq_att[k]) : NULL;   // (what is fused to its owner's: the create's seventh argument)
                snprintf((char *)st + 0x10, 0x40, "%s", j ? an ? an : "" : wn);
                uint64_t tp = (uint64_t)(uintptr_t)(st + 0x10);
                int32_t cap = 0x40;
                memcpy(st, &tp, 8), memcpy(st + 8, &cap, 4);
            }
            uint64_t sp0 = c->sp, sp = (sp0 - 0x100) & ~0xfull;
            uint64_t stack[6] = {0, 0, 0, (uint64_t)(uint32_t)-1, 0, (uint64_t)(uint32_t)-1};   // arguments 9 to 14
            memcpy((void *)(uintptr_t)sp, stack, sizeof stack);
            c->sp = sp;
            // (the equipment user's flag word +0x4600: bit 0x200000000000 is set when a create request failed, research
            // G8 3.2; logged before and after, since the create may finish later, when the next try's line shows it)
            uint64_t fw0 = 0, fw1 = 0;
            coop_rd(eu + 0x4600, &fw0, 8);
            uint64_t r = rt_call(c, MOD_MAIN_BASE + 0xaf100c, 8, eu, (uint64_t)kind, (uint64_t)(uintptr_t)m->eq_str[0], (uint64_t)1, (uint64_t)(uint32_t)-1,
                                 (uint64_t)(uint32_t)-1, (uint64_t)(uintptr_t)m->eq_str[1], (uint64_t)1);
            c->sp = sp0;
            coop_rd(eu + 0x4600, &fw1, 8);
            // (with the copy's slot-0 clip then, and the create's bookkeeping before and after, eq_create_state. The clip
            // is not what decides: a create in Pickup_R filled in 0.27 s on a copy in the full body, fourth step 4a run;
            // the slots that stayed empty were on copies in the reduced body, the update block below.
            // The look logs when the slot fills, or that it is still empty a second on and then 10 s on: eq_watch)
            char pcmd[40] = "";
            int pcur = 0;
            float pclk = -1;
            uint64_t psl = anim_slot(anim_g(actor), 0), pctx = psl ? anim_ctx(psl, &pcur) : 0;
            if (psl) anim_cmd(psl, pcmd, sizeof pcmd);
            if (pctx) coop_rd(pctx + 0x68, &pclk, 4);
            atomic_fetch_or(&m->eq_watch, (uint8_t)(1u << k)), m->eq_said &= (uint8_t)~(1u << k);
            if (r & 1) atomic_fetch_or(&m->eq_pend, (uint8_t)(1u << k));
            char wt[160] = "-", nt[160] = "-";
            EqCreate now;
            if (known) eq_create_text(&was, wt, sizeof wt);
            if (eq_create_state(actor, kind, &now)) eq_create_text(&now, nt, sizeof nt);
            rt_log("coop: en: equip: the copy %llx is given %s in slot %d, as its owner's enemy holds (the create answered %llx; try %d; the create-failed bit %s before, %s after; its slot-0 clip %s at %.1f; before: %s; after: %s)", (unsigned long long)actor, wn, k, (unsigned long long)r, m->eq_tries[k],
                   fw0 & 0x200000000000ull ? "set" : "clear", fw1 & 0x200000000000ull ? "set" : "clear", pcmd[0] ? pcmd : "-", (double)pclk, wt, nt);
            break;
        }
        {   // A create of this code's still in flight, on a copy whose calc takes the reduced body: the equipment user's
            // update (main+0x619fa0, eq_create_state) is made here, once a frame, as clip_drive makes AS_update. Seen,
            // not read: in the step 4a runs every create of a copy's sword that stayed empty past a second was made while
            // the copy took the reduced body every frame (60 a second, LOD +0xb6 40), and each such slot filled only
            // around the second the copy left it; every create on a copy in the full body filled within 0.6 s (the four
            // step 4a runs, play2, play3). The update is not the only way to the equip main+0x4997c0: the calc reaches
            // it through main+0x44e860, and main+0x1b6e898 calls it. The update itself has three callers: the vtable entry
            // main+0xb5aa84, main+0x619ccc and main+0x896190 (the lifted code's direct calls, tools/coop/callers.py). What runs that entry, and whether the reduced body skips it, were not read. Should the game make the
            // update in that frame as well, the second moves nothing: each state moves once (1 to 2, 2 to done).
            uint8_t pend = atomic_load(&m->eq_pend);
            uint64_t eu = pend ? coop_rd_ptr(en_comps(actor) + 0x230) : 0;
            int any = 0, red = 0;
            for (int k = 0; eu && k < EN_EQ_N; k++) {
                EqCreate s;
                if (!(pend >> k & 1)) continue;
                if (!eq_create_state(actor, eq_kind_of(k), &s) || !eq_create_pending(&s)) { atomic_fetch_and(&m->eq_pend, (uint8_t)~(1u << k)); continue; }
                any = 1, red = s.red;
            }
            if (any && red) {
                uint64_t sp0 = c->sp;
                c->sp = (sp0 - 0x100) & ~0xfull;
                rt_call(c, MOD_MAIN_BASE + 0x619fa0, 8, eu, 0, 0, 0, 0, 0, 0, 0);
                c->sp = sp0;
                atomic_fetch_add_explicit(&m->eq_drives, 1, memory_order_relaxed);
            }
        }
        {   // Drawn or put away as its owner's (B.11): its owner's AI's draws and put-aways (en_dp_owner, STATE's dp), made
            // once for each by the game's own call main+0x4f59ec(equipment user, slot, 1 draw | 2 sheathe): one call for
            // each slot whose two bits in the word changed since the word last acted on, with the mode its draw bit says.
            // Until PLAN.md step 6.2 this judged by the slot's state byte +0x4620 + slot, its owner's against its own, which
            // holds only for a moment (facts/enemies.md 10.1): it never acted in the camp runs, and in the survey's runs the
            // replay families' copies made none of their owners' draws and put-aways (Lizalfos 0 of 26).
            //
            // The first state this copy shows: its calls came before this game showed the enemy, so the word is noted, and
            // each slot whose owner's last call was a draw while its last here was none or a put-away (dp_here) is drawn
            // then, when it holds a thing here. In the seventh survey the Boss_Middle's owner in B drew its horn 0.17 s
            // before A made the enemy and A's load put it away; A's copy made no draw until the owner's put-away 2.9 s on
            // [read: both records], playing UseHorn with it [guess: the horn put away meanwhile; the shown byte reads 1 in
            // both games throughout, so the record does not say where it sat]. A clear draw bit is no sign (a put-away and no call read the same),
            // so no put-away is made there. [guess: a slot whose load draws it calls the draw too, as the records'
            // loads did (main+0x4f4038), so dp_here says it.]
            //
            // A copy whose owner's actions the layer runs (coop_enemy_act.c en_act_runs) follows the word too, and its own
            // Drawn and Sheathed actions' call is refused (en_act_refuse), so it draws once. Their graphs
            // (Bokoblin.action.drawn.module, sheathed.module) play the clip and make the call only on a graph tick at which
            // QueryASGetTriggerEvent reads the clip's one-frame trigger, the slot's trigger words (E+0x30) that every AS
            // update rebuilds [read: the graphs, research G5 3.1]. A copy's graph ran 8 or 9 times a second while the mod
            // drove its clip through the 0xc4 mask, so the trigger mostly came and went between two ticks [guess: that
            // this is how it is missed; the ticks against the triggers are not logged]: in the seventh survey the
            // Guard_Middle's copy in A ran Drawn for 6 s, its clip crossing the owner's draw point (DrawHorn clock 6) by
            // play once (A's frame lines, at 90658.40) and by its clock written, and drew nothing, its Sheathed nothing, and B's copy drew nothing at 90746; in the fourth one drew 0.85 and 0.98 s
            // late [read: both records and logs]. [guess: a copy that stays one while its
            // enemy goes from one owner to another, which needs a third game, compares two owners' words and makes a
            // call for each slot they differ in; two games never do, as the old owner becomes the copy and notes the new
            // owner's first word.]
            uint16_t w = m->show_dp;
            int en_act_replaces(uint64_t actor, char what), en_act_runs(uint64_t actor);   // coop_enemy_act.c
            extern __thread int coop_check_by_sync;   // coop_check.c: the record marks this call the sync's
            static _Atomic int said;
            if (!m->dp_have && atomic_load_explicit(&m->seq, memory_order_acquire) != m->dp_mark) {   // (a state shown since it became a copy)
                m->dp_have = 1, m->dp_seen = w;
                uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230);
                uint16_t here = atomic_load_explicit(&m->dp_here, memory_order_relaxed);
                for (int k = 0; eu && k < EN_EQ_N; k++) {
                    if (!((w >> (2 * k + 1)) & 1) || ((here >> (2 * k + 1)) & 1) || !equip_held(eu, k)) continue;
                    coop_check_by_sync = 1;
                    uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + 0x4f59ec, eu, (uint64_t)k, 1, 0);
                    coop_check_by_sync = 0;
                    if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: equip: the copy %llx draws what its slot %d holds: its owner's first stated word %04x has it drawn, this game's last call no draw (its word %04x; answered %llu)", (unsigned long long)actor, k, w, here, (unsigned long long)(r & 1));
                }
            }
            else if (m->dp_have && w != m->dp_seen) {
                uint16_t was = m->dp_seen;
                m->dp_seen = w;
                uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230);
                for (int k = 0; eu && k < EN_EQ_N; k++) {
                    if (!(((w ^ was) >> 2 * k) & 3)) continue;
                    int mode = (w >> (2 * k + 1)) & 1 ? 1 : 2;
                    coop_check_by_sync = 1;
                    uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + 0x4f59ec, eu, (uint64_t)k, (uint64_t)mode, 0);
                    coop_check_by_sync = 0;
                    if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: equip: the copy %llx %s what its slot %d holds, as its owner's (its word %04x; answered %llu)", (unsigned long long)actor, mode == 1 ? "draws" : "puts away", k, w, (unsigned long long)(r & 1));
                }
            }
        }
        {   // What a slot holds is shown or not as its owner's (B.34), written as the game's setter does: the byte and the
            // command bit, which the equipment user's own calc then acts on. Not for a copy whose family's actions
            // replace it (coop_enemy_act.c en_act_replaces, letter `s`, PLAN.md step 5: its graphs have no
            // EquipmentUserRequestSetVisible node, and the draw and put-away write the byte, made by the draw replay
            // above since the seventh survey, by its own Drawn and Sheathed actions before): each write it would have
            // made is logged instead, and check.py's "shown" judges it.
            uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230);
            int en_act_replaces(uint64_t actor, char what);   // coop_enemy_act.c
            int replaced = -1;   // (looked up only once a slot differs)
            for (int k = 0; eu && k < EN_EQ_N; k++) {
                uint8_t want = m->eq_state[k], own = 0;
                uint64_t sl = eu + 0x570 + (uint64_t)k * 0x100, ref = coop_rd_ptr(eu + 0x20 + (uint64_t)k * 0x18 + 8);
                if (!(want & 0x40) || !ref || !coop_rd_ptr(ref + 0x40) || !coop_rd(sl + 0xf4, &own, 1) || !own == !(want & 0x80)) continue;
                uint8_t v = want & 0x80 ? 1 : 0;
                if (replaced < 0) replaced = en_act_replaces(actor, 's');
                if (replaced) {   // (none was expected: a run that logs this line had a slot shown otherwise than its owner's)
                    static _Atomic int said;
                    if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: equip: step 5: the copy %llx's slot %d is %s, its owner's %s: not written", (unsigned long long)actor, k, own ? "shown" : "hidden", v ? "shown" : "hidden");
                    continue;
                }
                memcpy((void *)(uintptr_t)(sl + 0xf4), &v, 1);
                __atomic_fetch_or((uint32_t *)(uintptr_t)(sl + 0xf0), 0x200u, __ATOMIC_SEQ_CST);
                static _Atomic int said;
                if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: equip: the copy %llx %s what its slot %d holds, as its owner's", (unsigned long long)actor, v ? "shows" : "hides", k);
            }
        }
        if (atomic_load_explicit(&m->throw_due, memory_order_acquire)) {   // its owner's enemy threw what this slot holds: the same throw, by the game's own call (main+0x1b73be4)
            // (the let-go and the throw read their request to +0x67, main+0x1b738e4: the owner's first 0x30 bytes, the
            // rest zero, not the thread's memory past a 0x30-byte buffer)
            static __thread _Alignas(16) uint8_t req[0x70];
            memset(req, 0, sizeof req);
            memcpy(req, m->throw_req, 0x30);
            int slot = m->throw_slot, dropped = m->throw_drop;
            uint64_t x3 = m->throw_x3, x4 = m->throw_x4;
            m->throw_drop = 0;
            atomic_store_explicit(&m->throw_due, 0, memory_order_release);
            uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230), ref = eu ? coop_rd_ptr(eu + 0x20 + (uint64_t)slot * 0x18 + 8) : 0, held = ref ? coop_rd_ptr(ref + 0x40) : 0;
            if (eu && held && dropped) {   // ("A dropped weapon, once": the copy's own falls where its owner's enemy let go)
                char hn[40] = "";
                uint64_t r = rt_call(c, MOD_MAIN_BASE + 0x1b738e4, 5, eu, (uint64_t)(uintptr_t)req, (uint64_t)slot, x3, x4);
                void coop_obj_adoptable(uint64_t a);   // coop_players.c: paired with the owner's object of it when that comes
                void coop_enemy_drop_count(int k);
                coop_obj_adoptable(held);
                m->own_drop = held, m->own_drop_frame = coop_sess_frame_no();
                if (!coop_rd(held + 0x10, &m->own_drop_id, 4)) m->own_drop_id = 0;
                coop_enemy_drop_count(0);
                rt_log("coop: en: equip: the copy %llx drops its own %s (slot %d), as its owner's enemy did (the call answered %llx): kept for the owner's object of it", (unsigned long long)actor, coop_actor_name(held, hn, sizeof hn), slot, (unsigned long long)r);
            } else if (eu && held) {
                void en_loot_thrown(uint64_t actor);   // coop_enemy_loot.c: this game's own flying copy, gone when it rests
                char hn[40] = "";
                en_loot_thrown(held);
                uint64_t r = rt_call(c, MOD_MAIN_BASE + 0x1b73be4, 5, eu, (uint64_t)(uintptr_t)req, (uint64_t)slot, x3, x4);
                rt_log("coop: en: equip: the copy %llx throws its %s (slot %d), as its owner's enemy did (the call answered %llx)", (unsigned long long)actor, coop_actor_name(held, hn, sizeof hn), slot, (unsigned long long)r);
            }
        }
        att_precalc(c, actor, m);   // (a placed device fused to its weapon, when on: "A placed device")
        uint8_t drop = atomic_exchange_explicit(&m->eq_drop, 0, memory_order_relaxed);
        for (int k = 0; drop && k < EN_EQ_N; k++) {
            // What the owner's enemy no longer holds (dropped, broken, knocked away) the copy's is rid of: the held actor is
            // deleted by request, as coop_ctn.c part_delete asks (a ready actor with its lock object). The owner's
            // dropped thing itself is a world object and the object mirror's.
            if (!(drop >> k & 1)) continue;
            uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230), ref = eu ? coop_rd_ptr(eu + 0x20 + (uint64_t)k * 0x18 + 8) : 0, held = ref ? coop_rd_ptr(ref + 0x40) : 0;
            int32_t hs = 0;
            if (!held || !coop_rd(held + COOP_ACTOR_STATE, &hs, 4) || hs < 2 || hs > 6 || !coop_rd_ptr(held + 0x1a8)) continue;
            if (held == m->own_drop && coop_sess_frame_no() - m->own_drop_frame < 60) continue;   // (dropped by its owner's word this second: on its way out of the hand)
            char hn[40] = "";
            // (this code's delete, not told to the others as destroyed: the owner's dropped thing is a loose object
            // there, and told, the owner's game destroyed it; the first camp play, PLAN.md step 4a)
            void coop_deleted_here(uint64_t a);   // coop_players.c
            coop_deleted_here(held);
            uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, held, 0, 0, 0);
            rt_log("coop: en: equip: the copy %llx lets go of its %s (slot %d): its owner's enemy holds nothing there (the delete answered %llu)", (unsigned long long)actor, coop_actor_name(held, hn, sizeof hn), k, (unsigned long long)(r & 1));
        }
        {   // ("A dropped weapon, once") its owner's enemy picked up a weapon lying here: this game's own is picked up by
            // the copy with the game's call (main+0x1d71dfc(&its reference, the picker, the owner's w2)), not deleted and
            // made again by name in the copy's hand
            // (a weapon already in a hand, such as the copy's own taken up by the slot check above, is left)
            uint64_t pa = atomic_exchange(&m->pick_actor, 0);
            uint32_t parg = atomic_load(&m->pick_arg);
            int32_t ps = 0;
            if (pa && coop_rd(pa + COOP_ACTOR_STATE, &ps, 4) && ps >= 2 && ps <= 6 && !coop_enemy_in_hand(pa, 0) && pick_lying(c, actor, pa, parg)) {
                if (m->own_drop == pa) m->own_drop = 0;
                void coop_enemy_drop_count(int k);
                coop_enemy_drop_count(3);
            }
        }
        en_hit_precalc(c, actor, m, 1);
        en_shot_precalc(c, actor, m);
        {   // Not drawn while its owner's is not (a Wizzrobe flies unseen between its Disappear and Appear clips). The
            // model controller ([comps+0x280]) holds the request at +0x9d; its setter main+0x1b87b74 writes the byte and
            // sets dirty bit 0x200 of the word at +0xac, and the controller's apply then tells the models (research
            // R7b). Written the same way here, on the copy and on what it holds and what is fused to that: they are
            // actors of their own with controllers of their own. [m: the byte alone, without the dirty bit, hid nothing.]
            {   // its owner's AI memory, kept in the copy's own blackboard for the day this game runs it
                int16_t mei = atomic_load(&m->en);
                mem_write(actor, m->show_mem, mei >= 0 ? en_tab[mei].name : "?");
            }
            { int16_t aei = atomic_load(&m->en); if (aei >= 0 && !(coop_sess_frame_no() & 7)) attn_copy(c, actor, &en_tab[aei]); }   // the prompts its owner's offers
            // (The battle-info component's flags ([comps+0x140]+0x38) are NOT written on a copy: tried, and the copy's own
            // component puts its own value back every frame (measured: still 0 or 0x200 at phase 0 against its owner's
            // 0x720 in battle). What works them out on an enemy that runs is not read: B.20, open.)
            // (its action first: what its own nodes start is known when the stated effects are looked at)
            { int en_act_precalc(Cpu *c, uint64_t actor, EnCell *m); m->act_run = (uint8_t)en_act_precalc(c, actor, m); }   // coop_enemy_act.c
            { void en_fx_precalc(Cpu *c, uint64_t actor, EnCell *m); en_fx_precalc(c, actor, m); }   // coop_enemy_fx.c
            // (the held attack layer and hit-receive bit always; the node-armed queue not while its own action runs, and
            // never for a copy whose family's actions replace it, PLAN.md step 5)
            {
                void en_arm_precalc(Cpu *c, uint64_t actor, EnCell *m, int queue);   // coop_enemy_arm.c
                int en_act_replaces(uint64_t actor, char what);   // coop_enemy_act.c
                en_arm_precalc(c, actor, m, en_act_replaces(actor, 'a') ? -1 : !m->act_run);
                { void en_sweep_precalc(Cpu *c, uint64_t actor, EnCell *m); en_sweep_precalc(c, actor, m); }   // (its owner's sweep-out requests: coop_enemy_arm.c)
            }
            { void en_shs_precalc(Cpu *c, uint64_t actor, EnCell *m); en_shs_precalc(c, actor, m); }   // coop_enemy_shot.c
            { void en_aim_precalc(Cpu *c, uint64_t actor, EnCell *m); en_aim_precalc(c, actor, m); }   // coop_enemy_shot.c: its owner's held shots' aim
            { void en_flux_precalc(Cpu *c, uint64_t actor, EnCell *m); en_flux_precalc(c, actor, m); }   // coop_enemy_shot.c: its owner's block shots
            if (m->show_lk[3]) {   // its owner's model looks, each written with its dirty bit as the game's setters do (B.33)
                uint64_t g = coop_rd_ptr(en_comps(actor) + 0x280);
                static const struct { uint16_t off; uint32_t bit; } F[4] = {{0x4c, 0x1000}, {0x54, 0x10000000}, {0x58, 0x100}, {0x5c, 0x20000}};
                static const struct { uint16_t off; uint32_t bit; } Bt[3] = {{0x9b, 1}, {0x9c, 0x100000}, {0x9e, 0x10000}};
                uint32_t dirty = 0;
                for (int k = 0; g && k < 4; k++) {
                    float v = 0;
                    if (coop_rd(g + F[k].off, &v, 4) && memcmp(&v, &m->show_look[k], 4)) memcpy((void *)(uintptr_t)(g + F[k].off), &m->show_look[k], 4), dirty |= F[k].bit;
                }
                for (int k = 0; g && k < 3; k++) {
                    uint8_t v = 0;
                    if (!coop_rd(g + Bt[k].off, &v, 1) || v == m->show_lk[k]) continue;
                    // (the hidden mask's dirty bit is set only when the mask goes between none and some, as main+0xbb0dd0 does)
                    if (k || !v != !m->show_lk[k]) dirty |= Bt[k].bit;
                    memcpy((void *)(uintptr_t)(g + Bt[k].off), &m->show_lk[k], 1);
                }
                if (dirty) {
                    __atomic_fetch_or((uint32_t *)(uintptr_t)(g + 0xac), dirty, __ATOMIC_SEQ_CST);
                    static _Atomic int said_l;
                    if (atomic_fetch_add(&said_l, 1) < 60) rt_log("coop: en: look: the copy %llx takes its owner's model looks (dirty %08x: ice %.2f, fade %.2f, hidden mask %02x, enabled %u)", (unsigned long long)actor, dirty, m->show_look[0], m->show_look[3], m->show_lk[0], m->show_lk[1]);
                }
            }
            uint8_t want = m->show_hide & 1;   // (its owner's mask alone: its AI's hide is the drawn bit's, "The AI's hide")
            uint64_t who[1 + EN_EQ_N * 2], eu = coop_rd_ptr(en_comps(actor) + 0x230);
            int nw = 0;
            who[nw++] = actor;
            for (int k = 0; eu && k < EN_EQ_N; k++) {
                uint64_t ref = coop_rd_ptr(eu + 0x20 + (uint64_t)k * 0x18 + 8), w = ref ? coop_rd_ptr(ref + 0x40) : 0;
                if (!w) continue;
                who[nw++] = w;
                uint64_t wc = coop_rd_ptr(en_comps(w) + 0x208), aref = wc ? coop_rd_ptr(wc + 0xb0 + 8) : 0, att = aref ? coop_rd_ptr(aref + 0x40) : 0;
                if (att) who[nw++] = att;
            }
            for (int k = 0; k < nw; k++) {
                uint64_t gmc = coop_rd_ptr(en_comps(who[k]) + 0x280);
                uint8_t hm = 0;
                if (!gmc || !coop_rd(gmc + 0x9d, &hm, 1) || hm == want) continue;
                memcpy((void *)(uintptr_t)(gmc + 0x9d), &want, 1);
                __atomic_fetch_or((uint32_t *)(uintptr_t)(gmc + 0xac), 0x200u, __ATOMIC_SEQ_CST);
            }
        }
    } else {   // held: it stands where it was when the hold began
        if (!m->pinned) en_pose_of(actor, m->pin), m->pinned = 1;
        put(c, actor, m->pin, m->pin + 3);
    }
    memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
}

// Test (TOTK_COOP_EN_TEST_GMC=<name prefix>): the model controller of an enemy of that name, 0x90 bytes from +0x40, at
// each change of its first slot's command and 40 frames after it; in both games, to find what differs when one game
// shows the enemy and the other does not.
static void gmc_log(uint64_t actor, const char *role) {
    static const char *want;
    static int read;
    static struct { uint64_t a; uint32_t cmd, at; } t[8];
    if (!read) want = cfg_get("TOTK_COOP_EN_TEST_GMC"), read = 1;
    char nm[48] = "", cmd[40] = "";
    if (!want || strncmp(coop_actor_name(actor, nm, sizeof nm), want, strlen(want))) return;
    anim_cmd(anim_slot(anim_g(actor), 0), cmd, sizeof cmd);
    uint32_t h = fnv_str(cmd), frame = coop_sess_frame_no();
    int k = -1;
    for (int i = 0; i < 8; i++) if (t[i].a == actor) k = i;
    if (k < 0) { for (int i = 0; i < 8 && k < 0; i++) if (!t[i].a) k = i; if (k < 0) return; t[k].a = actor, t[k].cmd = 0; }
    int now = t[k].cmd != h, later = t[k].at && frame - t[k].at == 40;
    if (now) t[k].cmd = h, t[k].at = frame;
    if (!now && !later) return;
    uint64_t gmc = coop_rd_ptr(en_comps(actor) + 0x280);
    uint8_t b[0x90] = {0};
    char hex[0x90 * 2 + 0x90 / 4 + 4];
    int n = 0;
    if (gmc) coop_rd(gmc + 0x40, b, sizeof b);
    for (int i = 0; i < 0x90; i++) n += snprintf(hex + n, sizeof hex - (size_t)n, "%02x%s", b[i], (i & 3) == 3 ? " " : "");
    rt_log("coop: en: gmc: %s (%s) '%s' %s: %s", nm, role, cmd, now ? "starts" : "+40 frames", hex);
}

// ---- STATE --------------------------------------------------------------------------------------------------------------
typedef struct { uint64_t key; Enid id; uint32_t epoch; uint8_t life, pad[3]; EnState st; } MState;
// (MState may grow to 2,000 bytes: the wire sends it in up to two parts, st_encode below. While it still fits one
// transport payload the old format, MState itself, can be sent too)
_Static_assert(sizeof(MState) <= 2000, "a state fits two transport payloads on the wire (st_encode)");
#define ST_OLD_OK (sizeof(MState) <= 1100)

uint64_t en_state_key(Enid id);
static uint64_t key_of(Enid id) {
    uint64_t h = 1469598103934665603ull;
    const uint8_t *b = (const uint8_t *)&id;
    for (size_t i = 0; i < sizeof id; i++) h = (h ^ b[i]) * 1099511628211ull;
    return h ? h : 1;
}

// ---- The state on the wire (PLAN.md "The enemy state on the wire") ----------
// MState was 1,096 bytes of the transport's 1,100, so no stated field could be added, and an enemy near a player is
// stated every frame, about 55 KB/s a Lynel. Only the wire changes: the owner fills MState as before, st_encode sends
// it, and st_latest gives the copy's receive and en_owner_place the same MState back.
// - The body (MState past its 32-byte header, as far as it is sent: len) is cut into 4-byte words. A key state sends a
//   mask of its words that are not zero and those words; every other state a mask of the words that differ from its
//   key's and those words. Keys go every ST_KEY_EVERY sends, or ST_KEY_NS after the last, under their own latest-only
//   keys (key_of ^ ST_KEYSLOT), so the states after a key do not overwrite it before the copy reads it; the copy keeps
//   its two newest and refuses a state whose key it lacks (counted), the states until the next key.
// - A message goes in up to ST_PARTS parts of ST_PART bytes (part k under its key ^ k << 56), so MState may grow.
// - The first 32 bytes are MState's own header (key, id, epoch, life) with byte 29 (MState's pad, 0 there) the flags:
//   ST_F_NEW, ST_F_KEY. So the copy reads either format by its own tag.
#define ST_PART 1100
#define ST_HDR 44
#define ST_PARTS 2
#define ST_KEY_EVERY 6
#define ST_KEY_NS 250000000ull
#define ST_KEY_FIRST_NS 200000000ull   // (an epoch's first 0.2 s: every state a key)
#define ST_KEYSLOT 0x5bd1e995ull
#define ST_UNKEPT_SLOT 0x27d4eb2full   // (an unkept key's slot, apart from the kept ones': on one latest-only slot an unkept key
                                     // came over a kept one before the copy read it, the jitter bunching them, and the copy's
                                     // answers then named kept keys four behind its owner's, build/kack-refuse)
#define ST_F_NEW 0x80
#define ST_F_KEY 0x01
#define ST_F_UNKEPT 0x02   // (a key its owner does not keep, so no delta names it: the copy takes it as a state only; st_send)
#define ST_KEY_ANSWER_NS 600000000ull   // (an epoch's keys go on past ST_KEY_FIRST_NS until an answer names one, this long at most)
#define ST_BODY_MAX ((int)(sizeof(MState) - offsetof(MState, st)))
typedef struct { uint64_t key; Enid id; uint32_t epoch; uint8_t life, flags, part, nparts; uint16_t keyid, len, off, plen; uint32_t seq; uint8_t d[ST_PART - ST_HDR]; } MStW;
_Static_assert(offsetof(MStW, d) == ST_HDR && ST_PART <= COOP_CTR_PAYLOAD, "the state wire's header, and a part fits one transport payload (only ST_HDR + its length is sent)");
_Static_assert(ST_PARTS * (ST_PART - ST_HDR) >= (ST_BODY_MAX + 3) / 4 / 8 + 1 + ST_BODY_MAX + 3, "a key state of any MState fits its parts");
// (the owner's last ST_HELD keys per entry, k[knew] the newest, and the copy's ST_HELD newest per entry, newest first, by
// en_tab index: a delta is told against the newest key its copies say they hold, which over a slow link is a round trip
// old, coop_enemy_pose.c "Keys the copies hold")
#define ST_HELD 4
typedef struct { uint8_t body[ST_BODY_MAX]; uint16_t blen, keyid; uint8_t used; } StKey;
// (by the enemy's id too: a table row used again for another enemy, at the same epoch and with a key of the same number,
// had the first one's keys told against and read against; PLAN.md A18)
static struct { StKey k[ST_HELD]; uint8_t knew, used; uint32_t since, seq, epoch, kept_since; uint64_t ns, epoch_ns; Enid id; } st_tx[EN_N];
static struct { uint8_t used; int peer; uint16_t keyid, blen; uint32_t epoch; Enid id; uint8_t body[ST_BODY_MAX]; } st_rx[EN_N][ST_HELD];
static uint32_t st_rx_refused[EN_N], st_rx_took[EN_N];
static uint16_t st_rx_refused_key[EN_N];   // (the key the last refused state named, and when: its late arrival is said)
static uint64_t st_rx_refused_ns[EN_N];   // (the copy's: the last state refused, and taken, by its number: counted once a state, not once a read)
static _Atomic uint64_t st_n_key, st_n_delta, st_n_old, st_bytes_new, st_bytes_old, st_n_kept, st_n_refused, st_n_bad, st_n_taken, st_n_older, st_n_waited, st_n_older_left;
int en_kack_ref(int ei, int kind, const uint16_t *ids, const uint8_t *ok, uint32_t epoch);   // (coop_enemy_pose.c)
int en_kack_on(void);
int en_kack_say(int ei, uint32_t epoch, char *out, int max);
#define KACK_STATE_KIND 1   // (coop_enemy_pose.c KACK_STATE)
// (the copy's state keys of an entry from player peer, of its newest key's epoch: their ids in ids, that epoch in *epoch;
// how many, for its answer to the owner)
int en_st_held(int ix, int peer, uint16_t *ids, uint32_t *epoch) {
    if (ix < 0 || ix >= EN_N || !st_rx[ix][0].used || st_rx[ix][0].peer != peer || !enid_eq(st_rx[ix][0].id, en_tab[ix].id)) return 0;
    int n = 0;
    *epoch = st_rx[ix][0].epoch;
    for (int j = 0; j < ST_HELD; j++)
        if (st_rx[ix][j].used && st_rx[ix][j].peer == peer && st_rx[ix][j].epoch == *epoch && enid_eq(st_rx[ix][j].id, en_tab[ix].id)) ids[n++] = st_rx[ix][j].keyid;
    return n;
}
void en_st_counts(uint64_t *taken, uint64_t *refused) { *taken = atomic_load(&st_n_taken), *refused = atomic_load(&st_n_refused); }
static _Atomic uint32_t st_key_hist[64];   // (keys' wire sizes, by 32 bytes: the headroom's p99)
// (a body against ref, ref NULL for zeros: the mask, then the words that differ; the stream's length)
static int st_stream(const uint8_t *body, int blen, const uint8_t *ref, uint8_t *out) {
    int nw = (blen + 3) / 4, mb = (nw + 7) / 8, at = mb;
    memset(out, 0, (size_t)mb);
    for (int w = 0; w < nw; w++) {
        uint32_t v = 0, r = 0;
        memcpy(&v, body + w * 4, (size_t)(blen - w * 4 < 4 ? blen - w * 4 : 4));
        if (ref) memcpy(&r, ref + w * 4, (size_t)(blen - w * 4 < 4 ? blen - w * 4 : 4));
        if (v != r) out[w >> 3] |= (uint8_t)(1 << (w & 7)), memcpy(out + at, &v, 4), at += 4;
    }
    return at;
}
// (the stream back into body against ref; 0 the stream is not whole)
static int st_unstream(const uint8_t *in, int ilen, int blen, const uint8_t *ref, uint8_t *body) {
    int nw = (blen + 3) / 4, mb = (nw + 7) / 8, at = mb;
    if (ilen < mb) return 0;
    uint8_t tmp[4 * ((ST_BODY_MAX + 3) / 4)];
    for (int w = 0; w < nw; w++) {
        uint32_t v = 0;
        if (ref) memcpy(&v, ref + w * 4, (size_t)(blen - w * 4 < 4 ? blen - w * 4 : 4));
        if (in[w >> 3] & (1 << (w & 7))) {
            if (at + 4 > ilen) return 0;
            memcpy(&v, in + at, 4), at += 4;
        }
        memcpy(tmp + w * 4, &v, 4);
    }
    memcpy(body, tmp, (size_t)blen);
    return 1;
}
// (record, TOTK_COOP_DEBUG=1: an animal delta's changed words by part of its EnState, summed over all animals, once a
// second: which values move every frame, for the bytes of PLAN.md "Animals: one world" gate 1 (the deer's 15 KB/s each))
static void st_an_words(const uint8_t *body, int blen, const uint8_t *ref, int sl, uint64_t now) {
    static const struct { const char *nm; size_t lo, hi; } part[] = {
        {"snap", 0, sizeof(EnSnap)},
        {"body", offsetof(EnState, cvel), offsetof(EnState, look)},
        {"look", offsetof(EnState, look), offsetof(EnState, mv)},
        {"gait", offsetof(EnState, gq), offsetof(EnState, sup_id)},
        {"rider", offsetof(EnState, sup_id), offsetof(EnState, lkq)},
        {"lookbones", offsetof(EnState, lkq), offsetof(EnState, bkm)},
        {"keys", offsetof(EnState, bkm), offsetof(EnState, pkn)},
        {"picks", offsetof(EnState, pkn), offsetof(EnState, bbn)},
        {"bb", offsetof(EnState, bbn), offsetof(EnState, brn)},
        {"bone", offsetof(EnState, brn), offsetof(EnState, ndn)},
        {"nodes", offsetof(EnState, ndn), offsetof(EnState, fd)},
        {"fade", offsetof(EnState, fd), offsetof(EnState, cdw)},
        {"slots", offsetof(EnState, sl), sizeof(EnState)},
    };
    enum { NP = sizeof part / sizeof part[0] };
    static uint64_t n[NP + 1], deltas, bytes, t0;
    for (int w = 0; w < (blen + 3) / 4; w++) {
        uint32_t v = 0, r = 0;
        int nb = blen - w * 4 < 4 ? blen - w * 4 : 4;
        memcpy(&v, body + w * 4, (size_t)nb), memcpy(&r, ref + w * 4, (size_t)nb);
        if (v == r) continue;
        size_t at = (size_t)w * 4;
        int k = 0;
        while (k < NP && !(at >= part[k].lo && at < part[k].hi)) k++;
        n[k]++;
    }
    deltas++, bytes += (uint64_t)sl;
    if (!t0) t0 = now;
    if (now - t0 < 1000000000ull) return;
    char line[400];
    int o = snprintf(line, sizeof line, "coop: an: delta words: %llu deltas, %llu stream bytes in the last second; words changed by part:", (unsigned long long)deltas, (unsigned long long)bytes);
    for (int k = 0; k <= NP && o < (int)sizeof line - 24; k++)
        if (n[k]) o += snprintf(line + o, sizeof line - (size_t)o, " %s %llu", k < NP ? part[k].nm : "other", (unsigned long long)n[k]);
    rt_log("%s", line);
    memset(n, 0, sizeof n), deltas = bytes = 0, t0 = now;
}
// The owner's send of one MState (ms, len as the old format's): the old format, or the wire's key or delta in parts.
static void st_send(const En *e, const MState *ms, int len, uint32_t *bytes) {
    int ix = (int)(e - en_tab) & (EN_N - 1), blen = len - (int)offsetof(MState, st);
    uint64_t now = plat_now_ns();
    atomic_fetch_add(&st_bytes_old, (uint64_t)len);
    if (blen <= 0 || blen > ST_BODY_MAX) {
        coop_ctr_send(0, ENM_STATE, 0, ms, len);
        *bytes += (uint32_t)len, atomic_fetch_add(&st_n_old, 1), atomic_fetch_add(&st_bytes_new, (uint64_t)len);
        st_tx[ix].used = 0;   // (a key first when the wire comes back)
        for (int j = 0; j < ST_HELD; j++) st_tx[ix].k[j].used = 0;
        return;
    }
    const uint8_t *body = (const uint8_t *)&ms->st;
    // (a new epoch: never told against a key of an earlier ownership; and every state of its first ST_KEY_FIRST_NS a key,
    // as the other game's copy entry may come a few frames after the change of owner: a new copy waited up to 0.25 s for
    // its first key, 2 to 8 states refused at each claim and take-over at the Horablin place, build/horab)
    if (st_tx[ix].used && !enid_eq(st_tx[ix].id, e->id)) st_tx[ix].used = 0;   // (the row is another enemy's now)
    st_tx[ix].id = e->id;
    if (!st_tx[ix].used || st_tx[ix].epoch != ms->epoch) {   // (a new epoch's keys only: those kept of an earlier are let go)
        st_tx[ix].epoch_ns = now;
        for (int j = 0; j < ST_HELD; j++) st_tx[ix].k[j].used = 0;
    }
    StKey *ref = &st_tx[ix].k[st_tx[ix].knew % ST_HELD];
    int first = now - st_tx[ix].epoch_ns < ST_KEY_FIRST_NS;
    // (an animal's keys by time alone, ST_KEY_NS: a near animal's state goes every frame, so one key in ST_KEY_EVERY
    // states was ten keys a second; with four kept they still span a second, well over a round trip. The six fleeing
    // deer of game B sent 56 keys of up to 416 bytes a second, of its 86 KB/s of states, build/survey-animals-r7-Animals_Deer)
    int every = !en_kind_animal(e->kind) && st_tx[ix].since >= ST_KEY_EVERY;
    int key = !st_tx[ix].used || !ref->used || ref->blen != blen || st_tx[ix].epoch != ms->epoch || every || now - st_tx[ix].ns >= ST_KEY_NS
              || first;
    if (!key) {   // (told against the newest key its copies say they hold; none answering, the newest)
        uint16_t ids[ST_HELD];
        uint8_t ok[ST_HELD];
        for (int j = 0; j < ST_HELD; j++) {
            const StKey *q = &st_tx[ix].k[(st_tx[ix].knew + ST_HELD - j) % ST_HELD];
            ids[j] = q->keyid, ok[j] = q->used && q->blen == blen;
        }
        int r = en_kack_ref(ix, KACK_STATE_KIND, ids, ok, ms->epoch);
        if (r > 0) ref = &st_tx[ix].k[(st_tx[ix].knew + ST_HELD - r) % ST_HELD], atomic_fetch_add(&st_n_older, 1);
        // (an epoch's first round trip: no answer names one of its keys yet, so a delta would be told against a key
        // sent a frame or two before, which the link's jitter often brings after it; keys go on, as in its first
        // ST_KEY_FIRST_NS, until one does, ST_KEY_ANSWER_NS at most. Over 100 ms the Lynel's copies refused states only
        // in the 0.7 s after a change of owner, build/kack-lynel)
        if (r < 0 && en_kack_on() && now - st_tx[ix].epoch_ns < ST_KEY_ANSWER_NS) key = first = 1, atomic_fetch_add(&st_n_waited, 1);
        else if (r < 0 && en_kack_on()) {   // (told against its newest for want of an answer: said once a second an enemy)
            static uint64_t said_ns[EN_N];
            static uint32_t n_since[EN_N];
            n_since[ix]++;
            if (now - said_ns[ix] > 1000000000ull) {
                char why[200];
                en_kack_say(ix, ms->epoch, why, sizeof why);
                rt_log("coop: en: state wire: %s %016llx (run here) epoch %u, %.2f s on: %u deltas told against its newest key %04x for want of an answer naming a kept one (%s)",
                       e->name, (unsigned long long)e->id.a, ms->epoch, (double)(now - st_tx[ix].epoch_ns) / 1e9, n_since[ix], ref->keyid, why);
                said_ns[ix] = now, n_since[ix] = 0;
            }
        }
    }
    static __thread uint8_t stream[ST_PARTS * (ST_PART - ST_HDR)];
    int sl = st_stream(body, blen, key ? NULL : ref->body, stream);
    if (!key && en_kind_animal(e->kind) && coop_debug()) st_an_words(body, blen, ref->body, sl, now);
    // (a key is kept only one in ST_KEY_EVERY while an epoch sends every state as one: the 4 kept then span 0.4 s, not
    // 4 frames, on both sides, so an answer a round trip old still names a key kept here; the others go ST_F_UNKEPT)
    static __thread StKey unkept;
    int unkept_key = 0;
    if (key) {
        unkept_key = first && st_tx[ix].used && st_tx[ix].epoch == ms->epoch && ref->used && st_tx[ix].kept_since < ST_KEY_EVERY;
        if (unkept_key) ref = &unkept, st_tx[ix].kept_since++;
        else st_tx[ix].knew = (uint8_t)((st_tx[ix].knew + 1) % ST_HELD), ref = &st_tx[ix].k[st_tx[ix].knew], st_tx[ix].kept_since = 1;
        memcpy(ref->body, body, (size_t)blen), ref->blen = (uint16_t)blen, ref->used = 1;
        ref->keyid = (uint16_t)(coop_sess_frame_no() ^ (uint32_t)(e->id.a >> 40));
        st_tx[ix].used = 1, st_tx[ix].since = 0, st_tx[ix].ns = now, st_tx[ix].epoch = ms->epoch;
    } else st_tx[ix].since++, st_tx[ix].kept_since++;
    st_tx[ix].seq++;
    int per = ST_PART - ST_HDR, np = (sl + per - 1) / per;
    if (np < 1) np = 1;
    uint64_t base = ms->key ^ (key ? ST_KEYSLOT : 0) ^ (unkept_key ? ST_UNKEPT_SLOT : 0);
    static __thread MStW w;
    int wire = 0;
    for (int k = 0; k < np; k++) {
        int off = k * per, pl = sl - off < per ? sl - off : per;
        memset(&w, 0, ST_HDR);
        w.key = base ^ ((uint64_t)k << 56), w.id = ms->id, w.epoch = ms->epoch, w.life = ms->life, w.flags = (uint8_t)(ST_F_NEW | (key ? ST_F_KEY : 0) | (unkept_key ? ST_F_UNKEPT : 0));
        w.part = (uint8_t)k, w.nparts = (uint8_t)np, w.keyid = ref->keyid, w.len = (uint16_t)len, w.off = (uint16_t)off, w.plen = (uint16_t)pl, w.seq = st_tx[ix].seq;
        memcpy(w.d, stream + off, (size_t)pl);
        coop_ctr_send(0, ENM_STATE, 0, &w, ST_HDR + pl);
        wire += ST_HDR + pl;
    }
    *bytes += (uint32_t)wire, atomic_fetch_add(&st_bytes_new, (uint64_t)wire), atomic_fetch_add(key ? &st_n_key : &st_n_delta, 1);
    if (key) atomic_fetch_add(&st_key_hist[wire / 32 < 63 ? wire / 32 : 63], 1);
}
// (every part of one message under base: 1 whole, its stream in out; 0 none or not whole)
static int st_gather(int id, uint64_t base, MStW *h, uint8_t *out, int *olen, uint64_t *age) {
    static __thread MStW w;
    int l = coop_ctr_latest(id, ENM_STATE, base, &w, sizeof w, age);
    if (l < ST_HDR || !(w.flags & ST_F_NEW) || w.part != 0 || w.off != 0 || !w.nparts || w.nparts > ST_PARTS || w.plen != l - ST_HDR) return 0;
    *h = w;
    memcpy(out, w.d, w.plen);
    int at = w.plen;
    for (int k = 1; k < h->nparts; k++) {
        uint64_t ak;
        int lk = coop_ctr_latest(id, ENM_STATE, base ^ ((uint64_t)k << 56), &w, sizeof w, &ak);
        if (lk < ST_HDR || w.seq != h->seq || w.part != k || w.off != at || w.plen != lk - ST_HDR || at + w.plen > ST_PARTS * (ST_PART - ST_HDR)) return 0;
        memcpy(out + at, w.d, w.plen), at += w.plen;
    }
    *olen = at;
    return 1;
}
// The copy's latest MState of an entry from its owner's game (id): the old format as it came, or the wire decoded, the
// newer of its latest state and its latest key. Its length as coop_ctr_latest's; 0 none.
static int st_fin(const float *v, int n, float lim) {
    for (int i = 0; i < n; i++) if (!isfinite(v[i]) || fabsf(v[i]) > lim) return 0;
    return 1;
}
// Another game's numbers, before anything is made of them (README rule 7): a place or a turn that is none refuses the
// state, any other is left out of it. (The controller's, the rider's, the bone's and the animation floats are checked
// where they are used.)
static int st_numbers(MState *ms, int len) {
    if (len < (int)(offsetof(MState, st) + offsetof(EnState, sl))) return 1;   // (too short: its readers refuse it)
    EnState *s = &ms->st;
    if (!st_fin(s->s.pos, 3, 1e5f) || !st_fin(s->s.quat, 4, 2.f)) return 0;
    if (!st_fin(s->s.vel, 3, 1e5f)) memset(s->s.vel, 0, sizeof s->s.vel);
    for (int k = 0; k < 4; k++) if (!isfinite(s->look[k])) { s->lk[3] = 0, memset(s->look, 0, sizeof s->look); break; }
    for (int k = 0; k < 8; k++) if (s->bbn >> k & 1 && (!isfinite(s->bbv[k][0]) || !isfinite(s->bbv[k][1]) || !isfinite(s->bbv[k][2]))) s->bbn &= (uint8_t)~(1u << k);
    if (!isfinite(s->g30) || !isfinite(s->stx)) s->gon = 0, s->g30 = s->stx = 0;
    if (!isfinite(s->fd[0]) || !isfinite(s->fd[1])) s->fd[0] = -1, s->fd[1] = 0;
    for (int k = 0; k < s->ndn && k < EN_ND_N; k++) if (!isfinite(s->nd[k].t) || !isfinite(s->nd[k].len)) s->ndn = 0;
    int ns = (len - (int)(offsetof(MState, st) + offsetof(EnState, sl))) / (int)sizeof s->sl[0];
    for (int k = 0; k < ns && k < EN_SLOT_N; k++) {
        EnSlot *x = &s->sl[k];
        if (!isfinite(x->rate)) x->rate = 0;
        for (int j = 0; j < EN_CTRL_N; j++) {
            if (!isfinite(x->c[j].clock)) x->c[j].clock = 0;
            if (!isfinite(x->c[j].weight)) x->c[j].weight = 0;
        }
    }
    return 1;
}
static int st_latest(int id, const En *e, MState *ms, uint64_t *age) {
    int ix = (int)(e - en_tab) & (EN_N - 1);
    uint64_t base = key_of(e->id);
    static __thread uint8_t stream[ST_PARTS * (ST_PART - ST_HDR)];
    static __thread MState km;
    MStW h;
    int sl = 0, klen = 0;
    uint64_t kage = 0;
    // (the key first: kept when it is not one held, and itself a state)
    if (st_gather(id, base ^ ST_KEYSLOT, &h, stream, &sl, &kage) && (h.flags & ST_F_KEY) && enid_eq(h.id, e->id)) {
        int blen = h.len - (int)offsetof(MState, st);
        if (blen > 0 && blen <= ST_BODY_MAX && st_unstream(stream, sl, blen, NULL, (uint8_t *)&km.st)) {
            memcpy(&km, &h, offsetof(MState, st)), memset(km.pad, 0, sizeof km.pad), km.key = base, klen = h.len;
            int held = 0;
            for (int j = 0; j < ST_HELD; j++) if (st_rx[ix][j].used && st_rx[ix][j].peer == id && st_rx[ix][j].keyid == h.keyid && st_rx[ix][j].epoch == h.epoch && enid_eq(st_rx[ix][j].id, e->id)) held = 1;
            if (!held && st_rx_refused_ns[ix] && st_rx_refused_key[ix] == h.keyid) {   // (the refused state's key, late)
                static _Atomic uint32_t said;
                if (atomic_fetch_add(&said, 1) < 300)
                    rt_log("coop: en: state wire: %s %016llx (copy) key %04x of epoch %u came %.0f ms after a state that named it was refused%s", e->name,
                           (unsigned long long)e->id.a, h.keyid, h.epoch, (double)(plat_now_ns() - st_rx_refused_ns[ix]) / 1e6, h.flags & ST_F_UNKEPT ? " (an unkept key)" : "");
                st_rx_refused_ns[ix] = 0;
            }
            if (!held && !(h.flags & ST_F_UNKEPT)) {   // (a key its owner does not keep: a state only)
                memmove(&st_rx[ix][1], &st_rx[ix][0], sizeof st_rx[ix][0] * (ST_HELD - 1));
                st_rx[ix][0].used = 1, st_rx[ix][0].id = e->id, st_rx[ix][0].peer = id, st_rx[ix][0].keyid = h.keyid, st_rx[ix][0].blen = (uint16_t)blen, st_rx[ix][0].epoch = h.epoch;
                memcpy(st_rx[ix][0].body, &km.st, (size_t)blen);
                atomic_fetch_add(&st_n_kept, 1);
            }
        } else atomic_fetch_add(&st_n_bad, 1);
    }
    uint32_t kseq = klen ? h.seq : 0;
    {   // (an unkept key: a state only, the newer of it and the kept key read)
        static __thread MState um;
        uint64_t uage = 0;
        if (st_gather(id, base ^ ST_KEYSLOT ^ ST_UNKEPT_SLOT, &h, stream, &sl, &uage) && (h.flags & ST_F_KEY) && (h.flags & ST_F_UNKEPT) && enid_eq(h.id, e->id)
            && uage < 2 * SEC && (!klen || (int32_t)(h.seq - kseq) > 0)) {
            int blen = h.len - (int)offsetof(MState, st);
            if (blen > 0 && blen <= ST_BODY_MAX && st_unstream(stream, sl, blen, NULL, (uint8_t *)&um.st)) {
                memcpy(&um, &h, offsetof(MState, st)), memset(um.pad, 0, sizeof um.pad), um.key = base;
                memcpy(&km, &um, (size_t)h.len), klen = h.len, kage = uage, kseq = h.seq;
            } else atomic_fetch_add(&st_n_bad, 1);
        }
    }
    static __thread MStW w0;   // (a part may be longer than MState: read into the wire's own size)
    int len = coop_ctr_latest(id, ENM_STATE, base, &w0, sizeof w0, age);
    if (len > 0 && !(w0.flags & ST_F_NEW)) {   // (the old format: MState itself)
        if (len > (int)sizeof *ms) len = 0;
        else memcpy(ms, &w0, (size_t)len);
    } else if (len >= ST_HDR) {   // (the wire: told against a key held)
        len = 0;
        if (st_gather(id, base, &h, stream, &sl, age) && enid_eq(h.id, e->id)) {
            int blen = h.len - (int)offsetof(MState, st), k = -1;
            // (a delta older than the key read is not decoded, nor counted refused: the key is the newer state. A resting
            // owner's last delta, seconds old under the newer keys, was counted refused once each, build/kack-refuse)
            if (klen && kage < 2 * SEC && (int32_t)(h.seq - kseq) < 0) blen = -1;
            for (int j = 0; j < ST_HELD && k < 0 && blen > 0; j++)
                if (st_rx[ix][j].used && st_rx[ix][j].peer == id && st_rx[ix][j].keyid == h.keyid && st_rx[ix][j].epoch == h.epoch && st_rx[ix][j].blen == blen && enid_eq(st_rx[ix][j].id, e->id)) k = j;
            if (blen < 0) atomic_fetch_add(&st_n_older_left, 1);
            else if (k < 0) {   // (each state once, however often it is read)
                if (st_rx_refused[ix] != h.seq) {
                    atomic_fetch_add(&st_n_refused, 1);
                    static _Atomic uint32_t said;
                    if (atomic_fetch_add(&said, 1) < 300) {
                        char held[80];
                        int at = 0;
                        held[0] = 0;
                        for (int j = 0; j < ST_HELD && at < (int)sizeof held - 24; j++)
                            if (st_rx[ix][j].used) at += snprintf(held + at, sizeof held - (size_t)at, " %04x/%u%s", st_rx[ix][j].keyid, st_rx[ix][j].epoch, st_rx[ix][j].peer == id ? "" : "(another player's)");
                        rt_log("coop: en: state wire: %s %016llx (copy) state %u of epoch %u refused: it names key %04x, held:%s; its part 0 %.0f ms old",
                               e->name, (unsigned long long)e->id.a, h.seq, h.epoch, h.keyid, at ? held : " none", (double)*age / 1e6);
                    }
                    st_rx_refused_key[ix] = h.keyid, st_rx_refused_ns[ix] = plat_now_ns();
                }
                st_rx_refused[ix] = h.seq;
            }
            else if (st_unstream(stream, sl, blen, st_rx[ix][k].body, (uint8_t *)&ms->st)) {
                memcpy(ms, &h, offsetof(MState, st)), memset(ms->pad, 0, sizeof ms->pad), ms->key = base, len = h.len;
                if (st_rx_took[ix] != h.seq) st_rx_took[ix] = h.seq, atomic_fetch_add(&st_n_taken, 1);
            } else atomic_fetch_add(&st_n_bad, 1);
        }
    }
    if (klen && kage < 2 * SEC && (!len || km.st.s.ns > ms->st.s.ns)) { memcpy(ms, &km, (size_t)klen); *age = kage; len = klen; }   // (the key is the newer)
    if (len > 0 && !st_numbers(ms, len)) atomic_fetch_add(&st_n_bad, 1), len = 0;
    return len;
}
static void st_say(void) {   // (once a second with the sent line: the wire's counts)
    uint64_t nk = atomic_exchange(&st_n_key, 0), nd = atomic_exchange(&st_n_delta, 0), no = atomic_exchange(&st_n_old, 0), bn = atomic_exchange(&st_bytes_new, 0), bo = atomic_exchange(&st_bytes_old, 0);
    uint32_t h[64], tot = 0, acc = 0;
    int p99 = 0;
    for (int k = 0; k < 64; k++) h[k] = atomic_exchange(&st_key_hist[k], 0), tot += h[k];
    for (int k = 0; k < 64 && tot; k++) { acc += h[k]; if (acc * 100 >= tot * 99) { p99 = (k + 1) * 32; break; } }
    static uint64_t took_was, refused_was;   // (a game that only copies sends nothing, and was silent: its line when it took or refused states)
    uint64_t took = atomic_load(&st_n_taken) + atomic_load(&st_n_kept), refused = atomic_load(&st_n_refused);
    if (nk || nd || no || took != took_was || refused != refused_was)
        rt_log("coop: en: state wire: %llu bytes sent, %llu as the old format would have sent the same states; %llu keys (p99 %d bytes or less), %llu others, %llu old format; taken: keys kept %llu, states refused for want of their key %llu, not decoded %llu; told against an older key %llu, keys sent as no answer named one of the epoch's yet %llu, deltas older than the key read left %llu",
               (unsigned long long)bn, (unsigned long long)bo, (unsigned long long)nk, p99, (unsigned long long)nd, (unsigned long long)no,
               (unsigned long long)atomic_load(&st_n_kept), (unsigned long long)atomic_load(&st_n_refused), (unsigned long long)atomic_load(&st_n_bad),
               (unsigned long long)atomic_load(&st_n_older), (unsigned long long)atomic_load(&st_n_waited), (unsigned long long)atomic_load(&st_n_older_left));
    took_was = took, refused_was = refused;
}

static void quat_slerp(const float a[4], const float b[4], float t, float out[4]) {
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], s = d < 0 ? -1.f : 1.f, n = 0;
    for (int i = 0; i < 4; i++) out[i] = a[i] * (1 - t) + s * b[i] * t, n += out[i] * out[i];
    n = n > 1e-12f ? 1.f / sqrtf(n) : 0;   // (nlerp: the states are a frame or two apart)
    if (n == 0) { memcpy(out, a, 16); return; }
    for (int i = 0; i < 4; i++) out[i] *= n;
}

// Test (TOTK_COOP_EN_TEST_GRASS_DROP=<s>): s seconds after this game first runs an Octorok holding something in slot 7
// (its hiding grass), that thing is deleted once by request, as a blow that breaks it would take it, so the Octorok's
// AI hides again in a new one while the other game shows its copy: the case of a copy given its owner's slot-7 thing by
// its create kind (eq_kind_of). Its going is told to the copies as a worn thing's (coop_players.c destroy_watch).
static void grass_drop_test(Cpu *c) {
    static int at = -2, done;
    static uint64_t first_ns, who;
    if (at == -2) { const char *v = cfg_get("TOTK_COOP_EN_TEST_GRASS_DROP"); at = v && *v ? atoi(v) : -1; }
    if (at < 0 || done) return;
    uint64_t now = en_now();
    for (int i = 0; i < EN_MAP_N; i++) {
        EnCell *m = &en_map[i];
        uint64_t a = atomic_load_explicit(&m->actor, memory_order_relaxed);
        char nm[48];
        if (a <= 1 || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED || (who && a != who) ||
            strncmp(coop_actor_name(a, nm, sizeof nm), "Enemy_Octarock", 14))
            continue;
        uint64_t g = equip_held(coop_rd_ptr(en_comps(a) + 0x230), 7);
        if (!g) continue;
        if (!who) { who = a, first_ns = now; return; }
        if (now - first_ns < (uint64_t)at * SEC) return;
        done = 1;
        char gn[40] = "";
        coop_actor_name(g, gn, sizeof gn);
        uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, g, 0, 0, 0);
        rt_log("coop: en: test: %s %llx's slot-7 %s %llx deleted, %d s after this game first ran it with one (the delete answered %llu)", nm,
               (unsigned long long)a, gn, (unsigned long long)g, at, (unsigned long long)(r & 1));
        return;
    }
}
// An animal copy's step at a new state, faded out. Past its newest state an animal's copy runs on along that state's
// velocity for up to 0.25 s (pass 2 below), and the next state puts it back onto its owner's path in one frame, up to
// coop_animal.c run_off_m() (5 cm) away. An animal 40 m and more from the other Link is stated every 12th frame, so a
// hawk in a turn steps five times a second: in the records of 2026-11-26, of the steps at the 20 highest accelerations of
// each copy over 1.5 times its owner's, 76 of 92 of the hawks', 52 of 148 of the herons' and 56 of 379 of the insects' put
// it back onto the path (the nearest point of it, not the place at one lag, which hides this behind the curve's own lag).
// So the step is kept as an offset at the state's first frame and faded by e^(-t / 80 ms). Put on the copies as recorded
// (826 the checker judged, build/night-moves, beh-night-*, pose1130): over 1.5 times the hawks go from 9 to 3, the herons
// 11 to 5, the insects 29 to 20, one of them newly over; six are over 10 % worse; none passes 0.3 m of error. Not a jump
// (over 0.5 m), a teleport, or a change of owner or epoch (ho_ease). Not horses: they carry riders.
#define AN_EASE_S 0.08f
static struct { float off[3], pos[3], vel[3]; int64_t ns, T; uint64_t id, owner; uint32_t w, epoch; uint8_t on, have; } an_ease[EN_N];
static void an_ease_pos(int i, const En *e, const EnState *a, const EnState *b, int64_t T, int reset, float pos[3]) {
    __typeof__(an_ease[0]) *z = &an_ease[i];
    if (reset || !z->have || z->id != e->id.a || z->owner != e->owner || z->epoch != e->epoch || T < z->T) memset(z->off, 0, sizeof z->off);
    else {
        float k = expf(-(float)((double)(T - z->T) / 1e9) / AN_EASE_S);
        for (int j = 0; j < 3; j++) z->off[j] *= k;
        if (e->snap_w != z->w && z->on) {   // (a new state, and the frame before ran on past its newest: that run-on, at this T)
            double g = (double)(T - z->ns) / 1e9;
            float sp2 = z->vel[0] * z->vel[0] + z->vel[1] * z->vel[1] + z->vel[2] * z->vel[2], d[3], d2 = 0;
            int on = g > 0 && g <= 0.25 && sp2 > 0.01f;
            for (int j = 0; j < 3; j++) d[j] = z->pos[j] + (on ? z->vel[j] * (float)g : 0.f) - pos[j], d2 += d[j] * d[j];
            if (d2 <= 0.25f) for (int j = 0; j < 3; j++) z->off[j] += d[j];
            else memset(z->off, 0, sizeof z->off);
        }
    }
    z->on = a && !b, z->w = e->snap_w, z->T = T, z->id = e->id.a, z->owner = e->owner, z->epoch = e->epoch, z->have = 1;
    if (a) memcpy(z->pos, a->s.pos, 12), memcpy(z->vel, a->s.vel, 12), z->ns = a->s.ns;
    // (a landing: below the place of an owner that has stopped is the ground. On the recorded copies 216 of 409,240 frames
    // of standing insects were 5 to 21 cm under it, none of the birds')
    const EnState *nw = b ? b : a;
    if (nw && z->off[1] < 0 && nw->s.vel[0] * nw->s.vel[0] + nw->s.vel[1] * nw->s.vel[1] + nw->s.vel[2] * nw->s.vel[2] <= 0.01f) z->off[1] = 0;
    for (int j = 0; j < 3; j++) pos[j] += z->off[j];
}
void en_copy_phase0(Cpu *c) {
    grass_drop_test(c);
    { void en_hitfx_phase0(Cpu *c); en_hitfx_phase0(c); }   // (the other game's blows' hit reactions posted here: coop_enemy_hitfx.c)
    { void en_physfx_phase0(Cpu *c); en_physfx_phase0(c); }
    { void en_korok_phase0(Cpu *c); en_korok_phase0(c); }
    { void coop_switch_phase0(Cpu *c); coop_switch_phase0(c); }   // (a shrine's hit switches: coop_switch.c)   // (a hidden Korok found here told, and one found in another game set found here: coop_korok.c)   // (the enemies' physics and contact effects told, and the other games' made on the copies: coop_enemy_physfx.c)
    coop_mount_phase0(c);
    swarm_hands_phase0();   // (a Gloom Hands swarm's hands die in every game)
    uint64_t me = coop_ctr_me(), now = en_now(), stamp = coop_sess_frame_ns();
    uint32_t frame = coop_sess_frame_no();
    if (!(frame % 15)) held_rebuild();
    static uint64_t rec_ns;
    int rec = now - rec_ns >= SEC;
    if (rec) rec_ns = now;
    float links[COOP_MAX_PLAYERS + 1][3];
    int nl = coop_player_positions(links, COOP_MAX_PLAYERS);
    uint64_t my = coop_player_actor();
    if (my && coop_rd(my + COOP_ACTOR_POS, links[nl], 12)) nl++;
    // The newest stamp taken from each peer this frame is a sample of its clock; T per peer is fixed for the frame.
    int64_t newest[COOP_MAX_PLAYERS + 1] = {0}, T[COOP_MAX_PLAYERS + 1] = {0}, delay[COOP_MAX_PLAYERS + 1] = {0};
    uint32_t tele[COOP_MAX_PLAYERS + 1] = {0};
    static uint32_t tele_was[COOP_MAX_PLAYERS + 1];
    int have_t[COOP_MAX_PLAYERS + 1] = {0};
    int n_copy = 0, n_held = 0, n_owned = 0, n_think = 0;
    uint32_t turned = 0, leaks = 0, newest_run = 0;
    static uint32_t passed_sum, st_bytes, st_n;

    { void coop_an_plan(void); coop_an_plan(); }   // (each owned animal's send tier this frame: coop_animal.c)
    { void coop_an_standin_terror(Cpu *c); coop_an_standin_terror(c); }   // (the stand-ins give off terror, as Link does: coop_animal.c)
    // Pass 1: this game's enemies are read and stated; the others' states are taken.
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        // (an entry another game runs is read before its actor here appears, so its states and keys are there when it
        // comes: a new copy stood its first frame where the game made it, 1.12 m off a Lynel whose owner had set off,
        // as nothing was held to put it at, build/kack-refuse2; new_copy_place)
        if (!e->used || e->life == EN_UNSYNCED || (e->cell < 0 && (e->owner == me || !e->owner))) continue;
        if (e->cell < 0 && (frame + (uint32_t)i) % 8) continue;   // (an entry whose actor has not appeared: one frame in 8, its keys and places kept warm)
        uint64_t nb_t0 = e->cell < 0 ? plat_now_ns() : 0;
        EnCell *m = e->cell >= 0 ? &en_map[e->cell] : NULL;
        if (e->owner == me) {
            EnState *s = &e->cur;
            float was[3];
            int64_t was_ns = s->s.ns;
            memcpy(was, s->s.pos, 12);
            float pose[7];
            en_pose_of(e->actor, pose);
            memcpy(s->s.pos, pose, 12), memcpy(s->s.quat, pose + 3, 16);
            s->s.ns = (int64_t)stamp, s->hp = en_hp_of(e->actor);
            double dt = was_ns ? (double)((int64_t)stamp - was_ns) / 1e9 : 0;
            float d2 = 0;
            for (int k = 0; k < 3; k++) {
                float d = s->s.pos[k] - was[k];
                d2 += d * d;
                s->s.vel[k] = dt > 0.001 && dt < 0.2 ? (float)(d / dt) : 0;
            }
            if (was_ns && d2 > 1.5f * 1.5f) e->teleports++, memset(s->s.vel, 0, 12);   // (a jump, 1.5 m in a frame: not a path to follow; a Yiga footsoldier's blinks of 3 m were shown as a slide)
            s->s.teleports = e->teleports;
            uint32_t cmds[EN_SLOT_N];
            for (int k = 0; k < EN_SLOT_N; k++) cmds[k] = s->sl[k].cmd;
            slots_read(e->actor, s, 1);
            {   // A command of a frame, the owner's part (see slots_apply): slot 0's changes counted, and a command that
                // lasted EN_PCMD_FR frames or fewer carried in the states of the EN_PCMD_KEEP frames after it. Not for an
                // animal: one is stated as rarely as 5 times a second (coop_animal.c), so its carry would be 200 ms old.
                uint32_t now0 = s->nslot ? s->sl[0].cmd : 0;
                if (en_kind_animal(e->kind)) s->pcmd0 = 0, s->pfr0 = 0;
                else if (now0 != cmds[0]) {
                    uint32_t lasted = frame - e->c0_at;
                    s->pfr0 = (uint8_t)(cmds[0] && e->c0_at && lasted && lasted <= EN_PCMD_FR ? lasted : 0);
                    s->pcmd0 = s->pfr0 ? cmds[0] : 0;
                    s->cseq0++, e->c0_at = frame ? frame : 1;
                } else if (s->pfr0 && frame - e->c0_at > EN_PCMD_KEEP) s->pcmd0 = 0, s->pfr0 = 0;
            }
            {   // (its looks' bones as its last model phase left them: coop_enemy_pose.c, "An owner's looks")
                int coop_enemy_look_get(int cell, uint8_t b[EN_LK_N], int16_t q[EN_LK_N][4]);
                s->lkn = e->cell >= 0 ? (uint8_t)coop_enemy_look_get(e->cell, s->lkb, s->lkq) : 0;
                bk_of(e->actor, e->name, s);   // (its bound keys: bk_write)
                s->chg = 0;   // (not used)
                cnd_of(e->actor, e->name, s);   // (its Condition slots' touch bits: en_cond_phase)
                s->kst = swarm_state_of(e->actor, e->name);   // (a Gloom Hands swarm's kernel state: swarm_follow)
                ak_of(c, e->actor, e->name, s);   // (its node-written animation floats: ak_write)
                { void en_sweep_state(uint64_t actor, const char *name, EnState *s); en_sweep_state(e->actor, e->name, s); }   // (its sweep-out sets on: coop_enemy_arm.c)
                pick_state(e->actor, e->cell, s);   // (its animation's random picks: pick_hook)
            }
            {   // (within 60 m of a Link: what it stands on, riders; a fort Talus's bodies cached for its boards)
                float lp0[3];
                int nearl = 0;
                for (int k = 0; k < nl && !nearl; k++) { float dx = links[k][0] - s->s.pos[0], dz = links[k][2] - s->s.pos[2]; nearl = dx * dx + dz * dz < 60.f * 60.f; }
                if (nearl) rider_owner(c, e, s, frame); else s->sup_on = 0, e->sup_actor = 0;
                if (nearl && !strncmp(e->name, "Enemy_Golem_Fort", 16)) coop_enemy_fort_bodies(c, e->actor);
                (void)lp0;
            }
            slots_pace(e, s, dt, frame);
            for (int k = 0; k < s->nslot; k++) if (s->sl[k].cmd != cmds[k]) e->send_burst = 3;
            { uint32_t eq[EN_EQ_N]; equip_read(e->actor, eq, 1); if (memcmp(eq, s->eq, sizeof eq)) e->send_burst = 3; memcpy(s->eq, eq, sizeof eq); }
            { uint32_t att[EN_EQ_N]; uint8_t eqs[EN_EQ_N]; equip_read_more(e->actor, att, eqs, 1); if (memcmp(att, s->att, sizeof att) || memcmp(eqs, s->eqs, sizeof eqs)) e->send_burst = 3; memcpy(s->att, att, sizeof att), memcpy(s->eqs, eqs, sizeof eqs); }
            { int32_t ao; uint32_t ai; att_owner_read(e->actor, &ao, &ai); if (ai != s->ati) e->send_burst = 3; s->ato = ao, s->ati = ai; }   // (a placed device fused to its weapon: "A placed device")
            { uint64_t rg = coop_rd_ptr(en_comps(e->actor) + 0x3e8); int32_t rs = 0; if (rg) coop_rd(rg + 0x20, &rs, 4); if ((uint8_t)rs != s->rag) { e->send_burst = 3; rt_log("coop: en: rag: %s %016llx ragdoll state %d -> %d", e->name, (unsigned long long)e->id.a, s->rag, (int)rs); } s->rag = (uint8_t)rs; }
            {   // the model's hidden mask and the actor's fallback bit (test: logged when they change)
                uint64_t gmc = coop_rd_ptr(en_comps(e->actor) + 0x280);
                uint8_t hm = 0;
                uint32_t fl = 0;
                if (gmc) coop_rd(gmc + 0x9d, &hm, 1);
                coop_rd(e->actor + 0x444, &fl, 4);
                uint8_t vb = (uint8_t)(fl >> 23 & 1);
                hm = (uint8_t)((hm & 1) | ai_hidden(m) << 1 | ai_shown(m) << 2);   // (bit 1: its AI asked it hidden, bit 2 drawn: "The AI's hide")
                if (hm != s->hide || vb != s->vis) { e->send_burst = 3; rt_log("coop: en: hide: %s %016llx (run here) mask %02x -> %02x, bit %u -> %u, slot 0 plays %08x", e->name, (unsigned long long)e->id.a, s->hide, hm, s->vis, vb, s->nslot ? s->sl[0].cmd : 0); }
                s->hide = hm, s->vis = vb;
                {   // (its AI's no-hit and perception: "No-hit and perception")
                    uint8_t nh = atomic_load_explicit(&m->ai_nohit, memory_order_relaxed), pc = atomic_load_explicit(&m->ai_percept, memory_order_relaxed);
                    if (nh != s->ndpad[0] || pc != s->ndpad[1]) e->send_burst = 3;
                    s->ndpad[0] = nh, s->ndpad[1] = pc;
                }
                {   // (a Mucktorok's shark: "The shark's sleep and bind")
                    uint64_t shk = !strncmp(e->name, "Enemy_DungeonBoss_Zora", 22) ? shark_of(e->actor) : 0;
                    uint8_t sv = shk ? shark_stated(shk, m, e->epoch) : 0;
                    if (sv != s->akpad) e->send_burst = 3;
                    s->akpad = sv;
                }
                // The model controller's other looks (B.33; research R7b, R19): each a field with its own dirty bit in
                // the word at +0xac, set by nodes of the AI graph that a copy does not run: the ice look's amount
                // (+0x4c, node OneShotGameModelControllerSetIceEffect), +0x54, the death effect's amount (+0x58), the
                // fade (+0x5c, the fade-in of an enemy that appears), the hidden mask (+0x9b, SetVisible), the model
                // enabled (+0x9c, SetOnlyModelVisible), and +0x9e.
                float lf[4] = {0};
                uint8_t lb[4] = {0};
                if (gmc && coop_rd(gmc + 0x4c, &lf[0], 4) && coop_rd(gmc + 0x54, &lf[1], 12) && coop_rd(gmc + 0x9b, &lb[0], 2) && coop_rd(gmc + 0x9e, &lb[2], 1)) lb[3] = 1;
                if (memcmp(lf, s->look, sizeof lf) || memcmp(lb, s->lk, sizeof lb)) {
                    e->send_burst = 3;
                    static _Atomic int said_l;
                    if (atomic_fetch_add(&said_l, 1) < 60) rt_log("coop: en: look: %s %016llx (run here) ice %.2f, +0x54 %.2f, death %.2f, fade %.2f, hidden mask %02x, enabled %u, +0x9e %u", e->name, (unsigned long long)e->id.a, lf[0], lf[1], lf[2], lf[3], lb[0], lb[1], lb[2]);
                }
                memcpy(s->look, lf, sizeof lf), memcpy(s->lk, lb, sizeof lb);
            }
            brain_read(e->actor, &s->verb, &s->tgt);
            s->ntc = brain_who(brain_slot_actor(brain_slot(e->actor, 6)));   // (its noticed one: noticed_hold)
            {   // One target at a time, no flicker (design 9.4; B.22). The game's own rule can swap between two players at
                // about the same distance from one frame to the next (research G2 section 7). A change from one player to
                // another less than three seconds after the last change is put back: the enemy keeps the player it had
                // just turned to. A change to no one, or to something that is no player, is the game's own business.
                uint8_t t = s->tgt;
                int player = t && t != 0xff, was_player = e->tgt_cur && e->tgt_cur != 0xff;
                if (t != e->tgt_cur) {
                    // (a change to the owner's own choice, "One owner, two targets", is the last change: not put back. Nor is
                    // one between two players who stand together: the same place)
                    if (player && was_player && !(two_side(t, e->tgt_cur)) && now - e->tgt_since_ns < 3 * SEC && t != atomic_load(&m->two_choice)) {
                        atomic_store(&m->tgt_back, e->tgt_cur);
                        static _Atomic int said;
                        if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: target: %s %016llx turns from player %u to player %u %.1f s after its last change: put back", e->name, (unsigned long long)e->id.a, e->tgt_cur - 1, t - 1, (double)(now - e->tgt_since_ns) / 1e9);
                        s->tgt = e->tgt_cur;
                    } else e->tgt_cur = t, e->tgt_since_ns = now;
                }
            }
            {   // the battle-info component's words ([comps+0x140]: the flags at +0x38, the word at +0x40 in the low half and the
                // int at +0x90 in the high; research R15: the life gauge, the marks and the battle music hang on it)
                uint64_t bi = coop_rd_ptr(en_comps(e->actor) + 0x140);
                uint32_t f = 0, n = 0;
                uint16_t w = 0;
                if (bi) coop_rd(bi + 0x38, &f, 4), coop_rd(bi + 0x40, &w, 2), coop_rd(bi + 0x90, &n, 4);
                uint32_t b2 = (uint32_t)w | n << 16;
                s->blink = bi && (coop_rd_ptr(bi + 0x58) || coop_rd_ptr(bi + 0x60));   // (in the battle manager's list)
                if (f != s->binfo || b2 != s->binfo2) {
                    static _Atomic int said;
                    if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: battle info: %s %016llx (run here) flags %08x -> %08x, word %04x, count %d, on the list %u; brain verb %u", e->name, (unsigned long long)e->id.a, s->binfo, f, w, (int)n, s->blink, s->verb);
                    e->send_burst = 3;
                }
                s->binfo = f, s->binfo2 = b2;
            }
            {   // Its attack is a swift one (B.31; research R4 section 5): bit 7 of its game-balance client's word +0x34
                // ([comps+0x268]), which the node OneShotGameBalanceSetSwiftAttack of its attack's graph sets and
                // clears. A copy's graph does not run, so the bit is stated.
                uint64_t cl = coop_rd_ptr(en_comps(e->actor) + 0x268);
                uint32_t w34 = 0;
                uint8_t gb = cl && coop_rd(cl + 0x34, &w34, 4) ? (uint8_t)(0x80 | (w34 >> 7 & 1)) : 0;
                // (bit 1: this game's Link stands on or climbs it, so no other game claims it by its own Link's touch:
                // coop_enemy.c en_touched_here; read with bit 0 alone by the swift bit's reader)
                int en_touched_here(const En *e);   // coop_enemy.c
                if (en_touched_here(e)) gb |= 2;
                { int en_jav_held(uint64_t client); if (gb && en_jav_held(cl)) gb |= 4; }   // (bit 2: its client holds the perfect-dodge permission by the game's own bit, coop_enemy_fx.c)
                if (gb != s->gb) e->send_burst = 3;
                s->gb = gb;
                {   // its character controller's move state and velocity, for a copy that runs its action (B.38)
                    int en_act_cct_read(uint64_t actor, uint8_t *idx, float vel[3]);   // coop_enemy_act.c
                    uint8_t ci = 0;
                    float cv[3] = {0};
                    if (!en_act_cct_read(e->actor, &ci, cv)) ci = 0;
                    {   // (and its rotate type, bits 2 and 3 with 0x40: the cling of a Free controller, coop_enemy_act.c cct_write)
                        int en_act_cct_rot(uint64_t actor);   // coop_enemy_act.c
                        int rt = ci ? en_act_cct_rot(e->actor) : -1;
                        if (rt >= 0) ci |= (uint8_t)(0x40 | rt << 2);
                        uint64_t mb = ci ? main_body(e->actor) : 0;
                        if (mb && body_type(mb) == 0) ci |= 0x10;   // (made static by its own graph, a Pebblit asleep: "A static body at a take-over")
                        if ((ci & 3) == 2 && rt > 0 && ci != s->cct) {   // (an owner's cling as its own game holds it, for the take-over's line in cct_place)
                            uint64_t k = cct_k(e->actor), vt = k ? coop_rd_ptr(k) : 0, get = vt && cct_vt_ok(vt, "up direction") ? coop_rd_ptr(vt + 0x50) : 0;
                            float up[3] = {0, 0, 0}, rm[9] = {0};
                            uint64_t at = 0;
                            if (get) {
                                uint64_t x[31], sp = c->sp, pc = c->pc;
                                memcpy(x, c->x, sizeof x);
                                at = coop_guest_call(c, get, k, 0, 0, 0);
                                memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
                            }
                            if (at) coop_rd(at, up, 12);
                            coop_rd(e->actor + COOP_ACTOR_ROT, rm, 36);
                            static _Atomic int said_cl;
                            char nm[48];
                            int en_act_cct_rot_dump(uint64_t actor, char *out, int n);   // coop_enemy_act.c
                            char rb[200];
                            en_act_cct_rot_dump(e->actor, rb, sizeof rb);
                            if (atomic_fetch_add(&said_cl, 1) < 40)
                                rt_log("coop: en: cling: %s %llx (run here) in Free, rotate type %d: its move up direction %.2f %.2f %.2f, its up axis %.2f %.2f %.2f; rotate block +0x30.. %s",
                                       coop_actor_name(e->actor, nm, sizeof nm), (unsigned long long)e->actor, rt, up[0], up[1], up[2], rm[1], rm[4], rm[7], rb);
                        }
                    }
                    {   // (its controller's gravity for the resume's air write (resume_arm), read once a second and kept,
                        // kept per entry slot and keyed by the entry's id and epoch, so a new entry in a freed slot, or the
                        // same enemy back after a change of owner, reads its own at once and never states the old one's;
                        // cct bit 0x20: the gravity was read, so a real 0 0 0 is stated and a failed read is not taken
                        // for one: the lead's review of e6424dc7f)
                        static float g_keep[EN_N][3];
                        static uint32_t g_frame[EN_N];
                        static uint64_t g_ida[EN_N], g_idb[EN_N];
                        static uint8_t g_ok[EN_N];
                        int gi = (int)(e - en_tab);
                        uint32_t fr = coop_sess_frame_no();
                        uint64_t idb = (uint64_t)e->id.b << 32 | e->epoch;
                        if (g_ida[gi] != e->id.a || g_idb[gi] != idb) g_ida[gi] = e->id.a, g_idb[gi] = idb, g_frame[gi] = 0;
                        if (!g_frame[gi] || fr - g_frame[gi] >= 60) {
                            g_frame[gi] = fr | 1;
                            g_ok[gi] = ci && cct_gravity(c, e->actor, g_keep[gi]);
                            if (!g_ok[gi]) memset(g_keep[gi], 0, 12);
                        }
                        memcpy(s->cgrav, g_keep[gi], 12);
                        if (g_ok[gi] && ci) ci |= 0x20;
                    }
                    if (ci != s->cct) e->send_burst = 3;
                    s->cct = ci, memcpy(s->cvel, cv, 12);
                }
                {   // its action-sequence scheduler's running record's index under its brain verb ("The take-over
                    // resumes the owner's step")
                    int8_t si = sidx_of(e->actor);
                    if (si != s->sidx) e->send_burst = 3;
                    s->sidx = si;
                }
                {   // its AI's draws and put-aways (en_dp_owner), stated until the next
                    uint16_t dv = atomic_load_explicit(&m->dp_word, memory_order_relaxed);
                    if (dv != (uint16_t)(s->dp[0] | s->dp[1] << 8)) e->send_burst = 3;
                    s->dp[0] = (uint8_t)dv, s->dp[1] = (uint8_t)(dv >> 8);
                }
                {   // its Liftable's state (PLAN.md step 6.2): a copy left thrown in its own game while this one is not
                    // has its thrown attack ended there (lift_let_go). Logged at each change, so a run shows every lift
                    // and throw in the game that made it, beside the copies' lines.
                    uint64_t lb = coop_rd_ptr(en_comps(e->actor) + 0x300);
                    uint8_t on = 0, lift = 0;
                    int32_t ls = 0;
                    if (lb) {
                        if (coop_rd(lb + 0x30, &on, 1) && (on & 1)) coop_rd(lb + 0x34, &ls, 4);
                        lift = (uint8_t)(0x80 | (ls >= 0 && ls < 16 ? ls : 0x7f));
                    }
                    if (lift != s->lift) {
                        static _Atomic int said;
                        if ((s->lift & 0x7f) || (lift & 0x7f))
                            if (atomic_fetch_add(&said, 1) < 200)
                                rt_log("coop: en: lift: %s %016llx (run here): its Liftable state %d -> %d (2 to 4 bound, 6 thrown)", e->name, (unsigned long long)e->id.a, s->lift ? s->lift & 0x7f : -1, lift ? lift & 0x7f : -1);
                        e->send_burst = 3;
                    }
                    s->lift = lift;
                }
                uint8_t ar[2];
                void en_arm_read(uint64_t actor, uint8_t out[2]);   // coop_enemy_arm.c
                en_arm_read(e->actor, ar);
                if (memcmp(ar, s->arm, 2)) e->send_burst = 3;
                memcpy(s->arm, ar, 2);
            }
            { uint8_t wx = frame - m->wx_frame < 10 ? m->wx_type : 0; if (wx != s->wx) e->send_burst = 3; s->wx = wx; }   // (the magic weather its graph asks for: coop_enemy_fx.c)
            if (!((frame + (uint32_t)i) & 7)) attn_owner(e);
            {   // its AI memory (B.2)
                {   // (a Hinox's or a Lynel's gear and turn: gear_of; a change of gear sends at once)
                    uint8_t g0 = s->gon, r0 = s->rgear, q0 = s->qev;
                    gear_of(c, e->actor, e->name, s);
                    if (s->gon != g0 || s->rgear != r0 || s->qev != q0) e->send_burst = 3;
                }
                uint8_t mv = mv_of(e->actor, e->name);   // (a Horriblin's way of moving: mv_of)
                if (mv != s->mv) e->send_burst = 3;
                s->mv = mv;
                uint8_t mt = mat_read(c, e->actor, e->name, m);   // (what its model shows of its parts: mat_read)
                if (mt != s->mat) {
                    e->send_burst = 3;
                    if (s->mat && mt) rt_log("coop: en: part materials: %s %016llx (run here) %02x -> %02x", e->name, (unsigned long long)e->id.a, s->mat, mt);
                }
                s->mat = mt;
                uint16_t tx = tex_of(c, e->actor, e->name, m);   // (the ground's texture on a Talus, its arms, a Pebblit)
                if (tx != s->tex) e->send_burst = 3;
                s->tex = tx;
                {   // (asleep or awake: part_sleep_follow)
                    int32_t ast = 0;
                    uint8_t sl = coop_rd(e->actor + COOP_ACTOR_STATE, &ast, 4) ? (uint8_t)(0x80 | (ast == 6 || ast == 3)) : 0;
                    if (sl != s->slp) e->send_burst = 3;
                    s->slp = sl;
                }
                { uint8_t hb = hitb_read(c, e->actor, m, e->name); if (hb != s->hitb) e->send_burst = 3; s->hitb = hb; }   // (an Aerocuda's hit bodies)
                { uint8_t bu = bur_read(c, e->actor, m, e->name); if (bu != s->bur) e->send_burst = 3; s->bur = bu; }   // (a buried enemy's sensors and lock-on: "A buried enemy")
                {   // (a captain's device)
                    uint8_t dv = devon_read(e->actor, e->name);
                    if (dv != s->devon) {
                        e->send_burst = 3;
                        static _Atomic int said;
                        if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: device: %s %016llx (run here): its device %s", e->name, (unsigned long long)e->id.a, !dv ? "none" : dv & 1 ? "on" : "off");
                    }
                    s->devon = dv;
                }
                {   // (values its AI sets that a unit of its kind only applies: bb_read)
                    // (zeroed first: bb_read fills only its kind's keys and leaves the rest, and every other enemy's whole
                    // array, as it was. The stack's leftovers went with each state, about 9 changed words in every delta of
                    // the fleeing deer of game B, build/survey-animals-r8-Animals_Deer ("an: delta words"); the copy reads
                    // these only for a stated kind, so no copy changes)
                    float bv[8][3] = {{0}};
                    uint8_t bn = bb_read(e->actor, e->name, bv);
                    if (bn != s->bbn) e->send_burst = 3;
                    s->bbn = bn;
                    int en_bone_req_read(uint64_t actor, float out[16]);   // coop_enemy_pose.c
                    s->brn = (int16_t)en_bone_req_read(e->actor, s->brv);   // (-1 unless its bone modifier holds a request)
                    memcpy(s->bbv, bv, sizeof bv);
                }
                // (its head-shot mask: which of its weak points its AI turned off, coop_enemy_hit.c en_hsm_copy)
                uint64_t life = coop_rd_ptr(en_comps(e->actor) + 0x2f8);
                uint8_t hsm = 0;
                if (life && coop_rd(life + 0x114a, &hsm, 1)) { if (hsm != s->hsm || !s->hsm_on) e->send_burst = 3; s->hsm = hsm, s->hsm_on = 1; }
                uint8_t mm = mem_read(e->actor);
                if (mm != s->mem) { e->send_burst = 3; if (s->mem) rt_log("coop: en: memory: %s %016llx (run here) %02x -> %02x (bit 0 IsMagicWeather, 1 IsShootMagicObj)", e->name, (unsigned long long)e->id.a, s->mem, mm); }
                s->mem = mm;
            }
            { uint32_t dw = 0; uint64_t dc = coop_rd_ptr(en_comps(e->actor) + 0x1c8); if (dc) coop_rd(dc + 0x20, &dw, 4); if (dw != s->dstate) e->send_burst = 3; s->dstate = dw; }
            float near2 = 1e30f;
            for (int k = 0; k < nl; k++) {
                float dx = links[k][0] - s->s.pos[0], dy = links[k][1] - s->s.pos[1], dz = links[k][2] - s->s.pos[2], q = dx * dx + dy * dy + dz * dz;
                if (q < near2) near2 = q;
            }
            // every frame while a player is within EN_SEEN_M (40 m before 2026-11-25: past it, in survey's
            // beh-b1-spear-move, A stated the Junior p8e74 once in 399 and 933 ms as it threw a stone 63 to 67 m from B's
            // Link, and B's copy made none of its dig2, v_jump and v_Throw), every second frame while it moved, else once a
            // second (S 6.1)
            int due = near2 < EN_SEEN_M * EN_SEEN_M || d2 > 1e-6f || e->send_burst || now - e->sent_ns >= SEC;
            if (en_kind_animal(e->kind)) {   // (an animal's own rates and budget: coop_animal.c)
                int coop_an_due(const En *e, uint32_t frame, uint64_t now, float d2);
                due = coop_an_due(e, frame, now, d2);
            }
            if (e->send_burst) e->send_burst--;
            if (due) {
                MState ms;
                memset(&ms, 0, offsetof(MState, st));
                ms.key = key_of(e->id), ms.id = e->id, ms.epoch = e->epoch, ms.life = e->life, ms.st = *s;
                int len = (int)(offsetof(MState, st) + offsetof(EnState, sl) + s->nslot * sizeof s->sl[0]);
                uint32_t b0 = st_bytes;
                st_send(e, &ms, len, &st_bytes), st_n++;   // (the old format or the wire: st_send)
                if (en_kind_animal(e->kind)) { void coop_an_sent(const En *e, uint32_t bytes); coop_an_sent(e, st_bytes - b0); }   // (coop_animal.c's budget)
                e->sent_ns = now;
            }
            { void en_arm_stream_owner(int cell, Enid id); en_arm_stream_owner(e->cell, e->id); }   // (its node arms stated: coop_enemy_arm.c)
            { void en_seq_stream_owner(int cell, Enid id); en_seq_stream_owner(e->cell, e->id); }   // (its Sequential nodes' steps stated: coop_enemy_seq.c)
            {   // (a swarm's members stated: coop_enemy_flock.c; an animal's, a bird swarm, at its STATE's tier and in its budget)
                int en_flock_owner(Cpu *c, Enid id, uint64_t actor, int cell, int animal, int due);
                int an = en_kind_animal(e->kind), fb = en_flock_owner(c, e->id, e->actor, e->cell, an, due);
                if (an && fb > 0) { void coop_an_flock_sent(const En *e, uint32_t bytes); coop_an_flock_sent(e, (uint32_t)fb); }
            }
            { void en_carry_owner(Cpu *c, Enid id, uint64_t enemy, int cell); en_carry_owner(c, e->id, e->actor, e->cell); }   // (what it drives stated: coop_enemy_carry.c)
            coop_mount_owner(c, e, due);   // a horse's or an animal's gait, tack and rider, an enemy's horse (coop_mount.c)
            uint32_t let = atomic_exchange(&m->passed, 0);
            n_owned++, passed_sum += let;
            gmc_log(e->actor, "run here");
            if (rec && coop_debug() && s->sup_on) rider_say(c, e, e->sup_actor, e->sup_k, e->sup_id, 0);
            if (rec && coop_debug()) {
                // The owner's animation once a second, as the copy's line below gives it (the tester's Lynel play on
                // 0c71f55f: an owner after a take-over stood with its clip clock running on, which no line of an owner
                // showed). check.py reads "AS_update runs 0" of an enemy near a Link as a FAIL, in either role.
                uint64_t a = e->actor, comps = en_comps(a), ac = comps ? coop_rd_ptr(comps + 0x40) : 0, g = anim_g(a), d8 = 0, body = main_body(a);
                uint64_t gl = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x3989e40));
                uint32_t a3fc = 0, g124 = 0, calls = atomic_exchange(&m->clip_calls, 0), ours = atomic_exchange(&m->clip_ours, 0), red = atomic_exchange(&m->clip_red, 0), maskc = atomic_exchange(&m->clip_maskc, 0);
                atomic_store(&m->clip_polls, 0), atomic_store(&m->clip_seen_c, 0);
                uint8_t ac9c = 0, gfl = 0, verb = 0, tgt = 0;
                float ac98 = -1, v = sqrtf(s->s.vel[0] * s->s.vel[0] + s->s.vel[2] * s->s.vel[2]);
                int have = g && coop_rd(g + 0xd8, &d8, 8);
                if (g) coop_rd(g + 0x124, &g124, 4);
                if (ac) coop_rd(ac + 0x98, &ac98, 4), coop_rd(ac + 0x9c, &ac9c, 1);
                if (gl) coop_rd(gl + 0x48, &gfl, 1);
                coop_rd(a + 0x3fc, &a3fc, 4);
                brain_read(a, &verb, &tgt);
                // (and the brain's change flags and its scheduler's running record: research R43's repro line)
                uint64_t bsa = brain_bsa(a), rec = bsa ? coop_rd_ptr(bsa + 0x1a88 + 0xb80) : 0;
                uint32_t f24 = 0;
                uint8_t rv = 0, rs = 0;
                if (bsa) coop_rd(bsa + 0x24, &f24, 4), coop_rd(bsa + 0x1a88 + 0xc26, &rs, 1);
                if (rec) coop_rd(rec + 0x11a, &rv, 1);
                // (counted only against a line of the same animation player within 2 s: in the beh-p4 unarmed record an
                // insect made again under its id and taken over printed the new G+0xd8 less the old actor's, 2^64 - 1636
                // runs, and a Bokoblin claimed after it rested counted from its last line before the rest, 70 runs in 59
                // calc entries; check.py read both as an update made twice in a frame)
                if (have && m->own_have && m->own_g == g && now - m->own_ns <= 2 * SEC && d8 >= m->own_d8)
                    rt_log("coop: en: clip: %016llx %llx (run here): AS_update runs %llu (of %u calc entries, %u of the runs ours, %u entries in the reduced body, %u driven through the 0xc4 pause mask) in the last second; G+0x124 %08x, actor+0x3fc %08x, AC+0x98 %.3f, AC+0x9c %02x, global +0x48 %02x; body type %d, level speed %.2f m/s; brain verb %u, BSA+0x24 %08x, its scheduler's record of verb %u, status %u",
                           (unsigned long long)e->id.a, (unsigned long long)a, (unsigned long long)(d8 - m->own_d8), calls, ours, red, maskc, g124, a3fc, ac98, ac9c, gfl, body ? body_type(body) : -1, v, verb, f24, rv, rs);
                m->own_d8 = d8, m->own_g = g, m->own_ns = now, m->own_have = (uint8_t)have, m->clip_mark = d8;   // (and the copy line's mark, should it become a copy)
            }
            if (e->life == EN_LIVE) { uint32_t rf = atomic_load(&m->run_frame); n_think++; if (rf && (!newest_run || (int32_t)(rf - newest_run) > 0)) newest_run = rf; }
            // (ten samples a second; every frame while it moves faster than 4 m/s, so the report can place a fast enemy)
            if (coop_debug() && (now - e->log_ns >= SEC / 10 || s->s.vel[0] * s->s.vel[0] + s->s.vel[1] * s->s.vel[1] + s->s.vel[2] * s->s.vel[2] > 16.f)) {
                char cmd[40] = "";
                anim_cmd(anim_slot(anim_g(e->actor), 0), cmd, sizeof cmd);
                e->log_ns = now;
                rt_log("coop: en: pos: %lld %016llx o %.3f %.3f %.3f %.4f %.4f %.4f %.4f %s %.2f hp %d", (long long)stamp, (unsigned long long)e->id.a, s->s.pos[0], s->s.pos[1], s->s.pos[2],
                       s->s.quat[0], s->s.quat[1], s->s.quat[2], s->s.quat[3], cmd[0] ? cmd : "-", s->nslot ? s->sl[0].c[s->sl[0].cur].clock : 0.f, s->hp);
            }
            e->st_last_ns = e->st_pass_ns = 0;   // (a copy's gap diagnostics begin afresh when it is a copy again: the commit review of 75991dcb)
            continue;
        }
        int id = en_peer_id(e->owner);
        if (!id) continue;
        MState ms;
        uint64_t age = 0;
        int len = st_latest(id, e, &ms, &age);
        {   // (how often this pass reads the copy's state, against how often its owner sends: the longest pass gap)
            int64_t pn = (int64_t)coop_sess_frame_ns();
            if (e->st_pass_ns && pn - e->st_pass_ns > (int64_t)e->st_pass_ms * 1000000) e->st_pass_ms = (uint32_t)((pn - e->st_pass_ns) / 1000000);
            e->st_pass_ns = pn;
        }
        if (len >= (int)(offsetof(MState, st) + offsetof(EnState, sl)) && enid_eq(ms.id, e->id) && ms.epoch == e->epoch && age < 2 * SEC &&
            ms.st.nslot <= EN_SLOT_N && len == (int)(offsetof(MState, st) + offsetof(EnState, sl) + ms.st.nslot * sizeof ms.st.sl[0])) {
            int64_t top = e->snap_w ? e->st[(e->snap_w - 1) % EN_SNAP_N].s.ns : 0;
            if (ms.st.s.ns > top) {
                EnState *d = &e->st[e->snap_w++ % EN_SNAP_N];
                memset(d, 0, sizeof *d);
                memcpy(d, &ms.st, offsetof(EnState, sl) + ms.st.nslot * sizeof ms.st.sl[0]);
                e->st_used++, e->st_new_ns = en_now();   // (when its newest state came: a stated support ages out with it, en_rider_platform)
                if (e->st_last_ns && ms.st.s.ns - e->st_last_ns > (int64_t)e->st_gap_ms * 1000000) e->st_gap_ms = (uint32_t)((ms.st.s.ns - e->st_last_ns) / 1000000);
                e->st_last_ns = ms.st.s.ns;
                if (ms.st.s.ns > newest[id]) newest[id] = ms.st.s.ns;
            }
        }
        coop_mount_take(e, id);   // (after its STATE: a MOUNT is kept with the owner's stamp of the STATE that came with it, coop_mount.c)
        if (nb_t0) nb_n++, nb_ns += plat_now_ns() - nb_t0;
    }
    // This game's world stands (a menu): the calcs go on, but no graph runner is entered any more for any enemy this
    // game runs. A far enemy's runners come a few times a second, so a second without one for all of them is the
    // sign. The heartbeat then says PAUSED (coop_sess.c), which is what lets another game take a fight over.
    atomic_store(&en_world_stands, n_think && newest_run && frame - newest_run > 60);
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        if (newest[id]) coop_sess_clock_sample(id, newest[id]);
        have_t[id] = coop_sess_clock(id, 16666667ull, &T[id], &delay[id], &tele[id]);
        en_shot_T(id, have_t[id] ? T[id] : 0);
    }
    nc_publish(T, have_t, me);   // (the places a new copy's first pre-calc is put at: new_copy_put)
    { void coop_dragon_frame(Cpu *c, const int64_t *T, const int64_t *delay, const int *have_t); coop_dragon_frame(c, T, delay, have_t); }   // (the sky dragons' flight and shots: coop_dragon.c)
    if (rec && nb_n) {   // (the entries read before their actor appeared, and their time: the lead's review of 35c84507)
        rt_log("coop: en: copy pass: %u reads of entries whose actor has not appeared, %.3f ms in all in the last second; %d places for new copies", nb_n, (double)nb_ns / 1e6, nc_n);
        nb_n = 0, nb_ns = 0;
    }

    // Pass 2: what each copy shows at T of its owner (S 6.3).
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->life == EN_UNSYNCED || e->cell < 0 || e->owner == me) continue;
        EnCell *m = &en_map[e->cell];
        int st = atomic_load(&m->state), id = en_peer_id(e->owner);
        if (st == EM_COPY) n_copy++; else if (st == EM_HELD || st == EM_NEW) n_held++;
        turned += atomic_exchange(&m->turned, 0), leaks += atomic_load(&m->leaks);
        if (st != EM_COPY || !id || !have_t[id] || !e->snap_w) continue;
        { void en_pose_T(int cell, int64_t T); en_pose_T(e->cell, T[id]); }   // (the owner's instant its pose is shown at: coop_enemy_pose.c)
        { void en_arm_stream_copy(int cell, Enid id, int owner_peer, int64_t T); en_arm_stream_copy(e->cell, e->id, id, T[id]); }   // (its owner's node arms that hold T: coop_enemy_arm.c)
        { void en_seq_stream_copy(int cell, Enid id, int owner_peer, int64_t T); en_seq_stream_copy(e->cell, e->id, id, T[id]); }   // (its owner's Sequential steps, read with T: coop_enemy_seq.c)
        { void en_flock_copy(int cell, Enid id, int owner_peer, int64_t T); en_flock_copy(e->cell, e->id, id, T[id]); }   // (its owner's swarm members about T: coop_enemy_flock.c)
        { void en_carry_copy(Cpu *c, int cell, Enid id, int owner_peer, uint64_t enemy); en_carry_copy(c, e->cell, e->id, id, e->actor); }   // (what its owner drives: coop_enemy_carry.c)
        { void en_act_stream_copy(int cell, Enid id, uint64_t owner_inc, int owner_peer); en_act_stream_copy(e->cell, e->id, e->owner, id); }   // (its owner's newest Main repeat: coop_enemy_act.c)
        uint32_t cnt = e->snap_w < EN_SNAP_N ? e->snap_w : EN_SNAP_N;
        const EnState *a = NULL, *b = NULL;
        for (uint32_t k = 0; k < cnt; k++) {   // newest first
            const EnState *s = &e->st[(e->snap_w - 1 - k) % EN_SNAP_N];
            if (s->s.ns > T[id]) b = s; else { a = s; break; }
        }
        int hold = 0, jump = tele[id] != tele_was[id];
        uint32_t stood = 0;   // slots whose clock the owner's game held still between its two newest states
        int run_on = 0;       // no state after T: the clocks run on from the newest at the pace its owner's game ran them (slots_pace)
        float pos[3], quat[4];
        const EnState *sl = a ? a : b;
        double ahead = 0;
        if (a && b && b->s.teleports == a->s.teleports && b->s.ns - a->s.ns < (int64_t)(SEC / 2)) {
            double h = (double)(b->s.ns - a->s.ns) / 1e9, t = (double)(T[id] - a->s.ns) / (double)(b->s.ns - a->s.ns);
            double t2 = t * t, t3 = t2 * t, h00 = 2 * t3 - 3 * t2 + 1, h10 = t3 - 2 * t2 + t, h01 = -2 * t3 + 3 * t2, h11 = t3 - t2;
            for (int k = 0; k < 3; k++) pos[k] = (float)(h00 * a->s.pos[k] + h10 * h * a->s.vel[k] + h01 * b->s.pos[k] + h11 * h * b->s.vel[k]);
            quat_slerp(a->s.quat, b->s.quat, (float)t, quat);
            ahead = (double)(T[id] - a->s.ns) / 1e9;
        } else if (a) {   // no state after T: the newest is held, and the clips with it
            memcpy(pos, a->s.pos, 12), memcpy(quat, a->s.quat, 16);
            double gap = (double)(T[id] - a->s.ns) / 1e9;
            float sp2 = a->s.vel[0] * a->s.vel[0] + a->s.vel[1] * a->s.vel[1] + a->s.vel[2] * a->s.vel[2];
            ahead = gap < 0 ? 0 : gap < 2.5 ? gap : 2.5;   // (a standing enemy is stated once a second: its clips run on between)
            hold = !b && gap > 0.25 && sp2 > 0.01f, jump |= b != NULL, run_on = 1;
            // (an animal is stated as often as its distance to the Link that sees it asks, down to 5 times a second
            // within 120 m (coop_animal.c): past its newest state it goes on along that state's velocity for up to 0.25 s, as
            // it would between two states, rather than standing until the next comes)
            if (!hold && !b && en_kind_animal(e->kind) && gap > 0 && sp2 > 0.01f)
                for (int k = 0; k < 3; k++) pos[k] += a->s.vel[k] * (float)gap;
            if (hold) e->st_held++, ahead = 0;
            // A clip its owner's game held still between its two newest states is not run on here: the owner's game
            // may stop a far enemy's clip (its own LOD) while the slot's stated rate stays 1. In PLAN step 6.1's
            // plateau run both Links had fallen off the plateau, 89 m below the enemies and 30 to 36 m off
            // horizontally; game B stated its Bokoblin Senior once a second, its Search clip standing at one clock for
            // 15 s, and the copy in A, run on at the stated rate, played 30 units ahead and was written back at each
            // state: the phase fail. Stood: the same command, play and controller, and the clock moved under 0.05
            // units in at least 20 ms. A clock that went back (a loop, a restart) or one state only: the stated rate.
            // (Only this branch: between two states 0.5 s apart or less the clocks are taken as before.)
            const EnState *p = NULL;
            for (uint32_t k = 0; k < cnt && !p; k++) {
                const EnState *s = &e->st[(e->snap_w - 1 - k) % EN_SNAP_N];
                if (s->s.ns < a->s.ns) p = s;
            }
            if (!hold && p && p->s.teleports == a->s.teleports && a->s.ns - p->s.ns >= (int64_t)(SEC / 50))
                for (int k = 0; k < a->nslot && k < p->nslot && k < 32; k++) {
                    const EnSlot *x = &a->sl[k], *y = &p->sl[k];
                    if (x->cmd && x->cmd == y->cmd && x->play_no == y->play_no && x->cur == y->cur && x->cur < EN_CTRL_N && x->rate > 0) {
                        float moved = x->c[x->cur].clock - y->c[y->cur].clock;
                        if (moved >= 0 && moved < 0.05f) stood |= 1u << k;
                    }
                }
            if (stood) e->st_stood++;
        } else {          // T is before every state kept: the oldest, as it is
            memcpy(pos, b->s.pos, 12), memcpy(quat, b->s.quat, 16);
        }
        if (e->kind == KIND_ANIMAL || e->kind == KIND_SMALL) an_ease_pos(i, e, a, b, T[id], jump || ((sl->lift & 0x80) && (sl->lift & 0x7f)), pos);   // (its step at a new state faded out; not while its owner states it lifted, carried or thrown: a Kokko is, and stands in a Link's hands)
        { void en_carry_frame(int cell, const float pos[3], const float quat[4]); en_carry_frame(e->cell, pos, quat); }   // (its owner's world place, before rider_copy: what it drives is put in this frame, coop_enemy_carry.c)
        if (a && b && b->s.teleports == a->s.teleports && b->s.ns - a->s.ns < (int64_t)(SEC / 2)) rider_copy(c, e, a, b, (double)(T[id] - a->s.ns) / (double)(b->s.ns - a->s.ns), pos, quat);
        else rider_copy(c, e, a ? a : b, NULL, 0, pos, quat);   // (a rider on its own platform's body, as its owner stands on its own: rider_copy)
        if (!strncmp(e->name, "Enemy_Golem_Fort", 16)) coop_enemy_fort_bodies(c, e->actor);   // (its boards' frame: coop_enemy_deck_frame)
        {   // (its owner's looks at the same T, for its model phase: coop_enemy_pose.c, "An owner's looks")
            void coop_enemy_look_set(int cell, const EnState *a, const EnState *b, float f);
            if (a && b && b->s.ns > a->s.ns && b->s.ns - a->s.ns < (int64_t)(SEC / 2)) coop_enemy_look_set(e->cell, a, b, (float)((double)(T[id] - a->s.ns) / (double)(b->s.ns - a->s.ns)));
            else coop_enemy_look_set(e->cell, a ? a : b, NULL, 0);
        }
        coop_check_nudge(e->actor, e->id.a, pos);   // (a test of the mismatch checker, TOTK_COOP_TEST_NUDGE: coop_check.c)
        uint32_t s0 = atomic_load(&m->seq);
        atomic_store_explicit(&m->seq, s0 + 1, memory_order_release);
        memcpy(m->show_pos, pos, 12), memcpy(m->show_quat, quat, 16);
        // The owner's enemy began a flinch (a partial ragdoll, by its own player's blow or anything else): the copy's is
        // asked of its own ragdoll component, unless this game's player just struck it and it flinched here already.
        // (no flinch is asked of the copy's own ragdoll component any more: see en_copy_hook, the ragdoll start)
        memcpy(m->show_bbv, sl->bbv, sizeof m->show_bbv);
        m->show_brn = sl->brn, memcpy(m->show_brv, sl->brv, sizeof m->show_brv);
        m->show_gauge = sl->binfo2 & 1;
        memcpy(m->show_vel, sl->s.vel, sizeof m->show_vel);
        m->show_nohit = sl->ndpad[0], m->show_percept = sl->ndpad[1], m->show_shark = sl->akpad, m->show_cdw = sl->cdw, m->show_kst = sl->kst, m->show_rag = sl->rag, m->show_hide = sl->hide, m->show_mem = sl->mem, m->show_mv = sl->mv, m->show_tex = sl->tex, m->show_mat = sl->mat, m->show_slp = sl->slp, m->show_bbn = sl->bbn, m->show_hitb = sl->hitb, m->show_bur = sl->bur, m->show_devon = sl->devon, m->show_hsm = sl->hsm, m->show_hsm_on = sl->hsm_on, m->show_gon = sl->gon, m->show_bkm = sl->bkm, memcpy(m->show_bkv, sl->bkv, sizeof m->show_bkv), m->show_swn = sl->swn, memcpy(m->show_swh, sl->swh, sizeof m->show_swh), m->show_akm = sl->akm, memcpy(m->show_akv, sl->akv, sizeof m->show_akv), m->show_pkn = sl->pkn <= EN_PK_N ? sl->pkn : 0, m->show_rgear = sl->rgear, m->show_qev = sl->qev, m->show_g30 = sl->g30, m->show_stx = sl->stx, m->show_verb = sl->verb, m->show_tgt = sl->tgt, m->show_ntc = sl->ntc, m->show_wx = sl->wx, m->show_binfo = sl->binfo, m->show_blink = sl->blink, m->show_bhave = 1, m->show_gb = sl->gb, m->show_lift = (sl->lift & 0x80) && (sl->lift & 0x7f) < 16 ? sl->lift : 0, m->show_dp = (uint16_t)(sl->dp[0] | sl->dp[1] << 8), m->show_cct = sl->cct, memcpy(m->show_cvel, sl->cvel, 12), memcpy(m->show_cgrav, sl->cgrav, 12), m->show_sidx = sl->sidx, memcpy(m->show_arm, sl->arm, 2), memcpy(m->show_look, sl->look, sizeof m->show_look), memcpy(m->show_lk, sl->lk, sizeof m->show_lk), memcpy(m->show_gq, sl->gq, 4), memcpy(m->show_pk, sl->pk, sizeof m->show_pk);
        // (another game's numbers, written to a controller: a velocity or a gravity no enemy has is not taken, and its move
        // state goes with the velocity: README rule 7)
        for (int k = 0; k < 3; k++) {
            if (!isfinite(m->show_cvel[k]) || fabsf(m->show_cvel[k]) > 1000.f) { m->show_cct = 0, memset(m->show_cvel, 0, 12); break; }
        }
        for (int k = 0; k < 3; k++)
            if (!isfinite(m->show_cgrav[k]) || fabsf(m->show_cgrav[k]) > 1000.f) { m->show_cct &= (uint8_t)~0x20, memset(m->show_cgrav, 0, 12); break; }
        // (show_teleport bit 0: shown as a jump, a teleport or two states over half a second apart; bit 1: a teleport
        // alone, its owner's clock or its stream's (e->teleports, a move over 1.5 m in a frame) jumping between a and b:
        // the old owner's ease (ho_ease) snaps there, as a standing enemy's two states a second apart are no teleport)
        int warp = tele[id] != tele_was[id] || (a && b && b->s.teleports != a->s.teleports);
        m->show_nslot = sl->nslot, m->show_sns = sl->s.ns, m->show_hold = (uint8_t)hold, m->show_teleport = (uint8_t)(jump | warp << 1), m->show_hp = sl->hp, m->show_dstate = sl->dstate;
        m->show_ndn = sl->ndn <= EN_ND_N ? sl->ndn : 0, memcpy(m->show_nd, sl->nd, sizeof m->show_nd);   // (its active clip nodes: "The drawn clip nodes")
        m->show_pcmd0 = sl->pcmd0, m->show_cseq0 = sl->cseq0, m->show_pfr0 = sl->pfr0;   // (its slot-0 carry: slots_apply, "A command of a frame")
        m->show_c0key = (uint32_t)e->owner ^ (uint32_t)(e->owner >> 32) ^ e->epoch * 2654435761u;   // (and whose count it is)
        {   // (slot 0's fade at T: stepped by its speed x the 30ths since, to 1 at most; -1 not stated)
            float f = sl->fd[0] >= 0 && sl->fd[0] < 1 && sl->fd[1] > 0 ? sl->fd[0] + sl->fd[1] * (float)(ahead * 30.0) : sl->fd[0];
            m->show_fd = f > 1 ? 1 : f;
        }
        for (int k = 0; k < sl->nslot; k++) {
            // (a command the shown slot leaves now: its owner's last stated clock under it, from the newest state before
            // this one that still had it. The owner states an enemy near a Link every frame, so that is its clock in its
            // owner's last frame of the command, which the shown clock, the newest state's run on by its rate, can fall
            // short of by a fraction: copy_as_make, "A command's last frames")
            if (k < 4 && m->show_on && m->show_slot[k].cmd && sl->sl[k].cmd != m->show_slot[k].cmd) {
                const EnState *pv = NULL;
                for (uint32_t j = 0; j < cnt && !pv; j++) {
                    const EnState *s = &e->st[(e->snap_w - 1 - j) % EN_SNAP_N];
                    if (s->s.ns < sl->s.ns && k < s->nslot && s->sl[k].cmd == m->show_slot[k].cmd && s->sl[k].cur < EN_CTRL_N) pv = s;
                }
                m->show_endcmd[k] = pv ? m->show_slot[k].cmd : 0, m->show_endfr[k] = coop_sess_frame_no();
                m->show_endc[k] = pv ? pv->sl[k].c[pv->sl[k].cur].clock : -1.f;
                m->show_endcur[k] = pv ? pv->sl[k].cur : 0xff, m->show_endplay[k] = pv ? pv->sl[k].play_no : 0;
            }
            m->show_slot[k] = sl->sl[k];
            m->show_ndc[k] = sl->sl[k].cur < EN_CTRL_N ? sl->sl[k].c[sl->sl[k].cur].clock : 0;   // (the clock its nodes were read with, before it is moved on to T)
            // each controller's clock at T: the stated one plus the rate times the time since (30ths of a second)
            // (not for a clip its owner's game held still: see the branch above; run on past the newest state, at the
            // pace its owner's game moved it, slots_pace)
            // (and between two states too, at the pace its owner's game moves it: an owner its own game slowed (its LOD,
            // one step in 3 to 7 frames) stated its rate 1 while its clock crept, so the clock at T ran ahead of its next
            // state and the copy's ahead-cut held it at rate 0 for 2 to 5 frames after each step, its owner's staircase:
            // the copies held 12 to 39 times a second in the Boss Bokoblin repro (research enemy/gaps R55).)
            double rate = sl->sl[k].rate;
            if (sl->sl[k].pace) {
                rate *= (sl->sl[k].pace - 1) / 254.0;
                if (!k && run_on) e->st_paced++, e->st_pace = sl->sl[k].pace;
            }
            if (sl->sl[k].trate && sl->sl[k].trate < 255) {   // (its owner's slow motion: slots_pace)
                rate *= (sl->sl[k].trate - 1) / 254.0;
                if (!k && sl->sl[k].trate < 250) atomic_fetch_add(&n_slow_played, 1), slow_say();
            }
            // A new play between the two states about T (the lead's item of 2026-11-26): the later state shows the same
            // command on the same controller more than a unit under the earlier one, so its owner played it again at
            // about b's time less b's clock at the rate. From that moment the clock shown is b's run back to T, not a's run
            // on past it. Animal_Insect_H's 0bd501c0, which its AI plays again at 9.0, ran to 10.5 on the copy (three
            // frames at 0.5) every time, in build/beh-live-two-hand and beh-moblin-bow: an animal is stated every few
            // frames (coop_animal.c coop_an_due), and until T reached the state after the restart the one before ran on.
            // Only the clock: places are as before, and no state is sent for it (an owner's send at the restart,
            // 287db164f, was taken out on main).
            int fell = 0;
            if (a && b && sl == a && b->s.teleports == a->s.teleports && b->s.ns - a->s.ns < (int64_t)(SEC / 2) && k < b->nslot && rate > 0) {
                const EnSlot *x = &a->sl[k], *y = &b->sl[k];
                if (x->cmd && x->cmd == y->cmd && x->cur == y->cur && x->cur < EN_CTRL_N && y->c[y->cur].clock < x->c[x->cur].clock - 1.f) {
                    int64_t tr = b->s.ns - (int64_t)((double)y->c[y->cur].clock / (rate * 30.0) * 1e9);
                    if (tr <= a->s.ns) tr = a->s.ns + 1;
                    if (T[id] >= tr) {
                        double back = (double)(T[id] - b->s.ns) / 1e9;   // (T is before b: negative)
                        m->show_slot[k] = *y, m->show_ndc[k] = y->c[y->cur].clock, fell = 1;
                        for (int j = 0; j < EN_CTRL_N; j++) {
                            float cj = m->show_slot[k].c[j].clock + (float)(rate * back * 30.0);
                            m->show_slot[k].c[j].clock = cj > 0 ? cj : 0;
                        }
                        static _Atomic uint32_t n_fell;
                        uint32_t nf = atomic_fetch_add(&n_fell, 1) + 1;
                        if (nf <= 20 || !(nf % 2000))
                            rt_log("coop: en: clip: %s %016llx slot %d: its owner played it again between two states (%.1f, then %.1f): shown from the later one, at %.2f (%u so far)",
                                   e->name, (unsigned long long)e->id.a, k, x->c[x->cur].clock, y->c[y->cur].clock, m->show_slot[k].c[y->cur].clock, nf);
                    }
                }
            }
            if (!fell && !(k < 32 && stood >> k & 1)) {
                // (between two states of one play never past what the later one states: the first frame of a slow motion, as
                // an attacker's after its blow landed, is stated at the full rate by the state before it, so the copy ran half
                // a unit ahead and armed 40 ms before its owner: build/pose58d/Bokoblin, 14747.53 and 14749.60, PLAN.md E40)
                const EnSlot *x = &sl->sl[k], *y = a && b && sl == a && b->s.teleports == a->s.teleports && k < b->nslot ? &b->sl[k] : NULL;
                float cap = y && x->cmd && x->cmd == y->cmd && x->cur == y->cur && x->cur < EN_CTRL_N && y->c[y->cur].clock >= x->c[x->cur].clock ? y->c[y->cur].clock - x->c[x->cur].clock : INFINITY;
                float run = (float)(rate * ahead * 30.0);
                for (int j = 0; j < EN_CTRL_N; j++) m->show_slot[k].c[j].clock += run < cap ? run : cap;
            }
        }
        m->show_on = 1;
        atomic_store_explicit(&m->seq, s0 + 2, memory_order_release);
        e->hp = sl->hp;
        gmc_log(e->actor, "copy");
        {   // (its owner's AI's last request, once on its drawn bit as the node would: "The AI's hide")
            uint8_t req = sl->hide & 2 ? 0x80 : sl->hide & 4 ? 0x81 : 0;
            uint32_t *dw = (uint32_t *)(uintptr_t)(e->actor + 0x444), fl = 0;
            int had = coop_rd(e->actor + 0x444, &fl, 4) ? (int)(fl >> 23 & 1) : -1, to = -1;
            if (had >= 0 && req && atomic_exchange(&m->ai_vis_app, req) != req) to = req & 1;
            else if (!req && m->ai_bit && sl->vis) to = 1;   // (hidden here, and its owner, asked nothing of late, is drawn)
            if (had >= 0 && to >= 0) {
                if (to) __atomic_fetch_or(dw, 0x800000u, __ATOMIC_SEQ_CST);
                else __atomic_fetch_and(dw, ~0x800000u, __ATOMIC_SEQ_CST);
                m->ai_bit = !to;
                static int said_s;
                if (said_s++ < 80) rt_log("coop: en: ai hide: the copy %s %016llx %s as its owner's %s (its drawn bit was %d)", e->name, (unsigned long long)e->id.a, to ? "drawn" : "hidden", req ? "AI asked" : "is", had);
            }
        }
        if (coop_debug()) {   // (record) the copy's own hidden mask and bit against its owner's
            uint64_t gmc = coop_rd_ptr(en_comps(e->actor) + 0x280);
            uint8_t hm = 0;
            uint32_t fl = 0;
            static uint8_t was[EN_N][4];
            if (gmc) coop_rd(gmc + 0x9d, &hm, 1);
            coop_rd(e->actor + 0x444, &fl, 4);
            uint8_t vb = (uint8_t)(fl >> 23 & 1);
            if (was[i][0] != hm || was[i][1] != vb || was[i][2] != sl->hide || was[i][3] != sl->vis)
                rt_log("coop: en: hide: %s %016llx (copy) own mask %02x bit %u; its owner's mask %02x bit %u", e->name, (unsigned long long)e->id.a, hm, vb, sl->hide, sl->vis);
            was[i][0] = hm, was[i][1] = vb, was[i][2] = sl->hide, was[i][3] = sl->vis;
        }
        if (coop_debug() && (frame & 15) == (uint32_t)((i + 5) & 15)) {   // (the record: the copy's battle-info words against its owner's, at each change)
            uint64_t bi = coop_rd_ptr(en_comps(e->actor) + 0x140);
            uint32_t f = 0, n = 0;
            uint16_t w = 0;
            static uint32_t was[EN_N][2];
            static int said;
            if (bi) coop_rd(bi + 0x38, &f, 4), coop_rd(bi + 0x40, &w, 2), coop_rd(bi + 0x90, &n, 4);
            if ((was[i][0] != f || was[i][1] != sl->binfo) && said++ < 80)
                rt_log("coop: en: battle info: %s %016llx (copy) own flags %08x word %04x count %d; its owner's flags %08x word %04x count %d", e->name, (unsigned long long)e->id.a, f, w, (int)n, sl->binfo, sl->binfo2 & 0xffff, (int)(sl->binfo2 >> 16));
            was[i][0] = f, was[i][1] = sl->binfo;
        }
        // What a copy came with and its owner's does not hold (PLAN.md W19). Until a slot held once what its owner's does, the
        // first difference in it is the start's, its own placement's thing, and none changed hands: let go of at once, not
        // after the three looks below, which are for a weapon on its way between two states. A camp's Bokoblins had let
        // their weapons go before the other player came; that game's copies came with theirs in hand and let them go 0.9 to
        // 1.6 s later, the dropped ones shown on the ground meanwhile (build/star1130, seven). Two empty hands count as
        // agreed only once its calc runs and it is two seconds old: its own thing may come later. The let-go alone: what its
        // owner's holds and it does not may have its own create on the way.
        if (m->eq_seen != 0xff && (frame & 3) == (uint32_t)(i & 3)) {
            uint32_t eq[EN_EQ_N];
            uint8_t drop = 0;
            int ran = frame - m->born_frame >= 120 && frame - atomic_load_explicit(&m->frame, memory_order_relaxed) <= 2;
            equip_read(e->actor, eq, 0);
            for (int k = 0; k < EN_EQ_N; k++) {
                if (m->eq_seen >> k & 1) continue;
                if (eq[k] == sl->eq[k]) { if (eq[k] || ran) m->eq_seen |= (uint8_t)(1u << k); }
                else if (eq[k] && !sl->eq[k]) drop |= (uint8_t)(1u << k);
            }
            if (drop && (!m->eq_start_frame || frame - m->eq_start_frame >= 16)) {
                m->eq_start_frame = frame | 1;
                atomic_fetch_or(&m->eq_drop, drop);
                static _Atomic int said_f;
                if (atomic_fetch_add(&said_f, 1) < 60) rt_log("coop: en: equip: %s %016llx: slots %02x held from its start, its owner's nothing there: let go, %.2f s after it was made", e->name, (unsigned long long)e->id.a, drop, (frame - m->born_frame) / 60.0);
            }
        }
        if ((frame & 15) == (uint32_t)(i & 15)) {   // what the copy holds against what its owner's enemy holds
            uint32_t eq[EN_EQ_N];
            // (a slot whose creates or attachment drops gave up is tried again 10 s after the last: one failure no longer
            // lasts the session)
            for (int k = 0; k < EN_EQ_N; k++)
                if ((m->eq_tries[k] || m->eq_att_tries[k]) && frame - m->eq_try_frame[k] >= 600) m->eq_tries[k] = 0, m->eq_att_tries[k] = 0;
            equip_read(e->actor, eq, 0);
            // (a create's outcome: eq_watch. The line a second on when the slot is still empty, then the fill's line, or
            // the last line 10 s after the create; each with the create's own bookkeeping, eq_create_state, which tells
            // a create still in flight (state 1: not made yet; 2: made, not equipped) from one finished with nothing
            // equipped (state 0 with the slot empty, or 3: failed))
            for (int k = 0, w = atomic_load(&m->eq_watch); w && k < EN_EQ_N; k++) {
                if (!(w >> k & 1) || (!eq[k] && frame - m->eq_try_frame[k] < 60)) continue;
                int said = m->eq_said >> k & 1;
                if (!eq[k] && said && frame - m->eq_try_frame[k] < 600) continue;
                atomic_fetch_and(&m->eq_watch, (uint8_t)~(1u << k));
                const char *hn = eq[k] ? name_of(eq[k]) : NULL;
                char st[160] = "-";
                EqCreate s;
                if (eq_create_state(e->actor, eq_kind_of(k), &s)) eq_create_text(&s, st, sizeof st);
                unsigned drives = atomic_load(&m->eq_drives);
                if (eq[k]) { void coop_census_maker(uint64_t actor, int tag); coop_census_maker(equip_held(coop_rd_ptr(en_comps(e->actor) + 0x230), k), 2); }   // (the census: made by the equipment sync, coop_check.c)
                if (eq[k]) rt_log("coop: en: equip: %s %016llx slot %d holds %s %.2f s after the create (try %d), %.2f s after the first; %u updates made in the reduced body so far", e->name, (unsigned long long)e->id.a, k, hn ? hn : "?", (double)(frame - m->eq_try_frame[k]) / 60.0, m->eq_tries[k], (double)(frame - m->eq_first_frame[k]) / 60.0, drives);
                else if (!said) {
                    atomic_fetch_or(&m->eq_watch, (uint8_t)(1u << k)), m->eq_said |= (uint8_t)(1u << k);
                    rt_log("coop: en: equip: %s %016llx slot %d is still empty a second after the create (try %d; %s; %u updates made in the reduced body so far)", e->name, (unsigned long long)e->id.a, k, m->eq_tries[k], st, drives);
                } else rt_log("coop: en: equip: %s %016llx slot %d is still empty 10 s after the create (try %d; %s; %u updates made in the reduced body so far)", e->name, (unsigned long long)e->id.a, k, m->eq_tries[k], st, drives);
            }
            if (memcmp(eq, sl->eq, sizeof eq)) {
                if (!e->eq_off++ || rec)
                    for (int k = 0; k < EN_EQ_N; k++)
                        if (eq[k] != sl->eq[k]) {
                            const char *a0 = name_of(sl->eq[k]), *b0 = name_of(eq[k]);
                            // (with the state of what the copy's slot holds: 4 is there, 7 to 11 going away, -1 none)
                            uint64_t ceu = coop_rd_ptr(en_comps(e->actor) + 0x230), cref = ceu ? coop_rd_ptr(ceu + 0x20 + (uint64_t)k * 0x18 + 8) : 0, ch = cref ? coop_rd_ptr(cref + 0x40) : 0;
                            int32_t cst = -1;
                            if (ch) coop_rd(ch + COOP_ACTOR_STATE, &cst, 4);
                            rt_log("coop: en: equip: %s %016llx slot %d: its owner's holds %s, this game's copy %s (its slot's actor in state %d)", e->name, (unsigned long long)e->id.a, k, sl->eq[k] ? a0 ? a0 : "?" : "nothing", eq[k] ? b0 ? b0 : "(a name not stated)" : "nothing", (int)cst);
                        }
                // (for three looks, 0.8 s: not a weapon on its way between two states; at the first within 2 s of its
                // owner's game saying its enemy picked up a weapon, ENM_PICK in coop_enemy_fx.c, which it then holds)
                uint32_t pf = atomic_load_explicit(&m->eq_pick_frame, memory_order_relaxed);
                int picked = pf && frame - pf < 120;
                if (e->eq_off >= 3 || picked) {
                    uint8_t drop = 0;
                    // (another thing than its owner's in the slot is let go of as well: a swap was never made good, since
                    // neither "holds and the owner does not" nor "holds nothing" fitted)
                    for (int k = 0; k < EN_EQ_N; k++) if (eq[k] && eq[k] != sl->eq[k]) drop |= (uint8_t)(1u << k);
                    if (drop) {
                        atomic_store(&m->eq_drop, drop);
                        static _Atomic int said;
                        if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: equip: %s %016llx: slots %02x held otherwise than its owner's after %u looks%s: let go", e->name, (unsigned long long)e->id.a, drop, e->eq_off, picked ? " (a pick-up told)" : "");
                    }
                    for (int k = 0; k < EN_EQ_N; k++) atomic_store(&m->eq_make[k], !eq[k] && sl->eq[k] ? sl->eq[k] : 0);
                }
            } else {
                e->eq_off = 0;
                for (int k = 0; k < EN_EQ_N; k++) if (eq[k]) m->eq_tries[k] = 0;   // (it holds it: a later loss may be made good again)
                // The same things held: what is fused to each must be the same too. A copy's held thing with another
                // attachment than its owner's (none where there is one, as every thing the copy was given before the
                // attachment was stated) is let go of, and made again with it, twice at most.
                uint32_t att[EN_EQ_N];
                uint8_t eqs[EN_EQ_N], drop = 0;
                equip_read_more(e->actor, att, eqs, 0);
                if (!boss_gear(e->name)) att_phase0(m, e->actor, sl);   // (its own placed device fused by the device's own call, when on: "A placed device")
                int fuse_k0 = sl->ati && !m->att_gave_up;   // (slot 0 then not let go of to be made again by name)
                for (int k = 0; k < EN_EQ_N; k++) if (eq[k] && sl->att[k] && !att[k] && m->eq_att_tries[k] < 2 && !(k == 0 && fuse_k0) && !boss_gear(e->name)) drop |= (uint8_t)(1u << k), m->eq_att_tries[k]++;
                if (drop && ++e->eq_att_off >= 3) {
                    atomic_store(&m->eq_drop, drop), e->eq_att_off = 0;
                    for (int k = 0; k < EN_EQ_N; k++) if (drop >> k & 1) m->eq_try_frame[k] = frame;
                }
                else if (!drop) e->eq_att_off = 0;
                else for (int k = 0; k < EN_EQ_N; k++) if (drop >> k & 1) m->eq_att_tries[k]--;
            }
            memcpy(m->eq_att, sl->att, sizeof m->eq_att), memcpy(m->eq_state, sl->eqs, sizeof m->eq_state);
        }
        if (e->kind == KIND_HORSE && coop_debug()) slot_empty_say(e->actor, e->id, e->cell);   // (record: research animals/ridden-horse-slot.md)
        if (coop_debug() && (now - e->log_ns >= SEC / 10 || sl->s.vel[0] * sl->s.vel[0] + sl->s.vel[1] * sl->s.vel[1] + sl->s.vel[2] * sl->s.vel[2] > 16.f)) {
            char cmd[40] = "";
            anim_cmd(anim_slot(anim_g(e->actor), 0), cmd, sizeof cmd);
            int cur = 0;
            uint64_t ctx = anim_ctx(anim_slot(anim_g(e->actor), 0), &cur);
            float clock = 0, p[3] = {0};
            if (ctx) coop_rd(ctx + 0x68, &clock, 4);
            coop_rd(e->actor + COOP_ACTOR_POS, p, 12);
            e->log_ns = now;
            // (the time is T on the owner's clock: what the shown pose is the owner's pose of; the place is the actor's own, a frame old)
            rt_log("coop: en: pos: %lld %016llx c %.3f %.3f %.3f %.4f %.4f %.4f %.4f %s %.2f hp %d asked %.3f %.3f %.3f", (long long)T[id], (unsigned long long)e->id.a, p[0], p[1], p[2],
                   quat[0], quat[1], quat[2], quat[3], cmd[0] ? cmd : "-", clock, en_hp_of(e->actor), pos[0], pos[1], pos[2]);
        }
        if (rec) {
            rt_log("coop: en: motion: %016llx %s: delay %.0f ms, %u states taken (the longest gap between two %u ms, between two passes reading them %u ms; %u frames past the newest with a clip its owner's game held still; %u run on at a stated pace, slot 0's last %.2f of its rate), %u frames held; %u plays, %u clocks written, %u rates bent, %u frames not at the pose asked; nodes %u paired (%u within half a unit), %u with none or another length, the largest node error %.2f units; controller weights off by %.2f, slot 0's fade by %.2f at most",
                   (unsigned long long)e->id.a, e->name, (double)delay[id] / 1e6, e->st_used, e->st_gap_ms, e->st_pass_ms, e->st_stood, e->st_paced, e->st_pace ? (e->st_pace - 1) / 254.0 : 1.0, e->st_held, atomic_exchange(&m->n_play, 0), atomic_exchange(&m->n_hard, 0),
                   atomic_exchange(&m->n_soft, 0), atomic_exchange(&m->n_off, 0), atomic_exchange(&m->n_nd_pair, 0), atomic_exchange(&m->n_nd_in, 0), atomic_exchange(&m->n_nd_miss, 0),
                   (double)m->nd_err_max, (double)m->w_err_max, (double)m->fd_err_max);
            m->nd_err_max = m->w_err_max = m->fd_err_max = 0;
            {   // (its owner's looks this second: put at its phase's own push, after the phase, or none fresh; coop_enemy_pose.c)
                void coop_enemy_look_counts(int cell, uint32_t out[3]);
                uint32_t lc[3];
                coop_enemy_look_counts(e->cell, lc);
                // (said for a copy whose looks were put, or whose owner's newest state carries looks: not for every copy)
                int stated = e->snap_w && e->st[(e->snap_w - 1) % EN_SNAP_N].lkn > 0;
                if (lc[0] || lc[1] || (lc[2] && stated)) rt_log("coop: en: motion: %016llx %s: its owner's looks put at its phase's push %u frames, after its phase %u, none fresh %u", (unsigned long long)e->id.a, e->name, lc[0], lc[1], lc[2]);
            }
            e->st_used = e->st_held = e->st_stood = e->st_paced = 0, e->st_gap_ms = e->st_pass_ms = 0;
            m->own_have = 0;   // (the owner's line counts afresh when this game runs it again)
            if (coop_debug() && e->cp_actor && sl->sup_on) rider_say(c, e, e->cp_actor, e->cp_k, sl->sup_id, 1);
            if (m->show_gon && m->gear_wrote && coop_debug()) {   // (a quadruped's gear and turn as the copy's blackboard holds them after its calc, against its owner's as gear_write gave them before it: check.py "gear")
                // (against what was written before this calc, not this phase's newer state: in a turn StickX moves 0.05
                // to 0.15 a frame, and the Lynel read off its owner's 2 s running in both games by that frame alone, the
                // survey's gate batch 3, RequestGear equal every second)
                static EnState gs;
                gear_of(c, e->actor, e->name, &gs);
                if (gs.gon)
                    rt_log("coop: en: gear: %016llx (copy): RequestGear %u (its owner's %u), StickX %.3f (its owner's %.3f), gear %u/%u (its owner's %u/%u), as written before its calc; its owner's newest StickX %.3f",
                           (unsigned long long)e->id.a, gs.rgear, m->gear_wrote_rg, gs.stx, m->gear_wrote_stx, gs.gq[0], gs.gq[1], m->show_gq[0], m->show_gq[1], m->show_stx);   // (type/gear)
            }
            if (coop_debug()) {   // (record, research R32 5.4: which gate held a copy's AS_update this second)
                uint64_t a = e->actor, comps = en_comps(a), ac = comps ? coop_rd_ptr(comps + 0x40) : 0, g = anim_g(a), d8 = 0;
                uint64_t c88 = comps ? coop_rd_ptr(comps + 0x88) : 0, lod = comps ? coop_rd_ptr(comps + 0xb0) : 0, gl = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x3989e40));
                float g11c = -1, ac98 = -1;
                uint32_t a3fc = 0, g124 = 0, l84 = 0;
                uint16_t c20 = 0;
                uint8_t ac9c = 0, gfl = 0, lb6 = 0;
                // An actor with no animation player (a Talus's thrown arm: no ASRef in its ActorParam, so no G and no
                // AS_update in either role; research enemy/moves parts-and-rain.md round 4) gives no line, as the
                // owner's line above needs G's counter: check.py would read its "runs 0" as a copy left unupdated.
                int have = g && coop_rd(g + 0xd8, &d8, 8);
                if (have) coop_rd(g + 0x11c, &g11c, 4), coop_rd(g + 0x124, &g124, 4);
                if (ac) coop_rd(ac + 0x98, &ac98, 4), coop_rd(ac + 0x9c, &ac9c, 1);
                if (c88) coop_rd(c88 + 0x20, &c20, 2);
                if (lod) coop_rd(lod + 0xb6, &lb6, 1), coop_rd(lod + 0x84, &l84, 4);
                if (gl) coop_rd(gl + 0x48, &gfl, 1);
                coop_rd(a + 0x3fc, &a3fc, 4);
                if (have) rt_log("coop: en: clip: %016llx %llx: AS_update runs %llu (%u of them ours), %u calcs in the reduced body, %u driven through the 0xc4 pause mask (of %u calc entries, %u reading it), %u arm polls of ours in the last second; G+0x11c %.4f, G+0x124 %08x, actor+0x3fc %08x, [comps+0x88]+0x20 %04x, AC+0x98 %.3f, AC+0x9c %02x, global +0x48 %02x, LOD +0xb6 %02x +0x84 %08x",
                       (unsigned long long)e->id.a, (unsigned long long)a, (unsigned long long)(d8 - m->clip_mark), atomic_exchange(&m->clip_ours, 0), atomic_exchange(&m->clip_red, 0), atomic_exchange(&m->clip_maskc, 0), atomic_exchange(&m->clip_calls, 0), atomic_exchange(&m->clip_seen_c, 0), atomic_exchange(&m->clip_polls, 0), g11c, g124, a3fc, c20, ac98, ac9c, gfl, lb6, l84);
                else atomic_store(&m->clip_ours, 0), atomic_store(&m->clip_red, 0), atomic_store(&m->clip_maskc, 0), atomic_store(&m->clip_calls, 0), atomic_store(&m->clip_seen_c, 0), atomic_store(&m->clip_polls, 0);
                m->clip_mark = d8;
            }
        }
    }
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) tele_was[id] = tele[id];
    if (rec && (n_copy || n_held || n_owned))
        rt_log("coop: en: switch: %d copies and %d held: %u runner entries turned away, %u leaks; %d run here: %u runner entries let through",
               n_copy, n_held, turned, leaks, n_owned, passed_sum), passed_sum = 0;
    if (rec && st_n) rt_log("coop: en: sent: %u states, %u bytes in the last second (to each peer)", st_n, st_bytes), st_n = st_bytes = 0;
    if (rec) { void coop_an_second(void); coop_an_second(); }   // (the animals' share of it and their tiers: coop_animal.c)
    if (rec) { void coop_dragon_second(void); coop_dragon_second(); }   // (the sky dragons' counts: coop_dragon.c)
    if (rec) st_say();
}

uint64_t en_state_key(Enid id) { return key_of(id); }
// Where the owner's latest STATE of an entry places it (its epoch's, under 2 s old), for an entry this game has no
// actor of (coop_enemy.c's re-make of an enemy made at run time; phase 0's own pass skips those). 1: read.
int en_owner_place(const En *e, float pos[3], float quat[4]) {
    int id = en_peer_id(e->owner);
    MState ms;
    uint64_t age = 0;
    if (!id) return 0;
    int len = st_latest(id, e, &ms, &age);
    if (len < (int)(offsetof(MState, st) + offsetof(EnState, sl)) || !enid_eq(ms.id, e->id) || ms.epoch != e->epoch || age >= 2 * SEC) return 0;
    for (int k = 0; k < 3; k++) if (!isfinite(ms.st.s.pos[k]) || fabsf(ms.st.s.pos[k]) > 1e5f) return 0;
    for (int k = 0; k < 4; k++) if (!isfinite(ms.st.s.quat[k]) || fabsf(ms.st.s.quat[k]) > 2.f) return 0;
    memcpy(pos, ms.st.s.pos, 12), memcpy(quat, ms.st.s.quat, 16);
    return 1;
}

// ---- A dropped weapon, once (the census of build/moves-bokoblin1: Weapon_Sword_103 made twice in game B only) ---------
// A weapon an enemy lets go of is one actor in the owner's game, from hand to ground to the next hand. The copy's game
// deleted the copy's at the owner's let-go and made one by name in the next copy's hand, and showed nothing on the
// ground meanwhile. Now the copy drops its own with the owner's request (main+0x1b738e4), the object mirror pairs it with
// the owner's object of it when that comes (coop_players.c coop_obj_adoptable) instead of making a second, and when the
// owner's enemy picks it up (ENM_PICK) the copy picks up that same actor (main+0x1d71dfc). A drop this game's Link picks
// up first is told to the owner as a pick-up of its object, so its enemy cannot take a second. It was off from
// 2026-11-24 (the tester's rule): with it on, build/survey-droppick5 still made extra swords by name (12 in game A, 3 in
// B); mended below, and on again. Counts: drops made, pairings, taken by this Link before the pairing,
// copies' pick-ups, mirror copies let go of to an enemy's hand, drops never paired (deleted).
// Mended (2026-11-25, net-builder): the mirror took a weapon for one "in an enemy's hand" by the held set
// (coop_enemy_holder), which also lists the projectiles an enemy's Shooter keeps ready, and a weapon its enemy has just
// let go of stays on that list for a while [seen: the owner's "listed by the enemy ... in no slot (among its Shooter's
// ready projectiles)"]. So a copy's drop, lying on the ground and paired, was let go of by the mirror a second later
// ("the copy of object 2 (Weapon_Sword_103) is in an enemy's hand here", game A of build/survey-droppick5 at 25119 s,
// 4 s before any enemy picked one up), kept from being made while the list held it (ehold), and made again by name once
// the list let it go: the extra swords. Now a weapon is in a hand only when it is in its holder's equipment slots
// (coop_enemy_hand_holder, by coop_enemy_in_hand); one only on a Shooter's list stays paired, counted. On by default:
static _Atomic uint32_t n_dropc[6], n_drop_listed;
// The enemy that holds an actor in one of its equipment slots (or fused to what is in one), 0 none: not one whose
// Shooter only lists it among its ready projectiles (a weapon it has just let go of is still there).
uint64_t coop_enemy_hand_holder(uint64_t actor) {
    uint64_t h = coop_enemy_holder(actor);
    if (!h) return 0;
    if (coop_enemy_in_hand(actor, 0)) return h;
    atomic_fetch_add(&n_drop_listed, 1);
    return 0;
}
void coop_enemy_drop_count(int k) {
    if (k < 0 || k >= 6) return;
    atomic_fetch_add(&n_dropc[k], 1);
    rt_log("coop: en: drops: %u dropped by the copies, %u paired with their owner's object, %u taken by this Link first, %u picked up by a copy, %u let go to an enemy's hand by the mirror, %u never paired (deleted); %u looks at a weapon on a Shooter's list but in no hand (kept paired)",
           atomic_load(&n_dropc[0]), atomic_load(&n_dropc[1]), atomic_load(&n_dropc[2]), atomic_load(&n_dropc[3]), atomic_load(&n_dropc[4]), atomic_load(&n_dropc[5]), atomic_load(&n_drop_listed));
}
// Test (TOTK_COOP_EN_TEST_DROP=<from s>,<period s>,<name prefix>): from world second <from>, every <period>, an enemy
// this game runs whose name begins so lets go of what slot 0 holds, in place, by the game's own let-go
// (main+0x1b738e4(equipment user, request, slot): request +0 NaN, keep its place; +0x3c NaN, no speed [read: Ghidra]),
// so the move tour's PickUp (verb 55) finds a weapon on the ground, and the copy's drop and pick-up are exercised.
void en_test_drop(Cpu *c, uint64_t actor) {
    static int parsed;
    static double from_s, period_s;
    static char pfx[48];
    if (!parsed) {
        parsed = 1;
        const char *v = cfg_get("TOTK_COOP_EN_TEST_DROP");
        int n = 0;
        if (!v || sscanf(v, "%lf,%lf,%n", &from_s, &period_s, &n) < 2 || n <= 0 || period_s < 1) { from_s = -1; return; }
        snprintf(pfx, sizeof pfx, "%s", v + n);
    }
    if (from_s < 0) return;
    int64_t now = frame_step_world_us();
    if (now < (int64_t)(from_s * 1e6)) return;
    char nm[48];
    if (strncmp(coop_actor_name(actor, nm, sizeof nm), pfx, strlen(pfx))) return;
    static struct { uint64_t actor; int64_t last; } seen[32];
    int k = -1, f = 0;
    for (int i = 0; i < 32 && k < 0; i++) { if (seen[i].actor == actor) k = i; else if (seen[i].last < seen[f].last) f = i; }
    if (k < 0) k = f, seen[k].actor = actor, seen[k].last = now - (int64_t)(period_s * 1e6) + 2000000;   // (each enemy's first 2 s on)
    if (now - seen[k].last < (int64_t)(period_s * 1e6)) return;
    seen[k].last = now;
    uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230), ref = eu ? coop_rd_ptr(eu + 0x20 + 8) : 0, held = ref ? coop_rd_ptr(ref + 0x40) : 0;
    if (!eu || !held) return;
    static __thread _Alignas(16) uint8_t req[0x70];
    memset(req, 0, sizeof req);
    const uint32_t nan = 0x7fc00000u;
    memcpy(req, &nan, 4), memcpy(req + 0x3c, &nan, 4);
    char hn[48];
    uint64_t x[31], sp = c->sp, pc = c->pc;
    memcpy(x, c->x, sizeof x);
    rt_call(c, MOD_MAIN_BASE + 0x1b738e4, 5, eu, (uint64_t)(uintptr_t)req, 0, 0, 0);
    memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
    rt_log("coop: test: drop: %s %llx lets go of its %s (slot 0), at %.1f s", nm, (unsigned long long)actor, coop_actor_name(held, hn, sizeof hn), now / 1e6);
}
