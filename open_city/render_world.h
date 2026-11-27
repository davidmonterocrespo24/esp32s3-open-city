/*
  ═══════════════════════════════════════════════════════════════
  WORLD RENDERER (2.5D)
  Walls: one ray per screen column through the city grid (DDA). Faces
  are met front to back; each one fills only the rows still empty
  above the previous face (per-column clipping, Build-style), so every
  pixel is painted once and a column stops as soon as it is full.
  Street: drawn per row below the first face of each column. A street
  row has one depth, so its mip level and fog are per row.
  Sky: what is left at the top of each column.
  The camera looks down by y-shearing (the horizon row moves up; the
  follow camera picks it, see PLAYER_SCREEN_Y): verticals stay vertical,
  as in Duke Nukem 3D.
  A camera inside a building (pulled in against a wall) sees that
  building cut away: faces are only drawn where a ray enters a taller cell.
  ═══════════════════════════════════════════════════════════════
*/

#ifndef RENDER_WORLD_H
#define RENDER_WORLD_H

#include "config.h"

struct Camera {
  float x, y;            // position (m)
  float height;          // eye above the street (m)
  float yaw;             // heading (rad): 0 east, +pi/2 south
  float dirX, dirY;      // unit forward
  float rightX, rightY;  // unit right
  float tanHalf;         // tan(FOV / 2)
  float focal;           // pixels per unit of (lateral / depth)
  float horizon;         // screen row of the horizon
};

void camera_set(Camera& c, float x, float y, float yaw, float height, float horizon);

void render_init();
void render_world(const Camera& c);
void render_rebuildSky();          // after the light changed (lighting.cpp)

// After render_world: 1 / depth of the nearest building face in each column
// (0 = none). A face covers everything behind it below its top, and every
// car or person is lower than any building, so an object point at column x
// is hidden exactly when its 1/depth is smaller than this.
extern float renderColIZ[SCR_W];

// World point (m, h = metres above the street) -> screen. false when the
// point is (nearly) behind the eye. depth = distance along the view axis.
static inline bool camera_project(const Camera& c, float wx, float wy, float h,
                                  float& sx, float& sy, float& depth) {
  float rx = wx - c.x, ry = wy - c.y;
  depth = rx * c.dirX + ry * c.dirY;
  if (depth < 0.05f) return false;
  float k = c.focal / depth;
  sx = SCR_CX + (rx * c.rightX + ry * c.rightY) * k;
  sy = c.horizon + (c.height - h) * k;
  return true;
}

#endif // RENDER_WORLD_H
