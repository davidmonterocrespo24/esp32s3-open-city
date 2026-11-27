/*
  ═══════════════════════════════════════════════════════════════
  RGB565 HELPERS
  ═══════════════════════════════════════════════════════════════
*/

#ifndef COLORS_H
#define COLORS_H

#include <stdint.h>

#define COL_BLACK   0x0000
#define COL_WHITE   0xFFFF
#define COL_RED     0xF800
#define COL_YELLOW  0xFFE0
#define COL_ORANGE  0xFD20
#define COL_GREEN   0x07E0
#define COL_GREY    0x7BEF
#define COL_CYAN    0x07FF

static inline uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// fg over bg, a32 = 0..32 (32 = fg)
static inline uint16_t blend565(uint16_t fg, uint16_t bg, uint32_t a32) {
  uint32_t f = (fg | ((uint32_t)fg << 16)) & 0x07E0F81Fu;
  uint32_t b = (bg | ((uint32_t)bg << 16)) & 0x07E0F81Fu;
  uint32_t r = ((((f - b) * a32) >> 5) + b) & 0x07E0F81Fu;
  return (uint16_t)(r | (r >> 16));
}

// Saturating add
static inline uint16_t add565(uint16_t a, uint16_t b) {
  uint32_t r = (a & 0xF800) + (b & 0xF800); if (r > 0xF800) r = 0xF800;
  uint32_t g = (a & 0x07E0) + (b & 0x07E0); if (g > 0x07E0) g = 0x07E0;
  uint32_t bl = (a & 0x001F) + (b & 0x001F); if (bl > 0x001F) bl = 0x001F;
  return (uint16_t)(r | g | bl);
}

// c * s32 / 32 (s32 = 0..32)
static inline uint16_t scale565(uint16_t c, uint32_t s32) {
  return blend565(c, 0, s32);
}

// RGB565 -> 8-bit channels
static inline void unpack565(uint16_t c, int& r, int& g, int& b) {
  r = ((c >> 11) & 31) * 255 / 31;
  g = ((c >> 5) & 63) * 255 / 63;
  b = (c & 31) * 255 / 31;
}

#endif // COLORS_H
