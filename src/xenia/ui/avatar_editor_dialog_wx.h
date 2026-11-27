/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_UI_AVATAR_EDITOR_DIALOG_WX_H_
#define XENIA_UI_AVATAR_EDITOR_DIALOG_WX_H_

#include <vector>

#include <wx/dialog.h>

#include "xenia/ui/avatar_wx.h"

class wxChoice;
class wxColourPickerCtrl;
class wxSlider;
class wxWindow;

namespace xe {
namespace ui {

// Edits an AvatarStyle with a live preview. The caller saves the result.
class AvatarEditorDialog : public wxDialog {
 public:
  AvatarEditorDialog(wxWindow* parent, const wxString& player_name,
                     const AvatarStyle& style);

  const AvatarStyle& style() const { return style_; }

 private:
  // Pushes style_ into the controls, after a shuffle or a reset.
  void SyncControls();
  // Pulls the controls into style_ and repaints the preview.
  void OnChanged();

  AvatarStyle style_;
  wxWindow* preview_ = nullptr;

  wxChoice* figure_ = nullptr;
  wxChoice* body_ = nullptr;
  wxChoice* face_ = nullptr;
  wxChoice* hair_ = nullptr;
  wxChoice* eyes_ = nullptr;
  wxChoice* brows_ = nullptr;
  wxChoice* nose_ = nullptr;
  wxChoice* mouth_ = nullptr;
  wxChoice* facial_hair_ = nullptr;
  wxChoice* top_ = nullptr;
  wxChoice* bottom_ = nullptr;
  wxChoice* shoes_ = nullptr;
  wxChoice* accessory_ = nullptr;
  wxSlider* height_ = nullptr;
  wxSlider* weight_ = nullptr;

  wxColourPickerCtrl* skin_ = nullptr;
  wxColourPickerCtrl* hair_colour_ = nullptr;
  wxColourPickerCtrl* eye_colour_ = nullptr;
  wxColourPickerCtrl* lip_colour_ = nullptr;
  wxColourPickerCtrl* top_colour_ = nullptr;
  wxColourPickerCtrl* bottom_colour_ = nullptr;
  wxColourPickerCtrl* shoe_colour_ = nullptr;
  wxColourPickerCtrl* accessory_colour_ = nullptr;
};

}  // namespace ui
}  // namespace xe

#endif  // XENIA_UI_AVATAR_EDITOR_DIALOG_WX_H_
