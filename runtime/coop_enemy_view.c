// Co-op: an enemy seen by any player's camera, and a place in any player's view: the copy's game asks its own camera and tells the owner.

#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "coop_math.h"
#include "cfg.h"
#include "coop_enemy.h"
#include "coop_net.h"
#include "coop_state.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "coop_animal.h"
#include "coop_check.h"
#include "coop_ctn.h"
#include "coop_ctr.h"
#include "coop_dragon.h"
#include "coop_enemy_act.h"
#include "coop_enemy_act_test.h"
#include "coop_enemy_arm.h"
#include "coop_enemy_carry.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_flock.h"
#include "coop_enemy_fx.h"
#include "coop_roll.h"
#include "coop_enemy_hit.h"
#include "coop_enemy_hitfx.h"
#include "coop_enemy_loot.h"
#include "coop_enemy_mode.h"
#include "coop_enemy_physfx.h"
#include "coop_enemy_pose.h"
#include "coop_enemy_rel.h"
#include "coop_enemy_seq.h"
#include "coop_enemy_shot.h"
#include "coop_enemy_swarm.h"
#include "coop_enemy_zstuck.h"
#include "coop_ent.h"
#include "coop_game.h"
#include "coop_korok.h"
#include "coop_life.h"
#include "coop_mount.h"
#include "coop_notices.h"
#include "coop_players.h"
#include "coop_sage.h"
#include "coop_switch.h"
#include "coop_world.h"
#include "coop_enemy_view.h"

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
void en_seen_tick(Cpu *c, uint64_t actor, EnCell *m) {   // (the copy, its pre-calc)
    if ((coop_sess_frame_no() + (uint32_t)en_cell(m)) % 15) return;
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
// a place (en_seen_tick tests its copy's own sphere), so for an enemy run here the calc, when this game's camera says no,
// asks each other player's camera as that player's state sent it (coop_cam_pack: under 1 s old, in this game's map): the
// place is put where it would be in this game's camera's frame were it at that place in the other camera's frame
// (the other camera's view rows and eye, then this camera's view matrix, block +0x4380, inverted), and the game's own
// calc runs on a node of its own with that place. So the view volume is this game's (its field of view and near and far
// planes), the camera the other player's. Yes from one of them is the answer. Counted.
#define QUERY_INSIDE_ANYPOS_VT 0x38d9460
static _Atomic uint32_t en_view_place_asked, en_view_place_yes;
void en_view_counts(uint32_t out[2]) { out[0] = atomic_load(&en_view_place_asked), out[1] = atomic_load(&en_view_place_yes); }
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
