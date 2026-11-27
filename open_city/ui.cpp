/*
  ═══════════════════════════════════════════════════════════════
  HUD, MINIMAP AND MENUS (see ui.h)
  The bitmap font has ASCII 32..95 only: every string is upper case.
  ═══════════════════════════════════════════════════════════════
*/

#include <stdio.h>
#include "ui.h"
#include "gfx.h"
#include "colors.h"
#include "mathutil.h"
#include "city.h"
#include "player.h"
#include "vehicles.h"
#include "peds.h"
#include "combat.h"
#include "police.h"
#include "lighting.h"

static uint16_t sGroundCol[NUM_GROUND];
static uint16_t sBuildCol[16];

void ui_init() {
  sGroundCol[G_ROAD] = rgb(62, 62, 68);
  sGroundCol[G_LINE_X] = sGroundCol[G_LINE_Y] = rgb(62, 62, 68);
  sGroundCol[G_CROSS_X] = sGroundCol[G_CROSS_Y] = rgb(92, 92, 98);
  sGroundCol[G_SIDEWALK] = rgb(138, 134, 124);
  sGroundCol[G_GRASS] = rgb(62, 116, 50);
  sGroundCol[G_PLAZA] = rgb(168, 154, 120);
  sGroundCol[G_PATH] = rgb(148, 130, 96);
  sGroundCol[G_WATER] = rgb(34, 70, 104);
  for (int s = 0; s < 16; s++)                       // taller is lighter
    sBuildCol[s] = blend565(rgb(92, 100, 124), rgb(30, 34, 46), (uint32_t)(s * 32 / 15));
}

static inline uint16_t cellColour(uint8_t c) {
  return CELL_STOREYS(c) ? sBuildCol[CELL_STOREYS(c)] : sGroundCol[CELL_KIND(c) % NUM_GROUND];
}

// A filled arrow at (cx, cy) pointing at angle a (0 = up, + = clockwise)
static void arrow(float cx, float cy, float a, float size, uint16_t col, uint16_t edge) {
  const float c = cosf(a), s = sinf(a);
  const float pts[3][2] = { { 0.0f, -1.2f }, { -0.8f, 0.9f }, { 0.8f, 0.9f } };
  float xy[6];
  for (int i = 0; i < 3; i++) {
    xy[2 * i] = cx + (pts[i][0] * c - pts[i][1] * s) * size;
    xy[2 * i + 1] = cy + (pts[i][0] * s + pts[i][1] * c) * size;
  }
  gfx_fillTri(xy[0] - 1, xy[1], xy[2] - 1, xy[3], xy[4] - 1, xy[5], edge);
  gfx_fillTri(xy[0] + 1, xy[1], xy[2] + 1, xy[3], xy[4] + 1, xy[5], edge);
  gfx_fillTri(xy[0], xy[1], xy[2], xy[3], xy[4], xy[5], col);
}

// ═══════════════════════════════════════════════════════════════
//  RADAR
// ═══════════════════════════════════════════════════════════════
static const int MM = 68, MM_X = 6, MM_Y = SCR_H - MM - 6;
static const float MM_MPP = 2.2f;                    // metres per radar pixel

// A blip at world (x, y): clamped to the radar's edge when outside
static void blip(const Camera& cam, float x, float y, uint16_t col, int size) {
  const float dx = x - player.x, dy = y - player.y;
  float bu = (dx * cam.rightX + dy * cam.rightY) / MM_MPP;
  float bv = -(dx * cam.dirX + dy * cam.dirY) / MM_MPP;
  const float lim = MM * 0.5f - 2.0f;
  const float m = fmaxF(fabsf(bu), fabsf(bv));
  if (m > lim) { bu *= lim / m; bv *= lim / m; }
  const int cx = MM_X + MM / 2 + (int)bu, cy = MM_Y + MM / 2 + (int)bv;
  gfx_fillRect(cx - size / 2 - 1, cy - size / 2 - 1, size + 2, size + 2, COL_BLACK);
  gfx_fillRect(cx - size / 2, cy - size / 2, size, size, col);
}

static void drawRadar(const Camera& cam, unsigned long nowMs) {
  const float fx = cam.dirX, fy = cam.dirY, rx = cam.rightX, ry = cam.rightY;
  const float half = MM * 0.5f;
  const float sx = rx * MM_MPP, sy = ry * MM_MPP;
  for (int v = 0; v < MM; v++) {
    const float ahead = (half - v - 0.5f) * MM_MPP, side = (-half + 0.5f) * MM_MPP;
    float wx = player.x + fx * ahead + rx * side, wy = player.y + fy * ahead + ry * side;
    uint16_t* row = gfx_fb + (MM_Y + v) * SCR_W + MM_X;
    for (int u = 0; u < MM; u++, wx += sx, wy += sy)
      row[u] = cellColour(city_cell((int)floorf(wx * (1.0f / CELL_M)), (int)floorf(wy * (1.0f / CELL_M))));
  }
  gfx_rect(MM_X - 2, MM_Y - 2, MM + 4, MM + 4, COL_BLACK);
  gfx_rect(MM_X - 1, MM_Y - 1, MM + 2, MM + 2, rgb(200, 200, 190));

  // North on the rim
  {
    float nu = -ry, nv = fy;                         // screen direction of world north
    const float m = fmaxF(fabsf(nu), fabsf(nv));
    nu /= m; nv /= m;
    const int cx = MM_X + MM / 2 + (int)(nu * (half - 5.0f)), cy = MM_Y + MM / 2 + (int)(nv * (half - 5.0f));
    gfx_textShadow(cx - 2, cy - 3, "N", COL_WHITE, 1, COL_BLACK);
  }

  // Police: flashing red / blue; officers on foot: blue dots
  const bool flash = (nowMs / 250) & 1;
  for (int i = 0; i < numVehicles; i++)
    if (vehicles[i].role == VR_POLICE) blip(cam, vehicles[i].x, vehicles[i].y, flash ? rgb(255, 40, 30) : rgb(40, 90, 255), 4);
  for (int i = 0; i < MAX_PEDS; i++)
    if (peds[i].role == PR_COP && peds_alive(peds[i])) blip(cam, peds[i].x, peds[i].y, rgb(70, 110, 255), 2);

  arrow(MM_X + half, MM_Y + half, player.heading - cam.yaw, 4.0f, COL_WHITE, COL_BLACK);
}

// ═══════════════════════════════════════════════════════════════
//  HUD
// ═══════════════════════════════════════════════════════════════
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

void ui_drawHUD(const Camera& cam, const HudStats& st, unsigned long nowMs) {
  char buf[48];
  snprintf(buf, sizeof(buf), "%2d FPS %4.1fMS LCD %2d", (int)(st.fps + 0.5f), st.frameMs, (int)(st.lcdFps + 0.5f));
  gfx_textCentered(SCR_CX, 3, buf, rgb(160, 255, 170), 1, COL_BLACK);

  // Health: a bar beside a red cross
  gfx_fillRect(6, 9, 9, 3, rgb(220, 40, 40));
  gfx_fillRect(9, 6, 3, 9, rgb(220, 40, 40));
  gfx_fillRect(19, 7, 62, 7, COL_BLACK);
  gfx_fillRect(20, 8, (int)(60 * playerHealth / 100.0f), 5, rgb(220, 40, 40));

  // Wanted stars (they blink while the police has lost sight of the player)
  const int stars = police_stars();
  for (int i = 0; i < 3; i++) {
    const float cx = SCR_W - 12.0f - i * 17.0f;
    drawStar(cx + 1, 12, 7.5f, COL_BLACK);
    drawStar(cx, 11, 7.0f, i < stars ? rgb(255, 214, 60) : rgb(70, 70, 76));
  }

  // The clock
  const int mins = (int)(lighting.hour * 60.0f);
  snprintf(buf, sizeof(buf), "%02d:%02d", mins / 60, mins % 60);
  gfx_textShadow(SCR_W - gfx_textWidth(buf, 1) - 6, 22, buf, COL_WHITE, 1, COL_BLACK);

  // The pistol's target while aiming: a red marker over its head
  const int t = combat_target();
  if (t >= 0 && combat_playerAiming()) {
    float sx, sy, d;
    if (camera_project(cam, peds[t].x, peds[t].y, 2.1f, sx, sy, d))
      gfx_fillTri(sx - 4, sy - 6, sx + 4, sy - 6, sx, sy, rgb(255, 50, 40));
  }

  drawRadar(cam, nowMs);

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
}

// ═══════════════════════════════════════════════════════════════
//  SCREENS
// ═══════════════════════════════════════════════════════════════
static void dim(int alpha32) {
  gfx_fillRectMode(0, 0, SCR_W, SCR_H, COL_BLACK, GFX_BLEND, alpha32);
}

static void panel(int x, int y, int w, int h) {
  gfx_fillRectMode(x, y, w, h, rgb(8, 12, 28), GFX_BLEND, 26);
  gfx_rect(x, y, w, h, rgb(255, 214, 60));
}

void ui_drawTitle(unsigned long nowMs) {
  gfx_fillRectMode(0, 0, SCR_W, 74, COL_BLACK, GFX_BLEND, 18);
  gfx_fillRectMode(0, SCR_H - 58, SCR_W, 58, COL_BLACK, GFX_BLEND, 18);
  gfx_textCentered(SCR_CX, 16, "OPEN CITY", rgb(255, 214, 60), 5, rgb(110, 30, 10));
  gfx_textCentered(SCR_CX, 56, "AN ESP32-S3 HANDHELD GAME", rgb(220, 220, 220), 1, COL_BLACK);
  if ((nowMs / 500) & 1) gfx_textCentered(SCR_CX, SCR_H - 46, "PRESS START", COL_WHITE, 2, COL_BLACK);
  gfx_textCentered(SCR_CX, SCR_H - 20, "STICK MOVE   A RUN / GAS   B SHOOT / BRAKE", rgb(190, 190, 190), 1, COL_BLACK);
  gfx_textCentered(SCR_CX, SCR_H - 10, "TRIANGLE CAR   L1 AIM   SELECT MAP", rgb(190, 190, 190), 1, COL_BLACK);
}

void ui_drawPause(int selected) {
  static const char* const kItems[PI_COUNT] = { "RESUME", "CITY MAP", "CONTROLS", "RESTART" };
  dim(14);
  const int w = 180, h = 140, x = (SCR_W - w) / 2, y = (SCR_H - h) / 2;
  panel(x, y, w, h);
  gfx_textCentered(SCR_CX, y + 10, "PAUSED", rgb(255, 214, 60), 2, COL_BLACK);
  for (int i = 0; i < PI_COUNT; i++) {
    const int iy = y + 38 + i * 22;
    const bool sel = i == selected;
    if (sel) gfx_fillRectMode(x + 12, iy - 4, w - 24, 20, rgb(255, 214, 60), GFX_BLEND, 10);
    gfx_textCentered(SCR_CX, iy, kItems[i], sel ? COL_WHITE : rgb(170, 170, 170), 2, COL_BLACK);
  }
  gfx_textCentered(SCR_CX, y + h - 12, "CROSS: OK   CIRCLE: BACK", rgb(170, 170, 170), 1, COL_BLACK);
}

void ui_drawControls() {
  static const char* const kLines[][2] = {
    { "STICK", "WALK, TURN / STEER" },
    { "A", "SPRINT / ACCELERATE" },
    { "B", "SHOOT / BRAKE, REVERSE" },
    { "TRIANGLE", "GET IN, TAKE A CAR / GET OUT" },
    { "L1", "LOCK ON / HANDBRAKE" },
    { "START", "PAUSE" },
    { "SELECT", "CITY MAP" },
  };
  dim(16);
  const int w = 290, h = 196, x = (SCR_W - w) / 2, y = (SCR_H - h) / 2;
  panel(x, y, w, h);
  gfx_textCentered(SCR_CX, y + 8, "CONTROLS", rgb(255, 214, 60), 2, COL_BLACK);
  for (int i = 0; i < 7; i++) {
    const int ly = y + 34 + i * 16;
    gfx_textShadow(x + 12, ly, kLines[i][0], rgb(255, 214, 60), 1, COL_BLACK);
    gfx_textShadow(x + 78, ly, kLines[i][1], COL_WHITE, 1, COL_BLACK);
  }
  gfx_textShadow(x + 12, y + h - 38, "PC: ARROWS, SPACE = A, X = B, E = TRIANGLE,", rgb(170, 170, 170), 1, COL_BLACK);
  gfx_textShadow(x + 12, y + h - 28, "Q = L1, ENTER = START, TAB = SELECT", rgb(170, 170, 170), 1, COL_BLACK);
  gfx_textCentered(SCR_CX, y + h - 12, "CIRCLE: BACK", rgb(170, 170, 170), 1, COL_BLACK);
}

void ui_drawMap(unsigned long nowMs) {
  dim(18);
  const int S = 216, X0 = (SCR_W - S) / 2, Y0 = 16;
  const float k = (float)MAP_W / S;                  // cells per pixel
  for (int v = 0; v < S; v++) {
    uint16_t* row = gfx_fb + (Y0 + v) * SCR_W + X0;
    const int cy = (int)((v + 0.5f) * k);
    for (int u = 0; u < S; u++) row[u] = cellColour(city_cell((int)((u + 0.5f) * k), cy));
  }
  gfx_rect(X0 - 1, Y0 - 1, S + 2, S + 2, rgb(255, 214, 60));
  gfx_textCentered(SCR_CX, 4, "CITY MAP", rgb(255, 214, 60), 1, COL_BLACK);

  const float ppm = 1.0f / (k * CELL_M);             // pixels per metre
  const bool flash = (nowMs / 250) & 1;
  for (int i = 0; i < numVehicles; i++) {
    const Vehicle& c = vehicles[i];
    if (c.role != VR_POLICE) continue;
    const int bx = X0 + (int)(c.x * ppm), by = Y0 + (int)(c.y * ppm);
    gfx_fillRect(bx - 2, by - 2, 5, 5, COL_BLACK);
    gfx_fillRect(bx - 1, by - 1, 3, 3, flash ? rgb(255, 40, 30) : rgb(40, 90, 255));
  }
  // North up: an arrow heading east points right
  arrow(X0 + player.x * ppm, Y0 + player.y * ppm, player.heading + 1.5707963f, 4.0f,
        (nowMs / 300) & 1 ? COL_WHITE : rgb(255, 214, 60), COL_BLACK);
  gfx_textCentered(SCR_CX, SCR_H - 10, "SELECT / CIRCLE: BACK", rgb(200, 200, 200), 1, COL_BLACK);
}
