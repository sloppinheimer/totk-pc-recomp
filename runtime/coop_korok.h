// coop_korok.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "cpu.h"
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

int coop_korok_msg(const CoopCtrMsg *m);
int coop_korok_left(const char *nm, const float p[3], int made);
int coop_korok_piece(const char *nm, const float p[3]);
int coop_korok_left_of(uint64_t actor, const char *nm, const float p[3], int made);
void coop_korok_audit(FILE *f);
void coop_korok_burst(int id);
void en_korok_phase0(Cpu *c);

#ifdef __cplusplus
}
#endif
