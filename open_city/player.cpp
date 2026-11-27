/*
  ═══════════════════════════════════════════════════════════════
  PLAYER + FOLLOW CAMERA (see player.h)
  ═══════════════════════════════════════════════════════════════
*/

#include "player.h"
#include "city.h"
#include "config.h"
#include "mathutil.h"
#include "combat.h"
#include "peds.h"
#include "police.h"
#include "props.h"

Player player;

static const float JACK_TIME = 0.9f;    // pulling a driver out
static float sHitCooldown = 0.0f;       // between two hits by cars

static float sCamYaw = 0.0f;
static float sCamDist = CAM_DIST;
static float sDrive = 0.0f;          // camera framing: 0 walking .. 1 driving

void player_init() {
  Player& p = player;
  city_spawn(p.x, p.y, p.heading);
  p.mode = PM_FOOT;
  p.car = -1;
  p.speed = 0.0f;
  p.animPhase = 0.0f;
  p.animAmount = 0.0f;
  p.running = false;
  p.nearCar = -1;
  p.jackTime = 0.0f;
  sCamYaw = p.heading;
  sCamDist = CAM_DIST;
  sDrive = 0.0f;
}

// The collision circle, tested at the four corners of its bounding square
static bool blocked(float x, float y) {
  const float r = PLAYER_RADIUS;
  return city_blockedAt(x - r, y - r) || city_blockedAt(x + r, y - r) ||
         city_blockedAt(x - r, y + r) || city_blockedAt(x + r, y + r) || props_blocked(x, y, r);
}

static void updateFoot(const InputState& in, const InputState& prev, float dt) {
  Player& p = player;
  p.heading += in.stickX * TURN_RATE * dt;
  p.heading = angleDelta(0.0f, p.heading);

  const float fwd = -in.stickY;
  p.running = in.a && fwd > 0.2f;
  const float target = fwd > 0.0f ? fwd * (p.running ? RUN_SPEED : WALK_SPEED) : fwd * BACK_SPEED;
  p.speed += (target - p.speed) * approachK(MOVE_ACCEL, dt);
  if (fabsf(p.speed) < 0.02f && target == 0.0f) p.speed = 0.0f;

  // Move one axis at a time, so the player slides along walls; cars push back
  const float dx = cosf(p.heading) * p.speed * dt, dy = sinf(p.heading) * p.speed * dt;
  if (!blocked(p.x + dx, p.y)) p.x += dx;
  if (!blocked(p.x, p.y + dy)) p.y += dy;
  const float impact = vehicles_pushPerson(p.x, p.y, PLAYER_RADIUS);
  sHitCooldown -= dt;
  if (impact > 4.0f && sHitCooldown <= 0.0f) {      // hit by a car
    combat_damagePlayer(impact * 2.5f);
    sHitCooldown = 0.6f;
  }

  // Walk cycle: one full cycle (two steps) per stride
  const float stride = p.running ? 2.4f : 1.5f;
  float pace = fabsf(p.speed) / stride;
  float want = clampF(fabsf(p.speed) / WALK_SPEED, 0.0f, 1.0f) * (p.running ? 1.35f : 1.0f);
  if (fabsf(p.speed) < 0.2f && fabsf(in.stickX) > 0.3f) {   // turning on the spot: small steps
    pace = 0.9f;
    want = 0.35f;
  }
  p.animPhase = fmodf(p.animPhase + pace * TWO_PI_F * dt, TWO_PI_F);
  p.animAmount += (want - p.animAmount) * approachK(8.0f, dt);

  // Get in a car: parked or an empty police car at once, from traffic by
  // pulling the driver out
  p.nearCar = vehicles_carToEnter(p.x, p.y);
  if (in.triangle && !prev.triangle && p.nearCar >= 0) {
    p.car = p.nearCar;
    p.nearCar = -1;
    p.speed = 0.0f;
    p.animAmount = 0.0f;
    Vehicle& v = vehicles[p.car];
    if (v.role == VR_TRAFFIC) {
      v.role = VR_PARKED;                             // the driver stamps on the brake
      p.mode = PM_JACK;
      p.jackTime = 0.0f;
    } else {
      v.role = VR_PLAYER;
      v.crew = false;
      p.mode = PM_CAR;
    }
  }
}

static void updateJack(float dt) {
  Player& p = player;
  Vehicle& v = vehicles[p.car];
  // At the driver's door, facing the car
  vehicles_doorPoint(v, -1, p.x, p.y);
  p.heading = v.heading + (float)PI * 0.5f;
  p.jackTime += dt;
  if (p.jackTime < JACK_TIME) return;
  float dx, dy;
  vehicles_doorPoint(v, -1, dx, dy);
  const float ox = dx - (-sinf(v.heading)) * 0.7f, oy = dy - cosf(v.heading) * 0.7f;
  peds_spawnFleeing(city_blockedAt(ox, oy) ? dx : ox, city_blockedAt(ox, oy) ? dy : oy, v.x, v.y);
  v.role = VR_PLAYER;
  p.mode = PM_CAR;
  police_addCrime(1.0f);
}

static void updateCar(const InputState& in, const InputState& prev, CarControls& d) {
  Player& p = player;
  Vehicle& v = vehicles[p.car];
  // A / B, or the stick pushed well up / down
  d.throttle = fmaxF(in.a ? 1.0f : 0.0f, clampF((-in.stickY - 0.5f) * 2.0f, 0.0f, 1.0f));
  d.brake = fmaxF(in.b ? 1.0f : 0.0f, clampF((in.stickY - 0.5f) * 2.0f, 0.0f, 1.0f));
  d.steer = in.stickX;
  d.handbrake = in.l1;

  // Get out once the car has nearly stopped; it stays parked there
  float ex, ey;
  if (in.triangle && !prev.triangle && fabsf(v.speed) < 2.5f && vehicles_exitPoint(v, ex, ey)) {
    v.role = VR_PARKED;
    p.mode = PM_FOOT;
    p.car = -1;
    p.x = ex;
    p.y = ey;
    p.heading = v.heading;
    p.speed = 0.0f;
    d.throttle = 0.0f;
    d.brake = 1.0f;
  }
}

void player_update(const InputState& in, const InputState& prev, float dt, CarControls& drive) {
  drive.throttle = drive.brake = drive.steer = 0.0f;
  drive.handbrake = false;
  if (player.mode == PM_FOOT) updateFoot(in, prev, dt);
  else if (player.mode == PM_JACK) updateJack(dt);
  else updateCar(in, prev, drive);
}

void player_respawn() {
  Player& p = player;
  if (p.car >= 0 && (p.mode == PM_CAR || p.mode == PM_JACK)) vehicles[p.car].role = VR_PARKED;
  city_spawn(p.x, p.y, p.heading);
  p.mode = PM_FOOT;
  p.car = -1;
  p.speed = 0.0f;
  p.animAmount = 0.0f;
  p.nearCar = -1;
}

void player_afterVehicles() {
  Player& p = player;
  if (p.mode != PM_CAR) return;
  const Vehicle& v = vehicles[p.car];
  p.x = v.x;
  p.y = v.y;
  p.heading = v.heading;
  p.speed = v.speed;
}

void camera_update(Camera& cam, float dt, bool snap) {
  camera_follow(cam, player.x, player.y, player.heading, player.speed, player.mode == PM_CAR, dt, snap);
}

void camera_follow(Camera& cam, float px, float py, float heading, float speed, bool driving,
                   float dt, bool snap) {
  const float goal = driving ? 1.0f : 0.0f;
  sDrive = snap ? goal : sDrive + (goal - sDrive) * approachK(3.0f, dt);
  const float wantDist = lerpF(CAM_DIST, CAM_CAR_DIST, sDrive);
  const float minDist = lerpF(CAM_MIN_DIST, CAR_HALF_LEN + 2.0f, sDrive);   // never inside the car
  const float topH = lerpF(CAM_HEIGHT, CAM_CAR_HEIGHT, sDrive);
  const float aimH = lerpF(PLAYER_HIP_M, CAR_AIM_M, sDrive);
  const float aimRow = lerpF((float)PLAYER_SCREEN_Y, (float)CAR_SCREEN_Y, sDrive);

  // Swing behind: faster the faster the car goes; reversing leaves it be
  float rate = CAM_YAW_RATE;
  if (driving) rate = speed < -0.5f ? 0.5f : 2.2f + fabsf(speed) * 0.12f;
  const float d = angleDelta(sCamYaw, heading);
  sCamYaw += snap ? d : d * approachK(rate, dt);
  const float dirX = cosf(sCamYaw), dirY = sinf(sCamYaw);

  // Pull in when a building stands between the player and the camera, but
  // not nearer than minDist (closer walls are cut away by the renderer)
  float want = wantDist;
  for (float t = 0.3f; t <= wantDist + 0.4f; t += 0.2f) {
    if (city_solidAt(px - dirX * t, py - dirY * t)) {
      want = fmaxF(minDist, t - 0.5f);
      break;
    }
  }
  // In at once (never look through a wall), back out gently
  if (snap || want < sCamDist) sCamDist = want;
  else sCamDist += (want - sCamDist) * approachK(2.5f, dt);

  // Framing: nearer, the eye drops a little and the view tilts down, so the
  // aim point (hips, or the car's middle) stays on its screen row
  const float t = clampF((sCamDist - minDist) / fmaxF(wantDist - minDist, 0.1f), 0.0f, 1.0f);
  const float height = lerpF(CAM_LOW_HEIGHT, topH, t);
  camera_set(cam, px - dirX * sCamDist, py - dirY * sCamDist, sCamYaw, height, 0.0f);
  cam.horizon = aimRow - (height - aimH) * cam.focal / sCamDist;
}
