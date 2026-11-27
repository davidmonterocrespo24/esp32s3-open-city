/*
  ═══════════════════════════════════════════════════════════════
  VEHICLES: physics, traffic AI, parked cars
  Every car runs the same physics (bicycle model with lateral grip,
  collisions against buildings and other cars); only who drives it
  differs: the player, the traffic AI, or nobody (parked).
  Traffic keeps to the right. Lanes run along the road bands; at each
  junction a car picks straight / right / left from the roads that
  exist, slows for turns, gives way when the junction is occupied and
  stops for whatever is in front of it.
  ═══════════════════════════════════════════════════════════════
*/

#ifndef VEHICLES_H
#define VEHICLES_H

#include <stdint.h>
#include "config.h"

enum VehicleRole : uint8_t { VR_NONE = 0, VR_PARKED, VR_TRAFFIC, VR_PLAYER, VR_POLICE };

// A lane: along x (axis 0, an east-west road) or y (axis 1), dir +1 / -1,
// on road band `road` (0..BLOCKS)
struct Lane { uint8_t axis; int8_t dir; int8_t road; };

// A turn at a junction: the current lane, an arc tangent to both lanes,
// then the new lane. s measures the distance along that path from the
// start of the arc (negative before it).
struct TurnPath {
  float t1x, t1y;          // arc start (on the current lane)
  float t2x, t2y;          // arc end (on the new lane)
  float cx, cy, r;         // arc centre and radius
  float d1x, d1y, d2x, d2y;// directions before / after
  float sign;              // +1 turning right (heading grows), -1 left
  float len;               // arc length
};

struct Vehicle {
  VehicleRole role;
  float x, y;             // ground centre (m)
  float heading;          // rad, 0 = east, +pi/2 = south
  float vx, vy;           // world velocity (m/s)
  float speed;            // forward speed (m/s, negative = reversing)
  float steerAngle;       // front wheels (rad)
  float yawRate;          // rad/s
  float bodyRoll;         // visual lean (rad)
  uint16_t paint;
  bool braking;
  bool crew;              // police: officers still inside (an empty police car can be taken)
  float health;           // 0..100: smokes below 50, weak below 25, engine dead at 0
  float gunTimer;         // police: to the next shot from the window
  // traffic AI
  Lane lane, nextLane;
  bool turnPending;       // following `turn` into nextLane
  bool waiting;           // stopped at a junction for another car
  TurnPath turn;
  int16_t lastJunction;
  float cruise;           // m/s
  float stuckTime;        // s below walking pace
};

struct CarControls {
  float throttle, brake, steer;   // 0..1, 0..1, -1..1
  bool handbrake;
};

#define MAX_POLICE_CARS 3
#define MAX_VEHICLES (TRAFFIC_CARS + PARKED_CARS + 1 + MAX_POLICE_CARS)
extern Vehicle vehicles[MAX_VEHICLES];
extern int numVehicles;

void vehicles_init(uint32_t seed, float spawnX, float spawnY);

// Moves every car. playerCar (-1 = none) is driven with pc; the traffic
// also stops for a player on foot at (footX, footY) when footOn.
void vehicles_update(float dt, int playerCar, const CarControls& pc,
                     bool footOn, float footX, float footY);

// Pushes a person (circle at x, y, radius r) out of every car. Returns the
// speed of the fastest car that touched them (0 if none) and its index.
float vehicles_pushPerson(float& x, float& y, float r, int* who = nullptr);

// A car the player can take from (x, y): parked, an empty police car, or
// traffic slow enough to pull the driver out (-1 if none in reach)
int vehicles_carToEnter(float x, float y);

// Beside the driver's door (side -1) or the passenger's (+1)
void vehicles_doorPoint(const Vehicle& v, int side, float& x, float& y);

// A police car on a lane between minD and maxD from (x, y); index or -1
int vehicles_spawnPolice(float x, float y, float minD, float maxD);
void vehicles_remove(int i);
int  vehicles_debugPlacePolice(float x, float y, float heading);   // harness: a crewed police car here

// Traffic lights: 0 green, 1 amber, 2 red for traffic along `axis` (0 east-
// west, 1 north-south) at junction (jx, jy). A 24 s cycle per junction,
// offset junction by junction, with a moment of red both ways.
int vehicles_lightState(int jx, int jy, int axis);

// Drive the streets towards (gx, gy) at `cruise`, without giving way
CarControls vehicles_laneDrive(Vehicle& v, int self, float gx, float gy, float cruise);

// Crash damage (walls and other cars do it themselves)
void vehicles_damage(int i, float amount);

// Where the driver steps out (a free spot beside the car); false if none
bool vehicles_exitPoint(const Vehicle& v, float& x, float& y);

#endif // VEHICLES_H
