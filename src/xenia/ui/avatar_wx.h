/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_UI_AVATAR_WX_H_
#define XENIA_UI_AVATAR_WX_H_

#include <cstdint>
#include <filesystem>

#include <wx/colour.h>
#include <wx/gdicmn.h>
#include <wx/geometry.h>

class wxGraphicsContext;

namespace xe {
namespace ui {

// The dashboard's own player figure: an original 3D character built from
// procedural shapes (ellipsoids, tubes, tori) picked by a handful of choices,
// and drawn by a small software rasterizer. It has nothing to do with the
// console's avatar system (XamAvatar*) or its assets, and it never touches
// the profile's avatar manifest.
struct AvatarStyle {
  enum class Body : uint8_t { kSlim, kRegular, kBroad, kCount };
  enum class Hair : uint8_t {
    kShort,
    kSpiky,
    kLong,
    kBun,
    kCurly,
    kBald,
    kCount
  };
  enum class Eyes : uint8_t { kRound, kHappy, kSleepy, kCount };
  enum class Mouth : uint8_t { kSmile, kGrin, kNeutral, kCount };
  enum class Top : uint8_t { kTee, kHoodie, kJacket, kStriped, kCount };
  enum class Accessory : uint8_t {
    kNone,
    kGlasses,
    kCap,
    kHeadphones,
    kCount
  };

  Body body = Body::kRegular;
  Hair hair = Hair::kShort;
  Eyes eyes = Eyes::kRound;
  Mouth mouth = Mouth::kSmile;
  Top top = Top::kHoodie;
  Accessory accessory = Accessory::kNone;

  wxColour skin{0xE0, 0xAC, 0x83};
  wxColour hair_colour{0x3B, 0x2A, 0x20};
  wxColour eye_colour{0x3A, 0x5A, 0x80};
  wxColour top_colour{0x2E, 0x8B, 0x57};
  wxColour bottom_colour{0x2F, 0x3B, 0x52};
  wxColour shoe_colour{0xF0, 0xF0, 0xF0};
  wxColour accessory_colour{0xD0, 0x40, 0x40};

  // A different, valid style each call, for the editor's shuffle button.
  static AvatarStyle Random();

  bool operator==(const AvatarStyle& other) const;
  bool operator!=(const AvatarStyle& other) const { return !(*this == other); }
};

// Renders the full figure fitted and centred in `rect`, feet on its bottom
// edge. `bob` in [-1, 1] lifts the body slightly, for an idle animation;
// `yaw` turns it about the vertical axis, in radians (0 faces the viewer).
// `rect` is in device pixels: the figure is rasterized at that size.
void DrawAvatar(wxGraphicsContext* gc, const wxRect2DDouble& rect,
                const AvatarStyle& style, double bob = 0.0, double yaw = 0.0);

// avatar.toml per profile under <storage_root>/kixenia/avatars/<xuid>.toml.
// A missing or unreadable file yields the default style.
std::filesystem::path AvatarStylePath(const std::filesystem::path& storage_root,
                                      uint64_t xuid);
AvatarStyle LoadAvatarStyle(const std::filesystem::path& path);
bool SaveAvatarStyle(const std::filesystem::path& path,
                     const AvatarStyle& style);

}  // namespace ui
}  // namespace xe

#endif  // XENIA_UI_AVATAR_WX_H_
