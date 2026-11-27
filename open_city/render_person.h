/*
  ═══════════════════════════════════════════════════════════════
  PEOPLE (low-poly figure built in code)
  A person is 11 boxes (legs, shoes, torso, neck, head, upper arms,
  forearms) with legs and arms swinging about the hip and the shoulder.
  Visible faces are flat-shaded by the sun and drawn far to near.
  A fallen person is the same figure tipped forward onto the street;
  aiming raises the right arm straight ahead.
  People are hidden behind building faces column by column, like cars:
  the figure is drawn once per run of screen columns where it is in front.
  This is the "plan B, zero downloads" of docs/00: baked sprites from
  CC0 animation packs can replace it later behind the same call.
  ═══════════════════════════════════════════════════════════════
*/

#ifndef RENDER_PERSON_H
#define RENDER_PERSON_H

#include <stdint.h>
#include "render_world.h"

struct PersonLook {
  uint16_t skin, hair, shirt, pants, shoes;
};

struct PersonPose {
  float phase;     // walk cycle (rad)
  float stride;    // 0 standing .. ~1.35 running
  float fall;      // 0 upright .. 1 lying face down on the street
  float blood;     // 0 none .. 1 a full pool under a fallen body
  bool  aim;       // right arm straight ahead (holding a gun out)
};

void person_draw(const Camera& c, float x, float y, float heading, const PersonPose& pose,
                 const PersonLook& look);

#endif // RENDER_PERSON_H
