/*
  ═══════════════════════════════════════════════════════════════
  WORLD RENDERER (see render_world.h)
  Grid DDA in cell units; distances are perpendicular to the view axis
  (no fisheye). Screen rows use pixel centres: row y covers y + 0.5,
  so a span from a to b fills rows ceil(a - 0.5) .. ceil(b - 0.5) - 1.
  ═══════════════════════════════════════════════════════════════
*/

#pragma GCC optimize("O2")

#include "render_world.h"
#include "city.h"
#include "textures.h"
#include "gfx.h"
#include "colors.h"
#include "mathutil.h"
#include "lighting.h"
#include <math.h>
#include <string.h>

float renderColIZ[SCR_W];
static int16_t  sFloorTop[SCR_W];   // street rows of column x: [sFloorTop[x], SCR_H)
static uint16_t sSky[SKY_ROWS];     // sky colour by rows above the horizon

// The skyline: far towers all round (open over the sea to the south), as a
// height in rows above the horizon per 1/1024 of the compass
#define SKYLINE_N 1024
static uint8_t  sSkyline[SKYLINE_N];
static uint16_t sSkylineCol;

// Light on a face by the way it faces (sun high in the south-west).
// 0 faces west, 1 east, 2 north, 3 south.
static const uint8_t kFaceLight[4] = { 29, 23, 19, 32 };

void camera_set(Camera& c, float x, float y, float yaw, float height, float horizon) {
  c.x = x;
  c.y = y;
  c.yaw = yaw;
  c.height = height;
  c.dirX = cosf(yaw);
  c.dirY = sinf(yaw);
  c.rightX = -c.dirY;
  c.rightY = c.dirX;
  c.tanHalf = tanf(FOV_DEG * 0.5f * (float)PI / 180.0f);
  c.focal = SCR_CX / c.tanHalf;
  c.horizon = horizon;
}

void render_init() {
  // Blocks of 3..14 slices (3..5 degrees) of random height, a few tall towers
  int i = 0;
  uint32_t h = 0x5C11u;
  while (i < SKYLINE_N) {
    h = hash32(h + 0x9E3779B9u);
    const int w = 3 + (int)(h % 12);
    int ht = 10 + (int)((h >> 8) % 26);
    if (((h >> 16) & 7) == 0) ht += 25 + (int)((h >> 20) % 20);
    for (int k = 0; k < w && i < SKYLINE_N; k++, i++) {
      // bearing of slice i: 0 east, +pi/2 south (the sea)
      const float az = i * (TWO_PI_F / SKYLINE_N);
      const float fromSouth = fabsf(angleDelta(az, (float)PI * 0.5f));
      sSkyline[i] = fromSouth < 0.95f ? 0 : (uint8_t)ht;
    }
  }
  render_rebuildSky();
}

void render_rebuildSky() {
  int tr, tg, tb, hr, hg, hb;
  unpack565(skyTopColor, tr, tg, tb);
  unpack565(fogColor, hr, hg, hb);
  for (int a = 0; a < SKY_ROWS; a++) {
    float t = powf(1.0f - (a + 0.5f) / SKY_ROWS, 1.6f);   // pale at the horizon, blue overhead
    sSky[a] = rgb((uint8_t)lerpF((float)tr, (float)hr, t), (uint8_t)lerpF((float)tg, (float)hg, t),
                  (uint8_t)lerpF((float)tb, (float)hb, t));
  }
  // the skyline: a shade between the haze and the sky above it, darker at night
  sSkylineCol = scale565(blend565(skyTopColor, fogColor, 9), 24);
}

static inline int fogLevel(float dm) {
  float t = (dm - FOG_START_M) * (1.0f / (FOG_END_M - FOG_START_M));
  if (t <= 0.0f) return 0;
  if (t >= 1.0f) return FOG_LEVELS - 1;
  return (int)(t * (FOG_LEVELS - 1) + 0.5f);
}

// Mip level for a texel footprint (texels per screen pixel)
static inline int mipFor(float texelsPerPixel) {
  int m = 0;
  while (texelsPerPixel >= 1.5f && m < TEX_MIPS - 1) { texelsPerPixel *= 0.5f; m++; }
  return m;
}

// Shaded + fogged palette, recomputed only when the key changes (neighbouring
// columns nearly always share it)
struct PalCache { const Tex8* tex; int light, fog; uint32_t epoch; uint16_t pal[16]; };
static PalCache sUpperPal = { nullptr, -1, -1, 0, {} }, sShopPal = { nullptr, -1, -1, 0, {} };

static const uint16_t* wallPal(PalCache& pc, const Tex8* t, int light, int fog, uint32_t glow = 0) {
  if (pc.tex != t || pc.light != light || pc.fog != fog || pc.epoch != lighting.epoch) {
    tex_shadePalette(t->pal, light, fog, pc.pal, glow);
    pc.tex = t; pc.light = light; pc.fog = fog; pc.epoch = lighting.epoch;
  }
  return pc.pal;
}

// One building face in column x: parapet (flat), upper storeys, ground floor.
// Fills rows [top, min(ground, yBot)).
static void drawFace(const Camera& c, int x, int mx, int my, uint8_t cell, int storeys, int face,
                     float wallPos, float dm, float k, float yTop, float yGnd, int yBot) {
  const int ys = imax((int)ceilf(yTop - 0.5f), 0);
  const int ye = imin((int)ceilf(yGnd - 0.5f), yBot);
  if (ye <= ys) return;
  const float hz = c.horizon, camH = c.height;
  const float hTex = storeys * STOREY_M;
  const int yTex = iclamp((int)ceilf(hz + (camH - hTex) * k - 0.5f), ys, ye);
  const int yShop = iclamp((int)ceilf(hz + (camH - STOREY_M) * k - 0.5f), yTex, ye);

  const int style = CELL_KIND(cell) % NUM_FACADES;
  const int fog = fogLevel(dm), light = kFaceLight[face];
  const Tex8* up = &texUpper[style];
  const uint16_t* upPal = wallPal(sUpperPal, up, light, fog);
  if (yTex > ys) gfx_vspan(x, ys, yTex, upPal[PAL_PARAPET]);
  if (ye <= yTex) return;

  const float texPerM = TEX_SIZE / STOREY_M;              // vertical texels per metre
  const int m = mipFor((TEX_SIZE / CELL_M) / k);           // horizontal footprint decides
  const int S = TEX_SIZE >> m;
  const int u = iclamp((int)(wallPos * S), 0, S - 1);
  const float scale = 65536.0f / (float)(1 << m);
  const int32_t dv = (int32_t)(texPerM / k * scale);
  // v at the centre of row y: storeys counted down from the top of the last one
  #define V_AT(y) ((uint32_t)(int32_t)((hTex - (camH - ((y) + 0.5f - hz) / k)) * texPerM * scale))

  if (yShop > yTex) {
    const uint32_t v0 = V_AT(yTex);
    const int nWin = storeys - 1;                         // storeys above the shops
    if (lighting.night > 0.02f && nWin > 0) {
      // At night some windows are lit: one draw per storey's glass, picked
      // per cell, face and storey so a window keeps its light
      uint16_t pal[16];
      memcpy(pal, upPal, sizeof(pal));
      const uint16_t* win[16];
      const uint32_t lit = (uint32_t)(lighting.night * 420.0f);   // per mille
      for (int p = 0; p < nWin; p++) {
        const uint32_t h = hash32((uint32_t)(mx * 73856093) ^ (uint32_t)(my * 19349663) ^ (uint32_t)(face * 83492791 + p * 2654435761u));
        win[p] = h % 1000u < lit ? texLitWin[(h >> 12) % NUM_LIT_WIN][fog] : upPal + PAL_GLASS;
      }
      gfx_texColumnWin(x, yTex, yShop, up->mip[m] + u * S, (int32_t)v0 < 0 ? 0u : v0, dv, (uint32_t)(S - 1),
                       TEX_LOG - m, pal, PAL_GLASS, win, nWin);
    } else {
      gfx_texColumn(x, yTex, yShop, up->mip[m] + u * S, v0, dv, (uint32_t)(S - 1), upPal);
    }
  }
  if (ye > yShop) {
    const Tex8* sh = &texShop[style];
    gfx_texColumn(x, yShop, ye, sh->mip[m] + u * S, V_AT(yShop), dv, (uint32_t)(S - 1),
                  wallPal(sShopPal, sh, light, fog, SHOP_GLOW_MASK));
  }
  #undef V_AT
}

static void HOT drawColumn(const Camera& c, int x) {
  const float camX = (2.0f * x + 1.0f) / SCR_W - 1.0f;
  const float rdx = c.dirX + c.rightX * c.tanHalf * camX;
  const float rdy = c.dirY + c.rightY * c.tanHalf * camX;
  const float px = c.x * (1.0f / CELL_M), py = c.y * (1.0f / CELL_M);
  int mx = (int)floorf(px), my = (int)floorf(py);
  const float ddx = fabsf(rdx) < 1e-6f ? 1e30f : fabsf(1.0f / rdx);
  const float ddy = fabsf(rdy) < 1e-6f ? 1e30f : fabsf(1.0f / rdy);
  const int stx = rdx < 0 ? -1 : 1, sty = rdy < 0 ? -1 : 1;
  float sdx = (rdx < 0 ? px - mx : mx + 1.0f - px) * ddx;
  float sdy = (rdy < 0 ? py - my : my + 1.0f - py) * ddy;

  const float hz = c.horizon, camH = c.height, F = c.focal;
  const float maxCells = VIEW_DIST_M / CELL_M;
  int yBot = SCR_H;               // rows [0, yBot) are still empty
  int floorTop = -1;
  int prev = CELL_STOREYS(city_cell(mx, my));
  renderColIZ[x] = 0.0f;

  for (;;) {
    float dist;
    int side;
    if (sdx < sdy) { dist = sdx; sdx += ddx; mx += stx; side = 0; }
    else           { dist = sdy; sdy += ddy; my += sty; side = 1; }
    if (dist > maxCells) break;
    const uint8_t cell = city_cell(mx, my);
    const int st = CELL_STOREYS(cell);
    // A face rises where the ray enters a taller cell. Going down (a roof
    // edge) shows nothing: the camera is below every roof.
    if (st > prev) {
      const float dm = fmaxF(dist * CELL_M, 0.05f);
      const float k = F / dm;
      const float yTop = hz + (camH - (st * STOREY_M + PARAPET_M)) * k;
      if (yTop < yBot) {
        const float yGnd = hz + camH * k;
        if (floorTop < 0) {
          floorTop = iclamp((int)ceilf(yGnd - 0.5f), 0, SCR_H);
          renderColIZ[x] = 1.0f / dm;
        }
        float wallPos = side == 0 ? py + dist * rdy : px + dist * rdx;
        wallPos -= floorf(wallPos);
        // u runs left to right as seen from outside the building
        if ((side == 0 && rdx < 0) || (side == 1 && rdy > 0)) wallPos = 1.0f - wallPos;
        const int face = side == 0 ? (stx > 0 ? 0 : 1) : (sty > 0 ? 2 : 3);
        drawFace(c, x, mx, my, cell, st, face, wallPos, dm, k, yTop, yGnd, yBot);
        yBot = imax(0, (int)ceilf(yTop - 0.5f));
        if (yBot <= 0) break;
      }
    }
    prev = st;
  }
  if (floorTop < 0) floorTop = iclamp((int)ceilf(hz + camH * F / VIEW_DIST_M - 0.5f), 0, SCR_H);
  sFloorTop[x] = (int16_t)floorTop;

  const int skyEnd = imin(yBot, floorTop);
  float az = c.yaw + atanf(camX * c.tanHalf);              // this column's bearing
  az -= floorf(az * (1.0f / TWO_PI_F)) * TWO_PI_F;
  const int slice = (int)(az * (SKYLINE_N / TWO_PI_F)) & (SKYLINE_N - 1);
  const int skyline = imax((int)ceilf(hz - 0.5f) - sSkyline[slice], 0);   // first skyline row
  uint16_t* p = gfx_fb + x;
  int above = (int)floorf(hz);              // rows above the horizon at y = 0
  const int skyStop = imin(skyEnd, skyline);
  int y = 0;
  for (; y < skyStop; y++, p += SCR_W, above--) *p = sSky[iclamp(above, 0, SKY_ROWS - 1)];
  for (; y < skyEnd; y++, p += SCR_W) *p = sSkylineCol;
  // far windows lit at night
  if (lighting.night > 0.2f && skyline < skyEnd) {
    const uint32_t h = hash32((uint32_t)slice * 7919u + (uint32_t)x);
    const int wy = skyline + 2 + (int)((h >> 4) % (uint32_t)imax(sSkyline[slice] - 2, 1));
    if ((h & 7) < 3 && wy < skyEnd) gfx_fb[wy * SCR_W + x] = blend565(rgb(255, 210, 120), sSkylineCol, (uint32_t)(lighting.night * 26.0f));
  }

  // Stars at night, fixed in the sky: one chance per sliver of compass bearing
  if (lighting.night > 0.3f) {
    const uint32_t h = hash32((uint32_t)(az * (2048.0f / TWO_PI_F)) * 2654435761u + 17u);
    if ((h & 15) == 0) {
      const int sy = (int)hz - 14 - (int)((h >> 8) % 110);
      if (sy >= 0 && sy < skyStop)
        gfx_fb[sy * SCR_W + x] = blend565(COL_WHITE, sSky[iclamp((int)hz - sy, 0, SKY_ROWS - 1)],
                                          (uint32_t)(8 + ((h >> 20) & 15) * (lighting.night - 0.3f) * 2.5f));
    }
  }
}

static void HOT drawStreetRow(const Camera& c, int y) {
  const float dy = y + 0.5f - c.horizon;
  if (dy <= 0.0f) return;
  const float d = c.height * c.focal / dy;                 // perpendicular depth (m)
  const float camX0 = 1.0f / SCR_W - 1.0f;                 // centre of column 0
  const float wx = c.x + d * (c.dirX + c.rightX * c.tanHalf * camX0);
  const float wy = c.y + d * (c.dirY + c.rightY * c.tanHalf * camX0);
  const float step = d * c.tanHalf * (2.0f / SCR_W);
  const float toFix = 65536.0f / CELL_M;                   // metres -> 16.16 cells
  int32_t X = (int32_t)(wx * toFix), Y = (int32_t)(wy * toFix);
  const int32_t dX = (int32_t)(c.rightX * step * toFix), dY = (int32_t)(c.rightY * step * toFix);

  // Texel footprint: across the row it grows with d, along the view with d^2
  // (grazing angle); the geometric mean keeps both blur and shimmer low.
  const float across = (TEX_SIZE / CELL_M) * d / c.focal;
  const int m = mipFor(sqrtf(across * across * d / c.height));
  const int fog = fogLevel(d);
  const int lg = TEX_LOG - m, mask = (1 << lg) - 1, sh = 16 - TEX_LOG + m;
  const uint8_t* tex[NUM_GROUND];
  const uint16_t* pal[NUM_GROUND];
  for (int g = 0; g < NUM_GROUND; g++) {
    tex[g] = texGround[g].mip[m];
    pal[g] = groundPal + (g * FOG_LEVELS + fog) * 16;
  }

  uint16_t* row = gfx_fb + y * SCR_W;
  for (int x = 0; x < SCR_W; x++, X += dX, Y += dY) {
    if (sFloorTop[x] > y) continue;
    const uint8_t cell = city_cell(X >> 16, Y >> 16);
    const int g = CELL_STOREYS(cell) ? (int)G_SIDEWALK : (int)CELL_KIND(cell);
    const int u = (X >> sh) & mask, v = (Y >> sh) & mask;
    row[x] = pal[g][tex[g][(v << lg) | u]];
  }
}

void render_world(const Camera& c) {
  int top = SCR_H;
  for (int x = 0; x < SCR_W; x++) {
    drawColumn(c, x);
    top = imin(top, sFloorTop[x]);
  }
  for (int y = top; y < SCR_H; y++) drawStreetRow(c, y);
}
