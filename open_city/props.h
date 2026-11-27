/*
  ═══════════════════════════════════════════════════════════════
  STREET FURNITURE: trees, street lamps, traffic lights, benches, bus
  stops, phone booths
  Placed once from the city map (the same city, the same street). Drawn
  as camera-facing sprites (Doom style) painted in code, hidden behind
  building faces column by column like people, and sorted far to near
  with the cars and people. Lamps light a pool on the street at night;
  traffic lights show the state of the junction for their approach.
  People walk round trunks and poles; a car knocks lamps, benches and
  booths over (they come back once the player is far away) and stops
  dead against a tree.
  ═══════════════════════════════════════════════════════════════
*/

#ifndef PROPS_H
#define PROPS_H

#include <stdint.h>
#include "render_world.h"

enum PropType : uint8_t { PT_TREE, PT_LAMP, PT_TRAFFIC_LIGHT, PT_BENCH, PT_BUS_STOP, PT_PHONE, NUM_PROP_TYPES };

struct Prop {
  int16_t x8, y8;      // position in 1/8 m
  uint8_t type;
  uint8_t info;        // traffic light: junction x * 16 + y; axis in bit 7 (see props.cpp)
};

bool props_init();                     // place everything (after the city is built)
int  props_count();

// Props near enough and in view: their indices and depths (for the draw list)
int  props_gather(const Camera& c, uint16_t* idx, float* depth, int max);
void props_draw(const Camera& c, int i);

// Something solid (a trunk, a pole) inside the circle at (x, y)?
bool props_blocked(float x, float y, float r);

// A car body (three circles of radius cr along its axis, centres in cx/cy)
// against the props: knocks over what can fall when fast enough (returns
// the count), and reports in *solid whether it ran into something that stops it
int  props_carHit(const float* cx, const float* cy, float cr, float speed, bool* solid);

// Knocked-over props come back once the player is far from them
void props_update(float playerX, float playerY);

#endif // PROPS_H
