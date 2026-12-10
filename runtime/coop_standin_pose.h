// coop_standin_pose.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_net.h"

#ifdef __cplusplus
extern "C" {
#endif

int16_t coop_pose_q16(float v, float scale);
void coop_puppet_tick(uint64_t me);
int coop_standin_put_pose(uint64_t skel, int id);
void coop_link_pose_wire_say(void);
int coop_puppet_is_co_skeleton(uint64_t skel);
void coop_pose_w_of(const float *m, float A[3][3], float t[3]);
int coop_pose_inv3(const float a[3][3], float o[3][3]);
float coop_pose_fk_error(const float (*w)[16], const float (*rec)[24], int i, int p);
// proxy mode sends this Link's final local records
void coop_proxy_pack_mine(uint64_t me);
// pose out / a player's pose in
int coop_puppet_before_writer(uint64_t pose, uint64_t skel);
uint32_t coop_link_pose_held(LinkPoseWire *lw, int id);
LinkPoseWire *coop_link_pose_new(void);
void coop_link_pose_free(LinkPoseWire *w);
int coop_link_pose_encode(LinkPoseWire *lw, const uint8_t *in, int len, uint8_t *out, int max, int force_key, const uint32_t *reps, int nreps);
int coop_link_pose_decode(LinkPoseWire *lw, int id, uint32_t gen, const uint8_t *in, int len, uint8_t *out, int max);

#ifdef __cplusplus
}
#endif
