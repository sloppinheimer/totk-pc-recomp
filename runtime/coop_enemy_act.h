// coop_enemy_act.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "cpu.h"

// An action verb (a request's +0x28 or +0x4c): None, and Wait (the verb a copy is asked for to leave its root).
#define VERB_NONE 0x11c
#define VERB_WAIT 40

#ifdef __cplusplus
extern "C" {
#endif

// (an engine function an action ends in: skipped with the game's own "nothing done")
// an engine call that action ends in, refused
int en_act_refuse(Cpu *c, uint64_t off);
#define FN_PLAY 0x4dc628   // an animation slot's play (request, mode)
int en_act_hook(Cpu *c, uint64_t off);   // en_copy_hook's action part: the answer, or -1 to go on
int en_act_replaces(uint64_t actor);
// What a copy's own node started (a copy that runs its owner's action, B.41): the stated emit of the same key is then
// not made a second time. One entry an emit, used up by the stated one it answers; an entry not asked for in three
// seconds is forgotten.
// the copy whose action request the mod is making
// the create request refuses a create under a copy's action
extern __thread uint64_t tl_act_actor;
int en_form_index(const char *f);
const char *en_form_name(int i);
int en_act_has(int cell);
int en_form_text(uint64_t actor, char out[32]);
void en_act_stream_copy(int cell, Enid id, uint64_t owner_inc, int owner_peer);
int en_act_msg(const CoopCtrMsg *m);
int en_act_precalc(Cpu *c, uint64_t actor, EnCell *m);
int en_act_tick_seen(uint64_t node);
void en_act_owner(Cpu *c);
int en_act_cct_read(uint64_t actor, uint8_t *idx, float vel[3]);
int en_act_cct_rot(uint64_t actor);
int en_act_cct_rot_dump(uint64_t actor, char *out, int n);
void en_act_cct_put(Cpu *c, uint64_t actor, EnCell *m);
int en_act_ground_read(uint64_t actor, uint32_t out[3]);
void en_act_cct_phase(uint64_t actor);
int en_act_cct_phases(void);
int en_act_cct_phase_any(void);
void en_act_cct_phase_seen(void);
// (its landing and its speed, as its foot component reads them)
void en_act_job_phase(uint64_t actor);
void en_form_give(Cpu *c, uint64_t actor, const char *want);
// its action queues (the old actor's requests) let go of
void en_act_cell_fresh(EnCell *m);          // a cell taken for a new actor: its requests and told mark start again
void en_act_forget(int cell);
void en_act_leave(Cpu *c, uint64_t actor, EnCell *m);
int en_appear_hook(Cpu *c);

#ifdef __cplusplus
}
#endif
