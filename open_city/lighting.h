/*
  ═══════════════════════════════════════════════════════════════
  TIME OF DAY AND LIGHT
  The clock runs a whole day in DAY_LENGTH_S seconds. Key hours set the
  sky (top and horizon / fog colour), the light on everything (a level
  with a colour tint: orange at sunset, blue at night) and how much of
  the night it is (lamps, lit windows, headlights, stars).
  Palettes that depend on it are rebuilt when `epoch` changes (a few
  times a second at most), never per pixel.
  ═══════════════════════════════════════════════════════════════
*/

#ifndef LIGHTING_H
#define LIGHTING_H

#include <stdint.h>

struct Lighting {
  float hour;                  // 0..24
  float light;                 // overall level, 0.3 night .. 1 day
  float tintR, tintG, tintB;   // per-channel multipliers (level included)
  float night;                 // 0 day .. 1 night: lamps, windows, headlights
  uint32_t epoch;              // changes whenever the palettes must be rebuilt
};

extern Lighting lighting;

void lighting_init(float hour);
void lighting_update(float dt);          // advance the clock (rebuilds when needed)
void lighting_setHour(float hour);       // jump (harness, title screen)

// c lit by the current light, times k (a face's own light, 0..1)
uint16_t lighting_shade(uint16_t c, float k);
// Lamps, signs, lit windows: never darker than `glow` at night
uint16_t lighting_shadeGlow(uint16_t c, float k, float glow);

#endif // LIGHTING_H
