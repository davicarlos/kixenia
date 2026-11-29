/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/console_avatar_editor_wx.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <iterator>
#include <memory>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/clrpicker.h>
#include <wx/dcbuffer.h>
#include <wx/graphics.h>
#include <wx/listbox.h>
#include <wx/msgdlg.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/slider.h>
#include <wx/statline.h>
#include <wx/stattext.h>
#include <wx/settings.h>
#include <wx/treectrl.h>
#include <wx/utils.h>
#include <wx/wrapsizer.h>

#include "xenia/base/logging.h"
#include "xenia/kernel/util/avatar_editing.h"
#include "xenia/kernel/util/avatar_manifest.h"
#include "xenia/ui/console_avatar_wx.h"

namespace xe {
namespace ui {

namespace avatar = kernel::xam::avatar;
namespace editing = kernel::util::avatar_editing;
namespace manifest_rules = kernel::util::avatar_manifest;
using editing::Kind;

namespace {

constexpr int kNoColour = -1;

wxColour ToColour(uint32_t argb) {
  return wxColour((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF);
}
uint32_t ToArgb(const wxColour& c) {
  return 0xFF000000u | (uint32_t(c.Red()) << 16) | (uint32_t(c.Green()) << 8) |
         c.Blue();
}

// Suggested colours, made here: a few hand picked anchors blended in even
// steps. Any colour can still be picked.
std::vector<wxColour> Blend(std::initializer_list<uint32_t> anchors,
                            int per_span) {
  std::vector<uint32_t> a(anchors);
  std::vector<wxColour> out;
  for (size_t i = 0; i + 1 < a.size(); ++i) {
    for (int s = 0; s < per_span; ++s) {
      const double t = double(s) / per_span;
      auto mix = [&](int shift) {
        const double x = ((a[i] >> shift) & 0xFF) * (1 - t) +
                         ((a[i + 1] >> shift) & 0xFF) * t;
        return (unsigned char)std::lround(x);
      };
      out.emplace_back(mix(16), mix(8), mix(0));
    }
  }
  out.push_back(ToColour(a.back()));
  return out;
}

std::vector<wxColour> SuggestedColours(int which) {
  switch (which) {
    case editing::kSkinColor:
      return Blend({0xFBE3D0, 0xE8B894, 0xC68A60, 0x8D5634, 0x4A2A18}, 3);
    case editing::kHairColor:
    case editing::kEyebrowColor:
    case editing::kFacialHairColor:
      return Blend({0x101010, 0x4B2E1C, 0x9A6A3A, 0xE6C77E, 0xB8442A,
                    0xBDBDBD, 0x3557C8, 0xC2378F},
                   2);
    case editing::kEyeColor:
      return Blend({0x2E1B0F, 0x6B4423, 0x6E8B3D, 0x3E7FA8, 0x8FA2B4,
                    0x7A4FA0},
                   2);
    case editing::kLipColor:
      return Blend({0xE7A39A, 0xC0605B, 0x8E2F3A, 0x5A2430, 0xD45A8A}, 2);
    case editing::kEyeShadowColor:
      return Blend({0xD9B8A8, 0x8A6E9E, 0x4F6EA8, 0x5E8F62, 0x3A3A3A}, 2);
    default:
      return Blend({0xF2D4C4, 0xB07A60, 0x6E3E2C, 0x2A2A2A}, 3);
  }
}

// A round sample of one colour, or a part's three colours side by side.
class Swatch : public wxWindow {
 public:
  Swatch(wxWindow* parent, std::vector<wxColour> colours, bool selected,
         std::function<void()> on_pick)
      : wxWindow(parent, wxID_ANY, wxDefaultPosition,
                 parent->FromDIP(wxSize(colours.size() > 1 ? 38 : 20, 20))),
        colours_(std::move(colours)),
        selected_(selected) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetCursor(wxCursor(wxCURSOR_HAND));
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
      wxAutoBufferedPaintDC dc(this);
      dc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
      dc.Clear();
      std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
      if (!gc) {
        return;
      }
      const wxSize s = GetClientSize();
      gc->SetPen(selected_ ? wxPen(wxSystemSettings::GetColour(
                                       wxSYS_COLOUR_HIGHLIGHT),
                                   2)
                           : wxPen(wxColour(0, 0, 0, 110)));
      if (colours_.size() == 1) {
        gc->SetBrush(wxBrush(colours_[0]));
        gc->DrawEllipse(2, 2, s.x - 4, s.y - 4);
        return;
      }
      const double w = double(s.x - 4) / colours_.size();
      for (size_t i = 0; i < colours_.size(); ++i) {
        gc->SetBrush(wxBrush(colours_[i]));
        gc->DrawRectangle(2 + w * i, 2, w, s.y - 4);
      }
    });
    Bind(wxEVT_LEFT_UP, [on_pick](wxMouseEvent&) { on_pick(); });
  }

 private:
  std::vector<wxColour> colours_;
  bool selected_;
};

double Seconds() {
  static const auto start = std::chrono::steady_clock::now();
  return std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                       start)
      .count();
}

// What each page of the editor changes, where its camera looks and which
// colour it offers. The grouping and the framing are the emulator's own.
enum Group { kBodyGroup, kFaceGroup, kHairGroup, kClothesGroup, kExtrasGroup };
struct Category {
  Group group;
  const char* name;
  Kind kind;  // kBody for the body page; kEyeShadow for its switch
  int colour;
  // The camera: how close, to which height of the figure, turned how far.
  double zoom, focus, yaw;
};
const Category kCategories[] = {
    {kBodyGroup, wxTRANSLATE("Body"), Kind::kBody, editing::kSkinColor, 1.0,
     0.5, 0.0},
    {kFaceGroup, wxTRANSLATE("Eyes"), Kind::kEyes, editing::kEyeColor, 4.2,
     0.93, 0.0},
    {kFaceGroup, wxTRANSLATE("Eyebrows"), Kind::kEyebrows,
     editing::kEyebrowColor, 4.2, 0.94, 0.0},
    {kFaceGroup, wxTRANSLATE("Eye shadow"), Kind::kEyeShadow,
     editing::kEyeShadowColor, 4.2, 0.93, 0.0},
    {kFaceGroup, wxTRANSLATE("Mouth"), Kind::kMouth, editing::kLipColor, 4.2,
     0.89, 0.0},
    {kFaceGroup, wxTRANSLATE("Nose"), Kind::kNose, kNoColour, 4.2, 0.91,
     1.2},
    {kFaceGroup, wxTRANSLATE("Chin"), Kind::kChin, kNoColour, 3.6, 0.89, 0.4},
    {kFaceGroup, wxTRANSLATE("Ears"), Kind::kEars, kNoColour, 3.6, 0.92, 1.4},
    {kFaceGroup, wxTRANSLATE("Facial hair"), Kind::kFacialHair,
     editing::kFacialHairColor, 3.6, 0.9, 0.3},
    {kFaceGroup, wxTRANSLATE("Facial features"), Kind::kFacialMarks,
     editing::kFacialMarkColor, 3.6, 0.92, 0.3},
    {kHairGroup, wxTRANSLATE("Hair"), Kind::kHair, editing::kHairColor, 2.8,
     0.9, 0.5},
    {kClothesGroup, wxTRANSLATE("Tops"), Kind::kTop, kNoColour, 1.7, 0.66,
     0.3},
    {kClothesGroup, wxTRANSLATE("Bottoms"), Kind::kBottom, kNoColour, 1.7,
     0.32, 0.3},
    {kClothesGroup, wxTRANSLATE("Outfits"), Kind::kCostume, kNoColour, 1.0,
     0.5, 0.3},
    {kClothesGroup, wxTRANSLATE("Shoes"), Kind::kShoes, kNoColour, 3.0, 0.06,
     0.6},
    {kExtrasGroup, wxTRANSLATE("Headwear"), Kind::kHeadwear, kNoColour, 2.8,
     0.9, 0.4},
    {kExtrasGroup, wxTRANSLATE("Glasses"), Kind::kGlasses, kNoColour, 3.8,
     0.92, 0.3},
    {kExtrasGroup, wxTRANSLATE("Earrings"), Kind::kEarrings, kNoColour, 3.8,
     0.91, 1.2},
    {kExtrasGroup, wxTRANSLATE("Gloves"), Kind::kGloves, kNoColour, 2.4,
     0.48, 0.9},
    {kExtrasGroup, wxTRANSLATE("Wristwear"), Kind::kWristwear, kNoColour,
     2.8, 0.48, 0.9},
    {kExtrasGroup, wxTRANSLATE("Rings"), Kind::kRing, kNoColour, 3.0, 0.46,
     0.9},
    {kExtrasGroup, wxTRANSLATE("Props"), Kind::kProp, kNoColour, 1.0, 0.5,
     0.3},
};
constexpr int kBodyCategory = 0;

const char* const kGroupNames[] = {
    wxTRANSLATE("Body"), wxTRANSLATE("Face"), wxTRANSLATE("Hair"),
    wxTRANSLATE("Clothes"), wxTRANSLATE("Accessories")};

// Whether the page may be left with nothing in it.
bool IsOptional(Kind kind) {
  return kind == Kind::kFacialHair || kind == Kind::kFacialMarks ||
         (editing::IsWearable(kind) && !editing::IsRequired(kind));
}

// Whether the catalog entry is one the editor lists.
bool Listed(const avatar::CatalogEntry& entry) {
  return (entry.listing & 1) && !(entry.listing & 2);
}

class CategoryData : public wxTreeItemData {
 public:
  explicit CategoryData(int index) : index(index) {}
  int index;
};

}  // namespace

// The avatar, turning when dragged and coming closer with the wheel; the
// camera glides to where each page looks.
class ConsoleAvatarPreview : public wxWindow {
 public:
  explicit ConsoleAvatarPreview(wxWindow* parent)
      : wxWindow(parent, wxID_ANY), timer_(this) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetMinSize(FromDIP(wxSize(300, 440)));
    SetCursor(wxCursor(wxCURSOR_SIZEWE));
    SetToolTip(_("Drag to turn, scroll to zoom"));
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) { Paint(); });
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) {
      Refresh(false);
      e.Skip();
    });
    Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& e) {
      drag_x_ = e.GetX();
      dragging_ = true;
      CaptureMouse();
    });
    Bind(wxEVT_LEFT_UP, [this](wxMouseEvent&) { EndDrag(); });
    Bind(wxEVT_MOUSE_CAPTURE_LOST,
         [this](wxMouseCaptureLostEvent&) { dragging_ = false; });
    Bind(wxEVT_MOTION, [this](wxMouseEvent& e) {
      if (!dragging_) {
        return;
      }
      user_yaw_ += (e.GetX() - drag_x_) * 0.012;
      drag_x_ = e.GetX();
      Refresh(false);
    });
    Bind(wxEVT_MOUSEWHEEL, [this](wxMouseEvent& e) {
      user_zoom_ *= e.GetWheelRotation() > 0 ? 1.15 : 1 / 1.15;
      user_zoom_ = std::clamp(user_zoom_, 0.4, 3.0);
      Refresh(false);
    });
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) {
      // Glide to the page's view; the avatar idles all the while.
      const double zoom = std::clamp(target_zoom_ * user_zoom_, 1.0, 6.0);
      camera_.zoom += (zoom - camera_.zoom) * 0.18;
      camera_.focus += (target_focus_ - camera_.focus) * 0.18;
      yaw_ += (target_yaw_ + user_yaw_ - yaw_) * 0.18;
      Refresh(false);
    });
    timer_.Start(50);
  }
  ~ConsoleAvatarPreview() override {
    timer_.Stop();
    if (HasCapture()) {
      ReleaseMouse();
    }
  }

  void SetModel(std::shared_ptr<const ConsoleAvatarModel> model) {
    model_ = std::move(model);
    Refresh(false);
  }
  // Where to look: the wheel's zoom and the dragged turn start over.
  void LookAt(double zoom, double focus, double yaw) {
    target_zoom_ = zoom;
    target_focus_ = focus;
    target_yaw_ = yaw;
    user_zoom_ = 1.0;
    user_yaw_ = 0.0;
  }

 private:
  void EndDrag() {
    if (HasCapture()) {
      ReleaseMouse();
    }
    dragging_ = false;
  }

  void Paint() {
    wxAutoBufferedPaintDC dc(this);
    std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
    if (!gc) {
      return;
    }
    const wxSize size = GetClientSize();
    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->SetBrush(gc->CreateLinearGradientBrush(
        0, 0, 0, size.y, wxColour(58, 66, 84), wxColour(22, 24, 32)));
    gc->DrawRectangle(0, 0, size.x, size.y);
    if (!model_) {
      gc->SetFont(GetFont(), wxColour(220, 220, 220));
      const wxString text = _("The avatar can't be shown.");
      double w = 0, h = 0;
      gc->GetTextExtent(text, &w, &h);
      gc->DrawText(text, (size.x - w) / 2, (size.y - h) / 2);
      return;
    }
    // Rendered at most 640 pixels high and scaled up beyond that.
    const double fit = std::min(1.0, 640.0 / std::max(1, size.y));
    const int w = std::max(4, int(size.x * fit));
    const int h = std::max(4, int(size.y * fit));
    double ground = 0, scale = 1;
    const wxImage image = RenderConsoleAvatar(*model_, w, h, Seconds(), yaw_,
                                              0.0, camera_, &ground, &scale);
    // A soft shadow on the floor, under the feet.
    const double k = scale / fit;
    const double gy = ground / fit;
    if (gy < size.y + k * 0.1) {
      const double cx = size.x / 2.0;
      gc->SetBrush(gc->CreateRadialGradientBrush(
          cx, gy, cx, gy, k * 0.3, wxColour(0, 0, 0, 120),
          wxColour(0, 0, 0, 0)));
      gc->DrawEllipse(cx - k * 0.3, gy - k * 0.06, k * 0.6, k * 0.12);
    }
    gc->DrawBitmap(wxBitmap(image), 0, 0, size.x, size.y);
  }

  std::shared_ptr<const ConsoleAvatarModel> model_;
  wxTimer timer_;
  ConsoleAvatarCamera camera_;
  double target_zoom_ = 1.0, target_focus_ = 0.5, target_yaw_ = 0.0;
  double user_zoom_ = 1.0, user_yaw_ = 0.0;
  double yaw_ = 0.0;
  int drag_x_ = 0;
  bool dragging_ = false;
};

namespace {

// New avatars to start from, of both body types, without accessories; a
// click picks one. Another set comes with each "More".
class NewAvatarDialog : public wxDialog {
 public:
  NewAvatarDialog(wxWindow* parent, const std::filesystem::path& asset_pack,
                  std::function<void(uint8_t*)> prepare)
      : wxDialog(parent, wxID_ANY, _("Choose a new avatar")),
        asset_pack_(asset_pack),
        prepare_(std::move(prepare)) {
    auto* box = new wxBoxSizer(wxVERTICAL);
    box->Add(new wxStaticText(this, wxID_ANY,
                              _("Pick an avatar to start from. It replaces "
                                "the one being edited, body type included.")),
             wxSizerFlags().Border(wxALL, FromDIP(10)));
    grid_ = new wxGridSizer(2, kPerRow, FromDIP(8), FromDIP(8));
    for (int i = 0; i < kCount; ++i) {
      auto* tile = new wxWindow(this, wxID_ANY, wxDefaultPosition,
                                FromDIP(wxSize(130, 210)));
      tile->SetBackgroundStyle(wxBG_STYLE_PAINT);
      tile->SetCursor(wxCursor(wxCURSOR_HAND));
      tile->Bind(wxEVT_PAINT, [this, tile, i](wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(tile);
        dc.SetBackground(wxBrush(wxColour(34, 38, 50)));
        dc.Clear();
        if (size_t(i) < images_.size() && images_[i].IsOk()) {
          dc.DrawBitmap(wxBitmap(images_[i]), 0, 0, true);
        }
        if (i == hover_) {
          dc.SetPen(wxPen(wxSystemSettings::GetColour(wxSYS_COLOUR_HIGHLIGHT),
                          3));
          dc.SetBrush(*wxTRANSPARENT_BRUSH);
          dc.DrawRectangle(tile->GetClientRect());
        }
      });
      tile->Bind(wxEVT_ENTER_WINDOW, [this, tile, i](wxMouseEvent&) {
        hover_ = i;
        Refresh();
      });
      tile->Bind(wxEVT_LEFT_UP, [this, i](wxMouseEvent&) {
        if (size_t(i) < candidates_.size()) {
          chosen_ = candidates_[i];
          EndModal(wxID_OK);
        }
      });
      grid_->Add(tile);
      tiles_.push_back(tile);
    }
    box->Add(grid_, wxSizerFlags().Border(wxLEFT | wxRIGHT, FromDIP(10)));
    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    auto* more = new wxButton(this, wxID_ANY, _("More"));
    more->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Roll(); });
    buttons->Add(more);
    buttons->AddStretchSpacer();
    buttons->Add(new wxButton(this, wxID_CANCEL, _("Cancel")));
    box->Add(buttons, wxSizerFlags().Expand().Border(wxALL, FromDIP(10)));
    SetSizerAndFit(box);
    CentreOnParent();
    Roll();
  }

  const std::vector<uint8_t>& chosen() const { return chosen_; }

 private:
  static constexpr int kPerRow = 4;
  static constexpr int kCount = 8;

  void Roll() {
    wxBusyCursor busy;
    candidates_.clear();
    images_.clear();
    for (int i = 0; i < kCount; ++i) {
      // Male and female in turn, a different mix on each row.
      const uint32_t body = ((i + i / kPerRow) % 2) ? 2 : 1;
      std::vector<uint8_t> manifest(editing::kManifestSize);
      if (!avatar::RandomManifests(manifest.data(), 1, body)) {
        break;
      }
      prepare_(manifest.data());
      editing::TakeOffAccessories(manifest.data());
      avatar::HostAvatar host;
      wxImage image;
      if (avatar::BuildHostAvatar(manifest.data(), &host, asset_pack_)) {
        const wxSize size = tiles_[i]->GetClientSize();
        image = RenderConsoleAvatar(*PrepareConsoleAvatar(host), size.x,
                                    size.y, 0.0, 0.35, 0.0, nullptr,
                                    nullptr);
      }
      candidates_.push_back(std::move(manifest));
      images_.push_back(image);
    }
    Refresh();
  }

  std::filesystem::path asset_pack_;
  std::function<void(uint8_t*)> prepare_;
  wxGridSizer* grid_ = nullptr;
  std::vector<wxWindow*> tiles_;
  std::vector<std::vector<uint8_t>> candidates_;
  std::vector<wxImage> images_;
  std::vector<uint8_t> chosen_;
  int hover_ = -1;
};

}  // namespace

ConsoleAvatarEditorDialog::ConsoleAvatarEditorDialog(
    wxWindow* parent, const wxString& player_name,
    const std::vector<uint8_t>& manifest,
    const std::filesystem::path& asset_pack, uint32_t language)
    : wxDialog(parent, wxID_ANY,
               player_name.empty()
                   ? _("Avatar editor")
                   : wxString::Format(_("Avatar editor - %s"), player_name),
               wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
      manifest_(manifest),
      asset_pack_(asset_pack) {
  manifest_.resize(editing::kManifestSize);
  original_ = manifest_;

  preview_ = new ConsoleAvatarPreview(this);
  tree_ = new wxTreeCtrl(this, wxID_ANY, wxDefaultPosition,
                         FromDIP(wxSize(170, -1)),
                         wxTR_HIDE_ROOT | wxTR_HAS_BUTTONS | wxTR_SINGLE |
                             wxTR_NO_LINES | wxTR_FULL_ROW_HIGHLIGHT);

  auto* side = new wxPanel(this);
  title_ = new wxStaticText(side, wxID_ANY, wxEmptyString);
  title_->SetFont(title_->GetFont().Bold().Scaled(1.25f));
  note_ = new wxStaticText(side, wxID_ANY, wxEmptyString);

  // The body page: height and weight, five steps each.
  body_page_ = new wxPanel(side);
  height_ = new wxSlider(body_page_, wxID_ANY, 2, 0, 4, wxDefaultPosition,
                         wxDefaultSize, wxSL_HORIZONTAL | wxSL_AUTOTICKS);
  weight_ = new wxSlider(body_page_, wxID_ANY, 2, 0, 4, wxDefaultPosition,
                         wxDefaultSize, wxSL_HORIZONTAL | wxSL_AUTOTICKS);
  {
    auto* grid = new wxFlexGridSizer(2, FromDIP(8), FromDIP(10));
    grid->AddGrowableCol(1);
    auto slider_row = [&](const wxString& label, const wxString& low,
                          const wxString& high, wxSlider* slider) {
      grid->Add(new wxStaticText(body_page_, wxID_ANY, label),
                wxSizerFlags().CenterVertical());
      auto* row = new wxBoxSizer(wxHORIZONTAL);
      row->Add(new wxStaticText(body_page_, wxID_ANY, low),
               wxSizerFlags().CenterVertical());
      row->Add(slider, wxSizerFlags(1).CenterVertical());
      row->Add(new wxStaticText(body_page_, wxID_ANY, high),
               wxSizerFlags().CenterVertical());
      grid->Add(row, wxSizerFlags().Expand());
    };
    slider_row(_("Height"), _("Short"), _("Tall"), height_);
    slider_row(_("Weight"), _("Thin"), _("Heavy"), weight_);
    body_page_->SetSizer(grid);
  }

  list_ = new wxListBox(side, wxID_ANY, wxDefaultPosition,
                        FromDIP(wxSize(260, 220)));
  colours_ = new wxPanel(side);

  auto* side_box = new wxBoxSizer(wxVERTICAL);
  side_box->Add(title_, wxSizerFlags().Border(wxBOTTOM, FromDIP(4)));
  side_box->Add(note_, wxSizerFlags().Border(wxBOTTOM, FromDIP(8)));
  side_box->Add(body_page_,
                wxSizerFlags().Expand().Border(wxBOTTOM, FromDIP(8)));
  side_box->Add(list_, wxSizerFlags(1).Expand());
  side_box->Add(colours_, wxSizerFlags().Expand().Border(wxTOP, FromDIP(8)));
  side->SetSizer(side_box);

  auto* new_avatar = new wxButton(this, wxID_ANY, _("New avatar..."));
  new_avatar->SetToolTip(
      _("Start over from a new avatar, of either body type"));
  undo_button_ = new wxButton(this, wxID_UNDO, _("Undo"));
  reset_button_ = new wxButton(this, wxID_ANY, _("Revert"));
  reset_button_->SetToolTip(_("Back to the avatar as it was"));
  auto* save = new wxButton(this, wxID_OK, _("Save"));
  auto* cancel = new wxButton(this, wxID_CANCEL, _("Cancel"));
  save->SetDefault();

  auto* main = new wxBoxSizer(wxHORIZONTAL);
  main->Add(tree_, wxSizerFlags().Expand().Border(wxALL, FromDIP(10)));
  main->Add(preview_, wxSizerFlags(3).Expand().Border(wxTOP | wxBOTTOM,
                                                      FromDIP(10)));
  main->Add(side, wxSizerFlags(2).Expand().Border(wxALL, FromDIP(10)));
  auto* buttons = new wxBoxSizer(wxHORIZONTAL);
  buttons->Add(new_avatar, wxSizerFlags().Border(wxRIGHT, FromDIP(6)));
  buttons->Add(undo_button_, wxSizerFlags().Border(wxRIGHT, FromDIP(6)));
  buttons->Add(reset_button_);
  buttons->AddStretchSpacer();
  buttons->Add(save, wxSizerFlags().Border(wxRIGHT, FromDIP(6)));
  buttons->Add(cancel);
  auto* outer = new wxBoxSizer(wxVERTICAL);
  outer->Add(main, wxSizerFlags(1).Expand());
  outer->Add(new wxStaticLine(this), wxSizerFlags().Expand().Border(
                                         wxLEFT | wxRIGHT, FromDIP(10)));
  outer->Add(buttons, wxSizerFlags().Expand().Border(wxALL, FromDIP(10)));
  SetSizerAndFit(outer);
  SetMinSize(GetSize());
  wxSize size = FromDIP(wxSize(980, 640));
  size.IncTo(GetSize());
  SetSize(size);
  CentreOnParent();

  // Build first: that loads the asset pack the catalog reads.
  Rebuild();
  catalog_ = avatar::AssetCatalog(language >= 1 && language < 13 ? language
                                                                  : 1);
  PrepareManifest(manifest_.data());
  PrepareManifest(original_.data());

  tree_->Bind(wxEVT_TREE_SEL_CHANGED, [this](wxTreeEvent& e) {
    auto* data = static_cast<CategoryData*>(tree_->GetItemData(e.GetItem()));
    // A group heading shows nothing of its own.
    if (data) {
      ShowCategory(data->index);
    }
  });
  list_->Bind(wxEVT_LISTBOX, [this](wxCommandEvent& e) {
    if (!filling_) {
      OnChoice(e.GetSelection());
    }
  });
  auto on_slider = [this](wxSlider* slider, uint32_t offset) {
    slider->Bind(wxEVT_SLIDER, [this, slider, offset](wxCommandEvent&) {
      const float value = editing::kBodySteps[std::clamp(slider->GetValue(),
                                                         0, 4)];
      if (editing::BodyScale(manifest_.data(), offset) == value) {
        return;
      }
      PushUndo();
      editing::SetBodyScale(manifest_.data(), offset, value);
      Changed();
    });
  };
  on_slider(height_, editing::kHeight);
  on_slider(weight_, editing::kWeight);
  new_avatar->Bind(wxEVT_BUTTON,
                   [this](wxCommandEvent&) { ChooseNewAvatar(); });
  undo_button_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    if (undo_.empty()) {
      return;
    }
    manifest_ = undo_.back();
    undo_.pop_back();
    SyncBodyControls();
    ShowCategory(category_);
    Changed();
  });
  reset_button_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    if (manifest_ == original_) {
      return;
    }
    PushUndo();
    manifest_ = original_;
    SyncBodyControls();
    ShowCategory(category_);
    Changed();
  });
  save->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    // Nothing to save when nothing changed.
    EndModal(manifest_ == original_ ? wxID_CANCEL : wxID_OK);
  });

  BuildCategoryTree();
  SyncBodyControls();
  UpdateButtons();
}

ConsoleAvatarEditorDialog::~ConsoleAvatarEditorDialog() = default;

void ConsoleAvatarEditorDialog::BuildCategoryTree() {
  const wxTreeItemId root = tree_->AddRoot(wxEmptyString);
  wxTreeItemId groups[std::size(kGroupNames)];
  for (int i = 0; i < int(std::size(kCategories)); ++i) {
    const Category& category = kCategories[i];
    // A page the user's pack has nothing for isn't shown.
    const Kind listed_kind =
        category.kind == Kind::kEyeShadow ? Kind::kEyes : category.kind;
    if (category.kind != Kind::kBody &&
        std::none_of(catalog_.begin(), catalog_.end(),
                     [&](const avatar::CatalogEntry& entry) {
                       return Listed(entry) &&
                              editing::KindOf(entry.mask) == listed_kind;
                     })) {
      continue;
    }
    wxTreeItemId parent = root;
    if (category.group != kBodyGroup) {
      wxTreeItemId& group = groups[category.group];
      if (!group.IsOk()) {
        group = tree_->AppendItem(
            root, wxGetTranslation(kGroupNames[category.group]));
      }
      parent = group;
    }
    const wxTreeItemId item = tree_->AppendItem(
        parent, wxGetTranslation(category.name), -1, -1,
        new CategoryData(i));
    if (i == kBodyCategory) {
      tree_->SelectItem(item);
    }
  }
  for (const wxTreeItemId& group : groups) {
    if (group.IsOk()) {
      tree_->Expand(group);
    }
  }
  ShowCategory(kBodyCategory);
}

uint32_t ConsoleAvatarEditorDialog::BodyType() const {
  return avatar::ManifestBodyType(manifest_.data());
}

void ConsoleAvatarEditorDialog::SyncBodyControls() {
  height_->SetValue(editing::BodyStep(
      editing::BodyScale(manifest_.data(), editing::kHeight)));
  weight_->SetValue(editing::BodyStep(
      editing::BodyScale(manifest_.data(), editing::kWeight)));
}

void ConsoleAvatarEditorDialog::ShowCategory(int category) {
  if (category < 0 || category >= int(std::size(kCategories))) {
    category = kBodyCategory;
  }
  category_ = category;
  const Category& c = kCategories[category];
  title_->SetLabel(wxGetTranslation(c.name));
  // Only the stock bodies can be edited; another (a title's own) can only
  // be swapped for a new avatar.
  note_->SetLabel(Editable()
                      ? wxString()
                      : _("This avatar's body isn't one of the stock ones. "
                          "Choose a new avatar to edit it."));
  note_->Show(!Editable());
  const bool list = c.kind != Kind::kBody && c.kind != Kind::kEyeShadow;
  body_page_->Show(c.kind == Kind::kBody);
  body_page_->Enable(Editable());
  list_->Show(list);
  list_->Enable(Editable());
  preview_->LookAt(c.zoom, c.focus, c.yaw);
  FillChoices();
  FillColours();
  title_->GetParent()->Layout();
}

void ConsoleAvatarEditorDialog::FillChoices() {
  choices_.clear();
  filling_ = true;
  list_->Clear();
  const Category& c = kCategories[category_];
  if (c.kind == Kind::kBody || c.kind == Kind::kEyeShadow) {
    filling_ = false;
    return;
  }
  const uint32_t body = BodyType();
  if (IsOptional(c.kind)) {
    Choice none;
    none.none = true;
    choices_.push_back(none);
    list_->Append(_("None"));
  }
  for (const auto& entry : catalog_) {
    // Listed in the editor and made for this body.
    if (!Listed(entry) || !(entry.body_type & body) ||
        editing::KindOf(entry.mask) != c.kind) {
      continue;
    }
    Choice choice;
    choice.index = entry.index;
    choice.mask = entry.mask;
    avatar::MakeStockId(choice.id.data(), entry.mask, entry.index,
                        entry.body_type);
    choices_.push_back(choice);
    list_->Append(entry.name.empty()
                      ? wxString::Format(_("Item %u"), unsigned(entry.index))
                      : wxString::FromUTF8(entry.name));
  }
  const int worn = WornRow();
  if (worn >= 0) {
    list_->SetSelection(worn);
    list_->EnsureVisible(worn);
  }
  filling_ = false;
}

int ConsoleAvatarEditorDialog::WornRow() const {
  if (category_ < 0) {
    return -1;
  }
  const Kind kind = kCategories[category_].kind;
  const uint8_t* m = manifest_.data();
  const uint8_t* worn = nullptr;
  if (editing::IsShape(kind)) {
    worn = editing::ShapeId(m, editing::ShapeSlot(kind));
  } else if (editing::IsFaceTexture(kind)) {
    worn = editing::FaceTextureId(m, editing::FaceTextureSlot(kind));
  } else if (editing::IsWearable(kind)) {
    const int part = editing::WornPart(m, kind);
    if (part < 0 &&
        editing::PartCovering(m, editing::OwnComponent(kind)) >= 0) {
      // Something of another kind covers it (an outfit with a hat): none
      // of the page's own, but not bare either.
      return -1;
    }
    worn = part >= 0 ? editing::PartRecord(m, part) : nullptr;
  } else {
    return -1;
  }
  for (size_t i = 0; i < choices_.size(); ++i) {
    if (choices_[i].none) {
      if (!worn || manifest_rules::IsNullId(worn)) {
        return int(i);
      }
    } else if (worn && editing::SameId(worn, choices_[i].id.data())) {
      return int(i);
    }
  }
  return -1;
}

const uint8_t* ConsoleAvatarEditorDialog::EyeShadowForWornEyes() const {
  const uint8_t* eyes =
      editing::FaceTextureId(manifest_.data(), editing::kEyesSlot);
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

void ConsoleAvatarEditorDialog::OnChoice(int row) {
  if (!Editable() || row < 0 || size_t(row) >= choices_.size() ||
      row == WornRow()) {
    return;
  }
  const Kind kind = kCategories[category_].kind;
  const Choice& choice = choices_[row];
  std::vector<uint8_t> next = manifest_;
  uint8_t* m = next.data();
  const uint8_t* id = choice.none ? nullptr : choice.id.data();
  if (editing::IsShape(kind)) {
    editing::SetShape(m, editing::ShapeSlot(kind), id);
  } else if (editing::IsFaceTexture(kind)) {
    editing::SetFaceTexture(m, editing::FaceTextureSlot(kind), id);
  } else if (choice.none) {
    editing::TakeOff(m, kind);
  } else {
    // The colours the asset offers: the ones worn before when the new part
    // offers them too, else its first set (black when it has none).
    const auto sets = avatar::PartColorChoices(choice.index);
    std::array<uint32_t, 3> colors = {0xFF000000, 0xFF000000, 0xFF000000};
    if (!sets.empty()) {
      colors = sets.front();
      const int old = editing::WornPart(m, kind);
      if (old >= 0) {
        const auto previous = editing::PartColors(m, old);
        if (std::find(sets.begin(), sets.end(), previous) != sets.end()) {
          colors = previous;
        }
      }
    }
    if (!editing::Wear(m, id, choice.mask, colors)) {
      wxMessageBox(_("The avatar is wearing too many things to add this. "
                     "Take something off first."),
                   _("Avatar editor"), wxOK | wxICON_INFORMATION, this);
      FillChoices();
      return;
    }
  }
  PushUndo();
  manifest_ = std::move(next);
  // New eyes take the eye shadow made for them, when it's on.
  // (eyes with none made for them go without).
  if (kind == Kind::kEyes && editing::HasEyeShadow(manifest_.data())) {
    editing::SetEyeShadow(manifest_.data(), EyeShadowForWornEyes());
  }
  FillColours();
  Changed();
}

void ConsoleAvatarEditorDialog::SetColour(uint32_t index, uint32_t argb) {
  if (!Editable() || editing::GetColor(manifest_.data(), index) == argb) {
    return;
  }
  PushUndo();
  editing::SetColor(manifest_.data(), index, argb);
  // Picking a shade of eye shadow puts it on.
  if (index == editing::kEyeShadowColor &&
      !editing::HasEyeShadow(manifest_.data())) {
    if (const uint8_t* shadow = EyeShadowForWornEyes()) {
      editing::SetEyeShadow(manifest_.data(), shadow);
      CallAfter([this]() { FillColours(); });
    }
  }
  Changed();
}

void ConsoleAvatarEditorDialog::SetEyeShadowOn(bool on) {
  if (!Editable() || editing::HasEyeShadow(manifest_.data()) == on) {
    return;
  }
  const uint8_t* shadow = on ? EyeShadowForWornEyes() : nullptr;
  if (on && !shadow) {
    return;
  }
  PushUndo();
  editing::SetEyeShadow(manifest_.data(), shadow);
  Changed();
}

void ConsoleAvatarEditorDialog::FillColours() {
  colours_->DestroyChildren();
  auto* box = new wxBoxSizer(wxVERTICAL);
  const Category& c = kCategories[category_];

  if (c.kind == Kind::kEyeShadow) {
    auto* wear = new wxCheckBox(colours_, wxID_ANY, _("Wear eye shadow"));
    wear->SetValue(editing::HasEyeShadow(manifest_.data()));
    // Each pair of eyes has the shadow made for it.
    const bool available = EyeShadowForWornEyes() != nullptr;
    wear->Enable(Editable() &&
                 (available || editing::HasEyeShadow(manifest_.data())));
    if (!available) {
      wear->SetToolTip(_("These eyes have no eye shadow made for them."));
    }
    wear->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& e) {
      SetEyeShadowOn(e.IsChecked());
      // Not from inside the checkbox's own handler: this destroys it.
      CallAfter([this]() { FillColours(); });
    });
    box->Add(wear, wxSizerFlags().Border(wxBOTTOM, FromDIP(8)));
  }

  if (c.colour != kNoColour) {
    const uint32_t index = uint32_t(c.colour);
    box->Add(new wxStaticText(colours_, wxID_ANY, _("Colour")),
             wxSizerFlags().Border(wxBOTTOM, FromDIP(4)));
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    auto* picker = new wxColourPickerCtrl(
        colours_, wxID_ANY,
        ToColour(editing::GetColor(manifest_.data(), index)));
    picker->Enable(Editable());
    picker->Bind(wxEVT_COLOURPICKER_CHANGED,
                 [this, index](wxColourPickerEvent& e) {
                   SetColour(index, ToArgb(e.GetColour()));
                 });
    row->Add(picker, wxSizerFlags().CenterVertical());
    auto* swatches = new wxWrapSizer(wxHORIZONTAL);
    for (const wxColour& colour : SuggestedColours(c.colour)) {
      swatches->Add(
          new Swatch(colours_, {colour}, false,
                     [this, picker, colour, index]() {
                       picker->SetColour(colour);
                       SetColour(index, ToArgb(colour));
                     }),
          wxSizerFlags().Border(wxALL, FromDIP(1)));
    }
    row->Add(swatches, wxSizerFlags(1).CenterVertical().Border(wxLEFT,
                                                               FromDIP(8)));
    box->Add(row, wxSizerFlags().Expand());
  }

  // A worn part: the colour sets its asset offers, when there's a choice.
  const int worn_row = WornRow();
  if (editing::IsWearable(c.kind) && worn_row >= 0 &&
      !choices_[worn_row].none) {
    const auto sets = avatar::PartColorChoices(choices_[worn_row].index);
    const int part = editing::WornPart(manifest_.data(), c.kind);
    if (sets.size() > 1 && part >= 0) {
      const auto current = editing::PartColors(manifest_.data(), part);
      box->Add(new wxStaticText(colours_, wxID_ANY, _("Colours")),
               wxSizerFlags().Border(wxTOP | wxBOTTOM, FromDIP(4)));
      auto* wrap = new wxWrapSizer(wxHORIZONTAL);
      for (const auto& set : sets) {
        wrap->Add(
            new Swatch(colours_,
                       {ToColour(set[0]), ToColour(set[1]), ToColour(set[2])},
                       set == current,
                       [this, set, kind = c.kind]() {
                         const int worn =
                             editing::WornPart(manifest_.data(), kind);
                         if (!Editable() || worn < 0 ||
                             editing::PartColors(manifest_.data(), worn) ==
                                 set) {
                           return;
                         }
                         PushUndo();
                         editing::SetPartColors(manifest_.data(), worn, set);
                         Changed();
                         CallAfter([this]() { FillColours(); });
                       }),
            wxSizerFlags().Border(wxALL, FromDIP(2)));
      }
      box->Add(wrap, wxSizerFlags().Expand());
    }
  }
  colours_->SetSizer(box, true);
  colours_->GetParent()->Layout();
}

void ConsoleAvatarEditorDialog::ChooseNewAvatar() {
  if (wxMessageBox(_("Choosing a new avatar replaces this one, with its "
                     "clothes and colours. You can still cancel the editor "
                     "to keep the old one. Go on?"),
                   _("New avatar"), wxYES_NO | wxICON_QUESTION,
                   this) != wxYES) {
    return;
  }
  NewAvatarDialog dialog(this, asset_pack_, [this](uint8_t* manifest) {
    PrepareManifest(manifest);
  });
  if (dialog.ShowModal() != wxID_OK || dialog.chosen().empty()) {
    return;
  }
  PushUndo();
  manifest_ = dialog.chosen();
  SyncBodyControls();
  ShowCategory(category_);
  Changed();
}

void ConsoleAvatarEditorDialog::PrepareManifest(uint8_t* manifest) const {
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
      if (Listed(entry) && (entry.body_type & body) &&
          entry.mask == component) {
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

void ConsoleAvatarEditorDialog::PushUndo() {
  constexpr size_t kMaxUndo = 64;
  if (undo_.size() >= kMaxUndo) {
    undo_.erase(undo_.begin());
  }
  undo_.push_back(manifest_);
}

void ConsoleAvatarEditorDialog::UpdateButtons() {
  undo_button_->Enable(!undo_.empty());
  reset_button_->Enable(manifest_ != original_);
}

void ConsoleAvatarEditorDialog::Changed() {
  UpdateButtons();
  Rebuild();
}

void ConsoleAvatarEditorDialog::Rebuild() {
  avatar::HostAvatar host;
  const auto start = std::chrono::steady_clock::now();
  if (!avatar::BuildHostAvatar(manifest_.data(), &host, asset_pack_)) {
    XELOGW("Avatar editor: the avatar couldn't be built");
    model_ = nullptr;
  } else {
    model_ = PrepareConsoleAvatar(host);
  }
  XELOGD("Avatar editor: built in {} ms",
         std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now() - start)
             .count());
  preview_->SetModel(model_);
}

}  // namespace ui
}  // namespace xe
