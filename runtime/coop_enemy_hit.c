// Co-op: the enemy sync's hits and deaths (docs/coop/enemy-sync.md sections 8 and 9).
//
// Life. An enemy's life points are its owner's: a copy's are written from the owner's states before every calc.
// A hit is decided in the game that saw it: the copy's damage step runs there as the game wrote it (so the blow, the
// flinch and the numbers show at once); what the copy's life lost since it was last written is that game's hits, sent
// to the owner (HIT, reliable), and for a second and a half the copy shows the lower of the stated life and the life
// after that hit, so the life does not rise again while the hit travels. The owner takes the same points from its enemy; at 0 it asks the game for the death.
//
// Death. It is the owner's enemy that dies (its drops, its kill record). The owner states its death word in every
// STATE and DEATH once, reliably, when the word becomes valid; every game then keeps a tombstone for the placement. A
// copy never dies by itself (its death component refuses every request but this file's and reserves no drops): when
// the owner's word is valid the copy's death is asked for with the owner's causes, it waits at its third phase as a
// switched-off enemy's does, and it is given the signal the action graph would give when the owner's death has passed
// that phase. The copy's own death tick then ends it. An actor this game's placement makes at a tombstoned place is
// put away by the placement's own dead call and a delete request.
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coop_math.h"
#include "cfg.h"

#include "coop_enemy.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "coop_contact.h"
#include "coop_ctr.h"
#include "coop_elem.h"
#include "coop_enemy_act.h"
#include "coop_enemy_act_test.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_hit.h"
#include "coop_enemy_rel.h"
#include "coop_enemy_zstuck.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_players.h"
#include "coop_spawn.h"
#include "coop_enemy_held.h"

#define FN_RAG_RECOVER 0x1bdf2b4    // (ragdoll component): the recovery start, facts/enemies.md 8
#define FN_RAG_STATE 0x1bdc9a0      // (ragdoll component, state): writes the state; the Recover module's end writes 0

// by: the striking player's id when the number is passed on by another game (0: the sender's player); last: the
// sender's life when it gave the enemy up (-1 none: an ordinary hit, dmg its life; "A hand-over's life" below)
typedef struct { Enid id; uint32_t epoch, serial; int32_t dmg; uint32_t pad; int32_t by, last; } MHit;
typedef struct { Enid id; uint32_t dstate; uint8_t kill, end, woke, pad; } MDeath;   // woke (with end): a holder or reserve child woke for its next use (en_reserve_woke)

static uint32_t n_hits_sent, n_hits_taken, n_hits_lost, n_deaths, n_struck_sent, n_struck_taken;   // (n_struck_*: blows of no damage on an animal's copy)

static uint64_t dc_of(uint64_t actor) { return coop_rd_ptr(coop_actor_comps(actor) + 0x1c8); }
static uint64_t hp_word(uint64_t actor) {
    uint64_t l = coop_rd_ptr(coop_actor_comps(actor) + 0x2f8), h = l ? coop_rd_ptr(l + 0x1830) : 0;
    return h ? h + 8 : 0;
}
static void hp_write(uint64_t actor, int32_t v) {
    uint64_t p = hp_word(actor);
    int32_t was = 0;
    if (p && coop_rd(p, &was, 4) && was != v) memcpy((void *)(uintptr_t)p, &v, 4);
}

// A death word another game states is taken only when valid (bit 0), in a phase (bits 1 to 3 nonzero) and with a
// cause the game's table has (bits 4 to 8, 0 to 20: facts/enemies.md 9.1); the second cause (bits 9 to 13) is a
// 5-bit field whose every value the request takes as given.
static int dword_ok(uint32_t w) { return (w & 1) && ((w >> 1) & 7) && ((w >> 4) & 0x1f) <= 20; }

// The signal to a copy whose entry was freed at its owner's DEATH_END while its death still waited at phase 3 for it:
// left so, the actor thought again, ran its own Die action and ragdoll and stayed 2 s longer than the owner's, sliding
// 4 m (research R34 5d). Given here, on the actor's own thread like the copy's signal in en_hit_precalc, by the same
// compare-and-swap (phase 3 -> 4, as ExecuteDeathSignalDeathProcedure sets it), so its death tick runs on to its
// delete as the owner's did. Waited for at phases 1 and 2 (DEATH_END may come before the copy reached 3); dropped
// once the death is past 3 or the frame set at DEATH_END has passed, so a death of the actor's own later is not cut.
// That a death given the signal without its Die action having run still ends in the delete is read from facts 9.2's
// phase table (4 to 7 are the tick's), not measured.
// 1: the signal given now (a Gibdo's stuck items are let go of in the same pre-calc, before the death tick that runs on
// to its delete: coop_enemy_zstuck.c zs_death_drop)
static int death_signal_due(uint64_t actor, EnCell *m, uint64_t dc) {
    uint32_t until = atomic_load_explicit(&m->death_sig_frame, memory_order_relaxed), w = 0;
    if (!until) return 0;
    // (only while the cell is bound to no entry, the copy freed at DEATH_END: bound again, the actor is an enemy of
    // the sync once more, owned here or a copy, and a death of its own is not to be cut; a review, 2026-11-17)
    if ((int32_t)(until - coop_sess_frame_no()) < 0 || atomic_load(&m->en) >= 0 || !dc || !coop_rd(dc + 0x20, &w, 4)) { atomic_store(&m->death_sig_frame, 0); return 0; }
    if (!(w & 1) || ((w >> 1) & 7) < 3) return 0;   // (not dying yet, or before its third phase: waited for)
    if ((w & 0xe) != 6) { atomic_store(&m->death_sig_frame, 0); return 0; }   // (past the third phase already: its own tick ends it)
    uint32_t to = (w & ~0xeu) | 8;
    if (!__atomic_compare_exchange_n((uint32_t *)(uintptr_t)(dc + 0x20), &w, to, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return 0;   // (the word changed under it: asked again next frame)
    atomic_store(&m->death_sig_frame, 0);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: death: the copy %llx, freed at its owner's end, is given the signal at phase 3", (unsigned long long)actor);
    return 1;
}

void en_hit_end_hold(Cpu *c, uint64_t actor, EnCell *m) {
    death_signal_due(actor, m, dc_of(actor));
    en_zstuck_end_hold(c, actor, m);   // (a Gibdo's items let go of at its death past the signal: coop_enemy_zstuck.c)
    // (and a horse's or an animal's copy whose owner's AI deleted it, ENM_AN_LEFT: put away here, its cell still a copy
    // so its own AI does not run a frame before the delete; coop_animal.c coop_an_msg)
    if (atomic_load_explicit(&m->put_away, memory_order_relaxed) && !m->put_done) {
        m->put_done = 1;
        if (coop_actor_live(actor) && coop_rd_ptr(actor + 0x1a8)) {
            uint64_t x[31], sp = c->sp, pc = c->pc;
            memcpy(x, c->x, sizeof x);
            if (!m->rt && en_tombed(m->hash)) coop_guest_call(c, MOD_MAIN_BASE + COOP_PLACE_SET_DEAD, actor, 1, 0, 0);
            uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, actor, 0, 0, 0);
            memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
            rt_log("coop: an: left: the copy %llx is put away, its AI held off (the delete answered %llu)", (unsigned long long)actor, (unsigned long long)(r & 1));
        }
    }
}

// ---- A death whose owner's game left ------------------------------------------------------------------------------------
// The owner's game makes a death's drops at its commit (phase 6 to 7) and gives the copies the signal; a copy has the
// no-drop bit and waits at phase 3 for it. An owner gone before its commit did neither: the body lay for good and nothing
// dropped. The game that sees it gone takes the enemy with the rest (own_pass; of two, the lower number), gives the drops back unless
// its owner's last stated death had passed its commit (below: at the commit
// they are made fresh when none were reserved, facts/enemies.md 9.4), and, as no Die action ends here, the signal after
// ORPHAN_SIG_FRAMES. A copy whose own death had not begun is asked it as an enemy whose last life another game took.
#define ORPHAN_SIG_FRAMES 240
void en_orphan_take(En *e, int made) {   // (own_pass, after the take, before the actor's calc as this game's)
    EnCell *m = &en_map[e->cell];
    uint64_t dc = dc_of(e->actor);
    uint32_t w = 0;
    atomic_store(&m->orphan_made, (uint8_t)made), atomic_store(&m->orphan_frame, coop_sess_frame_no() | 1);
    if (dc && coop_rd(dc + 0x20, &w, 4) && !(w & 1)) e->life = EN_LIVE, atomic_store(&m->kill_req, 1);
    static int said;
    if (said++ < 60) rt_log("coop: en: death: the owner of %s %016llx/%u left in its death (here phase %u, word %x): this game ends it, %s", e->name, (unsigned long long)e->id.a, e->id.b, (w >> 1) & 7, w, made ? "its drops made there already" : "its drops with it");
}
// (the owner's pre-calc) 1: the signal given now, no Die action having ended in time
static void orphan_signal(uint64_t actor, EnCell *m, uint64_t dc) {
    uint32_t f = atomic_load_explicit(&m->orphan_frame, memory_order_relaxed), w = 0;
    if (!f || (int32_t)(coop_sess_frame_no() - f) < ORPHAN_SIG_FRAMES) return;
    if (!dc || !coop_rd(dc + 0x20, &w, 4) || !(w & 1) || (w & 0xe) < 6) return;   // (not at its third phase yet: waited for)
    atomic_store(&m->orphan_frame, 0);
    uint32_t to = (w & ~0xeu) | 8;
    if ((w & 0xe) == 6 && __atomic_compare_exchange_n((uint32_t *)(uintptr_t)(dc + 0x20), &w, to, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
        rt_log("coop: en: death: %llx, its owner gone in its death, is given the signal at phase 3", (unsigned long long)actor);
}

// ---- The actor's own thread ---------------------------------------------------------------------------------------------
void en_hit_leave(uint64_t actor, EnCell *m) {
    uint64_t dc = dc_of(actor);
    death_signal_due(actor, m, dc);
    uint32_t w = 0;
    uint16_t sw = 0;
    if (!dc || !m->dc_saved || !coop_rd(dc + 0x20, &w, 4) || !coop_rd(dc + 0x2c, &sw, 2)) { m->dc_saved = 0; return; }
    int orphan = atomic_load(&m->orphan_frame) != 0, made = orphan && atomic_load(&m->orphan_made);
    if (!(w & 1) || (orphan && !made && (w & 0xe) < 0xe)) {   // alive: it makes its drops and takes requests as before; dying: the owner's death made the drops, unless that game left before it
        sw = (uint16_t)((sw & ~0x81u) | m->dc_bits | (made ? 1u : 0u));   // (asked its death here after its owner's made its drops: none)
        if (w & 1) m->orphan_back = 1;
        memcpy((void *)(uintptr_t)(dc + 0x2c), &sw, 2);
    }
    m->dc_saved = 0, m->req_tries = 0;
}

// ---- A thrown part's death at its owner's place (survey-builder's beh-t2b-arm-bomb-far, 2026-11-25) -----------------
// A Talus's thrown arm asks its own death as it lands, and its death table puts it to sleep at once (the owner's records:
// state 6 with the death word in the same second). A sleeping actor has no calc, so a copy part asked its death is no
// longer put at its owner's place (en_copy_precalc's put runs in its pre-calc) and lies where it was put last. Its death
// was asked as its owner's DEATH message came, while the place it was shown at is its owner's of about 80 ms before (the
// copy's delay), so it stopped short by what its owner's arm flew in that time: Lower_Arm_L's copy in game A followed its
// owner frame by frame (each place the one asked a frame before) to 120110.583 and lay 2.8 m from it for the next 20 s,
// and the other arms 1.9 to 2.6 m (the checker's error p95 for each arm's copy). So the death of a copy that is a holder
// or reserve child (coop_enemy_rel.c), stated by DEATH alone, waits until its shown state carries its owner's death word
// (the owner's place at its death is then the one shown), for PART_DEATH_WAIT frames at most (its owner's states may
// stop coming). Other enemies keep the DEATH's word at once (above: a cause once committed is not taken again). Counted:
// held, asked by the shown state, asked at the cap.
#define PART_DEATH_WAIT 30
static _Atomic uint32_t n_pdw_held, n_pdw_shown, n_pdw_cap;
// (1 while its death waits; on the frame it stops waiting, the count and line of why)
static int part_death_held(uint64_t actor, EnCell *m, int shown) {
    uint32_t at = atomic_load_explicit(&m->part_dw_at, memory_order_relaxed), fr = coop_sess_frame_no();
    if (!at) {
        if (shown) return 0;
        uint64_t pa = 0;
        uint32_t pb = 0;
        if (!coop_enemy_rel_parent(actor, &pa, &pb)) return 0;
        atomic_store_explicit(&m->part_dw_at, fr ? fr : 1, memory_order_relaxed);
        atomic_fetch_add(&n_pdw_held, 1);
        return 1;
    }
    if (at == ~0u) return 0;   // (asked already: its next tries are not held again)
    if (!shown && fr - at < PART_DEATH_WAIT) return 1;
    atomic_store_explicit(&m->part_dw_at, ~0u, memory_order_relaxed);
    uint32_t n = shown ? atomic_fetch_add(&n_pdw_shown, 1) + 1 : atomic_fetch_add(&n_pdw_cap, 1) + 1;
    uint32_t all = atomic_load(&n_pdw_shown) + atomic_load(&n_pdw_cap);
    if (all <= 40 || !(all % 100))
        rt_log("coop: en: death: the copy part %llx's death asked %u frames after its owner's DEATH, %s (%u held so far: %u asked by the shown state, %u at the cap)", (unsigned long long)actor, fr - at,
               shown ? "as its shown state carries it" : "its shown state still without it", atomic_load(&n_pdw_held), shown ? n : atomic_load(&n_pdw_shown), shown ? atomic_load(&n_pdw_cap) : n);
    return 0;
}

// What the copy's own damage step of the frame before has for causes of its own, let go of before the calc takes it from the life: the
// "internal damage" at L+0x1218 (amount L+0x1230, kinds by bit L+0x122c, what it was L+0x1240), as the life update's own end clears it
// (main+0x440824: the record's virtual +0x20, then the two words; the update takes it and L+0x1a8 together, main+0x440380). Those causes it has, and why they are the owner's to count:
// - a fall (main+0x313e50, kind 4, 0x80 and 0x40000 of what it was): the owner's falls itself, or its action forbids the damage (L+0x1784
//   bit 0, which a copy's unrun nodes do not set);
// - a burn's start and ticks (2), a shock (0x400), a freeze (0x8000), of a condition (main+0x327968, kind 9): a copy has no condition but by
//   its owner's statement (coop_elem.c: its elements take no reaction of this world, its shock is written), and the owner's took its own
//   as it got it. What a blow or an arrow itself takes is another sum (L+0x1a8) and stays.
// Counted here it was lost life with no contact, and went to the owner as this player's hit; a burn's or a shock's within 0.25 s of a blow
// still did (below). [seen: build/sessions/20261129: a Horriblin's copy landing from the ceiling lost 10, eight times, its owner's none; a
// Blue Bokoblin's fell 21 m, its owner's 72 -> 20 by itself and the copy's 20 more, dead.]
// Left, the sum whole, when anything else is in it: lightning (0x10000, 0x20000: a strike another game shows does nothing there,
// coop_elem.c coop_elem_shown_strike, so this game's on its copy is the one that counts), drowning, tar, light, water: what the owner's has of them is
// not read.
static void own_cause_drop(Cpu *c, uint64_t actor, EnCell *m) {
    enum { KINDS = 1u << 4 | 1u << 9, WHAT = 2u | 0x80u | 0x400u | 0x8000u | 0x40000u };
    uint64_t l = coop_rd_ptr(coop_actor_comps(actor) + 0x2f8), vt = l ? coop_rd_ptr(l + 0x1218) : 0, fn = vt ? coop_rd_ptr(vt + 0x20) : 0;
    int32_t n = 0;
    uint32_t kinds = 0, what = 0;
    if (!fn || !coop_rd(l + 0x1230, &n, 4) || n <= 0 || !coop_rd(l + 0x122c, &kinds, 4) || !coop_rd(l + 0x1240, &what, 4)) return;
    int owners = kinds && !(kinds & ~(uint32_t)KINDS) && what && !(what & ~(uint32_t)WHAT);
    static _Atomic uint32_t nd[2];
    uint32_t q = atomic_fetch_add(&nd[owners], 1) + 1;
    int16_t ei = atomic_load(&m->en);
    if (q <= 60 || !(q & (q - 1)))
        rt_log("coop: en: hit: the copy of %s %016llx: %d life of its own world's causes (kinds %08x, %08x: a fall 80, a burn 2, a shock 400, a freeze 8000): %s (%u so far)", ei >= 0 ? en_tab[ei].name : "?",
               ei >= 0 ? (unsigned long long)en_tab[ei].id.a : 0ull, n, kinds, what, owners ? "not taken, its owner's game counts its own" : "left", q);
    if (!owners) return;
    uint64_t x[31], sp = c->sp, pc = c->pc;
    memcpy(x, c->x, sizeof x);
    coop_guest_call(c, fn, l + 0x1218, 0, 0, 0);
    memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
    uint32_t z = 0;
    memcpy((void *)(uintptr_t)(l + 0x122c), &z, 4), memcpy((void *)(uintptr_t)(l + 0x1230), &z, 4);
}
void en_hit_precalc(Cpu *c, uint64_t actor, EnCell *m, int off) {
    uint64_t dc = dc_of(actor);
    // (a copy freed at its owner's DEATH_END: it thinks again; a Gibdo's stuck items let go of in this same pre-calc,
    // before the death tick runs on to its delete, whose leave deleted them: build/zstuck-drop3)
    if (!off && death_signal_due(actor, m, dc)) { en_zstuck_end_hold(c, actor, m); }
    if (atomic_load_explicit(&m->flinch, memory_order_relaxed)) {   // a flinch not of this game's making: asked as the damage step asks
        // Not while the enemy lies in a full ragdoll (its ragdoll state [rag+0x20] 3): main+0x1bddcb0 takes a partial
        // request there too and turns the controller's follow back on, and the enemy was launched (10 m up in 0.1 s,
        // sliding at 30 to 66 m/s: four of four such pairs flew, no full or partial ragdoll alone did; research R28).
        uint64_t rag = coop_rd_ptr(coop_actor_comps(actor) + 0x3e8);
        int32_t rs = 0;
        atomic_store(&m->flinch, 0);
        if (rag && coop_rd(rag + 0x20, &rs, 4) && rs != 3) __atomic_fetch_or((uint8_t *)(uintptr_t)(rag + 0x149), 1, __ATOMIC_SEQ_CST);
    }
    if (off && atomic_exchange(&m->rag_end, 0)) {
        // This game's actor became a copy in its own full ragdoll (state 3) or its get-up (state 1, en_apply_owner). A
        // copy shows its owner's ragdoll as bones and has none of its own, and the game that took it over has none.
        // Only AI nodes end either (facts/enemies.md 8): the Recover module (main+0x187b88c) calls main+0x1bdf2b4, the
        // recovery start (state 1, the bodies keyframed, the controller reset, its follow target back to the character
        // controller), plays its get-up clip, and when that is done writes state 0 (main+0x1bdc9a0); its leave clears
        // the animation player's ragdoll flag (G+0x124 bit 5, set by the ragdoll module's enter). A copy runs no graph,
        // so it lay on in it (the second camp play, PLAN.md step 4a items 7 and 8). The same three steps are made here,
        // with no get-up clip between them: a copy plays its owner's commands, and its owner has no ragdoll. (State 1
        // alone, without the end, held 2 to 3 s on the copy in the step 4a run on 2db7642d: the ragdoll's own update,
        // main+0x1bdc9a8, takes 1 to 0 only once another component's flag and the first body's agree.) Recovery start
        // again in state 1 repeats what the Recover module did at its start. (research enemy/gaps R2 1.12 and 1.13,
        // R12 2; read in Ghidra 2026-11-18)
        uint64_t rag = coop_rd_ptr(coop_actor_comps(actor) + 0x3e8);
        int32_t rs = 0;
        if (rag && coop_rd(rag + 0x20, &rs, 4) && (rs == 3 || rs == 1)) {
            uint64_t x[31], sp = c->sp, pc = c->pc;
            memcpy(x, c->x, sizeof x);
            coop_guest_call(c, MOD_MAIN_BASE + FN_RAG_RECOVER, rag, 0, 0, 0);
            coop_guest_call(c, MOD_MAIN_BASE + FN_RAG_STATE, rag, 0, 0, 0);
            memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
            uint64_t g = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(coop_actor_comps(actor) + 0x40) + 0x18) + 0x18);
            uint8_t gf = 0;
            if (g && coop_rd(g + 0x124, &gf, 1) && (gf & 0x20)) __atomic_fetch_and((uint8_t *)(uintptr_t)(g + 0x124), (uint8_t)~0x20, __ATOMIC_SEQ_CST);
            int32_t now_rs = -1;
            coop_rd(rag + 0x20, &now_rs, 4);
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 60)
                rt_log("coop: en: rag: the copy %llx was in its own ragdoll (state %d) when it became one: its recovery started and ended (main+0x1bdf2b4, main+0x1bdc9a0), ragdoll state now %d, animation flag %s", (unsigned long long)actor, rs, now_rs, gf & 0x20 ? "cleared" : "was clear");
        }
    }
    if (!off) {
        orphan_signal(actor, m, dc);
        if (atomic_load_explicit(&m->kill_req, memory_order_relaxed) && dc) {   // the owner's enemy lost its last life to another game's hit
            uint32_t w = 0;
            if (coop_rd(dc + 0x20, &w, 4) && !(w & 1) && m->req_tries < 120) {
                uint64_t x[31], sp = c->sp, pc = c->pc;
                memcpy(x, c->x, sizeof x);
                uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + COOP_DEATH_COMPONENT, dc, 0x10, 1, 0);
                memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
                if (!m->req_tries++) rt_log("coop: en: death: asked of this game's %llx at 0 life (the request answered %llu)", (unsigned long long)actor, (unsigned long long)(r & 1));
            } else atomic_store(&m->kill_req, 0), m->req_tries = 0;
        }
        if (atomic_load_explicit(&m->put_away, memory_order_relaxed) && !m->put_done) {
            uint32_t w = 0;
            m->put_done = 1;
            // (not one that is dying by itself; the delete only of a ready actor with its lock object, as coop_ctn.c ctn_part_delete)
            if ((!dc || (coop_rd(dc + 0x20, &w, 4) && !(w & 1))) && coop_actor_live(actor) && coop_rd_ptr(actor + 0x1a8)) {
                uint64_t x[31], sp = c->sp, pc = c->pc;
                memcpy(x, c->x, sizeof x);
                // (the placement's dead call only for a tombed placement: an animal its owner's AI deleted otherwise,
                // ENM_AN_LEFT of a far form or one made at run time, coop_animal.c, is only deleted)
                if (!m->rt && en_tombed(m->hash)) coop_guest_call(c, MOD_MAIN_BASE + COOP_PLACE_SET_DEAD, actor, 1, 0, 0);
                uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, actor, 0, 0, 0);
                memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
                rt_log("coop: en: death: %llx stands at a placement whose enemy died in another game: put away (the delete answered %llu)", (unsigned long long)actor, (unsigned long long)(r & 1));
            }
        }
        return;
    }
    // A copy: its life is its owner's.
    own_cause_drop(c, actor, m);
    // What the copy lost since its life was last written is this game's hits: the game takes a hit's damage from the
    // life in the calc after the damage step that found it (two-game run: the life did not change inside the step).
    int32_t hp = m->show_hp, cur = en_hp_of(actor);
    if (m->hp_written > 0 && cur >= 0 && cur < m->hp_written) {
        // Not life of this game's player's when the copy burned, froze or was charged as its owner's (the element sync
        // gives a copy its owner's element state) and no blow of this player's on it came in the 2 s before: the game's own
        // element tick took it, while the owner's enemy, burning too, takes the same in its own game. In the
        // thirteenth survey's Bokoblin run B owned a Moriblin_Junior that burned, its life 62, 52, 42, 32, 22, 12 at 10
        // a tick, and A's copy, burning by B's statement, took the same ticks of its own; held at its own lower life for
        // 1.5 s after each as if this player had struck it, it read 10 below its owner at each tick, check.py's "life"
        // (A 42 B 52) [read: both records and logs]. Such a loss is neither counted nor held: the copy's life is its
        // owner's again in this same frame, by the write below. (A tick alone is let go of
        // before it, own_cause_drop above; this is for one that came with another cause.)
        // (for a hot copy only a contact kept on this copy is this player's: this Link's blow on anything, which counts
        // for an enemy's part such as a weak point, is near every burn tick in a fight)
        uint64_t now = en_now(), kn = coop_contact_kept_ns(actor);
        // (or, now that a burn's ticks are dropped above, a blow of this Link on anything just before: its blow on the ore of a
        // Talus that burns is a contact on no copy, and what it took was put back and told to nobody)
        uint64_t lb = coop_contact_link_blow_ns();
        // (a hot copy's loss is this player's only in the calcs just after a contact kept on it: a blow's damage comes in
        // the calc after the step that found it, 0.04 to 0.05 s after its contact in the survey's gate batch 1, while
        // the element's tick comes on its own beat. Within the 2 s window of any contact, a burning Bokoblin_Dark's own
        // ticks were held as this player's, its copy 3 below its owner for 5 s (A 699 B 696) as blows renewed it)
        int hot = coop_elem_hot_recently(actor);
        int mine = (kn && now >= kn && now - kn < (hot ? SEC / 4 : 2 * SEC)) || (hot && lb && now >= lb && now - lb < SEC / 4);
        if (!mine && hot) {
            static _Atomic int said_own;
            int16_t ei = atomic_load(&m->en);
            if (atomic_fetch_add(&said_own, 1) < 60)
                rt_log("coop: en: hit: the copy of %s %016llx lost %d life burning, frozen or charged as its owner's, with no blow of this player's: its own world's tick, put back to its owner's %d",
                       ei >= 0 ? en_tab[ei].name : "?", ei >= 0 ? (unsigned long long)en_tab[ei].id.a : 0ull, m->hp_written - cur, hp);
        } else {
            atomic_fetch_add(&m->hit_dmg, m->hp_written - cur);
            m->hit_hp = cur, m->hit_ns = now;
        }
    }
    if (en_now() - m->hit_ns < 3 * SEC / 2 && m->hit_hp < hp) hp = m->hit_hp;
    if (hp >= 0) hp_write(actor, hp), m->hp_written = hp;
    if (!dc) return;
    uint32_t w = 0, want = m->show_dstate;
    uint16_t sw = 0;
    if (!coop_rd(dc + 0x20, &w, 4) || !coop_rd(dc + 0x2c, &sw, 2)) return;
    if (!m->dc_saved) m->dc_saved = 1, m->dc_bits = (uint8_t)(sw & 0x81);
    if ((!(w & 1) || m->orphan_back) && (sw & 0x81) != 0x81) sw |= 0x81, memcpy((void *)(uintptr_t)(dc + 0x2c), &sw, 2);   // no drops, no request but this file's
    // (a copy its owner said woke for its next use is asked no death on a state shown a frame or two late, which can
    // still read the death its owner's actor had before its wake; only a new DEATH asks it: en_reserve_woke)
    m->orphan_back = 0;
    int dying = atomic_load_explicit(&m->dying, memory_order_relaxed) || ((want & 1) && !atomic_load_explicit(&m->woke, memory_order_relaxed));
    // (a holder or reserve child's death stated by DEATH alone waits for its shown state: part_death_held above)
    if (dying && !(w & 1) && part_death_held(actor, m, (want & 1) != 0)) dying = 0;
    else if (!dying && atomic_load_explicit(&m->part_dw_at, memory_order_relaxed)) atomic_store_explicit(&m->part_dw_at, 0, memory_order_relaxed);
    if (dying && !(w & 1) && m->req_tries < 60) {
        // The causes: from the owner's stated state shown now when its word is valid; else from the word its DEATH
        // message carried (a copy shows its owner's states about 70 ms late, so it often asks its death before any
        // shown state has the word, and a cause once committed is not taken again: facts/enemies.md 9.1); else, with
        // neither, LifeDepleted with second cause 1. Without the DEATH word a copy took second cause 1 where its owner
        // had 4 (step 3's third gate run, research R34 5c).
        uint32_t dw = atomic_load_explicit(&m->death_word, memory_order_relaxed), src = want & 1 ? want : dw & 1 ? dw : 0;
        uint32_t cause = src ? (src >> 4) & 0x1f : 0x10, second = src ? (src >> 9) & 0x1f : 1, flag = src ? !((src >> 15) & 1) : 0;
        uint16_t open = (uint16_t)(sw & ~0x80u);
        uint64_t x[31], sp = c->sp, pc = c->pc;
        memcpy(x, c->x, sizeof x);
        memcpy((void *)(uintptr_t)(dc + 0x2c), &open, 2);
        uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + COOP_DEATH_COMPONENT, dc, cause, second, flag);
        memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
        if (coop_rd(dc + 0x2c, &sw, 2)) sw |= 0x81, memcpy((void *)(uintptr_t)(dc + 0x2c), &sw, 2);
        if (!m->req_tries++ || (r & 1)) rt_log("coop: en: death: asked of the copy %llx (cause %u, second %u, flag %u, from %s): the request answered %llu", (unsigned long long)actor, cause, second, flag,
                                               want & 1 ? "its owner's stated state" : dw & 1 ? "its owner's DEATH message" : "no word of its owner's yet", (unsigned long long)(r & 1));
        coop_rd(dc + 0x20, &w, 4);
    }
    // The signal the action graph gives when the Die action has run: the owner's death has passed its third phase.
    if ((w & 1) && (w & 0xe) == 6 && (want & 1) && ((want >> 1) & 7) >= 4) {
        uint32_t to = (w & ~0xeu) | 8;
        if (__atomic_compare_exchange_n((uint32_t *)(uintptr_t)(dc + 0x20), &w, to, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
            rt_log("coop: en: death: the copy %llx is given the signal (its owner's death is in phase %u)", (unsigned long long)actor, (want >> 1) & 7);
    }
}

// ---- Phase 0 --------------------------------------------------------------------------------------------------------------
// A holder or reserve child that this game runs, its death begun (EN_DYING): its actor does not go. Its death table
// puts it to sleep (a Talus's thrown arm, research enemy/moves Talus-arms.md 5), and its parent wakes the same actor for
// its next use (the arm's next throw: its prepare, Talus-arms.md 2), when the game clears its death word. Awake again
// (actor state 2 to 5, so not asleep) with no death word, it lives on: its entry is live again here, and the other
// games are told (DEATH_END with woke), whose entries and copies are live again too. Its "dying" was kept for the rest
// of the survey's talus-throw run before: its copy, woken by the replayed prepare (coop_enemy_shot.c), was asked its
// death again in the same second and slept while its owner's arm was thrown (PLAN.md "The survey's forced moves").
int en_reserve_woke(En *e) {
    uint64_t pa = 0, dc = 0;
    uint32_t pb = 0, w = 0;
    int32_t ast = 0;
    if (e->life != EN_DYING || e->cell < 0 || !e->actor || !coop_actor_is(e->actor, e->gen) || !coop_enemy_rel_parent(e->actor, &pa, &pb)) return 0;
    if (!(dc = dc_of(e->actor)) || !coop_rd(dc + 0x20, &w, 4) || (w & 1) || !coop_rd(e->actor + COOP_ACTOR_STATE, &ast, 4) || ast < 2 || ast > 5) return 0;
    EnCell *m = &en_map[e->cell];
    e->life = EN_LIVE, e->death_word = 0;
    atomic_store(&m->dying, 0), atomic_store(&m->death_word, 0), atomic_store(&m->kill_req, 0), atomic_store(&m->part_dw_at, 0), m->req_tries = 0;
    MDeath d;
    memset(&d, 0, sizeof d);
    d.id = e->id, d.end = 1, d.woke = 1;
    en_send_all(ENM_DEATH_END, &d, sizeof d);
    en_log_own(e, "lives again", "a holder or reserve child woken for its next use: its death ended in its sleep");
    return 1;
}

// A prepare in this game of a Shooter record whose child is a copy here (coop_enemy_shot.c: its parent's copy replaying
// its owner's prepare, or its parent run here waking a child another game still runs): the parent uses that child
// again, so it is asked no death from now until a new DEATH comes. Its entry may still be "dying" until its owner's
// word that it woke (en_reserve_woke) arrives, and the replayed prepare comes as early as 50 ms after its owner's: in
// the survey's talus-throw run the copy's arm, woken so, was asked its death again within the second. (A child's
// DEATH always comes before the prepare of its next use: one stream from its owner, and seconds apart.)
void en_reserve_prepared(uint64_t child) {
    EnCell *m = child ? en_cell_of(child) : NULL;
    if (!m || atomic_load(&m->state) != EM_COPY || atomic_load(&m->woke)) return;
    atomic_store(&m->woke, 1), atomic_store(&m->dying, 0), atomic_store(&m->part_dw_at, 0), m->req_tries = 0;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: death: the copy %llx is prepared for its next use here: no death asked of it until its owner's next DEATH", (unsigned long long)child);
}

void en_dead(En *e, const char *why) {
    MDeath d;
    memset(&d, 0, sizeof d);
    d.id = e->id, d.end = 1;
    en_send_all(ENM_DEATH_END, &d, sizeof d);
    en_log_own(e, "dead", why);
    en_entry_free(e);
}

typedef struct { Enid id; uint32_t cls, attack_id; } MOutcome;   // how a copy's blow on a game's own Link ended (B.15)

// ---- Blows whole (the tester's rule, 2026-11-20: send what happened) -------------------------------------------------------
// A blow of this game's player on a copy reached the owner as the life the copy lost (MHit), so the owner's damage
// calculator never saw it: no weak point (the Hinox's eye, the Lynel's and Lizalfos's head), no critical, no stealth, and
// no reaction chosen by the blow's type and intensity (research enemy/moves/INDEX.md C2) [read]. A weak point is
// decided by the struck enemy itself: main+0x1cd263c masks the blow's attribute bits 11 to 13 and main+0x1cd0514 sets
// bit 11 again from the hit's place and direction (+0x40, +0x4c) against the bones of the enemy's head-shot list,
// main+0x1cd20f0 then multiplying the damage (research enemy/gaps/R41) [read]. So the blow itself goes: this Link's
// contact kept on a copy (coop_contact.c contacts_filter) is sent whole with the copy's pose (ENM_BLOW), and the owner
// adds it to its own enemy's hit list in its next hit update (main+0x300a30, after the contact filter), where its own
// calculator and reaction selector take it as one of its own (research enemy/gaps/R40) [read for the fields and the
// game's own add and release; the recipe as a whole is a guess]:
// - kept as sent: +0x08..+0x0a (the kinds; +0x0a 1 a damage entry), +0x0c, +0x90..+0x93 (type, intensity, the
//   knock-back rule and class), +0x96..+0xaf (rates, power, +0xa8, +0xac), the table at +0xbc (0xe8 bytes), the attack's
//   priority +0x3c, the attribute bits +0x1b0, the attack hash +0x1b8;
// - moved into the owner's enemy's frame: the hit's place +0x40 and its direction +0x4c (from the copy's pose at the
//   blow to the owner's enemy's now), so its head-shot test finds the same bone [guess: +0x40 a place, +0x4c a
//   direction, as the head-shot test reads them];
// - made here: both handles +0x60 and +0x78 name the striker's stand-in, by the game's link assign main+0x1b0614, with
//   +0x94 bit 0 (the attacker is +0x78); the body +0x58 is the owner's enemy's main body (the old whole-contact route,
//   removed in 6284b032 because the struck enemy flew into the sky, pointed it at the striker's heap offset from its
//   own main body: R40's first suspect); the id +0x38 one no native entry has (0x40000000 | the blow's number); the
//   guard class +0x0b 0; the contact copies +0x18, +0x28 zero; the stealth id +0x1a4 the enemy's +0x3f0 for a stealth
//   blow (bit 13), else 0; +0xb0 the stand-in's place.
// Added only in a free slot, and a damage entry not behind a native damage entry of the same frame (only the first
// counts, main+0x314b68: it waits a frame); left for the frame as a native entry is, and released (main+0x1a550d4) in
// the next hit update if the game did not clear it. The blow's life is then not sent as a number. The striker's line
// "this player's blow on the copy of X (blow K): ... sent whole" and the owner's "player N's blow K added to X's hits"
// and "player N's blow K took M life from X" are the hit ledger's (tools/coop/check.py). Not covered: the Talus's ore,
// an actor of its own the enemy sync does not list, whose hits
// the Talus's damage step pulls in (R41): its blow is kept as before.
typedef struct { Enid id; uint32_t epoch, serial; float pose[7]; int32_t wp; float wo[3], wd[3], wlen; uint8_t e[0x1c0]; } MBlow;   // wp: the weak point the copy's game found (-1 none), wo, wd the hit's place from its hit centre and its direction in the copy's root frame, wlen the direction's length
static PlatMutex blow_lk = PLAT_MUTEX_INIT;
static MBlow blow_q[8];
static uint64_t blow_q_dc[8];   // (the copy's Life whose hit update kept the blow: its weak-point verdict is made there, en_blow_verdict)
static int blow_q_wd[8];        // (made)
static _Atomic int blow_qn;   // (written under blow_lk)
static uint32_t blow_serial;
void coop_blow_out(uint64_t copy, uint64_t entry) {   // (a hit update's thread)
    EnCell *m = en_cell_of(copy);
    int16_t ei = m ? atomic_load(&m->en) : (int16_t)-1;
    if (!m || ei < 0 || !en_tab[ei].used || atomic_load(&m->state) != EM_COPY) return;
    uint8_t kind = 0xff;
    if (!coop_rd(entry + 0x0a, &kind, 1) || kind == 0xff) return;
    plat_mutex_lock(&blow_lk);
    if (blow_qn < 8) {
        MBlow *b = &blow_q[blow_qn++];
        memset(b, 0, sizeof *b);
        if (++blow_serial > 0xffffffu) blow_serial = 1;   // (24 bits: the number rides in MHit's pad above the pass-on count)
        b->id = en_tab[ei].id, b->epoch = en_tab[ei].epoch, b->serial = blow_serial, b->wp = -1;
        en_pose_of(copy, b->pose);
        coop_rd(entry, b->e, sizeof b->e);
        {   // (the struck leg of a Marbled Gohma, 1 + its number, in the entry's body pointer, which means nothing in another game)
            uint64_t bd = 0;
            memcpy(&bd, b->e + 0x58, 8);
            uint64_t leg = strncmp(en_tab[ei].name, "Enemy_DungeonBoss_Goron", 23) ? 0 : (uint64_t)(coop_gohma_leg(copy, bd) + 1);
            memcpy(b->e + 0x58, &leg, 8);
            if (leg) rt_log("coop: en: legs: this player's blow %u is on the copy's leg body %llu", b->serial, (unsigned long long)leg - 1);
        }
        blow_q_dc[blow_qn - 1] = coop_rd_ptr(coop_actor_comps(copy) + 0x2f8), blow_q_wd[blow_qn - 1] = 0;
        atomic_store(&m->blow_ns, en_now()), atomic_store(&m->blow_serial, b->serial & 0xffffffu);
    }
    plat_mutex_unlock(&blow_lk);
}
static void blow_flush(void) {   // (phase 0)
    MBlow q[8];
    int n;
    plat_mutex_lock(&blow_lk);
    n = blow_qn, memcpy(q, blow_q, sizeof q), blow_qn = 0;
    plat_mutex_unlock(&blow_lk);
    // (a blow whose verdict was not made, its hit update having gone on without the call, goes as none: the owner adds it as before)
    for (int k = 0; k < n; k++) {
        En *e = NULL;
        for (int i = 0; i < EN_N && !e; i++) if (en_tab[i].used && enid_eq(en_tab[i].id, q[k].id)) e = &en_tab[i];
        if (!e || e->epoch != q[k].epoch) continue;
        en_send(en_peer_id(e->owner), ENM_BLOW, &q[k], sizeof q[k]);
        uint32_t attr = 0;
        memcpy(&attr, q[k].e + 0x1b0, 4);
        rt_log("coop: en: hit: this player's blow on the copy of %s %016llx (blow %u): type %u, intensity %u, attributes %08x, weak point %d here: sent whole to player %d", e->name,
               (unsigned long long)e->id.a, q[k].serial, q[k].e[0x90], q[k].e[0x91], attr, (int)q[k].wp, en_peer_id(e->owner));
    }
}
// (an owner's: the blows waiting for their enemy's hit update, those added and not yet cleared, and the life they took)
static struct { int used, from; uint32_t serial; int32_t dmg; Enid id; uint64_t dc, at_ns; float pose[7]; int32_t wp; float wo[3], wd[3], wlen; uint8_t e[0x1c0]; } blow_in[8];
static struct { int from; uint32_t serial; } blow_done[32];   // (blows added, the latest 32)
static uint32_t blow_done_w;
static struct { int from; uint32_t serial; int32_t dmg; Enid id; } blow_fall[8];   // (dropped blows whose number came: taken in phase 0)
static int blow_fall_n;
static _Atomic int blow_waiting;
// What became of player from's blow serial: 1 added, 2 still waiting (its number dmg kept for a drop), 0 neither
static int blow_state(int from, uint32_t serial, int32_t dmg) {
    int st = 0;
    plat_mutex_lock(&blow_lk);
    for (int k = 0; k < 32 && !st; k++) if (blow_done[k].from == from && blow_done[k].serial == serial) st = 1;
    for (int k = 0; k < 8 && !st; k++) if (blow_in[k].used && blow_in[k].from == from && blow_in[k].serial == serial) blow_in[k].dmg = dmg, st = 2;
    plat_mutex_unlock(&blow_lk);
    return st;
}
static struct { uint64_t dc, actor; int slot, from; uint32_t id, serial, frame; int32_t hp; float at[3]; } blow_added[8];
// ---- A hand-over's life ------------------------------------------------------------------------------------------------
// Every hit's life is taken once, by whichever game runs the enemy, across a change of owner. The Hinox repro on 3727cb42
// (one pair alone): player 2's blow 12 (20 life) waited in game A's hit list while A's world stood, A offered the enemy,
// B claimed it, and the blow, dropped a second later, was "taken as a number" on what was now A's copy, that is, not at
// all; B's own life kept the 20 only because B's copy, which had lost it itself, held its own lower life for its 1.5 s
// (en_hit_precalc hit_hp) when B claimed [seen]. So:
// - An offer waits for a blow waiting here (en_blow_owed), as it waits for a hit waiting (pend_dmg, research R34 5b):
//   added by this game's own calculator, its flinch and knock-back play here. A blow not added in 1 s is dropped and
//   taken as its number, by this game while it still runs the enemy.
// - When this game gives the enemy up all the same (a load, a claim without an offer), what it still owes the enemy goes
//   to the game that takes it, as numbers naming their striker (MHit by): a hit waiting, a blow waiting with its number,
//   a dropped blow's number (en_hit_hand_over); a number that comes later is passed on as before (en_hit_msg ENM_HIT).
//   A blow passed on so is taken as its number: its flinch and knock-back are not made.
// - The game that takes it over starts from the life this game had when it gave it up (MHit last), less what it has lost
//   since its claim: its copy's own life was its owner's stated one, a few frames old, or, for 1.5 s after a blow of its
//   own player's, its own lower one, whose number may still come passed on and be taken twice (en_hit_take_life).
// [read: the hit and ownership paths; guess: that nothing else writes the life in the frames between the claim and the
// write]
static void hit_pass(En *e, int by, uint32_t blow, int32_t dmg, const char *why) {
    MHit f = { e->id, e->epoch, 0, dmg, (blow & 0xffffffu) << 8 | 1u, by, -1 };
    en_send(en_peer_id(e->owner), ENM_HIT, &f, sizeof f);
    char bl[24] = "";
    if (blow) snprintf(bl, sizeof bl, " of blow %u", blow);
    rt_log("coop: en: hit: player %d's %d life%s on %s %016llx passed on to player %d, which runs it now (%s)", by, dmg, bl, e->name,
           (unsigned long long)e->id.a, en_peer_id(e->owner), why);
}
// 1: a blow sent whole waits here for that enemy's hit update, or was added and its life is not yet taken (its calc
// takes it after the hit update that added it: blow_life looks 3 frames on)
static _Atomic int any;   // (blows added and not yet cleared: coop_blow_add)
int en_blow_owed(Enid id, uint64_t actor) {
    int r = 0;
    if (!atomic_load_explicit(&blow_waiting, memory_order_relaxed) && !atomic_load_explicit(&any, memory_order_relaxed)) return 0;
    plat_mutex_lock(&blow_lk);
    for (int k = 0; k < 8 && !r; k++) r = blow_in[k].used && enid_eq(blow_in[k].id, id);
    for (int k = 0; k < 8 && !r && actor; k++) r = blow_added[k].dc && blow_added[k].hp >= 0 && blow_added[k].actor == actor;
    plat_mutex_unlock(&blow_lk);
    return r;
}
// Test (TOTK_COOP_EN_TEST_BLOW_WAIT=<ms>[,nohold]): see coop_blow_add; nohold: the offers do not wait for a blow (so a
// hand-over passes it on: en_hit_hand_over)
int en_blow_hold_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = cfg_get("TOTK_COOP_EN_TEST_BLOW_WAIT"); v = !(e && strstr(e, "nohold")); }
    return v;
}
// (this game gave e up: e->owner is the game that took it) what it owed the enemy goes there, and its life then
void en_hit_hand_over(En *e) {
    if (!e->owner || e->life != EN_LIVE) return;
    struct { int from; uint32_t serial; int32_t dmg; } owed[16];
    int n = 0, unnumbered = 0;
    plat_mutex_lock(&blow_lk);
    for (int k = 0; k < 8; k++) {
        if (!blow_in[k].used || !enid_eq(blow_in[k].id, e->id)) continue;
        if (blow_in[k].dmg && n < 16) owed[n].from = blow_in[k].from, owed[n].serial = blow_in[k].serial, owed[n++].dmg = blow_in[k].dmg;
        else unnumbered++;   // (its number, when it comes, finds the enemy another game's and is passed on)
        blow_in[k].used = 0, atomic_fetch_sub(&blow_waiting, 1);
    }
    for (int k = 0; k < blow_fall_n; k++) {
        if (!enid_eq(blow_fall[k].id, e->id)) continue;
        if (n < 16) owed[n].from = blow_fall[k].from, owed[n].serial = blow_fall[k].serial, owed[n++].dmg = blow_fall[k].dmg;
        blow_fall[k--] = blow_fall[--blow_fall_n];
    }
    plat_mutex_unlock(&blow_lk);
    for (int k = 0; k < n; k++) hit_pass(e, owed[k].from, owed[k].serial, owed[k].dmg, "its blow waited here when this game gave it up");
    if (e->pend_dmg > 0) {
        hit_pass(e, e->hit_by, 0, e->pend_dmg, "its hit waited here when this game gave it up");
        e->pend_dmg = 0;
    }
    // (its actor's life, read only while bound and alive: in a load the pointer may be stale; else the life as last read
    // in the ownership pass)
    int32_t hp = e->cell >= 0 && coop_actor_is(e->actor, e->gen) ? en_hp_of(e->actor) : -1;
    if (hp <= 0) hp = e->hp;
    if (hp <= 0 || hp > 1000000) {
        rt_log("coop: en: hit: %s %016llx given up with no life read here: none sent", e->name, (unsigned long long)e->id.a);
        return;
    }
    MHit l = { e->id, e->epoch, 0, 0, 0, 0, hp };
    en_send(en_peer_id(e->owner), ENM_HIT, &l, sizeof l);
    rt_log("coop: en: hit: %s %016llx given up at %d life to player %d%s", e->name, (unsigned long long)e->id.a, hp, en_peer_id(e->owner),
           unnumbered ? " (a blow waited here with its number still to come: passed on when it comes)" : "");
}
// An owner change of e (coop_enemy.c en_apply_owner), after the cell's new state is stored: every hit's life is taken
// once across it ("A hand-over's life"). was: its owner before; owner: its owner now.
void en_hit_owner_changed(En *e, uint64_t was, uint64_t owner) {
    uint64_t me = coop_ctr_me();
    if (owner == me && was && was != me) e->take_wait = 1, e->take_from = en_peer_id(was), e->take_ns = en_now(), e->take_c0 = e->cell >= 0 && coop_actor_is(e->actor, e->gen) ? en_hp_of(e->actor) : -1;
    else e->take_wait = 0;
    if (was == me && owner != me) en_hit_hand_over(e);
    if (was == me && owner != me && e->cell >= 0) {   // (a hit that came between the offer and the claim: a flinch left on the copy, research R34 5b)
        uint64_t rag = coop_rd_ptr(coop_actor_comps(e->actor) + 0x3e8);
        int32_t rs = 0;
        uint8_t rq = 0;
        if (rag) coop_rd(rag + 0x20, &rs, 4), coop_rd(rag + 0x149, &rq, 1);
        static int said;
        if (said++ < 200) rt_log("coop: en: own: %016llx/%u became a copy with a hit of %d waiting, a flinch asked %d, requested of the ragdoll %d, ragdoll state %d", (unsigned long long)e->id.a, e->id.b, e->pend_dmg, (int)atomic_load(&en_map[e->cell].flinch), rq & 1, rs);
        // (in its own full ragdoll or its get-up: ended in its pre-calc, coop_enemy_hit.c en_hit_precalc. A copy runs
        // no AI, and only AI nodes end either: it lay on while the game that took it had none, PLAN.md step 4a items 7
        // and 8. A partial one, state 2, the ragdoll's own update ends.)
        if (rs == 3 || rs == 1) atomic_store(&en_map[e->cell].rag_end, 1);
    }
}
// (blow_lk held) a blow not added in 1 s: dropped, its number (come or to come) taken instead
static void blow_drop_locked(int k, const char *why) {
    rt_log("coop: en: hit: player %d's blow %u dropped: %s%s", blow_in[k].from, blow_in[k].serial, why, blow_in[k].dmg ? "; its life is taken as a number" : "");
    if (blow_in[k].dmg && blow_fall_n < 8)
        blow_fall[blow_fall_n].from = blow_in[k].from, blow_fall[blow_fall_n].serial = blow_in[k].serial, blow_fall[blow_fall_n].dmg = blow_in[k].dmg, blow_fall[blow_fall_n++].id = blow_in[k].id;
    blow_in[k].used = 0, atomic_fetch_sub(&blow_waiting, 1);
}
// (phase 0, an enemy this game took over) its life: the old owner's at the hand-over, less what it lost here since
static void en_hit_take_life(En *e) {
    if (!e->take_wait || !e->actor) return;
    uint64_t now = en_now();
    int32_t cur = en_hp_of(e->actor);
    if (e->take_wait == 1) {
        if (now - e->take_ns > 2 * SEC) {
            rt_log("coop: en: hit: %s %016llx: no life from its old owner in 2 s after the take-over: its own %d kept", e->name, (unsigned long long)e->id.a, cur);
            e->take_wait = 0;
        }
        return;
    }
    e->take_wait = 0;
    if (cur <= 0 || e->take_c0 <= 0) return;   // (dead here already, or no life read at the claim)
    int32_t lost = e->take_c0 - cur;
    if (lost < 0) lost = 0;   // (a life above the claim's, an actor bound again: nothing lost)
    int32_t to = e->take_last - lost;
    if (to < 0) to = 0;
    rt_log("coop: en: hit: %s %016llx taken over: its life %d -> %d (its old owner's %d at the hand-over, less %d lost here since; its own at the claim %d)",
           e->name, (unsigned long long)e->id.a, cur, to, e->take_last, lost, e->take_c0);
    if (to == cur) return;
    hp_write(e->actor, to);
    if (!to && e->cell >= 0) atomic_store(&en_map[e->cell].kill_req, 1);
}
static void blow_take(const MBlow *b, int from) {   // (the net tick)
    for (int j = 0; j < 7; j++)   // (a pose that is none: README rule 7)
        if (!isfinite(b->pose[j]) || fabsf(b->pose[j]) > 1e5f) { { static _Atomic uint32_t n_bad; uint32_t k_ = atomic_fetch_add(&n_bad, 1) + 1; if (k_ <= 10 || !(k_ % 100)) rt_log("coop: en: hit: player %d's blow with a pose that is none is not taken (%u so far)", from, k_); } return; }
    En *e = NULL;
    for (int i = 0; i < EN_N && !e; i++) if (en_tab[i].used && enid_eq(en_tab[i].id, b->id)) e = &en_tab[i];
    uint64_t me = coop_ctr_me();
    if (!e || e->owner != me || e->epoch != b->epoch || e->cell < 0 || e->life != EN_LIVE) {
        static int said;
        if (said++ < 20) rt_log("coop: en: hit: player %d's blow %u: not run here, not added", from, b->serial);
        return;
    }
    uint64_t dc = coop_rd_ptr(coop_actor_comps(e->actor) + 0x2f8);
    plat_mutex_lock(&blow_lk);
    int k = 0;
    for (; k < 8 && blow_in[k].used; k++) {}
    if (k < 8) {
        blow_in[k].used = 1, blow_in[k].from = from, blow_in[k].serial = b->serial, blow_in[k].dc = dc, blow_in[k].at_ns = en_now(), blow_in[k].dmg = 0, blow_in[k].id = b->id;
        atomic_fetch_add(&blow_waiting, 1);
        memcpy(blow_in[k].pose, b->pose, sizeof b->pose), memcpy(blow_in[k].e, b->e, sizeof b->e);
        blow_in[k].wp = b->wp, memcpy(blow_in[k].wo, b->wo, 12), memcpy(blow_in[k].wd, b->wd, 12), blow_in[k].wlen = b->wlen;
    }
    plat_mutex_unlock(&blow_lk);
    if (k == 8) rt_log("coop: en: hit: player %d's blow %u on %s dropped: 8 wait already", from, b->serial, e->name);
}
// v from the frame of pose a to the frame of pose b: a place (with the translation) or a direction
static void reframe(const float a[7], const float b[7], float v[3], int place) {
    float ra[9], rb[9], d[3], l[3];
    coop_rot_of_quat(a + 3, ra), coop_rot_of_quat(b + 3, rb);
    for (int k = 0; k < 3; k++) d[k] = v[k] - (place ? a[k] : 0);
    for (int k = 0; k < 3; k++) l[k] = ra[0 + k] * d[0] + ra[3 + k] * d[1] + ra[6 + k] * d[2];   // R_a^T d
    for (int k = 0; k < 3; k++) v[k] = rb[3 * k] * l[0] + rb[3 * k + 1] * l[1] + rb[3 * k + 2] * l[2] + (place ? b[k] : 0);
}
// ---- Weak points (research enemy/gaps/R44-weak-point-keying.md) [read there unless marked] -----------------------------
// A blow's weak point is the struck enemy's own verdict, by geometry: main+0x1cd0514(EDC = Life+0x190, [Life+0x1940], q,
// &i) takes the query q made from the entry's place (+0x40) and direction (+0x4c) and, for each entry i of the enemy's
// head-shot list not masked by Life+0x114a, the bone's current matrix: a hit when the place is within the check radius of
// the check centre C and the ray from the place along the direction passes within the hit radius of the hit centre H
// (main+0x1ccfc90(EDC, entry_i, &C, &H, &F, 0, i)). Moved by the actor's root alone, a copy's eye hit missed the owner's
// eye, whose place comes from its skeleton: in the Hinox play the copy's game took 28 for an arrow in the eye and the
// owner, adding the blow, 14 (seven of nine arrows) [seen]. So the copy's game asks the game's test of its own blow
// (en_blow_verdict, in its hit update) and sends the weak point it found with the hit's place from that point's hit
// centre and its direction, in the copy's root frame; the owner puts the place at its own bone's hit centre plus that
// offset, asks the same test, and, when it still misses and the owner's mask leaves that weak point on, puts the place on
// the hit centre itself (the ray then starts there: always within). A weak point the owner's AI masked (the Hinox's guard
// arm over the eye, its stun: OneShotDamageCalculatorSetDisableCalcHeadShot writes 0xff to Life+0x114a) stays the
// owner's "no": that is its verdict, and the copy is given the owner's mask (en_hsm_copy) so its own verdict, and its
// shown life, agree. [guess: that the test's calls have no side effects beyond q and i (main+0x1cd0b14's option lookup is
// not opened); that nothing moves the bones between the hit update's entry and the test.]
#define WP_TEST 0x1cd0514
#define WP_CENTRES 0x1ccfc90
#define WP_LIST_OF 0x1979130
#define WP_LIST 0x1ccef90
#define WP_ENTRY 0x80192c
#define WP_COUNT 0x21e70c
// The game's own test of a place and a direction (len its length) on Life L: the weak point's index, -1 none.
static int wp_test(Cpu *c, uint64_t L, const float p[3], const float d[3], float len, uint32_t attr, uint32_t hash) {
    static __thread _Alignas(16) uint8_t q[0x30];
    static __thread int32_t idx;
    uint64_t p2 = coop_rd_ptr(L + 0x1940);
    if (!p2 || !(len >= 0.01f)) return -1;
    int one = 1;
    float zero = 0;
    memset(q, 0, sizeof q);
    memcpy(q, &one, 4), memcpy(q + 4, p, 12), memcpy(q + 0x10, d, 12), memcpy(q + 0x1c, &len, 4), memcpy(q + 0x20, &zero, 4);
    q[0x24] = 1, q[0x25] = (uint8_t)(attr >> 11 & 1), q[0x26] = hash == 0x7c43789cu;
    idx = -1;
    uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + WP_TEST, L + 0x190, p2, (uint64_t)(uintptr_t)q, (uint64_t)(uintptr_t)&idx);
    return (r & 1) && idx >= 0 && idx < 64 ? idx : -1;
}
// Weak point i's check and hit centres on Life L, now.
static int wp_centres(Cpu *c, uint64_t L, int i, float C[3], float H[3]) {
    static __thread _Alignas(16) float cc[4], hh[4], ff[4];
    uint64_t p2 = coop_rd_ptr(L + 0x1940);
    if (!p2) return 0;
    uint64_t lst = coop_guest_call(c, MOD_MAIN_BASE + WP_LIST, coop_guest_call(c, MOD_MAIN_BASE + WP_LIST_OF, p2, 0, 0, 0), 0, 0, 0);
    int32_t cnt = lst ? (int32_t)coop_guest_call(c, MOD_MAIN_BASE + WP_COUNT, lst, 0, 0, 0) : 0;   // (the list's count, as the test reads it)
    if (i < 0 || i >= cnt) return 0;   // (another game's index: within this enemy's own list)
    uint64_t ent = coop_guest_call(c, MOD_MAIN_BASE + WP_ENTRY, lst, (uint64_t)i, 0, 0);
    if (!ent) return 0;
    for (int k = 0; k < 4; k++) cc[k] = hh[k] = ff[k] = NAN;
    uint64_t r = coop_guest_call7(c, MOD_MAIN_BASE + WP_CENTRES, L + 0x190, ent, (uint64_t)(uintptr_t)cc, (uint64_t)(uintptr_t)hh, (uint64_t)(uintptr_t)ff, 0, (uint64_t)i);
    if (!(r & 1)) return 0;
    for (int k = 0; k < 3; k++) { if (!isfinite(cc[k]) || !isfinite(hh[k])) return 0; C[k] = cc[k], H[k] = hh[k]; }
    return 1;
}
// (the copy's game, in its hit update after the contact filter) each blow kept for its owner this update gets the
// game's own verdict here, with the place from its hit centre and the direction, in the copy's root frame
// (the log's) why a blow of this Link's kept on a copy has no weak point by the game's test: the struck enemy's head-shot
// list (none, or how many entries), its mask (Life+0x114a, 0xff all off: its AI's DisableCalcHeadShot), and the entry whose
// check centre is nearest the blow's place, with that distance and the ray's miss of its hit centre. The tester's King
// Gleeok: every blow from the copy's player went with weak point -1 (build\sessions61122-205154), eye shots too.
static void wp_none_why(Cpu *c, uint64_t L, const MBlow *b, const float p[3], const float d[3], float len) {
    static _Atomic int said;
    if (atomic_load(&said) >= 80) return;
    uint64_t p2 = coop_rd_ptr(L + 0x1940);
    uint8_t mask = 0;
    coop_rd(L + 0x114a, &mask, 1);
    int32_t cnt = 0;
    if (p2) {
        uint64_t lst = coop_guest_call(c, MOD_MAIN_BASE + WP_LIST, coop_guest_call(c, MOD_MAIN_BASE + WP_LIST_OF, p2, 0, 0, 0), 0, 0, 0);
        cnt = lst ? (int32_t)coop_guest_call(c, MOD_MAIN_BASE + WP_COUNT, lst, 0, 0, 0) : 0;
    }
    int best = -1;
    float bc = 1e9f, bh = 1e9f;
    for (int i = 0; i < cnt && i < 16; i++) {
        float C[3], H[3];
        if (!wp_centres(c, L, i, C, H)) continue;
        float dc2 = coop_dist3(p, C);
        float v[3] = {H[0] - p[0], H[1] - p[1], H[2] - p[2]}, t = v[0] * d[0] + v[1] * d[1] + v[2] * d[2];
        float w[3] = {v[0] - t * d[0], v[1] - t * d[1], v[2] - t * d[2]}, miss = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
        if (dc2 < bc) bc = dc2, bh = miss, best = i;
    }
    char nm[48] = "?";
    uint64_t actor = coop_rd_ptr(L + 0x18);   // [guess: the Life component's actor at +0x18, as the other components hold it]
    if (actor > 0x10000) coop_actor_name(actor, nm, sizeof nm);
    atomic_fetch_add(&said, 1);
    rt_log("coop: en: hit: weak point: this player's blow %u on the copy %s found none: head-shot list %s, %d entries, mask %02x; nearest entry %d, its check centre %.2f m from the blow's place, the ray %.2f m from its hit centre (ray length %.2f)",
           b->serial, nm, p2 ? "there" : "none", (int)cnt, mask, best, best >= 0 ? bc : -1.f, best >= 0 ? bh : -1.f, len);
}
void en_blow_verdict(Cpu *c, uint64_t dc) {
    // (every actor's hit update comes here, nearly always with no blow kept. The blow it asks for was put in by this
    // same hit update, coop_blow_out, so its own thread never misses it)
    if (!atomic_load_explicit(&blow_qn, memory_order_relaxed)) return;
    for (int k = 0; k < 8; k++) {
        MBlow b;
        plat_mutex_lock(&blow_lk);
        int have = k < blow_qn && blow_q_dc[k] == dc && !blow_q_wd[k];
        if (have) b = blow_q[k], blow_q_wd[k] = 1;
        plat_mutex_unlock(&blow_lk);
        if (!have) continue;
        float p[3], d[3], C[3], H[3];
        uint32_t attr = 0, hash = 0;
        memcpy(p, b.e + 0x40, 12), memcpy(d, b.e + 0x4c, 12), memcpy(&attr, b.e + 0x1b0, 4), memcpy(&hash, b.e + 0x1b8, 4);
        float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (len >= 0.01f) for (int j = 0; j < 3; j++) d[j] /= len;
        {   // Test (TOTK_COOP_EN_TEST_EYE=1, in the copy's game): this Link's blow kept on a copy is put on the copy's weak
            // point 0, its place on that point's hit centre (and so in the blow sent), so a scripted swing makes the case
            // an aimed arrow at a Hinox's eye makes: the striker's verdict 0, the owner's rebuild on its own bone. The
            // copy's own damage step is not changed. The run's lines: "weak point 0 here" and the owner's "on the copy's
            // weak point 0 ... this game's test finds 0".
            static int eye = -1;
            if (eye < 0) eye = cfg_get("TOTK_COOP_EN_TEST_EYE") != NULL;
            float C0[3], H0[3];
            if (eye && wp_centres(c, dc, 0, C0, H0)) {
                memcpy(p, H0, 12);
                if (len < 0.01f) d[0] = 0, d[1] = -1, d[2] = 0, len = 1;
                attr |= 0x800;
                plat_mutex_lock(&blow_lk);
                for (int j = 0; j < blow_qn; j++) if (blow_q[j].serial == b.serial) memcpy(blow_q[j].e + 0x40, H0, 12), memcpy(blow_q[j].e + 0x1b0, &attr, 4);
                plat_mutex_unlock(&blow_lk);
            }
        }
        int i = wp_test(c, dc, p, d, len, attr, hash);
        if (i < 0) wp_none_why(c, dc, &b, p, d, len);
        if (i < 0 || !wp_centres(c, dc, i, C, H)) continue;
        float r[9], o[3] = {p[0] - H[0], p[1] - H[1], p[2] - H[2]};
        coop_rot_of_quat(b.pose + 3, r);
        plat_mutex_lock(&blow_lk);
        for (int j = 0; j < blow_qn; j++)
            if (blow_q[j].serial == b.serial) {
                blow_q[j].wp = i, blow_q[j].wlen = len;
                for (int a = 0; a < 3; a++) {   // R^T v: the root frame
                    blow_q[j].wo[a] = r[a] * o[0] + r[3 + a] * o[1] + r[6 + a] * o[2];
                    blow_q[j].wd[a] = r[a] * d[0] + r[3 + a] * d[1] + r[6 + a] * d[2];
                }
            }
        plat_mutex_unlock(&blow_lk);
    }
}
// (the owner's add) the place and direction of a blow on weak point i of the copy, on this enemy's own bone i
static void wp_place(Cpu *c, uint64_t L, uint64_t a, uint8_t *w, int i, const float wo[3], const float wd[3], float wlen, char *say, int n) {
    float me7[7], r[9], C[3], H[3], p[3], d[3];
    for (int k = 0; k < 3; k++)   // (another game's numbers: a place a few metres from the hit centre, a unit direction)
        if (!isfinite(wo[k]) || fabsf(wo[k]) > 20.f || !isfinite(wd[k]) || fabsf(wd[k]) > 1.01f) { snprintf(say, (size_t)n, "; the copy's weak point %d with a bad offset: left", i); return; }
    if (!isfinite(wlen) || wlen > 1e4f) wlen = 1.0f;
    en_pose_of(a, me7), coop_rot_of_quat(me7 + 3, r);
    uint8_t mask = 0;
    coop_rd(L + 0x114a, &mask, 1);
    if (!wp_centres(c, L, i, C, H)) { snprintf(say, (size_t)n, "; the copy's weak point %d, not found here", i); return; }
    for (int k = 0; k < 3; k++) {
        p[k] = H[k] + r[3 * k] * wo[0] + r[3 * k + 1] * wo[1] + r[3 * k + 2] * wo[2];
        d[k] = r[3 * k] * wd[0] + r[3 * k + 1] * wd[1] + r[3 * k + 2] * wd[2];
    }
    uint32_t attr = 0, hash = 0;
    memcpy(&attr, w + 0x1b0, 4), memcpy(&hash, w + 0x1b8, 4);
    float len = wlen >= 0.01f ? wlen : 1.0f;
    int j = wp_test(c, L, p, d, len, attr, hash), on_centre = 0;
    if (j != i && !(i < 8 && (mask >> i & 1))) memcpy(p, H, 12), on_centre = 1, j = wp_test(c, L, p, d, len, attr, hash);
    if (i < 8 && (mask >> i & 1) && j != i) {   // (masked here: the owner's own "no"; the blow keeps its place by the root)
        snprintf(say, (size_t)n, "; the copy's weak point %d is masked here (%02x): left", i, mask);
        return;
    }
    float dv[3] = {d[0] * len, d[1] * len, d[2] * len};
    memcpy(w + 0x40, p, 12), memcpy(w + 0x4c, dv, 12);
    float dc_ = coop_dist3(p, C);
    float dh = coop_dist3(p, H);
    snprintf(say, (size_t)n, "; on the copy's weak point %d%s (mask %02x, %.2f m from its check centre, %.2f from its hit centre; this game's test finds %d)",
             i, on_centre ? ", put on its hit centre" : "", mask, dc_, dh, j);
}
// (the copy's pre-calc) the owner's head-shot mask on the copy's Life, so the copy's own verdict follows its owner's AI
void en_hsm_copy(uint64_t actor, EnCell *m) {
    if (!m->show_hsm_on) return;
    uint64_t L = coop_rd_ptr(coop_actor_comps(actor) + 0x2f8);
    uint8_t now = 0;
    if (!L || !coop_rd(L + 0x114a, &now, 1) || now == m->show_hsm) return;
    memcpy((void *)(uintptr_t)(L + 0x114a), &m->show_hsm, 1);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: hit: the copy %llx's head-shot mask %02x -> %02x, its owner's", (unsigned long long)actor, now, m->show_hsm);
}
void coop_blow_add(Cpu *c, uint64_t dc) {   // (a hit update's thread: the damage component dc's, before its step)
    if (!atomic_load_explicit(&blow_waiting, memory_order_relaxed) && !atomic_load_explicit(&any, memory_order_relaxed)) return;
    uint32_t fr = coop_sess_frame_no();
    uint64_t list = coop_rd_ptr(coop_rd_ptr(dc + 0x1910) + 0x50);
    // (an added entry the game did not clear since: released, so a frame the game skipped does not count it twice)
    uint64_t stale[8];
    int nstale = 0, sfrom[8];
    uint32_t sser[8];
    plat_mutex_lock(&blow_lk);
    for (int k = 0; k < 8 && atomic_load(&any); k++) {
        if (blow_added[k].dc != dc || !blow_added[k].id || blow_added[k].frame == fr) continue;
        uint64_t base = list ? coop_rd_ptr(list + 0x10) : 0, slot = base + (uint64_t)blow_added[k].slot * 0x1c0;
        uint32_t id = 0;
        uint8_t kind = 0xff;
        if (base && coop_rd(slot + 0x38, &id, 4) && coop_rd(slot + 0x0a, &kind, 1) && id == blow_added[k].id && kind != 0xff)
            stale[nstale] = slot, sfrom[nstale] = blow_added[k].from, sser[nstale++] = blow_added[k].serial;
        blow_added[k].id = 0;   // (its life is said by en_hit_phase0 from .hp; .dc stays for that)
    }
    plat_mutex_unlock(&blow_lk);
    for (int k = 0; k < nstale; k++) {
        coop_guest_call(c, MOD_MAIN_BASE + 0x1a550d4, stale[k], 0, 0, 0);
        rt_log("coop: en: hit: player %d's blow %u was left in the hit list a frame on: released", sfrom[k], sser[k]);
    }
    int k = -1;
    plat_mutex_lock(&blow_lk);
    for (int i = 0; i < 8 && k < 0; i++) if (blow_in[i].used && blow_in[i].dc == dc) k = i;
    if (k >= 0 && en_now() - blow_in[k].at_ns > SEC) blow_drop_locked(k, "its enemy ran no hit update with room for it in 1 s"), k = -1;
    uint8_t e[0x1c0];
    float pose[7], wo[3] = {0}, wd[3] = {0}, wlen = 0;
    int from = 0, wp = -1;
    uint32_t serial = 0;
    if (k >= 0) memcpy(e, blow_in[k].e, sizeof e), memcpy(pose, blow_in[k].pose, sizeof pose), from = blow_in[k].from, serial = blow_in[k].serial,
                wp = blow_in[k].wp, memcpy(wo, blow_in[k].wo, 12), memcpy(wd, blow_in[k].wd, 12), wlen = blow_in[k].wlen;
    plat_mutex_unlock(&blow_lk);
    if (k < 0) return;
    {   // Test (TOTK_COOP_EN_TEST_BLOW_WAIT=<ms>): a blow is added only once it has waited that long (under 1000), so an
        // offer meets a blow waiting here ("A hand-over's life")
        static int wait_ms = -1;
        if (wait_ms < 0) { const char *v = cfg_get("TOTK_COOP_EN_TEST_BLOW_WAIT"); wait_ms = v ? atoi(v) : 0; if (wait_ms < 0 || wait_ms > 900) wait_ms = 0; }
        if (wait_ms && en_now() - blow_in[k].at_ns < (uint64_t)wait_ms * 1000000ull) return;
    }
    uint64_t a = coop_rd_ptr(dc + 0x198), base = list ? coop_rd_ptr(list + 0x10) : 0, sa = coop_player_standin(from), sref = coop_actor_ref(sa);
    int32_t cnt = 0, cap = 0;
    if (!a || !base || !coop_rd(list + 0x18, &cnt, 4) || !coop_rd(list + 8, &cap, 4) || cnt < 0 || cap <= 0) return;
    if (cnt >= cap || !sref) return;   // (no room, or no stand-in yet: tried again in the next update, up to 1 s)
    if (e[0x0a] == 1)
        for (int j = 0; j < cnt; j++) { uint8_t kd = 0; if (coop_rd(base + (uint64_t)j * 0x1c0 + 0x0a, &kd, 1) && kd == 1) return; }   // (the frame's damage entry is a native one: next frame)
    plat_mutex_lock(&blow_lk);
    if (!blow_in[k].used || blow_in[k].from != from || blow_in[k].serial != serial) {   // (freed meanwhile: dropped in phase 0 or passed on with a hand-over)
        plat_mutex_unlock(&blow_lk);
        return;
    }
    if (blow_in[k].dmg) {   // (its number came first: it is the calculator's now)
        rt_log("coop: en: hit: player %d's %d life of blow %u: its blow is added, not taken again", from, blow_in[k].dmg, serial);
    }
    blow_in[k].used = 0, atomic_fetch_sub(&blow_waiting, 1);
    blow_done[blow_done_w % 32].from = from, blow_done[blow_done_w++ % 32].serial = serial;
    plat_mutex_unlock(&blow_lk);
    uint64_t slot = base + (uint64_t)cnt * 0x1c0;
    coop_guest_call(c, MOD_MAIN_BASE + 0x1a550d4, slot, 0, 0, 0);   // (clean, as the game starts one)
    memset((void *)(uintptr_t)(slot + 0x90), 0, 0x1c0 - 0x90);   // (and +0x90 on: what the release leaves is not read, R40 section 3)
    float me7[7], v[3];
    en_pose_of(a, me7);
    uint8_t *w = (uint8_t *)(uintptr_t)slot;
    memcpy(w + 0x08, e + 0x08, 3);                     // kinds
    memcpy(w + 0x0c, e + 0x0c, 12);
    memcpy(v, e + 0x40, 12), reframe(pose, me7, v, 1), memcpy(w + 0x40, v, 12);   // the hit's place, in this enemy's frame
    memcpy(v, e + 0x4c, 12), reframe(pose, me7, v, 0), memcpy(w + 0x4c, v, 12);   // its direction
    char wpl[200] = "";
    memset(w + 0x18, 0, 8), memset(w + 0x28, 0, 8);    // the contact copies' first words (zero: none)
    memcpy(w + 0x90, e + 0x90, 4);
    memcpy(w + 0x96, e + 0x96, 0x1a);                  // +0x96..+0xaf
    memcpy(w + 0xbc, e + 0xbc, 0xe8);
    memcpy(w + 0x1b0, e + 0x1b0, 0x10);                // the attribute bits, the attack hash
    memcpy(w + 0x3c, e + 0x3c, 4);                     // its priority
    if (wp >= 0) wp_place(c, dc, a, w, wp, wo, wd, wlen, wpl, sizeof wpl);   // (on the weak point the copy's game found, on this enemy's own bone; after the attribute bits, which its test reads)
    uint32_t id = 0x40000000u | (serial & 0x3fffffffu);
    memcpy(w + 0x38, &id, 4);
    w[0x0b] = 0;                                       // the guard class: a hit
    uint64_t attr = 0;
    memcpy(&attr, e + 0x1b0, 8);
    uint32_t sid = 0, one = (attr >> 13) & 1;
    if (one) coop_rd(a + 0x3f0, &sid, 4);
    memcpy(w + 0x1a4, &sid, 4), memcpy(w + 0x1a8, &one, 4);
    float sp[3];
    if (coop_rd(sa + COOP_ACTOR_POS, sp, 12)) memcpy(w + 0xb0, sp, 12);
    // The stand-in's velocity (actor+0x320) as its player's states give it, not as its body's physics left it: the game's
    // per-actor body copy (main+0x257310) writes the body's velocity there, which read (0, -200, 0) at every arrow blow
    // of the Hinox play, and the damage step copies the attacker's +0x320 (main+0x1cd18d0) into the knock-back of rule 0
    // (main+0x1cd03f0: the attacker counted 1/30 s back along it, 6.7 m above itself) and the flinch angle (research
    // enemy/gaps/R44 6) [read there]. [guess: nothing rewrites it between here and the enemy's damage step; 200 a
    // physics clamp]
    {
        float vel[3];
        if (coop_player_standin_vel(from, vel)) memcpy((void *)(uintptr_t)(sa + 0x320), vel, 12);
    }
    uint64_t body = coop_main_body(a);
    {   // (a Marbled Gohma's leg: this game's own body of that name, which its MetaAI reads)
        uint64_t coop_gohma_body(Cpu *c, uint64_t actor, int i), leg = 0, lb;   // coop_enemy_copy.c
        char gn[48];
        memcpy(&leg, e + 0x58, 8);
        if (leg >= 1 && leg <= 12 && !strncmp(coop_actor_name(a, gn, sizeof gn), "Enemy_DungeonBoss_Goron", 23) && (lb = coop_gohma_body(c, a, (int)leg - 1)) != 0) {
            body = lb;
            rt_log("coop: en: legs: player %d's blow %u is on leg body %llu here too", from, serial, (unsigned long long)leg - 1);
        }
    }
    memcpy(w + 0x58, &body, 8);
    {   // both handles the stand-in, by the game's link assign, from a link naming it (vtable, reference, id, hold 1)
        static __thread _Alignas(16) uint8_t lk[0x18];
        uint32_t sid2 = 0;
        uint16_t hold = 1;
        uint64_t vt = coop_rd_ptr(MOD_MAIN_BASE + 0x395d8c8) + 0x10;
        coop_rd(sref + 0x48, &sid2, 4);
        memset(lk, 0, sizeof lk), memcpy(lk, &vt, 8), memcpy(lk + 8, &sref, 8), memcpy(lk + 0x10, &sid2, 4), memcpy(lk + 0x14, &hold, 2);
        coop_guest_call(c, MOD_MAIN_BASE + 0x1b0614, slot + 0x60, (uint64_t)(uintptr_t)lk, 0, 0);
        coop_guest_call(c, MOD_MAIN_BASE + 0x1b0614, slot + 0x78, (uint64_t)(uintptr_t)lk, 0, 0);
    }
    w[0x94] |= 1;
    cnt++;
    memcpy((void *)(uintptr_t)(list + 0x18), &cnt, 4);
    plat_mutex_lock(&blow_lk);
    for (int j = 0; j < 8; j++)
        if (!blow_added[j].id && (!blow_added[j].dc || blow_added[j].hp < 0)) {
            blow_added[j].dc = dc, blow_added[j].actor = a, blow_added[j].slot = cnt - 1, blow_added[j].from = from, blow_added[j].id = id, blow_added[j].serial = serial;
            blow_added[j].frame = fr, blow_added[j].hp = en_hp_of(a), memcpy(blow_added[j].at, me7, 12);
            atomic_store(&any, 1);
            break;
        }
    plat_mutex_unlock(&blow_lk);
    char nm[48];
    float sv[3] = {0};
    coop_rd(sa + 0x320, sv, 12);
    rt_log("coop: en: hit: player %d's blow %u added to %s's hits (type %u, intensity %u, knock-back %u/%u, attributes %016llx, slot %d; body %llx; "
           "its stand-in at %.2f %.2f %.2f moving %.2f %.2f %.2f, the enemy at %.2f %.2f %.2f)%s, at %llu ms", from, serial,
           coop_actor_name(a, nm, sizeof nm), e[0x90], e[0x91], e[0x92], e[0x93], (unsigned long long)attr, cnt - 1, (unsigned long long)body, sp[0], sp[1], sp[2],
           sv[0], sv[1], sv[2], me7[0], me7[1], me7[2], wpl, (unsigned long long)(plat_now_ns() / 1000000));
}
// The life each added blow took (phase 0, 3 frames on; the enemy's other damage in those frames counts with it)
static void blow_life(void) {
    uint32_t fr = coop_sess_frame_no();
    plat_mutex_lock(&blow_lk);
    for (int j = 0; j < 8; j++) {
        if (!blow_added[j].dc || blow_added[j].hp < 0 || fr - blow_added[j].frame < 3) continue;
        int32_t now = en_hp_of(blow_added[j].actor), took = blow_added[j].hp - now;
        float p[3] = {0};
        coop_rd(blow_added[j].actor + COOP_ACTOR_POS, p, 12);
        char nm[48];
        int16_t ei = -1;
        EnCell *m = en_cell_of(blow_added[j].actor);
        if (m) ei = atomic_load(&m->en);
        rt_log("coop: en: hit: player %d's blow %u took %d life from %s %016llx: %d -> %d; it moved %.2f %.2f %.2f in 3 frames", blow_added[j].from, blow_added[j].serial, took < 0 ? 0 : took,
               coop_actor_name(blow_added[j].actor, nm, sizeof nm), ei >= 0 ? (unsigned long long)en_tab[ei].id.a : 0ull, blow_added[j].hp, now,
               p[0] - blow_added[j].at[0], p[1] - blow_added[j].at[1], p[2] - blow_added[j].at[2]);
        blow_added[j].hp = -1, blow_added[j].dc = 0;
    }
    plat_mutex_unlock(&blow_lk);
}

void en_hit_phase0(void) {
    uint64_t me = coop_ctr_me(), now = en_now();
    blow_flush(), blow_life();
    if (atomic_load_explicit(&blow_waiting, memory_order_relaxed)) {   // (a blow waiting 1 s: dropped here too, as no hit update runs while the world stands)
        plat_mutex_lock(&blow_lk);
        for (int k = 0; k < 8; k++)
            if (blow_in[k].used && now - blow_in[k].at_ns > SEC) blow_drop_locked(k, "its enemy ran no hit update with room for it in 1 s (phase 0)");
        plat_mutex_unlock(&blow_lk);
    }
    {   // (a blow dropped before it was added, whose number came: taken as a number, as before blows went whole)
        plat_mutex_lock(&blow_lk);
        int n = blow_fall_n;
        __typeof__(blow_fall[0]) f[8];
        memcpy(f, blow_fall, sizeof f), blow_fall_n = 0;
        plat_mutex_unlock(&blow_lk);
        for (int k = 0; k < n; k++) {
            int i = 0;
            for (; i < EN_N; i++)
                if (en_tab[i].used && enid_eq(en_tab[i].id, f[k].id)) break;
            if (i < EN_N && en_tab[i].owner == me && en_tab[i].life == EN_LIVE) {
                en_tab[i].pend_dmg += f[k].dmg;
                rt_log("coop: en: hit: player %d's %d life of dropped blow %u taken from %s as a number", f[k].from, f[k].dmg, f[k].serial, en_tab[i].name);
            } else if (i < EN_N && en_tab[i].owner && en_tab[i].life == EN_LIVE) {   // (no longer this game's: its owner takes it)
                hit_pass(&en_tab[i], f[k].from, f[k].serial, f[k].dmg, "its blow was dropped here after the enemy changed owner");
            } else rt_log("coop: en: hit: player %d's %d life of dropped blow %u: its enemy is not alive here (%s), not taken", f[k].from, f[k].dmg, f[k].serial,
                          i < EN_N ? "dying or not synced" : "no entry");
        }
    }
    {   // Test (TOTK_COOP_EN_TEST_KILL=<s>[,<name prefix>]): that long after this game first ran an enemy, its one nearest
        // this Link (of those whose name begins with the prefix, when given) loses all its life as if to another player's hit.
        // <s> "tour+<n>": n seconds after this game's move tour is done (coop_enemy_act_test.c coop_moves_done), so the kill
        // follows the tour's last step however long its steps took (tools/coop/survey.ps1 -Kill).
        static int at = -1, done, after_tour;
        static uint64_t first_ns;
        static char want[48], both[400];
        static int both_said;
        static uint64_t both_poll;
        if (at < 0) {
            const char *v = cfg_get("TOTK_COOP_EN_TEST_KILL"), *k = v ? strchr(v, ',') : NULL;
            after_tour = v && !strncmp(v, "tour", 4);
            at = !v ? 0 : after_tour ? (v[4] == '+' ? atoi(v + 5) : 0) + 1 : atoi(v);   // (+1: "tour+0" stays on)
            // (",both=<file>" after the prefix: the clock starts only once both games' tours are done. Each game adds
            // its line to <file> when its own tour is done and waits for the other's: a game whose tour ended first
            // killed the enemy while the other's tour still had steps, build/moves-r6b Golem_Fort_D, B's steps 8 to 11
            // left waiting for "no living enemy". The prefix is cut at ",both=" in v before it is copied, so a prefix
            // longer than want still loses only its tail, never the cut)
            const char *bv = v ? strstr(v, ",both=") : NULL;
            if (k) {
                int n = bv ? (bv > k ? (int)(bv - k - 1) : 0) : (int)strlen(k + 1);
                snprintf(want, sizeof want, "%.*s", n, k + 1);
            }
            if (bv) snprintf(both, sizeof both, "%s", bv + 6);
        }
        if (after_tour && at && !done && !first_ns) {   // (the clock starts when this game's tour is done)
            if (coop_moves_done()) {
                int ready = !both[0];
                if (both[0] && !both_said) {   // (this game's line, once)
                    FILE *bf = fopen(both, "a");
                    if (bf) fprintf(bf, "%llu\n", (unsigned long long)me), fclose(bf);
                    both_said = 1;
                    rt_log("coop: en: test: this game's tour is done: its kill waits for the other game's (%s)", both);
                }
                if (both[0] && now - both_poll >= SEC) {   // (both lines there: two different players)
                    both_poll = now;
                    FILE *bf = fopen(both, "r");
                    unsigned long long a = 0, b = 0, x;
                    while (bf && fscanf(bf, "%llu", &x) == 1) { if (!a) a = x; else if (x != a) b = x; }
                    if (bf) fclose(bf);
                    ready = a && b;
                    if (ready) rt_log("coop: en: test: both games' tours are done: the kill's clock starts");
                }
                if (ready) first_ns = now - SEC;   // (the +1 above taken back)
            }
        }
        uint64_t link = coop_player_actor();
        float lp[3];
        for (int i = 0; at && !done && link && coop_rd(link + COOP_ACTOR_POS, lp, 12) && i < EN_N; i++) {
            En *e = &en_tab[i];
            if (!e->used || e->owner != me || e->life != EN_LIVE || e->cell < 0) continue;
            if (after_tour && !first_ns) break;   // (the tour not done yet)
            if (!first_ns) first_ns = now;
            if (now - first_ns < (uint64_t)at * SEC) break;
            if (want[0] && strncmp(e->name, want, strlen(want))) continue;
            // (TOTK_COOP_EN_TEST_KILL_STUCK=1: of the candidates, only those whose Gibdo node holds a stuck item this game
            // stated, while any does (coop_enemy_zstuck.c en_zstuck_held); else the nearest as before. build/zstuck-drop5's
            // kill took a Gibdo holding nothing, and the drop went untested)
            static int stuck = -1;
            if (stuck < 0) { const char *sv = cfg_get("TOTK_COOP_EN_TEST_KILL_STUCK"); stuck = sv && *sv == '1'; }
            int any_held = 0;
            for (int k = 0; stuck && k < EN_N && !any_held; k++) {
                En *o = &en_tab[k];
                any_held = o->used && o->owner == me && o->life == EN_LIVE && o->cell >= 0 && !(want[0] && strncmp(o->name, want, strlen(want))) && en_zstuck_held(o->cell, o->actor) > 0;
            }
            // (none held here yet: it waits up to KILL_HOLD_WAIT_S for this game to run one, and the other game's kill, which
            // waits the same way, takes its own holder meanwhile; build/zstuck-drop6: A's three holders had gone to rest
            // before its kill, which took the nearest, empty, and the run ended before B's kill on its two)
            enum { KILL_HOLD_WAIT_S = 20 };
            if (stuck && !any_held && now - first_ns < ((uint64_t)at + KILL_HOLD_WAIT_S) * SEC) {
                static int said_wait;
                if (!said_wait++) rt_log("coop: en: test: the kill waits up to %d s for a %s this game runs to hold a stuck item", (int)KILL_HOLD_WAIT_S, want[0] ? want : "Gibdo");
                break;
            }
            if (any_held && en_zstuck_held(e->cell, e->actor) <= 0) continue;
            float dx = e->pose[0] - lp[0], dz = e->pose[2] - lp[2];
            // (after a tour, any distance: its enemy is the family's own, named by the prefix, and this game's Link may
            // have been knocked far from it; the Moriblin proof run of 2026-11-25 ended with A's Link 84 m off and no kill)
            if (!after_tour && dx * dx + dz * dz > 60.f * 60.f) continue;
            {   // (the nearest of them)
                int near = 0;
                for (int k = 0; k < EN_N && !near; k++) {
                    En *o = &en_tab[k];
                    float ox = o->pose[0] - lp[0], oz = o->pose[2] - lp[2];
                    near = k != i && o->used && o->owner == me && o->life == EN_LIVE && o->cell >= 0 && ox * ox + oz * oz < dx * dx + dz * dz &&
                           !(want[0] && strncmp(o->name, want, strlen(want))) && !(any_held && en_zstuck_held(o->cell, o->actor) <= 0);
                }
                if (near) continue;
            }
            e->pend_dmg += 100000, done = 1;
            rt_log("coop: en: test: %s %016llx is made to lose all its life%s", e->name, (unsigned long long)e->id.a,
                   !stuck ? "" : any_held ? " (it holds a stuck item)" : " (no Gibdo here held one in the wait: the nearest)");
        }
    }
    {   // Test (TOTK_COOP_EN_TEST_HIT=<s>,<points>): that long after this game first had a copy, it sends a hit of that
        // many points to the owner of its first live copy, as if its player had struck it.
        static int at = -1, pts, done;
        static uint64_t first_ns;
        if (at < 0) { const char *v = cfg_get("TOTK_COOP_EN_TEST_HIT"); at = v ? atoi(v) : 0; const char *k = v ? strchr(v, ',') : NULL; pts = k ? atoi(k + 1) : 1000; }
        for (int i = 0; at && !done && i < EN_N; i++) {
            En *e = &en_tab[i];
            if (!e->used || e->owner == me || e->life != EN_LIVE || e->cell < 0) continue;
            if (!first_ns) first_ns = now;
            if (now - first_ns < (uint64_t)at * SEC) break;
            atomic_fetch_add(&en_map[e->cell].hit_dmg, pts), done = 1;
            rt_log("coop: en: test: a hit of %d points is made up on the copy of %s %016llx", pts, e->name, (unsigned long long)e->id.a);
        }
    }
    {   // Test (TOTK_COOP_EN_TEST_OUTCOME=<s>,<class>): that long after this game first had a copy, the owner of its first
        // live copy is told that copy's blow on this Link ended as <class> (1 guarded, 3 guarded at the right moment),
        // every two seconds from then, ten times.
        static int at = -1, cls, sent;
        static uint64_t first_ns, last_ns;
        if (at < 0) { const char *v = cfg_get("TOTK_COOP_EN_TEST_OUTCOME"); at = v ? atoi(v) : 0; const char *k = v ? strchr(v, ',') : NULL; cls = k ? atoi(k + 1) : 3; }
        for (int i = 0; at && sent < 10 && i < EN_N; i++) {
            En *e = &en_tab[i];
            if (!e->used || e->owner == me || e->life != EN_LIVE || e->cell < 0) continue;
            if (!first_ns) first_ns = now;
            if (now - first_ns < (uint64_t)at * SEC || now - last_ns < 2 * SEC) break;
            MOutcome o = {e->id, (uint32_t)cls, 0x7e570000u + (uint32_t)sent};
            en_send(en_peer_id(e->owner), ENM_OUTCOME, &o, sizeof o);
            last_ns = now, sent++;
            rt_log("coop: en: test: the owner of %s %016llx is told its blow on this Link was %s", e->name, (unsigned long long)e->id.a, cls == 3 ? "guarded at the right moment" : "guarded");
            break;
        }
    }
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->life == EN_UNSYNCED || e->cell < 0) continue;
        EnCell *m = &en_map[e->cell];
        if (e->owner != me) {
            int32_t d = atomic_exchange(&m->hit_dmg, 0);
            // (the word before the death: an actor bound after DEATH came gets it here; en_hit_msg ENM_DEATH)
            // (not a holder or reserve child woken here for its next use since its death: en_reserve_prepared)
            if (e->life == EN_DYING && !atomic_load(&m->woke)) atomic_store(&m->death_word, e->death_word), atomic_store(&m->dying, 1);
            // An animal's copy struck by this game's Link with no life lost (a Kokko is invincible with a damage reaction,
            // InitInvincibilityType, research animals/C 6c): told to its owner as a blow of no damage, so the owner's
            // game knows who struck it (e->hit_by) and offers it to the striker's game (coop_enemy.c, the struck rule),
            // where this player's next blows count toward its anger. Before, nothing was sent: a hit on another game's
            // Kokko never reached it, and only the player of the game that ran it could anger it. At most once in half
            // a second per animal, on a contact of this Link's blow kept on the copy (coop_contact.c).
            if (d <= 0 && en_kind_animal(e->kind) && e->actor && e->life == EN_LIVE) {
                uint64_t kn = coop_contact_kept_ns(e->actor);
                if (kn && now >= kn && now - kn < SEC / 2 && now - e->my_hit_ns > SEC / 2) {
                    MHit h = { e->id, e->epoch, ++e->hit_serial, 0, 0, 0, -1 };
                    en_send(en_peer_id(e->owner), ENM_HIT, &h, sizeof h);
                    e->my_hit_ns = now, n_struck_sent++;
                    static _Atomic int said_st;
                    if (atomic_fetch_add(&said_st, 1) < 40) rt_log("coop: en: hit: this Link struck the copy of %s %016llx with no life lost: told its owner, player %d, as a blow of no damage", e->name, (unsigned long long)e->id.a, en_peer_id(e->owner));
                }
            }
            if (d <= 0) continue;
            // Whether this game's player struck it: a contact kept on the copy (coop_contact.c, whose filter leaves in a
            // copy's contacts this Link's blows and its world's own things, whatever the contact names as attacker), or
            // a blow of this Link on anything (an enemy's part, a weak point, is an actor the sync does not list), in
            // the 2 s before. Life a copy loses with neither is often its own world's doing on a copy that follows its
            // owner's place: in the eighth survey every such loss said "no contact kept on it" (the Aerocuda's 2 life by
            // the barrel it carried, with no contact; and, just after the element sync set a copy burning or frozen, 3
            // life of a captain construct twice, a Lizalfos's 10 and a Guard Bokoblin's 3, sent to an owner whose own
            // enemy burned or froze too [inferred: the element sync gives a copy its owner's condition]), while the two
            // blows of that survey's Links on copies had a contact kept 0.03 and 0.04 s before. But whether a bomb's
            // blast, a fire fruit's fire, a Zonai cannon, flame emitter or beam, or a shock makes any contact on the
            // struck actor is not read, so leaving out the life lost without one could lose this player's own damage
            // on the other game's enemies. The rule is therefore off: every loss is sent, and one that the rule would
            // leave out says so on its line.
            uint64_t kn = e->actor ? coop_contact_kept_ns(e->actor) : 0, lb = coop_contact_link_blow_ns();
            int kept = kn && now >= kn && now - kn < 2 * SEC, blow = lb && now >= lb && now - lb < 2 * SEC;
            // A copy's life lost while it burned, froze or carried a charge (coop_elem_hot_recently: given by its
            // owner's statement, as a copy's elements take no reaction here) with no blow of this player's: its
            // owner's game takes that element's damage itself, and sent it counted twice (the eighth survey's captain
            // construct, Lizalfos and Guard Bokoblin, each just after the element sync's "asks ... to ignite" or "to
            // freeze"). This player's own fire, ice or shock reaches the owner as an element request instead
            // (coop_elem.c react_forward). This narrows the `k` question, it does not close it: a blast or a fire
            // with no kept contact on a copy that burns is now unsent too, and whether those make a contact is not
            // read; check.py lists these lines against the owner's own loss.
            // (the blow went whole: the life it took is sent all the same, with the blow's number in pad's upper bits, and
            // the owner takes it only when that blow never reached its hit list; "Blows whole" above)
            uint32_t whole = 0;
            {
                uint64_t bn = atomic_load(&m->blow_ns);
                if (kept && bn && now >= bn && now - bn < 3 * SEC / 2) whole = atomic_load(&m->blow_serial);
            }
            if (!kept && !blow && e->actor && coop_elem_hot_recently(e->actor)) {
                static _Atomic int said_hot;
                if (atomic_fetch_add(&said_hot, 1) < 60)
                    rt_log("coop: en: hit: the copy of %s %016llx lost %d life burning, frozen or charged as its owner's, with no blow of this player's: its owner's game takes that damage, not sent", e->name, (unsigned long long)e->id.a, d);
                continue;
            }
            MHit h = { e->id, e->epoch, ++e->hit_serial, d, whole << 8, 0, -1 };
            en_send(en_peer_id(e->owner), ENM_HIT, &h, sizeof h);
            e->my_hit_ns = now, n_hits_sent++;
            char kw[64];
            if (kept) snprintf(kw, sizeof kw, "a contact kept on it %.2f s before", (now - kn) / 1e9);
            else if (blow) snprintf(kw, sizeof kw, "this Link struck something %.2f s before", (now - lb) / 1e9);
            else snprintf(kw, sizeof kw, "no blow of this player's in the 2 s before: k would not send it");
            if (whole) snprintf(kw + strlen(kw), sizeof kw - strlen(kw), "; blow %u sent whole", whole);
            rt_log("coop: en: hit: this player took %d life from the copy of %s %016llx (hit %u): sent to its owner (%s)", d, e->name, (unsigned long long)e->id.a, h.serial, kw);
            continue;
        }
        if (e->life == EN_LIVE) en_hit_take_life(e);
        if (e->pend_dmg > 0 && e->life == EN_LIVE) {
            int32_t hp = en_hp_of(e->actor), to = hp - e->pend_dmg;
            if (to < 0) to = 0;
            if (hp > 0) {
                hp_write(e->actor, to);
                // (no flinch for the killing blow: the death starts a full ragdoll, and a partial one started with it
                // launched the enemy, research R28)
                if (to > 0) atomic_store(&m->flinch, 1);
                if (!to) atomic_store(&m->kill_req, 1);
                rt_log("coop: en: hit: another player's hits take %d life from %s %016llx: %d -> %d", e->pend_dmg, e->name, (unsigned long long)e->id.a, hp, to);
            }
        }
        e->pend_dmg = 0;
        uint64_t dc = dc_of(e->actor);
        uint32_t w = 0;
        if (dc && coop_rd(dc + 0x20, &w, 4) && (w & 1) && (w & 0xe) && e->life == EN_LIVE) {   // its death began (valid, and in a phase)
            MDeath d;
            memset(&d, 0, sizeof d);
            d.id = e->id, d.dstate = w, d.kill = 1;
            e->life = EN_DYING, e->offered = 0, n_deaths++;
            if (e->id.b != EN_RT) en_tomb_add(e->id.a, e->id.b, 1);   // (a placement's: one made at run time has none to keep away)
            en_send_all(ENM_DEATH, &d, sizeof d);
            en_log_own(e, "dying", "its death began in this game");
        }
    }
    static uint64_t said;
    if (now - said >= 10 * SEC && (n_hits_sent || n_hits_taken || n_deaths)) {
        said = now;
        rt_log("coop: en: hits: %u sent to owners, %u taken from other players, %u not applied (not this game's enemy); %u deaths of this game's enemies; animals struck with no life lost: %u told to owners, %u taken here", n_hits_sent, n_hits_taken, n_hits_lost, n_deaths, n_struck_sent, n_struck_taken);
    }
}

// ---- Messages (the net tick) ------------------------------------------------------------------------------------------------
// How a copy's blow on this game's Link ended (enemy-sync.md B.15), from the Link's hit update (coop_world.c): told
// to the copy's owner once per blow. An enemy is found by the attacker actor, or by what it holds or shot.
static _Atomic uint32_t n_out_sent, n_out_taken;
void coop_enemy_outcome(uint64_t attacker, int cls, uint32_t attack_id) {
    EnCell *m = en_cell_of(attacker);
    if (!m) { uint64_t h = coop_enemy_holder(attacker); m = h ? en_cell_of(h) : NULL; }
    if (!m || atomic_load(&m->state) != EM_COPY || (attack_id && m->out_id == attack_id)) return;
    m->out_id = attack_id;
    coop_lock_wait(&en_lock);   // (this is a hit update's thread: the table and the outbox are the co-op tick's)
    int16_t ei = atomic_load(&m->en);
    if (ei < 0 || !en_tab[ei].used) { plat_mutex_unlock(&en_lock); return; }
    MOutcome o = {en_tab[ei].id, (uint32_t)cls, attack_id};
    en_send(en_peer_id(en_tab[ei].owner), ENM_OUTCOME, &o, sizeof o);
    plat_mutex_unlock(&en_lock);
    if (atomic_fetch_add(&n_out_sent, 1) < 60) rt_log("coop: en: outcome: the blow of the copy of %s on this Link %s: told to its owner", en_tab[ei].name, cls == 0 ? "landed" : cls == 1 ? "was guarded" : cls == 3 ? "was guarded at the right moment" : cls == 4 ? "was avoided" : "ended in another way");
}
void en_hit_msg(const CoopCtrMsg *m, int from) {
    uint64_t me = coop_ctr_me();
    switch (m->type) {
    case ENM_OUTCOME: {
        const MOutcome *o = (const MOutcome *)m->d;
        if (m->len != (int)sizeof *o) break;
        for (int i = 0; i < EN_N; i++) {
            En *e = &en_tab[i];
            if (!e->used || !enid_eq(e->id, o->id) || e->owner != me || e->life != EN_LIVE || !e->actor) continue;
            // A guarded blow: the enemy waits before its next attack, as the game's own node does after a guard
            // (ExecuteGamebalancePauseAttackIntervalAfterGuard, main+0x2314ab0: the float at [[comps+0x268]+0x3c] is
            // set to 10 + 5 * a random number below 1). The node runs in a behaviour graph on the enemy's own guard
            // record, which this game's enemy never gets from a stand-in.
            uint64_t gb = coop_rd_ptr(coop_actor_comps(e->actor) + 0x268);
            float was = -1, to = 10.0f + 5.0f * (float)((en_now() >> 8) % 1000) / 1000.0f;
            if ((o->cls == 1 || o->cls == 3) && gb && coop_rd(gb + 0x3c, &was, 4)) memcpy((void *)(uintptr_t)(gb + 0x3c), &to, 4);
            if (atomic_fetch_add(&n_out_taken, 1) < 60)
                rt_log("coop: en: outcome: %s %016llx's blow on another player %s%s", e->name, (unsigned long long)e->id.a, o->cls == 0 ? "landed" : o->cls == 1 ? "was guarded" : o->cls == 3 ? "was guarded at the right moment" : o->cls == 4 ? "was avoided" : "ended in another way",
                       (o->cls == 1 || o->cls == 3) && gb ? ": its attack pause is set as after a guard" : "");
        }
        (void)from;
        break;
    }
    case ENM_BLOW: {
        if (m->len == (int)sizeof(MBlow)) blow_take((const MBlow *)m->d, from);
        break;
    }
    case ENM_HIT: {
        const MHit *h = (const MHit *)m->d;
        if (m->len != (int)sizeof *h) break;
        En *e = NULL;
        for (int i = 0; i < EN_N; i++) if (en_tab[i].used && enid_eq(en_tab[i].id, h->id)) e = &en_tab[i];
        int by = h->by > 0 && h->by <= COOP_MAX_PLAYERS ? h->by : from;   // (the striking player, whoever passed it on)
        if (h->last < 0 && (h->pad >> 8) && e && e->owner != me && blow_state(by, h->pad >> 8, 0) == 1) {   // (its blow was added here while this game ran it: its life is in the life given up)
            rt_log("coop: en: hit: player %d's %d life on %s %016llx is its blow %u's, added here before the change of owner: not passed on", by, h->dmg, e->name, (unsigned long long)e->id.a, h->pad >> 8);
            n_hits_taken++;
            break;
        }
        if (h->last >= 0) {   // (the old owner's life as it gave the enemy up: "A hand-over's life")
            if (e && e->owner == me && e->epoch == h->epoch && e->take_wait == 1 && from == e->take_from && h->last > 0 && h->last <= 1000000) e->take_last = h->last, e->take_wait = 2;
            else rt_log("coop: en: hit: player %d's life %d of %s at its hand-over came for no take-over waiting here", from, h->last, e ? e->name : "an enemy not here");
            break;
        }
        // A hit that was on its way when the enemy changed owner: passed on to the game that runs it now (at most twice;
        // `pad` counts), so it is not lost. The new owner may be the game that sent it.
        if (e && e->owner != me && e->owner && e->life == EN_LIVE && h->dmg > 0 && h->dmg <= 100000 && (h->pad & 0xff) < 2) {
            MHit f = *h;
            f.pad++, f.by = by;
            en_send(en_peer_id(e->owner), ENM_HIT, &f, sizeof f);
            rt_log("coop: en: hit: a hit of %d on %s %016llx came here after its change of owner: passed on to the game that runs it", h->dmg, e->name, (unsigned long long)e->id.a);
            break;
        }
        if (e && e->owner == me && e->life == EN_LIVE && h->dmg == 0 && h->last < 0 && en_kind_animal(e->kind) && by != coop_net_id()) {   // (a blow of no damage on an animal: who struck it, no life; above)
            e->hit_by = by, e->hit_by_ns = en_now(), n_struck_taken++;
            break;
        }
        if (!e || e->owner != me || e->life != EN_LIVE || h->dmg <= 0 || h->dmg > 100000) { n_hits_lost++; break; }
        if (by != coop_net_id()) e->hit_by = by, e->hit_by_ns = en_now();   // (not this game's own player's blow, passed back)
        if (h->pad >> 8) {   // (a blow sent whole: its own life is the calculator's once added, the number's when it never was)
            int st = blow_state(by, h->pad >> 8, h->dmg);
            if (st) {
                rt_log("coop: en: hit: player %d's %d life on %s %016llx is its blow %u's, %s", by, h->dmg, e->name, (unsigned long long)e->id.a, h->pad >> 8,
                       st == 1 ? "added to its hits: not taken again" : "still waiting: taken only if it is dropped");
                n_hits_taken++;
                break;
            }
            if (h->pad & 0xff)   // (passed on: its blow was not added where it was sent, and never reaches this game's hit list)
                rt_log("coop: en: hit: player %d's %d life of dropped blow %u taken from %s as a number (passed on by player %d)", by, h->dmg, h->pad >> 8, e->name, from);
        }
        e->pend_dmg += h->dmg, n_hits_taken++;
        break;
    }
    case ENM_DEATH: case ENM_DEATH_END: {
        const MDeath *d = (const MDeath *)m->d;
        if (m->len != (int)sizeof *d) break;
        // Only the game that runs the enemy states its death (a death was taken from any game, which let one kill or
        // free any enemy everywhere; code review, 2026-11-17).
        // (an enemy this game has no entry for yet is taken as stated: its tombstone keeps this game's spawner from
        // making it alive again; one stream per sender keeps a new owner's claim before its DEATH)
        int other_owner = 0;
        for (int i = 0; i < EN_N && !other_owner; i++) other_owner = en_tab[i].used && enid_eq(en_tab[i].id, d->id) && en_tab[i].owner != m->from;
        if (other_owner) break;
        if (m->type == ENM_DEATH_END && d->woke) {   // (a holder or reserve child woke for its next use: en_reserve_woke)
            for (int i = 0; i < EN_N; i++) {
                En *e = &en_tab[i];
                if (!e->used || !enid_eq(e->id, d->id) || e->owner != m->from || e->life != EN_DYING) continue;
                e->life = EN_LIVE, e->death_word = 0;
                if (e->cell >= 0) {
                    EnCell *c = &en_map[e->cell];
                    atomic_store(&c->dying, 0), atomic_store(&c->death_word, 0), atomic_store(&c->death_sig_frame, 0), atomic_store(&c->woke, 1), atomic_store(&c->part_dw_at, 0);
                    c->req_tries = 0;
                }
                en_log_own(e, "lives again", "its owner's holder or reserve child woke for its next use");
            }
            break;
        }
        if (d->id.b != EN_RT && d->id.b >= en_life_no()) en_tomb_add(d->id.a, d->id.b, 1);
        for (int i = 0; i < EN_N; i++) {
            En *e = &en_tab[i];
            if (!e->used || !enid_eq(e->id, d->id) || e->life == EN_UNSYNCED || e->owner != m->from) continue;
            if (m->type == ENM_DEATH) {   // a death is a fact, whoever states it (S 9.2)
                // (its word is kept for the copy's death request, checked as the game's table needs; a word that
                // fails the check is not used, and the death still is)
                if (dword_ok(d->dstate) && !e->death_word) e->death_word = d->dstate;
                if (e->life == EN_LIVE) e->life = EN_DYING, en_log_own(e, "dying", "its death was stated");
                if (e->cell >= 0) atomic_store(&en_map[e->cell].death_word, e->death_word), atomic_store(&en_map[e->cell].dying, 1), atomic_store(&en_map[e->cell].woke, 0);
            } else {
                // A copy whose death waits here at phase 3, or has not reached it, is given the signal on its own
                // thread once its entry is freed (death_signal_due, within 2 s); its owner's actor is gone, and its
                // Die action would otherwise run on here by itself. The phase it had now is in the line.
                char why[96];
                uint32_t w = 0;
                uint64_t dc = e->cell >= 0 && e->actor ? dc_of(e->actor) : 0;
                int ph = dc && coop_rd(dc + 0x20, &w, 4) && (w & 1) ? (int)((w >> 1) & 7) : -1;
                int held = e->cell >= 0 && e->owner != me && ph >= 0 && ph <= 3, cell = e->cell;
                if (held) atomic_store(&en_map[cell].death_sig_frame, coop_sess_frame_no() + 120);
                if (ph < 0) snprintf(why, sizeof why, "its owner's actor is gone; no death here");
                else snprintf(why, sizeof why, "its owner's actor is gone; its death here in phase %d", ph);
                en_log_own(e, "dead", why);
                en_entry_free(e);
                // A copy ends as its owner did: freed, its cell was this game's own again (EM_OWN), so its AI went on
                // in its last frames before the death removed it. In the survey's gate batch 8 a Zonau_Robot_Middle's
                // copy in B, its owner's actor gone at A's frame 5809, started a clip of its own at clock 0 and moved
                // 1.38 m in the two frames it was still drawn (build/gate8, B's frames 5597 and 5598). Its death under
                // way here, the cell stays a copy of no entry: put where it was last shown, its AI turned away, its
                // clips and pose its owner's last, until the death removes it; a phase 0 gives it back to this game
                // after the signal's 120 frames if it is still there.
                if (held && atomic_load(&en_map[cell].en) < 0 && atomic_load(&en_map[cell].state) == EM_OWN)
                    en_map[cell].end_hold = coop_sess_frame_no() + 120, en_map[cell].retry = 0, atomic_store(&en_map[cell].state, EM_COPY);
            }
        }
        break;
    }
    default: break;
    }
}

// A cell taken for a new actor (coop_enemy.c en_cell_fresh), before its state is stored: this file's per-actor state starts again.
void en_hit_cell_fresh(EnCell *m) {
    atomic_store(&m->hit_dmg, 0), atomic_store(&m->part_dw_at, 0), atomic_store(&m->kill_req, 0);
    m->put_done = 0, m->dc_saved = 0, m->req_tries = 0, m->hit_ns = 0;
    atomic_store(&m->death_word, 0), atomic_store(&m->death_sig_frame, 0), atomic_store(&m->orphan_made, 0), m->orphan_back = 0;   // (an earlier actor's: kept, a later enemy's Die would be cut short)
    atomic_store(&m->blow_ns, 0);
}

// What the hit's parts keep of an enemy's cell when its owner changes, in coop_enemy.c en_apply_owner's two halves around
// its store of the cell's new state. mine: this game runs it now.
void en_hit_owner_before(EnCell *gm) {
    // (the life last written to the actor as a copy is forgotten: kept, a game that became a copy again took the
    // difference to it for its own player's hit, sent it, and the enemy lost that life at every change of owner)
    gm->hp_written = 0;
}
void en_hit_owner_after(EnCell *gm, int mine) {
    if (!mine) atomic_store(&gm->orphan_frame, 0), atomic_store(&gm->orphan_made, 0);   // (another game's after all: its death is not this game's to end)
    if (mine) atomic_store(&gm->rag_end, 0);   // (its own again before the recovery came: its ragdoll is its own)
    if (mine) atomic_store(&gm->woke, 0);   // (a copy's mark: its own deaths are this game's now, en_reserve_prepared)
}
