/*
  ═══════════════════════════════════════════════════════════════
  PLAYER (on foot or driving) + FOLLOW CAMERA
  On foot, tank controls (the handheld has one stick): stick up/down
  walks forward/back, left/right turns, A held sprints. TRIANGLE next to
  a parked car gets in.
  Driving: A (or stick up) accelerates, B (or stick down) brakes and
  then reverses, the stick steers, L1 is the handbrake, TRIANGLE gets
  out once the car has nearly stopped.
  TRIANGLE at a car in traffic pulls the driver out (they run off) and
  takes the car.
  The camera swings behind, pulls in when a building is in the way and
  blends between the walking and the driving framing.
  ═══════════════════════════════════════════════════════════════
*/

#ifndef PLAYER_H
#define PLAYER_H

#include "input.h"
#include "render_world.h"
#include "vehicles.h"

enum PlayerMode : uint8_t { PM_FOOT, PM_CAR, PM_JACK };

struct Player {
  PlayerMode mode;
  int car;             // vehicles[] index while driving (or being taken)
  float x, y;          // position (m): the car's while driving
  float heading;       // rad, 0 = east, +pi/2 = south
  float speed;         // m/s along the heading (negative = backwards)
  float animPhase;     // walk cycle (rad)
  float animAmount;    // 0 standing .. ~1.35 running
  bool  running;
  int   nearCar;       // car within reach on foot (-1 = none), for the HUD
  float jackTime;      // seconds into pulling a driver out
};

extern Player player;

void player_init();
// Reads the input; when driving fills `drive` for vehicles_update
void player_update(const InputState& in, const InputState& prev, float dt, CarControls& drive);
// After vehicles_update: follow the car while driving
void player_afterVehicles();

// Back on foot at the start (after BUSTED / WASTED); the car stays where it is
void player_respawn();

// The camera for this frame (call after player_afterVehicles)
void camera_update(Camera& cam, float dt, bool snap);

// The same follow camera behind anything (the title screen follows traffic)
void camera_follow(Camera& cam, float x, float y, float heading, float speed, bool driving,
                   float dt, bool snap);

#endif // PLAYER_H
