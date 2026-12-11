// coop_watch_win.c: what it gives other files.
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int coop_watch_arm(uint64_t addr, uint64_t len, int writes_only);   // writes_only: reads of the range not counted
void coop_watch_disarm(void);
void coop_hide_console(void);

#ifdef __cplusplus
}
#endif
