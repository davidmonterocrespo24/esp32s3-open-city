/*
  ═══════════════════════════════════════════════════════════════
  GAME LOOP (stage 3: people, carjacking, shooting, police)
  input -> player -> pistol -> vehicles -> people -> police -> camera
  -> world -> cars and people (far to near) -> shot effects -> HUD
  -> display
  ═══════════════════════════════════════════════════════════════
*/

#include <Arduino.h>
#include <stdio.h>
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

static Camera sCam;
static InputState sIn, sPrev;
static bool sPaused = false;
static PersonLook sPlayerLook;
static unsigned long sNowMs = 0;

static unsigned long sLastMs = 0, sLastStatMs = 0, sLastStatusMs = 0;
static int sFramesSinceStat = 0;
static float sFps = 0, sLcdFps = 0, sFrameMs = 0;
static uint32_t sLastShown = 0;

// ═══════════════════════════════════════════════════════════════
//  DRAWING
// ═══════════════════════════════════════════════════════════════
static const int ITEM_PLAYER = -1, ITEM_PED = 1000;

// Cars and people, far to near (buildings clip both per column)
static void drawObjects() {
  struct Item { float depth; int idx; };
  static Item items[MAX_VEHICLES + MAX_PEDS + 1];
  int n = 0;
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
  if (player.mode != PM_CAR)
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
      pose.aim = combat_playerAiming() || player.mode == PM_JACK;
      person_draw(sCam, player.x, player.y, player.heading, pose, sPlayerLook);
    } else if (idx >= ITEM_PED) {
      const Ped& p = peds[idx - ITEM_PED];
      person_draw(sCam, p.x, p.y, p.heading, peds_pose(p), peds_look(p));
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
      d.siren = v.role == VR_POLICE && v.crew;
      d.sirenPhase = sirenPhase;
      car_draw(sCam, d);
    }
  }
}

// A five-pointed star (five tips around a pentagon: both convex)
static void drawStar(float cx, float cy, float r, uint16_t col) {
  float outer[10], inner[10];
  for (int k = 0; k < 5; k++) {
    const float a = -1.5707963f + k * 1.2566371f, b = a + 0.6283185f;
    outer[2 * k] = cx + cosf(a) * r;          outer[2 * k + 1] = cy + sinf(a) * r;
    inner[2 * k] = cx + cosf(b) * r * 0.45f;  inner[2 * k + 1] = cy + sinf(b) * r * 0.45f;
  }
  gfx_fillPoly(inner, 5, col);
  for (int k = 0; k < 5; k++) {
    const int p = (k + 4) % 5;
    gfx_fillTri(outer[2 * k], outer[2 * k + 1], inner[2 * p], inner[2 * p + 1], inner[2 * k], inner[2 * k + 1], col);
  }
}

static void drawHUD() {
  char buf[48];
  snprintf(buf, sizeof(buf), "%2d FPS %4.1fMS LCD %2d", (int)(sFps + 0.5f), sFrameMs, (int)(sLcdFps + 0.5f));
  gfx_textShadow(4, SCR_H - 11, buf, rgb(160, 255, 170), 1, COL_BLACK);

  // Health: a bar under a red cross
  gfx_fillRect(6, 9, 9, 3, rgb(220, 40, 40));
  gfx_fillRect(9, 6, 3, 9, rgb(220, 40, 40));
  gfx_fillRect(19, 7, 62, 7, COL_BLACK);
  gfx_fillRect(20, 8, (int)(60 * playerHealth / 100.0f), 5, rgb(220, 40, 40));

  // Wanted stars
  const int stars = police_stars();
  for (int i = 0; i < 3; i++) {
    const float cx = SCR_W - 12.0f - i * 17.0f;
    drawStar(cx + 1, 12, 7.5f, COL_BLACK);
    drawStar(cx, 11, 7.0f, i < stars ? rgb(255, 214, 60) : rgb(70, 70, 76));
  }

  // The pistol's target while aiming: a red marker over its head
  const int t = combat_target();
  if (t >= 0 && combat_playerAiming()) {
    float sx, sy, d;
    if (camera_project(sCam, peds[t].x, peds[t].y, 2.1f, sx, sy, d))
      gfx_fillTri(sx - 4, sy - 6, sx + 4, sy - 6, sx, sy, rgb(255, 50, 40));
  }

  if (player.mode == PM_CAR) {
    snprintf(buf, sizeof(buf), "%3d KM/H", (int)(fabsf(player.speed) * 3.6f + 0.5f));
    gfx_textShadow(SCR_W - gfx_textWidth(buf, 2) - 6, SCR_H - 20, buf, COL_WHITE, 2, COL_BLACK);
  } else if (player.mode == PM_FOOT && player.nearCar >= 0) {
    const bool taken = vehicles[player.nearCar].role == VR_TRAFFIC;
    gfx_textCentered(SCR_CX, SCR_H - 26, taken ? "TRIANGLE: TAKE CAR" : "TRIANGLE: GET IN", COL_WHITE, 1, COL_BLACK);
  }

  // Red edges when hurt
  const float hurt = combat_hurtFlash();
  if (hurt > 0.02f) {
    const int a = (int)(14 * hurt);
    const uint16_t red = rgb(200, 0, 0);
    gfx_fillRectMode(0, 0, SCR_W, 8, red, GFX_BLEND, a);
    gfx_fillRectMode(0, SCR_H - 8, SCR_W, 8, red, GFX_BLEND, a);
    gfx_fillRectMode(0, 8, 8, SCR_H - 16, red, GFX_BLEND, a);
    gfx_fillRectMode(SCR_W - 8, 8, 8, SCR_H - 16, red, GFX_BLEND, a);
  }

  const GameOver over = police_gameOver();
  if (over != GO_NONE) {
    const bool wasted = over == GO_WASTED;
    gfx_textCentered(SCR_CX, SCR_CY - 30, wasted ? "WASTED" : "BUSTED",
                     wasted ? rgb(230, 40, 40) : rgb(120, 170, 255), 4, COL_BLACK);
  }
  if (sPaused) gfx_textCentered(SCR_CX, SCR_CY - 7, "PAUSED", COL_WHITE, 2, COL_BLACK);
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

static void update(float dt) {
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
  police_update(dt, sCam);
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
  city_build(CITY_SEED);
  render_init();
  car_initRenderer();
  plat_report_memory("ready");

  sPlayerLook.skin = rgb(214, 168, 128);
  sPlayerLook.hair = rgb(46, 32, 24);
  sPlayerLook.shirt = rgb(196, 58, 46);
  sPlayerLook.pants = rgb(48, 64, 110);
  sPlayerLook.shoes = rgb(36, 34, 32);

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
  if (sIn.start && !sPrev.start) sPaused = !sPaused;
  if (!sPaused) update(dt);

  render_world(sCam);
  drawObjects();
  combat_drawFx(sCam);
  drawHUD();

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

void game_debugSetHeat(float heat) {
  police_setHeat(heat);
}
