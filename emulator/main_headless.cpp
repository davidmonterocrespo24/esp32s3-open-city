// Headless frontend: runs the game on a virtual 30 Hz clock and writes
// selected frames as PPM images. No window, no Raylib — builds anywhere with
// a C++17 compiler (used to check rendering without hardware).
//
//   open_city_headless <outdir> <frames> [options] [frame numbers to save...]
//
//   --in A:B:SPEC   input from frame A to B; SPEC = comma list of
//                   L,R,U,D,x=V,y=V,a,b,tri,l1,start,select,cross,circle
//   --place X:Y:H   put the player at (X, Y) metres, heading H degrees,
//                   before frame 0 (camera snapped behind)
//   --every N       save every Nth frame
//   --heat H        start with wanted heat H (1.5 = one star, 6 two, 12 three)
//   --title         stay on the title screen (default: straight into play)
//   --hour H        time of day (0..24) at the start
//   --police X:Y:H  a crewed police car at (X, Y), heading H degrees (screenshots)
//   --peds          print where everyone on foot is at the start
//   --map           also write city_map.ppm: one pixel per cell, buildings
//                   shaded by height, the player's start in red
//   --trails        write trails.ppm: the map at 4 px per cell with the path
//                   of every car over the run (one colour per car, parked
//                   cars white), and print traffic speed / stuck counts
//   --export-city F write the city to file F (copy it to sd/opencity/city.bin
//                   for the emulator, or /opencity/city.bin on the microSD card)
//
// Frames are written as frame_NNNN.ppm. The run ends with the player's
// position and the average host time per frame. Everything is seeded, so
// runs are reproducible.

#include <chrono>
#include <set>
#include <string>
#include <vector>
#include "Arduino.h"
#include "host_io.h"
#include "game.h"
#include "player.h"
#include "city.h"
#include "vehicles.h"
#include "peds.h"

extern void setup();
extern void loop();

// ---- --trails: car paths over the map, 4 px per cell ----
static const int TRAIL_S = 4;
static std::vector<unsigned char> sTrails;

static void trailsInit() {
  const int W = MAP_W * TRAIL_S;
  sTrails.assign((size_t)W * W * 3, 0);
  for (int y = 0; y < W; y++)
    for (int x = 0; x < W; x++) {
      uint8_t c = city_cell(x / TRAIL_S, y / TRAIL_S);
      unsigned char v = CELL_STOREYS(c) ? 40 : (CELL_KIND(c) <= G_CROSS_Y ? 90 : 60);
      unsigned char* p = &sTrails[((size_t)y * W + x) * 3];
      p[0] = p[1] = p[2] = v;
    }
}

static void trailsPlot() {
  const int W = MAP_W * TRAIL_S;
  for (int i = 0; i < numVehicles; i++) {
    const Vehicle& v = vehicles[i];
    if (v.role == VR_NONE) continue;
    int x = (int)(v.x / CELL_M * TRAIL_S), y = (int)(v.y / CELL_M * TRAIL_S);
    if (x < 0 || y < 0 || x >= W || y >= W) continue;
    unsigned char* p = &sTrails[((size_t)y * W + x) * 3];
    if (v.role == VR_PARKED) { p[0] = p[1] = p[2] = 255; continue; }
    if (v.role == VR_PLAYER) { p[0] = 255; p[1] = 0; p[2] = 0; continue; }
    uint32_t h = (uint32_t)i * 2654435761u;
    p[0] = (unsigned char)(80 + (h >> 8) % 176);
    p[1] = (unsigned char)(80 + (h >> 16) % 176);
    p[2] = (unsigned char)(80 + (h >> 24) % 176);
  }
}

static void trailsWrite(const std::string& path) {
  const int W = MAP_W * TRAIL_S;
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return;
  fprintf(f, "P6\n%d %d\n255\n", W, W);
  fwrite(sTrails.data(), 1, sTrails.size(), f);
  fclose(f);
}

struct InSpec {
  int a = 0, b = 0;
  bool hasX = false, hasY = false;
  float x = 0, y = 0;
  bool btnA = false, btnB = false, tri = false, l1 = false, start = false, select = false,
       cross = false, circle = false;
};

static void writePPM(const std::string& path) {
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) { fprintf(stderr, "cannot write %s\n", path.c_str()); return; }
  fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
  for (int i = 0; i < SCR_W * SCR_H; i++) {
    uint16_t c = g_hostFrame[i];
    unsigned char px[3] = {
      (unsigned char)(((c >> 11) & 31) * 255 / 31),
      (unsigned char)(((c >> 5) & 63) * 255 / 63),
      (unsigned char)((c & 31) * 255 / 31) };
    fwrite(px, 1, 3, f);
  }
  fclose(f);
}

static void writeMap(const std::string& path) {
  static const unsigned char kGround[NUM_GROUND][3] = {
    { 70, 70, 75 }, { 90, 90, 80 }, { 90, 90, 80 }, { 200, 200, 200 }, { 200, 200, 200 },
    { 165, 160, 150 }, { 70, 130, 50 }, { 200, 185, 150 }, { 180, 160, 120 }, { 34, 70, 104 } };
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) { fprintf(stderr, "cannot write %s\n", path.c_str()); return; }
  fprintf(f, "P6\n%d %d\n255\n", MAP_W, MAP_H);
  const int pcx = (int)(player.x / CELL_M), pcy = (int)(player.y / CELL_M);
  for (int cy = 0; cy < MAP_H; cy++)
    for (int cx = 0; cx < MAP_W; cx++) {
      uint8_t c = city_cell(cx, cy);
      unsigned char px[3];
      if (abs(cx - pcx) <= 1 && abs(cy - pcy) <= 1) { px[0] = 255; px[1] = 0; px[2] = 0; }
      else if (CELL_STOREYS(c)) {
        unsigned char v = (unsigned char)(250 - CELL_STOREYS(c) * 14);
        px[0] = v; px[1] = v; px[2] = (unsigned char)(v + 5 > 255 ? 255 : v + 5);
      } else {
        const unsigned char* g = kGround[CELL_KIND(c) % NUM_GROUND];
        px[0] = g[0]; px[1] = g[1]; px[2] = g[2];
      }
      fwrite(px, 1, 3, f);
    }
  fclose(f);
}

static bool parseSpec(const char* arg, InSpec& s) {
  char spec[256];
  if (sscanf(arg, "%d:%d:%255s", &s.a, &s.b, spec) != 3) return false;
  std::string all = spec;
  size_t p = 0;
  while (p <= all.size()) {
    size_t q = all.find(',', p);
    std::string t = all.substr(p, q == std::string::npos ? std::string::npos : q - p);
    if (t == "L") { s.hasX = true; s.x = -1; }
    else if (t == "R") { s.hasX = true; s.x = 1; }
    else if (t == "U") { s.hasY = true; s.y = -1; }
    else if (t == "D") { s.hasY = true; s.y = 1; }
    else if (t.rfind("x=", 0) == 0) { s.hasX = true; s.x = (float)atof(t.c_str() + 2); }
    else if (t.rfind("y=", 0) == 0) { s.hasY = true; s.y = (float)atof(t.c_str() + 2); }
    else if (t == "a") s.btnA = true;
    else if (t == "b") s.btnB = true;
    else if (t == "tri") s.tri = true;
    else if (t == "l1") s.l1 = true;
    else if (t == "start") s.start = true;
    else if (t == "select") s.select = true;
    else if (t == "cross") s.cross = true;
    else if (t == "circle") s.circle = true;
    else if (!t.empty()) { fprintf(stderr, "unknown input %s\n", t.c_str()); return false; }
    if (q == std::string::npos) break;
    p = q + 1;
  }
  return true;
}

int main(int argc, char** argv) {
  g_emuVirtualClock = true;
  g_emuSaveEnabled = false;
  std::string out = argc > 1 ? argv[1] : ".";
  int frames = argc > 2 ? atoi(argv[2]) : 90;
  int everyN = 0;
  bool place = false, map = false, trails = false, peds = false, title = false;
  std::string exportCity;
  float hour = -1.0f;
  std::vector<std::string> policeAt;
  float heat = -1.0f;
  float px = 0, py = 0, ph = 0;
  std::vector<InSpec> inputs;
  std::set<int> shots;
  for (int i = 3; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--every" && i + 1 < argc) everyN = atoi(argv[++i]);
    else if (a == "--map") map = true;
    else if (a == "--trails") trails = true;
    else if (a == "--title") title = true;
    else if (a == "--hour" && i + 1 < argc) hour = (float)atof(argv[++i]);
    else if (a == "--police" && i + 1 < argc) policeAt.push_back(argv[++i]);
    else if (a == "--export-city" && i + 1 < argc) exportCity = argv[++i];
    else if (a == "--peds") peds = true;
    else if (a == "--heat" && i + 1 < argc) heat = (float)atof(argv[++i]);
    else if (a == "--place" && i + 1 < argc) {
      place = sscanf(argv[++i], "%f:%f:%f", &px, &py, &ph) == 3;
      if (!place) fprintf(stderr, "bad --place\n");
    } else if (a == "--in" && i + 1 < argc) {
      InSpec s;
      if (parseSpec(argv[++i], s)) inputs.push_back(s);
    } else if (!a.empty() && a[0] != '-') {
      shots.insert(atoi(a.c_str()));
    } else {
      fprintf(stderr, "unknown option %s\n", a.c_str());
    }
  }

  setup();
  if (!title) game_debugStartPlay();
  if (hour >= 0.0f) game_debugSetHour(hour);
  for (auto& p : policeAt) {
    float x, y, h;
    if (sscanf(p.c_str(), "%f:%f:%f", &x, &y, &h) == 3) game_debugPolice(x, y, h * 3.14159265f / 180.0f);
  }
  if (!exportCity.empty()) {
    std::vector<uint8_t> buf(CITY_FILE_SIZE);
    const size_t n = city_export(buf.data(), buf.size());
    FILE* f = fopen(exportCity.c_str(), "wb");
    if (f && n) {
      fwrite(buf.data(), 1, n, f);
      printf("city written to %s (%u B)\n", exportCity.c_str(), (unsigned)n);
    }
    if (f) fclose(f);
  }
  if (place) game_debugPlacePlayer(px, py, ph * 3.14159265f / 180.0f);
  if (map) writeMap(out + "/city_map.ppm");
  if (heat >= 0.0f) game_debugSetHeat(heat);
  if (peds) {
    for (int i = 0; i < MAX_PEDS; i++)
      if (::peds[i].role != PR_NONE)
        printf("ped %d role %d state %d at %.1f %.1f heading %.0f\n", i, ::peds[i].role, ::peds[i].state,
               ::peds[i].x, ::peds[i].y, ::peds[i].heading * 57.29578f);
    for (int i = 0; i < numVehicles; i++)
      if (vehicles[i].role == VR_TRAFFIC)
        printf("car %d at %.1f %.1f heading %.0f speed %.1f\n", i, vehicles[i].x, vehicles[i].y,
               vehicles[i].heading * 57.29578f, vehicles[i].speed);
  }
  if (trails) trailsInit();

  const unsigned long stepMs = 33;
  double busy = 0;
  int timed = 0;
  double speedSum = 0;
  int speedN = 0;
  for (int f = 0; f <= frames; f++) {
    InputState in = {};
    for (auto& s : inputs) {
      if (f < s.a || f > s.b) continue;
      if (s.hasX) in.stickX = s.x;
      if (s.hasY) in.stickY = s.y;
      in.a |= s.btnA; in.b |= s.btnB; in.triangle |= s.tri; in.l1 |= s.l1;
      in.start |= s.start; in.select |= s.select; in.cross |= s.cross; in.circle |= s.circle;
    }
    in.any = in.stickX != 0 || in.stickY != 0 || in.a || in.b || in.triangle || in.l1 ||
             in.start || in.select || in.cross || in.circle;
    g_hostInput = in;
    g_emuNowMs += stepMs;
    auto t0 = std::chrono::steady_clock::now();
    loop();
    auto t1 = std::chrono::steady_clock::now();
    if (f > 5) { busy += std::chrono::duration<double, std::milli>(t1 - t0).count(); timed++; }
    if (trails) {
      trailsPlot();
      for (int i = 0; i < numVehicles; i++)
        if (vehicles[i].role == VR_TRAFFIC) { speedSum += fabsf(vehicles[i].speed); speedN++; }
    }
    if (shots.count(f) || (everyN > 0 && f % everyN == 0)) {
      char name[64];
      snprintf(name, sizeof(name), "/frame_%04d.ppm", f);
      writePPM(out + name);
    }
  }
  if (trails) {
    trailsWrite(out + "/trails.ppm");
    int stuck = 0;
    for (int i = 0; i < numVehicles; i++) {
      const Vehicle& v = vehicles[i];
      if (v.role != VR_TRAFFIC || v.stuckTime <= 5.0f) continue;
      stuck++;
      printf("  stuck car %d at %.1f %.1f heading %.0f, lane axis %d dir %d road %d, turn %d, stopped %.1f s\n",
             i, v.x, v.y, v.heading * 57.29578f, v.lane.axis, v.lane.dir, v.lane.road, v.turnPending,
             v.stuckTime);
    }
    printf("traffic: mean speed %.1f m/s, %d cars stopped for more than 5 s\n",
           speedN ? speedSum / speedN : 0.0, stuck);
  }
  printf("player x %.2f y %.2f heading %.1f deg, mode %d, car in reach %d\n", player.x, player.y,
         player.heading * 57.29578f, player.mode, player.nearCar);
  for (int i = 0; i < numVehicles; i++) {
    const Vehicle& v = vehicles[i];
    const float dx = v.x - player.x, dy = v.y - player.y;
    if (v.role != VR_NONE && dx * dx + dy * dy < 100.0f)
      printf("  car %d role %d at %.1f %.1f speed %.1f, %.1f m away\n", i, v.role, v.x, v.y, v.speed,
             sqrtf(dx * dx + dy * dy));
  }
  printf("frames %d, avg host loop %.3f ms\n", frames, timed ? busy / timed : 0.0);
  return 0;
}
