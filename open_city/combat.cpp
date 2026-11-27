/*
  ═══════════════════════════════════════════════════════════════
  COMBAT (see combat.h)
  ═══════════════════════════════════════════════════════════════
*/

#include "combat.h"
#include "city.h"
#include "colors.h"
#include "gfx.h"
#include "mathutil.h"
#include "peds.h"
#include "player.h"
#include "police.h"
#include "vehicles.h"

float playerHealth = 100.0f;

static float sCooldown = 0.0f;   // to the next shot
static float sAimTimer = 0.0f;   // arm stays up a moment after a shot
static float sHurt = 0.0f;
static bool  sLock = false;
static int   sTarget = -1;

static uint32_t sRng = 99;
static float rndF() { sRng = sRng * 1664525u + 1013904223u; return (float)((sRng >> 8) & 0xFFFF) / 65535.0f; }

bool combat_los(float x0, float y0, float x1, float y1) {
  const float dx = x1 - x0, dy = y1 - y0;
  const int n = (int)(sqrtf(dx * dx + dy * dy) * 2.0f) + 1;     // every half metre
  for (int i = 1; i < n; i++) {
    const float t = (float)i / n;
    if (city_solidAt(x0 + dx * t, y0 + dy * t)) return false;
  }
  return true;
}

// ═══════════════════════════════════════════════════════════════
//  EFFECTS
// ═══════════════════════════════════════════════════════════════
enum FxType : uint8_t { FX_NONE = 0, FX_TRACER, FX_FLASH, FX_BLOOD, FX_SPARK, FX_SMOKE, FX_DARK_SMOKE, FX_FIRE };
struct Fx { FxType type; float t, life; float x, y, h, x2, y2, h2; };
#define MAX_FX 64
static Fx sFx[MAX_FX];

static void addFx(FxType type, float life, float x, float y, float h, float x2 = 0, float y2 = 0, float h2 = 0) {
  int slot = 0;
  float oldest = -1.0f;
  for (int i = 0; i < MAX_FX; i++) {
    if (sFx[i].type == FX_NONE) { slot = i; break; }
    if (sFx[i].t > oldest) { oldest = sFx[i].t; slot = i; }
  }
  Fx& f = sFx[slot];
  f.type = type; f.t = 0.0f; f.life = life;
  f.x = x; f.y = y; f.h = h; f.x2 = x2; f.y2 = y2; f.h2 = h2;
}

void combat_shotFx(float gx, float gy, float gh, float hx, float hy, float hh, bool blood) {
  addFx(FX_FLASH, 0.07f, gx, gy, gh);
  addFx(FX_TRACER, 0.08f, gx, gy, gh, hx, hy, hh);
  addFx(blood ? FX_BLOOD : FX_SPARK, blood ? 0.35f : 0.18f, hx, hy, hh);
}

void combat_updateFx(float dt) {
  for (int i = 0; i < MAX_FX; i++) {
    Fx& f = sFx[i];
    if (f.type == FX_NONE) continue;
    f.t += dt;
    if (f.t >= f.life) f.type = FX_NONE;
  }
  sHurt = fmaxF(0.0f, sHurt - dt * 2.5f);
}

// Projected and in front of the buildings of its column
static bool fxPoint(const Camera& c, float x, float y, float h, float& sx, float& sy, float& d) {
  if (!camera_project(c, x, y, h, sx, sy, d)) return false;
  const int px = (int)sx;
  if (px < 0 || px >= SCR_W) return false;
  return renderColIZ[px] <= 1.0f / d;
}

void combat_drawFx(const Camera& c) {
  for (int i = 0; i < MAX_FX; i++) {
    const Fx& f = sFx[i];
    if (f.type == FX_NONE) continue;
    const float k = 1.0f - f.t / f.life;
    float sx, sy, d;
    if (!fxPoint(c, f.x, f.y, f.h, sx, sy, d)) continue;
    const float ppm = c.focal / d;                       // pixels per metre there
    switch (f.type) {
      case FX_FLASH: {
        const int r = imax(3, (int)(0.35f * ppm));
        gfx_glow((int)sx, (int)sy, r, rgb(255, 220, 120), (int)(32 * k));
        gfx_glow((int)sx, (int)sy, r / 2 + 1, COL_WHITE, (int)(32 * k));
        break;
      }
      case FX_TRACER: {
        float ex, ey, ed;
        if (!camera_project(c, f.x2, f.y2, f.h2, ex, ey, ed)) break;
        gfx_line((int)sx, (int)sy, (int)ex, (int)ey, rgb(255, 240, 170));
        break;
      }
      case FX_BLOOD:
        gfx_glow((int)sx, (int)sy, imax(2, (int)(0.3f * ppm * (0.6f + f.t / f.life))), rgb(190, 16, 16), (int)(30 * k));
        break;
      case FX_SPARK:
        gfx_glow((int)sx, (int)sy, imax(2, (int)(0.15f * ppm)), rgb(255, 210, 120), (int)(30 * k));
        break;
      case FX_SMOKE:
      case FX_DARK_SMOKE: {
        // a puff that rises (fxPoint used its start height: re-project as it rises)
        const float age = f.t / f.life;
        if (!camera_project(c, f.x + f.x2 * f.t, f.y + f.y2 * f.t, f.h + 0.9f * f.t, sx, sy, d)) break;
        const int r = imax(2, (int)((0.25f + 0.7f * age) * c.focal / d));
        const bool dark = f.type == FX_DARK_SMOKE;
        gfx_fillEllipse((int)sx, (int)sy, r, r * 4 / 5 + 1, dark ? rgb(40, 40, 42) : rgb(170, 170, 168),
                        GFX_BLEND, (int)((dark ? 16 : 11) * k));
        break;
      }
      case FX_FIRE:
        gfx_glow((int)sx, (int)sy, imax(2, (int)(0.45f * ppm)), rgb(255, 120, 20), (int)(30 * k));
        gfx_glow((int)sx, (int)sy, imax(1, (int)(0.2f * ppm)), rgb(255, 230, 120), (int)(30 * k));
        break;
      default: break;
    }
  }
}

// ═══════════════════════════════════════════════════════════════
//  THE PLAYER'S PISTOL
// ═══════════════════════════════════════════════════════════════
void combat_playerUpdate(bool fire, bool lock, float dt) {
  sCooldown -= dt;
  sAimTimer -= dt;
  sLock = lock;
  if (player.mode != PM_FOOT || police_gameOver() != GO_NONE) { sTarget = -1; return; }

  // The best target: near, centred, in sight (a wider cone while locking on)
  const float maxAng = lock ? 1.2f : 0.7f;
  int best = -1;
  float bestScore = 1e9f;
  for (int i = 0; i < MAX_PEDS; i++) {
    const Ped& p = peds[i];
    if (!peds_alive(p)) continue;
    const float dx = p.x - player.x, dy = p.y - player.y, d = sqrtf(dx * dx + dy * dy);
    if (d < 0.3f || d > 32.0f) continue;
    const float ang = fabsf(angleDelta(player.heading, atan2f(dy, dx)));
    if (ang > maxAng) continue;
    const float score = d + ang * 12.0f;
    if (score >= bestScore || !combat_los(player.x, player.y, p.x, p.y)) continue;
    bestScore = score;
    best = i;
  }
  sTarget = best;
  if (lock && best >= 0) {
    const float b = atan2f(peds[best].y - player.y, peds[best].x - player.x);
    player.heading += angleDelta(player.heading, b) * approachK(14.0f, dt);
  }
  if (!fire || sCooldown > 0.0f) return;

  sCooldown = 0.32f;
  sAimTimer = 1.2f;
  if (best >= 0) player.heading = atan2f(peds[best].y - player.y, peds[best].x - player.x);
  const float fx = cosf(player.heading), fy = sinf(player.heading);
  const float gx = player.x + fx * 0.66f - fy * 0.26f, gy = player.y + fy * 0.66f + fx * 0.26f;
  const float gh = 1.42f;
  float hx, hy, hh = 1.25f;
  bool blood = false;
  if (best >= 0) {
    const Ped& t = peds[best];
    const float d = sqrtf((t.x - player.x) * (t.x - player.x) + (t.y - player.y) * (t.y - player.y));
    hx = t.x; hy = t.y; hh = 1.2f;
    if (rndF() < 0.97f - d * 0.012f) {
      peds_hit(best, player.x, player.y, true);
      blood = true;
    } else {
      hx += (rndF() - 0.5f) * 1.2f; hy += (rndF() - 0.5f) * 1.2f; hh += (rndF() - 0.5f) * 0.6f;
    }
  } else {
    float t = 0.6f;                                    // straight on to a wall, or 35 m
    while (t < 35.0f && !city_solidAt(gx + fx * t, gy + fy * t)) t += 0.5f;
    hx = gx + fx * t; hy = gy + fy * t;
  }
  combat_shotFx(gx, gy, gh, hx, hy, hh, blood);
  peds_scare(player.x, player.y, 30.0f);
  police_addCrime(0.25f);
}

void combat_shootAtPlayer(float gx, float gy, float gh, float dist) {
  const bool driving = player.mode == PM_CAR;
  const bool hit = rndF() < 0.55f - dist * 0.025f;
  float tx = player.x, ty = player.y, th = driving ? 1.0f : 1.2f;
  if (!hit) { tx += (rndF() - 0.5f) * 1.6f; ty += (rndF() - 0.5f) * 1.6f; th += (rndF() - 0.5f) * 0.8f; }
  combat_shotFx(gx, gy, gh, tx, ty, th, hit && !driving);
  if (hit) {
    combat_damagePlayer(driving ? 3.0f : 6.0f);
    if (driving) vehicles_damage(player.car, 5.0f);
  }
  peds_scare(gx, gy, 20.0f);
}

void combat_carSmoke(float dt) {
  static float acc = 0.0f;
  acc += dt;
  if (acc < 0.1f) return;                       // ten puffs a second at most per car
  acc = 0.0f;
  for (int i = 0; i < numVehicles; i++) {
    const Vehicle& v = vehicles[i];
    if (v.role == VR_NONE || v.health >= 50.0f) continue;
    const float dx = v.x - player.x, dy = v.y - player.y;
    if (dx * dx + dy * dy > 70.0f * 70.0f) continue;
    if (v.health >= 25.0f && rndF() < 0.5f) continue;   // light damage: fewer puffs
    // from under the bonnet, drifting back with the car's motion
    const float fx = cosf(v.heading), fy = sinf(v.heading);
    const float hx = v.x + fx * 1.6f, hy = v.y + fy * 1.6f;
    addFx(v.health < 25.0f ? FX_DARK_SMOKE : FX_SMOKE, 1.3f, hx, hy, 1.1f,
          -v.vx * 0.3f + (rndF() - 0.5f) * 0.4f, -v.vy * 0.3f + (rndF() - 0.5f) * 0.4f, 0.0f);
    if (v.health <= 0.0f) addFx(FX_FIRE, 0.15f, hx, hy, 1.05f);
  }
}

bool combat_playerAiming() { return player.mode == PM_FOOT && (sLock || sAimTimer > 0.0f); }
int combat_target() { return sTarget; }

void combat_damagePlayer(float amount) {
  if (police_gameOver() != GO_NONE) return;
  playerHealth = fmaxF(0.0f, playerHealth - amount);
  sHurt = 1.0f;
}

float combat_hurtFlash() { return sHurt; }

void combat_reset() {
  playerHealth = 100.0f;
  for (int i = 0; i < MAX_FX; i++) sFx[i].type = FX_NONE;
  sTarget = -1;
  sHurt = 0.0f;
  sCooldown = sAimTimer = 0.0f;
}
