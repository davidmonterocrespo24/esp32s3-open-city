/*
  ═══════════════════════════════════════════════════════════════
  CITY GENERATION
  Along each axis the map repeats: road | block | road | block ... |
  road, closed by a ring of tall border buildings. A block is a
  sidewalk ring around a lot area that is either split into 2-3 x 2-3
  buildings, or a park, or a plaza. Buildings get taller towards the
  centre of the city (downtown). Everything comes from hash32(seed),
  so the same seed always builds the same city.
  ═══════════════════════════════════════════════════════════════
*/

#include "city.h"
#include "platform.h"
#include "mathutil.h"
#include <string.h>

uint8_t* city = nullptr;

bool city_init() {
  const size_t n = (size_t)MAP_W * MAP_H;
  city = (uint8_t*)plat_alloc_internal(n);
  const bool internal = city != nullptr;
  if (!city) city = (uint8_t*)plat_alloc_psram(n);
  if (!city) return false;
  plat_log("city: %dx%d cells (%u B) in %s\n", MAP_W, MAP_H, (unsigned)n,
           internal ? "internal SRAM" : "PSRAM");
  return true;
}

static inline uint8_t ground(GroundType g) { return (uint8_t)g; }
static inline uint8_t building(int storeys, int style) {
  return (uint8_t)((iclamp(storeys, 1, 15) << 4) | style);
}

// ---- where a map coordinate falls along one axis ----
enum AxisKind : uint8_t { AX_BORDER, AX_ROAD, AX_BLOCK };
struct AxisPos { AxisKind kind; int block; int local; };

static AxisPos axisPos(int c) {
  AxisPos p = { AX_BORDER, -1, 0 };
  int k = c - BORDER_CELLS;
  if (k < 0 || c >= MAP_W - BORDER_CELLS) return p;
  int m = k % PERIOD_CELLS;
  p.block = k / PERIOD_CELLS;
  if (m < ROAD_CELLS) { p.kind = AX_ROAD; p.local = m; }
  else { p.kind = AX_BLOCK; p.local = m - ROAD_CELLS; }
  return p;
}

static inline bool inSidewalk(int local) {
  return local < WALK_CELLS || local >= BLOCK_CELLS - WALK_CELLS;
}

// ---- lots inside a block ----
// Splits LOT_CELLS into 2 or 3 parts of at least 4 cells; bounds[0..n].
static int splitLot(uint32_t h, int* bounds) {
  bounds[0] = 0;
  if (h & 1) {
    int a = 4 + (int)((h >> 4) % 2);
    int b = a + 4 + (int)((h >> 6) % 2);
    bounds[1] = a; bounds[2] = b; bounds[3] = LOT_CELLS;
    return 3;
  }
  bounds[1] = 5 + (int)((h >> 4) % 5);
  bounds[2] = LOT_CELLS;
  return 2;
}

static int partOf(const int* bounds, int n, int v) {
  for (int i = 0; i < n; i++)
    if (v < bounds[i + 1]) return i;
  return n - 1;
}

enum BlockKind { BK_BUILDINGS, BK_PARK, BK_PLAZA };

static BlockKind blockKind(uint32_t seed, int bx, int by) {
  uint32_t h = hash32(seed ^ (uint32_t)(bx * 73856093) ^ (uint32_t)(by * 19349663));
  int r = (int)(h % 100);
  if (r < 11) return BK_PARK;
  if (r < 17) return BK_PLAZA;
  return BK_BUILDINGS;
}

// Cell (lx, ly) of the lot area of block (bx, by)
static uint8_t lotCell(uint32_t seed, int bx, int by, int lx, int ly) {
  switch (blockKind(seed, bx, by)) {
    case BK_PARK: {
      // a lawn crossed by two footpaths
      const int mid = LOT_CELLS / 2;
      bool path = lx == mid || lx == mid - 1 || ly == mid || ly == mid - 1;
      return ground(path ? G_PATH : G_GRASS);
    }
    case BK_PLAZA:
      return ground(G_PLAZA);
    default: break;
  }
  uint32_t hb = hash32(seed * 31u + (uint32_t)(bx * 7 + by * 131 + 1));
  int bxs[4], bys[4];
  int nx = splitLot(hb, bxs);
  int ny = splitLot(hash32(hb), bys);
  int i = partOf(bxs, nx, lx), j = partOf(bys, ny, ly);
  uint32_t hl = hash32(hb ^ (uint32_t)(i * 17 + j * 101 + 7));

  // Downtown: blocks near the centre of the city are taller
  float c = (BLOCKS - 1) * 0.5f;
  float dist = sqrtf((bx - c) * (bx - c) + (by - c) * (by - c)) / (c * 1.4142f);   // 0 centre .. 1 corner
  int lo = (int)lerpF(7.0f, 2.0f, dist), hi = (int)lerpF(15.0f, 6.0f, dist);
  int storeys = lo + (int)(hl % (uint32_t)(hi - lo + 1));

  int style;
  if (storeys >= 10 && (hl >> 8) % 10 < 6) style = F_GLASS;
  else {
    static const uint8_t kStyles[] = { F_BRICK, F_CONCRETE, F_STUCCO, F_DARK_BRICK, F_WHITE, F_BRICK, F_STUCCO };
    style = kStyles[(hl >> 12) % sizeof(kStyles)];
  }
  return building(storeys, style);
}

static uint8_t borderCell(int cx, int cy) {
  uint32_t h = hash32((uint32_t)(cx / 5) * 977u + (uint32_t)(cy / 5) * 3301u);
  return building(12 + (int)(h % 4), (h >> 8) & 1 ? F_CONCRETE : F_DARK_BRICK);
}

void city_build(uint32_t seed) {
  int roads = 0, built = 0;
  for (int cy = 0; cy < MAP_H; cy++) {
    const AxisPos ay = axisPos(cy);
    for (int cx = 0; cx < MAP_W; cx++) {
      const AxisPos ax = axisPos(cx);
      uint8_t c;
      if (ax.kind == AX_BORDER || ay.kind == AX_BORDER) {
        c = borderCell(cx, cy);
      } else if (ax.kind == AX_ROAD && ay.kind == AX_ROAD) {
        c = ground(G_ROAD);                       // intersection
      } else if (ax.kind == AX_ROAD) {            // road running north-south
        if (inSidewalk(ay.local)) c = ground(G_CROSS_Y);
        else c = ground(ax.local == ROAD_CELLS / 2 ? G_LINE_Y : G_ROAD);
      } else if (ay.kind == AX_ROAD) {            // road running east-west
        if (inSidewalk(ax.local)) c = ground(G_CROSS_X);
        else c = ground(ay.local == ROAD_CELLS / 2 ? G_LINE_X : G_ROAD);
      } else if (inSidewalk(ax.local) || inSidewalk(ay.local)) {
        c = ground(G_SIDEWALK);
      } else {
        c = lotCell(seed, ax.block, ay.block, ax.local - WALK_CELLS, ay.local - WALK_CELLS);
      }
      city[cy * MAP_W + cx] = c;
      if (CELL_STOREYS(c)) built++;
      else if (CELL_KIND(c) <= G_CROSS_Y) roads++;
    }
  }
  plat_log("city: seed %u, %d road cells, %d building cells\n", (unsigned)seed, roads, built);
}

bool city_solidAt(float x, float y) {
  return CELL_STOREYS(city_cell((int)floorf(x / CELL_M), (int)floorf(y / CELL_M))) != 0;
}

int city_roadAt(float v) {
  const AxisPos p = axisPos((int)floorf(v / CELL_M));
  return p.kind == AX_ROAD ? p.block : -1;
}

void city_spawn(float& x, float& y, float& heading) {
  // North sidewalk of a block near the middle of the city, facing east
  const int b = BLOCKS / 2 - 1;
  const int ox = BORDER_CELLS + ROAD_CELLS + b * PERIOD_CELLS;
  const int oy = ox;
  x = (ox + BLOCK_CELLS * 0.35f) * CELL_M;
  y = (oy + WALK_CELLS * 0.5f) * CELL_M;
  heading = 0.0f;
}
