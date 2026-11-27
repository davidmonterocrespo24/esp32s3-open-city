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
void game_debugStartPlay();                                    // skip the title
void game_debugPlacePlayer(float x, float y, float heading);   // and snap the camera
void game_debugSetHeat(float heat);                            // wanted level (see police.h)
void game_debugSetHour(float hour);                            // time of day
void game_debugPolice(float x, float y, float heading);        // a crewed police car there

#endif // GAME_H
