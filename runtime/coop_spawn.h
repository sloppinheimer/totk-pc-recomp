// coop_spawn.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"
#include "platform/platform.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_tick(struct Cpu *c);
void coop_test_spawn_again(void);
uint64_t coop_spawn_test_foe(void);
void coop_fn_hit(uint64_t addr, uint64_t lr, uint64_t x0);
void coop_fn_args(uint64_t addr, Cpu *c);
// the controller lock (below)
void coop_ctl_enter(void);
void coop_ctl_leave(void);
// 0 skips this fault (the camera-only watch)
int coop_watch_counts(void);
// waits without holding the caller's core
void coop_lock_wait(PlatMutex *m);
extern _Atomic int64_t coop_ultrahand_hold_us;

#ifdef __cplusplus
}
#endif
