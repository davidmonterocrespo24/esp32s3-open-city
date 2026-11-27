/*
  ═══════════════════════════════════════════════════════════════
  STREET FURNITURE (see props.h)
  Sprites are painted at boot into small palette-indexed images (index 0
  is see-through), stored column-major so a screen column reads one
  texel column, at 10 texels per metre. One 16-colour palette serves
  them all; it is shaded per fog level whenever the light changes.
  Props are bucketed in 16 m squares, so a frame only looks at the
  ones near the camera.
  ═══════════════════════════════════════════════════════════════
*/

#include "props.h"
#include "city.h"
#include "config.h"
#include "colors.h"
#include "mathutil.h"
#include "gfx.h"
#include "textures.h"
#include "lighting.h"
#include "platform.h"
#include "vehicles.h"
#include <string.h>

#define MAX_PROPS   1400
#define BUCKET_M    16.0f
#define NB          ((int)(MAP_W * CELL_M / BUCKET_M) + 1)
#define PROP_VIEW_M 90.0f

static Prop*    sProps = nullptr;
static int      sCount = 0;
static uint16_t sStart[NB * NB + 1];       // props of bucket b: [sStart[b], sStart[b + 1])
static uint8_t* sKnocked = nullptr;        // 1 = knocked over (not drawn, not solid)
static uint16_t sKnockList[64];
static int      sKnockN = 0;

int props_count() { return sCount; }

// ═══════════════════════════════════════════════════════════════
//  SPRITES
// ═══════════════════════════════════════════════════════════════
struct Sprite { uint8_t w, h; uint8_t* tex; };       // tex[u * h + v]
static Sprite sSpr[NUM_PROP_TYPES];
static const float TEXEL_M = 0.1f;

// Palette: 0 see-through; leaves 1-4; bark 5-6; metal 7-9; lamp glass 10;
// red 11; pale glass 12; lit advert 13; wood 14; yellow 15
static const uint8_t kPal[16][3] = {
  { 0, 0, 0 }, { 34, 70, 28 }, { 52, 98, 38 }, { 76, 130, 52 }, { 112, 162, 72 },
  { 70, 48, 30 }, { 104, 74, 46 }, { 48, 50, 54 }, { 96, 100, 106 }, { 150, 154, 160 },
  { 255, 236, 180 }, { 190, 30, 28 }, { 150, 190, 210 }, { 240, 220, 160 }, { 150, 110, 70 }, { 220, 180, 40 },
};
static const uint32_t GLOW_MASK = (1u << 10) | (1u << 13);
static uint16_t sPal[16];
static uint16_t sShaded[FOG_LEVELS][16];
static uint32_t sShadedEpoch = 0xFFFFFFFFu;

static uint8_t sImg[64][48];                // painting buffer [v][u]

static void put(int u, int v, uint8_t c) {
  if ((unsigned)u < 48 && (unsigned)v < 64) sImg[v][u] = c;
}
static void rect(int u0, int v0, int u1, int v1, uint8_t c) {   // inclusive
  for (int v = v0; v <= v1; v++)
    for (int u = u0; u <= u1; u++) put(u, v, c);
}

static void paintTree() {
  // a trunk under a canopy of overlapping blobs, lit from the upper left
  rect(18, 30, 21, 55, 5);
  rect(18, 30, 19, 55, 6);
  static const int8_t kBlobs[6][3] = { { 20, 18, 15 }, { 11, 25, 10 }, { 29, 25, 10 }, { 20, 8, 9 }, { 13, 12, 8 }, { 27, 13, 8 } };
  for (int v = 0; v < 44; v++)
    for (int u = 0; u < 40; u++) {
      bool in = false;
      for (int b = 0; b < 6 && !in; b++) {
        const int du = u - kBlobs[b][0], dv = v - kBlobs[b][1];
        in = du * du + dv * dv <= kBlobs[b][2] * kBlobs[b][2];
      }
      if (!in) continue;
      const uint32_t h = hash32((uint32_t)(u * 73 + v * 9277) ^ 0x7EE5u);
      float lit = 0.55f - (u - 20) * 0.025f - (v - 20) * 0.03f + ((h & 255) / 255.0f - 0.5f) * 0.5f;
      put(u, v, (uint8_t)iclamp(1 + (int)(lit * 3.2f), 1, 4));
    }
}

static void paintLamp() {
  rect(5, 10, 5, 61, 8);
  rect(6, 10, 6, 61, 7);
  rect(4, 58, 7, 63, 7);                       // foot
  rect(1, 8, 10, 9, 7);                        // a double arm
  rect(0, 9, 3, 11, 7);                        // two heads
  rect(8, 9, 11, 11, 7);
  rect(1, 11, 2, 11, 10);                      // their glass
  rect(9, 11, 10, 11, 10);
}

static void paintTrafficLight() {
  rect(4, 12, 4, 39, 8);
  rect(5, 12, 5, 39, 7);
  rect(2, 1, 7, 12, 7);                        // the box (its lamps are lit at draw time)
  rect(4, 2, 5, 3, 8);
  rect(4, 5, 5, 6, 8);
  rect(4, 8, 5, 9, 8);
}

static void paintBench() {
  rect(1, 0, 18, 2, 14);
  rect(1, 1, 18, 1, 6);
  rect(0, 4, 19, 5, 14);
  rect(2, 2, 3, 8, 7);
  rect(16, 2, 17, 8, 7);
}

static void paintBusStop() {
  rect(0, 0, 31, 2, 7);                        // roof
  rect(2, 3, 21, 24, 12);                      // glass back
  rect(22, 4, 29, 22, 7);                      // the advert, lit at night
  rect(23, 5, 28, 21, 13);
  rect(0, 3, 1, 27, 8);                        // posts
  rect(30, 3, 31, 27, 8);
  rect(3, 19, 20, 20, 8);                      // bench
}

static void paintPhone() {
  rect(0, 0, 9, 23, 11);
  rect(1, 1, 8, 3, 13);                        // lit sign
  rect(2, 5, 7, 19, 12);                       // glass
  rect(0, 22, 9, 23, 7);
}

static uint8_t* sSprMem = nullptr;

static void makeSprite(PropType t, int w, int h, void (*paint)(), uint8_t*& mem) {
  memset(sImg, 0, sizeof(sImg));
  paint();
  Sprite& s = sSpr[t];
  s.w = (uint8_t)w; s.h = (uint8_t)h; s.tex = mem;
  for (int u = 0; u < w; u++)
    for (int v = 0; v < h; v++) s.tex[u * h + v] = sImg[v][u];
  mem += w * h;
}

static void shadePalettes() {
  if (sShadedEpoch == lighting.epoch) return;
  sShadedEpoch = lighting.epoch;
  for (int fog = 0; fog < FOG_LEVELS; fog++) tex_shadePalette(sPal, 32, fog, sShaded[fog], GLOW_MASK);
}

// ═══════════════════════════════════════════════════════════════
//  PLACEMENT
// ═══════════════════════════════════════════════════════════════
static const float BLOCK_M = BLOCK_CELLS * CELL_M;
static inline float blockOrigin(int b) { return (BORDER_CELLS + ROAD_CELLS + b * PERIOD_CELLS) * CELL_M; }

static Prop* sTmp = nullptr;
static int sTmpN = 0;

static void add(float x, float y, PropType t, uint8_t info = 0) {
  if (sTmpN >= MAX_PROPS || city_blockedAt(x, y)) return;   // never in a building or the water
  sTmp[sTmpN].x8 = (int16_t)(x * 8.0f);
  sTmp[sTmpN].y8 = (int16_t)(y * 8.0f);
  sTmp[sTmpN].type = t;
  sTmp[sTmpN].info = info;
  sTmpN++;
}

// A point on side `side` (0 N, 1 E, 2 S, 3 W) of block (bx, by), t metres
// along it, `inset` metres in from the curb
static void sidePoint(int bx, int by, int side, float t, float inset, float& x, float& y) {
  const float x0 = blockOrigin(bx), y0 = blockOrigin(by);
  switch (side) {
    case 0:  x = x0 + t; y = y0 + inset; break;
    case 1:  x = x0 + BLOCK_M - inset; y = y0 + t; break;
    case 2:  x = x0 + BLOCK_M - t; y = y0 + BLOCK_M - inset; break;
    default: x = x0 + inset; y = y0 + BLOCK_M - t; break;
  }
}

static void placeBlock(int bx, int by) {
  const District dis = city_district(bx, by);
  const uint32_t hb = hash32((uint32_t)(bx * 131 + by * 7919 + 5));
  float x, y;
  // Lamps along the four curbs (with trees between them in the residential streets)
  for (int side = 0; side < 4; side++)
    for (float t = 6.0f; t <= BLOCK_M - 6.0f; t += 12.0f) {
      sidePoint(bx, by, side, t, 0.4f, x, y);
      add(x, y, PT_LAMP);
      if (dis == D_RESIDENTIAL && t + 6.0f <= BLOCK_M - 6.0f &&
          hash32(hb + (uint32_t)(side * 97 + (int)t)) % 10 < 7) {
        sidePoint(bx, by, side, t + 6.0f, 0.9f, x, y);
        add(x, y, PT_TREE);
      }
    }
  // A bus stop on one side, a phone booth on every other block
  if (dis == D_RESIDENTIAL || dis == D_DOWNTOWN) {
    sidePoint(bx, by, (int)(hb % 4), BLOCK_M * 0.5f + 3.0f, 0.6f, x, y);
    add(x, y, PT_BUS_STOP);
  }
  if (((bx + by) & 1) == 0) {
    sidePoint(bx, by, (int)((hb >> 4) % 4), 9.0f, 3.4f, x, y);
    add(x, y, PT_PHONE);
  }

  // The lot: a park gets trees and benches along its paths, a plaza a few of each
  const float lx0 = blockOrigin(bx) + WALK_CELLS * CELL_M, ly0 = blockOrigin(by) + WALK_CELLS * CELL_M;
  const float L = LOT_CELLS * CELL_M, mid = L * 0.5f;
  const uint8_t centre = city_cell((int)((lx0 + mid - 3.0f) / CELL_M), (int)((ly0 + mid - 3.0f) / CELL_M));
  const bool park = !CELL_STOREYS(centre) && CELL_KIND(centre) == G_GRASS;
  const bool plaza = !CELL_STOREYS(centre) && CELL_KIND(centre) == G_PLAZA;
  if (park) {
    for (float v = 2.5f; v < L - 1.0f; v += 4.5f)
      for (float u = 2.5f; u < L - 1.0f; u += 4.5f) {
        const uint32_t h = hash32(hb + (uint32_t)(u * 31.0f + v * 977.0f));
        const float px = lx0 + u + ((h & 255) / 255.0f - 0.5f) * 2.0f;
        const float py = ly0 + v + (((h >> 8) & 255) / 255.0f - 0.5f) * 2.0f;
        if (fabsf(px - (lx0 + mid)) < 3.6f || fabsf(py - (ly0 + mid)) < 3.6f) continue;   // the paths
        if ((h >> 16) % 10 < 8) add(px, py, PT_TREE);
      }
    for (float t = 3.0f; t < L - 3.0f; t += 6.0f) {
      if (fabsf(t - mid) < 4.0f) continue;
      add(lx0 + t, ly0 + mid - 2.9f, PT_BENCH);
      add(lx0 + mid + 2.9f, ly0 + t, PT_BENCH);
    }
  } else if (plaza && dis != D_DOCKS && dis != D_INDUSTRY) {
    add(lx0 + 4.0f, ly0 + 4.0f, PT_TREE);
    add(lx0 + L - 4.0f, ly0 + 4.0f, PT_TREE);
    add(lx0 + 4.0f, ly0 + L - 4.0f, PT_TREE);
    add(lx0 + L - 4.0f, ly0 + L - 4.0f, PT_TREE);
    add(lx0 + mid, ly0 + mid - 3.0f, PT_BENCH);
    add(lx0 + mid, ly0 + mid + 3.0f, PT_BENCH);
  }
}

// One traffic light per approach, on the corner to the right of the
// traffic coming in (it keeps to the right)
static void placeJunction(int kx, int ky) {
  const float cx = city_roadCentre(kx), cy = city_roadCentre(ky), c = ROAD_HALF_M + 0.6f;
  const uint8_t id = (uint8_t)(kx * 16 + ky);
  if (kx > 0)      add(cx - c, cy + c, PT_TRAFFIC_LIGHT, id);          // eastbound: SW corner
  if (kx < BLOCKS) add(cx + c, cy - c, PT_TRAFFIC_LIGHT, id);          // westbound: NE
  if (ky > 0)      add(cx - c, cy - c, PT_TRAFFIC_LIGHT, id | 0x80);   // southbound: NW
  if (ky < BLOCKS) add(cx + c, cy + c, PT_TRAFFIC_LIGHT, id | 0x80);   // northbound: SE
}

static inline int bucketOf(int x8, int y8) {
  const int bx = iclamp((int)(x8 / (8.0f * BUCKET_M)), 0, NB - 1);
  const int by = iclamp((int)(y8 / (8.0f * BUCKET_M)), 0, NB - 1);
  return by * NB + bx;
}

bool props_init() {
  for (int i = 0; i < 16; i++) sPal[i] = rgb(kPal[i][0], kPal[i][1], kPal[i][2]);
  // sprite memory: 40x56 + 12x64 + 10x40 + 20x9 + 32x28 + 10x24
  const size_t sprBytes = 40 * 56 + 12 * 64 + 10 * 40 + 20 * 9 + 32 * 28 + 10 * 24;
  sSprMem = (uint8_t*)plat_alloc_internal(sprBytes);
  sProps = (Prop*)plat_alloc_psram(sizeof(Prop) * MAX_PROPS);
  sTmp = (Prop*)plat_alloc_psram(sizeof(Prop) * MAX_PROPS);
  sKnocked = (uint8_t*)plat_alloc_psram(MAX_PROPS);
  if (!sSprMem || !sProps || !sTmp || !sKnocked) { plat_log("props: no memory\n"); return false; }
  uint8_t* mem = sSprMem;
  makeSprite(PT_TREE, 40, 56, paintTree, mem);
  makeSprite(PT_LAMP, 12, 64, paintLamp, mem);
  makeSprite(PT_TRAFFIC_LIGHT, 10, 40, paintTrafficLight, mem);
  makeSprite(PT_BENCH, 20, 9, paintBench, mem);
  makeSprite(PT_BUS_STOP, 32, 28, paintBusStop, mem);
  makeSprite(PT_PHONE, 10, 24, paintPhone, mem);

  sTmpN = 0;
  for (int by = 0; by < BLOCKS; by++)
    for (int bx = 0; bx < BLOCKS; bx++) placeBlock(bx, by);
  for (int ky = 0; ky <= BLOCKS; ky++)
    for (int kx = 0; kx <= BLOCKS; kx++) placeJunction(kx, ky);

  // counting sort into buckets
  static uint16_t cnt[NB * NB + 1];
  memset(cnt, 0, sizeof(cnt));
  for (int i = 0; i < sTmpN; i++) cnt[bucketOf(sTmp[i].x8, sTmp[i].y8) + 1]++;
  for (int b = 1; b <= NB * NB; b++) cnt[b] += cnt[b - 1];
  memcpy(sStart, cnt, sizeof(sStart));
  for (int i = 0; i < sTmpN; i++) sProps[cnt[bucketOf(sTmp[i].x8, sTmp[i].y8)]++] = sTmp[i];
  sCount = sTmpN;
  memset(sKnocked, 0, MAX_PROPS);
  sKnockN = 0;
  plat_log("props: %d placed (%u B of sprites)\n", sCount, (unsigned)sprBytes);
  return true;
}

// ═══════════════════════════════════════════════════════════════
//  DRAWING
// ═══════════════════════════════════════════════════════════════
static inline int fogLevel(float d) {
  const float t = (d - FOG_START_M) * (1.0f / (FOG_END_M - FOG_START_M));
  return t <= 0.0f ? 0 : (t >= 1.0f ? FOG_LEVELS - 1 : (int)(t * (FOG_LEVELS - 1) + 0.5f));
}

int props_gather(const Camera& c, uint16_t* idx, float* depth, int max) {
  if (!sProps) return 0;
  shadePalettes();
  const int b0x = iclamp((int)((c.x - PROP_VIEW_M) / BUCKET_M), 0, NB - 1), b1x = iclamp((int)((c.x + PROP_VIEW_M) / BUCKET_M), 0, NB - 1);
  const int b0y = iclamp((int)((c.y - PROP_VIEW_M) / BUCKET_M), 0, NB - 1), b1y = iclamp((int)((c.y + PROP_VIEW_M) / BUCKET_M), 0, NB - 1);
  int n = 0;
  for (int by = b0y; by <= b1y; by++)
    for (int bx = b0x; bx <= b1x; bx++) {
      const int b = by * NB + bx;
      for (int i = sStart[b]; i < sStart[b + 1] && n < max; i++) {
        if (sKnocked[i]) continue;
        const float rx = sProps[i].x8 * 0.125f - c.x, ry = sProps[i].y8 * 0.125f - c.y;
        const float d = rx * c.dirX + ry * c.dirY;
        if (d < 0.6f || d > PROP_VIEW_M) continue;
        if (fabsf(rx * c.rightX + ry * c.rightY) > d * c.tanHalf + 3.0f) continue;
        idx[n] = (uint16_t)i;
        depth[n] = d;
        n++;
      }
    }
  return n;
}

// The sprite standing at (x, y), columns hidden by nearer building faces skipped
static void drawSprite(const Camera& c, const Sprite& s, float x, float y, const uint16_t* pal,
                       float& sx, float& sy, float& ppm) {
  float d;
  ppm = 0.0f;
  if (!camera_project(c, x, y, 0.0f, sx, sy, d) || d < 0.5f) return;
  ppm = c.focal / d;
  const float wPx = s.w * TEXEL_M * ppm, hPx = s.h * TEXEL_M * ppm;
  const float left = sx - wPx * 0.5f, top = sy - hPx;
  const int x0 = imax((int)ceilf(left - 0.5f), 0), x1 = imin((int)ceilf(left + wPx - 0.5f), SCR_W);
  const int y0 = imax((int)ceilf(top - 0.5f), 0), y1 = imin((int)ceilf(sy - 0.5f), SCR_H);
  if (x0 >= x1 || y0 >= y1) return;
  const float iz = 1.0f / d, du = s.w / wPx;
  const int32_t dv = (int32_t)(s.h / hPx * 65536.0f);
  const int32_t v0 = (int32_t)((y0 + 0.5f - top) * s.h / hPx * 65536.0f);
  for (int px = x0; px < x1; px++) {
    if (renderColIZ[px] > iz) continue;
    const int u = iclamp((int)((px + 0.5f - left) * du), 0, s.w - 1);
    const uint8_t* col = s.tex + u * s.h;
    int32_t v = v0;
    uint16_t* p = gfx_fb + y0 * SCR_W + px;
    for (int py = y0; py < y1; py++, p += SCR_W, v += dv) {
      const int t = v >> 16;
      if (t >= s.h) break;
      const uint8_t k = col[t];
      if (k) *p = pal[k];
    }
  }
}

static bool visibleAt(float sx, float ppmDepthIz) {
  const int x = (int)sx;
  return x >= 0 && x < SCR_W && renderColIZ[x] <= ppmDepthIz;
}

void props_draw(const Camera& c, int i) {
  const Prop& p = sProps[i];
  const float x = p.x8 * 0.125f, y = p.y8 * 0.125f;
  const float d = (x - c.x) * c.dirX + (y - c.y) * c.dirY;
  const float fogT = clampF((d - FOG_START_M) / (FOG_END_M - FOG_START_M), 0.0f, 1.0f);
  const uint16_t* pal = sShaded[fogLevel(d)];
  float sx, sy, ppm;
  drawSprite(c, sSpr[p.type], x, y, pal, sx, sy, ppm);
  if (ppm <= 0.0f || !visibleAt(sx, 1.0f / d)) return;
  const int keep = (int)(32 * (1.0f - fogT * 0.7f));

  if (p.type == PT_LAMP && lighting.night > 0.05f) {
    // two lamp heads, and the pool of light they throw on the street
    const float hy = sy - 5.25f * ppm;
    const int r = imax(2, (int)(0.35f * ppm));
    const int a = (int)(keep * lighting.night);
    gfx_glow((int)(sx - 0.4f * ppm), (int)hy, r, rgb(255, 220, 150), a);
    gfx_glow((int)(sx + 0.4f * ppm), (int)hy, r, rgb(255, 220, 150), a);
    // a 3.2 m disc on the street, foreshortened by the view's slant
    gfx_fillEllipse((int)sx, (int)sy, (int)(3.2f * ppm), (int)(3.2f * c.height / d * ppm) + 1, rgb(255, 210, 140),
                    GFX_ADD, (int)(6 * lighting.night * (1.0f - fogT)));
  } else if (p.type == PT_TRAFFIC_LIGHT) {
    // the lit lamp: red, amber or green for this approach
    const int state = vehicles_lightState((p.info & 0x7F) >> 4, p.info & 15, p.info >> 7);
    static const float kH[3] = { 3.15f, 3.45f, 3.75f };              // green, amber, red
    static const uint8_t kCol[3][3] = { { 60, 255, 90 }, { 255, 190, 40 }, { 255, 50, 40 } };
    const float hy = sy - kH[state] * ppm;
    const uint16_t col = rgb(kCol[state][0], kCol[state][1], kCol[state][2]);
    const int r = imax(1, (int)(0.22f * ppm * (1.0f + lighting.night)));
    gfx_glow((int)sx, (int)hy, r, col, imax(12, (int)(keep * (0.6f + 0.4f * lighting.night))));
    if (r > 2) gfx_fillCircle((int)sx, (int)hy, imax(1, r / 3), col);
  }
}

// ═══════════════════════════════════════════════════════════════
//  COLLISIONS
// ═══════════════════════════════════════════════════════════════
static const float kPersonR[NUM_PROP_TYPES] = { 0.3f, 0.15f, 0.15f, 0.0f, 0.0f, 0.5f };   // what people walk round
static const float kCarR[NUM_PROP_TYPES]    = { 0.3f, 0.15f, 0.15f, 0.6f, 1.2f, 0.5f };   // what cars hit

template <typename F>
static void forNear(float x, float y, F fn) {
  const int bx = (int)(x / BUCKET_M), by = (int)(y / BUCKET_M);
  for (int j = imax(by - 1, 0); j <= imin(by + 1, NB - 1); j++)
    for (int i = imax(bx - 1, 0); i <= imin(bx + 1, NB - 1); i++) {
      const int b = j * NB + i;
      for (int k = sStart[b]; k < sStart[b + 1]; k++)
        if (!sKnocked[k] && fn(k)) return;
    }
}

bool props_blocked(float x, float y, float r) {
  if (!sProps) return false;
  bool hit = false;
  forNear(x, y, [&](int k) {
    const float pr = kPersonR[sProps[k].type];
    if (pr <= 0.0f) return false;
    const float dx = sProps[k].x8 * 0.125f - x, dy = sProps[k].y8 * 0.125f - y;
    hit = dx * dx + dy * dy < (pr + r) * (pr + r);
    return hit;
  });
  return hit;
}

int props_carHit(const float* cx, const float* cy, float cr, float speed, bool* solid) {
  *solid = false;
  if (!sProps) return 0;
  int knocked = 0;
  forNear(cx[1], cy[1], [&](int k) {
    const Prop& p = sProps[k];
    const float pr = kCarR[p.type], px = p.x8 * 0.125f, py = p.y8 * 0.125f;
    for (int c = 0; c < 3; c++) {
      const float dx = px - cx[c], dy = py - cy[c];
      if (dx * dx + dy * dy >= (pr + cr) * (pr + cr)) continue;
      if (p.type == PT_TREE || speed < 2.5f) { *solid = true; return true; }
      sKnocked[k] = 1;                       // over it goes
      if (sKnockN < 64) sKnockList[sKnockN++] = (uint16_t)k;
      knocked++;
      return false;
    }
    return false;
  });
  return knocked;
}

void props_update(float playerX, float playerY) {
  for (int i = 0; i < sKnockN;) {
    const Prop& p = sProps[sKnockList[i]];
    const float dx = p.x8 * 0.125f - playerX, dy = p.y8 * 0.125f - playerY;
    if (dx * dx + dy * dy > 100.0f * 100.0f) {
      sKnocked[sKnockList[i]] = 0;
      sKnockList[i] = sKnockList[--sKnockN];
    } else {
      i++;
    }
  }
}
