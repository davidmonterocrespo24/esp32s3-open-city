/*
  ═══════════════════════════════════════════════════════════════
  OPEN CITY (working title) — ESP32-S3 handheld
  Original open-city action game in 2.5D. The sketch is thin on purpose:
  game.cpp owns the loop. See README.md and docs/ for the design.

  Memory map (ESP32-S3, 8 MB octal PSRAM):
    internal SRAM : framebuffer 150 KB, textures + ground palettes ~38 KB,
                    city map 22 KB, 2 x 5 KB DMA bands
    PSRAM         : 2 x 150 KB scanout snapshots
  ═══════════════════════════════════════════════════════════════
*/

#include <Arduino.h>
#include "game.h"

void setup() {
  game_setup();
}

void loop() {
  game_loop();
}
