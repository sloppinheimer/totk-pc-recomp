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
