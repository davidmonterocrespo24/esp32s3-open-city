/*
  ═══════════════════════════════════════════════════════════════
  3D CARS (see render_car.h)
  Taken from esp32s3-arcade-3d's render_player.cpp:
  - texture as 8-bit indices into an exact palette, paint texels flagged
    so each car can be recoloured;
  - perspective-correct UVs (exact every 8 px), Gouraud diffuse +
    specular + sky reflection, triangles depth-sorted by counting sort;
  - the wheels found at boot as separate pieces of the mesh: the front
    wheels steer and the body leans on its springs.
  Changed here: the projection is the city camera's (no pitch: y-shear),
  the model is placed in the world in metres, and each pixel is tested
  against the nearest building face of its column.
  ═══════════════════════════════════════════════════════════════
*/

#pragma GCC optimize("O2")

#include <Arduino.h>      // PROGMEM for the texture header
#include "render_car.h"
#include "gfx.h"
#include "colors.h"
#include "config.h"
#include "mathutil.h"
#include "textures.h"
#include "lighting.h"
#include "car2_mesh.h"
#include "car2_texture.h"
#include <math.h>
#include <string.h>

#define TEX_W CAR2_TEX_W
#define TEX_H CAR2_TEX_H
#define PAINT_FLAG 0x0020    // green LSB of a texel marks car paint

static uint8_t*  sTexI = nullptr;        // TEX_W*TEX_H palette indices
static uint16_t  sTexPal[256];           // RGB565 (+ paint flag)
static const float MODEL_CZ = -0.03f;    // model centre along z (front is +z)

static const Car2Vertex* sVerts   = car2_verts;
static const int8_t*     sNormals = car2_normals;
static const uint16_t*   sIdx     = car2_indices;

// Per-vertex work arrays
struct VOut { float x, y, iz, depth, px, py; int16_t lr, lg, lb, sr, sg, sb; uint8_t lit; };
static VOut sV[car2_vert_count];
static uint16_t sOrder[car2_tri_count];   // draw order (far -> near)
static uint16_t sVis[car2_tri_count];     // visible triangles
static float    sDepth[car2_tri_count];   // their depth keys
static uint8_t  sBucket[car2_tri_count];
static uint16_t sPaintLUT[64];

// Mesh parts, each with its own transform
enum : uint8_t { PART_BODY = 0, PART_REAR_WHEELS, PART_FRONT_LEFT, PART_FRONT_RIGHT, NUM_PARTS };
static uint8_t sPart[car2_vert_count];
static float   sWheelX[NUM_PARTS], sWheelZ[NUM_PARTS];
static const float ROLL_CENTER_Y = 0.55f;           // the body leans about this height (model units)

// Towards the sun (high in the south-west), world x, y, up — as render_person
static const float SUN_X = -0.50f, SUN_Y = 0.45f, SUN_U = 0.74f;

struct RV;
static void rasterTri(const RV* p0, const RV* p1, const RV* p2, bool usePaint);

// ═══════════════════════════════════════════════════════════════
//  INIT
// ═══════════════════════════════════════════════════════════════
static uint16_t ufFind(uint16_t* r, uint16_t a) {
  while (r[a] != a) { r[a] = r[r[a]]; a = r[a]; }
  return a;
}

// The four wheels are separate pieces of the mesh: found by connectivity
// (vertices at the same position are one point, a triangle joins its corners).
static void findWheels() {
  uint16_t root[car2_vert_count];    // boot-time scratch on the stack (~0.9 KB)
  for (int i = 0; i < car2_vert_count; i++) root[i] = (uint16_t)i;
  for (int i = 0; i < car2_vert_count; i++) {
    const Car2Vertex& a = car2_verts[i];
    for (int j = 0; j < i; j++) {
      const Car2Vertex& b = car2_verts[j];
      if (a.x == b.x && a.y == b.y && a.z == b.z) { root[ufFind(root, i)] = ufFind(root, j); break; }
    }
  }
  for (int t = 0; t < car2_tri_count; t++) {
    uint16_t a = ufFind(root, car2_indices[t * 3]);
    root[ufFind(root, car2_indices[t * 3 + 1])] = a;
    root[ufFind(root, car2_indices[t * 3 + 2])] = a;
  }
  for (int i = 0; i < car2_vert_count; i++) root[i] = ufFind(root, i);

  int wheels = 0;
  for (int c = 0; c < car2_vert_count; c++) {
    if (root[c] != c) continue;
    int n = 0;
    float x0 = 1e9f, x1 = -1e9f, y1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
    for (int i = 0; i < car2_vert_count; i++) {
      if (root[i] != c) continue;
      const Car2Vertex& v = car2_verts[i];
      n++;
      x0 = fminF(x0, v.x); x1 = fmaxF(x1, v.x); y1 = fmaxF(y1, v.y);
      z0 = fminF(z0, v.z); z1 = fmaxF(z1, v.z);
    }
    if (n > 64 || y1 > 1.0f) continue;      // the body, or a small piece up high (mirrors)
    float cx = (x0 + x1) * 0.5f, cz = (z0 + z1) * 0.5f;
    uint8_t part = cz < 0 ? PART_REAR_WHEELS : (cx < 0 ? PART_FRONT_LEFT : PART_FRONT_RIGHT);
    for (int i = 0; i < car2_vert_count; i++)
      if (root[i] == c) sPart[i] = part;
    sWheelX[part] = cx;
    sWheelZ[part] = cz;
    wheels++;
  }
  plat_log("car: %d wheels found in the mesh\n", wheels);
}

void car_initRenderer() {
  const size_t bytes = TEX_W * TEX_H;
  bool internal = true;
  sTexI = (uint8_t*)plat_alloc_internal(bytes);
  if (!sTexI) { internal = false; sTexI = (uint8_t*)plat_alloc_psram(bytes); }
  if (!sTexI) { plat_log("car: no memory for the texture\n"); return; }
  int nPal = 0;
  for (int i = 0; i < TEX_W * TEX_H; i++) {
    uint16_t c = car2_texture[i];
    int r = ((c >> 11) & 31) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
    int dg = r - g; if (dg < 0) dg = -dg;
    bool paint = (b > r + 15) && (dg < 14) && (b > 40) && (b < 150);
    uint16_t t = (uint16_t)((c & ~PAINT_FLAG) | (paint ? PAINT_FLAG : 0));
    int k = 0;
    while (k < nPal && sTexPal[k] != t) k++;
    if (k == nPal) {
      if (nPal < 256) {
        sTexPal[nPal++] = t;
      } else {   // more than 256 values (not the case for car2.png): nearest entry
        int best = 0, bd = 1 << 30;
        for (int q = 0; q < 256; q++) {
          int dr = ((sTexPal[q] >> 11) & 31) - ((t >> 11) & 31);
          int dgg = ((sTexPal[q] >> 5) & 63) - ((t >> 5) & 63);
          int db = (sTexPal[q] & 31) - (t & 31);
          int d = dr * dr * 4 + dgg * dgg + db * db * 4;
          if ((sTexPal[q] & PAINT_FLAG) != (t & PAINT_FLAG)) d += 1 << 20;
          if (d < bd) { bd = d; best = q; }
        }
        k = best;
      }
    }
    sTexI[i] = (uint8_t)k;
  }
  plat_log("car: texture %dx%d as %d-colour indices (%u B) in %s\n", TEX_W, TEX_H, nPal,
           (unsigned)bytes, internal ? "internal SRAM" : "PSRAM");
  plat_log_iram("rasterTri", (const void*)rasterTri);
  findWheels();
}

static void buildPaintLUT(uint16_t paint) {
  // Paint luminance in the texture averages ~11.5 on this 0..63 scale.
  const float ref = 11.5f;
  for (int l = 0; l < 64; l++) {
    if (l <= ref) sPaintLUT[l] = scale565(paint, (uint32_t)(l / ref * 30.0f + 0.5f));
    else sPaintLUT[l] = blend565(COL_WHITE, paint, (uint32_t)((l - ref) / (63 - ref) * 24.0f));
  }
}

// ═══════════════════════════════════════════════════════════════
//  TRIANGLE RASTERIZER: perspective-correct UV, Gouraud light + spec,
//  per-pixel test against the nearest building face of the column
// ═══════════════════════════════════════════════════════════════
// Attributes: 0 iz, 1 uz, 2 vz (perspective), 3-5 diffuse rgb, 6-8 additive rgb.
// All are linear in screen space: gradients computed once per triangle.
#define NATTR 9
struct RV { float x, y; float a[NATTR]; };

static void HOT rasterTri(const RV* p0, const RV* p1, const RV* p2, bool usePaint) {
  float x0 = p0->x, y0 = p0->y;
  float e1x = p1->x - x0, e1y = p1->y - y0, e2x = p2->x - x0, e2y = p2->y - y0;
  float det = e1x * e2y - e2x * e1y;
  if (det > -0.05f && det < 0.05f) return;          // degenerate
  float idet = 1.0f / det;
  float gx[NATTR], gy[NATTR];
  for (int k = 0; k < NATTR; k++) {
    float d1 = p1->a[k] - p0->a[k], d2 = p2->a[k] - p0->a[k];
    gx[k] = (d1 * e2y - d2 * e1y) * idet;
    gy[k] = (d2 * e1x - d1 * e2x) * idet;
  }
  const float FX = 65536.0f;
  int32_t dlr = (int32_t)(gx[3] * FX), dlg = (int32_t)(gx[4] * FX), dlb = (int32_t)(gx[5] * FX);
  int32_t dsr = (int32_t)(gx[6] * FX), dsg = (int32_t)(gx[7] * FX), dsb = (int32_t)(gx[8] * FX);
  const uint8_t* tex = sTexI;
  const uint16_t* pal = sTexPal;
  const float* colIZ = renderColIZ;

  const RV *a = p0, *b = p1, *c = p2, *t;
  if (a->y > b->y) { t = a; a = b; b = t; }
  if (a->y > c->y) { t = a; a = c; c = t; }
  if (b->y > c->y) { t = b; b = c; c = t; }
  float dyAC = c->y - a->y;
  if (dyAC < 1e-3f) return;
  float sAC = (c->x - a->x) / dyAC;
  float dyAB = b->y - a->y, dyBC = c->y - b->y;
  float sAB = dyAB > 1e-4f ? (b->x - a->x) / dyAB : 0.0f;
  float sBC = dyBC > 1e-4f ? (c->x - b->x) / dyBC : 0.0f;
  int yStart = (int)ceilf(a->y - 0.5f), yEnd = (int)ceilf(c->y - 0.5f);
  if (yStart < gfx_cy0) yStart = gfx_cy0;
  if (yEnd > gfx_cy1) yEnd = gfx_cy1;

  for (int y = yStart; y < yEnd; y++) {
    float yc = y + 0.5f;
    float xa = a->x + (yc - a->y) * sAC;
    float xb = (yc < b->y) ? a->x + (yc - a->y) * sAB : b->x + (yc - b->y) * sBC;
    float xl = xa < xb ? xa : xb, xr = xa < xb ? xb : xa;
    int xs = (int)ceilf(xl - 0.5f), xe = (int)ceilf(xr - 0.5f);
    if (xs < gfx_cx0) xs = gfx_cx0;
    if (xe > gfx_cx1) xe = gfx_cx1;
    if (xe <= xs) continue;

    float dx = xs + 0.5f - x0, dy = yc - y0;
    float v0[NATTR];
    for (int k = 0; k < NATTR; k++) v0[k] = p0->a[k] + gx[k] * dx + gy[k] * dy;
    float iz = v0[0], uz = v0[1], vz = v0[2];
    int32_t lr = (int32_t)(v0[3] * FX), lg = (int32_t)(v0[4] * FX), lb = (int32_t)(v0[5] * FX);
    int32_t sr = (int32_t)(v0[6] * FX), sg = (int32_t)(v0[7] * FX), sb = (int32_t)(v0[8] * FX);

    uint16_t* row = gfx_fb + y * SCR_W;
    float z = 1.0f / iz;
    float u = uz * z, v = vz * z;
    int x = xs;
    while (x < xe) {
      int n = xe - x;
      if (n > 8) n = 8;
      float iz2 = iz + gx[0] * n, uz2 = uz + gx[1] * n, vz2 = vz + gx[2] * n;
      float z2 = 1.0f / iz2;
      float u2 = uz2 * z2, v2 = vz2 * z2;
      int32_t tu = (int32_t)(u * (TEX_W * FX));
      int32_t tv = (int32_t)((1.0f - v) * (TEX_H * FX));
      int32_t dtu = (int32_t)((u2 - u) * (TEX_W * FX)) / n;
      int32_t dtv = (int32_t)((v - v2) * (TEX_H * FX)) / n;
      float izp = iz;
      for (int i = 0; i < n; i++, x++) {
        if (izp > colIZ[x]) {                     // in front of the column's nearest face
          int tx = tu >> 16, ty = tv >> 16;
          tx = tx < 0 ? 0 : (tx > TEX_W - 1 ? TEX_W - 1 : tx);
          ty = ty < 0 ? 0 : (ty > TEX_H - 1 ? TEX_H - 1 : ty);
          uint16_t tc = pal[tex[ty * TEX_W + tx]];
          if (usePaint && (tc & PAINT_FLAG)) {
            int r5 = tc >> 11, g6 = (tc >> 5) & 63, b5 = tc & 31;
            tc = sPaintLUT[(r5 * 154 + g6 * 150 + b5 * 58) >> 8];
          }
          int r = (((tc >> 11) & 31) * (lr >> 8)) >> 16;
          int g = (((tc >> 5) & 63) * (lg >> 8)) >> 16;
          int bl = ((tc & 31) * (lb >> 8)) >> 16;
          r += sr >> 19; g += sg >> 18; bl += sb >> 19;
          if (r > 31) r = 31;
          if (g > 63) g = 63;
          if (bl > 31) bl = 31;
          if (r < 0) r = 0;
          if (g < 0) g = 0;
          if (bl < 0) bl = 0;
          row[x] = (uint16_t)((r << 11) | (g << 5) | bl);
        }
        izp += gx[0];
        tu += dtu; tv += dtv;
        lr += dlr; lg += dlg; lb += dlb; sr += dsr; sg += dsg; sb += dsb;
      }
      iz = iz2; uz = uz2; vz = vz2; u = u2; v = v2;
    }
  }
}

// ═══════════════════════════════════════════════════════════════
//  TRANSFORMS
//  Camera space: X right, Y up (0 at eye height), Z depth along the view.
// ═══════════════════════════════════════════════════════════════
struct Mat3 { float m[9]; };

static Mat3 matMul(const Mat3& A, const Mat3& B) {
  Mat3 r;
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 3; j++)
      r.m[i * 3 + j] = A.m[i * 3] * B.m[j] + A.m[i * 3 + 1] * B.m[3 + j] + A.m[i * 3 + 2] * B.m[6 + j];
  return r;
}

// Ry(yaw) * Rz(roll): nose (+z) towards +x for yaw > 0, roof towards +x for roll > 0
static Mat3 makeRotation(float yaw, float roll) {
  float cy = cosf(yaw), sy = sinf(yaw), cr = cosf(roll), sr = sinf(roll);
  Mat3 a = { { cr, sr, 0, -sr, cr, 0, 0, 0, 1 } };
  Mat3 b = { { cy, 0, sy, 0, 1, 0, -sy, 0, cy } };
  return matMul(b, a);
}

static inline void mul(const Mat3& M, float x, float y, float z, float& ox, float& oy, float& oz) {
  ox = M.m[0] * x + M.m[1] * y + M.m[2] * z;
  oy = M.m[3] * x + M.m[4] * y + M.m[5] * z;
  oz = M.m[6] * x + M.m[7] * y + M.m[8] * z;
}

// Camera-space placement of one mesh part: p = R * v + t for a model vertex v
struct PartXf { Mat3 R; float t[3]; };

// The part turned by L about the model-space pivot, then the car placed by
// M (rotation * scale) and T (its centre in camera space):
// p = M * (L * (v - pivot) + pivot - model centre) + T
static PartXf partXf(const Mat3& M, const float* T, const Mat3& L, float px, float py, float pz) {
  PartXf X;
  X.R = matMul(M, L);
  float lx, ly, lz;
  mul(L, px, py, pz, lx, ly, lz);
  mul(M, px - lx, py - ly, pz - lz - MODEL_CZ, X.t[0], X.t[1], X.t[2]);
  X.t[0] += T[0]; X.t[1] += T[1]; X.t[2] += T[2];
  return X;
}

static void partTransforms(const CarDraw& d, const Mat3& M, const float* T, PartXf xf[NUM_PARTS]) {
  xf[PART_BODY] = partXf(M, T, makeRotation(0, d.bodyRoll), 0, ROLL_CENTER_Y, 0);
  xf[PART_REAR_WHEELS] = partXf(M, T, makeRotation(0, 0), 0, 0, 0);
  const Mat3 S = makeRotation(d.wheelSteer, 0);
  for (int p = PART_FRONT_LEFT; p <= PART_FRONT_RIGHT; p++)
    xf[p] = partXf(M, T, S, sWheelX[p], 0, sWheelZ[p]);   // about the wheel's vertical axis
}

static inline void place(const PartXf& X, float x, float y, float z, float& px, float& py, float& pz) {
  mul(X.R, x, y, z, px, py, pz);
  px += X.t[0]; py += X.t[1]; pz += X.t[2];
}

static inline bool projectPt(const Camera& c, const PartXf& X, float x, float y, float z,
                             float& sx, float& sy, float& depth) {
  float px, py;
  place(X, x, y, z, px, py, depth);
  if (depth < 0.2f) return false;
  float f = c.focal / depth;
  sx = SCR_CX + px * f;
  sy = c.horizon - py * f;
  return true;
}

// Is screen column range [x0, x1] fully in front of every building face at 1/depth iz?
static bool columnsClear(float x0, float x1, float iz) {
  int a = imax((int)x0, 0), b = imin((int)x1, SCR_W - 1);
  for (int x = a; x <= b; x++)
    if (renderColIZ[x] > iz) return false;
  return true;
}

static void drawShadow(const Camera& c, const PartXf& ground, float fog, float izCar, bool full) {
  static const float RINGS[2][3] = { { 1.75f, 3.75f, 6 }, { 1.35f, 3.25f, 12 } };
  for (int r = full ? 0 : 1; r < 2; r++) {
    float hx = RINGS[r][0], hz = RINGS[r][1];
    const float k = 0.72f;
    float pts[8][2] = { { -hx * k, -hz }, { hx * k, -hz }, { hx, -hz * k }, { hx, hz * k },
                        { hx * k, hz }, { -hx * k, hz }, { -hx, hz * k }, { -hx, -hz * k } };
    float xy[16], x0 = 1e9f, x1 = -1e9f, d;
    bool ok = true;
    for (int i = 0; i < 8; i++) {
      ok &= projectPt(c, ground, pts[i][0], 0.0f, pts[i][1] + MODEL_CZ, xy[2 * i], xy[2 * i + 1], d);
      x0 = fminF(x0, xy[2 * i]); x1 = fmaxF(x1, xy[2 * i]);
    }
    // a shadow cannot be clipped per pixel: drawn only when nothing hides it
    if (!ok || !columnsClear(x0, x1, izCar)) return;
    float a = RINGS[r][2] * (1.0f - fog) * (full ? 1.0f : 1.4f);
    gfx_fillPoly(xy, 8, COL_BLACK, GFX_BLEND, (int)a);
  }
}

// ═══════════════════════════════════════════════════════════════
//  DRAW
// ═══════════════════════════════════════════════════════════════
void car_draw(const Camera& c, const CarDraw& d) {
  if (!sTexI) return;
  const float rx = d.x - c.x, ry = d.y - c.y;
  const float depth = rx * c.dirX + ry * c.dirY;
  const float side = rx * c.rightX + ry * c.rightY;
  if (depth < 0.8f || depth > CAR_DRAW_DIST) return;
  if (fabsf(side) > depth * c.tanHalf + CAR_HALF_LEN + 1.0f) return;
  const bool full = depth < CAR_FULL_LOD_DIST;

  // model -> camera: yaw against the view, scaled to metres
  Mat3 M = makeRotation(d.heading - c.yaw, 0);
  for (int i = 0; i < 9; i++) M.m[i] *= CAR_SCALE;
  const float T[3] = { side, -c.height, depth };
  PartXf xf[NUM_PARTS];
  partTransforms(d, M, T, xf);

  const float fog = clampF((depth - FOG_START_M) / (FOG_END_M - FOG_START_M), 0.0f, 1.0f);
  if (fog >= 0.98f) return;

  // ---- 1. transform every vertex ----
  const float F = c.focal, hz = c.horizon;
  for (int i = 0; i < car2_vert_count; i++) {
    const Car2Vertex& v = sVerts[i];
    float px, py, pz;
    place(xf[sPart[i]], v.x, v.y, v.z, px, py, pz);
    VOut& o = sV[i];
    o.depth = pz;
    o.lit = 0;
    if (pz < 0.2f) { o.iz = 0; continue; }
    float f = F / pz;
    o.px = px; o.py = py;
    o.x = SCR_CX + px * f;
    o.y = hz - py * f;
    o.iz = 1.0f / pz;
  }

  // ---- 2. back-face cull, clip reject, depth keys ----
  int nvis = 0;
  float kmin = 1e30f, kmax = -1e30f, bx0 = 1e9f, bx1 = -1e9f, izNear = 0.0f;
  const float maxSpan = SCR_W * 2.0f;
  for (int t = 0; t < car2_tri_count; t++) {
    VOut& A = sV[sIdx[t * 3]];
    VOut& B = sV[sIdx[t * 3 + 1]];
    VOut& C = sV[sIdx[t * 3 + 2]];
    if (A.iz <= 0 || B.iz <= 0 || C.iz <= 0) continue;
    float cross = (B.x - A.x) * (C.y - A.y) - (B.y - A.y) * (C.x - A.x);
    if (cross <= 0) continue;
    float ymin = fminF(A.y, fminF(B.y, C.y)), ymax = fmaxF(A.y, fmaxF(B.y, C.y));
    float xmin = fminF(A.x, fminF(B.x, C.x)), xmax = fmaxF(A.x, fmaxF(B.x, C.x));
    if (ymax < gfx_cy0 || ymin >= gfx_cy1 || xmax < gfx_cx0 || xmin >= gfx_cx1) continue;
    if (xmax - xmin > maxSpan || ymax - ymin > maxSpan) continue;
    A.lit = B.lit = C.lit = 1;
    bx0 = fminF(bx0, xmin); bx1 = fmaxF(bx1, xmax);
    izNear = fmaxF(izNear, fmaxF(A.iz, fmaxF(B.iz, C.iz)));
    float dmax = fmaxF(A.depth, fmaxF(B.depth, C.depth));
    float key = A.depth + B.depth + C.depth + dmax;   // bias towards the far corner
    sVis[nvis] = (uint16_t)t;
    sDepth[nvis] = key;
    if (key < kmin) kmin = key;
    if (key > kmax) kmax = key;
    nvis++;
  }
  if (nvis == 0) return;

  // Fully behind buildings: every covered column has a face nearer than the car
  {
    bool hidden = true;
    for (int x = imax((int)bx0, 0); x <= imin((int)bx1, SCR_W - 1) && hidden; x++)
      if (renderColIZ[x] <= izNear) hidden = false;
    if (hidden) return;
  }

  drawShadow(c, xf[PART_REAR_WHEELS], fog, 1.0f / depth, full);

  // ---- 3. counting sort far -> near (256 buckets over the key range) ----
  {
    static uint16_t cnt[257];
    memset(cnt, 0, sizeof(cnt));
    float sc = 255.0f / fmaxF(kmax - kmin, 1e-4f);
    for (int k = 0; k < nvis; k++) {
      int b = (int)((kmax - sDepth[k]) * sc);         // 0 = farthest
      b = b < 0 ? 0 : (b > 255 ? 255 : b);
      sBucket[k] = (uint8_t)b;
      cnt[b + 1]++;
    }
    for (int b = 1; b <= 256; b++) cnt[b] += cnt[b - 1];
    for (int k = 0; k < nvis; k++) sOrder[cnt[sBucket[k]]++] = sVis[k];
  }

  // ---- 4. light the vertices that will be drawn (camera space) ----
  float Lx = SUN_X * c.rightX + SUN_Y * c.rightY, Ly = SUN_U, Lz = SUN_X * c.dirX + SUN_Y * c.dirY;
  {
    float l = 1.0f / sqrtf(Lx * Lx + Ly * Ly + Lz * Lz);
    Lx *= l; Ly *= l; Lz *= l;
  }
  const float tr = lighting.tintR, tg = lighting.tintG, tb = lighting.tintB;
  const float lc[3] = { 0.80f * tr, 0.77f * tg, 0.70f * tb }, am[3] = { 0.40f * tr, 0.42f * tg, 0.48f * tb };
  const float keep = 1.0f - fog;
  int fr, fg, fb, er, eg, eb;
  unpack565(fogColor, fr, fg, fb);
  unpack565(blend565(skyTopColor, fogColor, 14), er, eg, eb);   // sky seen in the paint
  const float fogR = fr * fog, fogG = fg * fog, fogB = fb * fog;
  const float envK = 0.30f;
  const float invS = 1.0f / CAR_SCALE;                          // normals: undo the scale

  for (int i = 0; i < car2_vert_count; i++) {
    VOut& o = sV[i];
    if (!o.lit) continue;
    float nx, ny, nz;
    mul(xf[sPart[i]].R, sNormals[i * 3] * (invS / 127), sNormals[i * 3 + 1] * (invS / 127),
        sNormals[i * 3 + 2] * (invS / 127), nx, ny, nz);
    float diff = nx * Lx + ny * Ly + nz * Lz;
    if (diff < 0) diff = 0;
    float mr = (am[0] + diff * lc[0]) * keep, mg = (am[1] + diff * lc[1]) * keep, mb = (am[2] + diff * lc[2]) * keep;
    float ar = fogR, ag = fogG, ab = fogB;
    if (full) {
      float px = o.px, py = o.py, dd = o.depth;
      float vl = 1.0f / sqrtf(px * px + py * py + dd * dd);
      float Vx = -px * vl, Vy = -py * vl, Vz = -dd * vl;
      float hx = Lx + Vx, hy = Ly + Vy, hz2 = Lz + Vz;
      float hl2 = hx * hx + hy * hy + hz2 * hz2;
      float spec = 0;
      if (hl2 > 1e-8f) {
        float nh = (nx * hx + ny * hy + nz * hz2) / sqrtf(hl2);
        if (nh > 0) {   // ~nh^20
          float s2 = nh * nh, s4 = s2 * s2, s8 = s4 * s4, s16 = s8 * s8;
          spec = s16 * s4;
        }
      }
      float nv = nx * Vx + ny * Vy + nz * Vz;
      float fres = 1.0f - (nv > 0 ? nv : 0);
      fres = fres * fres * fres * envK;
      float s = spec * 230.0f * keep;
      ar += s * lc[0] + er * fres * keep;
      ag += s * lc[1] + eg * fres * keep;
      ab += s * lc[2] + eb * fres * keep;
    } else {
      ar += er * envK * 0.25f * keep;
      ag += eg * envK * 0.25f * keep;
      ab += eb * envK * 0.25f * keep;
    }
    o.lr = (int16_t)(mr * 256.0f > 32000 ? 32000 : mr * 256.0f);
    o.lg = (int16_t)(mg * 256.0f > 32000 ? 32000 : mg * 256.0f);
    o.lb = (int16_t)(mb * 256.0f > 32000 ? 32000 : mb * 256.0f);
    o.sr = (int16_t)(ar > 255 ? 255 : ar);
    o.sg = (int16_t)(ag > 255 ? 255 : ag);
    o.sb = (int16_t)(ab > 255 ? 255 : ab);
  }

  bool usePaint = d.paint != 0;
  if (usePaint) buildPaintLUT(d.paint);

  for (int k = 0; k < nvis; k++) {
    int t = sOrder[k];
    RV rv[3];
    for (int ci = 0; ci < 3; ci++) {
      int vi = sIdx[t * 3 + ci];
      const VOut& o = sV[vi];
      RV& r = rv[ci];
      r.x = o.x; r.y = o.y;
      r.a[0] = o.iz;
      r.a[1] = sVerts[vi].u * o.iz;
      r.a[2] = sVerts[vi].v * o.iz;
      r.a[3] = o.lr; r.a[4] = o.lg; r.a[5] = o.lb;
      r.a[6] = o.sr; r.a[7] = o.sg; r.a[8] = o.sb;
    }
    rasterTri(&rv[0], &rv[1], &rv[2], usePaint);
  }

  // ---- police lights: red and blue on the roof, taking turns ----
  if (d.siren) {
    for (int side = -1; side <= 1; side += 2) {
      const bool lit = (side < 0) == d.sirenPhase;
      float sx, sy, dz;
      if (!projectPt(c, xf[PART_BODY], 0.42f * side, 2.25f, -0.3f, sx, sy, dz)) continue;
      const int x = (int)sx;
      if (x < 0 || x >= SCR_W || renderColIZ[x] > 1.0f / dz) continue;
      const int r = imax(2, (int)(F / dz * CAR_SCALE * (lit ? 1.1f : 0.35f)));
      const uint16_t col = side < 0 ? rgb(255, 40, 30) : rgb(40, 90, 255);
      gfx_glow(x, (int)sy, r, col, (int)((lit ? 34 : 18) * (1.0f - fog * 0.6f)));
      if (lit) gfx_glow(x, (int)sy, r / 3 + 1, COL_WHITE, (int)(28 * (1.0f - fog * 0.6f)));
    }
  }

  // ---- tail / brake lights ----
  if (d.brake || d.lights) {
    float nx, ny, nz;
    mul(M, 0, 0, -1, nx, ny, nz);
    if (nz <= 0.1f * CAR_SCALE) {                 // only when the rear faces the camera
      const float base = d.brake ? 1.0f : 0.55f;
      for (int s = -1; s <= 1; s += 2) {
        float sx, sy, dz;
        if (!projectPt(c, xf[PART_BODY], 0.85f * s, 1.22f, -3.24f, sx, sy, dz)) continue;
        int x = (int)sx;
        if (x < 0 || x >= SCR_W || renderColIZ[x] > 1.0f / dz) continue;
        int r = imax(2, (int)(F / dz * CAR_SCALE * (d.brake ? 0.75f : 0.5f)));
        int strength = (int)(30 * base * (1.0f - fog * 0.6f));
        gfx_glow(x, (int)sy, r, COL_RED, strength);
        gfx_glow(x, (int)sy, r / 3 + 1, rgb(255, 160, 120), strength);
      }
    }
  }

  // ---- headlights: a pool of light on the street ahead, and the lamps ----
  if (d.lights) {
    const float hx = cosf(d.heading), hy = sinf(d.heading);
    float sx, sy, dz;
    if (camera_project(c, d.x + hx * 7.0f, d.y + hy * 7.0f, 0.0f, sx, sy, dz)) {
      const int x = (int)sx;
      if (x >= 0 && x < SCR_W && renderColIZ[x] <= 1.0f / dz) {
        const float ppm = F / dz;
        const int a = (int)(7 * lighting.night * (1.0f - fog));
        const float slant = c.height / dz;          // a disc on the street, foreshortened
        gfx_fillEllipse(x, (int)sy, (int)(3.2f * ppm), (int)(3.2f * slant * ppm) + 1, rgb(255, 236, 190), GFX_ADD, a);
        gfx_fillEllipse(x, (int)sy, (int)(2.0f * ppm), (int)(2.0f * slant * ppm) + 1, rgb(255, 236, 190), GFX_ADD, a);
      }
    }
    float nx, ny, nz;
    mul(M, 0, 0, 1, nx, ny, nz);
    if (nz <= 0.1f * CAR_SCALE) {                 // the front faces the camera
      for (int s = -1; s <= 1; s += 2) {
        if (!projectPt(c, xf[PART_BODY], 0.78f * s, 0.85f, 3.2f, sx, sy, dz)) continue;
        const int x = (int)sx;
        if (x < 0 || x >= SCR_W || renderColIZ[x] > 1.0f / dz) continue;
        const int r = imax(2, (int)(F / dz * CAR_SCALE * 0.9f));
        gfx_glow(x, (int)sy, r, rgb(255, 240, 200), (int)(32 * (1.0f - fog * 0.6f)));
      }
    }
  }
}
