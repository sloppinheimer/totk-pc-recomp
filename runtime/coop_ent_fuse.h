// coop_ent_fuse.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

// the kinds whose every way of acting here is held back
int coop_fuse_dev_shown(const char *nm);
// this thread runs a node of a device a stand-in has fused
extern __thread int coop_fuse_in_node;
int coop_fuse_emitter_hook(Cpu *c);
int coop_fuse_shot_going(uint64_t w);
void coop_fuse_onoff_seen(Cpu *c, uint64_t node, uint64_t actor);
void coop_fuse_tick(Cpu *c);
int coop_fuse_arm_hook(Cpu *c);
int coop_fuse_may_shoot(uint64_t actor);
int coop_fuse_node_hook(Cpu *c);
void coop_fuse_struck_rec(uint64_t victim, uint64_t by, uint64_t w);

#ifdef __cplusplus
}
#endif
