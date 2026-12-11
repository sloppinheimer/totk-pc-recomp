// coop_enemy_view.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"
#include "coop_enemy.h"

void en_seen_tick(Cpu *c, uint64_t actor, EnCell *m);
int en_view_calc(Cpu *c);
extern _Atomic uint32_t en_view_place_asked, en_view_place_yes;   // the places in a view asked, and said yes (the audit line)
