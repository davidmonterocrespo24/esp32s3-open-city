/*
  ═══════════════════════════════════════════════════════════════
  PEOPLE ON FOOT: civilians and police officers
  Civilians walk the sidewalk ring around a block (a rectangle a few
  metres in from the curb). They are kept around the player: one that
  ends up far away starts again on a block nearby, out of sight. They
  run from gunshots and fast cars, then walk back to a sidewalk, and
  die when shot or run over (the body stays a while).
  Officers come out of police cars, run at the player and shoot.
  ═══════════════════════════════════════════════════════════════
*/

#ifndef PEDS_H
#define PEDS_H

#include <stdint.h>
#include "render_world.h"
#include "render_person.h"

enum PedRole : uint8_t { PR_NONE = 0, PR_CIVILIAN, PR_COP };
enum PedState : uint8_t { PS_WALK, PS_RETURN, PS_FLEE, PS_DEAD, PS_CHASE };

struct Ped {
  PedRole role;
  PedState state;
  float x, y;              // m
  float heading;           // rad
  float speed;             // m/s
  float animPhase, animAmount;
  float fall;              // 0 standing .. 1 on the ground
  float timer;             // flee time left / time dead / time to the next shot
  float fromX, fromY;      // what a fleeing person runs from
  // sidewalk ring
  int8_t bx, by, dir;
  float inset, s;
  int8_t health;
  uint8_t look;
  bool aiming;
};

#define CIVILIANS 18
#define MAX_PEDS  (CIVILIANS + 6)
extern Ped peds[MAX_PEDS];

void peds_init(uint32_t seed, float playerX, float playerY);
void peds_update(float dt, const Camera& cam);

// A gunshot: civilians within radius run away from (x, y)
void peds_scare(float x, float y, float radius);
// A bullet hit; byPlayer counts as a crime when it kills
void peds_hit(int i, float fromX, float fromY, bool byPlayer);
// A driver pulled out of a car: runs from (fromX, fromY)
void peds_spawnFleeing(float x, float y, float fromX, float fromY);
// An officer getting out of a police car
void peds_spawnCop(float x, float y);
// Police stand down: officers vanish (all, or only those out of sight)
void peds_removeCops(bool all, const Camera& cam);

static inline bool peds_alive(const Ped& p) { return p.role != PR_NONE && p.state != PS_DEAD; }

const PersonLook& peds_look(const Ped& p);
PersonPose peds_pose(const Ped& p);

#endif // PEDS_H
