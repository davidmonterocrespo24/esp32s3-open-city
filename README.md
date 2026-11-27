# Open City (working title) — ESP32-S3

An original open-city action game (drive, carjack, shoot) for the ESP32-S3
handheld. The game uses 2.5D rendering.

The same handheld runs the owner's MGS and SOTN ports and
[**ARCADE 3D**](https://github.com/davidmonterocrespo24/esp32s3-arcade-3d), a
pseudo-3D racer that you can also
[**play in the browser on Velxio**](https://velxio.dev/example/xiao-arcade-3d),
with no hardware:

[![ARCADE 3D running in the Velxio simulator](docs/img/arcade-3d-velxio.webp)](https://velxio.dev/example/xiao-arcade-3d)

*ARCADE 3D in Velxio: the code, the handheld's circuit, and the game racing on
the simulated ILI9341 panel.*

**Status:** stages 1 to 4 of the roadmap are done, except tuning on the device.

- Stage 1: a generated city in 2.5D, and the player walking through it in third person.
- Stage 2: get into parked cars and drive them, and traffic that keeps to its lanes and turns at junctions.
- Stage 3: pedestrians, pulling drivers out of cars, a pistol that aims itself, and police with up to three wanted stars, ending in BUSTED or WASTED.
- Stage 4: a radar and full HUD, a title screen, pause / map / controls screens, car damage, police that pull drivers out, and a city loaded from the microSD card when one is there.
- A living city:
  - a day and night cycle;
  - districts, a harbour and a skyline;
  - street furniture and traffic lights that traffic obeys;
  - people drawn from sprites baked from a CC0 animation library.

## On the real handheld

<table>
  <tr>
    <td><img src="docs/video/open-city-handheld.gif" alt="Open City on the handheld: getting into a car and driving off"></td>
    <td><img src="docs/video/open-city-handheld-police.gif" alt="Open City on the handheld: the police catch the player"></td>
  </tr>
  <tr>
    <td align="center"><b>Into a car</b> and through the city</td>
    <td align="center"><b>The police</b> catch up at night</td>
  </tr>
</table>

Filmed on the handheld: XIAO ESP32-S3 Sense, an ILI9341 panel, a stick and buttons. The video shows walking, taking a car, driving through the city into the night, the map and a police chase. Watch the [full video (1:28, MP4)](docs/video/open-city-handheld.mp4).

## Screenshots

These are frames from the PC build (`emulator/open_city_headless`), which draws the same framebuffer pixel for pixel as the handheld. On the ESP32-S3 the game currently runs at about 17–21 fps.

![Driving at sunset](docs/img/driving.gif)

| | |
|---|---|
| ![Title](docs/img/title.png) | ![Walking](docs/img/walk.png) |
| Title screen, over a camera following traffic | On foot: street lamps, trees, a phone booth, traffic lights |
| ![Park](docs/img/park.png) | ![Driving](docs/img/drive.png) |
| A park at noon | Driving downtown |
| ![Harbour](docs/img/harbour.png) | ![Skyline](docs/img/skyline.png) |
| The harbour at sunset | Docks, downtown towers and the skyline |
| ![Night](docs/img/night.png) | ![Night driving](docs/img/night_drive.png) |
| Night: lamps, lit windows, a red light | Headlights at night |
| ![Shooting](docs/img/shoot.png) | ![Carjacking](docs/img/carjack.png) |
| The pistol aims itself | Pulling a driver out |
| ![Police](docs/img/police.png) | ![Pause](docs/img/pause.png) |
| Two stars: the officers get out | Pause menu |
| ![Map](docs/img/map.png) | |
| City map | |

**Docs:**

- [docs/00-initial-analysis.md](docs/00-initial-analysis.md) is the first analysis: verdict, engine choice, rendering approach, assets without Blender, microSD use, controls, demo scope and roadmap.
- [docs/stage-1-engine.md](docs/stage-1-engine.md) covers the engine as built: city grid, column raycaster, street rows, camera and player.
- [docs/stage-2-cars.md](docs/stage-2-cars.md) covers cars: physics, traffic AI, the 3D car renderer and hiding cars behind buildings.
- [docs/stage-3-crime.md](docs/stage-3-crime.md) covers pedestrians, the pistol, carjacking, and the police and wanted level.
- [docs/stage-4-hud-menus-card.md](docs/stage-4-hud-menus-card.md) covers the HUD and radar, the screens, the city file on the microSD card, and car damage and arrests.
- [docs/city-life.md](docs/city-life.md) covers the time of day, districts, street furniture, traffic lights, and the sprite baker for people.

## Credits

- People: animations and mannequin from the [Universal Animation Library](https://opengameart.org/content/universal-animation-library) by Quaternius (CC0). They are baked into sprites by `tools/bake_people.py`.
- glTF loading in the baker: [cgltf](https://github.com/jkuhlmann/cgltf) (MIT).

## Layout

| Folder | What is in it |
|---|---|
| `open_city/` | The Arduino sketch: every game source. It is built as-is for the ESP32 and for the PC. |
| `emulator/` | PC builds: a Raylib window, and a headless renderer that writes PPM frames. |
| `docs/` | Design and engine notes. |

## The handheld

The same unit as `esp32s3-arcade-3d`:

| Part | Details |
|---|---|
| MCU | Seeed XIAO ESP32-S3 Sense: 240 MHz dual core, 8 MB octal PSRAM, microSD slot |
| Display | ILI9341 320×240 SPI: SCK D8, MOSI D10, MISO D9, CS D3, D/C D6, RST D4, backlight to 3V3 |
| Input | analog stick on D0 / D1, A on D5, B on D7, six buttons on a resistor ladder on D2 |

<table>
  <tr>
    <td><img src="docs/img/handheld-front.webp" alt="The handheld from the front"></td>
    <td><img src="docs/img/handheld-back.webp" alt="The handheld from the back: the wiring"></td>
  </tr>
  <tr>
    <td align="center"><b>Front</b>: the XIAO ESP32-S3 Sense, the ILI9341 panel, the stick and the buttons on a 70×90 mm perfboard (the Sense's camera module is unplugged, beside it)</td>
    <td align="center"><b>Back</b>: the point-to-point wiring under the panel</td>
  </tr>
</table>

**Wiring** (part drawings from [Velxio](https://velxio.dev)):

![Wiring of the ESP32-S3 handheld](docs/img/handheld-wiring.svg)

## Building for the handheld

Use the Arduino IDE or `arduino-cli`, with these settings:

- Board: **XIAO_ESP32S3**
- **Tools → PSRAM → OPI PSRAM**
- **Tools → USB CDC On Boot → Enabled**. This is mandatory: GPIO43 is the panel's D/C line.

```bash
arduino-cli compile --fqbn esp32:esp32:XIAO_ESP32S3:PSRAM=opi open_city
arduino-cli upload  --fqbn esp32:esp32:XIAO_ESP32S3:PSRAM=opi -p COM9 open_city
```

The original dev board is selected with `BOARD` in `open_city/board.h`.

## PC emulator

```bash
cd emulator
make            # open_city_emu.exe (MinGW g++ + Raylib in C:/raylib)
make headless   # open_city_headless (any C++17 g++)
```

| Key | Handheld | On foot | Driving |
|---|---|---|---|
| Arrows | stick | walk / turn | steer (up / down also accelerate / brake) |
| Space or Left Shift | A | sprint | accelerate |
| X | B | shoot | brake, then reverse |
| E | TRIANGLE | get in a car (pulls the driver out of traffic) | get out (below 9 km/h) |
| Q | L1 | lock on to the target | handbrake |
| Enter | START | pause menu (start game on the title) | pause menu |
| Tab | SELECT | city map | city map |
| C | CROSS | menus: choose | menus: choose |
| Esc | CIRCLE | menus: back | menus: back |
| F12 | — | screenshot | screenshot |
