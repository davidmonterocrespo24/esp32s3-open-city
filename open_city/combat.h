/*
  ═══════════════════════════════════════════════════════════════
  COMBAT: the player's pistol, health, shot effects
  B fires (held: one shot every 0.32 s). The pistol aims itself at
  the best target in front of the player (nearest, most centred, in
  line of sight). L1 locks on: the player turns to face the target.
  ═══════════════════════════════════════════════════════════════
*/

#ifndef COMBAT_H
#define COMBAT_H

#include "render_world.h"

extern float playerHealth;     // 0..100

// No building between the two points (m)
bool combat_los(float x0, float y0, float x1, float y1);

// One shot seen on screen: muzzle flash at the gun, a tracer to the hit
// point, blood or a spark there
void combat_shotFx(float gx, float gy, float gh, float hx, float hy, float hh, bool blood);

void combat_playerUpdate(bool fire, bool lock, float dt);
bool combat_playerAiming();     // arm raised (lock held or just fired)
int  combat_target();           // peds[] index the pistol aims at, -1 none

void combat_damagePlayer(float amount);

// An officer's shot from (gx, gy, gh) at the player, dist metres away:
// may hit (the player, and their car while driving), with all the effects
void combat_shootAtPlayer(float gx, float gy, float gh, float dist);

// Smoke from damaged cars, fire from dead ones (call once a frame)
void combat_carSmoke(float dt);
float combat_hurtFlash();       // 0..1 red flash after taking damage

void combat_updateFx(float dt);
void combat_drawFx(const Camera& c);
void combat_reset();            // full health, no effects

#endif // COMBAT_H
