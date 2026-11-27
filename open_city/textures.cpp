/*
  ═══════════════════════════════════════════════════════════════
  PROCEDURAL TEXTURES (see textures.h for the layout)
  Each texture is painted as palette indices into a 32x32 working
  image, then stored with its mips. A mip texel is the nearest palette
  entry to the average colour of the texels it covers, so distant walls
  and streets fade to their mean colour instead of shimmering.
  ═══════════════════════════════════════════════════════════════
*/

#include "textures.h"
#include "colors.h"
#include "mathutil.h"
#include "platform.h"
#include "lighting.h"
#include <string.h>

Tex8 texUpper[NUM_FACADES];
Tex8 texShop[NUM_FACADES];
Tex8 texGround[NUM_GROUND];
uint16_t* groundPal = nullptr;
uint16_t fogColor = 0;
uint16_t skyTopColor = 0;
uint16_t texLitWin[NUM_LIT_WIN][FOG_LEVELS][3];

static const int TEX_BYTES = 32 * 32 + 16 * 16 + 8 * 8 + 4 * 4 + 2 * 2;

// ═══════════════════════════════════════════════════════════════
//  PAINTING HELPERS
// ═══════════════════════════════════════════════════════════════
struct RGB { int r, g, b; };

static RGB mul(RGB c, float k) {
  return { iclamp((int)(c.r * k), 0, 255), iclamp((int)(c.g * k), 0, 255), iclamp((int)(c.b * k), 0, 255) };
}
static RGB mix(RGB a, RGB b, float t) {
  return { (int)lerpF((float)a.r, (float)b.r, t), (int)lerpF((float)a.g, (float)b.g, t),
           (int)lerpF((float)a.b, (float)b.b, t) };
}
static uint16_t c565(RGB c) { return rgb((uint8_t)c.r, (uint8_t)c.g, (uint8_t)c.b); }

static uint8_t sImg[TEX_SIZE][TEX_SIZE];   // [v][u] palette indices
static uint32_t sSalt = 0;                 // varies the noise per texture

static inline uint32_t noiseAt(int u, int v) {
  return hash32((uint32_t)(u * 73 + v * 9277) ^ sSalt);
}

static void fill(int u0, int v0, int u1, int v1, uint8_t idx) {
  for (int v = imax(v0, 0); v < imin(v1, TEX_SIZE); v++)
    for (int u = imax(u0, 0); u < imin(u1, TEX_SIZE); u++) sImg[v][u] = idx;
}

// One of the four tones 0..3, mostly the middle two
static inline uint8_t tone(uint32_t h) {
  h &= 15;
  return h < 2 ? 0 : (h < 8 ? 1 : (h < 14 ? 2 : 3));
}

// A 4-step ramp around `base` in pal[0..3]
static void ramp(uint16_t* pal, RGB base) {
  pal[0] = c565(mul(base, 0.80f));
  pal[1] = c565(mul(base, 0.92f));
  pal[2] = c565(base);
  pal[3] = c565(mul(base, 1.08f));
}

static int nearest(const uint16_t* pal, int r, int g, int b) {
  int best = 0, bd = 1 << 30;
  for (int i = 0; i < 16; i++) {
    int pr, pg, pb;
    unpack565(pal[i], pr, pg, pb);
    int d = (pr - r) * (pr - r) * 2 + (pg - g) * (pg - g) * 4 + (pb - b) * (pb - b) * 3;
    if (d < bd) { bd = d; best = i; }
  }
  return best;
}

// sImg -> t.mip[] (the palette must be set already)
static void finish(Tex8& t, uint8_t* store, bool columnMajor) {
  int off = 0;
  for (int m = 0; m < TEX_MIPS; m++) {
    const int S = TEX_SIZE >> m, n = 1 << m;
    t.mip[m] = store + off;
    off += S * S;
    for (int v = 0; v < S; v++)
      for (int u = 0; u < S; u++) {
        int idx;
        if (m == 0) {
          idx = sImg[v][u];
        } else {
          int r = 0, g = 0, b = 0;
          for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
              int pr, pg, pb;
              unpack565(t.pal[sImg[v * n + j][u * n + i]], pr, pg, pb);
              r += pr; g += pg; b += pb;
            }
          idx = nearest(t.pal, r / (n * n), g / (n * n), b / (n * n));
        }
        t.mip[m][columnMajor ? u * S + v : v * S + u] = (uint8_t)idx;
      }
  }
}

// ═══════════════════════════════════════════════════════════════
//  FACADES
// ═══════════════════════════════════════════════════════════════
enum FacadeKind : uint8_t { FK_BRICK, FK_PANELS, FK_SMOOTH, FK_CURTAIN, FK_METAL };

struct FacadeDef { RGB wall, frame, sill, glass, sign; FacadeKind kind; };

static const FacadeDef kFacades[NUM_FACADES] = {
  /* F_BRICK      */ { { 150, 72, 52 },  { 232, 228, 218 }, { 196, 186, 168 }, { 64, 88, 112 },  { 38, 112, 64 },  FK_BRICK },
  /* F_CONCRETE   */ { { 148, 148, 142 }, { 62, 64, 68 },   { 176, 176, 170 }, { 74, 96, 120 },  { 168, 44, 40 },  FK_PANELS },
  /* F_STUCCO     */ { { 214, 188, 140 }, { 118, 80, 50 },  { 236, 226, 202 }, { 66, 86, 106 },  { 44, 72, 150 },  FK_SMOOTH },
  /* F_GLASS      */ { { 52, 66, 84 },   { 150, 158, 168 }, { 150, 158, 168 }, { 58, 108, 158 }, { 30, 30, 34 },   FK_CURTAIN },
  /* F_DARK_BRICK */ { { 96, 60, 50 },   { 44, 44, 46 },    { 162, 152, 140 }, { 58, 78, 98 },   { 150, 118, 40 }, FK_BRICK },
  /* F_WHITE      */ { { 224, 222, 216 }, { 88, 108, 128 }, { 240, 240, 238 }, { 72, 102, 132 }, { 200, 92, 32 },  FK_SMOOTH },
  /* F_WAREHOUSE  */ { { 118, 132, 142 }, { 70, 76, 82 },   { 150, 156, 160 }, { 70, 90, 110 },  { 214, 160, 40 }, FK_METAL },
};

static const RGB kSkyRefl = { 150, 180, 215 };
static const RGB kWhite = { 255, 255, 255 };

static void facadePalette(uint16_t* pal, const FacadeDef& f) {
  ramp(pal, f.wall);
  pal[4] = f.kind == FK_BRICK ? c565({ 176, 170, 160 }) : c565(mul(f.wall, 0.70f));   // mortar / joints
  pal[5] = c565(f.frame);
  pal[6] = c565(f.sill);
  pal[7] = c565(mul(f.glass, 0.62f));
  pal[8] = c565(f.glass);
  pal[9] = c565(mix(f.glass, kSkyRefl, 0.40f));
  pal[10] = c565(mix(f.glass, kWhite, 0.60f));
  pal[11] = c565({ 26, 26, 30 });               // dark interior
  pal[12] = c565(f.sign);
  pal[13] = c565(mix(f.sign, kWhite, 0.35f));
  pal[PAL_PARAPET] = c565(mul(f.wall, 0.58f));  // cornice, plinth
  pal[15] = c565({ 118, 96, 64 });              // lit shop interior
}

// Wall surface over the whole module
static void paintWall(const FacadeDef& f) {
  for (int v = 0; v < TEX_SIZE; v++)
    for (int u = 0; u < TEX_SIZE; u++) {
      if (f.kind == FK_BRICK) {
        // courses of 3 texels (2 brick + 1 mortar), bricks 6 long, staggered
        int course = v / 3, shift = (course & 1) * 3;
        if (v % 3 == 2 || (u + shift) % 6 == 5) { sImg[v][u] = 4; continue; }
        sImg[v][u] = tone(hash32((uint32_t)(((u + shift) / 6) * 131 + course * 7919) ^ sSalt));
      } else {
        sImg[v][u] = tone(noiseAt(u, v));
      }
    }
  if (f.kind == FK_PANELS) {                   // precast panels: one joint per cell and storey
    fill(0, 0, 1, TEX_SIZE, 4);
    fill(0, TEX_SIZE - 1, TEX_SIZE, TEX_SIZE, 4);
  } else if (f.kind == FK_SMOOTH) {            // a thin storey band
    fill(0, TEX_SIZE - 2, TEX_SIZE, TEX_SIZE, 0);
  }
}

// Glass inside [u0+1, u1-1) x [v0+1, v1-1) with a frame around it
static void paintWindow(int u0, int v0, int u1, int v1, bool mullion) {
  fill(u0, v0, u1, v1, 5);
  for (int v = v0 + 1; v < v1 - 1; v++)
    for (int u = u0 + 1; u < u1 - 1; u++) {
      uint8_t idx = v < v0 + 3 ? 7 : 8;        // shadow under the lintel
      int band = (u - u0 + (v1 - v)) % 13;     // diagonal sky reflection
      if (band == 0) idx = 10;
      else if (band < 3) idx = 9;
      sImg[v][u] = idx;
    }
  if (mullion) {
    fill((u0 + u1) / 2, v0, (u0 + u1) / 2 + 1, v1, 5);
    fill(u0, v0 + (v1 - v0) / 3, u1, v0 + (v1 - v0) / 3 + 1, 5);
  }
}

// Corrugated sheet: vertical ribs every 4 texels
static void paintRibs() {
  for (int v = 0; v < TEX_SIZE; v++)
    for (int u = 0; u < TEX_SIZE; u++)
      sImg[v][u] = (uint8_t)(((u & 3) < 2 ? 2 : 0) + ((noiseAt(u, v) & 7) == 0 ? 1 : 0));
}

static void paintUpper(const FacadeDef& f) {
  if (f.kind == FK_METAL) {
    paintRibs();
    paintWindow(5, 5, 14, 11, false);                      // two small high windows
    paintWindow(18, 5, 27, 11, false);
    fill(0, TEX_SIZE - 1, TEX_SIZE, TEX_SIZE, 4);          // the storey's seam
    return;
  }
  if (f.kind == FK_CURTAIN) {
    // glass from floor to ceiling, mullions per cell half, a dark spandrel
    for (int v = 0; v < 25; v++)
      for (int u = 0; u < TEX_SIZE; u++) {
        uint8_t idx = v < 2 ? 7 : 8;
        int band = (u + 25 - v) % 17;
        if (band == 0) idx = 10;
        else if (band < 4) idx = 9;
        sImg[v][u] = idx;
      }
    for (int v = 25; v < TEX_SIZE; v++)
      for (int u = 0; u < TEX_SIZE; u++) sImg[v][u] = tone(noiseAt(u, v)) >> 1;
    fill(0, 0, 1, TEX_SIZE, 5);
    fill(16, 0, 17, TEX_SIZE, 5);
    fill(0, 24, TEX_SIZE, 25, 5);
    fill(0, TEX_SIZE - 1, TEX_SIZE, TEX_SIZE, 4);
    return;
  }
  paintWall(f);
  if (f.kind == FK_BRICK) fill(8, 5, 24, 7, 6);           // stone lintel
  paintWindow(9, 7, 23, 23, f.kind != FK_BRICK);
  fill(8, 23, 24, 25, 6);                                  // sill
}

static void paintShop(const FacadeDef& f) {
  if (f.kind == FK_METAL) {
    paintRibs();
    fill(0, 1, TEX_SIZE, 4, 12);                           // a yellow band
    fill(2, 6, 30, TEX_SIZE, 5);                           // roller door: frame...
    for (int v = 7; v < TEX_SIZE; v++)                     // ...and its slats
      for (int u = 3; u < 29; u++) sImg[v][u] = (v % 3 == 0) ? 0 : 3;
    return;
  }
  if (f.kind == FK_CURTAIN) {
    // glass lobby under a canopy
    for (int v = 0; v < TEX_SIZE; v++)
      for (int u = 0; u < TEX_SIZE; u++) {
        uint8_t idx = v > 20 ? 11 : 8;
        int band = (u + 30 - v) % 17;
        if (v <= 20 && band < 3) idx = 9;
        sImg[v][u] = idx;
      }
    fill(0, 0, TEX_SIZE, 3, PAL_PARAPET);
    fill(0, 0, 1, TEX_SIZE, 5);
    fill(16, 3, 17, TEX_SIZE, 5);
    fill(0, 29, TEX_SIZE, TEX_SIZE, PAL_PARAPET);
    return;
  }
  paintWall(f);
  // striped awning / sign band
  for (int v = 2; v < 7; v++)
    for (int u = 0; u < TEX_SIZE; u++) sImg[v][u] = ((u >> 2) & 1) ? 12 : 13;
  fill(0, 7, TEX_SIZE, 8, PAL_PARAPET);                    // shadow under it
  // shop window: reflections above, lit interior with shelves below
  fill(2, 8, 30, 28, 5);
  for (int v = 9; v < 27; v++)
    for (int u = 3; u < 29; u++) {
      uint8_t idx;
      if (v < 17) {
        int band = (u + 27 - v) % 13;
        idx = band == 0 ? 10 : (band < 3 ? 9 : 8);
      } else {
        idx = (v == 20 || v == 24) ? 11 : 15;                // shelves
      }
      sImg[v][u] = idx;
    }
  fill(0, 28, TEX_SIZE, TEX_SIZE, PAL_PARAPET);           // plinth
}

// ═══════════════════════════════════════════════════════════════
//  GROUND
// ═══════════════════════════════════════════════════════════════
static void asphaltPalette(uint16_t* pal) {
  ramp(pal, { 70, 70, 75 });
  pal[4] = c565({ 50, 50, 54 });     // patch
  pal[5] = c565({ 222, 222, 212 });  // paint
  pal[6] = c565({ 168, 168, 162 });  // worn paint
  pal[7] = c565({ 40, 40, 42 });     // crack
  for (int i = 8; i < 16; i++) pal[i] = pal[i - 8];
}

static void paintAsphalt() {
  for (int v = 0; v < TEX_SIZE; v++)
    for (int u = 0; u < TEX_SIZE; u++) sImg[v][u] = tone(noiseAt(u >> 1, v >> 1) ^ (noiseAt(u, v) & 3));
  // a crack and a patch, placed by the salt
  int cu = (int)(sSalt % 20) + 6, cv = (int)((sSalt >> 5) % 20) + 6;
  for (int i = 0; i < 9; i++) {
    int u = cu + i - 4, v = cv + ((noiseAt(i, 1) & 3) == 0 ? 1 : 0) + i / 3;
    if (u >= 0 && u < TEX_SIZE && v >= 0 && v < TEX_SIZE) sImg[v][u] = 7;
  }
  if ((sSalt >> 9) & 1) fill(cu - 10, cv + 4, cu - 4, cv + 9, 4);
}

static inline uint8_t paint(int u, int v) { return (noiseAt(u, v) & 7) == 0 ? 6 : 5; }

static void groundTexture(int g) {
  Tex8& t = texGround[g];
  uint16_t* pal = t.pal;
  switch (g) {
    case G_ROAD: case G_LINE_X: case G_LINE_Y: case G_CROSS_X: case G_CROSS_Y:
      asphaltPalette(pal);
      paintAsphalt();
      for (int v = 0; v < TEX_SIZE; v++)
        for (int u = 0; u < TEX_SIZE; u++) {
          bool p = false;
          if (g == G_LINE_X) p = (v == 15 || v == 16) && u < 16;      // 1 m dash, 1 m gap
          if (g == G_LINE_Y) p = (u == 15 || u == 16) && v < 16;
          if (g == G_CROSS_X) p = (v & 15) >= 4 && (v & 15) < 12;     // 0.5 m bars along x
          if (g == G_CROSS_Y) p = (u & 15) >= 4 && (u & 15) < 12;
          if (p) sImg[v][u] = paint(u, v);
        }
      break;
    case G_SIDEWALK:
      ramp(pal, { 168, 165, 156 });
      pal[4] = c565({ 112, 110, 105 });
      for (int i = 5; i < 16; i++) pal[i] = pal[i & 3];
      for (int v = 0; v < TEX_SIZE; v++)
        for (int u = 0; u < TEX_SIZE; u++) {
          if ((u & 7) == 0 || (v & 7) == 0) { sImg[v][u] = 4; continue; }   // 0.5 m slabs
          uint32_t slab = hash32((uint32_t)((u >> 3) * 31 + (v >> 3) * 977) ^ sSalt);
          sImg[v][u] = (uint8_t)((tone(slab) + ((noiseAt(u, v) & 7) == 0 ? 1 : 0)) & 3);
        }
      break;
    case G_GRASS:
      ramp(pal, { 74, 128, 52 });
      pal[4] = c565({ 46, 88, 36 });
      pal[5] = c565({ 104, 160, 70 });
      for (int i = 6; i < 16; i++) pal[i] = pal[i & 3];
      for (int v = 0; v < TEX_SIZE; v++)
        for (int u = 0; u < TEX_SIZE; u++) {
          uint32_t h = noiseAt(u, v);
          sImg[v][u] = (h & 31) == 0 ? 4 : ((h & 31) == 1 ? 5 : tone(h >> 5));
        }
      break;
    case G_PLAZA:
      ramp(pal, { 190, 176, 148 });
      pal[4] = c565({ 130, 120, 104 });
      for (int i = 5; i < 16; i++) pal[i] = pal[i & 3];
      for (int v = 0; v < TEX_SIZE; v++)
        for (int u = 0; u < TEX_SIZE; u++) {
          if ((u & 15) == 0 || (v & 15) == 0) { sImg[v][u] = 4; continue; }   // 1 m slabs
          bool odd = ((u >> 4) ^ (v >> 4)) & 1;
          sImg[v][u] = (uint8_t)((odd ? 2 : 1) + ((noiseAt(u, v) & 7) == 0 ? 1 : 0));
        }
      break;
    case G_WATER:
      // deep water in four tones: the palette rotates them, so the waves move
      pal[0] = c565({ 22, 52, 74 });
      pal[1] = c565({ 30, 66, 90 });
      pal[2] = c565({ 40, 82, 106 });
      pal[3] = c565({ 30, 66, 90 });
      pal[4] = c565({ 110, 160, 182 });  // glints
      for (int i = 5; i < 16; i++) pal[i] = pal[i & 3];
      for (int v = 0; v < TEX_SIZE; v++)
        for (int u = 0; u < TEX_SIZE; u++) {
          uint32_t h = noiseAt(u, v);
          sImg[v][u] = (h & 63) == 0 ? 4 : (uint8_t)(((u + 2 * v + (int)(h & 3)) >> 3) & 3);
        }
      break;
    default:   // G_PATH: gravel
      ramp(pal, { 178, 158, 122 });
      pal[4] = c565({ 128, 112, 84 });
      for (int i = 5; i < 16; i++) pal[i] = pal[i & 3];
      for (int v = 0; v < TEX_SIZE; v++)
        for (int u = 0; u < TEX_SIZE; u++) {
          uint32_t h = noiseAt(u, v);
          sImg[v][u] = (h & 15) == 0 ? 4 : tone(h >> 4);
        }
      break;
  }
}

// ═══════════════════════════════════════════════════════════════
//  INIT
// ═══════════════════════════════════════════════════════════════
void tex_shadePalette(const uint16_t* pal, int light32, int fog, uint16_t* out, uint32_t glowMask) {
  const uint32_t fa = (uint32_t)(fog * 32 / (FOG_LEVELS - 1));
  const float k = light32 * (1.0f / 32.0f);
  for (int i = 0; i < 16; i++) {
    const uint16_t c = (glowMask >> i) & 1 ? lighting_shadeGlow(pal[i], k, 0.95f) : lighting_shade(pal[i], k);
    out[i] = blend565(fogColor, c, fa);
  }
}

static uint16_t sWaterBase[16];
static int sWaterStep = 0;

static void shadeWater() {
  uint16_t pal[16];
  memcpy(pal, sWaterBase, sizeof(pal));
  for (int i = 0; i < 4; i++) pal[i] = sWaterBase[(i + sWaterStep) & 3];
  for (int fog = 0; fog < FOG_LEVELS; fog++)
    tex_shadePalette(pal, 32, fog, groundPal + (G_WATER * FOG_LEVELS + fog) * 16);
}

void tex_animateWater(float timeSec) {
  const int step = (int)(timeSec * 3.0f) & 3;
  if (step == sWaterStep || !groundPal) return;
  sWaterStep = step;
  shadeWater();
}

void tex_rebuildLit() {
  if (!groundPal) return;
  for (int g = 0; g < NUM_GROUND; g++)
    for (int fog = 0; fog < FOG_LEVELS; fog++)
      tex_shadePalette(texGround[g].pal, 32, fog, groundPal + (g * FOG_LEVELS + fog) * 16);
  memcpy(sWaterBase, texGround[G_WATER].pal, sizeof(sWaterBase));
  shadeWater();
  // lit glass: dark top edge, the lit pane, a brighter reflection band
  static const uint8_t kLit[NUM_LIT_WIN][3][3] = {
    { { 150, 104, 46 }, { 255, 206, 120 }, { 255, 232, 170 } },   // warm lamp
    { { 140, 140, 120 }, { 236, 236, 210 }, { 255, 255, 240 } },  // pale
    { {  40,  70, 140 }, { 110, 160, 255 }, { 170, 200, 255 } },  // a television
  };
  for (int w = 0; w < NUM_LIT_WIN; w++)
    for (int fog = 0; fog < FOG_LEVELS; fog++) {
      const uint32_t fa = (uint32_t)(fog * 32 / (FOG_LEVELS - 1));
      for (int j = 0; j < 3; j++)
        texLitWin[w][fog][j] = blend565(fogColor, rgb(kLit[w][j][0], kLit[w][j][1], kLit[w][j][2]), fa);
    }
}

bool tex_init() {

  const int count = NUM_FACADES * 2 + NUM_GROUND;
  const size_t texBytes = (size_t)count * TEX_BYTES;
  const size_t palBytes = (size_t)NUM_GROUND * FOG_LEVELS * 16 * sizeof(uint16_t);
  uint8_t* mem = (uint8_t*)plat_alloc_internal(texBytes + palBytes);
  const bool internal = mem != nullptr;
  if (!mem) mem = (uint8_t*)plat_alloc_psram(texBytes + palBytes);
  if (!mem) return false;
  groundPal = (uint16_t*)mem;                    // first: keeps it 2-byte aligned
  uint8_t* store = mem + palBytes;

  int k = 0;
  for (int f = 0; f < NUM_FACADES; f++) {
    sSalt = hash32(0xFACADEu + (uint32_t)f);
    facadePalette(texUpper[f].pal, kFacades[f]);
    paintUpper(kFacades[f]);
    finish(texUpper[f], store + TEX_BYTES * k++, true);

    sSalt = hash32(0x5809u + (uint32_t)f);
    facadePalette(texShop[f].pal, kFacades[f]);
    paintShop(kFacades[f]);
    finish(texShop[f], store + TEX_BYTES * k++, true);
  }
  for (int g = 0; g < NUM_GROUND; g++) {
    sSalt = hash32(0x6E0Du + (uint32_t)g * 7u);
    groundTexture(g);
    finish(texGround[g], store + TEX_BYTES * k++, false);
  }
  plat_log("tex: %d textures + fogged ground palettes (%u B) in %s\n", count,
           (unsigned)(texBytes + palBytes), internal ? "internal SRAM" : "PSRAM");
  return true;
}
