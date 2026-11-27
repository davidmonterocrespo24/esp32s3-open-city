/*
  ═══════════════════════════════════════════════════════════════
  PROCEDURAL TEXTURES
  Every texture is 32x32 palette indices (16-colour palette) with
  mips 32, 16, 8, 4, 2. One texel row/column of a facade module covers:
    u : one cell (CELL_M = 2 m)  -> 16 texels per metre
    v : one storey (3 m)          -> ~10.7 texels per metre, v = 0 at
                                     the top of the storey
  Facades are stored column-major (texel (u, v) at mip[m][u*S + v]) so a
  screen column reads one contiguous texel column; ground textures are
  row-major (texel (u, v) at mip[m][v*S + u], u along x, v along y).
  ═══════════════════════════════════════════════════════════════
*/

#ifndef TEXTURES_H
#define TEXTURES_H

#include <stdint.h>
#include "city.h"

#define TEX_LOG     5
#define TEX_SIZE    (1 << TEX_LOG)
#define TEX_MIPS    5
#define FOG_LEVELS  32

// Palette slots shared by all facade textures
#define PAL_PARAPET 14

struct Tex8 {
  uint8_t* mip[TEX_MIPS];
  uint16_t pal[16];
};

extern Tex8 texUpper[NUM_FACADES];    // a storey with its window(s)
extern Tex8 texShop[NUM_FACADES];     // the ground floor (shop fronts, lobby)
extern Tex8 texGround[NUM_GROUND];

// Fogged ground palettes: groundPal[(g * FOG_LEVELS + fog) * 16 + index]
extern uint16_t* groundPal;

extern uint16_t fogColor;             // haze at the horizon (also the sky's bottom); set by lighting
extern uint16_t skyTopColor;

bool tex_init();

// pal lit by the time of day and light32 (a face's own light, 0..32), then
// blended towards the fog (fog 0..FOG_LEVELS-1). Entries in glowMask (bit i
// = entry i) glow at night instead of darkening: signs, lit shops.
void tex_shadePalette(const uint16_t* pal, int light32, int fog, uint16_t* out, uint32_t glowMask = 0);

// Window glass lit from inside at night: 3 kinds (warm lamp, pale, TV blue),
// each as the 3 glass entries (8..10) of a facade palette, per fog level
#define NUM_LIT_WIN 3
#define PAL_GLASS   8
extern uint16_t texLitWin[NUM_LIT_WIN][FOG_LEVELS][3];
#define SHOP_GLOW_MASK ((1u << 12) | (1u << 13) | (1u << 15))

// After the light changed: the fogged ground palettes and the lit windows
void tex_rebuildLit();
// Waves: rotates the water's tones a few times a second
void tex_animateWater(float timeSec);

#endif // TEXTURES_H
