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
#include <fstream>
#include <random>
#include <string>
#include <system_error>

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

// The figure is designed in a 100 x 200 box, feet at the bottom.
constexpr double kDesignW = 100.0;
constexpr double kDesignH = 200.0;

wxColour Shade(const wxColour& c, double f) {
  auto ch = [f](unsigned char v) {
    return static_cast<unsigned char>(std::clamp(v * f, 0.0, 255.0));
  };
  return wxColour(ch(c.Red()), ch(c.Green()), ch(c.Blue()));
}

void Fill(wxGraphicsContext* gc, const wxColour& c) {
  gc->SetBrush(gc->CreateBrush(wxBrush(c)));
  gc->SetPen(*wxTRANSPARENT_PEN);
}

void Stroke(wxGraphicsContext* gc, const wxColour& c, double width) {
  gc->SetBrush(*wxTRANSPARENT_BRUSH);
  wxGraphicsPenInfo info(c);
  info.Width(width).Cap(wxCAP_ROUND).Join(wxJOIN_ROUND);
  gc->SetPen(gc->CreatePen(info));
}

void Ellipse(wxGraphicsContext* gc, double cx, double cy, double rx,
             double ry) {
  gc->DrawEllipse(cx - rx, cy - ry, rx * 2, ry * 2);
}

void DrawHairBack(wxGraphicsContext* gc, const AvatarStyle& s) {
  Fill(gc, s.hair_colour);
  switch (s.hair) {
    case AvatarStyle::Hair::kLong: {
      auto path = gc->CreatePath();
      path.MoveToPoint(22, 52);
      path.AddCurveToPoint(18, 85, 22, 105, 30, 112);
      path.AddLineToPoint(70, 112);
      path.AddCurveToPoint(78, 105, 82, 85, 78, 52);
      path.CloseSubpath();
      gc->FillPath(path);
      break;
    }
    case AvatarStyle::Hair::kBun:
      Ellipse(gc, 50, 22, 12, 11);
      break;
    case AvatarStyle::Hair::kCurly:
      for (int i = 0; i < 7; ++i) {
        const double a = 3.14159 * (0.95 + i * 0.185);
        Ellipse(gc, 50 + std::cos(a) * 28, 50 + std::sin(a) * 26, 10, 10);
      }
      break;
    default:
      break;
  }
}

void DrawHairFront(wxGraphicsContext* gc, const AvatarStyle& s) {
  Fill(gc, s.hair_colour);
  switch (s.hair) {
    case AvatarStyle::Hair::kBald:
      return;
    case AvatarStyle::Hair::kSpiky: {
      auto path = gc->CreatePath();
      path.MoveToPoint(23, 52);
      const std::array<std::pair<double, double>, 9> pts = {{{24, 30},
                                                             {32, 36},
                                                             {36, 18},
                                                             {44, 30},
                                                             {52, 14},
                                                             {58, 30},
                                                             {66, 18},
                                                             {68, 36},
                                                             {77, 30}}};
      for (const auto& p : pts) {
        path.AddLineToPoint(p.first, p.second);
      }
      path.AddLineToPoint(77, 52);
      path.AddCurveToPoint(70, 42, 30, 42, 23, 52);
      path.CloseSubpath();
      gc->FillPath(path);
      return;
    }
    case AvatarStyle::Hair::kCurly:
      for (int i = 0; i < 6; ++i) {
        Ellipse(gc, 30 + i * 8, 33 + (i % 2) * 3, 8, 8);
      }
      return;
    default: {
      // A cap of hair over the crown, with a side-swept fringe.
      auto path = gc->CreatePath();
      path.MoveToPoint(23, 58);
      path.AddCurveToPoint(18, 6, 82, 6, 77, 58);
      path.AddCurveToPoint(70, 40, 52, 36, 40, 44);
      path.AddCurveToPoint(34, 47, 28, 50, 23, 55);
      path.CloseSubpath();
      gc->FillPath(path);
      return;
    }
  }
}

void DrawEyes(wxGraphicsContext* gc, const AvatarStyle& s) {
  for (double x : {40.0, 60.0}) {
    switch (s.eyes) {
      case AvatarStyle::Eyes::kRound:
        Fill(gc, *wxWHITE);
        Ellipse(gc, x, 57, 5, 5.5);
        Fill(gc, s.eye_colour);
        Ellipse(gc, x + 0.6, 57.6, 3.2, 3.4);
        Fill(gc, wxColour(20, 20, 24));
        Ellipse(gc, x + 0.8, 57.8, 1.6, 1.7);
        Fill(gc, *wxWHITE);
        Ellipse(gc, x + 1.8, 56.2, 0.9, 0.9);
        break;
      case AvatarStyle::Eyes::kHappy: {
        Stroke(gc, wxColour(30, 30, 36), 1.8);
        auto path = gc->CreatePath();
        path.MoveToPoint(x - 4.5, 58.5);
        path.AddQuadCurveToPoint(x, 52, x + 4.5, 58.5);
        gc->StrokePath(path);
        break;
      }
      case AvatarStyle::Eyes::kSleepy: {
        Fill(gc, s.eye_colour);
        Ellipse(gc, x, 58.5, 3.4, 2.2);
        Stroke(gc, wxColour(30, 30, 36), 1.6);
        gc->StrokeLine(x - 5, 57, x + 5, 57);
        break;
      }
      default:
        break;
    }
  }
}

void DrawMouth(wxGraphicsContext* gc, const AvatarStyle& s) {
  const wxColour lip = Shade(s.skin, 0.62);
  switch (s.mouth) {
    case AvatarStyle::Mouth::kSmile: {
      Stroke(gc, lip, 1.8);
      auto path = gc->CreatePath();
      path.MoveToPoint(43, 69);
      path.AddQuadCurveToPoint(50, 75, 57, 69);
      gc->StrokePath(path);
      break;
    }
    case AvatarStyle::Mouth::kGrin: {
      Fill(gc, wxColour(120, 40, 50));
      auto path = gc->CreatePath();
      path.MoveToPoint(42, 68);
      path.AddQuadCurveToPoint(50, 80, 58, 68);
      path.CloseSubpath();
      gc->FillPath(path);
      Fill(gc, *wxWHITE);
      gc->DrawRectangle(44, 68, 12, 2.4);
      break;
    }
    case AvatarStyle::Mouth::kNeutral:
      Stroke(gc, lip, 1.8);
      gc->StrokeLine(45, 71, 55, 71);
      break;
    default:
      break;
  }
}

void DrawAccessory(wxGraphicsContext* gc, const AvatarStyle& s) {
  switch (s.accessory) {
    case AvatarStyle::Accessory::kGlasses:
      Stroke(gc, s.accessory_colour, 1.6);
      gc->DrawRoundedRectangle(32.5, 51.5, 15, 11, 3);
      gc->DrawRoundedRectangle(52.5, 51.5, 15, 11, 3);
      gc->StrokeLine(47.5, 56, 52.5, 56);
      gc->StrokeLine(32.5, 55, 24, 53);
      gc->StrokeLine(67.5, 55, 76, 53);
      break;
    case AvatarStyle::Accessory::kCap: {
      Fill(gc, s.accessory_colour);
      auto path = gc->CreatePath();
      path.MoveToPoint(22, 46);
      path.AddCurveToPoint(22, 18, 78, 18, 78, 46);
      path.CloseSubpath();
      gc->FillPath(path);
      Fill(gc, Shade(s.accessory_colour, 0.75));
      auto brim = gc->CreatePath();
      brim.MoveToPoint(48, 44);
      brim.AddCurveToPoint(70, 40, 90, 42, 92, 48);
      brim.AddCurveToPoint(80, 50, 60, 50, 48, 48);
      brim.CloseSubpath();
      gc->FillPath(brim);
      Fill(gc, Shade(s.accessory_colour, 1.25));
      Ellipse(gc, 50, 24, 3, 2);
      break;
    }
    case AvatarStyle::Accessory::kHeadphones: {
      Stroke(gc, Shade(s.accessory_colour, 0.7), 4);
      auto band = gc->CreatePath();
      band.MoveToPoint(23, 56);
      band.AddCurveToPoint(20, 16, 80, 16, 77, 56);
      gc->StrokePath(band);
      Fill(gc, s.accessory_colour);
      gc->DrawRoundedRectangle(16, 48, 10, 18, 4);
      gc->DrawRoundedRectangle(74, 48, 10, 18, 4);
      break;
    }
    default:
      break;
  }
}

void DrawTop(wxGraphicsContext* gc, const AvatarStyle& s, double left,
             double right) {
  const double top = 86;
  const double bottom = 140;
  const wxColour base = s.top_colour;
  const wxColour dark = Shade(base, 0.78);

  if (s.top == AvatarStyle::Top::kHoodie) {
    // The hood bunched behind the neck.
    Fill(gc, dark);
    Ellipse(gc, 50, 88, 20, 8);
  }

  Fill(gc, base);
  gc->DrawRoundedRectangle(left, top, right - left, bottom - top, 12);

  switch (s.top) {
    case AvatarStyle::Top::kTee:
      Fill(gc, dark);
      gc->DrawRectangle(left, bottom - 6, right - left, 6);
      break;
    case AvatarStyle::Top::kHoodie: {
      Fill(gc, dark);
      gc->DrawRoundedRectangle(38, 116, 24, 14, 5);
      Stroke(gc, Shade(base, 1.35), 1.4);
      gc->StrokeLine(45, 92, 44, 106);
      gc->StrokeLine(55, 92, 56, 106);
      break;
    }
    case AvatarStyle::Top::kJacket: {
      Fill(gc, wxColour(235, 235, 235));
      auto inner = gc->CreatePath();
      inner.MoveToPoint(42, top);
      inner.AddLineToPoint(58, top);
      inner.AddLineToPoint(54, bottom);
      inner.AddLineToPoint(46, bottom);
      inner.CloseSubpath();
      gc->FillPath(inner);
      Stroke(gc, dark, 1.4);
      gc->StrokeLine(46, top + 2, 46, bottom);
      gc->StrokeLine(54, top + 2, 54, bottom);
      Fill(gc, dark);
      gc->DrawRectangle(left + 4, 120, 8, 2);
      gc->DrawRectangle(right - 12, 120, 8, 2);
      break;
    }
    case AvatarStyle::Top::kStriped: {
      gc->PushState();
      gc->Clip(left, top, right - left, bottom - top);
      Fill(gc, dark);
      for (double y = top + 6; y < bottom; y += 10) {
        gc->DrawRectangle(left, y, right - left, 4);
      }
      gc->PopState();
      break;
    }
    default:
      break;
  }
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

void DrawAvatar(wxGraphicsContext* gc, const wxRect2DDouble& rect,
                const AvatarStyle& s, double bob) {
  if (!gc || rect.m_width <= 0 || rect.m_height <= 0) {
    return;
  }
  const double scale =
      std::min(rect.m_width / kDesignW, rect.m_height / kDesignH);
  gc->PushState();
  gc->Translate(rect.m_x + (rect.m_width - kDesignW * scale) / 2,
                rect.m_y + rect.m_height - kDesignH * scale);
  gc->Scale(scale, scale);

  double half = 22;  // torso half width
  if (s.body == AvatarStyle::Body::kSlim) {
    half = 18;
  } else if (s.body == AvatarStyle::Body::kBroad) {
    half = 26;
  }
  const double left = 50 - half;
  const double right = 50 + half;
  const wxColour skin_dark = Shade(s.skin, 0.85);

  // Ground shadow stays put while the body bobs.
  Fill(gc, wxColour(0, 0, 0, 60));
  Ellipse(gc, 50, 195, 30, 4);

  // Legs and shoes.
  Fill(gc, s.bottom_colour);
  gc->DrawRoundedRectangle(left + 6, 134, 14, 56, 5);
  gc->DrawRoundedRectangle(right - 20, 134, 14, 56, 5);
  Fill(gc, s.shoe_colour);
  gc->DrawRoundedRectangle(left + 3, 184, 19, 10, 5);
  gc->DrawRoundedRectangle(right - 22, 184, 19, 10, 5);
  Fill(gc, Shade(s.shoe_colour, 0.7));
  gc->DrawRectangle(left + 3, 191, 19, 3);
  gc->DrawRectangle(right - 22, 191, 19, 3);

  gc->Translate(0, -2.0 * bob);

  // Arms, behind the torso's edge.
  const bool short_sleeves = s.top == AvatarStyle::Top::kTee ||
                             s.top == AvatarStyle::Top::kStriped;
  for (double x : {left - 9, right - 3}) {
    Fill(gc, short_sleeves ? s.skin : Shade(s.top_colour, 0.9));
    gc->DrawRoundedRectangle(x, 90, 12, 46, 6);
    if (short_sleeves) {
      Fill(gc, Shade(s.top_colour, 0.9));
      gc->DrawRoundedRectangle(x - 1, 88, 14, 18, 6);
    }
    Fill(gc, s.skin);
    Ellipse(gc, x + 6, 138, 6.5, 6.5);
  }

  DrawTop(gc, s, left, right);

  // Neck, head and ears.
  Fill(gc, skin_dark);
  gc->DrawRectangle(44, 76, 12, 12);
  DrawHairBack(gc, s);
  Fill(gc, s.skin);
  Ellipse(gc, 23, 60, 5, 7);
  Ellipse(gc, 77, 60, 5, 7);
  Ellipse(gc, 50, 55, 27, 28);
  // Cheeks.
  Fill(gc, wxColour(230, 110, 110, 50));
  Ellipse(gc, 35, 66, 5, 3);
  Ellipse(gc, 65, 66, 5, 3);
  DrawHairFront(gc, s);
  DrawEyes(gc, s);
  DrawMouth(gc, s);
  DrawAccessory(gc, s);

  gc->PopState();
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
