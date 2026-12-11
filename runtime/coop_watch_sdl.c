// The co-op read watchpoint is Windows-only (coop_watch_win.c).
#include <stdint.h>
#include "coop_watch_win.h"
int coop_watch_arm(uint64_t addr, uint64_t len, int writes_only) { (void)addr, (void)len, (void)writes_only; return 0; }
void coop_watch_disarm(void) {}
void coop_hide_console(void) {}
