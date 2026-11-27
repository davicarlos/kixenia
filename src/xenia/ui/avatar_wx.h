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
#include <vector>

#include <wx/colour.h>
#include <wx/gdicmn.h>
#include <wx/geometry.h>

class wxGraphicsContext;

namespace xe {
namespace ui {

// The dashboard's own player figure: an original, cartoon-proportioned 3D
// character assembled from parts (body, head, face, hair, clothes,
// accessories), each a procedural mesh with procedurally painted textures,
// posed by a small skeleton and drawn by a software rasterizer. Its options
// follow the kinds of choice the console's avatar system offers (a masculine
// or feminine figure, height and weight, face shape, facial hair, separate
// colours for skin, hair, eyes and lips, a top, a bottom, shoes and an
// accessory), but all of its geometry, textures, colours and motion are
// generated here: it uses none of the console's assets and never touches the
// profile's avatar manifest.
struct AvatarStyle {
  enum class Figure : uint8_t { kMasculine, kFeminine, kCount };
  enum class Body : uint8_t { kSlim, kRegular, kBroad, kCount };
  enum class Face : uint8_t { kRound, kOval, kSquare, kCount };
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
  enum class Brows : uint8_t { kSoft, kThick, kArched, kThin, kCount };
  enum class Nose : uint8_t { kButton, kRound, kLong, kCount };
  enum class Mouth : uint8_t { kSmile, kGrin, kNeutral, kCount };
  enum class FacialHair : uint8_t {
    kNone,
    kStubble,
    kMoustache,
    kBeard,
    kCount
  };
  enum class Top : uint8_t { kTee, kHoodie, kJacket, kStriped, kCount };
  enum class Bottom : uint8_t { kTrousers, kShorts, kSkirt, kCount };
  enum class Shoes : uint8_t { kTrainers, kBoots, kCount };
  enum class Accessory : uint8_t {
    kNone,
    kGlasses,
    kCap,
    kHeadphones,
    kCount
  };

  Figure figure = Figure::kMasculine;
  Body body = Body::kRegular;
  Face face = Face::kRound;
  Hair hair = Hair::kShort;
  Eyes eyes = Eyes::kRound;
  Brows brows = Brows::kSoft;
  Nose nose = Nose::kButton;
  Mouth mouth = Mouth::kSmile;
  FacialHair facial_hair = FacialHair::kNone;
  Top top = Top::kHoodie;
  Bottom bottom = Bottom::kTrousers;
  Shoes shoes = Shoes::kTrainers;
  Accessory accessory = Accessory::kNone;

  // Both in [-1, 1], 0 being the average figure.
  double height = 0.0;
  double weight = 0.0;

  wxColour skin{0xE0, 0xAC, 0x83};
  wxColour hair_colour{0x3B, 0x2A, 0x20};
  wxColour eye_colour{0x3A, 0x5A, 0x80};
  wxColour lip_colour{0xB4, 0x5E, 0x62};
  wxColour top_colour{0x2E, 0x8B, 0x57};
  wxColour bottom_colour{0x2F, 0x3B, 0x52};
  wxColour shoe_colour{0xF0, 0xF0, 0xF0};
  wxColour accessory_colour{0xD0, 0x40, 0x40};

  // A different, valid style each call, for the editor's shuffle button.
  static AvatarStyle Random();

  bool operator==(const AvatarStyle& other) const;
  bool operator!=(const AvatarStyle& other) const { return !(*this == other); }
};

// Suggested colours for the editor's swatches; any colour is still allowed.
const std::vector<wxColour>& AvatarSkinPalette();
const std::vector<wxColour>& AvatarHairPalette();
const std::vector<wxColour>& AvatarEyePalette();
const std::vector<wxColour>& AvatarLipPalette();

// Renders the full figure fitted and centred in `rect`, feet near its bottom
// edge. `time` (seconds) drives the idle motion, `yaw` turns the figure about
// the vertical axis in radians (0 faces the viewer), and `wave` in [0, 1]
// blends in a wave of the hand. `rect` is in device pixels: the figure is
// rasterized at that size.
void DrawAvatar(wxGraphicsContext* gc, const wxRect2DDouble& rect,
                const AvatarStyle& style, double time = 0.0, double yaw = 0.0,
                double wave = 0.0);

// avatar.toml per profile under <storage_root>/kixenia/avatars/<xuid>.toml.
// A missing or unreadable file yields the default style; keys a file lacks
// keep their defaults, so files from earlier versions still load.
std::filesystem::path AvatarStylePath(const std::filesystem::path& storage_root,
                                      uint64_t xuid);
AvatarStyle LoadAvatarStyle(const std::filesystem::path& path);
bool SaveAvatarStyle(const std::filesystem::path& path,
                     const AvatarStyle& style);

}  // namespace ui
}  // namespace xe

#endif  // XENIA_UI_AVATAR_WX_H_
