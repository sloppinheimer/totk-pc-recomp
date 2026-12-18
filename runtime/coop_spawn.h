// coop_spawn.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"
#include "platform/platform.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_tick(struct Cpu *c);
void coop_fn_hit(uint64_t addr, uint64_t lr, uint64_t x0);
void coop_fn_args(uint64_t addr, Cpu *c);
// the controller lock (below)
void coop_ctl_enter(void);
void coop_ctl_leave(void);
// 0 skips this fault (the camera-only watch)
// waits without holding the caller's core
void coop_lock_wait(PlatMutex *m);
int64_t coop_ultrahand_held_us(void);   // the world time (us) this Link last held something with Ultrahand
// the Ultrahand beam's lock (beam_hook): taken around a stand-in's beam (coop_standin_beam.c)
void coop_beam_lock(void);
void coop_beam_unlock(void);

#ifdef __cplusplus
}
#endif
