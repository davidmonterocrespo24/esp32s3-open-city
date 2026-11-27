# Stage 2 — cars, driving and traffic

Roadmap stage 2 from [00-initial-analysis.md](00-initial-analysis.md#010-roadmap):
the player can get into a parked car, drive it, and get out again. Traffic
drives around the city. Carjacking (pulling a driver out), pedestrians,
shooting and police are stage 3.

## Code map (new in `open_city/`)

| File | What it does |
|---|---|
| `vehicles.cpp` | Car physics, traffic AI, parked cars, car-car and person-car contacts. |
| `render_car.cpp` | The 3D car renderer taken from `esp32s3-arcade-3d`, now projecting with the city camera and hidden behind buildings column by column. |
| `car2_mesh.h`, `car2_texture.h` | The racer's car: 428 vertices, 312 triangles, 128 × 128 texture. The sources and converters are in `assets/`. |
| `player.cpp` | Now has two modes, on foot and driving. It handles getting in and out, and blends the camera between the two framings. |

## Driving

| Control | Handheld | Emulator |
|---|---|---|
| Accelerate | A, or the stick pushed well up | Space / Left Shift, or Up |
| Brake, then reverse | B, or the stick pushed well down | X, or Down |
| Steer | stick left / right | Left / Right |
| Handbrake | L1 | Q |
| Get in / get out | TRIANGLE | E |

You can get in when the player is within 1.4 m of a parked car's body. The HUD
then shows `TRIANGLE: GET IN`. You can get out below 9 km/h. The player steps
out on the driver's side if there is room. Otherwise they step out on the
other side, behind the car, or in front of it, whichever is free first. The car
stays parked there. One car is parked at the curb right next to the starting
point.

## Physics

Every car runs the same code, whoever drives it: the player, the AI, or nobody.

- **Velocity.** The world velocity is split, in the car's frame, into a forward
  part and a sideways part.
- **Engine and brakes** act on the forward part. Acceleration fades towards the
  top speed of 94 km/h. Braking at standstill reverses (player only). Rolling
  resistance and air drag slow the car down.
- **Tyres.** They kill the sideways part at `CAR_GRIP` (9 /s). With the
  handbrake this drops to 1.4 /s and the rear steps out.
- **Steering.** The heading turns at `speed / wheelbase × tan(wheel angle)`. The
  wheel angle follows the stick smoothly, and its limit shrinks with speed
  (0.62 rad at walking pace, 0.16 rad at top speed).
- **Buildings.** A move that would put a corner, side or end of the car inside a
  building is refused one axis at a time. So the car slides along walls and
  bounces a little.
- **Car against car.** Each car is three circles along its axis. Overlaps are
  pushed apart, with parked cars counting as twice as heavy, and get a soft
  bounce.
- **People.** People are pushed out of cars, so the player cannot walk through
  them.
- **Visuals.** The front wheels show the real wheel angle, and the body leans out
  of turns.

## Traffic

The city has 10 traffic cars and 14 parked cars. Traffic keeps to the right:
lanes are 1.9 m from the centre line, and parked cars sit 4.1 m from it, against
the curb.

**Junctions.** About 20 m before a junction, a car picks straight on (weight 2),
right (1) or left (1), only among the roads that exist there. A turn is a
quarter circle tangent to both lanes:

- right turns hug the corner with a 5 m radius;
- left turns sweep through the middle with a 7.5 m radius.

**Steering.** Cars steer by pure pursuit: they aim at a point a few metres
ahead on the lane, or on the turn path.

**Speed.** A car cruises at 10 m/s ± 15 %. It brakes into turns, down to
5.5 m/s (4.4 m/s for right turns). On top of that:

- **Give way.** A car waits at a junction while another car is inside it. A car
  already inside never waits for the cars that are waiting for it, so there are
  no deadlocks.
- **Keep distance.** A car brakes for any car in its lane ahead, and for the
  player on foot.
  - While a car is straight in its lane, an obstacle's distance is measured
    against the lane line, not the car's heading. So a car parked at the curb
    never counts as "in front".
  - The width an obstacle covers across the lane depends on its angle, so a car
    standing across the lane blocks it.

A traffic car that stays stuck for 15 s, more than 30 m from the player, starts
again somewhere else.

`open_city_headless out 5400 --trails` drives 3 minutes of traffic. It writes
`trails.ppm`, the path of every car over the map, and prints the mean speed and
the number of cars that are stuck. Result: 7.9 m/s mean, and no car stopped
longer than 5 s.

## Drawing cars

The renderer is the racer's, unchanged inside:

- perspective-correct texturing;
- Gouraud diffuse light, specular, and sky reflection;
- paint recolouring;
- the wheels found by mesh connectivity at boot, with the front wheels steering
  and the body rolling.

**What changed: the projection.** The model is placed in the world:
`CAR_SCALE` = 0.69 m per unit, so the car is 4.5 m long. Then it is projected
by the city camera (y-shear, no pitch), so cars sit exactly on the street the
raycaster draws.

**Hiding behind buildings.** The raycaster stores, for every column, 1/depth
of the nearest building face (`renderColIZ`). That face covers everything behind
it below its top, and every car is lower than any building. So a car pixel is
drawn exactly when its 1/depth is larger.

- A car whose columns are all covered is skipped before lighting.
- Shadows and brake lights cannot be clipped per pixel. They are drawn only
  where nothing hides them.

Cars beyond 22 m skip the specular and the sky reflection. Beyond 120 m they
are not drawn at all; the fog hides them by then.

**Draw order.** Cars and the player on foot are sorted far to near after the
world is drawn.

## Memory (ESP32-S3)

New internal SRAM:

- car texture: 16 KB;
- per-vertex and per-triangle work arrays: about 25 KB, static.

The build uses 421 KB of flash and 52 KB of static RAM, which leaves 275 KB for
the heap. The heap holds:

- the framebuffer, 150 KB;
- textures and palettes, 38 KB;
- the map, 22 KB;
- the car texture, 16 KB;
- the DMA bands, 10 KB.

That leaves about 39 KB of internal RAM free. The frame rate on the device has
not been measured yet.
