// coop_autobuild.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int coop_ab_log_on(void);
int coop_autobuild_hook(Cpu *c, uint64_t addr);
void ci_fn(uint64_t a, const char *nm, uint32_t key, void *arg);
void coop_autobuild_seq_tests(Cpu *c);
void coop_autobuild_tick(Cpu *c, uint64_t me);

#ifdef __cplusplus
}
#endif
