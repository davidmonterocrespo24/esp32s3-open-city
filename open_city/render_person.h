/*
  ═══════════════════════════════════════════════════════════════
  PEOPLE
  Sprites baked from the CC0 Universal Animation Library (Quaternius) by
  tools/sprite_baker: 8 directions of idle, walk, run, aim, death and a
  "pull" (carjacking) gesture. Every pixel names a body region and a
  shade, so each person is painted with their own colours (a palette
  swap) and lit by the time of day and the fog.
  People are hidden behind building faces column by column, like cars.
  ═══════════════════════════════════════════════════════════════
*/

#ifndef RENDER_PERSON_H
#define RENDER_PERSON_H

#include <stdint.h>
#include "render_world.h"

struct PersonLook {
  uint16_t skin, hair, shirt, pants, shoes;
  uint16_t sleeve;           // forearms: the shirt (long sleeves) or the skin
};

struct PersonPose {
  float phase;               // walk cycle (rad)
  float stride;              // 0 standing .. ~1.35 running
  float fall;                // 0 upright .. 1 lying on the street
  float blood;               // 0 none .. 1 a full pool under a fallen body
  bool  aim;                 // gun held out
  float pull = -1.0f;        // pulling a driver out: 0..1 (-1 not)
  float time = 0.0f;         // seconds, for the idle loop
};

void person_draw(const Camera& c, float x, float y, float heading, const PersonPose& pose,
                 const PersonLook& look);

#endif // RENDER_PERSON_H
