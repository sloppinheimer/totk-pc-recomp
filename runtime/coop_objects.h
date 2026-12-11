// coop_objects.c: what it gives other files.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int coop_link_arrow_user(uint64_t user);
// paired with the owner's object of it when that comes
void coop_obj_adoptable(uint64_t a);
// this code's delete, not told to the others as destroyed
void coop_deleted_here(uint64_t a);
int coop_my_arrow_fuse(uint64_t a, char *name, size_t n);
// an actor that is an entity now (the tick's tables)
void coop_obj_entity(uint64_t actor);
// the mirror's own test of "made by this game"
int coop_obj_made_here(uint64_t actor);
// a name the object mirror sends
int coop_players_obj_sent_name(const char *nm);
int coop_is_copy(uint64_t a);
// a tree, crate, barrel, ore deposit or breakable boulder
int coop_obj_breakable(const char *nm);
void coop_players_death_seen(uint64_t a, uint32_t kind);
int coop_obj_name_sent(const char *nm);
int coop_obj_ident(uint64_t a, int *owner, uint32_t *id);
void coop_players_follow_release(Cpu *c, uint64_t a);
int coop_players_others_object(uint64_t a);
void coop_players_drop_deleted(uint64_t a, uint32_t reason, int ours);
void coop_left_make(const char *name, const float pos[3], uint64_t w, uint32_t n, int owner);
int coop_left_listed(int from, const char *name, const float p[3], float m, int ticks);
// an object of this game's, unloaded here and not yet another's
int coop_away_has(uint32_t id);
int coop_own_sent_objects(uint64_t *out, int max);
// this game's made object of that name
uint64_t coop_made_named(const char *nm);
// another game's, its copy here
uint64_t coop_mirror_named(const char *nm, const float p[3], float m);
// this game's drop n was picked up or broken
int coop_drop_taken(uint32_t n);
uint64_t coop_left_world(void);
uint64_t coop_obj_find(int owner, uint32_t id, const char *name);
void coop_players_made_object(uint64_t actor, const char *name, const float pos[3]);

#ifdef __cplusplus
}
#endif
