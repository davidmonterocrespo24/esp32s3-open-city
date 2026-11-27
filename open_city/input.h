/*
  ═══════════════════════════════════════════════════════════════
  PLAYER INPUT (one snapshot per frame; edges are derived by the
  game from consecutive snapshots)

  | Control  | XIAO handheld          | PC emulator          | On foot (stage 1) |
  |----------|------------------------|----------------------|-------------------|
  | Stick    | analog stick           | arrow keys           | walk / turn       |
  | A        | D5                     | Space or Left Shift  | sprint            |
  | B        | D7                     | X                    | (shoot, later)    |
  | TRIANGLE | ladder W3              | E                    | (car in/out)      |
  | L1       | ladder W4              | Q                    | (aim / handbrake) |
  | START    | ladder W5              | Enter                | pause             |
  | SELECT   | ladder W6              | Tab                  |                   |
  | CROSS    | ladder W2              | C                    | menus: confirm    |
  | CIRCLE   | ladder W1              | Esc / Backspace      | menus: back       |

  The ladder reads only one button at a time, so held or combined
  actions belong on the stick, A and B.
  ═══════════════════════════════════════════════════════════════
*/

#ifndef INPUT_H
#define INPUT_H

struct InputState {
  float stickX;    // -1 left .. +1 right
  float stickY;    // -1 up (forward) .. +1 down (back)
  bool  a, b;
  bool  triangle, l1, start, select, cross, circle;
  bool  any;       // any control touched
};

void input_init();
InputState input_read();

#endif // INPUT_H
