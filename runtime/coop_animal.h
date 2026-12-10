// coop_animal.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_an_flock_sent(const En *e, uint32_t bytes);
int coop_an_entry(const En *e);
int coop_an_near_link(const float p[3], float r);
void coop_an_insect_seen(int in);
void coop_an_plan(void);
void coop_an_sent(const En *e, uint32_t bytes);
int coop_an_due(const En *e, uint32_t frame, uint64_t now, float d2);
void coop_an_mount_sent(uint32_t bytes);
void coop_an_forget(int i);
int coop_an_driver_hook(Cpu *c);
void coop_an_second(void);
// an animal gone without dying
int coop_an_msg(const CoopCtrMsg *msg, int from);
int coop_an_ai_delete(uint64_t actor, uint64_t reason, uint64_t ret_off);
int coop_an_horse_delete(uint64_t actor, uint64_t ret_off, uint64_t ret2_off);
int coop_an_leaving(const En *e);
void coop_an_end_near(En *e, float d);
void coop_an_standin_terror(Cpu *c);
void coop_an_caught(uint64_t a);

#ifdef __cplusplus
}
#endif
