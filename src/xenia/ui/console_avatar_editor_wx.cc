/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/console_avatar_editor_wx.h"
#include "xenia/ui/window_snapshot_wx.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>

#include <wx/button.h>
#include <wx/dcbuffer.h>
#include <wx/graphics.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stockitem.h>
#include <wx/textdlg.h>
#include <wx/timer.h>
#include <wx/utils.h>

#include "xenia/base/logging.h"
#include "xenia/kernel/util/avatar_editing.h"
#include "xenia/kernel/util/avatar_manifest.h"
#include "xenia/kernel/xam/xam_avatar_assets.h"
#include "xenia/ui/console_avatar_wx.h"

namespace xe {
namespace ui {

namespace avatar = kernel::xam::avatar;
namespace editing = kernel::util::avatar_editing;
namespace manifest_rules = kernel::util::avatar_manifest;
using editing::Kind;

namespace {

// The XInput buttons the editor answers to.
constexpr uint16_t kPadUp = 0x0001;
constexpr uint16_t kPadDown = 0x0002;
constexpr uint16_t kPadLeft = 0x0004;
constexpr uint16_t kPadRight = 0x0008;
constexpr uint16_t kPadLb = 0x0100;
constexpr uint16_t kPadRb = 0x0200;
constexpr uint16_t kPadA = 0x1000;
constexpr uint16_t kPadB = 0x2000;
constexpr uint16_t kPadX = 0x4000;
constexpr int16_t kStickDeadZone = 16000;

// The emulator's own look.
const wxColour kBackTop(40, 58, 86);
const wxColour kBackBottom(12, 16, 26);
const wxColour kGlow(110, 170, 255, 60);
const wxColour kTile(255, 255, 255, 26);
const wxColour kTileFocus(120, 190, 255, 210);
const wxColour kText(236, 240, 248);
const wxColour kTextDim(170, 182, 204);
const wxColour kTextOnFocus(10, 20, 36);

wxColour ToColour(uint32_t argb) {
  return wxColour((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF);
}

// Hue (0-360), saturation and value (0-1), for a colour of one's own.
std::array<double, 3> ToHsv(uint32_t argb) {
  const double r = ((argb >> 16) & 0xFF) / 255.0;
  const double g = ((argb >> 8) & 0xFF) / 255.0;
  const double b = (argb & 0xFF) / 255.0;
  const double high = std::max({r, g, b}), low = std::min({r, g, b});
  const double span = high - low;
  double hue = 0.0;
  if (span > 0) {
    if (high == r) {
      hue = 60.0 * std::fmod((g - b) / span + 6.0, 6.0);
    } else if (high == g) {
      hue = 60.0 * ((b - r) / span + 2.0);
    } else {
      hue = 60.0 * ((r - g) / span + 4.0);
    }
  }
  return {hue, high > 0 ? span / high : 0.0, high};
}
uint32_t FromHsv(const std::array<double, 3>& hsv) {
  const double h = std::fmod(std::fmod(hsv[0], 360.0) + 360.0, 360.0) / 60.0;
  const double s = std::clamp(hsv[1], 0.0, 1.0),
               v = std::clamp(hsv[2], 0.0, 1.0);
  const double c = v * s, x = c * (1 - std::fabs(std::fmod(h, 2.0) - 1)),
               m = v - c;
  double rgb[3];
  switch (int(h)) {
    case 0: rgb[0] = c, rgb[1] = x, rgb[2] = 0; break;
    case 1: rgb[0] = x, rgb[1] = c, rgb[2] = 0; break;
    case 2: rgb[0] = 0, rgb[1] = c, rgb[2] = x; break;
    case 3: rgb[0] = 0, rgb[1] = x, rgb[2] = c; break;
    case 4: rgb[0] = x, rgb[1] = 0, rgb[2] = c; break;
    default: rgb[0] = c, rgb[1] = 0, rgb[2] = x; break;
  }
  uint32_t out = 0xFF000000u;
  for (int i = 0; i < 3; ++i) {
    out |= uint32_t(std::lround((rgb[i] + m) * 255.0)) << (16 - 8 * i);
  }
  return out;
}

// Colours to choose from, made here: a few hand picked anchors blended in
// even steps. "Another colour" picks any.
std::vector<uint32_t> Blend(std::initializer_list<uint32_t> anchors,
                            int per_span) {
  std::vector<uint32_t> a(anchors);
  std::vector<uint32_t> out;
  for (size_t i = 0; i + 1 < a.size(); ++i) {
    for (int s = 0; s < per_span; ++s) {
      const double t = double(s) / per_span;
      uint32_t rgb = 0xFF000000u;
      for (int shift : {16, 8, 0}) {
        const double x = ((a[i] >> shift) & 0xFF) * (1 - t) +
                         ((a[i + 1] >> shift) & 0xFF) * t;
        rgb |= uint32_t(std::lround(x)) << shift;
      }
      out.push_back(rgb);
    }
  }
  out.push_back(0xFF000000u | a.back());
  return out;
}

std::vector<uint32_t> Palette(uint32_t which) {
  switch (which) {
    case editing::kSkinColor:
      return Blend({0xFCE6D6, 0xF0C8A8, 0xD9A07A, 0xB57650, 0x8A5232,
                    0x5E351E, 0x3A2014},
                   3);
    case editing::kHairColor:
    case editing::kEyebrowColor:
    case editing::kFacialHairColor:
      return Blend({0x0E0E0E, 0x3B2418, 0x6A4228, 0x9C6B3E, 0xD7B271,
                    0xF0DFA8, 0xB4472A, 0x7F7F7F, 0xE8E8E8, 0x2F57C9,
                    0x2E9E6A, 0xC03A8C},
                   2);
    case editing::kEyeColor:
      return Blend({0x24140A, 0x5E3A1C, 0x8A6A2E, 0x5C8A3A, 0x2F7A8E,
                    0x4C78B8, 0x8C9FB0, 0x6E4E9E},
                   3);
    case editing::kLipColor:
      return Blend({0xF0B2A6, 0xD27A70, 0xB04A4E, 0x7E2A36, 0x4C1C26,
                    0xE0569A, 0x8E4FB0},
                   3);
    case editing::kEyeShadowColor:
      return Blend({0xE6C8B8, 0xB98F9E, 0x8A6AA8, 0x4E6CB0, 0x3E8A7A,
                    0x6E8E3E, 0xC08A3A, 0x2A2A2A},
                   3);
    default:
      return Blend({0xF4DCCC, 0xC89478, 0x8A5A44, 0x4A3028, 0x9E3E4E,
                    0x3E5E9E},
                   3);
  }
}

double Seconds() {
  static const auto start = std::chrono::steady_clock::now();
  return std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                       start)
      .count();
}

std::shared_ptr<const ConsoleAvatarModel> BuildModel(
    const std::vector<uint8_t>& manifest,
    const std::filesystem::path& asset_pack) {
  avatar::HostAvatar host;
  if (manifest.size() != editing::kManifestSize ||
      !avatar::BuildHostAvatar(manifest.data(), &host, asset_pack)) {
    return nullptr;
  }
  return PrepareConsoleAvatar(host);
}

// Whether the editor lists the entry for an avatar of |body|: it fits that
// body and is styled for it, for both, or for anyone.
bool ForBody(const avatar::CatalogEntry& entry, uint32_t body) {
  return (entry.listing & 1) && !(entry.listing & 2) &&
         (entry.body_type & body) && (!entry.style || (entry.style & body));
}

struct Camera {
  double zoom = 1.0, focus = 0.5, yaw = 0.3;
};
// Where each kind of screen looks: the emulator's own framing.
Camera CameraFor(Kind kind) {
  switch (kind) {
    case Kind::kEyes:
    case Kind::kEyebrows:
    case Kind::kEyeShadow:
      return {4.2, 0.93, 0.0};
    case Kind::kMouth:
      return {4.2, 0.89, 0.0};
    case Kind::kNose:
      return {4.2, 0.91, 1.2};
    case Kind::kChin:
      return {3.6, 0.89, 0.4};
    case Kind::kEars:
      return {3.6, 0.92, 1.4};
    case Kind::kFacialHair:
    case Kind::kFacialMarks:
      return {3.6, 0.9, 0.3};
    case Kind::kHair:
    case Kind::kHeadwear:
      return {2.8, 0.9, 0.5};
    case Kind::kGlasses:
      return {3.8, 0.92, 0.3};
    case Kind::kEarrings:
      return {3.8, 0.91, 1.2};
    case Kind::kTop:
      return {1.7, 0.66, 0.3};
    case Kind::kBottom:
      return {1.7, 0.32, 0.3};
    case Kind::kShoes:
      return {3.0, 0.06, 0.6};
    case Kind::kGloves:
    case Kind::kWristwear:
    case Kind::kRing:
      return {2.6, 0.48, 0.9};
    default:
      return {};
  }
}

enum class ScreenType {
  kMenu,
  kItems,
  kColours,
  kBodySize,
  kVariants,
  kNewAvatar,
  kAwards,        // the avatar awards the profile can wear
  kCustomColour,  // hue, saturation and brightness of a colour of one's own
  kOutfits,       // the outfits saved, and saving the one worn
};
enum class EntryType {
  kOpen,  // opens another screen
  kSave,  // saves and leaves
  kNew,   // asks, then opens the new avatars
  kItem,  // a part
  kNone,  // nothing of the kind
  kColour,
  kOtherColour,
  kNoShadow,
  kVariant,  // a set of colours of the worn part
  kCandidate,
  kAward,  // an installed avatar award
  kSaveOutfit,  // saves what the avatar wears as an outfit
  kOutfit,      // a saved outfit (candidate: its manifest)
};

struct Entry {
  EntryType type = EntryType::kOpen;
  wxString label;
  std::function<void()> open;  // kOpen
  uint16_t index = 0;          // kItem
  uint32_t mask = 0;
  std::array<uint8_t, 16> id = {};
  uint32_t colour = 0;  // kColour
  std::array<uint32_t, 3> variant = {};
  std::vector<uint8_t> candidate;
  wxString detail;  // kAward: the game it comes from
};

struct Screen {
  ScreenType type = ScreenType::kMenu;
  wxString title;
  Kind kind = Kind::kNone;
  int colour = -1;  // the colour index of a colour screen
  Camera camera;
  std::vector<Entry> entries;
  int focus = 0;
  int cols = 1, rows = 8;
  // Whether the avatar tries the focused entry on; not until the user
  // moves when nothing on the screen matched what it wears, so opening a
  // screen never changes it.
  bool try_on = true;
  std::array<double, 3> hsv = {};  // kCustomColour
};

}  // namespace

// The whole editor: the avatar on one side, the current screen on the
// other, a legend of the controls at the bottom.
class ConsoleAvatarEditorCanvas : public wxWindow, public SnapshotSource {
 public:
  ConsoleAvatarEditorCanvas(wxDialog* dialog, const wxString& player_name,
                            const std::vector<uint8_t>& manifest,
                            const std::filesystem::path& asset_pack,
                            uint32_t language,
                            std::vector<AvatarEditorAward> awards,
                            std::function<bool(AvatarEditorPad*)> poll_pad,
                            AvatarEditorOutfits outfits)
      : wxWindow(dialog, wxID_ANY),
        dialog_(dialog),
        player_name_(player_name),
        awards_(std::move(awards)),
        manifest_(manifest),
        asset_pack_(asset_pack),
        poll_pad_(std::move(poll_pad)),
        outfits_(std::move(outfits)),
        timer_(this) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    manifest_.resize(editing::kManifestSize);
    // Build first: that loads the asset pack the catalog reads.
    model_ = BuildModel(manifest_, asset_pack_);
    catalog_ = avatar::AssetCatalog(language >= 1 && language < 13 ? language
                                                                    : 1);
    PrepareManifest(manifest_.data());
    original_ = manifest_;
    preview_ = manifest_;
    preview_model_ = model_;
    PushMain();

    Bind(wxEVT_PAINT, [this](wxPaintEvent&) { Paint(); });
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) {
      thumbs_.clear();
      Refresh(false);
      e.Skip();
    });
    Bind(wxEVT_MOTION, [this](wxMouseEvent& e) { OnMotion(e); });
    Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& e) { OnLeftDown(e); });
    Bind(wxEVT_LEFT_UP, [this](wxMouseEvent& e) { OnLeftUp(e); });
    Bind(wxEVT_RIGHT_UP,
         [this](wxMouseEvent&) { CallAfter([this]() { Back(); }); });
    Bind(wxEVT_MOUSEWHEEL, [this](wxMouseEvent& e) { OnWheel(e); });
    Bind(wxEVT_MOUSE_CAPTURE_LOST,
         [this](wxMouseCaptureLostEvent&) { dragging_ = false; });
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { Tick(); });
    timer_.Start(40);
  }
  ~ConsoleAvatarEditorCanvas() override {
    timer_.Stop();
    if (HasCapture()) {
      ReleaseMouse();
    }
  }

  const std::vector<uint8_t>& manifest() const { return manifest_; }
  std::shared_ptr<const ConsoleAvatarModel> model() const { return model_; }

  // Keys, from the dialog's hook; false when not the editor's.
  bool OnKey(const wxKeyEvent& e) {
    const int code = e.GetKeyCode();
    if (e.ControlDown() && (code == 'Z' || code == 'z')) {
      Undo();
      return true;
    }
    switch (code) {
      case WXK_UP:
      case WXK_NUMPAD_UP:
        Move(0, -1);
        return true;
      case WXK_DOWN:
      case WXK_NUMPAD_DOWN:
        Move(0, 1);
        return true;
      case WXK_LEFT:
      case WXK_NUMPAD_LEFT:
        Move(-1, 0);
        return true;
      case WXK_RIGHT:
      case WXK_NUMPAD_RIGHT:
        Move(1, 0);
        return true;
      case WXK_PAGEUP:
        Page(-1);
        return true;
      case WXK_PAGEDOWN:
        Page(1);
        return true;
      case WXK_RETURN:
      case WXK_NUMPAD_ENTER:
      case WXK_SPACE:
        Activate();
        return true;
      case WXK_ESCAPE:
      case WXK_BACK:
        Back();
        return true;
      case 'Q':
      case 'q':
        user_yaw_ -= 0.25;
        return true;
      case 'E':
      case 'e':
        user_yaw_ += 0.25;
        return true;
      default:
        return false;
    }
  }

  // Leaving with the window's own close button: as B on the main menu.
  void RequestClose() { LeaveWithoutSaving(); }

 private:
  // --- The screens -------------------------------------------------------

  Screen& Top() { return stack_.back(); }
  const Screen& Top() const { return stack_.back(); }
  uint32_t BodyType() const {
    return avatar::ManifestBodyType(manifest_.data());
  }
  bool Editable() const { return BodyType() != 0; }

  bool HasItems(Kind kind) const {
    const uint32_t body = BodyType();
    const Kind listed = kind == Kind::kEyeShadow ? Kind::kEyes : kind;
    return std::any_of(catalog_.begin(), catalog_.end(),
                       [&](const avatar::CatalogEntry& entry) {
                         return ForBody(entry, body) &&
                                editing::KindOf(entry.mask) == listed;
                       });
  }

  void Push(Screen screen) {
    screen.focus = std::clamp(screen.focus, 0,
                              std::max(0, int(screen.entries.size()) - 1));
    stack_.push_back(std::move(screen));
    user_zoom_ = 1.0;
    user_yaw_ = 0.0;
    thumbs_.clear();
    UpdatePreview();
    Refresh(false);
  }

  Entry OpenEntry(const wxString& label, std::function<void()> open) {
    Entry e;
    e.type = EntryType::kOpen;
    e.label = label;
    e.open = std::move(open);
    return e;
  }

  // A menu; entries that lead nowhere are left out, and a menu of one entry
  // opens that entry instead.
  void PushMenu(const wxString& title, std::vector<Entry> entries) {
    entries.erase(std::remove_if(entries.begin(), entries.end(),
                                 [](const Entry& e) {
                                   return e.type == EntryType::kOpen &&
                                          !e.open;
                                 }),
                  entries.end());
    if (entries.empty()) {
      return;
    }
    if (entries.size() == 1 && entries[0].type == EntryType::kOpen) {
      entries[0].open();
      return;
    }
    Screen screen;
    screen.type = ScreenType::kMenu;
    screen.title = title;
    screen.entries = std::move(entries);
    Push(std::move(screen));
  }

  // The entry that opens the parts of |kind|, or one that leads nowhere when
  // the pack has none for this body.
  Entry ItemsEntry(const wxString& label, Kind kind) {
    if (!HasItems(kind)) {
      return OpenEntry(label, nullptr);
    }
    return OpenEntry(label, [this, label, kind]() { PushItems(label, kind); });
  }
  Entry ColourEntry(const wxString& label, uint32_t index, Kind needs) {
    if (needs != Kind::kNone && !HasItems(needs)) {
      return OpenEntry(label, nullptr);
    }
    return OpenEntry(label, [this, label, index, needs]() {
      PushColours(label, index, needs);
    });
  }

  void PushMain() {
    std::vector<Entry> entries;
    entries.push_back(OpenEntry(_("My features"), [this]() { PushFeatures(); }));
    entries.push_back(OpenEntry(_("My style"), [this]() { PushStyle(); }));
    Entry fresh;
    fresh.type = EntryType::kNew;
    fresh.label = _("Choose a new avatar");
    entries.push_back(fresh);
    Entry save;
    save.type = EntryType::kSave;
    save.label = _("Save and exit");
    entries.push_back(save);
    Screen screen;
    screen.type = ScreenType::kMenu;
    screen.title = player_name_.empty() ? wxString(_("Avatar"))
                                        : player_name_;
    screen.entries = std::move(entries);
    stack_.clear();
    Push(std::move(screen));
  }

  void PushFeatures() {
    if (!Editable()) {
      NotEditable();
      return;
    }
    PushMenu(
        _("My features"),
        {ItemsEntry(_("Hairstyle"), Kind::kHair),
         OpenEntry(_("Face"),
                   [this]() {
                     PushMenu(_("Face"),
                              {ItemsEntry(_("Facial hair"), Kind::kFacialHair),
                               ItemsEntry(_("Facial features"),
                                          Kind::kFacialMarks)});
                   }),
         OpenEntry(_("Eyes and eyebrows"),
                   [this]() {
                     PushMenu(_("Eyes and eyebrows"),
                              {ItemsEntry(_("Eyes"), Kind::kEyes),
                               ItemsEntry(_("Eyebrows"), Kind::kEyebrows)});
                   }),
         OpenEntry(_("Mouth and chin"),
                   [this]() {
                     PushMenu(_("Mouth and chin"),
                              {ItemsEntry(_("Mouth"), Kind::kMouth),
                               ItemsEntry(_("Chin"), Kind::kChin)});
                   }),
         ItemsEntry(_("Ears"), Kind::kEars), ItemsEntry(_("Nose"), Kind::kNose),
         OpenEntry(_("Body size"), [this]() { PushBodySize(); }),
         OpenEntry(_("Colours"), [this]() { PushColourMenu(); })});
  }

  void PushColourMenu() {
    PushMenu(_("Colours"),
             {ColourEntry(_("Skin"), editing::kSkinColor, Kind::kNone),
              ColourEntry(_("Hair"), editing::kHairColor, Kind::kHair),
              ColourEntry(_("Eyes"), editing::kEyeColor, Kind::kEyes),
              ColourEntry(_("Eyebrows"), editing::kEyebrowColor,
                          Kind::kEyebrows),
              ColourEntry(_("Lips"), editing::kLipColor, Kind::kMouth),
              ColourEntry(_("Eye shadow"), editing::kEyeShadowColor,
                          Kind::kEyeShadow),
              ColourEntry(_("Facial hair"), editing::kFacialHairColor,
                          Kind::kFacialHair),
              ColourEntry(_("Facial features"), editing::kFacialMarkColor,
                          Kind::kFacialMarks)});
  }

  void PushStyle() {
    if (!Editable()) {
      NotEditable();
      return;
    }
    PushMenu(
        _("My style"),
        {ItemsEntry(_("Headwear"), Kind::kHeadwear),
         ItemsEntry(_("Tops"), Kind::kTop),
         ItemsEntry(_("Bottoms"), Kind::kBottom),
         ItemsEntry(_("Shoes"), Kind::kShoes),
         OpenEntry(_("Accessories"),
                   [this]() {
                     PushMenu(_("Accessories"),
                              {ItemsEntry(_("Glasses"), Kind::kGlasses),
                               ItemsEntry(_("Wristwear"), Kind::kWristwear),
                               ItemsEntry(_("Gloves"), Kind::kGloves),
                               ItemsEntry(_("Rings"), Kind::kRing),
                               ItemsEntry(_("Earrings"), Kind::kEarrings)});
                   }),
         ItemsEntry(_("Props"), Kind::kProp),
         ItemsEntry(_("Outfits"), Kind::kCostume),
         OpenEntry(_("My outfits"),
                   outfits_.list ? std::function<void()>(
                                       [this]() { PushOutfits(); })
                                 : nullptr),
         OpenEntry(_("Avatar awards"),
                   WearableAwards() ? std::function<void()>([this]() {
                     PushAwards();
                   })
                                    : nullptr)});
  }

  void PushItems(const wxString& title, Kind kind) {
    Screen screen;
    screen.type = ScreenType::kItems;
    screen.title = title;
    screen.kind = kind;
    screen.camera = CameraFor(kind);
    screen.cols = 2;
    screen.rows = 4;
    // A "none" entry where the kind can be left out.
    const bool optional =
        kind == Kind::kFacialHair || kind == Kind::kFacialMarks ||
        (editing::IsWearable(kind) && !editing::IsRequired(kind));
    if (optional) {
      Entry none;
      none.type = EntryType::kNone;
      none.label = _("None");
      screen.entries.push_back(none);
    }
    const uint32_t body = BodyType();
    for (const auto& item : catalog_) {
      if (!ForBody(item, body) || editing::KindOf(item.mask) != kind) {
        continue;
      }
      Entry e;
      e.type = EntryType::kItem;
      e.index = item.index;
      e.mask = item.mask;
      avatar::MakeStockId(e.id.data(), item.mask, item.index, item.body_type);
      e.label = item.name.empty()
                    ? wxString::Format(_("Item %u"), unsigned(item.index))
                    : wxString::FromUTF8(item.name);
      screen.entries.push_back(std::move(e));
    }
    if (screen.entries.empty()) {
      return;
    }
    screen.try_on = false;
    for (size_t i = 0; i < screen.entries.size(); ++i) {
      if (IsWorn(screen, screen.entries[i])) {
        screen.focus = int(i);
        screen.try_on = true;
        break;
      }
    }
    Push(std::move(screen));
  }

  void PushColours(const wxString& title, uint32_t index, Kind kind) {
    Screen screen;
    screen.type = ScreenType::kColours;
    screen.title = title;
    screen.colour = int(index);
    screen.kind = kind;
    screen.camera = kind == Kind::kNone ? Camera{} : CameraFor(kind);
    screen.cols = 6;
    screen.rows = 5;
    if (index == editing::kEyeShadowColor) {
      Entry off;
      off.type = EntryType::kNoShadow;
      off.label = _("No eye shadow");
      screen.entries.push_back(off);
    }
    for (uint32_t colour : Palette(index)) {
      Entry e;
      e.type = EntryType::kColour;
      e.colour = colour;
      screen.entries.push_back(e);
    }
    Entry other;
    other.type = EntryType::kOtherColour;
    other.label = _("Another colour...");
    screen.entries.push_back(other);
    // A colour of its own (from the console, or picked): on "Another
    // colour...".
    screen.focus = int(screen.entries.size()) - 1;
    screen.try_on = false;
    for (size_t i = 0; i < screen.entries.size(); ++i) {
      if (IsWorn(screen, screen.entries[i])) {
        screen.focus = int(i);
        screen.try_on = true;
        break;
      }
    }
    Push(std::move(screen));
  }

  void PushVariants(const Entry& item,
                    const std::vector<std::array<uint32_t, 3>>& sets) {
    Screen screen;
    screen.type = ScreenType::kVariants;
    screen.title = item.label;
    screen.kind = Top().kind;
    screen.camera = Top().camera;
    screen.cols = 4;
    screen.rows = 4;
    for (const auto& set : sets) {
      Entry e;
      e.type = EntryType::kVariant;
      e.variant = set;
      screen.entries.push_back(e);
    }
    screen.try_on = false;
    for (size_t i = 0; i < screen.entries.size(); ++i) {
      if (IsWorn(screen, screen.entries[i])) {
        screen.focus = int(i);
        screen.try_on = true;
      }
    }
    Push(std::move(screen));
  }

  void PushBodySize() {
    Screen screen;
    screen.type = ScreenType::kBodySize;
    screen.title = _("Body size");
    screen.camera = Camera{1.0, 0.5, 0.4};
    Entry height;
    height.type = EntryType::kOpen;
    height.label = _("Height");
    Entry weight = height;
    weight.label = _("Weight");
    screen.entries = {height, weight};
    Push(std::move(screen));
  }

  // The awards the avatar can wear: earned, installed, made for its body.
  bool CanWear(const AvatarEditorAward& award) const {
    return award.earned && award.installed &&
           (award.asset_id[7] & BodyType() & 0xF) &&
           editing::IsWearableItemId(award.asset_id.data());
  }
  bool WearableAwards() const {
    return std::any_of(awards_.begin(), awards_.end(),
                       [this](const auto& a) { return CanWear(a); });
  }
  void PushAwards() {
    Screen screen;
    screen.type = ScreenType::kAwards;
    screen.title = _("Avatar awards");
    screen.cols = 2;
    screen.rows = 4;
    for (const auto& award : awards_) {
      if (!CanWear(award)) {
        continue;
      }
      Entry e;
      e.type = EntryType::kAward;
      e.id = award.asset_id;
      e.label = award.name;
      e.detail = award.game;
      screen.entries.push_back(std::move(e));
    }
    if (screen.entries.empty()) {
      return;
    }
    screen.try_on = false;
    for (size_t i = 0; i < screen.entries.size(); ++i) {
      if (IsWorn(screen, screen.entries[i])) {
        screen.focus = int(i);
        screen.try_on = true;
        break;
      }
    }
    screen.camera = AwardCamera(screen.entries[screen.focus]);
    Push(std::move(screen));
  }
  // What an outfit is: the worn parts and the defaults that come back under
  // them (+0x160 to +0x380 of the manifest).
  static constexpr uint32_t kOutfitStart = 0x160;
  static constexpr uint32_t kOutfitEnd = 0x380;
  static bool SameOutfit(const std::vector<uint8_t>& a,
                         const std::vector<uint8_t>& b) {
    return a.size() >= kOutfitEnd && b.size() >= kOutfitEnd &&
           std::equal(a.begin() + kOutfitStart, a.begin() + kOutfitEnd,
                      b.begin() + kOutfitStart);
  }

  // The profile's outfits made for this body, after "Save this outfit"
  // (0x920BDCF0: up to 99, and not one already saved).
  void PushOutfits(int focus = -1) {
    saved_outfits_ = outfits_.list ? outfits_.list()
                                   : std::vector<AvatarEditorOutfit>();
    Screen screen;
    screen.type = ScreenType::kOutfits;
    screen.title = _("My outfits");
    screen.camera = Camera{1.0, 0.5, 0.3};
    screen.cols = 2;
    screen.rows = 4;
    Entry save;
    save.type = EntryType::kSaveOutfit;
    save.label = _("Save this outfit");
    screen.entries.push_back(save);
    for (size_t i = 0; i < saved_outfits_.size(); ++i) {
      const auto& outfit = saved_outfits_[i];
      if (outfit.manifest.size() != editing::kManifestSize ||
          avatar::ManifestBodyType(outfit.manifest.data()) != BodyType()) {
        continue;
      }
      Entry e;
      e.type = EntryType::kOutfit;
      e.label = outfit.name;
      e.index = uint16_t(i);
      e.candidate = outfit.manifest;
      screen.entries.push_back(std::move(e));
    }
    screen.try_on = false;
    if (focus >= 0) {
      screen.focus = focus;
    }
    Push(std::move(screen));
  }

  // The default name of a new outfit: "Outfit" and one past the largest
  // number the outfits' names end in (0x920BF270, 0x920BDDA0).
  wxString NextOutfitName() const {
    unsigned largest = 0;
    for (const auto& outfit : saved_outfits_) {
      const wxString& name = outfit.name;
      size_t begin = name.length();
      while (begin > 0 && wxIsdigit(name[begin - 1])) {
        --begin;
      }
      unsigned long number = 0;
      if (begin < name.length() && name.length() - begin <= 4 &&
          name.Mid(begin).ToULong(&number)) {
        largest = std::max(largest, unsigned(number));
      }
    }
    return wxString::Format(_("Outfit %u"), largest + 1);
  }

  void SaveOutfit() {
    for (const auto& outfit : saved_outfits_) {
      if (SameOutfit(outfit.manifest, manifest_)) {
        Ask(_("This outfit is already saved."), _("My outfits"), false);
        return;
      }
    }
    if (saved_outfits_.size() >= 99) {
      Ask(_("Outfits storage is full. Delete an outfit to save this one."),
          _("My outfits"), false);
      return;
    }
    modal_ = true;
    wxTextEntryDialog box(dialog_, _("Enter a name for your outfit."),
                          _("Save this outfit"), NextOutfitName());
    box.SetMaxLength(40);
    const int answer = box.ShowModal();
    modal_ = false;
    pad_buttons_ = 0xFFFF;
    nav_held_ = 0;
    if (answer != wxID_OK) {
      return;
    }
    wxString name = box.GetValue().Strip(wxString::both);
    if (name.empty()) {
      name = NextOutfitName();
    }
    if (!outfits_.save || !outfits_.save(name, manifest_)) {
      Ask(_("Could not save the outfit."), _("My outfits"), false);
      return;
    }
    stack_.pop_back();
    PushOutfits(1);
  }

  // Wear the outfit, or delete it (DialogNatalDeleteApplyOutfit).
  void ChooseOutfit(const Entry& e) {
    wxDialog box(dialog_, wxID_ANY, e.label);
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    auto* text = new wxStaticText(
        &box, wxID_ANY, _("Do you want to wear this outfit, or delete it?"));
    text->Wrap(box.FromDIP(420));
    sizer->Add(text, 0, wxALL, box.FromDIP(16));
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    row->AddStretchSpacer();
    auto* wear = new wxButton(&box, wxID_YES, _("Wear") + " (A)");
    auto* remove = new wxButton(&box, wxID_DELETE, _("Delete outfit"));
    auto* cancel = new wxButton(
        &box, wxID_CANCEL,
        wxGetStockLabel(wxID_CANCEL, wxSTOCK_NOFLAGS) + " (B)");
    row->Add(wear, 0, wxLEFT, box.FromDIP(8));
    row->Add(remove, 0, wxLEFT, box.FromDIP(8));
    row->Add(cancel, 0, wxLEFT, box.FromDIP(8));
    sizer->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM,
               box.FromDIP(16));
    box.SetSizerAndFit(sizer);
    box.SetEscapeId(wxID_CANCEL);
    box.Bind(wxEVT_BUTTON, [&box](wxCommandEvent& ev) {
      if (box.IsModal()) {
        box.EndModal(ev.GetId());
      }
    });
    box.CentreOnParent();
    wear->SetFocus();
    const int answer = ShowWithPad(box, wxID_YES, wxID_CANCEL);
    if (answer == wxID_YES) {
      if (auto next = Applied(Top(), e)) {
        Commit(std::move(*next));
        UpdatePreview();
        Refresh(false);
      }
      return;
    }
    if (answer != wxID_DELETE ||
        !Ask(_("Are you sure you want to delete this outfit?"),
             _("Delete outfit"), true)) {
      return;
    }
    if (!outfits_.remove || !outfits_.remove(e.index)) {
      Ask(_("Could not delete the outfit."), _("My outfits"), false);
      return;
    }
    const int focus = Top().focus;
    stack_.pop_back();
    PushOutfits(focus);
  }

  static Camera AwardCamera(const Entry& e) {
    const Camera camera = CameraFor(editing::KindOfId(e.id.data()));
    // Outfits and the like: the whole avatar.
    return camera.zoom > 1.0 ? camera : Camera{1.0, 0.5, 0.3};
  }

  // A colour of one's own for the colour screen under it: hue, saturation
  // and brightness, stepped.
  void PushCustomColour() {
    const Screen& under = Top();
    Screen screen;
    screen.type = ScreenType::kCustomColour;
    screen.title = _("Your own colour");
    screen.colour = under.colour;
    screen.kind = under.kind;
    screen.camera = under.camera;
    screen.hsv = ToHsv(
        editing::GetColor(manifest_.data(), uint32_t(under.colour)));
    for (const wxString& label : {wxString(_("Hue")), wxString(_("Saturation")),
                                  wxString(_("Brightness"))}) {
      Entry row;
      row.type = EntryType::kOpen;
      row.label = label;
      screen.entries.push_back(row);
    }
    Push(std::move(screen));
  }
  Entry CustomColourEntry(const Screen& screen) const {
    Entry e;
    e.type = EntryType::kColour;
    e.colour = FromHsv(screen.hsv);
    return e;
  }
  void StepCustom(int dir) {
    if (!Active() || stack_.empty() ||
        Top().type != ScreenType::kCustomColour) {
      return;
    }
    Screen& screen = Top();
    switch (screen.focus) {
      case 0:
        screen.hsv[0] = std::fmod(screen.hsv[0] + dir * 10.0 + 360.0, 360.0);
        break;
      default: {
        double& value = screen.hsv[screen.focus];
        value = std::clamp(std::round(value * 20.0 + dir) / 20.0, 0.0, 1.0);
        break;
      }
    }
    UpdatePreview();
    Refresh(false);
  }
  // Left and right on a row of steps: body size, or a colour's own.
  bool IsStepScreen() const {
    return !stack_.empty() && (Top().type == ScreenType::kBodySize ||
                               Top().type == ScreenType::kCustomColour);
  }
  void StepRow(int dir) {
    if (!stack_.empty() && Top().type == ScreenType::kCustomColour) {
      StepCustom(dir);
    } else {
      StepBody(dir);
    }
  }

  // New avatars of both bodies, without accessories; the last page rolls
  // more.
  void MoreCandidates() {
    Screen& screen = Top();
    constexpr int kPerRoll = 6;
    constexpr size_t kMost = 60;
    if (screen.entries.size() >= kMost) {
      return;
    }
    for (int i = 0; i < kPerRoll; ++i) {
      // Male and female in turn, a different mix on each row.
      const uint32_t body = ((i + i / 3) % 2) ? 2 : 1;
      std::vector<uint8_t> candidate(editing::kManifestSize);
      if (!avatar::RandomManifests(candidate.data(), 1, body)) {
        return;
      }
      PrepareManifest(candidate.data());
      editing::TakeOffAccessories(candidate.data());
      Entry e;
      e.type = EntryType::kCandidate;
      e.candidate = std::move(candidate);
      screen.entries.push_back(std::move(e));
    }
  }

  // --- What an entry does --------------------------------------------------

  bool IsWorn(const Screen& screen, const Entry& e) const {
    const uint8_t* m = manifest_.data();
    switch (e.type) {
      case EntryType::kColour:
        return editing::GetColor(m, uint32_t(screen.colour)) == e.colour &&
               (screen.colour != int(editing::kEyeShadowColor) ||
                editing::HasEyeShadow(m));
      case EntryType::kNoShadow:
        return !editing::HasEyeShadow(m);
      case EntryType::kAward:
        return editing::IsWearing(m, e.id.data());
      case EntryType::kOutfit:
        return SameOutfit(manifest_, e.candidate);
      case EntryType::kVariant: {
        const int part = editing::WornPart(m, screen.kind);
        return part >= 0 && editing::PartColors(m, part) == e.variant;
      }
      case EntryType::kItem:
      case EntryType::kNone:
        break;
      default:
        return false;
    }
    const Kind kind = screen.kind;
    const uint8_t* worn = nullptr;
    if (editing::IsShape(kind)) {
      worn = editing::ShapeId(m, editing::ShapeSlot(kind));
    } else if (editing::IsFaceTexture(kind)) {
      worn = editing::FaceTextureId(m, editing::FaceTextureSlot(kind));
    } else if (editing::IsWearable(kind)) {
      const int part = editing::WornPart(m, kind);
      if (part < 0) {
        // Something of another kind may cover it (an outfit with a hat).
        return e.type == EntryType::kNone &&
               editing::PartCovering(m, editing::OwnComponent(kind)) < 0;
      }
      worn = editing::PartRecord(m, part);
    }
    if (e.type == EntryType::kNone) {
      return !worn || manifest_rules::IsNullId(worn);
    }
    if (worn && kind == Kind::kHair) {
      // Worn as its "(Hat)" cut under headwear.
      for (const auto& entry : catalog_) {
        if (entry.index == e.index &&
            !manifest_rules::IsNullId(entry.link_id.data()) &&
            editing::SameId(worn, entry.link_id.data())) {
          return true;
        }
      }
    }
    return worn && editing::SameId(worn, e.id.data());
  }

  const uint8_t* EyeShadowFor(const uint8_t* manifest) const {
    const uint8_t* eyes =
        editing::FaceTextureId(manifest, editing::kEyesSlot);
    for (const auto& entry : catalog_) {
      if (editing::KindOf(entry.mask) != Kind::kEyes) {
        continue;
      }
      std::array<uint8_t, 16> id;
      avatar::MakeStockId(id.data(), entry.mask, entry.index, entry.body_type);
      if (editing::SameId(id.data(), eyes)) {
        return manifest_rules::IsNullId(entry.link_id.data())
                   ? nullptr
                   : entry.link_id.data();
      }
    }
    return nullptr;
  }

  // Under headwear the hair is its "(Hat)" cut, which each hair names at +0x9C
  // of its TOC entry (Peak -> Peak (Hat)): the full one would go through the
  // hat. Without headwear the full cut comes back: the default hair when it
  // is the one, else the first listed hair naming that cut. Headwear that
  // brings its own hair (mask 0x44) leaves none to change.
  void FitHairToHeadwear(uint8_t* m) const {
    const int hair = editing::WornPart(m, Kind::kHair);
    if (hair < 0) {
      return;
    }
    bool hat = false;
    const uint32_t count = manifest_rules::CountParts(m);
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t mask =
          manifest_rules::Mask(editing::PartRecord(m, int(i)));
      if ((mask & 0x40) && !(mask & 0x4)) {
        hat = true;
      }
    }
    uint8_t* worn = editing::PartRecord(m, hair);
    std::array<uint8_t, 16> id;
    if (hat) {
      for (const auto& entry : catalog_) {
        avatar::MakeStockId(id.data(), entry.mask, entry.index,
                            entry.body_type);
        if (editing::SameId(id.data(), worn)) {
          if (!manifest_rules::IsNullId(entry.link_id.data())) {
            std::memcpy(worn, entry.link_id.data(), 16);
          }
          return;
        }
      }
      return;
    }
    const uint8_t* full = nullptr;
    for (const auto& entry : catalog_) {
      if (manifest_rules::IsNullId(entry.link_id.data()) ||
          !editing::SameId(entry.link_id.data(), worn)) {
        continue;
      }
      avatar::MakeStockId(id.data(), entry.mask, entry.index, entry.body_type);
      // The default hair, when it is the full cut of this one.
      for (uint32_t o = manifest_rules::kDefaultParts;
           o < manifest_rules::kDefaultParts +
                   4 * manifest_rules::kPartRecordSize;
           o += manifest_rules::kPartRecordSize) {
        if (editing::SameId(m + o, id.data())) {
          std::memcpy(worn, id.data(), 16);
          return;
        }
      }
      if (!full && (entry.listing & 1)) {
        std::memcpy(worn, id.data(), 16);
        full = worn;
      }
    }
  }

  // The working avatar with |e| applied; none when it can't be (no room).
  std::optional<std::vector<uint8_t>> Applied(const Screen& screen,
                                              const Entry& e) const {
    std::vector<uint8_t> next = manifest_;
    uint8_t* m = next.data();
    const Kind kind = screen.kind;
    switch (e.type) {
      case EntryType::kItem:
      case EntryType::kNone: {
        const uint8_t* id = e.type == EntryType::kNone ? nullptr : e.id.data();
        if (editing::IsShape(kind)) {
          editing::SetShape(m, editing::ShapeSlot(kind), id);
        } else if (editing::IsFaceTexture(kind)) {
          editing::SetFaceTexture(m, editing::FaceTextureSlot(kind), id);
          // New eyes take the eye shadow made for them, when it's on.
          if (kind == Kind::kEyes && editing::HasEyeShadow(m)) {
            editing::SetEyeShadow(m, EyeShadowFor(m));
          }
        } else if (!id) {
          editing::TakeOff(m, kind);
        } else {
          // The colours: the ones worn before when the part offers them
          // too, else its first set.
          const auto sets = avatar::PartColorChoices(e.index);
          std::array<uint32_t, 3> colors = {0xFF000000, 0xFF000000,
                                            0xFF000000};
          if (!sets.empty()) {
            colors = sets.front();
            const int old = editing::WornPart(m, kind);
            if (old >= 0) {
              const auto previous = editing::PartColors(m, old);
              if (std::find(sets.begin(), sets.end(), previous) !=
                  sets.end()) {
                colors = previous;
              }
            }
          }
          if (!editing::Wear(m, id, e.mask, colors)) {
            return std::nullopt;
          }
        }
        break;
      }
      case EntryType::kColour: {
        editing::SetColor(m, uint32_t(screen.colour), e.colour);
        if (screen.colour == int(editing::kHairColor)) {
          editing::SetHairPartColor(m, e.colour);
        }
        // Picking a shade of eye shadow puts it on.
        if (screen.colour == int(editing::kEyeShadowColor) &&
            !editing::HasEyeShadow(m)) {
          if (const uint8_t* shadow = EyeShadowFor(m)) {
            editing::SetEyeShadow(m, shadow);
          }
        }
        break;
      }
      case EntryType::kNoShadow:
        editing::SetEyeShadow(m, nullptr);
        break;
      case EntryType::kVariant: {
        const int part = editing::WornPart(m, kind);
        if (part < 0) {
          return std::nullopt;
        }
        editing::SetPartColors(m, part, e.variant);
        break;
      }
      case EntryType::kCandidate:
        return e.candidate;
      case EntryType::kOutfit:
        // What the outfit wears, on this avatar.
        if (e.candidate.size() < kOutfitEnd) {
          return std::nullopt;
        }
        std::copy(e.candidate.begin() + kOutfitStart,
                  e.candidate.begin() + kOutfitEnd, next.begin() + kOutfitStart);
        break;
      case EntryType::kAward:
        if (editing::WearItem(m, e.id.data(), BodyType()) !=
            editing::WearItemResult::kWorn) {
          return std::nullopt;
        }
        break;
      default:
        return std::nullopt;
    }
    FitHairToHeadwear(m);
    return next;
  }

  // The avatar shown: the working one, with what is focused tried on.
  void UpdatePreview() {
    std::vector<uint8_t> next = manifest_;
    Screen& screen = Top();
    if (screen.type == ScreenType::kCustomColour) {
      if (auto applied = Applied(screen, CustomColourEntry(screen))) {
        next = std::move(*applied);
      }
    } else if (screen.type == ScreenType::kAwards && !screen.entries.empty()) {
      // The camera goes where the focused award is worn.
      screen.camera = AwardCamera(screen.entries[screen.focus]);
    }
    if (!screen.entries.empty() && screen.try_on &&
        screen.type != ScreenType::kCustomColour &&
        screen.type != ScreenType::kMenu &&
        screen.type != ScreenType::kBodySize) {
      if (auto applied = Applied(screen, screen.entries[screen.focus])) {
        next = std::move(*applied);
      }
    }
    if (next != preview_) {
      preview_ = std::move(next);
      // Built after a short pause, so running through a page stays quick.
      rebuild_at_ = Seconds() + 0.12;
    }
  }

  void Commit(std::vector<uint8_t> next) {
    if (next == manifest_) {
      return;
    }
    constexpr size_t kMaxUndo = 64;
    if (undo_.size() >= kMaxUndo) {
      undo_.erase(undo_.begin());
    }
    undo_.push_back(manifest_);
    const bool same_preview = next == preview_ && rebuild_at_ == 0;
    manifest_ = std::move(next);
    if (same_preview && preview_model_) {
      model_ = preview_model_;
    } else {
      model_ = BuildModel(manifest_, asset_pack_);
    }
    // The thumbnails show the avatar trying each part on.
    thumbs_.clear();
  }

  void Undo() {
    if (undo_.empty() || !Active()) {
      return;
    }
    manifest_ = undo_.back();
    undo_.pop_back();
    model_ = BuildModel(manifest_, asset_pack_);
    preview_ = manifest_;
    preview_model_ = model_;
    rebuild_at_ = 0;
    // The screens were made for what was worn; start over from the menu.
    PushMain();
  }

  // --- Input ----------------------------------------------------------------

  int PageSize() const { return Top().cols * Top().rows; }

  void FocusEntry(int focus) {
    Screen& screen = Top();
    if (screen.entries.empty()) {
      return;
    }
    focus = std::clamp(focus, 0, int(screen.entries.size()) - 1);
    if (focus == screen.focus) {
      return;
    }
    const int old_page = screen.focus / PageSize();
    screen.focus = focus;
    screen.try_on = true;
    if (screen.focus / PageSize() != old_page) {
      thumbs_.clear();
      // The last page of new avatars rolls more.
      if (screen.type == ScreenType::kNewAvatar &&
          screen.focus / PageSize() ==
              (int(screen.entries.size()) - 1) / PageSize()) {
        wxBusyCursor busy;
        MoreCandidates();
      }
    }
    UpdatePreview();
    Refresh(false);
  }

  void Move(int dx, int dy) {
    if (!Active()) {
      return;
    }
    Screen& screen = Top();
    if (IsStepScreen()) {
      if (dy) {
        FocusEntry(screen.focus + dy);
      } else if (dx) {
        StepRow(dx);
      }
      return;
    }
    const int cols = screen.cols;
    const int count = int(screen.entries.size());
    int focus = screen.focus + dx + dy * cols;
    // Down from a short last row lands on its last entry.
    if (dy > 0 && focus >= count && screen.focus / cols < (count - 1) / cols) {
      focus = count - 1;
    }
    if (focus < 0 || focus >= count) {
      return;
    }
    FocusEntry(focus);
  }

  void Page(int dir) {
    if (!Active()) {
      return;
    }
    const int size = PageSize();
    const int pages = (int(Top().entries.size()) + size - 1) / size;
    const int page = Top().focus / size + dir;
    if (page < 0 || page >= pages) {
      return;
    }
    FocusEntry(page * size + Top().focus % size);
  }

  void StepBody(int dir) {
    if (!Active() || stack_.empty() ||
        Top().type != ScreenType::kBodySize) {
      return;
    }
    const uint32_t offset =
        Top().focus == 0 ? editing::kHeight : editing::kWeight;
    const int step = std::clamp(
        editing::BodyStep(editing::BodyScale(manifest_.data(), offset)) + dir,
        0, 4);
    std::vector<uint8_t> next = manifest_;
    editing::SetBodyScale(next.data(), offset, editing::kBodySteps[step]);
    if (next != manifest_) {
      Commit(std::move(next));
      preview_ = manifest_;
      preview_model_ = model_;
      rebuild_at_ = 0;
      Refresh(false);
    }
  }

  void Activate() {
    if (!Active() || stack_.empty() || Top().entries.empty()) {
      return;
    }
    Screen& screen = Top();
    // A copy: what follows may push screens over this one.
    const Entry e = screen.entries[screen.focus];
    switch (e.type) {
      case EntryType::kOpen:
        if (screen.type == ScreenType::kCustomColour) {
          // Keep the colour made, back on the colours.
          if (auto next = Applied(screen, CustomColourEntry(screen))) {
            Commit(std::move(*next));
          }
          stack_.pop_back();
          thumbs_.clear();
          UpdatePreview();
          Refresh(false);
        } else if (screen.type != ScreenType::kBodySize && e.open) {
          e.open();
        }
        return;
      case EntryType::kSave:
        TakeOffUnearnedAwards();
        // Saved even unchanged: a profile without an avatar of its own keeps
        // the one it was shown.
        Finish(wxID_OK);
        return;
      case EntryType::kNew:
        ChooseNewAvatar();
        return;
      case EntryType::kOtherColour:
        PushCustomColour();
        return;
      case EntryType::kSaveOutfit:
        SaveOutfit();
        return;
      case EntryType::kOutfit:
        ChooseOutfit(e);
        return;
      case EntryType::kCandidate:
        Commit(e.candidate);
        preview_ = manifest_;
        preview_model_ = model_;
        rebuild_at_ = 0;
        PushMain();
        return;
      default:
        break;
    }
    auto next = Applied(screen, e);
    if (!next) {
      Ask(_("The avatar is wearing too many things to add this. "
            "Take something off first."),
          _("Avatar"), false);
      return;
    }
    Commit(std::move(*next));
    UpdatePreview();
    // A part that comes in several colours: choose one.
    if (e.type == EntryType::kItem && editing::IsWearable(screen.kind)) {
      const auto sets = avatar::PartColorChoices(e.index);
      if (sets.size() > 1) {
        PushVariants(e, sets);
      }
    }
    Refresh(false);
  }

  void Back() {
    if (!Active()) {
      return;
    }
    if (stack_.size() > 1) {
      stack_.pop_back();
      thumbs_.clear();
      user_zoom_ = 1.0;
      user_yaw_ = 0.0;
      UpdatePreview();
      Refresh(false);
      return;
    }
    LeaveWithoutSaving();
  }

  void LeaveWithoutSaving() {
    if (!Active()) {
      return;
    }
    if (manifest_ != original_ &&
        !Ask(_("Leave without saving the changes to the avatar?"),
             _("Avatar"), true)) {
      return;
    }
    Finish(wxID_CANCEL);
  }

  void ChooseNewAvatar() {
    if (!Ask(_("A new avatar replaces this one, with its body type, clothes "
               "and colours. Nothing is saved until you choose \"Save and "
               "exit\". Go on?"),
             _("Choose a new avatar"), true)) {
      return;
    }
    Screen screen;
    screen.type = ScreenType::kNewAvatar;
    screen.title = _("Choose a new avatar");
    screen.cols = 3;
    screen.rows = 2;
    stack_.push_back(std::move(screen));
    {
      wxBusyCursor busy;
      MoreCandidates();
      MoreCandidates();
    }
    if (Top().entries.empty()) {
      stack_.pop_back();
      return;
    }
    user_zoom_ = 1.0;
    user_yaw_ = 0.0;
    thumbs_.clear();
    UpdatePreview();
    Refresh(false);
  }

  // An award the profile hasn't earned (worn on another profile, or put on
  // by hand) comes off before the avatar is saved, as only what one owns is
  // worn; the categories it leaves bare get their defaults.
  void TakeOffUnearnedAwards() {
    std::vector<uint8_t> next = manifest_;
    const bool removed =
        editing::TakeOffParts(next.data(), [this](const uint8_t* id) {
          return std::any_of(awards_.begin(), awards_.end(),
                             [id](const AvatarEditorAward& award) {
                               return !award.earned &&
                                      editing::SameId(award.asset_id.data(),
                                                      id);
                             });
        });
    if (!removed) {
      return;
    }
    PrepareManifest(next.data());
    editing::RestoreRequired(next.data());
    Commit(std::move(next));
    preview_ = manifest_;
    preview_model_ = model_;
    rebuild_at_ = 0;
    Refresh(false);
    Ask(_("The avatar was wearing avatar awards this profile hasn't earned. "
          "They were taken off."),
        _("Avatar"), false);
  }

  void NotEditable() {
    Ask(_("This avatar's body isn't one of the stock ones. Choose a "
          "new avatar to edit it."),
        _("Avatar"), false);
  }

  // The editor takes input only while its dialog runs and nothing is over
  // it: a press queued before the end (a CallAfter, a tick) does nothing.
  bool Active() const { return !modal_ && dialog_->IsModal(); }

  void Finish(int code) {
    timer_.Stop();
    dialog_->EndModal(code);
  }

  // Shows |box| over the editor with the controller working on it too: A
  // ends it with |on_a| and B with |on_b| (0 for none), once the press that
  // opened it is over.
  int ShowWithPad(wxDialog& box, int on_a, int on_b) {
    modal_ = true;
    bool released = false;
    wxTimer timer(&box);
    box.Bind(wxEVT_TIMER, [&](wxTimerEvent&) {
      AvatarEditorPad pad;
      const uint16_t buttons =
          poll_pad_ && poll_pad_(&pad) ? pad.buttons : uint16_t(0);
      if (!released) {
        released = !(buttons & (kPadA | kPadB));
        return;
      }
      if (!box.IsModal()) {
        return;
      }
      if (on_a && (buttons & kPadA)) {
        box.EndModal(on_a);
      } else if (on_b && (buttons & kPadB)) {
        box.EndModal(on_b);
      }
    });
    timer.Start(40);
    const int answer = box.ShowModal();
    timer.Stop();
    modal_ = false;
    // The press that answered isn't a press on the editor.
    pad_buttons_ = 0xFFFF;
    nav_held_ = 0;
    return answer;
  }

  // A question (yes, no) or a notice (OK); true for yes.
  bool Ask(const wxString& message, const wxString& title, bool question) {
    wxDialog box(dialog_, wxID_ANY, title);
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    auto* text = new wxStaticText(&box, wxID_ANY, message);
    text->Wrap(box.FromDIP(420));
    sizer->Add(text, 0, wxALL, box.FromDIP(16));
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    row->AddStretchSpacer();
    const int yes = question ? wxID_YES : wxID_OK;
    const int no = question ? wxID_NO : wxID_OK;
    auto* yes_button = new wxButton(
        &box, yes, wxGetStockLabel(yes, wxSTOCK_NOFLAGS) + " (A)");
    row->Add(yes_button, 0, wxLEFT, box.FromDIP(8));
    wxButton* no_button = yes_button;
    if (question) {
      no_button = new wxButton(
          &box, wxID_NO, wxGetStockLabel(wxID_NO, wxSTOCK_NOFLAGS) + " (B)");
      row->Add(no_button, 0, wxLEFT, box.FromDIP(8));
    }
    sizer->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM,
               box.FromDIP(16));
    box.SetSizerAndFit(sizer);
    box.SetEscapeId(no);
    box.Bind(wxEVT_BUTTON, [&box](wxCommandEvent& e) {
      if (box.IsModal()) {
        box.EndModal(e.GetId());
      }
    });
    box.CentreOnParent();
    no_button->SetFocus();
    return ShowWithPad(box, yes, no) == yes && question;
  }

  // Makes sure each required category (hair, top, bottom, shoes) has a
  // default part to come back when what covers it comes off: the part worn,
  // else the first of the pack's for the body.
  void PrepareManifest(uint8_t* manifest) const {
    editing::SeedDefaults(manifest);
    const uint32_t body = avatar::ManifestBodyType(manifest);
    if (!body) {
      return;
    }
    for (const Kind kind :
         {Kind::kHair, Kind::kTop, Kind::kBottom, Kind::kShoes}) {
      const uint32_t component = editing::OwnComponent(kind);
      if (!editing::LacksDefault(manifest, component)) {
        continue;
      }
      for (const auto& entry : catalog_) {
        if (ForBody(entry, body) && entry.mask == component) {
          std::array<uint8_t, 16> id;
          avatar::MakeStockId(id.data(), entry.mask, entry.index,
                              entry.body_type);
          const auto sets = avatar::PartColorChoices(entry.index);
          editing::SetDefault(
              manifest, id.data(), component,
              sets.empty() ? std::array<uint32_t, 3>{0xFF000000, 0xFF000000,
                                                     0xFF000000}
                           : sets.front());
          break;
        }
      }
    }
  }

  // --- Mouse ----------------------------------------------------------------

  void OnMotion(wxMouseEvent& e) {
    if (dragging_) {
      user_yaw_ += (e.GetX() - drag_x_) * 0.012;
      drag_x_ = e.GetX();
      Refresh(false);
      return;
    }
    const int hit = HitTile(e.GetPosition());
    if (hit >= 0 && Active()) {
      FocusEntry(hit);
    }
    if (hit >= 0 || HitLegend(e.GetPosition()) >= 0) {
      SetCursor(wxCursor(wxCURSOR_HAND));
    } else if (AvatarRect().Contains(e.GetPosition())) {
      SetCursor(wxCursor(wxCURSOR_SIZEWE));
    } else {
      SetCursor(wxNullCursor);
    }
  }

  void OnLeftDown(wxMouseEvent& e) {
    press_ = true;
    if (AvatarRect().Contains(e.GetPosition())) {
      dragging_ = true;
      drag_x_ = e.GetX();
      CaptureMouse();
    }
  }

  void OnLeftUp(wxMouseEvent& e) {
    if (dragging_) {
      dragging_ = false;
      if (HasCapture()) {
        ReleaseMouse();
      }
      return;
    }
    // Only a release of a press made here: not the second half of a double
    // click, nor the one left over from the click that opened the editor.
    if (!press_) {
      return;
    }
    press_ = false;
    // Acted on after the click is done (a modal from inside a mouse handler
    // confuses GTK's grab).
    const int hit = HitTile(e.GetPosition());
    if (hit >= 0 && IsStepScreen()) {
      FocusEntry(hit);
      if (const int dir = BodyArrowAt(TileRect(hit), e.GetX())) {
        CallAfter([this, dir]() { StepRow(dir); });
      }
      return;
    }
    if (hit >= 0) {
      FocusEntry(hit);
      CallAfter([this]() { Activate(); });
      return;
    }
    switch (HitLegend(e.GetPosition())) {
      case 0:
        CallAfter([this]() { Activate(); });
        break;
      case 1:
        CallAfter([this]() { Back(); });
        break;
      case 2:
        CallAfter([this]() { Undo(); });
        break;
      default:
        break;
    }
  }

  void OnWheel(wxMouseEvent& e) {
    if (AvatarRect().Contains(e.GetPosition())) {
      user_zoom_ *= e.GetWheelRotation() > 0 ? 1.15 : 1 / 1.15;
      user_zoom_ = std::clamp(user_zoom_, 0.4, 3.0);
    } else if (IsStepScreen()) {
      StepRow(e.GetWheelRotation() > 0 ? 1 : -1);
    } else {
      Page(e.GetWheelRotation() > 0 ? -1 : 1);
    }
    Refresh(false);
  }

  // --- Each tick: the controller, the camera, the builds ---------------------

  void Tick() {
    if (!Active()) {
      return;
    }
    PollPad();
    if (modal_ || stack_.empty()) {
      return;
    }
    // Glide to the screen's view.
    const Camera& target = Top().camera;
    const double zoom = std::clamp(target.zoom * user_zoom_, 1.0, 6.0);
    camera_.zoom += (zoom - camera_.zoom) * 0.15;
    camera_.focus += (target.focus - camera_.focus) * 0.15;
    yaw_ += (target.yaw + user_yaw_ - yaw_) * 0.15;
    // The avatar trying on what is focused.
    if (rebuild_at_ > 0 && Seconds() >= rebuild_at_) {
      rebuild_at_ = 0;
      preview_model_ = preview_ == manifest_ && model_
                           ? model_
                           : BuildModel(preview_, asset_pack_);
    } else if (rebuild_at_ == 0) {
      // One thumbnail per tick, the page in view.
      MakeThumbnail();
    }
    Refresh(false);
  }

  void PollPad() {
    AvatarEditorPad pad;
    if (!poll_pad_ || !poll_pad_(&pad)) {
      pad_buttons_ = 0;
      return;
    }
    uint16_t buttons = pad.buttons;
    // The stick moves like the d-pad.
    if (pad.thumb_ly > kStickDeadZone) buttons |= kPadUp;
    if (pad.thumb_ly < -kStickDeadZone) buttons |= kPadDown;
    if (pad.thumb_lx < -kStickDeadZone) buttons |= kPadLeft;
    if (pad.thumb_lx > kStickDeadZone) buttons |= kPadRight;
    const uint16_t pressed = buttons & ~pad_buttons_;
    pad_buttons_ = buttons;
    // The triggers turn the avatar while held.
    user_yaw_ +=
        (int(pad.right_trigger) - int(pad.left_trigger)) / 255.0 * 0.09;

    // A held direction repeats, after a pause.
    const uint16_t held = buttons & (kPadUp | kPadDown | kPadLeft | kPadRight);
    const double now = Seconds();
    uint16_t move = 0;
    if (!held) {
      nav_held_ = 0;
    } else if (held != nav_held_) {
      nav_held_ = held;
      nav_repeat_at_ = now + 0.4;
      move = held;
    } else if (now >= nav_repeat_at_) {
      nav_repeat_at_ = now + 0.12;
      move = held;
    }
    if (move & kPadUp) Move(0, -1);
    if (move & kPadDown) Move(0, 1);
    if (move & kPadLeft) Move(-1, 0);
    if (move & kPadRight) Move(1, 0);
    if (pressed & kPadLb) Page(-1);
    if (pressed & kPadRb) Page(1);
    if (pressed & kPadX) Undo();
    if (pressed & kPadA) {
      Activate();
    } else if (pressed & kPadB) {
      Back();
    }
  }

  void MakeThumbnail() {
    const Screen& screen = Top();
    if (screen.type != ScreenType::kItems &&
        screen.type != ScreenType::kAwards &&
        screen.type != ScreenType::kOutfits &&
        screen.type != ScreenType::kNewAvatar) {
      return;
    }
    const int first = screen.focus / PageSize() * PageSize();
    const int last = std::min(int(screen.entries.size()), first + PageSize());
    for (int i = first; i < last; ++i) {
      const Entry& e = screen.entries[i];
      if (thumbs_.count(i)) {
        continue;
      }
      const wxSize size = ThumbSize();
      wxImage image;
      if (auto applied = Applied(screen, e)) {
        if (auto model = BuildModel(*applied, asset_pack_)) {
          ConsoleAvatarCamera camera;
          double yaw = 0.35;
          if (screen.type == ScreenType::kItems) {
            camera.zoom = screen.camera.zoom;
            camera.focus = screen.camera.focus;
            yaw = screen.camera.yaw;
          } else if (screen.type == ScreenType::kAwards) {
            const Camera award = AwardCamera(e);
            camera.zoom = award.zoom;
            camera.focus = award.focus;
            yaw = award.yaw;
          }
          image = RenderConsoleAvatar(*model, size.x, size.y, 0.0, yaw, 0.0,
                                      camera, nullptr, nullptr);
        }
      }
      thumbs_[i] = image;
      return;
    }
  }

  // --- Layout and drawing -----------------------------------------------------

  int LegendHeight() const { return FromDIP(46); }
  wxRect AvatarRect() const {
    const wxSize s = GetClientSize();
    return wxRect(0, 0, int(s.x * 0.5), std::max(1, s.y - LegendHeight()));
  }
  wxRect PanelRect() const {
    const wxSize s = GetClientSize();
    const int x = int(s.x * 0.5);
    return wxRect(x, FromDIP(24), std::max(1, s.x - x - FromDIP(32)),
                  std::max(1, s.y - LegendHeight() - FromDIP(24)));
  }
  int HeaderHeight() const { return FromDIP(70); }
  wxRect GridRect() const {
    wxRect r = PanelRect();
    r.y += HeaderHeight();
    r.height = std::max(1, r.height - HeaderHeight() - FromDIP(34));
    return r;
  }
  wxSize CellSize() const {
    const Screen& screen = Top();
    const wxRect grid = GridRect();
    const int gap = FromDIP(8);
    return wxSize(
        std::max(8, (grid.width - gap * (screen.cols - 1)) / screen.cols),
        std::max(8, (grid.height - gap * (screen.rows - 1)) / screen.rows));
  }
  // A part's picture is square, at the left of its tile; a new avatar's
  // fills its tile.
  wxSize ThumbSize() const {
    const wxSize cell = CellSize();
    if (Top().type == ScreenType::kNewAvatar) {
      return cell;
    }
    const int side = std::min(cell.x, cell.y);
    return wxSize(side, side);
  }
  wxRect TileRect(int slot) const {
    const Screen& screen = Top();
    const wxRect grid = GridRect();
    const int gap = FromDIP(8);
    if (screen.type == ScreenType::kMenu ||
        screen.type == ScreenType::kBodySize ||
        screen.type == ScreenType::kCustomColour) {
      const int h = std::min(FromDIP(54), (grid.height - gap * 7) / 8);
      return wxRect(grid.x, grid.y + slot * (h + gap),
                    std::min(grid.width, FromDIP(440)), h);
    }
    const wxSize cell = CellSize();
    const int col = slot % screen.cols, row = slot / screen.cols;
    if (screen.type == ScreenType::kColours ||
        screen.type == ScreenType::kVariants) {
      const int side = std::min(cell.x, cell.y);
      return wxRect(grid.x + col * (side + gap), grid.y + row * (side + gap),
                    side, side);
    }
    return wxRect(grid.x + col * (cell.x + gap), grid.y + row * (cell.y + gap),
                  cell.x, cell.y);
  }
  int HitTile(const wxPoint& p) const {
    if (stack_.empty()) {
      return -1;
    }
    const Screen& screen = Top();
    const int first = screen.focus / PageSize() * PageSize();
    const int last = std::min(int(screen.entries.size()), first + PageSize());
    for (int i = first; i < last; ++i) {
      if (TileRect(i - first).Contains(p)) {
        return i;
      }
    }
    return -1;
  }
  // The legend's clickable parts: choose, back, undo.
  int HitLegend(const wxPoint& p) const {
    for (size_t i = 0; i < legend_rects_.size() && i < 3; ++i) {
      if (legend_rects_[i].Contains(p)) {
        return int(i);
      }
    }
    return -1;
  }

  wxFont MakeFont(double px, bool bold) const {
    wxFont font = GetFont();
    font.SetPixelSize(wxSize(0, std::max(8, int(px))));
    font.SetWeight(bold ? wxFONTWEIGHT_BOLD : wxFONTWEIGHT_NORMAL);
    return font;
  }

  void PaintSnapshot(wxDC& dc) override { PaintTo(dc); }

  void Paint() {
    wxAutoBufferedPaintDC dc(this);
    PaintTo(dc);
  }

  void PaintTo(wxDC& dc) {
    std::unique_ptr<wxGraphicsContext> gc;
    if (auto* memory = wxDynamicCast(&dc, wxMemoryDC)) {
      gc.reset(wxGraphicsContext::Create(*memory));
    } else if (auto* window = wxDynamicCast(&dc, wxWindowDC)) {
      gc.reset(wxGraphicsContext::Create(*window));
    }
    if (!gc || stack_.empty()) {
      return;
    }
    const wxSize size = GetClientSize();
    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->SetBrush(gc->CreateLinearGradientBrush(0, 0, 0, size.y, kBackTop,
                                               kBackBottom));
    gc->DrawRectangle(0, 0, size.x, size.y);
    const wxRect avatar_rect = AvatarRect();
    const double cx = avatar_rect.x + avatar_rect.width / 2.0;
    gc->SetBrush(gc->CreateRadialGradientBrush(
        cx, size.y * 0.55, cx, size.y * 0.55, size.y * 0.55, kGlow,
        wxColour(0, 0, 0, 0)));
    gc->DrawRectangle(avatar_rect.x, avatar_rect.y, avatar_rect.width,
                      avatar_rect.height);
    DrawAvatar(gc.get(), avatar_rect);
    DrawScreen(gc.get());
    DrawLegend(gc.get());
  }

  void DrawAvatar(wxGraphicsContext* gc, const wxRect& rect) {
    if (!preview_model_) {
      gc->SetFont(MakeFont(FromDIP(16), false), kTextDim);
      const wxString text = _("The avatar can't be shown.");
      double w = 0, h = 0;
      gc->GetTextExtent(text, &w, &h);
      gc->DrawText(text, rect.x + (rect.width - w) / 2,
                   rect.y + (rect.height - h) / 2);
      return;
    }
    // Rendered at most 640 pixels high and scaled up beyond that.
    const double fit = std::min(1.0, 640.0 / std::max(1, rect.height));
    const int w = std::max(4, int(rect.width * fit));
    const int h = std::max(4, int(rect.height * fit));
    double ground = 0, scale = 1;
    const wxImage image =
        RenderConsoleAvatar(*preview_model_, w, h, Seconds(), yaw_, 0.0,
                            camera_, &ground, &scale);
    const double k = scale / fit;
    const double gy = rect.y + ground / fit;
    const double cx = rect.x + rect.width / 2.0;
    if (gy < rect.GetBottom() + k * 0.1) {
      gc->SetBrush(gc->CreateRadialGradientBrush(
          cx, gy, cx, gy, k * 0.3, wxColour(0, 0, 0, 130),
          wxColour(0, 0, 0, 0)));
      gc->DrawEllipse(cx - k * 0.3, gy - k * 0.06, k * 0.6, k * 0.12);
    }
    gc->DrawBitmap(wxBitmap(image), rect.x, rect.y, rect.width, rect.height);
  }

  void DrawScreen(wxGraphicsContext* gc) {
    const Screen& screen = Top();
    const wxRect panel = PanelRect();
    // The way here, then the title.
    wxString path;
    for (size_t i = 0; i + 1 < stack_.size(); ++i) {
      path += stack_[i].title + wxString::FromUTF8("  ›  ");
    }
    gc->SetFont(MakeFont(FromDIP(13), false), kTextDim);
    gc->DrawText(path, panel.x, panel.y);
    gc->SetFont(MakeFont(FromDIP(28), true), kText);
    gc->DrawText(screen.title, panel.x, panel.y + FromDIP(20));

    const int size = PageSize();
    const int first = screen.focus / size * size;
    const int last = std::min(int(screen.entries.size()), first + size);
    for (int i = first; i < last; ++i) {
      DrawTile(gc, screen, i, TileRect(i - first));
    }

    const wxRect grid = GridRect();
    // The colour made, under its rows.
    if (screen.type == ScreenType::kCustomColour) {
      const wxRect below = TileRect(int(screen.entries.size()));
      const double side = FromDIP(54);
      gc->SetPen(wxPen(kText, 1));
      gc->SetBrush(wxBrush(ToColour(FromHsv(screen.hsv))));
      gc->DrawRoundedRectangle(below.x, below.y, side * 2, side, FromDIP(6));
      gc->SetFont(MakeFont(FromDIP(14), false), kTextDim);
      gc->DrawText(_("A to keep it, B to go back"),
                   below.x + side * 2 + FromDIP(12),
                   below.y + side / 2 - FromDIP(8));
    }
    // The page, when there's more than one.
    const int pages = (int(screen.entries.size()) + size - 1) / size;
    if (pages > 1) {
      gc->SetFont(MakeFont(FromDIP(14), false), kTextDim);
      gc->DrawText(wxString::Format(_("Page %d of %d"),
                                    screen.focus / size + 1, pages),
                   grid.x, grid.GetBottom() + FromDIP(10));
    }
    // The name of what is focused, under a grid of swatches.
    if (!screen.entries.empty() && (screen.type == ScreenType::kColours ||
                                    screen.type == ScreenType::kVariants)) {
      const wxString& label = screen.entries[screen.focus].label;
      if (!label.empty()) {
        gc->SetFont(MakeFont(FromDIP(16), true), kText);
        double w = 0, h = 0;
        gc->GetTextExtent(label, &w, &h);
        gc->DrawText(label, grid.GetRight() - w,
                     grid.GetBottom() + FromDIP(10));
      }
    }
  }

  void DrawTile(wxGraphicsContext* gc, const Screen& screen, int index,
                const wxRect& r) {
    const Entry& e = screen.entries[index];
    const bool focus = index == screen.focus;
    const bool worn = IsWorn(screen, e);
    const double radius = FromDIP(6);
    gc->SetPen(*wxTRANSPARENT_PEN);

    if (e.type == EntryType::kColour || e.type == EntryType::kVariant) {
      // A swatch: the colour, or a part's colours side by side.
      std::vector<uint32_t> colours;
      if (e.type == EntryType::kColour) {
        colours = {e.colour};
      } else {
        colours = {e.variant[0], e.variant[1], e.variant[2]};
      }
      const double inset = focus ? 0 : FromDIP(4);
      const double w = (r.width - 2 * inset) / colours.size();
      for (size_t c = 0; c < colours.size(); ++c) {
        gc->SetBrush(wxBrush(ToColour(colours[c])));
        gc->DrawRectangle(r.x + inset + w * c, r.y + inset, w,
                          r.height - 2 * inset);
      }
      if (focus) {
        gc->SetBrush(*wxTRANSPARENT_BRUSH);
        gc->SetPen(wxPen(kTileFocus, FromDIP(3)));
        gc->DrawRectangle(r.x, r.y, r.width, r.height);
      }
      if (worn) {
        DrawMark(gc, r);
      }
      return;
    }

    gc->SetBrush(wxBrush(focus ? kTileFocus : kTile));
    gc->DrawRoundedRectangle(r.x, r.y, r.width, r.height, radius);
    const wxColour text = focus ? kTextOnFocus : kText;

    if (screen.type == ScreenType::kBodySize) {
      DrawBodyRow(gc, index, r, text);
      return;
    }
    if (screen.type == ScreenType::kCustomColour) {
      DrawColourRow(gc, screen, index, r, text);
      return;
    }

    double text_x = r.x + FromDIP(14);
    // The avatar trying the part on, left of its name; a new avatar fills
    // its tile.
    if (screen.type == ScreenType::kItems ||
        screen.type == ScreenType::kAwards ||
        screen.type == ScreenType::kOutfits ||
        screen.type == ScreenType::kNewAvatar) {
      const wxSize thumb = ThumbSize();
      auto found = thumbs_.find(index);
      if (found != thumbs_.end() && found->second.IsOk()) {
        gc->DrawBitmap(wxBitmap(found->second), r.x, r.y, thumb.x, thumb.y);
      }
      text_x = r.x + thumb.x + FromDIP(8);
    }
    if (screen.type != ScreenType::kNewAvatar) {
      const bool menu = screen.type == ScreenType::kMenu;
      gc->SetFont(MakeFont(FromDIP(menu ? 19 : 15), menu), text);
      const double room = r.GetRight() - text_x - FromDIP(menu ? 28 : 22);
      double w = 0, h = 0;
      const wxString label = Fit(gc, e.label, room);
      gc->GetTextExtent(label, &w, &h);
      if (e.detail.empty()) {
        gc->DrawText(label, text_x, r.y + (r.height - h) / 2);
      } else {
        // An award: its name, and the game it comes from under it.
        gc->DrawText(label, text_x, r.y + r.height / 2 - h);
        gc->SetFont(MakeFont(FromDIP(12), false),
                    focus ? kTextOnFocus : kTextDim);
        gc->DrawText(Fit(gc, e.detail, room), text_x,
                     r.y + r.height / 2 + FromDIP(2));
      }
      if (menu && e.type == EntryType::kOpen) {
        gc->DrawText(wxString::FromUTF8("›"), r.GetRight() - FromDIP(22),
                     r.y + (r.height - h) / 2);
      }
    }
    if (worn) {
      DrawMark(gc, r);
    }
  }

  // |text| shortened with an ellipsis to fit |room| in the current font.
  static wxString Fit(wxGraphicsContext* gc, wxString text, double room) {
    double w = 0, h = 0;
    gc->GetTextExtent(text, &w, &h);
    while (w > room && text.length() > 2) {
      text = text.Left(text.length() - 2) + wxString::FromUTF8("…");
      gc->GetTextExtent(text, &w, &h);
    }
    return text;
  }

  // A row of a colour of one's own: its name, then a bar of what it ranges
  // over with a mark where it stands, between arrows.
  void DrawColourRow(wxGraphicsContext* gc, const Screen& screen, int index,
                     const wxRect& r, const wxColour& text) {
    gc->SetFont(MakeFont(FromDIP(18), true), text);
    double w = 0, h = 0;
    gc->GetTextExtent(screen.entries[index].label, &w, &h);
    gc->DrawText(screen.entries[index].label, r.x + FromDIP(14),
                 r.y + (r.height - h) / 2);
    const double left = BodyStepsLeft(r);
    const double right = r.GetRight() - FromDIP(40);
    const double bar_h = FromDIP(14);
    const double y = r.y + (r.height - bar_h) / 2;
    const auto& hsv = screen.hsv;
    wxGraphicsGradientStops stops;
    if (index == 0) {
      stops = wxGraphicsGradientStops(ToColour(FromHsv({0, hsv[1], hsv[2]})),
                                      ToColour(FromHsv({0, hsv[1], hsv[2]})));
      for (int i = 1; i < 6; ++i) {
        stops.Add(ToColour(FromHsv({i * 60.0, hsv[1], hsv[2]})), i / 6.0f);
      }
    } else if (index == 1) {
      stops = wxGraphicsGradientStops(ToColour(FromHsv({hsv[0], 0, hsv[2]})),
                                      ToColour(FromHsv({hsv[0], 1, hsv[2]})));
    } else {
      stops = wxGraphicsGradientStops(ToColour(FromHsv({hsv[0], hsv[1], 0})),
                                      ToColour(FromHsv({hsv[0], hsv[1], 1})));
    }
    gc->SetPen(wxPen(text, 1));
    gc->SetBrush(gc->CreateLinearGradientBrush(left, y, right, y, stops));
    gc->DrawRectangle(left, y, right - left, bar_h);
    const double at =
        index == 0 ? hsv[0] / 360.0 : std::clamp(hsv[index], 0.0, 1.0);
    const double x = left + (right - left) * at;
    gc->SetPen(wxPen(text, FromDIP(3)));
    gc->StrokeLine(x, y - FromDIP(4), x, y + bar_h + FromDIP(4));
    gc->SetFont(MakeFont(FromDIP(18), true), text);
    gc->DrawText(wxString::FromUTF8("‹"), left - FromDIP(22),
                 r.y + (r.height - h) / 2);
    gc->DrawText(wxString::FromUTF8("›"), right + FromDIP(8),
                 r.y + (r.height - h) / 2);
  }

  // The mark on what the avatar wears.
  void DrawMark(wxGraphicsContext* gc, const wxRect& r) {
    const double d = FromDIP(16);
    const double x = r.GetRight() - d - FromDIP(4), y = r.y + FromDIP(4);
    gc->SetPen(wxPen(wxColour(10, 20, 36), FromDIP(1)));
    gc->SetBrush(wxBrush(wxColour(120, 220, 140)));
    gc->DrawEllipse(x, y, d, d);
    gc->SetPen(wxPen(wxColour(10, 40, 20), FromDIP(2)));
    gc->StrokeLine(x + d * 0.25, y + d * 0.55, x + d * 0.45, y + d * 0.75);
    gc->StrokeLine(x + d * 0.45, y + d * 0.75, x + d * 0.78, y + d * 0.3);
  }

  // Where a body row's five steps start, and which of its arrows (-1, 1)
  // a click at |x| is on; 0 off them.
  double BodyStepsLeft(const wxRect& r) const {
    return r.GetRight() - FromDIP(40) - (5 * FromDIP(12) + 4 * FromDIP(10));
  }
  int BodyArrowAt(const wxRect& r, int x) const {
    const double left = BodyStepsLeft(r) - FromDIP(30);
    if (x < left) {
      return 0;
    }
    const double middle = (left + r.GetRight()) / 2;
    return x < middle ? -1 : 1;
  }

  void DrawBodyRow(wxGraphicsContext* gc, int index, const wxRect& r,
                   const wxColour& text) {
    const uint32_t offset = index == 0 ? editing::kHeight : editing::kWeight;
    const int step =
        editing::BodyStep(editing::BodyScale(manifest_.data(), offset));
    gc->SetFont(MakeFont(FromDIP(18), true), text);
    double w = 0, h = 0;
    const wxString& label = Top().entries[index].label;
    gc->GetTextExtent(label, &w, &h);
    gc->DrawText(label, r.x + FromDIP(14), r.y + (r.height - h) / 2);
    // Five steps, between arrows.
    const double d = FromDIP(12), gap = FromDIP(10);
    double x = BodyStepsLeft(r);
    const double y = r.y + (r.height - d) / 2;
    gc->DrawText(wxString::FromUTF8("‹"), x - FromDIP(22),
                 r.y + (r.height - h) / 2);
    for (int i = 0; i < 5; ++i) {
      gc->SetPen(wxPen(text, 1));
      gc->SetBrush(i <= step ? wxBrush(text) : *wxTRANSPARENT_BRUSH);
      gc->DrawEllipse(x, y, d, d);
      x += d + gap;
    }
    gc->DrawText(wxString::FromUTF8("›"), x + FromDIP(4),
                 r.y + (r.height - h) / 2);
  }

  void DrawLegend(wxGraphicsContext* gc) {
    const wxSize size = GetClientSize();
    const int y = size.y - LegendHeight();
    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->SetBrush(wxBrush(wxColour(0, 0, 0, 90)));
    gc->DrawRectangle(0, y, size.x, LegendHeight());
    struct Item {
      wxString key;
      wxColour colour;
      wxString text;
    };
    const bool root = stack_.size() == 1;
    const Item items[] = {
        {"A", wxColour(96, 176, 64), _("Choose")},
        {"B", wxColour(200, 60, 52), root ? _("Exit") : _("Back")},
        {"X", wxColour(52, 110, 200), _("Undo")},
        {"LT RT", wxColour(110, 116, 128), _("Turn")},
        {"LB RB", wxColour(110, 116, 128), _("Page")},
    };
    legend_rects_.clear();
    double x = FromDIP(24);
    const double cy = y + LegendHeight() / 2.0;
    for (const Item& item : items) {
      const int start = int(x);
      gc->SetFont(MakeFont(FromDIP(12), true), *wxWHITE);
      double kw = 0, kh = 0;
      gc->GetTextExtent(item.key, &kw, &kh);
      const double bh = kh + FromDIP(6);
      const double bw = std::max(bh, kw + FromDIP(12));
      gc->SetBrush(wxBrush(item.colour));
      gc->DrawRoundedRectangle(x, cy - bh / 2, bw, bh, bh / 2);
      gc->DrawText(item.key, x + (bw - kw) / 2, cy - kh / 2);
      x += bw + FromDIP(8);
      gc->SetFont(MakeFont(FromDIP(14), false), kText);
      double tw = 0, th = 0;
      gc->GetTextExtent(item.text, &tw, &th);
      gc->DrawText(item.text, x, cy - th / 2);
      x += tw;
      legend_rects_.push_back(
          wxRect(start, y, int(x) - start, LegendHeight()));
      x += FromDIP(28);
    }
    // The mouse, too.
    gc->SetFont(MakeFont(FromDIP(12), false), kTextDim);
    const wxString hint =
        _("Mouse: click to choose, right click to go back, drag the avatar "
          "to turn it, scroll to zoom");
    double hw = 0, hh = 0;
    gc->GetTextExtent(hint, &hw, &hh);
    if (x + hw + FromDIP(24) < size.x) {
      gc->DrawText(hint, size.x - hw - FromDIP(24), cy - hh / 2);
    }
  }

  wxDialog* dialog_;
  wxString player_name_;
  std::vector<uint8_t> manifest_;
  std::vector<uint8_t> original_;
  std::vector<uint8_t> preview_;
  std::vector<std::vector<uint8_t>> undo_;
  std::filesystem::path asset_pack_;
  std::vector<avatar::CatalogEntry> catalog_;
  std::shared_ptr<const ConsoleAvatarModel> model_;
  std::shared_ptr<const ConsoleAvatarModel> preview_model_;
  std::vector<Screen> stack_;
  std::map<int, wxImage> thumbs_;
  std::vector<wxRect> legend_rects_;
  std::vector<AvatarEditorAward> awards_;
  std::function<bool(AvatarEditorPad*)> poll_pad_;
  AvatarEditorOutfits outfits_;
  std::vector<AvatarEditorOutfit> saved_outfits_;
  wxTimer timer_;
  ConsoleAvatarCamera camera_;
  double yaw_ = 0.3;
  double user_yaw_ = 0.0;
  double user_zoom_ = 1.0;
  double rebuild_at_ = 0.0;
  int drag_x_ = 0;
  bool dragging_ = false;
  bool press_ = false;
  // A message or a picker is up: the editor waits for it.
  bool modal_ = false;
  uint16_t pad_buttons_ = 0;
  uint16_t nav_held_ = 0;
  double nav_repeat_at_ = 0.0;
};

ConsoleAvatarEditorDialog::ConsoleAvatarEditorDialog(
    wxWindow* parent, const wxString& player_name,
    const std::vector<uint8_t>& manifest,
    const std::filesystem::path& asset_pack, uint32_t language,
    std::vector<AvatarEditorAward> awards,
    std::function<bool(AvatarEditorPad*)> poll_pad,
    AvatarEditorOutfits outfits)
    : wxDialog(parent, wxID_ANY,
               player_name.empty()
                   ? _("Avatar editor")
                   : wxString::Format(_("Avatar editor - %s"), player_name),
               wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER) {
  canvas_ = new ConsoleAvatarEditorCanvas(this, player_name, manifest,
                                          asset_pack, language,
                                          std::move(awards),
                                          std::move(poll_pad),
                                          std::move(outfits));
  auto* box = new wxBoxSizer(wxVERTICAL);
  box->Add(canvas_, wxSizerFlags(1).Expand());
  SetSizer(box);
  SetMinSize(FromDIP(wxSize(900, 560)));
  // Over the whole window it opens from, as the console's editor takes the
  // screen.
  wxWindow* top = parent ? wxGetTopLevelParent(parent) : nullptr;
  if (top) {
    SetSize(top->GetScreenRect());
  } else {
    SetSize(FromDIP(wxSize(1280, 720)));
    CentreOnScreen();
  }
  // The keys go to the editor, before the dialog takes Escape or Enter.
  Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& e) {
    if (!canvas_->OnKey(e)) {
      e.Skip();
    }
  });
  Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& e) {
    if (e.CanVeto()) {
      e.Veto();
      canvas_->RequestClose();
    } else {
      e.Skip();
    }
  });
  canvas_->SetFocus();
}

ConsoleAvatarEditorDialog::~ConsoleAvatarEditorDialog() = default;

const std::vector<uint8_t>& ConsoleAvatarEditorDialog::manifest() const {
  return canvas_->manifest();
}

std::shared_ptr<const ConsoleAvatarModel> ConsoleAvatarEditorDialog::model()
    const {
  return canvas_->model();
}

}  // namespace ui
}  // namespace xe
