// coop_standin_anim.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_net.h"
#include "coop_state.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

int coop_anim_slots(uint64_t actor, uint16_t *idx, float *w, int max);
void coop_anim_pack(uint64_t me, CoopAnim *out);
void coop_anim_pack_k(uint64_t actor, CoopAnim *out, int k);
void coop_anim_apply(Cpu *c, uint64_t standin, const CoopAnim *in, int64_t age_ns);
void coop_anim_masks_apply(uint64_t standin, const CoopMask *in);
void coop_anim_masks_pack(uint64_t me, const CoopAnim *anim, CoopMask *out);
int coop_blur_hook(Cpu *c, uint64_t addr);
void coop_blur_pack(Cpu *c, uint64_t me, NetState *st);
void coop_blur_apply(uint64_t standin, const NetState *st, uint64_t age_ns);

#ifdef __cplusplus
}
#endif
