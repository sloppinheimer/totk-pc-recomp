// coop_ent_rec.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_ent.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

extern Op ops[OP_N];
// max(game group count, our union) of its island
int rec_part_count(Cpu *c, Ent *e);
// an operation of this game touches e's island
int rec_op_open_for(const Ent *e);
// the break message; read back by the caller
int rec_break(Cpu *c, const Bond *b);
int coop_ent_bond_capture(void);
void coop_ent_bond_captured(uint64_t edge);
int rec_make(Cpu *c, Ent *a, uint8_t sa, Ent *b, uint8_t sb, const float rel[12], uint8_t *why);
void rec_pass(Cpu *c);
// the strain fields stay as they are (S 7.6)
void rec_owned_now(Cpu *c, Ent **members, int n);
void rec_glue_made(Cpu *c, const Ev *ev);
// an owned-foreign edge with no operation
void rec_edge_found(Cpu *c, const Bond *b);
void rec_bond_req(Cpu *c, const CoopCtrMsg *m);
void rec_bond_ans(Cpu *c, const CoopCtrMsg *m, int ack);
// step 7: operations, requests in service
void rec_ops(Cpu *c);
int coop_ent_strand_hook(Cpu *c, uint64_t off);

#ifdef __cplusplus
}
#endif
