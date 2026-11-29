/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_UI_CONSOLE_AVATAR_EDITOR_WX_H_
#define XENIA_UI_CONSOLE_AVATAR_EDITOR_WX_H_

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

#include <wx/dialog.h>
#include <wx/timer.h>

#include "xenia/kernel/xam/xam_avatar_assets.h"

class wxButton;
class wxCheckBox;
class wxListBox;
class wxPanel;
class wxSlider;
class wxStaticText;
class wxTreeCtrl;
class wxWindow;

namespace xe {
namespace ui {

class ConsoleAvatarModel;
class ConsoleAvatarPreview;

// Edits a profile's console avatar (its 1000-byte manifest) the way the
// console's avatar editor lets one: height and weight, the features of the
// face, the hair, clothes and accessories by category, the colours of skin,
// hair, eyes and so on, and a new avatar to start from (the only way to
// another body type), over a live 3D preview that turns and comes closer to
// what is being changed. The parts and their names come from the user's own
// AvatarAssetPack through the emulated xam. Works on a copy: the caller saves
// manifest() when ShowModal() returns wxID_OK. Builds the avatar in guest
// memory, so it must not be open while a title runs.
class ConsoleAvatarEditorDialog : public wxDialog {
 public:
  ConsoleAvatarEditorDialog(wxWindow* parent, const wxString& player_name,
                            const std::vector<uint8_t>& manifest,
                            const std::filesystem::path& asset_pack,
                            uint32_t language);
  ~ConsoleAvatarEditorDialog() override;

  const std::vector<uint8_t>& manifest() const { return manifest_; }
  // The avatar as last built, for the caller to show without building it
  // again; null if it couldn't be built.
  std::shared_ptr<const ConsoleAvatarModel> model() const { return model_; }

 private:
  struct Choice {
    // The "none" entry of an optional category, or a stock part.
    bool none = false;
    uint16_t index = 0;
    uint32_t mask = 0;
    std::array<uint8_t, 16> id = {};
  };

  void BuildCategoryTree();
  void ShowCategory(int category);
  // Fills the list with the category's parts for the avatar's body, the
  // worn one selected.
  void FillChoices();
  // The colours of the page: a manifest colour, a worn part's variants, the
  // eye shadow switch.
  void FillColours();
  void SyncBodyControls();
  void OnChoice(int row);
  void SetColour(uint32_t index, uint32_t argb);
  void SetEyeShadowOn(bool on);
  // The eye shadow made for the eyes worn; null when there's none.
  const uint8_t* EyeShadowForWornEyes() const;
  void ChooseNewAvatar();
  // Makes sure each required category (hair, top, bottom, shoes) has a
  // default part to come back when what covers it comes off: the part worn,
  // else the first of the pack's for the body.
  void PrepareManifest(uint8_t* manifest) const;
  // Records the manifest for Undo before a change.
  void PushUndo();
  // The manifest changed: rebuild the preview.
  void Changed();
  void Rebuild();
  void UpdateButtons();
  int WornRow() const;
  uint32_t BodyType() const;
  bool Editable() const { return BodyType() != 0; }

  std::vector<uint8_t> manifest_;
  std::vector<uint8_t> original_;
  std::vector<std::vector<uint8_t>> undo_;
  std::filesystem::path asset_pack_;
  std::vector<kernel::xam::avatar::CatalogEntry> catalog_;
  std::shared_ptr<const ConsoleAvatarModel> model_;
  std::vector<Choice> choices_;
  int category_ = -1;
  bool filling_ = false;

  ConsoleAvatarPreview* preview_ = nullptr;
  wxTreeCtrl* tree_ = nullptr;
  wxStaticText* title_ = nullptr;
  wxStaticText* note_ = nullptr;
  wxPanel* body_page_ = nullptr;
  wxSlider* height_ = nullptr;
  wxSlider* weight_ = nullptr;
  wxListBox* list_ = nullptr;
  wxPanel* colours_ = nullptr;
  wxButton* undo_button_ = nullptr;
  wxButton* reset_button_ = nullptr;
};

}  // namespace ui
}  // namespace xe

#endif  // XENIA_UI_CONSOLE_AVATAR_EDITOR_WX_H_
