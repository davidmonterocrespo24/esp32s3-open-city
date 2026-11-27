/*
  ═══════════════════════════════════════════════════════════════
  HUD, MINIMAP AND MENUS
  In play: health, wanted stars, the pistol's target, speed, hints and
  a radar in the bottom-left corner. The radar turns with the camera
  (the view direction is up) and shows ~145 m around the player, with
  police cars as flashing blips (on the edge when farther).
  Screens: the title (over a camera following traffic), pause, the
  controls, and the whole city map (north up).
  ═══════════════════════════════════════════════════════════════
*/

#ifndef UI_H
#define UI_H

#include "render_world.h"

struct HudStats { float fps, frameMs, lcdFps; };

enum PauseItem { PI_RESUME = 0, PI_MAP, PI_CONTROLS, PI_RESTART, PI_COUNT };

void ui_init();
void ui_drawHUD(const Camera& cam, const HudStats& st, unsigned long nowMs);
void ui_drawTitle(unsigned long nowMs);
void ui_drawPause(int selected);
void ui_drawControls();
void ui_drawMap(unsigned long nowMs);

#endif // UI_H
