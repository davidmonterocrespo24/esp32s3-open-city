/*
  ═══════════════════════════════════════════════════════════════
  PEOPLE ON FOOT (see peds.h)
  The sidewalk ring of block (bx, by) is the square inset metres in from
  the block's outer edge (the curb). s runs clockwise along it from the
  north-west corner: north side eastwards, east side southwards, ...
  ═══════════════════════════════════════════════════════════════
*/

#include "peds.h"
#include "city.h"
#include "config.h"
#include "colors.h"
#include "mathutil.h"
#include "player.h"
#include "vehicles.h"
#include "combat.h"
#include "police.h"
#include "props.h"

Ped peds[MAX_PEDS];

static uint32_t sRng = 7;
static uint32_t rnd() { sRng = sRng * 1664525u + 1013904223u; return sRng >> 8; }
static float rndF() { return (float)(rnd() & 0xFFFF) / 65535.0f; }

// ═══════════════════════════════════════════════════════════════
//  LOOKS
// ═══════════════════════════════════════════════════════════════
#define NUM_LOOKS 16
static PersonLook sLooks[NUM_LOOKS];
static PersonLook sCopLook;

static void makeLooks() {
  static const uint8_t kSkin[][3] = { { 236, 196, 160 }, { 214, 168, 128 }, { 170, 118, 80 }, { 110, 72, 48 } };
  static const uint8_t kHair[][3] = { { 30, 24, 20 }, { 70, 46, 28 }, { 150, 110, 60 }, { 200, 170, 110 }, { 120, 120, 124 } };
  static const uint8_t kShirt[][3] = { { 52, 100, 170 }, { 230, 230, 226 }, { 60, 130, 70 }, { 230, 180, 40 },
                                       { 120, 60, 140 }, { 70, 70, 74 }, { 200, 110, 140 }, { 40, 150, 160 },
                                       { 170, 90, 40 }, { 150, 150, 150 } };
  static const uint8_t kPants[][3] = { { 48, 64, 110 }, { 40, 40, 44 }, { 110, 96, 70 }, { 150, 140, 120 },
                                       { 60, 80, 60 }, { 90, 40, 40 } };
  static const uint8_t kShoes[][3] = { { 36, 34, 32 }, { 230, 230, 230 }, { 90, 60, 40 } };
#define PICK(t, h) rgb(t[(h) % (sizeof(t) / 3)][0], t[(h) % (sizeof(t) / 3)][1], t[(h) % (sizeof(t) / 3)][2])
  for (int i = 0; i < NUM_LOOKS; i++) {
    uint32_t h = hash32(0x9E0Bu + (uint32_t)i * 7919u);
    sLooks[i].skin = PICK(kSkin, h);
    sLooks[i].hair = PICK(kHair, h >> 4);
    sLooks[i].shirt = PICK(kShirt, h >> 8);
    sLooks[i].pants = PICK(kPants, h >> 14);
    sLooks[i].shoes = PICK(kShoes, h >> 20);
    sLooks[i].sleeve = (h >> 24) & 1 ? sLooks[i].shirt : sLooks[i].skin;   // long or short sleeves
  }
#undef PICK
  sCopLook.skin = rgb(214, 168, 128);
  sCopLook.hair = rgb(22, 22, 28);       // the cap, seen from behind
  sCopLook.shirt = rgb(44, 66, 128);
  sCopLook.pants = rgb(26, 32, 60);
  sCopLook.shoes = rgb(20, 20, 20);
  sCopLook.sleeve = sCopLook.shirt;
}

const PersonLook& peds_look(const Ped& p) {
  return p.role == PR_COP ? sCopLook : sLooks[p.look % NUM_LOOKS];
}

PersonPose peds_pose(const Ped& p) {
  PersonPose pose;
  pose.phase = p.animPhase;
  pose.stride = p.animAmount;
  pose.fall = p.fall;
  pose.blood = p.state == PS_DEAD ? clampF(p.timer * 0.3f, 0.0f, 1.0f) : 0.0f;
  pose.aim = p.aiming;
  return pose;
}

// ═══════════════════════════════════════════════════════════════
//  SIDEWALK RINGS
// ═══════════════════════════════════════════════════════════════
static const float BLOCK_M = BLOCK_CELLS * CELL_M;
static inline float blockOrigin(int b) { return (BORDER_CELLS + ROAD_CELLS + b * PERIOD_CELLS) * CELL_M; }
static inline float ringSide(const Ped& p) { return BLOCK_M - 2.0f * p.inset; }

// The block whose middle is nearest to coordinate v
static int blockOf(float v) {
  const float c0 = blockOrigin(0) + BLOCK_M * 0.5f;
  return iclamp((int)floorf((v - c0) / (PERIOD_CELLS * CELL_M) + 0.5f), 0, BLOCKS - 1);
}

static void ringPoint(const Ped& p, float s, float& x, float& y, float& h) {
  const float L = ringSide(p), x0 = blockOrigin(p.bx) + p.inset, y0 = blockOrigin(p.by) + p.inset;
  s = fmodf(s, 4.0f * L);
  if (s < 0.0f) s += 4.0f * L;
  int side = (int)(s / L);
  if (side > 3) side = 3;
  const float t = s - side * L;
  switch (side) {
    case 0:  x = x0 + t;     y = y0;         h = 0.0f; break;
    case 1:  x = x0 + L;     y = y0 + t;     h = (float)PI * 0.5f; break;
    case 2:  x = x0 + L - t; y = y0 + L;     h = (float)PI; break;
    default: x = x0;         y = y0 + L - t; h = -(float)PI * 0.5f; break;
  }
  if (p.dir < 0) h += (float)PI;
}

// Snap (bx, by, s) to the nearest point of the nearest block's ring
static void nearestRing(Ped& p) {
  p.bx = (int8_t)blockOf(p.x);
  p.by = (int8_t)blockOf(p.y);
  const float L = ringSide(p), x0 = blockOrigin(p.bx) + p.inset, y0 = blockOrigin(p.by) + p.inset;
  float lx = clampF(p.x - x0, 0.0f, L), ly = clampF(p.y - y0, 0.0f, L);
  if (lx > 0.0f && lx < L && ly > 0.0f && ly < L) {       // inside: to the nearest side
    const float dN = ly, dS = L - ly, dW = lx, dE = L - lx;
    const float m = fminF(fminF(dN, dS), fminF(dW, dE));
    if (m == dN) ly = 0.0f; else if (m == dS) ly = L; else if (m == dW) lx = 0.0f; else lx = L;
  }
  if (ly <= 0.0f) p.s = lx;
  else if (lx >= L) p.s = L + ly;
  else if (ly >= L) p.s = 2.0f * L + (L - lx);
  else p.s = 3.0f * L + (L - ly);
}

// ═══════════════════════════════════════════════════════════════
//  MOVEMENT
// ═══════════════════════════════════════════════════════════════
static bool pedBlocked(float x, float y) {
  const float r = 0.3f;
  return city_blockedAt(x - r, y - r) || city_blockedAt(x + r, y - r) ||
         city_blockedAt(x - r, y + r) || city_blockedAt(x + r, y + r) || props_blocked(x, y, r);
}

static void animate(Ped& p, float dt) {
  const float stride = p.speed > 3.0f ? 2.4f : 1.5f;
  p.animPhase = fmodf(p.animPhase + p.speed / stride * TWO_PI_F * dt, TWO_PI_F);
  const float want = clampF(p.speed / WALK_SPEED, 0.0f, 1.0f) * (p.speed > 3.0f ? 1.35f : 1.0f);
  p.animAmount += (want - p.animAmount) * approachK(8.0f, dt);
}

// Free movement towards a heading; walls turn the person aside
static void moveFree(Ped& p, float want, float speed, float dt) {
  static const float kTry[5] = { 0.0f, 0.7f, -0.7f, 1.5f, -1.5f };
  for (int k = 0; k < 5; k++) {
    const float h = want + kTry[k];
    const float nx = p.x + cosf(h) * speed * dt, ny = p.y + sinf(h) * speed * dt;
    if (pedBlocked(nx, ny)) continue;
    p.x = nx;
    p.y = ny;
    p.heading += angleDelta(p.heading, h) * approachK(10.0f, dt);
    p.speed = speed;
    return;
  }
  p.speed = 0.0f;
}

static void kill(Ped& p, float heading) {
  p.state = PS_DEAD;
  p.heading = heading;              // falls this way
  p.timer = 0.0f;
  p.speed = 0.0f;
  p.aiming = false;
}

// ═══════════════════════════════════════════════════════════════
//  SPAWNING
// ═══════════════════════════════════════════════════════════════
static void resetPed(Ped& p, PedRole role, PedState state) {
  p.role = role;
  p.state = state;
  p.speed = 0.0f;
  p.animPhase = rndF() * TWO_PI_F;
  p.animAmount = 0.0f;
  p.fall = 0.0f;
  p.timer = 0.0f;
  p.health = 1;
  p.look = (uint8_t)(rnd() % NUM_LOOKS);
  p.aiming = false;
  p.inset = 1.5f + rndF() * 1.5f;        // behind the lamps and street trees, in front of the booths
  p.dir = (rnd() & 1) ? 1 : -1;
}

// On a sidewalk near (px, py), between minD and maxD away; with a camera,
// never inside the near part of the view (people do not pop in)
static bool spawnCivilian(Ped& p, float px, float py, const Camera* cam, float minD, float maxD) {
  const int pbx = blockOf(px), pby = blockOf(py);
  for (int tries = 0; tries < 40; tries++) {
    resetPed(p, PR_CIVILIAN, PS_WALK);
    p.bx = (int8_t)iclamp(pbx + (int)(rnd() % 3) - 1, 0, BLOCKS - 1);   // this block or a neighbour
    p.by = (int8_t)iclamp(pby + (int)(rnd() % 3) - 1, 0, BLOCKS - 1);
    p.s = rndF() * 4.0f * ringSide(p);
    float x, y, h;
    ringPoint(p, p.s, x, y, h);
    const float dx = x - px, dy = y - py, d = sqrtf(dx * dx + dy * dy);
    if (d < minD || d > maxD) continue;
    if (cam) {
      const float rx = x - cam->x, ry = y - cam->y;
      const float depth = rx * cam->dirX + ry * cam->dirY, side = rx * cam->rightX + ry * cam->rightY;
      if (depth > 0.0f && d < 55.0f && fabsf(side) < depth * cam->tanHalf + 3.0f) continue;
    }
    if (pedBlocked(x, y)) continue;
    p.x = x;
    p.y = y;
    p.heading = h;
    p.speed = 1.1f + rndF() * 0.6f;
    return true;
  }
  p.role = PR_NONE;
  return false;
}

// A free slot past the civilians (officers, pulled-out drivers), or -1
static int extraSlot() {
  for (int i = CIVILIANS; i < MAX_PEDS; i++)
    if (peds[i].role == PR_NONE) return i;
  for (int i = CIVILIANS; i < MAX_PEDS; i++)          // else a body lying in the street
    if (peds[i].state == PS_DEAD) return i;
  return -1;
}

void peds_spawnFleeing(float x, float y, float fromX, float fromY) {
  const int i = extraSlot();
  if (i < 0) return;
  Ped& p = peds[i];
  resetPed(p, PR_CIVILIAN, PS_FLEE);
  p.x = x;
  p.y = y;
  p.fromX = fromX;
  p.fromY = fromY;
  p.heading = atan2f(y - fromY, x - fromX);
  p.timer = 8.0f;
}

void peds_spawnCop(float x, float y) {
  const int i = extraSlot();
  if (i < 0) return;
  Ped& p = peds[i];
  resetPed(p, PR_COP, PS_CHASE);
  p.x = x;
  p.y = y;
  p.health = 2;
  p.timer = 0.8f;                    // first shot
  p.heading = atan2f(player.y - y, player.x - x);
}

void peds_removeCops(bool all, const Camera& cam) {
  for (int i = 0; i < MAX_PEDS; i++) {
    Ped& p = peds[i];
    if (p.role != PR_COP) continue;
    const float rx = p.x - cam.x, ry = p.y - cam.y;
    const float depth = rx * cam.dirX + ry * cam.dirY, side = rx * cam.rightX + ry * cam.rightY;
    const bool seen = depth > 0.0f && depth < 60.0f && fabsf(side) < depth * cam.tanHalf + 3.0f;
    if (all || !seen) p.role = PR_NONE;
  }
}

void peds_init(uint32_t seed, float playerX, float playerY) {
  sRng = seed * 747796405u + 3u;
  makeLooks();
  for (int i = 0; i < MAX_PEDS; i++) peds[i].role = PR_NONE;
  for (int i = 0; i < CIVILIANS; i++) spawnCivilian(peds[i], playerX, playerY, nullptr, 6.0f, 45.0f);
}

// ═══════════════════════════════════════════════════════════════
//  EVENTS
// ═══════════════════════════════════════════════════════════════
void peds_scare(float x, float y, float radius) {
  for (int i = 0; i < MAX_PEDS; i++) {
    Ped& p = peds[i];
    if (p.role != PR_CIVILIAN || p.state == PS_DEAD) continue;
    const float dx = p.x - x, dy = p.y - y;
    if (dx * dx + dy * dy > radius * radius) continue;
    p.state = PS_FLEE;
    p.fromX = x;
    p.fromY = y;
    p.timer = 6.0f + rndF() * 4.0f;
  }
}

void peds_hit(int i, float fromX, float fromY, bool byPlayer) {
  Ped& p = peds[i];
  if (!peds_alive(p)) return;
  if (--p.health > 0) return;
  kill(p, atan2f(p.y - fromY, p.x - fromX));
  if (byPlayer) police_addCrime(p.role == PR_COP ? 4.0f : 2.0f);
}

// ═══════════════════════════════════════════════════════════════
//  UPDATE
// ═══════════════════════════════════════════════════════════════
static void copUpdate(Ped& p, float dt) {
  // At a player in a car, aim for the driver's door: that is where the arrest happens
  float gx = player.x, gy = player.y;
  const bool driving = player.mode == PM_CAR;
  if (driving) vehicles_doorPoint(vehicles[player.car], -1, gx, gy);
  const float dx = gx - p.x, dy = gy - p.y, d = sqrtf(dx * dx + dy * dy);
  const float toward = atan2f(dy, dx);
  p.aiming = false;
  if (police_gameOver() != GO_NONE) { p.speed = 0.0f; return; }
  const bool los = d < 30.0f && combat_los(p.x, p.y, player.x, player.y);
  const bool carSlow = driving && fabsf(vehicles[player.car].speed) < 2.5f;
  if (d > 11.0f || !los || (carSlow && d > 0.8f)) {
    moveFree(p, toward, 4.8f, dt);                   // run at them (to the door of a slow car)
    return;
  }
  // In range: face the player and shoot; walk in for the arrest when close
  p.speed = 0.0f;
  if (!driving && d < 4.0f && d > 1.0f) moveFree(p, toward, 1.8f, dt);
  p.heading += angleDelta(p.heading, toward) * approachK(12.0f, dt);
  if (carSlow) return;                               // at the door: hands, not guns
  p.aiming = true;
  p.timer -= dt;
  if (p.timer > 0.0f) return;
  p.timer = 0.9f + rndF() * 0.5f;
  const float hx = cosf(p.heading), hy = sinf(p.heading);
  combat_shootAtPlayer(p.x + hx * 0.66f - hy * 0.26f, p.y + hy * 0.66f + hx * 0.26f, 1.42f,
                       sqrtf((player.x - p.x) * (player.x - p.x) + (player.y - p.y) * (player.y - p.y)));
}

void peds_update(float dt, const Camera& cam) {
  const Vehicle* pcar = player.mode == PM_CAR ? &vehicles[player.car] : nullptr;
  for (int i = 0; i < MAX_PEDS; i++) {
    Ped& p = peds[i];
    if (p.role == PR_NONE) {
      if (i < CIVILIANS) spawnCivilian(p, player.x, player.y, &cam, 28.0f, 60.0f);
      continue;
    }
    switch (p.state) {
      case PS_WALK: {
        p.s += p.dir * p.speed * dt;
        float h;
        ringPoint(p, p.s, p.x, p.y, h);
        p.heading += angleDelta(p.heading, h) * approachK(9.0f, dt);
        // jump out of the way of the player's car coming at them
        if (pcar && fabsf(pcar->speed) > 6.0f) {
          const float dx = p.x - pcar->x, dy = p.y - pcar->y;
          const float ahead = dx * cosf(pcar->heading) + dy * sinf(pcar->heading);
          if (ahead > 0.0f && ahead < 12.0f && dx * dx + dy * dy < 100.0f) {
            p.state = PS_FLEE;
            p.fromX = pcar->x;
            p.fromY = pcar->y;
            p.timer = 3.0f + rndF() * 2.0f;
          }
        }
        break;
      }
      case PS_RETURN: {
        Ped t = p;
        nearestRing(t);
        float tx, ty, h;
        ringPoint(t, t.s, tx, ty, h);
        const float dx = tx - p.x, dy = ty - p.y;
        if (dx * dx + dy * dy < 0.16f) {
          p.bx = t.bx; p.by = t.by; p.s = t.s;
          p.state = PS_WALK;
          p.speed = 1.1f + rndF() * 0.6f;
        } else {
          moveFree(p, atan2f(dy, dx), 1.5f, dt);
        }
        break;
      }
      case PS_FLEE:
        moveFree(p, atan2f(p.y - p.fromY, p.x - p.fromX) + sinf(p.animPhase * 0.3f) * 0.3f, 4.6f, dt);
        p.timer -= dt;
        if (p.timer <= 0.0f) p.state = PS_RETURN;
        break;
      case PS_CHASE:
        copUpdate(p, dt);
        break;
      case PS_DEAD:
        p.fall = fminF(1.0f, p.fall + dt * 3.0f);
        p.timer += dt;
        p.speed = 0.0f;
        break;
    }
    if (p.state != PS_DEAD) {
      animate(p, dt);
      // Cars push people aside, or run them over
      const float ox = p.x, oy = p.y;
      int who;
      const float impact = vehicles_pushPerson(p.x, p.y, 0.3f, &who);
      if (impact > 3.0f && who >= 0) {
        kill(p, vehicles[who].heading);
        if (vehicles[who].role == VR_PLAYER) police_addCrime(p.role == PR_COP ? 4.0f : 2.0f);
      } else if (p.state == PS_WALK && (fabsf(p.x - ox) > 0.01f || fabsf(p.y - oy) > 0.01f)) {
        p.state = PS_RETURN;                           // pushed off the sidewalk line
      }
    }
    // Far behind: civilians start again nearby, the rest go
    const float dx = p.x - player.x, dy = p.y - player.y, d2 = dx * dx + dy * dy;
    if (d2 > 70.0f * 70.0f || (p.state == PS_DEAD && p.timer > 30.0f && d2 > 25.0f * 25.0f)) {
      if (i < CIVILIANS) spawnCivilian(p, player.x, player.y, &cam, 28.0f, 60.0f);
      else p.role = PR_NONE;
    }
  }
}
