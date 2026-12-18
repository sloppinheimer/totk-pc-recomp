// coop_enemy_held.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"
#include "coop_enemy.h"

void en_held_rebuild(void);
void en_held_add(uint64_t actor, uint64_t holder);
void en_held_keep_blocks(uint64_t construct);
uint64_t coop_enemy_block_holder(uint64_t actor);
uint64_t coop_enemy_holder(uint64_t actor);
int coop_eq_slot_own(uint64_t eu, int s, uint64_t w);
int coop_enemy_in_hand(uint64_t actor, uint64_t enemy);
int coop_enemy_holds(uint64_t actor);
int coop_enemy_young_near(const float p[3], float m);
int coop_test_name_match(const char *nm, const char *pat, size_t n);
uint64_t coop_enemy_nearest_named(const float p[3], const char *prefixes, float max_m, float max_up, float out[3], float *above);
int coop_enemy_list_named(const char *prefix, uint64_t *out, int max);
