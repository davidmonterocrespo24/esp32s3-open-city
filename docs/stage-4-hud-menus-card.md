# Stage 4 — HUD, menus, the microSD card, and police that arrest drivers

This page covers roadmap stage 4 from
[00-initial-analysis.md](00-initial-analysis.md#010-roadmap), together with a fix
to the police chase. Tuning on the device, the last part of the stage, is not
done yet: it needs the board connected.

## Police against a player in a car

Before this stage, police cars could only push the player's car. BUSTED needed
the car standing still with a police car pinning it, which hardly ever happened
on the move. Now a chase can end.

- **Car damage.** Hitting a wall costs health for the speed it takes away above
  walking pace (× 2.2 per m/s). Car-to-car contacts cost `1.5 × impulse`.
  Police shots that hit cost 5.

  | Car health | Effect |
  |---|---|
  | Below 50 | Light smoke from the bonnet |
  | Below 25 | Dark smoke, and the engine has 60 % of its power |
  | 0 | No throttle, black smoke and flames. The player has to get out. |

- **The officers get out.** A police car stops within 12 m of the player's car
  once that car is slower than 3.5 m/s, and two officers get out.
  - They run to the driver's door.
  - Once there, with the car slower than 2.5 m/s, they pull the player out:
    BUSTED after 2 s.
  - If the player gets away, they shoot at the car: 3 damage to the player and
    5 to the car per hit.
- **Three stars.** The officers also shoot from the police car's window when
  within 22 m, about once every 1.2 s.

## HUD (`ui.cpp`)

- **Top left:** health.
- **Top right:** stars.
- **Top centre:** the FPS line, `FPS / frame ms / LCD`.
- **Radar, bottom left** (68 × 68 px):
  - It shows the map around the player at 2.2 m per pixel, about 150 m across.
  - It turns with the camera, so the view direction is up. An `N` on the rim
    shows north.
  - The player is an arrow.
  - Police cars are blips flashing red and blue, and officers on foot are blue
    dots. Anything farther than the edge is shown on the edge.
- **In a car:** the speed, bottom right.
- **Next to a car:** the get-in hint.
- **While aiming:** the target marker.

## Screens

| Screen | How to get there | What it does |
|---|---|---|
| Title | At power-on | "OPEN CITY" over a camera that follows traffic around the city, switching cars every 12 s. START or CROSS starts the game at the start point. |
| Pause | START in play | RESUME, CITY MAP, CONTROLS, RESTART. Stick up / down with auto-repeat, CROSS or A to choose, CIRCLE or START to go back. The world is frozen. |
| City map | SELECT in play, or from pause | The whole city, north up, with the player's arrow and the police cars. SELECT, CIRCLE or START goes back. |
| Controls | From pause | Every control, with the PC keys. |

## The city on the microSD card

At boot the game looks for `/opencity/city.bin` on the card. If there is no
card or no file, it generates the city as before.

The format is little endian, `CITY_FILE_SIZE` = 22,213 bytes:

| Bytes | Content |
|---|---|
| 0–3 | `OCTY` |
| 4–5 | version, 1 |
| 6–7 | width, 149 |
| 8–9 | height, 149 |
| 10–11 | 0 |
| 12– | one byte per cell, row by row from the north-west corner: storeys in the high nibble, ground type or facade style in the low nibble (see `city.h`) |

Only a file with this build's map size loads. Traffic and people follow the
generated road and sidewalk layout, so an edited city should keep the road
grid. Buildings, heights, facades, parks and plazas can change freely.

To make one, export the generated city, edit the bytes, and copy the file to
the card:

```bash
cd emulator
./open_city_headless out 0 --export-city city.bin
```

- **Emulator:** its "card" is `emulator/sd/opencity/city.bin`.
- **Tested on the PC:** an edited file loads, and the change shows in the
  street and on the radar.

**On the handheld** the card shares SPI2 with the panel (CS on GPIO21).
`plat_readCard()` mounts it with ESP-IDF's SD-over-SPI driver on the bus that
`display_init()` already set up. It reads the file, then unmounts, which leaves
the bus to the panel. This happens once at boot, before the first frame goes
out. It compiles, but it has not run on the board yet.

## Memory (ESP32-S3)

The build uses 502 KB of flash (the FAT and SD drivers add 67 KB) and 57 KB of
static RAM, which leaves 270 KB for the heap. The 22 KB file buffer is in PSRAM
and is freed once the city is loaded.

## Tests

```bash
./open_city_headless out 200 --title 150                                         # title screen
./open_city_headless out 60 --in 30:30:start 60                                  # pause menu
./open_city_headless out 60 --in 30:30:select 60                                 # city map
./open_city_headless out 900 --place 127.6:108.9:-90 --in 3:3:tri --in 10:150:a --heat 7 --every 15   # chase ends in BUSTED
./open_city_headless out 0 --export-city city.bin                                # city file
```
