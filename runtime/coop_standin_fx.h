// coop_standin_fx.c: what it gives other files.
#pragma once
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int coop_linkfx_emit(Cpu *c);
int coop_linkfx_msg(int from, int type, const void *d, int len);
void lfx_owner_tick(void);   // (phase 0: the user pointers the hook compares)
void lfx_standin_tick(Cpu *c);   // (each tick: the owners' events made and ended on their stand-ins)

#ifdef __cplusplus
}
#endif
