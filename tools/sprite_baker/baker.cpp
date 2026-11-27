// Sprite baker: a skinned glTF character -> palette-indexed sprite frames
// for the game's people, in 8 directions, written as a C header.
//
//   baker <model.glb> <out_header.h> [preview.ppm]
//
// The model is the CC0 mannequin of Quaternius' Universal Animation Library
// (tools/fetch_ual.py downloads it). Every pixel of a frame is
//   0                          see-through
//   1 + region * SHADES + s    region = which part of the body (by bone),
//                              s = shade 0 (dark) .. SHADES - 1 (lit)
// so the game paints each person with its own colours (a palette swap) and
// lights them with the time of day.
//
// The view: orthographic, looking down 15 degrees (like the game's camera
// at a few metres), light from the viewer's upper left. Direction 0 shows
// the back (the person walks away from the camera); direction k is the
// person turned k * 45 degrees to the right.

#define CGLTF_IMPLEMENTATION
#include "cgltf.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// ---- frame cell ----
static const int CELL_W = 96, CELL_H = 64;
static const int FOOT_X = 48, FOOT_Y = 58;     // where the ground point under the hips lands
static const float PPM = 26.0f;                // pixels per metre
static const float PITCH_DEG = 15.0f;
static const int DIRS = 8;

enum Region { R_SKIN, R_HAIR, R_SHIRT, R_SLEEVE, R_PANTS, R_SHOES, NUM_REGIONS };
static const int SHADES = 6;
static const char* kRegionNames[NUM_REGIONS] = { "SKIN", "HAIR", "SHIRT", "SLEEVE", "PANTS", "SHOES" };

struct AnimSpec { const char* id; const char* clip; int frames; bool loop; };
static const AnimSpec kAnims[] = {
  { "IDLE",  "Idle_Loop",          4, true },
  { "WALK",  "Walk_Loop",          8, true },
  { "RUN",   "Sprint_Loop",        8, true },
  { "AIM",   "Pistol_Aim_Neutral", 1, false },
  { "SHOOT", "Pistol_Shoot",       2, false },
  { "DEATH", "Death01",            6, false },
  { "PULL",  "Interact",           3, false },
};
static const int NUM_ANIMS = sizeof(kAnims) / sizeof(kAnims[0]);

// ═══════════════════════════════════════════════════════════════
//  MATHS (column-major 4x4, as glTF)
// ═══════════════════════════════════════════════════════════════
struct M4 { float m[16]; };

static M4 mul(const M4& a, const M4& b) {
  M4 r;
  for (int c = 0; c < 4; c++)
    for (int w = 0; w < 4; w++) {
      float s = 0;
      for (int k = 0; k < 4; k++) s += a.m[k * 4 + w] * b.m[c * 4 + k];
      r.m[c * 4 + w] = s;
    }
  return r;
}

static void xform(const M4& a, const float* p, float* o) {
  for (int r = 0; r < 3; r++) o[r] = a.m[r] * p[0] + a.m[4 + r] * p[1] + a.m[8 + r] * p[2] + a.m[12 + r];
}

static M4 trs(const float* t, const float* q, const float* s) {
  const float x = q[0], y = q[1], z = q[2], w = q[3];
  const float R[3][3] = {
    { 1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w) },
    { 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w) },
    { 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y) },
  };
  M4 m;
  for (int c = 0; c < 3; c++) {
    for (int r = 0; r < 3; r++) m.m[c * 4 + r] = R[r][c] * s[c];
    m.m[c * 4 + 3] = 0;
  }
  m.m[12] = t[0]; m.m[13] = t[1]; m.m[14] = t[2]; m.m[15] = 1;
  return m;
}

static void slerp(const float* a, const float* b0, float t, float* o) {
  float b[4] = { b0[0], b0[1], b0[2], b0[3] };
  float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
  if (d < 0) { d = -d; for (int i = 0; i < 4; i++) b[i] = -b[i]; }
  float wa, wb;
  if (d > 0.9995f) { wa = 1 - t; wb = t; }
  else {
    const float th = acosf(d), s = sinf(th);
    wa = sinf((1 - t) * th) / s; wb = sinf(t * th) / s;
  }
  float n = 0;
  for (int i = 0; i < 4; i++) { o[i] = a[i] * wa + b[i] * wb; n += o[i] * o[i]; }
  n = 1.0f / sqrtf(n);
  for (int i = 0; i < 4; i++) o[i] *= n;
}

// ═══════════════════════════════════════════════════════════════
//  MODEL
// ═══════════════════════════════════════════════════════════════
struct Pose { float t[3], r[4], s[3]; };

static cgltf_data* gData = nullptr;
static std::vector<Pose> gRest;                 // every node's own TRS
static std::vector<float> gPos;                 // bind pose, xyz per vertex
static std::vector<uint16_t> gJoint;            // 4 per vertex
static std::vector<float> gWeight;              // 4 per vertex
static std::vector<uint8_t> gRegion;            // per triangle
static std::vector<uint32_t> gTri;              // 3 per triangle
static std::vector<M4> gInvBind;
static float gForward = 1.0f;                   // the model faces +Z (1) or -Z (-1)

static int nodeIndex(const cgltf_node* n) { return n ? (int)(n - gData->nodes) : -1; }

static Region regionOfJoint(const char* name) {
  const std::string s = name ? name : "";
  auto has = [&](const char* k) { return s.find(k) != std::string::npos; };
  if (has("hand") || has("f_") || has("thumb")) return R_SKIN;
  if (has("head") || has("neck")) return R_SKIN;
  if (has("forearm")) return R_SLEEVE;
  if (has("upper_arm") || has("shoulder") || has("spine")) return R_SHIRT;
  if (has("foot") || has("toe")) return R_SHOES;
  return R_PANTS;                                // hips, thighs, shins, root
}

static void computeGlobals(const std::vector<Pose>& pose, std::vector<M4>& g) {
  const int n = (int)gData->nodes_count;
  g.assign(n, M4());
  std::vector<char> done(n, 0);
  for (int i = 0; i < n; i++) {
    // iterative: walk up to the first computed ancestor
    std::vector<int> chain;
    for (int k = i; k >= 0 && !done[k]; k = nodeIndex(gData->nodes[k].parent)) chain.push_back(k);
    for (int c = (int)chain.size() - 1; c >= 0; c--) {
      const int k = chain[c];
      const M4 local = trs(pose[k].t, pose[k].r, pose[k].s);
      const int p = nodeIndex(gData->nodes[k].parent);
      g[k] = p >= 0 ? mul(g[p], local) : local;
      done[k] = 1;
    }
  }
}

static bool loadModel(const char* path) {
  cgltf_options opt = {};
  if (cgltf_parse_file(&opt, path, &gData) != cgltf_result_success) return false;
  if (cgltf_load_buffers(&opt, gData, path) != cgltf_result_success) return false;
  if (gData->meshes_count < 1 || gData->skins_count < 1) return false;

  gRest.resize(gData->nodes_count);
  for (size_t i = 0; i < gData->nodes_count; i++) {
    const cgltf_node& n = gData->nodes[i];
    Pose& p = gRest[i];
    const float t0[3] = { 0, 0, 0 }, r0[4] = { 0, 0, 0, 1 }, s0[3] = { 1, 1, 1 };
    memcpy(p.t, n.has_translation ? n.translation : t0, sizeof(p.t));
    memcpy(p.r, n.has_rotation ? n.rotation : r0, sizeof(p.r));
    memcpy(p.s, n.has_scale ? n.scale : s0, sizeof(p.s));
  }

  const cgltf_skin& skin = gData->skins[0];
  gInvBind.resize(skin.joints_count);
  for (size_t j = 0; j < skin.joints_count; j++) cgltf_accessor_read_float(skin.inverse_bind_matrices, j, gInvBind[j].m, 16);

  const cgltf_mesh& mesh = gData->meshes[0];
  for (size_t pi = 0; pi < mesh.primitives_count; pi++) {
    const cgltf_primitive& pr = mesh.primitives[pi];
    const cgltf_accessor *pos = nullptr, *jnt = nullptr, *wgt = nullptr;
    for (size_t a = 0; a < pr.attributes_count; a++) {
      if (pr.attributes[a].type == cgltf_attribute_type_position) pos = pr.attributes[a].data;
      if (pr.attributes[a].type == cgltf_attribute_type_joints && pr.attributes[a].index == 0) jnt = pr.attributes[a].data;
      if (pr.attributes[a].type == cgltf_attribute_type_weights && pr.attributes[a].index == 0) wgt = pr.attributes[a].data;
    }
    if (!pos || !jnt || !wgt || !pr.indices) continue;
    const uint32_t base = (uint32_t)(gPos.size() / 3);
    for (size_t v = 0; v < pos->count; v++) {
      float p[3], w[4];
      cgltf_uint j[4];
      cgltf_accessor_read_float(pos, v, p, 3);
      cgltf_accessor_read_uint(jnt, v, j, 4);
      cgltf_accessor_read_float(wgt, v, w, 4);
      for (int k = 0; k < 3; k++) gPos.push_back(p[k]);
      for (int k = 0; k < 4; k++) { gJoint.push_back((uint16_t)j[k]); gWeight.push_back(w[k]); }
    }
    for (size_t i = 0; i < pr.indices->count; i++) gTri.push_back(base + (uint32_t)cgltf_accessor_read_index(pr.indices, i));
  }

  // Which way the model faces: its toes are in front of its heels
  std::vector<M4> g;
  computeGlobals(gRest, g);
  int foot = -1, toe = -1;
  for (size_t i = 0; i < gData->nodes_count; i++) {
    const char* nm = gData->nodes[i].name ? gData->nodes[i].name : "";
    if (!strcmp(nm, "DEF-foot.L")) foot = (int)i;
    if (!strcmp(nm, "DEF-toe.L")) toe = (int)i;
  }
  if (foot >= 0 && toe >= 0) gForward = g[toe].m[14] > g[foot].m[14] ? 1.0f : -1.0f;

  // Regions: by each triangle's strongest bone; the upper and back part of
  // the head is hair
  const int nv = (int)(gPos.size() / 3);
  std::vector<uint8_t> vreg(nv);
  float hy0 = 1e9f, hy1 = -1e9f, hz0 = 1e9f, hz1 = -1e9f;
  std::vector<char> isHead(nv, 0);
  for (int v = 0; v < nv; v++) {
    int best = 0;
    for (int k = 1; k < 4; k++) if (gWeight[v * 4 + k] > gWeight[v * 4 + best]) best = k;
    const cgltf_node* jn = skin.joints[gJoint[v * 4 + best]];
    vreg[v] = (uint8_t)regionOfJoint(jn->name);
    if (jn->name && strstr(jn->name, "head")) {
      isHead[v] = 1;
      hy0 = std::min(hy0, gPos[v * 3 + 1]); hy1 = std::max(hy1, gPos[v * 3 + 1]);
      hz0 = std::min(hz0, gPos[v * 3 + 2]); hz1 = std::max(hz1, gPos[v * 3 + 2]);
    }
  }
  for (int v = 0; v < nv; v++) {
    if (!isHead[v]) continue;
    const float y = (gPos[v * 3 + 1] - hy0) / std::max(hy1 - hy0, 1e-4f);
    const float back = ((gPos[v * 3 + 2] - (hz0 + hz1) * 0.5f) * -gForward) / std::max((hz1 - hz0) * 0.5f, 1e-4f);
    if (y > 0.55f || (back > 0.25f && y > 0.25f)) vreg[v] = R_HAIR;
  }
  for (size_t t = 0; t < gTri.size(); t += 3) {
    // the most common region of the three corners
    const uint8_t a = vreg[gTri[t]], b = vreg[gTri[t + 1]], c = vreg[gTri[t + 2]];
    gRegion.push_back(b == c ? b : a);
  }
  printf("model: %d vertices, %d triangles, %zu joints, faces %s\n", nv, (int)(gTri.size() / 3),
         skin.joints_count, gForward > 0 ? "+Z" : "-Z");
  return true;
}

static const cgltf_animation* findClip(const char* name) {
  for (size_t i = 0; i < gData->animations_count; i++)
    if (gData->animations[i].name && !strcmp(gData->animations[i].name, name)) return &gData->animations[i];
  return nullptr;
}

static float clipLength(const cgltf_animation* a) {
  float len = 0;
  for (size_t s = 0; s < a->samplers_count; s++) {
    const cgltf_accessor* in = a->samplers[s].input;
    float t;
    cgltf_accessor_read_float(in, in->count - 1, &t, 1);
    len = std::max(len, t);
  }
  return len;
}

static void sampleClip(const cgltf_animation* a, float time, std::vector<Pose>& pose) {
  pose = gRest;
  for (size_t c = 0; c < a->channels_count; c++) {
    const cgltf_animation_channel& ch = a->channels[c];
    const int node = nodeIndex(ch.target_node);
    if (node < 0) continue;
    const cgltf_animation_sampler& sm = *ch.sampler;
    const size_t n = sm.input->count;
    size_t k = 0;
    float t0 = 0, t1 = 0;
    for (k = 0; k + 1 < n; k++) {
      cgltf_accessor_read_float(sm.input, k + 1, &t1, 1);
      if (t1 > time) break;
    }
    cgltf_accessor_read_float(sm.input, k, &t0, 1);
    const size_t k1 = std::min(k + 1, n - 1);
    cgltf_accessor_read_float(sm.input, k1, &t1, 1);
    float u = (t1 > t0) ? (time - t0) / (t1 - t0) : 0.0f;
    u = std::max(0.0f, std::min(1.0f, u));
    if (sm.interpolation == cgltf_interpolation_type_step) u = 0.0f;
    const bool cubic = sm.interpolation == cgltf_interpolation_type_cubic_spline;
    const int comps = ch.target_path == cgltf_animation_path_type_rotation ? 4 : 3;
    float va[4], vb[4];
    cgltf_accessor_read_float(sm.output, cubic ? k * 3 + 1 : k, va, comps);
    cgltf_accessor_read_float(sm.output, cubic ? k1 * 3 + 1 : k1, vb, comps);
    Pose& p = pose[node];
    switch (ch.target_path) {
      case cgltf_animation_path_type_translation:
        for (int i = 0; i < 3; i++) p.t[i] = va[i] + (vb[i] - va[i]) * u;
        break;
      case cgltf_animation_path_type_rotation:
        slerp(va, vb, u, p.r);
        break;
      case cgltf_animation_path_type_scale:
        for (int i = 0; i < 3; i++) p.s[i] = va[i] + (vb[i] - va[i]) * u;
        break;
      default: break;
    }
  }
}

// Skinned positions (model space) for a pose
static void skin(const std::vector<Pose>& pose, std::vector<float>& out) {
  std::vector<M4> g;
  computeGlobals(pose, g);
  const cgltf_skin& sk = gData->skins[0];
  std::vector<M4> jm(sk.joints_count);
  for (size_t j = 0; j < sk.joints_count; j++) jm[j] = mul(g[nodeIndex(sk.joints[j])], gInvBind[j]);
  const int nv = (int)(gPos.size() / 3);
  out.assign(nv * 3, 0.0f);
  for (int v = 0; v < nv; v++)
    for (int k = 0; k < 4; k++) {
      const float w = gWeight[v * 4 + k];
      if (w <= 0) continue;
      float p[3];
      xform(jm[gJoint[v * 4 + k]], &gPos[v * 3], p);
      for (int i = 0; i < 3; i++) out[v * 3 + i] += p[i] * w;
    }
}

// ═══════════════════════════════════════════════════════════════
//  RENDER ONE FRAME
// ═══════════════════════════════════════════════════════════════
struct Frame { int x, y, w, h; std::vector<uint8_t> px; };   // trimmed, column-major

static Frame render(const std::vector<float>& P, int dir) {
  // model -> view: turn about Y, mirror x (the view is x right, y up, z away),
  // then look down PITCH_DEG
  const float a = -dir * (float)M_PI / 4.0f + (gForward > 0 ? 0.0f : (float)M_PI);
  const float ca = cosf(a), sa = sinf(a);
  const float pb = PITCH_DEG * (float)M_PI / 180.0f, cb = cosf(pb), sb = sinf(pb);
  const int nv = (int)(P.size() / 3);
  std::vector<float> V(nv * 3);
  for (int v = 0; v < nv; v++) {
    const float x = P[v * 3], y = P[v * 3 + 1], z = P[v * 3 + 2];
    const float rx = -(x * ca + z * sa), rz = -x * sa + z * ca;   // rotate about Y, mirror x
    V[v * 3] = FOOT_X + rx * PPM;                                  // screen x
    V[v * 3 + 1] = FOOT_Y - (y * cb + rz * sb) * PPM;              // screen y (up: y and depth)
    V[v * 3 + 2] = -y * sb + rz * cb;                              // depth along the view
  }
  static float zbuf[CELL_W * CELL_H];
  static uint8_t img[CELL_W * CELL_H];
  for (int i = 0; i < CELL_W * CELL_H; i++) { zbuf[i] = 1e9f; img[i] = 0; }
  float L[3] = { -0.5f, 0.65f, -0.55f };
  const float ll = 1.0f / sqrtf(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
  for (float& c : L) c *= ll;

  for (size_t t = 0; t < gTri.size(); t += 3) {
    const float* p0 = &V[gTri[t] * 3];
    const float* p1 = &V[gTri[t + 1] * 3];
    const float* p2 = &V[gTri[t + 2] * 3];
    // light: the face normal in view space (screen y points down: flip it)
    const float ux = p1[0] - p0[0], uy = -(p1[1] - p0[1]), uz = p1[2] - p0[2];
    const float vx = p2[0] - p0[0], vy = -(p2[1] - p0[1]), vz = p2[2] - p0[2];
    float n[3] = { uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx };
    const float nl = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (nl < 1e-9f) continue;
    for (float& c : n) c /= nl;
    if (n[2] > 0) for (float& c : n) c = -c;                       // face the viewer
    const float diff = std::max(0.0f, n[0] * L[0] + n[1] * L[1] + n[2] * L[2]);
    const int shade = std::max(0, std::min(SHADES - 1, (int)((0.28f + 0.8f * diff) * SHADES)));
    const uint8_t col = (uint8_t)(1 + gRegion[t / 3] * SHADES + shade);

    const float area = (p1[0] - p0[0]) * (p2[1] - p0[1]) - (p1[1] - p0[1]) * (p2[0] - p0[0]);
    if (fabsf(area) < 1e-6f) continue;
    const int x0 = std::max(0, (int)floorf(std::min({ p0[0], p1[0], p2[0] })));
    const int x1 = std::min(CELL_W - 1, (int)ceilf(std::max({ p0[0], p1[0], p2[0] })));
    const int y0 = std::max(0, (int)floorf(std::min({ p0[1], p1[1], p2[1] })));
    const int y1 = std::min(CELL_H - 1, (int)ceilf(std::max({ p0[1], p1[1], p2[1] })));
    for (int y = y0; y <= y1; y++)
      for (int x = x0; x <= x1; x++) {
        const float px = x + 0.5f, py = y + 0.5f;
        float w0 = (p1[0] - px) * (p2[1] - py) - (p1[1] - py) * (p2[0] - px);
        float w1 = (p2[0] - px) * (p0[1] - py) - (p2[1] - py) * (p0[0] - px);
        float w2 = (p0[0] - px) * (p1[1] - py) - (p0[1] - py) * (p1[0] - px);
        if (area < 0) { w0 = -w0; w1 = -w1; w2 = -w2; }
        if (w0 < 0 || w1 < 0 || w2 < 0) continue;
        const float s = fabsf(area);
        const float z = (w0 * p0[2] + w1 * p1[2] + w2 * p2[2]) / s;
        if (z >= zbuf[y * CELL_W + x]) continue;
        zbuf[y * CELL_W + x] = z;
        img[y * CELL_W + x] = col;
      }
  }

  // A dark rim where the figure meets the background (reads better small)
  static uint8_t out[CELL_W * CELL_H];
  memcpy(out, img, sizeof(out));
  for (int y = 0; y < CELL_H; y++)
    for (int x = 0; x < CELL_W; x++) {
      const uint8_t c = img[y * CELL_W + x];
      if (!c) continue;
      const bool edge = x == 0 || y == 0 || x == CELL_W - 1 || y == CELL_H - 1 || !img[y * CELL_W + x - 1] ||
                        !img[y * CELL_W + x + 1] || !img[(y - 1) * CELL_W + x] || !img[(y + 1) * CELL_W + x];
      if (edge) {
        const int region = (c - 1) / SHADES, shade = (c - 1) % SHADES;
        out[y * CELL_W + x] = (uint8_t)(1 + region * SHADES + std::max(0, shade - 2));
      }
    }

  // trim to the figure
  int bx0 = CELL_W, by0 = CELL_H, bx1 = -1, by1 = -1;
  for (int y = 0; y < CELL_H; y++)
    for (int x = 0; x < CELL_W; x++)
      if (out[y * CELL_W + x]) { bx0 = std::min(bx0, x); bx1 = std::max(bx1, x); by0 = std::min(by0, y); by1 = std::max(by1, y); }
  Frame f;
  if (bx1 < 0) { f.x = f.y = 0; f.w = f.h = 1; f.px.assign(1, 0); return f; }
  f.x = bx0; f.y = by0; f.w = bx1 - bx0 + 1; f.h = by1 - by0 + 1;
  for (int x = bx0; x <= bx1; x++)
    for (int y = by0; y <= by1; y++) f.px.push_back(out[y * CELL_W + x]);
  return f;
}

// ═══════════════════════════════════════════════════════════════
//  MAIN
// ═══════════════════════════════════════════════════════════════
int main(int argc, char** argv) {
  if (argc < 3) { fprintf(stderr, "usage: baker model.glb out.h [preview.ppm]\n"); return 1; }
  if (!loadModel(argv[1])) { fprintf(stderr, "cannot load %s\n", argv[1]); return 1; }

  std::vector<Frame> frames;               // index (animFirst + f) * DIRS + dir
  int first[NUM_ANIMS], count[NUM_ANIMS], total = 0;
  for (int a = 0; a < NUM_ANIMS; a++) {
    const cgltf_animation* clip = findClip(kAnims[a].clip);
    if (!clip) { fprintf(stderr, "no clip %s\n", kAnims[a].clip); return 1; }
    const float len = clipLength(clip);
    first[a] = total;
    count[a] = kAnims[a].frames;
    for (int f = 0; f < kAnims[a].frames; f++) {
      const int n = kAnims[a].frames;
      const float t = kAnims[a].loop ? len * f / n : (n > 1 ? len * f / (n - 1) : len * 0.5f);
      std::vector<Pose> pose;
      sampleClip(clip, std::min(t, len), pose);
      std::vector<float> P;
      skin(pose, P);
      for (int d = 0; d < DIRS; d++) frames.push_back(render(P, d));
      total++;
    }
    printf("%-6s %-20s %d frames, %.2f s\n", kAnims[a].id, kAnims[a].clip, kAnims[a].frames, len);
  }

  // ---- the header ----
  FILE* h = fopen(argv[2], "w");
  if (!h) return 1;
  size_t bytes = 0;
  for (auto& f : frames) bytes += f.px.size();
  fprintf(h, "#pragma once\n");
  fprintf(h, "// Generated by tools/sprite_baker from the CC0 Universal Animation Library\n");
  fprintf(h, "// (Quaternius). Do not edit: run tools/bake_people.py.\n");
  fprintf(h, "// %d poses x %d directions = %zu frames, %zu bytes of pixels.\n\n", total, DIRS, frames.size(), bytes);
  fprintf(h, "#include <stdint.h>\n\n");
  fprintf(h, "#define PS_DIRS %d\n#define PS_REGIONS %d\n#define PS_SHADES %d\n", DIRS, NUM_REGIONS, SHADES);
  fprintf(h, "#define PS_FOOT_X %d\n#define PS_FOOT_Y %d\n#define PS_PPM %.1ff   // pixels per metre\n\n", FOOT_X, FOOT_Y, PPM);
  {
    // Where the chest lies at the end of the death clip, in the person's own
    // frame (metres forward and to the right of where they stood): for the
    // blood pool and the shadow, and to make bodies fall away from a shot
    const cgltf_animation* clip = findClip("Death01");
    std::vector<Pose> pose;
    sampleClip(clip, clipLength(clip), pose);
    std::vector<M4> g;
    computeGlobals(pose, g);
    float f = 0, r = 0;
    for (size_t i = 0; i < gData->nodes_count; i++)
      if (gData->nodes[i].name && !strcmp(gData->nodes[i].name, "DEF-spine.003")) {
        f = g[i].m[14] * gForward;          // the model's forward is +-Z...
        r = -g[i].m[12] * gForward;         // ...and its right hand side -+X
      }
    fprintf(h, "// the chest at the end of the death clip (m, in the person's frame)\n");
    fprintf(h, "#define PS_DEATH_CHEST_F %.2ff\n#define PS_DEATH_CHEST_R %.2ff\n\n", f, r);
    printf("death: chest ends %.2f m forward, %.2f m right\n", f, r);
  }
  fprintf(h, "// pixel = 1 + region * PS_SHADES + shade; regions:");
  for (int r = 0; r < NUM_REGIONS; r++) fprintf(h, " %s", kRegionNames[r]);
  fprintf(h, "\nenum PsAnim { ");
  for (int a = 0; a < NUM_ANIMS; a++) fprintf(h, "PA_%s, ", kAnims[a].id);
  fprintf(h, "PA_COUNT };\n");
  fprintf(h, "static const uint8_t ps_animFirst[PA_COUNT] = { ");
  for (int a = 0; a < NUM_ANIMS; a++) fprintf(h, "%d, ", first[a]);
  fprintf(h, "};\nstatic const uint8_t ps_animFrames[PA_COUNT] = { ");
  for (int a = 0; a < NUM_ANIMS; a++) fprintf(h, "%d, ", count[a]);
  fprintf(h, "};\n\n");
  fprintf(h, "// frame (ps_animFirst[a] + f) * PS_DIRS + dir: trimmed rectangle in the cell\n");
  fprintf(h, "// (foot at PS_FOOT_X, PS_FOOT_Y) and where its columns start in ps_pixels\n");
  fprintf(h, "struct PsFrame { uint8_t x, y, w, h; uint32_t offset; };\n");
  fprintf(h, "static const PsFrame ps_frames[%zu] = {\n", frames.size());
  size_t off = 0;
  for (size_t i = 0; i < frames.size(); i++) {
    fprintf(h, "  { %d, %d, %d, %d, %zu },\n", frames[i].x, frames[i].y, frames[i].w, frames[i].h, off);
    off += frames[i].px.size();
  }
  fprintf(h, "};\n\n// column after column\nstatic const uint8_t ps_pixels[%zu] PROGMEM = {\n", bytes);
  size_t col = 0;
  for (auto& f : frames)
    for (uint8_t p : f.px) {
      fprintf(h, "%d,", p);
      if (++col % 40 == 0) fprintf(h, "\n");
    }
  fprintf(h, "\n};\n");
  fclose(h);
  printf("%zu frames, %zu bytes -> %s\n", frames.size(), bytes, argv[2]);

  // ---- a preview sheet: one row per pose, one column per direction ----
  if (argc > 3) {
    const int W = DIRS * CELL_W, H = total * CELL_H;
    std::vector<uint8_t> rgb(W * H * 3, 40);
    static const uint8_t kCol[NUM_REGIONS][3] = { { 214, 168, 128 }, { 60, 40, 28 }, { 52, 100, 170 },
                                                  { 40, 80, 140 }, { 48, 54, 70 }, { 30, 30, 30 } };
    for (int fi = 0; fi < total; fi++)
      for (int d = 0; d < DIRS; d++) {
        const Frame& f = frames[fi * DIRS + d];
        for (int x = 0; x < f.w; x++)
          for (int y = 0; y < f.h; y++) {
            const uint8_t c = f.px[x * f.h + y];
            if (!c) continue;
            const int r = (c - 1) / SHADES, s = (c - 1) % SHADES;
            const float k = 0.35f + 0.75f * s / (SHADES - 1);
            const int X = d * CELL_W + f.x + x, Y = fi * CELL_H + f.y + y;
            for (int i = 0; i < 3; i++) rgb[(Y * W + X) * 3 + i] = (uint8_t)std::min(255.0f, kCol[r][i] * k);
          }
      }
    FILE* p = fopen(argv[3], "wb");
    fprintf(p, "P6\n%d %d\n255\n", W, H);
    fwrite(rgb.data(), 1, rgb.size(), p);
    fclose(p);
  }
  return 0;
}
