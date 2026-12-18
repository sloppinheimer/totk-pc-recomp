// coop_enemy_pose.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "cpu.h"
#include "simd.h"

#ifdef __cplusplus
extern "C" {
#endif

int en_pose_bone_at(int cell, uint64_t actor, int bone, float rel[12]);
int en_pose_push(Cpu *c);
double coop_enemy_pose_shown_at(uint64_t a);
int coop_actor_bones3(uint64_t a, float out[9], int *nb);
int en_pose_phase(Cpu *c, uint64_t addr);
int coop_enemy_pose_probe(uint64_t a, float out[24]);
int coop_enemy_nearest_bone(uint64_t a, const float p[3], float *dist, float b0w[3]);
int coop_enemy_frame_of(uint64_t a, int bone, int unit_ix, float out[12]);   // a bone's final in a model unit, three rows of four (coop_enemy_pose.c)
int coop_enemy_bone_frame(uint64_t a, int bone, float pos[3], float xaxis[3]);
int coop_enemy_front_point(uint64_t a, float out[3]);
int coop_enemy_drawn(uint64_t a, float br[3][3], float b0off[3]);
int coop_enemy_bone_local(uint64_t a, int bone, float t[3], float s[3]);   // a bone's parent-local translation and scale
int en_kack_ref(int ei, int kind, const uint16_t *ids, const uint8_t *ok, uint32_t epoch);
void en_pose_T(int cell, int64_t T);
int64_t en_pose_T_of(int cell);
int en_track_hook(Cpu *c, uint64_t off);
int en_pose_weapon_hook(Cpu *c, uint64_t addr);
void en_pose_phase0(void);
int en_kack_say(int ei, uint32_t epoch, char *out, int max);
int en_bone_req_read(uint64_t actor, float out[16]);
void en_look_cell_reset(int cell);
int coop_enemy_look_get(int cell, uint8_t b[EN_LK_N], int16_t q[EN_LK_N][4]);
void coop_enemy_look_set(int cell, const EnState *a, const EnState *b, float f);
void coop_enemy_look_counts(int cell, uint32_t out[3]);
int coop_enemy_phase_diag(uint64_t a, uint32_t out[4], float put5[3], float r3[3]);
int en_pose_phys_hook(Cpu *c);
int en_pose_target(Cpu *c);
void en_pose_copy_precalc(uint64_t actor, EnCell *m);

#ifdef __cplusplus
}
#endif
