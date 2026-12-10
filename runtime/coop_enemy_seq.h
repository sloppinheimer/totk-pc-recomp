// coop_enemy_seq.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_enemy.h"
#include "cpu.h"
#include "simd.h"

#ifdef __cplusplus
extern "C" {
#endif

void en_seq_take_arm(int cell);
void en_seq_stream_owner(int cell, Enid id);
void en_seq_cell_reset(int cell);
void en_seq_stream_copy(int cell, Enid id, int owner_peer, int64_t T);
// a node's file, the FNV-1a of its name
uint32_t en_seq_file_of(uint64_t node);
int en_seq_hook(Cpu *c);
void en_seq_counts(char *out, int n);

#ifdef __cplusplus
}
#endif
