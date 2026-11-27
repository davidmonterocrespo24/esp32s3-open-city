/*
  ═══════════════════════════════════════════════════════════════
  SMALL MATH HELPERS
  ═══════════════════════════════════════════════════════════════
*/

#ifndef MATHUTIL_H
#define MATHUTIL_H

#include <math.h>
#include <stdint.h>

#ifndef PI
#define PI 3.1415926535897932384626433832795
#endif
#define TWO_PI_F 6.2831853f

static inline float clampF(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float lerpF(float a, float b, float t) { return a + (b - a) * t; }
static inline float fminF(float a, float b) { return a < b ? a : b; }
static inline float fmaxF(float a, float b) { return a > b ? a : b; }
static inline int   imin(int a, int b) { return a < b ? a : b; }
static inline int   imax(int a, int b) { return a > b ? a : b; }
static inline int   iclamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Angle difference b - a wrapped to [-pi, pi]
static inline float angleDelta(float a, float b) {
  float d = fmodf(b - a, TWO_PI_F);
  if (d > (float)PI) d -= TWO_PI_F;
  if (d < -(float)PI) d += TWO_PI_F;
  return d;
}

// Frame-rate independent exponential approach: the fraction of the gap
// closed in dt at `rate` per second
static inline float approachK(float rate, float dt) { return 1.0f - expf(-rate * dt); }

// Small deterministic hash (city generation, texture noise)
static inline uint32_t hash32(uint32_t x) {
  x ^= x >> 16; x *= 0x7FEB352Du;
  x ^= x >> 15; x *= 0x846CA68Bu;
  x ^= x >> 16;
  return x;
}

#endif // MATHUTIL_H
