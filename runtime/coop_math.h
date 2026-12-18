// Co-op: small pure helpers every co-op file uses: rotations, hashes, a rate window. A rotation is a 3x3 matrix in rows
// (r[0..2] the first row), as the game keeps an actor's (COOP_ACTOR_ROT); a quaternion is x, y, z, w.
#pragma once
#include <math.h>
#include <string.h>

static inline float coop_dist2(const float a[3], const float b[3]) {   // the squared distance between two places
    return (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]);
}
static inline float coop_dist3(const float a[3], const float b[3]) { return sqrtf(coop_dist2(a, b)); }   // the distance
// The distance by an ActorInfo row's DisplayRadiusDistanceType (R+0xb0, an index: 0 EuclideanXYZ, 1 EuclideanXZ, 2 XY,
// 3 YZ, 4 to 7 Manhattan, 8 to 11 Chebyshev, each XYZ, XZ, XY, YZ), the metric of the far test and of the shown range
// (docs/coop/facts/engine.md 4.3). A row without the key holds 1, across the ground: every Animal_ row of 1.4.3. An
// index out of range is measured in 3D.
static inline float coop_dist_kind(int metric, const float a[3], const float b[3]) {
    static const unsigned char axes[4] = {7, 5, 3, 6};   // (bit 0 x, bit 1 y, bit 2 z)
    if (metric < 0 || metric > 11) metric = 0;
    unsigned m = axes[metric & 3];
    float d[3] = {fabsf(a[0] - b[0]), fabsf(a[1] - b[1]), fabsf(a[2] - b[2])}, r = 0;
    for (int k = 0; k < 3; k++) {
        if (!(m >> k & 1)) continue;
        if (metric < 4) r += d[k] * d[k];
        else if (metric < 8) r += d[k];
        else if (d[k] > r) r = d[k];
    }
    return metric < 4 ? sqrtf(r) : r;
}

static inline void coop_quat_of_rot(const float r[9], float q[4]) {
    float t = r[0] + r[4] + r[8];
    if (t > 0) { float s = sqrtf(t + 1) * 2; q[3] = s / 4, q[0] = (r[7] - r[5]) / s, q[1] = (r[2] - r[6]) / s, q[2] = (r[3] - r[1]) / s; }
    else if (r[0] > r[4] && r[0] > r[8]) { float s = sqrtf(1 + r[0] - r[4] - r[8]) * 2; q[3] = (r[7] - r[5]) / s, q[0] = s / 4, q[1] = (r[1] + r[3]) / s, q[2] = (r[2] + r[6]) / s; }
    else if (r[4] > r[8]) { float s = sqrtf(1 + r[4] - r[0] - r[8]) * 2; q[3] = (r[2] - r[6]) / s, q[0] = (r[1] + r[3]) / s, q[1] = s / 4, q[2] = (r[5] + r[7]) / s; }
    else { float s = sqrtf(1 + r[8] - r[0] - r[4]) * 2; q[3] = (r[3] - r[1]) / s, q[0] = (r[2] + r[6]) / s, q[1] = (r[5] + r[7]) / s, q[2] = s / 4; }
}

// ... and normalised (a rotation read from the game may not be quite orthonormal).
static inline void coop_quat_unit_of_rot(const float *r, float q[4]) {
    coop_quat_of_rot(r, q);
    float l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int k = 0; k < 4; k++) q[k] = l > 0 ? q[k] / l : k == 3;
}
static inline void coop_rot_of_quat(const float q[4], float r[9]) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    r[0] = 1 - 2 * (y * y + z * z), r[1] = 2 * (x * y - z * w), r[2] = 2 * (x * z + y * w);
    r[3] = 2 * (x * y + z * w), r[4] = 1 - 2 * (x * x + z * z), r[5] = 2 * (y * z - x * w);
    r[6] = 2 * (x * z - y * w), r[7] = 2 * (y * z + x * w), r[8] = 1 - 2 * (x * x + y * y);
}

// a and b blended by t, along the shorter way, normalised (a plain lerp: the two are a frame or two apart); a if the
// blend is zero
static inline void coop_quat_nlerp(const float a[4], const float b[4], float t, float out[4]) {
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], s = d < 0 ? -1.f : 1.f, n = 0;
    for (int i = 0; i < 4; i++) out[i] = a[i] * (1 - t) + s * b[i] * t, n += out[i] * out[i];
    n = n > 1e-12f ? 1.f / sqrtf(n) : 0;
    if (n == 0) { memcpy(out, a, 16); return; }
    for (int i = 0; i < 4; i++) out[i] *= n;
}
// The turn from rotation rb to ra, as an axis times its angle (0 under 1e-4 rad).
static inline void coop_rot_delta(const float *ra, const float *rb, float w[3]) {
    float d[9];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) d[i * 3 + j] = ra[i * 3 + 0] * rb[j * 3 + 0] + ra[i * 3 + 1] * rb[j * 3 + 1] + ra[i * 3 + 2] * rb[j * 3 + 2];
    float ca = (d[0] + d[4] + d[8] - 1) * 0.5f;
    ca = ca > 1 ? 1 : ca < -1 ? -1 : ca;
    float ang = acosf(ca), sa = sinf(ang);
    w[0] = w[1] = w[2] = 0;
    if (ang > 1e-4f && sa > 1e-4f) {
        float f = ang / (2 * sa);
        w[0] = (d[7] - d[5]) * f, w[1] = (d[2] - d[6]) * f, w[2] = (d[3] - d[1]) * f;
    }
}

// FNV-1a, 32-bit: the hash every co-op name and record key is made with. Two games must agree on it bit for bit, so
// every key goes through these. Start from COOP_FNV_SEED (or a key's own seed) and chain.
#include <stddef.h>
#include <stdint.h>
#define COOP_FNV_SEED 2166136261u
#define COOP_FNV_PRIME 16777619u
static inline uint32_t coop_fnv1a(uint32_t h, const void *p, size_t n) {
    const uint8_t *b = (const uint8_t *)p;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * COOP_FNV_PRIME;
    return h;
}
static inline uint32_t coop_fnv1a_str(uint32_t h, const char *s) {
    for (; s && *s; s++) h = (h ^ (uint8_t)*s) * COOP_FNV_PRIME;
    return h;
}
// A name's FNV-1a from the seed, never 0 (0 stands for "no name" in the records and messages that carry it).
static inline uint32_t coop_fnv_name(const char *s) {
    uint32_t h = coop_fnv1a_str(COOP_FNV_SEED, s);
    return h ? h : 1;
}

// At most a number a second of something from one sender: a window of a second from the first in it. A refused one
// counts too, so a sender that keeps sending stays refused until it pauses for the rest of its second.
typedef struct { uint64_t since; int n; } CoopRate;
static inline void coop_rate_window(CoopRate *r, uint64_t now) { if (now - r->since > 1000000000ull) r->since = now, r->n = 0; }
static inline int coop_rate_take(CoopRate *r, uint64_t now, int per_s) { coop_rate_window(r, now); return r->n++ < per_s; }

// Each of n floats a number within lim of 0: the check of a vector or matrix another game sent before it is used.
static inline int coop_finite_within(const float *v, int n, float lim) {
    for (int i = 0; i < n; i++) if (!isfinite(v[i]) || fabsf(v[i]) > lim) return 0;
    return 1;
}

// A 3x4 transform (rows of rotation | position, as ForceSetMatrix takes it): out = a * b, and its inverse (0: singular).
static inline void coop_m34_mul(float out[12], const float a[12], const float b[12]) {
    float t[12];
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) t[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j];
        t[i * 4 + 3] = a[i * 4 + 3] + a[i * 4] * b[3] + a[i * 4 + 1] * b[7] + a[i * 4 + 2] * b[11];
    }
    memcpy(out, t, sizeof t);
}
static inline int coop_m34_inv(float out[12], const float m[12]) {
    float c0 = m[5] * m[10] - m[9] * m[6], c1 = m[8] * m[6] - m[4] * m[10], c2 = m[4] * m[9] - m[8] * m[5];
    float det = m[0] * c0 + m[1] * c1 + m[2] * c2;
    if (det == 0.0f || det != det) return 0;
    float k = 1.0f / det, r[9];
    r[0] = c0 * k, r[1] = (m[2] * m[9] - m[1] * m[10]) * k, r[2] = (m[1] * m[6] - m[2] * m[5]) * k;
    r[3] = c1 * k, r[4] = (m[0] * m[10] - m[2] * m[8]) * k, r[5] = (m[2] * m[4] - m[0] * m[6]) * k;
    r[6] = c2 * k, r[7] = (m[1] * m[8] - m[0] * m[9]) * k, r[8] = (m[0] * m[5] - m[1] * m[4]) * k;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) out[i * 4 + j] = r[i * 3 + j];
        out[i * 4 + 3] = -(r[i * 3] * m[3] + r[i * 3 + 1] * m[7] + r[i * 3 + 2] * m[11]);
    }
    return 1;
}
