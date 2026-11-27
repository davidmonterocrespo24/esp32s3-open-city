/*
  ═══════════════════════════════════════════════════════════════
  GAME LOOP AND SCREENS
  TITLE (the camera follows traffic) -> PLAY <-> PAUSE -> MAP / CONTROLS
  A play frame: input -> player -> pistol -> vehicles -> people ->
  police -> camera -> world -> cars and people (far to near) -> shot
  effects -> HUD -> display. Menus draw over the frozen world.
  ═══════════════════════════════════════════════════════════════
*/

#include <Arduino.h>
#include <stdio.h>
#include <stdlib.h>
#include "game.h"
#include "config.h"
#include "platform.h"
#include "display.h"
#include "input.h"
#include "gfx.h"
#include "colors.h"
#include "mathutil.h"
#include "city.h"
#include "textures.h"
#include "render_world.h"
#include "render_person.h"
#include "render_car.h"
#include "vehicles.h"
#include "peds.h"
#include "combat.h"
#include "police.h"
#include "player.h"
#include "ui.h"
#include "lighting.h"
#include "props.h"

enum GameState { GS_TITLE, GS_PLAY, GS_PAUSE, GS_MAP, GS_CONTROLS };

static Camera sCam;
static InputState sIn, sPrev;
static GameState sState = GS_TITLE;
static int sPauseSel = 0;
static int sAttractCar = -1;          // the traffic car the title camera follows
static float sAttractTime = 0.0f;
static float sNavHold = 0.0f;         // menu auto-repeat
static PersonLook sPlayerLook;
static unsigned long sNowMs = 0;

static unsigned long sLastMs = 0, sLastStatMs = 0, sLastStatusMs = 0;
static int sFramesSinceStat = 0;
static float sFps = 0, sLcdFps = 0, sFrameMs = 0;
static uint32_t sLastShown = 0;

// ═══════════════════════════════════════════════════════════════
//  DRAWING
// ═══════════════════════════════════════════════════════════════
static const int ITEM_PLAYER = -1, ITEM_PED = 1000, ITEM_PROP = 2000;
#define MAX_PROP_ITEMS 160

// Cars, people and street furniture, far to near (buildings clip them per column)
static void drawObjects() {
  struct Item { float depth; int idx; };
  static Item items[MAX_VEHICLES + MAX_PEDS + 1 + MAX_PROP_ITEMS];
  static uint16_t propIdx[MAX_PROP_ITEMS];
  static float propDepth[MAX_PROP_ITEMS];
  int n = 0;
  const int np = props_gather(sCam, propIdx, propDepth, MAX_PROP_ITEMS);
  for (int i = 0; i < np; i++) items[n++] = { propDepth[i], ITEM_PROP + propIdx[i] };
  const float maxD = CAR_DRAW_DIST;
  for (int i = 0; i < numVehicles; i++) {
    const Vehicle& v = vehicles[i];
    if (v.role == VR_NONE) continue;
    float depth = (v.x - sCam.x) * sCam.dirX + (v.y - sCam.y) * sCam.dirY;
    if (depth > 0.5f && depth < maxD) items[n++] = { depth, i };
  }
  for (int i = 0; i < MAX_PEDS; i++) {
    const Ped& p = peds[i];
    if (p.role == PR_NONE) continue;
    float depth = (p.x - sCam.x) * sCam.dirX + (p.y - sCam.y) * sCam.dirY;
    if (depth > 0.5f && depth < 80.0f) items[n++] = { depth, ITEM_PED + i };
  }
  if (player.mode != PM_CAR && sState != GS_TITLE)
    items[n++] = { (player.x - sCam.x) * sCam.dirX + (player.y - sCam.y) * sCam.dirY, ITEM_PLAYER };
  for (int i = 1; i < n; i++) {
    Item t = items[i];
    int j = i - 1;
    while (j >= 0 && items[j].depth < t.depth) { items[j + 1] = items[j]; j--; }
    items[j + 1] = t;
  }
  const bool sirenPhase = (sNowMs / 220) & 1;
  for (int i = 0; i < n; i++) {
    const int idx = items[i].idx;
    if (idx == ITEM_PLAYER) {
      PersonPose pose;
      pose.phase = player.animPhase;
      pose.stride = player.animAmount;
      pose.fall = police_gameOver() == GO_WASTED ? fminF(1.0f, police_gameOverTime() * 3.0f) : 0.0f;
      pose.blood = police_gameOver() == GO_WASTED ? clampF(police_gameOverTime() * 0.5f, 0.0f, 1.0f) : 0.0f;
      pose.aim = combat_playerAiming();
      pose.pull = player.mode == PM_JACK ? clampF(player.jackTime / 0.9f, 0.0f, 1.0f) : -1.0f;
      pose.time = sNowMs * 0.001f;
      person_draw(sCam, player.x, player.y, player.heading, pose, sPlayerLook);
    } else if (idx >= ITEM_PROP) {
      props_draw(sCam, idx - ITEM_PROP);
    } else if (idx >= ITEM_PED) {
      const Ped& p = peds[idx - ITEM_PED];
      PersonPose pose = peds_pose(p);
      pose.time = sNowMs * 0.001f + (idx - ITEM_PED) * 0.37f;    // idles out of step
      person_draw(sCam, p.x, p.y, p.heading, pose, peds_look(p));
    } else {
      const Vehicle& v = vehicles[idx];
      CarDraw d;
      d.x = v.x;
      d.y = v.y;
      d.heading = v.heading;
      d.wheelSteer = v.steerAngle;
      d.bodyRoll = v.bodyRoll;
      d.paint = v.paint;
      d.brake = v.braking;
      // lights on at night when someone is at the wheel
      d.lights = lighting.night > 0.35f && (v.role == VR_TRAFFIC || v.role == VR_PLAYER || (v.role == VR_POLICE && v.crew));
      d.siren = v.role == VR_POLICE && v.crew;
      d.sirenPhase = sirenPhase;
      car_draw(sCam, d);
    }
  }
}

// ═══════════════════════════════════════════════════════════════
//  LOOP
// ═══════════════════════════════════════════════════════════════
static void updateStats(unsigned long now, float frameMs) {
  sFramesSinceStat++;
  sFrameMs += (frameMs - sFrameMs) * 0.1f;
  if (now - sLastStatMs >= 500) {
    float secs = (now - sLastStatMs) / 1000.0f;
    sFps = sFramesSinceStat / secs;
    uint32_t shown = displayStats.shown;
    sLcdFps = (shown - sLastShown) / secs;
    sLastShown = shown;
    sFramesSinceStat = 0;
    sLastStatMs = now;
  }
  if (now - sLastStatusMs >= 1000) {
    sLastStatusMs = now;
    plat_status(sFps, sFrameMs, sLcdFps);
  }
}

static void startPlay() {
  // a fresh start at the start point, with people around it
  player_respawn();
  peds_init(CITY_SEED + (uint32_t)sNowMs, player.x, player.y);
  combat_reset();
  police_reset(sCam);
  camera_update(sCam, 0.0f, true);
  sState = GS_PLAY;
}

// Title: follow a traffic car around the city (the player is not in play)
static void updateTitle(float dt) {
  lighting_update(dt);
  tex_animateWater(sNowMs * 0.001f);
  sAttractTime += dt;
  bool snap = false;
  if (sAttractCar < 0 || vehicles[sAttractCar].role != VR_TRAFFIC || sAttractTime > 12.0f) {
    for (int k = 0; k < numVehicles; k++) {
      int i = (sAttractCar + 1 + k) % numVehicles;
      if (vehicles[i].role == VR_TRAFFIC) { sAttractCar = i; break; }
    }
    sAttractTime = 0.0f;
    snap = true;
  }
  if (sAttractCar < 0) return;
  const Vehicle& v = vehicles[sAttractCar];
  player.x = v.x;                     // people gather around what the camera watches
  player.y = v.y;
  const CarControls none = { 0.0f, 0.0f, 0.0f, false };
  vehicles_update(dt, -1, none, false, 0.0f, 0.0f);
  peds_update(dt, sCam);
  combat_updateFx(dt);
  camera_follow(sCam, v.x, v.y, v.heading, v.speed, true, dt, snap);
}

static void update(float dt) {
  lighting_update(dt);
  tex_animateWater(sNowMs * 0.001f);
  // BUSTED / WASTED: no control for a moment, then back to the start
  const bool over = police_gameOver() != GO_NONE;
  const InputState none = {};
  const InputState& in = over ? none : sIn;
  const InputState& prev = over ? none : sPrev;

  CarControls drive;
  player_update(in, prev, dt, drive);
  if (over && player.mode == PM_CAR) drive.brake = 1.0f;
  combat_playerUpdate(in.b, in.l1, dt);
  vehicles_update(dt, player.mode == PM_CAR ? player.car : -1, drive,
                  player.mode != PM_CAR, player.x, player.y);
  player_afterVehicles();
  peds_update(dt, sCam);
  props_update(player.x, player.y);
  police_update(dt, sCam);
  combat_carSmoke(dt);
  combat_updateFx(dt);
  camera_update(sCam, dt, false);

  if (over && police_gameOverTime() > 3.5f) {
    player_respawn();
    combat_reset();
    police_reset(sCam);
    camera_update(sCam, 0.0f, true);
  }
}

void game_setup() {
#if defined(ARDUINO_ARCH_ESP32) && !ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxBufferSize(1024);   // UART: buffered, so a log line never waits for the wire
#endif
  Serial.begin(115200);
#if defined(ARDUINO_ARCH_ESP32) && ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(0);       // USB CDC: never block when no host reads the port
#endif
  delay(50);
  plat_init();
  plat_report_memory("boot");

  input_init();
  // DMA bands + PSRAM snapshots first, then the big internal framebuffer
  // while the internal heap is still unfragmented, then the city data.
  if (!display_init()) plat_log("display_init FAILED\n");
  if (!gfx_init()) plat_log("gfx_init FAILED: no memory for the framebuffer\n");
  if (!tex_init()) plat_log("tex_init FAILED\n");
  if (!city_init()) plat_log("city_init FAILED\n");
  // A city on the microSD card (read now, before the panel needs the bus),
  // else the generated one
  {
    bool loaded = false;
    uint8_t* file = (uint8_t*)plat_alloc_psram(CITY_FILE_SIZE);
    size_t got = 0;
    if (file && plat_readCard("city.bin", file, CITY_FILE_SIZE, &got)) loaded = city_load(file, got);
    free(file);
    if (!loaded) city_build(CITY_SEED);
  }
  if (!props_init()) plat_log("props_init FAILED\n");
  render_init();
  lighting_init(START_HOUR);
  car_initRenderer();
  ui_init();
  plat_report_memory("ready");

  sPlayerLook.skin = rgb(214, 168, 128);
  sPlayerLook.hair = rgb(46, 32, 24);
  sPlayerLook.shirt = rgb(196, 58, 46);
  sPlayerLook.pants = rgb(48, 64, 110);
  sPlayerLook.shoes = rgb(36, 34, 32);
  sPlayerLook.sleeve = sPlayerLook.skin;     // a T-shirt

  player_init();
  vehicles_init(CITY_SEED, player.x, player.y);
  peds_init(CITY_SEED, player.x, player.y);
  combat_reset();
  camera_update(sCam, 0.0f, true);

  sLastMs = millis();
  sLastStatMs = sLastMs;
  sLastStatusMs = sLastMs;
}

void game_loop() {
  unsigned long now = millis();
  unsigned long t0us = micros();
  float dt = (now - sLastMs) / 1000.0f;
  sLastMs = now;
  sNowMs = now;
  dt = dt > 0.1f ? 0.1f : (dt < 0.0f ? 0.0f : dt);

  sPrev = sIn;
  sIn = input_read();
  const bool startP = sIn.start && !sPrev.start, selectP = sIn.select && !sPrev.select;
  const bool okP = (sIn.cross && !sPrev.cross) || (sIn.a && !sPrev.a);
  const bool backP = (sIn.circle && !sPrev.circle) || selectP;
  // menu navigation: stick up / down with auto-repeat
  int nav = 0;
  if (fabsf(sIn.stickY) > 0.5f) {
    if (fabsf(sPrev.stickY) <= 0.5f) { nav = sIn.stickY > 0 ? 1 : -1; sNavHold = 0.0f; }
    else if ((sNavHold += dt) > 0.35f) { nav = sIn.stickY > 0 ? 1 : -1; sNavHold = 0.23f; }
  }

  switch (sState) {
    case GS_TITLE:
      updateTitle(dt);
      if (startP || okP) startPlay();
      break;
    case GS_PLAY:
      update(dt);
      if (startP) { sState = GS_PAUSE; sPauseSel = PI_RESUME; }
      else if (selectP) sState = GS_MAP;
      break;
    case GS_PAUSE:
      sPauseSel = (sPauseSel + nav + PI_COUNT) % PI_COUNT;
      if (startP || (sIn.circle && !sPrev.circle)) sState = GS_PLAY;
      else if (okP) {
        if (sPauseSel == PI_RESUME) sState = GS_PLAY;
        else if (sPauseSel == PI_MAP) sState = GS_MAP;
        else if (sPauseSel == PI_CONTROLS) sState = GS_CONTROLS;
        else startPlay();
      }
      break;
    case GS_MAP:
      if (backP || startP) sState = GS_PLAY;
      break;
    case GS_CONTROLS:
      if (backP || okP || startP) sState = GS_PAUSE;
      break;
  }

  render_world(sCam);
  drawObjects();
  combat_drawFx(sCam);
  const HudStats st = { sFps, sFrameMs, sLcdFps };
  switch (sState) {
    case GS_TITLE:    ui_drawTitle(now); break;
    case GS_PLAY:     ui_drawHUD(sCam, st, now); break;
    case GS_PAUSE:    ui_drawPause(sPauseSel); break;
    case GS_MAP:      ui_drawMap(now); break;
    case GS_CONTROLS: ui_drawControls(); break;
  }

  // Hand the frame to the scanout. On the ESP32 this copies it to a PSRAM
  // snapshot (or drops it if the panel is still busy) and returns at once.
  display_present(gfx_fb);
  updateStats(now, (micros() - t0us) / 1000.0f);
}

void game_debugPlacePlayer(float x, float y, float heading) {
  player.x = x;
  player.y = y;
  player.heading = heading;
  player.speed = 0.0f;
  camera_update(sCam, 0.0f, true);
}

void game_debugStartPlay() {
  startPlay();
}

void game_debugPolice(float x, float y, float heading) {
  vehicles_debugPlacePolice(x, y, heading);
}

void game_debugSetHour(float hour) {
  lighting_setHour(hour);
}

void game_debugSetHeat(float heat) {
  police_setHeat(heat);
}
