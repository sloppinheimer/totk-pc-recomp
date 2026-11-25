// An enemy's physics and contact effects and sounds, and those its components make by their own timers, carried from
// its owner to its copies.
//
// A copy makes almost none of what its owner's physics and contact paths make on it: the ragdoll's and the body's
// contact sounds (RagdollLand, Drag:Mt, Drag:Obj, from the contact sound player's family, every emit returning into
// main+0x7ca7e0 through main+0x7cb600, main+0x7cb91c or main+0x7cbbbc), and the foot component's landing and grass
// trails (FootStep_Land from main+0x32b448, GrassTrackLoop from main+0x32a998 and main+0x329e70, each through the
// search-and-emit wrapper's call that returns to main+0x340ab8). The survey's move batch (step2-refusals worktree,
// build/moves-b1, four Moblin and Bokoblin families) counted, by caller, the owners' 512, 89 and 16 contact emits
// against the copies' 14, 2 and 0, and 478, 235 and 97 foot ones against 14, 12 and 2: a copy runs no ragdoll contact of
// its owner's, and its foot component lands and treads its own way. Its footsteps (main+0x32a5e8) and the AS's
// triggers (the trigger pass, returning to main+0x3ab168) pair 98 % and more and are left to the copy.
//
// So at the one place an XLink event is set up (main+0x340b94: x0 the user, x1 the call-table entry whose first word is
// the key, x2 the handle out), an emit of those callers on an enemy of the sync is, as for a Link (coop_players.c, "A
// Link's effects and sounds, carried to its stand-in"):
// - run here (this game runs it): made, then told by key (ENM_PHYSFX, reliable, sent at phase 0), and one still alive
//   a frame later (its handle {pool u8, index s16 at +2, generation s32 at +4} names a live event, as main+0x7c44f8
//   checks it) is told again when it ends;
// - a copy here: refused, so each effect has one source. A refused emit returns as the emit's own guard does
//   (main+0x340bc8: before any store, x0 the user, the caller's handle untouched) [read].
// The copy's game makes each told one on its copy's user of the same kind (the effect user [[comps+0x68]+0x70], the
// sound user +0x78) by key (main+0xa98cf8, main+0xa98d00), and stops a held one (main+0x6e34e8, the pair: the
// effect's handle at +0, the sound's at +8) when its end comes, when it is kept past PHX_HELD_MAX_NS, when its place
// in the table is needed, or when the enemy is no longer a copy here. Not carried: where the effect is placed after its
// emit (a contact's point): it is made at the copy's user's own place. Every drop is counted in the log lines.
// Off by default: TOTK_COOP_EN_PHYSFX=1 turns it on (the 2026-11-24 review found problems still to fix).
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_game.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"

typedef struct { Enid id; uint32_t ev; uint8_t kind, mode, pad[2]; char key[48]; } MPhysFx;   // kind 1 effect, 2 sound; mode 1 made, 2 ended
#define PHX_OUT 512
#define PHX_END 256
#define PHX_LIVE 256
#define PHX_IN 1024
#define PHX_HELD 256
#define PHX_HELD_MAX_NS 30000000000ull   // (a held one heard no end for this long is stopped here)

static int phx_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = cfg_get("TOTK_COOP_EN_PHYSFX"); v = e && *e && *e != '0'; }   // (off unless set: the 2026-11-24 review's fixes are not in yet)
    return v;
}
// The callers carried, by the emit's return (x30 at its entry) and its caller's ([x29 + 8]), main+ offsets: every emit
// of the contact sound player main+0x7cb438 (body main+0x7cb438 to main+0x7cbd9b [ghidra]: its RagdollLand, Drag and
// Roll at main+0x7cb600, main+0x7cb91c and main+0x7cbbbc), and every one the foot component main+0x3291a0 (to
// main+0x32c33b) makes through the search-and-emit wrapper main+0x340980 (its call returns to main+0x340ab8; the
// component calls it through a pointer, so no direct reference lists its sites): FootStep_Land, GrassTrackLoop,
// BushTrack, WetTrack, WaterTrack, WaterTrackLoop, all the records show. Not its FootStep (its own direct call) nor its
// Footprint and FootEffect (other wrappers), which a copy makes itself. And the wing flap's: main+0x1c00ce8 (called
// through a pointer) emits Flap by main+0x1c00de0 (to main+0x1c00e93, its emit returning to main+0x1c00e90) when its
// own countdown (+0x24 or +0x28 of its record) runs out while the flapping amount is above 0 [ghidra], a timer each
// game ran for itself: an Aerocuda's Flap told apart in both directions (moblin-builder's read of survey-builder's
// build/moves-b2). And the chemical element's: main+0x18d895c (to main+0x18d8d9b) emits an enemy's Chemical_Fire and
// Chemical_Electricity itself [ghidra]; build/moves-b2 counted the owners' 9 Chemical_Electricity against the copies' 0.
static int phx_caller(uint32_t from, uint32_t from2) {
    if (from >= 0x7cb438 && from < 0x7cbd9c) return 1;                                 // (contact sounds)
    if (from >= 0x1c00de0 && from < 0x1c00e94) return 1;                               // (the wing flap)
    if (from >= 0x18d895c && from < 0x18d8d9c) return 1;                               // (the chemical element)
    return from == 0x340ab8 && from2 >= 0x3291a0 && from2 < 0x32c33c;                  // (the foot component's landing and trails)
}
static uint32_t main_off(uint64_t a) { return a >= MOD_MAIN_BASE && a - MOD_MAIN_BASE < 0x10000000ull ? (uint32_t)(a - MOD_MAIN_BASE) : 0; }
static int users_of(uint64_t actor, uint64_t *eu, uint64_t *su) {
    uint64_t xl = actor ? coop_rd_ptr(en_comps(actor) + 0x68) : 0;
    *eu = xl ? coop_rd_ptr(xl + 0x70) : 0, *su = xl ? coop_rd_ptr(xl + 0x78) : 0;
    return xl != 0;
}
static int phx_alive(const uint8_t h[8]) {
    int8_t pool = (int8_t)h[0];
    int16_t ix;
    int32_t gen;
    memcpy(&ix, h + 2, 2), memcpy(&gen, h + 4, 4);
    if (ix < 0 || pool < 0 || pool > 15) return 0;
    uint64_t bases = coop_rd_ptr(MOD_MAIN_BASE + 0x395f388), strides = coop_rd_ptr(MOD_MAIN_BASE + 0x395f390);
    uint64_t b = bases ? coop_rd_ptr(bases + 8ull * (uint64_t)pool) : 0, st = strides ? coop_rd_ptr(strides + 8ull * (uint64_t)pool) : 0;
    int32_t g = 0;
    return b && st && coop_rd(b + st * (uint64_t)ix + 0x20, &g, 4) && g == gen;
}

static PlatMutex phx_lk;
static MPhysFx phx_out[PHX_OUT], phx_end[PHX_END];
static int phx_out_n, phx_end_n;
static struct { Enid id; uint32_t ev; uint8_t kind, used; uint8_t h[8]; char key[48]; } phx_live[PHX_LIVE];   // this game's held ones
static struct { uint64_t from; MPhysFx m; } phx_in[PHX_IN];
static _Atomic uint32_t phx_in_w, phx_in_r, phx_ev;
static _Atomic uint32_t n_sent, n_made, n_ended, n_refused, n_drop_out, n_drop_end, n_untracked, n_drop_in, n_evicted, n_aged, n_no_copy, n_unmade;
static __thread int phx_inside;

static void put(MPhysFx *q, int *n, int cap, _Atomic uint32_t *drops, Enid id, uint32_t ev, uint8_t kind, uint8_t mode, const char *key) {   // (under phx_lk)
    if (*n >= cap) { atomic_fetch_add_explicit(drops, 1, memory_order_relaxed); return; }
    MPhysFx *m = &q[(*n)++];
    memset(m, 0, sizeof *m);
    m->id = id, m->ev = ev, m->kind = kind, m->mode = mode;
    snprintf(m->key, sizeof m->key, "%s", key);
}
// The enemy of the sync a user belongs to: its table entry (-1 none) and its kind of user (1 effect, 2 sound). Each
// listed enemy's own users are read and compared (the user's own link to its actor is not read), only for an emit of
// the callers above, a few a second.
static int entry_of_user(uint64_t u, int *kind) {
    for (int i = 0; i < EN_N; i++) {
        uint64_t a = en_tab[i].used && en_tab[i].cell >= 0 ? en_tab[i].actor : 0, eu, su;
        if (a < 0x10000 || !users_of(a, &eu, &su)) continue;
        *kind = u == eu ? 1 : u == su ? 2 : 0;
        if (*kind) return i;
    }
    return -1;
}

// From coop_spawn.c at main+0x340b94's entry. 1: handled here (the emit made, or refused); 0: run on.
int coop_physfx_emit(Cpu *c) {
    if (!phx_on() || phx_inside || !atomic_load_explicit(&en_active, memory_order_relaxed)) return 0;   // (the setting first: off reads nothing)
    uint64_t u = c->x[0];
    if (u < 0x10000 || c->x[1] < 0x10000) return 0;
    uint32_t from = main_off(c->x[30]);
    if (from != 0x340ab8 && (from < 0x7cb438 || from >= 0x7cbd9c) && (from < 0x1c00de0 || from >= 0x1c00e94)
        && (from < 0x18d895c || from >= 0x18d8d9c)) return 0;   // (the cheap test first)
    uint32_t from2 = main_off(c->x[29] > 0x10000 ? coop_rd_ptr(c->x[29] + 8) : 0);
    if (!phx_caller(from, from2)) return 0;
    int kind = 0, i = entry_of_user(u, &kind);
    if (i < 0) return 0;
    char key[48] = "";
    uint64_t entry = coop_rd_ptr(c->x[1]), kp = entry > 0x10000 ? coop_rd_ptr(entry) : 0;
    if (kp > 0x10000) coop_rd(kp, key, sizeof key - 1);
    key[sizeof key - 1] = 0;
    for (char *q = key; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
    if (!key[0]) return 0;
    Enid id = en_tab[i].id;
    uint64_t owner = en_tab[i].owner, me = coop_ctr_me();
    if (!owner || !me) return 0;   // (nobody's yet: left to the game)
    if (owner == me) {   // (run here: made, then told)
        uint64_t hp = c->x[2];
        phx_inside = 1, c->pc = MOD_MAIN_BASE + 0x340b94;
        rt_dispatch(c);
        phx_inside = 0;
        uint8_t h[8] = {0};
        uint32_t ev = atomic_fetch_add_explicit(&phx_ev, 1, memory_order_relaxed) + 1;
        int live = hp > 0x10000 && coop_rd(hp, h, 8) && phx_alive(h);
        plat_mutex_lock(&phx_lk);
        put(phx_out, &phx_out_n, PHX_OUT, &n_drop_out, id, ev, (uint8_t)kind, 1, key);
        if (live) {   // (a live event: kept, to tell its end; none free: counted, the copy's game stops it by age)
            int j = 0;
            while (j < PHX_LIVE && phx_live[j].used) j++;
            if (j < PHX_LIVE) phx_live[j].used = 1, phx_live[j].id = id, phx_live[j].ev = ev, phx_live[j].kind = (uint8_t)kind, memcpy(phx_live[j].h, h, 8), snprintf(phx_live[j].key, sizeof phx_live[j].key, "%s", key);
            else atomic_fetch_add_explicit(&n_untracked, 1, memory_order_relaxed);
        }
        plat_mutex_unlock(&phx_lk);
        return 1;
    }
    // (a copy here: its own refused, its owner's carried instead)
    uint32_t k = atomic_fetch_add_explicit(&n_refused, 1, memory_order_relaxed);
    if (k < 10 || (k & 4095) == 0) rt_log("coop: en: physfx: the copy of %s %016llx: its own '%s' not made: its owner's are carried (%u refused so far)", en_tab[i].name, (unsigned long long)id.a, key, k + 1);
    return 1;
}

// From coop_enemy_fx.c en_fx_msg: one heard, kept for phase 0. 1: it was one.
int coop_physfx_msg(const CoopCtrMsg *msg) {
    if (msg->type != ENM_PHYSFX) return 0;
    if (!phx_on()) return 1;   // (off here: the other game's told ones are dropped, as nothing makes them)
    const MPhysFx *m = (const MPhysFx *)msg->d;
    if (msg->len != (int)sizeof *m || !memchr(m->key, 0, sizeof m->key) || (m->kind != 1 && m->kind != 2) || (m->mode != 1 && m->mode != 2)) return 1;
    uint32_t w = atomic_load(&phx_in_w);
    if (w - atomic_load(&phx_in_r) >= PHX_IN) { atomic_fetch_add_explicit(&n_drop_in, 1, memory_order_relaxed); return 1; }
    phx_in[w % PHX_IN].from = msg->from, phx_in[w % PHX_IN].m = *m;
    atomic_store(&phx_in_w, w + 1);
    return 1;
}

// The copies' made ones: a held one is stopped at its end.
static struct { uint64_t from, actor, ns; Enid id; uint32_t ev; _Alignas(16) uint8_t h[16]; } held[PHX_HELD];
static void stop(Cpu *c, int j) {
    if (held[j].actor) coop_guest_call(c, MOD_MAIN_BASE + 0x6e34e8, (uint64_t)(uintptr_t)held[j].h, (uint64_t)(uint32_t)-1, 0, 0);
    held[j].ev = 0, held[j].actor = 0;
}
// The table entry of a copy here of that enemy, run by that game (-1 none).
static int copy_entry(Enid id, uint64_t owner) {
    uint64_t me = coop_ctr_me();
    for (int i = 0; i < EN_N; i++)
        if (en_tab[i].used && enid_eq(en_tab[i].id, id) && en_tab[i].owner == owner && owner != me && en_tab[i].cell >= 0 && en_tab[i].actor) return i;
    return -1;
}

// Phase 0 (coop_enemy_copy.c en_copy_phase0): this game's held ones that ended, then what was queued, told; the other
// games' told ones made or ended on the copies here.
void en_physfx_phase0(Cpu *c) {
    if (!phx_on()) return;
    static MPhysFx out[PHX_END + PHX_OUT];
    plat_mutex_lock(&phx_lk);
    for (int j = 0; j < PHX_LIVE; j++) if (phx_live[j].used && !phx_alive(phx_live[j].h)) {
        if (phx_end_n >= PHX_END) { atomic_fetch_add_explicit(&n_drop_end, 1, memory_order_relaxed); continue; }   // (kept, told when there is room)
        phx_live[j].used = 0;
        put(phx_end, &phx_end_n, PHX_END, &n_drop_end, phx_live[j].id, phx_live[j].ev, phx_live[j].kind, 2, phx_live[j].key);
    }
    int n = 0;
    memcpy(out, phx_end, sizeof *out * (size_t)phx_end_n), n = phx_end_n, phx_end_n = 0;   // (the ends first)
    memcpy(out + n, phx_out, sizeof *out * (size_t)phx_out_n), n += phx_out_n, phx_out_n = 0;
    plat_mutex_unlock(&phx_lk);
    if (n) {
        for (int k = 0; k < n; k++) coop_ctr_send(0, ENM_PHYSFX, COOP_CTR_RELIABLE, &out[k], (int)sizeof out[k]);
        uint32_t s = atomic_fetch_add_explicit(&n_sent, (uint32_t)n, memory_order_relaxed);
        if (s < 5 || (s & ~0x3ffu) != ((s + (uint32_t)n) & ~0x3ffu))
            rt_log("coop: en: physfx: this game's enemies' physics and contact effects told to the other games: %u so far (dropped: %u makes, %u ends held back, %u held ones untracked)",
                   s + (uint32_t)n, atomic_load(&n_drop_out), atomic_load(&n_drop_end), atomic_load(&n_untracked));
    }
    uint64_t now = plat_now_ns();
    static uint64_t aged_at;
    static int next;
    if (now - aged_at > 1000000000ull) {   // (once a second: one heard no end for PHX_HELD_MAX_NS, or whose enemy is no longer a copy here)
        aged_at = now;
        for (int j = 0; j < PHX_HELD; j++) if (held[j].actor) {
            int i = copy_entry(held[j].id, held[j].from);
            if (i < 0 || en_tab[i].actor != held[j].actor) {   // (taken over, let go or gone: stopped if its actor is still this one)
                if (en_cell_of(held[j].actor)) stop(c, j); else held[j].ev = 0, held[j].actor = 0;
                atomic_fetch_add_explicit(&n_aged, 1, memory_order_relaxed);
            } else if (now - held[j].ns > PHX_HELD_MAX_NS) stop(c, j), atomic_fetch_add_explicit(&n_aged, 1, memory_order_relaxed);
        }
    }
    static _Alignas(16) char key[48];
    while (atomic_load(&phx_in_r) != atomic_load(&phx_in_w)) {
        uint32_t r = atomic_load(&phx_in_r);
        uint64_t from = phx_in[r % PHX_IN].from;
        MPhysFx m = phx_in[r % PHX_IN].m;
        atomic_store(&phx_in_r, r + 1);
        if (m.mode == 2) {
            for (int j = 0; j < PHX_HELD; j++) if (held[j].actor && held[j].from == from && held[j].ev == m.ev && enid_eq(held[j].id, m.id)) {
                stop(c, j);
                atomic_fetch_add_explicit(&n_ended, 1, memory_order_relaxed);
                break;
            }
            continue;
        }
        int i = copy_entry(m.id, from);
        uint64_t eu = 0, su = 0, actor = i >= 0 ? en_tab[i].actor : 0;
        if (!actor || !users_of(actor, &eu, &su) || !(m.kind == 1 ? eu : su)) { atomic_fetch_add_explicit(&n_no_copy, 1, memory_order_relaxed); continue; }
        int j = next;
        next = (next + 1) % PHX_HELD;
        if (held[j].actor) stop(c, j), atomic_fetch_add_explicit(&n_evicted, 1, memory_order_relaxed);   // (stopped before its place is reused)
        memset(held[j].h, 0, sizeof held[j].h);
        held[j].h[0] = held[j].h[8] = 0xff, held[j].h[2] = held[j].h[3] = held[j].h[10] = held[j].h[11] = 0xff;   // (both halves blank, index -1)
        held[j].from = from, held[j].id = m.id, held[j].ev = m.ev, held[j].actor = actor, held[j].ns = now;
        snprintf(key, sizeof key, "%s", m.key);
        // (the effect's handle at +0 of the pair, the sound's at +8, as the stop reads them; the checker's record of an
        // emit by key not written, as its owner's emit was none: the made event's own record pairs it, coop_check.c)
        extern __thread int coop_check_quiet;
        phx_inside = 1, coop_check_quiet = 1;
        coop_guest_call(c, MOD_MAIN_BASE + (m.kind == 1 ? 0xa98cf8 : 0xa98d00), m.kind == 1 ? eu : su, (uint64_t)(uintptr_t)key, (uint64_t)(uintptr_t)(held[j].h + (m.kind == 1 ? 0 : 8)), 0);
        phx_inside = 0, coop_check_quiet = 0;
        int16_t hix;
        memcpy(&hix, held[j].h + (m.kind == 1 ? 2 : 10), 2);
        if (hix < 0) { atomic_fetch_add_explicit(&n_unmade, 1, memory_order_relaxed); held[j].actor = 0; continue; }   // (no handle: a one-shot gone at once, or nothing found by its key; counted apart, not as made)
        uint32_t k = atomic_fetch_add_explicit(&n_made, 1, memory_order_relaxed);
        if (k < 10 || (k & 4095) == 0)
            rt_log("coop: en: physfx: %s %016llx's '%s' (%s) made on its copy (%u made, %u ended, %u of the copies' own refused; %u left no handle (a one-shot gone at once, or nothing found by its key); dropped heard %u, no copy here %u, held ones stopped to make room %u, stopped by age or hand-over %u)",
                   en_tab[i].name, (unsigned long long)m.id.a, key, m.kind == 1 ? "effect" : "sound", k + 1, atomic_load(&n_ended), atomic_load(&n_refused), atomic_load(&n_unmade),
                   atomic_load(&n_drop_in), atomic_load(&n_no_copy), atomic_load(&n_evicted), atomic_load(&n_aged));
    }
}
