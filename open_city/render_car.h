/*
  ═══════════════════════════════════════════════════════════════
  3D CARS
  The car2 mesh (assets/Car2.obj) with its 128x128 texture, drawn with
  the world camera. Every pixel is tested against the nearest building
  face of its column (renderColIZ), so a car behind a corner is cut by it.
  ═══════════════════════════════════════════════════════════════
*/

#ifndef RENDER_CAR_H
#define RENDER_CAR_H

#include <stdint.h>
#include "render_world.h"

struct CarDraw {
  float x, y;            // ground centre (m)
  float heading;         // rad, 0 = east, +pi/2 = south
  float wheelSteer;      // front wheels against the body (rad, + = right)
  float bodyRoll;        // body lean on its springs (rad, + leans right)
  uint16_t paint;        // RGB565 body colour, 0 = the texture's own
  bool brake;            // brake lights
  bool lights;           // night: headlights (with their pool on the street) and tail lights
  bool siren;            // police lights on the roof
  bool sirenPhase;       // which of the two is lit
};

// Texture to internal RAM, wheels found in the mesh (call once)
void car_initRenderer();

void car_draw(const Camera& c, const CarDraw& d);

#endif // RENDER_CAR_H
