// What the world rolls around each player, made once for players together (coop_roll.c).
#pragma once
#include "cpu.h"

int en_roll_confirm(Cpu *c);
void coop_enemy_roll_create(Cpu *c);
void coop_sky_copy_came(void);
int coop_sky_mgr_hook(Cpu *c);
void coop_sky_create(Cpu *c);
// the stars' sync: these reach the game only while it is on
void coop_star_copy_came(void);
int coop_star_roll_hook(Cpu *c);
int coop_star_choose_hook(Cpu *c);
void coop_star_create(Cpu *c);
