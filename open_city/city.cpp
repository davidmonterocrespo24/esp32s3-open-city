/*
  ═══════════════════════════════════════════════════════════════
  CITY GENERATION
  Along each axis the map repeats: road | block | road | block ... |
  road, closed by a ring of border buildings, and to the south by the
  harbour: a quay, then the sea. A block is a sidewalk ring around a
  lot area that is either split into 2-3 x 2-3 buildings, or a park,
  or a plaza. Districts:
    downtown     the middle 2 x 2 blocks: towers, mostly glass
    industry     the east column: warehouses, 1-3 storeys
    docks        the south row, by the water: big low warehouses
    residential  the rest: 2-6 storeys, more parks
  Everything comes from hash32(seed): the same seed, the same city.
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

District city_district(int bx, int by) {
  if (by == BLOCKS - 1) return D_DOCKS;
  if (bx == BLOCKS - 1) return D_INDUSTRY;
  if ((bx == BLOCKS / 2 - 1 || bx == BLOCKS / 2) && (by == BLOCKS / 2 - 1 || by == BLOCKS / 2)) return D_DOWNTOWN;
  return D_RESIDENTIAL;
}

static BlockKind blockKind(uint32_t seed, int bx, int by) {
  uint32_t h = hash32(seed ^ (uint32_t)(bx * 73856093) ^ (uint32_t)(by * 19349663));
  int r = (int)(h % 100);
  switch (city_district(bx, by)) {
    case D_DOWNTOWN: return r < 12 ? BK_PLAZA : BK_BUILDINGS;
    case D_INDUSTRY: return r < 10 ? BK_PLAZA : BK_BUILDINGS;       // yards
    case D_DOCKS:    return r < 20 ? BK_PLAZA : BK_BUILDINGS;       // quays
    default:         return r < 18 ? BK_PARK : (r < 23 ? BK_PLAZA : BK_BUILDINGS);
  }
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
  const District dis = city_district(bx, by);
  uint32_t hb = hash32(seed * 31u + (uint32_t)(bx * 7 + by * 131 + 1));
  int bxs[4], bys[4];
  int nx = splitLot(hb, bxs);
  int ny = splitLot(hash32(hb), bys);
  if (dis == D_INDUSTRY || dis == D_DOCKS) {     // warehouses: one or two big halls
    nx = 1; bxs[1] = LOT_CELLS;
    if (hb & 4) { ny = 1; bys[1] = LOT_CELLS; }
    else { ny = 2; bys[1] = 6 + (int)((hb >> 3) % 3); bys[2] = LOT_CELLS; }
  }
  int i = partOf(bxs, nx, lx), j = partOf(bys, ny, ly);
  uint32_t hl = hash32(hb ^ (uint32_t)(i * 17 + j * 101 + 7));

  int lo, hi, style;
  switch (dis) {
    case D_DOWNTOWN:
      lo = 9; hi = 15;
      style = (hl >> 8) % 10 < 6 ? F_GLASS : ((hl >> 12) & 1 ? F_CONCRETE : F_WHITE);
      break;
    case D_INDUSTRY:
    case D_DOCKS:
      lo = 1; hi = dis == D_DOCKS ? 2 : 3;
      style = (hl >> 8) % 3 ? F_WAREHOUSE : F_DARK_BRICK;
      break;
    default: {
      // the residential ring rises towards the middle of the city
      float c = (BLOCKS - 1) * 0.5f;
      float dist = sqrtf((bx - c) * (bx - c) + (by - c) * (by - c)) / (c * 1.4142f);
      lo = 2; hi = (int)lerpF(8.0f, 4.0f, dist);
      static const uint8_t kStyles[] = { F_BRICK, F_STUCCO, F_DARK_BRICK, F_WHITE, F_BRICK, F_STUCCO, F_CONCRETE };
      style = kStyles[(hl >> 12) % sizeof(kStyles)];
      break;
    }
  }
  int storeys = lo + (int)(hl % (uint32_t)(hi - lo + 1));
  return building(storeys, style);
}

// The edge of the city: lower buildings (the skyline shows above them),
// and to the south a quay, then the sea
static uint8_t borderCell(int cx, int cy) {
  if (cy >= MAP_H - BORDER_CELLS) return ground(cy == MAP_H - BORDER_CELLS ? G_PLAZA : G_WATER);
  uint32_t h = hash32((uint32_t)(cx / 5) * 977u + (uint32_t)(cy / 5) * 3301u);
  return building(3 + (int)(h % 5), (h >> 8) & 1 ? F_CONCRETE : F_DARK_BRICK);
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

static inline uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline void wr16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

bool city_load(const uint8_t* file, size_t n) {
  if (n < (size_t)CITY_FILE_SIZE || memcmp(file, "OCTY", 4) != 0) {
    plat_log("city: not a city file\n");
    return false;
  }
  if (rd16(file + 4) != 1 || rd16(file + 6) != MAP_W || rd16(file + 8) != MAP_H) {
    plat_log("city: file is version %u, %ux%u (this build reads 1, %dx%d)\n",
             rd16(file + 4), rd16(file + 6), rd16(file + 8), MAP_W, MAP_H);
    return false;
  }
  memcpy(city, file + CITY_FILE_HEADER, (size_t)MAP_W * MAP_H);
  plat_log("city: loaded from the card\n");
  return true;
}

size_t city_export(uint8_t* file, size_t cap) {
  if (cap < (size_t)CITY_FILE_SIZE) return 0;
  memcpy(file, "OCTY", 4);
  wr16(file + 4, 1);
  wr16(file + 6, MAP_W);
  wr16(file + 8, MAP_H);
  wr16(file + 10, 0);
  memcpy(file + CITY_FILE_HEADER, city, (size_t)MAP_W * MAP_H);
  return CITY_FILE_SIZE;
}

bool city_solidAt(float x, float y) {
  return CELL_STOREYS(city_cell((int)floorf(x / CELL_M), (int)floorf(y / CELL_M))) != 0;
}

bool city_blockedAt(float x, float y) {
  const uint8_t c = city_cell((int)floorf(x / CELL_M), (int)floorf(y / CELL_M));
  return CELL_STOREYS(c) != 0 || CELL_KIND(c) == G_WATER;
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
