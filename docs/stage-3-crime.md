# Stage 3 — people, carjacking, shooting and police

Roadmap stage 3 from [00-initial-analysis.md](00-initial-analysis.md#010-roadmap).
The streets now have pedestrians. The player can:

- pull a driver out of a car in traffic;
- shoot with a pistol that aims itself.

Crimes bring police with a wanted level of up to three stars. A game ends with
BUSTED or WASTED, and play starts again.

## Code map (new in `open_city/`)

| File | What it does |
|---|---|
| `peds.cpp` | Civilians: sidewalk walking, fleeing, being run over. Officers on foot: chasing and shooting. Spawning around the player. |
| `combat.cpp` | The player's pistol (target choice, hit, miss), health, shot effects, line of sight. |
| `police.cpp` | Heat and stars, dispatch, police car driving, officers getting out, BUSTED and WASTED. |
| `render_person.cpp` | Now adds poses: fallen (tipped forward onto the street), aiming (right arm straight ahead), and a blood pool. People are now clipped behind buildings column by column. |
| `vehicles.cpp` | Lane driving is shared by traffic and police. Police can drive towards a goal. Cars can be taken, police cars carry a crew, and traffic stops for pedestrians. |

## Controls (on foot)

| Control | Handheld | Emulator |
|---|---|---|
| Shoot (held: one shot every 0.32 s) | B | X |
| Lock on: turn to face the target | L1 | Q |
| Get in a car / pull the driver out | TRIANGLE | E |

The HUD shows:

- health, top left;
- stars, top right;
- the target marker while aiming;
- `TRIANGLE: TAKE CAR` next to a car in traffic.

## Pedestrians

There are 18 civilians, kept around the player as GTA does:

- They spawn on the sidewalks of the player's block and its neighbours,
  28–60 m away.
- They never spawn in the near part of the view.
- One that falls more than 70 m behind starts again near the player.

A civilian walks the sidewalk ring of a block. The ring is a square inset
0.7–3.3 m from the curb, walked clockwise or anticlockwise at 1.1–1.7 m/s.

A gunshot within 30 m makes them run, as does the player's car coming at them
faster than 6 m/s. They run for a few seconds, swinging around walls, then walk
back to the nearest point of a ring.

A car faster than 3 m/s that touches someone runs them over: the body falls
the way the car was going. Slower cars push people aside. Bodies stay for 30 s,
then disappear once the player is more than 25 m away.

Traffic brakes for people in front of it. Faces have 16 looks: skin, hair,
shirt, trousers and shoes picked from small tables.

## Pistol

Each shot aims at the best target in front:

- a living person within 32 m;
- inside a ±40° cone, or ±70° while L1 is held;
- in line of sight;
- the one with the lowest `distance + 12 × angle`.

The player turns to face the target. A shot hits with probability
`0.97 − 0.012 × distance`. Civilians fall at one hit, officers at two. With no
target, the shot goes straight on to the first wall.

Each shot shows a muzzle flash, a tracer, and blood (or a spark on a miss).
Every shot scares people within 30 m.

## Police

**Heat.** Crimes add heat:

| Crime | Heat |
|---|---|
| Shot fired | 0.25 |
| Carjacking | 1 |
| Civilian killed (shot or run over by the player) | 2 |
| Officer killed | 4 |

**Stars.**

| Heat | Stars |
|---|---|
| 1.5 or more | 1 |
| 6 or more | 2 |
| 12 or more | 3 |

Heat is capped at 20. When no officer has seen the player for 8 s, heat cools
at 0.7 per second, so one star goes in about 7 s.

**Dispatch.** Each star brings one police car. A car is placed on a lane 55–90
m away, with at least 5 s between cars. When the stars are gone, police cars
and officers vanish as soon as they are out of sight.

**Police cars.** They are navy, with red and blue roof lights that take turns.

- **Out of sight:** they drive the streets with the same lane code as traffic.
  At each junction they take the exit that points most at the player. They
  cruise at 17 m/s and take turns 40 % faster than traffic, without giving way.
- **In sight, within 30 m:** they drive straight at the player. A moving car is
  led by half a second. They can ram.
- **Getting out:** if one stops within 18 m of a player on foot, two officers
  get out.

**Officers on foot.** They run at the player (4.8 m/s). From 11 m, in line of
sight, they stand and shoot about once a second.

- A hit costs 6 health on foot, or 3 in a car.
- Hit probability is `0.55 − 0.025 × distance`.
- Close in, they walk up for the arrest.

**Game over.**

- **BUSTED:** for 2 s, either an officer is within 1.4 m of a player on foot
  slower than 3 m/s, or a crewed police car is within 6.5 m of the player's
  car stopped below 1.2 m/s.
- **WASTED:** health reaches 0. Cars faster than 4 m/s also hurt a player on
  foot.

After 3.5 s, play starts again at the start point on foot:

- full health, no stars;
- no police;
- the car that was being driven stays where it was.

## Pulling a driver out

`TRIANGLE` reaches any car whose body is within 2 m. Traffic stops 1.8 m in
front of a player standing in its lane, so a car is easy to stop and take.

- **Parked cars and empty police cars:** the player gets in at once.
- **Traffic slower than 6 m/s:**
  1. The car brakes.
  2. The player stands at the driver's door for 0.9 s with an arm out.
  3. The driver gets out and runs.
  4. The player drives off. This adds 1 heat.

## Tests (`emulator/open_city_headless`)

```bash
./open_city_headless out 0 --peds                          # people and traffic at the start
./open_city_headless out 90 --place 127:95.6:180 --in 10:10:b 9 11 16 90       # shoot someone
./open_city_headless out 1500 --heat 7 --every 30          # two stars, standing still: WASTED
./open_city_headless out 160 --place 101.1:93:-90 --in 60:75:U --in 80:80:tri --in 115:160:a 80 92 108 160   # carjack
./open_city_headless out 1200 --place 127.6:108.9:-90 --in 3:3:tri --in 10:150:a --heat 7 --every 60   # chased in a car: BUSTED
```

## Memory (ESP32-S3)

The build uses 435 KB of flash and 55 KB of static RAM, which leaves 272 KB for
the heap. People and police add about 3 KB of static data and no new buffers.
The frame rate on the device has not been measured yet.
