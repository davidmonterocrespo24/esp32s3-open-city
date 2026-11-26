# 0. Initial analysis

> First answer given to the owner on 2026-11-26, before the detailed research.
> The detailed pages (01–10) refine, quantify and source-check it.

## 0.1 The request

A new game for the same ESP32-S3 handheld used by `esp32s3-arcade-3d` and the
MGS / SOTN ports: an original open-city action game in the spirit of the first
3D GTA games. The player sees the city in third person, steals cars by pulling
the driver out, drives around, gets out on foot and shoots NPCs. The target is
a demo that works well, built with 2.5D rendering pushed as far as it goes.

The owner's notes:
- **Engines considered:**
  - EDuke32: GPLv2+ plus BUILDLIC, non-commercial, needs Ken Silverman's permission. Rejected.
  - GZDoom: GPLv3, so sources must be published.
  - Ion Fury: no public code.
- **Storage:** use the microSD card for maps and assets.
- **Characters:** either render a 3D human model's moves into images, or use the 3D model directly.
- **Tools:** no Blender and no big installs; use free assets.

## 0.2 Verdict

**Feasible as a demo at the level of Duke Nukem 3D or Driver 2 (PlayStation)**,
not at the level of GTA III (PS2). Driver 2 already let the player get out and
steal cars.

Reference point: the MGS port runs the dock at about 15 fps on this handheld.
A purpose-built 2.5D engine should reach 20–30 fps at 320×240. That figure is
an estimate, refined in [01](01-hardware-and-budgets.md).

## 0.3 Engines

| Option | License | Fits the S3? | Verdict |
|---|---|---|---|
| EDuke32 (Build) | GPLv2+ and BUILDLIC (non-commercial) | — | No: license |
| GZDoom | GPLv3 | No: hundreds of MB, OpenGL-oriented | No |
| Classic Doom (PrBoom) | GPLv2 | Runs on the ESP32 | No: an FPS engine with static maps, no vehicles, no open city |
| Ion Fury | No public code | — | No |
| **Own engine on the racer's base** | Owner's choice | Yes | **Recommended** |

The racer (`esp32s3-arcade-3d`) already provides:
- the DMA display pipeline;
- the framebuffer graphics library;
- procedural textures;
- the 3D car mesh renderer;
- the HUD/UI code;
- the PC emulator and the headless test harness.

Build's ideas (sectors, portals, per-column clipping) are free to use; its code
is not.

## 0.4 Getting the most out of 2.5D

- **City:** a grid of blocks with heights.
  - Building walls are drawn per screen column, as in Doom. Each column has one depth, so the texturing is perspective-correct for free.
  - Streets and sidewalks are drawn per row, like the racer's road.
  - Each world pixel is painted once.
- **Camera:** third person, behind the character. It looks slightly down by moving the horizon (y-shearing, as in Duke Nukem 3D).
- **Cars:** low-poly 3D meshes drawn by the existing renderer and clipped against buildings per column.
- **People:** pre-rendered sprites in 8 directions for every animation: walk, run, shoot, die, pull the driver out, get in and get out.
  - Indexed colour gives clothing variety for free through palette swaps.
  - Real-time 3D people are possible but cost much more per character. The player could move to 3D later.

## 0.5 Assets without Blender

Nothing new needs installing. The tools are already on this machine: g++ in
WSL, arduino-cli, and Windows Python with PIL.

| Need | Source | License | Use |
|---|---|---|---|
| Cars | Kenney Car Kit: 40+ low-poly models, OBJ/FBX/glTF | CC0 | The racer's OBJ converter |
| People animations | KayKit Character Animations: glTF; walk, run, one-handed pistol shooting | CC0 | Sprite baker |
| People animations | Quaternius Universal Animation Library: glTF; 8-direction locomotion, sprint, deaths | CC0 | Sprite baker |
| City textures | Generated in code, as in the racer | — | — |

Both animation sets need a compatible character model. The model is chosen when
the packs are opened.

**Sprite baker:** a small C++ PC tool built with the g++ that is already
installed. It reads the glTF models with cgltf (a single header, MIT), renders
each animation in 8 directions with our own software renderer, and writes
indexed sprite sheets for the console.

**Plan B, with zero downloads:** low-poly people built in code (head, torso,
arms, legs) with code-driven animation, PS1 style. It is simpler, but it looks
cruder.

## 0.6 microSD

The card works as in MGS, but it shares the SPI bus with the panel. At 30 fps
the panel uses nearly the whole bus: a full frame takes about 30.7 ms at
40 MHz.

So the game loads the whole city from the card into PSRAM at boot and does not
read the card during play. The city is estimated to need 2–4 MB of the 8 MB.

## 0.7 Controls

The handheld has:
- an analog stick;
- two digital buttons, A (D5) and B (D7);
- a resistor ladder (CIRCLE, CROSS, TRIANGLE, L1, START, SELECT) that reads only one button at a time.

The mapping follows from that:
- **Held or combined actions go on A and B:** accelerate and brake, sprint and shoot.
- **One-shot actions go on the ladder:** TRIANGLE to get in or out of a car, L1 to aim or for the handbrake.
- **Camera and aiming:** there is no second stick, so the camera follows automatically and aiming is automatic. GTA III had lock-on too.

## 0.8 Demo scope

- a neighbourhood of 4×4 to 6×6 blocks;
- 8–12 traffic cars and 10–20 pedestrians;
- one pistol;
- carjacking by pulling the driver out;
- basic police with a wanted level;
- a minimap.

## 0.9 Legal

GTA-like mechanics are fine. The city, characters, name and art must be
original. No GTA assets or code: Take-Two took down re3 and sued its
developers. See [10](10-legal-and-licensing.md).

## 0.10 Roadmap

Each stage ends playable on the console:

1. Engine, city and walking with the camera.
2. Cars: driving, getting in and out, traffic.
3. Pedestrians, carjacking, shooting and police.
4. HUD, menus, loading from the microSD and tuning on the device.

## Sources

- Kenney Car Kit: <https://kenney.nl/assets/car-kit>, <https://kenney-assets.itch.io/car-kit>
- KayKit Character Animations: <https://kaylousberg.itch.io/kaykit-character-animations>
- Quaternius Universal Animation Library: <https://quaternius.com/packs/universalanimationlibrary.html>
- cgltf: <https://github.com/jkuhlmann/cgltf>
- MGS port frame rate: `mgs_reversing/README.md` (port status: "the dock runs at about 15 fps")
- Panel timing: `esp32s3-arcade-3d/wiki/04-display-pipeline.md`
