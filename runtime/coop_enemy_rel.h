// coop_enemy_rel.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_net.h"
#include "coop_state.h"
#include "cpu.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int coop_enemy_wp_gone(CoopObj *out, int max);
void coop_enemy_wp_apply(const CoopObj *o, int from);
// a holder, reserve or Shooter child's relation key
uint32_t coop_enemy_rel_key(uint64_t child);
// an Evermean's, whose tree stands here
int coop_enemy_rel_dummy_key(uint32_t key);
void en_rel_phase0(void);
void en_rel_session_end(void);   // (the net tick, under en_lock, at a session's end: the keyed weak points' sets and claims let go of)
void en_rel_idle(void);          // (phase 0 with no session, under en_lock: the no-drops bits the keyed watch set, given back)
uint64_t coop_enemy_rel_holder_parent(uint64_t child, char *kn, size_t n);
uint64_t coop_enemy_rel_holder_child(uint64_t parent, const char *kname, uint32_t *key);
int coop_enemy_rel_holder_children(uint64_t parent, const char *kname, uint64_t *out, uint32_t *keys, uint32_t *idx, char (*kn)[32], int max);
uint64_t coop_enemy_rel_holder_entry(uint64_t parent, const char *kname, uint32_t idx, uint64_t child);
int coop_enemy_rel_derived(uint64_t child);
int coop_enemy_rel_pool_key(uint32_t key);
int coop_enemy_rel_key_known(uint32_t key);
int coop_enemy_rel_list(uint64_t *child, uint32_t *key, uint64_t *parent, int max);
uint64_t coop_enemy_rel_child(uint32_t key);
int coop_enemy_rel_reserve(uint64_t child);
int coop_enemy_rel_parent(uint64_t child, uint64_t *pa, uint32_t *pb);
int en_holdkid_own(uint64_t actor, uint64_t body);
int en_holdkid_hook(Cpu *c, int del);
// its holder children made by its graph, told
void en_holdkid_owned(uint64_t actor, EnCell *m);
int en_holdkid_msg(const CoopCtrMsg *m);
int en_wpk_msg(const CoopCtrMsg *m);   // (the enemy reader: a keyed weak point's claim or broken set, ENM_WPK)
void en_holdkid_copy(Cpu *c, uint64_t actor, EnCell *m);

#ifdef __cplusplus
}
#endif
