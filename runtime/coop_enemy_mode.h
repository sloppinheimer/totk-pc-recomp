// coop_enemy_mode.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_enemy.h"

#ifdef __cplusplus
extern "C" {
#endif

// (the owner) before an offer of e: its mode now
void en_mode_offer(const En *e);
int en_mode_on(void);
// (the owner) its enemies' modes stated
void en_mode_phase0(void);
void en_mode_take(const En *e, const void *d, int len);
// (a take-over) the mode last stated for en_tab[ei]
void en_mode_write(uint64_t actor, int ei, const char *why);

#ifdef __cplusplus
}
#endif
