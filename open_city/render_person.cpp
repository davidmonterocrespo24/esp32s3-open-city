/*
  ═══════════════════════════════════════════════════════════════
  PEOPLE (see render_person.h)
  Local frame of a person: r to the right, f forward, u up (metres,
  feet at u = 0). Box corners are numbered by bits: bit 0 picks r1,
  bit 1 f1, bit 2 u1.
  ═══════════════════════════════════════════════════════════════
*/

#include "render_person.h"
#include "gfx.h"
#include "colors.h"
#include "mathutil.h"
#include "textures.h"

enum Part : uint8_t { P_SKIN, P_HAIR, P_SHIRT, P_PANTS, P_SHOES, P_HEAD };
enum Limb : uint8_t { L_NONE, L_LEG_L, L_LEG_R, L_ARM_L, L_ARM_R };

struct Box { float r0, r1, f0, f1, u0, u1; Limb limb; Part part; };

static const float HIP_U = 0.92f, SHOULDER_U = 1.44f;

static const Box kBoxes[] = {
  { -0.17f, -0.03f, -0.08f, 0.08f, 0.10f, 0.92f, L_LEG_L, P_PANTS },
  { -0.17f, -0.03f, -0.09f, 0.15f, 0.00f, 0.10f, L_LEG_L, P_SHOES },
  {  0.03f,  0.17f, -0.08f, 0.08f, 0.10f, 0.92f, L_LEG_R, P_PANTS },
  {  0.03f,  0.17f, -0.09f, 0.15f, 0.00f, 0.10f, L_LEG_R, P_SHOES },
  { -0.21f,  0.21f, -0.11f, 0.11f, 0.90f, 1.48f, L_NONE,  P_SHIRT },
  { -0.05f,  0.05f, -0.05f, 0.05f, 1.46f, 1.54f, L_NONE,  P_SKIN },
  { -0.10f,  0.10f, -0.11f, 0.11f, 1.52f, 1.80f, L_NONE,  P_HEAD },
  { -0.31f, -0.21f, -0.06f, 0.06f, 1.12f, 1.46f, L_ARM_L, P_SHIRT },
  { -0.30f, -0.22f, -0.05f, 0.05f, 0.80f, 1.12f, L_ARM_L, P_SKIN },
  {  0.21f,  0.31f, -0.06f, 0.06f, 1.12f, 1.46f, L_ARM_R, P_SHIRT },
  {  0.22f,  0.30f, -0.05f, 0.05f, 0.80f, 1.12f, L_ARM_R, P_SKIN },
};
static const int NUM_BOXES = sizeof(kBoxes) / sizeof(kBoxes[0]);

// Faces: corner indices (outline order) and the local normal (r, f, u).
// The bottom face is left out: the camera is always above it (a fallen
// figure shows its back, never its underside).
struct FaceDef { uint8_t c[4]; int8_t n[3]; };
static const FaceDef kFaces[5] = {
  { { 0, 2, 6, 4 }, { -1, 0, 0 } },
  { { 1, 5, 7, 3 }, { 1, 0, 0 } },
  { { 0, 4, 5, 1 }, { 0, -1, 0 } },
  { { 2, 3, 7, 6 }, { 0, 1, 0 } },
  { { 4, 6, 7, 5 }, { 0, 0, 1 } },
};

// Towards the sun (high in the south-west), world x, y, up
static const float SUN_X = -0.50f, SUN_Y = 0.45f, SUN_U = 0.74f;

struct DrawFace { float depth; float xy[8]; uint16_t col; };

// (f, u) rotated by angle (cos c, sin s) about (0, pivot): + swings the low end forward
static inline void swingFU(float f, float u, float pivot, float c, float s, float& fo, float& uo) {
  const float du = u - pivot;
  fo = f * c - du * s;
  uo = pivot + f * s + du * c;
}

void person_draw(const Camera& c, float x, float y, float heading, const PersonPose& pose,
                 const PersonLook& look) {
  // Which screen columns is the figure in front of the buildings in?
  float scx, scy, depth;
  if (!camera_project(c, x, y, 0.0f, scx, scy, depth) || depth < 0.4f) return;
  const float iz = 1.0f / depth;
  const float half = (0.45f + pose.fall * 1.5f) * c.focal * iz;
  const int xa = imax((int)(scx - half), 0), xb = imin((int)(scx + half), SCR_W - 1);
  if (xa > xb) return;
  int runs[3][2], nRuns = 0;
  for (int px = xa; px <= xb && nRuns < 3;) {
    while (px <= xb && renderColIZ[px] > iz) px++;          // hidden
    if (px > xb) break;
    const int start = px;
    while (px <= xb && renderColIZ[px] <= iz) px++;
    runs[nRuns][0] = start;
    runs[nRuns][1] = px;
    nRuns++;
  }
  if (nRuns == 0) return;

  const float fx = cosf(heading), fy = sinf(heading);   // forward
  const float rx = -fy, ry = fx;                         // right
  const float fogT = clampF((depth - FOG_START_M) / (FOG_END_M - FOG_START_M), 0.0f, 1.0f);
  const uint32_t fogA = (uint32_t)(fogT * 32.0f);

  // Contact shadow (a longer one under a fallen body)
  float shadow[16];
  bool shadowOk = true;
  for (int i = 0; i < 8 && shadowOk; i++) {
    const float a = i * (TWO_PI_F / 8.0f), d0 = 0.34f + pose.fall * 0.5f;
    const float lf = cosf(a) * d0 + pose.fall * 0.85f, lr = sinf(a) * 0.30f;
    float d;
    shadowOk = camera_project(c, x + fx * lf + rx * lr, y + fy * lf + ry * lr, 0.0f,
                              shadow[2 * i], shadow[2 * i + 1], d);
  }

  const float stand = 1.0f - pose.fall;
  const float swing = sinf(pose.phase) * 0.55f * pose.stride * stand;
  const float bob = 0.03f * pose.stride * fabsf(cosf(pose.phase)) * stand;
  // Falling forward: the head goes to +f (a negative swing about the feet)
  const float tip = pose.fall * 1.5707963f, ct = cosf(tip), st = -sinf(tip);
  const float eyeU = c.height;

  DrawFace faces[NUM_BOXES * 3 + 8];
  int nf = 0;
  for (int b = 0; b < NUM_BOXES; b++) {
    const Box& bx = kBoxes[b];
    float ang = 0.0f, pivot = 0.0f;
    switch (bx.limb) {
      case L_LEG_L: ang = swing;         pivot = HIP_U; break;
      case L_LEG_R: ang = -swing;        pivot = HIP_U; break;
      case L_ARM_L: ang = -swing * 0.8f; pivot = SHOULDER_U; break;
      case L_ARM_R: ang = pose.aim ? 1.5f : swing * 0.8f; pivot = SHOULDER_U; break;
      default: break;
    }
    const float ca = cosf(ang), sa = sinf(ang);
    const float lift = (bx.limb == L_LEG_L || bx.limb == L_LEG_R ? 0.0f : bob) + pose.fall * 0.11f;

    // corners -> world -> screen
    float wx[8], wy[8], wu[8], sx[8], sy[8], dep[8];
    bool ok = true;
    for (int i = 0; i < 8; i++) {
      float r = (i & 1) ? bx.r1 : bx.r0;
      float f = (i & 2) ? bx.f1 : bx.f0;
      float u = (i & 4) ? bx.u1 : bx.u0;
      float f2, u2, f3, u3;
      swingFU(f, u, pivot, ca, sa, f2, u2);
      swingFU(f2, u2, 0.0f, ct, st, f3, u3);        // the whole body tips about the feet
      wx[i] = x + fx * f3 + rx * r;
      wy[i] = y + fy * f3 + ry * r;
      wu[i] = u3 + lift;
      ok &= camera_project(c, wx[i], wy[i], wu[i], sx[i], sy[i], dep[i]);
    }
    if (!ok) continue;

    for (int k = 0; k < 5; k++) {
      const FaceDef& fd = kFaces[k];
      // normal: limb rotation, the fall, then the heading
      float nf1, nu1, nf2, nu;
      swingFU(fd.n[1], fd.n[2], 0.0f, ca, sa, nf1, nu1);
      swingFU(nf1, nu1, 0.0f, ct, st, nf2, nu);
      float nx = fx * nf2 + rx * fd.n[0], ny = fy * nf2 + ry * fd.n[0];
      float cx = 0, cy = 0, cu = 0, cd = 0;
      for (int j = 0; j < 4; j++) {
        cx += wx[fd.c[j]]; cy += wy[fd.c[j]]; cu += wu[fd.c[j]]; cd += dep[fd.c[j]];
      }
      cx *= 0.25f; cy *= 0.25f; cu *= 0.25f; cd *= 0.25f;
      if (nx * (c.x - cx) + ny * (c.y - cy) + nu * (eyeU - cu) <= 0.0f) continue;   // back face

      uint16_t col;
      switch (bx.part) {
        case P_HEAD:  col = (k == 2 || k == 4) ? look.hair : look.skin; break;   // back and top: hair
        case P_HAIR:  col = look.hair; break;
        case P_SHIRT: col = look.shirt; break;
        case P_PANTS: col = look.pants; break;
        case P_SHOES: col = look.shoes; break;
        default:      col = look.skin; break;
      }
      float lit = nx * SUN_X + ny * SUN_Y + nu * SUN_U;
      float s = 0.52f + 0.50f * (lit > 0 ? lit : 0);
      DrawFace& df = faces[nf++];
      df.depth = cd;
      df.col = blend565(fogColor, scale565(col, (uint32_t)(clampF(s, 0.0f, 1.0f) * 32.0f)), fogA);
      for (int j = 0; j < 4; j++) {
        df.xy[2 * j] = sx[fd.c[j]];
        df.xy[2 * j + 1] = sy[fd.c[j]];
      }
    }
  }

  // far to near (insertion sort: ~35 faces)
  for (int i = 1; i < nf; i++) {
    DrawFace t = faces[i];
    int j = i - 1;
    while (j >= 0 && faces[j].depth < t.depth) { faces[j + 1] = faces[j]; j--; }
    faces[j + 1] = t;
  }

  // A pool of blood spreading under the chest of a fallen body
  float pool[16];
  bool poolOk = pose.blood > 0.02f;
  for (int i = 0; i < 8 && poolOk; i++) {
    const float a = i * (TWO_PI_F / 8.0f), rad = 0.15f + 0.45f * pose.blood;
    const float lf = 1.15f + cosf(a) * rad, lr = sinf(a) * rad * 0.8f;
    float d;
    poolOk = camera_project(c, x + fx * lf + rx * lr, y + fy * lf + ry * lr, 0.0f, pool[2 * i], pool[2 * i + 1], d);
  }

  // Once per visible run of columns
  for (int r = 0; r < nRuns; r++) {
    gfx_setClip(runs[r][0], 0, runs[r][1], SCR_H);
    if (shadowOk) gfx_fillPoly(shadow, 8, COL_BLACK, GFX_BLEND, (int)(11 * (1.0f - fogT)));
    if (poolOk) gfx_fillPoly(pool, 8, rgb(110, 8, 10), GFX_BLEND, (int)(24 * (1.0f - fogT)));
    for (int i = 0; i < nf; i++)
      gfx_fillQuad(faces[i].xy[0], faces[i].xy[1], faces[i].xy[2], faces[i].xy[3],
                   faces[i].xy[4], faces[i].xy[5], faces[i].xy[6], faces[i].xy[7], faces[i].col);
  }
  gfx_resetClip();
}
