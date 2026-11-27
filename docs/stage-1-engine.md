# Stage 1 — engine, city and walking

Roadmap stage 1 from [00-initial-analysis.md](00-initial-analysis.md#010-roadmap):
the engine draws a generated city in 2.5D and the player walks through it in
third person. Cars, people other than the player, shooting and the HUD come in
later stages.

## Code map (`open_city/`)

| File | What it does |
|---|---|
| `open_city.ino` | Thin sketch: `setup()` / `loop()` call `game.cpp`. |
| `game.cpp` | Boot order, frame loop, FPS line, pause (START). |
| `config.h` | Every tunable constant: world scale, city layout, camera, walking. |
| `city.cpp` | City grid generation (roads, sidewalks, lots, parks, plazas). |
| `textures.cpp` | Procedural facade and ground textures with mips and fogged palettes. |
| `render_world.cpp` | Column raycaster for building faces, row renderer for the street, sky. |
| `player.cpp` | Walking, collision against buildings, the follow camera. |
| `render_person.cpp` | Low-poly person made of boxes, with a walk cycle. |
| `board.h`, `platform*`, `display*`, `input_esp32.cpp`, `gfx.*` | Hardware layer taken from `esp32s3-arcade-3d` (DMA scanout, framebuffer graphics). `input_esp32.cpp` now reports every button. |

## City

The map is a 149 × 149 grid of 2 m cells, one byte per cell:

- high nibble: storeys (0 = open ground, 1–15 = building);
- low nibble: ground type, or facade style for a building.

Along each axis the layout repeats road (10 m), sidewalk (4 m), lot area
(28 m), sidewalk (4 m). The whole city is closed by a ring of tall buildings.
There are 6 × 6 blocks.

Each block is one of three kinds:

- a park (about 11 % of blocks): lawn and two crossing paths;
- a plaza (about 6 %);
- 2–3 × 2–3 buildings of 2–15 storeys. Buildings are taller near the centre.

Centre lines and zebra crossings are separate ground types, so each one is a
plain texture lookup. A fixed seed (`CITY_SEED`) always builds the same city.

## Rendering

**Building faces.** There is one ray per screen column. It is a DDA walk through
the grid, using perpendicular distance so there is no fisheye. A face is drawn
only where the ray enters a cell taller than the previous one. Faces are met
front to back, and each fills only the rows still empty above the last face
(per-column clipping, as in Build). So every pixel is painted once, and a
column stops as soon as it is full.

A face is drawn in three parts:

- a flat parapet;
- the upper storeys (one 32 × 32 module per cell and storey);
- the ground floor (shop fronts, or a glass lobby).

Each column has one depth, so the texturing is perspective-correct.

**Street.** The street is drawn row by row below each column's first face. A
row has one depth, so its mip level and fog are chosen per row. The mip level
uses the geometric mean of the texel footprint across the row and along the
view. This keeps the asphalt from shimmering without blurring it flat.

**Sky.** The sky fills what is left at the top of each column. It is a gradient
measured from the horizon.

**Camera tilt.** The camera looks down by y-shear. The follow camera picks the
horizon row so that the player's hips stay on row 178. When a wall pushes the
camera in, it never gets nearer than 2.4 m. Instead the building behind is cut
away: faces are drawn only where a ray enters a taller cell, so a camera inside
a building does not see its walls.

**Light and fog.**

- Faces are lit by the way they face. The sun is high in the south-west.
- Fog blends towards the horizon haze between 35 m and 210 m.
- Ground palettes are pre-fogged in 32 steps.
- Wall palettes are shaded per column and cached, because neighbouring columns
  share them.

## Player

Tank controls, because the handheld has a single stick:

- stick up / down walks;
- stick left / right turns;
- A held sprints (5.2 m/s; walking is 1.8 m/s).

Collision tests the corners of a 0.35 m square against building cells, one axis
at a time, so the player slides along walls.

The camera swings behind the player at 4 /s and pulls in when a building is in
the way.

The figure is the "plan B" from the analysis: 11 boxes. Legs and arms swing
about the hip and the shoulder, with a little bob. Faces are flat-shaded by the
sun, sorted far to near, and drawn over a soft contact shadow.

## Memory (ESP32-S3)

| Buffer | Where | Size |
|---|---|---|
| Framebuffer | internal SRAM | 150 KB |
| Textures + fogged ground palettes | internal SRAM | 37 KB |
| City map | internal SRAM | 22 KB |
| Scanout snapshots | PSRAM | 2 × 150 KB |

The build uses 358 KB of flash and 26 KB of static RAM, which leaves 301 KB for
the heap (Arduino-ESP32 3.3.10, XIAO_ESP32S3, OPI PSRAM). The frame rate on
the device has not been measured yet.

## Testing without the board

```bash
cd emulator
make headless
./open_city_headless out 60 --in 10:60:U 0 60              # walk forward, save frames 0 and 60
./open_city_headless out 12 --place 149:149:45 12           # stand in an intersection, facing SE
./open_city_headless out 0 --map                            # city_map.ppm: one pixel per cell
```
