// The pose wire codec the stand-ins' poses (coop_standin_pose.c) and the enemy copies' (coop_enemy_pose.c) share: a
// bone as 12 bytes, its rotation as the smallest three of its quaternion (3 x s16, the dropped component's index in
// the low 2 bits of the first) and its translation (3 x s16); and a rotation as a B-bit-per-component code.
// (The two files read a 12-byte bone each their own way: the enemy's masks the index bits off the first component,
// the stand-in's does not, so those readers stay theirs.)
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

#define POSE_BONE 12   // bytes a bone takes in a pose packet

static inline int16_t coop_q16(float v, float scale) {   // v * scale to s16, clamped (truncates)
    float x = v * scale;
    return (int16_t)(x > 32767 ? 32767 : x < -32767 ? -32767 : x);
}
static inline void coop_bone_pack12(const float qi[4], const int16_t t[3], uint8_t *out) {
    float q[4], len = sqrtf(qi[0] * qi[0] + qi[1] * qi[1] + qi[2] * qi[2] + qi[3] * qi[3]);
    int big = 0;
    for (int k = 0; k < 4; k++) { q[k] = len > 0 ? qi[k] / len : (k == 3); if (fabsf(q[k]) > fabsf(q[big])) big = k; }
    float sign = q[big] < 0 ? -1.0f : 1.0f;
    int16_t v[6];
    for (int k = 0, j = 0; k < 4; k++) if (k != big) v[j++] = coop_q16(q[k] * sign, 32767.0f);
    v[0] = (int16_t)((v[0] & ~3) | big);
    v[3] = t[0], v[4] = t[1], v[5] = t[2];
    memcpy(out, v, 12);
}
static inline uint64_t coop_rot_code(const float q[4], int B) {   // the largest component's index, then the other three, B bits each
    int big = 0;
    for (int k = 1; k < 4; k++) if (fabsf(q[k]) > fabsf(q[big])) big = k;
    float sg = q[big] < 0 ? -1.0f : 1.0f, mx = (float)((1u << B) - 1);
    uint64_t code = (uint64_t)big;
    for (int k = 0; k < 4; k++) {
        if (k == big) continue;
        float u = (q[k] * sg * 1.41421356f + 1) * 0.5f * mx + 0.5f;
        code = code << B | (uint64_t)(u < 0 ? 0 : u > mx ? mx : u);
    }
    return code;
}
static inline void coop_rot_uncode(uint64_t code, int B, float q[4]) {
    int big = (int)(code >> (3 * B)) & 3, j = 2;
    float mx = (float)((1u << B) - 1), s = 0;
    for (int k = 0; k < 4; k++) {
        if (k == big) continue;
        float c = ((float)((code >> (j-- * B)) & ((1u << B) - 1)) / mx * 2 - 1) * 0.70710678f;
        q[k] = c, s += c * c;
    }
    q[big] = s < 1 ? sqrtf(1 - s) : 0;
}
