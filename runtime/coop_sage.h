// coop_sage.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "cpu.h"
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

int coop_sage_node_tick(uint64_t node);
int coop_sage_follow_hook(Cpu *c);
void sfx_owner_users(const uint64_t *mine);
int coop_sage_is_copy(uint64_t actor);
int coop_sage_msg(const CoopCtrMsg *msg);
int sfx_msg(int id, const void *d, int len);
int coop_sage_calc(Cpu *c, uint64_t actor);
void coop_sage_turned(void);
int coop_sage_emit(Cpu *c);
void coop_sage_audit(FILE *f, Cpu *c);
void coop_sage_tick(Cpu *c, uint64_t me);

#ifdef __cplusplus
}
#endif
