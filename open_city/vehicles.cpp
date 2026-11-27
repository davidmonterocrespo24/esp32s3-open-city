/*
  ═══════════════════════════════════════════════════════════════
  VEHICLES (see vehicles.h)

  Physics: the world velocity is split into forward and sideways parts
  in the car's frame. The engine and brakes act on the forward part; the
  tyres kill the sideways part at CAR_GRIP per second (much less with
  the handbrake, so the rear steps out). The heading turns at
  speed / wheelbase * tan(front-wheel angle). Moves that would put a
  corner of the car inside a building are refused per axis, so a car
  slides along walls and bounces a little off them.

  Car against car: each car is three circles along its axis; overlaps
  are pushed apart (parked cars are heavier) with a soft bounce.

  Damage: hitting a wall or another car costs health in proportion to
  the speed lost. Below 50 a car smokes, below 25 its engine has 60 %
  of its power, at 0 it is dead (no throttle; it still steers and brakes).
  ═══════════════════════════════════════════════════════════════
*/

#include "vehicles.h"
#include "city.h"
#include "colors.h"
#include "mathutil.h"
#include "platform.h"
#include "peds.h"
#include "police.h"
#include "props.h"

Vehicle vehicles[MAX_VEHICLES];
int numVehicles = 0;

static uint32_t sRng = 1;
static uint32_t rnd() { sRng = sRng * 1664525u + 1013904223u; return sRng >> 8; }
static float rndF() { return (float)(rnd() & 0xFFFF) / 65535.0f; }

static uint16_t randomPaint() {
  static const uint8_t kPaints[][3] = {
    { 0, 0, 0 },          // the texture's own colour
    { 178, 34, 34 }, { 230, 230, 226 }, { 30, 30, 32 }, { 160, 164, 170 }, { 232, 184, 24 },
    { 36, 74, 150 }, { 40, 110, 64 }, { 210, 110, 30 }, { 110, 40, 90 },
  };
  const uint8_t* p = kPaints[rnd() % (sizeof(kPaints) / sizeof(kPaints[0]))];
  return (p[0] | p[1] | p[2]) ? rgb(p[0], p[1], p[2]) : 0;
}

// ═══════════════════════════════════════════════════════════════
//  GEOMETRY
// ═══════════════════════════════════════════════════════════════
// The lane's fixed coordinate across the road (y for axis 0, x for axis 1).
// Right-hand traffic: eastbound on the south half, southbound on the west half.
static float laneCross(const Lane& l) {
  const float c = city_roadCentre(l.road);
  return l.axis == 0 ? c + l.dir * LANE_OFFSET_M : c - l.dir * LANE_OFFSET_M;
}

static float laneHeading(const Lane& l) {
  if (l.axis == 0) return l.dir > 0 ? 0.0f : (float)PI;
  return l.dir > 0 ? (float)PI * 0.5f : -(float)PI * 0.5f;
}

static inline float alongOf(const Lane& l, float x, float y) { return l.axis == 0 ? x : y; }

// Any corner, side or end of the car inside a building?
static bool carBlocked(float x, float y, float h) {
  static const int8_t P[8][2] = { { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 },
                                  { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
  const float fx = cosf(h), fy = sinf(h), rx = -fy, ry = fx;
  for (int i = 0; i < 8; i++) {
    float a = P[i][0] * CAR_HALF_LEN, b = P[i][1] * CAR_HALF_WID;
    if (city_blockedAt(x + fx * a + rx * b, y + fy * a + ry * b)) return true;
  }
  return false;
}

static bool spotFree(float x, float y, float minDist, int except) {
  for (int i = 0; i < numVehicles; i++) {
    if (i == except || vehicles[i].role == VR_NONE) continue;
    float dx = vehicles[i].x - x, dy = vehicles[i].y - y;
    if (dx * dx + dy * dy < minDist * minDist) return false;
  }
  return true;
}

// ═══════════════════════════════════════════════════════════════
//  PHYSICS
// ═══════════════════════════════════════════════════════════════
static float sClock = 0.0f;              // traffic lights

int vehicles_lightState(int jx, int jy, int axis) {
  const float off = (float)(hash32((uint32_t)(jx * 31 + jy * 977 + 3)) % 24u);
  float t = fmodf(sClock + off, 24.0f);
  if (axis == 1) t = fmodf(t + 12.0f, 24.0f);
  return t < 9.5f ? 0 : (t < 11.5f ? 1 : 2);
}

static void hurt(Vehicle& v, float amount) {
  if (amount > 0.0f) v.health = fmaxF(0.0f, v.health - amount);
}

void vehicles_damage(int i, float amount) { hurt(vehicles[i], amount); }

static void drive(Vehicle& v, const CarControls& in, float dt, bool allowReverse) {
  const float fx = cosf(v.heading), fy = sinf(v.heading), rx = -fy, ry = fx;
  float vf = v.vx * fx + v.vy * fy, vr = v.vx * rx + v.vy * ry;
  const float power = v.health <= 0.0f ? 0.0f : (v.health < 25.0f ? 0.6f : 1.0f);

  if (in.throttle > 0.0f) {
    if (vf < -0.3f) {
      vf = fminF(0.0f, vf + CAR_BRAKE * in.throttle * dt);          // rolling back: brakes first
    } else {
      const float k = 1.0f - clampF(vf / CAR_MAX_SPEED, 0.0f, 1.0f);
      vf += CAR_ACCEL * in.throttle * power * (0.3f + 0.7f * k) * dt;
    }
  }
  if (in.brake > 0.0f) {
    if (vf > 0.3f) vf = fmaxF(0.0f, vf - CAR_BRAKE * in.brake * dt);
    else if (allowReverse) vf = fmaxF(-CAR_REV_SPEED, vf - CAR_ACCEL * 0.6f * in.brake * dt);
    else vf = 0.0f;
  }
  if (in.throttle <= 0.0f && in.brake <= 0.0f) {                     // rolling resistance
    const float dec = 1.2f * dt;
    vf = vf > dec ? vf - dec : (vf < -dec ? vf + dec : 0.0f);
  }
  vf -= vf * fabsf(vf) * 0.0011f * dt;                              // air drag
  if (in.handbrake) vf *= expf(-0.7f * dt);

  const float maxSteer = lerpF(CAR_MAX_STEER, CAR_FAST_STEER, clampF(fabsf(vf) / CAR_MAX_SPEED, 0.0f, 1.0f));
  v.steerAngle += (clampF(in.steer, -1.0f, 1.0f) * maxSteer - v.steerAngle) * approachK(CAR_STEER_RATE, dt);

  vr *= expf(-(in.handbrake ? CAR_HANDBRAKE_GRIP : CAR_GRIP) * dt);
  v.vx = fx * vf + rx * vr;
  v.vy = fy * vf + ry * vr;
  v.speed = vf;
  v.yawRate = vf / CAR_WHEELBASE * tanf(v.steerAngle) * (in.handbrake ? 1.35f : 1.0f);
  v.braking = in.brake > 0.05f && vf > 0.3f;

  // The body leans out of the turn
  const float rollT = clampF(-v.yawRate * vf * 0.011f, -0.09f, 0.09f);
  v.bodyRoll += (rollT - v.bodyRoll) * approachK(7.0f, dt);

  // Turn, then move one axis at a time against the buildings
  const float nh = angleDelta(0.0f, v.heading + v.yawRate * dt);
  if (!carBlocked(v.x, v.y, nh)) v.heading = nh;
  else v.yawRate = 0.0f;
  const float ox = v.x, oy = v.y;
  const float nx = v.x + v.vx * dt, ny = v.y + v.vy * dt;
  // a wall costs health for the speed it takes away (above walking pace)
  if (!carBlocked(nx, ny, v.heading)) { v.x = nx; v.y = ny; }
  else if (!carBlocked(nx, v.y, v.heading)) { v.x = nx; hurt(v, (fabsf(v.vy) - 3.0f) * 2.2f); v.vy *= -0.25f; }
  else if (!carBlocked(v.x, ny, v.heading)) { v.y = ny; hurt(v, (fabsf(v.vx) - 3.0f) * 2.2f); v.vx *= -0.25f; }
  else { hurt(v, (sqrtf(v.vx * v.vx + v.vy * v.vy) - 3.0f) * 2.2f); v.vx *= -0.25f; v.vy *= -0.25f; }

  // Street furniture: lamps and booths go over, a tree stops the car like a wall
  if (v.x != ox || v.y != oy) {
    const float hx = cosf(v.heading), hy = sinf(v.heading);
    const float cx[3] = { v.x - hx * 1.45f, v.x, v.x + hx * 1.45f }, cy[3] = { v.y - hy * 1.45f, v.y, v.y + hy * 1.45f };
    bool solid;
    const int knocked = props_carHit(cx, cy, CAR_RADIUS, fabsf(vf), &solid);
    if (solid) {
      v.x = ox; v.y = oy;
      hurt(v, (sqrtf(v.vx * v.vx + v.vy * v.vy) - 3.0f) * 2.2f);
      v.vx *= -0.25f; v.vy *= -0.25f;
    } else if (knocked) {
      v.vx *= 0.85f; v.vy *= 0.85f;
      hurt(v, 3.0f * knocked);
    }
  }
}

static const float kCircle[3] = { -1.45f, 0.0f, 1.45f };   // contact circles along the car

static void collideCars() {
  for (int i = 0; i < numVehicles; i++) {
    Vehicle& a = vehicles[i];
    if (a.role == VR_NONE) continue;
    for (int j = i + 1; j < numVehicles; j++) {
      Vehicle& b = vehicles[j];
      if (b.role == VR_NONE) continue;
      if (fabsf(a.x - b.x) > 6.0f || fabsf(a.y - b.y) > 6.0f) continue;
      const float afx = cosf(a.heading), afy = sinf(a.heading), bfx = cosf(b.heading), bfy = sinf(b.heading);
      for (int p = 0; p < 3; p++)
        for (int q = 0; q < 3; q++) {
          float ax = a.x + afx * kCircle[p], ay = a.y + afy * kCircle[p];
          float bx = b.x + bfx * kCircle[q], by = b.y + bfy * kCircle[q];
          float dx = bx - ax, dy = by - ay, d2 = dx * dx + dy * dy;
          const float minD = CAR_RADIUS * 2.0f;
          if (d2 >= minD * minD) continue;
          float d = sqrtf(d2);
          float nx = d > 1e-4f ? dx / d : 1.0f, ny = d > 1e-4f ? dy / d : 0.0f;
          float ma = a.role == VR_PARKED ? 2.0f : 1.0f, mb = b.role == VR_PARKED ? 2.0f : 1.0f;
          float pen = minD - d, sa = mb / (ma + mb), sb = ma / (ma + mb);
          // push apart, but never into a building
          float oax = a.x, oay = a.y, obx = b.x, oby = b.y;
          a.x -= nx * pen * sa; a.y -= ny * pen * sa;
          b.x += nx * pen * sb; b.y += ny * pen * sb;
          if (carBlocked(a.x, a.y, a.heading)) { a.x = oax; a.y = oay; b.x = obx + nx * pen; b.y = oby + ny * pen; }
          if (carBlocked(b.x, b.y, b.heading)) { b.x = obx; b.y = oby; }
          // soft bounce along the contact normal
          float vrel = (b.vx - a.vx) * nx + (b.vy - a.vy) * ny;
          if (vrel < 0.0f) {
            float J = -1.3f * vrel / (1.0f / ma + 1.0f / mb);
            a.vx -= nx * J / ma; a.vy -= ny * J / ma;
            b.vx += nx * J / mb; b.vy += ny * J / mb;
            if (J > 2.0f) { hurt(a, J * 1.5f / ma); hurt(b, J * 1.5f / mb); }
          }
        }
    }
  }
}

// ═══════════════════════════════════════════════════════════════
//  TRAFFIC AI
// ═══════════════════════════════════════════════════════════════
static void laneDir(const Lane& l, float& dx, float& dy) {
  dx = l.axis == 0 ? (float)l.dir : 0.0f;
  dy = l.axis == 0 ? 0.0f : (float)l.dir;
}

// The quarter circle of radius r tangent to lane a and lane b
static void planTurn(TurnPath& t, const Lane& a, const Lane& b, float r) {
  laneDir(a, t.d1x, t.d1y);
  laneDir(b, t.d2x, t.d2y);
  const float ca = laneCross(a), cb = laneCross(b);
  const float px = a.axis == 0 ? cb : ca, py = a.axis == 0 ? ca : cb;   // the lanes cross here
  t.r = r;
  t.t1x = px - t.d1x * r; t.t1y = py - t.d1y * r;
  t.t2x = px + t.d2x * r; t.t2y = py + t.d2y * r;
  t.cx = px - t.d1x * r + t.d2x * r;
  t.cy = py - t.d1y * r + t.d2y * r;
  t.sign = t.d1x * t.d2y - t.d1y * t.d2x > 0.0f ? 1.0f : -1.0f;
  t.len = r * (float)PI * 0.5f;
}

// Distance along the turn path of the point nearest to (x, y)
static float turnParam(const TurnPath& t, float x, float y) {
  const float a = (x - t.t1x) * t.d1x + (y - t.t1y) * t.d1y;
  if (a < 0.0f) return a;                                   // before the arc
  const float b = (x - t.t2x) * t.d2x + (y - t.t2y) * t.d2y;
  if (b > 0.0f) return t.len + b;                           // after it
  const float ux = t.t1x - t.cx, uy = t.t1y - t.cy, wx = x - t.cx, wy = y - t.cy;
  const float ang = atan2f(ux * wy - uy * wx, ux * wx + uy * wy) * t.sign;
  return clampF(ang, 0.0f, (float)PI * 0.5f) * t.r;
}

static void turnPoint(const TurnPath& t, float s, float& x, float& y) {
  if (s <= 0.0f) { x = t.t1x + t.d1x * s; y = t.t1y + t.d1y * s; return; }
  if (s >= t.len) { x = t.t2x + t.d2x * (s - t.len); y = t.t2y + t.d2y * (s - t.len); return; }
  const float ang = s / t.r * t.sign, c = cosf(ang), sn = sinf(ang);
  const float ux = t.t1x - t.cx, uy = t.t1y - t.cy;
  x = t.cx + ux * c - uy * sn;
  y = t.cy + ux * sn + uy * c;
}

// How far another car reaches across a line along direction (dx, dy)
static float crossExtent(const Vehicle& o, float dx, float dy) {
  const float c = fabsf(cosf(o.heading) * dx + sinf(o.heading) * dy);   // |cos| of the angle between them
  return sqrtf(fmaxF(0.0f, 1.0f - c * c)) * CAR_HALF_LEN + c * CAR_HALF_WID;
}

// Lane driving. Traffic (cautious) picks turns at random, gives way at
// junctions and stops for people; with a goal (police) it picks the exit
// heading for the goal, goes faster and only avoids what is right ahead.
static CarControls laneAI(Vehicle& v, int self, bool footOn, float footX, float footY,
                          const float* goal, float cruise, bool cautious) {
  CarControls c = { 0.0f, 0.0f, 0.0f, false };
  const Lane L = v.lane;
  const float along = alongOf(L, v.x, v.y);

  // The next junction on this road: the first crossing road whose box we have not left
  int j = -1;
  if (L.dir > 0) {
    for (int k = 0; k <= BLOCKS; k++)
      if (city_roadCentre(k) + ROAD_HALF_M > along) { j = k; break; }
  } else {
    for (int k = BLOCKS; k >= 0; k--)
      if (city_roadCentre(k) - ROAD_HALF_M < along) { j = k; break; }
  }
  float distEntry = 1e9f;                   // to the junction box (< 0 inside it)
  float jxm = 0.0f, jym = 0.0f;
  if (j >= 0) {
    const float cj = city_roadCentre(j), cr = city_roadCentre(L.road);
    distEntry = L.dir * (cj - along) - ROAD_HALF_M;
    jxm = L.axis == 0 ? cj : cr;
    jym = L.axis == 0 ? cr : cj;
    const int jid = (L.axis == 0 ? j : L.road) * 16 + (L.axis == 0 ? L.road : j);
    if (jid != v.lastJunction && !v.turnPending && distEntry < 22.0f) {
      v.lastJunction = (int16_t)jid;
      // Right turn: east -> south, south -> west...; the new road must go on
      const int8_t rDir = L.axis == 0 ? L.dir : (int8_t)-L.dir, lDir = (int8_t)-rDir;
      const bool canStraight = L.dir > 0 ? j < BLOCKS : j > 0;
      const bool canRight = rDir > 0 ? L.road < BLOCKS : L.road > 0;
      const bool canLeft = lDir > 0 ? L.road < BLOCKS : L.road > 0;
      int w0 = canStraight ? 2 : 0, w1 = canRight ? 1 : 0, w2 = canLeft ? 1 : 0;
      int r = (int)(rnd() % (uint32_t)imax(w0 + w1 + w2, 1));
      if (goal) {
        // the exit that points most towards the goal
        float gx = goal[0] - jxm, gy = goal[1] - jym, gl = sqrtf(gx * gx + gy * gy) + 1e-3f;
        gx /= gl; gy /= gl;
        float ldx, ldy;
        laneDir(L, ldx, ldy);
        const float sStraight = ldx * gx + ldy * gy;
        // right of (dx, dy) is (-dy, dx) in this frame (+y is south)
        const float sRight = -ldy * gx + ldx * gy, sLeft = -sRight;
        float best = canStraight ? sStraight : -9.0f;
        r = 0;
        if (canRight && sRight > best + 0.05f) { best = sRight; r = w0; }
        if (canLeft && sLeft > best + 0.05f) { best = sLeft; r = w0 + w1; }
        if (!canStraight && r == 0) r = canRight ? w0 : w0 + w1;
      }
      if (r >= w0 && (w1 + w2) > 0) {
        const bool right = r < w0 + w1;
        v.nextLane.axis = (uint8_t)(1 - L.axis);
        v.nextLane.dir = right ? rDir : lDir;
        v.nextLane.road = (int8_t)j;
        // a right turn hugs the corner, a left turn sweeps round the middle
        planTurn(v.turn, L, v.nextLane, right ? 5.0f : 7.5f);
        v.turnPending = true;
      }
    }
  }

  // Steer at a point a little ahead on the path (pure pursuit)
  const float look = 3.5f + fabsf(v.speed) * 0.3f;
  float tx = 0.0f, ty = 0.0f, toTurn = 1e9f;
  if (v.turnPending) {
    const float s = turnParam(v.turn, v.x, v.y);
    toTurn = -s;
    if (s > v.turn.len + 1.0f) { v.lane = v.nextLane; v.turnPending = false; }
    else turnPoint(v.turn, s + look, tx, ty);
  }
  const Lane& cur = v.lane;
  float cdx, cdy;
  laneDir(cur, cdx, cdy);
  const float laneC = laneCross(cur);
  if (!v.turnPending) {
    tx = cur.axis == 0 ? v.x + cdx * look : laneC;
    ty = cur.axis == 0 ? laneC : v.y + cdy * look;
  }
  const float err = angleDelta(v.heading, atan2f(ty - v.y, tx - v.x));
  c.steer = clampF(err * 1.8f, -1.0f, 1.0f);

  // Speed: cruise, brake into turns, give way, keep distance
  float want = cruise;
  if (v.turnPending && toTurn < 20.0f) {
    const float ts = (v.turn.r < 6.0f ? TURN_SPEED * 0.8f : TURN_SPEED) * (cautious ? 1.0f : 1.4f);
    want = fminF(want, ts + fmaxF(toTurn, 0.0f) * 0.3f);
  }
  if (fabsf(err) > 0.5f) want = fminF(want, TURN_SPEED * (cautious ? 1.0f : 1.4f));

  const float fx = cosf(v.heading), fy = sinf(v.heading), rx = -fy, ry = fx;
  // Straight in its lane, distances are measured against the lane line, so a
  // car parked at the curb is never "in front"; elsewhere, along the heading
  const bool inLane = !v.turnPending && fabsf(angleDelta(v.heading, laneHeading(cur))) < 0.3f;
  const float range = (v.stuckTime > 4.0f ? 2.0f : (cautious ? 7.0f + fabsf(v.speed) * 1.6f
                                                            : 2.0f + fabsf(v.speed) * 0.5f)) + CAR_HALF_LEN * 2.0f;
  const bool approaching = cautious && distEntry > -0.5f && distEntry < 9.0f;
  const bool inside = distEntry <= -0.5f;
  v.waiting = false;
  for (int i = 0; i < numVehicles; i++) {
    const Vehicle& o = vehicles[i];
    if (i == self || o.role == VR_NONE) continue;
    if (approaching && fabsf(o.x - jxm) < ROAD_HALF_M + 0.5f && fabsf(o.y - jym) < ROAD_HALF_M + 0.5f) {
      const float w = fmaxF(0.0f, (distEntry - 0.5f) * 0.9f);    // junction taken: wait
      if (w < want) { want = w; v.waiting = true; }
    }
    if (inside && o.waiting) continue;      // they wait for us: never wait for them
    const float dx = o.x - v.x, dy = o.y - v.y;
    float ahead, lat, ext;
    if (inLane) {
      ahead = dx * cdx + dy * cdy;
      lat = fabsf((cur.axis == 0 ? o.y : o.x) - laneC);
      ext = crossExtent(o, cdx, cdy);
    } else {
      ahead = dx * fx + dy * fy;
      lat = fabsf(dx * rx + dy * ry);
      ext = crossExtent(o, fx, fy);
    }
    if (ahead <= 0.0f || ahead > range || lat > CAR_HALF_WID + 0.15f + ext) continue;
    want = fminF(want, fmaxF(0.0f, (ahead - CAR_HALF_LEN * 2.0f - 1.5f) * 0.8f));
  }
  if (footOn) {
    const float dx = footX - v.x, dy = footY - v.y;
    const float ahead = dx * fx + dy * fy;
    if (ahead > 0.0f && ahead < range && fabsf(dx * rx + dy * ry) < 1.6f)
      want = fminF(want, fmaxF(0.0f, (ahead - CAR_HALF_LEN - 1.8f) * 0.8f));
  }
  // Traffic lights: stop at red, and at amber unless too close to stop
  if (cautious && j >= 0 && distEntry > 0.3f && distEntry < 30.0f) {
    const int jx = L.axis == 0 ? j : L.road, jy = L.axis == 0 ? L.road : j;
    const int st = vehicles_lightState(jx, jy, L.axis);
    if (st != 0 && (st == 2 || distEntry > v.speed * v.speed / 12.0f + 1.0f)) {
      const float w = fmaxF(0.0f, (distEntry - 1.2f) * 0.8f);
      if (w < want) { want = w; v.waiting = true; }
    }
  }
  if (cautious) {                       // people crossing in front
    for (int i = 0; i < MAX_PEDS; i++) {
      const Ped& p = peds[i];
      if (!peds_alive(p)) continue;
      const float dx = p.x - v.x, dy = p.y - v.y;
      const float ahead = dx * fx + dy * fy;
      if (ahead > 0.0f && ahead < range && fabsf(dx * rx + dy * ry) < 1.4f)
        want = fminF(want, fmaxF(0.0f, (ahead - CAR_HALF_LEN - 1.8f) * 0.8f));
    }
  }

  const float s = v.speed;
  if (want < 0.3f && s < 0.6f) c.brake = 1.0f;
  else if (s < want - 0.3f) c.throttle = clampF((want - s) * 0.5f, 0.15f, 1.0f);
  else if (s > want + 0.3f) c.brake = clampF((s - want) * 0.35f, 0.1f, 1.0f);
  return c;
}

static CarControls trafficAI(Vehicle& v, int self, bool footOn, float footX, float footY) {
  return laneAI(v, self, footOn, footX, footY, nullptr, v.cruise, true);
}

CarControls vehicles_laneDrive(Vehicle& v, int self, float gx, float gy, float cruise) {
  const float goal[2] = { gx, gy };
  return laneAI(v, self, false, 0.0f, 0.0f, goal, cruise, false);
}

// ═══════════════════════════════════════════════════════════════
//  SPAWNING
// ═══════════════════════════════════════════════════════════════
static void resetMotion(Vehicle& v) {
  v.vx = v.vy = v.speed = 0.0f;
  v.steerAngle = v.yawRate = v.bodyRoll = 0.0f;
  v.braking = false;
  v.turnPending = false;
  v.waiting = false;
  v.lastJunction = -1;
  v.stuckTime = 0.0f;
  v.crew = false;
  v.health = 100.0f;
  v.gunTimer = 1.0f;
}

// A point on a road segment between two junctions, clear of the crossings
static float segmentPoint(int seg, float margin) {
  const float a0 = city_roadCentre(seg) + ROAD_HALF_M + margin;
  const float a1 = city_roadCentre(seg + 1) - ROAD_HALF_M - margin;
  return lerpF(a0, a1, rndF());
}

// On a random lane, at least avoidR (and at most maxR) from (avoidX, avoidY)
static bool spawnOnLane(Vehicle& v, int self, float avoidX, float avoidY, float avoidR, float maxR) {
  for (int tries = 0; tries < 80; tries++) {
    Lane l;
    l.axis = (uint8_t)(rnd() & 1);
    l.dir = (rnd() & 1) ? 1 : -1;
    l.road = (int8_t)(rnd() % (BLOCKS + 1));
    const float along = segmentPoint((int)(rnd() % BLOCKS), 3.0f), cross = laneCross(l);
    const float x = l.axis == 0 ? along : cross, y = l.axis == 0 ? cross : along;
    const float dx = x - avoidX, dy = y - avoidY;
    if (dx * dx + dy * dy < avoidR * avoidR || dx * dx + dy * dy > maxR * maxR) continue;
    if (!spotFree(x, y, 10.0f, self)) continue;
    const float h = laneHeading(l);
    if (carBlocked(x, y, h)) continue;
    resetMotion(v);
    v.role = VR_TRAFFIC;
    v.x = x; v.y = y; v.heading = h;
    v.lane = l;
    v.cruise = TRAFFIC_SPEED * (0.85f + 0.3f * rndF());
    v.vx = cosf(h) * v.cruise * 0.5f;
    v.vy = sinf(h) * v.cruise * 0.5f;
    v.paint = randomPaint();
    return true;
  }
  return false;
}

static bool spawnTraffic(Vehicle& v, int self, float avoidX, float avoidY, float avoidR) {
  return spawnOnLane(v, self, avoidX, avoidY, avoidR, 1e9f);
}

int vehicles_spawnPolice(float x, float y, float minD, float maxD) {
  int slot = -1;
  for (int i = 0; i < MAX_VEHICLES && slot < 0; i++)
    if (vehicles[i].role == VR_NONE) slot = i;
  if (slot < 0) return -1;
  Vehicle& v = vehicles[slot];
  if (!spawnOnLane(v, slot, x, y, minD, maxD)) { v.role = VR_NONE; return -1; }
  v.role = VR_POLICE;
  v.crew = true;
  v.paint = rgb(22, 38, 96);
  v.cruise = 17.0f;
  if (slot >= numVehicles) numVehicles = slot + 1;
  return slot;
}

int vehicles_debugPlacePolice(float x, float y, float heading) {
  for (int i = 0; i < MAX_VEHICLES; i++) {
    if (vehicles[i].role != VR_NONE) continue;
    Vehicle& v = vehicles[i];
    resetMotion(v);
    v.role = VR_POLICE;
    v.crew = true;
    v.x = x; v.y = y; v.heading = heading;
    v.paint = rgb(22, 38, 96);
    v.cruise = 17.0f;
    v.lane.axis = 0; v.lane.dir = 1; v.lane.road = 0;
    if (i >= numVehicles) numVehicles = i + 1;
    return i;
  }
  return -1;
}

void vehicles_remove(int i) {
  vehicles[i].role = VR_NONE;
  vehicles[i].crew = false;
}

static bool spawnParkedAt(Vehicle& v, float x, float y, float h) {
  if (carBlocked(x, y, h) || !spotFree(x, y, 5.5f, -1)) return false;
  resetMotion(v);
  v.role = VR_PARKED;
  v.x = x; v.y = y; v.heading = h;
  v.paint = randomPaint();
  return true;
}

// Next to the curb, facing the way the traffic on that side goes
static bool spawnParked(Vehicle& v) {
  for (int tries = 0; tries < 60; tries++) {
    const int axis = (int)(rnd() & 1), side = (rnd() & 1) ? 1 : -1;
    const int road = (int)(rnd() % (BLOCKS + 1));
    const float along = segmentPoint((int)(rnd() % BLOCKS), 4.0f + CAR_HALF_LEN + 0.5f);
    const float cross = city_roadCentre(road) + side * PARK_OFFSET_M;
    float x, y, h;
    if (axis == 0) { x = along; y = cross; h = side > 0 ? 0.0f : (float)PI; }
    else           { x = cross; y = along; h = side > 0 ? -(float)PI * 0.5f : (float)PI * 0.5f; }
    if (spawnParkedAt(v, x, y, h)) return true;
  }
  return false;
}

void vehicles_init(uint32_t seed, float spawnX, float spawnY) {
  sRng = seed * 2654435761u + 1u;
  numVehicles = 0;
  for (int i = 0; i < MAX_VEHICLES; i++) vehicles[i].role = VR_NONE;

  // One car parked right by the player's start, on the road to the north
  const int k = city_roadAt(spawnY - CELL_M * WALK_CELLS - 1.0f);
  if (k >= 0 && spawnParkedAt(vehicles[numVehicles], spawnX + 7.0f, city_roadCentre(k) + PARK_OFFSET_M, 0.0f))
    numVehicles++;
  while (numVehicles < PARKED_CARS && spawnParked(vehicles[numVehicles])) numVehicles++;
  for (int i = 0; i < TRAFFIC_CARS; i++)
    if (spawnTraffic(vehicles[numVehicles], numVehicles, spawnX, spawnY, 25.0f)) numVehicles++;
  plat_log("traffic: %d cars (%d parked)\n", numVehicles, PARKED_CARS);
}

// ═══════════════════════════════════════════════════════════════
//  UPDATE
// ═══════════════════════════════════════════════════════════════
void vehicles_update(float dt, int playerCar, const CarControls& pc,
                     bool footOn, float footX, float footY) {
  static const CarControls kParked = { 0.0f, 1.0f, 0.0f, false };
  sClock += dt;
  for (int i = 0; i < numVehicles; i++) {
    Vehicle& v = vehicles[i];
    switch (v.role) {
      case VR_PLAYER:
        drive(v, pc, dt, true);
        break;
      case VR_TRAFFIC: {
        drive(v, trafficAI(v, i, footOn, footX, footY), dt, false);
        v.stuckTime = fabsf(v.speed) < 0.4f ? v.stuckTime + dt : 0.0f;
        // Hopelessly stuck (e.g. boxed in by the player): start again out of sight
        const float dx = v.x - footX, dy = v.y - footY;
        if (v.stuckTime > 15.0f && dx * dx + dy * dy > 30.0f * 30.0f)
          spawnTraffic(v, i, footX, footY, 60.0f);
        break;
      }
      case VR_PARKED:
        if (v.vx != 0.0f || v.vy != 0.0f || v.yawRate != 0.0f) drive(v, kParked, dt, false);
        break;
      case VR_POLICE:
        drive(v, police_drive(v, i, dt), dt, false);
        break;
      default: break;
    }
    (void)playerCar;
  }
  collideCars();
}

// ═══════════════════════════════════════════════════════════════
//  PEOPLE AND CARS
// ═══════════════════════════════════════════════════════════════
float vehicles_pushPerson(float& x, float& y, float r, int* who) {
  float impact = 0.0f;
  if (who) *who = -1;
  for (int i = 0; i < numVehicles; i++) {
    const Vehicle& v = vehicles[i];
    if (v.role == VR_NONE) continue;
    if (fabsf(v.x - x) > 4.0f || fabsf(v.y - y) > 4.0f) continue;
    const float fx = cosf(v.heading), fy = sinf(v.heading);
    for (int p = 0; p < 3; p++) {
      const float cx = v.x + fx * kCircle[p], cy = v.y + fy * kCircle[p];
      const float dx = x - cx, dy = y - cy, minD = CAR_RADIUS + r, d2 = dx * dx + dy * dy;
      if (d2 >= minD * minD) continue;
      const float d = sqrtf(d2);
      const float nx = d > 1e-4f ? dx / d : -fy, ny = d > 1e-4f ? dy / d : fx;
      const float px = x + nx * (minD - d), py = y + ny * (minD - d);
      if (!city_blockedAt(px, py)) { x = px; y = py; }
      if (fabsf(v.speed) > impact) {
        impact = fabsf(v.speed);
        if (who) *who = i;
      }
    }
  }
  return impact;
}

int vehicles_carToEnter(float x, float y) {
  int best = -1;
  float bestD = ENTER_DIST;
  for (int i = 0; i < numVehicles; i++) {
    const Vehicle& v = vehicles[i];
    const bool takeable = v.role == VR_PARKED || (v.role == VR_POLICE && !v.crew) ||
                          (v.role == VR_TRAFFIC && fabsf(v.speed) < 6.0f);
    if (!takeable) continue;
    const float fx = cosf(v.heading), fy = sinf(v.heading);
    const float dx = x - v.x, dy = y - v.y;
    // distance to the car's rectangle
    const float lx = fabsf(dx * fx + dy * fy) - CAR_HALF_LEN, ly = fabsf(-dx * fy + dy * fx) - CAR_HALF_WID;
    const float d = sqrtf(fmaxF(lx, 0.0f) * fmaxF(lx, 0.0f) + fmaxF(ly, 0.0f) * fmaxF(ly, 0.0f));
    if (d < bestD) { bestD = d; best = i; }
  }
  return best;
}

void vehicles_doorPoint(const Vehicle& v, int side, float& x, float& y) {
  const float fx = cosf(v.heading), fy = sinf(v.heading), rx = -fy, ry = fx;
  const float b = side * (CAR_HALF_WID + 0.45f);
  x = v.x + fx * 0.3f + rx * b;
  y = v.y + fy * 0.3f + ry * b;
}

bool vehicles_exitPoint(const Vehicle& v, float& x, float& y) {
  // driver's side (left) first, then the right, behind, in front
  static const float kSpots[4][2] = { { 0.3f, -1.0f }, { 0.3f, 1.0f }, { -1.0f, 0.0f }, { 1.0f, 0.0f } };
  const float fx = cosf(v.heading), fy = sinf(v.heading), rx = -fy, ry = fx;
  for (int i = 0; i < 4; i++) {
    const float a = kSpots[i][0] * (kSpots[i][1] == 0.0f ? CAR_HALF_LEN + 0.8f : 1.0f);
    const float b = kSpots[i][1] * (CAR_HALF_WID + 0.7f);
    float px = v.x + fx * a + rx * b, py = v.y + fy * a + ry * b;
    const float r = PLAYER_RADIUS;
    if (city_blockedAt(px - r, py - r) || city_blockedAt(px + r, py - r) ||
        city_blockedAt(px - r, py + r) || city_blockedAt(px + r, py + r)) continue;
    float qx = px, qy = py;
    vehicles_pushPerson(qx, qy, r);
    if (fabsf(qx - px) > 0.05f || fabsf(qy - py) > 0.05f) continue;   // another car is there
    x = px; y = py;
    return true;
  }
  return false;
}
