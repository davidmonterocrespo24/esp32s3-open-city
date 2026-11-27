/*
  ═══════════════════════════════════════════════════════════════
  POLICE AND THE WANTED LEVEL (see police.h)
  ═══════════════════════════════════════════════════════════════
*/

#include "police.h"
#include "player.h"
#include "peds.h"
#include "combat.h"
#include "mathutil.h"
#include "config.h"

static float sHeat = 0.0f;
static float sUnseen = 0.0f;       // seconds no officer has seen the player
static float sSpawnTimer = 0.0f;
static float sBustTimer = 0.0f;
static float sOverTime = 0.0f;
static GameOver sOver = GO_NONE;

void police_addCrime(float heat) {
  if (sOver != GO_NONE) return;
  sHeat = fminF(sHeat + heat, 20.0f);
}

float police_heat() { return sHeat; }
void police_setHeat(float heat) { sHeat = heat; }

int police_stars() {
  return sHeat >= 12.0f ? 3 : (sHeat >= 6.0f ? 2 : (sHeat >= 1.5f ? 1 : 0));
}

static bool inView(const Camera& c, float x, float y) {
  const float dx = x - c.x, dy = y - c.y, depth = dx * c.dirX + dy * c.dirY;
  if (depth < 0.5f || depth > CAR_DRAW_DIST) return false;
  return fabsf(dx * c.rightX + dy * c.rightY) < depth * c.tanHalf + 3.0f;
}

static inline float dist2(float ax, float ay, float bx, float by) {
  return (ax - bx) * (ax - bx) + (ay - by) * (ay - by);
}

void police_update(float dt, const Camera& cam) {
  if (sOver != GO_NONE) { sOverTime += dt; return; }
  if (playerHealth <= 0.0f) { sOver = GO_WASTED; sOverTime = 0.0f; return; }
  const int stars = police_stars();

  // Who can see the player
  bool seen = false;
  int crewed = 0;
  for (int i = 0; i < numVehicles; i++) {
    const Vehicle& v = vehicles[i];
    if (v.role != VR_POLICE || !v.crew) continue;
    crewed++;
    if (!seen && dist2(v.x, v.y, player.x, player.y) < 45.0f * 45.0f && combat_los(v.x, v.y, player.x, player.y))
      seen = true;
  }
  for (int i = 0; i < MAX_PEDS && !seen; i++) {
    const Ped& p = peds[i];
    if (p.role == PR_COP && peds_alive(p) && dist2(p.x, p.y, player.x, player.y) < 45.0f * 45.0f &&
        combat_los(p.x, p.y, player.x, player.y))
      seen = true;
  }
  // Out of sight long enough, the heat cools (a star every ~7 s)
  if (stars > 0) {
    sUnseen = seen ? 0.0f : sUnseen + dt;
    if (sUnseen > 8.0f) sHeat = fmaxF(0.0f, sHeat - 0.7f * dt);
  } else {
    sHeat = fmaxF(0.0f, sHeat - 0.15f * dt);
  }

  // One police car per star, sent from out of sight
  sSpawnTimer -= dt;
  if (crewed < stars && sSpawnTimer <= 0.0f)
    sSpawnTimer = vehicles_spawnPolice(player.x, player.y, 55.0f, 90.0f) >= 0 ? 5.0f : 1.0f;

  // Stand down when the stars are gone; tidy up cars left far behind
  for (int i = 0; i < numVehicles; i++) {
    const Vehicle& v = vehicles[i];
    if (v.role != VR_POLICE) continue;
    const float d2 = dist2(v.x, v.y, player.x, player.y);
    if (!inView(cam, v.x, v.y) && ((stars == 0 && d2 > 30.0f * 30.0f) || d2 > 130.0f * 130.0f))
      vehicles_remove(i);
  }
  if (stars == 0) peds_removeCops(false, cam);

  // BUSTED: an officer at a slow player on foot, or a police car pinning
  // the player's stopped car
  bool pinned = false;
  if (player.mode == PM_FOOT) {
    for (int i = 0; i < MAX_PEDS && !pinned; i++) {
      const Ped& p = peds[i];
      pinned = p.role == PR_COP && peds_alive(p) && dist2(p.x, p.y, player.x, player.y) < 1.4f * 1.4f &&
               fabsf(player.speed) < 3.0f;
    }
  } else if (player.mode == PM_CAR) {
    const Vehicle& pc = vehicles[player.car];
    // an officer at the driver's door of a slow car pulls the player out
    float doorX, doorY;
    vehicles_doorPoint(pc, -1, doorX, doorY);
    if (fabsf(pc.speed) < 2.5f) {
      for (int i = 0; i < MAX_PEDS && !pinned; i++) {
        const Ped& p = peds[i];
        pinned = p.role == PR_COP && peds_alive(p) && dist2(p.x, p.y, doorX, doorY) < 1.3f * 1.3f;
      }
    }
    // or a police car pins it while it stands still
    for (int i = 0; i < numVehicles && !pinned && fabsf(pc.speed) < 1.2f; i++) {
      const Vehicle& v = vehicles[i];
      pinned = v.role == VR_POLICE && v.crew && dist2(v.x, v.y, player.x, player.y) < 6.5f * 6.5f;
    }
  }
  sBustTimer = pinned ? sBustTimer + dt : 0.0f;
  if (sBustTimer > 2.0f) { sOver = GO_BUSTED; sOverTime = 0.0f; }
}

CarControls police_drive(Vehicle& v, int self, float dt) {
  CarControls c = { 0.0f, 0.0f, 0.0f, false };
  if (!v.crew || sOver != GO_NONE) { c.brake = 1.0f; return c; }
  const float dx = player.x - v.x, dy = player.y - v.y, d = sqrtf(dx * dx + dy * dy);
  // Out of sight: drive the streets towards the player
  if (d > 30.0f || !combat_los(v.x, v.y, player.x, player.y))
    return vehicles_laneDrive(v, self, player.x, player.y, v.cruise);

  // In sight: straight at them, leading a moving car a little
  float tx = player.x, ty = player.y;
  if (player.mode == PM_CAR) {
    tx += vehicles[player.car].vx * 0.5f;
    ty += vehicles[player.car].vy * 0.5f;
  }
  const float err = angleDelta(v.heading, atan2f(ty - v.y, tx - v.x));
  c.steer = clampF(err * 2.2f, -1.0f, 1.0f);
  float want = player.mode == PM_FOOT ? clampF((d - 7.0f) * 0.9f, 0.0f, 14.0f)
                                      : clampF(d * 0.9f + fabsf(player.speed), 0.0f, 26.0f);
  if (fabsf(err) > 1.3f) want = fminF(want, 6.0f);
  const float s = v.speed;
  if (want < 0.3f && s < 0.6f) c.brake = 1.0f;
  else if (s < want - 0.3f) c.throttle = clampF((want - s) * 0.5f, 0.2f, 1.0f);
  else if (s > want + 0.3f) c.brake = clampF((s - want) * 0.4f, 0.1f, 1.0f);

  // Three stars: they shoot from the window
  v.gunTimer -= dt;
  if (police_stars() >= 3 && d < 22.0f && v.gunTimer <= 0.0f) {
    v.gunTimer = 1.2f;
    const float fx = cosf(v.heading), fy = sinf(v.heading);
    combat_shootAtPlayer(v.x + fx * 0.3f, v.y + fy * 0.3f, 1.4f, d);
  }

  // The officers get out: near a player on foot, or next to the player's
  // car once it is slowed down
  const bool carSlow = player.mode == PM_CAR && fabsf(vehicles[player.car].speed) < 3.5f && d < 12.0f;
  if (((player.mode == PM_FOOT && d < 18.0f) || carSlow) && fabsf(v.speed) < 2.0f) {
    float x, y;
    vehicles_doorPoint(v, -1, x, y);
    peds_spawnCop(x, y);
    vehicles_doorPoint(v, 1, x, y);
    peds_spawnCop(x, y);
    v.crew = false;
  }
  return c;
}

GameOver police_gameOver() { return sOver; }
float police_gameOverTime() { return sOverTime; }

void police_reset(const Camera& cam) {
  sHeat = 0.0f;
  sUnseen = 0.0f;
  sBustTimer = 0.0f;
  sSpawnTimer = 0.0f;
  sOver = GO_NONE;
  sOverTime = 0.0f;
  for (int i = 0; i < numVehicles; i++)
    if (vehicles[i].role == VR_POLICE) vehicles_remove(i);
  peds_removeCops(true, cam);
}
