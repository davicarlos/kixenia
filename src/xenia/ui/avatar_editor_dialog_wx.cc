/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/avatar_editor_dialog_wx.h"

#include <memory>

#include <wx/timer.h>

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/clrpicker.h>
#include <wx/dcbuffer.h>
#include <wx/graphics.h>
#include <wx/sizer.h>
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
                 *style_, 0.0, yaw_);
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
      // Auto-turn, except while dragging and for a moment after.
      if (!dragging_ && ++idle_ticks_ > 40) {
        yaw_ += 0.02;
        Refresh(false);
      }
    });
    timer_.Start(33);
  }
  ~AvatarPreview() override { timer_.Stop(); }

 private:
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

  body_ = MakeChoice(this, {_("Slim"), _("Regular"), _("Broad")});
  hair_ = MakeChoice(this, {_("Short"), _("Spiky"), _("Long"), _("Bun"),
                            _("Curly"), _("Bald")});
  eyes_ = MakeChoice(this, {_("Round"), _("Happy"), _("Sleepy")});
  mouth_ = MakeChoice(this, {_("Smile"), _("Grin"), _("Neutral")});
  top_ = MakeChoice(this,
                    {_("T-shirt"), _("Hoodie"), _("Jacket"), _("Striped")});
  accessory_ = MakeChoice(
      this, {_("None"), _("Glasses"), _("Cap"), _("Headphones")});

  auto picker = [this]() {
    return new wxColourPickerCtrl(this, wxID_ANY, *wxBLACK);
  };
  skin_ = picker();
  hair_colour_ = picker();
  eye_colour_ = picker();
  top_colour_ = picker();
  bottom_colour_ = picker();
  shoe_colour_ = picker();
  accessory_colour_ = picker();

  auto* grid = new wxFlexGridSizer(2, FromDIP(6), FromDIP(10));
  grid->AddGrowableCol(1);
  auto row = [&](const wxString& label, wxWindow* ctrl) {
    grid->Add(new wxStaticText(this, wxID_ANY, label),
              wxSizerFlags().CenterVertical());
    grid->Add(ctrl, wxSizerFlags().Expand());
  };
  row(_("Body"), body_);
  row(_("Skin"), skin_);
  row(_("Hair"), hair_);
  row(_("Hair colour"), hair_colour_);
  row(_("Eyes"), eyes_);
  row(_("Eye colour"), eye_colour_);
  row(_("Mouth"), mouth_);
  row(_("Top"), top_);
  row(_("Top colour"), top_colour_);
  row(_("Trousers"), bottom_colour_);
  row(_("Shoes"), shoe_colour_);
  row(_("Accessory"), accessory_);
  row(_("Accessory colour"), accessory_colour_);

  auto* shuffle = new wxButton(this, wxID_ANY, _("Shuffle"));
  auto* reset = new wxButton(this, wxID_ANY, _("Default"));
  auto* tools = new wxBoxSizer(wxHORIZONTAL);
  tools->Add(shuffle);
  tools->Add(reset, wxSizerFlags().Border(wxLEFT, FromDIP(6)));

  auto* right = new wxBoxSizer(wxVERTICAL);
  right->Add(grid, wxSizerFlags().Expand());
  right->AddSpacer(FromDIP(10));
  right->Add(tools);

  auto* body = new wxBoxSizer(wxHORIZONTAL);
  body->Add(preview_, wxSizerFlags(1).Expand());
  body->Add(right, wxSizerFlags().Border(wxLEFT, FromDIP(14)));

  auto* outer = new wxBoxSizer(wxVERTICAL);
  outer->Add(body, wxSizerFlags(1).Expand().Border(wxALL, FromDIP(12)));
  outer->Add(CreateStdDialogButtonSizer(wxOK | wxCANCEL),
             wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM,
                                            FromDIP(12)));
  SetSizerAndFit(outer);

  for (wxChoice* c : {body_, hair_, eyes_, mouth_, top_, accessory_}) {
    c->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { OnChanged(); });
  }
  for (wxColourPickerCtrl* p :
       {skin_, hair_colour_, eye_colour_, top_colour_, bottom_colour_,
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
  body_->SetSelection(int(style_.body));
  hair_->SetSelection(int(style_.hair));
  eyes_->SetSelection(int(style_.eyes));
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
  style_.body = AvatarStyle::Body(body_->GetSelection());
  style_.hair = AvatarStyle::Hair(hair_->GetSelection());
  style_.eyes = AvatarStyle::Eyes(eyes_->GetSelection());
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
