# A living city: time of day, districts, street furniture, traffic lights, people

These features came after the four roadmap stages:

- the time of day;
- districts, the harbour and the skyline;
- street furniture;
- traffic lights;
- people drawn from baked sprites, replacing the box figures.

## Time of day (`lighting.cpp`)

The clock runs a whole day in `DAY_LENGTH_S` (600 s). The game starts at
`START_HOUR` (16:30), so dusk comes after a few minutes. The HUD shows the time
under the stars.

Key hours set three things:

- the sky's top colour;
- the horizon colour, which is also the fog;
- the light: a level with a colour tint, orange at sunset and blue at night.

| Hour | Scene |
|---|---|
| 0–5 | Night |
| 6:30 | Dawn |
| 8–17 | Day |
| 19:00 | Sunset |
| 20:30 | Dusk |
| 22–24 | Night |

`lighting.night` (0 to 1) switches on the night extras:

- **Lit windows.** Each storey of each cell and face has its own chance to be
  lit, so a window keeps its light. This uses the racer's per-period palette
  routine `gfx_texColumnWin`, and three kinds of light: a warm lamp, a pale
  light and a TV blue.
- **Shop fronts and signs** stay bright (`SHOP_GLOW_MASK`).
- **Stars**, fixed in the sky by compass bearing.
- **Distant windows** in the skyline.
- **Cars with a driver:** headlights with a pool on the street, and tail lights.
- **Street lamps:** two heads and a pool of light.

The palettes are rebuilt only when `lighting.epoch` changes, about every 0.4 s.
That covers the fogged ground palettes, the sky gradient, and the lit-window and
prop palettes. Wall palettes are cached per column with the epoch in their key.

## Districts, the harbour and the skyline (`city.cpp`)

| District | Where | Buildings |
|---|---|---|
| Downtown | the middle 2 × 2 blocks | 9–15 storeys, mostly glass (`F_GLASS`) |
| Industry | the east column | warehouses, 1–3 storeys (`F_WAREHOUSE`: ribbed sheet, roller doors) |
| Docks | the south row | warehouses, 1–2 storeys, and open quays |
| Residential | the rest | 2–8 storeys, rising towards the middle, more parks |

**The harbour.** South of the last road there is a quay, then the sea
(`G_WATER`). The sea also lies beyond the map's south edge, so the view runs to
the horizon. The water's four tones rotate three times a second, so the waves
move without extra work per pixel.

- People and cars cannot enter the water (`city_blockedAt`).
- Sight lines and the camera can cross it (`city_solidAt`).

**The skyline.** The border buildings are now 3–7 storeys. Behind them, a ring
of far towers is drawn in the sky. Its height is set per 1/1024 of the compass,
and it is open over the sea. It is drawn in a colour between the haze and the
sky, with lit windows at night.

## Street furniture (`props.cpp`)

The placement is computed from the city map at boot, about 830 props:

- **Lamps:** on every curb, every 12 m.
- **Trees:** between the lamps in residential streets.
- **Parks:** trees on the lawn, and benches along the paths.
- **Plazas:** a few trees and benches.
- **Bus stops:** one per residential or downtown block.
- **Phone booths:** on every other block.
- **Traffic lights:** one per approach to each junction, on the corner to the
  right of the incoming traffic.

**Drawing.** Props are Doom-style sprites facing the camera, painted in code
at 10 texels per metre, 4.7 KB in all. They share one 16-colour palette, fogged
and lit per fog level. They are hidden behind building faces column by column,
and sorted with the cars and people.

**Buckets.** Props sit in 16 m buckets, so a frame only looks at those within
90 m.

**Collisions.**

- People walk round trunks, poles and booths.
- A car knocks lamps, traffic lights, benches, bus stops and booths over above
  2.5 m/s. It slows and takes a little damage. Knocked props come back once the
  player is 100 m away.
- A tree stops a car like a wall.

## Traffic lights

Each junction runs a 24 s cycle, offset from junction to junction:

| Seconds | East–west | North–south |
|---|---|---|
| 0–9.5 | green | red |
| 9.5–11.5 | amber | red |
| 11.5–12 | red | red |
| 12–21.5 | red | green |
| 21.5–23.5 | red | amber |
| 23.5–24 | red | red |

Traffic stops at red. It also stops at amber, unless it is already too close to
stop (`v² / 12 + 1 m`). A car waiting at a light counts as "waiting", so cars
already in the junction never wait for it. Police ignore the lights.

Over 3 minutes of traffic, the mean speed falls from 7.9 to 3.8 m/s, and no car
is stuck.

## People from baked sprites (`tools/sprite_baker`)

`python tools/bake_people.py` does the whole job:

1. It downloads the CC0 **Universal Animation Library** (Quaternius) from
   OpenGameArt into `assets/third_party/`. This folder is not in git.
2. It builds the baker.
3. It writes `open_city/person_sprites.h`.

**The baker** reads the glTF mannequin with **cgltf** (one header, MIT). For
each frame it:

- samples the clip (linear, with slerp for rotations);
- computes the 53 bones;
- skins the 8,546 vertices;
- rasterises the 13,744 triangles with a z-buffer.

The view is orthographic, looking 15° down, from 8 directions. Direction 0 is
the back, as the follow camera sees the player.

**Regions.** Each pixel stores `1 + region × 6 + shade`. The region comes from
the triangle's strongest bone:

- skin: head and hands;
- hair: the top and back of the head;
- shirt: spine, shoulders and upper arms;
- sleeves: forearms;
- trousers: hips and legs;
- shoes: feet.

A dark rim outlines the figure.

**Poses.**

| Pose | Clip | Frames |
|---|---|---|
| Idle | `Idle_Loop` | 4 |
| Walk | `Walk_Loop` | 8 |
| Run | `Sprint_Loop` | 8 |
| Aim | `Pistol_Aim_Neutral` | 1 |
| Shoot | `Pistol_Shoot` | 2 |
| Death | `Death01` | 6 |
| Pull (carjacking) | `Interact` | 3 |

That is 32 poses × 8 directions = 256 frames, trimmed to the figure:
219 KB, in flash.

**In the game** (`render_person.cpp`):

- **Pose to frame:** death follows `fall`, the pull follows the carjack timer,
  walk and run follow the stride phase (one clip per two steps), and idle
  follows time.
- **Direction:** where the person faces, against the line of sight.
- **Palette:** each person gets their own 37-entry palette from their look
  (skin, hair, shirt, sleeves, trousers, shoes), lit by the time of day and
  fogged. 16 civilian looks have long or short sleeves; officers wear navy.
- **Falling:** the death clip falls backwards, so a dying person is turned to
  face the shot and the body lands away from it. The blood pool and the shadow
  sit under the chest (`PS_DEATH_CHEST_F`, written by the baker).

## Memory (ESP32-S3)

The build uses 740 KB of flash (22 %), up 225 KB, almost all of it the people
sprites. It uses 67 KB of static RAM. About 17 KB of internal RAM should stay
free after the big buffers; textures fall back to PSRAM if it runs out. Prop
data is in PSRAM. The frame rate on the device has not been measured yet.
