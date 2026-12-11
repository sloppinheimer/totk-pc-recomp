// coop_enemy_hit.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int en_reserve_woke(En *e);
// life, death and the put-away on the actor's thread
void en_hit_precalc(Cpu *c, uint64_t actor, EnCell *m, int off);
// a copy thinks again: its death switches as they were
void en_hit_leave(uint64_t actor, EnCell *m);
// A cell's actor put away at its next pre-calc (en_hit_precalc), done: its placement's dead call already made (1) or
// to be made there (0, tombed). And a freed cell still this game's own held as a copy of no entry for 120 frames.
static inline void en_hit_put_away(EnCell *m, int done) { m->put_done = (uint8_t)done, atomic_store(&m->put_away, 1); }
void en_hit_hold_freed(int cell);
void en_hit_end_hold(Cpu *c, uint64_t actor, EnCell *m);
void en_orphan_take(En *e, int made);
// a prepare here woke that Shooter child for its next use (coop_enemy_hit.c)
void en_reserve_prepared(uint64_t child);
// the owner's: its actor is gone after its death
void en_dead(En *e, const char *why);
void en_blow_verdict(Cpu *c, uint64_t dc);
void coop_blow_out(uint64_t copy, uint64_t entry);
// a blow sent whole waits here for that enemy, or its life is not yet taken
int en_blow_owed(Enid id, uint64_t actor);
// this game gave e up: what it owed goes to its new owner
void en_hit_hand_over(En *e);
void en_hit_owner_changed(En *e, uint64_t was, uint64_t owner);   // an owner change, after its state is stored: the hits across it
void en_hit_cell_fresh(EnCell *m);          // a cell taken for a new actor: this file's per-actor state starts again
void en_hit_owner_before(EnCell *gm);             // an owner change, before its state is stored:
void en_hit_owner_after(EnCell *gm, int mine);   // and after (coop_enemy.c en_apply_owner)
void en_hit_msg(const CoopCtrMsg *m, int from);
// another player's blows on this game's enemy, whole
void coop_blow_add(Cpu *c, uint64_t dc);
// the offers wait for it (TOTK_COOP_EN_TEST_BLOW_WAIT ...,nohold: not)
int en_blow_hold_on(void);
void en_hsm_copy(uint64_t actor, EnCell *m);
// coop_enemy_hit.c
// hits sent and applied, deaths seen
void en_hit_phase0(void);
void coop_enemy_outcome(uint64_t attacker, int cls, uint32_t attack_id);

#ifdef __cplusplus
}
#endif
