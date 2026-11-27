/*
  ═══════════════════════════════════════════════════════════════
  TIME OF DAY AND LIGHT (see lighting.h)
  ═══════════════════════════════════════════════════════════════
*/

#include "lighting.h"
#include "config.h"
#include "colors.h"
#include "mathutil.h"
#include "textures.h"
#include "render_world.h"

Lighting lighting;

struct Key {
  float hour;
  uint8_t top[3], fog[3];
  float light, tr, tg, tb;     // level and tint
};

// Night, dawn, day, sunset, dusk, night again
static const Key kKeys[] = {
  {  0.0f, {   6,   8,  22 }, {  22,  26,  44 }, 0.30f, 0.80f, 0.90f, 1.25f },
  {  5.0f, {   6,   8,  22 }, {  22,  26,  44 }, 0.30f, 0.80f, 0.90f, 1.25f },
  {  6.5f, {  64,  84, 146 }, { 226, 168, 128 }, 0.62f, 1.15f, 0.95f, 0.85f },
  {  8.0f, {  62, 112, 190 }, { 196, 206, 218 }, 1.00f, 1.00f, 1.00f, 1.00f },
  { 17.0f, {  62, 112, 190 }, { 196, 206, 218 }, 1.00f, 1.00f, 1.00f, 1.00f },
  { 19.0f, {  72,  60, 124 }, { 242, 150,  92 }, 0.70f, 1.25f, 0.92f, 0.78f },
  { 20.5f, {  20,  22,  52 }, {  64,  52,  74 }, 0.40f, 0.95f, 0.88f, 1.10f },
  { 22.0f, {   6,   8,  22 }, {  22,  26,  44 }, 0.30f, 0.80f, 0.90f, 1.25f },
  { 24.0f, {   6,   8,  22 }, {  22,  26,  44 }, 0.30f, 0.80f, 0.90f, 1.25f },
};
static const int NUM_KEYS = sizeof(kKeys) / sizeof(kKeys[0]);

static float sSinceRebuild = 1e9f;

static uint8_t mix8(uint8_t a, uint8_t b, float t) { return (uint8_t)(a + (b - a) * t + 0.5f); }

static void compute() {
  int k = 0;
  while (k < NUM_KEYS - 2 && kKeys[k + 1].hour <= lighting.hour) k++;
  const Key& a = kKeys[k];
  const Key& b = kKeys[k + 1];
  float t = clampF((lighting.hour - a.hour) / fmaxF(b.hour - a.hour, 1e-3f), 0.0f, 1.0f);
  t = t * t * (3.0f - 2.0f * t);
  lighting.light = lerpF(a.light, b.light, t);
  lighting.tintR = lerpF(a.tr, b.tr, t) * lighting.light;
  lighting.tintG = lerpF(a.tg, b.tg, t) * lighting.light;
  lighting.tintB = lerpF(a.tb, b.tb, t) * lighting.light;
  lighting.night = clampF((0.78f - lighting.light) / 0.36f, 0.0f, 1.0f);
  skyTopColor = rgb(mix8(a.top[0], b.top[0], t), mix8(a.top[1], b.top[1], t), mix8(a.top[2], b.top[2], t));
  fogColor = rgb(mix8(a.fog[0], b.fog[0], t), mix8(a.fog[1], b.fog[1], t), mix8(a.fog[2], b.fog[2], t));
}

static void rebuild() {
  compute();
  lighting.epoch++;
  tex_rebuildLit();
  render_rebuildSky();
  sSinceRebuild = 0.0f;
}

void lighting_init(float hour) {
  lighting.epoch = 0;
  lighting_setHour(hour);
}

void lighting_setHour(float hour) {
  lighting.hour = fmodf(hour, 24.0f);
  if (lighting.hour < 0.0f) lighting.hour += 24.0f;
  rebuild();
}

void lighting_update(float dt) {
  lighting.hour = fmodf(lighting.hour + dt * 24.0f / DAY_LENGTH_S, 24.0f);
  sSinceRebuild += dt;
  // a game minute or so between rebuilds (0.4 s at the default day length)
  if (sSinceRebuild >= DAY_LENGTH_S / (24.0f * 60.0f) * 1.0f && sSinceRebuild >= 0.25f) rebuild();
}

static inline uint16_t shade3(uint16_t c, float r, float g, float b) {
  int cr, cg, cb;
  unpack565(c, cr, cg, cb);
  return rgb((uint8_t)iclamp((int)(cr * r), 0, 255), (uint8_t)iclamp((int)(cg * g), 0, 255),
             (uint8_t)iclamp((int)(cb * b), 0, 255));
}

uint16_t lighting_shade(uint16_t c, float k) {
  return shade3(c, lighting.tintR * k, lighting.tintG * k, lighting.tintB * k);
}

uint16_t lighting_shadeGlow(uint16_t c, float k, float glow) {
  const float g = glow * lighting.night;
  return shade3(c, fmaxF(lighting.tintR * k, g), fmaxF(lighting.tintG * k, g), fmaxF(lighting.tintB * k, g));
}
