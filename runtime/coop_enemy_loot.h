// coop_enemy_loot.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

void coop_enemy_loot_note_auto(const char *nm, const float at[3], uint64_t cell);
void coop_enemy_loot_bind(uint64_t a, const char *nm);
void coop_enemy_loot_yield(const char *by, const float at[3], int from);
int coop_enemy_loot_made(uint64_t a, uint32_t id);
void coop_enemy_loot_audit(FILE *f);
void coop_enemy_loot_create(Cpu *c);
void coop_enemy_loot_note_drop(const char *nm, uint64_t dropper, const float at[3]);
void coop_enemy_loot_bound(void (*fn)(uint64_t a, void *arg), void *arg);
// an item the auto placement made waits for its actor
int coop_enemy_loot_binding(void);
// a noted drop's reason, for its record
void coop_enemy_loot_refused(uint64_t a, const char *nm, const char *why);
void coop_enemy_loot_adopt(uint64_t a);
void coop_enemy_loot_held(uint64_t a, uint32_t id, const char *nm, const char *holder);
int coop_enemy_loot_take(uint64_t a, const char *nm, int first);
int coop_enemy_loot_letgo(uint64_t w, const char *by, const float at[3], int thrown);
int coop_enemy_loot_thrown(uint64_t a);
int en_loot_hook(Cpu *c, uint64_t off);
// this game's own flying copy, gone when it rests
void en_loot_thrown(uint64_t actor);
// (a thing a copy threw breaks as its owner's does: coop_enemy_loot.c)
int coop_enemy_loot_thrown_hold(uint64_t a, uint32_t kind);
// (what an enemy's copy threw and has struck something: coop_enemy_loot.c "A thrown thing breaks once")
int coop_enemy_loot_thrown_spent(uint64_t a);
void coop_enemy_loot_thrown_tick(Cpu *c);
// (what an enemy's copy threw here: its owner's broke)
// (the thing a copy threw here is that one)
int coop_enemy_loot_thrown_word(Cpu *c, const char *name, const float at[3]);
void en_loot_phase0(Cpu *c);
int coop_enemy_loot_noted(uint64_t a, const char *nm);
int coop_enemy_loot_ours(uint64_t a, const char *nm);

#ifdef __cplusplus
}
#endif
