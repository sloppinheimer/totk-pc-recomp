// coop_ent_log.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

const char *coop_ent_label(uint64_t actor, char *buf, int n);
// the tester's marks so far
int coop_ent_log_mark(void);
// the tester's mark was pressed: a line at once, beside the second's
int coop_ent_log_take_mark(void);
void coop_ent_log_tick(Cpu *c, uint64_t me);

#ifdef __cplusplus
}
#endif
