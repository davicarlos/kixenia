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
#include <random>
#include <string>
#include <system_error>
#include <vector>

#include <wx/brush.h>
#include <wx/graphics.h>
#include <wx/pen.h>
#include <wx/image.h>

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
// Geometry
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

struct Rgb {
  double r = 0, g = 0, b = 0;
};
Rgb ToRgb(const wxColour& c) {
  return {c.Red() / 255.0, c.Green() / 255.0, c.Blue() / 255.0};
}
Rgb Scale(const Rgb& c, double f) {
  return {std::min(1.0, c.r * f), std::min(1.0, c.g * f), std::min(1.0, c.b * f)};
}
Rgb Mix(const Rgb& a, const Rgb& b, double t) {
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

struct Vert {
  V3 p, n;
  Rgb c;
};

struct Mesh {
  std::vector<Vert> verts;
  std::vector<uint32_t> tris;
};

double SignedPow(double v, double e) {
  return std::copysign(std::pow(std::abs(v), e), v);
}

using PosFn = std::function<V3(double u, double v)>;
using ColFn = std::function<Rgb(const V3& p)>;
using KeepFn = std::function<bool(const V3& p)>;

ColFn Solid(const Rgb& c) {
  return [c](const V3&) { return c; };
}

// Appends a (u, v) parametric surface as a grid of nu x nv quads. Normals come
// from the surface itself by finite differences, turned to face away from
// `inside(u, v)`. Triangles with any vertex failing `keep` are dropped, which
// is how hair caps and hat brims are cut out of whole shapes.
void AddSurface(Mesh& m, int nu, int nv, const PosFn& pos,
                const std::function<V3(double, double)>& inside,
                const ColFn& colour, const KeepFn& keep = nullptr) {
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
        }
      }
    }
  }
}

// Superellipsoid: e = 1 is an ellipsoid, smaller values square it off.
void Blob(Mesh& m, const V3& c, const V3& r, const ColFn& colour,
          const KeepFn& keep = nullptr, double e1 = 1.0, double e2 = 1.0,
          int nu = 20, int nv = 28) {
  AddSurface(
      m, nu, nv,
      [=](double u, double v) {
        const double th = u * kPi;
        const double ph = v * 2 * kPi;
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

// The top of an ellipsoid down to a polar angle that may vary around it
// (`limit(phi)`, 0 at the crown, pi at the bottom). The rim is part of the
// parametrization, so it comes out smooth instead of cut along triangles.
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

void Polyline(Mesh& m, const std::vector<V3>& pts, double r, const Rgb& colour) {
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
// The figure. Units are roughly metres scaled to a stylized, big-headed
// character: feet at y = 0, top of the head near y = 2. It faces +z.
// ---------------------------------------------------------------------------

const V3 kHead(0, 1.70, 0);
const V3 kHeadR(0.25, 0.265, 0.235);

// Front surface of the head at (x, y), for placing the face on it.
double FaceZ(double x, double y) {
  const double dx = x / kHeadR.x;
  const double dy = (y - kHead.y) / kHeadR.y;
  return kHead.z + kHeadR.z * std::sqrt(std::max(0.0, 1 - dx * dx - dy * dy));
}

// Where hair covers the scalp: low at the back, up at the forehead.
bool ScalpCovered(const V3& p, double front_cut = 0.10) {
  const V3 rel = p - kHead;
  const double t = std::clamp(rel.z / kHeadR.z * 0.9 + 0.35, 0.0, 1.0);
  return rel.y > -0.13 + (front_cut + 0.13) * t;
}

Mesh BuildAvatar(const AvatarStyle& s) {
  Mesh m;
  const Rgb skin = ToRgb(s.skin);
  const Rgb skin_dark = Scale(skin, 0.86);
  const Rgb hair = ToRgb(s.hair_colour);
  const Rgb eye = ToRgb(s.eye_colour);
  const Rgb top = ToRgb(s.top_colour);
  const Rgb top_dark = Scale(top, 0.72);
  const Rgb bottom = ToRgb(s.bottom_colour);
  const Rgb shoe = ToRgb(s.shoe_colour);
  const Rgb acc = ToRgb(s.accessory_colour);
  const Rgb white{0.97, 0.97, 0.97};
  const Rgb ink{0.08, 0.07, 0.09};
  const Rgb lip = Mix(Scale(skin, 0.62), Rgb{0.65, 0.22, 0.25}, 0.35);

  double w = 1.0;
  if (s.body == AvatarStyle::Body::kSlim) {
    w = 0.84;
  } else if (s.body == AvatarStyle::Body::kBroad) {
    w = 1.2;
  }

  // Legs, shoes, hips.
  const double leg_x = 0.1 * std::sqrt(w);
  for (double side : {-1.0, 1.0}) {
    const double x = leg_x * side;
    Limb(m, V3(x, 0.84, 0), V3(x * 0.96, 0.46, 0.01), 0.088 * std::sqrt(w),
         0.072, bottom);
    Limb(m, V3(x * 0.96, 0.46, 0.01), V3(x * 0.94, 0.13, 0), 0.072, 0.062,
         bottom);
    const Rgb sole = Scale(shoe, 0.62);
    Blob(m, V3(x * 0.95, 0.065, 0.045), V3(0.078, 0.065, 0.135),
         [shoe, sole](const V3& p) { return p.y < 0.03 ? sole : shoe; },
         nullptr, 0.6, 0.8, 14, 20);
  }
  Blob(m, V3(0, 0.84, 0), V3(0.205 * w, 0.11, 0.13), Solid(bottom), nullptr,
       0.8, 0.9);

  // Torso, with the top's pattern painted per vertex.
  ColFn top_fn = Solid(top);
  if (s.top == AvatarStyle::Top::kStriped) {
    top_fn = [top, top_dark](const V3& p) {
      return (int(std::floor((p.y - 0.8) / 0.065)) & 1) ? top_dark : top;
    };
  } else if (s.top == AvatarStyle::Top::kJacket) {
    top_fn = [top, white](const V3& p) {
      return (p.z > 0 && std::abs(p.x) < 0.055) ? Rgb{0.93, 0.93, 0.92} : top;
    };
  }
  Blob(m, V3(0, 1.12, 0), V3(0.23 * w, 0.275, 0.145), top_fn, nullptr, 0.75,
       0.85, 22, 30);

  switch (s.top) {
    case AvatarStyle::Top::kHoodie:
      // Hood bunched behind the neck, pocket and strings in front.
      Ring(m, V3(0, 1.375, -0.05), V3(0, 1, 0.25), V3(1, 0, 0), 0.15, 0.12,
           0.055, top_dark);
      Blob(m, V3(0, 0.98, 0.125), V3(0.12 * w, 0.065, 0.03), Solid(top_dark),
           nullptr, 0.5, 0.5, 10, 16);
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
  const double sx = 0.23 * w + 0.035;
  for (double side : {-1.0, 1.0}) {
    const V3 shoulder(sx * side, 1.31, 0);
    const V3 elbow((sx + 0.06) * side, 1.06, 0.02);
    const V3 wrist((sx + 0.075) * side, 0.84, 0.05);
    Ball(m, shoulder, 0.075, top);
    if (short_sleeves) {
      Limb(m, shoulder, shoulder + (elbow - shoulder) * 0.55, 0.076, 0.07,
           top_fn(shoulder));
      Limb(m, shoulder, elbow, 0.058, 0.052, skin);
      Limb(m, elbow, wrist, 0.052, 0.046, skin);
    } else {
      Limb(m, shoulder, elbow, 0.068, 0.06, top);
      Limb(m, elbow, wrist, 0.06, 0.054, top);
    }
    Blob(m, wrist + V3(0.005 * side, -0.06, 0.012), V3(0.05, 0.068, 0.048),
         Solid(skin), nullptr, 1, 1, 12, 16);
  }

  // Neck, head, ears, nose.
  Limb(m, V3(0, 1.35, 0), V3(0, 1.48, 0), 0.066, 0.06, skin_dark);
  Blob(m, kHead, kHeadR, Solid(skin), nullptr, 1, 1, 28, 36);
  for (double side : {-1.0, 1.0}) {
    Blob(m, V3(0.243 * side, 1.69, -0.005), V3(0.035, 0.062, 0.042),
         Solid(skin_dark), nullptr, 1, 1, 10, 12);
  }
  Blob(m, V3(0, 1.665, FaceZ(0, 1.665) - 0.006), V3(0.028, 0.033, 0.03),
       Solid(Scale(skin, 0.95)), nullptr, 1, 1, 10, 12);

  // Eyes and brows.
  const double eye_y = 1.715;
  for (double side : {-1.0, 1.0}) {
    const double x = 0.085 * side;
    const double z0 = FaceZ(x, eye_y);
    switch (s.eyes) {
      case AvatarStyle::Eyes::kHappy: {
        std::vector<V3> arc;
        for (int t = 0; t <= 8; ++t) {
          const double a = kPi * t / 8;
          const double px = x + 0.04 * std::cos(a);
          const double py = eye_y - 0.01 + 0.024 * std::sin(a);
          arc.emplace_back(px, py, FaceZ(px, py) + 0.004);
        }
        Polyline(m, arc, 0.009, ink);
        break;
      }
      case AvatarStyle::Eyes::kSleepy:
        Blob(m, V3(x, eye_y, z0 - 0.014), V3(0.05, 0.058, 0.03), Solid(white),
             nullptr, 1, 1, 12, 16);
        Blob(m, V3(x, eye_y - 0.016, z0 + 0.01), V3(0.032, 0.026, 0.012),
             Solid(eye), nullptr, 1, 1, 10, 14);
        Blob(m, V3(x, eye_y - 0.016, z0 + 0.019), V3(0.015, 0.012, 0.006),
             Solid(ink), nullptr, 1, 1, 8, 10);
        // Heavy lid over the upper half.
        Blob(m, V3(x, eye_y + 0.004, z0 - 0.006), V3(0.056, 0.04, 0.034),
             Solid(skin_dark),
             [eye_y](const V3& p) { return p.y > eye_y - 0.006; }, 1, 1, 14,
             18);
        break;
      default:
        Blob(m, V3(x, eye_y, z0 - 0.014), V3(0.05, 0.06, 0.03), Solid(white),
             nullptr, 1, 1, 12, 16);
        Blob(m, V3(x, eye_y - 0.006, z0 + 0.01), V3(0.032, 0.036, 0.012),
             Solid(eye), nullptr, 1, 1, 10, 14);
        Blob(m, V3(x, eye_y - 0.006, z0 + 0.02), V3(0.016, 0.018, 0.006),
             Solid(ink), nullptr, 1, 1, 8, 10);
        Blob(m, V3(x + 0.012, eye_y + 0.008, z0 + 0.025),
             V3(0.007, 0.007, 0.003), Solid(white), nullptr, 1, 1, 6, 8);
        break;
    }
    std::vector<V3> brow;
    for (int t = 0; t <= 4; ++t) {
      const double px = x + side * (-0.045 + 0.0225 * t);
      const double py = eye_y + 0.075 + 0.012 * std::sin(kPi * t / 4);
      brow.emplace_back(px, py, FaceZ(px, py) + 0.006);
    }
    Polyline(m, brow, 0.011,
             s.hair == AvatarStyle::Hair::kBald ? Scale(skin, 0.55) : hair);
  }

  // Mouth.
  const double mouth_y = 1.6;
  switch (s.mouth) {
    case AvatarStyle::Mouth::kGrin: {
      const double z = FaceZ(0, mouth_y);
      const KeepFn lower = [mouth_y](const V3& p) { return p.y < mouth_y + 0.004; };
      Blob(m, V3(0, mouth_y, z - 0.024), V3(0.068, 0.045, 0.034),
           Solid(Rgb{0.42, 0.1, 0.14}), lower, 1, 1, 14, 20);
      Blob(m, V3(0, mouth_y - 0.002, z - 0.016), V3(0.058, 0.013, 0.024),
           Solid(white), lower, 1, 1, 8, 16);
      break;
    }
    case AvatarStyle::Mouth::kNeutral:
      Polyline(m, {V3(-0.04, mouth_y, FaceZ(-0.04, mouth_y) + 0.004),
                   V3(0, mouth_y, FaceZ(0, mouth_y) + 0.004),
                   V3(0.04, mouth_y, FaceZ(0.04, mouth_y) + 0.004)},
               0.01, lip);
      break;
    default: {
      std::vector<V3> arc;
      for (int t = 0; t <= 8; ++t) {
        const double a = kPi + kPi * t / 8;
        const double px = 0.06 * std::cos(a);
        const double py = mouth_y + 0.012 + 0.026 * std::sin(a);
        arc.emplace_back(px, py, FaceZ(px, py) + 0.004);
      }
      Polyline(m, arc, 0.01, lip);
      break;
    }
  }

  // Hair. Under a cap only the part the cap leaves visible is kept.
  const bool cap = s.accessory == AvatarStyle::Accessory::kCap;
  // Hair over the scalp: down to the nape at the back, to the hairline at
  // the front, past the ears at the sides.
  auto hair_cap = [&](double front_cut) {
    const double front = 0.31 * kPi - (front_cut - 0.1) * 1.2;
    const double back = 0.66 * kPi;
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
        for (int k = 0; k < 9; ++k) {
          const double a = -1.0 + 2.0 * k / 8;  // left to right
          const double b = (k & 1) ? -0.35 : 0.05;  // alternate rows
          const V3 dir = Normalize(V3(a * 0.75, 1.0, b + 0.15));
          const V3 base = kHead + Mul(dir, kHeadR) * 0.9;
          const V3 tip = kHead + Mul(dir, kHeadR) * 1.5 + V3(0, 0.02, 0);
          Limb(m, base, tip, 0.07, 0.006, hair, 10);
        }
      }
      break;
    case AvatarStyle::Hair::kLong:
      hair_cap(0.1);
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
        Ball(m, kHead + V3(0, 0.25, -0.12), 0.11, hair, 16);
      }
      break;
    case AvatarStyle::Hair::kCurly:
      hair_cap(0.08);
      if (!cap) {
        for (int i = 0; i < 9; ++i) {
          for (int j = 0; j < 16; ++j) {
            const double th = kPi * (0.05 + 0.6 * i / 8.0);
            const double ph = 2 * kPi * (j + 0.5 * (i & 1)) / 16;
            const V3 dir(std::sin(th) * std::sin(ph), std::cos(th),
                         std::sin(th) * std::cos(ph));
            const V3 p = kHead + Mul(dir, kHeadR) * 1.06;
            if (ScalpCovered(p, 0.1)) {
              Ball(m, p, 0.058, Scale(hair, (i + j) % 3 ? 1.0 : 0.85), 8);
            }
          }
        }
      }
      break;
    default:  // kShort: the cap and a soft fringe swept to one side.
      hair_cap(0.12);
      Blob(m, kHead + V3(0.04, 0.15, 0.15), V3(0.16, 0.06, 0.085), Solid(hair),
           nullptr, 1, 1, 12, 18);
      break;
  }

  // Accessories.
  switch (s.accessory) {
    case AvatarStyle::Accessory::kGlasses: {
      const double zf = FaceZ(0.085, eye_y) + 0.032;
      for (double side : {-1.0, 1.0}) {
        Ring(m, V3(0.085 * side, eye_y, zf), V3(0, 0, 1), V3(1, 0, 0), 0.06,
             0.05, 0.01, acc);
        Limb(m, V3(0.145 * side, eye_y + 0.01, zf - 0.01),
             V3(0.24 * side, eye_y + 0.015, 0.02), 0.008, 0.008, acc, 8);
      }
      Limb(m, V3(-0.025, eye_y + 0.012, zf + 0.004),
           V3(0.025, eye_y + 0.012, zf + 0.004), 0.008, 0.008, acc, 8);
      break;
    }
    case AvatarStyle::Accessory::kCap:
      Dome(m, kHead + V3(0, 0.03, 0), Mul(kHeadR, V3(1.1, 1.08, 1.1)),
           [](double) { return 0.43 * kPi; }, Solid(acc), 14, 40);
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
        band.emplace_back(0.272 * std::cos(a), kHead.y + 0.02 + 0.3 * std::sin(a),
                          -0.01);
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
  return m;
}

// The last few styles' meshes: the dashboard and the editor each draw one.
const Mesh& MeshFor(const AvatarStyle& style) {
  struct Entry {
    AvatarStyle style;
    Mesh mesh;
  };
  static std::vector<Entry> cache;
  for (auto& e : cache) {
    if (e.style == style) {
      return e.mesh;
    }
  }
  if (cache.size() >= 4) {
    cache.erase(cache.begin());
  }
  cache.push_back({style, BuildAvatar(style)});
  return cache.back().mesh;
}

// ---------------------------------------------------------------------------
// Rasterizer: z-buffered, Gouraud-shaded triangles at twice the target size,
// box-filtered down into an image with alpha.
// ---------------------------------------------------------------------------

constexpr int kSuperSample = 2;
// Vertical extent of the figure that is fitted to the image, and its centre.
constexpr double kFitHeight = 2.2;
constexpr double kFitCentreY = 1.06;
constexpr double kFitWidth = 1.05;
// Camera distance for the slight perspective.
constexpr double kCameraDistance = 7.0;

double FitScale(int w, int h) {
  return std::min(h * 0.98 / kFitHeight, w * 0.98 / kFitWidth);
}

wxImage RenderMesh(const Mesh& mesh, int out_w, int out_h, double yaw,
                   double bob) {
  const int w = out_w * kSuperSample;
  const int h = out_h * kSuperSample;
  const double k = FitScale(w, h);
  const double cy = std::cos(yaw), sy = std::sin(yaw);
  const V3 key = Normalize(V3(-0.45, 0.65, 0.65));
  const V3 fill = Normalize(V3(0.7, 0.1, 0.3));
  const V3 half = Normalize(key + V3(0, 0, 1));

  struct Screen {
    double x, y, z;
    Rgb c;
  };
  std::vector<Screen> sv(mesh.verts.size());
  for (size_t i = 0; i < mesh.verts.size(); ++i) {
    const Vert& v = mesh.verts[i];
    const V3 p(v.p.x * cy + v.p.z * sy, v.p.y + bob * 0.015,
               -v.p.x * sy + v.p.z * cy);
    const V3 n(v.n.x * cy + v.n.z * sy, v.n.y, -v.n.x * sy + v.n.z * cy);
    const double light = 0.34 + 0.08 * n.y + 0.62 * std::max(0.0, Dot(n, key)) +
                         0.16 * std::max(0.0, Dot(n, fill));
    const double spec = 0.16 * std::pow(std::max(0.0, Dot(n, half)), 28.0);
    const double rim = 0.24 * std::pow(1.0 - std::max(0.0, n.z), 3.0);
    Rgb c = Scale(v.c, light);
    c.r = std::min(1.0, c.r + spec + rim * 0.55);
    c.g = std::min(1.0, c.g + spec + rim * 0.70);
    c.b = std::min(1.0, c.b + spec + rim * 1.00);
    const double persp = kCameraDistance / (kCameraDistance - p.z);
    sv[i] = {w * 0.5 + p.x * k * persp, h * 0.5 - (p.y - kFitCentreY) * k * persp,
             p.z, c};
  }

  std::vector<float> depth(size_t(w) * h, -1e9f);
  std::vector<Rgb> colour(size_t(w) * h);
  for (size_t t = 0; t + 2 < mesh.tris.size(); t += 3) {
    const Screen& a = sv[mesh.tris[t]];
    const Screen& b = sv[mesh.tris[t + 1]];
    const Screen& c = sv[mesh.tris[t + 2]];
    const double area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (std::abs(area) < 1e-9) {
      continue;
    }
    const int x0 = std::max(0, int(std::floor(std::min({a.x, b.x, c.x}))));
    const int x1 = std::min(w - 1, int(std::ceil(std::max({a.x, b.x, c.x}))));
    const int y0 = std::max(0, int(std::floor(std::min({a.y, b.y, c.y}))));
    const int y1 = std::min(h - 1, int(std::ceil(std::max({a.y, b.y, c.y}))));
    const double inv = 1.0 / area;
    for (int y = y0; y <= y1; ++y) {
      const double py = y + 0.5;
      for (int x = x0; x <= x1; ++x) {
        const double px = x + 0.5;
        const double w0 = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) * inv;
        const double w1 = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) * inv;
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
        colour[idx] = {a.c.r * w0 + b.c.r * w1 + c.c.r * w2,
                       a.c.g * w0 + b.c.g * w1 + c.c.g * w2,
                       a.c.b * w0 + b.c.b * w1 + c.c.b * w2};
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
      if (covered) {
        rgb[o * 3 + 0] = (unsigned char)(std::clamp(sum.r / covered, 0.0, 1.0) * 255);
        rgb[o * 3 + 1] = (unsigned char)(std::clamp(sum.g / covered, 0.0, 1.0) * 255);
        rgb[o * 3 + 2] = (unsigned char)(std::clamp(sum.b / covered, 0.0, 1.0) * 255);
      } else {
        rgb[o * 3 + 0] = rgb[o * 3 + 1] = rgb[o * 3 + 2] = 0;
      }
      alpha[o] = (unsigned char)(covered * 255 / (kSuperSample * kSuperSample));
    }
  }
  return image;
}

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

}  // namespace

AvatarStyle AvatarStyle::Random() {
  static std::mt19937 rng{std::random_device{}()};
  auto pick = [](int count) {
    return std::uniform_int_distribution<int>(0, count - 1)(rng);
  };
  static const std::array<wxColour, 6> skins = {
      wxColour(0xF5, 0xD0, 0xB0), wxColour(0xE0, 0xAC, 0x83),
      wxColour(0xC6, 0x8C, 0x5E), wxColour(0x9C, 0x67, 0x43),
      wxColour(0x70, 0x47, 0x2C), wxColour(0x4A, 0x2F, 0x1F)};
  static const std::array<wxColour, 7> hairs = {
      wxColour(0x1E, 0x18, 0x14), wxColour(0x3B, 0x2A, 0x20),
      wxColour(0x7A, 0x4A, 0x22), wxColour(0xD8, 0xB0, 0x5A),
      wxColour(0xA8, 0x36, 0x1E), wxColour(0xB8, 0xB8, 0xC0),
      wxColour(0x4A, 0x7C, 0xE0)};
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
  s.mouth = static_cast<Mouth>(pick(int(Mouth::kCount)));
  s.top = static_cast<Top>(pick(int(Top::kCount)));
  s.accessory = static_cast<Accessory>(pick(int(Accessory::kCount)));
  s.skin = skins[pick(int(skins.size()))];
  s.hair_colour = hairs[pick(int(hairs.size()))];
  s.eye_colour = vivid();
  s.top_colour = vivid();
  s.bottom_colour = Shade(vivid(), 0.6);
  s.shoe_colour = pick(2) ? wxColour(0xF0, 0xF0, 0xF0) : vivid();
  s.accessory_colour = vivid();
  return s;
}

bool AvatarStyle::operator==(const AvatarStyle& o) const {
  return body == o.body && hair == o.hair && eyes == o.eyes &&
         mouth == o.mouth && top == o.top && accessory == o.accessory &&
         skin == o.skin && hair_colour == o.hair_colour &&
         eye_colour == o.eye_colour && top_colour == o.top_colour &&
         bottom_colour == o.bottom_colour && shoe_colour == o.shoe_colour &&
         accessory_colour == o.accessory_colour;
}

void DrawAvatar(wxGraphicsContext* gc, const wxRect2DDouble& rect,
                const AvatarStyle& style, double bob, double yaw) {
  if (!gc || rect.m_width < 4 || rect.m_height < 4) {
    return;
  }
  // Rasterized at the size it is shown, capped so a huge window stays cheap.
  const double fit = std::min(1.0, 720.0 / rect.m_height);
  const int w = std::max(4, int(rect.m_width * fit));
  const int h = std::max(4, int(rect.m_height * fit));

  // Ground shadow under the feet, which stays put while the body bobs.
  const double k = FitScale(w, h) / fit;
  const double ground =
      rect.m_y + rect.m_height * 0.5 + kFitCentreY * k * 1.0;
  const double cx = rect.m_x + rect.m_width / 2;
  gc->SetPen(*wxTRANSPARENT_PEN);
  gc->SetBrush(gc->CreateRadialGradientBrush(cx, ground, cx, ground, k * 0.34,
                                             wxColour(0, 0, 0, 110),
                                             wxColour(0, 0, 0, 0)));
  gc->DrawEllipse(cx - k * 0.34, ground - k * 0.07, k * 0.68, k * 0.14);

  const wxImage image = RenderMesh(MeshFor(style), w, h, yaw, bob);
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
  ReadEnum(tbl, "mouth", s.mouth);
  ReadEnum(tbl, "top", s.top);
  ReadEnum(tbl, "accessory", s.accessory);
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
  tbl.insert("mouth", int64_t(s.mouth));
  tbl.insert("top", int64_t(s.top));
  tbl.insert("accessory", int64_t(s.accessory));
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
    file << "# Avatar do painel do Kixenia (desenho próprio, não é o avatar "
            "do console).\n";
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
