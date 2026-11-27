/*
  ═══════════════════════════════════════════════════════════════
  GAME LOOP
  ═══════════════════════════════════════════════════════════════
*/

#ifndef GAME_H
#define GAME_H

void game_setup();
void game_loop();

// Harness hooks (headless renderer)
void game_debugPlacePlayer(float x, float y, float heading);   // and snap the camera
void game_debugSetHeat(float heat);                            // wanted level (see police.h)

#endif // GAME_H
