// Co-op: a Link's effects and sounds, carried to its stand-in in the other games (moved from coop_players.c).

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "coop_math.h"
#include "cfg.h"
#include "coop_sess.h"
#include "coop_chars.h"
#include "coop_ctn.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_far.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_state.h"
#include "coop_notices.h"
#include "host.h"
#include "input.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_check.h"
#include "coop_chest.h"
#include "coop_disguise.h"
#include "coop_dragon.h"
#include "coop_elem.h"
#include "coop_enemy_carry.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_fx.h"
#include "coop_enemy_loot.h"
#include "coop_enemy_rel.h"
#include "coop_enemy_shot.h"
#include "coop_enemy_swarm.h"
#include "coop_enemy_zstuck.h"
#include "coop_ent.h"
#include "coop_ent_bench.h"
#include "coop_ent_fuse.h"
#include "coop_ent_id.h"
#include "coop_ent_log.h"
#include "coop_follow.h"
#include "coop_korok.h"
#include "coop_markers.h"
#include "coop_mount.h"
#include "coop_plates.h"
#include "coop_players.h"
#include "coop_relay.h"
#include "coop_sage.h"
#include "coop_spawn.h"
#include "coop_standin_anim.h"
#include "coop_standin_pose.h"
#include "coop_star.h"
#include "coop_story.h"
#include "coop_watch_win.h"
#include "coop_world.h"
#include "coop_standin_fx.h"

// ---- A Link's effects and sounds, carried to its stand-in ---------------------------------------------------------------
// A stand-in makes almost none of what its Link's game makes on its Link: footsteps, wet and grass trails (the foot
// component, main+0x3291a0, which reads the AS's running clips, and a stand-in's AS runs none: it plays its owner's
// clips into its model by index), voice lines (main+0x4f4ed8), equipment noise (main+0x334358), and the rest (the players'
// census, build/players-as1: player 1's stand-in paired 5 of its Link's 187, player 2's 11 of 117). So every effect and
// sound made on this game's Link, at the one place an XLink event is set up (main+0x340b94, x0 the user, x1 the call
// table entry whose first word is the key), is carried by key to the other games, and there made on the stand-in's
// user of the same kind; one that is still alive a frame later (a held one: its handle, {pool u8, index s16 at +2,
// generation s32 at +4}, names a live event: the pool's base [main+0x395f388][pool] plus stride [main+0x395f390][pool]
// times the index, whose +0x20 is the generation, as main+0x7c44f8 checks it) is ended there when it ends here. One
// source per effect: the stand-in's own emits are refused, so what the stand-in made itself (FallFlap, WindDirect) is not made twice. A refused emit returns as
// the emit's own guard does (main+0x340bc8: before any store, x0 the user, the caller's handle left as it set it, its
// invalid form) [read]. Not carried: where the effect is placed after its emit (a footprint's contact point): it is made
// at the stand-in's user's own place.
// No end is dropped: ends go in a queue of their own, sent before the makes; a held one made here whose end could not be
// tracked, or one kept for longer than LFX_HELD_MAX_NS, is stopped here; a held one evicted from the table is stopped
// first. Every drop is counted in the log lines. The stop (main+0x6e34e8, a pair: the effect's handle at +0, the
// sound's at +8) checks each half's index for -1 and its generation first (main+0x6e367c) [read], so a blank or old
// handle is passed over.
typedef struct { uint32_t ev; uint8_t kind, mode, pad[2]; char key[48]; } MLinkFx;   // kind 1 effect, 2 sound; mode 1 made, 2 ended
#define LFX_OUT 1024
#define LFX_END 512
#define LFX_LIVE 256
#define LFX_IN 2048
#define LFX_HELD 256
#define LFX_HELD_MAX_NS 30000000000ull   // (a held one heard no end for this long is stopped here)
static PlatMutex lfx_lk;
static MLinkFx lfx_out[LFX_OUT], lfx_end[LFX_END];
static int lfx_out_n, lfx_end_n;
static struct { uint32_t ev; uint8_t kind, used; uint8_t h[8]; char key[48]; } lfx_live[LFX_LIVE];   // this Link's held ones
static struct { int from; MLinkFx m; } lfx_in[LFX_IN];
static _Atomic uint32_t lfx_in_w, lfx_in_r, lfx_ev;
static _Atomic uint32_t n_lfx_sent, n_lfx_made, n_lfx_ended, n_lfx_refused, n_lfx_local;
static _Atomic uint32_t n_lfx_drop_out, n_lfx_drop_end, n_lfx_untracked, n_lfx_drop_in, n_lfx_evicted, n_lfx_aged;
static __thread int lfx_inside;
// The user pointers the hook compares, read once a frame at phase 0 (lfx_owner_tick): this Link's, then each LIVE
// stand-in's, by slot. The hook reads none.
static _Atomic uint64_t lfx_me_eu, lfx_me_su, lfx_si_eu[COOP_MAX_PLAYERS], lfx_si_su[COOP_MAX_PLAYERS];
static int users_of(uint64_t actor, uint64_t *eu, uint64_t *su) {
    uint64_t xl = actor ? coop_rd_ptr(coop_actor_comps(actor) + 0x68) : 0;
    *eu = xl ? coop_rd_ptr(xl + 0x70) : 0, *su = xl ? coop_rd_ptr(xl + 0x78) : 0;
    return xl != 0;
}
static void lfx_put(MLinkFx *q, int *n, int cap, _Atomic uint32_t *drops, uint32_t ev, uint8_t kind, uint8_t mode, const char *key) {   // (under lfx_lk)
    if (*n >= cap) { atomic_fetch_add_explicit(drops, 1, memory_order_relaxed); return; }
    MLinkFx *m = &q[(*n)++];
    memset(m, 0, sizeof *m);
    m->ev = ev, m->kind = kind, m->mode = mode;
    snprintf(m->key, sizeof m->key, "%s", key);
}
// From coop_spawn.c at main+0x340b94's entry. 1: handled here (the emit made, or refused); 0: run on.
int coop_linkfx_emit(Cpu *c) {
    if (lfx_inside) return 0;
    uint64_t u = c->x[0];
    if (u < 0x10000) return 0;
    int kind = u == atomic_load_explicit(&lfx_me_eu, memory_order_relaxed) ? 1 : u == atomic_load_explicit(&lfx_me_su, memory_order_relaxed) ? 2 : 0, standin = -1;
    for (int i = 0; i < COOP_MAX_PLAYERS && !kind && standin < 0; i++)
        if (u == atomic_load_explicit(&lfx_si_eu[i], memory_order_relaxed) || u == atomic_load_explicit(&lfx_si_su[i], memory_order_relaxed)) standin = i;
    if (!kind && standin < 0) return 0;   // (neither this Link's nor a stand-in's: nothing read)
    char key[48] = "";
    uint64_t entry = c->x[1] > 0x10000 ? coop_rd_ptr(c->x[1]) : 0, kp = entry > 0x10000 ? coop_rd_ptr(entry) : 0;
    if (kp > 0x10000) coop_rd(kp, key, sizeof key - 1);
    key[sizeof key - 1] = 0;
    for (char *q = key; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
    if (kind && key[0]) {   // (this game's Link: made, then told)
        uint64_t hp = c->x[2];
        lfx_inside = 1, c->pc = MOD_MAIN_BASE + 0x340b94;
        rt_dispatch(c);
        lfx_inside = 0;
        uint8_t h[8] = {0};
        uint32_t ev = atomic_fetch_add_explicit(&lfx_ev, 1, memory_order_relaxed) + 1;
        int live = hp > 0x10000 && coop_rd(hp, h, 8) && coop_fx_alive(h);
        plat_mutex_lock(&lfx_lk);
        lfx_put(lfx_out, &lfx_out_n, LFX_OUT, &n_lfx_drop_out, ev, (uint8_t)kind, 1, key);
        if (live) {   // (a live event: kept, to tell its end; none free: told as untracked, the stand-in's game stops it by age)
            int j = 0;
            while (j < LFX_LIVE && lfx_live[j].used) j++;
            if (j < LFX_LIVE) lfx_live[j].used = 1, lfx_live[j].ev = ev, lfx_live[j].kind = (uint8_t)kind, memcpy(lfx_live[j].h, h, 8), snprintf(lfx_live[j].key, sizeof lfx_live[j].key, "%s", key);
            else atomic_fetch_add_explicit(&n_lfx_untracked, 1, memory_order_relaxed);
        }
        plat_mutex_unlock(&lfx_lk);
        return 1;
    }
    if (standin < 0) return 0;
    // (a stand-in's own: refused, its owner's carried instead)
    uint32_t k = atomic_fetch_add_explicit(&n_lfx_refused, 1, memory_order_relaxed);
    if (k < 10 || (k & 4095) == 0) rt_log("coop: standin: fx: slot %d: its stand-in's own '%s' not made: its owner's are carried (%u refused so far)", standin, key, k + 1);
    return 1;
}
// Phase 0 of this game: the user pointers the hook compares; this Link's held events that ended, told before anything
// else; and what was queued, sent.
void lfx_owner_tick(void) {
    uint64_t eu = 0, su = 0, me = coop_player_actor();
    if (me) users_of(me, &eu, &su);
    atomic_store(&lfx_me_eu, eu), atomic_store(&lfx_me_su, su);
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        uint64_t a = coop_players_standin_live(i);
        eu = su = 0;
        if (a) users_of(a, &eu, &su);
        atomic_store(&lfx_si_eu[i], eu), atomic_store(&lfx_si_su[i], su);
    }
    static MLinkFx out[LFX_END + LFX_OUT];
    plat_mutex_lock(&lfx_lk);
    for (int j = 0; j < LFX_LIVE; j++) if (lfx_live[j].used && !coop_fx_alive(lfx_live[j].h)) {
        if (lfx_end_n >= LFX_END) { atomic_fetch_add_explicit(&n_lfx_drop_end, 1, memory_order_relaxed); continue; }   // (kept, told when there is room)
        lfx_live[j].used = 0;
        lfx_put(lfx_end, &lfx_end_n, LFX_END, &n_lfx_drop_end, lfx_live[j].ev, lfx_live[j].kind, 2, lfx_live[j].key);
    }
    int n = 0;
    memcpy(out, lfx_end, sizeof *out * (size_t)lfx_end_n), n = lfx_end_n, lfx_end_n = 0;   // (the ends first)
    memcpy(out + n, lfx_out, sizeof *out * (size_t)lfx_out_n), n += lfx_out_n, lfx_out_n = 0;
    plat_mutex_unlock(&lfx_lk);
    if (!n) return;
    coop_lock_wait(&en_lock);
    for (int k = 0; k < n; k++) en_send_all(ENM_LINKFX, &out[k], sizeof out[k]);
    plat_mutex_unlock(&en_lock);
    uint32_t s = atomic_fetch_add_explicit(&n_lfx_sent, (uint32_t)n, memory_order_relaxed);
    if (s < 5 || (s & ~0x3ffu) != ((s + (uint32_t)n) & ~0x3ffu))
        rt_log("coop: standin: fx: this Link's effects and sounds told to the other games: %u so far (dropped: %u makes, %u ends held back, %u held ones untracked)",
               s + (uint32_t)n, atomic_load(&n_lfx_drop_out), atomic_load(&n_lfx_drop_end), atomic_load(&n_lfx_untracked));
}
// From coop_enemy_fx.c en_fx_msg: one heard, kept for the stand-in's tick. 1: it was one.
int coop_linkfx_msg(int from, int type, const void *d, int len) {
    if (type != ENM_LINKFX) return 0;
    const MLinkFx *m = d;
    if (len != (int)sizeof *m || !memchr(m->key, 0, sizeof m->key) || (m->kind != 1 && m->kind != 2) || (m->mode != 1 && m->mode != 2)) return 1;
    uint32_t w = atomic_load(&lfx_in_w);
    if (w - atomic_load(&lfx_in_r) >= LFX_IN) { atomic_fetch_add_explicit(&n_lfx_drop_in, 1, memory_order_relaxed); return 1; }
    lfx_in[w % LFX_IN].from = from, lfx_in[w % LFX_IN].m = *m;
    atomic_store(&lfx_in_w, w + 1);
    return 1;
}
// Once a tick (the players' tick): what was heard, made or ended on the stand-in of the player that told it.
static struct { int from; uint32_t ev; uint64_t actor, ns; _Alignas(16) uint8_t h[16]; } lfx_held[LFX_HELD];
static void lfx_stop(Cpu *c, int j) {
    if (lfx_held[j].actor) coop_guest_call(c, MOD_MAIN_BASE + 0x6e34e8, (uint64_t)(uintptr_t)lfx_held[j].h, (uint64_t)(uint32_t)-1, 0, 0);
    lfx_held[j].ev = 0, lfx_held[j].actor = 0;
}
void lfx_standin_tick(Cpu *c) {
    static __thread _Alignas(16) char key[48];
    static int next;
    uint64_t now = plat_now_ns();
    static uint64_t aged_at;
    if (now - aged_at > 1000000000ull) {   // (once a second: a held one heard no end for LFX_HELD_MAX_NS, or of a stand-in gone)
        aged_at = now;
        for (int j = 0; j < LFX_HELD; j++) if (lfx_held[j].actor && (now - lfx_held[j].ns > LFX_HELD_MAX_NS || coop_players_standin_index(lfx_held[j].actor) < 0)) {
            if (coop_players_standin_index(lfx_held[j].actor) >= 0) lfx_stop(c, j); else lfx_held[j].ev = 0, lfx_held[j].actor = 0;   // (gone: its events went with it)
            atomic_fetch_add_explicit(&n_lfx_aged, 1, memory_order_relaxed);
        }
    }
    while (atomic_load(&lfx_in_r) != atomic_load(&lfx_in_w)) {
        uint32_t r = atomic_load(&lfx_in_r);
        int from = lfx_in[r % LFX_IN].from;
        MLinkFx m = lfx_in[r % LFX_IN].m;
        atomic_store(&lfx_in_r, r + 1);
        int si = coop_players_standin_of(from);
        uint64_t sa = si >= 0 ? coop_players_standin_live(si) : 0;
        if (!sa) continue;
        uint64_t eu, su;
        if (!users_of(sa, &eu, &su)) continue;
        uint64_t u = m.kind == 1 ? eu : su;
        if (m.mode == 2) {
            for (int j = 0; j < LFX_HELD; j++) if (lfx_held[j].from == from && lfx_held[j].ev == m.ev && lfx_held[j].actor == sa) {
                lfx_stop(c, j);
                atomic_fetch_add_explicit(&n_lfx_ended, 1, memory_order_relaxed);
                break;
            }
            continue;
        }
        if (!u) continue;
        int j = next;
        next = (next + 1) % LFX_HELD;
        if (lfx_held[j].actor) lfx_stop(c, j), atomic_fetch_add_explicit(&n_lfx_evicted, 1, memory_order_relaxed);   // (stopped before its place is reused)
        memset(lfx_held[j].h, 0, sizeof lfx_held[j].h);
        lfx_held[j].h[0] = lfx_held[j].h[8] = 0xff, lfx_held[j].h[2] = lfx_held[j].h[3] = lfx_held[j].h[10] = lfx_held[j].h[11] = 0xff;   // (both halves blank, index -1)
        lfx_held[j].from = from, lfx_held[j].ev = m.ev, lfx_held[j].actor = sa, lfx_held[j].ns = now;
        snprintf(key, sizeof key, "%s", m.key);
        lfx_inside = 1;   // (the effect's handle at +0 of the pair, the sound's at +8, as the stop reads them)
        coop_guest_call(c, MOD_MAIN_BASE + (m.kind == 1 ? 0xa98cf8 : 0xa98d00), u, (uint64_t)(uintptr_t)key, (uint64_t)(uintptr_t)(lfx_held[j].h + (m.kind == 1 ? 0 : 8)), 0);
        lfx_inside = 0;
        uint32_t k = atomic_fetch_add_explicit(&n_lfx_made, 1, memory_order_relaxed);
        if (k < 10 || (k & 4095) == 0)
            rt_log("coop: standin: fx: player %d's '%s' (%s) made on its stand-in (%u made, %u ended, %u of its own refused, %u kept local; dropped heard %u, held ones stopped to make room %u, stopped by age or gone %u)",
                   from, key, m.kind == 1 ? "effect" : "sound", k + 1, atomic_load(&n_lfx_ended), atomic_load(&n_lfx_refused), atomic_load(&n_lfx_local),
                   atomic_load(&n_lfx_drop_in), atomic_load(&n_lfx_evicted), atomic_load(&n_lfx_aged));
    }
}

// Each stand-in's Earthwake state (NetState.earthwake; ew_standin_tick), by stand-in slot: the last state heard and how
// far this game has acted on it (ew_seen 0: nothing heard yet, taken as is and not played), the stand-in it was acted
// on for, whether this game shot the stand-in's own grave for the owner's charge now under way, that grave, and the
// handle the shoot call fills; its owner's Doton AS command (NetState.earthwake_as) as last heard and as last played
// on the stand-in, and the XLink action slot it was set in (-1 none; ew_as_tick).
typedef struct {
    uint8_t ew_want, ew_have;
    int ew_seen, ew_shot;
    uint64_t ew_actor, ew_grave;
    _Alignas(16) uint8_t ew_handle[0x20];
    uint8_t ew_as_want, ew_as_have;
    int ew_fx_slot;
} EwSlot;
static EwSlot ews[COOP_MAX_PLAYERS];
// A slot taken for a new stand-in (coop_players.c): what was acted on for the one before is let go of.
void coop_standin_ew_reset(int i) {
    EwSlot *s = &ews[i];
    s->ew_seen = 0, s->ew_shot = 0, s->ew_actor = 0, s->ew_grave = 0, memset(s->ew_handle, 0, sizeof s->ew_handle);
    s->ew_as_want = s->ew_as_have = 0, s->ew_fx_slot = -1;
}
// Its owner's state heard (coop_players.c): the Earthwake and the Doton AS command it says; the first heard is taken as
// is, not played.
void coop_standin_ew_heard(int i, uint8_t earthwake, uint8_t as) {
    EwSlot *s = &ews[i];
    s->ew_want = earthwake;
    if (!s->ew_seen) s->ew_have = s->ew_want, s->ew_seen = 1;
    s->ew_as_want = as <= 3 ? as : 0;
}
// (record, TOTK_COOP_DEBUG=1) Probe A for the Earthwake on the stand-in (research players/P1 section 5.4; PLAN.md step
// 4a item 4, fix B: the stand-in shoots its own PlayerAttackGrave). Once per slot, 300 ticks after it went LIVE: the
// stand-in's components that shooting reads, beside this game's Link's. comps = [actor+0x228]: +0x448 the Shooter,
// +0x128 the slot the shot's target is read from (main+0x1b26edc does not check it for null), +0x230 the
// EquipmentUser (+0x4614 the charge ratio the grave reads), +0x440 Shootable (0 expected on both). In the Shooter, the
// rows of 0x38 bytes at [+0x20], count +0x2c: the PlayerAttackGrave row has +0x00 0xd111dbe1 (the name's murmur3),
// +0x08 its MaxActors (1 expected). Then once, the live PlayerAttackGrave actors: 1 + the number of stand-ins if each
// Shooter pools its own. Read-only.
static uint32_t grave_row(uint64_t shooter, int *row, uint64_t *w28) {
    uint64_t tab = shooter ? coop_rd_ptr(shooter + 0x20) : 0;
    int32_t n = 0;
    *row = -1, *w28 = 0;
    if (!tab || !coop_rd(shooter + 0x2c, &n, 4) || n <= 0 || n > 32) return 0;
    for (int i = 0; i < n; i++) {
        uint32_t key = 0, max = 0;
        if (!coop_rd(tab + (uint64_t)i * 0x38, &key, 4) || key != 0xd111dbe1u) continue;
        coop_rd(tab + (uint64_t)i * 0x38 + 0x08, &max, 4), coop_rd(tab + (uint64_t)i * 0x38 + 0x28, w28, 8);
        *row = i;
        return max;
    }
    return 0;
}
static void grave_count_fn(uint64_t a, void *arg) {
    char nm[48], *line = arg;
    if (strcmp(coop_actor_name(a, nm, sizeof nm), "PlayerAttackGrave")) return;
    int32_t st = -1;
    uint32_t id = 0;
    coop_rd(a + COOP_ACTOR_STATE, &st, 4), coop_rd(a + 0x380, &id, 4);
    size_t l = strlen(line);
    if (l + 48 < 512) snprintf(line + l, 512 - l, " [%llx state %d id %u]", (unsigned long long)a, (int)st, id);
}
void probe_standin_shooter(int slot, uint64_t standin, uint64_t me) {
    uint64_t ck[2] = {coop_actor_comps(standin), coop_actor_comps(me)}, sh[2], s128[2], eq[2], shoot[2] = {0, 0};
    uint32_t r4614[2] = {0, 0}, max = 0;
    int row = -1;
    uint64_t w28 = 0;
    for (int k = 0; k < 2; k++) {
        sh[k] = ck[k] ? coop_rd_ptr(ck[k] + 0x448) : 0, s128[k] = ck[k] ? coop_rd_ptr(ck[k] + 0x128) : 0;
        eq[k] = ck[k] ? coop_rd_ptr(ck[k] + 0x230) : 0;
        if (eq[k]) coop_rd(eq[k] + 0x4614, &r4614[k], 4);
    }
    shoot[0] = ck[0] ? coop_rd_ptr(ck[0] + 0x440) : 0;
    max = grave_row(sh[0], &row, &w28);
    rt_log("coop: probe: slot %d stand-in comps %llx: shooter %llx (grave row %d, max %u, +0x28 %llx), +0x128 %llx, equipment %llx "
           "(+0x4614 %u), shootable %llx; this Link: shooter %llx, +0x128 %llx, equipment %llx (+0x4614 %u)",
           slot, (unsigned long long)ck[0], (unsigned long long)sh[0], row, max, (unsigned long long)w28, (unsigned long long)s128[0],
           (unsigned long long)eq[0], r4614[0], (unsigned long long)shoot[0], (unsigned long long)sh[1], (unsigned long long)s128[1],
           (unsigned long long)eq[1], r4614[1]);
    static int counted;
    if (counted++) return;
    char line[512] = "";
    coop_actors_live(grave_count_fn, line);
    int n = 0;
    for (const char *q = line; (q = strchr(q, '[')); q++) n++;
    rt_log("coop: probe: live PlayerAttackGrave actors: %d:%s", n, line);
}
// ---- The Earthwake Technique on a stand-in (PLAN.md step 4a item 4, fix B; research players/P1 sections 4 and 5;
// docs/coop/facts/player.md section 8). The Earthwake's shockwave is the Link's pooled PlayerAttackGrave: the Player's
// AI node ExecutePlayerSpecialAttack shoots it when the charge starts (main+0x1d06720), queues 0x7691000b ("shoot
// spike", the burst) to it when the charge ends and 0x7691000c when the node leaves (after every burst, about 0.5 s
// later, and alone on a cancel; Probe C, the second camp play, 2026-11-18). The grave bursts only on 0x7691000b, and a
// stand-in runs no AI, so nothing in the other game ever made one burst.
// The owner sends three counters (NetState.earthwake): its grave woke (read each tick), and the two messages its node
// sent to it (seen in the message queue hook, coop_life.c coop_life_v3, through coop_players_grave_msg), with the
// charge ratio the grave reads at the burst. The other game plays them on the stand-in in that order: it shoots the
// stand-in's own grave through the same call (the PlayerPuppet keeps the Player's ShooterParam: Probe A found its
// grave row, max 1), copies the ratio to the stand-in's EquipmentUser +0x4614 and queues the same two messages on the
// stand-in's channel. The grave's hits on synced enemies are dropped as a stand-in's are (coop_contact.c, by the grave
// itself as well as by its shooter): its owner's game counts its own grave's.
// The PlayerAttackGrave of an actor's Shooter, or 0. Its grave row (grave_row) holds the pool entries at [row+0x10],
// 0xf8 bytes each (main+0x1bfd18c), MaxActors 1, so entry 0; each entry's actor link at +0x20 (what main+0x1d06720
// copies into its handle): +0x28 the holder, +0x30 the id; the actor is [holder+0x40] while [holder+0x48] is that id
// (main+0x1b2f20). Read from the code only: the pool's layout has not been seen in a run (the log below says).
uint64_t grave_of(uint64_t actor) {
    uint64_t comps = coop_actor_comps(actor), sh = comps ? coop_rd_ptr(comps + 0x448) : 0, w28 = 0;
    int row = -1;
    if (!sh || !grave_row(sh, &row, &w28) || row < 0) return 0;
    uint64_t tab = coop_rd_ptr(sh + 0x20), ent = tab ? coop_rd_ptr(tab + (uint64_t)row * 0x38 + 0x10) : 0;
    uint64_t holder = ent ? coop_rd_ptr(ent + 0x28) : 0;
    uint32_t id = 0xffffffffu, hid = 0;
    if (!holder || !coop_rd(ent + 0x30, &id, 4) || id == 0xffffffffu || !coop_rd(holder + 0x48, &hid, 4) || hid != id) return 0;
    return coop_rd_ptr(holder + 0x40);
}
// The owner's side. ew_charge_n counts its grave waking (state 4) on the tick; the message counts are kept by the hook,
// which may run on another thread. ew_channel is this Link's message channel (+0x378), set each tick, so the hook
// compares one word and looks nothing up.
static _Atomic uint64_t ew_channel;
static _Atomic uint8_t ew_burst_n, ew_end_n, ew_ratio;
static uint8_t ew_charge_n;
void coop_players_grave_msg(uint64_t channel, uint32_t id) {   // coop_life.c: a message queued on channel
    uint64_t me_ch = atomic_load(&ew_channel);
    if (!me_ch || channel != me_ch || (id != 0x7691000bu && id != 0x7691000cu)) return;
    if (id == 0x7691000cu) { atomic_fetch_add(&ew_end_n, 1); return; }
    // (the EquipmentUser at [comps+0x230], read without eq_of_actor, which writes its cache: this may be another thread)
    uint64_t me = me_ch - 0x378, eq = coop_rd_ptr(coop_actor_comps(me) + 0x230);
    uint32_t r = 0;
    if (eq) coop_rd(eq + 0x4614, &r, 4);
    atomic_store(&ew_ratio, (uint8_t)(r > 3 ? 3 : r));
    atomic_fetch_add(&ew_burst_n, 1);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: earthwake: this Link's burst (its charge ratio %u%s)", r, r > 3 ? ", sent as 3" : "");
}
uint64_t coop_players_ew_channel(void) { return atomic_load(&ew_channel); }
uint8_t ew_owner_tick(uint64_t me) {
    static int was_awake, was_st = -2;
    atomic_store(&ew_channel, me + 0x378);
    uint64_t g = grave_of(me);
    int32_t st = -1;
    if (g) coop_rd(g + COOP_ACTOR_STATE, &st, 4);
    int awake = g && st == 4;
    if (awake && !was_awake) {
        ew_charge_n++;
        static int said;
        uint32_t id = 0;
        coop_rd(g + 0x380, &id, 4);
        // (the state before says whether the pool's grave was there asleep first: -1 it was not found then)
        if (said++ < 20) rt_log("coop: earthwake: this Link's grave %llx (id %u) woke from state %d: a charge", (unsigned long long)g, id, was_st);
    }
    was_awake = awake, was_st = st;
    return (uint8_t)((ew_charge_n & 3) | (atomic_load(&ew_burst_n) & 3) << 2 | (atomic_load(&ew_end_n) & 3) << 4 | (atomic_load(&ew_ratio) & 3) << 6);
}
// main+0x1d06720 reads the shot's target from the component at [comps+0x128] through main+0x1b26edc, which does not
// check it for null; the PlayerPuppet has none there (Probe A: 0, this Link's is set). For the call that slot points at
// this zeroed block: main+0x1b26edc reads its +0xe8 (0: no target) and returns 0, and main+0x1d06720 takes its own other
// branch, the shot 1 m ahead of the actor (main+0x1bf8f74). Put back to 0 right after the call.
static _Alignas(16) uint8_t ew_no_target[0x100];
static void ew_send(Cpu *c, int i, uint32_t id) {
    uint64_t s_actor = coop_players_standin_live(i);
    uint64_t g = grave_of(s_actor);
    uint32_t key = 0;
    static int said;
    if (!g || !coop_rd(g + 0x380, &key, 4)) {
        if (said++ < 20) rt_log("coop: earthwake: slot %d: no grave to send %#x to", i, id);
        return;
    }
    // (the header as the node's own: word 0 the receiver's id, the message id, no payload. The node's payload, a
    // 0x58-byte body main+0x1959574 makes, is not read by the grave's listeners, which compare the id alone)
    static _Alignas(16) uint8_t msg[16];
    memset(msg, 0, sizeof msg), memcpy(msg, &key, 4), memcpy(msg + 4, &id, 4);
    coop_guest_call(c, MOD_MAIN_BASE + 0x2b76c34, s_actor + 0x378, (uint64_t)(uintptr_t)msg, 0, 0);
    int32_t st = -1;
    coop_rd(g + COOP_ACTOR_STATE, &st, 4);
    if (said++ < 20) rt_log("coop: earthwake: slot %d: %s sent to its grave %llx (id %u, state %d)", i, id == 0x7691000bu ? "the burst" : "the end",
                            (unsigned long long)g, key, (int)st);
}
static void ew_shoot(Cpu *c, int i) {
    EwSlot *s = &ews[i];
    uint64_t s_actor = coop_players_standin_live(i);
    uint64_t comps = coop_actor_comps(s_actor), sh = comps ? coop_rd_ptr(comps + 0x448) : 0, w28 = 0;
    int row = -1;
    static int said;
    s->ew_shot = 0;
    if (!sh || !grave_row(sh, &row, &w28) || row < 0) {   // (another character's stand-in may have no Shooter or no grave row)
        if (said++ < 20) rt_log("coop: earthwake: slot %d: its stand-in has no Shooter with a grave row: not shot", i);
        return;
    }
    uint8_t *h = s->ew_handle;
    if (LD64((uintptr_t)h) == 0) {   // (the handle main+0x1d06720 fills, made as that function makes its own: empty, id -1)
        memset(h, 0, sizeof s->ew_handle);
        ST64((uintptr_t)h, MOD_MAIN_BASE + 0x361dbf8), ST32((uintptr_t)h + 0x10, 0xffffffffu), h[0x14] = 1;
    }
    uint64_t att = coop_rd_ptr(comps + 0x128);
    if (!att) ST64(comps + 0x128, (uint64_t)(uintptr_t)ew_no_target);
    int ok = (int)(coop_guest_call(c, MOD_MAIN_BASE + 0x1d06720, s_actor, (uint64_t)(uintptr_t)h, 0, 0) & 1);
    if (!att) ST64(comps + 0x128, 0);
    uint64_t g = grave_of(s_actor);
    int32_t st = -1;
    uint32_t id = 0;
    if (g) coop_rd(g + COOP_ACTOR_STATE, &st, 4), coop_rd(g + 0x380, &id, 4);
    // (a shot the call refused is not played on: its burst and end would go to the grave asleep in the pool)
    s->ew_grave = g, s->ew_shot = ok;
    if (said++ < 20)
        rt_log("coop: earthwake: slot %d: its stand-in's grave shot (answered %d%s): %llx state %d id %u; handle id %d", i, ok,
               att ? ", its own target slot" : "", (unsigned long long)g, (int)st, id, (int)LD32((uintptr_t)h + 0x10));
}
// The Earthwake's look on the Link: the glow and the field the caster's game shows while it charges. They are not the
// grave's (its burst plays its own XLink key 'Grave' on itself, which the stand-in's grave does) nor another actor's (no
// PlayerShockWave or Expand field woke in the third camp play, only the graves). ELink and SLink have entries named as
// the Player's AS commands DotonCharge and DotonHoming, none DotonSpike (ELink2/elink2.Product.140.belnk,
// SLink2/slink2.Product.140.bslnk), and the node ExecutePlayerSpecialAttack only tests the AS command (main+0x1bccd80
// and main+0x1cfcc50 with "DotonCharge", "DotonSpike"), playing nothing itself.
// They are XLink actions, not keys: an emit by key (main+0xa98cf8, as coop_enemy_fx.c plays a copy's held key) found
// neither in the step 4a run, both handles left empty. The Player's AS starts them through the component at
// [comps+0x298], the AS's XLink bridge: its update (main+0x253cb0, also run by the node
// OneShotXLinkRequestChangeAction, main+0x25aae54) walks the AS's running commands G = [[[comps+0x40]+0x18]+0x18]
// (count [G+0x18], entries [G+0x20] of 0x48 bytes, the name at [entry]+0x10). For the n-th it takes XLink action slot
// n + (s8)[bridge+0x2a]; when that slot's command name changed it calls main+0x2546ac(user + 0xb0, name, frame, slot)
// on the effect user [[bridge+0x80]+0x70] when [bridge+0x34] has the slot's bit, and on the sound user +0x78 when
// [bridge+0x38] has it. main+0x2546ac picks the user instance's slot and calls main+0x288df0, which finds the action of
// that name in the slot, ends the slot's current one and starts the new one's triggers. A name the slot has no action
// for, "" among them, ends the current one [read 2026-11-18].
// A stand-in runs no AS (it plays its owner's clips into its animation graph, coop_standin_anim.c), so its users never
// get these actions. So the owner sends its Doton AS command, and the other game makes the same call on the stand-in's
// users: the action of that name while the owner's Link is in DotonCharge or DotonHoming, "" when it leaves them. The
// slot and masks are read from the stand-in's own bridge when it has one (its +0x70 the stand-in), else from this
// game's Link's: the PlayerPuppet is made from the Player's pack (tools/coop/make_puppet_pack.py), its XLink user the
// Player's [guess: that the two users' action slots agree; the log line gives the bridge and the slot]. The command is
// the first running one: the owner's [comps+0x3a8]+0xb68, the entry the node tests, read 0 at every Earthwake of the
// step 4a run while the name went DotonCharge, DotonHoming, DotonSpike and none, so it is the entry's place in that
// list, not the command's number.
// The command: the Player component [comps+0x3a8] (main+0x0bd3698, what the node reads) holds the running entry at
// +0xb68; its name is [[G+0x20] + entry * 0x48]+0x10, under the count [G+0x18] (main+0x1bccd80).
int ew_as_code(uint64_t me) {
    if (!me) return 0;
    uint64_t comps = coop_actor_comps(me), pc = comps ? coop_rd_ptr(comps + 0x3a8) : 0;
    if (!pc || coop_rd_ptr(pc + 0x18) != me) return 0;   // (the component names its actor at +0x18)
    int32_t idx = -1, n = 0;
    uint64_t g = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(comps + 0x40) + 0x18) + 0x18);
    if (!g || !coop_rd(pc + 0xb68, &idx, 4) || !coop_rd(g + 0x18, &n, 4) || idx < 0 || idx >= n || n > 100000) return 0;
    uint64_t e = coop_rd_ptr(coop_rd_ptr(g + 0x20) + (uint64_t)idx * 0x48), np = e ? coop_rd_ptr(e + 0x10) : 0;
    char nm[16] = "";
    if (!np || !coop_rd(np, nm, 15)) return 0;
    nm[15] = 0;
    int code = !strcmp(nm, "DotonCharge") ? 1 : !strcmp(nm, "DotonHoming") ? 2 : !strcmp(nm, "DotonSpike") ? 3 : 0;
    static int was, said;
    if (code != was && said++ < 40)
        rt_log("coop: earthwake: this Link's AS command is %s (running entry %d of %d)", code ? nm : "not a Doton one", (int)idx, (int)n);
    was = code;
    return code;
}
// The AS's XLink bridge (above) of an actor, 0 when it has none naming it at +0x70.
static uint64_t ew_bridge(uint64_t actor) {
    uint64_t b = actor ? coop_rd_ptr(coop_actor_comps(actor) + 0x298) : 0;
    return b && coop_rd_ptr(b + 0x70) == actor ? b : 0;
}
static void ew_as_tick(Cpu *c, int i) {
    EwSlot *s = &ews[i];
    uint64_t s_actor = coop_players_standin_live(i);
    static const char *const action_of[4] = {"", "DotonCharge", "DotonHoming", ""};
    static _Alignas(16) char name[16];
    static int said;
    if (s->ew_as_want == s->ew_as_have) return;
    s->ew_as_have = s->ew_as_want;
    const char *a = action_of[s->ew_as_want & 3];
    if (!*a && s->ew_fx_slot < 0) return;   // (nothing played: nothing to end)
    uint64_t own = ew_bridge(s_actor), b = own ? own : ew_bridge(coop_player_actor());
    uint64_t xl = coop_rd_ptr(coop_actor_comps(s_actor) + 0x68);
    if (own && coop_rd_ptr(own + 0x80)) xl = coop_rd_ptr(own + 0x80);   // (the bridge's own users when it has some)
    uint64_t eu = xl ? coop_rd_ptr(xl + 0x70) : 0, su = xl ? coop_rd_ptr(xl + 0x78) : 0;
    int8_t base = 0;
    uint32_t em = 0, sm = 0;
    if (!b || !coop_rd(b + 0x2a, &base, 1) || !coop_rd(b + 0x34, &em, 4) || !coop_rd(b + 0x38, &sm, 4)) {
        if (said++ < 40) rt_log("coop: earthwake: slot %d: no AS XLink bridge on the stand-in or this Link: '%s' not set", i, *a ? a : "(end)");
        return;
    }
    int slot = s->ew_fx_slot >= 0 ? s->ew_fx_slot : base;   // (the first running command's slot, above; an end in the slot set)
    snprintf(name, sizeof name, "%s", a);
    int on_e = eu && slot >= 0 && slot < 32 && (em >> slot & 1), on_s = su && slot >= 0 && slot < 32 && (sm >> slot & 1);
    if (on_e) coop_guest_call(c, MOD_MAIN_BASE + 0x2546ac, eu + 0xb0, (uint64_t)(uintptr_t)name, 0, (uint64_t)(uint32_t)slot);
    if (on_s) coop_guest_call(c, MOD_MAIN_BASE + 0x2546ac, su + 0xb0, (uint64_t)(uintptr_t)name, 0, (uint64_t)(uint32_t)slot);
    s->ew_fx_slot = *a ? slot : -1;
    if (said++ < 40)
        rt_log("coop: earthwake: slot %d: XLink action '%s' set on its stand-in in action slot %d (bridge %llx, the stand-in's "
               "own %d; effect user %llx %s, sound user %llx %s)", i, *a ? a : "(none: ended)", slot, (unsigned long long)b,
               own != 0, (unsigned long long)eu, on_e ? "set" : "not in the slot's mask", (unsigned long long)su,
               on_s ? "set" : "not in the slot's mask");
}
// Once per tick for a LIVE stand-in: at most one of its owner's events, in the order the owner's game had them. While
// a charge shot here is under way its burst and end come first; otherwise a new charge does. Events with no charge
// shot here (the stand-in made after the charge began, or no grave) are caught up and not played.
void ew_standin_tick(Cpu *c, int i) {
    EwSlot *s = &ews[i];
    uint64_t s_actor = coop_players_standin_live(i);
    if (!s->ew_seen || !s_actor) return;
    if (s->ew_actor != s_actor) {   // (a new stand-in: its owner's past events are not played, and the handle, which named
        // the old one's grave through its holder, is made empty again, so main+0x1b2f20 never reads a freed holder)
        s->ew_actor = s_actor, s->ew_shot = 0, s->ew_grave = 0, s->ew_have = s->ew_want;
        memset(s->ew_handle, 0, sizeof s->ew_handle);
        s->ew_fx_slot = -1, s->ew_as_have = 0;   // (the old stand-in's effects went with it)
    }
    ew_as_tick(c, i);
    uint8_t w = s->ew_want, h = s->ew_have;
    int charge = (w ^ h) & 3, burst = (w ^ h) & 0xc, end = (w ^ h) & 0x30;
    if (s->ew_shot && burst) {
        s->ew_have = (uint8_t)((h & ~0xc) | (w & 0xc));
        uint64_t eq = coop_rd_ptr(coop_actor_comps(s_actor) + 0x230);   // (the EquipmentUser the grave's ratio query reads)
        if (eq) ST32(eq + 0x4614, (uint32_t)(w >> 6 & 3));   // (the grave reads its parent's)
        ew_send(c, i, 0x7691000bu);
    } else if (s->ew_shot && end) {
        s->ew_have = (uint8_t)((h & ~0x30) | (w & 0x30));
        ew_send(c, i, 0x7691000cu);
        s->ew_shot = 0;
    } else if (charge) {
        // (a burst or end that came with it belongs to an older charge not played here: caught up, not played on this one)
        s->ew_have = (uint8_t)((h & ~0x3f) | (w & 0x3f));
        ew_shoot(c, i);
    } else if (burst || end) {
        s->ew_have = (uint8_t)((h & ~0x3c) | (w & 0x3c));
    }
}

// ---- The shockwave (PlayerShockWave) on a stand-in. The eleventh survey's audit found a Link's PlayerShockWave about
// its stand-in in the other game in none of 11 families ("attack-effect-missing"): the Player's own Shooter makes it,
// and a stand-in runs no AS or AI to make one. The Player's EquipmentUser shoots it: the AS node
// ExecuteEquipmentUserWeaponHitGroundShockwave (main+0x22d6f34, in the vtable beside its name getter, through
// main+0x22d707c, when the weapon strikes the ground) and main+0x23edb64 call main+0x1b7a384(s0 scale, s1 damage rate, x0 EquipmentUser, x1 position, w2
// attack type, x3 equipment slot, w4 Shooter row key, x5 flag), which stores the key at eq+0x3ef4 and calls
// main+0x1b798f0 (that one is also called by main+0x1b790e0); main+0x1b798f0 builds the shot request and hands it to
// the Shooter, main+0x1bfbaa4(shooter, request), from main+0x1b7a244 [read 2026-11-20]. The request: +0x1924 the
// attack type, +0x1928 the row key, +0x193c the scale (with the weapon's part added when x5 bit 0 is set), +0x1964 the
// position. The waves read in the survey's records came as a Link landed after a strike put lifted it 0.3 m mid-swing
// (Lynel B, Moriblin_Bone B, Treant A: "stops falling", then "striking object PlayerShockWave") [likely: an airborne
// attack's landing; the owner logs the AS command running at each shot, wave_owner_tick].
// The owner: the hook of main+0x1bfbaa4 (coop_enemy_hooks.c, before the enemy sync's gate, maybe on another thread)
// notes a request on this Link's Shooter whose key is the row of this Link's own PlayerShockWave (found by its pool
// actor's name), and NetState.wave_* carries the latest with a count. The other game makes the same call on the
// stand-in's EquipmentUser (the PlayerPuppet keeps the Player's EquipmentUserParam and ShooterParam, as the grave
// showed), with the owner's final scale and x5 0, slot 0. Of what main+0x1b798f0 reads with no check: the weapon's
// [comps+0x508] (+0x7e4, +0x499, +0x50c), [eq+0x1620] (+0x2d5), and the stand-in's [comps+0xa8], through which
// main+0x1b3b19c finds its AttackParam (the game's default one when the table lacks it; what that default call
// returns is not read) for main+0x1b802d0; main+0xc3c758's [comps+0x428] is checked by its caller. So the call is made
// only with those three set, and with the stand-in's Shooter, its wave row and a weapon in slot 0 [read; not yet run]. The call also sets bits 0x400 (and
// at times 0x100) of the stand-in's attack slot +0xf0, and, when its weapon's attack object holds a target (+0x50c),
// passes that target to main+0x1978e10 [open: what those do on a stand-in is not read]. Its hits on enemies are taken out
// (coop_contact.c, coop_players_standin_shot): the owner's game counts its own wave's.
// Each stand-in's PlayerShockWave state (NetState.wave_*; wave_standin_tick), by stand-in slot: the count last heard
// and the count played (wave_seen 0: nothing heard yet, taken as is), the stand-in they were played for, and the
// latest shot.
typedef struct {
    uint8_t wave_want, wave_have;
    int wave_seen;
    uint64_t wave_actor;
    uint32_t wave_key, wave_type;
    float wave_pos[3], wave_scale;
} WaveSlot;
static WaveSlot waves[COOP_MAX_PLAYERS];
void coop_standin_wave_reset(int i) { waves[i].wave_seen = 0, waves[i].wave_actor = 0; }   // (a slot taken anew)
// Its owner's state heard (coop_players.c): a shot count that changed, or the first heard (taken as is, not played).
void coop_standin_wave_heard(int i, const NetState *st) {
    WaveSlot *s = &waves[i];
    if (st->wave_n != s->wave_want || !s->wave_seen) {
        s->wave_want = st->wave_n, s->wave_key = st->wave_key, s->wave_type = st->wave_type, s->wave_scale = st->wave_scale;
        memcpy(s->wave_pos, st->wave_pos, sizeof s->wave_pos);
        if (!s->wave_seen) s->wave_have = s->wave_want, s->wave_seen = 1;
    }
}
// The receiving side. Whether an actor is a live stand-in's PlayerAttackGrave or PlayerShockWave (the ones ew_shoot and
// wave_shoot shoot for its owner): the contact filter and the audit tell it from this Link's own by it.
int coop_players_standin_shot(uint64_t a) {
    if (!a) return 0;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)   // (of a live stand-in's own pool: read each time, as a gone one's address may be reused)
        if (coop_players_standin_live(i) && (grave_of(coop_players_standin_live(i)) == a || wave_of(coop_players_standin_live(i)) == a)) return 1;
    return 0;
}
// This Link's Shooter and its PlayerShockWave row key (set on the tick; read by the hook, which may run elsewhere),
// and the latest shot the hook noted: written field by field, then the count (the tick reads the count first).
static _Atomic uint64_t wave_shooter;
static _Atomic uint32_t wave_key_me, wave_n_me, wave_type_me, wave_bits_me[4];
uint64_t wave_of(uint64_t actor) {
    uint32_t key = atomic_load(&wave_key_me);
    uint64_t sh = actor ? coop_rd_ptr(coop_actor_comps(actor) + 0x448) : 0;
    int row = key ? coop_shooter_row_index(sh, key) : -1;
    return row < 0 ? 0 : coop_shooter_row_actor(sh, row);
}
void coop_players_shot_seen(Cpu *c) {
    uint64_t sh = atomic_load(&wave_shooter), q = c->x[1];
    if (!sh || c->x[0] != sh || q < 0x10000) return;
    uint32_t key = 0, type = 0, want = atomic_load(&wave_key_me);
    float pos[3], scale = 0;
    if (!coop_rd(q + 0x1928, &key, 4)) return;
    static _Atomic int said_any;   // (the first shots of this Link's Shooter, any row: which keys and callers come here)
    if (atomic_fetch_add(&said_any, 1) < 12)
        rt_log("coop: wave: this Link's Shooter is asked to shoot row key %08x from main+%#llx%s", key, (unsigned long long)(c->x[30] - MOD_MAIN_BASE),
               key == want ? " (its PlayerShockWave)" : "");
    if (!want || key != want || !coop_rd(q + 0x1924, &type, 4) || !coop_rd(q + 0x193c, &scale, 4) || !coop_rd(q + 0x1964, pos, 12)) return;
    uint32_t b[4];
    memcpy(b, pos, 12), memcpy(&b[3], &scale, 4);
    for (int k = 0; k < 4; k++) atomic_store(&wave_bits_me[k], b[k]);
    atomic_store(&wave_type_me, type);
    uint32_t n = atomic_fetch_add(&wave_n_me, 1) + 1;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 20)
        rt_log("coop: wave: this Link's PlayerShockWave %u at %.2f %.2f %.2f, scale %.2f, attack type %u, from main+%#llx", n, pos[0], pos[1], pos[2], scale, type,
               (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
}
void wave_owner_tick(uint64_t me, NetState *st) {
    uint64_t sh = me ? coop_rd_ptr(coop_actor_comps(me) + 0x448) : 0;
    static uint64_t sh_was;
    if (sh != sh_was) {   // (a new Shooter, or none: its PlayerShockWave row found again by the pool actor's name)
        uint32_t key = 0;
        uint64_t tab = sh ? coop_rd_ptr(sh + 0x20) : 0;
        int32_t n = 0;
        if (tab && coop_rd(sh + 0x2c, &n, 4) && n > 0 && n <= 32)
            for (int i = 0; i < n && !key; i++) {
                uint64_t a = coop_shooter_row_actor(sh, i);
                char nm[48];
                if (a && !strcmp(coop_actor_name(a, nm, sizeof nm), "PlayerShockWave")) coop_rd(tab + (uint64_t)i * 0x38, &key, 4);
            }
        if (!sh || key) {   // (none found while its pool is not made yet: asked again next tick, the count still sent)
            sh_was = sh;
            atomic_store(&wave_key_me, key), atomic_store(&wave_shooter, sh);
            static int said;
            if (sh && said++ < 10) rt_log("coop: wave: this Link's Shooter %llx: its PlayerShockWave row key %08x", (unsigned long long)sh, key);
        }
    }
    uint32_t n = atomic_load(&wave_n_me), b[4];
    static uint32_t n_was;
    if (n != n_was) {   // (what made it: the AS command running on the tick after the shot)
        char cmd[48];
        static int said;
        if (said++ < 20) rt_log("coop: wave: this Link's PlayerShockWave %u came with its AS command '%s'", n, coop_as_command_name(me, cmd, sizeof cmd) ? cmd : "?");
        n_was = n;
    }
    for (int k = 0; k < 4; k++) b[k] = atomic_load(&wave_bits_me[k]);
    uint32_t type = atomic_load(&wave_type_me);
    st->wave_n = (uint8_t)n, st->wave_type = (uint8_t)(type > 255 ? 255 : type), st->wave_key = atomic_load(&wave_key_me);
    memcpy(st->wave_pos, b, 12), memcpy(&st->wave_scale, &b[3], 4);
}
static void wave_shoot(Cpu *c, int i) {
    WaveSlot *s = &waves[i];
    uint64_t s_actor = coop_players_standin_live(i);
    static int said, probed[COOP_MAX_PLAYERS];
    uint64_t comps = coop_actor_comps(s_actor), sh = comps ? coop_rd_ptr(comps + 0x448) : 0, eq = comps ? coop_rd_ptr(comps + 0x230) : 0;
    int row = coop_shooter_row_index(sh, s->wave_key);
    uint64_t pool = row >= 0 ? coop_shooter_row_actor(sh, row) : 0, weapon = eq ? coop_gear_row_actor(eq, 0) : 0;
    uint64_t watk = weapon ? coop_rd_ptr(coop_actor_comps(weapon) + 0x508) : 0, e1620 = eq ? coop_rd_ptr(eq + 0x1620) : 0;
    uint64_t gpt = comps ? coop_rd_ptr(comps + 0xa8) : 0;
    if (!probed[i]++)   // (once per slot: what the call reads)
        rt_log("coop: wave: slot %d: its stand-in's Shooter %llx, row %d of key %08x (pool actor %llx), EquipmentUser %llx (+0x18 %s, "
               "+0x1620 %llx), weapon in slot 0 %llx (its +0x508 %llx), parameter table %llx", i, (unsigned long long)sh, row, s->wave_key, (unsigned long long)pool,
               (unsigned long long)eq, eq && coop_rd_ptr(eq + 0x18) == s_actor ? "the stand-in" : "not the stand-in", (unsigned long long)e1620,
               (unsigned long long)weapon, (unsigned long long)watk, (unsigned long long)gpt);
    if (row < 0 || !pool || !eq || coop_rd_ptr(eq + 0x18) != s_actor || !weapon || !watk || !e1620 || !gpt) {
        if (said++ < 20) rt_log("coop: wave: slot %d: its owner's PlayerShockWave not shown: %s", i,
                                row < 0 || !pool ? "no PlayerShockWave row on the stand-in's Shooter" : !weapon ? "no weapon in the stand-in's slot 0"
                                : "the stand-in's EquipmentUser or weapon lacks what the shot reads");
        return;
    }
    static _Alignas(16) float at[4];
    memcpy(at, s->wave_pos, 12), at[3] = 0;
    uint64_t r = coop_guest_call6f(c, MOD_MAIN_BASE + 0x1b7a384, s->wave_scale, 1.0f, eq, (uint64_t)(uintptr_t)at, s->wave_type, 0, s->wave_key, 0);
    if (said++ < 20) rt_log("coop: wave: slot %d: its owner's PlayerShockWave shot from its stand-in at %.2f %.2f %.2f, scale %.2f (answered %llu)", i,
                            at[0], at[1], at[2], s->wave_scale, (unsigned long long)(r & 1));
}
void wave_standin_tick(Cpu *c, int i) {
    WaveSlot *s = &waves[i];
    uint64_t s_actor = coop_players_standin_live(i);
    if (!s->wave_seen || !s_actor) return;
    if (s->wave_actor != s_actor) { s->wave_actor = s_actor, s->wave_have = s->wave_want; return; }   // (a new stand-in: past shots not played)
    if (s->wave_have == s->wave_want) return;
    s->wave_have = s->wave_want;   // (two shots between two states: the latest one shown, once)
    wave_shoot(c, i);
}
