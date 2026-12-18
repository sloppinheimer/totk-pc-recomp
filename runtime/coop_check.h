// coop_check.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_check_frame(Cpu *flock_cpu);
// coop_check.c (the mismatch checker's record, history/PLAN.md step 1)
// the mismatch checker's record
void coop_check_tick(Cpu *c, uint64_t me);
void coop_check_wild(uint64_t actor, uint32_t gen);
void coop_check_gait0(Cpu *c);
int coop_check_wild_name(const char *nm);
// at main+0x1bf20cc, any thread
void coop_check_arm(Cpu *c);
void coop_check_shot(uint64_t enemy, uint32_t key, int32_t idx, int copy, unsigned no, int d, const float p[3], const float aim[3], const float vel[3]);
void coop_check_charge(uint64_t enemy, uint64_t fruit, uint32_t key, int32_t idx, int copy, const char *ev, float rate);
void coop_check_shot_use(uint64_t S, uint64_t r);
extern __thread int coop_check_quiet;
void coop_check_emit(Cpu *c, int sound);
// 1 once, inside the emit coop_check_emit_made runs itself: the hook list it came from runs no hook again for it.
// coop_spawn.c tests this first on that address and coop_check_emit_made last.
int coop_check_emit_reentered(void);
int coop_check_emit_made(Cpu *c);
void coop_check_emit_end(Cpu *c);
void coop_check_reaction(uint64_t actor, const char *key);
void coop_check_equip(Cpu *c);
// the mismatch checker's record, before any is taken out
void coop_check_hits(uint64_t dc);
void coop_census_created(uint64_t actor);
void coop_census_created_far(uint64_t actor);
// the checker's census of every actor made near a Link
int coop_census_on(void);
void coop_census_strike(const float p[3], int own, int storm);
void coop_census_placed(const char *name, uint64_t hash, const float p[3], const char *why, const char *state, int answer, uint32_t rec, uint64_t occ, float after);
void coop_census_maker(uint64_t actor, int tag);
void coop_census_slept(uint64_t actor, const float p[3]);
// TOTK_COOP_TEST_NUDGE: a copy put where it is not
void coop_check_nudge(uint64_t actor, uint64_t key, float pos[3]);

#ifdef __cplusplus
}
#endif
