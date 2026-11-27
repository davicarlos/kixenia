/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/avatar_wx.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <system_error>
#include <vector>

#include <wx/bitmap.h>
#include <wx/brush.h>
#include <wx/dcmemory.h>
#include <wx/graphics.h>
#include <wx/image.h>
#include <wx/pen.h>

#include "third_party/fmt/include/fmt/format.h"
#include "third_party/tomlplusplus/toml.hpp"
#include "xenia/base/filesystem.h"
#include "xenia/base/logging.h"
#include "xenia/base/string_util.h"

namespace xe {
namespace ui {

namespace {

constexpr double kPi = 3.14159265358979323846;

wxColour Shade(const wxColour& c, double f) {
  auto ch = [f](unsigned char v) {
    return static_cast<unsigned char>(std::clamp(v * f, 0.0, 255.0));
  };
  return wxColour(ch(c.Red()), ch(c.Green()), ch(c.Blue()));
}

// ---------------------------------------------------------------------------
// Maths
// ---------------------------------------------------------------------------

struct V3 {
  double x = 0, y = 0, z = 0;
  V3() = default;
  V3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
  V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
  V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
  V3 operator*(double s) const { return {x * s, y * s, z * s}; }
  V3 operator-() const { return {-x, -y, -z}; }
};
double Dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(const V3& a, const V3& b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
V3 Mul(const V3& a, const V3& b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
V3 Normalize(const V3& v) {
  const double l = std::sqrt(Dot(v, v));
  return l > 1e-12 ? v * (1.0 / l) : V3(0, 1, 0);
}

struct Mat3 {
  double m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  V3 operator*(const V3& v) const {
    return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
            m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
            m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
  }
  Mat3 operator*(const Mat3& o) const {
    Mat3 r;
    for (int i = 0; i < 3; ++i) {
      for (int j = 0; j < 3; ++j) {
        r.m[i][j] = m[i][0] * o.m[0][j] + m[i][1] * o.m[1][j] +
                    m[i][2] * o.m[2][j];
      }
    }
    return r;
  }
};

// Rotation z * y * x, angles in radians.
Mat3 Euler(const V3& a) {
  const double cx = std::cos(a.x), sx = std::sin(a.x);
  const double cy = std::cos(a.y), sy = std::sin(a.y);
  const double cz = std::cos(a.z), sz = std::sin(a.z);
  Mat3 rx, ry, rz;
  rx.m[1][1] = cx, rx.m[1][2] = -sx, rx.m[2][1] = sx, rx.m[2][2] = cx;
  ry.m[0][0] = cy, ry.m[0][2] = sy, ry.m[2][0] = -sy, ry.m[2][2] = cy;
  rz.m[0][0] = cz, rz.m[0][1] = -sz, rz.m[1][0] = sz, rz.m[1][1] = cz;
  return rz * ry * rx;
}

struct Rgb {
  double r = 0, g = 0, b = 0;
};
Rgb ToRgb(const wxColour& c) {
  return {c.Red() / 255.0, c.Green() / 255.0, c.Blue() / 255.0};
}
Rgb Scale(const Rgb& c, double f) {
  return {std::min(1.0, c.r * f), std::min(1.0, c.g * f),
          std::min(1.0, c.b * f)};
}
Rgb Mix(const Rgb& a, const Rgb& b, double t) {
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
wxColour ToColour(const Rgb& c, int alpha = 255) {
  return wxColour((unsigned char)(std::clamp(c.r, 0.0, 1.0) * 255),
                  (unsigned char)(std::clamp(c.g, 0.0, 1.0) * 255),
                  (unsigned char)(std::clamp(c.b, 0.0, 1.0) * 255), alpha);
}

double SignedPow(double v, double e) {
  return std::copysign(std::pow(std::abs(v), e), v);
}

// Repeatable value noise in [0, 1).
double Hash(int x, int y, int seed) {
  uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u +
               uint32_t(seed) * 2147483647u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return double((h ^ (h >> 16)) & 0xFFFFFF) / double(0x1000000);
}

// ---------------------------------------------------------------------------
// Textures. Every texture is generated here: the face is painted per style,
// the materials are small tiling patterns that modulate the part's colour.
// ---------------------------------------------------------------------------

struct Texture {
  int w = 0, h = 0;
  std::vector<Rgb> px;

  // Bilinear; wraps across, clamps down.
  Rgb Sample(double u, double v) const {
    const double fx = (u - std::floor(u)) * w - 0.5;
    const double fy = std::clamp(v, 0.0, 1.0) * h - 0.5;
    const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
    const double tx = fx - x0, ty = fy - y0;
    auto at = [this](int x, int y) -> const Rgb& {
      x = ((x % w) + w) % w;
      y = std::clamp(y, 0, h - 1);
      return px[size_t(y) * w + x];
    };
    const Rgb a = Mix(at(x0, y0), at(x0 + 1, y0), tx);
    const Rgb b = Mix(at(x0, y0 + 1), at(x0 + 1, y0 + 1), tx);
    return Mix(a, b, ty);
  }
};

Texture FromImage(const wxImage& image) {
  Texture t;
  t.w = image.GetWidth();
  t.h = image.GetHeight();
  t.px.resize(size_t(t.w) * t.h);
  const unsigned char* d = image.GetData();
  for (size_t i = 0; i < t.px.size(); ++i) {
    t.px[i] = {d[i * 3] / 255.0, d[i * 3 + 1] / 255.0, d[i * 3 + 2] / 255.0};
  }
  return t;
}

template <typename F>
Texture Pattern(int w, int h, F f) {
  Texture t;
  t.w = w;
  t.h = h;
  t.px.resize(size_t(w) * h);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const double l = f(x, y);
      t.px[size_t(y) * w + x] = {l, l, l};
    }
  }
  return t;
}

// Knitted fabric: rows of small loops.
Texture KnitTexture() {
  return Pattern(64, 64, [](int x, int y) {
    const double loop = 0.5 + 0.5 * std::cos((x % 8) / 8.0 * 2 * kPi);
    const double row = 0.5 + 0.5 * std::sin(y / 64.0 * 2 * kPi * 16);
    return 0.9 + 0.07 * loop * row + 0.04 * Hash(x, y, 1);
  });
}

// Twill: diagonal ribs and a little speckle.
Texture DenimTexture() {
  return Pattern(64, 64, [](int x, int y) {
    const double rib = 0.5 + 0.5 * std::sin((x + y) / 64.0 * 2 * kPi * 12);
    return 0.88 + 0.1 * rib + 0.06 * (Hash(x, y, 2) - 0.5);
  });
}

// Wide bands with the knit inside them.
Texture StripeTexture() {
  const Texture knit = KnitTexture();
  return Pattern(64, 64, [&knit](int x, int y) {
    const double band = (y / 16) % 2 ? 0.7 : 1.02;
    return band * knit.px[size_t(y) * 64 + x].r;
  });
}

Texture LeatherTexture() {
  return Pattern(32, 32, [](int x, int y) {
    return 0.93 + 0.08 * Hash(x / 2, y / 2, 3) + 0.03 * Hash(x, y, 4);
  });
}

// Strands running from the crown down: columns of slightly different shade,
// a sheen band, and a darker edge.
Texture HairTexture() {
  return Pattern(256, 64, [](int x, int y) {
    const double strand =
        0.82 + 0.22 * Hash(x / 2, 0, 5) + 0.08 * Hash(x, y / 4, 6);
    const double v = y / 63.0;
    const double sheen = 0.22 * std::exp(-std::pow((v - 0.35) / 0.12, 2));
    const double edge = 1.0 - 0.25 * std::pow(v, 3);
    return std::min(1.3, strand * edge + sheen);
  });
}

// ---------------------------------------------------------------------------
// Skeleton
// ---------------------------------------------------------------------------

enum Bone : uint8_t {
  kRoot,  // hips
  kChest,
  kHeadBone,
  kArmUpperL,
  kArmLowerL,
  kArmUpperR,
  kArmLowerR,
  kLegUpperL,
  kLegLowerL,
  kLegUpperR,
  kLegLowerR,
  kBoneCount
};
constexpr std::array<int, kBoneCount> kParent = {
    -1,     kRoot,      kChest, kChest,      kArmUpperL, kChest,
    kArmUpperR, kRoot, kLegUpperL, kRoot, kLegUpperR};

// The character faces +z, so its left side is +x.
double SideOf(int bone) {
  switch (bone) {
    case kArmUpperL:
    case kArmLowerL:
    case kLegUpperL:
    case kLegLowerL:
      return 1.0;
    case kArmUpperR:
    case kArmLowerR:
    case kLegUpperR:
    case kLegLowerR:
      return -1.0;
    default:
      return 0.0;
  }
}

// ---------------------------------------------------------------------------
// Meshes
// ---------------------------------------------------------------------------

enum TextureId : int8_t {
  kTexNone = -1,
  kTexFace,
  kTexKnit,
  kTexDenim,
  kTexStripes,
  kTexLeather,
  kTexHair,
  kTexCount
};

struct Vert {
  V3 p, n;
  Rgb c;
  double tu = 0, tv = 0;
  uint8_t bone = kRoot;
};

struct Mesh {
  std::vector<Vert> verts;
  std::vector<uint32_t> tris;
  std::vector<int8_t> tri_tex;
  std::array<Texture, kTexCount> textures;
  std::array<V3, kBoneCount> pivots;

  // Applied to whatever is added next.
  uint8_t bone = kRoot;
  int8_t tex = kTexNone;
  double tu_scale = 1, tv_scale = 1;

  void Use(uint8_t b, int8_t t = kTexNone, double su = 1, double sv = 1) {
    bone = b;
    tex = t;
    tu_scale = su;
    tv_scale = sv;
  }
};

using PosFn = std::function<V3(double u, double v)>;
using InsideFn = std::function<V3(double u, double v)>;
using ColFn = std::function<Rgb(const V3& p)>;
using KeepFn = std::function<bool(const V3& p)>;

ColFn Solid(const Rgb& c) {
  return [c](const V3&) { return c; };
}

// Appends a (u, v) parametric surface as a grid of quads. Texture coordinates
// are (v, u) times the mesh's current scale. Normals come from the surface by
// finite differences, turned away from `inside(u, v)`. Triangles with a vertex
// failing `keep` are dropped.
void AddSurface(Mesh& m, int nu, int nv, const PosFn& pos,
                const InsideFn& inside, const ColFn& colour,
                const KeepFn& keep = nullptr) {
  const uint32_t base = uint32_t(m.verts.size());
  std::vector<uint8_t> kept;
  kept.reserve(size_t(nu + 1) * (nv + 1));
  constexpr double kEps = 1e-3;
  for (int i = 0; i <= nu; ++i) {
    const double u = double(i) / nu;
    const double uu = std::clamp(u, kEps * 2, 1 - kEps * 2);
    for (int j = 0; j <= nv; ++j) {
      const double v = double(j) / nv;
      Vert vert;
      vert.p = pos(u, v);
      const V3 du = pos(uu + kEps, v) - pos(uu - kEps, v);
      const V3 dv = pos(uu, v + kEps) - pos(uu, v - kEps);
      V3 n = Normalize(Cross(du, dv));
      if (Dot(n, vert.p - inside(u, v)) < 0) {
        n = -n;
      }
      vert.n = n;
      vert.c = colour(vert.p);
      vert.tu = v * m.tu_scale;
      vert.tv = u * m.tv_scale;
      vert.bone = m.bone;
      m.verts.push_back(vert);
      kept.push_back(!keep || keep(vert.p));
    }
  }
  auto at = [nv](int i, int j) { return uint32_t(i * (nv + 1) + j); };
  for (int i = 0; i < nu; ++i) {
    for (int j = 0; j < nv; ++j) {
      const uint32_t a = at(i, j), b = at(i + 1, j), c = at(i + 1, j + 1),
                     d = at(i, j + 1);
      for (const auto& t : {std::array<uint32_t, 3>{a, b, c},
                            std::array<uint32_t, 3>{a, c, d}}) {
        if (kept[t[0]] && kept[t[1]] && kept[t[2]]) {
          m.tris.push_back(base + t[0]);
          m.tris.push_back(base + t[1]);
          m.tris.push_back(base + t[2]);
          m.tri_tex.push_back(m.tex);
        }
      }
    }
  }
}

// Superellipsoid (e = 1 is an ellipsoid). `phase` turns where v = 0 lies;
// -pi puts the seam at the back, so a texture's centre faces front.
void Blob(Mesh& m, const V3& c, const V3& r, const ColFn& colour,
          const KeepFn& keep = nullptr, double e1 = 1.0, double e2 = 1.0,
          int nu = 20, int nv = 28, double phase = 0.0) {
  AddSurface(
      m, nu, nv,
      [=](double u, double v) {
        const double th = u * kPi;
        const double ph = v * 2 * kPi + phase;
        const double s = SignedPow(std::sin(th), e1);
        return c + V3(r.x * s * SignedPow(std::sin(ph), e2),
                      r.y * SignedPow(std::cos(th), e1),
                      r.z * s * SignedPow(std::cos(ph), e2));
      },
      [c](double, double) { return c; }, colour, keep);
}

void Ball(Mesh& m, const V3& c, double r, const Rgb& colour, int n = 12) {
  Blob(m, c, V3(r, r, r), Solid(colour), nullptr, 1, 1, n, n + 4);
}

// The top of an ellipsoid down to a polar angle that may vary around it.
// The rim is part of the parametrization, so it is smooth.
void Dome(Mesh& m, const V3& c, const V3& r,
          const std::function<double(double)>& limit, const ColFn& colour,
          int nu = 16, int nv = 40) {
  AddSurface(
      m, nu, nv,
      [=](double u, double v) {
        const double ph = v * 2 * kPi;
        const double th = u * limit(ph);
        return c + V3(r.x * std::sin(th) * std::sin(ph), r.y * std::cos(th),
                      r.z * std::sin(th) * std::cos(ph));
      },
      [c](double, double) { return c; }, colour);
}

// A tapered tube from a to b with round ends.
void Limb(Mesh& m, const V3& a, const V3& b, double ra, double rb,
          const Rgb& colour, int nv = 16) {
  const V3 axis = Normalize(b - a);
  const V3 helper = std::abs(axis.y) < 0.9 ? V3(0, 1, 0) : V3(1, 0, 0);
  const V3 e1 = Normalize(Cross(axis, helper));
  const V3 e2 = Cross(axis, e1);
  AddSurface(
      m, 6, nv,
      [=](double u, double v) {
        const double r = ra + (rb - ra) * u;
        const double ph = v * 2 * kPi;
        return a + (b - a) * u + (e1 * std::cos(ph) + e2 * std::sin(ph)) * r;
      },
      [=](double u, double) { return a + (b - a) * u; }, Solid(colour));
  const int n = std::max(8, nv / 2);
  Ball(m, a, ra, colour, n);
  Ball(m, b, rb, colour, n);
}

void Polyline(Mesh& m, const std::vector<V3>& pts, double r,
              const Rgb& colour) {
  for (size_t i = 1; i < pts.size(); ++i) {
    Limb(m, pts[i - 1], pts[i], r, r, colour, 8);
  }
}

// A ring of radii (R1 along e1, R2 along axis x e1) and tube radius r.
void Ring(Mesh& m, const V3& c, const V3& axis_in, const V3& e1_in, double R1,
          double R2, double r, const Rgb& colour) {
  const V3 axis = Normalize(axis_in);
  const V3 e1 = Normalize(e1_in);
  const V3 e2 = Cross(axis, e1);
  auto centre = [=](double v) {
    const double ph = v * 2 * kPi;
    return c + e1 * (R1 * std::cos(ph)) + e2 * (R2 * std::sin(ph));
  };
  AddSurface(
      m, 10, 36,
      [=](double u, double v) {
        const double ph = v * 2 * kPi;
        const V3 radial =
            Normalize(e1 * (std::cos(ph) / R1) + e2 * (std::sin(ph) / R2));
        const double th = u * 2 * kPi;
        return centre(v) + (radial * std::cos(th) + axis * std::sin(th)) * r;
      },
      [=](double, double v) { return centre(v); }, Solid(colour));
}

// ---------------------------------------------------------------------------
// The character, at average height and weight. Units are roughly metres,
// stylized: a big round head on a short body. Feet at y = 0, facing +z.
// ---------------------------------------------------------------------------

const V3 kHead(0, 1.70, 0);
const V3 kHeadR(0.25, 0.265, 0.235);
constexpr double kHipY = 0.84;
constexpr double kNeckY = 1.42;
constexpr double kEyeY = 1.712;
constexpr double kMouthY = 1.6;

double FaceZ(double x, double y) {
  const double dx = x / kHeadR.x;
  const double dy = (y - kHead.y) / kHeadR.y;
  return kHead.z + kHeadR.z * std::sqrt(std::max(0.0, 1 - dx * dx - dy * dy));
}

// Where a point on the front of the head lands in the face texture, which
// wraps the head blob with its centre facing front (phase -pi).
wxPoint2DDouble FaceTexel(double x, double y, int w, int h) {
  const double cy = std::clamp((y - kHead.y) / kHeadR.y, -1.0, 1.0);
  const double th = std::acos(cy);
  const double s = std::max(1e-6, std::sin(th));
  const double ph = std::asin(std::clamp(x / (kHeadR.x * s), -1.0, 1.0));
  return {(0.5 + ph / (2 * kPi)) * w, th / kPi * h};
}

using Points = std::vector<std::pair<double, double>>;

// Paints the face: blush, eyes, brows and mouth, as shapes laid out on the
// head's surface and mapped into texture space.
Texture PaintFace(const AvatarStyle& s) {
  constexpr int kW = 512, kH = 256;
  wxBitmap bitmap(kW, kH, 24);
  {
    wxMemoryDC dc(bitmap);
    dc.SetBackground(wxBrush(s.skin));
    dc.Clear();
    std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
    gc->SetAntialiasMode(wxANTIALIAS_DEFAULT);
    const double unit = 315.0;  // texels per surface unit, roughly

    auto path_of = [&](const Points& pts, bool close) {
      auto path = gc->CreatePath();
      for (size_t i = 0; i < pts.size(); ++i) {
        const auto t = FaceTexel(pts[i].first, pts[i].second, kW, kH);
        if (i == 0) {
          path.MoveToPoint(t);
        } else {
          path.AddLineToPoint(t);
        }
      }
      if (close) {
        path.CloseSubpath();
      }
      return path;
    };
    auto ellipse = [](double cx, double cy, double rx, double ry,
                      double a0 = 0, double a1 = 2 * kPi, int n = 40) {
      Points pts;
      for (int i = 0; i <= n; ++i) {
        const double a = a0 + (a1 - a0) * i / n;
        pts.emplace_back(cx + rx * std::cos(a), cy + ry * std::sin(a));
      }
      return pts;
    };
    auto fill = [&](const Points& pts, const wxColour& c) {
      gc->SetPen(*wxTRANSPARENT_PEN);
      gc->SetBrush(gc->CreateBrush(wxBrush(c)));
      gc->FillPath(path_of(pts, true));
    };
    auto stroke = [&](const Points& pts, const wxColour& c, double width) {
      wxGraphicsPenInfo info(c);
      info.Width(width * unit).Cap(wxCAP_ROUND).Join(wxJOIN_ROUND);
      gc->SetPen(gc->CreatePen(info));
      gc->SetBrush(*wxTRANSPARENT_BRUSH);
      gc->StrokePath(path_of(pts, false));
    };

    const Rgb skin = ToRgb(s.skin);
    const wxColour ink(28, 22, 26);
    const wxColour lid = ToColour(Scale(skin, 0.78));

    // Blush.
    for (double side : {-1.0, 1.0}) {
      const auto t = FaceTexel(0.125 * side, 1.64, kW, kH);
      gc->SetPen(*wxTRANSPARENT_PEN);
      gc->SetBrush(gc->CreateRadialGradientBrush(
          t.m_x, t.m_y, t.m_x, t.m_y, 0.05 * unit, wxColour(235, 120, 120, 80),
          wxColour(235, 120, 120, 0)));
      gc->DrawEllipse(t.m_x - 0.05 * unit, t.m_y - 0.05 * unit, 0.1 * unit,
                      0.1 * unit);
    }

    // Eyes. Texture y grows downwards, so "up" on the face is +y here too:
    // the mapping takes care of it through the polar angle.
    for (double side : {-1.0, 1.0}) {
      const double x = 0.085 * side;
      const double y = kEyeY;
      if (s.eyes == AvatarStyle::Eyes::kHappy) {
        stroke(ellipse(x, y - 0.012, 0.042, 0.03, 0, kPi, 20), ink, 0.012);
        continue;
      }
      const double iris_y =
          s.eyes == AvatarStyle::Eyes::kSleepy ? y - 0.012 : y - 0.004;
      fill(ellipse(x, y, 0.046, 0.054), wxColour(250, 250, 248));
      // Iris, darker at the top, then pupil and two catchlights.
      const auto ti = FaceTexel(x, iris_y, kW, kH);
      const Rgb eye = ToRgb(s.eye_colour);
      gc->SetPen(*wxTRANSPARENT_PEN);
      gc->SetBrush(gc->CreateLinearGradientBrush(
          ti.m_x, ti.m_y - 0.032 * unit, ti.m_x, ti.m_y + 0.032 * unit,
          ToColour(Scale(eye, 0.6)), ToColour(Scale(eye, 1.25))));
      gc->FillPath(path_of(ellipse(x, iris_y, 0.031, 0.034), true));
      fill(ellipse(x, iris_y, 0.015, 0.016), ink);
      fill(ellipse(x + 0.011 * side, iris_y + 0.013, 0.008, 0.008),
           wxColour(255, 255, 255));
      fill(ellipse(x - 0.009 * side, iris_y - 0.012, 0.004, 0.004),
           wxColour(255, 255, 255, 200));
      if (s.eyes == AvatarStyle::Eyes::kSleepy) {
        // Heavy lid over the upper half, with its edge drawn.
        fill(ellipse(x, y, 0.05, 0.058, 0, kPi, 24), lid);
        stroke({{x - 0.05, y - 0.002}, {x + 0.05, y - 0.002}}, ink, 0.01);
      } else {
        // Upper lash line over the top of the eye.
        stroke(ellipse(x, y, 0.047, 0.055, 0.1 * kPi, 0.9 * kPi, 20), ink,
               0.011);
      }
    }

    // Brows.
    const wxColour brow = s.hair == AvatarStyle::Hair::kBald
                              ? ToColour(Scale(skin, 0.5))
                              : s.hair_colour;
    double brow_width = 0.016, brow_arch = 0.012;
    switch (s.brows) {
      case AvatarStyle::Brows::kThick:
        brow_width = 0.026;
        brow_arch = 0.008;
        break;
      case AvatarStyle::Brows::kArched:
        brow_width = 0.013;
        brow_arch = 0.026;
        break;
      case AvatarStyle::Brows::kThin:
        brow_width = 0.008;
        brow_arch = 0.012;
        break;
      default:
        break;
    }
    for (double side : {-1.0, 1.0}) {
      Points pts;
      for (int t = 0; t <= 10; ++t) {
        const double f = t / 10.0;
        pts.emplace_back(0.085 * side + side * (-0.048 + 0.096 * f),
                         kEyeY + 0.078 + brow_arch * std::sin(kPi * f) -
                             0.006 * f);
      }
      stroke(pts, brow, brow_width);
    }

    // Mouth.
    const wxColour lip =
        ToColour(Mix(Scale(skin, 0.6), Rgb{0.7, 0.2, 0.24}, 0.45));
    switch (s.mouth) {
      case AvatarStyle::Mouth::kGrin: {
        Points open;
        open.emplace_back(-0.058, kMouthY + 0.01);
        open.emplace_back(0.058, kMouthY + 0.01);
        for (int t = 0; t <= 20; ++t) {
          const double a = kPi * t / 20;
          open.emplace_back(0.058 * std::cos(a),
                            kMouthY + 0.01 - 0.048 * std::sin(a));
        }
        fill(open, wxColour(110, 28, 38));
        fill(ellipse(0, kMouthY - 0.028, 0.03, 0.014), wxColour(214, 92, 104));
        fill({{-0.05, kMouthY + 0.01},
              {0.05, kMouthY + 0.01},
              {0.046, kMouthY - 0.004},
              {-0.046, kMouthY - 0.004}},
             wxColour(250, 250, 246));
        break;
      }
      case AvatarStyle::Mouth::kNeutral:
        stroke({{-0.04, kMouthY + 0.002},
                {-0.02, kMouthY},
                {0.02, kMouthY},
                {0.04, kMouthY + 0.002}},
               lip, 0.012);
        break;
      default: {
        Points pts;
        for (int t = 0; t <= 16; ++t) {
          const double a = kPi + kPi * t / 16;
          pts.emplace_back(0.058 * std::cos(a),
                           kMouthY + 0.012 + 0.026 * std::sin(a));
        }
        stroke(pts, lip, 0.013);
        break;
      }
    }
  }
  return FromImage(bitmap.ConvertToImage());
}

Mesh BuildAvatar(const AvatarStyle& s) {
  Mesh m;
  m.textures[kTexFace] = PaintFace(s);
  m.textures[kTexKnit] = KnitTexture();
  m.textures[kTexDenim] = DenimTexture();
  m.textures[kTexStripes] = StripeTexture();
  m.textures[kTexLeather] = LeatherTexture();
  m.textures[kTexHair] = HairTexture();

  const Rgb skin = ToRgb(s.skin);
  const Rgb skin_dark = Scale(skin, 0.86);
  const Rgb hair = ToRgb(s.hair_colour);
  const Rgb top = ToRgb(s.top_colour);
  const Rgb top_dark = Scale(top, 0.72);
  const Rgb bottom = ToRgb(s.bottom_colour);
  const Rgb shoe = ToRgb(s.shoe_colour);
  const Rgb acc = ToRgb(s.accessory_colour);
  const Rgb white{1, 1, 1};

  double w = 1.0;
  if (s.body == AvatarStyle::Body::kSlim) {
    w = 0.84;
  } else if (s.body == AvatarStyle::Body::kBroad) {
    w = 1.2;
  }
  const double leg_x = 0.1 * std::sqrt(w);
  const double sx = 0.23 * w + 0.035;

  m.pivots[kRoot] = V3(0, kHipY, 0);
  m.pivots[kChest] = V3(0, 0.95, 0);
  m.pivots[kHeadBone] = V3(0, kNeckY, 0);
  for (double side : {-1.0, 1.0}) {
    const bool left = side > 0;
    m.pivots[left ? kArmUpperL : kArmUpperR] = V3(sx * side, 1.31, 0);
    m.pivots[left ? kArmLowerL : kArmLowerR] =
        V3((sx + 0.06) * side, 1.06, 0.02);
    m.pivots[left ? kLegUpperL : kLegUpperR] = V3(leg_x * side, kHipY, 0);
    m.pivots[left ? kLegLowerL : kLegLowerR] =
        V3(leg_x * 0.96 * side, 0.46, 0.01);
  }

  // Legs and shoes.
  for (double side : {-1.0, 1.0}) {
    const bool left = side > 0;
    const double x = leg_x * side;
    m.Use(left ? kLegUpperL : kLegUpperR, kTexDenim, 3, 2);
    Limb(m, V3(x, 0.84, 0), V3(x * 0.96, 0.46, 0.01), 0.088 * std::sqrt(w),
         0.072, bottom);
    m.Use(left ? kLegLowerL : kLegLowerR, kTexDenim, 3, 2);
    Limb(m, V3(x * 0.96, 0.46, 0.01), V3(x * 0.94, 0.13, 0), 0.072, 0.062,
         bottom);
    m.Use(left ? kLegLowerL : kLegLowerR, kTexLeather, 2, 2);
    const Rgb sole = Scale(shoe, 0.62);
    Blob(m, V3(x * 0.95, 0.065, 0.045), V3(0.078, 0.065, 0.135),
         [shoe, sole](const V3& p) { return p.y < 0.03 ? sole : shoe; },
         nullptr, 0.6, 0.8, 14, 20);
  }
  m.Use(kRoot, kTexDenim, 6, 2);
  Blob(m, V3(0, 0.84, 0), V3(0.205 * w, 0.11, 0.13), Solid(bottom), nullptr,
       0.8, 0.9);

  // Torso.
  ColFn top_fn = Solid(top);
  int8_t top_tex = kTexKnit;
  if (s.top == AvatarStyle::Top::kStriped) {
    top_tex = kTexStripes;
  } else if (s.top == AvatarStyle::Top::kJacket) {
    top_fn = [top](const V3& p) {
      return (p.z > 0 && std::abs(p.x) < 0.055) ? Rgb{0.93, 0.93, 0.92} : top;
    };
  }
  m.Use(kChest, top_tex, 8, top_tex == kTexStripes ? 3 : 4);
  Blob(m, V3(0, 1.12, 0), V3(0.23 * w, 0.275, 0.145), top_fn, nullptr, 0.75,
       0.85, 22, 30);

  m.Use(kChest, kTexKnit, 6, 2);
  switch (s.top) {
    case AvatarStyle::Top::kHoodie:
      Ring(m, V3(0, 1.375, -0.05), V3(0, 1, 0.25), V3(1, 0, 0), 0.15, 0.12,
           0.055, top_dark);
      Blob(m, V3(0, 0.98, 0.125), V3(0.12 * w, 0.065, 0.03), Solid(top_dark),
           nullptr, 0.5, 0.5, 10, 16);
      m.Use(kChest);
      for (double side : {-1.0, 1.0}) {
        Limb(m, V3(0.04 * side, 1.35, 0.135), V3(0.045 * side, 1.2, 0.145),
             0.008, 0.008, Scale(top, 1.35));
      }
      break;
    case AvatarStyle::Top::kJacket:
      for (double side : {-1.0, 1.0}) {
        Blob(m, V3(0.075 * side, 1.355, 0.1), V3(0.06, 0.05, 0.035),
             Solid(top_dark), nullptr, 0.8, 0.8, 10, 14);
      }
      break;
    default:
      Ring(m, V3(0, 1.385, 0.005), V3(0, 1, 0.15), V3(1, 0, 0), 0.072, 0.066,
           0.014, top_dark);
      break;
  }

  // Arms.
  const bool short_sleeves = s.top == AvatarStyle::Top::kTee ||
                             s.top == AvatarStyle::Top::kStriped;
  for (double side : {-1.0, 1.0}) {
    const bool left = side > 0;
    const uint8_t upper = left ? kArmUpperL : kArmUpperR;
    const uint8_t lower = left ? kArmLowerL : kArmLowerR;
    const V3 shoulder = m.pivots[upper];
    const V3 elbow = m.pivots[lower];
    const V3 wrist((sx + 0.075) * side, 0.84, 0.05);
    m.Use(upper, top_tex, 3, 2);
    Ball(m, shoulder, 0.075, top);
    if (short_sleeves) {
      Limb(m, shoulder, shoulder + (elbow - shoulder) * 0.55, 0.076, 0.07,
           top);
      m.Use(upper);
      Limb(m, shoulder, elbow, 0.058, 0.052, skin);
      m.Use(lower);
      Limb(m, elbow, wrist, 0.052, 0.046, skin);
    } else {
      Limb(m, shoulder, elbow, 0.068, 0.06, top);
      m.Use(lower, top_tex, 3, 2);
      Limb(m, elbow, wrist, 0.06, 0.054, top);
    }
    m.Use(lower);
    Blob(m, wrist + V3(0.005 * side, -0.06, 0.012), V3(0.05, 0.068, 0.048),
         Solid(skin), nullptr, 1, 1, 12, 16);
    // A thumb, so the hand reads as one.
    Ball(m, wrist + V3(-0.012 * side, -0.045, 0.045), 0.02, skin, 8);
  }

  // Neck, head with its painted face, ears, nose.
  m.Use(kHeadBone);
  Limb(m, V3(0, 1.35, 0), V3(0, 1.48, 0), 0.066, 0.06, skin_dark);
  m.Use(kHeadBone, kTexFace, 1, 1);
  Blob(m, kHead, kHeadR, Solid(white), nullptr, 1, 1, 30, 44, -kPi);
  m.Use(kHeadBone);
  for (double side : {-1.0, 1.0}) {
    Blob(m, V3(0.243 * side, 1.69, -0.005), V3(0.035, 0.062, 0.042),
         Solid(skin_dark), nullptr, 1, 1, 10, 12);
  }
  switch (s.nose) {
    case AvatarStyle::Nose::kRound:
      Blob(m, V3(0, 1.662, FaceZ(0, 1.662) - 0.008), V3(0.04, 0.038, 0.038),
           Solid(Scale(skin, 0.97)), nullptr, 1, 1, 12, 14);
      break;
    case AvatarStyle::Nose::kLong:
      Blob(m, V3(0, 1.665, FaceZ(0, 1.665) + 0.004), V3(0.026, 0.05, 0.048),
           Solid(Scale(skin, 0.95)), nullptr, 1, 1, 12, 14);
      break;
    default:
      Blob(m, V3(0, 1.665, FaceZ(0, 1.665) - 0.006), V3(0.028, 0.033, 0.03),
           Solid(Scale(skin, 0.95)), nullptr, 1, 1, 10, 12);
      break;
  }

  // Hair. Under a cap only the part it leaves visible.
  const bool cap = s.accessory == AvatarStyle::Accessory::kCap;
  auto hair_cap = [&](double front_cut) {
    const double front = 0.31 * kPi - (front_cut - 0.1) * 1.2;
    const double back = 0.66 * kPi;
    m.Use(kHeadBone, kTexHair, 3, 1);
    Dome(m, kHead + V3(0, 0.018, -0.006), Mul(kHeadR, V3(1.07, 1.07, 1.08)),
         [front, back](double ph) {
           const double t = std::pow((std::cos(ph) + 1) * 0.5, 1.4);
           return back + (front - back) * t;
         },
         Solid(hair), 18, 44);
  };
  switch (s.hair) {
    case AvatarStyle::Hair::kBald:
      break;
    case AvatarStyle::Hair::kSpiky:
      hair_cap(0.12);
      if (!cap) {
        m.Use(kHeadBone, kTexHair, 1, 1);
        for (int k = 0; k < 9; ++k) {
          const double a = -1.0 + 2.0 * k / 8;
          const double b = (k & 1) ? -0.35 : 0.05;
          const V3 dir = Normalize(V3(a * 0.75, 1.0, b + 0.15));
          const V3 base = kHead + Mul(dir, kHeadR) * 0.9;
          const V3 tip = kHead + Mul(dir, kHeadR) * 1.5 + V3(0, 0.02, 0);
          Limb(m, base, tip, 0.07, 0.006, hair, 10);
        }
      }
      break;
    case AvatarStyle::Hair::kLong:
      hair_cap(0.1);
      m.Use(kHeadBone, kTexHair, 2, 1);
      Blob(m, kHead + V3(0, -0.2, -0.085), V3(0.285, 0.34, 0.17), Solid(hair),
           [](const V3& p) { return p.z < kHead.z + 0.02 && p.y > 1.28; },
           0.9, 1, 20, 28);
      for (double side : {-1.0, 1.0}) {
        Blob(m, V3(0.245 * side, 1.56, 0.03), V3(0.06, 0.2, 0.075),
             Solid(hair), nullptr, 1, 1, 12, 16);
      }
      break;
    case AvatarStyle::Hair::kBun:
      hair_cap(0.1);
      if (!cap) {
        m.Use(kHeadBone, kTexHair, 2, 1);
        Ball(m, kHead + V3(0, 0.25, -0.12), 0.11, hair, 16);
      }
      break;
    case AvatarStyle::Hair::kCurly:
      hair_cap(0.08);
      if (!cap) {
        m.Use(kHeadBone, kTexHair, 1, 1);
        for (int i = 0; i < 9; ++i) {
          for (int j = 0; j < 16; ++j) {
            const double th = kPi * (0.05 + 0.6 * i / 8.0);
            const double ph = 2 * kPi * (j + 0.5 * (i & 1)) / 16;
            const V3 dir(std::sin(th) * std::sin(ph), std::cos(th),
                         std::sin(th) * std::cos(ph));
            const V3 p = kHead + Mul(dir, kHeadR) * 1.06;
            const V3 rel = p - kHead;
            const double t =
                std::clamp(rel.z / kHeadR.z * 0.9 + 0.35, 0.0, 1.0);
            if (rel.y > -0.13 + 0.21 * t) {
              Ball(m, p, 0.058, Scale(hair, (i + j) % 3 ? 1.0 : 0.85), 8);
            }
          }
        }
      }
      break;
    default:  // kShort: the cap and a fringe swept to one side.
      hair_cap(0.12);
      m.Use(kHeadBone, kTexHair, 1, 1);
      Blob(m, kHead + V3(0.04, 0.15, 0.15), V3(0.16, 0.06, 0.085), Solid(hair),
           nullptr, 1, 1, 12, 18);
      break;
  }

  // Accessories.
  m.Use(kHeadBone);
  switch (s.accessory) {
    case AvatarStyle::Accessory::kGlasses: {
      const double zf = FaceZ(0.085, kEyeY) + 0.032;
      for (double side : {-1.0, 1.0}) {
        Ring(m, V3(0.085 * side, kEyeY, zf), V3(0, 0, 1), V3(1, 0, 0), 0.06,
             0.05, 0.01, acc);
        Limb(m, V3(0.145 * side, kEyeY + 0.01, zf - 0.01),
             V3(0.24 * side, kEyeY + 0.015, 0.02), 0.008, 0.008, acc, 8);
      }
      Limb(m, V3(-0.025, kEyeY + 0.012, zf + 0.004),
           V3(0.025, kEyeY + 0.012, zf + 0.004), 0.008, 0.008, acc, 8);
      break;
    }
    case AvatarStyle::Accessory::kCap:
      m.Use(kHeadBone, kTexKnit, 6, 2);
      Dome(m, kHead + V3(0, 0.03, 0), Mul(kHeadR, V3(1.1, 1.08, 1.1)),
           [](double) { return 0.43 * kPi; }, Solid(acc), 14, 40);
      m.Use(kHeadBone);
      Blob(m, kHead + V3(0, 0.085, 0.2), V3(0.2, 0.02, 0.17),
           Solid(Scale(acc, 0.78)),
           [](const V3& p) { return p.z > kHead.z + 0.13; }, 1, 1, 12, 28);
      Ball(m, kHead + V3(0, 0.03 + kHeadR.y * 1.08, 0), 0.025,
           Scale(acc, 1.2), 8);
      break;
    case AvatarStyle::Accessory::kHeadphones: {
      std::vector<V3> band;
      for (int t = 0; t <= 14; ++t) {
        const double a = kPi * t / 14;
        band.emplace_back(0.272 * std::cos(a),
                          kHead.y + 0.02 + 0.3 * std::sin(a), -0.01);
      }
      Polyline(m, band, 0.02, Scale(acc, 0.7));
      for (double side : {-1.0, 1.0}) {
        Blob(m, V3(0.272 * side, 1.69, 0), V3(0.045, 0.078, 0.068), Solid(acc),
             nullptr, 0.6, 0.6, 12, 18);
      }
      break;
    }
    default:
      break;
  }

  // Height and weight, per bone: legs and torso stretch, the body and limbs
  // widen, and what sits on top moves with them. The head keeps its size, as
  // a cartoon head does.
  const double height = std::clamp(s.height, -1.0, 1.0);
  const double wt = std::clamp(s.weight, -1.0, 1.0);
  const double leg_s = 1 + 0.10 * height;
  const double torso_s = 1 + 0.06 * height;
  const double width_s = 1 + 0.16 * wt;
  const double thick_s = 1 + 0.12 * wt;
  const double hip_y = kHipY * leg_s;
  const double sx_new = 0.23 * w * width_s + 0.035;
  struct Affine {
    V3 origin, scale{1, 1, 1}, offset;
  };
  std::array<Affine, kBoneCount> affine;
  affine[kRoot] = {V3(0, kHipY, 0), V3(width_s, torso_s, 1 + 0.1 * wt),
                   V3(0, hip_y, 0)};
  affine[kChest] = {V3(0, kHipY, 0), V3(width_s, torso_s, thick_s),
                    V3(0, hip_y, 0)};
  affine[kHeadBone] = {V3(0, 0, 0), V3(1, 1, 1),
                   V3(0, hip_y + (kNeckY - kHipY) * torso_s - kNeckY, 0)};
  for (int b = kArmUpperL; b <= kArmLowerR; ++b) {
    const double side = SideOf(b);
    affine[b] = {V3(sx * side, kHipY, 0), V3(thick_s, torso_s, thick_s),
                 V3(sx_new * side, hip_y, 0)};
  }
  for (int b = kLegUpperL; b <= kLegLowerR; ++b) {
    const double side = SideOf(b);
    affine[b] = {V3(leg_x * side, 0, 0), V3(thick_s, leg_s, thick_s),
                 V3(leg_x * side * width_s, 0, 0)};
  }
  auto apply = [&](const V3& p, int b) {
    const Affine& a = affine[b];
    return a.offset + Mul(a.scale, p - a.origin);
  };
  for (Vert& v : m.verts) {
    const Affine& a = affine[v.bone];
    v.p = apply(v.p, v.bone);
    v.n =
        Normalize(V3(v.n.x / a.scale.x, v.n.y / a.scale.y, v.n.z / a.scale.z));
  }
  for (int b = 0; b < kBoneCount; ++b) {
    m.pivots[b] = apply(m.pivots[b], b);
  }
  return m;
}

// The last few styles' meshes: the dashboard and the editor each draw one.
const Mesh& MeshFor(const AvatarStyle& style) {
  struct Entry {
    AvatarStyle style;
    std::unique_ptr<Mesh> mesh;
  };
  static std::vector<Entry> cache;
  for (auto& e : cache) {
    if (e.style == style) {
      return *e.mesh;
    }
  }
  if (cache.size() >= 4) {
    cache.erase(cache.begin());
  }
  cache.push_back({style, std::make_unique<Mesh>(BuildAvatar(style))});
  return *cache.back().mesh;
}

// ---------------------------------------------------------------------------
// Motion: local rotations per bone for an idle loop, blended with a wave of
// the right hand.
// ---------------------------------------------------------------------------

struct Pose {
  std::array<V3, kBoneCount> rot;  // local Euler angles
  double lift = 0;                 // root offset in y
};

Pose PoseAt(double t, double wave) {
  Pose p;
  const double breathe = std::sin(t * 2.0);
  const double shift = std::sin(t * 0.8);
  p.lift = 0.006 * breathe;
  p.rot[kRoot] = V3(0, 0.05 * std::sin(t * 0.35), 0.025 * shift);
  p.rot[kChest] = V3(0.015 * breathe, 0, -0.02 * shift);
  p.rot[kHeadBone] = V3(0.05 * std::sin(t * 0.9 + 1), 0.18 * std::sin(t * 0.45),
                    0.03 * std::sin(t * 0.6));
  for (double side : {-1.0, 1.0}) {
    const bool left = side > 0;
    const double phase = left ? 0 : 1.3;
    p.rot[left ? kArmUpperL : kArmUpperR] =
        V3(0.06 * std::sin(t * 0.9 + phase), 0,
           side * (0.1 + 0.03 * std::sin(t * 1.1 + phase)));
    p.rot[left ? kArmLowerL : kArmLowerR] =
        V3(-0.15 - 0.05 * std::sin(t * 1.1 + phase), 0, 0);
    p.rot[left ? kLegUpperL : kLegUpperR] = V3(0, 0, -0.025 * shift);
  }

  wave = std::clamp(wave, 0.0, 1.0);
  if (wave > 0) {
    auto blend = [wave](const V3& a, const V3& b) {
      return a + (b - a) * wave;
    };
    // The character's right arm is on -x: raise it out and up, and swing the
    // forearm from the elbow.
    p.rot[kArmUpperR] = blend(p.rot[kArmUpperR], V3(-0.25, 0, -2.45));
    p.rot[kArmLowerR] =
        blend(p.rot[kArmLowerR], V3(0, 0, -0.55 + 0.45 * std::sin(t * 8.0)));
    p.rot[kHeadBone] = blend(p.rot[kHeadBone], V3(0, -0.15, 0.08));
  }
  return p;
}

// ---------------------------------------------------------------------------
// Rasterizer: z-buffered, Gouraud-lit, textured triangles at twice the target
// size, box-filtered down into an image with alpha.
// ---------------------------------------------------------------------------

constexpr int kSuperSample = 2;
constexpr double kFitHeight = 2.45;
constexpr double kFitCentreY = 1.17;
constexpr double kFitWidth = 1.25;
constexpr double kCameraDistance = 7.0;

double FitScale(int w, int h) {
  return std::min(h * 0.98 / kFitHeight, w * 0.98 / kFitWidth);
}

wxImage RenderMesh(const Mesh& mesh, int out_w, int out_h, double yaw,
                   const Pose& pose) {
  const int w = out_w * kSuperSample;
  const int h = out_h * kSuperSample;
  const double k = FitScale(w, h);

  // Bone transforms: world rotation and where each pivot ends up.
  std::array<Mat3, kBoneCount> rot;
  std::array<V3, kBoneCount> at;
  for (int b = 0; b < kBoneCount; ++b) {
    const Mat3 local = Euler(pose.rot[b]);
    const int parent = kParent[b];
    if (parent < 0) {
      rot[b] = local;
      at[b] = mesh.pivots[b] + V3(0, pose.lift, 0);
    } else {
      rot[b] = rot[parent] * local;
      at[b] =
          at[parent] + rot[parent] * (mesh.pivots[b] - mesh.pivots[parent]);
    }
  }
  const Mat3 turn = Euler(V3(0, yaw, 0));

  const V3 key = Normalize(V3(-0.45, 0.65, 0.65));
  const V3 fill = Normalize(V3(0.7, 0.1, 0.3));
  const V3 half = Normalize(key + V3(0, 0, 1));

  struct Screen {
    double x, y, z;
    Rgb c;    // vertex colour times light
    Rgb add;  // specular and rim
    double tu, tv;
  };
  std::vector<Screen> sv(mesh.verts.size());
  for (size_t i = 0; i < mesh.verts.size(); ++i) {
    const Vert& v = mesh.verts[i];
    const V3 p =
        turn * (at[v.bone] + rot[v.bone] * (v.p - mesh.pivots[v.bone]));
    const V3 n = turn * (rot[v.bone] * v.n);
    const double light = 0.34 + 0.08 * n.y +
                         0.62 * std::max(0.0, Dot(n, key)) +
                         0.16 * std::max(0.0, Dot(n, fill));
    const double spec = 0.12 * std::pow(std::max(0.0, Dot(n, half)), 28.0);
    const double rim = 0.22 * std::pow(1.0 - std::max(0.0, n.z), 3.0);
    const double persp = kCameraDistance / (kCameraDistance - p.z);
    sv[i] = {w * 0.5 + p.x * k * persp,
             h * 0.5 - (p.y - kFitCentreY) * k * persp,
             p.z,
             {v.c.r * light, v.c.g * light, v.c.b * light},
             {spec + rim * 0.55, spec + rim * 0.7, spec + rim},
             v.tu,
             v.tv};
  }

  std::vector<float> depth(size_t(w) * h, -1e9f);
  std::vector<Rgb> colour(size_t(w) * h);
  for (size_t t = 0, tri = 0; t + 2 < mesh.tris.size(); t += 3, ++tri) {
    const Screen& a = sv[mesh.tris[t]];
    const Screen& b = sv[mesh.tris[t + 1]];
    const Screen& c = sv[mesh.tris[t + 2]];
    const double area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (std::abs(area) < 1e-9) {
      continue;
    }
    const int8_t tex_id = mesh.tri_tex[tri];
    const Texture* tex = tex_id >= 0 ? &mesh.textures[tex_id] : nullptr;
    const int x0 = std::max(0, int(std::floor(std::min({a.x, b.x, c.x}))));
    const int x1 = std::min(w - 1, int(std::ceil(std::max({a.x, b.x, c.x}))));
    const int y0 = std::max(0, int(std::floor(std::min({a.y, b.y, c.y}))));
    const int y1 = std::min(h - 1, int(std::ceil(std::max({a.y, b.y, c.y}))));
    const double inv = 1.0 / area;
    for (int y = y0; y <= y1; ++y) {
      const double py = y + 0.5;
      for (int x = x0; x <= x1; ++x) {
        const double px = x + 0.5;
        const double w0 =
            ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) * inv;
        const double w1 =
            ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) * inv;
        const double w2 = 1.0 - w0 - w1;
        if (w0 < 0 || w1 < 0 || w2 < 0) {
          continue;
        }
        const double z = a.z * w0 + b.z * w1 + c.z * w2;
        const size_t idx = size_t(y) * w + x;
        if (z <= depth[idx]) {
          continue;
        }
        depth[idx] = float(z);
        Rgb base{a.c.r * w0 + b.c.r * w1 + c.c.r * w2,
                 a.c.g * w0 + b.c.g * w1 + c.c.g * w2,
                 a.c.b * w0 + b.c.b * w1 + c.c.b * w2};
        if (tex) {
          const Rgb s = tex->Sample(a.tu * w0 + b.tu * w1 + c.tu * w2,
                                    a.tv * w0 + b.tv * w1 + c.tv * w2);
          base = {base.r * s.r, base.g * s.g, base.b * s.b};
        }
        colour[idx] = {base.r + a.add.r * w0 + b.add.r * w1 + c.add.r * w2,
                       base.g + a.add.g * w0 + b.add.g * w1 + c.add.g * w2,
                       base.b + a.add.b * w0 + b.add.b * w1 + c.add.b * w2};
      }
    }
  }

  wxImage image(out_w, out_h, false);
  image.SetAlpha();
  unsigned char* rgb = image.GetData();
  unsigned char* alpha = image.GetAlpha();
  for (int y = 0; y < out_h; ++y) {
    for (int x = 0; x < out_w; ++x) {
      Rgb sum;
      int covered = 0;
      for (int j = 0; j < kSuperSample; ++j) {
        for (int i = 0; i < kSuperSample; ++i) {
          const size_t idx =
              size_t(y * kSuperSample + j) * w + (x * kSuperSample + i);
          if (depth[idx] > -1e8f) {
            sum.r += colour[idx].r;
            sum.g += colour[idx].g;
            sum.b += colour[idx].b;
            ++covered;
          }
        }
      }
      const size_t o = size_t(y) * out_w + x;
      auto channel = [covered](double v) {
        return (unsigned char)(std::clamp(v / covered, 0.0, 1.0) * 255);
      };
      if (covered) {
        rgb[o * 3 + 0] = channel(sum.r);
        rgb[o * 3 + 1] = channel(sum.g);
        rgb[o * 3 + 2] = channel(sum.b);
      } else {
        rgb[o * 3 + 0] = rgb[o * 3 + 1] = rgb[o * 3 + 2] = 0;
      }
      alpha[o] =
          (unsigned char)(covered * 255 / (kSuperSample * kSuperSample));
    }
  }
  return image;
}

// ---------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------

std::string ColourToString(const wxColour& c) {
  return fmt::format("#{:02X}{:02X}{:02X}", c.Red(), c.Green(), c.Blue());
}

bool ParseColour(const std::string& text, wxColour& out) {
  if (text.size() != 7 || text[0] != '#') {
    return false;
  }
  unsigned value = 0;
  for (size_t i = 1; i < 7; ++i) {
    const char ch = text[i];
    unsigned digit;
    if (ch >= '0' && ch <= '9') {
      digit = ch - '0';
    } else if (ch >= 'a' && ch <= 'f') {
      digit = ch - 'a' + 10;
    } else if (ch >= 'A' && ch <= 'F') {
      digit = ch - 'A' + 10;
    } else {
      return false;
    }
    value = value * 16 + digit;
  }
  out = wxColour((value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF);
  return true;
}

template <typename E>
void ReadEnum(const toml::table& tbl, const char* key, E& out) {
  if (auto v = tbl[key].value<int64_t>()) {
    if (*v >= 0 && *v < int64_t(E::kCount)) {
      out = static_cast<E>(*v);
    }
  }
}

void ReadColour(const toml::table& tbl, const char* key, wxColour& out) {
  if (auto v = tbl[key].value<std::string>()) {
    ParseColour(*v, out);
  }
}

void ReadUnit(const toml::table& tbl, const char* key, double& out) {
  if (auto v = tbl[key].value<double>()) {
    out = std::clamp(*v, -1.0, 1.0);
  }
}

}  // namespace

const std::vector<wxColour>& AvatarSkinPalette() {
  static const std::vector<wxColour> palette = {
      wxColour(0xFB, 0xDC, 0xC4), wxColour(0xF3, 0xC9, 0xA6),
      wxColour(0xE6, 0xB2, 0x8A), wxColour(0xD8, 0x9F, 0x73),
      wxColour(0xC4, 0x88, 0x5C), wxColour(0xAA, 0x70, 0x48),
      wxColour(0x8E, 0x5A, 0x38), wxColour(0x73, 0x47, 0x2B),
      wxColour(0x5A, 0x37, 0x22), wxColour(0x44, 0x2A, 0x1C)};
  return palette;
}

const std::vector<wxColour>& AvatarHairPalette() {
  static const std::vector<wxColour> palette = {
      wxColour(0x16, 0x12, 0x10), wxColour(0x3A, 0x28, 0x1D),
      wxColour(0x5E, 0x3B, 0x24), wxColour(0x8A, 0x58, 0x2E),
      wxColour(0xC9, 0x9A, 0x55), wxColour(0xE6, 0xC9, 0x84),
      wxColour(0xA5, 0x3A, 0x1F), wxColour(0xBF, 0xBF, 0xC4),
      wxColour(0x3F, 0x6F, 0xD6), wxColour(0xD9, 0x5C, 0x9E)};
  return palette;
}

const std::vector<wxColour>& AvatarEyePalette() {
  static const std::vector<wxColour> palette = {
      wxColour(0x4A, 0x2E, 0x1E), wxColour(0x6B, 0x45, 0x26),
      wxColour(0x8C, 0x6A, 0x2E), wxColour(0x4E, 0x7A, 0x3A),
      wxColour(0x3A, 0x6E, 0xA8), wxColour(0x7A, 0x9C, 0xC0),
      wxColour(0x6E, 0x72, 0x78), wxColour(0x7B, 0x4E, 0x9E)};
  return palette;
}

AvatarStyle AvatarStyle::Random() {
  static std::mt19937 rng{std::random_device{}()};
  auto pick = [](int count) {
    return std::uniform_int_distribution<int>(0, count - 1)(rng);
  };
  auto from = [&](const std::vector<wxColour>& palette) {
    return palette[pick(int(palette.size()))];
  };
  auto vivid = [&]() {
    wxImage::HSVValue hsv(pick(360) / 360.0, 0.45 + pick(40) / 100.0,
                          0.45 + pick(45) / 100.0);
    const auto rgb = wxImage::HSVtoRGB(hsv);
    return wxColour(rgb.red, rgb.green, rgb.blue);
  };

  AvatarStyle s;
  s.body = static_cast<Body>(pick(int(Body::kCount)));
  s.hair = static_cast<Hair>(pick(int(Hair::kCount)));
  s.eyes = static_cast<Eyes>(pick(int(Eyes::kCount)));
  s.brows = static_cast<Brows>(pick(int(Brows::kCount)));
  s.nose = static_cast<Nose>(pick(int(Nose::kCount)));
  s.mouth = static_cast<Mouth>(pick(int(Mouth::kCount)));
  s.top = static_cast<Top>(pick(int(Top::kCount)));
  s.accessory = static_cast<Accessory>(pick(int(Accessory::kCount)));
  s.height = (pick(9) - 4) / 5.0;
  s.weight = (pick(9) - 4) / 5.0;
  s.skin = from(AvatarSkinPalette());
  s.hair_colour = from(AvatarHairPalette());
  s.eye_colour = from(AvatarEyePalette());
  s.top_colour = vivid();
  s.bottom_colour = Shade(vivid(), 0.6);
  s.shoe_colour = pick(2) ? wxColour(0xF0, 0xF0, 0xF0) : vivid();
  s.accessory_colour = vivid();
  return s;
}

bool AvatarStyle::operator==(const AvatarStyle& o) const {
  return body == o.body && hair == o.hair && eyes == o.eyes &&
         brows == o.brows && nose == o.nose && mouth == o.mouth &&
         top == o.top && accessory == o.accessory && height == o.height &&
         weight == o.weight && skin == o.skin &&
         hair_colour == o.hair_colour && eye_colour == o.eye_colour &&
         top_colour == o.top_colour && bottom_colour == o.bottom_colour &&
         shoe_colour == o.shoe_colour &&
         accessory_colour == o.accessory_colour;
}

void DrawAvatar(wxGraphicsContext* gc, const wxRect2DDouble& rect,
                const AvatarStyle& style, double time, double yaw,
                double wave) {
  if (!gc || rect.m_width < 4 || rect.m_height < 4) {
    return;
  }
  // Rasterized at the size it is shown, capped so a huge window stays cheap.
  const double fit = std::min(1.0, 720.0 / rect.m_height);
  const int w = std::max(4, int(rect.m_width * fit));
  const int h = std::max(4, int(rect.m_height * fit));

  // Ground shadow under the feet.
  const double k = FitScale(w, h) / fit;
  const double ground = rect.m_y + rect.m_height * 0.5 + kFitCentreY * k;
  const double cx = rect.m_x + rect.m_width / 2;
  gc->SetPen(*wxTRANSPARENT_PEN);
  gc->SetBrush(gc->CreateRadialGradientBrush(cx, ground, cx, ground, k * 0.34,
                                             wxColour(0, 0, 0, 110),
                                             wxColour(0, 0, 0, 0)));
  gc->DrawEllipse(cx - k * 0.34, ground - k * 0.07, k * 0.68, k * 0.14);

  const wxImage image =
      RenderMesh(MeshFor(style), w, h, yaw, PoseAt(time, wave));
  gc->DrawBitmap(wxBitmap(image), rect.m_x, rect.m_y, rect.m_width,
                 rect.m_height);
}

std::filesystem::path AvatarStylePath(const std::filesystem::path& storage_root,
                                      uint64_t xuid) {
  return storage_root / "kixenia" / "avatars" /
         fmt::format("{:016X}.toml", xuid);
}

AvatarStyle LoadAvatarStyle(const std::filesystem::path& path) {
  AvatarStyle s;
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) {
    return s;
  }
  toml::table tbl;
  try {
    tbl = toml::parse_file(xe::path_to_utf8(path));
  } catch (const toml::parse_error& e) {
    XELOGW("Dashboard: could not parse avatar {}: {}",
           xe::strip_pii(xe::path_to_utf8(path)), e.description());
    return s;
  }
  ReadEnum(tbl, "body", s.body);
  ReadEnum(tbl, "hair", s.hair);
  ReadEnum(tbl, "eyes", s.eyes);
  ReadEnum(tbl, "brows", s.brows);
  ReadEnum(tbl, "nose", s.nose);
  ReadEnum(tbl, "mouth", s.mouth);
  ReadEnum(tbl, "top", s.top);
  ReadEnum(tbl, "accessory", s.accessory);
  ReadUnit(tbl, "height", s.height);
  ReadUnit(tbl, "weight", s.weight);
  ReadColour(tbl, "skin", s.skin);
  ReadColour(tbl, "hair_colour", s.hair_colour);
  ReadColour(tbl, "eye_colour", s.eye_colour);
  ReadColour(tbl, "top_colour", s.top_colour);
  ReadColour(tbl, "bottom_colour", s.bottom_colour);
  ReadColour(tbl, "shoe_colour", s.shoe_colour);
  ReadColour(tbl, "accessory_colour", s.accessory_colour);
  return s;
}

bool SaveAvatarStyle(const std::filesystem::path& path,
                     const AvatarStyle& s) {
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  toml::table tbl;
  tbl.insert("body", int64_t(s.body));
  tbl.insert("hair", int64_t(s.hair));
  tbl.insert("eyes", int64_t(s.eyes));
  tbl.insert("brows", int64_t(s.brows));
  tbl.insert("nose", int64_t(s.nose));
  tbl.insert("mouth", int64_t(s.mouth));
  tbl.insert("top", int64_t(s.top));
  tbl.insert("accessory", int64_t(s.accessory));
  tbl.insert("height", s.height);
  tbl.insert("weight", s.weight);
  tbl.insert("skin", ColourToString(s.skin));
  tbl.insert("hair_colour", ColourToString(s.hair_colour));
  tbl.insert("eye_colour", ColourToString(s.eye_colour));
  tbl.insert("top_colour", ColourToString(s.top_colour));
  tbl.insert("bottom_colour", ColourToString(s.bottom_colour));
  tbl.insert("shoe_colour", ColourToString(s.shoe_colour));
  tbl.insert("accessory_colour", ColourToString(s.accessory_colour));

  const auto tmp = path.parent_path() / (path.filename().string() + ".tmp");
  {
    std::ofstream file(tmp, std::ios::binary | std::ios::trunc);
    if (!file) {
      return false;
    }
    file << "# Avatar do painel do Kixenia (personagem próprio, não é o "
            "avatar do console).\n";
    file << tbl << "\n";
    if (!file) {
      return false;
    }
  }
  std::filesystem::rename(tmp, path, ec);
  return !ec;
}

}  // namespace ui
}  // namespace xe
