// coop_enemy_shot.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int en_eu_prep_hook(Cpu *c, EnCell *m, int off);
// a copy makes the stated calls on its own records
void en_shot_precalc(Cpu *c, uint64_t actor, EnCell *m);
void en_shot_owned_precalc(Cpu *c, uint64_t actor, EnCell *m);   // (an enemy run here: its old owner's prepare at a hand-over)
int en_shot_dragon_hook(Cpu *c, uint64_t off, uint64_t actor);
void en_shot_dragon_replay(Cpu *c, int di, uint64_t actor);
void en_shs_precalc(Cpu *c, uint64_t actor, EnCell *m);
// (of a copy here: its own call refused, coop_enemy_shot.c)
int en_shot_copy_hook(Cpu *c, uint64_t off, EnCell *m);
int en_shot_early_hook(Cpu *c, uint64_t off);   // a prepare of an enemy no game runs yet: made, and kept for its copies
void en_foreign_scan(const char *what, const uint8_t *p, int n, int skip);
void en_eu_force(Cpu *c);
// (an enemy's arrow fruit is its enemy's in each game: coop_enemy_shot.c)
int coop_enemy_arrow_fruit(uint64_t a);
uint64_t coop_enemy_fruit_maker(uint64_t a);
int en_shot_msg(const CoopCtrMsg *m, int from);
int en_shs_hook(Cpu *c, uint64_t off);
// a prepare or a shoot of an enemy this game runs: made here and captured
int en_shot_hook(Cpu *c, uint64_t off, EnCell *m);
void en_shot_dragon_counts(uint32_t out[4]);
// the time this game shows a peer at, this frame
void en_shot_T(int id, int64_t t);
// the time on the owner's clock this game shows it at, 0 not known
int64_t en_shot_T_of(int id);
void coop_recall_follow(Cpu *c);
int coop_enemy_recalled_here(uint64_t a);
int coop_enemy_recall_followed(uint64_t a);
void en_shot_phase0(void);
int coop_enemy_shot_mirror(uint64_t proj);
// the record of an enemy's own Shooter whose projectile proj is (1 found), and the live projectile of such a record (0 none)
int coop_enemy_shot_rec(uint64_t enemy, uint64_t proj, uint32_t *key, int32_t *idx);
uint64_t coop_enemy_shot_proj(uint64_t enemy, uint32_t key, int32_t idx);
int en_shot_end_held(Cpu *c, uint64_t actor, const char *why);
int en_shs_msg(const CoopCtrMsg *m);
int coop_enemy_shots_held(uint64_t enemy, char names[][40], uint8_t st[], float pos[][3], uint8_t hid[], int max);
int coop_enemy_shots_held_actor(uint64_t enemy, const char *name, uint64_t *out);
int en_aim_msg(const CoopCtrMsg *m);
void en_aim_precalc(Cpu *c, uint64_t actor, EnCell *m);
int en_flux_hook(Cpu *c, uint64_t off);
void en_flux_precalc(Cpu *c, uint64_t actor, EnCell *m);
int en_flux_msg(const CoopCtrMsg *m);

#ifdef __cplusplus
}
#endif
