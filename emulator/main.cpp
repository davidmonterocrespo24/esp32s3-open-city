// Raylib frontend: runs the game's setup()/loop() and shows the RGB565
// framebuffer it presents, scaled x3. The game draws into exactly the same
// software framebuffer as on the ESP32, so what you see here is pixel-exact.
//
// Keys (handheld control in brackets):
//   arrows        stick           Space / Left Shift  A (sprint)
//   X             B               E                   TRIANGLE
//   Q             L1              Enter               START (pause)
//   Tab           SELECT          C                   CROSS
//   Esc / Backsp. CIRCLE          F12                 screenshot
// Close the window to quit.

#include <string>
#include "raylib.h"
#include "Arduino.h"
#include "host_io.h"

extern void setup();
extern void loop();

int main(int argc, char** argv) {
  // Save data next to the binary
  if (argc > 0 && argv[0]) {
    std::string p = argv[0];
    size_t s = p.find_last_of("/\\");
    g_emuSavePath = (s == std::string::npos ? std::string() : p.substr(0, s + 1)) + "open_city_save.bin";
  }

  const int SCALE = 3;
  InitWindow(SCR_W * SCALE, SCR_H * SCALE, "ESP32-S3 Open City - emulator");
  SetExitKey(KEY_NULL);
  SetTargetFPS(60);

  Image img;
  img.data = g_hostFrame;
  img.width = SCR_W;
  img.height = SCR_H;
  img.mipmaps = 1;
  img.format = PIXELFORMAT_UNCOMPRESSED_R5G6B5;
  Texture2D tex = LoadTextureFromImage(img);
  SetTextureFilter(tex, TEXTURE_FILTER_POINT);

  setup();

  while (!WindowShouldClose()) {
    InputState in = {};
    if (IsKeyDown(KEY_LEFT))  in.stickX -= 1.0f;
    if (IsKeyDown(KEY_RIGHT)) in.stickX += 1.0f;
    if (IsKeyDown(KEY_UP))    in.stickY -= 1.0f;
    if (IsKeyDown(KEY_DOWN))  in.stickY += 1.0f;
    in.a = IsKeyDown(KEY_SPACE) || IsKeyDown(KEY_LEFT_SHIFT);
    in.b = IsKeyDown(KEY_X);
    in.triangle = IsKeyDown(KEY_E);
    in.l1 = IsKeyDown(KEY_Q);
    in.start = IsKeyDown(KEY_ENTER) || IsKeyDown(KEY_KP_ENTER);
    in.select = IsKeyDown(KEY_TAB);
    in.cross = IsKeyDown(KEY_C);
    in.circle = IsKeyDown(KEY_ESCAPE) || IsKeyDown(KEY_BACKSPACE);
    in.any = in.stickX != 0 || in.stickY != 0 || in.a || in.b || in.triangle || in.l1 ||
             in.start || in.select || in.cross || in.circle;
    g_hostInput = in;

    loop();

    if (g_hostFrameNew) {
      UpdateTexture(tex, g_hostFrame);
      g_hostFrameNew = false;
    }
    BeginDrawing();
    ClearBackground(BLACK);
    DrawTextureEx(tex, Vector2{ 0, 0 }, 0.0f, (float)SCALE, WHITE);
    EndDrawing();

    if (IsKeyPressed(KEY_F12)) TakeScreenshot("screenshot.png");
  }

  UnloadTexture(tex);
  CloseWindow();
  return 0;
}
