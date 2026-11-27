/*
  ═══════════════════════════════════════════════════════════════
  CITY MAP
  A MAP_W x MAP_H grid of CELL_M cells, one byte per cell:
    high nibble : storeys (0 = open ground, 1..15 = building)
    low nibble  : GroundType when open, FacadeStyle when built
  Cell (cx, cy) covers x in [cx, cx+1) * CELL_M and y likewise; +y runs
  down the map (south), so a heading of 0 faces east and +pi/2 south.
  ═══════════════════════════════════════════════════════════════
*/

#ifndef CITY_H
#define CITY_H

#include <stdint.h>
#include "config.h"

enum GroundType : uint8_t {
  G_ROAD = 0,     // plain asphalt (intersections)
  G_LINE_X,       // asphalt, dashed centre line along x (east-west road)
  G_LINE_Y,       // asphalt, dashed centre line along y (north-south road)
  G_CROSS_X,      // zebra crossing over an east-west road
  G_CROSS_Y,      // zebra crossing over a north-south road
  G_SIDEWALK,
  G_GRASS,
  G_PLAZA,
  G_PATH,         // park footpath
  NUM_GROUND
};

enum FacadeStyle : uint8_t {
  F_BRICK = 0,
  F_CONCRETE,
  F_STUCCO,
  F_GLASS,
  F_DARK_BRICK,
  F_WHITE,
  NUM_FACADES
};

#define CELL_STOREYS(c) ((uint8_t)(c) >> 4)
#define CELL_KIND(c)    ((uint8_t)(c) & 15)

extern uint8_t* city;          // MAP_W * MAP_H cells

bool city_init();              // allocate the map (internal SRAM first)
void city_build(uint32_t seed);

// Out of the map reads as a tall border building.
static inline uint8_t city_cell(int cx, int cy) {
  if ((unsigned)cx >= (unsigned)MAP_W || (unsigned)cy >= (unsigned)MAP_H)
    return (uint8_t)((15 << 4) | F_CONCRETE);
  return city[cy * MAP_W + cx];
}

// Is the point (metres) inside a building?
bool city_solidAt(float x, float y);

// Roads: BLOCKS + 1 road bands along each axis, k = 0..BLOCKS.
#define ROAD_HALF_M (ROAD_CELLS * CELL_M * 0.5f)
// Centre line of road band k (m, along the other axis)
static inline float city_roadCentre(int k) {
  return (BORDER_CELLS + k * PERIOD_CELLS + ROAD_CELLS * 0.5f) * CELL_M;
}
// The road band containing coordinate v (m), or -1
int city_roadAt(float v);

// Where the player starts: on a sidewalk, facing along it.
void city_spawn(float& x, float& y, float& heading);

#endif // CITY_H
