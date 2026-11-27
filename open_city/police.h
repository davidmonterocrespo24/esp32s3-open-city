/*
  ═══════════════════════════════════════════════════════════════
  POLICE AND THE WANTED LEVEL
  Crimes add heat: a shot fired 0.25, a carjacking 1, a civilian
  killed 2, an officer killed 4. Heat makes stars: 1 star from 1.5,
  2 from 6, 3 from 12. Each star brings one police car, driving the
  streets towards the player and straight at them once in sight. When
  a car stops near a player on foot, two officers get out and chase.
  Out of the police's sight for 8 s the heat cools and the stars go.
  BUSTED: an officer reaches a player on foot, or a police car pins
  the player's stopped car, for 2 s. WASTED: health reaches 0.
  ═══════════════════════════════════════════════════════════════
*/

#ifndef POLICE_H
#define POLICE_H

#include "render_world.h"
#include "vehicles.h"

enum GameOver : uint8_t { GO_NONE = 0, GO_BUSTED, GO_WASTED };

void police_addCrime(float heat);
float police_heat();
int  police_stars();
void police_setHeat(float heat);        // harness hook

void police_update(float dt, const Camera& cam);
// Controls for a police car (called by vehicles_update)
CarControls police_drive(Vehicle& v, int self, float dt);

GameOver police_gameOver();
float police_gameOverTime();             // seconds since busted / wasted
void police_reset(const Camera& cam);    // after the player starts again

#endif // POLICE_H
