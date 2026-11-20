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

#include "cfg.h"

#include "coop_enemy.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

#define SEC 1000000000ull
#define FN_DEATH_REQ 0x1b4b738      // (death component, cause, second cause, flag)
#define FN_RAG_RECOVER 0x1bdf2b4    // (ragdoll component): the recovery start, facts/enemies.md 8
#define FN_RAG_STATE 0x1bdc9a0      // (ragdoll component, state): writes the state; the Recover module's end writes 0
#define FN_SET_DEAD 0x195321c       // (actor, flag): the placement stays away; flag bit 0 writes the save

typedef struct { Enid id; uint32_t epoch, serial; int32_t dmg; uint32_t pad; } MHit;
typedef struct { Enid id; uint32_t dstate; uint8_t kill, end, pad[2]; } MDeath;

static uint32_t n_hits_sent, n_hits_taken, n_hits_lost, n_deaths;

static uint64_t dc_of(uint64_t actor) { return coop_rd_ptr(en_comps(actor) + 0x1c8); }
static uint64_t hp_word(uint64_t actor) {
    uint64_t l = coop_rd_ptr(en_comps(actor) + 0x2f8), h = l ? coop_rd_ptr(l + 0x1830) : 0;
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
static void death_signal_due(uint64_t actor, EnCell *m, uint64_t dc) {
    uint32_t until = atomic_load_explicit(&m->death_sig_frame, memory_order_relaxed), w = 0;
    if (!until) return;
    // (only while the cell is bound to no entry, the copy freed at DEATH_END: bound again, the actor is an enemy of
    // the sync once more, owned here or a copy, and a death of its own is not to be cut; a review, 2026-11-17)
    if ((int32_t)(until - coop_sess_frame_no()) < 0 || atomic_load(&m->en) >= 0 || !dc || !coop_rd(dc + 0x20, &w, 4)) { atomic_store(&m->death_sig_frame, 0); return; }
    if (!(w & 1) || ((w >> 1) & 7) < 3) return;   // (not dying yet, or before its third phase: waited for)
    if ((w & 0xe) != 6) { atomic_store(&m->death_sig_frame, 0); return; }   // (past the third phase already: its own tick ends it)
    uint32_t to = (w & ~0xeu) | 8;
    if (!__atomic_compare_exchange_n((uint32_t *)(uintptr_t)(dc + 0x20), &w, to, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return;   // (the word changed under it: asked again next frame)
    atomic_store(&m->death_sig_frame, 0);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: death: the copy %llx, freed at its owner's end, is given the signal at phase 3", (unsigned long long)actor);
}

// ---- The actor's own thread ---------------------------------------------------------------------------------------------
void en_hit_leave(uint64_t actor, EnCell *m) {
    uint64_t dc = dc_of(actor);
    death_signal_due(actor, m, dc);
    uint32_t w = 0;
    uint16_t sw = 0;
    if (!dc || !m->dc_saved || !coop_rd(dc + 0x20, &w, 4) || !coop_rd(dc + 0x2c, &sw, 2)) { m->dc_saved = 0; return; }
    if (!(w & 1)) {   // alive: it makes its drops and takes requests as before; dying: the owner's death made the drops
        sw = (uint16_t)((sw & ~0x81u) | m->dc_bits);
        memcpy((void *)(uintptr_t)(dc + 0x2c), &sw, 2);
    }
    m->dc_saved = 0, m->req_tries = 0;
}

void en_hit_precalc(Cpu *c, uint64_t actor, EnCell *m, int off) {
    uint64_t dc = dc_of(actor);
    if (!off) death_signal_due(actor, m, dc);   // (a copy freed at its owner's DEATH_END: it thinks again)
    if (atomic_load_explicit(&m->flinch, memory_order_relaxed)) {   // a flinch not of this game's making: asked as the damage step asks
        // Not while the enemy lies in a full ragdoll (its ragdoll state [rag+0x20] 3): main+0x1bddcb0 takes a partial
        // request there too and turns the controller's follow back on, and the enemy was launched (10 m up in 0.1 s,
        // sliding at 30 to 66 m/s: four of four such pairs flew, no full or partial ragdoll alone did; research R28).
        uint64_t rag = coop_rd_ptr(en_comps(actor) + 0x3e8);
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
        uint64_t rag = coop_rd_ptr(en_comps(actor) + 0x3e8);
        int32_t rs = 0;
        if (rag && coop_rd(rag + 0x20, &rs, 4) && (rs == 3 || rs == 1)) {
            uint64_t x[31], sp = c->sp, pc = c->pc;
            memcpy(x, c->x, sizeof x);
            coop_guest_call(c, MOD_MAIN_BASE + FN_RAG_RECOVER, rag, 0, 0, 0);
            coop_guest_call(c, MOD_MAIN_BASE + FN_RAG_STATE, rag, 0, 0, 0);
            memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
            uint64_t g = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(en_comps(actor) + 0x40) + 0x18) + 0x18);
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
        if (atomic_load_explicit(&m->kill_req, memory_order_relaxed) && dc) {   // the owner's enemy lost its last life to another game's hit
            uint32_t w = 0;
            if (coop_rd(dc + 0x20, &w, 4) && !(w & 1) && m->req_tries < 120) {
                uint64_t x[31], sp = c->sp, pc = c->pc;
                memcpy(x, c->x, sizeof x);
                uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + FN_DEATH_REQ, dc, 0x10, 1, 0);
                memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
                if (!m->req_tries++) rt_log("coop: en: death: asked of this game's %llx at 0 life (the request answered %llu)", (unsigned long long)actor, (unsigned long long)(r & 1));
            } else atomic_store(&m->kill_req, 0), m->req_tries = 0;
        }
        if (atomic_load_explicit(&m->put_away, memory_order_relaxed) && !m->put_done) {
            uint32_t w = 0;
            int32_t ast = 0;
            m->put_done = 1;
            // (not one that is dying by itself; the delete only of a ready actor with its lock object, as coop_ctn.c part_delete)
            if ((!dc || (coop_rd(dc + 0x20, &w, 4) && !(w & 1))) && coop_rd(actor + COOP_ACTOR_STATE, &ast, 4) && ast >= 2 && ast <= 6 && coop_rd_ptr(actor + 0x1a8)) {
                uint64_t x[31], sp = c->sp, pc = c->pc;
                memcpy(x, c->x, sizeof x);
                coop_guest_call(c, MOD_MAIN_BASE + FN_SET_DEAD, actor, 1, 0, 0);
                uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, actor, 0, 0, 0);
                memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
                rt_log("coop: en: death: %llx stands at a placement whose enemy died in another game: put away (the delete answered %llu)", (unsigned long long)actor, (unsigned long long)(r & 1));
            }
        }
        return;
    }
    // A copy: its life is its owner's.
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
        // owner's again in this same frame, by the write below. (The game's tick still takes it for that one frame: what
        // applies element damage, L+0x1230 and the condition bits L+0x1780, is not read, so it is not stopped there.)
        // TOTK_COOP_EN_HOT_SEND=1 counts it as before.
        uint64_t coop_contact_kept_ns(uint64_t copy), coop_contact_link_blow_ns(void);
        int coop_elem_hot_recently(uint64_t actor);   // coop_elem.c
        static int hot_send = -1;
        if (hot_send < 0) { const char *v = cfg_get("TOTK_COOP_EN_HOT_SEND"); hot_send = v && *v == '1'; }
        // (for a hot copy only a contact kept on this copy is this player's: this Link's blow on anything, which counts
        // for an enemy's part such as a weak point, is near every burn tick in a fight)
        uint64_t now = en_now(), kn = coop_contact_kept_ns(actor);
        (void)coop_contact_link_blow_ns;
        int mine = kn && now >= kn && now - kn < 2 * SEC;
        if (!mine && !hot_send && coop_elem_hot_recently(actor)) {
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
    if (hp >= 0 && !en_test_skip('h')) hp_write(actor, hp), m->hp_written = hp;
    if (!dc) return;
    uint32_t w = 0, want = m->show_dstate;
    uint16_t sw = 0;
    if (!coop_rd(dc + 0x20, &w, 4) || !coop_rd(dc + 0x2c, &sw, 2)) return;
    if (!m->dc_saved) m->dc_saved = 1, m->dc_bits = (uint8_t)(sw & 0x81);
    if (!(w & 1) && (sw & 0x81) != 0x81 && !en_test_skip('d')) sw |= 0x81, memcpy((void *)(uintptr_t)(dc + 0x2c), &sw, 2);   // no drops, no request but this file's
    int dying = atomic_load_explicit(&m->dying, memory_order_relaxed) || (want & 1);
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
        uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + FN_DEATH_REQ, dc, cause, second, flag);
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
// and "player N's blow K took M life from X" are the hit ledger's (tools/coop/check.py). TOTK_COOP_EN_BLOW=0 sends the
// life number as before. Not covered: the Talus's ore, an actor of its own the enemy sync does not list, whose hits
// the Talus's damage step pulls in (R41): its blow is kept as before.
typedef struct { Enid id; uint32_t epoch, serial; float pose[7]; uint32_t pad; uint8_t e[0x1c0]; } MBlow;
uint64_t coop_player_standin(int net_id);   // coop_players.c
static PlatMutex blow_lk = PLAT_MUTEX_INIT;
static MBlow blow_q[8];
static int blow_qn;
static uint32_t blow_serial;
static int blow_on(void) {
    static int on = -1;
    if (on < 0) { const char *v = cfg_get("TOTK_COOP_EN_BLOW"); on = !(v && *v == '0'); }
    return on;
}
void coop_blow_out(uint64_t copy, uint64_t entry) {   // (a hit update's thread)
    if (!blow_on() || !coop_enemy_new()) return;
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
        b->id = en_tab[ei].id, b->epoch = en_tab[ei].epoch, b->serial = blow_serial;
        en_pose_of(copy, b->pose);
        coop_rd(entry, b->e, sizeof b->e);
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
    for (int k = 0; k < n; k++) {
        En *e = NULL;
        for (int i = 0; i < EN_N && !e; i++) if (en_tab[i].used && enid_eq(en_tab[i].id, q[k].id)) e = &en_tab[i];
        if (!e || e->epoch != q[k].epoch) continue;
        en_send(en_peer_id(e->owner), ENM_BLOW, &q[k], sizeof q[k]);
        uint32_t attr = 0;
        memcpy(&attr, q[k].e + 0x1b0, 4);
        rt_log("coop: en: hit: this player's blow on the copy of %s %016llx (blow %u): type %u, intensity %u, attributes %08x: sent whole to player %d", e->name,
               (unsigned long long)e->id.a, q[k].serial, q[k].e[0x90], q[k].e[0x91], attr, en_peer_id(e->owner));
    }
}
// (an owner's: the blows waiting for their enemy's hit update, those added and not yet cleared, and the life they took)
static struct { int used, from; uint32_t serial; int32_t dmg; Enid id; uint64_t dc, at_ns; float pose[7]; uint8_t e[0x1c0]; } blow_in[8];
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
static void blow_take(const MBlow *b, int from) {   // (the net tick)
    En *e = NULL;
    for (int i = 0; i < EN_N && !e; i++) if (en_tab[i].used && enid_eq(en_tab[i].id, b->id)) e = &en_tab[i];
    uint64_t me = coop_ctr_me();
    if (!e || e->owner != me || e->epoch != b->epoch || e->cell < 0 || e->life != EN_LIVE) {
        static int said;
        if (said++ < 20) rt_log("coop: en: hit: player %d's blow %u: not run here, not added", from, b->serial);
        return;
    }
    uint64_t dc = coop_rd_ptr(en_comps(e->actor) + 0x2f8);
    plat_mutex_lock(&blow_lk);
    int k = 0;
    for (; k < 8 && blow_in[k].used; k++) {}
    if (k < 8) {
        blow_in[k].used = 1, blow_in[k].from = from, blow_in[k].serial = b->serial, blow_in[k].dc = dc, blow_in[k].at_ns = en_now(), blow_in[k].dmg = 0, blow_in[k].id = b->id;
        atomic_fetch_add(&blow_waiting, 1);
        memcpy(blow_in[k].pose, b->pose, sizeof b->pose), memcpy(blow_in[k].e, b->e, sizeof b->e);
    }
    plat_mutex_unlock(&blow_lk);
    if (k == 8) rt_log("coop: en: hit: player %d's blow %u on %s dropped: 8 wait already", from, b->serial, e->name);
}
static void rot_of_q(const float q[4], float r[9]) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    r[0] = 1 - 2 * (y * y + z * z), r[1] = 2 * (x * y - z * w), r[2] = 2 * (x * z + y * w);
    r[3] = 2 * (x * y + z * w), r[4] = 1 - 2 * (x * x + z * z), r[5] = 2 * (y * z - x * w);
    r[6] = 2 * (x * z - y * w), r[7] = 2 * (y * z + x * w), r[8] = 1 - 2 * (x * x + y * y);
}
// v from the frame of pose a to the frame of pose b: a place (with the translation) or a direction
static void reframe(const float a[7], const float b[7], float v[3], int place) {
    float ra[9], rb[9], d[3], l[3];
    rot_of_q(a + 3, ra), rot_of_q(b + 3, rb);
    for (int k = 0; k < 3; k++) d[k] = v[k] - (place ? a[k] : 0);
    for (int k = 0; k < 3; k++) l[k] = ra[0 + k] * d[0] + ra[3 + k] * d[1] + ra[6 + k] * d[2];   // R_a^T d
    for (int k = 0; k < 3; k++) v[k] = rb[3 * k] * l[0] + rb[3 * k + 1] * l[1] + rb[3 * k + 2] * l[2] + (place ? b[k] : 0);
}
static uint64_t ref_of(uint64_t a) {   // an actor's reference object: [ref+0x40] the actor, [ref+0x48] its id
    uint32_t id = 0, rid = 0;
    if (!a || !coop_rd(a + 0x10, &id, 4)) return 0;
    for (int o = 0; o < 0x1000; o += 8) {
        uint64_t q = coop_rd_ptr(a + (uint64_t)o);
        if (q > 0x10000 && q != a && coop_rd_ptr(q + 0x40) == a && coop_rd(q + 0x48, &rid, 4) && rid == id) return q;
    }
    return 0;
}
static _Atomic int any;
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
    if (k >= 0 && en_now() - blow_in[k].at_ns > SEC) {
        rt_log("coop: en: hit: player %d's blow %u dropped: its enemy ran no hit update with room for it in 1 s%s", blow_in[k].from, blow_in[k].serial,
               blow_in[k].dmg ? "; its life is taken as a number" : "");
        if (blow_in[k].dmg && blow_fall_n < 8)
            blow_fall[blow_fall_n].from = blow_in[k].from, blow_fall[blow_fall_n].serial = blow_in[k].serial, blow_fall[blow_fall_n].dmg = blow_in[k].dmg, blow_fall[blow_fall_n++].id = blow_in[k].id;
        blow_in[k].used = 0, k = -1, atomic_fetch_sub(&blow_waiting, 1);
    }
    uint8_t e[0x1c0];
    float pose[7];
    int from = 0;
    uint32_t serial = 0;
    if (k >= 0) memcpy(e, blow_in[k].e, sizeof e), memcpy(pose, blow_in[k].pose, sizeof pose), from = blow_in[k].from, serial = blow_in[k].serial;
    plat_mutex_unlock(&blow_lk);
    if (k < 0) return;
    uint64_t a = coop_rd_ptr(dc + 0x198), base = list ? coop_rd_ptr(list + 0x10) : 0, sa = coop_player_standin(from), sref = ref_of(sa);
    int32_t cnt = 0, cap = 0;
    if (!a || !base || !coop_rd(list + 0x18, &cnt, 4) || !coop_rd(list + 8, &cap, 4) || cnt < 0 || cap <= 0) return;
    if (cnt >= cap || !sref) return;   // (no room, or no stand-in yet: tried again in the next update, up to 1 s)
    if (e[0x0a] == 1)
        for (int j = 0; j < cnt; j++) { uint8_t kd = 0; if (coop_rd(base + (uint64_t)j * 0x1c0 + 0x0a, &kd, 1) && kd == 1) return; }   // (the frame's damage entry is a native one: next frame)
    plat_mutex_lock(&blow_lk);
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
    memset(w + 0x18, 0, 8), memset(w + 0x28, 0, 8);    // the contact copies' first words (zero: none)
    memcpy(w + 0x90, e + 0x90, 4);
    memcpy(w + 0x96, e + 0x96, 0x1a);                  // +0x96..+0xaf
    memcpy(w + 0xbc, e + 0xbc, 0xe8);
    memcpy(w + 0x1b0, e + 0x1b0, 0x10);                // the attribute bits, the attack hash
    memcpy(w + 0x3c, e + 0x3c, 4);                     // its priority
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
    uint64_t body = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(en_comps(a) + 0x50) + 0x20) + 0x150);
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
           "its stand-in at %.2f %.2f %.2f moving %.2f %.2f %.2f, the enemy at %.2f %.2f %.2f), at %llu ms", from, serial,
           coop_actor_name(a, nm, sizeof nm), e[0x90], e[0x91], e[0x92], e[0x93], (unsigned long long)attr, cnt - 1, (unsigned long long)body, sp[0], sp[1], sp[2],
           sv[0], sv[1], sv[2], me7[0], me7[1], me7[2], (unsigned long long)(plat_now_ns() / 1000000));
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
    {   // (a blow dropped before it was added, whose number came: taken as a number, as before blows went whole)
        plat_mutex_lock(&blow_lk);
        int n = blow_fall_n;
        __typeof__(blow_fall[0]) f[8];
        memcpy(f, blow_fall, sizeof f), blow_fall_n = 0;
        plat_mutex_unlock(&blow_lk);
        for (int k = 0; k < n; k++)
            for (int i = 0; i < EN_N; i++)
                if (en_tab[i].used && enid_eq(en_tab[i].id, f[k].id) && en_tab[i].owner == me && en_tab[i].life == EN_LIVE) {
                    en_tab[i].pend_dmg += f[k].dmg;
                    rt_log("coop: en: hit: player %d's %d life of dropped blow %u taken from %s as a number", f[k].from, f[k].dmg, f[k].serial, en_tab[i].name);
                    break;
                }
    }
    {   // Test (TOTK_COOP_EN_TEST_KILL=<s>): that long after this game first ran an enemy, its one nearest this Link
        // loses all its life as if to another player's hit.
        static int at = -1, done;
        static uint64_t first_ns;
        if (at < 0) { const char *v = cfg_get("TOTK_COOP_EN_TEST_KILL"); at = v ? atoi(v) : 0; }
        uint64_t link = coop_player_actor();
        float lp[3];
        for (int i = 0; at && !done && link && coop_rd(link + COOP_ACTOR_POS, lp, 12) && i < EN_N; i++) {
            En *e = &en_tab[i];
            if (!e->used || e->owner != me || e->life != EN_LIVE || e->cell < 0) continue;
            if (!first_ns) first_ns = now;
            if (now - first_ns < (uint64_t)at * SEC) break;
            float dx = e->pose[0] - lp[0], dz = e->pose[2] - lp[2];
            if (dx * dx + dz * dz > 60.f * 60.f) continue;
            {   // (the nearest of them)
                int near = 0;
                for (int k = 0; k < EN_N && !near; k++) {
                    En *o = &en_tab[k];
                    float ox = o->pose[0] - lp[0], oz = o->pose[2] - lp[2];
                    near = k != i && o->used && o->owner == me && o->life == EN_LIVE && o->cell >= 0 && ox * ox + oz * oz < dx * dx + dz * dz;
                }
                if (near) continue;
            }
            e->pend_dmg += 100000, done = 1;
            rt_log("coop: en: test: %s %016llx is made to lose all its life", e->name, (unsigned long long)e->id.a);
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
            if (e->life == EN_DYING) atomic_store(&m->death_word, e->death_word), atomic_store(&m->dying, 1);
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
            // leave out says so on its line. TOTK_COOP_EN_TEST_SKIP=k turns the rule on (each such loss not sent), for
            // the run that settles it.
            uint64_t coop_contact_kept_ns(uint64_t copy), coop_contact_link_blow_ns(void);
            uint64_t kn = e->actor ? coop_contact_kept_ns(e->actor) : 0, lb = coop_contact_link_blow_ns();
            int kept = kn && now >= kn && now - kn < 2 * SEC, blow = lb && now >= lb && now - lb < 2 * SEC;
            // A copy's life lost while it burned, froze or carried a charge (coop_elem_hot_recently: given by its
            // owner's statement, as a copy's elements take no reaction here) with no blow of this player's: its
            // owner's game takes that element's damage itself, and sent it counted twice (the eighth survey's captain
            // construct, Lizalfos and Guard Bokoblin, each just after the element sync's "asks ... to ignite" or "to
            // freeze"). This player's own fire, ice or shock reaches the owner as an element request instead
            // (coop_elem.c react_forward). This narrows the `k` question, it does not close it: a blast or a fire
            // with no kept contact on a copy that burns is now unsent too, and whether those make a contact is not
            // read; check.py lists these lines against the owner's own loss. TOTK_COOP_EN_HOT_SEND=1 sends it as before.
            // (the blow went whole: the life it took is sent all the same, with the blow's number in pad's upper bits, and
            // the owner takes it only when that blow never reached its hit list; "Blows whole" above)
            uint32_t whole = 0;
            {
                uint64_t bn = atomic_load(&m->blow_ns);
                if (blow_on() && kept && bn && now >= bn && now - bn < 3 * SEC / 2) whole = atomic_load(&m->blow_serial);
            }
            int coop_elem_hot_recently(uint64_t actor);   // coop_elem.c
            static int hot_send = -1;
            if (hot_send < 0) { const char *v = cfg_get("TOTK_COOP_EN_HOT_SEND"); hot_send = v && *v == '1'; }
            if (!kept && !blow && !hot_send && e->actor && coop_elem_hot_recently(e->actor)) {
                static _Atomic int said_hot;
                if (atomic_fetch_add(&said_hot, 1) < 60)
                    rt_log("coop: en: hit: the copy of %s %016llx lost %d life burning, frozen or charged as its owner's, with no blow of this player's: its owner's game takes that damage, not sent", e->name, (unsigned long long)e->id.a, d);
                continue;
            }
            if (!kept && !blow && en_test_skip('k')) {
                static _Atomic int said_nk;
                if (atomic_fetch_add(&said_nk, 1) < 60)
                    rt_log("coop: en: hit: the copy of %s %016llx lost %d life with no blow of this player's in the 2 s before: not sent (TOTK_COOP_EN_TEST_SKIP=k)", e->name, (unsigned long long)e->id.a, d);
                continue;
            }
            MHit h = { e->id, e->epoch, ++e->hit_serial, d, whole << 8 };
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
        rt_log("coop: en: hits: %u sent to owners, %u taken from other players, %u not applied (not this game's enemy); %u deaths of this game's enemies", n_hits_sent, n_hits_taken, n_hits_lost, n_deaths);
    }
}

// ---- Messages (the net tick) ------------------------------------------------------------------------------------------------
// How a copy's blow on this game's Link ended (enemy-sync.md B.15), from the Link's hit update (coop_world.c): told
// to the copy's owner once per blow. An enemy is found by the attacker actor, or by what it holds or shot.
void coop_lock_wait(PlatMutex *m);   // coop_spawn.c
static _Atomic uint32_t n_out_sent, n_out_taken;
void coop_enemy_outcome(uint64_t attacker, int cls, uint32_t attack_id) {
    uint64_t coop_enemy_holder(uint64_t actor);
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
            uint64_t gb = coop_rd_ptr(en_comps(e->actor) + 0x268);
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
        // A hit that was on its way when the enemy changed owner: passed on to the game that runs it now (at most twice;
        // `pad` counts), so it is not lost. The new owner may be the game that sent it.
        if (e && e->owner != me && e->owner && e->life == EN_LIVE && h->dmg > 0 && h->dmg <= 100000 && (h->pad & 0xff) < 2) {
            MHit f = *h;
            f.pad++;
            en_send(en_peer_id(e->owner), ENM_HIT, &f, sizeof f);
            rt_log("coop: en: hit: a hit of %d on %s %016llx came here after its change of owner: passed on to the game that runs it", h->dmg, e->name, (unsigned long long)e->id.a);
            break;
        }
        if (!e || e->owner != me || e->life != EN_LIVE || h->dmg <= 0 || h->dmg > 100000) { n_hits_lost++; break; }
        e->hit_by = from, e->hit_by_ns = en_now();
        if (h->pad >> 8) {   // (a blow sent whole: its own life is the calculator's once added, the number's when it never was)
            int st = blow_state(from, h->pad >> 8, h->dmg);
            if (st) {
                rt_log("coop: en: hit: player %d's %d life on %s %016llx is its blow %u's, %s", from, h->dmg, e->name, (unsigned long long)e->id.a, h->pad >> 8,
                       st == 1 ? "added to its hits: not taken again" : "still waiting: taken only if it is dropped");
                n_hits_taken++;
                break;
            }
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
        if (d->id.b != EN_RT && d->id.b >= en_life_no()) en_tomb_add(d->id.a, d->id.b, 1);
        for (int i = 0; i < EN_N; i++) {
            En *e = &en_tab[i];
            if (!e->used || !enid_eq(e->id, d->id) || e->life == EN_UNSYNCED || e->owner != m->from) continue;
            if (m->type == ENM_DEATH) {   // a death is a fact, whoever states it (S 9.2)
                // (its word is kept for the copy's death request, checked as the game's table needs; a word that
                // fails the check is not used, and the death still is)
                if (dword_ok(d->dstate) && !e->death_word) e->death_word = d->dstate;
                if (e->life == EN_LIVE) e->life = EN_DYING, en_log_own(e, "dying", "its death was stated");
                if (e->cell >= 0) atomic_store(&en_map[e->cell].death_word, e->death_word), atomic_store(&en_map[e->cell].dying, 1);
            } else {
                // A copy whose death waits here at phase 3, or has not reached it, is given the signal on its own
                // thread once its entry is freed (death_signal_due, within 2 s); its owner's actor is gone, and its
                // Die action would otherwise run on here by itself. The phase it had now is in the line.
                char why[96];
                uint32_t w = 0;
                uint64_t dc = e->cell >= 0 && e->actor ? dc_of(e->actor) : 0;
                int ph = dc && coop_rd(dc + 0x20, &w, 4) && (w & 1) ? (int)((w >> 1) & 7) : -1;
                if (e->cell >= 0 && e->owner != me && ph >= 0 && ph <= 3) atomic_store(&en_map[e->cell].death_sig_frame, coop_sess_frame_no() + 120);
                if (ph < 0) snprintf(why, sizeof why, "its owner's actor is gone; no death here");
                else snprintf(why, sizeof why, "its owner's actor is gone; its death here in phase %d", ph);
                en_log_own(e, "dead", why);
                en_entry_free(e);
            }
        }
        break;
    }
    default: break;
    }
}
