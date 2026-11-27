/*
  ═══════════════════════════════════════════════════════════════
  PEOPLE (see render_person.h)
  A frame is chosen from the pose (death by how far the body has fallen,
  walk and run by the stride phase, idle by time) and the direction from
  where the person faces against the line of sight. Its columns are
  scaled to the screen and drawn where no building face is nearer.
  The death clip falls backwards, so a dying person is turned to face
  where the blow came from: the body lands along `heading`.
  ═══════════════════════════════════════════════════════════════
*/

#include <Arduino.h>       // PROGMEM for the sprite header
#include "render_person.h"
#include "gfx.h"
#include "colors.h"
#include "mathutil.h"
#include "textures.h"
#include "lighting.h"
#include "person_sprites.h"

// The baked shades, 0 (dark side) .. PS_SHADES-1 (lit)
static const float kShade[PS_SHADES] = { 0.40f, 0.55f, 0.69f, 0.83f, 0.97f, 1.10f };

static void pickFrame(const PersonPose& pose, int& anim, int& frame) {
  if (pose.fall > 0.02f) anim = PA_DEATH;
  else if (pose.pull >= 0.0f) anim = PA_PULL;
  else if (pose.aim) anim = PA_AIM;
  else if (pose.stride < 0.12f) anim = PA_IDLE;
  else anim = pose.stride > 1.1f ? PA_RUN : PA_WALK;
  const int n = ps_animFrames[anim];
  float t;
  switch (anim) {
    case PA_DEATH: t = pose.fall; break;
    case PA_PULL:  t = pose.pull; break;
    case PA_IDLE:  t = fmodf(pose.time * 0.4f, 1.0f); break;
    case PA_AIM:   t = 0.0f; break;
    default:       t = pose.phase * (1.0f / TWO_PI_F); break;
  }
  frame = iclamp((int)(t * n), 0, n - 1);
}

// A ground ellipse (centre, radii in metres along forward f and right r)
static bool groundEllipse(const Camera& c, float x, float y, float fx, float fy, float lf, float lr, float* xy) {
  const float rx = -fy, ry = fx;
  for (int i = 0; i < 8; i++) {
    const float a = i * (TWO_PI_F / 8.0f), cf = cosf(a) * lf, cr = sinf(a) * lr;
    float d;
    if (!camera_project(c, x + fx * cf + rx * cr, y + fy * cf + ry * cr, 0.0f, xy[2 * i], xy[2 * i + 1], d)) return false;
  }
  return true;
}

void person_draw(const Camera& c, float x, float y, float heading, const PersonPose& pose,
                 const PersonLook& look) {
  float sx, sy, depth;
  if (!camera_project(c, x, y, 0.0f, sx, sy, depth) || depth < 0.4f) return;

  int anim, frame;
  pickFrame(pose, anim, frame);
  const float facing = heading + (anim == PA_DEATH && PS_DEATH_CHEST_F < 0.0f ? (float)PI : 0.0f);
  // direction against the line of sight: 0 = seen from behind, k = turned k x 45 deg right
  const float bearing = atan2f(y - c.y, x - c.x);
  const int dir = ((int)floorf(angleDelta(bearing, facing) * (4.0f / (float)PI) + 0.5f) % PS_DIRS + PS_DIRS) % PS_DIRS;
  const PsFrame& fr = ps_frames[(ps_animFirst[anim] + frame) * PS_DIRS + dir];

  const float s = c.focal / depth / PS_PPM;                // screen pixels per sprite pixel
  const float left = sx + (fr.x - PS_FOOT_X) * s, top = sy + (fr.y - PS_FOOT_Y) * s;
  const int x0 = imax((int)ceilf(left - 0.5f), 0), x1 = imin((int)ceilf(left + fr.w * s - 0.5f), SCR_W);
  const int y0 = imax((int)ceilf(top - 0.5f), 0), y1 = imin((int)ceilf(top + fr.h * s - 0.5f), SCR_H);
  const float iz = 1.0f / depth;

  const float fogT = clampF((depth - FOG_START_M) / (FOG_END_M - FOG_START_M), 0.0f, 1.0f);
  const uint32_t fogA = (uint32_t)(fogT * 32.0f);

  // Shadow at the feet (under the chest once fallen), blood under the chest
  const float hx = cosf(heading), hy = sinf(heading);
  const float chest = fabsf(PS_DEATH_CHEST_F) * pose.fall;
  const float cx = x + hx * chest, cy = y + hy * chest;
  float shadow[16], pool[16];
  const bool shadowOk = groundEllipse(c, cx, cy, hx, hy, 0.34f + pose.fall * 0.6f, 0.30f, shadow);
  const bool poolOk = pose.blood > 0.02f &&
                      groundEllipse(c, cx, cy, hx, hy, 0.15f + 0.45f * pose.blood, (0.15f + 0.45f * pose.blood) * 0.8f, pool);

  // The columns in front of the buildings, over the sprite and its shadow
  float gx0 = left, gx1 = left + fr.w * s;
  if (shadowOk)
    for (int i = 0; i < 8; i++) { gx0 = fminF(gx0, shadow[2 * i]); gx1 = fmaxF(gx1, shadow[2 * i]); }
  const int ra = imax((int)gx0, 0), rb = imin((int)gx1, SCR_W - 1);
  int runs[3][2], nRuns = 0;
  for (int px = ra; px <= rb && nRuns < 3;) {
    while (px <= rb && renderColIZ[px] > iz) px++;
    if (px > rb) break;
    const int start = px;
    while (px <= rb && renderColIZ[px] <= iz) px++;
    runs[nRuns][0] = start;
    runs[nRuns][1] = px;
    nRuns++;
  }
  if (nRuns == 0) return;
  for (int r = 0; r < nRuns; r++) {
    gfx_setClip(runs[r][0], 0, runs[r][1], SCR_H);
    if (shadowOk) gfx_fillPoly(shadow, 8, COL_BLACK, GFX_BLEND, (int)(11 * (1.0f - fogT)));
    if (poolOk) gfx_fillPoly(pool, 8, rgb(110, 8, 10), GFX_BLEND, (int)(24 * (1.0f - fogT)));
  }
  gfx_resetClip();
  if (x0 >= x1 || y0 >= y1) return;

  // This person's colours, lit and fogged
  uint16_t pal[1 + PS_REGIONS * PS_SHADES];
  const uint16_t base[PS_REGIONS] = { look.skin, look.hair, look.shirt, look.sleeve, look.pants, look.shoes };
  for (int rg = 0; rg < PS_REGIONS; rg++)
    for (int sh = 0; sh < PS_SHADES; sh++)
      pal[1 + rg * PS_SHADES + sh] = blend565(fogColor, lighting_shade(base[rg], kShade[sh]), fogA);

  // The sprite, column by column
  const float inv = 1.0f / s;
  const int32_t dv = (int32_t)(inv * 65536.0f);
  const int32_t v0 = (int32_t)((y0 + 0.5f - top) * inv * 65536.0f);
  const uint8_t* const px0 = ps_pixels + fr.offset;
  for (int px = x0; px < x1; px++) {
    if (renderColIZ[px] > iz) continue;
    const int u = iclamp((int)((px + 0.5f - left) * inv), 0, fr.w - 1);
    const uint8_t* col = px0 + u * fr.h;
    uint16_t* p = gfx_fb + y0 * SCR_W + px;
    int32_t v = v0;
    for (int py = y0; py < y1; py++, p += SCR_W, v += dv) {
      const int t = v >> 16;
      if (t >= fr.h) break;
      const uint8_t k = col[t];
      if (k) *p = pal[k];
    }
  }
}
