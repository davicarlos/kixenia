/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/avatar_editor_dialog_wx.h"

#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

#include <wx/timer.h>

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/clrpicker.h>
#include <wx/dcclient.h>
#include <wx/dcbuffer.h>
#include <wx/graphics.h>
#include <wx/notebook.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/slider.h>
#include <wx/stattext.h>

namespace xe {
namespace ui {

namespace {

// Draws the figure on a soft gradient, centred, large. It turns slowly on its
// own; dragging sideways turns it by hand, and it resumes after a pause.
class AvatarPreview : public wxWindow {
 public:
  AvatarPreview(wxWindow* parent, const AvatarStyle* style)
      : wxWindow(parent, wxID_ANY), style_(style), timer_(this) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetMinSize(FromDIP(wxSize(240, 380)));
    SetCursor(wxCursor(wxCURSOR_SIZEWE));
    SetToolTip(_("Drag to turn"));
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
      wxAutoBufferedPaintDC dc(this);
      std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
      if (!gc) {
        return;
      }
      const wxSize size = GetClientSize();
      gc->SetBrush(gc->CreateLinearGradientBrush(
          0, 0, 0, size.y, wxColour(36, 44, 62), wxColour(16, 18, 26)));
      gc->SetPen(*wxTRANSPARENT_PEN);
      gc->DrawRectangle(0, 0, size.x, size.y);
      gc->SetBrush(gc->CreateRadialGradientBrush(
          size.x / 2.0, size.y * 0.55, size.x / 2.0, size.y * 0.55,
          size.x * 0.6, wxColour(80, 160, 255, 70), wxColour(80, 160, 255, 0)));
      gc->DrawRectangle(0, 0, size.x, size.y);
      const double pad = size.y * 0.05;
      DrawAvatar(gc.get(),
                 wxRect2DDouble(pad, pad, size.x - 2 * pad, size.y - 2 * pad),
                 *style_, Seconds(), yaw_);
    });
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) {
      Refresh();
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
      yaw_ += (e.GetX() - drag_x_) * 0.012;
      drag_x_ = e.GetX();
      idle_ticks_ = 0;
      Refresh(false);
    });
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) {
      // Auto-turn, except while dragging and for a moment after. The figure
      // breathes and looks around all the while.
      if (!dragging_ && ++idle_ticks_ > 40) {
        yaw_ += 0.02;
      }
      Refresh(false);
    });
    timer_.Start(33);
  }
  ~AvatarPreview() override { timer_.Stop(); }

 private:
  double Seconds() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                         start_)
        .count();
  }

  void EndDrag() {
    if (HasCapture()) {
      ReleaseMouse();
    }
    dragging_ = false;
  }

  const AvatarStyle* style_;
  wxTimer timer_;
  double yaw_ = 0.5;
  int drag_x_ = 0;
  bool dragging_ = false;
  int idle_ticks_ = 100;
  std::chrono::steady_clock::time_point start_ =
      std::chrono::steady_clock::now();
};

// A small clickable colour sample that sets a picker.
class Swatch : public wxWindow {
 public:
  Swatch(wxWindow* parent, const wxColour& colour,
         std::function<void(const wxColour&)> on_pick)
      : wxWindow(parent, wxID_ANY, wxDefaultPosition,
                 parent->FromDIP(wxSize(16, 16))),
        colour_(colour) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetCursor(wxCursor(wxCURSOR_HAND));
    SetToolTip(colour.GetAsString(wxC2S_HTML_SYNTAX));
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
      wxPaintDC dc(this);
      std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
      const wxSize s = GetClientSize();
      gc->SetPen(wxPen(wxColour(0, 0, 0, 90)));
      gc->SetBrush(wxBrush(colour_));
      gc->DrawEllipse(1, 1, s.x - 2, s.y - 2);
    });
    Bind(wxEVT_LEFT_UP, [this, on_pick](wxMouseEvent&) { on_pick(colour_); });
  }

 private:
  wxColour colour_;
};

wxChoice* MakeChoice(wxWindow* parent, std::initializer_list<wxString> items) {
  auto* choice = new wxChoice(parent, wxID_ANY);
  for (const auto& item : items) {
    choice->Append(item);
  }
  return choice;
}

}  // namespace

AvatarEditorDialog::AvatarEditorDialog(wxWindow* parent,
                                       const wxString& player_name,
                                       const AvatarStyle& style)
    : wxDialog(parent, wxID_ANY,
               player_name.empty()
                   ? _("Customize avatar")
                   : wxString::Format(_("Customize avatar - %s"), player_name),
               wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
      style_(style) {
  preview_ = new AvatarPreview(this, &style_);

  // Three pages, like the groups of choices the console's editor has: the
  // figure, the face and the clothes.
  auto* book = new wxNotebook(this, wxID_ANY);
  auto* body_page = new wxPanel(book);
  auto* face_page = new wxPanel(book);
  auto* clothes_page = new wxPanel(book);

  figure_ = MakeChoice(body_page, {_("Masculine"), _("Feminine")});
  body_ = MakeChoice(body_page, {_("Slim"), _("Regular"), _("Broad")});
  face_ = MakeChoice(face_page, {_("Round face"), _("Oval"), _("Square")});
  hair_ = MakeChoice(face_page, {_("Short"), _("Spiky"), _("Long"), _("Bun"),
                                 _("Curly"), _("Bald")});
  eyes_ = MakeChoice(face_page, {_("Round"), _("Happy"), _("Sleepy")});
  brows_ =
      MakeChoice(face_page, {_("Soft"), _("Thick"), _("Arched"), _("Thin")});
  nose_ = MakeChoice(face_page, {_("Button nose"), _("Round nose"), _("Long")});
  mouth_ = MakeChoice(face_page, {_("Smile"), _("Grin"), _("Neutral")});
  facial_hair_ = MakeChoice(
      face_page, {_("None"), _("Stubble"), _("Moustache"), _("Beard")});
  top_ = MakeChoice(clothes_page,
                    {_("T-shirt"), _("Hoodie"), _("Jacket"), _("Striped")});
  bottom_ =
      MakeChoice(clothes_page, {_("Trousers"), _("Shorts"), _("Skirt")});
  shoes_ = MakeChoice(clothes_page, {_("Trainers"), _("Boots")});
  accessory_ = MakeChoice(
      clothes_page, {_("None"), _("Glasses"), _("Cap"), _("Headphones")});

  auto picker = [](wxWindow* parent) {
    return new wxColourPickerCtrl(parent, wxID_ANY, *wxBLACK);
  };
  skin_ = picker(body_page);
  hair_colour_ = picker(face_page);
  eye_colour_ = picker(face_page);
  lip_colour_ = picker(face_page);
  top_colour_ = picker(clothes_page);
  bottom_colour_ = picker(clothes_page);
  shoe_colour_ = picker(clothes_page);
  accessory_colour_ = picker(clothes_page);

  // -10..10 maps to -1..1.
  height_ = new wxSlider(body_page, wxID_ANY, 0, -10, 10);
  weight_ = new wxSlider(body_page, wxID_ANY, 0, -10, 10);

  // A picker with a row of suggested colours under it.
  auto with_palette = [this](wxColourPickerCtrl* p,
                             const std::vector<wxColour>& palette) {
    auto* box = new wxBoxSizer(wxVERTICAL);
    box->Add(p, wxSizerFlags().Expand());
    auto* swatches = new wxBoxSizer(wxHORIZONTAL);
    for (const wxColour& c : palette) {
      swatches->Add(new Swatch(p->GetParent(), c,
                               [this, p](const wxColour& picked) {
                                 p->SetColour(picked);
                                 OnChanged();
                               }),
                    wxSizerFlags().Border(wxRIGHT, FromDIP(2)));
    }
    box->Add(swatches, wxSizerFlags().Border(wxTOP, FromDIP(3)));
    return box;
  };

  struct Page {
    wxPanel* panel;
    wxFlexGridSizer* grid;
  };
  auto make_page = [&](wxPanel* panel) {
    auto* grid = new wxFlexGridSizer(2, FromDIP(6), FromDIP(10));
    grid->AddGrowableCol(1);
    auto* box = new wxBoxSizer(wxVERTICAL);
    box->Add(grid, wxSizerFlags(1).Expand().Border(wxALL, FromDIP(10)));
    panel->SetSizer(box);
    return Page{panel, grid};
  };
  auto row = [&](const Page& page, const wxString& label, wxWindow* ctrl) {
    page.grid->Add(new wxStaticText(page.panel, wxID_ANY, label),
                   wxSizerFlags().CenterVertical());
    page.grid->Add(ctrl, wxSizerFlags().Expand());
  };
  auto row_sizer = [&](const Page& page, const wxString& label,
                       wxSizer* sizer) {
    page.grid->Add(new wxStaticText(page.panel, wxID_ANY, label),
                   wxSizerFlags().Border(wxTOP, FromDIP(4)));
    page.grid->Add(sizer, wxSizerFlags().Expand());
  };

  const Page body_rows = make_page(body_page);
  row(body_rows, _("Figure"), figure_);
  row(body_rows, _("Build"), body_);
  row(body_rows, _("Height"), height_);
  row(body_rows, _("Weight"), weight_);
  row_sizer(body_rows, _("Skin"), with_palette(skin_, AvatarSkinPalette()));

  const Page face_rows = make_page(face_page);
  row(face_rows, _("Face shape"), face_);
  row(face_rows, _("Hair"), hair_);
  row_sizer(face_rows, _("Hair colour"),
            with_palette(hair_colour_, AvatarHairPalette()));
  row(face_rows, _("Eyes"), eyes_);
  row_sizer(face_rows, _("Eye colour"),
            with_palette(eye_colour_, AvatarEyePalette()));
  row(face_rows, _("Eyebrows"), brows_);
  row(face_rows, _("Nose"), nose_);
  row(face_rows, _("Mouth"), mouth_);
  row_sizer(face_rows, _("Lip colour"),
            with_palette(lip_colour_, AvatarLipPalette()));
  row(face_rows, _("Facial hair"), facial_hair_);

  const Page clothes_rows = make_page(clothes_page);
  row(clothes_rows, _("Top"), top_);
  row(clothes_rows, _("Top colour"), top_colour_);
  row(clothes_rows, _("Bottom"), bottom_);
  row(clothes_rows, _("Bottom colour"), bottom_colour_);
  row(clothes_rows, _("Shoes"), shoes_);
  row(clothes_rows, _("Shoe colour"), shoe_colour_);
  row(clothes_rows, _("Accessory"), accessory_);
  row(clothes_rows, _("Accessory colour"), accessory_colour_);

  book->AddPage(body_page, _("Body"));
  book->AddPage(face_page, _("Face"));
  book->AddPage(clothes_page, _("Clothes"));

  auto* shuffle = new wxButton(this, wxID_ANY, _("Shuffle"));
  auto* reset = new wxButton(this, wxID_ANY, _("Default"));
  auto* tools = new wxBoxSizer(wxHORIZONTAL);
  tools->Add(shuffle);
  tools->Add(reset, wxSizerFlags().Border(wxLEFT, FromDIP(6)));

  auto* right = new wxBoxSizer(wxVERTICAL);
  right->Add(book, wxSizerFlags(1).Expand());
  right->AddSpacer(FromDIP(10));
  right->Add(tools);

  auto* body = new wxBoxSizer(wxHORIZONTAL);
  body->Add(preview_, wxSizerFlags(1).Expand());
  body->Add(right, wxSizerFlags().Expand().Border(wxLEFT, FromDIP(14)));

  auto* outer = new wxBoxSizer(wxVERTICAL);
  outer->Add(body, wxSizerFlags(1).Expand().Border(wxALL, FromDIP(12)));
  outer->Add(CreateStdDialogButtonSizer(wxOK | wxCANCEL),
             wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM,
                                            FromDIP(12)));
  SetSizerAndFit(outer);

  for (wxChoice* c :
       {figure_, body_, face_, hair_, eyes_, brows_, nose_, mouth_,
        facial_hair_, top_, bottom_, shoes_, accessory_}) {
    c->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { OnChanged(); });
  }
  for (wxSlider* slider : {height_, weight_}) {
    slider->Bind(wxEVT_SLIDER, [this](wxCommandEvent&) { OnChanged(); });
  }
  for (wxColourPickerCtrl* p :
       {skin_, hair_colour_, eye_colour_, lip_colour_, top_colour_,
        bottom_colour_,
        shoe_colour_, accessory_colour_}) {
    p->Bind(wxEVT_COLOURPICKER_CHANGED,
            [this](wxColourPickerEvent&) { OnChanged(); });
  }
  shuffle->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    style_ = AvatarStyle::Random();
    SyncControls();
    preview_->Refresh();
  });
  reset->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    style_ = AvatarStyle();
    SyncControls();
    preview_->Refresh();
  });

  SyncControls();
  CentreOnParent();
}

void AvatarEditorDialog::SyncControls() {
  figure_->SetSelection(int(style_.figure));
  body_->SetSelection(int(style_.body));
  face_->SetSelection(int(style_.face));
  facial_hair_->SetSelection(int(style_.facial_hair));
  bottom_->SetSelection(int(style_.bottom));
  shoes_->SetSelection(int(style_.shoes));
  lip_colour_->SetColour(style_.lip_colour);
  hair_->SetSelection(int(style_.hair));
  eyes_->SetSelection(int(style_.eyes));
  brows_->SetSelection(int(style_.brows));
  nose_->SetSelection(int(style_.nose));
  height_->SetValue(int(std::lround(style_.height * 10)));
  weight_->SetValue(int(std::lround(style_.weight * 10)));
  mouth_->SetSelection(int(style_.mouth));
  top_->SetSelection(int(style_.top));
  accessory_->SetSelection(int(style_.accessory));
  skin_->SetColour(style_.skin);
  hair_colour_->SetColour(style_.hair_colour);
  eye_colour_->SetColour(style_.eye_colour);
  top_colour_->SetColour(style_.top_colour);
  bottom_colour_->SetColour(style_.bottom_colour);
  shoe_colour_->SetColour(style_.shoe_colour);
  accessory_colour_->SetColour(style_.accessory_colour);
}

void AvatarEditorDialog::OnChanged() {
  style_.figure = AvatarStyle::Figure(figure_->GetSelection());
  style_.body = AvatarStyle::Body(body_->GetSelection());
  style_.face = AvatarStyle::Face(face_->GetSelection());
  style_.facial_hair = AvatarStyle::FacialHair(facial_hair_->GetSelection());
  style_.bottom = AvatarStyle::Bottom(bottom_->GetSelection());
  style_.shoes = AvatarStyle::Shoes(shoes_->GetSelection());
  style_.lip_colour = lip_colour_->GetColour();
  style_.hair = AvatarStyle::Hair(hair_->GetSelection());
  style_.eyes = AvatarStyle::Eyes(eyes_->GetSelection());
  style_.brows = AvatarStyle::Brows(brows_->GetSelection());
  style_.nose = AvatarStyle::Nose(nose_->GetSelection());
  style_.height = height_->GetValue() / 10.0;
  style_.weight = weight_->GetValue() / 10.0;
  style_.mouth = AvatarStyle::Mouth(mouth_->GetSelection());
  style_.top = AvatarStyle::Top(top_->GetSelection());
  style_.accessory = AvatarStyle::Accessory(accessory_->GetSelection());
  style_.skin = skin_->GetColour();
  style_.hair_colour = hair_colour_->GetColour();
  style_.eye_colour = eye_colour_->GetColour();
  style_.top_colour = top_colour_->GetColour();
  style_.bottom_colour = bottom_colour_->GetColour();
  style_.shoe_colour = shoe_colour_->GetColour();
  style_.accessory_colour = accessory_colour_->GetColour();
  preview_->Refresh();
}

}  // namespace ui
}  // namespace xe
