/*
  ═══════════════════════════════════════════════════════════════
  TUNABLE CONSTANTS
  World units are metres. The city is a square grid of CELL_M cells;
  every cell is either ground (street, sidewalk, park...) or part of a
  building with a whole number of storeys.
  ═══════════════════════════════════════════════════════════════
*/

#ifndef CONFIG_H
#define CONFIG_H

// ---- Screen ----
#define SCR_W       320
#define SCR_H       240
#define SCR_CX      (SCR_W / 2)
#define SCR_CY      (SCR_H / 2)

// ---- World scale ----
#define CELL_M      2.0f        // cell edge (m)
#define STOREY_M    3.0f        // one storey (m)
#define PARAPET_M   0.6f        // roof edge above the last storey (m)

// ---- City layout (in cells) ----
// Map = border buildings + a road, then BLOCKS x (block + road) per side.
#define BLOCKS        6
#define ROAD_CELLS    5         // carriageway (10 m: one lane each way)
#define WALK_CELLS    2         // sidewalk ring around each block (4 m)
#define LOT_CELLS     14        // building area inside a block (28 m)
#define BLOCK_CELLS   (WALK_CELLS * 2 + LOT_CELLS)
#define PERIOD_CELLS  (BLOCK_CELLS + ROAD_CELLS)
#define BORDER_CELLS  3         // tall buildings closing the city
#define MAP_W         (BORDER_CELLS * 2 + ROAD_CELLS + BLOCKS * PERIOD_CELLS)
#define MAP_H         MAP_W
#define CITY_SEED     1977

// ---- Time of day ----
#define DAY_LENGTH_S  600.0f    // a whole day in real seconds (10 minutes)
#define START_HOUR    16.5f     // the game starts in the late afternoon

// ---- Camera (third person, behind the player) ----
#define FOV_DEG       66.0f     // horizontal field of view
#define CAM_HEIGHT    2.8f      // eye height above the street (m)
#define CAM_LOW_HEIGHT 2.2f     // eye height when pulled in to CAM_MIN_DIST
#define CAM_DIST      5.0f      // distance behind the player (m)
#define CAM_MIN_DIST  2.4f      // closest it gets; nearer walls are cut away
#define CAM_YAW_RATE  4.0f      // how fast the camera swings behind (1/s)
// The camera looks down by y-shear: the horizon row is chosen so that the
// player's hips stay on this row whatever the camera distance and height.
#define PLAYER_SCREEN_Y 178
#define PLAYER_HIP_M  1.0f
#define SKY_ROWS      110       // sky gradient: rows from the horizon to deep blue
#define VIEW_DIST_M   220.0f    // rays stop here
#define FOG_START_M   35.0f     // haze starts...
#define FOG_END_M     210.0f    // ...and is complete here

// ---- Player on foot ----
#define WALK_SPEED    1.8f      // m/s
#define RUN_SPEED     5.2f      // m/s with A held
#define BACK_SPEED    1.2f      // m/s walking backwards
#define TURN_RATE     2.6f      // rad/s at full stick
#define PLAYER_RADIUS 0.35f     // collision circle (m)
#define MOVE_ACCEL    10.0f     // how fast the speed follows the stick (1/s)
#define ENTER_DIST    2.0f      // TRIANGLE reaches a car this close to its body (m)

// ---- Cars (car2 mesh: 6.5 units long) ----
#define CAR_SCALE      0.69f    // metres per model unit -> a 4.5 m car
#define CAR_HALF_LEN   2.2f     // collision box (m)
#define CAR_HALF_WID   0.88f
#define CAR_RADIUS     0.95f    // car-car contact: three circles along the car
#define CAR_WHEELBASE  2.7f
#define CAR_MAX_SPEED  26.0f    // m/s (~94 km/h)
#define CAR_REV_SPEED  6.0f
#define CAR_ACCEL      7.5f     // m/s^2 from standstill
#define CAR_BRAKE      15.0f
#define CAR_MAX_STEER  0.62f    // front-wheel angle at walking pace (rad)
#define CAR_FAST_STEER 0.16f    // ...and at top speed
#define CAR_STEER_RATE 5.0f     // how fast the wheels follow the stick (1/s)
#define CAR_GRIP       9.0f     // lateral grip (1/s): sideways speed dies this fast
#define CAR_HANDBRAKE_GRIP 1.4f
#define CAR_DRAW_DIST  120.0f   // farther cars are not drawn (fog hides them)
#define CAR_FULL_LOD_DIST 22.0f // nearer: specular + sky reflection

// ---- Traffic ----
#define TRAFFIC_CARS   10
#define PARKED_CARS    14
#define LANE_OFFSET_M  1.9f     // lane centre from the road centre (right-hand traffic)
#define PARK_OFFSET_M  4.1f     // parked cars, next to the curb
#define TRAFFIC_SPEED  10.0f    // m/s cruise (36 km/h), +-15 % per car
#define TURN_SPEED     5.5f     // m/s through a turn

// ---- Camera when driving ----
#define CAM_CAR_DIST   7.8f
#define CAM_CAR_HEIGHT 3.4f
#define CAR_SCREEN_Y   168      // row of the car's middle (like PLAYER_SCREEN_Y)
#define CAR_AIM_M      0.8f

#endif // CONFIG_H
